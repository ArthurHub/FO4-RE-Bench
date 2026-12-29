// Probes of what the game says of an actor and what it notes on one: a settler and a raider of the probe's own, whose members are
// changed for the one call and put back, so that each question is asked with both of its answers.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/GamePlayFormulas.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/IAIWorldLocationHandle.h"
#include "RE/Bethesda/InventoryUserUIUtils.h"
#include "RE/Bethesda/MenuTopicManager.h"
#include "RE/Bethesda/PipboyInventoryUtils.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/PowerArmor.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESPackages.h"
#include "RE/Bethesda/bhkCharacterController.h"
#include "RE/Havok/hknpCapsuleShape.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_answers
{
    namespace
    {
        using namespace r38;
        using common::fEqual;
        using d_common::placeSettler;
        using d_common::RAIDER;
        using d_common::removeSettler;
        using r32_common::forEachForm;

        /**
         * The forms of a class: gathered first, as the game's own look-ups take the lock of the form list.
         */
        template <class T>
        std::vector<T*> allOf()
        {
            std::vector<T*> forms;
            forEachForm<T>([&](T& a_form) {
                forms.push_back(&a_form);
            });
            return forms;
        }

        constexpr float TURN = 2.0F * std::numbers::pi_v<float>;

        // ------------------------------------------------------------------------------------------------- an actor's questions

        /**
         * Whether two parts of a turn (0 to 1) are the same direction.
         */
        bool isSameDirection(const float a_one, const float a_other)
        {
            const float apart = std::fabs(a_one - a_other);
            return apart < 0.01F || apart > 0.99F;
        }

        /**
         * The questions that go by one member of the actor: asked as he stands, then with that member changed.
         */
        void judgeMembers(Tally& a_tally, RE::Actor& a_settler)
        {
            // an address that answers alike for a held and a free actor, or a question about something else, gives the same answer twice
            constexpr auto RESTRAINED = static_cast<std::uint32_t>(RE::ACTOR_LIFE_STATE::kRestrained);
            constexpr auto KNOCKED = static_cast<std::uint32_t>(RE::KNOCK_STATE_ENUM::kOut);
            const auto life = a_settler.lifeState;
            const auto knock = a_settler.knockState;
            a_tally.answer("Actor::IsMobile", a_settler.IsMobile(), true);
            a_tally.answer("Actor::CanKnockDown", a_settler.CanKnockDown(false), true);
            a_settler.lifeState = RESTRAINED;
            const bool isMobileRestrained = a_settler.IsMobile();
            const bool canKnockRestrained = a_settler.CanKnockDown(false);
            a_settler.lifeState = life;
            // only the first of the two reads the knock state: this tells them from each other
            a_settler.knockState = KNOCKED;
            const bool isMobileOut = a_settler.IsMobile();
            const bool canKnockOut = a_settler.CanKnockDown(false);
            a_settler.knockState = knock;
            a_tally.answer("Actor::IsMobile", isMobileRestrained, false);
            a_tally.answer("Actor::IsMobile", isMobileOut, false);
            a_tally.answer("Actor::CanKnockDown", canKnockRestrained, false);
            a_tally.answer("Actor::CanKnockDown", canKnockOut, true);

            // the flag of the base alone changes the answer; Bleeds() reads the same bit, but only here is it the game that says so
            if (auto* base = a_settler.GetNPC()) {
                a_tally.answer("Actor::HasBlood", a_settler.HasBlood(), base->Bleeds());
                auto flags = base->actorData.actorBaseFlags;
                flags.set(RE::ACTOR_BASE_DATA::Flag::kDoesntBleed);
                const Swapped without(base->actorData.actorBaseFlags, flags);
                a_tally.answer("Actor::HasBlood", a_settler.HasBlood(), false);
            }

            // set through the graph's own setter by name; a question about another variable doesn't follow it
            const RE::BSFixedString blocking("IsBlocking");
            bool before = false;
            if (a_settler.GetGraphVariableImplBool(blocking, before)) {
                for (const bool wanted : { true, false }) {
                    a_settler.SetGraphVariableBool(blocking, wanted);
                    a_tally.answer("Actor::IsBlocking", a_settler.IsBlocking(), wanted);
                }
                a_settler.SetGraphVariableBool(blocking, before);
            }
        }

        /**
         * Who may attack whom: oneself never; the raider the settler, as their factions are enemies. Nobody is no target: the game follows it.
         */
        void judgeAttack(Tally& a_tally, RE::Actor& a_settler, RE::Actor& a_raider)
        {
            const std::string binding = "Actor::CanAttackActor";
            a_tally.answer(binding, a_settler.CanAttackActor(&a_settler), false);
            a_tally.answer(binding, a_raider.CanAttackActor(&a_settler), true);
        }

        /**
         * The direction a hit comes from: the player is put at the bearing he has by the two positions, against the heading the settler is
         * given, so a direction from the source, from the wrong actor or in radians doesn't fit.
         */
        void judgeHitDirection(Tally& a_tally, RE::Actor& a_settler, RE::Actor& a_player)
        {
            const std::string binding = "Actor::SetHitDirection";
            auto* high = a_settler.currentProcess->high;
            const RE::BSFixedString variable("staggerDirection");
            float graphBefore = 0.0F;
            const bool hasVariable = a_settler.GetGraphVariableImplFloat(variable, graphBefore);
            const float before = high->staggerDirection;
            const auto apart = a_player.data.location - a_settler.data.location;
            const float bearing = std::atan2(apart.x, apart.y);
            for (const float heading : { bearing + 0.25F * TURN, bearing - 0.125F * TURN }) {
                const Swapped turned(a_settler.data.angle.z, heading);
                a_settler.SetHitDirection(&a_player);
                const float wanted = (heading - bearing) / TURN;
                const float wrapped = wanted < 0.0F ? wanted + 1.0F : wanted;
                a_tally.check(binding, isSameDirection(high->staggerDirection, wrapped), [&] {
                    return std::format("notes {:.3f} of a turn, not {:.3f}", high->staggerDirection, wrapped);
                });
                float graph = -1.0F;
                if (hasVariable && a_settler.GetGraphVariableImplFloat(variable, graph)) {
                    a_tally.check(binding, fEqual(graph, high->staggerDirection), [&] {
                        return std::format("the graph has {:.3f}, the process {:.3f}", graph, high->staggerDirection);
                    });
                }
            }
            // without a source the direction is 0
            a_settler.SetHitDirection(nullptr);
            a_tally.check(binding, fEqual(high->staggerDirection, 0.0F));
            high->staggerDirection = before;
            if (hasVariable) {
                a_settler.SetGraphVariableFloat(variable, graphBefore);
            }
        }

        /**
         * What the process keeps: read back at the member after a write through the function, or the other way round.
         */
        void judgeProcess(Tally& a_tally, RE::Actor& a_settler, const RE::ObjectRefHandle& a_furniture)
        {
            auto& process = *a_settler.currentProcess;
            auto& middleHigh = *process.middleHigh;
            auto& high = *process.high;
            {
                // a value no other member has
                const Swapped turned(middleHigh.rotation.z, 1.2345F);
                a_tally.check("AIProcess::GetDirection", fEqual(process.GetDirection(), 1.2345F), [&] {
                    return std::format("{}", process.GetDirection());
                });
            }
            for (const bool wanted : { true, false }) {
                const Swapped queued(middleHigh.queuedModifyInitialAnimationPose, wanted);
                a_tally.answer("AIProcess::GetQueuedModifyInitialAnimationPose", process.GetQueuedModifyInitialAnimationPose(), wanted);
            }
#ifdef ENABLE_FALLOUT_VR
            {
                // only its address is compared; 1.10.984 and later have no such function
                RE::TESIdleForm* idle = nullptr;
                forEachForm<RE::TESIdleForm>([&](RE::TESIdleForm& a_idle) {
                    idle = &a_idle;
                });
                const Swapped<const RE::TESIdleForm*> held(middleHigh.furnitureIdle, idle);
                a_tally.pointer("AIProcess::GetFurnitureIdle", process.GetFurnitureIdle(), idle);
                middleHigh.furnitureIdle = nullptr;
                a_tally.pointer("AIProcess::GetFurnitureIdle", process.GetFurnitureIdle(), static_cast<RE::TESIdleForm*>(nullptr));
            }
#endif
            {
                // the handle goes into the actor's furniture; where the place he is kept for, or the marker, would take it, this stays empty
                const Swapped none(middleHigh.currentFurniture, RE::ObjectRefHandle());
                process.SetFurniture(a_settler, a_furniture);
                a_tally.check("AIProcess::SetFurniture", middleHigh.currentFurniture == a_furniture);
            }
            {
                // a fade out writes 2, one of a teleport 3; and one that is under way for good (5, 6) stays
                const Swapped state(high.fadeState, RE::AIProcess::FADE_STATE::kNormal);
                const Swapped alpha(high.fadeAlpha, 1.0F);
                a_settler.FadeIn();
                a_tally.check("Actor::FadeIn", high.fadeState == RE::AIProcess::FADE_STATE::kIn && fEqual(high.fadeAlpha, 0.0F), [&] {
                    return std::format("state {}, alpha {}", static_cast<std::uint32_t>(high.fadeState), high.fadeAlpha);
                });
                high.fadeState = RE::AIProcess::FADE_STATE::kOutDelete;
                a_settler.FadeIn();
                a_tally.check("Actor::FadeIn", high.fadeState == RE::AIProcess::FADE_STATE::kOutDelete);
            }
        }

        /**
         * The first actor of a base among the actors in high process, against the list; none for a base nobody there has.
         */
        void judgeInHigh(Tally& a_tally, RE::Actor& a_settler)
        {
            const std::string binding = "ProcessLists::GetActorRefInHigh";
            auto* lists = RE::ProcessLists::GetSingleton();
            auto* base = a_settler.GetNPC();
            const auto found = lists->GetActorRefInHigh(base, false).get();
            a_tally.answer(binding, found && found->As<RE::Actor>() && found->As<RE::Actor>()->GetNPC() == base, true);
            RE::TESNPC* absent = nullptr;
            forEachForm<RE::TESNPC>([&](RE::TESNPC& a_npc) {
                if (!absent && !a_npc.baseTemplateForm && std::ranges::none_of(r32_common::highActors(), [&](const auto& a_actor) {
                        return a_actor && (a_actor->GetNPC() == &a_npc || a_actor->GetObjectReference() == &a_npc);
                    })) {
                    absent = &a_npc;
                }
            });
            if (absent) {
                a_tally.answer(binding, static_cast<bool>(lists->GetActorRefInHigh(absent, false)), false);
            }
        }

        // -------------------------------------------------------------------------------------------------------- packages

        /**
         * A package nobody runs is given a place of the probe's own for the calls: near a reference, near the actor himself, and none.
         */
        void judgePlaces(Tally& a_tally, RE::Actor& a_settler, RE::TESObjectREFR& a_near)
        {
            RE::TESPackage* package = nullptr;
            forEachForm<RE::TESPackage>([&](RE::TESPackage& a_package) {
                if (!package && std::ranges::none_of(r32_common::highActors(), [&](const auto& a_actor) {
                        return a_actor && a_actor->GetCurrentPackage() == &a_package;
                    })) {
                    package = &a_package;
                }
            });
            auto* place = RE::PackageLocation::Create();
            if (!package || !place) {
                return;
            }
            const std::string coord = "TESPackage::GetLocationCoord";
            const std::string radius = "TESPackage::GetPackageRadiusActorToLocation";
            const RE::NiPoint3 nowhere = [&] {
                const Swapped none(package->packLoc, static_cast<RE::PackageLocation*>(nullptr));
                // without a place the actor's package start location stands in, so only a call without an actor gives none
                return package->GetLocationCoord(nullptr);
            }();
            {
                const Swapped swapped(package->packLoc, place);
                place->SetLocReference(&a_near);
                place->radius = 777;
                const auto spot = package->GetLocationCoord(&a_settler);
                // the actor's own position, or the result written through the wrong argument, isn't where the reference is
                a_tally.answer(coord, spot.GetDistance(a_near.data.location) < 1.0F, true, [&] {
                    return std::format("({:.0f}, {:.0f}, {:.0f})", spot.x, spot.y, spot.z);
                });
                const float seen = package->GetPackageRadiusActorToLocation(&a_settler, false);
                a_tally.check(radius, fEqual(seen, 777.0F), [&] {
                    return std::format("{}", seen);
                });
                place->radius = 778;
                a_tally.check(radius, fEqual(package->GetPackageRadiusActorToLocation(&a_settler, false), 778.0F));
            }
            // without a place and an actor it is the world's origin
            a_tally.answer(coord, nowhere.GetDistance(RE::NiPoint3(0.0F, 0.0F, 0.0F)) > 0.1F, false);
            delete place;
        }

        /**
         * What the actor's own list of packages gives him now: the chosen one qualifies, those before it in the list don't, and the process
         * takes it as the current one.
         */
        void judgeSchedule(Tally& a_tally, RE::Actor& a_settler)
        {
            auto* base = a_settler.GetNPC();
            auto* chosen = a_settler.ChooseCurrentPackage();
            if (!base || !chosen) {
                return;
            }
            bool isListed = false;
            std::vector<RE::TESPackage*> before;
            for (auto* package : base->aiPackList.listPackages) {
                if (package == chosen) {
                    isListed = true;
                    break;
                }
                before.push_back(package);
            }
            // a package from an alias comes before the list, so nothing follows for the ones in it
            if (!isListed) {
                return;
            }
            a_tally.check("Actor::ChooseCurrentPackage", chosen->GetFormType() == RE::ENUM_FORM_ID::kPACK);
            a_tally.answer("TESPackage::QualifyAsCurrentPackage", chosen->QualifyAsCurrentPackage(&a_settler), true);
            for (auto* package : before) {
                a_tally.answer("TESPackage::QualifyAsCurrentPackage", package->QualifyAsCurrentPackage(&a_settler), false);
            }
            auto& current = a_settler.currentProcess->currentPackage;
            // it says whether the package changed: with none before it the chosen one is new, a second time it isn't
            current.package = nullptr;
            for (const bool isNew : { true, false }) {
                const bool isChanged = a_settler.currentProcess->SetCurrentPackageFromSchedule(&a_settler);
                a_tally.answer("AIProcess::SetCurrentPackageFromSchedule", isChanged, isNew);
                a_tally.check("AIProcess::SetCurrentPackageFromSchedule", current.package == chosen, [&] {
                    return std::format("runs {:X}, not {:X}", current.package ? current.package->GetFormID() : 0, chosen->GetFormID());
                });
            }
        }

        // -------------------------------------------------------------------------------------------------------------- the player

        /**
         * Two questions about the player that go by one member each.
         */
        void judgePlayer(Tally& a_tally, RE::PlayerCharacter& a_player)
        {
            const float now = RE::AITimer::fTimer();
            for (const bool wanted : { true, false }) {
                // the stamp is the time until which he is busy: a member at another offset leaves the answer alone
                RE::AITimeStamp stamp;
                *reinterpret_cast<float*>(&stamp) = wanted ? now + 100.0F : now - 100.0F;
                const Swapped door(a_player.usingTeleportDoorTimeStamp, stamp);
                a_tally.answer("PlayerCharacter::QIsBusyActivatingTeleportDoor", a_player.QIsBusyActivatingTeleportDoor(), wanted);
            }
            if (auto* topics = RE::MenuTopicManager::GetSingleton(); topics && !a_player.IsInCombat()) {
                // someone who wants a word doesn't get it while a conversation runs, unless the player raised an alarm
                for (const bool isTalking : { true, false }) {
                    const Swapped open(topics->menuOpen, isTalking);
                    a_tally.answer("PlayerCharacter::GetCanForceGreet", a_player.GetCanForceGreet(), !isTalking);
                }
            }
        }

        struct Run
        {
            Phase phase;
            RE::ObjectRefHandle settler;
            RE::ObjectRefHandle raider;
        };

        /**
         * The actor behind a handle once he has his 3D and all levels of his process; null until then.
         */
        RE::Actor* standing(const RE::ObjectRefHandle& a_handle)
        {
            const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            return actor && actor->Get3D() && actor->currentProcess && actor->currentProcess->middleHigh && actor->currentProcess->high ? actor : nullptr;
        }

        REBENCH_PROBE("R38", "answers-actor", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 900,
                .description = "what the game says of a settler and a raider of the probe's own, and what it notes on them, each with the member it goes by changed and "
                               "put back: mobility, blood, blocking, whom he may attack, where a hit came from, his packages and their places",
            },
            [](Context& ctx) -> Step {
                auto& run = ctx.state<Run>();
                auto& player = *RE::PlayerCharacter::GetSingleton();
                const auto end = [&](Step a_step) {
                    removeSettler(ctx, run.raider);
                    removeSettler(ctx, run.settler);
                    return a_step;
                };
                if (run.phase.at == 0) {
                    run.settler = placeSettler(ctx);
                    return run.settler ? run.phase.to(ctx, 1) : Step::fail("no settler was placed");
                }
                auto* settler = standing(run.settler);
                if (!settler) {
                    return run.phase.waited(ctx) < 400 ? Step::next() : end(Step::fail("the settler never loaded"));
                }
                if (run.phase.at == 1) {
                    // the raider comes last and stays for as short as can be: they fight
                    run.raider = placeSettler(ctx, RAIDER);
                    return run.raider ? run.phase.to(ctx, 2) : end(Step::fail("no raider was placed"));
                }
                auto* raider = standing(run.raider);
                if (!raider) {
                    return run.phase.waited(ctx) < 400 ? Step::next() : end(Step::fail("the raider never loaded"));
                }
                Tally tally;
                judgeAttack(tally, *settler, *raider);
                judgeMembers(tally, *settler);
                judgeHitDirection(tally, *settler, player);
                judgeProcess(tally, *settler, run.raider);
                judgeInHigh(tally, *settler);
                judgePlaces(tally, *settler, player);
                judgeSchedule(tally, *settler);
                judgePlayer(tally, player);
                return end(tally.result(ctx));
            });

        // -------------------------------------------------------------------------------------------------------------- items

        /**
         * Each paper doll slot of each armor, against the biped slots of its record.
         */
        void judgeSlots(Tally& a_tally)
        {
            using Slot = RE::PipboyInventoryUtils::PAPER_DOLL_ARMOR_SLOTS;
            const auto bit = [](const int a_slot) {
                return 1U << (a_slot - 30);
            };
            // the biped slots by the numbers the game's data gives them: 41 to 45 are the armor over the clothes, 36 to 40 those under it
            const std::array<std::pair<Slot, std::uint32_t>, 7> SINGLE{ {
                { Slot::kTorso, bit(41) },
                { Slot::kLeftArm, bit(42) },
                { Slot::kRightArm, bit(43) },
                { Slot::kLeftLeg, bit(44) },
                { Slot::kRightLeg, bit(45) },
                { Slot::kHelmet, bit(30) | bit(46) },
                { Slot::kGoggles, bit(47) },
            } };
            const std::uint32_t under = bit(36) | bit(37) | bit(38) | bit(39) | bit(40);
            const std::uint32_t mask = bit(48) | bit(49);
            const std::string binding = "PipboyInventoryUtils::MatchesSlot";
            forEachForm<RE::TESObjectARMO>([&](RE::TESObjectARMO& a_armor) {
                const auto slots = a_armor.bipedModelData.bipedObjectSlots;
                const auto seen = [&] {
                    return std::format("armor {:X}, slots {:X}", a_armor.GetFormID(), slots);
                };
                // left for right, or one enumerator off, gives another armor's answer
                for (const auto& [slot, bits] : SINGLE) {
                    a_tally.answer(binding, RE::PipboyInventoryUtils::MatchesSlot(&a_armor, slot), (slots & bits) != 0, seen);
                }
                a_tally.answer(binding, RE::PipboyInventoryUtils::MatchesSlot(&a_armor, Slot::kGasMask), (slots & mask) == mask, seen);
                if ((slots & under) != 0 || a_armor.numKeywords == 0) {
                    // the frame of a power armor counts as under it too, by its keyword
                    a_tally.answer(binding, RE::PipboyInventoryUtils::MatchesSlot(&a_armor, Slot::kUnderwear), (slots & under) != 0, seen);
                }
            });
        }

        /**
         * Whether the inventory lists an item: a line of the probe's own for each weapon, by its name and its record's flag.
         */
        void judgeListed(Tally& a_tally)
        {
            const std::string binding = "InventoryUserUIUtils::IsValidItem";
            Blank<RE::BGSInventoryItem> item;
            Blank<RE::BGSInventoryItem::Stack> stack;
            stack->count = 1;
            // the game follows a stack's extra list without a look
            stack->extra.reset(new RE::ExtraDataList());
            // no object, no stack: never listed
            a_tally.answer(binding, RE::InventoryUserUIUtils::IsValidItem(*item, 0), false);
            for (auto* weapon : allOf<RE::TESObjectWEAP>()) {
                item->object = weapon;
                a_tally.answer(binding, RE::InventoryUserUIUtils::IsValidItem(*item, 0), false);
                // borrowed, not counted: the line is never destroyed
                *reinterpret_cast<RE::BGSInventoryItem::Stack**>(&item->stackData) = &*stack;
                const std::string_view name = weapon->GetFullName() ? weapon->GetFullName() : "";
                const bool isPlayable = weapon->weaponData.flags.none(RE::WEAPON_FLAGS::kNotPlayable);
                a_tally.answer(binding, RE::InventoryUserUIUtils::IsValidItem(*item, 0), !name.empty() && isPlayable, [&] {
                    return std::format("weapon {:X} \"{}\", playable {}", weapon->GetFormID(), name, isPlayable);
                });
                *reinterpret_cast<RE::BGSInventoryItem::Stack**>(&item->stackData) = nullptr;
            }
            stack->extra.reset();
        }

        /**
         * What an attack costs: it follows the weapon's own cost in proportion, and for the 10mm pistol isn't nothing.
         */
        void judgeCost(Tally& a_tally)
        {
            const std::string binding = "GetWeaponAttackActionPoints";
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x4822);
            if (!pistol || RE::PlayerCharacter::GetSingleton()->IsGodMode()) {
                return;
            }
            auto& cost = pistol->weaponData.attackActionPointCost;
            for (const bool isVats : { false, true }) {
                // out of VATS a game setting may make it free
                const auto ask = [&](const float a_cost) {
                    const Swapped swapped(cost, a_cost);
                    return RE::GetWeaponAttackActionPoints({ pistol, nullptr }, isVats, false);
                };
                const float one = ask(10.0F);
                const float three = ask(30.0F);
                // another formula, or the weapon read from another argument, doesn't follow the member
                a_tally.check(binding, one > 0.0F ? std::fabs(three / one - 3.0F) < 0.01F : !isVats && three < 0.0001F, [&] {
                    return std::format("{} for 10, {} for 30", one, three);
                });
            }
        }

        REBENCH_PROBE("R38", "answers-items", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "the paper doll slot of every armor against its biped slots, whether the inventory lists each weapon, and what an attack costs against "
                               "the weapon's own cost",
            },
            [](Context& ctx) -> Step {
                Tally tally;
                judgeSlots(tally);
                judgeListed(tally);
                judgeCost(tally);
                return tally.result(ctx);
            });

        /**
         * The capsules the character controllers share: made from the two points and the radius, and the same one for the same three.
         */
        REBENCH_PROBE("R38", "answers-capsule", Safety::Safe,
            { .kind = Kind::Call, .needs = { "world" }, .description = "GetCapsuleShape's capsule has the points and the radius it was asked for, and is kept" },
            [](Context& ctx) -> Step {
                auto* manager = RE::bhkCharacterControllerShapeManager::GetSingleton();
                if (!manager) {
                    return Step::skip("no shape manager");
                }
                constexpr float TO_HAVOK = 1.0F / 69.99125F;
                const std::string binding = "bhkCharacterControllerShapeManager::GetCapsuleShape";
                Tally tally;
                RE::NiPoint3 from(1.0F, 2.0F, 3.0F);
                RE::NiPoint3 to(7.0F, 11.0F, 90.0F);
                const auto* shape = manager->GetCapsuleShape(from, to, 0.31F);
                const auto* capsule = static_cast<const RE::hknpCapsuleShape*>(shape);
                const auto isAt = [&](const RE::hkVector4f& a_point, const RE::NiPoint3& a_wanted) {
                    return std::fabs(a_point.x - a_wanted.x * TO_HAVOK) < 0.001F && std::fabs(a_point.y - a_wanted.y * TO_HAVOK) < 0.001F &&
                           std::fabs(a_point.z - a_wanted.z * TO_HAVOK) < 0.001F;
                };
                // Havok takes a hundredth off the radius. No two coordinates are alike, so points or arguments the other way round show
                tally.check(binding, capsule && isAt(capsule->a, from) && isAt(capsule->b, to) && std::fabs(capsule->convexRadius - 0.31F) < 0.0045F, [&] {
                    return capsule ? std::format("from ({}, {}, {}), radius {}", capsule->a.x, capsule->a.y, capsule->a.z, capsule->convexRadius) : "null";
                });
                tally.check(binding, manager->GetCapsuleShape(from, to, 0.31F) == shape);
                tally.check(binding, manager->GetCapsuleShape(from, to, 0.32F) != shape);
                return tally.result(ctx);
            });
    }
}
