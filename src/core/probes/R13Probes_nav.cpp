// The r13 nav markers, in three parts:
// - navmeshes (r13_nav_mesh): the editors on navmeshes of the probe's own given the data each call acts on, and
//   BSNavmesh::Read on the engine's master-file stream over the live navmesh's own NVNM record;
// - the cell loader (r13_nav_cells): each function brought about the way its engine callers do (a load-time watch, the
//   linked-area preload and preemptive unload settings in one byName cycle, a save of the probe's own, a quit);
// - worlds (r13_nav_world): TESWorldSpace's clears and editors on worlds of the probe's own, filled first.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <thread>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r13_nav_mesh
{
    namespace
    {
        using namespace d_common;
        constexpr std::uint16_t NO_TRIANGLE = 0xFFFF;
        constexpr std::uint32_t DISABLED = 0x20;
        constexpr std::int8_t CLOSED_DOOR = 0x08;
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr std::int32_t NVNM = 0x4D4E564E; // 'NVNM'

        /**
         * A NavMesh of the probe's own, as its form factory makes it: no form ID, in no cell, empty, with its
         * triangleToObstacleMap (the BSNavmesh ctor allocates it, VR 0x2536740).
         */
        RE::NavMesh* makeNavMesh()
        {
            auto* factory = RE::ConcreteFormFactory<RE::NavMesh>::GetFormFactory();
            return factory ? factory->Create() : nullptr;
        }

        bool samePoint(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right)
        {
            return common::fEqual(a_left.x, a_right.x) && common::fEqual(a_left.y, a_right.y) && common::fEqual(a_left.z, a_right.z);
        }

        /**
         * The navmesh under the player (BuildRequest's goal cell for the player's own position, then ResolveNavMeshInfo).
         */
        RE::BSNavmesh* navmeshAtPlayer(std::string& a_why)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const RE::NiPoint3 position = player.data.location;
            auto request = RE::PathingRequest::Create();
            RE::BSTSmartPointer<RE::BSPathingRequest> asBase{ request };
            player.BuildRequest(asBase, position, player.GetParentCell(), nullptr, 50.0f, nullptr, false);
            const RE::BSTSmartPointer<RE::BSPathingCell> cell = request->goal.location.cell;
            if (!cell) {
                a_why = "BuildRequest gave the player's own position no pathing cell";
                return nullptr;
            }
            RE::BSPathingLocation location;
            location.SetLocationAndCell(position, cell);
            if (!location.ResolveNavMeshInfo()) {
                a_why = "no navmesh under the player: run it in an exterior (coc SanctuaryExt)";
                return nullptr;
            }
            return location.GetNavMesh();
        }

        /**
         * The neighbour across a_triangle's edge a_edge through the tested GetMatchingEdge; NO_TRIANGLE at an open edge.
         */
        std::uint16_t neighbour(const RE::BSNavmesh& a_mesh, const std::uint16_t a_triangle, const std::int32_t a_edge)
        {
            RE::BSNavmesh* other = nullptr;
            std::uint16_t triangle = NO_TRIANGLE;
            std::int32_t edge = -1;
            if (!a_mesh.GetMatchingEdge(a_triangle, a_edge, other, triangle, edge) || other != &a_mesh) {
                return NO_TRIANGLE;
            }
            return triangle;
        }

        RE::BSNavmeshTriangle makeTriangle(const std::uint16_t a_first, const std::uint16_t a_second, const std::uint16_t a_third)
        {
            RE::BSNavmeshTriangle triangle{};
            triangle.vertices[0] = a_first;
            triangle.vertices[1] = a_second;
            triangle.vertices[2] = a_third;
            triangle.triangles[0] = triangle.triangles[1] = triangle.triangles[2] = NO_TRIANGLE;
            return triangle;
        }

        // ---- R13/nav-mesh-links: LinkAdjacentTriangleEdges, ClearDisabledTriangleLinks, CloneTriangleSettings,
        //      ClearPrecuts, CreatePortal

        Step linksStep(Context& ctx)
        {
            auto* first = makeNavMesh();
            auto* second = makeNavMesh();
            if (!first || !second) {
                return Step::fail("the NavMesh factory made nothing");
            }
            RE::BSNavmesh& mesh = *first;
            RE::BSNavmesh& other = *second;
            std::optional<std::string> why;
            const auto expect = [&](const bool a_holds, std::string a_what) {
                if (!why && !a_holds) {
                    why = std::move(a_what);
                }
            };
            // T0 (v0 v1 v2) and T1 (v1 v3 v2) share the edge v1-v2: T0's edge 1, T1's edge 2; T2 (v4 v5 v6) stands alone
            const RE::NiPoint3 base{ 1.0e6F, 1.0e6F, 0.0F };
            for (const auto& [x, y] : std::array<std::pair<float, float>, 7>{
                     { { 0.0F, 0.0F }, { 100.0F, 0.0F }, { 0.0F, 100.0F }, { 100.0F, 100.0F }, { 300.0F, 0.0F }, { 400.0F, 0.0F }, { 300.0F, 100.0F } } }) {
                mesh.AddVertex(RE::BSNavmeshVertex{ { base.x + x, base.y + y, 0.0F } });
            }
            mesh.AddTriangle(makeTriangle(0, 1, 2));
            mesh.AddTriangle(makeTriangle(1, 3, 2));
            mesh.AddTriangle(makeTriangle(4, 5, 6));
            expect(mesh.triangles.size() == 3 && neighbour(mesh, 0, 1) == NO_TRIANGLE, "the probe's three triangles weren't added unlinked");

            // LinkAdjacentTriangleEdges: T0 edge 1 <-> T1 edge 2, every other edge open
            mesh.LinkAdjacentTriangleEdges();
            expect(neighbour(mesh, 0, 1) == 1 && neighbour(mesh, 1, 2) == 0, "LinkAdjacentTriangleEdges didn't link the shared edge both ways");
            expect(neighbour(mesh, 0, 0) == NO_TRIANGLE && neighbour(mesh, 1, 0) == NO_TRIANGLE && neighbour(mesh, 2, 0) == NO_TRIANGLE,
                "LinkAdjacentTriangleEdges linked an edge no other triangle shares");

            // ClearDisabledTriangleLinks: T1 disabled (flag 0x20) -> T0's link to it goes, T1's own (skipped) stays
            mesh.triangles[1].triangleFlags |= DISABLED;
            const auto disabledLinks = mesh.disabledLinks.size();
            mesh.ClearDisabledTriangleLinks();
            expect(neighbour(mesh, 0, 1) == NO_TRIANGLE, "ClearDisabledTriangleLinks left T0 linked to its disabled neighbour");
            expect(mesh.triangles[1].triangles[2] == 0, "ClearDisabledTriangleLinks changed the disabled triangle's own link");
            ctx.note("disabledLinks", std::format("{} -> {} (the call doesn't use the array)", disabledLinks, mesh.disabledLinks.size()));
            mesh.triangles[1].triangleFlags &= ~DISABLED;
            mesh.LinkAdjacentTriangleEdges();
            expect(neighbour(mesh, 0, 1) == 1, "LinkAdjacentTriangleEdges didn't link T0 back to the re-enabled T1");

            // CloneTriangleSettings(T0 -> T2): T2 keeps only its bit 11, takes T0's bits 13-15, height and traversal, and
            // joins T0's precuts (the engine's AddPrecut). A precut of the probe's on T0 first, in the engine's form
            // (a heap BSTArray<u16> per ID, as AddPrecut VR 0x2541890 makes it)
            auto* precut = new RE::BSTArray<std::uint16_t>();
            precut->push_back(0);
            mesh.precuts.emplace(0x777u, precut);
            mesh.triangles[0].triangleFlags = 0xA000 | 0x0400;
            mesh.triangles[0].height = 12.5F;
            mesh.triangles[0].traversalFlags = 0x5A;
            mesh.triangles[2].triangleFlags = 0x0800 | 0x0400 | 0x0010;
            mesh.triangles[2].height = 0.0F;
            mesh.triangles[2].traversalFlags = 0x01;
            mesh.CloneTriangleSettings(0, 2);
            const auto& cloned = mesh.triangles[2];
            ctx.note("clone", std::format("flags {:X}, height {}, traversal {:X}", cloned.triangleFlags, cloned.height, static_cast<std::uint8_t>(cloned.traversalFlags)));
            expect(cloned.triangleFlags == (0x0800u | 0xA000u), "CloneTriangleSettings didn't give the target its bit 11 and the source's bits 13-15");
            expect(common::fEqual(cloned.height, 12.5F) && cloned.traversalFlags == 0x5A, "CloneTriangleSettings didn't copy the height and traversal");
            const auto found = mesh.precuts.find(0x777u);
            expect(mesh.precuts.size() == 1 && found != mesh.precuts.end() && found->second == precut && std::ranges::find(*precut, std::uint16_t{ 2 }) != precut->end(),
                "CloneTriangleSettings didn't add the target to the source's precut");

            // ClearPrecuts: precuts empty, activePrecuts as it was. 1.10.984+ free each array; og and VR leave it (its
            // value destructor is `ret`, VR 0x7396F0), so the probe doesn't touch the array after
            const auto active = mesh.activePrecuts.size();
            mesh.ClearPrecuts();
            expect(mesh.precuts.empty(), "ClearPrecuts left precuts");
            expect(mesh.activePrecuts.size() == active, "ClearPrecuts changed activePrecuts");

            // CreatePortal to the second navmesh (to the navmesh itself it does nothing): T0's open edge 0 <-> U0's edge 2
            other.AddVertex(RE::BSNavmeshVertex{ { base.x, base.y, 0.0F } });
            other.AddVertex(RE::BSNavmeshVertex{ { base.x + 100.0F, base.y, 0.0F } });
            other.AddVertex(RE::BSNavmeshVertex{ { base.x, base.y - 100.0F, 0.0F } });
            other.AddTriangle(makeTriangle(0, 1, 2));
            const RE::BSFastNavmeshEdgeHandle here{ { &mesh, 0 }, 0 };
            const RE::BSFastNavmeshEdgeHandle there{ { &other, 0 }, 2 };
            expect(RE::BSNavmesh::GetEdgeType(here) == RE::EDGE_EXTRA_INFO_TYPE::kInvalid, "T0's edge 0 has an edge type before CreatePortal");
            const auto infos = mesh.extraEdgeInfo.size();
            const auto otherInfos = other.extraEdgeInfo.size();
            mesh.CreatePortal(0, 0, &mesh, 1, 0);
            expect(mesh.extraEdgeInfo.size() == infos, "CreatePortal to the navmesh itself added an edge info");
            mesh.CreatePortal(0, 0, &other, 0, 2);
            ctx.note("CreatePortal", std::format("edge infos {} -> {}, the other's {} -> {}", infos, mesh.extraEdgeInfo.size(), otherInfos, other.extraEdgeInfo.size()));
            if (mesh.extraEdgeInfo.size() == infos + 1 && other.extraEdgeInfo.size() == otherInfos + 1) {
                const auto& mine = mesh.extraEdgeInfo[static_cast<std::uint32_t>(infos)];
                const auto& theirs = other.extraEdgeInfo[static_cast<std::uint32_t>(otherInfos)];
                expect(mine.portal.otherMeshID == other.QNavmeshID() && mine.portal.triangle == 0 && mine.portal.edgeIndex == 2,
                    "CreatePortal's edge info doesn't name the other navmesh's triangle and edge");
                expect(theirs.portal.otherMeshID == mesh.QNavmeshID() && theirs.portal.triangle == 0 && theirs.portal.edgeIndex == 0,
                    "CreatePortal's edge info on the other navmesh doesn't point back");
                expect((mesh.triangles[0].triangleFlags & 1) && mesh.triangles[0].triangles[0] == infos && (other.triangles[0].triangleFlags & 4) &&
                           other.triangles[0].triangles[2] == otherInfos,
                    "CreatePortal didn't make both edges portal edges onto their infos");
                expect(RE::BSNavmesh::GetEdgeType(here) == RE::EDGE_EXTRA_INFO_TYPE::kPortal && RE::BSNavmesh::GetEdgeType(there) == RE::EDGE_EXTRA_INFO_TYPE::kPortal,
                    "after CreatePortal GetEdgeType doesn't see a portal on both edges");
            } else {
                expect(false, "CreatePortal didn't add one edge info to each navmesh");
            }
            mesh.DoClearNavMesh();
            other.DoClearNavMesh();
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R13/nav-mesh-obstacles: AddObstacle, RemoveObstacle, ClearAllObstacles, AddObstacleUndoData, AddClosedDoor,
        //      ClearAllClosedDoors, on a navmesh of the probe's under a toolbox of the probe's

        using ObstacleArray = RE::BSTArray<RE::NiPointer<RE::BSNavmeshObstacleData>>;

        /**
         * The engine's obstacles of a reference's 3D, one per collision object, as NavMeshObstacleManager gathers them
         * (no manager state: a free function, VR 0x74E280); a_force takes every collision object whatever its layer.
         */
        void gatherObstacles(RE::TESObjectREFR* a_reference, const bool a_force, ObstacleArray& a_out)
        {
            using func_t = void (*)(RE::TESObjectREFR*, bool, ObstacleArray&);
            static REL::Relocation<func_t> func{ REL::VariantID(397955, 2212490, 0x74E280) };
            func(a_reference, a_force, a_out);
        }

        /**
         * A PathingDoor for a reference's form ID, made by the engine's creator (VR 0x75ABA0: 0x78 bytes, then the
         * ctor; its first argument is unused on every runtime); reference count 0.
         */
        RE::BSPathingDoor* makePathingDoor(const RE::TESFormID a_reference)
        {
            using func_t = RE::BSPathingDoor* (*)(void*, std::uint32_t);
            static REL::Relocation<func_t> func{ REL::VariantID(927621, 2212634, 0x75ABA0) };
            return func(nullptr, a_reference);
        }

        /**
         * Whether the live navmesh's triangles turn counter-clockwise seen from above, by the sign most of them give.
         */
        bool liveTurnsLeft(const RE::BSNavmesh& a_live)
        {
            std::int32_t balance = 0;
            const auto count = std::min<std::uint32_t>(a_live.triangles.size(), 400);
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto& t = a_live.triangles[i];
                const auto& a = a_live.vertices[t.vertices[0]].location;
                const auto& b = a_live.vertices[t.vertices[1]].location;
                const auto& c = a_live.vertices[t.vertices[2]].location;
                const float cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
                balance += cross > 0.0F ? 1 : -1;
            }
            return balance >= 0;
        }

        /**
         * A_cells x a_cells squares of a_size around a_centre, two triangles each, turning as the live navmesh's do;
         * linked by LinkAdjacentTriangleEdges and gridded by CreateGrid.
         */
        void buildGrid(RE::BSNavmesh& a_mesh, const RE::NiPoint3& a_centre, const std::uint16_t a_cells, const float a_size, const bool a_left)
        {
            const float origin = -a_size * a_cells / 2.0F;
            for (std::uint16_t j = 0; j <= a_cells; ++j) {
                for (std::uint16_t i = 0; i <= a_cells; ++i) {
                    a_mesh.AddVertex(RE::BSNavmeshVertex{ { a_centre.x + origin + a_size * i, a_centre.y + origin + a_size * j, a_centre.z } });
                }
            }
            const auto at = [&](const std::uint16_t a_i, const std::uint16_t a_j) {
                return static_cast<std::uint16_t>(a_j * (a_cells + 1) + a_i);
            };
            for (std::uint16_t j = 0; j < a_cells; ++j) {
                for (std::uint16_t i = 0; i < a_cells; ++i) {
                    const auto a = at(i, j), b = at(i + 1, j), c = at(i, j + 1), d = at(i + 1, j + 1);
                    a_mesh.AddTriangle(a_left ? makeTriangle(a, b, c) : makeTriangle(a, c, b));
                    a_mesh.AddTriangle(a_left ? makeTriangle(b, d, c) : makeTriangle(b, c, d));
                }
            }
            a_mesh.LinkAdjacentTriangleEdges();
            a_mesh.CreateGrid();
        }

        std::uint32_t countFlagged(const RE::BSNavmesh& a_mesh, const std::uint32_t a_flag)
        {
            return static_cast<std::uint32_t>(std::ranges::count_if(a_mesh.triangles, [&](const auto& a_triangle) {
                return (a_triangle.triangleFlags & a_flag) != 0;
            }));
        }

        struct ObstacleState
        {
            RE::ObjectRefHandle placed;
            RE::TESFormID formId = 0;
            std::uint32_t loadedAt = 0;
        };

        void removeToolbox(Context& ctx, ObstacleState& a_state)
        {
            if (const auto reference = a_state.placed ? a_state.placed.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_state.placed = {};
        }

        /**
         * The obstacle and closed-door editors on the probe's navmesh: a_obstacle is the engine's own of the toolbox.
         */
        std::optional<std::string> judgeObstacles(Context& ctx, RE::BSNavmesh& a_mesh, RE::NiPointer<RE::BSNavmeshObstacleData>& a_obstacle, const RE::TESFormID a_door)
        {
            const bool hasUndoIndex = REL::Module::IsNG() || REL::Module::IsVR(); // GetUndoDataIndexForObstacle isn't on 1.10.163
            RE::BSTArray<std::uint16_t> overlapped;
            a_mesh.GetOverlappedTriangleList(a_obstacle, RE::NiPoint3{}, overlapped);
            ctx.note("overlapped", std::format("{} of {} triangles", overlapped.size(), a_mesh.triangles.size()));
            if (overlapped.empty()) {
                return "the toolbox's obstacle overlaps none of the probe's triangles";
            }

            // closed doors first, on the uncut navmesh: AddClosedDoor marks each overlapped triangle (traversal bit 3) and
            // lists the door on it once; ClearAllClosedDoors takes them all and the marks
            RE::BSTSmartPointer<RE::BSPathingDoor> door{ makePathingDoor(a_door) };
            if (!door || className(door.get()) != "PathingDoor") {
                return "the engine's creator made no PathingDoor";
            }
            const bool added = a_mesh.AddClosedDoor(door, a_obstacle);
            const auto doors = a_mesh.closedDoors.size();
            ctx.note("AddClosedDoor", std::format("{}: {} closed doors, door references {}", added, doors, door->QRefCount()));
            if (doors == 0) {
                return "AddClosedDoor listed the door on no triangle";
            }
            std::set<std::uint16_t> doorTriangles;
            for (const auto& info : a_mesh.closedDoors) {
                if (info.door.get() != door.get() || !doorTriangles.insert(info.triangleIndex).second) {
                    return "closedDoors holds another door, or the door twice on a triangle";
                }
                if (!(a_mesh.triangles[info.triangleIndex].traversalFlags & CLOSED_DOOR)) {
                    return "AddClosedDoor didn't mark a door's triangle";
                }
            }
            if (door->QRefCount() != 1 + doors) {
                return std::format("the door has {} references for {} closed-door entries and the probe's", door->QRefCount(), doors);
            }
            RE::BSScrapArray<RE::BSTSmartPointer<RE::BSPathingDoor>> listed;
            const auto first = *doorTriangles.begin();
            if (!a_mesh.GetClosedDoorInfoForTriangle(first, listed) || listed.size() != 1 || listed[0].get() != door.get()) {
                return "GetClosedDoorInfoForTriangle doesn't give the door on its triangle";
            }
            listed.clear();
            a_mesh.ClearAllClosedDoors();
            if (!a_mesh.closedDoors.empty()) {
                return "ClearAllClosedDoors left closed doors";
            }
            if (std::ranges::any_of(a_mesh.triangles, [](const auto& a_t) {
                    return (a_t.traversalFlags & CLOSED_DOOR) != 0;
                })) {
                return "ClearAllClosedDoors left a triangle marked";
            }
            if (door->QRefCount() != 1 || a_mesh.GetClosedDoorInfoForTriangle(first, listed)) {
                return "ClearAllClosedDoors didn't release the door";
            }

            // AddObstacle cuts the obstacle in: one undo data that names it, triangles mapped to it, more triangles
            const auto triangles = a_mesh.triangles.size();
            const auto vertices = a_mesh.vertices.size();
            if (!a_mesh.AddObstacle(a_obstacle)) {
                return "AddObstacle answered false on an obstacle over the probe's triangles";
            }
            const auto* map = a_mesh.triangleToObstacleMap;
            ctx.note("AddObstacle",
                std::format("triangles {} -> {}, vertices {} -> {}, disabled {}, mapped {}",
                    triangles,
                    a_mesh.triangles.size(),
                    vertices,
                    a_mesh.vertices.size(),
                    countFlagged(a_mesh, DISABLED),
                    map ? map->size() : 0));
            if (a_mesh.obstacles.size() != 1) {
                return "AddObstacle didn't add one undo data";
            }
            if (hasUndoIndex && a_mesh.GetUndoDataIndexForObstacle(a_obstacle) != 0) {
                return "after AddObstacle GetUndoDataIndexForObstacle doesn't find the obstacle's undo data";
            }
            if (!map || map->empty()) {
                return "AddObstacle mapped no triangle to the obstacle";
            }
            RE::NiPointer<RE::BSNavmeshObstacleData> mapped;
            if (!a_mesh.GetObstacleForTriangle(map->begin()->first, mapped) || mapped.get() != a_obstacle.get()) {
                return "GetObstacleForTriangle doesn't give the obstacle on a triangle the cut mapped";
            }
            if (a_mesh.triangles.size() == triangles && countFlagged(a_mesh, DISABLED) == 0) {
                return "AddObstacle changed no triangle";
            }

            // RemoveObstacle undoes that cut: the counts are back, no triangle is disabled
            static_cast<void>(a_mesh.RemoveObstacle(0, false));
            ctx.note("RemoveObstacle", std::format("triangles {}, vertices {}, disabled {}", a_mesh.triangles.size(), a_mesh.vertices.size(), countFlagged(a_mesh, DISABLED)));
            if (!a_mesh.obstacles.empty() || a_mesh.triangles.size() != triangles || a_mesh.vertices.size() != vertices || countFlagged(a_mesh, DISABLED) != 0) {
                return "RemoveObstacle didn't undo the cut";
            }

            // ClearAllObstacles after a second cut; the undo data kept by the probe goes back in by AddObstacleUndoData
            if (!a_mesh.AddObstacle(a_obstacle) || a_mesh.obstacles.size() != 1) {
                return "the second AddObstacle didn't cut";
            }
            RE::NiPointer<RE::BSNavmeshObstacleUndoData> undo = a_mesh.obstacles[0];
            const auto held = undo->refCount;
            a_mesh.ClearAllObstacles(false);
            if (!a_mesh.obstacles.empty() || a_mesh.triangles.size() != triangles || a_mesh.vertices.size() != vertices || undo->refCount != held - 1) {
                return "ClearAllObstacles didn't undo the cut and release its undo data";
            }
            a_mesh.AddObstacleUndoData(undo.get());
            if (a_mesh.obstacles.size() != 1 || a_mesh.obstacles[0].get() != undo.get() || undo->refCount != held) {
                return "AddObstacleUndoData didn't append the undo data with a reference";
            }
            if (hasUndoIndex && a_mesh.GetUndoDataIndexForObstacle(a_obstacle) != 0) {
                return "GetUndoDataIndexForObstacle doesn't find the obstacle through the undo data put back";
            }
            // the navmesh is uncut now: DoClearNavMesh drops the undo data without replaying it
            return std::nullopt;
        }

        Step obstaclesStep(Context& ctx)
        {
            auto& state = ctx.state<ObstacleState>();
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                if (!base) {
                    return Step::fail("no toolbox base");
                }
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 200.0F;
                position.y += std::cos(player.data.angle.z) * 200.0F;
                state.placed = f4cf::game::placeInWorld(*base, position, 0.0F);
                const auto reference = state.placed ? state.placed.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the toolbox wasn't placed");
                }
                state.formId = reference->GetFormID();
                ctx.ownRef(state.formId);
                return Step::next();
            }
            const auto reference = state.placed ? state.placed.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return Step::fail("the toolbox is gone");
            }
            // its 3D, then 30 frames for its collision to settle
            if (!reference->Get3D()) {
                if (ctx.frame() > 400) {
                    removeToolbox(ctx, state);
                    return Step::fail("the toolbox's 3D never loaded");
                }
                return Step::next();
            }
            if (state.loadedAt == 0) {
                state.loadedAt = ctx.frame();
            }
            if (ctx.frame() < state.loadedAt + 30) {
                return Step::next();
            }
            std::string why;
            auto* live = navmeshAtPlayer(why);
            if (!live) {
                removeToolbox(ctx, state);
                return Step::fail(why);
            }
            std::optional<std::string> failure;
            {
                ObstacleArray obstacles;
                gatherObstacles(reference.get(), true, obstacles);
                ctx.note("obstacles", std::format("{} from the toolbox", obstacles.size()));
                auto* own = obstacles.empty() ? nullptr : makeNavMesh();
                if (obstacles.empty() || className(obstacles[0].get()) != "BSNavmeshObstacleData") {
                    failure = "GatherObstaclesForReference gave the toolbox no BSNavmeshObstacleData";
                } else if (!own) {
                    failure = "the NavMesh factory made nothing";
                } else {
                    buildGrid(*own, reference->data.location, 6, 48.0F, liveTurnsLeft(*live));
                    failure = judgeObstacles(ctx, *own, obstacles[0], state.formId);
                    own->DoClearNavMesh();
                }
            }
            removeToolbox(ctx, state);
            return failure ? Step::fail(*failure) : Step::pass();
        }

        // ---- R13/nav-mesh-read: BSNavmesh::Read (and BSNavmeshGrid::Read in it, watched at its call) on the engine's
        //      PathingStreamMasterFileRead over the live navmesh's NVNM record

        /**
         * The engine's master-file stream as its navmesh loader builds it (og 857218 / VR 0x2DD720): its vtable, the
         * read position in the chunk's bytes, and the file whose form IDs it maps. Its slots copy from the position.
         */
        struct MasterFileStream
        {
            std::uintptr_t vtable;
            const char* position;
            RE::TESFile* file;
        };

        struct ReadResult
        {
            std::string error;
            std::uint32_t chunkSize = 0;
            std::size_t consumed = 0;
        };

        /**
         * On a thread of its own, as the engine's loaders read: the worker's copy of a_file, at a_form's record, its NVNM
         * chunk read into a buffer and through the master-file stream into a_mesh by CL's BSNavmesh::Read.
         */
        void readRecord(RE::TESFile* a_file, RE::TESForm* a_form, RE::BSNavmesh* a_mesh, ReadResult& a_out)
        {
            auto* copy = a_file->GetThreadSafeFile(0x10000);
            if (!copy || copy == a_file) {
                a_out.error = "no thread-safe copy of the navmesh's file for the worker";
                return;
            }
            if (!copy->FindForm(a_form)) {
                a_out.error = "FindForm doesn't find the navmesh's record in its file";
                return;
            }
            for (std::uint32_t i = 0; i < 64 && copy->currentchunkID.underlying() != NVNM; ++i) {
                if (!copy->NextChunk()) {
                    break;
                }
            }
            if (copy->currentchunkID.underlying() != NVNM) {
                a_out.error = "the navmesh's record has no NVNM chunk";
                return;
            }
            a_out.chunkSize = copy->actualChunkSize;
            std::vector<char> bytes(a_out.chunkSize);
            if (!copy->GetChunkData(bytes.data(), a_out.chunkSize)) {
                a_out.error = "GetChunkData didn't read the NVNM chunk";
                return;
            }
            static const REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE::PathingStreamMasterFileRead[0] };
            MasterFileStream stream{ vtable.address(), bytes.data(), copy };
            a_mesh->Read(*reinterpret_cast<RE::BSPathingStreamRead*>(&stream));
            a_out.consumed = static_cast<std::size_t>(stream.position - bytes.data());
        }

        /**
         * BSNavmeshGrid::Read's one call, in BSNavmesh::Read: its start takes no hook (no padding before it), so the
         * watch goes on the call, at +0x34D (og, VR) or +0x65B (ng, ae) of BSNavmesh::Read, read off the exes.
         */
        re::WatchSpec gridReadSpec()
        {
            static const REL::Relocation<std::uintptr_t> read{ REL::RelocationID(1011272, 2301021) };
            static const REL::Relocation<std::uintptr_t> grid{ REL::RelocationID(456726, 2302219) };
            constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x34D, 0x65B, 0x65B, 0x34D };
            return { .binding = "BSNavmeshGrid::Read", .function = grid.address(), .site = read.address() + OFFSETS[re::runtimeIndex()] };
        }

        /**
         * A_read against a_live, the game's own load of the same record: with obstacles cut into the live navmesh
         * (triangles and vertices appended, triangles changed) only the vertices it had and the grid size are compared.
         */
        std::optional<std::string> compareRead(Context& ctx, const RE::BSNavmesh& a_read, const RE::BSNavmesh& a_live)
        {
            const bool cut = !a_live.obstacles.empty();
            ctx.note("sizes",
                std::format("read {} vertices / {} triangles / {} edge infos / {} door portals / {} cover / {} waypoints; live {} / {} / {} / {} / {} / {}{}",
                    a_read.vertices.size(),
                    a_read.triangles.size(),
                    a_read.extraEdgeInfo.size(),
                    a_read.doorPortals.size(),
                    a_read.coverArray.size(),
                    a_read.waypoints.size(),
                    a_live.vertices.size(),
                    a_live.triangles.size(),
                    a_live.extraEdgeInfo.size(),
                    a_live.doorPortals.size(),
                    a_live.coverArray.size(),
                    a_live.waypoints.size(),
                    cut ? " (live cut by obstacles)" : ""));
            if (a_read.vertices.empty() || a_read.vertices.size() > a_live.vertices.size() || (!cut && a_read.vertices.size() != a_live.vertices.size())) {
                return "the vertices read aren't the live navmesh's";
            }
            for (std::uint32_t i = 0; i < a_read.vertices.size(); ++i) {
                if (!samePoint(a_read.vertices[i].location, a_live.vertices[i].location)) {
                    return std::format("vertex {} read isn't the live one", i);
                }
            }
            if (a_read.meshGrid.gridSize != a_live.meshGrid.gridSize || !samePoint(a_read.meshGrid.gridBoundsMin, a_live.meshGrid.gridBoundsMin)) {
                return "the grid BSNavmeshGrid::Read gave isn't the live navmesh's";
            }
            if (!a_read.parentCell || className(a_read.parentCell.get()) != className(a_live.parentCell.get())) {
                return std::format("the parent cell read is a {}, the live one a {}", className(a_read.parentCell.get()), className(a_live.parentCell.get()));
            }
            if (cut) {
                return std::nullopt;
            }
            if (a_read.triangles.size() != a_live.triangles.size() || a_read.extraEdgeInfo.size() != a_live.extraEdgeInfo.size() ||
                a_read.doorPortals.size() != a_live.doorPortals.size() || a_read.coverArray.size() != a_live.coverArray.size() ||
                a_read.waypoints.size() != a_live.waypoints.size()) {
                return "the arrays read aren't the live navmesh's sizes";
            }
            for (std::uint32_t i = 0; i < a_read.triangles.size(); ++i) {
                const auto& r = a_read.triangles[i];
                const auto& l = a_live.triangles[i];
                if (r.vertices[0] != l.vertices[0] || r.vertices[1] != l.vertices[1] || r.vertices[2] != l.vertices[2] || r.triangles[0] != l.triangles[0]) {
                    return std::format("triangle {} read isn't the live one", i);
                }
            }
            // the tested GetTriangleData at triangle 0's centre lists the same triangles in both grids
            const auto& t = a_live.triangles[0];
            const auto& a = a_live.vertices[t.vertices[0]].location;
            const auto& b = a_live.vertices[t.vertices[1]].location;
            const auto& c = a_live.vertices[t.vertices[2]].location;
            const RE::NiPoint3 centre{ (a.x + b.x + c.x) / 3.0F, (a.y + b.y + c.y) / 3.0F, (a.z + b.z + c.z) / 3.0F };
            const RE::BSTArray<std::uint16_t>* readList = nullptr;
            const RE::BSTArray<std::uint16_t>* liveList = nullptr;
            a_read.meshGrid.GetTriangleData(centre, readList);
            a_live.meshGrid.GetTriangleData(centre, liveList);
            if (!readList || !liveList || readList->size() != liveList->size() || !std::equal(readList->begin(), readList->end(), liveList->begin())) {
                return "GetTriangleData at triangle 0 lists other triangles in the grid read";
            }
            return std::nullopt;
        }

        Step readStep(Context& ctx)
        {
            std::string why;
            auto* live = navmeshAtPlayer(why);
            if (!live) {
                return Step::fail(why);
            }
            if (className(live) != "NavMesh") {
                return Step::fail("the navmesh under the player is a " + className(live) + ", not a NavMesh");
            }
            auto* form = static_cast<RE::NavMesh*>(live);
            // the last of its source files: the record the game loaded it from
            const auto* files = form->sourceFiles.array;
            auto* file = files && !files->empty() ? files->data()[files->size() - 1] : nullptr;
            if (!file) {
                return Step::fail("the live navmesh has no source file");
            }
            ctx.note("record", std::format("{:08X} in {}", form->GetFormID(), file->GetFilename()));
            auto* own = makeNavMesh();
            if (!own) {
                return Step::fail("the NavMesh factory made nothing");
            }
            const auto spec = gridReadSpec();
            auto& gridRead = re::installWatch(spec);
            if (!gridRead.written()) {
                return Step::fail("no watch on BSNavmeshGrid::Read's call: " + gridRead.failure());
            }
            gridRead.clear();
            ReadResult read;
            RE::BSNavmesh* mesh = own;
            std::thread worker([&] {
                readRecord(file, form, mesh, read);
            });
            worker.join();
            if (!read.error.empty()) {
                return Step::fail(read.error);
            }
            ctx.note("chunk", std::format("{} bytes, {} read", read.chunkSize, read.consumed));
            std::optional<std::string> failure;
            if (read.consumed != read.chunkSize) {
                failure = "BSNavmesh::Read didn't read the NVNM chunk to its end";
            }
            const auto seen = gridRead.recent();
            const bool ownGrid = std::ranges::any_of(seen, [&](const re::WatchCall& a_call) {
                return a_call.args[0] == reinterpret_cast<std::uint64_t>(&mesh->meshGrid);
            });
            ctx.note("BSNavmeshGrid::Read", std::format("{} calls, on the probe's grid {}", gridRead.calls(), ownGrid));
            if (!failure && !ownGrid) {
                failure = "BSNavmesh::Read didn't call BSNavmeshGrid::Read on the probe's grid";
            }
            if (!failure) {
                failure = compareRead(ctx, *mesh, *live);
            }
            mesh->DoClearNavMesh();
            return failure ? Step::fail(*failure) : Step::pass("the live navmesh's record read back as the game loaded it");
        }
    }

    REBENCH_PROBE("R13", "nav-mesh-links", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "LinkAdjacentTriangleEdges, ClearDisabledTriangleLinks, CloneTriangleSettings, ClearPrecuts, CreatePortal on two navmeshes of the probe's, judged "
                           "through GetMatchingEdge, GetEdgeType and the arrays" },
        linksStep);

    REBENCH_PROBE("R13", "nav-mesh-obstacles", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 600,
            .description = "AddClosedDoor/ClearAllClosedDoors, AddObstacle/RemoveObstacle/ClearAllObstacles/AddObstacleUndoData on a navmesh of the probe's under a toolbox "
                           "of the probe's, with the engine's own obstacle of it (GatherObstaclesForReference) and an engine PathingDoor" },
        obstaclesStep);

    REBENCH_PROBE("R13", "nav-mesh-read", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 5,
            .description = "BSNavmesh::Read (BSNavmeshGrid::Read watched at its call) on the engine's master-file stream over the live navmesh's NVNM record, into a "
                           "navmesh of the probe's, against the navmesh the game loaded" },
        readStep);
}

namespace re_bench::probe::r13_nav_cells
{
    namespace
    {
        using namespace d_common;

        template <class ID>
        std::uintptr_t addressOf(const ID& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        // ---- the watch specs: each relocation is CL's for the binding, each prologue read off the four exes
        //      (every start here has int3 padding before it, so the hook can go in while the game runs)

        /**
         * GridArray::Init at its one call, in GridCellArray's init (OG 1489634, NG/AE 2194571, VR 0x1DCC10; the call at +9
         * on all four): a call-site watch leaves the start to Sweep/worldload-rare's start hook.
         */
        re::WatchSpec gridInitSpec()
        {
            return { .binding = "GridArray::Init", .function = addressOf(REL::RelocationID(960320, 2194558)), .site = addressOf(REL::VariantID(1489634, 2194571, 0x1DCC10)) + 9 };
        }

        re::WatchSpec clearOldestSpec()
        {
            return { .binding = "TES::ClearOldestBufferedCell",
                .function = addressOf(REL::RelocationID(13727, 2192031)),
                .prologues = { "405556574883EC30", "48895C2418", "48895C2418", "405556574883EC30" } };
        }

        re::WatchSpec detachGridSpec()
        {
            return { .binding = "TES::DetachGridCells",
                .function = addressOf(REL::VariantID(98738, 2192160, 0x100110)),
                .prologues = { "40574883EC20", "40574883EC20", "40574883EC20", "40574883EC20" } };
        }

        re::WatchSpec landBlendingSpec()
        {
            return { .binding = "GridCellArray::UpdateDistantLandBlending",
                .function = addressOf(REL::VariantID(24329, 2194579, 0x1DD0D0)),
                .prologues = { "48896C2410", "48896C2410", "48896C2410", "48896C2410" } };
        }

        re::WatchSpec killStaticsSpec()
        {
            return { .binding = "TESObjectCELL::KillStatics",
                .function = addressOf(REL::RelocationID(647083, 2200458)),
                .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        std::uint64_t asArg(const void* a_object)
        {
            return reinterpret_cast<std::uint64_t>(a_object);
        }

        /**
         * The grid's cells that are attached now, and how many places it has (TES's gridCells, read through the tested
         * GridCellArray::Get).
         */
        std::pair<std::uint32_t, std::uint32_t> attachedGridCells()
        {
            const auto* tes = RE::TES::GetSingleton();
            const auto* grid = tes ? tes->gridCells : nullptr;
            if (!grid) {
                return { 0, 0 };
            }
            std::uint32_t attached = 0;
            for (std::uint32_t x = 0; x < grid->dimension; ++x) {
                for (std::uint32_t y = 0; y < grid->dimension; ++y) {
                    if (const auto* cell = grid->GetCell(x, y); cell && cell->IsAttached()) {
                        ++attached;
                    }
                }
            }
            return { attached, grid->dimension * grid->dimension };
        }

        /**
         * A uint INI setting's value, 0 when the collection lacks it.
         */
        std::uint32_t uintSetting(const std::string_view a_name)
        {
            const auto* setting = RE::GetINISetting(a_name);
            return setting ? setting->GetUInt() : 0;
        }

        /**
         * The cells TES holds in its interior and exterior buffers (the arrays ClearOldestBufferedCell takes from: VR
         * 0xF6A90 scans +0x60 up to uInterior Cell Buffer and +0x68 up to uExterior Cell Buffer).
         */
        std::pair<std::uint32_t, std::uint32_t> bufferedCells()
        {
            const auto* tes = RE::TES::GetSingleton();
            const auto count = [](RE::TESObjectCELL* const* a_buffer, const std::uint32_t a_size) {
                std::uint32_t held = 0;
                for (std::uint32_t i = 0; a_buffer && i < a_size; ++i) {
                    held += a_buffer[i] ? 1 : 0;
                }
                return held;
            };
            return { count(tes->interiorBuffer, uintSetting("uInterior Cell Buffer:General")), count(tes->exteriorBuffer, uintSetting("uExterior Cell Buffer:General")) };
        }

        bool isInWorld()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetParentCell() && !RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
        }

        // ---- R13/nav-cells-grid-init: GridArray::Init from TES's constructor, watched from plugin load

        void gridInitAtLoad()
        {
            auto& watch = re::installWatch(gridInitSpec(), true);
            if (!watch.written()) {
                logger::warn("REBench load watch GridArray::Init: {}", watch.failure());
                return;
            }
            // the centre as the call left it, read while the grid is the one being built
            keepText(watch, [](const re::WatchCall& a_call) {
                const auto* grid = reinterpret_cast<const std::int32_t*>(a_call.args[0]);
                return grid ? std::format("{},{}", grid[2], grid[3]) : std::string("null");
            });
        }

        Step gridInitStep(Context& ctx)
        {
            const auto spec = gridInitSpec();
            auto& watch = re::installWatch(spec, true);
            const auto* tes = RE::TES::GetSingleton();
            const auto* grid = tes ? tes->gridCells : nullptr;
            const auto engine = judge(ctx, spec, watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                if (a_call.args[0] != asArg(grid)) {
                    return std::format("called on {:#x}, not TES's grid {:p}", a_call.args[0], static_cast<const void*>(grid));
                }
                if (const auto name = className(grid); name != "GridCellArray") {
                    return std::format("TES's grid is a {}, not a GridCellArray", name);
                }
                if (const auto centre = keptText(a_call); centre != "-10000,-10000") {
                    return std::format("left the centre at {}, not -10000,-10000", centre);
                }
                return std::nullopt;
            });
            if (engine) {
                return Step::fail(*engine);
            }

            // CL's call on a grid of the probe's own: the centre goes nowhere, the rest stays
            struct Grid
            {
                void* vtable = reinterpret_cast<void*>(0x1111);
                std::int32_t centerX = 3;
                std::int32_t centerY = -4;
                std::uint32_t dimension = 0x2345;
                std::uint32_t pad = 0x6789;
            } own;

            reinterpret_cast<RE::GridArray*>(&own)->Init();
            ctx.note("own grid", std::format("centre {},{}, dimension {:X}", own.centerX, own.centerY, own.dimension));
            if (own.centerX != -10000 || own.centerY != -10000 || own.dimension != 0x2345 || own.pad != 0x6789 || own.vtable != reinterpret_cast<void*>(0x1111)) {
                return Step::fail("CL's Init on the probe's grid didn't set only the centre to -10000,-10000");
            }
            return Step::pass();
        }

        // ---- R13/nav-cells-overlap: ClearAllOverlapData on a BGSLargeRefData of the probe's own

        using OverlapList = RE::BSTArray<RE::BGSLargeRefData::REF_CELL_DATA>;

        /**
         * A BGSLargeRefData of the probe's own: its overlap map, then the promote-task map's 0x30 bytes left zero. CL's
         * BGSLargeRefData can't be made whole here: its NiPointer<QueuedPromoteLargeReferencesTask> type is incomplete.
         */
        struct OwnLargeRefData
        {
            RE::BSTHashMap<std::uint32_t, OverlapList*> overlap;
            std::array<std::byte, 0x30> promote{};
        };

        static_assert(sizeof(OwnLargeRefData) == sizeof(RE::BGSLargeRefData));

        Step overlapStep(Context& ctx)
        {
            OwnLargeRefData own;
            // the engine frees each list with the game heap (VR 0x35B3D0 -> MemoryManager::Deallocate): CL's BSTArray
            // is allocated there (F4_HEAP_REDEFINE_NEW) and so are its elements
            for (std::uint32_t key = 1; key <= 3; ++key) {
                auto* list = new OverlapList();
                list->push_back({ 0x00ABC000 + key, key });
                list->push_back({ 0x00DEF000 + key, key + 0x100 });
                own.overlap.emplace(key, list);
            }
            const auto before = own.overlap.size();
            reinterpret_cast<RE::BGSLargeRefData*>(&own)->ClearAllOverlapData();
            std::size_t left = 0;
            for ([[maybe_unused]] const auto& entry : own.overlap) {
                ++left;
            }
            ctx.note("overlap map", std::format("{} lists before, size {} and {} entries after", before, own.overlap.size(), left));
            if (before != 3 || own.overlap.size() != 0 || left != 0) {
                return Step::fail("ClearAllOverlapData didn't empty the map of overlapping references");
            }
            if (std::ranges::any_of(own.promote, [](const std::byte a_byte) {
                    return a_byte != std::byte{ 0 };
                })) {
                return Step::fail("ClearAllOverlapData wrote into the promote-task map");
            }
            return Step::pass("the three lists freed and the map empty");
        }

        // ---- R13/nav-cells-buffers: ClearOldestBufferedCell and DetachGridCells on a cycle with the settings that
        //      gate their engine callers

        /**
         * A watch a probe of another area adds to the cycle (the parent's TESWorldSpace members), with the check of each
         * call. Judged as judgeSeen: a binding with 0 calls is noted.
         */
        struct ExtraWatch
        {
            re::WatchSpec spec;
            std::function<std::optional<std::string>(const re::WatchCall&)> holds;
            // judged with judge (it must be called in the cycle), not judgeSeen
            bool required = false;
            // run once on the watch when the cycle installs it (a keepText after-check)
            std::function<void(re::Watch&)> prepare{};
        };

        /**
         * TESWorldSpace::AssignPersistentRefsToCell at its two calls (its start is test/je: no start hook): TES::LoadGridCell
         * (OG 1538950 +0x7C, VR 0xFF720 +0x7C; NG/AE 2192156 +0x7C) for a cell it makes, TESWorldSpace::LoadCell (OG 318817,
         * VR 0x47B6A0; NG/AE 2202852) for a cell read from its file. Both run only for a cell not yet in the world's cellMap.
         */
        re::WatchSpec assignRefsSpec()
        {
            static const std::array<std::vector<std::uintptr_t>, 4> SITES{ { { 0xff7cc, 0x4927d0 }, { 0x284bbc, 0x51f1c7 }, { 0x2d8acc, 0x573477 }, { 0xff79c, 0x47b910 } } };
            std::vector<std::uintptr_t> sites;
            for (const auto rva : SITES[re::runtimeIndex()]) {
                sites.push_back(REL::Module::get().base() + rva);
            }
            return { .binding = "TESWorldSpace::AssignPersistentRefsToCell", .function = addressOf(REL::RelocationID(190856, 2202915)), .sites = std::move(sites) };
        }

        /**
         * The static lock of every world's persistent reference data, which AddToPersistentRefData,
         * RemoveFromPersistentRefData, ClearPersistentRefData and AssignPersistentRefsToCell hold over the map (OG ID 9737,
         * NG 2691870, AE 4799163; NG and AE inline the BSSpinLock).
         */
        RE::BSSpinLock& persistentRefLock()
        {
            static constexpr std::array<std::uintptr_t, 4> RVAS{ 0x59d97e0, 0x2f6dfe8, 0x31f0548, 0x5a3ae70 };
            return *reinterpret_cast<RE::BSSpinLock*>(REL::Module::get().base() + RVAS[re::runtimeIndex()]);
        }

        /**
         * After a call, on the calling thread while both arguments are live (the cycle frees the buffered cells before it
         * judges): "classes <world> <cell>" when they aren't a TESWorldSpace and a TESObjectCELL, else "ok" and the fixed
         * persistent references listed under the cell's key, how many it skips (full LOD, or a parent cell with form flag
         * 0x2000: VR 0x47ED6D, 0x47ED83) and how many now have the cell as parentCell, read under the engine's own lock.
         */
        std::string assignedRefs(const re::WatchCall& a_call)
        {
            auto* world = reinterpret_cast<RE::TESWorldSpace*>(a_call.args[0]);
            auto* cell = reinterpret_cast<RE::TESObjectCELL*>(a_call.args[1]);
            const auto worldClass = world ? className(world) : std::string("null");
            const auto cellClass = cell ? className(cell) : std::string("null");
            if (worldClass != "TESWorldSpace" || cellClass != "TESObjectCELL") {
                return std::format("classes {} {}", worldClass, cellClass);
            }
            std::uint32_t listed = 0;
            std::uint32_t skipped = 0;
            std::uint32_t moved = 0;
            const auto key = (static_cast<std::uint32_t>(static_cast<std::uint16_t>(cell->GetDataX())) << 16) | static_cast<std::uint16_t>(cell->GetDataY());
            {
                // a loader thread may make the call while the game thread adds or removes persistent references
                const RE::BSAutoLock lock(persistentRefLock());
                if (const auto found = world->fixedPersistentRefMap.find(key); found != world->fixedPersistentRefMap.end() && found->second) {
                    for (const auto& reference : *found->second) {
                        if (!reference) {
                            continue;
                        }
                        ++listed;
                        if (reference->parentCell == cell) {
                            ++moved;
                        } else if (reference->GetFullLODRef() || (reference->parentCell && (reference->parentCell->formFlags & 0x2000) != 0)) {
                            ++skipped;
                        }
                    }
                }
            }
            return std::format("ok {} {} {}", listed, skipped, moved);
        }

        std::vector<ExtraWatch> worldWatches()
        {
            // the cycle's exterior leg loads grid cells the session has not loaded before (from qasmoke in a fresh session);
            // the check reads only the kept text: the recorded cell is freed by the time the cycle judges
            return { { .spec = assignRefsSpec(),
                .holds = [](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto kept = keptText(a_call);
                    if (kept.starts_with("classes ")) {
                        return "not called with a TESWorldSpace and a TESObjectCELL (" + kept.substr(8) + ")";
                    }
                    std::uint32_t listed = 0;
                    std::uint32_t skipped = 0;
                    std::uint32_t moved = 0;
                    if (std::sscanf(kept.c_str(), "ok %u %u %u", &listed, &skipped, &moved) != 3) {
                        return "no after-check kept (" + kept + ")";
                    }
                    if (moved + skipped != listed) {
                        return std::format("{} of the {} fixed references listed for the cell aren't in it after", listed - moved - skipped, listed);
                    }
                    return std::nullopt;
                },
                .required = true,
                .prepare =
                    [](re::Watch& a_watch) {
                        keepText(a_watch, assignedRefs);
                    } } };
        }

        /**
         * A setting of [General] the cycle turns on, put back as it was at the end.
         */
        struct Toggle
        {
            const char* name;
            bool was = false;
            bool set = false;

            void on(Context& ctx)
            {
                if (auto* setting = RE::GetINISetting(name)) {
                    was = setting->GetBinary();
                    setting->SetBinary(true);
                    set = true;
                    ctx.note(name, std::format("{} -> on", was ? "on" : "off"));
                } else {
                    ctx.note(name, "no such setting");
                }
            }

            void restore()
            {
                if (set) {
                    if (auto* setting = RE::GetINISetting(name)) {
                        setting->SetBinary(was);
                    }
                    set = false;
                }
            }
        };

        enum class Leg : std::uint8_t
        {
            Exterior, // coc SanctuaryExt: the probe's own ClearOldestBufferedCell
            Preload, // coc qasmoke with bPreloadLinkedAreas: the preload's ClearOldestBufferedCell
            Unload, // coc to another interior with bPreemptivelyUnloadCells: LoadInterior's DetachGridCells
            Home, // coc qasmoke
        };

        // interiors in Fallout4.esm the Unload leg tries in turn, until one puts the player in an interior other than qasmoke
        constexpr std::array<const char*, 3> OTHER_INTERIORS{ "Vault111Cryo", "Vault81Entry", "PrewarVault111" };

        struct Cycle
        {
            Leg leg = Leg::Exterior;
            std::size_t interior = 0;
            const RE::TESObjectCELL* from = nullptr;
            std::uint32_t since = 0;
            bool loadingSeen = false;
            int settled = 0;
            Toggle preload{ "bPreloadLinkedAreas:General" };
            Toggle unload{ "bPreemptivelyUnloadCells:General" };
            RE::TESWorldSpace* world = nullptr;
            std::optional<std::string> direct;
            std::uint32_t preloadCalls = 0;
            std::uint32_t attachedBefore = 0;
            std::vector<re::Watch*> extra;
        };

        constexpr int SETTLING_FRAMES = 90;
        // the frames the Preload leg stays in qasmoke: PlayerCharacter::Update runs the preload each frame
        constexpr int PRELOAD_FRAMES = 240;
        constexpr std::uint32_t LOADING_FRAMES = 1800;

        const char* destination(const Cycle& a_cycle)
        {
            switch (a_cycle.leg) {
            case Leg::Exterior:
                return "SanctuaryExt";
            case Leg::Unload:
                return OTHER_INTERIORS[a_cycle.interior];
            default:
                return "qasmoke";
            }
        }

        void go(Context& ctx, Cycle& a_cycle, const Leg a_leg)
        {
            a_cycle.leg = a_leg;
            a_cycle.loadingSeen = false;
            a_cycle.settled = 0;
            a_cycle.since = ctx.frame();
            a_cycle.from = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            RE::Console::ExecuteCommand(std::format("coc {}", destination(a_cycle)).c_str());
        }

        /**
         * A world's cellMap entries that are no longer a TESObjectCELL by RTTI: a cell freed while the map kept it, which
         * crashes a later coc there (Sweep's audit).
         */
        std::size_t freedCells(const RE::TESWorldSpace* a_world)
        {
            std::size_t freed = 0;
            if (a_world) {
                for (const auto& [key, cell] : a_world->cellMap) {
                    freed += cell && className(cell) != "TESObjectCELL" ? 1 : 0;
                }
            }
            return freed;
        }

        Step finish(Cycle& a_cycle, Step a_step)
        {
            a_cycle.preload.restore();
            a_cycle.unload.restore();
            return a_step;
        }

        /**
         * The probe's own call on arrival in SanctuaryExt: TES's buffers must hold one cell fewer when it answers true
         * (qasmoke, just left, is buffered), and as many when it answers false.
         */
        std::optional<std::string> directClear(Context& ctx)
        {
            auto* tes = RE::TES::GetSingleton();
            const auto [interiorBefore, exteriorBefore] = bufferedCells();
            const bool released = tes->ClearOldestBufferedCell();
            const auto [interiorAfter, exteriorAfter] = bufferedCells();
            ctx.note("direct ClearOldestBufferedCell",
                std::format("{}: interior buffer {} -> {}, exterior buffer {} -> {}", released, interiorBefore, interiorAfter, exteriorBefore, exteriorAfter));
            const auto before = interiorBefore + exteriorBefore;
            const auto after = interiorAfter + exteriorAfter;
            if (!released) {
                return before == 0       ? std::optional<std::string>("nothing was buffered to release: start the probe in qasmoke")
                       : after != before ? std::optional<std::string>("ClearOldestBufferedCell answered false but the buffers changed")
                                         : std::nullopt;
            }
            if (after + 1 != before) {
                return std::format("ClearOldestBufferedCell answered true but the buffers went {} -> {}", before, after);
            }
            return std::nullopt;
        }

        Step judgeCycle(Context& ctx, Cycle& a_cycle)
        {
            const auto* tes = RE::TES::GetSingleton();
            std::vector<std::optional<std::string>> checks{ a_cycle.direct };
            // the preload's calls: on TES, an answer of 0 or 1
            const auto clearSpec = clearOldestSpec();
            auto& clear = re::installWatch(clearSpec);
            ctx.note("preload calls", std::format("{} while bPreloadLinkedAreas was on in qasmoke", a_cycle.preloadCalls));
            if (a_cycle.preloadCalls == 0) {
                checks.emplace_back("PlayerCharacter::Update's linked-area preload didn't call ClearOldestBufferedCell in qasmoke after SanctuaryExt");
            } else {
                checks.push_back(judge(ctx, clearSpec, clear, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    if (a_call.args[0] != asArg(tes)) {
                        return std::format("called on {:#x}, not TES", a_call.args[0]);
                    }
                    return (a_call.result & 0xFF) > 1 ? std::optional<std::string>(std::format("answered {:#x}, not a bool", a_call.result)) : std::nullopt;
                }));
            }
            // LoadInterior's DetachGridCells: on TES, every grid cell detached when it returns
            const auto detachSpec = detachGridSpec();
            auto& detach = re::installWatch(detachSpec);
            ctx.note("grid before the Unload leg", std::format("{} cells attached", a_cycle.attachedBefore));
            checks.push_back(judge(ctx, detachSpec, detach, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                if (a_call.args[0] != asArg(tes)) {
                    return std::format("called on {:#x}, not TES", a_call.args[0]);
                }
                if (const auto left = keptText(a_call); !left.starts_with("attached 0 ")) {
                    return "returned with grid cells still attached (" + left + ")";
                }
                return std::nullopt;
            }));
            const auto extras = worldWatches();
            for (std::size_t i = 0; i < extras.size() && i < a_cycle.extra.size(); ++i) {
                checks.push_back(
                    extras[i].required ? judge(ctx, extras[i].spec, *a_cycle.extra[i], extras[i].holds) : judgeSeen(ctx, extras[i].spec, *a_cycle.extra[i], extras[i].holds));
            }
            const auto why = firstOf(checks);
            return why ? Step::fail(*why) : Step::pass();
        }

        Step buffersStep(Context& ctx)
        {
            auto& cycle = ctx.state<Cycle>();
            if (ctx.step() == 0) {
                const std::vector<re::WatchSpec> specs{ clearOldestSpec(), detachGridSpec() };
                for (auto* watch : installAll(ctx, specs)) {
                    if (!watch->written()) {
                        return Step::fail("a watch couldn't be written (a Sweep worldload probe in this session hooks the same starts): see the notes");
                    }
                    watch->clear();
                }
                // after each call: how many grid cells are still attached
                keepText(re::installWatch(detachGridSpec()), [](const re::WatchCall&) {
                    const auto [attached, places] = attachedGridCells();
                    return std::format("attached {} of {}", attached, places);
                });
                for (const auto& extra : worldWatches()) {
                    auto& watch = re::installWatch(extra.spec);
                    if (!watch.written()) {
                        ctx.note(std::string(extra.spec.binding), "no hook: " + watch.failure());
                    }
                    if (extra.prepare) {
                        extra.prepare(watch);
                    }
                    watch.clear();
                    cycle.extra.push_back(&watch);
                }
                go(ctx, cycle, Leg::Exterior);
                return Step::next();
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu") || player->GetParentCell() != cycle.from) {
                cycle.loadingSeen = true;
            }
            if (!cycle.loadingSeen && ctx.frame() - cycle.since > LOADING_FRAMES) {
                if (cycle.leg == Leg::Unload && cycle.interior + 1 < OTHER_INTERIORS.size()) {
                    ctx.note(OTHER_INTERIORS[cycle.interior], "coc showed no loading screen");
                    ++cycle.interior;
                    go(ctx, cycle, Leg::Unload);
                    return Step::next();
                }
                go(ctx, cycle, Leg::Home);
                return finish(cycle, Step::fail(std::format("coc {} showed no loading screen", destination(cycle))));
            }
            cycle.settled = cycle.loadingSeen && isInWorld() ? cycle.settled + 1 : 0;
            const int wait = cycle.leg == Leg::Preload ? PRELOAD_FRAMES : SETTLING_FRAMES;
            if (cycle.settled < wait) {
                return Step::next();
            }
            auto* cell = player->GetParentCell();
            switch (cycle.leg) {
            case Leg::Exterior:
                cycle.world = cell && !cell->IsInterior() ? cell->GetWorldSpace() : nullptr;
                if (!cycle.world) {
                    go(ctx, cycle, Leg::Home);
                    return finish(cycle, Step::fail("SanctuaryExt put the player in no exterior"));
                }
                cycle.direct = directClear(ctx);
                if (const auto freed = freedCells(cycle.world); freed > 0) {
                    go(ctx, cycle, Leg::Home);
                    return finish(cycle, Step::fail(std::format("the world's cell map holds {} freed cells after the probe's call", freed)));
                }
                re::installWatch(clearOldestSpec()).clear();
                cycle.preload.on(ctx);
                go(ctx, cycle, Leg::Preload);
                return Step::next();
            case Leg::Preload: {
                cycle.preloadCalls = re::installWatch(clearOldestSpec()).calls();
                cycle.preload.restore();
                const auto* tes = RE::TES::GetSingleton();
                // the preload's own gates (VR 0xF2CEE0): TES's world set, no cell test running, the cell's form flag 0x10 clear
                ctx.note("qasmoke",
                    std::format("{} preload calls; TES world {:08X}, cell tests {}/{}, cell flag 0x10 {}, {} cells freed in the world's map",
                        cycle.preloadCalls,
                        tes->worldSpace ? tes->worldSpace->GetFormID() : 0,
                        tes->runningCellTests,
                        tes->runningCellTests2,
                        cell ? (cell->formFlags & 0x10) != 0 : false,
                        freedCells(cycle.world)));
                if (const auto freed = freedCells(cycle.world); freed > 0) {
                    return finish(cycle, Step::fail(std::format("the world's cell map holds {} freed cells after the preload", freed)));
                }
                cycle.attachedBefore = attachedGridCells().first;
                re::installWatch(detachGridSpec()).clear();
                cycle.unload.on(ctx);
                go(ctx, cycle, Leg::Unload);
                return Step::next();
            }
            case Leg::Unload:
                cycle.unload.restore();
                ctx.note("other interior", std::format("{} -> cell {:08X}", OTHER_INTERIORS[cycle.interior], cell ? cell->GetFormID() : 0));
                if (!cell || !cell->IsInterior() || cell == cycle.from) {
                    go(ctx, cycle, Leg::Home);
                    return finish(cycle, Step::fail(std::format("coc {} put the player in no other interior", OTHER_INTERIORS[cycle.interior])));
                }
                go(ctx, cycle, Leg::Home);
                return Step::next();
            default:
                return finish(cycle, judgeCycle(ctx, cycle));
            }
        }

        // ---- R13/nav-cells-load-blend: UpdateDistantLandBlending from EndLoadGame, on a save of the probe's own

        struct LoadState
        {
            std::string name;
            bool loading = false;
            int settled = 0;
            std::uint32_t since = 0;
        };

        Step loadBlendStep(Context& ctx)
        {
            constexpr int SETTLING_FRAMES_LOAD = 60;
            constexpr std::uint32_t SAVING_FRAMES = 1800;
            constexpr std::uint32_t LOAD_FRAMES = 9000;
            auto& state = ctx.state<LoadState>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            const auto spec = landBlendingSpec();
            auto& watch = re::installWatch(spec);
            if (ctx.step() == 0) {
                if (!watch.written()) {
                    return Step::fail("no hook: " + watch.failure());
                }
                watch.clear();
                // after each call: the grid's places with land, read while EndLoadGame runs
                keepText(watch, [](const re::WatchCall& a_call) {
                    const auto* grid = reinterpret_cast<const RE::GridCellArray*>(a_call.args[0]);
                    std::uint32_t lands = 0;
                    for (std::uint32_t x = 0; grid && x < grid->dimension; ++x) {
                        for (std::uint32_t y = 0; y < grid->dimension; ++y) {
                            if (auto* cell = grid->GetCell(x, y); cell && cell->GetLand()) {
                                ++lands;
                            }
                        }
                    }
                    return std::format("{} lands", lands);
                });
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                return Step::next();
            }
            if (!state.loading) {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
                if (state.settled < SETTLING_FRAMES_LOAD) {
                    return ctx.frame() < SAVING_FRAMES ? Step::next() : Step::fail(std::format("the save wasn't written, the last is {}", recent ? recent : "none"));
                }
                state.loading = true;
                state.settled = 0;
                state.since = ctx.frame();
                RE::Console::ExecuteCommand(std::format("load \"{}\"", state.name).c_str());
                return Step::next();
            }
            state.settled = watch.calls() > 0 && isInWorld() ? state.settled + 1 : 0;
            if (state.settled < SETTLING_FRAMES_LOAD) {
                return ctx.frame() - state.since < LOAD_FRAMES ? Step::next() : Step::fail("the load never reached EndLoadGame's UpdateDistantLandBlending");
            }
            ctx.destroySave(state.name, [&] {
                manager->DeleteSaveFile(state.name.c_str());
            });
            const auto* grid = RE::TES::GetSingleton()->gridCells;
            const auto why = judge(ctx, spec, watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                if (a_call.args[0] != asArg(grid)) {
                    return std::format("called on {:#x}, not TES's grid {:p}", a_call.args[0], static_cast<const void*>(grid));
                }
                if (const auto name = className(grid); name != "GridCellArray") {
                    return std::format("TES's grid is a {}", name);
                }
                ctx.note("grid at the call", keptText(a_call));
                return std::nullopt;
            });
            if (why) {
                return Step::fail(*why);
            }
            return watch.calls() == 1 ? Step::pass() : Step::fail(std::format("{} calls for one load", watch.calls()));
        }

        // ---- R13/nav-cells-kill-statics: KillStatics at the quit, recorded into a file, judged in the next session

        std::filesystem::path killStaticsRecord()
        {
            return std::filesystem::temp_directory_path() / "REBench-r13-kill-statics.tmp";
        }

        std::atomic<bool> g_killStaticsArmed = false;

        /**
         * Writes what KillStatics left when it returned: TESDataHandler's clearingData (its only callers run it while that
         * is set) and the ExteriorCellSingleton (KillStatics releases the exterior physics world and nulls it).
         */
        void recordKillStatics(const re::WatchCall& a_call)
        {
            if (!g_killStaticsArmed) {
                return;
            }
            const auto* handler = RE::TESDataHandler::GetSingleton();
            const bool clearing = handler && handler->GetRuntimeData().clearingData;
            const auto* exterior = RE::ExteriorCellSingleton::GetSingleton();
            std::ofstream out{ killStaticsRecord(), std::ios::binary | std::ios::app };
            out << std::format("call thread={} clearingData={} exteriorCellSingleton={}\n", a_call.thread, clearing ? 1 : 0, exterior ? "set" : "null");
        }

        Step killStaticsStep(Context& ctx)
        {
            const auto file = killStaticsRecord();
            if (std::filesystem::exists(file)) {
                std::string text;
                {
                    std::ifstream in{ file, std::ios::binary };
                    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                }
                removeProbeFile(file);
                ctx.note("recorded at the last quit", text);
                if (!text.starts_with("call ")) {
                    return Step::fail("the record of the last quit holds no call");
                }
                if (text.contains("clearingData=0")) {
                    return Step::fail("KillStatics ran without TESDataHandler::clearingData set");
                }
                if (text.contains("exteriorCellSingleton=set")) {
                    return Step::fail("KillStatics returned with the ExteriorCellSingleton still set");
                }
                return Step::pass("KillStatics ran at the quit, with clearingData set, and released the exterior cell singleton");
            }
            auto& watch = re::installWatch(killStaticsSpec());
            if (!watch.written()) {
                return Step::fail("no hook: " + watch.failure());
            }
            watch.setAfter(recordKillStatics);
            g_killStaticsArmed = true;
            return Step::skip("armed: quit the game normally (Main::Shutdown deletes TES, its grid's destructor runs KillStatics), then run this probe again in the next session");
        }
    }

    REBENCH_PROBE("R13", "nav-cells-grid-init", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "GridArray::Init, recorded from plugin load: TES's constructor calls it on its GridCellArray, leaving the centre at -10000,-10000; "
                           "CL's call on a grid of the probe's own sets only the centre",
            .atLoad = gridInitAtLoad },
        gridInitStep);

    REBENCH_PROBE("R13", "nav-cells-overlap", Safety::Mutating,
        // byName: on VR a console coc into an exterior after this probe hangs in LoadingMenu for good (five sessions of
        // five; it alone, in qasmoke, is enough; 1.11.240 doesn't). The cause isn't found: run it last in a session
        { .kind = Kind::Call,
            .frameBudget = 5,
            .byName = true,
            .description = "BGSLargeRefData::ClearAllOverlapData on a BGSLargeRefData of the probe's own with three lists: the map of overlapping references empty after" },
        overlapStep);

    REBENCH_PROBE("R13", "nav-cells-buffers", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 30000,
            .byName = true,
            .description = "CHANGES CELLS and SETTINGS: coc SanctuaryExt (the probe's ClearOldestBufferedCell: one buffered cell fewer), coc qasmoke with "
                           "bPreloadLinkedAreas on (the preload's ClearOldestBufferedCell on TES), coc Vault111Cryo with bPreemptivelyUnloadCells on "
                           "(LoadInterior's DetachGridCells on TES, the grid detached after), coc qasmoke; the settings put back" },
        buffersStep);

    REBENCH_PROBE("R13", "nav-cells-load-blend", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world", "exterior" },
            .frameBudget = 12000,
            .byName = true,
            .description = "SAVES AND LOADS: a save of the probe's own in an exterior, loaded: EndLoadGame calls UpdateDistantLandBlending once, on TES's GridCellArray; "
                           "the save is deleted" },
        loadBlendStep);

    REBENCH_PROBE("R13", "nav-cells-kill-statics", Safety::Safe,
        { .kind = Kind::Hook,
            .frameBudget = 5,
            .byName = true,
            .description = "TWO SESSIONS: the first run arms a watch on TESObjectCELL::KillStatics and skips; quit the game normally; the next session's run "
                           "reads what the quit recorded (clearingData set, the ExteriorCellSingleton null after) and deletes the record" },
        killStaticsStep);
}

// ---- r13 nav "world": TESWorldSpace's clears and editors on worlds of the probe's own (their form factory's, in no list),
//      each given what the call acts on first: dirty sharable fields, a toolbox of the probe's in the persistent data, a
//      multibound marker of the probe's with a box primitive, overlap lists, a height buffer, a cell key's location.

namespace re_bench::probe::r13_nav_world
{
    namespace
    {
        using namespace d_common;

        // VR 0x47C930 (and the og/ng/ae bodies, 1.00 alike): ClearSharableData writes -2048 to defaultLandHeight
        constexpr float DEFAULT_LAND_HEIGHT = -2048.0F;
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        // the two bases AddMultiBoundRef accepts (VR 0x47D5C5: the globals the data handler fills with GetFormByID(0x15) and
        // GetFormByID(0x1F), VR 0x117778 / 0x117990)
        constexpr RE::TESFormID MULTIBOUND_MARKER = 0x15;
        constexpr float CELL = 4096.0F;

        RE::TESWorldSpace* makeWorld()
        {
            auto* factory = RE::ConcreteFormFactory<RE::TESWorldSpace>::GetFormFactory();
            return factory ? factory->Create() : nullptr;
        }

        /**
         * The cell coordinate of a world coordinate, as the engine's cell keys take it (floor of a 4096-unit cell).
         */
        std::int32_t cellOf(const float a_coordinate)
        {
            return static_cast<std::int32_t>(std::floor(a_coordinate / CELL));
        }

        /**
         * A cell key as TESWorldSpace's maps hold it: x in the high 16 bits, y in the low (VR 0x47D7D9, 0x47F4F8).
         */
        std::uint32_t cellKey(const std::int32_t a_x, const std::int32_t a_y)
        {
            return (static_cast<std::uint32_t>(static_cast<std::uint16_t>(a_x)) << 16) | static_cast<std::uint16_t>(a_y);
        }

        /**
         * BGSPrimitive::CreateBox (OG 1067491, NG/AE 2194292, VR 0x1C3EA0): a box primitive of a_size (the full size: it keeps
         * half of each axis as the half extent, VR 0x1C3F55 multiplies by 0.5).
         */
        void* createBox(const RE::NiPoint3& a_size, const RE::NiColorA& a_color)
        {
            using func_t = void* (*)(const RE::NiPoint3&, const RE::NiColorA&);
            static REL::Relocation<func_t> func{ REL::RelocationID(1067491, 2194292) };
            return func(a_size, a_color);
        }

        /**
         * ExtraDataList::SetPrimitive (OG 1285215, NG/AE 2190426, VR 0x94500): gives the list an ExtraPrimitive holding
         * a_primitive, which the extra then owns.
         */
        void setPrimitive(RE::ExtraDataList& a_list, void* a_primitive)
        {
            using func_t = void (*)(RE::ExtraDataList*, void*);
            static REL::Relocation<func_t> func{ REL::RelocationID(1285215, 2190426) };
            func(&a_list, a_primitive);
        }

        template <class T>
        T* firstForm()
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return nullptr;
            }
            auto& forms = handler->GetFormArray<T>();
            return forms.empty() ? nullptr : forms[0];
        }

        /**
         * True when a list of the world's multibound maps holds a_ref.
         */
        bool holds(const RE::BSSimpleList<RE::TESObjectREFR*>* a_list, const RE::TESObjectREFR* a_ref)
        {
            if (!a_list) {
                return false;
            }
            for (const auto* item : *a_list) {
                if (item == a_ref) {
                    return true;
                }
            }
            return false;
        }

        /**
         * A reference of a_base of the probe's own at a_at (the player's place when none is given), heading 0.
         */
        RE::NiPointer<RE::TESObjectREFR> placeOwn(Context& ctx, const RE::TESFormID a_base, RE::ObjectRefHandle& a_handle, std::optional<RE::NiPoint3> a_at = std::nullopt)
        {
            auto* form = RE::TESForm::GetFormByID(a_base);
            auto* object = form ? form->As<RE::TESBoundObject>() : nullptr;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (!object || !player) {
                return {};
            }
            a_handle = f4cf::game::placeInWorld(*object, a_at.value_or(RE::NiPoint3(player->data.location)), 0.0F);
            auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void removeOwn(Context& ctx, RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_handle = {};
        }

        // ---- R13/nav-world-clears: ClearSharableData, ClearPersistentRefData, UpdateLargeRefData, ReleaseLowResMaxHeightData,
        //      SetLocationForCellKey, each on a world of the probe's own filled first

        std::optional<std::string> sharable(Context& ctx, RE::TESWorldSpace& a_world)
        {
            auto* climate = firstForm<RE::TESClimate>();
            auto* water = firstForm<RE::TESWaterForm>();
            a_world.climate = climate;
            a_world.worldWater = water;
            a_world.lodWater = water;
            a_world.lodWaterHeight = 123.0F;
            a_world.defaultWaterHeight = 456.0F;
            a_world.defaultLandHeight = 789.0F;
            a_world.worldMapData = { 1, 2, 3, 4, 5, 6 };
            a_world.worldMapOffsetData = { 7.0F, 8.0F, 9.0F, 10.0F };
            a_world.SetTextureName("REBench\\r13.dds");
            auto* blank = makeWorld();
            const bool namedBefore = blank && static_cast<RE::TESTexture&>(a_world).CompareComponent(static_cast<RE::TESTexture*>(blank));
            a_world.ClearSharableData();
            // the engine's own compare: false for the same name, against a new world's empty one
            const bool namedAfter = blank && static_cast<RE::TESTexture&>(a_world).CompareComponent(static_cast<RE::TESTexture*>(blank));
            const auto& map = a_world.worldMapData;
            const auto& offset = a_world.worldMapOffsetData;
            ctx.note("ClearSharableData",
                std::format("climate {}, water {}, texture differs from a new world's {} -> {}", climate ? "set" : "none", water ? "set" : "none", namedBefore, namedAfter));
            return firstOf({
                a_world.climate || a_world.worldWater || a_world.lodWater ? std::optional<std::string>("ClearSharableData left the climate or a water form") : std::nullopt,
                !common::fEqual(a_world.lodWaterHeight, 0.0F) || !common::fEqual(a_world.defaultWaterHeight, 0.0F)
                    ? std::optional<std::string>("ClearSharableData left a water height")
                    : std::nullopt,
                !common::fEqual(a_world.defaultLandHeight, DEFAULT_LAND_HEIGHT)
                    ? std::optional<std::string>(std::format("ClearSharableData gave the land height {}, not -2048", a_world.defaultLandHeight))
                    : std::nullopt,
                map.usableWidth || map.usableHeight || map.nwCellX || map.nwCellY || map.seCellX || map.seCellY ? std::optional<std::string>("ClearSharableData left the map data")
                                                                                                                : std::nullopt,
                // it doesn't touch the map offsets (VR 0x47C9B0 zeroes 0x1AC .. 0x1BB only)
                !common::fEqual(offset.mapScale, 7.0F) || !common::fEqual(offset.mapOffsetZ, 10.0F) ? std::optional<std::string>("ClearSharableData changed the map offsets")
                                                                                                    : std::nullopt,
                blank && (!namedBefore || namedAfter) ? std::optional<std::string>("ClearSharableData left the texture name (CompareComponent against an empty one)")
                                                      : std::nullopt,
            });
        }

        std::optional<std::string> persistent(Context& ctx, RE::TESWorldSpace& a_world)
        {
            RE::ObjectRefHandle handle;
            const auto toolbox = placeOwn(ctx, TOOLBOX, handle);
            if (!toolbox) {
                return "no toolbox placed";
            }
            const auto before = toolbox->QRefCount();
            a_world.AddToPersistentRefData(toolbox.get());
            const auto held = toolbox->QRefCount();
            const auto fixed = a_world.fixedPersistentRefMap.size();
            const auto mobile = a_world.mobilePersistentRefs.size();
            a_world.ClearPersistentRefData();
            auto after = toolbox->QRefCount();
            // a loader's thread may hold the new toolbox for a moment
            for (int i = 0; i < 50 && after > before; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                after = toolbox->QRefCount();
            }
            ctx.note("ClearPersistentRefData",
                std::format("toolbox references {} -> {} held ({} fixed keys, {} mobile) -> {} after; {} fixed keys, {} mobile left",
                    before,
                    held,
                    fixed,
                    mobile,
                    after,
                    a_world.fixedPersistentRefMap.size(),
                    a_world.mobilePersistentRefs.size()));
            removeOwn(ctx, handle);
            return firstOf({
                held != before + 1 || fixed + mobile != 1 ? std::optional<std::string>("AddToPersistentRefData (tested) didn't hold the toolbox: nothing to clear") : std::nullopt,
                !a_world.fixedPersistentRefMap.empty() || !a_world.mobilePersistentRefs.empty() ? std::optional<std::string>("ClearPersistentRefData left a list") : std::nullopt,
                after != before ? std::optional<std::string>("ClearPersistentRefData didn't release the toolbox (its reference count)") : std::nullopt,
            });
        }

        std::optional<std::string> largeRefs(Context& ctx, RE::TESWorldSpace& a_world)
        {
            using OverlapList = RE::BSTArray<RE::BGSLargeRefData::REF_CELL_DATA>;
            auto& overlap = a_world.largeRefData.cellOverlappingRefMap;
            for (const std::uint32_t key : { cellKey(1, 1), cellKey(-2, 3), cellKey(0, -1) }) {
                auto* list = new OverlapList();
                list->push_back({ 0x00ABCDEF, key });
                overlap.emplace(key, list);
            }
            const auto before = overlap.size();
            // the world has no cell (no persistent cell, an empty cellMap): ForEachCell (VR 0x482120) walks none
            a_world.UpdateLargeRefData();
            ctx.note("UpdateLargeRefData", std::format("overlap lists {} -> {}", before, overlap.size()));
            return before != 3 || !overlap.empty() ? std::optional<std::string>("UpdateLargeRefData didn't clear the overlap lists (ClearAllOverlapData first)") : std::nullopt;
        }

        std::optional<std::string> heights(Context& ctx, RE::TESWorldSpace& a_world)
        {
            // the same heap the engine frees it from (VR 0x48041D: MemoryManager::Deallocate)
            auto* data = static_cast<std::int8_t*>(RE::malloc(0x100));
            std::fill_n(data, 0x100, std::int8_t{ 5 });
            a_world.maxHeightData = data;
            a_world.ReleaseLowResMaxHeightData();
            ctx.note("ReleaseLowResMaxHeightData", a_world.maxHeightData ? "left the buffer" : "the buffer freed and nulled");
            return a_world.maxHeightData ? std::optional<std::string>("ReleaseLowResMaxHeightData left maxHeightData") : std::nullopt;
        }

        std::optional<std::string> location(Context& ctx, RE::TESWorldSpace& a_world)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            auto& locations = handler->GetFormArray<RE::BGSLocation>();
            // the engine's reader of the map: GetLocationForWorldCoord (tested) falls back to the world's GetLocation
            auto* fallback = a_world.GetLocation();
            RE::BGSLocation* chosen = nullptr;
            for (auto* candidate : locations) {
                if (candidate && candidate != fallback) {
                    chosen = candidate;
                    break;
                }
            }
            if (!chosen) {
                return "no BGSLocation in the data";
            }
            const RE::NiPoint3 inside{ 3 * CELL + 100.0F, -2 * CELL + 100.0F, 0.0F };
            const RE::NiPoint3 beside{ 4 * CELL + 100.0F, -2 * CELL + 100.0F, 0.0F };
            const auto key = cellKey(3, -2);
            a_world.SetLocationForCellKey(key, chosen);
            const auto* set = a_world.GetLocationForWorldCoord(inside);
            const auto* neighbour = a_world.GetLocationForWorldCoord(beside);
            // a null location takes the key's entry out (VR 0x47F663 .. 0x47F708)
            a_world.SetLocationForCellKey(key, nullptr);
            const auto* removed = a_world.GetLocationForWorldCoord(inside);
            ctx.note("SetLocationForCellKey",
                std::format("cell 3,-2 -> {:08X}: read {:08X}, beside {}, after a null {}",
                    chosen->GetFormID(),
                    set ? set->GetFormID() : 0,
                    neighbour == fallback ? "the fallback" : "another",
                    removed == fallback ? "the fallback" : "still set"));
            return firstOf({
                set != chosen ? std::optional<std::string>("after SetLocationForCellKey the cell's coordinates don't read its location") : std::nullopt,
                neighbour != fallback ? std::optional<std::string>("SetLocationForCellKey set another cell's location") : std::nullopt,
                removed != fallback ? std::optional<std::string>("SetLocationForCellKey with a null location left the cell's entry") : std::nullopt,
            });
        }

        Step clearsStep(Context& ctx)
        {
            auto* world = makeWorld();
            if (!world) {
                return Step::fail("the TESWorldSpace factory made nothing");
            }
            // the world stays for the session: it is in no list, and nothing else holds it
            const auto why = firstOf({ sharable(ctx, *world), persistent(ctx, *world), largeRefs(ctx, *world), heights(ctx, *world), location(ctx, *world) });
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R13/nav-world-multibound: AddMultiBoundRef and ClearMultiBoundRefs with a multibound marker of the probe's own

        /**
         * Calls a_visit for each exterior cell of TES's grid (gridCells) that holds one.
         */
        template <class F>
        void forEachGridCell(RE::TES& a_tes, F&& a_visit)
        {
            const auto* grid = a_tes.gridCells;
            const auto length = grid ? grid->dimension : 0;
            for (std::uint32_t x = 0; x < length; ++x) {
                for (std::uint32_t y = 0; y < length; ++y) {
                    if (auto* cell = grid->GetCell(x, y); cell && cell->IsExterior()) {
                        a_visit(*cell);
                    }
                }
            }
        }

        Step multiboundStep(Context& ctx)
        {
            auto* world = makeWorld();
            auto* tes = RE::TES::GetSingleton();
            if (!world || !tes) {
                return Step::fail("no world of the probe's, or no TES");
            }
            // at the centre of the player's cell: a marker with no primitive counts as a 100-unit half extent (VR
            // 0x469952, the default 100,100,100), so the live world's own AddMultiBoundRef at its init lists it nowhere
            const auto& player = RE::PlayerCharacter::GetSingleton()->data.location;
            const RE::NiPoint3 centre{ (static_cast<float>(cellOf(player.x)) + 0.5F) * CELL, (static_cast<float>(cellOf(player.y)) + 0.5F) * CELL, player.z };
            RE::ObjectRefHandle handle;
            const auto marker = placeOwn(ctx, MULTIBOUND_MARKER, handle, centre);
            if (!marker || !marker->extraList) {
                return Step::fail("no multibound marker (form 0x15) placed");
            }
            ctx.note("marker", std::format("base {:08X} {}", marker->data.objectReference->GetFormID(), className(marker->data.objectReference)));
            // a box 8192 x 50 x 400 (half 4096 x 25 x 200), heading 0: it reaches into the cells either side along x
            setPrimitive(*marker->extraList, createBox({ 2 * CELL, 50.0F, 400.0F }, { 1.0F, 0.0F, 0.0F, 1.0F }));
            const auto& at = marker->data.location;
            const auto x = cellOf(at.x);
            const auto y = cellOf(at.y);
            std::set<std::uint32_t> expected;
            for (auto cx = cellOf(at.x - CELL); cx <= cellOf(at.x + CELL); ++cx) {
                for (auto cy = cellOf(at.y - 25.0F); cy <= cellOf(at.y + 25.0F); ++cy) {
                    if (cx != x || cy != y) {
                        expected.insert(cellKey(cx, cy));
                    }
                }
            }
            world->AddMultiBoundRef(marker.get());
            std::set<std::uint32_t> keys;
            std::size_t listing = 0;
            for (const auto& [key, list] : world->overlappedMultiboundMap) {
                keys.insert(key);
                if (holds(list, marker.get())) {
                    ++listing;
                }
            }
            // the engine's reader for each loaded cell: listed exactly where the box reaches
            std::uint32_t cells = 0;
            std::uint32_t readWrong = 0;
            forEachGridCell(*tes, [&](RE::TESObjectCELL& a_cell) {
                ++cells;
                const bool listed = holds(world->GetOverlappedMultiBoundRefs(&a_cell), marker.get());
                if (listed != expected.contains(cellKey(a_cell.GetDataX(), a_cell.GetDataY()))) {
                    ++readWrong;
                }
            });
            ctx.note("AddMultiBoundRef",
                std::format("marker in cell {},{}: {} keys ({} expected), {} list it; {} loaded cells read, {} wrong",
                    x,
                    y,
                    keys.size(),
                    expected.size(),
                    listing,
                    cells,
                    readWrong));
            world->ClearMultiBoundRefs();
            std::uint32_t leftAfter = 0;
            forEachGridCell(*tes, [&](RE::TESObjectCELL& a_cell) {
                if (world->GetOverlappedMultiBoundRefs(&a_cell)) {
                    ++leftAfter;
                }
            });
            ctx.note("ClearMultiBoundRefs", std::format("{} keys left, {} loaded cells still read a list", world->overlappedMultiboundMap.size(), leftAfter));
            removeOwn(ctx, handle);
            if (keys != expected || listing != keys.size()) {
                return Step::fail("AddMultiBoundRef didn't list the marker for exactly the cells its box reaches, its own cell left out");
            }
            if (readWrong != 0) {
                return Step::fail("GetOverlappedMultiBoundRefs (tested) doesn't read the marker where AddMultiBoundRef listed it");
            }
            if (!world->overlappedMultiboundMap.empty() || leftAfter != 0) {
                return Step::fail("ClearMultiBoundRefs left lists of multibound references");
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("R13", "nav-world-clears", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description =
                "TESWorldSpace's ClearSharableData, ClearPersistentRefData (a toolbox of the probe's held), UpdateLargeRefData (overlap lists), ReleaseLowResMaxHeightData and "
                "SetLocationForCellKey on a world of the probe's own, each filled first; judged by the engine's readers and the toolbox's reference count" },
        clearsStep);

    REBENCH_PROBE("R13", "nav-world-multibound", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 5,
            .description =
                "AddMultiBoundRef with a multibound marker of the probe's own given a box primitive, on a world of the probe's: listed for the cells its box reaches (the "
                "loaded cells read through GetOverlappedMultiBoundRefs); ClearMultiBoundRefs empties it" },
        multiboundStep);
}
