#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/actions/HeldPress.h"

using namespace re_bench::actions;
using Catch::Approx;

TEST_CASE("a press goes down, is held and let go of")
{
    HeldPress press;
    const auto down = press.next(10.0);
    REQUIRE(down);
    CHECK(down->value == Approx(1.0));
    CHECK(down->heldSeconds == Approx(0.0));

    const auto held = press.next(10.1);
    REQUIRE(held);
    CHECK(held->value == Approx(1.0));
    CHECK(held->heldSeconds == Approx(0.1).margin(1e-4));

    press.letGo();
    const auto up = press.next(10.2);
    REQUIRE(up);
    CHECK(up->value == Approx(0.0));
    CHECK(up->heldSeconds == Approx(0.2).margin(1e-4));
    CHECK(press.isOver());
    CHECK_FALSE(press.next(10.3));
}

TEST_CASE("a press with a length ends by itself")
{
    HeldPress press(0.15);
    CHECK(press.next(0.0)->value == Approx(1.0));
    CHECK(press.next(0.1)->value == Approx(1.0));
    CHECK(press.next(0.2)->value == Approx(0.0));
    CHECK(press.isOver());
}

TEST_CASE("one let go of before it began is still a whole press")
{
    HeldPress press;
    press.letGo();
    CHECK(press.next(0.0)->value == Approx(1.0));
    CHECK(press.next(0.01)->value == Approx(0.0));
}

TEST_CASE("a press doesn't go on after the game took the input away")
{
    HeldPress press;
    CHECK(press.next(0.0)->value == Approx(1.0));
    CHECK(press.next(5.0)->value == Approx(0.0));
    CHECK(press.isOver());
}
