// Round 26 (R26), items and hits: a settler of the probe's own given items, effects, art, hits and actions through the
// round's bindings, and a destructible object of its own damaged, each read back in a member or through another binding.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSDefaultObjectManager.h"
#include "RE/Bethesda/BGSSynchronizedAnimationManager.h"
#include "RE/Bethesda/BSTempEffect.h"
#include "RE/Bethesda/CombatController.h"
#include "RE/Bethesda/FormFactory.h"
#include "RE/Bethesda/PlayerControls.h"
#include "RE/Bethesda/Projectiles.h"
#include "RE/Bethesda/Utilities.h"

#include "core/common/CommonUtils.h"
#include "core/game/Inventory.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::r26_items
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;
        using r26_common::isNear;

        constexpr std::uint32_t BOBBY_PIN = 0xA;
        constexpr std::uint32_t GUN = 0x4822;
        constexpr std::uint32_t MED_X = 0x33779;
        constexpr auto INSTANT = static_cast<RE::MagicSystem::CastingSource>(3);

        struct Run
        {
            RE::ObjectRefHandle settler;
            RE::ObjectRefHandle other;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            RE::BGSArtObject* art = nullptr;
            Checks checks;
        };

        Step finish(Context& ctx, Run& a_run, std::optional<Step> a_outcome = std::nullopt)
        {
            a_run.checks.report(ctx);
            removeSettler(ctx, a_run.settler);
            removeSettler(ctx, a_run.other);
            return a_outcome ? *a_outcome : a_run.checks.result();
        }

        RE::Actor* ready(const RE::NiPointer<RE::TESObjectREFR>& a_reference)
        {
            auto* actor = a_reference ? a_reference->As<RE::Actor>() : nullptr;
            return actor && actor->Get3D() && actor->currentProcess && actor->currentProcess->middleHigh ? actor : nullptr;
        }

        std::uint32_t itemsOf(const RE::Actor& a_actor)
        {
            std::uint32_t total = 0;
            if (a_actor.inventoryList) {
                for (const auto& item : a_actor.inventoryList->data) {
                    for (const auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                        total += stack->count;
                    }
                }
            }
            return total;
        }

        // ------------------------------------------------------------------------------------------------- inventory

        /**
         * The settler's own inventory: what the two adding functions put there, the stack's temporary flag, the item the player
         * may take, the cached weight, and the death item of his base (a leveled list lent to it for the call).
         */
        void checkInventory(Checks& a_checks, RE::Actor& a_actor, RE::PlayerCharacter& a_player)
        {
            auto* pin = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
            const auto count = [&] {
                return a_actor.GetInventoryObjectCount(pin);
            };
            const auto before = count();
            a_actor.AddBoundObjectItem(pin, RE::BSTSmartPointer<RE::ExtraDataList>{}, 3, nullptr);
            const auto bound = count();
            a_checks.that(bound == before + 3, "TESObjectREFR::AddBoundObjectItem", std::format("{} to {}", before, bound));

            f4cf::game::addToInventory(a_player, *pin, 2);
            const auto* own = a_player.GetInventoryItem(pin);
            if (own && own->stackData) {
                RE::BGSInventoryItem item;
                item.object = pin;
                own->stackData->MakeDeepCopy(item.stackData);
                const auto copied = item.stackData ? item.stackData->count : 0U;
                a_actor.AddTemporaryInventoryItem(item);
                const auto after = count();
                bool temporary = false;
                if (const auto* added = a_actor.GetInventoryItem(pin)) {
                    for (const auto* stack = added->stackData.get(); stack; stack = stack->nextStack.get()) {
                        temporary = temporary || stack->flags.any(RE::BGSInventoryItem::Stack::Flag::kTemporary);
                    }
                }
                a_checks.that(copied > 0 && after == bound + copied && temporary,
                    "TESObjectREFR::AddTemporaryInventoryItem",
                    std::format("{} and {} copied make {}, a temporary stack {}", bound, copied, after, temporary));
            } else {
                a_checks.that(false, "TESObjectREFR::AddTemporaryInventoryItem", "the player got no bobby pins to copy");
            }

            constexpr std::uint32_t NOT_PLAYABLE = 1 << 2;
            if (const auto* item = a_actor.GetInventoryItem(pin)) {
                const bool playable = item->CanBePickedUp();
                pin->formFlags |= NOT_PLAYABLE;
                const bool unplayable = item->CanBePickedUp();
                pin->formFlags &= ~NOT_PLAYABLE;
                a_checks.that(playable && !unplayable, "BGSInventoryItem::CanBePickedUp", std::format("{}, {} when not playable", playable, unplayable));
            }

            auto& list = *a_actor.inventoryList;
            list.cachedWeight = 12.0F;
            list.SetCachedWeightDirty();
            const float dirty = list.cachedWeight;
            a_checks.that(isNear(dirty, -1.0F, 0.001F), "BGSInventoryList::SetCachedWeightDirty", std::format("{}", dirty));

            auto* npc = a_actor.GetNPC();
            auto* death = npc->deathItem;
            const auto had = itemsOf(a_actor);
            auto got = had;
            std::uint32_t listID = 0;
            for (auto* form : RE::TESDataHandler::GetSingleton()->formArrays[std::to_underlying(RE::ENUM_FORM_ID::kLVLI)]) {
                if (!form || got > had) {
                    break;
                }
                npc->deathItem = reinterpret_cast<RE::TESLevItem*>(form);
                a_actor.AddDeathItems();
                got = itemsOf(a_actor);
                listID = form->GetFormID();
            }
            npc->deathItem = nullptr;
            const auto full = itemsOf(a_actor);
            a_actor.AddDeathItems();
            const auto none = itemsOf(a_actor);
            npc->deathItem = death;
            a_checks.that(got > had && none == full, "Actor::AddDeathItems", std::format("{} items to {} with list {:08X}, {} to {} without one", had, got, listID, full, none));
        }

        /**
         * What the settler's extra data keeps as his packages' start, his 3D's collision, and the first actor of his base.
         */
        void checkReference(Checks& a_checks, RE::Actor& a_actor)
        {
            const RE::NiPoint3 at{ 11.0F, 22.0F, 33.0F };
            a_actor.SetPackageStartLocation(nullptr, a_actor.parentCell, at, 1.5F);
            const auto* extra = a_actor.extraList->GetByType<RE::ExtraPackageStartLocation>();

            struct Start
            {
                RE::TESForm* place = nullptr;
                RE::NiPoint3 position;
                float angle = 0.0F;
            };

            static_assert(sizeof(Start) == sizeof(RE::ExtraPackageStartLocation) - offsetof(RE::ExtraPackageStartLocation, worldOrCell));
            Start start;
            if (extra) {
                std::memcpy(static_cast<void*>(&start), &extra->worldOrCell, sizeof(start));
            }
            a_checks.that(extra && start.place == a_actor.parentCell && isNear(start.position.x, at.x, 0.01F) && isNear(start.position.z, at.z, 0.01F) &&
                              isNear(start.angle, 1.5F, 0.01F),
                "TESObjectREFR::SetPackageStartLocation",
                std::format("extra {}, the cell {}, {} {} {} at {}",
                    extra != nullptr,
                    start.place == a_actor.parentCell,
                    start.position.x,
                    start.position.y,
                    start.position.z,
                    start.angle));

            constexpr std::uint16_t NO_COLLISION = 1 << 11;
            auto& flags = a_actor.loadedData->flags;
            const auto kept = flags;
            const bool before = a_actor.GetNoCollision();
            flags = static_cast<std::uint16_t>(flags | NO_COLLISION);
            const bool off = a_actor.GetNoCollision();
            flags = kept;
            a_checks.that(!before && off, "TESObjectREFR::GetNoCollision", std::format("{}, {} with the 3D's flag", before, off));

            auto* lists = RE::ProcessLists::GetSingleton();
            auto* npc = a_actor.GetNPC();
            const auto found = lists->GetActorRefInHigh(npc, true);
            const auto reference = found ? found.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto* same = reference ? reference->As<RE::Actor>() : nullptr;
            auto* factory = RE::ConcreteFormFactory<RE::TESNPC>::GetFormFactory();
            auto* absent = factory ? factory->Create() : nullptr;
            const bool nobody = absent && !lists->GetActorRefInHigh(absent, true);
            a_checks.that(same && same->GetNPC() == npc && nobody,
                "ProcessLists::GetActorRefInHigh",
                std::format("one of his base {}, none of a new one {}", same != nullptr, nobody));
        }

        RE::ActiveEffect* effectOf(RE::Actor& a_actor, const RE::MagicItem* a_item)
        {
            if (auto* list = a_actor.GetActiveEffectList()) {
                for (const auto& effect : list->data) {
                    if (effect && effect->spell == a_item && !effect->flags.any(RE::ActiveEffect::Flags::kDispelled)) {
                        return effect.get();
                    }
                }
            }
            return nullptr;
        }

        RE::ModelReferenceEffect* artOf(const RE::ObjectRefHandle& a_target, const RE::BGSArtObject* a_art)
        {
            RE::ModelReferenceEffect* found = nullptr;
            RE::ProcessLists::GetSingleton()->ForEachModelEffect([&](RE::ModelReferenceEffect* a_effect) {
                if (a_effect->target == a_target && a_effect->artObject == a_art && !a_effect->finished) {
                    found = a_effect;
                    return RE::BSContainer::ForEachResult::kStop;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return found;
        }

        RE::BGSArtObject* hitArt()
        {
            for (auto* art : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSArtObject>()) {
                const std::string_view model = art && art->GetModel() ? art->GetModel() : "";
                if (art && art->data.artType.underlying() == 1 && !model.empty()) {
                    return art;
                }
            }
            return nullptr;
        }

        /**
         * An art object put on the settler and ended, then the same one as what his crippled arm shows. The effects show up some
         * frames after the calls: one step of it, false when all is judged.
         */
        bool artStep(Run& a_run, const std::uint32_t a_frame, RE::Actor& a_actor)
        {
            constexpr std::uint32_t PATIENCE = 120;
            auto* lists = RE::ProcessLists::GetSingleton();
            const auto waited = a_frame - a_run.since;
            const auto next = [&] {
                ++a_run.phase;
                a_run.since = a_frame;
                return true;
            };
            switch (a_run.phase) {
            case 2:
                a_run.art = hitArt();
                if (!a_run.art) {
                    a_run.checks.that(false, "ProcessLists::FinishModelEffect", "no hit art");
                    return false;
                }
                a_actor.ApplyArtObject(a_run.art);
                return next();
            case 3: {
                const auto* applied = artOf(a_run.settler, a_run.art);
                if (!applied && waited < PATIENCE) {
                    return true;
                }
                lists->FinishModelEffect(&a_actor, a_run.art);
                const bool ended = applied && applied->finished;
                a_run.checks.that(ended && !artOf(a_run.settler, a_run.art),
                    "ProcessLists::FinishModelEffect",
                    std::format("{:08X} on him {} after {} frames, finished {}", a_run.art->GetFormID(), applied != nullptr, waited, ended));
                return next();
            }
            case 4: {
                auto* parts = a_actor.GetBodyPartData();
                auto* arm = parts ? parts->GetBodyPart(static_cast<RE::BGSBodyPartDefs::LIMB_ENUM>(6)) : nullptr;
                if (!arm) {
                    a_run.checks.that(false, "Actor::OnCrippleLimb", "no left arm");
                    return false;
                }
                auto* own = arm->data.artObject;
                arm->data.artObject = a_run.art;
                a_actor.OnCrippleLimb(arm);
                arm->data.artObject = own;
                return next();
            }
            default: {
                const bool shown = artOf(a_run.settler, a_run.art) != nullptr;
                if (!shown && waited < PATIENCE) {
                    return true;
                }
                a_run.checks.that(shown, "Actor::OnCrippleLimb", std::format("the arm's art on him {} after {} frames", shown, waited));
                lists->FinishModelEffect(&a_actor, a_run.art);
                return false;
            }
            }
        }

        /**
         * A hit of an explosion on the settler at two multipliers, the head's own multiplier, and what a mine makes of him.
         */
        void checkHits(Checks& a_checks, RE::Actor& a_actor, RE::PlayerCharacter& a_player)
        {
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(GUN);
            const RE::BGSObjectInstanceT<RE::TESObjectWEAP> weapon(gun, nullptr);
            RE::BGSExplosion* explosion = nullptr;
            for (auto* form : RE::TESDataHandler::GetSingleton()->formArrays[std::to_underlying(RE::ENUM_FORM_ID::kEXPL)]) {
                if (form) {
                    explosion = reinterpret_cast<RE::BGSExplosion*>(form);
                    break;
                }
            }
            RE::ScopedHitData once;
            RE::ScopedHitData twice;
            once->InitializeExplosionData(nullptr, &a_actor, weapon, *explosion, 40.0F, 1.0F);
            twice->InitializeExplosionData(nullptr, &a_actor, weapon, *explosion, 40.0F, 2.0F);
            const bool marked = once->flags.any(RE::HitData::Flag::kExplosion) && once->target == a_actor.GetActorHandle() && !once->aggressor && once->weapon.object == gun;
            a_checks.that(marked && once->healthDamage > 0.0F && twice->healthDamage > once->healthDamage,
                "HitData::InitializeExplosionData",
                std::format("marked {}, {} of 40, {} at twice; physical {} and {}", marked, once->healthDamage, twice->healthDamage, once->physicalDamage, twice->physicalDamage));

            {
                const r26_common::Listener<RE::TESHitEvent> heard(RE::TESHitEvent::GetEventSource(), [&](const RE::TESHitEvent& a_event) {
                    return a_event.usesHitData && a_event.target.get() == &a_actor && isNear(a_event.hitData.healthDamage, once->healthDamage, 0.01F);
                });
                RE::TESObjectREFR_Events::SendHit(*once);
                a_checks.that(heard.seen() == 1, "TESObjectREFR_Events::SendHit (HitData)", std::format("{} events with its target and damage", heard.seen()));
            }

            constexpr auto HEAD = static_cast<RE::BGSBodyPartDefs::LIMB_ENUM>(1);
            auto* parts = a_actor.GetBodyPartData();
            const auto* head = parts ? parts->GetBodyPart(HEAD) : nullptr;
            RE::ScopedHitData hit;
            hit->target = a_actor.GetActorHandle();
            hit->healthDamage = 10.0F;
            hit->targetedLimbDamage = 4.0F;
            hit->damageLimb = static_cast<RE::BGSBodyPartDefs::LIMB_ENUM>(-1);
            hit->MultLimbDamage();
            const float unhit = hit->healthDamage;
            hit->damageLimb = HEAD;
            hit->MultLimbDamage();
            const float mult = head ? head->data.damageMult : 0.0F;
            a_checks.that(head && isNear(unhit, 10.0F, 0.01F) && isNear(hit->healthDamage, 10.0F * mult, 0.01F) && isNear(hit->targetedLimbDamage, 4.0F * mult, 0.01F),
                "HitData::MultLimbDamage",
                std::format("{} without a limb, {} and {} on the head, whose part says {}", unhit, hit->healthDamage, hit->targetedLimbDamage, mult));

            // The function reads the mine's shooter and calls nothing of it.
            alignas(16) std::array<std::byte, sizeof(RE::Projectile)> memory{};
            auto& mine = *reinterpret_cast<RE::Projectile*>(memory.data());
            auto& factions = a_actor.GetNPC()->factions;
            auto* faction = factions.empty() ? nullptr : factions[0].faction;
            const bool nobody = mine.GetMineReactsToTarget(nullptr, &a_player, nullptr);
            const bool stranger = mine.GetMineReactsToTarget(&a_actor, &a_player, nullptr);
            const bool own = faction && mine.GetMineReactsToTarget(&a_actor, &a_player, faction);
            mine.shooter = a_actor.GetHandle();
            const bool shooter = mine.GetMineReactsToTarget(&a_actor, &a_player, nullptr);
            a_checks.that(!nobody && stranger && !own && !shooter,
                "Projectile::GetMineReactsToTarget",
                std::format("nobody {}, a stranger {}, one of the faction {:08X} {}, its shooter {}", nobody, stranger, faction ? faction->GetFormID() : 0, own, shooter));
        }

        /**
         * The way from the player to the settler is free of what stops a walker; the way into the ground isn't.
         */
        void checkSight(Checks& a_checks, RE::Actor& a_actor, RE::PlayerCharacter& a_player)
        {
            RE::NiPoint3 from = a_player.data.location;
            RE::NiPoint3 to = a_actor.data.location;
            from.z += 70.0F;
            to.z += 70.0F;
            RE::NiPoint3 down = from;
            down.z -= 600.0F;
            RE::NiPoint3 at{};
            RE::TESObjectREFR* hit = nullptr;
            float fraction = -1.0F;
            const bool open = RE::CombatUtilities::CalculateMovementLOS(a_player, a_actor, from, to, nullptr, nullptr, nullptr);
            const bool ground = RE::CombatUtilities::CalculateMovementLOS(a_player, a_actor, from, down, &at, &hit, &fraction);
            a_checks.that(open && !ground && fraction > 0.0F && fraction < 1.0F && isNear(at.z, from.z - 600.0F * fraction, 2.0F),
                "CombatUtilities::CalculateMovementLOS",
                std::format("to him {}, into the ground {} at {} of the way, z {} from {}", open, ground, fraction, at.z, from.z));
        }

        Step items(Context& ctx)
        {
            auto& run = ctx.state<Run>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.settler.get();
            auto* actor = ready(reference);
            if (!actor || ctx.step() < 40) {
                return ctx.step() < 400 ? Step::next() : finish(ctx, run, Step::fail("the settler's 3D never loaded"));
            }
            auto* medX = RE::TESForm::GetFormByID<RE::AlchemyItem>(MED_X);
            if (run.phase == 0) {
                checkInventory(run.checks, *actor, player);
                checkReference(run.checks, *actor);
                checkSight(run.checks, *actor, player);
                checkHits(run.checks, *actor, player);
                actor->GetMagicCaster(INSTANT)->CastSpellImmediate(medX, true, actor, 1.0F, false, 0.0F, actor);
                run.phase = 1;
                run.since = ctx.step();
                return Step::next();
            }
            if (run.phase == 1) {
                auto* effect = effectOf(*actor, medX);
                if (!effect && ctx.step() - run.since < 60) {
                    return Step::next();
                }
                if (effect) {
                    auto* pin = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
                    auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(GUN);
                    effect->source = pin;
                    const RE::BSTSmartPointer<RE::ActiveEffect> kept{ effect };
                    actor->GetMagicTarget()->DispelFromSource(gun, false);
                    const bool stays = !effect->flags.any(RE::ActiveEffect::Flags::kDispelled);
                    actor->GetMagicTarget()->DispelFromSource(pin, false);
                    const bool gone = effect->flags.any(RE::ActiveEffect::Flags::kDispelled);
                    run.checks.that(stays && gone, "MagicTarget::DispelFromSource", std::format("another's leaves it {}, its own ends it {}", stays, gone));
                } else {
                    run.checks.that(false, "MagicTarget::DispelFromSource", "Med-X put no effect on the settler");
                }
                run.phase = 2;
                run.since = ctx.step();
                return Step::next();
            }
            return artStep(run, ctx.step(), *actor) ? Step::next() : finish(ctx, run);
        }

        REBENCH_PROBE("R26", "items-settler", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description = "a settler of its own: items added to him, his death items, package start, collision flag, effects dispelled by their source, hit art, a hit "
                               "of an explosion and on the head, a mine's answer, and a walker's line of sight",
            },
            [](Context& ctx) -> Step {
                return items(ctx);
            });

        // ------------------------------------------------------------------------------------------------- the gun

        RE::AimModel* aimModelOf(RE::Actor& a_actor)
        {
            for (const auto& item : a_actor.currentProcess->middleHigh->equippedItems) {
                if (item.item.object && item.item.object->GetFormType() == RE::ENUM_FORM_ID::kWEAP && item.data) {
                    return static_cast<RE::EquippedWeaponData*>(item.data.get())->aimModel;
                }
            }
            return nullptr;
        }

        enum class How
        {
            kPlain,
            kGetFile,
            kWithFile
        };

        struct GunRun : Run
        {
            RE::BSFixedString file;
            RE::BSFixedString event;
        };

        /**
         * One action. The file and the animation event it resolved to are given by kGetFile; kWithFile takes them, as the engine
         * does from an idle: it plays nothing without an event.
         */
        bool act(RE::Actor& a_actor, const RE::DEFAULT_OBJECT a_action, const How a_how, GunRun& a_run)
        {
            auto* action = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject<RE::BGSAction>(a_action);
            if (!action) {
                return false;
            }
            RE::ScopedActionData data(RE::ActionInput::ACTIONPRIORITY::kTry, &a_actor, action);
            switch (a_how) {
            case How::kPlain:
                return RE::BGSAnimationSystemUtils::RunActionOnActor(a_actor, *data.get(), false);
            case How::kGetFile: {
                const bool ran = RE::BGSAnimationSystemUtils::RunActionOnActorGetFile(a_actor, *data.get(), a_run.file, false);
                a_run.event = data->animEvent;
                return ran;
            }
            default:
                data->animEvent = a_run.event;
                return RE::BGSAnimationSystemUtils::RunActionOnActor(a_actor, *data.get(), a_run.file);
            }
        }

        /**
         * One shot of the settler's aim model, and the animation subgraphs he has loaded.
         */
        void checkDrawn(Checks& a_checks, RE::Actor& a_actor)
        {
            if (auto* aim = aimModelOf(a_actor)) {
                const auto shots = aim->continuousShots;
                const auto recoil = aim->targetRecoilHead;
                const float cone = aim->fireConeSize;
                aim->lastShotDeltaMs = 500.0F;
                aim->OnFire();
                a_checks.that(common::fEqual(aim->lastShotDeltaMs, 0.0F) && aim->fireConeSize >= cone,
                    "AimModel::OnFire",
                    std::format("shots {} to {}, cone {} to {}, recoil {} {} to {} {}",
                        shots,
                        aim->continuousShots,
                        cone,
                        aim->fireConeSize,
                        recoil.x,
                        recoil.y,
                        aim->targetRecoilHead.x,
                        aim->targetRecoilHead.y));
            } else {
                a_checks.that(false, "AimModel::OnFire", "the gun has no aim model");
            }

            RE::BSTSmallArray<RE::SubgraphHandle, 2> none;
            auto priority = static_cast<RE::IO_TASK_PRIORITY>(0);
            const bool empty = RE::BGSAnimationSystemUtils::IsAnimationSubGraphLoaded(a_actor, none, priority);
            int loaded = 0;
            int handles = 0;
            for (auto& set : a_actor.currentProcess->middleHigh->subGraphHandles) {
                ++handles;
                loaded += RE::BGSAnimationSystemUtils::IsAnimationSubGraphLoaded(a_actor, set, priority) ? 1 : 0;
            }
            a_checks.that(empty && loaded == handles, "BGSAnimationSystemUtils::IsAnimationSubGraphLoaded", std::format("{} for none, {} of his {} sets", empty, loaded, handles));
        }

        /**
         * A settler with a pistol: drawn by the action, by the function that gives the file, and once more with that file, and put
         * away in between (a sheathe can take more than a second); his gun's aim model fired once; and what he wears reset.
         */
        Step gun(Context& ctx)
        {
            auto& run = ctx.state<GunRun>();
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.settler.get();
            auto* actor = ready(reference);
            if (!actor || ctx.step() < 40) {
                return ctx.step() < 400 ? Step::next() : finish(ctx, run, Step::fail("the settler's 3D never loaded"));
            }
            const bool drawn = actor->GetWeaponMagicDrawn();
            const auto waited = ctx.step() - run.since;
            const auto next = [&] {
                ++run.phase;
                run.since = ctx.step();
                return Step::next();
            };
            constexpr std::uint32_t PATIENCE = 400;
            using enum RE::DEFAULT_OBJECT;
            // The graph refuses an action while the last one's animation still runs: asked each frame until it takes it.
            const auto step = [&](const RE::DEFAULT_OBJECT a_action, const How a_how, const std::string_view a_binding) {
                const bool wasRight = drawn == (a_action == kActionSheath);
                const bool ran = wasRight && act(*actor, a_action, a_how, run);
                if (wasRight && !ran && waited < PATIENCE) {
                    return Step::next();
                }
                run.checks.that(ran,
                    std::format("{} ({})", a_binding, a_action == kActionDraw ? "draw" : "sheathe"),
                    std::format("accepted {} after {} frames, the gun was out {}, file '{}', event '{}'", ran, waited, drawn, run.file.c_str(), run.event.c_str()));
                return next();
            };
            const auto judge = [&](const bool a_out, const std::string_view a_binding) {
                if (drawn != a_out && waited < PATIENCE) {
                    return Step::next();
                }
                run.checks.that(drawn == a_out, a_binding, std::format("the gun is out {} after {} frames", drawn, waited));
                return next();
            };
            constexpr std::string_view PLAIN = "BGSAnimationSystemUtils::RunActionOnActor";
            constexpr std::string_view GET_FILE = "BGSAnimationSystemUtils::RunActionOnActorGetFile";
            constexpr std::string_view WITH_FILE = "BGSAnimationSystemUtils::RunActionOnActor (a file)";
            switch (run.phase) {
            case 0: {
                auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(GUN);
                actor->AddObjectToContainer(pistol, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                RE::ActorEquipManager::GetSingleton()->EquipObject(actor, RE::BGSObjectInstance{ pistol, nullptr }, 0, 1, nullptr, false, false, false, true, false);
                return next();
            }
            case 1:
                return waited < 60 ? Step::next() : step(kActionDraw, How::kPlain, PLAIN);
            case 2:
                return judge(true, PLAIN);
            case 3:
                checkDrawn(run.checks, *actor);
                actor->DrawWeaponMagicHands(false);
                return next();
            case 4:
                return waited < 90 || (drawn && waited < PATIENCE) ? Step::next() : step(kActionDraw, How::kGetFile, GET_FILE);
            case 5:
                return judge(true, GET_FILE);
            case 6:
                actor->DrawWeaponMagicHands(false);
                return next();
            case 7:
                return waited < 90 || (drawn && waited < PATIENCE) ? Step::next() : step(kActionDraw, How::kWithFile, WITH_FILE);
            case 8:
                return judge(true, WITH_FILE);
            default: {
                auto& update = actor->currentProcess->middleHigh->update3DModel;
                const auto before = update;
                actor->currentProcess->ProcessRemoveWorn(actor, false);
                const auto after = update;
                run.checks.that((after & 1) != 0, "AIProcess::ProcessRemoveWorn", std::format("the 3D update flags go from {:X} to {:X}", before, after));
                return finish(ctx, run);
            }
            }
        }

        REBENCH_PROBE("R26", "items-gun", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1600,
                .description = "a settler of its own draws a pistol by both RunActionOnActor and RunActionOnActorGetFile, fires its aim model once, and has what he wears reset",
            },
            [](Context& ctx) -> Step {
                return gun(ctx);
            });

        // ------------------------------------------------------------------------------------------------- a paired scene

        /**
         * Two settlers in a scene the game's manager makes for two (what it does for a paired idle), with their places in it
         * filled here at the engine's offsets: RemoveScenesContainingReference of the player leaves it, of one settler ends it.
         */
        Step scene(Context& ctx)
        {
            auto& run = ctx.state<Run>();
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                run.other = placeSettler(ctx);
                return run.settler && run.other ? Step::next() : finish(ctx, run, Step::fail("the settlers weren't placed"));
            }
            const auto* first = ready(run.settler.get());
            const auto* second = ready(run.other.get());
            if (!first || !second || ctx.step() < 60) {
                return ctx.step() < 400 ? Step::next() : finish(ctx, run, Step::fail("the settlers' 3D never loaded"));
            }

            struct Character
            {
                std::array<std::byte, 0x108> unk000{};
                RE::ObjectRefHandle actor; // 108
                std::array<std::byte, 0x36> unk10C{}; // 10C
                bool isIn = false; // 142
                std::array<std::byte, 0xD> unk143{}; // 143
            };

            static_assert(sizeof(Character) == 0x150 && offsetof(Character, actor) == 0x108 && offsetof(Character, isIn) == 0x142);
            using Scene = std::array<std::byte, 0xC0>;
            using Create = void (*)(RE::BGSSynchronizedAnimationManager*, Scene**, std::uint32_t);
            static const REL::Relocation<Create> create{ REL::RelocationID(137162, 2214428) };
            auto* manager = RE::BGSSynchronizedAnimationManager::GetSingleton();
            const auto before = manager->currentSynchAnims.size();
            Scene* made = nullptr;
            create(manager, &made, 2);
            if (!made || manager->currentSynchAnims.size() != before + 1) {
                return finish(ctx, run, Step::fail("the manager made no scene"));
            }
            Character* characters = nullptr;
            std::memcpy(&characters, made->data() + 0x10, sizeof(characters));
            const std::array handles{ run.settler, run.other };
            for (std::size_t i = 0; i < handles.size(); ++i) {
                Character character;
                character.actor = handles[i];
                character.isIn = true;
                std::memcpy(static_cast<void*>(characters + i), &character, sizeof(character));
            }
            constexpr std::uint32_t COUNT = 2;
            std::memcpy(made->data() + 0x20, &COUNT, sizeof(COUNT));

            const auto in = [&](const RE::ObjectRefHandle& a_who) {
                return manager->IsReferenceInSynchronizedScene(a_who);
            };
            const bool both = in(run.settler) && in(run.other);
            manager->RemoveScenesContainingReference(RE::PlayerCharacter::GetSingleton()->GetHandle());
            const bool kept = in(run.settler) && in(run.other) && manager->currentSynchAnims.size() == before + 1;
            manager->RemoveScenesContainingReference(run.settler);
            const bool left = in(run.settler) || in(run.other);
            const auto after = manager->currentSynchAnims.size();
            run.checks.that(both && kept && !left && after == before,
                "BGSSynchronizedAnimationManager::RemoveScenesContainingReference",
                std::format("both in it {}, still after the player's {}, after his own {}; scenes {} to {}", both, kept, left, before + 1, after));

            // the reference create gave, which is the last one when the manager let go of the scene
            auto* references = reinterpret_cast<volatile long*>(made->data() + 8);
            if (_InterlockedDecrement(references) == 0) {
                using Delete = void (*)(void*, std::uint32_t);
                (**reinterpret_cast<Delete**>(made))(made, 1);
            }
            return finish(ctx, run);
        }

        REBENCH_PROBE("R26", "items-scene", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 420,
                .description = "two settlers of its own in a synchronized scene of the game's manager: ending the player's scenes leaves it, ending one settler's ends it for both",
            },
            [](Context& ctx) -> Step {
                return scene(ctx);
            });

        // ------------------------------------------------------------------------------------------------- a destructible

        /**
         * A form with damage stages that explodes in none of them and loses no health by itself.
         */
        RE::TESBoundObject* findDestructible()
        {
            using enum RE::ENUM_FORM_ID;
            for (const auto type : { kACTI, kMISC, kFURN, kMSTT, kCONT }) {
                for (auto* form : RE::TESDataHandler::GetSingleton()->formArrays[std::to_underlying(type)]) {
                    const auto* destruction = form ? RE::BGSDestructibleObjectForm::GetDestructionForm(form) : nullptr;
                    const auto* data = destruction ? destruction->data : nullptr;
                    if (!data || data->health < 10 || data->numStages < 2 || !data->stagesArray) {
                        continue;
                    }
                    bool quiet = true;
                    bool staged = false;
                    for (int i = 0; i < data->numStages; ++i) {
                        const auto* stage = data->stagesArray[i];
                        quiet = quiet && stage && !stage->explosion && stage->selfDamagePerSecond == 0;
                        staged = staged || (stage && stage->modelDamageStage > 0 && stage->healthPercentage > 0);
                    }
                    if (quiet && staged) {
                        return static_cast<RE::TESBoundObject*>(form);
                    }
                }
            }
            return nullptr;
        }

        Step destructible(Context& ctx)
        {
            auto& run = ctx.state<Run>();
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                auto* base = findDestructible();
                if (!base) {
                    return Step::fail("no form with quiet damage stages");
                }
                RE::NiPoint3 position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 300.0F;
                position.y += std::cos(player.data.angle.z) * 300.0F;
                run.other = f4cf::game::placeInWorld(*base, position, 0.0F);
                if (const auto reference = run.other ? run.other.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.ownRef(reference->GetFormID());
                }
                ctx.note("form", std::format("{:08X}", base->GetFormID()));
                return run.other ? Step::next() : Step::fail("it wasn't placed");
            }
            const auto reference = run.other.get();
            if (!reference || !reference->Get3D() || ctx.step() < 20) {
                return ctx.step() < 300 ? Step::next() : finish(ctx, run, Step::fail("its 3D never loaded"));
            }
            auto* form = RE::BGSDestructibleObjectForm::GetDestructionForm(reference->GetObjectReference());
            const auto full = static_cast<float>(form->data->health);
            int percent = 0;
            for (int i = 0; i < form->data->numStages; ++i) {
                if (form->data->stagesArray[i]->modelDamageStage > 0) {
                    percent = std::max<int>(percent, form->data->stagesArray[i]->healthPercentage);
                }
            }
            const r26_common::Heard<RE::TESDestructionStageChangedEvent> heard(RE::TESDestructionStageChangedEvent::GetEventSource());
            const bool whole = form->UpdateCurrentDamageStage(reference.get(), false);
            const bool always = form->UpdateCurrentDamageStage(reference.get(), true);
            const float damage = full * 0.1F;
            form->DamageObject(reference.get(), nullptr, damage, false);
            const float hurt = reference->extraList->GetObjectHealth();
            reference->extraList->SetObjectHealth(full * static_cast<float>(percent) * 0.01F * 0.5F + 0.5F);
            const bool staged = form->UpdateCurrentDamageStage(reference.get(), false);
            run.checks.that(!whole && always && staged,
                "BGSDestructibleObjectForm::UpdateCurrentDamageStage",
                std::format("{} whole, {} when forced, {} below {}% health", whole, always, staged, percent));
            form->DamageObject(reference.get(), nullptr, full, false);
            std::string stages;
            bool forward = true;
            for (const auto& event : heard.events()) {
                if (event.ref == reference) {
                    stages += std::format("{} to {}; ", event.oldStage, event.newStage);
                    forward = forward && event.newStage > event.oldStage && std::cmp_less_equal(event.newStage, form->data->numStages);
                }
            }
            run.checks.that(!stages.empty() && forward, "TESDestructionStageChangedEvent", stages.empty() ? "none" : stages);
            run.checks.that(isNear(hurt, full - damage, 0.6F), "BGSDestructibleObjectForm::DamageObject", std::format("{} of {} after {}", hurt, full, damage));
            return finish(ctx, run);
        }

        REBENCH_PROBE("R26", "items-destructible", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 320,
                .description = "an object of its own with damage stages: a hit takes its health, and its 3D goes to the stage that health is in",
            },
            [](Context& ctx) -> Step {
                return destructible(ctx);
            });
    }
}
