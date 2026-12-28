#include "core/actions/ActionHooks.h"

#include <algorithm>
#include <format>
#include <utility>

#include "core/common/CallSiteHook.h"

namespace
{
    using namespace re_bench::actions;

    constexpr auto HOOK_NAME = "Game actions prototype";
    // BSInputEventUser::ShouldHandleEvent's place in the vtable, the same on every version
    constexpr std::size_t SHOULD_HANDLE_SLOT = 1;

    // what each call site called before the hook: the game's function, or an earlier mod's hook
    using TogglePause_t = void (*)(bool, const char*);
    using ToggleConsole_t = void (*)();
    using StartWorkshop_t = RE::TESObjectREFR* (*)(RE::Workshop::StartWorkshopStatus&);
    using DoAction_t = bool (*)(RE::PlayerControls*, RE::DEFAULT_OBJECT, RE::ActionInput::ACTIONPRIORITY);
    using HandleMenuButton_t = void (*)(const RE::ButtonEvent&);
    TogglePause_t g_togglePause = nullptr;
    ToggleConsole_t g_toggleConsole = nullptr;
    StartWorkshop_t g_startWorkshop = nullptr;
    StartWorkshop_t g_promptWorkshop = nullptr;
    DoAction_t g_reload = nullptr;
    HandleMenuButton_t g_vats = nullptr;

    void onTogglePause(const bool ignoreBlocks, const char* caller)
    {
        if (!g_actionHooks.blocks.isBlocked(Action::Pause)) {
            g_togglePause(ignoreBlocks, caller);
        }
    }

    void onToggleConsole()
    {
        // a console that is open can be closed
        if (!g_actionHooks.blocks.isBlocked(Action::Console) || RE::UI::GetSingleton()->GetMenuOpen<RE::Console>()) {
            g_toggleConsole();
        }
    }

    /**
     * In place of the game's start of the workshop, at each call a button leads to.
     */
    template <StartWorkshop_t& Original>
    RE::TESObjectREFR* onStartWorkshop(RE::Workshop::StartWorkshopStatus& status)
    {
        if (g_actionHooks.blocks.isBlocked(Action::Workshop)) {
            status = RE::Workshop::StartWorkshopStatus::kNoNearbyWorkshop;
            return nullptr;
        }
        return Original(status);
    }

    bool onReload(RE::PlayerControls* controls, const RE::DEFAULT_OBJECT action, const RE::ActionInput::ACTIONPRIORITY priority)
    {
        return !g_actionHooks.blocks.isBlocked(Action::Reload) && g_reload(controls, action, priority);
    }

    void onVats(const RE::ButtonEvent& event)
    {
        if (!g_actionHooks.blocks.isBlocked(Action::Vats)) {
            g_vats(event);
        }
    }

    /**
     * Writes the hook of one call and answers what keeps it from that, if anything.
     */
    template <class T>
    std::string hookCall(T& original, const T hook, const RE::HookSites::CallSite& site, const std::string_view name)
    {
        if (original) {
            return {};
        }
        // the menus' thread may come through as soon as the call is written
        original = reinterpret_cast<T>(site.callee());
        original = reinterpret_cast<T>(f4cf::common::writeCallHook(site.address(), site.callee(), reinterpret_cast<std::uintptr_t>(hook), std::format("{}: {}", HOOK_NAME, name)));
        return original ? std::string{} : std::format("the call for {} isn't the game's: see the log", name);
    }

    /**
     * The workshop starts from two buttons' calls on flat: the point of view's, held, and that of the prompt the HUD shows near a workshop.
     */
    std::string hookWorkshop()
    {
        auto problem = hookCall(g_startWorkshop, &onStartWorkshop<g_startWorkshop>, RE::HookSites::WorkshopButtonStart, "the workshop's button");
#ifndef ENABLE_FALLOUT_VR
        if (problem.empty()) {
            problem = hookCall(g_promptWorkshop, &onStartWorkshop<g_promptWorkshop>, RE::HookSites::WorkshopPromptStart, "the workshop's prompt");
        }
#endif
        return problem;
    }

    template <std::size_t I>
    bool shouldHandleThunk(RE::BSInputEventUser* user, const RE::InputEvent* event)
    {
        return g_actionHooks.shouldHandle(static_cast<HookedHandler>(I), user, event);
    }

    template <std::size_t... I>
    constexpr auto thunksOf(std::index_sequence<I...>)
    {
        return std::array<bool (*)(RE::BSInputEventUser*, const RE::InputEvent*), sizeof...(I)>{ &shouldHandleThunk<I>... };
    }

    constexpr auto THUNKS = thunksOf(std::make_index_sequence<HANDLER_COUNT>{});

    RE::BSInputEventUser* cameraState(const RE::CameraStates::CameraState state)
    {
        const auto* camera = RE::PlayerCamera::GetSingleton();
        return camera ? static_cast<RE::BSInputEventUser*>(camera->cameraStates[state].get()) : nullptr;
    }

    /**
     * The game's one object of a handler, or null while the game hasn't made it or on the game that has none.
     */
    RE::BSInputEventUser* objectOf(const HookedHandler handler)
    {
        auto* player = RE::PlayerControls::GetSingleton();
        auto* menus = RE::MenuControls::GetSingleton();
        if (!player || !menus) {
            return nullptr;
        }
        // some of the handlers have no definition in FO4-CommonLib; each begins with its BSInputEventUser
        const auto user = [](auto* object) {
            return reinterpret_cast<RE::BSInputEventUser*>(object);
        };
        switch (handler) {
        case HookedHandler::Jump:
            return user(player->jumpHandler);
        case HookedHandler::Sneak:
            return user(player->sneakHandler);
        case HookedHandler::Sprint:
            return user(player->sprintHandler);
        case HookedHandler::RunToggle:
            return user(player->toggleRunHandler);
        case HookedHandler::AutoMove:
            return user(player->autoMoveHandler);
        case HookedHandler::Move:
            return user(player->movementHandler);
        case HookedHandler::Turn:
            return user(player->lookHandler);
#ifdef ENABLE_FALLOUT_VR
        case HookedHandler::Teleport:
            return user(player->teleportHandler);
        case HookedHandler::Swim:
            return user(player->vrSwimHandler);
        case HookedHandler::PipboyLight:
            return user(player->pipboyLightHandler);
#endif
        case HookedHandler::Activate:
            return user(player->activateHandler);
        case HookedHandler::Attack:
            return user(player->attackHandler);
        case HookedHandler::Throw:
            return user(player->meleeThrowHandler);
        case HookedHandler::Weapon:
            return user(player->readyWeaponHandler);
        case HookedHandler::FirstPerson:
            return cameraState(RE::CameraStates::kFirstPerson);
        case HookedHandler::ThirdPerson:
            return cameraState(RE::CameraStates::k3rdPerson);
        case HookedHandler::Pipboy:
            return user(menus->pipboyHandler);
        case HookedHandler::SaveLoad:
            return user(menus->quickSaveLoadHandler);
        case HookedHandler::Screenshot:
            return user(menus->screenshotHandler);
        case HookedHandler::Favorites:
            // the BSInputEventUser is the second base, behind the receiver
            return static_cast<RE::BSInputEventUser*>(RE::FavoritesManager::GetSingleton());
        default:
            return nullptr;
        }
    }

    // the action of each handler, in the enum's order; of the two that serve two actions, the first
    constexpr std::array<Action, HANDLER_COUNT> ACTIONS{ Action::Jump,
        Action::Sneak,
        Action::Sprint,
        Action::RunToggle,
        Action::AutoMove,
        Action::Move,
        Action::Turn,
        Action::Teleport,
        Action::Swim,
        Action::Activate,
        Action::Attack,
        Action::Throw,
        Action::Weapon,
        Action::PointOfView,
        Action::PointOfView,
        Action::PipboyLight,
        Action::Pipboy,
        Action::Favorites,
        Action::QuickSave,
        Action::Screenshot };

    /**
     * The action an event would start in a handler. Two handlers serve two actions and tell them apart by the user event.
     */
    Action actionOf(const HookedHandler handler, const RE::InputEvent& event)
    {
        if (handler == HookedHandler::Attack && event.QUserEvent() == "SecondaryAttack") {
            return Action::Aim;
        }
        if (handler == HookedHandler::SaveLoad && event.QUserEvent() == "Quickload") {
            return Action::QuickLoad;
        }
        return ACTIONS[static_cast<std::size_t>(handler)];
    }

    HookedHandler handlerOf(const Action action)
    {
        if (action == Action::Aim) {
            return HookedHandler::Attack;
        }
        if (action == Action::QuickLoad) {
            return HookedHandler::SaveLoad;
        }
        return static_cast<HookedHandler>(std::ranges::find(ACTIONS, action) - ACTIONS.begin());
    }

    /**
     * Where an event stands in its press. A press on a wand's touchpad comes as an event of the pad's position.
     */
    PressPhase phaseOf(const RE::InputEvent& event)
    {
        if (const auto* button = event.As<RE::ButtonEvent>()) {
            if (button->value > 0.0F) {
                return button->heldDownSecs > 0.0F ? PressPhase::Held : PressPhase::Down;
            }
            return PressPhase::Up;
        }
        if (const auto* stick = event.As<RE::ThumbstickEvent>()) {
            return stick->currDir == RE::DIRECTION_VAL::kNone ? PressPhase::Rest : PressPhase::Other;
        }
        return PressPhase::Other;
    }

    std::uint64_t buttonOf(const RE::InputEvent& event)
    {
        const auto* id = event.HasIDCode() ? static_cast<const RE::IDEvent*>(&event) : nullptr;
        return static_cast<std::uint64_t>(static_cast<std::uint32_t>(event.deviceID)) << 32 | static_cast<std::uint32_t>(id ? id->idCode : -1);
    }

    /**
     * Whether the menu an action opens is open, whose button then closes it.
     */
    bool isOpen(const Action action)
    {
        const auto* ui = RE::UI::GetSingleton();
        if (action == Action::Pipboy) {
            auto* pipboy = RE::PipboyManager::GetSingleton();
            return ui->GetMenuOpen("PipboyMenu") || (pipboy && pipboy->QPipboyActive());
        }
        return action == Action::Favorites && ui->GetMenuOpen("FavoritesMenu");
    }
}

namespace re_bench::actions
{
    /**
     * Writes the hook an action's block needs, once. Answers what keeps it from that, or nothing. Game thread.
     */
    std::string ActionHooks::hookFor(const Action action)
    {
        switch (action) {
        case Action::Pause:
            return hookCall(g_togglePause, &onTogglePause, RE::HookSites::PauseButtonToggle, "the pause button");
        case Action::Console:
            return hookCall(g_toggleConsole, &onToggleConsole, RE::HookSites::ConsoleKeyToggle, "the console's key");
        case Action::Workshop:
            return hookWorkshop();
        case Action::Reload:
            return hookCall(g_reload, &onReload, RE::HookSites::ReloadButtonAction, "the reload button");
        case Action::Vats:
            return hookCall(g_vats, &onVats, RE::HookSites::VATSDecision, "the VATS button");
        case Action::PointOfView: {
            auto problem = hookHandler(HookedHandler::FirstPerson);
            return problem.empty() ? hookHandler(HookedHandler::ThirdPerson) : problem;
        }
        default:
            return hookHandler(handlerOf(action));
        }
    }

    /**
     * Puts the bench in front of a handler's ShouldHandleEvent, through the vtable of the game's one object. What was in the slot, the game's
     * function or another mod's, is asked next.
     */
    std::string ActionHooks::hookHandler(const HookedHandler handler)
    {
        const auto index = static_cast<std::size_t>(handler);
        if (handler == HookedHandler::Count) {
            return "no place in the game stops this action";
        }
        if (_originals[index]) {
            return {};
        }
        auto* object = objectOf(handler);
        if (!object) {
            return "the game has no such handler, or hasn't made it yet";
        }
        const auto slot = *reinterpret_cast<std::uintptr_t*>(object) + SHOULD_HANDLE_SLOT * sizeof(void*);
        const auto before = *reinterpret_cast<const std::uintptr_t*>(slot);
        // first the original: the menus' thread may come through the slot at once
        _originals[index] = reinterpret_cast<ShouldHandle_t>(before);
        REL::safe_write(slot, reinterpret_cast<std::uintptr_t>(THUNKS[index]));
        logger::info("{}: handler {} hooked at {:#x}, before it {}", HOOK_NAME, index, slot, f4cf::common::describeHookOwner(before));
        return {};
    }

    /**
     * A handler is asked whether it takes an event. Events of no device are the game's own, which it makes to end or repeat what a handler
     * does, and are never refused. A camera state takes the zoom and more besides, of which only the point of view is an action.
     */
    bool ActionHooks::shouldHandle(const HookedHandler handler, RE::BSInputEventUser* user, const RE::InputEvent* event)
    {
        const auto index = static_cast<std::size_t>(handler);
        const bool isCamera = handler == HookedHandler::FirstPerson || handler == HookedHandler::ThirdPerson;
        if (event && event->device != RE::INPUT_DEVICE::kNone && (!isCamera || event->QUserEvent() == "TogglePOV")) {
            const auto action = actionOf(handler, *event);
            const bool isBlocked = blocks.isBlocked(action) && !isOpen(action);
            if (!_gates[index].passes(buttonOf(*event), phaseOf(*event), isBlocked)) {
                return false;
            }
        }
        return _originals[index](user, event);
    }
}
