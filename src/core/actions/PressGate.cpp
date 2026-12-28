#include "core/actions/PressGate.h"

#include <algorithm>

namespace re_bench::actions
{
    /**
     * Whether an event may reach the game. `button` tells the buttons of the devices apart.
     */
    bool PressGate::passes(const std::uint64_t button, const PressPhase phase, const bool isBlocked)
    {
        if (phase == PressPhase::Rest) {
            return true;
        }
        if (phase == PressPhase::Other) {
            return !isBlocked;
        }
        auto* const end = _presses.data() + _presses.size();
        auto* press = std::find_if(_presses.data(), end, [&](const Press& known) {
            return known.isUsed && known.button == button;
        });
        if (phase != PressPhase::Down) {
            // a press that began before the gate was there is the game's
            return press == end || !press->isRefused;
        }
        if (press == end) {
            press = &_presses[_next];
            _next = (_next + 1) % _presses.size();
        }
        *press = { .button = button, .isUsed = true, .isRefused = isBlocked };
        return !isBlocked;
    }
}
