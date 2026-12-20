// Slice S1: the corrections to what FO4-CommonLib already had. Unit tests in FO4-CommonLib cover those that need no game.

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    // BSGraphics::State::GetSingleton() gives the engine's own object, not a copy of it: the frame counter read through
    // a pointer kept from the first step goes up as the game draws
    REBENCH_PROBE("S1", "graphics-state", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 30,
            .description = "BSGraphics::State::GetSingleton() is the engine's object: its frame counter goes up behind a kept pointer",
        },
        [](Context& ctx) -> Step {
            struct Seen
            {
                const RE::BSGraphics::State* state = nullptr;
                std::uint32_t frameCount = 0;
            };
            auto& seen = ctx.state<Seen>();
            if (ctx.step() == 0) {
                seen.state = RE::BSGraphics::State::GetSingleton();
                seen.frameCount = seen.state->frameCount;
                return Step::next();
            }
            if (ctx.step() < 10) {
                return Step::next();
            }
            const auto* state = RE::BSGraphics::State::GetSingleton();
            ctx.note("backBuffer", std::format("{}x{}", state->backBufferWidth, state->backBufferHeight));
            ctx.note("frameCount", std::format("{} to {}", seen.frameCount, seen.state->frameCount));
            if (state != seen.state) {
                return Step::fail("another object ten frames later");
            }
            if (seen.state->frameCount <= seen.frameCount) {
                return Step::fail("the frame counter stands still");
            }
            return Step::pass("the frame counter goes up behind the kept pointer");
        });

    // BSGraphics::RenderTargetManager::GetSingleton(): the same object each time, whose first render targets have a size
    // a screen can have. Behind the targets: the dynamic resolution is a share of the screen, and each target in use has
    // a size, which a wrong offset or length of the arrays wouldn't give.
    REBENCH_PROBE("S1", "render-target-manager", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "BSGraphics::RenderTargetManager::GetSingleton() is the engine's object: its main render target has a size, its dynamic resolution and its targets' "
                           "arrays read right",
        },
        [](Context& ctx) -> Step {
            const auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
            const auto& main = manager->renderTargetData[0];
            ctx.note("target 0", std::format("{}x{}, format {}", main.width, main.height, std::to_underlying(main.format)));
            using Manager = RE::BSGraphics::RenderTargetManager;
            const float widthRatio = manager->GetMember(&Manager::dynamicWidthRatio);
            const float heightRatio = manager->GetMember(&Manager::dynamicHeightRatio);
            ctx.note("dynamic resolution", std::format("{} x {}", widthRatio, heightRatio));
            if (manager != RE::BSGraphics::RenderTargetManager::GetSingleton()) {
                return Step::fail("another object on the second call");
            }
            if (main.width < 320 || main.width > 16384 || main.height < 200 || main.height > 16384) {
                return Step::fail("render target 0 has no size a screen can have");
            }
            if (!(widthRatio >= 0.1f && widthRatio <= 1.0f && heightRatio >= 0.1f && heightRatio <= 1.0f)) {
                return Step::fail("the dynamic resolution is no share of the screen");
            }
            const auto& renderTargets = manager->GetMember(&Manager::renderTargetID);
            const auto& depthTargets = manager->GetMember(&Manager::depthStencilTargetID);
            constexpr auto isUnused = static_cast<std::uint32_t>(-1);
            const auto isSize = [](const std::uint32_t width, const std::uint32_t height) {
                return width > 0 && width <= 16384 && height > 0 && height <= 16384;
            };
            int used = 0;
            int usedDepth = 0;
            for (std::uint32_t target = 0; target < std::size(renderTargets); ++target) {
                if (renderTargets[target] == isUnused) {
                    continue;
                }
                const auto& data = manager->renderTargetData[target];
                if (renderTargets[target] >= 1024 || !isSize(data.width, data.height)) {
                    return Step::fail(std::format("render target {}: ID {}, {}x{}", target, renderTargets[target], data.width, data.height));
                }
                ++used;
            }
            // target 0 is the frame buffer's: it has an ID without being made, so maybe no size
            for (std::uint32_t target = 1; target < std::size(depthTargets); ++target) {
                if (depthTargets[target] == isUnused) {
                    continue;
                }
                const auto& data = manager->GetDepthStencilTargetData(target);
                if (depthTargets[target] >= 1024 || !isSize(data.width, data.height)) {
                    return Step::fail(std::format("depth stencil target {}: ID {}, {}x{}", target, depthTargets[target], data.width, data.height));
                }
                ++usedDepth;
            }
            ctx.note("targets in use", std::format("{} render, {} depth stencil", used, usedDepth));
            return used > 1 && usedDepth > 0 ? Step::pass() : Step::fail("no targets are in use");
        });

    // BSCRC32 gives what the game's own BSCRC32::GenerateCRC(uint&, void*, uint, uint) gives for the same bytes
    REBENCH_PROBE("S1", "crc32", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BSCRC32 of strings and numbers equals the game's BSCRC32::GenerateCRC of the same bytes",
        },
        [](Context& ctx) -> Step {
            using func_t = void (*)(std::uint32_t&, const void*, std::uint32_t, std::uint32_t);
            static REL::Relocation<func_t> generate{ REL::RelocationID(629915, 2267893) };

            for (const std::string_view text : { "a"sv, "123456789"sv, "Meshes\\Actors\\Character"sv, "\x80\xFF\x01"sv }) {
                std::uint32_t game = 0;
                generate(game, text.data(), static_cast<std::uint32_t>(text.size()), 0);
                if (const auto ours = RE::BSCRC32<std::string_view>()(text); ours != game) {
                    return Step::fail(std::format("a string of {} bytes: {:08X}, the game's is {:08X}", text.size(), ours, game));
                }
            }
            constexpr std::uint64_t number = 0x0123456789ABCDEF;
            std::uint32_t game = 0;
            generate(game, &number, sizeof(number), 0);
            ctx.note("crc of a number", std::format("{:08X}", game));
            if (RE::BSCRC32<std::uint64_t>()(number) != game) {
                return Step::fail("a number's hash differs");
            }
            return Step::pass("4 strings and a number");
        });

    // BGSInventoryItem::GetStackByID() gives the stack the engine's own lookup gives, for every stack the player
    // carries, and null past the last one
    REBENCH_PROBE("S1", "inventory-stacks", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "GetStackByID() equals the engine's lookup on every stack of the player's items, null past the last; GetIndexData() reads each stack's mods",
        },
        [](Context& ctx) -> Step {
            using func_t = RE::BGSInventoryItem::Stack* (*)(const RE::BGSInventoryItem*, std::uint32_t);
            static REL::Relocation<func_t> engineStack{ REL::RelocationID(1398059, 2194108) };

            auto* list = RE::PlayerCharacter::GetSingleton()->inventoryList;
            if (!list || list->data.empty()) {
                return Step::fail("the player carries nothing: player.additem first");
            }
            std::uint32_t stacks = 0;
            std::size_t mods = 0;
            const RE::BSAutoReadLock lock{ list->rwLock };
            for (const auto& item : list->data) {
                std::uint32_t index = 0;
                for (; const auto* stack = item.GetStackByID(index); ++index) {
                    if (stack != engineStack(&item, index)) {
                        return Step::fail(std::format("item {:08X}: stack {} is not the engine's", item.object->GetFormID(), index));
                    }
                    const auto* extra = stack->extra ? stack->extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr;
                    mods += extra ? extra->GetIndexData().size() : 0;
                }
                if (engineStack(&item, index) || item.GetStackByID(index + 5)) {
                    return Step::fail(std::format("item {:08X}: there is a stack past the last one, {}", item.object->GetFormID(), index));
                }
                stacks += index;
            }
            ctx.note("items", std::to_string(list->data.size()));
            ctx.note("stacks", std::to_string(stacks));
            ctx.note("object mods", std::to_string(mods));
            return Step::pass(std::format("{} stacks of {} items", stacks, list->data.size()));
        });

    // InventoryItemDisplayData's constructor, the engine's, reads the owner's handle and a UI entry's stack index: it
    // gives the name and the count of the player's item behind each inventory handle in use
    REBENCH_PROBE("S1", "inventory-display-data", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "InventoryItemDisplayData of the player's items that have an inventory handle (equipped ones do): name and count are the item's",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* interface = RE::BGSInventoryInterface::GetSingleton();
            const RE::ObjectRefHandle owner{ player };
            int checked = 0;
            for (const auto& agent : interface->agentArray) {
                if (agent.refCount == 0 || agent.itemOwner.get().get() != player) {
                    continue;
                }
                const auto* item = interface->RequestInventoryItem(agent.handleID);
                const auto* stack = item ? item->GetStackByID(0) : nullptr;
                if (!stack) {
                    continue;
                }
                RE::InventoryUserUIInterfaceEntry entry{};
                entry.invHandle.id = agent.handleID;
                entry.stackIndex.push_back(0);
                const RE::InventoryItemDisplayData data{ owner, entry };
                const std::string_view shown = data.itemName.c_str();
                const std::string_view name = const_cast<RE::BGSInventoryItem*>(item)->GetDisplayFullName(0);
                ctx.note(std::format("{:08X}", item->object->GetFormID()), std::format("{} x{}", shown, data.itemCount));
                if (shown != name || data.itemCount != stack->GetCount()) {
                    return Step::fail(std::format("'{}' x{} for the item '{}' x{}", shown, data.itemCount, name, stack->GetCount()));
                }
                ++checked;
            }
            if (checked == 0) {
                return Step::fail("no item of the player has an inventory handle: equip one first");
            }
            return Step::pass(std::format("{} items", checked));
        });

    /**
     * Takes every input event type and keeps the type of the handler the game called last.
     */
    class EventRecorder final : public RE::BSInputEventUser
    {
    public:
        bool ShouldHandleEvent(const RE::InputEvent*) override
        {
            return true;
        }

        void OnKinectEvent(const RE::KinectEvent*) override
        {
            called = RE::KinectEvent::TYPE;
        }

        void OnDeviceConnectEvent(const RE::DeviceConnectEvent*) override
        {
            called = RE::DeviceConnectEvent::TYPE;
        }

        void OnThumbstickEvent(const RE::ThumbstickEvent*) override
        {
            called = RE::ThumbstickEvent::TYPE;
        }

        void OnCursorMoveEvent(const RE::CursorMoveEvent*) override
        {
            called = RE::CursorMoveEvent::TYPE;
        }

        void OnMouseMoveEvent(const RE::MouseMoveEvent*) override
        {
            called = RE::MouseMoveEvent::TYPE;
        }

        void OnCharacterEvent(const RE::CharacterEvent*) override
        {
            called = RE::CharacterEvent::TYPE;
        }

        void OnButtonEvent(const RE::ButtonEvent*) override
        {
            called = RE::ButtonEvent::TYPE;
        }
#ifdef ENABLE_FALLOUT_VR
        void OnVrWandTouchpadPositionEvent(const RE::VrWandTouchpadPositionEvent*) override
        {
            called = RE::VrWandTouchpadPositionEvent::TYPE;
        }

        void OnVrWandTouchpadSwipeEvent(const RE::VrWandTouchpadSwipeEvent*) override
        {
            called = RE::VrWandTouchpadSwipeEvent::TYPE;
        }

        void OnVrWandTriggerAnalogEvent(const RE::VrWandTriggerAnalogEvent*) override
        {
            called = RE::VrWandTriggerAnalogEvent::TYPE;
        }
#endif

        RE::INPUT_EVENT_TYPE called = RE::INPUT_EVENT_TYPE::kNone;
    };

    // BSInputEventUser's handlers are in the game's slots: the engine's own dispatcher, given the probe's object and an
    // event of each type, calls that type's handler, and none for INPUT_EVENT_TYPE::kNone
    REBENCH_PROBE("S1", "input-event-user", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "the game's BSInputEventUser::HandleInputEvent calls the handler of each event type on the probe's own object",
        },
        [](Context&) -> Step {
            using func_t = void (*)(RE::BSInputEventUser*, const RE::InputEvent*);
            static REL::Relocation<func_t> handleInputEvent{ REL::RelocationID(273977, 2248445) };

            EventRecorder recorder;
            // the dispatcher reads only the type and whether the event is handled; an event's constructor is the game's
            alignas(RE::InputEvent) std::array<std::byte, 0x60> bytes{};
            auto* event = reinterpret_cast<RE::InputEvent*>(bytes.data());
            constexpr auto types = std::to_underlying(RE::INPUT_EVENT_TYPE::kNone);
            for (std::int32_t type = 0; type <= types; ++type) {
                recorder.called = RE::INPUT_EVENT_TYPE::kNone;
                event->eventType = static_cast<RE::INPUT_EVENT_TYPE>(type);
                handleInputEvent(&recorder, event);
                if (std::to_underlying(recorder.called) != type) {
                    return Step::fail(std::format("an event of type {} went to the handler of type {}", type, std::to_underlying(recorder.called)));
                }
            }
            return Step::pass(std::format("{} event types", types));
        });

    /**
     * BSInputDeviceManager's devices are where the array says: each one's own type is the one its place stands for, and
     * ControlMap has the main gameplay context's keys for each type, the wands' too
     */
    Step checkInputDevices(Context& ctx)
    {
        using Place = RE::BSInputDeviceManager::BS_DEVICES;
        const auto* manager = RE::BSInputDeviceManager::GetSingleton();
        const auto& gameplay = *RE::ControlMap::GetSingleton()->controlMaps[std::to_underlying(RE::UserEvents::INPUT_CONTEXT_ID::kMainGameplay)];
        for (std::size_t place = 0; place < std::size(manager->devices); ++place) {
            const auto* device = manager->devices[place];
            const auto rtti = re::rttiName(device);
            if (!device && static_cast<Place>(place) == Place::kDebugGamepad) {
                // 1.10.984 and 1.11.x make the debug gamepad only with a debug flag on
                ctx.note(std::format("device {}", place), "none");
                continue;
            }
            if (!rtti) {
                return Step::fail(std::format("device {} is no object", place));
            }
            const auto type = device->deviceType.get();
            ctx.note(std::format("device {}", place), std::format("{}, type {}", rtti->name, std::to_underlying(type)));
            bool right = false;
            switch (static_cast<Place>(place)) {
            case Place::kKeyboard:
                right = type == RE::INPUT_DEVICE::kKeyboard;
                break;
            case Place::kMouse:
                right = type == RE::INPUT_DEVICE::kMouse;
                break;
            case Place::kGamepad:
            case Place::kDebugGamepad:
                right = type == RE::INPUT_DEVICE::kGamepad;
                break;
            case Place::kVirtualKeyboard:
                // it is made as type kVirtualKeyboard, and is a keyboard to whoever reads its events
                right = type == RE::INPUT_DEVICE::kKeyboard && rtti->name.contains("VirtualKeyboard");
                break;
#ifdef ENABLE_FALLOUT_VR
            case Place::kLeftWand:
            case Place::kRightWand:
                right = type >= RE::INPUT_DEVICE::kVive && type <= RE::INPUT_DEVICE::kWindowsMR;
                break;
#endif
            default:
                break;
            }
            if (!right) {
                return Step::fail(std::format("device {} has the type {}", place, std::to_underlying(type)));
            }
            if (type < RE::INPUT_DEVICE::kSupported) {
                const auto& mappings = gameplay.deviceMappings[std::to_underlying(type)];
                ctx.note(std::format("keys of type {}", std::to_underlying(type)), std::to_string(mappings.size()));
                if (mappings.empty() || mappings.size() > 256 || mappings[0].eventID.empty()) {
                    return Step::fail(std::format("the control map has no keys for type {}", std::to_underlying(type)));
                }
            }
        }
        if (!manager->pollingEnabled) {
            return Step::fail("polling is off");
        }
        return Step::pass(std::format("{} devices", std::size(manager->devices)));
    }

    REBENCH_PROBE("S1", "input-devices", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "each device of BSInputDeviceManager has the type its place stands for, polling is on, and ControlMap maps keys for it",
        },
        checkInputDevices);

    /**
     * PlayerControls' handlers are the ones their members are named for, by RTTI, and each points back at
     * PlayerControls::data, so the members ahead of them and behind them are in place too
     */
    Step checkPlayerControls(Context& ctx)
    {
        const auto* controls = RE::PlayerControls::GetSingleton();
        const std::pair<const void*, std::string_view> handlers[]{
            { controls->movementHandler, "MovementHandler" },
            { controls->lookHandler, "LookHandler" },
            { controls->sprintHandler, "SprintHandler" },
            { controls->readyWeaponHandler, "ReadyWeaponHandler" },
            { controls->autoMoveHandler, "AutoMoveHandler" },
            { controls->toggleRunHandler, "ToggleRunHandler" },
            { controls->activateHandler, "ActivateHandler" },
            { controls->jumpHandler, "JumpHandler" },
            { controls->attackHandler, "AttackBlockHandler" },
            { controls->runHandler, "RunHandler" },
            { controls->sneakHandler, "SneakHandler" },
            { controls->togglePOVHandler, "TogglePOVHandler" },
            { controls->meleeThrowHandler, "MeleeThrowHandler" },
            { controls->grabRotationHandler, "GrabRotationHandler" },
#ifdef ENABLE_FALLOUT_VR
            { controls->teleportHandler, "TeleportHandler" },
            { controls->pipboyLightHandler, "PipboyLightHandler" },
            { controls->vrSwimHandler, "VrSwimHandler" },
#endif
        };
        for (const auto& [handler, name] : handlers) {
            const auto rtti = re::rttiName(handler);
            if (!rtti || rtti->name != name) {
                return Step::fail(std::format("{} is {}", name, rtti ? rtti->name : "no object"));
            }
            if (&static_cast<const RE::PlayerInputHandler*>(handler)->data != &controls->data) {
                return Step::fail(std::format("{} points at other data", name));
            }
        }
        const auto registered = std::ranges::count_if(handlers, [&](const auto& entry) {
            return std::ranges::any_of(controls->handlers, [&](const auto* handler) {
                return handler == entry.first;
            });
        });
        ctx.note("handlers", std::format("{}, {} of them members", controls->handlers.size(), registered));
        ctx.note("held state handlers", std::to_string(controls->heldStateHandlers.size()));
        if (registered == 0 || controls->heldStateHandlers.empty() || controls->heldStateHandlers.size() >= controls->handlers.size()) {
            return Step::fail("the handlers are not registered");
        }
        if (controls->attackHandler->rightAttackLastHeldSeconds < -1.5f || !controls->attackHandler->inputEventHandlingEnabled) {
            return Step::fail("AttackBlockHandler's members don't read right");
        }
        return Step::pass(std::format("{} handlers", std::size(handlers)));
    }

    REBENCH_PROBE("S1", "player-controls", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "each handler of PlayerControls is of the class its member names, by RTTI, and points back at PlayerControls::data",
        },
        checkPlayerControls);

    // MessageBoxMenu::GetCurrentMessage() gives the message box on the screen. The probe opens a box of its own, and the
    // pointer must be a MessageBoxData by its RTTI and carry the probe's text; then it closes the box.
    REBENCH_PROBE("S1", "message-box", Safety::Mutating,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "MessageBoxMenu::GetCurrentMessage() is the box the probe opened, by RTTI and text; the probe closes it again",
        },
        [](Context& ctx) -> Step {
            constexpr auto TEXT = "RE Bench: message box probe";
            enum class Phase : std::uint8_t
            {
                Open,
                Read,
                Close,
            };
            struct State
            {
                Phase phase = Phase::Open;
                std::string wrong;
            };
            auto& state = ctx.state<State>();
            const auto ui = RE::UI::GetSingleton();
            const bool isOpen = ui->GetMenuOpen<RE::MessageBoxMenu>();

            switch (state.phase) {
            case Phase::Open:
                if (isOpen) {
                    return Step::fail("a message box is already open");
                }
                RE::MessageMenuManager::GetSingleton()->Create("", TEXT, nullptr, RE::WARNING_TYPES::kDefault, "OK");
                state.phase = Phase::Read;
                return Step::next();
            case Phase::Read: {
                if (!isOpen) {
                    return Step::next();
                }
                const auto* message = ui->GetMenu<RE::MessageBoxMenu>()->GetCurrentMessage();
                const auto rtti = re::rttiName(message);
                ctx.note("rtti", rtti ? rtti->name : "none");
                if (!rtti || rtti->name != "MessageBoxData") {
                    state.wrong = "GetCurrentMessage() is no MessageBoxData";
                } else if (std::string_view(message->bodyText.c_str()) != TEXT) {
                    state.wrong = std::format("another box's text: '{}'", message->bodyText.c_str());
                }
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                state.phase = Phase::Close;
                return Step::next();
            }
            case Phase::Close:
                if (isOpen) {
                    return Step::next();
                }
                return state.wrong.empty() ? Step::pass("the probe's own box") : Step::fail(state.wrong);
            }
            return Step::fail("no such phase");
        });
}
