// Round 32 (R32), actors: what the actors in high process know of each other, their movement agents, the package they run,
// their animation graphs and the effects on them, for the player, the actors around and a settler of the probe's own.

#include "RE/Bethesda/ActiveEffect.h"
#include "RE/Bethesda/ActorKnowledge.h"
#include "RE/Bethesda/BGSTypedItem.h"
#include "RE/Bethesda/BShkbAnimationGraph.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/MovementAgent.h"
#include "RE/Bethesda/MovementController.h"
#include "RE/Havok/hkaSkeleton.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32_actors
{
    namespace
    {
        using namespace r32_common;

        /**
         * What an actor knows of others: each entry's owner is the actor, its target the one the array's key names.
         */
        void knowledge(Tally& a_tally, const RE::Actor& a_actor)
        {
            auto* high = a_actor.currentProcess ? a_actor.currentProcess->high : nullptr;
            if (!high) {
                return;
            }
            const RE::BSAutoReadLock guard(high->knowledgeLock);
            for (const auto& entry : high->knowledgeArray) {
                const auto* known = entry.second.get();
                if (!known) {
                    continue;
                }
                const auto owner = known->owner.get();
                a_tally.that(owner.get() == &a_actor, "ActorKnowledge::owner", [&] {
                    return std::format("a {} for {:08X}", className(owner.get()), a_actor.GetFormID());
                });
                if (const auto target = known->target.get()) {
                    a_tally.that(target->GetFormID() == entry.first, "ActorKnowledge::target", [&] {
                        return std::format("{:08X} under the key {:08X}", target->GetFormID(), entry.first);
                    });
                }
                a_tally.isA(known->detectionState.get(), { "DetectionState" }, "ActorKnowledge::detectionState");
                for (const auto& listener : known->listeners) {
                    a_tally.isA(listener.get(), { "DetectionListener" }, "ActorKnowledge::listeners");
                }
            }
        }

        /**
         * The whole object a_part is a base of: a vtable's locator, in front of it, says how far the part is inside it.
         */
        const void* wholeOf(const void* a_part)
        {
            const auto* table = *static_cast<const std::uintptr_t* const*>(a_part);
            const auto* locator = reinterpret_cast<const std::uint32_t*>(table[-1]);
            return static_cast<const std::uint8_t*>(a_part) - locator[1];
        }

        /**
         * The agents behind the interfaces an actor's movement controller has: each knows the controller it registered
         * with, and those with an actor or a reference of their own have the controller's.
         */
        void movement(Tally& a_tally, const RE::Actor& a_actor)
        {
            auto* controller = a_actor.movementController.get();
            if (!controller) {
                return;
            }
            a_tally.that(controller->actor == &a_actor, "MovementControllerNPC::actor");
            a_tally.isFlag(controller->flying, "MovementControllerNPC::flying");
            a_tally.isFlag(controller->directControl, "MovementControllerNPC::directControl");
            a_tally.isFlag(controller->plannerDirectControl, "MovementControllerNPC::plannerDirectControl");
            a_tally.isFlag(controller->setLoaded, "MovementControllerNPC::setLoaded");
            a_tally.isFlag(controller->fullSetLoaded, "MovementControllerNPC::fullSetLoaded");
            a_tally.isFlag(controller->staticPath, "MovementControllerNPC::staticPath");
            const auto* self = static_cast<const RE::IMovementControllerRegisterInterface*>(controller);
            const auto registered = [&](const void* a_with, const std::string_view a_agent) {
                a_tally.that(a_with == self, std::string(a_agent) + "::registerInterface", [&] {
                    return std::format("{:p}, the controller is {:p}", a_with, static_cast<const void*>(self));
                });
            };
            const RE::BSAutoReadLock guard(controller->interfaceLock);
            for (const auto& entry : controller->interfaces) {
                const auto name = entry.second ? className(entry.second) : std::string();
                if (!name.starts_with("Movement") || !name.contains("Agent")) {
                    continue;
                }
                const auto* whole = wholeOf(entry.second);
                if (name == "MovementPlannerAgentWarp") {
                    const auto& agent = *static_cast<const RE::MovementPlannerAgentWarp*>(whole);
                    registered(agent.registerInterface, name);
                    a_tally.that(agent.actor == &a_actor, "MovementPlannerAgentWarp::actor");
                } else if (name == "MovementPlannerAgentDirectControl") {
                    registered(static_cast<const RE::MovementPlannerAgentDirectControl*>(whole)->registerInterface, name);
                } else if (name == "MovementHandlerAgentPlayerControls") {
                    const auto& agent = *static_cast<const RE::MovementHandlerAgentPlayerControls*>(whole);
                    registered(agent.registerInterface, name);
                    a_tally.isFlag(agent.dampenOutput, "MovementHandlerAgentPlayerControls::dampenOutput");
                    a_tally.isFlag(agent.waitingForAnimation, "MovementHandlerAgentPlayerControls::waitingForAnimation");
                    a_tally.isFlag(agent.largeDeltaAnimationFailed, "MovementHandlerAgentPlayerControls::largeDeltaAnimationFailed");
                } else if (name == "MovementTweenerAgentNodeFollower") {
                    const auto& agent = *static_cast<const RE::MovementTweenerAgentNodeFollower*>(whole);
                    registered(agent.registerInterface, name);
                    a_tally.isA(agent.nodeToFollow.get(), { "Ni", "BS" }, "MovementTweenerAgentNodeFollower::nodeToFollow");
                } else if (name == "MovementTweenerAgentFixedDelta") {
                    registered(static_cast<const RE::MovementTweenerAgentFixedDelta*>(whole)->registerInterface, name);
                } else if (name == "MovementTweenerAgentTargetPosAndVel") {
                    registered(static_cast<const RE::MovementTweenerAgentTargetPosAndVel*>(whole)->registerInterface, name);
                } else if (name == "MovementHandlerAgentAnimationDriven") {
                    const auto& agent = *static_cast<const RE::MovementHandlerAgentAnimationDriven*>(whole);
                    registered(agent.registerInterface, name);
                    const auto reference = agent.ref.get();
                    a_tally.that(!reference || reference.get() == &a_actor, "MovementHandlerAgentAnimationDriven::ref");
                }
            }
        }

        /**
         * The state of a running procedure and, through the branches, of those below it.
         */
        void procedure(Tally& a_tally, RE::IProcedureTreeExecState* a_state, const int a_depth = 0)
        {
            const auto name = className(a_state);
            if (!a_state || a_depth > 6) {
                return;
            }
            const auto location = [&](const void* a_location, const std::string_view a_member) {
                a_tally.isA(a_location, { "WorldLocation" }, a_member);
            };
            if (name == "BGSProcedureTreeSequenceExecState" || name == "BGSProcedureTreeRandomExecState" || name == "BGSProcedureTreeStackedExecState") {
                auto* child = static_cast<RE::BGSProcedureTreeOneChildExecState*>(a_state)->childState;
                a_tally.isA(child, { "ExecState" }, "BGSProcedureTreeOneChildExecState::childState");
                procedure(a_tally, child, a_depth + 1);
            } else if (name == "BGSProcedureTravelExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureTravelExecState*>(a_state);
                location(state.destination, "BGSProcedureTravelExecState::destination");
                a_tally.isA(state.request.get(), { "Pathing" }, "BGSProcedureTravelExecState::request");
                a_tally.isFlag(state.atDestination, "BGSProcedureTravelExecState::atDestination");
                a_tally.isFlag(state.triggeredLandingProcedure, "BGSProcedureTravelExecState::triggeredLandingProcedure");
            } else if (name == "BGSProcedureSandboxExecState") {
                auto& state = *static_cast<RE::BGSProcedureSandboxExecState*>(a_state);
                location(state.location, "BGSProcedureSandboxExecState::location");
                a_tally.isFlag(state.started, "BGSProcedureSandboxExecState::started");
                a_tally.isFlag(state.sceneFiller, "BGSProcedureSandboxExecState::sceneFiller");
                a_tally.isA(state.procedureExecState, { "ExecState" }, "BGSProcedureSandboxExecState::procedureExecState");
                procedure(a_tally, state.procedureExecState, a_depth + 1);
            } else if (name == "BGSProcedureWanderExecState") {
                location(static_cast<const RE::BGSProcedureWanderExecState*>(a_state)->location, "BGSProcedureWanderExecState::location");
            } else if (name == "BGSProcedureUseIdleMarkerExecState") {
                a_tally.isA(static_cast<const RE::BGSProcedureUseIdleMarkerExecState*>(a_state)->currentIdle, { "TESIdleForm" }, "BGSProcedureUseIdleMarkerExecState::currentIdle");
            } else if (name == "BGSProcedureSitSleepExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureSitSleepExecState*>(a_state);
                a_tally.isA(state.activateExecState, { "BGSProcedureActivateExecState" }, "BGSProcedureSitSleepExecState::activateExecState");
                a_tally.isFlag(state.sleep, "BGSProcedureSitSleepExecState::sleep");
            }
        }

        /**
         * The package an actor runs: the state its data keeps is the one the class's getter answers.
         */
        void package(Tally& a_tally, const RE::Actor& a_actor)
        {
            auto* data = a_actor.currentProcess ? a_actor.currentProcess->currentPackage.data : nullptr;
            if (className(data) != "CustomActorPackageData") {
                return;
            }
            auto* state = static_cast<RE::CustomActorPackageData*>(data)->procedureExecState;
            a_tally.that(state == data->GetProcedureExecState(), "CustomActorPackageData::procedureExecState");
            procedure(a_tally, state);
        }

        /**
         * An actor's animation graphs: the bone count against the character's skeleton, the graph's parts by class.
         */
        void graphs(Tally& a_tally, const RE::Actor& a_actor)
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!a_actor.GetAnimationGraphManagerImpl(manager) || !manager) {
                return;
            }
            for (const auto& graph : manager->graph) {
                if (!graph) {
                    continue;
                }
                const auto* setup = graph->character.setup.get();
                const auto* skeleton = setup ? setup->animationSkeleton.get() : nullptr;
                // the first pose counts them, and a far actor's has fewer
                if (skeleton && graph->numBones) {
                    a_tally.that(std::cmp_less_equal(graph->numBones, skeleton->bones.size()), "BShkbAnimationGraph::numBones", [&] {
                        return std::format("{}, the skeleton has {}", graph->numBones, skeleton->bones.size());
                    });
                }
                a_tally.isA(graph->behaviorGraph, { "hkbBehaviorGraph" }, "BShkbAnimationGraph::behaviorGraph");
                a_tally.that(!graph->projectName.empty(), "BShkbAnimationGraph::projectName");
                a_tally.isFlag(graph->update, "BShkbAnimationGraph::update");
                a_tally.isFlag(graph->generate, "BShkbAnimationGraph::generate");
                a_tally.isFlag(graph->footIKEnabled, "BShkbAnimationGraph::footIKEnabled");
                a_tally.isFlag(graph->queuedRelinkGlobalTransitions, "BShkbAnimationGraph::queuedRelinkGlobalTransitions");
            }
        }

        /**
         * The effects on an actor, by class.
         */
        void effects(Tally& a_tally, RE::Actor& a_actor)
        {
            auto* list = static_cast<RE::MagicTarget&>(a_actor).GetActiveEffectList();
            if (!list) {
                return;
            }
            for (const auto& pointer : list->data) {
                const auto* effect = pointer.get();
                const auto name = className(effect);
                if (name == "PeakValueModifierEffect") {
                    a_tally.isA(static_cast<const RE::PeakValueModifierEffect*>(effect)->next.get(), { "Effect" }, "PeakValueModifierEffect::next");
                } else if (name == "LightEffect") {
                    a_tally.isA(static_cast<const RE::LightEffect*>(effect)->pointLight.get(), { "Light" }, "LightEffect::pointLight");
                } else if (name == "ScriptEffect") {
                    a_tally.isA(static_cast<const RE::ScriptEffect*>(effect)->script, { "Script" }, "ScriptEffect::script");
                }
            }
        }

        struct Run
        {
            RE::ObjectRefHandle settler;
        };

        /**
         * Gives a settler of the probe's own three seconds to begin its package, then reads everyone.
         */
        Step everyone(Context& ctx)
        {
            constexpr std::uint32_t SETTLING = 200;
            auto& run = ctx.state<Run>();
            if (ctx.step() == 0) {
                run.settler = d_common::placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            if (ctx.step() < SETTLING) {
                return Step::next();
            }
            Tally tally;
            const auto actors = highActors();
            for (const auto& actor : actors) {
                knowledge(tally, *actor);
                movement(tally, *actor);
                package(tally, *actor);
                graphs(tally, *actor);
                effects(tally, *actor);
            }
            ctx.note("actors", std::to_string(actors.size()));
            d_common::removeSettler(ctx, run.settler);
            return tally.result(ctx);
        }
    }

    REBENCH_PROBE("R32", "layouts-actors", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 260,
            .description =
                "the actors in high process and a settler of the probe's own: knowledge, movement agents, the running package's procedures, animation graphs and effects, "
                "against the actor, its controller and its skeleton",
        },
        everyone);
}
