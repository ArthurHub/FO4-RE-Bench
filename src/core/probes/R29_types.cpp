// Round 29: the members and virtuals that got their real types. The physics system's arrays are read from the player's world, the
// interface of Havok Behavior by the classes it points at, and a step is run through the two typed virtuals of hknpSimulation.

#include <set>

#include "R29_lab.h"

#include "RE/Havok/hkbnpPhysicsInterface.h"

namespace re_bench::probe::r29
{
    namespace
    {
        // ---- hknpSimulation

        /**
         * What the two halves of a step were called with, and the simulation's own virtuals.
         */
        struct Halves
        {
            const void* own = nullptr;
            std::uint32_t collides = 0;
            std::uint32_t solves = 0;
            std::uint32_t strangers = 0; // Solve with other data than Collide gave
            RE::hknpSolverData* data = nullptr;
        };

        Halves g_halves;

        /**
         * Runs `a_call` with the simulation's own table of virtuals in its place, then puts the probe's back.
         */
        template <class Call>
        void withOwnTable(RE::hknpSimulation* a_simulation, Call a_call)
        {
            auto*& table = *reinterpret_cast<const void**>(a_simulation);
            const auto* mine = std::exchange(table, g_halves.own);
            a_call();
            table = mine;
        }

        void onCollide(RE::hknpSimulation* a_simulation, RE::hknpSimulationContext& a_context, RE::hknpSolverData*& a_solverData)
        {
            ++g_halves.collides;
            withOwnTable(a_simulation, [&] {
                a_simulation->Collide(a_context, a_solverData);
            });
            g_halves.data = a_solverData;
        }

        void onSolve(RE::hknpSimulation* a_simulation, RE::hknpSimulationContext& a_context, RE::hknpSolverData* a_solverData)
        {
            ++g_halves.solves;
            g_halves.strangers += a_solverData && a_solverData == g_halves.data ? 0 : 1;
            withOwnTable(a_simulation, [&] {
                a_simulation->Solve(a_context, a_solverData);
            });
        }

        /**
         * A falling box, stepped once by the engine alone and once with both halves called through their declarations: it has to
         * fall as far. A context or data in the wrong place would crash, or leave the box where it is.
         */
        Step simulationHalves(Context& ctx)
        {
            const auto fall = [&](const bool a_typed) {
                Lab lab(Setting{ .name = "game 1/60" });
                lab.addBox({ 0.0F, 0.0F, -0.5F }, { 5.0F, 5.0F, 0.5F }, 0.0F);
                const auto box = lab.addBox({ 0.0F, 0.0F, 1.0F }, { 0.1F, 0.1F, 0.1F }, 1.0F);
                if (!lab.ready()) {
                    return RE::hkVector4f{ 0.0F, 0.0F, 1.0F };
                }
                auto* simulation = static_cast<RE::hknpSimulation*>(lab.world().simulation);
                auto*& table = *reinterpret_cast<const void**>(simulation);
                const auto* own = table;
                std::array<const void*, 4> mine{};
                if (a_typed) {
                    ctx.note("the simulation", className(simulation));
                    std::copy_n(static_cast<const void* const*>(own), mine.size(), mine.begin());
                    mine[1] = reinterpret_cast<const void*>(&onCollide);
                    mine[2] = reinterpret_cast<const void*>(&onSolve);
                    g_halves = { .own = own };
                    table = mine.data();
                }
                for (int i = 0; i < 60; ++i) {
                    lab.step();
                }
                table = own;
                return lab.at(box);
            };
            const auto wanted = fall(false);
            const auto found = fall(true);
            ctx.note("the box after a second", std::format("{:.5f} high by itself, {:.5f} through the virtuals", wanted.z, found.z));
            ctx.note("calls", std::format("{} Collide, {} Solve, {} of them with other data", g_halves.collides, g_halves.solves, g_halves.strangers));
            const bool right = isNear(wanted.z, 0.1F, 0.02F) && isNear(found.z, wanted.z, 0.0001F) && g_halves.collides == 60 && g_halves.solves == 60 && g_halves.strangers == 0;
            return right ? Step::pass() : Step::fail("a step through the typed virtuals isn't the engine's");
        }

        // ---- what the player's world has

        RE::bhkWorld* playerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            return world && world->worldNP ? world : nullptr;
        }

        /**
         * The physics systems of the bodies near: each material has a friction a material can have, each constraint a hkpConstraintData
         * by its type information, between two bodies of the same system.
         */
        Step systemArrays(Context& ctx)
        {
            auto* bhk = playerWorld();
            if (!bhk) {
                return Step::skip("the player's cell has no physics world");
            }
            auto* world = bhk->worldNP.get();
            const RE::hknpBSWorld::ReadLock lock{ *world };
            std::set<const RE::hknpPhysicsSystemData*> seen;
            std::set<std::string> kinds;
            std::string wrong;
            int materials = 0;
            int constraints = 0;
            const auto count = static_cast<std::uint32_t>(world->bodyManager.bodies.size());
            for (std::uint32_t i = 1; i < count; ++i) {
                const RE::hknpBodyId id{ i };
                constexpr auto IN_USE = std::to_underlying(RE::hknpCollisionFlagsEnum::kIsStatic) | std::to_underlying(RE::hknpCollisionFlagsEnum::kIsDynamic);
                auto* collision = (world->GetBody(id).flags & IN_USE) != 0 ? RE::bhkNPCollisionObject::Getbhk(world, id) : nullptr;
                const auto* system = collision ? collision->GetPhysicsSystem() : nullptr;
                const auto* data = system ? system->data : nullptr;
                if (!data || !seen.insert(data).second) {
                    continue;
                }
                for (const auto& material : data->materials) {
                    ++materials;
                    const float friction = material.dynamicFriction.ToFloat();
                    if (!(friction >= 0.0F && friction <= 10.0F)) {
                        wrong += std::format("a material's friction of {}; ", friction);
                    }
                }
                const auto bodies = static_cast<std::int32_t>(data->bodyCinfos.size());
                for (const auto& constraint : data->constraintCinfos) {
                    ++constraints;
                    const auto kind = className(constraint.constraintData);
                    kinds.insert(kind);
                    if (kind.find("ConstraintData") == std::string::npos) {
                        wrong += "a constraint's data is a " + kind + "; ";
                    }
                    if (constraint.bodyIndexA < 0 || constraint.bodyIndexA >= bodies || constraint.bodyIndexB < 0 || constraint.bodyIndexB >= bodies ||
                        constraint.bodyIndexA == constraint.bodyIndexB) {
                        wrong += std::format("a constraint of {} and {} in a system of {} bodies; ", constraint.bodyIndexA, constraint.bodyIndexB, bodies);
                    }
                }
            }
            std::string all;
            for (const auto& kind : kinds) {
                all += kind + " ";
            }
            ctx.note("read", std::format("{} systems, {} materials, {} constraints: {}", seen.size(), materials, constraints, all));
            if (!wrong.empty()) {
                return Step::fail(wrong.substr(0, 400));
            }
            return materials > 0 && constraints > 0 ? Step::pass() : Step::skip("no system with materials and constraints is near");
        }

        /**
         * The members of Havok Behavior's physics interface against the classes that they point at, and the cells that the player's
         * world solves together against the number of cells.
         */
        Step typedMembers(Context& ctx)
        {
            auto* bhk = playerWorld();
            if (!bhk) {
                return Step::skip("the player's cell has no physics world");
            }
            const RE::hknpBSWorld::ReadLock lock{ *bhk->worldNP };
            std::string wrong;
            const auto* physics = static_cast<const RE::hkbnpPhysicsInterface*>(bhk->behaviorInterface.get());
            if (className(physics).find("hkbnpPhysicsInterface") == std::string::npos) {
                return Step::fail("the world's behavior interface is a " + className(physics));
            }
            const auto queue = physics->taskQueue ? className(physics->taskQueue) : std::string("none");
            const auto pool = physics->threadPool ? className(physics->threadPool) : std::string("none");
            const auto allocator = physics->stepLocalAllocator ? className(physics->stepLocalAllocator) : std::string("none");
            ctx.note("the interface", std::format("queue {}, pool {}, allocator {}, critical section {}", queue, pool, allocator, physics->criticalSection != nullptr));
            wrong += queue == "none" || queue.find("hkTaskQueue") != std::string::npos ? "" : "the queue is a " + queue + "; ";
            wrong += pool == "none" || pool.find("ThreadPool") != std::string::npos ? "" : "the pool is a " + pool + "; ";
            wrong += allocator == "none" || allocator.find("StreamAllocator") != std::string::npos ? "" : "the allocator is a " + allocator + "; ";
            std::set<std::string> kinds;
            std::string handles;
            for (const auto* list : { &physics->newRbHandles, &physics->newConstraintHandles, &physics->referencedRbHandles, &physics->referencedConstraintHandles }) {
                handles += std::format("{} ", list->size());
                for (const auto* handle : *list) {
                    kinds.insert(className(handle));
                }
            }
            for (const auto& kind : kinds) {
                handles += kind + " ";
                wrong += kind.find("hk") == std::string::npos ? "a handle is a " + kind + "; " : "";
            }
            ctx.note("its handles", handles);

            const auto* splitter = bhk->worldNP->spaceSplitter;
            std::set<std::pair<std::uint8_t, std::uint8_t>> pairs;
            for (const auto& link : splitter->links) {
                pairs.insert(std::minmax(link.cellA, link.cellB));
                if (link.cellA >= splitter->numCells || link.cellB >= splitter->numCells) {
                    wrong += std::format("cells {} and {} of {}; ", link.cellA, link.cellB, splitter->numCells);
                }
            }
            const auto cells = splitter->numCells;
            ctx.note("the splitter", std::format("{}, {} cells, {} links", className(splitter), cells, splitter->links.size()));
            // every two cells once, and each with itself
            if (static_cast<std::int32_t>(pairs.size()) != splitter->links.size() || splitter->links.size() != cells * (cells + 1) / 2) {
                wrong += std::format("{} links, {} of them different, for {} cells; ", splitter->links.size(), pairs.size(), cells);
            }
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }
    }

    REBENCH_PROBE("R29", "types-simulation", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .description = "a box falls as far when both halves of each step go through hknpSimulation::Collide and Solve as they are declared" },
        simulationHalves);

    REBENCH_PROBE("R29", "types-system-data", Safety::Safe,
        { .kind = Kind::Layout,
            .needs = { "world" },
            .description = "the materials and constraints of the physics systems near: frictions, the constraints' classes, their bodies" },
        systemArrays);

    REBENCH_PROBE("R29", "types-members", Safety::Safe,
        { .kind = Kind::Layout,
            .needs = { "world" },
            .description = "the behavior interface's queue, pool, allocator and handles by their classes; the pairs of cells the splitter links" },
        typedMembers);
}
