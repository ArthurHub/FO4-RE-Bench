// r14 misc: probes of the reopened engine rows of area misc, five parts, each in its own
// namespace re_bench::probe::r14_misc_<p>.

// ==============================================================================================================
// part A: render
// ==============================================================================================================

// r14 misc, part A (render): the renderer's, the render target manager's and the texture streamer's steps r14 binds,
// the line shapes, Renderer::Init, BSShaderProperty's fade and pass list helpers, BSFadeNode's two and
// BSTempEffectGeometryDecal::SkinningCS.

#include <Windows.h>

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/DrawPass.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r14_misc_a
{
    namespace
    {
        using namespace d_common;
        using RE::BSGraphics::Renderer;
        using RE::BSGraphics::RenderTargetManager;

        template <class ID>
        std::uintptr_t addressOf(const ID a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        bool isRet0(const std::uintptr_t a_address)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_address);
            return code[0] == 0xC2 && code[1] == 0 && code[2] == 0;
        }

        bool closeTo(const float a_left, const float a_right)
        {
            return std::fabs(a_left - a_right) < 1e-5F;
        }

        // ------------------------------------------------------------------------------------------- R14/misc-render-empty-steps

        struct EmptyBinding
        {
            const char* name;
            std::uintptr_t address;
        };

        /**
         * The empty bindings (`ret 0` on og, ng, ae and VR by the notes): their IDs, read here to check the code there.
         */
        std::vector<EmptyBinding> emptyBindings()
        {
            return {
                { "RenderTargetManager::DecompressDepthStencilTarget", addressOf(REL::VariantID(338650, 2721522, 0x1DBAC80)) },
                { "RenderTargetManager::ResummarizeHTileDepthStencilTarget", addressOf(REL::VariantID(777723, 2721523, 0x1DBAC90)) },
                { "RenderTargetManager::SyncDepthTarget", addressOf(REL::VariantID(17249, 2721525, 0x1DBB130)) },
                { "RenderTargetManager::SyncRenderTarget", addressOf(REL::VariantID(1161223, 2721524, 0x1DBB120)) },
                { "BSGraphics::CheckCurrentThread", addressOf(REL::RelocationID(787313, 2721510)) },
                { "Renderer::FinishStreamingTexture", addressOf(REL::RelocationID(1435741, 2721504)) },
                { "Renderer::FinishStreamingTextureUpgrade", addressOf(REL::RelocationID(1178229, 2721541)) },
                { "Renderer::RemoveTextureArraySlice", addressOf(REL::RelocationID(670349, 2721507)) },
            };
        }

        /**
         * The render target manager's four console steps and CheckCurrentThread, called on the game's manager: its bytes
         * are the same after them. A frame where the renderer changed the manager meanwhile is tried again.
         */
        std::optional<std::string> managerUnchanged(Context& ctx)
        {
            auto* manager = RenderTargetManager::GetSingleton();
            if (!manager) {
                return "no render target manager";
            }
            constexpr std::size_t SIZE = sizeof(RenderTargetManager);
            std::vector<std::byte> before(SIZE);
            std::memcpy(before.data(), manager, SIZE);
            manager->DecompressDepthStencilTarget(1);
            manager->ResummarizeHTileDepthStencilTarget(1);
            manager->SyncDepthTarget(1);
            manager->SyncRenderTarget(1, 0);
            RE::BSGraphics::CheckCurrentThread();
            if (std::memcmp(before.data(), manager, SIZE) != 0) {
                ctx.note("manager", std::format("changed during step {}", ctx.step()));
                return "the manager's bytes changed across the empty calls";
            }
            return std::nullopt;
        }

        /**
         * The renderer's texture steps on a zeroed Texture of the probe's: the empty ones leave it alone, the degrade
         * level is 3, TextureUpgrade sets byte 0x3E and its out reference and returns true.
         */
        std::optional<std::string> textureSteps(Context& ctx)
        {
            auto* renderer = Renderer::GetSingleton();
            RE::BSGraphics::Texture texture{};
            std::array<std::byte, sizeof(texture)> zero{};
            renderer->FinishStreamingTexture(&texture);
            renderer->FinishStreamingTextureUpgrade(&texture);
            renderer->RemoveTextureArraySlice(&texture, 0);
            if (std::memcmp(&texture, zero.data(), sizeof(texture)) != 0) {
                return "an empty texture step wrote into the probe's texture";
            }
            const auto level = renderer->GetTextureMaxDegradeLevel(&texture);
            RE::BSGraphics::Texture* out = nullptr;
            const bool upgraded = renderer->TextureUpgrade(&texture, 2, false, out);
            ctx.note("texture",
                std::format("max degrade level {}, TextureUpgrade {} out {} byte 0x3E {}",
                    level,
                    upgraded,
                    out == &texture ? "the texture" : "other",
                    static_cast<int>(texture.flags2)));
            auto copy = texture;
            copy.flags2 = 0;
            if (level != 3) {
                return "GetTextureMaxDegradeLevel isn't 3";
            }
            if (!upgraded || out != &texture || texture.flags2 != 2 || std::memcmp(&copy, zero.data(), sizeof(copy)) != 0) {
                return "TextureUpgrade didn't return true with the texture in its out reference and the level in byte 0x3E alone";
            }
            return std::nullopt;
        }

        Step emptyStepsStep(Context& ctx)
        {
            for (const auto& binding : emptyBindings()) {
                if (!isRet0(binding.address)) {
                    return Step::fail(std::string(binding.name) + ": the code at its ID isn't `ret 0`");
                }
            }
            if (ctx.step() == 0) {
                if (const auto why = textureSteps(ctx)) {
                    return Step::fail(*why);
                }
            }
            const auto why = managerUnchanged(ctx);
            if (!why) {
                return Step::pass();
            }
            return ctx.step() < 10 ? Step::next() : Step::fail(*why);
        }

        // ------------------------------------------------------------------------------------------- R14/misc-render-pure

        struct FadeCase
        {
            float distance;
            float lastDistance;
            float start;
            float end;
        };

        /**
         * ProcessFadingLODFeature's six-argument form against the computation its body makes and against the
         * tested four-argument form for the same distance.
         */
        std::optional<std::string> fadeCases(Context& ctx)
        {
            constexpr std::array<FadeCase, 6> cases{
                { { 50, 50, 100, 200 }, { 150, 150, 100, 200 }, { 150, 250, 100, 200 }, { 250, 150, 100, 200 }, { 250, 250, 100, 200 }, { 175, 300, 100, 200 } }
            };
            for (const auto& c : cases) {
                float fade = -7.0F;
                std::int32_t crossed = 123;
                const bool result = RE::BSShaderProperty::ProcessFadingLODFeature(c.distance, c.lastDistance, c.start, c.end, fade, crossed);
                bool wantResult = true;
                float wantFade = -7.0F;
                std::int32_t wantCrossed = 123;
                if (c.distance > c.end) {
                    wantResult = false;
                    wantCrossed = c.lastDistance > c.end ? 123 : INT_MAX;
                } else if (c.distance > c.start) {
                    wantFade = std::clamp((c.distance - c.end) / (c.start - c.end), 0.0F, 1.0F);
                    wantCrossed = c.lastDistance > c.end ? INT_MAX : 123;
                } else {
                    wantFade = 1.0F;
                }
                float four = -7.0F;
                const bool fourResult = RE::BSShaderProperty::ProcessFadingLODFeature(c.distance, c.start, c.end, four);
                const auto label = std::format("({}, {}, {}, {})", c.distance, c.lastDistance, c.start, c.end);
                ctx.note("fade " + label, std::format("{} fade {} crossed {}; four-argument {} fade {}", result, fade, crossed, fourResult, four));
                if (result != wantResult || !closeTo(fade, wantFade) || crossed != wantCrossed) {
                    return "ProcessFadingLODFeature(6) " + label + " isn't the body's computation";
                }
                if (result != fourResult || (result && !closeTo(fade, four))) {
                    return "ProcessFadingLODFeature(6) " + label + " doesn't agree with the four-argument form";
                }
            }
            return std::nullopt;
        }

        /**
         * RenderPassArray::AddHead and MoveHeadToOtherArray on lists of the probe's own pass buffers, linked through the
         * pass's next pointer (+0x38, VR +0x40: the engine's insert-after, OG 1361347 / VR 0x28905A0).
         */
        std::optional<std::string> passLists(Context& ctx)
        {
            alignas(16) std::array<std::byte, 0x80> a{};
            alignas(16) std::array<std::byte, 0x80> b{};
            const std::size_t link = REL::Module::IsVR() ? 0x40 : 0x38;
            const auto next = [&](std::array<std::byte, 0x80>& a_pass) {
                return *reinterpret_cast<void**>(a_pass.data() + link);
            };
            auto* passA = reinterpret_cast<RE::BSRenderPass*>(a.data());
            auto* passB = reinterpret_cast<RE::BSRenderPass*>(b.data());
            RE::BSShaderProperty::RenderPassArray list;
            RE::BSShaderProperty::RenderPassArray other;
            list.AddHead(passB);
            list.AddHead(passA);
            const bool added = list.passList == passA && next(a) == passB && next(b) == nullptr;
            auto* moved = list.MoveHeadToOtherArray(&other);
            const bool movedOk = moved == passA && list.passList == passB && other.passList == passA && next(a) == nullptr;
            ctx.note("pass lists", std::format("AddHead {}, MoveHeadToOtherArray {}", added ? "as expected" : "not", movedOk ? "as expected" : "not"));
            if (!added) {
                return "AddHead didn't put the pass at the head with the old head after it";
            }
            if (!movedOk) {
                return "MoveHeadToOtherArray didn't move the head pass to the other list and return it";
            }
            return std::nullopt;
        }

        /**
         * BSTempEffectGeometryDecal's vtable holds SkinningCS (OG 1104765, NG/AE 2212076, VR 0x71EF80) in the slot its
         * wrapper calls: 3A, VR 3C.
         */
        std::optional<std::string> skinningSlot(Context& ctx)
        {
            const REL::Relocation<std::uintptr_t*> vtable{ RE::VTABLE::BSTempEffectGeometryDecal[0] };
            const std::size_t slot = REL::Module::IsVR() ? 0x3C : 0x3A;
            const auto found = vtable.get()[slot];
            const auto want = addressOf(REL::VariantID(1104765, 2212076, 0x71EF80));
            ctx.note("SkinningCS", std::format("slot {:#x}: {:#x}, the ID's {:#x}", slot, found - REL::Module::get().base(), want - REL::Module::get().base()));
            return found == want ? std::nullopt : std::optional<std::string>("BSTempEffectGeometryDecal's vtable doesn't hold SkinningCS in the wrapper's slot");
        }

        Step pureStep(Context& ctx)
        {
            const auto why = firstOf({ fadeCases(ctx), passLists(ctx), skinningSlot(ctx) });
            return why ? Step::fail(*why) : Step::pass();
        }

        // ------------------------------------------------------------------------------------------- R14/misc-render-fade-node

        constexpr std::uint64_t FADE_FLAG = 1ULL << 14;
        constexpr std::uint64_t MOVING_SOUND = 1ULL << 49;

        /**
         * AddMovingSoundCallback on nodes of the probe's: a fade node with bit 14 gets bit 49, one without and a plain
         * node with bit 14 keep their flags, null is let alone. SetMotionBlurRecurse changes no flag of a tree.
         */
        std::optional<std::string> fadeNodeCalls(Context& ctx)
        {
            RE::NiPointer<RE::BSFadeNode> marked{ RE::BSFadeNode::Create() };
            RE::NiPointer<RE::BSFadeNode> unmarked{ RE::BSFadeNode::Create() };
            RE::NiPointer<RE::NiNode> plain{ RE::NiNode::Create() };
            if (!marked || !unmarked || !plain) {
                return "the probe's nodes weren't made";
            }
            ctx.note("made", std::format("fade node flags {:#x}", marked->GetFlags()));
            marked->flags.flags = (marked->flags.flags | FADE_FLAG) & ~MOVING_SOUND;
            unmarked->flags.flags &= ~(FADE_FLAG | MOVING_SOUND);
            plain->flags.flags = (plain->flags.flags | FADE_FLAG) & ~MOVING_SOUND;
            const auto unmarkedBefore = unmarked->GetFlags();
            const auto plainBefore = plain->GetFlags();
            RE::BSFadeNode::AddMovingSoundCallback(marked.get());
            RE::BSFadeNode::AddMovingSoundCallback(unmarked.get());
            RE::BSFadeNode::AddMovingSoundCallback(plain.get());
            RE::BSFadeNode::AddMovingSoundCallback(nullptr);
            ctx.note("AddMovingSoundCallback", std::format("marked {:#x}, unmarked {:#x}, plain node {:#x}", marked->GetFlags(), unmarked->GetFlags(), plain->GetFlags()));
            if ((marked->GetFlags() & MOVING_SOUND) == 0) {
                return "AddMovingSoundCallback didn't give a fade node with bit 14 bit 49";
            }
            if (unmarked->GetFlags() != unmarkedBefore || plain->GetFlags() != plainBefore) {
                return "AddMovingSoundCallback changed a fade node without bit 14 or a plain node";
            }

            marked->AttachChild(plain.get(), true);
            const auto parentFlags = marked->GetFlags();
            const auto childFlags = plain->GetFlags();
            RE::BSShaderProperty::SetMotionBlurRecurse(marked.get(), true);
            RE::BSShaderProperty::SetMotionBlurRecurse(marked.get(), false);
            RE::BSShaderProperty::SetMotionBlurRecurse(nullptr, true);
            const bool same = marked->GetFlags() == parentFlags && plain->GetFlags() == childFlags;
            marked->DetachChild(plain.get());
            if (!same) {
                return "SetMotionBlurRecurse changed a flag of the probe's tree";
            }
            return std::nullopt;
        }

        /**
         * The fade distance global SetupSettings sets to fMeshLODLevel1FadeDist times fMeshLODFadeScalar (OG 430363 and
         * two more, NG/AE 2712408): followed through a doubled scalar and back. VR has no SetupSettings.
         */
        std::optional<std::string> setupSettings(Context& ctx)
        {
            if (REL::Module::IsVR()) {
                ctx.note("SetupSettings", "VR has none: not called");
                return std::nullopt;
            }
            auto* level1 = RE::GetINISetting("fMeshLODLevel1FadeDist:Display");
            auto* scalar = RE::GetINISetting("fMeshLODFadeScalar:Display");
            if (!level1 || !scalar) {
                return "the fMeshLOD settings weren't found";
            }
            const REL::Relocation<float*> distance{ REL::RelocationID(430363, 2712408, 0) };
            const float scale = scalar->GetFloat();
            const float base = level1->GetFloat();
            RE::BSFadeNode::SetupSettings();
            const float first = *distance;
            scalar->SetFloat(scale * 2.0F);
            RE::BSFadeNode::SetupSettings();
            const float doubled = *distance;
            scalar->SetFloat(scale);
            RE::BSFadeNode::SetupSettings();
            const float restored = *distance;
            ctx.note("SetupSettings", std::format("level 1 {} x scalar {}: {}, doubled {}, restored {}", base, scale, first, doubled, restored));
            const auto close = [](const float a_value, const float a_want) {
                return std::fabs(a_value - a_want) <= 1e-4F * (std::max)(1.0F, std::fabs(a_want));
            };
            if (!close(first, base * scale) || !close(doubled, base * scale * 2.0F) || !close(restored, base * scale)) {
                return "SetupSettings didn't set the level 1 fade distance to the setting times the scalar";
            }
            return std::nullopt;
        }

        Step fadeNodeStep(Context& ctx)
        {
            const auto why = firstOf({ fadeNodeCalls(ctx), setupSettings(ctx) });
            return why ? Step::fail(*why) : Step::pass();
        }

        // ------------------------------------------------------------------------------------------- R14/misc-render-line-shapes

        /**
         * A dynamic line shape's renderer data past TriShape's 0x20 bytes (CreateDynamicLineShape, VR 0x1D8FA90): the
         * frame offset (-1 until Map), the dynamic size and the ring index (-1 until Map).
         */
        struct DynamicLineView
        {
            RE::BSGraphics::TriShape shape; // 00
            std::uint32_t offset; // 20
            std::uint32_t dynamicSize; // 24
            std::uint32_t ring; // 28
        };

        static_assert(offsetof(DynamicLineView, ring) == 0x28);

        D3D11_BUFFER_DESC bufferDesc(REX::W32::ID3D11Buffer* a_buffer)
        {
            D3D11_BUFFER_DESC desc{};
            if (a_buffer) {
                reinterpret_cast<ID3D11Buffer*>(a_buffer)->GetDesc(&desc);
            }
            return desc;
        }

        /**
         * One read of a Buffer record: the engine publishes it with a null D3D11 buffer and a worker fills it after the
         * queued upload (VR 0x1DD2C50 sets the event), so every field the check uses comes from this one read.
         */
        struct BufferView
        {
            bool present = false;
            REX::W32::ID3D11Buffer* buffer = nullptr;
            std::uint32_t dataSize = 0;
            std::uint32_t dataOffset = 0;
            D3D11_BUFFER_DESC desc{};
        };

        BufferView viewOf(const RE::BSGraphics::Buffer* a_buffer)
        {
            BufferView view;
            if (a_buffer) {
                view.present = true;
                view.buffer = reinterpret_cast<REX::W32::ID3D11Buffer* const volatile&>(a_buffer->buffer);
                view.dataSize = reinterpret_cast<const volatile std::uint32_t&>(a_buffer->dataSize);
                view.dataOffset = reinterpret_cast<const volatile std::uint32_t&>(a_buffer->dataOffset);
                view.desc = bufferDesc(view.buffer);
            }
            return view;
        }

        /**
         * Where a viewed buffer stands, for the notes: its data's size, and its D3D11 buffer once uploaded.
         */
        std::string describe(const BufferView& a_view)
        {
            if (!a_view.present) {
                return "none";
            }
            if (!a_view.buffer) {
                return std::format("{} bytes (not uploaded yet)", a_view.dataSize);
            }
            return std::format("{} bytes (at {:#x} of a D3D11 buffer of {}, bind {:#x})", a_view.dataSize, a_view.dataOffset, a_view.desc.ByteWidth, a_view.desc.BindFlags);
        }

        /**
         * The buffers of one shape against what it was given. The engine copies the data into Buffer records of its own
         * (dataSize rounded up to 4 bytes) and uploads them later on a worker into a shared D3D11 buffer (VR 0x1DD2C50),
         * so the D3D11 buffer's size is the heap's: the records' sizes are judged, and the bind flags of a record already
         * uploaded. With the engine's split vertex streams on (VR 0x1D8FE20), the shape keeps a vertex's bytes past the first 8.
         */
        std::optional<std::string> checkShape(Context& ctx, const char* a_what, const RE::BSGraphics::TriShape* a_shape, const std::uint64_t a_desc, const std::uint32_t a_size,
            const std::uint32_t a_vertices, const std::uint32_t a_indices)
        {
            if (!a_shape) {
                return std::string(a_what) + " gave nothing";
            }
            const auto vertices = viewOf(a_shape->vertexBuffer);
            const auto indices = viewOf(a_shape->indexBuffer);
            const auto rounded = [](const std::uint32_t a_bytes) {
                return (a_bytes + 3) & ~3u;
            };
            const std::uint32_t split = (static_cast<std::uint32_t>(a_desc & 0xF) * 4 - 8) * a_vertices;
            ctx.note(a_what,
                std::format("desc {:#x}, references {}, vertex buffer {}, index buffer {}", a_shape->vertexDesc.desc, a_shape->uiRefCount, describe(vertices), describe(indices)));
            if (a_shape->vertexDesc.desc != a_desc || a_shape->uiRefCount != 1) {
                return std::string(a_what) + ": the shape's descriptor or reference count isn't what it was given";
            }
            if (!vertices.present || (vertices.dataSize != rounded(a_size) && vertices.dataSize != rounded(split)) ||
                (vertices.buffer && (vertices.desc.BindFlags & D3D11_BIND_VERTEX_BUFFER) == 0)) {
                return std::string(a_what) + ": no vertex buffer of the vertex data's size";
            }
            if (!indices.present || indices.dataSize != rounded(a_indices * 2) || (indices.buffer && (indices.desc.BindFlags & D3D11_BIND_INDEX_BUFFER) == 0)) {
                return std::string(a_what) + ": no index buffer of the indices' size";
            }
            if ((vertices.buffer && vertices.desc.ByteWidth < vertices.dataOffset + vertices.dataSize) ||
                (indices.buffer && indices.desc.ByteWidth < indices.dataOffset + indices.dataSize)) {
                return std::string(a_what) + ": a buffer's data isn't inside its D3D11 buffer";
            }
            return std::nullopt;
        }

        std::optional<std::string> lineShapesJob(Context& ctx, const f4cf::render::DrawFrame&)
        {
            auto* renderer = Renderer::GetSingleton();
            // stride 16 (the descriptor's low nibble, dwords) and dynamic stride 16 (its second nibble)
            constexpr std::uint64_t DESC = 0x44;
            constexpr std::uint32_t VERTICES = 2;
            std::array<float, 8> data{ 1, 2, 3, 1, 4, 5, 6, 1 };
            std::array<std::uint16_t, 2> indices{ 0, 1 };
            const auto size = static_cast<std::uint32_t>(sizeof(data));
            auto* line = reinterpret_cast<RE::BSGraphics::TriShape*>(renderer->CreateLineShape(data.data(), size, DESC, VERTICES, indices.data(), 2));
            auto* dynamic = reinterpret_cast<DynamicLineView*>(renderer->CreateDynamicLineShape(data.data(), size, DESC, VERTICES, indices.data(), 2));
            auto why = firstOf({ checkShape(ctx, "CreateLineShape", line, DESC, size, VERTICES, 2),
                checkShape(ctx, "CreateDynamicLineShape", dynamic ? &dynamic->shape : nullptr, DESC, size, VERTICES, 2) });
            if (!why && dynamic) {
                ctx.note("dynamic", std::format("offset {:#x}, dynamic size {}, ring {:#x}", dynamic->offset, dynamic->dynamicSize, dynamic->ring));
                if (dynamic->offset != 0xFFFFFFFFu || dynamic->dynamicSize != 16 * VERTICES || dynamic->ring != 0xFFFFFFFFu) {
                    why = "CreateDynamicLineShape's frame offset, dynamic size or ring isn't -1, the dynamic stride times the vertices, -1";
                }
            }
            // the buffers go; the shapes' 0x20 / 0x30 bytes stay in their pools (no binding frees them)
            for (auto* shape : { line, dynamic ? &dynamic->shape : nullptr }) {
                if (shape) {
                    renderer->DecRef(shape->vertexBuffer);
                    renderer->DecRef(shape->indexBuffer);
                }
            }
            return why;
        }

        Step lineShapesStep(Context& ctx)
        {
            return re::runInDrawPass(ctx, [&ctx](const f4cf::render::DrawFrame& a_frame) {
                return lineShapesJob(ctx, a_frame);
            });
        }

        // ------------------------------------------------------------------------------------------- R14/misc-render-init

        re::WatchSpec initSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(564405, 2276814, 0x1D8C140) };
            return { .binding = "BSGraphics::Renderer::Init", .function = at.address(), .prologues = { "405556574154", "4C894C2420", "4C894C2420", "405556574154" } };
        }

        /**
         * Renderer::Init ran once from the engine's start, on the game's renderer with its three start-up structs.
         */
        Step initStep(Context& ctx)
        {
            const auto spec = initSpec();
            auto& watch = re::installWatch(spec, true);
            const auto why = judge(ctx, spec, watch, [](const re::WatchCall& a_call) -> std::optional<std::string> {
                if (a_call.args[0] != reinterpret_cast<std::uint64_t>(Renderer::GetSingleton())) {
                    return "not called on the renderer";
                }
                return a_call.args[1] && a_call.args[2] && a_call.args[3] ? std::nullopt : std::optional<std::string>("a start-up struct is null");
            });
            if (!why && watch.calls() != 1) {
                return Step::fail(std::format("Renderer::Init ran {} times", watch.calls()));
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ------------------------------------------------------------------------------------------- R14/misc-render-streaming

        /**
         * What the after-checks of one streaming watch found, from plugin load on (loader threads among them).
         */
        struct Checked
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uint32_t> bad{ 0 };
            std::mutex lock;
            std::string first;

            void add(const std::optional<std::string>& a_why)
            {
                calls.fetch_add(1);
                if (a_why) {
                    if (bad.fetch_add(1) == 0) {
                        std::scoped_lock guard{ lock };
                        first = *a_why;
                    }
                }
            }
        };

        enum Streaming : std::size_t
        {
            kCreate,
            kArraySlice,
            kStreamData,
            kLoadUpgrade,
            kReadSlice,
            kStreamingCount
        };

        std::array<Checked, kStreamingCount>& checked()
        {
            static std::array<Checked, kStreamingCount> all;
            return all;
        }

        std::vector<re::WatchSpec> streamingSpecs()
        {
            static const REL::Relocation<std::uintptr_t> create{ REL::RelocationID(917602, 2276914) };
            static const REL::Relocation<std::uintptr_t> slice{ REL::RelocationID(165734, 2276937) };
            static const REL::Relocation<std::uintptr_t> data{ REL::RelocationID(279232, 2277265) };
            static const REL::Relocation<std::uintptr_t> upgrade{ REL::RelocationID(23557, 2277271) };
            static const REL::Relocation<std::uintptr_t> read{ REL::VariantID(9669, 2277272, 0x1DBFCE0) };
            // LoadUpgradeTextureDataFromStream begins with a relative je on og and VR: watched on ng and ae only
            return {
                { .binding = "Renderer::CreateStreamingTexture", .function = create.address(), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                { .binding = "Renderer::CreateStreamingTextureArraySlice", .function = slice.address(), .prologues = { "48895C2408", "4056574156", "4056574156", "48895C2408" } },
                { .binding = "Renderer::CreateTextureStreamData", .function = data.address(), .prologues = { "44894C2420", "44894C2420", "44894C2420", "44894C2420" } },
                { .binding = "Renderer::LoadUpgradeTextureDataFromStream", .function = upgrade.address(), .prologues = { "", "4C8BDC49897B20", "4C8BDC49897B20", "" } },
                { .binding = "Renderer::ReadStreamingTextureDataToArraySlice",
                    .function = read.address(),
                    .prologues = { "488BC448895810", "488BC44156", "488BC44156", "488BC448895810" } },
            };
        }

        std::uint16_t word(const std::uint64_t a_base, const std::size_t a_offset)
        {
            return *reinterpret_cast<const std::uint16_t*>(a_base + a_offset);
        }

        std::uint8_t byteAt(const std::uint64_t a_base, const std::size_t a_offset)
        {
            return *reinterpret_cast<const std::uint8_t*>(a_base + a_offset);
        }

        /**
         * The read description the streamer fills holds the chunk count and data file index of the texture's description
         * at +0x10 and +0x12 (VR 0x1DC1828, 1.11.x 2277293), read here through TextureDescHeader's Get functions
         * (1.11.x widens the index to 2 bytes and moves the count).
         */
        std::optional<std::string> readDescOf(const std::uint64_t a_desc, const std::uint64_t a_read)
        {
            if (!a_desc || !a_read) {
                return "no description or read description";
            }
            const auto& header = *reinterpret_cast<const RE::BSTextureStreamer::TextureDescHeader*>(a_desc);
            if (word(a_read, 0x10) != header.GetChunkCount() || word(a_read, 0x12) != header.GetDataFileIndex()) {
                return std::format("the read description's counts {} / {} aren't the description's {} / {}",
                    word(a_read, 0x10),
                    word(a_read, 0x12),
                    header.GetChunkCount(),
                    header.GetDataFileIndex());
            }
            return std::nullopt;
        }

        void installStreaming()
        {
            const auto specs = streamingSpecs();
            installAtLoad(specs);
            re::installWatch(specs[kCreate], true).setAfter([](const re::WatchCall& a_call) {
                auto why = readDescOf(a_call.args[1], a_call.args[4]);
                if (!why && a_call.result) {
                    const auto* texture = reinterpret_cast<const RE::BSGraphics::Texture*>(a_call.result);
                    const auto* header = &reinterpret_cast<const RE::BSTextureStreamer::NativeDesc<RE::BSGraphics::TextureHeader>*>(a_call.args[1])->GetInfo();
                    if (texture->header.width != header->width || texture->header.height != header->height) {
                        why = "the texture's size isn't its description's header's";
                    }
                }
                checked()[kCreate].add(why);
            });
            re::installWatch(specs[kArraySlice], true).setAfter([](const re::WatchCall& a_call) {
                auto why = readDescOf(a_call.args[2], a_call.args[3]);
                if (!why && (a_call.result & 0xFF) != 1) {
                    why = "it didn't return true";
                }
                checked()[kArraySlice].add(why);
            });
            re::installWatch(specs[kStreamData], true).setAfter([](const re::WatchCall& a_call) {
                std::optional<std::string> why;
                if (!a_call.result) {
                    why = "no stream data";
                } else {
                    // the file index and chunk count: bytes at 4 and 5, but on 1.11.x a 2-byte index at 4 and the count
                    // at 6 (1.11.x 2277265)
                    const bool ae = REL::Module::IsAE();
                    const std::uint32_t count = *reinterpret_cast<const std::uint32_t*>(a_call.result);
                    const std::uint32_t file = ae ? word(a_call.result, 4) : byteAt(a_call.result, 4);
                    const std::uint32_t chunks = byteAt(a_call.result, ae ? 6 : 5);
                    const std::uint64_t wantFile = a_call.args[4] & (ae ? 0xFFFF : 0xFF);
                    if (count != 1 || file != wantFile || chunks != (a_call.args[3] & 0xFF)) {
                        why = std::format("the stream data's count, file index and chunks {} / {} / {} aren't 1 and the arguments {} / {}",
                            count,
                            file,
                            chunks,
                            wantFile,
                            a_call.args[3] & 0xFF);
                    }
                }
                checked()[kStreamData].add(why);
            });
            re::installWatch(specs[kLoadUpgrade], true).setAfter([](const re::WatchCall& a_call) {
                std::optional<std::string> why;
                if (a_call.args[0] != reinterpret_cast<std::uint64_t>(Renderer::GetSingleton()) || !a_call.args[1]) {
                    why = "not on the renderer with a texture";
                } else if (a_call.args[2] && className(reinterpret_cast<const void*>(a_call.args[2])).find("Stream") == std::string::npos) {
                    why = "the stream argument is a " + className(reinterpret_cast<const void*>(a_call.args[2]));
                }
                checked()[kLoadUpgrade].add(why);
            });
            re::installWatch(specs[kReadSlice], true).setAfter([](const re::WatchCall& a_call) {
                const bool ok = a_call.args[0] == reinterpret_cast<std::uint64_t>(Renderer::GetSingleton()) && a_call.args[1] && a_call.args[2];
                checked()[kReadSlice].add(ok ? std::nullopt : std::optional<std::string>("not on the renderer with a texture and a stream"));
            });
        }

        /**
         * Each streaming watch's after-checks since plugin load: a binding the engine didn't call is noted, not judged.
         */
        Step streamingStep(Context& ctx)
        {
            const auto specs = streamingSpecs();
            const auto watches = installAll(ctx, specs, true);
            for (std::size_t i = 0; i < specs.size(); ++i) {
                auto& seen = checked()[i];
                const auto name = std::string(specs[i].binding);
                if (!watches[i]->written()) {
                    continue;
                }
                ctx.note(name, std::format("{} calls, {} checked, {} wrong", watches[i]->calls(), seen.calls.load(), seen.bad.load()));
                if (seen.bad.load() != 0) {
                    std::scoped_lock guard{ seen.lock };
                    return Step::fail(name + ": " + seen.first);
                }
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("R14", "misc-render-empty-steps", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 20,
            .description = "The empty console steps (RenderTargetManager's four, CheckCurrentThread, Renderer's FinishStreamingTexture(Upgrade) and "
                           "RemoveTextureArraySlice) are `ret 0` at their IDs and leave the manager and a texture of the probe's alone; "
                           "GetTextureMaxDegradeLevel is 3; TextureUpgrade sets byte 0x3E and its out reference" },
        emptyStepsStep);

    REBENCH_PROBE("R14", "misc-render-pure", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "ProcessFadingLODFeature(6) against its computation and the tested four-argument form; RenderPassArray::AddHead / "
                           "MoveHeadToOtherArray on the probe's pass buffers; SkinningCS in BSTempEffectGeometryDecal's vtable at the wrapper's slot" },
        pureStep);

    REBENCH_PROBE("R14", "misc-render-fade-node", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "On nodes of the probe's: AddMovingSoundCallback sets bit 49 only on a fade node with bit 14, SetMotionBlurRecurse "
                           "changes no flag; SetupSettings (flat) sets the level 1 fade distance to its setting times fMeshLODFadeScalar, doubled with it" },
        fadeNodeStep);

    REBENCH_PROBE("R14", "misc-render-line-shapes", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "In the frame's draw pass: CreateLineShape and CreateDynamicLineShape make renderer data with the descriptor, one "
                           "reference, a vertex buffer of the data's size and an index buffer of the indices' (D3D11 GetDesc); the dynamic one's size and -1s" },
        lineShapesStep);

    REBENCH_PROBE("R14", "misc-render-init", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "Renderer::Init, recorded from plugin load: called once from the engine's start, on the renderer, with three start-up structs",
            .atLoad =
                [] {
                    installAtLoad({ initSpec() });
                } },
        initStep);

    REBENCH_PROBE("R14", "misc-render-streaming", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "The texture streamer's CreateStreamingTexture, CreateStreamingTextureArraySlice, CreateTextureStreamData, "
                           "LoadUpgradeTextureDataFromStream (ng, ae) and ReadStreamingTextureDataToArraySlice at the engine's calls from plugin load: "
                           "descriptions, read descriptions, stream data and the renderer as their bodies use them",
            .atLoad = installStreaming },
        streamingStep);
}

// ==============================================================================================================
// part B: memory and threads
// ==============================================================================================================

// r14 misc part B: the memory and thread bindings on objects of the probe's own (a ScrapHeap, a page region of a live
// MemoryHeap's, a BSReadWriteLock, a thread, a NiFixedAllocator chunk, a Scaleform string's data), each judged by the
// heap's or Windows' own account (VirtualQuery, the heap's counters, GetExitCodeThread, the Scaleform heap's lookup).

#include <Windows.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::r14_misc_b
{
    namespace
    {
        using d_common::className;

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
         * The module a function's first instruction jumps into (a memory-manager patch's: Buffout 4, Addictol), following
         * up to three more jumps through unowned memory; empty when it doesn't leave the game's code.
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
         * The state of the page at a_address, by VirtualQuery: MEM_COMMIT, MEM_RESERVE or MEM_FREE.
         */
        DWORD pageState(const void* a_address)
        {
            MEMORY_BASIC_INFORMATION info{};
            return VirtualQuery(a_address, &info, sizeof(info)) ? info.State : 0;
        }

        // ---- R14/misc-mem-scrap-heap

        RE::ScrapHeap::Block* blockOf(void* a_memory)
        {
            return reinterpret_cast<RE::ScrapHeap::Block*>(static_cast<std::byte*>(a_memory) - sizeof(RE::ScrapHeap::Block));
        }

        /**
         * On a ScrapHeap of the probe's own: GetSuccessor against the blocks Allocate gave; RemoveFreeBlock and
         * InsertFreeBlock against the heap's free-block count and against Allocate finding the block again; the keep
         * pages pair against the request count Clean reads; SetMaxMemory leaves the heap as it was.
         */
        Step scrapHeapStep(Context& ctx)
        {
            static const REL::Relocation<std::uintptr_t> ctor{ REL::RelocationID(48809, 2267981) };
            if (const auto jump = jumpTarget(ctor.address()); !jump.empty()) {
                if (_stricmp(jump.c_str(), "Buffout4.dll") != 0 && _stricmp(jump.c_str(), "Addictol.dll") != 0) {
                    return Step::fail("ScrapHeap's constructor jumps into " + jump + ", not a known memory-manager patch");
                }
                return Step::skip(jump + "'s memory-manager patch replaces ScrapHeap here: a session with that patch off checks the game's code");
            }
            auto* heap = static_cast<RE::ScrapHeap*>(::operator new(sizeof(RE::ScrapHeap)));
            std::memset(static_cast<void*>(heap), 0, sizeof(RE::ScrapHeap));
            new (heap) RE::ScrapHeap(1u << 20, 1u << 16);
            std::vector<std::string> wrong;
            std::array<void*, 4> blocks{};
            for (auto& block : blocks) {
                block = heap->Allocate(0x40, 0x10);
            }
            if (std::ranges::any_of(blocks, [](void* a_block) {
                    return a_block == nullptr;
                })) {
                heap->~ScrapHeap();
                ::operator delete(heap);
                return Step::fail("set up: the probe's ScrapHeap gave no block");
            }
            // GetSuccessor: the next block Allocate gave, and none after the heap's last block
            if (heap->GetSuccessor(blockOf(blocks[0])) != blockOf(blocks[1]) || heap->GetSuccessor(blockOf(blocks[1])) != blockOf(blocks[2])) {
                wrong.emplace_back("GetSuccessor of a block isn't the block Allocate gave after it");
            }
            if (heap->GetSuccessor(heap->lastBlock) != nullptr) {
                wrong.emplace_back("GetSuccessor of the heap's last block isn't null");
            }
            // the free tree: Deallocate counts the block, RemoveFreeBlock uncounts it, InsertFreeBlock counts it again
            const auto freeAtStart = heap->totalFreeBlocks;
            heap->Deallocate(blocks[1]);
            const auto freeAfterDeallocate = heap->totalFreeBlocks;
            auto* freed = reinterpret_cast<RE::ScrapHeap::FreeBlock*>(blockOf(blocks[1]));
            heap->RemoveFreeBlock(freed);
            const auto freeAfterRemove = heap->totalFreeBlocks;
            heap->InsertFreeBlock(freed);
            const auto freeAfterInsert = heap->totalFreeBlocks;
            void* again = heap->Allocate(0x40, 0x10);
            ctx.note("free blocks",
                std::format("{} at start, {} after Deallocate, {} after RemoveFreeBlock, {} after InsertFreeBlock; the next 0x40 block {}",
                    freeAtStart,
                    freeAfterDeallocate,
                    freeAfterRemove,
                    freeAfterInsert,
                    again == blocks[1] ? "is the freed one" : "is another"));
            if (freeAfterDeallocate != freeAtStart + 1 || freeAfterRemove != freeAtStart || freeAfterInsert != freeAtStart + 1) {
                wrong.emplace_back("RemoveFreeBlock / InsertFreeBlock didn't move the heap's free-block count by one each");
            }
            // which free block the next Allocate takes is the heap's choice (the top block's remainder is free as well): noted above
            // the keep-pages requests Clean reads
            const auto requests = heap->keepPagesRequest;
            heap->SetKeepPages();
            const auto kept = heap->keepPagesRequest;
            heap->ClearKeepPages();
            const auto cleared = heap->keepPagesRequest;
            ctx.note("keep pages", std::format("{} -> {} -> {}", requests, kept, cleared));
            if (kept != requests + 1 || cleared != requests) {
                wrong.emplace_back("SetKeepPages / ClearKeepPages didn't count one request up and down");
            }
            // SetMaxMemory: an empty function
            std::array<std::byte, sizeof(RE::ScrapHeap)> before{};
            std::memcpy(before.data(), heap, before.size());
            heap->SetMaxMemory(0x1000);
            if (std::memcmp(before.data(), heap, before.size()) != 0) {
                wrong.emplace_back("SetMaxMemory changed the heap");
            }
            heap->~ScrapHeap();
            ::operator delete(heap);
            if (!wrong.empty()) {
                std::string text;
                for (const auto& line : wrong) {
                    text += (text.empty() ? "" : "; ") + line;
                }
                return Step::fail(text);
            }
            return Step::pass();
        }

        // ---- R14/misc-mem-heap-pages

        /**
         * A heap of the manager's whose class by RTTI is MemoryHeap, or null.
         */
        RE::MemoryHeap* liveMemoryHeap()
        {
            auto& manager = RE::MemoryManager::GetSingleton();
            if (!manager.heaps) {
                return nullptr;
            }
            for (std::uint16_t i = 0; i < manager.numHeaps; ++i) {
                if (auto* heap = manager.heaps[i]; heap && className(heap) == "MemoryHeap") {
                    return static_cast<RE::MemoryHeap*>(heap);
                }
            }
            return nullptr;
        }

        /**
         * MemoryHeap's page slots on a region of the probe's own, judged by VirtualQuery: DoHeapAllocation reserves and
         * commits, CreateMorePages commits, CleanExtraPages and DecommitPages decommit (DecommitPages marks its block),
         * Unk_10 releases. The live heap only lends its page size; none of the slots touches the heap's own space.
         */
        Step heapPagesStep(Context& ctx)
        {
            auto* heap = liveMemoryHeap();
            if (!heap) {
                return Step::skip("the memory manager has no heap of class MemoryHeap (a memory-manager patch replaces the heaps)");
            }
            const std::size_t page = heap->GetPageSize();
            ctx.note("heap", std::format("{} ({}), page size {:#x}", heap->GetName() ? heap->GetName() : "?", className(heap), page));
            if (page == 0 || (page & (page - 1)) != 0 || page > 0x10000) {
                return Step::fail(std::format("the heap's page size {:#x} isn't a power of two up to 64 KB", page));
            }
            auto* base = static_cast<std::byte*>(heap->DoHeapAllocation(page * 8, page));
            if (!base) {
                return Step::fail("DoHeapAllocation reserved nothing");
            }
            std::vector<std::string> wrong;
            const auto expect = [&](const std::size_t a_page, const DWORD a_state, const char* a_after) {
                if (pageState(base + a_page * page) != a_state) {
                    wrong.emplace_back(std::format("page {} isn't {} after {}", a_page, a_state == MEM_COMMIT ? "committed" : "reserved", a_after));
                }
            };
            expect(0, MEM_COMMIT, "DoHeapAllocation");
            expect(1, MEM_RESERVE, "DoHeapAllocation");
            const auto more = heap->CreateMorePages(base, page, page * 3);
            expect(1, MEM_COMMIT, "CreateMorePages");
            expect(3, MEM_COMMIT, "CreateMorePages");
            expect(4, MEM_RESERVE, "CreateMorePages");
            const auto cleaned = heap->CleanExtraPages(base + page * 4, 0, page);
            expect(3, MEM_RESERVE, "CleanExtraPages");
            expect(2, MEM_COMMIT, "CleanExtraPages");
            // a free block of the probe's from the region's start through page 3: its whole pages 1 and 2 go
            auto* header = reinterpret_cast<std::uint64_t*>(base);
            *header = page * 3 - 0x20;
            heap->DecommitPages(base);
            // 1.10.163's and VR's DecommitPages mask the addresses with a 32-bit page mask (VR 0x1B9CE40: `lea r9d, [r8-1]; not r9d`): above
            // 4 GB the range it computes is wrong and nothing is decommitted. The pages are judged where its math holds.
            if ((REL::Module::IsVR() || !REL::Module::IsNG()) && reinterpret_cast<std::uintptr_t>(base) > 0xFFFFFFFF) {
                ctx.note("DecommitPages pages", std::format("not judged: VR's 32-bit page mask, the region is at {}", static_cast<void*>(base)));
            } else {
                expect(1, MEM_RESERVE, "DecommitPages");
                expect(2, MEM_RESERVE, "DecommitPages");
            }
            expect(0, MEM_COMMIT, "DecommitPages");
            const bool marked = (*header & (std::uint64_t{ 1 } << 61)) != 0;
            heap->Unk_10(base);
            const auto released = pageState(base);
            ctx.note("returns", std::format("CreateMorePages {:#x}, CleanExtraPages {:#x}, the block marked {}", more, cleaned, marked ? "yes" : "no"));
            if (more != page * 3 || cleaned != page) {
                wrong.emplace_back("CreateMorePages / CleanExtraPages didn't answer the bytes they changed");
            }
            if (!marked) {
                wrong.emplace_back("DecommitPages didn't mark its block decommitted");
            }
            if (released != MEM_FREE) {
                wrong.emplace_back("Unk_10 didn't release the region");
            }
            if (!wrong.empty()) {
                std::string text;
                for (const auto& line : wrong) {
                    text += (text.empty() ? "" : "; ") + line;
                }
                return Step::fail(text);
            }
            return Step::pass();
        }

        // ---- R14/misc-mem-manager

        /**
         * UpdateInitState on a manager place and a state of the probe's own that says "made" (2): nothing changes, as the
         * engine's own calls on every allocation see. CleanCompactingStore on the game thread keeps the store.
         */
        Step managerStep(Context& ctx)
        {
            alignas(RE::MemoryManager) std::array<std::byte, sizeof(RE::MemoryManager)> storage{};
            storage.fill(std::byte{ 0xCD });
            const auto copy = storage;
            std::uint32_t state = 2;
            RE::MemoryManager::UpdateInitState(reinterpret_cast<RE::MemoryManager*>(storage.data()), &state);
            if (state != 2 || storage != copy) {
                return Step::fail("UpdateInitState changed a manager that its state says is made");
            }
            auto& manager = RE::MemoryManager::GetSingleton();
            static const REL::Relocation<std::uintptr_t> clean{ REL::RelocationID(364987, 2267847) };
            if (const auto jump = jumpTarget(clean.address()); !jump.empty()) {
                ctx.note("CleanCompactingStore", "jumps into " + jump + ": not called");
                return Step::pass();
            }
            auto* store = manager.compactingStore;
            const auto storeClass = className(store);
            manager.CleanCompactingStore(false);
            ctx.note("compacting store", std::format("{} ({})", static_cast<void*>(store), storeClass));
            if (manager.compactingStore != store || (store && className(store) != storeClass)) {
                return Step::fail("CleanCompactingStore replaced or broke the manager's compacting store");
            }
            return Step::pass();
        }

        // ---- R14/misc-mem-rwlock

        std::uint32_t lockWord(const RE::BSReadWriteLock& a_lock, const std::size_t a_index)
        {
            return reinterpret_cast<const volatile std::uint32_t*>(&a_lock)[a_index];
        }

        /**
         * On a lock of the probe's own: LockForReadAndWrite counts 1 without a writer, StartWriteLock makes it the write
         * lock (0x80000001, this thread the writer), which CL's unlock_write releases and the engine's try_lock_write can
         * then take.
         */
        Step readWriteLockStep(Context& ctx)
        {
            RE::BSReadWriteLock lock;
            lock.LockForReadAndWrite();
            const auto readCount = lockWord(lock, 1);
            const bool readWriter = lock.IsWritingThread();
            lock.StartWriteLock();
            const auto writeCount = lockWord(lock, 1);
            const bool writer = lock.IsWritingThread();
            lock.LockForReadAndWrite();
            const auto reentered = lockWord(lock, 1);
            lock.unlock_write();
            lock.unlock_write();
            const auto released = lockWord(lock, 1);
            const bool taken = lock.try_lock_write();
            if (taken) {
                lock.unlock_write();
            }
            ctx.note("lock word",
                std::format("{:#x} after LockForReadAndWrite, {:#x} after StartWriteLock, {:#x} re-entered, {:#x} released", readCount, writeCount, reentered, released));
            if (readCount != 1 || readWriter) {
                return Step::fail("LockForReadAndWrite didn't count 1 without a writer");
            }
            if (writeCount != 0x80000001 || !writer) {
                return Step::fail("StartWriteLock didn't make it the write lock of this thread");
            }
            if (reentered != 0x80000002 || released != 0 || !taken) {
                return Step::fail("the write lock StartWriteLock made didn't re-enter and release as the engine's write lock does");
            }
            return Step::pass();
        }

        // ---- R14/misc-mem-thread

        /**
         * A BSThread of the probe's own: the class's 0x50 bytes and a vtable of two functions (the destructor is never
         * called; slot 1 is ThreadProc).
         */
        struct OwnThread
        {
            alignas(8) std::array<std::byte, sizeof(RE::BSThread)> object{};
            std::array<void*, 2> vtable{};
            std::atomic<std::uint32_t> ranOn{ 0 };
            std::uint32_t result = 0;
            bool exits = false;

            RE::BSThread* get()
            {
                return reinterpret_cast<RE::BSThread*>(object.data());
            }
        };

        OwnThread*& current()
        {
            static OwnThread* own = nullptr;
            return own;
        }

        void ownDestructor(RE::BSThread*)
        {}

        /**
         * The probe's ThreadProc: notes the thread it runs on, then ends it with Exit (where asked) or returns.
         */
        std::uint32_t ownThreadProc(RE::BSThread* a_thread)
        {
            auto* own = current();
            own->ranOn = GetCurrentThreadId();
            if (own->exits) {
                a_thread->Exit(own->result);
            }
            return own->result;
        }

        void makeThread(OwnThread& a_own)
        {
            a_own.vtable = { reinterpret_cast<void*>(&ownDestructor), reinterpret_cast<void*>(&ownThreadProc) };
            a_own.object.fill(std::byte{ 0 });
            *reinterpret_cast<void**>(a_own.object.data()) = a_own.vtable.data();
            InitializeCriticalSection(reinterpret_cast<LPCRITICAL_SECTION>(&a_own.get()->criticalSection));
        }

        /**
         * On threads of the probe's own: CallThreadProc runs ThreadProc and returns its result; Initialize starts a
         * thread (Windows' GetThreadId names it) whose ThreadProc ends it through Exit (GetExitCodeThread); a second
         * Initialize starts none; Close closes the handle; SetName and SetThreadProcessor change nothing.
         */
        Step threadStep(Context& ctx)
        {
            std::vector<std::string> wrong;
            // CallThreadProc sends BSThread's start and end events, and the end event's sinks free the calling thread's own
            // state (SDirectory2::ThreadCursor its archive cursor, leaving the TLS slot on it; Havok its thread memory): it
            // runs on a thread of the probe's own, never the game thread
            static OwnThread direct;
            makeThread(direct);
            direct.result = 0x1234;
            direct.exits = false;
            current() = &direct;
            std::uint32_t returned = 0;
            DWORD caller = 0;
            std::thread worker([&] {
                caller = GetCurrentThreadId();
                returned = direct.get()->CallThreadProc();
            });
            worker.join();
            if (returned != 0x1234 || direct.ranOn != caller) {
                wrong.emplace_back("CallThreadProc didn't run ThreadProc on the calling thread and return its result");
            }
            auto before = direct.object;
            direct.get()->SetName("REBenchProbe");
            direct.get()->SetThreadProcessor(1);
            if (before != direct.object) {
                wrong.emplace_back("SetName / SetThreadProcessor changed the thread");
            }
            DeleteCriticalSection(reinterpret_cast<LPCRITICAL_SECTION>(&direct.get()->criticalSection));

            static OwnThread started;
            makeThread(started);
            started.result = 0x5A5A;
            started.exits = true;
            current() = &started;
            auto* thread = started.get();
            const bool made = thread->Initialize(0x10000, "REBenchProbe");
            auto* handle = static_cast<HANDLE>(thread->threadHandle);
            DWORD exitCode = 0;
            const bool ended = handle && WaitForSingleObject(handle, 2000) == WAIT_OBJECT_0 && GetExitCodeThread(handle, &exitCode);
            const auto id = handle ? GetThreadId(handle) : 0;
            const bool again = thread->Initialize(0x10000, "REBenchProbe");
            ctx.note("thread",
                std::format("Initialize {}, id {} (Windows {}), parent {}, ran on {}, exit code {:#x}",
                    made,
                    thread->threadID,
                    id,
                    thread->parentID,
                    started.ranOn.load(),
                    exitCode));
            if (!made || !handle || thread->threadID != id || thread->parentID != GetCurrentThreadId() || !thread->threadIsActive) {
                wrong.emplace_back("Initialize didn't start a thread with its handle, its ID and this thread as the parent");
            }
            if (!ended || started.ranOn != id || exitCode != 0x5A5A) {
                wrong.emplace_back("the thread didn't run ThreadProc and end with Exit's code");
            }
            if (again) {
                wrong.emplace_back("a second Initialize started another thread");
            }
            thread->Close();
            if (thread->threadHandle || thread->threadIsActive) {
                wrong.emplace_back("Close left the handle or threadIsActive");
            }
            DeleteCriticalSection(reinterpret_cast<LPCRITICAL_SECTION>(&thread->criticalSection));
            current() = nullptr;
            if (!wrong.empty()) {
                std::string text;
                for (const auto& line : wrong) {
                    text += (text.empty() ? "" : "; ") + line;
                }
                return Step::fail(text);
            }
            return Step::pass();
        }

        // ---- R14/misc-mem-timer

        /**
         * UpdateGlobalTimeMultiplier moves the multiplier toward its target by max(2% of it, 0.02), computed here; with
         * both equal it changes nothing. The probe writes the target itself and puts both back in the same frame.
         */
        Step timerStep(Context& ctx)
        {
            static REL::Relocation<float*> multiplier{ REL::RelocationID(365546, 2666307) };
            static REL::Relocation<float*> target{ REL::RelocationID(1266509, 2666308) };
            const float start = *multiplier;
            const float aim = *target;
            if (!f4cf::common::fEqual(start, aim)) {
                return Step::skip(std::format("the game is moving the multiplier ({} toward {})", start, aim));
            }
            RE::BSTimer::UpdateGlobalTimeMultiplier();
            const float idle = *multiplier;
            *target = start * 0.5f;
            RE::BSTimer::UpdateGlobalTimeMultiplier();
            const float moved = *multiplier;
            *multiplier = start;
            *target = aim;
            const float step = (std::max)(start * 0.02f, 0.02f);
            const float want = (std::max)(start - step, start * 0.5f);
            ctx.note("multiplier", std::format("{} with the target equal: {}; toward {}: {} (computed {})", start, idle, start * 0.5f, moved, want));
            if (!f4cf::common::fEqual(idle, start)) {
                return Step::fail("UpdateGlobalTimeMultiplier changed the multiplier while it equals its target");
            }
            return f4cf::common::fEqual(moved, want) ? Step::pass() : Step::fail("UpdateGlobalTimeMultiplier didn't step the multiplier toward its target");
        }

        // ---- R14/misc-mem-ni-chunk

        /**
         * Chunk::Init's blocks: Gamebryo's fixed allocator gives a chunk all its blocks free, each free block's first
         * byte the index of the next. The block itself is the engine heap's (the heap that holds it, noted).
         */
        Step niChunkStep(Context& ctx)
        {
            RE::NiFixedAllocator::Chunk chunk{};
            chunk.blocksAvailable = 0xEE;
            chunk.firstAvailableBlock = 0xEE;
            chunk.Init(0x20, 4);
            if (!chunk.data) {
                return Step::fail("Chunk::Init allocated no blocks");
            }
            bool indices = true;
            for (std::uint8_t i = 0; i < 4; ++i) {
                indices = indices && chunk.data[i * 0x20] == i + 1;
            }
            std::memset(chunk.data, 0, 0x80);
            std::string holder = "no heap of the manager's";
            auto& manager = RE::MemoryManager::GetSingleton();
            for (std::uint16_t i = 0; manager.heaps && i < manager.numHeaps; ++i) {
                if (auto* heap = manager.heaps[i]; heap && heap->PointerInHeap(chunk.data)) {
                    holder = std::format("{} ({:#x} bytes)", heap->GetName() ? heap->GetName() : "?", heap->TotalSize(chunk.data));
                }
            }
            ctx.note("blocks", std::format("{:p}, held by {}; the 0x80 bytes are left to the heap", static_cast<void*>(chunk.data), holder));
            if (chunk.blocksAvailable != 4 || chunk.firstAvailableBlock != 0 || !indices) {
                return Step::fail("Chunk::Init didn't make four free blocks in Gamebryo's free-list order");
            }
            return Step::pass();
        }

        // ---- R14/misc-mem-sf-string

        /**
         * AllocDataCopy1 from Scaleform's global heap: the heap's own lookup finds the data it gave and its usable size
         * holds it; String::GetLength reads the copy; a size of 0 gives the one shared empty data, a reference more.
         */
        Step sfStringStep(Context& ctx)
        {
            auto* heap = RE::Scaleform::Memory::GetGlobalHeap();
            if (!heap) {
                return Step::skip("Scaleform has no global heap yet");
            }
            RE::Scaleform::String string{};
            auto* data = string.AllocDataCopy1(heap, 5, 0, "hello", 5);
            if (!data) {
                return Step::fail("AllocDataCopy1 gave no data");
            }
            const bool owned = RE::Scaleform::Memory::GetHeapByAddress(data) == heap;
            const auto usable = heap->GetUsableSize(data);
            string.data = data;
            const auto length = string.GetLength();
            const std::string text = string.c_str();
            const auto refs = data->refCount;
            heap->Free(data);
            auto* empty = string.AllocDataCopy1(heap, 0, 0, "", 0);
            const auto emptyRefs = empty ? empty->refCount : 0;
            auto* emptyAgain = string.AllocDataCopy1(heap, 0, 0, "", 0);
            const auto emptyRefsAgain = emptyAgain ? emptyAgain->refCount : 0;
            if (empty) {
                InterlockedAdd(reinterpret_cast<volatile LONG*>(&empty->refCount), -2);
            }
            ctx.note("data",
                std::format("'{}', length {}, refs {}, the heap's {} (usable {:#x}); empty: {} then {} refs",
                    text,
                    length,
                    refs,
                    owned ? "own" : "NOT",
                    usable,
                    emptyRefs,
                    emptyRefsAgain));
            if (!owned || usable < 5 + 0xD) {
                return Step::fail("the Scaleform heap doesn't hold AllocDataCopy1's data at its size");
            }
            if (length != 5 || text != "hello" || refs != 1) {
                return Step::fail("AllocDataCopy1's data isn't the copy with one reference");
            }
            if (!empty || empty != emptyAgain || emptyRefsAgain != emptyRefs + 1) {
                return Step::fail("AllocDataCopy1 of size 0 didn't give the shared empty data a reference more");
            }
            return Step::pass();
        }

        // ---- R14/misc-mem-anim-lookup

        /**
         * kAnimationFileLookupSingleton points at the engine's AnimationFileLookupSingletonHelper (its RTTI's decorated
         * name, an anonymous-namespace class).
         */
        Step animLookupStep(Context& ctx)
        {
            auto* helper = RE::AnimationFileLookupSingleton::GetHelper();
            if (!helper) {
                return Step::skip("the lookup helper isn't made yet");
            }
            const auto rtti = re::rttiName(helper);
            ctx.note("helper", rtti ? rtti->decorated : "no RTTI");
            return rtti && rtti->decorated.find("AnimationFileLookupSingletonHelper") != std::string::npos
                       ? Step::pass()
                       : Step::fail("kAnimationFileLookupSingleton doesn't point at an AnimationFileLookupSingletonHelper");
        }
    }

    REBENCH_PROBE("R14", "misc-mem-scrap-heap", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "ScrapHeap's GetSuccessor, RemoveFreeBlock / InsertFreeBlock, SetKeepPages / ClearKeepPages and "
                           "SetMaxMemory on a heap of the probe's own, against its blocks and counters; skipped where a "
                           "memory-manager patch replaces ScrapHeap",
        },
        scrapHeapStep);

    REBENCH_PROBE("R14", "misc-mem-heap-pages", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "MemoryHeap's page slots (DoHeapAllocation, Unk_10, CreateMorePages, CleanExtraPages, DecommitPages) "
                           "of a live MemoryHeap on a region of the probe's own, judged by VirtualQuery",
        },
        heapPagesStep);

    REBENCH_PROBE("R14", "misc-mem-manager", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "MemoryManager::UpdateInitState on a made state of the probe's own changes nothing; "
                           "CleanCompactingStore on the game thread keeps the manager's store",
        },
        managerStep);

    REBENCH_PROBE("R14", "misc-mem-rwlock", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSReadWriteLock::LockForReadAndWrite and StartWriteLock on a lock of the probe's own, against "
                           "the lock word the engine's write lock and CL's unlock_write use",
        },
        readWriteLockStep);

    REBENCH_PROBE("R14", "misc-mem-thread", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSThread's Initialize, CallThreadProc, Exit, Close, SetName and SetThreadProcessor on threads of "
                           "the probe's own, against Windows' account of the thread",
        },
        threadStep);

    REBENCH_PROBE("R14", "misc-mem-timer", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSTimer::UpdateGlobalTimeMultiplier steps the multiplier toward a target the probe sets, as "
                           "computed, and leaves it when they are equal; both are put back",
        },
        timerStep);

    REBENCH_PROBE("R14", "misc-mem-ni-chunk", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "NiFixedAllocator::Chunk::Init makes all its blocks free in Gamebryo's free-list order",
        },
        niChunkStep);

    REBENCH_PROBE("R14", "misc-mem-sf-string", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Scaleform::String::AllocDataCopy1 from the global heap, against the heap's lookup, "
                           "String::GetLength and the shared empty data",
        },
        sfStringStep);

    REBENCH_PROBE("R14", "misc-mem-anim-lookup", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 5,
            .description = "AnimationFileLookupSingleton::GetHelper (kAnimationFileLookupSingleton) is the engine's "
                           "AnimationFileLookupSingletonHelper by RTTI",
        },
        animLookupStep);
}

// ==============================================================================================================
// part C: actors, input, UI
// ==============================================================================================================

// r14 misc part C (actors, input, UI): the reopened Actor / AIProcess steps on a settler of the probe's own, the death
// and actor update steps watched while the engine runs them, BSInputEnableManager's user event test and layer
// allocation, the interned favorites menu name, the HUD ammo counter's constructor and the menu mode's sound pause.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BSInputEnableManager.h"
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r14_misc_c
{
    namespace
    {
        using namespace d_common;

        constexpr std::uint32_t PLACING_FRAMES = 900;
        // the most frames the death probe waits after KillImpl for DoDeathStuff on its settler: the high process's update
        // runs it once HighProcessData's dying timer (fDyingTimer, 3 s, or the death animation's length when longer) has
        // run out (VR 0xEA05EF); KillImpl runs it itself only for an actor with no high or middle-high process
        constexpr std::uint32_t DEATH_FRAMES = 1200;
        // the frames the death probe keeps watching the engine once DoDeathStuff ran on its settler
        constexpr std::uint32_t AFTER_DEATH_FRAMES = 30;
        // HighProcessData::detectionModifierTimer as AIProcess::SetDetectionModifier sets it (VR 0x3743AA0's float)
        constexpr float DETECTION_TIMER = 1.2F;

        /**
         * A start watch on the function of a_id, with its first instructions on og, ng, ae and VR.
         */
        re::WatchSpec startWatch(const std::string_view a_binding, const REL::RelocationID a_id, const std::array<std::string_view, 4> a_prologues)
        {
            return { .binding = a_binding, .function = REL::Relocation<std::uintptr_t>{ a_id }.address(), .prologues = a_prologues };
        }

        bool isActorClass(const std::uint64_t a_object)
        {
            const auto name = className(reinterpret_cast<const void*>(a_object));
            return name == "Actor" || name == "PlayerCharacter";
        }

        // ---- R14/misc-actor-detection

        struct Run
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
        };

        using Check = std::function<Step(Context&, RE::Actor&, RE::AIProcess&, Run&)>;

        /**
         * Places a settler of the probe's own on step 0, waits (up to PLACING_FRAMES) for its high process and 3D, then
         * runs a_check once and removes it.
         */
        Step withSettler(Context& ctx, const Check& a_check)
        {
            auto& run = ctx.state<Run>();
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* process = actor ? actor->currentProcess : nullptr;
            if (!process || !process->high || !actor->Get3D()) {
                if (++run.waited < PLACING_FRAMES) {
                    return Step::next();
                }
                removeSettler(ctx, run.handle);
                return Step::fail(std::format("the actor got no high process or 3D in {} frames", PLACING_FRAMES));
            }
            const auto answer = a_check(ctx, *actor, *process, run);
            removeSettler(ctx, run.handle);
            return answer;
        }

        /**
         * SetDetectionModifier writes HighProcessData's detectionModifier and sets its timer to 1.2 s;
         * ModDetectionModifierTimer takes the frame time off the timer. Both read through CL's HighProcessData fields
         * (the save's), then put back.
         */
        Step detectionCheck(Context& ctx, RE::Actor&, RE::AIProcess& a_process, Run&)
        {
            auto& high = *a_process.high;
            const float modifier = high.detectionModifier;
            const float timer = high.detectionModifierTimer;

            a_process.SetDetectionModifier(7.5F);
            const float setModifier = high.detectionModifier;
            const float setTimer = high.detectionModifierTimer;
            a_process.ModDetectionModifierTimer();
            const float tickedTimer = high.detectionModifierTimer;
            const float tickedModifier = high.detectionModifier;

            a_process.SetDetectionModifier(modifier);
            high.detectionModifierTimer = timer;
            ctx.note("detection modifier",
                std::format("as placed {} (timer {}), set 7.5 -> {} (timer {}), after the tick timer {} (modifier {})",
                    modifier,
                    timer,
                    setModifier,
                    setTimer,
                    tickedTimer,
                    tickedModifier));
            if (!common::fEqual(setModifier, 7.5F) || !common::fEqual(setTimer, DETECTION_TIMER)) {
                return Step::fail("SetDetectionModifier didn't set detectionModifier to 7.5 and its timer to 1.2");
            }
            if (!(tickedTimer < DETECTION_TIMER - 1e-6F) || tickedTimer < DETECTION_TIMER - 1.0F || !common::fEqual(tickedModifier, 7.5F)) {
                return Step::fail("ModDetectionModifierTimer didn't take one frame's time off the timer alone");
            }
            return Step::pass();
        }

        // ---- R14/misc-actor-death

        enum Watched : std::size_t
        {
            kDoDeathStuff,
            kApplyCriticalStage,
            kCreateDismemberedLimbs,
            kUpdateDismemberedLimbVel,
            kPollItemEquip,
            kModifyMovementType,
            kLoadAndAttachAddOn,
            kPlayCollisionSound,
            kWatchedCount
        };

        std::vector<re::WatchSpec> deathSpecs()
        {
            return {
                startWatch("Actor::DoDeathStuff", REL::RelocationID(1035287, 2230161), { "40574883EC40", "40574883EC40", "40574883EC40", "40574883EC40" }),
                startWatch("Actor::ApplyCriticalStage", REL::RelocationID(1376749, 2230035), { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" }),
                startWatch("Actor::CreateDismemberedLimbs", REL::RelocationID(1033243, 2230063), { "405341554883EC38", "4053564883EC38", "4053564883EC38", "405341554883EC38" }),
                startWatch("Actor::UpdateDismemberedLimbVel",
                    REL::RelocationID(23919, 2230061),
                    { "405341544883EC58", "405641544883EC48", "405641544883EC48", "405341544883EC58" }),
                startWatch("Actor::PollItemEquip", REL::RelocationID(612104, 2230558), { "40555357488D6C24B9", "40555357488D6C24B9", "40555357488D6C24B9", "40555357488D6C24B9" }),
                startWatch("Actor::ModifyMovementTypeBasedOnAnimationState",
                    REL::RelocationID(986686, 2230293),
                    { "488BC455488D68A1", "488BC455488D68A1", "488BC455488D68A1", "488BC455488D68A1" }),
                startWatch("BipedAnim::LoadAndAttachAddOn", REL::RelocationID(243985, 2194371), { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" }),
                startWatch("PlayCollisionSound", REL::RelocationID(704064, 2228530), { "40534883EC60", "40534883EC60", "40534883EC60", "40534883EC60" }),
            };
        }

        struct Death
        {
            std::vector<re::Watch*> watches;
            RE::ObjectRefHandle handle;
            const RE::Actor* actor = nullptr;
            std::uint32_t phase = 0;
            std::uint32_t waited = 0;
            std::uint32_t diedAt = 0; // the wait's frame DoDeathStuff was first seen on the settler, 0 before
        };

        /**
         * Has a_watch keep the class of `this` while each call runs: an actor another probe deletes (a settler, a raider) can
         * be freed before the calls are judged, and has no class to read then.
         */
        void keepThisClass(re::Watch& a_watch)
        {
            keepText(a_watch, [](const re::WatchCall& a_call) {
                return className(reinterpret_cast<const void*>(a_call.args[0]));
            });
        }

        /**
         * A check that `this` was an actor when a_watch's call ran (keepThisClass).
         */
        std::function<std::optional<std::string>(const re::WatchCall&)> thisWasActor(const re::Watch& a_watch)
        {
            return [&a_watch](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto name = keptText(a_watch, a_call);
                return name == "Actor" || name == "PlayerCharacter" ? std::nullopt : std::optional<std::string>(std::format("this was a {} at the call, not an actor", name));
            };
        }

        /**
         * Whether the DoDeathStuff watch has a call on the probe's settler among its recent calls.
         */
        bool diedSeen(const Death& a_death)
        {
            const auto calls = a_death.watches[kDoDeathStuff]->recent();
            return std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                return a_call.args[0] == reinterpret_cast<std::uint64_t>(a_death.actor);
            });
        }

        /**
         * Judges the watches once the settler died: DoDeathStuff must have run on it; the others are judged on the calls
         * they saw (judgeSeen), each on an actor (the add-on loader: on a reference of an actor, the sound: on two
         * material types).
         */
        std::optional<std::string> judgeDeath(Context& ctx, const std::vector<re::WatchSpec>& a_specs, const Death& a_death)
        {
            const auto& died = *a_death.watches[kDoDeathStuff];
            bool settler = false;
            for (const auto& call : died.recent()) {
                settler = settler || call.args[0] == reinterpret_cast<std::uint64_t>(a_death.actor);
            }
            ctx.note("Actor::DoDeathStuff", std::format("{} calls, the settler's {}", died.calls(), settler ? "seen" : "not seen"));
            if (!died.written()) {
                return "Actor::DoDeathStuff: no hook (" + died.failure() + ")";
            }
            if (!settler) {
                return "Actor::DoDeathStuff didn't run on the settler KillImpl killed";
            }
            return firstOf({
                judge(ctx, a_specs[kDoDeathStuff], died, thisWasActor(died)),
                judgeSeen(ctx, a_specs[kApplyCriticalStage], *a_death.watches[kApplyCriticalStage], thisWasActor(*a_death.watches[kApplyCriticalStage])),
                judgeSeen(ctx, a_specs[kCreateDismemberedLimbs], *a_death.watches[kCreateDismemberedLimbs], thisWasActor(*a_death.watches[kCreateDismemberedLimbs])),
                judgeSeen(ctx, a_specs[kUpdateDismemberedLimbVel], *a_death.watches[kUpdateDismemberedLimbVel], thisWasActor(*a_death.watches[kUpdateDismemberedLimbVel])),
                judgeSeen(ctx,
                    a_specs[kPollItemEquip],
                    *a_death.watches[kPollItemEquip],
                    [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                        if (const auto why = thisWasActor(*a_death.watches[kPollItemEquip])(a_call)) {
                            return why;
                        }
                        return (a_call.args[1] & 0xFF) <= 1 ? std::nullopt : std::optional<std::string>("a flag that isn't a bool");
                    }),
                judgeSeen(ctx,
                    a_specs[kModifyMovementType],
                    *a_death.watches[kModifyMovementType],
                    [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                        if (const auto why = thisWasActor(*a_death.watches[kModifyMovementType])(a_call)) {
                            return why;
                        }
                        return a_call.args[1] ? std::nullopt : std::optional<std::string>("no movement type data");
                    }),
                judgeSeen(ctx,
                    a_specs[kLoadAndAttachAddOn],
                    *a_death.watches[kLoadAndAttachAddOn],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        if (!a_call.args[0] || !a_call.args[3]) {
                            return "no model or biped";
                        }
                        return isActorClass(a_call.args[2])
                                   ? std::nullopt
                                   : std::optional<std::string>(std::format("the reference is a {}", className(reinterpret_cast<const void*>(a_call.args[2]))));
                    }),
                judgeSeen(ctx,
                    a_specs[kPlayCollisionSound],
                    *a_death.watches[kPlayCollisionSound],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        const auto first = className(reinterpret_cast<const void*>(a_call.args[0]));
                        const auto second = className(reinterpret_cast<const void*>(a_call.args[1]));
                        if (first != "BGSMaterialType" || second != "BGSMaterialType" || !a_call.args[2]) {
                            return std::format("materials {} and {}, event {:#x}", first, second, a_call.args[2]);
                        }
                        return (a_call.result & 0xFF) <= 1 ? std::nullopt : std::optional<std::string>("an answer that isn't a bool");
                    }),
            });
        }

        /**
         * Places a settler with the watches written (its weapon's add-on loads as its 3D does), kills it with KillImpl
         * once its 3D is there, waits for DoDeathStuff on it (at most DEATH_FRAMES) and AFTER_DEATH_FRAMES more, judges,
         * then deletes the settler.
         */
        Step deathStep(Context& ctx)
        {
            static const auto specs = deathSpecs();
            auto& death = ctx.state<Death>();
            if (ctx.step() == 0) {
                death.watches = installAll(ctx, specs);
                for (std::size_t i = kDoDeathStuff; i <= kModifyMovementType; ++i) {
                    keepThisClass(*death.watches[i]);
                }
                for (auto* watch : death.watches) {
                    watch->clear();
                }
                death.handle = placeSettler(ctx);
                return death.handle ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = death.handle ? death.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return Step::fail("the settler is gone");
            }
            if (death.phase == 0) {
                if (!actor->currentProcess || !actor->Get3D()) {
                    if (++death.waited < PLACING_FRAMES) {
                        return Step::next();
                    }
                    removeSettler(ctx, death.handle);
                    return Step::fail(std::format("the settler got no AI or 3D in {} frames", PLACING_FRAMES));
                }
                death.actor = actor;
                actor->KillImpl(RE::PlayerCharacter::GetSingleton(), 1000.0F, true, false);
                death.phase = 1;
                death.waited = 0;
                return Step::next();
            }
            ++death.waited;
            if (death.diedAt == 0 && diedSeen(death)) {
                death.diedAt = death.waited;
            }
            if (death.waited < DEATH_FRAMES && (death.diedAt == 0 || death.waited < death.diedAt + AFTER_DEATH_FRAMES)) {
                return Step::next();
            }
            ctx.note("settler",
                std::format("dead {}, DoDeathStuff on it {}",
                    actor->IsDead(true),
                    death.diedAt != 0 ? std::format("{} frames after KillImpl", death.diedAt) : std::format("not within {} frames", DEATH_FRAMES)));
            const auto why = judgeDeath(ctx, specs, death);
            removeSettler(ctx, death.handle);
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R14/misc-input-user-event

        re::WatchSpec allocateLayerSpec()
        {
            return startWatch("BSInputEnableManager::AllocateNewLayerImpl", REL::RelocationID(1046474, 2268268), { "48895C2410", "48895C2408", "48895C2408", "48895C2410" });
        }

        /**
         * The user event test as BSInputEnableManager's masks give it: forced on, or all of the mask in the cached flags.
         */
        bool expectedEnabled(const RE::BSInputEnableManager& a_manager, const std::uint32_t a_mask)
        {
            return (a_manager.forceEnableInputUserEventsFlags.underlying() & a_mask) != 0 || (a_manager.cachedInputUserEventsFlags.underlying() & a_mask) == a_mask;
        }

        /**
         * A layer of the probe's own (CL's AllocateNewLayer, AllocateNewLayerImpl watched under it) disables wheel zoom:
         * UserEventEnabled answers by the cached masks, then true again once the event is forced on, false once not, and
         * true after the layer gives it back. Every single event and the whole mask are compared with the masks too.
         */
        Step userEventStep(Context& ctx)
        {
            auto* manager = RE::BSInputEnableManager::GetSingleton();
            if (!manager) {
                return Step::fail("no BSInputEnableManager");
            }
            auto& watch = re::installWatch(allocateLayerSpec());
            watch.clear();
            std::uint32_t wrong = 0;
            for (std::uint32_t bit = 0; bit < 12; ++bit) {
                const auto mask = 1U << bit;
                wrong += manager->UserEventEnabled(static_cast<RE::UEFlag>(mask)) != expectedEnabled(*manager, mask) ? 1 : 0;
            }
            wrong += manager->UserEventEnabled(static_cast<RE::UEFlag>(0xFFFU)) != expectedEnabled(*manager, 0xFFFU) ? 1 : 0;

            RE::BSTSmartPointer<RE::BSInputEnableLayer> layer;
            if (!manager->AllocateNewLayer(layer, "REBench R14 user event") || !layer) {
                return Step::fail("BSInputEnableManager gave no layer");
            }
            const auto calls = watch.recent();
            const bool implSeen = watch.written() && !calls.empty() && calls.back().args[0] == reinterpret_cast<std::uint64_t>(manager) &&
                                  calls.back().args[1] == reinterpret_cast<std::uint64_t>(&layer) && (calls.back().result & 0xFF) == 1;

            constexpr auto ZOOM = RE::UEFlag::kWheelZoom;
            const auto id = layer->layerID;
            manager->EnableUserEvent(id, ZOOM, false, RE::UserEvents::SENDER_ID::kNone);
            const bool cachedOff = !manager->cachedInputUserEventsFlags.all(ZOOM);
            const bool off = manager->UserEventEnabled(ZOOM);
            manager->ForceUserEventEnabled(ZOOM, true);
            const bool forced = manager->UserEventEnabled(ZOOM);
            manager->ForceUserEventEnabled(ZOOM, false);
            const bool unforced = manager->UserEventEnabled(ZOOM);
            manager->EnableUserEvent(id, ZOOM, true, RE::UserEvents::SENDER_ID::kNone);
            const bool back = manager->UserEventEnabled(ZOOM);
            layer.reset();

            ctx.note("masks", std::format("{} of 13 answers unlike the cached / forced masks", wrong));
            ctx.note("wheel zoom", std::format("disabled by the layer (cached bit off {}): {}, forced {}, unforced {}, enabled again {}", cachedOff, off, forced, unforced, back));
            ctx.note("AllocateNewLayerImpl",
                watch.written() ? std::format("{} calls, the probe's layer {}", watch.calls(), implSeen ? "seen" : "not seen") : "no hook: " + watch.failure());
            if (wrong != 0) {
                return Step::fail("UserEventEnabled isn't what the cached and forced masks say");
            }
            if (!cachedOff) {
                return Step::fail("set up: the layer didn't clear wheel zoom in the cached flags");
            }
            if (off || !forced || unforced || !back) {
                return Step::fail("UserEventEnabled didn't follow the layer's and the forced flags' wheel zoom");
            }
            return implSeen ? Step::pass() : Step::fail("AllocateNewLayer didn't run AllocateNewLayerImpl on the probe's layer with a true answer");
        }

        // ---- R14/misc-ui-favorites-name

        Step favoritesNameStep(Context& ctx)
        {
            const auto& first = RE::InterfaceStrings::QFavoritesMenu();
            const auto& second = RE::InterfaceStrings::QFavoritesMenu();
            const RE::BSFixedString want{ RE::FavoritesMenu::MENU_NAME };
            ctx.note("QFavoritesMenu",
                std::format("'{}' at {:p}, a second call {:p}, same pool entry as the menu's name {}",
                    first.c_str(),
                    static_cast<const void*>(&first),
                    static_cast<const void*>(&second),
                    first.data() == want.data()));
            if (&first != &second) {
                return Step::fail("QFavoritesMenu gave two strings");
            }
            return first.data() == want.data() && first == want ? Step::pass() : Step::fail("QFavoritesMenu isn't the interned FavoritesMenu");
        }

        // ---- R14/misc-ui-ammo-counter

        /**
         * A menu whose root the engine passes HUDAmmoCounter's constructor, with the clip and the path it names.
         */
        struct AmmoParent
        {
            const char* menu;
            const char* clip;
            const char* path;
        };

        /**
         * The parent the engine gives an ammo counter on this runtime, the first open whose root has the clip: HUDMenu's
         * on flat; on VR the wand HUD panel's (VR 0xC73A60) or the seated status panel's (VR 0xC73890), each of which
         * wraps its own root (menuObj) and passes its own path. Null when none is open with it.
         */
        const AmmoParent* ammoCounterParent(const RE::UI& a_ui, const bool a_vr)
        {
            static constexpr std::array<AmmoParent, 1> FLAT_PARENTS{ { { "HUDMenu", "RightMeters_mc", "RightMeters_mc.AmmoCount_mc" } } };
            static constexpr std::array<AmmoParent, 2> VR_PARENTS{ { { "WSPrimaryWandHUD", "tacticalHUD_mc", "tacticalHUD_mc.AmmoCount_mc" },
                { "WSHMDHUDStatusSeated", "HMDWidget_status_mc", "HMDWidget_status_mc.AmmoCount_mc" } } };
            const auto find = [&](const auto& a_candidates) -> const AmmoParent* {
                for (const auto& candidate : a_candidates) {
                    const auto menu = a_ui.GetMenu(RE::BSFixedString{ candidate.menu });
                    if (menu && menu->menuObj.IsObject() && menu->menuObj.HasMember(candidate.clip)) {
                        return &candidate;
                    }
                }
                return nullptr;
            };
            return a_vr ? find(VR_PARENTS) : find(FLAT_PARENTS);
        }

        /**
         * Constructs a HUDAmmoCounter of the probe's own on an ammo counter clip of the engine's (the menu root and path
         * the engine passes on that runtime: ammoCounterParent), checks what the engine's constructor set (vtable by
         * RTTI, the display object found, HUDComponentBase's state), and destroys it with its own destructor (slot 0, no free).
         */
        Step ammoCounterStep(Context& ctx)
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) {
                return Step::fail("no UI");
            }
            const bool vr = re::runtimeIndex() == 3;
            if (!vr && !ui->GetMenu(RE::HUDMenu::MENU_NAME)) {
                return Step::fail("no HUDMenu");
            }
            const auto* parent = ammoCounterParent(*ui, vr);
            if (!parent) {
                return Step::skip(vr ? "neither WSPrimaryWandHUD's root has tacticalHUD_mc nor WSHMDHUDStatusSeated's HMDWidget_status_mc (no VR HUD panel open)"
                                     : "the HUD's root has no RightMeters_mc: not the parent the engine passes here");
            }
            const auto menu = ui->GetMenu(RE::BSFixedString{ parent->menu });
            const char* path = parent->path;
            ctx.note("parent", std::format("{}'s root, {}", parent->menu, path));
            auto* memory = RE::malloc(sizeof(RE::HUDAmmoCounter));
            std::memset(memory, 0, sizeof(RE::HUDAmmoCounter));
            auto* counter = static_cast<RE::HUDAmmoCounter*>(memory);
            auto* made = counter->Ctor(menu->menuObj, path);

            const auto name = className(counter);
            const bool found = static_cast<const RE::Scaleform::GFx::Value&>(*counter).IsDisplayObject();
            // what HUDComponentBase's constructor sets and HUDAmmoCounter's own leaves (it writes from +0xF8 on)
            const bool state = counter->displayState.underlying() == 0 && !counter->displayTimed && counter->displayStartTime == 0 && counter->displayEndTime == 0;
            ctx.note("HUDAmmoCounter",
                std::format("returned this {}, vtable of {}, clip found {}, base state {} (fade rate {})", made == counter, name, found, state, counter->fadeRate));

            using destructor_t = void (*)(void*, std::uint32_t);
            const auto* vtable = *reinterpret_cast<const std::uintptr_t* const*>(counter);
            reinterpret_cast<destructor_t>(vtable[0])(counter, 0);
            RE::free(memory);

            if (made != counter || name != "HUDAmmoCounter") {
                return Step::fail("the constructor didn't make a HUDAmmoCounter in place");
            }
            if (!found) {
                return Step::fail(std::format("the counter didn't find {} as its display object", path));
            }
            return state ? Step::pass() : Step::fail("HUDComponentBase's state isn't what its constructor sets");
        }

        // ---- R14/misc-ui-sfx-pause

        re::WatchSpec sfxPauseSpec()
        {
            return startWatch("PauseUnpauseSFXCategories", REL::RelocationID(524693, 0), { "6689542410", "", "", "6689542410" });
        }

        /**
         * The menu mode handler pauses the sound categories when PauseMenu opens: PauseUnpauseSFXCategories is watched
         * for a call that pauses (a_pause true, a 16-bit fade). 1.10.984 and 1.11.x have it inlined: skipped there.
         */
        Step sfxPauseStep(Context& ctx)
        {
            const auto runtime = re::runtimeIndex();
            if (runtime == 1 || runtime == 2) {
                return Step::skip("inlined into the menu mode handler on 1.10.984 and 1.11.x");
            }
            auto& watch = re::installWatch(sfxPauseSpec());
            if (ctx.step() == 0) {
                watch.clear();
            }
            const auto scene = re::runMenuScene(ctx,
                { .menu = "PauseMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PauseMenu");
                        },
                    .check =
                        [](Context&) {
                            return Step::pass();
                        } });
            if (scene.outcome != Step::Outcome::Pass) {
                return scene;
            }
            if (!watch.written()) {
                return Step::fail("no hook: " + watch.failure());
            }
            const auto calls = watch.recent();
            std::uint32_t pauses = 0;
            std::uint32_t resumes = 0;
            for (const auto& call : calls) {
                ((call.args[0] & 0xFF) == 1 ? pauses : resumes) += (call.args[0] & 0xFF) <= 1 ? 1 : 0;
            }
            ctx.note("PauseUnpauseSFXCategories", std::format("{} calls: {} pause, {} unpause", watch.calls(), pauses, resumes));
            if (calls.empty()) {
                return Step::skip("PauseMenu didn't reach the menu mode handler's sound pause");
            }
            return pauses > 0 && pauses + resumes == calls.size() ? Step::pass() : Step::fail("no pause among the calls, or an a_pause that isn't a bool");
        }
    }

    REBENCH_PROBE("R14", "misc-actor-detection", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 60,
            .description = "AIProcess::SetDetectionModifier and ModDetectionModifierTimer on a settler of the probe's own, judged by "
                           "HighProcessData's detectionModifier and its timer (1.2 s, then less by a frame)",
        },
        [](Context& ctx) {
            return withSettler(ctx, detectionCheck);
        });

    REBENCH_PROBE("R14", "misc-actor-death", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + DEATH_FRAMES + 60,
            .description = "A settler of the probe's own killed by KillImpl: Actor::DoDeathStuff runs on it; ApplyCriticalStage, "
                           "CreateDismemberedLimbs, UpdateDismemberedLimbVel, PollItemEquip, ModifyMovementTypeBasedOnAnimationState, "
                           "BipedAnim::LoadAndAttachAddOn and PlayCollisionSound judged on the calls the engine made meanwhile",
        },
        deathStep);

    REBENCH_PROBE("R14", "misc-input-user-event", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BSInputEnableManager::UserEventEnabled against the cached and forced masks, and wheel zoom through a "
                           "layer of the probe's own and the forced flags; AllocateNewLayerImpl watched under AllocateNewLayer",
        },
        userEventStep);

    REBENCH_PROBE("R14", "misc-ui-favorites-name", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "InterfaceStrings::QFavoritesMenu is one string, the pool's FavoritesMenu",
        },
        favoritesNameStep);

    REBENCH_PROBE("R14", "misc-ui-ammo-counter", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "HUDAmmoCounter's constructor on a block of the probe's own over the HUD's ammo clip: its vtable by RTTI, "
                           "the clip found, HUDComponentBase's state; destroyed by its own destructor",
        },
        ammoCounterStep);

    REBENCH_PROBE("R14", "misc-ui-sfx-pause", Safety::Safe,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 60,
            .description = "PauseMenu opened and closed: the menu mode handler's PauseUnpauseSFXCategories pauses the sound "
                           "categories (watched; inlined on 1.10.984 and 1.11.x)",
        },
        sfxPauseStep);
}

// ==============================================================================================================
// part D: NetImmerse, Havok, others
// ==============================================================================================================

// r14 misc part D: NetImmerse math and extra data, Havok objects, handles, the model processor and the StartWorkshop
// console command. Pure functions are judged by an independent computation or a tested binding; the toolbox probes
// place a toolbox of their own and delete it again.

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <new>
#include <optional>
#include <string>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r14_misc_d
{
    namespace
    {
        using namespace d_common;

        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr std::uint32_t PLACING_FRAMES = 300;

        bool isNear(const float a_left, const float a_right, const float a_tolerance)
        {
            return f4cf::common::fEqual(a_left, a_right, a_tolerance);
        }

        bool isNear(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right, const float a_tolerance)
        {
            return isNear(a_left.x, a_right.x, a_tolerance) && isNear(a_left.y, a_right.y, a_tolerance) && isNear(a_left.z, a_right.z, a_tolerance);
        }

        float& cell(RE::NiMatrix3& a_matrix, const int a_row, const int a_column)
        {
            auto& row = a_matrix.entry[a_row];
            return a_column == 0 ? row.x : a_column == 1 ? row.y : row.z;
        }

        float cell(const RE::NiMatrix3& a_matrix, const int a_row, const int a_column)
        {
            const auto& row = a_matrix.entry[a_row];
            return a_column == 0 ? row.x : a_column == 1 ? row.y : row.z;
        }

        RE::NiMatrix3 symmetric(const float a_00, const float a_01, const float a_02, const float a_11, const float a_12, const float a_22)
        {
            RE::NiMatrix3 matrix{};
            matrix.entry[0] = { a_00, a_01, a_02, 0.0F };
            matrix.entry[1] = { a_01, a_11, a_12, 0.0F };
            matrix.entry[2] = { a_02, a_12, a_22, 0.0F };
            return matrix;
        }

        /**
         * Q^T A Q in plain arithmetic.
         */
        RE::NiMatrix3 conjugate(const RE::NiMatrix3& a_q, const RE::NiMatrix3& a_a)
        {
            RE::NiMatrix3 result{};
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    float sum = 0.0F;
                    for (int k = 0; k < 3; ++k) {
                        for (int l = 0; l < 3; ++l) {
                            sum += cell(a_q, k, i) * cell(a_a, k, l) * cell(a_q, l, j);
                        }
                    }
                    cell(result, i, j) = sum;
                }
            }
            return result;
        }

        // ---- R14/misc-ni-math

        /**
         * SlowToEulerAngleXYZ / ZXY against the angles std::asin and std::atan2 give for the matrix (the formulas the VR
         * bodies use) and against the engine's fast ToEulerAngles; matrices from FromEulerAnglesXYZ / ZXY.
         */
        std::optional<std::string> checkSlowEuler(Context& ctx)
        {
            constexpr std::array<std::array<float, 3>, 3> angles{ { { 0.3F, -0.4F, 0.5F }, { -1.0F, 0.7F, 2.0F }, { 0.1F, 0.2F, -2.5F } } };
            for (const auto& [x, y, z] : angles) {
                RE::NiMatrix3 matrix{};
                matrix.FromEulerAnglesXYZ(x, y, z);
                RE::NiPoint3 slow{};
                const bool clear = matrix.SlowToEulerAngleXYZ(slow);
                const RE::NiPoint3 want{ std::atan2(cell(matrix, 2, 1), cell(matrix, 2, 2)), -std::asin(cell(matrix, 2, 0)), std::atan2(cell(matrix, 1, 0), cell(matrix, 0, 0)) };
                RE::NiPoint3 fast{};
                matrix.ToEulerAnglesXYZ(fast);
                ctx.note(std::format("XYZ {:.2f} {:.2f} {:.2f}", x, y, z),
                    std::format("slow ({:.5f}, {:.5f}, {:.5f}) {}, std ({:.5f}, {:.5f}, {:.5f}), fast ({:.5f}, {:.5f}, {:.5f})",
                        slow.x,
                        slow.y,
                        slow.z,
                        clear,
                        want.x,
                        want.y,
                        want.z,
                        fast.x,
                        fast.y,
                        fast.z));
                if (!clear || !isNear(slow, want, 1e-4F) || !isNear(slow, fast, 5e-3F)) {
                    return "SlowToEulerAngleXYZ isn't std's asin/atan2 of the matrix, or strays from ToEulerAnglesXYZ";
                }

                RE::NiMatrix3 zxy{};
                zxy.FromEulerAnglesZXY(z, x, y);
                RE::NiPoint3 slowZXY{};
                const bool clearZXY = zxy.SlowToEulerAngleZXY(slowZXY);
                const RE::NiPoint3 wantZXY{ -std::asin(cell(zxy, 1, 2)), std::atan2(cell(zxy, 0, 2), cell(zxy, 2, 2)), std::atan2(cell(zxy, 1, 0), cell(zxy, 1, 1)) };
                float fz = 0.0F;
                float fx = 0.0F;
                float fy = 0.0F;
                zxy.ToEulerAnglesZXY(fz, fx, fy);
                ctx.note(std::format("ZXY {:.2f} {:.2f} {:.2f}", x, y, z),
                    std::format("slow ({:.5f}, {:.5f}, {:.5f}) {}, std ({:.5f}, {:.5f}, {:.5f}), fast z {:.5f} x {:.5f} y {:.5f}",
                        slowZXY.x,
                        slowZXY.y,
                        slowZXY.z,
                        clearZXY,
                        wantZXY.x,
                        wantZXY.y,
                        wantZXY.z,
                        fz,
                        fx,
                        fy));
                if (!clearZXY || !isNear(slowZXY, wantZXY, 1e-4F) || !isNear(slowZXY.z, fz, 5e-3F)) {
                    return "SlowToEulerAngleZXY isn't std's asin/atan2 of the matrix, or its z strays from ToEulerAnglesZXY";
                }
            }
            // the gimbal lock: XYZ excludes only |y| > pi/2, which its clamped asin never gives, so it answers true
            // with y -pi/2 (VR 0x1C1002E); ZXY's test includes the ends: false, x -pi/2 and y 0 (VR 0x1C1011D)
            constexpr float HALF_PI = 1.57079637F;
            RE::NiMatrix3 locked{};
            locked.entry[0] = { 0.0F, 0.0F, -1.0F, 0.0F };
            locked.entry[1] = { 0.0F, 1.0F, 0.0F, 0.0F };
            locked.entry[2] = { 1.0F, 0.0F, 0.0F, 0.0F };
            RE::NiPoint3 gimbal{};
            const bool lockedXYZ = locked.SlowToEulerAngleXYZ(gimbal);
            RE::NiMatrix3 lockedZXY{};
            lockedZXY.entry[0] = { 1.0F, 0.0F, 0.0F, 0.0F };
            lockedZXY.entry[1] = { 0.0F, 0.0F, 1.0F, 0.0F };
            lockedZXY.entry[2] = { 0.0F, -1.0F, 0.0F, 0.0F };
            RE::NiPoint3 gimbalZXY{ 9.0F, 9.0F, 9.0F };
            const bool lockedZXYClear = lockedZXY.SlowToEulerAngleZXY(gimbalZXY);
            ctx.note("gimbal lock",
                std::format("XYZ (row 2's x 1) {} y {:.5f}; ZXY (row 1's z 1) {} x {:.5f} y {:.5f}", lockedXYZ, gimbal.y, lockedZXYClear, gimbalZXY.x, gimbalZXY.y));
            if (!lockedXYZ || !isNear(gimbal.y, -HALF_PI, 1e-5F)) {
                return "SlowToEulerAngleXYZ at the gimbal lock (row 2's x 1) isn't true with y -pi/2";
            }
            if (lockedZXYClear || !isNear(gimbalZXY.x, -HALF_PI, 1e-5F) || !isNear(gimbalZXY.y, 0.0F, 1e-6F)) {
                return "SlowToEulerAngleZXY at the gimbal lock (row 1's z 1) isn't false with x -pi/2 and y 0";
            }
            return std::nullopt;
        }

        /**
         * Tridiagonal: Q orthonormal and Q^T A Q tridiagonal with the diagonal and subdiagonal it wrote; true only where
         * A[0][2] isn't 0. EigenSolveSymmetric: the same diagonal, Q's columns as axes (the last negated after a reflection).
         */
        std::optional<std::string> checkTridiagonal(Context& ctx)
        {
            for (const auto& source : { symmetric(2.0F, 0.5F, -0.75F, 1.5F, 0.25F, -1.0F), symmetric(1.0F, 0.3F, 0.0F, 2.0F, -0.4F, 3.0F) }) {
                RE::NiMatrix3 q = source;
                float diagonal[3]{};
                float subdiagonal[2]{};
                const bool reflected = q.Tridiagonal(diagonal, subdiagonal);
                const auto t = conjugate(q, source);
                const auto identity = conjugate(q, symmetric(1.0F, 0.0F, 0.0F, 1.0F, 0.0F, 1.0F));
                ctx.note(std::format("Tridiagonal a02 {:.2f}", cell(source, 0, 2)),
                    std::format("reflected {}, d ({:.4f}, {:.4f}, {:.4f}), e ({:.4f}, {:.4f}); QtAQ d ({:.4f}, {:.4f}, {:.4f}) e ({:.4f}, {:.4f}) corner {:.5f}",
                        reflected,
                        diagonal[0],
                        diagonal[1],
                        diagonal[2],
                        subdiagonal[0],
                        subdiagonal[1],
                        cell(t, 0, 0),
                        cell(t, 1, 1),
                        cell(t, 2, 2),
                        cell(t, 0, 1),
                        cell(t, 1, 2),
                        cell(t, 0, 2)));
                bool orthonormal = true;
                for (int i = 0; i < 3; ++i) {
                    for (int j = 0; j < 3; ++j) {
                        orthonormal = orthonormal && isNear(cell(identity, i, j), i == j ? 1.0F : 0.0F, 1e-5F);
                    }
                }
                const bool tridiagonal = isNear(cell(t, 0, 0), diagonal[0], 1e-4F) && isNear(cell(t, 1, 1), diagonal[1], 1e-4F) && isNear(cell(t, 2, 2), diagonal[2], 1e-4F) &&
                                         isNear(std::fabs(cell(t, 0, 1)), std::fabs(subdiagonal[0]), 1e-4F) && isNear(std::fabs(cell(t, 1, 2)), std::fabs(subdiagonal[1]), 1e-4F) &&
                                         isNear(cell(t, 0, 2), 0.0F, 1e-4F);
                const bool mustReflect = !isNear(cell(source, 0, 2), 0.0F, 1e-6F);
                if (!orthonormal || !tridiagonal || reflected != mustReflect) {
                    return "Tridiagonal's Q isn't orthonormal, Q^T A Q isn't the tridiagonal it wrote, or it reflected where A[0][2] is 0 (or not where it isn't)";
                }

                float solved[3]{};
                RE::NiPoint3 axes[3]{};
                source.EigenSolveSymmetric(solved, axes);
                for (int i = 0; i < 3; ++i) {
                    const float sign = reflected && i == 2 ? -1.0F : 1.0F;
                    const RE::NiPoint3 column{ sign * cell(q, 0, i), sign * cell(q, 1, i), sign * cell(q, 2, i) };
                    if (!isNear(solved[i], diagonal[i], 1e-5F) || !isNear(axes[i], column, 1e-5F)) {
                        return "EigenSolveSymmetric's diagonal or axes aren't Tridiagonal's of the same matrix";
                    }
                }
            }
            return std::nullopt;
        }

        /**
         * TransformVerticesAndNormals against TransformVertices (tested) for the vertices and, with no translation, for
         * the normals; NiTransform::TransformPoints against CL's point operator.
         */
        std::optional<std::string> checkTransforms(Context& ctx)
        {
            RE::NiMatrix3 rotate{};
            rotate.FromEulerAnglesXYZ(0.4F, -0.2F, 1.1F);
            const RE::NiPoint3 translate{ 10.0F, -20.0F, 5.0F };
            const RE::NiPoint3 vertices[3]{ { 1.0F, 2.0F, 3.0F }, { -4.0F, 0.5F, 2.0F }, { 0.0F, 0.0F, -7.0F } };
            const RE::NiPoint3 normals[3]{ { 0.0F, 0.0F, 1.0F }, { 0.6F, 0.8F, 0.0F }, { -1.0F, 0.0F, 0.0F } };
            RE::NiPoint3 outVertices[3]{};
            RE::NiPoint3 outNormals[3]{};
            RE::NiMatrix3::TransformVerticesAndNormals(rotate, translate, 3, vertices, outVertices, normals, outNormals);
            RE::NiPoint3 wantVertices[3]{};
            RE::NiPoint3 wantNormals[3]{};
            RE::NiMatrix3::TransformVertices(rotate, translate, 3, vertices, wantVertices);
            RE::NiMatrix3::TransformVertices(rotate, RE::NiPoint3{}, 3, normals, wantNormals);
            for (int i = 0; i < 3; ++i) {
                if (!isNear(outVertices[i], wantVertices[i], 1e-4F) || !isNear(outNormals[i], wantNormals[i], 1e-5F)) {
                    ctx.note("TransformVerticesAndNormals",
                        std::format("point {}: ({:.4f}, {:.4f}, {:.4f}) against ({:.4f}, {:.4f}, {:.4f})",
                            i,
                            outVertices[i].x,
                            outVertices[i].y,
                            outVertices[i].z,
                            wantVertices[i].x,
                            wantVertices[i].y,
                            wantVertices[i].z));
                    return "TransformVerticesAndNormals differs from TransformVertices";
                }
            }

            RE::NiTransform transform{};
            transform.rotate = rotate;
            transform.translate = translate;
            transform.scale = 1.5F;
            RE::NiPoint3 points[3]{};
            transform.TransformPoints(3, vertices, points);
            for (int i = 0; i < 3; ++i) {
                const auto want = transform * vertices[i];
                if (!isNear(points[i], want, 1e-3F)) {
                    ctx.note("TransformPoints",
                        std::format("point {}: ({:.4f}, {:.4f}, {:.4f}) against ({:.4f}, {:.4f}, {:.4f})", i, points[i].x, points[i].y, points[i].z, want.x, want.y, want.z));
                    return "NiTransform::TransformPoints differs from the point operator";
                }
            }
            return std::nullopt;
        }

        /**
         * Snap zeroes the tiny components and keeps the others (1.10.163 and VR; 1.10.984+ have no function of it).
         */
        std::optional<std::string> checkSnap(Context& ctx)
        {
            const auto runtime = re::runtimeIndex();
            if (runtime == 1 || runtime == 2) {
                ctx.note("Snap", "not on this runtime: 1.10.984+ inline it into NiQuaternion::SaveBinary");
                return std::nullopt;
            }
            RE::NiQuaternion quaternion{};
            quaternion.w = 0.5F;
            quaternion.x = 1e-12F;
            quaternion.y = -0.25F;
            quaternion.z = -1e-12F;
            quaternion.Snap();
            const auto bits = [](const float a_value) {
                return std::bit_cast<std::uint32_t>(a_value);
            };
            ctx.note("Snap", std::format("(w {}, x {}, y {}, z {})", quaternion.w, quaternion.x, quaternion.y, quaternion.z));
            if (bits(quaternion.x) != 0 || bits(quaternion.z) != 0 || bits(quaternion.w) != bits(0.5F) || bits(quaternion.y) != bits(-0.25F)) {
                return "NiQuaternion::Snap didn't zero exactly the components within epsilon";
            }
            return std::nullopt;
        }

        /**
         * SameTopology on trees of the probe's own nodes: the same tree, a tree of the same shape, one with an extra leaf.
         */
        std::optional<std::string> checkTopology(Context& ctx)
        {
            const auto make = [](const bool a_extra) {
                RE::NiPointer<RE::NiNode> root{ new RE::NiNode(0) };
                auto* left = new RE::NiNode(0);
                left->AttachChild(new RE::NiNode(0), false);
                if (a_extra) {
                    left->AttachChild(new RE::NiNode(0), false);
                }
                root->AttachChild(left, false);
                root->AttachChild(new RE::NiNode(0), false);
                return root;
            };
            const auto first = make(false);
            const auto second = make(false);
            const auto third = make(true);
            const bool self = RE::NiNode::SameTopology(first.get(), first.get());
            const bool alike = RE::NiNode::SameTopology(first.get(), second.get());
            const bool unlike = RE::NiNode::SameTopology(first.get(), third.get());
            ctx.note("SameTopology", std::format("self {}, same shape {}, an extra leaf {}", self, alike, unlike));
            return self && alike && !unlike ? std::nullopt : std::optional<std::string>("NiNode::SameTopology answered wrong on the probe's trees");
        }

        // ---- R14/misc-ni-extra-data

        // NiBinaryExtraData's destructor, whose call of NiFree at +0x1D frees the value (the same offset on all four)
        re::WatchSpec binaryFreeSpec()
        {
            static const REL::Relocation<std::uintptr_t> destructor{ REL::VariantID(935258, 2271018, 0x1C4B6B0) };
            static const REL::Relocation<std::uintptr_t> niFree{ REL::RelocationID(242362, 2268539) };
            return { .binding = "NiBinaryExtraData::~NiBinaryExtraData NiFree", .function = niFree.address(), .site = destructor.address() + 0x1D };
        }

        /**
         * SetValue's buffers: the engine's destructor frees the one SetValue took last with NiFree (the watched call).
         */
        std::optional<std::string> checkBinary(Context& ctx)
        {
            auto& watch = re::installWatch(binaryFreeSpec());
            if (!watch.written()) {
                return "the watch on NiBinaryExtraData's NiFree call wasn't written: " + watch.failure();
            }
            RE::NiPointer<RE::NiBinaryExtraData> binary{ new RE::NiBinaryExtraData("REBenchBinary") };
            auto* first = RE::NiMalloc(16);
            auto* second = RE::NiMalloc(32);
            std::memset(first, 0x11, 16);
            std::memset(second, 0x22, 32);
            binary->SetValue(first, 16);
            binary->SetValue(second, 32);
            const auto value = binary->GetValue();
            const bool held = value.data() == static_cast<const std::byte*>(second) && value.size() == 32;
            const auto before = watch.calls();
            binary.reset();
            const auto calls = watch.recent();
            const bool freed = watch.calls() == before + 1 && !calls.empty() && calls.back().args[0] == reinterpret_cast<std::uintptr_t>(second);
            ctx.note("NiBinaryExtraData",
                std::format("holds the second buffer {}, the destructor's NiFree calls {} -> {} (the last on the second buffer {})", held, before, watch.calls(), freed));
            return held && freed ? std::nullopt : std::optional<std::string>("SetValue didn't hold the new buffer, or the engine's destructor didn't free it with NiFree");
        }

        /**
         * CheckLargeSize changes nothing; Clone copies each cloneable entry into a new container; MoveExtras leaves this
         * container's entries and empties a_source, releasing its own (refcounts read off the objects).
         */
        std::optional<std::string> checkContainer(Context& ctx)
        {
            RE::NiPointer<RE::NiNode> node{ new RE::NiNode(0) };
            RE::NiPointer<RE::NiNode> other{ new RE::NiNode(0) };
            RE::NiPointer<RE::NiIntegerExtraData> integer{ new RE::NiIntegerExtraData("REBenchInt", 7) };
            RE::NiPointer<RE::NiFloatExtraData> number{ new RE::NiFloatExtraData("REBenchFloat", 1.5F) };
            RE::NiPointer<RE::NiIntegerExtraData> moved{ new RE::NiIntegerExtraData("REBenchMoved", 9) };
            if (!node->AddExtraData(integer.get()) || !node->AddExtraData(number.get()) || !other->AddExtraData(moved.get()) || !node->extra || !other->extra) {
                return "set up: the nodes didn't take their extra data";
            }
            auto& container = *node->extra;
            const auto entries = std::vector<RE::NiExtraData*>(container.begin(), container.end());
            container.CheckLargeSize();
            if (std::vector<RE::NiExtraData*>(container.begin(), container.end()) != entries) {
                return "NiExtraDataContainer::CheckLargeSize changed the entries";
            }

            RE::NiCloningProcess cloning{};
            std::uint32_t cloneable = 0;
            for (const auto* entry : entries) {
                cloneable += entry->IsCloneable() ? 1 : 0;
            }
            auto* copy = container.Clone(cloning);
            bool copied = copy && copy != &container && copy->size() == cloneable;
            for (std::uint32_t i = 0; copied && i < copy->size(); ++i) {
                const auto* made = (*copy)[i];
                copied = made && made != entries[i] && made->GetName() == entries[i]->GetName() && className(made) == className(entries[i]);
            }
            ctx.note("Clone", std::format("{} entries, {} cloneable: a new container of {}, copies {}", entries.size(), cloneable, copy ? copy->size() : 0, copied));
            if (copy) {
                RE::NiPointer<RE::NiNode> holder{ new RE::NiNode(0) };
                holder->extra = copy;
                holder->RemoveAllExtraData();
            }
            if (!copied) {
                return "NiExtraDataContainer::Clone didn't make a new container of the cloneable entries' clones";
            }

            const auto refs = [](const RE::NiRefObject* a_object) {
                return a_object->refCount & 0x3FF;
            };
            const auto integerBefore = refs(integer.get());
            const auto movedBefore = refs(moved.get());
            container.MoveExtras(*other->extra);
            const bool kept = std::vector<RE::NiExtraData*>(container.begin(), container.end()) == entries;
            const bool emptied = other->extra->size() == 0;
            ctx.note("MoveExtras",
                std::format("this keeps its two {}, the source emptied {}; refcounts: own entry {} -> {}, the source's {} -> {}",
                    kept,
                    emptied,
                    integerBefore,
                    refs(integer.get()),
                    movedBefore,
                    refs(moved.get())));
            return kept && emptied && refs(integer.get()) == integerBefore && refs(moved.get()) + 1 == movedBefore
                       ? std::nullopt
                       : std::optional<std::string>("MoveExtras didn't keep this container's entries, empty the source and release the source's own");
        }

        // ---- R14/misc-havok-filter

        /**
         * bhkCollisionFilter::ctor in the probe's own static storage: the engine points the singleton at it (read, then
         * put back at once), sets its 10 at +1C and names layers 0..46 and the 29 biped parts from its own name tables
         * (S2/collision-names proves them), the rest empty. The game's filter isn't the reference: the data load's
         * BGSCollisionLayer forms rename its layers by their index (VR 0x61F400).
         */
        Step filterStep(Context& ctx)
        {
            static REL::Relocation<RE::bhkCollisionFilter**> singleton{ REL::RelocationID(469495, 2690149, 469495, 4797438) };
            static REL::Relocation<const char* const*> layerTable{ REL::RelocationID(1355222, 2666840) };
            static REL::Relocation<const char* const*> partTable{ REL::RelocationID(809874, 2666841) };
            // the constructor's two loops, the same on all four exes (VR 0x1E1150D, 0x1E11548)
            constexpr std::size_t NAMED_LAYERS = 47;
            constexpr std::size_t NAMED_PARTS = 29;
            auto* game = RE::bhkCollisionFilter::GetSingleton();
            if (!game) {
                return Step::skip("the game has no collision filter yet");
            }
            alignas(16) static std::byte storage[sizeof(RE::bhkCollisionFilter)]{};
            auto* made = reinterpret_cast<RE::bhkCollisionFilter*>(storage);
            auto* returned = made->ctor();
            auto* pointed = *singleton;
            *singleton = game;
            std::size_t wrongLayers = 0;
            std::size_t firstWrong = SIZE_MAX;
            for (std::size_t i = 0; i < std::size(made->layerNames); ++i) {
                const bool right = i < NAMED_LAYERS ? _stricmp(made->layerNames[i].c_str(), layerTable.get()[i]) == 0 : made->layerNames[i].empty();
                if (!right) {
                    ++wrongLayers;
                    firstWrong = (std::min)(firstWrong, i);
                }
            }
            std::size_t wrongParts = 0;
            for (std::size_t i = 0; i < std::size(made->partNames); ++i) {
                const bool right = i < NAMED_PARTS ? _stricmp(made->partNames[i].c_str(), partTable.get()[i]) == 0 : made->partNames[i].empty();
                wrongParts += right ? 0 : 1;
            }
            std::size_t renamed = 0;
            std::string firstRenamed = "none";
            for (std::size_t i = 0; i < std::size(made->layerNames); ++i) {
                if (!(made->layerNames[i] == game->layerNames[i])) {
                    if (renamed++ == 0) {
                        firstRenamed = std::format("{} '{}' (new '{}')", i, game->layerNames[i].c_str(), made->layerNames[i].c_str());
                    }
                }
            }
            ctx.note("ctor",
                std::format("returned this {}, the singleton pointed at it {} (put back), class '{}', +1C {}",
                    returned == made,
                    pointed == made,
                    className(made),
                    made->nextSystemGroup));
            ctx.note("names",
                std::format("layers unlike the exe's table or not empty {} (first {}), biped parts {}; the game's filter (renamed by the data load) "
                            "differs in {} of 64, first {}",
                    wrongLayers,
                    firstWrong == SIZE_MAX ? std::string("none") : std::to_string(firstWrong),
                    wrongParts,
                    renamed,
                    firstRenamed));
            if (returned != made || pointed != made || className(made) != "bhkCollisionFilter") {
                return Step::fail("the constructor didn't make a bhkCollisionFilter at this and point the singleton at it");
            }
            return wrongLayers == 0 && wrongParts == 0 && made->nextSystemGroup == 10
                       ? Step::pass()
                       : Step::fail("the new filter's layer or part names, or its +1C, aren't what the constructor's tables give");
        }

        // ---- the toolbox probes

        struct Toolbox
        {
            RE::NiPointer<RE::TESObjectREFR> ref;
            std::uint32_t waited = 0;
        };

        /**
         * Places a toolbox of the probe's own 150 units ahead on step 0, waits for its 3D, runs a_check once, deletes it.
         */
        template <class F>
        Step withToolbox(Context& ctx, F&& a_check)
        {
            auto& state = ctx.state<Toolbox>();
            const auto finish = [&](Step a_answer) {
                if (const auto reference = state.ref) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                state.ref = nullptr;
                return a_answer;
            };
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID(TOOLBOX);
                auto* object = base ? base->As<RE::TESBoundObject>() : nullptr;
                const auto* player = RE::PlayerCharacter::GetSingleton();
                if (!object || !player) {
                    return Step::fail("set up: no toolbox base or no player");
                }
                auto position = player->data.location;
                position.x += std::sin(player->data.angle.z) * 150.0F;
                position.y += std::cos(player->data.angle.z) * 150.0F;
                const auto handle = f4cf::game::placeInWorld(*object, position, 0.0F);
                state.ref = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!state.ref) {
                    return Step::fail("set up: the toolbox wasn't placed");
                }
                ctx.ownRef(state.ref->GetFormID());
                return Step::next();
            }
            if (!state.ref->Get3D()) {
                return ++state.waited < PLACING_FRAMES ? Step::next() : finish(Step::fail("set up: the toolbox got no 3D"));
            }
            return finish(a_check(*state.ref));
        }

        template <class Visit>
        void walk(RE::NiAVObject* a_root, Visit a_visit)
        {
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; i < queue.size() && i < 20000; ++i) {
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

        // ---- R14/misc-havok-collision

        std::vector<RE::bhkNPCollisionObject*>& visited()
        {
            static std::vector<RE::bhkNPCollisionObject*> objects;
            return objects;
        }

        void visit(RE::bhkNPCollisionObject* a_object, RE::bhkWorldNS::ObjectRecData&)
        {
            visited().push_back(a_object);
        }

        /**
         * DoObjectRec with a record of the probe's (+0x08 not 0: no flag writes; +0x38 set: recurse) reaches the collision
         * objects GetbhkNPCollisionObject finds walking the toolbox's 3D; HktoNiTransform leaves each one's bytes alone.
         */
        Step collisionCheck(Context& ctx, RE::TESObjectREFR& a_toolbox)
        {
            auto* root = a_toolbox.Get3D();
            std::vector<RE::bhkNPCollisionObject*> found;
            walk(root, [&](RE::NiAVObject& a_object) {
                if (auto* collision = RE::bhkNPCollisionObject::GetbhkNPCollisionObject(&a_object)) {
                    found.push_back(collision);
                }
            });
            if (found.empty()) {
                return Step::skip("the toolbox's 3D has no collision object");
            }
            alignas(16) std::array<std::byte, 0x40> record{};
            const std::uint32_t noFlags = 1;
            std::memcpy(record.data() + 0x08, &noFlags, sizeof(noFlags));
            record[0x38] = std::byte{ 1 };
            visited().clear();
            RE::bhkWorld::DoObjectRec(root, *reinterpret_cast<RE::bhkWorldNS::ObjectRecData*>(record.data()), &visit);
            const auto reached = visited();
            ctx.note("DoObjectRec", std::format("{} collision objects by the walk, {} reached", found.size(), reached.size()));
            if (reached != found) {
                return Step::fail("DoObjectRec didn't reach the collision objects of the toolbox's tree in its order");
            }
            for (auto* collision : found) {
                std::array<std::byte, sizeof(RE::bhkNPCollisionObject)> before{};
                std::memcpy(before.data(), collision, before.size());
                collision->HktoNiTransform();
                if (std::memcmp(before.data(), collision, before.size()) != 0) {
                    return Step::fail("bhkNPCollisionObject::HktoNiTransform changed the object");
                }
            }
            return Step::pass();
        }

        // ---- R14/misc-refr-handle-destroy

        /**
         * Destroy on the toolbox's handle: it stops resolving, and the engine gives the toolbox a new one after.
         */
        Step handleCheck(Context& ctx, RE::TESObjectREFR& a_toolbox)
        {
            using Manager = RE::BSPointerHandleManagerInterface<RE::TESObjectREFR>;
            auto handle = Manager::GetHandle(&a_toolbox);
            const auto value = handle.native_handle();
            const bool resolved = Manager::GetSmartPointer(handle).get() == &a_toolbox;
            Manager::Destroy(handle);
            const bool gone = !Manager::GetSmartPointer(handle);
            const auto fresh = Manager::GetHandle(&a_toolbox);
            const bool renewed = fresh && fresh.native_handle() != value && Manager::GetSmartPointer(fresh).get() == &a_toolbox;
            ctx.note("Destroy",
                std::format("handle {:#x} resolved {}, after Destroy {} (kept {:#x}); a new handle {:#x} resolves {}",
                    value,
                    resolved,
                    gone ? "stops resolving" : "still resolves",
                    handle.native_handle(),
                    fresh.native_handle(),
                    renewed));
            if (!resolved) {
                return Step::fail("set up: the toolbox's handle didn't resolve");
            }
            return gone && renewed && handle.native_handle() == value ? Step::pass() : Step::fail("Destroy didn't retire the handle, or the toolbox got no new one");
        }

        // ---- R14/misc-ni-pose-sequence

        re::WatchSpec populatePoseSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(853472, 2271866) };
            return { .binding = "NiControllerSequence::PopulatePoseSequence", .function = at.address(), .prologues = { "488BC45355", "4053554156", "4053554156", "488BC45355" } };
        }

        RE::NiControllerManager* managerOf(RE::NiAVObject* a_root)
        {
            static REL::Relocation<const RE::NiRTTI*> rtti{ RE::NiControllerManager::Ni_RTTI };
            RE::NiControllerManager* found = nullptr;
            walk(a_root, [&](RE::NiAVObject& a_object) {
                auto* controller = found ? nullptr : a_object.GetController(rtti.get());
                if (controller && className(controller) == "NiControllerManager") {
                    auto* manager = static_cast<RE::NiControllerManager*>(controller);
                    found = manager->GetSequenceCount() > 0 ? manager : nullptr;
                }
            });
            return found;
        }

        /**
         * CreateTempBlendSequence's call of PopulatePoseSequence (watched: this the source, the temp sequence, the reset
         * flag); then a direct call copies the source's frequency and key times into the temp sequence.
         */
        Step poseCheck(Context& ctx, RE::TESObjectREFR& a_toolbox)
        {
            auto* manager = managerOf(a_toolbox.Get3D());
            auto* source = manager ? manager->GetSequenceAt(0) : nullptr;
            if (!source) {
                return Step::fail("set up: the toolbox's 3D has no NiControllerManager with a sequence");
            }
            auto& watch = re::installWatch(populatePoseSpec());
            if (!watch.written()) {
                return Step::fail("the watch on PopulatePoseSequence wasn't written: " + watch.failure());
            }
            const auto before = watch.calls();
            auto* made = manager->CreateTempBlendSequence(source, nullptr);
            const auto calls = watch.recent();
            const bool seen = made && watch.calls() == before + 1 && !calls.empty() && calls.back().args[0] == reinterpret_cast<std::uintptr_t>(source) &&
                              calls.back().args[1] == reinterpret_cast<std::uintptr_t>(made);
            ctx.note("CreateTempBlendSequence",
                std::format("'{}' -> {}; PopulatePoseSequence calls {} -> {}, the last (source, made) {}, reset {}",
                    source->name.c_str(),
                    static_cast<const void*>(made),
                    before,
                    watch.calls(),
                    seen,
                    calls.empty() ? 0 : calls.back().args[4] & 0xFF));
            if (!seen) {
                return Step::fail("CreateTempBlendSequence didn't call PopulatePoseSequence on the source with the sequence it made");
            }
            made->frequency = source->frequency + 1.0F;
            made->beginKeyTime = source->beginKeyTime + 1.0F;
            source->PopulatePoseSequence(made, source->arraySize, nullptr, false);
            const bool copied =
                isNear(made->frequency, source->frequency, 1e-6F) && isNear(made->beginKeyTime, source->beginKeyTime, 1e-6F) && isNear(made->endKeyTime, source->endKeyTime, 1e-6F);
            ctx.note("PopulatePoseSequence",
                std::format("frequency {} / {}, begin {} / {}, end {} / {}",
                    made->frequency,
                    source->frequency,
                    made->beginKeyTime,
                    source->beginKeyTime,
                    made->endKeyTime,
                    source->endKeyTime));
            return copied ? Step::pass() : Step::fail("PopulatePoseSequence didn't copy the source's frequency and key times");
        }

        // ---- R14/misc-refr-model-processor

        /**
         * TESProcessor's destructor (slot 0) on an object of the probe's own with the class's vtable: the base's part
         * puts BSModelProcessor's vtable back and clears the singleton, which the probe sets again at once.
         */
        Step processorStep(Context& ctx)
        {
            auto* game = RE::BSModelDB::BSModelProcessor::GetSingleton();
            const auto gameClass = className(game);
            const auto vtable = REL::Relocation<std::uintptr_t>{ RE::TESModelDB::TESProcessor::VTABLE[0] }.address();
            if (!game || *reinterpret_cast<std::uintptr_t*>(game) != vtable || !gameClass.contains("TESProcessor")) {
                return Step::fail(std::format("the game's model processor isn't a TESModelDB::TESProcessor ('{}')", gameClass));
            }
            alignas(8) std::uintptr_t storage = vtable;
            auto* own = reinterpret_cast<RE::TESModelDB::TESProcessor*>(&storage);
            static_cast<RE::BSModelDB::BSModelProcessor*>(own)->~BSModelProcessor();
            auto* cleared = RE::BSModelDB::BSModelProcessor::GetSingleton();
            RE::BSModelDB::BSModelProcessor::SetSingleton(game);
            const auto after = className(&storage);
            ctx.note("TESProcessor",
                std::format("game '{}'; the own object's class after the destructor '{}', the singleton cleared {} (set back)", gameClass, after, cleared == nullptr));
            return cleared == nullptr && after.contains("BSModelProcessor") ? Step::pass() : Step::fail("the destructor didn't run the base's part (vtable and singleton)");
        }

        // ---- R14/misc-refr-start-workshop

        re::WatchSpec startNearbySpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(937340, 2194880) };
            return { .binding = "Workshop::StartNearbyWorkshop", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        /**
         * Script::StartWorkshop is the StartWorkshop console command's execute function (the game's command table, tested)
         * and calls StartNearbyWorkshop once (watched) away from a workshop, where nothing starts.
         */
        Step startWorkshopStep(Context& ctx)
        {
            const auto* command = RE::SCRIPT_FUNCTION::LocateConsoleCommand("StartWorkshop");
            static const REL::Relocation<std::uintptr_t> bound{ REL::VariantID(1189842, 2205727, 0x51A900) };
            const bool listed = command && reinterpret_cast<std::uintptr_t>(command->executeFunction) == bound.address();
            if (!listed) {
                return Step::fail("the console's StartWorkshop entry doesn't run the bound function");
            }
            auto status = RE::Workshop::StartWorkshopStatus::kOk;
            if (RE::Workshop::FindNearbyWorkshop(status) || status == RE::Workshop::StartWorkshopStatus::kOk) {
                return Step::skip("a workshop is near: the command would start workshop mode");
            }
            auto& watch = re::installWatch(startNearbySpec());
            if (!watch.written()) {
                return Step::fail("the watch on Workshop::StartNearbyWorkshop wasn't written: " + watch.failure());
            }
            const auto before = watch.calls();
            float result = 0.0F;
            std::uint32_t offset = 0;
            const bool answered = RE::Script::StartWorkshop(nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, result, offset);
            ctx.note("StartWorkshop", std::format("status {}, returned {}, StartNearbyWorkshop calls {} -> {}", static_cast<int>(status), answered, before, watch.calls()));
            return answered && watch.calls() == before + 1 ? Step::pass() : Step::fail("the command didn't return true after one StartNearbyWorkshop call");
        }
    }

    REBENCH_PROBE("R14", "misc-ni-math", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "NiMatrix3's SlowToEulerAngleXYZ / ZXY, TransformVerticesAndNormals, Tridiagonal and EigenSolveSymmetric, "
                           "NiTransform::TransformPoints, NiQuaternion::Snap and NiNode::SameTopology against std math, tested bindings and own trees",
        },
        [](Context& ctx) -> Step {
            const auto failed = firstOf({ checkSlowEuler(ctx), checkTridiagonal(ctx), checkTransforms(ctx), checkSnap(ctx), checkTopology(ctx) });
            return failed ? Step::fail(*failed) : Step::pass();
        });

    REBENCH_PROBE("R14", "misc-ni-extra-data", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "NiBinaryExtraData::SetValue against the engine's destructor (its NiFree watched); NiExtraDataContainer's "
                           "CheckLargeSize, Clone and MoveExtras on nodes and extra data of the probe's own",
        },
        [](Context& ctx) -> Step {
            const auto failed = firstOf({ checkBinary(ctx), checkContainer(ctx) });
            return failed ? Step::fail(*failed) : Step::pass();
        });

    REBENCH_PROBE("R14", "misc-havok-filter", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "bhkCollisionFilter::ctor in the probe's own storage: the singleton it points (put back at once), the layer names",
        },
        [](Context& ctx) -> Step {
            return filterStep(ctx);
        });

    REBENCH_PROBE("R14", "misc-havok-collision", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 20,
            .description = "bhkWorld::DoObjectRec and bhkNPCollisionObject::HktoNiTransform on a placed toolbox's 3D, against "
                           "GetbhkNPCollisionObject over its tree",
        },
        [](Context& ctx) -> Step {
            return withToolbox(ctx, [&](RE::TESObjectREFR& a_toolbox) {
                return collisionCheck(ctx, a_toolbox);
            });
        });

    REBENCH_PROBE("R14", "misc-refr-handle-destroy", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 20,
            .description = "BSPointerHandleManagerInterface<TESObjectREFR>::Destroy on a placed toolbox's handle: GetSmartPointer stops resolving it",
        },
        [](Context& ctx) -> Step {
            return withToolbox(ctx, [&](RE::TESObjectREFR& a_toolbox) {
                return handleCheck(ctx, a_toolbox);
            });
        });

    REBENCH_PROBE("R14", "misc-ni-pose-sequence", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 20,
            .description = "NiControllerSequence::PopulatePoseSequence: CreateTempBlendSequence's call of it (watched) and a direct "
                           "call on a placed toolbox's controller manager",
        },
        [](Context& ctx) -> Step {
            return withToolbox(ctx, [&](RE::TESObjectREFR& a_toolbox) {
                return poseCheck(ctx, a_toolbox);
            });
        });

    REBENCH_PROBE("R14", "misc-refr-model-processor", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "TESModelDB::TESProcessor: the game's model processor by RTTI, its destructor on an object of the probe's own",
        },
        [](Context& ctx) -> Step {
            return processorStep(ctx);
        });

    REBENCH_PROBE("R14", "misc-refr-start-workshop", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "Script::StartWorkshop against the console's StartWorkshop entry, and its StartNearbyWorkshop call (watched) away from a workshop",
        },
        [](Context& ctx) -> Step {
            return startWorkshopStep(ctx);
        });
}

// ==============================================================================================================
// part E: cells, land, world, Scaleform
// ==============================================================================================================

// r14 misc part E: the world's per-frame cell steps (watched on the engine's own calls, and called on the probe's own
// scrap arrays), Sky::SetColor on a blend of the probe's, the land data pool, the empty land and marker functions,
// LoadRenderFailureData on a file of the probe's, TESNPC::ReplaceRefModel on a settler of the probe's, and Scaleform's
// render context on a movie of the probe's.

#include <Windows.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DSites.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r14_misc_e
{
    namespace
    {
        using namespace d_common;
        using LoadedLandData = RE::TESObjectLAND::LoadedLandData;
        using MovedRefs = RE::BSScrapArray<RE::NiPointer<RE::TESObjectREFR>>;

        // the frames a watch probe lets the engine run its steps
        constexpr std::uint32_t WATCH_FRAMES = 30;

        // ---- the engine functions the probes watch (prologues og, ng, ae, vr, read off the exes)

        re::WatchSpec gridRunReferenceMovementSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(370190, 2194580) };
            return { .binding = "GridCellArray::RunReferenceMovement", .function = at.address(), .prologues = { "48896C2410", "48896C2410", "48896C2410", "48896C2410" } };
        }

        re::WatchSpec gridUpdateManagedNodesSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1486594, 2194582) };
            return { .binding = "GridCellArray::UpdateManagedNodes", .function = at.address(), .prologues = { "48896C2410", "48896C2410", "48896C2410", "48896C2410" } };
        }

        re::WatchSpec tesUpdateCellAnimationsSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(480366, 2192029, 0xF6860) };
            return { .binding = "TES::UpdateCellAnimations", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec cellRunAnimationsSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1362341, 2200174) };
            return { .binding = "TESObjectCELL::RunAnimations", .function = at.address(), .prologues = { "488BC45553", "488BC448895010", "488BC448895010", "488BC45553" } };
        }

        re::WatchSpec cellRunReferenceMovementSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1203820, 2200173) };
            return { .binding = "TESObjectCELL::RunReferenceMovement",
                .function = at.address(),
                .prologues = { "4C8BDC574883EC60", "4C8BDC574883EC60", "4C8BDC574883EC60", "4C8BDC574883EC60" } };
        }

        re::WatchSpec replaceRefModelSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(203719, 2207456) };
            return { .binding = "TESNPC::ReplaceRefModel", .function = at.address(), .prologues = { "4889542410", "4889542410", "4889542410", "4889542410" } };
        }

        re::WatchSpec contextShutdownSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(81001, 2288260) };
            return { .binding = "Scaleform::Render::ContextImpl::Context::Shutdown",
                .function = at.address(),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec handleFinalizingSnapshotSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(302562, 2288270) };
            return { .binding = "Scaleform::Render::ContextImpl::Context::HandleFinalizingSnapshot",
                .function = at.address(),
                .prologues = { "48896C2420", "48896C2420", "48896C2420", "48896C2420" } };
        }

        re::WatchSpec shutdownRenderingNoLockSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(247655, 2288273) };
            return { .binding = "Scaleform::Render::ContextImpl::Context::ShutdownRenderingNoLock",
                .function = at.address(),
                .prologues = { "40554883EC20", "40564883EC20", "40564883EC20", "40554883EC20" } };
        }

        /**
         * Every call of DestroySnapshot (its start is `test rdx, rdx; je rel32`: no room for a hook), all four in the
         * context's destructor (og 590131, ng / ae 2288210, VR 0x21C86B0), read off the exes.
         */
        re::WatchSpec destroySnapshotSites()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(264493, 2288268) };
            static const std::array<std::vector<std::uintptr_t>, 4> SITES{ {
                { 0x213E5C7, 0x213E5D6, 0x213E5E5, 0x213E63B },
                { 0x1A24CCC, 0x1A24CDB, 0x1A24CEA, 0x1A24D3E },
                { 0x1B403FC, 0x1B4040B, 0x1B4041A, 0x1B4046E },
                { 0x21C86D7, 0x21C86E6, 0x21C86F5, 0x21C874B },
            } };
            return { .binding = "Scaleform::Render::ContextImpl::Context::DestroySnapshot (every call)", .function = at.address(), .sites = d_sites::absolute(SITES) };
        }

        re::WatchSpec addToPropagateImplSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1463104, 2288262) };
            return { .binding = "Scaleform::Render::ContextImpl::Entry::AddToPropagateImpl",
                .function = at.address(),
                .prologues = { "4C8D41284881E100F0FFFF", "4C8D41284881E100F0FFFF", "4C8D41284881E100F0FFFF", "4C8D41284881E100F0FFFF" } };
        }

        // 1.10.984 and 1.11.240 have no int3 before it (the function before ends on its ret): written at plugin load
        re::WatchSpec getWritableDataSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(143615, 2288269) };
            return { .binding = "Scaleform::Render::ContextImpl::Entry::GetWritableData",
                .function = at.address(),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        /**
         * Whether some recent call of a_watch had argument a_index equal to a_want.
         */
        bool sawArg(const re::Watch& a_watch, const std::size_t a_index, const void* a_want)
        {
            for (const auto& call : a_watch.recent()) {
                if (call.args[a_index] == reinterpret_cast<std::uint64_t>(a_want)) {
                    return true;
                }
            }
            return false;
        }

        /**
         * Checks the references a RunReferenceMovement call of the probe's put in a_moved: each a reference standing in
         * one of a_cells.
         */
        std::optional<std::string> movedCheck(Context& ctx, const char* a_what, const MovedRefs& a_moved, const std::set<const RE::TESObjectCELL*>& a_cells)
        {
            std::size_t outside = 0;
            for (const auto& ref : a_moved) {
                if (!ref || !a_cells.contains(ref->GetParentCell())) {
                    ++outside;
                }
            }
            ctx.note(a_what, std::format("{} references moved, {} of them outside the cells it ran on", a_moved.size(), outside));
            if (outside != 0) {
                return std::format("{} put a reference into the array that isn't in its cells", a_what);
            }
            return std::nullopt;
        }

        // ---- R14/misc-world-interior-steps

        /**
         * In an interior the frame runs TES::UpdateCellAnimations on TES and the cell's RunAnimations and
         * RunReferenceMovement on the interior (TES::interiorCell), each watched; the probe's own RunReferenceMovement on
         * the interior puts only references of that cell into its scrap array.
         */
        Step interiorSteps(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ tesUpdateCellAnimationsSpec(), cellRunAnimationsSpec(), cellRunReferenceMovementSpec() };
            const auto watches = installAll(ctx, specs);
            auto* tes = RE::TES::GetSingleton();
            auto* cell = tes ? tes->interiorCell : nullptr;
            if (!cell) {
                return Step::skip("the player is in no interior: coc qasmoke");
            }
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    watch->clear();
                }
                return Step::next();
            }
            if (ctx.step() < WATCH_FRAMES) {
                return Step::next();
            }
            auto why = firstOf({
                judge(ctx, specs[0], *watches[0], argIs(0, tes, "TES")),
                judge(ctx, specs[1], *watches[1], argClass(0, "TESObjectCELL")),
                judge(ctx, specs[2], *watches[2], argClass(0, "TESObjectCELL")),
            });
            if (!why && (!sawArg(*watches[1], 0, cell) || !sawArg(*watches[2], 0, cell))) {
                why = "the frame's RunAnimations / RunReferenceMovement never ran on the interior";
            }
            const auto moving = cell->loadedData ? cell->loadedData->movingRefs.size() : 0;
            ctx.note("interior", std::format("{:08X}, attached {}, {} moving references", cell->GetFormID(), cell->IsAttached(), moving));
            MovedRefs moved;
            cell->RunReferenceMovement(moved);
            if (const auto bad = movedCheck(ctx, "RunReferenceMovement (the probe's call)", moved, { cell }); bad && !why) {
                why = bad;
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R14/misc-world-exterior-steps

        /**
         * In an exterior the frame runs TES::UpdateCellAnimations on TES and the grid's UpdateManagedNodes and
         * RunReferenceMovement on TES::gridCells, each watched; the probe's own RunReferenceMovement on the grid puts
         * only references of the grid's cells into its scrap array.
         */
        Step exteriorSteps(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ tesUpdateCellAnimationsSpec(), gridUpdateManagedNodesSpec(), gridRunReferenceMovementSpec() };
            const auto watches = installAll(ctx, specs);
            auto* tes = RE::TES::GetSingleton();
            auto* grid = tes ? tes->gridCells : nullptr;
            if (!grid || tes->interiorCell) {
                return Step::skip("the player is in no exterior: coc SanctuaryExt");
            }
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    watch->clear();
                }
                return Step::next();
            }
            if (ctx.step() < WATCH_FRAMES) {
                return Step::next();
            }
            auto why = firstOf({
                judge(ctx, specs[0], *watches[0], argIs(0, tes, "TES")),
                judge(ctx, specs[1], *watches[1], argIs(0, grid, "TES::gridCells")),
                judge(ctx, specs[2], *watches[2], argIs(0, grid, "TES::gridCells")),
            });
            std::size_t jobs = 0;
            for (const auto& call : watches[1]->recent()) {
                jobs += call.args[2] != 0 ? 1 : 0;
            }
            ctx.note("UpdateManagedNodes", std::format("{} of the recent calls on a job list", jobs));
            std::set<const RE::TESObjectCELL*> cells;
            const auto side = grid->dimension;
            for (std::uint32_t i = 0; grid->gridCell && i < side * side; ++i) {
                if (grid->gridCell[i].cell) {
                    cells.insert(grid->gridCell[i].cell);
                }
            }
            MovedRefs moved;
            grid->RunReferenceMovement(moved);
            if (const auto bad = movedCheck(ctx, "GridCellArray::RunReferenceMovement (the probe's call)", moved, cells); bad && !why) {
                why = bad;
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R14/misc-world-sky-color

        /**
         * A Sky::COLOR_BLEND as SetColor reads one (VR 0x63D790): four colours as bytes r, g, b, a, then their weights.
         */
        struct OwnBlend
        {
            std::array<std::array<std::uint8_t, 4>, 4> colors{};
            std::array<float, 4> weights{};
        };

        static_assert(sizeof(OwnBlend) == 0x20);

        /**
         * SetColor with one weight at a time on four distinct colours of the probe's and nothing to add: the blend is that
         * colour made 0..1 (each colour goes to another colour space and back, so within 0.02 per channel).
         */
        Step skyColor(Context& ctx)
        {
            auto* sky = RE::Sky::GetSingleton();
            if (!sky) {
                return Step::fail("no Sky");
            }
            OwnBlend blend;
            blend.colors = { { { 200, 40, 90, 255 }, { 10, 220, 30, 255 }, { 60, 70, 250, 255 }, { 128, 128, 128, 255 } } };
            std::string seen;
            std::optional<std::string> why;
            for (std::size_t k = 0; k < 4; ++k) {
                blend.weights = { 0.0F, 0.0F, 0.0F, 0.0F };
                blend.weights[k] = 1.0F;
                RE::NiColor out{ -1.0F, -1.0F, -1.0F };
                sky->SetColor(out, reinterpret_cast<RE::Sky::COLOR_BLEND*>(&blend), 0.0F);
                const std::array<float, 3> got{ out.r, out.g, out.b };
                seen += std::format("{}({:.3f}, {:.3f}, {:.3f}) ", k, got[0], got[1], got[2]);
                for (std::size_t c = 0; c < 3; ++c) {
                    const float want = static_cast<float>(blend.colors[k][c]) / 255.0F;
                    if (std::abs(got[c] - want) > 0.02F && !why) {
                        why = std::format("weight on colour {} gave channel {} = {:.3f}, not {:.3f}", k, c, got[c], want);
                    }
                }
            }
            ctx.note("SetColor", seen);
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R14/misc-world-land-pool

        /**
         * The land data pool's globals, read off LoadedLandData::Request on each exe: free count, in-use count, head of
         * the free list (linked through LoadedLandData::next).
         */
        volatile std::int32_t& landFreeCount()
        {
            static const REL::Relocation<std::int32_t*> value{ REL::RelocationID(999029, 2690809, 999029, 4798098) };
            return *value;
        }

        volatile std::int32_t& landInUse()
        {
            static const REL::Relocation<std::int32_t*> value{ REL::RelocationID(317799, 2690810, 317799, 4798099) };
            return *value;
        }

        LoadedLandData*& landFreeHead()
        {
            static const REL::Relocation<LoadedLandData**> value{ REL::RelocationID(1218914, 2690811, 1218914, 4798100) };
            return *value;
        }

        /**
         * Request then Release in an interior (no land loads there to race them): Request takes the free list's head
         * (or makes one) and counts it in use; Release puts it back at the head while the pool holds fewer than 37
         * (else frees it) and counts it out again.
         */
        Step landPool(Context& ctx)
        {
            if (const auto* tes = RE::TES::GetSingleton(); !tes || !tes->interiorCell) {
                return Step::skip("run it in an interior (coc qasmoke): land loads race the pool in an exterior");
            }
            const auto free0 = landFreeCount();
            const auto used0 = landInUse();
            auto* head0 = landFreeHead();
            auto* next0 = head0 ? head0->next : nullptr;
            auto* data = LoadedLandData::Request();
            const auto free1 = landFreeCount();
            const auto used1 = landInUse();
            auto* head1 = landFreeHead();
            ctx.note("Request",
                std::format("free {} -> {}, in use {} -> {}, head {} -> {}, got {}",
                    free0,
                    free1,
                    used0,
                    used1,
                    static_cast<void*>(head0),
                    static_cast<void*>(head1),
                    static_cast<void*>(data)));
            if (!data) {
                return Step::fail("Request gave no data");
            }
            std::optional<std::string> why;
            if (used1 != used0 + 1) {
                why = "Request didn't count the data in use";
            } else if (head0 && (data != head0 || free1 != free0 - 1 || head1 != next0)) {
                why = "Request didn't take the free list's head";
            } else if (!head0 && (free1 != free0 || head1)) {
                why = "Request with an empty free list changed the list";
            }
            const bool kept = free1 + used1 < 0x25;
            LoadedLandData::Release(data);
            const auto free2 = landFreeCount();
            const auto used2 = landInUse();
            auto* head2 = landFreeHead();
            ctx.note("Release", std::format("free {} -> {}, in use {} -> {}, head {}, kept {}", free1, free2, used1, used2, static_cast<void*>(head2), kept));
            if (!why && used2 != used1 - 1) {
                why = "Release didn't count the data out";
            }
            if (!why && kept && (head2 != data || free2 != free1 + 1 || data->next != head1)) {
                why = "Release didn't put the data back at the free list's head";
            }
            if (!why && !kept && (head2 != head1 || free2 != free1)) {
                why = "Release of a full pool changed the free list";
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R14/misc-world-noops

        /**
         * The queued attach system's global (og 253272, ng 2690879, ae 4798172), which InitQueuedAttachSystem fills once.
         */
        void* queuedAttachSystem()
        {
            static const REL::Relocation<void**> value{ REL::RelocationID(253272, 2690879, 253272, 4798172) };
            return *value;
        }

        RE::TESObjectLAND* anyLand(RE::TESObjectCELL* a_cell)
        {
            if (a_cell && a_cell->cellLand) {
                return a_cell->cellLand;
            }
            const auto& [map, lock] = RE::TESForm::GetAllForms();
            const RE::BSAutoReadLock locker{ lock.get() };
            if (map) {
                for (const auto& [id, form] : *map) {
                    if (form && form->GetFormType() == RE::ENUM_FORM_ID::kLAND) {
                        return static_cast<RE::TESObjectLAND*>(form);
                    }
                }
            }
            return nullptr;
        }

        /**
         * The engine's empty and settled functions, called: ClearLandShaderBuffers and RemoveFromLandShaderBuffers (a
         * land's fields and the land pool stay as they were), InitQueuedAttachSystem (its global, made at startup, stays),
         * IsEditorMarker (false on every reference of the player's cell).
         */
        Step noops(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            if (!cell) {
                return Step::fail("the player is in no cell");
            }
            const auto free0 = landFreeCount();
            const auto used0 = landInUse();
            RE::TESObjectLAND::ClearLandShaderBuffers();
            auto* land = anyLand(cell);
            const auto* loaded = land ? land->loadedData : nullptr;
            const auto* landCell = land ? land->parentCell : nullptr;
            RE::TESObjectLAND::RemoveFromLandShaderBuffers(land);
            std::optional<std::string> why;
            if (landFreeCount() != free0 || landInUse() != used0) {
                why = "ClearLandShaderBuffers or RemoveFromLandShaderBuffers changed the land pool";
            } else if (land && (land->loadedData != loaded || land->parentCell != landCell)) {
                why = "RemoveFromLandShaderBuffers changed the land";
            }
            ctx.note("land", land ? std::format("{:08X}, loaded data {}", land->GetFormID(), static_cast<const void*>(loaded)) : "none in the form map");

            auto* system = queuedAttachSystem();
            RE::TESObjectCELL::InitQueuedAttachSystem();
            ctx.note("queued attach system", std::format("{} -> {}", system, queuedAttachSystem()));
            if (!why && (!system || queuedAttachSystem() != system)) {
                why = "the queued attach system wasn't made at startup, or InitQueuedAttachSystem made it again";
            }

            std::size_t refs = 0;
            std::size_t markers = 0;
            std::size_t answeredTrue = 0;
            cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                ++refs;
                const auto* base = a_ref->GetObjectReference();
                // XMarker 0x3B, XMarkerHeading 0x34: the editor markers a test of the kind would answer for
                markers += base && (base->GetFormID() == 0x3B || base->GetFormID() == 0x34) ? 1 : 0;
                answeredTrue += a_ref->IsEditorMarker() ? 1 : 0;
                return RE::BSContainer::ForEachResult::kContinue;
            });
            answeredTrue += player->IsEditorMarker() ? 1 : 0;
            ctx.note("IsEditorMarker", std::format("{} references and the player ({} marker references): {} answered true", refs, markers, answeredTrue));
            if (!why && answeredTrue != 0) {
                why = "IsEditorMarker answered true";
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R14/misc-world-render-failure

        /**
         * A BSFile the engine's constructor makes in storage of the probe's own (OG 10739 / NG 2268933, as
         * OverloadProbes' BSFile probe): mode 3 opens an existing file to read and write. Its destructor is the
         * engine's (vtable slot 0, without freeing).
         */
        class OwnBSFile
        {
        public:
            OwnBSFile(const std::filesystem::path& a_path, const std::int32_t a_mode)
            {
                using ctor_t = RE::BSFile* (*)(void*, const char*, std::int32_t, std::uint64_t, bool);
                static REL::Relocation<ctor_t> ctor{ REL::RelocationID(10739, 2268933) };
                const auto text = a_path.string();
                _file = ctor(_storage->bytes.data(), text.c_str(), a_mode, 0x800, false);
            }

            OwnBSFile(const OwnBSFile&) = delete;
            OwnBSFile& operator=(const OwnBSFile&) = delete;

            ~OwnBSFile()
            {
                if (_file) {
                    using dtor_t = void* (*)(void*, std::uint32_t);
                    (*reinterpret_cast<dtor_t* const*>(_file))[0](_file, 0);
                }
            }

            [[nodiscard]] RE::BSFile* get() const noexcept
            {
                return _file;
            }

        private:
            struct alignas(16) Storage
            {
                std::array<std::byte, sizeof(RE::BSFile)> bytes{};
            };

            std::unique_ptr<Storage> _storage{ std::make_unique<Storage>() };
            RE::BSFile* _file = nullptr;
        };

        template <class T>
        T readAt(const void* a_record, const std::size_t a_offset)
        {
            T value{};
            std::memcpy(&value, static_cast<const std::byte*>(a_record) + a_offset, sizeof(T));
            return value;
        }

        /**
         * LoadRenderFailureData on a file of the probe's: a header line and one record line for the player's cell. The
         * list gets one record: the five numbers at 00 .. 10, the cell by its form ID at 20, the position at 28, and the
         * rotation of angles 0 at 40 (the identity). The probe frees the record and deletes the file.
         */
        Step renderFailure(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            if (!cell) {
                return Step::fail("the player is in no cell");
            }
            const auto path = std::filesystem::temp_directory_path() / "REBench-r14-renderfailure.txt";
            const RemoveOnExit remove(path);
            {
                std::ofstream out(path, std::ios::binary);
                out << "header\r\n" << std::format("({:X})\t(1.5, 2.5, 3.5)\t(0.0, 0.0, 0.0)\t77\t11\t12\t13\t14\r\n", cell->GetFormID());
            }
            RE::BSSimpleList<RE::TESObjectCELL::RENDER_FAILURE_DATA*> list;
            {
                OwnBSFile file(path, 3);
                if (!file.get() || className(file.get()) != "BSFile") {
                    return Step::fail("the engine's BSFile constructor made no BSFile");
                }
                RE::TESObjectCELL::LoadRenderFailureData(file.get(), &list);
            }
            std::vector<RE::TESObjectCELL::RENDER_FAILURE_DATA*> records;
            for (auto* record : list) {
                records.push_back(record);
            }
            std::optional<std::string> why;
            if (records.size() != 1 || !records[0]) {
                why = std::format("the list got {} records, not 1", records.size());
            } else {
                const void* record = records[0];
                const std::array<std::uint32_t, 4> numbers{ readAt<std::uint32_t>(record, 0),
                    readAt<std::uint32_t>(record, 4),
                    readAt<std::uint32_t>(record, 8),
                    readAt<std::uint32_t>(record, 0xC) };
                const auto big = readAt<std::uint64_t>(record, 0x10);
                const auto* recordCell = readAt<const RE::TESObjectCELL*>(record, 0x20);
                const std::array<float, 3> position{ readAt<float>(record, 0x28), readAt<float>(record, 0x2C), readAt<float>(record, 0x30) };
                float offIdentity = 0.0F;
                for (std::size_t row = 0; row < 3; ++row) {
                    for (std::size_t col = 0; col < 3; ++col) {
                        const float want = row == col ? 1.0F : 0.0F;
                        offIdentity = (std::max)(offIdentity, std::abs(readAt<float>(record, 0x40 + row * 0x10 + col * 4) - want));
                    }
                }
                ctx.note("record",
                    std::format("numbers {} {} {} {} {}, cell {}, position ({}, {}, {}), off the identity {}",
                        numbers[0],
                        numbers[1],
                        numbers[2],
                        numbers[3],
                        big,
                        static_cast<const void*>(recordCell),
                        position[0],
                        position[1],
                        position[2],
                        offIdentity));
                if (numbers != std::array<std::uint32_t, 4>{ 11, 12, 13, 14 } || big != 77) {
                    why = "the record's numbers aren't the line's";
                } else if (recordCell != RE::TESForm::GetFormByID<RE::TESObjectCELL>(cell->GetFormID())) {
                    why = "the record's cell isn't the line's form ID's cell";
                } else if (std::abs(position[0] - 1.5F) > 0.001F || std::abs(position[1] - 2.5F) > 0.001F || std::abs(position[2] - 3.5F) > 0.001F) {
                    why = "the record's position isn't the line's";
                } else if (offIdentity > 0.0001F) {
                    why = "the record's rotation of angles 0 isn't the identity";
                }
            }
            for (auto* record : records) {
                RE::free(record);
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R14/misc-world-replace-model

        struct ReplaceRun
        {
            RE::ObjectRefHandle settler;
            std::uint32_t placedAt = 0;
            std::uint32_t calledAt = 0;
            std::string failure;
        };

        /**
         * On a settler of the probe's: TESObjectREFR::ReplaceModel (tested) hands the settler and its base to
         * ReplaceRefModel (watched: args base, settler); the probe's own ReplaceRefModel leaves the settler with 3D
         * again within 120 frames. The settler is deleted at the end.
         */
        Step replaceModel(Context& ctx)
        {
            auto& run = ctx.state<ReplaceRun>();
            const auto spec = replaceRefModelSpec();
            auto& watch = re::installWatch(spec);
            const auto finish = [&](Step a_answer) {
                removeSettler(ctx, run.settler);
                return a_answer;
            };
            if (ctx.step() == 0) {
                if (!watch.written()) {
                    return Step::fail("no hook on ReplaceRefModel: " + watch.failure());
                }
                run.settler = placeSettler(ctx);
                if (!run.settler) {
                    return Step::fail("no settler placed");
                }
                return Step::next();
            }
            const auto ref = run.settler.get();
            auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
            if (!actor) {
                return finish(Step::fail("the settler is gone"));
            }
            auto* npc = actor->GetObjectReference() ? actor->GetObjectReference()->As<RE::TESNPC>() : nullptr;
            if (!npc) {
                return finish(Step::fail("the settler's base isn't a TESNPC"));
            }
            if (run.calledAt == 0) {
                if (!actor->Get3D()) {
                    return ctx.step() < 300 ? Step::next() : finish(Step::fail("the settler got no 3D"));
                }
                watch.clear();
                const bool replaced = actor->ReplaceModel();
                const auto calls = watch.recent();
                const bool reached = std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                    return a_call.args[0] == reinterpret_cast<std::uint64_t>(npc) && a_call.args[1] == reinterpret_cast<std::uint64_t>(actor);
                });
                ctx.note("ReplaceModel", std::format("answered {}, {} ReplaceRefModel calls, (base, settler) among them {}", replaced, calls.size(), reached));
                if (!replaced || !reached) {
                    return finish(Step::fail("ReplaceModel on the settler didn't hand it and its base to ReplaceRefModel"));
                }
                npc->ReplaceRefModel(actor);
                run.calledAt = ctx.step();
                return Step::next();
            }
            if (actor->Get3D()) {
                ctx.note("ReplaceRefModel", std::format("3D again {} frames after the probe's call", ctx.step() - run.calledAt));
                return finish(Step::pass());
            }
            return ctx.step() - run.calledAt < 120 ? Step::next() : finish(Step::fail("the settler had no 3D 120 frames after ReplaceRefModel"));
        }

        // ---- a movie of the probe's own

        /**
         * A menu that is never registered or shown: it only holds the probe's movie.
         */
        class ProbeMenu : public RE::IMenu
        {};

        RE::Scaleform::Render::Context& contextOf(ProbeMenu& a_menu)
        {
            return static_cast<RE::Scaleform::GFx::MovieImpl&>(*a_menu.uiMovie).renderContext;
        }

        // ---- R14/misc-sf-context-teardown

        // the probe's menus: std::any (Context::state) holds only copyable state
        std::unique_ptr<ProbeMenu> g_teardownMenu;
        std::unique_ptr<ProbeMenu> g_entryMenu;

        // the teardown probe's context and whether HandleFinalizingSnapshot / ShutdownRenderingNoLock ran on it: set by
        // the watches' after-checks, as Capture runs HandleFinalizingSnapshot on every movie each frame (more calls than
        // a watch's ring keeps)
        std::atomic<std::uint64_t> g_teardownContext{ 0 };
        std::atomic<bool> g_finalizedOurs{ false };
        std::atomic<bool> g_renderingShutOurs{ false };

        struct TeardownRun
        {
            const void* context = nullptr;
            std::array<const void*, 4> snapshots{};
            bool hadRenderer = false;
            std::uint32_t droppedAt = 0;
        };

        /**
         * The probe's movie goes with its menu: its context's destructor runs Shutdown (which runs
         * HandleFinalizingSnapshot, and ShutdownRenderingNoLock when the context has a renderer) and DestroySnapshot on
         * the context's snapshots, each watched on the probe's context (read before the movie went). HandleFinalizingSnapshot
         * and ShutdownRenderingNoLock are judged by after-checks on the probe's context, not by the watches' rings.
         */
        Step contextTeardown(Context& ctx)
        {
            auto& run = ctx.state<TeardownRun>();
            const std::vector<re::WatchSpec> specs{ contextShutdownSpec(), handleFinalizingSnapshotSpec(), shutdownRenderingNoLockSpec(), destroySnapshotSites() };
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                g_teardownMenu = std::make_unique<ProbeMenu>();
                if (!RE::BSScaleformManager::GetSingleton()->LoadMovieEx(*g_teardownMenu, "Interface/FaderMenu.swf") || !g_teardownMenu->uiMovie) {
                    g_teardownMenu.reset();
                    return Step::fail("LoadMovieEx gave the probe's menu no movie");
                }
                return Step::next();
            }
            if (run.droppedAt == 0) {
                auto& context = contextOf(*g_teardownMenu);
                run.context = &context;
                for (std::size_t i = 0; i < 4; ++i) {
                    run.snapshots[i] = context.snapshots[i];
                }
                run.hadRenderer = context.renderer != nullptr;
                ctx.note("context",
                    std::format("{}, renderer {}, snapshots {} {} {} {}", run.context, run.hadRenderer, run.snapshots[0], run.snapshots[1], run.snapshots[2], run.snapshots[3]));
                for (auto* watch : watches) {
                    watch->clear();
                }
                g_teardownContext.store(reinterpret_cast<std::uint64_t>(run.context));
                g_finalizedOurs.store(false);
                g_renderingShutOurs.store(false);
                watches[1]->setAfter([](const re::WatchCall& a_call) {
                    if (a_call.args[0] == g_teardownContext.load()) {
                        g_finalizedOurs.store(true);
                    }
                });
                watches[2]->setAfter([](const re::WatchCall& a_call) {
                    if (a_call.args[0] == g_teardownContext.load()) {
                        g_renderingShutOurs.store(true);
                    }
                });
                g_teardownMenu.reset();
                run.droppedAt = ctx.step();
                return Step::next();
            }
            if (ctx.step() - run.droppedAt < WATCH_FRAMES) {
                return Step::next();
            }
            const auto onOurs = [&](const re::Watch& a_watch) {
                return sawArg(a_watch, 0, run.context);
            };
            std::optional<std::string> why;
            if (!onOurs(*watches[0])) {
                why = "the engine never ran Shutdown on the probe's movie's context";
            } else if (!g_finalizedOurs.load()) {
                why = "Shutdown on the probe's context didn't run HandleFinalizingSnapshot on it";
            }
            std::size_t destroyed = 0;
            for (const auto& call : watches[3]->recent()) {
                if (call.args[0] != reinterpret_cast<std::uint64_t>(run.context)) {
                    continue;
                }
                ++destroyed;
                const auto* snapshot = reinterpret_cast<const void*>(call.args[1]);
                if (snapshot && std::ranges::find(run.snapshots, snapshot) == run.snapshots.end() && !why) {
                    why = "DestroySnapshot got a snapshot that wasn't one of the context's";
                }
            }
            for (const auto& call : watches[0]->recent()) {
                if (call.args[0] == reinterpret_cast<std::uint64_t>(run.context)) {
                    ctx.note("Shutdown", std::format("wait {}", call.args[1] & 0xFF));
                }
            }
            ctx.note("DestroySnapshot", std::format("{} calls on the probe's context", destroyed));
            const bool finalized = g_finalizedOurs.load();
            const bool renderingShut = g_renderingShutOurs.load();
            watches[1]->setAfter({});
            watches[2]->setAfter({});
            g_teardownContext.store(0);
            ctx.note("HandleFinalizingSnapshot",
                watches[1]->written() ? std::format("on the probe's context {} ({} calls in all: Capture runs it on every movie)", finalized, watches[1]->calls())
                                      : "no hook: " + watches[1]->failure());
            ctx.note("ShutdownRenderingNoLock", std::format("on the probe's context {} (it had a renderer: {})", renderingShut, run.hadRenderer));
            if (!why && destroyed == 0) {
                why = "the context's destructor never ran DestroySnapshot on it";
            }
            if (!why && run.hadRenderer && !renderingShut) {
                why = "a context with a renderer shut down without ShutdownRenderingNoLock";
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R14/misc-sf-entry

        using RE::Scaleform::Render::ContextImpl::Entry;
        using RE::Scaleform::Render::ContextImpl::EntryPage;

        /**
         * An entry's page (entries live in 4 KB pages, the page header first) and its index there: the arithmetic
         * GetWritableData and TreeNode::SetVisible start with (VR 0x21CB9AE).
         */
        EntryPage* pageOf(const Entry& a_entry, std::size_t& a_index)
        {
            const auto address = reinterpret_cast<std::uintptr_t>(&a_entry);
            const auto page = address & ~static_cast<std::uintptr_t>(0xFFF);
            a_index = (address - page - offsetof(EntryPage, entries)) / sizeof(Entry);
            return reinterpret_cast<EntryPage*>(page);
        }

        /**
         * The head of the propagate list of the entry's page's snapshot: the snapshot's list at +0x40 (VR 0x21CB25B,
         * the same on og, ng, ae), not declared in CL.
         */
        void** propagateRoot(const Entry& a_entry)
        {
            std::size_t index = 0;
            auto* page = pageOf(a_entry, index);
            return reinterpret_cast<void**>(reinterpret_cast<std::byte*>(page->snapshot) + 0x40);
        }

        /**
         * On the probe's movie's render root: GetWritableData answers the root's slot of its snapshot page and leaves a
         * change record of the root's with the bits; the engine's SetVisible reaches GetWritableData with (root, 4)
         * (watched from plugin load); AddToPropagateImpl, when the root isn't linked yet, links its node at the head of
         * its snapshot's list. The engine's own AddToPropagateImpl calls leave their entry linked (read in the call).
         */
        Step entryCalls(Context& ctx)
        {
            auto& writable = re::installWatch(getWritableDataSpec());
            auto& propagate = re::installWatch(addToPropagateImplSpec());
            if (ctx.step() == 0) {
                if (!writable.written() || !propagate.written()) {
                    return Step::fail("no hook: " + writable.failure() + " " + propagate.failure());
                }
                keepText(propagate, [](const re::WatchCall& a_call) {
                    const auto* entry = reinterpret_cast<const Entry*>(a_call.args[0]);
                    return std::string(entry && entry->node.prev && *propagateRoot(*entry) == &entry->node ? "linked" : "unlinked");
                });
                propagate.clear();
                g_entryMenu = std::make_unique<ProbeMenu>();
                if (!RE::BSScaleformManager::GetSingleton()->LoadMovieEx(*g_entryMenu, "Interface/FaderMenu.swf") || !g_entryMenu->uiMovie) {
                    g_entryMenu.reset();
                    return Step::fail("LoadMovieEx gave the probe's menu no movie");
                }
                return Step::next();
            }
            if (ctx.step() < WATCH_FRAMES) {
                return Step::next();
            }
            const auto finish = [&](Step a_answer) {
                g_entryMenu.reset();
                return a_answer;
            };
            auto* root = static_cast<RE::Scaleform::GFx::MovieImpl&>(*g_entryMenu->uiMovie).renderRoot.get();
            if (!root) {
                return finish(Step::fail("the probe's movie has no render root"));
            }
            Entry& entry = *root;
            std::optional<std::string> why;

            writable.clear();
            root->SetVisible(false);
            root->SetVisible(true);
            const bool engineReached = std::ranges::any_of(writable.recent(), [&](const re::WatchCall& a_call) {
                return a_call.args[0] == reinterpret_cast<std::uint64_t>(&entry) && (a_call.args[1] & 0xFFFFFFFF) == 4;
            });
            ctx.note("SetVisible", std::format("GetWritableData(root, 4) seen {}", engineReached));
            if (!engineReached) {
                why = "TreeNode::SetVisible on the root never reached GetWritableData(root, 4)";
            }

            auto* data = entry.GetWritableData(4);
            std::size_t index = 0;
            auto* page = pageOf(entry, index);
            auto* slot = page->snapshotPage ? page->snapshotPage->data[index] : nullptr;
            auto* change = entry.change;
            ctx.note("GetWritableData",
                std::format("{} (slot {} of the page: {}), change {} of node {} bits {:#x}",
                    static_cast<void*>(data),
                    index,
                    static_cast<void*>(slot),
                    static_cast<void*>(change),
                    change ? static_cast<void*>(change->node) : nullptr,
                    change ? change->changeBits : 0));
            if (!why && (!data || data != slot)) {
                why = "GetWritableData didn't answer the root's slot of its snapshot page";
            } else if (!why && (!change || change->node != &entry || (change->changeBits & 4) == 0)) {
                why = "GetWritableData left no change record of the root with its bits";
            }

            if (!entry.node.prev) {
                entry.AddToPropagateImpl();
                auto** head = propagateRoot(entry);
                const bool linked = *head == &entry.node && reinterpret_cast<void*>(entry.node.next) == static_cast<void*>(head);
                ctx.note("AddToPropagateImpl (the probe's)", std::format("linked at the snapshot's head {}", linked));
                if (!why && !linked) {
                    why = "AddToPropagateImpl didn't link the root's node at its snapshot's list head";
                }
            } else {
                ctx.note("AddToPropagateImpl (the probe's)", "not called: the root is linked already");
            }
            std::size_t linkedCalls = 0;
            std::size_t calls = 0;
            for (const auto& call : propagate.recent()) {
                ++calls;
                linkedCalls += keptText(call) == "linked" ? 1 : 0;
            }
            ctx.note("AddToPropagateImpl (the engine's)", std::format("{} of {} recent calls left their entry linked ({} calls)", linkedCalls, calls, propagate.calls()));
            if (!why && linkedCalls != calls) {
                why = "an engine call of AddToPropagateImpl left its entry unlinked";
            }
            return finish(why ? Step::fail(*why) : Step::pass());
        }

        // ---- R14/misc-sf-system-destroy

        /**
         * GFx::System::Destroy, never called (it destroys Scaleform's global heap): its code is a jump to
         * Scaleform::System::Destroy (og 1274615, ng 2722365, ae 4493949), by the Address Library's name.
         */
        Step systemDestroy(Context& ctx)
        {
            static const REL::Relocation<std::uintptr_t> binding{ REL::VariantID(20550, 2722366, 0x20C9BF0) };
            static const REL::Relocation<std::uintptr_t> target{ REL::RelocationID(1274615, 2722365, 1274615, 4493949) };
            const auto* code = reinterpret_cast<const std::uint8_t*>(binding.address());
            std::int32_t rel = 0;
            std::memcpy(&rel, code + 1, sizeof(rel));
            const auto lands = binding.address() + 5 + static_cast<std::intptr_t>(rel);
            ctx.note("GFx::System::Destroy", std::format("first byte {:#04x}, lands at {:#x}, Scaleform::System::Destroy at {:#x}", code[0], lands, target.address()));
            return code[0] == 0xE9 && lands == target.address() ? Step::pass() : Step::fail("GFx::System::Destroy isn't the jump to Scaleform::System::Destroy");
        }
    }

    REBENCH_PROBE("R14", "misc-world-interior-steps", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = WATCH_FRAMES + 30,
            .description = "In an interior: the frame's TES::UpdateCellAnimations (on TES), TESObjectCELL::RunAnimations and "
                           "RunReferenceMovement (on the interior), watched; the probe's RunReferenceMovement on the interior "
                           "moves only that cell's references into its scrap array",
        },
        interiorSteps);

    REBENCH_PROBE("R14", "misc-world-exterior-steps", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world", "exterior" },
            .frameBudget = WATCH_FRAMES + 30,
            .description = "In an exterior: the frame's TES::UpdateCellAnimations (on TES), GridCellArray::UpdateManagedNodes "
                           "and RunReferenceMovement (on TES::gridCells), watched; the probe's grid RunReferenceMovement moves "
                           "only the grid's cells' references into its scrap array",
        },
        exteriorSteps);

    REBENCH_PROBE("R14", "misc-world-sky-color", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "Sky::SetColor with a blend of the probe's, one weight at a time: the weighted colour made 0..1",
        },
        skyColor);

    REBENCH_PROBE("R14", "misc-world-land-pool", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESObjectLAND::LoadedLandData::Request then Release in an interior, against the pool's free count, "
                           "in-use count and free list",
        },
        landPool);

    REBENCH_PROBE("R14", "misc-world-noops", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ClearLandShaderBuffers and RemoveFromLandShaderBuffers leave the land and its pool, "
                           "InitQueuedAttachSystem its global as they were; IsEditorMarker is false on the cell's references",
        },
        noops);

    REBENCH_PROBE("R14", "misc-world-render-failure", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESObjectCELL::LoadRenderFailureData on a file of the probe's: one record with the line's numbers, "
                           "cell, position and an identity rotation (file deleted, record freed)",
        },
        renderFailure);

    REBENCH_PROBE("R14", "misc-world-replace-model", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 450,
            .description = "On a settler of the probe's: ReplaceModel (tested) hands (base, settler) to TESNPC::ReplaceRefModel "
                           "(watched); the probe's ReplaceRefModel gives the settler 3D again (settler deleted)",
        },
        replaceModel);

    REBENCH_PROBE("R14", "misc-sf-context-teardown", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .frameBudget = WATCH_FRAMES + 30,
            .description = "The probe's movie goes with its menu: Shutdown, HandleFinalizingSnapshot, ShutdownRenderingNoLock "
                           "(with a renderer) and DestroySnapshot of the context's snapshots run on its render context (watched)",
        },
        contextTeardown);

    REBENCH_PROBE("R14", "misc-sf-entry", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = WATCH_FRAMES + 30,
            .description = "On the probe's movie's render root: GetWritableData answers its snapshot slot with a change "
                           "record, SetVisible reaches it (watched from load), AddToPropagateImpl links the node; the engine's "
                           "AddToPropagateImpl calls leave their entry linked",
            .atLoad =
                [] {
                    installAtLoad({ getWritableDataSpec() });
                },
        },
        entryCalls);

    REBENCH_PROBE("R14", "misc-sf-system-destroy", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 5,
            .description = "Scaleform::GFx::System::Destroy (never called: it destroys Scaleform's global heap) is the jump "
                           "to Scaleform::System::Destroy",
        },
        systemDestroy);
}
