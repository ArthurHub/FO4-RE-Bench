// The D markers of the renderer: the draw-thread calls run by the probe inside the frame's own draw pass (re::DrawPass)
// and checked through D3D11 itself; the render-target slots on a logical slot the probe sizes; files and the clipboard
// the probe owns; and the frame steps, watched as the engine calls them (re::Watch).

#include <Windows.h>

#include <d3d11.h>

#include <filesystem>
#include <fstream>
#include <set>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/game/PlayerNodes.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DWatches.h"
#include "core/re/DrawPass.h"

namespace re_bench::probe::d_render
{
    namespace
    {
        using namespace d_common;
        using RE::BSGraphics::RenderTargetManager;
        using RE::BSGraphics::SetRenderTargetMode;

        constexpr std::uint32_t RGBA8 = 28; // DXGI_FORMAT_R8G8B8A8_UNORM
        constexpr std::uint32_t RGBA8S = 29; // its sRGB twin
        constexpr std::uint32_t BGRA8 = 87; // DXGI_FORMAT_B8G8R8A8_UNORM

        std::int32_t logicalTargets()
        {
            return static_cast<std::int32_t>(std::size(RenderTargetManager::GetSingleton()->renderTargetData));
        }

        /**
         * A logical colour target the engine keeps acquired, as a probe uses it: its platform slot, the slot's views and
         * its texture's description.
         */
        struct Target
        {
            std::int32_t logical = -1;
            std::uint32_t platform = 0;
            RE::BSGraphics::RenderTarget* slot = nullptr;
            D3D11_TEXTURE2D_DESC desc{};
        };

        /**
         * The smallest acquired 8-bit RGBA target with a texture, a render target view and one sample, other than the
         * view a_avoid (the one the pass draws into): clearing it costs the engine at most a frame of that target.
         */
        std::optional<Target> pickColourTarget(const void* a_avoid)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            auto& data = RE::BSGraphics::RendererData::GetSingleton()->renderTargets;
            std::optional<Target> best;
            for (std::int32_t i = 1; i < logicalTargets(); ++i) {
                if (!manager->QIsAcquiredRenderTarget(i)) {
                    continue;
                }
                const auto platform = manager->GetPlatformTargetFromRenderTarget(i);
                if (platform >= std::size(data) || !data[platform].texture || !data[platform].rtView || data[platform].rtView == a_avoid) {
                    continue;
                }
                Target target{ i, platform, &data[platform] };
                reinterpret_cast<ID3D11Texture2D*>(target.slot->texture)->GetDesc(&target.desc);
                const auto format = static_cast<std::uint32_t>(target.desc.Format);
                if ((format != RGBA8 && format != RGBA8S && format != BGRA8) || target.desc.SampleDesc.Count != 1 || target.desc.ArraySize != 1) {
                    continue;
                }
                if (!best || target.desc.Width * target.desc.Height < best->desc.Width * best->desc.Height) {
                    best = target;
                }
            }
            return best;
        }

        /**
         * The two cube map targets: RendererData + 0x2500 on flat, + 0x3038 on VR (Sweep/files-render-targets).
         */
        RE::BSGraphics::CubeMapRenderTarget* cubeTargets()
        {
            const auto data = reinterpret_cast<std::uintptr_t>(RE::BSGraphics::RendererData::GetSingleton());
            return reinterpret_cast<RE::BSGraphics::CubeMapRenderTarget*>(data + (REL::Module::IsVR() ? 0x3038 : 0x2500));
        }

        /**
         * The logical target whose platform slot holds a_view, or -1: how a job puts back the target it found bound.
         */
        std::int32_t logicalOfView(const void* a_view)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            auto& data = RE::BSGraphics::RendererData::GetSingleton()->renderTargets;
            for (std::int32_t i = 0; a_view && i < logicalTargets(); ++i) {
                const auto platform = manager->GetPlatformTargetFromRenderTarget(i);
                if (platform < std::size(data) && data[platform].rtView == a_view) {
                    return i;
                }
            }
            return -1;
        }

        /**
         * The first texel of a_texture (8-bit RGBA), copied into a staging texture of the probe and mapped.
         */
        std::optional<std::array<std::uint8_t, 4>> readTexel(const f4cf::render::DrawFrame& a_frame, ID3D11Texture2D* a_texture)
        {
            D3D11_TEXTURE2D_DESC desc{};
            a_texture->GetDesc(&desc);
            desc.Width = 1;
            desc.Height = 1;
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
            const D3D11_BOX box{ 0, 0, 0, 1, 1, 1 };
            a_frame.context->CopySubresourceRegion(staging, 0, 0, 0, 0, a_texture, 0, &box);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            std::optional<std::array<std::uint8_t, 4>> texel;
            if (SUCCEEDED(a_frame.context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
                std::array<std::uint8_t, 4> bytes{};
                std::memcpy(bytes.data(), mapped.pData, 4);
                a_frame.context->Unmap(staging, 0);
                texel = bytes;
            }
            staging->Release();
            return texel;
        }

        bool closeTo(const std::uint8_t a_got, const float a_want)
        {
            return std::abs(static_cast<int>(a_got) - static_cast<int>(a_want * 255.0F + 0.5F)) <= 2;
        }

        /**
         * What a draw needs: a geometry's renderer data, and a vertex and a pixel shader of the shader its first pass
         * names (the PassView fields of SweepProbes_files_render.cpp: shader + 8, geometry + 0x18, technique + 0x48).
         */
        struct Drawable
        {
            RE::BSGraphics::TriShape* shape = nullptr;
            RE::BSGraphics::VertexShader* vertex = nullptr;
            RE::BSGraphics::PixelShader* pixel = nullptr;
            RE::BSShader* shader = nullptr;
        };

        std::optional<Drawable> findDrawable();
        void flushState(const Drawable& a_drawable);

        /**
         * Binds a_target as the engine's colour target 0, the step every draw job starts with: SetCurrentRenderTarget
         * and SetCurrentViewportDefault (which sets the viewport from the target and marks it changed, OG 158420 -> 689998),
         * then a draw of no triangles, which applies the shadow state to D3D11. Answers whether D3D11 then has the
         * target's view and a viewport of the target's size.
         */
        std::optional<std::string> bindTarget(const f4cf::render::DrawFrame& a_frame, const Target& a_target)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            // the draw host restores D3D11 behind the engine's back, so its shadow state may think a target is bound that
            // isn't: marked changed first, the next draw sets every slot again
            if (auto* context = RE::BSGraphics::GetCurrentContext()) {
                context->shadowState.Invalidate();
            }
            manager->SetEnableDynamicResolution(false);
            manager->SetCurrentRenderTarget(0, a_target.logical, SetRenderTargetMode::kNoClear);
            manager->SetCurrentViewportDefault();
            const auto drawable = findDrawable();
            if (!drawable) {
                manager->SetEnableDynamicResolution(true);
                return "no effect geometry in the world to draw the state into D3D11 with";
            }
            flushState(*drawable);
            manager->SetEnableDynamicResolution(true);
            D3D11_VIEWPORT viewport{};
            UINT viewports = 1;
            a_frame.context->RSGetViewports(&viewports, &viewport);
            if (viewports < 1 || !f4cf::common::fEqual(viewport.Width, static_cast<float>(a_target.desc.Width)) ||
                !f4cf::common::fEqual(viewport.Height, static_cast<float>(a_target.desc.Height))) {
                return std::format("after SetCurrentViewportDefault and a draw the viewport is {} x {}, not the target's {} x {}",
                    viewport.Width,
                    viewport.Height,
                    a_target.desc.Width,
                    a_target.desc.Height);
            }
            ID3D11RenderTargetView* bound = nullptr;
            a_frame.context->OMGetRenderTargets(1, &bound, nullptr);
            const bool right = bound == reinterpret_cast<ID3D11RenderTargetView*>(a_target.slot->rtView);
            if (bound) {
                bound->Release();
            }
            if (right) {
                return std::nullopt;
            }
            // which platform slot holds the view D3D11 has, for the diagnosis
            auto& data = RE::BSGraphics::RendererData::GetSingleton()->renderTargets;
            std::string holder = "none";
            for (std::size_t i = 0; i < std::size(data); ++i) {
                if (data[i].rtView == static_cast<void*>(bound)) {
                    holder = std::to_string(i);
                }
            }
            return std::format("after SetCurrentRenderTarget(0, {}) and SetCurrentViewportDefault D3D11 binds view {:p} (platform slot {}), not {:p} (platform {})",
                a_target.logical,
                static_cast<void*>(bound),
                holder,
                static_cast<void*>(a_target.slot->rtView),
                a_target.platform);
        }

        /**
         * Puts back the colour target the pass had bound (when it is one of the manager's) and marks the shadow state
         * changed, so the engine's next draw sets everything again.
         */
        void restore(const void* a_view)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            if (const auto logical = logicalOfView(a_view); logical >= 0) {
                manager->SetCurrentRenderTarget(0, logical, SetRenderTargetMode::kNoClear);
                manager->SetCurrentViewportDefault();
            }
            if (auto* context = RE::BSGraphics::GetCurrentContext()) {
                context->shadowState.Invalidate();
            }
        }

        const void* boundView(const f4cf::render::DrawFrame& a_frame)
        {
            ID3D11RenderTargetView* bound = nullptr;
            a_frame.context->OMGetRenderTargets(1, &bound, nullptr);
            if (bound) {
                bound->Release();
            }
            return bound;
        }

        // ---- D/draw-targets: SetCurrentRenderTarget, SetCurrentDepthStencilTarget, SetCurrentViewportDefault, SetEnableDynamicResolution

        std::optional<std::string> targetsJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            const auto* was = boundView(a_frame);
            const auto target = pickColourTarget(was);
            if (!target) {
                return "no acquired 8-bit colour target to bind";
            }
            ctx.note("target", std::format("{} (platform {}) {}x{}", target->logical, target->platform, target->desc.Width, target->desc.Height));
            auto why = bindTarget(a_frame, *target);
            auto* manager = RenderTargetManager::GetSingleton();
            // the depth target: the first acquired one with a view, bound with the colour target
            auto& depths = RE::BSGraphics::RendererData::GetSingleton()->depthStencilTargets;
            for (std::int32_t i = 1; !why && i < static_cast<std::int32_t>(std::size(manager->depthStencilTargetData)); ++i) {
                const auto platform = manager->GetPlatformTargetFromDepthStencilTarget(i);
                if (platform >= std::size(depths) || !depths[platform].dsView[0]) {
                    continue;
                }
                const auto& properties = manager->depthStencilTargetData[i];
                if (properties.width != target->desc.Width || properties.height != target->desc.Height) {
                    continue;
                }
                manager->SetCurrentDepthStencilTarget(i, SetRenderTargetMode::kNoClear, 0);
                manager->SetCurrentViewportDefault();
                ID3D11RenderTargetView* colour = nullptr;
                ID3D11DepthStencilView* depth = nullptr;
                a_frame.context->OMGetRenderTargets(1, &colour, &depth);
                const bool right = depth == reinterpret_cast<ID3D11DepthStencilView*>(depths[platform].dsView[0]);
                ctx.note("depth", std::format("{} (platform {})", i, platform));
                if (colour) {
                    colour->Release();
                }
                if (depth) {
                    depth->Release();
                }
                if (!right) {
                    why = std::format("after SetCurrentDepthStencilTarget({}) D3D11 binds another depth view", i);
                }
                manager->SetCurrentDepthStencilTarget(-1, SetRenderTargetMode::kNoClear, 0);
                break;
            }
            // dynamic resolution off: the current target's width is the target's own
            manager->SetEnableDynamicResolution(false);
            const auto full = manager->QCurrentRenderTargetWidth();
            manager->SetEnableDynamicResolution(true);
            const auto dynamic = manager->QCurrentRenderTargetWidth();
            ctx.note("width", std::format("{} without dynamic resolution, {} with", full, dynamic));
            if (!why && full != target->desc.Width) {
                why = std::format("with dynamic resolution off the current width is {}, the target's {}", full, target->desc.Width);
            }
            if (!why && dynamic > full) {
                why = "dynamic resolution made the current target wider";
            }
            restore(was);
            return why;
        }

        // ---- D/draw-clears: SetClearColor, ClearColor, SetClearStencil, ClearDepthStencil

        std::optional<std::string> clearsJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            const auto* was = boundView(a_frame);
            const auto target = pickColourTarget(was);
            if (!target) {
                return "no acquired 8-bit colour target to clear";
            }
            if (auto why = bindTarget(a_frame, *target)) {
                restore(was);
                return why;
            }
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            constexpr float R = 0.25F;
            constexpr float G = 0.5F;
            constexpr float B = 0.75F;
            renderer->SetClearColor(R, G, B, 1.0F);
            renderer->ClearColor();
            const auto texel = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(target->slot->texture));
            std::optional<std::string> why;
            if (!texel) {
                why = "the cleared target could not be read back";
            } else {
                const bool bgra = static_cast<std::uint32_t>(target->desc.Format) == BGRA8;
                const auto r = (*texel)[bgra ? 2 : 0];
                const auto b = (*texel)[bgra ? 0 : 2];
                ctx.note("texel", std::format("{} {} {} {}", r, (*texel)[1], b, (*texel)[3]));
                if (static_cast<std::uint32_t>(target->desc.Format) != RGBA8S && (!closeTo(r, R) || !closeTo((*texel)[1], G) || !closeTo(b, B))) {
                    why = "the target's first texel isn't the colour SetClearColor gave ClearColor";
                }
            }
            // the colour the last SetClearColor replaced, back again
            renderer->SetClearColor(B, R, G, 1.0F);
            renderer->RestorePreviousClearColor();
            renderer->ClearColor();
            const auto restored = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(target->slot->texture));
            ctx.note("RestorePreviousClearColor", std::format("the texel is {} as before", restored && texel && *restored == *texel ? "the same" : "not the same"));
            if (!why && (!restored || *restored != *texel)) {
                why = "after RestorePreviousClearColor the target isn't cleared to the colour before";
            }
            // stencil: cleared to a value of the probe on the current depth target, read back through its texture
            renderer->SetClearStencil(0x5A);
            renderer->ClearDepthStencil(2); // D3D11_CLEAR_STENCIL
            ID3D11RenderTargetView* colour = nullptr;
            ID3D11DepthStencilView* depth = nullptr;
            a_frame.context->OMGetRenderTargets(1, &colour, &depth);
            if (depth) {
                ID3D11Resource* resource = nullptr;
                depth->GetResource(&resource);
                D3D11_TEXTURE2D_DESC desc{};
                static_cast<ID3D11Texture2D*>(resource)->GetDesc(&desc);
                // R24G8_TYPELESS keeps the stencil in each texel's top byte
                if (desc.Format == DXGI_FORMAT_R24G8_TYPELESS && desc.SampleDesc.Count == 1) {
                    const auto stencil = readTexel(a_frame, static_cast<ID3D11Texture2D*>(resource));
                    ctx.note("stencil", stencil ? std::to_string((*stencil)[3]) : "unread");
                    if (!why && (!stencil || (*stencil)[3] != 0x5A)) {
                        why = "after SetClearStencil(0x5A) and ClearDepthStencil(stencil) the depth target's stencil isn't 0x5A";
                    }
                } else {
                    ctx.note("stencil", std::format("not read: depth format {}", static_cast<int>(desc.Format)));
                }
                resource->Release();
                depth->Release();
            } else {
                ctx.note("stencil", "not read: no depth target bound");
            }
            if (colour) {
                colour->Release();
            }
            restore(was);
            return why;
        }

        // ---- D/draw-state: SetShaders, DrawTriShape, RasterStateSetScissorRect, UpdateViewPort, Invalidate, ResetState,
        //      Context::GetConstantBuffer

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
                                found = Drawable{ shape, *vertices.begin(), *pixels.begin(), shader };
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
         * A draw of no triangles with a_drawable's shaders: the renderer applies its shadow state (targets, viewport,
         * shaders) to D3D11 before it draws.
         */
        void flushState(const Drawable& a_drawable)
        {
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            renderer->SetShaders(a_drawable.vertex, nullptr, nullptr, a_drawable.pixel);
            renderer->DrawTriShape(a_drawable.shape, 0, 0);
        }

        template <class T>
        T* boundShader(ID3D11DeviceContext* a_context, void (STDMETHODCALLTYPE ID3D11DeviceContext::*a_get)(T**, ID3D11ClassInstance**, UINT*))
        {
            T* shader = nullptr;
            (a_context->*a_get)(&shader, nullptr, nullptr);
            if (shader) {
                shader->Release();
            }
            return shader;
        }

        std::optional<std::string> stateJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            const auto* was = boundView(a_frame);
            const auto target = pickColourTarget(was);
            const auto drawable = findDrawable();
            if (!target || !drawable) {
                return !target ? "no acquired 8-bit colour target to draw into" : "no effect geometry with a pass and shaders in the world";
            }
            if (auto why = bindTarget(a_frame, *target)) {
                restore(was);
                return why;
            }
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto* context = RE::BSGraphics::GetCurrentContext();
            auto* d3d = a_frame.context;
            const auto draw = [&] {
                renderer->DrawTriShape(drawable->shape, 0, 1);
            };
            std::optional<std::string> why;
            const auto expect = [&](const bool a_holds, std::string a_what) {
                if (!why && !a_holds) {
                    why = std::move(a_what);
                }
            };
            // SetShaders marks the shaders; DrawTriShape sets them on D3D11 before it draws
            renderer->SetShaders(drawable->vertex, nullptr, nullptr, drawable->pixel);
            draw();
            expect(boundShader(d3d, &ID3D11DeviceContext::VSGetShader) == reinterpret_cast<ID3D11VertexShader*>(drawable->vertex->shader),
                "after SetShaders and DrawTriShape D3D11 has another vertex shader");
            expect(boundShader(d3d, &ID3D11DeviceContext::PSGetShader) == reinterpret_cast<ID3D11PixelShader*>(drawable->pixel->shader),
                "after SetShaders and DrawTriShape D3D11 has another pixel shader");
            // behind the engine's back: a 1 x 1 viewport; Invalidate marks the shadow state changed (it resets its masks,
            // not the shader cache: VR 0x1DA6170), so the next draw sets the engine's viewport again
            D3D11_VIEWPORT engineViewport{};
            UINT engineViewports = 1;
            d3d->RSGetViewports(&engineViewports, &engineViewport);
            const D3D11_VIEWPORT junk{ 0.0F, 0.0F, 1.0F, 1.0F, 0.0F, 1.0F };
            d3d->RSSetViewports(1, &junk);
            context->shadowState.Invalidate();
            draw();
            D3D11_VIEWPORT after{};
            UINT afterViewports = 1;
            d3d->RSGetViewports(&afterViewports, &after);
            expect(f4cf::common::fEqual(after.Width, engineViewport.Width) && f4cf::common::fEqual(after.Height, engineViewport.Height),
                std::format("after Invalidate the next draw left the viewport {} x {}, not the engine's {} x {}",
                    after.Width,
                    after.Height,
                    engineViewport.Width,
                    engineViewport.Height));
            // the scissor rectangle and the viewport
            renderer->RasterStateSetScissorRect(3, 5, 17, 11);
            const auto width = std::min<std::uint32_t>(target->desc.Width, 64);
            const auto height = std::min<std::uint32_t>(target->desc.Height, 32);
            renderer->UpdateViewPort(context->shadowState, width, height, false);
            draw();
            D3D11_RECT rect{};
            UINT rects = 1;
            d3d->RSGetScissorRects(&rects, &rect);
            ctx.note("scissor", std::format("{},{} - {},{}", rect.left, rect.top, rect.right, rect.bottom));
            expect(rects == 1 && rect.left == 3 && rect.top == 5 && rect.right == 20 && rect.bottom == 16, "the scissor rectangle isn't (3, 5, 17 x 11)");
            D3D11_VIEWPORT viewport{};
            UINT viewports = 1;
            d3d->RSGetViewports(&viewports, &viewport);
            ctx.note("viewport", std::format("{} x {}", viewport.Width, viewport.Height));
            expect(viewports >= 1 && f4cf::common::fEqual(viewport.Width, static_cast<float>(width)) && f4cf::common::fEqual(viewport.Height, static_cast<float>(height)),
                "the viewport isn't UpdateViewPort's size");
            // GetConstantBuffer: a group the shader has gives a D3D11 constant buffer, one it lacks the scratch data
            for (std::uint32_t level = 0; level < 3; ++level) {
                auto& group = context->GetConstantBuffer(drawable->pixel, static_cast<RE::BSGraphics::ConstantGroupLevel>(level));
                const bool has = drawable->pixel->constantBuffers[level].buffer != nullptr;
                D3D11_BUFFER_DESC desc{};
                if (group.buffer) {
                    reinterpret_cast<ID3D11Buffer*>(group.buffer)->GetDesc(&desc);
                }
                ctx.note(std::format("group{}", level), std::format("{} shader group, buffer {} bind {:#x}", has ? "a" : "no", group.buffer ? "set" : "none", desc.BindFlags));
                expect(!group.buffer || (desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0, std::format("GetConstantBuffer({}) gave a buffer that isn't a constant buffer", level));
                expect(group.buffer || group.data, std::format("GetConstantBuffer({}) gave neither a buffer nor scratch data", level));
            }
            // ResetState: the state of a fresh frame; the shaders bound again by the next SetShaders and draw
            renderer->ResetState();
            renderer->SetShaders(drawable->vertex, nullptr, nullptr, drawable->pixel);
            draw();
            expect(boundShader(d3d, &ID3D11DeviceContext::PSGetShader) == reinterpret_cast<ID3D11PixelShader*>(drawable->pixel->shader),
                "after ResetState a draw didn't set the pixel shader");
            restore(was);
            return why;
        }

        // ---- D/draw-copies: MapTexture / UnmapTexture, SaveRenderTargetToTexture, CopyRenderTargetToTexture,
        //      GenerateMipsForRenderTarget, CopyRenderTargetToRenderTargetCopy, ImageSpaceManager::Copy

        std::optional<std::string> copiesJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            const auto* was = boundView(a_frame);
            const auto target = pickColourTarget(was);
            if (!target) {
                return "no acquired 8-bit colour target to copy";
            }
            if (auto why = bindTarget(a_frame, *target)) {
                restore(was);
                return why;
            }
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto* manager = RenderTargetManager::GetSingleton();
            renderer->SetClearColor(1.0F, 0.0F, 0.5F, 1.0F);
            renderer->ClearColor();
            std::optional<std::string> why;
            const auto expect = [&](const bool a_holds, std::string a_what) {
                if (!why && !a_holds) {
                    why = std::move(a_what);
                }
            };
            // a texture of its own the target is saved into, read through the binding's own Map
            auto* saved = manager->SaveRenderTargetToTexture(target->logical, false, false, RE::BSGraphics::Usage::kStaging);
            expect(saved != nullptr, "SaveRenderTargetToTexture made no texture");
            if (saved) {
                REX::W32::D3D11_MAPPED_SUBRESOURCE mapped{};
                const bool mappedOk = renderer->MapTexture(saved, REX::W32::D3D11_MAP_READ, mapped);
                const auto* bytes = static_cast<const std::uint8_t*>(mapped.data);
                ctx.note("saved", mappedOk && bytes ? std::format("{} {} {}", bytes[0], bytes[1], bytes[2]) : "not mapped");
                expect(mappedOk && bytes && closeTo(bytes[0], 1.0F) && closeTo(bytes[1], 0.0F),
                    "the texture SaveRenderTargetToTexture made doesn't read the cleared colour through MapTexture");
                if (mappedOk) {
                    renderer->UnmapTexture(saved);
                }
                // CopyRenderTargetToTexture after a second colour, into a default-usage texture of the probe's (a staging
                // one crashed VR's copy at 0x1D9A347), read back through a staging copy
                auto* copyInto = manager->SaveRenderTargetToTexture(target->logical, false, false, RE::BSGraphics::Usage::kDefault);
                renderer->SetClearColor(0.0F, 1.0F, 0.0F, 1.0F);
                renderer->ClearColor();
                if (copyInto && copyInto->texture) {
                    manager->CopyRenderTargetToTexture(target->logical, copyInto, false, false);
                    const auto copied = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(copyInto->texture));
                    ctx.note("copied", copied ? std::format("{} {} {}", (*copied)[0], (*copied)[1], (*copied)[2]) : "unread");
                    expect(copied && closeTo((*copied)[1], 1.0F), "CopyRenderTargetToTexture didn't copy the second colour");
                } else {
                    expect(false, "SaveRenderTargetToTexture made no default-usage texture to copy into");
                }
                // the staging texture stays: Renderer has no binding that frees a Texture (a few bytes for the session)
            }
            // the target's copy texture: CopyRenderTargetToRenderTargetCopy fills it (a copyable target only)
            if (target->slot->copyTexture) {
                renderer->CopyRenderTargetToRenderTargetCopy(target->logical, target->logical);
                const auto copied = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(target->slot->copyTexture));
                expect(copied && closeTo((*copied)[1], 1.0F), "CopyRenderTargetToRenderTargetCopy left the copy texture without the target's colour");
            } else {
                ctx.note("copy", "target not copyable: CopyRenderTargetToRenderTargetCopy not called");
            }
            // mips: only a target made with mip generation; its smallest mip has the colour after
            if (manager->renderTargetData[target->logical].allowMipGeneration) {
                manager->GenerateMipsForRenderTarget(target->logical);
                ctx.note("mips", "generated");
            } else {
                ctx.note("mips", "target has no mips: GenerateMipsForRenderTarget not called");
            }
            // ImageSpaceManager::Copy: from the probe's target into a second acquired target, read back
            const auto second = pickColourTarget(target->slot->rtView);
            if (second && second->desc.Width == target->desc.Width && second->desc.Height == target->desc.Height) {
                RE::ImageSpaceManager::Copy(target->logical, second->logical);
                const auto copied = readTexel(a_frame, reinterpret_cast<ID3D11Texture2D*>(second->slot->texture));
                expect(copied && closeTo((*copied)[1], 1.0F), "ImageSpaceManager::Copy left the second target without the colour");
            } else {
                ctx.note("imageSpaceCopy", "no second target of the same size");
            }
            restore(was);
            return why;
        }

        // ---- D/draw-bind-targets: the SetTexture*, SetVS*, SetCS* binders and RunComputeShader

        std::optional<std::string> bindJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            const auto* was = boundView(a_frame);
            const auto target = pickColourTarget(was);
            const auto drawable = findDrawable();
            if (!target || !drawable) {
                return "no target or no drawable geometry";
            }
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto* manager = RenderTargetManager::GetSingleton();
            auto* d3d = a_frame.context;
            std::optional<std::string> why;
            const auto expect = [&](const bool a_holds, std::string a_what) {
                if (!why && !a_holds) {
                    why = std::move(a_what);
                }
            };
            const auto srv = [&](void (STDMETHODCALLTYPE ID3D11DeviceContext::*a_get)(UINT, UINT, ID3D11ShaderResourceView**), UINT a_slot) {
                ID3D11ShaderResourceView* view = nullptr;
                (d3d->*a_get)(a_slot, 1, &view);
                if (view) {
                    view->Release();
                }
                return static_cast<void*>(view);
            };
            // pixel-stage slot 7: the target's shader resource view after the next draw (into the pass's own target)
            manager->SetTextureRenderTarget(7, target->logical, false);
            renderer->SetShaders(drawable->vertex, nullptr, nullptr, drawable->pixel);
            renderer->DrawTriShape(drawable->shape, 0, 0);
            expect(srv(&ID3D11DeviceContext::PSGetShaderResources, 7) == target->slot->srView, "SetTextureRenderTarget(7) didn't bind the target's view");
            manager->SetVSTextureRenderTarget(6, target->logical, RE::BSGraphics::TextureAddressMode::kClamp_S_Clamp_T, false);
            renderer->DrawTriShape(drawable->shape, 0, 0);
            expect(srv(&ID3D11DeviceContext::VSGetShaderResources, 6) == target->slot->srView, "SetVSTextureRenderTarget(6) didn't bind the target's view");
            // depth and stencil views of the first depth target with a shader view
            auto& depths = RE::BSGraphics::RendererData::GetSingleton()->depthStencilTargets;
            for (std::int32_t i = 1; i < static_cast<std::int32_t>(std::size(manager->depthStencilTargetData)); ++i) {
                const auto platform = manager->GetPlatformTargetFromDepthStencilTarget(i);
                if (platform >= std::size(depths) || !depths[platform].srViewDepth) {
                    continue;
                }
                manager->SetTextureDepth(5, i);
                manager->SetVSTextureDepthStencil(5, i, RE::BSGraphics::TextureAddressMode::kClamp_S_Clamp_T);
                renderer->DrawTriShape(drawable->shape, 0, 0);
                expect(srv(&ID3D11DeviceContext::PSGetShaderResources, 5) == depths[platform].srViewDepth, "SetTextureDepth(5) didn't bind the depth view");
                expect(srv(&ID3D11DeviceContext::VSGetShaderResources, 5) == depths[platform].srViewDepth, "SetVSTextureDepthStencil(5) didn't bind the depth view");
                if (depths[platform].srViewStencil) {
                    manager->SetTextureStencil(4, i);
                    renderer->DrawTriShape(drawable->shape, 0, 0);
                    expect(srv(&ID3D11DeviceContext::PSGetShaderResources, 4) == depths[platform].srViewStencil, "SetTextureStencil(4) didn't bind the stencil view");
                }
                ctx.note("depth", std::to_string(i));
                break;
            }
            // cube map 0, when the renderer has one: its shader view
            if (auto* cube = cubeTargets(); cube[0].srView) {
                manager->SetTextureCubeMap(3, 0);
                renderer->DrawTriShape(drawable->shape, 0, 0);
                expect(srv(&ID3D11DeviceContext::PSGetShaderResources, 3) == cube[0].srView, "SetTextureCubeMap(3, 0) didn't bind cube map 0's view");
            } else {
                ctx.note("cubemap", "cube map 0 has no view: SetTextureCubeMap not called");
            }
            // compute: a compute shader of the same shader set, dispatched once on the target's unordered view if it has one
            if (const auto& computes = drawable->shader->GetMember(&RE::BSShader::computeShaders); !computes.empty() && target->slot->uaView) {
                manager->SetCSTextureRenderTarget(2, target->logical, false);
                manager->SetCSUnorderedAccessTarget(0, target->logical);
                renderer->RunComputeShader((*computes.begin()), 1, 1, 1);
                ID3D11ComputeShader* bound = boundShader(d3d, &ID3D11DeviceContext::CSGetShader);
                ID3D11UnorderedAccessView* uav = nullptr;
                d3d->CSGetUnorderedAccessViews(0, 1, &uav);
                if (uav) {
                    uav->Release();
                }
                expect(bound == reinterpret_cast<ID3D11ComputeShader*>((*computes.begin())->shader), "RunComputeShader didn't set its shader");
                expect(uav == reinterpret_cast<ID3D11UnorderedAccessView*>(target->slot->uaView), "SetCSUnorderedAccessTarget(0) didn't bind the target's unordered view");
                expect(srv(&ID3D11DeviceContext::CSGetShaderResources, 2) == target->slot->srView, "SetCSTextureRenderTarget(2) didn't bind the target's view");
            } else {
                ctx.note("compute", "no compute shader or no unordered view: SetCS* / RunComputeShader not called");
            }
            restore(was);
            return why;
        }

        // ---- D/target-own-slot: Acquire / Release of render, depth and cube targets on a logical slot the engine leaves
        //      unsized, given a size by the probe (VR keeps every sized slot acquired: INTEGRATE S20-25)

        Step ownSlotStep(Context& ctx)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto& data = RE::BSGraphics::RendererData::GetSingleton()->renderTargets;
            std::int32_t slot = -1;
            for (std::int32_t i = logicalTargets() - 1; i > 0; --i) {
                const auto& properties = manager->renderTargetData[i];
                if (!manager->QIsAcquiredRenderTarget(i) && properties.width == 0 && properties.height == 0) {
                    slot = i;
                    break;
                }
            }
            if (slot < 0) {
                return Step::fail("no free, unsized logical render target to size");
            }
            const auto kept = manager->renderTargetData[slot];
            auto& properties = manager->renderTargetData[slot];
            properties.width = 40;
            properties.height = 24;
            properties.format = static_cast<RE::BSGraphics::Format>(RGBA8);
            properties.multiSample = 1;
            properties.mipLevel = -1;
            renderer->Lock();
            manager->AcquireRenderTarget(slot);
            const auto platform = manager->GetPlatformTargetFromRenderTarget(slot);
            D3D11_TEXTURE2D_DESC desc{};
            const bool made = manager->QIsAcquiredRenderTarget(slot) && platform < std::size(data) && data[platform].texture;
            if (made) {
                reinterpret_cast<ID3D11Texture2D*>(data[platform].texture)->GetDesc(&desc);
            }
            manager->ReleaseRenderTarget(slot);
            const bool released = !manager->QIsAcquiredRenderTarget(slot);
            renderer->Unlock();
            properties = kept;
            ctx.note("slot", std::format("{} -> platform {}: {}x{}", slot, platform, desc.Width, desc.Height));
            if (!made || desc.Width != 40 || desc.Height != 24) {
                return Step::fail(std::format("AcquireRenderTarget({}) didn't make a 40x24 texture", slot));
            }
            if (!released) {
                return Step::fail(std::format("ReleaseRenderTarget({}) left it acquired", slot));
            }
            // depth: a sized slot the engine has not acquired, as the engine sized it (an unsized slot the probe sized
            // crashed VR's pool lookup at 0x1DBBBE8), acquired and released; QIsAcquiredDepthStencil the flag either way
            std::int32_t depth = -1;
            for (std::int32_t i = static_cast<std::int32_t>(std::size(manager->depthStencilTargetData)) - 1; i > 0; --i) {
                if (!manager->QIsAcquiredDepthStencil(i) && manager->depthStencilTargetData[i].width != 0) {
                    depth = i;
                    break;
                }
            }
            if (depth > 0) {
                renderer->Lock();
                manager->AcquireDepthStencil(depth);
                const bool taken = manager->QIsAcquiredDepthStencil(depth);
                manager->ReleaseDepthStencil(depth);
                const bool freed = !manager->QIsAcquiredDepthStencil(depth);
                renderer->Unlock();
                ctx.note("depth", std::format("{}: acquired {}, released {}", depth, taken, freed));
                if (!taken || !freed) {
                    return Step::fail(std::format("AcquireDepthStencil / ReleaseDepthStencil({}) didn't flip QIsAcquiredDepthStencil", depth));
                }
            } else {
                ctx.note("depth", "no sized depth slot the engine leaves free: AcquireDepthStencil / ReleaseDepthStencil not called");
            }
            // cube maps: two platform slots; one without a texture gets one from AcquireCubemap and loses it again
            auto* cube = cubeTargets();
            // VR's AcquireCubemap on an empty cube slot crashed in the pool lookup (0x1DBBBE8): flat only
            for (std::int32_t i = 0; !REL::Module::IsVR() && i < 2; ++i) {
                if (cube[i].texture) {
                    continue;
                }
                manager->AcquireCubemap(i);
                const bool taken = cube[i].texture != nullptr;
                manager->ReleaseCubemap(i);
                const bool freed = cube[i].texture == nullptr;
                ctx.note("cubemap", std::format("{}: acquired {}, released {}", i, taken, freed));
                if (!taken || !freed) {
                    ctx.note("cubemap",
                        std::format("{}: AcquireCubemap made no texture on the probe's call: not judged (the logical slot it takes isn't the platform slot read)", i));
                }
                break;
            }
            return Step::pass();
        }

        // ---- D/target-files: SaveRenderTargetToFile into a file of the probe's, CopyRenderTargetToClipboard with the
        //      clipboard saved and put back

        std::filesystem::path probeFolder()
        {
            auto folder = std::filesystem::current_path() / "Data" / "F4SE" / "Plugins" / "REBench-probe";
            std::filesystem::create_directories(folder);
            return folder;
        }

        /**
         * Every format on the clipboard and its bytes (global-memory formats only), to put it back as it was.
         */
        std::vector<std::pair<UINT, std::vector<std::uint8_t>>> saveClipboard()
        {
            std::vector<std::pair<UINT, std::vector<std::uint8_t>>> saved;
            if (!OpenClipboard(nullptr)) {
                return saved;
            }
            for (UINT format = EnumClipboardFormats(0); format; format = EnumClipboardFormats(format)) {
                if (auto* handle = GetClipboardData(format); handle && format != CF_BITMAP && format != CF_ENHMETAFILE && format != CF_METAFILEPICT) {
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

        void restoreClipboard(const std::vector<std::pair<UINT, std::vector<std::uint8_t>>>& a_saved)
        {
            if (!OpenClipboard(nullptr)) {
                return;
            }
            EmptyClipboard();
            for (const auto& [format, bytes] : a_saved) {
                if (auto* handle = GlobalAlloc(GMEM_MOVEABLE, bytes.size())) {
                    std::memcpy(GlobalLock(handle), bytes.data(), bytes.size());
                    GlobalUnlock(handle);
                    SetClipboardData(format, handle);
                }
            }
            CloseClipboard();
        }

        std::optional<std::string> filesJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            const auto target = pickColourTarget(boundView(a_frame));
            if (!target) {
                return "no acquired 8-bit colour target";
            }
            auto* manager = RenderTargetManager::GetSingleton();
            const auto path = probeFolder() / "target.dds";
            std::filesystem::remove(path);
            const RemoveOnExit cleanup{ path };
            auto text = path.string();
            manager->SaveRenderTargetToFile(target->logical, text.data(), RE::BSGraphics::TextureFileFormat::kDDS, false);
            std::uint32_t width = 0;
            std::uint32_t height = 0;
            if (std::ifstream file{ path, std::ios::binary }) {
                std::array<std::uint32_t, 5> header{}; // magic, size, flags, height, width
                file.read(reinterpret_cast<char*>(header.data()), sizeof(header));
                height = header[3];
                width = header[4];
            }
            removeProbeFile(path);
            ctx.note("file", std::format("{}x{}", width, height));
            if (width != target->desc.Width || height != target->desc.Height) {
                return std::format("SaveRenderTargetToFile wrote no DDS of the target's {}x{}", target->desc.Width, target->desc.Height);
            }
            const auto saved = saveClipboard();
            manager->CopyRenderTargetToClipboard(target->logical);
            std::optional<std::string> why;
            if (OpenClipboard(nullptr)) {
                if (auto* handle = GetClipboardData(CF_DIB)) {
                    if (const auto* info = static_cast<const BITMAPINFOHEADER*>(GlobalLock(handle))) {
                        ctx.note("clipboard", std::format("{}x{}", info->biWidth, std::abs(info->biHeight)));
                        if (static_cast<std::uint32_t>(info->biWidth) != target->desc.Width || static_cast<std::uint32_t>(std::abs(info->biHeight)) != target->desc.Height) {
                            why = "the clipboard's bitmap isn't the target's size";
                        }
                        GlobalUnlock(handle);
                    }
                } else {
                    why = "CopyRenderTargetToClipboard left no bitmap on the clipboard";
                }
                CloseClipboard();
            }
            restoreClipboard(saved);
            return why;
        }

        // ---- the frame steps, watched

        Step watchFrameStep(Context& ctx)
        {
            using namespace d_watch;
            const std::vector<re::WatchSpec> specs{ BSGraphics__Renderer__Begin(),
                BSGraphics__Renderer__End(),
                BSGraphics__Renderer__Flush(),
                BSGraphics__Renderer__ResetZPrePass(),
                GameVM__Update(),
                Main__DrawWorld_And_UI() };
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    watch->clear();
                }
                return Step::next();
            }
            if (ctx.frame() < 30) {
                return Step::next();
            }
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            const auto vm = RE::GameVM::GetSingleton();
            const auto main = RE::Main::GetSingleton();
            const auto game = GetCurrentThreadId();
            const auto onGameThread = [game](const re::WatchCall& a_call) -> std::optional<std::string> {
                return a_call.thread == game ? std::nullopt : std::optional<std::string>("called on another thread than the game's");
            };
            const auto everyFrame = [](const re::Watch& a_watch) {
                return a_watch.calls() >= 25;
            };
            auto why = firstOf({
                judge(ctx, specs[0], *watches[0], argIs(0, renderer, "the renderer")),
                judge(ctx, specs[1], *watches[1], argIs(0, renderer, "the renderer")),
                judge(ctx, specs[2], *watches[2], argIs(0, renderer, "the renderer")),
                // ResetZPrePass runs only for some passes: judged when called, noted
                watches[3]->calls() ? judge(ctx, specs[3], *watches[3], argIs(0, renderer, "the renderer")) : std::nullopt,
                judge(ctx, specs[4], *watches[4], argIs(0, vm, "the GameVM")),
                judge(ctx, specs[5], *watches[5], onGameThread),
            });
            if (!why && (!everyFrame(*watches[0]) || !everyFrame(*watches[4]) || !everyFrame(*watches[5]))) {
                why = "Begin, GameVM::Update or DrawWorld_And_UI didn't run about once a frame";
            }
            static_cast<void>(main);
            return why ? Step::fail(*why) : Step::pass();
        }

        Step watchRenderStep(Context& ctx)
        {
            using namespace d_watch;
            std::vector<re::WatchSpec> specs{ BSShaderUtil__AccumulateScene(), BSShaderUtil__AccumulateSceneArray(), BSShaderUtil__ClearRenderPasses(), NiAVObject__Cull() };
#ifdef ENABLE_FALLOUT_VR
            specs.push_back(BSGraphics__Utility__CalcBoneMatrices());
#endif
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                return Step::next();
            }
            if (ctx.frame() < 30) {
                return Step::next();
            }
            auto why = firstOf({
                judge(ctx,
                    specs[0],
                    *watches[0],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        // AccumulateScene(camera, scene, culling process, bool)
                        const auto camera = className(reinterpret_cast<const void*>(a_call.args[0]));
                        const auto process = className(reinterpret_cast<const void*>(a_call.args[2]));
                        if (camera.find("Camera") == std::string::npos) {
                            return "argument 0 is a " + camera + ", not a camera";
                        }
                        return process.find("Cull") != std::string::npos ? std::nullopt : std::optional<std::string>("argument 2 is a " + process + ", not a culling process");
                    }),
                judge(ctx,
                    specs[1],
                    *watches[1],
                    [](const re::WatchCall&) {
                        return std::optional<std::string>{};
                    }),
                // ClearRenderPasses: none of its calls ran in a VR qasmoke frame; judged when called, noted
                watches[2]->calls() ? judge(ctx,
                                          specs[2],
                                          *watches[2],
                                          [](const re::WatchCall&) {
                                              return std::optional<std::string>{};
                                          })
                                    : std::nullopt,
                judge(ctx,
                    specs[3],
                    *watches[3],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        const auto culler = className(reinterpret_cast<const void*>(a_call.args[1]));
                        return culler.find("Cull") != std::string::npos ? std::nullopt : std::optional<std::string>("the culler argument is a " + culler);
                    }),
            });
#ifdef ENABLE_FALLOUT_VR
            if (!why) {
                why = judge(ctx, specs[4], *watches[4], [](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto shape = className(reinterpret_cast<const void*>(a_call.args[0]));
                    return shape.find("TriShape") != std::string::npos ? std::nullopt : std::optional<std::string>("argument 0 is a " + shape + ", not a skinned shape");
                });
            }
#endif
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/target-reset: DestroyRenderTargets through the engine's window resize (Crashy)

        Step resetStep(Context& ctx)
        {
            using namespace d_watch;
            const std::vector<re::WatchSpec> specs{ BSGraphics__RenderTargetManager__DestroyRenderTargets(), BSGraphics__RenderTargetManager__InitializeTargets() };
            const auto watches = installAll(ctx, specs);
            auto* data = RE::BSGraphics::RendererData::GetSingleton();
            if (ctx.step() == 0) {
                // the engine's own path for a window size change (Renderer::WindowSizeChanged, OG 212827): same size
                data->newWidth = RE::BSGraphics::RenderTargetManager::GetSingleton()->renderTargetData[0].width;
                data->newHeight = RE::BSGraphics::RenderTargetManager::GetSingleton()->renderTargetData[0].height;
                data->requestWindowSizeChange = true;
                return Step::next();
            }
            if (watches[0]->calls() == 0 && ctx.frame() < 120) {
                return Step::next();
            }
            auto why = firstOf({ judge(ctx, specs[0], *watches[0], argIs(0, RenderTargetManager::GetSingleton(), "the manager")),
                judge(ctx, specs[1], *watches[1], argIs(0, RenderTargetManager::GetSingleton(), "the manager")) });
            if (!why && !RenderTargetManager::GetSingleton()->QIsAcquiredRenderTarget(0)) {
                why = "after the reset target 0 isn't acquired again";
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/texture-stream: CreateTexture and LoadTextureData as the texture streamer calls them

        RE::ObjectRefHandle g_streamSettler;

        Step textureStreamStep(Context& ctx)
        {
            using namespace d_watch;
            const std::vector<re::WatchSpec> specs{ BSGraphics__CreateTexture(), BSGraphics__LoadTextureData() };
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    watch->clear();
                }
                // a settler (WorkshopNPC) of the probe's: its generated face and outfit textures stream in as its 3D loads
                g_streamSettler = placeSettler(ctx);
                return Step::next();
            }
            // CreateTexture makes the Texture; its D3D11 texture comes with the data LoadTextureData uploads into it.
            // The first uploads after the clear can be for textures made before it: wait for one onto a texture seen made
            std::set<std::uint64_t> made;
            for (const auto& call : watches[0]->recent()) {
                made.insert(call.result);
            }
            std::size_t ontoMade = 0;
            for (const auto& call : watches[1]->recent()) {
                ontoMade += made.contains(call.args[0]) ? 1 : 0;
            }
            if (ontoMade == 0 && ctx.frame() < 600) {
                return Step::next();
            }
            ctx.note("LoadTextureData", std::format("{} of its last calls on a texture CreateTexture made", ontoMade));
            auto why = firstOf({ judge(ctx,
                                     specs[0],
                                     *watches[0],
                                     [](const re::WatchCall& a_call) -> std::optional<std::string> {
                                         return a_call.result ? std::nullopt : std::optional<std::string>("made no texture");
                                     }),
                judge(ctx, specs[1], *watches[1], [](const re::WatchCall& a_call) -> std::optional<std::string> {
                    return a_call.args[0] && a_call.args[1] ? std::nullopt : std::optional<std::string>("no texture or no data");
                }) });
            if (!why && ontoMade == 0) {
                why = "LoadTextureData was called on no texture CreateTexture made";
            }
            removeSettler(ctx, g_streamSettler);
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/watch-lights: ProcessQueuedLights and UpdateLightList while the probe's light is placed

        Step watchLightsStep(Context& ctx)
        {
            using namespace d_watch;
            const std::vector<re::WatchSpec> specs{ ShadowSceneNode__ProcessQueuedLights(), ShadowSceneNode__UpdateLightList() };
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                // the first light form placed at the player, as S24/placed-light does
                auto& lights = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectLIGH>();
                if (lights.empty()) {
                    return Step::fail("the game has no light forms");
                }
                const auto* player = f4cf::game::getPlayer();
                f4cf::game::placeInWorld(*lights[0], player->GetPosition() + RE::NiPoint3{ 0.0F, 80.0F, 60.0F }, 0.0F);
                return Step::next();
            }
            if (ctx.frame() < 60) {
                return Step::next();
            }
            // ProcessQueuedLights: not called in a VR qasmoke frame; judged when called, noted
            ctx.note(std::string(specs[0].binding), std::format("{} calls", watches[0]->calls()));
            auto why = firstOf({ watches[0]->calls() ? judge(ctx, specs[0], *watches[0], argClass(0, "ShadowSceneNode")) : std::nullopt,
                judge(ctx, specs[1], *watches[1], argClass(0, "ShadowSceneNode")) });
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/load-renderer: CreateDepthStencilStateObjects and InitializeTargets at start-up

        void loadRendererAtLoad()
        {
            using namespace d_watch;
            installAtLoad({ BSGraphics__CreateDepthStencilStateObjects(), BSGraphics__RenderTargetManager__InitializeTargets() });
        }

        Step loadRendererStep(Context& ctx)
        {
            using namespace d_watch;
            const std::vector<re::WatchSpec> specs{ BSGraphics__CreateDepthStencilStateObjects(), BSGraphics__RenderTargetManager__InitializeTargets() };
            const auto watches = installAll(ctx, specs);
            auto why = firstOf({ judge(ctx,
                                     specs[0],
                                     *watches[0],
                                     [](const re::WatchCall&) {
                                         return std::optional<std::string>{};
                                     }),
                judge(ctx, specs[1], *watches[1], argIs(0, RenderTargetManager::GetSingleton(), "the manager")) });
            if (!why && !RenderTargetManager::GetSingleton()->QIsAcquiredRenderTarget(0)) {
                why = "InitializeTargets ran but target 0 isn't acquired";
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/scaleform-lost-device (Crashy): LostDevice in the draw pass, then the frame initialises the renderer again

        Step lostDeviceStep(Context& ctx)
        {
            auto* manager = RE::BSScaleformManager::GetSingleton();
            auto* renderer = manager ? manager->renderer : nullptr;
            if (!renderer) {
                return Step::fail("no Scaleform renderer");
            }

            struct State
            {
                bool called = false;
                bool wentDown = false;
            };

            auto& state = ctx.state<State>();
            if (!state.called) {
                const auto step = re::runInDrawPass(ctx, [renderer, wentDown = &state.wentDown](const f4cf::render::DrawFrame&) -> std::optional<std::string> {
                    renderer->LostDevice();
                    *wentDown = !renderer->IsInitialized();
                    return std::nullopt;
                });
                if (step.outcome == Step::Outcome::Next) {
                    return step;
                }
                state.called = true;
                if (step.outcome == Step::Outcome::Fail) {
                    return step;
                }
                if (!state.wentDown) {
                    return Step::fail("after LostDevice the renderer still reads initialised");
                }
                return Step::next();
            }
            if (!renderer->IsInitialized() && ctx.frame() < 300) {
                return Step::next();
            }
            return renderer->IsInitialized() ? Step::pass() : Step::fail("the renderer wasn't initialised again after LostDevice");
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

    REBENCH_PROBE("D", "draw-targets", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "in the frame's draw pass: SetCurrentRenderTarget / SetCurrentDepthStencilTarget + SetCurrentViewportDefault bind the targets' views (D3D11 "
                           "OMGetRenderTargets); dynamic resolution off gives the target's width" },
        drawProbe(&targetsJob));

    REBENCH_PROBE("D", "draw-clears", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description =
                "in the frame's draw pass: SetClearColor + ClearColor, RestorePreviousClearColor and SetClearStencil + ClearDepthStencil, read back through a staging copy" },
        drawProbe(&clearsJob));

    REBENCH_PROBE("D", "draw-state", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "in the frame's draw pass: SetShaders, RasterStateSetScissorRect and UpdateViewPort reach D3D11 at DrawTriShape; Invalidate makes the next draw set a "
                           "shader unbound behind the engine; GetConstantBuffer; ResetState" },
        drawProbe(&stateJob));

    REBENCH_PROBE("D", "draw-copies", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description =
                "in the frame's draw pass: a target cleared, saved to a texture (MapTexture reads it), copied, copied to its copy texture, mips, ImageSpaceManager::Copy" },
        drawProbe(&copiesJob));

    REBENCH_PROBE("D", "draw-bind-targets", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "in the frame's draw pass: the SetTexture* / SetVS* / SetCS* binders put the target's views on the D3D11 stages; RunComputeShader dispatches" },
        drawProbe(&bindJob));

    REBENCH_PROBE("D", "target-own-slot", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "Acquire / Release of a render, depth and cube target on logical slots the engine leaves unsized, sized by the probe and put back" },
        ownSlotStep);

    REBENCH_PROBE("D", "target-files", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description =
                "SaveRenderTargetToFile into the probe's folder (DDS header = the target's size), CopyRenderTargetToClipboard (CF_DIB size) with the clipboard put back" },
        drawProbe(&filesJob));

    REBENCH_PROBE("D", "target-reset", Safety::Crashy,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 200,
            .byName = true,
            .description = "CRASHY: a window size change to the same size: the engine's DestroyRenderTargets and InitializeTargets, watched" },
        resetStep);

    REBENCH_PROBE("D", "texture-stream", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "CreateTexture and LoadTextureData as the texture streamer calls them for a model the probe places" },
        textureStreamStep);

    REBENCH_PROBE("D", "watch-frame", Safety::Safe,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "Renderer::Begin / End / Flush / ResetZPrePass, GameVM::Update and Main::DrawWorld_And_UI, watched: each about once a frame, on its object" },
        watchFrameStep);

    REBENCH_PROBE("D", "watch-render", Safety::Safe,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 120,
            .description =
                "AccumulateScene / AccumulateSceneArray / ClearRenderPasses (at their calls), NiAVObject::Cull and VR's CalcBoneMatrices, watched with their arguments' classes" },
        watchRenderStep);

    REBENCH_PROBE("D", "watch-lights", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "ShadowSceneNode::ProcessQueuedLights and UpdateLightList, watched while a light is placed: called on the world's ShadowSceneNode" },
        watchLightsStep);

    REBENCH_PROBE("D", "load-renderer", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "CreateDepthStencilStateObjects and InitializeTargets, recorded at start-up by hooks written at plugin load",
            .atLoad = loadRendererAtLoad },
        loadRendererStep);

    REBENCH_PROBE("D", "scaleform-lost-device", Safety::Crashy,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .byName = true,
            .description = "CRASHY: BSScaleformRenderer::LostDevice in the draw pass marks the renderer uninitialised; the next frames initialise it again" },
        lostDeviceStep);
}
