#pragma once

#include <nlohmann/json.hpp>

#include <optional>
#include <set>
#include <string>
#include <string_view>

#include "core/probe/Runner.h"

namespace re_bench::probe
{
    std::optional<std::string> unmetNeed(std::string_view need);

    /**
     * The probes in the game: the devbench actions list, run and results, the runner's step each frame, the needs as
     * the game has them, the crash trail in the log, and each probe's outcome merged into the repo's results/ file of
     * the runtime as soon as the probe ends.
     */
    class ProbeTool
    {
    public:
        ProbeTool();

        void addActions();
        void installAtLoad();
        void onFrameUpdate();

    private:
        nlohmann::json startPlan(const nlohmann::json& args);
        void logPlayer(const ProbeResult& result);
        void logLeftActors(const ProbeResult& result);
        void logDeath();
        void onProbeFinished(const Run& run, const ProbeResult& result);
        void onRunFinished(const Run& run);

        Runner _runner;
        // the run being recorded: its id, the results file as merged so far, how many of its probes are in it
        std::uint32_t _recordedRun = 0;
        nlohmann::json _merged;
        std::uint32_t _recorded = 0;
        // the results file the latest run is written to, or why its last write failed
        std::string _resultsFile;
        std::string _resultsError;
        // what the player carried when the last probe ended
        float _carriedWeight = 0.0F;
        // the actors made at run time that were there when the last probe ended
        std::set<std::uint32_t> _madeActors;
        // whether his death is in the log already
        bool _isDead = false;
    };
}
