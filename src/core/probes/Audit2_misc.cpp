// Slice audit, the rest: single functions no probe reached or looked behind, on objects of the probe's own.

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>

#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/GameScript.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::audit2_misc
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;

        std::string_view textOf(const RE::BSStringT<char>& a_string)
        {
            return a_string.data() ? std::string_view(a_string.data()) : std::string_view();
        }

        /**
         * BSStringT::Set copies all of a text, or its first characters, and grows the string for a longer one.
         */
        void checkString(Checks& a_checks)
        {
            RE::BSStringT<char> string;
            string.Set("wasteland", 0);
            const std::string all(textOf(string));
            string.Set("wasteland", 5);
            const std::string cut(textOf(string));
            const std::string text(600, 'x');
            string.Set(text.c_str(), 0);
            const std::string grown(textOf(string));
            string.Set("", 0);
            const bool isEmpty = textOf(string).empty();
            a_checks.that(all == "wasteland" && cut == "waste" && grown == text && isEmpty,
                "BSStringT::Set",
                std::format("'{}', at most 5 '{}', {} of {} characters, emptied {}", all, cut, grown.size(), text.size(), isEmpty));
        }

        /**
         * A quest target's data gives the reference it holds, and a null handle without one.
         */
        void checkQuestTarget(Checks& a_checks)
        {
            using Data = RE::TESQuestTarget::REF_DATA;
            alignas(Data) std::array<std::byte, sizeof(Data)> storage{};
            auto* data = reinterpret_cast<Data*>(storage.data());
            const auto player = RE::PlayerCharacter::GetSingleton()->GetHandle();
            const auto ask = [&](const RE::ObjectRefHandle& a_held, const bool a_arg) {
                data->reference = a_held;
                RE::ObjectRefHandle got = player;
                data->GetReference(&got, a_arg);
                return got;
            };
            const bool isHeld = ask(player, false) == player && ask(player, true) == player;
            const bool isNone = !ask({}, false) && !ask({}, true);
            a_checks.that(isHeld && isNone, "TESQuestTarget::REF_DATA::GetReference", std::format("the player held {}, none without one {}", isHeld, isNone));
        }

        /**
         * A line's begin and end fragments, set for a form ID nothing has, are in the system's table with their script and function. The
         * entry stays until the game ends.
         */
        void checkTopicFragments(Checks& a_checks)
        {
            constexpr std::uint32_t INFO = 0xFFFFFD;
            constexpr std::string_view BINDING = "GameScript::FragmentSystem::SetTopicInfoBeginFragment, SetTopicInfoEndFragment";
            auto* vm = RE::GameVM::GetSingleton();
            if (!vm) {
                a_checks.note(BINDING, "not judged: no script VM");
                return;
            }
            auto* system = std::addressof(vm->fragmentSystem);
            system->SetTopicInfoBeginFragment(INFO, "REBenchScript", "REBenchBegin");
            system->SetTopicInfoEndFragment(INFO, "REBenchScript", "REBenchEnd");
            const auto text = [](const auto& a_fragment) {
                return a_fragment ? std::format("{}.{}", a_fragment->objectName.c_str(), a_fragment->functionName.c_str()) : std::string("none");
            };
            std::string seen = "no entry";
            if (const auto found = system->topicInfoFragments.find(INFO); found != system->topicInfoFragments.end() && found->second) {
                seen = std::format("{}, {}", text(found->second->beginFragment), text(found->second->endFragment));
            }
            a_checks.that(seen == "REBenchScript.REBenchBegin, REBenchScript.REBenchEnd", BINDING, seen);
        }

        Step once(Context& ctx)
        {
            Checks checks;
            checkString(checks);
            checkQuestTarget(checks);
            checkTopicFragments(checks);
            checks.report(ctx);
            return checks.result();
        }
    }

    REBENCH_PROBE("audit", "own-objects", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BSStringT::Set, a quest target's reference and a dialogue line's fragments, each on an object or an entry of the probe's own",
        },
        [](Context& ctx) -> Step {
            return once(ctx);
        });
}
