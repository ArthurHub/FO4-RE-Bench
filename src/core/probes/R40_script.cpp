// What the script machine's clean-ups and its clock change, on scripts' data of the probe's own.

#include <algorithm>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"
#include "RE/Bethesda/BSScript/Object.h"
#include "RE/Bethesda/BSScript/Struct.h"
#include "RE/Bethesda/Calendar.h"
#include "RE/Bethesda/GameScript.h"

#include "core/probes/R40_common.h"

namespace re_bench::probe::r40
{
    namespace
    {
        using VM = RE::BSScript::Internal::VirtualMachine;
        constexpr float LONG_ENOUGH = 1000.0F;
        constexpr int MOST_CALLS = 5000;

        /**
         * A struct nothing holds any more but the machine is gone after the clean-up, and one the probe still holds is not.
         */
        void judgeStructs(Tally& a_tally, VM& a_vm)
        {
            const auto has = [&](const RE::BSScript::Struct* a_struct) {
                const RE::BSAutoLock lock{ a_vm.structsLock };
                return std::ranges::any_of(a_vm.allStructs, [&](const auto& a_one) {
                    return a_one.get() == a_struct;
                });
            };
            RE::BSTSmartPointer<RE::BSScript::Struct> kept;
            RE::BSTSmartPointer<RE::BSScript::Struct> dropped;
            for (const auto& entry : a_vm.structTypeMap) {
                if (a_vm.CreateStruct(entry.first, kept) && kept && a_vm.CreateStruct(entry.first, dropped) && dropped) {
                    break;
                }
            }
            if (!kept || !dropped) {
                return;
            }
            const auto* gone = dropped.get();
            dropped.reset();
            const bool waited = has(gone);
            // a call goes on from where the last one stopped, and ends early when it frees the struct it starts at
            for (int i = 0; i < MOST_CALLS && has(gone); ++i) {
                static_cast<void>(a_vm.ProcessStructCleanup(LONG_ENOUGH));
            }
            const bool isGone = !has(gone);
            a_tally.check("BSScript::Internal::VirtualMachine::ProcessStructCleanup", waited && isGone && has(kept.get()), [&] {
                return std::format("the dropped struct was {}in the list and is {}, the held one is {}",
                    waited ? "" : "not ",
                    isGone ? "gone" : "still there",
                    has(kept.get()) ? "there" : "gone");
            });
        }

        /**
         * The same for script objects that are bound to nothing. CreateObject binds one to the empty handle, which holds it, so the probe has
         * the machine's own function make the two: it only lists them. The count is how many wait when the call starts.
         */
        void judgeObjects(Tally& a_tally, VM& a_vm)
        {
            static REL::Relocation<bool (*)(VM*, const RE::BSFixedString&, RE::BSTSmartPointer<RE::BSScript::Object>&)> create{ REL::RelocationID(1351696, 2315257) };
            constexpr std::string_view NAME = "BSScript::Internal::VirtualMachine::ProcessObjectCleanup";
            const RE::BSAutoLock lock{ a_vm.attachedScriptsLock };
            const auto has = [&](const RE::BSScript::Object* a_object) {
                return std::ranges::any_of(a_vm.detachedScripts, [&](const auto& a_one) {
                    return a_one.get() == a_object;
                });
            };
            RE::BSTSmartPointer<RE::BSScript::Object> kept;
            RE::BSTSmartPointer<RE::BSScript::Object> dropped;
            const RE::BSFixedString type("ScriptObject");
            if (!create(&a_vm, type, kept) || !create(&a_vm, type, dropped) || !kept || !dropped) {
                return;
            }
            const auto* gone = dropped.get();
            dropped.reset();
            const bool waited = has(gone);
            const auto count = a_vm.detachedScripts.size();
            std::uint32_t left = 0;
            static_cast<void>(a_vm.ProcessObjectCleanup(LONG_ENOUGH, left));
            a_tally.check(NAME, left == count, [&] {
                return std::format("{} are said to wait, the list has {}", left, count);
            });
            int calls = 1;
            for (; calls < MOST_CALLS && has(gone); ++calls) {
                static_cast<void>(a_vm.ProcessObjectCleanup(LONG_ENOUGH, left));
            }
            const bool isGone = !has(gone);
            a_tally.check(NAME, waited && isGone && has(kept.get()), [&] {
                return std::format("the dropped object was {}in the list and after {} calls is {}, the held one is {}",
                    waited ? "" : "not ",
                    calls,
                    isGone              ? "gone"
                    : gone->GetInUse(0) ? "still there and in use"
                                        : "still there and in no use",
                    has(kept.get()) ? "there" : "gone");
            });
        }

        /**
         * The clock out of menus and the one of all time go on by the same frame, or only the second in a menu; the game's time is the
         * calendar's days in thousandths, read again after the probe has spoilt it.
         */
        void judgeClock(Tally& a_tally, RE::GameVM& a_game)
        {
            constexpr std::string_view NAME = "GameVM::UpdateTime";
            // 1.11.x has the clocks 0x10 further on
            const std::size_t moved = REL::Module::IsAE() ? 0x10 : 0;
            const auto clock = [&](const std::uint32_t& a_member) -> std::uint32_t& {
                return at<std::uint32_t>(&a_member, moved);
            };
            auto& time = clock(a_game.currentTime);
            auto& all = clock(a_game.currentMenuModeTime);
            auto& days = clock(a_game.currentGameTime);
            const auto timeBefore = time;
            const auto allBefore = all;
            // a day no calendar has, so that a call that does nothing shows
            constexpr std::uint32_t NEVER = 0xFFFFFFFF;
            days = NEVER;
            a_game.UpdateTime();
            const auto passed = all - allBefore;
            const auto passedOut = time - timeBefore;
            constexpr std::uint32_t LONGEST = 5000;
            a_tally.check(NAME, passed > 0 && passed < LONGEST && (passedOut == passed || passedOut == 0), [&] {
                return std::format("{} ms in all and {} ms out of menus", passed, passedOut);
            });
            const auto wanted = RE::Calendar::GetSingleton()->GetDaysPassed();
            a_tally.check(NAME, days != NEVER && days / 1000 == wanted, [&] {
                return std::format("day {} by the calendar and {} thousandths kept", wanted, days);
            });
        }

        REBENCH_PROBE("R40", "script-machine", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 60,
                .description = "the script machine's clean-up of structs and of objects nothing holds, and its clocks",
            },
            [](Context& a_ctx) -> Step {
                auto* game = RE::GameVM::GetSingleton();
                const auto held = game ? game->GetVM() : nullptr;
                auto* vm = static_cast<VM*>(held.get());
                if (!vm) {
                    return Step::fail("there is no script machine");
                }
                Tally tally;
                judgeStructs(tally, *vm);
                judgeObjects(tally, *vm);
                judgeClock(tally, *game);
                return tally.result(a_ctx);
            });
    }
}
