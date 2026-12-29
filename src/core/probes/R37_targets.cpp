// Round 37: the descriptions of the render targets, made once as the game starts, against the textures the renderer made from them; and the
// one triangle two of the shaders keep to cover a whole target.

#include <cstdint>
#include <format>
#include <string>

#include <d3d11.h>

#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSShader.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/DrawWorld.h"

#include "R37_common.h"

namespace re_bench::probe::r37
{
    namespace
    {
        namespace targets = RE::BSShaderRenderTargets;

        const auto& descriptions()
        {
            return RE::BSGraphics::RenderTargetManager::GetSingleton()->renderTargetData;
        }

        std::uint32_t describedCount()
        {
            std::uint32_t count = 0;
            for (const auto& target : descriptions()) {
                count += target.width != 0 && target.height != 0 ? 1 : 0;
            }
            return count;
        }

#ifdef ENABLE_FALLOUT_VR
        EffectTally g_doubleWidth{ Needs::Check };

        /**
         * Four of the scene's targets are as wide as both eyes when the byte is set, and else as one.
         */
        void judgeWidth()
        {
            static const REL::Relocation<std::uint32_t*> eyeWidth{ REL::ID(727143) };
            const auto wanted = *eyeWidth * (targets::GetDoubleWidthVR() ? 2 : 1);
            for (const std::size_t target : { 0x10, 0xF, 3, 1 }) {
                g_doubleWidth.check(descriptions()[target].width == wanted, [&] {
                    return std::format("target {} is {} wide, not {}", target, descriptions()[target].width, wanted);
                });
            }
        }
#endif

        re::EffectWatches& watches()
        {
            static re::EffectWatches all({
                { .binding = "BSShaderRenderTargets::Create",
                    .function =
                        [] {
                            return REL::VariantID(1118299, 2318909, 0x28A4A60).address();
                        },
                    .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2408" },
                    .needs = Needs::Change,
                    .start = [](const Call&) -> Judge {
                        return [before = describedCount()](const Call&, EffectTally& a_tally) {
                            constexpr std::uint32_t FEWEST = 50;
                            const auto after = describedCount();
                            a_tally.check(after >= FEWEST, [&] {
                                return std::format("{} render targets are described after it", after);
                            });
                            if (after > before) {
                                a_tally.changed();
                            }
#ifdef ENABLE_FALLOUT_VR
                            judgeWidth();
#endif
                        };
                    } },
            });
            return all;
        }

        /**
         * How many of the described targets have a texture, and how many of those are as large as described. A mod that scales the scene makes
         * some of them again in another size.
         */
        std::pair<std::uint32_t, std::uint32_t> compareTextures()
        {
            auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
            const auto& made = RE::BSGraphics::RendererData::GetSingleton()->renderTargets;
            std::uint32_t seen = 0;
            std::uint32_t same = 0;
            for (std::size_t i = 0; i < std::size(descriptions()); ++i) {
                const auto platform = manager->GetPlatformTargetFromRenderTarget(static_cast<std::int32_t>(i));
                const auto& wanted = descriptions()[i];
                if (wanted.width == 0 || platform >= std::size(made) || !made[platform].texture) {
                    continue;
                }
                D3D11_TEXTURE2D_DESC desc{};
                reinterpret_cast<ID3D11Texture2D*>(made[platform].texture)->GetDesc(&desc);
                ++seen;
                same += desc.Width == wanted.width && desc.Height == wanted.height ? 1 : 0;
            }
            return { seen, same };
        }

        Step judgeTargets(Context& ctx)
        {
            const auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
            const auto create = REL::VariantID(1118299, 2318909, 0x28A4A60).address();
            const auto [seen, same] = compareTextures();
            ctx.note("the textures", std::format("{} of {} are as large as described", same, seen));
            ctx.note("RenderTargetManager::create", reinterpret_cast<std::uintptr_t>(manager->create) == create ? "is Create" : "is another function");
#ifdef ENABLE_FALLOUT_VR
            ctx.note("BSShaderRenderTargets::GetDoubleWidthVR", g_doubleWidth.text());
            if (g_doubleWidth.state() == EffectState::Wrong) {
                return Step::fail("GetDoubleWidthVR: " + g_doubleWidth.text());
            }
#endif
            if (seen == 0 || same * 10 < seen * 9) {
                return Step::fail(std::format("only {} of {} render targets are as large as Create described them", same, seen));
            }
            return watches().judge(ctx);
        }

        /**
         * One triangle, on its own: what covers a whole target without a second one.
         */
        template <class T>
        void judgeTriangle(Verdict& a_verdict, const std::string_view a_binding, const RE::BSShaderManager::ShaderEnum a_kind)
        {
            EffectTally tally(Needs::Check);
            auto* shader = static_cast<T*>(RE::BSShaderManager::GetShader(a_kind));
            if (shader) {
#ifdef ENABLE_FALLOUT_VR
                auto* shape = shader->screenTriShape.get();
#else
                auto* shape = shader->GetMember(&T::screenTriShape).get();
#endif
                const bool isShape = isA(shape, "BSTriShape");
                tally.check(isShape, "the member is no BSTriShape");
                if (isShape) {
                    const auto count = shape->GetTriShapeRuntimeData().numTriangles;
                    tally.check(count == 1, [&] {
                        return std::format("the shape has {} triangles", count);
                    });
                }
            }
            a_verdict.add(a_binding, tally);
        }

        Step judgeTriangles(Context& ctx)
        {
            Verdict verdict(ctx);
            judgeTriangle<RE::BSDFCompositeShader>(verdict, "BSDFCompositeShader::screenTriShape", RE::BSShaderManager::ShaderEnum::kDFComposite);
            judgeTriangle<RE::BSFaceCustomizationShader>(verdict, "BSFaceCustomizationShader::screenTriShape", RE::BSShaderManager::ShaderEnum::kFaceCustomization);
            return verdict.step();
        }
    }

    REBENCH_PROBE("R37", "render-targets", Safety::Safe,
        {
            .kind = Kind::Load,
            .description = "BSShaderRenderTargets::Create fills the empty table of descriptions, and the renderer's textures are as large as it says",
            .atLoad =
                [] {
                    watches().install(true);
                },
        },
        judgeTargets);

    REBENCH_PROBE("R37", "screen-triangles", Safety::Safe,
        {
            .kind = Kind::Read,
            .description = "the triangle the composite's and the face's shader keep, by its type information and its count",
        },
        judgeTriangles);
}
