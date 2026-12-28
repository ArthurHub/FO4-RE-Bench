// Round 27: Havok's runtime state and the functions that change it. Most of it runs in a physics world of the probe's own,
// single-threaded and never shown: the engine then calls a modifier, an event handler and signal functions of the probe's,
// and what they get is compared with the bodies the probe made.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::r27_havok
{
    namespace
    {
        constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;
        constexpr float STEP = 1.0F / 60.0F;
        constexpr std::uint8_t NEVER_RESTS = 0xFF;
        // the flag that picks the probe's modifier: one of Havok's user flags, which the game's modifiers leave alone
        constexpr auto MODIFIED = RE::hknpCollisionFlagsEnum::kUserFlag6;

        bool isNear(const float a_left, const float a_right, const float a_epsilon = 0.001F)
        {
            return common::fEqual(a_left, a_right, a_epsilon);
        }

        std::string className(const void* a_object)
        {
            const auto name = a_object ? re::rttiName(a_object) : std::nullopt;
            return name ? name->decorated : std::string("no RTTI");
        }

        RE::hkBlockStreamAllocator* persistentAllocator()
        {
            static const REL::Relocation<RE::hkBlockStreamAllocator**> at{ REL::RelocationID(309444, 2704745) };
            return *at.get();
        }

        RE::hkBlockStreamAllocator* stepAllocator()
        {
            static const REL::Relocation<RE::hkBlockStreamAllocator**> at{ REL::RelocationID(90125, 2704744) };
            return *at.get();
        }

        /**
         * A single-threaded world of the probe's own, freed with all in it when it goes out of scope.
         */
        class OwnWorld
        {
        public:
            OwnWorld()
            {
                using CinfoCtor = void (*)(RE::hknpWorldCinfo*);
                static const REL::Relocation<CinfoCtor> cinfoCtor{ REL::RelocationID(957170, 2257390) };
                const auto* router = RE::hkMemoryRouter::GetInstancePtr();
                if (!router || !router->heap || !persistentAllocator() || !stepAllocator()) {
                    return;
                }
                _cinfo = reinterpret_cast<RE::hknpWorldCinfo*>(_cinfoMemory.data());
                cinfoCtor(_cinfo);
                _cinfo->bodyBufferCapacity = 256;
                _cinfo->motionBufferCapacity = 256;
                _cinfo->constraintBufferCapacity = 64;
                _cinfo->persistentStreamAllocator = persistentAllocator();
                _cinfo->simulationType = RE::hknpWorldCinfo::SimulationType::kSingleThreaded;
                _cinfo->gravity = { 0.0F, 0.0F, -9.81F, 0.0F };
                _cinfo->broadPhaseAabb.min = { -100.0F, -100.0F, -100.0F, 0.0F };
                _cinfo->broadPhaseAabb.max = { 100.0F, 100.0F, 100.0F, 0.0F };
                _cinfo->applyUnitScaleToStaticConstants = false;
                _memory = router->heap->BlockAlloc(MEMORY);
                if (_memory) {
                    std::memset(_memory, 0, MEMORY);
                    _world = ::new (_memory) RE::hknpWorld(*_cinfo);
                    _sphere = RE::hknpSphereShape::CreateSphereShape({ 0.0F, 0.0F, 0.0F, 0.0F }, 0.5F);
                }
            }

            ~OwnWorld()
            {
                if (_world) {
                    _world->RE::hknpWorld::~hknpWorld();
                }
                if (_memory) {
                    RE::hkMemoryRouter::GetInstance().heap->BlockFree(_memory, MEMORY);
                }
                if (_sphere) {
                    _sphere->RemoveReference();
                }
                if (_cinfo) {
                    std::destroy_at(_cinfo);
                }
            }

            OwnWorld(const OwnWorld&) = delete;
            OwnWorld& operator=(const OwnWorld&) = delete;

            [[nodiscard]] bool ready() const
            {
                return _world && _sphere;
            }

            [[nodiscard]] RE::hknpWorld& world() const
            {
                return *_world;
            }

            /**
             * A sphere of radius 0.5 at (a_x, 0, a_z): static, or dynamic with a mass of 1.
             */
            RE::hknpBodyId addSphere(const float a_x, const float a_z, const bool a_dynamic)
            {
                RE::hknpBodyCinfo info;
                info.shape = _sphere;
                info.userData = 0;
                info.position = { a_x, 0.0F, a_z, 0.0F };
                info.motionId = RE::hknpMotionId{ 0 };
                if (a_dynamic) {
                    RE::hknpMotionCinfo motion;
                    motion.inverseMass = 1.0F;
                    motion.centerOfMassWorld = { a_x, 0.0F, a_z, 0.0F };
                    info.motionId = _world->CreateMotion(motion);
                }
                return _world->CreateBody(info, std::to_underlying(RE::hknpWorld::AdditionMode::kAddBodyNow));
            }

            /**
             * One step of 1/60 s on this thread.
             */
            void step()
            {
                RE::hknpStepInput input{};
                input.deltaTime = STEP;
                input.stepLocalStreamAllocator = stepAllocator();
                input.numThreads = 1;
                void* collided = nullptr;
                _world->StepCollide(input, nullptr, collided);
                auto* solverData = static_cast<RE::hknpSolverData*>(collided);
                if (solverData) {
                    _world->StepSolve(solverData, nullptr);
                }
            }

        private:
            static constexpr std::int32_t MEMORY = 0x800;

            alignas(16) std::array<std::byte, sizeof(RE::hknpWorldCinfo)> _cinfoMemory{};
            RE::hknpWorldCinfo* _cinfo = nullptr;
            void* _memory = nullptr;
            RE::hknpWorld* _world = nullptr;
            RE::hknpSphereShape* _sphere = nullptr;
        };

        /**
         * What a world's own parts say of each other, for the game's world and for the probe's. Empty when all is right.
         */
        std::string judgeWorld(Context& ctx, RE::hknpWorld& a_world)
        {
            const auto* set = reinterpret_cast<RE::hknpDefaultModifierSet*>(a_world.defaultModifierSet);
            const auto* modifiers = a_world.modifierManager;
            if (!set || !modifiers || !a_world.eventDispatcher || !a_world.spaceSplitter || !a_world.collisionCacheManager) {
                return "the world misses a part";
            }
            if (a_world.eventDispatcher->world != &a_world) {
                return "the event dispatcher's world is another";
            }
            if (a_world.deactivationManager && a_world.deactivationManager->world != &a_world) {
                return "the deactivation manager's world is another";
            }
            if (a_world.actionManager && a_world.actionManager->world != &a_world) {
                return "the action manager's world is another";
            }
            // Havok's own set: its members' classes by RTTI, and the manager's pointers into it
            const std::array<std::pair<const void*, std::string_view>, 20> members{ {
                { &set->manifoldEventCreator, "hknpManifoldEventCreator" },
                { &set->contactImpulseEventCreator, "hknpContactImpulseEventCreator" },
                { &set->contactImpulseClippedEventCreator, "hknpContactImpulseClippedEventCreator" },
                { &set->constraintForceEventCreator, "hknpConstraintForceEventCreator" },
                { &set->constraintForceExceededEventCreator, "hknpConstraintForceExceededEventCreator" },
                { &set->neighborWeldingModifier, "hknpNeighborWeldingModifier" },
                { &set->motionWeldingModifier, "hknpMotionWeldingModifier" },
                { &set->triangleWeldingModifier, "hknpTriangleWeldingModifier" },
                { &set->restitutionModifier, "hknpRestitutionModifier" },
                { &set->softContactModifier, "hknpSoftContactModifier" },
                { &set->triggerModifier, "hknpTriggerModifier" },
                { &set->surfaceVelocityModifier, "hknpSurfaceVelocityModifier" },
                { &set->massChangerModifier, "hknpMassChangerModifier" },
                { &set->shapeKeyArrayCacheDetector, "hknpShapeKeyArrayCacheCdDetector" },
                { &set->setShapeKeyADetector, "hknpSetShapeKeyACdDetector" },
                { &set->convexConvexDetector, "hknpConvexConvexCollisionDetector" },
                { &set->convexCompositeDetector, "hknpConvexCompositeCollisionDetector" },
                { &set->compositeCompositeDetector, "hknpCompositeCompositeCollisionDetector" },
                { &set->signedDistanceFieldDetector, "hknpSignedDistanceFieldCollisionDetector" },
                { &set->triggerDetector, "hknpTriggerCollisionDetector" },
            } };
            for (const auto& [member, name] : members) {
                if (const auto found = className(member); found.find(name) == std::string::npos) {
                    return std::format("hknpDefaultModifierSet has a {} where {} should be", found, name);
                }
            }
            if (static_cast<const void*>(modifiers->neighborWelding) != &set->neighborWeldingModifier ||
                static_cast<const void*>(modifiers->motionWelding) != &set->motionWeldingModifier ||
                static_cast<const void*>(modifiers->triangleWelding) != &set->triangleWeldingModifier) {
                return "the manager's welding modifiers aren't the default set's";
            }
            std::uint32_t detectors = 0;
            for (const auto* detector : modifiers->collisionDetectors) {
                if (detector && className(detector).find("Detector") == std::string::npos) {
                    return "a collision detector is a " + className(detector);
                }
                detectors += detector ? 1 : 0;
            }
            for (const auto* solver : modifiers->constraintSolvers) {
                if (solver && className(solver).find("Solver") == std::string::npos) {
                    return "a constraint solver is a " + className(solver);
                }
            }
            std::string counts;
            for (const auto& callback : modifiers->modifiers) {
                if (callback.numEntries < 0 || callback.numEntries > 8) {
                    return std::format("a callback has {} modifiers", callback.numEntries);
                }
                std::uint32_t flags = 0;
                for (std::int32_t i = 0; i < callback.numEntries; ++i) {
                    if (className(callback.entries[i].modifier) == "no RTTI") {
                        return "a modifier entry has no object";
                    }
                    flags |= callback.entries[i].flags.underlying();
                }
                if (flags != callback.anyFlags.underlying()) {
                    return std::format("anyFlags {:#x}, the entries' flags {:#x}", callback.anyFlags.underlying(), flags);
                }
                counts += std::format("{} ", callback.numEntries);
            }
            ctx.note("modifiers per callback", counts);
            ctx.note("collision detectors", std::to_string(detectors));
            ctx.note("space splitter", std::format("{}, {} cells, {} links", className(a_world.spaceSplitter), a_world.spaceSplitter->numCells, a_world.spaceSplitter->numLinks));
            return a_world.spaceSplitter->numCells > 0 ? std::string() : "the space splitter has no cells";
        }

        /**
         * The physics world of the player's cell, or nullptr.
         */
        RE::bhkWorld* playerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* bhk = cell ? cell->GetbhkWorld() : nullptr;
            return bhk && bhk->worldNP ? bhk : nullptr;
        }

        // ---- the game's own world

        Step gameWorld(Context& ctx)
        {
            auto* bhk = playerWorld();
            if (!bhk) {
                return Step::skip("the player's cell has no physics world");
            }
            if (RE::bhkWorld::GetBaseSubstepDeltaTime() < 0.0001F && ctx.step() < 60) {
                return Step::next(); // 0 while a message box stops the time
            }
            auto& world = *bhk->worldNP;
            const RE::hknpBSWorld::WriteLock lock{ world };
            if (const auto wrong = judgeWorld(ctx, world); !wrong.empty()) {
                return Step::fail(wrong);
            }
            if (world.modifierManager->collisionFilter.get() != RE::bhkCollisionFilter::GetSingleton()) {
                return Step::fail("the modifier manager's collision filter isn't bhkCollisionFilter's singleton");
            }
            // a sleeping body's index is its island, which has the body in its list
            const auto& manager = *world.deactivationManager;
            std::uint32_t sleeping = 0;
            for (std::uint32_t i = 0; i <= world.bodyManager.peakBodyIndex; ++i) {
                const auto& body = world.GetBody(RE::hknpBodyId{ i });
                if (body.bodyId.value != i || body.broadPhaseId == 0xFFFFFFFF || body.motionIndex == 0 ||
                    (body.flags & std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive)) != 0) {
                    continue;
                }
                const auto index = body.indexIntoActiveListOrDeactivatedIslandId;
                const auto* island = index < static_cast<std::uint32_t>(manager.deactivatedIslands.size()) ? manager.deactivatedIslands[index] : nullptr;
                if (!island) {
                    return Step::fail(std::format("sleeping body {} names island {}, which isn't there", i, index));
                }
                if (island->islandId != index || std::ranges::none_of(island->bodyIds, [i](const auto a_id) {
                        return a_id.value == i;
                    })) {
                    return Step::fail(std::format("island {} (its own ID {}) doesn't have body {}", index, island->islandId, i));
                }
                ++sleeping;
            }
            ctx.note("sleeping bodies found in their islands", std::to_string(sleeping));
            const float base = RE::bhkWorld::GetBaseSubstepDeltaTime();
            ctx.note("substep", std::format("base {:.5f}, with the multiplier {:.5f}, {} this frame", base, RE::bhkWorld::GetSubstepDeltaTime(), RE::bhkWorld::GetSubstepCount()));
            if (GetModuleHandleW(L"HighFPSPhysicsFix.dll")) {
                // it sets the base length itself, to the frame's time
                ctx.note("base", "set by High FPS Physics Fix, not judged");
            } else if (base < 1.0F / 60.0F - 0.0001F || base > 1.0F / 30.0F + 0.0001F) {
                return Step::fail(std::format("the base substep is {}, outside 1/60 to 1/30", base));
            }
            return sleeping > 0 ? Step::pass() : Step::skip("no body sleeps here; the rest holds");
        }

        // ---- the solver's settings

        Step solverSettings(Context& ctx)
        {
            auto* bhk = playerWorld();
            if (!bhk) {
                return Step::skip("the player's cell has no physics world");
            }
            auto& info = bhk->worldNP->solverInfo;
            // values of the probe's own, which ScaleSolverInfo has to replace by those of the substep
            bool set = false;
            {
                const RE::hknpBSWorld::WriteLock lock{ *bhk->worldNP };
                info.SetTauAndDamping(0.3F, 0.9F);
                info.numSteps = 2;
                set = isNear(info.tau, 0.3F) && isNear(info.frictionTau, 0.15F) && isNear(info.dampDivTau, 3.0F, 0.01F) && isNear(info.tauDivDamp, 0.3333F, 0.01F);
                ctx.note("SetTauAndDamping(0.3, 0.9)",
                    std::format("tau {}, friction tau {}, damping / tau {}, tau / damping {}", info.tau, info.frictionTau, info.dampDivTau, info.tauDivDamp));
            }
            // it takes the lock itself
            bhk->ScaleSolverInfo();
            const float ratio = STEP / RE::bhkWorld::GetSubstepDeltaTime();
            const auto steps = (std::max)(4, static_cast<std::int32_t>(4.0F / ratio + 0.999F));
            const float tau = 0.6F / (static_cast<float>(steps) * ratio / 4.0F);
            ctx.note("ScaleSolverInfo", std::format("{} iterations, tau {}; by the substep {} and {}", info.numSteps, info.tau, steps, tau));
            if (!set) {
                return Step::fail("SetTauAndDamping doesn't set the fields that follow from it");
            }
            return info.numSteps == steps && isNear(info.tau, tau, 0.01F) ? Step::pass() : Step::fail("ScaleSolverInfo sets other values than the substep's");
        }

        // ---- contacts in the probe's own world

        /**
         * What the engine gave the probe's modifier and handlers in a step.
         */
        struct Heard
        {
            RE::hknpWorld* world = nullptr;
            std::array<std::uint32_t, 2> bodies{ NO_BODY, NO_BODY };
            std::uint32_t created = 0;
            std::uint32_t processed = 0;
            std::uint32_t impulses = 0;
            std::uint32_t steps = 0;
            std::int32_t points = 0; // of the last manifold processed
            std::string manifold;
            std::string range;
            std::string wrong;

            void expect(const bool a_right, const std::string_view a_what)
            {
                if (!a_right && wrong.empty()) {
                    wrong = a_what;
                }
            }

            [[nodiscard]] bool isPair(const std::uint32_t a_first, const std::uint32_t a_second) const
            {
                return (a_first == bodies[0] && a_second == bodies[1]) || (a_first == bodies[1] && a_second == bodies[0]);
            }
        };

        Heard g_heard;

        void judgePair(const RE::hknpSimulationThreadContext& a_context, const RE::hknpModifierSharedData& a_shared, const RE::hknpCdBody& a_bodyA, const RE::hknpCdBody& a_bodyB)
        {
            auto& world = *g_heard.world;
            g_heard.expect(a_context.world == &world && a_context.modifierManager == world.modifierManager, "the thread context has another world or modifier manager");
            g_heard.expect(a_context.materials == world.GetMaterial(0) && a_context.numMaterials == world.GetMaterialCount(),
                "the thread context's materials aren't the library's");
            g_heard.expect(world.simulationContext && &world.simulationContext->threadContexts[0] == &a_context, "the context isn't the simulation context's first");
            g_heard.expect(world.simulationContext && world.simulationContext->numThreads == 1 && world.simulationContext->numExtraThreads == 0,
                "the simulation context has other thread counts");
            g_heard.expect(a_shared.solverInfo == &world.solverInfo && a_shared.spaceSplitter == world.spaceSplitter, "the shared data has another solver info or space splitter");
            for (const auto* side : { &a_bodyA, &a_bodyB }) {
                const auto id = side->body->bodyId;
                g_heard.expect(side->body == &world.GetBody(id) && side->motion == world.GetBodyMotion(id), "a hknpCdBody has another body or motion");
                g_heard.expect(side->material == world.GetMaterial(side->body->materialId.value) && side->shapeKey == 0xFFFFFFFF, "a hknpCdBody has another material or shape key");
            }
            g_heard.expect(g_heard.isPair(a_bodyA.body->bodyId.value, a_bodyB.body->bodyId.value), "the pair isn't the probe's");
        }

        void onDestruct(void*, std::uint32_t)
        {}

        /**
         * The callbacks the probe's modifier wants: created or destroyed, and process.
         */
        std::uint32_t onCallbackMask(void*)
        {
            using Callback = RE::hknpModifierManager::Callback;
            return 1U << std::to_underlying(Callback::kManifoldCreatedOrDestroyed) | 1U << std::to_underlying(Callback::kManifoldProcess);
        }

        void onManifoldCreated(void*, RE::hknpSimulationThreadContext& a_context, RE::hknpModifierSharedData& a_shared, RE::hknpCdBody& a_bodyA, RE::hknpCdBody& a_bodyB,
            RE::hknpModifier::ManifoldCreatedCallbackInput* a_input)
        {
            ++g_heard.created;
            judgePair(a_context, a_shared, a_bodyA, a_bodyB);
            const auto* cache = a_input->collisionCache;
            if (!cache) {
                g_heard.expect(false, "the created callback has no collision cache");
                return;
            }
            g_heard.expect(g_heard.isPair(cache->bodyIds[0].value, cache->bodyIds[1].value), "the collision cache has other bodies");
            // the same material on both: friction by sqrt(a * b), so the material's own
            const auto* material = a_bodyA.material;
            const float dynamicFriction = cache->dynamicFriction.ToFloat();
            g_heard.manifold += std::format("friction {:.3f} + {:.3f} (the material's {:.3f} and {:.3f}), flags {:#x}; ",
                dynamicFriction,
                cache->staticFrictionExtra.ToFloat(),
                material->dynamicFriction.ToFloat(),
                material->staticFriction.ToFloat(),
                cache->flags.underlying());
            g_heard.expect(isNear(dynamicFriction, material->dynamicFriction.ToFloat(), 0.01F), "the cache's friction isn't the material's");
            g_heard.expect((cache->flags.underlying() & std::to_underlying(MODIFIED)) != 0, "the cache's flags don't have the bodies'");
        }

        void onManifoldProcess(void*, RE::hknpSimulationThreadContext& a_context, RE::hknpModifierSharedData& a_shared, RE::hknpCdBody& a_bodyA, RE::hknpCdBody& a_bodyB,
            RE::hknpManifold* a_manifold)
        {
            ++g_heard.processed;
            judgePair(a_context, a_shared, a_bodyA, a_bodyB);
            const auto& points = a_manifold->points;
            g_heard.points = static_cast<std::int32_t>(points.numPoints);
            if (g_heard.processed == 1) {
                g_heard.manifold += std::format("{} points, normal z {:.3f}, distance {:.4f}", points.numPoints, points.normal.z, points.minDistance);
            }
            g_heard.expect(points.numPoints >= 1 && points.numPoints <= 4 && isNear(std::fabs(points.normal.z), 1.0F, 0.01F),
                "the manifold of two spheres one above the other isn't upright");
            g_heard.expect(isNear(a_manifold->massFactorA.w, 1.0F) && isNear(a_manifold->massFactorB.w, 1.0F), "the mass factors aren't 1");
            g_heard.expect(a_manifold->collisionCache && a_manifold->collisionCache->numPoints <= 4, "the manifold has no cache");
        }

        void onNothing()
        {}

        void onContactImpulse(const RE::hknpEventHandlerInput& a_input, const RE::hknpEvent& a_event)
        {
            ++g_heard.impulses;
            const auto& event = static_cast<const RE::hknpContactImpulseEvent&>(a_event);
            g_heard.expect(a_input.world == g_heard.world, "the handler's world is another");
            // after the solve the dispatcher has neither
            g_heard.expect(!a_input.solverData && !a_input.threadContext, "a contact impulse came with solver data or a thread context");
            g_heard.expect(g_heard.isPair(event.bodyIds[0].value, event.bodyIds[1].value), "the event's bodies aren't the probe's");
        }

        void onPreCollide(RE::hknpWorld* a_world, const RE::hknpStepInput& a_input)
        {
            ++g_heard.steps;
            g_heard.expect(a_world == g_heard.world && isNear(a_input.deltaTime, STEP) && a_input.numThreads == 1, "preCollide got another step input");
        }

        void onPreSolve(RE::hknpWorld*, RE::hknpSolverData* a_solverData)
        {
            g_heard.expect(a_solverData && a_solverData->simulationContext == g_heard.world->simulationContext, "the solver data's simulation context isn't the world's");
            if (!a_solverData) {
                return;
            }
            // the one manifold's range: its bytes and its greatest number of points follow from the points the modifier saw
            std::int32_t bytes = 0;
            std::int32_t most = 0;
            for (const auto* ranges : { &a_solverData->contactJacobians, &a_solverData->secondRoundJacobians }) {
                for (const auto& range : *ranges) {
                    if (range.numElements > 0) {
                        bytes += range.numTempBytes;
                        most = (std::max)(most, range.maxManifoldPoints);
                    }
                }
            }
            g_heard.range = std::format("{} temp bytes, at most {} points, for a manifold of {}", bytes, most, g_heard.points);
            g_heard.expect(most == g_heard.points && bytes == 4 * g_heard.points + 4, "the contact range isn't one manifold's: " + g_heard.range);
        }

        Step ownWorldContact(Context& ctx)
        {
            OwnWorld own;
            if (!own.ready()) {
                return Step::skip("no world of the probe's own: no Havok heap or no stream allocators on this thread");
            }
            auto& world = own.world();
            if (const auto wrong = judgeWorld(ctx, world); !wrong.empty()) {
                return Step::fail(wrong);
            }
            // a ball resting on a fixed one, 0.02 into it
            const auto ground = own.addSphere(0.0F, 0.0F, false);
            const auto ball = own.addSphere(0.0F, 0.98F, true);
            if (ground.value == NO_BODY || ball.value == NO_BODY) {
                return Step::fail("no bodies in the world of the probe's own");
            }
            g_heard = Heard{ .world = &world, .bodies = { ground.value, ball.value } };
            const auto flags = std::to_underlying(MODIFIED) | std::to_underlying(RE::hknpCollisionFlagsEnum::kRaiseContactImpulseEvents);
            world.EnableBodyFlags(ball, flags, std::to_underlying(RE::hknpWorld::RebuildCachesMode::kRebuild));

            // a modifier of the probe's own, by a vtable with the slots its mask asks for
            static std::array<const void*, 14> vtable{};
            vtable.fill(reinterpret_cast<const void*>(&onNothing));
            vtable[0] = reinterpret_cast<const void*>(&onDestruct);
            vtable[1] = reinterpret_cast<const void*>(&onCallbackMask);
            vtable[2] = reinterpret_cast<const void*>(&onManifoldCreated);
            vtable[3] = reinterpret_cast<const void*>(&onManifoldProcess);
            static const void* modifierObject = vtable.data();
            auto* modifier = reinterpret_cast<RE::hknpModifier*>(&modifierObject);
            const auto& process = world.modifierManager->modifiers[std::to_underlying(RE::hknpModifierManager::Callback::kManifoldProcess)];
            const auto before = process.numEntries;
            world.modifierManager->AddModifier(MODIFIED, modifier);
            if (process.numEntries != before + 1 || process.entries[before].modifier != modifier) {
                return Step::fail("AddModifier didn't put the modifier last among the process callbacks");
            }
            world.signals.preCollide.Subscribe(&onPreCollide);
            world.signals.preSolve.Subscribe(&onPreSolve);
            world.GetEventSignal(RE::hknpEventType::kContactImpulse)->Subscribe(&onContactImpulse);
            for (int i = 0; i < 3; ++i) {
                own.step();
            }
            ctx.note("heard", std::format("{} steps, {} manifolds created, {} processed, {} impulses", g_heard.steps, g_heard.created, g_heard.processed, g_heard.impulses));
            ctx.note("contact", g_heard.manifold);
            ctx.note("contact range", g_heard.range);
            if (!g_heard.wrong.empty()) {
                return Step::fail(g_heard.wrong);
            }
            return g_heard.steps == 3 && g_heard.created > 0 && g_heard.processed > 0 && g_heard.impulses > 0 ? Step::pass()
                                                                                                              : Step::fail("the engine didn't call each of the probe's functions");
        }

        // ---- bodies in the probe's own world

        Step ownWorldBodies(Context& ctx)
        {
            OwnWorld own;
            if (!own.ready()) {
                return Step::skip("no world of the probe's own");
            }
            auto& world = own.world();
            const auto first = own.addSphere(0.0F, 5.0F, true);
            const auto second = own.addSphere(3.0F, 5.0F, true);
            if (first.value == NO_BODY || second.value == NO_BODY || !world.deactivationManager) {
                return Step::fail("no bodies or no deactivation in the world of the probe's own");
            }
            // staying awake
            const auto rest = [&] {
                return world.deactivationManager->motionStates[world.GetBody(first).motionIndex].numRestFrames;
            };
            const auto restBefore = rest();
            world.SetBodyDeactivationEnabled(first, false);
            const auto restOff = rest();
            world.SetBodyDeactivationEnabled(first, true);
            const auto restOn = rest();
            ctx.note("rest counter", std::format("{}, {} when it may not sleep, {} after", restBefore, restOff, restOn));
            if (restBefore == NEVER_RESTS || restOff != NEVER_RESTS || restOn == NEVER_RESTS) {
                return Step::fail("SetBodyDeactivationEnabled doesn't set the motion's state");
            }
            // a quarter turn around z
            const float half = std::sqrt(0.5F);
            RE::hkQuaternionf quarter{};
            quarter.vec = { 0.0F, 0.0F, half, half };
            world.SetBodyOrientation(first, quarter, RE::hknpWorld::PivotLocation::kBodyOrigin);
            const auto& turned = world.GetBody(first);
            ctx.note("turned",
                std::format("x axis {:.3f} {:.3f}, at {:.3f} {:.3f}", turned.transformCol0[0], turned.transformCol0[1], turned.translation[0], turned.translation[2]));
            if (!isNear(turned.transformCol0[0], 0.0F) || !isNear(turned.transformCol0[1], 1.0F) || !isNear(turned.translation[2], 5.0F)) {
                return Step::fail("SetBodyOrientation didn't turn the body where it stands");
            }
            // one motion for two bodies, and two again
            world.AttachBodies(first, &second, 1, 0);
            const bool attached = world.GetBody(second).motionIndex == world.GetBody(first).motionIndex;
            world.DetachBodies(&second, 1, 0);
            const bool detached = world.GetBody(second).motionIndex != world.GetBody(first).motionIndex && world.GetBody(second).motionIndex != 0;
            ctx.note("attached, then detached", std::format("{}, {}", attached, detached));
            if (!attached || !detached) {
                return Step::fail("DetachBodies doesn't undo AttachBodies");
            }
            // a pair to collide by force
            const auto& forced = world.collisionCacheManager->forcedPairs;
            const auto pairs = forced.size();
            const RE::hknpBodyIdPair pair{ first, second };
            world.ForceBodyPairCollisions(&pair, 1);
            if (forced.size() != pairs + 1 || forced[forced.size() - 1].bodyA.value + forced[forced.size() - 1].bodyB.value != first.value + second.value) {
                return Step::fail(std::format("ForceBodyPairCollisions: {} pairs, {} before", forced.size(), pairs));
            }
            // a motion without a body
            RE::hknpMotionCinfo info;
            const auto spare = world.CreateMotion(info);
            const auto marked = world.motionManager.numMarkedMotions;
            world.DestroyMotions(&spare, 1);
            if (world.motionManager.numMarkedMotions != marked + 1) {
                return Step::fail(std::format("DestroyMotions: {} motions marked, {} before", world.motionManager.numMarkedMotions, marked));
            }
            // woken together
            RE::hkArray<RE::hknpBodyId> ids;
            ids.push_back(first);
            ids.push_back(second);
            const auto active = std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive);
            const auto areActive = [&] {
                return std::array{ (world.GetBody(first).flags & active) != 0, (world.GetBody(second).flags & active) != 0 };
            };
            // resting for long enough puts them to sleep: without gravity they rest where they are
            world.gravity = {};
            std::uint32_t steps = 0;
            for (const auto id : { first, second }) {
                RE::hkVector4f linear{};
                RE::hkVector4f angular{};
                world.SetBodyVelocity(id, linear, angular);
            }
            while ((areActive()[0] || areActive()[1]) && steps < 600) {
                own.step();
                ++steps;
            }
            const auto asleep = areActive();
            // layer 5 collides with none, layer 0 with those of moving bodies
            world.ActivateBodies(ids, 5);
            own.step();
            const auto refused = areActive();
            world.ActivateBodies(ids, 0);
            own.step();
            const auto woken = areActive();
            ctx.note("active after rest / layer 5 / layer 0",
                std::format("{} {} after {} steps / {} {} / {} {}", asleep[0], asleep[1], steps, refused[0], refused[1], woken[0], woken[1]));
            if (asleep[0] || asleep[1]) {
                return Step::fail("the two bodies never went to sleep: nothing for ActivateBodies to wake");
            }
            if (refused[0] || refused[1]) {
                return Step::fail("ActivateBodies woke a body for a layer that collides with none");
            }
            return woken[0] && woken[1] ? Step::pass() : Step::fail("a body isn't active after ActivateBodies and a step");
        }

        // ---- materials and motion properties in the probe's own world

        Step ownWorldLibraries(Context& ctx)
        {
            OwnWorld own;
            if (!own.ready()) {
                return Step::skip("no world of the probe's own");
            }
            auto& world = own.world();
            constexpr const char* name = "REBenchProbeMaterial";
            RE::hknpMaterial material;
            std::destroy_at(&material.name);
            std::construct_at(&material.name, name);
            const auto id = world.materialLibrary->AddEntry(material);
            if (id.value == 0xFFFF || world.materialLibrary->FindEntryByName(name).value != id.value ||
                world.materialLibrary->FindEntryByName("REBenchNoSuchMaterial").value != 0xFFFF) {
                return Step::fail("FindEntryByName doesn't find the probe's material, or finds one that isn't there");
            }
            material.dynamicFriction = RE::hkHalf::FromFloat(0.25F);
            material.restitution = RE::hkHalf::FromFloat(0.5F);
            world.materialLibrary->UpdateEntry(id, material);
            const auto& stored = *world.GetMaterial(id.value);
            ctx.note("material", std::format("friction {}, restitution {}, flags {:#x}", stored.dynamicFriction.ToFloat(), stored.restitution.ToFloat(), stored.flags));
            if (!isNear(stored.dynamicFriction.ToFloat(), 0.25F, 0.01F) || !isNear(stored.restitution.ToFloat(), 0.5F, 0.01F)) {
                return Step::fail("UpdateEntry didn't copy the material");
            }

            // the preset of a dynamic body against the library's own entry 1, and Havok's numbers
            RE::hknpMotionProperties made{};
            made.SetPreset(RE::hknpMotionPropertiesId::Preset::DYNAMIC, 9.81F, 1.0F);
            const auto& dynamic = world.motionPropertiesLibrary->entries.elements[1].pod;
            ctx.note("dynamic preset",
                std::format("speeds {} / {}, gravity {}, time {}; the library's {} / {}, {}, {}",
                    made.maxLinearSpeed,
                    made.maxAngularSpeed,
                    made.gravityFactor,
                    made.timeFactor,
                    dynamic.maxLinearSpeed,
                    dynamic.maxAngularSpeed,
                    dynamic.gravityFactor,
                    dynamic.timeFactor));
            if (!isNear(made.maxLinearSpeed, 200.0F) || !isNear(made.maxAngularSpeed, dynamic.maxAngularSpeed) || !isNear(made.gravityFactor, dynamic.gravityFactor) ||
                !isNear(made.linearDamping, dynamic.linearDamping) || made.numDeactivationFrequencyPasses != dynamic.numDeactivationFrequencyPasses) {
                return Step::fail("SetPreset(DYNAMIC) isn't the library's dynamic entry");
            }
            made.SetSolverStabilization(RE::hknpMotionProperties::SolverStabilizationType::kHigh, 10.0F);
            if (!isNear(made.solverStabilizationSpeedThreshold, 0.2F, 0.001F) || !isNear(made.solverStabilizationSpeedReduction, 1.0F, 0.01F)) {
                return Step::fail(std::format("SetSolverStabilization(kHigh, 10): {} and {}", made.solverStabilizationSpeedThreshold, made.solverStabilizationSpeedReduction));
            }
            // an entry of the probe's own, changed under a falling ball: the step reads it
            made.isExclusive = 1;
            const auto entry = world.motionPropertiesLibrary->AddEntry(made);
            const auto ball = own.addSphere(0.0F, 10.0F, true);
            world.SetBodyMotionProperties(ball, entry);
            own.step();
            const float fallen = world.GetBodyMotion(ball)->linearVelocity.z;
            made.gravityFactor = 0.0F;
            world.motionPropertiesLibrary->UpdateEntry(entry, made);
            own.step();
            const float after = world.GetBodyMotion(ball)->linearVelocity.z;
            ctx.note("falling", std::format("{:.4f} after a step, {:.4f} after one without gravity", fallen, after));
            return fallen < -0.05F && isNear(fallen, after, 0.02F) ? Step::pass() : Step::fail("the step doesn't use the updated motion properties");
        }

        // ---- the collision layers

        Step collisionLayers(Context& ctx)
        {
            auto* filter = RE::bhkCollisionFilter::GetSingleton();
            const auto& forms = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSCollisionLayer>();
            if (!filter || forms.empty()) {
                return Step::skip("no collision filter or no collision layer forms");
            }
            std::uint32_t agree = 0;
            std::string differ;
            for (const auto* form : forms) {
                if (!form || form->collisionIdx >= 64) {
                    continue;
                }
                const auto layer = form->collisionIdx;
                std::uint64_t mask = 0;
                for (const auto* other : form->collidesWith) {
                    mask |= other && other->collisionIdx < 64 ? 1ULL << other->collisionIdx : 0;
                }
                const bool same = filter->layerDebugColors[layer] == form->debugColor && ((filter->layersWithFlag1 >> layer & 1) != 0) == ((form->flags & 1) != 0) &&
                                  ((filter->layersWithFlag2 >> layer & 1) != 0) == ((form->flags & 2) != 0) && filter->layerCollidesWith[layer] == mask;
                RE::COL_LAYER found{};
                const bool named = filter->FindLayerByName(form->name, found) && static_cast<std::uint32_t>(found) == layer;
                if (same && named) {
                    ++agree;
                } else if (differ.size() < 300) {
                    differ += std::format("{} {} ({:#x}, the form's {:#x}){}; ", layer, form->name.c_str(), filter->layerCollidesWith[layer], mask, named ? "" : " by name");
                }
            }
            ctx.note("layers as their forms", std::format("{} of {}", agree, forms.size()));
            ctx.note("others", differ);
            // two layers the engine has no name for, changed and put back
            constexpr auto first = static_cast<RE::COL_LAYER>(60);
            constexpr auto second = static_cast<RE::COL_LAYER>(61);
            const auto firstBefore = filter->layerCollidesWith[60];
            const auto secondBefore = filter->layerCollidesWith[61];
            filter->SetLayerCollision(first, second, true);
            const bool on = (filter->layerCollidesWith[60] >> 61 & 1) != 0 && (filter->layerCollidesWith[61] >> 60 & 1) != 0;
            filter->SetLayerCollision(first, second, false);
            const bool off = (filter->layerCollidesWith[60] >> 61 & 1) == 0 && (filter->layerCollidesWith[61] >> 60 & 1) == 0;
            // for a layer of its own the mask is set as given; the bits of the engine's layers are mirrored, so it has none
            constexpr std::uint64_t mask = 1ULL << 61;
            filter->SetMultiLayerCollision(first, mask);
            const bool multi = filter->layerCollidesWith[60] == mask;
            filter->layerCollidesWith[60] = firstBefore;
            filter->layerCollidesWith[61] = secondBefore;
            if (!on || !off || !multi) {
                return Step::fail("SetLayerCollision or SetMultiLayerCollision doesn't set the layers");
            }
            // a mod may change a layer or two at run time
            return agree + 3 >= forms.size() ? Step::pass() : Step::fail("the filter's layers aren't their forms'");
        }

        // ---- constraint datas of the probe's own

        Step constraintMotors(Context& ctx)
        {
            const auto* router = RE::hkMemoryRouter::GetInstancePtr();
            auto* ragdoll = router && router->heap ? RE::hkpRagdollConstraintData::Create() : nullptr;
            if (!ragdoll) {
                return Step::skip("no Havok heap on this thread");
            }
            const RE::hkVector4f zero{ 0.0F, 0.0F, 0.0F, 0.0F };
            const RE::hkVector4f x{ 1.0F, 0.0F, 0.0F, 0.0F };
            const RE::hkVector4f y{ 0.0F, 1.0F, 0.0F, 0.0F };
            ragdoll->SetInBodySpace(zero, zero, y, y, x, x);
            ragdoll->SetMotorsEnabled(nullptr, true);
            const bool on = ragdoll->ragdollMotorsEnabled && !ragdoll->angFrictionEnabled;
            ragdoll->SetMotorsEnabled(nullptr, false);
            const bool off = !ragdoll->ragdollMotorsEnabled && ragdoll->angFrictionEnabled;
            // a quarter turn around z takes the twist axis x to y and the plane axis y to -x
            const std::array<RE::hkVector4f, 3> quarter{ { { 0.0F, 1.0F, 0.0F, 0.0F }, { -1.0F, 0.0F, 0.0F, 0.0F }, { 0.0F, 0.0F, 1.0F, 0.0F } } };
            static_assert(sizeof(quarter) == sizeof(RE::hkRotationf));
            ragdoll->SetTargetRelativeOrientationOfBodies(reinterpret_cast<const RE::hkRotationf&>(quarter));
            const auto& target = ragdoll->target_bRca;
            ctx.note("target", std::format("{} {}, {} {}", target[0].x, target[0].y, target[1].x, target[1].y));
            const bool turned = isNear(target[0].y, 1.0F) && isNear(target[1].x, -1.0F) && isNear(target[2].z, 1.0F);

            // a hinge's motor: any counted object does for the count, and the hinge only keeps it
            alignas(16) std::array<std::byte, sizeof(RE::hkpLimitedHingeConstraintData)> hingeMemory{};
            auto* hinge = ::new (hingeMemory.data()) RE::hkpLimitedHingeConstraintData();
            const auto references = ragdoll->memSizeAndRefCount & 0xFFFF;
            hinge->SetMotor(reinterpret_cast<RE::hkpConstraintMotor*>(ragdoll));
            const bool held = hinge->motor == ragdoll && (ragdoll->memSizeAndRefCount & 0xFFFF) == references + 1;
            hinge->SetMotor(nullptr);
            const bool released = !hinge->motor && (ragdoll->memSizeAndRefCount & 0xFFFF) == references;
            reinterpret_cast<RE::hkReferencedObject*>(ragdoll)->RemoveReference();
            if (!on || !off) {
                return Step::fail("SetMotorsEnabled doesn't switch the motors and the friction");
            }
            if (!turned) {
                return Step::fail("SetTargetRelativeOrientationOfBodies doesn't set the turned frame");
            }
            return held && released ? Step::pass() : Step::fail("SetMotor doesn't keep and give back the motor's reference");
        }

        // ---- a ragdoll's pose

        /**
         * The driver of an actor's graph whose ragdoll is in a world, or nullptr.
         */
        RE::hkbRagdollDriver* ragdollDriverOf(const RE::Actor& a_actor)
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!a_actor.GetAnimationGraphManagerImpl(manager) || !manager) {
                return nullptr;
            }
            for (const auto& graph : manager->graph) {
                auto* driver = graph ? graph->character.ragdollDriver.get() : nullptr;
                // a living actor's is the serialized interface, which has no ragdoll
                const auto* face = driver && className(driver->ragdollInterface).find("hkbnpRagdollInterface") != std::string::npos
                                       ? static_cast<RE::hkbnpRagdollInterface*>(driver->ragdollInterface)
                                       : nullptr;
                if (face && face->ragdoll && face->ragdoll->world) {
                    return driver;
                }
            }
            return nullptr;
        }

        /**
         * The strength of the ragdoll's motors as UpdateJointMotors sets it from data of the probe's own; the motors get
         * their own values back. A ragdoll without a powered controller gets a stand-in with the one field the function reads,
         * and one without position motors gets the probe's own in one joint for the call. Empty when it is right.
         */
        std::string judgeMotors(Context& ctx, const RE::hknpRagdoll& a_ragdoll, RE::hkbnpRagdollPoweredConstraintController* a_powered)
        {
            struct Saved
            {
                RE::hkpPositionConstraintMotor* motor;
                float maxForce;
                float tau;
                float damping;
                float proportionalRecoveryVelocity;
                float constantRecoveryVelocity;
            };

            std::vector<Saved> motors;
            for (const auto id : a_ragdoll.constraintIds) {
                auto* data = a_ragdoll.world->constraintManager.constraintBuffer[id.value].constraintData;
                if (className(data).find("hkpRagdollConstraintData") == std::string::npos) {
                    continue;
                }
                for (auto* motor : static_cast<RE::hkpRagdollConstraintData*>(data)->motors) {
                    if (className(motor).find("hkpPositionConstraintMotor") != std::string::npos) {
                        auto* position = reinterpret_cast<RE::hkpPositionConstraintMotor*>(motor);
                        motors.push_back(
                            { position, position->maxForce, position->tau, position->damping, position->proportionalRecoveryVelocity, position->constantRecoveryVelocity });
                    }
                }
            }
            RE::hkpRagdollConstraintData* lent = nullptr;
            std::array<RE::hkpConstraintMotor*, 3> had{};
            RE::hkpPositionConstraintMotor* own = nullptr;
            if (motors.empty()) {
                for (const auto id : a_ragdoll.constraintIds) {
                    auto* data = a_ragdoll.world->constraintManager.constraintBuffer[id.value].constraintData;
                    if (className(data).find("hkpRagdollConstraintData") != std::string::npos) {
                        lent = static_cast<RE::hkpRagdollConstraintData*>(data);
                        break;
                    }
                }
                own = lent ? RE::hkpPositionConstraintMotor::Create(1.0F, 0.1F, 0.1F) : nullptr;
                if (!own) {
                    return "the ragdoll has no joint of hkpRagdollConstraintData";
                }
                for (std::size_t i = 0; i < had.size(); ++i) {
                    had[i] = std::exchange(lent->motors[i], own);
                }
                motors.push_back({ own, own->maxForce, own->tau, own->damping, own->proportionalRecoveryVelocity, own->constantRecoveryVelocity });
            }
            alignas(16) std::array<std::byte, sizeof(RE::hknpRagdollMotorController)> motorController{};
            alignas(16) std::array<std::byte, sizeof(RE::hkbnpRagdollPoweredConstraintController)> controller{};
            if (!a_powered) {
                const void* ragdoll = &a_ragdoll;
                const void* inner = motorController.data();
                std::memcpy(motorController.data() + offsetof(RE::hknpRagdollMotorController, ragdoll), &ragdoll, sizeof(ragdoll));
                std::memcpy(controller.data() + offsetof(RE::hkbnpRagdollPoweredConstraintController, motorController), &inner, sizeof(inner));
            }
            auto* powered = a_powered ? a_powered : reinterpret_cast<RE::hkbnpRagdollPoweredConstraintController*>(controller.data());
            RE::hkbPoweredRagdollControlData control{};
            control.maxForce = 40.0F;
            control.tau = 0.7F;
            control.damping = 0.9F;
            const auto bones = a_ragdoll.skeleton->bones.size();
            std::vector<std::int32_t> boneToData(bones, 0);
            std::vector<float> weights(bones, 0.5F);
            powered->UpdateJointMotors(&control, boneToData.data(), weights.data());
            std::uint32_t right = 0;
            for (const auto& saved : motors) {
                right += isNear(saved.motor->maxForce, 20.0F) && isNear(saved.motor->tau, 0.7F) && isNear(saved.motor->damping, 0.9F) ? 1 : 0;
                saved.motor->maxForce = saved.maxForce;
                saved.motor->tau = saved.tau;
                saved.motor->damping = saved.damping;
                saved.motor->proportionalRecoveryVelocity = saved.proportionalRecoveryVelocity;
                saved.motor->constantRecoveryVelocity = saved.constantRecoveryVelocity;
            }
            if (lent) {
                for (std::size_t i = 0; i < had.size(); ++i) {
                    lent->motors[i] = had[i];
                }
                own->RemoveReference();
            }
            ctx.note("motors",
                std::format("{} of {} got a force of 40 * 0.5, tau 0.7 and damping 0.9; the controller is {}, the motors {}",
                    right,
                    motors.size(),
                    a_powered ? "the game's" : "a stand-in",
                    lent ? "the probe's" : "the game's"));
            return right > 0 ? std::string() : "UpdateJointMotors doesn't write the control data into the motors";
        }

        /**
         * The bones of the actor's ragdoll against their bodies, and its motors; no value while it isn't in its cell's world.
         */
        std::optional<Step> judgeRagdollPose(Context& ctx, const RE::Actor& a_actor)
        {
            const auto* driver = ragdollDriverOf(a_actor);
            const auto* cell = a_actor.GetParentCell();
            const auto* bhk = cell ? cell->GetbhkWorld() : nullptr;
            if (!driver || !bhk || !bhk->worldNP) {
                return std::nullopt;
            }
            const auto& ragdoll = *static_cast<RE::hkbnpRagdollInterface*>(driver->ragdollInterface)->ragdoll;
            if (static_cast<const void*>(ragdoll.world.get()) != static_cast<const void*>(bhk->worldNP.get())) {
                return std::nullopt;
            }
            const RE::hknpBSWorld::WriteLock lock{ *bhk->worldNP };
            std::vector<RE::hkQsTransformf> pose(ragdoll.skeleton->bones.size());
            ragdoll.GetPoseWorldSpace(pose.data());
            std::uint32_t bones = 0;
            for (std::int32_t bone = 0; bone < static_cast<std::int32_t>(ragdoll.boneToBodyMap.size()); ++bone) {
                const auto index = ragdoll.boneToBodyMap[bone];
                if (index < 0) {
                    continue;
                }
                const auto& body = ragdoll.world->GetBody(ragdoll.bodyIds[index]);
                RE::hkQsTransformf one{};
                ragdoll.GetWorldFromBoneTransform(bone, one);
                const auto off = [&](const RE::hkQsTransformf& a_transform) {
                    return std::fabs(a_transform.translation.x - body.translation[0]) + std::fabs(a_transform.translation.y - body.translation[1]) +
                           std::fabs(a_transform.translation.z - body.translation[2]);
                };
                if (off(one) > 0.001F || off(pose[bone]) > 0.001F) {
                    return Step::fail(std::format("bone {} is {} and {} off its body", bone, off(one), off(pose[bone])));
                }
                ++bones;
            }
            ctx.note("ragdoll", std::format("{} bones with bodies of {}", bones, ragdoll.boneToBodyMap.size()));
            if (const auto wrong = judgeMotors(ctx, ragdoll, static_cast<RE::hkbnpRagdollPoweredConstraintController*>(driver->ragdollPoweredController)); !wrong.empty()) {
                return Step::fail(wrong);
            }
            return bones > 0 ? Step::pass() : Step::fail("the ragdoll has no bone with a body");
        }

        /**
         * The ragdoll of a settler of the probe's own, killed for it.
         */
        Step ragdollPose(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle settler;
                bool isDead = false;
            };

            auto& state = ctx.state<State>();
            auto& settler = state.settler;
            if (ctx.step() == 0) {
                settler = d_common::placeSettler(ctx);
                return settler ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = settler.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (actor && !state.isDead && actor->Get3D() && actor->GetAnimationGraphManagerImpl(manager) && manager && !manager->graph.empty()) {
                actor->KillImpl(RE::PlayerCharacter::GetSingleton(), 1000.0F, true, true);
                state.isDead = true;
                return Step::next();
            }
            const auto judged = actor && state.isDead ? judgeRagdollPose(ctx, *actor) : std::nullopt;
            if (!judged && ctx.step() < 600) {
                return Step::next();
            }
            d_common::removeSettler(ctx, settler);
            return judged.value_or(Step::fail("the settler's ragdoll didn't come into the world"));
        }

        // ---- the character controller

        /**
         * SetImmobile by the greatest speed in the body's motion properties: the static preset's 0, then the dynamic one's
         * 200. The body gets the properties it had back.
         */
        std::string judgeImmobile(Context& ctx, RE::bhkCharacterController& a_controller)
        {
            const auto id = a_controller.GetBodyIdImpl();
            const auto* bhk = a_controller.GetWorldImpl();
            auto* world = bhk ? bhk->worldNP.get() : nullptr;
            const auto* motion = world && id.value != NO_BODY ? world->GetBodyMotion(id) : nullptr;
            if (!motion) {
                ctx.note("SetImmobile", "the controller has no body");
                return {};
            }
            const RE::hknpMotionPropertiesId_Handle own{ motion->motionPropertiesId };
            const auto speed = [&] {
                const RE::hknpMotionPropertiesId_Handle now{ world->GetBodyMotion(id)->motionPropertiesId };
                return world->motionPropertiesLibrary->entries.elements[now.value].pod.maxLinearSpeed;
            };
            a_controller.SetImmobile(true);
            const float immobile = speed();
            a_controller.SetImmobile(false);
            const float mobile = speed();
            const RE::hknpBSWorld::WriteLock lock{ *world };
            world->SetBodyMotionProperties(id, own);
            ctx.note("SetImmobile", std::format("greatest speed {} immobile, {} not", immobile, mobile));
            return isNear(immobile, 0.0F) && isNear(mobile, 200.0F) ? std::string() : "SetImmobile doesn't give the body the static preset and back";
        }

        Step controllerState(Context& ctx)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            auto* controller = player->currentProcess && player->currentProcess->middleHigh ? player->currentProcess->middleHigh->charController.get() : nullptr;
            if (!controller) {
                return Step::skip("the player has no character controller");
            }
            constexpr std::uint32_t NO_SIM = 0x20000;
            const bool before = (controller->flags & NO_SIM) != 0;
            controller->SetNoSim(!before);
            const bool changed = ((controller->flags & NO_SIM) != 0) == !before;
            controller->SetNoSim(before);
            const bool restored = ((controller->flags & NO_SIM) != 0) == before;
            // a fall of 10 Havok units to where the character is
            RE::hkVector4f position{};
            controller->GetPositionImpl(position, true);
            const float startHeight = controller->fallStartHeight;
            controller->fallStartHeight = (position.z + 10.0F) * RE::HK_TO_BS_SCALE;
            const float fallen = controller->GetFallDistance();
            controller->fallStartHeight = startHeight;
            ctx.note("controller", std::format("{}, no-sim {} -> {}, a fall of 10 Havok units is {}", className(controller), before, !before, fallen));
            if (const auto wrong = judgeImmobile(ctx, *controller); !wrong.empty()) {
                return Step::fail(wrong);
            }
            if (!changed || !restored) {
                return Step::fail("SetNoSim doesn't set the flag");
            }
            return isNear(fallen, 10.0F * RE::HK_TO_BS_SCALE, 5.0F) ? Step::pass() : Step::fail(std::format("GetFallDistance is {}", fallen));
        }

        // ---- a snapshot of the world

        Step snapshot(Context& ctx)
        {
            auto* bhk = playerWorld();
            if (!bhk) {
                return Step::skip("the player's cell has no physics world");
            }
            std::error_code error;
            const auto path = std::filesystem::temp_directory_path(error) / "REBenchWorldSnapshot.hkx";
            bool saved = false;
            {
                const RE::hknpBSWorld::WriteLock lock{ *bhk->worldNP };
                saved = bhk->SaveSnapshot(path.string().c_str());
            }
            const auto size = std::filesystem::file_size(path, error);
            const bool there = !error;
            std::filesystem::remove(path, error);
            ctx.note("snapshot", std::format("{}, {} bytes", saved, there ? size : 0));
            return saved && there && size > 0x1000 ? Step::pass() : Step::fail("SaveSnapshot wrote no file");
        }
    }

    REBENCH_PROBE("R27", "havok-game-world", Safety::Safe,
        {
            .needs = { "world" },
            .description = "the game's hknpWorld: the default modifier set's classes, the modifier manager's entries, the managers' back pointers, each sleeping body in its "
                           "island, the substep's limits",
        },
        gameWorld);

    REBENCH_PROBE("R27", "havok-own-contact", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "a world of the probe's own, three steps of a ball on another: a modifier and handlers of the probe's get the world, contexts, bodies, caches, "
                           "manifold and events as declared, and the solver data the manifold's bytes and points",
        },
        ownWorldContact);

    REBENCH_PROBE("R27", "havok-own-bodies", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "a world of the probe's own: SetBodyDeactivationEnabled, SetBodyOrientation, DetachBodies, ForceBodyPairCollisions, DestroyMotions and "
                           "ActivateBodies, read back from the bodies and managers",
        },
        ownWorldBodies);

    REBENCH_PROBE("R27", "havok-own-libraries", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "a world of the probe's own: materials by name and updated, the dynamic preset against the library's, motion properties changed under a falling ball",
        },
        ownWorldLibraries);

    REBENCH_PROBE("R27", "havok-solver-settings", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "hknpSolverInfo::SetTauAndDamping and bhkWorld::ScaleSolverInfo against the numbers of the substep's length",
        },
        solverSettings);

    REBENCH_PROBE("R27", "havok-collision-layers", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "bhkCollisionFilter's layer table, flags, debug colors and names against the BGSCollisionLayer forms; two unused layers switched and put back",
        },
        collisionLayers);

    REBENCH_PROBE("R27", "havok-constraint-motors", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "constraint datas of the probe's own: the ragdoll's motors on and off and their target, the limited hinge's motor by its references",
        },
        constraintMotors);

    REBENCH_PROBE("R27", "havok-ragdoll-pose", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 640,
            .description = "the ragdoll of a killed settler: each bone's world transform against its body, and the motors' strength by UpdateJointMotors, put back",
        },
        ragdollPose);

    REBENCH_PROBE("R27", "havok-controller", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "the player's controller: SetNoSim's flag, GetFallDistance from a height of the probe's, SetImmobile by the body's motion properties, all put back",
        },
        controllerState);

    REBENCH_PROBE("R27", "havok-snapshot", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "bhkWorld::SaveSnapshot writes the world to a file, which the probe deletes",
        },
        snapshot);
}
