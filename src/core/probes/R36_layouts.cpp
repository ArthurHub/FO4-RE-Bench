// Round 36 (R36), layouts of what only a staged scene has: the procedures that the people of a town run, with the places they
// are about, and what the fighters of a gunfight have beside their target. plans/scenes.txt sets the scenes up; without one
// the two probes judge whoever is there.

#include <cmath>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>

#include "RE/Bethesda/BGSTypedItem.h"
#include "RE/Bethesda/BSLock.h"
#include "RE/Bethesda/CombatController.h"
#include "RE/Bethesda/CombatObject.h"
#include "RE/Bethesda/HighProcessData.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r36_layouts
{
    namespace
    {
        using namespace r32_common;

        // people change what they do, so both probes look again and again
        constexpr std::uint32_t WATCHING_FRAMES = 1200;
        constexpr std::uint32_t LOOK_FRAMES = 30;

        /**
         * What a run has seen: the comparisons, and how often it met each class.
         */
        struct Run
        {
            Tally tally;
            std::map<std::string, std::uint32_t> met;
        };

        using Flags = std::initializer_list<std::pair<const bool*, std::string_view>>;
        using Numbers = std::initializer_list<std::pair<float, std::string_view>>;

        /**
         * Looks at every actor in high process each half second, then answers with the comparisons. The notes have the classes
         * it met: a class that isn't there had none of its members judged.
         */
        Step watch(Context& ctx, void (*a_look)(Run&, RE::Actor&))
        {
            auto& run = ctx.state<Run>();
            if (ctx.frame() < WATCHING_FRAMES) {
                if (ctx.frame() % LOOK_FRAMES == 0) {
                    for (const auto& actor : highActors()) {
                        a_look(run, *actor);
                    }
                }
                return Step::next();
            }
            for (const auto& [name, count] : run.met) {
                ctx.note("met " + name, std::to_string(count));
            }
            return run.tally.result(ctx);
        }

        // what a member's note begins with when only its range was looked at, which doesn't prove its place in the class
        constexpr std::string_view WEAK = "range only: ";

        /**
         * That each flag's byte is 0 or 1.
         */
        void areFlags(Tally& a_tally, const std::string& a_class, const Flags a_flags)
        {
            for (const auto& [flag, name] : a_flags) {
                a_tally.isFlag(*flag, std::format("{}{}::{}", WEAK, a_class, name));
            }
        }

        /**
         * That numbers are finite and no larger than a distance or a time in the game can be.
         */
        void areNumbers(Tally& a_tally, const std::string& a_class, const Numbers a_numbers)
        {
            constexpr float LARGEST = 1.0e9F;
            for (const auto& [number, name] : a_numbers) {
                a_tally.that(std::isfinite(number) && std::abs(number) <= LARGEST, std::format("{}{}::{}", WEAK, a_class, name), [value = number] {
                    return std::to_string(value);
                });
            }
        }

        // ------------------------------------------------------------------------------------------------- the procedures

        /**
         * Calls a virtual that takes no arguments and whose result type the header doesn't have.
         */
        template <class Result>
        Result ask(const RE::IAIWorldLocation& a_location, const std::size_t a_slot)
        {
            using Function = Result (*)(const RE::IAIWorldLocation*);
            return (*reinterpret_cast<Function* const*>(&a_location))[a_slot](&a_location);
        }

        /**
         * A place that a procedure is about: its members against what its virtuals answer for the cell, the worldspace, the
         * radius and the heading.
         */
        void place(Run& a_run, const RE::IAIWorldLocation* a_location, const std::string& a_member)
        {
            constexpr std::size_t ORIENTATION = 0x06;
            constexpr std::size_t PARENT_CELL = 0x08;
            constexpr std::size_t WORLD_SPACE = 0x09;
            constexpr std::size_t RADIUS = 0x0B;
            auto& tally = a_run.tally;
            tally.isA(a_location, { "WorldLocation" }, a_member);
            const auto name = className(a_location);
            if (!a_location || !name.contains("WorldLocation")) {
                return;
            }
            ++a_run.met[name];
            const auto isAnswer = [&](const bool a_holds, const std::string_view a_name) {
                tally.that(a_holds, std::format("{}::{}", name, a_name), [] {
                    return std::string("not what its virtual answers");
                });
            };
            const auto isPoint = [&](const RE::NiPoint3& a_point) {
                areNumbers(tally, name, { { a_point.x, "point" }, { a_point.y, "point" }, { a_point.z, "point" } });
            };
            if (name == "BGSAIWorldLocationInteriorCell") {
                const auto& location = *static_cast<const RE::BGSAIWorldLocationInteriorCell*>(a_location);
                tally.isA(location.cell, { "TESObjectCELL" }, "BGSAIWorldLocationInteriorCell::cell");
                isAnswer(location.cell == ask<const void*>(location, PARENT_CELL), "cell");
                isPoint(location.point);
            } else if (name == "BGSAIWorldLocationPointRadius") {
                const auto& location = *static_cast<const RE::BGSAIWorldLocationPointRadius*>(a_location);
                tally.isA(location.parentCell, { "TESObjectCELL" }, "BGSAIWorldLocationPointRadius::parentCell");
                tally.isA(location.worldSpace, { "TESWorldSpace" }, "BGSAIWorldLocationPointRadius::worldSpace");
                isAnswer(location.parentCell == ask<const void*>(location, PARENT_CELL), "parentCell");
                isAnswer(location.worldSpace == ask<const void*>(location, WORLD_SPACE), "worldSpace");
                isAnswer(common::fEqual(location.radius, ask<float>(location, RADIUS)), "radius");
                isAnswer(common::fEqual(location.orientation, ask<float>(location, ORIENTATION)), "orientation");
                isPoint(location.point);
                areFlags(tally, name, { { &location.shouldOrient, "shouldOrient" }, { &location.preferSoftPathing, "preferSoftPathing" } });
            } else if (name == "BGSAIWorldLocationRefRadius") {
                const auto& location = *static_cast<const RE::BGSAIWorldLocationRefRadius*>(a_location);
                if (const auto reference = location.ref.get()) {
                    isAnswer(common::fEqual(reference->data.angle.z, ask<float>(location, ORIENTATION)), "ref");
                }
                isAnswer(common::fEqual(location.radius, ask<float>(location, RADIUS)), "radius");
                areNumbers(tally, name, { { location.height, "height" }, { location.angleTolerance, "angleTolerance" } });
                areFlags(tally, name, { { &location.preferSoftPathing, "preferSoftPathing" } });
            } else if (name == "BGSAIWorldLocationPrimitive") {
                const auto& location = *static_cast<const RE::BGSAIWorldLocationPrimitive*>(a_location);
                tally.isA(location.primitive, { "BGSPrimitive" }, "BGSAIWorldLocationPrimitive::primitive");
                isPoint(location.point);
                areFlags(tally, name, { { &location.resolved, "resolved" } });
            }
        }

        /**
         * One running procedure and the actor that runs it, with the checks its members have in common. The names it notes
         * begin with the state's own class.
         */
        struct Running
        {
            Run& run;
            RE::Actor& actor;
            std::string name;
            int depth;

            [[nodiscard]] std::string of(const std::string_view a_member) const
            {
                return std::format("{}::{}", name, a_member);
            }

            void at(const RE::IAIWorldLocation* a_location, const std::string_view a_member) const
            {
                place(run, a_location, of(a_member));
            }

            /**
             * A counted path request.
             */
            void path(const auto& a_request, const std::string_view a_member) const
            {
                run.tally.isA(a_request.get(), { "Pathing" }, of(a_member));
            }

            /**
             * A counted object of a class without virtuals, a path's message queue or its solution: it can only show a count that someone
             * holds it by.
             */
            void counted(const void* a_object, const std::string_view a_member) const
            {
                constexpr std::uint32_t MOST_OWNERS = 1000;
                const auto count = a_object ? *static_cast<const std::uint32_t*>(a_object) : 1;
                run.tally.that(count > 0 && count <= MOST_OWNERS, std::format("{}{}", WEAK, of(a_member)), [&] {
                    return std::format("held {} times", count);
                });
            }

            void object(const void* a_object, const std::string_view a_member) const
            {
                run.tally.isA(a_object, { "TES", "BGS", "Item" }, of(a_member));
            }

            /**
             * A handle that has to be the actor's own, or nobody's.
             */
            void self(const auto& a_handle, const std::string_view a_member) const
            {
                const auto reference = a_handle.get();
                run.tally.that(!reference || static_cast<const RE::TESObjectREFR*>(reference.get()) == &actor, of(a_member), [&] {
                    return std::format("a {}, not the actor", className(reference.get()));
                });
            }

            void flags(const Flags a_flags) const
            {
                areFlags(run.tally, name, a_flags);
            }

            void numbers(const Numbers a_numbers) const
            {
                areNumbers(run.tally, name, a_numbers);
            }

            void below(RE::IProcedureTreeExecState* a_state, std::string_view a_class, std::string_view a_member) const;
        };

        /**
         * The states that hold others: a tree's branches.
         */
        bool branch(const Running& a_it, RE::IProcedureTreeExecState* a_state)
        {
            auto& tally = a_it.run.tally;
            if (a_it.name == "BGSProcedureTreeSequenceExecState" || a_it.name == "BGSProcedureTreeRandomExecState" || a_it.name == "BGSProcedureTreeStackedExecState") {
                if (a_it.name == "BGSProcedureTreeRandomExecState") {
                    const auto& state = *static_cast<const RE::BGSProcedureTreeRandomExecState*>(a_state);
                    tally.that(state.permutationArrayIndex <= state.permutationArray.size(), a_it.of("permutationArrayIndex"), [&] {
                        return std::format("{} of {}", state.permutationArrayIndex, state.permutationArray.size());
                    });
                    for (const auto child : state.permutationArray) {
                        tally.that(child < state.permutationArray.size(), a_it.of("permutationArray"));
                    }
                }
                a_it.below(static_cast<RE::BGSProcedureTreeOneChildExecState*>(a_state)->childState, "ExecState", "childState");
                return true;
            }
            if (a_it.name == "BGSProcedureTreeSimultaneousExecState") {
                // an entry is the tree's item and the state it runs in
                struct Child
                {
                    const void* item;
                    RE::IProcedureTreeExecState* state;
                };

                const auto& state = *static_cast<const RE::BGSProcedureTreeSimultaneousExecState*>(a_state);
                const bool isArray = state.childCount <= state.childCapacity && state.childCapacity < 1000 && (state.childCount == 0 || state.children);
                tally.that(isArray, a_it.of("childCount"), [&] {
                    return std::format("{} of {}", state.childCount, state.childCapacity);
                });
                for (std::uint32_t i = 0; isArray && i < state.childCount; ++i) {
                    a_it.below(static_cast<const Child*>(state.children)[i].state, "ExecState", "children");
                }
                return true;
            }
            return false;
        }

        /**
         * The states of a way somewhere: to a place, beside a leader, away from someone.
         */
        bool way(const Running& a_it, RE::IProcedureTreeExecState* a_state)
        {
            if (a_it.name == "BGSProcedureTravelExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureTravelExecState*>(a_state);
                a_it.at(state.destination, "destination");
                a_it.path(state.request, "request");
                a_it.flags({ { &state.newPackage, "newPackage" }, { &state.doneClothesChange, "doneClothesChange" }, { &state.preferPreferredPath, "preferPreferredPath" } });
                a_it.flags({ { &state.forceSoftRadius, "forceSoftRadius" }, { &state.forceHardRadius, "forceHardRadius" }, { &state.ignoreHeading, "ignoreHeading" } });
                a_it.flags({ { &state.searchForLandingSite, "searchForLandingSite" }, { &state.allowWarpingInDialogue, "allowWarpingInDialogue" } });
            } else if (a_it.name == "BGSProcedureWanderExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureWanderExecState*>(a_state);
                a_it.at(state.location, "location");
                a_it.path(state.pathRequest, "pathRequest");
                a_it.numbers({ { state.minDistance, "minDistance" } });
                a_it.flags({ { &state.preferredOnly, "preferredOnly" } });
            } else if (a_it.name == "BGSProcedurePatrolExecState") {
                const auto& state = *static_cast<const RE::BGSProcedurePatrolExecState*>(a_state);
                a_it.run.tally.isA(state.patrolData, { "PatrolActorPackageData" }, a_it.of("patrolData"));
                a_it.path(state.pathRequest, "pathRequest");
                a_it.path(state.queuedRequest, "queuedRequest");
                a_it.counted(state.nextPath.get(), "nextPath");
                a_it.counted(state.buildingNextPathQueue.get(), "buildingNextPathQueue");
                a_it.numbers({ { state.standardPatrolPointRadius, "standardPatrolPointRadius" } });
                a_it.flags({ { &state.pathThroughReference, "pathThroughReference" }, { &state.atRef, "atRef" }, { &state.startFlight, "startFlight" } });
                a_it.below(state.useIdleMarkerState, "ExecState", "useIdleMarkerState");
                a_it.below(state.sitSleepState, "BGSProcedureSitSleepExecState", "sitSleepState");
            } else if (a_it.name == "BGSProcedureFollowExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureFollowExecState*>(a_state);
                a_it.at(state.endWhenFollowerAtLocation, "endWhenFollowerAtLocation");
                a_it.at(state.endWhenLeaderAtLocation, "endWhenLeaderAtLocation");
                a_it.at(state.endWhenLeaderLeavesLocation, "endWhenLeaderLeavesLocation");
                a_it.path(state.request, "request");
                a_it.path(state.targetNotFollowingPathRequest, "targetNotFollowingPathRequest");
                a_it.numbers({ { state.followRadiusMin, "followRadiusMin" }, { state.followRadiusMax, "followRadiusMax" }, { state.pursueTimer, "pursueTimer" } });
                a_it.flags({ { &state.needLOS, "needLOS" }, { &state.accompany, "accompany" }, { &state.onlyNeedLOS, "onlyNeedLOS" } });
                a_it.flags({ { &state.warnToLeave, "warnToLeave" }, { &state.protectLeader, "protectLeader" }, { &state.targetNotFollowingPath, "targetNotFollowingPath" } });
            } else if (a_it.name == "BGSProcedureRangeExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureRangeExecState*>(a_state);
                a_it.self(state.actor, "actor");
                a_it.path(state.request, "request");
                a_it.counted(state.messageQueue.get(), "messageQueue");
                a_it.counted(state.solution.get(), "solution");
                a_it.flags({ { &state.doSplice, "doSplice" }, { &state.preferRightSide, "preferRightSide" }, { &state.isVisible, "isVisible" } });
            } else if (a_it.name == "BGSProcedureEscortExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureEscortExecState*>(a_state);
                a_it.at(state.destination, "destination");
                a_it.path(state.pathRequest, "pathRequest");
                a_it.counted(state.escorterToGoalQueue.get(), "escorterToGoalQueue");
                a_it.numbers({ { state.startStopDelay, "startStopDelay" }, { state.escorterToGoalDistance, "escorterToGoalDistance" } });
                a_it.flags({ { &state.initialized, "initialized" }, { &state.escorterArrived, "escorterArrived" }, { &state.succeeded, "succeeded" } });
            } else if (a_it.name == "BGSProcedureFleeExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureFleeExecState*>(a_state);
                a_it.at(state.location, "location");
                a_it.path(state.request, "request");
                a_it.numbers({ { state.fleeDistance, "fleeDistance" }, { state.fleeDestinationRadius, "fleeDestinationRadius" }, { state.dialogueTimer, "dialogueTimer" } });
                a_it.flags({ { &state.fleeSucceeded, "fleeSucceeded" }, { &state.forgetDeadThreats, "forgetDeadThreats" }, { &state.quiet, "quiet" } });
                a_it.below(state.travelExecState, "BGSProcedureTravelExecState", "travelExecState");
            } else if (a_it.name == "BGSProcedureStayAwayExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureStayAwayExecState*>(a_state);
                a_it.path(state.request, "request");
                a_it.numbers({ { state.stayAwayDistance, "stayAwayDistance" }, { state.destinationRadius, "destinationRadius" }, { state.avoidNodeRadius, "avoidNodeRadius" } });
                a_it.flags({ { &state.quiet, "quiet" }, { &state.faceTarget, "faceTarget" } });
            } else {
                return false;
            }
            return true;
        }

        /**
         * The states of someone who does a thing where he is: uses furniture, eats, plays an idle, talks.
         */
        bool deed(const Running& a_it, RE::IProcedureTreeExecState* a_state)
        {
            if (a_it.name == "BGSProcedureSandboxExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureSandboxExecState*>(a_state);
                a_it.at(state.location, "location");
                a_it.path(state.pathRequest, "pathRequest");
                a_it.counted(state.pathToFurnitureQueue.get(), "pathToFurnitureQueue");
                a_it.numbers({ { state.procedureDuration, "procedureDuration" }, { state.activityDuration, "activityDuration" }, { state.energy, "energy" } });
                a_it.below(state.procedureExecState, "ExecState", "procedureExecState");
            } else if (a_it.name == "BGSProcedureSitSleepExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureSitSleepExecState*>(a_state);
                a_it.run.tally.isA(state.pathRequest, { "Pathing" }, a_it.of("pathRequest"));
                a_it.flags({ { &state.ignoreReservations, "ignoreReservations" } });
                a_it.below(state.activateExecState, "BGSProcedureActivateExecState", "activateExecState");
            } else if (a_it.name == "BGSProcedureActivateExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureActivateExecState*>(a_state);
                a_it.at(state.location, "location");
                a_it.path(state.request, "request");
                a_it.object(state.activateObject, "activateObject");
                a_it.numbers({ { state.activateAnimTimer, "activateAnimTimer" } });
                a_it.flags({ { &state.activateAnim, "activateAnim" }, { &state.locationIsExactForFurniture, "locationIsExactForFurniture" } });
                a_it.flags({ { &state.walkingEnterFailed, "walkingEnterFailed" }, { &state.failedPathingToFurniture, "failedPathingToFurniture" } });
            } else if (a_it.name == "BGSProcedureUseIdleMarkerExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureUseIdleMarkerExecState*>(a_state);
                a_it.self(state.actorRef, "actorRef");
                a_it.path(state.pathRequest, "pathRequest");
                a_it.flags({ { &state.newPackage, "newPackage" }, { &state.skipMovement, "skipMovement" } });
            } else if (a_it.name == "BGSProcedurePlayIdleExecState") {
                const auto& state = *static_cast<const RE::BGSProcedurePlayIdleExecState*>(a_state);
                a_it.self(state.actorRef, "actorRef");
                a_it.run.tally.isA(state.currentIdle, { "TESIdleForm" }, a_it.of("currentIdle"));
            } else if (a_it.name == "BGSProcedureEatExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureEatExecState*>(a_state);
                a_it.object(state.foodObject, "foodObject");
                a_it.flags({ { &state.ateRealFood, "ateRealFood" }, { &state.createFakeFood, "createFakeFood" } });
            } else if (a_it.name == "BGSProcedureAcquireExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureAcquireExecState*>(a_state);
                a_it.object(state.acquireObject, "acquireObject");
                a_it.below(state.activateExecState, "BGSProcedureActivateExecState", "activateExecState");
            } else if (a_it.name == "BGSProcedureDialogueActivateExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureDialogueActivateExecState*>(a_state);
                a_it.at(state.waitLocation, "waitLocation");
                a_it.at(state.targetTriggerLocation, "targetTriggerLocation");
                a_it.path(state.pathRequest, "pathRequest");
                a_it.numbers({ { state.eventWaitTimer, "eventWaitTimer" } });
                a_it.flags({ { &state.headTrackTarget, "headTrackTarget" }, { &state.sceneRequested, "sceneRequested" }, { &state.scenePlaying, "scenePlaying" } });
                a_it.below(state.dialogueExecState, "BGSProcedureDialogueExecState", "dialogueExecState");
            } else if (a_it.name == "BGSProcedureDialogueExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureDialogueExecState*>(a_state);
                a_it.numbers({ { state.eventWaitTimer, "eventWaitTimer" } });
                a_it.flags({ { &state.completed, "completed" } });
            } else if (a_it.name == "BGSProcedureHeadtrackExecState") {
                a_it.flags({ { &static_cast<const RE::BGSProcedureHeadtrackExecState*>(a_state)->initialized, "initialized" } });
            } else if (a_it.name == "BGSProcedureSayExecState") {
                a_it.flags({ { &static_cast<const RE::BGSProcedureSayExecState*>(a_state)->started, "started" } });
            } else if (a_it.name == "BGSProcedureWaitExecState") {
                a_it.numbers({ { static_cast<const RE::BGSProcedureWaitExecState*>(a_state)->remainingTime, "remainingTime" } });
            } else {
                return false;
            }
            return true;
        }

        /**
         * The states of someone who guards a place or uses a weapon on it.
         */
        void guard(const Running& a_it, RE::IProcedureTreeExecState* a_state)
        {
            if (a_it.name == "BGSProcedureGuardExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureGuardExecState*>(a_state);
                a_it.at(state.warnOnlyArea, "warnOnlyArea");
                a_it.at(state.warnAndAttackArea, "warnAndAttackArea");
                a_it.at(state.attackImmediatelyArea, "attackImmediatelyArea");
                a_it.at(state.warnFromLocation, "warnFromLocation");
            } else if (a_it.name == "BGSProcedureHoldPositionExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureHoldPositionExecState*>(a_state);
                a_it.at(state.holdLocation, "holdLocation");
                a_it.at(state.holdPreferredLocation, "holdPreferredLocation");
                a_it.at(state.holdUntilEngagedLocation, "holdUntilEngagedLocation");
            } else if (a_it.name == "BGSProcedureKeepAnEyeOnExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureKeepAnEyeOnExecState*>(a_state);
                a_it.at(state.observationLocation, "observationLocation");
                a_it.at(state.endPursuitLocation, "endPursuitLocation");
            } else if (a_it.name == "BGSProcedureFindExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureFindExecState*>(a_state);
                a_it.at(state.location, "location");
                a_it.numbers({ { state.repeatSearchTimer, "repeatSearchTimer" } });
            } else if (a_it.name == "BGSProcedureUseWeaponExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureUseWeaponExecState*>(a_state);
                a_it.at(state.location, "location");
                a_it.at(state.targetLocation, "targetLocation");
                a_it.self(state.attacker, "attacker");
                a_it.object(state.weaponObject, "weaponObject");
                a_it.numbers({ { state.useItemTimer, "useItemTimer" } });
                a_it.below(state.travelExecState, "BGSProcedureTravelExecState", "travelExecState");
            } else if (a_it.name == "BGSProcedureUseMagicExecState") {
                const auto& state = *static_cast<const RE::BGSProcedureUseMagicExecState*>(a_state);
                a_it.at(state.location, "location");
                a_it.at(state.targetLocation, "targetLocation");
                a_it.self(state.caster, "caster");
                a_it.below(state.travelExecState, "BGSProcedureTravelExecState", "travelExecState");
            }
        }

        /**
         * A state by its class: how often it was met, its members, and the states below it.
         */
        void procedure(Run& a_run, RE::Actor& a_actor, RE::IProcedureTreeExecState* a_state, const int a_depth)
        {
            constexpr int DEEPEST = 8;
            const Running it{ a_run, a_actor, className(a_state), a_depth };
            if (!a_state || !it.name.ends_with("ExecState") || a_depth > DEEPEST) {
                return;
            }
            ++a_run.met[it.name];
            if (!branch(it, a_state) && !way(it, a_state) && !deed(it, a_state)) {
                guard(it, a_state);
            }
        }

        /**
         * A state that this one runs, by class and then for itself.
         */
        void Running::below(RE::IProcedureTreeExecState* a_state, const std::string_view a_class, const std::string_view a_member) const
        {
            run.tally.isA(a_state, { a_class }, of(a_member));
            procedure(run, actor, a_state, depth + 1);
        }

        /**
         * The package an actor runs, under the lock the game changes it with.
         */
        void package(Run& a_run, RE::Actor& a_actor)
        {
            if (!a_actor.currentProcess) {
                return;
            }
            auto& running = a_actor.currentProcess->currentPackage;
            const RE::BSAutoLock lock(running.packageLock);
            if (className(running.data) == "CustomActorPackageData") {
                procedure(a_run, a_actor, running.data->GetProcedureExecState(), 0);
            }
        }

        // --------------------------------------------------------------------------------------------------- the fighters

        /**
         * What is about to hurt a fighter: a threat's number is its reference's form ID.
         */
        void threats(Run& a_run, const RE::CombatState& a_state)
        {
            auto& tally = a_run.tally;
            for (const auto& threat : a_state.anticipatedThreats) {
                const auto name = className(threat.get());
                tally.isA(threat.get(), { "CombatThreat" }, "CombatState::anticipatedThreats");
                if (!name.starts_with("CombatThreat")) {
                    continue;
                }
                ++a_run.met[name];
                if (const auto reference = threat->threatRef.get()) {
                    // the manager clears the ID of a threat that is over
                    tally.that(threat->threatID == 0 || reference->GetFormID() == threat->threatID, "CombatThreat::threatID", [&] {
                        return std::format("{:08X}, its reference is {:08X}", threat->threatID, reference->GetFormID());
                    });
                }
                areNumbers(tally, "CombatThreat", { { threat->threatLocation.x, "threatLocation" }, { threat->threatAngle.z, "threatAngle" }, { threat->radius, "radius" } });
                areNumbers(tally, "CombatThreat", { { threat->damage, "damage" }, { threat->length, "length" }, { threat->height, "height" }, { threat->angle, "angle" } });
                areNumbers(tally, "CombatThreat", { { threat->gravity, "gravity" }, { threat->cachedLinearVelocity.x, "cachedLinearVelocity" } });
            }
        }

        /**
         * How a fighter aims: each controller knows the combat it belongs to, and the one of a gun what it shoots.
         */
        void aims(Run& a_run, RE::CombatController& a_controller)
        {
            auto& tally = a_run.tally;
            const RE::BSAutoLock lock(a_controller.aimLock);
            for (const auto* aim : a_controller.aimControllers) {
                const auto name = className(aim);
                ++a_run.met[name];
                tally.that(aim && aim->controller == &a_controller, "CombatAimController::controller");
                if (name != "CombatProjectileAimController") {
                    continue;
                }
                const auto& gun = *static_cast<const RE::CombatProjectileAimController*>(aim);
                tally.isA(gun.projectile, { "BGSProjectile" }, "CombatProjectileAimController::projectile");
                tally.isA(gun.fireNode.get(), { "Ni", "BS" }, "CombatProjectileAimController::fireNode");
                tally.that(gun.range.minRange <= gun.range.maxRange, "CombatProjectileAimController::range", [&] {
                    return std::format("{} to {}", gun.range.minRange, gun.range.maxRange);
                });
                // the largest float for a gun whose shot hits at once
                tally.that(std::isfinite(gun.projectileSpeed) && gun.projectileSpeed >= 0.0F, std::format("{}{}::projectileSpeed", WEAK, name), [&] {
                    return std::to_string(gun.projectileSpeed);
                });
                areNumbers(tally, name, { { gun.projectileRadius, "projectileRadius" }, { gun.projectileDelay, "projectileDelay" } });
                areNumbers(tally, name, { { gun.anticipatedLocation.x, "anticipatedLocation" }, { gun.anticipatedFireLocation.x, "anticipatedFireLocation" } });
                areNumbers(tally, name, { { gun.targetLocation.x, "targetLocation" }, { gun.aimOffset.x, "aimOffset" }, { gun.aimVariance, "aimVariance" } });
            }
        }

        /**
         * What a fighter may use: a gun's second item is its ammunition, a stimpak has the numbers of its effect.
         */
        void items(Run& a_run, RE::CombatInventory& a_inventory)
        {
            auto& tally = a_run.tally;
            const RE::BSAutoReadLock lock(a_inventory.lock);
            for (const auto& category : a_inventory.items) {
                for (const auto& item : category) {
                    const auto name = className(item.get());
                    tally.isA(item.get(), { "CombatInventoryItem" }, "CombatInventory::items", false);
                    if (!name.starts_with("CombatInventoryItem")) {
                        continue;
                    }
                    ++a_run.met[name];
                    tally.isA(item->item.object, { "TES", "BGS", "Item" }, "CombatInventoryItem::item", false);
                    tally.isA(item->equipSlot, { "BGSEquipSlot" }, "CombatInventoryItem::equipSlot");
                    if (name.ends_with("Ranged") || name.ends_with("Thrown") || name.ends_with("Grenade")) {
                        const auto& ranged = *static_cast<const RE::CombatInventoryItemRanged*>(item.get());
                        tally.isA(ranged.secondaryItem, { "TESAmmo" }, "CombatInventoryItemComposite::secondaryItem");
                        tally.that(ranged.range.minRange <= ranged.range.maxRange, "CombatInventoryItemRanged::range", [&] {
                            return std::format("{} to {}", ranged.range.minRange, ranged.range.maxRange);
                        });
                        areNumbers(tally, "CombatInventoryItemRanged", { { ranged.optimalRange, "optimalRange" } });
                    } else if (name.ends_with("Melee")) {
                        areNumbers(tally, name, { { static_cast<const RE::CombatInventoryItemMelee*>(item.get())->maxRange, "maxRange" } });
                    } else if (name.ends_with("Potion") || name.ends_with("Scroll") || name.ends_with("Staff")) {
                        const auto& magic = *static_cast<const RE::CombatInventoryItemMagic*>(item.get());
                        tally.that(magic.effect != nullptr, "CombatInventoryItemMagic::effect");
                        areNumbers(tally, "CombatInventoryItemMagic", { { magic.duration, "duration" }, { magic.magnitude, "magnitude" }, { magic.cost, "cost" } });
                    }
                }
            }
        }

        /**
         * Where a fighter fights: the space is that of the actor's cell for the areas made around the fight.
         */
        void areas(Run& a_run, const RE::CombatController& a_controller)
        {
            auto& tally = a_run.tally;
            for (const auto* area : a_controller.combatAreas) {
                const auto name = className(area);
                ++a_run.met[name];
                tally.that(area && area->controller == &a_controller, "CombatArea::controller");
                if (name == "CombatAreaStandard" || name == "CombatAreaReference" || name == "CombatAreaHoldPosition") {
                    tally.isA(static_cast<const RE::CombatAreaShape*>(area)->space, { "TESObjectCELL", "TESWorldSpace" }, "CombatAreaShape::space");
                }
                if (name == "CombatAreaHoldPosition") {
                    tally.that(static_cast<const RE::CombatAreaHoldPosition*>(area)->activeArea < 3, "CombatAreaHoldPosition::activeArea");
                }
            }
        }

        /**
         * A fighter's combat, part by part.
         */
        void fighter(Run& a_run, RE::Actor& a_actor)
        {
            auto* controller = a_actor.combatController;
            if (!controller || !controller->startedCombat || controller->stoppedCombat) {
                return;
            }
            auto& tally = a_run.tally;
            tally.that(controller->actor.get().get() == &a_actor, "CombatController::actor");
            if (controller->state) {
                threats(a_run, *controller->state);
            }
            aims(a_run, *controller);
            areas(a_run, *controller);
            if (controller->inventory) {
                tally.that(controller->inventory->controller == controller, "CombatInventory::controller");
                items(a_run, *controller->inventory);
            }
            for (const auto* selector : controller->targetSelectors) {
                ++a_run.met[className(selector)];
                tally.that(selector && selector->controller == controller, "CombatTargetSelector::controller");
            }
            for (const auto* view : controller->viewControllers) {
                ++a_run.met[className(view)];
            }
            for (const auto& object : controller->combatObjects) {
                ++a_run.met[className(object.get())];
            }
        }
    }

    REBENCH_PROBE("R36", "layouts-procedures", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 1210,
            .description = "the procedures that the actors around run, for twenty seconds: their places against what a place's virtuals answer, their paths, the states below "
                           "them, and the actor they name",
        },
        [](Context& ctx) -> Step {
            return watch(ctx, package);
        });

    REBENCH_PROBE("R36", "layouts-fighters", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 1210,
            .description = "the actors around that fight, for twenty seconds: the threats they see, how they aim, what they may use, their targets and areas, against the "
                           "controller that has them and the references they name",
        },
        [](Context& ctx) -> Step {
            return watch(ctx, fighter);
        });
}
