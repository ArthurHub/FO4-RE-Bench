#pragma once

#include <utility>
#include <vector>

namespace re_bench::physics
{
    /**
     * Has one physics world count sleep by time. The engine counts the calm steps of each motion and lets it sleep after so
     * many, however short they are; with this, no more of them count than there are at 60 steps a second. Only for the thread
     * that steps the world: beforeSolve() between a step's collisions and its solving, afterStep() after it.
     */
    class SleepClock
    {
    public:
        void beforeSolve(const RE::hknpWorld& world, float step, float multiplier);
        void afterStep(RE::hknpWorld& world);

    private:
        float _gathered = 0.0F; // since a step last counted
        // the motions that were awake in a step that doesn't count, and how close to sleep each was before it
        std::vector<std::pair<std::uint32_t, RE::hknpDeactivationManager::MotionState>> _held;
    };
}
