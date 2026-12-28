#include "core/actions/ActionStarter.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <limits>
#include <mutex>
#include <numbers>
#include <utility>

namespace
{
    using namespace re_bench::actions;

    constexpr auto GAME =
#ifdef ENABLE_FALLOUT_VR
        Game::VR;
#else
        Game::Flat;
#endif

    // what the game's own handler gives Actor::Jump: the actor's own height
    constexpr float OWN_HEIGHT = std::numeric_limits<float>::lowest();
    // longer than fThrowDelay:Controls, past which the grenade is in the hand
    constexpr double THROW_SECONDS = 0.4;
    constexpr double TAP_SECONDS = 0.05;
    // the message's number that opens the favorites with none of them picked
    constexpr std::uint32_t NO_FAVORITE = 12;
    // how fast a stick pushed all the way turns the player on VR, in radians a second
    constexpr float TURN_SPEED = std::numbers::pi_v<float> / 2.0F;

    double seconds()
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    /**
     * A button event that names a user event and comes from no device, as the game makes its own.
     */
    RE::ButtonEvent makeEvent(const std::string_view userEvent, const PressEvent& press)
    {
        RE::ButtonEvent event;
        event.eventType = RE::INPUT_EVENT_TYPE::kButton;
        event.strUserEvent = userEvent;
        event.value = press.value;
        event.heldDownSecs = press.heldSeconds;
        RE::stl::emplace_vtable(&event);
        return event;
    }

    /**
     * Hands a handler an event of ours, past its ShouldHandleEvent, whose answer depends on the wand and the button the event doesn't have.
     * The handler's own checks of the action still run. A handler that holds something is told as the game tells it.
     */
    void feed(RE::BSInputEventUser* handler, const std::string_view userEvent, const PressEvent& press, RE::HeldStateHandler* holder = nullptr)
    {
        if (handler) {
            const auto event = makeEvent(userEvent, press);
            handler->OnButtonEvent(&event);
            if (holder) {
                holder->UpdateHeldStateActive(&event);
            }
        }
    }

    /**
     * What keeps an action from starting: a quest, a scene or a menu that switched it off with an input layer of the game's.
     */
    std::string switchedOff(const ActionInfo& info)
    {
        auto* manager = RE::BSInputEnableManager::GetSingleton();
        if (info.userFlags != 0 && !manager->UserEventEnabled(static_cast<RE::UserEvents::USER_EVENT_FLAG>(info.userFlags))) {
            return "the game has switched this action's controls off";
        }
        if (info.otherFlags != 0 && !manager->OtherEventEnabled(static_cast<RE::OtherInputEvents::OTHER_EVENT_FLAG>(info.otherFlags))) {
            return "the game has switched this action off";
        }
        return {};
    }

    /**
     * Whether what an action opens is open, so that the same order closes it. The open menu's own input context may be what switched the
     * action off.
     */
    bool isOpen(const Action action)
    {
        const auto* ui = RE::UI::GetSingleton();
        switch (action) {
        case Action::Console:
            return ui->GetMenuOpen<RE::Console>();
        case Action::Pause:
            return ui->GetMenuOpen<RE::PauseMenu>();
        case Action::Pipboy:
            return RE::PipboyManager::GetSingleton()->QPipboyActive();
        default:
            return false;
        }
    }

    std::string problemOf(const Action action)
    {
        return isOpen(action) ? std::string{} : switchedOff(infoOf(action, GAME));
    }

#ifdef ENABLE_FALLOUT_VR
    std::uint32_t handOf(const StartArguments& arguments)
    {
        return arguments.hand <= 1 ? arguments.hand : static_cast<std::uint32_t>(RE::PlayerCharacter::GetSingleton()->vrState.primaryWandHand);
    }
#endif

    /**
     * Opens the Pip-Boy on a page, or closes it.
     */
    void togglePipboy(const std::int32_t page)
    {
        auto* pipboy = RE::PipboyManager::GetSingleton();
        const RE::BSFixedString menu(RE::PipboyMenu::MENU_NAME);
        const bool isUp = pipboy->QPipboyActive();
        if (!isUp && page >= 0) {
            RE::PipboyMenu::GetCurrentPage() = static_cast<std::uint32_t>(page);
        }
#ifdef ENABLE_FALLOUT_VR
        isUp ? pipboy->ClosePipboyVR(menu) : pipboy->OpenPipboyVR(menu);
#else
        isUp ? pipboy->PlayPipboyCloseAnim(false) : pipboy->PlayPipboyOpenAnim(menu);
#endif
    }

    /**
     * Quicksaves or quickloads as the key does: not in survival, and only while the game allows it.
     */
    std::string quickSaveOrLoad(const bool isSave)
    {
        auto* saves = RE::BGSSaveLoadManager::GetSingleton();
        using Task = RE::BGSSaveLoadManager::QUEUED_TASK;
        if (!isSave) {
            if (!saves->IsLoadingAllowed()) {
                return "the game allows no load now";
            }
            saves->QueueSaveLoadTask(Task::kQuickLoad);
            return {};
        }
        if (!saves->IsSavingAllowed() || RE::PlayerCharacter::GetSingleton()->GetDifficultyLevel() == RE::DIFFICULTY_LEVEL::kTrueSurvival) {
            return "the game allows no quicksave now";
        }
        saves->QueueSaveLoadTask(Task::kQuickSave);
        saves->QueueSaveLoadTask(Task::kRefreshScreenshot);
        return {};
    }

    /**
     * Comes after the game's own handlers in each pass of the player's input. It takes no events; its place in the pass is what it is for.
     */
    class InputPassHandler final : public RE::PlayerInputHandler
    {
    public:
        using PlayerInputHandler::PlayerInputHandler;

        void PerFrameUpdate() override
        {
            g_actionStarter.onPlayerInput();
        }
    };

    bool g_isRegistered = false;

    // the user events for the open menus, which take their input on another thread than the frame's
    std::mutex g_menuLock;
    std::vector<std::string> g_menuEvents;
    void (*g_menuInput)(RE::BSInputEventReceiver*, const RE::InputEvent*) = nullptr;

    void menuInputHook(RE::BSInputEventReceiver* ui, const RE::InputEvent* queueHead)
    {
        g_actionStarter.onMenuInput(ui, queueHead);
    }
}

namespace re_bench::actions
{
#ifdef ENABLE_FALLOUT_VR
    /**
     * The OpenVR device of the wand in a hand (0 left, 1 right), by the game's own answer for each device: its handlers and menus tell the wands
     * apart by that number.
     */
    std::optional<std::int32_t> deviceOfHand(const std::uint32_t hand)
    {
        // as many as OpenVR has at most; the first is the headset
        constexpr std::uint32_t DEVICES = 64;
        for (std::uint32_t device = 1; device < DEVICES; ++device) {
            if (RE::VROpenVR::GetHandForTrackedDevice(device) == hand) {
                return static_cast<std::int32_t>(device);
            }
        }
        return std::nullopt;
    }
#endif

    /**
     * Starts an action, or for a held one a short press of it. Answers what keeps it from that; an order that waits for the player's input can
     * still be dropped later (lastProblem).
     */
    std::string ActionStarter::start(const Action action, const StartArguments& arguments)
    {
        const auto& info = infoOf(action, GAME);
        if (info.start == Start::Analog) {
            return "a stick's action is held, not done once";
        }
        if (auto problem = prepare(action); !problem.empty()) {
            return problem;
        }
        _lastProblem.clear();
        if (info.start == Start::Held) {
            _held.insert_or_assign(action, Hold{ .press = HeldPress(action == Action::Throw ? THROW_SECONDS : TAP_SECONDS), .arguments = arguments });
        } else {
            _orders.push_back({ .action = action, .arguments = arguments, .since = seconds() });
        }
        return {};
    }

    /**
     * Holds an action until release(), or until the game takes the controls away.
     */
    std::string ActionStarter::hold(const Action action, const StartArguments& arguments)
    {
        const auto start = infoOf(action, GAME).start;
        if (start != Start::Held && start != Start::Analog) {
            return "this action can't be held";
        }
        if (auto problem = prepare(action); !problem.empty()) {
            return problem;
        }
        _lastProblem.clear();
        if (const auto found = _held.find(action); found != _held.end()) {
            found->second.arguments = arguments;
        } else {
            _held.emplace(action, Hold{ .press = HeldPress(), .arguments = arguments });
        }
        return {};
    }

    std::string ActionStarter::release(const Action action)
    {
        const auto found = _held.find(action);
        if (found == _held.end()) {
            return "it isn't held";
        }
        found->second.press.letGo();
        return {};
    }

    /**
     * Gives the open menus a user event by its name ("Accept", "Cancel", "LShoulder"), pressed and let go of, through the pass that gives them
     * the game's own: the topmost menu that takes it gets it.
     */
    std::string ActionStarter::sendToMenus(const std::string& userEvent)
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return "the game has no menus yet";
        }
        if (!g_menuInput) {
            // the receiver is UI's first base, and its one virtual the pass itself
            const auto slot = *reinterpret_cast<std::uintptr_t*>(static_cast<RE::BSInputEventReceiver*>(ui));
            g_menuInput = *reinterpret_cast<void (**)(RE::BSInputEventReceiver*, const RE::InputEvent*)>(slot);
            REL::safe_write(slot, reinterpret_cast<std::uintptr_t>(&menuInputHook));
        }
        const std::scoped_lock lock(g_menuLock);
        g_menuEvents.push_back(userEvent);
        return {};
    }

    /**
     * What every start needs: an action this game can start, and for the player's own the bench's place in his input pass.
     */
    std::string ActionStarter::prepare(const Action action)
    {
        const auto& info = infoOf(action, GAME);
        if (info.start == Start::None) {
            return "this game can't be made to do that";
        }
        auto* controls = RE::PlayerControls::GetSingleton();
        if (!controls || !RE::UI::GetSingleton() || !RE::PlayerCharacter::GetSingleton()) {
            return "the game isn't up yet";
        }
        if (auto problem = problemOf(action); !problem.empty()) {
            return problem;
        }
        if (!g_isRegistered) {
            // the game keeps the pointer for the session
            controls->RegisterHandler(new InputPassHandler(controls->data));
            g_isRegistered = true;
        }
        return {};
    }

    /**
     * Every frame, from the game's main loop: the orders that need no input pass, and the end of those that found none.
     */
    void ActionStarter::onFrameUpdate()
    {
        const auto now = seconds();
        for (const auto orders = std::exchange(_orders, {}); const auto& order : orders) {
            if (infoOf(order.action, GAME).moment == Moment::AnyFrame) {
                once(order);
            } else if (now - order.since > WAIT) {
                _lastProblem = std::format("{} was dropped: the game took no input for the player", infoOf(order.action, GAME).name);
            } else {
                _orders.push_back(order);
            }
        }
    }

    /**
     * In the player's input pass, after the game's handlers: the orders for the player and what is held.
     */
    void ActionStarter::onPlayerInput()
    {
        const auto now = seconds();
        const auto passed = static_cast<float>(std::clamp(now - _lastInput, 0.0, HeldPress::INTERRUPTED));
        _lastInput = now;
        for (const auto orders = std::exchange(_orders, {}); const auto& order : orders) {
            if (infoOf(order.action, GAME).moment == Moment::PlayerInput) {
                once(order);
            } else {
                _orders.push_back(order);
            }
        }
        for (auto held = _held.begin(); held != _held.end();) {
            held = keepUp(held->first, held->second, now, passed) ? std::next(held) : _held.erase(held);
        }
    }

    /**
     * In place of the menus' input pass, on its thread: the game's events, then ours, which come from no controller.
     */
    void ActionStarter::onMenuInput(RE::BSInputEventReceiver* ui, const RE::InputEvent* queueHead)
    {
        g_menuInput(ui, queueHead);
        std::vector<std::string> events;
        {
            const std::scoped_lock lock(g_menuLock);
            events.swap(g_menuEvents);
        }
        for (const auto& name : events) {
            for (const auto& press : { PressEvent{ .value = 1.0F, .heldSeconds = 0.0F }, PressEvent{ .value = 0.0F, .heldSeconds = static_cast<float>(TAP_SECONDS) } }) {
                auto event = makeEvent(name, press);
#ifdef ENABLE_FALLOUT_VR
                // some menus take events only of a hand that points at them
                event.deviceID = deviceOfHand(handOf({})).value_or(event.deviceID);
#endif
                g_menuInput(ui, &event);
            }
        }
    }

    std::vector<std::string> ActionStarter::held() const
    {
        std::vector<std::string> names;
        for (const auto& entry : _held) {
            names.emplace_back(infoOf(entry.first, GAME).name);
        }
        return names;
    }

    /**
     * Carries out an order: calls what the game's own handler calls, once the handler has decided.
     */
    void ActionStarter::once(const Order& order)
    {
        // the layers may have changed since the order was given
        _lastProblem = problemOf(order.action);
        if (!_lastProblem.empty()) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* controls = RE::PlayerControls::GetSingleton();
        constexpr auto TRY = RE::ActionInput::ACTIONPRIORITY::kTry;
        const auto doAction = [&](const RE::DEFAULT_OBJECT action) {
            if (!controls->DoAction(action, TRY)) {
                _lastProblem = "the game refused the action";
            }
        };
        switch (order.action) {
        case Action::Jump:
            player->Jump(OWN_HEIGHT);
            break;
        case Action::Sneak:
            doAction(RE::DEFAULT_OBJECT::kActionSneak);
            break;
        case Action::Sprint:
            player->StopSneaking();
            if (player->GetWantSprinting() || !player->GetMobilityCrippled()) {
                player->ToggleControllerSprint();
            } else {
                _lastProblem = "the player can't sprint with these legs";
            }
            break;
        case Action::RunToggle:
            controls->data.running = !controls->data.running;
            break;
        case Action::AutoMove:
            controls->data.autoMove = !controls->data.autoMove;
            break;
        case Action::Activate:
#ifdef ENABLE_FALLOUT_VR
            if (!player->ActivatePickRefOfHand(handOf(order.arguments))) {
#else
            if (!player->ActivatePickRef()) {
#endif
                _lastProblem = "there was nothing to activate";
            }
            break;
        case Action::ExitPowerArmor:
            if (RE::PowerArmor::ActorInPowerArmor(*player)) {
                RE::PowerArmor::SwitchFromPowerArmorStart(*player);
            } else {
                _lastProblem = "the player is in no power armor";
            }
            break;
        case Action::Weapon:
            player->DrawWeaponMagicHands(!player->GetWeaponMagicDrawn());
            break;
        case Action::Reload:
            doAction(RE::DEFAULT_OBJECT::kActionReload);
            break;
#ifndef ENABLE_FALLOUT_VR
        case Action::Bash:
            // as the flat handler does: with a gun its own bash, else the plain one
            if (!controls->DoAction(RE::DEFAULT_OBJECT::kActionRightSyncAttack, TRY)) {
                doAction(RE::DEFAULT_OBJECT::kActionMelee);
            }
            break;
        case Action::PointOfView: {
            // the handler only says that the button may change it; the state the camera is in does, as the button is let go of
            auto* handler = reinterpret_cast<RE::BSInputEventUser*>(controls->togglePOVHandler);
            const auto state = RE::PlayerCamera::GetSingleton()->currentState;
            for (const auto& press : { PressEvent{ .value = 1.0F, .heldSeconds = 0.0F }, PressEvent{ .value = 0.0F, .heldSeconds = static_cast<float>(TAP_SECONDS) } }) {
                feed(handler, "TogglePOV", press);
                feed(state.get(), "TogglePOV", press);
            }
            break;
        }
#endif
        case Action::PipboyLight:
            RE::TaskQueueInterface::GetSingleton()->QueueTogglePipboyLight();
            break;
        case Action::Vats:
            // the button let go of before it asks for V.A.N.S.
            RE::VATSMenu::HandleMenuButton(makeEvent("VATS", { .value = 0.0F, .heldSeconds = static_cast<float>(TAP_SECONDS) }));
            break;
        case Action::Pipboy:
            togglePipboy(order.arguments.page);
            break;
        case Action::Pause:
            RE::PauseMenu::TogglePauseMenu();
            break;
        case Action::Favorites:
            RE::BSUIMessageData::SendUIUIntMessage("FavoritesMenu", RE::UI_MESSAGE_TYPE::kShow, NO_FAVORITE);
            break;
        case Action::Wait:
            RE::SleepWaitMenu::ToggleSleepWaitMenu(RE::ObjectRefHandle{}, false);
            break;
        case Action::Workshop: {
            auto status = RE::Workshop::StartWorkshopStatus::kOk;
            // one that can't be entered is found all the same
            RE::Workshop::StartNearbyWorkshop(status);
            switch (status) {
            case RE::Workshop::StartWorkshopStatus::kOk:
                break;
            case RE::Workshop::StartWorkshopStatus::kActivationBlocked:
                _lastProblem = "the workshop here isn't the player's yet";
                break;
            case RE::Workshop::StartWorkshopStatus::kAlreadyInWorkshopMode:
                _lastProblem = "the player is in workshop mode already";
                break;
            default:
                _lastProblem = "no workshop near enough";
                break;
            }
            break;
        }
        case Action::Console:
            RE::Console::ToggleOpenConsole();
            break;
        case Action::QuickSave:
        case Action::QuickLoad:
            _lastProblem = quickSaveOrLoad(order.action == Action::QuickSave);
            break;
        case Action::Screenshot:
            RE::MenuControls::GetSingleton()->QueueScreenshot();
            break;
        default:
            _lastProblem = "no start for this action";
            break;
        }
    }

    /**
     * One frame of a held action. False once it has ended. An input layer that switches the action off ends it too.
     */
    bool ActionStarter::keepUp(const Action action, Hold& hold, const double now, [[maybe_unused]] const float seconds)
    {
        if (!switchedOff(infoOf(action, GAME)).empty()) {
            hold.press.letGo();
        }
        const auto press = hold.press.next(now);
        if (!press) {
            return false;
        }
        const bool isDown = press->value > 0.0F;
        auto* controls = RE::PlayerControls::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        switch (action) {
        case Action::Move:
            if (isDown) {
                controls->data.moveInputVec = { std::clamp(hold.arguments.x, -1.0F, 1.0F), std::clamp(hold.arguments.y, -1.0F, 1.0F) };
            }
            break;
        case Action::Turn:
            if (isDown) {
#ifdef ENABLE_FALLOUT_VR
                // the room turns with the player in it, as the game's own smooth turn does
                auto* room = RE::VRWorldData::GetSingleton();
                room->SetYaw(room->GetYaw() + std::clamp(hold.arguments.x, -1.0F, 1.0F) * TURN_SPEED * seconds);
#else
                controls->data.lookInputVec = { std::clamp(hold.arguments.x, -1.0F, 1.0F), std::clamp(hold.arguments.y, -1.0F, 1.0F) };
#endif
            }
            break;
        case Action::Attack:
            feed(controls->attackHandler, "PrimaryAttack", *press, controls->attackHandler);
            break;
        case Action::Aim:
            feed(controls->attackHandler, "SecondaryAttack", *press, controls->attackHandler);
            break;
        case Action::Throw:
            feed(controls->meleeThrowHandler, "Melee", *press, controls->meleeThrowHandler);
            break;
        case Action::Grab:
            if (press->value > 0.0F && press->heldSeconds <= 0.0F) {
#ifdef ENABLE_FALLOUT_VR
                player->StartGrabObjectVR(handOf(hold.arguments));
#else
                player->StartGrabObject();
#endif
            } else if (!isDown) {
#ifdef ENABLE_FALLOUT_VR
                player->DestroyHandMouseSprings(handOf(hold.arguments));
#else
                player->DestroyMouseSprings();
#endif
            }
            break;
        default:
            break;
        }
        return !hold.press.isOver();
    }
}
