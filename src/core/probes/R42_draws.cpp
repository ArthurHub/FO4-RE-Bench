// Functions that draw, each judged by an effect of its own: how many draws the thread that runs it gives the Direct3D context, or what it
// writes for the draws.

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>

#include "RE/Bethesda/BSShaderUtil.h"

#include "core/re/DrawCount.h"

#include "core/probes/R42_common.h"

namespace re_bench::probe::r42
{
    namespace
    {
        // set while the draws are counted: a call that began before has nothing to compare with
        std::atomic<bool> g_counting{ false };

        /**
         * One call is one instanced draw. The shadow state's flush before it draws nothing. A thread with a context of its own on 1.10.984 and
         * later isn't counted.
         */
        Judge judgeInstanced(const Call&)
        {
            if (!g_counting.load(std::memory_order_acquire)) {
                return {};
            }
            return [before = re::ownDraws().instanced](const Call& a_done, EffectTally& a_tally) {
                const auto made = re::ownDraws().instanced - before;
                if (made == 0 && REL::Module::IsNG()) {
                    return;
                }
                a_tally.check(made == 1, [&] {
                    return std::format("a call with {} instances makes {} instanced draws", number<std::uint32_t>(a_done, 4), made);
                });
                a_tally.changed();
            };
        }

        /**
         * The rain's own projection of the map of what shelters it, in the shader of the emitter it is drawn with.
         */
        Judge judgeOcclusionMap(const Call& a_call)
        {
            const auto* emitter = arg<void>(a_call, 1);
            if (!emitter) {
                return {};
            }
            const auto projection = [emitter] {
                return at<std::array<float, 16>>(emitter, 0xED0);
            };
            using Bits = std::array<std::uint32_t, 16>;
            return [projection, before = std::bit_cast<Bits>(projection())](const Call&, EffectTally& a_tally) {
                const auto now = projection();
                const bool usable = std::ranges::all_of(now, [](const float a_one) {
                    return std::isfinite(a_one);
                }) && std::ranges::any_of(now, [](const float a_one) {
                    return !isNear(a_one, 0.0F, 1e-9F);
                });
                a_tally.check(usable, "the emitter has no projection");
                if (before != std::bit_cast<Bits>(now)) {
                    a_tally.changed();
                }
            };
        }

#ifdef ENABLE_FALLOUT_VR
        /**
         * A pass group's draws: none for a group without passes. A group that is drawn leaves the state without a shader.
         */
        Judge judgeGroup(const Call& a_call)
        {
            if (!g_counting.load(std::memory_order_acquire)) {
                return {};
            }
            // a group's four lists of passes, each a pointer, its room and its size
            const auto* group = arg<std::byte>(a_call, 0) + number<std::uint8_t>(a_call, 1) * std::size_t{ 0x678 };
            std::uint32_t passes = 0;
            for (std::size_t list = 0; list < 4; ++list) {
                passes += at<std::uint32_t>(group, 0x630 + list * 0x18);
            }
            const auto* state = arg<RE::BSShaderUtil::SceneRenderState>(a_call, 2);
            return [state, passes, before = re::ownDraws().all()](const Call&, EffectTally& a_tally) {
                const auto made = re::ownDraws().all() - before;
                if (passes == 0) {
                    a_tally.check(made == 0, [&] {
                        return std::format("a group without passes makes {} draws", made);
                    });
                    return;
                }
                a_tally.check(!state->shader && state->technique == 0 && !state->material, "the state keeps a shader, technique or material after the group");
                if (made > 0) {
                    a_tally.changed();
                }
            };
        }

        /**
         * The two meshes that hide what the lenses don't show: a draw for the first, and one for the second while it is asked for.
         */
        Judge judgeHiddenArea(const Call&)
        {
            if (!g_counting.load(std::memory_order_acquire)) {
                return {};
            }
            static REL::Relocation<bool*> enabled{ REL::VariantID(0, 0, 0x388BB00) };
            static REL::Relocation<bool*> second{ REL::VariantID(0, 0, 0x388BB18) };
            static REL::Relocation<void**> shader{ REL::VariantID(0, 0, 0x6233D78) };
            static REL::Relocation<void**> mesh{ REL::VariantID(0, 0, 0x6235AA0) };
            const std::uint32_t wanted = *enabled && *shader && *mesh ? (*second ? 2U : 1U) : 0U;
            return [wanted, before = re::ownDraws().all()](const Call&, EffectTally& a_tally) {
                const auto made = re::ownDraws().all() - before;
                a_tally.check(made == wanted, [&] {
                    return std::format("it makes {} draws, not {}", made, wanted);
                });
                if (made > 0) {
                    a_tally.changed();
                }
            };
        }
#endif

        Rows drawRows()
        {
            return {
                row("BSGraphics::Renderer::DrawInstancedTriShape", Needs::Change, judgeInstanced),
                row("Precipitation::RenderOcclusionMapImpl", Needs::Change, judgeOcclusionMap),
#ifdef ENABLE_FALLOUT_VR
                row("BSShaderAccumulator::RenderGroup", Needs::Change, judgeGroup),
                row("BSGraphics::Renderer::DrawHiddenAreaMesh", Needs::Change, judgeHiddenArea),
#endif
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all(drawRows());
            return all;
        }

        struct Counting
        {
            std::uint32_t frames = 0;
        };

        REBENCH_PROBE("R42", "draw-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .needs = "world",
                .frameBudget = 900,
                .description = "functions that draw make their own draws, counted for ten seconds on the thread that runs them, and the rain's map gets its projection: run it in "
                               "the open while it rains",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& a_ctx) -> Step {
                constexpr std::uint32_t FRAMES = 600;
                auto& state = a_ctx.state<Counting>();
                if (state.frames == 0) {
                    if (!re::startDrawCount()) {
                        return Step::fail("the draws can't be counted: " + re::drawCountFailure());
                    }
                    g_counting.store(true, std::memory_order_release);
                }
                if (++state.frames < FRAMES) {
                    return Step::next();
                }
                g_counting.store(false, std::memory_order_release);
                re::stopDrawCount();
                return watches().judge(a_ctx);
            });
    }
}
