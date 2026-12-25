// Round 23 (r23), world: forms, tints, locations, inventories, references, the AI process, power armor and queued tasks. Each
// is judged by the data it answers from, by a tested binding, or by the change it makes to what the probe made itself.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <string>
#include <vector>

#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r23_world
{
    namespace
    {
        using namespace d_common;
        using Why = std::optional<std::string>;

        constexpr RE::TESFormID STIMPAK = 0x23736;
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID CONTAINER = 0x1930B;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        template <class T>
        const auto& formsOf()
        {
            return RE::TESDataHandler::GetSingleton()->GetFormArray<T>();
        }

        std::uint32_t countOf(RE::TESObjectREFR& a_reference)
        {
            std::uint32_t count = 0;
            for (const auto& stack : f4cf::game::getInventoryStacks(a_reference)) {
                count += stack.count;
            }
            return count;
        }

        /**
         * Runs the checks in order and stops at the first that fails.
         */
        Why firstWhy(const std::vector<std::function<Why()>>& a_checks)
        {
            for (const auto& check : a_checks) {
                if (auto why = check()) {
                    return why;
                }
            }
            return std::nullopt;
        }

        // =========================================================================================================
        // form data

        Why valuePairs()
        {
            namespace Pairs = RE::BGSTypedFormValuePair;
            auto* first = formsOf<RE::ActorValueInfo>()[0];
            auto* second = formsOf<RE::ActorValueInfo>()[1];
            RE::BSTArray<RE::BSTTuple<RE::TESForm*, Pairs::SharedVal>>* values = nullptr;
            if (Pairs::GetFormValue(values, first).i != 0 || Pairs::FindIndexForForm(first, values) != -1) {
                return "a missing list has a value";
            }
            Pairs::SetFormValue(values, first, 7);
            Pairs::SetFormValueFloat(values, second, 2.5f);
            Pairs::SetFormValue(values, first, 9);
            const bool made = values && values->size() == 2 && values->at(0).first == first;
            const bool read = made && Pairs::GetFormValue(values, first).i == 9 && Pairs::GetFormValue(values, second).f == 2.5f && Pairs::FindIndexForForm(second, values) == 1;
            Pairs::RemoveForm(values, first);
            const bool removed = values && values->size() == 1 && Pairs::FindIndexForForm(first, values) == -1;
            Pairs::RemoveForm(values, second);
            const bool gone = values == nullptr;
            Pairs::SetFormValue(values, first, 1);
            Pairs::Clear(values);
            return made && read && removed && gone && !values
                       ? std::nullopt
                       : Why(std::format("value list: made {}, read {}, removed {}, last one out {}, cleared {}", made, read, removed, gone, !values));
        }

        Why spellList()
        {
            // a TESSpellList's own functions read its spellData alone, so the list needs no vtable
            alignas(RE::TESSpellList) std::array<std::byte, sizeof(RE::TESSpellList)> room{};
            auto& list = *reinterpret_cast<RE::TESSpellList*>(room.data());
            std::vector<RE::SpellItem*> spells;
            for (auto* spell : formsOf<RE::SpellItem>()) {
                if (spell && spells.size() < 3) {
                    spells.push_back(spell);
                }
            }
            if (spells.size() < 3) {
                return "fewer than three spells";
            }
            for (auto* spell : spells) {
                list.AddSpell(spell);
            }
            const auto* data = list.spellData;
            const bool added = data && data->numSpells == 3;
            list.RemoveSpell(static_cast<RE::TESForm*>(spells[0]), true);
            const bool kept = added && data->numSpells == 2 && data->spells[0] == spells[1] && data->spells[1] == spells[2];
            list.RemoveSpell(spells[1], false);
            const bool swapped = kept && data->numSpells == 1 && data->spells[0] == spells[2];
            if (data) {
                RE::free(data->spells);
                RE::free(list.spellData);
            }
            return added && kept && swapped ? std::nullopt : Why(std::format("spell list: added {}, order kept {}, last put in its place {}", added, kept, swapped));
        }

        Why attachParents()
        {
            // the group numbers are kept by the array's address: one of the probe's own touches no weapon's
            alignas(RE::BGSAttachParentArray) std::array<std::byte, sizeof(RE::BGSAttachParentArray)> room{};
            auto& array = *reinterpret_cast<RE::BGSAttachParentArray*>(room.data());
            auto* keyword = formsOf<RE::BGSKeyword>()[0];
            auto* other = formsOf<RE::BGSKeyword>()[1];
            const auto before = array.GetParentGroupNumber(keyword);
            array.SetParentGroupNumber(keyword, 5);
            const auto set = array.GetParentGroupNumber(keyword);
            const auto none = array.GetParentGroupNumber(other);
            array.ClearAllParentGroups();
            const auto after = array.GetParentGroupNumber(keyword);
            return before == 0 && set == 5 && none == 0 && after == 0 ? std::nullopt
                                                                      : Why(std::format("parent groups: {} before, {} set, {} of another, {} cleared", before, set, none, after));
        }

        Why effectCost(Context& ctx)
        {
            for (auto* setting : formsOf<RE::EffectSetting>()) {
                if (!setting || setting->data.baseCost <= 0.0f || setting->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kNoMagnitude)) {
                    continue;
                }
                auto* item = RE::EffectItem::Create(setting, 10.0f, 10, 0);
                if (!item) {
                    return "EffectItem::Create gave none";
                }
                const float ten = item->rawCost;
                item->data.magnitude = 40.0f;
                item->RecalculateRawCost();
                const float forty = item->rawCost;
                item->data.magnitude = 10.0f;
                item->RecalculateRawCost();
                const float again = item->rawCost;
                RE::EffectItem::Destroy(item);
                ctx.note("raw cost at 10 / 40 / 10", std::format("{:08X}: {} / {} / {}", setting->GetFormID(), ten, forty, again));
                return forty > ten && std::abs(again - ten) <= ten * 0.001f ? std::nullopt : Why("RecalculateRawCost doesn't follow the magnitude");
            }
            return "no effect with a cost and a magnitude";
        }

        Why names(Context& ctx)
        {
            std::uint32_t abbreviations = 0;
            std::string shown;
            for (auto* value : formsOf<RE::ActorValueInfo>()) {
                const char* text = value ? value->QAbbreviation() : "";
                if (value && value->GetAbbreviation().c_str() && std::string_view(value->GetAbbreviation().c_str()) != std::string_view(text ? text : "")) {
                    return std::format("QAbbreviation gives {:08X} another short name than its record", value->GetFormID());
                }
                if (text && *text) {
                    ++abbreviations;
                    if (shown.empty()) {
                        shown = std::format("{:08X} {}", value->GetFormID(), text);
                    }
                }
            }
            std::uint32_t switches = 0;
            for (auto* form : formsOf<RE::TESObjectACTI>()) {
                switches += form && RE::TESObjectACTI::IsSwitch(form);
            }
            ctx.note("actor values with a short name / switches", std::format("{} ({}) / {}", abbreviations, shown, switches));
            if (RE::TESObjectACTI::IsSwitch(player().GetNPC())) {
                return "IsSwitch holds for an NPC";
            }
            return switches && switches < formsOf<RE::TESObjectACTI>().size() ? std::nullopt : Why("IsSwitch holds for no activator, or for all");
        }

        Why cells(Context& ctx)
        {
            std::uint32_t interiors = 0;
            std::uint32_t closed = 0;
            for (auto* cell : RE::TESDataHandler::GetSingleton()->interiorCells) {
                if (cell) {
                    ++interiors;
                    closed += cell->CantTravelFrom();
                    // the record's flag 4 lets one travel from an interior
                    if (cell->CantTravelFrom() != ((cell->cellFlags.underlying() & 4) == 0)) {
                        return std::format("CantTravelFrom isn't what interior {:08X}'s record says", cell->GetFormID());
                    }
                }
            }
            auto* cell = player().GetParentCell();
            const float north = cell ? cell->GetNorthRotation() : 0.0f;
            ctx.note("interiors one can't fast travel from / north here", std::format("{} of {} / {}", closed, interiors, north));
            const bool outdoors = RE::AIFormulas::GetInDetectionExterior(&player());
            ctx.note("the player is outdoors for detection", std::format("{}", outdoors));
            if (cell && cell->IsInterior() && outdoors) {
                return "GetInDetectionExterior holds in an interior";
            }
            return closed && closed <= interiors && std::abs(north) < 7.0f ? std::nullopt : Why("no interior is closed for fast travel, or north is no angle");
        }

        Why linkedLocations(Context& ctx)
        {
            RE::BGSLocation* first = nullptr;
            RE::BGSLocation* second = nullptr;
            for (auto* location : formsOf<RE::BGSLocation>()) {
                if (location && !second) {
                    (first ? second : first) = location;
                }
            }
            RE::BGSKeyword* keyword = nullptr;
            RE::BSTArray<RE::BSTTuple<std::uint32_t, std::uint32_t>> links;
            for (auto* candidate : formsOf<RE::BGSKeyword>()) {
                if (candidate && second) {
                    RE::BGSLocation::GetLinkedLocations(*candidate, links);
                    if (links.empty()) {
                        keyword = candidate;
                        break;
                    }
                }
            }
            if (!keyword) {
                return "no keyword without location links";
            }
            RE::BGSLocation::AddLocationLink(*first, *second, *keyword);
            RE::BGSLocation::GetLinkedLocations(*keyword, links);
            RE::BSScrapArray<RE::BGSLocation*> collected;
            RE::BGSLocation::CollectLinkedLocations(*first, *keyword, collected);
            bool paired = false;
            for (const auto& [from, to] : links) {
                paired |= (from == first->GetFormID() && to == second->GetFormID()) || (from == second->GetFormID() && to == first->GetFormID());
            }
            const bool reached = std::ranges::find(collected, second) != collected.end();
            RE::BGSLocation::RemoveLocationLink(*first, *second, *keyword);
            const auto pairs = links.size();
            RE::BGSLocation::GetLinkedLocations(*keyword, links);
            ctx.note("location links", std::format("{} pairs, {} collected, {} pairs after the removal", pairs, collected.size(), links.size()));
            return paired && reached && links.empty() ? std::nullopt : Why(std::format("location links: pair {}, collected {}", paired, reached));
        }

        Why tints(Context& ctx)
        {
            namespace Tint = RE::BGSCharacterTint;
            using Slot = Tint::EntrySlot;
            if (Tint::GetEntryType(Slot::kForeheadMask) != Tint::kMask || Tint::GetEntryType(Slot::kNeckMask) != Tint::kMask ||
                Tint::GetEntryType(Slot::kLipColor) != Tint::kPalette || Tint::GetEntryType(Slot::kDirt) != Tint::kPalette || Tint::GetEntryType(Slot::kScars) != Tint::kTexture ||
                Tint::GetEntryType(Slot::kBeard) != Tint::kTexture) {
                return "GetEntryType doesn't split the slots at kLipColor and kScars";
            }
            auto* npc = player().GetNPC();
            auto* groups = npc->GetTintingTemplate();
            if (!groups) {
                return "the player's race has no tint template";
            }
            std::uint32_t found = 0;
            for (std::int32_t slot = 0; slot <= std::to_underlying(Slot::kBeard); ++slot) {
                const Tint::Template::Entry* want = nullptr;
                for (const auto* group : groups->groups) {
                    for (const auto* entry : group->entries) {
                        if (!want && entry->slot.underlying() == slot) {
                            want = entry;
                        }
                    }
                }
                if (groups->GetFirstEntryForSlot(static_cast<Slot>(slot)) != want) {
                    return std::format("GetFirstEntryForSlot({}) isn't the first entry of that slot", slot);
                }
                found += want != nullptr;
            }
            std::uint32_t own = 0;
            if (npc->tintingData) {
                for (auto* entry : npc->tintingData->entriesA) {
                    if (entry && npc->tintingData->GetEntryByID(entry->idLink)) {
                        ++own;
                    }
                }
                if (npc->tintingData->GetEntryByID(0xFFFE)) {
                    return "GetEntryByID finds an ID no entry has";
                }
                if (own != npc->tintingData->entriesA.size()) {
                    return std::format("GetEntryByID finds {} of {} entries", own, npc->tintingData->entriesA.size());
                }
            }
            ctx.note("slots with a template entry / the player's own entries", std::format("{} / {}", found, own));
            return std::nullopt;
        }

        Why objectMods(Context& ctx)
        {
            // a mod fits the items that have its attach point: over the player's weapons and armor some fit and most don't
            std::uint32_t fits = 0;
            std::uint32_t tried = 0;
            if (!player().inventoryList) {
                return "the player has no inventory list";
            }
            const RE::BSAutoReadLock lock(player().inventoryList->rwLock);
            for (const auto& item : player().inventoryList->data) {
                auto* extra = item.stackData ? item.stackData->extra.get() : nullptr;
                if (!extra || !item.object || (!item.object->Is(RE::ENUM_FORM_ID::kWEAP) && !item.object->Is(RE::ENUM_FORM_ID::kARMO))) {
                    continue;
                }
                for (auto* mod : formsOf<RE::BGSMod::Attachment::Mod>()) {
                    if (mod) {
                        const bool can = mod->CanBeUsedOnForm(item.object, *extra);
                        if (can && mod->targetFormType.get() != RE::ENUM_FORM_ID::kNONE && mod->targetFormType.get() != item.object->GetFormType()) {
                            return std::format("mod {:08X} fits a form of another type", mod->GetFormID());
                        }
                        fits += can;
                        ++tried;
                    }
                }
                if (extra->CompareListForUI(*extra)) {
                    return "CompareListForUI tells an item from itself";
                }
                // a name of its own shows an item apart
                RE::BSTSmartPointer<RE::ExtraDataList> named{ new RE::ExtraDataList() };
                RE::BSTSmartPointer<RE::ExtraDataList> plain{ new RE::ExtraDataList() };
                named->SetOverrideName("REBench");
                if (!named->CompareListForUI(*plain) || plain->CompareListForUI(*plain)) {
                    return "CompareListForUI doesn't tell a named item from one without a name";
                }
                break;
            }
            ctx.note("mods that fit an item of the player's", std::format("{} of {}", fits, tried));
            return tried == 0 || fits < tried ? std::nullopt : Why("every mod fits");
        }

        Why paths(Context& ctx)
        {
            auto* pathing = RE::Pathing::GetSingleton();
            if (!pathing) {
                return "Pathing has no singleton";
            }
            auto& self = player();
            auto location = pathing->MakePathingLocation(&self);
            const auto apart = location.location - self.data.location;
            if (std::abs(apart.x) + std::abs(apart.y) + std::abs(apart.z) > 0.01f || !location.cell) {
                return "MakePathingLocation isn't the player's place with a cell";
            }
            const bool fresh = location.navMesh == nullptr;
            const bool resolved = location.ResolveNavMeshInfo();
            auto valid = location;
            const bool room = resolved && RE::CombatUtilities::FindValidNavmeshLocation(location, self.GetRadius(), self.GetTraversalFlags(), valid);
            const auto moved = valid.location - location.location;
            ctx.note("navmesh here / room for the player / that far",
                std::format("{} (cell {}) / {} / {:.0f}", resolved, className(location.cell.get()), room, std::hypot(moved.x, moved.y)));
            return fresh ? std::nullopt : Why("MakePathingLocation has a navmesh before it is looked up");
        }

        Why singletons(Context& ctx)
        {
            const auto movies = className(RE::MoviePlayer::GetSingleton());
            if (movies != "BGSMoviePlayer") {
                return "MoviePlayer::GetSingleton is a " + movies;
            }
            auto* saves = RE::BGSSaveLoadGame::GetSingleton();
            ctx.note("the player / the first game setting's form has changes to save",
                std::format("{} / {}", saves->GetChange(&player(), 0xFFFFFFFF), saves->GetChange(formsOf<RE::BGSKeyword>()[0], 0xFFFFFFFF)));
            return saves->GetChange(formsOf<RE::BGSKeyword>()[0], 0xFFFFFFFF) ? Why("a keyword has changes to save") : std::nullopt;
        }

        Step data(Context& ctx)
        {
            const auto why = firstWhy({
                [&] {
                    return valuePairs();
                },
                [&] {
                    return spellList();
                },
                [&] {
                    return attachParents();
                },
                [&] {
                    return effectCost(ctx);
                },
                [&] {
                    return names(ctx);
                },
                [&] {
                    return cells(ctx);
                },
                [&] {
                    return tints(ctx);
                },
                [&] {
                    return objectMods(ctx);
                },
                [&] {
                    return paths(ctx);
                },
                [&] {
                    return singletons(ctx);
                },
                [&] {
                    return linkedLocations(ctx);
                },
            });
            return why ? Step::fail(*why) : Step::pass("the form helpers answer as the data has it");
        }

        // =========================================================================================================
        // a settler of the probe's own

        Why process(Context& ctx, RE::Actor& a_actor)
        {
            auto& own = *a_actor.currentProcess;
            const auto& data = *own.middleHigh;
            if (a_actor.GetProcessLevel() != own.processLevel) {
                return std::format("GetProcessLevel {} where the process has {}", a_actor.GetProcessLevel(), static_cast<int>(own.processLevel));
            }
            if (own.GetDesiredSpeed() != data.desiredSpeed && std::abs(own.GetDesiredSpeed() - data.desiredSpeed) > 0.001f) {
                return "GetDesiredSpeed isn't desiredSpeed";
            }
            if (own.IsInstantInteractionInProgress() != data.queuedInstantInteractionAnimation || own.CurrentlyLoadingWeaponSet() != !data.requestedWeaponSubGraphID.empty()) {
                return "IsInstantInteractionInProgress or CurrentlyLoadingWeaponSet isn't the member's";
            }
            const auto flags = own.GetAll3DUpdateFlags();
            if (flags != data.update3DModel) {
                return "GetAll3DUpdateFlags isn't update3DModel";
            }
            if (flags == 0) {
                constexpr auto FLAG = static_cast<RE::RESET_3D_FLAGS>(1 << 6);
                own.Set3DUpdateFlag(FLAG);
                const bool set = (own.GetAll3DUpdateFlags() & (1 << 6)) != 0;
                own.Clear3DUpdateFlag(FLAG);
                const bool cleared = own.GetAll3DUpdateFlags() == 0;
                own.Set3DUpdateFlag(FLAG);
                own.ClearAll3DUpdateFlags();
                if (!set || !cleared || own.GetAll3DUpdateFlags() != 0) {
                    return "Clear3DUpdateFlag or ClearAll3DUpdateFlags leaves a flag";
                }
            }
            ctx.note("level / 3D flags / breath / equip queued / mobile",
                std::format("{} / {:#x} / {} / {} / {}", a_actor.GetProcessLevel(), flags, own.GetBreathTimer(), own.IsItemEquipQueued(), a_actor.IsMobile()));
            const bool changed = own.SetCurrentPackageFromSchedule(&a_actor);
            auto* package = a_actor.GetCurrentPackage();
            if (package) {
                const auto procedure = package->procedureType.get();
                package->CalculateProcedureType(&a_actor);
                if (package->procedureType.get() != procedure) {
                    return "CalculateProcedureType gives the package another procedure than the game gave it";
                }
            }
            ctx.note("package from the schedule", std::format("{:08X}, changed {}", package ? package->GetFormID() : 0, changed));
            ctx.note("3D update that was put off", std::format("{}", a_actor.UpdateQueuedScenegraph()));
            if (a_actor.UpdateQueuedScenegraph()) {
                return "UpdateQueuedScenegraph has the same update to do twice";
            }
            a_actor.SetAllowWarpOnFailureInDialogue(true);
            RE::ProcessLists::GetSingleton()->AddActorToTempChangeList(&a_actor);
            RE::ProcessLists::GetSingleton()->QueueLowMovementMessage(a_actor);
            if (player().GetCanTravelToDestByFlyingMount(a_actor.GetHandle())) {
                return "GetCanTravelToDestByFlyingMount holds for a player on foot";
            }
            own.RemoveHeadTrackTarget(&a_actor, &player());
            own.ClearKnockState(a_actor, false);
            return a_actor.IsPassengerOnMount() ? Why("IsPassengerOnMount holds on foot") : std::nullopt;
        }

        Why body(Context& ctx, RE::Actor& a_actor)
        {
            const auto* race = a_actor.GetNPC()->GetFormRace();
            if (a_actor.GetShieldObject() != race->data.shieldObject.underlying() || a_actor.GetBodyObject() != race->data.bodyObject.underlying()) {
                return "GetShieldObject or GetBodyObject isn't the race's";
            }
            auto* cell = a_actor.GetParentCell();
            if (a_actor.IsCellAttached() != RE::TES::GetSingleton()->IsCellLoaded(cell, true)) {
                return "IsCellAttached isn't TES::IsCellLoaded";
            }
            if (a_actor.GetEnableStateParent() || a_actor.GetNeverFades() || a_actor.GetFade(0.25f) != a_actor.GetFade(0.25f) ||
                std::abs(a_actor.GetFade(0.25f) - 0.25f) > 0.0001f) {
                return "a settler has an enable parent, never fades or has a light's fade";
            }
            auto* frame = RE::PowerArmor::GetPowerArmorArmorObject(a_actor, true);
            ctx.note("shield / body slot, frame armor", std::format("{} / {}, {:08X}", a_actor.GetShieldObject(), a_actor.GetBodyObject(), frame ? frame->GetFormID() : 0));
            return frame && frame->GetFormType() != RE::ENUM_FORM_ID::kARMO ? Why("GetPowerArmorArmorObject gives no armor") : std::nullopt;
        }

        Why inventory(Context& ctx, RE::Actor& a_actor)
        {
            // the count by keyword against a count over the stacks
            RE::BGSKeyword* keyword = nullptr;
            std::uint32_t want = 0;
            std::uint32_t all = 0;
            for (const auto& stack : f4cf::game::getInventoryStacks(a_actor)) {
                all += stack.count;
                const auto* holder = stack.object->As<RE::BGSKeywordForm>();
                if (!holder || holder->numKeywords == 0) {
                    continue;
                }
                if (!keyword) {
                    keyword = holder->keywords[0];
                }
                want += holder->HasKeyword(keyword) ? stack.count : 0;
            }
            RE::BSScrapArray<RE::TESForm*> items;
            const auto everything = a_actor.GetKeywordItemCount(nullptr, RE::ENUM_FORM_ID::kNONE, false, nullptr);
            const auto got = keyword ? a_actor.GetKeywordItemCount(keyword, RE::ENUM_FORM_ID::kNONE, false, &items) : 0;
            ctx.note("items / with the first keyword", std::format("{} ({}) / {} ({}), {} forms", everything, all, got, want, items.size()));
            if (got != want || (got != 0) != !items.empty()) {
                return "GetKeywordItemCount isn't the count over the stacks";
            }
            std::uint32_t valid = 0;
            if (a_actor.inventoryList) {
                const RE::BSAutoReadLock lock(a_actor.inventoryList->rwLock);
                for (const auto& item : a_actor.inventoryList->data) {
                    valid += RE::InventoryUserUIUtils::IsValidItem(item, 0);
                }
            }
            ctx.note("items an inventory menu would show", std::to_string(valid));
            a_actor.RemoveTemporaryInventoryItems();
            for (auto* list : formsOf<RE::TESLevItem>()) {
                if (!list || list->baseListCount == 0) {
                    continue;
                }
                const auto before = countOf(a_actor);
                const bool added = RE::TESLevItem::AddLevItemToActor(list, a_actor);
                const auto after = countOf(a_actor);
                if (added) {
                    ctx.note("AddLevItemToActor", std::format("{:08X}: {} items before, {} after", list->GetFormID(), before, after));
                    return after > before ? std::nullopt : Why("AddLevItemToActor says it added and the count is the same");
                }
            }
            return "no leveled list gave an item";
        }

        struct SettlerRun
        {
            RE::ObjectRefHandle handle;
            bool killed = false;
            std::uint32_t since = 0;
        };

        Step settler(Context& ctx)
        {
            auto& run = ctx.state<SettlerRun>();
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor || !actor->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh) {
                return !run.killed && ctx.step() < 180 ? Step::next() : finish(Step::fail("the settler's 3D or AI process isn't there"));
            }
            if (!run.killed) {
                if (const auto why = firstWhy({ [&] {
                                                   return process(ctx, *actor);
                                               },
                        [&] {
                            return body(ctx, *actor);
                        },
                        [&] {
                            return inventory(ctx, *actor);
                        } })) {
                    return finish(Step::fail(*why));
                }
                // the settler is protected: only the player can kill it, and the queued call takes the killer the actor has
                actor->myKiller = player().GetActorHandle();
                RE::TaskQueueInterface::GetSingleton()->QueueActorKill(actor, 1000.0f, nullptr, false, false);
                run.killed = true;
                run.since = ctx.frame();
                return Step::next();
            }
            if (!actor->IsDead(true) && ctx.frame() - run.since < 60) {
                return Step::next();
            }
            ctx.note("frames until the queued kill", std::to_string(ctx.frame() - run.since));
            return finish(actor->IsDead(true) ? Step::pass("process, body and inventory answer as the settler has them, and the queued kill came")
                                              : Step::fail("QueueActorKill didn't kill the settler"));
        }

        // =========================================================================================================
        // a door and a toolbox of the probe's own

        struct RefsRun
        {
            RE::ObjectRefHandle door;
            RE::ObjectRefHandle box;
            RE::NiPointer<RE::NiNode> node;
            std::uint32_t since = 0;
            bool judged = false;
        };

        RE::ObjectRefHandle place(Context& ctx, RE::TESBoundObject& a_object, const float a_away)
        {
            auto at = player().data.location;
            at.x += std::sin(player().data.angle.z) * a_away;
            at.y += std::cos(player().data.angle.z) * a_away;
            const auto handle = f4cf::game::placeInWorld(a_object, at, player().data.angle.z);
            if (const auto placed = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(placed->GetFormID());
            }
            return handle;
        }

        Why box(Context& ctx, RE::TESObjectREFR& a_box)
        {
            auto* stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
            RE::TESLevItem* list = nullptr;
            RE::BSScrapArray<RE::CALCED_OBJECT> rolled;
            for (auto* candidate : formsOf<RE::TESLevItem>()) {
                if (candidate && candidate->baseListCount != 0) {
                    candidate->CalculateCurrentFormList(10, 1, rolled);
                    if (!rolled.empty()) {
                        list = candidate;
                        break;
                    }
                }
            }
            if (!list || !stimpak) {
                return "no leveled list gives an item, or there is no stimpak";
            }
            std::uint32_t want = 0;
            for (const auto& item : rolled) {
                want += item.object && item.count > 0 ? static_cast<std::uint32_t>(item.count) : 0;
            }
            const auto before = countOf(a_box);
            a_box.AddCalcedObjectsToInventory(rolled, true, list);
            const auto after = countOf(a_box);
            f4cf::game::addToInventory(a_box, *stimpak, 3);
            const auto filled = countOf(a_box);
            ctx.note("box: items before / rolled / after / with stimpaks", std::format("{} / {} / {} / {}", before, want, after, filled));
            if (after <= before || filled < after + 3) {
                return "AddCalcedObjectsToInventory added nothing";
            }
            a_box.inventoryList->RemoveStacksIf([](RE::BGSInventoryItem::Stack* a_stack) {
                return a_stack->GetCount() == 3;
            });
            const auto left = countOf(a_box);
            a_box.inventoryList->RemoveStacksIf([](RE::BGSInventoryItem::Stack*) {
                return true;
            });
            ctx.note("box: after the stacks of 3 / after all", std::format("{} / {}", left, countOf(a_box)));
            if (left >= filled || countOf(a_box) != 0) {
                return "RemoveStacksIf doesn't take out what the predicate names";
            }
            RE::InventoryInterface::Handle first{};
            RE::InventoryInterface::Handle again{};
            first.ConstructHandle(a_box.GetHandle(), 0);
            again.ConstructHandle(a_box.GetHandle(), 0);
            ctx.note("inventory handles", std::format("{} / {}", first.id, again.id));
            if (first.id == 0xFFFFFFFF || first.id != again.id) {
                return "ConstructHandle gives one item two handles";
            }
            a_box.SetLastFinishedSequence("REBench");
            return a_box.extraList->HasType(RE::EXTRA_DATA_TYPE::kLastFinishedSequence) ? std::nullopt : Why("SetLastFinishedSequence kept nothing");
        }

        Step refs(Context& ctx)
        {
            using State = RE::BGSOpenCloseForm::OPEN_STATE;
            auto& run = ctx.state<RefsRun>();
            const auto finish = [&](Step a_step) {
                run.node.reset();
                for (auto* handle : { &run.door, &run.box }) {
                    if (const auto left = *handle ? handle->get() : RE::NiPointer<RE::TESObjectREFR>(); left && !left->IsDeleted()) {
                        ctx.destroyRef(left->GetFormID(), [&] {
                            f4cf::game::deleteReference(*left);
                        });
                    }
                }
                return a_step;
            };
            if (ctx.step() == 0) {
                auto* box = RE::TESForm::GetFormByID<RE::TESBoundObject>(CONTAINER);
                RE::TESBoundObject* door = nullptr;
                for (auto* form : formsOf<RE::TESObjectDOOR>()) {
                    if (form && RE::TESFullName::GetFullName(*form) == std::string_view("Door")) {
                        door = form;
                        break;
                    }
                }
                if (!box || !door) {
                    return Step::fail("no toolbox or door form");
                }
                run.box = place(ctx, *box, 80.0f);
                run.door = place(ctx, *door, 250.0f);
                return Step::next();
            }
            const auto boxRef = run.box ? run.box.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto doorRef = run.door ? run.door.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!boxRef || !doorRef) {
                return finish(Step::fail("the toolbox or the door wasn't placed"));
            }
            if ((!boxRef->Get3D() || !doorRef->Get3D()) && ctx.step() < 180) {
                return Step::next();
            }
            auto* root = boxRef->Get3D() ? boxRef->Get3D()->IsNode() : nullptr;
            if (!root) {
                return finish(Step::fail("the toolbox has no node"));
            }
            if (!run.judged) {
                run.judged = true;
                if (const auto why = box(ctx, *boxRef)) {
                    return finish(Step::fail(*why));
                }
                run.node = RE::NiPointer<RE::NiNode>(new RE::NiNode(0));
                run.node->name = "REBench";
                RE::TaskQueueInterface::GetSingleton()->QueueNodeAttach(run.node.get(), root, true, false);
                // null: nobody opened it
                ctx.note("door",
                    std::format("{:08X}, state {}", doorRef->GetObjectReference()->GetFormID(), std::to_underlying(RE::BGSOpenCloseForm::GetOpenState(doorRef.get()))));
                RE::BGSOpenCloseForm::HandleActivate(doorRef.get(), nullptr);
                RE::BGSDestructibleObjectForm::ClearDestruction(boxRef.get());
                run.since = ctx.frame();
                return Step::next();
            }
            const auto open = RE::BGSOpenCloseForm::GetOpenState(doorRef.get());
            const bool opened = open == State::kOpen || open == State::kOpening;
            const bool attached = run.node->parent == root;
            if ((!opened || !attached) && ctx.frame() - run.since < 120) {
                return Step::next();
            }
            ctx.note("after the calls", std::format("door state {}, node attached {}", std::to_underlying(open), attached));
            if (auto* manager = doorRef->Get3D() ? RE::NiControllerManager::GetNiControllerManager(doorRef->Get3D()) : nullptr) {
                ctx.note("SetSequencePosition Open / of no such sequence",
                    std::format("{} / {}", doorRef->SetSequencePosition(manager, "Open", 0.0f), doorRef->SetSequencePosition(manager, "REBenchNone", 0.0f)));
            } else {
                ctx.note("SetSequencePosition Open / of no such sequence", "not called: the door has no controller manager");
            }
            if (attached) {
                root->DetachChild(run.node.get());
            }
            if (!attached) {
                return finish(Step::fail("QueueNodeAttach attached nothing"));
            }
            return finish(opened ? Step::pass("the box's items, the queued node and the door follow the calls") : Step::fail("HandleActivate didn't open the door"));
        }
    }

    REBENCH_PROBE("R23", "world-data", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description =
                "BGSTypedFormValuePair, TESSpellList::RemoveSpell and BGSAttachParentArray's groups on lists of the probe's own; RecalculateRawCost, QAbbreviation, IsSwitch, "
                "CantTravelFrom, GetNorthRotation, tint templates, CanBeUsedOnForm, CompareListForUI, Pathing, MoviePlayer, GetChange; a location link made and removed",
        },
        data);

    REBENCH_PROBE("R23", "world-settler", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 260,
            .description = "On a settler of the probe's own: AIProcess's getters and 3D flags against its members, body slots against the race, cell, enable parent, "
                           "GetPowerArmorArmorObject, "
                           "GetKeywordItemCount against the stacks, IsValidItem, AddLevItemToActor; QueueActorKill ends it",
        },
        settler);

    REBENCH_PROBE("R23", "world-refs", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 320,
            .description = "A toolbox and a door of the probe's own: AddCalcedObjectsToInventory, RemoveStacksIf, ConstructHandle, SetLastFinishedSequence, QueueNodeAttach, "
                           "ClearDestruction; "
                           "BGSOpenCloseForm::HandleActivate opens the door, SetSequencePosition where it has a controller manager",
        },
        refs);
}
