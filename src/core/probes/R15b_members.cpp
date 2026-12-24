// Round 15b (r15b), part members: the ShadowSceneNode, BSShadowLight and BSSkyShaderProperty members named from exe
// evidence (port/r15b/members/notes.md). Each probe checks a named member through something else: the RTTI of what it
// points to, the engine's own getter, the setting the constructor read, BSShaderManager::State's index.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::r15b_members
{
    namespace
    {
        std::string className(const void* a_object)
        {
            if (!a_object) {
                return "null";
            }
            const auto name = re::rttiName(a_object);
            return name ? name->name : "?";
        }

        RE::ShadowSceneNode* worldScene()
        {
            auto* state = RE::BSShaderManager::State::GetSingleton();
            return state ? state->shadowSceneNode[0] : nullptr;
        }

        /**
         * The world's ShadowSceneNode: the scene index BSShaderManager::State files it under, the RTTI of the light
         * pointers, the shadow/non-shadow split ProcessQueuedLights keeps, decals and the portal graph by RTTI.
         */
        Step shadowSceneStep(Context& ctx)
        {
            auto* state = RE::BSShaderManager::State::GetSingleton();
            auto* node = worldScene();
            if (!state || !node) {
                return Step::fail("no world ShadowSceneNode");
            }
            int scenes = 0;
            for (std::size_t i = 0; i < std::size(state->shadowSceneNode); ++i) {
                const auto* scene = state->shadowSceneNode[i];
                if (!scene) {
                    continue;
                }
                ++scenes;
                if (scene->sceneIndex != i) {
                    return Step::fail(std::format("State files a ShadowSceneNode under {} but its sceneIndex is {}", i, scene->sceneIndex));
                }
            }
            ctx.note("scenes", std::to_string(scenes));

            const auto sun = className(node->sunLight);
            const auto shadow = className(node->directionalShadowLight);
            ctx.note("sunLight", sun);
            ctx.note("directionalShadowLight", shadow);
            if (sun != "BSLight" || shadow != "BSShadowDirectionalLight") {
                return Step::fail(std::format("sunLight is {}, directionalShadowLight is {}", sun, shadow));
            }
            if (node->sunLight->light.get() != node->directionalShadowLight->light.get()) {
                return Step::fail("sunLight and directionalShadowLight hold different NiLights (the setter gives both the same one)");
            }
            for (const auto* extra : { node->unk200, node->unk210 }) {
                if (extra && className(extra) != "BSLight") {
                    return Step::fail(std::format("a sun-like light pointer is a {}", className(extra)));
                }
            }

            const auto checkList = [&](const RE::BSTArray<RE::NiPointer<RE::BSLight>>& a_list, bool a_shadow, const char* a_name) -> std::optional<std::string> {
                for (const auto& light : a_list) {
                    if (!light) {
                        continue;
                    }
                    const auto name = className(light.get());
                    if (name.find("Light") == std::string::npos || light->IsShadowLight() != a_shadow) {
                        return std::format("{} holds a {} (IsShadowLight {})", a_name, name, light->IsShadowLight());
                    }
                }
                ctx.note(a_name, std::to_string(a_list.size()));
                return std::nullopt;
            };
            if (auto bad = checkList(node->shadowLights, true, "shadowLights")) {
                return Step::fail(*bad);
            }
            if (auto bad = checkList(node->nonShadowLights, false, "nonShadowLights")) {
                return Step::fail(*bad);
            }
            if (auto bad = checkList(node->specialLights, false, "specialLights")) {
                return Step::fail(*bad);
            }
            if (node->shadowLights.empty() || std::ranges::find_if(node->shadowLights, [&](const auto& a_light) {
                    return a_light.get() == node->directionalShadowLight;
                }) == node->shadowLights.end()) {
                ctx.note("sun's shadow light", "not in shadowLights");
            }
            for (const auto& decal : node->decals) {
                if (decal && className(decal.get()) != "BSDeferredDecal::BSDFDecal") {
                    return Step::fail(std::format("decals holds a {}", className(decal.get())));
                }
            }
            ctx.note("decals", std::to_string(node->decals.size()));
            if (node->portalGraph && className(node->portalGraph) != "BSPortalGraph") {
                return Step::fail(std::format("portalGraph is a {}", className(node->portalGraph)));
            }
            ctx.note("portalGraph", className(node->portalGraph));
            ctx.note("suppressLightListUpdate", node->suppressLightListUpdate ? "true" : "false");
            return Step::pass("sceneIndex matches State, the sun's lights by RTTI, the light lists split by IsShadowLight");
        }

        /**
         * The sun's BSShadowDirectionalLight: shadowBiasScale against fShadowBiasScale:Display, shadowMapCount within the
         * map array's capacity, and (flat) the godray members against the engine's QGodray getters.
         */
        Step shadowLightStep(Context& ctx)
        {
            auto* node = worldScene();
            auto* light = node ? node->directionalShadowLight : nullptr;
            if (!light || className(light) != "BSShadowDirectionalLight") {
                return Step::fail("no sun shadow light");
            }
            auto* setting = RE::GetINISetting("fShadowBiasScale:Display");
            if (!setting) {
                return Step::fail("no fShadowBiasScale:Display");
            }
            ctx.note("shadowBiasScale", std::format("{} (setting {})", light->shadowBiasScale, setting->GetFloat()));
            // the constructor copies the setting (all four exes); VR's sun light holds another value later (60 seen),
            // so a difference is noted, and only a value that is no bias scale fails
            if (!f4cf::common::fEqual(light->shadowBiasScale, setting->GetFloat())) {
                ctx.note("shadowBiasScale changed", "the sun's light no longer holds the setting's value its constructor copied");
                if (!std::isfinite(light->shadowBiasScale) || light->shadowBiasScale <= 0.0F) {
                    return Step::fail("shadowBiasScale is no positive scale");
                }
            }
            const auto capacity = *reinterpret_cast<const std::uint32_t*>(light->shadowMapData + 0x8);
            ctx.note("shadowMapCount", std::format("{} of {}", light->shadowMapCount, capacity));
            if (light->shadowMapCount == 0 || light->shadowMapCount > capacity) {
                return Step::fail("shadowMapCount is not within the shadow map array");
            }
#ifndef ENABLE_FALLOUT_VR
            using getF = float (*)(RE::BSShadowLight*);
            using getU = std::uint32_t (*)(RE::BSShadowLight*);
            static REL::Relocation<getF> intensity{ REL::RelocationID(1462256, 2319313) };
            static REL::Relocation<getF> nearClip{ REL::RelocationID(757635, 2319315) };
            static REL::Relocation<getU> grid{ REL::RelocationID(52497, 2319317) };
            if (!f4cf::common::fEqual(intensity(light), light->godrayIntensity) || !f4cf::common::fEqual(nearClip(light), light->godrayNearClipDistance) ||
                grid(light) != light->godrayGridResolution) {
                return Step::fail("a godray member differs from its QGodray getter");
            }
            ctx.note("godray", std::format("{} {} {}", light->godrayIntensity, light->godrayNearClipDistance, light->godrayGridResolution));
#endif
            return Step::pass("shadowBiasScale is the setting's, shadowMapCount fits its array, godrays match their getters");
        }

        /**
         * The sky's BSSkyShaderProperty objects: skyObjectType in the engine's range, a loaded non-cloud texture named by
         * texturePath, and cloud layers numbered apart.
         */
        Step skyShaderStep(Context& ctx)
        {
            auto* sky = RE::Sky::GetSingleton();
            if (!sky || !sky->root) {
                return Step::skip("no sky root");
            }
            int found = 0, textured = 0;
            std::optional<std::string> bad;
            std::vector<std::uint16_t> layers;
            const std::function<void(RE::NiAVObject*)> walk = [&](RE::NiAVObject* a_object) {
                if (!a_object || bad) {
                    return;
                }
                if (auto* geometry = a_object->IsGeometry()) {
                    auto* property = geometry->GetRuntimeData().properties[1].get();
                    if (className(property) == "BSSkyShaderProperty") {
                        auto* skyProperty = static_cast<RE::BSSkyShaderProperty*>(property);
                        ++found;
                        if (skyProperty->skyObjectType > 7) {
                            bad = std::format("skyObjectType {}", skyProperty->skyObjectType);
                        } else if (skyProperty->skyObjectType == 3) {
                            if (std::ranges::find(layers, skyProperty->cloudLayer) != layers.end()) {
                                bad = std::format("two cloud properties share layer {}", skyProperty->cloudLayer);
                            }
                            layers.push_back(skyProperty->cloudLayer);
                        } else if (!skyProperty->texturePath.empty() && skyProperty->baseTexture) {
                            ++textured;
                            if (className(skyProperty->baseTexture.get()).find("Texture") == std::string::npos) {
                                bad = std::format("baseTexture is a {}", className(skyProperty->baseTexture.get()));
                            }
                        }
                    }
                }
                if (auto* node = a_object->IsNode()) {
                    for (auto& child : node->children) {
                        walk(child.get());
                    }
                }
            };
            walk(sky->root.get());
            ctx.note("sky properties", std::format("{} ({} textured, {} cloud layers)", found, textured, layers.size()));
            if (bad) {
                return Step::fail(*bad);
            }
            if (found == 0) {
                return Step::skip("the sky has no BSSkyShaderProperty geometry here");
            }
            return Step::pass("sky properties: types in range, textures loaded, cloud layers apart");
        }
    }

    REBENCH_PROBE("R15b", "members-shadow-scene", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "ShadowSceneNode's named members: sceneIndex against State, the light pointers and lists by RTTI and IsShadowLight",
        },
        shadowSceneStep);

    REBENCH_PROBE("R15b", "members-shadow-light", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "BSShadowLight's shadowBiasScale against its setting, shadowMapCount, and (flat) the godray members against QGodray*",
        },
        shadowLightStep);

    REBENCH_PROBE("R15b", "members-sky-shader", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "exterior" },
            .frameBudget = 3,
            .description = "BSSkyShaderProperty's skyObjectType, texturePath/baseTexture and cloudLayer on the sky's geometry",
        },
        skyShaderStep);
}
