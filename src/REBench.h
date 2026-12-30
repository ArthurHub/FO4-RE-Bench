#pragma once

#include "Config.h"
#include "core/ModBase.h"
#include "core/actions/ActionsTool.h"
#include "core/physics/PhysicsTool.h"
#include "core/probe/ProbeTool.h"
#include "core/re/WatchRoom.h"

namespace re_bench
{
    /**
     * The RE bench: a never-shipped mod that hosts reverse-engineering probes and live RE helpers, driven through its
     * devbench tool. One source builds REBenchFO4VR for Fallout 4 VR and REBenchFO4 for flat Fallout 4.
     */
    class REBench : public ModBase
    {
    public:
        REBench()
            : ModBase(Version::PROJECT, Version::NAME, &g_config, { .trampolineAllocationSize = re::TRAMPOLINE_BYTES, .setupMainGameLoop = true, .modsConfigClient = false })
        {}

    protected:
        virtual void onModLoaded(const F4SE::LoadInterface* f4SE) override;

        virtual void onGameLoaded() override;

        virtual void onGameSessionLoaded() override
        {}

        virtual void onFrameUpdate() override;

    private:
        // the probe actions, the runner, and the results file
        probe::ProbeTool _probeTool;
        // the physics prototype's switches, measurements and comparison
        physics::PhysicsTool _physicsTool;
        // the framework's game actions by hand: blocks and starts what a button does, below the input
        ActionsTool _actionsTool;
    };

    // The mod's one instance: constructing it makes it ModBase::get(), which the F4SE exports call
    inline REBench g_reBench;
}
