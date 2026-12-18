#pragma once

#include "Resources.h"
#include "core/config/ConfigBase.h"

namespace re_bench
{
    /**
     * The bench's config: data/config/REBenchFO4.toml, one file for both games, embedded as the default and reloaded live
     * from the user's copy. It holds only the framework's [Debug] keys so far.
     */
    class Config : public ConfigBase
    {
    public:
        Config()
            : ConfigBase(Version::PROJECT, IDR_CONFIG)
        {}

    protected:
        virtual void loadConfigInternal(const toml::table& config) override;
    };

    inline Config g_config;
}
