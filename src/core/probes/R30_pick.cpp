// Round 30: what a pick does with the last members of bhkPickData, and the collector that lets one through trigger volumes. All
// picks go straight down from the player, or up from below, in the cell he is in.

#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/bhkPickData.h"
#include "RE/Bethesda/hknpBSFootIKCollector.h"
#include "RE/Havok/hknpAllHitsCollector.h"
#include "RE/Havok/hknpCollisionFlags.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r30_pick
{
    namespace
    {
        using namespace d_common;

        /**
         * What one pick found.
         */
        struct Found
        {
            bool hit = false;
            std::uint32_t body = 0x7FFFFFFF;
            float fraction = 1.0F;
            bool skipped = false;
            bool backface = false;

            [[nodiscard]] bool isSame(const Found& a_other) const
            {
                return hit && a_other.hit && body == a_other.body && std::abs(fraction - a_other.fraction) < 0.0001F;
            }

            [[nodiscard]] std::string text() const
            {
                return hit ? std::format("body {} at {:.4f}, back face {}", body, fraction, backface) : std::format("nothing, skipped {}", skipped);
            }
        };

        /**
         * Picks from a_from to a_to after a_set changed the pick's data.
         */
        template <class Set>
        Found pick(RE::bhkWorld& a_world, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, Set a_set)
        {
            RE::bhkPickData data;
            data.SetStartEnd(a_from, a_to);
            data.collisionFilter.filter = RE::CollisionLayers::ITEM_PICK_FILTER;
            a_set(data);
            Found found{ .hit = a_world.PickObject(data), .skipped = data.wasSkipped };
            if (found.hit) {
                found.body = data.result.hitBodyInfo.m_bodyId.value;
                found.fraction = data.GetHitFraction();
                found.backface = RE::bhkUtilFunctions::IsRaycastResultBackfaceHit(data.result, a_world);
            }
            return found;
        }

        void nothing(RE::bhkPickData&)
        {}

        Step picks(Context& ctx)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!world || !world->worldNP) {
                return Step::skip("the player's cell has no physics world");
            }
            auto& havok = *world->worldNP;
            const auto from = player->data.location + RE::NiPoint3(0.0F, 0.0F, 60.0F);
            const auto to = player->data.location - RE::NiPoint3(0.0F, 0.0F, 200.0F);
            const auto plain = pick(*world, from, to, nothing);
            ctx.note("plain", plain.text());
            if (!plain.hit) {
                return Step::skip("no ground below the player");
            }

            // the foot IK's collector: the same ground, and past it while it raises trigger events
            const auto pickWithFoot = [&] {
                RE::hknpBSFootIKCollector collector(*world);
                return pick(*world, from, to, [&](RE::bhkPickData& a_data) {
                    a_data.collector = reinterpret_cast<std::int64_t>(&collector);
                });
            };
            const auto foot = pickWithFoot();
            const RE::hknpBodyId ground{ plain.body };
            constexpr auto TRIGGER = std::to_underlying(RE::hknpCollisionFlagsEnum::kRaiseTriggerEvents);
            const auto flags = havok.GetBody(ground).flags;
            havok.EnableBodyFlags(ground, TRIGGER);
            const auto plainOnTrigger = pick(*world, from, to, nothing);
            const auto footOnTrigger = pickWithFoot();
            if ((flags & TRIGGER) == 0) {
                havok.DisableBodyFlags(ground, TRIGGER);
            }
            ctx.note("foot collector", foot.text());
            ctx.note("the ground as a trigger", std::format("plain: {}; foot collector: {}", plainOnTrigger.text(), footOnTrigger.text()));
            if (!foot.isSame(plain)) {
                return Step::fail("the foot IK's collector finds another ground");
            }
            if (!plainOnTrigger.isSame(plain) || (footOnTrigger.hit && footOnTrigger.body == plain.body)) {
                return Step::fail("a trigger doesn't stop a plain pick, or stops the foot IK's");
            }

            // a mask with the ground's layer, and one with all others
            const auto layer = havok.GetBody(ground).collisionFilterInfo & RE::CFilter::Flags::kLayerMask;
            const auto only = pick(*world, from, to, [&](RE::bhkPickData& a_data) {
                a_data.layerMask = 1ULL << layer;
            });
            const auto others = pick(*world, from, to, [&](RE::bhkPickData& a_data) {
                a_data.layerMask = ~(1ULL << layer);
            });
            ctx.note("by layer", std::format("layer {}: {}; the others: {}", layer, only.text(), others.text()));
            if (!only.isSame(plain) || (others.hit && others.body == plain.body)) {
                return Step::fail("layerMask isn't a mask of layers");
            }

            // the closest of all hits is the plain one; a collector of type 0 comes back sorted, and its functions read it
            RE::hknpAllHitsCollector every;
            RE::bhkPickData data;
            data.SetStartEnd(from, to);
            data.collisionFilter.filter = RE::CollisionLayers::ITEM_PICK_FILTER;
            data.collector = reinterpret_cast<std::int64_t>(&every);
            const auto asAnother = data.GetAllCollectorRayHitSize(); // still of type 3
            data.collectorType = 0;
            const bool hit = world->PickObject(data);
            const auto count = data.GetAllCollectorRayHitSize();
            float last = 0.0F;
            bool inOrder = true;
            for (std::int32_t i = 0; i < count; ++i) {
                RE::hknpCollisionResult result;
                inOrder = inOrder && data.GetAllCollectorRayHitAt(static_cast<std::uint32_t>(i), result) && result.fraction.val() >= last;
                last = result.fraction.val();
            }
            ctx.note("all hits", std::format("{} ({} of type 3), the first at {:.4f}, the last at {:.4f}", count, asAnother, data.result.fraction.val(), last));
            if (!hit || count < 1 || !inOrder || std::abs(data.result.fraction.val() - plain.fraction) > 0.0001F) {
                return Step::fail("a collector of type 0 isn't sorted");
            }

            // no version of the game adds to its count of picks: the probe does, and puts back the 0 that each update writes
            static const REL::Relocation<float*> picksDone{ REL::RelocationID(702049, 2704767) };
            const float before = std::exchange(*picksDone, 1.0E6F);
            const auto past = pick(*world, from, to, nothing);
            const auto must = pick(*world, from, to, [](RE::bhkPickData& a_data) {
                a_data.maySkip = false;
            });
            RE::bhkWorld::SetPickCountOverride(true);
            const auto lifted = pick(*world, from, to, nothing);
            RE::bhkWorld::SetPickCountOverride(false);
            const auto again = pick(*world, from, to, nothing);
            *picksDone = before;
            ctx.note("past the limit",
                std::format("{}; not to be skipped: {}; lifted: {}; put back: {}; the count was {}", past.text(), must.text(), lifted.text(), again.text(), before));
            if (past.hit || !past.skipped || !must.isSame(plain) || !lifted.isSame(plain) || again.hit || !again.skipped) {
                return Step::fail("maySkip, wasSkipped or SetPickCountOverride isn't what it says");
            }

            // the ground's top is a front, and what a ray from below meets first is a back or nothing
            const auto below = pick(*world, to, from, nothing);
            ctx.note("from below", below.text());
            return plain.backface ? Step::fail("the top of the ground is a back face") : Step::pass();
        }
    }

    REBENCH_PROBE("R30", "pick-data", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description =
                "picks of the ground: through the foot IK's collector while the ground raises trigger events, by a mask of layers, sorted, and past the limit of picks a frame",
        },
        picks);
}
