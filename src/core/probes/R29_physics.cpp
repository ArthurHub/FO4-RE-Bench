// Round 29: how steady the game's physics is, and what each setting does for it. Every scene is a world of the probe's own on
// this thread, one setting a frame; the numbers go to the notes. The first setting is the game's at 60 fps. A probe fails when
// a world breaks or the numbers can't be: which setting is best is for the reader of the notes.

#include "R29_lab.h"

namespace re_bench::probe::r29
{
    namespace
    {
        constexpr float NEVER = std::numeric_limits<float>::infinity();

        /**
         * The settings that each scene runs with: the game's at its three ends, shorter substeps, more iterations, both.
         */
        std::vector<Setting> settings()
        {
            std::vector<Setting> all{
                asTheGame("game 1/60", 1.0F / 60.0F),
                asTheGame("game 1/45", 1.0F / 45.0F),
                asTheGame("game 1/30", 1.0F / 30.0F),
                asTheGame("game's rule 1/90", 1.0F / 90.0F),
                asTheGame("game's rule 1/120", 1.0F / 120.0F),
                asTheGame("game's rule 1/180", 1.0F / 180.0F),
            };
            all.push_back({ .name = "1/60, 8 iterations", .iterations = 8 });
            all.push_back({ .name = "1/60, 16 iterations", .iterations = 16 });
            all.push_back({ .name = "1/60, tau 0.9", .tau = 0.9F });
            all.push_back({ .name = "1/60, tau 0.3", .tau = 0.3F });
            all.push_back({ .name = "1/90, tau 0.6", .substep = 1.0F / 90.0F });
            all.push_back({ .name = "1/180, tau 0.6", .substep = 1.0F / 180.0F });
            all.push_back({ .name = "1/90, 8 iterations, tau 0.6", .substep = 1.0F / 90.0F, .iterations = 8 });
            all.push_back({ .name = "1/60, 4 iterations of 2 micro steps", .microSteps = 2 });
            all.push_back({ .name = "1/60, quality 7", .quality = 7 });
            all.push_back({ .name = "1/60, stabilized", .stabilized = true });
            all.push_back({ .name = "1/90, 8 iterations, tau 0.6, quality 7", .substep = 1.0F / 90.0F, .iterations = 8, .quality = 7 });
            return all;
        }

        /**
         * One scene's run over all settings, one a frame.
         */
        struct Matrix
        {
            std::vector<Setting> all = settings();
            std::size_t next = 0;
            std::string wrong;
        };

        template <class Scene>
        Step runAll(Context& ctx, Scene a_scene)
        {
            auto& matrix = ctx.state<Matrix>();
            const auto& setting = matrix.all[matrix.next];
            Lab lab(setting);
            if (!lab.ready()) {
                return Step::skip("no world of the probe's own");
            }
            const std::string found = a_scene(lab, matrix.wrong);
            ctx.note(std::string(setting.name),
                std::format("{}; {:.0f} us a step, {:.1f} ms a second", found, lab.microsecondsPerStep(), lab.microsecondsPerStep() / setting.substep / 1000.0F));
            if (++matrix.next < matrix.all.size()) {
                return Step::next();
            }
            return matrix.wrong.empty() ? Step::pass() : Step::fail(matrix.wrong);
        }

        bool isPlace(const RE::hkVector4f& a_point)
        {
            return std::isfinite(a_point.x) && std::isfinite(a_point.y) && std::isfinite(a_point.z) && lengthOf(a_point) < 1000.0F;
        }

        /**
         * Eight boxes of 20 cm on each other, for four seconds.
         */
        std::string stackScene(Lab& a_lab, std::string& a_wrong)
        {
            constexpr int BOXES = 8;
            constexpr float HALF = 0.1F;
            a_lab.addBox({ 0.0F, 0.0F, -0.5F }, { 5.0F, 5.0F, 0.5F }, 0.0F);
            std::vector<RE::hknpBodyId> boxes;
            for (int i = 0; i < BOXES; ++i) {
                boxes.push_back(a_lab.addBox({ 0.0F, 0.0F, HALF + static_cast<float>(i) * 2.0F * HALF }, { HALF, HALF, HALF }, 1.0F));
            }
            if (!a_lab.ready()) {
                a_wrong += "stack: no bodies; ";
                return "none";
            }
            const float height = HALF + static_cast<float>(BOXES - 1) * 2.0F * HALF;
            const auto steps = a_lab.stepsIn(4.0F);
            const auto lastSecond = steps - a_lab.stepsIn(1.0F);
            float squares = 0.0F;
            float fastest = 0.0F;
            float sunk = 0.0F;
            int counted = 0;
            float rest = NEVER;
            for (int step = 0; step < steps; ++step) {
                a_lab.step();
                float speed = 0.0F;
                for (const auto box : boxes) {
                    speed = (std::max)(speed, a_lab.speedOf(box));
                }
                if (speed > 0.02F) {
                    rest = NEVER;
                } else if (!std::isfinite(rest)) {
                    rest = static_cast<float>(step) * a_lab.setting().substep;
                }
                if (step >= lastSecond) {
                    squares += speed * speed;
                    fastest = (std::max)(fastest, speed);
                    ++counted;
                }
                sunk = (std::max)(sunk, height - a_lab.at(boxes.back()).z);
            }
            const auto top = a_lab.at(boxes.back());
            if (!isPlace(top)) {
                a_wrong += std::format("{}: the stack flew apart; ", a_lab.setting().name);
            }
            return std::format("{}, top {:.4f} below its place (at most {:.4f}), {:.4f} aside, last second's speed {:.4f} on average and {:.4f} at most, still after {:.2f} s",
                top.z > height * 0.95F ? "stands" : "fell",
                height - top.z,
                sunk,
                std::hypot(top.x, top.y),
                std::sqrt(squares / static_cast<float>((std::max)(counted, 1))),
                fastest,
                rest);
        }

        /**
         * A box of 10 cm thrown at a wall of 4 cm: the highest speed that the wall stops.
         */
        std::string throwScene(Lab& a_lab, std::string& a_wrong)
        {
            constexpr std::array<float, 8> SPEEDS{ 5.0F, 10.0F, 20.0F, 40.0F, 60.0F, 90.0F, 130.0F, 190.0F };
            std::string through;
            float deepest = 0.0F;
            std::vector<RE::hknpBodyId> thrown;
            for (std::size_t i = 0; i < SPEEDS.size(); ++i) {
                const float lane = static_cast<float>(i) * 4.0F - 14.0F;
                // as high as the slowest one falls on its way
                a_lab.addBox({ 0.0F, lane, 0.0F }, { 0.02F, 1.0F, 6.0F }, 0.0F);
                // not a whole number of steps away, so that the last step before the wall isn't a lucky one
                thrown.push_back(a_lab.addBox({ -3.37F, lane, 0.1F }, { 0.05F, 0.05F, 0.05F }, 1.0F));
                if (!a_lab.ready()) {
                    a_wrong += "throw: no bodies; ";
                    return "none";
                }
                RE::hkVector4f velocity{ SPEEDS[i], 0.0F, 0.0F };
                a_lab.world().SetBodyLinearVelocity(thrown.back(), velocity);
            }
            for (int step = 0; step < a_lab.stepsIn(0.8F); ++step) {
                a_lab.step();
                for (const auto body : thrown) {
                    const float x = a_lab.at(body).x;
                    deepest = x < 0.02F ? (std::max)(deepest, x + 0.07F) : deepest;
                }
            }
            for (std::size_t i = 0; i < thrown.size(); ++i) {
                const auto place = a_lab.at(thrown[i]);
                if (!isPlace(place)) {
                    a_wrong += std::format("{}: a thrown box is nowhere; ", a_lab.setting().name);
                }
                through += place.x > 0.02F ? std::format("{:.0f} ", SPEEDS[i]) : "";
            }
            return std::format("through the wall at {}; deepest in it {:.4f}", through.empty() ? "none" : through, deepest);
        }

        /**
         * A chain of five light links with a weight of ten times their mass at its end, let go from the side.
         */
        std::string chainScene(Lab& a_lab, std::string& a_wrong)
        {
            constexpr int LINKS = 6;
            constexpr float LENGTH = 0.4F;
            std::vector<RE::hknpBodyId> links{ a_lab.addBall({ 0.0F, 0.0F, 0.0F }, 0.1F, 0.0F) };
            bool joined = true;
            for (int i = 1; i <= LINKS; ++i) {
                links.push_back(a_lab.addBall({ static_cast<float>(i) * LENGTH, 0.0F, 0.0F }, 0.1F, i == LINKS ? 10.0F : 1.0F));
                joined = joined && a_lab.ready() && a_lab.join(links[links.size() - 2], links.back(), { (static_cast<float>(i) - 0.5F) * LENGTH, 0.0F, 0.0F });
            }
            if (!joined) {
                a_wrong += "chain: no bodies or joints; ";
                return "none";
            }
            float greatest = 0.0F;
            float sum = 0.0F;
            const auto steps = a_lab.stepsIn(3.0F);
            for (int step = 0; step < steps; ++step) {
                a_lab.step();
                float gap = 0.0F;
                for (std::size_t i = 1; i < links.size(); ++i) {
                    const auto ends = minus(toWorld(a_lab.world().GetBody(links[i - 1]), { LENGTH / 2.0F, 0.0F, 0.0F }),
                        toWorld(a_lab.world().GetBody(links[i]), { -LENGTH / 2.0F, 0.0F, 0.0F }));
                    gap = (std::max)(gap, lengthOf(ends));
                }
                greatest = (std::max)(greatest, gap);
                sum += gap;
            }
            if (!isPlace(a_lab.at(links.back()))) {
                a_wrong += std::format("{}: the chain flew apart; ", a_lab.setting().name);
            }
            return std::format("greatest gap in a joint {:.5f}, on average {:.5f}", greatest, sum / static_cast<float>(steps));
        }

        /**
         * Six balls joined like a limp body, with a ragdoll's limits, dropped on the ground.
         */
        std::string ragdollScene(Lab& a_lab, std::string& a_wrong)
        {
            constexpr int PARTS = 6;
            constexpr float LENGTH = 0.3F;
            a_lab.addBox({ 0.0F, 0.0F, -0.5F }, { 5.0F, 5.0F, 0.5F }, 0.0F);
            std::vector<RE::hknpBodyId> parts;
            bool joined = true;
            for (int i = 0; i < PARTS; ++i) {
                const float x = static_cast<float>(i) * LENGTH;
                parts.push_back(a_lab.addBall({ x, 0.0F, 1.0F + x * 0.5F }, 0.12F, i == 2 ? 20.0F : 5.0F));
                if (i > 0) {
                    const auto before = a_lab.ready() ? a_lab.at(parts[parts.size() - 2]) : RE::hkVector4f{};
                    joined = joined && a_lab.ready() &&
                             a_lab.joinAsRagdoll(parts[parts.size() - 2],
                                 parts.back(),
                                 { before.x + LENGTH / 2.0F, 0.0F, before.z + LENGTH / 4.0F },
                                 { 1.0F, 0.0F, 0.0F },
                                 { 0.0F, 1.0F, 0.0F },
                                 0.6F);
                }
            }
            if (!joined) {
                a_wrong += "ragdoll: no bodies or joints; ";
                return "none";
            }
            const auto steps = a_lab.stepsIn(4.0F);
            const auto lastSecond = steps - a_lab.stepsIn(1.0F);
            float squares = 0.0F;
            float fastest = 0.0F;
            float lowest = NEVER;
            int counted = 0;
            for (int step = 0; step < steps; ++step) {
                a_lab.step();
                for (const auto part : parts) {
                    lowest = (std::min)(lowest, a_lab.at(part).z - 0.12F);
                    if (step >= lastSecond) {
                        const float speed = a_lab.speedOf(part);
                        squares += speed * speed;
                        fastest = (std::max)(fastest, speed);
                        ++counted;
                    }
                }
            }
            if (!isPlace(a_lab.at(parts.front()))) {
                a_wrong += std::format("{}: the ragdoll flew apart; ", a_lab.setting().name);
            }
            return std::format("deepest in the ground {:.4f}, last second's speed {:.4f} on average and {:.4f} at most",
                (std::max)(0.0F, -lowest),
                std::sqrt(squares / static_cast<float>((std::max)(counted, 1))),
                fastest);
        }

        /**
         * How a presented path compares with the one that was wanted: how far off it is, and how much it shakes (its second
         * differences less the wanted path's own).
         */
        class Path
        {
        public:
            void add(const float a_shown, const float a_wanted)
            {
                _off += (a_shown - a_wanted) * (a_shown - a_wanted);
                ++_count;
                _error[2] = _error[1];
                _error[1] = _error[0];
                _error[0] = a_shown - a_wanted;
                if (_count > 2) {
                    const float bend = _error[0] - 2.0F * _error[1] + _error[2];
                    _shake += bend * bend;
                }
            }

            [[nodiscard]] std::string text() const
            {
                const auto count = static_cast<float>((std::max)(_count, 1));
                return std::format("off {:.5f}, shakes {:.5f}", std::sqrt(_off / count), std::sqrt(_shake / count));
            }

        private:
            float _off = 0.0F;
            float _shake = 0.0F;
            std::array<float, 3> _error{};
            int _count = 0;
        };

        /**
         * A ball on a joint to a hand that swings from side to side, drawn at 90 frames a second: the ball's place as the last
         * step left it, as the engine shows it (moved on by its speed for the time that is left over), and halfway between the
         * last two steps. The bench's own ball and socket stands for a grab: the hand's place is known without the engine.
         */
        std::string handScene(Lab& a_lab, std::string& a_wrong)
        {
            constexpr float FRAME = 1.0F / 90.0F;
            constexpr float REACH = 0.3F;
            const auto wanted = [](const float a_time) {
                return REACH * std::sin(6.2832F * a_time);
            };
            const auto hand = a_lab.addBall({ 0.0F, 0.0F, 0.0F }, 0.05F, 0.0F, true);
            const auto ball = a_lab.addBall({ 0.0F, 0.0F, -0.2F }, 0.1F, 2.0F);
            if (!a_lab.ready() || !a_lab.join(hand, ball, { 0.0F, 0.0F, -0.2F })) {
                a_wrong += "hand: no bodies or joint; ";
                return "none";
            }
            const float length = a_lab.setting().substep;
            float left = 0.0F;
            float before = 0.0F;
            int without = 0;
            Path still;
            Path moved;
            Path between;
            constexpr int FRAMES = 270;
            for (int frame = 1; frame <= FRAMES; ++frame) {
                const float now = static_cast<float>(frame) * FRAME;
                left += FRAME;
                const auto count = static_cast<int>(left / length + 0.0001F);
                without += count == 0 ? 1 : 0;
                for (int step = 0; step < count; ++step) {
                    // the hand's speed takes it to where it is wanted when the frame's steps are over
                    before = a_lab.at(ball).x;
                    RE::hkVector4f speed{ (wanted(now) - a_lab.at(hand).x) / (static_cast<float>(count - step) * length), 0.0F, 0.0F };
                    a_lab.world().SetBodyLinearVelocity(hand, speed);
                    a_lab.step();
                    left -= length;
                }
                const float x = a_lab.at(ball).x;
                if (frame > 30) {
                    still.add(x, wanted(now));
                    moved.add(x + a_lab.world().GetBodyMotion(ball)->linearVelocity.x * left, wanted(now));
                    between.add(before + (x - before) * (left / length), wanted(now));
                }
            }
            if (!isPlace(a_lab.at(ball))) {
                a_wrong += std::format("{}: the held ball flew off; ", a_lab.setting().name);
            }
            return std::format("{} of {} frames without a step; as the last step left it: {}; as the engine shows it: {}; between two steps: {}",
                without,
                FRAMES,
                still.text(),
                moved.text(),
                between.text());
        }

        Step stack(Context& ctx)
        {
            return runAll(ctx, stackScene);
        }

        Step thrown(Context& ctx)
        {
            return runAll(ctx, throwScene);
        }

        Step chain(Context& ctx)
        {
            return runAll(ctx, chainScene);
        }

        Step ragdoll(Context& ctx)
        {
            return runAll(ctx, ragdollScene);
        }

        Step hand(Context& ctx)
        {
            return runAll(ctx, handScene);
        }
    }

    REBENCH_PROBE("R29", "lab-stack", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .description = "eight boxes on each other with 17 solver settings: how far they sink and slide, how they shake, when they rest" },
        stack);

    REBENCH_PROBE("R29", "lab-throw", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .description = "small boxes thrown at thin walls with 17 solver settings: which speeds go through" }, thrown);

    REBENCH_PROBE("R29", "lab-chain", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .description = "a chain with a weight at its end with 17 solver settings: how far its joints open" }, chain);

    REBENCH_PROBE("R29", "lab-ragdoll", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .description = "a limp body dropped on the ground with 17 solver settings: how deep it goes and how it shakes" }, ragdoll);

    REBENCH_PROBE("R29", "lab-hand", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "a held ball drawn at 90 frames a second with 17 solver settings: as the last step left it, as the engine moves it on, and between two steps",
        },
        hand);
}
