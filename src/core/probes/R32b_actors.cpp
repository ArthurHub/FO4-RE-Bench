// Round 32 (R32), second batch, actors: the movement arbiters and all their agents, the messages between them, what the watchers
// know of others, and a gunfight of the probe's own for the combat paths, searches, threats and covers.

#include <algorithm>
#include <numbers>
#include <set>

#include "RE/Bethesda/ActorKnowledge.h"
#include "RE/Bethesda/BSPathing.h"
#include "RE/Bethesda/CombatController.h"
#include "RE/Bethesda/CombatGroup.h"
#include "RE/Bethesda/CombatObject.h"
#include "RE/Bethesda/DetectionState.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/MovementAgent.h"
#include "RE/Bethesda/MovementAgentActorAvoider.h"
#include "RE/Bethesda/MovementAgentActorState.h"
#include "RE/Bethesda/MovementAgentPathFollowerFlight.h"
#include "RE/Bethesda/MovementAgentPathFollowerStandard.h"
#include "RE/Bethesda/MovementAgentPathFollowerVirtual.h"
#include "RE/Bethesda/MovementArbiter.h"
#include "RE/Bethesda/MovementController.h"
#include "RE/Bethesda/MovementPlannerArbiter.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32b_actors
{
    namespace
    {
        using namespace r32_common;

        bool isAmount(const float a_value)
        {
            return std::isfinite(a_value) && a_value >= 0.0F;
        }

        bool isPoint(const RE::NiPoint3& a_point)
        {
            return std::isfinite(a_point.x) && std::isfinite(a_point.y) && std::isfinite(a_point.z);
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
         * One actor's movement, for the checks below: the controller as its agents and arbiters keep it.
         */
        struct Mover
        {
            Tally& tally;
            const RE::Actor& actor;
            const RE::IMovementControllerRegisterInterface* self;
            std::set<const void*> seen;

            void registered(const RE::IMovementControllerRegisterInterface* a_with, const std::string& a_class) const
            {
                tally.that(a_with == self, a_class + "::registerInterface", [&] {
                    return std::format("{:p}, the controller is {:p}", static_cast<const void*>(a_with), static_cast<const void*>(self));
                });
            }

            void path(const RE::BSTSmartPointer<RE::BSPathingRequest>& a_request, const RE::BSTSmartPointer<RE::BSPathingSolution>& a_path, const std::string& a_class) const
            {
                tally.isA(a_request.get(), { "PathingRequest" }, a_class + "::request");
                if (const auto* solution = a_path.get()) {
                    tally.that(isAmount(solution->goalRadius) && solution->currentPathingNodes.size() < 10000, a_class + "::path", [&] {
                        return std::format("goal radius {}, {} nodes", solution->goalRadius, solution->currentPathingNodes.size());
                    });
                }
            }
        };

        void pathAgent(const Mover& a_mover, const void* a_agent, const std::string& a_class)
        {
            auto& tally = a_mover.tally;
            if (a_class == "MovementAgentPathFollowerStandard") {
                const auto& own = *static_cast<const RE::MovementAgentPathFollowerStandard*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                a_mover.path(own.request, own.path, a_class);
                tally.isFlag(own.nextActionNormalized, a_class + "::nextActionNormalized");
                tally.that(isPoint(own.lastPointOnPath), a_class + "::lastPointOnPath");
            } else if (a_class == "MovementAgentPathFollowerVirtual") {
                const auto& own = *static_cast<const RE::MovementAgentPathFollowerVirtual*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                a_mover.path(own.request, own.path, a_class);
            } else if (a_class == "MovementAgentPathFollowerFlight") {
                const auto& own = *static_cast<const RE::MovementAgentPathFollowerFlight*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                a_mover.path(own.request, own.path, a_class);
            } else if (a_class == "MovementAgentActorAvoider") {
                const auto& own = *static_cast<const RE::MovementAgentActorAvoider*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                tally.isA(own.request.get(), { "PathingRequest" }, a_class + "::request");
            } else if (a_class == "MovementAgentActorState") {
                a_mover.registered(static_cast<const RE::MovementAgentActorState*>(a_agent)->registerInterface, a_class);
            } else if (a_class == "MovementPathManagerAgentAvoidBox") {
                const auto& own = *static_cast<const RE::MovementPathManagerAgentAvoidBox*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                tally.isFlag(own.canOpenDoors, a_class + "::canOpenDoors");
                tally.that(std::isfinite(own.normalizedDeceleration), a_class + "::normalizedDeceleration");
            } else if (a_class == "MovementPathManagerAgentStaticAvoider") {
                const auto& own = *static_cast<const RE::MovementPathManagerAgentStaticAvoider*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                tally.isA(own.request.get(), { "PathingRequest" }, a_class + "::request");
                tally.that(isAmount(own.errorDistanceThreshold) && isAmount(own.errorTimeThreshold), a_class + "::errorDistanceThreshold", [&] {
                    return std::format("{}, time {}", own.errorDistanceThreshold, own.errorTimeThreshold);
                });
            } else if (a_class == "MovementPathManagerAgentLoadedAreaMonitor") {
                const auto& own = *static_cast<const RE::MovementPathManagerAgentLoadedAreaMonitor*>(a_agent);
                a_mover.path(own.request, own.path, a_class);
            }
        }

        void handlerAgent(const Mover& a_mover, const void* a_agent, const std::string& a_class)
        {
            auto& tally = a_mover.tally;
            if (a_class == "MovementHandlerAgentStandard") {
                const auto& own = *static_cast<const RE::MovementHandlerAgentStandard*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                tally.isFlag(own.useRequestedMovement, a_class + "::useRequestedMovement");
                tally.that(isPoint(own.lastPositionDelta) && isPoint(own.lastRotationDelta), a_class + "::lastPositionDelta");
            } else if (a_class == "MovementHandlerAgentStorePlannerOutput") {
                const auto& own = *static_cast<const RE::MovementHandlerAgentStorePlannerOutput*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                tally.that(isPoint(own.movementAngle) && std::isfinite(own.movementSpeed) && isPoint(own.angle), a_class + "::movementSpeed");
            } else if (a_class == "MovementHandlerAgentStairsHelper") {
                a_mover.registered(static_cast<const RE::MovementHandlerAgentStairsHelper*>(a_agent)->registerInterface, a_class);
            } else if (a_class == "MovementHandlerAgentSprintActionTrigger") {
                const auto& own = *static_cast<const RE::MovementHandlerAgentSprintActionTrigger*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                tally.that(own.actor.get().get() == &a_mover.actor, a_class + "::actor");
                tally.isFlag(own.wantSprinting, a_class + "::wantSprinting");
                tally.isFlag(own.crippled, a_class + "::crippled");
            } else if (a_class == "MovementHandlerAgentGraphDrivenAnimationDriven") {
                const auto& own = *static_cast<const RE::MovementHandlerAgentGraphDrivenAnimationDriven*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                const auto reference = own.ref.get();
                tally.that(!reference || reference.get() == &a_mover.actor, a_class + "::ref");
            } else if (a_class == "MovementHandlerAgentDirectControl") {
                const auto& own = *static_cast<const RE::MovementHandlerAgentDirectControl*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                tally.that(isPoint(own.direction) && std::isfinite(own.speedMult), a_class + "::direction");
            } else if (a_class == "MovementPlannerAgentNavmeshBounds") {
                const auto& own = *static_cast<const RE::MovementPlannerAgentNavmeshBounds*>(a_agent);
                a_mover.registered(own.registerInterface, a_class);
                tally.that(isAmount(own.normalizedPathSpeed), a_class + "::normalizedPathSpeed");
            } else if (a_class == "MovementPlannerAgentWarp") {
                const auto& own = *static_cast<const RE::MovementPlannerAgentWarp*>(a_agent);
                tally.isFlag(own.forceWarpBehavior, a_class + "::forceWarpBehavior");
                tally.isFlag(own.disableWarping, a_class + "::disableWarping");
            }
        }

        /**
         * One of the controller's parts, by its class: an arbiter with the agents it asks, or an agent. Each is judged once.
         */
        void part(Mover& a_mover, const void* a_part)
        {
            const auto name = a_part ? className(a_part) : std::string();
            if (!name.starts_with("Movement")) {
                return;
            }
            const auto* whole = wholeOf(a_part);
            if (!a_mover.seen.insert(whole).second) {
                return;
            }
            auto& tally = a_mover.tally;
            const auto agents = [&](const auto& a_agents) {
                for (const auto* agent : a_agents) {
                    tally.isA(agent, { "Agent" }, name + "::agents", false);
                    part(a_mover, agent);
                }
            };
            if (name == "MovementPlannerArbiter") {
                const auto& own = *static_cast<const RE::MovementPlannerArbiter*>(whole);
                a_mover.registered(own.registerInterface, name);
                tally.isFlag(own.initialized, name + "::initialized");
                tally.that(isAmount(own.timeSinceUnblockedTranslation), name + "::timeSinceUnblockedTranslation");
                agents(own.agents);
            } else if (name == "MovementHandlerArbiter") {
                const auto& own = *static_cast<const RE::MovementHandlerArbiter*>(whole);
                a_mover.registered(own.registerInterface, name);
                tally.that(std::isfinite(own.speed) && isAmount(own.timeDelta) && own.timeDelta < 10.0F, name + "::timeDelta", [&] {
                    return std::format("{}, speed {}", own.timeDelta, own.speed);
                });
                agents(own.agents);
            } else if (name == "MovementTweenerArbiter") {
                const auto& own = *static_cast<const RE::MovementTweenerArbiter*>(whole);
                a_mover.registered(own.registerInterface, name);
                tally.that(isPoint(own.accumulatedTranslation) && isPoint(own.accumulatedRotation), name + "::accumulatedTranslation");
                agents(own.agents);
            } else if (name == "MovementPathManagerArbiter") {
                const auto& own = *static_cast<const RE::MovementPathManagerArbiter*>(whole);
                a_mover.registered(own.registerInterface, name);
                a_mover.path(own.request, own.path, name);
                tally.that(own.state <= 1, name + "::state", [&] {
                    return std::to_string(own.state);
                });
                agents(own.agents);
            } else if (name == "MovementPostUpdateArbiter") {
                const auto& own = *static_cast<const RE::MovementPostUpdateArbiter*>(whole);
                a_mover.registered(own.registerInterface, name);
                tally.isFlag(own.lastDeltaRequestedStored, name + "::lastDeltaRequestedStored");
                tally.that(isAmount(own.lastFrameDelta) && own.lastFrameDelta < 10.0F, name + "::lastFrameDelta", [&] {
                    return std::to_string(own.lastFrameDelta);
                });
            } else {
                pathAgent(a_mover, whole, name);
                handlerAgent(a_mover, whole, name);
            }
        }

        /**
         * The messages waiting for an actor's controller.
         */
        void messages(Tally& a_tally, RE::MovementControllerNPC& a_controller)
        {
            const RE::BSAutoLock guard(a_controller.messagesLock);
            for (const auto& pointer : a_controller.messages) {
                const auto* message = pointer.get();
                const auto name = className(message);
                if (name == "MovementMessageNewPath" || name == "MovementMessagePathComplete" || name == "MovementMessagePathFailed" || name == "MovementMessagePathCleared") {
                    a_tally.isA(static_cast<const RE::MovementMessagePathEvent*>(message)->request.get(), { "PathingRequest" }, "MovementMessagePathEvent::request");
                } else if (name == "MovementMessageActorCollision") {
                    const auto other = static_cast<const RE::MovementMessageActorCollision*>(message)->otherActor.get();
                    a_tally.that(!other || other->As<RE::Actor>(), "MovementMessageActorCollision::otherActor");
                }
            }
        }

        void movement(Tally& a_tally, const RE::Actor& a_actor)
        {
            auto* controller = a_actor.movementController.get();
            if (!controller) {
                return;
            }
            messages(a_tally, *controller);
            Mover mover{ .tally = a_tally, .actor = a_actor, .self = controller, .seen = {} };
            const RE::BSAutoReadLock guard(controller->interfaceLock);
            for (const auto& entry : controller->interfaces) {
                part(mover, entry.second);
            }
        }

        /**
         * What an actor's detection says of others: a value in the engine's range, and a last seen place that is where the
         * target is or has been: finite, and its own when it was just seen.
         */
        void detection(Tally& a_tally, const RE::Actor& a_actor)
        {
            auto* high = a_actor.currentProcess ? a_actor.currentProcess->high : nullptr;
            if (!high) {
                return;
            }
            const RE::BSAutoReadLock guard(high->knowledgeLock);
            for (const auto& entry : high->knowledgeArray) {
                const auto* known = entry.second.get();
                const auto* state = known ? known->detectionState.get() : nullptr;
                if (!state) {
                    continue;
                }
                a_tally.that(state->detectionValue >= -1000 && state->detectionValue <= 1000, "DetectionState::detectionValue", [&] {
                    return std::to_string(state->detectionValue);
                });
                a_tally.that(isPoint(state->lastSeenLocation) && isPoint(state->lastVisibleLocation), "DetectionState::lastSeenLocation");
                a_tally.that(isPoint(state->lastDetectedLocation) && isPoint(state->detectedEventLocation), "DetectionState::lastDetectedLocation");
            }
        }

        struct Walk
        {
            RE::ObjectRefHandle settler;
            Tally tally;
        };

        /**
         * A settler of the probe's own walks about; every few frames everyone's movement is read.
         */
        Step movers(Context& ctx)
        {
            constexpr std::uint32_t WALKING = 400;
            constexpr std::uint32_t EVERY = 5;
            auto& run = ctx.state<Walk>();
            if (ctx.step() == 0) {
                run.settler = d_common::placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            if (ctx.step() % EVERY == 0) {
                for (const auto& actor : highActors()) {
                    movement(run.tally, *actor);
                    detection(run.tally, *actor);
                }
            }
            if (ctx.step() < WALKING) {
                return Step::next();
            }
            d_common::removeSettler(ctx, run.settler);
            return run.tally.result(ctx);
        }

        struct Gunfight
        {
            RE::ObjectRefHandle shooter;
            RE::ObjectRefHandle settler;
            bool armed = false;
            bool wasGod = false;
            std::uint32_t started = 0;
            Tally tally;
            std::map<std::string, std::uint32_t> kinds;
        };

        constexpr RE::TESFormID PISTOL = 0x4822;

        /**
         * That a handle holds one of the two that fight, the player, or nothing.
         */
        void isFighter(Gunfight& a_run, const RE::ActorHandle& a_handle, const std::string_view a_member)
        {
            const auto actor = a_handle.get();
            a_run.tally.that(!actor || actor->As<RE::Actor>(), a_member, [&] {
                return className(actor.get());
            });
        }

        void combatPath(Gunfight& a_run, const RE::CombatPath& a_path, const RE::Actor& a_actor, const std::string& a_class)
        {
            auto& tally = a_run.tally;
            const auto actor = a_path.actor.get();
            tally.that(!actor || actor.get() == &a_actor, "CombatPath::actor", [&] {
                return className(actor.get());
            });
            std::uint32_t count = 0;
            for (const auto* one = a_path.pathController.get(); one && count < 20; one = one->nextController.get(), ++count) {
                const auto name = className(one);
                ++a_run.kinds[name];
                tally.isA(one, { "PathController" }, "CombatPath::pathController");
                if (name == "CombatApproachTargetPathController") {
                    const auto& own = *static_cast<const RE::CombatApproachTargetPathController*>(one);
                    isFighter(a_run, own.target, "CombatApproachTargetPathController::target");
                    tally.that(isAmount(own.distanceMin) && isAmount(own.distanceMax), "CombatApproachTargetPathController::distanceMin", [&] {
                        return std::format("{} to {}", own.distanceMin, own.distanceMax);
                    });
                }
            }
            if (a_class == "CombatCoveredPath") {
                const auto& own = static_cast<const RE::CombatCoveredPath&>(a_path);
                tally.isA(own.coveredPath.get(), { "CombatPath", "Path" }, "CombatCoveredPath::coveredPath");
                tally.isA(own.coverLocation.get(), { "CombatCoverLocation" }, "CombatCoveredPath::coverLocation");
                tally.isA(own.coverSearchResult.get(), { "CombatCoverSearchResult" }, "CombatCoveredPath::coverSearchResult");
                tally.isA(own.aimController.get(), { "AimController" }, "CombatCoveredPath::aimController");
                tally.isA(own.suppressiveFireBehavior.get(), { "CombatSuppressiveFireBehavior" }, "CombatCoveredPath::suppressiveFireBehavior");
            }
        }

        /**
         * One object the fight made, by its class.
         */
        void combatObject(Gunfight& a_run, const RE::CombatObject* a_object, const RE::Actor& a_actor)
        {
            auto& tally = a_run.tally;
            const auto name = className(a_object);
            ++a_run.kinds[name];
            if (name == "CombatPath" || name == "CombatCoveredPath" || name == "CombatAnimatedPath") {
                combatPath(a_run, *static_cast<const RE::CombatPath*>(a_object), a_actor, name);
            } else if (name == "CombatCoverSearch") {
                const auto& own = *static_cast<const RE::CombatCoverSearch*>(a_object);
                tally.isA(own.aimController.get(), { "AimController" }, "CombatCoverSearch::aimController");
                tally.isA(own.coverSearchResult, { "CombatCoverSearchResult" }, "CombatCoverSearch::coverSearchResult");
            } else if (name == "CombatCoverSearchResult") {
                const auto& own = *static_cast<const RE::CombatCoverSearchResult*>(a_object);
                tally.isA(own.coverSearch.get(), { "CombatCoverSearch" }, "CombatCoverSearchResult::coverSearch");
                tally.isA(own.coverLocation.get(), { "CombatCoverLocation" }, "CombatCoverSearchResult::coverLocation");
            } else if (name == "CombatCoverLocation") {
                const auto& own = *static_cast<const RE::CombatCoverLocation*>(a_object);
                isFighter(a_run, own.actor, "CombatCoverLocation::actor");
                tally.that(isPoint(own.coverLocation) && isPoint(own.attackLocation) && own.minHeight <= own.maxHeight, "CombatCoverLocation::coverLocation");
            } else if (name == "CombatThreat") {
                const auto& own = *static_cast<const RE::CombatThreat*>(a_object);
                const auto reference = own.threatRef.get();
                tally.that(!reference || reference->GetFormID() == own.threatID, "CombatThreat::threatID", [&] {
                    return std::format("{:08X}, the reference is {:08X}", own.threatID, reference->GetFormID());
                });
                tally.that(isAmount(own.radius) && isAmount(own.damage), "CombatThreat::radius");
            } else if (name == "CombatPositionTracker") {
                isFighter(a_run, static_cast<const RE::CombatPositionTracker*>(a_object)->actor, "CombatPositionTracker::actor");
            } else if (name == "CombatPathingTweener") {
                isFighter(a_run, static_cast<const RE::CombatPathingTweener*>(a_object)->actor, "CombatPathingTweener::actor");
            } else if (name == "CombatTargetLocation") {
                isFighter(a_run, static_cast<const RE::CombatTargetLocation*>(a_object)->owner, "CombatTargetLocation::owner");
            } else if (name == "CombatTargetLocationSearch") {
                const auto& own = *static_cast<const RE::CombatTargetLocationSearch*>(a_object);
                isFighter(a_run, own.actor, "CombatTargetLocationSearch::actor");
                isFighter(a_run, own.target, "CombatTargetLocationSearch::target");
                tally.isA(own.searchResult, { "CombatTargetLocationSearchResult" }, "CombatTargetLocationSearch::searchResult");
            }
        }

        /**
         * One frame of the fight: the shooter's objects, areas, target selectors and aim.
         */
        void fightFrame(Gunfight& a_run, RE::Actor& a_actor)
        {
            auto& tally = a_run.tally;
            auto& controller = *a_actor.combatController;
            for (const auto& object : controller.combatObjects) {
                combatObject(a_run, object.get(), a_actor);
            }
            for (const auto& threat : controller.state->anticipatedThreats) {
                combatObject(a_run, threat.get(), a_actor);
            }
            for (const auto* selector : controller.targetSelectors) {
                const auto name = className(selector);
                tally.isA(selector, { "CombatTargetSelector" }, "CombatController::targetSelectors");
                ++a_run.kinds[name];
                if (name == "CombatTargetSelectorStandard") {
                    const auto& timer = static_cast<const RE::CombatTargetSelectorStandard*>(selector)->updateTimer;
                    tally.that(std::isfinite(timer.startTime) && std::isfinite(timer.targetTime), "CombatTargetSelectorStandard::updateTimer");
                }
            }
            for (const auto* area : controller.combatAreas) {
                const auto name = className(area);
                ++a_run.kinds[name];
                if (name == "CombatAreaStandard") {
                    tally.that(isAmount(static_cast<const RE::CombatAreaStandard*>(area)->baseRadius), "CombatAreaStandard::baseRadius");
                }
            }
            const RE::BSAutoLock lock(controller.aimLock);
            for (const auto* base : controller.aimControllers) {
                const auto name = className(base);
                ++a_run.kinds[name];
                if (name == "CombatProjectileAimController") {
                    const auto& aim = *static_cast<const RE::CombatProjectileAimController*>(base);
                    tally.isA(aim.projectile, { "BGSProjectile" }, "CombatProjectileAimController::projectile");
                    tally.isA(aim.fireNode.get(), { "Ni", "BS" }, "CombatProjectileAimController::fireNode");
                    tally.that(isAmount(aim.projectileSpeed) && isAmount(aim.projectileRadius) && isAmount(aim.projectileDelay),
                        "CombatProjectileAimController::projectileSpeed",
                        [&] {
                            return std::format("{}, radius {}, delay {}", aim.projectileSpeed, aim.projectileRadius, aim.projectileDelay);
                        });
                } else if (name == "CombatMeleeAimController") {
                    tally.that(isAmount(static_cast<const RE::CombatMeleeAimController*>(base)->minDistance), "CombatMeleeAimController::minDistance");
                }
            }
        }

        Step end(Context& ctx, Gunfight& a_run, Step a_step)
        {
            RE::PlayerCharacter::SetGodMode(a_run.wasGod);
            for (auto* handle : { &a_run.shooter, &a_run.settler }) {
                if (const auto reference = *handle ? handle->get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    if (auto* actor = reference->As<RE::Actor>()) {
                        actor->StopCombat();
                    }
                }
                d_common::removeSettler(ctx, *handle);
            }
            for (const auto& [name, count] : a_run.kinds) {
                ctx.note("met " + name, std::to_string(count));
            }
            return a_step;
        }

        /**
         * A second settler gets a pistol and fights the first; the player can't be hurt meanwhile.
         */
        Step gunfight(Context& ctx)
        {
            constexpr std::uint32_t GIVEN_UP = 1200;
            constexpr std::uint32_t AGAIN = 90;
            constexpr std::uint32_t FIGHTING = 600;
            auto& run = ctx.state<Gunfight>();
            if (ctx.step() == 0) {
                run.wasGod = RE::PlayerCharacter::GetSingleton()->IsGodMode();
                RE::PlayerCharacter::SetGodMode(true);
                run.shooter = d_common::placeSettler(ctx);
                run.settler = d_common::placeSettler(ctx);
                return run.shooter && run.settler ? Step::next() : end(ctx, run, Step::fail("the two settlers weren't placed"));
            }
            const auto first = run.shooter.get();
            const auto second = run.settler.get();
            auto* shooter = first ? first->As<RE::Actor>() : nullptr;
            auto* target = second ? second->As<RE::Actor>() : nullptr;
            if (!shooter || !target || shooter->IsDead(true) || target->IsDead(true)) {
                return end(ctx, run, run.started ? run.tally.result(ctx) : Step::fail("a settler is gone or dead before the fight"));
            }
            if (!shooter->Get3D() || !target->Get3D() || !shooter->currentProcess || !shooter->currentProcess->middleHigh) {
                return ctx.step() < GIVEN_UP ? Step::next() : end(ctx, run, Step::fail("the settlers never loaded"));
            }
            if (!run.armed) {
                auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                if (!gun) {
                    return end(ctx, run, Step::fail("there is no 10mm pistol"));
                }
                shooter->AddObjectToContainer(gun, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                run.armed = true;
                return Step::next();
            }
            auto* controller = shooter->combatController;
            if (!controller || !controller->state || !controller->startedCombat) {
                if (ctx.step() % AGAIN == 0) {
                    shooter->ForceDetect(target, true, 30.0F);
                    shooter->StartCombat(target);
                }
                return ctx.step() < GIVEN_UP ? Step::next() : end(ctx, run, Step::fail("the settler never got into the fight"));
            }
            if (run.started == 0) {
                run.started = ctx.step();
            }
            fightFrame(run, *shooter);
            return ctx.step() - run.started < FIGHTING ? Step::next() : end(ctx, run, run.tally.result(ctx));
        }
    }

    REBENCH_PROBE("R32", "layouts-movement", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 450,
            .description = "the movement arbiters and their agents of everyone in high process, for some seconds: each knows its controller, its paths and requests are ones; what "
                           "the watchers know of others",
        },
        movers);

    REBENCH_PROBE("R32", "layouts-gunfight", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 1900,
            .description =
                "a settler with a pistol fights another, both the probe's own: the combat paths, covers, searches, threats, aim and target selectors by their owners and classes",
        },
        gunfight);
}
