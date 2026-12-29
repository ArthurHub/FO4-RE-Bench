// What the engine's own calls change in combat: the controllers and what hangs on them, the groups, projectiles, explosions and what
// explosions break.

#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/CombatController.h"
#include "RE/Bethesda/CombatGroup.h"
#include "RE/Bethesda/CombatObject.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/Projectiles.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"

#include "core/probes/R41_common.h"
#include "core/probes/R41_table.h"

namespace re_bench::probe::r41
{
    namespace
    {
        // ----------------------------------------------------------------------------------------------------- the controller

        template <class List, class T>
        bool isIn(const List& a_list, const T* a_item)
        {
            return std::ranges::any_of(a_list, [&](const auto& a_one) {
                return std::to_address(a_one) == a_item;
            });
        }

        /**
         * The start of a row whose function puts its first argument at the end of a list of the combat controller.
         */
        template <class T, class List>
        Start putsAtEnd(List RE::CombatController::* a_list)
        {
            return [a_list](const Call& a_call) -> Judge {
                const auto& list = arg<RE::CombatController>(a_call, 0)->*a_list;
                return [&list, item = arg<T>(a_call, 1), count = list.size()](const Call&, EffectTally& a_tally) {
                    a_tally.became("the list's length", count, list.size(), count + 1);
                    a_tally.check(!list.empty() && std::to_address(list.back()) == item, "the last of the list isn't what was added");
                };
            };
        }

        Rows controllerRows()
        {
            return {
                row("CombatController::ctor", Needs::Check, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* made = arg<RE::CombatController>(a_done, 0);
                    auto* actor = arg<RE::Actor>(a_done, 1);
                    a_tally.check(a_done.result == a_done.args[0], "it doesn't answer the controller");
                    a_tally.check(actor && made->actor.get().get() == actor, [&] {
                        return std::format("its actor is {:X}, not {:X} of {} references, handle {:X}",
                            made->actor ? made->actor.get()->GetFormID() : 0,
                            actor ? actor->GetFormID() : 0,
                            actor ? actor->QRefCount() : 0,
                            made->actor.native_handle());
                    });
                    a_tally.check(made->combatGroup == arg<RE::CombatGroup>(a_done, 2), "it is in another group");
                    a_tally.check(made->state && made->inventory && made->blackboard && made->behaviorController, "a part of it is missing");
                    a_tally.check(made->defaultSelector && isIn(made->targetSelectors, made->defaultSelector.get()), "it has no selector of its own");
                })),
                row("CombatTargetSelectorStandard::ctor", Needs::Check, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* made = arg<RE::CombatTargetSelectorStandard>(a_done, 0);
                    const auto* controller = arg<RE::CombatController>(a_done, 1);
                    a_tally.check(a_done.result == a_done.args[0] && className(made) == "CombatTargetSelectorStandard", "it makes no standard selector");
                    a_tally.check(made->controller == controller && made->priority == number<std::uint32_t>(a_done, 2), "it has another controller or priority");
                    a_tally.check(controller && isIn(controller->targetSelectors, made), "its controller doesn't ask it");
                })),
                // the selectors by falling priority, and the one that chose among them
                row("CombatController::UpdateTarget",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* controller = arg<RE::CombatController>(a_call, 0);
                        return [controller, before = controller->target.native_handle()](const Call&, EffectTally& a_tally) {
                            const auto& selectors = controller->targetSelectors;
                            const bool isSorted = std::ranges::is_sorted(selectors, std::greater{}, [](const RE::CombatTargetSelector* a_one) {
                                return a_one->priority;
                            });
                            const auto* chosen = controller->targetSelector;
                            constexpr std::uint32_t ENABLED = 1;
                            a_tally.check(isSorted, "the selectors aren't in the order of their priority");
                            a_tally.check(!chosen || (isIn(selectors, chosen) && (chosen->flags & ENABLED) != 0), "one that isn't asked has chosen");
                            if (controller->target.native_handle() != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("CombatController::AddCombatObject", Needs::Change, putsAtEnd<RE::CombatObject>(&RE::CombatController::combatObjects)),
                row("CombatController::AddViewController", Needs::Change, putsAtEnd<RE::CombatViewController>(&RE::CombatController::viewControllers)),
                row("CombatController::UpdatePackageData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* controller = arg<RE::CombatController>(a_call, 0);
                        return [controller, before = controller->combatStyle](const Call&, EffectTally& a_tally) {
                            const auto actor = controller->actor.get();
                            if (!actor) {
                                return;
                            }
                            a_tally.became("the controller's combat style",
                                static_cast<const void*>(before),
                                static_cast<const void*>(controller->combatStyle),
                                static_cast<const void*>(actor->GetCombatStyle()));
                        };
                    }),
                row("CombatInventory::AddRangedWeapon",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto count = [inventory = arg<RE::CombatInventory>(a_call, 0)] {
                            std::uint32_t all = 0;
                            for (const auto& items : inventory->items) {
                                all += items.size();
                            }
                            return all;
                        };
                        return [count, before = count()](const Call& a_done, EffectTally& a_tally) {
                            // a weapon that serves for more than one purpose is in more than one list
                            const auto now = count();
                            a_tally.check(answer(a_done) ? now > before : now == before, [&] {
                                return std::format("answers {}, and its items went from {} to {}", answer(a_done), before, now);
                            });
                            if (now > before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------------- the shooting

        constexpr std::uint32_t FIRES = 0x40;
        constexpr std::uint32_t HAS_STOPPED = 0x100;

        Rows shootingRows()
        {
            return {
                row("CombatProjectileAimController::StartFiring",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(arg<RE::CombatProjectileAimController>(a_call, 0)->flags);
                        },
                        [](const std::uint32_t, const std::uint32_t a_after, const Call&) {
                            return (a_after & FIRES) != 0 && (a_after & HAS_STOPPED) == 0;
                        },
                        "the controller doesn't know that he shoots")),
                row("CombatBehaviorContextGun::StartFiring",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* context = arg<RE::CombatBehaviorContextGun>(a_call, 0);
                        const auto* aims = context->currentAimController;
                        if (!aims) {
                            return {};
                        }
                        return [aims, before = aims->flags](const Call& a_done, EffectTally& a_tally) {
                            const bool fires = (aims->flags & FIRES) != 0 && (aims->flags & HAS_STOPPED) == 0;
                            a_tally.check(answer(a_done) ? fires : aims->flags == before, "the answer and what the aim's controller knows don't fit");
                            if (aims->flags != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                // an engine invariant of a flight: along its velocity, and no further than the time allows
                row(
                    "Projectile::MoveForTime",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* shot = arg<RE::Projectile>(a_call, 0);
                        const float seconds = a_call.floats[0];
                        return [shot, seconds, before = RE::NiPoint3{ shot->data.location }, velocity = shot->velocity](const Call&, EffectTally& a_tally) {
                            const auto moved = shot->data.location - before;
                            const float way = moved.Length();
                            if (way < 1e-3F) {
                                return;
                            }
                            constexpr float GRAVITY = 1000.0F;
                            const float most = velocity.Length() * seconds * 1.05F + GRAVITY * seconds * seconds + 1.0F;
                            a_tally.check(seconds > 0.0F && way <= most, [&] {
                                return std::format("it went {:.1f} units in {:.4f} s at {:.0f} a second", way, seconds, velocity.Length());
                            });
                            a_tally.check(velocity.Length() < 1.0F || moved.Dot(velocity) > 0.0F, "it went against its velocity");
                            a_tally.changed();
                        };
                    },
                    re::WatchShape::ThisFloats),
            };
        }

        // --------------------------------------------------------------------------------------------------------- the group

        /**
         * Whether one of a group's targets, a_wanted when it isn't null, is within a radius of a place, by the targets' own places.
         */
        bool isTargetNear(const RE::CombatGroup& a_group, const RE::Actor* a_wanted, const RE::BGSWorldLocation& a_place, const float a_radius)
        {
            return std::ranges::any_of(a_group.targets, [&](const RE::CombatTarget& a_target) {
                const auto actor = a_target.actor.get();
                const auto* cell = actor ? actor->parentCell : nullptr;
                const bool isSameSpace = cell && (a_place.space == cell || a_place.space == cell->worldSpace);
                return isSameSpace && (!a_wanted || actor.get() == a_wanted) && actor->data.location.GetDistance(a_place.point) < a_radius;
            });
        }

        Rows groupRows()
        {
            return {
                row("CombatGroup::StartSearch",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* group = arg<RE::CombatGroup>(a_call, 0);
                        return [group, before = group->searchCount, since = group->searchStartedTime.timeStamp](const Call&, EffectTally& a_tally) {
                            a_tally.became("the count of the searches", before, group->searchCount, 1U);
                            a_tally.check(group->searchStartedTime.timeStamp >= since, "the search began before the last one");
                            a_tally.check(isNear(group->searchAreaUpdateTimer.startTime, group->searchStartedTime.timeStamp), "the timer of its area didn't start with it");
                        };
                    }),
                row(
                    "CombatGroup::FindTargetNearLocation",
                    Needs::BothAnswers,
                    [](const Call& a_call) -> Judge {
                        const auto* group = arg<RE::CombatGroup>(a_call, 0);
                        const auto* place = arg<RE::BGSWorldLocation>(a_call, 1);
                        return [group, place = *place, radius = a_call.floats[0], known = (a_call.args[3] & 0xFF) != 0](const Call& a_done, EffectTally& a_tally) {
                            // the first one it meets, which needn't be the nearest
                            constexpr float MARGIN = 5.0F;
                            const auto* found = reinterpret_cast<const RE::Actor*>(a_done.result);
                            if (found) {
                                a_tally.answered(true, isTargetNear(*group, found, place, radius + MARGIN), "for one that is further away, or none of the group's targets");
                            } else if (!known) {
                                a_tally.answered(false, isTargetNear(*group, nullptr, place, radius - MARGIN), "for nobody, and a target is there");
                            }
                        };
                    },
                    re::WatchShape::ThisIntFloat),
                // true: everybody who is left can attack him; those who can't have a group of their own now
                row("CombatGroup::CheckSplitGroupForTarget",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* group = arg<RE::CombatGroup>(a_call, 0);
                        auto* target = arg<RE::Actor>(a_call, 1);
                        return [group, target, before = group->members.size()](const Call& a_done, EffectTally& a_tally) {
                            const bool isOnHisSide = std::ranges::any_of(group->members, [target](const RE::CombatMember& a_member) {
                                const auto member = a_member.actor.get();
                                return member && !member->CanAttackActor(target);
                            });
                            a_tally.check(answer(a_done) == !isOnHisSide, "the answer isn't whether all who are left can attack him");
                            // a yes of a group that nobody left is what a function that does nothing could give, too
                            if (!answer(a_done) || group->members.size() != before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------------- explosions

        constexpr std::uint32_t DECALS_DONE = 1;
        constexpr std::uint32_t WANTS_DECALS = 2;
        constexpr std::uint32_t HAS_STARTED = 0x40;

        Rows explosionRows()
        {
            return {
                row("Explosion::SpawnExplosion",
                    Needs::Check,
                    [](const Call& a_call) -> Judge {
                        const auto data = *arg<RE::SpawnExplosionData>(a_call, 0);
                        return [data](const Call& a_done, EffectTally& a_tally) {
                            auto* made = reinterpret_cast<RE::Explosion*>(a_done.result);
                            a_tally.check((made != nullptr) == (data.explosion && data.cell), "an explosion without a base form or a cell, or none with both");
                            if (made) {
                                a_tally.check(static_cast<const void*>(made->GetObjectReference()) == static_cast<const RE::TESBoundObject*>(data.explosion),
                                    "it is of another base form");
                                a_tally.check(made->explodedRef.get().get() == data.exploded, "it came from another thing that blew up");
                                a_tally.check(made->data.location.GetDistance(data.origin) < 1.0F, [&] {
                                    return std::format("it was asked for at {}, it is at {}", text(data.origin), text(made->data.location));
                                });
                            }
                        };
                    }),
                row("Explosion::CreateLight",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* explosion = arg<RE::Explosion>(a_call, 0);
                        return [explosion, before = explosion->light.get()](const Call&, EffectTally& a_tally) {
                            const auto* base = static_cast<const RE::BGSExplosion*>(explosion->GetObjectReference());
                            const auto* now = explosion->light.get();
                            const bool canHave = base && base->data.light && explosion->Get3D();
                            a_tally.check(canHave || now == before, "one without a light of its own, or without 3D, got one");
                            if (now && now != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("Explosion::CheckInit3D",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional((arg<RE::Explosion>(a_call, 0)->flags & HAS_STARTED) != 0);
                        },
                        [](const bool a_before, const bool a_after, const Call& a_done) {
                            // one that has started and lost its 3D answers no
                            const bool has3D = arg<RE::Explosion>(a_done, 0)->Get3D() != nullptr;
                            return (answer(a_done) ? a_after : !a_after || !has3D) && (a_after || !a_before) && (a_before || !a_after || has3D);
                        },
                        "the answer isn't whether it has started, or it started without 3D")),
                row("Explosion::ApplyImpactDecals",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) -> std::optional<std::uint32_t> {
                            const auto* explosion = arg<RE::Explosion>(a_call, 0);
                            return explosion->parentCell ? std::optional(explosion->flags & (DECALS_DONE | WANTS_DECALS)) : std::nullopt;
                        },
                        [](const std::uint32_t a_before, const std::uint32_t a_after, const Call&) {
                            const bool wasDone = (a_before & DECALS_DONE) != 0;
                            const bool isDone = (a_after & DECALS_DONE) != 0;
                            const bool isWanted = ((a_before | a_after) & WANTS_DECALS) != 0;
                            return isDone == (wasDone || isWanted);
                        },
                        "its decals are due and not done, or no longer done")),
                row(
                    "BGSDestructibleObjectForm::DamageObject",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* form = arg<RE::BGSDestructibleObjectForm>(a_call, 0);
                        auto* reference = arg<RE::TESObjectREFR>(a_call, 1);
                        if (!reference || !reference->extraList) {
                            return {};
                        }
                        // -1 is one that nothing has damaged yet: an object has its form's health then, an actor more by his perks
                        const float left = reference->extraList->GetObjectHealth();
                        const bool isWhole = left < 0.0F;
                        const float before = !isWhole ? left : form->data ? static_cast<float>(form->data->health) : 0.0F;
                        const float damage = a_call.floats[0];
                        if (damage <= 0.0F || before <= 0.0F || (isWhole && reference->As<RE::Actor>())) {
                            return {};
                        }
                        return [reference, isWhole, before, damage](const Call&, EffectTally& a_tally) {
                            const float now = reference->extraList ? reference->extraList->GetObjectHealth() : -1.0F;
                            if (now < 0.0F) {
                                return;
                            }
                            a_tally.check(now <= before && now >= (std::max)(0.0F, before - damage) - 0.01F, [&] {
                                return std::format("the health went from {} to {} by a damage of {}", before, now, damage);
                            });
                            if (isWhole || !isNear(now, before)) {
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThisIntFloat),
            };
        }

        /**
         * All of the rows in one set, made on the thread that loads the plugin.
         */
        re::EffectWatches& watches()
        {
            static re::EffectWatches all([] {
                Rows every;
                for (auto part : { controllerRows, shootingRows, groupRows, explosionRows }) {
                    for (auto& one : part()) {
                        every.push_back(std::move(one));
                    }
                }
                return every;
            }());
            return all;
        }

        REBENCH_PROBE("R41", "combat-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description =
                    "what the engine's own calls changed in combat controllers, groups, projectiles and explosions: run it after a fight with guns, a grenade and a lost target",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& a_ctx) -> Step {
                return watches().judge(a_ctx);
            });
    }
}
