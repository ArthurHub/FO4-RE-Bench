#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

#include "core/physics/StepPlan.h"

using namespace re_bench::physics;
using Catch::Approx;

namespace
{
    struct Played
    {
        std::vector<std::uint32_t> counts;
        double given = 0.0;
        double stepped = 0.0;
        float leftOver = 0.0F;
        float longest = 0.0F;
    };

    /**
     * Frames played through the plan as the game's clock does: what the steps don't use is left for the next frame.
     */
    Played play(const std::vector<float>& a_milliseconds, const float a_multiplier = 1.0F, const float a_leftOver = 0.0F)
    {
        Played played;
        played.leftOver = a_leftOver;
        std::uint32_t last = 0;
        for (const float milliseconds : a_milliseconds) {
            const float frame = milliseconds / 1000.0F * a_multiplier;
            const float gathered = played.leftOver + frame;
            const auto plan = planSteps({ .frame = frame, .gathered = gathered, .multiplier = a_multiplier, .lastCount = last });
            last = plan.count;
            played.counts.push_back(plan.count);
            played.given += frame;
            played.stepped += static_cast<double>(plan.length) * plan.count;
            played.leftOver = gathered - plan.length * static_cast<float>(plan.count);
            played.longest = plan.length > played.longest ? plan.length : played.longest;
        }
        return played;
    }

    std::vector<float> repeated(const std::vector<float>& a_pattern, const int a_times)
    {
        std::vector<float> frames;
        for (int i = 0; i < a_times; ++i) {
            frames.insert(frames.end(), a_pattern.begin(), a_pattern.end());
        }
        return frames;
    }

    bool all(const std::vector<std::uint32_t>& a_counts, const std::uint32_t a_count)
    {
        for (const auto count : a_counts) {
            if (count != a_count) {
                return false;
            }
        }
        return true;
    }
}

TEST_CASE("StepPlan: a frame up to 1/60 s is one step of its length", "[physics]")
{
    for (const float milliseconds : { 8.0F, 11.0F, 12.0F, 14.0F, 16.0F }) {
        const auto plan = planSteps({ .frame = milliseconds / 1000.0F, .gathered = milliseconds / 1000.0F });
        CHECK(plan.count == 1);
        CHECK(plan.length == Approx(milliseconds / 1000.0F));
    }
}

TEST_CASE("StepPlan: 60 frames a second in whole milliseconds stays at one step", "[physics]")
{
    CHECK(all(play(repeated({ 17.0F, 17.0F, 16.0F }, 100)).counts, 1));
}

TEST_CASE("StepPlan: after a hitch 60 frames a second comes back to one step", "[physics]")
{
    auto frames = repeated({ 17.0F, 17.0F, 16.0F }, 10);
    frames.insert(frames.begin(), 40.0F);
    const auto played = play(frames);
    CHECK(played.counts.front() == 2);
    CHECK(played.counts[3] == 1);
    CHECK(played.counts.back() == 1);
}

TEST_CASE("StepPlan: a longer frame is two steps", "[physics]")
{
    CHECK(all(play(repeated({ 22.0F, 22.0F, 23.0F }, 20)).counts, 2));
    CHECK(all(play(repeated({ 33.0F, 34.0F }, 20)).counts, 2));
}

TEST_CASE("StepPlan: no step of a hitch is longer than the game's longest", "[physics]")
{
    // 166 ms is the longest frame the game's timer gives
    const auto played = play({ 11.0F, 166.0F, 11.0F, 100.0F, 70.0F });
    CHECK(played.counts == std::vector<std::uint32_t>{ 1, 5, 1, 3, 3 });
    CHECK(played.longest <= LONGEST_STEP * 1.0011F);
}

TEST_CASE("StepPlan: no time is lost or added", "[physics]")
{
    for (const float multiplier : { 0.1F, 0.25F, 1.0F, 2.0F }) {
        const auto played = play(repeated({ 11.0F, 11.0F, 12.0F, 25.0F, 8.0F, 90.0F, 166.0F }, 300), multiplier, 0.012F);
        CHECK(played.stepped + played.leftOver == Approx(played.given + 0.012).epsilon(1.0E-5));
        CHECK(played.leftOver < 0.0001F);
    }
}

TEST_CASE("StepPlan: the left-over of the game's own steps goes into the first frame", "[physics]")
{
    const auto played = play({ 11.0F, 11.0F }, 1.0F, 0.015F);
    CHECK(played.counts == std::vector<std::uint32_t>{ 2, 1 });
    CHECK(played.leftOver < 0.0001F);
}

TEST_CASE("StepPlan: slow motion takes one short step a frame", "[physics]")
{
    const auto played = play(repeated({ 11.0F, 22.0F }, 10), 0.2F);
    CHECK(all(played.counts, 1));
}

TEST_CASE("StepPlan: stopped time is the game's own business", "[physics]")
{
    CHECK(planSteps({ .frame = 0.0F, .gathered = 0.01F }).count == 0);
    CHECK(planSteps({ .frame = 0.0F, .gathered = 0.0F }).count == 0);
    CHECK(planSteps({ .frame = -0.01F, .gathered = 0.01F }).count == 0);
}

TEST_CASE("StepPlan: a step is never longer than a frame without a left-over", "[physics]")
{
    // rounding of a left-over must not make a step longer than the frame: the cloth would skip it
    const float frame = 0.011F;
    const auto plan = planSteps({ .frame = frame, .gathered = frame + 5.0E-7F });
    CHECK(plan.length <= frame);
}

TEST_CASE("StepPlan: the game's solver rule", "[physics]")
{
    CHECK(gameSolver(1.0F / 60.0F).iterations == 4);
    CHECK(gameSolver(1.0F / 60.0F).tau == Approx(0.6F));
    CHECK(gameSolver(1.0F / 90.0F).iterations == 4);
    CHECK(gameSolver(1.0F / 90.0F).tau == Approx(0.4F));
    CHECK(gameSolver(1.0F / 30.0F).iterations == 8);
    CHECK(gameSolver(1.0F / 30.0F).tau == Approx(0.6F));
}

TEST_CASE("StepPlan: the solver's strength", "[physics]")
{
    CHECK(solverFor(1.0F / 90.0F, 8, 0.6F).iterations == 8);
    CHECK(solverFor(1.0F / 90.0F, 8, 0.6F).tau == Approx(0.6F));
    // never fewer iterations than the game gives a long step
    CHECK(solverFor(1.0F / 30.0F, 4, 0.6F).iterations == 8);
    // in slow motion the speed of the correction stays that of the shortest measured step
    const auto slow = solverFor(1.0F / 1800.0F, 8, 0.6F);
    CHECK(slow.iterations == 8);
    CHECK(slow.tau == Approx(0.06F));
    CHECK(solverFor(1.0F / 60.0F, 500, 7.0F).iterations == 32);
    CHECK(solverFor(1.0F / 60.0F, 500, 7.0F).tau == Approx(1.0F));
}

TEST_CASE("StepPlan: between two steps", "[physics]")
{
    CHECK(timeBetweenSteps(0.0F, 0.0166F) == Approx(-0.0166F));
    CHECK(timeBetweenSteps(0.01F, 0.0166F) == Approx(-0.0066F));
    // never ahead of the last step
    CHECK(timeBetweenSteps(0.02F, 0.0166F) <= 0.0F);
}

TEST_CASE("Sleep: at 60 steps a second and below every step counts")
{
    for (const float step : { 1.0F / 60.0F, 1.0F / 45.0F, 1.0F / 30.0F }) {
        float gathered = 0.0F;
        for (int i = 0; i < 200; ++i) {
            CHECK(isSleepChecked(gathered, step, 1.0F));
        }
    }
}

TEST_CASE("Sleep: of shorter steps as many count as there are at 60 a second")
{
    for (const float rate : { 72.0F, 90.0F, 120.0F, 125.0F, 240.0F }) {
        // the game's time slowed down makes its own steps shorter by as much
        for (const float multiplier : { 1.0F, 0.1F, 2.0F }) {
            float gathered = 0.0F;
            int counted = 0;
            for (int i = 0; i < static_cast<int>(rate) * 10; ++i) {
                counted += isSleepChecked(gathered, multiplier / rate, multiplier) ? 1 : 0;
            }
            CHECK(counted >= 597);
            CHECK(counted <= 600);
        }
    }
}
