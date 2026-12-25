// Slice audit: the library audit's fixes (ConsoleLog::Print on 1.10.984 and later, the alternate head-part map) and the
// relocations tagged "VR: tested" before the bench had a probe for them. Each check goes through something else: a
// member the call must change, RTTI, a tested binding, the game's own table.

#include <cmath>
#include <cstdarg>
#include <cstring>
#include <numbers>

#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        // WorkshopNPC, the game's settler: no faction of it fights the player
        constexpr std::uint32_t SETTLER = 0x20593;
        // the bobby pin, a misc item every runtime has
        constexpr std::uint32_t BOBBY_PIN = 0xA;
        constexpr std::uint32_t PLACING_FRAMES = 900;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no object" : "null";
        }

        Step outcome(const std::string& error)
        {
            return error.empty() ? Step::pass() : Step::fail(error);
        }

        /**
         * ConsoleLog::PrintLine with a printf format, through Print's va_list.
         */
        void printLine(RE::ConsoleLog& log, const char* format, ...)
        {
            std::va_list args;
            va_start(args, format);
            log.Print(format, args);
            va_end(args);
        }

        /**
         * Print formats on every runtime: the line, with its newline, is in the log's buffer.
         */
        std::string checkPrint(Context& ctx)
        {
            auto* log = RE::ConsoleLog::GetSingleton();
            if (!log) {
                return "no console log";
            }
            printLine(*log, "RE Bench audit %s %d", "print", 21);
            log->PrintLine("RE Bench audit %s", "line");
            const std::string_view buffer = log->buffer.c_str() ? log->buffer.c_str() : "";
            ctx.note("console buffer", std::format("{} bytes", buffer.size()));
            if (!buffer.contains("RE Bench audit print 21\n")) {
                return "Print's formatted line isn't in the log's buffer";
            }
            return buffer.contains("RE Bench audit line\n") ? "" : "PrintLine's formatted line isn't in the log's buffer";
        }

        /**
         * The game's tables and maps, each by what its entries must be: the head-part map's keys are TESNPCs and its
         * values head parts, the loose mods are misc items, the editor-ID map gives forms of that editor ID.
         */
        std::string checkTables(Context& ctx)
        {
            // The map's own fields, which hold even when it is empty: a capacity of 0 or a power of two with no more free
            // entries than that, and the chain's end mark pointing at the game's sentinel bytes, DE AD BE EF.
            {
                const auto* raw = reinterpret_cast<const std::byte*>(&RE::TESNPC::GetAlternateHeadPartListMap());
                const auto capacity = *reinterpret_cast<const std::uint32_t*>(raw + 0x08);
                const auto free = *reinterpret_cast<const std::uint32_t*>(raw + 0x0C);
                const auto* sentinel = *reinterpret_cast<const std::uint8_t* const*>(raw + 0x18);
                constexpr std::uint8_t DEADBEEF[]{ 0xDE, 0xAD, 0xBE, 0xEF };
                const bool marked = sentinel && std::memcmp(sentinel, DEADBEEF, sizeof(DEADBEEF)) == 0;
                ctx.note("alternate head-part map", std::format("capacity {}, free {}, sentinel {}", capacity, free, marked ? "DEADBEEF" : "not the sentinel"));
                if (!marked || free > capacity || (capacity & (capacity - 1)) != 0) {
                    return "the alternate head-part map's fields aren't a hash map's";
                }
            }
            std::uint32_t heads = 0;
            for (const auto& [npc, parts] : RE::TESNPC::GetAlternateHeadPartListMap()) {
                if (className(npc) != "TESNPC") {
                    return std::format("a head-part map key is {}", className(npc));
                }
                for (const auto* part : parts) {
                    if (className(part) != "BGSHeadPart") {
                        return std::format("a head-part map value is {}", className(part));
                    }
                }
                ++heads;
            }
            ctx.note("alternate head parts", std::to_string(heads));

            std::uint32_t loose = 0;
            for (const auto& [mod, misc] : RE::BGSMod::Attachment::GetAllLooseMods()) {
                if (className(mod) != "BGSMod::Attachment::Mod" || className(misc) != "TESObjectMISC") {
                    return std::format("a loose mod entry is {} to {}", className(mod), className(misc));
                }
                ++loose;
            }
            std::uint32_t associations = 0;
            for (const auto& [mod, keywords] : RE::BGSMod::Attachment::GetAllModAssociations()) {
                if (className(mod) != "BGSMod::Attachment::Mod" || !keywords) {
                    return std::format("a mod association entry is {}", className(mod));
                }
                ++associations;
            }
            ctx.note("loose mods", std::to_string(loose));
            ctx.note("mod associations", std::to_string(associations));
            if (!loose || !associations) {
                return "the game has no loose mods or no mod associations";
            }

            // The whole map. It keeps the key of a form made at run time (a reference, a cell) after the form is freed: that
            // pointer is freed, or by now another such form's, so an entry counts only where the form map has the pointer
            // under its form ID, and a reference or a run-time form (FF) under another key is such a leftover. A key may also
            // be an old editor ID that a plugin's override renamed (the map then has the form under its own one too), or the
            // form's class makes its editor ID up: those stay under 1%.
            std::uint32_t named = 0;
            std::uint32_t gone = 0;
            std::uint32_t leftovers = 0;
            std::uint32_t renamed = 0;
            std::uint32_t others = 0;
            {
                const auto [forms, lock] = RE::TESForm::GetAllFormsByEditorID();
                const RE::BSAutoReadLock locker(lock.get());
                if (!forms) {
                    return "no editor ID map";
                }
                for (const auto& [editorID, form] : *forms) {
                    if (!form) {
                        continue;
                    }
                    const auto formID = REL::guarded_read<std::uint32_t>(reinterpret_cast<std::uintptr_t>(form) + 0x14);
                    if (!formID || RE::TESForm::GetFormByID(*formID) != form) {
                        ++gone;
                        continue;
                    }
                    ++named;
                    const std::string_view own = form->GetFormEditorID() ? form->GetFormEditorID() : "";
                    if (own.empty() || _stricmp(own.data(), editorID.c_str()) == 0) {
                        continue;
                    }
                    if (form->IsReference() || form->GetFormID() >= 0xFF000000) {
                        if (leftovers++ == 0) {
                            ctx.note("first leftover key", std::format("{} for {:08X}, now {}", editorID.c_str(), form->GetFormID(), own));
                        }
                        continue;
                    }
                    const auto current = forms->find(RE::BSFixedString(own));
                    if (current == forms->end() || current->second != form) {
                        // a class whose GetFormEditorID makes a text (a story manager event node's "On Actor Attach")
                        if (others++ == 0) {
                            ctx.note("first other key", std::format("{} for {:08X}, whose GetFormEditorID says {}", editorID.c_str(), form->GetFormID(), own));
                        }
                        continue;
                    }
                    if (renamed++ == 0) {
                        ctx.note("first renamed key", std::format("{} for {:08X}, now {}", editorID.c_str(), form->GetFormID(), own));
                    }
                }
            }
            ctx.note("editor IDs checked",
                std::format("{}; {} keys of freed forms, {} of another run-time form now, {} old keys of a renamed form, {} other", named, gone, leftovers, renamed, others));
            if (named < 1000 || others * 100 > named) {
                return "the editor ID map has few live forms, or more than 1% of them under a key that isn't theirs";
            }

            const auto entryPoints = RE::BGSEntryPoint::GetEntryPoints();
            const auto counts = RE::BGSEntryPoint::GetResultCounts();
            for (const auto& entry : entryPoints) {
                if (!entry.name || entry.resultType >= counts.size()) {
                    return "an entry point row has no name or a result type past the counts";
                }
            }
            ctx.note("first entry point", entryPoints.front().name);
            if (counts[0] != 1) {
                return std::format("result type 0 takes {} results, not one float", counts[0]);
            }

            const auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* prefs = RE::INIPrefSettingCollection::GetSingleton();
            if (className(settings) != "GameSettingCollection" || className(prefs) != "INIPrefSettingCollection") {
                return std::format("the setting collections are {} and {}", className(settings), className(prefs));
            }
            const float frequency = RE::RadioManager::QCurrentPlayerFreq();
            ctx.note("radio frequency", std::format("{}", frequency));
            return std::isfinite(frequency) ? "" : "the radio frequency isn't a number";
        }

        /**
         * The player's flags and counters, each set and read back through its member or its other binding, then put
         * back: god mode, immortality, perk points, a perk, collision. RemovePerk takes the perk away on a later frame:
         * a_removed is the perk to watch.
         */
        std::string checkPlayer(Context& ctx, RE::BGSPerk*& a_removed)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const bool god = player.IsGodMode();
            RE::PlayerCharacter::SetGodMode(!god);
            const bool flipped = player.IsGodMode();
            RE::PlayerCharacter::SetGodMode(god);
            ctx.note("god mode", std::format("{} -> {} -> {}", god, flipped, player.IsGodMode()));
            if (flipped == god || player.IsGodMode() != god) {
                return "SetGodMode doesn't turn what IsGodMode reads";
            }
            const bool immortal = player.IsImmortal();
            RE::PlayerCharacter::SetImmortal(!immortal);
            const bool turned = player.IsImmortal();
            RE::PlayerCharacter::SetImmortal(immortal);
            if (turned == immortal || player.IsImmortal() != immortal) {
                return "SetImmortal doesn't turn what IsImmortal reads";
            }

            const auto points = player.perkCount;
            player.SetPerkCount(static_cast<std::uint8_t>(points + 1));
            const auto raised = player.perkCount;
            player.SetPerkCount(static_cast<std::uint8_t>(points));
            if (raised != points + 1 || player.perkCount != points) {
                return std::format("SetPerkCount sets perkCount to {}, not {}", raised, points + 1);
            }

            RE::BGSPerk* perk = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSPerk>()) {
                if (candidate && candidate->data.playable && !candidate->data.hidden && player.GetPerkRank(candidate) == 0) {
                    perk = candidate;
                    break;
                }
            }
            if (!perk) {
                return "no playable perk the player lacks";
            }
            player.AddPerk(perk);
            const auto added = player.GetPerkRank(perk);
            player.RemovePerk(perk);
            a_removed = perk;
            ctx.note("perk", std::format("{:08X} rank {} after AddPerk", perk->GetFormID(), added));
            if (added == 0) {
                return "AddPerk doesn't change GetPerkRank";
            }

            auto* tes = RE::TES::GetSingleton();
            const bool collision = RE::TES::IsCollisionDisabled();
            tes->ToggleCollision();
            const bool toggled = RE::TES::IsCollisionDisabled();
            tes->ToggleCollision();
            if (toggled == collision || RE::TES::IsCollisionDisabled() != collision) {
                return "ToggleCollision doesn't turn the collision flag";
            }

            if (player.IsJumping()) {
                return "the player stands, but IsJumping says otherwise";
            }
            if (player.GetBodyPartData() != (player.race ? player.race->bodyPartData : nullptr) && player.race && player.race->bodyPartData) {
                return "GetBodyPartData isn't the race's";
            }
            auto* values = RE::ActorValue::GetSingleton();
            const float health = player.GetActorValue(*values->health);
            player.ClearCachedActorValues(false);
            if (!common::fEqual(player.GetActorValue(*values->health), health)) {
                return "ClearCachedActorValues changed the health it should only compute again";
            }
            const float experience = player.GetActorValue(*values->experience);
            player.RewardExperience(5.0f, true, nullptr, nullptr);
            ctx.note("experience", std::format("{} -> {}", experience, player.GetActorValue(*values->experience)));
            if (!(player.GetActorValue(*values->experience) > experience)) {
                return "RewardExperience gave no experience";
            }
            RE::TESQuest* quest = nullptr;
            RE::QuestTargetArray* targets = nullptr;
            if (player.GetQuestTargetArray(quest, targets) && (className(quest) != "TESQuest" || !targets)) {
                return "GetQuestTargetArray answers true without a quest and its targets";
            }
            return "";
        }

        /**
         * The misc stats, a faction's flag and reaction, and the sky, each changed and read back, then put back.
         */
        std::string checkWorldState(Context& ctx)
        {
            const RE::BSFixedString stat("Locks Picked");
            std::int32_t before = 0;
            std::int32_t after = 0;
            const bool known = RE::MiscStatManager::QueryStat(stat, before);
            RE::MiscStatManager::ModVal(stat, 1, true);
            const bool read = RE::MiscStatManager::QueryStat(stat, after);
            RE::MiscStatManager::ModVal(stat, -1, true);
            ctx.note("locks picked", std::format("{} -> {}", before, after));
            if (!known || !read || after != before + 1) {
                return "ModVal doesn't add to the stat QueryStat reads";
            }

            auto& factions = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>();
            if (factions.size() < 2) {
                return "fewer than two factions";
            }
            auto* faction = factions[0];
            auto* other = factions[1];
            constexpr std::uint32_t FLAG = 1u << 1; // any one bit: it is set or cleared, then put back
            const auto flags = faction->data.flags;
            faction->SetFlag(FLAG, (flags & FLAG) == 0);
            const auto set = faction->data.flags;
            faction->SetFlag(FLAG, (flags & FLAG) != 0);
            if ((set ^ flags) != FLAG || faction->data.flags != flags) {
                return std::format("SetFlag turns {:X} into {:X}", flags, set);
            }
            auto reaction = [&]() -> std::optional<RE::FIGHT_REACTION> {
                for (const auto* item : faction->reactionList) {
                    if (item && item->form == other) {
                        return item->fightReaction;
                    }
                }
                return std::nullopt;
            };
            const auto original = reaction();
            faction->SetFactionFightReaction(other, RE::FIGHT_REACTION::kFriend);
            const auto now = reaction();
            faction->SetFactionFightReaction(other, original.value_or(RE::FIGHT_REACTION::kNeutral));
            RE::ProcessLists::GetSingleton()->ClearCachedFactionFightReactions();
            if (now != RE::FIGHT_REACTION::kFriend) {
                return "SetFactionFightReaction doesn't set the reaction in the faction's list";
            }

            auto* misc = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
            RE::BGSKeyword* keyword = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>()) {
                if (candidate && !misc->HasKeyword(candidate)) {
                    keyword = candidate;
                    break;
                }
            }
            if (!keyword) {
                return "no keyword the bobby pin lacks";
            }
            misc->AddKeyword(keyword);
            const bool has = misc->HasKeyword(keyword);
            misc->RemoveKeyword(keyword);
            if (!has || misc->HasKeyword(keyword)) {
                return "AddKeyword doesn't give the bobby pin the keyword";
            }

            std::uint32_t described = 0;
            for (auto* perk : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSPerk>()) {
                RE::BSStringT<char> text;
                perk->GetDescription(text, perk);
                described += text.length() > 0;
                if (described >= 10) {
                    break;
                }
            }
            if (described < 10) {
                return "TESDescription::GetDescription gives fewer than 10 perks a description";
            }

            auto* sky = RE::Sky::GetSingleton();
            auto& weathers = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESWeather>();
            if (sky && sky->currentWeather && weathers.size() > 1) {
                auto* current = sky->currentWeather;
                auto* next = weathers[0] == current ? weathers[1] : weathers[0];
                sky->ForceWeather(next, false);
                const bool forced = sky->currentWeather == next;
                sky->ForceWeather(current, false);
                sky->SetWeather(current, false, false);
                ctx.note("weather", std::format("{:08X} forced to {:08X}: {}", current->GetFormID(), next->GetFormID(), forced));
                if (!forced || sky->currentWeather != current) {
                    return "ForceWeather doesn't set the sky's weather";
                }
            } else {
                ctx.note("weather", "no sky weather here: ForceWeather and SetWeather not checked");
            }
            return "";
        }

        /**
         * The settler a probe placed, once its AI runs in full.
         */
        struct PlacedActor
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            RE::NiPointer<RE::TESObjectREFR> reference;
            RE::Actor* actor = nullptr;
            RE::ObjectRefHandle pin;
            std::uint32_t frames = 0;
            bool fought = false;
        };

        /**
         * Places the settler in front of the player on the first call, then waits for its 3D and process data.
         * Nothing while it waits; an error text, or an empty one once it is ready.
         */
        std::optional<std::string> findActor(Context& ctx, PlacedActor& placed)
        {
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                if (!base) {
                    return "there is no settler";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 250.0f;
                position.y += std::cos(player.data.angle.z) * 250.0f;
                placed.handle = game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the settler wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            placed.reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            placed.actor = placed.reference ? placed.reference->As<RE::Actor>() : nullptr;
            const auto* process = placed.actor ? placed.actor->currentProcess : nullptr;
            if (process && process->high && process->middleHigh && placed.actor->Get3D()) {
                return "";
            }
            if (++placed.waited > PLACING_FRAMES) {
                return std::format("no AI after {} frames", PLACING_FRAMES);
            }
            return std::nullopt;
        }

        /**
         * Deletes what the probe placed and answers with its outcome.
         */
        Step finish(Context& ctx, PlacedActor& placed, Step answer)
        {
            for (auto* handle : { &placed.handle, &placed.pin }) {
                if (const auto reference = *handle ? handle->get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        game::deleteReference(*reference);
                    });
                }
            }
            placed = {};
            return answer;
        }

        /**
         * What reads the settler: its level, body parts, factions against its record, light level, furniture, 3D owner,
         * and the setters of its flags, its link and its place.
         */
        std::string checkSettler(Context& ctx, RE::Actor& actor)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto level = actor.GetLevel();
            ctx.note("level", std::to_string(level));
            if (level <= 0) {
                return "GetLevel gives no level";
            }
            if (actor.race && actor.race->bodyPartData && actor.GetBodyPartData() != actor.race->bodyPartData) {
                return "GetBodyPartData isn't the race's";
            }
            auto* npc = actor.GetNPC();
            if (npc && !npc->factions.empty()) {
                const auto& first = npc->factions[0];
                const auto rank = actor.GetFactionRank(first.faction, false);
                ctx.note("faction rank", std::format("{:08X}: {} (record {})", first.faction->GetFormID(), rank, first.rank));
                if (rank != first.rank) {
                    return "GetFactionRank isn't the record's rank";
                }
            }
            const float light = actor.currentProcess->GetActorLightLevel();
            if (!std::isfinite(light) || light < 0.0f) {
                return std::format("GetActorLightLevel gives {}", light);
            }
            if (actor.currentProcess->GetOccupiedFurniture()) {
                return "the settler sits in furniture it never used";
            }
            if (RE::TESObjectREFR::FindReferenceFor3D(actor.Get3D()) != &actor) {
                return "FindReferenceFor3D doesn't find the settler by its 3D";
            }

            constexpr auto ANGRY = RE::Actor::BOOL_FLAGS::kAngryWithPlayer;
            actor.SetAngryAtPlayer(true);
            const bool angry = actor.boolFlags.all(ANGRY);
            actor.SetAngryAtPlayer(false);
            if (!angry || actor.boolFlags.all(ANGRY)) {
                return "SetAngryAtPlayer doesn't set kAngryWithPlayer";
            }

            actor.SetLinkedRef(&player, nullptr);
            const bool linked = actor.GetLinkedRef(nullptr) == &player;
            actor.SetLinkedRef(nullptr, nullptr);
            if (!linked || actor.GetLinkedRef(nullptr)) {
                return "SetLinkedRef doesn't link the settler to the player";
            }

            auto* values = RE::ActorValue::GetSingleton();
            const float carry = actor.GetActorValue(*values->carryWeight);
            actor.avStorage.RemoveBaseActorValue(*values->carryWeight);
            actor.ClearCachedActorValues(false);
            const float again = actor.GetActorValue(*values->carryWeight);
            ctx.note("carry weight", std::format("{} -> {}", carry, again));
            if (!common::fEqual(carry, again)) {
                return "a derived value isn't computed again the same after RemoveBaseActorValue";
            }

            auto* cell = actor.GetParentCell();
            auto target = player.GetHandle();
            const RE::NiPoint3 to{ player.data.location.x + 120.0f, player.data.location.y, player.data.location.z };
            actor.MoveTo(target, cell, cell ? nullptr : player.GetWorldSpace(), to, actor.data.angle);
            ctx.note("moved", std::format("{:.0f} {:.0f}", actor.data.location.x - to.x, actor.data.location.y - to.y));
            return "";
        }

        /**
         * Places the settler, reads it, then has it fight the player through each combat starter and stops it again.
         */
        Step checkSettlerSteps(Context& ctx, PlacedActor& placed)
        {
            const auto found = findActor(ctx, placed);
            if (!found) {
                return Step::next();
            }
            if (!found->empty()) {
                return finish(ctx, placed, Step::fail(*found));
            }
            auto& actor = *placed.actor;
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* lists = RE::ProcessLists::GetSingleton();
            ++placed.frames;
            if (placed.frames == 1) {
                if (const auto error = checkSettler(ctx, actor); !error.empty()) {
                    return finish(ctx, placed, Step::fail(error));
                }
                actor.StartCombat(&player);
                if (!actor.IsInActiveCombat()) {
                    return finish(ctx, placed, Step::fail("StartCombat doesn't start combat"));
                }
                lists->StopCombatAndAlarmOnActor(&actor, false);
                return Step::next();
            }
            if (placed.frames < 30) {
                return Step::next();
            }
            if (placed.frames == 30) {
                const auto& to = player.data.location;
                ctx.note("distance after MoveTo", std::format("{:.0f}", actor.data.location.GetDistance(to)));
                if (actor.data.location.GetDistance(to) > 400.0f) {
                    return finish(ctx, placed, Step::fail("MoveTo didn't bring the settler to the player"));
                }
                if (actor.IsInActiveCombat()) {
                    return finish(ctx, placed, Step::fail("StopCombatAndAlarmOnActor didn't end the combat"));
                }
                const bool entered = actor.currentProcess->EnterCombat(&actor, &player);
                placed.fought = entered && actor.IsInActiveCombat();
                ctx.note("EnterCombat gave", entered ? "true" : "false");
                lists->StopCombatAndAlarmOnActor(&actor, false);
                return placed.fought ? Step::next() : finish(ctx, placed, Step::fail("EnterCombat doesn't start combat"));
            }
            return finish(ctx, placed, Step::pass("the settler's getters agree with its record and 3D; its setters, MoveTo and the combat starters work"));
        }

        /**
         * A reference placed by the console's own function: its base and place, no map marker data, a pick that finds
         * the floor under it, and SetWantsDelete marking it.
         */
        std::string checkReference(Context& ctx, PlacedActor& placed)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* pin = RE::TESForm::GetFormByID<RE::TESObject>(BOBBY_PIN);
            auto position = player.data.location;
            position.z += 50.0f;
            RE::NiPoint3 angle{};
            placed.pin = RE::ScriptUtil::PlaceAtMeFunctionBase(&player, pin, 1, position, angle, 1.0f, false, false);
            const auto reference = placed.pin ? placed.pin.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return "PlaceAtMeFunctionBase placed nothing";
            }
            ctx.ownRef(reference->GetFormID());
            if (reference->GetObjectReference() != pin || reference->data.location.GetDistance(position) > 100.0f) {
                return "the placed reference isn't the bobby pin where it was asked";
            }
            if (reference->GetMapMarkerData()) {
                return "a bobby pin has map marker data";
            }

            auto* cell = player.GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!world) {
                return "no Havok world";
            }
            cell->CellRefLockEnter();
            cell->CellRefLockLeave();
            RE::bhkPickData pick;
            const RE::NiPoint3 from{ player.data.location.x, player.data.location.y, player.data.location.z + 100.0f };
            const RE::NiPoint3 to{ from.x, from.y, from.z - 1000.0f };
            pick.SetStartEnd(from, to);
            pick.collisionFilter.filter = RE::CollisionLayers::ITEM_PICK_FILTER;
            const bool hit = world->PickObject(pick);
            const bool has = pick.HasHit();
            const float fraction = pick.GetHitFraction();
            auto* object = pick.GetNiAVObject();
            ctx.note("pick", std::format("{} {} {:.3f} {}", hit, has, fraction, className(object)));
            if (!hit || !has || !(fraction > 0.0f && fraction < 1.0f)) {
                return "a ray down from the player finds no floor";
            }

            auto* havok = RE::hknpBSWorld::FromBhkWorld(world);
            const auto motionsBefore = havok->motionManager.numAllocatedMotions;
            const auto motion = [&] {
                const RE::hknpBSWorld::WriteLock lock{ *havok };
                return havok->AllocateMotion();
            }();
            ctx.note("motion", std::format("{} ({} -> {} allocated)", motion, motionsBefore, havok->motionManager.numAllocatedMotions));
            if (motion == 0 || motion >= static_cast<std::uint32_t>(havok->motionManager.motions.size()) || havok->motionManager.numAllocatedMotions != motionsBefore + 1) {
                return "AllocateMotion gives no new motion";
            }

            // the game sets bit 1 of the in-game flags (1.10.163 761346 calls 904482 with 1), not the record's deleted flag
            reference->SetWantsDelete(true);
            if ((reference->inGameFormFlags & 1) == 0) {
                return "SetWantsDelete doesn't set the reference's wants-delete flag";
            }
            return "";
        }

        struct QuestState
        {
            RE::TESQuest* quest = nullptr;
            std::uint32_t frames = 0;
        };

        /**
         * A quest the probe may start and stop: not running, not run once, no aliases or scenes, with stages.
         */
        RE::TESQuest* spareQuest()
        {
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (quest && !quest->HasFlag(RE::QuestFlag::kEnabled) && !quest->HasFlag(RE::QuestFlag::kRunOnce) && !quest->HasFlag(RE::QuestFlag::kStartsEnabled) &&
                    quest->aliases.empty() && quest->scenes.empty() && !quest->stages.empty() && quest->eventID == static_cast<std::uint32_t>(-1)) {
                    return quest;
                }
            }
            return nullptr;
        }

        /**
         * The getters on running quests against their own arrays and flags, then a spare quest started, its objective
         * shown, its flags set and cleared, shut down and reset.
         */
        Step checkQuests(Context& ctx, QuestState& state)
        {
            if (ctx.step() == 0) {
                std::uint32_t running = 0;
                std::uint32_t texts = 0;
                std::uint32_t aliased = 0;
                for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                    if (!quest || !quest->HasFlag(RE::QuestFlag::kEnabled)) {
                        continue;
                    }
                    ++running;
                    for (std::uint32_t i = 0; i < quest->objectives.size(); ++i) {
                        if (quest->GetObjective(quest->objectives[i]->index) != quest->objectives[i]) {
                            return Step::fail("GetObjective doesn't give the quest's objective of that index");
                        }
                    }
                    for (const auto* stage : quest->stages) {
                        if (quest->IsStageDone(stage->data.index) != stage->IsDone()) {
                            return Step::fail(std::format("IsStageDone disagrees with stage {} of {:08X}", stage->data.index, quest->GetFormID()));
                        }
                        RE::BSStringT<char> text;
                        quest->GetJournalTextForStageItem(text, stage->data.index, 0);
                        texts += text.length() > 0;
                    }
                    for (const auto* alias : quest->aliases) {
                        RE::BSPointerHandle<RE::TESObjectREFR> handle;
                        quest->GetAliasedRef(&handle, alias->aliasID);
                        aliased += static_cast<bool>(handle);
                    }
                    bool started = false;
                    if (quest->eventID == static_cast<std::uint32_t>(-1) && !quest->EnsureQuestStarted(started, true)) {
                        return Step::fail("EnsureQuestStarted answers false for a running quest");
                    }
                }
                ctx.note("running quests", std::format("{}, {} journal texts, {} filled aliases", running, texts, aliased));
                if (!running) {
                    return Step::fail("no quest runs");
                }
                state.quest = spareQuest();
                if (!state.quest) {
                    return Step::fail("no spare quest to start");
                }
                ctx.note("spare quest", std::format("{:08X}", state.quest->GetFormID()));
                RE::BGSStoryTeller::GetSingleton()->BeginStartUpQuest(state.quest);
                return Step::next();
            }
            auto& quest = *state.quest;
            ++state.frames;
            if (ctx.step() == 1) {
                if (!quest.HasFlag(RE::QuestFlag::kEnabled)) {
                    return state.frames < 60 ? Step::next() : Step::fail("BeginStartUpQuest didn't start the quest");
                }
                if (!quest.objectives.empty()) {
                    auto* objective = quest.objectives[0];
                    objective->SetState(RE::QUEST_OBJECTIVE_STATE::kDisplayed);
                    if (objective->state != static_cast<std::int8_t>(RE::QUEST_OBJECTIVE_STATE::kDisplayed)) {
                        return Step::fail("SetState doesn't set the objective's state");
                    }
                }
                RE::BSStringT<char> text;
                text.Set("RE Bench audit", 64);
                RE::BGSQuestInstanceText::ParseString(&text, &quest, quest.currentInstanceID);
                if (std::string_view(text.c_str()) != "RE Bench audit") {
                    return Step::fail("ParseString changed a text without tokens");
                }
                quest.SetCompleted(true);
                const bool completed = quest.HasFlag(RE::QuestFlag::kCompleted);
                quest.SetCompleted(false);
                if (!completed || quest.HasFlag(RE::QuestFlag::kCompleted)) {
                    return Step::fail("SetCompleted doesn't set kCompleted");
                }
                RE::BGSStoryTeller::GetSingleton()->BeginShutDownQuest(&quest);
                state.frames = 0;
                return Step::next();
            }
            if (quest.HasFlag(RE::QuestFlag::kEnabled)) {
                return state.frames < 120 ? Step::next() : Step::fail("BeginShutDownQuest didn't stop the quest");
            }
            quest.SetEnabled(true);
            const bool enabled = quest.HasFlag(RE::QuestFlag::kEnabled);
            quest.SetEnabled(false);
            quest.ResetQuest();
            for (const auto* stage : quest.stages) {
                if (stage->IsDone()) {
                    return Step::fail("ResetQuest left a stage done");
                }
            }
            return enabled && !quest.HasFlag(RE::QuestFlag::kEnabled) ? Step::pass("the getters agree with the quests' arrays; a spare quest starts, shows, shuts down and resets")
                                                                      : Step::fail("SetEnabled doesn't set kEnabled");
        }

#ifdef ENABLE_FALLOUT_VR
        /**
         * VR's world data: the yaw set is the yaw read; the primary view caster is one.
         */
        std::string checkVR(Context& ctx)
        {
            if (!REL::Module::IsVR()) {
                return "";
            }
            auto* world = RE::VRWorldData::GetSingleton();
            if (!world) {
                return "no VR world data";
            }
            const float yaw = world->GetYaw();
            world->SetYaw(yaw + 0.25f);
            const float turned = world->GetYaw();
            world->SetYaw(yaw);
            ctx.note("yaw", std::format("{:.3f} -> {:.3f}", yaw, turned));
            if (std::fabs(std::remainder(turned - yaw - 0.25f, 2.0f * std::numbers::pi_v<float>)) > 1e-3f) {
                return "SetYaw doesn't set what GetYaw reads";
            }
            const auto* caster = RE::ViewCasterPrimaryWand::GetSingleton();
            if (className(caster) != "ViewCasterPrimaryWand") {
                return std::format("the primary view caster is {}", className(caster));
            }
            return RE::VRRenderCamera::detail::Globals() ? "" : "no render camera globals";
        }
#else
        std::string checkVR(Context&)
        {
            return "";
        }
#endif
    }

    REBENCH_PROBE("audit", "console-print", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "ConsoleLog::Print and PrintLine format on every runtime (1.10.984 and later through AddString)",
        },
        [](Context& ctx) {
            return outcome(checkPrint(ctx));
        });

    REBENCH_PROBE("audit", "tables", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the alternate head-part map, the loose mod and mod association maps, the editor-ID map, the entry points, the setting singletons, the radio frequency",
        },
        [](Context& ctx) {
            return outcome(checkTables(ctx));
        });

    REBENCH_PROBE("audit", "player-state", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "god mode, immortality, perk points, a perk, collision, experience, cached values and the quest targets, set and read back",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                RE::BGSPerk* perk = nullptr;
                std::uint32_t waited = 0;
            };
            auto& state = ctx.state<State>();
            if (ctx.step() == 0) {
                const auto error = checkPlayer(ctx, state.perk);
                return error.empty() ? Step::next() : Step::fail(error);
            }
            if (RE::PlayerCharacter::GetSingleton()->GetPerkRank(state.perk) == 0) {
                ctx.note("perk removed after", std::format("{} frames", state.waited + 1));
                return Step::pass();
            }
            return ++state.waited < 60 ? Step::next() : Step::fail("RemovePerk didn't take the perk away within 60 frames");
        });

    REBENCH_PROBE("audit", "world-state", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "a misc stat, a faction's flag and fight reaction, a keyword on the bobby pin, perk descriptions and the sky's weather, set and read back",
        },
        [](Context& ctx) {
            return outcome(checkWorldState(ctx));
        });

    REBENCH_PROBE("audit", "settler", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "a settler of the probe's own: its getters against its record and 3D, its flag, link and value setters, MoveTo, StartCombat, EnterCombat and "
                           "StopCombatAndAlarmOnActor",
        },
        [](Context& ctx) {
            return checkSettlerSteps(ctx, ctx.state<PlacedActor>());
        });

    REBENCH_PROBE("audit", "reference", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "PlaceAtMeFunctionBase, GetMapMarkerData, the cell's reference lock, a pick down to the floor, AllocateMotion, SetWantsDelete",
        },
        [](Context& ctx) {
            auto& placed = ctx.state<PlacedActor>();
            return finish(ctx, placed, outcome(checkReference(ctx, placed)));
        });

    REBENCH_PROBE("audit", "quests", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "the quest getters against their arrays and flags; a spare quest started, shown, completed, shut down and reset by the story teller",
        },
        [](Context& ctx) {
            return checkQuests(ctx, ctx.state<QuestState>());
        });

    REBENCH_PROBE("audit", "vr-world", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "VR only: VRWorldData's yaw set and read back, the primary view caster, the render camera's globals",
        },
        [](Context& ctx) {
            return outcome(checkVR(ctx));
        });
}
