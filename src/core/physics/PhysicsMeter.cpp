#include "core/physics/PhysicsMeter.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace
{
    using re_bench::physics::PathPoint;
    using re_bench::physics::Summary;

    // millimeters in a game unit
    constexpr double MILLIMETERS = 1000.0 / RE::HK_TO_BS_SCALE;

    double secondsNow()
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }
}

namespace re_bench::physics
{
    /**
     * Begins a stretch of `frames` frames in which the physics runs; an earlier one is dropped.
     */
    void PhysicsMeter::start(const std::uint32_t frames, std::vector<Followed> followed)
    {
        const std::scoped_lock lock{ _lock };
        _wanted = frames;
        _stopped = 0;
        _running = frames > 0;
        _updates.clear();
        _updates.reserve(frames + 1);
        _frames.clear();
        _frames.reserve(frames);
        _followed = std::move(followed);
        _places.assign(_followed.size(), {});
    }

    void PhysicsMeter::stop()
    {
        const std::scoped_lock lock{ _lock };
        _running = false;
        _followed.clear();
    }

    /**
     * Keeps an update; for the thread that ran it.
     */
    void PhysicsMeter::onUpdate(const UpdateRecord& record)
    {
        const std::scoped_lock lock{ _lock };
        if (_running) {
            _updates.push_back(record);
        }
    }

    /**
     * Keeps where the followed nodes are at the start of a frame, which is where the last one showed them. A frame without an
     * update since the one before isn't part of the stretch. Lets the nodes go with the last frame.
     */
    void PhysicsMeter::onFrame()
    {
        const std::scoped_lock lock{ _lock };
        if (!_running) {
            return;
        }
        if (_updates.size() == (_frames.empty() ? 0 : _frames.back().updates)) {
            ++_stopped;
            return;
        }
        _frames.push_back({ .realTime = secondsNow(), .updates = _updates.size() });
        for (std::size_t i = 0; i < _followed.size(); ++i) {
            _places[i].push_back(_followed[i].actor ? _followed[i].actor->data.location : _followed[i].node->world.translate);
        }
        if (_frames.size() >= _wanted) {
            _running = false;
            for (auto& followed : _followed) {
                followed.node.reset();
                followed.actor.reset();
            }
        }
    }

    bool PhysicsMeter::isRunning() const
    {
        const std::scoped_lock lock{ _lock };
        return _running;
    }

    /**
     * What the stretch says so far. Whether the nodes the frame showed belong to its last update or to the one before
     * depends on when the engine writes them, so the way by the game's time is worked out for the update a frame ends with
     * and its two neighbours, and the smoothest of the three counts. The ways leave the first frames out: they still show
     * things where they were before the scene put them at their start.
     */
    MeterReport PhysicsMeter::report() const
    {
        constexpr std::size_t FIRST_SHOWN = 4;
        const std::scoped_lock lock{ _lock };
        MeterReport report;
        report.frames = _frames.size();
        report.framesStopped = _stopped;
        report.seconds = _frames.empty() ? 0.0 : _frames.back().realTime - _frames.front().realTime;
        report.updates = reportOf(_updates);

        std::vector<double> timeAfter{ 0.0 }; // of the game, after so many updates
        for (const auto& update : _updates) {
            timeAfter.push_back(timeAfter.back() + update.frame);
        }
        for (std::size_t i = 0; i < _followed.size(); ++i) {
            WayReport way{ .name = _followed[i].name };
            const auto summaryBy = [&](const auto& timeOf) {
                std::vector<PathPoint> path;
                for (std::size_t frame = FIRST_SHOWN; frame < _places[i].size(); ++frame) {
                    const auto& place = _places[i][frame];
                    path.push_back({ .time = timeOf(frame), .place = { place.x * MILLIMETERS, place.y * MILLIMETERS, place.z * MILLIMETERS } });
                }
                return summarize(offSmoothPath(path));
            };
            way.byFrame = summaryBy([](const std::size_t frame) {
                return static_cast<double>(frame);
            });
            for (const int shift : { 0, -1, 1 }) {
                const auto summary = summaryBy([&](const std::size_t frame) {
                    const auto update = static_cast<std::ptrdiff_t>(_frames[frame].updates) + shift;
                    return timeAfter[static_cast<std::size_t>(std::clamp(update, std::ptrdiff_t{ 0 }, static_cast<std::ptrdiff_t>(timeAfter.size()) - 1))];
                });
                if (shift == 0 || (summary.count > 0 && summary.average < way.byGameTime.average)) {
                    way.byGameTime = summary;
                }
            }
            for (std::size_t frame = FIRST_SHOWN + 1; frame < _places[i].size(); ++frame) {
                way.moved += (_places[i][frame] - _places[i][frame - 1]).Length() * MILLIMETERS;
            }
            if (_places[i].size() > FIRST_SHOWN) {
                const auto& first = _places[i][FIRST_SHOWN];
                const auto& last = _places[i].back();
                float lowest = first.z;
                for (std::size_t frame = FIRST_SHOWN; frame < _places[i].size(); ++frame) {
                    const auto& place = _places[i][frame];
                    lowest = (std::min)(lowest, place.z);
                    way.rose = (std::max)(way.rose, (place.z - lowest) * MILLIMETERS);
                }
                way.fell = (first.z - last.z) * MILLIMETERS;
                way.across = std::hypot(last.x - first.x, last.y - first.y) * MILLIMETERS;
            }
            report.ways.push_back(std::move(way));
        }
        return report;
    }
}
