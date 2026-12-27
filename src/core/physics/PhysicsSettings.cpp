#include "core/physics/PhysicsSettings.h"

namespace re_bench::physics
{
    /**
     * A mode as the config has it.
     */
    std::string_view toString(const StepMode mode)
    {
        switch (mode) {
        case StepMode::EachFrame:
            return "frame";
        case StepMode::Between:
            return "between";
        default:
            return "game";
        }
    }

    /**
     * The mode of a config's text: the game's own for one that isn't known.
     */
    StepMode stepModeOf(const std::string_view text)
    {
        if (text == "frame") {
            return StepMode::EachFrame;
        }
        return text == "between" ? StepMode::Between : StepMode::Game;
    }
}
