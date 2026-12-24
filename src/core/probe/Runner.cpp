// Plain std: see Runner.h.

#include "core/probe/Runner.h"

#include <exception>
#include <format>

namespace re_bench::probe
{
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
     * Starts a run of the probes in the order given and returns its id; its first step runs on the next update(). Fails
     * while another run goes on, as one probe at a time keeps the crash trail naming one culprit.
     */
    std::expected<std::uint32_t, std::string> Runner::start(const std::vector<const Probe*>& probes)
    {
        if (_active) {
            return std::unexpected(std::format("run {} is still going: read its results first", _active->id));
        }
        if (probes.empty()) {
            return std::unexpected("no probes to run");
        }

        Run run{ .id = _nextId++ };
        for (const auto* probe : probes) {
            run.probes.push_back({ .slice = probe->slice, .name = probe->name, .safety = probe->safety });
        }
        _runs.push_back(std::move(run));
        while (_runs.size() > KEPT_RUNS) {
            _runs.pop_front();
        }
        _active = &_runs.back();
        _probes = probes;
        _current = 0;
        _context.reset();
        return _active->id;
    }

    /**
     * One frame: skips the probes whose needs don't hold, then runs one step of the current probe. The trail line goes
     * out before the step, so after a crash it names the probe and step that crashed.
     */
    void Runner::update()
    {
        while (_active && _current < _probes.size()) {
            const auto& probe = *_probes[_current];
            auto& result = _active->probes[_current];

            if (!_context) {
                std::optional<std::string> unmet;
                for (const auto& need : probe.options.needs) {
                    if (auto why = _hooks.unmetNeed ? _hooks.unmetNeed(need) : std::optional<std::string>{}) {
                        unmet = std::format("skipped: {}: {}", need, *why);
                        break;
                    }
                }
                if (unmet) {
                    finishProbe(result, Status::Skipped, std::move(*unmet));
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
        if (_hooks.probeFinished) {
            _hooks.probeFinished(*_active, result);
        }
        if (++_current < _probes.size()) {
            return;
        }
        _active->done = true;
        const auto* finished = _active;
        _active = nullptr;
        _probes.clear();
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
