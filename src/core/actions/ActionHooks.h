#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "core/actions/ActionTable.h"
#include "core/actions/BlockList.h"
#include "core/actions/PressGate.h"

// Game side: the places where the game's own triggers of an action are refused while it is blocked.
namespace re_bench::actions
{
    // the handlers of the game whose ShouldHandleEvent can be asked first
    enum class HookedHandler : std::uint8_t
    {
        Jump,
        Sneak,
        Sprint,
        RunToggle,
        AutoMove,
        Move,
        Turn,
        Teleport,
        Swim,
        Activate,
        Attack,
        Throw,
        Weapon,
        // the camera's states, which change it: only their TogglePOV is asked about
        FirstPerson,
        ThirdPerson,
        PipboyLight,
        Pipboy,
        Favorites,
        SaveLoad,
        Screenshot,
        Count,
    };

    inline constexpr std::size_t HANDLER_COUNT = static_cast<std::size_t>(HookedHandler::Count);

    /**
     * Refuses the game's own triggers of the blocked actions, below the controller's input: the handler that would act doesn't see the
     * event, or its one call is left out where a handler serves several actions. Input itself isn't touched, so the game's other uses of the
     * button and other mods go on. A hook is written when its action is first blocked and stays; it hands on to the one that was there.
     */
    class ActionHooks
    {
    public:
        std::string hookFor(Action action);

        BlockList blocks;

        // the hooks' side, public for the generated hook functions
        bool shouldHandle(HookedHandler handler, RE::BSInputEventUser* user, const RE::InputEvent* event);

    private:
        std::string hookHandler(HookedHandler handler);

        using ShouldHandle_t = bool (*)(RE::BSInputEventUser*, const RE::InputEvent*);
        std::array<ShouldHandle_t, HANDLER_COUNT> _originals{};
        std::array<PressGate, HANDLER_COUNT> _gates{};
    };

    inline ActionHooks g_actionHooks;
}
