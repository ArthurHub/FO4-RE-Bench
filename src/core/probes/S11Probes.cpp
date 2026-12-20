// Slice S11: the input handlers, read by RTTI and by their vtables, so no button is pressed.

#include "REL/Guarded.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <atomic>

namespace re_bench::probe
{
    namespace
    {
#ifdef ENABLE_FALLOUT_VR
        constexpr bool IS_VR = true;
#else
        constexpr bool IS_VR = false;
#endif
        // BSInputEventUser's slots as FO4-CommonLib declares them
        constexpr std::size_t SHOULD_HANDLE_SLOT = 0x1;
        constexpr std::size_t THUMBSTICK_SLOT = IS_VR ? 0x7 : 0x4;
        constexpr std::size_t MOUSE_MOVE_SLOT = IS_VR ? 0x9 : 0x6;
        constexpr std::size_t BUTTON_SLOT = IS_VR ? 0xB : 0x8;

        std::uintptr_t slotOf(const std::uintptr_t vtable, const std::size_t slot)
        {
            return REL::guarded_read<std::uintptr_t>(vtable + slot * sizeof(std::uintptr_t)).value_or(0);
        }

        /**
         * A handler the game made: its class by RTTI, its vtable by the ported ID, and which of BSInputEventUser's
         * functions its vtable has of its own.
         */
        struct HandlerEntry
        {
            const RE::BSInputEventUser* handler;
            std::string_view name;
            std::uintptr_t vtable;
            bool takesThumbstick;
        };

        Step checkHandlers(Context& ctx)
        {
            const auto* controls = RE::PlayerControls::GetSingleton();
            const auto* menus = RE::MenuControls::GetSingleton();
            if (!controls || !menus) {
                return Step::fail("there are no controls yet");
            }
            const HandlerEntry entries[]{
                { controls->autoMoveHandler, "AutoMoveHandler", RE::AutoMoveHandler::VTABLE[0].address(), false },
                { controls->jumpHandler, "JumpHandler", RE::JumpHandler::VTABLE[0].address(), IS_VR },
                { controls->meleeThrowHandler, "MeleeThrowHandler", RE::MeleeThrowHandler::VTABLE[0].address(), false },
                { controls->readyWeaponHandler, "ReadyWeaponHandler", RE::ReadyWeaponHandler::VTABLE[0].address(), false },
                { controls->sneakHandler, "SneakHandler", RE::SneakHandler::VTABLE[0].address(), IS_VR },
                { menus->menuOpenHandler, "MenuOpenHandler", RE::MenuOpenHandler::VTABLE[0].address(), false },
            };
            const auto base = RE::BSInputEventUser::VTABLE[0].address();
            for (const auto& [handler, name, vtable, takesThumbstick] : entries) {
                const auto rtti = re::rttiName(handler);
                const auto own = REL::guarded_read<std::uintptr_t>(handler).value_or(0);
                if (!rtti || rtti->name != name || own != vtable) {
                    return Step::fail(std::format("{} is {}, its vtable {:X}, not {:X}", name, rtti ? rtti->name : "no object", own, vtable));
                }
                const auto overrides = [&](const std::size_t slot) {
                    return slotOf(vtable, slot) != slotOf(base, slot);
                };
                if (!overrides(SHOULD_HANDLE_SLOT) || !overrides(BUTTON_SLOT) || overrides(MOUSE_MOVE_SLOT) || overrides(THUMBSTICK_SLOT) != takesThumbstick) {
                    return Step::fail(std::format("{} has other functions of its own: should handle {}, button {}, mouse move {}, thumbstick {}",
                        name,
                        overrides(SHOULD_HANDLE_SLOT),
                        overrides(BUTTON_SLOT),
                        overrides(MOUSE_MOVE_SLOT),
                        overrides(THUMBSTICK_SLOT)));
                }
            }

            // no button is down, so every flag a held button sets is off; a byte that isn't a bool is another field
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(controls->meleeThrowHandler);
            std::vector<std::pair<std::string_view, std::uint8_t>> flags{
                { "JumpHandler::debounceAlternateExit", std::bit_cast<std::uint8_t>(controls->jumpHandler->debounceAlternateExit) },
                { "ReadyWeaponHandler::actionTaken", std::bit_cast<std::uint8_t>(controls->readyWeaponHandler->actionTaken) },
                { "MeleeThrowHandler::buttonHoldDebounce", bytes[offsetof(RE::MeleeThrowHandler, buttonHoldDebounce)] },
                { "MeleeThrowHandler::pressRegistered", bytes[offsetof(RE::MeleeThrowHandler, pressRegistered)] },
                { "MeleeThrowHandler::queueThrow", bytes[offsetof(RE::MeleeThrowHandler, queueThrow)] },
#ifdef ENABLE_FALLOUT_VR
                { "SneakHandler::heldInPowerArmor", std::bit_cast<std::uint8_t>(controls->sneakHandler->heldInPowerArmor) },
                { "MenuOpenHandler::canStartWorkshop", std::bit_cast<std::uint8_t>(menus->menuOpenHandler->canStartWorkshop) },
#endif
            };
            std::string values;
            for (const auto& [name, value] : flags) {
                values += std::format("{}{} {}", values.empty() ? "" : ", ", name, value);
                if (value > 1) {
                    return Step::fail(std::format("{} is {}", name, value));
                }
            }
            ctx.note("flags", values);
            return Step::pass(std::format("{} handlers", std::size(entries)));
        }

        /**
         * Counts the events it is asked about, and takes none.
         */
        class CountingHandler final : public RE::BSInputEventUser
        {
        public:
            bool ShouldHandleEvent(const RE::InputEvent*) override
            {
                ++asked;
                return false;
            }

            std::uint32_t asked = 0;
        };

        /**
         * Takes IdleInputEvent as long as it lives.
         */
        class IdleListener final : public RE::BSTEventSink<RE::IdleInputEvent>
        {
        public:
            explicit IdleListener(RE::BSIdleInputWatcher& watcher)
                : _watcher(watcher)
            {
                _watcher.RegisterSink(this);
            }

            IdleListener(const IdleListener&) = delete;
            IdleListener& operator=(const IdleListener&) = delete;

            ~IdleListener() override
            {
                _watcher.UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::IdleInputEvent& event, RE::BSTEventSource<RE::IdleInputEvent>*) override
            {
                ++(event.starting ? started : ended);
                return RE::BSEventNotifyControl::kContinue;
            }

            std::atomic<int> started = 0;
            std::atomic<int> ended = 0;

        private:
            RE::BSIdleInputWatcher& _watcher;
        };
    }

    REBENCH_PROBE("S11", "handlers", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description =
                "the six handlers are of their class by RTTI, with the vtable the ID gives; each has the button function in the slot FO4-CommonLib declares, and on VR jump and "
                "sneak have the thumbstick's",
        },
        checkHandlers);

    // RegisterHandler() puts the probe's handler at the end of the array and enables it; UnregisterHandler() takes it out
    REBENCH_PROBE("S11", "register-handler", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "a handler of the probe's own is added to MenuControls and enabled, stays for ten frames, and is taken out with every other handler left in place",
        },
        [](Context& ctx) -> Step {
            struct Registration
            {
                ~Registration()
                {
                    auto* controls = RE::MenuControls::GetSingleton();
                    if (std::ranges::contains(controls->handlers, &handler)) {
                        controls->UnregisterHandler(&handler);
                    }
                }

                CountingHandler handler;
                std::vector<RE::BSInputEventUser*> before;
            };
            auto& state = ctx.state<std::shared_ptr<Registration>>();
            auto* controls = RE::MenuControls::GetSingleton();
            if (ctx.step() == 0) {
                state = std::make_shared<Registration>();
                state->before.assign(controls->handlers.begin(), controls->handlers.end());
                state->handler.inputEventHandlingEnabled = false;
                controls->RegisterHandler(&state->handler);
                if (controls->handlers.size() != state->before.size() + 1 || controls->handlers.back() != &state->handler) {
                    return Step::fail(std::format("{} handlers after {}", controls->handlers.size(), state->before.size()));
                }
                if (!state->handler.inputEventHandlingEnabled) {
                    return Step::fail("the handler wasn't enabled");
                }
                return Step::next();
            }
            if (ctx.frame() < 10) {
                return Step::next();
            }
            controls->UnregisterHandler(&state->handler);
            ctx.note("events the game asked it about", std::to_string(state->handler.asked));
            if (std::ranges::contains(controls->handlers, &state->handler)) {
                return Step::fail("the handler is still registered");
            }
            for (auto* handler : state->before) {
                if (!std::ranges::contains(controls->handlers, handler)) {
                    return Step::fail("another handler is gone: " + re::rttiName(handler).value_or(re::RttiName{}).name);
                }
            }
            return Step::pass(std::format("among {} handlers", state->before.size()));
        });

    // The watcher is told that the last input was long ago, and sends IdleInputEvent. The probe then ends the idle time as
    // an input does, so the camera that listens goes back too.
    REBENCH_PROBE("S11", "idle-watcher", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 300,
            .description =
                "BSIdleInputWatcher is of its class by RTTI; with its last input set to long ago it sends IdleInputEvent and says so in isInputIdle; the probe ends it again",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t WAITING_FRAMES = 200;
            auto* watcher = RE::BSIdleInputWatcher::GetSingleton();
            const auto rtti = re::rttiName(watcher);
            if (!rtti || rtti->name != "BSIdleInputWatcher") {
                return Step::fail(std::format("the singleton is {}", rtti ? rtti->name : "no object"));
            }
            struct State
            {
                std::shared_ptr<IdleListener> listener;
                std::uint64_t lastInputTime = 0;
            };
            auto& state = ctx.state<State>();
            if (ctx.step() == 0) {
                ctx.note("before", std::format("last input at {}, {} menus open, idle {}", watcher->lastInputTime, watcher->disableCount, watcher->isInputIdle));
                if (watcher->isInputIdle) {
                    // it waits for an input to end the idle time, which is what its flag says
                    return Step::pass("the input is idle already");
                }
                state.listener = std::make_shared<IdleListener>(*watcher);
                state.lastInputTime = watcher->lastInputTime;
                watcher->lastInputTime = 0;
                // VR's controllers send an input each frame, so the watcher is asked here as in a frame without one
                watcher->PerformInputProcessing(nullptr);
                return Step::next();
            }
            if (state.listener->started == 0 && ctx.frame() < WAITING_FRAMES) {
                // an input in between sets the time again
                watcher->lastInputTime = 0;
                watcher->PerformInputProcessing(nullptr);
                return Step::next();
            }
            const bool isStarted = state.listener->started > 0;
            const bool isIdle = watcher->isInputIdle;
            watcher->lastInputTime = state.lastInputTime;
            if (isIdle) {
                watcher->isInputIdle = false;
                const RE::IdleInputEvent event{ .starting = false };
                watcher->Notify(event);
            }
            const auto ended = state.listener->ended.load();
            state.listener.reset();
            if (!isStarted) {
                return Step::fail(std::format("no IdleInputEvent in {} frames, {} menus open", WAITING_FRAMES, watcher->disableCount));
            }
            if (ended == 0) {
                return Step::fail("isInputIdle isn't set after the event");
            }
            return Step::pass(std::format("idle after {} frames", ctx.frame()));
        });
}
