#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// Plain std: the game's actions by name, and what can be done with each on VR and on flat.
namespace re_bench::actions
{
    /**
     * What a button can start in the game. An action's number is its bit in the set of blocked actions.
     */
    enum class Action : std::uint8_t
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
        Grab,
        ExitPowerArmor,
        Attack,
        Aim,
        Throw,
        Bash,
        Weapon,
        Reload,
        PointOfView,
        PipboyLight,
        Vats,
        Pipboy,
        Pause,
        Favorites,
        Wait,
        Workshop,
        Console,
        QuickSave,
        QuickLoad,
        Screenshot,
        Count,
    };

    inline constexpr std::size_t ACTION_COUNT = static_cast<std::size_t>(Action::Count);
    static_assert(ACTION_COUNT <= 64);

    enum class Game : std::uint8_t
    {
        Flat,
        VR,
    };

    /**
     * How an action is started: not at all, once, as a button that is held and let go of, or as a stick's position.
     */
    enum class Start : std::uint8_t
    {
        None,
        Once,
        Held,
        Analog,
    };

    /**
     * When an action is started: with the player's controls, which the game stops in menus, or in any frame.
     */
    enum class Moment : std::uint8_t
    {
        PlayerInput,
        AnyFrame,
    };

    /**
     * An action on one game. The flags are the game's own: UserEvents::USER_EVENT_FLAG and OtherInputEvents::OTHER_EVENT_FLAG
     * that a quest or a menu switches off, and that a start checks. `alsoStops` names what else goes with a block.
     */
    struct ActionInfo
    {
        Action action = Action::Count;
        std::string_view name;
        bool canBlock = false;
        Start start = Start::None;
        Moment moment = Moment::PlayerInput;
        std::uint32_t userFlags = 0;
        std::uint32_t otherFlags = 0;
        std::string_view alsoStops;
    };

    const ActionInfo& infoOf(Action action, Game game);
    std::optional<Action> actionNamed(std::string_view name);
    std::string_view toString(Start start);
}
