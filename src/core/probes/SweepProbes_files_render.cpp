// The VR: checked sweep, area files, render group: the renderer's target, buffer and texture makers on objects of the
// probe's own, each checked against Direct3D's own description of what was made (and, for textures with data, the texels
// read back through a staging copy of the probe's); the effect shader's technique against the passes the engine built.

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_files
{
    namespace
    {
        using RE::BSGraphics::Renderer;
        using RE::BSGraphics::RendererData;
        using RE::BSGraphics::Texture;

        constexpr std::uint32_t RGBA8 = 28; // DXGI_FORMAT_R8G8B8A8_UNORM
        constexpr std::uint32_t R32_TYPELESS = 39; // the depth format with neither stencil nor 16 bits (VR 0x1D9995B)
        constexpr std::uint32_t TARGET_WIDTH = 72; // a size no engine target has, to find the probe's slot by
        constexpr std::uint32_t TARGET_HEIGHT = 40;
        constexpr std::uint32_t CUBE_SIZE = 72;
        constexpr std::size_t MAX_OBJECTS = 40000;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        /**
         * Calls a_visit on a_root and everything under it, breadth first, at most MAX_OBJECTS objects.
         */
        template <class Visit>
        void walk(RE::NiAVObject* a_root, Visit a_visit)
        {
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; i < queue.size() && i < MAX_OBJECTS; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                a_visit(*object);
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        if (child) {
                            queue.push_back(child.get());
                        }
                    }
                }
            }
        }

        // ------------------------------------------------------------------------------------------- render targets

        /**
         * The counters the target makers take a new platform index from when their free-index queue is empty (lock xadd
         * in Renderer::CreateRenderTarget / CreateDepthStencilTarget / CreateCubeMapRenderTarget: OG 425575 / 1355019 /
         * 1313877, VR 0x1D99560 / 0x1D99880 / 0x1D99C00). The colour and depth ones start at 1, the cube one at 0.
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

        std::uint32_t cubeCounter()
        {
            static REL::Relocation<std::uint32_t*> counter{ REL::VariantID(1349867, 2704480, 0x6235AF8) };
            return *counter;
        }

        /**
         * The two cube map targets: RendererData + 0x2500 on flat (OG 1313877 writes Renderer + 0x2510), + 0x3038 on VR
         * (VR 0x1D99C00 writes Renderer + 0x3048, right after VR's 18 depth targets). The Renderer's data is at + 0x10.
         */
        RE::BSGraphics::CubeMapRenderTarget* cubeTargets(RendererData& a_data)
        {
            return reinterpret_cast<RE::BSGraphics::CubeMapRenderTarget*>(reinterpret_cast<std::uintptr_t>(&a_data) + (REL::Module::IsVR() ? 0x3038 : 0x2500));
        }

        bool isFree(const RE::BSGraphics::RenderTarget& a_target)
        {
            return !a_target.texture && !a_target.copyTexture && !a_target.rtView && !a_target.srView && !a_target.copySRView && !a_target.uaView;
        }

        bool isFree(const RE::BSGraphics::DepthStencilTarget& a_target)
        {
            const auto none = [](const auto& a_views) {
                return std::ranges::all_of(a_views, [](const auto* a_view) {
                    return a_view == nullptr;
                });
            };
            return !a_target.texture && none(a_target.dsView) && none(a_target.dsViewReadOnlyDepth) && none(a_target.dsViewReadOnlyStencil) &&
                   none(a_target.dsViewReadOnlyDepthStencil) && !a_target.srViewDepth && !a_target.srViewStencil;
        }

        bool isFree(const RE::BSGraphics::CubeMapRenderTarget& a_target)
        {
            return !a_target.texture && !a_target.srView && std::ranges::all_of(a_target.rtView, [](const auto* a_view) {
                return a_view == nullptr;
            });
        }

        /**
         * Whether a maker can take an index inside the array: the queue gives back a freed index (an empty slot below
         * the counter, slot 0 aside, which the colour and depth makers never hand out), else the counter's own slot
         * must exist and be empty. A maker past the array writes into whatever follows it.
         */
        template <class Target>
        bool hasRoom(const Target* a_targets, std::size_t a_size, std::uint32_t a_counter, std::uint32_t a_first, std::string& a_why)
        {
            for (std::uint32_t i = a_first; i < std::min<std::size_t>(a_counter, a_size); ++i) {
                if (isFree(a_targets[i])) {
                    return true;
                }
            }
            if (a_counter < a_size && isFree(a_targets[a_counter])) {
                return true;
            }
            a_why = std::format("counter {} of {} slots and no freed slot below it", a_counter, a_size);
            return false;
        }

        template <class Target>
        std::vector<bool> freeSlots(const Target* a_targets, std::size_t a_size)
        {
            std::vector<bool> free(a_size);
            for (std::size_t i = 0; i < a_size; ++i) {
                free[i] = isFree(a_targets[i]);
            }
            return free;
        }

        /**
         * The slot that was empty before and has a texture of a_width x a_height now: the one the maker took.
         */
        template <class Target>
        std::optional<std::uint32_t> madeSlot(const Target* a_targets, const std::vector<bool>& a_before, std::uint32_t a_width, std::uint32_t a_height)
        {
            for (std::uint32_t i = 0; i < a_before.size(); ++i) {
                if (a_before[i] && a_targets[i].texture) {
                    REX::W32::D3D11_TEXTURE2D_DESC desc{};
                    a_targets[i].texture->GetDesc(&desc);
                    if (desc.width == a_width && desc.height == a_height) {
                        return i;
                    }
                }
            }
            return std::nullopt;
        }

        std::string describe(const REX::W32::D3D11_TEXTURE2D_DESC& a_desc)
        {
            return std::format("{}x{} x{} mips {} format {} bind {:#x} misc {:#x}",
                a_desc.width,
                a_desc.height,
                a_desc.arraySize,
                a_desc.mipLevels,
                static_cast<std::uint32_t>(a_desc.format),
                a_desc.bindFlags,
                a_desc.miscFlags);
        }

        /**
         * A colour target: CreateRenderTarget gives a free slot a 72 x 40 RGBA8 texture (bind render target | shader
         * resource), its views and, being copyable, a copy texture; DestroyRenderTarget empties the slot again.
         */
        std::optional<std::string> colourRoundTrip(Context& ctx, Renderer& a_renderer)
        {
            auto& data = a_renderer.data;
            const auto size = std::size(data.renderTargets);
            std::string why;
            if (!hasRoom(data.renderTargets, size, colourCounter(), 1, why)) {
                ctx.note("colour", "not made: " + why);
                return "no room for a colour target: " + why;
            }
            const auto before = freeSlots(data.renderTargets, size);
            RE::BSGraphics::RenderTargetProperties properties{};
            properties.width = TARGET_WIDTH;
            properties.height = TARGET_HEIGHT;
            properties.format = static_cast<RE::BSGraphics::Format>(RGBA8);
            properties.multiSample = 1;
            properties.copyable = true;
            properties.mipLevel = -1; // a texture of its own (else views of textureTarget's)
            a_renderer.CreateRenderTarget(-1, L"REBenchProbeColour", properties);
            const auto slot = madeSlot(data.renderTargets, before, TARGET_WIDTH, TARGET_HEIGHT);
            if (!slot) {
                return "CreateRenderTarget gave no empty slot a 72x40 texture";
            }
            auto& target = data.renderTargets[*slot];
            REX::W32::D3D11_TEXTURE2D_DESC desc{};
            target.texture->GetDesc(&desc);
            ctx.note("colour", std::format("slot {} (counter {}): {}", *slot, colourCounter(), describe(desc)));
            std::string wrong;
            if (static_cast<std::uint32_t>(desc.format) != RGBA8 || desc.bindFlags != 0x28 || desc.mipLevels != 1 || desc.arraySize != 1) {
                wrong = "the texture isn't the RGBA8 render target | shader resource one the properties ask for";
            } else if (!target.rtView || !target.srView || !target.copyTexture || !target.copySRView || target.uaView) {
                wrong = "the views aren't a render target view, a shader resource view and a copy, without an unordered access view";
            }
            a_renderer.DestroyRenderTarget(*slot);
            if (!isFree(target)) {
                return std::format("DestroyRenderTarget({}) left the slot set", *slot);
            }
            if (!wrong.empty()) {
                return wrong;
            }
            return std::nullopt;
        }

        /**
         * A depth target: CreateDepthStencilTarget gives a free slot a 72 x 40 R32_TYPELESS texture (bind depth stencil |
         * shader resource), the slice's depth views and its depth view for shaders, no stencil ones;
         * DestroyDepthStencilTarget empties the slot again.
         */
        std::optional<std::string> depthRoundTrip(Context& ctx, Renderer& a_renderer)
        {
            auto& data = a_renderer.data;
            const auto size = std::size(data.depthStencilTargets);
            std::string why;
            if (!hasRoom(data.depthStencilTargets, size, depthCounter(), 1, why)) {
                ctx.note("depth", "not made: " + why);
                return "no room for a depth target: " + why;
            }
            const auto before = freeSlots(data.depthStencilTargets, size);
            RE::BSGraphics::DepthStencilTargetProperties properties{};
            properties.width = TARGET_WIDTH;
            properties.height = TARGET_HEIGHT;
            properties.arraySize = 1;
            properties.multiSample = 1;
            properties.alias = -1;
            properties.sampleable = true;
            a_renderer.CreateDepthStencilTarget(-1, L"REBenchProbeDepth", properties);
            const auto slot = madeSlot(data.depthStencilTargets, before, TARGET_WIDTH, TARGET_HEIGHT);
            if (!slot) {
                return "CreateDepthStencilTarget gave no empty slot a 72x40 texture";
            }
            auto& target = data.depthStencilTargets[*slot];
            REX::W32::D3D11_TEXTURE2D_DESC desc{};
            target.texture->GetDesc(&desc);
            ctx.note("depth", std::format("slot {} (counter {}): {}", *slot, depthCounter(), describe(desc)));
            std::string wrong;
            if (static_cast<std::uint32_t>(desc.format) != R32_TYPELESS || desc.bindFlags != 0x48 || desc.arraySize != 1) {
                wrong = "the texture isn't the R32 depth stencil | shader resource one the properties ask for";
            } else if (!target.dsView[0] || !target.dsViewReadOnlyDepth[0] || !target.dsViewReadOnlyDepthStencil[0] || !target.srViewDepth || target.dsViewReadOnlyStencil[0] ||
                       target.srViewStencil) {
                wrong = "the views aren't the depth ones of slice 0 without stencil ones";
            }
            a_renderer.DestroyDepthStencilTarget(*slot);
            if (!isFree(target)) {
                return std::format("DestroyDepthStencilTarget({}) left the slot set", *slot);
            }
            if (!wrong.empty()) {
                return wrong;
            }
            return std::nullopt;
        }

        /**
         * A cube map target: CreateCubeMapRenderTarget gives a free slot a 72 x 72 RGBA8 cube (6 slices, misc
         * TEXTURECUBE), six render target views and a shader resource view; DestroyCubeMapRenderTarget releases all
         * three and zeroes the texture and faces, not the view. Only two slots exist and the game takes both as it
         * starts, so this mostly reports no room.
         */
        std::optional<std::string> cubeRoundTrip(Context& ctx, Renderer& a_renderer)
        {
            auto* targets = cubeTargets(a_renderer.data);
            constexpr std::size_t SIZE = 2;
            std::string why;
            if (!hasRoom(targets, SIZE, cubeCounter(), 0, why)) {
                ctx.note("cube", "not made: " + why);
                return std::nullopt; // not a failure: the colour and depth round trips stand alone
            }
            const auto before = freeSlots(targets, SIZE);
            RE::BSGraphics::CubeMapRenderTargetProperties properties{};
            properties.width = CUBE_SIZE;
            properties.height = CUBE_SIZE;
            properties.format = static_cast<RE::BSGraphics::Format>(RGBA8);
            properties.multiSample = 1;
            properties.sampleable = true;
            properties.alias = -1;
            a_renderer.CreateCubeMapRenderTarget(-1, L"REBenchProbeCube", properties);
            const auto slot = madeSlot(targets, before, CUBE_SIZE, CUBE_SIZE);
            if (!slot) {
                return "CreateCubeMapRenderTarget gave no empty slot a 72x72 texture";
            }
            auto& target = targets[*slot];
            REX::W32::D3D11_TEXTURE2D_DESC desc{};
            target.texture->GetDesc(&desc);
            ctx.note("cube", std::format("slot {}: {}", *slot, describe(desc)));
            std::string wrong;
            if (desc.arraySize != 6 || (desc.miscFlags & 4) == 0 || static_cast<std::uint32_t>(desc.format) != RGBA8) {
                wrong = "the texture isn't a 6-slice RGBA8 cube";
            } else if (!target.srView || std::ranges::any_of(target.rtView, [](const auto* a_view) {
                           return a_view == nullptr;
                       })) {
                wrong = "the cube lacks a face's render target view or its shader resource view";
            }
            if (!wrong.empty()) {
                // DestroyCubeMapRenderTarget releases the view and every face without a null check: a slot missing one is left made
                return wrong;
            }
            // Destroy releases the view but leaves its pointer set (VR 0x1D9A03C, og 913441, ae 2277001); it zeroes the
            // texture and the six faces. A reference of the probe's own on the view shows the game's release in the count.
            auto* view = target.srView;
            const auto held = view->AddRef();
            a_renderer.DestroyCubeMapRenderTarget(*slot);
            const auto left = view->Release();
            if (target.texture || std::ranges::any_of(target.rtView, [](const auto* a_view) {
                    return a_view != nullptr;
                })) {
                return std::format("DestroyCubeMapRenderTarget({}) left the texture or a face's view set", *slot);
            }
            if (left + 2 != held) {
                return std::format("DestroyCubeMapRenderTarget({}) didn't release the shader resource view ({} references with the probe's, {} after)", *slot, held, left);
            }
            target.srView = nullptr; // dangling: the game's next CreateCubeMapRenderTarget on this slot overwrites it
            return std::nullopt;
        }

        Step renderTargetsStep(Context& ctx)
        {
            auto* renderer = Renderer::GetSingleton();
            if (!renderer || &renderer->data != RendererData::GetSingleton()) {
                return Step::fail("no renderer with RendererData");
            }
            ctx.note("counters", std::format("colour {}, depth {}, cube {}", colourCounter(), depthCounter(), cubeCounter()));
            renderer->Lock();
            auto failure = colourRoundTrip(ctx, *renderer);
            if (!failure) {
                failure = depthRoundTrip(ctx, *renderer);
            }
            if (!failure) {
                failure = cubeRoundTrip(ctx, *renderer);
            }
            renderer->Unlock();
            if (failure) {
                return Step::fail(*failure);
            }
            return Step::pass("a colour and a depth target made in a free slot as the properties ask, and destroyed again");
        }

        // ------------------------------------------------------------------------------------------- vertex buffer

        struct VertexState
        {
            RE::BSGraphics::VertexBuffer* buffer = nullptr;
            std::uint32_t sizeAfter = 0;
        };

        /**
         * CreateVertexBuffer on three 12-byte vertices: a buffer with a reference count of 1 whose D3D11 buffer binds as
         * a vertex buffer, with room for the vertices (36 bytes; 12 when the thread's split flag at TLS + 0xB14 VR /
         * 0xB28 OG sends the positions apart, VR 0x1D8FE5C). The normal path writes 0 back into the size. DecRef frees it.
         */
        Step vertexBufferStep(Context& ctx)
        {
            auto& state = ctx.state<VertexState>();
            auto* renderer = Renderer::GetSingleton();
            if (ctx.step() == 0) {
                std::array<float, 9> vertices{ 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
                std::uint32_t size = sizeof(vertices);
                state.buffer = renderer->CreateVertexBuffer(size, vertices.data(), 12, 0);
                state.sizeAfter = size;
                if (!state.buffer) {
                    return Step::fail("CreateVertexBuffer gave nothing");
                }
                ctx.note("refCount", std::to_string(state.buffer->refCount));
                ctx.note("size after", std::to_string(size));
                return Step::next();
            }
            if (!state.buffer->buffer && ctx.step() < 30) {
                return Step::next(); // the resource creator may make the D3D11 buffer later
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
            if ((desc.bindFlags & REX::W32::D3D11_BIND_VERTEX_BUFFER) == 0 || desc.byteWidth < (state.sizeAfter == 0 ? 36u : 12u)) {
                return Step::fail("the D3D11 buffer isn't a vertex buffer with room for the vertices");
            }
            return Step::pass(std::format("a {}-byte vertex buffer ({} path)", desc.byteWidth, state.sizeAfter == 0 ? "whole" : "split"));
        }

        // ------------------------------------------------------------------------------------------- textures

        /**
         * Renderer::DecRef(Texture*): the last reference hands the texture to the resource creator to release
         * (VR 0x1D91D00 -> AddTextureToRelease).
         */
        void release(Texture* a_texture)
        {
            using func_t = void (*)(Renderer*, Texture*);
            static REL::Relocation<func_t> decRef{ REL::RelocationID(993901, 2276925) };
            if (a_texture) {
                decRef(Renderer::GetSingleton(), a_texture);
            }
        }

        std::uint8_t texel(std::uint32_t a_x, std::uint32_t a_y, std::uint32_t a_channel)
        {
            return static_cast<std::uint8_t>(a_x * 7 + a_y * 13 + a_channel * 61 + 5);
        }

        std::vector<std::uint8_t> pattern(std::uint32_t a_width, std::uint32_t a_height)
        {
            std::vector<std::uint8_t> bytes(static_cast<std::size_t>(a_width) * a_height * 4);
            for (std::uint32_t y = 0; y < a_height; ++y) {
                for (std::uint32_t x = 0; x < a_width; ++x) {
                    for (std::uint32_t c = 0; c < 4; ++c) {
                        bytes[(static_cast<std::size_t>(y) * a_width + x) * 4 + c] = texel(x, y, c);
                    }
                }
            }
            return bytes;
        }

        /**
         * Copies subresource a_subresource of a_source into a staging texture made here with Direct3D itself, on the
         * renderer's immediate context under the renderer's lock, and compares its RGBA8 texels with a_expected.
         */
        std::optional<std::string> readBack(REX::W32::ID3D11Texture2D* a_source, std::uint32_t a_subresource, std::uint32_t a_width, std::uint32_t a_height,
            const std::vector<std::uint8_t>& a_expected)
        {
            auto* data = RendererData::GetSingleton();
            if (!a_source || !data || !data->device || !data->context) {
                return "no texture, device or immediate context to read back with";
            }
            REX::W32::D3D11_TEXTURE2D_DESC desc{};
            desc.width = a_width;
            desc.height = a_height;
            desc.mipLevels = 1;
            desc.arraySize = 1;
            desc.format = REX::W32::DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.sampleDesc.count = 1;
            desc.usage = REX::W32::D3D11_USAGE_STAGING;
            desc.cpuAccessFlags = REX::W32::D3D11_CPU_ACCESS_READ;
            REX::W32::ID3D11Texture2D* staging = nullptr;
            if (data->device->CreateTexture2D(&desc, nullptr, &staging) < 0 || !staging) {
                return "Direct3D made no staging texture";
            }
            std::optional<std::string> failure;
            auto* renderer = Renderer::GetSingleton();
            renderer->Lock();
            data->context->CopySubresourceRegion(staging, 0, 0, 0, 0, a_source, a_subresource, nullptr);
            REX::W32::D3D11_MAPPED_SUBRESOURCE mapped{};
            if (data->context->Map(staging, 0, REX::W32::D3D11_MAP_READ, 0, &mapped) < 0 || !mapped.data) {
                failure = "the staging copy didn't map";
            } else {
                for (std::uint32_t y = 0; y < a_height && !failure; ++y) {
                    const auto* row = static_cast<const std::uint8_t*>(mapped.data) + static_cast<std::size_t>(y) * mapped.rowPitch;
                    if (std::memcmp(row, a_expected.data() + static_cast<std::size_t>(y) * a_width * 4, static_cast<std::size_t>(a_width) * 4) != 0) {
                        failure = std::format("row {} reads {:02X}{:02X}{:02X}{:02X}.., the data {:02X}{:02X}{:02X}{:02X}..",
                            y,
                            row[0],
                            row[1],
                            row[2],
                            row[3],
                            texel(0, y, 0),
                            texel(0, y, 1),
                            texel(0, y, 2),
                            texel(0, y, 3));
                    }
                }
                data->context->Unmap(staging, 0);
            }
            renderer->Unlock();
            staging->Release();
            return failure;
        }

        /**
         * The D3D11 context AddTextureToArray copies with: VR's global one (0x6235AB0, VR 0x1D92880), flat's the
         * thread's (TLS + 0xB18: OG 1122439, NG/AE 2276938).
         */
        REX::W32::ID3D11DeviceContext* arrayCopyContext()
        {
            if (REL::Module::IsVR()) {
                static REL::Relocation<REX::W32::ID3D11DeviceContext**> context{ REL::VariantOffset(0, 0, 0x6235AB0) };
                return *context;
            }
            static REL::Relocation<std::uint32_t*> tlsIndex{ REL::RelocationID(842564, 2787938) };
            const auto slots = reinterpret_cast<const std::uintptr_t*>(__readgsqword(0x58));
            return *reinterpret_cast<REX::W32::ID3D11DeviceContext* const*>(slots[*tlsIndex] + 0xB18);
        }

        /**
         * A 32 x 16 RGBA8 DDS with a DX10 header (fourCC flag 4, 'DX10', format at 0x80, texels at 0x94), the layout
         * the loader behind CreateTextureFromStream reads (VR 0x1DC13E0).
         */
        std::vector<std::uint8_t> dds(std::uint32_t a_width, std::uint32_t a_height, const std::vector<std::uint8_t>& a_texels)
        {
            std::vector<std::uint8_t> file(0x94);
            const auto put = [&](std::size_t a_at, std::uint32_t a_value) {
                std::memcpy(file.data() + a_at, &a_value, 4);
            };
            put(0x00, 0x20534444); // "DDS "
            put(0x04, 124);
            put(0x08, 0x1007); // caps, height, width, pixel format
            put(0x0C, a_height);
            put(0x10, a_width);
            put(0x1C, 1); // mips
            put(0x4C, 32);
            put(0x50, 4); // fourCC
            put(0x54, 0x30315844); // "DX10"
            put(0x6C, 0x1000); // DDSCAPS_TEXTURE
            put(0x80, RGBA8);
            put(0x84, 3); // TEXTURE2D
            put(0x8C, 1); // array size
            file.insert(file.end(), a_texels.begin(), a_texels.end());
            return file;
        }

        /**
         * A 256 x 16 24-bit RGB DDS without a DX10 header (RGB flag 0x40, 24 bits): the 16 x 16 x 16 colour cube
         * Create3DTextureFrom2D wants (VR 0x1DBF93D .. 0x1DBF963 refuse anything else).
         */
        std::vector<std::uint8_t> lutDds()
        {
            std::vector<std::uint8_t> file(0x80 + 256 * 16 * 3);
            const auto put = [&](std::size_t a_at, std::uint32_t a_value) {
                std::memcpy(file.data() + a_at, &a_value, 4);
            };
            put(0x00, 0x20534444);
            put(0x04, 124);
            put(0x08, 0x1007);
            put(0x0C, 16);
            put(0x10, 256);
            put(0x1C, 1);
            put(0x4C, 32);
            put(0x50, 0x40); // RGB
            put(0x58, 24);
            put(0x5C, 0xFF0000);
            put(0x60, 0x00FF00);
            put(0x64, 0x0000FF);
            put(0x6C, 0x1000);
            for (std::size_t i = 0x80; i < file.size(); ++i) {
                file[i] = static_cast<std::uint8_t>(i * 3);
            }
            return file;
        }

        /**
         * A stream over bytes of the probe's: the DDS loaders read through the stream's virtuals only (GetBufferInfo's
         * file size, then one DoRead, VR 0x1DC141C / 0x1DC1483), so it stands in for a BSResourceNiBinaryStream.
         */
        class MemoryStream : public RE::NiBinaryStream
        {
        public:
            explicit MemoryStream(std::vector<std::uint8_t> a_bytes)
                : bytes(std::move(a_bytes))
            {}

            explicit operator bool() const override
            {
                return true;
            }

            void Seek(std::ptrdiff_t a_numBytes) override
            {
                readPos = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(readPos) + a_numBytes);
            }

            void GetBufferInfo(BufferInfo& a_info) override
            {
                a_info = {};
                a_info.fileSize = bytes.size();
            }

            std::size_t DoRead(void* a_buffer, std::size_t a_bytes) override
            {
                const auto count = std::min(a_bytes, bytes.size() - std::min(readPos, bytes.size()));
                std::memcpy(a_buffer, bytes.data() + readPos, count);
                readPos += count;
                return count;
            }

            std::size_t DoWrite(const void*, std::size_t) override
            {
                return 0;
            }

            RE::BSResourceNiBinaryStream& asResourceStream()
            {
                return *reinterpret_cast<RE::BSResourceNiBinaryStream*>(this);
            }

            std::vector<std::uint8_t> bytes;
            std::size_t readPos = 0;
        };

        REX::W32::D3D11_TEXTURE2D_DESC descOf(const Texture* a_texture)
        {
            REX::W32::D3D11_TEXTURE2D_DESC desc{};
            if (a_texture && a_texture->texture) {
                a_texture->texture->GetDesc(&desc);
            }
            return desc;
        }

        /**
         * The textures the probe made, released however it ends.
         */
        struct Made
        {
            ~Made()
            {
                for (auto* texture : textures) {
                    release(texture);
                }
            }

            Texture* keep(Texture* a_texture)
            {
                if (a_texture) {
                    textures.push_back(a_texture);
                }
                return a_texture;
            }

            std::vector<Texture*> textures;
        };

        /**
         * CreateTextureFromBuffer: a 32 x 16 RGBA8 texture whose texels read back as given and whose view
         * GetTextureFormat answers with the texture's own format; a staging one has no view, so GetTextureFormat gives 0.
         * CreateTextureArrayEmpty: two such slices; AddTextureToArray copies the texture into slice 1, read back.
         */
        std::optional<std::string> bufferAndArray(Context& ctx, Renderer& a_renderer, Made& a_made)
        {
            constexpr std::uint32_t W = 32;
            constexpr std::uint32_t H = 16;
            auto texels = pattern(W, H);
            auto* texture = a_made.keep(a_renderer.CreateTextureFromBuffer(W,
                H,
                reinterpret_cast<char*>(texels.data()),
                false,
                false,
                RE::BSGraphics::Usage::kDefault,
                static_cast<RE::BSGraphics::Format>(RGBA8),
                false));
            const auto desc = descOf(texture);
            ctx.note("from buffer", describe(desc));
            if (!texture || !texture->srv || desc.width != W || desc.height != H || static_cast<std::uint32_t>(desc.format) != RGBA8 || texture->refCount != 1) {
                return "CreateTextureFromBuffer made no 32x16 RGBA8 texture with a view and one reference";
            }
            if (texture->header.width != W || texture->header.height != H || texture->header.mipCount != 1) {
                return "CreateTextureFromBuffer's header isn't the texture's size";
            }
            if (const auto format = a_renderer.GetTextureFormat(texture); format != static_cast<std::uint32_t>(desc.format)) {
                return std::format("GetTextureFormat {}, the texture's own {}", format, static_cast<std::uint32_t>(desc.format));
            }
            if (auto failure = readBack(texture->texture, 0, W, H, texels)) {
                return "CreateTextureFromBuffer's texels: " + *failure;
            }

            auto* staging =
                a_made.keep(a_renderer.CreateTextureFromBuffer(W, H, nullptr, false, false, RE::BSGraphics::Usage::kStaging, static_cast<RE::BSGraphics::Format>(RGBA8), false));
            const auto stagingDesc = descOf(staging);
            if (!staging || staging->srv || static_cast<std::uint32_t>(stagingDesc.usage) != 3 || stagingDesc.bindFlags != 0 || stagingDesc.cpuAccessFlags != 0x30000) {
                return "a staging CreateTextureFromBuffer isn't a viewless CPU read/write staging texture";
            }
            if (a_renderer.GetTextureFormat(staging) != 0) {
                return "GetTextureFormat of a texture without a view isn't 0";
            }

            RE::BSGraphics::TextureHeader header{};
            header.width = W;
            header.height = H;
            header.mipCount = 1;
            header.format = static_cast<std::uint8_t>(RGBA8);
            auto* array = a_made.keep(a_renderer.CreateTextureArrayEmpty(header, 2));
            const auto arrayDesc = descOf(array);
            ctx.note("array", describe(arrayDesc));
            if (!array || arrayDesc.width != W || arrayDesc.height != H || arrayDesc.arraySize != 2 || arrayDesc.mipLevels != 1 ||
                static_cast<std::uint32_t>(arrayDesc.format) != RGBA8 || (arrayDesc.miscFlags & 4) != 0) {
                return "CreateTextureArrayEmpty made no 2-slice 32x16 RGBA8 array";
            }
            a_renderer.AddTextureToArray(texture, array, 1);
            auto* copier = arrayCopyContext();
            const bool immediate = copier && copier->GetType() == REX::W32::D3D11_DEVICE_CONTEXT_IMMEDIATE;
            ctx.note("array copy context",
                !copier                                           ? "none"
                : copier == RendererData::GetSingleton()->context ? "the immediate one"
                : immediate                                       ? "another immediate one"
                                                                  : "deferred");
            if (copier == RendererData::GetSingleton()->context) {
                if (auto failure = readBack(array->texture, 1, W, H, texels)) {
                    return "slice 1 after AddTextureToArray: " + *failure;
                }
            } else {
                ctx.note("array slice", "not read back: the copy was recorded on another context");
            }
            return std::nullopt;
        }

        /**
         * CreateTextureFromStream on a DDS of the probe's: the texture has the DDS's size and format and its texels
         * read back; with a_degradable (the fourth argument) a 256 x 256 one gets flags3 bit 0, without it not (VR
         * 0x1DC152F). Create3DTextureFrom2D on a 256 x 16 RGB strip: a 16 x 16 x 16 RGBA8 3D texture that only its
         * view holds.
         */
        std::optional<std::string> fromStreams(Context& ctx, Renderer& a_renderer, Made& a_made)
        {
            constexpr std::uint32_t W = 32;
            constexpr std::uint32_t H = 16;
            const auto texels = pattern(W, H);
            MemoryStream small(dds(W, H, texels));
            auto* texture = a_made.keep(a_renderer.CreateTextureFromStream(&small.asResourceStream(), false, false, false));
            const auto desc = descOf(texture);
            ctx.note("from stream", describe(desc));
            if (!texture || desc.width != W || desc.height != H || static_cast<std::uint32_t>(desc.format) != RGBA8 || small.readPos != small.bytes.size()) {
                return "CreateTextureFromStream made no 32x16 RGBA8 texture from the whole DDS";
            }
            if (auto failure = readBack(texture->texture, 0, W, H, texels)) {
                return "CreateTextureFromStream's texels: " + *failure;
            }

            for (const bool degradable : { true, false }) {
                MemoryStream big(dds(256, 256, pattern(256, 256)));
                auto* large = a_made.keep(a_renderer.CreateTextureFromStream(&big.asResourceStream(), false, false, degradable));
                if (!large || descOf(large).width != 256) {
                    return "CreateTextureFromStream made no 256x256 texture";
                }
                if (((large->flags3 & 1) != 0) != degradable) {
                    return std::format("a 256x256 stream texture with the degrade argument {} has flags3 {:#x}", degradable, large->flags3);
                }
            }

            // the game keeps only the view: Texture::texture is zeroed and the Texture3D released once the view holds it
            // (VR 0x1DBFB04 / 0x1DBFB2B, og 942664, ae 2277270), so the 3D texture is read through the view
            MemoryStream lut(lutDds());
            auto* volume = a_made.keep(a_renderer.Create3DTextureFrom2D(lut.asResourceStream()));
            if (!volume || !volume->srv) {
                return "Create3DTextureFrom2D made no texture with a view from a 256x16 RGB strip";
            }
            if (volume->texture || volume->refCount != 1) {
                return std::format("Create3DTextureFrom2D's texture keeps a 2D texture pointer or has {} references, not a view only and 1", volume->refCount);
            }
            REX::W32::D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{};
            volume->srv->GetDesc(&viewDesc);
            REX::W32::ID3D11Resource* resource = nullptr;
            volume->srv->GetResource(&resource); // adds a reference
            if (!resource) {
                return "Create3DTextureFrom2D's view has no resource";
            }
            REX::W32::D3D11_RESOURCE_DIMENSION dimension{};
            resource->GetType(&dimension);
            REX::W32::D3D11_TEXTURE3D_DESC volumeDesc{};
            if (dimension == REX::W32::D3D11_RESOURCE_DIMENSION_TEXTURE3D) {
                reinterpret_cast<REX::W32::ID3D11Texture3D*>(resource)->GetDesc(&volumeDesc);
            }
            resource->Release();
            if (dimension != REX::W32::D3D11_RESOURCE_DIMENSION_TEXTURE3D || viewDesc.viewDimension != REX::W32::D3D11_SRV_DIMENSION_TEXTURE3D) {
                return std::format("Create3DTextureFrom2D's view (dimension {}) is on a resource of dimension {}, not a 3D texture",
                    static_cast<std::uint32_t>(viewDesc.viewDimension),
                    static_cast<std::uint32_t>(dimension));
            }
            ctx.note("3D",
                std::format("{}x{}x{} format {}, through its view", volumeDesc.width, volumeDesc.height, volumeDesc.depth, static_cast<std::uint32_t>(volumeDesc.format)));
            if (volumeDesc.width != 16 || volumeDesc.height != 16 || volumeDesc.depth != 16 || static_cast<std::uint32_t>(volumeDesc.format) != RGBA8) {
                return "Create3DTextureFrom2D's 3D texture isn't 16x16x16 RGBA8";
            }
            return std::nullopt;
        }

        /**
         * CanTextureDegrade on copies of a texture with the fields it reads set (VR 0x1DC0020): degradable flag
         * (flags3 bit 0), the degrade setting (OG 830238), 512 wide or high, more than one mip, not a cube (header
         * flags bit 0). SetTextureLoadLevel writes the thread's load level (TLS + 0x1520 VR / 0x1530 flat).
         */
        std::optional<std::string> degradeAndLoadLevel(Context& ctx, Renderer& a_renderer, const Texture& a_model)
        {
            static REL::Relocation<bool*> degrading{ REL::RelocationID(830238, 2666767) };
            const bool on = *degrading;
            ctx.note("texture degrading", on ? "on" : "off");

            struct Case
            {
                std::uint8_t flags3;
                std::uint16_t width;
                std::uint16_t height;
                std::uint8_t mips;
                std::uint8_t headerFlags;
                bool expected;
            };

            const std::array<Case, 6> cases{ {
                { 1, 1024, 1024, 11, 0, on },
                { 1, 512, 64, 2, 0, on },
                { 0, 1024, 1024, 11, 0, false },
                { 1, 256, 256, 9, 0, false },
                { 1, 1024, 1024, 1, 0, false },
                { 1, 1024, 1024, 11, 1, false },
            } };
            for (const auto& c : cases) {
                Texture copy = a_model;
                copy.flags3 = c.flags3;
                copy.header.width = c.width;
                copy.header.height = c.height;
                copy.header.mipCount = c.mips;
                copy.header.flags = c.headerFlags;
                if (a_renderer.CanTextureDegrade(&copy) != c.expected) {
                    return std::format("CanTextureDegrade of flags3 {} {}x{} {} mips header flags {} isn't {}", c.flags3, c.width, c.height, c.mips, c.headerFlags, c.expected);
                }
            }

            static REL::Relocation<std::uint32_t*> tlsIndex{ REL::RelocationID(842564, 2787938) };
            const auto slots = reinterpret_cast<const std::uintptr_t*>(__readgsqword(0x58));
            auto* level = reinterpret_cast<std::uint32_t*>(slots[*tlsIndex] + (REL::Module::IsVR() ? 0x1520 : 0x1530));
            const auto old = *level;
            a_renderer.SetTextureLoadLevel(old + 3);
            const auto seen = *level;
            a_renderer.SetTextureLoadLevel(old);
            ctx.note("load level", std::format("{} -> {} -> {}", old, seen, *level));
            if (seen != old + 3 || *level != old) {
                return "SetTextureLoadLevel didn't write the thread's load level";
            }
            return std::nullopt;
        }

        Step textureMakersStep(Context& ctx)
        {
            auto* renderer = Renderer::GetSingleton();
            if (!renderer) {
                return Step::fail("no renderer");
            }
            Made made;
            if (auto failure = bufferAndArray(ctx, *renderer, made)) {
                return Step::fail(*failure);
            }
            if (auto failure = fromStreams(ctx, *renderer, made)) {
                return Step::fail(*failure);
            }
            if (auto failure = degradeAndLoadLevel(ctx, *renderer, *made.textures.front())) {
                return Step::fail(*failure);
            }
            return Step::pass("textures from a buffer, a stream and a 2D strip, an array slice copied in, read back; degrade rules; load level");
        }

        // ------------------------------------------------------------------------------------------- shader properties

        /**
         * The fields of a BSRenderPass a probe reads: shader + 8, geometry + 0x18, technique + 0x48 (the constructors,
         * OG 1482704 / VR 0x2890350), the next pass at + 0x38 flat / + 0x40 VR (RenderPassArray::Add's walk).
         */
        struct PassView
        {
            const std::byte* pass;

            [[nodiscard]] const void* shader() const
            {
                return *reinterpret_cast<void* const*>(pass + 0x08);
            }

            [[nodiscard]] const void* geometry() const
            {
                return *reinterpret_cast<void* const*>(pass + 0x18);
            }

            [[nodiscard]] std::uint32_t technique() const
            {
                return *reinterpret_cast<const std::uint32_t*>(pass + 0x48);
            }

            [[nodiscard]] const std::byte* next() const
            {
                return *reinterpret_cast<const std::byte* const*>(pass + (REL::Module::IsVR() ? 0x40 : 0x38));
            }
        };

        /**
         * DetermineTechniqueID against the effect passes the engine built: BSEffectShaderProperty::GetRenderPasses
         * (OG 1289086, VR 0x279E950) passes the geometry and its alpha property (properties[0]) and then may set bits
         * 27..30 and clear bit 12 of the result before it makes the pass; the rest must match.
         */
        Step techniqueStep(Context& ctx)
        {
            constexpr std::uint32_t KEPT = ~((1u << 12) | (0xFu << 27));
            std::uint32_t properties = 0;
            std::uint32_t compared = 0;
            std::string mismatch;
            walk(RE::Main::GetWorldRootNode(), [&](RE::NiAVObject& a_object) {
                auto* geometry = a_object.IsGeometry();
                if (!geometry || compared >= 20 || !mismatch.empty()) {
                    return;
                }
                auto& data = geometry->GetRuntimeData();
                auto* property = data.properties[1].get();
                if (className(property) != "BSEffectShaderProperty") {
                    return;
                }
                ++properties;
                auto* effect = static_cast<RE::BSEffectShaderProperty*>(static_cast<RE::NiProperty*>(property));
                // the geometry's effect passes: GetRenderPasses can also add a pass of another technique first (VR 0x279EB03)
                std::vector<std::uint32_t> built;
                std::uint32_t walked = 0;
                for (const auto* pass = reinterpret_cast<const std::byte*>(effect->renderPassList.passList); pass && walked < 16; pass = PassView{ pass }.next(), ++walked) {
                    const PassView view{ pass };
                    if (view.geometry() == geometry && className(view.shader()) == "BSEffectShader") {
                        built.push_back(view.technique());
                    }
                }
                if (built.empty()) {
                    return;
                }
                ++compared;
                const auto determined = effect->DetermineTechniqueID(geometry, reinterpret_cast<RE::NiAlphaProperty*>(data.properties[0].get()));
                if (std::ranges::none_of(built, [&](std::uint32_t a_technique) {
                        return (a_technique & KEPT) == (determined & KEPT);
                    })) {
                    mismatch = std::format("'{}': DetermineTechniqueID {:08X}, the engine's {} effect passes start {:08X}",
                        a_object.name.c_str(),
                        determined,
                        built.size(),
                        built.front());
                }
            });
            ctx.note("effect properties", std::format("{} seen, {} with an effect pass compared", properties, compared));
            if (!mismatch.empty()) {
                return Step::fail(mismatch);
            }
            if (compared == 0) {
                return Step::fail("no effect shader property in the world with a pass of its geometry to compare");
            }
            return Step::pass(std::format("DetermineTechniqueID agrees with the engine's passes of {} effect properties", compared));
        }

        /**
         * RenderPassArray::Add in the build's own signature: VR builds pass VR's group byte, after the technique.
         */
        RE::BSRenderPass* addPass(RE::BSShaderProperty::RenderPassArray& a_array, RE::BSShader* a_shader, RE::BSShaderProperty* a_property, RE::BSGeometry* a_geometry,
            std::uint32_t a_technique, std::uint8_t a_group)
        {
#ifdef ENABLE_FALLOUT_VR
            return a_array.Add(a_shader, a_property, a_technique, a_group, a_geometry, 0, nullptr, nullptr, nullptr, nullptr);
#else
            (void)a_group;
            return a_array.Add(a_shader, a_property, a_geometry, a_technique, 0, nullptr, nullptr, nullptr, nullptr);
#endif
        }

        /**
         * RenderPassArray::Replace in the build's own signature (VR: the property before the shader, the group after the
         * technique).
         */
        RE::BSRenderPass* replacePass(RE::BSShaderProperty::RenderPassArray& a_array, RE::BSRenderPass* a_pass, RE::BSShader* a_shader, RE::BSShaderProperty* a_property,
            RE::BSGeometry* a_geometry, std::uint32_t a_technique, std::uint8_t a_group)
        {
#ifdef ENABLE_FALLOUT_VR
            return a_array.Replace(a_pass, a_property, a_shader, a_technique, a_group, a_geometry);
#else
            (void)a_group;
            return a_array.Replace(a_pass, a_shader, a_property, a_geometry, a_technique);
#endif
        }

        /**
         * Builds a pass list of the probe's own from an effect pass the engine made (its shader, property and geometry):
         * Add's pass carries them and the technique where the pass constructor (OG 1482704, VR 0x2890350) puts them, and
         * VR's group at +0x4C; Replace gives the same pass another technique and group; Clear frees the list.
         */
        Step renderPassStep(Context& ctx)
        {
            const std::byte* model = nullptr;
            walk(RE::Main::GetWorldRootNode(), [&](RE::NiAVObject& a_object) {
                auto* geometry = a_object.IsGeometry();
                if (!geometry || model) {
                    return;
                }
                auto* property = geometry->GetRuntimeData().properties[1].get();
                if (className(property) != "BSEffectShaderProperty") {
                    return;
                }
                auto* effect = static_cast<RE::BSEffectShaderProperty*>(static_cast<RE::NiProperty*>(property));
                for (const auto* pass = reinterpret_cast<const std::byte*>(effect->renderPassList.passList); pass; pass = PassView{ pass }.next()) {
                    if (PassView{ pass }.geometry() == geometry && className(PassView{ pass }.shader()) == "BSEffectShader") {
                        model = pass;
                        return;
                    }
                }
            });
            if (!model) {
                return Step::fail("no effect pass in the world to copy");
            }
            auto* shader = const_cast<RE::BSShader*>(static_cast<const RE::BSShader*>(PassView{ model }.shader()));
            auto* property = *reinterpret_cast<RE::BSShaderProperty* const*>(model + 0x10);
            auto* geometry = const_cast<RE::BSGeometry*>(static_cast<const RE::BSGeometry*>(PassView{ model }.geometry()));
            const auto technique = PassView{ model }.technique();
            const auto read = [](const RE::BSRenderPass* a_pass) {
                const auto* bytes = reinterpret_cast<const std::byte*>(a_pass);
                return std::format("shader {}, property {}, geometry {}, technique {:08X}, group {}",
                    *reinterpret_cast<void* const*>(bytes + 0x08) != nullptr,
                    *reinterpret_cast<void* const*>(bytes + 0x10) != nullptr,
                    *reinterpret_cast<void* const*>(bytes + 0x18) != nullptr,
                    *reinterpret_cast<const std::uint32_t*>(bytes + 0x48),
                    static_cast<int>(*reinterpret_cast<const std::uint8_t*>(bytes + 0x4C)));
            };
            const auto holds = [&](const RE::BSRenderPass* a_pass, std::uint32_t a_technique, std::uint8_t a_group) {
                const auto* bytes = reinterpret_cast<const std::byte*>(a_pass);
                return *reinterpret_cast<void* const*>(bytes + 0x08) == shader && *reinterpret_cast<void* const*>(bytes + 0x10) == property &&
                       *reinterpret_cast<void* const*>(bytes + 0x18) == geometry && *reinterpret_cast<const std::uint32_t*>(bytes + 0x48) == a_technique &&
                       (!REL::Module::IsVR() || *reinterpret_cast<const std::uint8_t*>(bytes + 0x4C) == a_group);
            };
            RE::BSShaderProperty::RenderPassArray list;
            auto* pass = addPass(list, shader, property, geometry, technique, 7);
            if (!pass || list.passList != pass) {
                list.Clear();
                return Step::fail("Add made no pass, or didn't put it at the list's head");
            }
            ctx.note("added", read(pass));
            if (!holds(pass, technique, 7)) {
                list.Clear();
                return Step::fail("Add's pass doesn't hold the shader, property, geometry, technique and group it was given");
            }
            auto* replaced = replacePass(list, pass, shader, property, geometry, technique ^ 1, 8);
            ctx.note("replaced", read(pass));
            const bool replacedRight = replaced == pass && holds(pass, technique ^ 1, 8);
            list.Clear();
            if (!replacedRight) {
                return Step::fail("Replace didn't return the pass with the technique and group it was given");
            }
            return list.passList ? Step::fail("Clear left the list's head") : Step::pass("Add, Replace and Clear on a list of the probe's own");
        }

        /**
         * MakeValidForRendering on lighting properties of the world: it sets kVertexColors (37) from the geometry's
         * vertex layout (the colour attribute's offset, VR 0x27A2644 reads the low half of the vertex desc) and ends
         * clearing bit 40 (VR 0x27A2877). Each property gets bit 37 flipped and bit 40 set first.
         */
        Step makeValidStep(Context& ctx)
        {
            constexpr std::uint32_t VERTEX_COLORS = 37;
            constexpr std::uint32_t CLEARED = 40;
            std::array<bool, 2> seen{}; // a geometry with vertex colours, one without
            std::string failure;
            std::uint32_t tried = 0;
            walk(RE::Main::GetWorldRootNode(), [&](RE::NiAVObject& a_object) {
                auto* geometry = a_object.IsGeometry();
                if (!geometry || !failure.empty() || (seen[0] && seen[1])) {
                    return;
                }
                auto& data = geometry->GetRuntimeData();
                auto* property = data.properties[1].get();
                if (className(property) != "BSLightingShaderProperty") {
                    return;
                }
                const bool colours = data.vertexDesc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_COLOR) != 0;
                if (seen[colours ? 0 : 1]) {
                    return;
                }
                seen[colours ? 0 : 1] = true;
                ++tried;
                auto* lighting = static_cast<RE::BSLightingShaderProperty*>(static_cast<RE::NiProperty*>(property));
                lighting->SetFlag(VERTEX_COLORS, !colours);
                lighting->SetFlag(CLEARED, true);
                lighting->MakeValidForRendering(geometry);
                const auto flags = lighting->flags.underlying();
                const bool colourFlag = (flags >> VERTEX_COLORS) & 1;
                const bool cleared = ((flags >> CLEARED) & 1) == 0;
                ctx.note(colours ? "with colours" : "without colours", std::format("'{}': flags {:016X}", a_object.name.c_str(), flags));
                if (colourFlag != colours || !cleared) {
                    failure = std::format("'{}': kVertexColors {} for a geometry {} colours, bit 40 {}",
                        a_object.name.c_str(),
                        colourFlag,
                        colours ? "with" : "without",
                        cleared ? "cleared" : "left set");
                }
            });
            if (!failure.empty()) {
                return Step::fail(failure);
            }
            if (tried == 0) {
                return Step::fail("no lighting shader property in the world");
            }
            return Step::pass(std::format("MakeValidForRendering set kVertexColors from the vertex layout on {} properties", tried));
        }
    }

    REBENCH_PROBE("Sweep", "files-render-targets", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "Renderer::CreateRenderTarget / CreateDepthStencilTarget / CreateCubeMapRenderTarget fill a free platform slot as the properties "
                           "ask (D3D11 desc and views); the Destroy* calls empty it again",
        },
        renderTargetsStep);

    REBENCH_PROBE("Sweep", "files-vertex-buffer", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 40,
            .description = "Renderer::CreateVertexBuffer makes a vertex buffer D3D11 describes as one, with one reference; DecRef frees it",
        },
        vertexBufferStep);

    REBENCH_PROBE("Sweep", "files-texture-makers", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "Renderer::CreateTextureFromBuffer / FromStream / Create3DTextureFrom2D / CreateTextureArrayEmpty / AddTextureToArray read back "
                           "through D3D11; GetTextureFormat, CanTextureDegrade, SetTextureLoadLevel",
        },
        textureMakersStep);

    REBENCH_PROBE("Sweep", "files-effect-technique", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "BSEffectShaderProperty::DetermineTechniqueID matches the technique of the effect passes the engine built for the geometry",
        },
        techniqueStep);

    REBENCH_PROBE("Sweep", "files-render-pass-array", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "RenderPassArray::Add, Replace (VR's arguments in VR builds) and Clear on a list of the probe's own, from an effect pass the engine made",
        },
        renderPassStep);

    REBENCH_PROBE("Sweep", "files-make-valid", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "BSLightingShaderProperty::MakeValidForRendering sets kVertexColors from the geometry's vertex layout and clears bit 40",
        },
        makeValidStep);
}
