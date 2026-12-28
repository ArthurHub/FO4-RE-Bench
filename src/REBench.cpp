#include "REBench.h"

#include "core/devbench/DevBench.h"

// F4SE's entry points, which hand its calls to the mod: the framework sets up logging and the config, then calls onModLoaded
F4CF_PLUGIN_EXPORTS()

namespace re_bench
{
    /**
     * F4SE load, before the game's data loads: describe the bench to its devbench tool and add the probe actions.
     */
    void REBench::onModLoaded(const F4SE::LoadInterface*)
    {
        // an agent picks the mod's tool by this line, so name the features someone would ask about
        devbench::setToolDescription("RE Bench: reverse-engineering probes for FO4-CommonLib on Fallout 4 VR and flat Fallout 4 - list the probes, run them, read their results");
        // the config's main section is [Main], the same in both games' builds, not the mod's per-game name
        devbench::setDefaultConfigSection("Main");

        _probeTool.addActions();
        _probeTool.installAtLoad();
        _physicsTool.addAction();
        _actionsTool.addAction();
    }

    /**
     * The game's data is loaded, and every mod's hooks of the game's start are written.
     */
    void REBench::onGameLoaded()
    {
        _physicsTool.onGameLoaded();
    }

    /**
     * Every frame, from the game's main loop, at the main menu and during loads too: one step of the probe running, and
     * the physics prototype's part of the frame.
     */
    void REBench::onFrameUpdate()
    {
        _probeTool.onFrameUpdate();
        _physicsTool.onFrameUpdate();
        _actionsTool.onFrameUpdate();
    }
}
