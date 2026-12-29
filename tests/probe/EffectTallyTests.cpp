#include <catch2/catch_test_macros.hpp>

#include "core/probe/EffectTally.h"

using namespace re_bench::probe;

TEST_CASE("a function that changed nothing isn't judged by it", "[effect]")
{
    EffectTally tally(Needs::Change);
    CHECK(tally.state() == EffectState::NotSeen);
    tally.became("count", 3, 3, 3);
    CHECK(tally.state() == EffectState::NotJudged);
    CHECK(tally.text().starts_with("0 "));
    tally.became("count", 3, 4, 4);
    CHECK(tally.state() == EffectState::Judged);
    CHECK(tally.text() == "2 ok, 1 changes");
}

TEST_CASE("one wrong call is enough, and the first is told", "[effect]")
{
    EffectTally tally(Needs::Change);
    tally.became("count", 3, 4, 4);
    tally.became("count", 4, 4, 5);
    tally.became("count", 9, 9, 8);
    CHECK(tally.state() == EffectState::Wrong);
    CHECK(tally.text() == "WRONG 2 of 3, first: count went from 4 to 4, not to 5");
}

TEST_CASE("a question needs both answers", "[effect]")
{
    EffectTally tally(Needs::BothAnswers);
    tally.answered(true, true);
    CHECK(tally.state() == EffectState::NotJudged);
    tally.answered(false, false);
    CHECK(tally.state() == EffectState::Judged);
    tally.answered(true, false, "for this one");
    CHECK(tally.state() == EffectState::Wrong);
}

TEST_CASE("floats are the same within what a float can hold", "[effect]")
{
    EffectTally tally(Needs::Change);
    tally.became("far", 1.0F, 353840.03F, 353840.0F);
    CHECK(tally.state() == EffectState::Judged);
    tally.became("far", 1.0F, 1.01F, 1.0F);
    CHECK(tally.state() == EffectState::Wrong);
}

TEST_CASE("a binding that has all it needs is left alone after enough calls", "[effect]")
{
    EffectTally tally(Needs::BothAnswers);
    for (std::uint32_t i = 0; i < EffectTally::ENOUGH; ++i) {
        tally.answered(true, true);
    }
    CHECK(tally.wantsMore());
    tally.answered(false, false);
    CHECK_FALSE(tally.wantsMore());
}

TEST_CASE("nested calls come back last first", "[effect]")
{
    OpenCalls<int> open;
    const int one = 0;
    const int other = 0;
    open.push(&one, 1);
    open.push(&other, 2);
    open.push(&one, 3);
    CHECK(open.pop(&one) == 3);
    CHECK(open.pop(&other) == 2);
    CHECK(open.pop(&other) == std::nullopt);
    open.push(&other, 4);
    CHECK(open.pop(&one) == 1);
    CHECK(open.size() == 0);
}
