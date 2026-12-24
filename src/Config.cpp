#include "Config.h"

#include "core/config/ConfigReaders.h"

namespace re_bench
{
    /**
     * Reads [Main]'s aLoadTimeProbes; the framework reads [Debug] itself. Plugin load reads the list once, so a change
     * takes effect at the next game start.
     */
    void Config::loadConfigInternal(const toml::table& config)
    {
        _loadTimeProbes = f4cf::config::ConfigReaders::getStringListValue(config, "Main", "aLoadTimeProbes", {});
    }
}
