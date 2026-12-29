// Round 37, flat only: the technique the derived shaders keep, by BSShader's GetMember; and two draws of the frame that VR doesn't have,
// RenderNormals and NVIDIA's ambient occlusion.

#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSShader.h"
#include "RE/Bethesda/BSShaderAccumulator.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/DrawWorld.h"

#include "core/probes/R37_common.h"
#include "core/re/DrawCount.h"
#include "core/re/SlotSwap.h"

namespace re_bench::probe::r37
{
    namespace
    {
        using Kinds = RE::BSShaderManager::ShaderEnum;

        /**
         * One shader class: its object, its vtable, and its members as GetMember gives them. `decl` is null where the class has none that a
         * technique gives.
         */
        struct Shader
        {
            std::string_view name;
            Kinds kind;
            std::uintptr_t (*table)();
            std::uint32_t (*technique)(RE::BSShader*);
            std::uint32_t (*decl)(RE::BSShader*);
            // the part of the technique that decl has to be
            std::uint32_t declMask = 0;
        };

        template <class T>
        std::uintptr_t tableOf()
        {
            return T::VTABLE[0].address();
        }

        template <class T>
        std::uint32_t techniqueOf(RE::BSShader* a_shader)
        {
            return static_cast<T*>(a_shader)->GetMember(&T::currentTechniqueID);
        }

        template <class T>
        std::uint32_t declOf(RE::BSShader* a_shader)
        {
            return static_cast<T*>(a_shader)->GetMember(&T::currentDecl);
        }

        template <class T>
        constexpr Shader shader(const std::string_view a_name, const Kinds a_kind)
        {
            return { a_name, a_kind, &tableOf<T>, &techniqueOf<T>, nullptr };
        }

        constexpr std::array SHADERS{
            shader<RE::BSEffectShader>("BSEffectShader", Kinds::kEffect),
            shader<RE::BSDistantTreeShader>("BSDistantTreeShader", Kinds::kDistantTree),
            shader<RE::BSParticleShader>("BSParticleShader", Kinds::kParticle),
            shader<RE::BSDFPrePassShader>("BSDFPrePassShader", Kinds::kDFPrepass),
            shader<RE::BSBloodSplatterShader>("BSBloodSplatterShader", Kinds::kBloodSpatter),
            shader<RE::BSWaterShader>("BSWaterShader", Kinds::kWater),
            Shader{ "BSDFCompositeShader", Kinds::kDFComposite, &tableOf<RE::BSDFCompositeShader>, &techniqueOf<RE::BSDFCompositeShader>, &declOf<RE::BSDFCompositeShader>, 7 },
            Shader{ "BSFaceCustomizationShader",
                Kinds::kFaceCustomization,
                &tableOf<RE::BSFaceCustomizationShader>,
                &techniqueOf<RE::BSFaceCustomizationShader>,
                &declOf<RE::BSFaceCustomizationShader>,
                0 },
        };

        struct Technique
        {
            re::SlotSwap swap;
            EffectTally tally{ Needs::Change };
        };

        std::array<Technique, SHADERS.size()>& techniques()
        {
            static std::array<Technique, SHADERS.size()> all;
            return all;
        }

        /**
         * In the place of a shader's SetupTechnique: once it has worked, the member is the technique that was given. A technique whose shaders
         * are missing leaves the member alone. Judged on the game's thread only, as the object is shared.
         */
        bool setupTechnique(const std::size_t a_index, RE::BSShader* a_shader, const std::uint32_t a_technique)
        {
            const auto& row = SHADERS[a_index];
            auto& own = techniques()[a_index];
            const auto call = reinterpret_cast<bool (*)(RE::BSShader*, std::uint32_t)>(own.swap.original());
            const auto before = row.technique(a_shader);
            const bool answer = call(a_shader, a_technique);
            if (!answer || !own.tally.wantsMore() || GetCurrentThreadId() != RE::Main::GetSingleton()->threadID) {
                return answer;
            }
            own.tally.check(RE::BSShaderManager::GetShader(row.kind) == a_shader, "it is another object than the game's shader of the kind");
            own.tally.became("the technique", before, row.technique(a_shader), a_technique);
            if (row.decl) {
                own.tally.check(row.decl(a_shader) == (a_technique & row.declMask), "currentDecl isn't what the technique gives");
            }
            return answer;
        }

        template <std::size_t I>
        bool techniqueHook(RE::BSShader* a_shader, const std::uint32_t a_technique)
        {
            return setupTechnique(I, a_shader, a_technique);
        }

        template <std::size_t... I>
        constexpr std::array<bool (*)(RE::BSShader*, std::uint32_t), SHADERS.size()> techniqueHooks(std::index_sequence<I...>)
        {
            return { &techniqueHook<I>... };
        }

        constexpr auto TECHNIQUE_HOOKS = techniqueHooks(std::make_index_sequence<SHADERS.size()>{});

        /**
         * Puts the hooks in the shaders' tables, slot 2, for 180 frames.
         */
        Step watchTechniques(Context& ctx)
        {
            constexpr std::uint32_t FRAMES = 180;
            const auto takeBack = [] {
                for (auto& own : techniques()) {
                    own.swap.takeBack();
                }
            };
            if (ctx.step() == 0) {
                for (std::size_t i = 0; i < SHADERS.size(); ++i) {
                    auto& own = techniques()[i];
                    if (!own.swap.put(SHADERS[i].table() + 0x10, reinterpret_cast<const void*>(TECHNIQUE_HOOKS[i]))) {
                        takeBack();
                        return Step::fail(std::string(SHADERS[i].name) + ": " + own.swap.failure());
                    }
                }
                return Step::next();
            }
            if (ctx.step() < FRAMES) {
                return Step::next();
            }
            takeBack();
            Verdict verdict(ctx);
            for (std::size_t i = 0; i < SHADERS.size(); ++i) {
                verdict.add(std::string(SHADERS[i].name) + "::GetMember", techniques()[i].tally);
            }
            return verdict.step();
        }

        // =====================================================================================================
        // Two draws of the frame

        constexpr std::int32_t REFRACTION_NORMALS = 0xE;
        std::atomic<bool> g_isCounting{ false };

        /**
         * How many passes one of the accumulator's two groups for refraction has.
         */
        std::uint32_t countOf(const void* a_accumulator, const std::size_t a_group)
        {
            return at<const std::uint32_t>(at<const void* const>(a_accumulator, a_group), 0x1C);
        }

        /**
         * With something in either group, the draws go into the refraction normals: the second group always, the first only when the frame
         * has drawn into them before. The answer is always false.
         */
        Judge judgeNormals(const Call& a_call)
        {
            static const REL::Relocation<bool*> hasNormals{ REL::VariantID(1192956, 2713323, 0) };
            const auto* accumulator = arg<const void>(a_call, 0);
            const bool draws = countOf(accumulator, 0x448) > 0 || (*hasNormals && countOf(accumulator, 0x450) > 0);
            const auto* context = RE::BSGraphics::GetCurrentContext();
            return [draws, context, before = re::ownDraws().all(), isCounting = g_isCounting.load()](const Call& a_done, EffectTally& a_tally) {
                const auto made = re::ownDraws().all() - before;
                a_tally.check((a_done.result & 0xFF) == 0, "it answers true");
                if (draws) {
                    const auto target = static_cast<std::int32_t>(RE::BSGraphics::RenderTargetManager::GetSingleton()->GetPlatformTargetFromRenderTarget(REFRACTION_NORMALS));
                    a_tally.check(context->shadowState.renderTargets[0] == target, "the first slot doesn't have the refraction normals");
                } else {
                    a_tally.check(made == 0, "it draws with both groups empty");
                }
                if (isCounting && draws && made > 0) {
                    a_tally.changed();
                }
            };
        }

        /**
         * NVIDIA's library draws or dispatches on the context it was made with. What it draws isn't looked at.
         */
        Judge judgeHbao(const Call&)
        {
            if (!g_isCounting.load()) {
                return {};
            }
            return [before = re::ownDraws().all(), isOn = RE::DrawWorld::GetHBAOEnabled()](const Call&, EffectTally& a_tally) {
                a_tally.check(isOn, "it is called with GetHBAOEnabled off");
                if (re::ownDraws().all() > before) {
                    a_tally.changed();
                }
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all({
                { .binding = "BSShaderAccumulator::RenderNormals",
                    .function =
                        [] {
                            return REL::VariantID(346618, 2317883, 0).address();
                        },
                    .prologues = { "48895C2408", "48895C2408", "48895C2408", "" },
                    .needs = Needs::Change,
                    .start = judgeNormals,
                    .shape = re::WatchShape::ThisIntTwoFloats },
                { .binding = "DrawWorld::NvidiaHBAO",
                    .function =
                        [] {
                            return REL::VariantID(253972, 2318304, 0).address();
                        },
                    .prologues = { "488BC448895808", "48895C2408", "48895C2408", "" },
                    .needs = Needs::Change,
                    .start = judgeHbao },
            });
            return all;
        }

        Step watchDraws(Context& ctx)
        {
            constexpr std::uint32_t FRAMES = 90;
            if (ctx.step() == 0) {
                if (!re::startDrawCount()) {
                    return Step::fail("the draws can't be counted: " + re::drawCountFailure());
                }
                g_isCounting.store(true);
                return Step::next();
            }
            if (ctx.step() < FRAMES) {
                return Step::next();
            }
            g_isCounting.store(false);
            re::stopDrawCount();
            ctx.note("GetHBAOEnabled", std::format("{}", RE::DrawWorld::GetHBAOEnabled()));
            return watches().judge(ctx);
        }
    }

    REBENCH_PROBE("R37", "shader-techniques", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "GetMember of the eight shader classes: the technique each keeps is the one its SetupTechnique was just given",
        },
        watchTechniques);

    REBENCH_PROBE("R37", "flat-draws", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "RenderNormals by its groups, its render target and its draws, and NVIDIA's ambient occlusion by its draws",
            .atLoad =
                [] {
                    watches().install(true);
                },
        },
        watchDraws);
}
