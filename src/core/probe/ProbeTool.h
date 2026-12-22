#pragma once

#include "core/probe/Runner.h"

namespace re_bench::probe
{
    /**
     * The probes in the game: the devbench actions list, run and results, the runner's step each frame, the needs as
     * the game has them, the crash trail in the log, and each finished run merged into the repo's results/ file of the
     * runtime.
     */
    class ProbeTool
    {
    public:
        ProbeTool();

        void addActions();
        void installAtLoad();
        void onFrameUpdate();

    private:
        void onRunFinished(const Run& run);

        Runner _runner;
        // the results file the last finished run was written to, or why it was not
        std::string _resultsFile;
        std::string _resultsError;
    };
}
