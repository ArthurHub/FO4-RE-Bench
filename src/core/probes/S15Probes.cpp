// Slice S15: the HUD, the menus, the Pip-Boy's data model and Scaleform. Each probe checks what it calls through
// something else: the player's inventory, RTTI, the events the game sends, the menu's own movie.

#include <chrono>
#include <cmath>
#include <ranges>

#include "core/common/CommonUtils.h"
#include "core/game/Equipping.h"
#include "core/game/Inventory.h"
#include "core/game/MapMarkers.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

#ifdef ENABLE_FALLOUT_VR
#include "../../../external/FO4-CommonFramework/external/openvr/openvr.h"
#endif

namespace re_bench::probe
{
    namespace
    {
        namespace game = f4cf::game;

        /**
         * What is wrong with an object whose class must be the named one by RTTI, or a class whose name holds it.
         */
        std::optional<std::string> wrongClass(const std::string_view what, const void* object, const std::string_view expected)
        {
            const auto rtti = re::rttiName(object);
            if (rtti && (rtti->name == expected || rtti->name.contains(expected))) {
                return std::nullopt;
            }
            return std::format("{} is {}, not {}", what, rtti ? rtti->name : "no object", expected);
        }

        template <class T>
        RE::Scaleform::Ptr<T> openMenu()
        {
            const auto ui = RE::UI::GetSingleton();
            return ui->GetMenuOpen<T>() ? ui->GetMenu<T>() : nullptr;
        }

        /**
         * A primitive value of the data model as a number, by the type it says it has; none for an object, array or text.
         */
        std::optional<double> number(RE::PipboyValue* a_value)
        {
            using Type = RE::PipboyValue::SERIALIZATION_DATA_TYPE;
            if (!a_value) {
                return std::nullopt;
            }
            switch (a_value->GetType()) {
            case Type::kBool:
                return static_cast<RE::PipboyPrimitiveValue<bool>*>(a_value)->value ? 1.0 : 0.0;
            case Type::kInt8:
                return static_cast<RE::PipboyPrimitiveValue<std::int8_t>*>(a_value)->value;
            case Type::kUint8:
                return static_cast<RE::PipboyPrimitiveValue<std::uint8_t>*>(a_value)->value;
            case Type::kInt32:
                return static_cast<RE::PipboyPrimitiveValue<std::int32_t>*>(a_value)->value;
            case Type::kUint32:
                return static_cast<RE::PipboyPrimitiveValue<std::uint32_t>*>(a_value)->value;
            case Type::kFloat:
                return static_cast<RE::PipboyPrimitiveValue<float>*>(a_value)->value;
            default:
                return std::nullopt;
            }
        }

        std::optional<double> member(const RE::PipboyObject* a_object, const char* a_name)
        {
            return a_object ? number(a_object->GetMember(a_name)) : std::nullopt;
        }

        RE::PipboyArray* arrayMember(const RE::PipboyObject* a_object, const char* a_name)
        {
            auto* value = a_object ? a_object->GetMember(a_name) : nullptr;
            return value && value->GetType() == RE::PipboyValue::SERIALIZATION_DATA_TYPE::kArray ? static_cast<RE::PipboyArray*>(value) : nullptr;
        }

        /**
         * A vanilla weapon the player has none of, given for the probe, which takes it away again.
         */
        RE::TESObjectWEAP* giveWeapon()
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            // the laser gun first: S4's probes need the 10mm pistol or the pipe gun to be the player's none of
            for (const RE::TESFormID id : { 0x9983Bu, 0x24F55u, 0x4822u }) {
                auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                if (weapon && player.GetInventoryObjectCount(weapon) == 0) {
                    return game::addToInventory(player, *weapon, 1) > 0 ? weapon : nullptr;
                }
            }
            return nullptr;
        }

        /**
         * The rows of the Pip-Boy's inventory whose formID is the form's.
         */
        std::vector<RE::PipboyObject*> rowsOf(const RE::PipboyInventoryData& a_data, const RE::TESForm& a_form)
        {
            std::vector<RE::PipboyObject*> rows;
            for (auto* row : a_data.sortedItems) {
                if (member(row, "formID") == static_cast<double>(a_form.GetFormID())) {
                    rows.push_back(row);
                }
            }
            return rows;
        }

        /**
         * Keeps the events a global source sends.
         */
        template <class Event>
        class Events final : public RE::BSTEventSink<Event>
        {
        public:
            explicit Events(RE::BSTEventSource<Event>* a_source)
                : _source(a_source)
            {
                if (_source) {
                    _source->RegisterSink(this);
                }
            }

            ~Events() override
            {
                if (_source) {
                    _source->UnregisterSink(this);
                }
            }

            RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
            {
                seen.push_back(a_event);
                return RE::BSEventNotifyControl::kContinue;
            }

            std::vector<Event> seen;

        private:
            RE::BSTEventSource<Event>* _source;
        };
    }

    // --- the Pip-Boy's data model, with the menu open

    /**
     * The data groups are of their classes by RTTI, each group's place in dataGroups is its member, and the rows of the
     * inventory, by formID and count, are the player's items.
     */
    static std::optional<std::string> wrongDataModel(Context& ctx, RE::PipboyDataManager& manager)
    {
        const std::tuple<const char*, RE::PipboyDataGroup*> groups[]{
            { "PipboyStatsData", &manager.statsData },
            { "PipboySpecialData", &manager.specialData },
            { "PipboyPerksData", &manager.perksData },
            { "PipboyInventoryData", &manager.inventoryData },
            { "PipboyQuestData", &manager.questData },
            { "PipboyWorkshopData", &manager.workshopData },
            { "PipboyLogData", &manager.logData },
            { "PipboyMapData", &manager.mapData },
            { "PipboyRadioData", &manager.radioData },
            { "PipboyPlayerInfoData", &manager.playerInfoData },
            { "PipboyStatusData", &manager.statusData },
        };
        for (const auto& [name, group] : groups) {
            if (const auto wrong = wrongClass(name, group, name)) {
                return wrong;
            }
            if (std::ranges::find(manager.dataGroups, group) == std::end(manager.dataGroups)) {
                return std::format("{} isn't in dataGroups", name);
            }
        }
        if (const auto wrong = wrongClass("rootObject", &manager.rootObject, "PipboyObject")) {
            return wrong;
        }
        if (!manager.rootObject.GetMember("Inventory") || !manager.rootObject.GetMember("PlayerInfo")) {
            return "the root object has no Inventory or PlayerInfo";
        }

        auto& player = *RE::PlayerCharacter::GetSingleton();
        std::map<RE::TESFormID, double> counts;
        for (auto* row : manager.inventoryData.sortedItems) {
            const auto form = member(row, "formID");
            const auto count = member(row, "count");
            if (!form || !count) {
                return "a row has no formID or count";
            }
            counts[static_cast<RE::TESFormID>(*form)] += *count;
        }
        for (const auto& [id, count] : counts) {
            const auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(id);
            const auto owned = object ? player.GetInventoryObjectCount(object) : 0;
            if (!object || static_cast<double>(owned) < count) {
                return std::format("the rows have {} of {:08X}, the player {}", count, id, owned);
            }
        }
        ctx.note("rows", std::format("{} rows of {} forms", manager.inventoryData.sortedItems.size(), counts.size()));
        return std::nullopt;
    }

    /**
     * The given weapon's row: its item card made, added to and made again; the list sorted; then the weapon is made a
     * favorite, used and dropped. The weapon the player held is equipped again.
     */
    static std::optional<std::string> wrongInventoryCalls(Context& ctx, RE::PipboyMenu& menu, RE::TESObjectWEAP& weapon)
    {
        using Sort = RE::PipboyInventoryData::SORT_ON_FIELD;
        auto& data = RE::PipboyDataManager::GetSingleton()->inventoryData;
        auto& player = *RE::PlayerCharacter::GetSingleton();
        const auto rows = rowsOf(data, weapon);
        if (rows.size() != 1) {
            return std::format("the given weapon has {} rows", rows.size());
        }
        auto* row = rows.front();
        const auto handle = member(row, "HandleID");
        const auto* item = handle ? RE::BGSInventoryInterface::GetSingleton()->RequestInventoryItem(static_cast<std::uint32_t>(*handle)) : nullptr;
        if (!item || item->object != &weapon) {
            return "the row's HandleID isn't the weapon's item";
        }

        const auto* entry0 = data.GetMergeableStackEntry(item, item->stackData.get());
        if (!entry0 || entry0->linkedObject != row || !data.IsUIMergeableStack(item->stackData.get(), item->stackData.get())) {
            return "GetMergeableStackEntry doesn't give the weapon's row, or a stack isn't mergeable with itself";
        }
        data.LockDataGroup();
        data.PopulateItemCardInfo(item, item->stackData.get(), row);
        auto* card = arrayMember(row, "itemCardInfoList");
        if (!card || card->elements.empty()) {
            data.UnlockDataGroup();
            return "PopulateItemCardInfo made no card";
        }
        const auto before = card->elements.size();
        const auto* valued = data.AddItemCardInfoEntry("$REBench", 4.5f, *card);
        const bool valuedLast = valued && !card->elements.empty() && valued == card->elements.back();
        auto* entry = data.BaseAddItemCardInfoEntry("$REBenchBase", *card);
        const auto added = card->elements.size() - before;
        const auto value = card->elements.size() >= 2 ? member(static_cast<RE::PipboyObject*>(card->elements[card->elements.size() - 2]), "value") : std::nullopt;
        data.RepopulateItemCardOnSection(RE::ENUM_FORM_ID::kWEAP);
        card = arrayMember(row, "itemCardInfoList");
        data.QueueItemCardRepopulate(RE::ENUM_FORM_ID::kMISC);
        const bool queued = data.queuedRepopulateCategories.contains(RE::ENUM_FORM_ID::kMISC);
        data.UnlockDataGroup();
        ctx.note("card", std::format("{} entries, 2 added, then {}", before, card ? card->elements.size() : 0));
        if (added != 2 || !valuedLast || !entry || entry != card->elements.back() && card->elements.size() == before + 2 || !value ||
            !common::fEqual(static_cast<float>(*value), 4.5f)) {
            return "the entries added to the card aren't there";
        }
        if (!card || card->elements.size() != before) {
            return "RepopulateItemCardOnSection didn't make the card again";
        }
        if (!queued) {
            return "QueueItemCardRepopulate queued nothing";
        }

        const std::vector<RE::PipboyObject*> unsorted(data.sortedItems.begin(), data.sortedItems.end());
        for (const auto field : { Sort::kValue, Sort::kWeight, Sort::kAlphabetically }) {
            data.SortItems(field);
            if (member(data.inventoryObject, "sortMode") != static_cast<double>(std::to_underlying(field))) {
                return std::format("sortMode isn't {} after SortItems", std::to_underlying(field));
            }
            if (!std::ranges::is_permutation(unsorted, data.sortedItems)) {
                return "SortItems lost or added rows";
            }
        }
        RE::PipboyInventoryMenu::SortItems(0);
        const auto next = member(data.inventoryObject, "sortMode");
        ctx.note("sorted for the weapons' tab by", next ? std::to_string(*next) : "nothing");
        if (!next || *next == static_cast<double>(std::to_underlying(Sort::kAlphabetically))) {
            return "PipboyInventoryMenu::SortItems didn't move on from sorting alphabetically";
        }

        auto* favorites = RE::FavoritesManager::GetSingleton();
        const auto slot = std::ranges::find(favorites->storedFavTypes, nullptr) - std::begin(favorites->storedFavTypes);
        const auto index = std::ranges::find(data.sortedItems, row) - data.sortedItems.begin();
        if (slot < 12) {
            menu.inventoryMenuObj.SetQuickkey(static_cast<std::int32_t>(index), static_cast<std::int32_t>(slot));
            ctx.note("favorite", std::format("slot {}", slot));
            if (favorites->storedFavTypes[slot] != &weapon) {
                return "SetQuickkey didn't make the weapon the slot's favorite";
            }
            // the row says which slot it is the favorite of; the slot's 3D is queued from it
            favorites->QueueBufferedGeometry(static_cast<std::int32_t>(slot));
            const auto* loaded = favorites->bufferedFavGeometries[slot].get();
            std::size_t others = 0;
            for (std::size_t i = 0; i < 12; ++i) {
                if (!favorites->storedFavTypes[i]) {
                    favorites->QueueBufferedGeometry(static_cast<std::int32_t>(i));
                    others += favorites->bufferedFavGeometries[i] != nullptr;
                }
            }
            ctx.note("QueueBufferedGeometry",
                std::format("the row's favorite {}, its 3D queued {}, that of {} empty slots", member(row, "favorite").value_or(-99.0), loaded != nullptr, others));
            if (!loaded || others) {
                return "QueueBufferedGeometry didn't queue the weapon's 3D, or one for an empty slot";
            }
            favorites->ClearCurrentAmmoCount();
            if (!favorites->UseQuickkeyItem(static_cast<std::uint32_t>(slot))) {
                return "UseQuickkeyItem didn't use the favorite";
            }
        }

        bool used = false;
        bool equipped = false;
        RE::PipboyInventoryMenu::UseItem(static_cast<std::uint32_t>(*handle), 0, used, equipped);
        ctx.note("UseItem", std::format("used {}, equipped {}", used, equipped));
        if (!used) {
            return "UseItem didn't use the weapon";
        }
        const RE::BSTArray<std::uint32_t> stacks{ 0 };
        RE::PipboyInventoryMenu::DropItem(static_cast<std::uint32_t>(*handle), stacks, 1);
        if (player.GetInventoryObjectCount(&weapon) != 0) {
            return "DropItem left the weapon in the inventory";
        }
        return std::nullopt;
    }

    /**
     * UpdateCarryWeightData writes the weights again after the model's are spoiled; the player's weight agrees.
     */
    static std::optional<std::string> wrongCarryWeight(Context& ctx, RE::PipboyPlayerInfoData& info)
    {
        auto* weight = info.playerInfoObject ? info.playerInfoObject->GetMember("CurrWeight") : nullptr;
        if (!weight || weight->GetType() != RE::PipboyValue::SERIALIZATION_DATA_TYPE::kFloat) {
            return "PlayerInfo has no CurrWeight";
        }
        auto& current = static_cast<RE::PipboyPrimitiveValue<float>*>(weight)->value;
        current = -1.0f;
        info.UpdateCarryWeightData();
        const float player = RE::PlayerCharacter::GetSingleton()->GetWeightInContainer();
        ctx.note("weight", std::format("{} of {}, the player {}", current, member(info.playerInfoObject, "MaxWeight").value_or(-1.0), player));
        return std::fabs(current - player) < 1.0f ? std::nullopt : std::optional<std::string>("CurrWeight isn't the player's weight after UpdateCarryWeightData");
    }

    // runMenuScene keeps its own state in the context, so the scene's lives here
    struct InventoryScene
    {
        RE::TESObjectWEAP* weapon = nullptr;
        RE::TESObjectWEAP* held = nullptr; // the player's own, equipped again once the menu is gone
    };

    static InventoryScene inventoryScene;

    static Step checkPipboyInventory(Context& ctx)
    {
        const auto menu = openMenu<RE::PipboyMenu>();
        auto* manager = RE::PipboyDataManager::GetSingleton();
        if (!menu || !manager) {
            return Step::fail("PipboyMenu isn't open");
        }
        if (const auto wrong = wrongDataModel(ctx, *manager)) {
            return Step::fail(*wrong);
        }
        if (const auto wrong = wrongCarryWeight(ctx, manager->playerInfoData)) {
            return Step::fail(*wrong);
        }
        menu->statsMenuObj.UpdateActiveEffects();
        auto* weapon = inventoryScene.weapon;
        if (const auto wrong = weapon ? wrongInventoryCalls(ctx, *menu, *weapon) : std::optional<std::string>("no weapon was given")) {
            return Step::fail(*wrong);
        }
        return Step::pass();
    }

    REBENCH_PROBE("S15", "pipboy-inventory", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "gives a weapon and opens the Pip-Boy: the data groups by RTTI, the rows against the inventory, the weapon's card made and added to, sorting, "
                           "carry weight, then the weapon made a favorite, used and dropped",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = "PipboyMenu",
                    .open = [](Context&) -> std::optional<std::string> {
                        const auto held = game::getHeldWeapon(*RE::PlayerCharacter::GetSingleton());
                        inventoryScene.held = held ? held->weapon : nullptr;
                        inventoryScene.weapon = giveWeapon();
                        return re::showMenu("PipboyMenu");
                    },
                    .check = checkPipboyInventory,
                    .cleanup =
                        [](Context&) {
                            // the menu's own equips are done by now: the player's weapon goes back in the hand
                            auto& player = *RE::PlayerCharacter::GetSingleton();
                            if (inventoryScene.held && inventoryScene.held != inventoryScene.weapon) {
                                if (const auto own = game::getInventoryStacks(player, *inventoryScene.held); !own.empty()) {
                                    game::equipStack(player, own.front());
                                }
                            }
                        } });
        });

    /**
     * RefreshMapMarkers sends TravelMarkerStateChange for each of the player's markers with the index it is given; a
     * fast travel target's handle is the one the map keeps for it, and its marker has a name.
     */
    static Step checkPipboyMap(Context& ctx)
    {
        const auto menu = openMenu<RE::PipboyMenu>();
        if (!menu) {
            return Step::fail("PipboyMenu isn't open");
        }
        auto& map = RE::PipboyDataManager::GetSingleton()->mapData;
        auto& player = *RE::PlayerCharacter::GetSingleton();
        constexpr std::uint32_t MARKER = 0x5EB15;
        {
            Events<RE::TravelMarkerStateChange::Event> events(RE::TravelMarkerStateChange::GetEventSource());
            menu->RefreshMapMarkers(MARKER);
            ctx.note("markers", std::format("{} of the player's, {} events", player.currentMapMarkers.size(), events.seen.size()));
            if (events.seen.size() > player.currentMapMarkers.size() || std::ranges::any_of(events.seen, [](const auto& event) {
                    return event.selectedMarkerIndex != MARKER;
                })) {
                return Step::fail("RefreshMapMarkers sent other events than the player's markers");
            }
        }
        std::uint32_t named = 0;
        for (const auto& [id, handle] : map.travelLocationRefrHandles) {
            if (map.GetTravelLocationRefr(id) != handle) {
                return Step::fail(std::format("GetTravelLocationRefr({}) isn't the map's handle", id));
            }
            const auto marker = handle.get();
            auto* data = marker ? marker->GetMapMarkerData() : nullptr;
            const char* name = data ? data->GetLocationName() : nullptr;
            named += name && *name ? 1 : 0;
        }
        ctx.note("travel targets", std::format("{}, {} named", map.travelLocationRefrHandles.size(), named));
        if (map.GetTravelLocationRefr(0xFFFFFFF0u)) {
            return Step::fail("GetTravelLocationRefr found a target that isn't there");
        }
        if (!map.travelLocationRefrHandles.empty() && named == 0) {
            return Step::fail("no travel target's marker has a name");
        }
        for (const char* scope : { "World", "Local" }) {
            auto* object = map.mapObject ? map.mapObject->GetMember<RE::PipboyObject>(scope) : nullptr;
            auto* quests = arrayMember(object, "Quests");
            if (!quests) {
                continue;
            }
            const bool local = *scope == 'L';
            auto& markers = local ? map.localQuestMarkers : map.worldQuestMarkers;
            map.LockDataGroup();
            map.UpdateQuestMarkers(*quests, markers, local ? RE::MapMarker::MARKER_SCOPE::kLocal : RE::MapMarker::MARKER_SCOPE::kWorld, player.data.location.z);
            map.UnlockDataGroup();
            ctx.note(std::string(scope), std::format("{} quest markers, {} entries", markers.size(), quests->elements.size()));
            if (quests->elements.size() < markers.size()) {
                return Step::fail("UpdateQuestMarkers left markers without entries");
            }
        }
        return Step::pass();
    }

    REBENCH_PROBE("S15", "pipboy-map", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description =
                "opens the Pip-Boy: RefreshMapMarkers sends the player's markers, GetTravelLocationRefr gives the map's handles, UpdateQuestMarkers fills the quest arrays",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = "PipboyMenu",
                    .open =
                        [](Context& context) {
                            // a fresh game knows no places: make some fast travel targets first
                            std::uint32_t revealed = 0;
                            for (const auto& marker : game::getMapMarkers()) {
                                if (revealed < 8 && !marker.hidden && !marker.fastTravel && !marker.name.empty()) {
                                    revealed += game::revealMapMarker(*marker.reference, true) == game::MapMarkerReveal::Revealed ? 1 : 0;
                                }
                            }
                            context.note("revealed", std::to_string(revealed));
                            return re::showMenu("PipboyMenu");
                        },
                    .check = checkPipboyMap });
        });

    /**
     * Values made by the mod go into an object of the data model and are found again by name, replaced, and taken out.
     */
    REBENCH_PROBE("S15", "pipboy-values", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "made values (uint, bool, text) are added to the data model's root object, found by name with their types, replaced and removed",
        },
        [](Context& ctx) -> Step {
            auto& root = RE::PipboyDataManager::GetSingleton()->rootObject;
            const RE::BSFixedString name{ "REBenchProbe" };
            auto* first = new RE::PipboyPrimitiveValue<std::uint32_t>(42, &root);
            auto* text = new RE::PipboyPrimitiveValue<RE::BSFixedString>("bench", &root);
            // the RTTI's name of a template instance may stay decorated: ?$PipboyPrimitiveValue@I@@
            if (const auto wrong = wrongClass("PipboyPrimitiveValue<uint32>", first, "PipboyPrimitiveValue<unsigned int>");
                wrong && wrongClass("PipboyPrimitiveValue<uint32>", first, "PipboyPrimitiveValue@I@")) {
                return Step::fail(*wrong);
            }
            const auto firstID = first->id;
            root.AddMember(name, first);
            const bool found = root.GetMember(name) == first && number(first) == 42.0 && first->GetType() == RE::PipboyValue::SERIALIZATION_DATA_TYPE::kUint32;
            auto* second = new RE::PipboyPrimitiveValue<bool>(true, &root);
            root.AddMember(name, second);
            const bool replaced = root.GetMember(name) == second && number(second) == 1.0;
            root.AddMember("REBenchProbeText", text);
            const bool isText = root.GetMember("REBenchProbeText")->GetType() == RE::PipboyValue::SERIALIZATION_DATA_TYPE::kString;
            ctx.note("ids", std::format("{} then {}", firstID, second->id));
            for (const auto* key : { "REBenchProbe", "REBenchProbeText" }) {
                if (auto* value = root.GetMember(key)) {
                    root.memberMap.erase(key);
                    delete value;
                }
            }
            if (!found || second->id == firstID) {
                return Step::fail("the added value isn't found by its name, or the ID wasn't the next");
            }
            return replaced && isText ? Step::pass() : Step::fail("the value of a name wasn't replaced, or the text isn't one");
        });

    // --- the HUD

    REBENCH_PROBE("S15", "hud-widgets", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "every widget of HUDMenu is a HUDComponentBase: its display state, modes and the slot that reads canBeVisible agree (VR's HUDMenu has none)",
        },
        [](Context& ctx) -> Step {
            const auto hud = openMenu<RE::HUDMenu>();
            if (!hud) {
                return Step::fail("HUDMenu isn't open");
            }
            std::uint32_t checked = 0;
            std::uint32_t visible = 0;
            for (const auto& object : hud->hudObjects) {
                auto* widget = object.get();
                // a polymorphic object of the game's (the classes' names vary: HUD*, FlashVaultBoyCondition, ExplosiveIndicators)
                if (!widget || !re::rttiName(widget)) {
                    return Step::fail("a widget has no RTTI");
                }
                const auto state = std::to_underlying(widget->displayState.get());
                if (state > 3 || widget->hudModes.validHUDModes.size() > 64 || !std::isfinite(widget->fadeRate) || widget->fadeRate < 0.0f) {
                    return Step::fail(std::format("{} reads wrong: state {}, {} modes, fade rate {}",
                        re::rttiName(widget)->name,
                        state,
                        widget->hudModes.validHUDModes.size(),
                        widget->fadeRate));
                }
                if (widget->CanBeVisibleInHUDMode() != widget->hudModes.canBeVisible) {
                    return Step::fail("slot 8 doesn't read hudModes.canBeVisible");
                }
                visible += widget->CanBeVisible() ? 1 : 0;
                ++checked;
            }
            ctx.note("widgets", std::format("{}, {} can be visible", checked, visible));
            if (REL::Module::IsVR()) {
                // VR's HUDMenu constructor (0x12FB770) makes no widgets: the world-space menus hold the HUD
                return checked == 0 ? Step::pass("VR: HUDMenu has no widgets, as its constructor makes none") : Step::fail("VR's HUDMenu has widgets");
            }
            return checked > 5 ? Step::pass() : Step::fail("HUDMenu has hardly any widgets");
        });

    REBENCH_PROBE("S15", "hud-colors", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description =
                "the HUD's color is the iHUDColor settings' (out of power armor), its background a darker one; SetGameColors runs; a point ahead of the camera is on the screen",
        },
        [](Context& ctx) -> Step {
            const auto color = RE::HUDMenuUtils::GetGameplayHUDColor();
            const auto background = RE::HUDMenuUtils::GetGameplayHUDBackgroundColor();
            ctx.note("color", std::format("{} {} {}, background {} {} {}", color.r, color.g, color.b, background.r, background.g, background.b));
            const auto channel = [](const char* name) {
                const auto setting = RE::GetINISetting(name);
                return setting ? setting->GetInt() / 255.0f : -1.0f;
            };
            const bool inPowerArmor = RE::PowerArmor::PlayerInPowerArmor();
            if (!inPowerArmor && (std::fabs(color.r - channel("iHUDColorR:Interface")) > 0.01f || std::fabs(color.g - channel("iHUDColorG:Interface")) > 0.01f)) {
                return Step::fail("GetGameplayHUDColor isn't iHUDColorR/G");
            }
            if (background.r > color.r + 0.001f || background.g > color.g + 0.001f || background.b > color.b + 0.001f) {
                return Step::fail("the background color is lighter than the color");
            }
            RE::GameUIModel::GetSingleton()->SetGameColors();

            // a point ahead of the world's camera, along the ray through the middle of its view
            auto* camera = RE::Main::WorldRootCamera();
            if (!camera) {
                return Step::fail("there is no world camera");
            }
            RE::NiPoint3 origin;
            RE::NiPoint3 direction;
            camera->ViewPointToRay(0.0f, 0.0f, origin, direction);
            const RE::NiPoint3 ahead = origin + direction * 500.0f;
            constexpr float UNSET = -9.0f;
            RE::NiPoint3 screen{ UNSET, UNSET, UNSET };
            RE::HUDMenuUtils::WorldPtToScreenPt3(ahead, screen);
            ctx.note("ahead on the screen", std::format("{:.3f} {:.3f} {:.3f}", screen.x, screen.y, screen.z));
            if (common::fEqual(screen.x, UNSET) && common::fEqual(screen.y, UNSET)) {
                // it does nothing while the HUD has stored no camera (VR: the flag 870940 stays false)
                if (!REL::Module::IsVR()) {
                    return Step::fail("WorldPtToScreenPt3 found no camera");
                }
                ctx.note("WorldPtToScreenPt3", "left the point: no HUD camera on VR");
            } else if (!std::isfinite(screen.x) || screen.x < 0.2f || screen.x > 0.8f || screen.y < 0.2f || screen.y > 0.8f) {
                return Step::fail("a point ahead of the camera isn't near the middle of the screen");
            }
            return Step::pass();
        });

    REBENCH_PROBE("S15", "notifications", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the message types are told apart by their HDT_ names; a NotificationInfo made from an event takes its title, sound and time",
        },
        [](Context& ctx) -> Step {
            const std::tuple<const char*, bool, bool, bool> types[]{
                { "HDT_QUEST_ADDED", true, false, false },
                { "HDT_QUEST_FAILED", true, false, false },
                { "HDT_OBJECTIVE_COMPLETED", false, true, false },
                { "HDT_LOCATION_DISCOVERED", false, false, true },
                { "HDT_SHOW_SUBTITLE", false, false, false },
            };
            for (const auto& [name, quest, objective, location] : types) {
                const RE::BSFixedString type{ name };
                if (RE::nsHUDNotifications::IsQuestNotification(type) != quest || RE::nsHUDNotifications::IsObjectiveNotification(type) != objective ||
                    RE::nsHUDNotifications::IsLocationDiscoveredNotification(type) != location) {
                    return Step::fail(std::format("{} is taken for another type", name));
                }
            }
            RE::HUDNotificationEvent event{};
            event.messageType = "HDT_QUEST_ADDED";
            event.messageTitle = "RE Bench quest";
            const RE::nsHUDTypes::NotificationInfo info{ event };
            ctx.note("info",
                std::format("'{}' '{}' sound '{}', {} ms", info.title.c_str(), info.prefix.c_str(), info.soundName.c_str(), info.waitTime.endTime - info.waitTime.startTime));
            if (info.title != event.messageTitle || info.messageType != event.messageType || info.quest || info.soundName.empty() ||
                info.waitTime.endTime <= info.waitTime.startTime) {
                return Step::fail("the NotificationInfo doesn't have the event's text, a sound and a time");
            }
            return Step::pass();
        });

    // --- messages, menus, Scaleform

    /**
     * Counts the presses of a box's buttons.
     */
    class ButtonCallback final : public RE::IMessageBoxCallback
    {
    public:
        void operator()(std::uint8_t a_button) override
        {
            pressed = a_button;
        }

        std::int32_t pressed = -1;
    };

    REBENCH_PROBE("S15", "queued-message", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "QueueMessage shows a box with the probe's text and three buttons; the probe closes it",
        },
        [](Context& ctx) -> Step {
            constexpr auto TEXT = "RE Bench: queued message";
            struct State
            {
                std::uint32_t phase = 0;
                std::string wrong;
            };
            auto& state = ctx.state<State>();
            const auto ui = RE::UI::GetSingleton();
            const bool isOpen = ui->GetMenuOpen<RE::MessageBoxMenu>();
            switch (state.phase) {
            case 0: {
                if (isOpen) {
                    return Step::fail("a message box is already open");
                }
                RE::BSScrapArray<RE::BSStringT<char>> buttons;
                for (const auto* text : { "One", "Two", "Three" }) {
                    RE::BSStringT<char> button;
                    button.Set(text, 0);
                    buttons.push_back(button);
                }
                RE::BSTSmartPointer<RE::IMessageBoxCallback> callback{ new ButtonCallback() };
                RE::MessageMenuManager::GetSingleton()->QueueMessage("RE Bench", TEXT, callback.get(), RE::WARNING_TYPES::kDefault, &buttons);
                state.phase = 1;
                return Step::next();
            }
            case 1: {
                if (!isOpen) {
                    return ctx.frame() < 300 ? Step::next() : Step::fail("the box didn't open");
                }
                const auto* message = ui->GetMenu<RE::MessageBoxMenu>()->GetCurrentMessage();
                if (!message || std::string_view(message->bodyText.c_str()) != TEXT || message->buttonText.size() != 3) {
                    state.wrong = "the box isn't the queued one, with three buttons";
                }
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                state.phase = 2;
                return Step::next();
            }
            default:
                if (isOpen) {
                    return Step::next();
                }
                return state.wrong.empty() ? Step::pass() : Step::fail(state.wrong);
            }
        });

    REBENCH_PROBE("S15", "scaleform-values", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "in HUDMenu's movie: an object and an array made, set and read back; an item card filled by PopulateItemCardInfo_Helper; names checked by IsNameValid",
        },
        [](Context& ctx) -> Step {
            // HUDMenu's movie, else that of another open menu: VR's HUDMenu has none
            const auto hud = openMenu<RE::HUDMenu>();
            RE::Scaleform::GFx::Movie* movie = hud ? hud->uiMovie.get() : nullptr;
            for (const auto& menu : RE::UI::GetSingleton()->menuStack) {
                if (!movie && menu && menu->uiMovie) {
                    movie = menu->uiMovie.get();
                    const auto name = re::rttiName(menu.get());
                    ctx.note("movie of", name ? name->name : "?");
                }
            }
            if (!movie) {
                return Step::fail("no open menu has a movie");
            }
            RE::Scaleform::GFx::Value object;
            movie->CreateObject(&object);
            object.SetMember("number", 4.5);
            object.SetMember("text", "bench");
            RE::Scaleform::GFx::Value list;
            movie->CreateArray(&list);
            list.PushBack(object);
            list.PushBack(RE::Scaleform::GFx::Value(7));
            movie->SetVariable("root.REBenchProbe", list);
            RE::Scaleform::GFx::Value back;
            RE::Scaleform::GFx::Value element;
            RE::Scaleform::GFx::Value number;
            if (!movie->GetVariable(&back, "root.REBenchProbe") || !back.IsArray() || back.GetArraySize() != 2 || !back.GetElement(0, &element) ||
                !element.GetMember("number", &number) || !number.IsNumber() || !common::fEqual(static_cast<float>(number.GetNumber()), 4.5f)) {
                return Step::fail("the array set in the movie doesn't read back");
            }

            auto& player = *RE::PlayerCharacter::GetSingleton();
            RE::Scaleform::GFx::Value card;
            movie->CreateArray(&card);
            const RE::BGSInventoryItem* item = nullptr;
            for (const auto& entry : player.inventoryList->data) {
                if (entry.object && (entry.object->GetFormType() == RE::ENUM_FORM_ID::kWEAP || entry.object->GetFormType() == RE::ENUM_FORM_ID::kARMO)) {
                    item = &entry;
                    break;
                }
            }
            if (item) {
                const RE::BSScrapArray<RE::BSTTuple<const RE::BGSInventoryItem*, std::uint32_t>> compare;
                RE::InventoryUserUIUtils::PopulateItemCardInfo_Helper(card, *item, 0, compare, false);
                ctx.note("card", std::format("{:08X}: {} entries", item->object->GetFormID(), card.GetArraySize()));
                if (card.GetArraySize() == 0) {
                    return Step::fail("PopulateItemCardInfo_Helper added no entries");
                }
            }
            auto* manager = RE::BSScaleformManager::GetSingleton();
            if (!manager->IsNameValid("Dogmeat") || manager->IsNameValid("\x01\x02")) {
                return Step::fail("IsNameValid doesn't tell a name from control characters");
            }
            auto* stimpak = RE::TESForm::GetFormByID(0x23736);
            if (!stimpak || !RE::MenuGameSettings::IsStimpak(*stimpak) || RE::MenuGameSettings::IsStimpak(*RE::TESForm::GetFormByID(0xA))) {
                return Step::fail("IsStimpak doesn't know the stimpak");
            }
            return Step::pass();
        });

    REBENCH_PROBE("S15", "translations", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "a key taken out of the movies' translator comes back from the game's translation file through AddTranslationsFile",
        },
        [](Context& ctx) -> Step {
            const auto translator = RE::BSScaleformManager::GetSingleton()->GetTranslator();
            if (const auto wrong = wrongClass("the translator", translator.get(), "BSScaleformTranslator")) {
                return Step::fail(*wrong);
            }
            auto& map = translator->translator.translationMap;
            const RE::BSFixedStringWCS key{ L"$OK" };
            const auto it = map.find(key);
            if (it == map.end()) {
                return Step::fail("the translator has no $OK");
            }
            const std::wstring text = it->second.c_str();
            const auto size = map.size();
            map.erase(key);
            {
                RE::BSResourceStreamParser file("Interface\\Translate_en.txt");
                ctx.note("file", file.Begin() ? "opened" : "not there");
            }
            translator->AddTranslationsFile("Interface\\Translate_en.txt");
            const auto again = map.find(key);
            ctx.note("entries", std::format("{} then {}", size, map.size()));
            if (again == map.end()) {
                map.emplace(key, RE::BSFixedStringWCS{ text.c_str() });
                return Step::fail("AddTranslationsFile didn't add $OK again");
            }
            return std::wstring_view(again->second.c_str()) == text ? Step::pass() : Step::fail("$OK came back with another text");
        });

    REBENCH_PROBE("S15", "load-screens", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "CollectLoadScreens puts each loading screen whose conditions hold in validScreens, and those with a model in the art candidates",
        },
        [](Context& ctx) -> Step {
            std::uint32_t numNonDefault = 0;
            RE::BSScrapArray<RE::TESLoadScreen*> art;
            RE::BSTArray<RE::TESLoadScreen*> valid;
            RE::LoadingMenu::LoadScreenCandidates candidates{ nullptr, &numNonDefault, &art, &valid, 0 };
            RE::LoadingMenu::CollectLoadScreens(candidates);
            const auto all = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESLoadScreen>().size();
            ctx.note("screens", std::format("{} valid of {}, {} with a model", valid.size(), all, art.size()));
            if (valid.empty() || valid.size() > all) {
                return Step::fail("no loading screen is valid, or more than there are");
            }
            for (auto* screen : art) {
                if (!screen || screen->GetFormType() != RE::ENUM_FORM_ID::kLSCR || !screen->loadNIFData || !screen->loadNIFData->loadNif) {
                    return Step::fail("an art candidate has no model");
                }
            }
            return Step::pass();
        });

    /**
     * The pause menu's shader targets are of their class at the runtime's places, and the difficulty it shows is the
     * player's.
     */
    static Step checkPauseMenu(Context& ctx)
    {
        const auto menu = openMenu<RE::PauseMenu>();
        if (!menu) {
            return Step::fail("PauseMenu isn't open");
        }
        const std::pair<const char*, RE::msvc::unique_ptr<RE::BSGFxShaderFXTarget> RE::StartMenuBase::*> targets[]{
            { "mainPanel", &RE::StartMenuBase::mainPanel },
            { "helpListBackground", &RE::StartMenuBase::helpListBackground },
            { "gamerTagPanel", &RE::StartMenuBase::gamerTagPanel },
            { "modManager", &RE::StartMenuBase::modManager },
            { "DLCPanelBrackets", &RE::StartMenuBase::DLCPanelBrackets },
        };
        for (const auto& [name, target] : targets) {
            if (const auto wrong = wrongClass(name, menu->GetMember(target).get(), "BSGFxShaderFXTarget")) {
                return Step::fail(*wrong);
            }
        }
        if (const auto wrong = wrongClass("helpScrollDown", menu->GetMember(&RE::PauseMenu::helpScrollDown).get(), "BSGFxShaderFXTarget")) {
            return Step::fail(*wrong);
        }
        const auto shown = menu->GetMenuDifficultyLevel();
        const auto player = RE::PlayerCharacter::GetSingleton()->GetDifficultyLevel();
        ctx.note("difficulty", std::format("{} shown, {} the player's", std::to_underlying(shown), std::to_underlying(player)));
        if (shown != player) {
            return Step::fail("GetMenuDifficultyLevel isn't the player's");
        }
        return menu->GetMember(&RE::StartMenuBase::saveLoadPanelObj).IsObject() || menu->GetMember(&RE::StartMenuBase::saveLoadPanelObj).IsUndefined()
                   ? Step::pass()
                   : Step::fail("saveLoadPanelObj isn't a value");
    }

    REBENCH_PROBE("S15", "pause-menu", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "opens PauseMenu and closes it: its shader targets by RTTI at the runtime's places, and the difficulty it shows",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = "PauseMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PauseMenu");
                        },
                    .check = checkPauseMenu });
        });

    REBENCH_PROBE("S15", "main-menu", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "menu:MainMenu" },
            .frameBudget = 10,
            .description = "at the main menu: MainMenu's targets and texture at the runtime's places, its exit condition one of the four",
        },
        [](Context& ctx) -> Step {
            const auto menu = openMenu<RE::MainMenu>();
            if (!menu) {
                return Step::fail("MainMenu isn't open");
            }
            if (const auto wrong = wrongClass("modManager", menu->GetMember(&RE::StartMenuBase::modManager).get(), "BSGFxShaderFXTarget")) {
                return Step::fail(*wrong);
            }
            const auto exit = std::to_underlying(menu->GetMember(&RE::MainMenu::mainMenuExitCondition).get());
            ctx.note("exit condition", std::to_string(exit));
            return exit <= 3 ? Step::pass() : Step::fail("mainMenuExitCondition isn't one of the four");
        });

    REBENCH_PROBE("S15", "own-objects", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .frameBudget = 10,
            .description = "a FastTravelCommand, a repair failure's confirm data and the three confirm callbacks made by the mod are of their classes by RTTI",
        },
        [](Context& ctx) -> Step {
            auto* command = new RE::FastTravelCommand(7, 0x1234);
            auto* repair = new RE::ExamineConfirmMenu::InitDataRepairFailure(nullptr);
            RE::ExamineConfirmMenu::ICallback* callbacks[]{ new RE::ModConfirmCallback(nullptr), new RE::RepairFailureCallback(nullptr), new RE::BaseBotConfirmCallback(nullptr) };
            std::optional<std::string> wrong = wrongClass("the command", command, "FastTravelCommand");
            if (!wrong) {
                wrong = wrongClass("the repair data", repair, "InitDataRepairFailure");
            }
            const char* names[]{ "ModConfirmCallback", "RepairFailureCallback", "BaseBotConfirmCallback" };
            for (std::size_t i = 0; i < std::size(callbacks) && !wrong; ++i) {
                wrong = wrongClass(names[i], callbacks[i], names[i]);
            }
            ctx.note("repair question", repair->confirmQuestion.c_str());
            if (!wrong && (command->markerID != 0x1234 || repair->hasCancelButton || repair->confirmQuestion.empty())) {
                wrong = "the members aren't what the constructors gave them";
            }
            delete command;
            delete repair;
            for (auto* callback : callbacks) {
                delete callback;
            }
            return wrong ? Step::fail(*wrong) : Step::pass();
        });

    // --- menus with a world of their own

    /**
     * OpenContainerMenu opens the menu on a container of the cell, without activating it.
     */
    REBENCH_PROBE("S15", "open-container", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "OpenContainerMenu opens ContainerMenu on a container of the cell; the menu's container is that one; then it is closed",
        },
        [](Context& ctx) {
            static RE::ObjectRefHandle chosen;
            return re::runMenuScene(ctx,
                { .menu = "ContainerMenu",
                    .open = [](Context&) -> std::optional<std::string> {
                        const auto container = re::findInPlayerCell([](RE::TESObjectREFR& reference) {
                            return reference.GetObjectReference()->GetFormType() == RE::ENUM_FORM_ID::kCONT;
                        });
                        if (!container) {
                            return "the cell has no container";
                        }
                        chosen = container->GetHandle();
                        RE::ContainerMenu::OpenContainerMenu(*container, static_cast<RE::ContainerMenuMode>(0), false);
                        return std::nullopt;
                    },
                    .check =
                        [](Context& context) {
                            const auto menu = openMenu<RE::ContainerMenu>();
                            const auto container = menu ? menu->containerRef.get() : nullptr;
                            context.note("container", container ? std::format("{:08X}", container->GetFormID()) : "none");
                            return container && container == chosen.get() ? Step::pass() : Step::fail("ContainerMenu shows another container");
                        } });
        });

    /**
     * CreateSweetSpot makes the spot GetSweetSpotAngle works out for the menu's easy lock, the player's perception and the picks
     * broken, and puts it inside the half circle the pick turns; CheckForLockpickingCrime finds no crime at a lock nobody owns
     * and answers the menu's crimeDetected.
     */
    static std::optional<std::string> checkSweetSpot(Context& ctx, RE::LockpickingMenu& a_menu)
    {
        auto& player = *RE::PlayerCharacter::GetSingleton();
        const float skill = player.GetActorValue(*RE::ActorValue::GetSingleton()->lockpicking);
        const auto broken = a_menu.picksBroken;
        bool isRight = true;
        for (const std::uint32_t picks : { broken, broken + 3 }) {
            a_menu.picksBroken = static_cast<decltype(a_menu.picksBroken)>(picks);
            a_menu.sweetSpotLength = -1.0f;
            a_menu.sweetSpotCenter = -1000.0f;
            a_menu.CreateSweetSpot();
            const float want = RE::GamePlayFormulas::GetSweetSpotAngle(skill, RE::LOCK_LEVEL::kEasy, picks, 1.0f);
            const float partial = RE::GamePlayFormulas::GetPartialPickAngle(skill, RE::LOCK_LEVEL::kEasy);
            ctx.note(std::format("sweet spot with {} broken", picks),
                std::format("{} (the formula {}) at {}, partial {} (the formula {})", a_menu.sweetSpotLength, want, a_menu.sweetSpotCenter, a_menu.partialPickLength, partial));
            isRight = isRight && std::abs(a_menu.sweetSpotLength - want) < 0.01f && std::abs(a_menu.partialPickLength - partial) < 0.01f &&
                      std::abs(a_menu.sweetSpotCenter) <= 90.0f - want * 0.5f + 0.01f;
        }
        a_menu.picksBroken = broken;
        a_menu.CreateSweetSpot();
        const bool crime = a_menu.CheckForLockpickingCrime();
        a_menu.crimeDetected = true;
        const bool kept = a_menu.CheckForLockpickingCrime();
        a_menu.crimeDetected = false;
        ctx.note("crime", std::format("{} at nobody's lock, {} with the menu's flag set", crime, kept));
        if (!isRight) {
            return std::string("CreateSweetSpot's spot isn't the formula's, or outside the half circle");
        }
        if (crime || !kept) {
            return std::string("CheckForLockpickingCrime doesn't answer the menu's crimeDetected");
        }
        return std::nullopt;
    }

    /**
     * The lockpicking menu on a container of the probe's: SendLockInfoToMenu runs, and DamageLockpick, called until it
     * does, breaks one of the five bobby pins given.
     */
    REBENCH_PROBE("S15", "lockpicking", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 4000,
            .description = "places a locked container and picks at it: DamageLockpick breaks a bobby pin of the five given; the menu and the tutorial box are closed again",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                RE::ObjectRefHandle container;
                std::uint32_t pins = 0;
                std::uint32_t since = 0;
                std::optional<std::chrono::steady_clock::time_point> closedAt;
                std::optional<Step> outcome;
            };
            auto& state = ctx.state<State>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(0xA);
            const auto ui = RE::UI::GetSingleton();
            if (ctx.step() == 0) {
                const auto model = re::findInPlayerCell([](RE::TESObjectREFR& reference) {
                    return reference.GetObjectReference()->GetFormType() == RE::ENUM_FORM_ID::kCONT;
                });
                if (!pin || !model) {
                    return Step::fail("the cell has no container, or there is no bobby pin");
                }
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 150.0f;
                position.y += std::cos(player.data.angle.z) * 150.0f;
                state.container = game::placeInWorld(*model->GetObjectReference(), position, player.data.angle.z);
                const auto container = state.container.get();
                if (!container || !container->AddLock()) {
                    return Step::fail("the container wasn't placed and locked");
                }
                container->GetLock()->baseLevel = 0;
                container->GetLock()->SetLocked(true);
                game::addToInventory(player, *pin, 5);
                state.pins = player.GetInventoryObjectCount(pin);
                RE::LockpickingMenu::OpenLockpickingMenu(container.get());
                state.since = ctx.frame();
                return Step::next();
            }
            if (state.outcome) {
                if (ui->GetMenuOpen<RE::LockpickingMenu>() || ui->GetMenuOpen<RE::MessageBoxMenu>()) {
                    if (ui->GetMenuOpen<RE::MessageBoxMenu>() && state.closedAt) {
                        const auto waited = std::chrono::duration<float>(std::chrono::steady_clock::now() - *state.closedAt).count();
                        ctx.note("tutorial", std::format("came {:.1f} s after the menu closed", waited));
                        state.closedAt.reset();
                        state.since = ctx.frame();
                    }
                    if ((ctx.frame() - state.since) % 30 == 0) {
                        RE::UIMessageQueue::GetSingleton()->AddMessage(RE::LockpickingMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                        RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                    }
                    return ctx.frame() - state.since < 600 ? Step::next() : Step::fail("the menus didn't close");
                }
                // the first lock of a game brings the tutorial's box some seconds after the menu is gone (seen 1 to 10 s), and it
                // pauses the game until answered: wait for it here, so the probes that follow find the world running
                constexpr std::chrono::seconds TUTORIAL_WITHIN{ 15 };
                const auto now = std::chrono::steady_clock::now();
                if (!state.closedAt) {
                    state.closedAt = now;
                }
                if (now - *state.closedAt < TUTORIAL_WITHIN) {
                    return Step::next();
                }
                return *state.outcome;
            }
            const auto menu = openMenu<RE::LockpickingMenu>();
            if (!menu || !menu->modelsInit) {
                return ctx.frame() - state.since < 300 ? Step::next() : Step::fail("LockpickingMenu didn't open");
            }
            menu->SendLockInfoToMenu();
            if (auto wrong = checkSweetSpot(ctx, *menu)) {
                state.outcome = Step::fail(std::move(*wrong));
                state.since = ctx.frame();
                return Step::next();
            }
            const auto broken = menu->picksBroken;
            for (int i = 0; i < 2000 && player.GetInventoryObjectCount(pin) == state.pins && menu->picksBroken == broken; ++i) {
                menu->DamageLockpick();
            }
            ctx.note("pins", std::format("{} then {}, broken {} then {}", state.pins, player.GetInventoryObjectCount(pin), broken, menu->picksBroken));
            state.outcome = player.GetInventoryObjectCount(pin) < state.pins ? Step::pass() : Step::fail("DamageLockpick broke no bobby pin");
            state.since = ctx.frame();
            return Step::next();
        });

    /**
     * Has the game open a workbench's menu for a workbench of the probe's: HasRequiredInventoryForCraftingMenu says it
     * can, ShowCraftingMenu opens it, and in the menu UpdateOptimizedAutoBuildInv and ConsumeSelectedItems run.
     */
    REBENCH_PROBE("S15", "crafting-menu", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "places a workbench and opens its menu with ShowCraftingMenu: the menu's components are gathered, a mod's cost taken; then it is closed",
        },
        [](Context& ctx) -> Step {
            static constexpr const char* MENUS[]{ "ExamineMenu", "CookingMenu", "PowerArmorModMenu", "RobotModMenu" };
            struct State
            {
                RE::ObjectRefHandle bench;
                RE::TESObjectWEAP* given = nullptr;
                std::uint32_t since = 0;
                std::optional<Step> outcome;
            };
            auto& state = ctx.state<State>();
            const auto ui = RE::UI::GetSingleton();
            const auto open = std::ranges::find_if(MENUS, [&](const char* name) {
                return ui->GetMenuOpen(name);
            });
            if (ctx.step() == 0) {
                if (open != std::end(MENUS)) {
                    return Step::fail("a workbench menu is open already");
                }
                // the weapons workbench's type in the furniture's WBDT, at 178 on every runtime (UIUtils::ShowCraftingMenu)
                auto& furniture = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>();
                const auto bench = std::ranges::find_if(furniture, [](RE::TESFurniture* form) {
                    return form && form->wbData.type == RE::WorkbenchData::Type::kWeapons;
                });
                if (bench == furniture.end()) {
                    return Step::fail("there is no weapons workbench");
                }
                auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 200.0f;
                position.y += std::cos(player.data.angle.z) * 200.0f;
                state.bench = game::placeInWorld(**bench, position, player.data.angle.z);
                const auto reference = state.bench.get();
                if (!reference) {
                    return Step::fail("the workbench wasn't placed");
                }
                ctx.note("workbench", std::format("{:08X}", (*bench)->GetFormID()));
                state.given = giveWeapon();
                ctx.note("has what it needs", RE::UIUtils::HasRequiredInventoryForCraftingMenu(reference.get()) ? "yes" : "no");
                RE::UIUtils::ShowCraftingMenu(reference.get());
                state.since = ctx.frame();
                return Step::next();
            }
            if (state.outcome) {
                if (open != std::end(MENUS)) {
                    if ((ctx.frame() - state.since) % 60 == 1) {
                        RE::UIMessageQueue::GetSingleton()->AddMessage(*open, RE::UI_MESSAGE_TYPE::kHide);
                    }
                    return ctx.frame() - state.since < 600 ? Step::next() : Step::fail("the workbench's menu didn't close");
                }
                // the weapon given goes again, so the probes that follow find the player without it
                if (state.given) {
                    auto& player = *RE::PlayerCharacter::GetSingleton();
                    for (const auto& stack : game::getInventoryStacks(player, *state.given) | std::views::reverse) {
                        game::removeStack(player, stack);
                    }
                }
                return *state.outcome;
            }
            if (open == std::end(MENUS) || ctx.frame() - state.since < 60) {
                return ctx.frame() - state.since < 300 ? Step::next() : Step::fail("ShowCraftingMenu opened no menu");
            }
            ctx.note("menu", *open);
            state.since = ctx.frame();
            if (const auto menu = openMenu<RE::ExamineMenu>()) {
                menu->UpdateOptimizedAutoBuildInv();
                ctx.note("components", std::to_string(menu->optimizedAutoBuildInv.data.size()));
                if (const auto* choice = menu->QCurrentModChoiceData(); choice && choice->requiredItems && !choice->requiredItems->empty()) {
                    auto& player = *RE::PlayerCharacter::GetSingleton();
                    auto* first = choice->requiredItems->front().first->As<RE::TESBoundObject>();
                    if (first) {
                        game::addToInventory(player, *first, 20);
                        const auto before = player.GetInventoryObjectCount(first);
                        menu->ConsumeSelectedItems(false, nullptr);
                        ctx.note("consumed", std::format("{:08X}: {} then {}", first->GetFormID(), before, player.GetInventoryObjectCount(first)));
                        if (player.GetInventoryObjectCount(first) >= before) {
                            state.outcome = Step::fail("ConsumeSelectedItems took nothing");
                            return Step::next();
                        }
                    }
                }
            }
            state.outcome = Step::pass(*open);
            return Step::next();
        });

    /**
     * VR: the state MenuOpenHandler's pause path (VR 0x1326760) and TogglePauseMenu (0xB8A7A0) test before they open
     * PauseMenu, read where VR keeps it, for a run where the press opened nothing. Empty on flat.
     */
    static std::string vrPauseGates()
    {
        if (!REL::Module::IsVR()) {
            return {};
        }
        const auto base = REL::Module::get().base();
        const auto byte = [&](std::uintptr_t a_rva) {
            return *reinterpret_cast<const std::uint8_t*>(base + a_rva);
        };
        const auto ui = RE::UI::GetSingleton();
        const auto* pipboy = *reinterpret_cast<std::uint8_t* const*>(base + 0x5940758);
        const auto* wand = *reinterpret_cast<std::uint8_t* const*>(base + 0x5AC72B8);
        const auto* player = reinterpret_cast<const std::uint8_t*>(RE::PlayerCharacter::GetSingleton());
        const float now = *reinterpret_cast<const float*>(base + 0x5B28F68);
        std::string menus;
        for (const auto name : { "DialogueMenu", "TerminalMenu", "TerminalHolotapeMenu", "PipboyHolotapeMenu", "FaderMenu", "FavoritesMenu", "PauseMenu" }) {
            if (ui->GetMenuOpen(name)) {
                menus += std::format("{} ", name);
            }
        }
        return std::format("latch {}, menuMode {}, pauseMenuDisableCt {}, Pip-Boy active {} busy {}, 5B3D374 {}, wand state {}, teleport door {:.2f} s, remap {}, menus [{}]",
            byte(0x5B3D500),
            ui->menuMode,
            ui->pauseMenuDisableCt.load_unchecked(),
            pipboy ? pipboy[0x1E0] : 0xFF,
            pipboy ? pipboy[0x1D6] : 0xFF,
            byte(0x5B3D374),
            wand ? *reinterpret_cast<const std::uint32_t*>(wand + 0x374) : 0xFFFFFFFF,
            *reinterpret_cast<const float*>(player + 0xE8C) - now,
            *reinterpret_cast<const std::uint64_t*>(base + 0x37B1950) != 0,
            menus);
    }

    /**
     * Whether ForcePauseGame's pause press can reach PauseMenu. On VR the press carries the OpenVR device index of the
     * secondary wand's controller, and MenuOpenHandler drops a press whose device isn't that hand's: with the
     * controllers off (SteamVR powers them down in an unattended run) no PauseMenu opens. Flat's press always counts.
     */
    static bool pausePressReaches(Context& ctx)
    {
#ifdef ENABLE_FALLOUT_VR
        auto* system = static_cast<vr::IVRSystem*>(RE::VROpenVR::GetVRSystem());
        const auto hand = RE::PlayerCharacter::GetSingleton()->vrState.secondaryWandHand;
        const auto role = hand == 0 ? vr::TrackedControllerRole_LeftHand : vr::TrackedControllerRole_RightHand;
        const auto device = system ? system->GetTrackedDeviceIndexForControllerRole(role) : vr::k_unTrackedDeviceIndexInvalid;
        const bool reaches = device != vr::k_unTrackedDeviceIndexInvalid && RE::VROpenVR::GetHandForTrackedDevice(device) == hand;
        ctx.note("secondary controller", reaches ? std::format("device {}", device) : "off: the press is dropped");
        return reaches;
#else
        (void)ctx;
        return true;
#endif
    }

    /**
     * ForcePauseGame and ForceResumeGame send BGSAppPausedEvent: true, then false.
     */
    REBENCH_PROBE("S15", "pause-and-resume", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "ForcePauseGame then ForceResumeGame: the app-paused event comes with true, then false; the pause press opens PauseMenu, which is closed",
        },
        [](Context& ctx) -> Step {
            // ForceResumeGame sends a single byte (VR 0x13235C0 writes one and passes its address)
            struct AppPaused
            {
                bool paused;
            };
            struct State
            {
                std::uint32_t since = 0;
                bool pressed = false;
                bool sawMenu = false;
                bool pressReaches = true;
                std::string gates;
                std::optional<Step> outcome;
            };
            using Source = RE::BSTGlobalEvent::EventSource<AppPaused>;
            static REL::Relocation<Source**> source{ REL::RelocationID(304210, 2701675) };
            auto& state = ctx.state<State>();
            const auto ui = RE::UI::GetSingleton();
            auto* controls = RE::MenuControls::GetSingleton();
            if (!state.pressed) {
                if (ui->GetMenuOpen<RE::PauseMenu>()) {
                    return Step::fail("PauseMenu is open already");
                }
                // MenuOpenHandler drops the pause press while the Pip-Boy is active (VR 0x1326B98), and the Pip-Boy
                // probes before this one leave it active for a while as it closes
                if (auto* pipboy = RE::PipboyManager::GetSingleton(); pipboy && pipboy->QPipboyActive()) {
                    return ctx.step() < 600 ? Step::next() : Step::fail("the Pip-Boy stayed active for 600 frames");
                }
                if (ctx.step() > 0) {
                    ctx.note("waited for the Pip-Boy", std::format("{} frames", ctx.step()));
                }
                if (!*source) {
                    // the game makes the source as it sends its first event; a resume alone presses nothing
                    controls->ForceResumeGame();
                    ctx.note("source", "made by a resume");
                }
                if (!*source) {
                    return Step::fail("BGSAppPausedEvent's source isn't there after a resume");
                }
                if (const auto wrong = wrongClass("the source", *source, "BGSAppPausedEvent")) {
                    return Step::fail(*wrong);
                }
                state.pressReaches = pausePressReaches(ctx);
                state.gates = vrPauseGates();
                Events<AppPaused> events(*source);
                // ForcePauseGame also sends the pause button's press: PauseMenu opens on a later frame
                controls->ForcePauseGame();
                controls->ForceResumeGame();
                ctx.note("events", std::to_string(events.seen.size()));
                state.outcome = events.seen.size() == 2 && events.seen[0].paused && !events.seen[1].paused ? Step::pass() : Step::fail("the events weren't paused, then resumed");
                state.since = ctx.frame();
                state.pressed = true;
                return Step::next();
            }
            const auto waited = ctx.frame() - state.since;
            if (ui->GetMenuOpen<RE::PauseMenu>()) {
                state.sawMenu = true;
                if (waited % 30 == 0) {
                    RE::UIMessageQueue::GetSingleton()->AddMessage(RE::PauseMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                }
                return waited < 360 ? Step::next() : Step::fail("PauseMenu didn't close");
            }
            if (!state.sawMenu && waited < 120) {
                return Step::next();
            }
            ctx.note("PauseMenu", state.sawMenu ? "opened by the press, closed" : "didn't open");
            if (!state.sawMenu && !state.gates.empty()) {
                ctx.note("VR pause gates at the press", state.gates);
            }
            // with the VR controller off, the events are the check: the press can't open the menu then
            return state.sawMenu || !state.pressReaches ? *state.outcome : Step::fail("ForcePauseGame's press opened no PauseMenu");
        });
}
