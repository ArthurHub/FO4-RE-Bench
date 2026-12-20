// Slice S6, the rest: one shape cast against another through the world's dispatcher. Both shapes are the probe's own, and
// neither gets into the world.

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        bool isClose(const float left, const float right, const float tolerance)
        {
            return std::abs(left - right) <= tolerance;
        }

        std::string text(const RE::hkVector4f& v)
        {
            return std::format("{:.3f} {:.3f} {:.3f}", v.x, v.y, v.z);
        }

        // The arguments of the dispatcher, which FO4-CommonLib only names. Their places are those that the game's own caller
        // fills (VR 20C760) and the dispatcher reads, the same on all four exes.

        /**
         * hknpShapeCastQuery: a ray cast's query with a shape.
         */
        struct alignas(16) CastQuery
        {
            RE::hknpCollisionQuery base; // 00 - without a filter, nothing is left out
            const RE::hknpShape* shape = nullptr; // 20
            std::uint64_t pad28 = 0; // 28
            RE::hkcdRay ray; // 30
            float accuracy = 0.001f; // 60
            std::uint32_t unk64 = 0; // 64
            std::uint32_t unk68 = 0; // 68
            std::uint32_t pad6C = 0; // 6C
            void* unk70 = nullptr; // 70
            void* pad78 = nullptr; // 78
        };

        static_assert(offsetof(CastQuery, ray) == 0x30 && offsetof(CastQuery, unk70) == 0x70 && sizeof(CastQuery) == 0x80);

        /**
         * hknpShapeQueryInfo: whose shape it is and where it stands.
         */
        struct alignas(16) ShapeInfo
        {
            const void* body = nullptr; // 00
            void* unk08 = nullptr; // 08
            void* unk10 = nullptr; // 10
            std::uint32_t shapeKey = 0xFFFFFFFF; // 18
            std::uint32_t shapeKeyBits = 0; // 1C
            const RE::hkTransformf* toWorld = nullptr; // 20
            void* unk28 = nullptr; // 28
            std::uint32_t unk30 = 0; // 30
            std::uint32_t unk34 = 0; // 34
            std::uint64_t unk38 = 0; // 38
            RE::hkVector4f scale{ 1.0f, 1.0f, 1.0f, 1.0f }; // 40
            RE::hkVector4f offset{ 0.0f, 0.0f, 0.0f, 0.0f }; // 50
        };

        static_assert(offsetof(ShapeInfo, toWorld) == 0x20 && offsetof(ShapeInfo, scale) == 0x40 && sizeof(ShapeInfo) == 0x60);

        /**
         * hknpCollisionQueryContext: the dispatcher writes itself into it. The triangles are only for shapes made of them.
         */
        struct QueryContext
        {
            const void* dispatcher = nullptr; // 00
            const void* unk08 = nullptr; // 08
            const void* queryTriangle = nullptr; // 10
            const void* targetTriangle = nullptr; // 18
            std::uint32_t unk20 = 0; // 20
        };

        static_assert(sizeof(QueryContext) == 0x28);

        /**
         * Keeps the hits the engine reports, the nearest too.
         */
        class Hits final : public RE::hknpCollisionQueryCollector
        {
        public:
            Hits()
            {
                Hits::Reset();
            }

            void Reset() override
            {
                hints = 0;
                // what the engine's own collectors start with: its square is still a number
                earlyOutThreshold.real = _mm_set1_ps(1.8446727e19f);
                count = 0;
            }

            void AddHit(const RE::hknpCollisionResult& a_hit) override
            {
                if (count == 0 || *a_hit.fraction < *nearest.fraction) {
                    nearest = a_hit;
                }
                ++count;
            }

            [[nodiscard]] bool HasHit() const override
            {
                return count > 0;
            }

            [[nodiscard]] std::int32_t GetNumHits() const override
            {
                return count;
            }

            [[nodiscard]] const RE::hknpCollisionResult* GetHits() const override
            {
                return &nearest;
            }

            std::int32_t count = 0;
            RE::hknpCollisionResult nearest{};
        };

        constexpr float RADIUS = 0.25f;
        constexpr float WAY = 10.0f;

        /**
         * Casts one sphere over the way along x against one at the origin, starting from `start`, and collects the hits.
         */
        void castSphere(RE::hknpCollisionQueryDispatcherBase& dispatcher, const RE::hknpShape& moving, const RE::hknpShape& standing, const RE::hkVector4f& start, Hits& hits)
        {
            CastQuery query{};
            query.base.filterData.materialId.value = 0xFFFF;
            query.shape = &moving;
            // the engine's own code fills the ray and its inverse
            RE::bhkPickData pick;
            const RE::hkVector4f end{ start.x + WAY, start.y, start.z, 0.0f };
            pick.SetStartEnd(RE::HK_TO_NI<RE::NiPoint3>(start), RE::HK_TO_NI<RE::NiPoint3>(end));
            query.ray = reinterpret_cast<const RE::hknpRayCastQuery&>(pick).ray;

            alignas(16) RE::hkTransformf from;
            from.SetIdentity();
            from.translation = { start.x, start.y, start.z, 0.0f };
            alignas(16) RE::hkTransformf origin;
            origin.SetIdentity();
            ShapeInfo movingInfo;
            movingInfo.toWorld = &from;
            ShapeInfo standingInfo;
            standingInfo.toWorld = &origin;
            RE::hknpQueryFilterData filterData{};
            filterData.materialId.value = 0xFFFF;
            QueryContext context;
            // the standing sphere is at the origin, so the way from one shape's space to the other's is the start itself
            dispatcher.CastShape(reinterpret_cast<RE::hknpCollisionQueryContext*>(&context),
                reinterpret_cast<const RE::hknpShapeCastQuery&>(query),
                reinterpret_cast<const RE::hknpShapeQueryInfo&>(movingInfo),
                &standing,
                filterData,
                reinterpret_cast<const RE::hknpShapeQueryInfo&>(standingInfo),
                from,
                false,
                &hits,
                nullptr);
        }
    }

    // The distance two spheres meet at is known, whatever the engine does on the way
    REBENCH_PROBE("S6", "dispatcher-cast", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the world's dispatcher casts a sphere of the probe's own at another: it hits where their radii meet, and nothing when it passes a meter beside it",
        },
        [](Context& ctx) -> Step {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* havok = RE::hknpBSWorld::FromBhkWorld(cell ? cell->GetbhkWorld() : nullptr);
            const auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (!havok || !havok->collisionQueryDispatcher || !router || !router->heap) {
                return Step::fail("no Havok world, or the thread has no Havok heap");
            }
            const auto makeSphere = [] {
                auto* shape = RE::hknpSphereShape::CreateSphereShape({ 0.0f, 0.0f, 0.0f }, RADIUS);
                RE::hkRefPtr<RE::hknpSphereShape> result{ shape };
                if (shape) {
                    shape->RemoveReference();
                }
                return result;
            };
            const auto moving = makeSphere();
            const auto standing = makeSphere();
            if (!moving || !standing) {
                return Step::fail("no sphere");
            }
            const RE::hknpBSWorld::ReadLock lock{ *havok };
            constexpr float DISTANCE = 5.0f;
            Hits hits;
            castSphere(*havok->collisionQueryDispatcher, *moving, *standing, { -DISTANCE, 0.0f, 0.0f, 0.0f }, hits);
            Hits misses;
            castSphere(*havok->collisionQueryDispatcher, *moving, *standing, { -DISTANCE, 1.0f, 0.0f, 0.0f }, misses);

            const float fraction = hits.count > 0 ? *hits.nearest.fraction : -1.0f;
            constexpr float EXPECTED = (DISTANCE - 2.0f * RADIUS) / WAY;
            ctx.note("hits", std::format("{} straight, {} beside", hits.count, misses.count));
            ctx.note("first", std::format("fraction {:.4f} of {:.4f}, at {}, normal {}", fraction, EXPECTED, text(hits.nearest.position), text(hits.nearest.normal)));
            if (hits.count == 0 || !isClose(fraction, EXPECTED, 0.005f)) {
                return Step::fail("the spheres don't meet where they should");
            }
            if (!isClose(std::abs(hits.nearest.normal.x), 1.0f, 0.02f)) {
                return Step::fail("the hit's normal isn't along the way");
            }
            return misses.count == 0 ? Step::pass() : Step::fail("a sphere that passes a meter beside hits");
        });
}
