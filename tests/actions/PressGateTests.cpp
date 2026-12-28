#include <catch2/catch_test_macros.hpp>

#include "core/actions/PressGate.h"

using namespace re_bench::actions;

TEST_CASE("a press goes through or stays out as a whole")
{
    PressGate gate;
    SECTION("blocked in the middle: the game still sees the release")
    {
        CHECK(gate.passes(1, PressPhase::Down, false));
        CHECK(gate.passes(1, PressPhase::Held, true));
        CHECK(gate.passes(1, PressPhase::Up, true));
        CHECK_FALSE(gate.passes(1, PressPhase::Down, true));
    }
    SECTION("allowed in the middle: the game doesn't see the rest")
    {
        CHECK_FALSE(gate.passes(1, PressPhase::Down, true));
        CHECK_FALSE(gate.passes(1, PressPhase::Held, false));
        CHECK_FALSE(gate.passes(1, PressPhase::Up, false));
        CHECK(gate.passes(1, PressPhase::Down, false));
    }
}

TEST_CASE("the same event asked twice gets the same answer")
{
    PressGate gate;
    CHECK_FALSE(gate.passes(1, PressPhase::Down, true));
    CHECK_FALSE(gate.passes(1, PressPhase::Down, true));
    CHECK_FALSE(gate.passes(1, PressPhase::Up, true));
    CHECK_FALSE(gate.passes(1, PressPhase::Up, true));
}

TEST_CASE("a press the gate never saw begin is the game's")
{
    PressGate gate;
    CHECK(gate.passes(7, PressPhase::Held, true));
    CHECK(gate.passes(7, PressPhase::Up, true));
}

TEST_CASE("buttons don't get in each other's way")
{
    PressGate gate;
    CHECK(gate.passes(1, PressPhase::Down, false));
    CHECK_FALSE(gate.passes(2, PressPhase::Down, true));
    CHECK(gate.passes(1, PressPhase::Up, true));
    CHECK_FALSE(gate.passes(2, PressPhase::Up, false));
}

TEST_CASE("a stick is refused while it is pushed, and may always come to rest")
{
    PressGate gate;
    CHECK_FALSE(gate.passes(3, PressPhase::Other, true));
    CHECK(gate.passes(3, PressPhase::Rest, true));
    CHECK(gate.passes(3, PressPhase::Other, false));
}
