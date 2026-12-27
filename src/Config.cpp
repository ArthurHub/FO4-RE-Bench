#include "Config.h"

#include "core/config/ConfigReaders.h"

namespace re_bench
{
    /**
     * Reads [Main]'s aLoadTimeProbes and [Physics]; the framework reads [Debug] itself. Plugin load reads the list once,
     * so a change of it takes effect at the next game start.
     */
    void Config::loadConfigInternal(const toml::table& config)
    {
        _loadTimeProbes = f4cf::config::ConfigReaders::getStringListValue(config, "Main", "aLoadTimeProbes", {});

        const auto section = config["Physics"];
        const physics::Settings defaults;
        _physics.steps = physics::stepModeOf(section["sSteps"].value_or(std::string("game")));
        _physics.solver = section["bSolver"].value_or(defaults.solver);
        _physics.iterations = section["iSolverIterations"].value_or(defaults.iterations);
        _physics.tau = section["fSolverTau"].value_or(defaults.tau);
        _physics.timedSleep = section["bTimedSleep"].value_or(defaults.timedSleep);
        _physics.stabilizeNear = section["bStabilizeNear"].value_or(defaults.stabilizeNear);
        _physics.highQualityNear = section["bHighQualityNear"].value_or(defaults.highQualityNear);
        _physics.nearRadius = section["fNearRadius"].value_or(defaults.nearRadius);
    }
}
