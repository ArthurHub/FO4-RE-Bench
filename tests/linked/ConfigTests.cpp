#include <catch2/catch_test_macros.hpp>

#include "Config.h"

// The bench's config as it ships: data/config/REBenchFO4.toml, embedded in this executable as in the mod's DLL.

TEST_CASE("Config: the shipped config loads")
{
    re_bench::Config config;

    // the embedded default alone, with no file in the user's Documents read or written
    REQUIRE_NOTHROW(config.loadEmbeddedDefaultOnly());
}
