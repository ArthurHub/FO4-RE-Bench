// Slice S21: the render pipeline beyond S14. The renderer's singleton, its render target bookkeeping and index buffers and
// current context checked against Direct3D's own description of what the engine made; always-draw flags on the probe's own nodes, a
// shader texture set made from a texture set record, and the pre-culled objects' temporary switch.

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <algorithm>
#include <cctype>

namespace re_bench::probe
{
    namespace
    {
        // The render targets RenderTargetManager keeps properties and IDs for.
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
        constexpr std::int32_t g1_renderTargets = 144;
#else
        constexpr std::int32_t g1_renderTargets = 100;
#endif

        /**
         * Renderer::GetSingleton() holds RendererData, and RenderTargetManager's acquired flags agree with its tested
         * platform IDs. Then a free render target is acquired and released under the renderer's lock: its texture's
         * D3D11 description has the manager's width and height.
         */
        Step g1_renderTargets_step(Context& ctx)
        {
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto* data = RE::BSGraphics::RendererData::GetSingleton();
            auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
            if (!renderer || !data || !manager) {
                return Step::fail("no renderer, renderer data or render target manager");
            }
            if (&renderer->data != data) {
                return Step::fail(std::format("Renderer::GetSingleton()->data is {:p}, RendererData::GetSingleton() {:p}",
                    static_cast<const void*>(&renderer->data),
                    static_cast<const void*>(data)));
            }
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
            ctx.note("vrBytes", std::format("{} {} {}", renderer->stereoAllowed, renderer->scoped, renderer->scopePass));
#endif
            std::int32_t mismatches = 0;
            std::int32_t acquired = 0;
            for (std::int32_t i = 0; i < g1_renderTargets; ++i) {
                const bool flag = manager->QIsAcquiredRenderTarget(i);
                acquired += flag ? 1 : 0;
                if (flag != (manager->GetPlatformTargetFromRenderTarget(i) != 0xFFFFFFFF)) {
                    ++mismatches;
                }
            }
            ctx.note("acquired", std::to_string(acquired));
            if (mismatches != 0 || !manager->QIsAcquiredRenderTarget(0)) {
                return Step::fail(std::format("{} targets where QIsAcquiredRenderTarget disagrees with the platform ID; target 0 {}",
                    mismatches,
                    manager->QIsAcquiredRenderTarget(0) ? "acquired" : "free"));
            }
            ctx.note("currentTarget", std::format("{}x{}", manager->QCurrentRenderTargetWidth(), manager->QCurrentRenderTargetHeight()));
            if (manager->QCurrentRenderTargetWidth() == 0 || manager->QCurrentRenderTargetHeight() == 0) {
                return Step::fail("the current render target has no size");
            }
            ctx.note("shadowMapArray", std::to_string(manager->QShadowMapArrayDepthStencil()));

            renderer->Lock();
            std::int32_t target = -1;
            for (std::int32_t i = 1; i < g1_renderTargets; ++i) {
                const auto& properties = manager->renderTargetData[i];
                if (!manager->QIsAcquiredRenderTarget(i) && properties.width > 0 && properties.width <= 16384 && properties.height > 0) {
                    target = i;
                    break;
                }
            }
            std::string why;
            std::string sizes;
            std::int32_t free = 0;
            for (std::int32_t i = 0; i < g1_renderTargets; ++i) {
                free += manager->QIsAcquiredRenderTarget(i) ? 0 : 1;
                if (i < 12) {
                    sizes += std::format(" {}:{}x{}{}", i, manager->renderTargetData[i].width, manager->renderTargetData[i].height, manager->QIsAcquiredRenderTarget(i) ? "a" : "");
                }
            }
            ctx.note("targets", std::format("{} free;{}", free, sizes));
            if (target < 0) {
                // VR keeps every target that has a size acquired: the round trip runs on flat only
                ctx.note("roundTrip", "not run: no free render target with a size");
            } else {
                manager->AcquireRenderTarget(target);
                const auto platform = manager->GetPlatformTargetFromRenderTarget(target);
                const bool taken = manager->QIsAcquiredRenderTarget(target);
                REX::W32::D3D11_TEXTURE2D_DESC desc{};
                auto* texture = platform < std::size(data->renderTargets) ? data->renderTargets[platform].texture : nullptr;
                if (texture) {
                    texture->GetDesc(&desc);
                }
                const auto& properties = manager->renderTargetData[target];
                manager->ReleaseRenderTarget(target);
                const bool released = !manager->QIsAcquiredRenderTarget(target);
                ctx.note("roundTrip",
                    std::format("target {} platform {}: {}x{} wanted, texture {}x{}", target, platform, properties.width, properties.height, desc.width, desc.height));
                if (!taken || !texture) {
                    why = std::format("AcquireRenderTarget({}) left {}", target, !taken ? "it free" : "no texture");
                } else if (desc.width != properties.width || desc.height != properties.height) {
                    why = "the texture's size isn't the target's";
                } else if (!released) {
                    why = std::format("ReleaseRenderTarget({}) left it acquired", target);
                }
            }
            renderer->Unlock();
            if (!why.empty()) {
                return Step::fail(why);
            }
            return Step::pass(target < 0 ? "Renderer::GetSingleton() holds RendererData; the acquired flags agree with the platform IDs (no free target to acquire)"
                                         : "Renderer::GetSingleton() holds RendererData; a free render target acquired and released has the manager's size");
        }

        /**
         * GetCurrentContext() on the game thread: its D3D11 context (its own, else the renderer's immediate one) and its
         * first dynamic vertex buffer belong to the renderer's device (RendererData's, a tested binding).
         */
        Step g1_currentContext_step(Context& ctx)
        {
            auto* context = RE::BSGraphics::GetCurrentContext();
            auto* data = RE::BSGraphics::RendererData::GetSingleton();
            if (!context || !data || !data->device) {
                return Step::fail(!context ? "no current context" : "no renderer device");
            }
            // a context without its own D3D11 context (VR's main one) draws with the renderer's immediate context
            auto* d3d = context->deferredContext ? context->deferredContext : data->context;
            if (!d3d) {
                return Step::fail("no D3D11 context for the current context");
            }
            REX::W32::ID3D11Device* device = nullptr;
            d3d->GetDevice(&device);
            if (device) {
                device->Release();
            }
            // the members after the shadow states: a dynamic vertex buffer of the renderer's device
            REX::W32::ID3D11Device* bufferDevice = nullptr;
            if (auto* buffer = context->dynamicVertexBuffer[0]) {
                buffer->GetDevice(&bufferDevice);
                if (bufferDevice) {
                    bufferDevice->Release();
                }
            }
            const auto shadowOffset = reinterpret_cast<std::uintptr_t>(&context->shadowState) - reinterpret_cast<std::uintptr_t>(context);
            ctx.note("context",
                std::format("{:p}, D3D11 {:p} {}, shadowState at {:#x}",
                    static_cast<const void*>(context),
                    static_cast<const void*>(context->deferredContext),
                    !context->deferredContext                   ? "(none: the immediate one)"
                    : context->deferredContext == data->context ? "(the immediate one)"
                                                                : "(deferred)",
                    shadowOffset));
            ctx.note("dynamicVertexBuffer[0]", bufferDevice ? (bufferDevice == data->device ? "on the renderer's device" : "on another device") : "none");
            if (device != data->device) {
                return Step::fail("the context's D3D11 device isn't the renderer's");
            }
            if (bufferDevice && bufferDevice != data->device) {
                return Step::fail("the context's dynamic vertex buffer isn't on the renderer's device");
            }
            return Step::pass("GetCurrentContext's D3D11 context is on the renderer's device");
        }

        struct G1Buffer
        {
            RE::BSGraphics::IndexBuffer* buffer = nullptr;
        };

        /**
         * CreateIndexBuffer makes an index buffer of 3 indices with a reference count of 1: Direct3D's description of
         * its buffer has room for them and binds as an index buffer. DecRef releases it.
         */
        Step g1_indexBuffer_step(Context& ctx)
        {
            auto& state = ctx.state<G1Buffer>();
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            if (ctx.step() == 0) {
                std::uint16_t indices[3]{ 0, 1, 2 };
                state.buffer = renderer->CreateIndexBuffer(3, indices);
                if (!state.buffer) {
                    return Step::fail("CreateIndexBuffer gave nothing");
                }
                ctx.note("refCount", std::to_string(state.buffer->refCount));
                return Step::next();
            }
            if (!state.buffer->buffer && ctx.step() < 30) {
                return Step::next(); // the engine may make the D3D11 buffer later
            }
            REX::W32::D3D11_BUFFER_DESC desc{};
            if (state.buffer->buffer) {
                state.buffer->buffer->GetDesc(&desc);
            }
            const auto references = state.buffer->refCount;
            renderer->DecRef(state.buffer);
            ctx.note("desc", std::format("{} bytes, bind flags {:#x}", desc.byteWidth, desc.bindFlags));
            if (references != 1) {
                return Step::fail(std::format("reference count {}, not 1", references));
            }
            if (desc.byteWidth < 6 || (desc.bindFlags & REX::W32::D3D11_BIND_INDEX_BUFFER) == 0) {
                return Step::fail("the D3D11 buffer isn't an index buffer with room for 3 indices");
            }
            return Step::pass("CreateIndexBuffer made an index buffer Direct3D describes as such; DecRef released it");
        }
    }

    REBENCH_PROBE("S21", "render-targets", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Renderer::GetSingleton holds RendererData; RenderTargetManager's acquire, release and queries agree with D3D11",
        },
        g1_renderTargets_step);

    REBENCH_PROBE("S21", "index-buffer", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 40,
            .description = "Renderer::CreateIndexBuffer makes an index buffer D3D11 describes as one; DecRef releases it",
        },
        g1_indexBuffer_step);

    REBENCH_PROBE("S21", "current-context", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 3,
            .description = "BSGraphics::GetCurrentContext gives a context whose D3D11 context is on the renderer's device",
        },
        g1_currentContext_step);

    namespace
    {
        std::string g3_className(const void* a_object)
        {
            const auto rtti = a_object ? re::rttiName(a_object) : std::nullopt;
            return rtti ? rtti->name : "no object";
        }

        // Whether a_path ends with a_tail, without case and with either slash.
        bool g3_endsWith(std::string a_path, std::string a_tail)
        {
            const auto fold = [](std::string& a_text) {
                std::ranges::transform(a_text, a_text.begin(), [](const unsigned char a_c) {
                    return a_c == '/' ? '\\' : static_cast<char>(std::tolower(a_c));
                });
            };
            fold(a_path);
            fold(a_tail);
            return !a_tail.empty() && a_path.size() >= a_tail.size() && a_path.compare(a_path.size() - a_tail.size(), a_tail.size(), a_tail) == 0;
        }

        /**
         * BSUtilities::SetAlwaysDraw on a node of the probe's own with a child sets the always-draw flags (0x800, 0x2000)
         * on both, as the engine's recursion through the children does.
         */
        Step g3_alwaysDraw_step(Context& ctx)
        {
            constexpr std::uint64_t alwaysDraw = 0x800 | 0x2000;
            // NiNode(n) with n > 0 frees its children's storage in its own constructor: the engine grows a NiNode(0)'s
            RE::NiPointer<RE::NiNode> parent{ new RE::NiNode(0) };
            RE::NiPointer<RE::NiNode> child{ new RE::NiNode(0) };
            parent->AttachChild(child.get(), true);
            const auto before = parent->GetFlags() & alwaysDraw;
            RE::BSUtilities::SetAlwaysDraw(parent.get());
            ctx.note("flags", std::format("parent {:#x} to {:#x}, child {:#x}", before, parent->GetFlags() & alwaysDraw, child->GetFlags() & alwaysDraw));
            if (before != 0) {
                return Step::fail("a new node has the always-draw flags already");
            }
            if ((parent->GetFlags() & alwaysDraw) != alwaysDraw || (child->GetFlags() & alwaysDraw) != alwaysDraw) {
                return Step::fail("the node or its child lacks the always-draw flags");
            }
            return Step::pass("SetAlwaysDraw flagged the node and its child");
        }

        /**
         * BGSTextureSet::CreateShaderTextureSet on the first texture set record with a diffuse map: RTTI calls the result
         * a BSShaderTextureSet, and its first texture's file is the record's.
         */
        Step g3_shaderTextureSet_step(Context& ctx)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return Step::fail("no data handler");
            }
            RE::BGSTextureSet* record = nullptr;
            for (auto* set : handler->GetFormArray<RE::BGSTextureSet>()) {
                if (set && !set->textures[0].textureName.empty()) {
                    record = set;
                    break;
                }
            }
            if (!record) {
                return Step::fail("no texture set record with a diffuse map");
            }
            RE::NiPointer<RE::BSShaderTextureSet> made{ record->CreateShaderTextureSet() };
            if (!made) {
                return Step::fail(std::format("CreateShaderTextureSet of {:08X} gave nothing", record->GetFormID()));
            }
            const std::string recordPath{ record->textures[0].textureName.c_str() };
            const char* madePath = made->GetTextureFilename(static_cast<RE::BSShaderProperty::TextureTypeEnum>(0));
            ctx.note("set", std::format("{:08X}: {} / {} ({})", record->GetFormID(), recordPath, madePath ? madePath : "none", g3_className(made.get())));
            if (g3_className(made.get()) != "BSShaderTextureSet") {
                return Step::fail("the result isn't a BSShaderTextureSet");
            }
            if (!madePath || !(g3_endsWith(madePath, recordPath) || g3_endsWith(recordPath, madePath))) {
                return Step::fail("its first texture isn't the record's");
            }
            return Step::pass("CreateShaderTextureSet made a BSShaderTextureSet with the record's diffuse map");
        }

        /**
         * BSPreCulledObjects::SetTempDisabled(true, false) then (false, false): the engine's own temp-disable byte (OG
         * 718924) follows. Leaves the switch as it found it.
         */
        Step g3_preCulled_step(Context& ctx)
        {
            static REL::Relocation<bool*> tempDisabled{ REL::RelocationID(718924, 2712639) };
            const bool was = *tempDisabled;
            RE::BSPreCulledObjects::SetTempDisabled(true, false);
            const bool on = *tempDisabled;
            RE::BSPreCulledObjects::SetTempDisabled(false, false);
            const bool off = *tempDisabled;
            RE::BSPreCulledObjects::SetTempDisabled(was, false);
            ctx.note("tempDisabled", std::format("{} -> {} -> {}", was, on, off));
            if (!on || off) {
                return Step::fail("the temp-disable byte doesn't follow SetTempDisabled");
            }
            const auto* manager = RE::BGSDecalManager::GetSingleton();
            ctx.note("decalManager", g3_className(manager));
            if (!manager) {
                return Step::fail("no decal manager");
            }
            return Step::pass("SetTempDisabled sets and clears the temp-disable byte; the decal manager is there");
        }
    }

    REBENCH_PROBE("S21", "always-draw", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "BSUtilities::SetAlwaysDraw flags a node of the probe's own and its child",
        },
        g3_alwaysDraw_step);

    REBENCH_PROBE("S21", "shader-texture-set", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "BGSTextureSet::CreateShaderTextureSet makes a BSShaderTextureSet with the record's diffuse map",
        },
        g3_shaderTextureSet_step);

    REBENCH_PROBE("S21", "pre-culled-switch", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "BSPreCulledObjects::SetTempDisabled moves the engine's temp-disable byte; BGSDecalManager::GetSingleton is there",
        },
        g3_preCulled_step);
}
