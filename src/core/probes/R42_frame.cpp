// What the engine's own calls change in the renderer's state of the frame.

#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSMTAManager.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BSShaderUtil.h"
#include "RE/Bethesda/DrawWorld.h"
#include "RE/Bethesda/PlayerCharacter.h"

#include "core/probes/R42_common.h"

namespace re_bench::probe::r42
{
    namespace
    {
        namespace gfx = RE::BSGraphics;
        namespace draw = RE::DrawWorld;

        /**
         * The place of an index in the sequence of a base that the jitter steps through: its digits mirrored behind the point.
         */
        float mirrored(const std::uint32_t a_index, const std::uint32_t a_base)
        {
            float result = 0.0F;
            float part = 1.0F;
            for (auto rest = a_index; rest > 0; rest /= a_base) {
                part /= static_cast<float>(a_base);
                result += part * static_cast<float>(rest % a_base);
            }
            return result;
        }

        using Matrix = std::array<float, 16>;

        Matrix matrix(const __m128 (&a_from)[4])
        {
            Matrix result{};
            std::memcpy(result.data(), a_from, sizeof(result));
            return result;
        }

        bool same(const Matrix& a_one, const Matrix& a_other)
        {
            return std::memcmp(a_one.data(), a_other.data(), sizeof(Matrix)) == 0;
        }

        /**
         * What the first cached camera sees (VR: of the left eye), or null.
         */
        const gfx::ViewData* firstView(const gfx::State* a_state)
        {
            const auto& cached = a_state->cameraDataCache;
            if (cached.empty()) {
                return nullptr;
            }
#ifdef ENABLE_FALLOUT_VR
            return &cached[0].camViewData[0];
#else
            return &cached[0].camViewData;
#endif
        }

        std::uint32_t framesBegun()
        {
            static REL::Relocation<std::uint32_t*> data{ REL::VariantID(21570, 2704653, 0x65A2B48) };
            return *data;
        }

        Rows frameRows()
        {
            return {
                row("BSGraphics::State::UpdateTemporalData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* state = arg<gfx::State>(a_call, 0);
                        return [state, before = at<std::uint32_t>(state, 0)](const Call&, EffectTally& a_tally) {
                            const bool moves = at<std::uint32_t>(state, offset(0xA8, 0xAC)) != 0 && at<std::uint32_t>(state, offset(0xAC, 0xB0)) == 0;
                            const auto now = at<std::uint32_t>(state, 0);
                            const float x = at<float>(state, 4);
                            const float y = at<float>(state, 8);
                            if (!moves) {
                                a_tally.check(isNear(x, 0.0F, 1e-7F) && isNear(y, 0.0F, 1e-7F), "the jitter isn't 0 while it is off");
                                return;
                            }
                            const float wantedX = (mirrored(now + 1, 2) * 2.0F - 1.0F) / static_cast<float>(at<std::uint32_t>(state, 0x78));
                            const float wantedY = (mirrored(now + 1, 3) * 2.0F - 1.0F) / static_cast<float>(at<std::uint32_t>(state, 0x7C));
                            a_tally.check(now == ((before + 1) & 7), [&] {
                                return std::format("step {} follows step {}", now, before);
                            });
                            a_tally.check(isNear(x, wantedX, 1e-6F) && isNear(y, wantedY, 1e-6F), [&] {
                                return std::format("the jitter of step {} is ({:.7f}, {:.7f}), not ({:.7f}, {:.7f})", now, x, y, wantedX, wantedY);
                            });
                            a_tally.changed();
                        };
                    }),
                row("BSGraphics::State::UpdateAllPreviousFrameCameraData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* state = arg<gfx::State>(a_call, 0);
                        const auto* view = firstView(state);
                        if (!view) {
                            return {};
                        }
                        return [state, current = matrix(view->currentViewProjUnjittered), previous = matrix(view->previousViewProjUnjittered)](const Call&, EffectTally& a_tally) {
                            const auto* now = firstView(state);
                            if (!now) {
                                return;
                            }
                            a_tally.check(same(matrix(now->previousViewProjUnjittered), current), "the first camera's previous matrix isn't what was its current one");
                            a_tally.check(same(matrix(now->currentViewProjUnjittered), matrix(now->viewProjUnjittered)), "its current matrix isn't that of the view");
                            if (!same(previous, current)) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSGraphics::Renderer::Begin",
                    Needs::Change,
                    [](const Call&) -> Judge {
                        return [before = framesBegun()](const Call&, EffectTally& a_tally) {
                            a_tally.became("the number of frames begun", before, framesBegun(), before + 1);
                            a_tally.check(gfx::GetCurrentRendererWindow() != nullptr, "there is no current window");
                        };
                    }),
                row("DrawWorld::Begin",
                    Needs::Change,
                    [](const Call&) -> Judge {
                        const auto* state = gfx::State::GetSingleton();
                        return [state, before = at<std::uint32_t>(state, 0)](const Call&, EffectTally& a_tally) {
                            const auto now = at<std::uint32_t>(state, 0);
                            if (now == before) {
                                // a loading screen's frame does less, and one without jitter can't be told from it
                                return;
                            }
                            const bool inWorld = draw::GetFirstPersonInWorld();
                            a_tally.check(isNear(draw::GetFirstPersonMaxDepth(), inWorld ? 1.0F : 0.01F, 1e-5F) && isNear(draw::GetWorldMinDepth(), inWorld ? 0.0F : 0.01F, 1e-5F),
                                [&] {
                                    return std::format("the depth ranges aren't those of the flag {}", inWorld);
                                });
                            a_tally.check(now == ((before + 1) & 7), [&] {
                                return std::format("the jitter goes from step {} to {}", before, now);
                            });
                            a_tally.changed();
                        };
                    }),
#ifdef ENABLE_FALLOUT_VR
                row("BSBatchRenderer::BeginPass",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* state = arg<RE::BSShaderUtil::SceneRenderState>(a_call, 2);
                        return [state, before = state->technique](const Call& a_done, EffectTally& a_tally) {
                            const bool set = answer(a_done);
                            const auto* shader = set ? arg<RE::BSShader>(a_done, 1) : nullptr;
                            const auto technique = set ? number<std::uint32_t>(a_done, 0) : 0U;
                            a_tally.check(state->shader == shader && state->technique == technique && !state->material, [&] {
                                return std::format("{} is answered, and the technique is {:#x}, or the shader or the material another", set, state->technique);
                            });
                            if (set && before != technique) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSBatchRenderer::RenderPassImmediatelyVR",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        // the pass may be given back while it is drawn
                        const auto* pass = arg<RE::BSRenderPass>(a_call, 0);
                        const auto* state = arg<RE::BSShaderUtil::SceneRenderState>(a_call, 2);
                        const auto* property = static_cast<const RE::BSShaderProperty*>(pass->geometry->GetRuntimeData().properties[1].get());
                        const RE::BSShaderMaterial* material = property ? property->material : nullptr;
                        return [state, shader = pass->shader, technique = pass->technique, material, before = state->material](const Call& a_done, EffectTally& a_tally) {
                            if (!answer(a_done)) {
                                return;
                            }
                            a_tally.check(state->shader == shader && state->technique == technique && state->material == material,
                                "the state after it has another shader, technique or material than the pass");
                            if (before != material) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSShader::BeginTechniqueVR", Needs::Change, after([](const Call& a_done, EffectTally& a_tally) {
                    if (!answer(a_done)) {
                        return;
                    }
                    // a shader starts with the number of its technique
                    const auto* state = arg<RE::BSShaderUtil::SceneRenderState>(a_done, 5);
                    const auto fits = [](const void* a_shader, const std::uint32_t a_wanted) {
                        return a_shader && at<std::uint32_t>(a_shader, 0) == a_wanted;
                    };
                    const bool both = fits(state->vertexShader, number<std::uint32_t>(a_done, 1)) && fits(state->pixelShader, number<std::uint32_t>(a_done, 4));
                    a_tally.check(both, "the state has another vertex or pixel shader than asked for");
                    if (both) {
                        a_tally.changed();
                    }
                })),
#endif
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all(frameRows());
            return all;
        }

        REBENCH_PROBE("R42", "frame-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls change in the renderer's state of the frame: run it after a while in the open, in daylight and with someone near",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& a_ctx) -> Step {
                return watches().judge(a_ctx);
            });

        /**
         * What the depth ranges are, and whether they are those of the flag that chooses them. The game sets the flag right before the draw that
         * takes the ranges from it, so the two fit between frames.
         */
        struct Ranges
        {
            bool inWorld = draw::GetFirstPersonInWorld();
            float firstMax = draw::GetFirstPersonMaxDepth();
            float worldMin = draw::GetWorldMinDepth();

            [[nodiscard]] bool fit() const
            {
                return isNear(firstMax, inWorld ? 1.0F : 0.01F, 1e-5F) && isNear(worldMin, inWorld ? 0.0F : 0.01F, 1e-5F);
            }

            [[nodiscard]] std::string text() const
            {
                return std::format("in the world: {}, the first person to {:.3f}, the world from {:.3f}", inWorld, firstMax, worldMin);
            }
        };

        struct DepthState
        {
            std::string first;
            bool wanted = false;
            std::uint32_t frames = 0;
        };

        /**
         * The flag's setter with the value put back at once, then the ranges for both values: the game takes the flag each frame from a variable
         * of the player's animation graph, which is turned for a few frames.
         */
        Step firstPersonDepth(Context& a_ctx)
        {
            constexpr std::uint32_t MOST_FRAMES = 60;
            auto& state = a_ctx.state<DepthState>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto turn = [player](const bool a_inWorld) {
                player->SetGraphVariableBool("bRenderFirstPersonInWorld", a_inWorld);
            };
            const Ranges now;
            if (state.first.empty()) {
                draw::SetFirstPersonInWorld(!now.inWorld);
                const bool turned = draw::GetFirstPersonInWorld() != now.inWorld;
                draw::SetFirstPersonInWorld(now.inWorld);
                if (!turned || draw::GetFirstPersonInWorld() != now.inWorld) {
                    return Step::fail("the setter doesn't change the flag; " + now.text());
                }
                if (!now.fit()) {
                    return Step::fail("the ranges aren't those of the flag; " + now.text());
                }
                state.first = now.text();
                state.wanted = !now.inWorld;
                turn(state.wanted);
                return Step::next();
            }
            if (now.inWorld != state.wanted && ++state.frames < MOST_FRAMES) {
                turn(state.wanted);
                return Step::next();
            }
            turn(!state.wanted);
            if (now.inWorld != state.wanted) {
                return Step::pass("one value only: " + state.first);
            }
            return now.fit() ? Step::pass(state.first + "; then " + now.text()) : Step::fail("the ranges aren't those of the flag; " + now.text());
        }

        REBENCH_PROBE("R42", "first-person-depth", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = "world",
                .description = "the depth ranges of the first person and the world are those of the flag for both its values, and its setter changes the flag",
            },
            firstPersonDepth);

        /**
         * The objects with a shadow map of the sun of their own: how many, how many there may be, and the lights that have them.
         */
        struct Focus
        {
            REL::Relocation<std::uint32_t*> taken{ REL::VariantID(174862, 2712863, 0x6885D60) };
            REL::Relocation<std::uint32_t*> most{ REL::VariantID(1537643, 2712861, 0x6885D58) };
            REL::Relocation<std::uint32_t*> mostFocused{ REL::VariantID(856059, 2712862, 0x6885D5C) };
            REL::Relocation<const void***> lights{ REL::VariantID(1318040, 2712860, 0x6885D50) };

            [[nodiscard]] const void*& object(const std::uint32_t a_index) const
            {
                return at<const void*>((*lights)[a_index], vrOffset(0x1F8, 0x208));
            }
        };

        /**
         * One call of SetSunShadowFocusTarget for an object without a shadow map of its own, judged by the lights' list, then one of
         * ClearSunShadowFocusTargets, after which the game's own objects get theirs back. Nothing when both hold, else what is wrong. a_judged
         * says whether there was room for the object.
         */
        std::string focusOnce(RE::BSFadeNode* a_node, const bool a_focus, bool& a_judged)
        {
            constexpr std::uint64_t FOCUSED = 1ULL << 40;
            const Focus focus;
            const auto taken = *focus.taken;
            const auto limit = a_focus ? *focus.mostFocused : *focus.most;
            for (std::uint32_t i = 0; i < taken; ++i) {
                if (focus.object(i) == a_node) {
                    return "the object has a shadow map already";
                }
            }
            auto& flags = at<std::uint64_t>(a_node, 0x108);
            if (taken >= limit) {
                const bool answered = draw::SetSunShadowFocusTarget(a_node, a_focus);
                return answered || *focus.taken != taken ? std::format("with {} of {} taken it answers {}, and then {} are taken", taken, limit, answered, *focus.taken) : "";
            }
            std::vector<const void*> own;
            for (std::uint32_t i = 0; i < taken; ++i) {
                own.push_back(focus.object(i));
            }
            // the light may keep the object of an earlier frame, which loses its mark then
            const void* before = focus.object(taken);
            const bool marked = before && (at<std::uint64_t>(before, 0x108) & FOCUSED) != 0;
            const bool answered = draw::SetSunShadowFocusTarget(a_node, a_focus);
            const bool holds = *focus.taken == taken + 1 && focus.object(taken) == a_node && (flags & FOCUSED) != 0 && answered == (taken + 1 < limit);
            auto seen = holds ? std::string() : std::format("with {} of {} taken it answers {}, and then {} are taken", taken, limit, answered, *focus.taken);
            draw::ClearSunShadowFocusTargets();
            bool cleared = *focus.taken == 0 && (flags & FOCUSED) == 0;
            for (std::uint32_t i = 0; i <= taken; ++i) {
                cleared = cleared && !focus.object(i);
            }
            if (holds && !cleared) {
                seen = "ClearSunShadowFocusTargets leaves an object its shadow map";
            }
            for (std::uint32_t i = 0; i < taken; ++i) {
                focus.object(i) = own[i];
                if (own[i]) {
                    at<std::uint64_t>(own[i], 0x108) |= FOCUSED;
                }
            }
            focus.object(taken) = before;
            if (marked) {
                at<std::uint64_t>(before, 0x108) |= FOCUSED;
            }
            *focus.taken = taken;
            a_judged = true;
            return seen;
        }

        struct FocusState
        {
            RE::ObjectRefHandle settler;
            std::uint32_t frames = 0;
        };

        /**
         * An own settler's 3D gets a shadow map of the sun, once for each kind of object. The answer is whether another would still fit.
         */
        Step sunFocus(Context& a_ctx)
        {
            auto& state = a_ctx.state<FocusState>();
            if (!state.settler) {
                state.settler = placeSettler(a_ctx);
                return state.settler ? Step::next() : Step::fail("no settler is placed");
            }
            const auto settler = held<RE::Actor>(state.settler);
            auto* object = settler ? settler->Get3D() : nullptr;
            auto* node = object ? object->IsFadeNode() : nullptr;
            if (!node) {
                if (++state.frames < 300) {
                    return Step::next();
                }
                removeSettler(a_ctx, state.settler);
                return Step::fail("the settler has no 3D");
            }
            bool judged = false;
            auto wrong = focusOnce(node, false, judged);
            if (wrong.empty()) {
                wrong = focusOnce(node, true, judged);
            }
            removeSettler(a_ctx, state.settler);
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return judged ? Step::pass("the settler gets a shadow map of its own and loses it") : Step::skip("the settings leave no room for a shadow map of its own");
        }

        REBENCH_PROBE("R42", "sun-focus", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = "exterior",
                .frameBudget = 600,
                .description = "SetSunShadowFocusTarget gives an own settler the next of the sun's shadow maps for single objects, or nothing without room, and "
                               "ClearSunShadowFocusTargets takes them all back",
            },
            sunFocus);
    }
}
