// Round 35 (R35a), VR only: what FO4VR gives an image space effect's Render (virtual 01) as its third argument, over every effect
// the frame draws. FO4-CommonLib's virtual has two arguments, as flat's.

#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BSShaderUtil.h"
#include "REL/Guarded.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R31_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r35a_effects
{
    namespace
    {
        using namespace d_common;
        using Call = re::WatchCall;
        using RenderState = RE::BSShaderUtil::SceneRenderState;

        /**
         * A function that stands in slot 1 of an ImageSpaceEffect's vtable, with its first instruction.
         */
        struct Render
        {
            std::uint32_t rva;
            std::string_view prologue;
        };

        // every one of Fallout4VR.exe 1.2.72 but 0x27DB2F0, which is a lone ret: BSImagespaceShader's own first, which 142 effects have
        constexpr std::array RENDERS{
            Render{ 0x2908E30, "48895C2410" },
            Render{ 0x28FD6F0, "4C89442418" },
            Render{ 0x28FE720, "4C894C2420" },
            Render{ 0x27DAE20, "48895C2408" },
            Render{ 0x27DA990, "48895C2408" },
            Render{ 0x27DABB0, "48895C2408" },
            Render{ 0x27DA730, "48895C2408" },
            Render{ 0x27DAF30, "48895C2408" },
            Render{ 0x2906D50, "48895C2408" },
            Render{ 0x27DB300, "48895C2408" },
            Render{ 0x27DB3F0, "48895C2408" },
            Render{ 0x27DB790, "48895C2408" },
            Render{ 0x27DB5B0, "48895C2408" },
            Render{ 0x27DB490, "48895C2408" },
            Render{ 0x27DB100, "48895C2408" },
            Render{ 0x27DB180, "48895C2408" },
            Render{ 0x27DB250, "48895C2408" },
            Render{ 0x27DB200, "40534881EC80000000" },
            Render{ 0x27FC6E0, "48895C2408" },
            Render{ 0x2883360, "488BC448895818" },
            Render{ 0x28868E0, "4C89442418" },
            Render{ 0x289BED0, "488BC448895010" },
            Render{ 0x28A72B0, "48895C2408" },
            Render{ 0x28A8B20, "48895C2408" },
            Render{ 0x28FF930, "48895C2408" },
            Render{ 0x2903700, "488BC44C894820" },
            Render{ 0x2904E20, "48895C2408" },
            Render{ 0x2906340, "48895C2418" },
            Render{ 0x29074D0, "48895C2408" },
            Render{ 0x29081F0, "48895C2408" },
            Render{ 0x290AEC0, "4889542410" },
            Render{ 0x290B9B0, "488BC448895810" },
            Render{ 0x290C5C0, "48895C2408" },
        };

        /**
         * What an effect's calls had as their third argument.
         */
        struct Seen
        {
            std::uint32_t states = 0;
            std::uint32_t others = 0;
            std::string other;
        };

        std::mutex g_lock;
        std::map<std::string, Seen> g_effects;
        std::atomic<std::uint32_t> g_judged{ 0 };
        constexpr std::uint32_t JUDGED_CALLS = 20000;

        /**
         * Why the argument isn't a SceneRenderState as its constructor leaves it: its first member points into the renderer's ring of
         * frame data (what 0x27ADD40 gives), and its camera and accumulator are of their classes, or null.
         */
        std::string whyNoState(const std::uint64_t a_argument)
        {
            constexpr std::uintptr_t RING = 0x68780D0;
            constexpr std::uintptr_t ENTRY = 0x1A0;
            constexpr std::uintptr_t ENTRIES = 8;
            if (!a_argument) {
                return "null";
            }
            const auto bytes = REL::guarded_read<std::array<std::byte, sizeof(RenderState)>>(static_cast<std::uintptr_t>(a_argument));
            if (!bytes) {
                return "no pointer";
            }
            const auto& state = *reinterpret_cast<const RenderState*>(bytes->data());
            const auto data = reinterpret_cast<std::uintptr_t>(state.unk000) - (REL::Module::get().base() + RING);
            if (data >= ENTRY * ENTRIES || data % ENTRY != 0) {
                return "a struct without the frame's data at its start";
            }
            if (state.accumulator && !r31_common::isA(state.accumulator, "BSShaderAccumulator")) {
                return "a struct whose accumulator is a " + className(state.accumulator);
            }
            return state.camera && !r31_common::isA(state.camera, "NiCamera") ? "a struct whose camera is a " + className(state.camera) : "";
        }

        /**
         * Sorts one call by its effect's class. It runs before the original: the state is the caller's, and an effect may change it.
         */
        void sortCall(const Call& a_call)
        {
            if (g_judged.fetch_add(1, std::memory_order_relaxed) >= JUDGED_CALLS) {
                return;
            }
            auto name = className(reinterpret_cast<const void*>(a_call.args[0]));
            const auto why = whyNoState(a_call.args[3]);
            const std::scoped_lock lock(g_lock);
            auto& seen = g_effects[std::move(name)];
            if (why.empty()) {
                ++seen.states;
            } else {
                ++seen.others;
                seen.other = why;
            }
        }

        std::vector<re::Watch*>& watches()
        {
            static std::vector<re::Watch*> all;
            return all;
        }

        Step watchEffects(Context& ctx)
        {
            if (ctx.step() == 0) {
                if (watches().empty()) {
                    static std::vector<std::string> names;
                    names.reserve(RENDERS.size());
                    for (const auto& render : RENDERS) {
                        const auto& name = names.emplace_back(std::format("ImageSpaceEffect slot 1 at {:#x}", render.rva));
                        auto& watch = re::installWatch({ .binding = name, .function = REL::Module::get().base() + render.rva, .prologues = { "", "", "", render.prologue } });
                        if (watch.written()) {
                            watch.setBefore(sortCall);
                        }
                        watches().push_back(&watch);
                    }
                }
                const std::scoped_lock lock(g_lock);
                g_effects.clear();
                g_judged = 0;
            }
            if (ctx.frame() < 180) {
                return Step::next();
            }
            std::size_t written = 0;
            for (std::size_t i = 0; i < watches().size(); ++i) {
                if (watches()[i]->written()) {
                    ++written;
                } else {
                    ctx.note(std::format("{:#x}", RENDERS[i].rva), "no hook: " + watches()[i]->failure());
                }
            }
            const std::scoped_lock lock(g_lock);
            std::uint32_t with = 0;
            std::string without;
            for (const auto& [name, seen] : g_effects) {
                ctx.note(name, std::format("{} calls with a render state{}", seen.states, seen.others ? std::format(", {} with {}", seen.others, seen.other) : ""));
                if (seen.others) {
                    without += std::format("{}{} ({})", without.empty() ? "" : ", ", name, seen.other);
                } else {
                    ++with;
                }
            }
            const auto summary = std::format("{} effects drawn through {} functions, {} always with a render state", g_effects.size(), written, with);
            if (g_effects.empty()) {
                return Step::skip("no effect was drawn");
            }
            if (!without.empty()) {
                return Step::fail(summary + "; not so: " + without);
            }
            // the argument is the virtual's only when effects of more than one function have it
            return with >= 3 ? Step::pass(summary) : Step::skip(summary + ": too few to speak for the virtual");
        }

        REBENCH_PROBE("R35a", "watch-effect-render", Safety::Mutating,
            {
                .kind = Kind::Hook,
                .needs = { "world" },
                .frameBudget = 300,
                .description = "the third argument FO4VR gives ImageSpaceEffect::Render is the scene's SceneRenderState, for every effect that three seconds of frames draw",
            },
            watchEffects);
    }
}
