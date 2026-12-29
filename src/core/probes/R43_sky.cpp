// The sky's work on what the bench gives it: the clouds and the fog of a weather, the direction and the particles of rain, and the colours of a
// water's material.

#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/Precipitation.h"
#include "RE/Bethesda/Sky.h"
#include "RE/Bethesda/SkyObject.h"
#include "RE/Bethesda/TESWaterForm.h"
#include "RE/Bethesda/TESWaterObject.h"

#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
        // ---- the fog

        constexpr float NOON = 12.0F;
        constexpr float MIDNIGHT = 0.0F;

        /**
         * The nine numbers UpdateFog writes, in one order: near, far, the two height distances of each kind, power, clamp and the scale.
         */
        std::array<float, 9> fogOf(const RE::Sky& a_sky)
        {
            const auto& distances = a_sky.fogDistances;
            return { distances[0], distances[1], distances[4], distances[5], distances[6], distances[7], a_sky.fogPower, a_sky.fogClamp, a_sky.fogHighDensityScale };
        }

        /**
         * The same nine of a weather's record, at noon or at midnight.
         */
        std::array<float, 9> fogOf(const RE::TESWeather& a_weather, const bool a_day)
        {
            constexpr std::array<std::size_t, 9> DAY{ 0, 1, 8, 9, 14, 15, 4, 6, 12 };
            constexpr std::array<std::size_t, 9> NIGHT{ 2, 3, 10, 11, 16, 17, 5, 7, 13 };
            std::array<float, 9> values{};
            for (std::size_t i = 0; i < values.size(); ++i) {
                values[i] = a_weather.fogData[a_day ? DAY[i] : NIGHT[i]];
            }
            return values;
        }

        std::array<float, 9> mix(const std::array<float, 9>& a_new, const std::array<float, 9>& a_old, const float a_share)
        {
            std::array<float, 9> values{};
            for (std::size_t i = 0; i < values.size(); ++i) {
                values[i] = a_new[i] * a_share + a_old[i] * (1.0F - a_share);
            }
            return values;
        }

        /**
         * The fog of two weathers whose records differ, at noon, at midnight and a quarter into the change between them. The sky's own weather,
         * hour and place are back before the frame goes on, and one more call gives the fog of those.
         */
        void judgeFog(Checks& a_tally, RE::Sky& a_sky)
        {
            constexpr auto BINDING = "Sky::UpdateFog";
            auto* first = findForm<RE::TESWeather>([](const RE::TESWeather& a_weather) {
                return !sameNumbers(fogOf(a_weather, true), fogOf(a_weather, false));
            });
            auto* second = first ? findForm<RE::TESWeather>([&](const RE::TESWeather& a_weather) {
                return !sameNumbers(fogOf(a_weather, true), fogOf(*first, true)) && !sameNumbers(fogOf(a_weather, true), fogOf(a_weather, false));
            })
                                 : nullptr;
            const auto* climate = a_sky.currentClimate;
            const bool dayAtNoon = climate && static_cast<std::uint8_t>(climate->data[1]) * 10 < 720 && static_cast<std::uint8_t>(climate->data[2]) * 10 > 720;
            if (!first || !second || !dayAtNoon) {
                return a_tally.leave({ BINDING }, "no two weathers with different fogs, or it isn't day at noon here");
            }
            {
                const Swapped weather(a_sky.currentWeather, first);
                const Swapped last(a_sky.lastWeather, static_cast<RE::TESWeather*>(nullptr));
                const Swapped hour(a_sky.currentGameHour, NOON);
                const Swapped share(a_sky.currentWeatherPct, 1.0F);
                const Swapped mode(a_sky.mode, REX::EnumSet<RE::Sky::Mode, std::uint32_t>(RE::Sky::Mode::kFull));
                const Swapped room(a_sky.currentRoom, RE::ObjectRefHandle());
                const Swapped previousRoom(a_sky.previousRoom, RE::ObjectRefHandle());
                // with this flag the fog is a lighting template's
                constexpr std::uint32_t FROM_TEMPLATE = 1U << 23;
                const Swapped flags(a_sky.flags, a_sky.flags);
                a_sky.flags = static_cast<RE::Sky::Flags>(a_sky.flags.underlying() & ~FROM_TEMPLATE);
                const auto look = [&](const std::string_view a_when, const std::array<float, 9>& a_wanted) {
                    a_sky.UpdateFog();
                    const auto seen = fogOf(a_sky);
                    a_tally.check(BINDING, sameNumbers(seen, a_wanted), [&] {
                        return std::format("the fog {} is {}, not {}", a_when, numbers(seen), numbers(a_wanted));
                    });
                };
                look("at noon", fogOf(*first, true));
                a_sky.currentGameHour = MIDNIGHT;
                look("at midnight", fogOf(*first, false));
                a_sky.currentGameHour = NOON;
                a_sky.currentWeather = second;
                look("of the second weather", fogOf(*second, true));
                a_sky.lastWeather = first;
                a_sky.currentWeatherPct = 0.25F;
                look("a quarter into the change", mix(fogOf(*second, true), fogOf(*first, true), 0.25F));
            }
            a_sky.UpdateFog();
        }

        // ---- the clouds

        std::uint32_t enabledLayers(const RE::TESWeather& a_weather, const std::uint32_t a_layers)
        {
            std::uint32_t count = 0;
            for (std::uint32_t i = 0; i < a_layers; ++i) {
                const auto& name = a_weather.cloudTexture[i].textureName;
                count += (a_weather.cloudLayerDisabledBits >> i & 1) == 0 && !name.empty() ? 1 : 0;
            }
            return count;
        }

        /**
         * A cloud layer's shader property, null for a layer that has none of the sky's kind.
         */
        RE::BSSkyShaderProperty* cloudProperty(const RE::Clouds& a_clouds, const std::uint32_t a_layer)
        {
            auto* geometry = a_clouds.clouds[a_layer].get();
            auto* property = geometry ? static_cast<RE::NiProperty*>(geometry->GetRuntimeData().properties[1].get()) : nullptr;
            return className(property) == "BSSkyShaderProperty" ? static_cast<RE::BSSkyShaderProperty*>(property) : nullptr;
        }

        struct Layer
        {
            RE::BSSkyShaderProperty* property;
            RE::NiPointer<RE::NiTexture> texture;
            RE::BSFixedString path;
            float fade;
            bool culled;
        };

        /**
         * A weather's textures in the sky's cloud layers, whose own are taken away before: each layer gets the texture the game has for its path, or
         * is hidden with the black one. The layers get everything back.
         */
        void judgeClouds(Checks& a_tally, RE::Sky& a_sky)
        {
            constexpr auto BINDING = "Clouds::SetBaseTexturesFromWeather";
            auto* clouds = a_sky.clouds;
            const std::uint32_t count = clouds ? clouds->numLayers : 0;
            std::vector<Layer> layers;
            for (std::uint32_t i = 0; i < count; ++i) {
                auto* property = cloudProperty(*clouds, i);
                if (!property) {
                    return a_tally.leave({ BINDING }, "a cloud layer has no shader of the sky's");
                }
                layers.push_back({ property, property->baseTexture, property->texturePath, property->fadeValue, clouds->clouds[i]->GetAppCulled() });
            }
            auto* weather = findForm<RE::TESWeather>([&](const RE::TESWeather& a_weather) {
                const auto enabled = enabledLayers(a_weather, count);
                return enabled >= 2 && enabled < count;
            });
            if (layers.empty() || !weather) {
                return a_tally.leave({ BINDING }, "no clouds, or no weather that uses a part of the layers");
            }
            for (std::uint32_t i = 0; i < count; ++i) {
                layers[i].property->baseTexture = nullptr;
                layers[i].property->fadeValue = 0.5F;
                clouds->clouds[i]->SetAppCulled((weather->cloudLayerDisabledBits >> i & 1) == 0);
            }
            clouds->SetBaseTexturesFromWeather(*weather);
            RE::NiTexture* hidden = nullptr;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto& layer = *layers[i].property;
                const auto& name = weather->cloudTexture[i].textureName;
                const bool culled = clouds->clouds[i]->GetAppCulled();
                const bool enabled = (weather->cloudLayerDisabledBits >> i & 1) == 0;
                if (!enabled) {
                    hidden = hidden ? hidden : layer.baseTexture.get();
                    a_tally.check(BINDING, culled && hidden && layer.baseTexture.get() == hidden, [&] {
                        return std::format("layer {}, which the weather switches off, is hidden {} with the texture {:p}", i, culled, static_cast<void*>(layer.baseTexture.get()));
                    });
                } else if (!name.empty()) {
                    const auto path = std::string(weather->cloudTexture[i].GetDefaultPath()) + name.c_str();
                    RE::NiPointer<RE::NiTexture> texture;
                    RE::BSShaderManager::GetTexture(path.c_str(), true, texture, false, true, false);
                    a_tally.check(BINDING, !culled && layer.baseTexture == texture && (!texture || isNear(layer.fadeValue, 0.0F)), [&] {
                        return std::format("layer {} is hidden {} and has the texture {:p}, not {:p} of {}; its fade is {}",
                            i,
                            culled,
                            static_cast<void*>(layer.baseTexture.get()),
                            static_cast<void*>(texture.get()),
                            path,
                            layer.fadeValue);
                    });
                }
            }
            for (std::uint32_t i = 0; i < count; ++i) {
                auto& layer = *layers[i].property;
                layer.baseTexture = layers[i].texture;
                layer.texturePath = layers[i].path;
                layer.fadeValue = layers[i].fade;
                clouds->clouds[i]->SetAppCulled(layers[i].culled);
            }
        }

        // ---- the rain

        using Particles = RE::BGSShaderParticleGeometryData;

        /**
         * The direction the rain falls in for an own wind and an own particle's fall, and none without both.
         */
        void judgeDirection(Checks& a_tally, RE::Sky& a_sky)
        {
            // how much of the sky's wind the particles take
            static const REL::Relocation<float*> windShare{ REL::RelocationID(1230495, 2662629) };
            static Blank<Particles> particles;
            auto& data = particles->data;
            if (data.empty()) {
                data.resize(12);
                for (auto& value : data) {
                    value.u = 0;
                }
            }
            auto& direction = RE::Precipitation::GetOcclusionDirection();
            const Swapped before(direction, RE::NiPoint3(9.0F, 9.0F, 9.0F));
            const Swapped speed(a_sky.windSpeed, a_sky.windSpeed);
            const Swapped angle(a_sky.windAngle, a_sky.windAngle);

            struct Case
            {
                float speed;
                float angle;
                float fall;
            };

            for (const auto& one : { Case{ 0.5F, 0.7F, 300.0F }, Case{ 0.9F, 4.0F, 50.0F }, Case{ 0.0F, 1.0F, 80.0F }, Case{ 0.0F, 1.0F, 0.0F } }) {
                a_sky.windSpeed = one.speed;
                a_sky.windAngle = one.angle;
                data[0].f = one.fall;
                direction = { 9.0F, 9.0F, 9.0F };
                a_sky.precip->UpdateRainOcclusionData(&*particles);
                const float wind = one.speed * *windShare;
                RE::NiPoint3 wanted(std::cos(one.angle) * wind, std::sin(one.angle) * wind, -one.fall);
                const float length = std::sqrt(wanted.x * wanted.x + wanted.y * wanted.y + wanted.z * wanted.z);
                wanted = length > 1e-6F ? wanted / length : RE::NiPoint3();
                for (const auto* binding : { "Precipitation::UpdateRainOcclusionData", "Precipitation::GetOcclusionDirection" }) {
                    a_tally.check(binding, isNear(direction, wanted, 1e-3F), [&] {
                        return std::format("the direction is {}, not {}", text(direction), text(wanted));
                    });
                }
            }
        }

        /**
         * The particles of a weather with rain as the sky turns to it, and none as it turns to one without. The sky is told that its weather has
         * just changed, as the first calls after a change are.
         */
        void judgeParticles(Checks& a_tally, RE::Sky& a_sky)
        {
            constexpr auto UPDATE = "Precipitation::Update";
            constexpr auto BOX = "Precipitation::GetOcclusionBoxSize";
            constexpr std::uint32_t WEATHER_CHANGED = 3;
            constexpr auto SIZE = static_cast<std::uint32_t>(Particles::DATA_ID::kBoxSize);
            auto* dry = findForm<RE::TESWeather>([](const RE::TESWeather& a_weather) {
                return !a_weather.precipitationData;
            });
            const auto wet = [&](const std::uint32_t a_other) {
                return findForm<RE::TESWeather>([&](const RE::TESWeather& a_weather) {
                    const auto* data = a_weather.precipitationData;
                    return data && data->data.size() > SIZE && data->data[SIZE].u != 0 && data->data[SIZE].u != a_other;
                });
            };
            auto* rain = wet(0);
            auto* other = rain ? wet(rain->precipitationData->data[SIZE].u) : nullptr;
            auto& sky = *a_sky.precip;
            if (!dry || !rain) {
                return a_tally.leave({ UPDATE, BOX }, "no weather with rain, or none without");
            }
            const auto turnTo = [&](RE::TESWeather* a_weather) {
                a_sky.currentWeather = a_weather;
                a_sky.flags = static_cast<RE::Sky::Flags>(a_sky.flags.underlying() | WEATHER_CHANGED);
                sky.Update(0.0F);
            };
            {
                const Swapped weather(a_sky.currentWeather, a_sky.currentWeather);
                const Swapped last(a_sky.lastWeather, static_cast<RE::TESWeather*>(nullptr));
                const Swapped share(a_sky.currentWeatherPct, 1.0F);
                const Swapped flags(a_sky.flags, a_sky.flags);
                auto& box = RE::Precipitation::GetOcclusionBoxSize();
                const Swapped width(box, box);
                turnTo(dry);
                a_tally.check(UPDATE, !sky.particles, "a weather without rain has particles");
                for (auto* one : { rain, other }) {
                    if (!one) {
                        continue;
                    }
                    const auto wanted = static_cast<float>(one->precipitationData->data[SIZE].u);
                    box = 0.0F;
                    const auto before = sky.particles;
                    turnTo(one);
                    a_tally.check(UPDATE, sky.particles && sky.particles != before && sky.particles->parent && sky.previousParticles == before, [&] {
                        return std::format("the rain has particles {}, in the scene {}, and the old ones as the previous {}",
                            sky.particles != nullptr,
                            sky.particles && sky.particles->parent,
                            sky.previousParticles == before);
                    });
                    a_tally.check(BOX, isNear(box, wanted), [&] {
                        return std::format("the box is {} wide, not {}", box, wanted);
                    });
                }
                const auto last3D = sky.particles;
                turnTo(dry);
                a_tally.check(UPDATE, !sky.particles && sky.previousParticles == last3D, "the rain that ends isn't the previous one");
                turnTo(dry);
                a_tally.check(UPDATE, !sky.previousParticles && last3D && !last3D->parent, "the rain that ended is still in the scene");
            }
            const Swapped flags(a_sky.flags, a_sky.flags);
            turnTo(a_sky.currentWeather);
        }

        Step skyEffects(Context& ctx)
        {
            auto* sky = RE::Sky::GetSingleton();
            if (!sky || !sky->precip) {
                return Step::skip("there is no sky with rain here");
            }
            Checks tally;
            judgeFog(tally, *sky);
            judgeClouds(tally, *sky);
            judgeDirection(tally, *sky);
            judgeParticles(tally, *sky);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "sky-effects", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world", "exterior" },
                .description = "the fog, clouds, rain particles and rain direction of weathers from the game's data are those of their records; the sky gets its own back",
            },
            skyEffects);

        // ---- a water's material

        /**
         * A colour of a record as the shaders take it: linear, with an alpha of its own.
         */
        std::array<float, 4> linear(const std::uint32_t a_color, const float a_alpha)
        {
            const auto part = [&](const std::uint32_t a_shift) {
                return std::pow(static_cast<float>(a_color >> a_shift & 0xFF) / 255.0F, 2.2F);
            };
            return { part(0), part(8), part(16), a_alpha };
        }

        std::array<float, 4> parts(const RE::NiColorA& a_color)
        {
            return { a_color.r, a_color.g, a_color.b, a_color.a };
        }

        Step waterMaterial(Context& ctx)
        {
            Checks tally;
            std::uint32_t count = 0;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESWaterForm>()) {
                if (!form || count == 20) {
                    continue;
                }
                ++count;
                const auto& data = form->data;
                Blank<RE::BSWaterShaderMaterial> material;
                form->UpdateWaterMaterial(&*material);
                using Four = std::array<float, 4>;

                struct Value
                {
                    std::string_view name;
                    const RE::NiColorA& seen;
                    Four wanted;
                };

                for (const auto& value :
                    {
                        Value{ "shallowColor", material->shallowColor, linear(data.shallowWaterColor, data.sunSparklePower) },
                        Value{ "deepColor", material->deepColor, linear(data.deepWaterColor, data.sunSpecularMagnitude) },
                        Value{ "reflectionColor", material->reflectionColor, linear(data.reflectionWaterColor, 0.0F) },
                        Value{ "underwaterFogColor", material->underwaterFogColor, linear(data.underwaterFogColor, 0.0F) },
                        Value{ "lightSiltColor", material->lightSiltColor, linear(data.lightSiltColor, data.siltAmount) },
                        Value{ "darkSiltColor", material->darkSiltColor, linear(data.darkSiltColor, 0.0F) },
                        Value{ "varAmounts",
                            material->varAmounts,
                            Four{ data.sunSpecularPower, data.reflectionAmount, static_cast<float>(static_cast<std::uint8_t>(form->alpha)) * 0.01F, 250.0F } },
                        Value{ "waterParams1",
                            material->waterParams1,
                            Four{ std::clamp(data.noiseFalloff[0], 1.0F, 8191.0F), 0.5F, data.sunSparkleMagnitude, (std::max)(data.maxDepth, 1.0F) } },
                        Value{ "waterParams2", material->waterParams2, Four{ data.surfaceEffectFalloff, data.normalMagnitude, data.normalFalloffShallow, data.normalFalloffDeep } },
                        Value{ "waterParams3", material->waterParams3, Four{ data.shallowFogAlphaRange, data.deepFogAlphaRange, data.shallowAlpha, data.deepAlpha } },
                        Value{ "waterParams4", material->waterParams4, Four{ data.shallowFogColorRange, data.deepFogColorRange, data.fresnelAmount, data.shininess } },
                        Value{ "normalsAmplitude", material->normalsAmplitude, Four{ data.amplitude[0], data.amplitude[1], data.amplitude[2], data.displacementDampener } },
                        Value{ "normalsScale", material->normalsScale, Four{ data.uvScales[0], data.uvScales[1], data.uvScales[2], 0.0F } },
                    }) {
                    const auto seen = parts(value.seen);
                    tally.check("TESWaterForm::UpdateWaterMaterial", sameNumbers(seen, value.wanted), [&] {
                        return std::format("water {:08X}: {} is {}, not {}", form->GetFormID(), value.name, numbers(seen), numbers(value.wanted));
                    });
                }
                tally.check("TESWaterForm::UpdateWaterMaterial", material->useSSR == data.ssrEnabled, "useSSR isn't the record's");
            }
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "water-material", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = "world",
                .description = "an own zeroed material gets the linear colours and the parameters of each water of the game's data",
            },
            waterMaterial);
    }
}
