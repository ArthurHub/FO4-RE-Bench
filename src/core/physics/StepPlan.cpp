#include "core/physics/StepPlan.h"

#include <algorithm>
#include <cmath>

namespace re_bench::physics
{
    /**
     * One step of the frame's length, two when the frame is longer than 1/60 s, more only so that none is longer than the
     * game's longest. The game's frame time is whole milliseconds, 16 and 17 in turn at 60 frames a second: one step turns
     * into two only 10 % above 1/60 s, and two into one at 1/60 s. A left-over that is only rounding is not spread over the
     * steps: a step longer than the frame makes the cloth skip it.
     */
    StepPlan planSteps(const FrameTime& time)
    {
        constexpr float ROUNDING = 1.0E-6F;
        constexpr float TWO_FROM = GAME_STEP * 1.1F;
        constexpr float ONE_AGAIN = GAME_STEP + 0.0001F;
        if (time.frame <= 0.0F || time.gathered <= 0.0F) {
            return {};
        }
        const float spent = time.gathered - time.frame < ROUNDING ? time.frame : time.gathered;
        const float longest = LONGEST_STEP * (std::max)(1.0F, time.multiplier);
        std::uint32_t count = 1;
        if (spent > (time.lastCount > 1 ? ONE_AGAIN : TWO_FROM)) {
            const auto needed = std::ceil(spent / longest - 0.001F);
            count = static_cast<std::uint32_t>(std::clamp(needed, 2.0F, static_cast<float>(MAX_STEPS)));
        }
        return { .count = count, .length = (std::min)(spent / static_cast<float>(count), longest * 1.001F) };
    }

    /**
     * The iterations and tau bhkWorld::ScaleSolverInfo gives a step of this length.
     */
    SolverPlan gameSolver(const float step)
    {
        const float ratio = GAME_STEP / step;
        const auto iterations = (std::max)(4, static_cast<std::int32_t>(4.0F / ratio + 0.999F));
        return { .iterations = iterations, .tau = 0.6F / (static_cast<float>(iterations) * ratio / 4.0F) };
    }

    /**
     * The wanted iterations, or the game's own where a long step gives it more. The solver takes out `tau` of an error in
     * each iteration of each step, so the same tau in the tiny steps of slow motion would throw overlapping bodies apart:
     * below the shortest step it was measured with, it goes down with the step, which keeps the speed of the correction.
     */
    SolverPlan solverFor(const float step, const std::int32_t iterations, const float tau)
    {
        const float share = (std::min)(1.0F, step / SHORTEST_FULL_STEP);
        return { .iterations = (std::clamp)((std::max)(iterations, gameSolver(step).iterations), 1, 32), .tau = std::clamp(tau, 0.05F, 1.0F) * share };
    }

    /**
     * Whether this step is one that counts towards sleep. The engine counts steps and was made for steps of 1/60 s: of shorter
     * ones only so many count that they come no faster than that. `gathered` is the time since the last that did, kept from
     * step to step; `multiplier` is the game's of its time, by which its own steps are longer or shorter too.
     */
    bool isSleepChecked(float& gathered, const float step, const float multiplier)
    {
        constexpr float ROUNDING = 1.0E-5F;
        const float every = GAME_STEP * multiplier;
        gathered += step;
        if (gathered < every - ROUNDING) {
            return false;
        }
        gathered = std::clamp(gathered - every, 0.0F, every);
        return true;
    }

    /**
     * The time to predict a body by so that it is shown between its last two steps, not ahead of the last one: the game asks
     * for the time that is left over, which is less than a step, and the same time after the step before is one step earlier.
     */
    float timeBetweenSteps(const float leftOver, const float step)
    {
        return (std::min)(0.0F, leftOver - step);
    }
}
