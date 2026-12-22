// Slice S28: world and forms beyond S12 and S13: the data handler's form and cell lookups, cells and worlds, references'
// inventory, angle and alias functions, the reference handle table, and form components.

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <algorithm>
#include <cmath>

namespace re_bench::probe
{
    namespace
    {
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID CONTAINER = 0x1930B;
        constexpr RE::TESFormID BOBBY_PIN = 0xA;
        constexpr RE::TESFormID PISTOL = 0x4822;
        // a settler: an NPC base with head parts and no unique flag
        constexpr RE::TESFormID SETTLER = 0x20593;
        constexpr RE::TESFormID COMMONWEALTH = 0x3C;
        constexpr std::int32_t PINS = 5;

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, const RE::TESFormID id, const float a_side)
        {
            auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(id);
            if (!object) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * 150.0f + std::cos(heading) * a_side;
            position.y += std::cos(heading) * 150.0f - std::sin(heading) * a_side;
            const auto handle = game::placeInWorld(*object, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void remove(Context& ctx, const RE::NiPointer<RE::TESObjectREFR>& reference)
        {
            if (reference) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
        }

        /**
         * Whether two engine matrices hold the same nine numbers (rows of NiPoint4), or the same transposed.
         */
        bool sameMatrix(const RE::NiMatrix3& a_left, const RE::NiMatrix3& a_right, const bool a_transposed)
        {
            const auto* left = reinterpret_cast<const float*>(&a_left);
            const auto* right = reinterpret_cast<const float*>(&a_right);
            for (int row = 0; row < 3; ++row) {
                for (int column = 0; column < 3; ++column) {
                    const float other = a_transposed ? right[column * 4 + row] : right[row * 4 + column];
                    if (!common::fEqual(left[row * 4 + column], other, 0.001f)) {
                        return false;
                    }
                }
            }
            return true;
        }

        /**
         * Counts the aliases ForEachAlias visits and the ones whose RTTI is not BGSRefAlias.
         */
        class AliasCounter : public RE::TESObjectREFRDef::IAliasFunctor
        {
        public:
            std::uint32_t Visit(RE::BGSRefAlias* a_alias) override
            {
                ++visited;
                if (className(a_alias) != "BGSRefAlias") {
                    ++foreign;
                }
                return 1;
            }

            std::uint32_t visited = 0;
            std::uint32_t foreign = 0;
        };

        /**
         * The objects of a reference's inventory, walked with GetInventoryItemAt until it gives null.
         */
        std::vector<RE::TESBoundObject*> inventoryObjects(const RE::TESObjectREFR& a_ref)
        {
            std::vector<RE::TESBoundObject*> objects;
            for (std::uint32_t index = 0; index < 10000; ++index) {
                const auto* item = a_ref.GetInventoryItemAt(index);
                if (!item) {
                    break;
                }
                objects.push_back(item->object);
            }
            return objects;
        }
    }

    // GetFormOfTypeAtIndex against the all-forms map: each form it gives has the asked type and is the one the map holds
    // for its ID; past the end it gives null. GetCompiledFile(i) is a file whose own compileIndex is i, Fallout4.esm
    // first. FormIDMatchesWithoutIndex on a form's ID with another top byte.
    REBENCH_PROBE("S28", "data-handler-forms", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESDataHandler::GetFormOfTypeAtIndex and GetCompiledFile against the form map and the files' own indices; "
                           "TESForm::FormIDMatchesWithoutIndex",
        },
        [](Context& ctx) -> Step {
            auto* data = RE::TESDataHandler::GetSingleton();
            for (const auto type : { RE::ENUM_FORM_ID::kWEAP, RE::ENUM_FORM_ID::kNPC_, RE::ENUM_FORM_ID::kKYWD }) {
                const auto count = data->formArrays[std::to_underlying(type)].size();
                for (std::uint32_t index = 0; index < count; index += std::max<std::uint32_t>(1, static_cast<std::uint32_t>(count / 50))) {
                    auto* form = data->GetFormOfTypeAtIndex(type, index);
                    if (!form || form->GetFormType() != type || RE::TESForm::GetFormByID(form->GetFormID()) != form) {
                        return Step::fail(std::format("type {} index {}: {:08X}", std::to_underlying(type), index, form ? form->GetFormID() : 0));
                    }
                }
                if (data->GetFormOfTypeAtIndex(type, static_cast<std::uint32_t>(count))) {
                    return Step::fail(std::format("type {}: a form past the end", std::to_underlying(type)));
                }
                ctx.note(std::format("type {}", std::to_underlying(type)), std::format("{} forms", count));
            }
            std::int32_t files = 0;
            for (; files < 0xFF; ++files) {
                const auto* file = data->GetCompiledFile(files);
                if (!file) {
                    break;
                }
                if (static_cast<std::int32_t>(file->compileIndex) != files) {
                    return Step::fail(std::format("compiled file {} is {} with index {}", files, file->filename, file->compileIndex));
                }
            }
            const auto* first = data->GetCompiledFile(0);
            ctx.note("compiled files", std::format("{}, the first {}", files, first ? first->filename : "none"));
            if (!first || _stricmp(first->filename, "Fallout4.esm") != 0) {
                return Step::fail("the first compiled file isn't Fallout4.esm");
            }
            auto* pistol = RE::TESForm::GetFormByID(PISTOL);
            if (!pistol->FormIDMatchesWithoutIndex(PISTOL | 0x05000000) || pistol->FormIDMatchesWithoutIndex(PISTOL + 1)) {
                return Step::fail("FormIDMatchesWithoutIndex answers wrong for the pistol");
            }
            return Step::pass(std::format("forms of three types and {} compiled files read right", files));
        });

    // The player's exterior cell found every way the data handler and the world have: by grid place, by world point, by
    // cellMap key. The key, the loaded test, the land, the water height and the world's default land height are checked
    // against the cell's and the world's own fields.
    REBENCH_PROBE("S28", "exterior-cells", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world", "exterior" },
            .frameBudget = 10,
            .description = "TESDataHandler::GetCellFromCellCoord/GetCellFromWorldCoord, TESWorldSpace::GetCellFromKey/GetKeyForWorldCoord/"
                           "GetCellFromWorldCoord/GetLocationForWorldCoord/GetDefaultLandHeight, TES::IsCellLoaded, TESObjectCELL::GetLand/"
                           "GetExteriorWaterHeight on the player's cell",
        },
        [](Context& ctx) -> Step {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* cell = player.GetParentCell();
            const auto* coordinates = cell ? cell->GetCoordinates() : nullptr;
            auto* world = cell ? cell->worldSpace : nullptr;
            if (!coordinates || !world) {
                return Step::fail("the player isn't in an exterior cell");
            }
            const auto x = coordinates->cellX;
            const auto y = coordinates->cellY;
            const auto key = (static_cast<std::uint32_t>(x) << 16) | (static_cast<std::uint32_t>(y) & 0xFFFF);
            const auto& position = player.data.location;
            ctx.note("cell", std::format("{:08X} at {} {} in {:08X}", cell->GetFormID(), x, y, world->GetFormID()));
            auto* data = RE::TESDataHandler::GetSingleton();
            if (data->GetCellFromCellCoord(x, y, world, false) != cell) {
                return Step::fail("GetCellFromCellCoord gives another cell");
            }
            if (data->GetCellFromWorldCoord(position.x, position.y, world, false) != cell) {
                return Step::fail("TESDataHandler::GetCellFromWorldCoord gives another cell");
            }
            if (RE::TESWorldSpace::GetKeyForWorldCoord(position) != key) {
                return Step::fail(std::format("GetKeyForWorldCoord gives {:08X}, the cell's place {:08X}", RE::TESWorldSpace::GetKeyForWorldCoord(position), key));
            }
            if (world->GetCellFromKey(key) != cell || world->GetCellFromWorldCoord(position) != cell) {
                return Step::fail("the world's GetCellFromKey or GetCellFromWorldCoord gives another cell");
            }
            auto* location = world->GetLocationForWorldCoord(position);
            ctx.note("location", std::format("{} {:08X}", className(location), location ? location->GetFormID() : 0));
            if (location && className(location) != "BGSLocation") {
                return Step::fail("GetLocationForWorldCoord gives no location");
            }
            const auto* tes = RE::TES::GetSingleton();
            if (!tes->IsCellLoaded(cell, true) || !tes->IsCellLoaded(cell, false) || tes->IsCellLoaded(nullptr, false)) {
                return Step::fail("IsCellLoaded says the player's cell isn't loaded, or a null cell is");
            }
            if (cell->GetLand() != cell->cellLand) {
                return Step::fail("GetLand isn't the cell's cellLand");
            }
            const float water = cell->GetExteriorWaterHeight();
            ctx.note("water", std::format("{} (own {}, has water {}, world default {})", water, cell->waterHeight, cell->HasWater(), world->GetDefaultWaterHeight()));
            if (cell->HasWater() && !common::fEqual(water, cell->waterHeight) && !common::fEqual(water, world->GetDefaultWaterHeight())) {
                return Step::fail("GetExteriorWaterHeight is neither the cell's nor the world's");
            }
            const auto* landWorld = world;
            while (landWorld->parentWorld && landWorld->parentUseFlags.all(RE::TESWorldSpace::PARENT_USE_FLAG::kLand)) {
                landWorld = landWorld->parentWorld;
            }
            if (!common::fEqual(world->GetDefaultLandHeight(), landWorld->defaultLandHeight)) {
                return Step::fail("GetDefaultLandHeight isn't the land world's defaultLandHeight");
            }
            return Step::pass("the cell found by place, point and key; loaded, its land and heights right");
        });

    // Cells and worlds that need no exterior: the player's cell is loaded, its encounter zone is one; each world's default
    // land height is its land parent's field; each location's FindLocationWithKeyword is the nearest one up the parent
    // chain that has the keyword (walked here with HasKeyword).
    REBENCH_PROBE("S28", "cells-and-locations", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TES::IsCellLoaded/GetExteriorBufferSize, TESObjectCELL::CalculateEncounterZone/HasAttachedCombinedObjects/IsCombinedObjectRef, "
                           "TESWorldSpace::GetDefaultLandHeight and its flags, BGSLocation::FindLocationWithKeyword against a walk of the parents",
        },
        [](Context& ctx) -> Step {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* cell = player.GetParentCell();
            const auto* tes = RE::TES::GetSingleton();
            if (!cell || !tes->IsCellLoaded(cell, true)) {
                return Step::fail("IsCellLoaded says the player's cell isn't loaded");
            }
            auto* zone = cell->CalculateEncounterZone();
            ctx.note("encounter zone", className(zone));
            if (zone && className(zone) != "BGSEncounterZone") {
                return Step::fail("CalculateEncounterZone gives no encounter zone");
            }
            ctx.note("combined objects attached", std::format("{}", cell->HasAttachedCombinedObjects()));
            if (cell->IsCombinedObjectRef(*RE::PlayerCharacter::GetSingleton())) {
                return Step::fail("the player is part of the cell's precombined geometry");
            }
            ctx.note("exterior buffer size", std::format("{}, grid {}", RE::TES::GetExteriorBufferSize(), tes->gridCells ? tes->gridCells->dimension : 0));
            if (RE::TES::GetExteriorBufferSize() == 0) {
                return Step::fail("the exterior buffer size is 0");
            }
            auto* data = RE::TESDataHandler::GetSingleton();
            for (auto* world : data->GetFormArray<RE::TESWorldSpace>()) {
                const auto* landWorld = world;
                while (landWorld->parentWorld && landWorld->parentUseFlags.all(RE::TESWorldSpace::PARENT_USE_FLAG::kLand)) {
                    landWorld = landWorld->parentWorld;
                }
                if (!common::fEqual(world->GetDefaultLandHeight(), landWorld->defaultLandHeight)) {
                    return Step::fail(std::format("world {:08X}: GetDefaultLandHeight isn't its land world's", world->GetFormID()));
                }
            }
            if (const auto* commonwealth = RE::TESForm::GetFormByID<RE::TESWorldSpace>(COMMONWEALTH)) {
                ctx.note("Commonwealth",
                    std::format("water {}, cant travel {}, followers cant warp {}, border {}",
                        commonwealth->GetDefaultWaterHeight(),
                        commonwealth->CantTravelFrom(),
                        commonwealth->PlayerFollowersCantWarpHere(),
                        commonwealth->GetHasBorderRegion()));
            }
            std::uint32_t checked = 0;
            for (auto* location : data->GetFormArray<RE::BGSLocation>()) {
                const auto* parent = location ? location->parentLoc : nullptr;
                const auto* parentKeywords = static_cast<const RE::BGSKeywordForm*>(parent);
                if (!parent || parentKeywords->numKeywords == 0) {
                    continue;
                }
                auto* keyword = parentKeywords->keywords[0];
                const RE::BGSLocation* expected = nullptr;
                for (const auto* walk = location; walk; walk = walk->parentLoc) {
                    if (static_cast<const RE::BGSKeywordForm*>(walk)->HasKeyword(keyword)) {
                        expected = walk;
                        break;
                    }
                }
                if (location->FindLocationWithKeyword(keyword) != expected) {
                    return Step::fail(std::format("location {:08X}: FindLocationWithKeyword isn't the nearest with the keyword", location->GetFormID()));
                }
                if (++checked == 200) {
                    break;
                }
            }
            ctx.note("locations checked", std::format("{}", checked));
            if (checked == 0) {
                return Step::fail("no location with a parent that has keywords");
            }
            return Step::pass(
                std::format("the cell loaded, {} worlds' land heights and {} locations' keyword lookups right", data->GetFormArray<RE::TESWorldSpace>().size(), checked));
        });

    // Form components on vanilla records: GetFormAsBipedObject against the C++ base, ContainerCanHoldForm for a weapon and a
    // cell, the aggression radii against aiData, the bound sizes, and the beds among the furniture.
    REBENCH_PROBE("S28", "form-components", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSBipedObjectForm::GetFormAsBipedObject, TESContainer::ContainerCanHoldForm, TESAIForm::HasAnAggroRadius/GetAggroRadius, "
                           "TESBoundObject::GetBoundSize/GetBoundXYSize, TESFurniture::CanSleepOn, TESNPC::HasOverlays/GetOverlayHeadParts",
        },
        [](Context& ctx) -> Step {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            std::uint32_t armors = 0;
            for (auto* armor : data->GetFormArray<RE::TESObjectARMO>()) {
                if (RE::BGSBipedObjectForm::GetFormAsBipedObject(armor) != static_cast<RE::BGSBipedObjectForm*>(armor)) {
                    return Step::fail(std::format("armor {:08X}: GetFormAsBipedObject isn't its biped component", armor->GetFormID()));
                }
                ++armors;
            }
            if (RE::BGSBipedObjectForm::GetFormAsBipedObject(pistol)) {
                return Step::fail("a weapon has a biped component");
            }
            if (!RE::TESContainer::ContainerCanHoldForm(pistol) || RE::TESContainer::ContainerCanHoldForm(RE::PlayerCharacter::GetSingleton()->GetParentCell())) {
                return Step::fail("ContainerCanHoldForm: the pistol can't be held, or a cell can");
            }
            std::uint32_t npcs = 0;
            for (auto* npc : data->GetFormArray<RE::TESNPC>()) {
                const auto& ai = static_cast<const RE::TESAIForm&>(*npc);
                if (npc->HasAnAggroRadius() != (ai.aiData.useAggroRadius != 0)) {
                    return Step::fail(std::format("npc {:08X}: HasAnAggroRadius isn't aiData's flag", npc->GetFormID()));
                }
                for (std::uint32_t index = 0; index < 3; ++index) {
                    if (npc->GetAggroRadius(index) != ai.aiData.aggroRadius[index]) {
                        return Step::fail(std::format("npc {:08X}: aggro radius {} isn't aiData's", npc->GetFormID(), index));
                    }
                }
                if (npc->HasOverlays() != (npc->GetNumOverlayHeadParts() > 0) || (npc->GetNumOverlayHeadParts() > 0 && !npc->GetOverlayHeadParts())) {
                    return Step::fail(std::format("npc {:08X}: HasOverlays, the count and the parts disagree", npc->GetFormID()));
                }
                if (++npcs == 2000) {
                    break;
                }
            }
            // the bound sizes read the record's bounds (OBND), which a weapon may leave at 0: a misc item that has them
            RE::TESObjectMISC* bounded = nullptr;
            for (auto* misc : data->GetFormArray<RE::TESObjectMISC>()) {
                const auto& bound = misc->boundData;
                if (misc && bound.boundMax.x > bound.boundMin.x && bound.boundMax.y > bound.boundMin.y && bound.boundMax.z > bound.boundMin.z) {
                    bounded = misc;
                    break;
                }
            }
            if (!bounded) {
                return Step::fail("no misc item has bounds");
            }
            const float size = bounded->GetBoundSize();
            const float flat = bounded->GetBoundXYSize();
            ctx.note("bound",
                std::format("{:08X}: {} / {} on the ground plane; the pistol's {} / {}", bounded->GetFormID(), size, flat, pistol->GetBoundSize(), pistol->GetBoundXYSize()));
            if (!(size > 0.0f) || !(flat > 0.0f) || flat > size + 0.001f) {
                return Step::fail("the bound sizes are wrong");
            }
            std::uint32_t beds = 0;
            std::uint32_t other = 0;
            for (auto* furniture : data->GetFormArray<RE::TESFurniture>()) {
                (furniture->CanSleepOn() ? beds : other) += 1;
            }
            ctx.note("furniture", std::format("{} beds, {} other", beds, other));
            if (beds == 0 || other == 0) {
                return Step::fail("CanSleepOn says all or none of the furniture are beds");
            }
            return Step::pass(std::format("{} armors, {} NPCs, a misc item's bounds and {} beds read right", armors, npcs, beds));
        });

    // The player through the handle table, its quest aliases and its carry weight. The handle's entry is in use, has the
    // handle's age and points to the player's BSHandleRefObject; ForEachAlias visits as many aliases as HasAlias says,
    // all BGSRefAlias by RTTI; GetCarryWeight is the CarryWeight actor value (no perk changes it at the start).
    REBENCH_PROBE("S28", "player-reference", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "HandleManager::GetEntries against the player's handle, TESObjectREFR::ForEachAlias/HasAlias by RTTI, GetCarryWeight against the actor value",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto handle = player.GetHandle().native_handle();
            const auto entries = RE::HandleManager::GetEntries();
            const auto& entry = entries[handle & RE::HandleManager::kIndexMask];
            ctx.note("handle", std::format("{:08X}, entry {:08X}", handle, entry.controlBits));
            if (!entry.IsInUse() || (entry.controlBits & 0x3E00000) != (handle & 0x3E00000)) {
                return Step::fail("the player's entry isn't in use or has another age");
            }
            if (entry.pointer != static_cast<RE::BSHandleRefObject*>(&player)) {
                return Step::fail("the player's entry points elsewhere");
            }
            std::size_t used = 0;
            for (const auto& each : entries) {
                used += each.IsInUse() ? 1 : 0;
            }
            ctx.note("handles in use", std::format("{}", used));
            AliasCounter counter;
            player.ForEachAlias(counter);
            ctx.note("aliases", std::format("{} ({} not BGSRefAlias), HasAlias {}", counter.visited, counter.foreign, player.HasAlias()));
            if (counter.foreign != 0 || player.HasAlias() != (counter.visited > 0)) {
                return Step::fail("ForEachAlias and HasAlias disagree, or an alias isn't a BGSRefAlias");
            }
            const auto* values = RE::ActorValue::GetSingleton();
            const float carry = player.GetCarryWeight();
            const float value = player.GetActorValue(*values->carryWeight);
            ctx.note("carry weight", std::format("{}, actor value {}", carry, value));
            if (!(carry > 0.0f) || !common::fEqual(carry, value, 0.01f)) {
                return Step::fail("GetCarryWeight isn't the CarryWeight actor value");
            }
            return Step::pass(std::format("the player's handle entry right ({} in use), {} aliases, carry weight {}", used, counter.visited, carry));
        });

    // Two toolboxes the probe places: inventory made and walked with GetInventoryItemAt (against GetInventoryObjectCount),
    // everything moved to the other with RemoveAllItems; the orientation against the 3D's world rotation after
    // SetAngleOnReferenceZ/X; SetRefPersists against the persistent flag; a limb marked off and back.
    REBENCH_PROBE("S28", "reference-container", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "TESObjectREFR::MakeInventoryChanges/GetInventoryItemAt/RemoveAllItems, GetOrientation/SetAngleOnReferenceX/Z against the 3D, "
                           "SetRefPersists, SetLimbRemoved/GetDismembered, bound and owner getters on placed toolboxes",
        },
        [](Context& ctx) -> Step {
            struct Placed
            {
                RE::NiPointer<RE::TESObjectREFR> first;
                RE::NiPointer<RE::TESObjectREFR> second;
                std::uint32_t waited = 0;
                bool checked = false;
            };
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, placed.first);
                remove(ctx, placed.second);
                placed = {};
                return a_answer;
            };
            if (ctx.step() == 0) {
                placed.first = place(ctx, CONTAINER, -60.0f);
                placed.second = place(ctx, CONTAINER, 60.0f);
                return placed.first && placed.second ? Step::next() : finish(Step::fail("the toolboxes weren't placed"));
            }
            auto& first = *placed.first;
            auto& second = *placed.second;
            if (!placed.checked) {
                if (!first.Get3D() || !second.Get3D()) {
                    return ++placed.waited > 200 ? finish(Step::fail("no 3D after 200 frames")) : Step::next();
                }
                // the first frame with 3D: the inventory, the moves and the getters
                placed.checked = true;
                placed.waited = 0;
                if (!first.MakeInventoryChanges() || !first.inventoryList) {
                    return finish(Step::fail("MakeInventoryChanges made no inventory list"));
                }
                auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
                first.AddObjectToContainer(pin, nullptr, PINS, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                const auto objects = inventoryObjects(first);
                ctx.note("first's items", std::format("{}, pins {}", objects.size(), first.GetInventoryObjectCount(pin)));
                if (std::ranges::find(objects, pin) == objects.end() || first.GetInventoryObjectCount(pin) != PINS) {
                    return finish(Step::fail("GetInventoryItemAt doesn't walk to the pins"));
                }
                first.RemoveAllItems(&second, RE::ITEM_REMOVE_REASON::kStoreContainer);
                ctx.note("after RemoveAllItems", std::format("first {}, second {}", first.GetInventoryObjectCount(pin), second.GetInventoryObjectCount(pin)));
                if (first.GetInventoryObjectCount(pin) != 0 || second.GetInventoryObjectCount(pin) != PINS || !inventoryObjects(first).empty()) {
                    return finish(Step::fail("RemoveAllItems didn't move the pins"));
                }
                ctx.note("original object", className(first.GetOriginalObjectReference()));
                if (first.GetOriginalObjectReference() != first.data.objectReference) {
                    return finish(Step::fail("GetOriginalObjectReference isn't the base of a plain placed reference"));
                }
                auto* base = first.data.objectReference;
                if (!common::fEqual(first.GetModelBoundSize(), base->GetBoundSize()) || !common::fEqual(first.GetModelBoundXYSize(), base->GetBoundXYSize())) {
                    return finish(Step::fail("the model bound sizes aren't the base's"));
                }
                ctx.note("getters",
                    std::format("radius {}, respawns {}, persistent {}, furniture {}, spline {}, alias {}, location ref type {}, mandatory anim {}, owner {} / {}",
                        first.GetRadius(),
                        first.GetRefRespawns(),
                        first.GetPermanentlyPersistent(),
                        first.IsFurniture(),
                        first.IsSpline(),
                        first.HasAlias(),
                        className(first.GetBaseLocationRefType()),
                        first.GetHasMandatoryAnimUpdate(),
                        className(first.GetOwnerAsNPC()),
                        className(first.GetOwnerAsFaction())));
                if (first.IsFurniture() || first.IsSpline() || first.HasAlias() || first.GetOwnerAsNPC() || first.GetOwnerAsFaction()) {
                    return finish(Step::fail("a placed toolbox is furniture, a spline, in an alias or owned"));
                }
                first.SetRefPersists(true);
                const bool persisted = (first.GetFormFlags() & (1u << 10)) != 0;
                first.SetRefPersists(false);
                const bool released = (first.GetFormFlags() & (1u << 10)) == 0;
                ctx.note("persists", std::format("set {}, cleared {}", persisted, released));
                if (!persisted || !released) {
                    return finish(Step::fail("SetRefPersists doesn't change the persistent flag"));
                }
                // SetLimbRemoved changes only an ExtraDismemberedLimbs that is there (VR 0x3F1CA0): a toolbox has none
                using Limb = RE::BGSBodyPartDefs::LIMB_ENUM;
                first.SetLimbRemoved(Limb::kHead1, true);
                if (first.GetDismembered(Limb::kHead1)) {
                    return finish(Step::fail("SetLimbRemoved cut a toolbox's limb"));
                }
                // the player's own list, when it has one: set and cleared again
                auto& player = *RE::PlayerCharacter::GetSingleton();
                if (player.extraList && player.extraList->HasType(RE::EXTRA_DATA_TYPE::kDismemberedLimbs)) {
                    const bool before = player.GetDismembered(Limb::kHead1);
                    player.SetLimbRemoved(Limb::kHead1, true);
                    const bool off = player.GetDismembered(Limb::kHead1);
                    player.SetLimbRemoved(Limb::kHead1, before);
                    ctx.note("player's limbs", std::format("head1 {} -> {} -> {}", before, off, player.GetDismembered(Limb::kHead1)));
                    if (!off || player.GetDismembered(Limb::kHead1) != before) {
                        return finish(Step::fail("GetDismembered doesn't follow SetLimbRemoved on the player"));
                    }
                } else {
                    ctx.note("player's limbs", "no ExtraDismemberedLimbs");
                }
                first.SetAngleOnReferenceZ(1.0f);
                first.SetAngleOnReferenceX(0.25f);
                if (!common::fEqual(first.data.angle.z, 1.0f) || !common::fEqual(first.data.angle.x, 0.25f)) {
                    return finish(Step::fail("SetAngleOnReferenceZ/X didn't set data.angle"));
                }
                return Step::next();
            }
            if (++placed.waited < 10) {
                return Step::next();
            }
            // ten frames later: GetOrientation against the 3D's rotation, and against rotations the probe composes from
            // data.angle itself (the engine negates the angles, OG 326460)
            RE::NiMatrix3 orientation;
            first.GetOrientation(orientation);
            const auto& rotation = first.Get3D()->world.rotate;
            const auto& angle = first.data.angle;
            const auto axis = [](int a_axis, float a_angle) {
                RE::NiMatrix3 m{};
                auto* f = reinterpret_cast<float*>(&m);
                const float c = std::cos(a_angle), s = std::sin(a_angle);
                const int i = (a_axis + 1) % 3, j = (a_axis + 2) % 3;
                f[a_axis * 4 + a_axis] = 1.0f;
                f[i * 4 + i] = c;
                f[j * 4 + j] = c;
                f[i * 4 + j] = -s;
                f[j * 4 + i] = s;
                return m;
            };
            const auto multiply = [](const RE::NiMatrix3& a_left, const RE::NiMatrix3& a_right) {
                RE::NiMatrix3 m{};
                const auto* l = reinterpret_cast<const float*>(&a_left);
                const auto* r = reinterpret_cast<const float*>(&a_right);
                auto* f = reinterpret_cast<float*>(&m);
                for (int row = 0; row < 3; ++row) {
                    for (int column = 0; column < 3; ++column) {
                        f[row * 4 + column] = l[row * 4] * r[column] + l[row * 4 + 1] * r[4 + column] + l[row * 4 + 2] * r[8 + column];
                    }
                }
                return m;
            };
            std::string matches;
            for (const float sign : { 1.0f, -1.0f }) {
                const auto x = axis(0, sign * angle.x), y = axis(1, sign * angle.y), z = axis(2, sign * angle.z);
                const std::pair<const char*, RE::NiMatrix3> orders[]{ { "XYZ", multiply(multiply(x, y), z) }, { "ZYX", multiply(multiply(z, y), x) } };
                for (const auto& [order, candidate] : orders) {
                    for (const bool transposed : { false, true }) {
                        if (sameMatrix(orientation, candidate, transposed)) {
                            matches += std::format("{}{}{} ", sign < 0.0f ? "-" : "+", order, transposed ? "T" : "");
                        }
                    }
                }
            }
            const bool same3D = sameMatrix(orientation, rotation, false) || sameMatrix(orientation, rotation, true);
            ctx.note("orientation", std::format("composed {}; the 3D's rotation {}", matches.empty() ? "none" : matches, same3D ? "matches" : "doesn't match"));
            if (matches.empty()) {
                return finish(Step::fail("GetOrientation is no rotation composed from data.angle"));
            }
            return finish(Step::pass("inventory walked and moved, getters, persistence, limb and angles right"));
        });

    // An NPC base with head parts: SetFlagBit flips the female flag both ways (IsFemale reads the field), and a head part taken off
    // with ChangeHeadPartRemovePart is gone from GetHeadParts, then back after ChangeHeadPart.
    REBENCH_PROBE("S28", "npc-base-edits", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESActorBaseData::SetFlagBit against IsFemale; TESNPC::ChangeHeadPartRemovePart/ChangeHeadPart against GetHeadParts (an NPC base with head parts)",
        },
        [](Context& ctx) -> Step {
            // the settler's base has no head parts of its own (its template's): the first base that has some
            RE::TESNPC* npc = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
                if (candidate && candidate->GetFormID() != 0x7 && candidate->GetHeadParts(false).size() >= 2) {
                    npc = candidate;
                    break;
                }
            }
            if (!npc) {
                return Step::fail("no NPC base has head parts");
            }
            ctx.note("npc",
                std::format("{:08X} (settler {:08X} has {} head parts)",
                    npc->GetFormID(),
                    SETTLER,
                    RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER) ? RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER)->GetHeadParts(false).size() : 0));
            const bool female = npc->IsFemale();
            npc->SetFlagBit(1, !female, false);
            const bool flipped = npc->IsFemale() == !female;
            npc->SetFlagBit(1, female, false);
            if (!flipped || npc->IsFemale() != female) {
                return Step::fail("SetFlagBit doesn't flip the female flag");
            }
            const auto has = [&](const RE::BGSHeadPart* a_part) {
                const auto parts = npc->GetHeadParts(false);
                return std::ranges::find(parts, a_part) != parts.end();
            };
            const auto parts = npc->GetHeadParts(false);
            ctx.note("head parts", std::format("{}", parts.size()));
            if (parts.empty()) {
                return Step::fail("the settler has no head parts");
            }
            auto* part = parts.back();
            npc->ChangeHeadPartRemovePart(part, false);
            const bool gone = !has(part);
            npc->ChangeHeadPart(part);
            const bool back = has(part);
            ctx.note("head part", std::format("{:08X}: removed {}, back {}", part->GetFormID(), gone, back));
            if (!gone || !back) {
                return Step::fail("ChangeHeadPartRemovePart / ChangeHeadPart don't take the part off and put it back");
            }
            return Step::pass("the female flag flipped both ways, a head part off and back");
        });
}
