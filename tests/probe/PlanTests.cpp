#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>

#include "core/probe/Plan.h"
#include "core/probe/Registry.h"
#include "core/probe/Runner.h"

using namespace re_bench::probe;

namespace
{
    Step passes(Context&)
    {
        return Step::pass();
    }

    Probe makeProbe(std::string slice, std::string name, const Safety safety = Safety::Mutating, Options options = {}, StepFunction run = passes)
    {
        return { std::move(slice), std::move(name), safety, std::move(options), std::move(run) };
    }

    /**
     * Two slices with a probe of each kind that a plan treats in its own way.
     */
    std::vector<Probe> someProbes()
    {
        return {
            makeProbe("setup", "place", Safety::Mutating, { .setUp = true }),
            makeProbe("a", "changes"),
            makeProbe("a", "reads", Safety::Safe),
            makeProbe("a", "leaves", Safety::Mutating, { .byName = true }),
            makeProbe("a", "crashes", Safety::Crashy),
            makeProbe("b", "outside", Safety::Mutating, { .needs = { "world", "exterior" } }),
        };
    }

    /**
     * A plan's steps as "section:slice/name", which a test can compare.
     */
    std::vector<std::string> stepsOf(const std::expected<Plan, std::string>& plan)
    {
        std::vector<std::string> steps;
        if (plan) {
            for (const auto& [probe, section] : plan->steps) {
                steps.push_back(section + ":" + probe->id());
            }
        }
        return steps;
    }

    using Steps = std::vector<std::string>;

    std::string textOf(const std::filesystem::path& file)
    {
        std::ifstream in(file);
        return { std::istreambuf_iterator(in), {} };
    }

    /**
     * The text between the next two quotes from `at` on, which moves behind them.
     */
    std::string quoted(const std::string& text, std::size_t& at)
    {
        const auto begin = text.find('"', at) + 1;
        const auto end = text.find('"', begin);
        at = end + 1;
        return text.substr(begin, end - begin);
    }

    /**
     * Every probe the sources of both games register, read from their text, with what a plan has to know of it. The menu steps
     * are registered in a loop, so they are added by hand.
     */
    std::vector<Probe> probesOfSources()
    {
        constexpr std::string_view MACRO = "REBENCH_PROBE(\"";
        std::vector<Probe> probes;
        for (const auto* folder : { "src/core/probes", "src/vr/probes" }) {
            for (const auto& file : std::filesystem::directory_iterator(std::filesystem::path(REBENCH_ROOT) / folder)) {
                const auto text = file.path().extension() == ".cpp" ? textOf(file) : std::string();
                for (auto at = text.find(MACRO); at != std::string::npos;) {
                    const auto next = text.find(MACRO, at + 1);
                    const auto whole = text.substr(at, next == std::string::npos ? next : next - at);
                    std::size_t place = 0;
                    const auto slice = quoted(whole, place);
                    const auto name = quoted(whole, place);
                    const auto options = whole.substr(place, whole.find("ctx"));
                    const auto safety = options.contains("Safety::Crashy") ? Safety::Crashy : options.contains("Safety::Safe") ? Safety::Safe : Safety::Mutating;
                    probes.push_back(makeProbe(slice,
                        name,
                        safety,
                        { .needs = options.contains("\"exterior\"") ? std::vector<std::string>{ "exterior" } : std::vector<std::string>{},
                            .byName = options.contains(".byName = true"),
                            .setUp = options.contains(".setUp = true") }));
                    at = next;
                }
            }
        }
        for (const auto* menu : { "LevelUpMenu", "SleepWaitMenu", "FavoritesMenu", "CreditsMenu", "VignetteMenu" }) {
            probes.push_back(makeProbe("setup", std::string("menu-") + menu, Safety::Mutating, { .setUp = true }));
        }
        return probes;
    }
}

TEST_CASE("readPlan: the entries in their order, with sections, comments and commas")
{
    const auto probes = someProbes();
    const auto plan = readPlan("# all\nsetup/place, b/outside # two\r\n\r\n[next]\n a/leaves \na/leaves\n", probes);
    REQUIRE(plan.has_value());
    CHECK(stepsOf(plan) == Steps{ ":setup/place", ":b/outside", "next:a/leaves", "next:a/leaves" });
    CHECK(plan->missing.empty());
}

TEST_CASE("readPlan: a group takes what a full run takes, safe ones first, and once in a section")
{
    const auto probes = someProbes();
    CHECK(stepsOf(readPlan("*", probes)) == Steps{ ":a/reads", ":a/changes", ":b/outside" });
    CHECK(stepsOf(readPlan("a/*", probes)) == Steps{ ":a/reads", ":a/changes" });
    CHECK(stepsOf(readPlan("a/ch*", probes)) == Steps{ ":a/changes" });
    CHECK(stepsOf(readPlan("@exterior", probes)) == Steps{ ":b/outside" });
    // named, then again in the group; and a new section has the group's again
    CHECK(stepsOf(readPlan("a/changes\n*\n[x]\nb/*", probes)) == Steps{ ":a/changes", ":a/reads", ":b/outside", "x:b/outside" });
    // left out wherever the line stands, but not when named by itself
    CHECK(stepsOf(readPlan("*\na/changes\n!a/changes", probes)) == Steps{ ":a/reads", ":b/outside", ":a/changes" });
}

TEST_CASE("readPlan: refuses a crashy probe and an entry it can't read, and lists what the build doesn't have")
{
    const auto probes = someProbes();
    const auto crashy = readPlan("a/reads\na/crashes", probes);
    REQUIRE_FALSE(crashy.has_value());
    CHECK(crashy.error().contains("a/crashes is crashy"));
    for (const auto* text : { "reads", "a/", "/reads", "a/r*s", "@", "[]\na/reads", "[x]\na/reads\n[x]\na/reads", "", "# nothing" }) {
        CAPTURE(text);
        CHECK_FALSE(readPlan(text, probes).has_value());
    }

    const auto plan = readPlan("a/reads\nvr/only\nc/*", probes);
    REQUIRE(plan.has_value());
    CHECK(stepsOf(plan) == Steps{ ":a/reads" });
    CHECK(plan->missing == Steps{ "vr/only", "c/*" });
}

TEST_CASE("resumePlan: from a section, or after a probe with its section set up again")
{
    const auto probes = someProbes();
    const auto plan = readPlan("[one]\nsetup/place\na/reads\na/changes\nb/outside\n[two]\nsetup/place\na/reads", probes);
    REQUIRE(plan.has_value());
    CHECK(resumePlan(*plan, "", "")->steps.size() == plan->steps.size());
    CHECK(stepsOf(resumePlan(*plan, "two", "")) == Steps{ "two:setup/place", "two:a/reads" });
    CHECK(stepsOf(resumePlan(*plan, "", "a/changes")) == Steps{ "one:setup/place", "one:b/outside", "two:setup/place", "two:a/reads" });

    CHECK_FALSE(resumePlan(*plan, "three", "").has_value());
    CHECK_FALSE(resumePlan(*plan, "", "a/leaves").has_value());
    // the last probe: only set-up steps would be left
    CHECK_FALSE(resumePlan(*plan, "two", "a/reads").has_value());
    // a plan of set-up steps alone is one, as to go to a place
    CHECK(resumePlan(*readPlan("setup/place", probes), "", "").has_value());
}

TEST_CASE("Runner: a set-up step that doesn't pass skips the rest of its section, and the run goes on with the next")
{
    int placed = 0;
    int ran = 0;
    const auto place = makeProbe("setup", "place", Safety::Mutating, { .setUp = true }, [&](Context&) {
        return ++placed == 1 ? Step::fail("not there") : Step::pass();
    });
    const auto probe = makeProbe("a", "changes", Safety::Mutating, {}, [&](Context&) {
        ++ran;
        return Step::pass();
    });
    const auto fails = makeProbe("a", "fails", Safety::Mutating, {}, [](Context&) {
        return Step::fail("wrong");
    });
    Runner runner{ {} };

    const auto id = runner.startPlan({ { &place, "one" }, { &probe, "one" }, { &place, "one" }, { &place, "two" }, { &fails, "two" }, { &probe, "two" } });
    REQUIRE(id.has_value());
    while (runner.running()) {
        runner.update();
    }

    const auto& results = runner.find(*id)->probes;
    CHECK(results[0].status == Status::Failed);
    CHECK(results[1].status == Status::Skipped);
    CHECK(results[1].message == "skipped: the set-up step setup/place didn't pass");
    CHECK(results[1].steps == 0);
    CHECK(results[2].status == Status::Skipped);
    CHECK(results[3].status == Status::Passed);
    CHECK(results[4].status == Status::Failed);
    // a probe that fails is no set-up step: the rest of the section runs
    CHECK(results[5].status == Status::Passed);
    CHECK(results[5].section == "two");
    CHECK(ran == 1);
    CHECK(placed == 2);

    // a new run starts with nothing failed
    REQUIRE(runner.startPlan({ { &probe, "one" } }).has_value());
    runner.update();
    CHECK(ran == 2);
}

TEST_CASE("select: a set-up step runs only when it is named")
{
    const auto probes = someProbes();
    CHECK_FALSE(select(probes, "setup", "", Safety::Mutating).has_value());
    CHECK_FALSE(select(probes, "setup", "pl*", Safety::Mutating).has_value());
    CHECK(select(probes, "setup", "place", Safety::Mutating).has_value());
}

TEST_CASE("outcomeInRun and summarize: one outcome for a probe that a run took twice")
{
    using Notes = std::vector<std::pair<std::string, std::string>>;
    const auto ended = [](std::string name, const Status status, const std::uint32_t steps, std::string message = {}, Notes notes = {}) {
        return ProbeResult{ .slice = "a", .name = std::move(name), .status = status, .message = std::move(message), .steps = steps, .notes = std::move(notes) };
    };
    Run run;
    run.probes = {
        ended("sees-more", Status::Passed, 1, "", { { "first", "1" }, { "both", "1" } }),
        ended("needs", Status::Skipped, 0, "skipped: exterior: no"),
        ended("never", Status::Skipped, 0, "skipped: exterior: no"),
        ended("later-nothing", Status::Passed, 1),
        ended("breaks", Status::Passed, 1),
        ended("sees-more", Status::Passed, 1, "", { { "both", "2" }, { "second", "2" } }),
        ended("needs", Status::Passed, 1),
        ended("later-nothing", Status::Skipped, 3, "skipped: nothing to judge"),
        ended("breaks", Status::Failed, 1, "wrong"),
    };
    run.probes.push_back({ .slice = "setup", .name = "place", .status = Status::Timeout, .steps = 5, .setUp = true });
    run.probes.push_back({ .slice = "a", .name = "sees-more", .status = Status::Pending });
    run.probes.push_back({ .slice = "a", .name = "now", .status = Status::Running });

    CHECK(outcomeInRun(run, run.probes[0]).notes == Notes{ { "first", "1" }, { "both", "1" } });
    CHECK(outcomeInRun(run, run.probes[5]).notes == Notes{ { "first", "1" }, { "both", "2" }, { "second", "2" } });
    CHECK(outcomeInRun(run, run.probes[6]).status == Status::Passed);
    CHECK(outcomeInRun(run, run.probes[7]).status == Status::Passed);
    CHECK(outcomeInRun(run, run.probes[8]).status == Status::Failed);

    const auto summary = summarize(run);
    CHECK(summary.counts.at(Status::Passed) == 3);
    CHECK(summary.counts.at(Status::Failed) == 1);
    CHECK(summary.counts.at(Status::Skipped) == 1);
    CHECK(summary.counts.at(Status::Running) == 1);
    CHECK_FALSE(summary.counts.contains(Status::Timeout));
    REQUIRE(summary.notPassed.size() == 2);
    CHECK(summary.notPassed[0].name == "place");
    CHECK(summary.notPassed[1].name == "breaks");
    CHECK(summary.notRun == std::map<std::string, std::vector<std::string>>{ { "skipped: exterior: no", { "a/never" } } });
    REQUIRE(summary.current);
    CHECK(summary.current->name == "now");
}

TEST_CASE("the plans of plans/ name probes that exist, and every byName probe is in one or left out by name")
{
    const auto probes = probesOfSources();
    REQUIRE(probes.size() > 1000);
    std::string all;
    for (const auto& file : std::filesystem::directory_iterator(std::filesystem::path(REBENCH_ROOT) / "plans")) {
        CAPTURE(file.path().filename().string());
        const auto text = textOf(file);
        const auto plan = readPlan(text, probes);
        if (!plan) {
            FAIL_CHECK(plan.error());
            continue;
        }
        CHECK(plan->missing == Steps{});
        // the scene is set up before a section's first probe
        std::string section;
        for (const auto& step : plan->steps) {
            if (step.section != section) {
                CAPTURE(step.section);
                CHECK(step.probe->options.setUp);
                section = step.section;
            }
        }
        all += text;
    }
    for (const auto& probe : probes) {
        if (probe.options.byName && probe.safety != Safety::Crashy) {
            CAPTURE(probe.id());
            CHECK(all.contains(probe.id()));
        }
    }
}
