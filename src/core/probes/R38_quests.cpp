// Probes of the quests: a quest with nothing in it started and stopped, a stage's item of the probe's own, the fragments of a line,
// and what a quest does with the reference its alias holds.

#include <algorithm>
#include <cstdint>
#include <format>
#include <fstream>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/GameScript.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESCondition.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_alias.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_quests
{
    namespace
    {
        using namespace r38;
        using r32_common::forEachForm;
        using RE::QuestFlag;

        // ------------------------------------------------------------------------------------------------ an empty quest

        /**
         * The quests of a_ids whose record in the main plugin has no script (no VMAD field). It goes through the quests' group from record to
         * record, over the dialogue in it.
         */
        std::set<std::uint32_t> withoutScript(const std::set<std::uint32_t>& a_ids)
        {
            constexpr std::size_t HEAD = 24;
            constexpr std::uint32_t COMPRESSED = 0x40000;
            std::set<std::uint32_t> found;
            std::ifstream file("Data/" + std::string(MAIN_PLUGIN), std::ios::binary);
            Bytes head(HEAD);
            const auto next = [&] {
                return static_cast<bool>(file.read(reinterpret_cast<char*>(head.data()), HEAD));
            };
            const auto letters = [&](const std::size_t a_at) {
                return std::string_view(reinterpret_cast<const char*>(head.data() + a_at), 4);
            };
            const auto size = [&] {
                return detail::read<std::uint32_t>(head, 4);
            };
            const auto skip = [&](const std::size_t a_bytes) {
                file.seekg(static_cast<std::streamoff>(a_bytes), std::ios::cur);
            };
            if (!next() || letters(0) != "TES4") {
                return found;
            }
            skip(size());
            while (next() && letters(0) == "GRUP" && letters(8) != "QUST") {
                skip(size() - HEAD);
            }
            // a group's size counts its head, a record's doesn't
            std::uint64_t left = letters(8) == "QUST" ? size() - HEAD : 0;
            while (left >= HEAD && next()) {
                const std::size_t body = letters(0) == "GRUP" ? size() - HEAD : size();
                const auto id = detail::read<std::uint32_t>(head, 12);
                left -= std::min<std::uint64_t>(left, HEAD + body);
                if (letters(0) != "QUST" || !a_ids.contains(id) || (detail::read<std::uint32_t>(head, 8) & COMPRESSED) != 0) {
                    skip(body);
                    continue;
                }
                Bytes bytes(body);
                file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(body));
                if (!detail::readRecord(bytes, 0, body, id).field("VMAD")) {
                    found.insert(id);
                }
            }
            return found;
        }

        /**
         * A stopped quest with no story event, stages, objectives, aliases, scenes, dialogue or script, that hasn't run: nothing happens when
         * it starts but the start itself.
         */
        RE::TESQuest* findEmptyQuest()
        {
            std::set<std::uint32_t> ids;
            forEachForm<RE::TESQuest>([&](RE::TESQuest& a_quest) {
                const bool isIdle = !a_quest.HasFlag(QuestFlag::kEnabled) && !a_quest.HasFlag(QuestFlag::kStartsEnabled) && !a_quest.HasFlag(QuestFlag::kStageWait) &&
                                    !a_quest.HasFlag(QuestFlag::kWantDormant) && !a_quest.alreadyRun && !a_quest.promoteTask && a_quest.eventID == 0xFFFFFFFF;
                const bool isEmpty = a_quest.stages.empty() && a_quest.objectives.empty() && a_quest.aliases.empty() && a_quest.scenes.empty() &&
                                     !a_quest.HasFlag(QuestFlag::kHasDialogueData) && a_quest.aliasedLocMap.empty() && a_quest.instanceData.empty();
                if (isIdle && isEmpty && isMainPluginOnly(a_quest)) {
                    ids.insert(a_quest.GetFormID());
                }
            });
            const auto quiet = withoutScript(ids);
            return quiet.empty() ? nullptr : RE::TESForm::GetFormByID<RE::TESQuest>(*quiet.begin());
        }

        struct StartStop
        {
            std::uint32_t quest = 0;
            bool isStart = false;
        };

        using StartSink = Sink<RE::TESQuestStartStopEvent, StartStop>;

        struct QuestRun
        {
            Phase phase;
            Tally tally;
            RE::TESQuest* quest = nullptr;
            std::shared_ptr<StartSink> sink;
        };

        /**
         * The dormant mark and the unfinished alias fill of a quest that doesn't run.
         */
        void judgeStopped(Tally& a_tally, RE::TESQuest& a_quest)
        {
            const auto flags = a_quest.data.flags;
            const auto dormant = static_cast<std::uint16_t>(QuestFlag::kWantDormant);
            // the other marks stay: an address of another quest setter changes another one
            a_quest.SetWantDormant(true);
            a_tally.answer("TESQuest::SetWantDormant", a_quest.data.flags == (flags | dormant), true, [&] {
                return std::format("the flags go from {:X} to {:X}", flags, a_quest.data.flags);
            });
            a_quest.SetWantDormant(false);
            a_tally.answer("TESQuest::SetWantDormant", a_quest.HasFlag(QuestFlag::kWantDormant), false);
            a_tally.check("TESQuest::SetWantDormant", a_quest.data.flags == flags);

            RE::BGSLocation* location = nullptr;
            forEachForm<RE::BGSLocation>([&](RE::BGSLocation& a_location) {
                location = location ? location : &a_location;
            });
            RE::BGSStoryEvent* const event = reinterpret_cast<RE::BGSStoryEvent*>(&a_quest);
            a_quest.aliasedLocMap.insert({ 5U, location });
            a_quest.totalRefsAliased = 3;
            a_quest.startEventData = event; // only compared: the function forgets it without a look
            a_quest.ClearPartialAliasFill();
            a_tally.check("TESQuest::ClearPartialAliasFill", a_quest.aliasedLocMap.empty() && a_quest.totalRefsAliased == 0 && !a_quest.startEventData, [&] {
                return std::format("{} locations, {} references and the event {:p} stay",
                    a_quest.aliasedLocMap.size(),
                    a_quest.totalRefsAliased,
                    static_cast<const void*>(a_quest.startEventData));
            });
            a_quest.startEventData = nullptr;
        }

        /**
         * The item of a stage of the probe's own in that quest: what it sends when it passes and when its condition doesn't hold.
         */
        void judgeStageItem(Tally& a_tally, RE::TESQuest& a_quest)
        {
            const std::string binding = "TESQuestStageItem::Resolve";
            constexpr std::uint16_t STAGE = 0x4321;
            constexpr std::uint8_t ITEM = 7;
            constexpr std::uint16_t GET_LEVEL = 80;

            struct Kept
            {
                std::uint32_t quest = 0;
                std::uint16_t stage = 0;
                std::uint8_t item = 0;

                bool operator==(const Kept&) const = default;
            };

            const Kept wanted{ a_quest.GetFormID(), STAGE, ITEM };
            const Sink<RE::TESQuestStageEvent, Kept> stages(RE::TESQuestStageEvent::GetEventSource(), [](const RE::TESQuestStageEvent& a_event) {
                return Kept{ a_event.formID, a_event.stage, a_event.item };
            });
            const Sink<RE::TESQuestStageItemDoneEvent, Kept> done(RE::TESQuestStageItemDoneEvent::GetEventSource(), [](const RE::TESQuestStageItemDoneEvent& a_event) {
                return Kept{ a_event.formID, a_event.stage, a_event.item };
            });
            const auto count = [&](const std::vector<Kept>& a_events) {
                return std::ranges::count(a_events, wanted);
            };
            RE::TESConditionItem condition{};
            condition.data.value = 100000.0F;
            condition.data.functionData.function = static_cast<RE::SCRIPT_OUTPUT>(GET_LEVEL);
            condition.data.condition = RE::ENUM_COMPARISON_CONDITION::kGreaterThanEqual;
            Blank<RE::TESQuestStage> stage;
            stage->data.index = STAGE;
            Blank<RE::TESQuestStageItem> item;
            item->index = ITEM;
            item->ownerQuest = &a_quest;
            item->owningStage = &*stage;
            item->conditions.head = &condition;
            // a level nobody has: the stage isn't sent, its item is done at once
            item->Resolve(false);
            const auto refused = count(stages.events());
            const auto refusedDone = count(done.events());
            a_tally.answer(binding, refused != 0, false);
            a_tally.check(binding, refusedDone == 1, [&] {
                return std::format("{} done events of an item whose condition fails", refusedDone);
            });
            // the same item, its condition not asked
            item->Resolve(true);
            const auto passed = count(stages.events());
            a_tally.answer(binding, passed == 1, true, [&] {
                return std::format("{} stage events of the item", passed);
            });
            // no mark says that the quest is completed or failed by it
            a_tally.check(binding, !a_quest.HasFlag(QuestFlag::kCompleted) && !a_quest.HasFlag(QuestFlag::kFailed));
        }

        /**
         * StartUp marks the quest as run and running and queues a task for it; ShutDown stops it at once and sends its stop. The event of a
         * start is the story teller's own to send, so it is only noted.
         */
        Step startAndStop(Context& ctx)
        {
            auto& run = ctx.state<QuestRun>();
            const std::string start = "TESQuest::StartUp";
            const std::string stop = "TESQuest::ShutDown";
            const auto sent = [&](const bool a_isStart) {
                const auto events = run.sink->events();
                return std::ranges::count_if(events, [&](const StartStop& a_event) {
                    return a_event.quest == run.quest->GetFormID() && a_event.isStart == a_isStart;
                });
            };
            const auto end = [&](Step a_step) {
                run.sink.reset();
                run.quest->alreadyRun = false;
                return a_step;
            };
            if (run.phase.at == 0) {
                run.quest = findEmptyQuest();
                if (!run.quest) {
                    return Step::skip("no quest is empty");
                }
                ctx.note("quest", std::format("{:08X}", run.quest->GetFormID()));
                judgeStopped(run.tally, *run.quest);
                judgeStageItem(run.tally, *run.quest);
                run.sink = std::make_shared<StartSink>(RE::TESQuestStartStopEvent::GetEventSource(), [](const RE::TESQuestStartStopEvent& a_event) {
                    return StartStop{ a_event.formID, a_event.started };
                });
                run.quest->StartUp();
                run.tally.check(start, run.quest->alreadyRun && run.quest->HasFlag(QuestFlag::kEnabled) && run.quest->promoteTask, [&] {
                    return std::format("it is marked as run {}, runs {}, has a task {}",
                        run.quest->alreadyRun,
                        run.quest->HasFlag(QuestFlag::kEnabled),
                        static_cast<bool>(run.quest->promoteTask));
                });
                return run.phase.to(ctx, 1);
            }
            if (run.quest->promoteTask && run.phase.waited(ctx) < 300) {
                return Step::next();
            }
            run.tally.check(start, !run.quest->promoteTask, [] {
                return std::string("its task is never done");
            });
            ctx.note("start events", std::format("{}", sent(true)));
            const auto stopsBefore = sent(false);
            run.quest->ShutDown();
            run.tally.check(stop, !run.quest->HasFlag(QuestFlag::kEnabled) && stopsBefore == 0 && sent(false) == 1, [&] {
                return std::format("it runs {}, {} stop events", run.quest->HasFlag(QuestFlag::kEnabled), sent(false));
            });
            return end(run.tally.result(ctx));
        }

        REBENCH_PROBE("R38", "quests-empty", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description = "a quest without stages, aliases, dialogue and script is marked, resolved a stage's item of the probe's own, started and stopped, seen in its "
                               "members and in the quest events",
            },
            [](Context& ctx) -> Step {
                return startAndStop(ctx);
            });

        // ------------------------------------------------------------------------------------------------- lists and aliases

        /**
         * A running quest taken out of the list of quests with hellos comes back into it, and one that doesn't run stays out.
         */
        void judgeTopicArrays(Tally& a_tally)
        {
            const std::string binding = "BGSStoryTeller::AddQuestToTopicArrays";
            auto* teller = RE::BGSStoryTeller::GetSingleton();
            const auto isIn = [](const RE::BSTArray<RE::TESQuest*>& a_list, const RE::TESQuest* a_quest) {
                return std::ranges::count(a_list, a_quest) != 0;
            };
            for (auto* list : { &teller->helloTopicQuests, &teller->greetingTopicQuests }) {
                const auto running = std::ranges::find_if(*list, [&](const RE::TESQuest* a_quest) {
                    return isIn(teller->runningQuests, a_quest);
                });
                if (running == list->end()) {
                    continue;
                }
                auto* quest = *running;
                const std::vector<RE::TESQuest*> before(list->begin(), list->end());
                list->erase(std::ranges::find(*list, quest));
                const bool wasOut = !isIn(*list, quest);
                teller->AddQuestToTopicArrays(*quest);
                a_tally.answer(binding, wasOut && isIn(*list, quest) && list->size() == before.size(), true, [&] {
                    return std::format("{} quests in the list, {} before", list->size(), before.size());
                });
                // a second time adds nothing
                teller->AddQuestToTopicArrays(*quest);
                a_tally.check(binding, list->size() == before.size());
                if (list->size() == before.size()) {
                    std::ranges::copy(before, list->begin());
                }
            }
            RE::TESQuest* stopped = nullptr;
            forEachForm<RE::TESQuest>([&](RE::TESQuest& a_quest) {
                if (!stopped && !a_quest.HasFlag(QuestFlag::kEnabled) && a_quest.HasFlag(QuestFlag::kHasDialogueData) && !isIn(teller->runningQuests, &a_quest) &&
                    !isIn(teller->helloTopicQuests, &a_quest) && !isIn(teller->greetingTopicQuests, &a_quest)) {
                    stopped = &a_quest;
                }
            });
            if (stopped) {
                teller->AddQuestToTopicArrays(*stopped);
                a_tally.answer(binding, isIn(teller->helloTopicQuests, stopped) || isIn(teller->greetingTopicQuests, stopped), false);
            }
        }

        /**
         * The script functions of a line, set for a form ID nothing has and read in the map the engine runs them from. It stays there until the
         * game ends.
         */
        void judgeFragments(Tally& a_tally)
        {
            // no other probe sets one for this ID: a fragment stays, and Audit2_misc has 0xFFFFFD
            constexpr std::uint32_t LINE = 0xFFFFFB;
            const std::string begin = "GameScript::FragmentSystem::SetTopicInfoBeginFragment";
            const std::string end = "GameScript::FragmentSystem::SetTopicInfoEndFragment";
            auto* vm = RE::GameVM::GetSingleton();
            if (!vm) {
                return;
            }
            auto& system = vm->fragmentSystem;
            using Fragment = RE::GameScript::FragmentSystem::Fragment;
            const auto isFragment = [](const RE::BSTSmartPointer<Fragment>& a_fragment, const std::string_view a_function) {
                return a_function.empty()
                           ? !a_fragment
                           : a_fragment && std::string_view(a_fragment->objectName.c_str()) == "REBenchScript" && std::string_view(a_fragment->functionName.c_str()) == a_function;
            };
            // the script and the function are of one type and the two setters of one shape: every mix-up reads as another name or place
            const auto holds = [&](const std::string_view a_begin, const std::string_view a_end) {
                const RE::BSAutoLock lock{ system.kTopicInfoFragmentSpinLock };
                for (const auto& [id, fragments] : system.topicInfoFragments) {
                    if (id == LINE) {
                        return fragments && isFragment(fragments->beginFragment, a_begin) && isFragment(fragments->endFragment, a_end);
                    }
                }
                return a_begin.empty() && a_end.empty();
            };
            const auto found = [&] {
                const RE::BSAutoLock lock{ system.kTopicInfoFragmentSpinLock };
                const auto nameOf = [](const RE::BSTSmartPointer<Fragment>& a_fragment) {
                    return a_fragment ? std::format("{}.{}", a_fragment->objectName.c_str(), a_fragment->functionName.c_str()) : std::string("none");
                };
                for (const auto& [id, fragments] : system.topicInfoFragments) {
                    if (id == LINE) {
                        return fragments ? std::format("begin {}, end {}", nameOf(fragments->beginFragment), nameOf(fragments->endFragment)) : std::string("a null entry");
                    }
                }
                return std::string("no entry");
            };
            // a second run in one session finds the first one's: then the names change
            const bool isFirst = holds("", "");
            const std::string beginName = isFirst || !holds("Begin1", "End1") ? "Begin1" : "Begin2";
            const std::string endName = beginName == "Begin1" ? "End1" : "End2";
            system.SetTopicInfoBeginFragment(LINE, "REBenchScript", beginName.c_str());
            a_tally.check(begin, isFirst ? holds(beginName, "") : holds(beginName, beginName == "Begin1" ? "End2" : "End1"), found);
            system.SetTopicInfoEndFragment(LINE, "REBenchScript", endName.c_str());
            a_tally.check(end, holds(beginName, endName), found);
        }

        /**
         * What the quest does with the forms its aliases hold: it reserves the one of an alias that says so, and lets the cached name of the
         * one with a shown name go.
         */
        void judgeAliases(Tally& a_tally, const AliasSwap& a_swap, RE::TESObjectREFR& a_item)
        {
            using Flags = RE::BGSBaseAlias::FLAGS;
            auto& quest = *a_swap.quest();
            auto& alias = a_swap.record();
            const std::string reserve = "TESQuest::ReserveAliasedForms";
            const std::string isReserved = "TESQuest::IsFormReserved";
            const auto id = a_item.GetFormID();
            {
                auto flags = alias.flags;
                flags.set(Flags::kReserves);
                const Swapped marked(alias.flags, flags);
                a_tally.answer(isReserved, RE::TESQuest::IsFormReserved(id), false);
                quest.ReserveAliasedForms(true);
                const bool reserved = RE::TESQuest::IsFormReserved(id);
                a_tally.answer(isReserved, reserved, true);
                a_tally.answer(reserve, reserved, true);
                quest.ReserveAliasedForms(false);
                a_tally.answer(reserve, RE::TESQuest::IsFormReserved(id), false);
            }
            {
                // without the mark nothing is reserved
                auto flags = alias.flags;
                flags.reset(Flags::kReserves);
                const Swapped marked(alias.flags, flags);
                quest.ReserveAliasedForms(true);
                a_tally.answer(reserve, RE::TESQuest::IsFormReserved(id), false);
                quest.ReserveAliasedForms(false);
            }

            const std::string binding = "TESQuest::ClearCachedTextDataOnAliases";
            auto* text = makeExtra<RE::ExtraTextDisplayData>();
            text->displayName = "a probe's name";
            text->customNameLength = 6;
            a_item.extraList->AddExtra(text);
            auto flags = alias.flags;
            flags.set(Flags::kUsesNames);
            const Swapped named(alias.flags, flags);
            const bool hadName = !text->displayName.empty();
            quest.ClearCachedTextDataOnAliases();
            a_tally.check(binding, hadName && text->displayName.empty() && text->customNameLength == 6, [&] {
                return std::format("the name is \"{}\"", text->displayName.c_str());
            });
        }

        REBENCH_PROBE("R38", "quests-aliases", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "the story teller's lists of quests with hellos and greetings, the script functions of a line nothing has, and what a running quest does with a "
                               "static of the probe's own in one of its aliases",
            },
            [](Context& ctx) -> Step {
                Tally tally;
                judgeTopicArrays(tally);
                judgeFragments(tally);
                RE::TESObjectSTAT* base = nullptr;
                forEachForm<RE::TESObjectSTAT>([&](RE::TESObjectSTAT& a_static) {
                    base = !base && a_static.GetModel() && *a_static.GetModel() ? &a_static : base;
                });
                auto spot = RE::PlayerCharacter::GetSingleton()->data.location;
                spot.z += 400.0F;
                const auto handle = base ? f4cf::game::placeInWorld(*base, spot, 0.0F) : RE::ObjectRefHandle();
                if (const auto reference = handle ? handle.get() : nullptr) {
                    ctx.ownRef(reference->GetFormID());
                    {
                        const AliasSwap swap(handle);
                        if (swap.quest()) {
                            ctx.note("quest", std::format("{:08X}, alias {}", swap.quest()->GetFormID(), swap.alias()));
                            judgeAliases(tally, swap, *reference);
                        }
                    }
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                return tally.result(ctx);
            });
    }
}
