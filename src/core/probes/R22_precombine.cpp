// Round 22 (r22), precombines: how a reference that the game merged into its cell's meshes maps to its row in the index,
// its copy in a merged mesh and its triangles in the merged collision. Reading only: nothing of the cell is changed.
// It needs a cell with precombines (most exteriors and vanilla interiors, without a mod that turns them off).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r22_precombine
{
    namespace
    {
        using namespace d_common;
        using Index = RE::BGSCombinedCellGeometryDB::CDX;
        using Key = RE::BGSCombinedCellGeometryDB::CDXInfoKey;
        using Node = RE::BGSCombinedCellGeometryDB::CDXNode;
        using MeshData = RE::hknpCompressedMeshShapeData;
        using Packed = RE::BSPackedCombinedGeomDataExtra;

        struct CombinedCell
        {
            RE::TESObjectCELL* cell = nullptr;
            const RE::ExtraCombinedRefs* extra = nullptr;
        };

        /**
         * The loaded cell with the most references in its merged meshes, or none.
         */
        CombinedCell combinedCell()
        {
            CombinedCell best;
            std::size_t most = 0;
            const auto look = [&](RE::TESObjectCELL& a_cell) {
                const auto* extra = a_cell.extraList ? static_cast<const RE::ExtraCombinedRefs*>(a_cell.extraList->GetByType(RE::EXTRA_DATA_TYPE::kCellCombinedRefs)) : nullptr;
                if (extra && className(extra) == "ExtraCombinedRefs" && extra->GetReferences().size() > most && a_cell.HasAttachedCombinedObjects()) {
                    most = extra->GetReferences().size();
                    best = { &a_cell, extra };
                }
            };
            const auto& tes = *RE::TES::GetSingleton();
            if (tes.interiorCell) {
                look(*tes.interiorCell);
                return best;
            }
            const auto side = tes.gridCells ? tes.gridCells->dimension : 0;
            for (std::uint32_t i = 0; i < side * side; ++i) {
                if (auto* cell = tes.gridCells->GetCell(i / side, i % side); cell && cell->IsAttached()) {
                    look(*cell);
                }
            }
            return best;
        }

        /**
         * A cell's first key of a kind in the index.
         */
        Key keyOf(const RE::TESObjectCELL& a_cell, const std::uint8_t a_kind)
        {
            if (a_cell.IsInterior()) {
                return Key::ForInterior(a_cell.GetFormID(), a_kind);
            }
            const auto* coordinates = a_cell.GetCoordinates();
            return Key::ForExterior(a_cell.worldSpace->GetFormID(), coordinates->cellX, coordinates->cellY, a_kind);
        }

        /**
         * Collects the data of every row with a_key's key below a_node. A child holds the keys up to the one beside it. The
         * index's lock is held.
         */
        void collect(const Node& a_node, const std::uint64_t a_key, std::vector<std::uint64_t>& a_rows, std::string& a_wrong)
        {
            const auto count = a_node.GetCount();
            if (count > (a_node.IsLeaf() ? Node::MAX_ROWS : Node::MAX_KEYS)) {
                a_wrong = std::format("a page of the index has {} rows", count);
                return;
            }
            for (std::uint32_t i = 1; i < count; ++i) {
                if (a_node.rows[i].key < a_node.rows[i - 1].key) {
                    a_wrong = "a page of the index isn't in order";
                    return;
                }
            }
            if (a_node.IsLeaf()) {
                for (std::uint32_t i = 0; i < count; ++i) {
                    if (a_node.rows[i].key == a_key) {
                        a_rows.push_back(a_node.rows[i].data);
                    }
                }
                return;
            }
            for (std::uint32_t i = 0; i <= count && a_wrong.empty(); ++i) {
                const bool endsBefore = i < count && a_node.rows[i].key < a_key;
                const bool startsAfter = i > 0 && a_node.rows[i - 1].key > a_key;
                if (!endsBefore && !startsAfter && a_node.GetChildren()[i]) {
                    collect(*a_node.GetChildren()[i], a_key, a_rows, a_wrong);
                }
            }
        }

        /**
         * The index's rows of the cell's merged meshes against the meshes' files, and IsCombinedObjectRef for the references of
         * the set the cell keeps and for one that isn't merged.
         */
        Step index(Context& ctx)
        {
            const auto [cell, extra] = combinedCell();
            if (!cell) {
                return Step::skip("no loaded cell has merged meshes: go to an exterior with precombines, without a mod that turns them off");
            }
            auto* database = Index::GetSingleton();
            if (!database || className(database) != "BGSCombinedCellGeometryDB::CDX") {
                return Step::fail("CDX::GetSingleton is a " + className(database));
            }
            const auto key = keyOf(*cell, Key::kMergedMesh);
            RE::BGSCombinedCellGeometryDB::CDXTree::Cursor cursor{};
            const bool has = database->GetHasDataForCell(keyOf(*cell, 0), cursor);
            std::vector<std::uint64_t> rows;
            std::string wrong;
            std::uint32_t total = 0;
            std::uint32_t depth = 0;
            {
                auto& lock = database->GetLock();
                lock.lock_read();
                const auto& tree = database->GetTree();
                total = tree.rowCount;
                depth = tree.depth;
                if (tree.root) {
                    collect(*tree.root, key.key, rows, wrong);
                }
                lock.unlock_read();
            }
            const auto& references = extra->GetReferences();
            ctx.note("cell / index rows, levels / this cell's / the cell's own set",
                std::format("{:08X} / {}, {} / {} / {}", cell->GetFormID(), total, depth, rows.size(), references.size()));
            if (!rows.empty() && !references.empty()) {
                ctx.note("first rows / first references",
                    std::format("{:X} {:X} {:X} / {:08X} {:08X}",
                        rows.front(),
                        rows[rows.size() / 2],
                        rows.back(),
                        *references.begin(),
                        *std::next(references.begin(), references.size() / 2)));
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            if (!has || cursor.depth != depth || depth > RE::BGSCombinedCellGeometryDB::CDXTree::MAX_DEPTH) {
                return Step::fail(std::format("GetHasDataForCell gives {} at level {} of {}", has, cursor.depth, depth));
            }
            // the first rows' files, by the two numbers of a row: only a plugin of its own has its name in the path
            const auto* plugin = cell->GetFile(0);
            const bool master = !plugin || _stricmp(plugin->GetFilename().data(), "Fallout4.esm") == 0;
            const auto folder = master ? std::string("Meshes\\PreCombined\\") : std::format("Meshes\\PreCombined\\{}\\", plugin->GetFilename());
            std::uint32_t files = 0;
            std::uint32_t strangers = 0;
            const auto asked = std::min<std::size_t>(rows.size(), 8);
            for (std::size_t i = 0; i < rows.size(); ++i) {
                strangers += (rows[i] >> 32 & 0xFFFFFF) != (cell->GetFormID() & 0xFFFFFF);
                if (i < asked) {
                    files += RE::BSResourceNiBinaryStream(std::format("{}{:08X}_{:08X}_OC.nif", folder, rows[i] >> 32 & 0xFFFFFF, rows[i] & 0xFFFFFFFF).c_str()).good();
                }
            }
            ctx.note("merged mesh files found / rows of another cell", std::format("{} of the first {} in {} / {}", files, asked, folder, strangers));
            std::uint32_t loaded = 0;
            std::uint32_t denied = 0;
            for (const auto id : references) {
                auto* reference = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id);
                if (reference && reference->GetParentCell() == cell) {
                    ++loaded;
                    denied += !cell->IsCombinedObjectRef(*reference);
                }
            }
            const bool player = cell->IsCombinedObjectRef(*RE::PlayerCharacter::GetSingleton());
            ctx.note("merged references loaded / of them denied by IsCombinedObjectRef / the player", std::format("{} / {} / {}", loaded, denied, player));
            if (denied || player) {
                return Step::fail("IsCombinedObjectRef doesn't look in the set ExtraCombinedRefs::GetReferences gives");
            }
            return !rows.empty() && files == asked && strangers == 0 ? Step::pass(std::format("the index names the cell's {} merged meshes by their files", rows.size()))
                                                                     : Step::fail("a row of the index names no merged mesh of the cell");
        }

        RE::NiPoint3 scaled(const float* a_vector)
        {
            return { a_vector[0] * RE::HK_TO_BS_SCALE, a_vector[1] * RE::HK_TO_BS_SCALE, a_vector[2] * RE::HK_TO_BS_SCALE };
        }

        /**
         * A record's bound at its reference's place: a corner and three edges in the world, scale included.
         */
        struct Box
        {
            RE::NiPoint3 corner;
            std::array<RE::NiPoint3, 3> edges;
            RE::NiPoint3 center;
            float radius = 0.0F;
        };

        std::optional<Box> boxOf(const RE::TESObjectREFR& a_reference)
        {
            const auto* base = a_reference.GetObjectReference();
            if (!base) {
                return std::nullopt;
            }
            const auto low = base->GetBoundMin();
            const auto high = base->GetBoundMax();
            if (high.x - low.x < 1.0F || high.y - low.y < 1.0F || high.z - low.z < 1.0F) {
                return std::nullopt;
            }
            RE::NiTransform place;
            a_reference.GetTransform(place);
            Box box;
            box.corner = place * low;
            box.edges = { place * RE::NiPoint3{ high.x, low.y, low.z } - box.corner,
                place * RE::NiPoint3{ low.x, high.y, low.z } - box.corner,
                place * RE::NiPoint3{ low.x, low.y, high.z } - box.corner };
            const auto opposite = place * high;
            box.center = (box.corner + opposite) * 0.5F;
            box.radius = (opposite - box.corner).Length() * 0.5F;
            return box;
        }

        float dot(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right)
        {
            return a_left.x * a_right.x + a_left.y * a_right.y + a_left.z * a_right.z;
        }

        /**
         * A place in a box's own shares of its three edges: 0 to 1 inside.
         */
        std::array<float, 3> shares(const Box& a_box, const RE::NiPoint3& a_point)
        {
            const auto from = a_point - a_box.corner;
            return { dot(from, a_box.edges[0]) / dot(a_box.edges[0], a_box.edges[0]),
                dot(from, a_box.edges[1]) / dot(a_box.edges[1], a_box.edges[1]),
                dot(from, a_box.edges[2]) / dot(a_box.edges[2], a_box.edges[2]) };
        }

        using Triangle = std::array<RE::NiPoint3, 3>;

        /**
         * One vertex of a section, in the shape's own space and Havok's unit; nothing when an index leads out of its array.
         */
        std::optional<std::array<float, 3>> vertexOf(const MeshData::MeshTree& a_tree, const MeshData::Section& a_section, const std::uint32_t a_index)
        {
            if (a_index < a_section.GetPackedVertexCount()) {
                const auto at = a_section.firstPackedVertex + a_index;
                if (at >= static_cast<std::uint32_t>(a_tree.packedVertices.size())) {
                    return std::nullopt;
                }
                const auto bits = a_tree.packedVertices[static_cast<std::int32_t>(at)];
                const auto* parms = a_section.codecParms;
                return std::array{ parms[0] + static_cast<float>(bits & 0x7FF) * parms[3],
                    parms[1] + static_cast<float>(bits >> 11 & 0x7FF) * parms[4],
                    parms[2] + static_cast<float>(bits >> 22) * parms[5] };
            }
            const auto shared = a_section.GetFirstSharedIndex() + a_index - a_section.GetPackedVertexCount();
            if (shared >= static_cast<std::uint32_t>(a_tree.sharedVerticesIndex.size())) {
                return std::nullopt;
            }
            const auto at = static_cast<std::uint32_t>(a_tree.sharedVerticesIndex[static_cast<std::int32_t>(shared)]) | static_cast<std::uint32_t>(a_section.page) << 16;
            if (at >= static_cast<std::uint32_t>(a_tree.sharedVertices.size())) {
                return std::nullopt;
            }
            const auto bits = a_tree.sharedVertices[static_cast<std::int32_t>(at)];
            const auto share = [&](const std::uint64_t a_part, const std::uint64_t a_most, const float a_low, const float a_high) {
                return a_low + static_cast<float>(static_cast<double>(a_part) / static_cast<double>(a_most)) * (a_high - a_low);
            };
            return std::array{ share(bits & 0x1FFFFF, 0x1FFFFF, a_tree.domainMin.x, a_tree.domainMax.x),
                share(bits >> 21 & 0x1FFFFF, 0x1FFFFF, a_tree.domainMin.y, a_tree.domainMax.y),
                share(bits >> 42, 0x3FFFFF, a_tree.domainMin.z, a_tree.domainMax.z) };
        }

        struct Mesh
        {
            std::vector<Triangle> triangles;
            std::vector<std::uint32_t> keys;
            std::uint32_t outside = 0;
            std::uint32_t countsDiffer = 0;
            std::vector<std::uint32_t> customKeys;
            std::string wrong;
        };

        /**
         * Every triangle of a merged collision mesh, in game units and the shape's own space, with its shape key. A vertex
         * outside its section's own domain is counted: the packing would be read wrong.
         */
        Mesh decode(const RE::hknpCompressedMeshShape& a_shape)
        {
            Mesh mesh;
            const auto& tree = a_shape.GetData()->GetMeshTree();
            if (tree.sections.size() < 1 || tree.sections.size() > 100000 || tree.primitives.size() < 1) {
                mesh.wrong = std::format("it has {} sections and {} primitives", tree.sections.size(), tree.primitives.size());
                return mesh;
            }
            for (std::int32_t s = 0; s < tree.sections.size(); ++s) {
                const auto& section = tree.sections[s];
                const auto first = section.GetFirstPrimitive();
                const float slack = 0.05F;
                mesh.countsDiffer += section.GetPackedVertexCount() != section.numPackedVertices;
                for (std::uint32_t p = 0; p < section.GetPrimitiveCount(); ++p) {
                    if (first + p >= static_cast<std::uint32_t>(tree.primitives.size())) {
                        mesh.wrong = std::format("section {}'s primitives lead out of the array", s);
                        return mesh;
                    }
                    const auto& primitive = tree.primitives[static_cast<std::int32_t>(first + p)];
                    const auto& indices = primitive.indices;
                    if (primitive.IsCustom()) {
                        mesh.customKeys.push_back(a_shape.GetShapeKey(static_cast<std::uint32_t>(s), p, false));
                        continue;
                    }
                    if (indices[0] == 0xDE && indices[1] == 0xAD && indices[2] == 0xDE && indices[3] == 0xAD) {
                        continue;
                    }
                    std::array<RE::NiPoint3, 4> corners;
                    for (std::size_t c = 0; c < corners.size(); ++c) {
                        const auto vertex = vertexOf(tree, section, indices[c]);
                        if (!vertex) {
                            mesh.wrong = std::format("section {} primitive {}: vertex {} leads out of its array (packed {}, its own count {})",
                                s,
                                p,
                                indices[c],
                                section.GetPackedVertexCount(),
                                section.numPackedVertices);
                            return mesh;
                        }
                        const auto& v = *vertex;
                        const bool inside = v[0] >= section.domainMin.x - slack && v[0] <= section.domainMax.x + slack && v[1] >= section.domainMin.y - slack &&
                                            v[1] <= section.domainMax.y + slack && v[2] >= section.domainMin.z - slack && v[2] <= section.domainMax.z + slack;
                        mesh.outside += !inside;
                        corners[c] = scaled(v.data());
                    }
                    mesh.triangles.push_back({ corners[0], corners[1], corners[2] });
                    mesh.keys.push_back(a_shape.GetShapeKey(static_cast<std::uint32_t>(s), p, false));
                    if (indices[2] != indices[3]) {
                        mesh.triangles.push_back({ corners[0], corners[2], corners[3] });
                        mesh.keys.push_back(a_shape.GetShapeKey(static_cast<std::uint32_t>(s), p, true));
                    }
                }
            }
            return mesh;
        }

        struct Collision
        {
            const RE::hknpCompressedMeshShape* shape = nullptr;
            const RE::hknpBody* body = nullptr;
            std::string found;
        };

        /**
         * The body and the mesh of a cell's merged collision.
         */
        Collision collisionOf(const RE::TESObjectCELL& a_cell)
        {
            Collision result;
            auto* node = a_cell.loadedData ? a_cell.loadedData->combinedStaticCollision.get() : nullptr;
            if (!node) {
                result.found = "no merged collision";
                return result;
            }
            RE::BSVisit::TraverseScenegraphCollision(node, [&](RE::bhkNPCollisionObject* a_object) {
                const auto* shape = a_object ? a_object->GetShape() : nullptr;
                result.found += className(shape) + " ";
                if (className(shape) == "hknpCompressedMeshShape" && !result.shape) {
                    result.shape = static_cast<const RE::hknpCompressedMeshShape*>(shape);
                    result.body = a_object->GetBody();
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return result;
        }

        /**
         * A shape's place in the world: Havok's rotation columns and translation, in game units.
         */
        RE::NiPoint3 toWorld(const RE::hknpBody& a_body, const RE::NiPoint3& a_point)
        {
            const auto* x = a_body.transformCol0;
            const auto* y = a_body.transformCol1;
            const auto* z = a_body.transformCol2;
            const auto* moved = a_body.transformCol2 + 4;
            return { x[0] * a_point.x + y[0] * a_point.y + z[0] * a_point.z + moved[0] * RE::HK_TO_BS_SCALE,
                x[1] * a_point.x + y[1] * a_point.y + z[1] * a_point.z + moved[1] * RE::HK_TO_BS_SCALE,
                x[2] * a_point.x + y[2] * a_point.y + z[2] * a_point.z + moved[2] * RE::HK_TO_BS_SCALE };
        }

        /**
         * How much of a box's three sides the triangles inside it cover, 0 to 1 each, and how many there are.
         */
        struct Cover
        {
            std::uint32_t triangles = 0;
            std::array<float, 3> sides{};
        };

        Cover cover(const Box& a_box, const std::vector<Triangle>& a_triangles)
        {
            constexpr float MARGIN = 0.05F;
            std::array low{ 2.0F, 2.0F, 2.0F };
            std::array high{ -1.0F, -1.0F, -1.0F };
            Cover result;
            for (const auto& triangle : a_triangles) {
                if ((triangle[0] - a_box.center).SqrLength() > a_box.radius * a_box.radius * 1.5F) {
                    continue;
                }
                std::array<std::array<float, 3>, 3> corners;
                bool inside = true;
                for (std::size_t c = 0; c < 3 && inside; ++c) {
                    corners[c] = shares(a_box, triangle[c]);
                    inside = std::ranges::all_of(corners[c], [](const float a_share) {
                        return a_share >= -MARGIN && a_share <= 1.0F + MARGIN;
                    });
                }
                if (!inside) {
                    continue;
                }
                ++result.triangles;
                for (const auto& corner : corners) {
                    for (std::size_t side = 0; side < 3; ++side) {
                        low[side] = std::min<float>(low[side], corner[side]);
                        high[side] = std::max<float>(high[side], corner[side]);
                    }
                }
            }
            for (std::size_t side = 0; side < 3 && result.triangles; ++side) {
                result.sides[side] = std::clamp(high[side] - low[side], 0.0F, 1.0F);
            }
            return result;
        }

        /**
         * The engine's own list of the shape's keys against the ones GetShapeKey makes, in the engine's order.
         */
        std::string checkKeys(Context& ctx, const RE::hknpCompressedMeshShape& a_shape, const Mesh& a_mesh)
        {
            std::vector<std::uint32_t> keys(a_mesh.keys.size() + a_mesh.customKeys.size() + 256);
            const RE::hknpShape::GetShapeKeysConfig config;
            const auto count = a_shape.GetShapeKeys(keys.data(), static_cast<std::int32_t>(keys.size()), 0xFFFFFFFF, config);
            const auto given = std::min<std::size_t>(count > 0 ? static_cast<std::size_t>(count) : 0, keys.size());
            std::set<std::uint32_t> ours(a_mesh.keys.begin(), a_mesh.keys.end());
            ours.insert(a_mesh.customKeys.begin(), a_mesh.customKeys.end());
            const auto known = static_cast<std::size_t>(std::ranges::count_if(keys.begin(), keys.begin() + static_cast<std::ptrdiff_t>(given), [&](const std::uint32_t a_key) {
                return ours.contains(a_key);
            }));
            ctx.note("shape keys: the engine's / of them made by GetShapeKey / made", std::format("{} / {} / {}", count, known, ours.size()));
            return given > 0 && known == given ? "" : "GetShapeKey doesn't make the keys the engine lists";
        }

        /**
         * The merged collision decoded, and for the cell's merged references how much of their record's box its triangles
         * fill. A record's bound is only a hint, and not every object collides: a third of them well filled is proof enough
         * that the triangles are read in the right place and size.
         */
        Step collision(Context& ctx)
        {
            const auto [cell, extra] = combinedCell();
            if (!cell) {
                return Step::skip("no loaded cell has merged meshes: go to an exterior with precombines, without a mod that turns them off");
            }
            const auto [shape, body, found] = collisionOf(*cell);
            ctx.note("cell / its merged collision", std::format("{:08X} / {}", cell->GetFormID(), found));
            if (!shape || !body || !shape->GetData()) {
                return Step::skip("this cell has no merged collision mesh of its own, or a mod wrapped it");
            }
            auto mesh = decode(*shape);
            ctx.note("sections / of them with another numPackedVertices / triangles / convex pieces / vertices out of their section",
                std::format("{} / {} / {} / {} / {}",
                    shape->GetData()->GetMeshTree().sections.size(),
                    mesh.countsDiffer,
                    mesh.triangles.size(),
                    mesh.customKeys.size(),
                    mesh.outside));
            if (!mesh.wrong.empty() || mesh.triangles.empty()) {
                return Step::fail("the merged collision mesh isn't laid out as declared: " + mesh.wrong);
            }
            if (mesh.outside * 100 > mesh.triangles.size()) {
                return Step::fail(std::format("{} vertices lie outside their section: the packing is read wrong", mesh.outside));
            }
            if (const auto why = checkKeys(ctx, *shape, mesh); !why.empty()) {
                return Step::fail(why);
            }
            for (auto& triangle : mesh.triangles) {
                for (auto& corner : triangle) {
                    corner = toWorld(*body, corner);
                }
            }
            std::uint32_t judged = 0;
            std::uint32_t touched = 0;
            std::uint32_t filled = 0;
            for (const auto id : extra->GetReferences()) {
                const auto* reference = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id);
                const auto box = reference ? boxOf(*reference) : std::nullopt;
                if (!box || box->radius < 40.0F || judged >= 40) {
                    continue;
                }
                ++judged;
                const auto [triangles, sides] = cover(*box, mesh.triangles);
                const auto wide = std::ranges::count_if(sides, [](const float a_side) {
                    return a_side >= 0.7F;
                });
                touched += triangles > 0;
                filled += wide >= 2;
                if (judged <= 6) {
                    ctx.note(std::format("{:08X}", id), std::format("{} triangles fill {:.2f} {:.2f} {:.2f} of its record's box", triangles, sides[0], sides[1], sides[2]));
                }
            }
            ctx.note("references judged / with triangles / two sides filled", std::format("{} / {} / {}", judged, touched, filled));
            if (judged < 5) {
                return Step::skip("too few merged references with a bound of their own to judge");
            }
            return filled * 3 >= judged ? Step::pass(std::format("{} of {} merged references find their triangles, filling their record's box", filled, judged))
                                        : Step::fail(std::format("only {} of {} merged references find triangles that fill their record's box", filled, judged));
        }

        /**
         * One copy of an object in a merged mesh, as the builders were given it.
         */
        struct Copy
        {
            RE::NiPoint3 place;
            RE::NiPoint3 center;
            float radius = 0.0F;
            bool instanced = false;
        };

        /**
         * The copies the builders placed since the game started, by the place's grid square, and what was wrong with them.
         */
        struct Copies
        {
            std::mutex lock;
            std::unordered_multimap<std::int64_t, Copy> byPlace;
            std::uint32_t meshes = 0;
            std::string wrong;
        };

        Copies& copies()
        {
            static Copies all;
            return all;
        }

        constexpr float SQUARE = 64.0F;
        constexpr std::size_t MOST_COPIES = 400000;

        std::int64_t squareOf(const RE::NiPoint3& a_place, const std::int64_t a_x = 0, const std::int64_t a_y = 0)
        {
            const auto x = static_cast<std::int64_t>(std::floor(a_place.x / SQUARE)) + a_x;
            const auto y = static_cast<std::int64_t>(std::floor(a_place.y / SQUARE)) + a_y;
            return x << 32 ^ (y & 0xFFFFFFFF);
        }

        /**
         * What is wrong with a mesh's table of objects, or nothing.
         */
        std::string tableFault(Packed& a_packed)
        {
            const auto name = className(&a_packed);
            if (name != "BSPackedCombinedGeomDataExtra" && name != "BSPackedCombinedSharedGeomDataExtra") {
                return "the builder is given a " + name;
            }
            const auto& objects = a_packed.GetObjects();
            if (objects.size() == 0 || objects.size() > 100000) {
                return std::format("a mesh has {} objects", objects.size());
            }
            for (const auto& object : objects) {
                const auto placed = object.placements ? object.placements->size() : 0;
                if (placed == 0 || placed > 100000 || object.vertices > a_packed.GetVertexCount() || object.triangles[0] > a_packed.GetTriangleCount()) {
                    return std::format("an object has {} copies, {} of {} vertices, {} of {} triangles",
                        placed,
                        object.vertices,
                        a_packed.GetVertexCount(),
                        object.triangles[0],
                        a_packed.GetTriangleCount());
                }
                for (const auto& copy : *object.placements) {
                    if (!(copy.transform.scale > 0.0F && copy.transform.scale < 1000.0F && copy.bound.fRadius >= 0.0F && copy.bound.fRadius < 100000.0F)) {
                        return std::format("a copy has scale {} and radius {}", copy.transform.scale, copy.bound.fRadius);
                    }
                }
            }
            return {};
        }

        /**
         * Keeps every copy of a mesh the game builds. On a loading thread, while the mesh's table still lives.
         */
        void keep(const re::WatchCall& a_call, const bool a_instanced)
        {
            auto& packed = *reinterpret_cast<Packed*>(a_call.args[0]);
            const auto fault = tableFault(packed);
            auto& all = copies();
            const std::scoped_lock lock(all.lock);
            ++all.meshes;
            if (!fault.empty()) {
                if (all.wrong.empty()) {
                    all.wrong = fault;
                }
                return;
            }
            for (const auto& object : packed.GetObjects()) {
                for (const auto& copy : *object.placements) {
                    if (all.byPlace.size() < MOST_COPIES) {
                        all.byPlace.emplace(squareOf(copy.transform.translate),
                            Copy{ .place = copy.transform.translate, .center = copy.bound.center, .radius = copy.bound.fRadius, .instanced = a_instanced });
                    }
                }
            }
        }

        struct Builder
        {
            re::WatchSpec spec;
            bool instanced;
        };

        const std::array<Builder, 2>& builders()
        {
            static const std::array<Builder, 2> both{ Builder{ { .binding = "BSPackedCombinedGeomDataExtra::BuildTriShapeData",
                                                                   .function = REL::Relocation<std::uintptr_t>{ REL::RelocationID(503821, 2318210) }.address(),
                                                                   .prologues = { "488BC44C894018", "488BC44C894018", "488BC44C894018", "488BC44C894018" } },
                                                          false },
                Builder{ { .binding = "BSPackedCombinedGeomDataExtra::BuildMergeInstancedTriShapeData",
                             .function = REL::Relocation<std::uintptr_t>{ REL::RelocationID(657056, 2318211) }.address(),
                             .prologues = { "4C89442418", "4C89442418", "4C89442418", "4C89442418" } },
                    true } };
            return both;
        }

        void watchBuilders(const bool a_atLoad)
        {
            for (const auto& builder : builders()) {
                auto& watch = re::installWatch(builder.spec, a_atLoad);
                if (watch.written()) {
                    watch.setAfter([instanced = builder.instanced](const re::WatchCall& a_call) {
                        keep(a_call, instanced);
                    });
                }
            }
        }

        /**
         * The copies built at a reference's place whose bound fits its record's.
         */
        struct Match
        {
            std::uint32_t atPlace = 0;
            std::uint32_t fitting = 0;
            float radius = 0.0F;
        };

        Match matchOf(const RE::NiPoint3& a_place, const Box& a_box)
        {
            Match match;
            for (std::int64_t x = -1; x <= 1; ++x) {
                for (std::int64_t y = -1; y <= 1; ++y) {
                    const auto [first, last] = copies().byPlace.equal_range(squareOf(a_place, x, y));
                    for (auto entry = first; entry != last; ++entry) {
                        const auto& copy = entry->second;
                        if ((copy.place - a_place).SqrLength() > 1.0F) {
                            continue;
                        }
                        ++match.atPlace;
                        // one of the object's shapes: within the whole object's bound, give or take its rounding
                        const bool fits = copy.radius <= a_box.radius * 1.25F + 8.0F && (copy.center - a_box.center).Length() <= a_box.radius * 1.25F + 8.0F;
                        match.fitting += fits;
                        match.radius = std::max<float>(match.radius, copy.radius);
                    }
                }
            }
            return match;
        }

        /**
         * For the cell's merged references, the copies the builders placed where they stand, against their records' bounds.
         */
        Step parts(Context& ctx)
        {
            watchBuilders(false);
            const auto [cell, extra] = combinedCell();
            auto& all = copies();
            const std::scoped_lock lock(all.lock);
            ctx.note("meshes built / copies kept", std::format("{} / {}", all.meshes, all.byPlace.size()));
            for (const auto& builder : builders()) {
                const auto& watch = re::installWatch(builder.spec);
                ctx.note(std::string(builder.spec.binding), watch.written() ? std::format("{} calls", watch.calls()) : "no hook: " + watch.failure());
            }
            if (!all.wrong.empty()) {
                return Step::fail("a merged mesh's table isn't laid out as declared: " + all.wrong);
            }
            if (!cell) {
                return Step::skip("no loaded cell has merged meshes: go to an exterior with precombines, without a mod that turns them off");
            }
            if (all.meshes == 0) {
                return Step::skip("no merged mesh was built since the game started: load a save in a cell with precombines, or walk to one");
            }
            std::uint32_t judged = 0;
            std::uint32_t found = 0;
            std::uint32_t fitting = 0;
            for (const auto id : extra->GetReferences()) {
                const auto* reference = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id);
                const auto box = reference ? boxOf(*reference) : std::nullopt;
                if (!box || judged >= 400) {
                    continue;
                }
                ++judged;
                const auto match = matchOf(reference->data.location, *box);
                found += match.atPlace > 0;
                fitting += match.fitting > 0;
                if (judged <= 6) {
                    ctx.note(std::format("{:08X}", id),
                        std::format("{} copies at its place, {} fit; radius {:.0f} of its record's {:.0f}", match.atPlace, match.fitting, match.radius, box->radius));
                }
            }
            ctx.note("references judged / with copies / with copies that fit", std::format("{} / {} / {}", judged, found, fitting));
            if (judged == 0) {
                return Step::skip("no merged reference here has a bound of its own");
            }
            return fitting * 2 >= judged ? Step::pass(std::format("{} of {} merged references find their copy, with a bound inside their record's", fitting, judged))
                                         : Step::fail(std::format("only {} of {} merged references find a copy that fits", fitting, judged));
        }

        /**
         * A masked shape of the probe's own around the cell's merged collision: a key switched off in its mask stays off
         * there alone. No body is given the shape, and it goes at the end with the reference it held.
         */
        Step mask(Context& ctx)
        {
            const auto [cell, extra] = combinedCell();
            const auto [shape, body, found] = cell ? collisionOf(*cell) : Collision{};
            if (!shape || !shape->GetData()) {
                return Step::skip("no loaded cell has a merged collision mesh: go to an exterior with precombines");
            }
            const auto before = shape->GetReferenceCount();
            auto* wrapper = RE::hknpMaskedShape::Create(shape);
            if (!wrapper) {
                return Step::skip("this thread has no Havok heap");
            }
            const auto during = shape->GetReferenceCount();
            const auto name = className(wrapper);
            auto* own = wrapper->GetMask();
            const auto mesh = decode(*shape);
            std::string wrong = name == "hknpMaskedShape" ? "" : "Create gives a " + name;
            bool off = false;
            bool other = true;
            if (own && wrong.empty() && mesh.keys.size() > 1) {
                const auto first = mesh.keys.front();
                const auto last = mesh.keys.back();
                const bool on = own->IsShapeKeyEnabled(first) && own->IsShapeKeyEnabled(last);
                own->SetShapeKeyEnabled(first, false);
                own->CommitChanges();
                off = !own->IsShapeKeyEnabled(first);
                other = own->IsShapeKeyEnabled(last);
                wrong = on && off && other ? "" : std::format("the mask starts {}, then the first key is off {}, the last one on {}", on, off, other);
            } else if (wrong.empty()) {
                wrong = "GetMask gives none";
            }
            wrapper->RemoveReference();
            const auto after = shape->GetReferenceCount();
            ctx.note("class / the mesh's references before, during, after", std::format("{} / {} {} {}", name, before, during, after));
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return after == before ? Step::pass("one triangle is off in the probe's own mask, the others are on, the mesh has its references back")
                                   : Step::fail("the mesh's references didn't go back");
        }
    }

    REBENCH_PROBE("R22", "precombine-index", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the index's rows of a loaded cell with merged meshes against ExtraCombinedRefs::GetReferences and IsCombinedObjectRef",
        },
        index);

    REBENCH_PROBE("R22", "precombine-collision", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the merged collision mesh decoded: its vertices against their sections, its keys against the engine's own list, the triangles at merged "
                           "references' places against their records' bounds",
        },
        collision);

    REBENCH_PROBE("R22", "precombine-parts", Safety::Mutating,
        {
            .kind = Kind::Load,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "every copy of an object the mesh builders placed since the game started, against the merged references that stand there and their records' bounds",
            .atLoad =
                [] {
                    watchBuilders(true);
                },
        },
        parts);

    REBENCH_PROBE("R22", "precombine-mask", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "a masked shape of the probe's own around the merged collision: one key off in its mask alone; no body gets the shape, and it is freed again",
        },
        mask);
}
