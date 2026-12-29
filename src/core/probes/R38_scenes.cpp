// Probes of the scenes: a scene of the probe's own, on its stack, with actions made by the engine whose virtual calls are recorded,
// played by the player and by a reference of the probe's own that stands in for a running quest's alias while the call runs.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSSceneAction.h"
#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/Script.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESCondition.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_alias.h"
#include "core/probes/R38_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r38_scenes
{
    namespace
    {
        using namespace r38;
        using common::fEqual;
        using r32_common::forEachForm;
        using ActionType = RE::BGSSceneAction::SCENE_ACTION_TYPE;
        using SceneBit = RE::BGSScene::BOOL_BITS;

        // the alias ID that stands for the player in every quest
        constexpr std::uint32_t PLAYER_ALIAS = 0xFFFFFFFE;
        // a form ID nothing has
        constexpr std::uint32_t NO_FORM = 0xFFFFFE;
        // BGSSceneAction::status
        constexpr std::uint8_t RUNNING = 1;
        constexpr std::uint8_t COMPLETE = 2;

        // the slots of BGSSceneAction and of TESObjectREFR the probe records
        constexpr std::size_t REVERT = 0x0D;
        constexpr std::size_t STOPPED = 0x0F;
        constexpr std::size_t END_ACTION = 0x13;
        constexpr std::size_t ACTION_SLOTS = 0x16;
        constexpr std::size_t GET_SCENE = 0x5C;
        constexpr std::size_t SET_SCENE = 0x5D;
        constexpr std::size_t AFTER_SCENE = 0x61;
        constexpr std::size_t REFERENCE_SLOTS = 0xC6;

        /**
         * One virtual call the engine made on an object of the probe's: which slot, on which object, with what first argument.
         */
        struct Call
        {
            std::size_t slot = 0;
            const void* object = nullptr;
            const void* argument = nullptr;

            bool operator==(const Call&) const = default;
        };

        std::vector<Call> calls;
        // what GetCurrentScene of the probe's reference answers
        const void* currentScene = nullptr;

        template <std::size_t SLOT>
        std::uintptr_t record(const void* a_object, const void* a_argument)
        {
            calls.push_back({ SLOT, a_object, a_argument });
            return 0;
        }

        const void* answerScene(const void*)
        {
            return currentScene;
        }

        std::vector<Call> takeCalls()
        {
            return std::exchange(calls, {});
        }

        std::string describe(const std::vector<Call>& a_calls)
        {
            std::string text;
            for (const auto& call : a_calls) {
                text += std::format("{}{:02X}({:p}, {:p})", text.empty() ? "" : ", ", call.slot, call.object, call.argument);
            }
            return text.empty() ? "no calls" : text;
        }

        constexpr std::uint32_t bit(const SceneBit a_bit)
        {
            return static_cast<std::uint32_t>(a_bit);
        }

        /**
         * A scene of the probe's own: zeroed members, a quest, and arrays that go when it does. The game never learns of it.
         */
        class OwnScene
        {
        public:
            static constexpr std::uint32_t NONE = 0xFFFFFFFF;

            explicit OwnScene(RE::TESQuest* a_quest)
            {
                _scene->formID = NO_FORM;
                _scene->parentQuest = a_quest;
                _scene->currentActivePhase = NONE;
                _scene->startPhase = NONE;
            }

            OwnScene(const OwnScene&) = delete;
            OwnScene& operator=(const OwnScene&) = delete;

            ~OwnScene()
            {
                std::destroy_at(&_scene->phases);
                std::destroy_at(&_scene->actors);
                std::destroy_at(&_scene->actorFlags);
                std::destroy_at(&_scene->actorProgressionFlags);
                std::destroy_at(&_scene->actions);
            }

            RE::BGSScene* operator->()
            {
                return &*_scene;
            }

            RE::BGSScene* get()
            {
                return &*_scene;
            }

            void addActor(const std::uint32_t a_alias, const std::uint32_t a_flags, const std::uint32_t a_progression)
            {
                _scene->actors.push_back(a_alias);
                _scene->actorFlags.push_back(a_flags);
                _scene->actorProgressionFlags.push_back(a_progression);
            }

            [[nodiscard]] std::uint32_t& bits()
            {
                return reinterpret_cast<std::uint32_t&>(_scene->niFlags);
            }

        private:
            Blank<RE::BGSScene> _scene;
        };

        /**
         * An action the engine made, whose reverts and ends are recorded and not run. The action itself stays on the heap when this ends.
         */
        class OwnAction
        {
        public:
            OwnAction(const ActionType a_type, const std::uint32_t a_alias, const std::uint8_t a_status)
                : _action(RE::BGSSceneAction::CreateAction(a_type)),
                  _vtable(_action)
            {
                _action->actorID = a_alias;
                setStatus(a_status);
                _vtable.set(REVERT, &record<REVERT>);
                _vtable.set(STOPPED, &record<STOPPED>);
                _vtable.set(END_ACTION, &record<END_ACTION>);
            }

            void setStatus(const std::uint8_t a_status) const
            {
                std::memcpy(static_cast<void*>(&_action->status), &a_status, sizeof(a_status));
            }

            [[nodiscard]] std::uint8_t status() const
            {
                std::uint8_t status = 0;
                std::memcpy(&status, static_cast<const void*>(&_action->status), sizeof(status));
                return status;
            }

            [[nodiscard]] RE::BGSSceneAction* get() const
            {
                return _action;
            }

        private:
            RE::BGSSceneAction* _action;
            OwnVtable<ACTION_SLOTS> _vtable;
        };

        /**
         * What the scene says of its actors by its own lists: one bit for each actor flag, two bits for each thing an actor may do outside
         * the scene, by the place of the actor's alias in the list.
         */
        void judgeLists(Tally& a_tally, const AliasSwap& a_swap, RE::TESObjectREFR& a_item)
        {
            using Flag = RE::SCENE_ACTOR_FLAG;
            using Outside = RE::BGSScene::ACTOR_ACTION_TYPE;
            using Progression = RE::BGSScene::PROGRESSION_TYPE;
            auto* player = RE::PlayerCharacter::GetSingleton();
            OwnScene scene(a_swap.quest());
            // the item: scene packages only; death (bits 0 and 1) second, dialogue (4 and 5) both. The player: optional; combat (2, 3) first
            scene.addActor(a_swap.alias(), 1U << 2, 0b11'00'10);
            scene.addActor(PLAYER_ALIAS, 1U << 1, 0b00'01'00);

            const std::string flags = "BGSScene::ComputeSceneActorFlagValue";
            // the flag's number and the reference both have to arrive: each answer differs from its neighbour in one of them only
            for (const auto flag : { Flag::kNoPlayerActivation, Flag::kOption, Flag::kRunOnlyScenePackages, Flag::kNoCommandState }) {
                a_tally.answer(flags, scene->ComputeSceneActorFlagValue(&a_item, flag), flag == Flag::kRunOnlyScenePackages);
                a_tally.answer(flags, scene->ComputeSceneActorFlagValue(player, flag), flag == Flag::kOption);
            }

            const std::string progression = "BGSScene::GetSceneProgressionType";
            const auto progressionIs = [&](const std::uint32_t a_alias, const Outside a_action, const Progression a_wanted) {
                const auto seen = scene->GetSceneProgressionType(a_alias, a_action);
                a_tally.check(progression, seen == a_wanted, [&] {
                    return std::format("alias {:X}, action {}: {}, not {}", a_alias, std::to_underlying(a_action), std::to_underlying(seen), std::to_underlying(a_wanted));
                });
            };
            // swapped arguments would look for an alias 0 to 3 and find none; the first of two set bits wins
            progressionIs(a_swap.alias(), Outside::kDeath, Progression::kSecond);
            progressionIs(a_swap.alias(), Outside::kCombat, Progression::kNone);
            progressionIs(a_swap.alias(), Outside::kDialogue, Progression::kFirst);
            progressionIs(PLAYER_ALIAS, Outside::kDeath, Progression::kNone);
            progressionIs(PLAYER_ALIAS, Outside::kCombat, Progression::kFirst);
            progressionIs(OwnScene::NONE, Outside::kCombat, Progression::kNone);
        }

        /**
         * What the scene does to its actions: which of them it reverts, ends and stops, by their status and by who plays them.
         */
        void judgeActions(Tally& a_tally, const AliasSwap& a_swap, RE::TESObjectREFR& a_item)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            OwnScene scene(a_swap.quest());
            const OwnAction played(ActionType::kTimer, a_swap.alias(), RUNNING);
            const OwnAction byPlayer(ActionType::kTimer, PLAYER_ALIAS, RUNNING);
            const OwnAction idle(ActionType::kPackage, a_swap.alias(), 0);
            for (auto* action : { played.get(), byPlayer.get(), idle.get() }) {
                scene->actions.push_back(action);
            }
            const auto callsAre = [&](const std::string_view a_binding, const std::vector<Call>& a_wanted) {
                const auto seen = takeCalls();
                a_tally.check(a_binding, seen == a_wanted, [&] {
                    return std::format("{}, not {}", describe(seen), describe(a_wanted));
                });
            };
            calls.clear();

            // the whole list, each once and with no buffer: any other walk of the actions calls another slot or leaves some out
            scene->ResetAllSceneActions();
            callsAre("BGSScene::ResetAllSceneActions", { { REVERT, played.get(), nullptr }, { REVERT, byPlayer.get(), nullptr }, { REVERT, idle.get(), nullptr } });

            // only the running action of the reference it is given ends, with the scene as the argument
            scene->CompleteActionforRef(&a_item);
            callsAre("BGSScene::CompleteActionforRef", { { END_ACTION, played.get(), scene.get() } });
            scene->CompleteActionforRef(player);
            callsAre("BGSScene::CompleteActionforRef", { { END_ACTION, byPlayer.get(), scene.get() } });
            played.setStatus(0);
            scene->CompleteActionforRef(&a_item);
            callsAre("BGSScene::CompleteActionforRef", {});
            played.setStatus(RUNNING);

            // every action is told, and a running one is ended first; the one of a reference that is no actor is marked complete too
            scene->StopAllActions();
            callsAre("BGSScene::StopAllActions",
                { { END_ACTION, played.get(), scene.get() },
                    { STOPPED, played.get(), scene.get() },
                    { END_ACTION, byPlayer.get(), scene.get() },
                    { STOPPED, byPlayer.get(), scene.get() },
                    { STOPPED, idle.get(), scene.get() } });
            a_tally.check("BGSScene::StopAllActions", played.status() == (RUNNING | COMPLETE) && byPlayer.status() == RUNNING && idle.status() == 0, [&] {
                return std::format("the actions' status is {}, {} and {}", played.status(), byPlayer.status(), idle.status());
            });

            // the reference's own way in: by the scene it says it is in and the type of the action
            played.setStatus(RUNNING);
            {
                const std::string binding = "TESObjectREFR::SetCurrentSceneActionComplete";
                OwnVtable<REFERENCE_SLOTS> reference(&a_item);
                reference.set(GET_SCENE, &answerScene);
                currentScene = scene.get();
                a_item.SetCurrentSceneActionComplete(ActionType::kTimer);
                callsAre(binding, { { END_ACTION, played.get(), scene.get() } });
                a_item.SetCurrentSceneActionComplete(ActionType::kPackage);
                callsAre(binding, {});
                currentScene = nullptr;
                a_item.SetCurrentSceneActionComplete(ActionType::kTimer);
                callsAre(binding, {});
            }
        }

        /**
         * The sound of a radio action goes to the running one of the reference it is given.
         */
        void judgeRadio(Tally& a_tally, const AliasSwap& a_swap, RE::TESObjectREFR& a_item)
        {
            const std::string binding = "BGSScene::SetSoundForRadioAction";
            constexpr std::uint32_t SOUND_ID = 0x1234567;
            RE::BGSSoundDescriptorForm* sound = nullptr;
            forEachForm<RE::BGSSoundDescriptorForm>([&](RE::BGSSoundDescriptorForm& a_sound) {
                sound = sound ? sound : &a_sound;
            });
            OwnScene scene(a_swap.quest());
            const OwnAction timer(ActionType::kTimer, a_swap.alias(), RUNNING);
            const OwnAction action(ActionType::kRadio, a_swap.alias(), RUNNING);
            scene->actions.push_back(timer.get());
            scene->actions.push_back(action.get());
            const auto* radio = static_cast<const RE::BGSSceneActionRadio*>(action.get());
            const auto* before = radio->topicSound;
            const auto idBefore = radio->soundID;
            const auto* own = radio->sound;
            const auto soundIs = [&](const RE::BGSSoundDescriptorForm* a_sound, const std::uint32_t a_id) {
                a_tally.check(binding, radio->topicSound == a_sound && radio->soundID == a_id && radio->sound == own, [&] {
                    return std::format("the action's sound is {:p} with the ID {:X}", static_cast<const void*>(radio->topicSound), radio->soundID);
                });
            };
            // neither another's action nor a completed one gets it
            scene->SetSoundForRadioAction(RE::PlayerCharacter::GetSingleton(), sound, SOUND_ID);
            soundIs(before, idBefore);
            action.setStatus(RUNNING | COMPLETE);
            scene->SetSoundForRadioAction(&a_item, sound, SOUND_ID);
            soundIs(before, idBefore);
            action.setStatus(RUNNING);
            scene->SetSoundForRadioAction(&a_item, sound, SOUND_ID);
            soundIs(sound, SOUND_ID);
        }

        /**
         * The current scene of the scene's actors, as the reference's own virtual functions are told it.
         */
        void judgeCurrentScene(Tally& a_tally, const AliasSwap& a_swap, RE::TESObjectREFR& a_item)
        {
            const std::string binding = "BGSScene::AddorRemoveSceneOnActors";
            OwnScene scene(a_swap.quest());
            OwnScene other(a_swap.quest());
            scene.addActor(a_swap.alias(), 0, 0);
            OwnVtable<REFERENCE_SLOTS> reference(&a_item);
            reference.set(GET_SCENE, &answerScene);
            reference.set(SET_SCENE, &record<SET_SCENE>);
            reference.set(AFTER_SCENE, &record<AFTER_SCENE>);
            const auto setTo = [&](const std::vector<const void*>& a_wanted) {
                std::vector<const void*> seen;
                for (const auto& call : takeCalls()) {
                    if (call.slot == SET_SCENE && call.object == &a_item) {
                        seen.push_back(call.argument);
                    }
                }
                a_tally.check(binding, seen == a_wanted, [&] {
                    return std::format("SetCurrentScene ran {} times, not {}", seen.size(), a_wanted.size());
                });
            };
            calls.clear();
            currentScene = nullptr;
            // a scene that isn't active is given to nobody
            scene->AddorRemoveSceneOnActors(true);
            setTo({});
            scene.bits() = bit(SceneBit::kActive);
            scene->AddorRemoveSceneOnActors(true);
            setTo({ scene.get() });
            // it is only taken from who has it
            currentScene = other.get();
            scene->AddorRemoveSceneOnActors(false);
            setTo({});
            currentScene = scene.get();
            scene->AddorRemoveSceneOnActors(false);
            setTo({ nullptr });
            currentScene = nullptr;
        }

        /**
         * The start of a scene without phases and actors: its event, its first phase, and a pause until the event is answered.
         */
        void judgeStart(Tally& a_tally, RE::TESQuest& a_quest)
        {
            struct Kept
            {
                std::uint32_t scene = 0;
                RE::SceneEventType type{};
            };

            const std::string binding = "BGSScene::StartOrEndScene";
            OwnScene scene(&a_quest);
            const Sink<RE::TESSceneEvent, Kept> sink(RE::TESSceneEvent::GetEventSource(), [](const RE::TESSceneEvent& a_event) {
                return Kept{ a_event.sceneID, a_event.type.get() };
            });
            const auto sent = [&] {
                const auto events = sink.events();
                return std::ranges::count_if(events, [](const Kept& a_event) {
                    return a_event.scene == NO_FORM && a_event.type == RE::SceneEventType::kBegin;
                });
            };
            // a scene that isn't active doesn't start
            scene->StartOrEndScene();
            a_tally.check(binding, scene->currentActivePhase == OwnScene::NONE && sent() == 0, [&] {
                return std::format("an inactive scene went to phase {} with {} events", scene->currentActivePhase, sent());
            });
            scene.bits() = bit(SceneBit::kActive);
            scene->StartOrEndScene();
            a_tally.check(binding, scene->currentActivePhase == 0 && sent() == 1 && (scene.bits() & bit(SceneBit::kPauseScene)) != 0, [&] {
                return std::format("phase {}, {} events, bits {:X}", scene->currentActivePhase, sent(), scene.bits());
            });
            // with the event answered it goes on
            scene.bits() |= bit(SceneBit::kSceneScriptFinished);
            scene->StartOrEndScene();
            a_tally.check(binding, scene.bits() == bit(SceneBit::kActive) && sent() == 1, [&] {
                return std::format("bits {:X} after the script, {} events", scene.bits(), sent());
            });
        }

        /**
         * A scene past its last phase: it waits for its random time and, when it repeats, begins again.
         */
        void judgeRun(Tally& a_tally, RE::TESQuest& a_quest)
        {
            const std::string binding = "BGSScene::RunScene";
            constexpr float WAIT = 50.0F;
            constexpr std::uint32_t REPEATS = 1U << 3;
            OwnScene scene(&a_quest);
            const OwnAction action(ActionType::kTimer, PLAYER_ALIAS, 0);
            scene->actions.push_back(action.get());
            scene.bits() = bit(SceneBit::kActive) | bit(SceneBit::kPauseScene);
            scene->startPhase = 4;
            scene->currentActivePhase = 0;
            scene->randomSceneTimer = WAIT;
            calls.clear();
            // paused: nothing moves
            scene->RunScene();
            a_tally.check(binding, scene->startPhase == 4 && fEqual(scene->randomSceneTimer, WAIT));
            // time left: it goes to its start phase, and only the time of one frame passes
            scene.bits() = bit(SceneBit::kActive);
            scene->RunScene();
            const auto passed = WAIT - scene->randomSceneTimer;
            a_tally.check(binding, scene->startPhase == OwnScene::NONE && scene->currentActivePhase == 4 && passed > 0.0F && passed < 1.0F && takeCalls().empty(), [&] {
                return std::format("phase {} with {} s gone", scene->currentActivePhase, passed);
            });
            // no time left and it repeats: back to the first phase, its actions stopped
            scene->randomSceneTimer = 0.0F;
            scene->flags = REPEATS;
            scene->RunScene();
            const auto stopped = takeCalls();
            const std::vector<Call> wanted{ { STOPPED, action.get(), scene.get() } };
            a_tally.check(binding, scene->currentActivePhase == 0 && scene.bits() == bit(SceneBit::kActive) && stopped == wanted, [&] {
                return std::format("a scene that repeats is in phase {}, bits {:X}, {}", scene->currentActivePhase, scene.bits(), describe(stopped));
            });
        }

        /**
         * Whether a player's dialogue action is at a choice: one that runs, or with FLAG::kLookAhead one of the current phase that hasn't run.
         * The action has no lines, so the choices it shows are empty ones, and no dialogue menu is open to show them.
         */
        void judgeChallenge(Tally& a_tally, const AliasSwap& a_swap)
        {
            const std::string binding = "BGSScene::DisplayPlayerSpeechChallenge";
            constexpr std::uint32_t LOOK_AHEAD = 1U << 10;
            OwnScene scene(a_swap.quest());
            const OwnAction other(ActionType::kTimer, a_swap.alias(), RUNNING);
            const OwnAction choice(ActionType::kPlayerDialogue, a_swap.alias(), RUNNING);
            choice.get()->startPhase = 2;
            choice.get()->endPhase = 3;
            scene->currentActivePhase = 2;
            const auto answers = [&](const bool a_wanted) {
                a_tally.answer(binding, scene->DisplayPlayerSpeechChallenge(), a_wanted);
            };
            // an action of another type is none, whatever its status
            scene->actions.push_back(other.get());
            answers(false);
            scene->actions.push_back(choice.get());
            answers(true);
            choice.setStatus(0);
            answers(false);
            scene->flags = LOOK_AHEAD;
            answers(true);
            choice.setStatus(RUNNING | COMPLETE);
            answers(false);
            choice.setStatus(0);
            scene->currentActivePhase = 7;
            answers(false);
        }

        RE::TESObjectSTAT* findStatic()
        {
            RE::TESObjectSTAT* found = nullptr;
            forEachForm<RE::TESObjectSTAT>([&](RE::TESObjectSTAT& a_static) {
                found = !found && a_static.GetModel() && *a_static.GetModel() ? &a_static : found;
            });
            return found;
        }

        REBENCH_PROBE("R38", "scenes-own", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "what a scene of the probe's own says of its actors and does to its actions, for the player and for a static that takes the place of what a "
                               "running quest's alias holds while the calls run",
            },
            [](Context& ctx) -> Step {
                auto* base = findStatic();
                if (!base) {
                    return Step::skip("no static to place");
                }
                auto spot = RE::PlayerCharacter::GetSingleton()->data.location;
                spot.z += 400.0F;
                const auto handle = f4cf::game::placeInWorld(*base, spot, 0.0F);
                const auto reference = handle ? handle.get() : nullptr;
                if (!reference) {
                    return Step::fail("the static wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                Tally tally;
                {
                    // another probe's watch would take the scenes and actions here for the game's
                    const re::WatchPause unwatched;
                    const AliasSwap swap(handle);
                    if (swap.quest()) {
                        ctx.note("quest", std::format("{:08X}, alias {}", swap.quest()->GetFormID(), swap.alias()));
                        judgeLists(tally, swap, *reference);
                        judgeActions(tally, swap, *reference);
                        judgeRadio(tally, swap, *reference);
                        judgeCurrentScene(tally, swap, *reference);
                        judgeStart(tally, *swap.quest());
                        judgeRun(tally, *swap.quest());
                        judgeChallenge(tally, swap);
                    }
                }
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
                return tally.result(ctx);
            });

        // -------------------------------------------------------------------------------------------------- conditions and lines

        /**
         * A condition item on the player that compares what a function answers.
         */
        RE::TESConditionItem makeItem(const std::uint16_t a_function, const RE::ENUM_COMPARISON_CONDITION a_comparison, const float a_value, const bool a_or)
        {
            RE::TESConditionItem item{};
            item.data.value = a_value;
            item.data.functionData.function = static_cast<RE::SCRIPT_OUTPUT>(a_function);
            item.data.condition = a_comparison;
            item.data.object = RE::CONDITIONITEMOBJECT::kSelf;
            item.data.compareOr = a_or ? 1 : 0;
            return item;
        }

        /**
         * Lists of conditions of the probe's own on the player, asked for as a list and as the start of a scene's phase.
         */
        void judgeConditions(Tally& a_tally)
        {
            constexpr std::uint16_t GET_DEAD = 46;
            constexpr std::uint16_t GET_LEVEL = 80;
            using Compare = RE::ENUM_COMPARISON_CONDITION;

            struct Case
            {
                bool isAliveFirst;
                bool isOr;
                bool wanted;
            };

            // alive and of a level nobody has: false by AND and true by OR, whichever comes first
            for (const auto& [isAliveFirst, isOr, wanted] : { Case{ true, false, false }, Case{ false, false, false }, Case{ true, true, true }, Case{ false, true, true } }) {
                std::array items{ makeItem(GET_DEAD, Compare::kEqual, 0.0F, isOr), makeItem(GET_LEVEL, Compare::kGreaterThanEqual, 100000.0F, isOr) };
                if (!isAliveFirst) {
                    std::swap(items[0], items[1]);
                }
                items[0].next = &items[1];
                RE::TESCondition condition;
                condition.head = items.data();
                RE::ConditionCheckParams params;
                params.actionRef = RE::PlayerCharacter::GetSingleton();
                params.targetRef = RE::PlayerCharacter::GetSingleton();
                a_tally.answer("TESCondition::IsTrueFor", condition.IsTrueFor(params), wanted);
                condition.head = nullptr;

                // the phase asks its start conditions on the player and not its completion conditions, which say the opposite
                auto opposite = makeItem(GET_DEAD, wanted ? Compare::kNotEqual : Compare::kEqual, 0.0F, false);
                Blank<RE::BGSScenePhase> phase;
                phase->startConditions.head = items.data();
                phase->completionConditions.head = &opposite;
                OwnScene scene(nullptr);
                a_tally.answer("BGSScenePhase::CheckStartConditions", phase->CheckStartConditions(scene.get()), wanted);
            }
        }

        /**
         * The scene a line is tied to, and what the line's begin sends and gives. The line is the probe's own, so no game line changes.
         */
        void judgeLine(Tally& a_tally)
        {
            using Script = RE::TESTopicInfo::TOPIC_INFO_RESULT_SCRIPT;
            using LineFlag = RE::TOPIC_INFO_DATA::TOPIC_INFO_FLAGS;

            struct Kept
            {
                const void* reference = nullptr;
                std::uint32_t info = 0;
                RE::TopicInfoEventType type{};
            };

            const std::string tie = "TESTopicInfo::SetScene";
            const std::string run = "TESTopicInfo::RunResult";
            std::vector<RE::BGSScene*> scenes;
            forEachForm<RE::BGSScene>([&](RE::BGSScene& a_scene) {
                if (scenes.size() < 2) {
                    scenes.push_back(&a_scene);
                }
            });
            if (scenes.size() < 2) {
                return;
            }
            RE::BGSScene* const none = nullptr;
            Blank<RE::TESTopicInfo> line;
            RE::stl::emplace_vtable(&*line);
            line->formID = NO_FORM;
            // the table beside the lines, read back by the engine's own look-up: set, replaced, taken out
            for (auto* scene : { scenes[0], scenes[1], none, scenes[0] }) {
                line->SetScene(scene);
                a_tally.pointer(tie, line->GetScene(), scene);
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const RE::ObjectRefHandle handle = player->GetHandle();
            {
                const Sink<RE::TESTopicInfoEvent, Kept> sink(RE::TESTopicInfoEvent::GetEventSource(), [](const RE::TESTopicInfoEvent& a_event) {
                    return Kept{ a_event.ref.get(), a_event.topicInfoID, a_event.type.get() };
                });
                // a line that starts its scene at its end: the begin gives the scene and starts nothing
                line->data.flags.set(LineFlag::kStartSceneOnEnd);
                a_tally.pointer(run, line->RunResult(Script::kBegin, handle, false), scenes[0]);
                a_tally.pointer(run, line->RunResult(Script::kBegin, handle, true), none);
                const auto events = sink.events();
                const auto mine = std::ranges::count_if(events, [&](const Kept& a_event) {
                    return a_event.info == NO_FORM && a_event.reference == static_cast<RE::TESObjectREFR*>(player) && a_event.type == RE::TopicInfoEventType::kBegin;
                });
                // two begins, two events for the speaker; and only the end marks the line as said
                a_tally.check(run, mine == 2 && !line->data.flags.all(LineFlag::kDialogueInfoSaid), [&] {
                    return std::format("{} begin events of the line, flags {:X}", mine, line->data.flags.underlying());
                });
            }
            line->SetScene(nullptr);
        }

        // the lines of a topic
        std::vector<RE::TESTopicInfo*> linesOf(const RE::TESTopic& a_topic)
        {
            return { a_topic.topicInfos, a_topic.topicInfos + a_topic.numTopicInfos };
        }

        /**
         * Topics whose lines are loaded, unheard and without a challenge's result, so that a reset leaves them as they were.
         */
        std::vector<RE::TESTopic*> findFreshTopics(const std::size_t a_count)
        {
            std::vector<RE::TESTopic*> candidates;
            forEachForm<RE::TESTopic>([&](RE::TESTopic& a_topic) {
                if (a_topic.topicInfos && a_topic.numTopicInfos >= 2 && a_topic.numTopicInfos < 20 && candidates.size() < 500) {
                    candidates.push_back(&a_topic);
                }
            });
            std::vector<RE::TESTopic*> topics;
            for (auto* topic : candidates) {
                const auto lines = linesOf(*topic);
                const bool isFresh = std::ranges::all_of(lines, [](RE::TESTopicInfo* a_line) {
                    return a_line && !a_line->data.flags.all(RE::TOPIC_INFO_DATA::TOPIC_INFO_FLAGS::kDialogueInfoSaid) &&
                           a_line->GetSuccessLevel() == RE::TESTopicInfo::CC_SUCCESS_NONE;
                });
                if (isFresh && topics.size() < a_count) {
                    topics.push_back(topic);
                }
            }
            return topics;
        }

        /**
         * The heard mark of the lines of a dialogue action's topics.
         */
        void judgeChallengeReset(Tally& a_tally)
        {
            using LineFlag = RE::TOPIC_INFO_DATA::TOPIC_INFO_FLAGS;
            const auto topics = findFreshTopics(3);
            if (topics.size() < 3) {
                return;
            }
            const auto mark = [&](const bool a_isHeard) {
                for (const auto* topic : topics) {
                    for (auto* line : linesOf(*topic)) {
                        if (a_isHeard) {
                            line->data.flags.set(LineFlag::kDialogueInfoSaid);
                        } else {
                            line->data.flags.reset(LineFlag::kDialogueInfoSaid);
                        }
                    }
                }
            };
            const auto heard = [](const RE::TESTopic* a_topic) {
                const auto lines = linesOf(*a_topic);
                return static_cast<std::size_t>(std::ranges::count_if(lines, [](const RE::TESTopicInfo* a_line) {
                    return a_line->data.flags.all(LineFlag::kDialogueInfoSaid);
                }));
            };
            const OwnAction action(ActionType::kPlayerDialogue, PLAYER_ALIAS, 0);
            const OwnAction other(ActionType::kNPCResponse, PLAYER_ALIAS, 0);
            auto* choice = static_cast<RE::BGSSceneActionPlayerDialogue*>(action.get());
            // the first and the last place; the third topic belongs to an action that isn't the player's
            choice->responseTopics[0] = topics[0];
            choice->responseTopics[3] = topics[1];
            static_cast<RE::BGSSceneActionConversationBase*>(other.get())->responseTopics[0] = topics[2];
            const auto judge = [&](const std::string_view a_binding) {
                a_tally.check(a_binding, heard(topics[0]) == 0 && heard(topics[1]) == 0 && heard(topics[2]) == topics[2]->numTopicInfos, [&] {
                    return std::format("{}, {} and {} lines are still heard", heard(topics[0]), heard(topics[1]), heard(topics[2]));
                });
            };
            mark(true);
            choice->ResetSpeechChallengeInfo();
            judge("BGSSceneActionPlayerDialogue::ResetSpeechChallengeInfo");
            mark(true);
            OwnScene scene(nullptr);
            scene->actions.push_back(other.get());
            scene->actions.push_back(action.get());
            scene->ResetSpeechChallengeInfos();
            judge("BGSScene::ResetSpeechChallengeInfos");
            mark(false);
        }

        /**
         * The event source of the Vault Boy's clips; null until the game's first event.
         */
        RE::BSTEventSource<RE::HUDPerkVaultBoyData>* vaultBoySource()
        {
            static REL::Relocation<std::byte**> source{ REL::RelocationID(894028, 2695918, 894028, 4803209) };
            return *source ? reinterpret_cast<RE::BSTEventSource<RE::HUDPerkVaultBoyData>*>(*source + 0x10) : nullptr;
        }

        void judgeAnimation(Tally& a_tally)
        {
            struct Kept
            {
                bool isEmpty = false;
                bool isSpeech = false;
                bool isVats = false;
            };

            if (!vaultBoySource()) {
                RE::DialogueMenuUtils::ShowSpeechChallengeAnim(); // the first event makes the source
            }
            const Sink<RE::HUDPerkVaultBoyData, Kept> sink(vaultBoySource(), [](const RE::HUDPerkVaultBoyData& a_event) {
                return Kept{ a_event.SwfName.empty() && !a_event.soundForm, a_event.dialogueSpeechChallengeAnim, a_event.VATSCritAppliedAnim || a_event.VATSCritFillenAnim };
            });
            RE::DialogueMenuUtils::ShowSpeechChallengeAnim();
            const auto events = sink.events();
            // the VATS animations go through the same source with another flag, a perk's with a clip
            a_tally.check("DialogueMenuUtils::ShowSpeechChallengeAnim", events.size() == 1 && events[0].isEmpty && events[0].isSpeech && !events[0].isVats, [&] {
                return std::format("{} events, the first for speech {}, for VATS {}", events.size(), !events.empty() && events[0].isSpeech, !events.empty() && events[0].isVats);
            });
        }

        REBENCH_PROBE("R38", "scenes-lines", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "condition lists of the probe's own, the scene and the begin of a line of its own, the heard mark of three topics' lines, and the event of the "
                               "speech challenge's animation, which shows on the HUD",
            },
            [](Context& ctx) -> Step {
                Tally tally;
                judgeConditions(tally);
                judgeLine(tally);
                judgeChallengeReset(tally);
                judgeAnimation(tally);
                return tally.result(ctx);
            });
    }
}
