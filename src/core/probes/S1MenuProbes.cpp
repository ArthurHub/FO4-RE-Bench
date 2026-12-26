// Slice S1: the layouts of the menus and of the interface's models, checked on the engine's own objects.

#include <ranges>

#include "REL/Guarded.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    /**
     * What is wrong with an object whose class, by its RTTI, must be the named one; nothing when it is that class. A
     * template's RTTI name stays decorated, so a part of it is enough.
     */
    static std::optional<std::string> wrongClass(const std::string_view member, const void* object, const std::string_view expected)
    {
        const auto rtti = re::rttiName(object);
        if (rtti && (rtti->name == expected || (rtti->name.starts_with(".?A") && rtti->name.contains(expected)))) {
            return std::nullopt;
        }
        return std::format("{} is {}, not {}", member, rtti ? rtti->name : "no object", expected);
    }

    /**
     * A bool member's byte as it is in memory: a wrong offset shows as a value that is neither 0 nor 1.
     */
    static bool isBool(const bool& flag)
    {
        return *reinterpret_cast<const std::uint8_t*>(&flag) <= 1;
    }

    /**
     * The open menu of a name, or null when it isn't open.
     */
    template <class T>
    static RE::Scaleform::Ptr<T> openMenu()
    {
        const auto ui = RE::UI::GetSingleton();
        return ui->GetMenuOpen<T>() ? ui->GetMenu<T>() : nullptr;
    }

    /**
     * IMenu::depthPriority and inputContext of the menus that are open: the depth is the one the menu's class is made
     * with, which the engine draws it by.
     */
    static Step checkMenuDepths(Context& ctx)
    {
        using Depth = RE::UI_DEPTH_PRIORITY;
        constexpr std::pair<std::string_view, Depth> depths[]{
            { "HUDMenu", Depth::kHUD },
            { "CursorMenu", Depth::kCursor },
            { "PipboyMenu", Depth::kPipboy },
            { "ContainerMenu", Depth::kStandard },
            { "BarterMenu", Depth::kStandard },
        };
        int checked = 0;
        for (const auto& [name, depth] : depths) {
            const auto menu = RE::UI::GetSingleton()->GetMenu(name);
            if (!menu) {
                continue;
            }
            const auto context = std::to_underlying(menu->inputContext.get());
            ctx.note(std::string(name), std::format("depth {}, context {}", std::to_underlying(menu->depthPriority.get()), context));
            if (menu->depthPriority.get() != depth) {
                return Step::fail(std::format("{} has the depth {}, not {}", name, std::to_underlying(menu->depthPriority.get()), std::to_underlying(depth)));
            }
            if (context < 0 || context > std::to_underlying(RE::UserEvents::INPUT_CONTEXT_ID::kNone)) {
                return Step::fail(std::format("{} has no input context: {}", name, context));
            }
            ++checked;
        }
        return checked > 0 ? Step::pass(std::format("{} menus", checked)) : Step::fail("none of the menus exists");
    }

    REBENCH_PROBE("S1", "menu-depths", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "IMenu::depthPriority of the menus that exist (HUDMenu, CursorMenu, an open PipboyMenu, ContainerMenu, BarterMenu) is their class's",
        },
        checkMenuDepths);

    /**
     * FlatScreenModel's renderer name finds a renderer, and the event members of GameUIModel and FavoritesManager are of
     * the classes their places stand for, by RTTI.
     */
    static Step checkUiModels(Context& ctx)
    {
        const auto* flatScreen = RE::FlatScreenModel::GetSingleton();
        if (const auto wrong = wrongClass("FlatScreenModel", flatScreen, "FlatScreenModel")) {
            return Step::fail(*wrong);
        }
        ctx.note("renderer", flatScreen->customRendererName.c_str());
        if (flatScreen->customRendererName.empty() || !RE::Interface3D::Renderer::GetByName(flatScreen->customRendererName)) {
            return Step::fail("FlatScreenModel::customRendererName names no renderer");
        }

        const auto* model = RE::GameUIModel::GetSingleton();
        const auto* favorites = RE::FavoritesManager::GetSingleton();
        const std::tuple<std::string_view, const void*, std::string_view> members[]{
            { "GameUIModel", model, "GameUIModel" },
            { "GameUIModel::messageString", &model->messageString, "SaveLoadMessageStringEvent" },
            { "GameUIModel::faderState", &model->faderState, "FaderMenuDisplayState" },
            { "FavoritesManager", favorites, "FavoritesManager" },
            { "FavoritesManager::quickContainerMode", &favorites->quickContainerMode, "QuickContainerStateEvent" },
#ifdef ENABLE_FALLOUT_VR
            { "FavoritesManager::hudRollover", &favorites->hudRollover, "PrimaryHUDRolloverStateEvent" },
#endif
        };
        for (const auto& [name, object, expected] : members) {
            if (const auto wrong = wrongClass(name, object, expected)) {
                return Step::fail(*wrong);
            }
        }
        const auto& container = favorites->quickContainerMode.eventDataStruct;
        if (!isBool(container.eventReceived) || !isBool(favorites->allowStimpakUse) || !isBool(reinterpret_cast<const bool*>(&model->messageType)[4]) ||
            !isBool(model->messageTimer.isActive)) {
            return Step::fail("a flag behind the events is no bool");
        }
        ctx.note("quick container", container.optionalValue.has_value() ? container.optionalValue.value().containerName.c_str() : "none");
        return Step::pass(std::format("{} members", std::size(members)));
    }

    REBENCH_PROBE("S1", "ui-models", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 10,
            .description = "FlatScreenModel names a renderer; the event members of GameUIModel and FavoritesManager are of their classes by RTTI",
        },
        checkUiModels);

    /**
     * PipboyDataGroup adds three virtual functions to its destructor: its own vtable has the three as the same
     * pure-call stub, and no function in a fifth slot, and a class derived from it overrides all three.
     */
    static Step checkPipboyDataGroup(Context& ctx)
    {
        const REL::Relocation<const std::uintptr_t*> base{ RE::VTABLE::PipboyDataGroup[0] };
        const REL::Relocation<const std::uintptr_t*> stats{ RE::VTABLE::PipboyStatsData[0] };
        const auto text = REL::Module::get().segment(REL::Segment::text);
        const auto isCode = [&](const std::uintptr_t function) {
            return function >= text.address() && function < text.address() + text.size();
        };
        const auto* group = base.get();
        const auto* derived = stats.get();
        ctx.note("pure call", std::format("{:X}", group[1] - REL::Module::get().base()));
        if (!isCode(group[0]) || !isCode(group[1]) || group[1] != group[2] || group[1] != group[3]) {
            return Step::fail("PipboyDataGroup's vtable doesn't have three pure functions behind the destructor");
        }
        if (isCode(group[4]) || isCode(derived[4])) {
            return Step::fail("there is a fifth virtual function");
        }
        for (int slot = 1; slot <= 3; ++slot) {
            if (!isCode(derived[slot]) || derived[slot] == group[slot]) {
                return Step::fail(std::format("PipboyStatsData doesn't override slot {}", slot));
            }
        }
        return Step::pass();
    }

    REBENCH_PROBE("S1", "pipboy-data-group", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 10,
            .description = "PipboyDataGroup's vtable has the destructor and three pure functions, and PipboyStatsData overrides the three",
        },
        checkPipboyDataGroup);

    /**
     * Each page of the open PipboyMenu is of its class by RTTI, and its two references point at the menu's own objects,
     * which the menu's constructor gave it.
     */
    static Step checkPipboyMenu(Context& ctx)
    {
        const auto menu = openMenu<RE::PipboyMenu>();
        if (!menu) {
            return Step::fail("PipboyMenu isn't open");
        }
        const std::pair<const RE::PipboySubMenu*, std::string_view> pages[]{
            { &menu->statsMenuObj, "PipboyStatsMenu" },
            { &menu->specialMenuObj, "PipboySpecialMenu" },
            { &menu->perksMenuObj, "PipboyPerksMenu" },
            { &menu->inventoryMenuObj, "PipboyInventoryMenu" },
            { &menu->questMenuObj, "PipboyQuestMenu" },
            { &menu->workshopMenuObj, "PipboyWorkshopMenu" },
            { &menu->logMenuObj, "PipboyLogMenu" },
            { &menu->mapMenuObj, "PipboyMapMenu" },
            { &menu->radioMenuObj, "PipboyRadioMenu" },
            { &menu->playerInfoMenuObj, "PipboyPlayerInfoMenu" },
        };
        for (const auto& [page, name] : pages) {
            if (const auto wrong = wrongClass(name, page, name)) {
                return Step::fail(*wrong);
            }
            if (&page->dataObj != &menu->dataObj || &page->menuObj != &menu->menuObj) {
                return Step::fail(std::format("{} points at other objects", name));
            }
        }
        ctx.note("disableInputCounter", std::to_string(menu->disableInputCounter));
        for (const auto* flag : { &menu->pipboyCursorEnabled, &menu->showingModalMessage, &menu->pipboyHiddenByAnotherMenu, &menu->performFastTravelCheck }) {
            if (!isBool(*flag)) {
                return Step::fail("a flag behind the pages is no bool");
            }
        }
        return Step::pass(std::format("{} pages", std::size(pages)));
    }

    REBENCH_PROBE("S1", "pipboy-menu", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "opens PipboyMenu and closes it: each page is of its class by RTTI and refers to the menu's own objects",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = "PipboyMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PipboyMenu");
                        },
                    .check = checkPipboyMenu });
        });

    /**
     * What ContainerMenuBase has in common for ContainerMenu and BarterMenu: the flash objects and the 3D manager are of
     * their classes by RTTI, and the container is a reference.
     */
    static std::optional<std::string> wrongContainerBase(Context& ctx, const RE::ContainerMenuBase& menu)
    {
        constexpr std::string_view target = "BSGFxShaderFXTarget";
        const std::tuple<std::string_view, const void*, std::string_view> members[]{
            { "playerBracketBackground_mc", menu.playerBracketBackground_mc.get(), target },
            { "containerBracketBackground_mc", menu.containerBracketBackground_mc.get(), target },
            { "containerList_mc", menu.containerList_mc.get(), target },
            { "playerInventory_mc", menu.playerInventory_mc.get(), target },
            { "containerInventory_mc", menu.containerInventory_mc.get(), target },
            { "itemCard_mc", menu.itemCard_mc.get(), target },
#ifdef ENABLE_FALLOUT_VR
            { "messageHolder_mc", menu.messageHolder_mc.get(), target },
#endif
            { "quantityMenu_mc", menu.quantityMenu_mc.get(), "ContainerMenuBase::FXQuantityMenu" },
            { "inv3DModelManager", &menu.inv3DModelManager, "Inventory3DManager" },
        };
        for (const auto& [name, object, expected] : members) {
            if (const auto wrong = wrongClass(name, object, expected)) {
                return wrong;
            }
        }
        const auto container = menu.containerRef.get();
        ctx.note("container", container ? std::format("{:08X}", container->GetFormID()) : "none");
        ctx.note("menuMode", std::to_string(std::to_underlying(menu.menuMode.get())));
        ctx.note("entries", std::format("{} and {}", menu.playerInv.stackedEntries.size(), menu.containerInv.stackedEntries.size()));
        if (!container) {
            return "containerRef is no reference";
        }
        if (menu.playerInv.inventoryRef.get().get() != RE::PlayerCharacter::GetSingleton()) {
            return "playerInv isn't the player's";
        }
        if (!isBool(menu.suppressed) || !isBool(menu.menuOpening)) {
            return "a flag behind containerRef is no bool";
        }
        return std::nullopt;
    }

    static Step checkContainerMenu(Context& ctx)
    {
        if (const auto menu = openMenu<RE::ContainerMenu>()) {
            if (const auto wrong = wrongContainerBase(ctx, *menu)) {
                return Step::fail(*wrong);
            }
            if (const auto wrong = wrongClass("pickpocketInfo_mc", menu->pickpocketInfo_mc.get(), "BSGFxShaderFXTarget")) {
                return Step::fail(*wrong);
            }
            for (const auto* flag : { &menu->containerAccessed, &menu->addedTempItems, &menu->plantedExplosiveWeapon, &menu->containerIsAnimatingOpen }) {
                if (!isBool(*flag)) {
                    return Step::fail("a flag behind valueStolenFromContainer is no bool");
                }
            }
            return Step::pass("ContainerMenu");
        }
        if (const auto menu = openMenu<RE::BarterMenu>()) {
            if (const auto wrong = wrongContainerBase(ctx, *menu)) {
                return Step::fail(*wrong);
            }
            for (const auto* object : { menu->capsTransferInfo_mc.get(), menu->capsTransferBackground_mc.get() }) {
                if (const auto wrong = wrongClass("a caps transfer object", object, "BSGFxShaderFXTarget")) {
                    return Step::fail(*wrong);
                }
            }
            const auto vendor = menu->vendorActor.get();
            ctx.note("vendor", vendor ? std::format("{:08X}", vendor->GetFormID()) : "none");
            if (!vendor || !isBool(menu->confirmingTrade)) {
                return Step::fail("vendorActor is no reference, or confirmingTrade no bool");
            }
            return Step::pass("BarterMenu");
        }
        return Step::fail("neither ContainerMenu nor BarterMenu is open");
    }

    /**
     * Has the player open a container of the cell that has no lock and is nobody's.
     */
    static std::optional<std::string> openContainer(Context& ctx)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto container = re::findInPlayerCell([](RE::TESObjectREFR& reference) {
            return reference.GetObjectReference()->GetFormType() == RE::ENUM_FORM_ID::kCONT && !reference.GetLock() && !reference.IsCrimeToActivate();
        });
        if (!container) {
            return "the cell has no container without a lock";
        }
        ctx.note("activated", std::format("{:08X} {}", container->GetFormID(), container->GetDisplayFullName()));
        if (!container->ActivateRef(player, nullptr, 1, false, false, false)) {
            return "the container doesn't activate";
        }
        return std::nullopt;
    }

    REBENCH_PROBE("S1", "container-menu", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "opens a container of the cell and closes it, or checks an open BarterMenu: its flash objects are of their classes by RTTI, its container and the "
                           "player's inventory are references",
        },
        [](Context& ctx) {
            if (openMenu<RE::BarterMenu>()) {
                return checkContainerMenu(ctx);
            }
            return re::runMenuScene(ctx, { .menu = "ContainerMenu", .open = openContainer, .check = checkContainerMenu });
        });

    /**
     * The open ExamineMenu's or PowerArmorModMenu's members on both sides of the ones only VR has: the 3D manager, the
     * lists of its movie, the flags, and the item's keyword.
     */
    static Step checkExamineMenu(Context& ctx)
    {
        const auto powerArmor = openMenu<RE::PowerArmorModMenu>();
        const auto examine = openMenu<RE::ExamineMenu>();
        const RE::ExamineMenu* menu = powerArmor ? powerArmor.get() : examine.get();
        if (!menu) {
            return Step::fail("neither ExamineMenu nor PowerArmorModMenu is open");
        }
        ctx.note("menu", menu->menuName.c_str());
        if (const auto wrong = wrongClass("inv3DModelManager", &menu->inv3DModelManager, "Inventory3DManager")) {
            return Step::fail(*wrong);
        }
        const std::pair<std::string_view, const RE::Scaleform::GFx::Value*> values[]{
            { "itemList", &menu->itemList },
            { "modSlotList", &menu->modSlotList },
            { "requirementsList", &menu->requirementsList },
            { "itemSelectList", &menu->itemSelectList },
        };
        for (const auto& [name, value] : values) {
            ctx.note(std::string(name), std::format("type {}", std::to_underlying(value->GetType())));
            if (!value->IsObject() && !value->IsDisplayObject() && !value->IsUndefined()) {
                return Step::fail(std::format("{} is no object of the movie", name));
            }
        }
        if (menu->itemList.IsUndefined()) {
            return Step::fail("itemList isn't set");
        }
        // nothing sets the keyword before an item is highlighted, not even the constructor
        if (menu->highlightStoredItem && menu->keyword) {
            if (const auto wrong = wrongClass("keyword", menu->keyword, "BGSKeyword")) {
                return Step::fail(*wrong);
            }
        }
        if (menu->queuedSoundArray.size() > 1000) {
            return Step::fail("queuedSoundArray has no size an array can have");
        }
        for (const auto* flag : { &menu->queueChangeCameraPosition,
                 &menu->returnToInspect,
                 &menu->highlightStoredItem,
                 &menu->textEntry,
                 &menu->inspectMode,
                 &menu->inspectingSingleItem,
                 &menu->inspectingFeaturedItem,
                 &menu->showFeaturedItemMessage }) {
            if (!isBool(*flag)) {
                return Step::fail("a flag behind the keyword is no bool");
            }
        }
        if (powerArmor) {
            if (!isBool(powerArmor->queuePreviewedPieceAttatch)) {
                return Step::fail("queuePreviewedPieceAttatch is no bool");
            }
        } else if (re::isMenuSceneOwn(ctx) && (!menu->inspectMode || !menu->inspectingSingleItem || menu->inspectingFeaturedItem || menu->showFeaturedItemMessage)) {
            return Step::fail("the menu hasn't the flags it was opened with");
        }
        return Step::pass(menu->menuName.c_str());
    }

    /**
     * Has the game show one of the player's weapons or pieces of armor in ExamineMenu, as its inspect button does: no
     * workbench is needed. The item must have an inventory handle, which equipped ones do.
     */
    static std::optional<std::string> openInspectMenu(Context& ctx)
    {
        // ExamineMenu::ShowInspectMenu(owner, item, stack, single item, featured item, show the featured item's message)
        using func_t = void (*)(const RE::ObjectRefHandle&, const RE::InventoryInterface::Handle&, std::uint32_t, bool, bool, bool);
        static REL::Relocation<func_t> showInspectMenu{ REL::VariantID(453340, 2223010, 0xB3A090) };

        if (openMenu<RE::PipboyMenu>()) {
            return "PipboyMenu is open, and would show the item itself";
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto* interface = RE::BGSInventoryInterface::GetSingleton();
        for (const auto& agent : interface->agentArray) {
            if (agent.refCount == 0 || agent.itemOwner.get().get() != player) {
                continue;
            }
            const auto* item = interface->RequestInventoryItem(agent.handleID);
            if (!item || !item->object || (item->object->GetFormType() != RE::ENUM_FORM_ID::kWEAP && item->object->GetFormType() != RE::ENUM_FORM_ID::kARMO)) {
                continue;
            }
            ctx.note("item", std::format("{:08X}", item->object->GetFormID()));
            RE::InventoryInterface::Handle handle{};
            handle.id = agent.handleID;
            showInspectMenu(agent.itemOwner, handle, 0, true, false, false);
            return std::nullopt;
        }
        return "the player has no weapon or armor equipped: equipitem one first";
    }

    REBENCH_PROBE("S1", "examine-menu", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description =
                "inspects an equipped item in ExamineMenu and closes it, or checks an open PowerArmorModMenu: its 3D manager, movie lists, keyword and flags read as what they are",
        },
        [](Context& ctx) {
            if (openMenu<RE::PowerArmorModMenu>()) {
                return checkExamineMenu(ctx);
            }
            return re::runMenuScene(ctx, { .menu = "ExamineMenu", .open = openInspectMenu, .check = checkExamineMenu });
        });

    /**
     * The open WorkshopMenu's members by RTTI, and the flash objects of its FXWorkshopMenu, which are pointers one after
     * the other from happyBackground1 on.
     */
    static Step checkWorkshopMenu(Context& ctx)
    {
        const auto menu = openMenu<RE::WorkshopMenu>();
        if (!menu) {
            return Step::fail("WorkshopMenu isn't open");
        }
        const auto* base = menu->workshopMenuBase.get();
        const std::tuple<std::string_view, const void*, std::string_view> members[]{
            { "inv3DModelManager", &menu->inv3DModelManager, "Inventory3DManager" },
            { "includeList", &menu->includeList, "BGSListForm" },
            { "excludeList", &menu->excludeList, "BGSListForm" },
            { "workshopMenuBase", base, "WorkshopMenu::FXWorkshopMenu" },
        };
        for (const auto& [name, object, expected] : members) {
            if (const auto wrong = wrongClass(name, object, expected)) {
                return Step::fail(*wrong);
            }
        }
        const auto* targets = &base->happyBackground1;
#ifdef ENABLE_FALLOUT_VR
        const auto count = &base->cursor_mc - targets + 1;
#else
        const auto count = &base->iconBackground - targets + 1;
#endif
        for (std::ptrdiff_t i = 0; i < count; ++i) {
            if (const auto wrong = wrongClass(std::format("flash object {}", i), targets[i].get(), "BSGFxShaderFXTarget")) {
                return Step::fail(*wrong);
            }
        }
        ctx.note("display items", std::to_string(menu->displayItemModels.size()));
        // no list of the menu is that long, and the padding behind the row reads 0xFFFF
        constexpr std::uint16_t MAX_ROW = 200;
        for (std::uint32_t i = 0; i < menu->displayItemModels.size(); ++i) {
            // the item's reference, its second half, isn't the menu's: it is gone once the item has loaded
            const auto& item = menu->displayItemModels[i];
            if (!re::rttiName(item.first.model.get()) || !re::rttiName(item.first.modelObj) || item.first.row > MAX_ROW || item.first.column > MAX_ROW) {
                ctx.note("menu at", std::format("{:X}", reinterpret_cast<std::uintptr_t>(menu.get())));
                std::string raw;
                for (std::size_t at = 0; at < sizeof(item); at += sizeof(std::uint64_t)) {
                    const auto word = REL::guarded_read<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&item) + at);
                    raw += std::format("{:X} ", word.value_or(0));
                }
                ctx.note(std::format("display item {}", i), raw);
                return Step::fail(std::format("display item {} has no model, no object or no place", i));
            }
        }
        for (const auto* flag : { &menu->inputAdjustMode,
                 &menu->verticalAdjustment,
                 &menu->initialized,
                 &menu->inEditMode,
                 &menu->electricalDevice,
                 &menu->useMovementAsDirectional,
                 &menu->motionBlurActive,
                 &menu->exitDebounce }) {
            if (!isBool(*flag)) {
                return Step::fail("a flag behind topMenuCount is no bool");
            }
        }
        return menu->initialized ? Step::pass(std::format("{} flash objects", count)) : Step::fail("the open menu reads as not initialized");
    }

    /**
     * Enters workshop mode for the workshop whose build area the player stands in (Sanctuary's after coc SanctuaryExt),
     * as the workshop key does but past its ownership and activation checks: Workshop::StartWorkshop (OG 171771) has none.
     */
    static std::optional<std::string> openWorkshop(Context& ctx)
    {
        RE::Workshop::StartWorkshopStatus status{};
        auto* workshop = RE::Workshop::FindNearbyWorkshop(status);
        ctx.note("FindNearbyWorkshop", std::format("{:08X}, status {}", workshop ? workshop->GetFormID() : 0, std::to_underlying(status)));
        if (!workshop) {
            return "no workshop around the player: coc SanctuaryExt first";
        }
        RE::Workshop::StartWorkshop(workshop);
        return std::nullopt;
    }

    REBENCH_PROBE("S1", "workshop-menu", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world", "exterior" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "enters workshop mode at the workshop around the player (coc SanctuaryExt) and leaves it, or checks an open WorkshopMenu: its members and its "
                           "flash objects are of their classes by RTTI",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx, { .menu = "WorkshopMenu", .open = openWorkshop, .check = checkWorkshopMenu });
        });

    /**
     * The open LockpickingMenu's members, up to the last ones.
     */
    static Step checkLockpickingMenu(Context& ctx)
    {
        const auto menu = openMenu<RE::LockpickingMenu>();
        if (!menu) {
            return Step::fail("LockpickingMenu isn't open");
        }
        ctx.note("sweet spot", std::format("{} at {}", menu->sweetSpotLength, menu->sweetSpotCenter));
        if (const auto wrong = wrongClass("lockRoot", menu->lockRoot.get(), "NiNode")) {
            return Step::fail(*wrong);
        }
        if (!isBool(menu->modelsInit) || !isBool(menu->VATSDepthTestMask) || !(menu->sweetSpotLength >= 0.0f)) {
            return Step::fail("the last members don't read right");
        }
#ifdef ENABLE_FALLOUT_VR
        ctx.note("unk1B8", std::format("{:08X}", menu->unk1B8));
#endif
        return Step::pass();
    }

    /**
     * What the lockpicking probe made, to take away again: a locked container, and a bobby pin if the player had none.
     */
    struct LockScene
    {
        RE::ObjectRefHandle container;
        bool gavePin = false;
    };

    static RE::TESBoundObject* bobbyPin()
    {
        return RE::TESForm::GetFormByID<RE::TESBoundObject>(0xA);
    }

    /**
     * Places a container of a kind the cell has in front of the player, locks it at the lowest level, and starts picking
     * the lock.
     */
    static std::optional<std::string> openLockpicking(Context& ctx, LockScene& scene)
    {
        constexpr float DISTANCE = 150.0f;
        auto& player = *RE::PlayerCharacter::GetSingleton();
        auto* pin = bobbyPin();
        const auto model = re::findInPlayerCell([](RE::TESObjectREFR& reference) {
            return reference.GetObjectReference()->GetFormType() == RE::ENUM_FORM_ID::kCONT;
        });
        if (!pin || !model) {
            return pin ? "the cell has no container to place another of" : "there is no bobby pin";
        }
        const float heading = player.data.angle.z;
        auto position = player.data.location;
        position.x += std::sin(heading) * DISTANCE;
        position.y += std::cos(heading) * DISTANCE;
        scene.container = game::placeInWorld(*model->GetObjectReference(), position, heading);
        const auto container = scene.container.get();
        if (!container) {
            return "the container wasn't placed";
        }
        ctx.ownRef(container->GetFormID());
        ctx.note("container", std::format("{:08X}", container->GetFormID()));

        auto* lock = container->AddLock();
        if (!lock || lock != container->GetLock()) {
            return "the container has no lock after AddLock()";
        }
        lock->baseLevel = 0;
        lock->SetLocked(true);
        if (player.GetInventoryObjectCount(pin) == 0) {
            scene.gavePin = game::addToInventory(player, *pin, 1) > 0;
        }
        RE::LockpickingMenu::OpenLockpickingMenu(container.get());
        return std::nullopt;
    }

    static void cleanLockpicking(Context& ctx, LockScene& scene)
    {
        if (const auto container = scene.container.get()) {
            ctx.destroyRef(container->GetFormID(), [&] {
                game::deleteReference(*container);
            });
        }
        if (scene.gavePin) {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            for (const auto& stack : game::getInventoryStacks(player, *bobbyPin()) | std::views::reverse) {
                game::removeStack(player, stack);
            }
        }
        scene = {};
    }

    /**
     * The first lock of a game also brings the tutorial's message box, which pauses the world until it is answered. It is
     * closed here, so that it doesn't stop the probes that follow.
     */
    static Step closeTutorial(Context& ctx, const Step& outcome, const std::uint32_t since)
    {
        constexpr std::uint32_t COMES_WITHIN = 60;
        constexpr std::uint32_t CLOSES_WITHIN = 180;
        const bool isOpen = RE::UI::GetSingleton()->GetMenuOpen<RE::MessageBoxMenu>();
        const auto waited = ctx.frame() - since;
        if (isOpen && waited < CLOSES_WITHIN) {
            ctx.note("tutorial", "closed");
            RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            return Step::next();
        }
        return waited < COMES_WITHIN ? Step::next() : outcome;
    }

    static Step runLockpicking(Context& ctx)
    {
        static LockScene made;
        static std::optional<Step> outcome;
        static std::uint32_t since = 0;
        if (ctx.step() == 0) {
            outcome.reset();
        }
        if (outcome) {
            return closeTutorial(ctx, *outcome, since);
        }
        auto step = re::runMenuScene(ctx,
            { .menu = "LockpickingMenu",
                .open =
                    [](Context& context) {
                        made = {};
                        return openLockpicking(context, made);
                    },
                .check = checkLockpickingMenu,
                .cleanup =
                    [](Context& context) {
                        cleanLockpicking(context, made);
                    } });
        if (step.outcome == Step::Outcome::Next) {
            return step;
        }
        outcome = std::move(step);
        since = ctx.frame();
        return Step::next();
    }

    REBENCH_PROBE("S1", "lockpicking-menu", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 200,
            .description = "places a locked container, picks at it and deletes it: LockpickingMenu's members read as what they are; a player without a bobby pin has one meanwhile",
        },
        runLockpicking);

    /**
     * The small menus that stay open only for a moment of play: whichever is open is checked.
     */
    static Step checkSmallMenus(Context& ctx)
    {
        std::string open;
        if (const auto menu = openMenu<RE::ExamineConfirmMenu>()) {
            open += "ExamineConfirmMenu ";
            ctx.note("confirmObj", std::format("type {}", std::to_underlying(menu->confirmObj.GetType())));
            if (!menu->confirmObj.IsObject() && !menu->confirmObj.IsDisplayObject()) {
                return Step::fail("confirmObj is no object of the movie");
            }
        }
        if (const auto menu = openMenu<RE::PipboyHolotapeMenu>()) {
            open += "PipboyHolotapeMenu ";
            ctx.note("sounds", std::to_string(menu->registeredSounds.size()));
            ctx.note("flags", std::format("useOwnCursor {}, isMinigame {}, wasPipboyActive {}", menu->useOwnCursor, menu->isMinigame, menu->wasPipboyActive));
            if (!isBool(menu->useOwnCursor) || !isBool(menu->isMinigame) || !isBool(menu->wasPipboyActive) || menu->registeredSounds.size() > 1000) {
                return Step::fail("PipboyHolotapeMenu's members don't read right");
            }
        }
        return open.empty() ? Step::fail("no ExamineConfirmMenu or PipboyHolotapeMenu is open") : Step::pass(open);
    }

    /**
     * The confirm menu's answer to the probe's question: accepting does nothing.
     */
    class ProbeConfirmCallback final : public RE::ExamineConfirmMenu::ICallback
    {
    public:
        using ICallback::ICallback;

        void OnAccept() override
        {}
    };

    /**
     * A game holotape, a note of program type with its movie; null without one.
     */
    static RE::BGSNote* findGameHolotape()
    {
        for (auto* note : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSNote>()) {
            if (note && note->type == RE::BGSNote::NOTE_TYPE::kProgram && !note->programFile.empty()) {
                return note;
            }
        }
        return nullptr;
    }

    /**
     * Lowers the Pip-Boy a holotape raised: its menu, if it opened, then the manager's state, which VR keeps active after
     * the menu is gone (OnPipboyClosed ends it, as S27/menus2-boot-sequence does). True once it is down.
     */
    static bool lowerPipboy(const std::uint32_t a_waited)
    {
        auto* pipboy = RE::PipboyManager::GetSingleton();
        if (RE::UI::GetSingleton()->GetMenuOpen(RE::PipboyMenu::MENU_NAME)) {
            if (a_waited % 60 == 1) {
#ifdef ENABLE_FALLOUT_VR
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::PipboyMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
#else
                pipboy->PlayPipboyCloseAnim(true);
#endif
            }
            return false;
        }
        if (pipboy && pipboy->QPipboyActive()) {
            if (a_waited % 60 == 1) {
                pipboy->OnPipboyClosed();
            }
            return false;
        }
        return true;
    }

    /**
     * Opens the two small menus one after the other by the game's own paths, when neither is open, and checks each:
     * PipboyHolotapeMenu by PipboyManager::PlayPipboyLoadHolotapeAnim with a game holotape (once the Pip-Boy is up,
     * OnPipboyOpened, OG 1299608, shows it), ExamineConfirmMenu by ExamineMenu::ShowConfirmMenu from the inspect menu. Each
     * is closed again the way it came.
     */
    static Step runSmallMenus(Context& ctx)
    {
        enum class Phase : std::uint8_t
        {
            Start,
            HolotapeOpen,
            HolotapeClose,
            PipboyDown,
            InspectOpen,
            ConfirmOpen,
            ConfirmClose,
            InspectClose,
        };

        struct State
        {
            Phase phase = Phase::Start;
            std::uint32_t since = 0;
            std::string passed;
            std::optional<Step> failure;
        };

        auto& state = ctx.state<State>();
        const auto* ui = RE::UI::GetSingleton();
        const auto waited = ctx.frame() - state.since;
        const bool holotape = ui->GetMenuOpen(RE::PipboyHolotapeMenu::MENU_NAME);
        const bool confirm = ui->GetMenuOpen(RE::ExamineConfirmMenu::MENU_NAME);
        const bool examine = ui->GetMenuOpen(RE::ExamineMenu::MENU_NAME);
        const auto enter = [&](const Phase a_phase) {
            state.phase = a_phase;
            state.since = ctx.frame();
            return Step::next();
        };
        const auto fail = [&](std::string a_why) {
            if (!state.failure) {
                state.failure = Step::fail(std::move(a_why));
            }
        };
        const auto check = [&](const std::string_view a_menu) {
            auto result = checkSmallMenus(ctx);
            if (result.outcome == Step::Outcome::Fail) {
                fail(std::move(result.message));
            } else {
                state.passed += std::format("{} ", a_menu);
            }
        };
        const auto hide = [&](const std::string_view a_menu) {
            if (waited % 60 == 1) {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::BSFixedString(a_menu), RE::UI_MESSAGE_TYPE::kHide);
            }
        };

        switch (state.phase) {
        case Phase::Start:
            if (holotape || confirm) {
                return checkSmallMenus(ctx);
            }
            if (auto* note = findGameHolotape()) {
                ctx.note("holotape", std::format("{:08X} {}", note->GetFormID(), note->programFile.c_str()));
                RE::PipboyManager::GetSingleton()->PlayPipboyLoadHolotapeAnim(note, true);
                return enter(Phase::HolotapeOpen);
            }
            fail("there is no game holotape");
            return enter(Phase::PipboyDown);
        case Phase::HolotapeOpen:
            if (!holotape || waited < 30) {
                if (waited < 400) {
                    return Step::next();
                }
                fail("PlayPipboyLoadHolotapeAnim opened no PipboyHolotapeMenu");
                return enter(Phase::PipboyDown);
            }
            check(RE::PipboyHolotapeMenu::MENU_NAME);
            return enter(Phase::HolotapeClose);
        case Phase::HolotapeClose:
            if (holotape && waited < 600) {
                hide(RE::PipboyHolotapeMenu::MENU_NAME);
                return Step::next();
            }
            if (holotape) {
                fail("PipboyHolotapeMenu didn't close");
            }
            return enter(Phase::PipboyDown);
        case Phase::PipboyDown:
            if (!lowerPipboy(waited)) {
                if (waited < 600) {
                    return Step::next();
                }
                fail("the Pip-Boy the holotape raised didn't go down");
                return state.failure ? *state.failure : Step::fail("no outcome");
            }
            if (waited < 60) {
                return Step::next();
            }
            if (examine) {
                fail("ExamineMenu is open already");
                return *state.failure;
            }
            if (const auto wrong = openInspectMenu(ctx)) {
                fail(std::format("can't open the inspect menu: {}", *wrong));
                return *state.failure;
            }
            return enter(Phase::InspectOpen);
        case Phase::InspectOpen:
            if (!examine || waited < 30) {
                if (waited < 400) {
                    return Step::next();
                }
                fail("ExamineMenu didn't open");
                return enter(Phase::InspectClose);
            }
            if (const auto menu = ui->GetMenu<RE::ExamineMenu>()) {
                auto* data = new RE::ExamineConfirmMenu::InitData(RE::BSFixedString("RE Bench"), RE::BSFixedStringCS("OK"), RE::ExamineConfirmMenu::CONFIRM_TYPE::kSimple);
                menu->ShowConfirmMenu(data, new ProbeConfirmCallback(menu.get()));
                return enter(Phase::ConfirmOpen);
            }
            fail("ExamineMenu reads as open but isn't there");
            return enter(Phase::InspectClose);
        case Phase::ConfirmOpen:
            if (!confirm || waited < 30) {
                if (waited < 400) {
                    return Step::next();
                }
                fail("ShowConfirmMenu opened no ExamineConfirmMenu");
                return enter(Phase::InspectClose);
            }
            check(RE::ExamineConfirmMenu::MENU_NAME);
            return enter(Phase::ConfirmClose);
        case Phase::ConfirmClose:
            if (confirm && waited < 600) {
                hide(RE::ExamineConfirmMenu::MENU_NAME);
                return Step::next();
            }
            if (confirm) {
                fail("ExamineConfirmMenu didn't close");
            }
            return enter(Phase::InspectClose);
        case Phase::InspectClose:
            if (examine) {
                if (waited < 600) {
                    hide(RE::ExamineMenu::MENU_NAME);
                    return Step::next();
                }
                fail("ExamineMenu didn't close");
            } else if (waited < 60) {
                return Step::next();
            }
            return state.failure ? *state.failure : Step::pass(state.passed);
        }
        return Step::fail("no such phase");
    }

    REBENCH_PROBE("S1", "small-menus", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 4200,
            .description = "plays a game holotape on the Pip-Boy and asks a question in the inspect menu (a weapon or armor must be equipped): PipboyHolotapeMenu's and "
                           "ExamineConfirmMenu's members read as what they are; or checks the one that is open",
        },
        runSmallMenus);
}
