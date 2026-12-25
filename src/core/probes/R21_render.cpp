// Round 21, render: scene, light, texture, skin and actor-body functions, each checked through another binding, a field
// or the engine's own calls. What a probe changes it puts back in the same step or before it ends.

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r21_render
{
    namespace
    {
        using d_common::className;
        using RE::BSVisit::BSVisitControl;

        constexpr std::uint32_t WHOLE = RE::BSGeometrySegmentData::kWholeSegment;

        bool isNear(const float a_left, const float a_right, const float a_tolerance = 0.001f)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        bool isNear(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right, const float a_tolerance = 0.001f)
        {
            return isNear(a_left.x, a_right.x, a_tolerance) && isNear(a_left.y, a_right.y, a_tolerance) && isNear(a_left.z, a_right.z, a_tolerance);
        }

        std::string text(const RE::NiPoint3& a_point)
        {
            return std::format("({:.3f}, {:.3f}, {:.3f})", a_point.x, a_point.y, a_point.z);
        }

        RE::ShadowSceneNode* worldScene()
        {
            return RE::BSShaderManager::State::GetSingleton()->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld);
        }

        /**
         * The geometries under the player's third-person 3D.
         */
        std::vector<RE::BSGeometry*> playerGeometries()
        {
            std::vector<RE::BSGeometry*> found;
            if (auto* root = RE::PlayerCharacter::GetSingleton()->Get3D(false)) {
                RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geometry) {
                    found.push_back(a_geometry);
                    return BSVisitControl::kContinue;
                });
            }
            return found;
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-precull

        Step preculled(Context& ctx)
        {
            using Objects = RE::BSPreCulledObjects;
            const bool wanted = Objects::QWantEnabled();
            const bool wasDisabled = Objects::QTempDisabled();
            const auto* setting = RE::GetINISetting("bUsePreCulledObjects:Display");
            if (!setting) {
                return Step::fail("no bUsePreCulledObjects:Display setting");
            }
            const bool set = setting->GetBinary();
            const bool before = Objects::QEnabled();
            Objects::SetTempDisabled(!wasDisabled, false);
            const bool flippedDisabled = Objects::QTempDisabled();
            const bool flipped = Objects::QEnabled();
            Objects::SetTempDisabled(wasDisabled, false);
            const bool back = Objects::QTempDisabled() == wasDisabled && Objects::QEnabled() == before;
            ctx.note("wanted / setting / switched off -> in use", std::format("{} / {} / {} -> {}", wanted, set, wasDisabled, before));
            ctx.note("with the switch flipped", std::format("{} -> {}", flippedDisabled, flipped));
            if (flippedDisabled == wasDisabled || !back) {
                return Step::fail("QTempDisabled doesn't follow SetTempDisabled");
            }
            if (before != (wanted && set && !wasDisabled) || flipped != (wanted && set && wasDisabled)) {
                return Step::fail("QEnabled isn't: wanted, set in the INI and not switched off");
            }
            return Step::pass("QEnabled is QWantEnabled with the INI setting on and the temporary switch off");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-skin

        Step skin(Context& ctx)
        {
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D(false);
            auto* tree = RE::BSFlattenedBoneTree::Find(root, 4);
            ctx.note("bone tree", className(tree));
            if (!tree || className(tree) != "BSFlattenedBoneTree") {
                return Step::fail("BSFlattenedBoneTree::Find gave no bone tree under the player's 3D");
            }
            if (RE::BSFlattenedBoneTree::Find(tree, 0) != tree) {
                return Step::fail("BSFlattenedBoneTree::Find of the tree itself isn't the tree");
            }
            std::uint32_t skins = 0;
            std::uint32_t bones = 0;
            std::uint32_t named = 0;
            std::uint32_t entries = 0;
            for (auto* geometry : playerGeometries()) {
                auto* instance = geometry->GetRuntimeData().skinInstance.get();
                if (!instance) {
                    continue;
                }
                const auto& nodes = instance->GetBones();
                const auto& worlds = instance->GetBoneWorldTransforms();
                const auto dataSize = instance->boneData ? static_cast<std::uint32_t>(instance->boneData->transforms.size()) : nodes.size();
                if (nodes.size() != worlds.size() || nodes.size() != dataSize || nodes.size() > nodes.capacity()) {
                    return Step::fail(std::format("{}: {} bones, {} world transforms, {} skin-to-bone transforms", geometry->name.c_str(), nodes.size(), worlds.size(), dataSize));
                }
                ++skins;
                for (std::uint32_t i = 0; instance->boneData && i < dataSize; ++i) {
                    // a bound and a transform: the rotation's rows are of length 1 and the scale is a scale
                    const auto& data = instance->boneData->transforms[i];
                    const auto& matrix = data.skinToBone;
                    bool isRotation = matrix.scale > 0.01f && matrix.scale < 100.0f && data.bound.fRadius >= 0.0f && data.bound.fRadius < 1000.0f;
                    for (std::size_t row = 0; row < 3; ++row) {
                        const auto& line = matrix.rotate.entry[row];
                        isRotation = isRotation && std::abs(line.x * line.x + line.y * line.y + line.z * line.z - 1.0f) < 0.02f;
                    }
                    if (!isRotation) {
                        return Step::fail(std::format("{}: skin-to-bone entry {} is no bound and transform", geometry->name.c_str(), i));
                    }
                    ++entries;
                }
                for (std::uint32_t i = 0; i < nodes.size(); ++i) {
                    RE::BSFlattenedBoneRef bone;
                    if (!instance->GetFlattenedBoneReference(i, bone)) {
                        continue;
                    }
                    ++bones;
                    if (nodes[i] && bone.boneIndex == -1 && bone.object.get() != nodes[i]) {
                        return Step::fail(std::format("{}: GetFlattenedBoneReference({}) isn't the bone's node", geometry->name.c_str(), i));
                    }
                    if (!nodes[i]) {
                        continue;
                    }
                    const auto index = RE::BSDismember::FindSkinnedBoneIndex(instance, nodes[i]->name);
                    if (index < 0 || static_cast<std::uint32_t>(index) >= nodes.size() || !nodes[index] || nodes[index]->name != nodes[i]->name) {
                        return Step::fail(std::format("{}: FindSkinnedBoneIndex({}) is {}", geometry->name.c_str(), nodes[i]->name.c_str(), index));
                    }
                    ++named;
                }
                if (RE::BSDismember::FindSkinnedBoneIndex(instance, RE::BSFixedString("REBenchNoSuchBone")) != -1) {
                    return Step::fail("FindSkinnedBoneIndex finds a bone that isn't there");
                }
            }
            ctx.note("skins / bones found / looked up by name / skin-to-bone entries", std::format("{} / {} / {} / {}", skins, bones, named, entries));
            if (!skins) {
                return Step::skip("the player's 3D has no skinned geometry now");
            }
            return bones ? Step::pass("the skins' bone arrays, their transforms and their skin-to-bone data have one size; the bones are found")
                         : Step::fail("GetFlattenedBoneReference found no bone at all");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-skin-change

        Step skinChange(Context& ctx)
        {
            for (auto* geometry : playerGeometries()) {
                auto* instance = geometry->GetRuntimeData().skinInstance.get();
                if (!instance || instance->GetBones().empty()) {
                    continue;
                }
                const auto count = instance->GetBones().size();
                const auto* current = static_cast<const RE::NiPoint3A*>(instance->boneWorldTransformBuffer);
                const std::vector<RE::NiPoint3A> kept = current ? std::vector<RE::NiPoint3A>(current, current + count) : std::vector<RE::NiPoint3A>();
                RE::NiPoint3A unit;
                unit.x = unit.y = unit.z = 1.0f;
                const std::vector<RE::NiPoint3A> ones(count, unit);
                instance->SetScales(ones.data(), count);
                const auto* written = static_cast<const RE::NiPoint3A*>(instance->boneWorldTransformBuffer);
                const bool stored = written && written != ones.data() && isNear(written[count - 1].x, 1.0f) && isNear(written[count - 1].z, 1.0f);
                instance->SetScales(kept.empty() ? nullptr : kept.data(), count);
                const bool back = (instance->boneWorldTransformBuffer != nullptr) == !kept.empty();
                instance->MakeBonesReal();
                std::uint32_t missing = 0;
                for (const auto* bone : instance->GetBones()) {
                    missing += bone ? 0 : 1;
                }
                ctx.note("skin",
                    std::format("{}: {} bones, scales before: {}, bones without a node after MakeBonesReal: {}", geometry->name.c_str(), count, !kept.empty(), missing));
                if (!stored || !back) {
                    return Step::fail("SetScales doesn't store a scale for each bone at +50, or null doesn't free them");
                }
                return missing ? Step::fail("MakeBonesReal left bones without a node") : Step::pass("SetScales writes +50, MakeBonesReal gives every bone a node");
            }
            return Step::skip("the player's 3D has no skinned geometry now");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-segments

        Step segments(Context& ctx)
        {
            RE::BSGeometrySegmentData* data = nullptr;
            for (auto* geometry : playerGeometries()) {
                if (auto* own = geometry->GetSegmentData(); own && own->numSegments && own->totalSegments > own->numSegments) {
                    ctx.note("shape", geometry->name.c_str());
                    data = own;
                    break;
                }
            }
            if (!data) {
                return Step::skip("no shape of the player's has subsegments now");
            }
            // the table: each segment, then its subsegments
            std::uint32_t at = 0;
            std::uint32_t primitives = 0;
            std::uint32_t target = 0;
            for (std::uint32_t segment = 0; segment < data->numSegments; ++segment) {
                const auto& own = data->segments[at];
                if (segment && segment == data->segmentAsZero) {
                    at += 1 + own.numSubSegments;
                    continue;
                }
                if (own.parent != 0xFFFFFFFF || data->GetSubSegmentCount(segment) != own.numSubSegments) {
                    return Step::fail(std::format("segment {}: GetSubSegmentCount {}, the table {}", segment, data->GetSubSegmentCount(segment), own.numSubSegments));
                }
                if (data->GetSegmentEmpty(segment, WHOLE) != (own.numPrimitives == 0) || data->GetSegmentEnabled(segment, WHOLE) != (own.disableCount == 0)) {
                    return Step::fail(std::format("segment {}: GetSegmentEmpty or GetSegmentEnabled isn't what the table says", segment));
                }
                for (std::uint32_t sub = 0; sub < own.numSubSegments; ++sub) {
                    ctx.note(std::format("body part of {}/{}", segment, sub), std::format("{:#x}", data->GetUserIndex(segment, sub)));
                }
                target = own.numPrimitives ? segment : target;
                primitives += own.numPrimitives;
                at += 1 + own.numSubSegments;
            }
            ctx.note("segments / with subsegments / primitives / total",
                std::format("{} / {} / {} / {}", data->numSegments, data->totalSegments, primitives, data->totalPrimitives));
            if (at != data->totalSegments) {
                return Step::fail(std::format("the table has {} entries, totalSegments says {}", at, data->totalSegments));
            }

            std::vector<std::uint8_t> counts;
            for (std::uint32_t i = 0; i < data->totalSegments; ++i) {
                counts.push_back(data->segments[i].disableCount);
            }
            data->EnableAllSegments();
            const bool allOn = data->GetSegmentEnabled(target, WHOLE);
            data->DisableSegment(target, WHOLE, false);
            const bool off = !data->GetSegmentEnabled(target, WHOLE);
            const bool dirty = data->dirty;
            data->UpdateDrawData();
            const bool clean = !data->dirty;
            data->EnableSegment(target, WHOLE, false);
            const bool on = data->GetSegmentEnabled(target, WHOLE);
            data->SetSegmentDisableCount(target, WHOLE, 3);
            const bool counted = !data->GetSegmentEnabled(target, WHOLE);
            for (std::uint32_t i = 0; i < data->totalSegments; ++i) {
                data->segments[i].disableCount = counts[i];
            }
            data->dirty = true;
            data->UpdateDrawData();
            ctx.note("segment changed: all on / off / dirty / clean / on / count 3 hides", std::format("{} {} {} {} {} {} {}", target, allOn, off, dirty, clean, on, counted));
            if (!allOn || !off || !dirty || !clean || !on || !counted) {
                return Step::fail("a segment doesn't follow its enable and disable calls");
            }
            return Step::pass("the getters read the segment table, and the setters hide and show a segment");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-lights

        struct Light
        {
            RE::NiPointer<RE::BSLight> own;
            // held for as long as the scene is to keep the light
            RE::NiPointer<RE::NiLight> copy;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
        };

        bool hasLight(const RE::BSTArray<RE::NiPointer<RE::BSLight>>& a_lights, const RE::BSLight* a_light)
        {
            return std::ranges::any_of(a_lights, [&](const auto& a_entry) {
                return a_entry.get() == a_light;
            });
        }

        bool isTaken(const RE::ShadowSceneNode& a_scene, const RE::BSLight* a_light)
        {
            return hasLight(a_scene.nonShadowLights, a_light) || hasLight(a_scene.shadowLights, a_light) || hasLight(a_scene.specialLights, a_light);
        }

        /**
         * A scene light around a copy of one of the scene's own: queued, taken into the scene while it is culled, asked for
         * its share at the player, and removed again.
         */
        Step lights(Context& ctx)
        {
            constexpr std::uint32_t WAIT = 120;
            auto& state = ctx.state<Light>();
            auto* scene = worldScene();
            if (!scene) {
                return Step::fail("no world scene node");
            }
            if (state.phase == 0) {
                RE::NiPointer<RE::NiLight> light;
                for (const auto& entry : scene->nonShadowLights) {
                    if (entry && entry->light && entry->light->radius.x > 0.0f) {
                        light = entry->light;
                        break;
                    }
                }
                if (!light) {
                    return Step::skip("the scene has no light without shadows");
                }
                // a copy, as the scene keeps one light around a NiLight
                state.copy.reset(static_cast<RE::NiLight*>(light->Clone()));
                if (!state.copy || className(state.copy.get()) != className(light.get())) {
                    return Step::fail("the light wasn't cloned");
                }
                state.copy->world = light->world;
                light = state.copy;
                state.own.reset(scene->AddLight(light.get(), false));
                if (!state.own || className(state.own.get()) != "BSLight" || state.own->light != light) {
                    return Step::fail("AddLight gave no BSLight around the light");
                }
                if (!hasLight(scene->queuedLightAdditions, state.own.get())) {
                    return Step::fail("AddLight didn't queue its light");
                }

                RE::NiBound bound;
                bound.center = light->world.translate + RE::NiPoint3{ 300.0f, 0.0f, 0.0f };
                bound.fRadius = 100.0f;
                const float share = state.own->CalculateLuminanceToBound(&bound);
                ctx.note("share of the radius to a bound 200 units off", std::format("{} (radius {})", share, light->radius.x));
                if (!isNear(share, 200.0f / light->radius.x, 0.01f)) {
                    scene->RemoveLight(state.own);
                    return Step::fail("CalculateLuminanceToBound isn't (distance - bound radius) / light radius");
                }
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            if (state.phase == 1) {
                if (hasLight(scene->queuedLightAdditions, state.own.get()) && ctx.frame() - state.since < WAIT) {
                    return Step::next();
                }
                const bool taken = isTaken(*scene, state.own.get());
                const auto point = state.own->light->world.translate + RE::NiPoint3{ state.own->light->radius.x * 0.1f, 0.0f, 0.0f };
                std::uint32_t count = 0;
                float ambient = -1.0f;
                float sun = -1.0f;
                const float all = scene->GetLuminanceAtPoint(point, count, ambient, sun, nullptr, nullptr);
                std::uint32_t lessCount = 0;
                const float less = scene->GetLuminanceAtPoint(point, lessCount, ambient, sun, state.own->light.get(), nullptr);
                ctx.note("taken into the scene", std::format("{}", taken));
                ctx.note("luminance / lights: all, without that light", std::format("{} / {}, {} / {}; ambient {}, sun {}", all, count, less, lessCount, ambient, sun));
                scene->RemoveLight(state.own);
                if (!taken) {
                    return Step::fail("the queued light never came into the scene");
                }
                if (!std::isfinite(all) || ambient < 0.0f || sun < 0.0f || less > all || lessCount > count) {
                    return Step::fail("GetLuminanceAtPoint's answers don't hold together");
                }
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            }
            if (isTaken(*scene, state.own.get())) {
                return ctx.frame() - state.since < WAIT ? Step::next() : Step::fail("RemoveLight left the light in the scene");
            }
            return Step::pass("AddLight queues a light, the scene takes it in, RemoveLight takes it out");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-tint

        Step tint(Context& ctx)
        {
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D(false);
            std::vector<std::pair<RE::BSLightingShaderMaterialSkinTint*, RE::NiColorA>> found;
            for (auto* geometry : playerGeometries()) {
                for (const auto& property : geometry->GetRuntimeData().properties) {
                    if (className(property.get()) != "BSLightingShaderProperty") {
                        continue;
                    }
                    auto* material = static_cast<RE::BSLightingShaderProperty*>(property.get())->material;
                    if (className(material) == "BSLightingShaderMaterialSkinTint") {
                        auto* own = static_cast<RE::BSLightingShaderMaterialSkinTint*>(material);
                        found.emplace_back(own, own->tintColor);
                    }
                }
            }
            ctx.note("skin-tinted materials", std::to_string(found.size()));
            if (found.empty()) {
                return Step::skip("nothing of the player's 3D is skin-tinted now");
            }
            for (const auto& [material, color] : found) {
                if (color.r < 0.0f || color.r > 4.0f || color.g < 0.0f || color.g > 4.0f || color.b < 0.0f || color.b > 4.0f) {
                    return Step::fail(std::format("tintColor is {} {} {} {}", color.r, color.g, color.b, color.a));
                }
            }
            // SetEmittanceRecurse writes the colour each shader with the external emittance flag points at
            using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
            std::vector<std::pair<RE::NiColor*, RE::NiColor>> glows;
            std::vector<RE::BSLightingShaderProperty*> marked;
            for (auto* geometry : playerGeometries()) {
                for (const auto& property : geometry->GetRuntimeData().properties) {
                    if (className(property.get()) == "BSLightingShaderProperty") {
                        auto* lit = static_cast<RE::BSLightingShaderProperty*>(property.get());
                        if (auto* glow = lit->emitColor) {
                            glows.emplace_back(glow, *glow);
                            if (lit->flags.none(Flag::kExternalEmittance)) {
                                lit->flags.set(Flag::kExternalEmittance);
                                marked.push_back(lit);
                            }
                        }
                    }
                }
            }
            RE::BSShaderManager::SetEmittanceRecurse(root, RE::NiColor{ 0.25f, 0.5f, 0.75f });
            for (auto* property : marked) {
                property->flags.reset(Flag::kExternalEmittance);
            }
            std::uint32_t lit = 0;
            for (const auto& [glow, was] : glows) {
                lit += isNear(glow->r, 0.25f) && isNear(glow->g, 0.5f) && isNear(glow->b, 0.75f) ? 1 : 0;
                *glow = was;
            }
            ctx.note("emissive colours / written", std::format("{} / {}", glows.size(), lit));
            if (!glows.empty() && !lit) {
                return Step::fail("SetEmittanceRecurse didn't write any shader's emissive colour");
            }

            // the player's own blended tone over a colour no skin has
            for (const auto& [material, was] : found) {
                material->tintColor = RE::NiColorA{ 9.0f, 9.0f, 9.0f, 9.0f };
            }
            RE::BSFaceGenUtils::ApplyBlendedSkinTintToObject(root);
            std::uint32_t blended = 0;
            for (const auto& [material, was] : found) {
                auto& now = material->tintColor;
                blended += now.r >= 0.0f && now.r <= 4.0f && now.g >= 0.0f && now.g <= 4.0f && now.b >= 0.0f && now.b <= 4.0f ? 1 : 0;
                now = was;
            }
            ctx.note("materials ApplyBlendedSkinTintToObject wrote", std::to_string(blended));

            RE::NiColorA color{ 0.25f, 0.5f, 0.75f, 1.0f };
            RE::BSFaceGenUtils::UpdateBodyTintColorsOnScene(root, color);
            std::uint32_t changed = 0;
            for (const auto& [material, was] : found) {
                changed += isNear(material->tintColor.r, 0.25f) && isNear(material->tintColor.g, 0.5f) && isNear(material->tintColor.b, 0.75f) ? 1 : 0;
                material->tintColor = was;
            }
            ctx.note("tintColor took the colour", std::to_string(changed));
            if (!blended) {
                return Step::fail("ApplyBlendedSkinTintToObject didn't write any material's colour");
            }
            return changed ? Step::pass("UpdateBodyTintColorsOnScene writes BSLightingShaderMaterialSkinTint::tintColor")
                           : Step::fail("UpdateBodyTintColorsOnScene didn't write any tintColor");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-texture

        struct Texture
        {
            RE::BSTextureDB::Handle handle{};
            RE::NiPointer<RE::NiTexture> demanded;
        };

        constexpr const char* TEXTURE = "Data\\Textures\\Effects\\Gobos\\FlashlightGobo01.DDS";

        Step texture(Context& ctx)
        {
            auto& [handle, demanded] = ctx.state<Texture>();
            if (!demanded) {
                const auto result = RE::BSTextureDB::Demand(TEXTURE, demanded, true, false, 0, false, false, false);
                RE::NiPointer<RE::NiTexture> same;
                RE::BSShaderManager::GetTexture(TEXTURE, true, same, false, false, false);
                ctx.note("Demand / its texture / GetTexture's",
                    std::format("{} / {} / {}", std::to_underlying(result), className(demanded.get()), same == demanded ? "the same" : "another"));
                if (!demanded || className(demanded.get()) != "NiTexture" || same != demanded) {
                    return Step::fail("Demand didn't give the texture GetTexture gives");
                }
                const auto asked = RE::BSTextureDB::Request(TEXTURE, handle, true, false, 0, 0, false, false, false);
                ctx.note("Request", std::to_string(std::to_underlying(asked)));
            }
            RE::NiPointer<RE::NiTexture> requested;
            RE::BSTextureDB::GetTextureFromHandle(requested, handle);
            if (!requested && ctx.frame() < 120) {
                return Step::next();
            }
            const bool same = requested == demanded;
            demanded.reset();
            return same ? Step::pass("Demand, GetTexture and a finished Request give one texture") : Step::fail("the requested texture isn't the demanded one");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-camera

        Step camera(Context& ctx)
        {
            RE::NiPointer<RE::NiCamera> own{ RE::NiCamera::Create() };
            if (!own) {
                return Step::fail("no camera made");
            }
            own->local.MakeIdentity();
            own->world.MakeIdentity();
            const RE::NiPoint3 up{ 0.0f, 0.0f, 1.0f };
            if (!own->LookAtWorldPoint({ 0.0f, 100.0f, 0.0f }, up)) {
                return Step::fail("LookAtWorldPoint refused a point 100 units off");
            }
            const auto& turned = own->local.rotate;
            const RE::NiPoint3 row{ turned.entry[0][0], turned.entry[0][1], turned.entry[0][2] };
            const RE::NiPoint3 column{ turned.entry[0][0], turned.entry[1][0], turned.entry[2][0] };
            ctx.note("the camera's X axis after looking along +Y: row / column", text(row) + " / " + text(column));
            const RE::NiPoint3 ahead{ 0.0f, 1.0f, 0.0f };
            if (!isNear(row, ahead) && !isNear(column, ahead)) {
                return Step::fail("LookAtWorldPoint didn't turn the camera to the point");
            }
            if (own->LookAtWorldPoint({ 0.0f, 0.0f, 0.0f }, up)) {
                return Step::fail("LookAtWorldPoint accepts the point the camera stands on");
            }

            auto* world = RE::Main::WorldRootCamera();
            if (!world) {
                return Step::fail("no world camera");
            }
            RE::NiPoint3 origin;
            RE::NiPoint3 direction;
            RE::NiPoint3 wantedOrigin;
            RE::NiPoint3 wanted;
            const bool inside = world->WindowPointToRay(500, 500, origin, direction, 1000.0f, 1000.0f);
            const auto& frustum = world->GetViewFrustum();
            world->ViewPointToRay((frustum.left + frustum.right) * 0.5f, (frustum.top + frustum.bottom) * 0.5f, wantedOrigin, wanted);
            const bool outside = world->WindowPointToRay(5000, 5000, origin, wantedOrigin, 1000.0f, 1000.0f);
            ctx.note("the middle pixel's ray / the view's middle", text(direction) + " / " + text(wanted));
            if (!inside || outside) {
                return Step::fail("WindowPointToRay doesn't tell a pixel inside from one outside");
            }
            return isNear(direction, wanted, 0.01f) ? Step::pass("LookAtWorldPoint turns the camera, WindowPointToRay is ViewPointToRay of the pixel")
                                                    : Step::fail("WindowPointToRay's middle isn't the view's");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-npc

        Step npc(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* base = player->GetNPC();
            if (!base) {
                return Step::fail("the player has no NPC record");
            }
            // sliders of the player's record, one no race has, put back at once
            constexpr std::uint32_t SLIDER = 0x7E51B2C1;
            base->SetMorphSliderValue(SLIDER, 0.375f);
            float slider = -1.0f;
            if (base->morphSliderValues) {
                if (const auto found = base->morphSliderValues->find(SLIDER); found != base->morphSliderValues->end()) {
                    slider = found->second;
                }
            }
            base->SetMorphSliderValue(SLIDER, 0.0f);
            const bool gone = !base->morphSliderValues || base->morphSliderValues->find(SLIDER) == base->morphSliderValues->end();
            ctx.note("morph slider set / removed by 0", std::format("{} / {}", slider, gone));
            if (!isNear(slider, 0.375f)) {
                return Step::fail("SetMorphSliderValue doesn't write morphSliderValues");
            }

            // the first body morph region, read back from the record's array and put back
            const auto region = static_cast<RE::BGSCharacterMorph::BODY_MORPH_REGION>(0);
            const float regionWas = base->morphRegionSliderValues && !base->morphRegionSliderValues->empty() ? (*base->morphRegionSliderValues)[0] : 0.0f;
            base->SetBodyMorphRegionValue(region, 0.375f);
            const float regionSet = base->morphRegionSliderValues && !base->morphRegionSliderValues->empty() ? (*base->morphRegionSliderValues)[0] : -1.0f;
            base->SetBodyMorphRegionValue(region, regionWas);
            ctx.note("body morph region 0 before / set", std::format("{} / {}", regionWas, regionSet));
            if (!isNear(regionSet, 0.375f)) {
                return Step::fail("SetBodyMorphRegionValue doesn't write morphRegionSliderValues");
            }

            const auto* textures = base->GetBodyTextureSet();
            const float light = player->CalculateNormalizedLightLevel();
            const auto* partner = RE::ActorUtils::GetSynchronizedAnimationPartner(*player);
            auto* biped = player->GetBiped(false).get();
            const auto* shield = biped ? biped->GetShieldObject() : nullptr;
            ctx.note("body texture set / light / partner / shield",
                std::format("{} / {} / {} / {}", className(textures), light, className(partner), shield ? className(shield->parent.object) : "none"));
            ctx.note("head from precalculated files", std::format("{}", RE::BSFaceGenManager::CheckNPCUsesPreCalcFace(base)));
            if (textures && className(textures) != "BGSTextureSet") {
                return Step::fail("GetBodyTextureSet isn't a texture set");
            }
            if (!std::isfinite(light) || light < 0.0f) {
                return Step::fail("CalculateNormalizedLightLevel isn't a light level");
            }
            if (partner && className(partner) != "Actor" && className(partner) != "PlayerCharacter") {
                return Step::fail("GetSynchronizedAnimationPartner isn't an actor");
            }
            if (RE::BSFaceGenManager::CheckNPCUsesPreCalcFace(base)) {
                return Step::fail("the player's head would come from precalculated files");
            }

            std::uint32_t models = 0;
            for (auto* addon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectARMA>()) {
                const char* model = addon ? addon->GetBipedModel(RE::SEX::kMale) : nullptr;
                const char* wanted = addon ? addon->bipedModel[0].GetModel() : nullptr;
                if (!wanted || !*wanted) {
                    continue;
                }
                if (!model || std::string_view(model) != wanted) {
                    return Step::fail(std::format("{:08X}: GetBipedModel is {}, the record's {}", addon->GetFormID(), model ? model : "null", wanted));
                }
                if (++models == 100) {
                    break;
                }
            }
            ctx.note("armour addons compared", std::to_string(models));
            return models ? Step::pass("the record setters write the record, the getters read it") : Step::skip("no armour addon with a male model");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-world

        Step world(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player->GetParentCell();
            // the flag bit SetVisibleDistant writes, on the player's reference for one call
            constexpr std::uint32_t VISIBLE_DISTANT = 0x8000;
            const bool was = (player->GetFormFlags() & VISIBLE_DISTANT) != 0;
            // a mod that keeps distant references out patches both to answer 0 (xor eax, eax; ret)
            static const REL::Relocation<std::uintptr_t> setter{ REL::RelocationID(1425899, 2200806) };
            const bool isPatched = std::memcmp(reinterpret_cast<const void*>(setter.address()), "\x31\xC0\xC3", 3) == 0; // NOLINT(performance-no-int-to-ptr)
            player->SetVisibleDistant(true);
            const bool set = (player->GetFormFlags() & VISIBLE_DISTANT) != 0 && player->GetVisibleDistant();
            player->SetVisibleDistant(false);
            const bool cleared = (player->GetFormFlags() & VISIBLE_DISTANT) == 0;
            player->SetVisibleDistant(was);
            ctx.note("visible-distant flag set and read / cleared", isPatched ? std::string("not judged: a mod replaced SetVisibleDistant") : std::format("{} / {}", set, cleared));

            const bool tiled = RE::DrawWorld::QTiledLighting();
            RE::DrawWorld::SetDoTiledLighting(!tiled);
            const bool flipped = RE::DrawWorld::QTiledLighting();
            RE::DrawWorld::SetDoTiledLighting(tiled);
            ctx.note("tiled lighting / flipped", std::format("{} / {}", tiled, flipped));

            const bool water = RE::TESWaterSystem::GetSingleton()->RemoveWater(player->Get3D(false));
            auto* visibility = RE::BSPrecomputedVisibility::MultiCellVisibilityData::GetSingleton();
            ctx.note("previs: data / the cell has some / is it in use",
                std::format("{} / {} / {}",
                    visibility != nullptr,
                    cell && cell->HasPrecomputedVisibilityData(),
                    visibility && cell && visibility->IsCellVisibilityActive(cell->GetFormID())));
            // a manager of the engine's, by RTTI, and a line of sight with room for five blockers
            auto* blockers = RE::BGSObjectVisibilityManager::GetSingleton();
            const auto ahead = player->data.location + RE::NiPoint3{ 0.0f, 2000.0f, 0.0f };
            const auto count = blockers ? blockers->CalculateVisibilityCount(player->data.location, ahead, 5) : 0;
            ctx.note("sight blockers: manager / between here and 2000 units north", std::format("{} / {}", className(blockers), count));
            if (className(blockers) != "BGSObjectVisibilityManager" || count > 5) {
                return Step::fail("BGSObjectVisibilityManager::GetSingleton or CalculateVisibilityCount is wrong");
            }
            auto* tes = RE::TES::GetSingleton();
            const auto* land = tes->GetLandTexture(player->data.location);
            ctx.note("land texture / material ID", std::format("{} / {:#x}", className(land), tes->GetMaterialType(player->data.location)));
            if (!isPatched && (!set || !cleared)) {
                return Step::fail("SetVisibleDistant and GetVisibleDistant don't follow form flag 8000");
            }
            if (flipped == tiled) {
                return Step::fail("QTiledLighting doesn't follow SetDoTiledLighting");
            }
            if (water) {
                return Step::fail("RemoveWater found the player's 3D among the waters");
            }
            if (visibility && cell && visibility->IsCellVisibilityActive(0xDEADBEEF)) {
                return Step::fail("a cell that doesn't exist has active visibility");
            }
            return land && className(land) != "TESLandTexture" ? Step::fail("GetLandTexture isn't a land texture")
                                                               : Step::pass("the flags follow their setters, the lookups answer their classes");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-shape

        Step shape(Context& ctx)
        {
            RE::BSGraphics::TriShape* data = nullptr;
            for (auto* geometry : playerGeometries()) {
                if (geometry->IsTriShape() && !geometry->IsDynamicTriShape() && geometry->GetRuntimeData().rendererData) {
                    data = static_cast<RE::BSGraphics::TriShape*>(geometry->GetRuntimeData().rendererData);
                    break;
                }
            }
            if (!data) {
                return Step::skip("no shape of the player's has renderer data now");
            }
            auto& renderer = *RE::BSGraphics::Renderer::GetSingleton();
            const std::uint32_t before = data->uiRefCount;
            renderer.IncRef(data);
            const std::uint32_t more = data->uiRefCount;
            renderer.DecRef(data);
            const std::uint32_t after = data->uiRefCount;
            ctx.note("references before / IncRef / DecRef", std::format("{} / {} / {}", before, more, after));

            RE::hknpMotion motion{};
            motion.linearVelocity = RE::hkVector4f(1.0f, 2.0f, 3.0f, 0.0f);
            motion.orientation = RE::hkVector4f(0.0f, 0.0f, 0.0f, 1.0f);
            RE::hkVector4f still;
            motion.getPointVelocity(RE::hkVector4f(1.0f, 0.0f, 0.0f, 0.0f), still);
            motion.angularVelocity = RE::hkVector4f(0.0f, 0.0f, 1.0f, 0.0f);
            RE::hkVector4f spun;
            motion.getPointVelocity(RE::hkVector4f(1.0f, 0.0f, 0.0f, 0.0f), spun);
            ctx.note("a point's velocity without / with spin about Z", std::format("({}, {}, {}) / ({}, {}, {})", still.x, still.y, still.z, spun.x, spun.y, spun.z));
            if (more != before + 1 || after != before) {
                return Step::fail("IncRef and DecRef of a shape don't move its reference count by one");
            }
            if (!isNear(still.x, 1.0f) || !isNear(still.y, 2.0f) || !isNear(still.z, 3.0f)) {
                return Step::fail("a body that doesn't spin moves a point at another velocity than its own");
            }
            if (!isNear(spun.x, 1.0f) || spun.y <= 2.0f || !isNear(spun.z, 3.0f)) {
                return Step::fail("spin about Z doesn't speed a point on +X up along +Y");
            }
            return Step::pass("a shape's references go up and down by one; a point's velocity is the body's and its spin's");
        }

        // ------------------------------------------------------------------------------------------------------------
        // render-watch

        /**
         * A watched binding and what its arguments must be: judged inside the call, "ok" or the reason why not.
         */
        struct Watched
        {
            re::WatchSpec spec;
            std::function<std::string(const re::WatchCall&)> read;
            // the engine calls it for every session with a settler placed: a run that saw no call of it fails
            bool always = false;
        };

        std::uintptr_t at(const REL::RelocationID a_id)
        {
            const REL::Relocation<std::uintptr_t> function{ a_id };
            return function.address();
        }

        /**
         * "ok" when argument a_index is an object whose class name ends in a_ending, else the name.
         */
        std::function<std::string(const re::WatchCall&)> classEnds(const std::size_t a_index, const std::string_view a_ending)
        {
            return [=](const re::WatchCall& a_call) {
                const auto name = className(reinterpret_cast<const void*>(a_call.args[a_index]));
                return name.ends_with(a_ending) ? std::string("ok") : std::format("argument {} is a {}", a_index, name);
            };
        }

        std::string isActor(const re::WatchCall& a_call, const std::size_t a_index)
        {
            const auto name = className(reinterpret_cast<const void*>(a_call.args[a_index]));
            return name == "Actor" || name == "PlayerCharacter" ? "ok" : std::format("argument {} is a {}", a_index, name);
        }

        std::string isSky(const re::WatchCall& a_call)
        {
            return a_call.args[0] == reinterpret_cast<std::uint64_t>(RE::Sky::GetSingleton()) ? "ok" : "this isn't the sky";
        }

        const std::vector<Watched>& watched()
        {
            static const std::vector<Watched> all{
                { { .binding = "Sky::Update",
                      .function = at(REL::RelocationID(1322941, 2208846)),
                      .prologues = { "4C8BDC5556", "4C8BDC5556", "4C8BDC5556", "4C8BDC5556" },
                      .shape = re::WatchShape::ThisFloats },
                    [](const re::WatchCall& a_call) {
                        const float delta = a_call.floats[0];
                        return !std::isfinite(delta) || delta < 0.0f || delta > 10.0f ? std::format("a frame of {} seconds", delta) : isSky(a_call);
                    },
                    true },
                { { .binding = "Sky::UpdateColors", .function = at(REL::RelocationID(1037177, 2208849)), .prologues = { "4055564156", "4055564156", "4055564156", "4055564156" } },
                    isSky },
                { { .binding = "BSShaderPropertyLightData::AttachLight",
                      .function = at(REL::RelocationID(37746, 2319060)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    classEnds(1, "Light") },
                { { .binding = "BSShaderPropertyLightData::RemoveLight",
                      .function = at(REL::RelocationID(981017, 2319061)),
                      .prologues = { "4889542410", "48895C2410", "48895C2410", "4889542410" } },
                    classEnds(1, "Light") },
                { { .binding = "BSLight::AddFadeNode",
                      .function = at(REL::RelocationID(439201, 2318419)),
                      .prologues = { "405556574883EC30", "4055574157", "4055574157", "405556574883EC30" } },
                    [](const re::WatchCall& a_call) {
                        const auto light = classEnds(0, "Light")(a_call);
                        return light == "ok" ? classEnds(1, "Node")(a_call) : light;
                    } },
                { { .binding = "AIProcess::CalculateLightValue",
                      .function = at(REL::RelocationID(1060452, 2232431)),
                      .prologues = { "405553564156", "405553564157", "405553564157", "405553564156" } },
                    [](const re::WatchCall& a_call) {
                        return isActor(a_call, 1);
                    } },
                { { .binding = "IAnimationGraphManagerHolder::UpdateAnimationGraphManager(BSAnimationUpdateData&)",
                      .function = at(REL::RelocationID(1492656, 2214536)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const re::WatchCall& a_call) -> std::string {
                        const auto name = className(reinterpret_cast<const void*>(a_call.args[0]));
                        return name == "?" ? "this has no RTTI" : !a_call.args[1] ? "no update data" : "ok";
                    } },
                { { .binding = "BSAnimationGraphManager::ProcessGraphEvent",
                      .function = at(REL::RelocationID(1199489, 2256664)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const re::WatchCall& a_call) -> std::string {
                        const auto name = className(reinterpret_cast<const void*>(a_call.args[0]));
                        const auto* event = reinterpret_cast<const RE::BSFixedString*>(a_call.args[1]);
                        if (name != "BSAnimationGraphManager" || !event || event->empty()) {
                            return "called on a " + name + (event ? " with an empty event" : " without an event");
                        }
                        return static_cast<std::uint32_t>(a_call.result) > 16 ? std::format("{} graphs took it", static_cast<std::uint32_t>(a_call.result)) : "ok";
                    } },
                { { .binding = "BipedAnim::LoadBipedParts",
                      .function = at(REL::RelocationID(1115125, 2194348)),
                      .prologues = { "48894C2408", "48894C2408", "48894C2408", "48894C2408" } },
                    [](const re::WatchCall& a_call) -> std::string {
                        const auto requester = reinterpret_cast<const RE::BipedAnim*>(a_call.args[0])->GetRequester().get();
                        return requester ? "ok" : "the biped has no requester";
                    } },
                { { .binding = "TESObjectARMO::AddToBiped",
                      .function = at(REL::RelocationID(724793, 2198529)),
                      .prologues = { "4C89442418", "4C89442418", "4C89442418", "4C89442418" } },
                    [](const re::WatchCall& a_call) {
                        const auto race = classEnds(1, "TESRace")(a_call);
                        return race != "ok" ? race : a_call.args[3] <= 1 ? std::string("ok") : std::format("sex {}", a_call.args[3]);
                    } },
                { { .binding = "IAnimationGraphManagerHolder::CreateAnimationGraphManager",
                      .function = at(REL::RelocationID(532453, 2214553)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const re::WatchCall& a_call) -> std::string {
                        const auto* project = reinterpret_cast<const char*>(a_call.args[1]);
                        return project && std::string_view(project).find('.') != std::string_view::npos ? "ok" : "no project file name";
                    } },
                { { .binding = "IAnimationGraphManagerHolder::SetAnimationGraphTargets",
                      .function = at(REL::RelocationID(1340816, 2214556)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    classEnds(1, "Node") },
                { { .binding = "BipedAnim::HideHeadExtraGeometry",
                      .function = at(REL::RelocationID(445574, 2194386)),
                      .prologues = { "4053554883EC38", "4053554883EC48", "4053554883EC48", "4053554883EC38" } },
                    [](const re::WatchCall& a_call) {
                        const auto slot = static_cast<std::uint32_t>(a_call.args[1]);
                        return slot < static_cast<std::uint32_t>(RE::BIPED_OBJECT::kTotal) ? std::string("ok") : std::format("slot {}", slot);
                    } },
                { { .binding = "Actor::ScaleSkinBones",
                      .function = at(REL::RelocationID(574183, 2230242)),
                      .prologues = { "48896C2418", "48896C2418", "48896C2418", "48896C2418" } },
                    [](const re::WatchCall& a_call) {
                        return isActor(a_call, 0);
                    } },
            };
            return all;
        }

        struct WatchState
        {
            RE::ObjectRefHandle settler;
            std::vector<re::Watch*> watches;
        };

        /**
         * The engine's own calls while a settler of the probe's loads its body and lives for a few seconds.
         */
        Step watch(Context& ctx)
        {
            constexpr std::uint32_t FRAMES = 400;
            auto& state = ctx.state<WatchState>();
            if (state.watches.empty()) {
                std::vector<re::WatchSpec> specs;
                for (const auto& entry : watched()) {
                    specs.push_back(entry.spec);
                }
                state.watches = d_common::installAll(ctx, specs);
                for (std::size_t i = 0; i < state.watches.size(); ++i) {
                    state.watches[i]->clear();
                    d_common::keepText(*state.watches[i], watched()[i].read);
                }
                state.settler = d_common::placeSettler(ctx);
                return Step::next();
            }
            if (ctx.frame() < FRAMES) {
                return Step::next();
            }
            d_common::removeSettler(ctx, state.settler);
            std::string wrong;
            for (std::size_t i = 0; i < state.watches.size(); ++i) {
                const auto& entry = watched()[i];
                const auto& own = *state.watches[i];
                const auto judge = entry.always ? d_common::judge : d_common::judgeSeen;
                const auto why = judge(ctx, entry.spec, own, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto kept = d_common::keptText(own, a_call);
                    return kept == "ok" || kept == "(not kept)" ? std::nullopt : std::optional(kept);
                });
                if (why) {
                    wrong += (wrong.empty() ? "" : "; ") + *why;
                }
            }
            return wrong.empty() ? Step::pass("the engine's own calls have the arguments declared (a binding with 0 calls was not judged)") : Step::fail(wrong);
        }
    }

    REBENCH_PROBE("R21", "render-precull", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSPreCulledObjects::QTempDisabled follows SetTempDisabled (tested); QEnabled is QWantEnabled, the INI setting and not QTempDisabled",
        },
        preculled);

    REBENCH_PROBE("R21", "render-skin", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BSFlattenedBoneTree::Find; the player's skins: GetBones, GetBoneWorldTransforms and BoneData have one size, "
                           "GetFlattenedBoneReference and FindSkinnedBoneIndex find the bones GetBones names",
        },
        skin);

    REBENCH_PROBE("R21", "render-skin-change", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "a skin of the player's: SetScales writes the scales at +50 and null frees them (put back), MakeBonesReal gives every bone a node",
        },
        skinChange);

    REBENCH_PROBE("R21", "render-segments", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BSGeometrySegmentData of a shape of the player's: the getters against the segment table, a segment hidden and shown, the counts put back",
        },
        segments);

    REBENCH_PROBE("R21", "render-lights", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "ShadowSceneNode::AddLight around one of the scene's lights, CalculateLuminanceToBound, GetLuminanceAtPoint, RemoveLight(BSLight)",
        },
        lights);

    REBENCH_PROBE("R21", "render-tint", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "on the player's 3D UpdateBodyTintColorsOnScene writes BSLightingShaderMaterialSkinTint::tintColor and SetEmittanceRecurse the shaders' emissive "
                           "colours; both are put back",
        },
        tint);

    REBENCH_PROBE("R21", "render-texture", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 200,
            .description = "BSTextureDB::Demand, BSShaderManager::GetTexture (tested) and Request + GetTextureFromHandle give one texture for one path",
        },
        texture);

    REBENCH_PROBE("R21", "render-camera", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "LookAtWorldPoint on a camera of the probe's own; WindowPointToRay of the middle pixel is ViewPointToRay (tested) of the view's middle",
        },
        camera);

    REBENCH_PROBE("R21", "render-npc", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESNPC::SetMorphSliderValue writes morphSliderValues (put back); GetBodyTextureSet, GetBipedModel, GetShieldObject, "
                           "CalculateNormalizedLightLevel, GetSynchronizedAnimationPartner, CheckNPCUsesPreCalcFace answer what the records and the player say",
        },
        npc);

    REBENCH_PROBE("R21", "render-world", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "SetVisibleDistant / GetVisibleDistant on form flag 8000, SetDoTiledLighting / QTiledLighting, RemoveWater of what is no water, the "
                           "previs lookups, TES::GetLandTexture (outdoors) and GetMaterialType",
        },
        world);

    REBENCH_PROBE("R21", "render-shape", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Renderer::IncRef / DecRef(TriShape*) move a live shape's reference count; hknpMotion::getPointVelocity of a motion of the probe's own",
        },
        shape);

    REBENCH_PROBE("R21", "render-watch", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 500,
            .description = "the engine's calls of the sky's update, the light lists, AddFadeNode, CalculateLightValue, the graph manager's update and events, "
                           "AddToBiped, LoadBipedParts and ScaleSkinBones while a settler loads: the arguments are what is declared",
        },
        watch);
}
