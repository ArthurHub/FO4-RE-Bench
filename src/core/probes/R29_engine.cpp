// Round 29: functions the engine calls itself, watched while the game runs, and those that need no scene, on a world and on
// objects of the probe's own.

#include "R29_lab.h"

#include <atomic>
#include <mutex>

#include "core/re/Watch.h"

namespace re_bench::probe::r29
{
    namespace
    {
        constexpr std::uint32_t FRAMES = 300;

        /**
         * What the watched calls had wrong, written on the physics' threads.
         */
        struct Wrong
        {
            std::mutex lock;
            std::string text;
            std::uint32_t count = 0;

            void add(const std::string& a_what)
            {
                const std::scoped_lock guard{ lock };
                ++count;
                if (text.size() < 400) {
                    text += a_what + "; ";
                }
            }
        };

        Wrong g_wrong;
        std::atomic<std::uint32_t> g_clippedTouches{ 0 };
        std::atomic<std::uint32_t> g_graphs{ 0 };
        std::atomic<std::uint32_t> g_narrowPhases{ 0 };
        std::atomic<std::uint32_t> g_solvers{ 0 };

        /**
         * A task of the world's simulation while its graph is out: counted when its class is the declared one.
         */
        void onTask(const std::string& a_class, const std::string_view a_declared, std::atomic<std::uint32_t>& a_count)
        {
            if (a_class.find(a_declared) != std::string::npos) {
                ++a_count;
            } else {
                g_wrong.add(std::format("the {} is a {}", a_declared, a_class));
            }
        }

        /**
         * Whether a step is of the game's world. A world a probe makes is a plain hknpWorld without the simulation's tasks.
         */
        bool isGameWorld(const std::uintptr_t a_world)
        {
            const auto name = className(reinterpret_cast<const void*>(a_world));
            if (name.find("hknpBSWorld") != std::string::npos) {
                return true;
            }
            if (name.find("hknpWorld") == std::string::npos) {
                g_wrong.add("a step of a " + name);
            }
            return false;
        }

        void onCollideTasks(const re::WatchCall& a_call)
        {
            const auto* input = reinterpret_cast<const RE::hknpStepInput*>(a_call.args[1]);
            const auto& graph = *reinterpret_cast<const RE::hkArray<std::array<std::uint64_t, 2>>*>(a_call.args[2]);
            const auto* solverData = reinterpret_cast<RE::hknpSolverData* const*>(a_call.args[3]);
            if (!isGameWorld(a_call.args[0])) {
                return;
            }
            if (!(input->deltaTime > 0.0F && input->deltaTime < 1.0F)) { // a mod can make it the whole time of a slow frame
                g_wrong.add(std::format("GenerateCollideTasks: a step of {} s", input->deltaTime));
            }
            if (graph.empty() == (*solverData == nullptr)) {
                g_wrong.add(std::format("GenerateCollideTasks: {} tasks, solver data {}", graph.size(), *solverData != nullptr));
            }
            const auto* world = reinterpret_cast<const RE::hknpWorld*>(a_call.args[0]);
            const auto* simulation = static_cast<const RE::hknpMultithreadedSimulation*>(world->simulation);
            if (simulation->narrowPhaseTask) {
                onTask(className(simulation->narrowPhaseTask.get()), "hknpNarrowPhaseTask", g_narrowPhases);
            }
            ++g_graphs;
        }

        void onSolveTasks(const re::WatchCall& a_call)
        {
            if (!isGameWorld(a_call.args[0])) {
                return;
            }
            const auto* solverData = *reinterpret_cast<RE::hknpSolverData* const*>(a_call.args[1]);
            const auto& graph = *reinterpret_cast<const RE::hkArray<std::array<std::uint64_t, 2>>*>(a_call.args[2]);
            if (graph.empty() != (solverData == nullptr)) {
                g_wrong.add(std::format("GenerateSolveTasks: {} tasks, solver data {}", graph.size(), solverData != nullptr));
            }
            const auto* world = reinterpret_cast<const RE::hknpWorld*>(a_call.args[0]);
            const auto* simulation = static_cast<const RE::hknpMultithreadedSimulation*>(world->simulation);
            if (simulation->solverTask) {
                onTask(className(simulation->solverTask.get()), "hknpSolverTask", g_solvers);
            }
        }

        void onFriction(const re::WatchCall& a_call)
        {
            const auto* cache = reinterpret_cast<const RE::hknpManifoldCollisionCache*>(a_call.args[0]);
            const auto* materialA = reinterpret_cast<const RE::hknpMaterial*>(a_call.args[1]);
            const auto* materialB = reinterpret_cast<const RE::hknpMaterial*>(a_call.args[2]);
            const float lower = (std::min)(materialA->dynamicFriction.ToFloat(), materialB->dynamicFriction.ToFloat());
            const float upper = (std::max)(materialA->dynamicFriction.ToFloat(), materialB->dynamicFriction.ToFloat());
            const float mixed = cache->dynamicFriction.ToFloat();
            // every policy gives something between the two; a hkHalf is 1/128 exact
            if (mixed < lower * 0.98F || mixed > upper * 1.02F) {
                g_wrong.add(std::format("SetFrictionAndRestitution: {} and {} gave {}", materialA->dynamicFriction.ToFloat(), materialB->dynamicFriction.ToFloat(), mixed));
            }
        }

        void onToi(const re::WatchCall& a_call)
        {
            const float toi = *reinterpret_cast<const float*>(a_call.args[1]);
            ++g_clippedTouches;
            if (!std::isfinite(toi)) {
                g_wrong.add("CalculateToi: not a number");
            }
        }

        void onCharacterVelocity(const re::WatchCall& a_call)
        {
            const auto owner = className(reinterpret_cast<const void*>(a_call.args[0]));
            if (owner.find("bhkCharacterRigidBody") == std::string::npos) {
                g_wrong.add("SetLinearVelocity: of a " + owner);
            }
        }

        void onNode(const re::WatchCall& a_call)
        {
            const auto node = className(reinterpret_cast<const void*>(a_call.args[0]));
            if (a_call.args[0] != 0 && node == "no RTTI") {
                g_wrong.add("a scene function: not an object with RTTI");
            }
        }

        void onWorld(const re::WatchCall& a_call)
        {
            const auto world = className(reinterpret_cast<const void*>(a_call.args[0]));
            if (world.find("hknp") == std::string::npos || world.find("World") == std::string::npos) {
                g_wrong.add("a world's function: of a " + world);
            }
        }

        void onSystemData(const re::WatchCall& a_call)
        {
            const auto data = className(reinterpret_cast<const void*>(a_call.args[0]));
            if (data.find("SystemData") == std::string::npos && data.find("RagdollData") == std::string::npos) {
                g_wrong.add("OptimizeInertias: of a " + data);
            }
        }

        void onEase(const re::WatchCall& a_call)
        {
            const auto action = className(reinterpret_cast<const void*>(a_call.args[0]));
            if (action.find("EaseConstraintsAction") == std::string::npos) {
                g_wrong.add("an easing of constraints: of a " + action);
            }
            onWorld({ .args = { a_call.args[1] } });
        }

        struct Watched
        {
            std::string_view name;
            REL::RelocationID id;
            std::array<std::string_view, 4> prologues;
            void (*after)(const re::WatchCall&);
        };

        /**
         * The functions the engine calls in play. The first two belong to every step; the others come when there is a cause: a
         * new contact, a clipped impulse, something moved, picked up or let go.
         */
        const std::array WATCHED{
            Watched{ "hknpWorld::GenerateCollideTasks", REL::RelocationID(1101628, 2255674), { "48895C2410", "48895C2410", "48895C2410", "48895C2410" }, &onCollideTasks },
            Watched{ "hknpWorld::GenerateSolveTasks",
                REL::RelocationID(635523, 2255675),
                { "405341564883EC28", "4053554883EC28", "4053554883EC28", "405341564883EC28" },
                &onSolveTasks },
            Watched{ "hknpManifoldCollisionCache::SetFrictionAndRestitution",
                REL::RelocationID(1352929, 2261651),
                { "0FBF42144C8BC9", "0FBF42144C8BC9", "0FBF42144C8BC9", "0FBF42144C8BC9" },
                &onFriction },
            Watched{ "hknpContactImpulseEvent::CalculateToi", REL::RelocationID(244845, 2257620), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" }, &onToi },
            Watched{ "bhkCharacterRigidBody::SetLinearVelocity",
                REL::RelocationID(660783, 2281011),
                { "48897C2420", "48896C2418", "48896C2418", "48897C2420" },
                &onCharacterVelocity },
            Watched{ "bhkWorld::UpdatePosition", REL::RelocationID(1580552, 2277724), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" }, &onNode },
            Watched{ "bhkUtilFunctions::SetLayerAndGroup", REL::RelocationID(9899, 2278106), { "4883EC2885D2", "4883EC2885D2", "4883EC2885D2", "4883EC2885D2" }, &onNode },
            Watched{ "bhkUtilFunctions::AttachCollisionObjects", REL::RelocationID(421544, 2278111), { "4055534154", "4055534154", "4055534154", "4055534154" }, &onNode },
            Watched{ "bhkUtilFunctions::DetachCollisionObjects", REL::RelocationID(539623, 2278112), { "4055534154", "4055534154", "4055534154", "4055534154" }, &onNode },
            Watched{ "bhkUtilFunctions::CalculateTotalCenterOfMass",
                REL::RelocationID(600660, 2278090),
                { "4883EC380F57C0", "4883EC380F57C0", "4883EC380F57C0", "4883EC380F57C0" },
                &onNode },
            Watched{ "hknpWorld::UpdateBodyCollisionCaches", REL::RelocationID(200956, 2255642), { "8954241053", "48895C2410", "48895C2410", "8954241053" }, nullptr },
            Watched{ "hknpWorld::ActivateBodiesInAabb16", REL::RelocationID(1063493, 2255698), { "488BC4534156", "488BC4534156", "488BC4534156", "488BC4534156" }, &onWorld },
            Watched{ "hknpWorld::ActivateFilteredBodiesInAabb16", REL::RelocationID(517821, 2255699), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" }, &onWorld },
            Watched{ "hknpWorld::InvalidateInactiveCachesForBodies", REL::RelocationID(1195124, 2255701), { "48895C2418", "48895C2418", "48895C2418", "48895C2418" }, &onWorld },
            Watched{ "hknpRagdollUtils::OptimizeInertias", REL::RelocationID(1432050, 2263286), { "F30F114C2410", "40534883EC70", "40534883EC70", "F30F114C2410" }, &onSystemData },
            Watched{ "hknpEaseConstraintsAction::LoosenConstraints",
                REL::RelocationID(1159472, 2260679),
                { "488BC2488D5130", "488BC2C74128000080BF", "488BC2C74128000080BF", "488BC2488D5130" },
                &onEase },
            Watched{ "hknpEaseConstraintsAction::RestoreConstraints",
                REL::RelocationID(893490, 2260680),
                { "0F57C0F30F115128", "0F57C0F30F115128", "0F57C0F30F115128", "0F57C0F30F115128" },
                &onEase },
            Watched{ "hkbnpRagdollInterface::GetOriginalMassOfBody",
                REL::RelocationID(1550916, 2258503),
                { "4C8B51180F57C0", "4C8B51180F57C0", "4C8B51180F57C0", "4C8B51180F57C0" },
                nullptr },
        };

        struct Frames
        {
            std::uint32_t count = 0;
        };

        std::array<re::Watch*, WATCHED.size()> g_watches{};

        /**
         * The calls so far, and what was wrong with them.
         */
        std::optional<Step> judgeCalls(Context& ctx)
        {
            for (std::size_t i = 0; i < WATCHED.size(); ++i) {
                ctx.note(std::string(WATCHED[i].name), std::format("{} calls", g_watches[i]->calls()));
            }
            const std::scoped_lock guard{ g_wrong.lock };
            if (g_wrong.count > 0) {
                return Step::fail(std::format("{} calls weren't as declared: {}", g_wrong.count, g_wrong.text));
            }
            return std::nullopt;
        }

        Step engineCalls(Context& ctx)
        {
            auto& watches = g_watches;
            auto& frames = ctx.state<Frames>();
            if (ctx.step() == 0) {
                std::string failed;
                for (std::size_t i = 0; i < WATCHED.size(); ++i) {
                    const auto& watched = WATCHED[i];
                    // GetOriginalMassOfBody gives a float
                    const auto shape = watched.name.ends_with("GetOriginalMassOfBody") ? re::WatchShape::FloatResult : re::WatchShape::Ints;
                    watches[i] = &re::installWatch({ .binding = watched.name, .function = watched.id.address(), .prologues = watched.prologues, .shape = shape });
                    if (!watches[i]->written()) {
                        failed += std::format("{}: {}; ", watched.name, watches[i]->failure());
                        continue;
                    }
                    watches[i]->clear();
                    watches[i]->setAfter(watched.after);
                }
                if (!failed.empty()) {
                    ctx.note("not watched", failed);
                }
                const std::scoped_lock guard{ g_wrong.lock };
                g_wrong.text.clear();
                g_wrong.count = 0;
                g_clippedTouches = 0;
                g_graphs = 0;
                g_narrowPhases = 0;
                g_solvers = 0;
                return Step::next();
            }
            if (++frames.count < FRAMES) {
                return Step::next();
            }
            // the handlers stay: R29/engine-calls-later judges what the rest of the session brings
            ctx.note("in a step",
                std::format("{} graphs for the first half, {} with a narrow phase task; {} solver tasks", g_graphs.load(), g_narrowPhases.load(), g_solvers.load()));
            if (const auto wrong = judgeCalls(ctx)) {
                return *wrong;
            }
            if (g_graphs > 0 && (g_narrowPhases == 0 || g_solvers == 0)) {
                return Step::fail("the simulation never had its tasks");
            }
            if (watches[0]->written() && watches[0]->calls() == 0) {
                return Step::skip("no step of a physics world in this time");
            }
            return Step::pass();
        }

        Step engineCallsLater(Context& ctx)
        {
            if (!g_watches[0]) {
                return Step::skip("R29/engine-calls hasn't run in this session");
            }
            const auto wrong = judgeCalls(ctx);
            return wrong ? *wrong : Step::pass();
        }

        // ---- on objects of the probe's own

        Step motionUtilities(Context& ctx)
        {
            Lab lab(Setting{ .name = "game 1/60" });
            const auto box = lab.addBox({ 1.0F, 2.0F, 10.0F }, { 0.1F, 0.2F, 0.4F }, 2.0F);
            if (!lab.ready()) {
                return Step::skip("no world of the probe's own");
            }
            auto& world = lab.world();
            const auto& body = world.GetBody(box);
            auto& motion = *world.GetBodyMotion(box);
            std::string wrong;
            const auto check = [&](const bool a_right, const std::string_view a_what) {
                if (!a_right) {
                    wrong += std::string(a_what) + "; ";
                }
            };
            const auto distance = [](const RE::hkVector4f& a_left, const RE::hkVector4f& a_right) {
                return lengthOf(minus(a_left, a_right));
            };

            motion.linearVelocity = { 3.0F, 0.0F, 0.0F, 0.0F };
            RE::hkAabb future{};
            RE::hknpMotionUtil::CalcFutureAabb(body, body.shape, motion, RE::hkSimdFloat32{ _mm_set1_ps(0.5F) }, &future);
            const RE::hkVector4f middle{ (future.min.x + future.max.x) / 2.0F, (future.min.y + future.max.y) / 2.0F, (future.min.z + future.max.z) / 2.0F };
            ctx.note("the box half a second on", std::format("its middle {:.3f} {:.3f} {:.3f}, {:.3f} wide", middle.x, middle.y, middle.z, future.max.x - future.min.x));
            check(distance(middle, { 2.5F, 2.0F, 10.0F }) < 0.05F && future.max.x - future.min.x > 0.19F, "CalcFutureAabb: elsewhere");

            RE::hknpMotionUtil::IntegrateMotionTransform({ 0.0F, 4.0F, 0.0F }, { 0.0F, 0.0F, 0.0F }, RE::hkSimdFloat32{ _mm_set1_ps(0.25F) }, &motion);
            check(distance(motion.position, { 1.0F, 3.0F, 10.0F }) < 0.001F, "IntegrateMotionTransform: the motion is elsewhere");
            check(distance(lab.at(box), { 1.0F, 2.0F, 10.0F }) < 0.001F, "the body followed its motion by itself");
            RE::hknpMotionUtil::UpdateBodyAfterMotionIntegration(&world, box);
            check(distance(lab.at(box), { 1.0F, 3.0F, 10.0F }) < 0.001F, "UpdateBodyAfterMotionIntegration: the body didn't follow");
            RE::hknpMotionUtil::IntegrateMotionTransform({ 0.0F, 0.0F, 4.0F }, { 0.0F, 0.0F, 0.0F }, RE::hkSimdFloat32{ _mm_set1_ps(0.25F) }, &motion);
            const RE::hkSimdFloat32 none{ _mm_setzero_ps() };
            world.SynchronizeBodiesFromMotion(box, none, none);
            ctx.note("the body after its motion was moved", std::format("{:.3f} {:.3f} {:.3f}", lab.at(box).x, lab.at(box).y, lab.at(box).z));
            check(distance(lab.at(box), { 1.0F, 3.0F, 11.0F }) < 0.001F, "SynchronizeBodiesFromMotion: the body didn't follow");

            world.bodyManager.SetBodyName(box, "R29 box");
            const auto& names = world.bodyManager.bodyNames;
            const auto index = static_cast<std::int32_t>(box.value);
            const char* name = index < static_cast<std::int32_t>(names.size()) ? names[index].c_str() : nullptr;
            check(name && std::string_view(name) == "R29 box", "SetBodyName: the name isn't there");
            world.bodyManager.SetBodyName(box, nullptr);
            lab.step();
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }

        /**
         * Two square floors of two triangles each, one of them a metre higher: a mesh that lives in the probe. Without a memory size
         * the engine doesn't count its references.
         */
        class Floors final : public RE::hknpExternMeshShapeGeometry
        {
        public:
            Floors()
            {
                memSizeAndRefCount = 0;
            }

            [[nodiscard]] std::int32_t GetNumTriangles() const override
            {
                return 4;
            }

            void GetTriangle(const std::int32_t a_index, RE::hkVector4f (&a_vertices)[3]) const override
            {
                ++asked;
                const float left = a_index < 2 ? -2.0F : 3.0F;
                const float height = a_index < 2 ? 0.0F : 1.0F;
                const RE::hkVector4f first{ left, -2.0F, height };
                const RE::hkVector4f last{ left + 4.0F, 2.0F, height };
                a_vertices[0] = first;
                a_vertices[1] = a_index % 2 == 0 ? RE::hkVector4f{ last.x, first.y, height } : last;
                a_vertices[2] = a_index % 2 == 0 ? last : RE::hkVector4f{ first.x, last.y, height };
            }

            [[nodiscard]] std::uint16_t GetTriangleShapeTag(std::int32_t) const override
            {
                return 0;
            }

            mutable std::uint32_t asked = 0;
        };

        Step ownMesh(Context& ctx)
        {
            Floors floors; // before the lab: its shape asks for them until it is gone
            Lab lab(Setting{ .name = "game 1/60" });
            if (!lab.ready()) {
                return Step::skip("no world of the probe's own");
            }
            auto* shape = RE::hknpExternMeshShape::Create(&floors);
            if (!shape) {
                return Step::fail("no shape");
            }
            const auto asked = floors.asked;
            const auto shapeClass = className(shape);
            lab.addFixed(shape);
            const auto low = lab.addBox({ 0.3F, 0.4F, 0.5F }, { 0.1F, 0.1F, 0.1F }, 1.0F);
            const auto high = lab.addBox({ 5.0F, 0.4F, 1.5F }, { 0.1F, 0.1F, 0.1F }, 1.0F);
            const auto beside = lab.addBox({ 2.5F, 0.4F, 0.5F }, { 0.1F, 0.1F, 0.1F }, 1.0F);
            if (!lab.ready()) {
                return Step::fail("no bodies");
            }
            for (int i = 0; i < 90; ++i) {
                lab.step();
            }
            ctx.note("the mesh", std::format("a {}, asked {} times when it was made and {} in all", shapeClass, asked, floors.asked));
            ctx.note("the boxes' heights", std::format("{:.3f} on the low floor, {:.3f} on the high one, {:.3f} between them", lab.at(low).z, lab.at(high).z, lab.at(beside).z));
            const bool right = asked >= 4 && isNear(lab.at(low).z, 0.1F, 0.03F) && isNear(lab.at(high).z, 1.1F, 0.03F) && lab.at(beside).z < -1.0F;
            return right ? Step::pass() : Step::fail("the boxes don't lie on the mesh as it is");
        }

        Step settings(Context& ctx)
        {
            std::string wrong;
            const auto check = [&](const bool a_right, const std::string_view a_what) {
                if (!a_right) {
                    wrong += std::string(a_what) + "; ";
                }
            };
            alignas(16) std::array<std::byte, sizeof(RE::hknpSolverInfo)> memory{};
            auto& info = *reinterpret_cast<RE::hknpSolverInfo*>(memory.data());
            info.SetMaxTimDistance(4.0F);
            const float there = _mm_cvtss_f32(info.distanceToLinearTim.real);
            const float back = _mm_cvtss_f32(info.linearTimToDistance.real);
            ctx.note("distances of up to 4", std::format("times {:.2f} and {:.8f}", there, back));
            check(isNear(there, 32767.0F / 4.0F, 1.0F) && isNear(there * back, 1.0F, 0.002F), "SetMaxTimDistance: other factors");

            RE::hknpBodyQuality quality{ .priority = 7, .supportedFlags = 0, .requestedFlags = 0xFF, .contactCachingRelativeMovementThreshold = 5.0F };
            quality.Initialize(1.0F);
            ctx.note("a new quality",
                std::format("priority {}, supported {:X}, requested {:X}, threshold {}",
                    quality.priority,
                    quality.supportedFlags,
                    quality.requestedFlags,
                    quality.contactCachingRelativeMovementThreshold));
            check(quality.priority == 0 && quality.requestedFlags == 0 && quality.supportedFlags != 0 && isNear(quality.contactCachingRelativeMovementThreshold, 0.1F),
                "hknpBodyQuality::Initialize");

            RE::hknpMotionProperties properties{};
            properties.SetPreset(RE::hknpMotionPropertiesId::Preset::DYNAMIC, GRAVITY, 1.0F);
            properties.SetAdvancedDeactivationParameters(0.1F, 0.75F, 0.25F, 2, 0.1F);
            ctx.note("the deactivation's thresholds", std::format("{} and {}", properties.pathingUpperThreshold, properties.pathingLowerThreshold));
            check(std::abs(properties.pathingUpperThreshold / 32767.0F - 0.75F) < 0.001F && std::abs(properties.pathingLowerThreshold / 32767.0F - 0.25F) < 0.001F,
                "SetAdvancedDeactivationParameters: other cosines");

            RE::hknpMaterial smooth;
            RE::hknpMaterial rough;
            smooth.dynamicFriction = smooth.staticFriction = RE::hkHalf::FromFloat(0.25F);
            rough.dynamicFriction = rough.staticFriction = RE::hkHalf::FromFloat(1.0F);
            alignas(16) std::array<std::byte, 0x40> cacheMemory{};
            auto& cache = *reinterpret_cast<RE::hknpManifoldCollisionCache*>(cacheMemory.data());
            std::string mixed;
            // the policies in their order: the geometric mean, the smaller, the larger
            constexpr std::array WANTED{ 0.5F, 0.25F, 1.0F };
            for (std::uint8_t policy = 0; policy < WANTED.size(); ++policy) {
                smooth.frictionCombinePolicy = static_cast<RE::hknpMaterial::CombinePolicy>(policy);
                rough.frictionCombinePolicy = static_cast<RE::hknpMaterial::CombinePolicy>(policy);
                cache.SetFrictionAndRestitution(smooth, rough);
                mixed += std::format("{} ", cache.dynamicFriction.ToFloat());
                check(isNear(cache.dynamicFriction.ToFloat(), WANTED[policy], 0.01F), std::format("SetFrictionAndRestitution: policy {}", policy));
            }
            ctx.note("frictions of 0.25 and 1", mixed);
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }
    }

    REBENCH_PROBE("R29", "engine-calls", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = FRAMES * 2,
            .description = "round 29's functions that the engine calls itself, for 300 frames: the step's two halves, friction, time of impact, the game's helpers" },
        engineCalls);

    REBENCH_PROBE("R29", "engine-calls-later", Safety::Safe,
        { .kind = Kind::Hook, .byName = true, .description = "the calls R29/engine-calls saw since it ran, and what was wrong with them: for the end of a full run" },
        engineCallsLater);

    REBENCH_PROBE("R29", "motion-utilities", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .description = "hknpMotionUtil moves a motion, and the body follows only when told to; a body's name" }, motionUtilities);

    REBENCH_PROBE("R29", "own-mesh", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .description = "a collision mesh whose triangles the probe hands out: boxes land on its two floors and fall between them" },
        ownMesh);

    REBENCH_PROBE("R29", "settings-functions", Safety::Safe,
        { .kind = Kind::Call, .description = "the setters of a solver info, a quality, motion properties and a contact's friction on objects of the probe's own" }, settings);
}
