// Calls of the scene's functions on stand-ins for nodes, shapes, lights and planes, which nothing else in the game sees.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSDecalManager.h"
#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSMultiBound.h"
#include "RE/Bethesda/BSPortalGraph.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BSShaderUtil.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/NetImmerse/NiCamera.h"

#include "core/probes/R44_common.h"

// the Windows headers have these as macros, and a frustum has members of that name
#undef near
#undef far
#undef NEAR
#undef FAR

namespace re_bench::probe::r44
{
    namespace
    {
        // ---- the shapes of an object

        /**
         * An object of two shapes with a property, one of them a level deeper, and one without.
         */
        struct Model
        {
            FakeProperty solid{ 0.9F };
            FakeProperty faint{ 0.3F };
            FakeGeometry first{ &solid };
            FakeGeometry second{ &faint };
            FakeGeometry bare;
            FakeNode<1> inner{ { &second } };
            FakeNode<3> root{ { &first, &bare, &inner } };
        };

        void judgeAlpha(Checks& a_tally)
        {
            constexpr auto BINDING = "BSShaderUtil::SetMaterialAlpha";
            Model own;
            auto* root = own.root.as<RE::NiAVObject>();
            const auto are = [&](const float a_solid, const float a_faint) {
                return isNear(own.solid.alpha(), a_solid) && isNear(own.faint.alpha(), a_faint);
            };
            const auto seen = [&] {
                return std::format("the two shapes have an alpha of {} and {}", own.solid.alpha(), own.faint.alpha());
            };
            RE::BSShaderUtil::SetMaterialAlpha(root, 0.5F, true);
            a_tally.check(BINDING, are(0.5F, 0.3F), seen);
            RE::BSShaderUtil::SetMaterialAlpha(root, 0.7F, false);
            a_tally.check(BINDING, are(0.7F, 0.7F), seen);
            // an object without a size is left alone
            own.root.member<float>(WORLD_RADIUS) = 0.0F;
            RE::BSShaderUtil::SetMaterialAlpha(root, 0.2F, false);
            a_tally.check(BINDING, are(0.7F, 0.7F), seen);
        }

        // a property's state when its passes have to be made again
        constexpr std::int32_t NO_PASSES = (std::numeric_limits<std::int32_t>::max)();

        void judgePasses(Checks& a_tally)
        {
            Model own;
            RE::BSShaderUtil::ClearRenderPasses(own.root.as<RE::NiAVObject>());
            a_tally.check("BSShaderUtil::ClearRenderPasses",
                own.solid.clears() == 1 && own.faint.clears() == 1 && own.solid.state() == NO_PASSES && own.faint.state() == NO_PASSES,
                [&] {
                    return std::format("the two properties were cleared {} and {} times and have the states {:#x} and {:#x}",
                        own.solid.clears(),
                        own.faint.clears(),
                        own.solid.state(),
                        own.faint.state());
                });
        }

#ifdef ENABLE_FALLOUT_VR
        /**
         * The fade node that a shape's property names gets the fade. The one the engine has for shapes without a node of their own, which the
         * other shape names, keeps its own.
         */
        void judgeGeometryFade(Checks& a_tally)
        {
            constexpr auto BINDING = "PlayerCharacter::SetGeometryFade";
            constexpr std::size_t NODE = 0x48;
            constexpr std::size_t FADE = 0x1E0;
            static const REL::Relocation<std::byte**> shared{ REL::ID(244120) };
            Fake<0x300> faded;
            Model own;
            own.solid.member<void*>(NODE) = faded.as<void>();
            own.faint.member<void*>(NODE) = *shared;
            const auto plain = at<float>(*shared, FADE);
            const auto* object = own.root.as<RE::NiAVObject>();
            for (const float fade : { 0.375F, 0.8125F }) {
                const bool answer = RE::PlayerCharacter::SetGeometryFade(const_cast<RE::NiAVObject*>(object), fade);
                a_tally.check(BINDING, !answer && isNear(faded.member<float>(FADE), fade) && isNear(faded.member<float>(FADE + 4), fade), [&] {
                    return std::format("the node's two fades are {} and {}, not {}; it answers {}", faded.member<float>(FADE), faded.member<float>(FADE + 4), fade, answer);
                });
                a_tally.check(BINDING, isNear(at<float>(*shared, FADE), plain), "the node that many shapes share fades too");
            }
            at<float>(*shared, FADE) = plain;
        }
#endif

        // ---- an object leaves the scene

        /**
         * An own light lights an own node, which is one of the always rendered ones of an own portal graph. The scene that has the graph
         * takes the node out of it in one of two ways, and out of the light in both.
         */
        void judgeRemove(Checks& a_tally)
        {
            constexpr auto BINDING = "ShadowSceneNode::RemoveObject";
            constexpr std::uint32_t REFERENCES = 1000;
            for (const bool fromGraph : { false, true }) {
                for (const bool queued : { false, true }) {
                    FakeProperty property;
                    FakeGeometry shape(&property);
                    FakeNode<1> node({ &shape });
                    // SetAppCulled, with false, by the graph that lets it go
                    node.answer(REL::Module::IsVR() ? 0x30 : 0x2D, &nothing);
                    auto* object = node.as<RE::BSFadeNode>();
                    // the node's lights: the count of the first ones, or -1 for all, and the list
                    const auto lights = onNode(0x140);
                    node.member<std::uint32_t>(lights) = 0xFFFFFFFF;
                    Blank<RE::BSLight> light;
                    light->AddFadeNodeLocked(object);
                    const bool isLit = light->associationCount == 1 && node.member<std::uint32_t>(lights + 0x20) == 1;

                    Blank<RE::BSPortalGraph> graph;
                    graph->alwaysRenderChildren.emplace_back(object);
                    Blank<RE::ShadowSceneNode> scene;
                    scene->portalGraph = &*graph;
                    scene->RemoveObject(object, fromGraph, queued);

                    const auto wants = [&](const bool a_shown, const bool a_leaves) {
                        const auto& shown = graph->alwaysRenderChildren;
                        const auto& leaves = graph->detachAlwaysRenderQueue;
                        return shown.size() == (a_shown ? 1U : 0U) && leaves.size() == (a_leaves ? 1U : 0U) && (!a_leaves || leaves[0].get() == object);
                    };
                    a_tally.check(BINDING, isLit && light->associationCount == 0 && node.member<std::uint32_t>(lights + 0x20) == 0, [&] {
                        return std::format("the light has the node: {}; after the call it has {} nodes, and the node {} lights",
                            isLit,
                            light->associationCount,
                            node.member<std::uint32_t>(lights + 0x20));
                    });
                    a_tally.check(BINDING, wants(!fromGraph || queued, fromGraph && queued) && property.clears() == 1, [&] {
                        return std::format("told {} and {}, the graph has {} objects and {} that are to leave; the passes were cleared {} times",
                            fromGraph,
                            queued,
                            graph->alwaysRenderChildren.size(),
                            graph->detachAlwaysRenderQueue.size(),
                            property.clears());
                    });
                    std::destroy_at(&graph->alwaysRenderChildren);
                    std::destroy_at(&graph->detachAlwaysRenderQueue);
                    std::destroy_at(&graph->attachAlwaysRenderQueue);
                    light->RemoveAllObjects();
                    RE::free(node.member<void*>(lights + 0x10));
                    a_tally.check(BINDING, node.member<std::uint32_t>(8) == REFERENCES, "the node has another number of references after it");
                }
            }
        }

        // ---- how far a node has faded

        /**
         * What a fade is computed from: where it is seen from, and what the distances of its kind are multiplied with.
         */
        struct View
        {
            RE::NiPoint3 place;
            float multiplier = 1.0F;
        };

        /**
         * A node that is seen in full up to 100 units and not at all from 300 on, both times the game's setting.
         */
        class Fading
        {
        public:
            Fading()
            {
                auto& data = _node->GetFadeNodeRuntimeData();
                at<std::uint8_t>(&*_node, 0x11C) = static_cast<std::uint8_t>(TYPE);
                at<RE::NiPoint3>(&*_node, 0xB0) = CENTER;
                data.nearDistSqr = NEAR;
                data.farDistSqr = FAR;
                data.previousMaxA = 1.0F;
                // seen in this frame, as far as the node knows: one that wasn't seen for a while doesn't fade
                data.frameCounter = (std::numeric_limits<std::int32_t>::max)();
            }

            RE::BSFadeNode& operator*()
            {
                return *_node;
            }

            auto& data()
            {
                return _node->GetFadeNodeRuntimeData();
            }

            std::uint64_t& flags()
            {
                return at<std::uint64_t>(&*_node, 0x108);
            }

            /**
             * A view of the node from a distance that shows a_share of it.
             */
            static View from(const float a_share, const float a_multiplier = 1.0F)
            {
                const float distance = (FAR - a_share * (FAR - NEAR)) * RE::BSFadeNode::GetFadeDistanceMultiplier() / a_multiplier;
                return { .place = { CENTER.x + 0.6F * distance, CENTER.y, CENTER.z - 0.8F * distance }, .multiplier = a_multiplier * RE::BSFadeNode::GetFadeOutMultiplier(TYPE) };
            }

            static float distanceTo(const View& a_view)
            {
                return (a_view.place - CENTER).Length();
            }

            static bool canFade()
            {
                return RE::BSFadeNode::GetFadeEnabled() && RE::BSFadeNode::GetFadeOutMultiplier(TYPE) > 0.0F && RE::BSFadeNode::GetFadeDistanceMultiplier() > 0.0F;
            }

        private:
            static constexpr auto TYPE = static_cast<RE::ENUM_LOD_MULT>(3);
            static constexpr float NEAR = 100.0F;
            static constexpr float FAR = 300.0F;
            static inline const RE::NiPoint3 CENTER{ 40.0F, -70.0F, 90.0F };

            Blank<RE::BSFadeNode> _node;
        };

        void judgeFade(Checks& a_tally)
        {
            constexpr auto AMOUNT = "BSFadeNode::ComputeFadeAmount";
            constexpr auto UPDATE = "BSFadeNode::UpdateFadeAmount";
            constexpr std::uint64_t VISIBLE = 1ULL << 37;
            if (!Fading::canFade()) {
                return a_tally.leave({ AMOUNT, UPDATE }, "the game doesn't fade its objects");
            }
            using Data = RE::BSFadeNode::FadeUpdateData;
            for (const auto& [share, multiplier] : { std::pair{ 0.75F, 1.0F }, std::pair{ 0.25F, 2.0F }, std::pair{ 1.25F, 1.0F }, std::pair{ -0.5F, 1.0F } }) {
                Fading node;
                auto view = Fading::from(share, multiplier);
                float distance = -1.0F;
                const float amount = (*node).ComputeFadeAmount(reinterpret_cast<Data&>(view), distance);
                a_tally.check(AMOUNT, isNear(amount, (std::min)(share, 1.0F), 0.002F) && isNear(distance, Fading::distanceTo(view), 0.05F), [&] {
                    return std::format("gives {} at a distance of {}, not {} at {}", amount, distance, share, Fading::distanceTo(view));
                });
            }
            const auto update = [&](Fading& a_node, const float a_limit, View a_view, const float a_wanted, const bool a_direct, const bool a_visible) {
                const bool direct = (*a_node).UpdateFadeAmount(a_limit, reinterpret_cast<Data&>(a_view));
                const auto& data = a_node.data();
                a_tally.answer(UPDATE, direct, a_direct);
                a_tally.check(UPDATE, isNear(data.currentFade, a_wanted, 1e-4F) && ((a_node.flags() & VISIBLE) != 0) == a_visible, [&] {
                    return std::format("with a limit of {} the fade is {}, not {}, and the flags {:#x}", a_limit, data.currentFade, a_wanted, a_node.flags());
                });
            };
            // a limit below 1 is the fade of a node that is seen, however far it is; one above 1.5 is 2 more than the fade
            Fading limited;
            limited.flags() = VISIBLE;
            update(limited, 0.4F, Fading::from(-1.0F), 0.4F, true, true);
            update(limited, 2.6F, Fading::from(-1.0F), 0.6F, true, true);
            // without a limit the distance decides: the node comes and goes by a step for the time of the frame, which is more than what is left here
            constexpr float LITTLE = 1e-5F;
            Fading comes;
            comes.data().currentFade = 1.0F - LITTLE;
            update(comes, 1.0F, Fading::from(1.25F), 1.0F, false, true);
            Fading goes;
            goes.flags() = VISIBLE;
            goes.data().currentFade = LITTLE;
            update(goes, 1.0F, Fading::from(-1.0F), 0.0F, false, false);
        }

        // ---- a light's matrix

        /**
         * The place of a point in the picture of a camera that looks along the first row of its rotation, with the second one up and the
         * third one to the right. The picture's y goes down. Without a perspective the picture is a texture's, from 0 to 1, unless the light
         * is an omni light.
         */
        std::array<float, 3> projected(const std::array<RE::NiPoint3, 4>& a_camera, const RE::NiFrustum& a_frustum, const bool a_parabolic, const RE::NiPoint3& a_point)
        {
            const auto way = a_point - a_camera[3];
            const float depth = way.Dot(a_camera[0]);
            const float scale = a_frustum.ortho ? 1.0F : 1.0F / depth;
            const float x = (2.0F * way.Dot(a_camera[2]) * scale - a_frustum.right - a_frustum.left) / (a_frustum.right - a_frustum.left);
            const float y = (a_frustum.top + a_frustum.bottom - 2.0F * way.Dot(a_camera[1]) * scale) / (a_frustum.top - a_frustum.bottom);
            const float range = a_frustum.far - a_frustum.near;
            if (!a_frustum.ortho) {
                return { x, y, a_frustum.far * (depth - a_frustum.near) / (depth * range) };
            }
            const float z = (depth - a_frustum.near) / range;
            return a_parabolic ? std::array{ x, y, z } : std::array{ 0.5F * x + 0.5F, 0.5F * y + 0.5F, z };
        }

        void judgeProjection(Checks& a_tally)
        {
            // forward, up, right and the place
            const std::array<RE::NiPoint3, 4> camera{ { { 0.6F, 0.0F, 0.8F }, { -0.8F, 0.0F, 0.6F }, { 0.0F, 1.0F, 0.0F }, { 10.0F, 20.0F, 30.0F } } };
            Blank<RE::NiCamera> own;
            for (std::size_t i = 0; i < camera.size(); ++i) {
                at<RE::NiPoint3>(&*own, 0x70 + 0x10 * i) = camera[i];
            }
            Blank<RE::BSLight> light;

            struct Case
            {
                bool ortho;
                bool parabolic;
            };

            for (const auto& [ortho, parabolic] : { Case{ false, false }, Case{ true, false }, Case{ true, true } }) {
                const RE::NiFrustum frustum =
                    ortho ? RE::NiFrustum{ -40.0F, 60.0F, 30.0F, -50.0F, 5.0F, 205.0F, true } : RE::NiFrustum{ -0.4F, 0.6F, 0.3F, -0.5F, 5.0F, 205.0F, false };
                alignas(16) float matrix[4][4]{};
                light->ComputeProjection(matrix, &*own, frustum, parabolic);
                for (const RE::NiPoint3 point : { RE::NiPoint3{ 50.0F, 10.0F, 60.0F }, RE::NiPoint3{ 90.0F, 70.0F, 110.0F } }) {
                    std::array<float, 4> row{};
                    for (std::size_t i = 0; i < row.size(); ++i) {
                        row[i] = point.x * matrix[0][i] + point.y * matrix[1][i] + point.z * matrix[2][i] + matrix[3][i];
                    }
                    const std::array seen{ row[0] / row[3], row[1] / row[3], row[2] / row[3] };
                    const auto wanted = projected(camera, frustum, parabolic, point);
                    a_tally.check("BSLight::ComputeProjection", sameNumbers(seen, wanted), [&] {
                        return std::format("{} is at ({}), not ({}), {} and {}",
                            text(point),
                            numbers(seen),
                            numbers(wanted),
                            ortho ? "without a perspective" : "with a perspective",
                            parabolic ? "for an omni light" : "for a texture");
                    });
                }
            }
        }

        // ---- the planes around an outline

        /**
         * The outline of a prism along the light: a flat polygon, whose edges and the light's direction span the sides.
         */
        void judgeHull(Checks& a_tally)
        {
            constexpr auto BINDING = "BSShadowDirectionalLight::ComputeCullingPlanesFromHull";
            constexpr std::size_t SIDES = 5;
            // seven corners in turn, with edges of seven lengths, and the order they are read in
            const std::array<RE::NiPoint3A, 7> corners{ { RE::NiPoint3A(0.0F, 0.0F, 0.0F),
                RE::NiPoint3A(100.0F, 0.0F, 0.0F),
                RE::NiPoint3A(160.0F, 50.0F, 0.0F),
                RE::NiPoint3A(165.0F, 70.0F, 0.0F),
                RE::NiPoint3A(120.0F, 180.0F, 0.0F),
                RE::NiPoint3A(20.0F, 200.0F, 0.0F),
                RE::NiPoint3A(-5.0F, 60.0F, 0.0F) } };
            const RE::NiPoint3A direction(0.36F, 0.48F, 0.8F);
            const RE::NiPoint3A move(10.0F, -20.0F, 30.0F);
            const auto cross = [](const RE::NiPoint3& a_one, const RE::NiPoint3& a_other) {
                return RE::NiPoint3{ a_one.y * a_other.z - a_one.z * a_other.y, a_one.z * a_other.x - a_one.x * a_other.z, a_one.x * a_other.y - a_one.y * a_other.x };
            };
            for (const std::vector<std::uint32_t>& order : { std::vector<std::uint32_t>{ 0, 1, 2, 3, 4, 5, 6 }, std::vector<std::uint32_t>{ 4, 1, 0 } }) {
                struct Side
                {
                    float length = 0.0F;
                    RE::NiPlane plane;
                };

                std::vector<Side> wanted;
                for (std::size_t i = 0; i < order.size(); ++i) {
                    const RE::NiPoint3 from = corners[order[i]] + move;
                    const RE::NiPoint3 edge = corners[order[(i + 1) % order.size()]] + move - from;
                    auto normal = cross(direction, edge);
                    normal = normal * (1.0F / normal.Length());
                    wanted.push_back({ edge.Length(), RE::NiPlane(normal, from) });
                }
                std::ranges::sort(wanted, std::greater{}, &Side::length);
                wanted.resize((std::min)(wanted.size(), SIDES));
                constexpr std::uint32_t FACE = 5;
                const RE::NiPoint3 back = direction * -1.0F;
                wanted.push_back({ 0.0F, RE::NiPlane(back, corners[FACE] + move) });

                alignas(16) RE::NiFrustumPlanes planes{};
                planes.activePlanes = 0x3F;
                Blank<RE::BSShadowDirectionalLight> light;
                light->ComputeCullingPlanesFromHull(planes, corners.data(), order.data(), static_cast<std::uint32_t>(order.size()), direction, move, FACE);
                const std::uint32_t active = (1U << wanted.size()) - 1;
                std::size_t found = 0;
                for (const auto& side : wanted) {
                    found += std::ranges::any_of(std::span(planes.cullingPlanes).first(wanted.size()), [&](const RE::NiPlane& a_plane) {
                        return isNear(a_plane.normal, side.plane.normal, 1e-3F) && isNear(a_plane.constant, side.plane.constant, 0.05F);
                    });
                }
                a_tally.check(BINDING, planes.activePlanes == active && found == wanted.size(), [&] {
                    return std::format("of {} corners it makes planes with the bits {:#x}, not {:#x}, and {} of the {} it has to",
                        order.size(),
                        planes.activePlanes,
                        active,
                        found,
                        wanted.size());
                });
            }
        }

        // ---- a decal

        /**
         * An own decal from own data. The ten handles are only moved, so numbers do, and they are gone from the array after it.
         */
        void judgeDecal(Checks& a_tally)
        {
            constexpr auto BINDING = "BSDeferredDecal::BSDFDecal::ctor";
            const RE::NiMatrix3 rotation(0.6F, 0.0F, 0.8F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, -0.8F, 0.0F, 0.6F, 0.0F);
            const RE::NiPoint3 place{ 11.0F, 22.0F, 33.0F };
            for (const std::uint16_t index : { std::uint16_t{ 0 }, std::uint16_t{ 7 } }) {
                FakeNode<0> target({});
                Blank<RE::DECAL_CREATION_DATA> data;
                at<void*>(&data->avObj, 0) = target.as<void>();
                data->decalWidth = 40.0F;
                data->decalHeight = 50.0F;
                data->decalDepth = 60.0F;
                data->parallaxOcclusionScale = 0.25F;
                data->subTex = 3;
                data->parallaxOcclusionMaxPasses = 9;
                data->useGbufferNormal = true;
                data->parallaxOcclusionShadows = true;
                std::array<std::uintptr_t, 10> handles{};
                for (std::size_t i = 0; i < handles.size(); ++i) {
                    handles[i] = 0x1000 + i;
                }
                Blank<RE::BSDeferredDecal::BSDFDecal> own;
                auto* made = own->ctor(place, rotation, *data, handles.data(), index);
                bool moved = made == &*own;
                for (std::size_t i = 0; i < handles.size(); ++i) {
                    moved = moved && handles[i] == 0 && own->textures[i] == 0x1000 + i;
                }
                a_tally.check(BINDING, moved, "the ten texture handles don't move from the array to the decal");
                a_tally.check(BINDING,
                    own->dynamicObject.get() == target.as<RE::NiAVObject>() && target.member<std::uint32_t>(8) == 1001 && own->stencilRef == index && own->projection == rotation &&
                        isNear(own->origin, place) && isNear(own->alpha, 1.0F) && isNear(own->parallaxOcclusionScale, 0.25F) && own->subTex == 3 &&
                        own->parallaxOcclusionMaxPasses == 9 && own->useGbufferNormal && own->parallaxOcclusionShadows && !own->multiplicative,
                    [&] {
                        return std::format("object {:p}, number {}, place {}, alpha {}, scale {}, part {}, passes {}",
                            static_cast<const void*>(own->dynamicObject.get()),
                            own->stencilRef,
                            text(own->origin),
                            own->alpha,
                            own->parallaxOcclusionScale,
                            own->subTex,
                            own->parallaxOcclusionMaxPasses);
                    });
                const auto* box = own->multiBound && own->multiBound->shape ? static_cast<const RE::BSMultiBoundOBB*>(own->multiBound->shape.get()) : nullptr;
                a_tally.check(BINDING,
                    index != 0 ? own->multiBound == nullptr : box && isNear(box->center, place) && isNear(box->halfExtents, { 20.0F, 25.0F, 30.0F }) && box->rotation == rotation,
                    [&] {
                        return box ? std::format("its box is at {} and reaches {}", text(box->center), text(box->halfExtents)) : std::string("it has no box");
                    });
                // the parts it holds go, the decal itself is only memory
                // which has no reference to its box: its count is 0
                if (own->multiBound) {
                    own->multiBound->DeleteThis();
                }
                own->dynamicObject.reset();
            }
        }

        /**
         * All of them in one frame: the objects live on the stack of the step.
         */
        Step judgeShapes(Context& a_ctx)
        {
            Checks tally;
            judgeAlpha(tally);
            judgePasses(tally);
#ifdef ENABLE_FALLOUT_VR
            judgeGeometryFade(tally);
#endif
            judgeRemove(tally);
            judgeFade(tally);
            judgeProjection(tally);
            judgeHull(tally);
            judgeDecal(tally);
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R44", "own-shapes", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 30,
                .description = "own calls on stand-ins for nodes, shapes, a light, a scene and a decal: alpha and render passes, the way out of a scene, how a node fades, "
                               "a light's matrix and the planes around an outline" },
            judgeShapes);
    }
}
