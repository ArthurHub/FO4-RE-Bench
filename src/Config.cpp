#include "Config.h"

namespace re_bench
{
    /**
     * Reads the bench's own values from [Main]; there are none yet, and the framework reads [Debug] itself.
     */
    void Config::loadConfigInternal(const toml::table&)
    {}
}
