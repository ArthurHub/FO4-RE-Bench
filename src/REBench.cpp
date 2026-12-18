#include "REBench.h"

#include "core/devbench/DevBench.h"

// F4SE's entry points, which hand its calls to the mod: the framework sets up logging and the config, then calls onModLoaded
F4CF_PLUGIN_EXPORTS()

namespace re_bench
{
    /**
     * F4SE load, before the game's data loads: describe the bench to its devbench tool and add its actions.
     */
    void REBench::onModLoaded(const F4SE::LoadInterface*)
    {
        // an agent picks the mod's tool by this line, so name the features someone would ask about
        devbench::setToolDescription("RE Bench: reverse-engineering probes for FO4-CommonLib on Fallout 4 VR and flat Fallout 4");
        // the config's main section is [Main], the same in both games' builds, not the mod's per-game name
        devbench::setDefaultConfigSection("Main");

        devbench::addAction({
            .name = "list",
            .description = "the registered probes",
            .handler = [](const nlohmann::json&) -> nlohmann::json {
                return { { "probes", nlohmann::json::array() } };
            },
        });
    }

    /**
     * Every frame, from the game's main loop.
     */
    void REBench::onFrameUpdate()
    {
        // noop
    }
}
