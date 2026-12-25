// Round 22 (r22), rendering: settings, tables, lights and the image space effects, each read through a new binding and
// compared with something else: the object's own class, D3D11's description of a state, a setting's name, a list the
// scene keeps. What a probe changes it puts back in the same step.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/DrawPass.h"

namespace re_bench::probe::r22_render_reads
{
    namespace
    {
        using d_common::className;

        /**
         * Collects what is wrong; a probe fails with all of it.
         */
        struct Findings
        {
            std::string wrong;

            void check(const bool a_holds, const std::string_view a_what)
            {
                if (!a_holds && wrong.size() < 2000) {
                    wrong += std::format("{}{}", wrong.empty() ? "" : "; ", a_what);
                }
            }

            [[nodiscard]] Step answer(std::string a_pass) const
            {
                return wrong.empty() ? Step::pass(std::move(a_pass)) : Step::fail(wrong);
            }
        };

        bool isNear(const float a_left, const float a_right, const float a_tolerance = 0.001F)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        std::string text(const RE::NiPoint3& a_point)
        {
            return std::format("({:.2f}, {:.2f}, {:.2f})", a_point.x, a_point.y, a_point.z);
        }

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        /**
         * The world's scene of lights, or null.
         */
        RE::ShadowSceneNode* scene()
        {
            auto* node = RE::BSShaderManager::State::GetSingleton()->shadowSceneNode[0];
            return className(node) == "ShadowSceneNode" ? node : nullptr;
        }

        float number(const RE::Setting& a_setting)
        {
            switch (a_setting.GetType()) {
            case RE::Setting::SETTING_TYPE::kFloat:
                return a_setting.GetFloat();
            case RE::Setting::SETTING_TYPE::kInt:
                return static_cast<float>(a_setting.GetInt());
            case RE::Setting::SETTING_TYPE::kUInt:
                return static_cast<float>(a_setting.GetUInt());
            case RE::Setting::SETTING_TYPE::kBinary:
                return a_setting.GetBinary() ? 1.0F : 0.0F;
            default:
                return 0.0F;
            }
        }

        using Named = std::pair<RE::Setting*, std::string_view>;

        /**
         * The settings of the shadows, the tiled lights, the god rays and the precomputed visibility that this game has.
         */
        std::vector<Named> settings()
        {
            namespace S = RE::ShadowSettings;
            std::vector<Named> all{
                { S::GetShadowMapResolution(), "iShadowMapResolution" },
                { S::GetDirShadowSplits(), "iDirShadowSplits" },
                { S::GetDirShadowDistance(), "fDirShadowDistance" },
                { S::GetShadowDistance(), "fShadowDistance" },
                { S::GetBlendSplitDirShadow(), "fBlendSplitDirShadow" },
                { S::GetShadowBiasScale(), "fShadowBiasScale" },
                { S::GetShadowFilter(), "uiShadowFilter" },
                { S::GetOrthoShadowFilter(), "uiOrthoShadowFilter" },
                { S::GetLocalShadowMapHalveEveryXUnit(), "flocalShadowMapHalveEveryXUnit" },
                { S::GetMaxFocusShadows(), "iMaxFocusShadows" },
                { S::GetMaxFocusShadowsDialogue(), "iMaxFocusShadowsDialogue" },
                { S::GetMaxFocusShadowMapDistance(), "fMaxFocusShadowMapDistance" },
                { S::GetSunUpdateThreshold(), "fSunUpdateThreshold" },
                { S::GetSunShadowUpdateTime(), "fSunShadowUpdateTime" },
                { S::GetAllowShadowcasterNPCLights(), "bAllowShadowcasterNPCLights" },
                { RE::BSDFTiledLighting::GetEnableSetting(), "bComputeShaderDeferredTiledLighting" },
                { RE::BSDFTiledLighting::GetMinLightsSetting(), "iTiledLightingMinLights" },
                { RE::BSPreCulledObjects::GetUsePreCulledObjects(), "bUsePreCulledObjects" },
            };
            if (REL::Module::IsVR()) {
                all.emplace_back(S::GetUseShadowSplits(), "bUseShadowSplits");
                all.emplace_back(S::GetAllowFocusShadows(), "bVrAllowFocusShadows");
                all.emplace_back(S::GetShadowUpdateFrameDelay(), "iShadowUpdateFrameDelay");
            } else {
                all.emplace_back(S::GetSinglePassDirShadow(), "bSinglePassDirShadow");
                all.emplace_back(S::GetFocusShadowMapDoubleEveryXUnit(), "focusShadowMapDoubleEveryXUnit");
                all.emplace_back(RE::NVGodrays::GetEnableSetting(), "bVolumetricLightingEnable");
                all.emplace_back(RE::NVGodrays::GetQualitySetting(), "iVolumetricLightingQuality");
            }
            return all;
        }

        /**
         * What the renderer works with now, beside the setting it came from: FO4VR keeps its copies in one struct, the
         * flat games as globals.
         */
        void liveValues(Context& ctx, Findings& a_findings)
        {
            namespace S = RE::ShadowSettings;
            const auto size = S::GetLiveShadowMapResolution();
            const auto distance = S::GetLiveShadowDistance();
            const auto squared = S::GetLiveShadowDistanceSquared();
            ctx.note("live: map size / distance / its square / sun distance / blend",
                std::format("{} / {} / {} / {} / {}", size, distance, squared, S::GetLiveDirShadowDistance(), S::GetLiveBlendSplitDirShadow()));
            a_findings.check(size >= 128 && size <= 16384 && (size & (size - 1)) == 0, std::format("the shadow maps' size is {}", size));
            a_findings.check(distance > 0.0F && isNear(squared / (distance * distance), 1.0F), std::format("{} isn't the square of {}", squared, distance));
            a_findings.check(S::GetLiveDirShadowDistance() > 0.0F, "the sun's shadow has no reach");
#ifdef ENABLE_FALLOUT_VR
            static_assert(std::is_same_v<RE::VRShadowSystem, RE::VRRenderSettings>);
            auto& vr = *RE::VRRenderSettings::GetSingleton();
            const std::vector<std::tuple<std::string_view, float, float>> pairs{
                { "map size", static_cast<float>(vr.GetShadowMapResolution()), static_cast<float>(size) },
                { "sun distance", vr.GetDirShadowDistance(), S::GetLiveDirShadowDistance() },
                { "blend", vr.GetBlendSplitDirShadow(), S::GetLiveBlendSplitDirShadow() },
                { "sun threshold", vr.GetSunUpdateThreshold(), number(*S::GetSunUpdateThreshold()) },
                { "sun update time", vr.GetSunShadowUpdateTime(), number(*S::GetSunShadowUpdateTime()) },
                { "shadow filter", static_cast<float>(vr.GetShadowFilter()), number(*S::GetShadowFilter()) },
                { "sun filter", static_cast<float>(vr.GetOrthoShadowFilter()), number(*S::GetOrthoShadowFilter()) },
                { "map halves every", vr.GetLocalShadowMapHalveEveryXUnit(), number(*S::GetLocalShadowMapHalveEveryXUnit()) },
            };
            for (const auto& [name, left, right] : pairs) {
                a_findings.check(isNear(left, right, 0.01F), std::format("the {} is {} in the struct and {} beside it", name, left, right));
            }
            ctx.note("TAA: sharpen / low / high / post sharpen / overlay",
                std::format("{} / {} / {} / {} / {}", vr.GetTAASharpen(), vr.GetTAALowFreq(), vr.GetTAAHighFreq(), vr.GetTAAPostSharpen(), vr.GetTAAPostOverlay()));
            ctx.note("SAO / reflections / subsurface / lens flare",
                std::format("{} / {} / {} / {}",
                    vr.GetSAOEnabled(),
                    vr.GetScreenSpaceReflectionsEnabled(),
                    vr.GetScreenSpaceSubsurfaceScatteringEnabled(),
                    vr.GetLensFlareEnabled()));
            a_findings.check(vr.GetTAASharpen() >= 0.0F && vr.GetTAASharpen() <= 10.0F, "the TAA's sharpening is no such number");
#endif
        }

        Step shadowSettings(Context& ctx)
        {
            Findings findings;
            for (const auto& [setting, name] : settings()) {
                // a key is "<name>:<section>"; the engine's own spelling varies in case
                const auto key = std::string(setting->GetKey());
                const bool matches = key.size() > name.size() && key[name.size()] == ':' && _strnicmp(key.c_str(), name.data(), name.size()) == 0;
                findings.check(matches, std::format("{} is {}", name, key));
                if (matches) {
                    ctx.note(key, std::format("{}", number(*setting)));
                }
            }
            liveValues(ctx, findings);
            if (!REL::Module::IsVR()) {
                const auto quality = RE::NVGodrays::GetQualitySetting()->GetInt();
                const auto* presets = RE::NVGodrays::GetQualityPresets();
                findings.check(quality >= 0 && quality < 4, "the god rays' quality isn't 0 to 3");
                findings.check(presets[1].upsampleFilter == 2 && presets[3].upsampleFilter == 1, "the god rays' presets aren't the exe's");
                const bool allowed = RE::NVGodrays::GetEnableSetting()->GetBinary() && !*RE::NVGodrays::GetRuntimeDisabled();
                ctx.note("god rays: on / allowed", std::format("{} / {}", RE::NVGodrays::IsEnabled(), allowed));
                findings.check(!RE::NVGodrays::IsEnabled() || allowed, "the god rays are on against their setting");
            }
            return findings.answer("every setting has its name, the live values fit each other");
        }

        /**
         * One shadow light: its virtual answers against its class, each map against what the light's functions give.
         */
        void shadowLight(Context& ctx, Findings& a_findings, RE::BSShadowLight& a_light, const std::string& a_which)
        {
            const auto name = className(&a_light);
            const auto maps = a_light.GetShadowMaps();
            ctx.note(a_which, std::format("{}, {} maps, omni {}, casters {}", name, maps.size(), a_light.IsOmniLight(), a_light.GetShadowCasters().size()));
            a_findings.check(a_light.IsDirectionalLight() == (name == "BSShadowDirectionalLight"), a_which + ": IsDirectionalLight is wrong");
            a_findings.check(a_light.IsFrustumLight() == (name == "BSShadowFrustumLight"), a_which + ": IsFrustumLight is wrong");
            a_findings.check(a_light.IsParabolicLight() == (name == "BSShadowParabolicLight"), a_which + ": IsParabolicLight is wrong");
            a_findings.check(maps.size() <= 8, std::format("{} has {} maps", a_which, maps.size()));
            for (std::uint32_t i = 0; i < maps.size() && maps.size() <= 8; ++i) {
                const auto& map = maps[i];
                const auto what = std::format("{} map {}", a_which, i);
                const auto camera = className(map.camera.get());
                const auto accumulator = className(map.accumulator.get());
                ctx.note(what,
                    std::format("{}, {}, target {}, slice {}, texel {:.4f}, [{} {} {} {}]",
                        camera,
                        accumulator,
                        map.depthStencilTarget,
                        map.arraySlice,
                        map.texelSize,
                        map.viewport[0],
                        map.viewport[1],
                        map.viewport[2],
                        map.viewport[3]));
                a_findings.check(!map.camera || camera == "NiCamera", what + "'s camera is a " + camera);
                a_findings.check(!map.accumulator || accumulator == "BSShaderAccumulator", what + "'s accumulator is a " + accumulator);
                a_findings.check(map.depthStencilTarget >= -1 && map.depthStencilTarget < 32, what + " has no depth target");
                a_findings.check(map.texelSize > 0.0F && map.texelSize < 1000.0F, what + "'s texel has no size");
                float matrix[4][4]{};
                a_light.GetProjection(i, matrix);
                a_findings.check(std::memcmp(matrix, map.worldToShadow, sizeof(matrix)) == 0, what + ": GetProjection gives another matrix");
            }
        }

        Step shadowMaps(Context& ctx)
        {
            auto* node = scene();
            if (!node) {
                return Step::fail("the world has no ShadowSceneNode");
            }
            Findings findings;
            auto* sun = node->directionalShadowLight;
            if (sun) {
                shadowLight(ctx, findings, *sun, "sun");
                const auto direction = sun->GetSunDirection();
                const auto splits = sun->GetSplitDistances();
                ctx.note("sun: direction / before / blend", std::format("{} / {} / {:.3f}", text(direction), text(sun->GetPreviousSunDirection()), sun->GetDirectionBlend()));
                ctx.note("sun: splits", std::format("{:.0f} {:.0f} {:.0f} {:.0f}", splits[0], splits[1], splits[2], splits[3]));
                const auto length = direction.Length();
                findings.check(isNear(length, 1.0F, 0.01F) || isNear(length, 0.0F), std::format("the sun's direction is {} long", length));
                findings.check(sun->GetDirectionBlend() >= -0.01F && sun->GetDirectionBlend() <= 1.01F, "the sun's blend isn't 0 to 1");
            }
            std::uint32_t others = 0;
            for (const auto& light : node->shadowLights) {
                if (!light || !light->IsShadowLight() || others >= 12) {
                    continue;
                }
                auto& shadow = static_cast<RE::BSShadowLight&>(*light);
                const auto which = std::format("light {}", others++);
                shadowLight(ctx, findings, shadow, which);
                if (className(&shadow) == "BSShadowFrustumLight") {
                    auto& frustum = static_cast<RE::BSShadowFrustumLight&>(shadow);
                    ctx.note(which + " near / far", std::format("{} / {}", frustum.GetNearClip(), frustum.GetFarClip()));
                    findings.check(&frustum.GetNearClip() == &frustum.nearClip && &frustum.GetFarClip() == &frustum.farClip,
                        which + "'s clip members aren't where their functions read them");
                    findings.check(frustum.GetNearClip() >= 0.0F && frustum.GetNearClip() < 10000.0F, which + "'s near clip is no distance");
                }
            }
            if (!sun && others == 0) {
                return Step::skip("no shadow light here: go outdoors, or near a light with shadows");
            }
            return findings.answer(std::format("{} and {} other shadow lights are as laid out", sun ? "the sun" : "no sun", others));
        }

        /**
         * Every light of the scene's lists, looked up by its NiLight, and the reach test at and past its radius.
         */
        Step lights(Context& ctx)
        {
            auto* node = scene();
            if (!node) {
                return Step::fail("the world has no ShadowSceneNode");
            }
            Findings findings;
            std::uint32_t found = 0;
            std::uint32_t reached = 0;
            for (const auto* list : { &node->nonShadowLights, &node->shadowLights }) {
                for (const auto& light : *list) {
                    if (!light || !light->light || found >= 64) {
                        continue;
                    }
                    ++found;
                    const auto* source = light->light.get();
                    findings.check(node->GetLight(source) == light.get(), "GetLight gives another light");
                    findings.check(!node->GetQueuedLight(source) || !node->queuedLightAdditions.empty(), "GetQueuedLight finds a light no queue has");
                    const auto radius = source->radius.x;
                    if (className(source) != "NiPointLight" || radius < 1.0F) {
                        continue;
                    }
                    ++reached;
                    RE::NiBound bound{};
                    bound.center = source->world.translate;
                    bound.fRadius = 1.0F;
                    findings.check(light->BoundWithinLightRadius(bound, nullptr, 1.0F), "a bound at a light is out of its reach");
                    findings.check(light->BoundWithinLightRadius(bound, source, 1.0F), "a bound at a light is out of its reach with its own NiLight given");
                    bound.center.x += radius * 2.0F + 10.0F;
                    findings.check(!light->BoundWithinLightRadius(bound, nullptr, 1.0F), "a bound two radii away is in a light's reach");
                    // the scale is the bound's: grown to more than the gap it reaches in
                    findings.check(!light->BoundWithinLightRadius(bound, nullptr, radius), "a bound grown by less than the gap is in a light's reach");
                    findings.check(light->BoundWithinLightRadius(bound, nullptr, radius + 20.0F), "a bound grown by more than the gap is out of a light's reach");
                }
            }
            ctx.note("lights / point lights tested for reach", std::format("{} / {}", found, reached));
            return found ? findings.answer(std::format("{} lights found by their NiLight, {} tested for reach", found, reached))
                         : Step::skip("the scene has no light in its lists here");
        }

        Step tiledLights(Context& ctx)
        {
            namespace T = RE::BSDFTiledLighting;
            Findings findings;
            const auto side = T::GetWriteSide();
            const auto& counts = T::GetLightCounts();
            ctx.note("side / lights", std::format("{} / {} {}", side, counts[0], counts[1]));
            findings.check(side < 2, "the write side isn't 0 or 1");
            std::uint32_t read = 0;
            for (std::size_t i = 0; i < 2; ++i) {
                findings.check(counts[i] <= T::MAX_LIGHTS, "a side holds more lights than there is room for");
                findings.check(T::GetLightBuffers()[i] != nullptr, "a side has no buffer");
                for (std::size_t light = 0; light < std::min<std::size_t>(counts[i], T::MAX_LIGHTS); ++light) {
                    const auto& record = T::GetLightRecords()[i][light];
                    ++read;
                    const bool holds =
                        record.flags < 0x20 && record.radius > 0.0F && record.radius < 100000.0F && std::isfinite(record.color.r) && std::isfinite(record.attenuation.x);
                    findings.check(holds, std::format("light {} of side {}: flags {:#x}, radius {}", light, i, record.flags, record.radius));
                }
            }
            if (!findings.wrong.empty()) {
                return Step::fail(findings.wrong);
            }
            return read ? Step::pass(std::format("{} light records are as laid out", read)) : Step::skip("no tiled light here: go near lamps");
        }

        /**
         * Each rasterizer state against D3D11's own description of it: solid 3 and wireframe 2; no culling 1, back 3 and front 2,
         * in the table's order. Answers how many the table has.
         */
        std::uint32_t rasterStates(Findings& a_findings)
        {
            static constexpr std::array<int, 3> CULL{ 1, 3, 2 };
            std::uint32_t states = 0;
            const auto& table = RE::BSGraphics::GetRasterStateTable();
            for (std::size_t i = 0; i < 2 * 3 * 9 * 2; ++i) {
                const auto fill = i / (3 * 9 * 2);
                const auto cull = i / (9 * 2) % 3;
                const auto bias = i / 2 % 9;
                const auto scissor = i % 2;
                auto* state = table[fill][cull][bias][scissor];
                if (!state) {
                    continue;
                }
                REX::W32::D3D11_RASTERIZER_DESC desc{};
                state->GetDesc(&desc);
                ++states;
                a_findings.check(static_cast<std::size_t>(desc.fillMode) == 3 - fill && static_cast<int>(desc.cullMode) == CULL[cull] &&
                                     (desc.scissorEnable != 0) == (scissor == 1),
                    std::format("raster state {} {} {} {}: fill {}, cull {}, scissor {}",
                        fill,
                        cull,
                        bias,
                        scissor,
                        static_cast<int>(desc.fillMode),
                        static_cast<int>(desc.cullMode),
                        desc.scissorEnable != 0));
            }
            return states;
        }

        std::uint32_t samplerStates(Findings& a_findings)
        {
            std::uint32_t states = 0;
            const auto& table = RE::BSGraphics::GetSamplerStateTable();
            for (std::size_t i = 0; i < 4 * 5 * 16; ++i) {
                const auto address = i / (5 * 16);
                const auto filter = i / 16 % 5;
                const auto mip = i % 16;
                auto* state = table[address][filter][mip];
                if (!state) {
                    continue;
                }
                REX::W32::D3D11_SAMPLER_DESC desc{};
                state->GetDesc(&desc);
                ++states;
                a_findings.check(isNear(desc.minLOD, static_cast<float>(mip)), std::format("sampler {} {} {}: its lowest mip is {}", address, filter, mip, desc.minLOD));
            }
            return states;
        }

        /**
         * The rasterizer and sampler state tables against D3D11, and the shaders by kind.
         */
        Step tables(Context& ctx)
        {
            Findings findings;
            const auto rasters = rasterStates(findings);
            const auto samplers = samplerStates(findings);
            ctx.note("raster states / samplers", std::format("{} / {}", rasters, samplers));
            findings.check(rasters > 0 && samplers > 0, "a table is empty");

            using Shader = RE::BSShaderManager::ShaderEnum;
            static constexpr std::array KINDS{ std::pair{ Shader::kEffect, std::string_view("BSEffectShader") },
                std::pair{ Shader::kUtility, std::string_view("BSUtilityShader") },
                std::pair{ Shader::kSky, std::string_view("BSSkyShader") },
                std::pair{ Shader::kLighting, std::string_view("BSLightingShader") },
                std::pair{ Shader::kWater, std::string_view("BSWaterShader") } };
            for (const auto& [kind, name] : KINDS) {
                const auto got = className(RE::BSShaderManager::GetShader(kind));
                findings.check(got == name, std::format("shader {} is a {}, not a {}", static_cast<std::uint32_t>(kind), got, name));
            }
            for (std::uint32_t kind = 0; kind < 12; ++kind) {
                ctx.note(std::format("shader {}", kind), className(RE::BSShaderManager::GetShader(static_cast<Shader>(kind))));
            }
            findings.check(static_cast<const void*>(RE::BSUtilityShader::GetSingleton()) == RE::BSShaderManager::GetShader(Shader::kUtility),
                "BSUtilityShader::GetSingleton isn't the utility shader GetShader gives");
            findings.check(RE::BSMaterialManager::GetSingleton() != nullptr, "there is no material table");
            return findings.answer(std::format("{} raster states and {} samplers are what their place says", rasters, samplers));
        }

        /**
         * The image space effects by their place in the list, FO4VR's among them, and the two base data that can replace
         * the image's.
         */
        Step effects(Context& ctx)
        {
            using Effect = RE::ImageSpaceManager::ImageSpaceEffectEnum;
            auto* manager = RE::ImageSpaceManager::GetSingleton();
            if (!manager) {
                return Step::fail("there is no image space manager");
            }
            Findings findings;
            // each effect whose class has a name of its own
            static constexpr std::array KNOWN{
                std::pair{ Effect::EFFECT_SUNBEAMS, "Sunbeams" },
                std::pair{ Effect::EFFECT_HDR, "HDR" },
                std::pair{ Effect::EFFECT_REFRACTION, "Refraction" },
                std::pair{ Effect::EFFECT_DEPTH_OF_FIELD, "DepthOfField" },
                std::pair{ Effect::EFFECT_RADIAL_BLUR, "RadialBlur" },
                std::pair{ Effect::EFFECT_MOTIONBLUR, "MotionBlur" },
                std::pair{ Effect::EFFECT_FULLSCREEN_COLOR, "FullScreenColor" },
#ifdef ENABLE_FALLOUT_VR
                std::pair{ Effect::EFFECT_FULLSCREEN_VR, "FullScreenVR" },
#else
                std::pair{ Effect::EFFECT_RAINSPLASH, "RainSplash" },
#endif
                std::pair{ Effect::EFFECT_TEMPORAL_AA, "TemporalAA" },
                std::pair{ Effect::EFFECT_BOKEH_DEPTH_OF_FIELD, "BokehDepthOfField" },
                std::pair{ Effect::EFFECT_UPSAMPLE_DYNAMIC_RESOLUTION, "UpsampleDynamicResolution" },
                std::pair{ Effect::EFFECT_MAP, "Map" },
                std::pair{ Effect::EFFECT_WATER_DISPLACEMENT, "WaterDisplacement" },
                std::pair{ Effect::EFFECT_NOISE, "Noise" },
                std::pair{ Effect::EFFECT_MOD_MENU, "ModMenu" },
                std::pair{ Effect::EFFECT_SAO, "ScalableAmbientObscurance" },
            };
            for (const auto& [effect, name] : KNOWN) {
                const auto index = RE::ImageSpaceManager::GetEffectIndex(effect);
                const auto got = className(manager->effectList[static_cast<std::uint16_t>(index)]);
                ctx.note(name, std::format("at {}: {}", index, got));
                findings.check(got == std::string("ImageSpaceEffect") + name, std::format("effect {} is a {}, not the {}", index, got, name));
            }
            // the members after the list, against the objects' classes and the switches' range
            for (const auto& [what, shape] : { std::pair{ "screenTriShape", manager->screenTriShape.get() },
                     std::pair{ "dynamicScreenTriShape", manager->dynamicScreenTriShape.get() },
                     std::pair{ "partialScreenTriShape", manager->partialScreenTriShape.get() } }) {
                const auto name = className(shape);
                ctx.note(what, name);
                findings.check(name.ends_with("TriShape"), std::format("{} is {}", what, name));
            }
            const auto flag = [](const bool& a_flag) {
                return static_cast<std::uint32_t>(reinterpret_cast<const std::uint8_t&>(a_flag));
            };
            ctx.note("main target / partial / ready / bokeh / blur intensity, max",
                std::format("{} / {} / {} / {} / {} {}",
                    manager->mainTarget,
                    flag(manager->enablePartialRender),
                    flag(manager->isReady),
                    flag(manager->useBokehDepthOfField),
                    manager->motionBlurIntensity,
                    manager->motionBlurMaxBlur));
            findings.check(manager->mainTarget >= -1 && manager->mainTarget < 101, "the main target is no render target");
            findings.check(flag(manager->enablePartialRender) <= 1 && flag(manager->saveTarget) <= 1 && flag(manager->useBokehDepthOfField) <= 1, "a switch is neither on nor off");
            findings.check(flag(manager->isReady) == 1, "the manager isn't ready while the game draws");
            findings.check(manager->motionBlurIntensity >= 0.0F && manager->motionBlurIntensity < 1000.0F && manager->motionBlurMaxBlur >= 0.0F &&
                               manager->motionBlurMaxBlur < 10000.0F,
                "the motion blur's numbers are none");
            findings.check(manager->baseData && std::isfinite(manager->baseData->hdrData.white), "there is no base data");

            // data of the probe's own, set for the length of these lines: nothing is drawn meanwhile on this thread
            static RE::ImageSpaceBaseData own{};
            auto* const overriding = const_cast<RE::ImageSpaceBaseData*>(manager->GetOverrideBaseData());
            auto* const underwater = const_cast<RE::ImageSpaceBaseData*>(manager->GetUnderwaterBaseData());
            if (const auto* base = overriding ? overriding : underwater) {
                own = *base;
            }
            manager->SetOverrideBaseData(&own);
            findings.check(manager->GetOverrideBaseData() == &own && manager->overRideBaseData == &own, "SetOverrideBaseData doesn't set what GetOverrideBaseData reads");
            manager->SetOverrideBaseData(overriding);
            manager->SetUnderwaterBaseData(&own);
            findings.check(manager->GetUnderwaterBaseData() == &own && manager->underwaterBaseData == &own, "SetUnderwaterBaseData doesn't set what GetUnderwaterBaseData reads");
            manager->SetUnderwaterBaseData(underwater);
            findings.check(manager->GetOverrideBaseData() == overriding && manager->GetUnderwaterBaseData() == underwater, "the base data didn't go back");
            return findings.answer("the effects are at their places, both base data follow their setters");
        }

        float axisLength(const __m128& a_axis)
        {
            const auto* part = reinterpret_cast<const float*>(&a_axis);
            return std::sqrt(part[0] * part[0] + part[1] * part[1] + part[2] * part[2]);
        }

        /**
         * The view data the last draw's camera left in the graphics state, per eye, and the two texture switches after it.
         */
        Step camera(Context& ctx)
        {
            Findings findings;
            auto& state = *RE::BSGraphics::State::GetSingleton();
            const std::uint32_t eyes = REL::Module::IsVR() ? 2 : 1;
            for (std::uint32_t eye = 0; eye < eyes; ++eye) {
                const auto& view = state.GetViewData(eye);
                const std::array lengths{ axisLength(view.viewUp), axisLength(view.viewRight), axisLength(view.viewDir) };
                ctx.note(std::format("eye {}: axes / depth", eye),
                    std::format("{:.3f} {:.3f} {:.3f} / {:.2f} {:.2f}", lengths[0], lengths[1], lengths[2], view.viewDepthRange.x, view.viewDepthRange.y));
                findings.check(std::ranges::all_of(lengths,
                                   [](const float a_length) {
                                       return isNear(a_length, 1.0F, 0.01F);
                                   }),
                    std::format("eye {}'s view has no unit axes", eye));
            }
            // outside the draw it may be a camera that is gone: camera-draw judges it
            const auto name = className(state.cameraState.referenceCamera);
            const auto commit = static_cast<std::uint32_t>(reinterpret_cast<const std::uint8_t&>(state.GetCommitTexturesOnCreation()));
            const auto immediate = static_cast<std::uint32_t>(reinterpret_cast<const std::uint8_t&>(state.GetImmediateTextureLoads()));
            ctx.note("camera / commit textures / immediate loads", std::format("{} / {} / {}", name, commit, immediate));
            findings.check(commit <= 1 && immediate <= 1, "a texture switch is neither 0 nor 1");
            findings.check(&state.commitTexturesOnCreation == &state.GetCommitTexturesOnCreation() && &state.immediateTextureLoads == &state.GetImmediateTextureLoads(),
                "the texture switches' members aren't where their functions read them");
            // each cached camera's record: right only with the record's true size
            std::uint32_t cameras = 0;
            for (std::uint32_t i = 0; i < state.cameraDataCache.size() && i < 8; ++i) {
                const auto cached = className(state.cameraDataCache[i].referenceCamera);
#ifdef ENABLE_FALLOUT_VR
                const auto& eyesAt = state.cameraDataCache[i].posAdjust;
                const auto apart = (eyesAt[1] - eyesAt[0]).Length();
                ctx.note(std::format("cached camera {}", i), std::format("{}, eyes at {} / {}, {:.2f} apart", cached, text(eyesAt[0]), text(eyesAt[1]), apart));
                findings.check(apart < 20.0F, "a camera's two eyes aren't an eye distance apart");
#else
                ctx.note(std::format("cached camera {}", i), cached);
#endif
                cameras += cached == "NiCamera";
            }
            // the cache holds no reference: an entry may name a camera that is gone, and its memory be another object's
            findings.check(cameras > 0 || state.cameraDataCache.empty(), "no cached record names a camera");
#ifdef ENABLE_FALLOUT_VR
            findings.check(std::memcmp(&state.cameraState.camViewData[1], &state.GetViewData(1), sizeof(state.cameraState.camViewData[1])) == 0,
                "GetViewData gives another right eye");
#endif
            return findings.answer(std::format("{} eyes' view data and the switches are where they are read", eyes));
        }

        /**
         * SetCameraData with the camera and jitter that are set already: the matrices must stay as they are.
         */
        std::optional<std::string> setSameCamera(Context& ctx)
        {
            auto& state = *RE::BSGraphics::State::GetSingleton();
            const auto* camera = state.cameraState.referenceCamera;
            if (className(camera) != "NiCamera") {
                return "the graphics state has no camera inside the draw";
            }
            const auto before = state.GetViewData(0);
            state.SetCameraData(camera, state.cameraState.useJitter, before.viewDepthRange.x, before.viewDepthRange.y);
            const auto after = state.GetViewData(0);
            ctx.note("jitter / depth", std::format("{} / {} {}", state.cameraState.useJitter, before.viewDepthRange.x, before.viewDepthRange.y));
            RE::BSGraphics::SetDirtyStates(false, false);
            if (state.cameraState.referenceCamera != camera) {
                return "SetCameraData left another camera";
            }
            const bool same =
                std::memcmp(&before.viewMat, &after.viewMat, sizeof(before.viewMat)) == 0 && std::memcmp(&before.projMat, &after.projMat, sizeof(before.projMat)) == 0;
            return same ? std::nullopt : std::optional<std::string>("setting the same camera again changed its matrices");
        }

        Step cameraDraw(Context& ctx)
        {
            return re::runInDrawPass(ctx, [&ctx](const f4cf::render::DrawFrame&) {
                return setSameCamera(ctx);
            });
        }

        /**
         * Lookups that need no scene: the draw's own culling process, the face manager, the player's gear, a form flag.
         */
        Step lookups(Context& ctx)
        {
            Findings findings;
            findings.check(RE::DrawWorld::QGeometryListCullingProcess() == RE::DrawWorld::GetGeometryListCullingProcess(), "QGeometryListCullingProcess gives another process");
            const auto imagespace = static_cast<std::uint32_t>(reinterpret_cast<const std::uint8_t&>(RE::DrawWorld::GetEndOfFrameImagespaceEffectsEnabled()));
            findings.check(imagespace <= 1, "the image space switch is neither on nor off");
            findings.check(RE::BSFaceGenManager::GetSingleton() != nullptr, "there is no face manager");
            const auto buffer = RE::BSFaceGenUtils::QCustomizationBufferSize();
            findings.check(buffer > 0 && buffer < 0x10000000, std::format("the face customization's buffer is {} bytes", buffer));
            const auto* base = player().GetObjectReference();
            const bool distant = player().MustBeVisibleDistant();
            ctx.note("image space / face buffer / player at any distance / base flags",
                std::format("{} / {} / {} / {:#x}", imagespace, buffer, distant, base ? base->GetFormFlags() : 0));
            findings.check(!distant, "the player's base object asks for any distance");
            const auto hand = RE::BipedAnim::GetBipedObjectEquipIndex(&player(), nullptr, RE::BIPED_OBJECT::kWeaponHand);
            findings.check(hand.index <= 1, "an equip index is neither 0 nor 1");
            if (const auto& biped = player().biped) {
                const auto* body = biped->GetBodyObject();
                const auto name = className(body ? body->parent.object : nullptr);
                ctx.note("body object", name);
                findings.check(!body || name == "TESObjectARMO", "the body's object is a " + name);
                RE::NiPointer<RE::NiAVObject> torch;
                biped->GetTorchObject(hand, torch);
                ctx.note("torch", className(torch.get()));
            } else {
                ctx.note("body object", "not judged: the player has no biped");
            }
            ctx.note("objects the precomputed visibility shows", std::format("{}", RE::BSPreCulledObjects::GetVisibleObjects().size()));
#ifdef ENABLE_FALLOUT_VR
            ctx.note("hidden area mesh", RE::BSGraphics::Renderer::GetSingleton()->GetHiddenAreaMeshEnabled() ? "on" : "off");
#endif
            return findings.answer("each lookup answers what the record, the class or its twin says");
        }

        /**
         * RegisterMaterial of a live shape's material, which the table shares already, gives the same object with one
         * reference more; UnregisterMaterial takes it back.
         */
        Step material(Context& ctx)
        {
            auto* table = RE::BSMaterialManager::GetSingleton();
            auto* world = scene();
            if (!table || !world) {
                return Step::fail("there is no material table or no scene");
            }
            // a shape may have a copy of its own, for which the table gives the shared one: look for a shape with the shared one
            std::uint32_t tried = 0;
            std::uint32_t copies = 0;
            std::optional<Step> answer;
            RE::BSVisit::TraverseScenegraphGeometries(world, [&](RE::BSGeometry* a_shape) {
                const auto* property = a_shape->GetRuntimeData().properties[1].get();
                if (className(property) != "BSLightingShaderProperty") {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                auto* shared = static_cast<const RE::BSShaderProperty*>(property)->material;
                if (!shared) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                ++tried;
                const std::uint32_t before = shared->refCount;
                auto* const got = table->RegisterMaterial(shared, false, false);
                const std::uint32_t during = shared->refCount;
                table->UnregisterMaterial(got);
                const std::uint32_t after = shared->refCount;
                if (got != shared) {
                    ++copies;
                    if (after != before) {
                        answer = Step::fail("the references of a material the table doesn't have didn't stay");
                    }
                } else {
                    ctx.note("references before, during, after", std::format("{} {} {}", before, during, after));
                    answer = during == before + 1 && after == before ? Step::pass("the table gives the shared material back, with a reference that UnregisterMaterial returns")
                                                                     : Step::fail("the references don't follow RegisterMaterial and UnregisterMaterial");
                }
                return answer || tried >= 200 ? RE::BSVisit::BSVisitControl::kStop : RE::BSVisit::BSVisitControl::kContinue;
            });
            ctx.note("materials tried / copies of a shape's own", std::format("{} / {}", tried, copies));
            return answer ? *answer : Step::skip("no shape here has the table's own material");
        }

        /**
         * CreateTriShape from vertices and indices of the probe's own: two new buffers of the data's sizes and one reference.
         * The buffers are released; the 20h-byte record stays, as FO4-CommonLib has no release for it.
         */
        Step triShape(Context& ctx)
        {
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            const std::array<float, 9> vertices{ 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F };
            const std::array<std::uint16_t, 3> indices{ 0, 1, 2 };
            constexpr std::uint64_t desc = 3; // a stride of 3 dwords
            std::uint32_t size = sizeof(vertices);
            auto* shape = renderer->CreateTriShape(size, vertices.data(), desc, indices.data(), 3);
            if (!shape || !shape->vertexBuffer || !shape->indexBuffer) {
                return Step::fail("CreateTriShape gave no shape, or one without buffers");
            }
            ctx.note("shape",
                std::format("vertex data {}, index data {}, layout {:X}, references {}, its buffers' {} and {}",
                    shape->vertexBuffer->dataSize,
                    shape->indexBuffer->dataSize,
                    shape->vertexDesc.desc,
                    shape->uiRefCount,
                    shape->vertexBuffer->refCount,
                    shape->indexBuffer->refCount));
            Findings findings;
            findings.check(shape->vertexDesc.desc == desc && shape->uiRefCount == 1, "the shape hasn't its layout or its one reference");
            findings.check(shape->vertexBuffer->dataSize == sizeof(vertices), "the vertex buffer hasn't the vertices' size");
            findings.check(shape->indexBuffer->dataSize == 8, "the index buffer hasn't the indices' size, rounded up to four bytes");
            renderer->DecRef(shape->vertexBuffer);
            renderer->DecRef(shape->indexBuffer);
            return findings.answer("the shape has buffers of its own with the data's sizes");
        }

        /**
         * The round's call sites still call what they are said to call. A site that calls something else was hooked by a mod:
         * that is noted, and only a site that is no call at all fails. Also the packed data's name and, on flat, the current
         * accumulator's class.
         */
        Step sites(Context& ctx)
        {
            Findings findings;
            const std::array<std::pair<std::string_view, const RE::HookSites::CallSite*>, 4> all{ {
                { "PrecipitationOcclusionFrustum", &RE::HookSites::PrecipitationOcclusionFrustum },
                { "TemporalJitterUpdate", &RE::HookSites::TemporalJitterUpdate },
                { "EffectRangeBeforeInterface", &RE::HookSites::EffectRangeBeforeInterface },
                { "EffectRangeAfterInterface", &RE::HookSites::EffectRangeAfterInterface },
            } };
            for (const auto& [name, site] : all) {
                const auto* bytes = reinterpret_cast<const std::uint8_t*>(site->address());
                ctx.note(std::string(name),
                    std::format("+{:X}, first byte {:02X}, {}",
                        site->offset.offset(),
                        bytes[0],
                        site->Verify() || re::chainedTarget(site->address()) == site->callee() ? "the game's own call" : "calls something else: a mod's hook"));
                findings.check(bytes[0] == 0xE8, std::format("{} is no call", name));
            }
            const auto& name = RE::BSPackedCombinedGeomDataExtra::GetExtraDataName();
            ctx.note("packed data's name", name.c_str());
            findings.check(!name.empty(), "the packed data has no name");
            if (!REL::Module::IsVR()) {
                const auto* accumulator = RE::BSShaderManager::GetCurrentAccumulator();
                ctx.note("current accumulator", accumulator ? className(accumulator) : "none");
                findings.check(!accumulator || className(accumulator) == "BSShaderAccumulator", "the current accumulator is of another class");
            }
            return findings.answer("the four sites are calls and the packed data has its name");
        }
    }

    REBENCH_PROBE("R22", "render-shadow-settings", Safety::Safe,
        {
            .kind = Kind::Read,
            .description = "the shadow, tiled light, god ray and previs settings by their INI names; what the renderer works with against them",
        },
        shadowSettings);

    REBENCH_PROBE("R22", "render-shadow-maps", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .description = "each shadow light's virtual answers against its class; its maps' cameras, accumulators, targets and matrices",
        },
        shadowMaps);

    REBENCH_PROBE("R22", "render-lights", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "GetLight and GetQueuedLight for every light of the scene's lists; BoundWithinLightRadius in and out of reach",
        },
        lights);

    REBENCH_PROBE("R22", "render-tiled-lights", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .description = "both sides of the tiled lighting's light records, near lamps",
        },
        tiledLights);

    REBENCH_PROBE("R22", "render-tables", Safety::Safe,
        {
            .kind = Kind::Read,
            .description = "the rasterizer and sampler tables against D3D11's own descriptions of the states; GetShader by RTTI",
        },
        tables);

    REBENCH_PROBE("R22", "render-effects", Safety::Mutating,
        {
            .kind = Kind::Call,
            .description = "GetEffectIndex against the class of each image space effect; SetOverrideBaseData and SetUnderwaterBaseData, put back in the same step",
        },
        effects);

    REBENCH_PROBE("R22", "render-camera", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .description = "the view data per eye, the camera and the two texture switches of the graphics state",
        },
        camera);

    REBENCH_PROBE("R22", "render-camera-draw", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "SetCameraData and SetDirtyStates inside the frame's draw, with the camera that is set already: its matrices stay",
        },
        cameraDraw);

    REBENCH_PROBE("R22", "render-lookups", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "the draw's culling process, the face manager and its buffer size, the player's gear lookups, MustBeVisibleDistant",
        },
        lookups);

    REBENCH_PROBE("R22", "render-sites", Safety::Safe,
        {
            .kind = Kind::Hook,
            .description = "the call sites of the rain map, the TAA jitter and the image space effects, unhooked or by whom; the packed data's name",
        },
        sites);

    REBENCH_PROBE("R22", "render-tri-shape", Safety::Mutating,
        {
            .kind = Kind::Call,
            .description = "CreateTriShape from the probe's own vertices and indices: the buffers' sizes, the layout and the references",
        },
        triShape);

    REBENCH_PROBE("R22", "render-material", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "RegisterMaterial and UnregisterMaterial of the player's own shared material: the same object, the reference count back where it was",
        },
        material);
}
