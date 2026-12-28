// Plain std: see Runner.h.

#include "core/probe/Runner.h"

#include <algorithm>
#include <exception>
#include <format>
#include <utility>

namespace re_bench::probe
{
    namespace
    {
        bool hasEnded(const ProbeResult& result)
        {
            return result.status != Status::Pending && result.status != Status::Running;
        }

        /**
         * The one outcome of a probe that a run took twice: the later one, but a skip doesn't replace a verdict or a run.
         * Two passes keep the notes of both, since each saw what its scene had; a note of both is the later one's.
         */
        ProbeResult combined(const ProbeResult& earlier, const ProbeResult& later)
        {
            if (later.status == Status::Skipped && (earlier.status != Status::Skipped || earlier.steps > later.steps)) {
                return earlier;
            }
            auto result = later;
            if (earlier.status == Status::Passed && later.status == Status::Passed) {
                result.notes = earlier.notes;
                for (const auto& [key, value] : later.notes) {
                    const auto same = std::ranges::find(result.notes, key, &std::pair<std::string, std::string>::first);
                    if (same != result.notes.end()) {
                        same->second = value;
                    } else {
                        result.notes.emplace_back(key, value);
                    }
                }
            }
            return result;
        }
    }

    std::string_view toString(const Status status)
    {
        switch (status) {
        case Status::Pending:
            return "pending";
        case Status::Running:
            return "running";
        case Status::Passed:
            return "passed";
        case Status::Failed:
            return "failed";
        case Status::Skipped:
            return "skipped";
        case Status::Timeout:
            return "timeout";
        }
        return "?";
    }

    /**
     * What a run says of a probe that it took more than once, up to and with `last`, which is one of the run's results.
     */
    ProbeResult outcomeInRun(const Run& run, const ProbeResult& last)
    {
        std::optional<ProbeResult> outcome;
        for (const auto& result : run.probes) {
            if (result.name == last.name && result.slice == last.slice && hasEnded(result)) {
                outcome = outcome ? combined(*outcome, result) : result;
            }
            if (&result == &last) {
                break;
            }
        }
        return outcome.value_or(last);
    }

    /**
     * Counts a run's probes by their one outcome and lists what a reader has to look at. A probe that waits for its second
     * turn has the outcome of the first.
     */
    RunSummary summarize(const Run& run)
    {
        RunSummary summary;
        std::vector<ProbeResult> outcomes;
        std::map<std::string, std::size_t> places;
        for (const auto& result : run.probes) {
            if (result.status == Status::Running) {
                summary.current = &result;
            }
            if (result.setUp) {
                if (hasEnded(result) && result.status != Status::Passed) {
                    summary.notPassed.push_back(result);
                }
                continue;
            }
            const auto [place, isNew] = places.try_emplace(result.slice + "/" + result.name, outcomes.size());
            if (isNew) {
                outcomes.push_back(result);
            } else if (hasEnded(result)) {
                outcomes[place->second] = combined(outcomes[place->second], result);
            }
        }
        for (auto& outcome : outcomes) {
            ++summary.counts[outcome.status];
            if (!hasEnded(outcome) || outcome.status == Status::Passed) {
                continue;
            }
            if (outcome.steps == 0) {
                summary.notRun[outcome.message].push_back(outcome.slice + "/" + outcome.name);
            } else {
                summary.notPassed.push_back(std::move(outcome));
            }
        }
        return summary;
    }

    /**
     * Starts a run of the probes in the order given and returns its id, as startPlan() does.
     */
    std::expected<std::uint32_t, std::string> Runner::start(const std::vector<const Probe*>& probes)
    {
        std::vector<PlanStep> steps;
        for (const auto* probe : probes) {
            steps.push_back({ .probe = probe });
        }
        return startPlan(std::move(steps));
    }

    /**
     * Starts a run of a plan's steps in their order and returns its id; its first step runs on the next update(). Fails
     * while another run goes on, as one probe at a time keeps the crash trail naming one culprit.
     */
    std::expected<std::uint32_t, std::string> Runner::startPlan(std::vector<PlanStep> steps)
    {
        if (_active) {
            return std::unexpected(std::format("run {} is still going: read its results first", _active->id));
        }
        if (steps.empty()) {
            return std::unexpected("no probes to run");
        }

        Run run{ .id = _nextId++ };
        for (const auto& [probe, section] : steps) {
            run.probes.push_back({ .slice = probe->slice, .name = probe->name, .safety = probe->safety, .section = section, .setUp = probe->options.setUp });
        }
        _runs.push_back(std::move(run));
        while (_runs.size() > KEPT_RUNS) {
            _runs.pop_front();
        }
        _active = &_runs.back();
        _steps = std::move(steps);
        _current = 0;
        _context.reset();
        _failedSetUp = nullptr;
        return _active->id;
    }

    /**
     * What keeps a step from running now: a set-up step of its section that didn't pass, or a need that doesn't hold;
     * nullopt when nothing does.
     */
    std::optional<std::string> Runner::whyNotNow(const PlanStep& step) const
    {
        if (_failedSetUp && _failedSetUp->section == step.section) {
            return std::format("the set-up step {}/{} didn't pass", _failedSetUp->slice, _failedSetUp->name);
        }
        for (const auto& need : step.probe->options.needs) {
            if (const auto why = _hooks.unmetNeed ? _hooks.unmetNeed(need) : std::nullopt) {
                return std::format("{}: {}", need, *why);
            }
        }
        return std::nullopt;
    }

    /**
     * One frame: skips the probes whose needs don't hold, then runs one step of the current probe. The trail line goes
     * out before the step, so after a crash it names the probe and step that crashed.
     */
    void Runner::update()
    {
        while (_active && _current < _steps.size()) {
            const auto& probe = *_steps[_current].probe;
            auto& result = _active->probes[_current];

            if (!_context) {
                if (const auto why = whyNotNow(_steps[_current])) {
                    finishProbe(result, Status::Skipped, "skipped: " + *why);
                    continue;
                }
                _context = std::make_unique<Context>(_active->id, probe.slice, probe.name);
                result.status = Status::Running;
            }

            auto& context = *_context;
            if (_hooks.trail) {
                _hooks.trail(std::format("probe {} step {}", probe.id(), context._step));
            }
            Step step;
            try {
                step = probe.run(context);
            } catch (const std::exception& e) {
                step = Step::fail(std::format("threw: {}", e.what()));
            } catch (...) {
                step = Step::fail("threw a non-standard exception");
            }
            result.steps = context._step + 1;
            result.frames = context._frame + 1;
            result.notes = context._notes;

            if (step.outcome == Step::Outcome::Next) {
                ++context._step;
                ++context._frame;
                if (context._frame >= probe.options.frameBudget) {
                    finishProbe(result, Status::Timeout, std::format("timeout: no outcome in {} frames", probe.options.frameBudget));
                }
            } else if (step.outcome == Step::Outcome::Skip) {
                finishProbe(result, Status::Skipped, "skipped: " + step.message);
            } else {
                finishProbe(result, step.outcome == Step::Outcome::Pass ? Status::Passed : Status::Failed, std::move(step.message));
            }
            return;
        }
    }

    /**
     * Ends the current probe with its outcome and moves to the next; after the last one, ends the run. The outcome goes into
     * the trail and to the probeFinished hook before the next probe starts, so a later probe's crash loses neither.
     */
    void Runner::finishProbe(ProbeResult& result, const Status status, std::string message)
    {
        result.status = status;
        result.message = std::move(message);
        if (_hooks.trail) {
            _hooks.trail(std::format("probe {}/{} {}{}{}", result.slice, result.name, toString(status), result.message.empty() ? "" : ": ", result.message));
        }
        // a probe that skipped itself ran its steps: what a Mutating one did is still there
        if (result.steps > 0 && result.safety != Safety::Safe) {
            _active->setUpAgain = true;
        }
        _context.reset();
        if (result.setUp && status != Status::Passed && (!_failedSetUp || _failedSetUp->section != result.section)) {
            _failedSetUp = &result;
        }
        if (_hooks.probeFinished) {
            _hooks.probeFinished(*_active, result);
        }
        if (++_current < _steps.size()) {
            return;
        }
        _active->done = true;
        const auto* finished = _active;
        _active = nullptr;
        _failedSetUp = nullptr;
        _steps.clear();
        if (_hooks.finished) {
            _hooks.finished(*finished);
        }
    }

    const Run* Runner::find(const std::uint32_t id) const
    {
        for (const auto& run : _runs) {
            if (run.id == id) {
                return &run;
            }
        }
        return nullptr;
    }

    const Run* Runner::latest() const
    {
        return _runs.empty() ? nullptr : &_runs.back();
    }
}
