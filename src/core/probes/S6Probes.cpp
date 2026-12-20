// Slice S6: Havok's shapes and compounds, the world's materials and motion properties. The probes make shapes of their own in
// the Havok heap and release them; no shape gets into a world.

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr float CLOSE = 0.01f;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        bool isClose(const float left, const float right, const float tolerance = CLOSE)
        {
            return std::abs(left - right) <= tolerance;
        }

        bool isClose(const RE::hkVector4f& left, const RE::hkVector4f& right, const float tolerance = CLOSE)
        {
            return isClose(left.x, right.x, tolerance) && isClose(left.y, right.y, tolerance) && isClose(left.z, right.z, tolerance);
        }

        std::string text(const RE::hkVector4f& v)
        {
            return std::format("{:.3f} {:.3f} {:.3f}", v.x, v.y, v.z);
        }

        /**
         * Holds a shape the engine just made, which comes with one reference, and releases it at the end.
         */
        template <class T>
        RE::hkRefPtr<T> adopt(T* shape)
        {
            RE::hkRefPtr<T> result{ shape };
            if (shape) {
                shape->RemoveReference();
            }
            return result;
        }

        RE::hkTransformf at(const RE::hkVector4f& position)
        {
            RE::hkTransformf result;
            result.SetIdentity();
            result.translation = { position.x, position.y, position.z, 0.0f };
            return result;
        }

        /**
         * The box the engine computes around a shape at the origin, from its class's own code.
         */
        RE::hkAabb boxOf(const RE::hknpShape& shape)
        {
            alignas(16) const RE::hkTransformf origin = at({});
            RE::hkAabb box;
            shape.CalcAabb(origin, box);
            return box;
        }

        std::string describe(const RE::hknpConvexShape* shape)
        {
            return shape ? std::format("{}, {} references, size {:X}, radius {:.3f}, {} vertices",
                               className(shape),
                               shape->GetReferenceCount(),
                               shape->GetMemorySize(),
                               shape->convexRadius,
                               shape->vertices.size())
                         : "no shape";
        }

        /**
         * What holds for every convex shape the engine makes: its class and type, one reference, and the size that the
         * class itself computes from the number of vertices and faces. An error text, or an empty one.
         */
        std::string checkNew(const RE::hknpConvexShape* shape, const std::string_view name, const RE::hknpShapeType::Enum type)
        {
            if (className(shape) != name) {
                return std::format("{} instead of {}", className(shape), name);
            }
            if (shape->GetType() != type) {
                return std::format("{} says it is of type {}", name, std::to_underlying(shape->GetType()));
            }
            if (shape->GetReferenceCount() != 1 || shape->GetMemorySize() != shape->CalcSize()) {
                return std::format("{} has {} references and size {:X}, its class says {:X}", name, shape->GetReferenceCount(), shape->GetMemorySize(), shape->CalcSize());
            }
            return {};
        }

        bool hasHavokHeap()
        {
            const auto* router = RE::hkMemoryRouter::GetInstancePtr();
            return router && router->heap;
        }

        Step sphereShape(Context& ctx)
        {
            if (!hasHavokHeap()) {
                return Step::fail("the thread has no Havok heap");
            }
            const RE::hkVector4f center{ 1.0f, 2.0f, 3.0f };
            constexpr float RADIUS = 0.25f;
            const auto sphere = adopt(RE::hknpSphereShape::CreateSphereShape(center, RADIUS));
            ctx.note("sphere", describe(sphere.get()));
            if (const auto error = checkNew(sphere.get(), "hknpSphereShape", RE::hknpShapeType::Enum::kSphere); !error.empty()) {
                return Step::fail(error);
            }
            if (!isClose(sphere->convexRadius, RADIUS) || sphere->vertices.size() != 4 || !std::ranges::all_of(sphere->vertices, [&](const auto& v) {
                    return isClose(v, center) && v.GetId() == 0;
                })) {
                return Step::fail("the radius or the vertices aren't the sphere's");
            }
            const auto box = boxOf(*sphere);
            ctx.note("box", std::format("{} to {}", text(box.min), text(box.max)));
            if (!isClose(box.min, { 0.75f, 1.75f, 2.75f }) || !isClose(box.max, { 1.25f, 2.25f, 3.25f })) {
                return Step::fail("the engine's box isn't around the sphere");
            }

            constexpr std::uint32_t MATERIAL = 0x12345678;
            sphere->userData = MATERIAL;
            const auto material = RE::bhkUtilFunctions::GetMaterialForShape(sphere.get());
            ctx.note("material", std::format("{:X}", material));
            if (material != MATERIAL) {
                return Step::fail("GetMaterialForShape doesn't give the shape's userData");
            }

            std::uint16_t during = 0;
            {
                const RE::hkRefPtr<RE::hknpSphereShape> second{ sphere };
                during = sphere->GetReferenceCount();
            }
            ctx.note("references", std::format("{}, then {}", during, sphere->GetReferenceCount()));
            return during == 2 && sphere->GetReferenceCount() == 1 ? Step::pass() : Step::fail("the references count wrong");
        }

        Step convexBox(Context& ctx)
        {
            if (!hasHavokHeap()) {
                return Step::fail("the thread has no Havok heap");
            }
            const RE::hkVector4f halfExtent{ 1.0f, 2.0f, 3.0f };
            constexpr float RADIUS = 0.05f;
            const auto box = adopt(RE::hknpConvexShape::CreateFromHalfExtents(halfExtent, RADIUS));
            ctx.note("box", describe(box.get()));
            if (const auto error = checkNew(box.get(), "hknpConvexPolytopeShape", RE::hknpShapeType::Enum::kConvexPolytope); !error.empty()) {
                return Step::fail(error);
            }
            const auto& polytope = static_cast<const RE::hknpConvexPolytopeShape&>(*box);
            ctx.note("faces",
                std::format("{} faces, {} planes, {} indices, {} unique vertices",
                    polytope.faces.size(),
                    polytope.planes.size(),
                    polytope.indices.size(),
                    box->GetNumberOfUniqueVertices()));
            if (!isClose(box->convexRadius, RADIUS) || box->vertices.size() != 8 || box->GetNumberOfUniqueVertices() != 8 || polytope.faces.size() != box->GetNumberOfFaces() ||
                polytope.faces.size() < 6 || polytope.planes.size() < 6) {
                return Step::fail("a box has 8 vertices and 6 faces");
            }
            for (std::int32_t i = 0; i < 6; ++i) {
                const auto& face = polytope.faces[i];
                const auto& plane = polytope.planes[i];
                if (face.numIndices != 4 || face.firstIndex + 4 > polytope.indices.size()) {
                    return Step::fail(std::format("face {} has {} indices from {}", i, face.numIndices, face.firstIndex));
                }
                // each corner of the face lies in its plane
                for (std::int32_t corner = 0; corner < 4; ++corner) {
                    const auto& v = box->vertices[polytope.indices[face.firstIndex + corner]];
                    if (!isClose(v.x * plane.x + v.y * plane.y + v.z * plane.z + plane.w, 0.0f)) {
                        return Step::fail(std::format("corner {} of face {} isn't in the face's plane", corner, i));
                    }
                }
            }
            const auto around = boxOf(*box);
            ctx.note("engine's box", std::format("{} to {}", text(around.min), text(around.max)));
            if (!isClose(around.max, halfExtent, 0.02f) || !isClose(around.min, { -1.0f, -2.0f, -3.0f }, 0.02f)) {
                return Step::fail("the radius isn't taken off the faces");
            }

            // the same box off the origin, without mass properties
            RE::hkAabb aabb;
            aabb.min = { 0.0f, 0.0f, 0.0f };
            aabb.max = { 2.0f, 4.0f, 6.0f };
            RE::hknpConvexShape::BuildConfig config;
            config.buildMassProperties = false;
            const auto moved = adopt(RE::hknpConvexShape::CreateFromAabb(aabb, RADIUS, config));
            ctx.note("from a box", describe(moved.get()));
            if (const auto error = checkNew(moved.get(), "hknpConvexPolytopeShape", RE::hknpShapeType::Enum::kConvexPolytope); !error.empty()) {
                return Step::fail(error);
            }
            const auto movedBox = boxOf(*moved);
            if (!isClose(movedBox.min, aabb.min, 0.02f) || !isClose(movedBox.max, aabb.max, 0.02f)) {
                return Step::fail(std::format("the shape of a box is {} to {}", text(movedBox.min), text(movedBox.max)));
            }
            ctx.note("mass properties", std::format("{}, then {}", box->properties ? "yes" : "no", moved->properties ? "yes" : "no"));
            return box->properties && !moved->properties ? Step::pass() : Step::fail("buildMassProperties isn't on by default, or isn't read");
        }

        /**
         * One shape for each number of points, the shape without faces, and the cylinder.
         */
        Step convexHull(Context& ctx)
        {
            using Type = RE::hknpShapeType::Enum;
            if (!hasHavokHeap()) {
                return Step::fail("the thread has no Havok heap");
            }
            const RE::hkVector4f points[]{ { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
            constexpr float RADIUS = 0.01f;

            struct Expected
            {
                std::string_view name;
                Type type;
            };

            constexpr Expected BY_COUNT[]{ { "hknpSphereShape", Type::kSphere },
                { "hknpCapsuleShape", Type::kCapsule },
                { "hknpTriangleShape", Type::kTriangle },
                { "hknpConvexPolytopeShape", Type::kConvexPolytope } };
            for (std::int32_t count = 1; count <= 4; ++count) {
                const auto shape = adopt(RE::hknpConvexShape::CreateFromVertices({ points, count }, RADIUS));
                ctx.note(std::format("{} points", count), describe(shape.get()));
                if (const auto error = checkNew(shape.get(), BY_COUNT[count - 1].name, BY_COUNT[count - 1].type); !error.empty()) {
                    return Step::fail(error);
                }
            }
            const auto hull = adopt(RE::hknpConvexPolytopeShape::CreateFromVerticesInternal({ points, 4 }, RADIUS));
            if (const auto error = checkNew(hull.get(), "hknpConvexPolytopeShape", Type::kConvexPolytope); !error.empty()) {
                return Step::fail("CreateFromVerticesInternal: " + error);
            }
            if (hull->GetNumberOfUniqueVertices() != 4) {
                return Step::fail("CreateFromVerticesInternal: not 4 vertices");
            }

            const std::uint16_t indices[]{ 3, 1, 0, 2 };
            RE::hknpConvexShape::BuildConfig config;
            if (adopt(RE::hknpConvexShape::CreateFromIndexedVertices(points, indices, 4, RADIUS, config))) {
                return Step::fail("CreateFromIndexedVertices makes a shape though faces are asked for");
            }
            config.buildFaces = false;
            const auto indexed = adopt(RE::hknpConvexShape::CreateFromIndexedVertices(points, indices, 4, RADIUS, config));
            ctx.note("indexed", describe(indexed.get()));
            if (const auto error = checkNew(indexed.get(), "hknpConvexShape", Type::kConvex); !error.empty()) {
                return Step::fail(error);
            }
            for (std::int32_t i = 0; i < 4; ++i) {
                if (!isClose(indexed->vertices[i], points[indices[i]])) {
                    return Step::fail(std::format("vertex {} is {}, number {}", i, text(indexed->vertices[i]), indexed->vertices[i].GetId()));
                }
            }

            const RE::hkVector4f halfExtent{ 1.0f, 2.0f, 1.5f };
            const auto cylinder = adopt(RE::hknpConvexShape::CreateFromCylinder(halfExtent, 16, RADIUS));
            ctx.note("cylinder", describe(cylinder.get()));
            if (const auto error = checkNew(cylinder.get(), "hknpConvexPolytopeShape", Type::kConvexPolytope); !error.empty()) {
                return Step::fail(error);
            }
            const auto box = boxOf(*cylinder);
            ctx.note("cylinder's box", std::format("{} to {}, {} unique vertices", text(box.min), text(box.max), cylinder->GetNumberOfUniqueVertices()));
            return isClose(box.max, halfExtent, 0.05f) && cylinder->GetNumberOfUniqueVertices() == 16
                       ? Step::pass()
                       : Step::fail("the cylinder doesn't stand along y, or hasn't 8 vertices at each end");
        }

        Step triangleShape(Context& ctx)
        {
            if (!hasHavokHeap()) {
                return Step::fail("the thread has no Havok heap");
            }
            const RE::hkVector4f a{ 1.0f, 0.0f, 2.0f };
            const RE::hkVector4f b{ 3.0f, 0.0f, 2.0f };
            const RE::hkVector4f c{ 1.0f, 4.0f, 2.0f };
            const auto triangle = adopt(RE::hknpTriangleShape::CreateTriangleShape(a, b, c, 0.02f));
            ctx.note("triangle", describe(triangle.get()));
            if (const auto error = checkNew(triangle.get(), "hknpTriangleShape", RE::hknpShapeType::Enum::kTriangle); !error.empty()) {
                return Step::fail(error);
            }
            const auto& vertices = triangle->vertices;
            if (!isClose(triangle->convexRadius, 0.02f) || vertices.size() != 4 || !isClose(vertices[0], a) || !isClose(vertices[1], b) || !isClose(vertices[2], c) ||
                !isClose(vertices[3], a) || triangle->GetNumberOfUniqueVertices() != 3) {
                return Step::fail("the vertices aren't the triangle's");
            }
            const auto& front = triangle->planes[0];
            const auto& back = triangle->planes[1];
            ctx.note("planes", std::format("{} {:.3f}, {} {:.3f}", text(front), front.w, text(back), back.w));
            return isClose(front, { 0.0f, 0.0f, 1.0f }) && isClose(front.w, -2.0f) && isClose(back, { 0.0f, 0.0f, -1.0f }) && isClose(back.w, 2.0f)
                       ? Step::pass()
                       : Step::fail("the planes aren't the triangle's two sides");
        }

        // An instance ID is a number or a handle of one, by FO4-CommonLib's version.
        std::int16_t indexOf(const RE::hknpShapeInstanceId id)
        {
            return *reinterpret_cast<const std::int16_t*>(std::addressof(id));
        }

        /**
         * Two spheres as the children of a compound: every count of references on the way, the children back by their ID and
         * by the engine's shape key, the box, and for a dynamic one a moved child.
         */
        template <class Compound>
        Step compoundShape(Context& ctx, const std::string_view name, const RE::hknpShapeType::Enum type)
        {
            constexpr bool IS_DYNAMIC = std::is_same_v<Compound, RE::hknpDynamicCompoundShape>;
            constexpr float RADIUS = 0.25f;
            if (!hasHavokHeap()) {
                return Step::fail("the thread has no Havok heap");
            }
            const RE::hkVector4f doubled{ 2.0f, 2.0f, 2.0f };
            const RE::hkVector4f places[2]{ { 1.0f, 2.0f, 3.0f }, { -4.0f, 0.0f, 0.0f } };
            const RE::hkRefPtr<RE::hknpSphereShape> spheres[2]{ adopt(RE::hknpSphereShape::CreateSphereShape({}, RADIUS)),
                adopt(RE::hknpSphereShape::CreateSphereShape({}, RADIUS)) };
            if (!spheres[0] || !spheres[1]) {
                return Step::fail("no sphere");
            }
            spheres[0]->userData = 0x1111;
            spheres[1]->userData = 0x2222;

            const auto references = [&] {
                return std::format("{} {}", spheres[0]->GetReferenceCount(), spheres[1]->GetReferenceCount());
            };
            std::string counts = references();
            RE::hknpShapeInstance children[2];
            for (int i = 0; i < 2; ++i) {
                alignas(16) const RE::hkTransformf transform = at(places[i]);
                children[i].Reset();
                children[i].SetShape(spheres[i].get());
                children[i].SetTransform(transform);
            }
            children[1].SetScale(doubled);
            counts += ", " + references();

            RE::hknpShapeInstanceId ids[2]{};
            RE::hknpCompoundShapeCinfo cinfo{ children, 2 };
            cinfo.instanceIdsOut = ids;
            auto compound = adopt(Compound::Create(cinfo));
            counts += ", " + references();

            const auto check = [&]() -> std::string {
                if (className(compound.get()) != name || compound->GetType() != type) {
                    return std::format("{} instead of {}", className(compound.get()), name);
                }
                ctx.note("compound",
                    std::format("{} references, {} instances, IDs {} and {}, {} key bits, box {} to {}",
                        compound->GetReferenceCount(),
                        compound->numInstances,
                        indexOf(ids[0]),
                        indexOf(ids[1]),
                        compound->numShapeKeyBits,
                        text(compound->aabb.min),
                        text(compound->aabb.max)));
                if (compound->GetReferenceCount() != 1 || className(compound->boundingVolumeData) != std::string(name) + "Data") {
                    return std::format("not one reference, or its bounding volume is {}", className(compound->boundingVolumeData));
                }
                if ((compound->GetMutationSignals() == &compound->mutationSignals) != IS_DYNAMIC || compound->isMutable != IS_DYNAMIC) {
                    return "isMutable or the signals aren't where they are declared";
                }
                if (indexOf(ids[0]) == indexOf(ids[1])) {
                    return "the two children have one ID";
                }
                for (int i = 0; i < 2; ++i) {
                    const auto* child = compound->GetInstance(ids[i]);
                    if (!child || child->GetShape() != spheres[i].get() || !isClose(child->GetScale(), i == 0 ? RE::hkVector4f{ 1.0f, 1.0f, 1.0f } : doubled)) {
                        return std::format("child {} isn't what it was made of", i);
                    }
                    const auto key = static_cast<std::uint32_t>(indexOf(ids[i])) << (32 - compound->numShapeKeyBits);
                    if (const auto material = RE::bhkUtilFunctions::GetMaterialForShape(compound.get(), key); material != spheres[i]->userData) {
                        return std::format("the material of key {:X} is {:X}", key, material);
                    }
                }
                RE::hkAabb box;
                compound->GetInstanceAabb(ids[0], box);
                ctx.note("first child's box", std::format("{} to {}", text(box.min), text(box.max)));
                // a static compound keeps its children's boxes coarsely, around the true ones
                const auto holds = [](const float low, const float high, const float center) {
                    const float slack = IS_DYNAMIC ? 0.05f : 0.75f;
                    return low < center - RADIUS + 0.05f && low > center - RADIUS - slack && high > center + RADIUS - 0.05f && high < center + RADIUS + slack;
                };
                if (!holds(box.min.x, box.max.x, places[0].x) || !holds(box.min.y, box.max.y, places[0].y) || !holds(box.min.z, box.max.z, places[0].z)) {
                    return "the first child isn't where it was put";
                }
                if (!isClose(compound->aabb.max, { 1.25f, 2.25f, 3.25f }, 0.05f) || compound->aabb.min.x > -4.0f - RADIUS + 0.05f) {
                    return "the compound's box doesn't hold its children";
                }
                if constexpr (IS_DYNAMIC) {
                    alignas(16) const RE::hkTransformf moved = at({ 11.0f, 2.0f, 3.0f });
                    // the compound's own record: it has the child's place in the tree
                    RE::hknpShapeInstance record = *compound->GetInstance(ids[0]);
                    record.SetTransform(moved);
                    compound->UpdateInstances(ids, 1, &record);
                    ctx.note("moved", text(compound->aabb.max));
                    if (!isClose(compound->aabb.max, { 11.25f, 2.25f, 3.25f }, 0.05f)) {
                        return "the box doesn't follow a moved child";
                    }
                }
                return {};
            };
            const auto error = check();

            // the records are ours: the compound gives back its own references, then the records theirs
            compound = nullptr;
            counts += ", " + references();
            children[0].SetShape(nullptr);
            children[1].SetShape(nullptr);
            counts += ", " + references();
            ctx.note("references of the two", counts);
            if (!error.empty()) {
                return Step::fail(error);
            }
            return counts == "1 1, 2 2, 3 3, 2 2, 1 1" ? Step::pass() : Step::fail("the references count wrong");
        }

        Step pencilShape(Context& ctx)
        {
            if (!hasHavokHeap()) {
                return Step::fail("the thread has no Havok heap");
            }
            constexpr float RADIUS = 20.0f;
            const RE::NiPoint3A upper{ 0.0f, 0.0f, 100.0f };
            const RE::NiPoint3A lower{ 0.0f, 0.0f, 20.0f };
            const auto pencil = adopt<RE::hknpConvexPolytopeShape>(RE::bhkCharacterControllerShapeManager::CreatePencilShape(upper, lower, RADIUS, 0.0f, false));
            ctx.note("pencil", describe(pencil.get()));
            if (const auto error = checkNew(pencil.get(), "hknpConvexPolytopeShape", RE::hknpShapeType::Enum::kConvexPolytope); !error.empty()) {
                return Step::fail(error);
            }
            float width = 0.0f;
            float top = -1.0e9f;
            float bottom = 1.0e9f;
            std::vector<RE::hkVector4f> points;
            for (const auto& v : pencil->vertices) {
                if (std::ranges::none_of(points, [&](const auto& other) {
                        return isClose(v, other, 0.0005f);
                    })) {
                    points.push_back(v);
                }
                width = (std::max)(width, std::abs(v.x));
                top = (std::max)(top, v.z);
                bottom = (std::min)(bottom, v.z);
            }
            ctx.note("hull", std::format("{:.3f} wide, {:.3f} to {:.3f}, {} points, {} unique vertices", width, bottom, top, points.size(), pencil->GetNumberOfUniqueVertices()));
            if (pencil->vertices.size() != 20 || points.size() != 18) {
                return Step::fail("not 18 points in 20 places");
            }
            // the tip is a radius below the lower end, the top above the upper one
            return isClose(width, RADIUS * RE::BS_TO_HK_SCALE, 0.05f) && isClose(bottom, 0.0f, 0.1f) && top >= 100.0f * RE::BS_TO_HK_SCALE - 0.05f
                       ? Step::pass()
                       : Step::fail("the hull has another size");
        }

        RE::hknpBSWorld* playerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            return RE::hknpBSWorld::FromBhkWorld(cell ? cell->GetbhkWorld() : nullptr);
        }

        /**
         * The world's libraries by RTTI, a new material against Havok's default, and adding what is there already, which
         * gives its ID and no new entry.
         */
        Step worldLibraries(Context& ctx)
        {
            auto* havok = playerWorld();
            if (!havok) {
                return Step::fail("the cell has no Havok world");
            }
            auto* materials = havok->materialLibrary;
            auto* motions = havok->motionPropertiesLibrary;
            const auto* qualities = havok->qualityLibrary;
            ctx.note("classes", std::format("{}, {}, {}", className(materials), className(motions), className(qualities)));
            if (className(materials) != "hknpMaterialLibrary" || className(motions) != "hknpMotionPropertiesLibrary" || className(qualities) != "hknpBodyQualityLibrary") {
                return Step::fail("a library is of another class");
            }

            const RE::hknpBSWorld::WriteLock lock{ *havok };
            auto& entries = materials->entries.elements;
            const auto& motionEntries = motions->entries.elements;
            ctx.note("entries", std::format("{} materials, {} motion properties", entries.size(), motionEntries.size()));
            if (entries.empty() || motionEntries.size() < 5) {
                return Step::fail("a library is empty");
            }

            RE::hknpMaterial fresh;
            auto& first = entries[0].pod;
            ctx.note("new material",
                std::format("friction {:.3f} {:.3f}, restitution {:.3f}, policies {} {}, flags {:X}",
                    fresh.dynamicFriction.ToFloat(),
                    fresh.staticFriction.ToFloat(),
                    fresh.restitution.ToFloat(),
                    std::to_underlying(fresh.frictionCombinePolicy.get()),
                    std::to_underlying(fresh.restitutionCombinePolicy.get()),
                    fresh.flags));
            ctx.note("first material",
                std::format("friction {:.3f} {:.3f}, restitution {:.3f}, flags {:X}, {}",
                    first.dynamicFriction.ToFloat(),
                    first.staticFriction.ToFloat(),
                    first.restitution.ToFloat(),
                    first.flags,
                    first.name.empty() ? "no name" : first.name.c_str()));
            if (!isClose(fresh.dynamicFriction.ToFloat(), 0.5f) || !isClose(fresh.staticFriction.ToFloat(), 0.5f) ||
                fresh.frictionCombinePolicy.get() != RE::hknpMaterial::CombinePolicy::kMin || fresh.restitutionCombinePolicy.get() != RE::hknpMaterial::CombinePolicy::kMax) {
                return Step::fail("a new material isn't Havok's default");
            }
            fresh.restitution = RE::hkHalf::FromFloat(0.5f);
            fresh.triggerType = RE::hknpMaterial::TriggerType::kBroadPhase;
            fresh.UpdateFlags();
            if (fresh.flags != (static_cast<std::uint32_t>(RE::hknpMaterial::kEnableRestitution) | static_cast<std::uint32_t>(RE::hknpMaterial::kEnableTriggerVolume))) {
                return Step::fail(std::format("UpdateFlags gives {:X}", fresh.flags));
            }

            const auto& dynamic = motionEntries[1].pod;
            ctx.note("dynamic",
                std::format("gravity {:.2f}, time {:.2f}, speeds {:.1f} {:.1f}, damping {:.3f} {:.3f}",
                    dynamic.gravityFactor,
                    dynamic.timeFactor,
                    dynamic.maxLinearSpeed,
                    dynamic.maxAngularSpeed,
                    dynamic.linearDamping,
                    dynamic.angularDamping));
            if (!isClose(dynamic.gravityFactor, 1.0f) || !isClose(dynamic.timeFactor, 1.0f) || !(dynamic.maxLinearSpeed > 1.0f)) {
                return Step::fail("the dynamic motion properties aren't plausible");
            }

            // only with an entry that isn't exclusive, or it would be added
            if (first.isExclusive != 0 || dynamic.isExclusive != 0) {
                ctx.note("added", std::format("not tried: exclusive {} {}", first.isExclusive, dynamic.isExclusive));
                return Step::pass();
            }
            const auto materialCount = entries.size();
            const auto materialFree = materials->entries.firstFree;
            const auto motionFree = motions->entries.firstFree;
            const bool shared = first.isShared;
            const RE::hknpMotionProperties motionCopy = dynamic;
            const auto motionId = motions->AddEntry(motionCopy);
            const RE::hknpMaterial materialCopy{ first };
            const auto materialId = materials->AddEntry(materialCopy);
            first.isShared = shared;
            ctx.note("added", std::format("material {}, motion properties {}", materialId.value, motionId.value));
            return materialId.value == 0 && motionId.value == 1 && entries.size() == materialCount && materials->entries.firstFree == materialFree &&
                           motions->entries.firstFree == motionFree
                       ? Step::pass()
                       : Step::fail("an equal entry isn't found again");
        }

        /**
         * The shapes of the world that can change, each with the bodies that have it, and the player's own two shapes.
         */
        Step mutableShapes(Context& ctx)
        {
            auto* havok = playerWorld();
            if (!havok) {
                return Step::fail("the cell has no Havok world");
            }
            const auto* process = RE::PlayerCharacter::GetSingleton()->currentProcess;
            auto* controller = process && process->middleHigh ? process->middleHigh->charController.get() : nullptr;
            if (!controller) {
                return Step::fail("the player has no character controller");
            }
            const auto kind = std::to_underlying(controller->shapeType.get());
            ctx.note("player", std::format("shape {}, {} and {}", kind, className(controller->shapes[0].get()), className(controller->shapes[1].get())));
            if (kind < 0 || kind >= std::to_underlying(RE::SHAPE_TYPES::kNumTypes) || controller->GetShape() != controller->shapes[kind].get()) {
                return Step::fail("the controller's shape isn't the one of its type");
            }

            const RE::hknpBSWorld::ReadLock lock{ *havok };
            const auto& manager = havok->shapeManager;
            ctx.note("mutable shapes", std::format("{}, {} free records", manager.mutableShapeInfos.size(), manager.freeMutableShapeInfos.size()));
            for (const auto* info : manager.mutableShapeInfos) {
                if (info->shapeManager != &manager) {
                    return Step::fail("a record isn't the manager's");
                }
                if (!info->shape) {
                    continue; // destroyed since the last step
                }
                if (!className(info->shape).starts_with("hknp") || info->bodyIds.empty()) {
                    return Step::fail("a record isn't of a shape and its bodies");
                }
                for (const auto id : info->bodyIds) {
                    if (havok->bodyManager.bodies[static_cast<std::int32_t>(id.value)].shape != info->shape) {
                        return Step::fail(std::format("body {} has another shape", id.value));
                    }
                }
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("S6", "sphere-shape", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "a sphere the engine makes has its class, radius, center and size, its material reads back, and its references count up and down",
        },
        sphereShape);

    REBENCH_PROBE("S6", "convex-box", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "a box by half extents and by its two corners: 8 vertices, 6 faces with their corners in their planes, the engine's own box around it, mass properties "
                           "only when asked for",
        },
        convexBox);

    REBENCH_PROBE("S6", "convex-hull", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "one to four points give a sphere, a capsule, a triangle and a polytope; indexed points a shape without faces; a cylinder stands along y",
        },
        convexHull);

    REBENCH_PROBE("S6", "triangle-shape", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "a triangle has its three corners and the planes of both sides",
        },
        triangleShape);

    REBENCH_PROBE("S6", "static-compound", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "a static compound of two spheres gives them back by ID and by shape key, with their box, and its references go with it",
        },
        [](Context& ctx) -> Step {
            return compoundShape<RE::hknpStaticCompoundShape>(ctx, "hknpStaticCompoundShape", RE::hknpShapeType::Enum::kStaticCompound);
        });

    REBENCH_PROBE("S6", "dynamic-compound", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "the same for a dynamic compound, whose box follows a child that UpdateInstances moves",
        },
        [](Context& ctx) -> Step {
            return compoundShape<RE::hknpDynamicCompoundShape>(ctx, "hknpDynamicCompoundShape", RE::hknpShapeType::Enum::kDynamicCompound);
        });

    REBENCH_PROBE("S6", "pencil-shape", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "CreatePencilShape makes an actor's hull of 18 points, as wide and as high as asked for",
        },
        pencilShape);

    REBENCH_PROBE("S6", "world-libraries", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the world's libraries by RTTI, a new material against Havok's default, and AddEntry of what is there already, which adds nothing",
        },
        worldLibraries);

    REBENCH_PROBE("S6", "mutable-shapes", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the world's shape manager lists shapes with the bodies that have them, and the player's shape is the one its type names",
        },
        mutableShapes);
}
