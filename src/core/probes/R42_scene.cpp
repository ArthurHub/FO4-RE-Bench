// What the engine's own calls change in the scene that is drawn: the groups of objects that are culled, the lights and decals of the scene,
// the precomputed visibility and the combined geometry.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSCombinedCellGeometryDB.h"
#include "RE/Bethesda/BGSDecalManager.h"
#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSLock.h"
#include "RE/Bethesda/BSMultiBound.h"
#include "RE/Bethesda/BSPreCulledObjects.h"
#include "RE/Bethesda/BSPrecomputedVisibility.h"
#include "RE/Bethesda/BSResource/Entry.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/NetImmerse/NiCamera.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiFrustumPlanes.h"
#include "RE/NetImmerse/NiLight.h"

#include "core/probes/R42_common.h"

namespace re_bench::probe::r42
{
    namespace
    {
        // ---- the groups that are culled

        /**
         * The next free place of a group's culler.
         */
        struct Place
        {
            explicit Place(const RE::BSCuller* a_culler)
                : culler(a_culler),
                  index(a_culler ? a_culler->size : 0)
            {}

            const RE::BSCuller* culler;
            std::uint32_t index;
        };

        /**
         * Whether an object was put at the next free place, or at the first of a new culler when the old one was full. Entries without an object may
         * follow it, for the parts of its shape. Nothing when those went on into another culler, which leaves the object behind in the old one.
         */
        std::optional<bool> isAdded(const Place& a_before, const RE::BSCuller* a_now, const void* a_object)
        {
            const bool full = !a_before.culler || a_before.index >= std::size(a_before.culler->objects);
            if (a_now == a_before.culler) {
                return a_now && !full && a_now->size > a_before.index && a_now->objects[a_before.index] == a_object;
            }
            if (!full) {
                return {};
            }
            return a_now && a_now->size > 0 && a_now->objects[0] == a_object;
        }

        bool isEmpty(const RE::BSCuller* a_culler)
        {
            return a_culler && a_culler->size == 0;
        }

        Rows cullingRows()
        {
            return {
                row("BSCullingGroup::StartAdding",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* group = arg<RE::BSCullingGroup>(a_call, 0);
                        return [group, node = group->currentNodeCuller](const Call& a_done, EffectTally& a_tally) {
                            a_tally.check(group->camera == arg<RE::NiCamera>(a_done, 1), "the group has another camera than it was given");
                            a_tally.check(isEmpty(group->currentNodeCuller) && isEmpty(group->currentGeometryCuller) && isEmpty(group->currentGeometryCuller2),
                                "the group hasn't three empty cullers to add to");
                            if (group->currentNodeCuller != node) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSCullingGroup::Cleanup",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* group = arg<RE::BSCullingGroup>(a_call, 0);
                        const bool objects = flag(a_call, 1);
                        const bool second = flag(a_call, 2);
                        const bool had = (objects && group->currentNodeCuller) || (second && group->currentGeometryCuller2);
                        return [group, objects, second, had](const Call&, EffectTally& a_tally) {
                            a_tally.check(!objects || (!group->currentNodeCuller && !group->currentGeometryCuller), "the group keeps its cullers of nodes and shapes");
                            a_tally.check(!second || !group->currentGeometryCuller2, "the group keeps its second culler of shapes");
                            if (had) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSCullingGroup::Add",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* group = arg<RE::BSCullingGroup>(a_call, 0);
                        auto* object = arg<RE::NiAVObject>(a_call, 1);
                        const auto* shape = object->IsGeometry();
                        // a shape without its data isn't drawn, and bit 0 of the flags leaves a shape out
                        if (shape && ((a_call.args[3] & 1) != 0 || !shape->rendererData)) {
                            return {};
                        }
                        const auto culler = [group, shape] {
                            return shape ? group->currentGeometryCuller2 : group->currentNodeCuller;
                        };
                        return [culler, object, before = Place(culler())](const Call&, EffectTally& a_tally) {
                            if (const auto added = isAdded(before, culler(), object)) {
                                a_tally.check(*added, "the object isn't at the next place of the group's culler");
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSCullingGroup::AddP1",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* group = arg<RE::BSCullingGroup>(a_call, 0);
                        const auto* shape = arg<RE::BSGeometry>(a_call, 1);
                        if (a_call.args[6] != 0) {
                            return {};
                        }
                        return [group, shape, before = Place(group->currentGeometryCuller)](const Call&, EffectTally& a_tally) {
                            if (const auto added = isAdded(before, group->currentGeometryCuller, shape)) {
                                a_tally.check(*added, "the shape isn't at the next place of the group's culler");
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ---- instances

        using Instanced = RE::BSMultiStreamInstanceTriShape;

        bool carries(const RE::NiObjectNET* a_object, const void* a_extra)
        {
            return a_object->extra && std::ranges::any_of(*a_object->extra, [&](const auto* a_one) {
                return a_one == a_extra;
            });
        }

        /**
         * The start of a row whose function makes a shape's buffers from the packed data the shape carries, and takes that data off the shape.
         */
        template <class Shape>
        Start buildsShape()
        {
            return [](const Call& a_call) -> Judge {
                const auto* packed = arg<void>(a_call, 0);
                const auto* shape = arg<Shape>(a_call, 1);
                return [packed, shape, before = shape->rendererData, had = carries(shape, packed)](const Call&, EffectTally& a_tally) {
                    a_tally.check(shape->rendererData && shape->rendererData != before, "the shape has no new data to draw");
                    a_tally.check(!carries(shape, packed), "the shape still carries the packed data");
                    if (had) {
                        a_tally.changed();
                    }
                };
            };
        }

        Rows instanceRows()
        {
            return {
                row("BSMultiStreamInstanceTriShape::AddInstances",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* shape = arg<Instanced>(a_call, 0);
                        const auto added = number<std::uint32_t>(a_call, 1);
                        const auto* given = arg<std::uint16_t>(a_call, 2);
                        const std::size_t used = static_cast<std::size_t>(shape->currentGroupInstanceCount) * shape->currentGroupFloatsPerInstance;
                        const std::size_t values = static_cast<std::size_t>(added) * shape->currentGroupFloatsPerInstance;
                        return [shape, added, given, used, values, before = shape->currentGroupInstanceCount](const Call&, EffectTally& a_tally) {
                            // the buffer of a group has room for 0x20000 values: what doesn't fit is left out
                            const bool fits = (used + values) * sizeof(std::uint16_t) < 0x40000;
                            a_tally.check(shape->currentGroupInstanceCount == before + (fits ? added : 0), [&] {
                                return std::format("{} instances are {} after {} more", before, shape->currentGroupInstanceCount, added);
                            });
                            if (!fits || values == 0 || !shape->instanceDataBuffer) {
                                return;
                            }
                            a_tally.check(std::memcmp(shape->instanceDataBuffer + used, given, values * sizeof(std::uint16_t)) == 0, "the group's data isn't what was given");
                            a_tally.changed();
                        };
                    }),
                row("BSMultiStreamInstanceTriShape::CullGroups", Needs::BothAnswers, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* shape = arg<Instanced>(a_done, 0);
                    bool any = false;
                    bool hidden = false;
                    for (const auto* group : shape->groups) {
                        any = any || (group && group->visible);
                        hidden = hidden || (group && group->hidden && group->visible);
                    }
                    a_tally.check(!hidden, "a group the precomputed visibility hides is marked as visible");
                    a_tally.answered(answer(a_done), any, "whether a group is marked");
                })),
                row("BSPackedCombinedGeomDataExtra::BuildTriShapeData", Needs::Change, buildsShape<RE::BSTriShape>()),
                row("BSPackedCombinedGeomDataExtra::BuildMergeInstancedTriShapeData", Needs::Change, buildsShape<RE::BSMergeInstancedTriShape>()),
            };
        }

        // ---- the lights and decals of the scene

        using Lights = RE::BSTArray<RE::NiPointer<RE::BSLight>>;
        using Kept = std::vector<RE::NiPointer<RE::BSLight>>;

        bool has(const Lights& a_lights, const RE::BSLight* a_light)
        {
            return std::ranges::any_of(a_lights, [&](const auto& a_one) {
                return a_one.get() == a_light;
            });
        }

        /**
         * The lights that wait in the scene's two queues, held so that the judge can look for them.
         */
        std::shared_ptr<Kept> queued(RE::ShadowSceneNode* a_scene)
        {
            auto kept = std::make_shared<Kept>();
            const RE::BSAutoLock<RE::BSSpinLock, RE::BSAutoLockDefaultPolicy> lock(a_scene->lightLock);
            for (const auto* queue : { &a_scene->queuedLightAdditions, &a_scene->queuedLightRemovals }) {
                for (const auto& light : *queue) {
                    if (light) {
                        kept->push_back(light);
                    }
                }
            }
            return kept;
        }

        bool stillQueued(RE::ShadowSceneNode* a_scene, const Kept& a_lights)
        {
            const RE::BSAutoLock<RE::BSSpinLock, RE::BSAutoLockDefaultPolicy> lock(a_scene->lightLock);
            return std::ranges::any_of(a_lights, [&](const auto& a_light) {
                return has(a_scene->queuedLightAdditions, a_light.get()) || has(a_scene->queuedLightRemovals, a_light.get());
            });
        }

        bool hasDecal(RE::ShadowSceneNode* a_scene, const void* a_decal)
        {
            const RE::BSAutoLock<RE::BSNonReentrantSpinLock, RE::BSAutoLockDefaultPolicy> lock(a_scene->decalLock);
            return std::ranges::any_of(a_scene->decals, [&](const auto& a_one) {
                return a_one.get() == a_decal;
            });
        }

        /**
         * How far a matrix is from another: the largest difference of their elements.
         */
        float apart(const RE::NiMatrix3& a_one, const RE::NiMatrix3& a_other)
        {
            float most = 0.0F;
            for (std::size_t line = 0; line < 3; ++line) {
                for (std::size_t column = 0; column < 3; ++column) {
                    most = (std::max)(most, std::abs(a_one.entry[line][column] - a_other.entry[line][column]));
                }
            }
            return most;
        }

        /**
         * Whether the lights of the scene are brought up to date. FO4VR has a bit for it in a global, and leaves every light as it is without it.
         */
        bool updatesLights()
        {
#ifdef ENABLE_FALLOUT_VR
            static REL::Relocation<std::uint32_t*> parts{ REL::VariantID(0, 0, 0x6879438) };
            return (*parts & 0x10) != 0;
#else
            return true;
#endif
        }

        Rows lightRows()
        {
            return {
                row("ShadowSceneNode::ProcessQueuedLights",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* scene = arg<RE::ShadowSceneNode>(a_call, 0);
                        return [scene, before = queued(scene)](const Call&, EffectTally& a_tally) {
                            a_tally.check(!stillQueued(scene, *before), "a light that waited in a queue is still in it");
                            if (!before->empty()) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("ShadowSceneNode::RemoveQueuedLight",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* scene = arg<RE::ShadowSceneNode>(a_call, 0);
                        const auto light = *arg<RE::NiPointer<RE::BSLight>>(a_call, 1);
                        if (!light) {
                            return {};
                        }
                        const auto listed = [scene](const RE::BSLight* a_light) {
                            return has(scene->nonShadowLights, a_light) || has(scene->shadowLights, a_light) || has(scene->specialLights, a_light);
                        };
                        return [listed, light, before = listed(light.get())](const Call&, EffectTally& a_tally) {
                            a_tally.check(!listed(light.get()), "the light is still in a list of the scene");
                            // a light the scene doesn't list keeps its objects
                            if (before) {
                                a_tally.check(light->associationCount == 0, "the light is still on an object");
                                a_tally.changed();
                            }
                        };
                    }),
                row("ShadowSceneNode::UpdateQueuedLight",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* scene = arg<RE::ShadowSceneNode>(a_call, 0);
                        const auto* light = arg<RE::BSLight>(a_call, 1);
                        if (light->IsShadowLight() || !light->light || !updatesLights()) {
                            return {};
                        }
                        return [scene, light, before = light->associationCount](const Call&, EffectTally& a_tally) {
                            const auto* source = light->light.get();
                            const bool dark = source->GetAppCulled() || source->dimmer < 0.05F;
                            a_tally.check(dark ? light->associationCount == 0 : light->portalGraph == scene->portalGraph,
                                dark ? "a dark light still lights an object" : "the light has another portal graph than the scene");
                            if (light->associationCount != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("ShadowSceneNode::SetPortalGraph",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* scene = arg<RE::ShadowSceneNode>(a_call, 0);
                        const auto* graph = arg<RE::BSPortalGraph>(a_call, 1);
                        return [scene, graph, before = scene->portalGraph, waiting = queued(scene)](const Call&, EffectTally& a_tally) {
                            a_tally.check(scene->portalGraph == graph, "the scene has another portal graph than it was given");
                            if (before != graph) {
                                a_tally.check(!stillQueued(scene, *waiting), "a light that waited in a queue is still in it");
                                a_tally.changed();
                            }
                        };
                    }),
                row("ShadowSceneNode::RemoveDecal",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* scene = arg<RE::ShadowSceneNode>(a_call, 0);
                        const auto* decal = arg<void>(a_call, 1);
                        return [scene, decal, before = hasDecal(scene, decal)](const Call&, EffectTally& a_tally) {
                            a_tally.check(!hasDecal(scene, decal), "the decal is still in the scene's list");
                            if (before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSLight::AddFadeNodeLocked",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* light = arg<RE::BSLight>(a_call, 0);
                        return [light, before = light->associationCount](const Call&, EffectTally& a_tally) {
                            // another thread may take an object off at the same time: only a light on more objects says something
                            if (light->associationCount > before) {
                                a_tally.check(true, "");
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSLight::UpdateGoboProjection",
                    Needs::Check,
                    [](const Call& a_call) -> Judge {
                        auto* light = arg<RE::BSLight>(a_call, 0);
                        if (!light->light) {
                            return {};
                        }
                        // the camera is put somewhere else for the call to bring it back
                        if (light->camera) {
                            light->camera->world.translate.x += 100.0F;
                        }
                        return [light](const Call&, EffectTally& a_tally) {
                            const auto* camera = light->camera.get();
                            a_tally.check(camera && isNear(camera->world.translate, light->light->world.translate, 0.1F) &&
                                              apart(camera->world.rotate, light->light->world.rotate) < 1e-3F,
                                "the light has no camera, or it doesn't stand as the light does");
                        };
                    }),
                row("BSDeferredDecal::DecalShaderData::Set",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* data = arg<RE::BSDeferredDecal::DecalShaderData>(a_call, 0);
                        const auto* decal = arg<RE::BSDeferredDecal::BSDFDecal>(a_call, 1);
                        return [data, decal](const Call&, EffectTally& a_tally) {
                            const RE::NiPoint3 origin(decal->origin.x, decal->origin.y, decal->origin.z);
                            a_tally.check(isNear(data->origin, origin, 0.01F) && apart(data->projection, decal->projection) < 1e-3F,
                                "the place or the projection isn't the decal's");
                            a_tally.check(isNear(data->width, decal->width) && isNear(data->height, decal->height) && isNear(data->depth, decal->depth) &&
                                              isNear(data->alpha, decal->alpha) && data->stencilRef == decal->stencilRef && data->subTex == decal->subTex,
                                "the size, alpha, stencil or picture isn't the decal's");
                            if (decal->width > 0.0F) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ---- the shadow lights' constructors

        /**
         * The start of a constructor's row: what it returns is the memory it was given, as an object of a_class. a_maps gives the number of
         * shadow maps the light has to have from the arguments.
         */
        template <class Maps>
        Start makesLight(const std::string_view a_class, Maps a_maps)
        {
            return after([a_class, a_maps](const Call& a_done, EffectTally& a_tally) {
                const auto* light = arg<RE::BSLight>(a_done, 0);
                const auto name = className(light);
                a_tally.check(a_done.result == a_done.args[0] && name == a_class, [&] {
                    return std::format("it makes a {}", name);
                });
                const auto maps = at<std::uint32_t>(light, 0x190);
                const std::uint32_t wanted = a_maps(a_done);
                a_tally.check(maps == wanted, [&] {
                    return std::format("the light has {} shadow maps, not {}", maps, wanted);
                });
            });
        }

        Rows shadowRows()
        {
            return {
                row("BSShadowLight::ctor",
                    Needs::Check,
                    makesLight("BSShadowLight",
                        [](const Call&) {
                            return 0U;
                        })),
                row("BSShadowFrustumLight::ctor",
                    Needs::Check,
                    makesLight("BSShadowFrustumLight",
                        [](const Call&) {
                            return 1U;
                        }),
                    re::WatchShape::ThisFloats),
                row("BSShadowParabolicLight::ctor",
                    Needs::Check,
                    makesLight("BSShadowParabolicLight",
                        [](const Call& a_call) {
                            return flag(a_call, 1) ? 2U : 1U;
                        })),
                row("BSShadowDirectionalLight::ctor",
                    Needs::Check,
                    makesLight("BSShadowDirectionalLight",
                        [](const Call& a_call) {
                            return number<std::uint32_t>(a_call, 1);
                        })),
            };
        }

        // ---- the precomputed visibility

        using Visibility = RE::BSPrecomputedVisibility::MultiCellVisibilityData;

        /**
         * What the newest waiting update of an object says, true for a removal. Nothing when none waits: a job may have taken it already.
         */
        std::optional<bool> waitingUpdate(Visibility* a_data, const RE::NiAVObject* a_object)
        {
            struct Update
            {
                const RE::NiAVObject* object;
                bool removal;
            };

            const RE::BSAutoLock<RE::BSNonReentrantSpinLock, RE::BSAutoLockDefaultPolicy> lock(a_data->updateDynamicLock);
            const auto* list = &a_data->pendingDynamicObjectUpdates;
            const auto* updates = at<const Update*>(list, 0);
            for (auto i = at<std::uint32_t>(list, 0x10); i > 0; --i) {
                if (updates[i - 1].object == a_object) {
                    return updates[i - 1].removal;
                }
            }
            return {};
        }

        Start queuesUpdate(const bool a_removal)
        {
            return [a_removal](const Call& a_call) -> Judge {
                auto* data = arg<Visibility>(a_call, 0);
                const auto* object = arg<RE::NiAVObject>(a_call, 1);
                if (!object) {
                    return {};
                }
                return [a_removal, data, object](const Call&, EffectTally& a_tally) {
                    if (const auto update = waitingUpdate(data, object)) {
                        a_tally.check(*update == a_removal, a_removal ? "the object waits to be registered" : "the object waits to be taken out");
                        a_tally.changed();
                    }
                };
            };
        }

        Rows visibilityRows()
        {
            return {
                row("BSPrecomputedVisibility::MultiCellVisibilityData::RegisterDynamicObject", Needs::Change, queuesUpdate(false)),
                row("BSPrecomputedVisibility::MultiCellVisibilityData::UnregisterDynamicObject", Needs::Change, queuesUpdate(true)),
                row("BSPrecomputedVisibility::MultiCellVisibilityData::TrySwapTomes",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* data = arg<Visibility>(a_call, 0);
                        return [data, now = data->tomeCollection, next = data->pendingTomeCollection, idle = data->queryMode == 0](const Call&, EffectTally& a_tally) {
                            const bool same = data->tomeCollection == now;
                            a_tally.check(same || (idle && next && data->tomeCollection == next && data->pendingTomeCollection != next),
                                "other data was taken over than what waited, or while a query runs");
                            if (!same) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSPrecomputedVisibility::BSVisDB::Request",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* handle = arg<std::uint64_t>(a_call, 1);
                        const auto id = *arg<RE::BSResource::ID>(a_call, 0);
                        return [handle, id, before = *handle](const Call& a_done, EffectTally& a_tally) {
                            // a file that isn't there leaves the handle as it was
                            if (static_cast<RE::BSResource::ErrorCode>(a_done.result) == RE::BSResource::ErrorCode::kNotExist) {
                                a_tally.check(*handle == before, "a file that isn't there changes the handle");
                                return;
                            }
                            const auto* entry = reinterpret_cast<const RE::BSResource::EntryBase*>(*handle);
                            a_tally.check(entry && entry->name.file == id.file && entry->name.dir == id.dir, "the handle isn't of the file that was asked for");
                            if (*handle != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BGSCombinedCellGeometryDB::UpdateRequest",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* handle = arg<std::uint64_t>(a_call, 0);
                        const auto* task = arg<void*>(a_call, 1);
                        const auto* cell = arg<RE::TESObjectCELL>(a_call, 2);
                        // the cell's world space, which an interior hasn't
                        const auto* world = cell->IsInterior() ? nullptr : at<const RE::TESForm*>(cell, 0xC8);
                        if (!cell->IsInterior() && !world) {
                            return {};
                        }
                        const std::uint32_t owner = world ? world->GetFormID() : cell->GetFormID();
                        return [handle, task, owner, before = *handle](const Call& a_done, EffectTally& a_tally) {
                            const auto error = static_cast<RE::BSResource::ErrorCode>(a_done.result);
                            if (error == RE::BSResource::ErrorCode::kNone) {
                                a_tally.check(!*task, "a task is left for geometry that is there");
                            }
                            if (*handle == 0) {
                                a_tally.check(error != RE::BSResource::ErrorCode::kNone, "success is answered without a handle");
                                return;
                            }
                            const auto* entry = reinterpret_cast<const RE::BSResource::EntryBase*>(*handle);
                            a_tally.check(entry->name.dir == owner, "the handle isn't of the cell's geometry");
                            if (*handle != before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all(together(cullingRows, instanceRows, lightRows, shadowRows, visibilityRows));
            return all;
        }

        REBENCH_PROBE("R42", "scene-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls change in the culled groups, the lights, decals and visibility of the scene: run it after a town at night, an interior "
                               "and shots at a wall",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& a_ctx) -> Step {
                return watches().judge(a_ctx);
            });
    }
}
