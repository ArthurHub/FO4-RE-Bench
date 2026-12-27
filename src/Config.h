#pragma once

#include "Resources.h"
#include "core/config/ConfigBase.h"
#include "core/physics/PhysicsSettings.h"

namespace re_bench
{
    /**
     * The bench's config: data/config/REBenchFO4.toml, one file for both games, embedded as the default and reloaded live
     * from the user's copy: [Main] has the load-time probe list, [Physics] the physics prototype's
     * switches, [Debug] the framework's keys.
     */
    class Config : public ConfigBase
    {
    public:
        Config()
            : ConfigBase(Version::PROJECT, IDR_CONFIG)
        {}

        // aLoadTimeProbes: the probes whose load-time code runs this session (probe IDs; "*" = every one not opt-in)
        [[nodiscard]] const std::vector<std::string>& loadTimeProbes() const
        {
            return _loadTimeProbes;
        }

        // [Physics]: what the physics prototype changes
        [[nodiscard]] const physics::Settings& physics() const
        {
            return _physics;
        }

    protected:
        virtual void loadConfigInternal(const toml::table& config) override;

    private:
        std::vector<std::string> _loadTimeProbes;
        physics::Settings _physics;
    };

    inline Config g_config;
}
