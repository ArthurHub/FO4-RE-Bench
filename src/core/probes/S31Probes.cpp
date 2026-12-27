// Slice S31: navmesh, pathing and combat. The navmesh queries work on the navmesh under a settler of the probe's own,
// which it deletes again; the rest reads or makes objects of its own.

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr std::uint32_t S31_SETTLER = 0x20593; // WorkshopNPC
        constexpr std::uint32_t S31_PLACING_FRAMES = 900;
        constexpr std::uint16_t NO_TRIANGLE = 0xFFFF;

        using Traversal = RE::BSPathingActorAttributes::TRAVERSAL_TYPE;

        std::string s31_className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no RTTI" : "null";
        }

        bool s31_near(const float a, const float b, const float epsilon)
        {
            return std::fabs(a - b) <= epsilon;
        }

        bool s31_samePoint(const RE::NiPoint3& a, const RE::NiPoint3& b, const float epsilon = 0.01f)
        {
            return s31_near(a.x, b.x, epsilon) && s31_near(a.y, b.y, epsilon) && s31_near(a.z, b.z, epsilon);
        }

        std::string s31_point(const RE::NiPoint3& a)
        {
            return std::format("({:.1f}, {:.1f}, {:.1f})", a.x, a.y, a.z);
        }

        /**
         * A float game setting by name; NaN when the collection has none.
         */
        float s31_setting(const std::string_view a_name)
        {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* setting = settings ? settings->GetSetting(a_name) : nullptr;
            return setting ? setting->GetFloat() : std::numeric_limits<float>::quiet_NaN();
        }

        /**
         * A request, the two triangle filters and the pathing singleton, each against its RTTI and what its engine
         * constructor sets.
         */
        std::string s31_checkObjects(Context& ctx)
        {
            const auto request = RE::PathingRequest::Create();
            if (!request || s31_className(request.get()) != "PathingRequest") {
                return std::format("PathingRequest::Create made {}", s31_className(request.get()));
            }
            const auto& attributes = request->actorAttributes;
            ctx.note("request",
                std::format("refs {}, actor {} x {}, traversal {:#x}, goal radius {}, start triangle {:#x}",
                    request->QRefCount(),
                    attributes.radius,
                    attributes.height,
                    attributes.traversalFlags.underlying(),
                    request->goal.goalRadius,
                    request->start.location.triangle));
            if (request->QRefCount() != 1 || !common::fEqual(attributes.radius, 35.0f) || !common::fEqual(attributes.height, 128.0f) ||
                !common::fEqual(request->goal.goalRadius, 35.0f) || request->start.location.triangle != NO_TRIANGLE ||
                !attributes.traversalFlags.all(Traversal::kCanWalk, Traversal::kCanSwim)) {
                return "the request doesn't hold its constructor's defaults (one reference, radius 35, height 128, goal radius 35, walks and swims, no triangle)";
            }

            const RE::FindTriangleForLocationTraversableFilter walker{ Traversal::kCanWalk, 100.0f, 50.0f };
            const RE::FindTriangleForLocationTraversableFilter floater{ { Traversal::kCanWalk, Traversal::kCanFloat }, 100.0f, 50.0f };
            const RE::FindTriangleForLocationWaterFilter water{ 7.0f, { Traversal::kCanSwim, Traversal::kCanFloat }, 100.0f, 50.0f };
            if (s31_className(&walker) != "FindTriangleForLocationTraversableFilter" || s31_className(&water) != "FindTriangleForLocationWaterFilter") {
                return std::format("the filters are {} and {}", s31_className(&walker), s31_className(&water));
            }
            if (!common::fEqual(walker.maxAbove, 100.0f) || !common::fEqual(walker.maxBelow, 50.0f) || walker.traversalFlags.get() != Traversal::kCanWalk ||
                floater.maxAbove < (std::numeric_limits<float>::max)() || !common::fEqual(water.waterHeight, 7.0f) || !water.canFloat || !common::fEqual(water.maxBelow, 50.0f)) {
                return std::format("filter fields: walker {}/{}/{:#x}, floater above {}, water {}/{}/{}",
                    walker.maxAbove,
                    walker.maxBelow,
                    walker.traversalFlags.underlying(),
                    floater.maxAbove,
                    water.waterHeight,
                    water.canFloat,
                    water.maxBelow);
            }

            const auto* pathing = RE::BSPathing::GetSingleton();
            if (s31_className(pathing) != "Pathing" || s31_className(&pathing->defaultFilter) != "FindTriangleForLocationFilterCheckDeltaZ") {
                return std::format("BSPathing's singleton is {}, its default filter {}", s31_className(pathing), pathing ? s31_className(&pathing->defaultFilter) : "-");
            }
            ctx.note("default filter", std::format("{} above, {} below", pathing->defaultFilter.maxAbove, pathing->defaultFilter.maxBelow));
            if (!common::fEqual(pathing->defaultFilter.maxAbove, 180.0f) || !common::fEqual(pathing->defaultFilter.maxBelow, 64.0f)) {
                return "the default filter isn't 180 above and 64 below, as BSPathing's constructor sets it";
            }
            return "";
        }

        /**
         * GetDeathForce against the eight fDeathForce settings it reads; the navmesh build's patch site against its bytes.
         */
        std::string s31_checkCombatAndSite(Context& ctx)
        {
            for (const bool ranged : { false, true }) {
                const std::string prefix = ranged ? "fDeathForceRanged" : "fDeathForce";
                const float damageMin = s31_setting(prefix + "DamageMin");
                const float damageMax = s31_setting(prefix + "DamageMax");
                const float forceMin = s31_setting(prefix + "ForceMin");
                const float forceMax = s31_setting(prefix + "ForceMax");
                if (std::isnan(damageMin) || std::isnan(damageMax) || std::isnan(forceMin) || std::isnan(forceMax) || common::fEqual(damageMin, damageMax)) {
                    return std::format("the {}* settings are missing or equal", prefix);
                }
                ctx.note(prefix, std::format("damage {}..{}, force {}..{}", damageMin, damageMax, forceMin, forceMax));
                for (const float damage : { 0.0f, damageMin, (damageMin + damageMax) / 2.0f, damageMax, damageMax * 4.0f + 100.0f, -damageMax }) {
                    const float share = std::clamp((std::fabs(damage) - damageMin) / (damageMax - damageMin), 0.0f, 1.0f);
                    const float expected = forceMin + (forceMax - forceMin) * share;
                    const float got = RE::CombatFormulas::GetDeathForce(damage, ranged);
                    if (!s31_near(got, expected, 0.001f * (std::max)(1.0f, std::fabs(expected)))) {
                        return std::format("GetDeathForce({}, {}) is {}, the settings give {}", damage, ranged, got, expected);
                    }
                }
            }

#ifdef ENABLE_FALLOUT_VR
            const auto& site = RE::VRHookSites::AppendNavmeshLoopEnd;
#else
            const auto& site = RE::FlatHookSites::AppendNavmeshLoopEnd;
#endif
            const auto at = site.address();
            if (!at) {
                return "the navmesh build's patch site has no address";
            }
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(at); // NOLINT(performance-no-int-to-ptr)
            if (site.Verify()) {
                ctx.note("patch site", std::format("{:#x}: the game's own mov r12d, 0FFFFh", at));
                return "";
            }
            // FRIK writes a 6-byte branch there (FF 25 or E9 and a nop)
            if (bytes[0] == 0xE9 || (bytes[0] == 0xFF && bytes[1] == 0x25)) {
                ctx.note("patch site", std::format("{:#x}: patched by another mod (branch {:02X})", at, bytes[0]));
                return "";
            }
            return std::format("the navmesh build's patch site at {:#x} holds {:02X} {:02X} {:02X}", at, bytes[0], bytes[1], bytes[2]);
        }

        // A settler placed in front of the player, ready once its AI and 3D are there.
        struct S31Actor
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            RE::Actor* actor = nullptr;
        };

        /**
         * Places the settler on the first call, then waits for its 3D and process. Null while it waits; "" once ready; else an error.
         */
        std::optional<std::string> s31_findActor(Context& ctx, S31Actor& placed)
        {
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(S31_SETTLER);
                if (!base) {
                    return "there is no settler";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 250.0f;
                position.y += std::cos(player.data.angle.z) * 250.0f;
                placed.handle = f4cf::game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the settler wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            placed.actor = reference ? reference->As<RE::Actor>() : nullptr;
            const auto* process = placed.actor ? placed.actor->currentProcess : nullptr;
            // a few seconds more, so the settler stands on the ground
            if (process && process->high && process->middleHigh && placed.actor->Get3D() && ++placed.waited > 120) {
                return "";
            }
            if (placed.waited > S31_PLACING_FRAMES || ctx.step() > S31_PLACING_FRAMES) {
                return "the settler's AI never ran";
            }
            return std::nullopt;
        }

        Step s31_finish(Context& ctx, S31Actor& placed, Step outcome)
        {
            if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            placed = {};
            return outcome;
        }

        /**
         * The edges of a_triangle: their vertices against the navmesh's own arrays, and the edge across each one, found
         * three ways, sharing its two vertices.
         */
        std::string s31_checkEdges(Context& ctx, const RE::BSNavmesh& a_navmesh, const std::uint16_t a_triangle)
        {
            const auto& corners = a_navmesh.triangles[a_triangle].vertices;
            int matched = 0;
            for (std::int32_t edge = 0; edge < 3; ++edge) {
                RE::NiPoint3 start;
                RE::NiPoint3 end;
                if (!a_navmesh.GetEdgeVertices(a_triangle, edge, &start, &end)) {
                    return std::format("GetEdgeVertices({}, {}) is false", a_triangle, edge);
                }
                if (!s31_samePoint(start, a_navmesh.vertices[corners[edge]].location) || !s31_samePoint(end, a_navmesh.vertices[corners[(edge + 1) % 3]].location)) {
                    return std::format("edge {}: GetEdgeVertices gives {} {}, the arrays {} {}",
                        edge,
                        s31_point(start),
                        s31_point(end),
                        s31_point(a_navmesh.vertices[corners[edge]].location),
                        s31_point(a_navmesh.vertices[corners[(edge + 1) % 3]].location));
                }
                RE::BSNavmesh* other = nullptr;
                std::uint16_t otherTriangle = NO_TRIANGLE;
                std::int32_t otherEdge = -1;
                const bool found = a_navmesh.GetMatchingEdge(a_triangle, edge, other, otherTriangle, otherEdge);

                RE::BSFastNavmeshEdgeHandle fast;
                fast.navmesh = const_cast<RE::BSNavmesh*>(&a_navmesh);
                fast.triangle = a_triangle;
                fast.edge = edge;
                RE::BSFastNavmeshEdgeHandle across;
                const bool fastFound = RE::BSNavmesh::GetMatchingEdge(fast, across);
                RE::BSTSmartPointer<RE::BSNavmesh> held;
                std::uint16_t heldTriangle = NO_TRIANGLE;
                const bool triFound = a_navmesh.GetMatchingTri(a_triangle, edge, held, heldTriangle);
                ctx.note(std::format("edge {}", edge),
                    std::format("type {}, across {} {} {}", static_cast<int>(RE::BSNavmesh::GetEdgeType(fast)), found, otherTriangle, otherEdge));
                if (found != fastFound || found != triFound) {
                    return std::format("edge {}: the matching edge found {}, through the handle {}, the triangle {}", edge, found, fastFound, triFound);
                }
                if (!found) {
                    continue;
                }
                if (across.navmesh != other || across.triangle != otherTriangle || across.edge != otherEdge || held.get() != other || heldTriangle != otherTriangle) {
                    return std::format("edge {}: the three answers differ ({} {}, {} {}, {})", edge, otherTriangle, otherEdge, across.triangle, across.edge, heldTriangle);
                }
                RE::NiPoint3 otherStart;
                RE::NiPoint3 otherEnd;
                if (!other || !other->GetEdgeVertices(otherTriangle, otherEdge, &otherStart, &otherEnd) || !s31_samePoint(otherStart, end, 1.0f) ||
                    !s31_samePoint(otherEnd, start, 1.0f)) {
                    return std::format("edge {}: the edge across ({} {}) doesn't run from {} back to {}", edge, otherTriangle, otherEdge, s31_point(end), s31_point(start));
                }
                ++matched;
            }
            ctx.note("edges with a neighbour", std::to_string(matched));
            return matched > 0 ? "" : "no edge of the settler's triangle has a neighbour";
        }

        /**
         * Every navmesh query from the settler's pathing location: the triangle found five ways, its height, normal and
         * grid cell, its edges, and the location set again three ways resolving to the same triangle.
         */
        std::string s31_checkNavmesh(Context& ctx, RE::Actor& a_actor)
        {
            auto request = RE::PathingRequest::Create();
            RE::BSTSmartPointer<RE::BSPathingRequest> asBase{ request };
            auto goal = a_actor.data.location;
            goal.x += std::sin(a_actor.data.angle.z) * 400.0f;
            goal.y += std::cos(a_actor.data.angle.z) * 400.0f;
            a_actor.BuildRequest(asBase, goal, a_actor.GetParentCell(), nullptr, 50.0f, nullptr, false);
            RE::BSPathingLocation location = request->start.location;
            const auto& point = location.location;
            ctx.note("settler", std::format("at {}, location {}, cell {}", s31_point(a_actor.data.location), s31_point(point), s31_className(location.cell.get())));

            if (!location.ResolveNavMeshInfo()) {
                return "no navmesh under the settler: run the slice in an exterior (coc SanctuaryExt)";
            }
            RE::BSTSmartPointer<RE::BSNavmesh> navmesh;
            std::uint16_t triangle = NO_TRIANGLE;
            if (!location.HasNavMeshData() || !location.GetNavMeshAndTriangle(navmesh, triangle) || !navmesh || triangle == NO_TRIANGLE) {
                return std::format("resolved, but HasNavMeshData {} and the navmesh {} triangle {:#x}", location.HasNavMeshData(), s31_className(navmesh.get()), triangle);
            }
            RE::BSTSmartPointer<RE::BSNavmesh> again;
            if (location.GetNavMesh() != navmesh.get() || !location.GetNavMesh(again) || again != navmesh) {
                return "the two GetNavMesh disagree with GetNavMeshAndTriangle";
            }
            ctx.note("navmesh", std::format("{}, triangle {} of {}, {} vertices", s31_className(navmesh.get()), triangle, navmesh->triangles.size(), navmesh->vertices.size()));
            if (s31_className(navmesh.get()) != "NavMesh" || triangle >= navmesh->triangles.size()) {
                return "the location's navmesh isn't a NavMesh, or its triangle is past the end";
            }
            if (location.GetBestNavMeshInfo() != navmesh->navmeshInfo) {
                return "GetBestNavMeshInfo isn't the info the navmesh points at";
            }

            auto& defaultFilter = RE::BSPathing::GetSingleton()->defaultFilter;
            float distanceZ = -1.0f;
            const auto byPoint = navmesh->FindTriangleForLocation(point);
            const auto byFilter = navmesh->FindTriangleForLocation(point, defaultFilter);
            const auto byDistance = navmesh->FindTriangleForLocation(point, defaultFilter, distanceZ);
            std::uint16_t closest = NO_TRIANGLE;
            bool inside = false;
            float closestDistance = -1.0f;
            const bool foundClosest = navmesh->FindClosestTriangleForLocation(point, closest, inside, &closestDistance);
            std::uint16_t closestFiltered = NO_TRIANGLE;
            bool insideFiltered = false;
            const bool foundFiltered = navmesh->FindClosestTriangleForLocation(point, defaultFilter, closestFiltered, insideFiltered, nullptr);
            ctx.note("found",
                std::format("{} {} {} (z off {}), closest {} {} {}, filtered {} {}",
                    byPoint,
                    byFilter,
                    byDistance,
                    distanceZ,
                    foundClosest,
                    closest,
                    inside,
                    foundFiltered,
                    closestFiltered));
            if (byPoint != triangle || byFilter != triangle || byDistance != triangle || !foundClosest || closest != triangle || !inside || !foundFiltered ||
                closestFiltered != triangle) {
                return "the triangle searches don't all find the location's triangle";
            }
            float insideZ = 0.0f;
            if (!navmesh->IsPointInsideTriangle(triangle, point, defaultFilter, insideZ) || !s31_near(std::fabs(insideZ), distanceZ, 0.01f)) {
                return std::format("IsPointInsideTriangle: off {} against FindTriangleForLocation's {}", insideZ, distanceZ);
            }

            float z = 0.0f;
            RE::NiPoint2 range;
            if (!navmesh->ComputeTriangleZForLocation(triangle, point, z) || !location.GetNavMeshZRange(range)) {
                return "ComputeTriangleZForLocation or GetNavMeshZRange is false";
            }
            ctx.note("height", std::format("plane {}, range {}..{}, settler {}", z, range.x, range.y, a_actor.data.location.z));
            if (!s31_near(z, a_actor.data.location.z, 64.0f) || z < range.x - 1.0f || z > range.y + 1.0f) {
                return "the triangle's height at the settler is far from its feet, or outside GetNavMeshZRange";
            }
            const auto normal = navmesh->GetNormal(triangle);
            if (!s31_near(normal.Length(), 1.0f, 0.01f) || std::fabs(normal.z) < 0.5f) {
                return std::format("the triangle's normal {} isn't a unit vector near upright", s31_point(normal));
            }
            RE::NiPoint3 low;
            RE::NiPoint3 high;
            if (!navmesh->GetBounds(low, high) || point.x < low.x || point.x > high.x || point.y < low.y || point.y > high.y) {
                return std::format("the navmesh's bounds {}..{} don't hold the settler", s31_point(low), s31_point(high));
            }
            const RE::BSTArray<std::uint16_t>* cell = nullptr;
            navmesh->meshGrid.GetTriangleData(point, cell);
            if (!cell || std::find(cell->begin(), cell->end(), triangle) == cell->end()) {
                return "the grid cell under the settler doesn't list its triangle";
            }
            const auto cellIndex = static_cast<std::uint32_t>(cell - navmesh->meshGrid.gridData);
            if (navmesh->GetTrianglesForGridCell(cellIndex) != cell) {
                return std::format("GetTrianglesForGridCell({}) isn't the cell GetTriangleData found", cellIndex);
            }
            ctx.note("triangle",
                std::format("water {}, cover index of edge 0 {}, grid cell {} of {} triangles",
                    navmesh->IsWaterTriangle(triangle),
                    navmesh->GetCoverIndexForEdge(triangle, 0),
                    cellIndex,
                    cell->size()));
            if (!navmesh->coverArray.empty()) {
                ctx.note("first cover dynamic", navmesh->IsCoverEdgeDynamic(0) ? "true" : "false");
            }

            RE::BSFastNavmeshTriLocation fast;
            if (!location.GetFastNavMeshTriLocation(fast) || fast.navmesh != navmesh.get() || fast.triangle != triangle || !s31_samePoint(fast.location, point)) {
                return "GetFastNavMeshTriLocation doesn't hold the location's navmesh, triangle and point";
            }
            if (const auto edges = s31_checkEdges(ctx, *navmesh, triangle); !edges.empty()) {
                return edges;
            }

            // the same point set again three ways
            RE::BSPathingLocation moved = location;
            moved.SetLocation(point);
            if (moved.triangle != NO_TRIANGLE || !moved.ResolveToClosestNavmeshAndTriangle() || moved.triangle != triangle) {
                return std::format("after SetLocation, ResolveToClosestNavmeshAndTriangle finds {:#x}", moved.triangle);
            }
            RE::BSPathingLocation inCell;
            inCell.SetLocationAndCell(point, location.cell);
            RE::FindTriangleForLocationTraversableFilter walker{ request->actorAttributes.traversalFlags, 180.0f, 64.0f };
            if (!inCell.ResolveNavMeshInfo(walker) || inCell.triangle != triangle) {
                return std::format("after SetLocationAndCell, ResolveNavMeshInfo with the settler's traversal finds {:#x}", inCell.triangle);
            }
            RE::BSPathingLocation onInfo = location;
            onInfo.SetNavMeshInfo(location.GetBestNavMeshInfo());
            const bool infoOnly = onInfo.ResolveNavMeshInfoOnly();
            if (onInfo.triangle != NO_TRIANGLE && !infoOnly) {
                return "ResolveNavMeshInfoOnly failed on a location put on its navmesh";
            }
            if (!onInfo.ResolveToClosestNavmeshAndTriangle(walker) || onInfo.triangle != triangle) {
                return std::format("after SetNavMeshInfo, ResolveToClosestNavmeshAndTriangle finds {:#x}", onInfo.triangle);
            }
            RE::BSPathingLocation setUp;
            setUp.SetupData(point, location.cell);
            ctx.note("SetupData", std::format("triangle {:#x}, navmesh {}", setUp.triangle, setUp.navMesh != nullptr));
            // IsCloseTo: both cells set and in one space, then the points within the distance (OG 0x76B920)
            RE::BSPathingLocation shifted = location;
            shifted.location.x += 10.0f;
            const bool self = location.IsCloseTo(location, 1.0f);
            const bool within20 = location.IsCloseTo(shifted, 20.0f);
            const bool within5 = location.IsCloseTo(shifted, 5.0f);
            ctx.note("IsCloseTo",
                std::format("itself {}, 10 units off within 20 {}, within 5 {}; the SetLocation copy {}", self, within20, within5, location.IsCloseTo(moved, 1.0f)));
            if (!self || !within20 || within5) {
                return "IsCloseTo doesn't measure the distance between two locations of one cell";
            }
            return "";
        }
    }

    REBENCH_PROBE("S31", "pathing-objects", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .description = "PathingRequest::Create makes a PathingRequest with its constructor's defaults; the triangle filters' constructors make what RTTI says with the fields "
                           "given; BSPathing's singleton is the Pathing, with a 180/64 default filter",
        },
        [](Context& ctx) -> Step {
            const auto error = s31_checkObjects(ctx);
            return error.empty() ? Step::pass() : Step::fail(error);
        });

    REBENCH_PROBE("S31", "death-force-and-patch-site", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description =
                "GetDeathForce is the fDeathForce settings' line for ranged and close blows; the navmesh build's patch site holds its mov r12d, 0FFFFh or another mod's branch",
        },
        [](Context& ctx) -> Step {
            const auto error = s31_checkCombatAndSite(ctx);
            return error.empty() ? Step::pass() : Step::fail(error);
        });

    REBENCH_PROBE("S31", "navmesh-queries", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "a settler's pathing location resolves to a NavMesh triangle that five searches find, whose plane is at its feet, whose grid cell lists it and whose "
                           "edges meet their neighbours'; set again three ways it resolves the same",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<S31Actor>();
            const auto found = s31_findActor(ctx, placed);
            if (!found) {
                return Step::next();
            }
            if (!found->empty()) {
                return s31_finish(ctx, placed, Step::fail(*found));
            }
            const auto error = s31_checkNavmesh(ctx, *placed.actor);
            return s31_finish(ctx, placed, error.empty() ? Step::pass() : Step::fail(error));
        });
}
