#include "core/actions/ActionTable.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace
{
    using namespace re_bench::actions;

    // UserEvents::USER_EVENT_FLAG
    constexpr std::uint32_t MOVEMENT = 0x1;
    constexpr std::uint32_t LOOKING = 0x2;
    constexpr std::uint32_t ACTIVATE = 0x4;
    constexpr std::uint32_t MENU = 0x8;
    constexpr std::uint32_t CONSOLE = 0x10;
    constexpr std::uint32_t POV_SWITCH = 0x20;
    constexpr std::uint32_t FIGHTING = 0x40;
    constexpr std::uint32_t SNEAKING = 0x80;
    constexpr std::uint32_t MAIN_FOUR = 0x100;
    constexpr std::uint32_t JUMPING = 0x400;
    constexpr std::uint32_t VATS = 0x800;
    // OtherInputEvents::OTHER_EVENT_FLAG
    constexpr std::uint32_t OTHER_ACTIVATION = 0x2;
    constexpr std::uint32_t OTHER_VATS = 0x10;
    constexpr std::uint32_t OTHER_FAVORITES = 0x20;
    constexpr std::uint32_t OTHER_PIPBOY_LIGHT = 0x40;
    constexpr std::uint32_t OTHER_GRAB = 0x80;

    /**
     * An action on both games.
     */
    struct Row
    {
        ActionInfo flat;
        ActionInfo vr;
    };

    constexpr Row both(const ActionInfo& info)
    {
        return { info, info };
    }

    constexpr auto PLAYER = Moment::PlayerInput;
    constexpr auto ANY = Moment::AnyFrame;

    // in the order of the enum, which a test checks
    constexpr std::array<Row, ACTION_COUNT> ROWS{ {
        both({ Action::Jump, "Jump", true, Start::Once, PLAYER, MOVEMENT | JUMPING, 0, "" }),
        both({ Action::Sneak, "Sneak", true, Start::Once, PLAYER, SNEAKING, 0, "" }),
        both({ Action::Sprint, "Sprint", true, Start::Once, PLAYER, MOVEMENT, 0, "" }),
        both({ Action::RunToggle, "RunToggle", true, Start::Once, PLAYER, MOVEMENT, 0, "" }),
        // VR's handler of it refuses every event, so there is nothing to block
        { { Action::AutoMove, "AutoMove", true, Start::Once, PLAYER, MOVEMENT, 0, "" }, { Action::AutoMove, "AutoMove", false, Start::Once, PLAYER, MOVEMENT, 0, "" } },
        both({ Action::Move, "Move", true, Start::Analog, PLAYER, MOVEMENT, 0, "" }),
        both({ Action::Turn, "Turn", true, Start::Analog, PLAYER, LOOKING, 0, "" }),
        { { Action::Teleport, "Teleport", false, Start::None, PLAYER, 0, 0, "" }, { Action::Teleport, "Teleport", true, Start::None, PLAYER, MOVEMENT, 0, "" } },
        { { Action::Swim, "Swim", false, Start::None, PLAYER, 0, 0, "" }, { Action::Swim, "Swim", true, Start::None, PLAYER, MOVEMENT, 0, "" } },
        both({ Action::Activate, "Activate", true, Start::Once, PLAYER, ACTIVATE, OTHER_ACTIVATION, "Grab, ExitPowerArmor" }),
        both({ Action::Grab, "Grab", false, Start::Held, PLAYER, ACTIVATE, OTHER_ACTIVATION | OTHER_GRAB, "" }),
        both({ Action::ExitPowerArmor, "ExitPowerArmor", false, Start::Once, PLAYER, ACTIVATE, OTHER_ACTIVATION, "" }),
        both({ Action::Attack, "Attack", true, Start::Held, PLAYER, FIGHTING, 0, "power attacks" }),
        { { Action::Aim, "Aim", true, Start::Held, PLAYER, FIGHTING, 0, "block with a melee weapon" }, { Action::Aim, "Aim", false, Start::None, PLAYER, FIGHTING, 0, "" } },
        { { Action::Throw, "Throw", true, Start::Held, PLAYER, FIGHTING, 0, "Bash" }, { Action::Throw, "Throw", true, Start::Held, PLAYER, FIGHTING, 0, "" } },
        { { Action::Bash, "Bash", false, Start::Once, PLAYER, FIGHTING, 0, "" }, { Action::Bash, "Bash", false, Start::None, PLAYER, FIGHTING, 0, "" } },
        { { Action::Weapon, "Weapon", true, Start::Once, PLAYER, FIGHTING, 0, "Reload" },
            { Action::Weapon, "Weapon", true, Start::Once, PLAYER, FIGHTING, 0, "Reload, holding the breath" } },
        both({ Action::Reload, "Reload", true, Start::Once, PLAYER, FIGHTING, 0, "" }),
        { { Action::PointOfView, "PointOfView", true, Start::Once, PLAYER, POV_SWITCH, 0, "Workshop" },
            { Action::PointOfView, "PointOfView", false, Start::None, PLAYER, 0, 0, "" } },
        { { Action::PipboyLight, "PipboyLight", false, Start::Once, ANY, 0, OTHER_PIPBOY_LIGHT, "" },
            { Action::PipboyLight, "PipboyLight", true, Start::Once, ANY, 0, OTHER_PIPBOY_LIGHT, "" } },
        both({ Action::Vats, "Vats", true, Start::Once, PLAYER, FIGHTING | VATS, OTHER_VATS, "" }),
        { { Action::Pipboy, "Pipboy", true, Start::Once, ANY, MENU | MAIN_FOUR, 0, "PipboyLight" }, { Action::Pipboy, "Pipboy", true, Start::Once, ANY, MAIN_FOUR, 0, "" } },
        both({ Action::Pause, "Pause", true, Start::Once, ANY, MENU, 0, "" }),
        both({ Action::Favorites, "Favorites", true, Start::Once, ANY, MENU, OTHER_FAVORITES, "the favorites' own keys" }),
        both({ Action::Wait, "Wait", false, Start::Once, ANY, MENU, 0, "" }),
        both({ Action::Workshop, "Workshop", true, Start::Once, PLAYER, MOVEMENT, 0, "" }),
        both({ Action::Console, "Console", true, Start::Once, ANY, CONSOLE, 0, "" }),
        both({ Action::QuickSave, "QuickSave", true, Start::Once, ANY, 0, 0, "" }),
        both({ Action::QuickLoad, "QuickLoad", true, Start::Once, ANY, 0, 0, "" }),
        both({ Action::Screenshot, "Screenshot", true, Start::Once, ANY, 0, 0, "" }),
    } };

    bool equalIgnoringCase(const std::string_view a, const std::string_view b)
    {
        return std::ranges::equal(a, b, [](const char x, const char y) {
            return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
        });
    }
}

namespace re_bench::actions
{
    const ActionInfo& infoOf(const Action action, const Game game)
    {
        const auto& row = ROWS.at(static_cast<std::size_t>(action));
        return game == Game::VR ? row.vr : row.flat;
    }

    /**
     * The action of a name, in any case; nothing for a name that isn't one.
     */
    std::optional<Action> actionNamed(const std::string_view name)
    {
        const auto found = std::ranges::find_if(ROWS, [&](const Row& row) {
            return equalIgnoringCase(row.flat.name, name);
        });
        return found == ROWS.end() ? std::nullopt : std::optional(found->flat.action);
    }

    std::string_view toString(const Start start)
    {
        switch (start) {
        case Start::Once:
            return "once";
        case Start::Held:
            return "held";
        case Start::Analog:
            return "analog";
        default:
            return "none";
        }
    }
}
