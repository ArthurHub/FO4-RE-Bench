// What the length of the physics' steps changes beside how things look, in worlds of the probes' own: when bodies fall asleep
// (the engine counts steps, not time) and at what pull a breakable joint breaks (it compares one step's impulse). The numbers
// go to the notes; nothing of the game's world is touched.

#include "R29_lab.h"

namespace re_bench::probe
{
    namespace
    {
        using namespace r29;

        /**
         * The game's own step, then one step a frame at 90 and at 125 frames a second, the most the game's clock allows.
         */
        std::vector<Setting> stepLengths()
        {
            std::vector<Setting> all{
                asTheGame("the game's 1/60", 1.0F / 60.0F),
                asTheGame("1/90", 1.0F / 90.0F),
                asTheGame("1/125", 1.0F / 125.0F),
            };
            all.push_back({ .name = "1/90, 8 iterations, tau 0.6", .substep = 1.0F / 90.0F, .iterations = 8 });
            all.push_back({ .name = "1/125, 8 iterations, tau 0.6", .substep = 1.0F / 125.0F, .iterations = 8 });
            return all;
        }

        /**
         * What sleep does with a setting: bodies that lie still, that drift evenly, and that lean and only begin to fall.
         */
        struct Sleep
        {
            float still = -1.0F; // seconds until a body that has no speed sleeps, -1 never
            float dropped = -1.0F; // the same for a box that was dropped from 2 cm
            float drifting = 0.0F; // millimeters a second, the fastest even motion that was put to sleep
            float leaning = 0.0F; // millimeters off the balance, the most that froze instead of falling
        };

        /**
         * How long a box stays awake that floats without gravity, or is dropped on the ground.
         */
        float awakeTime(const Setting& a_setting, const bool a_dropped)
        {
            Lab lab(a_setting);
            lab.addBox({ 0.0F, 0.0F, -0.5F }, { 5.0F, 5.0F, 0.5F }, 0.0F);
            const auto box = lab.addBox({ 0.0F, 0.0F, a_dropped ? 0.12F : 1.0F }, { 0.1F, 0.1F, 0.1F }, 1.0F);
            if (!lab.ready()) {
                return -1.0F;
            }
            if (!a_dropped) {
                lab.world().gravity = {};
            }
            for (int step = 0; step < lab.stepsIn(8.0F); ++step) {
                lab.step();
                if (!lab.isAwake(box)) {
                    return static_cast<float>(step + 1) * a_setting.substep;
                }
            }
            return -1.0F;
        }

        /**
         * Balls that float evenly without gravity, each at its own speed, for eight seconds.
         */
        float driftingBalls(const Setting& a_setting)
        {
            constexpr std::array<float, 14> SPEEDS{ 5.0F, 10.0F, 12.0F, 14.0F, 16.0F, 18.0F, 20.0F, 23.0F, 26.0F, 30.0F, 35.0F, 40.0F, 50.0F, 70.0F };
            Lab lab(a_setting);
            if (!lab.ready()) {
                return -1.0F;
            }
            lab.world().gravity = {};
            std::vector<RE::hknpBodyId> balls;
            for (std::size_t i = 0; i < SPEEDS.size(); ++i) {
                balls.push_back(lab.addBall({ 0.0F, static_cast<float>(i) * 2.0F, 0.0F }, 0.1F, 1.0F));
                if (!lab.ready()) {
                    return -1.0F;
                }
                RE::hkVector4f velocity{ SPEEDS[i] / 1000.0F, 0.0F, 0.0F };
                lab.world().SetBodyLinearVelocity(balls.back(), velocity);
            }
            for (int step = 0; step < lab.stepsIn(8.0F); ++step) {
                lab.step();
            }
            float fastest = 0.0F;
            for (std::size_t i = 0; i < balls.size(); ++i) {
                fastest = lab.isAwake(balls[i]) ? fastest : (std::max)(fastest, SPEEDS[i]);
            }
            return fastest;
        }

        /**
         * Balls that stand on a rod of 30 cm, each a little beside the balance, for six seconds: every one should fall.
         */
        float leaningBalls(const Setting& a_setting)
        {
            constexpr std::array<float, 11> BESIDE{ 0.01F, 0.02F, 0.05F, 0.1F, 0.2F, 0.5F, 1.0F, 2.0F, 5.0F, 10.0F, 20.0F };
            constexpr float HEIGHT = 0.3F;
            Lab lab(a_setting);
            std::vector<RE::hknpBodyId> balls;
            for (std::size_t i = 0; i < BESIDE.size(); ++i) {
                const float lane = static_cast<float>(i) * 2.0F;
                const auto foot = lab.addBall({ 0.0F, lane, 0.0F }, 0.05F, 0.0F);
                balls.push_back(lab.addBall({ BESIDE[i] / 1000.0F, lane, HEIGHT }, 0.1F, 1.0F));
                if (!lab.ready() || !lab.join(foot, balls.back(), { 0.0F, lane, 0.0F })) {
                    return -1.0F;
                }
            }
            for (int step = 0; step < lab.stepsIn(6.0F); ++step) {
                lab.step();
            }
            float frozen = 0.0F;
            for (std::size_t i = 0; i < balls.size(); ++i) {
                frozen = !lab.isAwake(balls[i]) && lab.at(balls[i]).z > HEIGHT * 0.5F ? (std::max)(frozen, BESIDE[i]) : frozen;
            }
            return frozen;
        }

        Step sleepByStep(Context& ctx)
        {
            struct State
            {
                std::vector<Setting> all = stepLengths();
                std::size_t next = 0;
                Sleep games;
                std::string wrong;
            };

            auto& state = ctx.state<State>();
            auto setting = state.all[state.next];
            setting.sleeps = true;
            for (const bool timed : { false, true }) {
                setting.timedSleep = timed;
                const Sleep found{ .still = awakeTime(setting, false), .dropped = awakeTime(setting, true), .drifting = driftingBalls(setting), .leaning = leaningBalls(setting) };
                if (found.still < 0.0F || found.drifting < 0.0F || found.leaning < 0.0F) {
                    return Step::fail(std::format("{}: no world of the probe's own, or the still body never slept", setting.name));
                }
                ctx.note(std::format("{}{}", setting.name, timed ? ", sleep timed" : ""),
                    std::format("a still body sleeps after {:.2f} s, a dropped box after {:.2f} s; what drifts at up to {:.0f} mm/s is stopped; what leans up to {:.2f} mm off its "
                                "balance freezes",
                        found.still,
                        found.dropped,
                        found.drifting,
                        found.leaning));
                if (state.next == 0 && !timed) {
                    state.games = found;
                } else if (timed && (std::abs(found.still - state.games.still) > 0.05F || std::abs(found.drifting - state.games.drifting) > 4.0F)) {
                    state.wrong += std::format("{}: timed, {:.2f} s and {:.0f} mm/s where the game's step has {:.2f} and {:.0f}; ",
                        setting.name,
                        found.still,
                        found.drifting,
                        state.games.still,
                        state.games.drifting);
                }
            }
            if (++state.next < state.all.size()) {
                return Step::next();
            }
            return state.wrong.empty() ? Step::pass() : Step::fail(state.wrong);
        }

        std::atomic<std::uint32_t> g_broken = 0;

        void onBroken(const RE::hknpEventHandlerInput&, const RE::hknpEvent&)
        {
            ++g_broken;
        }

        /**
         * Whether a joint with this threshold breaks: under a weight of 1 kg that hangs still for two seconds, or in the step
         * in which the weight, falling at `a_speed`, is stopped by it.
         */
        bool breaks(const Setting& a_setting, const float a_threshold, const float a_speed)
        {
            Lab lab(a_setting);
            const auto above = lab.addBall({ 0.0F, 0.0F, 0.0F }, 0.05F, 0.0F);
            const auto weight = lab.addBall({ 0.0F, 0.0F, -0.3F }, 0.1F, 1.0F);
            if (!lab.ready() || !lab.join(above, weight, { 0.0F, 0.0F, -0.15F }, a_threshold)) {
                return false;
            }
            g_broken = 0;
            if (a_speed > 0.0F) {
                RE::hkVector4f velocity{ 0.0F, 0.0F, -a_speed };
                lab.world().SetBodyLinearVelocity(weight, velocity);
            }
            lab.world().GetEventSignal(RE::hknpEventType::kBreakableConstraintForceExceeded)->Subscribe(&onBroken);
            for (int step = 0; step < lab.stepsIn(a_speed > 0.0F ? 0.2F : 2.0F); ++step) {
                lab.step();
            }
            return g_broken > 0;
        }

        /**
         * The highest threshold that still breaks.
         */
        float breakingPoint(const Setting& a_setting, const float a_speed)
        {
            float low = 0.0F;
            float high = 20.0F;
            for (int i = 0; i < 16; ++i) {
                const float middle = (low + high) / 2.0F;
                (breaks(a_setting, middle, a_speed) ? low : high) = middle;
            }
            return low;
        }

        Step breakByStep(Context& ctx)
        {
            struct State
            {
                std::vector<Setting> all = stepLengths();
                std::size_t next = 0;
                std::array<float, 2> games{};
            };

            auto& state = ctx.state<State>();
            const auto& setting = state.all[state.next];
            const std::array found{ breakingPoint(setting, 0.0F), breakingPoint(setting, 3.0F) };
            if (found[0] <= 0.0F || found[1] <= 0.0F) {
                return Step::fail(std::format("{}: the joint never breaks", setting.name));
            }
            if (state.next == 0) {
                state.games = found;
            }
            ctx.note(std::string(setting.name),
                std::format("1 kg that hangs breaks a threshold of {:.4f}, one that is stopped at 3 m/s {:.4f}: a joint holds {:.2f} and {:.2f} times the game's pull and blow",
                    found[0],
                    found[1],
                    state.games[0] / found[0],
                    state.games[1] / found[1]));
            return ++state.next < state.all.size() ? Step::next() : Step::pass();
        }
    }

    REBENCH_PROBE("physics", "lab-sleep", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "when bodies fall asleep with steps of 1/60, 1/90 and 1/125 s, and that counting sleep by time gives each the game's own time",
        },
        sleepByStep);

    REBENCH_PROBE("physics", "lab-break", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "at what threshold a breakable joint breaks with steps of 1/60, 1/90 and 1/125 s, under a weight and under a blow",
        },
        breakByStep);
}
