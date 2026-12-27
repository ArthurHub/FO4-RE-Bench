#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/physics/Measures.h"

using namespace re_bench::physics;
using Catch::Approx;

namespace
{
    double mostOf(const std::vector<double>& a_values)
    {
        return a_values.empty() ? -1.0 : *std::ranges::max_element(a_values);
    }

    PathPoint thrownAt(const double a_time, const double a_shownAt)
    {
        return { .time = a_time, .place = { 100.0 * a_shownAt, 0.0, 300.0 * a_shownAt - 343.0 * a_shownAt * a_shownAt } };
    }
}

TEST_CASE("Measures: a summary", "[physics]")
{
    std::vector<double> values;
    for (int i = 100; i >= 1; --i) {
        values.push_back(i);
    }
    const auto summary = summarize(values);
    CHECK(summary.count == 100);
    CHECK(summary.average == Approx(50.5));
    CHECK(summary.least == Approx(1.0));
    CHECK(summary.most == Approx(100.0));
    CHECK(summary.percentile99 == Approx(99.0));
    CHECK(summarize({}).count == 0);
    CHECK(summarize({ 3.0 }).percentile99 == Approx(3.0));
}

TEST_CASE("Measures: a thrown body shown in time is on its smooth path", "[physics]")
{
    std::vector<PathPoint> path;
    double time = 0.0;
    for (int i = 0; i < 60; ++i) {
        // whole milliseconds, as the game's frames are
        time += i % 4 == 0 ? 0.012 : 0.011;
        path.push_back(thrownAt(time, time));
    }
    const auto off = offSmoothPath(path);
    CHECK(off.size() == 54);
    CHECK(mostOf(off) < 1.0E-6);
}

TEST_CASE("Measures: a body shown only at whole steps is off by a part of a step", "[physics]")
{
    std::vector<PathPoint> path;
    for (int i = 0; i < 90; ++i) {
        const double time = i / 90.0;
        path.push_back(thrownAt(time, std::floor(time * 60.0 + 1.0E-6) / 60.0));
    }
    const auto off = offSmoothPath(path);
    // 100 to 380 units a second and up to a 60th of a second behind
    CHECK(mostOf(off) > 0.5);
    CHECK(mostOf(off) < 6.4);
}

TEST_CASE("Measures: a path without time gives nothing", "[physics]")
{
    const std::vector<PathPoint> still(20);
    CHECK(offSmoothPath(still).empty());
    CHECK(offSmoothPath({}).empty());
}

TEST_CASE("Measures: a stretch of updates", "[physics]")
{
    // the game's own way at 90 frames a second: two steps in three frames
    std::vector<UpdateRecord> updates;
    double gathered = 0.0;
    for (int i = 0; i < 90; ++i) {
        gathered += 1.0 / 90.0;
        const std::uint32_t steps = gathered >= 1.0 / 60.0 ? 1 : 0;
        gathered -= steps / 60.0;
        updates.push_back({ .steps = steps,
            .step = 1.0F / 60.0F,
            .frame = 1.0F / 90.0F,
            .leftOver = static_cast<float>(gathered),
            .microseconds = 100.0F,
            .activeBodies = 10,
            .jointGap = 5.0F,
            .pileSpeed = i < 45 ? 900.0F : 10.0F });
    }
    const auto report = reportOf(updates);
    CHECK(report.updates == 90);
    CHECK(report.updatesByStepCount.at(0) == Approx(30).margin(1));
    CHECK(report.updatesByStepCount.at(1) == Approx(60).margin(1));
    CHECK(report.step.average == Approx(16.6667));
    CHECK(report.cost.average == Approx(100.0));
    CHECK(report.lostTime == Approx(0.0).margin(1.0E-5));
    CHECK(report.pileAtRestAfter == Approx(0.5).margin(0.001));

    // a step longer than the time it stands for
    for (auto& update : updates) {
        update.step *= 1.1F;
    }
    CHECK(reportOf(updates).lostTime < -0.05);
}

TEST_CASE("Measures: a pile that still moves at the end is not at rest", "[physics]")
{
    std::vector<UpdateRecord> updates(10, { .steps = 1, .step = 0.01F, .frame = 0.01F, .pileSpeed = 80.0F });
    CHECK(reportOf(updates).pileAtRestAfter < 0.0);
    for (auto& update : updates) {
        update.pileSpeed = 0.0F;
    }
    CHECK(reportOf(updates).pileAtRestAfter < 0.0);
    CHECK(reportOf({}).updates == 0);
}

TEST_CASE("Updates: the pile sleeps from the first update after which none of it is awake")
{
    std::vector<UpdateRecord> updates(10, { .steps = 1, .step = 0.01F, .frame = 0.01F });
    // asleep, woken again, asleep for good after the sixth
    for (const std::size_t awake : { 0, 1, 2, 5 }) {
        updates[awake].pileAwake = 3;
    }
    updates[4].fastest = 7.5F;
    const auto report = reportOf(updates);
    CHECK(report.pileAsleepAfter == Approx(0.06).margin(0.0001));
    CHECK(report.fastest == Approx(7.5));

    updates.back().pileAwake = 1;
    CHECK(reportOf(updates).pileAsleepAfter < 0.0);
}
