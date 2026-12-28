// Slice audit, the functions Main hands the draw (RE::DrawWorld): the probe puts its own in the slots, through the setters and then
// through the getters, and sees the game call them, each from its own place in the frame.

#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <intrin.h>
#include <string>
#include <string_view>

#include "RE/Bethesda/DrawWorld.h"
#include "REL/Guarded.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DrawFunctions.h"
#include "core/re/Watch.h"

namespace re_bench::probe::audit3_callbacks
{
    namespace
    {
        namespace DrawWorld = RE::DrawWorld;

        enum Slot : std::size_t
        {
            kWater,
            kMap,
            kInterface3D,
            kPost,
            kOcclusion,
            kTotal
        };

        constexpr std::array<std::string_view, kTotal> NAMES{ "water", "companion map", "interface 3D", "interface 3D post", "occlusion map" };

        /**
         * What came of the game's calls of one of the probe's functions: the last call's place, argument and turn among all of them.
         */
        struct Seen
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uintptr_t> from{ 0 };
            std::atomic<std::int64_t> argument{ 0 };
            std::atomic<std::uint32_t> turn{ 0 };
        };

        enum class Way : std::uint8_t
        {
            Off,
            Setters,
            Getters
        };

        std::array<Seen, kTotal> g_seen;
        std::atomic<std::uint32_t> g_turn{ 0 };
        std::atomic<Way> g_way{ Way::Off };
        // the frames in which a slot didn't hold the game's own function right after Main set it, and how many were looked at
        std::array<std::atomic<std::uint32_t>, kTotal> g_other;
        std::atomic<std::uint32_t> g_frames{ 0 };

        void saw(const Slot a_slot, const void* a_from, const std::int64_t a_argument)
        {
            auto& seen = g_seen[a_slot];
            seen.from = reinterpret_cast<std::uintptr_t>(a_from);
            seen.argument = a_argument;
            seen.turn = ++g_turn;
            ++seen.calls;
        }

        template <class T>
        T* own(const DrawFunction a_function)
        {
            return reinterpret_cast<T*>(const_cast<void*>(drawFunction(a_function)));
        }

        // The probe's functions: each notes who called it and hands on to the game's own, so the frame is drawn as ever.

        void water(RE::BSGeometryListCullingProcess* a_process)
        {
            saw(kWater, _ReturnAddress(), a_process && a_process == DrawWorld::GetGeometryListCullingProcess());
            own<DrawWorld::UpdateWaterFunc_t>(DrawFunction::UpdateWater)(a_process);
        }

        void companionMap()
        {
            saw(kMap, _ReturnAddress(), 0);
            own<DrawWorld::CompanionLocalMapRenderFunc_t>(DrawFunction::CompanionLocalMap)();
        }

        void interface3D(const std::int32_t a_target)
        {
            saw(kInterface3D, _ReturnAddress(), a_target);
            own<DrawWorld::Interface3DRenderFunc_t>(DrawFunction::Interface3D)(a_target);
        }

        void interface3DPost(const std::int32_t a_target)
        {
            saw(kPost, _ReturnAddress(), a_target);
            own<DrawWorld::Interface3DPostRenderFunc_t>(DrawFunction::Interface3DPost)(a_target);
        }

        void occlusionMap()
        {
            saw(kOcclusion, _ReturnAddress(), 0);
            own<DrawWorld::OcclusionMapRenderFunc_t>(DrawFunction::OcclusionMap)();
        }

        /**
         * Right after Main's last setter of the frame: the slots hold the game's functions, and the probe's go in for this frame. The
         * next frame's setters put the game's back.
         */
        void afterMain(const re::WatchCall&)
        {
            const auto way = g_way.load();
            if (way == Way::Off) {
                return;
            }
            ++g_frames;
            const auto look = [](const Slot a_slot, const auto a_held, const DrawFunction a_function) {
                g_other[a_slot] += reinterpret_cast<const void*>(a_held) == drawFunction(a_function) ? 0 : 1;
            };
            look(kInterface3D, DrawWorld::GetInterface3DRenderFunc(), DrawFunction::Interface3D);
            look(kPost, DrawWorld::GetInterface3DPostRenderFunc(), DrawFunction::Interface3DPost);
            look(kOcclusion, DrawWorld::GetOcclusionMapRenderFunc(), DrawFunction::OcclusionMap);
            if (way == Way::Setters) {
                DrawWorld::SetUpdateWaterFunc(water);
                DrawWorld::SetCompanionLocalMapRenderFunc(companionMap);
                DrawWorld::SetInterface3DRenderFunc(interface3D);
            } else {
                DrawWorld::GetInterface3DRenderFunc() = interface3D;
                DrawWorld::GetInterface3DPostRenderFunc() = interface3DPost;
                DrawWorld::GetOcclusionMapRenderFunc() = occlusionMap;
            }
        }

        /**
         * The slot an indirect call that returns to a_from reads its function in; 0 when it is no such call.
         */
        std::uintptr_t slotOfCall(const std::uintptr_t a_from)
        {
            const auto opcode = REL::guarded_read<std::uint16_t>(a_from - 6);
            const auto distance = REL::guarded_read<std::int32_t>(a_from - 4);
            return opcode && distance && *opcode == 0x15FF ? a_from + static_cast<std::intptr_t>(*distance) : 0;
        }

        bool within(const std::uintptr_t a_from, const REL::VariantID a_function, const std::uintptr_t a_length)
        {
            const auto start = REL::Relocation<std::uintptr_t>{ a_function }.address();
            return a_from > start && a_from < start + a_length;
        }

        void clearSeen()
        {
            for (auto& seen : g_seen) {
                seen.calls = 0;
            }
        }

        std::string told(const Slot a_slot)
        {
            const auto& seen = g_seen[a_slot];
            return std::format("{} calls, from {:#x}, argument {}", seen.calls.load(), seen.from.load() - REL::Module::get().base(), seen.argument.load());
        }

        /**
         * Whether an address is in RenderUI's code, which 1.10.984 and later have twice.
         */
        bool inRenderUI(const std::uintptr_t a_from)
        {
            constexpr std::uintptr_t LENGTH = 0x400;
            const bool twice = !REL::Module::IsF4() && !REL::Module::IsVR();
            return within(a_from, REL::VariantID(587723, 2318322, 0x284E370), LENGTH) || twice && within(a_from, REL::VariantID(0, 2318318, 0), LENGTH);
        }

        /**
         * Why the last call of a function isn't RenderUI's through a_slot; a_slot is 0 where FO4-CommonLib has no getter to compare.
         */
        std::string whyNotRenderUI(const Slot a_seen, const std::uintptr_t a_slot)
        {
            const auto from = g_seen[a_seen].from.load();
            if (!inRenderUI(from)) {
                return std::format("the {} function isn't called by RenderUI", NAMES[a_seen]);
            }
            return a_slot && slotOfCall(from) != a_slot ? std::format("RenderUI's call of the {} function reads another slot than the getter gives", NAMES[a_seen]) : "";
        }

        struct State
        {
            int phase = 0;
            int waited = 0;
        };

        Step callbacks(Context& ctx)
        {
            constexpr std::uint32_t CALLS = 3;
            constexpr int FRAMES = 120;
            auto& state = ctx.state<State>();
            const auto called = [](const Slot a_slot) {
                return g_seen[a_slot].calls.load() >= CALLS;
            };
            const auto end = [](const std::string& a_why) {
                g_way = Way::Off;
                return Step::fail(a_why);
            };
            ++state.waited;
            switch (state.phase) {
            case 0: {
                // Main's setter of the occlusion map's function, the last one of a flat game
                const auto main = REL::Relocation<std::uintptr_t>{ REL::VariantID(378257, 2228974, 0xD88F90) }.address();
                constexpr std::array<std::uintptr_t, 4> CALL{ 0x55E, 0x54A, 0x54A, 0x6A2 };
                auto& watch = re::installWatch({ .binding = "audit DrawWorld's last setter",
                    .function = REL::Relocation<std::uintptr_t>{ REL::VariantID(916141, 2318363, 0x284F0B0) }.address(),
                    .site = main + CALL[re::runtimeIndex()] });
                if (!watch.written()) {
                    return Step::fail("no hook in Main: " + watch.failure());
                }
                watch.setAfter(afterMain);
                clearSeen();
                for (auto& other : g_other) {
                    other = 0;
                }
                g_frames = 0;
                g_way = Way::Setters;
                state = { 1, 0 };
                return Step::next();
            }
            case 1: {
                if (!(called(kInterface3D) && called(kMap)) && state.waited < FRAMES) {
                    return Step::next();
                }
                ctx.note("DrawWorld::SetInterface3DRenderFunc", told(kInterface3D));
                ctx.note("DrawWorld::SetCompanionLocalMapRenderFunc", told(kMap));
                ctx.note("DrawWorld::SetUpdateWaterFunc", called(kWater) ? told(kWater) : "not judged: the draw updated no water");
                if (!called(kInterface3D) || !called(kMap)) {
                    return end(std::format("in {} frames the game didn't call what the setters set", g_frames.load()));
                }
                const auto slot = reinterpret_cast<std::uintptr_t>(&DrawWorld::GetInterface3DRenderFunc());
                for (const auto& why : { whyNotRenderUI(kInterface3D, slot), whyNotRenderUI(kMap, 0) }) {
                    if (!why.empty()) {
                        return end(why);
                    }
                }
                // the draw goes to the main target, or to the one both eyes share on VR
                const auto target = g_seen[kInterface3D].argument.load();
                if (target != 1 && !(REL::Module::IsVR() && target == 0x61)) {
                    return end(std::format("the 3D interface is drawn to target {}", target));
                }
                if (called(kWater) && g_seen[kWater].argument.load() != 1) {
                    return end("the water's function doesn't get the geometry list's culling process");
                }
                g_way = Way::Off;
                state = { 2, 0 };
                return Step::next();
            }
            case 2: {
                // two frames for a call that is under way, then the other way in
                if (state.waited < 3) {
                    return Step::next();
                }
                clearSeen();
                g_way = Way::Getters;
                state = { 3, 0 };
                return Step::next();
            }
            case 3: {
                if (!(called(kInterface3D) && called(kPost) && called(kOcclusion)) && state.waited < FRAMES) {
                    return Step::next();
                }
                ctx.note("DrawWorld::GetInterface3DRenderFunc", told(kInterface3D));
                ctx.note("DrawWorld::GetInterface3DPostRenderFunc", told(kPost));
                ctx.note("DrawWorld::GetOcclusionMapRenderFunc", called(kOcclusion) ? told(kOcclusion) : "only its value was judged: the draw made no occlusion map");
                if (!called(kInterface3D) || !called(kPost)) {
                    return end(std::format("in {} frames the game didn't call what the getters' slots got", g_frames.load()));
                }
                for (const auto& why : { whyNotRenderUI(kInterface3D, reinterpret_cast<std::uintptr_t>(&DrawWorld::GetInterface3DRenderFunc())),
                         whyNotRenderUI(kPost, reinterpret_cast<std::uintptr_t>(&DrawWorld::GetInterface3DPostRenderFunc())) }) {
                    if (!why.empty()) {
                        return end(why);
                    }
                }
                if (g_seen[kInterface3D].from.load() >= g_seen[kPost].from.load()) {
                    return end("RenderUI calls the function for after the effects first");
                }
                g_way = Way::Off;
                state = { 4, 0 };
                return Step::next();
            }
            default:
                break;
            }
            if (state.waited < 3) {
                return Step::next();
            }
            for (std::size_t i = kInterface3D; i < kTotal; ++i) {
                if (g_other[i]) {
                    return Step::fail(
                        std::format("the {} slot didn't hold the game's own function after Main set it, in {} of {} frames", NAMES[i], g_other[i].load(), g_frames.load()));
                }
            }
            if (reinterpret_cast<const void*>(DrawWorld::GetInterface3DRenderFunc()) != drawFunction(DrawFunction::Interface3D) ||
                reinterpret_cast<const void*>(DrawWorld::GetInterface3DPostRenderFunc()) != drawFunction(DrawFunction::Interface3DPost)) {
                return Step::fail("the game's own functions aren't back");
            }
            return Step::pass(std::format("the game called what the slots got, from its own places, in {} frames", g_frames.load()));
        }
    }

    REBENCH_PROBE("audit", "draw-callbacks", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "the draw's callbacks: the probe's own functions, set through DrawWorld's setters and through its getters, are called by RenderUI and RenderPreUI "
                           "through the slot the getter gives, and Main puts the game's own back",
        },
        callbacks);
}
