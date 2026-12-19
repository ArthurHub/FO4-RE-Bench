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
    // a screen can have
    REBENCH_PROBE("S1", "render-target-manager", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "BSGraphics::RenderTargetManager::GetSingleton() is the engine's object: its main render target has a size",
        },
        [](Context& ctx) -> Step {
            const auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
            const auto& main = manager->renderTargetData[0];
            ctx.note("target 0", std::format("{}x{}, format {}", main.width, main.height, std::to_underlying(main.format)));
            ctx.note("dynamic resolution", std::format("{} x {}", manager->dynamicWidthRatio, manager->dynamicHeightRatio));
            if (manager != RE::BSGraphics::RenderTargetManager::GetSingleton()) {
                return Step::fail("another object on the second call");
            }
            if (main.width < 320 || main.width > 16384 || main.height < 200 || main.height > 16384) {
                return Step::fail("render target 0 has no size a screen can have");
            }
            return Step::pass();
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
