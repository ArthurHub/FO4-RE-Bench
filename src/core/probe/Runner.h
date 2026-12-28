#pragma once

// Plain std: runs probes one step a frame, and keeps their results.

#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/probe/Plan.h"
#include "core/probe/Probe.h"

namespace re_bench::probe
{
    enum class Status : std::uint8_t
    {
        Pending,
        Running,
        Passed,
        Failed,
        Skipped,
        Timeout,
    };

    std::string_view toString(Status status);

    /**
     * One probe's outcome in a run.
     */
    struct ProbeResult
    {
        std::string slice;
        std::string name;
        Safety safety = Safety::Safe;
        Status status = Status::Pending;
        std::string message;
        // the steps that ran, and the frames from the first step to the last
        std::uint32_t steps = 0;
        std::uint32_t frames = 0;
        std::vector<std::pair<std::string, std::string>> notes;
        // the plan's section it ran in, empty in a run without one; and whether it only set the scene up
        std::string section;
        bool setUp = false;
    };

    /**
     * One run: its probes in the order they run, whether it is done, and whether the scene needs setting up again
     * because a Mutating or Crashy probe ran.
     */
    struct Run
    {
        std::uint32_t id = 0;
        std::vector<ProbeResult> probes;
        bool done = false;
        bool setUpAgain = false;
    };

    /**
     * A run in short: one outcome for each probe, however often the plan ran it.
     */
    struct RunSummary
    {
        // the probes by outcome, set-up steps left out
        std::map<Status, std::size_t> counts;
        // the probes that ran and didn't pass, and the set-up steps that didn't
        std::vector<ProbeResult> notPassed;
        // the probes that took no step, by the reason
        std::map<std::string, std::vector<std::string>> notRun;
        // the one running, null when the run is done
        const ProbeResult* current = nullptr;
    };

    [[nodiscard]] ProbeResult outcomeInRun(const Run& run, const ProbeResult& last);
    [[nodiscard]] RunSummary summarize(const Run& run);

    /**
     * What the runner needs from the game: whether a need holds (nullopt when it does, else why not), the crash trail
     * (a line written and flushed before each step), the end of each probe (its outcome set, the run not yet done, even
     * for its last probe), and the end of a run.
     */
    struct RunnerHooks
    {
        std::function<std::optional<std::string>(std::string_view need)> unmetNeed;
        std::function<void(const std::string& line)> trail;
        std::function<void(const Run& run, const ProbeResult& result)> probeFinished;
        std::function<void(const Run& run)> finished;
    };

    /**
     * Runs one run at a time: start() queues its probes and returns at once, and each update(), one a frame on the game
     * thread, runs one step of the current probe. A probe whose needs don't hold is skipped without a step, and so is the
     * rest of a plan's section after a set-up step that didn't pass.
     */
    class Runner
    {
    public:
        explicit Runner(RunnerHooks hooks)
            : _hooks(std::move(hooks))
        {}

        std::expected<std::uint32_t, std::string> start(const std::vector<const Probe*>& probes);
        std::expected<std::uint32_t, std::string> startPlan(std::vector<PlanStep> steps);
        void update();

        [[nodiscard]] bool running() const
        {
            return _active != nullptr;
        }

        [[nodiscard]] const Run* find(std::uint32_t id) const;
        [[nodiscard]] const Run* latest() const;

        // runs kept for the results action; older ones are dropped
        static constexpr std::size_t KEPT_RUNS = 16;

    private:
        [[nodiscard]] std::optional<std::string> whyNotNow(const PlanStep& step) const;
        void finishProbe(ProbeResult& result, Status status, std::string message);

        RunnerHooks _hooks;
        std::deque<Run> _runs;
        std::uint32_t _nextId = 1;

        // the run going on, its steps, which one runs, and its context
        Run* _active = nullptr;
        std::vector<PlanStep> _steps;
        std::size_t _current = 0;
        std::unique_ptr<Context> _context;
        // the set-up step that didn't pass, null when all did; the rest of its section is skipped
        const ProbeResult* _failedSetUp = nullptr;
    };
}
