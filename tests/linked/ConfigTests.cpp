#include <catch2/catch_test_macros.hpp>

#include "Config.h"

// The bench's config as it ships: data/config/REBenchFO4.toml, embedded in this executable as in the mod's DLL.

TEST_CASE("Config: the shipped config loads")
{
    re_bench::Config config;

    // the embedded default alone, with no file in the user's Documents read or written
    REQUIRE_NOTHROW(config.loadEmbeddedDefaultOnly());

    // the physics prototype changes nothing as it ships
    CHECK(config.physics().steps == re_bench::physics::StepMode::Game);
    CHECK_FALSE(config.physics().solver);
    CHECK_FALSE(config.physics().timedSleep);
    CHECK_FALSE(config.physics().changesBodies());
    CHECK(config.physics().iterations == 8);
}
