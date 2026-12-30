// Round 32 (R32), third batch, the weapons of a fight: a settler of the probe's own with a pistol fights a raider, and its combat
// inventory is read, asked and told what to hold.

#include <algorithm>
#include <set>

#include "RE/Bethesda/CombatController.h"
#include "RE/Bethesda/CombatGroup.h"
#include "RE/Bethesda/CombatObject.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/TESRace.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32c_combat
{
    namespace
    {
        using namespace r32_common;

        constexpr std::uint32_t PISTOL = 0x4822;
        constexpr std::uint32_t WEAPONS = 0;
        constexpr std::size_t MAX_RANGE_SLOT = 0x06;
        constexpr std::size_t CATEGORY_SLOT = 0x14;

        template <class Result>
        Result ask(const RE::CombatInventoryItem& a_item, const std::size_t a_slot)
        {
            using Function = Result (*)(const RE::CombatInventoryItem*);
            return (*reinterpret_cast<Function* const*>(&a_item))[a_slot](&a_item);
        }

        bool isAmount(const float a_value)
        {
            return std::isfinite(a_value) && a_value >= 0.0F;
        }

        std::string named(const RE::BGSObjectInstance& a_item)
        {
            return a_item.object ? std::format("{:08X}", a_item.object->GetFormID()) : "nothing";
        }

        /**
         * Whether a race's slots have one, or what it is made of.
         */
        bool hasSlot(const RE::BSTArray<RE::EquipSlotData>& a_slots, const RE::BGSEquipSlot& a_slot, const int a_depth = 0)
        {
            if (a_slot.parentSlots.empty() || a_depth > 8) {
                return std::ranges::any_of(a_slots, [&](const auto& a_own) {
                    return a_own.equipSlot == &a_slot;
                });
            }
            const bool all = (a_slot.flags & 1) != 0;
            for (const auto* parent : a_slot.parentSlots) {
                if (parent && hasSlot(a_slots, *parent, a_depth + 1) != all) {
                    return !all;
                }
            }
            return all;
        }

        void members(Tally& a_tally, RE::Actor& a_actor, RE::CombatInventory& a_inventory)
        {
            a_tally.that(a_inventory.controller == a_actor.combatController, "CombatInventory::controller");
            const RE::BSAutoReadLock lock(a_inventory.lock);
            for (std::uint32_t category = 0; category < std::size(a_inventory.items); ++category) {
                float last = FLT_MAX;
                for (const auto& item : a_inventory.items[category]) {
                    a_tally.isA(item.get(), { "CombatInventoryItem" }, "CombatInventory::items", false);
                    a_tally.that(ask<std::uint32_t>(*item, CATEGORY_SLOT) == category, "CombatInventory::items", [&] {
                        return std::format("{} is in category {}", named(item->item), category);
                    });
                    a_tally.that(item->score <= last, "CombatInventory::items", [&] {
                        return std::format("category {} isn't sorted by score", category);
                    });
                    last = item->score;
                }
            }
            const auto* race = a_actor.race;
            a_tally.that(race && a_inventory.equipSlots && !a_inventory.equipSlots->empty() && a_inventory.equipSlots->front().equipSlot, "CombatInventory::equipSlots");
            for (const auto& equipped : a_inventory.equippedItems) {
                bool worn = false;
                for (const auto& own : a_actor.currentProcess->middleHigh->equippedItems) {
                    worn = worn || (equipped.item && own.item.object == equipped.item->item.object);
                }
                a_tally.that(worn, "CombatInventory::equippedItems", [&] {
                    return equipped.item ? named(equipped.item->item) + " isn't equipped" : std::string("null");
                });
            }
            for (const auto* set : { &a_inventory.currentEquipment, &a_inventory.desiredEquipment }) {
                std::uint16_t slots = 0;
                for (const auto& item : set->items) {
                    slots |= static_cast<std::uint16_t>(item ? item->slots >> 16 : 0);
                }
                a_tally.that(isAmount(set->score) && isAmount(set->maxRange) && isAmount(set->minimumRange), "CombatEquipment::score", [&] {
                    return std::format("score {}, range {} to {}", set->score, set->minimumRange, set->maxRange);
                });
                a_tally.that((slots & ~set->slots) == 0, "CombatEquipment::slots", [&] {
                    return std::format("{:#x}, its items take {:#x}", set->slots, slots);
                });
            }
            a_tally.that(isAmount(a_inventory.maxRange) && isAmount(a_inventory.actorExtents) && a_inventory.actorExtents > 0.0F && isAmount(a_inventory.detectionRange),
                "CombatInventory::maxRange",
                [&] {
                    return std::format("range {}, extents {}, detection {}", a_inventory.maxRange, a_inventory.actorExtents, a_inventory.detectionRange);
                });
            a_tally.that(a_inventory.effectiveDistanceMin <= a_inventory.effectiveDistanceMax, "CombatInventory::effectiveDistanceMin", [&] {
                return std::format("{} to {}", a_inventory.effectiveDistanceMin, a_inventory.effectiveDistanceMax);
            });
        }

        void answers(Tally& a_tally, RE::Actor& a_actor, RE::Actor& a_target, RE::CombatInventory& a_inventory)
        {
            auto* controller = a_inventory.controller;
            RE::CombatInventoryItem* best = nullptr;
            RE::CombatInventoryItem* furthest = nullptr;
            for (const auto& item : a_inventory.items[WEAPONS]) {
                if (!a_inventory.IsItemValid(item.get())) {
                    continue;
                }
                best = best ? best : item.get();
                if (!furthest || ask<float>(*item, MAX_RANGE_SLOT) > ask<float>(*furthest, MAX_RANGE_SLOT)) {
                    furthest = item.get();
                }
            }
            a_tally.that(best && best->score > 0.0F, "CombatInventory::IsItemValid", [] {
                return std::string("no weapon is valid");
            });
            a_tally.that(a_inventory.FindCurrentMaximumScoreItem(WEAPONS) == best, "CombatInventory::FindCurrentMaximumScoreItem");
            const auto* range = a_inventory.FindCurrentMaximumRangeItem(WEAPONS);
            a_tally.that(range && furthest && ask<float>(*range, MAX_RANGE_SLOT) >= ask<float>(*furthest, MAX_RANGE_SLOT), "CombatInventory::FindCurrentMaximumRangeItem", [&] {
                return range ? named(range->item) : std::string("none");
            });
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            for (const auto& item : a_inventory.items[WEAPONS]) {
                a_tally.that(a_inventory.HasItem(item->item), "CombatInventory::HasItem", [&] {
                    return "not " + named(item->item);
                });
                if (item->item.object == pistol) {
                    const float want = item->CalculateScore(controller);
                    const auto* data = static_cast<const RE::TESObjectWEAP::InstanceData*>(item->item.instanceData.get());
                    const float got = a_inventory.CalculateItemScore(item->item, data ? data->ammo : pistol->weaponData.ammo);
                    a_tally.that(got > 0.0F && std::abs(got - want) <= std::abs(want) * 0.05F, "CombatInventory::CalculateItemScore", [&] {
                        return std::format("{}, the item says {}", got, want);
                    });
                }
            }
            std::uint32_t asked = 0;
            for (auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                if (weapon && a_actor.GetInventoryObjectCount(weapon) == 0 && ++asked < 50) {
                    a_tally.that(!a_inventory.HasItem(RE::BGSObjectInstance(weapon, nullptr)), "CombatInventory::HasItem", [&] {
                        return std::format("says so of {:08X}", weapon->GetFormID());
                    });
                }
            }
            for (const auto* slot : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSEquipSlot>()) {
                if (slot) {
                    a_tally.that(a_inventory.CheckSlot(slot) == hasSlot(*a_inventory.equipSlots, *slot), "CombatInventory::CheckSlot", [&] {
                        return std::format("wrong for {:08X}", slot->GetFormID());
                    });
                }
            }
            a_tally.that(!a_inventory.CheckSlot(nullptr), "CombatInventory::CheckSlot");
            const float most = a_inventory.CalculateMaximumDPS(&a_target);
            a_tally.that(most > 0.0F && a_actor.CalculateDamagePerSecond(&a_target) >= most, "CombatInventory::CalculateMaximumDPS", [&] {
                return std::format("{}, the actor does {}", most, a_actor.CalculateDamagePerSecond(&a_target));
            });
            if (auto* group = a_actor.GetCombatGroup(); group && group->GetCombatTargetForActor(a_target.GetActorHandle())) {
                // Actor::CalculateGuard's mark, lent to the raider
                constexpr std::uint32_t GUARD = 1U << 30;
                const auto flags = a_target.niFlags.flags;
                a_target.niFlags.flags = flags & ~GUARD;
                const auto* without = group->IsInCombatWithGuard();
                a_target.niFlags.flags = flags | GUARD;
                const auto* with = group->IsInCombatWithGuard();
                a_target.niFlags.flags = flags;
                a_tally.that(without != &a_target && with, "CombatGroup::IsInCombatWithGuard", [&] {
                    return std::format("{} with a guard among its enemies", with ? "one" : "none");
                });
            }
        }

        bool holds(const RE::CombatInventory& a_inventory, const RE::CombatInventoryItem& a_item)
        {
            return std::ranges::any_of(a_inventory.equippedItems, [&](const auto& a_equipped) {
                return a_equipped.item.get() == &a_item;
            });
        }

        /**
         * The weapon in hand is put away and taken again.
         */
        void equips(Tally& a_tally, RE::CombatInventory& a_inventory, const RE::Actor& a_actor)
        {
            if (a_inventory.equippedItems.empty() || !a_inventory.equippedItems[0].item) {
                return;
            }
            const RE::NiPointer<RE::CombatInventoryItem> item = a_inventory.equippedItems[0].item;
            const auto slots = static_cast<std::uint16_t>(item->slots >> 16);
            std::uint32_t slot = 0;
            while (slot < 15 && !(slots & (1U << slot))) {
                ++slot;
            }
            a_inventory.Equip(slot, nullptr);
            const bool away = !holds(a_inventory, *item);
            a_inventory.Equip(slot, item.get());
            a_tally.that(away && holds(a_inventory, *item), "CombatInventory::Equip", [&] {
                return std::format("put away {}, taken again {}", away, holds(a_inventory, *item));
            });
            // for what he holds the engine asks only his animation graph, which refuses in the middle of some animations
            bool isReady = true;
            a_actor.GetGraphVariableImplBool("bEquipOk", isReady);
            const bool canEquip = a_inventory.CanEquip(slot, item.get());
            a_tally.that(canEquip == isReady, "CombatInventory::CanEquip", [&] {
                return std::format("{} for what he holds, his graph says {}", canEquip, isReady);
            });
            a_tally.that(!a_inventory.CanChangeEquipment(), "CombatInventory::CanChangeEquipment", [] {
                return std::string("yes, right after the weapon was taken");
            });
        }

        struct Gunfight
        {
            RE::ObjectRefHandle shooter;
            RE::ObjectRefHandle raider;
            Tally tally;
            float health = 0.0F;
            bool armed = false;
            std::uint32_t started = 0;
            std::uint32_t attacks = 0;
            std::uint32_t idle = 0;
            std::uint32_t drawing = 0;
        };

        Step end(Context& ctx, Gunfight& a_run, Step a_step)
        {
            RE::PlayerCharacter::GetSingleton()->SetBaseActorValue(*RE::ActorValue::GetSingleton()->health, a_run.health);
            for (auto* handle : { &a_run.shooter, &a_run.raider }) {
                if (const auto reference = *handle ? handle->get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    if (auto* actor = reference->As<RE::Actor>()) {
                        actor->StopCombat();
                    }
                }
                d_common::removeSettler(ctx, *handle);
            }
            ctx.note("frames", std::format("{} in an attack, {} not, {} between drawn and put away", a_run.attacks, a_run.idle, a_run.drawing));
            return a_step;
        }

        Step judge(Context& ctx, Gunfight& a_run)
        {
            a_run.tally.that(a_run.attacks > 0 && a_run.idle > 0, "Actor::IsRangedAttacking", [&] {
                return std::format("{} frames in an attack, {} not", a_run.attacks, a_run.idle);
            });
            return end(ctx, a_run, a_run.tally.result(ctx));
        }

        Step fight(Context& ctx)
        {
            constexpr std::uint32_t GIVEN_UP = 1200;
            constexpr std::uint32_t AGAIN = 90;
            constexpr std::uint32_t SETTLED = 120;
            constexpr std::uint32_t FIGHTING = 600;
            const RE::BGSEquipIndex any{ static_cast<std::uint32_t>(-1) };
            auto& run = ctx.state<Gunfight>();
            if (ctx.step() == 0) {
                // the raider may turn on him
                run.health = d_common::toughen(*RE::PlayerCharacter::GetSingleton());
                run.shooter = d_common::placeSettler(ctx);
                run.raider = d_common::placeSettler(ctx, d_common::RAIDER);
                return run.shooter && run.raider ? Step::next() : end(ctx, run, Step::fail("the settler and the raider weren't placed"));
            }
            const auto first = run.shooter.get();
            const auto second = run.raider.get();
            auto* shooter = first ? first->As<RE::Actor>() : nullptr;
            auto* target = second ? second->As<RE::Actor>() : nullptr;
            const bool judged = run.started && ctx.step() - run.started > SETTLED;
            if (!shooter || !target || shooter->IsDead(true) || target->IsDead(true)) {
                return judged ? judge(ctx, run) : end(ctx, run, Step::fail("the settler or the raider is gone or dead before the fight was judged"));
            }
            if (!shooter->Get3D() || !target->Get3D() || !shooter->currentProcess || !shooter->currentProcess->middleHigh) {
                return ctx.step() < GIVEN_UP ? Step::next() : end(ctx, run, Step::fail("the two never loaded"));
            }
            if (!run.armed) {
                auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                shooter->AddObjectToContainer(gun, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                shooter->AddObjectToContainer(gun->weaponData.ammo, nullptr, 100, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                d_common::toughen(*shooter);
                d_common::toughen(*target);
                run.armed = true;
                return Step::next();
            }
            auto* controller = shooter->combatController;
            if (!controller || !controller->inventory || !controller->startedCombat) {
                if (ctx.step() % AGAIN == 0) {
                    shooter->ForceDetect(target, true, 30.0F);
                    shooter->StartCombat(target);
                }
                return ctx.step() < GIVEN_UP ? Step::next() : end(ctx, run, Step::fail("the settler never got into the fight"));
            }
            if (run.started == 0) {
                run.started = ctx.step();
            }
            const bool attacking = shooter->IsAttacking(any);
            const bool shooting = shooter->IsRangedAttacking(any);
            run.tally.that(attacking || !shooting, "Actor::IsAttacking", [] {
                return std::string("shooting and not attacking");
            });
            const auto state = shooter->weaponState;
            const bool isBetween = state != RE::WEAPON_STATE::kSheathed && state != RE::WEAPON_STATE::kDrawn;
            run.tally.that(!isBetween || !shooter->CanMeleeAttack(), "Actor::CanMeleeAttack", [] {
                return std::string("yes while the weapon is drawn or put away");
            });
            run.drawing += isBetween ? 1 : 0;
            ++(shooting ? run.attacks : run.idle);
            const auto frames = ctx.step() - run.started;
            if (frames == SETTLED) {
                members(run.tally, *shooter, *controller->inventory);
                answers(run.tally, *shooter, *target, *controller->inventory);
            } else if (frames == FIGHTING) {
                members(run.tally, *shooter, *controller->inventory);
                equips(run.tally, *controller->inventory, *shooter);
                return judge(ctx, run);
            }
            return Step::next();
        }
    }

    REBENCH_PROBE("R32", "combat-inventory", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1900,
            .description =
                "a settler with a pistol fights a raider, both the probe's own: the members of its combat inventory against its gear, and what the inventory's functions answer "
                "against its items",
        },
        fight);
}
