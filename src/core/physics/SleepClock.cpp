#include "core/physics/SleepClock.h"

#include "core/physics/StepPlan.h"

namespace re_bench::physics
{
    /**
     * Before the solving, whose integration counts the step: in a step that is not to count, keeps what the engine knows of
     * each awake motion. `multiplier` is the game's of its time.
     */
    void SleepClock::beforeSolve(const RE::hknpWorld& world, const float step, const float multiplier)
    {
        _held.clear();
        if (isSleepChecked(_gathered, step, multiplier) || !world.deactivationEnabled || !world.deactivationManager) {
            return;
        }
        const auto& states = world.deactivationManager->motionStates;
        for (const auto id : world.bodyManager.activeBodyIds) {
            const auto motion = world.GetBody(id).motionIndex;
            if (motion != 0 && motion < static_cast<std::uint32_t>(states.size())) {
                _held.emplace_back(motion, states[static_cast<std::int32_t>(motion)]);
            }
        }
    }

    /**
     * Puts back what beforeSolve() kept, as if the step had not been counted. Not for a motion that was told meanwhile never
     * to sleep.
     */
    void SleepClock::afterStep(RE::hknpWorld& world)
    {
        constexpr std::uint8_t NEVER_SLEEPS = 0xFF;
        for (const auto& [motion, state] : _held) {
            auto& states = world.deactivationManager->motionStates;
            if (motion < static_cast<std::uint32_t>(states.size()) && states[static_cast<std::int32_t>(motion)].numRestFrames != NEVER_SLEEPS) {
                states[static_cast<std::int32_t>(motion)] = state;
            }
        }
        _held.clear();
    }
}
