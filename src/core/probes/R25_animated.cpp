// Round 25 (R25), animated: named members of what moves in the world, read where a live object has them: the interpolators
// of the scene's controllers with their keys, particles, effect shader properties, spot lights, precipitation, and the
// extra data the engine's own functions read and write.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/Precipitation.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/Bethesda/Sky.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiFloatData.h"
#include "RE/NetImmerse/NiInterpolator.h"
#include "RE/NetImmerse/NiParticlesData.h"
#include "RE/NetImmerse/NiPointLight.h"
#include "RE/NetImmerse/NiTimeController.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::r25_animated
{
    namespace
    {
        using namespace d_common;
        using r26_common::isNear;

        /**
         * How often each member was read, and the first misfit. A member nothing in the scene has is said, not failed.
         */
        class Tally
        {
        public:
            void that(const std::string& a_member, const bool a_fits, const std::string& a_seen)
            {
                auto& entry = _entries[a_member];
                ++entry.seen;
                if (!a_fits && ++entry.wrong == 1) {
                    entry.first = a_seen;
                }
            }

            [[nodiscard]] bool has(const std::string& a_member) const
            {
                return _entries.contains(a_member);
            }

            Step result(Context& ctx) const
            {
                std::string wrong;
                for (const auto& [name, entry] : _entries) {
                    ctx.note(name, entry.wrong ? std::format("WRONG: {} of {}, first {}", entry.wrong, entry.seen, entry.first) : std::format("{} fit", entry.seen));
                    if (entry.wrong) {
                        wrong += std::format("{}{}: {}", wrong.empty() ? "" : "; ", name, entry.first);
                    }
                }
                return wrong.empty() ? Step::pass(std::format("{} members", _entries.size())) : Step::fail(wrong);
            }

        private:
            struct Entry
            {
                std::uint32_t seen = 0;
                std::uint32_t wrong = 0;
                std::string first;
            };

            std::map<std::string, Entry> _entries;
        };

        /**
         * The keys of a float or color track: numKeys of them, keySize bytes apart, each starting with its time, in the
         * order of time. Answers why they aren't, or nothing.
         */
        std::string judgeKeys(const std::uint32_t a_count, const void* a_keys, const std::uint32_t a_type, const std::uint32_t a_size, const std::uint32_t a_valueSize)
        {
            if (a_count == 0) {
                return "";
            }
            if (!a_keys || a_count > 100000 || a_type > 5 || a_size < 4 + a_valueSize || a_size > 4 + a_valueSize * 4 + 12) {
                return std::format("{} keys of type {} and {} bytes, at {}", a_count, a_type, a_size, a_keys != nullptr);
            }
            float last = -1.0e9F;
            for (std::uint32_t i = 0; i < a_count; ++i) {
                const auto time = REL::guarded_read<float>(reinterpret_cast<std::uintptr_t>(a_keys) + i * a_size);
                if (!time || !std::isfinite(*time) || *time < last) {
                    return std::format("key {} of {} (type {}, {} bytes) at {} after {}", i, a_count, a_type, a_size, time.value_or(-1.0F), last);
                }
                last = *time;
            }
            return "";
        }

        /**
         * The one interpolator of a controller. lastTime is the scaled time the controller gave it last.
         */
        void readController(Tally& a_tally, const RE::NiTimeController& a_controller)
        {
            const auto address = REL::guarded_read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(&a_controller) + 0x48).value_or(0);
            const auto name = address ? className(reinterpret_cast<const void*>(address)) : std::string();
            if (!name.starts_with("Ni") || !name.ends_with("Interpolator")) {
                return;
            }
            const auto* base = reinterpret_cast<const RE::NiInterpolator*>(address);
            if (isNear(base->lastTime, a_controller.scaledTime, 0.001F)) {
                a_tally.that("NiInterpolator::lastTime", true, "");
            } else if (!std::isfinite(base->lastTime)) {
                a_tally.that("NiInterpolator::lastTime", false, std::format("{} with the controller at {}", base->lastTime, a_controller.scaledTime));
            }
            if (name == "NiFloatInterpolator") {
                const auto& own = *reinterpret_cast<const RE::NiFloatInterpolator*>(address);
                const auto* data = own.data.get();
                a_tally.that("NiFloatInterpolator::data", !data || className(data) == "NiFloatData", data ? className(data) : "null");
                a_tally.that("NiFloatInterpolator::value", std::isfinite(own.value), std::format("{}", own.value));
                if (data && className(data) == "NiFloatData") {
                    const auto why = judgeKeys(data->numKeys, data->keys, data->keyType, data->keySize, 4);
                    a_tally.that("NiFloatData::keys", why.empty(), why);
                    a_tally.that("NiFloatInterpolator::lastIndex", own.lastIndex <= data->numKeys, std::format("{} of {}", own.lastIndex, data->numKeys));
                    if (why.empty() && data->numKeys && data->keyType == 1 && own.lastTime >= 0.0F && isNear(own.lastTime, a_controller.scaledTime, 0.001F)) {
                        // linear keys: the value lies between the smallest and the largest
                        float low = 1.0e30F;
                        float high = -1.0e30F;
                        for (std::uint32_t i = 0; i < data->numKeys; ++i) {
                            const auto value = *reinterpret_cast<const float*>(static_cast<const std::uint8_t*>(data->keys) + i * data->keySize + 4);
                            low = value < low ? value : low;
                            high = value > high ? value : high;
                        }
                        a_tally.that("NiFloatInterpolator::value (between linear keys)",
                            own.value >= low - 0.01F && own.value <= high + 0.01F,
                            std::format("{} between {} and {}", own.value, low, high));
                    }
                }
            } else if (name == "NiColorInterpolator") {
                const auto& own = *reinterpret_cast<const RE::NiColorInterpolator*>(address);
                const auto* data = own.data.get();
                a_tally.that("NiColorInterpolator::data", !data || className(data) == "NiColorData", data ? className(data) : "null");
                a_tally.that("NiColorInterpolator::value",
                    std::isfinite(own.value.r) && std::isfinite(own.value.g) && std::isfinite(own.value.b) && std::isfinite(own.value.a),
                    std::format("{} {} {} {}", own.value.r, own.value.g, own.value.b, own.value.a));
                if (data && className(data) == "NiColorData") {
                    const auto why = judgeKeys(data->numKeys, data->keys, data->keyType, data->keySize, 16);
                    a_tally.that("NiColorData::keys", why.empty(), why);
                    a_tally.that("NiColorInterpolator::lastIndex", own.lastIndex <= data->numKeys, std::format("{} of {}", own.lastIndex, data->numKeys));
                }
            }
        }

        void readControllers(Tally& a_tally, const RE::NiObjectNET& a_object)
        {
            const auto* controller = a_object.controllers.get();
            for (int i = 0; controller && i < 32; ++i, controller = controller->next.get()) {
                readController(a_tally, *controller);
            }
        }

        /**
         * A particle system's data: the live particles are the first activeVertexCount of vertexCount, each with a place and a
         * radius.
         */
        void readParticles(Tally& a_tally, const RE::BSGeometry& a_geometry)
        {
            const auto at = reinterpret_cast<std::uintptr_t>(&a_geometry) + (REL::Module::IsVR() ? 0x1A0 : 0x160);
            const auto address = REL::guarded_read<std::uintptr_t>(at).value_or(0);
            const auto name = address ? className(reinterpret_cast<const void*>(address)) : std::string();
            if (!name.ends_with("Data") || !name.contains("P")) {
                return;
            }
            const auto& data = *reinterpret_cast<const RE::NiParticlesData*>(address);
            a_tally.that("NiParticlesData::activeVertexCount",
                data.activeVertexCount <= data.vertexCount,
                std::format("{} of {} in a {}", data.activeVertexCount, data.vertexCount, name));
            std::string wrong;
            for (std::uint32_t i = 0; i < data.activeVertexCount && data.activeVertexCount <= data.vertexCount; ++i) {
                const auto place = data.vertices ? REL::guarded_read<RE::NiPoint3>(reinterpret_cast<std::uintptr_t>(data.vertices + i)) : std::nullopt;
                const auto radius = data.radii ? REL::guarded_read<float>(reinterpret_cast<std::uintptr_t>(data.radii + i)) : std::nullopt;
                const auto size = data.sizes ? REL::guarded_read<float>(reinterpret_cast<std::uintptr_t>(data.sizes + i)) : std::optional(1.0F);
                if (!place || !std::isfinite(place->x + place->y + place->z) || !radius || !(*radius >= 0.0F && *radius < 1.0e5F) || !size || !(*size >= 0.0F && *size < 1.0e4F)) {
                    wrong = std::format("particle {} of {}: radius {}, size {}", i, data.activeVertexCount, radius.value_or(-1.0F), size.value_or(-1.0F));
                    break;
                }
            }
            if (data.activeVertexCount) {
                a_tally.that("NiParticlesData::vertices, radii, sizes", wrong.empty(), wrong);
            }
        }

        void readEffect(Tally& a_tally, const RE::BSEffectShaderProperty& a_property)
        {
            if (a_property.envCubeEmitter) {
                const auto name = className(a_property.envCubeEmitter);
                a_tally.that("BSEffectShaderProperty::envCubeEmitter", name.starts_with("BSParticleShader") && name.ends_with("Emitter"), name);
            }
            if (a_property.externalEmitColor) {
                const auto color = REL::guarded_read<RE::NiColor>(reinterpret_cast<std::uintptr_t>(a_property.externalEmitColor));
                a_tally.that("BSEffectShaderProperty::externalEmitColor",
                    color && color->r >= 0.0F && color->g >= 0.0F && color->b >= 0.0F && color->r + color->g + color->b < 1.0e4F,
                    color ? std::format("{} {} {}", color->r, color->g, color->b) : "unreadable");
            }
        }

        void readLight(Tally& a_tally, const RE::BSLight& a_light)
        {
            const auto* light = a_light.light.get();
            if (className(light) != "NiSpotLight") {
                return;
            }
            const auto& own = *static_cast<const RE::NiSpotLight*>(light);
            const float length = std::sqrt(own.worldDir.x * own.worldDir.x + own.worldDir.y * own.worldDir.y + own.worldDir.z * own.worldDir.z);
            a_tally.that("NiSpotLight::worldDir", isNear(length, 1.0F, 0.01F), std::format("{} long", length));
            a_tally.that("NiSpotLight::outerSpotAngle, innerSpotAngle",
                own.innerSpotAngle >= 0.0F && own.innerSpotAngle <= own.outerSpotAngle && own.outerSpotAngle <= 180.0F,
                std::format("{} inside {}", own.innerSpotAngle, own.outerSpotAngle));
            a_tally.that("NiSpotLight::spotExponent", own.spotExponent >= 0.0F && own.spotExponent <= 128.0F, std::format("{}", own.spotExponent));
        }

        void readPrecipitation(Tally& a_tally)
        {
            const auto* sky = RE::Sky::GetSingleton();
            const auto* rain = sky ? sky->precip : nullptr;
            if (!rain || !rain->particles) {
                return;
            }
            const std::string_view map = rain->wetnessEnvMap.c_str();
            a_tally.that("Precipitation::wetnessEnvMap", map.empty() || map.ends_with(".dds") || map.ends_with(".DDS"), std::string(map));
            const auto isFactor = [](const float a_value) {
                return a_value >= 0.0F && a_value < 1000.0F;
            };
            a_tally.that("Precipitation::precipFadeScale, prevPrecipFade, prevPrecipOcclusion",
                isFactor(rain->precipFadeScale) && isFactor(rain->prevPrecipFade) && rain->prevPrecipOcclusion >= 0.0F && rain->prevPrecipOcclusion <= 1.01F,
                std::format("{} and {}, occlusion {}", rain->precipFadeScale, rain->prevPrecipFade, rain->prevPrecipOcclusion));
            a_tally.that("Precipitation::precipUpdateValue", rain->precipUpdateValue > 0.0F && rain->precipUpdateValue < 1.0e5F, std::format("{}", rain->precipUpdateValue));
        }

        /**
         * The world's and the first person's scenes, the lights and the sky's rain or snow.
         */
        Step scene(Context& ctx)
        {
            auto* state = RE::BSShaderManager::State::GetSingleton();
            auto* root = state ? state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld) : nullptr;
            if (className(root) != "ShadowSceneNode") {
                return Step::fail("the world's scene root is a " + className(root));
            }
            Tally tally;
            std::uint32_t walked = 0;
            std::vector<RE::NiAVObject*> queue{ root, RE::PlayerCharacter::GetSingleton()->Get3D(true) };
            for (std::size_t i = 0; i < queue.size() && i < 60000; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                ++walked;
                readControllers(tally, *object);
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        queue.push_back(child.get());
                    }
                }
                for (std::uint32_t j = 0; object->extra && j < object->extra->size(); ++j) {
                    if (const auto* extra = (*object->extra)[j]; className(extra) == "BSSegmentDataStorage") {
                        const auto name = className(static_cast<const RE::BSSegmentDataStorage*>(extra)->segmentData);
                        tally.that("BSSegmentDataStorage::segmentData", name == "BSGeometrySegmentData", name);
                    }
                }
                if (auto* geometry = object->IsGeometry()) {
                    if (className(geometry).contains("Particle")) {
                        readParticles(tally, *geometry);
                    }
                    for (const auto& property : geometry->GetRuntimeData().properties) {
                        if (property) {
                            readControllers(tally, *property);
                            if (className(property.get()) == "BSEffectShaderProperty") {
                                readEffect(tally, *static_cast<const RE::BSEffectShaderProperty*>(property.get()));
                            }
                        }
                    }
                }
            }
            for (const auto* list : { &root->nonShadowLights, &root->shadowLights }) {
                for (const auto& light : *list) {
                    if (light) {
                        readLight(tally, *light);
                    }
                }
            }
            readPrecipitation(tally);
            ctx.note("walked", std::format("{} objects", walked));
            if (!tally.has("NiFloatInterpolator::data")) {
                return Step::fail("nothing in the scene is animated");
            }
            return tally.result(ctx);
        }

        REBENCH_PROBE("R25", "names-animated", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the named members of the interpolators and their keys, particle data, effect shader properties, spot lights and precipitation in "
                               "the world's scene, by RTTI, order and range",
            },
            [](Context& ctx) -> Step {
                return scene(ctx);
            });

        /**
         * ExtraActivateRef's list is the one GetActivateParentList gives, on every reference that has one; and ExtraFlags holds
         * the bits SetExtraFlag sets and GetExtraFlag reads.
         */
        Step extras(Context& ctx)
        {
            Tally tally;
            const auto [forms, lock] = RE::TESForm::GetAllForms();
            std::vector<RE::TESObjectREFR*> all;
            {
                const RE::BSAutoReadLock guard{ lock.get() };
                for (const auto& [id, form] : *forms) {
                    if (form && form->IsReference()) {
                        all.push_back(static_cast<RE::TESObjectREFR*>(form));
                    }
                }
            }
            for (auto* reference : all) {
                if (!reference->extraList) {
                    continue;
                }
                if (const auto* extra = reference->extraList->GetByType<RE::ExtraActivateRef>()) {
                    const auto* list = reference->extraList->GetActivateParentList();
                    tally.that("ExtraActivateRef::parents", static_cast<const void*>(&extra->parents) == list, std::format("{:08X}: the list isn't at 20", reference->GetFormID()));
                    tally.that("ExtraActivateRef::flags", extra->flags <= 3, std::format("{}", extra->flags));
                }
                if (const auto* extra = reference->extraList->GetByType<RE::ExtraFlags>()) {
                    const auto bits = extra->flags;
                    bool same = true;
                    for (std::uint32_t bit = 0; bit < 32; ++bit) {
                        same &= reference->extraList->GetExtraFlag(1U << bit) == ((bits >> bit & 1) != 0);
                    }
                    tally.that("ExtraFlags::flags", same, std::format("{:08X} of {:08X}: not what GetExtraFlag gives", bits, reference->GetFormID()));
                }
            }
            ctx.note("references", std::format("{}", all.size()));
            auto& own = *RE::PlayerCharacter::GetSingleton()->extraList;
            constexpr std::uint32_t BIT = 0x20000000;
            if (!own.GetExtraFlag(BIT)) {
                own.SetExtraFlag(BIT, true);
                const auto* made = own.GetByType<RE::ExtraFlags>();
                const bool isSet = made && (made->flags & BIT) != 0;
                own.SetExtraFlag(BIT, false);
                const auto* after = own.GetByType<RE::ExtraFlags>();
                tally.that("ExtraFlags::flags (set and cleared)", isSet && (!after || (after->flags & BIT) == 0), std::format("set {}, still there {}", isSet, after != nullptr));
            }
            if (!tally.has("ExtraActivateRef::parents")) {
                return Step::fail("no reference has an activate parent");
            }
            return tally.result(ctx);
        }

        REBENCH_PROBE("R25", "names-activation", Safety::Mutating,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "ExtraActivateRef and ExtraFlags as GetActivateParentList, GetExtraFlag and SetExtraFlag read and write them",
            },
            [](Context& ctx) -> Step {
                return extras(ctx);
            });
    }
}
