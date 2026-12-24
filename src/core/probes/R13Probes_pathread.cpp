// R13/nav-location-read: BSPathingLocation::Read on the engine's BSPathingStreamSimpleBufferRead, over the bytes the
// engine's BSPathingLocation::Write put in a BSPathingStreamSimpleBufferWrite. The location is the player's own, as
// BuildRequest's goal cell and ResolveNavMeshInfo make it; the bytes are judged against its fields, then the fields Read
// gives a fresh location against them, its cell through the engine's own IsEqual.

#include <cstring>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r13_pathread
{
    namespace
    {
        using namespace d_common;

        /**
         * The engine's simple buffer streams as it builds them inline (write: og 3103 / VR 0xFAEADF stores the vtable, the
         * buffer at +08 and +10, its size at +18; read: og 276437 / VR 0x2577FD3 the same). Every slot of both checks
         * cursor <= begin + size - width, then copies at cursor and moves it (og, ng, ae, VR alike).
         */
        struct SimpleBufferStream
        {
            std::uintptr_t vtable;
            std::byte* begin;
            std::byte* cursor;
            std::uint32_t size;
        };

        static_assert(sizeof(SimpleBufferStream) == 0x20);

        constexpr std::size_t BUFFER = 0x40;
        constexpr std::byte UNWRITTEN{ 0xAB };

        /**
         * The location written into a_bytes through the engine's write stream; the bytes it took.
         */
        std::size_t writeThrough(const RE::BSPathingLocation& a_location, std::array<std::byte, BUFFER>& a_bytes)
        {
            static const REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE::BSPathingStreamSimpleBufferWrite[0] };
            a_bytes.fill(UNWRITTEN);
            SimpleBufferStream stream{ vtable.address(), a_bytes.data(), a_bytes.data(), static_cast<std::uint32_t>(BUFFER) };
            a_location.Write(*reinterpret_cast<RE::BSPathingStreamWrite*>(&stream));
            return static_cast<std::size_t>(stream.cursor - stream.begin);
        }

        /**
         * A_bytes' first a_size bytes read into a_location by CL's BSPathingLocation::Read through the engine's read
         * stream; the bytes it took.
         */
        std::size_t readThrough(const std::array<std::byte, BUFFER>& a_bytes, const std::size_t a_size, RE::BSPathingLocation& a_location)
        {
            static const REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE::BSPathingStreamSimpleBufferRead[0] };
            auto copy = a_bytes;
            SimpleBufferStream stream{ vtable.address(), copy.data(), copy.data(), static_cast<std::uint32_t>(a_size) };
            a_location.Read(*reinterpret_cast<RE::BSPathingStreamRead*>(&stream));
            return static_cast<std::size_t>(stream.cursor - stream.begin);
        }

        template <class T>
        T take(const std::array<std::byte, BUFFER>& a_bytes, std::size_t& a_at)
        {
            T value;
            std::memcpy(&value, a_bytes.data() + a_at, sizeof(T));
            a_at += sizeof(T);
            return value;
        }

        /**
         * PathingCell's two dwords (its constructor og 293567 copies them from a pair; its Write, Read and IsEqual use
         * them): a form ID at +10, then +14.
         */
        std::pair<std::uint32_t, std::uint32_t> cellIds(const RE::BSPathingCell* a_cell)
        {
            const auto* raw = reinterpret_cast<const std::uint32_t*>(reinterpret_cast<const std::byte*>(a_cell) + 0x10);
            return { raw[0], raw[1] };
        }

        /**
         * The written bytes against a_location's own fields, in Write's order. A PathingCell writes its two dwords; another
         * cell kind is judged by Read only. Empty when they agree.
         */
        std::optional<std::string> judgeBytes(Context& ctx, const RE::BSPathingLocation& a_location, const std::array<std::byte, BUFFER>& a_bytes, const std::size_t a_size)
        {
            std::size_t at = 0;
            const RE::NiPoint3 point{ take<float>(a_bytes, at), take<float>(a_bytes, at), take<float>(a_bytes, at) };
            if (std::memcmp(&point, &a_location.location, sizeof(point)) != 0) {
                return "the bytes' x y z aren't the location's";
            }
            const auto type = take<std::uint32_t>(a_bytes, at);
            const auto* cell = a_location.cell.get();
            if (type != (cell ? cell->GetType() : 0)) {
                return std::format("the bytes' cell type {:X} isn't the cell's GetType", type);
            }
            if (cell) {
                if (className(cell) != "PathingCell") {
                    return std::format("the location's cell is a {}, not a PathingCell", className(cell));
                }
                const auto [first, second] = cellIds(cell);
                const auto writtenFirst = take<std::uint32_t>(a_bytes, at);
                const auto writtenSecond = take<std::uint32_t>(a_bytes, at);
                ctx.note("pathing cell", std::format("{:08X} {:08X}", first, second));
                if (writtenFirst != first || writtenSecond != second) {
                    return std::format("the bytes' cell {:08X} {:08X} aren't the cell's {:08X} {:08X}", writtenFirst, writtenSecond, first, second);
                }
            }
            const auto navMeshId = take<std::uint32_t>(a_bytes, at);
            const auto wantId = a_location.navMesh ? *reinterpret_cast<const std::uint32_t*>(a_location.navMesh) : 0u;
            if (navMeshId != wantId) {
                return std::format("the bytes' navmesh {:08X} isn't the location's {:08X}", navMeshId, wantId);
            }
            if (take<std::uint16_t>(a_bytes, at) != a_location.triangle || take<std::uint8_t>(a_bytes, at) != a_location.flags ||
                take<std::uint8_t>(a_bytes, at) != a_location.clientData) {
                return "the bytes' triangle, flags or client data aren't the location's";
            }
            if (at != a_size) {
                return std::format("the write stream took {} bytes, the location's fields are {}", a_size, at);
            }
            if (a_size < BUFFER && a_bytes[a_size] != UNWRITTEN) {
                return "the write stream wrote past the bytes its cursor took";
            }
            return std::nullopt;
        }

        /**
         * The location Read gave against the one written: the point, triangle, flags and client data as written, the
         * navmesh info the written one (the ID's lookup), and a cell of the engine's factory the engine calls equal.
         */
        std::optional<std::string> judgeRead(const RE::BSPathingLocation& a_read, const RE::BSPathingLocation& a_written)
        {
            if (!common::fEqual(a_read.location.x, a_written.location.x) || !common::fEqual(a_read.location.y, a_written.location.y) ||
                !common::fEqual(a_read.location.z, a_written.location.z)) {
                return "Read's x y z aren't the location written";
            }
            if (a_read.triangle != a_written.triangle || a_read.flags != a_written.flags || a_read.clientData != a_written.clientData) {
                return std::format("Read's triangle {} / flags {:X} / client data {:X} aren't the written {} / {:X} / {:X}",
                    a_read.triangle,
                    a_read.flags,
                    a_read.clientData,
                    a_written.triangle,
                    a_written.flags,
                    a_written.clientData);
            }
            if (a_read.navMesh != a_written.navMesh) {
                return "Read's navmesh info isn't the written one's";
            }
            if (a_written.navMesh && a_read.navMeshes) {
                return "Read kept navMeshes beside the navmesh it found";
            }
            const auto* written = a_written.cell.get();
            const auto* read = a_read.cell.get();
            if (!written) {
                return read ? std::optional<std::string>{ "Read made a cell where none was written" } : std::nullopt;
            }
            if (!read || read == written) {
                return read ? "Read's cell is the written object itself, not one of the factory's" : "Read gave no cell (the factory's, or not QValid)";
            }
            if (className(read) != className(written) || read->GetType() != written->GetType() || cellIds(read) != cellIds(written)) {
                return std::format("Read's cell ({}) isn't the written one ({})", className(read), className(written));
            }
            if (!read->IsEqual(a_written.cell)) {
                return "the engine's IsEqual calls Read's cell not the written one";
            }
            return std::nullopt;
        }

        Step locationReadStep(Context& ctx)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const RE::NiPoint3 position = player.data.location;
            auto request = RE::PathingRequest::Create();
            RE::BSTSmartPointer<RE::BSPathingRequest> asBase{ request };
            player.BuildRequest(asBase, position, player.GetParentCell(), nullptr, 50.0f, nullptr, false);
            const RE::BSTSmartPointer<RE::BSPathingCell> cell = request->goal.location.cell;
            if (!cell) {
                return Step::fail("BuildRequest gave the player's own position no pathing cell");
            }
            RE::BSPathingLocation location;
            location.SetLocationAndCell(position, cell);
            if (!location.ResolveNavMeshInfo() || !location.navMesh || location.triangle == 0xFFFF) {
                return Step::fail("no navmesh and triangle under the player: run it on a navmesh (coc SanctuaryExt)");
            }
            char text[256]{};
            location.PrintDebugText(text, static_cast<std::int32_t>(sizeof(text)));
            const std::string_view view(text, sizeof(text));
            ctx.note("location", std::string(view.substr(0, view.find('\0'))));

            // the player's location: cell, navmesh and triangle
            std::array<std::byte, BUFFER> bytes{};
            const auto size = writeThrough(location, bytes);
            if (const auto bad = judgeBytes(ctx, location, bytes, size)) {
                return Step::fail(*bad);
            }
            RE::BSPathingLocation fresh;
            if (const auto took = readThrough(bytes, size, fresh); took != size) {
                return Step::fail(std::format("Read took {} of the {} bytes written", took, size));
            }
            if (const auto bad = judgeRead(fresh, location)) {
                return Step::fail(*bad);
            }

            // a location with no cell and no navmesh: the factory's null cell
            RE::BSPathingLocation bare;
            bare.location = { position.x + 12.5F, position.y - 3.25F, position.z + 64.0F };
            bare.triangle = 0x0042;
            bare.clientData = 0x5A;
            const auto bareSize = writeThrough(bare, bytes);
            if (const auto bad = judgeBytes(ctx, bare, bytes, bareSize)) {
                return Step::fail("no cell: " + *bad);
            }
            RE::BSPathingLocation bareRead;
            bareRead.cell = cell;
            if (const auto took = readThrough(bytes, bareSize, bareRead); took != bareSize) {
                return Step::fail(std::format("no cell: Read took {} of the {} bytes written", took, bareSize));
            }
            if (const auto bad = judgeRead(bareRead, bare)) {
                return Step::fail("no cell: " + *bad);
            }
            ctx.note("bytes", std::format("{} with a cell, {} without", size, bareSize));
            return Step::pass("the player's location and a cell-less one read back as the engine wrote them");
        }
    }

    REBENCH_PROBE("R13", "nav-location-read", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 5,
            .description =
                "BSPathingLocation::Read on the engine's simple buffer read stream over what the engine's BSPathingLocation::Write put in its write stream: the "
                "player's location (cell, navmesh, triangle) and a cell-less one, the bytes against the fields, the fields read against the written, the cell by IsEqual" },
        locationReadStep);
}
