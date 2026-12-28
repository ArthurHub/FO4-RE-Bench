// Round 23 (r23), combat: the combat manager, a group, a controller and its state while a radroach of the probe's own fights
// the player. Each getter is judged by the group's own entry for the actor, by the handles the actors have, or by the change
// a call makes; what only the job threads call is watched.

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <numbers>
#include <string>
#include <vector>

#include "core/game/Equipping.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r23_combat
{
    namespace
    {
        using namespace d_common;
        using Why = std::optional<std::string>;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        bool isClose(const float a_left, const float a_right, const float a_tolerance = 0.01f)
        {
            return std::abs(a_left - a_right) <= a_tolerance * (std::max)(1.0f, std::abs(a_right));
        }

        float distance(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right)
        {
            const auto apart = a_left - a_right;
            return std::sqrt(apart.x * apart.x + apart.y * apart.y + apart.z * apart.z);
        }

        // =========================================================================================================
        // what the job threads call: watched, with the thread noted

        std::vector<re::WatchSpec> jobSpecs()
        {
            static const REL::Relocation<std::uintptr_t> groupUpdate{ REL::RelocationID(761887, 2238103) };
            static const REL::Relocation<std::uintptr_t> updateTarget{ REL::RelocationID(62393, 2216403) };
            static const REL::Relocation<std::uintptr_t> setAim{ REL::RelocationID(864030, 2237321) };
            static const REL::Relocation<std::uintptr_t> adjust{ REL::RelocationID(1364261, 2236864) };
            return {
                { .binding = "CombatGroup::Update", .function = groupUpdate.address(), .prologues = { "48895C2408", "488BC45553", "488BC45553", "48895C2408" } },
                { .binding = "CombatController::UpdateTarget",
                    .function = updateTarget.address(),
                    .prologues = { "48895C2420", "4053574883EC48", "4053574883EC48", "48895C2420" } },
                { .binding = "CombatAimController::SetAim", .function = setAim.address(), .prologues = { "8B02894118", "8B02894118", "8B02894118", "8B02894118" } },
                { .binding = "HitData::AdjustAttackDamage", .function = adjust.address(), .prologues = { "488BC45553", "488BC4574157", "488BC4574157", "488BC45553" } },
            };
        }

        /**
         * Keeps what the first argument of each watch was while the call ran: the group and controller may be gone when they
         * are judged.
         */
        void keepOwners(const std::vector<re::Watch*>& a_watches)
        {
            keepText(*a_watches[0], [](const re::WatchCall& a_call) {
                const auto* group = reinterpret_cast<const RE::CombatGroup*>(a_call.args[0]);
                return std::string(
                    RE::CombatManager::GetSingleton()->groups[static_cast<std::uint16_t>(group->index)] == group ? "a group of the manager's" : "no group of the manager's");
            });
            keepText(*a_watches[1], [](const re::WatchCall& a_call) {
                const auto* controller = reinterpret_cast<const RE::CombatController*>(a_call.args[0]);
                const auto owner = controller->actor.get();
                return std::string(owner && owner->combatController == controller ? "its actor's controller" : "not its actor's controller");
            });
            keepText(*a_watches[2], [](const re::WatchCall& a_call) {
                return className(reinterpret_cast<const void*>(a_call.args[0]));
            });
            keepText(*a_watches[3], [](const re::WatchCall& a_call) {
                const auto* hit = reinterpret_cast<const RE::HitData*>(a_call.args[0]);
                return std::format("damage {} of base {}", hit->totalDamage, hit->healthDamage);
            });
        }

        Why judgeJobs(Context& ctx, const std::vector<re::WatchSpec>& a_specs, const std::vector<re::Watch*>& a_watches)
        {
            const auto main = GetCurrentThreadId();
            for (std::size_t i = 0; i < a_specs.size(); ++i) {
                if (!a_watches[i]->written()) {
                    continue;
                }
                std::uint32_t elsewhere = 0;
                std::string last;
                const auto why = judgeSeen(ctx, a_specs[i], *a_watches[i], [&](const re::WatchCall& a_call) -> Why {
                    elsewhere += a_call.thread != main;
                    last = keptText(*a_watches[i], a_call);
                    return i < 2 && last.starts_with("no") ? Why("called on what is " + last) : std::nullopt;
                });
                ctx.note(std::string(a_specs[i].binding) + " off the main thread", std::format("{} of the last {}, last: {}", elsewhere, a_watches[i]->recent().size(), last));
                if (why) {
                    return why;
                }
            }
            return std::nullopt;
        }

        // =========================================================================================================
        // the group

        Why manager(Context& ctx, RE::Actor& a_roach, RE::CombatGroup& a_group)
        {
            auto* all = RE::CombatManager::GetSingleton();
            if (all->groups[static_cast<std::uint16_t>(a_group.index)] != &a_group || all->GetCombatGroup(a_group.id) != &a_group) {
                return "the radroach's group isn't CombatManager's group with its index and ID";
            }
            if (a_group.id >= all->nextGroupID) {
                return std::format("group ID {} with nextGroupID {}", a_group.id, all->nextGroupID);
            }
            ctx.note("group",
                std::format("id {} at {}, {} members, {} targets; memberCount of all groups {}",
                    a_group.id,
                    a_group.index,
                    a_group.members.size(),
                    a_group.targets.size(),
                    all->memberCount));
            const float stealth = all->GetStealthPoints(&player());
            const float lost = all->GetTargetLostPercentage(&player());
            ctx.note("the player's stealth points / lost percentage / combat music", std::format("{} / {} / {}", stealth, lost, all->ShouldPlayCombatMusic()));
            if (!(stealth >= 0.0f && stealth <= 100.0f) || !(lost >= 0.0f && lost <= 1.0f)) {
                return "GetStealthPoints or GetTargetLostPercentage is out of its range";
            }
            ctx.note("the radroach would help against itself", std::format("{}", all->GetWantToHelpTarget(&player(), &a_roach)));
            return std::nullopt;
        }

        Why sides(RE::Actor& a_roach, RE::CombatGroup& a_group)
        {
            auto& self = player();
            if (!a_group.IsMember(&a_roach) || a_group.IsMember(&self)) {
                return "IsMember doesn't tell the radroach from the player";
            }
            if (!a_group.IsTarget(&self) || a_group.IsTarget(&a_roach)) {
                return "IsTarget doesn't tell the player from the radroach";
            }
            if (!a_group.CanAddTarget(&self) || !a_group.CanAddMember(&a_roach)) {
                return "the group could not add its own target or member";
            }
            if (!a_group.CheckTargetValid(&self) || a_group.CheckTargetValid(&a_roach)) {
                return "CheckTargetValid doesn't hold for the player alone";
            }
            const auto* member = a_group.GetCombatMemberForActor(&a_roach);
            if (!member || member->actor != a_roach.GetActorHandle() || a_group.GetCombatMemberForActor(&self)) {
                return "GetCombatMemberForActor doesn't give the radroach's entry";
            }
            if (!a_group.AddTarget(&self) || !a_group.AddMember(&a_roach)) {
                return "AddTarget or AddMember refuses what is there already";
            }
            return std::nullopt;
        }

        Why target(Context& ctx, RE::CombatGroup& a_group)
        {
            using Flags = RE::CombatTarget::Flags;
            auto& self = player();
            const auto handle = self.GetActorHandle();
            const auto* entry = a_group.GetCombatTargetForActor(handle);
            if (!entry || entry->actor != handle) {
                return "GetCombatTargetForActor doesn't give the player's entry";
            }
            const bool lost = (entry->flags & Flags::kLost) != 0;
            const bool known = (entry->flags & Flags::kKnown) != 0;
            const auto level = a_group.GetTargetDetectionLevel(&self);
            ctx.note("the player as a target",
                std::format("level {} ({}), known {}, lost {}, stealth points {}, flags {:#x}", entry->detectionLevel, level, known, lost, entry->stealthPoints, entry->flags));
            if (level != entry->detectionLevel && !(lost && level == 0)) {
                return "GetTargetDetectionLevel isn't the entry's";
            }
            if (a_group.GetMaxTargetDetectionLevel() < level) {
                return "GetMaxTargetDetectionLevel is below the player's level";
            }
            if (a_group.GetTargetLost(&self) != lost || a_group.GetTargetKnown(&self) != known) {
                return "GetTargetLost or GetTargetKnown isn't the entry's flag";
            }
            if (!isClose(a_group.GetTargetStealthPoints(&self), entry->stealthPoints)) {
                return "GetTargetStealthPoints isn't the entry's";
            }
            if (a_group.GetTargetObserved(&self) != (a_group.GetTargetIdentified(&self) || a_group.GetTargetHostile(&self))) {
                return "GetTargetObserved isn't identified or hostile";
            }
            RE::BGSWorldLocation at;
            if (a_group.GetTargetLastKnownLocation(&self, at, 1000.0f)) {
                if (distance(at.point, entry->lastKnownLocation.point) > 1.0f || at.space != entry->lastKnownLocation.space) {
                    return "GetTargetLastKnownLocation isn't the entry's lastKnownLocation";
                }
                ctx.note("last known place, units from the player",
                    std::format("{:.0f}, {:.2f} s ago", distance(at.point, self.data.location), a_group.GetTargetLastKnownTime(&self)));
            } else if (known) {
                return "GetTargetLastKnownLocation gives none for a known target";
            }
            RE::BGSWorldLocation seen;
            if (a_group.GetTargetLastVisibleLocation(&self, seen, 1000.0f) && distance(seen.point, entry->lastVisibleLocation.point) > 1.0f &&
                distance(seen.point, entry->lastSeenLocation.point) > 1.0f) {
                return "GetTargetLastVisibleLocation is neither of the entry's visible places";
            }
            RE::BGSWorldLocation suspected;
            const bool hasSuspected = a_group.GetTargetLastSuspectedLocation(&self, suspected, 1000.0f);
            const float suspectedTime = a_group.GetTargetLastSuspectedTime(&self);
            ctx.note("suspected place / time", std::format("{} / {}", hasSuspected, suspectedTime));
            if (!isClose(suspectedTime, (std::min)(a_group.GetTargetLastKnownTime(&self), a_group.GetTargetLastAttackTime(&self)), 0.1f)) {
                return "GetTargetLastSuspectedTime isn't the smaller of the two times";
            }
            return std::nullopt;
        }

        Why places(Context& ctx, RE::Actor& a_roach, RE::CombatGroup& a_group)
        {
            auto& self = player();
            const auto here = a_roach.GetWorldLocation();
            const auto mine = self.GetWorldLocation();
            const auto* cell = self.GetParentCell();
            const RE::TESForm* space = cell && cell->IsInterior() ? static_cast<const RE::TESForm*>(cell) : self.GetWorldSpace();
            if (distance(mine.point, self.data.location) > 0.01f || mine.space != space) {
                return "GetWorldLocation isn't the player's position and space";
            }
            const float apart = distance(here.point, mine.point);
            if (here.space == mine.space && !isClose(here.GetDistanceSquared(mine), apart * apart)) {
                return "GetDistanceSquared isn't the squared distance";
            }
            auto elsewhere = mine;
            elsewhere.space = nullptr;
            if (here.GetDistanceSquared(elsewhere) < 1.0e30f) {
                return "GetDistanceSquared gives a distance between two spaces";
            }
            if (!a_group.FindMemberNearLocation(here, 200.0f, nullptr) || a_group.FindMemberNearLocation(here, 200.0f, &a_roach) == &a_roach) {
                return "FindMemberNearLocation doesn't find the radroach where it is, or finds it when it is left out";
            }
            const auto* idle = a_group.FindClosestMemberToLocation(here, nullptr, 500.0f);
            ctx.note("target near the player / closest member not in active combat",
                std::format("{} / {:08X}", a_group.FindTargetNearLocation(mine, 500.0f, false) == &self, idle ? idle->GetFormID() : 0));
            return std::nullopt;
        }

        // =========================================================================================================
        // the controller

        Why controller(Context& ctx, RE::Actor& a_roach, RE::CombatController& a_controller, const RE::CombatGroup& a_group)
        {
            auto& self = player();
            if (a_controller.actor != a_roach.GetActorHandle() || a_controller.combatGroup != &a_group) {
                return "the controller's actor or group isn't the radroach's";
            }
            if (!a_controller.state || a_controller.state->controller != &a_controller) {
                return "CombatState::controller isn't its controller";
            }
            if (!a_controller.combatStyle || a_controller.combatStyle->GetFormType() != RE::ENUM_FORM_ID::kCSTY) {
                return "combatStyle is no combat style";
            }
            if (!a_controller.IsActorACombatTarget(&self) || a_controller.IsActorACombatTarget(&a_roach) || !a_controller.CheckValidTarget(self)) {
                return "IsActorACombatTarget or CheckValidTarget doesn't hold for the player";
            }
            if (a_controller.IsFleeing() != a_controller.state->fleeing || (a_controller.IsFighting() && a_controller.IsFleeing())) {
                return "IsFleeing isn't the state's";
            }
            if (a_controller.ShouldStopCombat() || a_controller.stoppedCombat) {
                return "ShouldStopCombat holds in the fight";
            }
            if (!RE::CombatTargetSelector::IsValidTarget(&a_roach, &self)) {
                return "CombatTargetSelector::IsValidTarget refuses the player";
            }
            ctx.note("controller",
                std::format("stance {} (wanted {}), {} aim controllers, {} target selectors, chooser {}, fighting {}, hiding {}, may change target {}, should update {}",
                    a_controller.stance,
                    a_controller.desiredStance,
                    a_controller.aimControllers.size(),
                    a_controller.targetSelectors.size(),
                    className(a_controller.targetSelector),
                    a_controller.IsFighting(),
                    a_controller.state->IsHiding(),
                    a_controller.CanChangeTarget(),
                    a_controller.CheckShouldUpdate()));
            for (const auto* aim : a_controller.aimControllers) {
                if (!className(aim).contains("AimController")) {
                    return "aimControllers holds a " + className(aim);
                }
                const auto& whole = *static_cast<const RE::CombatAimController*>(aim);
                ctx.note(className(aim),
                    std::format("priority {} (first {}), flags {:#x}, {:.0f} units from the player",
                        whole.priority,
                        whole.defaultPriority,
                        whole.flags,
                        distance(whole.aimPoint, self.data.location)));
                if (whole.controller != &a_controller) {
                    return "an aim controller's controller isn't the one that holds it";
                }
            }
            for (const auto* selector : a_controller.targetSelectors) {
                if (!className(selector).contains("TargetSelector")) {
                    return "targetSelectors holds a " + className(selector);
                }
                ctx.note(className(selector), std::format("priority {}, flags {:#x}, target {}", selector->priority, selector->flags, className(selector->target.get().get())));
                if (selector->controller != &a_controller || (selector->target && selector->target != self.GetActorHandle())) {
                    return "a target selector's controller or target isn't the fight's";
                }
            }
            if (!className(a_controller.defaultSelector.get()).contains("TargetSelector")) {
                return "defaultSelector is a " + className(a_controller.defaultSelector.get());
            }
            return std::nullopt;
        }

        Why state(Context& ctx, RE::Actor& a_roach, RE::CombatController& a_controller)
        {
            auto& state = *a_controller.state;
            const auto at = player().data.location;
            const RE::NiPoint3 takes = state.GetTargetLocation();
            RE::NiPoint3 visible{};
            RE::NiPoint3 known{};
            RE::NiPoint3 suspected{};
            const bool hasVisible = state.GetTargetLastVisibleLocation(visible);
            const bool hasKnown = state.GetTargetLastKnownLocation(known);
            const bool hasSuspected = state.GetTargetLastSuspectedLocation(suspected);
            ctx.note("state's places, units from the player",
                std::format("target {:.0f}, visible {} {:.0f}, known {} {:.0f}, suspected {} {:.0f}",
                    distance(takes, at),
                    hasVisible,
                    distance(visible, at),
                    hasKnown,
                    distance(known, at),
                    hasSuspected,
                    distance(suspected, at)));
            if (!state.CheckTargetEngaged() || !state.CheckTargetRecentlySeen() || state.IsHiding() || (state.CheckShouldFlee() && a_controller.IsFighting() && state.fleeing)) {
                return "the state doesn't have the radroach in a fight with a player it sees";
            }
            if ((state.GetUnreachableTarget(nullptr) != nullptr) != (state.GetUnreachableTargetDistance(nullptr) > 0.0f) || state.GetContinuousDamageTaken() > state.damageTaken) {
                return "the unreachable target or the damage that goes on isn't what the state keeps";
            }
            if (distance(takes, at) > 1000.0f) {
                return "GetTargetLocation is far from the player, who stands still";
            }
            ctx.note("state",
                std::format("engaged {}, recently seen {}, flee {}, hiding {}, threat {}, damage taken {} / {}",
                    state.CheckTargetEngaged(),
                    state.CheckTargetRecentlySeen(),
                    state.CheckShouldFlee(),
                    state.IsHiding(),
                    state.threatRatio,
                    state.damageTaken,
                    state.GetContinuousDamageTaken()));
            ctx.note("unreachable target", std::format("{}, {}", state.GetUnreachableTarget(nullptr) != nullptr, state.GetUnreachableTargetDistance(nullptr)));
            RE::NiPoint3 aim{};
            const bool aims = a_controller.GetAimLocation(0, aim);
            const RE::NiPoint3 chest{ at.x, at.y, at.z + 90.0f };
            ctx.note("aims / a shot reaches the player / the area takes the player / reachable",
                std::format("{} / {} / {} / {} {}",
                    aims,
                    a_controller.CheckAim(chest),
                    a_controller.CheckMovement(chest, 50.0f),
                    a_controller.CheckTargetReachable(100.0f),
                    a_controller.IsTargetReachable(100.0f)));
            const RE::NiPoint3 ahead{ 0.0f, 1.0f, 0.0f };
            const RE::NiPoint3 back{ 0.0f, -1.0f, 0.0f };
            const RE::ActorStance standing{ .stance = 0, .stanceModifier = 0, .mirrored = false };
            const auto from = a_roach.GetWorldLocation().point;
            ctx.note("from its place standing, a shot at the target / at the player / sees the target / the player",
                std::format("{} / {} / {} / {}",
                    a_controller.CheckAim(standing, from),
                    a_controller.CheckAim(standing, from, chest),
                    a_controller.CheckLOS(standing, from),
                    a_controller.CheckLOS(standing, from, chest)));
            a_controller.ForceUpdateCombatArea();
            if (aims && distance(aim, at) > 1000.0f) {
                return "GetAimLocation is far from the player";
            }
            if (!a_controller.CheckMovement(a_roach.GetWorldLocation(), 50.0f)) {
                return "the radroach's own place isn't in the area it fights in";
            }
            ctx.note("better of two directions / its own place is in its area",
                std::format("{} / {}", a_controller.ChooseBestMovementDirection(ahead, back, 0.5f), a_controller.CheckMovement(a_roach.GetWorldLocation(), 50.0f)));
            return std::nullopt;
        }

        Why sight(Context& ctx, RE::Actor& a_roach)
        {
            auto& self = player();
            const bool fights = a_roach.GetShouldAttackActor(&self, 1);
            const bool finds = a_roach.GetShouldAttackActor(&self, -1);
            ctx.note("the radroach attacks the player: in combat / found out / not in combat", std::format("{} / {} / {}", fights, finds, a_roach.GetShouldAttackActor(&self, 0)));
            if (!fights || !finds) {
                return "GetShouldAttackActor denies the player the radroach fights";
            }
            if (a_roach.GetShouldAttackActor(&a_roach, 1)) {
                return "GetShouldAttackActor has the radroach attack itself";
            }
            const auto reaction = a_roach.CalculateFactionFightReaction(&self, false);
            ctx.note("reaction worked out / kept, would help the player, a hit now would kill it",
                std::format("{} / {}, {}, {}",
                    std::to_underlying(reaction),
                    std::to_underlying(a_roach.GetFactionFightReaction(&self)),
                    a_roach.GetShouldHelp(&self),
                    a_roach.ShouldAttackKillActor(&self)));
            if (reaction != a_roach.GetFactionFightReaction(&self) || a_roach.ShouldAttackKillActor(&self)) {
                return "the reaction worked out isn't the one kept, or a radroach's bite would kill the player";
            }
            // with next to no health left the player's blow would kill the radroach, and its bite still not him
            const auto& health = *RE::ActorValue::GetSingleton()->health;
            const float taken = a_roach.GetActorValue(health) - 0.5f;
            a_roach.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, health, -taken);
            const bool playerKills = self.ShouldAttackKillActor(&a_roach);
            const bool roachKills = a_roach.ShouldAttackKillActor(&self);
            a_roach.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, health, taken);
            ctx.note("with 0.5 health left, the player would kill the radroach / it him", std::format("{} / {}", playerKills, roachKills));
            if (!playerKills || roachKills) {
                return "ShouldAttackKillActor doesn't have the player kill a radroach with 0.5 health, or has the radroach kill him";
            }
            if (a_roach.GetShouldHelp(&self)) {
                return "GetShouldHelp has the radroach help the player it fights";
            }
            return std::nullopt;
        }

        /**
         * Calls that change the fight, each by the member it changes; what is changed is put back before the probe goes on.
         */
        Why changes(Context& ctx, RE::Actor& a_roach, RE::CombatController& a_controller, RE::CombatGroup& a_group)
        {
            auto& self = player();
            const auto cached = a_controller.cacheCount;
            a_controller.CacheActorHandles();
            const bool holds = a_controller.cacheCount == cached + 1 && a_controller.cachedActor.get() == &a_roach && a_controller.cachedTarget.get() == &self;
            a_controller.UnCacheActorHandles();
            if (!holds || a_controller.cacheCount != cached || (cached == 0 && a_controller.cachedActor)) {
                return "CacheActorHandles and UnCacheActorHandles don't hold and let go of the two actors";
            }
            a_controller.PauseCombat();
            const bool paused = a_controller.ignoringCombat;
            a_controller.UnPauseCombat();
            if (!paused || a_controller.ignoringCombat) {
                return "PauseCombat and UnPauseCombat don't set and clear ignoringCombat";
            }
            const bool inactive = a_controller.inactive;
            a_controller.SetInactive(!inactive);
            const bool turned = a_controller.inactive != inactive;
            a_controller.SetInactive(inactive);
            if (!turned || a_controller.inactive != inactive) {
                return "SetInactive doesn't set inactive";
            }
            {
                const RE::BSAutoLock lock(a_controller.aimLock);
                auto* aim = a_controller.aimPointController ? a_controller.aimPointController : a_controller.aimController;
                if (aim) {
                    const RE::NiPoint3 point{ 1.0F, 2.0F, 3.0F };
                    aim->SetAim(point);
                    const bool aimed = distance(aim->aimPoint, point) < 0.001F && (aim->flags & 1) != 0;
                    aim->SetAim(self.data.location);
                    ctx.note("SetAim", aimed ? "sets the point" : "leaves the point");
                    if (!aimed) {
                        return "SetAim doesn't set the controller's aim point";
                    }
                } else {
                    ctx.note("SetAim", "not judged: the controller has no aim controller now");
                }
            }
            a_controller.UpdateCurrentCombatStyle();
            if (!a_controller.combatStyle) {
                return "UpdateCurrentCombatStyle left no combat style";
            }
            a_controller.SetTarget(&self);
            if (a_controller.target != self.GetActorHandle()) {
                return "SetTarget didn't set the target";
            }
            const auto stance = a_controller.stance;
            a_controller.ForceStance(2);
            const bool forced = a_controller.stance == 2;
            a_controller.ForceStance(stance);
            a_controller.ClearStance();
            if (!forced || a_controller.desiredStance != 0) {
                return std::format("ForceStance(2) gave {}, ClearStance left {}", forced, a_controller.desiredStance);
            }
            {
                // the target and the searching bit come from the controller; the combat style isn't touched
                constexpr std::uint32_t SEARCHING = 0x4000;
                const auto target = a_roach.currentCombatTarget;
                const auto flags = a_roach.niFlags.flags;
                auto* const style = a_controller.combatStyle;
                const bool searches = a_group.searchCount > 0;
                a_roach.currentCombatTarget = {};
                a_roach.niFlags.flags = searches ? flags & ~SEARCHING : flags | SEARCHING;
                a_controller.combatStyle = nullptr;
                a_roach.UpdateCombatData();
                const bool styleLeft = a_controller.combatStyle == nullptr;
                const bool follows = a_roach.currentCombatTarget == a_controller.target;
                const bool bit = (a_roach.niFlags.flags & SEARCHING) != 0;
                a_controller.combatStyle = style;
                a_roach.currentCombatTarget = target;
                a_roach.niFlags.flags = flags;
                ctx.note("UpdateCombatData", std::format("target follows {}, bit {} while the controller searches {}, style left alone {}", follows, bit, searches, styleLeft));
                if (!follows || bit != searches || !styleLeft) {
                    return "UpdateCombatData didn't copy the controller's target and searching, or touched the combat style";
                }
            }
            ctx.note("the group could take its own targets", std::format("{}", RE::CombatGroup::CanMergeGroups(&a_group, &a_group)));
            a_group.NotifyMemberAttacked(&a_roach, &self);
            if (!a_group.GetTargetHostile(&self) || a_group.GetTargetLastAttackTime(&self) > 1.0f) {
                return "NotifyMemberAttacked didn't make the player hostile now";
            }
            ctx.note("search / the group flees", std::format("{} / {}", a_group.searchCount, a_group.IsFleeing()));
            a_controller.ChangeStance(0);
            a_controller.ShutdownCombat();
            if (a_controller.stoppedCombat || a_controller.actor != a_roach.GetActorHandle()) {
                return "ShutdownCombat ended the fight instead of starting its behavior afresh";
            }
            a_controller.RemoveTarget(&self);
            const bool dropped = !a_group.IsTarget(&self);
            const bool again = a_group.AddTarget(&self) && a_group.IsTarget(&self);
            RE::CombatManager::GetSingleton()->StopCombatWithActor(&self);
            const bool left = !a_group.IsTarget(&self);
            const bool back = a_group.AddTarget(&self);
            if (!dropped || !again || !left || !back) {
                return std::format("the player as a target: removed {}, added {}, StopCombatWithActor {}, added {}", dropped, again, left, back);
            }
            return std::nullopt;
        }

        // =========================================================================================================
        // the fight

        struct Fight
        {
            enum class Phase : std::uint8_t
            {
                Settling,
                Disarming,
                Loading,
                Starting,
                Fighting,
                Stopping,
                Arming,
            };

            RE::ObjectRefHandle handle;
            std::vector<re::WatchSpec> specs;
            std::vector<re::Watch*> watches;
            Phase phase = Phase::Settling;
            std::uint32_t since = 0;
            std::uint32_t asked = 0;
            // the player as the probe found it, and how the fight ended
            RE::BGSObjectInstance weapon{ nullptr, nullptr };
            bool drawn = false;
            float health = 0.0f;
            Step outcome;
        };

        const RE::BGSEquipIndex MAIN_HAND{ 0 };

        /**
         * Whether the player's weapon is drawn or sheathed, with no draw or sheathe in flight.
         */
        bool isSettled()
        {
            const auto state = player().GetWeaponState();
            return state == RE::WEAPON_STATE::kSheathed || state == RE::WEAPON_STATE::kDrawn;
        }

        /**
         * Takes the held weapon out of the player's hand. A creature whose reach doesn't cover the two actors' collision
         * bodies hides from a player who holds a gun and has it in view (CombatState, VR 0x1110210), for as long as he does;
         * a radroach's reach goes with its length, which its pose at the start of the fight decides.
         */
        void disarm(Fight& a_fight)
        {
            const auto held = game::getHeldWeapon(player());
            a_fight.drawn = player().GetWeaponMagicDrawn();
            a_fight.health = player().GetActorValue(*RE::ActorValue::GetSingleton()->health);
            if (held) {
                a_fight.weapon = player().GetCurrentWeapon(MAIN_HAND);
                const RE::BGSObjectInstance instance{ held->weapon, nullptr };
                RE::ActorEquipManager::GetSingleton()->UnequipObject(&player(), &instance, 1, nullptr, static_cast<std::uint32_t>(-1), false, true, false, true, nullptr);
            }
        }

        /**
         * Gives the player back what the fight took: the weapon, drawn as it was, and the health.
         */
        Step arm(Context& ctx, Fight& a_fight)
        {
            constexpr std::uint32_t ARMING = 400;
            const auto waited = ctx.frame() - a_fight.since;
            if (a_fight.weapon.object) {
                if (!game::getHeldWeapon(player()) || !isSettled()) {
                    if (waited < ARMING) {
                        return Step::next();
                    }
                    return a_fight.outcome.outcome == Step::Outcome::Pass ? Step::fail("the player's weapon didn't come back to the hand") : a_fight.outcome;
                }
                ctx.note("the player's weapon",
                    std::format("{:08X} was away, back {} after {} frames, drawn {} (was {})",
                        a_fight.weapon.object->GetFormID(),
                        game::getHeldWeapon(player())->weapon == a_fight.weapon.object,
                        waited,
                        player().GetWeaponMagicDrawn(),
                        a_fight.drawn));
                if (player().GetWeaponMagicDrawn() != a_fight.drawn) {
                    player().DrawWeaponMagicHands(a_fight.drawn);
                }
            }
            return a_fight.outcome;
        }

        RE::ObjectRefHandle placeRoach(Context& ctx)
        {
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
                const auto* race = base ? base->GetFormRace() : nullptr;
                if (!race || race->formEditorID != std::string_view("RadRoachRace") || base->IsUnique() || base->IsEssential() || base->IsProtected()) {
                    continue;
                }
                auto at = player().data.location;
                const float heading = player().data.angle.z;
                at.x += std::sin(heading) * 300.0f;
                at.y += std::cos(heading) * 300.0f;
                at.z += 20.0f;
                // facing the player, so that it can see him
                const auto handle = f4cf::game::placeInWorld(*base, at, heading + std::numbers::pi_v<float>);
                if (const auto placed = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.ownRef(placed->GetFormID());
                }
                return handle;
            }
            return {};
        }

        /**
         * Ends the radroach and has the player armed again; the probe answers a_step once he is.
         */
        Step endFight(Context& ctx, Fight& a_fight, Step a_step)
        {
            if (const auto reference = a_fight.handle ? a_fight.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                if (auto* actor = reference->As<RE::Actor>()) {
                    actor->KillImpl(&player(), 1000.0f, true, false);
                }
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            auto* values = RE::ActorValue::GetSingleton();
            if (const float lost = a_fight.health - player().GetActorValue(*values->health); lost > 0.0f) {
                player().ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *values->health, lost);
            }
            if (a_fight.weapon.object) {
                RE::ActorEquipManager::GetSingleton()->EquipObject(&player(), a_fight.weapon, 0, 1, nullptr, false, false, false, true, false);
            }
            a_fight.outcome = std::move(a_step);
            a_fight.phase = Fight::Phase::Arming;
            a_fight.since = ctx.frame();
            return Step::next();
        }

        Step judgeFight(Context& ctx, Fight& a_fight, RE::Actor& a_roach)
        {
            auto& group = *a_roach.GetCombatGroup();
            auto& own = *a_roach.combatController;
            const std::vector<std::function<Why()>> checks{
                [&] {
                    return manager(ctx, a_roach, group);
                },
                [&] {
                    return sides(a_roach, group);
                },
                [&] {
                    return target(ctx, group);
                },
                [&] {
                    return places(ctx, a_roach, group);
                },
                [&] {
                    return controller(ctx, a_roach, own, group);
                },
                [&] {
                    return state(ctx, a_roach, own);
                },
                [&] {
                    return sight(ctx, a_roach);
                },
                [&] {
                    return changes(ctx, a_roach, own, group);
                },
                [&] {
                    return judgeJobs(ctx, a_fight.specs, a_fight.watches);
                },
            };
            for (const auto& check : checks) {
                if (const auto why = check()) {
                    return endFight(ctx, a_fight, Step::fail(*why));
                }
            }
            group.StopCombat();
            a_fight.phase = Fight::Phase::Stopping;
            a_fight.since = ctx.frame();
            return Step::next();
        }

        Step fight(Context& ctx)
        {
            constexpr std::uint32_t DISARMING = 300;
            constexpr std::uint32_t LOADING = 600;
            constexpr std::uint32_t STARTING = 1200;
            constexpr std::uint32_t AGAIN = 90;
            constexpr std::uint32_t FIGHTING = 90;
            constexpr std::uint32_t STOPPING = 120;
            auto& run = ctx.state<Fight>();
            if (ctx.step() == 0) {
                run.specs = jobSpecs();
                run.watches = installAll(ctx, run.specs);
                for (auto* watch : run.watches) {
                    watch->clear();
                }
                keepOwners(run.watches);
                return Step::next();
            }
            if (run.phase == Fight::Phase::Settling) {
                if (!isSettled() && ctx.frame() < DISARMING) {
                    return Step::next();
                }
                disarm(run);
                run.phase = Fight::Phase::Disarming;
                run.since = ctx.frame();
                return Step::next();
            }
            if (run.phase == Fight::Phase::Arming) {
                return arm(ctx, run);
            }
            if (run.phase == Fight::Phase::Disarming) {
                if (game::getHeldWeapon(player())) {
                    return ctx.frame() - run.since < DISARMING ? Step::next() : endFight(ctx, run, Step::fail("the weapon doesn't leave the player's hand"));
                }
                run.handle = placeRoach(ctx);
                run.phase = Fight::Phase::Loading;
                run.since = ctx.frame();
                return run.handle ? Step::next() : endFight(ctx, run, Step::fail("no radroach was placed"));
            }
            const auto reference = run.handle.get();
            auto* roach = reference ? reference->As<RE::Actor>() : nullptr;
            if (!roach || roach->IsDead(true)) {
                return endFight(ctx, run, Step::fail("the radroach is gone or dead before it was judged"));
            }
            const auto waited = ctx.frame() - run.since;
            switch (run.phase) {
            case Fight::Phase::Loading:
                if (!roach->Get3D() || !roach->currentProcess || !roach->currentProcess->middleHigh) {
                    return waited < LOADING ? Step::next() : endFight(ctx, run, Step::fail("the radroach's 3D or AI process never came up"));
                }
                run.phase = Fight::Phase::Starting;
                run.since = ctx.frame();
                return Step::next();
            case Fight::Phase::Starting: {
                auto* group = roach->GetCombatGroup();
                if (group && roach->combatController && group->IsTarget(&player()) && group->GetTargetKnown(&player())) {
                    run.phase = Fight::Phase::Fighting;
                    run.since = ctx.frame();
                    return Step::next();
                }
                if (waited >= STARTING) {
                    return endFight(ctx, run, Step::fail(std::format("no fight after {} tries to start one", run.asked)));
                }
                // a controller whose group hasn't detected its target starts by searching for it: detect the player first
                if (waited % AGAIN == 0) {
                    roach->ForceDetect(&player(), true, 30.0f);
                    roach->StartCombat(&player());
                    ++run.asked;
                }
                return Step::next();
            }
            case Fight::Phase::Fighting:
                if (waited < FIGHTING) {
                    return Step::next();
                }
                if (!roach->GetCombatGroup() || !roach->combatController || roach->combatController->target != player().GetActorHandle()) {
                    return waited < FIGHTING * 4 ? Step::next() : endFight(ctx, run, Step::fail("the radroach dropped the fight before it was judged"));
                }
                return judgeFight(ctx, run, *roach);
            default:
                break;
            }
            // the group's StopCombat is each member's Actor::StopCombat: the controller goes with it
            const auto* left = roach->combatController;
            const bool ended = !left || left->stoppedCombat;
            if (!ended && waited < STOPPING) {
                return Step::next();
            }
            ctx.note("frames until the fight had ended", std::to_string(waited));
            return endFight(ctx,
                run,
                ended ? Step::pass("the group, controller and state answer as the fight has them") : Step::fail("CombatGroup::StopCombat left the radroach in its fight"));
        }

        // =========================================================================================================
        // an empty group of the probe's own

        struct Empty
        {
            std::uint32_t id = 0;
        };

        Step emptyGroup(Context& ctx)
        {
            auto& run = ctx.state<Empty>();
            auto& self = player();
            auto* all = RE::CombatManager::GetSingleton();
            if (ctx.step() == 0) {
                const auto next = all->nextGroupID;
                auto* group = all->CreateCombatGroup();
                if (!group) {
                    return Step::fail("CreateCombatGroup made none");
                }
                run.id = group->id;
                const bool found = all->GetCombatGroup(run.id) == group;
                const bool empty = group->members.empty() && group->targets.empty() && !group->IsMember(&self) && !group->IsTarget(&self);
                const auto level = group->GetTargetDetectionLevel(&self);
                ctx.note("the new group",
                    std::format("id {} (next was {}), found {}, empty {}, level of no target {}, stealth points {}, last known {}, flees {}",
                        run.id,
                        next,
                        found,
                        empty,
                        level,
                        group->GetTargetStealthPoints(&self),
                        group->GetTargetLastKnownTime(&self),
                        group->IsFleeing()));
                return found && empty && level == -1000 && group->GetTargetLost(&self) && !group->GetTargetKnown(&self)
                           ? Step::next()
                           : Step::fail("an empty group doesn't answer as one without the player");
            }
            if (all->GetCombatGroup(run.id) && ctx.step() < 60) {
                return Step::next();
            }
            ctx.note("frames until it was gone", std::to_string(ctx.step()));
            return all->GetCombatGroup(run.id) ? Step::fail("the empty group is still there") : Step::pass("the manager makes, finds and deletes an empty group");
        }
    }

    REBENCH_PROBE("R23", "combat-group-empty", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "CombatManager::CreateCombatGroup and GetCombatGroup, CombatGroup's getters for an actor it doesn't know; the main loop deletes the empty group",
        },
        emptyGroup);

    REBENCH_PROBE("R23", "combat-fight", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3700,
            .description =
                "A radroach of the probe's own fights the player: CombatManager, CombatGroup, CombatController and CombatState against each other, the actors' handles and "
                "the group's entries; pause, inactive, target and last attack change; CombatGroup::StopCombat ends it. CombatGroup::Update, UpdateTarget, SetAim and "
                "AdjustAttackDamage are watched, their threads noted. The player's weapon is away for the fight: the radroach may hide from a gun",
        },
        fight);
}
