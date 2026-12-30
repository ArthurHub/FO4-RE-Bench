// Round 33c (R33c): the layouts the round filled in, each held against something else that says the same: D3D11's own state, RTTI, the
// graphics card, or numbers that have to fit together.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <d3d11.h>
#include <dxgi.h>

#include "RE/Bethesda/BGSCombinedCellGeometryDB.h"
#include "RE/Bethesda/BSCullingProcess.h"
#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSMultiBound.h"
#include "RE/Bethesda/BSPrecomputedVisibility.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BShkbAnimationGraph.h"
#include "RE/Bethesda/ImageSpaceEffect.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/VATSMenuPrivate.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R31_common.h"
#include "core/re/DrawPass.h"

namespace re_bench::probe::r33c_state
{
    namespace
    {
        using d_common::className;
        using d_common::firstOf;
        using r31_common::isA;
        using Why = std::optional<std::string>;

        bool isNear(const float a_left, const float a_right, const float a_epsilon = 0.001F)
        {
            return std::abs(a_left - a_right) <= a_epsilon;
        }

        /**
         * Calls a_visit for a_object and everything below it, until it answers true.
         */
        bool walk(RE::NiAVObject* a_object, const std::function<bool(RE::NiAVObject&)>& a_visit)
        {
            if (!a_object) {
                return false;
            }
            if (a_visit(*a_object)) {
                return true;
            }
            if (auto* node = a_object->IsNode()) {
                for (const auto& child : node->GetRuntimeData().children) {
                    if (walk(child.get(), a_visit)) {
                        return true;
                    }
                }
            }
            return false;
        }

        // ---- the shadow state

        /**
         * One reference D3D11 hands out, given back at the end.
         */
        template <class T>
        struct Held
        {
            Held() = default;
            Held(const Held&) = delete;
            Held& operator=(const Held&) = delete;

            ~Held()
            {
                if (object) {
                    object->Release();
                }
            }

            T* object = nullptr;
        };

        /**
         * Hands what is marked to D3D11, also where the state is the last draw's: D3D11 isn't what that left.
         */
        void flush(const bool a_compute)
        {
            RE::BSGraphics::GetCurrentContext()->lastDrawCallShadowState.dirty = ~0U;
            RE::BSGraphics::SetDirtyStates(false, a_compute);
        }

        /**
         * What D3D11 has after a flush of a state that was marked changed as a whole: the viewport, topology, stencil reference and the first
         * target are the members'.
         */
        Why flushed(Context& ctx, const RE::BSGraphics::RendererShadowState& a_state, ID3D11DeviceContext& a_context)
        {
            D3D11_VIEWPORT viewport{};
            UINT count = 1;
            a_context.RSGetViewports(&count, &viewport);
            D3D11_PRIMITIVE_TOPOLOGY topology{};
            a_context.IAGetPrimitiveTopology(&topology);
            Held<ID3D11DepthStencilState> depth;
            UINT stencilRef = 0;
            a_context.OMGetDepthStencilState(&depth.object, &stencilRef);
            Held<ID3D11RenderTargetView> target;
            a_context.OMGetRenderTargets(1, &target.object, nullptr);
            const auto* data = RE::BSGraphics::RendererData::GetSingleton();
            const auto index = a_state.renderTargets[0];
            const bool plain = a_state.cubeMapRenderTarget < 0;
            const void* wanted = plain && index >= 0 && static_cast<std::size_t>(index) < std::size(data->renderTargets) ? data->renderTargets[index].rtView : nullptr;
            ctx.note("state",
                std::format("viewport {}x{}, topology {}, stencil reference {}, target {}, dirty {:#x}",
                    a_state.viewport.width,
                    a_state.viewport.height,
                    static_cast<int>(a_state.topology),
                    a_state.stencilRef,
                    index,
                    a_state.dirty));
            // the input layout waits for a vertex shader
            constexpr std::uint32_t INPUT_LAYOUT = 0x20;
            if ((a_state.dirty & ~INPUT_LAYOUT) != 0 || a_state.dirtyPSTextures != 0 || a_state.dirtyVSSamplers != 0) {
                return "something is still marked changed after the flush";
            }
            if (count < 1 || !isNear(viewport.Width, a_state.viewport.width) || !isNear(viewport.Height, a_state.viewport.height) ||
                !isNear(viewport.MaxDepth, a_state.viewport.maxDepth)) {
                return std::format("D3D11's viewport is {}x{}, the state's {}x{}", viewport.Width, viewport.Height, a_state.viewport.width, a_state.viewport.height);
            }
            if (static_cast<int>(topology) != static_cast<int>(a_state.topology) || stencilRef != a_state.stencilRef) {
                return std::format("D3D11 has topology {} and stencil reference {}", static_cast<int>(topology), stencilRef);
            }
            return !wanted || target.object == wanted ? std::nullopt : Why("D3D11's first target isn't the one renderTargets[0] names");
        }

        /**
         * The texture of a render target that isn't bound as a target now: D3D11 keeps one that is off the shaders.
         */
        REX::W32::ID3D11ShaderResourceView* readable(const RE::BSGraphics::RendererShadowState& a_state)
        {
            const auto& targets = RE::BSGraphics::RendererData::GetSingleton()->renderTargets;
            for (std::size_t i = 0; i < std::size(targets); ++i) {
                if (targets[i].srView && std::ranges::find(a_state.renderTargets, static_cast<std::int32_t>(i)) == std::end(a_state.renderTargets)) {
                    return targets[i].srView;
                }
            }
            return nullptr;
        }

        /**
         * Members changed one by one, marked in the dirty members and flushed: D3D11 has what they say.
         */
        Why setByMember(Context& ctx, RE::BSGraphics::RendererShadowState& a_state, ID3D11DeviceContext& a_context)
        {
            constexpr std::size_t SLOT = 3;
            constexpr std::size_t VS_SLOT = 2;
            constexpr std::uint32_t DEPTH = 4, RASTER = 8, TOPOLOGY = 0x40;
            auto* view = readable(a_state);
            if (!view) {
                return "no render target has a view to read it by";
            }
            a_state.psTextures[SLOT] = view;
            a_state.dirtyPSTextures |= 1U << SLOT;
            a_state.vsTextures[VS_SLOT] = view;
            a_state.dirtyVSTextures |= 1U << VS_SLOT;
            a_state.psAddressModes[SLOT] = RE::BSGraphics::TextureAddressMode::kClamp_S_Wrap_T;
            a_state.psFilterModes[SLOT] = RE::BSGraphics::TextureFilterMode::kNearest;
            a_state.dirtyPSSamplers |= 1U << SLOT;
            a_state.stencilRef = 0x5A;
            a_state.dirty |= DEPTH;
            a_state.rasterFillMode = 1;
            a_state.rasterScissorMode = 1;
            a_state.dirty |= RASTER;
            a_state.topology = REX::W32::D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
            a_state.dirty |= TOPOLOGY;
            flush(false);

            Held<ID3D11ShaderResourceView> pixel, vertex;
            a_context.PSGetShaderResources(SLOT, 1, &pixel.object);
            a_context.VSGetShaderResources(VS_SLOT, 1, &vertex.object);
            Held<ID3D11SamplerState> sampler;
            a_context.PSGetSamplers(SLOT, 1, &sampler.object);
            D3D11_SAMPLER_DESC sampling{};
            if (sampler.object) {
                sampler.object->GetDesc(&sampling);
            }
            Held<ID3D11DepthStencilState> depth;
            UINT stencilRef = 0;
            a_context.OMGetDepthStencilState(&depth.object, &stencilRef);
            Held<ID3D11RasterizerState> raster;
            a_context.RSGetState(&raster.object);
            D3D11_RASTERIZER_DESC drawing{};
            if (raster.object) {
                raster.object->GetDesc(&drawing);
            }
            D3D11_PRIMITIVE_TOPOLOGY topology{};
            a_context.IAGetPrimitiveTopology(&topology);
            ctx.note("set by member",
                std::format("sampler {} {}, stencil reference {:#x}, fill {}, scissor {}, topology {}",
                    static_cast<int>(sampling.AddressU),
                    static_cast<int>(sampling.AddressV),
                    stencilRef,
                    static_cast<int>(drawing.FillMode),
                    drawing.ScissorEnable,
                    static_cast<int>(topology)));
            const void* wanted = view;
            if (pixel.object != wanted || vertex.object != wanted) {
                return "psTextures or vsTextures isn't what D3D11 has in the slot";
            }
            if (sampling.AddressU != D3D11_TEXTURE_ADDRESS_CLAMP || sampling.AddressV != D3D11_TEXTURE_ADDRESS_WRAP) {
                return "psAddressModes isn't how D3D11 samples";
            }
            if (stencilRef != 0x5A || topology != D3D11_PRIMITIVE_TOPOLOGY_LINELIST) {
                return "stencilRef or topology isn't what D3D11 has";
            }
            return drawing.FillMode == D3D11_FILL_WIREFRAME && drawing.ScissorEnable ? std::nullopt : Why("rasterFillMode or rasterScissorMode isn't what D3D11 has");
        }

        /**
         * The same for a compute shader's textures, which another flush sets, and the clear color, which has a setter.
         */
        Why computeAndClear(RE::BSGraphics::RendererShadowState& a_state, ID3D11DeviceContext& a_context)
        {
            constexpr std::size_t SLOT = 5;
            auto* view = readable(a_state);
            a_state.csTextures[SLOT] = view;
            a_state.dirtyCSTextures |= 1U << SLOT;
            flush(true);
            Held<ID3D11ShaderResourceView> compute;
            a_context.CSGetShaderResources(SLOT, 1, &compute.object);
            ID3D11ShaderResourceView* none = nullptr;
            a_context.CSSetShaderResources(SLOT, 1, &none);
            const void* wanted = view;
            if (compute.object != wanted) {
                return "csTextures isn't what D3D11 has in the slot";
            }
            std::array<float, 4> before{};
            std::ranges::copy(a_state.clearColor, before.begin());
            RE::BSGraphics::Renderer::GetSingleton()->SetClearColor(0.125F, 0.25F, 0.5F, 0.75F);
            const std::array want{ 0.125F, 0.25F, 0.5F, 0.75F };
            const auto same = [](const float a_left, const float a_right) {
                return isNear(a_left, a_right);
            };
            const bool set = std::ranges::equal(a_state.clearColor, want, same) && std::ranges::equal(a_state.previousClearColor, before, same);
            RE::BSGraphics::Renderer::GetSingleton()->RestorePreviousClearColor();
            return set ? std::nullopt : Why("SetClearColor doesn't change clearColor and keep the last one in previousClearColor");
        }

        /**
         * The current context's state is copied first and put back at the end, and marked changed, as the draw host has put D3D11 back behind it.
         */
        Why shadowState(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            auto* context = RE::BSGraphics::GetCurrentContext();
            if (!context || !a_frame.context) {
                return "no context";
            }
            auto& state = context->shadowState;
            const auto kept = std::make_unique<std::array<std::byte, sizeof(state)>>();
            std::memcpy(kept->data(), &state, sizeof(state));
            // no target is cleared on the way
            std::ranges::fill(state.renderTargetModes, RE::BSGraphics::SetRenderTargetMode::kNoClear);
            state.depthStencilTargetMode = RE::BSGraphics::SetRenderTargetMode::kNoClear;
            state.cubeMapRenderTargetMode = RE::BSGraphics::SetRenderTargetMode::kNoClear;
            state.Invalidate();
            flush(false);
            auto wrong = flushed(ctx, state, *a_frame.context);
            if (!wrong) {
                wrong = setByMember(ctx, state, *a_frame.context);
            }
            if (!wrong) {
                wrong = computeAndClear(state, *a_frame.context);
            }
            std::memcpy(&state, kept->data(), sizeof(state));
            state.Invalidate();
            context->lastDrawCallShadowState.dirty = ~0U;
            return wrong;
        }

        Step shadowStateStep(Context& ctx)
        {
            return re::runInDrawPass(ctx, [&ctx](const f4cf::render::DrawFrame& a_frame) {
                return shadowState(ctx, a_frame);
            });
        }

        // ---- layouts, read

        /**
         * The jobs of the precomputed visibility: four for the camera on flat, one or four on VR, each with buffers of its own.
         */
        Why visibility(Context& ctx)
        {
            const auto* data = RE::BSPrecomputedVisibility::MultiCellVisibilityData::GetSingleton();
            if (!data) {
                return "no visibility data";
            }
            const auto* query = data->cameraQueries;
            if (!query || !data->shadowQueries || !data->occlusionBuffer) {
                return "a query's memory is missing";
            }
            if (!query->visibleBits) {
                ctx.note("MultiCellVisibilityData", "not judged: no cell with precomputed visibility was drawn in this session");
                return std::nullopt;
            }
            ctx.note("MultiCellVisibilityData", std::format("part {}, {} objects, error {}", query->part, query->objectCount, query->error));
            const bool own = query->visibleBits && query->occlusionBuffer && query->occlusionBuffer != data->occlusionBuffer;
            return own && query->part < 4 && query->objectCount >= 0 ? std::nullopt : Why("the camera's first query isn't one");
        }

        /**
         * The player's cell's combined geometry: the classes of what the two maps and the physics have.
         */
        Why combined(Context& ctx)
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->parentCell;
            const auto* loaded = cell ? cell->loadedData : nullptr;
            const auto* entry = loaded ? loaded->combinedGeometry : nullptr;
            const auto* geometry = entry ? entry->data : nullptr;
            if (!geometry) {
                ctx.note("combined geometry", "the player's cell has none");
                return std::nullopt;
            }
            for (const auto& [shape, node] : geometry->fadeNodes) {
                if (!isA(shape, "BSGeometry") || !isA(node.get(), "BSFadeNode")) {
                    return std::format("fadeNodes has a {} for a {}", className(node.get()), className(shape));
                }
            }
            for (const auto& [key, root] : geometry->roots) {
                if (!isA(root.get(), "NiNode")) {
                    return std::format("roots has a {} for {:#x}", className(root.get()), key);
                }
            }
            const auto* physics = geometry->physics.get();
            ctx.note("combined geometry", std::format("{} fade nodes, {} files, physics {}", geometry->fadeNodes.size(), geometry->roots.size(), className(physics)));
            return !physics || isA(physics, "NiNode") ? std::nullopt : Why("its physics is no node");
        }

        /**
         * The sub-graphs of the player's graphs: a lock that is the graph's own and Havok objects of the classes the members say.
         */
        Why subGraphs(Context& ctx)
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!RE::PlayerCharacter::GetSingleton()->GetAnimationGraphManagerImpl(manager) || !manager) {
                return "the player has no animation graph";
            }
            for (const auto& graph : manager->graph) {
                const auto* swap = graph ? graph->swapData : nullptr;
                if (!swap) {
                    continue;
                }
                ctx.note(std::format("BShkbAnimationGraphSwapData of {}", graph->projectName.c_str()),
                    std::format("{} sub-graphs, {}, {}", swap->entries.size(), className(swap->stateMachine), className(swap->behavior)));
                if (swap->lock != &graph->swapDataLock) {
                    return "its lock isn't the graph's swapDataLock";
                }
                if ((swap->stateMachine && !isA(swap->stateMachine, "hkbStateMachine")) || (swap->behavior && !isA(swap->behavior, "hkbBehaviorGraph"))) {
                    return "its objects are of other classes";
                }
                for (const auto& entry : swap->entries) {
                    if (entry.handle != 0 && entry.useCount == 0 && !entry.remove) {
                        return std::format("the sub-graph {:#x} is there, unused and not to be removed", entry.handle);
                    }
                }
            }
            return std::nullopt;
        }

        /**
         * The first shape with instances in the world: its groups' numbers fit the shape's, and each is a bound.
         */
        Why instances(Context& ctx)
        {
            Why wrong;
            std::size_t shapes = 0;
            walk(RE::Main::GetWorldRootNode(), [&](RE::NiAVObject& a_object) {
                if (!isA(&a_object, "BSMultiStreamInstanceTriShape")) {
                    return false;
                }
                ++shapes;
                const auto& shape = static_cast<const RE::BSMultiStreamInstanceTriShape&>(a_object);
                for (const auto* group : shape.groups) {
                    // RemoveGroup leaves its place in the list empty
                    if (!group) {
                        continue;
                    }
                    if (!isA(group, "BSMultiBoundAABB") || group->instanceCount > shape.maxInstancesPerGroup ||
                        group->triangleCount != group->instanceCount * shape.numTrianglesPerInstance || group->halfExtents.x < 0.0F) {
                        wrong =
                            std::format("a {} with {} instances of {} and {} triangles", className(group), group->instanceCount, shape.maxInstancesPerGroup, group->triangleCount);
                        return true;
                    }
                }
                return shapes >= 50;
            });
            ctx.note("BSMultiStreamInstanceTriShape::InstanceGroup", std::format("{} shapes", shapes));
            return wrong;
        }

        /**
         * The two pools of the render passes: their classes, blocks and allocator.
         */
        Why pools(Context& ctx)
        {
            const auto* passes = RE::BSRenderPass::GetPool();
            const auto* lights = RE::BSRenderPass::GetLightArrayPool();
            if (!isA(passes, "BSSmallBlockAllocatorUtil::UserPoolBase") || !isA(lights, "BSSmallBlockAllocatorUtil::UserPoolBase")) {
                return std::format("the pools are a {} and a {}", className(passes), className(lights));
            }
            ctx.note("BSRenderPass::GetPool, GetLightArrayPool",
                std::format("blocks of {:#x} and {:#x}, batch mode {} and {}", passes->blockSize, lights->blockSize, passes->batchModeCount, lights->batchModeCount));
            return passes->blockSize == sizeof(RE::BSRenderPass) && lights->blockSize == 4 * sizeof(void*) ? std::nullopt : Why("their blocks have another size");
        }

        /**
         * The limit of the textures' memory against what DXGI says of the card, less the 640 MB the game leaves free.
         */
        Why textureMemory(Context& ctx)
        {
            auto* device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::RendererData::GetSingleton()->device);
            Held<IDXGIDevice> dxgi;
            Held<IDXGIAdapter> adapter;
            DXGI_ADAPTER_DESC desc{};
            if (!device || FAILED(device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&dxgi.object))) || FAILED(dxgi.object->GetAdapter(&adapter.object)) ||
                FAILED(adapter.object->GetDesc(&desc))) {
                return "DXGI doesn't say how much memory the card has";
            }
            const auto used = RE::BSGraphics::GetTextureMemoryUsed();
            const auto limit = RE::BSGraphics::GetTextureMemoryLimit();
            ctx.note("BSGraphics::GetTextureMemoryUsed, GetTextureMemoryLimit",
                std::format("{} of {} MB, the card has {}", used >> 20, limit >> 20, desc.DedicatedVideoMemory >> 20));
            return used > 0 && limit == desc.DedicatedVideoMemory - 0x28000000 ? std::nullopt : Why("the limit isn't the card's memory less 640 MB, or no texture is counted");
        }

        Step readLayouts(Context& ctx)
        {
            const auto wrong = firstOf({ visibility(ctx), combined(ctx), subGraphs(ctx), instances(ctx), pools(ctx), textureMemory(ctx) });
            return wrong ? Step::fail(*wrong) : Step::pass();
        }

        // ---- calls

        Why batchMode()
        {
            auto* passes = RE::BSRenderPass::GetPool();
            auto* lights = RE::BSRenderPass::GetLightArrayPool();
            const std::array before{ passes->batchModeCount, lights->batchModeCount };
            RE::BSRenderPass::EnableBatchAllocMode(true);
            const std::array on{ passes->batchModeCount, lights->batchModeCount };
            RE::BSRenderPass::EnableBatchAllocMode(false);
            const std::array off{ passes->batchModeCount, lights->batchModeCount };
            return on == std::array{ before[0] + 1, before[1] + 1 } && off == before ? std::nullopt : Why("EnableBatchAllocMode doesn't count in both pools");
        }

        Why round(Context& ctx)
        {
            const bool waiting = RE::TextureUpdateStage::GetUpdatingAndWaiting();
            const bool before = RE::TextureUpdateStage::GetRound();
            RE::TextureUpdateStage::StartOver();
            const bool after = RE::TextureUpdateStage::GetRound();
            ctx.note("TextureUpdateStage::GetRound", std::format("{} to {}", before, after));
            return before != after && !waiting ? std::nullopt : Why("StartOver doesn't flip the round, or the textures are waited for between two frames");
        }

        /**
         * A ripple beside the player: where it starts and ends in the arrays the water's displacement is drawn from.
         */
        Why ripple(Context& ctx)
        {
            const auto* setting = RE::GetINISetting("bUseBulletWaterDisplacements:Water");
            if (!setting || !setting->GetBinary()) {
                ctx.note("ripples", "off");
                return std::nullopt;
            }
            const auto& starts = RE::ImageSpaceEffectWaterDisplacement::GetRippleStarts();
            const auto& ends = RE::ImageSpaceEffectWaterDisplacement::GetRippleEnds();
            const auto before = starts.size();
            auto place = RE::PlayerCharacter::GetSingleton()->data.location;
            place.x += 128.0F;
            place.y -= 64.0F;
            RE::TESWaterSystem::GetSingleton()->AddRipple(place, 0.5F);
            if (starts.size() != before + 1 || ends.size() != starts.size()) {
                return std::format("AddRipple makes {} starts out of {}, and {} ends", starts.size(), before, ends.size());
            }
            const auto& start = starts.back();
            const auto& end = ends.back();
            ctx.note("ImageSpaceEffectWaterDisplacement::GetRippleStarts, GetRippleEnds", std::format("{} {} to {} {}", start.x, start.y, end.x, end.y));
            const bool right = isNear(start.x, 0.125F) && isNear(start.y, -0.0625F) && isNear(end.x, 0.375F) && isNear(end.y, 0.1875F);
            return right ? std::nullopt : Why("the ripple's start or end isn't where it was asked for");
        }

        /**
         * A culling process of the probe's own, all zero, given a camera: the sphere's middle and radius, and the plane through the camera.
         */
        Why parabolic(Context& ctx)
        {
            const RE::NiPointer<RE::NiCamera> camera{ RE::NiCamera::Create() };
            alignas(16) std::array<std::byte, sizeof(RE::BSParabolicCullingProcess)> memory{};
            auto& culling = *reinterpret_cast<RE::BSParabolicCullingProcess*>(memory.data());
            camera->world.translate = { 100.0F, 200.0F, 300.0F };
            culling.SetCamera(camera.get(), 500.0F, true);
            const auto forward = camera->world.rotate.entry[0];
            const auto& plane = culling.plane;
            const bool facing = isNear(plane.normal.x, forward.x) && isNear(plane.normal.y, forward.y) && isNear(plane.normal.z, forward.z);
            const float constant = forward.x * 100.0F + forward.y * 200.0F + forward.z * 300.0F;
            const bool right = isNear(culling.radius, 500.0F) && isNear(culling.center.x, 100.0F) && isNear(culling.center.y, 200.0F) && isNear(culling.center.z, 300.0F) &&
                               facing && isNear(plane.constant, constant, 0.1F) && culling.firstCamera == camera;
            culling.firstCamera.reset();
            ctx.note("BSParabolicCullingProcess", std::format("radius {}, plane {} {} {} at {}", culling.radius, plane.normal.x, plane.normal.y, plane.normal.z, plane.constant));
            return right ? std::nullopt : Why("SetCamera leaves another sphere or plane");
        }

        Step calls(Context& ctx)
        {
            const auto wrong = firstOf({ batchMode(), round(ctx), ripple(ctx), parabolic(ctx) });
            return wrong ? Step::fail(*wrong) : Step::pass();
        }

        // ---- the V.A.T.S. menu

        /**
         * The open menu's object: a target's parts name nodes and highlights, and the four movie objects are of their class.
         */
        Step vatsMenu(Context& ctx)
        {
            const auto menu = RE::UI::GetSingleton()->GetMenu<RE::VATSMenu>();
            const auto* object = menu ? static_cast<const RE::VATSMenuPrivate::VatsMenuObj*>(menu->vatsMenuObject.get()) : nullptr;
            if (!isA(object, "VATSMenuPrivate::VatsMenuObj")) {
                return Step::fail(std::format("the menu's object is a {}", className(object)));
            }
            const std::array<const RE::BSGFxShaderFXTarget*, 4> shown{ &object->resistances, &object->resistanceBrackets, &object->applyCritical, &object->fourLeaf };
            for (const auto* target : shown) {
                if (!isA(target, "BSGFxShaderFXTarget")) {
                    return Step::fail(std::format("one of the movie's objects is a {}", className(target)));
                }
            }
            const auto parts = object->parts.size();
            ctx.note("VatsMenuObj",
                std::format("{} parts, selected {}, state {}", parts, static_cast<std::int32_t>(object->selectedPart), static_cast<std::uint32_t>(object->state)));
            if (!object->movie || object->limbShown.size() != 26 || (object->selectedPart != ~0U && object->selectedPart >= (std::max)(parts, 1U))) {
                return Step::fail("the movie, the limbs or the selected part isn't one");
            }
#ifndef ENABLE_FALLOUT_VR
            if (object->headings.size() > object->targets.size() || (object->selectedTarget != ~0U && object->selectedTarget >= (std::max)(object->headings.size(), 1U))) {
                return Step::fail(std::format("{} targets, {} headings, selected {}", object->targets.size(), object->headings.size(), object->selectedTarget));
            }
            for (const auto& target : object->targets) {
                if (target && !isA(target.get(), "TESObjectREFR")) {
                    return Step::fail(std::format("a target is a {}", className(target.get())));
                }
            }
#endif
            std::uint32_t named = 0;
            for (const auto& part : object->parts) {
                if (!isA(part.node.get(), "NiAVObject") || !part.highlight) {
                    return Step::fail(std::format("a part's node is a {}, with{} a highlight", className(part.node.get()), part.highlight ? "" : "out"));
                }
                // a body part has no class to ask for: it names the node it is for
                named += part.bodyPart && (part.bodyPart->nodeName == part.node->name || part.bodyPart->targetName == part.node->name) ? 1 : 0;
            }
            ctx.note("PartInfo", std::format("{} of the parts are for the node their body part names", named));
            if (parts > 0 && object->parts[0].bodyPart && named == 0) {
                return Step::fail("no body part names its node");
            }
            return parts ? Step::pass(std::format("{} parts", parts)) : Step::skip("no target has parts now: aim at someone");
        }
    }

    REBENCH_PROBE("R33c", "shadow-state", Safety::Mutating,
        { .needs = { "world" }, .description = "the members of the renderer's shadow state, changed one by one inside the frame's draw and flushed, against what D3D11 then has" },
        shadowStateStep);
    REBENCH_PROBE("R33c", "read-layouts", Safety::Safe,
        { .needs = { "world" },
            .description = "visibility queries, a cell's combined geometry, the player's sub-graphs, groups of instances, the passes' pools, the textures' memory" },
        readLayouts);
    REBENCH_PROBE("R33c", "calls", Safety::Mutating,
        { .needs = { "world" }, .description = "batch mode on and off, a new round of the texture streaming, a ripple beside the player, a culling process given a camera" },
        calls);
    REBENCH_PROBE("R33c", "vats-menu", Safety::Safe, { .needs = { "menu:VATSMenu" }, .description = "the open V.A.T.S. menu's object: targets, parts and what the movie shows" },
        vatsMenu);
}
