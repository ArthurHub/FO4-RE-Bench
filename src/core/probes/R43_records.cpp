// Calls on small records the bench makes itself: a resource's entry, a model file's links, a moving shape's points, a face's build.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>

#include "RE/Bethesda/BGSChargenUtils.h"
#include "RE/Bethesda/BSDFTiledLighting.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSResource/Entry.h"
#include "RE/Bethesda/DrawWorld.h"
#include "RE/NetImmerse/NiNode.h"
#include "RE/NetImmerse/NiStream.h"
#include "RE/Scaleform/Render/Render_Context.h"

#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
        // ---- the steps of a resource's entry

        /**
         * A stream that only counts its references and says what it is asked to read ahead. The word with the count and the flags is at 0C
         * or 10, by the version: both are set, and the engine changes one.
         */
        struct OwnStream
        {
            const std::uintptr_t* vtable = nullptr;
            std::uint32_t size = 0;
            std::uint32_t early = 0;
            std::uint32_t late = 0;
            std::array<std::uint32_t, 9> rest{};
        };

        static_assert(offsetof(OwnStream, early) == 0xC && offsetof(OwnStream, late) == 0x10);

        constexpr std::uint32_t ONE_REFERENCE = 0x1000;
        constexpr std::uint32_t NOTHING_ASKED = 0xFFFFFFFF;
        std::uint32_t t_askedAhead = NOTHING_ASKED;

        std::uint32_t keepAskedAhead(const void*, const std::uint32_t a_priority)
        {
            t_askedAhead = a_priority;
            return 0;
        }

        /**
         * An own entry with its stream, for the three steps.
         */
        class OwnEntry
        {
        public:
            using Stream = RE::BSTSmartPointer<RE::BSResource::Stream>;
            using Action = RE::BSResource::EntryDBBaseUtil::RequestAction;

            OwnEntry()
            {
                constexpr std::size_t READ_AHEAD = 0x0E;
                _table[READ_AHEAD] = reinterpret_cast<std::uintptr_t>(&keepAskedAhead);
                _stream.vtable = _table.data();
            }

            void set(const std::uint32_t a_control, const bool a_stream, const bool a_cached = false)
            {
                control() = a_control;
                at<OwnStream*>(entry(), 0x10) = a_stream ? &_stream : nullptr;
                _start = 5 * ONE_REFERENCE | (a_cached ? 1U : 0U);
                _stream.early = _stream.late = _start;
                t_askedAhead = NOTHING_ASKED;
            }

            /**
             * How much the word with the stream's references has grown.
             */
            std::uint32_t taken() const
            {
                return _stream.early + _stream.late - 2 * _start;
            }

            RE::BSResource::EntryBase* entry()
            {
                return &*_entry;
            }

            std::uint32_t& control()
            {
                return at<std::uint32_t>(entry(), 0xC);
            }

            OwnStream* stream()
            {
                return &_stream;
            }

        private:
            std::array<std::uintptr_t, 0x20> _table{};
            OwnStream _stream;
            Blank<RE::BSResource::EntryBase> _entry;
            std::uint32_t _start = 0;
        };

        /**
         * A request on an entry in each of its states: with a stream it is asked ahead, unless the stream is in memory.
         */
        void judgeRequest(Checks& a_tally)
        {
            constexpr std::uint32_t BASE_PRIORITY = 0x15;
            constexpr std::uint32_t PRIORITY = 0x2A;
            constexpr std::uint32_t ASKED = PRIORITY << 8 | BASE_PRIORITY;
            OwnEntry entry;
            // the place where files are looked for: only whether there is one matters here
            std::array<std::uintptr_t, 4> place{};
            Blank<RE::BSResource::EntryDBBaseUtil> own;
            own->resourcePriorityBase = BASE_PRIORITY;

            struct Case
            {
                std::uint32_t before;
                bool stream;
                bool cached;
                bool place;
                std::uint32_t after;
                std::uint32_t result;
                std::uint32_t action;
                std::uint32_t asked;
            };

            for (const auto& one : {
                     Case{ 0x00000002, false, false, false, 0x00000002, 1, 0, NOTHING_ASKED },
                     Case{ 0x00000002, false, false, true, 0x10000003, 6, 1, NOTHING_ASKED },
                     Case{ 0x00000002, true, false, false, 0x20000003, 6, 1, ASKED },
                     Case{ 0x00000002, true, true, false, 0x20000003, 6, 1, NOTHING_ASKED },
                     Case{ 0x50000000, true, false, false, 0x20000001, 6, 1, ASKED },
                     Case{ 0x50000001, false, false, true, 0x50000001, 1, 0, NOTHING_ASKED },
                     Case{ 0x10000002, false, false, true, 0x10000002, 6, 0, NOTHING_ASKED },
                     Case{ 0x20000002, true, false, false, 0x20000002, 6, 0, NOTHING_ASKED },
                     Case{ 0x30000002, true, false, false, 0x30000002, 0, 0, NOTHING_ASKED },
                     Case{ 0x40000002, true, false, false, 0x40000002, 0, 0, NOTHING_ASKED },
                 }) {
                entry.set(one.before, one.stream, one.cached);
                own->rootLocation = one.place ? reinterpret_cast<RE::BSResource::Location*>(place.data()) : nullptr;
                auto action = static_cast<OwnEntry::Action>(77);
                const auto result = own->RequestEntryAction(entry.entry(), action, PRIORITY);
                const bool holds =
                    entry.control() == one.after && result == one.result && std::to_underlying(action) == one.action && t_askedAhead == one.asked && entry.taken() == 0;
                a_tally.check("BSResource::EntryDBBaseUtil::RequestEntryAction", holds, [&] {
                    return std::format("{:#x} with stream {} and place {} becomes {:#x}, not {:#x}; it gives {}, not {}, action {}, and asks ahead {:#x}, not {:#x}",
                        one.before,
                        one.stream,
                        one.place,
                        entry.control(),
                        one.after,
                        result,
                        one.result,
                        std::to_underlying(action),
                        t_askedAhead,
                        one.asked);
                });
            }
        }

        /**
         * A demand on an entry in each settled state, without a search for a stream.
         */
        void judgeDemand(Checks& a_tally)
        {
            OwnEntry entry;
            Blank<RE::BSResource::EntryDBBaseUtil> own;

            struct Case
            {
                std::uint32_t before;
                bool stream;
                std::uint32_t after;
                std::uint32_t result;
                std::uint32_t action;
            };

            for (const auto& one : {
                     Case{ 0x00000002, true, 0xA0000002, 0, 1 },
                     Case{ 0x10000001, true, 0xA0000001, 0, 1 },
                     Case{ 0x20000003, true, 0xA0000003, 0, 1 },
                     Case{ 0x50000000, true, 0xA0000000, 0, 1 },
                     Case{ 0x00000002, false, 0x50000002, 1, 0 },
                     Case{ 0x30000002, true, 0x30000002, 0, 0 },
                     Case{ 0x40000000, true, 0x40000000, 0, 0 },
                 }) {
                entry.set(one.before, one.stream);
                OwnStream* given = nullptr;
                auto action = static_cast<OwnEntry::Action>(77);
                const auto result = own->DemandEntryAction("REBench.none", entry.entry(), reinterpret_cast<OwnEntry::Stream&>(given), action, false);
                const bool gives = one.stream && one.action == 1;
                const bool holds = entry.control() == one.after && static_cast<std::uint32_t>(result) == one.result && std::to_underlying(action) == one.action &&
                                   given == (gives ? entry.stream() : nullptr) && entry.taken() == (gives ? ONE_REFERENCE : 0);
                a_tally.check("BSResource::EntryDBBaseUtil::DemandEntryAction", holds, [&] {
                    return std::format("{:#x} with stream {} becomes {:#x}, not {:#x}; it gives {}, not {}, action {}, the stream {}",
                        one.before,
                        one.stream,
                        entry.control(),
                        one.after,
                        static_cast<std::uint32_t>(result),
                        one.result,
                        std::to_underlying(action),
                        given == entry.stream());
                });
            }
        }

        /**
         * The step of the queue on an entry with a stream. A free entry isn't among them: the step waits for ever for one that nothing has
         * requested.
         */
        void judgeQueue(Checks& a_tally)
        {
            OwnEntry entry;
            Blank<RE::BSResource::EntryDBBaseUtil> own;

            struct Case
            {
                std::uint32_t before;
                bool skips;
                std::uint32_t after;
                std::uint32_t result;
            };

            for (const auto& one : {
                     Case{ 0x10000001, true, 0x00000000, 0 },
                     Case{ 0x20000001, true, 0x00000000, 0 },
                     Case{ 0x20000001, false, 0xA0000001, 2 },
                     Case{ 0x10000002, true, 0xA0000002, 2 },
                     Case{ 0x30000001, true, 0x40000000, 1 },
                     Case{ 0x30000003, true, 0x30000002, 0 },
                     Case{ 0x40000003, false, 0x40000002, 0 },
                 }) {
                entry.set(one.before, true);
                own->allowDeadLoadSkipping = one.skips;
                OwnStream* given = nullptr;
                const auto result = own->LoadEntryFromQueueAction("REBench.none", entry.entry(), reinterpret_cast<OwnEntry::Stream&>(given), false);
                const bool gives = one.result == 2;
                const bool holds =
                    entry.control() == one.after && result == one.result && given == (gives ? entry.stream() : nullptr) && entry.taken() == (gives ? ONE_REFERENCE : 0);
                a_tally.check("BSResource::EntryDBBaseUtil::LoadEntryFromQueueAction", holds, [&] {
                    return std::format("{:#x}, skipping {}, becomes {:#x}, not {:#x}; it gives {}, not {}, the stream {}",
                        one.before,
                        one.skips,
                        entry.control(),
                        one.after,
                        result,
                        one.result,
                        given == entry.stream());
                });
            }
        }

        // ---- the links between the objects of a model file

        /**
         * A stream over own numbers, read in order.
         */
        struct OwnNumbers
        {
            const std::uintptr_t* vtable = nullptr;
            std::uint64_t place = 0;
            const std::uint32_t* next = nullptr;
        };

        std::uint64_t readNumber(OwnNumbers* a_stream, void* a_to, const std::uint32_t a_bytes)
        {
            std::memcpy(a_to, a_stream->next, a_bytes);
            a_stream->next += a_bytes / sizeof(std::uint32_t);
            return a_bytes;
        }

        /**
         * Two lists of links and a count, kept on this thread's own lists, and the objects they stand for.
         */
        void judgeLinks(Checks& a_tally)
        {
            using Numbers = RE::BSScrapArray<std::uint32_t>;
            constexpr std::size_t READ = 5;
            constexpr std::size_t COUNTS = 0xB00;
            constexpr std::size_t LINKS = 0xB08;
            constexpr std::uint32_t NOBODY = 0xFFFFFFFF;
            constexpr std::uint32_t OWN_COUNT = 41;
            static const REL::Relocation<std::uint32_t*> threadIndex{ REL::RelocationID(842564, 2787938) };
            const auto* const threads = reinterpret_cast<const std::uintptr_t*>(__readgsqword(0x58));
            auto* const thread = reinterpret_cast<void*>(threads[*threadIndex]);

            std::array<std::uintptr_t, 0x10> table{};
            table[READ] = reinterpret_cast<std::uintptr_t>(&readNumber);
            constexpr std::array<std::uint32_t, 6> TEXT{ 3, 1, NOBODY, 0, 0, 2 };
            OwnNumbers file{ .vtable = table.data(), .next = TEXT.data() };
            Numbers counts;
            Numbers links;
            const std::array<RE::NiPointer<RE::NiObject>, 3> objects{ RE::NiPointer<RE::NiObject>(new RE::NiNode(0)),
                RE::NiPointer<RE::NiObject>(new RE::NiNode(0)),
                RE::NiPointer<RE::NiObject>(new RE::NiNode(0)) };
            Blank<RE::NiStream> own;
            own->istr = reinterpret_cast<RE::NiBinaryStream*>(&file);
            // the list of objects, by its first field after the vtable: the pointers
            at<const void*>(&own->objects, 8) = objects.data();
            const Swapped ownCounts(at<Numbers*>(thread, COUNTS), &counts);
            const Swapped ownLinks(at<Numbers*>(thread, LINKS), &links);
            const auto told = [&] {
                return std::format("{} counts, {} links, {} bytes read", counts.size(), links.size(), file.place);
            };

            own->ReadMultipleLinkIDs();
            a_tally.check("NiStream::ReadMultipleLinkIDs",
                counts.size() == 1 && counts[0] == 3 && std::ranges::equal(links, std::array<std::uint32_t, 3>{ 1, NOBODY, 0 }) && file.place == 16,
                told);
            own->ReadLinkID();
            own->ReadLinkID();
            a_tally.check("NiStream::ReadLinkID", links.size() == 5 && links[3] == 0 && links[4] == 2 && counts.size() == 1 && file.place == 24, told);
            own->SetNumberOfLinkIDs(OWN_COUNT);
            a_tally.check("NiStream::SetNumberOfLinkIDs", counts.size() == 2 && counts[1] == OWN_COUNT && links.size() == 5 && file.place == 24, told);
            if (a_tally.isWrong()) {
                return;
            }
            for (const auto wanted : { 3U, OWN_COUNT }) {
                const auto count = own->GetNumberOfLinkIDs();
                a_tally.check("NiStream::GetNumberOfLinkIDs", count == wanted, [&] {
                    return std::format("the count is {}, not {}", count, wanted);
                });
            }
            a_tally.check("NiStream::GetNumberOfLinkIDs", own->linkBlockIndex == 2 && own->linkIndex == 0, "its place isn't two further");
            for (const auto* wanted : { objects[1].get(), static_cast<RE::NiObject*>(nullptr), objects[0].get(), objects[0].get(), objects[2].get() }) {
                a_tally.pointer("NiStream::GetObjectFromLinkID", static_cast<const RE::NiObject*>(own->GetObjectFromLinkID()), wanted);
            }
            a_tally.check("NiStream::GetObjectFromLinkID", own->linkIndex == 5, "its place isn't five further");
        }

        // ---- the points of a shape that moves

        /**
         * Two points and their eye data in an own block: each point as three half floats at its vertex, the eye data where the vertices'
         * description says, and nothing else touched.
         */
        void judgePoints(Checks& a_tally)
        {
            constexpr auto POINTS = "BSDynamicTriShape::UpdateDynamicPositions";
            constexpr auto EYES = "BSDynamicTriShape::UpdateDynamicPositionsEyeData";
            // of 16 bytes a vertex, with the eye data at 12
            constexpr std::uint64_t PLAIN = 4ULL << 4 | 3ULL << 36;
            constexpr std::uint64_t HAS_EYES = 1ULL << 62;
            constexpr std::uint64_t SKINNED = 1ULL << 52;
            constexpr std::uint16_t UNTOUCHED = 0xCDCD;
            constexpr std::size_t VERTICES = 2;
            constexpr std::size_t WORDS = 8;
            using Block = std::array<std::uint16_t, WORDS*(VERTICES + 1)>;
            const std::array<RE::NiPoint3, VERTICES> points{ RE::NiPoint3(1.0F, 2.0F, -3.0F), RE::NiPoint3(0.5F, 100.0F, -0.25F) };
            constexpr std::array<std::array<std::uint16_t, 3>, VERTICES> HALVES{ { { 0x3C00, 0x4000, 0xC200 }, { 0x3800, 0x5640, 0xB400 } } };
            constexpr std::array<float, VERTICES> EYE_DATA{ 1.0F, -2.0F };

            Blank<RE::BSDynamicTriShape> own;
            Block block{};
            own->GetDynamicRuntimeData().dynamicData = block.data();
            REL::RelocateMember<std::uint16_t>(&*own, 0x164, 0x1A4) = VERTICES;
            auto& description = REL::RelocateMember<std::uint64_t>(&*own, 0x150, 0x190);
            auto& bound = own->BSGeometry::GetRuntimeData().modelBound;
            const auto start = [&](const std::uint64_t a_description) {
                block.fill(UNTOUCHED);
                description = a_description;
                bound = {};
            };
            const auto holds = [&](const bool a_points, const bool a_eyes) {
                Block wanted{};
                wanted.fill(UNTOUCHED);
                for (std::size_t i = 0; i < VERTICES; ++i) {
                    if (a_points) {
                        std::ranges::copy(HALVES[i], wanted.begin() + i * WORDS);
                    }
                    if (a_eyes) {
                        std::memcpy(&wanted[i * WORDS + 6], &EYE_DATA[i], sizeof(float));
                    }
                }
                return block == wanted && at<std::uint64_t>(&own->GetDynamicRuntimeData().lock, 0) == 0;
            };
            const auto hasBound = [&] {
                const auto apart = (points[1] - points[0]).Length();
                return bound.fRadius >= 0.5F * apart * 0.999F && bound.fRadius <= apart * 1.001F && std::ranges::all_of(points, [&](const RE::NiPoint3& a_point) {
                    return (a_point - bound.center).Length() <= bound.fRadius * 1.001F;
                });
            };

            for (const bool computes : { false, true }) {
                start(PLAIN);
                own->UpdateDynamicPositions(points.data(), computes);
                a_tally.check(POINTS, holds(true, false), "the block hasn't the two points alone, or the shape stays locked");
                a_tally.check(POINTS, computes ? hasBound() : std::abs(bound.fRadius) < 1e-6F, [&] {
                    return std::format("asked for the bound {}: its radius is {}", computes, bound.fRadius);
                });
            }

            struct Case
            {
                std::uint64_t description;
                bool points;
                bool eyes;
                bool writesEyes;
            };

            for (const auto& one : {
                     Case{ PLAIN | HAS_EYES, true, true, true },
                     Case{ PLAIN | HAS_EYES, false, true, true },
                     Case{ PLAIN | HAS_EYES, true, false, false },
                     Case{ PLAIN, true, true, false },
                     Case{ PLAIN | HAS_EYES | SKINNED, true, true, false },
                 }) {
                start(one.description);
                const bool computes = one.points && one.eyes;
                own->UpdateDynamicPositionsEyeData(one.points ? points.data() : nullptr, one.eyes ? EYE_DATA.data() : nullptr, computes);
                a_tally.check(EYES, holds(one.points, one.writesEyes) && (computes ? hasBound() : std::abs(bound.fRadius) < 1e-6F), [&] {
                    return std::format("vertices {:#x}, points {}, eye data {}: the block or the bound isn't what it should be (radius {})",
                        one.description,
                        one.points,
                        one.eyes,
                        bound.fRadius);
                });
            }
        }

        // ---- a list, a build, a switch and a light

        alignas(0x1000) std::array<std::uintptr_t, 0x200> s_page{};

        /**
         * Two entries of an own page go to the front of the list of the page's owner, one after the other.
         */
        void judgePropagate(Checks& a_tally)
        {
            using Entry = RE::Scaleform::Render::ContextImpl::Entry;
            constexpr std::size_t OWNER = 0x18;
            constexpr std::size_t LIST = 0x40;

            struct Links
            {
                Links* one;
                Links* other;
            };

            std::array<std::uintptr_t, 0x10> owner{};
            auto& root = at<Links>(owner.data(), LIST);
            root = { &root, &root };
            s_page.fill(0);
            at<void*>(s_page.data(), OWNER) = owner.data();
            auto& first = at<Entry>(s_page.data(), 0x40);
            auto& second = at<Entry>(s_page.data(), 0x40 + sizeof(Entry));
            first.AddToPropagateImpl();
            second.AddToPropagateImpl();
            const auto& firstLinks = reinterpret_cast<const Links&>(first.node);
            const auto& secondLinks = reinterpret_cast<const Links&>(second.node);
            a_tally.check("Scaleform::Render::ContextImpl::Entry::AddToPropagateImpl",
                root.one == &secondLinks && secondLinks.one == &firstLinks && firstLinks.one == &root && root.other == &firstLinks && firstLinks.other == &secondLinks &&
                    secondLinks.other == &root,
                "the owner's list isn't the second entry and then the first");
        }

        /**
         * An own build of a face without textures: it isn't ready while the entry of its hair's colors is requested, and is in any other state.
         */
        void judgeFacePoll(Checks& a_tally)
        {
            constexpr auto BINDING = "BSFaceGenUtils::PollFaceCustomizationLoads";
            Blank<RE::BSFaceGenUtils::FaceGenData> own;
            Blank<RE::BSResource::EntryBase> entry;
            const auto what = [] {
                return std::string("whether the textures are there");
            };
            a_tally.answer(BINDING, RE::BSFaceGenUtils::PollFaceCustomizationLoads(*own), true, what);
            at<void*>(&own->hairLookupTexture, 0) = &*entry;
            for (std::uint32_t state = 0; state < 6; ++state) {
                at<std::uint32_t>(&*entry, 0xC) = state << 28 | 1;
                a_tally.answer(BINDING, RE::BSFaceGenUtils::PollFaceCustomizationLoads(*own), state != 1 && state != 2, what);
            }
        }

        void noWater(RE::BSGeometryListCullingProcess*)
        {}

        void judgeWaterFunction(Checks& a_tally)
        {
            const auto before = RE::DrawWorld::GetUpdateWaterFunc();
            RE::DrawWorld::SetUpdateWaterFunc(&noWater);
            const auto during = RE::DrawWorld::GetUpdateWaterFunc();
            RE::DrawWorld::SetUpdateWaterFunc(before);
            a_tally.check("DrawWorld::SetUpdateWaterFunc", during == &noWater && RE::DrawWorld::GetUpdateWaterFunc() == before, "what the draw calls isn't what was set");
        }

#ifdef ENABLE_FALLOUT_VR
        /**
         * One light after another at the end of the side that is filled now, taken off again: each switch is one bit of the record.
         */
        void judgeTiledLight(Checks& a_tally)
        {
            const auto side = RE::BSDFTiledLighting::GetWriteSide();
            if (side > 1 || RE::BSDFTiledLighting::GetLightCounts()[side] >= RE::BSDFTiledLighting::MAX_LIGHTS) {
                return a_tally.leave({ "BSDFTiledLighting::AddLight" }, "the list of lights is full");
            }
            auto& count = RE::BSDFTiledLighting::GetLightCounts()[side];
            const auto before = count;
            auto& record = RE::BSDFTiledLighting::GetLightRecords()[side][before];
            const auto kept = record;
            constexpr float LEFT[4]{ 1.5F, 2.5F, 3.5F, 4.5F };
            constexpr float RIGHT[4]{ -1.5F, -2.5F, -3.5F, -4.5F };
            const RE::NiColor color(0.25F, 0.5F, 0.75F);
            const RE::NiPoint3 falloff(5.0F, 6.0F, 7.0F);
            for (const std::uint32_t flags : { 0x01U, 0x02U, 0x04U, 0x08U, 0x10U, 0x15U }) {
                record = {};
                const auto has = [&](const std::uint32_t a_bit) {
                    return (flags & a_bit) != 0;
                };
                RE::BSDFTiledLighting::AddLight(has(1) ? 0 : 1, LEFT, RIGHT, 321.0F, color, falloff, has(2), has(4), has(8), has(0x10));
                const bool holds = count == before + 1 && record.flags == flags && sameNumbers(record.viewPosition[0], LEFT) && sameNumbers(record.viewPosition[1], RIGHT) &&
                                   isNear(record.radius, 321.0F) && isNear(record.color.r, color.r) && isNear(record.color.g, color.g) && isNear(record.color.b, color.b) &&
                                   isNear(record.attenuation.x, falloff.x) && isNear(record.attenuation.y, falloff.y) && isNear(record.attenuation.z, falloff.z);
                const auto after = count;
                count = before;
                a_tally.check("BSDFTiledLighting::AddLight", holds, [&] {
                    return std::format("asked for flags {:#x}: {} lights after {}, flags {:#x}, radius {}", flags, after, before, record.flags, record.radius);
                });
            }
            record = kept;
        }
#endif

        Step ownRecords(Context& ctx)
        {
            Checks tally;
            judgeRequest(tally);
            judgeDemand(tally);
            judgeQueue(tally);
            judgeLinks(tally);
            judgePoints(tally);
            judgePropagate(tally);
            judgeFacePoll(tally);
            judgeWaterFunction(tally);
#ifdef ENABLE_FALLOUT_VR
            judgeTiledLight(tally);
#endif
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "own-records", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "an own resource entry, model links, moving points and a face's build are used as their functions say",
            },
            ownRecords);
    }
}
