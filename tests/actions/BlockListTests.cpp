#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "core/actions/BlockList.h"

using namespace re_bench::actions;

TEST_CASE("an action is blocked while one owner blocks it")
{
    BlockList blocks;
    CHECK_FALSE(blocks.isBlocked(Action::Jump));
    CHECK(blocks.block("a", Action::Jump));
    CHECK_FALSE(blocks.block("b", Action::Jump));
    CHECK(blocks.ownersOf(Action::Jump) == std::vector<std::string>{ "a", "b" });

    CHECK_FALSE(blocks.allow("a", Action::Jump));
    CHECK(blocks.isBlocked(Action::Jump));
    CHECK(blocks.allow("b", Action::Jump));
    CHECK_FALSE(blocks.isBlocked(Action::Jump));
}

TEST_CASE("an owner can't take away what isn't his")
{
    BlockList blocks;
    blocks.block("a", Action::Vats);
    CHECK_FALSE(blocks.allow("b", Action::Vats));
    CHECK_FALSE(blocks.allow("a", Action::Pause));
    CHECK(blocks.isBlocked(Action::Vats));
}

TEST_CASE("all of an owner's blocks go at once, the others' stay")
{
    BlockList blocks;
    blocks.block("a", Action::Jump);
    blocks.block("a", Action::Screenshot);
    blocks.block("b", Action::Screenshot);
    blocks.allowAll("a");
    CHECK_FALSE(blocks.isBlocked(Action::Jump));
    CHECK(blocks.isBlocked(Action::Screenshot));
    blocks.allowAll("nobody");
    CHECK(blocks.ownersOf(Action::Screenshot) == std::vector<std::string>{ "b" });
}
