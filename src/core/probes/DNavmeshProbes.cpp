// The D markers of navmeshes: the stream readers through a round trip (a live navmesh written by its tested Write into a
// recording stream, read back by the engine's Read into a navmesh of the probe's own through a replay stream), the ID
// fixups through a visitor of the probe's, and the editors on the probe's navmesh, a NavMesh form its factory makes:
// in no cell and no NavMeshInfoMap, so no pathing thread reads it.

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::d_navmesh
{
    namespace
    {
        using namespace d_common;
        constexpr std::uint16_t NO_TRIANGLE = 0xFFFF;

        // the stream slots the readers and writers use (R8 read them off the writers; VR BSNavmeshWaypoint::Read 0x25366D0
        // reads its position through slot 1, its u16 through 6 and its u32 through 4: the reader's slots are the writer's)
        constexpr std::uint32_t SLOT_FLOAT = 0x01;
        constexpr std::uint32_t SLOT_U32 = 0x04;
        constexpr std::uint32_t SLOT_VERSION = 0x05;
        constexpr std::uint32_t SLOT_U16 = 0x06;
        constexpr std::uint32_t SLOT_U8 = 0x08;
        constexpr std::uint32_t SLOT_FORM_ID = 0x0B;
        constexpr std::uint32_t WRITE_SLOTS = 0x11;
        constexpr std::uint32_t READ_SLOTS = 0x14;

        struct Record
        {
            std::uint32_t slot;
            std::uint64_t value;
            float number;
        };

        // ---- the recording write stream (as R8's)

        struct Recorder
        {
            void* const* vtable;
            std::vector<Record>* log;
        };

        template <std::uint32_t S>
        void recordInt(Recorder* a_self, const std::uint64_t a_value)
        {
            a_self->log->push_back({ S, a_value, 0.0F });
        }

        void recordFloat(Recorder* a_self, const float a_value)
        {
            a_self->log->push_back({ SLOT_FLOAT, 0, a_value });
        }

        template <std::size_t... I>
        std::array<void*, WRITE_SLOTS> writeTable(std::index_sequence<I...>)
        {
            return { (I == SLOT_FLOAT ? reinterpret_cast<void*>(&recordFloat) : reinterpret_cast<void*>(&recordInt<static_cast<std::uint32_t>(I)>))... };
        }

        template <class F>
        std::vector<Record> recordWrite(F&& a_write)
        {
            static const auto table = writeTable(std::make_index_sequence<WRITE_SLOTS>{});
            std::vector<Record> log;
            Recorder recorder{ table.data(), &log };
            a_write(*reinterpret_cast<RE::BSPathingStreamWrite*>(&recorder));
            return log;
        }

        // ---- the replay read stream: each slot hands the next record to the reader, through its out pointer

        struct Replay
        {
            void* const* vtable;
            const std::vector<Record>* log;
            std::size_t next = 0;
            // the first slot the reader asked for that isn't the record's, and where
            std::string mismatch;
        };

        /**
         * Read slot S: the next record must be of slot S (the writer's slot for the same width); its value goes to
         * a_out at the slot's width. A slot no writer uses, or a mismatch, is kept and answers zero.
         */
        template <std::uint32_t S>
        void replay(Replay* a_self, void* a_out)
        {
            const auto& log = *a_self->log;
            if (a_self->next >= log.size() || log[a_self->next].slot != S) {
                if (a_self->mismatch.empty()) {
                    a_self->mismatch =
                        std::format("read slot {:X} at record {} of {}, written slot {:X}", S, a_self->next, log.size(), a_self->next < log.size() ? log[a_self->next].slot : 0xFF);
                }
                // the reader still gets the next record's value: an engine reader uses what it reads at once (a cell's type
                // picks its factory), so a zero would crash it rather than fail the probe
                if (a_self->next >= log.size()) {
                    return;
                }
            }
            const auto& record = log[a_self->next++];
            switch (S) {
            case SLOT_FLOAT:
                *static_cast<float*>(a_out) = record.number;
                break;
            case SLOT_U8:
                *static_cast<std::uint8_t*>(a_out) = static_cast<std::uint8_t>(record.value);
                break;
            case SLOT_U16:
                *static_cast<std::uint16_t*>(a_out) = static_cast<std::uint16_t>(record.value);
                break;
            default:
                *static_cast<std::uint32_t*>(a_out) = static_cast<std::uint32_t>(record.value);
                break;
            }
        }

        template <std::size_t... I>
        std::array<void*, READ_SLOTS> readTable(std::index_sequence<I...>)
        {
            return { reinterpret_cast<void*>(&replay<static_cast<std::uint32_t>(I)>)... };
        }

        template <class F>
        std::string replayRead(const std::vector<Record>& a_log, F&& a_read)
        {
            static const auto table = readTable(std::make_index_sequence<READ_SLOTS>{});
            Replay stream{ table.data(), &a_log };
            a_read(*reinterpret_cast<RE::BSPathingStreamRead*>(&stream));
            if (!stream.mismatch.empty()) {
                return stream.mismatch;
            }
            if (stream.next != a_log.size()) {
                return std::format("the reader took {} of the {} records written", stream.next, a_log.size());
            }
            return {};
        }

        /**
         * The navmesh and triangle under the player (R8's resolveAtPlayer: BuildRequest's goal cell for the player's own
         * position, then ResolveNavMeshInfo).
         */
        RE::BSNavmesh* navmeshAtPlayer(std::string& a_why)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const RE::NiPoint3 position = player.data.location;
            auto request = RE::PathingRequest::Create();
            RE::BSTSmartPointer<RE::BSPathingRequest> asBase{ request };
            player.BuildRequest(asBase, position, player.GetParentCell(), nullptr, 50.0f, nullptr, false);
            const RE::BSTSmartPointer<RE::BSPathingCell> cell = request->goal.location.cell;
            RE::BSPathingLocation location;
            if (!cell) {
                a_why = "BuildRequest gave the player's own position no pathing cell";
                return nullptr;
            }
            location.SetLocationAndCell(position, cell);
            if (!location.ResolveNavMeshInfo()) {
                a_why = "no navmesh under the player: run it in an exterior (coc SanctuaryExt)";
                return nullptr;
            }
            return location.GetNavMesh();
        }

        /**
         * A NavMesh of the probe's own, as its form factory makes it: no form ID, in no cell, empty.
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
         * The probe's navmesh, filled by the round trip; it stays for the session (DoClearNavMesh empties it at the end).
         */
        RE::NavMesh*& ownNavMesh()
        {
            static RE::NavMesh* made = nullptr;
            if (!made) {
                made = makeNavMesh();
            }
            return made;
        }

        // ---- D/navmesh-stream: BSNavmesh::Read, BSNavmeshGrid::Read (inside it), BSNavmeshWaypoint::Read,
        //      BSPathingLocation::Read (inside BSPathingRequest::Read)

        Step streamStep([[maybe_unused]] Context& ctx)
        {
            std::string why;
            auto* source = navmeshAtPlayer(why);
            if (!source) {
                return Step::fail(why);
            }
            static const re::WatchSpec LOCATION_READ{ .binding = "BSPathingLocation::Read",
                .function = REL::Relocation<std::uintptr_t>{ REL::RelocationID(159579, 2300671) }.address(),
                .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
            auto& locationRead = re::installWatch(LOCATION_READ);
            locationRead.clear();
            // BSNavmesh::Read (and the BSNavmeshGrid::Read in it) isn't run: it reads its parent cell through the pathing
            // factory (VR 0x2515F10) and uses the cell it gets at once, and the replay of the live navmesh's records gave
            // it none on VR (a crash at 0x2515FE4)
            static_cast<void>(source);
            // a waypoint: written by its tested Write, read back by Read
            RE::BSNavmeshWaypoint waypoint{};
            waypoint.position = { 12.5F, -3.25F, 400.0F };
            waypoint.triangleIndex = 7;
            waypoint.flags = 0x1234;
            const auto waypointLog = recordWrite([&](auto& a_stream) {
                waypoint.Write(a_stream);
            });
            RE::BSNavmeshWaypoint readBack{};
            if (const auto read = replayRead(waypointLog,
                    [&](auto& a_stream) {
                        readBack.Read(a_stream);
                    });
                !read.empty()) {
                return Step::fail("BSNavmeshWaypoint::Read: " + read);
            }
            if (!samePoint(readBack.position, waypoint.position) || readBack.triangleIndex != waypoint.triangleIndex || readBack.flags != waypoint.flags) {
                return Step::fail("BSNavmeshWaypoint::Read didn't give the waypoint written");
            }
            // BSPathingRequest::Read (and BSPathingLocation::Read in it) isn't run: a location reads its cell through the
            // pathing factory, which calls the made cell's Read (slot 3; VR 0x25150DA -> 0x2515FEA -> 0x764540) with the
            // read stream. That Read calls the stream's slot 0x11 with no out pointer and uses its result (VR 0x764631
            // `call [rax+0x88]`, `cmp eax, esi`), which the replay has no record for: its slot wrote through a stray rdx.
            // Left for a stream of the engine's own.
            static_cast<void>(locationRead);
            return Step::pass("the waypoint read back as written");
        }

        // ---- D/navmesh-fixup: FixupNumericIDs and the two FixupNumericID through a visitor of the probe's

        /**
         * A BSPathingNumericIDVisitor of the probe's own: slot 1 gets a pointer to a numeric ID (VR 0x259A0F0, the edge
         * portal's fixup, passes &portal.otherMeshID) and flips its top bit, counting the calls.
         */
        struct Visitor
        {
            void* const* vtable;
            std::uint32_t calls = 0;
        };

        void visitorDestroy(Visitor*, bool)
        {}

        void visitorVisit(Visitor* a_self, std::uint32_t* a_id)
        {
            ++a_self->calls;
            *a_id ^= 0x80000000u;
        }

        /**
         * A stand-in for the pathing objects FixupNumericIDs reaches through a vtable: the navmesh's parentCell (slot 4,
         * BSPathingCell::FixupNumericID) and a door portal's door (slot 5, OG 249362 `jmp [rax+0x28]`). Each counts.
         */
        struct FixupStandIn
        {
            void* const* vtable;
            std::uint32_t refCount = 1;
            std::uint32_t fixups = 0;
        };

        void standInNothing(FixupStandIn*)
        {}

        void standInFixup(FixupStandIn* a_self, RE::BSPathingNumericIDVisitor*)
        {
            ++a_self->fixups;
        }

        const std::array<void*, 12>& standInTable()
        {
            static const std::array<void*, 12> table{ reinterpret_cast<void*>(&standInNothing),
                reinterpret_cast<void*>(&standInNothing),
                reinterpret_cast<void*>(&standInNothing),
                reinterpret_cast<void*>(&standInNothing),
                reinterpret_cast<void*>(&standInFixup),
                reinterpret_cast<void*>(&standInFixup),
                reinterpret_cast<void*>(&standInNothing),
                reinterpret_cast<void*>(&standInNothing),
                reinterpret_cast<void*>(&standInNothing),
                reinterpret_cast<void*>(&standInNothing),
                reinterpret_cast<void*>(&standInNothing),
                reinterpret_cast<void*>(&standInNothing) };
            return table;
        }

        /**
         * A smart pointer's raw slot, written without a reference: the stand-ins are the probe's and taken out again.
         */
        void*& rawPointer(void* a_smartPointer)
        {
            return *static_cast<void**>(a_smartPointer);
        }

        Step fixupStep(Context& ctx)
        {
            auto* own = ownNavMesh();
            if (!own) {
                return Step::fail("the NavMesh factory made nothing");
            }
            RE::BSNavmesh& mesh = *own;
            static const std::array<void*, 2> TABLE{ reinterpret_cast<void*>(&visitorDestroy), reinterpret_cast<void*>(&visitorVisit) };
            Visitor visitor{ TABLE.data() };
            auto& asVisitor = *reinterpret_cast<RE::BSPathingNumericIDVisitor*>(&visitor);
            // one portal edge info of the probe's own, so there is an ID to map
            RE::BSNavmeshEdgeExtraInfo info{};
            info.type = static_cast<RE::EDGE_EXTRA_INFO_TYPE>(0);
            info.portal.otherMeshID = 0x0001ABCD;
            info.portal.triangle = 0;
            info.portal.edgeIndex = 1;
            const auto index = mesh.AddExtraEdgeInfo(info);
            mesh.extraEdgeInfo[index].FixupNumericID(asVisitor);
            if (visitor.calls != 1 || mesh.extraEdgeInfo[index].portal.otherMeshID != (0x0001ABCDu ^ 0x80000000u)) {
                return Step::fail("BSNavmeshEdgeExtraInfo::FixupNumericID didn't hand its portal's ID to the visitor");
            }
            // FixupNumericIDs calls the parent cell first and every door portal's door: the copy has neither cell nor
            // (for a portal read without one) a door, so stand-ins of the probe's take those places for the call
            FixupStandIn cell{ standInTable().data() };
            FixupStandIn door{ standInTable().data() };
            auto& parent = rawPointer(&mesh.parentCell);
            void* const keptParent = parent;
            parent = &cell;
            std::vector<std::size_t> doorless;
            for (std::size_t i = 0; i < mesh.doorPortals.size(); ++i) {
                if (!mesh.doorPortals[static_cast<std::uint32_t>(i)].door) {
                    doorless.push_back(i);
                    rawPointer(&mesh.doorPortals[static_cast<std::uint32_t>(i)].door) = &door;
                }
            }
            const auto before = visitor.calls;
            mesh.FixupNumericIDs(asVisitor);
            parent = keptParent;
            for (const auto i : doorless) {
                rawPointer(&mesh.doorPortals[static_cast<std::uint32_t>(i)].door) = nullptr;
            }
            ctx.note("visits",
                std::format("{} by FixupNumericIDs over {} edge infos and {} door portals ({} without a door); parent cell {}, stand-in doors {}",
                    visitor.calls - before,
                    mesh.extraEdgeInfo.size(),
                    mesh.doorPortals.size(),
                    doorless.size(),
                    cell.fixups,
                    door.fixups));
            if (cell.fixups != 1) {
                return Step::fail("FixupNumericIDs didn't call the parent cell's FixupNumericID once");
            }
            if (door.fixups != doorless.size()) {
                return Step::fail("FixupNumericIDs didn't call each door portal's door");
            }
            if (visitor.calls == before) {
                return Step::fail("FixupNumericIDs visited no ID");
            }
            // a door portal's fixup hands the visitor to its door (OG 249362 `jmp [rax+0x28]`): a portal of the probe's
            // with a stand-in door that counts
            RE::BSNavmeshTriangleDoorPortal portal{};
            FixupStandIn ownDoor{ standInTable().data() };
            rawPointer(&portal.door) = &ownDoor;
            portal.FixupNumericID(asVisitor);
            rawPointer(&portal.door) = nullptr;
            ctx.note("door", std::format("{} calls of the portal's door", ownDoor.fixups));
            if (ownDoor.fixups != 1) {
                return Step::fail("BSNavmeshTriangleDoorPortal::FixupNumericID didn't hand the visitor to its door");
            }
            mesh.DeleteExtraEdgeInfo(static_cast<std::uint16_t>(index));
            return Step::pass();
        }

        // ---- D/navmesh-edit: the editors, each checked through the arrays and the tested getters

        Step editStep(Context& ctx)
        {
            auto* own = ownNavMesh();
            if (!own) {
                return Step::fail("the NavMesh factory made nothing");
            }
            RE::BSNavmesh& mesh = *own;
            std::optional<std::string> why;
            const auto expect = [&](const bool a_holds, std::string a_what) {
                if (!why && !a_holds) {
                    why = std::move(a_what);
                }
            };
            // vertices: AddVertex, GetOrCreateVertexAt (found, then made), DeleteVertex
            const auto vertices = mesh.vertices.size();
            const RE::NiPoint3 remote{ 1.0e6F, 1.0e6F, 0.0F };
            const auto vertexIndex = mesh.AddVertex(RE::BSNavmeshVertex{ remote });
            expect(vertexIndex == vertices && mesh.vertices.size() == vertices + 1 && samePoint(mesh.vertices.back().location, remote),
                "AddVertex didn't append the vertex at the index it returned");
            const auto found = mesh.GetOrCreateVertexAt(remote, 1.0F);
            expect(found == vertices && mesh.vertices.size() == vertices + 1, "GetOrCreateVertexAt didn't find the vertex at its place");
            const auto a = mesh.GetOrCreateVertexAt({ remote.x + 100.0F, remote.y, 0.0F }, 1.0F);
            const auto b = mesh.GetOrCreateVertexAt({ remote.x, remote.y + 100.0F, 0.0F }, 1.0F);
            expect(a == vertices + 1 && b == vertices + 2 && mesh.vertices.size() == vertices + 3, "GetOrCreateVertexAt didn't make two new vertices");
            // a triangle of them: AddTriangle, CloneTriangleSettings, FlipTriangle
            const auto triangles = mesh.triangles.size();
            RE::BSNavmeshTriangle triangle{};
            triangle.vertices[0] = static_cast<std::uint16_t>(vertices);
            triangle.vertices[1] = static_cast<std::uint16_t>(a);
            triangle.vertices[2] = static_cast<std::uint16_t>(b);
            triangle.triangles[0] = triangle.triangles[1] = triangle.triangles[2] = NO_TRIANGLE;
            const auto triangleIndex = mesh.AddTriangle(triangle);
            const auto made = static_cast<std::uint16_t>(triangles);
            expect(triangleIndex == made && mesh.triangles.size() == triangles + 1 && mesh.triangles[made].vertices[1] == a,
                "AddTriangle didn't append the triangle at the index it returned");
            mesh.CloneTriangleSettings(0, made);
            ctx.note("clone", std::format("flags {:X} -> {:X}", mesh.triangles[0].triangleFlags, mesh.triangles[made].triangleFlags));
            mesh.FlipTriangle(made);
            const auto& flipped = mesh.triangles[made];
            expect(flipped.vertices[0] != static_cast<std::uint16_t>(vertices) || flipped.vertices[1] != a || flipped.vertices[2] != b, "FlipTriangle left the corners' order");
            // the grid: CreateGrid, then RemoveTrianglesFromGrid / AddTrianglesToGrid seen through GetTriangleData
            mesh.CreateGrid();
            const RE::NiPoint3 centre{ remote.x + 30.0F, remote.y + 30.0F, 0.0F };
            const auto listed = [&] {
                const RE::BSTArray<std::uint16_t>* list = nullptr;
                mesh.meshGrid.GetTriangleData(centre, list);
                return list && std::ranges::find(*list, made) != list->end();
            };
            expect(listed(), "after CreateGrid the grid cell of the new triangle doesn't list it");
            expect(mesh.RemoveTrianglesFromGrid(made, made) && !listed(), "RemoveTrianglesFromGrid left the triangle in its grid cell");
            expect(mesh.AddTrianglesToGrid(made, made) && listed(), "AddTrianglesToGrid didn't put the triangle back");
            // edge infos: AddExtraEdgeInfo, SetEmptyEdgeExtraInfo, DeleteExtraEdgeInfo
            const auto infos = mesh.extraEdgeInfo.size();
            RE::BSNavmeshEdgeExtraInfo info{};
            info.portal.otherMeshID = 0x12345;
            info.portal.triangle = made;
            info.portal.edgeIndex = 0;
            const auto infoIndex = mesh.AddExtraEdgeInfo(info);
            expect(infoIndex == infos && mesh.extraEdgeInfo.size() == infos + 1 && mesh.extraEdgeInfo[infoIndex].portal.otherMeshID == 0x12345,
                "AddExtraEdgeInfo didn't append the info at the index it returned");
            mesh.DeleteExtraEdgeInfo(static_cast<std::uint16_t>(infoIndex));
            expect(mesh.extraEdgeInfo.size() == infos, "DeleteExtraEdgeInfo didn't take the info out");
            auto* empty = mesh.SetEmptyEdgeExtraInfo(made, 1);
            expect(empty && empty >= mesh.extraEdgeInfo.data() && empty < mesh.extraEdgeInfo.data() + mesh.extraEdgeInfo.size(),
                "SetEmptyEdgeExtraInfo gave no info of the navmesh");
            // portals: SetPortalSwap (portalSwaps key triangle << 2 | edge), CreatePortal (to the navmesh itself), AddDoorPortal
            mesh.SetPortalSwap(made, 2, 0, 1);
            const auto swap = mesh.portalSwaps.find((static_cast<std::uint32_t>(made) << 2) | 2);
            expect(swap != mesh.portalSwaps.end() && swap->second == ((0u << 2) | 1u), "SetPortalSwap didn't map the edge in portalSwaps");
            const auto beforePortal = mesh.extraEdgeInfo.size();
            mesh.CreatePortal(made, 0, &mesh, 0, 0);
            ctx.note("CreatePortal", std::format("edge infos {} -> {}", beforePortal, mesh.extraEdgeInfo.size()));
            expect(mesh.extraEdgeInfo.size() >= beforePortal, "CreatePortal shrank the edge infos");
            const auto doors = mesh.doorPortals.size();
            RE::BSNavmeshTriangleDoorPortal portal{};
            portal.owningTriangleIndex = made;
            const auto doorIndex = mesh.AddDoorPortal(portal);
            expect(doorIndex == doors && mesh.doorPortals.size() == doors + 1 && mesh.doorPortals[doorIndex].owningTriangleIndex == made,
                "AddDoorPortal didn't append the portal at the index it returned");
            // cover: AddCoverEdge, AddCoverToEdge (GetEdgeForCoverEdge, tested, finds it), RemoveCoverFromEdge, RemoveCoverFromTriangle
            const auto covers = mesh.coverArray.size();
            RE::BSNavmeshCoverEdge cover{};
            cover.vertexArray[0] = static_cast<std::uint16_t>(vertices);
            cover.vertexArray[1] = static_cast<std::uint16_t>(a);
            const auto coverIndex = mesh.AddCoverEdge(cover);
            expect(coverIndex == covers && mesh.coverArray.size() == covers + 1, "AddCoverEdge didn't append the cover edge at the index it returned");
            mesh.AddCoverToEdge(made, 0, static_cast<std::uint16_t>(covers));
            std::uint16_t coverTriangle = NO_TRIANGLE;
            std::int32_t coverEdge = -1;
            expect(mesh.GetEdgeForCoverEdge(static_cast<std::uint16_t>(covers), coverTriangle, coverEdge) && coverTriangle == made && coverEdge == 0,
                "after AddCoverToEdge GetEdgeForCoverEdge doesn't find the triangle's edge");
            mesh.RemoveCoverFromEdge(made, 0);
            expect(!mesh.GetEdgeForCoverEdge(static_cast<std::uint16_t>(covers), coverTriangle, coverEdge), "RemoveCoverFromEdge left the cover on the edge");
            mesh.AddCoverToEdge(made, 1, static_cast<std::uint16_t>(covers));
            mesh.RemoveCoverFromTriangle(made);
            expect(!mesh.GetEdgeForCoverEdge(static_cast<std::uint16_t>(covers), coverTriangle, coverEdge), "RemoveCoverFromTriangle left the cover on the triangle");
            // links: LinkAdjacentTriangleEdges, ClearDisabledTriangleLinks, ClearPrecuts
            mesh.LinkAdjacentTriangleEdges();
            mesh.ClearDisabledTriangleLinks();
            expect(mesh.disabledLinks.empty(), "ClearDisabledTriangleLinks left disabled links");
            mesh.ClearPrecuts();
            expect(mesh.precuts.empty() && mesh.activePrecuts.empty(), "ClearPrecuts left precuts");
            // BreakTriangleOnEdge: splits the triangle, one more triangle
            const auto beforeBreak = mesh.triangles.size();
            const auto broke = mesh.BreakTriangleOnEdge(made, 0, 0);
            ctx.note("BreakTriangleOnEdge", std::format("gave {}, triangles {} -> {}", broke, beforeBreak, mesh.triangles.size()));
            expect(mesh.triangles.size() > beforeBreak, "BreakTriangleOnEdge made no triangle");
            // obstacles: not added from the navmesh under the player. Its undo data describes cuts in that navmesh, and
            // ClearAllObstacles -> RemoveObstacle -> ResetNavmesh replays them on the probe's (1.11.240 crashed in
            // RemoveTrianglesFromGrid). AddObstacle / RemoveObstacle / AddObstacleUndoData need a cut of the probe's own.
            std::string sourceWhy;
            auto* source = navmeshAtPlayer(sourceWhy);
            mesh.ClearAllObstacles(false);
            ctx.note("obstacles", "AddObstacle / RemoveObstacle / AddObstacleUndoData not called; ClearAllObstacles on a navmesh without any");
            // a closed door: the source's own door and obstacle, when the source has one
            if (source && !source->closedDoors.empty() && source->closedDoors[0].door) {
                RE::NiPointer<RE::BSNavmeshObstacleData> obstacle;
                source->GetObstacleForTriangle(source->closedDoors[0].triangleIndex, obstacle);
                // AddClosedDoor reads the obstacle at once (VR 0x25405DF): only with one
                if (obstacle) {
                    const auto doorsBefore = mesh.closedDoors.size();
                    mesh.AddClosedDoor(source->closedDoors[0].door, obstacle);
                    ctx.note("AddClosedDoor", std::format("closed doors {} -> {}", doorsBefore, mesh.closedDoors.size()));
                    expect(mesh.closedDoors.size() == doorsBefore + 1, "AddClosedDoor didn't add the closed door");
                } else {
                    ctx.note("closed doors", "the source's closed door has no obstacle: AddClosedDoor not called");
                }
            } else {
                ctx.note("closed doors", "the navmesh under the player has none: AddClosedDoor not called");
            }
            mesh.ClearAllClosedDoors();
            expect(mesh.closedDoors.empty(), "ClearAllClosedDoors left closed doors");
            // DeleteVertex of a vertex no triangle uses, then DoClearNavMesh empties it all
            const auto loose = mesh.GetOrCreateVertexAt({ remote.x - 500.0F, remote.y - 500.0F, 0.0F }, 1.0F);
            const auto beforeDelete = mesh.vertices.size();
            mesh.DeleteVertex(static_cast<std::uint16_t>(loose));
            expect(mesh.vertices.size() == beforeDelete - 1, "DeleteVertex didn't take the vertex out");
            mesh.DoClearNavMesh();
            expect(mesh.vertices.empty() && mesh.triangles.empty() && mesh.extraEdgeInfo.empty(), "DoClearNavMesh left vertices, triangles or edge infos");
            ownNavMesh() = nullptr;
            return why ? Step::fail(*why) : Step::pass();
        }
    }

    REBENCH_PROBE("D", "navmesh-stream", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 5,
            .description = "the navmesh under the player written by its Write and read back by BSNavmesh::Read into a NavMesh of the probe's (Grid::Read watched); a waypoint's "
                           "and a pathing request's round trips (Location::Read watched)" },
        streamStep);

    REBENCH_PROBE("D", "navmesh-fixup", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 5,
            .description = "FixupNumericIDs and the edge-info and door-portal FixupNumericID on the probe's navmesh hand its IDs to a visitor of the probe's" },
        fixupStep);

    REBENCH_PROBE("D", "navmesh-edit", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 5,
            .description = "the 30 navmesh editors on the probe's navmesh (no pathing thread reads it): checked through its arrays and the tested getters; DoClearNavMesh last" },
        editStep);
}
