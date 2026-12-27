#pragma once

// Plain std: how a frame's time is split into physics steps, and how strong the solver works in a step of that length.

#include <cstdint>

namespace re_bench::physics
{
    // the game's own shortest and longest step
    constexpr float GAME_STEP = 1.0F / 60.0F;
    constexpr float LONGEST_STEP = 1.0F / 30.0F;
    // the most steps the game takes in a frame
    constexpr std::uint32_t MAX_STEPS = 6;
    // the shortest step the full tau was measured with: below it, tau goes down with the step
    constexpr float SHORTEST_FULL_STEP = 1.0F / 180.0F;

    /**
     * What the physics clock has when a frame's time was added, in seconds of game time.
     */
    struct FrameTime
    {
        float frame = 0.0F; // this frame's own
        float gathered = 0.0F; // with what the last frame left over
        float multiplier = 1.0F; // of the game's time
        std::uint32_t lastCount = 0; // the steps planned for the last frame
    };

    /**
     * A count of 0 leaves the frame to the game.
     */
    struct StepPlan
    {
        std::uint32_t count = 0;
        float length = 0.0F;
    };

    struct SolverPlan
    {
        std::int32_t iterations = 4;
        float tau = 0.6F;
    };

    StepPlan planSteps(const FrameTime& time);
    SolverPlan gameSolver(float step);
    SolverPlan solverFor(float step, std::int32_t iterations, float tau);
    float timeBetweenSteps(float leftOver, float step);
    bool isSleepChecked(float& gathered, float step, float multiplier);
}
