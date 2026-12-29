// What the renderer's and the shaders' functions do, seen where the engine calls them: the thing each says it changes, before and after.

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "core/probes/R39_common.h"
#include "core/re/DrawPass.h"

namespace re_bench::probe::r39
{
    namespace
    {
        /**
         * The state the next draws of the calling thread use; null before the renderer has a context. RendererData::shadowState isn't it: it
         * is worked out before the context is there, and 1.11.240 never corrects it.
         */
        RE::BSGraphics::RendererShadowState* currentState()
        {
            auto* context = RE::BSGraphics::GetCurrentContext();
            return context ? &context->shadowState : nullptr;
        }

        /**
         * The view the next draws of the game's thread use, the first eye's on VR.
         */
        const RE::BSGraphics::ViewData* currentView()
        {
            auto* state = currentState();
            if (!state) {
                return nullptr;
            }
#ifdef ENABLE_FALLOUT_VR
            return state->viewData.empty() ? nullptr : &state->viewData[0];
#else
            return reinterpret_cast<const RE::BSGraphics::ViewData*>(state->viewData);
#endif
        }

        float posAdjustX()
        {
            const auto& state = *currentState();
#ifdef ENABLE_FALLOUT_VR
            return state.posAdjust[0].x;
#else
            return state.posAdjust.x;
#endif
        }

        /**
         * What the renderer's state keeps of a camera, looked up by hand.
         */
        const RE::BSGraphics::CameraStateData* cachedCamera(const RE::BSGraphics::State& a_state, const void* a_camera, const bool a_jitter)
        {
            for (const auto& entry : a_state.cameraDataCache) {
                if (entry.referenceCamera == a_camera && entry.useJitter == a_jitter) {
                    return &entry;
                }
            }
            return nullptr;
        }

        /**
         * What the shaders keep of the loaded range: its middle, then half its width and height. VR has it in the slot of the frame in work.
         */
        const RE::NiColorA& loadedRange()
        {
#ifdef ENABLE_FALLOUT_VR
            static const REL::Relocation<std::uint32_t*> slot{ REL::VariantID(0, 0, 0x68780C0) };
            static const REL::Relocation<std::byte*> slots{ REL::VariantID(0, 0, 0x68780D0) };
            constexpr std::size_t SLOT_SIZE = 0x1A0;
            constexpr std::size_t RANGE = 0x140;
            return at<RE::NiColorA>(slots.get(), *slot * SLOT_SIZE + RANGE);
#else
            return RE::BSShaderManager::State::GetSingleton()->loadedRange;
#endif
        }

        /**
         * What SetLoadedRange has to keep. VR's caller has worked it out already, from the rectangle TES gives, the flat games' hands that over.
         */
        RE::NiColorA wantedRange(const Call& a_call)
        {
#ifdef ENABLE_FALLOUT_VR
            return *arg<const RE::NiColorA>(a_call, 0);
#else
            const auto& range = *arg<const REX::W32::RECT>(a_call, 0);
            const auto halfWidth = static_cast<float>((range.x2 - range.x1) / 2);
            const auto halfHeight = static_cast<float>((range.y1 - range.y2) / 2);
            return { static_cast<float>(range.x1) + halfWidth, static_cast<float>(range.y2) + halfHeight, halfWidth, halfHeight };
#endif
        }

        bool sameRect(const RE::NiRect<float>& a_one, const RE::NiRect<float>& a_other)
        {
            return isNear(a_one.left, a_other.left) && isNear(a_one.right, a_other.right) && isNear(a_one.top, a_other.top) && isNear(a_one.bottom, a_other.bottom);
        }

        std::vector<re::EffectRow> cameraRows()
        {
            return {
                // the last float is on the stack
                row(
                    "BSGraphics::Renderer::SetCameraState",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* view = onGameThread() ? currentView() : nullptr;
                        const auto* camera = arg<RE::BSGraphics::CameraStateData>(a_call, 1);
                        if (!view || !camera || !a_call.args[2]) {
                            return {};
                        }
                        return [camera, rect = *arg<RE::NiRect<float>>(a_call, 2), before = posAdjustX()](const Call& a_done, EffectTally& a_tally) {
                            const auto& now = *currentView();
#ifdef ENABLE_FALLOUT_VR
                            const auto& given = camera->camViewData[0];
                            const float place = camera->posAdjust[0].x;
#else
                            const auto& given = camera->camViewData;
                            const float place = camera->posAdjust.x;
#endif
                            a_tally.check(std::memcmp(now.viewProjMat, given.viewProjMat, sizeof(now.viewProjMat)) == 0, "the matrix to draw with isn't the camera's");
                            a_tally.check(sameRect(now.viewPort, rect), "the port isn't the one it was given");
                            a_tally.check(isNear(now.viewDepthRange.x, a_done.floats[0]) && isNear(now.viewDepthRange.y, stackFloat(a_done, 4)),
                                "the depth range isn't the two numbers it was given");
                            a_tally.became("the place taken off", before, posAdjustX(), place);
                        };
                    },
                    re::WatchShape::ThreeIntsFloat),
                row("BSGraphics::State::FindCameraStateData",
                    Needs::BothAnswers,
                    [](const Call& a_call) -> Judge {
                        const auto* wanted = cachedCamera(*arg<RE::BSGraphics::State>(a_call, 0), arg<void>(a_call, 1), (a_call.args[2] & 0xFF) != 0);
                        return [wanted](const Call& a_done, EffectTally& a_tally) {
                            a_tally.answered(a_done.result != 0, wanted != nullptr, "for a camera in the cache or not");
                            a_tally.check(a_done.result == reinterpret_cast<std::uint64_t>(wanted), "it isn't that camera's entry");
                        };
                    }),
                row("BSGraphics::State::CacheCameraData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* state = arg<RE::BSGraphics::State>(a_call, 0);
                        const auto* camera = arg<RE::NiCamera>(a_call, 1);
                        const bool jitter = (a_call.args[2] & 0xFF) != 0;
                        return [=, had = cachedCamera(*state, camera, jitter) != nullptr, count = state->cameraDataCache.size()](const Call&, EffectTally& a_tally) {
                            a_tally.check(cachedCamera(*state, camera, jitter) != nullptr, "the camera isn't in the cache after it");
                            a_tally.became("the number of cameras kept", count, state->cameraDataCache.size(), had ? count : count + 1);
                        };
                    }),
            };
        }

        std::vector<re::EffectRow> stateRows()
        {
            return {
                row("BSGraphics::SetDirtyStates",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* data = RE::BSGraphics::RendererData::GetSingleton();
                        auto* current = RE::BSGraphics::GetCurrentContext();
                        if (!onGameThread() || !data || !current) {
                            return {};
                        }
                        // the state goes to the context it belongs to, which is a deferred one while commands are recorded; FO4VR has one global
                        // for the Direct3D context all of its drawing goes to
                        auto* state = &current->shadowState;
                        auto* context = current->deferredContext ? current->deferredContext : data->context;
#ifdef ENABLE_FALLOUT_VR
                        static REL::Relocation<REX::W32::ID3D11DeviceContext**> drawn{ REL::VariantOffset(0, 0, 0x6235AB0) };
                        context = *drawn;
#endif
                        if (!context) {
                            return {};
                        }
                        constexpr std::uint32_t VIEWPORT = 2;
                        // a call for the output only sets what is dirty and leaves the marks to the next whole one
                        const bool isOutputOnly = (a_call.args[0] & 0xFF) != 0;
                        // FO4VR skips a state that is the last one it handed on, though somebody else may have set Direct3D's viewport since
                        constexpr std::size_t LAST_STATE_AT = 0x2610;
                        constexpr std::size_t VIEWPORT_AT = 0x90;
                        const bool isSkipped =
                            REL::Module::IsVR() &&
                            std::memcmp(reinterpret_cast<const std::byte*>(current) + LAST_STATE_AT + VIEWPORT_AT, &state->viewport, sizeof(state->viewport)) == 0;
                        return [context, state, isOutputOnly, isSkipped, wasDirty = state->dirty & VIEWPORT](const Call&, EffectTally& a_tally) {
                            if (!isOutputOnly) {
                                a_tally.became("the viewport's dirty bit", wasDirty, state->dirty & VIEWPORT, 0U);
                            }
                            if (wasDirty && !isSkipped) {
                                std::uint32_t count = 1;
                                REX::W32::D3D11_VIEWPORT bound{};
                                context->RSGetViewports(&count, &bound);
                                const auto& wanted = state->viewport;
                                // now and then the game asks for the camera's near and far distance as the depths, and Direct3D takes none outside 0 to 1
                                const bool canBeSet = wanted.minDepth >= 0.0F && wanted.maxDepth <= 1.0F;
                                const auto size = canBeSet ? sizeof(bound) : offsetof(REX::W32::D3D11_VIEWPORT, minDepth);
                                a_tally.check(count > 0 && std::memcmp(&bound, &wanted, size) == 0, [&] {
                                    return std::format("Direct3D's viewport is {} {} {}x{} ({} to {}), {} in all, and the state's {} {} {}x{} ({} to {})",
                                        bound.topLeftX,
                                        bound.topLeftY,
                                        bound.width,
                                        bound.height,
                                        bound.minDepth,
                                        bound.maxDepth,
                                        count,
                                        wanted.topLeftX,
                                        wanted.topLeftY,
                                        wanted.width,
                                        wanted.height,
                                        wanted.minDepth,
                                        wanted.maxDepth);
                                });
                            }
                        };
                    }),
                row("BSGraphics::WaitBufferUntilReady",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* buffer = arg<RE::BSGraphics::Buffer>(a_call, 0);
                        if (!buffer) {
                            return {};
                        }
                        return [buffer, pending = at<std::uint32_t>(buffer, 0x44)](const Call&, EffectTally& a_tally) {
                            a_tally.became("the requests it waits for", pending, at<std::uint32_t>(buffer, 0x44), 0U);
                            a_tally.check(pending == 0 || buffer->buffer != nullptr, "there is no Direct3D buffer after the wait");
                        };
                    }),
                row("BSGraphics::Renderer::CreatePixelShaderFromStream",
                    Needs::Check,
                    [](const Call&) -> Judge {
                        return [](const Call& a_done, EffectTally& a_tally) {
                            const auto* shader = reinterpret_cast<const RE::BSGraphics::PixelShader*>(a_done.result);
                            if (!shader || !shader->shader) {
                                a_tally.check(false, "no shader came from the stream");
                                return;
                            }
                            // each kind of shader answers only for its own interface
                            constexpr GUID PIXEL{ 0xEA82E40D, 0x51DC, 0x4F33, { 0x93, 0xD4, 0xDB, 0x7C, 0x91, 0x25, 0xAE, 0x8C } };
                            void* same = nullptr;
                            auto* object = reinterpret_cast<IUnknown*>(shader->shader);
                            object->QueryInterface(PIXEL, &same);
                            a_tally.check(same != nullptr, "what it made isn't a pixel shader of Direct3D's");
                            if (same) {
                                object->Release();
                            }
                        };
                    }),
                // the query is Direct3D's own object: asked again it has to say the same
                row("BSGraphics::Renderer::GetOcclusionQueryResults",
                    Needs::Check,
                    [](const Call& a_call) -> Judge {
                        return [query = at<REX::W32::ID3D11Query*>(arg<void>(a_call, 1), 0)](const Call& a_done, EffectTally& a_tally) {
                            const auto pixels = static_cast<std::uint32_t>(a_done.result);
                            if (pixels == static_cast<std::uint32_t>(-1) || !onGameThread()) {
                                return;
                            }
                            std::uint64_t again = 0;
                            constexpr std::uint32_t DO_NOT_FLUSH = 1;
                            const auto got = RE::BSGraphics::RendererData::GetSingleton()->context->GetData(query, &again, sizeof(again), DO_NOT_FLUSH);
                            a_tally.check(got == 0 && static_cast<std::uint32_t>(again) == pixels, [&] {
                                return std::format("answers {}, Direct3D says {}", pixels, again);
                            });
                        };
                    }),
#ifndef ENABLE_FALLOUT_VR
                row(
                    "BSShaderManager::SetDirectionalAmbientColors",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* colors = arg<float>(a_call, 0);
                        std::array<float, 3> mean{};
                        for (std::size_t i = 0; i < 18; ++i) {
                            mean[i % 3] += colors[i] / 6.0F;
                        }
                        return [mean, before = RE::BSShaderManager::State::GetSingleton()->directionalAmbientTransform.translate.x](const Call&, EffectTally& a_tally) {
                            const auto& now = RE::BSShaderManager::State::GetSingleton()->directionalAmbientTransform.translate;
                            a_tally.became("the red all six directions have", before, now.x, mean[0]);
                            a_tally.check(isNear(now.y, mean[1], 1e-3F) && isNear(now.z, mean[2], 1e-3F), "green and blue aren't the mean of the six colors");
                        };
                    },
                    re::WatchShape::ThisIntFloat),
#endif
                row("BSShaderManager::SetLoadedRange",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto wanted = wantedRange(a_call);
                        return [wanted, before = loadedRange().r](const Call&, EffectTally& a_tally) {
                            const auto& now = loadedRange();
                            a_tally.became("the middle, west to east", before, now.r, wanted.r);
                            a_tally.check(isNear(now.g, wanted.g, 1.0F), "the middle, south to north, is another");
                            a_tally.check(isNear(now.b, wanted.b, 1.0F) && isNear(now.a, wanted.a, 1.0F), "half the width and height are others");
                        };
                    }),
            };
        }

        std::vector<re::EffectRow> geometryRows()
        {
            return {
                row("BSGeometry::AttachProperty",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* geometry = arg<RE::BSGeometry>(a_call, 0);
                        return [geometry, given = arg<const void>(a_call, 1), before = static_cast<const void*>(geometry->properties[1].get())](const Call&, EffectTally& a_tally) {
                            a_tally.check(geometry->properties[1].get() == given, "the geometry's shader property isn't the one it was given");
                            if (before != given) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSGeometry::QShaderProperty",
                    Needs::BothAnswers,
                    [](const Call& a_call) -> Judge {
                        const auto* property = arg<RE::BSGeometry>(a_call, 0)->properties[1].get();
                        return [property](const Call& a_done, EffectTally& a_tally) {
                            a_tally.answered(a_done.result != 0, property != nullptr);
                            a_tally.check(a_done.result == reinterpret_cast<std::uint64_t>(property), "it isn't the geometry's second property");
                        };
                    }),
                // each bone's own sphere has to lie inside the bound it fits
                row("BSSkin::Instance::UpdateModelBound",
                    Needs::Check,
                    [](const Call& a_call) -> Judge {
                        return [skin = arg<RE::BSSkin::Instance>(a_call, 0), bound = arg<RE::NiBound>(a_call, 1)](const Call&, EffectTally& a_tally) {
                            if (!skin->rootNode || !skin->boneData) {
                                return;
                            }
                            const auto& root = skin->rootNode->world;
                            const auto middle = root * bound->center;
                            const auto& bones = skin->boneData->transforms;
                            float farthest = 0.0F;
                            for (std::uint32_t i = 0; i < skin->worldTransforms.size() && i < bones.size(); ++i) {
                                if (const auto* world = skin->worldTransforms[i]) {
                                    farthest = (std::max)(farthest, (*world * bones[i].bound.center - middle).Length() + bones[i].bound.fRadius * world->scale);
                                }
                            }
                            const float radius = bound->fRadius * root.scale;
                            a_tally.check(farthest <= radius * 1.02F + 0.5F && farthest >= radius * 0.3F, [&] {
                                return std::format("the bones reach {} from the middle of a bound of {}", farthest, radius);
                            });
                        };
                    }),
                row("BSShaderPropertyLightData::RemoveLight",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* data = arg<RE::BSShaderPropertyLightData>(a_call, 0);
                        const auto* light = arg<RE::BSLight>(a_call, 1);
                        // it touches the list only while the fence is -1
                        const bool open = data->lightListFence == static_cast<std::uint32_t>(-1);
                        return [=, before = std::ranges::count(data->lightList, light)](const Call&, EffectTally& a_tally) {
                            a_tally.became("how often the light is in the list",
                                before,
                                std::ranges::count(data->lightList, light),
                                open ? (std::max)(before - 1, std::ptrdiff_t{ 0 }) : before);
                        };
                    }),
                row("BSLightingShaderMaterialBase::LoadTextureSet",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* material = arg<RE::BSLightingShaderMaterialBase>(a_call, 0);
                        const auto* given = arg<const RE::BSTextureSet>(a_call, 2);
                        // it leaves a material alone that has its diffuse texture; one it loads can come later, from another thread
                        if (material->diffuseTexture) {
                            return {};
                        }
                        return [material, before = material->textureSet.get(), given](const Call&, EffectTally& a_tally) {
                            const auto* wanted = given ? given : before;
                            a_tally.check(material->textureSet.get() == wanted, "the material doesn't hold the texture set");
                            if (before != wanted) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSLightingShaderProperty::ApplyMaterial",
                    Needs::BothAnswers,
                    [](const Call& a_call) -> Judge {
                        const auto* property = arg<RE::BSLightingShaderProperty>(a_call, 0);
                        return [property, own = property->material->uniqueCode == 0](const Call& a_done, EffectTally& a_tally) {
                            a_tally.answered(answer(a_done), own, "for a material of its own or a shared one");
                            a_tally.check(property->material->uniqueCode != 0, "the material isn't a shared one after it");
                        };
                    }),
                row("BSShaderData::SetupShaderFlags",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* data = arg<RE::BSShaderData>(a_call, 0);
                        const auto* property = arg<RE::BSShaderProperty>(a_call, 1);
                        return [data, property, before = property->flags.underlying()](const Call&, EffectTally& a_tally) {
                            const auto now = property->flags.underlying();
                            const std::array<std::pair<std::uint32_t, bool>, 5> wanted{ {
                                { 10, data->facegen },
                                { 12, data->modelSpaceNormals },
                                { 15, data->refraction },
                                { 18, data->hair },
                                { 21, data->skinTint },
                            } };
                            for (const auto& [bit, on] : wanted) {
                                a_tally.became(std::format("flag {}", bit), (before >> bit & 1) != 0, (now >> bit & 1) != 0, on);
                            }
                        };
                    }),
                row("BSShaderData::SetupDataLightingShader",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* data = arg<RE::BSShaderData>(a_call, 0);
                        const auto* property = arg<RE::BSLightingShaderProperty>(a_call, 1);
                        const auto valuesOf = [property] {
                            const auto* material = static_cast<const RE::BSLightingShaderMaterialBase*>(property->material);
                            const auto& color = material->specularColor;
                            return std::array{ color.r, color.g, color.b, material->specularColorScale, material->smoothness, material->fresnelPower };
                        };
                        if (!property->material) {
                            return {};
                        }
                        return [data, property, valuesOf, before = valuesOf()](const Call&, EffectTally& a_tally) {
                            a_tally.check(isA(property->material, "BSLightingShaderMaterialBase"), "the material is of another kind");
                            const auto& color = data->specularColor;
                            const std::array wanted{ color.r, color.g, color.b, data->specularMult, data->smoothness, data->fresnelPower_ShaderDataEntry };
                            const auto now = valuesOf();
                            for (std::size_t i = 0; i < wanted.size(); ++i) {
                                a_tally.became(std::format("value {}", i), before[i], now[i], wanted[i]);
                            }
                        };
                    }),
            };
        }

        std::vector<re::EffectRow> decalRows()
        {
            return {
                row("DrawWorld::AddVisibleDecal",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        // the query's second member is the frame's list
                        const auto* list = at<RE::BSScrapArray<RE::BSDeferredDecal::BSDFDecal*>*>(arg<void>(a_call, 0), 8);
                        const auto* decal = arg<RE::BSDeferredDecal::BSDFDecal>(a_call, 1);
                        return [list, decal, before = list->size()](const Call&, EffectTally& a_tally) {
                            const bool isIn = std::ranges::find(*list, decal) != list->end();
                            a_tally.check(list->size() == before + (isIn ? 1U : 0U), "the list didn't grow by the one decal");
                            if (isIn) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("DrawWorld::RenderDeferredDecals",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto firsts = [list = arg<RE::BSScrapArray<RE::BSDeferredDecal::BSDFDecal*>>(a_call, 0)] {
                            return std::ranges::count_if(*list, [](const auto* a_decal) {
                                return a_decal->firstInstance;
                            });
                        };
                        return [firsts, before = firsts(), groups = static_cast<std::ptrdiff_t>(a_call.args[1] & 0xFFFFFFFF)](const Call&, EffectTally& a_tally) {
                            a_tally.check(before == groups, "the number of groups isn't how many decals begin one");
                            a_tally.became("the decals marked as the first of a group", before, firsts(), std::ptrdiff_t{ 0 });
                        };
                    }),
            };
        }

#ifdef ENABLE_FALLOUT_VR
        std::vector<re::EffectRow> vrRows()
        {
            return {
                row("BSShaderUtil::SceneRenderState::SceneRenderState",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        return [camera = arg<void>(a_call, 1), accumulator = arg<void>(a_call, 2)](const Call& a_done, EffectTally& a_tally) {
                            const auto* state = arg<RE::BSShaderUtil::SceneRenderState>(a_done, 0);
                            a_tally.check(state->camera == camera && state->accumulator == accumulator, "it doesn't hold its camera and its accumulator");
                            a_tally.check(!state->vertexShader && !state->pixelShader && !state->shader && !state->material, "it starts with a shader or a material");
                            if (camera && accumulator) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSShaderAccumulator::ctorVR",
                    Needs::Check,
                    [](const Call&) -> Judge {
                        return [](const Call& a_done, EffectTally& a_tally) {
                            const auto* made = arg<RE::BSShaderAccumulator>(a_done, 0);
                            a_tally.check(a_done.result == a_done.args[0] && isA(made, "BSShaderAccumulator"), "what it made isn't an accumulator");
                            a_tally.check(isNear(made->percentSunOccludedStored, 1.0F) && made->sunPixelCount == 0 && made->staticShadowCasters.empty(),
                                "its members don't start as the constructor sets them");
                        };
                    }),
                row("BSShaderAccumulator::ClearRenderPasses",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto passes = [accumulator = arg<RE::BSShaderAccumulator>(a_call, 0)] {
                            std::size_t all = 0;
                            for (const auto& group : accumulator->groups) {
                                for (const auto& list : group.passes) {
                                    all += list.size();
                                }
                            }
                            return all;
                        };
                        return [passes, before = passes()](const Call&, EffectTally& a_tally) {
                            a_tally.became("the passes of all groups", before, passes(), std::size_t{ 0 });
                        };
                    }),
                row("BSShaderAccumulator::MakeSortedGroupBatch",
                    Needs::Check,
                    [](const Call& a_call) -> Judge {
                        const auto* accumulator = arg<RE::BSShaderAccumulator>(a_call, 0);
                        const auto group = a_call.args[2] & 0xFF;
                        return [accumulator, group, out = arg<void*>(a_call, 1)](const Call& a_done, EffectTally& a_tally) {
                            a_tally.check(a_done.result == reinterpret_cast<std::uint64_t>(out) && *out, "it gives no batch");
                            // the batch keeps the group's sorted passes at 3D0
                            a_tally.check(*out && at<void*>(*out, 0x3D0) == accumulator->groups[group].sortedPasses, "the batch isn't made of that group's passes");
                        };
                    }),
                row("BSGraphics::Renderer::SetupDynamicTriShape",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* shape = arg<void>(a_call, 0);
                        // the frame the shape was last copied in, against the renderer's own count
                        return [shape, before = at<std::uint32_t>(shape, 0x1B4)](const Call&, EffectTally& a_tally) {
                            a_tally.became("the frame of the last copy", before, at<std::uint32_t>(shape, 0x1B4), RE::BSGraphics::State::GetSingleton()->frameCount);
                        };
                    }),
            };
        }
#endif

        re::EffectWatches& watches()
        {
            static re::EffectWatches all(joined({
                cameraRows(),
                stateRows(),
                geometryRows(),
                decalRows(),
#ifdef ENABLE_FALLOUT_VR
                vrRows(),
#endif
            }));
            return all;
        }

        /**
         * ResetZPrePass sets the six counts of the depth pass to 0. Each gets a number of its own first, and the frame's go back after.
         */
        void resetsDepthPass(Tally& a_tally)
        {
            const std::span<std::uint32_t, 6> counts{ &RE::BSGraphics::GetZPrePassDrawCount(), 6 };
            std::array<std::uint32_t, 6> before{};
            std::ranges::copy(counts, before.begin());
            for (std::uint32_t i = 0; i < counts.size(); ++i) {
                counts[i] = 11 + i;
            }
            RE::BSGraphics::Renderer::GetSingleton()->ResetZPrePass();
            const bool cleared = std::ranges::count(counts, 0U) == 6;
            std::ranges::copy(before, counts.begin());
            a_tally.check("BSGraphics::Renderer::ResetZPrePass", cleared, [] {
                return "a count of the depth pass isn't 0 after it";
            });
            // the reset clears it with the others, so it is one of the pass's counts
            a_tally.check("BSGraphics::GetZPrePassDrawCount", cleared);
        }

        /**
         * ResetToBaseData puts the base data that is in force into the frame's own, with the manager's motion blur, and takes the other depth
         * of field off. VR keeps the frame's data elsewhere, so there only the last is looked at.
         */
        void resetsImageSpace(Tally& a_tally)
        {
            auto* manager = RE::ImageSpaceManager::GetSingleton();
            const Swapped bokeh(manager->useBokehDepthOfField, true);
#ifdef ENABLE_FALLOUT_VR
            manager->ResetToBaseData();
            const bool holds = !manager->useBokehDepthOfField;
#else
            const Swapped blur(manager->motionBlurIntensity, 0.4375F);
            const auto* base = manager->overRideBaseData ? manager->overRideBaseData : manager->baseData;
            std::array<std::byte, sizeof(manager->currentEOFData)> kept{};
            std::memcpy(kept.data(), &manager->currentEOFData, kept.size());
            // the first number of the frame's data, which the reset takes from the base
            reinterpret_cast<float&>(manager->currentEOFData) += 7.0F;
            manager->ResetToBaseData();
            constexpr std::size_t MOTION_BLUR = 0xA4;
            const bool holds = !manager->useBokehDepthOfField && isNear(at<float>(&manager->currentEOFData, 0), at<float>(base, 0)) &&
                               isNear(at<float>(&manager->currentEOFData, MOTION_BLUR), 0.4375F);
            std::memcpy(&manager->currentEOFData, kept.data(), kept.size());
#endif
            a_tally.check("ImageSpaceManager::ResetToBaseData", holds);
        }

        /**
         * A camera's frustums: VR has one for each eye.
         */
        std::span<RE::NiFrustum> frustumsOf(RE::NiCamera& a_camera)
        {
#ifdef ENABLE_FALLOUT_VR
            return { a_camera.viewFrustum, a_camera.viewFrustum ? a_camera.viewFrustums.size() : 0 };
#else
            return { &a_camera.viewFrustum, 1 };
#endif
        }

        /**
         * SetCameraFOV shows in the scene graph's member and in its camera's frustum: a wider view is wider by the tangents.
         */
        void setsFieldOfView(Tally& a_tally)
        {
            auto* graph = RE::Main::GetWorldRootNode();
            auto* camera = graph ? graph->camera.get() : nullptr;
            const auto frustums = camera ? frustumsOf(*camera) : std::span<RE::NiFrustum>();
            if (frustums.empty()) {
                return;
            }
            const float before = graph->currentFOV;
            const std::vector<RE::NiFrustum> frame(frustums.begin(), frustums.end());
            const auto port = camera->port;
            const auto widthAt = [&](const float a_degrees) {
                RE::BSShaderUtil::SetCameraFOV(graph, a_degrees, true, nullptr, false);
                a_tally.check("BSShaderUtil::SetCameraFOV", isNear(graph->currentFOV, a_degrees, 1e-3F), [&] {
                    return std::format("the scene graph's field of view is {}, not {}", graph->currentFOV, a_degrees);
                });
                return frustums[0].right;
            };
            const float narrow = widthAt(40.0F);
            const float wide = widthAt(90.0F);
            // tan(45) over tan(20)
            a_tally.check("BSShaderUtil::SetCameraFOV", isNear(wide / narrow, 2.7475F, 0.01F), [&] {
                return std::format("90 degrees are {} times as wide as 40", wide / narrow);
            });
            RE::BSShaderUtil::SetCameraFOV(graph, before, true, nullptr, false);
            std::ranges::copy(frame, frustums.begin());
            camera->port = port;
        }

#ifndef ENABLE_FALLOUT_VR
        /**
         * SetLUTData copies what it is given into the manager's own. The frame's lookup textures go back by the same call.
         */
        void setsLookupTextures(Tally& a_tally)
        {
            auto* manager = RE::ImageSpaceManager::GetSingleton();
            const auto before = manager->lutData;
            auto given = before;
            for (std::size_t i = 0; i < 4; ++i) {
                given.weight[i] = 0.0625F * static_cast<float>(i + 1);
            }
            manager->SetLUTData(&given);
            bool holds = true;
            for (std::size_t i = 0; i < 4; ++i) {
                holds = holds && isNear(manager->lutData.weight[i], given.weight[i]) && manager->lutData.filename[i] == given.filename[i];
            }
            manager->SetLUTData(nullptr);
            const bool keeps = isNear(manager->lutData.weight[3], 0.25F);
            manager->SetLUTData(&before);
            a_tally.check("ImageSpaceManager::SetLUTData", holds && keeps);
        }
#endif

        /**
         * SetCameraViewPort shows in the view the frame draws with: a rectangle with four different sides and two depths. The frame's own go
         * back by the same call.
         */
        std::optional<std::string> setsViewPort(const f4cf::render::DrawFrame&)
        {
            const auto* view = currentView();
            if (!view) {
                return "there is no view to draw with";
            }
            auto* state = RE::BSGraphics::State::GetSingleton();
            const auto rect = view->viewPort;
            const auto depth = view->viewDepthRange;
            RE::NiRect<float> given = rect;
            given.left = 0.125F;
            given.right = 0.75F;
            given.top = 0.875F;
            given.bottom = 0.25F;
            state->SetCameraViewPort(&given, 0.0625F, 0.9375F);
            const bool holds = sameRect(view->viewPort, given) && isNear(view->viewDepthRange.x, 0.0625F) && isNear(view->viewDepthRange.y, 0.9375F);
            state->SetCameraViewPort(&rect, depth.x, depth.y);
            if (!holds) {
                return "the view doesn't have the rectangle and the depths it was given";
            }
            return std::nullopt;
        }

        Step callThem(Context& ctx)
        {
            Tally tally;
            resetsDepthPass(tally);
            resetsImageSpace(tally);
            setsFieldOfView(tally);
#ifndef ENABLE_FALLOUT_VR
            setsLookupTextures(tally);
#endif
            return tally.result(ctx);
        }

        REBENCH_PROBE("R39", "render-calls", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "the depth pass's counts, the image space's base data and the field of view, each set to something else, called, and put back",
            },
            callThem);

        REBENCH_PROBE("R39", "render-viewport", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "BSGraphics::State::SetCameraViewPort in the frame's draw: the view gets the rectangle and the depths",
            },
            [](Context& ctx) -> Step {
                return re::runInDrawPass(ctx, setsViewPort);
            });

        REBENCH_PROBE("R39", "render-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls of the renderer's and shaders' functions changed, from the start of each call to its return",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& ctx) -> Step {
                return watches().judge(ctx);
            });
    }
}
