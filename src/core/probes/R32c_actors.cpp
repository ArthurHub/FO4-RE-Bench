// Round 32 (R32), third batch, functions of actors: each is asked about a settler of the probe's own, the player and everyone near,
// and its answer or effect is compared with members and functions it doesn't go through.

#include <algorithm>
#include <numbers>
#include <set>
#include <utility>

#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/Calendar.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/TESFaction.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32c_actors
{
    namespace
    {
        using namespace r32_common;

        constexpr std::uint32_t PISTOL = 0x4822;
        constexpr std::uint32_t NPC_KEYWORD = 0x13794;
        const RE::BGSEquipIndex ANY_INDEX{ static_cast<std::uint32_t>(-1) };

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        bool isNear(const float a_left, const float a_right, const float a_within = 0.01F)
        {
            return std::abs(a_left - a_right) <= a_within;
        }

        std::string both(const float a_got, const float a_want)
        {
            return std::format("{:.3f}, not {:.3f}", a_got, a_want);
        }

        /**
         * The height is the bound's times the scale. An actor in high process keeps the first answer, also when its scale or bound changes
         * after: it is emptied for one call, so that the function works it out from what they are now, and put back.
         */
        void height(Tally& a_tally, const RE::Actor& a_actor, const float a_scale)
        {
            const float want = (a_actor.GetBoundMax().z - a_actor.GetBoundMin().z) * a_scale;
            auto* high = a_actor.currentProcess->processLevel == 0 ? a_actor.currentProcess->high : nullptr;
            const float kept = high ? std::exchange(high->cachedActorHeight, 0.0F) : 0.0F;
            const float got = a_actor.GetHeight();
            const float stored = high ? high->cachedActorHeight : got;
            if (high && kept > 0.0F) {
                high->cachedActorHeight = kept;
            }
            a_tally.that(isNear(got, want, 1.0F) && isNear(stored, got), "Actor::GetHeight", [&] {
                return std::format("{}, {:.3f} stored for {:08X}, which had {:.3f}", both(got, want), stored, a_actor.GetFormID(), kept);
            });
        }

        /**
         * What holds for any actor and needs nothing done to it.
         */
        void reads(Tally& a_tally, RE::Actor& a_actor)
        {
            const float scale = a_actor.GetScale();
            if (const auto* process = a_actor.currentProcess; process && process->middleHigh && a_actor.Get3D()) {
                a_tally.that(a_actor.GetRadius() > 0.0F && a_actor.GetRadius() < 1000.0F * scale, "Actor::GetRadius", [&] {
                    return std::to_string(a_actor.GetRadius());
                });
                if (!a_actor.IsDead(true) && a_actor.knockState == 0) {
                    height(a_tally, a_actor, scale);
                }
            }
            if (auto* keyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(NPC_KEYWORD)) {
                a_tally.that(a_actor.IsNPC() == a_actor.HasKeyword(keyword, nullptr), "Actor::IsNPC", [&] {
                    return std::format("{} for {:08X}", a_actor.IsNPC(), a_actor.GetFormID());
                });
            }
            a_tally.that(a_actor.IsInCombatantFaction() == a_actor.CalculateCachedOwnerIsInCombatantFaction(), "Actor::IsInCombatantFaction");
            a_actor.equippedWeight = -1.0F;
            const float weight = a_actor.CalcEquippedWeight();
            a_tally.that(weight >= 0.0F && isNear(weight, a_actor.equippedWeight), "Actor::CalcEquippedWeight", [&] {
                return both(weight, a_actor.equippedWeight);
            });
        }

        /**
         * Which followers an actor has by its extra data, and theirs.
         */
        void followersOf(RE::Actor& a_leader, std::set<RE::Actor*>& a_found)
        {
            const auto* extra = a_leader.extraList ? a_leader.extraList->GetByType<RE::ExtraFollower>() : nullptr;
            if (!extra) {
                return;
            }
            for (const auto& follower : extra->followers) {
                const auto actor = follower.actor.get();
                if (actor && actor->currentProcess && a_found.insert(actor.get()).second) {
                    followersOf(*actor, a_found);
                }
            }
        }

        /**
         * The settler joins the player's followers in his extra data and leaves again.
         */
        void following(Tally& a_tally, RE::Actor& a_settler)
        {
            const auto handle = a_settler.GetActorHandle();
            a_tally.that(!player().IsPlayerFollower(&a_settler), "PlayerCharacter::IsPlayerFollower");
            player().extraList->AddFollower(handle, 100.0F);
            a_tally.that(player().IsPlayerFollower(&a_settler), "PlayerCharacter::IsPlayerFollower", [] {
                return std::string("no after AddFollower");
            });
            std::set<RE::Actor*> want;
            followersOf(player(), want);
            RE::BSScrapArray<RE::Actor*> got;
            player().CollectFollowers(got);
            const std::set<RE::Actor*> seen(got.begin(), got.end());
            a_tally.that(seen.contains(&a_settler) && seen.size() == got.size() && std::ranges::includes(want, seen), "Actor::CollectFollowers", [&] {
                return std::format("{} actors, {} in the extra data, the settler {}", got.size(), want.size(), seen.contains(&a_settler) ? "among them" : "missing");
            });
            player().extraList->RemoveFollower(handle);
            a_tally.that(!player().IsPlayerFollower(&a_settler), "PlayerCharacter::IsPlayerFollower", [] {
                return std::string("yes after RemoveFollower");
            });

            auto& target = a_settler.currentProcess->followTarget;
            const auto old = target;
            target = {};
            const bool before = a_settler.IsFollowingActor(&player());
            target = player().GetHandle();
            a_tally.that(!before && a_settler.IsFollowingActor(&player()), "Actor::IsFollowingActor", [&] {
                return std::format("{} without a follow target", before);
            });
            target = old;
        }

        /**
         * A bounty with a faction and the critical bar, put back.
         */
        void playersOwn(Tally& a_tally)
        {
            auto& own = player();
            const float charge = own.vatsCriticalCharge;
            own.SetVATSCriticalCharge(-5.0F);
            const bool floored = isNear(own.vatsCriticalCharge, 0.0F);
            own.SetVATSCriticalCharge(7.0F);
            const bool set = isNear(own.vatsCriticalCharge, 7.0F);
            own.SetVATSCriticalCharge(1.0e6F);
            a_tally.that(floored && set && own.vatsCriticalCharge > 7.0F && own.vatsCriticalCharge < 1.0e5F, "PlayerCharacter::SetVATSCriticalCharge", [&] {
                return std::format("floored {}, set {}, full {}", floored, set, own.vatsCriticalCharge);
            });
            own.vatsCriticalCharge = charge;

            RE::TESFaction* faction = nullptr;
            forEachForm<RE::TESFaction>([&](RE::TESFaction& a_faction) {
                if (!faction && own.GetTotalAccumulatedCrimeGold(&a_faction) == 0) {
                    faction = &a_faction;
                }
            });
            if (faction) {
                own.SetCrimeGoldValue(faction, true, 7);
                own.SetCrimeGoldValue(faction, false, 5);
                const auto total = own.GetTotalAccumulatedCrimeGold(faction);
                own.SetCrimeGoldValue(faction, true, 0);
                own.SetCrimeGoldValue(faction, false, 0);
                const auto later = own.GetTotalAccumulatedCrimeGold(faction);
                a_tally.that(total == 12 && later == 12 && own.GetCrimeGoldValue(faction) == 0, "PlayerCharacter::GetTotalAccumulatedCrimeGold", [&] {
                    return std::format("{}, not 12; {} once the bounty is paid", total, later);
                });
            }

            float heading = 9.0F;
            float looking = 9.0F;
            if (own.GetCurrentAimAngles(heading, looking)) {
                a_tally.that(isNear(heading, 0.0F) && std::abs(looking) <= std::numbers::pi_v<float>, "Actor::GetCurrentAimAngles", [&] {
                    return std::format("heading {}, looking {}", heading, looking);
                });
            }

            if (auto* caps = RE::TESForm::GetFormByID<RE::TESObjectMISC>(0xF)) {
                RE::NiPoint3 at;
                if (own.GetDropPoint(caps, at, true, false)) {
                    const auto away = at - own.data.location;
                    const float flat = std::hypot(away.x, away.y);
                    a_tally.that(flat < 500.0F && std::abs(away.z) < 500.0F, "PlayerCharacter::GetDropPoint", [&] {
                        return std::format("{:.0f} units away, {:.0f} up", flat, away.z);
                    });
                }
            }
        }

        /**
         * The reach grows with the weapon's own, by one factor for all.
         */
        void reach(Tally& a_tally, RE::Actor& a_settler)
        {
            float factor = 0.0F;
            std::uint32_t weapons = 0;
            for (auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                if (!weapon || weapon->weaponData.reach <= 0.0F || weapon->weaponData.type.get() != RE::WEAPON_TYPE::kOneHandSword || ++weapons > 20) {
                    continue;
                }
                const RE::BGSObjectInstanceT<RE::TESObjectWEAP> instance(weapon, nullptr);
                const float own = a_settler.GetAttackReach(instance) / weapon->weaponData.reach;
                if (factor <= 0.0F) {
                    factor = own;
                }
                a_tally.that(own > 0.0F && isNear(own, factor, factor * 0.01F), "Actor::GetAttackReach", [&] {
                    return both(own, factor);
                });
            }
        }

        /**
         * An ability and an addiction that the settler doesn't have, given to it.
         */
        void spells(Tally& a_tally, RE::Actor& a_settler)
        {
            auto& target = static_cast<RE::MagicTarget&>(a_settler);
            RE::AlchemyItem* chem = nullptr;
            for (auto* item : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::AlchemyItem>()) {
                if (item && item->data.addictionItem && !target.IsAddicted(item)) {
                    chem = item;
                    break;
                }
            }
            if (!chem) {
                return;
            }
            auto* addiction = chem->data.addictionItem;
            a_tally.that(!target.IsSpellTarget(addiction), "MagicTarget::IsSpellTarget");
            a_settler.ApplySpell(addiction, nullptr, nullptr);
            a_tally.that(a_settler.HasSpell(addiction), "Actor::ApplySpell", [] {
                return std::string("the addiction isn't one of the settler's spells");
            });
        }

        void spellsLater(Tally& a_tally, RE::Actor& a_settler, Context& ctx)
        {
            auto& target = static_cast<RE::MagicTarget&>(a_settler);
            for (auto* item : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::AlchemyItem>()) {
                if (!item || !item->data.addictionItem || !a_settler.HasSpell(item->data.addictionItem)) {
                    continue;
                }
                bool active = false;
                if (auto* effects = target.GetActiveEffectList()) {
                    for (const auto& effect : effects->data) {
                        active = active || (effect && effect->spell == item->data.addictionItem);
                    }
                }
                ctx.note("addiction's effect", active ? "active" : "not active");
                a_tally.that(target.IsAddicted(item) == active, "MagicTarget::IsAddicted");
                a_tally.that(target.IsSpellTarget(item->data.addictionItem) == active, "MagicTarget::IsSpellTarget");
                break;
            }
        }

        /**
         * Each keyword of an actor's active effects is found, with an item that has it.
         */
        void effectKeywords(Tally& a_tally, RE::Actor& a_actor)
        {
            auto& target = static_cast<RE::MagicTarget&>(a_actor);
            auto* effects = target.GetActiveEffectList();
            if (!effects) {
                return;
            }
            std::set<const RE::BGSKeyword*> met;
            for (const auto& effect : effects->data) {
                const auto* setting = effect && effect->effect ? effect->effect->effectSetting : nullptr;
                for (std::uint32_t i = 0; setting && i < setting->numKeywords; ++i) {
                    met.insert(setting->keywords[i]);
                }
            }
            std::uint32_t asked = 0;
            for (auto* keyword : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>()) {
                if (!keyword || (!met.contains(keyword) && ++asked > 100)) {
                    continue;
                }
                RE::MagicItem* item = nullptr;
                const bool found = target.HasEffectWithKeyword(keyword, &item);
                a_tally.that(met.contains(keyword) ? found && item : !found && !item, "MagicTarget::HasEffectWithKeyword", [&] {
                    return std::format("{} for keyword {:08X}", found, keyword->GetFormID());
                });
            }
        }

        /**
         * Caps go from the settler to the player and back, and what each carries is told apart. The note says whether HasQuestObject was
         * asked about someone with a quest's item: without one only its no is judged.
         */
        void inventory(Tally& a_tally, RE::Actor& a_settler, Context& a_ctx)
        {
            auto* caps = RE::TESForm::GetFormByID<RE::TESObjectMISC>(0xF);
            a_settler.AddObjectToContainer(caps, nullptr, 10, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            const auto his = a_settler.GetGoldAmount();
            const auto mine = player().GetGoldAmount();
            a_settler.PayGoldToContainer(&player(), 4);
            a_tally.that(a_settler.GetGoldAmount() == his - 4 && player().GetGoldAmount() == mine + 4, "TESObjectREFR::PayGoldToContainer", [&] {
                return std::format("the settler has {} of {}, the player {} of {}", a_settler.GetGoldAmount(), his, player().GetGoldAmount(), mine);
            });
            player().PayGoldToContainer(&a_settler, 4);

            for (auto* reference : { static_cast<RE::TESObjectREFR*>(&player()), static_cast<RE::TESObjectREFR*>(&a_settler) }) {
                bool quest = false;
                for (auto* list = reference->inventoryList; auto& item : list ? list->data : RE::BSTArray<RE::BGSInventoryItem>{}) {
                    std::uint32_t index = 0;
                    for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
                        const bool isQuests = stack->extra && stack->extra->HasQuestObjectAlias();
                        quest = quest || isQuests;
                        a_tally.that(item.IsQuestObject(index) == isQuests, "BGSInventoryItem::IsQuestObject", [&] {
                            return std::format("{} for stack {} of {:08X}", !isQuests, index, item.object ? item.object->GetFormID() : 0);
                        });
                    }
                }
                a_tally.that(reference->HasQuestObject() == quest, "TESObjectREFR::HasQuestObject", [&] {
                    return std::format("{} for {:08X}", !quest, reference->GetFormID());
                });
                if (reference == &player()) {
                    a_ctx.note("the player carries a quest's item", quest ? "yes" : "no");
                }
                float score = -1.0F;
                const auto best = reference->GetBestWeapon(RE::COMBAT_WEAPON_TYPE::kNone, -1, false, &score);
                const auto gun = reference->GetBestWeapon(RE::COMBAT_WEAPON_TYPE::kGun, -1, false, nullptr);
                if (auto* weapon = best.object ? best.object->As<RE::TESObjectWEAP>() : nullptr) {
                    a_tally.that(reference->GetInventoryObjectCount(weapon) > 0 && score > 0.0F, "TESObjectREFR::GetBestWeapon", [&] {
                        return std::format("{:08X}, score {}", weapon->GetFormID(), score);
                    });
                }
                if (auto* weapon = gun.object ? gun.object->As<RE::TESObjectWEAP>() : nullptr) {
                    a_tally.that(weapon->weaponData.type.get() == RE::WEAPON_TYPE::kGun && reference->GetInventoryObjectCount(weapon) > 0, "TESObjectREFR::GetBestWeapon", [&] {
                        return std::format("{:08X} is no gun of his", weapon->GetFormID());
                    });
                }
                if (reference == &a_settler) {
                    a_tally.that(gun.object != nullptr, "TESObjectREFR::GetBestWeapon", [] {
                        return std::string("not the settler's pistol");
                    });
                }
            }
            for (auto* actor : { static_cast<RE::Actor*>(&player()), &a_settler }) {
                for (std::int32_t slot = 0; actor->biped && slot < 30; ++slot) {
                    const auto* worn = actor->biped->object[slot].parent.object;
                    // the skin is on the body and not among the things he carries, which is where the function looks
                    if (!worn || worn->GetFormType() != RE::ENUM_FORM_ID::kARMO ||
                        actor->GetInventoryObjectCount(static_cast<RE::TESObjectARMO*>(const_cast<RE::TESForm*>(worn))) == 0) {
                        continue;
                    }
                    const auto got = actor->GetEquippedObject(static_cast<RE::BIPED_OBJECT>(slot), RE::ENUM_FORM_ID::kARMO);
                    a_tally.that(got.object == worn, "TESObjectREFR::GetEquippedObject", [&] {
                        return std::format("slot {}: {:08X}, not {:08X}", slot, got.object ? got.object->GetFormID() : 0, worn->GetFormID());
                    });
                }
            }
        }

        /**
         * An arm's condition goes below nothing and back.
         */
        void limbs(Tally& a_tally, RE::Actor& a_settler)
        {
            auto& arm = *RE::ActorValue::GetSingleton()->leftAttackCondition;
            const float gone = a_settler.GetActorValue(arm) + 10.0F;
            const bool before = a_settler.IsLimbCrippled(&arm);
            a_settler.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, arm, -gone, nullptr);
            const bool crippled = a_settler.IsLimbCrippled(&arm);
            a_settler.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, arm, gone, nullptr);
            a_tally.that(!before && crippled, "Actor::IsLimbCrippled", [&] {
                return std::format("{} with a whole arm, {} without condition", before, crippled);
            });
        }

        /**
         * What the player, the settler and the things near by answer to questions their own data has the answer to.
         */
        void more(Tally& a_tally, RE::Actor& a_settler)
        {
            bool tracked = false;
            for (const auto& entry : player().objectives) {
                auto* quest = entry.objective ? entry.objective->ownerQuest : nullptr;
                const bool shown = entry.enstanceState.get() == RE::QUEST_OBJECTIVE_STATE::kDisplayed;
                tracked = tracked || (quest && quest->GetActive() && (shown || quest->GetType() != RE::QUEST_TYPE::kMiscellaneous));
            }
            a_tally.that(player().HasActiveQuests() == tracked, "PlayerCharacter::HasActiveQuests", [&] {
                return std::format("{} with {} objectives", !tracked, player().objectives.size());
            });

            const auto* controller = player().currentProcess->middleHigh->charController.get();
            const bool bumps = controller && controller->bumpedBody && controller->bumpedBody != controller->supportBody;
            a_tally.that(bumps || !player().GetBumpedRef(), "PlayerCharacter::GetBumpedRef", [] {
                return std::string("a reference, with no body bumped into");
            });

            for (auto* reference : { static_cast<RE::TESObjectREFR*>(&player()), static_cast<RE::TESObjectREFR*>(&a_settler) }) {
                bool held = false;
                if (auto* list = reference->inventoryList) {
                    for (const auto& item : list->data) {
                        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                            held = held || (stack->extra && stack->extra->HasType(RE::EXTRA_DATA_TYPE::kAliasInstanceArray));
                        }
                    }
                }
                // an item of the base container that the inventory hasn't taken over yet can't be an alias's
                a_tally.that(reference->HasAliasedObject() == held, "TESObjectREFR::HasAliasedObject", [&] {
                    return std::format("{} for {:08X}", !held, reference->GetFormID());
                });
            }

            for (const auto& actor : highActors()) {
                RE::NiPointer<RE::Actor> mount;
                RE::NiPointer<RE::Actor> rider;
                const bool rides = actor->GetMount(mount);
                const bool ridden = actor->GetRider(rider);
                RE::NiPointer<RE::Actor> back;
                a_tally.that(rides == (mount != nullptr) && (!rides || (mount->GetRider(back) && back == actor)), "Actor::GetMount");
                a_tally.that(ridden == (rider != nullptr) && (!ridden || (rider->GetMount(back) && back == actor)), "Actor::GetRider");
                a_tally.isA(actor->GetFirstLocationRefType(), { "BGSLocationRefType" }, "TESObjectREFR::GetFirstLocationRefType");
            }
        }

        /**
         * Every ash and goo pile there is shares a keyword, and an actor is none.
         */
        void piles(Tally& a_tally, RE::Actor& a_settler)
        {
            std::set<const RE::BGSKeyword*> common;
            std::uint32_t count = 0;
            for (auto* object : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectACTI>()) {
                if (!object || !RE::TESObjectREFR::IsAshPile(object)) {
                    continue;
                }
                std::set<const RE::BGSKeyword*> own;
                for (std::uint32_t i = 0; i < object->numKeywords; ++i) {
                    if (count == 0 || common.contains(object->keywords[i])) {
                        own.insert(object->keywords[i]);
                    }
                }
                common = std::move(own);
                ++count;
            }
            a_tally.that(!RE::TESObjectREFR::IsAshPile(&a_settler) && count > 0 && !common.empty(), "TESObjectREFR::IsAshPile", [&] {
                return std::format("{} activators, with {} keywords in common", count, common.size());
            });
        }

        /**
         * How many effects of the settler's that end by themselves are at work: what DispelAllSpells is to end. A dispelled one stays listed until
         * the target's next update.
         */
        std::uint32_t passing(RE::Actor& a_settler)
        {
            std::uint32_t count = 0;
            if (auto* effects = static_cast<RE::MagicTarget&>(a_settler).GetActiveEffectList()) {
                for (const auto& effect : effects->data) {
                    count += effect && !effect->flags.any(RE::ActiveEffect::Flags::kDispelled) && effect->spell &&
                                     effect->spell->GetCastingType() != RE::MagicSystem::CastingType::kConstantEffect
                                 ? 1
                                 : 0;
                }
            }
            return count;
        }

        void drink(RE::Actor& a_settler)
        {
            for (auto* chem : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::AlchemyItem>()) {
                if (chem && chem->data.addictionItem) {
                    a_settler.DrinkPotion(chem, 0);
                    return;
                }
            }
        }

        void dispel(Tally& a_tally, RE::Actor& a_settler, Context& ctx)
        {
            const auto before = passing(a_settler);
            static_cast<RE::MagicTarget&>(a_settler).DispelAllSpells(true);
            const auto after = passing(a_settler);
            ctx.note("effects that pass", std::format("{}, then {}", before, after));
            if (before > 0) {
                a_tally.that(after == 0, "MagicTarget::DispelAllSpells", [&] {
                    return std::format("{} of {} effects left", after, before);
                });
            }
        }

        /**
         * The settler goes to where it was made, when it has such a place.
         */
        void home(Tally& a_tally, RE::Actor& a_settler, Context& ctx)
        {
            RE::NiPoint3 place;
            RE::NiPoint3 angle;
            RE::TESForm* location = nullptr;
            const bool known = a_settler.GetEditorLocation(place, angle, location, nullptr);
            const bool moved = a_settler.MoveToEditorLocation(nullptr, true);
            const float left = (a_settler.data.location - place).Length();
            ctx.note("editor location", std::format("{}, moved {}, {} units from it", known ? "known" : "none", moved, left));
            a_tally.that(known ? moved && left < 200.0F : !moved, "TESObjectREFR::MoveToEditorLocation", [&] {
                return std::format("{}, {} units from it", moved, left);
            });
        }

        struct Asked
        {
            RE::ObjectRefHandle handle;
            Tally tally;
            float unarmed = 0.0F;
            std::uint32_t since = 0;
            int stage = 0;
        };

        Step end(Context& ctx, Asked& a_run, Step a_step)
        {
            d_common::removeSettler(ctx, a_run.handle);
            return a_step;
        }

        Step answers(Context& ctx)
        {
            constexpr std::uint32_t LOADING = 600;
            constexpr std::uint32_t LATER = 60;
            auto& run = ctx.state<Asked>();
            auto& tally = run.tally;
            if (ctx.step() == 0) {
                run.handle = d_common::placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.handle.get();
            auto* settler = reference ? reference->As<RE::Actor>() : nullptr;
            if (!settler || settler->IsDead(true)) {
                return end(ctx, run, Step::fail("the settler is gone or dead before it was judged"));
            }
            if (!settler->Get3D() || !settler->currentProcess || !settler->currentProcess->middleHigh) {
                return ctx.step() < LOADING ? Step::next() : end(ctx, run, Step::fail("the settler never loaded"));
            }
            if (ctx.step() - run.since < LATER && run.stage > 0) {
                return Step::next();
            }
            run.since = ctx.step();
            const RE::BGSEquipIndex first{ 0 };
            switch (run.stage++) {
            case 0:
                for (const auto& actor : highActors()) {
                    reads(tally, *actor);
                    effectKeywords(tally, *actor);
                }
                following(tally, *settler);
                playersOwn(tally);
                reach(tally, *settler);
                spells(tally, *settler);
                run.unarmed = settler->CalculateDamagePerSecond(nullptr);
                tally.that(!settler->IsAttacking(ANY_INDEX) && !settler->IsRangedAttacking(ANY_INDEX), "Actor::IsAttacking");
                tally.that(!settler->IsFleeing(), "Actor::IsFleeing");
                tally.that(settler->GetCurrentTarget().get().get() == settler->currentProcess->target.get().get(), "Actor::GetCurrentTarget");
                settler->AddObjectToContainer(RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL), nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                settler->AddObjectToContainer(RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL)->weaponData.ammo, nullptr, 50, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                return Step::next();
            case 1:
                spellsLater(tally, *settler, ctx);
                inventory(tally, *settler, ctx);
                settler->EquipBestWeapon();
                return Step::next();
            case 2: {
                const auto best = settler->GetBestWeapon(RE::COMBAT_WEAPON_TYPE::kNone, -1, false, nullptr);
                limbs(tally, *settler);
                more(tally, *settler);
                piles(tally, *settler);
                drink(*settler);
                bool worn = false;
                for (const auto& item : settler->currentProcess->middleHigh->equippedItems) {
                    worn = worn || (best.object && item.item.object == best.object);
                }
                tally.that(worn, "Actor::EquipBestWeapon", [&] {
                    return std::format("the best weapon {:08X} isn't equipped", best.object ? best.object->GetFormID() : 0);
                });
                const bool equipped = settler->EquipAmmo(first);
                tally.that(equipped && settler->GetCurrentAmmo(first), "Actor::EquipAmmo", [&] {
                    return std::format("answered {}, no ammunition", equipped);
                });
                const float armed = settler->CalculateDamagePerSecond(nullptr);
                ctx.note("damage a second", std::format("{} unarmed, {} with the best weapon", run.unarmed, armed));
                tally.that(run.unarmed > 0.0F && std::isfinite(armed) && armed > run.unarmed, "Actor::CalculateDamagePerSecond", [&] {
                    return std::format("{} with the best weapon, {} without", armed, run.unarmed);
                });
                settler->currentProcess->StartCombatFleePackage(settler, &player());
                return Step::next();
            }
            default:
                // of an actor in combat it asks the combat controller, whatever his package is
                if (settler->combatController) {
                    ctx.note("fleeing by package", "not judged: the settler is in combat");
                } else {
                    tally.that(settler->IsFleeing(), "Actor::IsFleeing", [] {
                        return std::string("not with a flee package");
                    });
                }
                dispel(tally, *settler, ctx);
                home(tally, *settler, ctx);
                return end(ctx, run, tally.result(ctx));
            }
        }

        /**
         * An hour goes by on the game's calendar.
         */
        Step passTime(Context& ctx)
        {
            constexpr std::uint32_t WAIT = 120;

            struct Hours
            {
                float before = 0.0F;
            };

            auto& run = ctx.state<Hours>();
            const auto* calendar = RE::Calendar::GetSingleton();
            if (ctx.step() == 0) {
                run.before = calendar->GetHoursPassed();
                player().PassTime(2, false);
                return Step::next();
            }
            if (ctx.step() < WAIT) {
                return Step::next();
            }
            const float passed = calendar->GetHoursPassed() - run.before;
            ctx.note("hours", std::to_string(passed));
            return std::abs(passed - 2.0F) < 0.5F ? Step::pass("two hours went by") : Step::fail(std::format("{} hours went by, not 2", passed));
        }
    }

    REBENCH_PROBE("R32", "actor-functions", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1200,
            .description = "a settler of the probe's own, the player and everyone near: followers, weapons, damage, reach, caps, spells, quest items and gear by the functions "
                           "R32 adds, against members and functions they don't use",
        },
        answers);

    REBENCH_PROBE("R32", "pass-time", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .byName = true,
            .description = "PlayerCharacter::PassTime: two hours on the calendar. By name, for the world moves on by them",
        },
        passTime);
}
