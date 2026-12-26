// Round 29: when the game steps its physics and what it shows of it. bhkWorld::Update and hknpWorld::PredictBodyTransform are
// watched while the game runs; the members round 29 named are read in the player's world.

#include "R29_lab.h"

#include <mutex>

#include "core/game/Placing.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r29
{
    namespace
    {
        constexpr std::uint32_t FRAMES = 240;

        RE::hknpBSWorld* playerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            return world ? world->worldNP.get() : nullptr;
        }

        /**
         * What the two watches saw, on whatever thread the engine called from.
         */
        struct Seen
        {
            std::mutex lock;
            std::uint32_t updates = 0;
            std::uint32_t onMainThread = 0;
            std::uint32_t predictions = 0;
            std::uint32_t otherTime = 0; // than what is left over after the last step
            std::uint32_t judged = 0; // of bodies that don't turn
            std::uint32_t wrongPlace = 0;
            float farthest = 0.0F;
            std::string first;
        };

        Seen g_seen;
        std::uint32_t g_mainThread = 0;

        void onUpdate(const re::WatchCall& a_call)
        {
            const std::scoped_lock lock{ g_seen.lock };
            ++g_seen.updates;
            g_seen.onMainThread += a_call.thread == g_mainThread ? 1 : 0;
        }

        /**
         * A body that doesn't turn is shown where its speed takes it in the time that is left over.
         */
        void onPredict(const re::WatchCall& a_call)
        {
            const auto* world = reinterpret_cast<const RE::hknpWorld*>(a_call.args[0]);
            const RE::hknpBodyId id{ static_cast<std::uint32_t>(a_call.args[1]) };
            const auto* shown = reinterpret_cast<const RE::hkTransformf*>(a_call.args[3]);
            const float time = a_call.floats[0];
            const auto& body = world->GetBody(id);
            const auto* motion = world->GetBodyMotion(id);
            const std::scoped_lock lock{ g_seen.lock };
            ++g_seen.predictions;
            g_seen.otherTime += isNear(time, RE::bhkWorld::GetRemainderDeltaTime(), 0.00001F) ? 0 : 1;
            if (!motion || !shown || lengthOf(motion->angularVelocity) > 0.001F) {
                return;
            }
            const RE::hkVector4f moved{ shown->translation.x - body.translation[0], shown->translation.y - body.translation[1], shown->translation.z - body.translation[2] };
            const auto& speed = motion->linearVelocity;
            const RE::hkVector4f wanted{ speed.x * time, speed.y * time, speed.z * time };
            ++g_seen.judged;
            g_seen.farthest = (std::max)(g_seen.farthest, lengthOf(moved));
            if (lengthOf(minus(moved, wanted)) > 0.0005F + 0.02F * lengthOf(wanted)) {
                ++g_seen.wrongPlace;
                if (g_seen.first.empty()) {
                    g_seen.first = std::format("moved {:.5f} {:.5f} {:.5f}, speed {:.4f} {:.4f} {:.4f}, time {:.5f}", moved.x, moved.y, moved.z, speed.x, speed.y, speed.z, time);
                }
            }
        }

        struct Frames
        {
            std::uint32_t count = 0;
            std::uint32_t without = 0;
            std::vector<RE::ObjectRefHandle> dropped;
        };

        /**
         * Something of the probe's own that falls in front of the player.
         */
        void drop(Context& ctx, Frames& a_frames)
        {
            auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(0xA);
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            if (!pin) {
                return;
            }
            const RE::NiPoint3 ahead{ std::sin(player.data.angle.z) * 100.0F, std::cos(player.data.angle.z) * 100.0F, 200.0F };
            const auto handle = f4cf::game::placeInWorld(*pin, player.data.location + ahead, 0.0F);
            if (const auto made = handle.get()) {
                ctx.ownRef(made->GetFormID());
                a_frames.dropped.push_back(handle);
            }
        }

        Step framePhysics(Context& ctx)
        {
            auto& frames = ctx.state<Frames>();
            static auto& update = re::installWatch({ .binding = "bhkWorld::Update",
                .function = REL::RelocationID(1395106, 2277710).address(),
                .prologues = { "488BC4895010", "488BC4895010", "488BC4895010", "488BC4895010" } });
            static auto& predict = re::installWatch({ .binding = "hknpWorld::PredictBodyTransform",
                .function = REL::RelocationID(823517, 2255685).address(),
                .prologues = { "488BC448895808", "48895C2408", "48895C2408", "488BC448895808" },
                .shape = re::WatchShape::ThisIntFloat });
            if (!update.written() || !predict.written()) {
                return Step::fail("no watch: " + update.failure() + predict.failure());
            }
            if (ctx.step() == 0) {
                {
                    const std::scoped_lock lock{ g_seen.lock };
                    g_seen.updates = g_seen.onMainThread = g_seen.predictions = g_seen.otherTime = g_seen.judged = g_seen.wrongPlace = 0;
                    g_seen.farthest = 0.0F;
                    g_seen.first.clear();
                }
                g_mainThread = GetCurrentThreadId();
                update.setAfter(&onUpdate);
                predict.setAfter(&onPredict);
                drop(ctx, frames);
                return Step::next();
            }
            ++frames.count;
            frames.without += RE::bhkWorld::GetSubstepCount() == 0 ? 1 : 0;
            if (frames.count % 60 == 0 && frames.count < FRAMES) {
                drop(ctx, frames);
            }
            if (frames.count < FRAMES) {
                return Step::next();
            }
            for (const auto& handle : frames.dropped) {
                if (const auto made = handle.get()) {
                    ctx.destroyRef(made->GetFormID(), [&] {
                        f4cf::game::deleteReference(*made);
                    });
                }
            }
            update.setAfter(nullptr);
            predict.setAfter(nullptr);
            const std::scoped_lock lock{ g_seen.lock };
            ctx.note("the update",
                std::format("{} in {} frames, {} on the main thread; {} frames without a step", g_seen.updates, frames.count, g_seen.onMainThread, frames.without));
            ctx.note("bodies shown",
                std::format("{} times, {} with another time than what is left over; {} that don't turn: {} elsewhere than their speed takes them, moved on by {:.4f} at most {}",
                    g_seen.predictions,
                    g_seen.otherTime,
                    g_seen.judged,
                    g_seen.wrongPlace,
                    g_seen.farthest,
                    g_seen.first));
            if (g_seen.updates == 0) {
                return Step::fail("no update of a physics world was seen");
            }
            if (g_seen.predictions == 0) {
                return Step::skip("no moving object was near");
            }
            return g_seen.otherTime == 0 && g_seen.wrongPlace == 0 ? Step::pass() : Step::fail("moving bodies aren't shown where the time left over takes them");
        }

        /**
         * A falling and turning box asked for its place before the last step, halfway through it and now: PredictBodyTransform
         * with a time below 0 goes back through the step, which is all that interpolation needs.
         */
        Step predictBack(Context& ctx)
        {
            Lab lab(Setting{ .name = "game 1/60" });
            const auto box = lab.addBox({ 0.0F, 0.0F, 10.0F }, { 0.1F, 0.2F, 0.3F }, 2.0F);
            if (!lab.ready()) {
                return Step::skip("no world of the probe's own");
            }
            RE::hkVector4f linear{ 3.0F, -1.0F, 2.0F };
            RE::hkVector4f angular{ 1.0F, 4.0F, 2.0F };
            lab.world().SetBodyVelocity(box, linear, angular);
            const auto cornerAt = [&](const float a_time) {
                // three columns and the place, four floats each
                alignas(16) std::array<float, 16> shown{};
                lab.world().PredictBodyTransform(box, a_time, shown.data());
                return RE::hkVector4f{ shown[12] + shown[0] * 0.5F, shown[13] + shown[1] * 0.5F, shown[14] + shown[2] * 0.5F };
            };
            const auto cornerNow = [&] {
                return toWorld(lab.world().GetBody(box), { 0.5F, 0.0F, 0.0F });
            };
            for (int i = 0; i < 20; ++i) {
                lab.step();
            }
            const auto before = cornerNow();
            lab.step();
            const auto now = cornerNow();
            const RE::hkVector4f middle{ (before.x + now.x) / 2.0F, (before.y + now.y) / 2.0F, (before.z + now.z) / 2.0F };
            const float moved = lengthOf(minus(now, before));
            const float offNow = lengthOf(minus(cornerAt(0.0F), now));
            const float offMiddle = lengthOf(minus(cornerAt(-STEP / 2.0F), middle));
            const float offBefore = lengthOf(minus(cornerAt(-STEP), before));
            ctx.note("a corner", std::format("moved {:.5f} in the step; off by {:.6f} now, {:.6f} half a step back, {:.6f} a step back", moved, offNow, offMiddle, offBefore));
            const float allowed = moved * 0.03F;
            return moved > 0.02F && offNow < allowed && offMiddle < allowed && offBefore < allowed ? Step::pass()
                                                                                                   : Step::fail("a time below 0 doesn't go back through the last step");
        }

        /**
         * The world's managers read by the members named in this round, against what else says the same.
         */
        Step worldMembers(Context& ctx)
        {
            auto* world = playerWorld();
            if (!world) {
                return Step::skip("the player's cell has no physics world");
            }
            const RE::hknpBSWorld::ReadLock lock{ *world };
            std::string wrong;
            const auto check = [&](const std::string_view a_name, const bool a_right) {
                if (!a_right) {
                    wrong += std::string(a_name) + "; ";
                }
            };

            const auto* simulation = static_cast<const RE::hknpMultithreadedSimulation*>(world->simulation);
            const auto simulationClass = className(simulation);
            check("the simulation is " + simulationClass, simulationClass.find("hknpMultithreadedSimulation") != std::string::npos);
            check("a stage between two updates", simulation->stage == RE::hknpMultithreadedSimulation::Stage::kIdle);
            check("a task between two updates", !simulation->solverTask && !simulation->narrowPhaseTask);

            const auto* broadPhase = static_cast<const RE::hknpHybridBroadPhase*>(world->broadPhase);
            check("the broadphase's config is " + className(broadPhase->config.get()), className(broadPhase->config.get()).find("BroadPhaseConfig") != std::string::npos);
            check("the broadphase's layers", broadPhase->numLayers > 0 && broadPhase->numLayers <= 8);
            for (std::int32_t i = 0; i < 8; ++i) {
                check(std::format("the tree of layer {}", i), (broadPhase->trees[i] != nullptr) == (i < broadPhase->numLayers));
            }

            const auto* splitter = world->spaceSplitter;
            std::string cells;
            if (className(splitter).find("hknpDynamicSpaceSplitter") != std::string::npos) {
                const auto* dynamic = static_cast<const RE::hknpDynamicSpaceSplitter*>(splitter);
                std::int32_t sum = 0;
                for (const auto count : dynamic->numBodiesInCell) {
                    sum += count;
                    cells += std::format("{} ", count);
                }
                check("the splitter's bodies", sum == dynamic->numBodies);
            }

            const auto* filter = RE::bhkCollisionFilter::GetSingleton();
            std::string groupless;
            for (std::uint32_t i = 0; i < 64; ++i) {
                groupless += filter && filter->keepsNoSystemGroup[i] != 0 ? std::format("{} ", i) : "";
            }
            check("the next system group", filter && filter->nextSystemGroup <= 0xFFFF);

            ctx.note("broadphase", std::format("{} layers, {} pairs of layers", broadPhase->numLayers, broadPhase->layerPairs.size() / 2));
            ctx.note("bodies in each cell", cells);
            ctx.note("layers without a system group", groupless);
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }
    }

    REBENCH_PROBE("R29", "frame-physics", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "bhkWorld::Update watched for its thread, and moving bodies shown where their speed takes them in the time left over after the last step",
        },
        framePhysics);

    REBENCH_PROBE("R29", "havok-world-members", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .description = "the player's world: its simulation's stage and tasks, the broadphase's trees by layer, the splitter's cells, the filter's group numbers",
        },
        worldMembers);

    REBENCH_PROBE("R29", "predict-back", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "PredictBodyTransform with a time below 0 gives a body's place inside the last step: what a hook for interpolation needs",
        },
        predictBack);
}
