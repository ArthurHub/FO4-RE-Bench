// Round 32 (R32), combat: the members the combat classes got, read while a radroach of the probe's own fights the player,
// against the group's and the state's getters and each other.

#include <algorithm>
#include <numbers>

#include "RE/Bethesda/CombatController.h"
#include "RE/Bethesda/CombatGroup.h"
#include "RE/Bethesda/CombatObject.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32_combat
{
    namespace
    {
        using namespace r32_common;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        bool isAt(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right)
        {
            return std::abs(a_left.x - a_right.x) < 0.1F && std::abs(a_left.y - a_right.y) < 0.1F && std::abs(a_left.z - a_right.z) < 0.1F;
        }

        bool isAmount(const float a_value)
        {
            return std::isfinite(a_value) && a_value >= 0.0F;
        }

        std::string shown(const RE::NiPoint3& a_member, const RE::NiPoint3& a_answer)
        {
            return std::format("{} {} {}, the engine answers {} {} {}", a_member.x, a_member.y, a_member.z, a_answer.x, a_answer.y, a_answer.z);
        }

        /**
         * What the group says of the player, against the state's copies of it and the group's own entry for him.
         */
        void state(Tally& a_tally, RE::CombatController& a_controller, RE::CombatGroup& a_group)
        {
            auto& self = player();
            auto& state = *a_controller.state;
            RE::NiPoint3 visible;
            // while the target is in sight the engine answers where it is now
            const bool sees = std::exchange(state.targetLOS, false);
            const bool hasSeen = state.GetTargetLastVisibleLocation(visible);
            state.targetLOS = sees;
            if (hasSeen) {
                a_tally.that(isAt(state.targetLastVisibleLocation, visible), "CombatState::targetLastVisibleLocation", [&] {
                    return shown(state.targetLastVisibleLocation, visible);
                });
            }
            for (const auto& [flag, name] : { std::pair{ &state.targetDetected, "CombatState::targetDetected" },
                     { &state.targetLost, "CombatState::targetLost" },
                     { &state.targetKnown, "CombatState::targetKnown" },
                     { &state.targetSuspected, "CombatState::targetSuspected" },
                     { &state.targetInvestigated, "CombatState::targetInvestigated" },
                     { &state.targetConfirmed, "CombatState::targetConfirmed" },
                     { &state.targetLOS, "CombatState::targetLOS" },
                     { &state.target360LOS, "CombatState::target360LOS" },
                     { &state.targetObstructed, "CombatState::targetObstructed" },
                     { &state.initializing, "CombatState::initializing" } }) {
                a_tally.isFlag(*flag, name);
            }
            a_tally.that(!state.initializing, "CombatState::initializing");
            a_tally.that(state.currentConfidence <= 4 && state.startingConfidence <= 4, "CombatState::currentConfidence", [&] {
                return std::format("{} and at first {}", state.currentConfidence, state.startingConfidence);
            });
            a_tally.that(isAmount(state.threatScore), "CombatState::threatScore");
            for (const auto& threat : state.anticipatedThreats) {
                a_tally.isA(threat.get(), { "CombatThreat" }, "CombatState::anticipatedThreats");
            }
            auto* entry = a_group.GetCombatTargetForActor(self.GetActorHandle());
            if (!entry) {
                return;
            }
            a_tally.that(entry->detectingMember.get().get() == nullptr || a_group.IsMember(entry->detectingMember.get().get()), "CombatTarget::detectingMember");
            a_tally.that(isAmount(entry->weightedDPS) && isAmount(entry->combatStrength), "CombatActor::combatStrength", [&] {
                return std::format("{}, damage {}", entry->combatStrength, entry->weightedDPS);
            });
            RE::BGSWorldLocation seen;
            if (a_group.GetTargetLastVisibleLocation(&self, seen, 1000.0F)) {
                a_tally.that(isAt(seen.point, entry->lastSeenLocation.point) || isAt(seen.point, entry->lastVisibleLocation.point), "CombatTarget::lastSeenLocation", [&] {
                    return shown(entry->lastSeenLocation.point, seen.point);
                });
            }
        }

        /**
         * The controller's own objects: each knows its controller, and the area in use has the highest priority.
         */
        void controller(Tally& a_tally, RE::CombatController& a_controller)
        {
            std::int32_t highest = (std::numeric_limits<std::int32_t>::min)();
            for (const auto* area : a_controller.combatAreas) {
                a_tally.isA(area, { "CombatArea" }, "CombatController::combatAreas", false);
                a_tally.that(area->controller == &a_controller, "CombatArea::controller");
                a_tally.isFlag(area->enabled, "CombatArea::enabled");
                a_tally.isFlag(area->active, "CombatArea::active");
                if (area->enabled) {
                    highest = (std::max)(highest, area->priority);
                }
            }
            if (const auto* active = a_controller.combatArea) {
                a_tally.that(active->priority == highest, "CombatArea::priority", [&] {
                    return std::format("{} in use, the highest is {}", active->priority, highest);
                });
            }
            for (const auto* view : a_controller.viewControllers) {
                a_tally.isA(view, { "CombatViewController" }, "CombatController::viewControllers", false);
                a_tally.that(view->controller == &a_controller, "CombatViewController::controller");
            }
            for (const auto& object : a_controller.combatObjects) {
                a_tally.isA(object.get(), { "Combat" }, "CombatController::combatObjects", false);
            }
            a_tally.isFlag(a_controller.stoppingCombat, "CombatController::stoppingCombat");
            a_tally.that(isAmount(a_controller.lowMovementDelta), "CombatController::lowMovementDelta");
            const RE::BSAutoLock lock(a_controller.aimLock);
            for (const auto* base : a_controller.aimControllers) {
                const auto name = className(base);
                if (name == "CombatTrackTargetAimController" || name == "CombatMeleeAimController") {
                    const auto& aim = *static_cast<const RE::CombatTrackTargetAimController*>(base);
                    const auto target = aim.target.get();
                    a_tally.that(!target || target.get() == &player(), "CombatAimController::target", [&] {
                        return className(target.get());
                    });
                    a_tally.that(isAmount(aim.maxDistance), "CombatTrackTargetAimController::maxDistance");
                    a_tally.isFlag(aim.trackLastSeen, "CombatTrackTargetAimController::trackLastSeen");
                }
            }
        }

        /**
         * The group's sums and clusters against its members and targets.
         */
        void group(Tally& a_tally, RE::Actor& a_roach, const RE::CombatGroup& a_group)
        {
            a_tally.that(a_group.initializedMemberCount <= a_group.members.size(), "CombatGroup::initializedMemberCount", [&] {
                return std::format("{} of {}", a_group.initializedMemberCount, a_group.members.size());
            });
            for (const auto& [value, name] : { std::pair{ a_group.memberTotalHealth, "CombatGroup::memberTotalHealth" },
                     { a_group.memberWeightedDPS, "CombatGroup::memberWeightedDPS" },
                     { a_group.memberCombatStrength, "CombatGroup::memberCombatStrength" },
                     { a_group.targetTotalHealth, "CombatGroup::targetTotalHealth" },
                     { a_group.targetWeightedDPS, "CombatGroup::targetWeightedDPS" },
                     { a_group.targetCombatStrength, "CombatGroup::targetCombatStrength" } }) {
                a_tally.that(isAmount(value), name, [&] {
                    return std::to_string(value);
                });
            }
            const float own = a_roach.GetActorValue(*RE::ActorValue::GetSingleton()->health);
            a_tally.that(a_group.members.size() != 1 || std::abs(a_group.memberTotalHealth - own) <= (std::max)(1.0F, own * 0.05F), "CombatGroup::memberTotalHealth, of one", [&] {
                return std::format("{}, the radroach has {}", a_group.memberTotalHealth, own);
            });
            for (const auto& cluster : a_group.clusters) {
                a_tally.isA(cluster.get(), { "CombatCluster" }, "CombatGroup::clusters", false);
                for (const auto& member : cluster->members) {
                    const auto actor = member.get();
                    a_tally.that(!actor || std::ranges::any_of(a_group.members,
                                               [&](const auto& a_member) {
                                                   return a_member.actor == member;
                                               }),
                        "CombatCluster::members");
                }
                a_tally.that(std::isfinite(cluster->heading) && std::abs(cluster->heading) < 7.0F, "CombatCluster::heading", [&] {
                    return std::to_string(cluster->heading);
                });
            }
        }

        struct Fight
        {
            RE::ObjectRefHandle handle;
            std::uint32_t started = 0;
        };

        /**
         * A radroach in front of the player, facing him; an empty handle when the game has none to place.
         */
        RE::ObjectRefHandle placeRoach(Context& ctx)
        {
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
                const auto* race = base ? base->GetFormRace() : nullptr;
                if (!race || race->formEditorID != std::string_view("RadRoachRace") || base->IsUnique() || base->IsEssential() || base->IsProtected()) {
                    continue;
                }
                auto at = player().data.location;
                const float heading = player().data.angle.z;
                at.x += std::sin(heading) * 300.0F;
                at.y += std::cos(heading) * 300.0F;
                at.z += 20.0F;
                const auto handle = f4cf::game::placeInWorld(*base, at, heading + std::numbers::pi_v<float>);
                if (const auto placed = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.ownRef(placed->GetFormID());
                }
                return handle;
            }
            return {};
        }

        Step end(Context& ctx, Fight& a_fight, Step a_step)
        {
            if (const auto reference = a_fight.handle ? a_fight.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                if (auto* actor = reference->As<RE::Actor>()) {
                    if (auto* group = actor->GetCombatGroup()) {
                        group->StopCombat();
                    }
                    actor->KillImpl(&player(), 1000.0F, true, false);
                }
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            return a_step;
        }

        Step fight(Context& ctx)
        {
            constexpr std::uint32_t GIVEN_UP = 1500;
            constexpr std::uint32_t AGAIN = 90;
            constexpr std::uint32_t FIGHTING = 90;
            auto& run = ctx.state<Fight>();
            if (ctx.step() == 0) {
                run.handle = placeRoach(ctx);
                return run.handle ? Step::next() : Step::fail("no radroach was placed");
            }
            const auto reference = run.handle.get();
            auto* roach = reference ? reference->As<RE::Actor>() : nullptr;
            if (!roach || roach->IsDead(true)) {
                return end(ctx, run, Step::fail("the radroach is gone or dead before it was judged"));
            }
            if (ctx.step() > GIVEN_UP) {
                return end(ctx, run, Step::fail("the radroach never got into the fight"));
            }
            if (!roach->Get3D() || !roach->currentProcess || !roach->currentProcess->middleHigh) {
                return Step::next();
            }
            auto* group = roach->GetCombatGroup();
            auto* own = roach->combatController;
            if (!group || !own || !own->state || !own->startedCombat || !group->GetTargetKnown(&player())) {
                run.started = 0;
                if (ctx.step() % AGAIN == 0) {
                    roach->ForceDetect(&player(), true, 30.0F);
                    roach->StartCombat(&player());
                }
                return Step::next();
            }
            if (run.started == 0) {
                run.started = ctx.step();
            }
            // the sums are -1 until the group works them out, which it does now and then
            const auto* target = group->GetCombatTargetForActor(player().GetActorHandle());
            const bool hasSums = group->memberTotalHealth >= 0.0F && group->targetTotalHealth >= 0.0F && target && target->combatStrength >= 0.0F;
            if (ctx.step() - run.started < FIGHTING || !hasSums && ctx.step() < GIVEN_UP) {
                return Step::next();
            }
            Tally tally;
            state(tally, *own, *group);
            controller(tally, *own);
            r32_combat::group(tally, *roach, *group);
            return end(ctx, run, tally.result(ctx));
        }
    }

    REBENCH_PROBE("R32", "layouts-combat", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 1600,
            .description =
                "a radroach of the probe's own fights the player: the state's, controller's and group's members against the group's getters, their owners and the actors",
        },
        fight);
}
