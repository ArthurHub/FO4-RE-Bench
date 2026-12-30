// What the engine's own calls change in shapes, their clones, and what they are drawn with.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSTextureSet.h"
#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSShaderMaterial.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/NetImmerse/NiNode.h"
#include "RE/NetImmerse/NiParticleSystem.h"
#include "RE/NetImmerse/NiTimeController.h"

#include "core/probes/R42_common.h"

namespace re_bench::probe::r42
{
    namespace
    {
        // ---- clones

        Rows cloneRows()
        {
            return {
                row("BSGeometry::CopyMembers",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* target = arg<RE::BSGeometry>(a_call, 1);
                        return [target, before = target->GetRuntimeData().vertexDesc.desc](const Call& a_done, EffectTally& a_tally) {
                            const auto& from = arg<RE::BSGeometry>(a_done, 0)->GetRuntimeData();
                            const auto& to = target->GetRuntimeData();
                            a_tally.check(to.vertexDesc.desc == from.vertexDesc.desc && isNear(to.modelBound.center, from.modelBound.center) &&
                                              isNear(to.modelBound.fRadius, from.modelBound.fRadius),
                                "the clone has another vertex layout or bound");
                            // the skin comes later, when the whole tree is cloned
                            a_tally.check((to.properties[1] != nullptr) == (from.properties[1] != nullptr), "the clone lacks the shader property, or has one too many");
                            if (before != to.vertexDesc.desc) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSTriShape::CopyMembers",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* target = arg<RE::BSTriShape>(a_call, 1);
                        return [target, before = target->GetTriShapeRuntimeData().numTriangles](const Call& a_done, EffectTally& a_tally) {
                            const auto& from = arg<RE::BSTriShape>(a_done, 0)->GetTriShapeRuntimeData();
                            const auto& to = target->GetTriShapeRuntimeData();
                            a_tally.check(to.numTriangles == from.numTriangles && to.numVertices == from.numVertices, [&] {
                                return std::format("the clone has {} triangles of {} vertices, not {} of {}", to.numTriangles, to.numVertices, from.numTriangles, from.numVertices);
                            });
                            if (before != to.numTriangles) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSShaderProperty::CopyMembers",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* target = arg<RE::BSShaderProperty>(a_call, 1);
                        return [target, before = target->flags.underlying()](const Call& a_done, EffectTally& a_tally) {
                            const auto* from = arg<RE::BSShaderProperty>(a_done, 0);
                            a_tally.check(target->flags.underlying() == from->flags.underlying() && isNear(target->alpha, from->alpha), [&] {
                                return std::format("the clone's flags are {:#x}, not {:#x}, or its alpha another", target->flags.underlying(), from->flags.underlying());
                            });
                            a_tally.check((target->material != nullptr) == (from->material != nullptr) && target->lastRenderPassState == 0x7FFFFFFF,
                                "the clone has no material, or doesn't ask for new passes");
                            if (before != target->flags.underlying()) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("NiTimeController::CopyMembers",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* target = arg<RE::NiTimeController>(a_call, 1);
                        return [target, before = target->hiKeyTime](const Call& a_done, EffectTally& a_tally) {
                            const auto* from = arg<RE::NiTimeController>(a_done, 0);
                            a_tally.check(at<std::uint16_t>(target, 0x10) == at<std::uint16_t>(from, 0x10) && isNear(target->frequency, from->frequency) &&
                                              isNear(target->phase, from->phase),
                                "the clone has other flags, or another frequency or phase");
                            // times that were never set are the largest number or its negative
                            a_tally.check(std::memcmp(&target->loKeyTime, &from->loKeyTime, sizeof(float) * 2) == 0, [&] {
                                return std::format("the clone runs from {} to {}, not from {} to {}", target->loKeyTime, target->hiKeyTime, from->loKeyTime, from->hiKeyTime);
                            });
                            if (differs(before, target->hiKeyTime)) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ---- shapes and what they are drawn with

        /**
         * The first lighting shader under an object that takes its emittance from outside, or null.
         */
        const RE::BSLightingShaderProperty* emittingUnder(RE::NiAVObject* a_object)
        {
            if (!a_object) {
                return nullptr;
            }
            if (auto* geometry = a_object->IsGeometry()) {
                const auto* shader = static_cast<const RE::BSShaderProperty*>(geometry->GetRuntimeData().properties[1].get());
                const bool emits = shader && shader->flags.any(RE::BSShaderProperty::EShaderPropertyFlag::kExternalEmittance) && className(shader) == "BSLightingShaderProperty";
                return emits ? static_cast<const RE::BSLightingShaderProperty*>(shader) : nullptr;
            }
            if (const auto* node = a_object->IsNode()) {
                for (const auto& child : node->children) {
                    if (const auto* found = emittingUnder(child.get())) {
                        return found;
                    }
                }
            }
            return nullptr;
        }

        using LightData = RE::BSShaderPropertyLightData;

        bool hasLight(const LightData* a_data, const RE::BSLight* a_light)
        {
            for (const auto* light : a_data->lightList) {
                if (light == a_light) {
                    return true;
                }
            }
            return false;
        }

        /**
         * Some values of a material file, from its start, its middle and its end. VR alone lacks the seven tessellation values before
         * the last two.
         */
        std::array<std::uint32_t, 9> sample(const RE::BSShaderData* a_data)
        {
            const std::array<std::size_t, 9> places{ 0x0C, 0x18, 0x1C, 0x28, 0x60, 0x7C, 0xBC, vrOffset(0x17C, 0x194), vrOffset(0x190, 0x1A8) };
            std::array<std::uint32_t, 9> values{};
            for (std::size_t i = 0; i < places.size(); ++i) {
                values[i] = at<std::uint32_t>(a_data, places[i]);
            }
            return values;
        }

        Rows shapeRows()
        {
            return {
                row("BSDynamicTriShape::SetDynamicDataSize",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* shape = arg<RE::BSDynamicTriShape>(a_call, 0);
                        const std::size_t own = REL::Module::IsVR() ? 0x1B0 : 0x170;
                        return [shape, own, before = at<std::uint32_t>(shape, own)](const Call& a_done, EffectTally& a_tally) {
                            a_tally.became("the size of the shape's own vertices", before, std::uint32_t{ at<std::uint32_t>(shape, own) }, number<std::uint32_t>(a_done, 1));
                            a_tally.check(at<const void*>(shape, own + 0x10) != nullptr, "the shape has no memory for them");
                        };
                    }),
                row("NiParticleSystem::UpdateSystemTransform",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* system = arg<RE::NiAVObject>(a_call, 0);
                        // bit 45 of the flags and a collision object place an object in other ways
                        if (system->collisionObject || (system->GetFlags() >> 45 & 1) != 0) {
                            return {};
                        }
                        return [system, before = system->world.translate](const Call&, EffectTally& a_tally) {
                            const bool inWorld = at<bool>(system, REL::Module::IsVR() ? 0x1EE : 0x19E);
                            if (inWorld) {
                                const float scale = system->local.scale * (system->parent ? system->parent->world.scale : 1.0F);
                                a_tally.check(isNear(system->world.translate, RE::NiPoint3{}) && isNear(system->world.scale, scale), [&] {
                                    return std::format("a system of the world's space is at {} with the scale {:.3f}", text(system->world.translate), system->world.scale);
                                });
                            } else if (system->parent) {
                                const auto wanted = (system->parent->world * system->local).translate;
                                a_tally.check(isNear(system->world.translate, wanted, 0.5F), [&] {
                                    return std::format("it is at {}, not at {}", text(system->world.translate), text(wanted));
                                });
                                if (!isNear(before, system->world.translate)) {
                                    a_tally.changed();
                                }
                            }
                        };
                    }),
                row("BSShaderManager::SetExternalEmittanceRecurse",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* shader = emittingUnder(arg<RE::NiAVObject>(a_call, 0));
                        if (!shader) {
                            return {};
                        }
                        return [shader, before = static_cast<const void*>(shader->emitColor)](const Call& a_done, EffectTally& a_tally) {
                            const void* now = shader->emitColor;
                            const void* wanted = arg<RE::NiColor>(a_done, 1);
                            a_tally.became("where the first emitting shape reads its color", before, now, wanted);
                        };
                    }),
                row("BSEffectShaderMaterial::LoadTextures",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* material = arg<RE::BSEffectShaderMaterial>(a_call, 0);
                        return [material, before = material->baseTexture.get()](const Call&, EffectTally& a_tally) {
                            const auto* now = material->baseTexture.get();
                            // a file that isn't there leaves the material as it was
                            if (before != now) {
                                a_tally.check(now && !material->baseTextureName.empty(), "a material without a texture's name gets one, or none at all");
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSShaderPropertyLightData::AttachLight",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* data = arg<LightData>(a_call, 0);
                        const auto* light = arg<RE::BSLight>(a_call, 1);
                        return [data, light, had = hasLight(data, light)](const Call&, EffectTally& a_tally) {
                            a_tally.check(hasLight(data, light), "the light isn't in the list");
                            if (!had) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSShaderData::CopyTemplateData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* data = arg<RE::BSShaderData>(a_call, 0);
                        return [data, before = sample(data)](const Call& a_done, EffectTally& a_tally) {
                            const auto now = sample(data);
                            a_tally.check(now == sample(arg<RE::BSShaderData>(a_done, 1)), "one of the nine values looked at isn't the source's");
                            if (before != now) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSShaderData::SetupEffectShaderProperty",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* property = arg<RE::BSShaderProperty>(a_call, 1);
                        if (!property->material) {
                            return {};
                        }
                        const auto* material = static_cast<const RE::BSEffectShaderMaterial*>(property->material);
                        const auto looks = [](const RE::BSEffectShaderMaterial* a_material) {
                            return std::array{ a_material->falloffStartAngle,
                                a_material->baseColor.r,
                                a_material->baseColor.b,
                                a_material->baseColor.a,
                                a_material->baseColorScale,
                                a_material->softDepth };
                        };
                        return [property, material, looks, before = looks(material)](const Call& a_done, EffectTally& a_tally) {
                            const auto* data = arg<RE::BSShaderData>(a_done, 0);
                            const auto* now = static_cast<const RE::BSEffectShaderMaterial*>(property->material);
                            const auto same = [&](const float a_value, const std::size_t a_place) {
                                return isNear(a_value, at<float>(data, a_place));
                            };
                            a_tally.check(same(now->falloffStartAngle, vrOffset(0x17C, 0x194)) && same(now->baseColor.r, 0x1C) && same(now->baseColor.b, 0x24) &&
                                              same(now->baseColor.a, 0x60) && same(now->baseColorScale, 0x28) && same(now->softDepth, vrOffset(0x190, 0x1A8)),
                                "the material has another falloff, color, strength or soft depth than the file's");
                            if (now != material || !std::ranges::equal(before, looks(now), [](const float a_one, const float a_other) {
                                    return isNear(a_one, a_other, 1e-5F);
                                })) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("Precipitation::CreatePrecip",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* place = arg<RE::NiPointer<RE::BSGeometry>>(a_call, 0);
                        return [place, before = place->get()](const Call& a_done, EffectTally& a_tally) {
                            const auto* made = place->get();
                            a_tally.check(made && made->parent, "there is no geometry, or it hangs under nothing");
                            a_tally.check(*arg<float>(a_done, 3) > 0.0F, "the last value isn't above 0");
                            if (made && made != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSRenderPass::SetLights",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* pass = arg<RE::BSRenderPass>(a_call, 0);
                        const auto count = number<std::uint8_t>(a_call, 1);
                        const auto* lights = arg<RE::BSLight*>(a_call, 2);
                        std::vector<const RE::BSLight*> wanted;
                        for (std::size_t i = 0; lights && i < count; ++i) {
                            wanted.push_back(lights[i]);
                        }
                        return [pass, before = pass->numLights, wanted = std::move(wanted)](const Call&, EffectTally& a_tally) {
                            bool same = pass->numLights == wanted.size();
                            for (std::size_t i = 0; same && i < wanted.size(); ++i) {
                                same = pass->sceneLights[i] == wanted[i];
                            }
                            a_tally.check(same, [&] {
                                return std::format("the pass has {} lights, or others than the {} it is given", pass->numLights, wanted.size());
                            });
                            if (before != pass->numLights) {
                                a_tally.changed();
                            }
                        };
                    }),
#ifdef ENABLE_FALLOUT_VR
                row("BSRenderPass::ctorVR", Needs::Change, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* pass = reinterpret_cast<const RE::BSRenderPass*>(a_done.result);
                    const bool holds = pass->shader == arg<RE::BSShader>(a_done, 1) && pass->shaderProperty == arg<RE::BSShaderProperty>(a_done, 2) &&
                                       pass->technique == number<std::uint32_t>(a_done, 3) && pass->unk4C == number<std::uint8_t>(a_done, 4) &&
                                       pass->geometry == arg<RE::BSGeometry>(a_done, 5) && pass->numLights == number<std::uint8_t>(a_done, 6);
                    a_tally.check(holds, "the pass has another shader, property, technique, geometry or number of lights than it is given");
                    const auto* lights = arg<RE::BSLight*>(a_done, 7);
                    a_tally.check(pass->numLights == 0 || pass->sceneLights[pass->numLights - 1] == lights[pass->numLights - 1], "its last light isn't the last it is given");
                    a_tally.changed();
                })),
#endif
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all(together(cloneRows, shapeRows));
            return all;
        }

        REBENCH_PROBE("R42", "shape-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls change in shapes, their clones, their materials and lights: run it after a walk through a town and in rain",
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
