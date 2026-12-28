#include "core/actions/HeldPress.h"

namespace re_bench::actions
{
    /**
     * Ends the press at its next event. One that hasn't begun still goes down first, so the game sees a whole press.
     */
    void HeldPress::letGo()
    {
        _isLetGo = true;
    }

    /**
     * The press' event for this frame, at `now` seconds; nothing once it is over.
     */
    std::optional<PressEvent> HeldPress::next(const double now)
    {
        if (_isOver) {
            return std::nullopt;
        }
        if (!_start) {
            _start = _last = now;
            return PressEvent{ .value = 1.0F, .heldSeconds = 0.0F };
        }
        const auto held = static_cast<float>(now - *_start);
        const bool isInterrupted = now - _last > INTERRUPTED;
        _last = now;
        if (_isLetGo || isInterrupted || (_length && now - *_start >= *_length)) {
            _isOver = true;
            return PressEvent{ .value = 0.0F, .heldSeconds = held };
        }
        return PressEvent{ .value = 1.0F, .heldSeconds = held };
    }
}
