// Slice S13: the world, its cells and references, and what opens and locks. The probe that changes anything places a
// container of its own in front of the player and deletes it again.

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <algorithm>
#include <map>
#include <set>

namespace re_bench::probe
{
    namespace
    {
        using ForEachResult = RE::BSContainer::ForEachResult;
        using OpenState = RE::BGSOpenCloseForm::OPEN_STATE;
        using References = std::set<RE::TESObjectREFR*>;

        // what an engine distance is above when it is FLT_MAX, its "no distance"
        constexpr float NO_DISTANCE = 1e30f;

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "no object";
        }

        std::string nameOf(const RE::TESForm& form)
        {
            return std::format("{:08X}", form.GetFormID());
        }

        bool isClose(const float left, const float right, const float tolerance)
        {
            return std::abs(left - right) <= tolerance;
        }

        float distanceOf(const RE::NiPoint3& left, const RE::NiPoint3& right)
        {
            const auto off = left - right;
            return std::sqrt(off.x * off.x + off.y * off.y + off.z * off.z);
        }

        /**
         * The references of the loaded world, read from the cells' own lists and not through the ported walks.
         */
        References readReferences(const RE::TES& tes)
        {
            References references;
            const auto add = [&](const RE::TESObjectCELL* cell) {
                if (!cell || cell->cellState != RE::TESObjectCELL::CELL_STATE::kAttached) {
                    return;
                }
                for (const auto& reference : cell->references) {
                    if (reference) {
                        references.insert(reference.get());
                    }
                }
            };
            if (tes.interiorCell) {
                add(tes.interiorCell);
                return references;
            }
            const auto count = tes.gridCells->dimension * tes.gridCells->dimension;
            for (std::uint32_t i = 0; i < count; ++i) {
                add(tes.gridCells->gridCell[i].cell);
            }
            add(tes.worldSpace ? tes.worldSpace->skyCell : nullptr);
            return references;
        }

        /**
         * Compares TES's grid and the cell the player is in with each other. Gives what is wrong, nothing when all fits.
         */
        std::string checkCells(Context& ctx, const RE::TES& tes, RE::TESObjectCELL& cell)
        {
            const auto& grid = *tes.gridCells;
            ctx.note("grid", std::format("{} at {} {}", grid.dimension, grid.centerX, grid.centerY));
            ctx.note("cell", std::format("{} {}", nameOf(cell), cell.IsInterior() ? "interior" : "exterior"));
            if (className(&tes) != "TES" || className(&grid) != "GridCellArray") {
                return "TES or its grid is of another class";
            }
            if (grid.dimension < 5 || grid.dimension % 2 == 0 || grid.dimension > 99) {
                return "uGridsToLoad is never that";
            }
            if (grid.Get(1, 2) != grid.gridCell + grid.dimension + 2 || grid.Get(grid.dimension, 0) || grid.Get(0, grid.dimension)) {
                return "GridCellArray::Get gives another place";
            }
            if (!cell.IsAttached()) {
                return "the player's cell isn't attached";
            }
            const auto* exterior = RE::ExteriorCellSingleton::GetSingleton();
            const auto* shared = exterior ? exterior->exteriorWorld.get() : nullptr;
            ctx.note("exterior physics world", className(shared));
            if (shared && !className(shared).starts_with("bhkWorld")) {
                return "the exterior's physics world is of another class";
            }
            const auto* coordinates = cell.GetCoordinates();
            if (cell.IsInterior()) {
                const bool fits = tes.interiorCell == &cell && !coordinates && (!shared || cell.GetbhkWorld() != shared);
                return fits ? std::string{} : "the interior cell is taken for an exterior";
            }
            if (tes.interiorCell || !coordinates || cell.GetbhkWorld() != shared || tes.worldSpace != cell.worldSpace) {
                return "the exterior cell is taken for an interior";
            }
            if (coordinates->cellX != cell.GetDataX() || coordinates->cellY != cell.GetDataY() ||
                !isClose(coordinates->worldX, static_cast<float>(coordinates->cellX) * 4096.0f, 1.0f) ||
                !isClose(coordinates->worldY, static_cast<float>(coordinates->cellY) * 4096.0f, 1.0f)) {
                return "EXTERIOR_DATA's place isn't the cell's";
            }
            return className(tes.worldSpace->GetSkyCell()) == "TESObjectCELL" ? std::string{} : "the worldspace has no sky cell";
        }

        /**
         * The children of the cell's 3D hang under it, and the water is the cell's.
         */
        std::string checkCell(Context& ctx, RE::TESObjectCELL& cell, const RE::NiPoint3& at)
        {
            using Node = RE::TESObjectCELL::CELLNODE;
            std::uint32_t nodes = 0;
            for (const auto kind : { Node::kActor, Node::kMarker, Node::kLand, Node::kStatic, Node::kDynamic }) {
                if (const auto* node = cell.GetChildNode(kind)) {
                    ++nodes;
                    if (node->parent != cell.loadedData->cell3D.get()) {
                        return "GetChildNode gives a node of another parent";
                    }
                }
            }
            ctx.note("child nodes", std::to_string(nodes));
            if (nodes == 0 || cell.GetChildNode(static_cast<Node>(1000))) {
                return "GetChildNode gives no node, or one past the last";
            }
            float height = 0.0f;
            RE::ObjectRefHandle water;
            const bool hasWater = cell.GetWaterHeight(at, height, &water);
            ctx.note("water", std::format("{} at {}", hasWater, height));
            if (cell.IsInterior() && !cell.HasWater() && (hasWater || height > -NO_DISTANCE)) {
                return "GetWaterHeight finds water in a cell without";
            }
            return {};
        }

        /**
         * The walk within a radius against the engine's distance of each reference. One right on the edge may be on either side.
         */
        std::string checkRange(Context& ctx, RE::TES& tes, const References& all, const RE::TESObjectREFR& center, const float radius)
        {
            References found;
            const auto result = tes.ForEachReferenceInRange(&center, radius, [&](RE::TESObjectREFR* reference) {
                found.insert(reference);
                return ForEachResult::kContinue;
            });
            std::size_t expected = 0;
            for (auto* reference : all) {
                const auto distance = reference->GetDistanceFromPoint(center.data.location);
                expected += distance <= radius;
                if (found.contains(reference) != (distance <= radius) && !isClose(distance, radius, 1.0f)) {
                    return std::format("within {}: {} at {} is on the wrong side", radius, nameOf(*reference), distance);
                }
            }
            ctx.note(std::format("within {}", radius), std::format("{}, by distance {}", found.size(), expected));
            return result == ForEachResult::kContinue ? std::string{} : "a walk nothing stopped says it was";
        }

        /**
         * One reference's distance getters against its place, and what they give for a reference that doesn't count.
         */
        std::string checkDistances(const RE::TESObjectREFR& player, RE::TESObjectREFR& reference)
        {
            const auto& from = player.data.location;
            const auto& to = reference.data.location;
            const auto expected = distanceOf(from, to);
            const auto tolerance = 0.01f + expected * 0.001f;
            if (!isClose(reference.GetDistanceFromPoint(from), expected, tolerance) || !isClose(std::sqrt(reference.GetDistanceSqFromPoint(from)), expected, tolerance)) {
                return "a distance from a point is wrong";
            }
            const auto distance = player.GetDistanceFromReference(&reference, true, true);
            if (reference.IsDeleted()) {
                return distance > NO_DISTANCE ? std::string{} : "a deleted reference has a distance";
            }
            const auto full = std::sqrt(player.GetDistanceSqFromReference(&reference, true, true, true));
            const auto flat = std::sqrt(player.GetDistanceSqFromReference(&reference, true, true, false));
            const auto expectedFlat = std::hypot(from.x - to.x, from.y - to.y);
            if (!isClose(distance, expected, tolerance) || !isClose(full, expected, tolerance) || !isClose(flat, expectedFlat, tolerance)) {
                return std::format("a distance is wrong: {}, {}, {} for {} and {}", distance, full, flat, expected, expectedFlat);
            }
            if (reference.IsDisabled() && player.GetDistanceFromReference(&reference, false, true) < NO_DISTANCE) {
                return "a disabled reference has a distance";
            }
            return {};
        }

        /**
         * What a reference's base form says against its record's type.
         */
        std::string checkBase(RE::TESObjectREFR& reference, RE::TESBoundObject& base, std::map<std::string, int>& seen)
        {
            using enum RE::ENUM_FORM_ID;
            const auto type = base.GetFormType();
            const RE::TESContainer* container = nullptr;
            if (type == kCONT) {
                container = static_cast<RE::TESContainer*>(static_cast<RE::TESObjectCONT*>(&base));
            } else if (type == kNPC_) {
                container = static_cast<RE::TESContainer*>(static_cast<RE::TESNPC*>(&base));
            }
            const auto* found = reference.HasContainer();
            if (container ? found != container : found && (type == kSTAT || type == kMISC || type == kWEAP)) {
                return "HasContainer gives another container";
            }
            if (reference.IsMarker() != base.IsMarker()) {
                return "IsMarker isn't its base form's";
            }
            // what the game made at run time may always be moved
            const bool isCreated = reference.GetFormID() >= 0xFF000000;
            const bool isFixed = !isCreated && (type == kSTAT ? !base.IsMarker() : type == kSCOL || type == kTREE || type == kFLOR || type == kTERM);
            const bool isFree = type == kMISC || type == kWEAP || type == kCONT || type == kDOOR || type == kALCH;
            if ((isFixed && reference.CanBeMoved()) || (isFree && !reference.CanBeMoved())) {
                return "CanBeMoved is wrong for its type";
            }
            if (type != kPROJ && reference.IsDecalRef() != (type == kTXST)) {
                return "IsDecalRef is wrong for its type";
            }
            const bool connects = RE::PowerUtils::ItemIsPowerConnection(reference);
            const bool receives = RE::PowerUtils::ItemIsPowerReceiver(reference);
            if (connects && receives) {
                return "it is a power connection and a receiver";
            }
            seen["containers"] += found != nullptr;
            seen["markers"] += reference.IsMarker();
            seen["fixed"] += !reference.CanBeMoved();
            seen["decals"] += reference.IsDecalRef();
            seen["power connections"] += connects;
            seen["power receivers"] += receives;
            return {};
        }

        /**
         * One reference's getters against its flags, its lock and its extra data.
         */
        std::string checkGetters(RE::TESObjectREFR& reference, std::map<std::string, int>& seen)
        {
            if (reference.GetEditorDead() != (reference.GetFormType() == RE::ENUM_FORM_ID::kACHR && (reference.formFlags & 0x200) != 0)) {
                return "GetEditorDead isn't the actor's flag";
            }
            auto* lock = reference.GetLock();
            seen["locks"] += lock != nullptr;
            if (reference.GetLockLevel() != (lock ? lock->GetLevel(&reference) : 0)) {
                return "GetLockLevel isn't its lock's";
            }
            if (const auto* list = reference.inventoryList; list && reference.GetInventoryItemCount() != list->data.size()) {
                return "GetInventoryItemCount isn't the list's";
            }
            const auto& extra = reference.extraList;
            const bool used = extra && extra->HasType(RE::EXTRA_DATA_TYPE::kUsedMarkers);
            const bool reserved = extra && extra->HasType(RE::EXTRA_DATA_TYPE::kReservedMarkers);
            if ((!used && reference.GetMarkerUsed(0, true)) || (!used && !reserved && reference.GetMarkerUsed(0, false))) {
                return "GetMarkerUsed finds a marker in use that no one uses";
            }
            if (const auto* links = extra ? extra->GetByType<RE::ExtraLinkedRef>() : nullptr) {
                std::set<RE::BGSKeyword*> keywords;
                for (const auto& link : links->linkedRefs) {
                    // the first one of a keyword is the one the engine finds; a deleted one isn't given. A link kept by form
                    // ID leaves the pointer's upper half zero, and its reference may not be loaded.
                    const bool keptByID = links->transientRefs || (reinterpret_cast<std::uintptr_t>(link.ref) >> 32) == 0;
                    auto* target = keptByID ? RE::TESForm::GetFormByID<RE::TESObjectREFR>(link.refID) : link.ref;
                    if (keywords.insert(link.keyword).second && target && !target->IsDeleted()) {
                        ++seen[keptByID ? "links kept by ID" : "links"];
                        if (reference.GetLinkedRef(link.keyword) != target) {
                            return "ExtraLinkedRef names another reference than GetLinkedRef";
                        }
                    }
                }
            }
            if (const auto* radius = extra ? extra->GetByType<RE::ExtraRadius>() : nullptr) {
                ++seen["radii"];
                if (!std::isfinite(radius->radius) || std::abs(radius->radius) > 1e6f) {
                    return "ExtraRadius holds no radius";
                }
            }
            return {};
        }

        /**
         * The player's items by GetInventoryItem, and the equip indices of their race's slots.
         */
        std::string checkPlayer(Context& ctx, RE::PlayerCharacter& player)
        {
            if (!player.inventoryList) {
                return "the player has no inventory";
            }
            for (const auto& item : player.inventoryList->data) {
                if (player.GetInventoryItem(item.object) != &item) {
                    return "GetInventoryItem gives another item than the list has";
                }
            }
            const auto* race = player.GetVisualsRace();
            if (!race || race->equipSlotArray.empty()) {
                return "the player's race has no equip slots";
            }
            std::uint32_t same = 0;
            for (std::uint32_t i = 0; i < race->equipSlotArray.size(); ++i) {
                const auto index = player.GetEquipIndex(race->equipSlotArray[i].equipSlot).index;
                if (index != static_cast<std::uint32_t>(-1) && index >= race->equipSlotArray.size()) {
                    return std::format("GetEquipIndex gives {}", index);
                }
                same += index == i;
            }
            ctx.note("items", std::to_string(player.inventoryList->data.size()));
            ctx.note("equip slots found at their own index", std::format("{} of {}", same, race->equipSlotArray.size()));
            return same > 0 ? std::string{} : "GetEquipIndex finds no slot where the race has it";
        }

        /**
         * Lock levels and animation events, whose answers are known.
         */
        std::string checkLevelsAndEvents()
        {
            using enum RE::LOCK_LEVEL;
            for (const auto level : { kUnlocked, kEasy, kAverage, kHard, kVeryHard, kRequiresKey, kInaccessible, kTerminal, kBarred, kChained }) {
                if (RE::REFR_LOCK::IsInaccessible(level) != (level == kInaccessible || level == kBarred || level == kChained)) {
                    return std::format("IsInaccessible is wrong for {}", std::to_underlying(level));
                }
            }
            // the steps of iLockLevelMaxEasy to iLockLevelMaxVeryHard as the game has them
            for (const auto& [value, level] :
                std::initializer_list<std::pair<int, RE::LOCK_LEVEL>>{ { 1, kEasy }, { 25, kEasy }, { 50, kAverage }, { 75, kHard }, { 100, kVeryHard } }) {
                if (const auto found = RE::REFR_LOCK::NumericValueToEnum(value); found != level) {
                    return std::format("NumericValueToEnum({}) is {}", value, std::to_underlying(found));
                }
            }
            bool opens = false;
            bool closes = true;
            bool untouched = true;
            const bool knows = RE::BGSOpenCloseForm::IsOpenCloseEvent("Open", opens) && RE::BGSOpenCloseForm::IsOpenCloseEvent("Close", closes);
            if (!knows || !opens || closes || RE::BGSOpenCloseForm::IsOpenCloseEvent("FootLeft", untouched) || !untouched) {
                return "IsOpenCloseEvent misreads an event";
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (RE::BGSOpenCloseForm::IsOpenCloseForm(player->GetObjectReference()) || RE::BGSOpenCloseForm::IsOpenCloseForm(nullptr) ||
                RE::BGSOpenCloseForm::GetOpenState(player) != OpenState::kNone) {
                return "the player is something that opens";
            }
            return {};
        }

        /**
         * The data of every region: its ID is the one of its class, which the RTTI names.
         */
        std::string checkRegions(Context& ctx)
        {
            using enum RE::REGION_DATA_ID;
            const std::map<std::string, RE::REGION_DATA_ID> ids = {
                { "TESRegionDataObjects", kObjectsID },
                { "TESRegionDataWeather", kWeatherID },
                { "TESRegionDataMap", kMapID },
                { "TESRegionDataLandscape", kLandscapeID },
                { "TESRegionDataGrass", kGrassID },
                { "TESRegionDataSound", kSoundID },
            };
            std::map<std::string, int> regions;
            for (const auto* region : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESRegion>()) {
                // TESRegionDataList is a simple list of them, as its Find reads it
                const auto* list = region ? reinterpret_cast<const RE::BSSimpleList<RE::TESRegionData*>*>(region->dataList) : nullptr;
                if (!list) {
                    continue;
                }
                for (auto* entry : *list) {
                    if (!entry) {
                        continue;
                    }
                    const auto name = className(entry);
                    ++regions[name];
                    if (const auto id = ids.find(name); id == ids.end() || entry->GetID() != id->second || entry->priority > 100) {
                        return std::format("region {}: a {} of ID {} and priority {}", nameOf(*region), name, std::to_underlying(entry->GetID()), entry->priority);
                    }
                }
            }
            for (const auto& [name, count] : regions) {
                ctx.note(name, std::to_string(count));
            }
            return regions.empty() ? "no region has data" : std::string{};
        }

        /**
         * A primitive of one type: the engine's class, its radii, and a point inside and one outside.
         */
        std::string checkPrimitive(const RE::BGSPrimitive::PRIMITIVE_TYPE type, const std::string_view expected, const RE::NiPoint3& inside, const RE::NiPoint3& outside)
        {
            const RE::NiPoint3 radii(50.0f, 60.0f, 70.0f);
            const RE::NiColorA color(1.0f, 0.5f, 0.25f, 1.0f);
            auto* primitive = RE::BGSPrimitive::CreateAbstract(type, radii, color);
            if (!primitive) {
                return std::format("no {}", expected);
            }
            const auto name = className(primitive);
            const bool fits =
                name == expected && primitive->type == type && isClose(primitive->radii.x, radii.x, 0.01f) && primitive->IsInside(inside) && !primitive->IsInside(outside);
            const auto text =
                std::format("{} of type {}, radii {} {} {}", name, std::to_underlying(primitive->type.get()), primitive->radii.x, primitive->radii.y, primitive->radii.z);
            delete primitive;
            return fits ? std::string{} : std::format("a {} isn't as it was asked for: {}", expected, text);
        }

        std::string checkPrimitives()
        {
            using enum RE::BGSPrimitive::PRIMITIVE_TYPE;
            if (RE::BGSPrimitive::CreateAbstract(kNone, RE::NiPoint3(1.0f, 1.0f, 1.0f), RE::NiColorA(1.0f, 1.0f, 1.0f, 1.0f))) {
                return "there is a primitive of no type";
            }
            auto wrong = checkPrimitive(kBox, "BGSPrimitiveBox", { 45.0f, 55.0f, 65.0f }, { 0.0f, 0.0f, 75.0f });
            if (wrong.empty()) {
                wrong = checkPrimitive(kSphere, "BGSPrimitiveSphere", { 0.0f, 0.0f, 45.0f }, { 0.0f, 0.0f, 55.0f });
            }
            if (wrong.empty()) {
                wrong = checkPrimitive(kEllipsoid, "BGSPrimitiveEllipsoid", { 0.0f, 0.0f, 45.0f }, { 0.0f, 0.0f, 55.0f }); // a sphere of the x radius
            }
            return wrong;
        }

        /**
         * A place in the Commonwealth to its map and back.
         */
        std::string checkMap(Context& ctx)
        {
            auto* world = RE::TESForm::GetFormByID<RE::TESWorldSpace>(0x3C);
            if (!world) {
                return "there is no Commonwealth";
            }
            const RE::NiPoint3 place(1000.0f, -2000.0f, 300.0f);
            auto there = place;
            world->AdjustMapMarkerCoord(there, false);
            auto back = there;
            world->AdjustMapMarkerCoord(back, true);
            const auto& map = world->worldMapOffsetData;
            ctx.note("map", std::format("scale {}, offsets {} {} {}; {} {} {}", map.mapScale, map.mapOffsetX, map.mapOffsetY, map.mapOffsetZ, there.x, there.y, there.z));
            const auto scale = map.mapScale > 0.0f ? map.mapScale : 1.0f;
            const bool fits = distanceOf(back, place) <= 1.0f && isClose(there.z, place.z * scale + map.mapOffsetZ, 1.0f);
            return fits ? std::string{} : "AdjustMapMarkerCoord doesn't take a place there and back";
        }

        /**
         * The workshop nearby, found by status and by the tested FindNearestValidWorkshop. It is entered only where there is
         * none, which does nothing.
         */
        std::string checkWorkshop(Context& ctx)
        {
            using Status = RE::Workshop::StartWorkshopStatus;
            auto status = Status::kOk;
            auto* workshop = RE::Workshop::FindNearbyWorkshop(status);
            ctx.note("workshop", std::format("{}, status {}", workshop ? nameOf(*workshop) : "none", std::to_underlying(status)));
            if (workshop != RE::Workshop::FindNearestValidWorkshop(*RE::PlayerCharacter::GetSingleton()) || (workshop == nullptr) != (status == Status::kNoNearbyWorkshop)) {
                return "FindNearbyWorkshop gives another workshop, or the wrong status";
            }
            if (!workshop) {
                status = Status::kOk;
                if (RE::Workshop::StartNearbyWorkshop(status) || status != Status::kNoNearbyWorkshop) {
                    return "StartNearbyWorkshop finds a workshop where there is none";
                }
            }
            return {};
        }

        std::string checkFurniture(Context& ctx)
        {
            std::uint32_t flagged = 0;
            std::uint32_t ignored = 0;
            std::uint32_t count = 0;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>()) {
                if (!form) {
                    continue;
                }
                const bool hasFlag = (form->furnFlags >> 28 & 1) != 0;
                const bool ignores = form->ShouldIgnoreNavmeshObstacleCutting();
                ++count;
                flagged += hasFlag;
                ignored += ignores;
                if (hasFlag && !ignores) {
                    return std::format("furniture {} has the flag and doesn't count", nameOf(*form));
                }
            }
            ctx.note("furniture", std::format("{} of {} ignore obstacle cutting, {} by flag", ignored, count, flagged));
            return ignored > 0 && ignored < count ? std::string{} : "all or none of the furniture ignores obstacle cutting";
        }

        /**
         * The lock functions on a lock the probe made. Leaves it unlocked.
         */
        std::string checkLock(Context& ctx, RE::TESObjectREFR& reference)
        {
            if (reference.GetLock() || reference.GetLockLevel() != 0) {
                return "the new container has a lock";
            }
            auto* lock = reference.AddLock();
            if (!lock || reference.GetLock() != lock) {
                return "AddLock gives no lock";
            }
            const auto isLocked = [&] {
                return (lock->flags & std::to_underlying(RE::REFR_LOCK::Flags::kLocked)) != 0;
            };
            lock->baseLevel = 50;
            lock->flags = 0;
            lock->numTries = 0;
            lock->SetLocked(true);
            const auto step = lock->GetLockLevel(&reference);
            ctx.note("lock", std::format("level {}, step {}", lock->GetLevel(&reference), std::to_underlying(step)));
            if (!isLocked() || lock->GetLevel(&reference) != 50 || reference.GetLockLevel() != 50 || step != RE::REFR_LOCK::NumericValueToEnum(50)) {
                return "the lock's level isn't the 50 it was given";
            }
            if (lock->IsBroken()) {
                return "the lock is broken before a try";
            }
            lock->numTries = 2;
            if (!lock->IsBroken()) {
                return "the lock isn't broken after two tries";
            }
            lock->SetLocked(false);
            // unlocking forgets the tries, and leaves the level
            return !isLocked() && lock->numTries == 0 && lock->GetLevel(&reference) == 50 ? std::string{} : "the lock is still locked, or has another level";
        }

        /**
         * The container a probe has in the world, and where its test of opening and closing is.
         */
        struct OpenTest
        {
            enum class Phase
            {
                Place,
                Load,
                Opening,
                Closing,
                Snapping,
                AutoClosing
            };

            std::vector<RE::TESObjectCONT*> forms;
            std::size_t form = 0;
            RE::ObjectRefHandle handle;
            Phase phase = Phase::Place;
            std::uint32_t waited = 0;
            bool moved = false;
        };

        /**
         * The container forms to try: first those of loaded references that have an animation to open, then others of the
         * game's own files that have a sound for it.
         */
        std::vector<RE::TESObjectCONT*> findContainers()
        {
            constexpr std::size_t MAX_TRIES = 12;
            std::vector<RE::TESObjectCONT*> forms;
            const auto add = [&](RE::TESObjectCONT* form) {
                if (form && forms.size() < MAX_TRIES && std::ranges::find(forms, form) == forms.end()) {
                    forms.push_back(form);
                }
            };
            for (auto* reference : readReferences(*RE::TES::GetSingleton())) {
                auto* base = reference->GetObjectReference();
                if (base && base->Is(RE::ENUM_FORM_ID::kCONT) && reference->Get3D() && RE::BGSOpenCloseForm::HasOnlyOpenCloseAnims(reference)) {
                    add(static_cast<RE::TESObjectCONT*>(base));
                }
            }
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectCONT>()) {
                if (form && form->openSound && form->closeSound && form->GetFormID() < 0x01000000) {
                    add(form);
                }
            }
            return forms;
        }

        /**
         * Deletes the container the probe placed, if there is one.
         */
        void removeContainer(Context& ctx, OpenTest& test)
        {
            if (const auto reference = test.handle ? test.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            test.handle = {};
        }

        Step finish(Context& ctx, OpenTest& test, Step outcome)
        {
            removeContainer(ctx, test);
            return outcome;
        }

        /**
         * Places the next container to try in front of the player.
         */
        std::string placeContainer(Context& ctx, OpenTest& test)
        {
            constexpr float DISTANCE = 200.0f;
            if (test.form >= test.forms.size()) {
                return std::format("none of {} containers has an animation to open", test.forms.size());
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            auto position = player.data.location;
            position.x += std::sin(player.data.angle.z) * DISTANCE;
            position.y += std::cos(player.data.angle.z) * DISTANCE;
            auto& form = *test.forms[test.form++];
            test.handle = game::placeInWorld(form, position, 0.0f);
            const auto reference = test.handle ? test.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return std::format("container {} wasn't placed", nameOf(form));
            }
            ctx.ownRef(reference->GetFormID());
            return {};
        }

        /**
         * What the container's getters say before it was touched, and that it goes back to where it was placed.
         */
        std::string checkContainer(Context& ctx, RE::TESObjectREFR& reference)
        {
            auto& form = *static_cast<RE::TESObjectCONT*>(reference.GetObjectReference());
            ctx.note("container", nameOf(form));
            if (!RE::BGSOpenCloseForm::IsOpenCloseForm(&form) || reference.HasContainer() != static_cast<RE::TESContainer*>(&form)) {
                return "the container isn't taken for one";
            }
            if (!reference.CanBeMoved() || reference.IsMarker() || reference.IsActivationBlocked() || reference.IsDecalRef()) {
                return "the container is fixed, a marker, a decal or blocked";
            }
            if (form.forcedType && !reference.HasLocationRefType(form.forcedType)) {
                return "HasLocationRefType doesn't find the base form's";
            }
            for (auto* type : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocationRefType>()) {
                if (type && type != form.forcedType && reference.HasLocationRefType(type)) {
                    return "HasLocationRefType finds a type the new container hasn't";
                }
            }
            if (RE::BGSOpenCloseForm::GetOpenState(&reference) != OpenState::kClosed || RE::BGSOpenCloseForm::IsAnimating(&reference)) {
                return "the new container isn't closed and still";
            }
            const auto placed = reference.GetPosition();
            const bool hasStart = reference.extraList && reference.extraList->HasType(RE::EXTRA_DATA_TYPE::kStartingPosition);
            reference.SetLocationOnReference(placed + RE::NiPoint3(0.0f, 0.0f, 10.0f));
            reference.MoveToStartingLocation();
            const auto off = distanceOf(reference.GetPosition(), placed);
            reference.SetLocationOnReference(placed);
            ctx.note("starting place", hasStart ? "on record" : "none on record");
            return isClose(off, hasStart ? 0.0f : 10.0f, 1.0f) ? std::string{} : std::format("MoveToStartingLocation left it {} away", off);
        }

        /**
         * One frame of opening and closing: starts the next phase once the container is where this one takes it. Nothing
         * while it waits; an error text, or an empty one when all is done.
         */
        std::optional<std::string> advance(Context& ctx, OpenTest& test, RE::TESObjectREFR& reference)
        {
            using Phase = OpenTest::Phase;
            constexpr std::uint32_t MAX_FRAMES = 900;
            const auto state = RE::BGSOpenCloseForm::GetOpenState(&reference);
            const bool isAnimating = RE::BGSOpenCloseForm::IsAnimating(&reference);
            const bool opens = test.phase == Phase::Opening || test.phase == Phase::Snapping;
            test.moved = test.moved || (isAnimating && state == (opens ? OpenState::kOpening : OpenState::kClosing));
            if (isAnimating || state != (opens ? OpenState::kOpen : OpenState::kClosed)) {
                if (++test.waited <= MAX_FRAMES) {
                    return std::nullopt;
                }
                return std::format("phase {} is at state {} after {} frames", static_cast<int>(test.phase), std::to_underlying(state), MAX_FRAMES);
            }
            ctx.note(std::format("phase {}", static_cast<int>(test.phase)), std::format("{} frames, {}", test.waited, test.moved ? "animated" : "at once"));
            if (!test.moved && (test.phase == Phase::Opening || test.phase == Phase::Closing)) {
                return "it changed without its animation";
            }
            test.waited = 0;
            test.moved = false;
            switch (test.phase) {
            case Phase::Opening:
                test.phase = Phase::Closing;
                if (!RE::BGSOpenCloseForm::SetOpenState(&reference, false, false)) {
                    return "SetOpenState finds no animation to close it";
                }
                return std::nullopt;
            case Phase::Closing:
                test.phase = Phase::Snapping;
                RE::BGSOpenCloseForm::SetOpenState(&reference, true, true);
                return std::nullopt;
            case Phase::Snapping:
                test.phase = Phase::AutoClosing;
                RE::BGSOpenCloseForm::AutoCloseRef(&reference);
                return std::nullopt;
            default:
                return "";
            }
        }
    }

    // TES and the grid, and the walks of the loaded references against the cells' own lists
    REBENCH_PROBE("S13", "world-references", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TES, its grid and the player's cell fit each other, and the walks give the references the cells list, all and within a radius",
        },
        [](Context& ctx) -> Step {
            auto* tes = RE::TES::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto& cell = *player->GetParentCell();
            if (!tes || !tes->gridCells) {
                return Step::fail("there is no TES or no grid");
            }
            auto wrong = checkCells(ctx, *tes, cell);
            if (wrong.empty()) {
                wrong = checkCell(ctx, cell, player->GetPosition());
            }
            if (!wrong.empty()) {
                return Step::fail(std::move(wrong));
            }

            const auto expected = readReferences(*tes);
            References found;
            std::size_t calls = 0;
            tes->ForEachReference([&](RE::TESObjectREFR* reference) {
                ++calls;
                found.insert(reference);
                return ForEachResult::kContinue;
            });
            ctx.note("references", std::format("{} in {} calls, {} listed", found.size(), calls, expected.size()));
            if (found != expected || calls != found.size() || !found.contains(player)) {
                return Step::fail("ForEachReference doesn't give the references the cells list, each once");
            }
            std::size_t stopped = 0;
            const auto result = tes->ForEachReference([&](RE::TESObjectREFR*) {
                return ++stopped == 2 ? ForEachResult::kStop : ForEachResult::kContinue;
            });
            if (stopped != 2 || result != ForEachResult::kStop) {
                return Step::fail(std::format("a walk that was to stop after two went on to {}", stopped));
            }
            for (const float radius : { 300.0f, 1000.0f, 5000.0f }) {
                if (wrong = checkRange(ctx, *tes, expected, *player, radius); !wrong.empty()) {
                    return Step::fail(std::move(wrong));
                }
            }
            std::size_t own = 0;
            cell.ForEachReferenceInRange(player->GetPosition(), 1.0f, [&](const RE::TESObjectREFR* reference) {
                own += reference == player;
                return ForEachResult::kContinue;
            });
            return own == 1 ? Step::pass() : Step::fail("the cell's walk doesn't find the player where they are");
        });

    // Every loaded reference, read by the ported getters and by its record, flags and extra data
    REBENCH_PROBE("S13", "reference-getters", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description =
                "the getters of every loaded reference fit its base form, flags, place, lock and extra data; the player's items and equip slots are found where they are",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (player.GetDistanceFromReference(nullptr, true, true) < NO_DISTANCE || player.GetDistanceSqFromReference(nullptr, true, true, true) < NO_DISTANCE) {
                return Step::fail("no reference at all has a distance");
            }
            std::map<std::string, int> seen;
            const auto references = readReferences(*RE::TES::GetSingleton());
            for (auto* reference : references) {
                auto wrong = checkDistances(player, *reference);
                if (auto* base = reference->GetObjectReference(); base && wrong.empty()) {
                    wrong = checkBase(*reference, *base, seen);
                }
                if (wrong.empty()) {
                    wrong = checkGetters(*reference, seen);
                }
                if (!wrong.empty()) {
                    return Step::fail(std::format("{}: {}", nameOf(*reference), wrong));
                }
            }
            ctx.note("references", std::to_string(references.size()));
            for (const auto& [what, count] : seen) {
                ctx.note(what, std::to_string(count));
            }
            auto wrong = checkPlayer(ctx, player);
            return wrong.empty() ? Step::pass() : Step::fail(std::move(wrong));
        });

    // What needs no reference: lock levels, animation events, regions, primitives, the map, workshops, furniture
    REBENCH_PROBE("S13", "world-records", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "lock levels, open and close events, the regions' data by class, primitives, the map's coordinates, the workshop nearby and the furniture's flag",
        },
        [](Context& ctx) -> Step {
            auto wrong = checkLevelsAndEvents();
            if (wrong.empty()) {
                wrong = checkRegions(ctx);
            }
            if (wrong.empty()) {
                wrong = checkPrimitives();
            }
            if (wrong.empty()) {
                wrong = checkMap(ctx);
            }
            if (wrong.empty()) {
                wrong = checkWorkshop(ctx);
            }
            if (wrong.empty()) {
                wrong = checkFurniture(ctx);
            }
            return wrong.empty() ? Step::pass() : Step::fail(std::move(wrong));
        });

    // The cell's own updates, which the game runs again and again; the markers' culling is put back
    REBENCH_PROBE("S13", "cell-updates", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "UpdateAllRefsLoaded and UpdateAllDecals leave a loaded cell as it is, and SetCullCellMarkers culls and shows the same markers",
        },
        [](Context& ctx) -> Step {
            auto& cell = *RE::PlayerCharacter::GetSingleton()->GetParentCell();
            const auto* loaded = cell.loadedData;
            if (!loaded) {
                return Step::fail("the cell has no loaded data");
            }
            const auto count = cell.references.size();
            const bool wasLoaded = loaded->refsFullyLoaded;
            ctx.note("decals", std::to_string(loaded->decalRefs.size()));
            cell.UpdateAllRefsLoaded();
            cell.UpdateAllDecals();
            if (cell.loadedData != loaded || cell.references.size() != count || (wasLoaded && !loaded->refsFullyLoaded)) {
                return Step::fail("an update changed the cell");
            }

            std::map<RE::NiAVObject*, bool> culled;
            for (const auto& reference : cell.references) {
                if (auto* root = reference ? reference->Get3D() : nullptr) {
                    culled[root] = root->GetAppCulled();
                }
            }
            const auto countChanged = [&] {
                return std::ranges::count_if(culled, [](const auto& entry) {
                    return entry.first->GetAppCulled() != entry.second;
                });
            };
            cell.SetCullCellMarkers(true);
            const auto hidden = countChanged();
            cell.SetCullCellMarkers(false);
            const auto shown = countChanged();
            // they are all hidden or all shown, so the call that changed nothing is the one to end with
            cell.SetCullCellMarkers(hidden == 0);
            ctx.note("multibound markers with 3D", std::to_string(hidden + shown));
            if (countChanged() != 0) {
                return Step::fail("SetCullCellMarkers didn't put the markers back");
            }
            return hidden == 0 || shown == 0 ? Step::pass() : Step::fail("SetCullCellMarkers changes the same markers both ways");
        });

    // A container of the probe's own: locked and unlocked, then opened, closed, opened at once and left to close itself
    REBENCH_PROBE("S13", "container-lock-and-open", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 6000,
            .description = "a placed container takes a lock, opens and closes with its animation, opens at once and closes by itself, and its getters fit its record",
        },
        [](Context& ctx) -> Step {
            using Phase = OpenTest::Phase;
            constexpr std::uint32_t LOADING_FRAMES = 240;
            auto& test = ctx.state<OpenTest>();
            if (ctx.step() == 0) {
                test.forms = findContainers();
            }
            if (test.phase == Phase::Place) {
                if (auto wrong = placeContainer(ctx, test); !wrong.empty()) {
                    return finish(ctx, test, Step::fail(std::move(wrong)));
                }
                test.phase = Phase::Load;
                test.waited = 0;
                return Step::next();
            }
            const auto reference = test.handle ? test.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return finish(ctx, test, Step::fail("the container is gone"));
            }
            if (test.phase == Phase::Load) {
                if (!reference->Get3D() && ++test.waited <= LOADING_FRAMES) {
                    return Step::next();
                }
                if (!reference->Get3D() || !RE::BGSOpenCloseForm::HasOnlyOpenCloseAnims(reference.get())) {
                    removeContainer(ctx, test);
                    test.phase = Phase::Place;
                    return Step::next();
                }
                auto wrong = checkContainer(ctx, *reference);
                if (wrong.empty()) {
                    wrong = checkLock(ctx, *reference);
                }
                if (wrong.empty() && !RE::BGSOpenCloseForm::SetOpenState(reference.get(), true, false)) {
                    wrong = "SetOpenState finds no animation to open it";
                }
                if (!wrong.empty()) {
                    return finish(ctx, test, Step::fail(std::move(wrong)));
                }
                test.phase = Phase::Opening;
                test.waited = 0;
                return Step::next();
            }
            const auto done = advance(ctx, test, *reference);
            if (!done) {
                return Step::next();
            }
            return finish(ctx, test, done->empty() ? Step::pass() : Step::fail(*done));
        });
}
