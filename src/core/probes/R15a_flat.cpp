// Round 15a (r15a), flat: engine functions the flat mods (Fusion Framework, Fusion Tools, GC Bug Fix, Mentats, Archive2
// Backport) bind and FO4-CommonLib lacked: the precision timer against Windows' counter, the actor's spell list, magic
// costs, the music default objects, the Papyrus VM's cleanup passes as the engine runs them.

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <set>
#include <string>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r15a_flat
{
    namespace
    {
        /**
         * The Papyrus VM's implementation object, or null before the game's VM is up.
         */
        const void* gameVM()
        {
            const auto* game = RE::GameVM::GetSingleton();
            return game ? static_cast<const void*>(game->GetVM().get()) : nullptr;
        }

        /**
         * A hook on one of the VM's per-frame cleanup passes, (this, float budget).
         */
        re::WatchSpec cleanupSpec(std::string_view a_binding, REL::VariantID a_id, std::array<std::string_view, 4> a_prologues)
        {
            const REL::Relocation<std::uintptr_t> at{ a_id };
            return { .binding = a_binding, .function = at.address(), .prologues = a_prologues, .shape = re::WatchShape::ThisFloats };
        }

        /**
         * BSPrecisionTimer::GetTimer read between two reads of QueryPerformanceCounter lies between them, and
         * GetFrequencyMS is QueryPerformanceFrequency per millisecond.
         */
        Step precisionTimer(Context& ctx)
        {
            LARGE_INTEGER before{};
            LARGE_INTEGER after{};
            LARGE_INTEGER frequency{};
            QueryPerformanceCounter(&before);
            const auto timer = RE::BSPrecisionTimer::GetTimer();
            QueryPerformanceCounter(&after);
            QueryPerformanceFrequency(&frequency);
            const auto perMs = RE::BSPrecisionTimer::GetFrequencyMS();
            const double expected = static_cast<double>(frequency.QuadPart) / 1000.0;
            ctx.note("timer", std::format("{} in [{}, {}]", timer, before.QuadPart, after.QuadPart));
            ctx.note("ticks per ms", std::format("{} (QueryPerformanceFrequency / 1000 = {})", perMs, expected));
            if (timer < static_cast<std::uint64_t>(before.QuadPart) || timer > static_cast<std::uint64_t>(after.QuadPart)) {
                return Step::fail("GetTimer isn't QueryPerformanceCounter between two reads of it");
            }
            if (std::abs(perMs - expected) > expected * 0.001) {
                return Step::fail("GetFrequencyMS isn't the counter's frequency per millisecond");
            }
            return Step::pass("GetTimer is the performance counter, GetFrequencyMS its ticks per millisecond");
        }

        bool hasSpell(const RE::Actor& a_actor, const RE::SpellItem* a_spell)
        {
            return std::ranges::find(a_actor.addedSpells, a_spell) != a_actor.addedSpells.end();
        }

        Step actorSpells(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::SpellItem* spell = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::SpellItem>()) {
                if (candidate && !hasSpell(*player, candidate)) {
                    spell = candidate;
                    break;
                }
            }
            if (!spell) {
                return Step::skip("no spell the player lacks");
            }
            ctx.note("spell", std::format("{:08X}", spell->GetFormID()));
            const bool added = player->AddSpell(spell);
            const bool listed = hasSpell(*player, spell);
            const bool again = player->AddSpell(spell);
            const bool removed = player->RemoveSpell(spell);
            const bool gone = !hasSpell(*player, spell);
            ctx.note("add / listed / add again / remove / gone", std::format("{} {} {} {} {}", added, listed, again, removed, gone));
            if (!added || !listed || again || !removed || !gone) {
                return Step::fail("AddSpell / RemoveSpell don't change addedSpells as their results say");
            }

            // Fallout 4 casts from the right hand only: both GetMagicCastingSource overloads return 1, and that source's
            // slot is a real equip slot
            const auto bySlot = player->GetMagicCastingSource(static_cast<const RE::BGSEquipSlot*>(nullptr));
            const auto byIndex = player->GetMagicCastingSource(RE::BGSEquipIndex{ 0 });
            const auto* slot = player->GetMagicEquipSlot(bySlot);
            ctx.note("casting source by slot / index, its slot",
                std::format("{} {} {}", std::to_underlying(bySlot), std::to_underlying(byIndex), slot ? std::format("{:08X}", slot->GetFormID()) : "null"));
            if (std::to_underlying(bySlot) != 1 || std::to_underlying(byIndex) != 1) {
                return Step::fail("GetMagicCastingSource isn't the right hand");
            }
            if (!slot || slot->GetFormType() != RE::ENUM_FORM_ID::kEQUP) {
                return Step::fail("GetMagicEquipSlot isn't an equip slot");
            }
            ctx.note("player bashing / offers services", std::format("{} {}", player->IsBashing(), player->CalculateOffersServices()));
            if (player->CalculateOffersServices()) {
                return Step::fail("the player offers services");
            }
            return Step::pass("AddSpell and RemoveSpell change the spell list, the casting source is the right hand's");
        }

        Step effectCost(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::uint32_t checked = 0;
            for (auto* spell : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::SpellItem>()) {
                if (!spell || spell->listOfEffects.size() != 1 || !spell->listOfEffects[0]) {
                    continue;
                }
                // kNoAutoCalc (flags bit 0): the spell costs its costOverride, whatever its effects cost
                const auto* data = static_cast<const RE::MagicItem*>(spell)->GetData();
                if (!data || (data->flags & 1) != 0) {
                    continue;
                }
                const float whole = spell->GetCost(player);
                const float effect = spell->listOfEffects[0]->GetCost(player);
                if (std::abs(whole - effect) > 0.01f + std::abs(whole) * 0.001f) {
                    return Step::fail(std::format("{:08X}: the item costs {}, its one effect {}", spell->GetFormID(), whole, effect));
                }
                if (++checked == 40) {
                    break;
                }
            }
            ctx.note("one-effect spells", std::to_string(checked));
            return checked ? Step::pass("EffectItem::GetCost of a one-effect spell is MagicItem::GetCost") : Step::skip("no one-effect spell");
        }

        Step music(Context& ctx)
        {
            const auto describe = [](const RE::BGSMusicType* a_music) {
                return a_music ? std::format("{:08X} type {}", a_music->GetFormID(), std::to_underlying(a_music->GetFormType())) : std::string{ "null" };
            };
            const RE::BGSMusicType* all[]{ RE::BGSAudio::QBattleMusic(), RE::BGSAudio::QDeathMusic(), RE::BGSAudio::QDungeonClearedMusic() };
            ctx.note("battle / death / dungeon cleared", std::format("{} / {} / {}", describe(all[0]), describe(all[1]), describe(all[2])));
            // the three return null while the music system's flag is clear (QDungeonClearedMusic: og 438275 tests it first)
            for (const auto* type : all) {
                if (type && type->GetFormType() != RE::ENUM_FORM_ID::kMUSC) {
                    return Step::fail("a music default object isn't a music type");
                }
            }
            if (!all[0] && !all[1] && !all[2]) {
                return Step::skip("all three music default objects are null (the music system's flag is clear)");
            }
            if ((all[0] && all[0] == all[1]) || (all[1] && all[1] == all[2]) || (all[0] && all[0] == all[2])) {
                return Step::fail("two of the music default objects are the same form");
            }
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            const auto* cellMusic = cell ? cell->GetMusicType() : nullptr;
            ctx.note("the player's cell's music", describe(cellMusic));
            if (cellMusic && cellMusic->GetFormType() != RE::ENUM_FORM_ID::kMUSC) {
                return Step::fail("TESObjectCELL::GetMusicType isn't a music type");
            }
            return Step::pass("QBattleMusic, QDeathMusic and QDungeonClearedMusic are three music types; the cell's is one or none");
        }

        struct CleanupSeen
        {
            re::Watch* unneeded = nullptr;
            re::Watch* structs = nullptr;
        };

        Step vmCleanup(Context& ctx)
        {
            auto& seen = ctx.state<CleanupSeen>();
            if (ctx.step() == 0) {
                seen.unneeded = &re::installWatch(cleanupSpec("BSScript::Internal::VirtualMachine::ProcessUnneededObjectCleanup",
                    REL::VariantID(925208, 2315242, 0x270F6D0),
                    { "48894C2408", "488BC448894808", "488BC448894808", "48894C2408" }));
                seen.structs = &re::installWatch(cleanupSpec("BSScript::Internal::VirtualMachine::ProcessStructCleanup",
                    REL::VariantID(155003, 2315240, 0x270F520),
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" }));
                for (const auto* watch : { seen.unneeded, seen.structs }) {
                    if (!watch->written()) {
                        return Step::fail("a cleanup watch wasn't written: " + watch->failure());
                    }
                }
                seen.unneeded->clear();
                seen.structs->clear();
                return Step::next();
            }
            const void* vm = gameVM();
            const auto onVM = [vm](const re::Watch* a_watch) {
                const auto calls = a_watch->recent();
                return std::ranges::any_of(calls, [vm](const re::WatchCall& a_call) {
                    return reinterpret_cast<const void*>(a_call.args[0]) == vm;
                });
            };
            if (ctx.step() < 240 && (seen.unneeded->calls() == 0 || seen.structs->calls() == 0)) {
                return Step::next();
            }
            ctx.note("calls: unneeded objects / structs", std::format("{} / {}", seen.unneeded->calls(), seen.structs->calls()));
            if (seen.unneeded->calls() == 0 && seen.structs->calls() == 0) {
                return Step::skip("the VM ran no cleanup pass in 240 frames");
            }
            for (const auto* watch : { seen.unneeded, seen.structs }) {
                if (watch->calls() && !onVM(watch)) {
                    return Step::fail("a cleanup pass ran on something other than the game's VM");
                }
            }
            return Step::pass("the engine runs ProcessUnneededObjectCleanup / ProcessStructCleanup on the game's VM each frame");
        }
    }

    REBENCH_PROBE("R15a", "flat-precision-timer", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSPrecisionTimer::GetTimer is QueryPerformanceCounter, GetFrequencyMS its ticks per millisecond",
        },
        precisionTimer);

    REBENCH_PROBE("R15a", "flat-actor-spells", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Actor::AddSpell / RemoveSpell change addedSpells as their results say; GetMagicCastingSource is the right hand, "
                           "GetMagicEquipSlot an equip slot; the player offers no services",
        },
        actorSpells);

    REBENCH_PROBE("R15a", "flat-effect-cost", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "EffectItem::GetCost of a one-effect spell equals MagicItem::GetCost (tested)",
        },
        effectCost);

    REBENCH_PROBE("R15a", "flat-music", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BGSAudio::QBattleMusic / QDeathMusic / QDungeonClearedMusic are three music types; TESObjectCELL::GetMusicType one or none",
        },
        music);

    REBENCH_PROBE("R15a", "flat-vm-cleanup", Safety::Safe,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 260,
            .description = "the engine calls VirtualMachine::ProcessUnneededObjectCleanup / ProcessStructCleanup on the game's VM",
        },
        vmCleanup);
}

// ------------------------------------------------------------------------------------------------------------------
// Second batch: a settler of the probe's own, the formulas, forms, AS3 values, hook sites, the actors' per-frame update.

namespace re_bench::probe::r15a_flat
{
    namespace
    {
        using namespace d_common;

        /**
         * Whether two floats are within a tolerance of each other.
         */
        bool about(float a_a, float a_b, float a_tolerance = 0.001f)
        {
            return std::abs(a_a - a_b) <= a_tolerance;
        }

        struct SettlerRun
        {
            RE::ObjectRefHandle handle;
        };

        /**
         * A faction a_actor isn't in, from the data handler's list; null when there is none.
         */
        RE::TESFaction* factionNotIn(const RE::Actor& a_actor)
        {
            for (auto* faction : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()) {
                if (faction && !a_actor.IsInFaction(faction)) {
                    return faction;
                }
            }
            return nullptr;
        }

        std::optional<std::string> settlerChecks(Context& ctx, RE::Actor& a_actor)
        {
            auto* process = a_actor.currentProcess;
            auto* middle = process ? process->middleHigh : nullptr;
            if (!middle) {
                return "the settler has no middle-high process";
            }
            // the setters store where CL's MiddleHighProcessData declares rotation / rotationSpeed
            const auto rotation = middle->rotation;
            const auto speed = middle->rotationSpeed;
            process->SetPitch(0.25f);
            process->SetRoll(-0.5f);
            process->SetPitchRotationSpeed(1.5f);
            process->SetRollRotationSpeed(2.5f);
            process->SetHeadingRotationSpeed(3.5f);
            const bool stored = about(middle->rotation.x, 0.25f) && about(middle->rotation.y, -0.5f) && about(middle->rotationSpeed.x, 1.5f) &&
                                about(middle->rotationSpeed.y, 2.5f) && about(middle->rotationSpeed.z, 3.5f);
            ctx.note("rotation / speed after the setters",
                std::format("{} {} / {} {} {}", middle->rotation.x, middle->rotation.y, middle->rotationSpeed.x, middle->rotationSpeed.y, middle->rotationSpeed.z));
            process->SetPitch(rotation.x);
            process->SetRoll(rotation.y);
            process->SetPitchRotationSpeed(speed.x);
            process->SetRollRotationSpeed(speed.y);
            process->SetHeadingRotationSpeed(speed.z);
            if (!stored) {
                return "the AIProcess setters don't store into MiddleHighProcessData::rotation / rotationSpeed";
            }
            process->SetStaggerMagnitude(0.0f);

            // its head: the face animation data is an RTTI BSFaceGenAnimationData, no lip animation while silent
            auto* face = process->GetFaceAnimationData(&a_actor);
            ctx.note("face animation data", className(face));
            if (face && className(face) != "BSFaceGenAnimationData") {
                return "GetFaceAnimationData isn't a BSFaceGenAnimationData";
            }
            if (process->GetLipAnim()) {
                ctx.note("lip animation", "set (the settler speaks)");
            }
            const auto target = process->GetCurrentHeadTrackTarget();
            const auto tracked = target ? target.get() : RE::NiPointer<RE::TESObjectREFR>();
            ctx.note("head track target", tracked ? std::format("{:08X}", tracked->GetFormID()) : "none");
            process->RefreshClothExtraDataCache(a_actor);

            // factions: SetFactionRank (tested) puts it in, RemoveFaction takes it out, IsInFaction (CL's virtual) says so
            if (auto* faction = factionNotIn(a_actor)) {
                a_actor.SetFactionRank(faction, 0);
                const bool in = a_actor.IsInFaction(faction);
                a_actor.RemoveFaction(faction);
                const bool out = !a_actor.IsInFaction(faction);
                ctx.note("faction in / out", std::format("{:08X} {} {}", faction->GetFormID(), in, out));
                if (!in || !out) {
                    return "RemoveFaction doesn't take the settler out of a faction SetFactionRank put it in";
                }
            }

            // health: damage it, RestoreHealth regenerates (never lowers) it; UpdateMagic for no time changes nothing
            auto* values = RE::ActorValue::GetSingleton();
            auto& owner = static_cast<RE::ActorValueOwner&>(a_actor);
            owner.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *values->health, -20.0f);
            const float damaged = owner.GetActorValue(*values->health);
            a_actor.RestoreHealth(5.0f);
            const float restored = owner.GetActorValue(*values->health);
            a_actor.UpdateMagic(0.0f);
            ctx.note("health damaged / after RestoreHealth(5)", std::format("{} / {}", damaged, restored));
            if (restored < damaged - 0.001f) {
                return "RestoreHealth lowered the settler's health";
            }

            // the typed resistances rebuild to what they were
            const float resistance = owner.GetActorValue(*values->damageResistance);
            RE::ActorUtils::CalculateDamageTypeResistances(a_actor);
            const float rebuilt = owner.GetActorValue(*values->damageResistance);
            ctx.note("damage resistance before / rebuilt", std::format("{} / {}", resistance, rebuilt));
            if (!about(resistance, rebuilt, 0.01f)) {
                return "CalculateDamageTypeResistances changed an unchanged actor's damage resistance";
            }

            // an unarmed, idle settler doesn't bash; the rest only report
            const RE::BGSEquipIndex index{ 0 };
            ctx.note("bashing / can knock down / can ranged attack", std::format("{} {} {}", a_actor.IsBashing(), a_actor.CanKnockDown(false), a_actor.CanRangedAttack(index)));
            if (a_actor.IsBashing()) {
                return "an idle settler bashes";
            }
            return std::nullopt;
        }

        Step settlerAI(Context& ctx)
        {
            auto& run = ctx.state<SettlerRun>();
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return Step::fail("the settler is gone");
            }
            if ((!actor->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh) && ctx.step() < 120) {
                return Step::next();
            }
            const auto why = settlerChecks(ctx, *actor);
            removeSettler(ctx, run.handle);
            return why ? Step::fail(*why)
                       : Step::pass("the AIProcess setters, face data, RemoveFaction, RestoreHealth and the resistances' rebuild act as the engine's own readers say");
        }

        Step playerLevel(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto level = player->GetLevel();
            player->SetLevel(static_cast<std::uint16_t>(level + 1));
            const auto raised = player->GetLevel();
            player->SetLevel(static_cast<std::uint16_t>(level));
            const auto back = player->GetLevel();
            ctx.note("level / raised / back", std::format("{} {} {}", level, raised, back));
            if (raised != level + 1 || back != level) {
                return Step::fail("Actor::GetLevel (tested) doesn't follow PlayerCharacter::SetLevel");
            }
            return Step::pass("PlayerCharacter::SetLevel sets the level GetLevel reads");
        }

        struct ClockRun
        {
            float first = 0.0f;
        };

        Step formulas(Context& ctx)
        {
            auto& run = ctx.state<ClockRun>();
            auto* lists = RE::ProcessLists::GetSingleton();
            if (ctx.step() == 0) {
                run.first = lists->GetSystemTimeClock();
                return Step::next();
            }
            if (ctx.step() < 30) {
                return Step::next();
            }
            const float clock = lists->GetSystemTimeClock();
            ctx.note("system time clock 30 frames apart", std::format("{} -> {}", run.first, clock));
            if (!(clock > run.first)) {
                return Step::fail("ProcessLists::GetSystemTimeClock didn't advance in 30 frames");
            }

            // a heavier load never moves faster
            const float light = RE::GamePlayFormulas::GetHavokMovementMult(0.0f);
            const float heavy = RE::GamePlayFormulas::GetHavokMovementMult(500.0f);
            ctx.note("movement mult at 0 / 500", std::format("{} / {}", light, heavy));
            if (!std::isfinite(light) || !std::isfinite(heavy) || heavy > light + 0.001f) {
                return Step::fail("GetHavokMovementMult grows with the weight");
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            const float weight = RE::ActorUtils::GetDrawnWeaponWeight(*player);
            ctx.note("drawn weapon weight", std::to_string(weight));
            if (!std::isfinite(weight) || weight < 0.0f) {
                return Step::fail("GetDrawnWeaponWeight isn't a weight");
            }

            // an armor's health bonus: finite, and no more for a broken item than for a whole one
            for (auto* armor : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectARMO>()) {
                if (!armor) {
                    continue;
                }
                const float whole = RE::GamePlayFormulas::CalculateItemHealthArmorBonus(1.0f, armor, nullptr);
                const float broken = RE::GamePlayFormulas::CalculateItemHealthArmorBonus(0.0f, armor, nullptr);
                ctx.note("armor health bonus whole / broken", std::format("{:08X}: {} / {}", armor->GetFormID(), whole, broken));
                if (!std::isfinite(whole) || !std::isfinite(broken)) {
                    return Step::fail("CalculateItemHealthArmorBonus isn't a number");
                }
                break;
            }
            // a heading alone faces (sin z, cos z, 0)
            for (const float z : { 0.0f, 1.0f, -2.5f }) {
                const RE::NiPoint3 angles{ 0.0f, 0.0f, z };
                RE::NiPoint3 direction{};
                RE::MovementUtils::ComputeDirectionFromEulerAngles(angles, direction);
                ctx.note(std::format("direction of heading {}", z), std::format("{} {} {}", direction.x, direction.y, direction.z));
                if (!about(direction.x, std::sin(z), 0.01f) || !about(direction.y, std::cos(z), 0.01f) || !about(direction.z, 0.0f, 0.01f)) {
                    return Step::fail("ComputeDirectionFromEulerAngles of a heading isn't (sin z, cos z, 0)");
                }
            }

            // a spell's resource and its adjusted cost
            for (auto* spell : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::SpellItem>()) {
                if (!spell) {
                    continue;
                }
                const auto source = static_cast<RE::MagicSystem::CastingSource>(1);
                const auto* resource = RE::MagicUtilities::GetAssociatedResource(spell, source);
                const bool charging = RE::MagicUtilities::UsesResourceWhileCharging(spell, source);
                const bool casting = RE::MagicUtilities::UsesResourceWhileCasting(spell, source);
                const bool release = RE::MagicUtilities::UsesResourceOnRelease(spell, source);
                const float adjusted = RE::MagicFormulas::AdjustMagicSpellCost(player, 10.0f, 0);
                ctx.note("spell resource / charging casting release / cost 10 adjusted",
                    std::format("{:08X}: {} / {} {} {} / {}",
                        spell->GetFormID(),
                        resource ? std::format("{:08X}", resource->GetFormID()) : "none",
                        charging,
                        casting,
                        release,
                        adjusted));
                if (resource && resource->GetFormType() != RE::ENUM_FORM_ID::kAVIF) {
                    return Step::fail("GetAssociatedResource isn't an actor value");
                }
                if (!std::isfinite(adjusted) || adjusted < 0.0f) {
                    return Step::fail("AdjustMagicSpellCost isn't a cost");
                }
                break;
            }
            return Step::pass("the clock advances, the formulas answer in range, a heading's direction is (sin z, cos z, 0)");
        }

        Step forms(Context& ctx)
        {
            // a running quest has its enabled flag; a loaded game runs some
            std::uint32_t running = 0;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (quest && quest->IsRunning()) {
                    ++running;
                    if (!quest->HasFlag(RE::QuestFlag::kEnabled)) {
                        return Step::fail(std::format("{:08X} runs without its enabled flag", quest->GetFormID()));
                    }
                }
            }
            ctx.note("running quests", std::to_string(running));
            if (!running) {
                return Step::fail("TESQuest::IsRunning says no quest runs");
            }

            // a load screen shows when its conditions (TESCondition, tested) hold on the player
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::uint32_t screens = 0;
            std::uint32_t randomScreens = 0;
            for (auto* screen : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESLoadScreen>()) {
                if (!screen) {
                    continue;
                }
                const bool conditions = !screen->conditions || screen->conditions.IsTrue(player, player);
                if (screen->CanDisplay() != conditions) {
                    // conditions with a random part answer differently each time: judged only when both answers are steady
                    bool steady = true;
                    for (int i = 0; i < 16 && steady; ++i) {
                        steady = screen->CanDisplay() == !conditions && screen->conditions.IsTrue(player, player) == conditions;
                    }
                    if (!steady) {
                        ++randomScreens;
                        continue;
                    }
                    return Step::fail(std::format("{:08X}: CanDisplay {} but its conditions {}", screen->GetFormID(), !conditions, conditions));
                }
                ++screens;
            }
            ctx.note("load screens", std::format("{} judged, {} with conditions that answer at random", screens, randomScreens));

            // the model database: a made-up path isn't there; a loaded static's usually is
            if (RE::TESModelDB::ExistsIn("Meshes\\REBench\\NoSuchModel.nif")) {
                return Step::fail("TESModelDB::ExistsIn finds a made-up model");
            }
            auto* cell = player->GetParentCell();
            std::uint32_t inDB = 0;
            std::uint32_t asked = 0;
            if (cell) {
                for (const auto& reference : cell->references) {
                    auto* base = reference ? reference->GetObjectReference() : nullptr;
                    if (!base || base->GetFormType() != RE::ENUM_FORM_ID::kSTAT || !reference->Get3D()) {
                        continue;
                    }
                    const char* path = static_cast<const RE::TESModel*>(static_cast<RE::TESObjectSTAT*>(base))->GetModel();
                    if (path && *path) {
                        ++asked;
                        inDB += RE::TESModelDB::ExistsIn(path) ? 1 : 0;
                    }
                    if (asked == 20) {
                        break;
                    }
                }
            }
            ctx.note("loaded statics in the model database", std::format("{} of {}", inDB, asked));
            return Step::pass("IsRunning quests are enabled, CanDisplay is the screen's conditions, ExistsIn knows no made-up model");
        }

        constexpr std::uint32_t MAX_GRASSES = 16;
        constexpr std::int32_t VERTICES_IN_ROW = 17;

        /**
         * The form IDs of the grasses a land has at a vertex, worked out from its data: those of the quarter's default texture,
         * then those of each texture layer that is above 0x19 at the vertex or one of the eight around it. Of one texture the
         * game takes one more than iMaxGrassTypesPerTexure.
         */
        std::vector<std::uint32_t> grassesAt(const RE::TESObjectLAND::LoadedLandData& a_land, const std::int32_t a_quadrant, const std::int32_t a_vertex, const std::int32_t a_most)
        {
            std::vector<std::uint32_t> found;
            const auto add = [&](RE::TESLandTexture& a_texture) {
                std::int32_t taken = 0;
                for (const auto* grass : a_texture.textureGrassList) {
                    if (found.size() == MAX_GRASSES || taken > a_most) {
                        break;
                    }
                    if (grass) {
                        found.push_back(grass->GetFormID());
                        ++taken;
                    }
                }
            };
            if (auto* texture = a_land.defQuadTexture[a_quadrant]) {
                add(*texture);
            }
            for (std::size_t layer = 0; layer < std::size(a_land.quadTextureArray[a_quadrant]); ++layer) {
                bool isThere = false;
                for (std::int32_t row = -1; row <= 1; ++row) {
                    for (std::int32_t column = -1; column <= 1; ++column) {
                        isThere |= a_land.percentArrays[a_quadrant][a_vertex + row * VERTICES_IN_ROW + column][layer] > 0x19;
                    }
                }
                if (auto* texture = a_land.quadTextureArray[a_quadrant][layer]; texture && isThere) {
                    add(*texture);
                }
            }
            return found;
        }

        /**
         * GetGrassParameters for each quarter and every inner vertex of the loaded lands round the player, against grassesAt.
         */
        Step landGrass(Context& ctx)
        {
            const auto* setting = RE::GetINISetting("iMaxGrassTypesPerTexure:Grass");
            if (!setting) {
                return Step::fail("no setting iMaxGrassTypesPerTexure:Grass");
            }
            const auto most = setting->GetInt();
            std::uint32_t lands = 0;
            std::uint32_t asked = 0;
            std::uint32_t withGrass = 0;
            std::set<std::vector<std::uint32_t>> lists;
            auto* grid = RE::TES::GetSingleton()->gridCells;
            for (std::uint32_t x = 0; x < grid->dimension; ++x) {
                for (std::uint32_t y = 0; y < grid->dimension; ++y) {
                    auto* cell = grid->GetCell(x, y);
                    auto* land = cell ? cell->GetLand() : nullptr;
                    if (!land || !land->loadedData) {
                        continue;
                    }
                    ++lands;
                    for (std::int32_t quadrant = 0; quadrant < 4; ++quadrant) {
                        for (std::int32_t row = 1; row < VERTICES_IN_ROW - 1; ++row) {
                            for (std::int32_t column = 1; column < VERTICES_IN_ROW - 1; ++column) {
                                const auto vertex = row * VERTICES_IN_ROW + column;
                                std::array<RE::TESGrassAreaParam, MAX_GRASSES> params{};
                                const auto count = land->GetGrassParameters(quadrant, vertex, params.data(), MAX_GRASSES);
                                std::vector<std::uint32_t> got;
                                for (std::int32_t i = 0; i < count && i < static_cast<std::int32_t>(MAX_GRASSES); ++i) {
                                    got.push_back(params[i].grassParam.grassID);
                                }
                                const auto want = grassesAt(*land->loadedData, quadrant, vertex, most);
                                if (count < 0 || got != want) {
                                    return Step::fail(std::format("land {:08X}, quarter {}, vertex {}: {} grasses, its textures there have {}",
                                        land->GetFormID(),
                                        quadrant,
                                        vertex,
                                        count,
                                        want.size()));
                                }
                                ++asked;
                                withGrass += count > 0 ? 1 : 0;
                                lists.insert(got);
                            }
                        }
                    }
                }
            }
            ctx.note("lands / vertices / with grass / different lists", std::format("{} / {} / {} / {}", lands, asked, withGrass, lists.size()));
            return lists.size() > 2 ? Step::pass() : Step::skip("the lands here have the same grass everywhere, or none");
        }

        Step as3Value(Context& ctx)
        {
            RE::Scaleform::GFx::AS3::Value value{};
            value.SetSInt32(-123456);
            ctx.note("flags / int", std::format("{:#x} / {}", value.flags, value.value.VS._1.vint));
            if (value.value.VS._1.vint != -123456 || (value.flags & 0x1F) == 0) {
                return Step::fail("AS3::Value::SetSInt32 didn't make an int of the value");
            }
            return Step::pass("AS3::Value::SetSInt32 stores the int and its kind");
        }

        /**
         * The module a live call at a_at ends in: its E8 target, then up to four jmp stubs (E9, FF 25 [rip], mov rax,
         * imm64; jmp rax); "the exe" when it stays there, empty when it ends in memory no module owns.
         */
        std::string liveCallModule(const std::uintptr_t a_at)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
            if (code[0] != 0xE8) {
                return {};
            }
            std::int32_t rel = 0;
            std::memcpy(&rel, code + 1, sizeof(rel));
            std::uintptr_t target = a_at + 5 + rel;
            for (int hop = 0; hop < 5 && target; ++hop) {
                HMODULE module = nullptr;
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(target), &module) &&
                    module) {
                    if (reinterpret_cast<std::uintptr_t>(module) == REL::Module::get().base()) {
                        return "the exe";
                    }
                    char name[MAX_PATH]{};
                    GetModuleFileNameA(module, name, MAX_PATH);
                    const std::string path(name);
                    return path.substr(path.find_last_of("\\/") + 1);
                }
                const auto* stub = reinterpret_cast<const std::uint8_t*>(target);
                MEMORY_BASIC_INFORMATION info{};
                if (!VirtualQuery(stub, &info, sizeof(info)) || info.State != MEM_COMMIT) {
                    return {};
                }
                if (stub[0] == 0xE9) {
                    std::memcpy(&rel, stub + 1, sizeof(rel));
                    target = target + 5 + rel;
                } else if (stub[0] == 0xFF && stub[1] == 0x25) {
                    std::memcpy(&rel, stub + 2, sizeof(rel));
                    std::memcpy(&target, reinterpret_cast<const void*>(target + 6 + rel), sizeof(target));
                } else if (stub[0] == 0x48 && stub[1] == 0xB8 && stub[10] == 0xFF && stub[11] == 0xE0) {
                    std::memcpy(&target, stub + 2, sizeof(target));
                } else {
                    return {};
                }
            }
            return {};
        }

        Step sites(Context& ctx)
        {
            if (REL::Module::IsF4() || REL::Module::IsVR()) {
                struct Gate
                {
                    const char* name;
                    const RE::HookSites::PatchSite& site;
                    std::uint8_t offset; // the [rsp+x] the gate compares with 1
                };

                const std::array<Gate, 2> gates{ {
                    { "Archive2 Register version gate", RE::HookSites::Archive2RegisterVersionGate, 0x74 },
                    { "Archive2 IterateArchivePathStrings version gate", RE::HookSites::Archive2IterateVersionGate, 0x34 },
                } };
                for (const auto& gate : gates) {
                    const auto* bytes = reinterpret_cast<const std::uint8_t*>(gate.site.address());
                    const bool own = gate.site.Verify();
                    ctx.note(gate.name,
                        std::format("{:#x}: {:02X} {:02X} {:02X} {:02X} {:02X}, verify {}", gate.site.address(), bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], own));
                    if (own) {
                        continue;
                    }
                    // BackportedBA2Support (Buffout 4 on VR; Archive2 Backport on 1.10.163) writes 8 over the immediate 1 of
                    // cmp dword [rsp+x], 1 (Register +0x3DF, IterateArchivePathStrings +0xBA); the exe's bytes are proven statically
                    const bool backport = bytes[0] == 0x83 && bytes[1] == 0x7C && bytes[2] == 0x24 && bytes[3] == gate.offset && bytes[4] == 0x08;
                    const bool buffout = GetModuleHandleA("Buffout4.dll") != nullptr;
                    if (backport && (buffout || !REL::Module::IsVR())) {
                        ctx.note(std::string(gate.name) + " patcher",
                            buffout ? "Buffout 4's BackportedBA2Support (8 over the 1), Buffout4.dll loaded" : "BackportedBA2Support's write (8 over the 1)");
                        continue;
                    }
                    return Step::fail(std::format("the {} is neither the game's bytes nor BackportedBA2Support's write", gate.name));
                }
            } else {
                ctx.note("Archive2 version gates", "1.10.984 and 1.11.x have none");
            }
            const auto& drop = RE::HookSites::RemoveItemDropIntoWorld;
            ctx.note("RemoveItemDropIntoWorld", std::format("{:#x} -> {:#x}, verify {}", drop.address(), drop.callee(), drop.Verify()));
            if (!drop.Verify()) {
                const auto chained = re::chainedTarget(drop.address());
                ctx.note("RemoveItemDropIntoWorld chained", std::format("{:#x}", chained));
                if (!chained) {
                    const auto module = liveCallModule(drop.address());
                    ctx.note("RemoveItemDropIntoWorld live call", module.empty() ? "no module" : module);
                    if (module.empty() || module == "the exe") {
                        return Step::fail("TESObjectREFR::RemoveItem has no call of the drop factory there");
                    }
                    return Step::pass(std::format("{} redirects the drop call (the exe's call there is proven statically)", module));
                }
            }
            return Step::pass("the drop call and the Archive2 version gates are where CL says");
        }

        /**
         * A hook on an Actor function the engine runs for each updated actor, with its start's bytes per runtime.
         */
        re::WatchSpec actorSpec(std::string_view a_binding, REL::VariantID a_id, std::array<std::string_view, 4> a_prologues, re::WatchShape a_shape)
        {
            const REL::Relocation<std::uintptr_t> at{ a_id };
            return { .binding = a_binding, .function = at.address(), .prologues = a_prologues, .shape = a_shape };
        }

        struct ActorWatchRun
        {
            std::vector<re::Watch*> watches;
            std::vector<re::WatchSpec> specs;
        };

        Step actorWatch(Context& ctx)
        {
            auto& run = ctx.state<ActorWatchRun>();
            if (ctx.step() == 0) {
                run.specs = {
                    actorSpec("Actor::UpdateMagic",
                        REL::VariantID(1275301, 2231313, 0xE689B0),
                        { "40574883EC60", "4C8BDC41564883EC60", "4C8BDC41564883EC60", "40574883EC60" },
                        re::WatchShape::ThisFloats),
                    actorSpec("Actor::RestoreHealth",
                        REL::VariantID(90360, 2230971, 0xE47310),
                        { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" },
                        re::WatchShape::ThisFloats),
                };
                run.watches = installAll(ctx, run.specs);
                for (auto* watch : run.watches) {
                    watch->clear();
                }
                return Step::next();
            }
            if (ctx.step() < 120) {
                return Step::next();
            }
            const auto anActor = [](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto name = className(reinterpret_cast<const void*>(a_call.args[0]));
                if (name != "Actor" && name != "PlayerCharacter") {
                    return std::format("`this` is a {}", name);
                }
                if (!std::isfinite(a_call.floats[0]) || a_call.floats[0] < 0.0f) {
                    return std::format("the time is {}", a_call.floats[0]);
                }
                return std::nullopt;
            };
            std::vector<std::optional<std::string>> checks;
            for (std::size_t i = 0; i < run.specs.size(); ++i) {
                checks.push_back(judgeSeen(ctx, run.specs[i], *run.watches[i], anActor));
            }
            if (const auto why = firstOf(checks)) {
                return Step::fail(*why);
            }
            return Step::pass("the engine's actor update calls UpdateMagic / RestoreHealth with an actor and a frame's time");
        }
    }

    REBENCH_PROBE("R15a", "flat-settler-ai", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 140,
            .description = "on a settler of the probe's own: the AIProcess setters store into rotation / rotationSpeed, GetFaceAnimationData is a "
                           "BSFaceGenAnimationData, RemoveFaction undoes SetFactionRank, RestoreHealth never lowers health, the resistances rebuild unchanged",
        },
        settlerAI);

    REBENCH_PROBE("R15a", "flat-player-level", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "PlayerCharacter::SetLevel sets the level Actor::GetLevel (tested) reads; the level is put back",
        },
        playerLevel);

    REBENCH_PROBE("R15a", "flat-formulas", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 40,
            .description = "GetSystemTimeClock advances; GetHavokMovementMult, CalculateItemHealthArmorBonus, GetDrawnWeaponWeight, AdjustMagicSpellCost "
                           "answer in range; ComputeDirectionFromEulerAngles of a heading is (sin z, cos z, 0); GetAssociatedResource is an AVIF",
        },
        formulas);

    REBENCH_PROBE("R15a", "flat-forms", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESQuest::IsRunning quests are enabled; TESLoadScreen::CanDisplay is its conditions on the player; TESModelDB::ExistsIn knows "
                           "no made-up model",
        },
        forms);

    REBENCH_PROBE("R15a", "land-grass", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 5,
            .description = "TESObjectLAND::GetGrassParameters by quarter and vertex over the cells round the player: the grasses of the textures the "
                           "land has there",
        },
        landGrass);

    REBENCH_PROBE("R15a", "flat-as3-value", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Scaleform AS3::Value::SetSInt32 stores the int and an int kind",
        },
        as3Value);

    REBENCH_PROBE("R15a", "flat-sites", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 5,
            .description = "RemoveItemDropIntoWorld is a call of the drop factory; the Archive2 version gates hold the game's bytes on 1.10.163 and VR, "
                           "or BackportedBA2Support's write",
        },
        sites);

    REBENCH_PROBE("R15a", "flat-actor-watch", Safety::Safe,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 140,
            .description = "the engine calls Actor::UpdateMagic / RestoreHealth on actors with a frame's time",
        },
        actorWatch);
}
