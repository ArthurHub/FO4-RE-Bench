// Round 27, measured: how often the game steps its physics, what it sets the solver to, and which settings a step reads
// anew. The game's clock is watched at three frame rates; the rest runs in a physics world of the probe's own.

#include "R28_common.h"

#include <chrono>
#include <mutex>
#include <set>
#include <thread>

#include "core/re/Watch.h"

namespace re_bench::probe::r27_tuning
{
    namespace
    {
        using namespace r28;

        constexpr float FASTEST = 1.0F / 60.0F;
        constexpr float SLOWEST = 1.0F / 30.0F;

        /**
         * The solver iterations and tau that go with a substep of a length, as bhkWorld::ScaleSolverInfo works them out.
         */
        std::int32_t iterationsFor(const float a_substep)
        {
            return (std::max)(4, static_cast<std::int32_t>(4.0F / (FASTEST / a_substep) + 0.999F));
        }

        float tauFor(const float a_substep)
        {
            return 0.6F / (static_cast<float>(iterationsFor(a_substep)) * (FASTEST / a_substep) / 4.0F);
        }

        float valueOf(const RE::hkSimdFloat32& a_number)
        {
            return a_number.real.m128_f32[0];
        }

        // ---- the game's clock

        /**
         * What the starts of the steps of one world showed.
         */
        struct Seen
        {
            std::mutex lock;
            const RE::hknpWorld* world = nullptr;
            std::uint32_t steps = 0;
            std::uint32_t otherLength = 0;
            std::uint32_t otherIterations = 0;
            std::uint32_t otherTau = 0;
            std::uint32_t otherGravity = 0;
            std::uint32_t damped = 0;
            std::set<std::int32_t> iterations;
            float leastTau = 1.0E9F;
            float mostTau = 0.0F;
        };

        Seen g_seen;

        void onPreCollide(const re::WatchCall& a_call)
        {
            const auto* world = reinterpret_cast<const RE::hknpWorld*>(a_call.args[0]);
            const auto* input = reinterpret_cast<const RE::hknpStepInput*>(a_call.args[1]);
            const std::scoped_lock lock{ g_seen.lock };
            if (!world || world != g_seen.world) {
                return;
            }
            const auto& info = world->solverInfo;
            const float length = RE::bhkWorld::GetSubstepDeltaTime();
            ++g_seen.steps;
            g_seen.otherLength += isNear(input->deltaTime, length, 0.00001F) && isNear(valueOf(info.deltaTime), length, 0.00001F) ? 0 : 1;
            g_seen.otherIterations += info.numSteps == iterationsFor(length) ? 0 : 1;
            g_seen.otherTau += isNear(info.tau, tauFor(length), 0.005F) && isNear(info.frictionTau, info.tau / 2.0F, 0.005F) ? 0 : 1;
            g_seen.damped += isNear(valueOf(info.damping), 1.0F, 0.001F) ? 0 : 1;
            g_seen.otherGravity += isNear(info.globalAccelerationPerStep.z, world->gravity.z * length, 0.001F) ? 0 : 1;
            g_seen.iterations.insert(info.numSteps);
            g_seen.leastTau = (std::min)(g_seen.leastTau, info.tau);
            g_seen.mostTau = (std::max)(g_seen.mostTau, info.tau);
        }

        struct Phase
        {
            std::string_view name;
            std::uint32_t sleep; // added to each frame, in milliseconds
            std::uint32_t frames;
        };

        constexpr std::array<Phase, 3> PHASES{ { { "as it runs", 0, 300 }, { "slowed by 20 ms", 20, 120 }, { "slowed by 60 ms", 60, 90 } } };

        struct Clock
        {
            std::size_t phase = 0;
            std::uint32_t frame = 0;
            std::uint32_t substeps = 0;
            std::uint32_t mostSubsteps = 0;
            std::uint32_t without = 0;
            std::uint32_t otherCount = 0;
            std::uint32_t otherRest = 0;
            std::uint32_t otherBase = 0;
            float gameTime = 0.0F;
            float leastBase = 1.0F;
            float mostBase = 0.0F;
            float base = 0.0F;
            float rest = 0.0F;
            std::chrono::steady_clock::time_point start;
            std::string wrong;
        };

        RE::hknpBSWorld* playerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            return world ? world->worldNP.get() : nullptr;
        }

        /**
         * One frame's clock against the numbers of the frame before: the substeps that fit in the gathered time, at most 6,
         * the rest kept, and the base length 5 % longer, 0.5 % shorter, or at an end of its range.
         */
        void judgeFrame(Clock& a_clock)
        {
            const float length = RE::bhkWorld::GetSubstepDeltaTime();
            const float base = RE::bhkWorld::GetBaseSubstepDeltaTime();
            const float gathered = RE::bhkWorld::GetAccumulatedDeltaTime();
            const float delta = RE::bhkWorld::GetRawDeltaTime();
            const auto count = RE::bhkWorld::GetSubstepCount();
            const float fits = gathered / length;
            const auto whole = static_cast<std::uint32_t>((std::min)(fits, 6.0F));
            const bool atEdge = std::fabs(fits - std::round(fits)) < 0.001F;
            a_clock.substeps += count;
            a_clock.mostSubsteps = (std::max)(a_clock.mostSubsteps, count);
            a_clock.without += count == 0 ? 1 : 0;
            a_clock.gameTime += delta;
            a_clock.leastBase = (std::min)(a_clock.leastBase, base);
            a_clock.mostBase = (std::max)(a_clock.mostBase, base);
            a_clock.otherCount += count == whole || atEdge ? 0 : 1;
            if (a_clock.frame > 0) {
                a_clock.otherRest += isNear(gathered - delta, a_clock.rest, 0.0002F) ? 0 : 1;
                const float ratio = base / a_clock.base;
                const bool atEnd = isNear(base, FASTEST, 0.00001F) || isNear(base, SLOWEST, 0.00001F);
                a_clock.otherBase += atEnd || isNear(ratio, 1.05F, 0.0005F) || isNear(ratio, 0.995F, 0.0005F) ? 0 : 1;
            }
            a_clock.base = base;
            a_clock.rest = gathered - static_cast<float>(count) * length;
        }

        Step substeps(Context& ctx)
        {
            auto& clock = ctx.state<Clock>();
            auto* world = playerWorld();
            if (!world) {
                return Step::skip("the player's cell has no physics world");
            }
            static auto& start = re::installWatch({ .binding = "hknpWorld::PreCollide",
                .function = REL::RelocationID(1492137, 2255741).address(),
                .prologues = { "405641554883EC38", "405641554883EC38", "405641554883EC38", "405641554883EC38" } });
            if (!start.written()) {
                return Step::fail("no watch on hknpWorld::PreCollide: " + start.failure());
            }
            if (ctx.step() == 0) {
                start.setAfter(&onPreCollide);
                const std::scoped_lock lock{ g_seen.lock };
                g_seen.world = world;
            } else {
                judgeFrame(clock);
                ++clock.frame;
            }
            const auto& phase = PHASES[clock.phase];
            if (clock.frame <= 1) {
                clock.start = std::chrono::steady_clock::now();
                const std::scoped_lock lock{ g_seen.lock };
                g_seen.steps = g_seen.otherLength = g_seen.otherIterations = g_seen.otherTau = g_seen.otherGravity = g_seen.damped = 0;
                g_seen.iterations.clear();
                g_seen.leastTau = 1.0E9F;
                g_seen.mostTau = 0.0F;
            }
            if (clock.frame < phase.frames) {
                // what a mod would set between two frames; the next update has to write over it
                {
                    const RE::hknpBSWorld::WriteLock lock{ *world };
                    world->solverInfo.SetTauAndDamping(0.2F, 0.5F);
                    world->solverInfo.numSteps = 2;
                }
                if (phase.sleep > 0) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(phase.sleep));
                }
                return Step::next();
            }
            // the phase's end
            const float seconds = std::chrono::duration<float>(std::chrono::steady_clock::now() - clock.start).count();
            const auto frames = static_cast<float>(clock.frame);
            {
                const std::scoped_lock lock{ g_seen.lock };
                std::string iterations;
                for (const auto count : g_seen.iterations) {
                    iterations += std::format("{} ", count);
                }
                ctx.note(std::string(phase.name),
                    std::format("{:.1f} frames/s, {:.3f} substeps a frame, at most {}, {:.1f} % of the frames without one; base {:.5f} to {:.5f}, now {:.5f} after the multiplier; "
                                "iterations {}, tau {:.3f} to {:.3f}; {} steps started in the player's world",
                        frames / seconds,
                        static_cast<float>(clock.substeps) / frames,
                        clock.mostSubsteps,
                        100.0F * static_cast<float>(clock.without) / frames,
                        clock.leastBase,
                        clock.mostBase,
                        RE::bhkWorld::GetSubstepDeltaTime(),
                        iterations,
                        g_seen.leastTau,
                        g_seen.mostTau,
                        g_seen.steps));
                const auto odd = std::format("substeps {}, rest {}, base {}, step length {}, iterations {}, tau {}, damping {}, gravity {}",
                    clock.otherCount,
                    clock.otherRest,
                    clock.otherBase,
                    g_seen.otherLength,
                    g_seen.otherIterations,
                    g_seen.otherTau,
                    g_seen.damped,
                    g_seen.otherGravity);
                ctx.note(std::format("{}: not as read from the code", phase.name), odd);
                if (g_seen.steps == 0) {
                    clock.wrong += std::format("{}: no step of the player's world was seen; ", phase.name);
                }
                // High FPS Physics Fix sets the base length itself: the frame's time, outside the game's own range
                const bool isModded = hasFrameRateMod();
                if (isModded) {
                    ctx.note("base", "set by High FPS Physics Fix, not judged");
                }
                if (clock.otherCount + clock.otherRest + (isModded ? 0 : clock.otherBase) + g_seen.otherLength + g_seen.otherIterations + g_seen.otherTau + g_seen.damped +
                        g_seen.otherGravity >
                    0) {
                    clock.wrong += std::format("{}: {}; ", phase.name, odd);
                }
            }
            {
                const std::scoped_lock lock{ g_seen.lock };
                g_seen.steps = g_seen.otherLength = g_seen.otherIterations = g_seen.otherTau = g_seen.otherGravity = g_seen.damped = 0;
                g_seen.iterations.clear();
                g_seen.leastTau = 1.0E9F;
                g_seen.mostTau = 0.0F;
            }
            const auto next = clock.phase + 1;
            const auto wrong = clock.wrong;
            clock = Clock{ .phase = next, .wrong = wrong };
            if (next < PHASES.size()) {
                return Step::next();
            }
            {
                const std::scoped_lock lock{ g_seen.lock };
                g_seen.world = nullptr;
            }
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }

        // ---- what a step reads anew

        /**
         * What the probe's modifier saw of the contact in the last step.
         */
        struct Contact
        {
            std::uint32_t processed = 0;
            std::uint32_t created = 0;
            std::uint32_t solved = 0;
            std::set<std::int32_t> clipped;
            float friction = 0.0F;
        };

        Contact g_contact;

        void onNothing()
        {}

        std::uint32_t onCallbackMask(void*)
        {
            using Callback = RE::hknpModifierManager::Callback;
            return 1U << std::to_underlying(Callback::kManifoldCreatedOrDestroyed) | 1U << std::to_underlying(Callback::kManifoldProcess) |
                   1U << std::to_underlying(Callback::kPostContactSolve);
        }

        void onCreated(void*, RE::hknpSimulationThreadContext&, RE::hknpModifierSharedData&, RE::hknpCdBody&, RE::hknpCdBody&, RE::hknpModifier::ManifoldCreatedCallbackInput*)
        {
            ++g_contact.created;
        }

        void onProcess(void*, RE::hknpSimulationThreadContext&, RE::hknpModifierSharedData&, RE::hknpCdBody&, RE::hknpCdBody&, RE::hknpManifold* a_manifold)
        {
            ++g_contact.processed;
            g_contact.friction = a_manifold->collisionCache->dynamicFriction.ToFloat();
        }

        void onSolved(void*, RE::hknpSimulationThreadContext&, const RE::hknpModifier::ContactSolverCallbackInput& a_input, const RE::hkVector4f&, float)
        {
            ++g_contact.solved;
            g_contact.clipped.insert(a_input.wasClipped);
        }

        constexpr auto WATCHED = RE::hknpCollisionFlagsEnum::kUserFlag6;

        /**
         * Adds the probe's modifier for the pairs with a_body in them.
         */
        void addModifier(RE::hknpWorld& a_world, const RE::hknpBodyId a_body)
        {
            static std::array<const void*, 14> vtable{};
            vtable.fill(reinterpret_cast<const void*>(&onNothing));
            vtable[1] = reinterpret_cast<const void*>(&onCallbackMask);
            vtable[2] = reinterpret_cast<const void*>(&onCreated);
            vtable[3] = reinterpret_cast<const void*>(&onProcess);
            vtable[7] = reinterpret_cast<const void*>(&onSolved);
            static const void* object = vtable.data();
            a_world.EnableBodyFlags(a_body, std::to_underlying(WATCHED), std::to_underlying(RE::hknpWorld::RebuildCachesMode::kRebuild));
            a_world.modifierManager->AddModifier(WATCHED, reinterpret_cast<RE::hknpModifier*>(&object));
        }

        /**
         * The greatest gap in the joints of six balls that hang on each other and swing down, after a second with a_numSteps solver
         * steps, set after the world was made. Negative when the world or a joint isn't made.
         */
        float chainGap(const std::int32_t a_numSteps)
        {
            constexpr int LINKS = 6;
            OwnWorld own;
            if (!own.ready()) {
                return -1.0F;
            }
            auto& world = own.world();
            std::vector<RE::hknpBodyId> bodies{ own.addSphere({ 0.0F, 0.0F, 0.0F }, false) };
            std::vector<std::uint32_t> joints;
            for (int i = 1; i <= LINKS; ++i) {
                bodies.push_back(own.addSphere({ static_cast<float>(i) * 1.2F, 0.0F, 0.0F }, true));
                auto* data = RE::hkpBallAndSocketConstraintData::Create();
                if (!data) {
                    return -1.0F;
                }
                data->SetInWorldSpace(transformOf(world.GetBody(bodies[i - 1])), transformOf(world.GetBody(bodies[i])), { static_cast<float>(i) * 1.2F - 0.6F, 0.0F, 0.0F });
                RE::hknpConstraintCinfo info{};
                info.constraintData = data;
                info.bodyIdA = bodies[i - 1].value;
                info.bodyIdB = bodies[i].value;
                std::uint32_t id = NO_CONSTRAINT;
                world.CreateConstraint(&id, info);
                reinterpret_cast<RE::hkReferencedObject*>(data)->RemoveReference();
                joints.push_back(id);
            }
            if (std::ranges::find(joints, NO_CONSTRAINT) != joints.end()) {
                return -1.0F;
            }
            world.solverInfo.numSteps = a_numSteps;
            float greatest = 0.0F;
            for (int step = 0; step < 60; ++step) {
                own.step();
                for (int i = 1; i <= LINKS; ++i) {
                    const auto gap = minus(toWorld(world.GetBody(bodies[i - 1]), { 0.6F, 0.0F, 0.0F }), toWorld(world.GetBody(bodies[i]), { -0.6F, 0.0F, 0.0F }));
                    greatest = (std::max)(greatest, lengthOf(gap));
                }
            }
            world.DestroyConstraints(joints.data(), static_cast<std::int32_t>(joints.size()));
            return greatest;
        }

        Step liveSettings(Context& ctx)
        {
            OwnWorld own;
            if (!own.ready()) {
                return Step::skip("no world of the probe's own");
            }
            auto& world = own.world();
            // a ball that falls free: what gravity adds in each step
            const auto falling = own.addSphere({ 20.0F, 0.0F, 50.0F }, true);
            std::string falls;
            bool live = true;
            for (const float gravity : { -9.81F, -4.905F, 0.0F, 9.81F, -9.81F }) {
                const float before = world.GetBodyMotion(falling)->linearVelocity.z;
                world.gravity = { 0.0F, 0.0F, gravity };
                own.step();
                const float gained = world.GetBodyMotion(falling)->linearVelocity.z - before;
                falls += std::format("{:.3f} gives {:.4f}, ", gravity, gained);
                live = live && isNear(gained, gravity * STEP, 0.002F);
            }
            ctx.note("gravity, and the speed gained in that step", falls);
            if (!live) {
                return Step::fail("a step doesn't use the gravity that was set before it");
            }
            // a ball on another: how often a step solves the contact
            const auto ground = own.addSphere({ 0.0F, 0.0F, 0.0F }, false);
            const auto ball = own.addSphere({ 0.0F, 0.0F, 0.98F }, true);
            if (ground.value == NO_BODY || ball.value == NO_BODY) {
                return Step::fail("no bodies in the world of the probe's own");
            }
            addModifier(world, ball);
            own.step();
            std::string solves;
            const auto steps = world.solverInfo.numSteps;
            const auto microSteps = world.solverInfo.numMicroSteps;
            for (const auto& [numSteps, numMicroSteps] :
                std::array<std::pair<std::int32_t, std::int32_t>, 6>{ { { steps, microSteps }, { 8, 1 }, { 2, 1 }, { 4, 2 }, { 4, 3 }, { 1, 4 } } }) {
                world.solverInfo.numSteps = numSteps;
                world.solverInfo.numMicroSteps = numMicroSteps;
                g_contact = {};
                const auto countBefore = world.solverInfo.stepSolveCount;
                own.step();
                std::string seen;
                for (const auto clipped : g_contact.clipped) {
                    seen += std::format("{:X} ", static_cast<std::uint32_t>(clipped));
                }
                solves += std::format("{} x {}: {} callbacks, 1C {}, solve count {} to {}; ",
                    numSteps,
                    numMicroSteps,
                    g_contact.solved,
                    seen,
                    countBefore,
                    world.solverInfo.stepSolveCount);
            }
            world.solverInfo.numSteps = steps;
            world.solverInfo.numMicroSteps = microSteps;
            ctx.note("steps x micro steps", solves);

            // six balls hang on each other: the more steps, the less the joints give
            std::array<float, 3> gaps{};
            constexpr std::array<std::int32_t, 3> COUNTS{ 2, 4, 8 };
            for (std::size_t i = 0; i < COUNTS.size(); ++i) {
                gaps[i] = chainGap(COUNTS[i]);
            }
            ctx.note("a chain's greatest gap", std::format("{:.5f} with 2 steps, {:.5f} with 4, {:.5f} with 8", gaps[0], gaps[1], gaps[2]));
            return gaps[2] > 0.0F && gaps[0] > gaps[1] && gaps[1] > gaps[2] ? Step::pass() : Step::fail("more solver steps don't make the joints stiffer");
        }

        // ---- friction

        Step fixedFriction(Context& ctx)
        {
            OwnWorld own;
            if (!own.ready()) {
                return Step::skip("no world of the probe's own");
            }
            auto& world = own.world();
            const auto ground = own.addSphere({ 0.0F, 0.0F, 0.0F }, false);
            const auto ball = own.addSphere({ 0.0F, 0.0F, 0.98F }, true);
            if (ground.value == NO_BODY || ball.value == NO_BODY) {
                return Step::fail("no bodies in the world of the probe's own");
            }
            addModifier(world, ball);
            const auto id = world.GetBody(ball).materialId;
            auto& stored = *world.GetMaterial(id.value);
            // the friction of the pair's cache after steps in which the ball is moved, so that the contact is looked at again
            const auto run = [&] {
                g_contact = {};
                for (int i = 0; i < 4; ++i) {
                    RE::hkVector4f push{ 0.02F, 0.0F, -0.2F };
                    world.SetBodyLinearVelocity(ball, push);
                    own.step();
                }
                return g_contact.friction;
            };
            const float material = stored.dynamicFriction.ToFloat();
            const float first = run();
            const auto processed = g_contact.processed;
            // written into the material itself
            stored.dynamicFriction = RE::hkHalf::FromFloat(0.125F);
            const float written = run();
            const auto createdWritten = g_contact.created;
            const auto processedWritten = g_contact.processed;
            world.RebuildBodyCollisionCaches(ball);
            const float rebuilt = run();
            // through the library, which tells the world
            RE::hknpMaterial changed = stored;
            changed.dynamicFriction = RE::hkHalf::FromFloat(0.75F);
            world.materialLibrary->UpdateEntry(id, changed);
            const float updated = run();
            ctx.note("the pair's friction",
                std::format("{:.3f} of a material of {:.3f} ({} contacts looked at); {:.3f} after 0.125 was written into the material ({} looked at, {} new); {:.3f} after "
                            "RebuildBodyCollisionCaches; {:.3f} after UpdateEntry with 0.75",
                    first,
                    material,
                    processed,
                    written,
                    processedWritten,
                    createdWritten,
                    rebuilt,
                    updated));
            if (processed == 0 || processedWritten == 0) {
                return Step::fail("the contact wasn't looked at");
            }
            if (!isNear(first, material, 0.01F) || !isNear(written, material, 0.01F) || createdWritten != 0) {
                return Step::fail("a lasting contact follows the material that was written");
            }
            return isNear(rebuilt, 0.125F, 0.01F) && isNear(updated, 0.75F, 0.01F) ? Step::pass() : Step::fail("the rebuilt caches or UpdateEntry don't bring the new friction");
        }

        // ---- the world's collision filter

        Step collisionFilter(Context& ctx)
        {
            OwnWorld own;
            auto* filter = RE::bhkCollisionFilter::GetSingleton();
            if (!own.ready() || !filter) {
                return Step::skip("no world of the probe's own, or no filter of the game's");
            }
            auto& world = own.world();
            auto& manager = *world.modifierManager;
            const RE::hkRefPtr<RE::hknpCollisionFilter> before = manager.collisionFilter;
            const auto references = referencesOf(filter);
            // bit 14 of the filter info: collides with nothing, by the game's filter
            const auto ground = own.addSphere({ 0.0F, 0.0F, 0.0F }, false);
            const auto ball = own.addSphere({ 0.0F, 0.0F, 0.9F }, true);
            if (ground.value == NO_BODY || ball.value == NO_BODY) {
                return Step::fail("no bodies in the world of the probe's own");
            }
            const auto fall = [&] {
                for (int i = 0; i < 30; ++i) {
                    own.step();
                }
                return world.GetBody(ball).translation[2];
            };
            world.SetBodyCollisionFilterInfo(ball, 1U << 14, 0);
            const float rested = fall();
            manager.SetCollisionFilter(filter);
            const bool taken = manager.collisionFilter.get() == filter && referencesOf(filter) == references + 1;
            world.RebuildBodyCollisionCaches(ball);
            const float fallen = fall();
            manager.SetCollisionFilter(before.get());
            const bool back = manager.collisionFilter.get() == before.get() && referencesOf(filter) == references;
            ctx.note("the ball's height",
                std::format("{:.3f} on the other one, {:.3f} with a filter that lets it through; references {} to {}", rested, fallen, references, referencesOf(filter)));
            if (!taken || !back) {
                return Step::fail("SetCollisionFilter doesn't keep and give back a reference");
            }
            return rested > 0.8F && fallen < 0.5F ? Step::pass() : Step::fail("the world doesn't ask the filter that was set");
        }
    }

    REBENCH_PROBE("R27", "tuning-substeps", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description =
                "the physics clock at three frame rates: substeps a frame, the rest kept, the substep's length, and at each step's start the iterations, tau and gravity",
        },
        substeps);

    REBENCH_PROBE("R27", "tuning-live-settings", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "a world of the probe's own: gravity and the solver's iterations changed between steps, by a ball's speed and the calls of a modifier",
        },
        liveSettings);

    REBENCH_PROBE("R27", "tuning-friction", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "a world of the probe's own: a contact's friction after its material was written, after its caches were rebuilt, and after UpdateEntry",
        },
        fixedFriction);

    REBENCH_PROBE("R27", "havok-collision-filter", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "a world of the probe's own with the game's collision filter put in and out: a ball that may not collide falls through, and the references",
        },
        collisionFilter);
}
