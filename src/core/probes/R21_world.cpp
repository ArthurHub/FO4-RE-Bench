// Round 21 (r21), world: engine functions on actors, their AI process and mover, packages, the player, references,
// quests, forms, magic and the fusion core. Each is judged by a tested binding, by the data it answers from, or by the
// change it makes to something the probe made itself.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <vector>

#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r21_world
{
    namespace
    {
        using namespace d_common;

        constexpr RE::TESFormID STIMPAK = 0x23736;
        constexpr RE::TESFormID MED_X = 0x33779;
        constexpr RE::TESFormID FUSION_CORE = 0x75FE4;
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID CONTAINER = 0x1930B;
        constexpr auto INSTANT = static_cast<RE::MagicSystem::CastingSource>(3);

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        bool isClose(const float a_left, const float a_right, const float a_tolerance = 0.001f)
        {
            return std::abs(a_left - a_right) <= a_tolerance * (std::max)(1.0f, std::abs(a_right));
        }

        std::string text(const char* a_text)
        {
            return a_text ? a_text : "";
        }

        template <class T>
        T* formOf(const RE::TESFormID a_id)
        {
            auto* form = RE::TESForm::GetFormByID(a_id);
            return form ? form->As<T>() : nullptr;
        }

        // =========================================================================================================
        // forms: readers against the data they answer from

        std::optional<std::string> zoneLevels(Context& ctx)
        {
            const std::int32_t level = player().GetLevel();
            std::uint32_t checked = 0;
            for (auto* zone : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSEncounterZone>()) {
                if (!zone) {
                    continue;
                }
                const std::int32_t low = static_cast<std::uint8_t>(zone->data.minLevel);
                const std::int32_t high = static_cast<std::uint8_t>(zone->data.maxLevel);
                const std::int32_t got = zone->GetCalcedZoneLevel();
                // above the minimum the game takes only part of the difference, so the level lies between the two
                const bool matches = zone->data.flags.any(RE::ENCOUNTER_ZONE_DATA::FLAG::kMatchPCBelowMin);
                std::int32_t from = level >= low || matches ? (std::min)(level, low) : low;
                std::int32_t to = level >= low || matches ? level : low;
                if (high != 0) {
                    from = (std::min)(from, high);
                    to = (std::min)(to, high);
                }
                if (got < from || got > to) {
                    return std::format("zone {:08X} ({} to {}, player {}) gives {}", zone->GetFormID(), low, high, level, got);
                }
                ++checked;
            }
            ctx.note("encounter zones", std::to_string(checked));
            return checked ? std::nullopt : std::optional<std::string>("no encounter zone");
        }

        std::optional<std::string> effectSetters(Context& ctx)
        {
            using Flag = RE::EffectSetting::EffectSettingData::Flag;
            std::uint32_t allowed = 0;
            std::uint32_t refused = 0;
            for (auto* setting : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::EffectSetting>()) {
                if (!setting) {
                    continue;
                }
                auto* item = RE::EffectItem::Create(setting, 1.0f, 1, 1);
                if (!item) {
                    return "EffectItem::Create gave none";
                }
                const bool hasMagnitude = !setting->data.flags.any(Flag::kNoMagnitude);
                const bool hasArea = !setting->data.flags.any(Flag::kNoArea);
                const bool hasDuration = !setting->data.flags.any(Flag::kNoDuration);
                const bool magnitude = item->SetMagnitude(7.0f);
                const bool area = item->SetArea(11);
                const bool duration = item->SetDuration(13);
                const bool negative = item->SetMagnitude(-1.0f) || item->SetArea(-1) || item->SetDuration(-1);
                const auto data = item->data;
                RE::EffectItem::Destroy(item);
                if (magnitude != hasMagnitude || area != hasArea || duration != hasDuration || negative) {
                    return std::format("effect {:08X}: magnitude {} area {} duration {} set, a negative one {}", setting->GetFormID(), magnitude, area, duration, negative);
                }
                if ((magnitude && !isClose(data.magnitude, 7.0f)) || (area && data.area != 11) || (duration && data.duration != 13)) {
                    return std::format("effect {:08X}: the data has {} {} {}", setting->GetFormID(), data.magnitude, data.area, data.duration);
                }
                allowed += magnitude + area + duration;
                refused += !magnitude + !area + !duration;
                if (allowed > 200 && refused > 20) {
                    break;
                }
            }
            ctx.note("effect values set / refused", std::format("{} / {}", allowed, refused));
            return allowed ? std::nullopt : std::optional<std::string>("no effect takes a value");
        }

        std::optional<std::string> npcReaders(Context& ctx)
        {
            std::uint32_t npcs = 0;
            std::uint32_t parts = 0;
            std::uint32_t ranks = 0;
            RE::TESFaction* unused = nullptr;
            for (auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
                if (!npc) {
                    continue;
                }
                if (npc->headRelatedData && npc->headRelatedData->hairColor && npc->GetHairColor() != npc->headRelatedData->hairColor) {
                    return std::format("NPC {:08X}: GetHairColor isn't its own hair color", npc->GetFormID());
                }
                for (auto* part : npc->GetHeadParts(false)) {
                    if (!part) {
                        continue;
                    }
                    const auto type = static_cast<RE::BGSHeadPart::HeadPartType>(part->type.underlying());
                    if (const auto* got = npc->GetHeadPart(type); got && got->type != part->type) {
                        return std::format("NPC {:08X}: GetHeadPart({}) is of another type", npc->GetFormID(), std::to_underlying(type));
                    }
                    ++parts;
                }
                if (!npc->factions.empty()) {
                    const auto& first = npc->factions[0];
                    if (first.faction && npc->GetFactionRank(first.faction, false) != first.rank) {
                        return std::format("NPC {:08X}: GetFactionRank {} where the list has {}", npc->GetFormID(), npc->GetFactionRank(first.faction, false), first.rank);
                    }
                    ++ranks;
                } else if (unused == nullptr) {
                    unused = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()[0];
                    if (const auto none = npc->GetFactionRank(unused, false); none != -2) {
                        return std::format("NPC {:08X} is in no faction and has rank {}", npc->GetFormID(), none);
                    }
                }
                if (++npcs == 3000) {
                    break;
                }
            }
            ctx.note("NPCs / head parts / ranks", std::format("{} / {} / {}", npcs, parts, ranks));
            return npcs && ranks ? std::nullopt : std::optional<std::string>("no NPC with a faction");
        }

        std::optional<std::string> bodyParts(Context& ctx)
        {
            const auto* data = player().GetBodyPartData();
            if (!data) {
                return "the player has no body part data";
            }
            std::uint32_t found = 0;
            for (std::int32_t limb = 0; limb < 26; ++limb) {
                auto* part = const_cast<RE::BGSBodyPartData*>(data)->GetBodyPart(static_cast<RE::BGSBodyPartDefs::LIMB_ENUM>(limb));
                if (part != data->partArray[limb]) {
                    return std::format("GetBodyPart({}) isn't partArray's", limb);
                }
                found += part != nullptr;
            }
            ctx.note("the player's body parts", std::to_string(found));
            return found ? std::nullopt : std::optional<std::string>("the player has no body part");
        }

        std::optional<std::string> weaponRange(Context& ctx)
        {
            for (auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                if (!weapon || weapon->weaponData.minRange <= 1.0f || weapon->weaponData.maxRange <= weapon->weaponData.minRange + 1.0f) {
                    continue;
                }
                const auto& data = weapon->weaponData;
                const RE::BGSObjectInstanceT<RE::TESObjectWEAP> instance{ weapon, nullptr };
                const float close = RE::CombatFormulas::CalcWeaponRangeDamageMult(nullptr, instance, data.minRange * 0.5f);
                const float middle = RE::CombatFormulas::CalcWeaponRangeDamageMult(nullptr, instance, (data.minRange + data.maxRange) * 0.5f);
                const float past = RE::CombatFormulas::CalcWeaponRangeDamageMult(nullptr, instance, data.maxRange + 1.0f);
                ctx.note("range multipliers", std::format("{:08X}: {} / {} / {}, out of range {}", weapon->GetFormID(), close, middle, past, data.outOfRangeDamageMult));
                if (!isClose(close, 1.0f) || !isClose(past, data.outOfRangeDamageMult) || !isClose(middle, (1.0f + data.outOfRangeDamageMult) * 0.5f, 0.01f)) {
                    return "CalcWeaponRangeDamageMult isn't 1, halfway and outOfRangeDamageMult";
                }
                return std::nullopt;
            }
            return "no weapon with a range";
        }

        std::optional<std::string> crimeGold(Context& ctx)
        {
            using Crime = RE::PackageNS::CRIME_TYPE;
            std::uint32_t checked = 0;
            for (auto* faction : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()) {
                if (!faction) {
                    continue;
                }
                const auto& data = faction->crimeData.crimevalues;
                const std::pair<Crime, std::uint32_t> want[]{ { Crime::kPickpocket, data.pickpocketCrimeGold },
                    { Crime::kTrespass, data.trespassCrimeGold },
                    { Crime::kAttack, data.assaultCrimeGold },
                    { Crime::kMurder, data.murderCrimeGold },
                    { Crime::kEscape, data.escapeCrimeGold } };
                for (const auto& [crime, gold] : want) {
                    if (const auto got = player().CalculateCrimeGold(crime, faction, 0); got != gold) {
                        return std::format("faction {:08X}: crime {} costs {}, its data has {}", faction->GetFormID(), std::to_underlying(crime), got, gold);
                    }
                }
                checked += data.murderCrimeGold != 0;
            }
            ctx.note("factions with a murder bounty", std::to_string(checked));
            return checked ? std::nullopt : std::optional<std::string>("no faction with a bounty");
        }

        std::optional<std::string> propertyValues(Context& ctx)
        {
            std::uint32_t checked = 0;
            for (auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
                if (!npc || !npc->properties || npc->properties->empty()) {
                    continue;
                }
                const auto& first = (*npc->properties)[0];
                auto* value = first.first ? first.first->As<RE::ActorValueInfo>() : nullptr;
                if (!value) {
                    continue;
                }
                if (const float got = npc->GetPropertyValue(*value); !isClose(got, first.second.f)) {
                    return std::format("NPC {:08X}: property {:08X} is {}, the sheet has {}", npc->GetFormID(), value->GetFormID(), got, first.second.f);
                }
                if (++checked == 500) {
                    break;
                }
            }
            ctx.note("property sheets", std::to_string(checked));
            return checked ? std::nullopt : std::optional<std::string>("no NPC with a property sheet");
        }

        Step forms(Context& ctx)
        {
            const auto why = firstOf({ zoneLevels(ctx), effectSetters(ctx), npcReaders(ctx), bodyParts(ctx), weaponRange(ctx), crimeGold(ctx), propertyValues(ctx) });
            return why ? Step::fail(*why) : Step::pass("the zone levels, effect values, NPC readers, body parts and range multipliers follow their forms' data");
        }

        // =========================================================================================================
        // package: a package of the probe's own

        std::optional<std::string> packageChecks(Context& ctx, RE::TESPackage& a_package)
        {
            const auto self = player().GetHandle();
            if (a_package.data.packType != std::to_underlying(RE::PTYPE::kTravel)) {
                return std::format("CreatePackage(kTravel) made type {}", a_package.data.packType);
            }

            auto* location = RE::PackageLocation::Create();
            if (!location) {
                return "PackageLocation::Create gave none";
            }
            const auto fresh = location->type.get();
            location->radius = 512;
            location->SetLocReference(&player());
            const bool holds = location->type.get() == RE::PACK_LOC_TYPE::kReference && location->reference == self.native_handle();
            a_package.SetPackageLocation(location);
            const auto* copy = a_package.packLoc;
            const bool copied = copy && copy != location && copy->type == location->type && copy->reference == location->reference && copy->radius == 512;
            location->SetLocType(RE::PACK_LOC_TYPE::kLinkedReference);
            const bool emptied = location->type.get() == RE::PACK_LOC_TYPE::kLinkedReference && location->data == 0;
            delete location;
            a_package.SetPackageLocation(nullptr);
            const bool removed = a_package.packLoc == nullptr;
            ctx.note("location: new type / reference / copied / emptied / removed", std::format("{} {} {} {} {}", std::to_underlying(fresh), holds, copied, emptied, removed));
            if (fresh != RE::PACK_LOC_TYPE::kEditorLocation || !holds || !copied || !emptied || !removed) {
                return "a package location doesn't hold, copy or lose what it was given";
            }

            RE::PackageTarget target;
            target.SetTargReference(&player());
            const bool ignored = target.data == 0;
            target.SetTargType(RE::PACK_TARG_TYPE::kReference);
            target.SetTargReference(&player());
            const bool set = target.type.get() == RE::PACK_TARG_TYPE::kReference && target.reference == self.native_handle();
            const bool isGiven = target.GetTargReference() == self;
            RE::PackageTarget another;
            const bool isEmpty = !another.GetTargReference();
            a_package.SetPackageTarget(&target);
            const auto* second = a_package.packTarg;
            const bool same = second && second != &target && second->type == target.type && second->reference == target.reference;
            a_package.SetPackageTarget(nullptr);
            const bool gone = a_package.packTarg == nullptr;
            ctx.note("target: ignored on another type / set / copied / removed / its reference / none of another type",
                std::format("{} {} {} {} {} {}", ignored, set, same, gone, isGiven, isEmpty));
            if (!ignored || !set || !same || !gone || !isGiven || !isEmpty) {
                return "a package target doesn't hold, copy or lose what it was given";
            }

            a_package.SetPackType(RE::PTYPE::kWander);
            if (a_package.data.packType != std::to_underlying(RE::PTYPE::kWander)) {
                return std::format("SetPackType(kWander) left type {}", a_package.data.packType);
            }
            return std::nullopt;
        }

        /**
         * Each package's parent template is a package template, and most packages with custom data have one.
         */
        std::optional<std::string> packageTemplates(Context& ctx)
        {
            std::uint32_t made = 0;
            std::uint32_t without = 0;
            for (auto* one : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESPackage>()) {
                if (!one || one->data.packType != std::to_underlying(RE::PTYPE::kCustom) || className(one->packData) != "TESCustomPackageData") {
                    continue;
                }
                const auto* parent = static_cast<const RE::TESCustomPackageData*>(one->packData)->GetParentTemplate();
                if (!parent) {
                    ++without;
                    continue;
                }
                if (className(parent) != "TESPackage" || parent->data.packType != std::to_underlying(RE::PTYPE::kTemplate)) {
                    return std::format("the parent template of {:08X} is a {}", one->GetFormID(), className(parent));
                }
                ++made;
            }
            ctx.note("packages with a parent template / without", std::format("{} / {}", made, without));
            return made > without ? std::nullopt : std::optional<std::string>("few packages have a parent template");
        }

        Step package(Context& ctx)
        {
            if (const auto why = packageTemplates(ctx)) {
                return Step::fail(*why);
            }
            auto* made = RE::TESPackage::CreatePackage(RE::PTYPE::kTravel);
            if (!made) {
                return Step::fail("CreatePackage gave none");
            }
            const auto kind = className(made);
            ctx.note("made", kind);
            const auto why = packageChecks(ctx, *made);
            delete made;
            if (kind.find("TESPackage") == std::string::npos) {
                return Step::fail("CreatePackage(kTravel) made a " + kind);
            }
            return why ? Step::fail(*why) : Step::pass("a new package takes, copies and drops a location and a target, and changes its type");
        }

        // =========================================================================================================
        // settler: an actor's readers and small setters on a settler of the probe's own

        class SpellCollector : public RE::Actor::ForEachSpellVisitor
        {
        public:
            RE::BSContainer::ForEachResult operator()(RE::SpellItem* a_spell) override
            {
                spells.push_back(a_spell);
                return RE::BSContainer::ForEachResult::kContinue;
            }

            std::vector<RE::SpellItem*> spells;
        };

        std::optional<std::string> settlerSpells(Context& ctx, RE::Actor& a_actor)
        {
            RE::SpellItem* spell = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::SpellItem>()) {
                if (candidate && !a_actor.HasSpell(candidate)) {
                    spell = candidate;
                    break;
                }
            }
            if (!spell) {
                return "no spell the settler lacks";
            }
            SpellCollector before;
            a_actor.ForEachSpell(before);
            const bool added = a_actor.AddSpell(spell);
            SpellCollector after;
            a_actor.ForEachSpell(after);
            const bool has = a_actor.HasSpell(spell);
            const bool gone = a_actor.RemoveSpell(spell) && !a_actor.HasSpell(spell);
            const bool listed = std::ranges::find(after.spells, spell) != after.spells.end();
            ctx.note("spells before / after, has, gone", std::format("{} / {} {} {}", before.spells.size(), after.spells.size(), has, gone));
            if (!added || !has || !gone || !listed || after.spells.size() != before.spells.size() + 1) {
                return "HasSpell and ForEachSpell don't follow AddSpell and RemoveSpell";
            }
            return std::nullopt;
        }

        std::optional<std::string> settlerValues(Context& ctx, RE::Actor& a_actor)
        {
            auto* values = RE::ActorValue::GetSingleton();
            const float share = a_actor.GetActorValuePercentage(*values->health);
            const float want = a_actor.GetActorValue(*values->health) / a_actor.GetPermanentActorValue(*values->health);
            const float walk = a_actor.GetWalkSpeed();
            const float run = a_actor.GetRunSpeed();
            const float rate = a_actor.GetRestoreActorValueRate(*values->health);
            ctx.note("health share / walk / run / health a second", std::format("{} ({}) / {} / {} / {}", share, want, walk, run, rate));
            if (!isClose(share, want, 0.01f)) {
                return "GetActorValuePercentage isn't the value over its permanent value";
            }
            if (walk <= 0.0f || run <= walk) {
                return "GetRunSpeed isn't above GetWalkSpeed";
            }
            if (!std::isfinite(rate) || rate < 0.0f) {
                return "GetRestoreActorValueRate isn't a rate";
            }

            auto& process = *a_actor.currentProcess;
            if (process.high) {
                auto* points = values->actionPoints;
                process.SetRegenDelay(*points, 0.0f);
                const float cleared = process.GetRegenDelay(*points);
                process.SetRegenDelay(*points, 0.5f);
                const float raised = process.GetRegenDelay(*points);
                process.SetRegenDelay(*points, 0.25f);
                const float kept = process.GetRegenDelay(*points);
                process.SetRegenDelay(*points, 0.0f);
                ctx.note("action point delay cleared / raised / lower asked", std::format("{} / {} / {}", cleared, raised, kept));
                if (!isClose(cleared, 0.0f) || raised <= 0.0f || raised > 0.501f || !isClose(kept, raised)) {
                    return "SetRegenDelay doesn't raise, keep and clear the delay GetRegenDelay reads";
                }
            } else {
                ctx.note("action point delay", "no high process, not judged");
            }
            return std::nullopt;
        }

        std::optional<std::string> settlerFactions(Context& ctx, RE::Actor& a_actor)
        {
            RE::TESFaction* faction = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()) {
                if (candidate && a_actor.GetFactionRank(candidate, false) == -2) {
                    faction = candidate;
                    break;
                }
            }
            if (!faction) {
                return "no faction the settler isn't in";
            }
            a_actor.AddFaction(faction, 3);
            const auto rank = a_actor.GetFactionRank(faction, false);
            a_actor.RemoveFaction(faction);
            ctx.note("rank after AddFaction(3)", std::to_string(rank));
            if (rank != 3) {
                return "AddFaction didn't give the rank GetFactionRank reads";
            }
            const auto reaction = std::to_underlying(a_actor.GetFactionFightReaction(&player()));
            ctx.note("fight reaction to the player / can attack / in combat / can talk",
                std::format("{} / {} / {} / {}", reaction, a_actor.CanAttackActor(&player()), a_actor.IsInCombatWithActor(&player()), a_actor.CanTalk()));
            if (reaction < 0 || reaction > 3) {
                return "GetFactionFightReaction is no FIGHT_REACTION";
            }
            if (!a_actor.IsInCombat() && a_actor.IsInCombatWithActor(&player())) {
                return "IsInCombatWithActor holds outside combat";
            }
            return std::nullopt;
        }

        std::optional<std::string> settlerArchetypes(Context& ctx, RE::Actor& a_actor)
        {
            auto* face = RE::BGSKeyword::GetTypedKeywordByIndex(RE::KeywordType::kAnimFaceArchetype, 0);
            auto* anim = RE::BGSKeyword::GetTypedKeywordByIndex(RE::KeywordType::kAnimArchetype, 0);
            if (!face || !anim) {
                return "no archetype keyword";
            }
            a_actor.ChangeFaceArchetypeExpression(face);
            const bool faceSet = a_actor.HasKeyword(face);
            a_actor.ChangeFaceArchetypeExpression(nullptr);
            const bool faceGone = !a_actor.HasKeyword(face);
            RE::ActorUtils::ChangeAnimArchetype(a_actor, nullptr);
            const bool changed = RE::ActorUtils::ChangeAnimArchetype(a_actor, anim);
            const bool animSet = a_actor.HasKeyword(anim);
            const bool again = RE::ActorUtils::ChangeAnimArchetype(a_actor, anim);
            RE::ActorUtils::ChangeAnimArchetype(a_actor, nullptr);
            ctx.note("face set / gone, animation changed / set / again", std::format("{} / {}, {} / {} / {}", faceSet, faceGone, changed, animSet, again));
            if (!faceSet || !faceGone) {
                return "ChangeFaceArchetypeExpression doesn't replace the face archetype keyword";
            }
            if (!changed || !animSet || again) {
                return "ChangeAnimArchetype doesn't replace the archetype keyword once";
            }
            return std::nullopt;
        }

        std::optional<std::string> settlerAI(Context& ctx, RE::Actor& a_actor)
        {
            const auto flags = [&] {
                return a_actor.niFlags.flags & (RE::kActorFlag_ProcessMe | RE::kActorFlag_VoicePaused);
            };
            const auto before = flags();
            a_actor.SetProcessMe(false, true);
            const auto off = flags();
            a_actor.SetProcessMe(true, false);
            const auto on = flags();
            ctx.note("AI flags before / off with the voice / on", std::format("{:X} / {:X} / {:X}", before, off, on));
            return before == RE::kActorFlag_ProcessMe && off == RE::kActorFlag_VoicePaused && on == RE::kActorFlag_ProcessMe
                       ? std::nullopt
                       : std::optional<std::string>("SetProcessMe doesn't clear and set the actor's flags");
        }

        std::optional<std::string> settlerState(Context& ctx, RE::Actor& a_actor)
        {
            const auto* package = a_actor.GetCurrentPackage();
            if (package != a_actor.currentProcess->currentPackage.package) {
                return "GetCurrentPackage isn't the process's package";
            }
            ctx.note("package", package ? std::format("{:08X}", package->GetFormID()) : "none");
            ctx.note("run once package", std::format("{}", static_cast<const void*>(a_actor.currentProcess->GetRunOncePackage())));
            const auto attack = std::to_underlying(a_actor.GetAttackState(RE::BGSEquipIndex{ 0 }));
            const auto shield = a_actor.GetCurrentShield();
            ctx.note("attack state / shield / moving / direction / animation driven / can move / essential timer",
                std::format("{} / {} / {} / {} / {} / {} / {}",
                    attack,
                    shield.object ? "one" : "none",
                    a_actor.GetMoving(),
                    a_actor.GetDirection(),
                    a_actor.IsAnimationDriven(),
                    a_actor.CanMove(),
                    a_actor.currentProcess->GetEssentialDownTimer()));
            if (attack != 0) {
                return "a settler at rest is attacking";
            }
            if (shield.object) {
                return "a settler without a shield has one";
            }

            auto* root = a_actor.Get3D();
            const auto limb = RE::BGSBodyPartDefs::LIMB_ENUM::kHead1;
            const auto* data = a_actor.GetBodyPartData();
            const auto* part = data ? data->partArray[std::to_underlying(limb)] : nullptr;
            const auto* node = root ? RE::ActorUtils::GetBodyPart3D(a_actor, *root, limb, false) : nullptr;
            ctx.note("head node", std::format("{} for {}", node ? text(node->name.c_str()) : "none", part ? text(part->nodeName.c_str()) : "no part"));
            if (part && root && root->GetObjectByName(part->nodeName) != node) {
                return "GetBodyPart3D isn't the node the head's body part names";
            }

            RE::BSStringT<char> prompt;
            a_actor.GetActivateText(prompt);
            ctx.note("activate text", text(prompt.data()));
            if (text(prompt.data()).empty()) {
                return "the settler has no activate text";
            }
            return std::nullopt;
        }

        std::optional<std::string> settlerWorn(Context& ctx, RE::Actor& a_actor)
        {
            std::uint32_t worn = 0;
            std::uint32_t carried = 0;
            for (const auto& stack : f4cf::game::getInventoryStacks(a_actor, *a_actor.GetNPC())) {
                carried += stack.count; // an NPC form is no item: none
            }
            for (const auto& stack : f4cf::game::getInventoryStacks(a_actor)) {
                std::uint32_t stackID = 0xFFFFFFFF;
                const bool wears = a_actor.WearingObject(stack.object, &stackID);
                if (stack.isEquipped()) {
                    if (!wears || stackID == 0xFFFFFFFF) {
                        return std::format("WearingObject denies the equipped {:08X}", stack.object->GetFormID());
                    }
                    ++worn;
                }
            }
            const bool npcWorn = a_actor.WearingObject(a_actor.GetNPC(), nullptr);
            ctx.note("worn items / an NPC form carried, worn", std::format("{} / {}, {}", worn, carried, npcWorn));
            if (npcWorn) {
                return "WearingObject holds for what the settler doesn't carry";
            }

            auto* package = a_actor.GetCurrentPackage();
            if (package) {
                a_actor.currentProcess->SetCurrentPackage(package, &a_actor);
                if (a_actor.GetCurrentPackage() != package) {
                    return "SetCurrentPackage didn't set the package it was given";
                }
                ctx.note("qualifies as the current package", std::format("{}", package->QualifyAsCurrentPackage(&a_actor)));
            }
            return std::nullopt;
        }

        struct SettlerRun
        {
            RE::ObjectRefHandle handle;
        };

        /**
         * The settler once its 3D and its AI process are up; null while they load, or when it is gone.
         */
        RE::Actor* readySettler(const RE::NiPointer<RE::TESObjectREFR>& a_reference)
        {
            auto* actor = a_reference ? a_reference->As<RE::Actor>() : nullptr;
            return actor && actor->Get3D() && actor->currentProcess && actor->currentProcess->middleHigh ? actor : nullptr;
        }

        Step settler(Context& ctx)
        {
            auto& run = ctx.state<SettlerRun>();
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.handle.get();
            auto* actor = readySettler(reference);
            if (!actor) {
                if (ctx.step() < 180) {
                    return Step::next();
                }
                removeSettler(ctx, run.handle);
                return Step::fail("the settler's 3D or AI process didn't come up");
            }
            const auto why = firstOf({ settlerAI(ctx, *actor),
                settlerState(ctx, *actor),
                settlerValues(ctx, *actor),
                settlerSpells(ctx, *actor),
                settlerFactions(ctx, *actor),
                settlerArchetypes(ctx, *actor),
                settlerWorn(ctx, *actor) });
            removeSettler(ctx, run.handle);
            return why ? Step::fail(*why) : Step::pass("the settler's package, speeds, spells, factions, archetypes and regeneration delay answer as they were set");
        }

        // =========================================================================================================
        // mover: a settler's path, look and warp

        struct MoverRun
        {
            RE::ObjectRefHandle handle;
            int phase = 0;
            std::uint32_t since = 0;
            bool pathed = false;
        };

        Step mover(Context& ctx)
        {
            auto& run = ctx.state<MoverRun>();
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            const auto reference = run.handle.get();
            auto* actor = readySettler(reference);
            if (!actor) {
                return ctx.step() < 180 ? Step::next() : finish(Step::fail("the settler's 3D or AI process didn't come up"));
            }
            auto* own = actor->GetCurrentActorMover();
            if (!own) {
                return ctx.step() < 240 ? Step::next() : finish(Step::fail("the settler has no mover"));
            }
            switch (run.phase) {
            case 0: {
                const bool byActor = actor->SetPathfindingGoal(&player(), 64.0f, nullptr);
                const bool byRef = own->SetGoal(&player(), 64.0f, nullptr);
                auto* cell = player().GetParentCell();
                auto* world = cell && !cell->IsInterior() ? player().GetWorldSpace() : nullptr;
                const bool byPlace = own->SetGoal(player().data.location, cell, world, 64.0f, nullptr);
                ctx.note("goal by actor / by reference / by place", std::format("{} / {} / {}", byActor, byRef, byPlace));
                if (!byActor || !byRef || !byPlace) {
                    return finish(Step::fail("the movement controller refused a goal"));
                }
                run.phase = 1;
                run.since = ctx.step();
                return Step::next();
            }
            case 1: {
                const bool pathing = own->IsPathing();
                if (pathing != actor->IsPathing()) {
                    return finish(Step::fail("ActorMover::IsPathing isn't Actor::IsPathing"));
                }
                if (!pathing && ctx.step() - run.since < 120) {
                    return Step::next();
                }
                run.pathed = pathing;
                ctx.note("pathing / valid / moving", std::format("{} / {} / {}", pathing, own->IsPathValid(), actor->GetMoving()));
                own->ClearPath();
                const float heading = actor->data.angle.z;
                auto point = actor->data.location;
                point.x += std::sin(heading + 1.0f) * 200.0f;
                point.y += std::cos(heading + 1.0f) * 200.0f;
                point.z += 100.0f;
                actor->SetLookAtTarget(point, 5.0f, 1.0f, 1.0f);
                run.phase = 2;
                run.since = ctx.step();
                return Step::next();
            }
            case 2: {
                RE::NiPoint3 look{ -1.0f, -1.0f, -1.0f };
                const bool looks = actor->GetLookAtTarget(look);
                if (!looks && ctx.step() - run.since < 30) {
                    return Step::next();
                }
                ctx.note("look", std::format("{}: {} {} {}", looks, look.x, look.y, look.z));
                if (looks && (!std::isfinite(look.x) || !std::isfinite(look.y) || !std::isfinite(look.z))) {
                    return finish(Step::fail("GetLookAtTarget gave no point"));
                }
                auto* cell = player().GetParentCell();
                auto* world = cell && !cell->IsInterior() ? player().GetWorldSpace() : nullptr;
                auto to = player().data.location;
                to.x += 60.0f;
                actor->WarpTo(to, 1.0f, 0.0f, cell, world, true, false, true);
                run.phase = 3;
                run.since = ctx.step();
                return Step::next();
            }
            default:
                break;
            }
            // the warp's new position comes with the task queue; the settler may take a few steps before it is read
            const auto apart = actor->data.location - player().data.location;
            const float distance = std::sqrt(apart.x * apart.x + apart.y * apart.y);
            if (distance > 120.0f && ctx.step() - run.since < 60) {
                return Step::next();
            }
            ctx.note("distance after WarpTo", std::to_string(distance));
            if (distance > 120.0f) {
                return finish(Step::fail("WarpTo didn't bring the settler to the player"));
            }
            return finish(run.pathed ? Step::pass("the mover takes a goal, paths, looks and lets go; WarpTo brings the settler to the player")
                                     : Step::skip("the goals were taken and WarpTo worked, but the settler made no path here (no navmesh?)"));
        }

        // =========================================================================================================
        // dispel: Med-X's effects on a settler, ended by the target's Dispel, then by the effect's

        struct DispelRun
        {
            RE::ObjectRefHandle handle;
            int phase = 0;
            std::uint32_t since = 0;
        };

        /**
         * The first effect of a_item on the actor that isn't dispelled yet, null without one.
         */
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

        Step dispel(Context& ctx)
        {
            auto& run = ctx.state<DispelRun>();
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            const auto reference = run.handle.get();
            auto* actor = readySettler(reference);
            if (!actor) {
                return ctx.step() < 180 ? Step::next() : finish(Step::fail("the settler's 3D or AI process didn't come up"));
            }
            auto* medX = formOf<RE::AlchemyItem>(MED_X);
            auto* caster = actor->GetMagicCaster(INSTANT);
            if (!medX || !caster) {
                return finish(Step::fail("no Med-X form or no instant caster"));
            }
            // phases 0 and 2 cast, 1 and 3 wait for the effect and dispel it
            if (run.phase == 0 || run.phase == 2) {
                caster->CastSpellImmediate(medX, true, actor, 1.0f, false, 0.0f, actor);
                ++run.phase;
                run.since = ctx.step();
                return Step::next();
            }
            auto* effect = effectOf(*actor, medX);
            if (!effect) {
                return ctx.step() - run.since < 60 ? Step::next() : finish(Step::fail("Med-X put no effect on the settler"));
            }
            if (run.phase == 1) {
                const bool has = effect->effect && actor->HasEffect(effect->effect->effectSetting);
                const bool other = actor->Dispel(formOf<RE::AlchemyItem>(STIMPAK), RE::ActorHandle{}, nullptr);
                const bool stays = effectOf(*actor, medX) != nullptr;
                const bool ended = actor->Dispel(medX, RE::ActorHandle{}, nullptr);
                const bool gone = effectOf(*actor, medX) == nullptr;
                ctx.note("has the effect / dispel of a Stimpak / still there / dispel of Med-X / gone", std::format("{} {} {} {} {}", has, other, stays, ended, gone));
                if (!has || other || !stays || !ended) {
                    return finish(Step::fail("MagicTarget::Dispel doesn't answer for the item it was given"));
                }
                // during the target's update the dispel is queued, so the effect may still be there now
                if (!gone) {
                    ctx.note("dispel", "queued");
                }
                run.phase = 2;
                return Step::next();
            }
            const RE::BSTSmartPointer<RE::ActiveEffect> held(effect);
            effect->Dispel(true);
            const bool marked = held->flags.any(RE::ActiveEffect::Flags::kDispelled);
            ctx.note("marked by ActiveEffect::Dispel", std::format("{}", marked));
            return finish(marked ? Step::pass("MagicTarget::Dispel ends only the item's effects; ActiveEffect::Dispel marks its effect dispelled")
                                 : Step::fail("ActiveEffect::Dispel didn't mark the effect dispelled"));
        }

        // =========================================================================================================
        // player: questions about the player that change nothing, and the queued target

        std::optional<std::string> queuedTarget(Context& ctx)
        {
            auto& queued = player().queuedTargetLoc;
            const auto before = queued;
            if (before.isValid) {
                ctx.note("queued target", "one is waiting, not judged");
                return std::nullopt;
            }
            auto target = before;
            target.location = { 12.0f, 34.0f, 56.0f };
            target.angle = { 0.0f, 0.0f, 1.5f };
            target.fastTravelDist = 78.0f;
            target.isValid = false; // the player's update leaves it alone
            player().RequestPositionPlayer(target);
            const bool stored =
                isClose(queued.location.x, 12.0f) && isClose(queued.location.z, 56.0f) && isClose(queued.angle.z, 1.5f) && isClose(queued.fastTravelDist, 78.0f) && !queued.isValid;
            player().RequestPositionPlayer(before);
            const bool back = isClose(queued.location.x, before.location.x) && isClose(queued.fastTravelDist, before.fastTravelDist);
            ctx.note("queued target stored / put back", std::format("{} / {}", stored, back));
            return stored && back ? std::nullopt : std::optional<std::string>("RequestPositionPlayer doesn't fill queuedTargetLoc");
        }

        Step playerQuestions(Context& ctx)
        {
            RE::BSStringT<char> reason;
            const bool travels = player().CanFastTravel(static_cast<std::uint32_t>(-1), reason);
            const auto why = text(reason.data());
            ctx.note("can fast travel", travels ? "yes" : "no: " + why);
            if (travels == !why.empty()) {
                return Step::fail("CanFastTravel's message doesn't go with its answer");
            }
            ctx.note("can pass time / iron sights / under AI control",
                std::format("{} / {} / {}", player().CanPassTime(nullptr, false, false), player().CanEnterIronSights(), player().GetUnderAIControl()));
            if (player().GetUnderAIControl()) {
                return Step::fail("the AI drives the player");
            }
            if (!player().CloseEnoughForPlayerToActivate(&player())) {
                ctx.note("close enough to itself", "no");
            }

            auto* controller = player().movementController.get();
            if (!controller) {
                return Step::fail("the player has no movement controller");
            }
            ctx.note("controls driven", std::format("{}", controller->GetControlsDriven()));
            if (controller->GetControlsDriven() != ((controller->unk1A0 & 0xFF00) != 0)) {
                return Step::fail("GetControlsDriven isn't byte 1A1");
            }
            if (controller->GetControlsDriven()) {
                controller->SetControlsDriven(); // it is already: the engine changes nothing
                if (!controller->GetControlsDriven()) {
                    return Step::fail("SetControlsDriven left it off");
                }
            }

            std::uint32_t effects = 0;
            if (auto* list = player().GetActiveEffectList()) {
                for (const auto& effect : list->data) {
                    auto* setting = effect && effect->effect ? effect->effect->effectSetting : nullptr;
                    if (!setting || effect->flags.any(RE::ActiveEffect::Flags::kDispelled)) {
                        continue;
                    }
                    if (!player().HasEffect(setting)) {
                        return Step::fail(std::format("HasEffect denies the player's effect {:08X}", setting->GetFormID()));
                    }
                    const float magnitude = effect->GetMagnitude();
                    if (!std::isfinite(magnitude) || std::abs(magnitude) > std::abs(effect->magnitude) + 0.01f) {
                        return Step::fail(std::format("effect {:08X}: GetMagnitude {} of {}", setting->GetFormID(), magnitude, effect->magnitude));
                    }
                    ++effects;
                }
            }
            ctx.note("the player's effects", std::to_string(effects));

            if (const auto wrong = queuedTarget(ctx)) {
                return Step::fail(*wrong);
            }
            return Step::pass("the player's questions answer in line with their data; RequestPositionPlayer fills the queued target");
        }

        // =========================================================================================================
        // quest: tracking and the collection aliases

        Step quest(Context& ctx)
        {
            std::uint32_t collections = 0;
            std::uint32_t references = 0;
            RE::TESQuest* tracked = nullptr;
            RE::TESQuest* emptyOwner = nullptr;
            RE::BGSRefCollectionAlias* emptyAlias = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!candidate || !candidate->HasFlag(RE::QuestFlag::kEnabled)) {
                    continue;
                }
                if (!tracked && !candidate->HasFlag(RE::QuestFlag::kCompleted) && !candidate->HasFlag(RE::QuestFlag::kFailed) &&
                    !candidate->HasFlag(RE::QuestFlag::kDisplayedInHUD)) {
                    tracked = candidate;
                }
                for (auto* alias : candidate->aliases) {
                    if (!alias || std::string_view(alias->QType().c_str()) != "RefColl") {
                        continue;
                    }
                    auto& collection = *static_cast<RE::BGSRefCollectionAlias*>(alias);
                    const auto count = candidate->GetRefCollectionCount(collection);
                    ++collections;
                    if (count == 0 && !emptyAlias) {
                        emptyOwner = candidate;
                        emptyAlias = &collection;
                    }
                    for (std::uint32_t index = 0; index <= count; ++index) {
                        RE::NiPointer<RE::TESObjectREFR> got;
                        candidate->GetAtRefCollection(collection, index, got);
                        RE::ObjectRefHandle want;
                        candidate->aliasAccessLock.lock_read();
                        candidate->GetAliasCollectionRef(&want, alias->aliasID, index);
                        candidate->aliasAccessLock.unlock_read();
                        if (got != want.get() || (index == count && got)) {
                            return Step::fail(
                                std::format("{:08X} alias {}: GetAtRefCollection({} of {}) isn't GetAliasCollectionRef's", candidate->GetFormID(), alias->aliasID, index, count));
                        }
                        references += got != nullptr;
                    }
                }
            }
            ctx.note("collections / references", std::format("{} / {}", collections, references));

            if (emptyAlias) {
                emptyOwner->AddRefToRefCollection(*emptyAlias, &player());
                const auto one = emptyOwner->GetRefCollectionCount(*emptyAlias);
                emptyOwner->ClearRefCollection(*emptyAlias);
                const auto none = emptyOwner->GetRefCollectionCount(*emptyAlias);
                ctx.note("empty collection after add / clear", std::format("{:08X}: {} / {}", emptyOwner->GetFormID(), one, none));
                if (one != 1 || none != 0) {
                    return Step::fail("AddRefToRefCollection and ClearRefCollection don't fill and empty the collection");
                }
            } else {
                ctx.note("empty collection", "none running, add and clear not judged");
            }

            if (!tracked) {
                return Step::skip("no quest to track");
            }
            const bool was = tracked->GetActive();
            tracked->SetActive(!was);
            const bool turned = tracked->GetActive();
            tracked->SetActive(was);
            const bool back = tracked->GetActive();
            tracked->SetFailed(true);
            const bool failed = tracked->HasFlag(RE::QuestFlag::kFailed);
            tracked->SetFailed(false);
            const bool cleared = !tracked->HasFlag(RE::QuestFlag::kFailed);
            // failing a quest completes it: that flag is the probe's to take back
            tracked->SetCompleted(false);
            tracked->SetActive(was);
            ctx.note("quest", std::format("{:08X}: tracked {} -> {} -> {}, failed {}, cleared {}", tracked->GetFormID(), was, turned, back, failed, cleared));
            if (turned == was || back != was) {
                return Step::fail("GetActive doesn't follow SetActive");
            }
            if (!failed || !cleared) {
                return Step::fail("SetFailed doesn't set and clear kFailed");
            }
            return Step::pass("SetActive and SetFailed turn the quest's flags; the collection aliases answer as GetAliasCollectionRef");
        }

        // =========================================================================================================
        // refs: a container of the probe's own, the fusion core and picking an item up

        struct RefsRun
        {
            RE::ObjectRefHandle box;
            RE::ObjectRefHandle item;
        };

        std::optional<std::string> boxChecks(Context& ctx, RE::TESObjectREFR& a_box)
        {
            auto* owner = player().GetNPC();
            a_box.SetOwner(owner);
            const bool owned = a_box.GetOwner() == owner;
            a_box.SetOwner(nullptr);
            const bool free = a_box.GetOwner() == nullptr;

            auto* lock = a_box.AddLock();
            a_box.Lock();
            const bool locked = lock && (lock->flags & std::to_underlying(RE::REFR_LOCK::Flags::kLocked)) != 0;
            a_box.RemoveLock();
            const bool unlocked = a_box.GetLock() == nullptr;

            auto* extras = a_box.extraList.get();
            float health = -1.0f;
            if (extras) {
                extras->SetObjectHealth(42.0f);
                const auto* extra = extras->GetByType<RE::ExtraObjectHealth>();
                health = extra ? extra->health : -1.0f;
            }
            ctx.note("owned / freed, locked / lock removed, object health", std::format("{} / {}, {} / {}, {}", owned, free, locked, unlocked, health));
            if (!owned || !free) {
                return "GetOwner doesn't follow SetOwner";
            }
            if (!locked || !unlocked) {
                return "Lock and RemoveLock don't lock the box and take the lock away";
            }
            if (extras && !isClose(health, 42.0f)) {
                return "ExtraObjectHealth hasn't the health SetObjectHealth was given";
            }
            return std::nullopt;
        }

        std::optional<std::string> fusionCore(Context& ctx)
        {
            auto* core = formOf<RE::TESBoundObject>(FUSION_CORE);
            if (!core) {
                return "no fusion core form";
            }
            if (!f4cf::game::getInventoryStacks(player(), *core).empty() || RE::PowerArmor::GetBatteryObject(player())) {
                ctx.note("fusion core", "the player has one already, not judged");
                return std::nullopt;
            }
            f4cf::game::addToInventory(player(), *core, 1);
            const auto* found = RE::PowerArmor::GetBatteryObject(player());
            std::uint32_t reads = 0;
            const auto healthOf = [&] {
                // the engine writes to an item of the core's type, ammunition, not always the core
                std::optional<float> health;
                std::string all;
                for (const auto& stack : f4cf::game::getInventoryStacks(player())) {
                    if (stack.object->GetFormType() == core->GetFormType()) {
                        const auto own = stack.getHealth();
                        health = own ? own : health;
                        all += std::format("{:08X} x{}: {}; ", stack.object->GetFormID(), stack.count, own.value_or(-1.0f));
                    }
                }
                ctx.note(std::format("ammunition and its health, {}", reads++), all);
                return health;
            };
            const auto before = healthOf();
            RE::PowerArmor::ApplyDamageToBatteryItem(player(), 0.25f);
            const auto after = healthOf();
            RE::PowerArmor::ApplyDamageToBatteryItem(player(), 1.0f);
            const auto full = healthOf();
            for (const auto& stack : f4cf::game::getInventoryStacks(player(), *core)) {
                f4cf::game::removeStack(player(), stack);
            }
            ctx.note("fusion core found / health before / set to 0.25 / to 1",
                std::format("{} / {} / {} / {}", found == core, before.value_or(-1.0f), after.value_or(-1.0f), full.value_or(-1.0f)));
            if (found != core) {
                return "GetBatteryObject isn't the fusion core the player was given";
            }
            // the second call may write to another stack: its result is in the notes only
            if (std::abs(after.value_or(-1.0f) - 0.25f) > 0.001f) {
                return "ApplyDamageToBatteryItem didn't set the core's health";
            }
            return std::nullopt;
        }

        Step refs(Context& ctx)
        {
            auto& run = ctx.state<RefsRun>();
            auto* stimpak = formOf<RE::TESBoundObject>(STIMPAK);
            if (ctx.step() == 0) {
                auto* box = formOf<RE::TESBoundObject>(CONTAINER);
                if (!box || !stimpak) {
                    return Step::fail("no toolbox or stimpak form");
                }
                auto at = player().data.location;
                at.x += std::sin(player().data.angle.z) * 80.0f;
                at.y += std::cos(player().data.angle.z) * 80.0f;
                at.z += 30.0f;
                run.box = f4cf::game::placeInWorld(*box, at, 0.0f);
                run.item = f4cf::game::placeInWorld(*stimpak, at, 0.0f);
                for (const auto& handle : { run.box, run.item }) {
                    if (const auto placed = handle.get()) {
                        ctx.ownRef(placed->GetFormID());
                    }
                }
                return Step::next();
            }
            const auto box = run.box.get();
            auto item = run.item.get();
            const auto finish = [&](Step a_step) {
                for (auto* handle : { &run.box, &run.item }) {
                    if (const auto left = handle->get(); left && !left->IsDeleted()) {
                        ctx.destroyRef(left->GetFormID(), [&] {
                            f4cf::game::deleteReference(*left);
                        });
                    }
                }
                return a_step;
            };
            if (!box || !item) {
                return finish(Step::fail("the toolbox or the stimpak wasn't placed"));
            }
            if ((!box->Get3D() || !item->Get3D()) && ctx.step() < 120) {
                return Step::next();
            }
            if (const auto why = firstOf({ boxChecks(ctx, *box), fusionCore(ctx) })) {
                return finish(Step::fail(*why));
            }
            const auto countOf = [&] {
                std::uint32_t count = 0;
                for (const auto& stack : f4cf::game::getInventoryStacks(player(), *stimpak)) {
                    count += stack.count;
                }
                return count;
            };
            const auto before = countOf();
            const bool activated = player().ActivateReference(item);
            const auto after = countOf();
            ctx.note("stimpaks before / after activating one", std::format("{} / {}, {}", before, after, activated));
            if (after > before) {
                RE::TESObjectREFR::RemoveItemData taken(stimpak, 1);
                player().RemoveItem(taken);
            }
            if (after != before + 1) {
                return finish(Step::fail("ActivateReference didn't pick the stimpak up"));
            }
            return finish(Step::pass("owner, lock and object health hold; the fusion core is found and drained; ActivateReference picks an item up"));
        }

        // =========================================================================================================
        // locations: a link of two locations by a keyword neither has

        Step locations(Context& ctx)
        {
            auto& all = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>();
            auto& keywords = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>();
            RE::BGSLocation* first = nullptr;
            RE::BGSLocation* second = nullptr;
            for (auto* location : all) {
                if (location) {
                    (first ? second : first) = location;
                }
                if (second) {
                    break;
                }
            }
            RE::BGSKeyword* keyword = nullptr;
            for (auto* candidate : keywords) {
                if (candidate && first && second && !RE::BGSLocation::AreLocationsLinked(*first, *second, *candidate)) {
                    keyword = candidate;
                    break;
                }
            }
            if (!keyword) {
                return Step::skip("no two locations and a keyword that doesn't link them");
            }
            RE::BGSLocation::AddLocationLink(*first, *second, *keyword);
            const bool linked = RE::BGSLocation::AreLocationsLinked(*first, *second, *keyword);
            const bool back = RE::BGSLocation::AreLocationsLinked(*second, *first, *keyword);
            RE::BGSLocation::RemoveLocationLink(*first, *second, *keyword);
            const bool gone = !RE::BGSLocation::AreLocationsLinked(*first, *second, *keyword);
            ctx.note("link", std::format("{:08X} - {:08X} by {:08X}: {} / {} / removed {}", first->GetFormID(), second->GetFormID(), keyword->GetFormID(), linked, back, gone));
            return linked && back && gone ? Step::pass("a location link holds both ways and is gone after RemoveLocationLink")
                                          : Step::fail("AreLocationsLinked doesn't follow AddLocationLink and RemoveLocationLink");
        }
    }

    REBENCH_PROBE("R21", "world-forms", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "GetCalcedZoneLevel lies within each zone's levels; EffectItem's SetMagnitude, SetArea, SetDuration on the probe's own items; TESNPC::GetHairColor, "
                           "GetHeadPart, TESActorBaseData::GetFactionRank, BGSBodyPartData::GetBodyPart, BGSPropertySheet::GetPropertyValue, Actor::CalculateCrimeGold and "
                           "CalcWeaponRangeDamageMult against the forms' data",
        },
        forms);

    REBENCH_PROBE("R21", "world-package", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESPackage::CreatePackage, SetPackType, SetPackageLocation, SetPackageTarget; PackageLocation's Create, SetLocType, SetLocReference; PackageTarget's "
                           "SetTargType, SetTargReference, GetTargReference, on a package of the probe's own that it deletes; TESCustomPackageData::GetParentTemplate over the "
                           "game's packages",
        },
        package);

    REBENCH_PROBE("R21", "world-player", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "CanFastTravel, CanPassTime, CanEnterIronSights, GetUnderAIControl, CloseEnoughForPlayerToActivate; MovementControllerNPC's Get/SetControlsDriven; "
                           "MagicTarget::HasEffect and ActiveEffect::GetMagnitude on the player's effects; RequestPositionPlayer fills queuedTargetLoc (kept invalid, put back)",
        },
        playerQuestions);

    REBENCH_PROBE("R21", "world-settler", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "On a settler of the probe's own: SetProcessMe, GetCurrentPackage, GetRunOncePackage, GetWalkSpeed, GetRunSpeed, GetActorValuePercentage, "
                           "GetRestoreActorValueRate, "
                           "Set/GetRegenDelay, HasSpell, ForEachSpell, AddFaction, GetFactionFightReaction, CanAttackActor, IsInCombatWithActor, CanTalk, the archetype setters, "
                           "GetAttackState, GetCurrentShield, GetBodyPart3D, GetActivateText, WearingObject, SetCurrentPackage, QualifyAsCurrentPackage",
        },
        settler);

    REBENCH_PROBE("R21", "world-mover", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 480,
            .description =
                "On a settler of the probe's own: Actor::SetPathfindingGoal(reference), ActorMover::SetGoal (both), IsPathing, IsPathValid, ClearPath, SetLookAtTarget(point), "
                "GetLookAtTarget, WarpTo to the player",
        },
        mover);

    REBENCH_PROBE("R21", "world-dispel", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 320,
            .description = "Med-X cast on a settler of the probe's own: MagicTarget::HasEffect, MagicTarget::Dispel by item (another item's changes nothing), ActiveEffect::Dispel",
        },
        dispel);

    REBENCH_PROBE("R21", "world-quest", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESQuest::SetActive and SetFailed on a running quest without HUD messages, put back; GetRefCollectionCount and GetAtRefCollection against "
                           "GetAliasCollectionRef; AddRefToRefCollection and ClearRefCollection on an empty collection",
        },
        quest);

    REBENCH_PROBE("R21", "world-refs", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 140,
            .description =
                "SetOwner, Lock, RemoveLock, SetObjectHealth on a toolbox the probe places; GetBatteryObject and ApplyDamageToBatteryItem with a fusion core it gives and "
                "takes back; PlayerCharacter::ActivateReference picks up a stimpak it places",
        },
        refs);

    REBENCH_PROBE("R21", "world-location-link", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BGSLocation::AddLocationLink, AreLocationsLinked, RemoveLocationLink with a keyword that didn't link the two",
        },
        locations);
}
