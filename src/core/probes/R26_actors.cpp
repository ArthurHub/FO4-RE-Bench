// Round 26 (R26), actors: a settler of the probe's own asked and changed through the round's Actor, AIProcess, ActorUtils and
// task queue bindings, each read back in a member or through another binding.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/ActorUtils.h"
#include "RE/Bethesda/BGSDefaultObjectManager.h"
#include "RE/Bethesda/CombatFormulas.h"
#include "RE/Bethesda/TESFaction.h"
#include "RE/Bethesda/TaskQueueInterface.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::r26_actors
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;
        using r26_common::isNear;
        using r26_common::LANDED;

        constexpr std::uint32_t GUN = 0x4822;

        struct Run
        {
            RE::ObjectRefHandle settler;
            RE::ObjectRefHandle other;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            RE::TESWeather* weather = nullptr;
            RE::TESWeather* overridden = nullptr;
            RE::TESWeather* wanted = nullptr;
            Checks checks;
        };

        Step finish(Context& ctx, Run& a_run, std::optional<Step> a_outcome = std::nullopt)
        {
            removeSettler(ctx, a_run.settler);
            removeSettler(ctx, a_run.other);
            return a_outcome ? *a_outcome : a_run.checks.result();
        }

        /**
         * What the actor's flags, timers and tracked damage are after the calls that write them.
         */
        void checkFlags(Checks& a_checks, RE::Actor& a_actor, RE::PlayerCharacter& a_player)
        {
            auto& process = *a_actor.currentProcess;
            const float tracked = process.trackedDamage;
            process.ModTrackedDamage(&a_player, 12.5F);
            const float byPlayer = process.trackedDamage - tracked;
            process.ModTrackedDamage(&a_actor, 5.0F);
            const float byOther = process.trackedDamage - tracked;
            process.trackedDamage = tracked;
            a_checks.that(isNear(byPlayer, 12.5F, 0.01F) && isNear(byOther, 12.5F, 0.01F),
                "ModTrackedDamage",
                std::format("{} by the player, {} after his own", byPlayer, byOther));

            const float timer = a_player.greetTimer;
            const bool greeting = a_player.greetingPlayer;
            a_player.greetTimer = 5.0F;
            a_player.greetingPlayer = true;
            a_player.ResetPlayerGreetFlag();
            a_checks.that(common::fEqual(a_player.greetTimer, 0.0F) && !a_player.greetingPlayer,
                "ResetPlayerGreetFlag",
                std::format("timer {}, flag {}", a_player.greetTimer, static_cast<bool>(a_player.greetingPlayer)));
            a_player.greetTimer = timer;
            a_player.greetingPlayer = greeting;

            constexpr std::uint32_t BREATH = 0x1000000;
            a_actor.niFlags.flags &= ~BREATH;
            a_actor.HeavyBreath(RE::DIALOGUE_SUBTYPE::kMisc_Out_Off_Breath_Sound, true);
            a_checks.that((a_actor.niFlags.flags & BREATH) != 0, "HeavyBreath", std::format("flags {:08X}", a_actor.niFlags.flags));
        }

        /**
         * CalculateGuard sets the guard flag only for one in the guards' faction who has a crime faction he is in.
         */
        void checkGuard(Checks& a_checks, RE::Actor& a_actor)
        {
            constexpr std::uint32_t GUARD = 0x40000000;
            auto* guards = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject<RE::TESFaction>(RE::DEFAULT_OBJECT::kGuardFaction);
            auto* npc = a_actor.GetNPC();
            if (!guards) {
                a_checks.that(false, "CalculateGuard", "there is no guard faction");
                return;
            }
            const auto before = a_actor.niFlags.flags;
            auto* crime = npc->crimeFaction;
            const auto asked = [&] {
                a_actor.niFlags.flags &= ~GUARD;
                a_actor.CalculateGuard();
                return (a_actor.niFlags.flags & GUARD) != 0;
            };
            npc->crimeFaction = guards;
            const bool outside = asked();
            a_actor.SetFactionRank(guards, 0);
            const bool inside = asked();
            npc->crimeFaction = nullptr;
            const bool lawless = asked();
            npc->crimeFaction = crime;
            a_actor.SetFactionRank(guards, -1);
            a_actor.niFlags.flags = before;
            a_checks.that(!outside && inside && !lawless,
                "CalculateGuard",
                std::format("{} outside {}, {} in it, {} in it without a crime faction", outside, guards->GetFormEditorID(), inside, lawless));
        }

        /**
         * What the player may do with the actor, as a stranger and as a teammate who does favors.
         */
        void checkCommands(Checks& a_checks, RE::Actor& a_actor, RE::PlayerCharacter& a_player)
        {
            const bool strangerFavor = a_actor.GetCanDoFavor(true);
            const bool strangerFar = a_player.CanActivateAtADistance(&a_actor);
            a_actor.SetPlayerTeammate(true, true, false);
            const bool friendFavor = a_actor.GetCanDoFavor(true);
            const bool friendFar = a_player.CanActivateAtADistance(&a_actor);
            const bool heal = RE::ActorUtils::PlayerCanCommandHealTarget(a_actor);
            a_actor.SetPlayerTeammate(false, false, false);
            a_checks.that(!strangerFavor && friendFavor, "GetCanDoFavor", std::format("{} for a stranger, {} for a teammate", strangerFavor, friendFavor));
            a_checks.that(!strangerFar && friendFar, "CanActivateAtADistance", std::format("{} for a stranger, {} for a teammate", strangerFar, friendFar));
            a_checks.that(!heal, "PlayerCanCommandHealTarget (healthy)", heal ? "true" : "false");
        }

        void checkTalkAndCast(Checks& a_checks, RE::Actor& a_actor)
        {
            constexpr auto NO_TALK = static_cast<RE::ACTOR_BASE_DATA::Flag>(1U << 23);
            auto& flags = a_actor.GetNPC()->actorData.actorBaseFlags;
            const bool had = flags.any(NO_TALK);
            flags.reset(NO_TALK);
            const bool can = a_actor.CanTalkToPlayerNow();
            flags.set(NO_TALK);
            const bool cannot = a_actor.CanTalkToPlayerNow();
            if (!had) {
                flags.reset(NO_TALK);
            }
            a_checks.that(can && !cannot, "CanTalkToPlayerNow", std::format("{}, {} for a base that can't be activated", can, cannot));

            using Source = RE::MagicSystem::CastingSource;
            constexpr auto INSTANT = static_cast<Source>(3);
            constexpr auto OTHER = static_cast<Source>(2);
            const bool instant = a_actor.CanCast(INSTANT);
            const bool other = a_actor.CanCast(OTHER);
            const bool left = a_actor.CanCast(static_cast<Source>(0));
            const bool right = a_actor.CanCast(static_cast<Source>(1));
            const bool disabled = a_actor.boolFlags.any(RE::Actor::BOOL_FLAGS::kCastingDisabled);
            a_actor.boolFlags.set(RE::Actor::BOOL_FLAGS::kCastingDisabled);
            const bool none = a_actor.CanCast(INSTANT);
            if (!disabled) {
                a_actor.boolFlags.reset(RE::Actor::BOOL_FLAGS::kCastingDisabled);
            }
            a_checks.that(!disabled && instant && !other && !none,
                "CanCast",
                std::format("instant {}, other {}, left {}, right {}; instant with casting disabled {}", instant, other, left, right, none));
        }

        /**
         * GetIgnoreCrime without a criminal is false; for the player's murder it follows the settler's factions, and a faction of
         * the settler's that ignores the crime turns it to true.
         */
        void checkCrime(Checks& a_checks, RE::Actor& a_actor, RE::PlayerCharacter& a_player)
        {
            using enum RE::PackageNS::CRIME_TYPE;
            const bool nobody = a_actor.GetIgnoreCrime(kMurder, nullptr, &a_player, 1000);
            const bool stranger = a_actor.GetIgnoreCrime(kMurder, &a_player, &a_actor, 1000);
            auto* faction = a_actor.GetCrimeTrackingFaction();
            bool ignoring = true;
            if (faction) {
                const auto flags = faction->data.flags;
                faction->data.flags |= 0x80; // what GetIgnoringCrimeType reads for murder
                ignoring = a_actor.GetIgnoreCrime(kMurder, &a_player, &a_actor, 1000);
                faction->data.flags = flags;
            }
            a_checks.that(!nobody && !stranger && ignoring,
                "GetIgnoreCrime",
                std::format("no criminal {}, the player {}, a faction that ignores it {} ({})", nobody, stranger, ignoring, faction ? "tracked" : "none"));
        }

        void checkValues(Checks& a_checks, RE::Actor& a_actor)
        {
            auto* values = RE::ActorValue::GetSingleton();

            auto* derived = values->carryWeight;
            if (derived && derived->GetFlags().underlying() & (1 << 15)) {
                const float base = a_actor.GetBaseActorValue(*derived);
                a_actor.SetBaseActorValue(*derived, base + 100.0F);
                const float raised = a_actor.GetBaseActorValue(*derived);
                a_actor.ResetDerivedActorValues();
                const float reset = a_actor.GetBaseActorValue(*derived);
                a_checks.that(isNear(raised, base + 100.0F, 0.1F) && isNear(reset, base, 0.1F),
                    "ResetDerivedActorValues",
                    std::format("{}: {}, set to {}, reset to {}", derived->GetFormEditorID(), base, raised, reset));
            } else {
                a_checks.that(false, "ResetDerivedActorValues", std::format("carry weight isn't a derived value: flags {:08X}", derived ? derived->GetFlags().underlying() : 0));
            }

            // the settler, not the player: a perk of the player's can scale the rads' part to nothing
            auto& owner = static_cast<RE::ActorValueOwner&>(a_actor);
            const float clean = RE::AiFormulas::AVDeriveRadHealthMax(&owner, *values->health);
            const float permanent = owner.GetPermanentActorValue(*values->health);
            owner.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *values->rads, 100.0F);
            const float radiated = RE::AiFormulas::AVDeriveRadHealthMax(&owner, *values->health);
            owner.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *values->rads, -100.0F);
            const float again = RE::AiFormulas::AVDeriveRadHealthMax(&owner, *values->health);
            a_checks.that(clean > 0.0F && clean <= permanent + 0.5F && radiated < clean && isNear(again, clean, 0.5F),
                "AVDeriveRadHealthMax",
                std::format("{} of {}, {} with 100 rads more, {} after", clean, permanent, radiated, again));

            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(GUN);
            const RE::BGSObjectInstanceT<RE::TESObjectWEAP> weapon(gun, nullptr);
            const float luck = a_actor.GetBaseActorValue(*values->luck);
            const float reward = RE::CombatFormulas::CalculateCriticalChargeReward(a_actor, weapon);
            a_actor.SetBaseActorValue(*values->luck, luck + 5.0F);
            const float luckier = RE::CombatFormulas::CalculateCriticalChargeReward(a_actor, weapon);
            a_actor.SetBaseActorValue(*values->luck, luck);
            a_checks.that(reward > 0.0F && luckier > reward && luckier < 100.0F,
                "CalculateCriticalChargeReward",
                std::format("{} with {} luck, {} with 5 more", reward, luck, luckier));
        }

        RE::TESWeather* otherWeather(const RE::Sky& a_sky)
        {
            for (auto* weather : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESWeather>()) {
                if (weather && weather != a_sky.currentWeather && weather != a_sky.overrideWeather) {
                    return weather;
                }
            }
            return nullptr;
        }

        /**
         * The task queue's tasks one after the other, each asked in one frame and awaited in the ones after it: a frame's work.
         * False when all are judged. The 3D's flag is set for 10 frames without its task first, to see that it stays.
         */
        bool queueStep(Run& a_run, const std::uint32_t a_frame, RE::Actor& a_actor, RE::PlayerCharacter& a_player)
        {
            auto* tasks = RE::TaskQueueInterface::GetSingleton();
            auto* sky = RE::Sky::GetSingleton();
            auto& update = a_actor.currentProcess->middleHigh->update3DModel;
            constexpr std::uint32_t FACE = 8;
            const auto waited = a_frame - a_run.since;
            const auto fly = static_cast<std::uint32_t>(a_actor.flyState);
            const auto next = [&] {
                ++a_run.phase;
                a_run.since = a_frame;
                return true;
            };
            const auto judge = [&](const bool a_holds, const std::string_view a_binding, const std::string_view a_seen) {
                if (!a_holds && waited < 120) {
                    return true;
                }
                a_run.checks.that(a_holds, a_binding, std::format("{}, {} frames later", a_seen, waited));
                return next();
            };
            switch (a_run.phase) {
            case 1:
                tasks->QueueActorSetFlyState(&a_actor, LANDED);
                return next();
            case 2:
                return judge(fly == LANDED, "QueueActorSetFlyState", std::format("{} asked, {} there", LANDED, fly));
            case 3:
                tasks->QueueActorSetFlyState(&a_actor, 0);
                return next();
            case 4:
                return judge(fly == 0, "QueueActorSetFlyState (back)", std::format("0 asked, {} there", fly));
            case 5: {
                const bool started = a_actor.StartCombat(&a_player);
                a_run.checks.that(started && a_actor.IsInCombat(), "QueueActorStopCombat (before)", std::format("started {}, in combat {}", started, a_actor.IsInCombat()));
                tasks->QueueActorStopCombat(a_actor);
                return next();
            }
            case 6:
                return judge(!a_actor.IsInCombat(), "QueueActorStopCombat", std::format("in combat {}", a_actor.IsInCombat()));
            case 7:
                a_actor.currentProcess->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kFace);
                return next();
            case 8:
                if (waited < 10) {
                    return true;
                }
                a_run.checks.note("the face's update flag", std::format("{:X} 10 frames after it was set", update));
                a_actor.currentProcess->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kFace);
                tasks->QueueActorUpdateModel(a_actor, 0);
                return next();
            case 9:
                return judge((update & FACE) == 0, "QueueActorUpdateModel", std::format("flags {:X}", update));
            case 10:
                a_run.wanted = sky ? otherWeather(*sky) : nullptr;
                if (!a_run.wanted) {
                    a_run.checks.that(false, "QueueForceWeather", "no sky or no other weather");
                    return false;
                }
                a_run.weather = sky->currentWeather;
                a_run.overridden = sky->overrideWeather;
                tasks->QueueForceWeather(a_run.wanted, true);
                return next();
            case 11: {
                const bool now = sky->currentWeather == a_run.wanted;
                const bool forced = sky->overrideWeather == a_run.wanted;
                if (judge(now && forced, "QueueForceWeather", std::format("{:08X}, current {}, override {}", a_run.wanted->GetFormID(), now, forced)) && a_run.phase == 12) {
                    if (a_run.weather) {
                        sky->ForceWeather(a_run.weather, false);
                    }
                    sky->overrideWeather = a_run.overridden;
                }
                return true;
            }
            default:
                return false;
            }
        }

        Step state(Context& ctx)
        {
            auto& run = ctx.state<Run>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.settler.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return finish(ctx, run, Step::fail("the settler is gone"));
            }
            if (!actor->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh || ctx.step() < 30) {
                return ctx.step() < 400 ? Step::next() : finish(ctx, run, Step::fail("the settler's 3D never loaded"));
            }
            if (run.phase > 0) {
                if (queueStep(run, ctx.step(), *actor, player)) {
                    return Step::next();
                }
                run.checks.report(ctx);
                return finish(ctx, run);
            }
            checkFlags(run.checks, *actor, player);
            checkGuard(run.checks, *actor);
            checkCommands(run.checks, *actor, player);
            checkTalkAndCast(run.checks, *actor);
            checkCrime(run.checks, *actor, player);
            checkValues(run.checks, *actor);
            run.phase = 1;
            run.since = ctx.step();
            return Step::next();
        }

        REBENCH_PROBE("R26", "actors-state", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1200,
                .description = "a settler of its own: tracked damage, breath, guard, favors, talk, casting, crimes, derived values, and the task queue's fly state, combat, 3D "
                               "and weather tasks, each read in the member it writes",
            },
            [](Context& ctx) -> Step {
                return state(ctx);
            });

        // ------------------------------------------------------------------------------------------------ furniture

        RE::TESFurniture* findChair()
        {
            for (auto* furniture : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>()) {
                const std::string_view model = furniture && furniture->GetModel() ? furniture->GetModel() : "";
                if (!model.empty() && furniture->GetFullName() && std::string_view(furniture->GetFullName()).contains("Chair")) {
                    return furniture;
                }
            }
            return nullptr;
        }

        /**
         * The keyword by which InCanUseForCombatFurniture answers for the actor in a_chair: put on the chair's base and taken off
         * again; null when no keyword turns the answer round.
         */
        RE::BGSKeyword* combatKeyword(RE::Actor& a_actor, RE::TESFurniture& a_chair)
        {
            const bool before = RE::ActorUtils::InCanUseForCombatFurniture(a_actor);
            for (auto* keyword : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>()) {
                if (!keyword || !std::string_view(keyword->GetFormEditorID()).contains("ombat")) {
                    continue;
                }
                const bool has = a_chair.HasKeyword(keyword);
                has ? a_chair.RemoveKeyword(keyword) : a_chair.AddKeyword(keyword);
                const bool after = RE::ActorUtils::InCanUseForCombatFurniture(a_actor);
                has ? a_chair.AddKeyword(keyword) : a_chair.RemoveKeyword(keyword);
                if (after != before) {
                    return keyword;
                }
            }
            return nullptr;
        }

        /**
         * A settler put straight into a chair, asked about it, posed in it and taken out again.
         */
        Step furniture(Context& ctx)
        {
            auto& run = ctx.state<Run>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                auto* base = findChair();
                if (!base) {
                    return Step::skip("no chair");
                }
                auto position = player.data.location;
                position.x -= std::sin(player.data.angle.z) * 250.0F;
                position.y -= std::cos(player.data.angle.z) * 250.0F;
                run.other = f4cf::game::placeInWorld(*base, position, player.data.angle.z);
                run.settler = placeSettler(ctx);
                if (const auto chair = run.other ? run.other.get() : nullptr) {
                    ctx.ownRef(chair->GetFormID());
                }
                return run.settler && run.other ? Step::next() : finish(ctx, run, Step::fail("the settler or the chair wasn't placed"));
            }
            const auto reference = run.settler.get();
            const auto chair = run.other.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor || !chair) {
                return finish(ctx, run, Step::fail("the settler or the chair is gone"));
            }
            if (run.phase == 0) {
                if (!actor->Get3D() || !chair->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh || ctx.step() < 30) {
                    return ctx.step() < 400 ? Step::next() : finish(ctx, run, Step::fail("their 3D never loaded"));
                }
                run.checks.that(!RE::ActorUtils::InCanUseForCombatFurniture(*actor), "InCanUseForCombatFurniture (standing)", "");
                const bool snapped = RE::ActorUtils::SnapIntoInteraction(*actor, *chair);
                const auto held = actor->GetInteractionHandle();
                run.checks.that(snapped && held == run.other, "SnapIntoInteraction", std::format("{}, the interaction is the chair {}", snapped, held == run.other));
                const auto* keyword = combatKeyword(*actor, *chair->GetObjectReference()->As<RE::TESFurniture>());
                run.checks.that(keyword != nullptr, "InCanUseForCombatFurniture", std::format("by the chair's keyword {}", keyword ? keyword->GetFormEditorID() : "none"));
                run.phase = 1;
                run.since = ctx.step();
                return Step::next();
            }
            auto& process = *actor->currentProcess;
            if (run.phase == 1) {
                if (!process.LoadInstantInteractionAnimations(*actor)) {
                    if (ctx.step() - run.since < 200) {
                        return Step::next();
                    }
                    run.checks.that(false, "LoadInstantInteractionAnimations", "still false after 200 frames");
                } else {
                    run.checks.that(true, "LoadInstantInteractionAnimations", std::format("true after {} frames", ctx.step() - run.since));
                }
                run.phase = 2;
                run.since = ctx.step();
                return Step::next();
            }
            if (run.phase == 2) {
                const bool posed = process.PerformInstantInteractionAnimationIfQueued(*actor, true);
                if (!posed && ctx.step() - run.since < 200) {
                    return Step::next();
                }
                run.checks.that(posed, "PerformInstantInteractionAnimationIfQueued", std::format("{} after {} frames", posed, ctx.step() - run.since));
                run.phase = 3;
                return Step::next();
            }
            const auto stateOf = [&] {
                return std::to_underlying(static_cast<const RE::ActorState*>(actor)->DoGetSitSleepState());
            };
            const auto sitting = stateOf();
            const bool had = static_cast<bool>(process.middleHigh->occupiedFurniture);
            process.ClearFurniture(*actor, RE::SIT_SLEEP_STATE::kNormal);
            const auto standing = stateOf();
            const bool has = static_cast<bool>(process.middleHigh->currentFurniture) || static_cast<bool>(process.middleHigh->occupiedFurniture);
            run.checks.that(!has && standing == 0, "ClearFurniture", std::format("state {} to {}, furniture {} to {}", sitting, standing, had, has));
            run.checks.report(ctx);
            return finish(ctx, run);
        }

        REBENCH_PROBE("R26", "actors-furniture", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 900,
                .description = "a settler of its own snapped into a chair of its own, posed there and taken out of it again: the handles and the sit state of his process",
            },
            [](Context& ctx) -> Step {
                return furniture(ctx);
            });
    }
}
