// Round 35 (R35a), both games: hknpWorld::CastShape through the types of its arguments, beside a ray cast at the same place, and
// what the world hands the dispatcher for the bodies in the way.

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "RE/Bethesda/BSHavok.h"
#include "RE/Bethesda/bhkCharacterController.h"
#include "RE/Bethesda/bhkPickData.h"
#include "RE/Havok/hkMemoryRouter.h"
#include "RE/Havok/hknpAllHitsCollector.h"
#include "RE/Havok/hknpBSWorld.h"
#include "RE/Havok/hknpClosestHitCollector.h"
#include "RE/Havok/hknpCollisionQueryDispatcherBase.h"
#include "RE/Havok/hknpSphereShape.h"
#include "REL/Guarded.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r35a_casts
{
    namespace
    {
        constexpr float RADIUS = 0.05F;

        // what the watch looks for: only the probe's own cast is judged
        std::atomic<const RE::hknpShape*> g_shape{ nullptr };
        std::atomic<RE::hknpBSWorld*> g_world{ nullptr };
        std::mutex g_lock;
        std::uint32_t g_judged = 0;
        std::string g_wrong;

        /**
         * One of the dispatcher's calls for the probe's cast: the query is the probe's, and the target is a body of the world's with
         * its own shape.
         */
        std::string whyNotBody(const re::WatchCall& a_call)
        {
            using Info = std::array<std::byte, sizeof(RE::hknpShapeQueryInfo)>;
            const auto own = REL::guarded_read<Info>(static_cast<std::uintptr_t>(a_call.args[3]));
            const auto target = REL::guarded_read<Info>(static_cast<std::uintptr_t>(a_call.args[6]));
            if (!own || !target) {
                return "an info can't be read";
            }
            const auto& ownInfo = *reinterpret_cast<const RE::hknpShapeQueryInfo*>(own->data());
            const auto& info = *reinterpret_cast<const RE::hknpShapeQueryInfo*>(target->data());
            auto* world = g_world.load();
            if (ownInfo.body || !info.body || !info.rootShape || !info.transform) {
                return "the query's own shape has a body, or the target has no body, shape or transform";
            }
            const auto id = info.body->bodyId;
            if (&world->GetBody(id) != info.body) {
                return "the target's body isn't the world's";
            }
            return info.body->shape == info.rootShape ? "" : "the body's shape isn't rootShape";
        }

        void judgeCast(const re::WatchCall& a_call)
        {
            const auto* mine = g_shape.load();
            const auto query = mine ? REL::guarded_read<const RE::hknpShape*>(static_cast<std::uintptr_t>(a_call.args[2]) + offsetof(RE::hknpShapeCastQuery, shape)) : std::nullopt;
            if (!query || *query != mine) {
                return;
            }
            const auto wrong = whyNotBody(a_call);
            const std::scoped_lock lock(g_lock);
            ++g_judged;
            if (g_wrong.empty()) {
                g_wrong = wrong;
            }
        }

        /**
         * A ray and a small sphere go the same way down to the ground 2 m beside the player. On a flat place the sphere stops where its
         * middle is its radius off the ground: the ray's way less radius / the normal's z.
         */
        Step castShape(Context& ctx)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player->GetParentCell();
            auto* havok = RE::hknpBSWorld::FromBhkWorld(cell ? cell->GetbhkWorld() : nullptr);
            const auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (!havok || !router || !router->heap) {
                return Step::fail("no Havok world, or the thread has no Havok heap");
            }
            RE::hknpWorld& world = *havok;
            const auto function = REL::Relocation<std::uintptr_t>{ REL::RelocationID(342855, 2256382) }.address();
            auto& watch = re::installWatch({ .binding = "R35a hknpCollisionQueryDispatcherBase::CastShape", .function = function, .sites = d_common::callsOf(function) });
            if (watch.written()) {
                watch.setBefore(judgeCast);
            }

            // kept: a cache may still point at it after the probe
            static const auto sphere = [] {
                auto* shape = RE::hknpSphereShape::CreateSphereShape({ 0.0F, 0.0F, 0.0F, 0.0F }, RADIUS);
                RE::hkRefPtr<RE::hknpSphereShape> own{ shape };
                if (shape) {
                    shape->RemoveReference();
                }
                return own;
            }();
            if (!sphere) {
                return Step::fail("no sphere");
            }
            const auto& at = player->data.location;
            std::string flat;
            for (int i = 0; i < 8 && flat.empty(); ++i) {
                const float turn = static_cast<float>(i) * 0.7854F;
                const RE::NiPoint3 top{ at.x + std::sin(turn) * 140.0F, at.y + std::cos(turn) * 140.0F, at.z + 100.0F };
                const RE::NiPoint3 bottom{ top.x, top.y, at.z - 100.0F };
                RE::bhkPickData pick;
                pick.SetStartEnd(top, bottom);
                const auto& ray = reinterpret_cast<const RE::hknpRayCastQuery&>(pick);
                const float way = 200.0F * RE::BS_TO_HK_SCALE;

                RE::hknpRayCastQuery down = ray;
                down.filter = world.GetCollisionFilter();
                down.filterData.materialId.value = 0xFFFF;
                // a thing that lies about: it meets the ground, and no group leaves it out
                down.filterData.collisionFilterInfo = std::to_underlying(RE::COL_LAYER::kClutter);
                RE::hknpClosestHitCollector met;
                world.CastRay(down, &met);

                RE::hknpShapeCastQuery query;
                query.filter = down.filter;
                query.filterData = down.filterData;
                query.shape = sphere.get();
                query.ray = ray.ray;
                RE::hkRotationf upright;
                upright[0] = { 1.0F, 0.0F, 0.0F, 0.0F };
                upright[1] = { 0.0F, 1.0F, 0.0F, 0.0F };
                upright[2] = { 0.0F, 0.0F, 1.0F, 0.0F };
                RE::hknpClosestHitCollector stopped;
                g_world = havok;
                g_shape = sphere.get();
                world.CastShape(&query, &upright, &stopped, nullptr);
                g_shape = nullptr;
                if (!met.hasHit || !stopped.hasHit) {
                    if (met.hasHit != stopped.hasHit) {
                        return Step::fail("only one of the ray and the sphere meets the ground");
                    }
                    continue;
                }
                const auto& ground = met.result;
                const auto& stop = stopped.result;
                if (*stop.fraction <= 0.0F) {
                    continue; // it starts inside something, which a ray from inside doesn't meet
                }
                if (ground.normal.z < 0.95F || stop.normal.z < 0.95F) {
                    continue; // a slope or an edge: the sphere touches elsewhere
                }
                const float expected = *ground.fraction * way - RADIUS / ground.normal.z;
                const float found = *stop.fraction * way;
                flat = std::format("the ray goes {:.3f} m, the sphere {:.3f} m of {:.3f} expected", *ground.fraction * way, found, expected);
                if (std::abs(found - expected) > 0.02F) {
                    return Step::fail(flat);
                }
            }
            const std::scoped_lock lock(g_lock);
            ctx.note("hknpWorld::CastShape", flat.empty() ? "not judged: no flat ground around the player" : flat);
            ctx.note("hknpShapeQueryInfo",
                g_judged ? std::format("{} calls of the dispatcher for the cast", g_judged) : "not judged: " + (watch.written() ? "no call" : watch.failure()));
            if (!g_wrong.empty()) {
                return Step::fail(g_wrong);
            }
            return flat.empty() ? Step::skip("no flat ground around the player") : Step::pass("the sphere stops its radius above where the ray does");
        }

        REBENCH_PROBE("R35a", "typed-shape-cast", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description =
                    "a small sphere cast down by hknpWorld::CastShape with hknpShapeCastQuery stops its radius above where a ray does, and the infos the world makes of the "
                    "bodies in its way name the world's own bodies with their shapes" },
            castShape);
    }
}
