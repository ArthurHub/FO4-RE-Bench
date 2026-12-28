#pragma once

#include <array>
#include <cstdint>

// Plain std: which of a button's events reach the game while its action is blocked.
namespace re_bench::actions
{
    /**
     * Where an event stands in a press. Rest is a stick let go of; Other an event without a press, such as a stick that is pushed.
     */
    enum class PressPhase : std::uint8_t
    {
        Down,
        Held,
        Up,
        Rest,
        Other,
    };

    /**
     * Decides whole presses, not single events: a press that began while its action was free is seen through to its release, so nothing the
     * game holds is left hanging, and one that began while the action was blocked stays refused until the button is let go of. The game asks
     * more than once about one event and gets the same answer. For one thread.
     */
    class PressGate
    {
    public:
        bool passes(std::uint64_t button, PressPhase phase, bool isBlocked);

    private:
        struct Press
        {
            std::uint64_t button = 0;
            bool isUsed = false;
            bool isRefused = false;
        };

        // two wands, with a button to spare on each
        std::array<Press, 4> _presses{};
        std::size_t _next = 0;
    };
}
