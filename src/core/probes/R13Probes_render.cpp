// r13 render: the renderer's markers no earlier round could reach, each with the state it needs made by the probe.
// r13_render_targets: logical render, depth and cube targets of the probe's own (on-demand slots it sizes), the
// draw-thread target calls on them in the frame's draw pass, the clipboard. r13_render_dynamic: dynamic tri and line
// shapes and the particle draw in the draw pass, judged by D3D11 state. r13_render_rest: BSFadeNode, texture degrade
// and purges, CleanPools, the sky, the Pip-Boy mask, texture swaps, NiTexture::Create(path). r13_render_calls: the
// calls a plain cell never makes (an Interface3D renderer and a Scaleform movie of the probe's, LostDevice).
// See port/r13/render/notes.md.

#include <Windows.h>

#include <d3d11.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/common/CallSiteHook.h"
#include "core/common/CommonUtils.h"
#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DSites.h"
#include "core/probes/DWatches.h"
#include "core/re/DrawPass.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r13_render_targets
{
    namespace
    {
        using namespace d_common;
        using RE::BSGraphics::RendererData;
        using RE::BSGraphics::RenderTargetManager;
        using RE::BSGraphics::SetRenderTargetMode;

        constexpr std::uint32_t RGBA8 = 28; // DXGI_FORMAT_R8G8B8A8_UNORM
        constexpr std::uint32_t R24G8_TYPELESS = 44; // a stencil depth target's texture
        constexpr std::uint32_t WIDTH = 64;
        constexpr std::uint32_t HEIGHT = 32;
        constexpr std::uint16_t ON_DEMAND = 2; // persistency: made by Acquire, destroyed by Release
        constexpr std::uint8_t STENCIL = 0x5A;

        /**
         * The counters Renderer::CreateRenderTarget / CreateDepthStencilTarget take a new platform index from when their
         * queue of freed ones is empty (SweepProbes_files_render.cpp).
         */
        std::uint32_t colourCounter()
        {
            static REL::Relocation<std::uint32_t*> counter{ REL::VariantID(246975, 2666697, 0x388BADC) };
            return *counter;
        }

        std::uint32_t depthCounter()
        {
            static REL::Relocation<std::uint32_t*> counter{ REL::VariantID(1147687, 2666698, 0x388BB58) };
            return *counter;
        }

        /**
         * A manager's handle of a pooled target: the platform index, the references and the logical slot that owns it
         * (-1 free); VR 0x1DBBD31 makes one of 12 bytes as {-1, 0, -1}.
         */
        struct TargetHandle
        {
            std::int32_t platform;
            std::int32_t refs;
            std::int32_t owner;
        };

        bool isFree(const RE::BSGraphics::RenderTarget& a_target)
        {
            return !a_target.texture && !a_target.copyTexture && !a_target.rtView && !a_target.srView && !a_target.copySRView && !a_target.uaView;
        }

        bool isFree(const RE::BSGraphics::DepthStencilTarget& a_target)
        {
            for (std::size_t i = 0; i < 4; ++i) {
                if (a_target.dsView[i] || a_target.dsViewReadOnlyDepth[i] || a_target.dsViewReadOnlyStencil[i] || a_target.dsViewReadOnlyDepthStencil[i]) {
                    return false;
                }
            }
            return !a_target.texture && !a_target.srViewDepth && !a_target.srViewStencil;
        }

        /**
         * Whether the platform maker has an index inside its array: a freed one below the counter (slot 0 aside), else
         * the counter's own empty slot. Past the array it writes into whatever follows.
         */
        template <class Target>
        bool hasRoom(const Target* a_targets, const std::size_t a_size, const std::uint32_t a_counter)
        {
            for (std::uint32_t i = 1; i < std::min<std::size_t>(a_counter, a_size); ++i) {
                if (isFree(a_targets[i])) {
                    return true;
                }
            }
            return a_counter < a_size && isFree(a_targets[a_counter]);
        }

        // ---- a logical slot of the probe's own

        /**
         * A logical slot the probe took: its properties, persistency word as the engine had them, and the platform target
         * AcquireX made for it.
         */
        struct OwnSlot
        {
            bool depth = false;
            std::int32_t logical = -1;
            std::uint32_t platform = 0;
            std::array<std::byte, 0x20> kept{};
            std::uint16_t keptWord = 0;
            bool acquired = false;
        };

        std::int32_t logicalColours()
        {
            return static_cast<std::int32_t>(std::size(RenderTargetManager::GetSingleton()->renderTargetData));
        }

        std::int32_t logicalDepths()
        {
            return static_cast<std::int32_t>(std::size(RenderTargetManager::GetSingleton()->depthStencilTargetData));
        }

        std::byte* propertiesOf(const bool a_depth, const std::int32_t a_logical)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            if (a_depth) {
                return reinterpret_cast<std::byte*>(const_cast<RE::BSGraphics::DepthStencilTargetProperties*>(&manager->GetDepthStencilTargetData(a_logical)));
            }
            return reinterpret_cast<std::byte*>(&manager->renderTargetData[a_logical]);
        }

        // a depth slot's properties are 4 bytes longer from 1.10.984 on, the first 0x18 as 1.10.163's
        std::size_t propertiesSize(const bool a_depth)
        {
            return a_depth ? (REL::Module::IsNG() ? 0x1C : 0x18) : sizeof(RE::BSGraphics::RenderTargetProperties);
        }

        bool isAcquired(const bool a_depth, const std::int32_t a_logical)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            return a_depth ? manager->QIsAcquiredDepthStencil(a_logical) : manager->QIsAcquiredRenderTarget(a_logical);
        }

        /**
         * A free logical slot for the probe: preferably one the engine never sized (it never uses it), else a free one
         * that isn't dedicated (the probe takes it only within one draw job). Slots in a_taken are skipped.
         */
        std::int32_t findSlot(const bool a_depth, const std::vector<std::int32_t>& a_taken, bool& a_unsized)
        {
            const auto count = a_depth ? logicalDepths() : logicalColours();
            auto* words = a_depth ? RenderTargetManager::GetDepthStencilTargetPersistency() : RenderTargetManager::GetRenderTargetPersistency();
            auto* handles = a_depth ? RenderTargetManager::GetDepthStencilTargetHandles() : RenderTargetManager::GetRenderTargetHandles();
            std::int32_t fallback = -1;
            for (std::int32_t i = count - 1; i > 0; --i) {
                if (std::ranges::find(a_taken, i) != a_taken.end() || isAcquired(a_depth, i) || handles[i] == ~std::uintptr_t{ 0 }) {
                    continue;
                }
                const auto* properties = reinterpret_cast<const std::uint32_t*>(propertiesOf(a_depth, i));
                if (properties[0] == 0 && properties[1] == 0 && handles[i] == 0 && words[i] == 0) {
                    a_unsized = true;
                    return i;
                }
                if (fallback < 0) {
                    fallback = i;
                }
            }
            a_unsized = false;
            return fallback;
        }

        /**
         * Takes a free logical slot, gives it a_properties (a_size bytes) and the on-demand mode, and acquires it: the
         * manager has Renderer::Create*Target make a platform target of those properties. Answers why not.
         */
        std::optional<std::string> acquireOwn(Context& ctx, OwnSlot& a_slot, const bool a_depth, const void* a_properties, const std::size_t a_size,
            std::vector<std::int32_t>& a_taken, const char* a_name)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            auto& data = RendererData::GetSingleton()->renderTargets;
            auto& depths = RendererData::GetSingleton()->depthStencilTargets;
            const bool room = a_depth ? hasRoom(depths, std::size(depths), depthCounter()) : hasRoom(data, std::size(data), colourCounter());
            if (!room) {
                return std::format("{}: no free platform {} slot (counter {})", a_name, a_depth ? "depth" : "colour", a_depth ? depthCounter() : colourCounter());
            }
            bool unsized = false;
            const auto logical = findSlot(a_depth, a_taken, unsized);
            if (logical < 0) {
                return std::format("{}: no free logical {} slot", a_name, a_depth ? "depth" : "colour");
            }
            a_slot.depth = a_depth;
            a_slot.logical = logical;
            a_taken.push_back(logical);
            auto* words = a_depth ? RenderTargetManager::GetDepthStencilTargetPersistency() : RenderTargetManager::GetRenderTargetPersistency();
            std::memcpy(a_slot.kept.data(), propertiesOf(a_depth, logical), propertiesSize(a_depth));
            a_slot.keptWord = words[logical];
            std::memcpy(propertiesOf(a_depth, logical), a_properties, a_size);
            words[logical] = ON_DEMAND;
            const bool before = isAcquired(a_depth, logical);
            if (a_depth) {
                manager->AcquireDepthStencil(logical);
            } else {
                manager->AcquireRenderTarget(logical);
            }
            a_slot.acquired = isAcquired(a_depth, logical);
            a_slot.platform = a_depth ? manager->GetPlatformTargetFromDepthStencilTarget(logical) : manager->GetPlatformTargetFromRenderTarget(logical);
            ID3D11Texture2D* texture = nullptr;
            if (a_slot.acquired && a_slot.platform < (a_depth ? std::size(depths) : std::size(data))) {
                texture = reinterpret_cast<ID3D11Texture2D*>(a_depth ? depths[a_slot.platform].texture : data[a_slot.platform].texture);
            }
            D3D11_TEXTURE2D_DESC desc{};
            if (texture) {
                texture->GetDesc(&desc);
            }
            ctx.note(std::format("{} slot", a_name),
                std::format("logical {} ({}) -> platform {}: {}x{} format {} mips {} bind {:#x}",
                    logical,
                    unsized ? "unsized" : "sized, free",
                    a_slot.platform,
                    desc.Width,
                    desc.Height,
                    static_cast<int>(desc.Format),
                    desc.MipLevels,
                    desc.BindFlags));
            if (before) {
                return std::format("{}: the free slot {} read acquired before AcquireX", a_name, logical);
            }
            if (!a_slot.acquired) {
                return std::format("{}: after Acquire{}({}) the slot doesn't read acquired", a_name, a_depth ? "DepthStencil" : "RenderTarget", logical);
            }
            if (!texture || desc.Width != WIDTH || desc.Height != HEIGHT) {
                return std::format("{}: Acquire{}({}) gave platform {} no {}x{} texture",
                    a_name,
                    a_depth ? "DepthStencil" : "RenderTarget",
                    logical,
                    a_slot.platform,
                    WIDTH,
                    HEIGHT);
            }
            return std::nullopt;
        }

        /**
         * Releases a slot acquireOwn took, which destroys its platform target, and puts the slot's properties and
         * persistency back. Answers why the release didn't hold.
         */
        std::optional<std::string> releaseOwn(Context& ctx, OwnSlot& a_slot, const char* a_name)
        {
            if (a_slot.logical < 0) {
                return std::nullopt;
            }
            auto* manager = RenderTargetManager::GetSingleton();
            std::optional<std::string> why;
            if (a_slot.acquired) {
                if (a_slot.depth) {
                    manager->ReleaseDepthStencil(a_slot.logical);
                } else {
                    manager->ReleaseRenderTarget(a_slot.logical);
                }
                const bool still = isAcquired(a_slot.depth, a_slot.logical);
                const bool freed = a_slot.depth ? isFree(RendererData::GetSingleton()->depthStencilTargets[a_slot.platform])
                                                : isFree(RendererData::GetSingleton()->renderTargets[a_slot.platform]);
                ctx.note(std::format("{} released", a_name), std::format("acquired {}, platform {} {}", still, a_slot.platform, freed ? "empty" : "still set"));
                if (still) {
                    why = std::format("{}: after Release{}({}) the slot still reads acquired", a_name, a_slot.depth ? "DepthStencil" : "RenderTarget", a_slot.logical);
                } else if (!freed) {
                    why = std::format("{}: Release{}({}) left platform {} made", a_name, a_slot.depth ? "DepthStencil" : "RenderTarget", a_slot.logical, a_slot.platform);
                }
            }
            std::memcpy(propertiesOf(a_slot.depth, a_slot.logical), a_slot.kept.data(), propertiesSize(a_slot.depth));
            (a_slot.depth ? RenderTargetManager::GetDepthStencilTargetPersistency() : RenderTargetManager::GetRenderTargetPersistency())[a_slot.logical] = a_slot.keptWord;
            a_slot.logical = -1;
            return why;
        }

        RE::BSGraphics::RenderTargetProperties colourProperties(const bool a_mips, const bool a_unordered, const bool a_copyable)
        {
            RE::BSGraphics::RenderTargetProperties properties{};
            properties.width = WIDTH;
            properties.height = HEIGHT;
            properties.format = static_cast<RE::BSGraphics::Format>(RGBA8);
            properties.multiSample = 1;
            properties.copyable = a_copyable;
            properties.supportUnorderedAccess = a_unordered;
            properties.allowMipGeneration = a_mips;
            properties.mipLevel = -1; // a texture of its own (else views of textureTarget's)
            return properties;
        }

        RE::BSGraphics::DepthStencilTargetProperties depthProperties()
        {
            RE::BSGraphics::DepthStencilTargetProperties properties{};
            properties.width = WIDTH;
            properties.height = HEIGHT;
            properties.arraySize = 1;
            properties.multiSample = 1;
            properties.alias = -1;
            properties.sampleable = true;
            properties.stencil = true; // R24G8: a stencil view and a read-only stencil view
            return properties;
        }

        // ---- D3D11 reads

        /**
         * Texel (a_x, a_y) of mip a_mip of a_texture, through a staging copy of the whole subresource (a depth stencil
         * texture can only be copied whole). Four bytes: RGBA8, or R24G8 with the stencil in the last.
         */
        std::optional<std::array<std::uint8_t, 4>> readTexel(const f4cf::render::DrawFrame& a_frame, ID3D11Texture2D* a_texture, const UINT a_mip = 0, const UINT a_x = 0,
            const UINT a_y = 0)
        {
            if (!a_texture) {
                return std::nullopt;
            }
            D3D11_TEXTURE2D_DESC desc{};
            a_texture->GetDesc(&desc);
            if (desc.SampleDesc.Count != 1 || a_mip >= desc.MipLevels) {
                return std::nullopt;
            }
            const auto levels = desc.MipLevels;
            desc.Width = (std::max)(1u, desc.Width >> a_mip);
            desc.Height = (std::max)(1u, desc.Height >> a_mip);
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.MiscFlags = 0;
            ID3D11Texture2D* staging = nullptr;
            if (FAILED(a_frame.device->CreateTexture2D(&desc, nullptr, &staging)) || !staging) {
                return std::nullopt;
            }
            a_frame.context->CopySubresourceRegion(staging, 0, 0, 0, 0, a_texture, D3D11CalcSubresource(a_mip, 0, levels), nullptr);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            std::optional<std::array<std::uint8_t, 4>> texel;
            if (SUCCEEDED(a_frame.context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
                std::array<std::uint8_t, 4> bytes{};
                const auto x = (std::min)(a_x, desc.Width - 1);
                const auto y = (std::min)(a_y, desc.Height - 1);
                std::memcpy(bytes.data(), static_cast<const std::uint8_t*>(mapped.pData) + y * mapped.RowPitch + x * 4, 4);
                a_frame.context->Unmap(staging, 0);
                texel = bytes;
            }
            staging->Release();
            return texel;
        }

        std::uint8_t unorm(const float a_value)
        {
            return static_cast<std::uint8_t>(a_value * 255.0F + 0.5F);
        }

        bool closeTo(const std::uint8_t a_got, const float a_want)
        {
            return std::abs(static_cast<int>(a_got) - static_cast<int>(unorm(a_want))) <= 2;
        }

        bool isColour(const std::optional<std::array<std::uint8_t, 4>>& a_texel, const std::array<float, 4>& a_colour)
        {
            return a_texel && closeTo((*a_texel)[0], a_colour[0]) && closeTo((*a_texel)[1], a_colour[1]) && closeTo((*a_texel)[2], a_colour[2]);
        }

        std::string text(const std::optional<std::array<std::uint8_t, 4>>& a_texel)
        {
            return a_texel ? std::format("{} {} {} {}", (*a_texel)[0], (*a_texel)[1], (*a_texel)[2], (*a_texel)[3]) : "unread";
        }

        template <class T>
        void* holder(T* a_object)
        {
            return static_cast<void*>(a_object);
        }

        /**
         * The view D3D11 has in one shader-resource slot of a stage (its reference given back at once).
         */
        void* resourceView(ID3D11DeviceContext* a_context, void (STDMETHODCALLTYPE ID3D11DeviceContext::*a_get)(UINT, UINT, ID3D11ShaderResourceView**), const UINT a_slot)
        {
            ID3D11ShaderResourceView* view = nullptr;
            (a_context->*a_get)(a_slot, 1, &view);
            if (view) {
                view->Release();
            }
            return view;
        }

        /**
         * The colour and depth views D3D11's output merger has (their references given back at once).
         */
        std::pair<void*, void*> outputViews(ID3D11DeviceContext* a_context)
        {
            ID3D11RenderTargetView* colour = nullptr;
            ID3D11DepthStencilView* depth = nullptr;
            a_context->OMGetRenderTargets(1, &colour, &depth);
            if (colour) {
                colour->Release();
            }
            if (depth) {
                depth->Release();
            }
            return { colour, depth };
        }

        void clearView(const f4cf::render::DrawFrame& a_frame, REX::W32::ID3D11RenderTargetView* a_view, const std::array<float, 4>& a_colour)
        {
            a_frame.context->ClearRenderTargetView(reinterpret_cast<ID3D11RenderTargetView*>(a_view), a_colour.data());
        }

        // ---- the engine's state around a job

        /**
         * The current context's whole shadow state, kept before a job and copied back after it, then marked changed so the
         * engine's next draw sets everything again. The bench builds have no cross build, so the size is the runtime's.
         */
        struct ShadowKeep
        {
            std::vector<std::byte> bytes;
            RE::BSGraphics::Context* context = nullptr;

            void save()
            {
                context = RE::BSGraphics::GetCurrentContext();
                bytes.resize(sizeof(RE::BSGraphics::RendererShadowState));
                std::memcpy(bytes.data(), &context->shadowState, bytes.size());
            }

            void restore() const
            {
                std::memcpy(&context->shadowState, bytes.data(), bytes.size());
                context->shadowState.Invalidate();
            }
        };

        /**
         * Geometry of the world with an effect shader and its first pass's shaders, as D/draw-state finds it: a draw of no
         * triangles with these makes the renderer apply its shadow state to D3D11.
         */
        struct Drawable
        {
            RE::BSGraphics::TriShape* shape = nullptr;
            RE::BSGraphics::VertexShader* vertex = nullptr;
            RE::BSGraphics::PixelShader* pixel = nullptr;
        };

        std::optional<Drawable> findDrawable()
        {
            std::optional<Drawable> found;
            const std::function<void(RE::NiAVObject*)> walk = [&](RE::NiAVObject* a_object) {
                if (!a_object || found) {
                    return;
                }
                if (auto* geometry = a_object->IsGeometry()) {
                    auto& data = geometry->GetRuntimeData();
                    auto* property = static_cast<RE::NiProperty*>(data.properties[1].get());
                    auto* shape = reinterpret_cast<RE::BSGraphics::TriShape*>(data.rendererData);
                    if (shape && className(property) == "BSEffectShaderProperty") {
                        auto* effect = static_cast<RE::BSEffectShaderProperty*>(property);
                        if (const auto* pass = reinterpret_cast<const std::byte*>(effect->renderPassList.passList)) {
                            auto* shader = *reinterpret_cast<RE::BSShader* const*>(pass + 0x08);
                            const auto& vertices = shader->GetMember(&RE::BSShader::vertexShaders);
                            const auto& pixels = shader->GetMember(&RE::BSShader::pixelShaders);
                            if (!vertices.empty() && !pixels.empty()) {
                                found = Drawable{ shape, *vertices.begin(), *pixels.begin() };
                            }
                        }
                    }
                }
                if (auto* node = a_object->IsNode()) {
                    for (auto& child : node->children) {
                        walk(child.get());
                    }
                }
            };
            walk(RE::Main::GetWorldRootNode());
            return found;
        }

        void flush(const Drawable& a_drawable)
        {
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            renderer->SetShaders(a_drawable.vertex, nullptr, nullptr, a_drawable.pixel);
            renderer->DrawTriShape(a_drawable.shape, 0, 0);
        }

        // ---- the probe's compute shader

        /**
         * A compute shader of the probe's, compiled with d3dcompiler_47.dll (Windows' own): u0 = (t2.r, t3, 0.25, 1) per
         * texel, so the target's unordered view gets the colour target's red and the depth target's depth.
         */
        ID3D11ComputeShader* makeComputeShader(ID3D11Device* a_device, std::string& a_why)
        {
            static constexpr char SOURCE[] =
                "Texture2D<float4> colour : register(t2);\n"
                "Texture2D<float> depth : register(t3);\n"
                "RWTexture2D<unorm float4> target : register(u0);\n"
                "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID)\n"
                "{ target[id.xy] = float4(colour[id.xy].r, depth[id.xy], 0.25, 1.0); }\n";
            using Compile = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**, ID3DBlob**);
            auto* module = LoadLibraryW(L"d3dcompiler_47.dll");
            auto* compile = module ? reinterpret_cast<Compile>(GetProcAddress(module, "D3DCompile")) : nullptr;
            if (!compile) {
                a_why = "d3dcompiler_47.dll's D3DCompile isn't there";
                return nullptr;
            }
            ID3DBlob* code = nullptr;
            ID3DBlob* errors = nullptr;
            const auto compiled = compile(SOURCE, sizeof(SOURCE) - 1, "REBenchProbeCS", nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, &errors);
            ID3D11ComputeShader* shader = nullptr;
            if (FAILED(compiled) || !code) {
                a_why = std::format("the probe's compute shader didn't compile: {}", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
            } else if (FAILED(a_device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader))) {
                a_why = "CreateComputeShader refused the probe's shader";
            }
            if (code) {
                code->Release();
            }
            if (errors) {
                errors->Release();
            }
            FreeLibrary(module);
            return shader;
        }

        // ---- R13/render-own-targets

        struct OwnTargetsState
        {
            std::optional<std::string> answer;
        };

        /**
         * The job: three colour targets (A with mips, B with an unordered view, C as A) and a stencil depth target D of the
         * probe's; the depth, stencil, compute, mips and copy bindings run on them and D3D11 shows the effect; the engine's
         * shadow state is put back and the four slots released. Every check is noted, the first that fails answers.
         */
        std::optional<std::string> ownTargetsJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto& colours = RendererData::GetSingleton()->renderTargets;
            auto& depths = RendererData::GetSingleton()->depthStencilTargets;
            auto* d3d = a_frame.context;
            std::optional<std::string> why;
            const auto expect = [&](const bool a_holds, std::string a_what) {
                if (!a_holds) {
                    ctx.note(std::format("check {}", ctx.notes().size()), a_what);
                    if (!why) {
                        why = std::move(a_what);
                    }
                }
            };
            const auto drawable = findDrawable();
            if (!drawable) {
                return "no effect geometry in the world to apply the state to D3D11 with";
            }
            std::string compileWhy;
            auto* computeShader = makeComputeShader(a_frame.device, compileWhy);

            ShadowKeep keep;
            keep.save();
            manager->SetEnableDynamicResolution(false);
            std::vector<std::int32_t> taken;
            OwnSlot a, b, c, d;
            const auto aProps = colourProperties(true, false, true);
            const auto bProps = colourProperties(false, true, false);
            const auto dProps = depthProperties();
            auto made = acquireOwn(ctx, a, false, &aProps, sizeof(aProps), taken, "A");
            if (!made) {
                made = acquireOwn(ctx, b, false, &bProps, sizeof(bProps), taken, "B");
            }
            if (!made) {
                made = acquireOwn(ctx, d, true, &dProps, sizeof(dProps), taken, "D");
            }
            // C only for CopyRenderTargetToRenderTargetCopy, which needs a twin of A: its absence skips that check
            std::optional<std::string> cMade = made ? made : acquireOwn(ctx, c, false, &aProps, sizeof(aProps), taken, "C");
            if (made) {
                why = made;
            }
            if (!why) {
                auto& colourA = colours[a.platform];
                auto& colourB = colours[b.platform];
                auto& depthD = depths[d.platform];
                expect(colourB.uaView != nullptr, "B (supportUnorderedAccess) has no unordered access view");
                expect(depthD.srViewStencil && depthD.dsViewReadOnlyStencil[0], "D (stencil) has no stencil views");
                constexpr std::array<float, 4> P{ 0.25F, 0.5F, 0.75F, 1.0F };
                constexpr std::array<float, 4> Q{ 0.0F, 0.0F, 0.0F, 1.0F };
                constexpr std::array<float, 4> R{ 1.0F, 0.0F, 0.5F, 1.0F };
                clearView(a_frame, colourA.rtView, P);
                clearView(a_frame, colourB.rtView, Q);

                // SetCurrentDepthStencilTarget + SetClearStencil + ClearDepthStencil: the clear reaches D through the
                // shadow state's current depth target; D's first texel has depth 1 and the probe's stencil
                manager->SetCurrentRenderTarget(0, a.logical, SetRenderTargetMode::kNoClear);
                manager->SetCurrentDepthStencilTarget(d.logical, SetRenderTargetMode::kNoClear, 0);
                renderer->SetClearStencil(STENCIL);
                renderer->ClearDepthStencil(3); // D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL
                const auto depthTexel = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(depthD.texture));
                ctx.note("D texel", text(depthTexel));
                expect(depthTexel && (*depthTexel)[3] == STENCIL, "after SetClearStencil(0x5A) and ClearDepthStencil D's stencil isn't 0x5A");
                expect(depthTexel && (*depthTexel)[0] == 0xFF && (*depthTexel)[1] == 0xFF && (*depthTexel)[2] == 0xFF, "after ClearDepthStencil D's depth isn't 1");

                // the next draw binds A and D's writable view
                manager->ApplyRenderTargets();
                flush(*drawable);
                auto [colour, depth] = outputViews(d3d);
                ctx.note("bound", std::format("colour {}, depth {}", colour == holder(colourA.rtView) ? "A" : "other", depth == holder(depthD.dsView[0]) ? "D" : "other"));
                expect(colour == holder(colourA.rtView), "after SetCurrentRenderTarget(A) and a draw D3D11 has another colour view");
                expect(depth == holder(depthD.dsView[0]), "after SetCurrentDepthStencilTarget(D) and a draw D3D11 has another depth view");

                // SetTextureStencil: the stencil view on the pixel stage, and the engine's read-only stencil view on the
                // output merger (shadow + 0x29) so both can be bound
                manager->SetTextureStencil(4, d.logical);
                flush(*drawable);
                const auto readOnly = outputViews(d3d).second;
                expect(resourceView(d3d, &ID3D11DeviceContext::PSGetShaderResources, 4) == holder(depthD.srViewStencil),
                    "after SetTextureStencil(4, D) and a draw pixel slot 4 isn't D's stencil view");
                expect(readOnly == holder(depthD.dsViewReadOnlyStencil[0]), "after SetTextureStencil(4, D) the draw didn't bind D's read-only stencil view");

                // the compute stage: A's view on t2, D's depth view on t3 (the engine then binds D read-only), B's unordered
                // view on u0, the probe's shader dispatched over the targets: B gets A's red and D's depth
                if (computeShader) {
                    manager->SetCurrentRenderTarget(0, -1, SetRenderTargetMode::kNoClear);
                    manager->SetCSTextureRenderTarget(2, a.logical, false);
                    manager->SetCSTextureDepthStencil(3, d.logical);
                    manager->SetCSUnorderedAccessTarget(0, b.logical);
                    RE::BSGraphics::ComputeShader shader{};
                    shader.shader = reinterpret_cast<REX::W32::ID3D11ComputeShader*>(computeShader);
                    renderer->RunComputeShader(&shader, WIDTH / 8, HEIGHT / 8, 1);
                    ID3D11ComputeShader* bound = nullptr;
                    d3d->CSGetShader(&bound, nullptr, nullptr);
                    if (bound) {
                        bound->Release();
                    }
                    ID3D11UnorderedAccessView* unordered = nullptr;
                    d3d->CSGetUnorderedAccessViews(0, 1, &unordered);
                    if (unordered) {
                        unordered->Release();
                    }
                    expect(bound == computeShader, "RunComputeShader didn't set its shader on the compute stage");
                    expect(holder(unordered) == holder(colourB.uaView), "SetCSUnorderedAccessTarget(0, B) didn't bind B's unordered view");
                    expect(resourceView(d3d, &ID3D11DeviceContext::CSGetShaderResources, 2) == holder(colourA.srView), "SetCSTextureRenderTarget(2, A) didn't bind A's view");
                    expect(resourceView(d3d, &ID3D11DeviceContext::CSGetShaderResources, 3) == holder(depthD.srViewDepth),
                        "SetCSTextureDepthStencil(3, D) didn't bind D's depth view");
                    const auto written = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(colourB.texture), 0, WIDTH / 2, HEIGHT / 2);
                    ctx.note("B after dispatch", text(written));
                    expect(written && closeTo((*written)[0], P[0]) && (*written)[1] >= 0xFD && closeTo((*written)[2], 0.25F),
                        "after RunComputeShader B doesn't hold A's red and D's depth");
                    // off the compute stage again before the targets go
                    ID3D11ShaderResourceView* const none[2]{};
                    ID3D11UnorderedAccessView* const noView = nullptr;
                    d3d->CSSetShaderResources(2, 2, none);
                    d3d->CSSetUnorderedAccessViews(0, 1, &noView, nullptr);
                    d3d->CSSetShader(nullptr, nullptr, 0);
                } else {
                    expect(false, compileWhy);
                }

                // GenerateMipsForRenderTarget: A's last mip gets the colour of its first
                D3D11_TEXTURE2D_DESC aDesc{};
                reinterpret_cast<ID3D11Texture2D*>(colourA.texture)->GetDesc(&aDesc);
                const auto lastMip = aDesc.MipLevels - 1;
                const auto mipBefore = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(colourA.texture), lastMip);
                manager->GenerateMipsForRenderTarget(a.logical);
                const auto mipAfter = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(colourA.texture), lastMip);
                ctx.note("A mips", std::format("{} levels; last before {}, after {}", aDesc.MipLevels, text(mipBefore), text(mipAfter)));
                expect(aDesc.MipLevels > 1, "A (allowMipGeneration) has one mip level");
                expect(aDesc.MipLevels > 1 && isColour(mipAfter, P), "after GenerateMipsForRenderTarget(A) its last mip isn't A's colour");

                // CopyRenderTargetToRenderTargetCopy(platform A, platform C): C's texture becomes A's, every mip
                if (!cMade) {
                    auto& colourC = colours[c.platform];
                    clearView(a_frame, colourC.rtView, Q);
                    auto* texture = reinterpret_cast<ID3D11Texture2D*>(colourC.texture);
                    texture->AddRef();
                    const auto refsBefore = texture->Release();
                    renderer->CopyRenderTargetToRenderTargetCopy(a.platform, c.platform);
                    texture->AddRef();
                    const auto refsAfter = texture->Release();
                    const auto copied = readTexel(a_frame, texture);
                    const auto copiedMip = readTexel(a_frame, texture, lastMip);
                    ctx.note("C after copy", std::format("{}; last mip {}; references {} -> {}", text(copied), text(copiedMip), refsBefore, refsAfter));
                    expect(isColour(copied, P) && isColour(copiedMip, P), "after CopyRenderTargetToRenderTargetCopy(A, C) C isn't A's colour");
                    if (refsAfter == refsBefore + 1) {
                        texture->Release(); // the GetResource reference the engine keeps (notes.md), so C's release frees it
                    }
                } else {
                    ctx.note("C", "not made (" + *cMade + "): CopyRenderTargetToRenderTargetCopy not called");
                }

                // ImageSpaceManager::Copy(A, B): the copy shader draws A over B
                clearView(a_frame, colourA.rtView, R);
                clearView(a_frame, colourB.rtView, Q);
                RE::ImageSpaceManager::Copy(a.logical, b.logical);
                const auto drawn = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(colourB.texture));
                const auto drawnMiddle = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(colourB.texture), 0, WIDTH / 2, HEIGHT / 2);
                ctx.note("B after ImageSpaceManager::Copy", std::format("{}; middle {}", text(drawn), text(drawnMiddle)));
                expect(isColour(drawn, R), "after ImageSpaceManager::Copy(A, B) B's first texel isn't A's colour");

                // the probe's views off the pixel stage
                ID3D11ShaderResourceView* const none[1]{};
                d3d->PSSetShaderResources(0, 1, none);
                d3d->PSSetShaderResources(4, 1, none);
            }
            keep.restore();
            manager->SetEnableDynamicResolution(true);
            if (computeShader) {
                computeShader->Release();
            }
            // releases: QIsAcquiredDepthStencil false again, the platform slots empty
            for (auto* slot : { &c, &d, &b, &a }) {
                const char* name = slot == &a ? "A" : slot == &b ? "B" : slot == &c ? "C" : "D";
                if (auto released = releaseOwn(ctx, *slot, name); released && !why) {
                    why = released;
                }
            }
            return why;
        }

        Step ownTargetsStep(Context& ctx)
        {
            return re::runInDrawPass(ctx, [&ctx](const f4cf::render::DrawFrame& a_frame) {
                return ownTargetsJob(ctx, a_frame);
            });
        }

        // ---- R13/render-cubemap: AcquireCubemap / ReleaseCubemap on the one logical cube slot

        /**
         * Whether logical cube 0 is dedicated: its platform cube made with the slot (ID set). The cube's CreateX (VR
         * 0x1DB98F0, AE 2277178) leaves the handle null for mode 1, where colour and depth write -1, so Acquire/Release
         * would increment a reference at null + 4 (VR 0x1DBBBE8 / 0x1DBB059): the probe gives the slot a handle of its own.
         */
        bool cubeDedicated(const std::int32_t a_id, const std::uintptr_t a_handle, const std::uint16_t a_word)
        {
            return a_id >= 0 && (a_handle == ~std::uintptr_t{ 0 } || (a_handle == 0 && (a_word & 0xFF) == 1));
        }

        /**
         * The job: logical cube 0, the only one on every runtime. Free and pooled with a free handle: the engine's own
         * handle; dedicated (handle -1, or null in mode 1 as the engine makes it): a handle of the probe's over the slot's
         * own platform cube, the slot made pooled for the call and put back. Acquire must give the slot the handle's
         * platform and the handle the slot as owner and a reference; Release must take both back. The platform target
         * must be a cube map texture.
         */
        std::optional<std::string> cubeJob(Context& ctx, const f4cf::render::DrawFrame&)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            auto& id = manager->GetMember(&RenderTargetManager::cubeMapRenderTargetID)[0];
            auto& word = RenderTargetManager::GetCubeMapRenderTargetPersistency()[0];
            auto& handle = RenderTargetManager::GetCubeMapRenderTargetHandles()[0];
            const auto& properties = manager->GetMember(&RenderTargetManager::cubeMapRenderTargetData)[0];
            ctx.note("slot 0", std::format("id {}, persistency {:#x}, handle {:#x}, {}x{}", static_cast<std::int32_t>(id), word, handle, properties.width, properties.height));
            TargetHandle own{ -1, 0, -1 };
            const auto keptId = id;
            const auto keptWord = word;
            const auto keptHandle = handle;
            TargetHandle* used = nullptr;
            if (cubeDedicated(static_cast<std::int32_t>(id), handle, word)) {
                own.platform = static_cast<std::int32_t>(id);
                handle = reinterpret_cast<std::uintptr_t>(&own);
                id = ~0u;
                word = 0;
                used = &own;
                ctx.note("route",
                    std::format("dedicated slot (handle {}): a handle of the probe's over its platform cube, the slot pooled for the two calls",
                        keptHandle ? "-1" : "null, mode 1"));
            } else {
                // cubeTakeable: pooled, free, no keep flag
                used = reinterpret_cast<TargetHandle*>(handle);
                ctx.note("route", "pooled slot: the engine's free handle");
            }
            const auto refs = used->refs;
            manager->AcquireCubemap(0);
            const auto gotId = static_cast<std::int32_t>(id);
            const auto gotOwner = used->owner;
            const auto gotRefs = used->refs;
            manager->ReleaseCubemap(0);
            const auto backId = static_cast<std::int32_t>(id);
            const auto backOwner = used->owner;
            const auto backRefs = used->refs;
            if (used == &own) {
                handle = keptHandle;
                word = keptWord;
                id = keptId;
            }
            ctx.note("acquired", std::format("id {}, owner {}, references {} -> {}", gotId, gotOwner, refs, gotRefs));
            ctx.note("released", std::format("id {}, owner {}, references {}", backId, backOwner, backRefs));
            auto* cubes =
                reinterpret_cast<RE::BSGraphics::CubeMapRenderTarget*>(reinterpret_cast<std::uintptr_t>(RendererData::GetSingleton()) + (REL::Module::IsVR() ? 0x3038 : 0x2500));
            D3D11_TEXTURE2D_DESC desc{};
            if (used->platform >= 0 && used->platform < 2 && cubes[used->platform].texture) {
                reinterpret_cast<ID3D11Texture2D*>(cubes[used->platform].texture)->GetDesc(&desc);
            }
            ctx.note("platform", std::format("{}: {}x{} x{} misc {:#x}", used->platform, desc.Width, desc.Height, desc.ArraySize, desc.MiscFlags));
            if (gotId != used->platform || gotOwner != 0 || gotRefs != refs + 1) {
                return "AcquireCubemap(0) didn't give slot 0 the handle's platform cube and the handle slot 0 as owner and a reference";
            }
            if (backId != -1 || backOwner != -1 || backRefs != refs) {
                return "ReleaseCubemap(0) didn't take the slot's platform cube, the handle's owner and its reference back";
            }
            if (desc.ArraySize != 6 || (desc.MiscFlags & D3D11_RESOURCE_MISC_TEXTURECUBE) == 0) {
                return "the platform cube the slot got isn't a cube map texture";
            }
            return std::nullopt;
        }

        struct CubeState
        {
            bool started = false;
            bool held = false;
        };

        /**
         * Whether logical cube 0 can be taken now: dedicated (the probe's handle) or pooled, free, without a keep flag,
         * with the engine's free handle.
         */
        bool cubeTakeable()
        {
            auto* manager = RenderTargetManager::GetSingleton();
            const auto id = static_cast<std::int32_t>(manager->GetMember(&RenderTargetManager::cubeMapRenderTargetID)[0]);
            const auto handle = RenderTargetManager::GetCubeMapRenderTargetHandles()[0];
            const auto word = RenderTargetManager::GetCubeMapRenderTargetPersistency()[0];
            if (cubeDedicated(id, handle, word)) {
                return true;
            }
            return handle != 0 && handle != ~std::uintptr_t{ 0 } && id < 0 && word == 0 && reinterpret_cast<const TargetHandle*>(handle)->owner == -1;
        }

        Step cubeStep(Context& ctx)
        {
            auto& state = ctx.state<CubeState>();
            if (!state.started) {
                // held by the engine for now: wait for its release
                if (!cubeTakeable()) {
                    if (ctx.frame() < 240) {
                        return Step::next();
                    }
                    return Step::skip(std::format("logical cube 0 stayed held or on demand (id {}, handle {:#x}, persistency {:#x}) for 240 frames",
                        static_cast<std::int32_t>(RenderTargetManager::GetSingleton()->GetMember(&RenderTargetManager::cubeMapRenderTargetID)[0]),
                        RenderTargetManager::GetCubeMapRenderTargetHandles()[0],
                        RenderTargetManager::GetCubeMapRenderTargetPersistency()[0]));
                }
                state.started = true;
            }
            const auto step = re::runInDrawPass(ctx, [&ctx, &state](const f4cf::render::DrawFrame& a_frame) -> std::optional<std::string> {
                if (!cubeTakeable()) {
                    state.held = true;
                    return std::nullopt;
                }
                return cubeJob(ctx, a_frame);
            });
            if (step.outcome == Step::Outcome::Pass && state.held) {
                return Step::skip("logical cube 0 was taken by the engine between the check and the draw pass");
            }
            return step;
        }

        // ---- R13/render-clipboard: CopyRenderTargetToClipboard, read through a retried OpenClipboard

        using ClipboardData = std::vector<std::pair<UINT, std::vector<std::uint8_t>>>;

        /**
         * Every global-memory format on the clipboard and its bytes, or nothing when another program holds it open.
         */
        std::optional<ClipboardData> saveClipboard()
        {
            if (!OpenClipboard(nullptr)) {
                return std::nullopt;
            }
            ClipboardData saved;
            for (UINT format = EnumClipboardFormats(0); format; format = EnumClipboardFormats(format)) {
                if (format == CF_BITMAP || format == CF_ENHMETAFILE || format == CF_METAFILEPICT || format == CF_PALETTE) {
                    continue;
                }
                if (auto* handle = GetClipboardData(format)) {
                    const auto size = GlobalSize(handle);
                    if (const auto* bytes = static_cast<const std::uint8_t*>(GlobalLock(handle)); bytes && size) {
                        saved.emplace_back(format, std::vector<std::uint8_t>(bytes, bytes + size));
                        GlobalUnlock(handle);
                    }
                }
            }
            CloseClipboard();
            return saved;
        }

        bool restoreClipboard(const ClipboardData& a_saved)
        {
            if (!OpenClipboard(nullptr)) {
                return false;
            }
            EmptyClipboard();
            for (const auto& [format, bytes] : a_saved) {
                if (auto* handle = GlobalAlloc(GMEM_MOVEABLE, bytes.size())) {
                    std::memcpy(GlobalLock(handle), bytes.data(), bytes.size());
                    GlobalUnlock(handle);
                    if (!SetClipboardData(format, handle)) {
                        GlobalFree(handle);
                    }
                }
            }
            CloseClipboard();
            return true;
        }

        struct ClipboardState
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            ClipboardData saved;
            DWORD sequenceBefore = 0;
            DWORD sequenceAfter = 0;
            HWND owner = nullptr;
            HWND window = nullptr;
            std::optional<std::string> jobWhy;
            std::optional<std::string> readWhy;
        };

        constexpr std::array<float, 4> CLIP_COLOUR{ 0.25F, 0.5F, 0.75F, 1.0F };

        std::optional<std::string> clipboardJob(Context& ctx, ClipboardState& a_state, const f4cf::render::DrawFrame& a_frame)
        {
            std::vector<std::int32_t> taken;
            OwnSlot target;
            const auto properties = colourProperties(false, false, false);
            auto why = acquireOwn(ctx, target, false, &properties, sizeof(properties), taken, "target");
            if (!why) {
                clearView(a_frame, RendererData::GetSingleton()->renderTargets[target.platform].rtView, CLIP_COLOUR);
                a_state.window = reinterpret_cast<HWND>(RendererData::GetSingleton()->renderWindow[0].hwnd);
                a_state.sequenceBefore = GetClipboardSequenceNumber();
                RenderTargetManager::GetSingleton()->CopyRenderTargetToClipboard(target.logical);
                a_state.sequenceAfter = GetClipboardSequenceNumber();
                a_state.owner = GetClipboardOwner();
            }
            if (auto released = releaseOwn(ctx, target, "target"); released && !why) {
                why = released;
            }
            return why;
        }

        /**
         * Judges a DIB the clipboard gave (a BITMAPINFOHEADER or V5 header, then the bottom-up BGR(A) pixels): the
         * target's size and colour. A V5 header holds its bit-field masks; a plain one has them after it.
         */
        void judgeDib(Context& ctx, const BITMAPINFOHEADER* a_info, const std::size_t a_size, const char* a_format, std::optional<std::string>& a_why)
        {
            const std::size_t masks = a_info->biSize == sizeof(BITMAPINFOHEADER) && a_info->biCompression == BI_BITFIELDS ? 12 : 0;
            const std::size_t offset = a_info->biSize + masks + static_cast<std::size_t>(a_info->biClrUsed) * 4;
            const auto* pixel = reinterpret_cast<const std::uint8_t*>(a_info) + offset;
            const bool hasPixel = (a_info->biBitCount == 24 || a_info->biBitCount == 32) && offset + 3 <= a_size;
            ctx.note("clipboard",
                std::format("{}: header {} bytes, {}x{} {} bits, compression {}, first pixel {}",
                    a_format,
                    a_info->biSize,
                    a_info->biWidth,
                    a_info->biHeight,
                    a_info->biBitCount,
                    a_info->biCompression,
                    hasPixel ? std::format("{} {} {}", pixel[2], pixel[1], pixel[0]) : "unread"));
            if (static_cast<std::uint32_t>(a_info->biWidth) != WIDTH || static_cast<std::uint32_t>(std::abs(a_info->biHeight)) != HEIGHT) {
                a_why = std::format("the clipboard's {} isn't the target's 64x32", a_format);
            } else if (!hasPixel || !closeTo(pixel[2], CLIP_COLOUR[0]) || !closeTo(pixel[1], CLIP_COLOUR[1]) || !closeTo(pixel[0], CLIP_COLOUR[2])) {
                a_why = std::format("the clipboard's {} isn't the target's colour", a_format);
            }
        }

        /**
         * Reads a global-memory DIB format and judges it; false when it isn't there or doesn't lock.
         */
        bool readDibFormat(Context& ctx, const UINT a_format, const char* a_name, std::optional<std::string>& a_why)
        {
            auto* handle = GetClipboardData(a_format);
            if (!handle) {
                return false;
            }
            const auto size = GlobalSize(handle);
            const auto* info = static_cast<const BITMAPINFOHEADER*>(GlobalLock(handle));
            if (!info) {
                return false;
            }
            if (size >= sizeof(BITMAPINFOHEADER)) {
                judgeDib(ctx, info, size, a_name, a_why);
            } else {
                a_why = std::format("the clipboard's {} has {} bytes, no bitmap header", a_name, size);
            }
            GlobalUnlock(handle);
            return true;
        }

        /**
         * Reads Windows' CF_BITMAP (synthesized from the CF_DIB) through GetDIBits as a 32-bit bottom-up DIB and judges
         * it; false when it isn't there or doesn't read.
         */
        bool readBitmapFormat(Context& ctx, std::optional<std::string>& a_why)
        {
            auto* bitmap = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
            BITMAP object{};
            if (!bitmap || !GetObjectW(bitmap, sizeof(object), &object)) {
                return false;
            }

            // room for a colour table GetDIBits may write after the header
            struct
            {
                BITMAPINFOHEADER header;
                std::array<RGBQUAD, 256> colours;
            } request{};

            request.header.biSize = sizeof(BITMAPINFOHEADER);
            request.header.biWidth = object.bmWidth;
            request.header.biHeight = object.bmHeight;
            request.header.biPlanes = 1;
            request.header.biBitCount = 32;
            request.header.biCompression = BI_RGB;
            std::vector<std::uint8_t> row(static_cast<std::size_t>((std::max)(object.bmWidth, 1L)) * 4);
            auto* screen = GetDC(nullptr);
            const auto lines = GetDIBits(screen, bitmap, 0, 1, row.data(), reinterpret_cast<BITMAPINFO*>(&request), DIB_RGB_COLORS);
            ReleaseDC(nullptr, screen);
            if (lines != 1) {
                return false;
            }

            // the bitmap's size and its bottom row's first pixel as a DIB with no colour table
            struct
            {
                BITMAPINFOHEADER header;
                std::array<std::uint8_t, 4> pixel;
            } dib{};

            dib.header = request.header;
            dib.header.biWidth = object.bmWidth;
            dib.header.biHeight = object.bmHeight;
            dib.header.biBitCount = 32;
            dib.header.biCompression = BI_RGB;
            dib.header.biClrUsed = 0;
            std::memcpy(dib.pixel.data(), row.data(), 4);
            judgeDib(ctx, &dib.header, sizeof(dib), "CF_BITMAP", a_why);
            return true;
        }

        /**
         * Reads the bitmap the engine put on the clipboard: its CF_DIB, else Windows' CF_DIBV5 or CF_BITMAP of it. In the
         * game's own process GetClipboardData(CF_DIB) gives back the handle the engine passed SetClipboardData, which the
         * engine GlobalFrees right after (VR 0x1D9DD60): it doesn't lock, the formats Windows synthesizes from its copy
         * do. Answers whether the clipboard could be opened; a_why gets what didn't hold.
         */
        bool readClipboard(Context& ctx, std::optional<std::string>& a_why)
        {
            if (!OpenClipboard(nullptr)) {
                return false;
            }
            if (auto* handle = GetClipboardData(CF_DIB)) {
                const auto flags = GlobalFlags(handle);
                const auto size = GlobalSize(handle);
                const bool freed = flags == GMEM_INVALID_HANDLE;
                ctx.note("CF_DIB",
                    std::format("handle {:p}, {} bytes, flags {:#x}{}",
                        static_cast<void*>(handle),
                        size,
                        flags,
                        freed ? " (freed: the engine's GlobalFree of the handle it set)" : ""));
                if (freed || !readDibFormat(ctx, CF_DIB, "CF_DIB", a_why)) {
                    if (!readDibFormat(ctx, CF_DIBV5, "CF_DIBV5", a_why) && !readBitmapFormat(ctx, a_why)) {
                        a_why = "the clipboard's CF_DIB couldn't be locked and Windows gave no CF_DIBV5 or CF_BITMAP of it";
                    }
                }
            } else {
                a_why = "CopyRenderTargetToClipboard left no CF_DIB on the clipboard";
            }
            CloseClipboard();
            return true;
        }

        Step clipboardStep(Context& ctx)
        {
            auto& state = ctx.state<ClipboardState>();
            ++state.since;
            switch (state.phase) {
            case 0:
                // the user's clipboard first: another program may hold it open for a moment
                if (auto saved = saveClipboard()) {
                    state.saved = std::move(*saved);
                    state.phase = 1;
                    state.since = 0;
                } else if (state.since > 60) {
                    return Step::skip("the clipboard stayed open by another program for 60 frames: nothing called");
                }
                return Step::next();
            case 1: {
                const auto step = re::runInDrawPass(ctx, [&ctx, &state](const f4cf::render::DrawFrame& a_frame) -> std::optional<std::string> {
                    state.jobWhy = clipboardJob(ctx, state, a_frame);
                    return std::nullopt;
                });
                if (step.outcome == Step::Outcome::Next) {
                    return step;
                }
                if (step.outcome == Step::Outcome::Fail && !state.jobWhy) {
                    state.jobWhy = step.message;
                }
                ctx.note("sequence", std::format("{} -> {}", state.sequenceBefore, state.sequenceAfter));
                ctx.note("owner", std::format("{:p} (render window {:p})", static_cast<void*>(state.owner), static_cast<void*>(state.window)));
                state.phase = state.jobWhy ? 3 : 2;
                state.since = 0;
                return Step::next();
            }
            case 2:
                // the engine closed the clipboard; a listener of another program may open it right after the change
                if (!readClipboard(ctx, state.readWhy)) {
                    if (state.since <= 120) {
                        return Step::next();
                    }
                    state.readWhy = "the clipboard stayed open by another program for 120 frames after the call";
                }
                state.phase = 3;
                state.since = 0;
                return Step::next();
            default:
                if (!restoreClipboard(state.saved)) {
                    if (state.since <= 120) {
                        return Step::next();
                    }
                    ctx.note("restore", "the clipboard stayed open by another program: not put back");
                }
                if (state.jobWhy) {
                    return Step::fail(*state.jobWhy);
                }
                if (state.sequenceAfter == state.sequenceBefore) {
                    return Step::fail("CopyRenderTargetToClipboard didn't change the clipboard (its sequence number stayed)");
                }
                if (state.owner != state.window) {
                    return Step::fail("after CopyRenderTargetToClipboard the clipboard's owner isn't the game's render window");
                }
                return state.readWhy ? Step::fail(*state.readWhy) : Step::pass();
            }
        }
    }

    REBENCH_PROBE("R13", "render-own-targets", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "in the draw pass, on targets of the probe's (free logical slots set on demand): Acquire/Release/QIsAcquired DepthStencil, "
                           "SetCurrentDepthStencilTarget, SetClearStencil + ClearDepthStencil (read back), SetTextureStencil, the SetCS* binders with RunComputeShader "
                           "(the probe's compute shader writes the unordered view), GenerateMips, CopyRenderTargetToRenderTargetCopy, ImageSpaceManager::Copy" },
        ownTargetsStep);

    REBENCH_PROBE("R13", "render-cubemap", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "in the draw pass: AcquireCubemap / ReleaseCubemap on logical cube 0 give and take its handle's platform cube, owner and reference "
                           "(the engine's dedicated cube has a null handle: the probe's own handle, the slot pooled for the two calls)" },
        cubeStep);

    REBENCH_PROBE("R13", "render-clipboard", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 500,
            .description = "CopyRenderTargetToClipboard on a target of the probe's: the clipboard's sequence and owner change, its CF_DIB has the target's size and "
                           "colour (read with retries; through Windows' CF_DIBV5 or CF_BITMAP when the engine's freed CF_DIB handle doesn't lock); the user's "
                           "clipboard put back" },
        clipboardStep);
}

namespace re_bench::probe::r13_render_dynamic
{
    namespace
    {
        using namespace d_common;
        using RE::BSGraphics::Renderer;

        /**
         * What a draw needs: a geometry's renderer data and a vertex and a pixel shader of the shader its first pass names
         * (as D/draw-state finds it: shader + 8 of the pass, an effect shader property's pass list).
         */
        struct Drawable
        {
            RE::BSGraphics::TriShape* shape = nullptr;
            RE::BSGraphics::VertexShader* vertex = nullptr;
            RE::BSGraphics::PixelShader* pixel = nullptr;
        };

        /**
         * The first effect-shader geometry under the world root with renderer data and a pass whose shader has both a
         * vertex and a pixel shader (DRenderProbes.cpp's findDrawable).
         */
        std::optional<Drawable> findDrawable()
        {
            std::optional<Drawable> found;
            const std::function<void(RE::NiAVObject*)> walk = [&](RE::NiAVObject* a_object) {
                if (!a_object || found) {
                    return;
                }
                if (auto* geometry = a_object->IsGeometry()) {
                    auto& data = geometry->GetRuntimeData();
                    auto* property = static_cast<RE::NiProperty*>(data.properties[1].get());
                    auto* shape = reinterpret_cast<RE::BSGraphics::TriShape*>(data.rendererData);
                    if (shape && className(property) == "BSEffectShaderProperty") {
                        auto* effect = static_cast<RE::BSEffectShaderProperty*>(property);
                        if (const auto* pass = reinterpret_cast<const std::byte*>(effect->renderPassList.passList)) {
                            auto* shader = *reinterpret_cast<RE::BSShader* const*>(pass + 0x08);
                            const auto& vertices = shader->GetMember(&RE::BSShader::vertexShaders);
                            const auto& pixels = shader->GetMember(&RE::BSShader::pixelShaders);
                            if (!vertices.empty() && !pixels.empty()) {
                                found = Drawable{ shape, *vertices.begin(), *pixels.begin() };
                            }
                        }
                    }
                }
                if (auto* node = a_object->IsNode()) {
                    for (auto& child : node->children) {
                        walk(child.get());
                    }
                }
            };
            walk(RE::Main::GetWorldRootNode());
            return found;
        }

        /**
         * a_size bytes of quiet NaNs, each dword different (seed in bits 12-21, index in 0-11): every float is a NaN and
         * every dword's high half a half-float NaN, so a position read from them is NaN and the rasterizer drops it.
         */
        std::vector<std::uint8_t> nanPattern(const std::size_t a_size, const std::uint32_t a_seed)
        {
            std::vector<std::uint8_t> bytes(a_size);
            for (std::size_t i = 0; i + 4 <= a_size; i += 4) {
                const std::uint32_t value = 0x7FC00000u | ((a_seed & 0x3FFu) << 12) | (static_cast<std::uint32_t>(i / 4) & 0xFFFu);
                std::memcpy(bytes.data() + i, &value, 4);
            }
            return bytes;
        }

        D3D11_BUFFER_DESC bufferDesc(ID3D11Buffer* a_buffer)
        {
            D3D11_BUFFER_DESC desc{};
            if (a_buffer) {
                a_buffer->GetDesc(&desc);
            }
            return desc;
        }

        /**
         * a_size bytes of a_buffer from a_offset, copied on the GPU into a staging buffer of the probe's and mapped.
         */
        std::optional<std::vector<std::uint8_t>> readBuffer(const f4cf::render::DrawFrame& a_frame, ID3D11Buffer* a_buffer, const std::uint32_t a_offset,
            const std::uint32_t a_size)
        {
            if (!a_buffer || a_offset + a_size > bufferDesc(a_buffer).ByteWidth) {
                return std::nullopt;
            }
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = a_size;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            ID3D11Buffer* staging = nullptr;
            if (FAILED(a_frame.device->CreateBuffer(&desc, nullptr, &staging)) || !staging) {
                return std::nullopt;
            }
            const D3D11_BOX box{ a_offset, 0, 0, a_offset + a_size, 1, 1 };
            a_frame.context->CopySubresourceRegion(staging, 0, 0, 0, 0, a_buffer, 0, &box);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            std::optional<std::vector<std::uint8_t>> bytes;
            if (SUCCEEDED(a_frame.context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
                const auto* data = static_cast<const std::uint8_t*>(mapped.pData);
                bytes = std::vector<std::uint8_t>(data, data + a_size);
                a_frame.context->Unmap(staging, 0);
            }
            staging->Release();
            return bytes;
        }

        /**
         * The input assembler's state as D3D11 has it: two vertex buffer slots, the index buffer and the topology. The
         * pointers are only compared, so the references the getters add are released at once.
         */
        struct InputState
        {
            std::array<ID3D11Buffer*, 2> buffers{};
            std::array<UINT, 2> strides{};
            std::array<UINT, 2> offsets{};
            ID3D11Buffer* indexBuffer = nullptr;
            DXGI_FORMAT indexFormat = DXGI_FORMAT_UNKNOWN;
            UINT indexOffset = 0;
            D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
            ID3D11InputLayout* layout = nullptr;
        };

        InputState readInput(const f4cf::render::DrawFrame& a_frame)
        {
            InputState state;
            a_frame.context->IAGetVertexBuffers(0, 2, state.buffers.data(), state.strides.data(), state.offsets.data());
            a_frame.context->IAGetIndexBuffer(&state.indexBuffer, &state.indexFormat, &state.indexOffset);
            a_frame.context->IAGetPrimitiveTopology(&state.topology);
            a_frame.context->IAGetInputLayout(&state.layout);
            for (auto* buffer : state.buffers) {
                if (buffer) {
                    buffer->Release();
                }
            }
            if (state.indexBuffer) {
                state.indexBuffer->Release();
            }
            if (state.layout) {
                state.layout->Release();
            }
            return state;
        }

        /**
         * Marks the current context's shadow state changed: the draw host restores D3D11 behind the engine's back, so the
         * shadow state may hold a topology or layout D3D11 no longer has; the next draw then sets every state again.
         */
        void invalidate()
        {
            if (auto* context = RE::BSGraphics::GetCurrentContext()) {
                context->shadowState.Invalidate();
            }
        }

        /**
         * The vertex shader the current context's shadow state holds (+0x688 on every runtime: SetShaders writes it,
         * OG 894905 / VR 0x1D92C00; DrawParticleShaderTriShape reads it, OG 611952 / VR 0x1D8F4B0).
         */
        const void* currentVertexShader()
        {
            auto* context = RE::BSGraphics::GetCurrentContext();
            return context ? *reinterpret_cast<void* const*>(reinterpret_cast<const std::byte*>(&context->shadowState) + 0x688) : nullptr;
        }

        std::string hex(const void* a_pointer)
        {
            return std::format("{:p}", a_pointer);
        }

        struct Judge
        {
            std::optional<std::string> why;

            void expect(const bool a_holds, std::string a_what)
            {
                if (!why && !a_holds) {
                    why = std::move(a_what);
                }
            }
        };

        // ---- R13/render-dynamic-tri: MapDynamicTriShapeDynamicData, UnmapDynamicTriShapeDynamicData, DrawDynamicTriShape

        std::optional<std::string> dynamicTriJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            const auto drawable = findDrawable();
            if (!drawable) {
                return "no effect geometry with a pass and shaders in the world to draw with";
            }
            auto* renderer = Renderer::GetSingleton();
            // the drawable's own vertex layout, so the input layout the draw needs is one the engine already made for its
            // shaders; its vertex stride is the first nibble (dwords), the dynamic stream's the second
            const auto desc = drawable->shape->vertexDesc.desc;
            const auto stride = static_cast<std::uint32_t>((desc << 2) & 0x3C);
            const auto dynamicStride = static_cast<std::uint32_t>((desc >> 2) & 0x3C);
            ctx.note("desc", std::format("{:#x}: stride {}, dynamic stride {}", desc, stride, dynamicStride));
            if (stride == 0) {
                return "the drawable's vertex layout has no stride";
            }
            auto vertices = nanPattern(stride * 3, 1);
            std::array<std::uint16_t, 3> indices{ 0, 1, 2 };
            auto* dynamic = renderer->CreateDynamicTriShape(vertices.data(), static_cast<std::uint32_t>(vertices.size()), desc, 3, indices.data(), 3);
            if (!dynamic) {
                return "CreateDynamicTriShape gave nothing";
            }
            auto* view = reinterpret_cast<RE::BSGraphics::TriShape*>(dynamic);
            Judge judge;
            // Map with no geometry: a_size bytes of the renderer's shared dynamic vertex ring (OG 732935 / VR 0x1D8F220)
            constexpr std::uint32_t SIZE = 0x60;
            const auto written = nanPattern(SIZE, 2);
            RE::BSGraphics::DynamicTriShapeDrawData drawData{};
            auto* target = static_cast<std::uint8_t*>(renderer->MapDynamicTriShapeDynamicData(nullptr, dynamic, drawData, SIZE));
            auto* ring = reinterpret_cast<ID3D11Buffer*>(drawData.buffer);
            const auto ringDesc = bufferDesc(ring);
            ctx.note("map",
                std::format("returned {}, buffer {} ({} bytes, usage {}, bind {:#x}), offset {}",
                    hex(target),
                    hex(ring),
                    ringDesc.ByteWidth,
                    static_cast<int>(ringDesc.Usage),
                    ringDesc.BindFlags,
                    drawData.offset));
            judge.expect(target && ring, "MapDynamicTriShapeDynamicData gave no pointer or no buffer");
            judge.expect(!ring || (ringDesc.Usage == D3D11_USAGE_DYNAMIC && (ringDesc.BindFlags & D3D11_BIND_VERTEX_BUFFER) != 0),
                "the buffer Map put in the draw data isn't a dynamic vertex buffer");
            judge.expect(!ring || drawData.offset + SIZE <= ringDesc.ByteWidth, "the offset Map gave is past the buffer's end");
            if (target && ring) {
                std::memcpy(target, written.data(), SIZE);
                renderer->UnmapDynamicTriShapeDynamicData(dynamic, drawData);
                // after Unmap the GPU copy sees what was written through Map's pointer, at Map's offset
                const auto back = readBuffer(a_frame, ring, drawData.offset, SIZE);
                judge.expect(back && *back == written, "the buffer doesn't hold, at Map's offset, the bytes written through Map's pointer after Unmap");

                // Draw: the shape's vertex buffer in slot 0, the draw data's in slot 1, the shape's index buffer, a list
                invalidate();
                renderer->SetShaders(drawable->vertex, nullptr, nullptr, drawable->pixel);
                renderer->DrawDynamicTriShape(dynamic, drawData, 0, 1);
                const auto input = readInput(a_frame);
                ctx.note("draw",
                    std::format("slot 0 {} stride {} offset {}, slot 1 {} stride {} offset {}, index {} format {} offset {}, topology {}",
                        hex(input.buffers[0]),
                        input.strides[0],
                        input.offsets[0],
                        hex(input.buffers[1]),
                        input.strides[1],
                        input.offsets[1],
                        hex(input.indexBuffer),
                        static_cast<int>(input.indexFormat),
                        input.indexOffset,
                        static_cast<int>(input.topology)));
                judge.expect(input.buffers[0] == reinterpret_cast<ID3D11Buffer*>(view->vertexBuffer->buffer) && input.strides[0] == stride &&
                                 input.offsets[0] == view->vertexBuffer->dataOffset,
                    "after DrawDynamicTriShape slot 0 isn't the shape's vertex buffer at its stride and offset");
                judge.expect(input.buffers[1] == ring && input.strides[1] == dynamicStride && input.offsets[1] == drawData.offset,
                    "after DrawDynamicTriShape slot 1 isn't the draw data's buffer at its offset and the dynamic stride");
                judge.expect(input.indexBuffer == reinterpret_cast<ID3D11Buffer*>(view->indexBuffer->buffer) && input.indexFormat == DXGI_FORMAT_R16_UINT &&
                                 input.indexOffset == view->indexBuffer->dataOffset,
                    "after DrawDynamicTriShape the index buffer isn't the shape's own, 16-bit");
                judge.expect(input.topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, "after DrawDynamicTriShape the topology isn't a triangle list");

                // a_indexBuffer: another shape's index buffer (the tested CreateTriShape over the same vertex buffer) takes
                // the place of the shape's own
                auto* other = renderer->CreateTriShape(view->vertexBuffer, desc, indices.data(), 3);
                if (other && other->indexBuffer) {
                    renderer->DrawDynamicTriShape(dynamic, drawData, 0, 1, other->indexBuffer);
                    const auto given = readInput(a_frame);
                    judge.expect(given.indexBuffer == reinterpret_cast<ID3D11Buffer*>(other->indexBuffer->buffer),
                        "DrawDynamicTriShape with an index buffer didn't bind that index buffer");
                    renderer->DecRef(other->indexBuffer);
                    renderer->DecRef(other->vertexBuffer);
                } else {
                    ctx.note("indexBuffer", "CreateTriShape gave no second index buffer: the a_indexBuffer argument not checked");
                }
                invalidate();
            }
            // the renderer data's buffers go; its 0x28 bytes stay (Renderer has no binding that frees them)
            renderer->DecRef(view->vertexBuffer);
            renderer->DecRef(view->indexBuffer);
            return judge.why;
        }

        // ---- R13/render-dynamic-lines: MapDynamicLineShapeDynamicData, UnmapDynamicLineShapeDynamicData, DrawDynamicLineShape

        std::optional<std::string> dynamicLinesJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            const auto drawable = findDrawable();
            if (!drawable) {
                return "no effect geometry with a pass and shaders in the world to draw with";
            }
            auto* renderer = Renderer::GetSingleton();
            const auto desc = drawable->shape->vertexDesc.desc;
            const auto stride = static_cast<std::uint32_t>((desc << 2) & 0x3C);
            const auto dynamicStride = static_cast<std::uint32_t>((desc >> 2) & 0x3C);
            if (stride == 0) {
                return "the drawable's vertex layout has no stride";
            }
            auto vertices = nanPattern(stride * 2, 3);
            std::array<std::uint16_t, 2> indices{ 0, 1 };
            auto* line = renderer->CreateDynamicLineShape(vertices.data(), static_cast<std::uint32_t>(vertices.size()), desc, 2, indices.data(), 2);
            if (!line) {
                return "the engine's CreateDynamicLineShape gave nothing";
            }
            auto* view = line;
            ctx.note("shape",
                std::format("desc {:#x}, vertex buffer {}, index buffer {}, references {}, offset {:#x}, dynamic size {}, ring {:#x}",
                    view->vertexDesc.desc,
                    hex(view->vertexBuffer),
                    hex(view->indexBuffer),
                    view->uiRefCount,
                    view->dynamicDataOffset,
                    view->dynamicDataSize,
                    view->dynamicBufferIndex));
            Judge judge;
            judge.expect(view->vertexDesc.desc == desc && view->vertexBuffer && view->indexBuffer && view->uiRefCount == 1 && view->dynamicDataSize == dynamicStride * 2,
                "CreateDynamicLineShape's data isn't the layout, buffers and size it was given");
            constexpr std::uint32_t SIZE = 0x40;
            const auto written = nanPattern(SIZE, 4);
            auto* target = static_cast<std::uint8_t*>(renderer->MapDynamicLineShapeDynamicData(line, SIZE));
            const auto mappedOffset = view->dynamicDataOffset;
            ctx.note("map", std::format("returned {}, offset {:#x}, ring {:#x}", hex(target), mappedOffset, view->dynamicBufferIndex));
            judge.expect(target && mappedOffset != 0xFFFFFFFFu && view->dynamicBufferIndex < 8,
                "MapDynamicLineShapeDynamicData gave no pointer, or no offset or ring buffer in the shape");
            if (target && mappedOffset != 0xFFFFFFFFu && view->dynamicBufferIndex < 8) {
                std::memcpy(target, written.data(), SIZE);
                renderer->UnmapDynamicLineShapeDynamicData(line);
                invalidate();
                renderer->SetShaders(drawable->vertex, nullptr, nullptr, drawable->pixel);
                renderer->DrawDynamicLineShape(line, 0, 1);
                const auto input = readInput(a_frame);
                ctx.note("draw",
                    std::format("slot 0 {} stride {} offset {}, slot 1 {} stride {} offset {}, index {} format {}, topology {}; shape offset after {:#x}",
                        hex(input.buffers[0]),
                        input.strides[0],
                        input.offsets[0],
                        hex(input.buffers[1]),
                        input.strides[1],
                        input.offsets[1],
                        hex(input.indexBuffer),
                        static_cast<int>(input.indexFormat),
                        static_cast<int>(input.topology),
                        view->dynamicDataOffset));
                judge.expect(input.buffers[0] == reinterpret_cast<ID3D11Buffer*>(view->vertexBuffer->buffer) && input.strides[0] == stride,
                    "after DrawDynamicLineShape slot 0 isn't the shape's vertex buffer at its stride");
                judge.expect(input.buffers[1] && input.strides[1] == dynamicStride && input.offsets[1] == mappedOffset,
                    "after DrawDynamicLineShape slot 1 isn't a buffer at Map's offset and the dynamic stride");
                judge.expect(input.indexBuffer == reinterpret_cast<ID3D11Buffer*>(view->indexBuffer->buffer) && input.indexFormat == DXGI_FORMAT_R16_UINT,
                    "after DrawDynamicLineShape the index buffer isn't the shape's own, 16-bit");
                judge.expect(input.topology == D3D11_PRIMITIVE_TOPOLOGY_LINELIST, "after DrawDynamicLineShape the topology isn't a line list");
                judge.expect(view->dynamicDataOffset == 0xFFFFFFFFu, "DrawDynamicLineShape didn't end the shape's frame offset (-1)");
                // the buffer the draw bound holds, at Map's offset, what was written through Map's pointer before Unmap
                const auto back = readBuffer(a_frame, input.buffers[1], mappedOffset, SIZE);
                judge.expect(back && *back == written, "the buffer DrawDynamicLineShape bound doesn't hold the bytes written through Map's pointer");
                const auto ringDesc = bufferDesc(input.buffers[1]);
                judge.expect(ringDesc.Usage == D3D11_USAGE_DYNAMIC && (ringDesc.BindFlags & D3D11_BIND_VERTEX_BUFFER) != 0,
                    "the line's dynamic buffer isn't a dynamic vertex buffer");
                invalidate();
            }
            // the renderer data's buffers go; its 0x30 bytes stay (Renderer has no binding that frees them)
            renderer->DecRef(view->vertexBuffer);
            renderer->DecRef(view->indexBuffer);
            return judge.why;
        }

        // ---- R13/render-particle-draw: DrawParticleShaderTriShape

        /**
         * The particle shader (BSParticleShader's constructor stores itself there: OG 1106839 -> 735361, NG 2319135 ->
         * 2713264, VR 0x2926AD0 -> 0x689B8A8).
         */
        RE::BSShader* particleShader()
        {
            static REL::Relocation<RE::BSShader**> shader{ REL::VariantID(735361, 2713264, 0x689B8A8) };
            return *shader;
        }

        std::optional<std::string> particleJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            auto* renderer = Renderer::GetSingleton();
            // the particle shader's own shaders when it has them (their signature fits the particle layout), else an
            // effect geometry's: the draw reads the current vertex shader's bytecode for its input layout and needs one
            RE::BSGraphics::VertexShader* vertex = nullptr;
            RE::BSGraphics::PixelShader* pixel = nullptr;
            auto* shader = particleShader();
            ctx.note("particleShader", className(shader));
            if (shader && className(shader) == "BSParticleShader") {
                const auto& vertices = shader->GetMember(&RE::BSShader::vertexShaders);
                const auto& pixels = shader->GetMember(&RE::BSShader::pixelShaders);
                if (!vertices.empty() && !pixels.empty()) {
                    vertex = *vertices.begin();
                    pixel = *pixels.begin();
                    ctx.note("shaders", std::format("the particle shader's ({} vertex, {} pixel)", vertices.size(), pixels.size()));
                }
            }
            if (!vertex) {
                const auto drawable = findDrawable();
                if (!drawable) {
                    return "no particle shader with shaders and no effect geometry: no vertex shader to draw with";
                }
                vertex = drawable->vertex;
                pixel = drawable->pixel;
                ctx.note("shaders", "an effect geometry's (the particle shader has none)");
            }
            invalidate();
            renderer->SetShaders(vertex, nullptr, nullptr, pixel);
            if (currentVertexShader() != vertex) {
                invalidate();
                return "after SetShaders the shadow state's vertex shader isn't the one set: DrawParticleShaderTriShape not called (it reads it)";
            }
            // one particle: four vertices of 0x30 bytes, drawn as two triangles of the shared quad index buffer
            constexpr std::uint32_t VERTICES = 4;
            constexpr std::uint32_t STRIDE = 0x30;
            auto written = nanPattern(VERTICES * STRIDE, 5);
            renderer->DrawParticleShaderTriShape(written.data(), VERTICES);
            const auto input = readInput(a_frame);
            const auto vertexDesc = bufferDesc(input.buffers[0]);
            const auto indexDesc = bufferDesc(input.indexBuffer);
            ctx.note("draw",
                std::format("slot 0 {} stride {} offset {} (usage {}, bind {:#x}), index {} format {} offset {} (bind {:#x}), topology {}, layout {}",
                    hex(input.buffers[0]),
                    input.strides[0],
                    input.offsets[0],
                    static_cast<int>(vertexDesc.Usage),
                    vertexDesc.BindFlags,
                    hex(input.indexBuffer),
                    static_cast<int>(input.indexFormat),
                    input.indexOffset,
                    indexDesc.BindFlags,
                    static_cast<int>(input.topology),
                    input.layout ? "set" : "none"));
            Judge judge;
            judge.expect(input.buffers[0] && input.strides[0] == STRIDE && vertexDesc.Usage == D3D11_USAGE_DYNAMIC && (vertexDesc.BindFlags & D3D11_BIND_VERTEX_BUFFER) != 0,
                "after DrawParticleShaderTriShape slot 0 isn't a dynamic vertex buffer at a 0x30 stride");
            judge.expect(input.indexBuffer && input.indexFormat == DXGI_FORMAT_R16_UINT && input.indexOffset == 0 && (indexDesc.BindFlags & D3D11_BIND_INDEX_BUFFER) != 0,
                "after DrawParticleShaderTriShape the index buffer isn't a 16-bit index buffer from its start");
            judge.expect(input.topology == D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, "after DrawParticleShaderTriShape the topology isn't a triangle list");
            const auto back = readBuffer(a_frame, input.buffers[0], input.offsets[0], VERTICES * STRIDE);
            judge.expect(back && *back == written, "the vertex buffer the draw bound doesn't hold the probe's vertices at the bound offset");
            invalidate();
            return judge.why;
        }

        template <class Job>
        StepFunction drawProbe(Job a_job)
        {
            return [a_job](Context& ctx) {
                return re::runInDrawPass(ctx, [&ctx, a_job](const f4cf::render::DrawFrame& a_frame) {
                    return a_job(ctx, a_frame);
                });
            };
        }
    }

    REBENCH_PROBE("R13", "render-dynamic-tri", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "in the frame's draw pass, on renderer data of the probe's: MapDynamicTriShapeDynamicData's bytes reach the buffer at its offset after "
                           "Unmap (staging copy); DrawDynamicTriShape binds both streams, the index buffer (its own or the one given) and a triangle list (D3D11 IAGet*)" },
        drawProbe(&dynamicTriJob));

    REBENCH_PROBE("R13", "render-dynamic-lines", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "in the frame's draw pass, on a line shape the engine's CreateDynamicLineShape makes: Map / Unmap / DrawDynamicLineShape bind the "
                           "mapped bytes at Map's offset, the shape's buffers and a line list (D3D11 IAGet*, staging copy)" },
        drawProbe(&dynamicLinesJob));

    REBENCH_PROBE("R13", "render-particle-draw", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "in the frame's draw pass, after SetShaders with the particle shader's shaders: DrawParticleShaderTriShape puts the probe's four 0x30-byte "
                           "vertices in a dynamic vertex buffer at the bound offset, a 16-bit index buffer and a triangle list (D3D11 IAGet*, staging copy)" },
        drawProbe(&particleJob));
}

namespace re_bench::probe::r13_render_rest
{
    namespace
    {
        using namespace d_common;

        /**
         * a and b within a relative 1e-4 (absolute below 1): two floats the same engine arithmetic gives.
         */
        bool closeTo(const float a_a, const float a_b)
        {
            return std::abs(a_a - a_b) <= 1.0e-4F * (std::max)({ 1.0F, std::abs(a_a), std::abs(a_b) });
        }

        std::string lower(std::string a_text)
        {
            std::ranges::transform(a_text, a_text.begin(), [](const unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return a_text;
        }

        // ------------------------------------------------------------------------------------------- probe DDS files

        std::filesystem::path probeDds(const char* a_name)
        {
            return std::filesystem::current_path() / "Data" / "Textures" / "REBenchProbe" / a_name;
        }

        /**
         * Writes a loose R8G8B8A8 DDS of a_width x a_height with a_mips mips at a_file (the caller deletes it).
         */
        bool writeDds(const std::filesystem::path& a_file, const std::uint32_t a_width, const std::uint32_t a_height, const std::uint32_t a_mips)
        {
            std::error_code error;
            std::filesystem::create_directories(a_file.parent_path(), error);
            std::array<std::uint32_t, 32> header{};
            header[0] = 0x20534444; // "DDS "
            header[1] = 124;
            header[2] = 0x1 | 0x2 | 0x4 | 0x1000 | (a_mips > 1 ? 0x20000 : 0); // caps, height, width, pixel format, mip count
            header[3] = a_height;
            header[4] = a_width;
            header[5] = a_width * 4;
            header[7] = a_mips;
            header[19] = 32;
            header[20] = 0x41; // RGB with alpha
            header[22] = 32;
            header[23] = 0x000000FF;
            header[24] = 0x0000FF00;
            header[25] = 0x00FF0000;
            header[26] = 0xFF000000;
            header[27] = 0x1000 | (a_mips > 1 ? 0x400008 : 0); // texture, complex + mipmap
            std::ofstream out{ a_file, std::ios::binary };
            out.write(reinterpret_cast<const char*>(header.data()), sizeof(header));
            for (std::uint32_t mip = 0; mip < a_mips; ++mip) {
                const auto w = std::max<std::uint32_t>(a_width >> mip, 1);
                const auto h = std::max<std::uint32_t>(a_height >> mip, 1);
                const std::vector<std::uint8_t> pixels(static_cast<std::size_t>(w) * h * 4, static_cast<std::uint8_t>(0x40 + mip * 0x10));
                out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
            }
            return static_cast<bool>(out);
        }

        D3D11_TEXTURE2D_DESC descOf(const RE::BSGraphics::Texture* a_texture)
        {
            D3D11_TEXTURE2D_DESC desc{};
            if (a_texture && a_texture->texture) {
                reinterpret_cast<ID3D11Texture2D*>(a_texture->texture)->GetDesc(&desc);
            }
            return desc;
        }

        // ------------------------------------------------------------------------------------------- fade node

        /**
         * The fade globals the three BSFadeNode steps read: OnVisible's gate (OG 1445134), the fade switch CheckFadeRadius
         * and OnVisible test (OG 1220201), and the culler's frame counter OnVisible stamps into frameCounter (OG 734919).
         * Read off GetMeshLODFadeDistances / CheckFadeRadius / OnVisible on all four exes (notes.md).
         */
        std::uint8_t fadeUpdateOn()
        {
            static const REL::Relocation<std::uint8_t*> at{ REL::VariantID(1445134, 2677767, 0x391AE0D, 4784435) };
            return *at;
        }

        std::uint8_t fadeEnabled()
        {
            static const REL::Relocation<std::uint8_t*> at{ REL::VariantID(1220201, 2677766, 0x391AE0C, 4784434) };
            return *at;
        }

        std::int32_t fadeFrame()
        {
            static const REL::Relocation<std::int32_t*> at{ REL::VariantID(734919, 2677788, 0x391AE28, 4784456) };
            return *at;
        }

        /**
         * GetMeshLODFadeDistances scales the fade settings by one factor of the bound radius only while flag bit 32 is set:
         * clear, the distances don't follow the radius; set, near/far keep the clear ratio and grow with the radius.
         * CheckFadeRadius writes the bound radius and, on a pass, both fades as 1; OnVisibleCamera stamps the culler's
         * frame counter into frameCounter while the gate global is on.
         */
        Step fadeNodeStep(Context& ctx)
        {
            RE::NiPointer<RE::BSFadeNode> node{ RE::BSFadeNode::Create() };
            auto* camera = RE::Main::WorldRootCamera();
            if (!node || !camera) {
                return Step::fail("no fade node or camera");
            }
            auto& data = node->GetFadeNodeRuntimeData();
            ctx.note("globals", std::format("fade update {}, fade enabled {}, frame {}", fadeUpdateOn(), fadeEnabled(), fadeFrame()));

            // GetMeshLODFadeDistances
            constexpr std::uint64_t RADIUS_FLAG = 1ULL << 32;
            node->Init();
            const auto distances = [&](const float a_radius, const bool a_flag) {
                node->worldBound.fRadius = a_radius;
                node->flags.flags = a_flag ? (node->flags.flags | RADIUS_FLAG) : (node->flags.flags & ~RADIUS_FLAG);
                float nearDistance = -1.0F;
                float farDistance = -1.0F;
                node->GetMeshLODFadeDistances(nearDistance, farDistance);
                return std::pair{ nearDistance, farDistance };
            };
            const auto [n10, f10] = distances(10.0F, false);
            const auto [n1k, f1k] = distances(1000.0F, false);
            const auto [s10, t10] = distances(10.0F, true);
            const auto [s1k, t1k] = distances(1000.0F, true);
            node->flags.flags &= ~RADIUS_FLAG;
            ctx.note("GetMeshLODFadeDistances",
                std::format("flag clear: r10 {} / {}, r1000 {} / {}; flag set: r10 {} / {}, r1000 {} / {}", n10, f10, n1k, f1k, s10, t10, s1k, t1k));
            if (n10 <= 0.0F || f10 <= 0.0F) {
                return Step::fail("GetMeshLODFadeDistances gave a distance that isn't positive");
            }
            if (!closeTo(n10, n1k) || !closeTo(f10, f1k)) {
                return Step::fail("with the radius flag clear the distances followed the bound radius");
            }
            // one scale for both: near_set * far_clear == far_set * near_clear
            if (!closeTo(s10 * f10, t10 * n10) || !closeTo(s1k * f10, t1k * n10)) {
                return Step::fail("with the radius flag set near and far weren't scaled by one factor");
            }
            if (s1k + 1.0e-3F < s10) {
                return Step::fail("with the radius flag set a larger radius gave a smaller distance");
            }

            // CheckFadeRadius: at the camera, then far away
            node->Init();
            node->worldBound.fRadius = 50.0F;
            node->world.translate = camera->world.translate;
            data.boundRadius = 1.0F; // non-zero: no node update first
            data.currentFade = 0.25F;
            data.currentDecalFade = 0.25F;
            const bool close = node->CheckFadeRadius(camera);
            const float closeRadius = data.boundRadius;
            const float closeFade = data.currentFade;
            const float closeDecal = data.currentDecalFade;
            node->world.translate = camera->world.translate + RE::NiPoint3{ 1.0e9F, 0.0F, 0.0F };
            node->SetRange(4.0F, 8.0F);
            data.currentFade = 0.25F;
            data.currentDecalFade = 0.25F;
            const bool distant = node->CheckFadeRadius(camera);
            const float distantFade = data.currentFade;
            ctx.note("CheckFadeRadius",
                std::format("at the camera {} (radius {}, fades {} / {}); 1e9 away {} (fade {}); node flags {:#x}",
                    close,
                    closeRadius,
                    closeFade,
                    closeDecal,
                    distant,
                    distantFade,
                    node->flags.flags));
            if (!close || !closeTo(closeFade, 1.0F) || !closeTo(closeDecal, 1.0F)) {
                return Step::fail("CheckFadeRadius at the camera didn't pass the node with both fades 1");
            }
            const bool judged = fadeEnabled() != 0 && (node->flags.flags & 0x8000) == 0;
            if (judged && !closeTo(closeRadius, 50.0F)) {
                return Step::fail("CheckFadeRadius didn't take the node's bound radius");
            }
            if (judged && (distant || !closeTo(distantFade, 0.25F))) {
                return Step::fail("CheckFadeRadius passed (or faded) a node 1e9 units from the camera");
            }
            if (!judged && !distant) {
                return Step::fail("with fading off CheckFadeRadius culled a node");
            }

            // OnVisibleCamera: the frame stamp
            node->Init();
            node->world.translate = camera->world.translate;
            data.frameCounter = -7;
            data.currentFade = 0.5F;
            data.currentDecalFade = 0.5F;
            node->OnVisibleCamera(*camera, false);
            ctx.note("OnVisibleCamera", std::format("frameCounter {} (the culler's {}), fades {} / {}", data.frameCounter, fadeFrame(), data.currentFade, data.currentDecalFade));
            if (fadeUpdateOn() != 0) {
                if (data.frameCounter != fadeFrame()) {
                    return Step::fail("OnVisibleCamera didn't stamp the culler's frame counter into the node");
                }
                if (fadeEnabled() == 0 && (!closeTo(data.currentFade, 1.0F) || !closeTo(data.currentDecalFade, 1.0F))) {
                    return Step::fail("with fading off OnVisibleCamera left the fades below 1");
                }
            } else if (data.frameCounter != -7) {
                return Step::fail("with the fade gate off OnVisibleCamera still changed the node");
            }
            if (data.currentFade < 0.0F || data.currentFade > 1.0F || data.currentDecalFade < 0.0F || data.currentDecalFade > 1.0F) {
                return Step::fail("OnVisibleCamera left a fade outside [0, 1]");
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- texture degrade

        /**
         * BSD3DResourceCreator::CreateDeferredTextureCopyRequested (OG 367479, NG 2277445, VR 0x1DD4640): the creator's
         * thread builds the lower-mip copy AddDeferredTextureCopy queued. Its argument's first field is the Texture,
         * the word at +0x20 the mip.
         */
        re::WatchSpec deferredCopyWatch()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(367479, 2277445, 0x1DD4640) };
            return { .binding = "BSD3DResourceCreator::CreateDeferredTextureCopyRequested",
                .function = at.address(),
                .prologues = { "4C8BDC49895B18", "4C8BDC49897318", "4C8BDC49897318", "4C8BDC49895B18" } };
        }

        struct DegradeState
        {
            RE::NiPointer<RE::NiTexture> texture;
            // the renderer texture TextureDegrade got, and its D3D11 texture then
            std::uintptr_t degraded = 0;
            void* oldD3D = nullptr;
            bool called = false;
        };

        DegradeState g_degrade;

        /**
         * A 64 x 64, 7-mip DDS of the probe's made into a texture; TextureDegrade(texture, 2) hands it to the resource
         * creator (the texture's two counters rise, its degradable bit clears), whose thread copies it, and the texture
         * ends with a 16 x 16, 5-mip D3D11 texture.
         */
        Step degradeStep(Context& ctx)
        {
            const auto file = probeDds("r13-degrade.dds");
            const std::string path = "Textures\\REBenchProbe\\r13-degrade.dds";
            auto& watch = re::installWatch(deferredCopyWatch());
            const auto finish = [&](Step a_step) {
                g_degrade = {};
                removeProbeFile(file);
                return a_step;
            };
            if (ctx.step() == 0) {
                g_degrade = {};
                if (!writeDds(file, 64, 64, 7)) {
                    return finish(Step::fail("the probe's DDS couldn't be written"));
                }
                if (!watch.written()) {
                    ctx.note("watch", "no hook: " + watch.failure());
                } else {
                    keepText(watch, [](const re::WatchCall& a_call) {
                        const auto* info = reinterpret_cast<const std::byte*>(a_call.args[1]);
                        return info ? std::format("{:#x}:{}", *reinterpret_cast<const std::uintptr_t*>(info), *reinterpret_cast<const std::uint16_t*>(info + 0x20))
                                    : std::string("no info");
                    });
                }
                RE::BSResourceNiBinaryStream stream{ path };
                if (!stream.good()) {
                    return finish(Step::fail("the probe's DDS doesn't open as a loose file"));
                }
                g_degrade.texture.reset(RE::NiTexture::Create(&stream, path.c_str(), false, false, true));
                auto* texture = g_degrade.texture ? g_degrade.texture->rendererTexture : nullptr;
                const auto desc = descOf(texture);
                ctx.note("made", std::format("{}x{} {} mips, flags3 {:#x}", desc.Width, desc.Height, desc.MipLevels, texture ? texture->flags3 : 0));
                if (!texture || desc.Width != 64 || desc.MipLevels != 7) {
                    return finish(Step::fail("Create(stream) made no 64 x 64 texture with 7 mips"));
                }
                // degradable (bit 0) is the loader's only for 512+ textures with degrading on: the probe's own is marked
                if ((texture->flags3 & 1) == 0) {
                    texture->flags3 |= 1;
                    ctx.note("degradable", "set by the probe on its own texture");
                }
                if (texture->refCount == 0) {
                    return finish(Step::fail("the probe's renderer texture has no reference: the creator would release it, so TextureDegrade isn't called"));
                }
                if ((texture->flags3 & 2) != 0) {
                    return finish(Step::fail("the probe's texture has flags3 bit 1 set: TextureDegrade would skip it"));
                }
                const auto refs = texture->refCount;
                const auto pending = texture->unk30;
                const auto flags = texture->flags3;
                g_degrade.oldD3D = texture->texture;
                g_degrade.degraded = reinterpret_cast<std::uintptr_t>(texture);
                auto* result = RE::BSGraphics::Renderer::GetSingleton()->TextureDegrade(texture, 2, false);
                ctx.note("TextureDegrade",
                    std::format("refCount {} -> {}, +0x30 {} -> {}, flags3 {:#x} -> {:#x}", refs, texture->refCount, pending, texture->unk30, flags, texture->flags3));
                if (result != texture) {
                    return finish(Step::fail("TextureDegrade didn't return its texture"));
                }
                if (texture->refCount != refs + 1 || texture->unk30 != pending + 1) {
                    return finish(Step::fail("TextureDegrade didn't hand the texture to AddDeferredTextureCopy (its counters didn't rise)"));
                }
                if (texture->flags3 != (flags & 2)) {
                    return finish(Step::fail("TextureDegrade didn't clear the texture's degradable flag"));
                }
                g_degrade.called = true;
                return Step::next();
            }
            auto* texture = g_degrade.texture ? g_degrade.texture->rendererTexture : nullptr;
            if (!texture) {
                return finish(Step::fail("the probe's texture is gone"));
            }
            const auto desc = descOf(texture);
            if ((texture->texture == g_degrade.oldD3D || desc.Width != 16) && ctx.frame() < 300) {
                return Step::next();
            }
            ctx.note("after",
                std::format("{}x{} {} mips, D3D11 texture {}, renderer texture {}",
                    desc.Width,
                    desc.Height,
                    desc.MipLevels,
                    texture->texture == g_degrade.oldD3D ? "the same" : "replaced",
                    reinterpret_cast<std::uintptr_t>(texture) == g_degrade.degraded ? "the same" : "replaced"));
            std::string seen = "not watched";
            if (watch.written()) {
                const auto want = std::format("{:#x}:2", g_degrade.degraded);
                std::size_t ours = 0;
                for (const auto& call : watch.recent()) {
                    ours += keptText(call) == want ? 1 : 0;
                }
                seen = std::format("{} of {} calls on the probe's texture at mip 2", ours, watch.calls());
                ctx.note("CreateDeferredTextureCopyRequested", seen);
                if (ours == 0) {
                    return finish(Step::fail("the creator's thread never copied the probe's texture at mip 2"));
                }
            }
            if (texture->texture == g_degrade.oldD3D || desc.Width != 16 || desc.Height != 16 || desc.MipLevels != 5) {
                return finish(Step::fail("after the deferred copy the texture isn't the 16 x 16, 5-mip copy"));
            }
            return finish(Step::pass());
        }

        // ------------------------------------------------------------------------------------------- texture DB release queue

        /**
         * The texture DB's release queue (EntryBucketQueue, 64 buckets of 0x18 and a cursor): at DB + 0x22500 on VR,
         * DB + 0x22700 on flat (OG 1149981, NG/AE 2274934 add 0x100 + 0x22600), its cursor 0x600 further. Each bucket
         * pass moves the cursor one on (mod 64), so a one-pass purge moves it 1 and a full one 64.
         */
        std::uint32_t releaseCursor()
        {
            const auto db = reinterpret_cast<std::uintptr_t>(RE::BSTextureDB::DBTraits::GetSingleton());
            return *reinterpret_cast<const volatile std::uint32_t*>(db + (REL::Module::IsVR() ? 0x22B00 : 0x22D00)) & 0x3F;
        }

        /**
         * The thread's release flag CacheClear sets around its passes (TLS + 0xB11 on OG and VR, + 0xB10 on NG and AE).
         */
        std::uint8_t releaseFlag()
        {
            static const REL::Relocation<std::uint32_t*> tlsIndex{ REL::RelocationID(842564, 2787938) };
            const auto slots = reinterpret_cast<const std::uintptr_t*>(__readgsqword(0x58));
            return *reinterpret_cast<const std::uint8_t*>(slots[*tlsIndex] + (REL::Module::IsNG() ? 0xB10 : 0xB11));
        }

        /**
         * CacheClear's call of the queue's processing (OG/VR: the per-bucket Process 343906, 64 times; NG/AE: the full
         * purge 2274934 once), at +0x5B / +0x34 in CacheClear: the hook reads the thread's release flag during it.
         */
        re::WatchSpec cacheClearWatch()
        {
            static const REL::Relocation<std::uintptr_t> caller{ REL::RelocationID(778317, 2274889) };
            static const REL::Relocation<std::uintptr_t> callee{ REL::VariantID(343906, 2274934, 0x1D18C20) };
            constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x5B, 0x34, 0x34, 0x5B };
            return { .binding = "BSTextureDB::CacheClear's queue pass", .function = callee.address(), .site = caller.address() + OFFSETS[re::runtimeIndex()] };
        }

        /**
         * PurgeUnusedTextures(false) moves the release cursor 1 and (true) 64; TES::CleanUpUnusedTextures(true) purges one
         * pass, (false) only while TES's byte 0xCA is set; CacheClear runs all 64 passes with the thread's release flag
         * as its argument. Another thread's pass between two calls spoils a try: three tries.
         */
        Step purgeStep(Context& ctx)
        {
            auto& watch = re::installWatch(cacheClearWatch());
            if (ctx.step() == 0 && watch.written()) {
                keepText(watch, [](const re::WatchCall&) {
                    return std::to_string(releaseFlag());
                });
            }
            auto* tes = RE::TES::GetSingleton();
            if (!tes || !RE::BSTextureDB::DBTraits::GetSingleton()) {
                return Step::fail("no TES or no texture DB");
            }
            const auto tesByte = *reinterpret_cast<const std::uint8_t*>(reinterpret_cast<std::uintptr_t>(tes) + 0xCA);
            const auto step = [](const std::uint32_t a_from, const std::uint32_t a_to) {
                return (a_to + 64 - a_from) & 0x3F;
            };
            watch.clear();
            const auto c0 = releaseCursor();
            RE::BSTextureDB::PurgeUnusedTextures(false);
            const auto c1 = releaseCursor();
            RE::BSTextureDB::PurgeUnusedTextures(true);
            const auto c2 = releaseCursor();
            tes->CleanUpUnusedTextures(true);
            const auto c3 = releaseCursor();
            tes->CleanUpUnusedTextures(false);
            const auto c4 = releaseCursor();
            // a watch keeps only its last 32 calls: the kept flags are read right after each CacheClear
            const auto keptFlags = [&](const char* a_want) {
                std::size_t count = 0;
                for (const auto& call : watch.recent()) {
                    count += keptText(call) == a_want ? 1 : 0;
                }
                return count;
            };
            const auto flagBefore = releaseFlag();
            RE::BSTextureDB::CacheClear(true);
            const auto c5 = releaseCursor();
            const auto callsTrue = watch.calls();
            const auto set = watch.written() ? keptFlags("1") : 0;
            RE::BSTextureDB::CacheClear(false);
            const auto flagAfter = releaseFlag();
            const auto clear = watch.written() ? keptFlags("0") : 0;
            ctx.note("cursor",
                std::format("{} -purge(false)-> {} -purge(true)-> {} -cleanup(true)-> {} -cleanup(false, TES 0xCA {})-> {} -cacheclear-> {}", c0, c1, c2, c3, tesByte, c4, c5));
            const bool held = step(c0, c1) == 1 && step(c1, c2) == 0 && step(c2, c3) == 1 && step(c3, c4) == (tesByte ? 1u : 0u) && step(c4, c5) == 0;
            if (!held) {
                if (ctx.step() < 2) {
                    return Step::next();
                }
                return Step::fail("the release queue's cursor didn't move as one pass / all passes in three tries (see the note)");
            }
            if (flagBefore != flagAfter) {
                return Step::fail("CacheClear didn't put the thread's release flag back");
            }
            if (watch.written()) {
                const std::uint32_t perClear = REL::Module::IsNG() ? 1 : 64;
                ctx.note("CacheClear",
                    std::format("{} queue calls for true, {} in all; flags kept: {} set after true, {} clear after false", callsTrue, watch.calls(), set, clear));
                if (callsTrue != perClear || watch.calls() != 2 * perClear) {
                    return Step::fail(std::format("CacheClear didn't make its {} queue call(s) each time", perClear));
                }
                if (set != std::min<std::size_t>(callsTrue, re::Watch::KEPT) || clear == 0) {
                    return Step::fail("CacheClear's queue pass didn't see the thread's release flag as its argument");
                }
            } else {
                ctx.note("CacheClear", "no hook on its queue call: " + watch.failure());
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- small-block pools

        /**
         * Where a jump at a_code leads (E9 rel32, FF 25 [rip], or mov rax, imm64; jmp rax), or 0 when it isn't one.
         */
        std::uintptr_t jumpAt(const std::uintptr_t a_code)
        {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(a_code);
            std::uintptr_t target = 0;
            if (bytes[0] == 0xE9) {
                target = a_code + 5 + *reinterpret_cast<const std::int32_t*>(bytes + 1);
            } else if (bytes[0] == 0xFF && bytes[1] == 0x25) {
                target = *reinterpret_cast<const std::uintptr_t*>(a_code + 6 + *reinterpret_cast<const std::int32_t*>(bytes + 2));
            } else if (bytes[0] == 0x48 && bytes[1] == 0xB8 && bytes[10] == 0xFF && bytes[11] == 0xE0) {
                std::memcpy(&target, bytes + 2, sizeof(target));
            }
            return target;
        }

        /**
         * The module a function's first instruction jumps into (through up to three trampoline hops), empty when it
         * stays in the game's code.
         */
        std::string jumpTarget(const std::uintptr_t a_function)
        {
            const auto text = REL::Module::get().segment(REL::Segment::text);
            auto target = jumpAt(a_function);
            if (!target || (target >= text.address() && target < text.address() + text.size())) {
                return {};
            }
            for (int hop = 0; hop < 4 && target; ++hop) {
                HMODULE module = nullptr;
                char name[MAX_PATH]{};
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(target), &module) &&
                    module && GetModuleFileNameA(module, name, MAX_PATH)) {
                    return std::filesystem::path(name).filename().string();
                }
                if (const auto next = jumpAt(target)) {
                    target = next;
                } else {
                    break;
                }
            }
            return std::format("unnamed memory at {:#x}", target);
        }

        /**
         * MemoryManager + 0x430 is its BSSmallBlockAllocator (CleanPools reads it on all four exes); the allocator keeps
         * its lock at + 0x1208, the committed range at + 0x1240 (base) .. + 0x1248 (top) in 2 MB pages, and decommits only
         * while byte + 0x1264 is set. A page is unused when the word at + 0x1FFFF8 in it is 0xFF (PopUnusedBlockPages,
         * OG 191945 / NG 2268173 / VR 0x1B9F2A0).
         */
        struct SmallBlocks
        {
            std::byte* allocator = nullptr;

            [[nodiscard]] std::uintptr_t base() const
            {
                return *reinterpret_cast<const std::uintptr_t*>(allocator + 0x1240);
            }

            [[nodiscard]] std::uintptr_t top() const
            {
                return *reinterpret_cast<const std::uintptr_t*>(allocator + 0x1248);
            }

            [[nodiscard]] bool decommits() const
            {
                return *reinterpret_cast<const std::uint8_t*>(allocator + 0x1264) != 0;
            }

            [[nodiscard]] CRITICAL_SECTION* lock() const
            {
                return reinterpret_cast<CRITICAL_SECTION*>(allocator + 0x1208);
            }

            // the unused 2 MB pages right below the top, as PopUnusedBlockPages walks them
            [[nodiscard]] std::size_t unusedAtTop() const
            {
                std::size_t pages = 0;
                for (auto page = top(); page >= base() + 0x200000; page -= 0x200000) {
                    if (*reinterpret_cast<const std::uint16_t*>(page - 0x200000 + 0x1FFFF8) != 0xFF) {
                        break;
                    }
                    ++pages;
                }
                return pages;
            }

            [[nodiscard]] std::string topWords() const
            {
                std::string words;
                for (int i = 1; i <= 3 && top() - static_cast<std::uintptr_t>(i) * 0x200000 >= base(); ++i) {
                    words += std::format("{:#x} ", *reinterpret_cast<const std::uint16_t*>(top() - static_cast<std::uintptr_t>(i) * 0x200000 + 0x1FFFF8));
                }
                return words;
            }

            // the free chunks of every linked page (PopUnusedBlockPages takes 0xFF off per page it unlinks)
            [[nodiscard]] std::uint32_t freeChunks() const
            {
                return *reinterpret_cast<const std::uint32_t*>(allocator + 0x1260);
            }

            // the head of the linked pages' ring (each page's links at + 0x1FFFE0 / + 0x1FFFE8)
            [[nodiscard]] std::uintptr_t firstPage() const
            {
                return *reinterpret_cast<const std::uintptr_t*>(allocator + 0x1250);
            }
        };

        // ---- the free path's pop, deferred for the probe's own frees

        /**
         * The small-block free (OG 167358, NG/AE 2268166, VR 0x1B9ED70) gives an emptied 8 KB chunk back to its page
         * (495709) and at once calls PopUnusedBlockPages (191945), the one thing CleanPools does: so after a plain free
         * CleanPools never has work (the top is already back). The probe hooks that call: on the probe's thread while it
         * frees its own blocks the pop is deferred, leaving the state the free path has between the two calls (unused
         * pages at the top, still linked and counted); every other call passes straight on.
         */
        std::atomic<DWORD> g_deferPopThread{ 0 };
        std::atomic<std::uint32_t> g_deferredPops{ 0 };
        std::uintptr_t g_pop = 0;

        void deferPop(void* a_allocator)
        {
            if (g_deferPopThread.load(std::memory_order_acquire) == GetCurrentThreadId()) {
                g_deferredPops.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            reinterpret_cast<void (*)(void*)>(g_pop)(a_allocator);
        }

        /**
         * Writes the hook on the free path's pop call once (og, ng, ae, vr offsets of the call in the free function, read
         * off all four exes); answers whether it is there.
         */
        bool hookFreePathPop()
        {
            static const bool written = [] {
                static const REL::Relocation<std::uintptr_t> blockFree{ REL::VariantID(167358, 2268166, 0x1B9ED70) };
                static const REL::Relocation<std::uintptr_t> pop{ REL::VariantID(191945, 2268173, 0x1B9F2A0) };
                constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x121, 0x11E, 0x11E, 0x121 };
                g_pop = f4cf::common::writeCallHook(blockFree.address() + OFFSETS[re::runtimeIndex()],
                    pop.address(),
                    reinterpret_cast<std::uintptr_t>(&deferPop),
                    "R13 small-block free's PopUnusedBlockPages call");
                return g_pop != 0;
            }();
            return written;
        }

        /**
         * With the game's memory manager (Buffout 4's or Addictol's patch off): small blocks of the probe's fill new pages
         * at the pool's top and are freed with the free path's pop deferred, so the pages stay at the top unused (word
         * 0xFF), linked and counted. CleanPools alone must then decommit them: the top moves down by them, VirtualQuery
         * reads the range reserved, the free-chunk count drops 0xFF per page and none of them is the ring's head.
         */
        Step cleanPoolsStep(Context& ctx)
        {
            static const REL::Relocation<std::uintptr_t> allocate{ REL::RelocationID(652767, 2267872) };
            if (const auto patch = jumpTarget(allocate.address()); !patch.empty()) {
                ctx.note("MemoryManager::Allocate", "jumps into " + patch);
                return Step::skip(patch + "'s memory-manager patch replaces the game's pools here: a session with that patch off checks CleanPools");
            }
            auto& manager = RE::MemoryManager::GetSingleton();
            SmallBlocks pool{ *reinterpret_cast<std::byte**>(reinterpret_cast<std::uintptr_t>(&manager) + 0x430) };
            if (!pool.allocator) {
                return Step::skip("the memory manager has no small-block allocator (+0x430 null): CleanPools returns at once");
            }
            if (!pool.decommits()) {
                return Step::skip("the small-block allocator doesn't decommit (+0x1264 clear): CleanPools only unlinks pages");
            }
            if (!hookFreePathPop()) {
                return Step::skip(
                    "the small-block free's PopUnusedBlockPages call couldn't be hooked (see the log): the free path gives the pages back itself, "
                    "so CleanPools has nothing of the probe's to do");
            }
            // pages of the probe's own at the top: blocks until the top grew by two pages, then all freed, the pop deferred
            const auto before = pool.top();
            std::vector<void*> blocks;
            blocks.reserve(1 << 17);
            while (blocks.size() < (1 << 17) && pool.top() < before + 2 * 0x200000) {
                blocks.push_back(manager.Allocate(0x100, 0, false));
            }
            const auto grown = pool.top();
            g_deferredPops.store(0, std::memory_order_relaxed);
            g_deferPopThread.store(GetCurrentThreadId(), std::memory_order_release);
            for (auto* block : blocks) {
                manager.Deallocate(block, false);
            }
            g_deferPopThread.store(0, std::memory_order_release);
            const auto deferred = g_deferredPops.load(std::memory_order_relaxed);
            EnterCriticalSection(pool.lock());
            const auto top = pool.top();
            const auto unused = pool.unusedAtTop();
            const auto words = pool.topWords();
            const auto chunks = pool.freeChunks();
            const auto newBottom = top - unused * 0x200000;
            manager.CleanPools();
            const auto after = pool.top();
            const auto chunksAfter = pool.freeChunks();
            const auto head = pool.firstPage();
            LeaveCriticalSection(pool.lock());
            ctx.note("pool",
                std::format("top {:#x} -> {:#x} with {} blocks of the probe's; frees deferred {} pop(s); top {:#x} after the frees with {} unused page(s) "
                            "(words {}), {} free chunks; after CleanPools top {:#x}, {} free chunks, ring head {:#x}",
                    before,
                    grown,
                    blocks.size(),
                    deferred,
                    top,
                    unused,
                    words,
                    chunks,
                    after,
                    chunksAfter,
                    head));
            if (unused == 0) {
                if (deferred == 0) {
                    return Step::fail("the probe's frees never reached the free path's PopUnusedBlockPages call (no pop deferred) and left no unused page");
                }
                // another thread's free popped the pages between the frees and CleanPools: try again
                if (ctx.step() < 2) {
                    return Step::next();
                }
                return Step::skip("in three tries no unused page stayed at the pool's top until CleanPools (another thread's free popped them): nothing to judge");
            }
            if (after != newBottom) {
                return Step::fail(std::format("CleanPools moved the top by {:#x}, not the {} unused page(s)", top - after, unused));
            }
            if (chunks - chunksAfter != unused * 0xFF) {
                return Step::fail(std::format("CleanPools took {} free chunks off the count, not 0xFF for each of the {} page(s) it gave back", chunks - chunksAfter, unused));
            }
            if (head >= newBottom && head < top) {
                return Step::fail("after CleanPools the ring of linked pages still starts at a page it gave back");
            }
            MEMORY_BASIC_INFORMATION memory{};
            if (!VirtualQuery(reinterpret_cast<const void*>(after), &memory, sizeof(memory)) || memory.State != MEM_RESERVE || memory.RegionSize < unused * 0x200000) {
                return Step::fail(
                    std::format("the pages CleanPools gave back are {:#x} for {:#x} bytes, not {:#x} bytes reserved", memory.State, memory.RegionSize, unused * 0x200000));
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- sky

        /**
         * A reference-counted stand-in for a reference effect: ClearReferenceEffects writes + 0x30 (the effect's
         * controller) and releases the sky's reference; the stand-in keeps a sentinel there to see the write.
         */
        struct StandInEffect final : RE::NiRefObject
        {
            std::array<std::uint64_t, 6> fields{};
        };

        static_assert(offsetof(StandInEffect, fields) + 4 * sizeof(std::uint64_t) == 0x30);

        /**
         * Sky::ClearReferenceEffects on the sky's two reference effects (the probe's stand-ins when the sky has none):
         * each loses the sky's reference and its controller, and both of the sky's pointers are null after.
         */
        Step skyEffectsStep(Context& ctx)
        {
            auto* sky = RE::Sky::GetSingleton();
            if (!sky) {
                return Step::fail("no sky");
            }
            RE::NiPointer<RE::NiRefObject> current{ reinterpret_cast<RE::NiRefObject*>(sky->currentReferenceEffect.get()) };
            RE::NiPointer<RE::NiRefObject> last{ reinterpret_cast<RE::NiRefObject*>(sky->lastReferenceEffect.get()) };
            const bool own = !current && !last;
            if (own) {
                auto* a = new StandInEffect();
                auto* b = new StandInEffect();
                a->refCount = 0;
                b->refCount = 0;
                a->fields[4] = 0x5EED;
                b->fields[4] = 0x5EED;
                current.reset(a);
                last.reset(b);
                sky->currentReferenceEffect.reset(reinterpret_cast<RE::ReferenceEffect*>(a));
                sky->lastReferenceEffect.reset(reinterpret_cast<RE::ReferenceEffect*>(b));
            }
            const auto refs = [](const RE::NiPointer<RE::NiRefObject>& a_object) {
                return a_object ? a_object->refCount : 0u;
            };
            const auto controller = [](const RE::NiPointer<RE::NiRefObject>& a_object) {
                return a_object ? *reinterpret_cast<const std::uint64_t*>(reinterpret_cast<std::uintptr_t>(a_object.get()) + 0x30) : 0;
            };
            const auto currentRefs = refs(current);
            const auto lastRefs = refs(last);
            sky->ClearReferenceEffects();
            ctx.note("effects",
                std::format("{}; refs {} -> {}, {} -> {}; controllers {:#x}, {:#x}",
                    own ? "the probe's stand-ins" : "the sky's own",
                    currentRefs,
                    refs(current),
                    lastRefs,
                    refs(last),
                    controller(current),
                    controller(last)));
            if (sky->currentReferenceEffect || sky->lastReferenceEffect) {
                return Step::fail("ClearReferenceEffects left a reference effect on the sky");
            }
            if ((current && (refs(current) + 1 != currentRefs || controller(current) != 0)) || (last && (refs(last) + 1 != lastRefs || controller(last) != 0))) {
                return Step::fail("ClearReferenceEffects didn't release an effect or clear its controller");
            }
            return Step::pass();
        }

        /**
         * The current ImageSpaceBaseData UpdateHDRValues builds (OG 1167557, NG 2691848, AE 4799141, VR 0x5A3AD40), 0x58
         * bytes, the size of TESImageSpace::data.
         */
        std::byte* hdrBlock()
        {
            static const REL::Relocation<std::byte*> at{ REL::VariantID(1167557, 2691848, 0x5A3AD40, 4799141) };
            return at.get();
        }

        /**
         * UpdateHDRValues by the sky's mode (Sky + 0x36C flat, + 0x35C VR): kNone copies image space 0x167's data into the
         * current block; kInterior and kSkyDomeOnly return untouched. The block and the mode are put back.
         */
        Step skyHdrStep(Context& ctx)
        {
            auto* sky = RE::Sky::GetSingleton();
            if (!sky) {
                return Step::fail("no sky");
            }
            constexpr std::size_t SIZE = sizeof(RE::ImageSpaceBaseData);
            static_assert(SIZE == 0x58);
            std::array<std::byte, SIZE> saved{};
            std::memcpy(saved.data(), hdrBlock(), SIZE);
            auto& mode = *reinterpret_cast<std::uint32_t*>(&sky->mode);
            const auto savedMode = mode;
            std::array<float, SIZE / 4> sentinel{};
            sentinel.fill(12345.0F);
            auto* image = RE::TESForm::GetFormByID(0x167);
            auto* space = image ? image->As<RE::TESImageSpace>() : nullptr;

            std::memcpy(hdrBlock(), sentinel.data(), SIZE);
            mode = 0; // kNone
            sky->UpdateHDRValues();
            const bool copied = space && std::memcmp(hdrBlock(), &space->data, SIZE) == 0;
            const bool untouchedNone = std::memcmp(hdrBlock(), sentinel.data(), SIZE) == 0;
            std::memcpy(hdrBlock(), sentinel.data(), SIZE);
            mode = 1; // kInterior
            sky->UpdateHDRValues();
            const bool untouchedInterior = std::memcmp(hdrBlock(), sentinel.data(), SIZE) == 0;
            mode = savedMode;
            std::memcpy(hdrBlock(), saved.data(), SIZE);
            ctx.note("UpdateHDRValues",
                std::format("mode was {}; image space 0x167 {}; kNone {}; kInterior {}",
                    savedMode,
                    space ? "found" : "missing",
                    copied ? "copied its data" : (untouchedNone ? "left the block" : "wrote something else"),
                    untouchedInterior ? "left the block" : "wrote it"));
            if (space && !copied) {
                return Step::fail("with the sky's mode kNone UpdateHDRValues didn't copy image space 0x167's data into the current block");
            }
            if (!space && !untouchedNone) {
                return Step::fail("with no image space 0x167 UpdateHDRValues still wrote the block");
            }
            if (!untouchedInterior) {
                return Step::fail("with the sky's mode kInterior UpdateHDRValues wrote the block");
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- Pip-Boy HDR mask

        /**
         * The global's one writer is the Papyrus native Game.EnablePipboyHDRMask (VR 0x144A5E0, OG 0x13C57B0: mov byte
         * [global], r9b): the VM's call flips the binding's byte, and a second call puts it back.
         */
        Step pipboyMaskStep(Context& ctx)
        {
            struct State
            {
                bool was = false;
                int phase = 0;
                std::uint32_t since = 0;
            };

            auto& state = ctx.state<State>();
            auto& mask = RE::ImageSpaceEffectHDR::UsePipboyScreenMask();
            if (state.phase == 0) {
                state.was = mask;
                if (!f4cf::game::callPapyrusGlobalFunction("Game", "EnablePipboyHDRMask", !state.was)) {
                    return Step::fail("the VM didn't take Game.EnablePipboyHDRMask");
                }
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            if (state.phase == 1) {
                if (mask == state.was) {
                    return ctx.frame() - state.since < 120 ? Step::next()
                                                           : Step::fail(std::format("Game.EnablePipboyHDRMask({}) didn't reach the binding's byte in 120 frames", !state.was));
                }
                f4cf::game::callPapyrusGlobalFunction("Game", "EnablePipboyHDRMask", state.was);
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            }
            if (mask != state.was) {
                return ctx.frame() - state.since < 120 ? Step::next() : Step::fail("the second Game.EnablePipboyHDRMask call didn't put the byte back");
            }
            ctx.note("mask", std::format("{} -> {} -> {} through the VM", state.was, !state.was, state.was));
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- QueueSwapTextures

        RE::ObjectRefHandle g_swapSettler;

        struct SwapTarget
        {
            RE::BSGeometry* geometry = nullptr;
            RE::BSShaderProperty* property = nullptr;
        };

        /**
         * The first geometry under a_root whose shader property is a BSLightingShaderProperty with a lighting material:
         * the task's handler (VR 0xDB3241) swaps only those (and grass).
         */
        SwapTarget findLit(RE::NiAVObject* a_root)
        {
            SwapTarget found;
            const std::function<void(RE::NiAVObject*)> walk = [&](RE::NiAVObject* a_object) {
                if (!a_object || found.geometry) {
                    return;
                }
                if (auto* geometry = a_object->IsGeometry()) {
                    auto* property = static_cast<RE::NiProperty*>(geometry->GetRuntimeData().properties[1].get());
                    if (className(property) == "BSLightingShaderProperty") {
                        auto* shader = static_cast<RE::BSShaderProperty*>(property);
                        if (className(shader->material).find("BSLightingShaderMaterial") != std::string::npos) {
                            found = { geometry, shader };
                        }
                    }
                }
                if (auto* node = a_object->IsNode()) {
                    for (auto& child : node->children) {
                        walk(child.get());
                    }
                }
            };
            walk(a_root);
            return found;
        }

        std::string diffuseOf(RE::BSTextureSet* a_set)
        {
            const char* path = a_set ? a_set->GetTextureFilename(static_cast<RE::BSShaderProperty::TextureTypeEnum>(0)) : nullptr;
            return path ? lower(path) : std::string();
        }

        /**
         * QueueSwapTextures on the main thread runs the task at once: the settler's lit geometry's material (made unique
         * first when shared) gets a BSShaderTextureSet with the record's diffuse map, which a CreateShaderTextureSet of
         * the probe's (tested) names too; the geometry's extra reference is given back.
         */
        Step swapTexturesStep(Context& ctx)
        {
            struct State
            {
                RE::BGSTextureSet* record = nullptr;
                std::string want;
                RE::BSGeometry* geometry = nullptr;
                std::uint32_t refs = 0;
                std::uint32_t calledAt = 0;
            };

            auto& state = ctx.state<State>();
            if (ctx.step() == 0) {
                g_swapSettler = placeSettler(ctx);
                return g_swapSettler ? Step::next() : Step::fail("no settler placed");
            }
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, g_swapSettler);
                return a_step;
            };
            const auto reference = g_swapSettler ? g_swapSettler.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return finish(Step::fail("the probe's settler is gone"));
            }
            if (!state.geometry) {
                const auto target = findLit(reference->Get3D());
                if (!target.geometry) {
                    return ctx.frame() < 400 ? Step::next() : finish(Step::fail("the settler's 3D has no geometry with a lighting shader in 400 frames"));
                }
                auto* material = static_cast<RE::BSLightingShaderMaterialBase*>(target.property->material);
                const auto current = diffuseOf(material->textureSet.get());
                for (auto* set : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSTextureSet>()) {
                    if (set && !set->textures[0].textureName.empty()) {
                        RE::NiPointer<RE::BSShaderTextureSet> made{ set->CreateShaderTextureSet() };
                        if (const auto path = diffuseOf(made.get()); !path.empty() && path != current) {
                            state.record = set;
                            state.want = path;
                            break;
                        }
                    }
                }
                if (!state.record) {
                    return finish(Step::fail("no texture set record with another diffuse map than the settler's"));
                }
                state.geometry = target.geometry;
                state.refs = target.geometry->refCount;
                ctx.note("swap",
                    std::format("{} ({}) from '{}' to {:08X} '{}'", target.geometry->name.c_str(), className(target.geometry), current, state.record->GetFormID(), state.want));
                RE::TaskQueueInterface::GetSingleton()->QueueSwapTextures(target.geometry, state.record);
                state.calledAt = ctx.frame();
            }
            // queued when not called on the main thread: the next frames' task run applies it
            const auto target = findLit(reference->Get3D());
            auto* material = target.property ? static_cast<RE::BSLightingShaderMaterialBase*>(target.property->material) : nullptr;
            auto* set = material ? material->textureSet.get() : nullptr;
            const auto now = diffuseOf(set);
            if (target.geometry != state.geometry) {
                return finish(Step::fail("the settler's lit geometry changed under the probe"));
            }
            if (now != state.want && ctx.frame() - state.calledAt < 60) {
                return Step::next();
            }
            ctx.note("after", std::format("{} '{}', geometry refs {} -> {}", className(set), now, state.refs, state.geometry->refCount));
            if (className(set) != "BSShaderTextureSet" || now != state.want) {
                return finish(Step::fail("the geometry's material doesn't have the record's shader texture set"));
            }
            if (state.geometry->refCount != state.refs) {
                return finish(Step::fail("the task kept a reference on the geometry"));
            }
            return finish(Step::pass());
        }

        // ------------------------------------------------------------------------------------------- NiTexture::Create(path)

        using LoadTexture = void (*)(void*, RE::NiTexture*);

        std::atomic<LoadTexture> g_loadOriginal{ nullptr };
        std::atomic<std::uint32_t> g_loadThread{ 0 };
        std::atomic<RE::NiTexture*> g_loadSeen{ nullptr };
        std::string g_loadPath;

        /**
         * The manager's LoadTexture (slot 0x1A) while the probe's Create(path) runs: Create(path) makes its texture with
         * no stream, and LoadTexture builds its reader from that stream (VR 0x29391F0 -> BSResourceNiBinaryStream
         * 0x1C12C50 dereferences it). On the probe's thread, for a texture with none, it opens the path as the stream
         * overloads do, then calls the game's.
         */
        void loadTextureHook(void* a_manager, RE::NiTexture* a_texture)
        {
            const auto original = g_loadOriginal.load();
            if (a_texture && !a_texture->stream && GetCurrentThreadId() == g_loadThread.load()) {
                g_loadSeen = a_texture;
                RE::BSResourceNiBinaryStream file{ g_loadPath };
                if (file.good()) {
                    a_texture->stream = RE::BSTSmartPointer<RE::BSResource::Stream>{ file.stream };
                }
                if (a_texture->stream) {
                    original(a_manager, a_texture);
                }
                return;
            }
            original(a_manager, a_texture);
        }

        /**
         * NiTexture::Create(path, false, false) on a DDS of the probe's, with LoadTexture's stream given by the hook: the
         * hook sees the very texture Create returns, named by the path, and the texture loads at the DDS's size. The
         * manager's slot is put back before the checks.
         */
        Step createPathStep(Context& ctx)
        {
            const auto file = probeDds("r13-path.dds");
            const RemoveOnExit cleanup{ file };
            if (!writeDds(file, 8, 4, 1)) {
                return Step::fail("the probe's DDS couldn't be written");
            }
            g_loadPath = "Textures\\REBenchProbe\\r13-path.dds";
            if (RE::BSResourceNiBinaryStream probe{ g_loadPath }; !probe.good()) {
                return Step::fail("the probe's DDS doesn't open as a loose file");
            }
            auto* manager = RE::BSShaderResourceManager::GetSingleton();
            if (!manager) {
                return Step::fail("no renderer resource manager");
            }
            const auto slot = *reinterpret_cast<std::uintptr_t*>(manager) + 0x1A * sizeof(std::uintptr_t);
            const auto original = *reinterpret_cast<const std::uintptr_t*>(slot);
            g_loadOriginal = reinterpret_cast<LoadTexture>(original);
            g_loadThread = GetCurrentThreadId();
            g_loadSeen = nullptr;
            REL::safe_write(slot, reinterpret_cast<std::uintptr_t>(&loadTextureHook));
            if (*reinterpret_cast<const std::uintptr_t*>(slot) != reinterpret_cast<std::uintptr_t>(&loadTextureHook)) {
                REL::safe_write(slot, original);
                return Step::fail("the manager's LoadTexture slot didn't take the hook: Create(path) not called");
            }
            RE::BSFixedString path{ g_loadPath.c_str() };
            RE::NiPointer<RE::NiTexture> texture{ RE::NiTexture::Create(path, false, false) };
            REL::safe_write(slot, original);
            g_loadThread = 0;
            const auto desc = descOf(texture ? texture->rendererTexture : nullptr);
            ctx.note("Create(path)",
                std::format("{} '{}', LoadTexture saw {}, {}x{}",
                    className(texture.get()),
                    texture ? texture->name.c_str() : "",
                    g_loadSeen.load() == texture.get() ? "it" : "another texture",
                    desc.Width,
                    desc.Height));
            if (!texture || className(texture.get()) != "NiTexture") {
                return Step::fail("Create(path) made no NiTexture");
            }
            if (lower(texture->name.c_str()) != lower(g_loadPath)) {
                return Step::fail("Create(path)'s texture isn't named by the path");
            }
            if (g_loadSeen.load() != texture.get()) {
                return Step::fail("Create(path) didn't hand its texture to the manager's LoadTexture");
            }
            if (desc.Width != 8 || desc.Height != 4) {
                return Step::fail("the texture didn't load at the DDS's 8 x 4");
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("R13", "render-fade-node", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BSFadeNode GetMeshLODFadeDistances (radius flag: one scale), CheckFadeRadius (bound radius, fades 1 / culled far) and OnVisibleCamera "
                           "(the culler's frame counter) on a node of the probe's, judged by the engine's fade globals" },
        fadeNodeStep);

    REBENCH_PROBE("R13", "render-texture-degrade", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 320,
            .description = "TextureDegrade on a 64x64 7-mip texture of the probe's: the resource creator's thread copies it (watched) and the texture ends 16x16, 5 mips" },
        degradeStep);

    REBENCH_PROBE("R13", "render-texture-purge", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BSTextureDB PurgeUnusedTextures (1 / 64 passes of the release queue's cursor), TES::CleanUpUnusedTextures and CacheClear (its queue call "
                           "sees the thread's release flag)" },
        purgeStep);

    REBENCH_PROBE("R13", "render-clean-pools", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "MemoryManager::CleanPools decommits the unused small-block pages the probe's blocks left at the pool's top, the free path's own pop "
                           "deferred by a hook for the probe's frees (top, free-chunk count, page ring, VirtualQuery); skipped under Buffout 4's / Addictol's memory manager" },
        cleanPoolsStep);

    REBENCH_PROBE("R13", "render-sky-effects", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Sky::ClearReferenceEffects releases the sky's two reference effects (the probe's stand-ins in an interior) and clears their controllers" },
        skyEffectsStep);

    REBENCH_PROBE("R13", "render-sky-hdr", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Sky::UpdateHDRValues with the sky's mode kNone copies image space 0x167's data into the current HDR block; kInterior leaves it; both put back" },
        skyHdrStep);

    REBENCH_PROBE("R13", "render-pipboy-mask", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "ImageSpaceEffectHDR::UsePipboyScreenMask follows Game.EnablePipboyHDRMask, its one writer, called through the VM and put back" },
        pipboyMaskStep);

    REBENCH_PROBE("R13", "render-swap-textures", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 520,
            .description = "TaskQueueInterface::QueueSwapTextures on a settler of the probe's: its lit material gets the record's shader texture set" },
        swapTexturesStep);

    REBENCH_PROBE("R13", "render-texture-create-path", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "NiTexture::Create(path) on a DDS of the probe's, the stream its loader reads given by a one-call hook on the manager's LoadTexture" },
        createPathStep);
}

namespace re_bench::probe::r13_render_calls
{
    namespace
    {
        using namespace d_common;

        // ---- render-interface3d-passes: ProcessQueuedLights, ResetZPrePass, ClearRenderPasses

        /**
         * The six per-frame z-prepass counters: Renderer::Begin zeroes them, VR 0x1D95270 counts them up with lock xadd,
         * the draw at VR 0x1D955E0 reads them, and ResetZPrePass zeroes them again (OG DAT_14609DBD8 .. DBEC, the
         * address library's own IDs; NG/AE 2704458 .. 2704463).
         */
        std::array<std::uint32_t, 6> zPrePassCounters()
        {
            static const std::array<REL::Relocation<std::uint32_t*>, 6> counters{ REL::Relocation<std::uint32_t*>{ REL::VariantID(844802, 2704458, 0x60F3D10) },
                REL::Relocation<std::uint32_t*>{ REL::VariantID(163482, 2704459, 0x60F3D14) },
                REL::Relocation<std::uint32_t*>{ REL::VariantID(1064092, 2704460, 0x60F3D18) },
                REL::Relocation<std::uint32_t*>{ REL::VariantID(382658, 2704461, 0x60F3D1C) },
                REL::Relocation<std::uint32_t*>{ REL::VariantID(1283533, 2704462, 0x60F3D20) },
                REL::Relocation<std::uint32_t*>{ REL::VariantID(602241, 2704463, 0x60F3D24) } };
            std::array<std::uint32_t, 6> values{};
            for (std::size_t i = 0; i < counters.size(); ++i) {
                values[i] = *counters[i].get();
            }
            return values;
        }

        /**
         * The probe's renderer and its scene, kept across steps: the renderer must be released whichever way the probe ends.
         */
        struct Own3D
        {
            RE::Interface3D::Renderer* renderer = nullptr;
            RE::NiPointer<RE::NiNode> node;
            const void* screenSSN = nullptr;
            std::uint32_t enabledAt = 0;
            std::array<std::uint32_t, 6> before{};
        };

        Own3D g_own3D;

        void releaseOwn3D()
        {
            if (g_own3D.renderer) {
                g_own3D.renderer->Disable();
                g_own3D.renderer->Release();
            }
            g_own3D = {};
        }

        Step interface3DStep(Context& ctx)
        {
            using namespace d_watch;
            const std::vector<re::WatchSpec> specs{ ShadowSceneNode__ProcessQueuedLights(), BSGraphics__Renderer__ResetZPrePass(), BSShaderUtil__ClearRenderPasses() };
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                releaseOwn3D();
                for (auto* watch : watches) {
                    watch->clear();
                }
                // what ResetZPrePass leaves in the counters, read on the calling thread as the call returns
                keepText(*watches[1], [](const re::WatchCall&) {
                    const auto values = zPrePassCounters();
                    return std::format("{} {} {} {} {} {}", values[0], values[1], values[2], values[3], values[4], values[5]);
                });
                g_own3D.before = zPrePassCounters();
                // a renderer of the probe's own, its screen scene an empty node, drawn by the deferred main-screen path
                // (VR 0xB035B0 -> 0xB03D60 with its sixth argument 0 when defRenderMainScreen is set, OG 917134)
                const RE::BSFixedString name{ "REBenchProbe3D" };
                auto* renderer = RE::Interface3D::Renderer::GetByName(name);
                if (!renderer) {
                    renderer = RE::Interface3D::Renderer::Create(name, RE::UI_DEPTH_PRIORITY::kStandard3DModel, 0.0F, true);
                }
                if (!renderer) {
                    return Step::fail("Interface3D::Renderer::Create made no renderer");
                }
                g_own3D.renderer = renderer;
                g_own3D.node.reset(RE::NiNode::Create(0));
                g_own3D.node->name = RE::BSFixedString("REBenchProbe3D");
                g_own3D.screenSSN = renderer->screenSSN.get();
                renderer->MainScreen_SetScreenAttached3D(g_own3D.node.get());
                renderer->MainScreen_SetUseDeferredRenderer(true);
                renderer->Enable(false);
                g_own3D.enabledAt = ctx.frame();
                ctx.note("screenSSN", className(g_own3D.screenSSN));
                return Step::next();
            }
            const auto onOwn = [](const re::Watch& a_watch, const void* a_want) {
                for (const auto& call : a_watch.recent()) {
                    if (call.args[0] == reinterpret_cast<std::uint64_t>(a_want)) {
                        return true;
                    }
                }
                return false;
            };
            const bool seen = onOwn(*watches[0], g_own3D.screenSSN) && watches[1]->calls() > 0 && onOwn(*watches[2], g_own3D.node.get());
            if (!seen && ctx.frame() - g_own3D.enabledAt < 120) {
                return Step::next();
            }
            const auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            const auto ssn = g_own3D.screenSSN;
            const auto node = static_cast<const void*>(g_own3D.node.get());
            ctx.note("counters before",
                std::format("{} {} {} {} {} {}", g_own3D.before[0], g_own3D.before[1], g_own3D.before[2], g_own3D.before[3], g_own3D.before[4], g_own3D.before[5]));
            auto why = firstOf({
                judge(ctx, specs[0], *watches[0], argClass(0, "ShadowSceneNode")),
                onOwn(*watches[0], ssn) ? std::nullopt : std::optional<std::string>("ProcessQueuedLights was never called on the probe renderer's screen ShadowSceneNode"),
                judge(ctx,
                    specs[1],
                    *watches[1],
                    [renderer](const re::WatchCall& a_call) -> std::optional<std::string> {
                        if (a_call.args[0] != reinterpret_cast<std::uint64_t>(renderer)) {
                            return "called on another object than the renderer";
                        }
                        const auto kept = keptText(a_call);
                        return kept == "0 0 0 0 0 0" || kept == "(not kept)" ? std::nullopt : std::optional<std::string>("left the z-prepass counters at " + kept);
                    }),
                judge(ctx,
                    specs[2],
                    *watches[2],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        return a_call.args[0] ? std::nullopt : std::optional<std::string>("called on no object");
                    }),
                onOwn(*watches[2], node) ? std::nullopt : std::optional<std::string>("ClearRenderPasses was never called on the probe renderer's screen node"),
            });
            if (!why) {
                // at least one ResetZPrePass of the window must have had its counters kept
                bool kept = false;
                for (const auto& call : watches[1]->recent()) {
                    kept = kept || keptText(call) == "0 0 0 0 0 0";
                }
                if (!kept) {
                    why = "no ResetZPrePass call had its counters read back as zero";
                }
            }
            releaseOwn3D();
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- render-scaleform-context: RemoveCaptureNotify, IsBatchingDisabled, on a movie of the probe's

        /**
         * A menu that is never registered or shown: it only holds the probe's movie.
         */
        class ProbeMenu : public RE::IMenu
        {};

        /**
         * A ContextCaptureNotify of the probe's own, laid out as the engine reads one (vtable, prev 08, next 10, owner 18:
         * VR 0x21CAC30), with a table of no-ops for the four virtuals the render context may call.
         */
        struct OwnNotify
        {
            const void* const* vtable = nullptr;
            OwnNotify* prev = nullptr;
            OwnNotify* next = nullptr;
            const void* owner = nullptr;
        };

        void* notifyDestroy(void* a_this, unsigned)
        {
            return a_this;
        }

        void notifyNoArgs(void*)
        {}

        void notifyOneArg(void*, void*)
        {}

        void notifyShutdown(void*, bool)
        {}

        const void* const NOTIFY_VTABLE[]{ reinterpret_cast<const void*>(&notifyDestroy),
            reinterpret_cast<const void*>(&notifyNoArgs),
            reinterpret_cast<const void*>(&notifyOneArg),
            reinterpret_cast<const void*>(&notifyShutdown) };

        /**
         * The list's sentinel as a node: the List root at Context + 0x78 is a node's prev/next at +8, so the sentinel
         * "node" starts 8 bytes before it.
         */
        OwnNotify* sentinel(RE::Scaleform::Render::Context& a_context)
        {
            return reinterpret_cast<OwnNotify*>(reinterpret_cast<std::byte*>(&a_context.captureNotifyList) - 8);
        }

        bool inList(RE::Scaleform::Render::Context& a_context, const OwnNotify* a_notify)
        {
            auto* end = sentinel(a_context);
            std::size_t guard = 0;
            for (auto* node = end->next; node && node != end && guard < 4096; node = node->next, ++guard) {
                if (node == a_notify) {
                    return true;
                }
            }
            return false;
        }

        void linkFront(RE::Scaleform::Render::Context& a_context, OwnNotify& a_notify)
        {
            auto* end = sentinel(a_context);
            a_notify.prev = end;
            a_notify.next = end->next;
            end->next->prev = &a_notify;
            end->next = &a_notify;
        }

        CRITICAL_SECTION* captureSection(RE::Scaleform::Render::Context& a_context)
        {
            // RemoveCaptureNotify enters captureLock + 0x10 (VR 0x21CAC49) before it touches the list
            return reinterpret_cast<CRITICAL_SECTION*>(reinterpret_cast<std::byte*>(a_context.captureLock.get()) + 0x10);
        }

        /**
         * RemoveCaptureNotify on two notifies of the probe's in its own movie's render context: the one the context owns
         * leaves the list (walked by the probe) with its links and owner cleared, the one owned by another context stays.
         */
        std::optional<std::string> captureNotifyCheck(Context& ctx, RE::Scaleform::GFx::Movie& a_movie)
        {
            auto& context = static_cast<RE::Scaleform::GFx::MovieImpl&>(a_movie).renderContext;
            // the movie was made on this thread a step ago: its context's creator is this thread, its lock is there
            const auto creator = reinterpret_cast<std::uintptr_t>(context.createThreadID);
            ctx.note("context", std::format("creator thread {} (this {}), lock {}", creator, GetCurrentThreadId(), static_cast<const void*>(context.captureLock.get())));
            if (creator != GetCurrentThreadId() || !context.captureLock || !sentinel(context)->next) {
                return "MovieImpl::renderContext doesn't read as the render context this thread made (creator, lock, list)";
            }
            OwnNotify own{ NOTIFY_VTABLE, nullptr, nullptr, &context };
            OwnNotify other{ NOTIFY_VTABLE, nullptr, nullptr, reinterpret_cast<const void*>(0x10) };
            {
                auto* section = captureSection(context);
                EnterCriticalSection(section);
                linkFront(context, own);
                linkFront(context, other);
                LeaveCriticalSection(section);
            }
            context.RemoveCaptureNotify(reinterpret_cast<RE::Scaleform::Render::ContextCaptureNotify*>(&own));
            context.RemoveCaptureNotify(reinterpret_cast<RE::Scaleform::Render::ContextCaptureNotify*>(&other));
            auto* section = captureSection(context);
            EnterCriticalSection(section);
            const bool ownGone = !inList(context, &own);
            const bool otherKept = inList(context, &other);
            if (otherKept) {
                other.prev->next = other.next;
                other.next->prev = other.prev;
            }
            if (!ownGone) {
                own.prev->next = own.next;
                own.next->prev = own.prev;
            }
            LeaveCriticalSection(section);
            const auto cleared = reinterpret_cast<std::intptr_t>(own.prev) == -1 && reinterpret_cast<std::intptr_t>(own.next) == -1 && own.owner == nullptr;
            ctx.note("RemoveCaptureNotify", std::format("own: gone {}, links and owner cleared {}; another context's: kept {}", ownGone, cleared, otherKept));
            if (!ownGone || !cleared) {
                return "RemoveCaptureNotify didn't take the context's own notify off its list and clear its links and owner";
            }
            if (!otherKept) {
                return "RemoveCaptureNotify took off a notify another context owns";
            }
            return std::nullopt;
        }

        /**
         * scaleform.gfx.DisplayObjectEx's class object in the movie's ActionScript: by its path, else through an
         * instance's constructor.
         */
        std::optional<RE::Scaleform::GFx::Value> displayObjectEx(RE::Scaleform::GFx::Movie& a_movie)
        {
            RE::Scaleform::GFx::Value found;
            if (a_movie.GetVariable(&found, "scaleform.gfx.DisplayObjectEx") && found.IsObject()) {
                return found;
            }
            RE::Scaleform::GFx::Value instance;
            a_movie.CreateObject(&instance, "scaleform.gfx.DisplayObjectEx");
            if (instance.IsObject() && instance.GetMember("constructor", &found) && found.IsObject()) {
                return found;
            }
            return std::nullopt;
        }

        /**
         * DisplayObjectEx.disableBatching(root, b) then isBatchingDisabled(root), for true and false: the engine's AS3
         * native calls TreeNode::IsBatchingDisabled on the clip's render node (AE 0x1CE5390 -> 0x1BD0020), watched.
         */
        std::optional<std::string> batchingCheck(Context& ctx, RE::Scaleform::GFx::Movie& a_movie, re::Watch& a_watch)
        {
            auto ex = displayObjectEx(a_movie);
            RE::Scaleform::GFx::Value root;
            if (!ex || !a_movie.GetVariable(&root, "root") || !root.IsDisplayObject()) {
                return "the movie has no DisplayObjectEx class or no root clip to ask about batching";
            }
            std::array<bool, 2> answers{};
            std::array<std::uint64_t, 2> watched{ 2, 2 };
            for (std::size_t i = 0; i < 2; ++i) {
                const bool disable = i == 0;
                const std::array<RE::Scaleform::GFx::Value, 2> set{ root, RE::Scaleform::GFx::Value(disable) };
                ex->Invoke("disableBatching", nullptr, set.data(), set.size());
                const auto before = a_watch.calls();
                RE::Scaleform::GFx::Value answer;
                ex->Invoke("isBatchingDisabled", &answer, &root, 1);
                answers[i] = answer.IsBoolean() && answer.GetBoolean();
                if (a_watch.calls() > before) {
                    watched[i] = a_watch.recent().back().result & 0xFF;
                }
            }
            ctx.note("IsBatchingDisabled", std::format("ActionScript answers {} / {}, the watched calls {} / {}", answers[0], answers[1], watched[0], watched[1]));
            if (watched[0] != 1 || watched[1] != 0) {
                return "TreeNode::IsBatchingDisabled didn't answer true after disableBatching(true) and false after disableBatching(false)";
            }
            if (!answers[0] || answers[1]) {
                return "ActionScript's isBatchingDisabled doesn't give what the watched call answered";
            }
            return std::nullopt;
        }

        std::unique_ptr<ProbeMenu> g_contextMenu;

        Step scaleformContextStep(Context& ctx)
        {
            using namespace d_watch;
            const std::vector<re::WatchSpec> specs{ Scaleform__Render__ContextImpl__Context__RemoveCaptureNotify(), Scaleform__Render__TreeNode__IsBatchingDisabled() };
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    watch->clear();
                }
                // the notify a dying context takes off: unlinked and ownerless as the call returns
                keepText(*watches[0], [](const re::WatchCall& a_call) {
                    const auto* notify = reinterpret_cast<const OwnNotify*>(a_call.args[1]);
                    return std::string(notify && reinterpret_cast<std::intptr_t>(notify->next) == -1 && !notify->owner ? "unlinked" : "linked");
                });
                g_contextMenu.reset(new ProbeMenu());
                if (!RE::BSScaleformManager::GetSingleton()->LoadMovieEx(*g_contextMenu, "Interface/FaderMenu.swf") || !g_contextMenu->uiMovie) {
                    g_contextMenu.reset();
                    return Step::fail("LoadMovieEx gave the probe's menu no movie");
                }
                return Step::next();
            }
            if (ctx.step() == 1) {
                auto& movie = *g_contextMenu->uiMovie;
                const auto why = firstOf({ captureNotifyCheck(ctx, movie), batchingCheck(ctx, movie, *watches[1]) });
                // the movie goes with the menu: its context shuts down and takes its own notifies off (watched)
                watches[0]->clear();
                g_contextMenu.reset();
                if (why) {
                    return Step::fail(*why);
                }
                return Step::next();
            }
            if (ctx.frame() < 30) {
                return Step::next();
            }
            const auto why = judgeSeen(ctx, specs[0], *watches[0], [](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto kept = keptText(a_call);
                return kept != "linked" ? std::nullopt : std::optional<std::string>("the context's teardown left a notify linked");
            });
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- render-scaleform-waits (Crashy): Event::Wait under BitmapData's command queue, WaitCondition::Wait on
        //      the event the engine just waited on

        re::WatchSpec eventWait()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(771663, 2284633) };
            // as D/scaleform-tree's: 1.10.163 0x203E320, 1.10.984 0x19617E0, 1.11.240 0x1A7CAB0, VR 0x20C6CF0
            return { .binding = "Scaleform::Event::Wait", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        /**
         * Every E8 call of WaitCondition::Wait (its start is `mov rcx, [rcx]; jmp`: no room for a hook) but the two in
         * Event::Wait, which D/scaleform-tree's watch holds: og 25 - 2, ng / ae 22 - 2, vr 25 - 2 (read off the exes).
         */
        re::WatchSpec waitConditionEverywhere()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(451792, 2284705) };
            static const std::array<std::vector<std::uintptr_t>, 4> SITES{ {
                { 0x203b96b,
                    0x203ba9b,
                    0x203c177,
                    0x203c18e,
                    0x203cab9,
                    0x203cade,
                    0x203cf6a,
                    0x203cf8c,
                    0x203d85b,
                    0x203d884,
                    0x203d8b3,
                    0x203e505,
                    0x203e520,
                    0x213db20,
                    0x213dc70,
                    0x21f6c5d,
                    0x21ff033,
                    0x21ff0cb,
                    0x21ff16e,
                    0x21ff23c,
                    0x21ff28d,
                    0x23f5d0b,
                    0x23f63c0 },
                { 0x195f93d,
                    0x195fa8d,
                    0x19604ad,
                    0x19604d0,
                    0x1960f5d,
                    0x1960f8b,
                    0x1960fb7,
                    0x19619c5,
                    0x19619ee,
                    0x1a24513,
                    0x1a24662,
                    0x1abe55d,
                    0x1ac4795,
                    0x1ac482d,
                    0x1ac48c4,
                    0x1ac4930,
                    0x1ac49ce,
                    0x1ac4a0f,
                    0x1c6ba8d,
                    0x1c6c1de },
                { 0x1a7ac0d,
                    0x1a7ad5d,
                    0x1a7b77d,
                    0x1a7b7a0,
                    0x1a7c22d,
                    0x1a7c25b,
                    0x1a7c287,
                    0x1a7cc95,
                    0x1a7ccbe,
                    0x1b3fc43,
                    0x1b3fd92,
                    0x1bd9c7d,
                    0x1bdfeb5,
                    0x1bdff4d,
                    0x1bdffe4,
                    0x1be0050,
                    0x1be00ee,
                    0x1be012f,
                    0x1d9992d,
                    0x1d9a07e },
                { 0x20c433b,
                    0x20c446b,
                    0x20c4b47,
                    0x20c4b5e,
                    0x20c5489,
                    0x20c54ae,
                    0x20c593a,
                    0x20c595c,
                    0x20c622b,
                    0x20c6254,
                    0x20c6283,
                    0x20c6ed5,
                    0x20c6ef0,
                    0x21c7c30,
                    0x21c7d80,
                    0x2280d6d,
                    0x2289143,
                    0x22891db,
                    0x228927e,
                    0x228934c,
                    0x228939d,
                    0x247fe1b,
                    0x24804d0 },
            } };
            return { .binding = "Scaleform::WaitCondition::Wait (every call)", .function = at.address(), .sites = d_sites::absolute(SITES) };
        }

        std::atomic<bool> g_waitArmed{ false };
        std::atomic<bool> g_waitDone{ false };
        std::atomic<bool> g_waitTimedOut{ false };
        std::atomic<long long> g_waitMicros{ 0 };

        /**
         * Once, on the first Event::Wait after the probe arms it: with the event's own mutex locked, its condition waited
         * on for 20 ms. Nothing signals a set event, so the wait must time out (false) after about that long.
         */
        void waitOnTheEvent(const re::WatchCall& a_call)
        {
            bool armed = true;
            if (!g_waitArmed.compare_exchange_strong(armed, false)) {
                return;
            }
            auto* event = reinterpret_cast<RE::Scaleform::Event*>(a_call.args[0]);
            event->stateMutex.DoLock();
            const auto start = std::chrono::steady_clock::now();
            const bool signalled = event->stateWaitCondition.Wait(&event->stateMutex, 20);
            const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
            event->stateMutex.Unlock();
            g_waitTimedOut = !signalled;
            g_waitMicros = micros;
            g_waitDone = true;
        }

        std::unique_ptr<ProbeMenu> g_waitMenu;

        Step scaleformWaitsStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ eventWait(), waitConditionEverywhere() };
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    watch->clear();
                }
                watches[0]->setAfter(&waitOnTheEvent);
                g_waitDone = false;
                g_waitMenu.reset(new ProbeMenu());
                if (!RE::BSScaleformManager::GetSingleton()->LoadMovieEx(*g_waitMenu, "Interface/FaderMenu.swf") || !g_waitMenu->uiMovie) {
                    g_waitMenu.reset();
                    return Step::fail("LoadMovieEx gave the probe's menu no movie");
                }
                return Step::next();
            }
            if (ctx.step() == 1) {
                // BitmapData's DrawableImage: fillRect queues a command, getPixel needs it done, through
                // DICommandQueue::ExecuteCommandsAndWait (OG 247502), which always ends in Event::Wait(-1)
                auto& movie = *g_waitMenu->uiMovie;
                RE::Scaleform::GFx::Value bitmap;
                const std::array<RE::Scaleform::GFx::Value, 4> made{ RE::Scaleform::GFx::Value(8.0),
                    RE::Scaleform::GFx::Value(8.0),
                    RE::Scaleform::GFx::Value(false),
                    RE::Scaleform::GFx::Value(static_cast<double>(0xFF000000u)) };
                movie.CreateObject(&bitmap, "flash.display.BitmapData", made.data(), static_cast<std::uint32_t>(made.size()));
                RE::Scaleform::GFx::Value rect;
                const std::array<RE::Scaleform::GFx::Value, 4> corners{ RE::Scaleform::GFx::Value(0.0),
                    RE::Scaleform::GFx::Value(0.0),
                    RE::Scaleform::GFx::Value(8.0),
                    RE::Scaleform::GFx::Value(8.0) };
                movie.CreateObject(&rect, "flash.geom.Rectangle", corners.data(), static_cast<std::uint32_t>(corners.size()));
                if (!bitmap.IsObject() || !rect.IsObject()) {
                    g_waitMenu.reset();
                    return Step::fail("the movie made no BitmapData or Rectangle");
                }
                g_waitArmed = true;
                const std::array<RE::Scaleform::GFx::Value, 2> fill{ rect, RE::Scaleform::GFx::Value(static_cast<double>(0xFF3366CCu)) };
                bitmap.Invoke("fillRect", nullptr, fill.data(), fill.size());
                const std::array<RE::Scaleform::GFx::Value, 2> at{ RE::Scaleform::GFx::Value(3.0), RE::Scaleform::GFx::Value(4.0) };
                RE::Scaleform::GFx::Value pixel;
                bitmap.Invoke("getPixel", &pixel, at.data(), at.size());
                bitmap.Invoke("dispose");
                g_waitArmed = false;
                const auto colour = pixel.IsNumber() ? static_cast<std::uint32_t>(pixel.GetNumber()) : pixel.IsUInt() ? pixel.GetUInt() : 0xFFFFFFFFu;
                ctx.note("getPixel", std::format("{:#08x}", colour));
                g_waitMenu.reset();
                if (colour != 0x3366CCu) {
                    return Step::fail("getPixel didn't read the colour fillRect wrote");
                }
                return Step::next();
            }
            ctx.note("WaitCondition::Wait on the event", g_waitDone ? std::format("timed out {}, {} us", g_waitTimedOut.load(), g_waitMicros.load()) : "not run");
            auto why = firstOf({
                judge(ctx,
                    specs[0],
                    *watches[0],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        // the command queue waits without a limit: the call returns only once the event is set
                        const auto delay = static_cast<std::uint32_t>(a_call.args[1]);
                        return delay != UINT32_MAX || (a_call.result & 0xFF) == 1 ? std::nullopt : std::optional<std::string>("an unlimited wait returned false");
                    }),
                judgeSeen(ctx,
                    specs[1],
                    *watches[1],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        return (a_call.result & 0xFF) <= 1 ? std::nullopt : std::optional<std::string>("an answer that isn't a bool");
                    }),
            });
            if (!why && !g_waitDone) {
                why = "no Event::Wait came while BitmapData ran, so WaitCondition::Wait wasn't called on an event";
            }
            if (!why && (!g_waitTimedOut || g_waitMicros < 15000)) {
                why = std::format("WaitCondition::Wait(20 ms) on a set event's condition returned {} after {} us, not a time-out", !g_waitTimedOut, g_waitMicros.load());
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- render-lost-device (Crashy): LostDevice, then the engine's own Initialize before anything draws a movie

        /**
         * Counts the renderer's SFRendererInitializedEvents.
         */
        class InitializedSink : public RE::BSTEventSink<RE::SFRendererInitializedEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::SFRendererInitializedEvent&, RE::BSTEventSource<RE::SFRendererInitializedEvent>*) override
            {
                ++events;
                return RE::BSEventNotifyControl::kContinue;
            }

            std::uint32_t events = 0;
        };

        InitializedSink g_initializedSink;

        Step lostDeviceStep(Context& ctx)
        {
            auto* manager = RE::BSScaleformManager::GetSingleton();
            auto* renderer = manager ? manager->renderer : nullptr;
            if (!renderer) {
                return Step::fail("no Scaleform renderer");
            }

            struct State
            {
                bool ran = false;
                bool wentDown = false;
                bool cameBack = false;
                std::uint32_t events = 0;
                std::uint32_t ranAt = 0;
            };

            auto& state = ctx.state<State>();
            if (!state.ran) {
                const auto step = re::runInDrawPass(ctx, [renderer, s = &state](const f4cf::render::DrawFrame&) -> std::optional<std::string> {
                    // the D run crashed in the same frame's next movie draw (ConvertVertices_Buffered): LostDevice shuts the
                    // HAL down (VR 0x20D7AD0: HAL slot 0x308, then the flag), so Initialize brings it back (HAL slot 0x300)
                    // before the UI draws again, as Main::Swap would only at the next frame's start
                    g_initializedSink.events = 0;
                    renderer->RegisterSink(&g_initializedSink);
                    renderer->LostDevice();
                    s->wentDown = !renderer->IsInitialized();
                    renderer->Initialize();
                    s->cameBack = renderer->IsInitialized();
                    renderer->UnregisterSink(&g_initializedSink);
                    s->events = g_initializedSink.events;
                    return std::nullopt;
                });
                if (step.outcome == Step::Outcome::Next) {
                    return step;
                }
                state.ran = true;
                state.ranAt = ctx.frame();
                if (step.outcome == Step::Outcome::Fail) {
                    return step;
                }
                ctx.note("LostDevice", std::format("down {}, Initialize brought it back {}, {} initialised events", state.wentDown, state.cameBack, state.events));
                if (!state.wentDown) {
                    return Step::fail("after LostDevice the renderer still reads initialised");
                }
                if (!state.cameBack) {
                    return Step::fail("Initialize after LostDevice left the renderer uninitialised");
                }
                return Step::next();
            }
            // the movies draw on through the re-made HAL for a second
            if (ctx.frame() - state.ranAt < 60) {
                return Step::next();
            }
            return renderer->IsInitialized() ? Step::pass() : Step::fail("the renderer went uninitialised again after the re-initialisation");
        }
    }

    REBENCH_PROBE("R13", "render-interface3d-passes", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "an Interface3D renderer of the probe's own with a deferred main screen: the engine calls ProcessQueuedLights on its ShadowSceneNode, "
                           "ResetZPrePass (the z-prepass counters zero after) and ClearRenderPasses on its node; released after" },
        interface3DStep);

    REBENCH_PROBE("R13", "render-scaleform-context", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "a movie of the probe's: RemoveCaptureNotify on two notifies of its own in the movie's render context (the list walked); DisplayObjectEx's "
                           "batching flag set and asked through ActionScript, IsBatchingDisabled watched; the movie's teardown watched" },
        scaleformContextStep);

    REBENCH_PROBE("R13", "render-scaleform-waits", Safety::Crashy,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 60,
            .byName = true,
            .description = "CRASHY (may hang): BitmapData fillRect + getPixel in a movie of the probe's wait on the command queue's Event (Event::Wait watched); "
                           "WaitCondition::Wait(20 ms) on that event's condition times out" },
        scaleformWaitsStep);

    REBENCH_PROBE("R13", "render-lost-device", Safety::Crashy,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .byName = true,
            .description = "CRASHY: LostDevice in the draw pass marks the renderer down, the engine's Initialize at once brings it back before the next movie draws" },
        lostDeviceStep);
}
