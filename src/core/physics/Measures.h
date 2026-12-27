#pragma once

// Plain std: what a stretch of frames says about the physics' steps, its cost, and how evenly a body moves.

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <vector>

namespace re_bench::physics
{
    struct Summary
    {
        std::size_t count = 0;
        double average = 0.0;
        double least = 0.0;
        double most = 0.0;
        double percentile99 = 0.0;
    };

    /**
     * One update of the player's physics world, as the step listener saw it. Times in seconds of game time.
     */
    struct UpdateRecord
    {
        std::uint32_t steps = 0;
        float step = 0.0F; // the length of one
        float frame = 0.0F; // the time the game gave the frame
        float leftOver = 0.0F; // after the last step
        float microseconds = 0.0F; // what the update took
        std::uint32_t activeBodies = 0;
        // of the comparison scene
        float jointGap = 0.0F; // the largest, in millimeters
        float pileSpeed = 0.0F; // of its fastest body, in millimeters a second
        std::uint32_t pileAwake = 0; // of its bodies
        std::int32_t iterations = 0; // the solver's
        float tau = 0.0F;
        float fastest = 0.0F; // of all awake bodies the solver moves, in meters a second
    };

    struct UpdateReport
    {
        std::size_t updates = 0;
        std::map<std::uint32_t, std::size_t> updatesByStepCount;
        Summary step; // milliseconds
        Summary cost; // microseconds
        Summary activeBodies;
        Summary jointGap;
        double frameTime = 0.0; // seconds the game gave
        double steppedTime = 0.0; // seconds the steps took up
        double lostTime = 0.0; // seconds of the first that are neither in the second nor left over
        double pileAtRestAfter = -1.0; // seconds of game time; below 0: it never was, or there is none
        double pileAsleepAfter = -1.0; // the same for the last of its bodies to fall asleep
        double fastest = 0.0; // body of the stretch, meters a second
        UpdateRecord last;
    };

    struct PathPoint
    {
        double time = 0.0;
        std::array<double, 3> place{};
    };

    Summary summarize(std::vector<double> values);
    UpdateReport reportOf(std::span<const UpdateRecord> updates);
    std::vector<double> offSmoothPath(std::span<const PathPoint> path);
}
