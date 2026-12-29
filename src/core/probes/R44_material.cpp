// A material file's data on a shape: a lighting property of the bench's own takes it, on a stand-in for the shape that nothing draws.

#include <array>
#include <cstdint>
#include <format>
#include <string>

#include "RE/Bethesda/BGSTextureSet.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSShaderMaterial.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BSTextureSet.h"
#include "RE/NetImmerse/NiAlphaProperty.h"

#include "core/probes/R44_common.h"

namespace re_bench::probe::r44
{
    namespace
    {
        constexpr std::array<const char*, 3> MATERIALS{ "Materials\\Weapons\\10mmPistol\\10mmPistol.BGSM",
            "Materials\\Weapons\\10mmPistol\\10mmPistolReceiver.BGSM",
            "Materials\\Architecture\\Buildings\\Concrete01.BGSM" };

        /**
         * The data of a material file, on the stack as the engine keeps it, and gone with it.
         */
        class OwnData
        {
        public:
            OwnData()
            {
                _data->ctor();
            }

            OwnData(const OwnData&) = delete;
            OwnData& operator=(const OwnData&) = delete;

            ~OwnData()
            {
                _data->dtor();
            }

            RE::BSShaderData& operator*()
            {
                return *_data;
            }

            RE::BSShaderData* operator->()
            {
                return &*_data;
            }

        private:
            Blank<RE::BSShaderData> _data;
        };

        /**
         * A shape with normals and coordinates, its two properties, and a note of the alpha property it is given.
         */
        class FakeShape : public FakeGeometry
        {
        public:
            explicit FakeShape(RE::BSLightingShaderProperty* a_property, RE::NiAlphaProperty* a_alpha = nullptr)
                : FakeGeometry(a_property)
            {
                constexpr std::uint64_t LAYOUT = 0x0481200000000000;
                answer(AS_TRI_SHAPE, &itself);
                answer(AS_PARTICLES, &nothing);
                answer(REL::Module::IsVR() ? 0x2D : 0x2A, &attach);
                answer(REL::Module::IsVR() ? 0x30 : 0x2D, &hide);
                member<std::uint64_t>(onNode(0x150)) = LAYOUT;
                member<RE::NiAlphaProperty*>(onNode(0x130)) = a_alpha;
            }

            ~FakeShape()
            {
                given() = nullptr;
            }

            RE::NiPointer<RE::NiAlphaProperty>& given()
            {
                return member<RE::NiPointer<RE::NiAlphaProperty>>(GIVEN);
            }

            std::uint32_t& times()
            {
                return member<std::uint32_t>(TIMES);
            }

        private:
            static constexpr std::size_t AS_TRI_SHAPE = 10;
            static constexpr std::size_t AS_PARTICLES = 16;
            static constexpr std::size_t GIVEN = 0x2E0;
            static constexpr std::size_t TIMES = 0x2E8;

            static void attach(void* a_shape, RE::NiAlphaProperty* a_property)
            {
                at<RE::NiPointer<RE::NiAlphaProperty>>(a_shape, GIVEN).reset(a_property);
                ++at<std::uint32_t>(a_shape, TIMES);
            }

            static void hide(void*, bool)
            {}
        };

        /**
         * Every value the property and its material have to have from the data.
         */
        std::array<float, 14> valuesOf(const RE::BSShaderData& a_data)
        {
            return { a_data.smoothness,
                a_data.fresnelPower_ShaderDataEntry,
                a_data.specularColor.r,
                a_data.specularColor.g,
                a_data.specularColor.b,
                a_data.specularMult,
                a_data.lookupScale,
                a_data.alpha,
                a_data.emittanceColor.r,
                a_data.emittanceColor.g,
                a_data.emittanceColor.b,
                a_data.emittanceMult,
                a_data.noFade ? 1.0F : 0.0F,
                a_data.modelSpaceNormals ? 1.0F : 0.0F };
        }

        std::array<float, 14> valuesOf(const RE::BSLightingShaderProperty& a_property)
        {
            constexpr std::uint32_t NO_FADE = 0x23;
            constexpr std::uint32_t MODEL_SPACE_NORMALS = 0xC;
            const auto& material = *static_cast<const RE::BSLightingShaderMaterialBase*>(a_property.material);
            const auto flags = at<std::uint64_t>(&a_property, 0x30);
            const auto isSet = [&](const std::uint32_t a_bit) {
                return ((flags >> a_bit) & 1) != 0 ? 1.0F : 0.0F;
            };
            return { material.smoothness,
                material.fresnelPower,
                material.specularColor.r,
                material.specularColor.g,
                material.specularColor.b,
                material.specularColorScale,
                material.lookupScale,
                material.materialAlpha,
                a_property.emitColor->r,
                a_property.emitColor->g,
                a_property.emitColor->b,
                a_property.emitColorScale,
                isSet(NO_FADE),
                isSet(MODEL_SPACE_NORMALS) };
        }

        /**
         * A set's first texture, or nothing without a set.
         */
        std::string firstTexture(RE::BSTextureSet* a_set)
        {
            const char* path = a_set ? a_set->GetTextureFilename(static_cast<RE::BSShaderProperty::TextureTypeEnum>(0)) : nullptr;
            return path ? path : "";
        }

        void judgeProperty(Checks& a_tally, const std::string_view a_binding, const RE::BSLightingShaderProperty& a_property, const RE::BSShaderData& a_data)
        {
            const auto& material = *static_cast<const RE::BSLightingShaderMaterialBase*>(a_property.material);
            const auto have = valuesOf(a_property);
            const auto wanted = valuesOf(a_data);
            a_tally.check(a_binding, sameNumbers(have, wanted), [&] {
                return std::format("the property has {}, not {}", numbers(have), numbers(wanted));
            });
            const auto texture = firstTexture(material.textureSet.get());
            const auto other = firstTexture(a_data.textureSet.get());
            a_tally.check(a_binding, texture == other, [&] {
                return std::format("the material's first texture is '{}', not '{}'", texture, other);
            });
        }

        RE::NiPointer<RE::BSLightingShaderProperty> makeProperty(const char* a_name)
        {
            RE::NiPointer<RE::BSLightingShaderProperty> property(RE::BSLightingShaderProperty::Create());
            property->name = a_name;
            return property;
        }

        /**
         * The data's numbers, which are the bench's own, go into the property and a new material, with the data's textures. The shape gets an
         * alpha property when the data blends or tests, loses one it doesn't need, and a swap leaves blending out for what is no decal. A
         * property without a name is left alone.
         */
        void judgeApply(Checks& a_tally, const char* a_path)
        {
            constexpr auto BINDING = "BSShaderData::ApplyMaterialData";
            constexpr std::uint16_t BLENDS = 1U << 0;
            constexpr std::uint16_t TESTS = 1U << 9;
            constexpr std::int8_t THRESHOLD = 77;

            struct Case
            {
                bool blends;
                bool tests;
                bool isSwap;
                std::uint32_t attached;
                std::uint16_t flags;
            };

            constexpr std::array<Case, 4> CASES{
                { { true, true, false, 1, BLENDS | TESTS }, { false, true, false, 1, TESTS }, { false, false, false, 0, 0 }, { true, false, true, 0, 0 } }
            };
            for (const auto& one : CASES) {
                OwnData data;
                if (RE::BSMaterialDB::Demand(a_path, *data, false) != 0) {
                    a_tally.leave({ BINDING }, "the material doesn't load a second time");
                    return;
                }
                data->smoothness = 0.625F;
                data->fresnelPower_ShaderDataEntry = 3.5F;
                data->specularColor = { 0.25F, 0.5F, 0.75F };
                data->specularMult = 2.25F;
                data->lookupScale = 0.375F;
                data->alpha = 0.4375F;
                data->emittanceColor = { 0.125F, 0.875F, 0.3125F };
                data->emittanceMult = 1.75F;
                data->noFade = one.blends;
                data->modelSpaceNormals = one.tests;
                data->decal = false;
                data->alphaBlend = one.blends;
                data->alphaTest = one.tests;
                data->alphaTestRef = THRESHOLD;
                const auto property = makeProperty("REBenchMaterial");
                FakeShape shape(property.get());
                data->ApplyMaterialData(shape.as<RE::BSGeometry>(), one.isSwap);
                judgeProperty(a_tally, BINDING, *property, *data);
                const auto* alpha = shape.given().get();
                const auto flags = alpha ? at<std::uint16_t>(alpha, 0x28) & (BLENDS | TESTS) : 0;
                a_tally.check(BINDING, shape.times() == one.attached && (alpha != nullptr) == (one.attached != 0) && flags == one.flags, [&] {
                    return std::format("with blending {}, a test {}, a swap {}: {} alpha properties with the flags {:#x}", one.blends, one.tests, one.isSwap, shape.times(), flags);
                });
                a_tally.check(BINDING, !alpha || at<std::int8_t>(alpha, 0x2A) == THRESHOLD, "the alpha test has another threshold");
            }
            {
                OwnData data;
                Fake<0x40> alpha;
                alpha.member<std::uint32_t>(8) = 1000;
                const auto property = makeProperty("REBenchMaterial");
                FakeShape shape(property.get(), alpha.as<RE::NiAlphaProperty>());
                data->alphaBlend = false;
                data->alphaTest = false;
                data->ApplyMaterialData(shape.as<RE::BSGeometry>(), false);
                a_tally.check(BINDING, shape.times() == 1 && !shape.given(), "a shape that needs no alpha property keeps it");
            }
            {
                OwnData data;
                const auto property = makeProperty("");
                const auto* before = property->material;
                FakeShape shape(property.get());
                data->ApplyMaterialData(shape.as<RE::BSGeometry>(), false);
                a_tally.check(BINDING, property->material == before && shape.times() == 0, "a property without a name gets a material");
            }
        }

        /**
         * A property that has the name of a material file gets what the file says; one with the name of no file keeps its material.
         */
        void judgeLoad(Checks& a_tally, const char* a_path)
        {
            constexpr auto BINDING = "BSShaderData::LoadAndApplyMaterialData";
            OwnData data;
            if (RE::BSMaterialDB::Demand(a_path, *data, false) != 0) {
                a_tally.leave({ BINDING }, "the material doesn't load a second time");
                return;
            }
            const auto property = makeProperty(a_path);
            const auto plain = valuesOf(*property);
            FakeShape shape(property.get());
            RE::BSShaderData::LoadAndApplyMaterialData(shape.as<RE::BSGeometry>());
            judgeProperty(a_tally, BINDING, *property, *data);
            a_tally.check(BINDING, !sameNumbers(plain, valuesOf(*data)), "the file says the same as a new property, so nothing is shown");

            constexpr auto* NO_FILE = "Materials\\REBench\\NoSuchFile.BGSM";
            OwnData none;
            if (RE::BSMaterialDB::Demand(NO_FILE, *none, false) == 0) {
                return;
            }
            const auto lost = makeProperty(NO_FILE);
            const auto* before = lost->material;
            FakeShape other(lost.get());
            RE::BSShaderData::LoadAndApplyMaterialData(other.as<RE::BSGeometry>());
            a_tally.check(BINDING, lost->material == before && other.times() == 0, "a name without a file changes the property");
        }

        Step judgeMaterial(Context& a_ctx)
        {
            Checks tally;
            const char* path = nullptr;
            for (const auto* one : MATERIALS) {
                OwnData data;
                if (RE::BSMaterialDB::Demand(one, *data, false) == 0 && !firstTexture(data->textureSet.get()).empty()) {
                    path = one;
                    break;
                }
            }
            if (!path) {
                return Step::skip("none of the game's materials the probe knows is there");
            }
            judgeApply(tally, path);
            judgeLoad(tally, path);
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R44", "own-material", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .description = "own calls on a lighting property and a stand-in for its shape: what they get from a material's data, and from the file of a name" },
            judgeMaterial);
    }
}
