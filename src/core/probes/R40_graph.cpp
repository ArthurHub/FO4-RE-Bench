// What the functions of a behavior graph do to it: a settler of the probe's own, whose graph is stopped, started, copied into and asked.

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/ActorMediator.h"
#include "RE/Bethesda/BGSDefaultObjectManager.h"
#include "RE/Bethesda/BSAnimationGraph.h"
#include "RE/Bethesda/BShkbAnimationGraph.h"
#include "RE/Bethesda/IOTask.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/PlayerControls.h"
#include "RE/Bethesda/UISaveLoadManager.h"
#include "RE/Havok/hkbBehaviorGraph.h"

#include "core/probes/R38_people.h"
#include "core/probes/R40_common.h"

namespace re_bench::probe::r40
{
    namespace
    {
        // ------------------------------------------------------------------------------------------------- the ragdoll's functors

        // what the slots that stand in for the graph's own saw
        struct SlotCall
        {
            std::uint32_t slot = 0;
            void* graph = nullptr;
            std::uint32_t calls = 0;
        };

        SlotCall slotCall;

        template <std::uint32_t SLOT>
        void recordSlot(void* a_graph)
        {
            slotCall = { .slot = SLOT, .graph = a_graph, .calls = slotCall.calls + 1 };
        }

        /**
         * Runs a functor on a graph whose slot SLOT is the probe's own: it has to call that slot, on that graph, once, and set its flag; on no
         * graph it has to do neither. Two of the slots do nothing in the game's own class, so there is no other effect to see.
         */
        template <std::uint32_t SLOT, class Functor>
        void judgeFunctor(Tally& a_tally, const std::string_view a_name, RE::BSTSmartPointer<RE::BShkbAnimationGraph>& a_graph)
        {
            constexpr std::size_t SLOTS = 0x16;
            Functor functor;
            slotCall = {};
            bool goesOn = false;
            {
                r38::OwnVtable<SLOTS> own(a_graph.get());
                own.set(SLOT, &recordSlot<SLOT>);
                goesOn = functor(a_graph);
            }
            const bool ran = at<bool>(&functor, 0);
            const auto seen = slotCall;
            a_tally.check(a_name, goesOn && ran && seen.slot == SLOT && seen.calls == 1 && seen.graph == a_graph.get(), [&] {
                return std::format("called slot {:#x} {} times on {}, flag {}, answer {}", seen.slot, seen.calls, seen.graph, ran, goesOn);
            });
            RE::BSTSmartPointer<RE::BShkbAnimationGraph> none;
            Functor untouched;
            const bool goesOnWithNone = untouched(none);
            a_tally.check(a_name, goesOnWithNone && !at<bool>(&untouched, 0) && slotCall.calls == 1, [] {
                return std::string("a null graph isn't skipped");
            });
        }

        void judgeFunctors(Tally& a_tally, RE::BSTSmartPointer<RE::BShkbAnimationGraph>& a_graph)
        {
            using namespace RE::RagdollSystemUtils;
            judgeFunctor<0x06, ResetDriversFunctor>(a_tally, "RagdollSystemUtils::ResetDriversFunctor::operator()", a_graph);
            judgeFunctor<0x08, UpdateRagdollConstraints>(a_tally, "RagdollSystemUtils::UpdateRagdollConstraints::operator()", a_graph);
            judgeFunctor<0x0A, RemoveAttachmentsFromWorldFunctor>(a_tally, "RagdollSystemUtils::RemoveAttachmentsFromWorldFunctor::operator()", a_graph);
            judgeFunctor<0x0B, RestoreOriginalMassInRagdollFunctor>(a_tally, "RagdollSystemUtils::RestoreOriginalMassInRagdollFunctor::operator()", a_graph);
        }

        // ------------------------------------------------------------------------------------------------------- the graph's state

        /**
         * Stops and starts the graph, by Havok's own flag on the behavior: stopping always answers true, starting one that runs false.
         */
        void judgeActivation(Tally& a_tally, RE::BSAnimationGraphManager& a_manager, RE::BShkbAnimationGraph& a_graph)
        {
            const RE::BSAutoLock lock(a_manager.updateLock);
            const auto& active = a_graph.behaviorGraph->isActive;
            const auto stop = [&] {
                const bool stopped = a_graph.DeactivateImpl(nullptr);
                a_tally.check("BShkbAnimationGraph::DeactivateImpl", stopped && !active, [&] {
                    return std::format("answers {}, the graph is {}", stopped, active ? "active" : "stopped");
                });
            };
            if (!active) {
                return;
            }
            a_tally.answer("BShkbAnimationGraph::ActivateImpl", a_graph.ActivateImpl(), false);
            stop();
            a_tally.answer("BShkbAnimationGraph::ActivateImpl", a_graph.ActivateImpl(), true);
            a_tally.check("BShkbAnimationGraph::ActivateImpl", active, [] {
                return std::string("the graph is still stopped");
            });
            if (!REL::Module::IsNG()) {
                a_tally.answer("BSAnimationGraphManager::Activate", a_manager.Activate(), false);
                stop();
                a_tally.answer("BSAnimationGraphManager::Activate", a_manager.Activate(), true);
                a_tally.check("BSAnimationGraphManager::Activate", active, [] {
                    return std::string("the graph is still stopped");
                });
            }
        }

        /**
         * Sends the local pose somewhere else, then has the graph take it from the nodes it animates again.
         */
        void judgeSync(Tally& a_tally, RE::BSAnimationGraphManager& a_manager, RE::BShkbAnimationGraph& a_graph)
        {
            constexpr std::size_t TRACKS = 0x1F8;
            constexpr std::size_t POSE_AT = 0x34;
            constexpr std::size_t POSE_SIZE = 0x30;
            const RE::BSAutoLock lock(a_manager.updateLock);
            const auto* output = at<std::byte*>(&a_graph, TRACKS);
            auto* tracks = output ? at<std::byte*>(output, 0) : nullptr;
            if (!tracks) {
                return;
            }
            auto* pose = tracks + at<std::int16_t>(tracks, POSE_AT);
            std::uint32_t judged = 0;
            for (std::uint32_t i = 0; i < a_graph.boneNodes.size() && judged < 5; ++i) {
                const auto& bone = a_graph.boneNodes[i];
                if (!bone.object || bone.boneIndex >= 0) {
                    continue;
                }
                auto& place = at<RE::NiPoint3>(pose, i * POSE_SIZE);
                place.x += 100.0F;
                const auto moved = place;
                a_graph.SyncFromTargetImpl();
                const auto& wanted = bone.object->local.translate;
                a_tally.check("BShkbAnimationGraph::SyncFromTargetImpl", isNear(place, wanted, 0.01F) && !isNear(moved, wanted, 1.0F), [&] {
                    return std::format("bone {} is at {}, its node at {}", i, text(place), text(wanted));
                });
                ++judged;
            }
        }

        /**
         * The holder's graph keeps the 3D it has: that one is taken again, another is refused.
         */
        void judgeTargets(Tally& a_tally, RE::Actor& a_actor, RE::BShkbAnimationGraph& a_graph)
        {
            auto* own = a_graph.target;
            auto* other = RE::PlayerCharacter::GetSingleton()->Get3D();
            if (!own || !other || own == other) {
                return;
            }
            a_tally.answer("IAnimationGraphManagerHolder::SetAnimationGraphTargets", a_actor.SetAnimationGraphTargets(*other, true), false);
            a_tally.check("IAnimationGraphManagerHolder::SetAnimationGraphTargets", a_graph.target == own, [] {
                return std::string("the graph moves another actor's 3D");
            });
            a_tally.answer("IAnimationGraphManagerHolder::SetAnimationGraphTargets", a_actor.SetAnimationGraphTargets(*own, true), true);
            a_tally.check("IAnimationGraphManagerHolder::SetAnimationGraphTargets", a_graph.target == own, [] {
                return std::string("the graph has lost its 3D");
            });
        }

        /**
         * A context as Havok hands it to a node, with only its first two members: the character, and the behavior where it has one.
         */
        void judgeContext(Tally& a_tally, RE::BShkbAnimationGraph& a_graph)
        {
            if (REL::Module::IsNG()) {
                return;
            }
            const auto graphOf = [&](const void* a_character, const void* a_behavior) {
                const std::array<const void*, 16> context{ a_character, a_behavior };
                return RE::BShkbAnimationGraphHelpers::GetGraphFromContext(*reinterpret_cast<const RE::hkbContext*>(context.data()));
            };
            constexpr std::string_view NAME = "BShkbAnimationGraphHelpers::GetGraphFromContext";
            a_tally.pointer(NAME, graphOf(&a_graph.character, nullptr), &a_graph);
            a_tally.pointer(NAME, graphOf(nullptr, a_graph.behaviorGraph), &a_graph);
            alignas(16) std::array<std::byte, sizeof(RE::hkbCharacter)> empty{};
            a_tally.pointer(NAME, graphOf(empty.data(), nullptr), static_cast<RE::BShkbAnimationGraph*>(nullptr));
        }

        /**
         * The sub-graphs the settler's graph has taken in, which are loaded, and one that nobody has asked for.
         */
        void judgeSubGraphs(Tally& a_tally, RE::BShkbAnimationGraph& a_graph)
        {
            constexpr std::string_view NAME = "BSSubBehaviorGraphSingleton::GetDataIfLoaded";
            constexpr std::size_t DATA_AT = 0x40;
            constexpr std::size_t FINISHED_AT = 0x1A3;
            auto* singleton = RE::BSSubBehaviorGraphSingleton::GetSingleton();
            const auto ask = [&](const std::uint64_t a_handle) {
                return static_cast<std::byte*>(singleton->GetDataIfLoaded(RE::SubgraphHandle{ a_handle }, RE::IO_TASK_PRIORITY::kDisabled));
            };
            a_tally.answer(NAME, ask(0x7FFF'1234'5678) != nullptr, false);
            if (!a_graph.swapData) {
                return;
            }
            const RE::BSAutoLock lock(a_graph.swapDataLock);
            for (const auto& entry : a_graph.swapData->entries) {
                if (!entry.sharedData || entry.remove) {
                    continue;
                }
                const auto* data = ask(entry.handle);
                a_tally.answer(NAME, data != nullptr, true);
                a_tally.check(NAME, data == entry.sharedData && className(data - DATA_AT) == "BSSubBehaviorGraphSingletonData" && at<bool>(data - DATA_AT, FINISHED_AT), [&] {
                    return std::format("gives {}, the graph has {}", static_cast<const void*>(data), entry.sharedData);
                });
            }
        }

        // -------------------------------------------------------------------------------------------------- the states of actions

        struct ActionState
        {
            RE::DEFAULT_OBJECT action;
            const char* variable;
            std::int32_t value;
        };

        /**
         * The graph variables that the actions of moving, turning and falling set before their idle is looked for, and the one of the jump after
         * it. Each is first given a value no action sets.
         */
        void judgeActionStates(Tally& a_tally, RE::Actor& a_actor)
        {
            using enum RE::DEFAULT_OBJECT;
            constexpr std::int32_t ODD = 9;
            constexpr std::array BEFORE{
                ActionState{ kActionMoveStart, "iSyncIdleLocomotion", 1 },
                ActionState{ kActionMoveStop, "iSyncIdleLocomotion", 0 },
                ActionState{ kActionTurnRight, "iSyncTurnState", 0 },
                ActionState{ kActionTurnLeft, "iSyncTurnState", 2 },
                ActionState{ kActionTurnStop, "iSyncTurnState", 1 },
                ActionState{ kActionMoveForward, "iSyncForwardState", 0 },
                ActionState{ kActionMoveBackward, "iSyncForwardState", 1 },
                ActionState{ kActionMoveLeft, "iSyncStrafeState", 1 },
                ActionState{ kActionMoveRight, "iSyncStrafeState", 0 },
                ActionState{ kActionFall, "iSyncJumpState", 2 },
                ActionState{ kActionLand, "iSyncJumpState", 0 },
            };
            const auto run = [&](const std::string_view a_name, const ActionState& a_state, const auto& a_call, const std::int32_t a_wanted) {
                const RE::BSFixedString variable(a_state.variable);
                std::int32_t held = 0;
                auto* action = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject<RE::BGSAction>(a_state.action);
                if (!action || !a_actor.GetGraphVariableImplInt(variable, held)) {
                    return;
                }
                a_actor.SetGraphVariableInt(variable, ODD);
                RE::ScopedActionData data(RE::ActionInput::ACTIONPRIORITY::kTry, &a_actor, action);
                a_call(*data.get());
                std::int32_t now = ODD;
                a_actor.GetGraphVariableImplInt(variable, now);
                a_actor.SetGraphVariableInt(variable, held);
                a_tally.check(a_name, now == a_wanted, [&] {
                    return std::format("action {} leaves {} at {}, not {}", static_cast<std::int32_t>(a_state.action), a_state.variable, now, a_wanted);
                });
            };
            for (const auto& state : BEFORE) {
                run(
                    "ActorStateManager::SetStatesBeforeAction",
                    state,
                    [](RE::BGSActionData& a_data) {
                        RE::ActorStateManager::SetStatesBeforeAction(a_data);
                    },
                    state.value);
            }
            constexpr ActionState JUMP{ kActionJump, "iSyncJumpState", 1 };
            for (const bool success : { true, false }) {
                run(
                    "ActorStateManager::SetStatesAfterAction",
                    JUMP,
                    [success](RE::BGSActionData& a_data) {
                        RE::ActorStateManager::SetStatesAfterAction(a_data, success);
                    },
                    success ? JUMP.value : ODD);
            }
        }

        // ---------------------------------------------------------------------------------------------------------- without an actor

        /**
         * Whether a behavior is a wrapping one, by its file's name in any case, as the game tells them.
         */
        bool isWrapping(const char* a_name)
        {
            std::string name(a_name);
            std::ranges::transform(name, name.begin(), [](const unsigned char a_letter) {
                return static_cast<char>(std::tolower(a_letter));
            });
            return name.contains("wrapping");
        }

        /**
         * The names of wrapping behaviors against the game's own map, walked by hand: a key gives its value, and the value's own where it has one.
         */
        void judgeRemappedNames(Tally& a_tally)
        {
            constexpr std::string_view NAME = "BehaviorNameRemappingSingleton::GetRemappedBehaviorName";
            RE::BSFixedString madeUp("REBenchWrappingBehavior.hkx");
            a_tally.answer(NAME, RE::BehaviorNameRemappingSingleton::GetRemappedBehaviorName(madeUp), false);
            a_tally.check(NAME, madeUp == "REBenchWrappingBehavior.hkx", [] {
                return std::string("changes a name it doesn't know");
            });
            // 1.10.984's ID of the map's owner isn't known
            if (re::runtimeIndex() == 1) {
                return;
            }

            struct Entry
            {
                RE::BSFixedString name;
                const std::byte* data;
                const Entry* next;
            };

            constexpr std::size_t CAPACITY = 0x24;
            constexpr std::size_t ENTRIES = 0x40;
            constexpr std::size_t OTHER_NAME = 0x18;
            static const REL::Relocation<std::byte**> owner{ REL::VariantID(61301, 0, 0x59306F0, 4796077) };
            const auto* map = *owner;
            const auto* entries = map ? at<const Entry*>(map, ENTRIES) : nullptr;
            const auto capacity = entries ? at<std::uint32_t>(map, CAPACITY) : 0;
            const auto wrapped = [&](const RE::BSFixedString& a_name) -> const RE::BSFixedString* {
                if (!isWrapping(a_name.c_str())) {
                    return nullptr;
                }
                for (std::uint32_t i = 0; i < capacity; ++i) {
                    if (entries[i].next && entries[i].name == a_name) {
                        const auto* other = entries[i].data ? &at<RE::BSFixedString>(entries[i].data, OTHER_NAME) : nullptr;
                        return other && !other->empty() ? other : nullptr;
                    }
                }
                return nullptr;
            };
            std::uint32_t judged = 0;
            for (std::uint32_t i = 0; i < capacity && judged < 200; ++i) {
                if (!entries[i].next) {
                    continue;
                }
                const auto* wanted = wrapped(entries[i].name);
                const bool has = wanted != nullptr;
                for (const auto* further = wanted; further; further = wrapped(*further)) {
                    wanted = further;
                }
                RE::BSFixedString name = entries[i].name;
                const bool answered = RE::BehaviorNameRemappingSingleton::GetRemappedBehaviorName(name);
                a_tally.answer(NAME, answered, has, [&] {
                    return std::string(entries[i].name.c_str());
                });
                a_tally.check(NAME, name == (has ? *wanted : entries[i].name), [&] {
                    return std::format("{} becomes {}", entries[i].name.c_str(), name.c_str());
                });
                ++judged;
            }
        }

        std::uint32_t acceptedCalls = 0;
        std::uint32_t declinedCalls = 0;

        void judgeSmallCalls(Tally& a_tally)
        {
            // the round goes on by itself: the engine flips it each time its textures have all had their turn
            const bool round = RE::TextureUpdateStage::GetRound();
            auto& center = RE::TextureUpdateStage::GetCenter();
            center = {};
            RE::TextureUpdateStage::StartOver();
            const auto& place = RE::PlayerCharacter::GetSingleton()->data.location;
            a_tally.check("TextureUpdateStage::StartOver", RE::TextureUpdateStage::GetRound() != round && isNear(center, place, 1.0F), [&] {
                return std::format("round {} to {}, center {}, the player at {}", round, RE::TextureUpdateStage::GetRound(), text(center), text(place));
            });

            acceptedCalls = 0;
            declinedCalls = 0;
            const auto accept = [] {
                ++acceptedCalls;
            };
            const auto decline = [] {
                ++declinedCalls;
            };
            const bool withCall = RE::UISaveLoadManager::PerformSaveValidityChecks(nullptr, accept, decline);
            const bool withNone = RE::UISaveLoadManager::PerformSaveValidityChecks(nullptr, nullptr, decline);
            a_tally.check("UISaveLoadManager::PerformSaveValidityChecks", withCall && withNone && acceptedCalls == 1 && declinedCalls == 0, [&] {
                return std::format("answers {} and {}, {} accepted, {} declined", withCall, withNone, acceptedCalls, declinedCalls);
            });
        }

        struct State
        {
            Phase phase;
            RE::ObjectRefHandle settler;
        };

        /**
         * A settler of its own, some frames after his 3D is there so that his sub-graphs are too.
         */
        Step judgeGraph(Context& a_ctx)
        {
            constexpr std::uint32_t MOST = 400;
            constexpr std::uint32_t SETTLED = 60;
            auto& state = a_ctx.state<State>();
            if (state.phase.at == 0) {
                state.settler = placeSettler(a_ctx);
                return state.settler ? state.phase.to(a_ctx, 1) : Step::fail("no settler was placed");
            }
            const auto actor = r38::loadedActor(state.settler);
            if (state.phase.at == 1) {
                if (actor) {
                    return state.phase.to(a_ctx, 2);
                }
                if (state.phase.waited(a_ctx) > MOST) {
                    removeSettler(a_ctx, state.settler);
                    return Step::skip("the settler didn't load");
                }
                return Step::next();
            }
            if (actor && state.phase.waited(a_ctx) < SETTLED) {
                return Step::next();
            }
            Tally tally;
            {
                RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
                if (actor && actor->GetAnimationGraphManagerImpl(manager) && manager && !manager->graph.empty() && manager->graph[0] && manager->graph[0]->behaviorGraph) {
                    auto graph = manager->graph[0];
                    judgeContext(tally, *graph);
                    judgeSubGraphs(tally, *graph);
                    judgeActionStates(tally, *actor);
                    judgeFunctors(tally, graph);
                    judgeTargets(tally, *actor, *graph);
                    judgeSync(tally, *manager, *graph);
                    judgeActivation(tally, *manager, *graph);
                }
            }
            removeSettler(a_ctx, state.settler);
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R40", "graph-settler", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description = "a settler's behavior graph: stopped and started, its pose taken from its nodes, its 3D, its sub-graphs, the states of actions",
            },
            judgeGraph);

        REBENCH_PROBE("R40", "graph-names", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "the names of wrapping behaviors against the game's map; the texture round's start; the save check's two callbacks",
            },
            [](Context& a_ctx) -> Step {
                Tally tally;
                judgeRemappedNames(tally);
                judgeSmallCalls(tally);
                return tally.result(a_ctx);
            });
    }
}
