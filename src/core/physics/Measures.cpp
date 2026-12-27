#include "core/physics/Measures.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <optional>
#include <utility>

namespace
{
    using re_bench::physics::PathPoint;

    /**
     * Where a parabola through `around`, by least squares, is at time `at`: nothing when their times don't tell one.
     */
    std::optional<std::array<double, 3>> smoothPlace(const std::span<const PathPoint> around, const double at)
    {
        // the normal equations of a + b t + c t^2, with t in units of the stretch's length
        const double unit = around.back().time - around.front().time;
        if (unit <= 0.0) {
            return std::nullopt;
        }
        std::array<std::array<double, 6>, 3> rows{};
        for (const auto& point : around) {
            const double t = (point.time - at) / unit;
            const std::array<double, 3> powers{ 1.0, t, t * t };
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t column = 0; column < 3; ++column) {
                    rows[row][column] += powers[row] * powers[column];
                    rows[row][3 + column] += powers[row] * point.place[column];
                }
            }
        }
        for (std::size_t pivot = 0; pivot < 3; ++pivot) {
            std::size_t best = pivot;
            for (std::size_t row = pivot + 1; row < 3; ++row) {
                best = std::abs(rows[row][pivot]) > std::abs(rows[best][pivot]) ? row : best;
            }
            std::swap(rows[pivot], rows[best]);
            if (std::abs(rows[pivot][pivot]) < 1.0E-9) {
                return std::nullopt;
            }
            for (std::size_t row = 0; row < 3; ++row) {
                if (row == pivot) {
                    continue;
                }
                const double factor = rows[row][pivot] / rows[pivot][pivot];
                for (std::size_t column = pivot; column < 6; ++column) {
                    rows[row][column] -= factor * rows[pivot][column];
                }
            }
        }
        // at t = 0 only the constant is left
        return std::array{ rows[0][3] / rows[0][0], rows[0][4] / rows[0][0], rows[0][5] / rows[0][0] };
    }
}

namespace re_bench::physics
{
    /**
     * The average, the extremes and the 99th percentile (the value that 99 of 100 don't exceed).
     */
    Summary summarize(std::vector<double> values)
    {
        if (values.empty()) {
            return {};
        }
        std::ranges::sort(values);
        const auto rank = static_cast<std::size_t>(std::ceil(0.99 * static_cast<double>(values.size())));
        return { .count = values.size(),
            .average = std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size()),
            .least = values.front(),
            .most = values.back(),
            .percentile99 = values[(std::max)(rank, std::size_t{ 1 }) - 1] };
    }

    /**
     * What a stretch of updates says. The pile is at rest from the first update after which nothing of it moves faster than
     * 50 mm/s any more, and asleep from the first one after which none of it is awake any more.
     */
    UpdateReport reportOf(const std::span<const UpdateRecord> updates)
    {
        constexpr float AT_REST = 50.0F;
        UpdateReport report;
        report.updates = updates.size();
        if (updates.empty()) {
            return report;
        }
        std::vector<double> steps;
        std::vector<double> costs;
        std::vector<double> bodies;
        std::vector<double> gaps;
        bool hasPile = false;
        bool wasAwake = false;
        double restsAt = 0.0;
        double sleepsAt = 0.0;
        for (const auto& update : updates) {
            ++report.updatesByStepCount[update.steps];
            if (update.steps > 0) {
                steps.push_back(update.step * 1000.0);
            }
            costs.push_back(update.microseconds);
            bodies.push_back(update.activeBodies);
            gaps.push_back(update.jointGap);
            report.frameTime += update.frame;
            report.steppedTime += static_cast<double>(update.step) * update.steps;
            hasPile = hasPile || update.pileSpeed > 0.0F;
            if (update.pileSpeed > AT_REST) {
                restsAt = report.frameTime;
            }
            if (update.pileAwake > 0) {
                wasAwake = true;
                sleepsAt = report.frameTime;
            }
            report.fastest = (std::max)(report.fastest, static_cast<double>(update.fastest));
        }
        // what the first update started with isn't in the stretch: take the time from after it
        const auto& first = updates.front();
        report.last = updates.back();
        report.lostTime = (report.frameTime - first.frame) - (report.steppedTime - static_cast<double>(first.step) * first.steps) -
                          (static_cast<double>(updates.back().leftOver) - first.leftOver);
        report.step = summarize(std::move(steps));
        report.cost = summarize(std::move(costs));
        report.activeBodies = summarize(std::move(bodies));
        report.jointGap = summarize(std::move(gaps));
        if (hasPile && updates.back().pileSpeed <= AT_REST) {
            report.pileAtRestAfter = restsAt;
        }
        if (wasAwake && updates.back().pileAwake == 0) {
            report.pileAsleepAfter = sleepsAt;
        }
        return report;
    }

    /**
     * How far each point of a path is from the smooth one through the three before and the three after it. A body that flies,
     * swings or is carried gives next to nothing; one that is shown ahead or behind by a part of a step gives that part.
     * A hit gives a few large ones, which the average hardly shows.
     */
    std::vector<double> offSmoothPath(const std::span<const PathPoint> path)
    {
        constexpr std::size_t SIDE = 3;
        std::vector<double> off;
        for (std::size_t i = SIDE; i + SIDE < path.size(); ++i) {
            std::array<PathPoint, 2 * SIDE> around{};
            for (std::size_t k = 0; k < SIDE; ++k) {
                around[k] = path[i - SIDE + k];
                around[SIDE + k] = path[i + 1 + k];
            }
            if (const auto smooth = smoothPlace(around, path[i].time)) {
                double sum = 0.0;
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    const double difference = path[i].place[axis] - (*smooth)[axis];
                    sum += difference * difference;
                }
                off.push_back(std::sqrt(sum));
            }
        }
        return off;
    }
}
