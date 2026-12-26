// Slice S22: geometry, shader properties and the scene graph. The probes walk the world's and a placed settler's 3D,
// check what they find against each object's RTTI and the layouts, and make shapes, nodes and properties of their own,
// which they never attach to a scene that is drawn. The settler is deleted again. SetBaseColorRecurse runs on a new
// effect property, whose material is the game's shared default effect material: the probe puts its color back.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <numbers>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        // WorkshopNPC, the game's settler: no faction of it fights the player
        constexpr std::uint32_t SETTLER = 0x20593;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::size_t MAX_OBJECTS = 50000;

        /**
         * The game's renderer (g_GraphicsRenderer); S21 binds it as BSGraphics::Renderer::GetSingleton.
         */
        RE::BSGraphics::Renderer* graphicsRenderer()
        {
            static REL::Relocation<RE::BSGraphics::Renderer*> renderer{ REL::RelocationID(1378294, 2704525) };
            return renderer.get();
        }

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "no object";
        }

        /**
         * Calls a_visit on a_root and everything under it, breadth first, at most MAX_OBJECTS objects.
         */
        template <class Visit>
        void walk(RE::NiAVObject* a_root, Visit a_visit)
        {
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; i < queue.size() && i < MAX_OBJECTS; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                a_visit(*object);
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        if (child) {
                            queue.push_back(child.get());
                        }
                    }
                }
            }
        }

        /**
         * What a walk found: objects per class, and the first error.
         */
        struct Census
        {
            std::map<std::string, std::uint32_t> classes;
            RE::BSSubIndexTriShape* subIndex = nullptr;
            RE::BSDynamicTriShape* dynamic = nullptr;
            RE::BSTriShape* triShape = nullptr;
            std::uint32_t materialTextures = 0;
            std::string error;

            void fail(std::string a_error)
            {
                if (error.empty()) {
                    error = std::move(a_error);
                }
            }
        };

        /**
         * A lighting material's texture that the material adds to the base: it must be one GetTextures gives.
         */
        void checkMaterialTexture(Census& census, RE::BSLightingShaderMaterialBase& material, const std::string& name, RE::NiTexture* texture)
        {
            if (!texture) {
                return;
            }
            RE::NiTexture* textures[16]{};
            const auto count = material.GetTextures(textures, 16);
            if (std::find(textures, textures + std::min<std::uint32_t>(count, 16), texture) == textures + std::min<std::uint32_t>(count, 16)) {
                census.fail(name + "'s own texture is not among the textures GetTextures gives");
            }
            ++census.materialTextures;
        }

        /**
         * Checks one object of a walk against its RTTI, and the shapes' and properties' new members.
         */
        void inspect(Census& census, RE::NiAVObject& object)
        {
            const auto name = className(&object);
            ++census.classes[name];
            if (name == "NiSwitchNode" && object.IsSwitchNode() != &object) {
                census.fail("a NiSwitchNode's IsSwitchNode isn't itself");
            }
            if (name == "ShadowSceneNode" && !object.IsNode()) {
                census.fail("a ShadowSceneNode isn't a node");
            }
            auto* geometry = object.IsGeometry();
            if (!geometry) {
                return;
            }
            const auto& data = geometry->GetRuntimeData();
            const auto* renderer = static_cast<const RE::BSGraphics::TriShape*>(data.rendererData);
            if (geometry->GetVertexDesc().desc != (renderer ? renderer->vertexDesc.desc : data.vertexDesc.desc)) {
                census.fail(name + ": GetVertexDesc isn't the renderer data's vertex layout");
            }
            if (name == "BSTriShape" && !census.triShape && renderer) {
                census.triShape = static_cast<RE::BSTriShape*>(geometry);
            }
            if (name == "BSSubIndexTriShape") {
                auto* shape = static_cast<RE::BSSubIndexTriShape*>(geometry);
                const auto& sub = shape->GetSubIndexRuntimeData();
                if (object.IsSubIndexTriShape() != &object || data.type != 8 || shape->GetSegmentData() != sub.segmentData.get() ||
                    shape->GetCustomIndexBuffer() != sub.customIndexBuffer) {
                    census.fail("a BSSubIndexTriShape's segmentData or customIndexBuffer isn't what its virtuals give, or its type isn't 8");
                }
                if (!census.subIndex && renderer) {
                    census.subIndex = shape;
                }
            }
            if (name == "BSDynamicTriShape") {
                auto* shape = static_cast<RE::BSDynamicTriShape*>(geometry);
                if (object.IsDynamicTriShape() != &object) {
                    census.fail("a BSDynamicTriShape's IsDynamicTriShape isn't itself");
                }
                if (shape->GetSegmentData() != shape->GetDynamicRuntimeData().segmentData.get()) {
                    census.fail("a BSDynamicTriShape's segmentData isn't what its virtual gives");
                }
                if (!census.dynamic) {
                    census.dynamic = shape;
                }
            }
            auto* property = data.properties[1].get();
            const auto propertyName = className(property);
            if (propertyName == "BSEffectShaderProperty") {
                const auto materialName = className(static_cast<RE::BSShaderProperty*>(property)->material);
                if (materialName != "BSEffectShaderMaterial") {
                    census.fail("a BSEffectShaderProperty has a " + materialName);
                }
            }
            if (propertyName == "BSLightingShaderProperty") {
                auto* material = static_cast<RE::BSShaderProperty*>(property)->material;
                const auto materialName = className(material);
                ++census.classes[materialName];
                if (materialName == "BSLightingShaderMaterialFace") {
                    checkMaterialTexture(census,
                        *static_cast<RE::BSLightingShaderMaterialBase*>(material),
                        materialName,
                        static_cast<RE::BSLightingShaderMaterialFace*>(material)->faceTexture.get());
                }
                if (materialName == "BSLightingShaderMaterialGlowmap") {
                    checkMaterialTexture(census,
                        *static_cast<RE::BSLightingShaderMaterialBase*>(material),
                        materialName,
                        static_cast<RE::BSLightingShaderMaterialGlowmap*>(material)->glowTexture.get());
                }
                if (materialName == "BSLightingShaderMaterialEnvmap") {
                    auto* envmap = static_cast<RE::BSLightingShaderMaterialEnvmap*>(material);
                    checkMaterialTexture(census, *envmap, materialName, envmap->envTexture.get());
                    checkMaterialTexture(census, *envmap, materialName, envmap->envMaskTexture.get());
                }
            }
        }

        std::string summary(const Census& census)
        {
            std::string text;
            for (const auto& [name, count] : census.classes) {
                if (name.starts_with("BS") || name.starts_with("Ni") || name.starts_with("Shadow")) {
                    text += std::format("{}{} {}", text.empty() ? "" : ", ", name, count);
                }
            }
            return text;
        }

        /**
         * Locks a dynamic shape's data both ways and checks that the lock gives dynamicData and is free again after.
         */
        std::string checkDynamic(Context& ctx, RE::BSDynamicTriShape& shape)
        {
            auto& data = shape.GetDynamicRuntimeData();
            // the lock's count, its second 32 bits (BSSpinLock keeps it private)
            const auto lockCount = [&] {
                return reinterpret_cast<const volatile std::uint32_t*>(&data.lock)[1];
            };
            auto* written = shape.LockDynamicData();
            const bool held = lockCount() > 0;
            shape.UnlockDynamicData();
            const auto* read = shape.LockDynamicDataForRead();
            shape.UnlockDynamicData();
            ctx.note("dynamic shape",
                std::format("{} bytes for {} vertices of {} bytes", data.dynamicDataSize, shape.GetTriShapeRuntimeData().numVertices, shape.GetVertexDesc().GetSize()));
            if (!written || written != data.dynamicData || read != data.dynamicData) {
                return "LockDynamicData or LockDynamicDataForRead didn't give dynamicData";
            }
            if (!held || lockCount() != 0) {
                return "LockDynamicData didn't hold the lock, or UnlockDynamicData didn't free it";
            }
            if (data.dynamicDataSize < shape.GetTriShapeRuntimeData().numVertices * 4u) {
                return "dynamicDataSize is smaller than the shape's vertices";
            }
            return {};
        }

        /**
         * The CPU copy of a shape's data: its indices must all be below its vertex count. Fills a_indices with them.
         */
        std::string checkDataAccess(Context& ctx, RE::BSTriShape& shape, std::vector<std::uint16_t>& a_indices)
        {
            auto* renderer = graphicsRenderer();
            auto* data = static_cast<RE::BSGraphics::TriShape*>(shape.GetRuntimeData().rendererData);
            const auto& counts = shape.GetTriShapeRuntimeData();
            auto* access = data ? renderer->GetDynamicTriShapeStaticDataAccess(data, true) : nullptr;
            if (!access || !access->indexData || access->vertexBuffer != data->vertexBuffer || access->indexBuffer != data->indexBuffer) {
                if (access) {
                    renderer->ReleaseTriShapeDataAccess(access);
                }
                return "GetDynamicTriShapeStaticDataAccess gave no index data, or other buffers than the shape's";
            }
            const auto* indices = static_cast<const std::uint16_t*>(access->indexData);
            a_indices.assign(indices, indices + counts.numTriangles * 3);
            ctx.note("data access", std::format("{} triangles, {} vertices, copies {}", counts.numTriangles, counts.numVertices, access->unk00 ? "made" : "the buffers' own"));
            renderer->ReleaseTriShapeDataAccess(access);
            for (const auto index : a_indices) {
                if (index >= counts.numVertices) {
                    return std::format("index {} is past the shape's {} vertices", index, counts.numVertices);
                }
            }
            auto* only = renderer->GetTriShapeDataAccess(data->indexBuffer, true);
            const bool same = only && only->indexData && std::equal(a_indices.begin(), a_indices.end(), static_cast<const std::uint16_t*>(only->indexData));
            if (only) {
                renderer->ReleaseTriShapeDataAccess(only);
            }
            return same ? std::string{} : "GetTriShapeDataAccess gave other indices";
        }

        // ------------------------------------------------------------------------------------------------- the world

        Step worldScene(Context& ctx)
        {
            auto* state = RE::BSShaderManager::State::GetSingleton();
            auto* scene = state ? state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld) : nullptr;
            if (className(scene) != "ShadowSceneNode") {
                return Step::fail("the world's scene root is a " + className(scene));
            }
            ctx.note("world scene", std::format("lights {}/{}, decals {}", scene->nonShadowLights.size(), scene->shadowLights.size(), scene->decals.size()));
            Census census;
            walk(scene, [&](RE::NiAVObject& object) {
                inspect(census, object);
            });
            walk(RE::PlayerCharacter::GetSingleton()->Get3D(), [&](RE::NiAVObject& object) {
                inspect(census, object);
            });
            ctx.note("classes", summary(census));
            if (!census.error.empty()) {
                return Step::fail(census.error);
            }
            // SetShadowSceneNode: the preview scene's slot gets the world's root for a moment, then its own back
            auto* preview = state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kPreview);
            RE::BSShaderManager::SetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kPreview, scene);
            const bool set = state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kPreview) == scene;
            RE::BSShaderManager::SetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kPreview, preview);
            if (!set || state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kPreview) != preview) {
                return Step::fail("SetShadowSceneNode didn't set State's slot");
            }
            return Step::pass(std::format("{} material textures found by GetTextures", census.materialTextures));
        }

        // ------------------------------------------------------------------------------------------------ a settler

        struct Settler
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
        };

        Step finishSettler(Context& ctx, Settler& settler, Step outcome)
        {
            if (const auto reference = settler.handle ? settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            settler = {};
            return outcome;
        }

        /**
         * A bone of the settler's tree found by name, against the tree's own index of it, and its node.
         */
        std::string checkBones(Context& ctx, RE::NiAVObject& root)
        {
            auto* tree = RE::BSUtilities::GetFlattenedBoneTree(&root);
            if (className(tree) != "BSFlattenedBoneTree") {
                return "the settler has no bone tree";
            }
            const auto& bones = tree->GetBoneTreeRuntimeData();
            if (bones.numTransforms < 2) {
                return "the bone tree has no bones";
            }
            const auto index = bones.numTransforms / 2;
            const RE::BSFixedString name = bones.transforms[index].name;
            RE::BSFlattenedBoneRef ref;
            const bool found = RE::BSFlattenedBoneTree::GetBoneByName(&root, name, ref);
            ctx.note("bone", std::format("{} at {}, found at {} in a {}", name.c_str(), index, ref.boneIndex, className(ref.object.get())));
            // the engine gives the bone's node when it has one, else the tree and the bone's index
            auto* boneNode = bones.transforms[index].refNode;
            const auto treeIndex = tree->GetBoneIndex(name);
            const bool expected = boneNode ? ref.object.get() == boneNode && ref.boneIndex == -1 : ref.object.get() == tree && ref.boneIndex == treeIndex;
            if (!found || !expected) {
                return "GetBoneByName didn't give the bone's node, or the tree and the index GetBoneIndex gives";
            }
            RE::BSFlattenedBoneRef none;
            if (RE::BSFlattenedBoneTree::GetBoneByName(&root, "REBenchNoSuchBone", none) || none.object || none.boneIndex != -1) {
                return "GetBoneByName found a bone that isn't there";
            }
            bool created = false;
            auto* node = tree->GetOrCreateBoneNode(treeIndex, created);
            if (!node || node != tree->GetBoneNode(treeIndex) || node != bones.transforms[index].refNode || (boneNode && created)) {
                return "GetOrCreateBoneNode didn't give the bone's node";
            }
            return {};
        }

        Step settler3d(Context& ctx)
        {
            auto& settler = ctx.state<Settler>();
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                if (!base) {
                    return Step::fail("there is no settler");
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 250.0f;
                position.y += std::cos(player.data.angle.z) * 250.0f;
                settler.handle = f4cf::game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = settler.handle ? settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the settler wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = settler.handle ? settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* root = reference ? reference->Get3D() : nullptr;
            Census census;
            if (root) {
                walk(root, [&](RE::NiAVObject& object) {
                    inspect(census, object);
                });
            }
            if (!census.subIndex || !census.dynamic) {
                if (++settler.waited > PLACING_FRAMES) {
                    return finishSettler(ctx, settler, Step::fail("the settler's 3D has no BSSubIndexTriShape or BSDynamicTriShape: " + summary(census)));
                }
                return Step::next();
            }
            ctx.note("classes", summary(census));
            if (!census.error.empty()) {
                return finishSettler(ctx, settler, Step::fail(census.error));
            }
            std::vector<std::uint16_t> indices;
            for (const auto& error : { checkDynamic(ctx, *census.dynamic), checkDataAccess(ctx, *census.subIndex, indices), checkBones(ctx, *root) }) {
                if (!error.empty()) {
                    return finishSettler(ctx, settler, Step::fail(error));
                }
            }
            return finishSettler(ctx, settler, Step::pass(std::format("{} material textures found by GetTextures", census.materialTextures)));
        }

        // ------------------------------------------------------------------------------------------- made objects

        /**
         * The made nodes and properties, by RTTI and their constructors' defaults.
         */
        std::string checkMade(Context& ctx)
        {
            RE::NiPointer<RE::NiNode> node{ RE::NiNode::Create(2) };
            RE::NiPointer<RE::BSFadeNode> fade{ RE::BSFadeNode::Create() };
            RE::NiPointer<RE::NiAlphaProperty> alpha{ RE::NiAlphaProperty::Create() };
            RE::NiPointer<RE::BSLightingShaderProperty> lighting{ RE::BSLightingShaderProperty::Create() };
            RE::NiPointer<RE::BSEffectShaderProperty> effect{ RE::BSEffectShaderProperty::Create() };
            ctx.note("made",
                std::format("{}, {}, {} (flags {:X}), {}, {}",
                    className(node.get()),
                    className(fade.get()),
                    className(alpha.get()),
                    alpha ? alpha->flags.flags : 0,
                    className(lighting.get()),
                    className(effect.get())));
            if (className(node.get()) != "NiNode" || node->GetRuntimeData().children.capacity() != 2 || className(fade.get()) != "BSFadeNode" ||
                className(alpha.get()) != "NiAlphaProperty" || className(lighting.get()) != "BSLightingShaderProperty" || className(effect.get()) != "BSEffectShaderProperty") {
                return "a Create made another class, or the node hasn't room for 2 children";
            }
            constexpr auto Z_TEST = static_cast<std::uint64_t>(1) << 31;
            constexpr auto Z_WRITE = static_cast<std::uint64_t>(1) << 32;
            const auto flags = effect->flags.underlying();
            if ((flags & Z_TEST) == 0 || (flags & Z_WRITE) == 0 || className(effect->material) != "BSEffectShaderMaterial") {
                return "the effect property's constructor didn't set kZBufferTest, kZBufferWrite and an effect material";
            }
            effect->lastRenderPassState = 0;
            effect->SetFlag(5, true);
            const bool set = (effect->flags.underlying() & (1u << 5)) != 0 && effect->lastRenderPassState == 0x7FFFFFFF;
            effect->SetFlag(5, false);
            if (!set || (effect->flags.underlying() & (1u << 5)) != 0) {
                return "SetFlag didn't set and clear bit 5, or didn't mark the render passes";
            }
            return {};
        }

        /**
         * A clone of a shape of the player's: parent and scene graph flags, the skin, the effect shader's color, a stream.
         */
        std::string checkClone(Context& ctx, RE::BSTriShape& original)
        {
            RE::NiPointer<RE::NiAVObject> clone{ static_cast<RE::NiAVObject*>(original.Clone()) };
            if (!clone || className(clone.get()) != className(&original) || clone->parent || clone->name != original.name) {
                return "Clone() made no copy of the shape's class and name, or one with a parent";
            }
            RE::NiPointer<RE::NiNode> node{ RE::NiNode::Create(1) };
            node->AttachChild(clone.get(), true);
            constexpr auto CHANGED = static_cast<std::uint64_t>(1) << 29;
            node->flags.flags &= ~CHANGED;
            clone->flags.flags &= ~CHANGED;
            clone->SetScenegraphChange();
            const bool marked = (clone->flags.flags & CHANGED) && (node->flags.flags & CHANGED);
            if (clone->parent != node.get() || !marked) {
                return "SetScenegraphChange didn't mark the clone and its parent";
            }
            clone->DetachParent();
            const bool kept = std::any_of(node->GetRuntimeData().children.begin(), node->GetRuntimeData().children.end(), [&](const auto& child) {
                return child.get() == clone.get();
            });
            if (clone->parent || !kept) {
                return "DetachParent didn't clear only the clone's parent (the node keeps it as a child)";
            }
            auto* geometry = clone->IsGeometry();
            geometry->SetSkinInstance(nullptr);
            if (geometry->GetRuntimeData().skinInstance) {
                return "SetSkinInstance(nullptr) left a skin";
            }
            // effect shader color, on the clone's own new property
            RE::NiPointer<RE::BSEffectShaderProperty> effect{ RE::BSEffectShaderProperty::Create() };
            geometry->GetRuntimeData().properties[1] = RE::NiPointer<RE::NiProperty>(effect.get());
            // the shared default effect material's color, put back after the check
            const auto sharedColor = static_cast<RE::BSEffectShaderMaterial*>(effect->material)->baseColor;
            const RE::NiColorA color{ 0.25f, 0.5f, 0.75f, 1.0f };
            RE::BSEffectShaderProperty::SetBaseColorRecurse(clone.get(), color);
            RE::BSEffectShaderProperty::SetBaseColorAlphaRecurse(clone.get(), 0.125f);
            auto* material = static_cast<RE::BSEffectShaderMaterial*>(effect->material);
            ctx.note("effect color", std::format("{} {} {} {}", material->baseColor.r, material->baseColor.g, material->baseColor.b, material->baseColor.a));
            const bool colored =
                f4cf::common::fEqual(material->baseColor.r, color.r) && f4cf::common::fEqual(material->baseColor.b, color.b) && f4cf::common::fEqual(material->baseColor.a, 0.125f);
            material->baseColor = sharedColor;
            if (!colored) {
                return "SetBaseColorRecurse or SetBaseColorAlphaRecurse didn't set the effect material's baseColor";
            }
            // a stream that holds the clone
            const auto before = clone->refCount;
            auto* stream = RE::NiStream::Create();
            if (!stream || className(stream) != "NiStream") {
                return "NiStream::Create made no stream";
            }
            stream->InsertObject(clone.get());
            const auto held = clone->refCount;
            const auto count = *reinterpret_cast<const std::uint32_t*>(reinterpret_cast<const std::byte*>(&stream->topObjects) + 0x18);
            stream->Destroy();
            if (held != before + 1 || count != 1 || clone->refCount != before) {
                return std::format("InsertObject didn't hold the clone in topObjects ({} objects, references {} {} {})", count, before, held, clone->refCount);
            }
            return {};
        }

        /**
         * New renderer data from a shape's buffers, and a BSSubIndexTriShape over it.
         */
        std::string checkNewShape(Context& ctx, RE::BSTriShape& original)
        {
            std::vector<std::uint16_t> indices;
            if (auto error = checkDataAccess(ctx, original, indices); !error.empty()) {
                return error;
            }
            auto* renderer = graphicsRenderer();
            auto* data = static_cast<RE::BSGraphics::TriShape*>(original.GetRuntimeData().rendererData);
            const auto desc = data->vertexDesc.desc;
            const auto& counts = original.GetTriShapeRuntimeData();
            auto* made = renderer->CreateTriShape(data->vertexBuffer, desc, indices.data(), static_cast<std::uint32_t>(indices.size()));
            if (!made || made->vertexBuffer != data->vertexBuffer || made->vertexDesc.desc != desc || made->uiRefCount != 1 || !made->indexBuffer) {
                return "CreateTriShape(vertex buffer, indices) gave other renderer data";
            }
            RE::NiPointer<RE::BSSubIndexTriShape> shape{ RE::BSSubIndexTriShape::Create(made, desc, counts.numVertices, counts.numTriangles, 1) };
            if (className(shape.get()) != "BSSubIndexTriShape") {
                return "BSSubIndexTriShape::Create made a " + className(shape.get());
            }
            const auto& sub = shape->GetSubIndexRuntimeData();
            ctx.note("new shape",
                std::format("type {}, {} triangles, segment data {}",
                    shape->GetRuntimeData().type,
                    shape->GetTriShapeRuntimeData().numTriangles,
                    className(sub.segmentData.get())));
            if (shape->GetRuntimeData().rendererData != made || shape->GetVertexDesc().desc != desc || shape->GetRuntimeData().type != 8 ||
                shape->GetTriShapeRuntimeData().numTriangles != counts.numTriangles || !sub.segmentData || shape->GetSegmentData() != sub.segmentData.get()) {
                return "the new BSSubIndexTriShape hasn't the renderer data, layout, counts and segments it was made with";
            }
            // the other CreateTriShape: a new vertex buffer from the CPU copy of the vertices, the new index buffer
            auto* access = renderer->GetDynamicTriShapeStaticDataAccess(data, true);
            if (!access || !access->vertexData) {
                if (access) {
                    renderer->ReleaseTriShapeDataAccess(access);
                }
                return "GetDynamicTriShapeStaticDataAccess gave no vertex data";
            }
            RE::BSGraphics::VertexDesc layout;
            layout.desc = desc;
            std::uint32_t size = counts.numVertices * layout.GetSize();
            auto* copied = renderer->CreateTriShape(size, access->vertexData, desc, made->indexBuffer);
            renderer->ReleaseTriShapeDataAccess(access);
            RE::NiPointer<RE::BSSubIndexTriShape> second{ copied ? RE::BSSubIndexTriShape::Create(copied, desc, counts.numVertices, counts.numTriangles, 1) : nullptr };
            ctx.note("copied shape", std::format("size {}, vertex buffer {}", size, copied && copied->vertexBuffer ? copied->vertexBuffer->dataSize : 0));
            if (!copied || copied->indexBuffer != made->indexBuffer || !copied->vertexBuffer || copied->vertexBuffer == data->vertexBuffer || copied->vertexDesc.desc != desc ||
                copied->uiRefCount != 1 || !second) {
                return "CreateTriShape(vertices, index buffer) gave other renderer data";
            }
            return {};
        }

        Step madeObjects(Context& ctx)
        {
            if (auto error = checkMade(ctx); !error.empty()) {
                return Step::fail(error);
            }
            Census census;
            walk(RE::PlayerCharacter::GetSingleton()->Get3D(), [&](RE::NiAVObject& object) {
                inspect(census, object);
            });
            if (!census.triShape) {
                auto* state = RE::BSShaderManager::State::GetSingleton();
                walk(state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld), [&](RE::NiAVObject& object) {
                    inspect(census, object);
                });
            }
            if (!census.triShape) {
                return Step::fail("no BSTriShape with renderer data in the player's 3D or the world");
            }
            ctx.note("shape", census.triShape->name.c_str());
            for (const auto& error : { checkClone(ctx, *census.triShape), checkNewShape(ctx, *census.triShape) }) {
                if (!error.empty()) {
                    return Step::fail(error);
                }
            }
            return Step::pass();
        }
    }

    namespace
    {
        /**
         * The bytes of a node's children array and the fields after it (0x20 bytes at 0x120 flat, 0x160 VR), but the
         * storage pointer at 0x08.
         */
        std::array<std::byte, 0x18> childrenFields(RE::NiNode& a_node)
        {
            const auto* fields = reinterpret_cast<const std::byte*>(&a_node.GetRuntimeData());
            std::array<std::byte, 0x18> bytes{};
            std::memcpy(bytes.data(), fields, 8);
            std::memcpy(bytes.data() + 8, fields + 0x10, 0x10);
            return bytes;
        }

        /**
         * A NiNode(a_room) made by FO4-CommonLib's constructor, given a_attach children and destroyed: its array is the
         * engine constructor's (the bytes of NiNode::Create's), the engine grows it or frees it, and each child is
         * released once.
         */
        std::string nodeWithRoom(Context& ctx, std::uint32_t a_room, std::uint32_t a_attach)
        {
            RE::NiPointer<RE::NiNode> engine{ RE::NiNode::Create(a_room) };
            RE::NiPointer<RE::NiNode> node{ new RE::NiNode(a_room) };
            auto& children = node->GetRuntimeData().children;
            const auto* storage = children.data();
            const auto count = storage ? *reinterpret_cast<const std::uint64_t*>(reinterpret_cast<const std::byte*>(storage) - 8) & 0xFFFFFFFF : 0;
            if (!engine || childrenFields(*node) != childrenFields(*engine) || children.capacity() != a_room || !storage || count != a_room ||
                std::any_of(children.begin(), children.end(), [](const auto& child) {
                    return child.get() != nullptr;
                })) {
                return std::format("NiNode({}) isn't laid out as the engine's constructor lays it out (count before the storage {})", a_room, count);
            }
            std::vector<RE::NiPointer<RE::NiNode>> kids;
            for (std::uint32_t i = 0; i < a_attach; ++i) {
                auto& kid = kids.emplace_back(new RE::NiNode(0));
                node->AttachChild(kid.get(), true);
            }
            const auto attached = std::ranges::count_if(kids, [&](const auto& kid) {
                return kid->parent == node.get() && kid->refCount == 2;
            });
            ctx.note(std::format("NiNode({}) with {}", a_room, a_attach),
                std::format("capacity {}, size {}, {}", children.capacity(), children.size(), children.data() == storage ? "same storage" : "grown"));
            if (attached != a_attach || children.size() != a_attach || children.capacity() < a_attach || (a_attach > a_room) == (children.data() == storage)) {
                return std::format("NiNode({}): {} of {} children attached, size {}, capacity {}", a_room, attached, a_attach, children.size(), children.capacity());
            }
            node.reset();
            if (std::ranges::any_of(kids, [](const auto& kid) {
                    return kid->refCount != 1 || kid->parent != nullptr;
                })) {
                return std::format("NiNode({})'s destructor didn't release each child once", a_room);
            }
            return {};
        }
    }

    // NiNode(n) with room for children: the array FO4-CommonLib builds is the engine's (layout, heap, element count),
    // so AttachChild grows it and the destructor frees it.
    REBENCH_PROBE("S22", "node-children", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "new NiNode(4) and NiNode(2): the children array as NiNode::Create makes it, AttachChild within and beyond the room, then destroyed",
        },
        [](Context& ctx) -> Step {
            for (const auto& [room, attach] : { std::pair{ 4u, 3u }, std::pair{ 2u, 5u } }) {
                if (auto error = nodeWithRoom(ctx, room, attach); !error.empty()) {
                    return Step::fail(error);
                }
            }
            return Step::pass("NiNode(n)'s array is the engine's: it held 3 of 4 and grew from 2 to 5, and each destructor released its children");
        });

    // The world's scene root and everything under it, and the player's 3D: each object's class against the casts,
    // GetVertexDesc, the segment data of sub-index shapes, lighting materials' textures; SetShadowSceneNode on the
    // preview slot, put back at once.
    REBENCH_PROBE("S22", "world-scene", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the world's ShadowSceneNode by RTTI, every shape and property under it checked against its class, SetShadowSceneNode",
        },
        [](Context& ctx) -> Step {
            return worldScene(ctx);
        });

    // A settler placed in front of the player: its body (BSSubIndexTriShape) and head (BSDynamicTriShape), the dynamic
    // data's lock, the CPU copy of the body's indices, and a bone found by name. The settler is deleted after.
    REBENCH_PROBE("S22", "settler-3d", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 60,
            .description = "a settler's sub-index body and dynamic head, LockDynamicData, GetDynamicTriShapeStaticDataAccess, GetBoneByName",
        },
        [](Context& ctx) -> Step {
            return settler3d(ctx);
        });

    // Nodes, properties, a stream and shapes the probe makes, and a clone of a shape of the player's; none of them is
    // attached to a scene that is drawn.
    REBENCH_PROBE("S22", "made-objects", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "Create of NiNode, BSFadeNode, NiAlphaProperty and the shader properties; SetFlag; Clone; SetScenegraphChange; effect colors; NiStream; CreateTriShape "
                           "and BSSubIndexTriShape::Create",
        },
        [](Context& ctx) -> Step {
            return madeObjects(ctx);
        });
}
