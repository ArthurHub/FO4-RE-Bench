// The small round: the VR addresses found for bindings that were VR: broken (ContainerMenu::TakeAllItems,
// SitWaitMenu::OnExitFurniture), Workshop::FreeBuild's VR stand-in, the 1.11.x layout of Archive2::Index's entries, and
// CookingMenu and RobotModMenu opened by the game's own paths.

#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <ranges>

#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        namespace game = f4cf::game;

        constexpr RE::TESFormID BOBBY_PIN = 0xA;
        constexpr std::uint32_t PIN_COUNT = 7;
        // Fallout4.esm's WorkbenchChemistryA, a type 5 (alchemy) bench; any other of that type does as well
        constexpr RE::TESFormID CHEMISTRY_BENCH = 0x12F2F5;
        // DLCRobot.esm's WorkbenchRobot and DLC01CompWorkbenchBot, the bot the bench builds (it has DLC01ModdableBot)
        constexpr RE::TESFormID ROBOT_BENCH = 0x001F16;
        constexpr RE::TESFormID WORKBENCH_BOT = 0x011079;

        template <class T>
        RE::Scaleform::Ptr<T> openMenu()
        {
            const auto ui = RE::UI::GetSingleton();
            return ui->GetMenuOpen<T>() ? ui->GetMenu<T>() : nullptr;
        }

        bool isBool(const bool& a_flag)
        {
            return *reinterpret_cast<const std::uint8_t*>(&a_flag) <= 1;
        }

        /**
         * Where a reference placed in front of the player goes: a_distance units along its heading, on its floor.
         */
        RE::NiPoint3 inFront(const float a_distance)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            auto position = player->data.location;
            position.x += std::sin(player->data.angle.z) * a_distance;
            position.y += std::cos(player->data.angle.z) * a_distance;
            return position;
        }

        /**
         * Places a_object a_distance units in front of the player as the probe's own reference; null when it isn't placed.
         */
        RE::NiPointer<RE::TESObjectREFR> placeOwn(Context& a_ctx, RE::TESBoundObject& a_object, const RE::NiPoint3& a_position, RE::ObjectRefHandle& a_handle)
        {
            a_handle = game::placeInWorld(a_object, a_position, RE::PlayerCharacter::GetSingleton()->data.angle.z);
            auto reference = a_handle.get();
            if (reference) {
                a_ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void deleteOwn(Context& a_ctx, const RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle.get()) {
                a_ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
        }

        // --- ContainerMenu::TakeAllItems

        using ItemCounts = std::map<RE::TESBoundObject*, std::uint32_t>;

        /**
         * How many of each item the player has.
         */
        ItemCounts playerItems()
        {
            ItemCounts counts;
            if (auto* list = RE::PlayerCharacter::GetSingleton()->inventoryList) {
                const RE::BSAutoReadLock lock{ list->rwLock };
                for (const auto& item : list->data) {
                    counts[item.object] += item.GetCount();
                }
            }
            return counts;
        }

        /**
         * Takes from the player what it has beyond a_before; says how many kinds of items that were.
         */
        std::uint32_t takeBack(const ItemCounts& a_before)
        {
            std::uint32_t kinds = 0;
            for (const auto& [object, count] : playerItems()) {
                const auto had = a_before.contains(object) ? a_before.at(object) : 0;
                if (object && count > had) {
                    RE::TESObjectREFR::RemoveItemData data(object, static_cast<std::int32_t>(count - had));
                    RE::PlayerCharacter::GetSingleton()->RemoveItem(data);
                    ++kinds;
                }
            }
            return kinds;
        }

        /**
         * Places a container, puts bobby pins in it, opens ContainerMenu on it and takes all: the pins move to the player
         * and the menu closes. VR takes them over the next frames (a queued job), flat at once. The player gives everything
         * back: a test cell's container holds hundreds of each item, under whose weight the game refuses fast travel.
         */
        Step takeAllItems(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle container;
                std::uint32_t since = 0;
                std::uint32_t playerBefore = 0;
                std::optional<ItemCounts> itemsBefore;
                int phase = 0;
            };

            auto& state = ctx.state<State>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
            const auto ui = RE::UI::GetSingleton();
            const bool isOpen = ui->GetMenuOpen(RE::ContainerMenu::MENU_NAME);
            const auto waited = ctx.frame() - state.since;
            const auto container = state.container.get();

            const auto finish = [&](Step a_outcome) {
                if (isOpen) {
                    RE::UIMessageQueue::GetSingleton()->AddMessage(RE::ContainerMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                }
                deleteOwn(ctx, state.container);
                if (state.itemsBefore) {
                    ctx.note("taken back from the player", std::format("{} kinds of items", takeBack(*state.itemsBefore)));
                }
                return a_outcome;
            };

            switch (state.phase) {
            case 0: {
                if (isOpen) {
                    return Step::fail("ContainerMenu is open already");
                }
                const auto model = re::findInPlayerCell([](RE::TESObjectREFR& reference) {
                    return reference.GetObjectReference()->GetFormType() == RE::ENUM_FORM_ID::kCONT && !reference.GetLock();
                });
                if (!model || !pin) {
                    return Step::fail("the cell has no container without a lock, or there is no bobby pin");
                }
                const auto placed = placeOwn(ctx, *model->GetObjectReference(), inFront(150.0f), state.container);
                if (!placed) {
                    return Step::fail("the container wasn't placed");
                }
                ctx.note("container", std::format("{:08X} of {:08X}", placed->GetFormID(), model->GetObjectReference()->GetFormID()));
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 1:
                if (!container || !container->Get3D()) {
                    return waited < 300 ? Step::next() : finish(Step::fail("the container's 3D never loaded"));
                }
                game::addToInventory(*container, *pin, PIN_COUNT);
                if (container->GetInventoryObjectCount(pin) != PIN_COUNT) {
                    return finish(Step::fail("the container didn't take the bobby pins"));
                }
                RE::ContainerMenu::OpenContainerMenu(*container, static_cast<RE::ContainerMenuMode>(0), false);
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            case 2:
                if (!isOpen || waited < 30) {
                    return waited < 400 ? Step::next() : finish(Step::fail("ContainerMenu didn't open"));
                }
                if (const auto menu = openMenu<RE::ContainerMenu>()) {
                    state.playerBefore = player.GetInventoryObjectCount(pin);
                    state.itemsBefore = playerItems();
                    menu->TakeAllItems();
                    state.phase = 3;
                    state.since = ctx.frame();
                    return Step::next();
                }
                return finish(Step::fail("ContainerMenu reads as open but isn't there"));
            case 4: {
                // the container's own items came along: a book among them opens ExamineMenu (1.11.240, VR), closed here
                const bool examine = ui->GetMenuOpen(RE::ExamineMenu::MENU_NAME);
                if (examine && waited < 300) {
                    if (waited % 30 == 1) {
                        RE::UIMessageQueue::GetSingleton()->AddMessage(RE::ExamineMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                    }
                    ctx.note("ExamineMenu", "opened by a taken item, closed");
                    return Step::next();
                }
                if (!examine && waited < 60) {
                    return Step::next();
                }
                return finish(examine ? Step::fail("a taken item opened ExamineMenu, which didn't close") : Step::pass("the pins moved to the player and the menu closed"));
            }
            default: {
                const auto inContainer = container ? container->GetInventoryObjectCount(pin) : PIN_COUNT;
                const auto withPlayer = player.GetInventoryObjectCount(pin);
                const bool taken = inContainer == 0 && withPlayer >= state.playerBefore + PIN_COUNT;
                if ((!taken || isOpen) && waited < 600) {
                    return Step::next();
                }
                ctx.note("frames", std::to_string(waited));
                ctx.note("pins", std::format("container {}, player {} then {}", inContainer, state.playerBefore, withPlayer));
                ctx.note("menu", isOpen ? "still open" : "closed");
                if (!taken) {
                    return finish(Step::fail("TakeAllItems left the pins in the container"));
                }
                if (isOpen) {
                    return finish(Step::fail("TakeAllItems took the pins but left the menu open"));
                }
                state.phase = 4;
                state.since = ctx.frame();
                return Step::next();
            }
            }
        }

        // --- SitWaitMenu::OnExitFurniture

        /**
         * A furniture OnEnterFurniture shows SitWaitMenu for: no workbench, sittable, not a bed (OG 562238's checks).
         */
        bool isSeat(const RE::TESFurniture& a_furniture)
        {
            constexpr std::uint32_t CAN_SIT = 0x40000000;
            constexpr std::uint32_t CAN_SLEEP = 0x80000000;
            if (a_furniture.wbData.type != RE::WorkbenchData::Type::kNone || (a_furniture.furnFlags & CAN_SIT) == 0 || (a_furniture.furnFlags & CAN_SLEEP) != 0) {
                return false;
            }
            // OnEnterFurniture also skips a base with one of two keywords, one a default object (VR/OG +0x708 of the
            // manager: a furniture keyword); a seat with none of the furniture keywords is safe
            const auto* objects = RE::BGSDefaultObjectManager::GetSingleton();
            for (const auto which : { RE::DEFAULT_OBJECT::kKeywordSpecialFurniture,
                     RE::DEFAULT_OBJECT::kKeywordFurnitureForces1stPerson,
                     RE::DEFAULT_OBJECT::kKeywordFurnitureForces3rdPerson,
                     RE::DEFAULT_OBJECT::kKeywordActivatorFurnitureNoPlayer }) {
                if (const auto* keyword = objects->GetDefaultObject<RE::BGSKeyword>(which); keyword && a_furniture.HasKeyword(keyword)) {
                    return false;
                }
            }
            return true;
        }

        /**
         * OnEnterFurniture shows SitWaitMenu for a seat of the probe's; OnExitFurniture hides it again.
         */
        Step exitFurniture(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle seat;
                std::uint32_t since = 0;
                int phase = 0;
                std::size_t next = 0;
                std::string refused;
            };

            // OnEnterFurniture's gate after the furniture checks: PlayerCharacter::CanPassTime(seat, false, true)
            using canPassTime_t = bool (*)(RE::PlayerCharacter*, RE::TESObjectREFR*, bool, bool);
            static REL::Relocation<canPassTime_t> canPassTime{ REL::RelocationID(763175, 2232915) };
            constexpr std::size_t MAX_SEATS = 12;

            auto& state = ctx.state<State>();
            const bool isOpen = RE::UI::GetSingleton()->GetMenuOpen(RE::SitWaitMenu::MENU_NAME);
            const auto waited = ctx.frame() - state.since;
            const auto seat = state.seat.get();
            const auto finish = [&](Step a_outcome) {
                if (isOpen) {
                    RE::UIMessageQueue::GetSingleton()->AddMessage(RE::SitWaitMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                }
                deleteOwn(ctx, state.seat);
                return a_outcome;
            };

            switch (state.phase) {
            case 0: {
                if (isOpen) {
                    return Step::fail("SitWaitMenu is open already");
                }
                auto& furniture = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>();
                const auto found = std::find_if(furniture.begin() + std::min<std::size_t>(state.next, furniture.size()), furniture.end(), [](RE::TESFurniture* form) {
                    return form && isSeat(*form);
                });
                if (found == furniture.end() || state.refused.size() > MAX_SEATS * 9) {
                    ctx.note("refused", state.refused);
                    ctx.note("CanPassTime without a seat", std::to_string(canPassTime(RE::PlayerCharacter::GetSingleton(), nullptr, false, true)));
                    return Step::fail("OnEnterFurniture showed SitWaitMenu for none of the seats tried");
                }
                state.next = static_cast<std::size_t>(found - furniture.begin()) + 1;
                const auto placed = placeOwn(ctx, **found, inFront(150.0f), state.seat);
                if (!placed) {
                    return Step::fail("the seat wasn't placed");
                }
                ctx.note("seat", std::format("{:08X}", (*found)->GetFormID()));
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 1:
                if (!seat || !seat->Get3D()) {
                    return waited < 300 ? Step::next() : finish(Step::fail("the seat's 3D never loaded"));
                }
                if (!canPassTime(RE::PlayerCharacter::GetSingleton(), seat.get(), false, true)) {
                    // a seat the engine won't wait on (a keyword, its owner, a crime): the next one
                    state.refused += std::format("{:08X} ", seat->GetObjectReference()->GetFormID());
                    deleteOwn(ctx, state.seat);
                    state.phase = 0;
                    return Step::next();
                }
                RE::SitWaitMenu::OnEnterFurniture(state.seat);
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            case 2:
                if (!isOpen || waited < 30) {
                    if (waited < 90) {
                        return Step::next();
                    }
                    // OnEnterFurniture skips a seat whose base has one of two keywords (OG 273500, a default object): the next one
                    state.refused += std::format("{:08X} (no menu) ", seat ? seat->GetObjectReference()->GetFormID() : 0);
                    deleteOwn(ctx, state.seat);
                    state.phase = 0;
                    return Step::next();
                }
                RE::SitWaitMenu::OnExitFurniture();
                state.phase = 3;
                state.since = ctx.frame();
                return Step::next();
            default:
                if (isOpen) {
                    return waited < 300 ? Step::next() : finish(Step::fail("OnExitFurniture left SitWaitMenu open"));
                }
                ctx.note("frames", std::to_string(waited));
                if (!state.refused.empty()) {
                    ctx.note("refused", state.refused);
                }
                return finish(Step::pass("OnEnterFurniture showed SitWaitMenu and OnExitFurniture hid it"));
            }
        }

        // --- Workshop::FreeBuild

        /**
         * FreeBuild answers without the missing-ID box; VR has no free build (no WorkshopAllowFreeBuild_DO), so false
         * there. Flat outside a workshop is false as well.
         */
        Step freeBuild(Context& ctx)
        {
            const bool free = RE::Workshop::FreeBuild();
            ctx.note("FreeBuild", free ? "true" : "false");
            if (REL::Module::IsVR() && free) {
                return Step::fail("FreeBuild is true on VR");
            }
            return Step::pass();
        }

        // --- BSResource::Archive2::Index::Entry

        /**
         * Where the running game keeps an entry's fields, as Index::Entry::operator= copies them (OG 1046494, VR
         * 0x1BF4ED0, 1.10.984 and 1.11.x 2269351).
         */
        struct EntryOffsets
        {
            std::size_t dataFileIndex;
            std::size_t chunkCount;
            std::size_t chunkOffsetOrType;
            std::size_t body;
            std::size_t stringName;
        };

        EntryOffsets entryOffsets()
        {
            return REL::Module::IsAE() ? EntryOffsets{ 0xC, 0xE, 0x10, 0x18, 0x28 } : EntryOffsets{ 0xC, 0xD, 0xE, 0x10, 0x20 };
        }

        template <class T>
        void put(std::array<std::byte, 0x40>& a_entry, const std::size_t a_offset, const T a_value)
        {
            std::memcpy(a_entry.data() + a_offset, &a_value, sizeof(T));
        }

        /**
         * Lays out a chunk entry and a loose one, has the engine's Entry::operator= copy each into a zeroed entry, and reads
         * the copies through EntryHeader's and Entry's accessors. The engine decides chunk or loose by chunkOffsetOrType
         * at its own offset and copies only the fields it knows: padding filled with 0xAA stays behind.
         */
        Step archiveEntry(Context& ctx)
        {
            using Entry = RE::BSResource::Archive2::Index::Entry;
            using copy_t = void* (*)(void*, const void*);
            static REL::Relocation<copy_t> copy{ REL::RelocationID(1046494, 2269351) };

            const auto at = entryOffsets();
            const std::uint16_t dataFile = REL::Module::IsAE() ? 0x0123 : 0x23;
            std::string wrong;
            for (const bool chunk : { true, false }) {
                alignas(16) std::array<std::byte, 0x40> source{};
                alignas(16) std::array<std::byte, 0x40> target{};
                source.fill(std::byte{ 0xAA });
                put<std::uint32_t>(source, 0x0, 0x11111111); // nameID
                put<std::uint32_t>(source, 0x4, 0x22222222);
                put<std::uint32_t>(source, 0x8, 0x33333333);
                if (REL::Module::IsAE()) {
                    put<std::uint16_t>(source, at.dataFileIndex, dataFile);
                } else {
                    put<std::uint8_t>(source, at.dataFileIndex, static_cast<std::uint8_t>(dataFile));
                }
                put<std::uint8_t>(source, at.chunkCount, 0x45);
                put<std::uint16_t>(source, at.chunkOffsetOrType, chunk ? 0x0067 : 0);
                put<std::uint64_t>(source, at.body, chunk ? 0x1122334455667788 : 0x1234); // dataFileOffset, or a location never followed
                put<std::uint64_t>(source, at.body + 8, chunk ? 0x0DDEEFF099AABBCC : 0); // the sizes, or an empty nameText
                put<std::uint64_t>(source, at.stringName, 0); // an empty stringName
                copy(target.data(), source.data());

                const auto& entry = *reinterpret_cast<const Entry*>(target.data());
                const auto kind = chunk ? "chunk" : "loose";
                ctx.note(std::format("{} entry", kind),
                    std::format("index {:X}, chunks {:X}, offset or type {:X}, chunk {}",
                        entry.GetDataFileIndex(),
                        entry.GetChunkCount(),
                        entry.GetChunkOffsetOrType(),
                        entry.IsChunk()));
                if (entry.GetDataFileIndex() != dataFile || entry.GetChunkCount() != 0x45 || entry.IsChunk() != chunk || entry.IsLoose() == chunk) {
                    wrong += std::format("the {} entry's header reads wrong; ", kind);
                } else if (chunk && (entry.GetChunk().dataFileOffset != 0x1122334455667788 || entry.GetChunk().compressedSize != 0x99AABBCC ||
                                        entry.GetChunk().uncompressedSize != 0x0DDEEFF0)) {
                    wrong += "the chunk entry's chunk reads wrong; ";
                } else if (!chunk && reinterpret_cast<std::uintptr_t>(entry.GetLoose().location) != 0x1234) {
                    wrong += "the loose entry's location reads wrong; ";
                } else if (!entry.GetStringName().empty()) {
                    wrong += std::format("the {} entry's stringName isn't empty; ", kind);
                }
            }
            return wrong.empty() ? Step::pass("the engine's copies read right through the accessors, chunk and loose") : Step::fail(wrong);
        }

        // --- CookingMenu and RobotModMenu

        /**
         * A workbench menu a probe opens: waits for it, checks it once, closes it and deletes what the probe placed.
         */
        struct BenchScene
        {
            RE::ObjectRefHandle bench;
            RE::ObjectRefHandle bot;
            std::uint32_t since = 0;
            int phase = 0;
            std::optional<Step> outcome;
        };

        Step closeBenchScene(Context& a_ctx, BenchScene& a_state, const std::string_view a_menu)
        {
            const bool isOpen = RE::UI::GetSingleton()->GetMenuOpen(RE::BSFixedString(a_menu));
            const auto waited = a_ctx.frame() - a_state.since;
            if (isOpen) {
                if (waited % 60 == 1) {
                    RE::UIMessageQueue::GetSingleton()->AddMessage(RE::BSFixedString(a_menu), RE::UI_MESSAGE_TYPE::kHide);
                }
                return waited < 600 ? Step::next() : Step::fail(std::format("{} didn't close; the check said: {}", a_menu, a_state.outcome->message));
            }
            deleteOwn(a_ctx, a_state.bot);
            deleteOwn(a_ctx, a_state.bench);
            return *a_state.outcome;
        }

        /**
         * Places a type 5 (alchemy) workbench and opens its menu with ShowCraftingMenu, which shows CookingMenu for that type
         * (OG 877836): the open menu is a CookingMenu by its RTTI, and its members read as what they are.
         */
        Step cookingMenu(Context& ctx)
        {
            auto& state = ctx.state<BenchScene>();
            const auto ui = RE::UI::GetSingleton();
            const auto waited = ctx.frame() - state.since;
            if (state.outcome) {
                return closeBenchScene(ctx, state, "CookingMenu");
            }
            if (state.phase == 0) {
                if (ui->GetMenuOpen("CookingMenu")) {
                    return Step::fail("CookingMenu is open already");
                }
                auto* bench = RE::TESForm::GetFormByID<RE::TESFurniture>(CHEMISTRY_BENCH);
                if (!bench || bench->wbData.type != RE::WorkbenchData::Type::kAlchemy) {
                    auto& furniture = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>();
                    const auto found = std::ranges::find_if(furniture, [](RE::TESFurniture* form) {
                        return form && form->wbData.type == RE::WorkbenchData::Type::kAlchemy;
                    });
                    bench = found != furniture.end() ? *found : nullptr;
                }
                if (!bench) {
                    return Step::fail("there is no alchemy (type 5) workbench");
                }
                const auto placed = placeOwn(ctx, *bench, inFront(200.0f), state.bench);
                if (!placed) {
                    return Step::fail("the workbench wasn't placed");
                }
                ctx.note("workbench", std::format("{:08X}", bench->GetFormID()));
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            const auto reference = state.bench.get();
            if (state.phase == 1) {
                if (!reference || !reference->Get3D()) {
                    if (waited < 300) {
                        return Step::next();
                    }
                    state.outcome = Step::fail("the workbench's 3D never loaded");
                    return Step::next();
                }
                RE::UIUtils::ShowCraftingMenu(reference.get());
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            }
            if (!ui->GetMenuOpen("CookingMenu") || waited < 30) {
                if (waited < 400) {
                    return Step::next();
                }
                state.outcome = Step::fail("ShowCraftingMenu showed no CookingMenu for the alchemy workbench");
                return Step::next();
            }
            const auto menu = openMenu<RE::CookingMenu>();
            const auto rtti = menu ? re::rttiName(menu.get()) : std::nullopt;
            ctx.note("menu", rtti ? rtti->name : "none");
            if (!rtti || rtti->name != "CookingMenu") {
                state.outcome = Step::fail("the open menu isn't a CookingMenu by its RTTI");
            } else {
                const auto& recipes = menu->availableRecipes;
                ctx.note("availableRecipes", std::format("{} of {}", recipes.size(), recipes.capacity()));
                const bool arrayOk = recipes.size() <= recipes.capacity() && recipes.capacity() < 100000 && (recipes.empty() || recipes.data());
                state.outcome = arrayOk && isBool(menu->filledModSlots) && isBool(menu->selectedValidRecipe)
                                    ? Step::pass("CookingMenu, its array and flags where the layout has them")
                                    : Step::fail("CookingMenu's array or flags behind ExamineMenu don't read right");
            }
            state.since = ctx.frame();
            return Step::next();
        }

        /**
         * Opens RobotModMenu as the robot workbench's selection callback does (OG 1454553): a bot of DLCRobot.esm at a robot
         * workbench of the probe's, sent in a WorkbenchMenuBase::InitParams with SendUIPtrMessage. The open menu is a
         * RobotModMenu by its RTTI, also through its BSTEventSink<ActorCPMEvent> base, and its array reads as one.
         */
        Step robotModMenu(Context& ctx)
        {
            auto& state = ctx.state<BenchScene>();
            const auto ui = RE::UI::GetSingleton();
            const auto waited = ctx.frame() - state.since;
            if (state.outcome) {
                return closeBenchScene(ctx, state, "RobotModMenu");
            }
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (state.phase == 0) {
                if (ui->GetMenuOpen("RobotModMenu")) {
                    return Step::fail("RobotModMenu is open already");
                }
                auto* bench = handler->LookupForm<RE::TESFurniture>(ROBOT_BENCH, "DLCRobot.esm");
                auto* bot = handler->LookupForm<RE::TESNPC>(WORKBENCH_BOT, "DLCRobot.esm");
                if (!bench || bench->wbData.type != RE::WorkbenchData::Type::kRobotMod || !bot) {
                    return Step::fail("DLCRobot.esm's robot workbench or workbench bot isn't there");
                }
                const auto position = inFront(250.0f);
                if (!placeOwn(ctx, *bench, position, state.bench) || !placeOwn(ctx, *bot, position, state.bot)) {
                    state.outcome = Step::fail("the workbench or the bot wasn't placed");
                    return Step::next();
                }
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            const auto bench = state.bench.get();
            const auto bot = state.bot.get();
            if (state.phase == 1) {
                if (!bench || !bot || !bench->Get3D() || !bot->Get3D()) {
                    if (waited < 300) {
                        return Step::next();
                    }
                    state.outcome = Step::fail("the workbench's or the bot's 3D never loaded");
                    return Step::next();
                }
                // InitParams with the engine's defaults (small/init-params), then the callback's fields; the menu takes the memory
                auto* params = new (RE::malloc(sizeof(RE::WorkbenchMenuBase::InitParams))) RE::WorkbenchMenuBase::InitParams();
                params->workbenchFurniture = state.bench;
                params->actor.reset(bot->As<RE::Actor>());
                params->botCompanion = true;
                RE::BSUIMessageData::SendUIPtrMessage("RobotModMenu", RE::UI_MESSAGE_TYPE::kShow, params);
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            }
            if (!ui->GetMenuOpen("RobotModMenu") || waited < 30) {
                if (waited < 400) {
                    return Step::next();
                }
                state.outcome = Step::fail("SendUIPtrMessage opened no RobotModMenu");
                return Step::next();
            }
            const auto menu = openMenu<RE::RobotModMenu>();
            const auto rtti = menu ? re::rttiName(menu.get()) : std::nullopt;
            const auto* sink = menu ? static_cast<RE::BSTEventSink<RE::ActorCPMEvent>*>(menu.get()) : nullptr;
            const auto sinkRtti = sink ? re::rttiName(sink) : std::nullopt;
            ctx.note("menu", std::format("{}, its sink {}", rtti ? rtti->name : "none", sinkRtti ? sinkRtti->name : "none"));
            if (!rtti || rtti->name != "RobotModMenu" || !sinkRtti || sinkRtti->name != "RobotModMenu") {
                state.outcome = Step::fail("the open menu isn't a RobotModMenu by its RTTI, or its ActorCPMEvent sink isn't where the layout has it");
            } else {
                const auto& array = menu->cachedResistInfo;
                ctx.note("cachedResistInfo", std::format("{} of {}", array.size(), array.capacity()));
                const bool arrayOk = array.size() <= array.capacity() && array.capacity() < 100000 && (array.empty() || array.data());
                state.outcome = arrayOk && isBool(menu->headTracking) && isBool(menu->botInitialized) && isBool(menu->baseBotBuilt)
                                    ? Step::pass("RobotModMenu, its sink, array and flags where the layout has them")
                                    : Step::fail("RobotModMenu's array or flags don't read right");
            }
            state.since = ctx.frame();
            return Step::next();
        }

        /**
         * The bytes a_from..a_from+a_count of a_bytes in hex, for a note.
         */
        std::string hexBytes(const std::uint8_t* a_bytes, const std::size_t a_from, const std::size_t a_count)
        {
            std::string out;
            for (std::size_t i = a_from; i < a_from + a_count; ++i) {
                out += std::format("{:02X} ", a_bytes[i]);
            }
            return out;
        }

        /**
         * Builds a WorkbenchMenuBase::InitParams with the engine's constructor and one with CL's, both over zeroed memory,
         * and compares them byte for byte up to the bot flag (+0x20, which neither constructor writes).
         */
        Step initParams(Context& ctx)
        {
            using Params = RE::WorkbenchMenuBase::InitParams;
            alignas(Params) std::array<std::uint8_t, sizeof(Params)> engine{};
            alignas(Params) std::array<std::uint8_t, sizeof(Params)> ours{};
            using ctor_t = Params* (*)(Params*);
            static REL::Relocation<ctor_t> ctor{ REL::RelocationID(477218, 2224928) };
            ctor(reinterpret_cast<Params*>(engine.data()));
            new (ours.data()) Params();
            ctx.note("engine 18..1F", hexBytes(engine.data(), 0x18, 8));
            ctx.note("ours 18..1F", hexBytes(ours.data(), 0x18, 8));
            if (std::memcmp(engine.data(), ours.data(), 0x20) != 0) {
                return Step::fail("CL's InitParams constructor leaves other bytes than the engine's");
            }
            const auto& params = *reinterpret_cast<const Params*>(ours.data());
            return !params.inspectMode && params.showFeaturedItemMessage ? Step::pass("CL's InitParams matches the engine's constructor (1C clear, 1F set)")
                                                                         : Step::fail("the flags don't read as the engine wrote them");
        }
    }

    REBENCH_PROBE("small", "init-params", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 2,
            .description = "WorkbenchMenuBase::InitParams: CL's constructor leaves the same bytes as the engine's (OG 477218)",
        },
        initParams);

    REBENCH_PROBE("small", "take-all-items", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "places a container with 7 bobby pins, opens ContainerMenu on it and calls TakeAllItems: the pins move to the player and the menu closes; the player "
                           "gives all back and the container is deleted",
        },
        takeAllItems);

    REBENCH_PROBE("small", "exit-furniture", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2500,
            .description = "places a seat, OnEnterFurniture shows SitWaitMenu for it and OnExitFurniture hides it; the seat is deleted",
        },
        exitFurniture);

    REBENCH_PROBE("small", "free-build", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2,
            .description = "Workshop::FreeBuild answers (false on VR, which has no free build)",
        },
        freeBuild);

    REBENCH_PROBE("small", "archive-entry", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 2,
            .description =
                "the engine's Index::Entry::operator= copies a chunk and a loose entry: the copies read right through EntryHeader's and Entry's accessors (1.11.x's wider layout)",
        },
        archiveEntry);

    REBENCH_PROBE("small", "cooking-menu", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 1500,
            .description =
                "places a chemistry (alchemy) workbench and opens it with ShowCraftingMenu: CookingMenu by its RTTI, its array and flags; then it is closed and the bench deleted",
        },
        cookingMenu);

    REBENCH_PROBE("small", "robot-mod-menu", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world", "plugin:DLCRobot.esm" },
            .frameBudget = 1500,
            .description = "places DLCRobot's robot workbench and workbench bot and opens RobotModMenu as the bench's selection does: its RTTI, its ActorCPMEvent sink, array and "
                           "flags; then it is closed and both deleted",
        },
        robotModMenu);
}
