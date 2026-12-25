// Round 16a (r16a), combat: the hit, kill-force, AI, collision, fire, attack-input, explosion and casting bindings that
// Fusion Framework and LLFP-VR bind, each judged by the engine's own call of it (a watch) or by an engine function that
// reads what it changed (IsInActiveCombat, the console's ToggleCollision, the body's filter word, MagicCaster::Update).

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Equipping.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r16a_combat
{
    namespace
    {
        using namespace d_common;
        namespace game = f4cf::game;

        const RE::BGSEquipIndex MAIN_HAND{ 0 };
        constexpr auto INSTANT = static_cast<RE::MagicSystem::CastingSource>(3);
        constexpr RE::TESFormID PISTOL_10MM = 0x4822;
        constexpr RE::TESFormID STIMPAK = 0x23736;
        constexpr RE::TESFormID BOBBY_PIN = 0xA;
        constexpr auto NONE = static_cast<std::uint32_t>(-1);
        // the frames a placed settler gets to have its 3D and process
        constexpr std::uint32_t READY_FRAMES = 150;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        /**
         * A start hook on a bound function, at the address the binding's own ID gives.
         */
        template <class ID>
        re::WatchSpec specOf(std::string_view a_binding, ID a_id, std::array<std::string_view, 4> a_prologues, re::WatchShape a_shape = re::WatchShape::Ints)
        {
            const REL::Relocation<std::uintptr_t> at{ a_id };
            return { .binding = a_binding, .function = at.address(), .prologues = a_prologues, .shape = a_shape };
        }

        // The watches, prologues og / ng / ae / vr (pro.py, R/combat/notes.md). None is on a function that returns a float:
        // the hook hands back rax only, so DetermineCriticalDamage and CalcBlockActionPointsDrain are called, never watched.

        re::WatchSpec staggerSpec()
        {
            return specOf("HitData::CalculateStagger", REL::RelocationID(271587, 2236854), { "4C8BDC5557", "4C8BDC5553", "4C8BDC5553", "4C8BDC5557" });
        }

        re::WatchSpec copySpec()
        {
            return specOf("HitData::Copy", REL::RelocationID(123210, 2236860), { "48895C2410", "48895C2410", "48895C2410", "48895C2410" });
        }

        // (NiAVObject*, const hkVector4f&, float in xmm2, HitData*)
        re::WatchSpec impulseSpec()
        {
            return specOf("TESHavokUtilities::AddExplosionImpulse",
                REL::RelocationID(1092820, 2208701),
                { "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20" },
                re::WatchShape::ThisIntFloat);
        }

        re::WatchSpec notifySpec()
        {
            return specOf("TESHavokUtilities::NotifyReferenceOfDynamicMovement", REL::RelocationID(1134010, 2208695), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" });
        }

        re::WatchSpec clearDataSpec()
        {
            return specOf("AIProcess::ClearCurrentDataforProcess", REL::RelocationID(577581, 2232435), { "48895C2408", "48895C2410", "48895C2410", "48895C2408" });
        }

        re::WatchSpec noCollisionSpec()
        {
            return specOf("TESObjectREFR::SetNoCollision", REL::RelocationID(660095, 2200734), { "488B81F0000000", "4C8B81F0000000", "4C8B81F0000000", "488B81F0000000" });
        }

        re::WatchSpec stopLoopingSpec()
        {
            return specOf("EquippedWeaponData::StopLoopingFireSounds", REL::RelocationID(815659, 2232277), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" });
        }

        re::WatchSpec fireOffsetSpec()
        {
            return specOf("Actor::GetFireLocationOffset", REL::RelocationID(210509, 2231168), { "488BC4895010", "488BC45356", "488BC45356", "488BC4895010" });
        }

        re::WatchSpec rightAttackSpec()
        {
            return specOf("AttackBlockHandler::HandleRightAttackEvent", REL::VariantID(300076, 2234896, 0xFCB100), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" });
        }

        re::WatchSpec leftAttackSpec()
        {
            return specOf("AttackBlockHandler::HandleLeftAttackEvent", REL::VariantID(437499, 2234892, 0xFCAC00), { "48895C2410", "48895C2410", "48895C2410", "48895C2410" });
        }

        re::WatchSpec checkInit3DSpec()
        {
            return specOf("Explosion::CheckInit3D", REL::RelocationID(1166533, 2236681), { "405556574156", "4055535657", "4055535657", "405556574156" });
        }

        re::WatchSpec desiredTargetSpec()
        {
            return specOf("MagicCaster::SetDesiredTarget", REL::RelocationID(1329374, 2226311), { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" });
        }

        re::WatchSpec prepareSoundsSpec()
        {
            return specOf("MagicCaster::PrepareCastingSounds", REL::RelocationID(1433285, 2226324), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" });
        }

        re::WatchSpec releaseSoundSpec()
        {
            return specOf("MagicCaster::PlayReleaseSound", REL::RelocationID(1013036, 2226340), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" });
        }

        re::WatchSpec startCastSpec()
        {
            return specOf("MagicCaster::StartCast", REL::RelocationID(1219769, 2226331), { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" });
        }

        re::WatchSpec releaseCastSpec()
        {
            return specOf("MagicCaster::ReleaseCast", REL::RelocationID(549963, 2226293), { "4056574156", "4056574156", "4056574156", "4056574156" });
        }

        re::WatchSpec interruptCastSpec()
        {
            return specOf("MagicCaster::InterruptCast", REL::RelocationID(788485, 2226294), { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" });
        }

        /**
         * The calls a watch kept whose argument a_index is a_want.
         */
        std::vector<re::WatchCall> callsWith(const re::Watch& a_watch, const std::size_t a_index, const void* a_want)
        {
            std::vector<re::WatchCall> found;
            for (const auto& call : a_watch.recent()) {
                if (call.args[a_index] == reinterpret_cast<std::uint64_t>(a_want)) {
                    found.push_back(call);
                }
            }
            return found;
        }

        RE::Actor* actorOf(const RE::ObjectRefHandle& a_handle)
        {
            const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            return reference ? reference->As<RE::Actor>() : nullptr;
        }

        bool ready(RE::Actor& a_actor)
        {
            return a_actor.Get3D() && a_actor.currentProcess && a_actor.currentProcess->middleHigh;
        }

        bool about(const float a_a, const float a_b, const float a_tolerance)
        {
            return std::abs(a_a - a_b) <= a_tolerance;
        }

        // =========================================================================================================
        // R16a/combat-hit-data: a HitData of the probe's own, from the player at a settler with the 10mm pistol

        struct HitDataRun
        {
            RE::ObjectRefHandle settler;
            int phase = 0;
            std::uint32_t since = 0;
        };

        /**
         * What differs between two hits in the fields Copy writes (CL's HitData layout, which InitializeHitData's tested
         * callers read); empty when they agree.
         */
        std::string hitDifference(RE::HitData& a_to, RE::HitData& a_from)
        {
            std::string differs;
            const auto field = [&](const bool a_same, const char* a_name) {
                if (!a_same) {
                    differs += std::string(differs.empty() ? "" : ", ") + a_name;
                }
            };
            field(a_to.aggressor.native_handle() == a_from.aggressor.native_handle(), "aggressor");
            field(a_to.target.native_handle() == a_from.target.native_handle(), "target");
            field(a_to.sourceRef.native_handle() == a_from.sourceRef.native_handle(), "sourceRef");
            field(a_to.attackData.get() == a_from.attackData.get(), "attackData");
            field(a_to.weapon.object == a_from.weapon.object, "weapon");
            field(a_to.ammo == a_from.ammo, "ammo");
            field(about(a_to.healthDamage, a_from.healthDamage, 0.0001f), "healthDamage");
            field(about(a_to.totalDamage, a_from.totalDamage, 0.0001f), "totalDamage");
            field(about(a_to.physicalDamage, a_from.physicalDamage, 0.0001f), "physicalDamage");
            field(about(a_to.percentBlocked, a_from.percentBlocked, 0.0001f), "percentBlocked");
            field(a_to.stagger.underlying() == a_from.stagger.underlying(), "stagger");
            field(a_to.flags.underlying() == a_from.flags.underlying(), "flags");
            field(a_to.equipIndex.index == a_from.equipIndex.index, "equipIndex");
            field(a_to.damageLimb.underlying() == a_from.damageLimb.underlying(), "damageLimb");
            return differs;
        }

        /**
         * The synchronous part: InitializeHitData (tested) with the watches on, then the direct calls judged against
         * what the engine's own InitializeHitData stored.
         */
        std::optional<std::string> hitChecks(Context& ctx, RE::Actor& a_settler, re::Watch& a_stagger)
        {
            auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL_10MM);
            if (!weapon) {
                return "no 10mm pistol form";
            }
            a_stagger.clear();
            RE::ScopedHitData hit;
            hit->InitializeHitData(&player(), &a_settler, RE::BGSObjectInstanceT<RE::TESObjectWEAP>{ weapon, nullptr }, MAIN_HAND, false);
            const auto stored = hit->stagger.underlying();

            // CalculateStagger: InitializeHitData calls it on its hit (OG 0xFBE869) and stores eax in stagger (0xFBE88A)
            const auto calls = callsWith(a_stagger, 0, hit.get());
            ctx.note("CalculateStagger by InitializeHitData", std::format("{} calls on the probe's hit, stagger {}", calls.size(), stored));
            if (calls.empty()) {
                return "InitializeHitData never called CalculateStagger on its hit";
            }
            for (const auto& call : calls) {
                if (call.args[1] != reinterpret_cast<std::uint64_t>(&player()) || call.args[2] != reinterpret_cast<std::uint64_t>(&a_settler)) {
                    return "the engine's CalculateStagger call isn't (hit, player, settler)";
                }
                if (static_cast<std::uint32_t>(call.result) != stored) {
                    return std::format("the engine's CalculateStagger returned {}, InitializeHitData stored {}", static_cast<std::uint32_t>(call.result), stored);
                }
            }
            const auto direct = std::to_underlying(hit->CalculateStagger(&player(), &a_settler));
            ctx.note("CalculateStagger direct", std::format("{}", direct));
            if (static_cast<std::uint32_t>(direct) != stored) {
                return std::format("CalculateStagger called directly gives {}, the engine's own call {}", direct, stored);
            }

            // Copy: every field it copies equals the source's
            RE::ScopedHitData copy;
            copy->Copy(*hit);
            if (const auto differs = hitDifference(*copy, *hit); !differs.empty()) {
                return "HitData::Copy left these fields unlike the source: " + differs;
            }

            // DetermineCriticalDamage with kIgnoreCritical (flags bit 12, OG 0xFC1B83) skips the roll: no crit, nothing added
            RE::ScopedHitData ignored;
            ignored->Copy(*hit);
            ignored->flags.reset(RE::HitData::Flag::kCritical);
            ignored->flags.set(RE::HitData::Flag::kIgnoreCritical);
            const float before = ignored->healthDamage;
            const float none = ignored->DetermineCriticalDamage();
            ctx.note("DetermineCriticalDamage with kIgnoreCritical", std::format("{}, health damage {} -> {}", none, before, ignored->healthDamage));
            if (!f4cf::common::fEqual(none, 0.0f) || ignored->flags.any(RE::HitData::Flag::kCritical) || !f4cf::common::fEqual(before, ignored->healthDamage)) {
                return "DetermineCriticalDamage rolled a critical on a hit flagged kIgnoreCritical";
            }
            // without the flag: a critical sets kCritical and starts from the weapon's own critical multiplier (record + 0x29C
            // = weaponData.criticalDamageMult without an instance, OG 0xFC1CEB), which the perks' entry point then changes
            RE::ScopedHitData rolled;
            rolled->Copy(*hit);
            rolled->flags.reset(RE::HitData::Flag::kIgnoreCritical, RE::HitData::Flag::kCritical);
            const float extra = rolled->DetermineCriticalDamage();
            const bool critical = rolled->flags.any(RE::HitData::Flag::kCritical);
            ctx.note("DetermineCriticalDamage rolled",
                std::format("{}, critical {}, mult {} (the pistol's record {})", extra, critical, rolled->criticalDamageMult, weapon->weaponData.criticalDamageMult));
            if (critical && !(rolled->criticalDamageMult > 0.0f)) {
                return "a critical took no multiplier";
            }
            if (!critical && !f4cf::common::fEqual(extra, 0.0f)) {
                return "DetermineCriticalDamage added damage without a critical";
            }

            // CalcBlockActionPointsDrain: stagger x fActionPointsBlockStaggerMult + fActionPointsBlockBase + percentBlocked x
            // totalDamage x fActionPointsBlockDmgMult, game settings the four exes' code reads (OG 0x6604C0, NG 0x6781A0, AE
            // 0x6CBDF0, VR 0x64E850)
            const auto gmst = [](const char* a_name) {
                auto* settings = RE::GameSettingCollection::GetSingleton();
                const auto* setting = settings ? settings->GetSetting(a_name) : nullptr;
                return setting ? setting->GetFloat() : std::numeric_limits<float>::quiet_NaN();
            };
            const float staggerMult = gmst("fActionPointsBlockStaggerMult");
            const float base = gmst("fActionPointsBlockBase");
            const float damageMult = gmst("fActionPointsBlockDmgMult");
            copy->percentBlocked = 0.5f;
            const float drain = RE::CombatFormulas::CalcBlockActionPointsDrain(*copy);
            const float expected = static_cast<float>(copy->stagger.underlying()) * staggerMult + base + 0.5f * copy->totalDamage * damageMult;
            ctx.note("CalcBlockActionPointsDrain",
                std::format("{} for stagger {}, total {}, half blocked (expected {}; settings {} / {} / {})",
                    drain,
                    copy->stagger.underlying(),
                    copy->totalDamage,
                    expected,
                    staggerMult,
                    base,
                    damageMult));
            if (!about(drain, expected, 0.01f)) {
                return std::format("CalcBlockActionPointsDrain gives {}, the engine's formula {}", drain, expected);
            }
            return std::nullopt;
        }

        Step hitDataStep(Context& ctx)
        {
            auto& run = ctx.state<HitDataRun>();
            const auto specs = std::vector{ staggerSpec(), copySpec() };
            const auto watches = installAll(ctx, specs);
            const auto finish = [&](Step a_outcome) {
                removeSettler(ctx, run.settler);
                return a_outcome;
            };
            if (run.phase == 0) {
                for (auto* watch : watches) {
                    if (!watch->written()) {
                        return Step::fail(std::string(watch == watches[0] ? "CalculateStagger" : "Copy") + " watch not written: " + watch->failure());
                    }
                }
                // the engine's own Copy (AIProcess::SetLastHitData, OG 0xE7894D) as the settler takes the hit: judged while it
                // runs, the source being DoHitMe's hit
                keepText(*watches[1], [](const re::WatchCall& a_call) -> std::string {
                    auto* to = reinterpret_cast<RE::HitData*>(a_call.args[0]);
                    auto* from = reinterpret_cast<RE::HitData*>(a_call.args[1]);
                    if (!to || !from) {
                        return "null";
                    }
                    const auto differs = hitDifference(*to, *from);
                    return std::format("target {:X} {}", from->target.native_handle(), differs.empty() ? "same" : "differs: " + differs);
                });
                run.settler = placeSettler(ctx);
                run.phase = 1;
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            auto* settler = actorOf(run.settler);
            if (!settler) {
                return finish(Step::fail("the settler is gone"));
            }
            if (run.phase == 1) {
                if (!ready(*settler)) {
                    return ctx.frame() < READY_FRAMES ? Step::next() : finish(Step::fail("the settler never had its 3D and process"));
                }
                if (const auto why = hitChecks(ctx, *settler, *watches[0])) {
                    return finish(Step::fail(*why));
                }
                watches[1]->clear();
                player().CombatHit(settler, MAIN_HAND, nullptr);
                run.since = ctx.frame();
                run.phase = 2;
                return Step::next();
            }
            // the queued hit (TaskQueueInterface::QueueActorHitMe) reaches DoHitMe -> SetLastHitData -> Copy a few frames on
            const auto target = std::format("target {:X} ", settler->GetHandle().native_handle());
            std::vector<std::string> onSettler;
            for (const auto& call : watches[1]->recent()) {
                if (const auto text = keptText(*watches[1], call); text.starts_with(target)) {
                    onSettler.push_back(text);
                }
            }
            if (onSettler.empty() && ctx.frame() < run.since + 90) {
                return Step::next();
            }
            ctx.note("Copy by SetLastHitData", onSettler.empty() ? "0 calls on the settler's hit" : std::format("{} calls, the last: {}", onSettler.size(), onSettler.back()));
            for (const auto& text : onSettler) {
                if (!text.ends_with("same")) {
                    return finish(Step::fail("the engine's own Copy left the process's last hit unlike DoHitMe's: " + text));
                }
            }
            return finish(
                Step::pass("CalculateStagger is what InitializeHitData calls and stores; Copy, DetermineCriticalDamage and CalcBlockActionPointsDrain agree with the engine"));
        }

        // =========================================================================================================
        // R16a/combat-kill-force: a settler placed, knocked down, killed, then pushed by DoWeaponKillForce

        struct KillRun
        {
            RE::ObjectRefHandle settler;
            int phase = 0;
            std::uint32_t since = 0;
            std::shared_ptr<RE::ScopedHitData> hit;
            std::size_t notified = 0;
        };

        /**
         * The impulse calls on a_root: its 3D root as AddExplosionImpulse's first argument, with a force.
         */
        std::vector<re::WatchCall> impulsesOn(const re::Watch& a_watch, const RE::NiAVObject* a_root)
        {
            auto calls = callsWith(a_watch, 0, a_root);
            std::erase_if(calls, [](const re::WatchCall& a_call) {
                return !std::isfinite(a_call.floats[0]);
            });
            return calls;
        }

        Step killStep(Context& ctx)
        {
            auto& run = ctx.state<KillRun>();
            const auto specs = std::vector{ impulseSpec(), notifySpec() };
            const auto watches = installAll(ctx, specs);
            auto& impulse = *watches[0];
            auto& notify = *watches[1];
            const auto finish = [&](Step a_outcome) {
                removeSettler(ctx, run.settler);
                run.hit.reset();
                return a_outcome;
            };
            if (run.phase == 0) {
                if (!impulse.written() || !notify.written()) {
                    return Step::fail("a watch wasn't written: " + impulse.failure() + notify.failure());
                }
                impulse.clear();
                notify.clear();
                // the watches go on before the settler is placed: Actor::InitHavok (OG 0xD76260) notifies the new body
                run.settler = placeSettler(ctx);
                run.phase = 1;
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            auto* settler = actorOf(run.settler);
            if (!settler) {
                return finish(Step::fail("the settler is gone"));
            }
            switch (run.phase) {
            case 1:
                if (!ready(*settler)) {
                    return ctx.frame() < READY_FRAMES ? Step::next() : finish(Step::fail("the settler never had its 3D and process"));
                }
                if (ctx.frame() < 30) {
                    return Step::next();
                }
                run.notified = callsWith(notify, 0, settler).size();
                ctx.note("NotifyReferenceOfDynamicMovement as the settler loaded", std::format("{} calls on it", run.notified));
                // AIProcess::KnockExplosion queues the knock (QueueActorKnockExplosion); its task (OG 803087) pushes the body
                // with AddExplosionImpulse (OG 0xE83E8D)
                settler->currentProcess->KnockExplosion(settler, player().data.location, 15.0f);
                run.since = ctx.frame();
                run.phase = 2;
                return Step::next();
            case 2:
                if (impulsesOn(impulse, settler->Get3D()).empty() && ctx.frame() < run.since + 120) {
                    return Step::next();
                }
                ctx.note("AddExplosionImpulse by the knock", std::format("{} calls on the settler's 3D", impulsesOn(impulse, settler->Get3D()).size()));
                if (ctx.frame() < run.since + 120) {
                    return Step::next();
                }
                // Actor::KillImpl calls DoWeaponKillForce (OG 0xDB424D) and NotifyReferenceOfDynamicMovement (OG 0xDB40A6)
                notify.clear();
                settler->KillImpl(&player(), 1000.0f, true, false);
                run.since = ctx.frame();
                run.phase = 3;
                return Step::next();
            case 3:
                if (ctx.frame() < run.since + 60) {
                    return Step::next();
                }
                {
                    run.notified += callsWith(notify, 0, settler).size();
                    ctx.note("NotifyReferenceOfDynamicMovement by the death", std::format("{} calls on the settler", callsWith(notify, 0, settler).size()));
                    // DoWeaponKillForce with a hit of the probe's own: the impulse it gives the body carries that hit as its
                    // fourth argument (OG 0xE07776: r9 = the eighth argument) and the body's root as its first
                    auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL_10MM);
                    run.hit = std::make_shared<RE::ScopedHitData>();
                    if (weapon) {
                        (*run.hit)->InitializeHitData(&player(), settler, RE::BGSObjectInstanceT<RE::TESObjectWEAP>{ weapon, nullptr }, MAIN_HAND, false);
                    }
                    auto from = player().data.location;
                    auto to = settler->data.location;
                    impulse.clear();
                    settler->DoWeaponKillForce(&player(), 50.0f, 1.0f, from, to, false, run.hit->get());
                    const auto pushed = callsWith(impulse, 3, run.hit->get());
                    ctx.note("AddExplosionImpulse by DoWeaponKillForce",
                        pushed.empty()
                            ? "none"
                            : std::format("{} calls, root {}, force {}", pushed.size(), className(reinterpret_cast<const void*>(pushed.back().args[0])), pushed.back().floats[0]));
                    if (pushed.empty()) {
                        return finish(Step::fail("DoWeaponKillForce on the dead settler gave its body no impulse carrying the probe's hit"));
                    }
                    // the root is Actor::GetRoot3D's (OG 966488): noted against Get3D, not judged
                    ctx.note("impulse root is the settler's Get3D", std::format("{}", pushed.back().args[0] == reinterpret_cast<std::uint64_t>(settler->Get3D())));
                    if (pushed.back().args[0] == 0 || !std::isfinite(pushed.back().floats[0])) {
                        return finish(Step::fail("DoWeaponKillForce's impulse has no body or no force"));
                    }
                }
                break;
            default:
                break;
            }
            // the engine's own calls on the settler: NotifyReferenceOfDynamicMovement on load (Actor::InitHavok) or death
            // (KillImpl, KillDying); only a call whose reference is the settler counts
            ctx.note("NotifyReferenceOfDynamicMovement", run.notified ? std::format("{} calls on the settler", run.notified) : std::string("0 calls on the settler (not judged)"));
            return finish(Step::pass("DoWeaponKillForce pushes the body through AddExplosionImpulse with the hit it was given; the engine's own calls are noted"));
        }

        // =========================================================================================================
        // R16a/combat-ai-flags: a settler's combat flag, collision, console collision toggle and package data

        struct AiRun
        {
            RE::ObjectRefHandle settler;
            int phase = 0;
            std::uint32_t since = 0;
            std::uint32_t filterBefore = 0;
            std::uint64_t firstToggle = 2;
        };

        // the bit Actor::DisableCollision sets (VR 0xDC43F1: bts r8d, 0xF) in the filter of a body on layer 0x1E
        constexpr std::uint32_t DISABLE_BIT = 1u << 15;
        constexpr std::uint32_t CHARCONTROLLER_LAYER = 0x1E;

        /**
         * Set/GetIgnoringCombat against Actor::IsInActiveCombat (tested), which is IsInCombat && !GetIgnoringCombat
         * (OG 0xDFF2B0): an engine reader of the flag, inlined or not.
         */
        std::optional<std::string> ignoringChecks(Context& ctx, RE::Actor& a_settler)
        {
            auto& process = *a_settler.currentProcess;
            const bool was = process.GetIgnoringCombat();
            a_settler.StartCombat(&player());
            const bool fighting = a_settler.IsInActiveCombat();
            process.SetIgnoringCombat(true);
            const bool ignoredActive = a_settler.IsInActiveCombat();
            const bool ignoredRead = process.GetIgnoringCombat();
            process.SetIgnoringCombat(false);
            const bool backActive = a_settler.IsInActiveCombat();
            const bool backRead = process.GetIgnoringCombat();
            process.SetIgnoringCombat(was);
            RE::ProcessLists::GetSingleton()->StopCombatAndAlarmOnActor(&a_settler, false);
            ctx.note("in active combat: fighting / ignoring / not ignoring",
                std::format("{} / {} / {} (GetIgnoringCombat {} / {})", fighting, ignoredActive, backActive, ignoredRead, backRead));
            if (!fighting) {
                return "StartCombat didn't bring the settler into active combat";
            }
            if (ignoredActive || !backActive) {
                return "IsInActiveCombat doesn't follow SetIgnoringCombat";
            }
            if (!ignoredRead || backRead) {
                return "GetIgnoringCombat doesn't answer what IsInActiveCombat read";
            }
            return std::nullopt;
        }

        Step aiStep(Context& ctx)
        {
            auto& run = ctx.state<AiRun>();
            const auto specs = std::vector{ clearDataSpec(), noCollisionSpec() };
            const auto watches = installAll(ctx, specs);
            auto& clearData = *watches[0];
            auto& noCollision = *watches[1];
            const auto finish = [&](Step a_outcome) {
                removeSettler(ctx, run.settler);
                return a_outcome;
            };
            if (run.phase == 0) {
                if (!clearData.written() || !noCollision.written()) {
                    return Step::fail("a watch wasn't written: " + clearData.failure() + noCollision.failure());
                }
                clearData.clear();
                run.settler = placeSettler(ctx);
                run.phase = 1;
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            auto* settler = actorOf(run.settler);
            if (!settler) {
                return finish(Step::fail("the settler is gone"));
            }
            auto* controller = settler->currentProcess ? settler->currentProcess->GetCharController() : nullptr;
            const auto filter = [&] {
                return controller ? controller->GetCollisionFilterInfo() : 0xFFFFFFFFu;
            };
            const auto later = [&](const std::uint32_t a_frames) {
                return ctx.frame() >= run.since + a_frames;
            };
            switch (run.phase) {
            case 1:
                if (!ready(*settler) || !controller) {
                    return ctx.frame() < READY_FRAMES ? Step::next() : finish(Step::fail("the settler never had its 3D, process and character controller"));
                }
                if (const auto why = ignoringChecks(ctx, *settler)) {
                    return finish(Step::fail(*why));
                }
                // Disable/EnableCollision queue the controller's filter word with bit 15 set / cleared
                // (TaskQueueInterface::QueueHavokCollisionFilterChange): read back through the body's own CFilter getter
                run.filterBefore = filter();
                ctx.note("controller filter before", std::format("{:08X}", run.filterBefore));
                settler->DisableCollision();
                run.since = ctx.frame();
                run.phase = 2;
                return Step::next();
            case 2:
                if ((run.filterBefore & 0x7F) == CHARCONTROLLER_LAYER && (filter() & DISABLE_BIT) == 0 && !later(30)) {
                    return Step::next();
                }
                ctx.note("controller filter after DisableCollision", std::format("{:08X}", filter()));
                if ((run.filterBefore & 0x7F) == CHARCONTROLLER_LAYER && (filter() & DISABLE_BIT) == 0) {
                    return finish(Step::fail("DisableCollision never had the controller's filter take bit 15"));
                }
                settler->EnableCollision();
                run.since = ctx.frame();
                run.phase = 3;
                return Step::next();
            case 3:
                if ((run.filterBefore & 0x7F) == CHARCONTROLLER_LAYER && (filter() & DISABLE_BIT) != 0 && !later(30)) {
                    return Step::next();
                }
                ctx.note("controller filter after EnableCollision", std::format("{:08X}", filter()));
                if ((run.filterBefore & 0x7F) != CHARCONTROLLER_LAYER) {
                    ctx.note("collision", "the controller isn't on layer 0x1E: the functions leave its filter alone, not judged");
                } else if ((filter() & DISABLE_BIT) != 0) {
                    return finish(Step::fail("EnableCollision never cleared bit 15 of the controller's filter"));
                }
                // the console's ToggleCollision on a reference (OG 0x518170): SetNoCollision(ref, !GetNoCollision(ref))
                noCollision.clear();
                RE::Console::ExecuteCommand(std::format("{:08X}.tcl", settler->GetFormID()).c_str());
                run.since = ctx.frame();
                run.phase = 4;
                return Step::next();
            case 4:
            case 5: {
                const auto calls = callsWith(noCollision, 0, settler);
                if (calls.empty()) {
                    return later(30) ? finish(Step::fail("the console's tcl on the settler never called SetNoCollision on it")) : Step::next();
                }
                const auto value = calls.back().args[1] & 0xFF;
                if (run.phase == 4) {
                    run.firstToggle = value;
                    // put back what the console changed, through the binding: the console's next read must see it
                    settler->SetNoCollision(value == 0);
                    noCollision.clear();
                    RE::Console::ExecuteCommand(std::format("{:08X}.tcl", settler->GetFormID()).c_str());
                    run.since = ctx.frame();
                    run.phase = 5;
                    return Step::next();
                }
                settler->SetNoCollision(value == 0);
                ctx.note("tcl's SetNoCollision values", std::format("{} then {}", run.firstToggle, value));
                if (value != run.firstToggle) {
                    return finish(Step::fail("after SetNoCollision put the flag back, the console's GetNoCollision read something else"));
                }
                clearData.clear();
                settler->EvaluatePackage(true, true);
                run.since = ctx.frame();
                run.phase = 6;
                return Step::next();
            }
            default:
                break;
            }
            // Actor::EvaluatePackage (OG 0xD7FCEB / 0xD7FE68) clears the process's package data for the actor
            const auto calls = callsWith(clearData, 1, settler);
            if (calls.empty() && !later(60)) {
                return Step::next();
            }
            ctx.note("ClearCurrentDataforProcess on the settler", std::format("{} calls", calls.size()));
            if (calls.empty()) {
                return finish(Step::skip("the settler's package evaluation never cleared its process data in 60 frames"));
            }
            for (const auto& call : calls) {
                if (call.args[0] != reinterpret_cast<std::uint64_t>(settler->currentProcess)) {
                    return finish(Step::fail("ClearCurrentDataforProcess ran for the settler on another process"));
                }
            }
            return finish(Step::pass("IsInActiveCombat, the body's filter, the console's tcl and EvaluatePackage see what the bindings did"));
        }

        // =========================================================================================================
        // R16a/combat-fire: the player's gun: its fire location, its looping fire sounds, the attack buttons

        /**
         * Copies of an object the probe added to the player, who had none; its end removes them all.
         */
        class Given
        {
        public:
            explicit Given(RE::TESBoundObject& a_object, const std::uint32_t a_count)
                : _object(a_object)
            {
                game::addToInventory(player(), a_object, a_count);
            }

            Given(const Given&) = delete;
            Given& operator=(const Given&) = delete;

            ~Given()
            {
                const auto stacks = game::getInventoryStacks(player(), _object);
                for (auto it = stacks.rbegin(); it != stacks.rend(); ++it) {
                    game::removeStack(player(), *it);
                }
            }

        private:
            RE::TESBoundObject& _object;
        };

        /**
         * What GetFireLocationOffset was given and gave on the engine's call, read while it ran (its stance and aim angles
         * are on GetCurrentFireLocation's stack).
         */
        struct FireCapture
        {
            bool seen = false;
            RE::ActorStance stance{};
            RE::NiPoint2 aim{};
            RE::NiPoint3 offset{};
            bool result = false;
        };

        FireCapture& fireCapture()
        {
            static FireCapture capture;
            return capture;
        }

        struct FireRun
        {
            std::shared_ptr<Given> gun;
            std::shared_ptr<Given> ammo;
            RE::TESObjectWEAP* fresh = nullptr;
            RE::BGSObjectInstance before{ nullptr, nullptr };
            bool wasDrawn = false;
            int phase = 0;
            std::uint32_t since = 0;
            RE::INPUT_DEVICE rightDevice = RE::INPUT_DEVICE::kNone;
            std::uint32_t rightKey = NONE;
            RE::INPUT_DEVICE leftDevice = RE::INPUT_DEVICE::kNone;
            std::uint32_t leftKey = NONE;
        };

        /**
         * The first device whose main gameplay map binds one of a_names, and its key.
         */
        std::pair<RE::INPUT_DEVICE, std::uint32_t> mappedButton(Context& ctx, const std::array<std::string_view, 2>& a_names)
        {
            using D = RE::INPUT_DEVICE;
            std::vector<D> devices{ D::kMouse, D::kKeyboard, D::kGamepad };
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
            devices.insert(devices.end(), { D::kVive, D::kOculus, D::kWindowsMR });
#endif
            for (const auto name : a_names) {
                for (const auto device : devices) {
                    const auto key = RE::ControlMap::GetSingleton()->GetMappedKey(name, device);
                    if (key != RE::ControlMap::kInvalid) {
                        ctx.note(std::format("{} mapped", name), std::format("device {} key {:X}", std::to_underlying(device), key));
                        return { device, key };
                    }
                }
            }
            return { D::kNone, NONE };
        }

        bool settled(const RE::WEAPON_STATE a_state)
        {
            return a_state == RE::WEAPON_STATE::kSheathed || a_state == RE::WEAPON_STATE::kDrawn;
        }

        /**
         * The held gun with its equipped data, or nothing.
         */
        std::optional<game::EquippedWeapon> heldGun()
        {
            auto held = game::getHeldWeapon(player());
            if (!held || !held->equipped || !held->weapon->weaponData.ammo) {
                return std::nullopt;
            }
            return held;
        }

        /**
         * The fire location, the looping fire sounds: both synchronous, with the gun in hand.
         */
        std::optional<std::string> gunChecks(Context& ctx, re::Watch& a_fireOffset, re::Watch& a_stopLooping)
        {
            const auto held = heldGun();
            if (!held) {
                return "no gun with equipped data in the player's hand";
            }

            // GetCurrentFireLocation (OG 0xE04552) calls GetFireLocationOffset, then adds the offset turned by the
            // actor's rotation to its position: the offset's length is the fire location's distance from the actor
            auto& capture = fireCapture();
            capture = {};
            a_fireOffset.setAfter([](const re::WatchCall& a_call) {
                if (a_call.args[0] != reinterpret_cast<std::uint64_t>(RE::PlayerCharacter::GetSingleton())) {
                    return;
                }
                auto& seen = fireCapture();
                seen.seen = true;
                seen.stance = *reinterpret_cast<const RE::ActorStance*>(a_call.args[2]);
                seen.aim = *reinterpret_cast<const RE::NiPoint2*>(a_call.args[3]);
                seen.offset = *reinterpret_cast<const RE::NiPoint3*>(a_call.args[4]);
                seen.result = (a_call.result & 0xFF) != 0;
            });
            RE::NiPoint3 location{};
            const bool found = player().GetCurrentFireLocation(MAIN_HAND, location);
            a_fireOffset.setAfter({});
            if (!capture.seen) {
                return "GetCurrentFireLocation never called GetFireLocationOffset for the player";
            }
            const auto distance = location.GetDistance(player().data.location);
            const auto length = std::sqrt(capture.offset.x * capture.offset.x + capture.offset.y * capture.offset.y + capture.offset.z * capture.offset.z);
            ctx.note("fire location",
                std::format("found {}, engine's offset ({:.2f} {:.2f} {:.2f}) result {}, {:.2f} from the player",
                    found,
                    capture.offset.x,
                    capture.offset.y,
                    capture.offset.z,
                    capture.result,
                    distance));
            if (found != capture.result) {
                return "GetCurrentFireLocation's answer isn't its GetFireLocationOffset call's";
            }
            if (found && !about(distance, length, 1.0f)) {
                return std::format("the fire location lies {} from the player, the offset is {} long", distance, length);
            }
            RE::NiPoint3 direct{};
            const bool directResult = player().GetFireLocationOffset(MAIN_HAND, capture.stance, capture.aim, direct);
            if (directResult != capture.result || !about(direct.x, capture.offset.x, 0.01f) || !about(direct.y, capture.offset.y, 0.01f) ||
                !about(direct.z, capture.offset.z, 0.01f)) {
                return std::format("GetFireLocationOffset called directly with the engine's stance and aim gives {} ({} {} {})", directResult, direct.x, direct.y, direct.z);
            }

            // SetAttackState (tested) from the gun's firing state (0x10) to none stops the looping fire sounds of the
            // EquippedWeaponData it changed (OG 0xE008E0..0xE008F3)
            a_stopLooping.clear();
            player().SetAttackState(MAIN_HAND, static_cast<RE::ATTACK_STATE_ENUM>(0x10));
            player().SetAttackState(MAIN_HAND, RE::ATTACK_STATE_ENUM::kNone);
            const auto stops = callsWith(a_stopLooping, 0, held->equipped.get());
            ctx.note("StopLoopingFireSounds by SetAttackState", std::format("{} calls on the gun's {}", stops.size(), className(held->equipped.get())));
            if (stops.empty()) {
                return "SetAttackState from firing to none never stopped the held gun's looping fire sounds";
            }
            if (className(held->equipped.get()) != "EquippedWeaponData") {
                return "the held gun's equipped data isn't an EquippedWeaponData";
            }
            return std::nullopt;
        }

        /**
         * Keeps what each attack-handler call was handed: the button's user event and value.
         */
        void keepButton(re::Watch& a_watch)
        {
            keepText(a_watch, [](const re::WatchCall& a_call) -> std::string {
                const auto* event = reinterpret_cast<const RE::ButtonEvent*>(a_call.args[1]);
                if (!event || className(event) != "ButtonEvent") {
                    return "not a ButtonEvent";
                }
                return std::format("{} {}", event->strUserEvent.c_str(), event->value);
            });
        }

        /**
         * The handler's calls the engine made on the player's attack handler, with the user events they carried.
         */
        std::vector<std::string> handlerCalls(const re::Watch& a_watch)
        {
            const auto* handler = RE::PlayerControls::GetSingleton()->attackHandler;
            std::vector<std::string> texts;
            for (const auto& call : callsWith(a_watch, 0, handler)) {
                texts.push_back(keptText(a_watch, call));
            }
            return texts;
        }

        Step finishFire(Context& ctx, FireRun& a_run, Step a_outcome)
        {
            auto* manager = RE::ActorEquipManager::GetSingleton();
            if (a_run.fresh) {
                const auto held = game::getHeldWeapon(player());
                if (held && held->weapon == a_run.fresh) {
                    const RE::BGSObjectInstance instance{ a_run.fresh, nullptr };
                    manager->UnequipObject(&player(), &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
                }
                // the player's own weapon back: a later probe that equips needs the hand as the run started
                if (a_run.before.object && player().GetInventoryObjectCount(static_cast<RE::TESBoundObject*>(a_run.before.object)) > 0) {
                    manager->EquipObject(&player(), a_run.before, 0, 1, nullptr, false, false, false, true, false);
                }
            }
            a_run.gun.reset();
            a_run.ammo.reset();
            a_run.fresh = nullptr;
            ctx.note("weapon drawn at the end", std::format("{} (was {})", player().GetWeaponMagicDrawn(), a_run.wasDrawn));
            return a_outcome;
        }

        Step fireStep(Context& ctx)
        {
            auto& run = ctx.state<FireRun>();
            const auto specs = std::vector{ fireOffsetSpec(), stopLoopingSpec(), rightAttackSpec(), leftAttackSpec() };
            const auto watches = installAll(ctx, specs);
            auto* queue = RE::BSInputEventQueue::GetSingleton();
            const auto later = [&](const std::uint32_t a_frames) {
                return ctx.frame() >= run.since + a_frames;
            };
            const auto advance = [&] {
                run.since = ctx.frame();
                ++run.phase;
                return Step::next();
            };
            switch (run.phase) {
            case 0:
                for (auto* watch : watches) {
                    if (!watch->written()) {
                        return Step::fail("a watch wasn't written: " + watch->failure());
                    }
                }
                // the drawn state is read from a settled weapon only: a draw or sheathe in flight would be put back wrong
                if (!settled(player().GetWeaponState()) && !later(300)) {
                    return Step::next();
                }
                run.wasDrawn = player().GetWeaponMagicDrawn();
                if (!heldGun()) {
                    // no gun in hand: a vanilla one of the probe's own, the hand's weapon given back at the end
                    for (const RE::TESFormID id : { 0x4822u, 0x24F55u }) {
                        auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                        if (weapon && weapon->weaponData.ammo && player().GetInventoryObjectCount(weapon) == 0) {
                            run.fresh = weapon;
                            break;
                        }
                    }
                    if (!run.fresh) {
                        return Step::fail("no gun in hand and no vanilla gun the player has none of");
                    }
                    if (player().GetInventoryObjectCount(run.fresh->weaponData.ammo) == 0) {
                        run.ammo = std::make_shared<Given>(*run.fresh->weaponData.ammo, 10);
                    }
                    run.gun = std::make_shared<Given>(*run.fresh, 1);
                    run.before = player().GetCurrentWeapon(MAIN_HAND);
                    RE::ActorEquipManager::GetSingleton()->EquipObject(&player(), RE::BGSObjectInstance(run.fresh, nullptr), 0, 1, nullptr, false, false, true, true, false);
                }
                return advance();
            case 1:
                if (!heldGun()) {
                    return later(400) ? finishFire(ctx, run, Step::fail("the gun never got into the player's hand")) : Step::next();
                }
                if (const auto why = gunChecks(ctx, *watches[0], *watches[1])) {
                    return finishFire(ctx, run, Step::fail(*why));
                }
                std::tie(run.rightDevice, run.rightKey) = mappedButton(ctx, { "PrimaryAttack", "RightAttack" });
                std::tie(run.leftDevice, run.leftKey) = mappedButton(ctx, { "SecondaryAttack", "LeftAttack" });
                keepButton(*watches[2]);
                keepButton(*watches[3]);
                watches[2]->clear();
                watches[3]->clear();
                // the attack button pressed and released through the game's own input queue: PlayerControls hands it to
                // AttackBlockHandler::HandleEvent (OG 0xF49160), which calls the right/left handler
                if (run.rightKey != NONE) {
                    queue->AddButtonEvent(run.rightDevice, 0, static_cast<std::int32_t>(run.rightKey), 1.0f, 0.0f);
                }
                return advance();
            case 2:
                if (!later(10)) {
                    return Step::next();
                }
                if (run.rightKey != NONE) {
                    queue->AddButtonEvent(run.rightDevice, 0, static_cast<std::int32_t>(run.rightKey), 0.0f, 0.15f);
                }
                return advance();
            case 3:
                if (!later(20)) {
                    return Step::next();
                }
                if (run.leftKey != NONE) {
                    queue->AddButtonEvent(run.leftDevice, 0, static_cast<std::int32_t>(run.leftKey), 1.0f, 0.0f);
                }
                return advance();
            case 4:
                if (!later(10)) {
                    return Step::next();
                }
                if (run.leftKey != NONE) {
                    queue->AddButtonEvent(run.leftDevice, 0, static_cast<std::int32_t>(run.leftKey), 0.0f, 0.15f);
                }
                return advance();
            case 5:
                // the shot may have drawn the gun: back to how it was, from a settled state only
                if (!later(30) || (!settled(player().GetWeaponState()) && !later(300))) {
                    return Step::next();
                }
                if (settled(player().GetWeaponState()) && player().GetWeaponMagicDrawn() != run.wasDrawn) {
                    player().DrawWeaponMagicHands(run.wasDrawn);
                }
                return advance();
            default:
                break;
            }
            if (!later(60) && !settled(player().GetWeaponState())) {
                return Step::next();
            }
            std::vector<std::optional<std::string>> checks;
            std::uint32_t judged = 0;
            for (const auto& [watch, name, key] :
                { std::tuple{ watches[2], "HandleRightAttackEvent", run.rightKey }, std::tuple{ watches[3], "HandleLeftAttackEvent", run.leftKey } }) {
                const auto texts = handlerCalls(*watch);
                ctx.note(name,
                    key == NONE ? "no button mapped" : std::format("{} calls on the player's handler{}", texts.size(), texts.empty() ? "" : ", the last: " + texts.back()));
                for (const auto& text : texts) {
                    if (text == "not a ButtonEvent") {
                        checks.emplace_back(std::format("{} was handed something other than a ButtonEvent", name));
                    }
                }
                judged += texts.empty() ? 0 : 1;
            }
            if (const auto why = firstOf(checks)) {
                return finishFire(ctx, run, Step::fail(*why));
            }
            if (judged == 0) {
                ctx.note("attack handlers", "the queued buttons reached neither handler (not judged)");
            }
            return finishFire(ctx, run, Step::pass("GetFireLocationOffset and StopLoopingFireSounds are what the engine's own callers reach; the attack handlers are noted"));
        }

        // =========================================================================================================
        // R16a/combat-explosion: an explosion placed far off: its update starts its sounds once its 3D is there

        RE::BGSExplosion* explosionBase()
        {
            RE::BGSExplosion* found = nullptr;
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSExplosion>()) {
                if (!base || !(base->data.damage > 0.0f) || base->data.spawnProjectile || base->data.impactPlacedObject) {
                    continue;
                }
                if (!found || base->data.outerRadius < found->data.outerRadius) {
                    found = base;
                }
            }
            return found;
        }

        struct ExplosionRun
        {
            RE::ObjectRefHandle handle;
            const void* explosion = nullptr;
        };

        Step explosionStep(Context& ctx)
        {
            auto& run = ctx.state<ExplosionRun>();
            auto& watch = re::installWatch(checkInit3DSpec());
            if (ctx.step() == 0) {
                if (!watch.written()) {
                    return Step::fail("the CheckInit3D watch wasn't written: " + watch.failure());
                }
                auto* base = explosionBase();
                if (!base) {
                    return Step::fail("no explosion base with damage that spawns nothing");
                }
                watch.clear();
                const float away = (std::max)(1500.0f, base->data.outerRadius + 1000.0f);
                auto position = player().data.location;
                position.x += std::sin(player().data.angle.z) * away;
                position.y += std::cos(player().data.angle.z) * away;
                position.z += 300.0f;
                run.handle = game::placeInWorld(*base, position, 0.0f);
                const auto reference = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                run.explosion = reference.get();
                ctx.note("explosion", std::format("{:08X}, {}", base->GetFormID(), className(run.explosion)));
                return reference ? Step::next() : Step::fail("PlaceAtMe of the explosion base gave no reference");
            }
            // Explosion::Update (vtable slot 0xC7, OG 0xFAC4A1) calls CheckInit3D on itself
            const auto calls = callsWith(watch, 0, run.explosion);
            const auto done = std::ranges::count_if(calls, [](const re::WatchCall& a_call) {
                return (a_call.result & 0xFF) == 1;
            });
            if (!done && ctx.step() < 90) {
                return Step::next();
            }
            ctx.note("CheckInit3D on the explosion", std::format("{} calls, {} gave true (all explosions: {})", calls.size(), done, watch.calls()));
            if (calls.empty()) {
                return Step::fail("the placed explosion's update never called CheckInit3D on it");
            }
            return Step::pass("the explosion's own update calls CheckInit3D on it");
        }

        // =========================================================================================================
        // R16a/combat-cast-immediate and combat-cast-cycle: a bobby pin of the probe's own and its NonActorMagicCaster

        struct CastRun
        {
            RE::ObjectRefHandle pin;
            int phase = 0;
            std::uint32_t since = 0;
            bool drove = false;
            std::uint32_t startsBefore = 0;
            std::uint32_t effectsBefore = 0;
            std::optional<Step> outcome;
        };

        /**
         * The player's active effects of a_spell that aren't dispelled.
         */
        std::uint32_t playerEffectsOf(const RE::MagicItem* a_spell)
        {
            auto* list = static_cast<RE::MagicTarget*>(&player())->GetActiveEffectList();
            if (!list) {
                return 0;
            }
            return static_cast<std::uint32_t>(std::ranges::count_if(list->data, [&](const RE::BSTSmartPointer<RE::ActiveEffect>& a_effect) {
                return a_effect && a_effect->spell == a_spell && !a_effect->flags.any(RE::ActiveEffect::Flags::kDispelled);
            }));
        }

        RE::ObjectRefHandle placePin(Context& ctx)
        {
            auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
            if (!pin) {
                return {};
            }
            auto position = player().data.location;
            position.x += std::sin(player().data.angle.z) * 120.0f;
            position.y += std::cos(player().data.angle.z) * 120.0f;
            position.z += 60.0f;
            const auto handle = game::placeInWorld(*pin, position, 0.0f);
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        void removePin(Context& ctx, RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_handle = {};
        }

        /**
         * The pin's caster once its 3D is there, a NonActorMagicCaster by RTTI; null while it is coming.
         */
        RE::MagicCaster* pinCaster(Context& ctx, CastRun& a_run, std::string& a_why)
        {
            const auto reference = a_run.pin ? a_run.pin.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                a_why = "the pin is gone";
                return nullptr;
            }
            if (!reference->Get3D()) {
                return nullptr;
            }
            auto* caster = reference->GetMagicCaster(INSTANT);
            if (className(caster) != "NonActorMagicCaster") {
                a_why = "the pin's caster is a " + className(caster);
                return nullptr;
            }
            ctx.note("caster", className(caster));
            return caster;
        }

        Step castImmediateStep(Context& ctx)
        {
            auto& run = ctx.state<CastRun>();
            const auto specs = std::vector{ desiredTargetSpec(), prepareSoundsSpec(), releaseSoundSpec() };
            const auto watches = installAll(ctx, specs);
            const auto finish = [&](Step a_outcome) {
                removePin(ctx, run.pin);
                return a_outcome;
            };
            if (run.phase == 0) {
                run.pin = placePin(ctx);
                run.phase = 1;
                return run.pin ? Step::next() : Step::fail("no bobby pin was placed");
            }
            if (run.phase == 2) {
                // the pin, the cast's caster, stays until the stimpak effects the cast put on the player have ended
                const auto* spell = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
                const auto left = spell ? playerEffectsOf(spell) : 0;
                if (left > run.effectsBefore && ctx.frame() < run.since + 900) {
                    return Step::next();
                }
                ctx.note("the cast's stimpak effects on the player",
                    left > run.effectsBefore ? std::format("{} still there after 900 frames", left - run.effectsBefore)
                                             : std::format("ended after {} frames", ctx.frame() - run.since));
                return finish(std::move(*run.outcome));
            }
            std::string why;
            auto* caster = pinCaster(ctx, run, why);
            if (!caster) {
                return !why.empty() ? finish(Step::fail(why)) : ctx.frame() < 60 ? Step::next() : finish(Step::fail("the pin never had its 3D"));
            }
            auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
            if (!stimpak) {
                return finish(Step::fail("no Stimpak form"));
            }
            for (auto* watch : watches) {
                watch->clear();
            }
            run.effectsBefore = playerEffectsOf(stimpak);
            // NonActorMagicCaster::CastSpellImmediate (vtable slot 2, OG 0xC773A0): the base's (SetDesiredTarget, OG 0xC633B6),
            // then PrepareCastingSounds and PlayReleaseSound of the spell (OG 0xC7744E / 0xC77459)
            caster->CastSpellImmediate(stimpak, false, &player(), 1.0f, false, 0.0f, nullptr);
            const auto targetAfterCast = caster->desiredTarget.native_handle();
            const std::array<std::pair<std::size_t, const void*>, 3> wanted{ std::pair{ 1, static_cast<const void*>(&player()) },
                std::pair{ 1, static_cast<const void*>(stimpak) },
                std::pair{ 1, static_cast<const void*>(stimpak) } };
            std::vector<std::optional<std::string>> checks;
            for (std::size_t i = 0; i < specs.size(); ++i) {
                const auto mine = callsWith(*watches[i], 0, caster);
                std::size_t right = 0;
                for (const auto& call : mine) {
                    right += call.args[wanted[i].first] == reinterpret_cast<std::uint64_t>(wanted[i].second) ? 1 : 0;
                }
                ctx.note(std::string(specs[i].binding), std::format("{} calls on the pin's caster, {} with the cast's {}", mine.size(), right, i == 0 ? "target" : "spell"));
                // 1.11.x inlines SetDesiredTarget into the base CastSpellImmediate (AE has one caller left, CastSpell)
                if (i == 0 && mine.empty() && REL::Module::IsAE()) {
                    continue;
                }
                if (right == 0) {
                    checks.emplace_back(std::format("{}: the cast never called it with the caster and its {}", specs[i].binding, i == 0 ? "target" : "spell"));
                }
            }
            if (const auto failure = firstOf(checks)) {
                return finish(Step::fail(*failure));
            }
            // SetDesiredTarget writes where the engine's own (inlined or not) cast put the target
            caster->SetDesiredTarget(nullptr);
            const auto cleared = caster->desiredTarget.native_handle();
            caster->SetDesiredTarget(&player());
            const auto set = caster->desiredTarget.native_handle();
            ctx.note("desired target: after the cast / cleared / set to the player", std::format("{:X} / {:X} / {:X}", targetAfterCast, cleared, set));
            // the cast's own call (watched above) carried the target; a finished cast may clear the field again (VR does)
            if (cleared != RE::ObjectRefHandle{}.native_handle() || set != player().GetHandle().native_handle() || (targetAfterCast != 0 && targetAfterCast != set)) {
                return finish(Step::fail("SetDesiredTarget doesn't write the caster's desired target"));
            }
            caster->SetDesiredTarget(nullptr);
            ctx.note("the player's stimpak effects before / after the cast", std::format("{} / {}", run.effectsBefore, playerEffectsOf(stimpak)));
            run.outcome = Step::pass("a non-actor's CastSpellImmediate calls SetDesiredTarget, PrepareCastingSounds and PlayReleaseSound on its caster");
            run.since = ctx.frame();
            run.phase = 2;
            return Step::next();
        }

        Step castCycleStep(Context& ctx)
        {
            auto& run = ctx.state<CastRun>();
            const auto specs = std::vector{ startCastSpec(), releaseCastSpec(), releaseSoundSpec(), interruptCastSpec() };
            const auto watches = installAll(ctx, specs);
            auto& starts = *watches[0];
            auto& releases = *watches[1];
            auto& sounds = *watches[2];
            auto& interrupts = *watches[3];
            RE::MagicCaster* caster = nullptr;
            const auto finish = [&](Step a_outcome) {
                if (caster) {
                    caster->currentSpell = nullptr;
                }
                removePin(ctx, run.pin);
                return a_outcome;
            };
            if (run.phase == 0) {
                run.pin = placePin(ctx);
                run.phase = 1;
                return run.pin ? Step::next() : Step::fail("no bobby pin was placed");
            }
            std::string why;
            caster = pinCaster(ctx, run, why);
            if (!caster) {
                return !why.empty() ? finish(Step::fail(why)) : ctx.frame() < 60 ? Step::next() : finish(Step::fail("the pin never had its 3D"));
            }
            auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
            if (!stimpak) {
                return finish(Step::fail("no Stimpak form"));
            }
            switch (run.phase) {
            case 1:
                for (auto* watch : watches) {
                    watch->clear();
                }
                // NonActorMagicCaster keeps the base's impls (vtable slots 4-7): StartCharge -> (Update: charged) ->
                // StartReadyImpl = StartCast -> StartCastImpl = ReleaseCast(this, null, true) -> Cast, PlayReleaseSound
                caster->currentSpell = stimpak;
                caster->StartCharge();
                ctx.note("state after StartCharge", std::format("{}", caster->state));
                run.since = ctx.frame();
                run.phase = 2;
                return Step::next();
            case 2:
                if (callsWith(starts, 0, caster).empty()) {
                    if (ctx.frame() < run.since + 20) {
                        return Step::next();
                    }
                    // no engine update reached the pin's caster: run MagicCaster::Update (vtable slot 1) as the engine's would
                    if (!run.drove) {
                        run.drove = true;
                        caster->Update(1.0f);
                    }
                }
                {
                    const auto started = callsWith(starts, 0, caster);
                    const auto released = callsWith(releases, 0, caster);
                    const auto played = callsWith(sounds, 0, caster);
                    const auto interrupted = callsWith(interrupts, 0, caster);
                    ctx.note("after the charge",
                        std::format("{}: StartCast {}, ReleaseCast {}, PlayReleaseSound {}, InterruptCast {}, state {}",
                            run.drove ? "the probe ran Update" : "the engine's update",
                            started.size(),
                            released.size(),
                            played.size(),
                            interrupted.size(),
                            caster->state));
                    if (started.empty()) {
                        return finish(Step::fail("StartCharge's charge never went on to StartCast"));
                    }
                    if (released.empty() || released.back().args[1] != 0 || (released.back().args[2] & 0xFF) != 1) {
                        return finish(Step::fail("StartCast never reached ReleaseCast(caster, null, true) through the base StartCastImpl"));
                    }
                    if (!interrupted.empty()) {
                        ctx.note("ReleaseCast", "CheckCast refused: ReleaseCast interrupted the cast itself");
                    } else if (played.empty() && !REL::Module::IsAE()) {
                        // 1.11.x inlines PlayReleaseSound into ReleaseCast
                        return finish(Step::fail("the released cast never played its release sound"));
                    }
                }
                // a second charge, interrupted: the update then never casts it
                for (auto* watch : watches) {
                    watch->clear();
                }
                caster->currentSpell = stimpak;
                caster->StartCharge();
                caster->InterruptCast(false);
                ctx.note("state after InterruptCast", std::format("{}", caster->state));
                run.startsBefore = static_cast<std::uint32_t>(callsWith(starts, 0, caster).size());
                caster->Update(1.0f);
                run.since = ctx.frame();
                run.phase = 3;
                return Step::next();
            default:
                break;
            }
            if (ctx.frame() < run.since + 10) {
                return Step::next();
            }
            const auto startsAfter = callsWith(starts, 0, caster).size();
            ctx.note("StartCast after the interrupted charge", std::format("{} (before the update {})", startsAfter, run.startsBefore));
            if (startsAfter != run.startsBefore || caster->state == 2) {
                return finish(Step::fail("InterruptCast left the charge going: the update still cast it"));
            }
            return finish(Step::pass("StartCharge's charge goes on to the engine's StartCast, ReleaseCast and release sound; InterruptCast stops it"));
        }
    }

    REBENCH_PROBE("R16a", "combat-hit-data", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = READY_FRAMES + 200,
            .description = "a HitData of the player's 10mm at a settler: CalculateStagger is what InitializeHitData calls and stores, also called directly; "
                           "Copy field by field, also as SetLastHitData copies the settler's hit (CombatHit); DetermineCriticalDamage with and without "
                           "kIgnoreCritical; CalcBlockActionPointsDrain against the exes' formula",
        },
        hitDataStep);

    REBENCH_PROBE("R16a", "combat-kill-force", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = READY_FRAMES + 400,
            .description = "a settler placed, knocked down (KnockExplosion), killed (KillImpl): NotifyReferenceOfDynamicMovement and AddExplosionImpulse as the "
                           "engine calls them; DoWeaponKillForce on the body gives an AddExplosionImpulse on its 3D root carrying the probe's hit",
        },
        killStep);

    REBENCH_PROBE("R16a", "combat-ai-flags", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = READY_FRAMES + 300,
            .description = "a settler: Set/GetIgnoringCombat against IsInActiveCombat; Disable/EnableCollision against the controller's filter word "
                           "(GetCollisionFilterInfo); SetNoCollision against the console's tcl (GetNoCollision); ClearCurrentDataforProcess as "
                           "EvaluatePackage calls it",
        },
        aiStep);

    REBENCH_PROBE("R16a", "combat-fire", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "the player's gun (a vanilla one of the probe's own when the hand has none): GetFireLocationOffset as GetCurrentFireLocation "
                           "calls it and called directly with the engine's stance and aim; StopLoopingFireSounds as SetAttackState calls it; the "
                           "attack buttons queued through BSInputEventQueue to HandleRight/LeftAttackEvent",
        },
        fireStep);

    REBENCH_PROBE("R16a", "combat-explosion", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 100,
            .description = "an explosion placed far off: its own update calls Explosion::CheckInit3D on it",
        },
        explosionStep);

    REBENCH_PROBE("R16a", "combat-cast-immediate", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "a bobby pin's NonActorMagicCaster casts a Stimpak at the player (CastSpellImmediate): SetDesiredTarget, PrepareCastingSounds and "
                           "PlayReleaseSound as the cast calls them; SetDesiredTarget writes where the cast put the target. The pin stays until the "
                           "cast's effects on the player have ended",
        },
        castImmediateStep);

    REBENCH_PROBE("R16a", "combat-cast-cycle", Safety::Crashy,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "a bobby pin's NonActorMagicCaster with a Stimpak set as its spell: StartCharge, then the update's StartCast, ReleaseCast and "
                           "PlayReleaseSound as the base impls call them; InterruptCast after a second StartCharge stops the cast",
        },
        castCycleStep);
}
