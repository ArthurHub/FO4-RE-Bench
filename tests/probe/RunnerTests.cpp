#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <tuple>

#include "core/probe/Registry.h"
#include "core/probe/Runner.h"

using namespace re_bench::probe;

namespace
{
    Probe makeProbe(std::string slice, std::string name, Safety safety, StepFunction run, Options options = {})
    {
        return { std::move(slice), std::move(name), safety, std::move(options), std::move(run) };
    }

    /**
     * A runner whose needs hold unless named in `unmet`, recording the trail, each probe's end (its id, status, and
     * whether the run was done then) and the finished runs.
     */
    struct Harness
    {
        std::vector<std::string> unmet;
        std::vector<std::string> trail;
        std::vector<std::tuple<std::string, Status, bool>> probeEnds;
        std::vector<Run> finished;
        Runner runner{ {
            .unmetNeed = [this](std::string_view need) -> std::optional<std::string> {
                return std::ranges::find(unmet, need) != unmet.end() ? std::optional<std::string>("not here") : std::nullopt;
            },
            .trail =
                [this](const std::string& line) {
                    trail.push_back(line);
                },
            .probeFinished =
                [this](const Run& run, const ProbeResult& result) {
                    probeEnds.emplace_back(result.slice + "/" + result.name, result.status, run.done);
                },
            .finished =
                [this](const Run& run) {
                    finished.push_back(run);
                },
        } };
    };
}

TEST_CASE("Runner: a probe steps one a frame and passes")
{
    Harness h;
    const auto probe = makeProbe("s", "two-steps", Safety::Safe, [](Context& ctx) {
        ctx.note("step", std::to_string(ctx.step()));
        return ctx.step() == 0 ? Step::next() : Step::pass("done");
    });

    const auto id = h.runner.start({ &probe });
    REQUIRE(id.has_value());
    CHECK(h.runner.find(*id)->probes[0].status == Status::Pending);

    h.runner.update();
    CHECK(h.runner.find(*id)->probes[0].status == Status::Running);
    CHECK(h.finished.empty());

    h.runner.update();
    const auto& result = h.runner.find(*id)->probes[0];
    CHECK(result.status == Status::Passed);
    CHECK(result.message == "done");
    CHECK(result.steps == 2);
    CHECK(result.frames == 2);
    CHECK(result.notes == std::vector<std::pair<std::string, std::string>>{ { "step", "1" } });
    CHECK(h.trail == std::vector<std::string>{ "probe s/two-steps step 0", "probe s/two-steps step 1", "probe s/two-steps passed: done" });
    REQUIRE(h.finished.size() == 1);
    CHECK(h.finished[0].done);
    CHECK_FALSE(h.finished[0].setUpAgain);
    CHECK_FALSE(h.runner.running());
}

TEST_CASE("Runner: a probe whose need doesn't hold is skipped without a step")
{
    Harness h;
    h.unmet = { "world" };
    bool ran = false;
    const auto skipped = makeProbe("s",
        "needs-world",
        Safety::Safe,
        [&](Context&) {
            ran = true;
            return Step::pass();
        },
        { .needs = { "world" } });
    const auto other = makeProbe("s", "no-needs", Safety::Safe, [](Context&) {
        return Step::pass();
    });

    const auto id = h.runner.start({ &skipped, &other });
    h.runner.update();

    const auto* run = h.runner.find(*id);
    CHECK_FALSE(ran);
    CHECK(run->probes[0].status == Status::Skipped);
    CHECK(run->probes[0].message == "skipped: world: not here");
    // the skip took no frame: the next probe ran its step in the same update
    CHECK(run->probes[1].status == Status::Passed);
    CHECK(run->done);
}

TEST_CASE("Runner: a probe that skips itself ends skipped after its steps")
{
    Harness h;
    const auto probe = makeProbe("s", "not-reached", Safety::Mutating, [](Context& ctx) {
        return ctx.step() == 0 ? Step::next() : Step::skip("not reached in this session");
    });

    const auto id = h.runner.start({ &probe });
    h.runner.update();
    h.runner.update();

    const auto& result = h.runner.find(*id)->probes[0];
    CHECK(result.status == Status::Skipped);
    CHECK(result.message == "skipped: not reached in this session");
    CHECK(result.steps == 2);
    REQUIRE(h.finished.size() == 1);
    // it ran: a Mutating probe's steps still ask for the scene again
    CHECK(h.finished[0].setUpAgain);
}

TEST_CASE("Runner: a probe past its frame budget times out, and a throw fails it")
{
    Harness h;
    const auto forever = makeProbe("s",
        "forever",
        Safety::Safe,
        [](Context&) {
            return Step::next();
        },
        { .frameBudget = 3 });
    const auto throws = makeProbe("s", "throws", Safety::Safe, [](Context&) -> Step {
        throw std::runtime_error("boom");
    });

    const auto id = h.runner.start({ &forever, &throws });
    for (int i = 0; i < 4; ++i) {
        h.runner.update();
    }
    const auto* run = h.runner.find(*id);
    CHECK(run->probes[0].status == Status::Timeout);
    CHECK(run->probes[0].frames == 3);
    CHECK(run->probes[1].status == Status::Failed);
    CHECK(run->probes[1].message == "threw: boom");
    CHECK(run->done);
}

TEST_CASE("Runner: each probe's end is reported as it ends, before the next probe and the run's end")
{
    Harness h;
    h.unmet = { "world" };
    const auto first = makeProbe("s", "first", Safety::Safe, [](Context& ctx) {
        return ctx.step() == 0 ? Step::next() : Step::fail("wrong");
    });
    const auto needs = makeProbe("s",
        "needs-world",
        Safety::Safe,
        [](Context&) {
            return Step::pass();
        },
        { .needs = { "world" } });
    const auto last = makeProbe("s", "last", Safety::Safe, [](Context&) {
        return Step::pass();
    });

    const auto id = h.runner.start({ &first, &needs, &last });
    h.runner.update();
    CHECK(h.probeEnds.empty());

    using End = std::tuple<std::string, Status, bool>;
    h.runner.update();
    CHECK(h.probeEnds == std::vector<End>{ { "s/first", Status::Failed, false } });
    CHECK(h.finished.empty());

    // the need's skip and the last probe end in the same update; the run is done only after the last one's end
    h.runner.update();
    CHECK(h.probeEnds == std::vector<End>{ { "s/first", Status::Failed, false }, { "s/needs-world", Status::Skipped, false }, { "s/last", Status::Passed, false } });
    REQUIRE(h.finished.size() == 1);
    CHECK(h.finished[0].done);
    CHECK(h.runner.find(*id)->done);
}

TEST_CASE("Runner: one run at a time, and a mutating probe asks for the scene again")
{
    Harness h;
    const auto mutating = makeProbe("s", "mutates", Safety::Mutating, [](Context&) {
        return Step::pass();
    });

    REQUIRE(h.runner.start({ &mutating }).has_value());
    CHECK_FALSE(h.runner.start({ &mutating }).has_value());
    h.runner.update();
    REQUIRE(h.finished.size() == 1);
    CHECK(h.finished[0].setUpAgain);
    CHECK(h.runner.start({ &mutating }).has_value());
}

TEST_CASE("select: by slice and name, up to a safety, safe ones first; crashy only alone")
{
    const auto step = [](Context&) {
        return Step::pass();
    };
    const std::vector probes{
        makeProbe("a", "mutates", Safety::Mutating, step),
        makeProbe("a", "reads", Safety::Safe, step),
        makeProbe("a", "crashes", Safety::Crashy, step),
        makeProbe("b", "reads", Safety::Safe, step),
    };

    const auto safe = select(probes, "", "", Safety::Safe);
    REQUIRE(safe.has_value());
    CHECK(safe->size() == 2);

    const auto sliceA = select(probes, "a", "", Safety::Mutating);
    REQUIRE(sliceA.has_value());
    REQUIRE(sliceA->size() == 2);
    CHECK((*sliceA)[0]->name == "reads");
    CHECK((*sliceA)[1]->name == "mutates");

    CHECK_FALSE(select(probes, "a", "", Safety::Crashy).has_value());
    const auto crashy = select(probes, "a", "crashes", Safety::Crashy);
    REQUIRE(crashy.has_value());
    CHECK(crashy->size() == 1);

    CHECK_FALSE(select(probes, "c", "", Safety::Safe).has_value());
    CHECK_FALSE(select(probes, "a", "crashes", Safety::Mutating).has_value());
}

TEST_CASE("select: a probe declared byName runs only when it is named")
{
    const auto step = [](Context&) {
        return Step::pass();
    };
    std::vector probes{
        makeProbe("a", "leaves", Safety::Mutating, step),
        makeProbe("a", "stays", Safety::Mutating, step),
    };
    probes[0].options.byName = true;

    const auto all = select(probes, "a", "", Safety::Mutating);
    REQUIRE(all.has_value());
    REQUIRE(all->size() == 1);
    CHECK((*all)[0]->name == "stays");

    const auto named = select(probes, "a", "leaves", Safety::Mutating);
    REQUIRE(named.has_value());
    CHECK((*named)[0]->name == "leaves");
}

TEST_CASE("select: a name ending in '*' takes the probes it starts, not the byName ones")
{
    const auto step = [](Context&) {
        return Step::pass();
    };
    std::vector probes{
        makeProbe("a", "hooks-one", Safety::Mutating, step),
        makeProbe("a", "hooks-two", Safety::Safe, step),
        makeProbe("a", "hooks-named", Safety::Mutating, step),
        makeProbe("a", "other", Safety::Safe, step),
    };
    probes[2].options.byName = true;

    const auto some = select(probes, "a", "hooks-*", Safety::Mutating);
    REQUIRE(some.has_value());
    REQUIRE(some->size() == 2);
    CHECK((*some)[0]->name == "hooks-two");
    CHECK((*some)[1]->name == "hooks-one");
    CHECK_FALSE(select(probes, "a", "hooks-*", Safety::Crashy).has_value());
}

TEST_CASE("Context: a probe destroys only what it made")
{
    Context ctx(7, "s", "p");
    const auto save = ctx.makeSaveName();
    CHECK(save == "REBench-7-s-p-1");
    ctx.ownRef(0xFF000801);

    int destroyed = 0;
    ctx.destroySave(save, [&] {
        ++destroyed;
    });
    ctx.destroyRef(0xFF000801, [&] {
        ++destroyed;
    });
    CHECK(destroyed == 2);

    CHECK_THROWS_AS(ctx.destroySave("Autosave1",
                        [&] {
                            ++destroyed;
                        }),
        std::logic_error);
    CHECK_THROWS_AS(ctx.destroyRef(0x00000014,
                        [&] {
                            ++destroyed;
                        }),
        std::logic_error);
    CHECK(destroyed == 2);
}

TEST_CASE("Context: state lives across steps")
{
    Context ctx(1, "s", "p");
    ctx.state<int>() = 42;
    CHECK(ctx.state<int>() == 42);
}

TEST_CASE("runAtLoad calls each probe's atLoad once, in registration order", "[registry]")
{
    std::vector<std::string> calls;
    std::vector<Probe> probes;
    probes.push_back(makeProbe("s",
        "a",
        Safety::Safe,
        [](Context&) {
            return Step::pass();
        },
        { .kind = Kind::Load, .atLoad = [&] {
             calls.emplace_back("a");
         } }));
    probes.push_back(makeProbe("s", "b", Safety::Safe, [](Context&) {
        return Step::pass();
    }));
    probes.push_back(makeProbe("s",
        "c",
        Safety::Safe,
        [](Context&) {
            return Step::pass();
        },
        { .kind = Kind::Load, .atLoad = [&] {
             calls.emplace_back("c");
         } }));

    const auto errors = runAtLoad(probes);

    CHECK(errors.empty());
    CHECK(calls == std::vector<std::string>{ "a", "c" });
}

TEST_CASE("runAtLoad reports a throwing atLoad and still runs the next", "[registry]")
{
    bool after = false;
    std::vector<Probe> probes;
    probes.push_back(makeProbe("s",
        "bad",
        Safety::Safe,
        [](Context&) {
            return Step::pass();
        },
        { .kind = Kind::Load, .atLoad = [] {
             throw std::runtime_error("no prologue");
         } }));
    probes.push_back(makeProbe("s",
        "good",
        Safety::Safe,
        [](Context&) {
            return Step::pass();
        },
        { .kind = Kind::Load, .atLoad = [&] {
             after = true;
         } }));

    const auto errors = runAtLoad(probes);

    REQUIRE(errors.size() == 1);
    CHECK(errors[0] == "s/bad: no prologue");
    CHECK(after);
}

TEST_CASE("runAtLoad leaves an opt-in probe out unless the list names it", "[registry]")
{
    std::vector<std::string> calls;
    std::vector<Probe> probes;
    probes.push_back(makeProbe("s",
        "rec",
        Safety::Safe,
        [](Context&) {
            return Step::pass();
        },
        { .kind = Kind::Load, .atLoad = [&] {
             calls.emplace_back("rec");
         } }));
    probes.push_back(makeProbe("s",
        "opt",
        Safety::Safe,
        [](Context&) {
            return Step::pass();
        },
        { .kind = Kind::Load,
            .atLoad =
                [&] {
                    calls.emplace_back("opt");
                },
            .atLoadOptIn = true }));

    runAtLoad(probes);
    CHECK(calls == std::vector<std::string>{ "rec" });

    calls.clear();
    runAtLoad(probes, { "s/opt" });
    CHECK(calls == std::vector<std::string>{ "opt" });

    calls.clear();
    runAtLoad(probes, { "s/opt", "*" });
    CHECK(calls == std::vector<std::string>{ "rec", "opt" });

    calls.clear();
    runAtLoad(probes, { "*" });
    CHECK(calls == std::vector<std::string>{ "rec" });
}

TEST_CASE("a load probe is listed as load", "[probe]")
{
    CHECK(toString(Kind::Load) == "load");
}
