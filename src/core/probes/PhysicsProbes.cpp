// The physics prototype (src/core/physics/) in the game: its places are the game's own, one step a frame loses no time, the
// solver's numbers reach the world, and a body gets its own values back.

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

#include "Config.h"
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/physics/PhysicsScene.h"
#include "core/physics/PhysicsSites.h"
#include "core/physics/PhysicsTuning.h"
#include "core/physics/StepPlan.h"
#include "core/probe/Probe.h"

namespace re_bench::probe
{
    namespace
    {
        using namespace physics;

        constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;

        RE::hknpBSWorld* playerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            return world ? world->worldNP.get() : nullptr;
        }

        /**
         * The outcome of a probe that switched something: the config's settings are on again.
         */
        Step finish(Step outcome)
        {
            g_physicsTuning.apply(g_config.physics());
            return outcome;
        }

        Step sites(Context& ctx)
        {
            const auto steps = stepTimeChangedBy();
            const auto shown = shownPlaceChangedBy();
            ctx.note("the step's time", steps.empty() ? "the game's" : "changed by " + steps);
            ctx.note("where bodies are shown", shown.empty() ? "the game's" : "changed by " + shown);
            return steps.empty() && shown.empty() ? Step::pass() : Step::skip("another mod changed a place: see the notes");
        }

        /**
         * One step a frame for 300 frames, then the game's own again: by the step listener every update has a step, and the
         * steps take up all the time the game gave.
         */
        Step stepEachFrame(Context& ctx)
        {
            constexpr std::uint32_t FRAMES = 300;
            constexpr std::uint32_t SETTLING = 3;
            if (ctx.step() == 0) {
                auto settings = g_config.physics();
                settings.steps = StepMode::EachFrame;
                g_physicsTuning.apply(settings);
                if (const auto owner = g_physicsTuning.whyNot(StepMode::EachFrame); !owner.empty()) {
                    return finish(Step::skip("the steps are changed by " + owner));
                }
                return Step::next();
            }
            if (ctx.step() == SETTLING) {
                g_physicsTuning.meter.start(FRAMES, {});
            }
            if (ctx.step() <= SETTLING || g_physicsTuning.meter.isRunning()) {
                return Step::next();
            }
            const auto report = g_physicsTuning.meter.report();
            const auto& updates = report.updates;
            std::string counts;
            for (const auto& [count, times] : updates.updatesByStepCount) {
                counts += std::format("{} x {} ", times, count);
            }
            ctx.note("updates by steps", counts);
            ctx.note("step", std::format("{:.2f} ms on average, {:.2f} to {:.2f}", updates.step.average, updates.step.least, updates.step.most));
            ctx.note("time", std::format("{:.4f} s given, {:.4f} s stepped, {:.5f} ms lost", updates.frameTime, updates.steppedTime, updates.lostTime * 1000.0));
            ctx.note("an update", std::format("{:.0f} microseconds on average, p99 {:.0f}", updates.cost.average, updates.cost.percentile99));
            if (updates.updatesByStepCount.contains(0)) {
                return finish(Step::fail("an update had no step"));
            }
            const bool keepsTime = std::abs(updates.lostTime) < 0.0005;
            return finish(keepsTime ? Step::pass() : Step::fail("the steps don't take up the time the game gave"));
        }

        /**
         * The iterations and tau left in the player's world after an update: the prototype's, then the game's again.
         */
        Step solver(Context& ctx)
        {
            constexpr std::uint32_t SETTLING = 10;
            constexpr std::uint32_t MEASURED_FROM = 5;
            if (ctx.step() == 0) {
                auto settings = g_config.physics();
                settings.solver = true;
                settings.iterations = 9; // not what the game or a config would have
                settings.tau = 0.5F;
                g_physicsTuning.apply(settings);
                return Step::next();
            }
            // a step's numbers as its own update left them: with a mod that makes every step another length, the clock is a frame on
            if (ctx.step() % SETTLING == MEASURED_FROM) {
                g_physicsTuning.meter.start(1, {});
            }
            if (ctx.step() != SETTLING && ctx.step() != 2 * SETTLING) {
                return Step::next();
            }
            const auto last = g_physicsTuning.meter.report().updates.last;
            const auto iterations = last.iterations;
            const float tau = last.tau;
            const float step = last.step;
            if (step <= 0.0F) {
                return finish(Step::fail("no update was measured"));
            }
            ctx.note(ctx.step() == SETTLING ? "on" : "off", std::format("{} iterations at tau {:.3f}, steps of {:.2f} ms", iterations, tau, step * 1000.0F));
            if (ctx.step() == SETTLING) {
                if (const auto owner = g_physicsTuning.whyNoSolver(); !owner.empty()) {
                    return finish(Step::skip("the solver is changed by " + owner));
                }
                const auto wanted = solverFor(step, 9, 0.5F);
                if (iterations != wanted.iterations || !f4cf::common::fEqual(tau, wanted.tau, 0.01F)) {
                    return finish(Step::fail("the world's solver doesn't have the prototype's numbers"));
                }
                auto settings = g_config.physics();
                settings.solver = false;
                g_physicsTuning.apply(settings);
                return Step::next();
            }
            const auto game = gameSolver(step);
            const bool isGames = iterations == game.iterations && f4cf::common::fEqual(tau, game.tau, 0.01F);
            return finish(isGames ? Step::pass() : Step::fail("the game's own numbers didn't come back"));
        }

        struct NearState
        {
            RE::ObjectRefHandle handle;
            std::uint32_t switchedAt = 0;
            std::uint32_t backAt = 0;
            std::uint8_t quality = 0;
            std::uint16_t properties = 0;
        };

        /**
         * A stimpak of the probe's own beside the player gets quality 7 and stabilized motion properties, and has its own
         * quality and properties back once the switches are off.
         */
        Step nearBodies(Context& ctx)
        {
            constexpr std::uint32_t LOADING = 600;
            constexpr std::uint32_t SETTLING = 40;
            auto& state = ctx.state<NearState>();
            const auto end = [&](Step outcome) {
                if (const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                return finish(std::move(outcome));
            };
            if (ctx.step() == 0) {
                auto* stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(0x23736);
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                const RE::NiPoint3 ahead{ std::sin(player.data.angle.z) * 100.0F, std::cos(player.data.angle.z) * 100.0F, 90.0F };
                state.handle = stimpak ? f4cf::game::placeInWorld(*stimpak, player.data.location + ahead, 0.0F) : RE::ObjectRefHandle{};
                const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return finish(Step::fail("the stimpak wasn't placed"));
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = state.handle.get();
            auto* node = reference ? reference->Get3D() : nullptr;
            const auto* collision = node ? RE::bhkUtilFunctions::FindFirstCollisionObject(node) : nullptr;
            const auto id = collision ? collision->GetBodyId() : RE::hknpBodyId{ NO_BODY };
            auto* world = playerWorld();
            const RE::hknpMotion* motion = nullptr;
            std::uint8_t quality = 0;
            std::uint16_t properties = 0;
            float stabilization = 0.0F;
            if (world && id.value != NO_BODY) {
                const RE::hknpBSWorld::ReadLock lock{ *world };
                motion = world->GetBody(id).broadPhaseId != 0xFFFFFFFF ? world->GetBodyMotion(id) : nullptr;
                if (motion) {
                    quality = world->GetBody(id).qualityId;
                    properties = motion->motionPropertiesId;
                    stabilization = world->motionPropertiesLibrary->entries.elements[properties].pod.solverStabilizationSpeedThreshold;
                }
            }
            if (!motion) {
                if (node) {
                    RE::bhkWorld::Activate(node, true, true, true);
                }
                return ctx.step() < LOADING ? Step::next() : end(Step::fail("the stimpak's body didn't come into the world"));
            }
            if (state.switchedAt == 0) {
                state.quality = quality;
                state.properties = properties;
                state.switchedAt = ctx.step();
                auto settings = g_config.physics();
                settings.stabilizeNear = settings.highQualityNear = true;
                g_physicsTuning.apply(settings);
                return Step::next();
            }
            if (state.backAt == 0) {
                if (quality == 7 && properties != state.properties && stabilization > 0.0F) {
                    ctx.note("changed",
                        std::format("quality {} -> 7, motion properties {} -> {}, stabilized below {:.3f}", state.quality, state.properties, properties, stabilization));
                    ctx.note("bodies changed", std::to_string(g_physicsTuning.changedBodies()));
                    auto settings = g_config.physics();
                    settings.stabilizeNear = settings.highQualityNear = false;
                    g_physicsTuning.apply(settings);
                    state.backAt = ctx.step();
                    return Step::next();
                }
                return ctx.step() < state.switchedAt + SETTLING ? Step::next() : end(Step::fail(std::format("the body has quality {} and properties {}", quality, properties)));
            }
            if (quality == state.quality && properties == state.properties) {
                return end(Step::pass());
            }
            return ctx.step() < state.backAt + SETTLING
                       ? Step::next()
                       : end(Step::fail(std::format("quality {} and properties {} didn't go back to {} and {}", quality, properties, state.quality, state.properties)));
        }

        /**
         * Whether a pile that fell asleep was really at rest: woken again, with the game's own steps, its things stay where they
         * are when it was, and go on falling when they froze while they leaned. Three times with each setting; the numbers are
         * for the reader, since a pile falls differently each time.
         */
        Step pileRests(Context& ctx)
        {
            enum class Phase
            {
                Build,
                Load,
                Fall,
                Woken,
            };

            struct State
            {
                PhysicsScene scene;
                Phase phase = Phase::Build;
                std::size_t setting = 0;
                std::uint32_t round = 0;
                double seconds = 0.0; // of game time in the phase
                double slept = 0.0;
                std::vector<RE::NiPoint3> places;
                std::string found;
            };

            constexpr std::uint32_t ROUNDS = 3;
            constexpr double LONGEST = 15.0;
            constexpr double WATCHED = 3.0;
            static const std::array<std::pair<const char*, Settings>, 4> SETTINGS{ {
                { "game", {} },
                { "frame", { .steps = StepMode::EachFrame } },
                { "frame, solver", { .steps = StepMode::EachFrame, .solver = true } },
                { "frame, solver, timed sleep", { .steps = StepMode::EachFrame, .solver = true, .timedSleep = true } },
            } };
            auto& state = ctx.state<State>();
            const auto end = [&](Step outcome) {
                state.scene.clear();
                return finish(std::move(outcome));
            };
            const auto go = [&](const Phase phase) {
                state.phase = phase;
                state.seconds = 0.0;
                return Step::next();
            };
            if (state.phase != Phase::Build) {
                state.scene.onFrame();
                state.seconds += RE::bhkWorld::GetRawDeltaTime();
                if (state.scene.state() == PhysicsScene::State::Failed) {
                    return end(Step::fail(state.scene.problem()));
                }
            }
            switch (state.phase) {
            case Phase::Build:
                g_physicsTuning.apply(SETTINGS[state.setting].second);
                if (const auto problem = state.scene.build({ .pile = true, .chain = false, .held = false, .ragdoll = false }); !problem.empty()) {
                    return end(Step::fail(problem));
                }
                return go(Phase::Load);
            case Phase::Load:
                if (state.scene.state() != PhysicsScene::State::Ready) {
                    return Step::next();
                }
                state.scene.begin();
                return go(Phase::Fall);
            case Phase::Fall:
                if (!state.scene.isPileAsleep() || state.seconds < 0.2) {
                    if (state.seconds < LONGEST) {
                        return Step::next();
                    }
                    state.found += "never slept; ";
                    break;
                }
                state.slept = state.seconds;
                state.places = state.scene.pilePlaces();
                g_physicsTuning.apply({});
                state.scene.wakePile();
                return go(Phase::Woken);
            case Phase::Woken: {
                if (state.seconds < WATCHED) {
                    return Step::next();
                }
                float farthest = 0.0F;
                const auto places = state.scene.pilePlaces();
                for (std::size_t i = 0; i < places.size(); ++i) {
                    farthest = (std::max)(farthest, (places[i] - state.places[i]).Length());
                }
                state.found += std::format("slept after {:.1f} s, moved {:.1f} mm when woken; ", state.slept, farthest * 1000.0F / RE::HK_TO_BS_SCALE);
                break;
            }
            }
            state.scene.clear();
            if (++state.round == ROUNDS) {
                ctx.note(SETTINGS[state.setting].first, state.found);
                state.round = 0;
                state.found.clear();
                if (++state.setting == SETTINGS.size()) {
                    return end(Step::pass());
                }
            }
            return go(Phase::Build);
        }
    }

    REBENCH_PROBE("physics", "sites", Safety::Safe,
        {
            .kind = Kind::Hook,
            .description =
                "the places the physics prototype hooks are the game's own, or the prototype's: bhkWorld::SetDeltaTime with its call, and the two calls that place moving nodes",
        },
        sites);

    REBENCH_PROBE("physics", "step-each-frame", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "the prototype's one step a frame: no update without a step, and no time lost",
        },
        stepEachFrame);

    REBENCH_PROBE("physics", "solver", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 100,
            .description = "the prototype's iterations and tau in the player's world after an update, and the game's own again",
        },
        solver);

    REBENCH_PROBE("physics", "near-bodies", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "an own thing near the player gets body quality 7 and stabilized motion properties, and its own values back",
        },
        nearBodies);

    REBENCH_PROBE("physics", "pile-rests", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30000,
            .byName = true,
            .description = "whether a pile that fell asleep with each setting was really at rest: how far its things move when they are woken. Takes two minutes",
        },
        pileRests);
}
