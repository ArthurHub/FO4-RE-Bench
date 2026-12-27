#pragma once

#include <cstdint>
#include <string_view>

namespace re_bench::physics
{
    /**
     * How the game's physics steps and its frames go together.
     */
    enum class StepMode : std::uint8_t
    {
        // the game's own: steps of 1/60 to 1/30 s, moving bodies shown ahead of the last one by the time left over
        Game,
        // one step a frame of the frame's length, two in a frame longer than 1/60 s
        EachFrame,
        // the game's own steps, moving bodies shown between the last two
        Between,
    };

    /**
     * What the prototype changes, each part by itself. As it is made, it changes nothing.
     */
    struct Settings
    {
        StepMode steps = StepMode::Game;
        // the solver's iterations and tau instead of the game's
        bool solver = false;
        std::int32_t iterations = 8;
        float tau = 0.6F;
        // sleep counted in steps of 1/60 s, however short they are
        bool timedSleep = false;
        // for clutter and weapons near the player or in the hand: the solver slows down what hardly moves
        bool stabilizeNear = false;
        // the same bodies solved with body quality 7
        bool highQualityNear = false;
        float nearRadius = 500.0F; // game units

        [[nodiscard]] bool changesBodies() const
        {
            return stabilizeNear || highQualityNear;
        }
    };

    std::string_view toString(StepMode mode);
    StepMode stepModeOf(std::string_view text);
}
