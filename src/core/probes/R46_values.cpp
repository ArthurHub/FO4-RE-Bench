// Questions the engine asks its own objects, on objects of the bench's own: zeroed memory with the members the question is about, which no
// other thread knows of. The answers are worked out from what was put in.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSTerrainManager.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSPathing.h"
#include "RE/Bethesda/BSShaderMaterial.h"
#include "RE/Bethesda/BShkbAnimationGraph.h"
#include "RE/Bethesda/MenuControls.h"
#include "RE/Bethesda/NavMesh.h"
#include "RE/Bethesda/NavMeshInfoMap.h"
#include "RE/Bethesda/NavMeshObstacleCoverManager.h"
#include "RE/Bethesda/Settings.h"
#include "RE/Bethesda/Sky.h"
#include "RE/Bethesda/TES.h"
#include "RE/Havok/hkRootLevelContainer.h"
#include "RE/Havok/hkaAnimationContainer.h"
#include "RE/Havok/hkbnpPhysicsInterface.h"
#include "RE/Havok/hknpBodyCinfo.h"
#include "RE/Havok/hknpMotionCinfo.h"
#include "RE/Havok/hknpRagdoll.h"
#include "RE/NetImmerse/NiExtraData.h"

#ifdef ENABLE_FALLOUT_VR
#include "RE/Bethesda/BGSCombinedCellGeometryDB.h"
#endif

#include "core/probes/DCommon.h"
#include "core/probes/R46_common.h"

namespace re_bench::probe::r46
{
    namespace
    {
        /**
         * A list of the bench's own in the place of one of the engine's arrays: its data and its size. It is never grown or freed.
         */
        template <class T, class Array>
        void lend(Array& a_array, T* a_data, const std::size_t a_size)
        {
            constexpr std::size_t SIZE_AT = 0x10;
            at<T*>(&a_array, 0) = a_data;
            at<std::uint32_t>(&a_array, SIZE_AT) = static_cast<std::uint32_t>(a_size);
        }

        /**
         * The same for one of the physics engine's arrays, whose size comes right behind the data.
         */
        template <class T>
        void lendPhysics(void* a_array, T* a_data, const std::int32_t a_size)
        {
            at<T*>(a_array, 0) = a_data;
            at<std::int32_t>(a_array, 0x8) = a_size;
        }

        /**
         * A hash table of one slot, so that every key starts at the first of a_entries, which are chained one to the next.
         */
        template <class Entry, std::size_t COUNT>
        void lendTable(void* a_table, std::array<Entry, COUNT>& a_entries)
        {
            constexpr std::size_t CAPACITY_AT = 0xC;
            constexpr std::size_t END_AT = 0x18;
            constexpr std::size_t ENTRIES_AT = 0x28;
            static std::uint64_t end = 0;
            auto* last = reinterpret_cast<Entry*>(&end);
            for (std::size_t i = 0; i < COUNT; ++i) {
                a_entries[i].next = i + 1 < COUNT ? &a_entries[i + 1] : last;
            }
            at<std::uint32_t>(a_table, CAPACITY_AT) = 1;
            at<Entry*>(a_table, END_AT) = last;
            at<Entry*>(a_table, ENTRIES_AT) = a_entries.data();
        }

        // ------------------------------------------------------------------------------------------------ land and paths

        /**
         * A square of eight cells: 0 inside, and the square of the distance past each side and corner.
         */
        void judgeRange(Checks& a_tally)
        {
            constexpr auto BINDING = "BGSTerrainNode::GetRangeSq";
            constexpr float CELL = 4096.0F;
            constexpr std::uint32_t CELLS = 8;
            constexpr std::uint32_t LEVEL_SHIFT = 21;
            Blank<RE::BGSTerrainNode> node;
            node->flags = CELLS << LEVEL_SHIFT;
            node->cellX = 8;
            node->cellY = -16;
            const float left = 8.0F * CELL;
            const float low = -16.0F * CELL;
            const float side = CELLS * CELL;

            struct Case
            {
                RE::NiPoint3 point;
                float square;
            };

            const std::array cases{
                Case{ { left + 100.0F, low + 100.0F, 900.0F }, 0.0F },
                Case{ { left - 300.0F, low + 100.0F, 900.0F }, 300.0F * 300.0F },
                Case{ { left + side + 500.0F, low + 100.0F, 0.0F }, 500.0F * 500.0F },
                Case{ { left + 100.0F, low - 700.0F, 0.0F }, 700.0F * 700.0F },
                Case{ { left - 300.0F, low + side + 400.0F, 0.0F }, 500.0F * 500.0F },
            };
            for (const auto& one : cases) {
                const float square = node->GetRangeSq(one.point);
                a_tally.check(BINDING, node->GetLevel() == CELLS && isNear(square, one.square, 1.0F + one.square * 0.001F), [&] {
                    return std::format("{} at {}, {}, not {}", square, one.point.x, one.point.y, one.square);
                });
            }
        }

        /**
         * Who may cross a triangle: water needs a swimmer or someone who floats, a drop someone who floats, and a narrow place nobody large.
         */
        void judgeTraversable(Checks& a_tally)
        {
            constexpr auto BINDING = "BSPathingLocation::IsTraversable";
            constexpr std::int8_t NARROW = 0x1;
            constexpr std::int8_t WATER = 0x4;
            constexpr std::int8_t FLOAT_ONLY = 0x10;
            constexpr std::uint8_t WALKS = 0x1;
            constexpr std::uint8_t SWIMS = 0x2;
            constexpr std::uint8_t FLOATS = 0x8;
            constexpr std::uint8_t LARGE = 0x10;
            Blank<RE::BSNavmeshInfo> info;
            Blank<RE::BSNavmesh> mesh;
            std::array<RE::BSNavmeshTriangle, 2> triangles{};
            lend(mesh->triangles, triangles.data(), triangles.size());
            info->navMesh = &*mesh;
            RE::BSPathingLocation location;
            location.navMesh = &*info;
            location.triangle = 1;

            struct Case
            {
                std::int8_t triangle;
                std::uint8_t actor;
                bool may;
            };

            constexpr std::array cases{
                Case{ 0, WALKS, true },
                Case{ WATER, WALKS, false },
                Case{ WATER, WALKS | SWIMS, true },
                Case{ WATER, FLOATS, true },
                Case{ NARROW, WALKS, true },
                Case{ NARROW, WALKS | LARGE, false },
                Case{ 0, WALKS | LARGE, true },
                Case{ FLOAT_ONLY, WALKS | SWIMS, false },
                Case{ FLOAT_ONLY, FLOATS, true },
            };
            for (const auto& one : cases) {
                triangles[1].traversalFlags = one.triangle;
                a_tally.answer(BINDING, location.IsTraversable(one.actor), one.may, [&] {
                    return std::format("triangle {:#x}, actor {:#x}", one.triangle, one.actor);
                });
            }
            triangles[1].traversalFlags = 0;
            location.triangle = 2;
            a_tally.answer(BINDING, location.IsTraversable(WALKS), false);
        }

        /**
         * A square of two triangles that share its diagonal, on a navmesh of the bench's own: a circle has to lie on it, and may cross the
         * diagonal as long as the triangles are linked there.
         */
        void judgeClear(Checks& a_tally)
        {
            constexpr auto BINDING = "BSPathingLocation::IsValidLocation";
            constexpr float SIDE = 1000.0F;
            constexpr std::uint16_t NONE = 0xFFFF;
            const RE::NiPoint3 corner{ 1.0e5F, 1.0e5F, 0.0F };
            auto* factory = RE::ConcreteFormFactory<RE::NavMesh>::GetFormFactory();
            auto* form = factory ? factory->Create() : nullptr;
            if (!form) {
                return a_tally.leave({ BINDING }, "the game makes no navmesh");
            }
            // it stays when this ends, empty, as the other navmeshes of the bench's do
            RE::BSNavmesh& mesh = *form;
            mesh.IncRef();
            for (const auto& [x, y] : std::array<std::pair<float, float>, 4>{ { { 0.0F, 0.0F }, { SIDE, 0.0F }, { 0.0F, SIDE }, { SIDE, SIDE } } }) {
                mesh.AddVertex(RE::BSNavmeshVertex{ { corner.x + x, corner.y + y, 0.0F } });
            }
            const auto add = [&](const std::uint16_t a_first, const std::uint16_t a_second, const std::uint16_t a_third) {
                RE::BSNavmeshTriangle triangle{};
                triangle.vertices[0] = a_first;
                triangle.vertices[1] = a_second;
                triangle.vertices[2] = a_third;
                std::ranges::fill(triangle.triangles, NONE);
                mesh.AddTriangle(triangle);
            };
            add(0, 1, 2);
            add(1, 3, 2);
            Blank<RE::BSNavmeshInfo> info;
            const auto ask = [&](const float a_x, const float a_y, const float a_radius, const bool a_wanted) {
                RE::BSPathingLocation location;
                location.location = { corner.x + a_x, corner.y + a_y, 0.0F };
                location.navMesh = &*info;
                location.triangle = 0;
                a_tally.answer(BINDING, location.IsValidLocation(a_radius), a_wanted, [&] {
                    return std::format("{} around {}, {}", a_radius, a_x, a_y);
                });
            };
            ask(250.0F, 250.0F, 100.0F, false);
            info->navMesh = &mesh;
            ask(250.0F, 250.0F, 100.0F, true);
            ask(250.0F, 250.0F, 0.0F, false);
            ask(250.0F, 250.0F, 300.0F, false);
            ask(450.0F, 450.0F, 150.0F, false);
            mesh.LinkAdjacentTriangleEdges();
            ask(450.0F, 450.0F, 150.0F, true);
            mesh.DoClearNavMesh();
        }

        /**
         * The cover on a triangle's edges, by a table of three, and which of it an obstacle has made.
         */
        void judgeCover(Checks& a_tally)
        {
            constexpr auto INDEX = "BSNavmesh::GetCoverIndexForEdge";
            constexpr auto DYNAMIC = "BSNavmesh::IsCoverEdgeDynamic";
            constexpr std::uint16_t NONE = 0xFFFF;
            constexpr std::size_t COUNT_AT = 0x30;

            struct Entry
            {
                std::uint16_t edge;
                std::uint16_t cover;
                Entry* next;
            };

            static_assert(sizeof(Entry) == 0x10);
            Blank<RE::BSNavmesh> mesh;
            // an edge's key is its triangle by four and its number
            std::array entries{ Entry{ 5 * 4 + 1, 7, nullptr }, Entry{ 5 * 4 + 2, 9, nullptr }, Entry{ 300 * 4, 11, nullptr } };
            const auto ask = [&](const std::uint16_t a_triangle, const std::int32_t a_edge, const std::uint16_t a_wanted) {
                const auto cover = mesh->GetCoverIndexForEdge(a_triangle, a_edge);
                a_tally.check(INDEX, cover == a_wanted, [&] {
                    return std::format("edge {} of triangle {} has cover {}, not {}", a_edge, a_triangle, cover, a_wanted);
                });
            };
            ask(5, 1, NONE);
            lendTable(&mesh->coverMap, entries);
            ask(5, 1, 7);
            ask(5, 2, 9);
            ask(300, 0, 11);
            ask(5, 0, NONE);
            ask(4, 1, NONE);

            Blank<RE::BSNavmeshObstacleUndoData> undo;
            std::array<void*, 1> obstacles{ &*undo };
            at<std::int32_t>(&*undo, COUNT_AT) = 10;
            a_tally.answer(DYNAMIC, mesh->IsCoverEdgeDynamic(12), false);
            lend(mesh->obstacles, obstacles.data(), obstacles.size());
            a_tally.answer(DYNAMIC, mesh->IsCoverEdgeDynamic(12), true);
            a_tally.answer(DYNAMIC, mesh->IsCoverEdgeDynamic(10), true);
            a_tally.answer(DYNAMIC, mesh->IsCoverEdgeDynamic(9), false);
        }

        /**
         * The cover the parts of a model give, in a manager with two models.
         */
        void judgeObstacleCover(Checks& a_tally)
        {
            constexpr auto BINDING = "NavMeshObstacleCoverManager::GetObstacleCoverData";
            constexpr std::size_t MODELS_AT = 0x20;
            constexpr std::size_t REFERENCES_AT = 0x18;

            struct Parts
            {
                void* data;
                std::uint64_t capacity;
                std::uint32_t size;
                std::uint32_t pad14;
                std::int32_t references;
            };

            static_assert(offsetof(Parts, size) == 0x10 && offsetof(Parts, references) == REFERENCES_AT);

            struct Entry
            {
                RE::BSFixedString model;
                Parts* parts;
                Entry* next;
            };

            static_assert(sizeof(Entry) == 0x18);
            const RE::BSFixedString crate("REBench\\Crate.nif");
            const RE::BSFixedString table("REBench\\Table.nif");
            const RE::BSFixedString lamp("REBench\\Lamp.nif");
            // more references than the function gives back, so that nothing of the bench's is freed
            constexpr std::int32_t HELD = 100;
            std::array<Blank<RE::BSNavmeshObstacleCoverData>, 3> covers;
            for (auto& cover : covers) {
                at<std::int32_t>(&*cover, 0x8) = HELD;
            }
            std::array<void*, 2> ofCrate{ &*covers[0], &*covers[1] };
            std::array<void*, 1> ofTable{ &*covers[2] };
            Parts crateParts{ ofCrate.data(), 2, 2, 0, HELD };
            Parts tableParts{ ofTable.data(), 1, 1, 0, HELD };
            std::array entries{ Entry{ crate, &crateParts, nullptr }, Entry{ table, &tableParts, nullptr } };
            Blank<RE::NavMeshObstacleCoverManager> manager;
            lendTable(&at<std::byte>(&*manager, MODELS_AT), entries);
            a_tally.pointer(BINDING, manager->GetObstacleCoverData(crate, 0), &*covers[0]);
            a_tally.pointer(BINDING, manager->GetObstacleCoverData(crate, 1), &*covers[1]);
            a_tally.pointer(BINDING, manager->GetObstacleCoverData(table, 0), &*covers[2]);
            a_tally.pointer(BINDING, manager->GetObstacleCoverData(crate, 2), static_cast<void*>(nullptr));
            a_tally.pointer(BINDING, manager->GetObstacleCoverData(lamp, 0), static_cast<void*>(nullptr));
            a_tally.check(BINDING, crateParts.references == HELD && at<std::int32_t>(&*covers[1], 0x8) == HELD, "it keeps references");
        }

        // ------------------------------------------------------------------------------------------------ shapes and materials

        /**
         * A combined mesh is drawn in instances from 64 vertices and 96 triangles on, when one of its shapes stands more than once.
         */
        void judgeMerge(Checks& a_tally)
        {
            constexpr auto BINDING = "BSPackedCombinedGeomDataExtra::ShouldUseMergeInstancedTriShape";
            using Extra = RE::BSPackedCombinedGeomDataExtra;
            constexpr std::size_t SIZE_AT = 0x10;
            Blank<Extra> extra;
            std::array<std::array<std::byte, 0x20>, 2> placements{};
            std::array<Extra::ObjectData, 2> objects{};
            for (std::size_t i = 0; i < objects.size(); ++i) {
                at<void*>(&objects[i], 0) = placements[i].data();
                at<std::uint32_t>(placements[i].data(), SIZE_AT) = 1;
            }
            auto& copies = at<std::uint32_t>(placements[1].data(), SIZE_AT);
            const auto ask = [&](const std::uint32_t a_vertices, const std::uint32_t a_triangles, const std::uint32_t a_copies, const bool a_wanted) {
                extra->totalVerts = a_vertices;
                extra->totalPrims = a_triangles;
                copies = a_copies;
                a_tally.answer(BINDING, extra->ShouldUseMergeInstancedTriShape(), a_wanted, [&] {
                    return std::format("{} vertices, {} triangles, {} copies", a_vertices, a_triangles, a_copies);
                });
            };
            ask(1000, 1000, 5, false);
            lend(extra->GetObjects(), objects.data(), objects.size());
            ask(64, 96, 2, true);
            ask(1000, 1000, 5, true);
            ask(63, 96, 2, false);
            ask(64, 95, 2, false);
            ask(1000, 1000, 1, false);
        }

        /**
         * A material whose type and whose answer to DoIsCopy the bench gives.
         */
        class OwnMaterial
        {
        public:
            explicit OwnMaterial(const RE::BSShaderMaterial::Type a_type)
            {
                _table[TYPE_SLOT] = reinterpret_cast<std::uintptr_t>(&type);
                _table[COPY_SLOT] = reinterpret_cast<std::uintptr_t>(&isCopy);
                at<const void*>(&*_material, 0) = _table.data();
                _material->hashKey = static_cast<std::uint32_t>(a_type);
                _material->uniqueCode = 1;
                _material->texCoordScale[0] = { 1.0F, 1.0F };
            }

            OwnMaterial(const OwnMaterial&) = delete;
            OwnMaterial& operator=(const OwnMaterial&) = delete;

            RE::BSShaderMaterial* operator->()
            {
                return &*_material;
            }

            RE::BSShaderMaterial* get()
            {
                return &*_material;
            }

            /**
             * What DoIsCopy of the material says.
             */
            void setIsCopy(const bool a_isCopy)
            {
                _material->uniqueCode = a_isCopy ? 1 : 0;
            }

        private:
            static constexpr std::size_t TYPE_SLOT = 6;
            static constexpr std::size_t COPY_SLOT = 8;

            static RE::BSShaderMaterial::Type type(const RE::BSShaderMaterial* a_material)
            {
                return static_cast<RE::BSShaderMaterial::Type>(a_material->hashKey);
            }

            static bool isCopy(const RE::BSShaderMaterial* a_material, const RE::BSShaderMaterial*)
            {
                return a_material->uniqueCode != 0;
            }

            std::array<std::uintptr_t, 0x20> _table{};
            Blank<RE::BSShaderMaterial> _material;
        };

        /**
         * A copy has the type, the places and scales of its textures, and the rest that the material itself compares.
         */
        void judgeCopy(Checks& a_tally)
        {
            constexpr auto BINDING = "BSShaderMaterial::IsCopy";
            OwnMaterial first(static_cast<RE::BSShaderMaterial::Type>(1));
            OwnMaterial same(static_cast<RE::BSShaderMaterial::Type>(1));
            OwnMaterial other(static_cast<RE::BSShaderMaterial::Type>(2));
            a_tally.answer(BINDING, first->IsCopy(same.get()), true);
            a_tally.answer(BINDING, first->IsCopy(other.get()), false, [] {
                return std::string("of another type");
            });
            for (float* value : { &same->texCoordOffset[0].x, &same->texCoordOffset[0].y, &same->texCoordScale[0].x, &same->texCoordScale[0].y }) {
                const float before = *value;
                *value = before + 0.0005F;
                a_tally.answer(BINDING, first->IsCopy(same.get()), true);
                *value = before + 0.01F;
                a_tally.answer(BINDING, first->IsCopy(same.get()), false);
                *value = before;
            }
            first.setIsCopy(false);
            a_tally.answer(BINDING, first->IsCopy(same.get()), false, [] {
                return std::string("with something else that differs");
            });
        }

        // ------------------------------------------------------------------------------------------------ extra data

        /**
         * A list without a model of its own, and then with one.
         */
        void judgeModelSwap(Checks& a_tally)
        {
            constexpr auto BINDING = "ExtraDataList::GetModelSwap";
            auto* thing = findForm<RE::TESObjectMISC>([](const RE::TESObjectMISC& a_misc) {
                return *a_misc.GetModel() != '\0';
            });
            if (!thing) {
                return a_tally.leave({ BINDING }, "no form with a model");
            }
            auto* list = new RE::ExtraDataList();
            a_tally.pointer(BINDING, list->GetModelSwap(), static_cast<RE::TESModel*>(nullptr));
            list->SetModelSwap(thing, thing);
            a_tally.pointer(BINDING, list->GetModelSwap(), static_cast<RE::TESModel*>(thing));
            r38::destroyList(list);
        }

        /**
         * The first of two interactions of a list, counted, in the place of the one that was given before.
         */
        void judgeInteraction(Checks& a_tally)
        {
            constexpr auto OF_LIST = "ExtraDataList::GetInteraction";
            constexpr auto OF_REFERENCE = "TESObjectREFR::GetInteraction";
            constexpr std::size_t LIST_AT = 0x100;

            struct Interaction
            {
                void* vtable = nullptr;
                std::int32_t references = 100;
            };

            using Pointer = RE::BSTSmartPointer<RE::RefrInteraction>;
            std::array<Interaction, 3> all{};
            auto* list = new RE::ExtraDataList();
            // a smart pointer of the engine's, held as the plain pointer it is
            void* held = nullptr;
            list->GetInteraction(reinterpret_cast<Pointer&>(held));
            a_tally.pointer(OF_LIST, held, static_cast<void*>(nullptr));
            auto* extra = r38::makeExtra<RE::ExtraInteraction>();
            std::array<void*, 2> interactions{ &all[0], &all[1] };
            lend(extra->interactions, interactions.data(), interactions.size());
            list->AddExtra(extra);
            held = &all[2];
            list->GetInteraction(reinterpret_cast<Pointer&>(held));
            a_tally.pointer(OF_LIST, held, &all[0]);
            a_tally.check(OF_LIST, all[0].references == 101 && all[1].references == 100 && all[2].references == 99, "the interactions aren't counted right");

            Blank<RE::TESObjectREFR> reference;
            at<RE::ExtraDataList*>(&*reference, LIST_AT) = list;
            held = nullptr;
            a_tally.answer(OF_REFERENCE, reference->GetInteraction(reinterpret_cast<Pointer&>(held)), true);
            a_tally.check(OF_REFERENCE, held == &all[0], "it gives another interaction");
            lend(extra->interactions, static_cast<void**>(nullptr), 0);
            held = nullptr;
            a_tally.answer(OF_REFERENCE, reference->GetInteraction(reinterpret_cast<Pointer&>(held)), false);
            r38::destroyList(list);
        }

        /**
         * The bones' scales an actor's extra data holds, null without them.
         */
        void judgeBoneScales(Checks& a_tally)
        {
            constexpr auto BINDING = "AIProcess::GetBoneScaleMap";
            constexpr std::size_t LIST_AT = 0x100;
            const auto actor = std::make_unique<Blank<RE::Actor>>();
            Blank<RE::AIProcess> process;
            RE::BSTHashMap<RE::BSFixedString, RE::NiPoint3> scales;
            auto* list = new RE::ExtraDataList();
            at<RE::ExtraDataList*>(&**actor, LIST_AT) = list;
            a_tally.pointer(BINDING, process->GetBoneScaleMap(**actor, false, nullptr), static_cast<void*>(nullptr));
            auto* extra = r38::makeExtra<RE::ExtraBoneScaleMap>();
            extra->boneScaleMap = &scales;
            list->AddExtra(extra);
            a_tally.pointer(BINDING, process->GetBoneScaleMap(**actor, false, nullptr), &scales);
            extra->boneScaleMap = nullptr;
            r38::destroyList(list);
        }

        // ------------------------------------------------------------------------------------------------ the sky and the settings

        /**
         * The more a climate and a weather change, the shorter the weather lasts, between the game's two settings.
         */
        void judgeWeather(Checks& a_tally)
        {
            constexpr auto BINDING = "Sky::GetCurrentWeatherDuration";
            constexpr std::size_t VOLATILITY = 4;
            constexpr float MOST = 255.0F;
            const auto* shortest = RE::GameSettingCollection::GetSingleton()->GetSetting("fWeatherDurationMin");
            const auto* longest = RE::GameSettingCollection::GetSingleton()->GetSetting("fWeatherDurationMax");
            if (!shortest || !longest) {
                return a_tally.leave({ BINDING }, "the game has no settings for it");
            }
            const auto sky = std::make_unique<Blank<RE::Sky>>();
            const auto weather = std::make_unique<Blank<RE::TESWeather>>();
            Blank<RE::TESClimate> climate;
            const auto ask = [&](const float a_wanted) {
                const float hours = (*sky)->GetCurrentWeatherDuration();
                a_tally.check(BINDING, isNear(hours, a_wanted, 0.001F), [&] {
                    return std::format("{} hours, not {}", hours, a_wanted);
                });
            };
            const auto last = [&](const std::uint8_t a_climate, const float a_weather) {
                climate->data[VOLATILITY] = static_cast<std::int8_t>(a_climate);
                (*weather)->volatilityMult = a_weather;
                const float share = std::clamp(static_cast<float>(a_climate) * a_weather, 0.0F, MOST) / MOST;
                ask((std::max)(0.1F, longest->GetFloat() + (shortest->GetFloat() - longest->GetFloat()) * share));
            };
            (*sky)->currentClimate = &*climate;
            ask(0.1F);
            (*sky)->currentWeather = &**weather;
            last(0, 1.0F);
            last(51, 1.0F);
            last(200, 0.5F);
            last(200, 3.0F);
            last(100, -1.0F);
        }

        /**
         * How many cells the game keeps, by its settings: as they are, and with another number in them for the call.
         */
        void judgeBuffers(Checks& a_tally)
        {
            constexpr std::uint32_t OTHER = 77;
            const auto judge = [&](const char* a_binding, const char* a_setting, std::uint32_t (*a_ask)()) {
                auto* setting = RE::GetINISetting(a_setting);
                if (!setting) {
                    return a_tally.leave({ a_binding }, "the game has no setting for it");
                }
                const auto before = setting->GetUInt();
                a_tally.check(a_binding, a_ask() == before, "it isn't the setting's number");
                setting->SetUInt(OTHER);
                const auto given = a_ask();
                setting->SetUInt(before);
                a_tally.check(a_binding, given == OTHER, "it doesn't change with the setting");
            };
            judge("TES::GetExteriorBufferSize", "uExterior Cell Buffer:General", &RE::TES::GetExteriorBufferSize);
            judge("TES::GetInteriorBufferSize", "uInterior Cell Buffer:General", &RE::TES::GetInteriorBufferSize);
        }

        // ------------------------------------------------------------------------------------------------ physics and animation

        /**
         * The mass of a ragdoll's bodies in their file, by the motion each of them has there.
         */
        void judgeMass(Checks& a_tally)
        {
            constexpr auto BINDING = "hkbnpRagdollInterface::GetOriginalMassOfBody";
            constexpr std::size_t DATA_AT = 0x10;
            constexpr std::size_t RAGDOLL_AT = 0x18;
            constexpr std::size_t BODIES_AT = 0x20;
            constexpr std::size_t MOTIONS_IN_DATA_AT = 0x30;
            constexpr std::size_t BODIES_IN_DATA_AT = 0x40;
            Blank<RE::hkbnpRagdollInterface> graph;
            Blank<RE::hknpRagdoll> ragdoll;
            Blank<RE::hknpRagdollData> data;
            std::array<Blank<RE::hknpMotionCinfo>, 3> motions;
            std::array<Blank<RE::hknpBodyCinfo>, 3> bodies;
            motions[0]->inverseMass = 0.0F;
            motions[1]->inverseMass = 0.25F;
            motions[2]->inverseMass = 0.1F;
            const std::array<std::int32_t, 3> motionOf{ 2, 0, 1 };
            constexpr std::size_t MOTION_AT = 0xC;
            for (std::size_t i = 0; i < bodies.size(); ++i) {
                at<std::int32_t>(&*bodies[i], MOTION_AT) = motionOf[i];
            }
            std::array<std::uint32_t, 3> ids{ 41, 42, 43 };
            lendPhysics(&at<std::byte>(&*data, MOTIONS_IN_DATA_AT), motions.data(), 3);
            lendPhysics(&at<std::byte>(&*data, BODIES_IN_DATA_AT), bodies.data(), 3);
            lendPhysics(&at<std::byte>(&*ragdoll, BODIES_AT), ids.data(), 3);
            at<void*>(&*ragdoll, DATA_AT) = &*data;
            const auto ask = [&](const std::uint32_t a_id, const float a_wanted) {
                RE::hknpBodyId id;
                at<std::uint32_t>(&id, 0) = a_id;
                const float mass = graph->GetOriginalMassOfBody(id);
                a_tally.check(BINDING, isNear(mass, a_wanted, 0.001F), [&] {
                    return std::format("body {} has {}, not {}", a_id, mass, a_wanted);
                });
            };
            ask(41, 0.0F);
            at<void*>(&*graph, RAGDOLL_AT) = &*ragdoll;
            ask(41, 10.0F);
            ask(42, 0.0F);
            ask(43, 4.0F);
        }

        /**
         * The bindings of the animations in a file, behind an object of another class.
         */
        void judgeBinding(Checks& a_tally)
        {
            constexpr auto BINDING = "BShkbUtils::RetrieveBindingFromContainer";
            constexpr std::size_t CLASS_AT = 0x8;
            constexpr std::size_t VARIANT_AT = 0x10;
            constexpr std::size_t BINDINGS_AT = 0x30;
            using Variant = std::array<std::byte, sizeof(RE::hkRootLevelContainer::NamedVariant)>;
            Blank<RE::hkRootLevelContainer> file;
            Blank<RE::hkaAnimationContainer> animations;
            Blank<RE::hknpRagdollData> decoy;
            std::array<std::byte, 0x10> first{};
            std::array<std::byte, 0x10> second{};
            std::array<void*, 2> bindings{ first.data(), second.data() };
            std::array<Variant, 2> variants{};
            // the engine knows an object's class by its vtable, and by the name beside it where it doesn't
            alignas(2) static constexpr char IS_RAGDOLL[] = "hknpRagdollData";
            alignas(2) static constexpr char IS_ANIMATIONS[] = "hkaAnimationContainer";
            RE::stl::emplace_vtable(&*animations);
            RE::stl::emplace_vtable(&*decoy);
            at<const char*>(variants[0].data(), CLASS_AT) = IS_RAGDOLL;
            at<const char*>(variants[1].data(), CLASS_AT) = IS_ANIMATIONS;
            at<void*>(variants[0].data(), VARIANT_AT) = &*decoy;
            at<void*>(variants[1].data(), VARIANT_AT) = &*animations;
            const auto ask = [&](const std::int32_t a_variants, const std::int32_t a_bindings, const void* a_wanted) {
                lendPhysics(&*file, variants.data(), a_variants);
                lendPhysics(&at<std::byte>(&*animations, BINDINGS_AT), bindings.data(), a_bindings);
                auto* found = reinterpret_cast<RE::hkaAnimationBinding*>(&variants);
                const auto count = RE::BShkbUtils::RetrieveBindingFromContainer(*file, found, "REBench");
                a_tally.check(BINDING, count == (a_wanted ? a_bindings : 0) && static_cast<const void*>(found) == a_wanted, [&] {
                    return std::format("{} bindings, the first {:p}, not {} and {:p}", count, static_cast<void*>(found), a_bindings, a_wanted);
                });
            };
            ask(2, 2, first.data());
            ask(2, 1, first.data());
            ask(2, 0, nullptr);
            ask(1, 2, nullptr);
        }

        // ------------------------------------------------------------------------------------------------ input

        /**
         * The eight handlers of the menus' buttons, each in its place and once in the list, for controls of the bench's own.
         */
        void judgeHandlers(Checks& a_tally)
        {
            constexpr auto BINDING = "MenuControls::RegisterHandlers";
            constexpr std::size_t FIRST_AT = 0x30;
            constexpr std::array CLASSES{ "GFxConvertHandler",
                "DisconnectHandler",
                "ClickHandler",
                "QuickSaveLoadHandler",
                "MenuOpenHandler",
                "ScreenshotHandler",
                "CameraZoomHandler",
                "PipboyHandler" };
            Blank<RE::MenuControls> controls;
            controls->RegisterHandlers();
            for (std::size_t i = 0; i < CLASSES.size(); ++i) {
                auto* handler = at<RE::BSInputEventUser*>(&*controls, FIRST_AT + i * sizeof(void*));
                const auto name = d_common::className(handler);
                const auto listed = std::ranges::count(controls->handlers, handler);
                a_tally.check(BINDING, name == CLASSES[i] && listed == 1 && handler->inputEventHandlingEnabled, [&] {
                    return std::format("a {} in the place of {}, {} times in the list", name, CLASSES[i], listed);
                });
            }
            for (std::size_t i = 0; i < CLASSES.size(); ++i) {
                delete at<RE::BSInputEventUser*>(&*controls, FIRST_AT + i * sizeof(void*));
            }
            controls->handlers.clear();
            controls->handlers.shrink_to_fit();
        }

#ifdef ENABLE_FALLOUT_VR
        // ------------------------------------------------------------------------------------------------ the index of combined meshes

        /**
         * A tree of a node over three leaves, asked for rows that are there, that lie between two, and that come after the last.
         */
        void judgeCursor(Checks& a_tally)
        {
            using namespace RE::BGSCombinedCellGeometryDB;
            constexpr auto BINDING = "BGSCombinedCellGeometryDB::CDXTree::CursorGoto";
            constexpr std::uint32_t LEAF = 0x80000000;
            constexpr std::uint32_t ROWS = 4;
            constexpr std::size_t CHILDREN_AT = 0xAA0;
            const auto leaves = std::make_unique<std::array<Blank<CDXNode>, 3>>();
            const auto root = std::make_unique<Blank<CDXNode>>();
            // the rows 10 to 40, 50 to 80 and 90 to 120
            for (std::uint32_t i = 0; i < 3; ++i) {
                auto& leaf = *(*leaves)[i];
                for (std::uint32_t row = 0; row < ROWS; ++row) {
                    leaf.rows[row] = { (i * ROWS + row + 1) * 10ULL, row };
                }
                leaf.count = LEAF | ROWS;
                at<CDXNode*>(&**root, CHILDREN_AT + i * sizeof(void*)) = &leaf;
                (**root).rows[i] = leaf.rows[ROWS - 1];
            }
            (**root).count = 2;
            const CDXTree tree{ .pager = nullptr, .root = &**root, .rootIndex = 5, .rowCount = 3 * ROWS, .depth = 2 };

            struct Case
            {
                std::uint64_t key;
                std::uint64_t data;
                std::uint32_t leaf;
                std::uint32_t row;
                bool isThere;
            };

            constexpr std::array cases{
                Case{ 10, 0, 0, 0, true },
                Case{ 30, 2, 0, 2, true },
                Case{ 30, 1, 0, 2, false },
                Case{ 40, 3, 0, 3, true },
                Case{ 41, 0, 1, 0, false },
                Case{ 80, 3, 1, 3, true },
                Case{ 95, 0, 2, 1, false },
                Case{ 120, 3, 2, 3, true },
                Case{ 200, 0, 2, 4, false },
            };
            CDXTree::Cursor cursor{};
            for (const auto& one : cases) {
                const bool isThere = tree.CursorGoto(cursor, { one.key, one.data });
                a_tally.answer(BINDING, isThere, one.isThere, [&] {
                    return std::format("row {}, {}", one.key, one.data);
                });
                a_tally.check(BINDING,
                    cursor.depth == 2 && cursor.pages[0].node == &**root && cursor.pages[1].node == &*(*leaves)[one.leaf] && cursor.positions[1] == one.row,
                    [&] {
                        return std::format("row {}, {} is at {} of another leaf or place", one.key, one.data, cursor.positions[1]);
                    });
            }
        }
#endif

        Step ownValues(Context& ctx)
        {
            Checks tally;
            judgeRange(tally);
            judgeTraversable(tally);
            judgeClear(tally);
            judgeCover(tally);
            judgeObstacleCover(tally);
            judgeMerge(tally);
            judgeCopy(tally);
            judgeModelSwap(tally);
            judgeInteraction(tally);
            judgeBoneScales(tally);
            judgeWeather(tally);
            judgeBuffers(tally);
            judgeMass(tally);
            judgeBinding(tally);
            judgeHandlers(tally);
#ifdef ENABLE_FALLOUT_VR
            judgeCursor(tally);
#endif
            return tally.result(ctx);
        }

        REBENCH_PROBE("R46", "own-values", Safety::Mutating,
            { .kind = Kind::Call,
                .description = "What land, paths, shapes, materials, extra data, the sky, a ragdoll and an animation file answer about themselves, on objects of the bench's own" },
            ownValues);
    }
}
