// Round 37, VR only: the hook sites at the start of the jobs that DrawWorld's stages queue, and the picture that goes to the headset. A
// detour at each site sees what the site is said to be for: the targets it binds, the draws it makes, the image space effect it asks for.

#include <atomic>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/HookSites.h"
#include "RE/Bethesda/VROpenVR.h"

#include "core/re/DrawCount.h"
#include "core/re/Rtti.h"
#include "core/re/SlotSwap.h"

#include "R37_queue.h"

namespace re_bench::probe::r37
{
    namespace
    {
        namespace sites = RE::HookSites;

        // logical render targets, the world's and the scope's
        constexpr std::pair<std::int32_t, std::int32_t> MOTION{ 0x23, 0x69 };
        constexpr std::pair<std::int32_t, std::int32_t> LIGHT{ 0x24, 0x6A };
        constexpr std::pair<std::int32_t, std::int32_t> SPECULAR{ 0x25, 0x6B };

        std::atomic<bool> g_armed{ false };

        bool isDrawingThread()
        {
            const auto* thread = Submission::GetSingleton();
            return thread && GetCurrentThreadId() == thread->threadID;
        }

        /**
         * Whether a slot has the world's target or, for the scope's picture, the scope's.
         */
        bool hasTarget(const std::size_t a_slot, const std::pair<std::int32_t, std::int32_t>& a_targets)
        {
            return isBound(a_slot, RE::BSGraphics::Renderer::GetSingleton()->scopePass ? a_targets.second : a_targets.first);
        }

        /**
         * What a job's detour looks at after the job, with the draws and dispatches it made.
         */
        using After = void (*)(const Call&, std::uint32_t, std::uint32_t, EffectTally&);

        template <After Check>
        Judge judgeJob(const Call&)
        {
            if (!g_armed.load(std::memory_order_acquire)) {
                return {};
            }
            return [before = re::ownDraws()](const Call& a_call, EffectTally& a_tally) {
                const auto after = re::ownDraws();
                a_tally.check(isDrawingThread(), "it runs on another thread than the one that draws");
                Check(a_call, after.draws - before.draws, after.dispatches - before.dispatches, a_tally);
            };
        }

        void drew(const std::uint32_t a_count, EffectTally& a_tally)
        {
            if (a_count > 0) {
                a_tally.changed();
            }
        }

        // the image space effect the job asked for, from the one call it makes for that
        thread_local std::optional<std::uint32_t> g_effect;

        void afterOcclusion(const Call&, const std::uint32_t a_draws, const std::uint32_t a_dispatches, EffectTally& a_tally)
        {
            const auto effect = std::exchange(g_effect, std::nullopt);
            a_tally.check(effect == 0x46U, [&] {
                return effect ? std::format("it asks for effect {:#x}", *effect) : std::string("it asks for no image space effect");
            });
            drew(a_draws + a_dispatches, a_tally);
        }

        void afterTiledLights(const Call&, std::uint32_t, const std::uint32_t a_dispatches, EffectTally& a_tally)
        {
            a_tally.check(a_dispatches > 0, "it runs no compute shader");
            drew(a_dispatches, a_tally);
        }

        void afterLightTargets(const Call&, std::uint32_t, std::uint32_t, EffectTally& a_tally)
        {
            const bool holds = hasTarget(0, LIGHT) && hasTarget(1, SPECULAR);
            a_tally.check(holds, "the first two slots don't have the two light targets");
            if (holds) {
                a_tally.changed();
            }
        }

        /**
         * The jobs that add light draw into the two light targets that an earlier job has bound.
         */
        void afterLights(const Call&, const std::uint32_t a_draws, std::uint32_t, EffectTally& a_tally)
        {
            a_tally.check(hasTarget(0, LIGHT) && hasTarget(1, SPECULAR), "it draws while the first two slots don't have the two light targets");
            drew(a_draws, a_tally);
        }

        void afterShadowLight(const Call&, const std::uint32_t a_draws, std::uint32_t, EffectTally& a_tally)
        {
            a_tally.check(isBound(0, LIGHT.first) && isBound(1, SPECULAR.first), "the first two slots don't have the two light targets");
            drew(a_draws, a_tally);
        }

        /**
         * The composite's target is the first thing the job is given.
         */
        Judge judgeComposite(const Call& a_call)
        {
            if (!g_armed.load(std::memory_order_acquire)) {
                return {};
            }
            return [target = at<const std::int32_t>(arg<const void>(a_call, 0), 0), wasBound = shadowState()->renderTargets[0]](const Call&, EffectTally& a_tally) {
                a_tally.check(isDrawingThread(), "it runs on another thread than the one that draws");
                a_tally.became("the target in the first slot", std::int32_t{ wasBound }, std::int32_t{ shadowState()->renderTargets[0] }, platformTarget(target));
                a_tally.check(shadowState()->renderTargets[1] == -1, "the second slot still has a target");
            };
        }

        /**
         * What the game hands the compositor for one eye.
         */
        struct Submitted
        {
            std::int32_t eye;
            void* texture;
            std::int32_t type;
            float left, top, right, bottom;
        };

        thread_local std::vector<Submitted> g_submitted;
        re::SlotSwap g_submit;
        std::atomic<void*> g_compositor{ nullptr };

        /**
         * In the place of the compositor's Submit: notes the call and hands it on.
         */
        std::int32_t submitHook(void* a_self, const std::int32_t a_eye, const void* a_texture, const void* a_bounds, const std::int32_t a_flags)
        {
            if (a_texture && a_bounds) {
                const auto* bounds = static_cast<const float*>(a_bounds);
                g_submitted.push_back({ a_eye, at<void* const>(a_texture, 0), at<const std::int32_t>(a_texture, 8), bounds[0], bounds[1], bounds[2], bounds[3] });
            }
            return reinterpret_cast<std::int32_t (*)(void*, std::int32_t, const void*, const void*, std::int32_t)>(
                g_submit.original())(a_self, a_eye, a_texture, a_bounds, a_flags);
        }

        /**
         * One eye's hand-over: a Direct3D texture (type 0), the left half for eye 0 and the right one for eye 1, all of its height.
         */
        bool isHalf(const Submitted& a_seen, const std::int32_t a_eye, const void* a_texture)
        {
            const float left = a_eye == 0 ? 0.0F : 0.5F;
            return a_seen.eye == a_eye && a_seen.texture == a_texture && a_seen.type == 0 && isNear(a_seen.left, left) && isNear(a_seen.right, left + 0.5F) &&
                   isNear(a_seen.top, 0.0F) && isNear(a_seen.bottom, 1.0F);
        }

        Judge judgeSubmitEye(const Call& a_call)
        {
            g_compositor.store(arg<void>(a_call, 0));
            if (!g_submit.isPut()) {
                return {};
            }
            return [before = g_submitted.size()](const Call& a_done, EffectTally& a_tally) {
                const bool holds = g_submitted.size() == before + 1 && isHalf(g_submitted.back(), static_cast<std::int32_t>(a_done.args[1]), arg<void>(a_done, 2));
                a_tally.check(holds, "the compositor doesn't get that eye's half of the texture");
                if (holds) {
                    a_tally.changed();
                }
            };
        }

        /**
         * Both halves in one call, of the texture of render target 4. A compositor that takes no picture gets none, and there is nothing to
         * judge.
         */
        Judge judgeSubmitBoth(const Call&)
        {
            if (!g_submit.isPut()) {
                return {};
            }
            g_submitted.clear();
            return [](const Call& a_call, EffectTally& a_tally) {
                const auto seen = std::exchange(g_submitted, {});
                if (seen.empty()) {
                    return;
                }
                auto* texture = arg<void>(a_call, 0);
                const auto* target = RE::BSGraphics::RendererData::GetSingleton()->renderTargets[platformTarget(4)].texture;
                a_tally.check(static_cast<const void*>(target) == texture, "it isn't given render target 4's texture");
                const bool holds = seen.size() == 2 && isHalf(seen[0], 0, texture) && isHalf(seen[1], 1, texture);
                a_tally.check(holds, [&] {
                    return std::format("the compositor gets {} pictures, and not the two halves", seen.size());
                });
                if (holds) {
                    a_tally.changed();
                }
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all({
                { .binding = "HookSites::AmbientOcclusionJobStart",
                    .function =
                        [] {
                            return sites::AmbientOcclusionJobStart.address();
                        },
                    .prologues = { "", "", "", "4881EC08030000" },
                    .needs = Needs::Change,
                    .start = judgeJob<afterOcclusion> },
                { .binding = "HookSites::TiledLightsJobStart",
                    .function =
                        [] {
                            return sites::TiledLightsJobStart.address();
                        },
                    .prologues = { "", "", "", "48895C2408" },
                    .needs = Needs::Change,
                    .start = judgeJob<afterTiledLights> },
                { .binding = "HookSites::LightTargetsJobStart",
                    .function =
                        [] {
                            return sites::LightTargetsJobStart.address();
                        },
                    .prologues = { "", "", "", "48895C2408" },
                    .needs = Needs::Change,
                    .start = judgeJob<afterLightTargets> },
                { .binding = "HookSites::AmbientLightsJobStart",
                    .function =
                        [] {
                            return sites::AmbientLightsJobStart.address();
                        },
                    .prologues = { "", "", "", "48895C2410" },
                    .needs = Needs::Change,
                    .start = judgeJob<afterLights> },
                { .binding = "HookSites::LocalLightsJobStart",
                    .function =
                        [] {
                            return sites::LocalLightsJobStart.address();
                        },
                    .prologues = { "", "", "", "48895C2410" },
                    .needs = Needs::Change,
                    .start = judgeJob<afterLights> },
                { .binding = "HookSites::ShadowLightJobStart",
                    .function =
                        [] {
                            return sites::ShadowLightJobStart.address();
                        },
                    .prologues = { "", "", "", "48895C2408" },
                    .needs = Needs::Change,
                    .start = judgeJob<afterShadowLight> },
                { .binding = "HookSites::CompositeSetupJobStart",
                    .function =
                        [] {
                            return sites::CompositeSetupJobStart.address();
                        },
                    .prologues = { "", "", "", "40534883EC30" },
                    .needs = Needs::Change,
                    .start = judgeComposite },
                { .binding = "VROpenVR::SubmitEye",
                    .function =
                        [] {
                            return vrAddress(0x1BAC170);
                        },
                    .prologues = { "", "", "", "4881EC68010000" },
                    .needs = Needs::Change,
                    .start = judgeSubmitEye },
                { .binding = "VROpenVR::SubmitBothEyes",
                    .function =
                        [] {
                            return vrAddress(0x1BABE90);
                        },
                    .prologues = { "", "", "", "48895C2408" },
                    .needs = Needs::Change,
                    .start = judgeSubmitBoth },
            });
            return all;
        }

        // the sites whose bytes weren't the game's as the plugin was loaded
        std::string g_patched;

        void atLoad()
        {
            const std::pair<std::string_view, const RE::HookSites::PatchSite&> all[]{
                { "MotionVectorsJobStart", sites::MotionVectorsJobStart },
                { "AmbientOcclusionJobStart", sites::AmbientOcclusionJobStart },
                { "TiledLightsJobStart", sites::TiledLightsJobStart },
                { "LightTargetsJobStart", sites::LightTargetsJobStart },
                { "AmbientLightsJobStart", sites::AmbientLightsJobStart },
                { "LocalLightsJobStart", sites::LocalLightsJobStart },
                { "ShadowLightJobStart", sites::ShadowLightJobStart },
                { "CompositeSetupJobStart", sites::CompositeSetupJobStart },
            };
            for (const auto& [name, site] : all) {
                if (!site.Verify()) {
                    g_patched += (g_patched.empty() ? "" : ", ") + std::string(name);
                }
            }
            watches().install(true);
            // the occlusion job's call of the function that runs an image space effect by its number
            auto& effect =
                re::installWatch({ .binding = "the ambient occlusion's effect", .function = vrAddress(0x27B0010), .site = sites::AmbientOcclusionJobStart.address() + 0xFE }, true);
            effect.setBefore([](const Call& a_call) {
                g_effect = static_cast<std::uint32_t>(a_call.args[2]);
            });
        }

        re::SlotSwap g_motion;
        EffectTally g_motionTally{ Needs::Change };

        /**
         * In the place of the call operator that jumps to the motion vectors' job, whose own start has no room for a watch: after it the
         * first slot has the motion vectors' target.
         */
        void motionHook(void* a_job)
        {
            const auto before = shadowState()->renderTargets[0];
            reinterpret_cast<void (*)(void*)>(g_motion.original())(a_job);
            const bool holds = hasTarget(0, MOTION);
            g_motionTally.check(isDrawingThread(), "it runs on another thread than the one that draws");
            g_motionTally.check(holds, "the first slot doesn't have the motion vectors' target");
            if (holds && before != shadowState()->renderTargets[0]) {
                g_motionTally.changed();
            }
        }

        /**
         * Whether the job's call operator, an add and a jump, goes to the site.
         */
        bool reachesMotionSite(const std::uintptr_t a_operator)
        {
            constexpr std::size_t JUMP = 4;
            const auto jump = a_operator + JUMP;
            return *reinterpret_cast<const std::uint8_t*>(jump) == 0xE9 && jump + 5 + *reinterpret_cast<const std::int32_t*>(jump + 1) == sites::MotionVectorsJobStart.address();
        }

        void disarm()
        {
            g_armed.store(false, std::memory_order_release);
            re::stopDrawCount();
            g_motion.takeBack();
            g_submit.takeBack();
        }

        /**
         * Counts draws and looks at the jobs for 120 frames, then judges.
         */
        Step watchStages(Context& ctx)
        {
            constexpr std::uint32_t FRAMES = 120;
            constexpr std::uintptr_t MOTION_TABLE = 0x30B7DB8;
            const auto* thread = Submission::GetSingleton();
            if (!thread) {
                return Step::fail("there is no thread that draws");
            }
            if (ctx.step() == 0) {
                const auto slot = vrAddress(MOTION_TABLE) + 0x10;
                if (!g_motion.isPut() && !reachesMotionSite(*reinterpret_cast<const std::uintptr_t*>(slot))) {
                    return Step::fail("the motion vectors' job doesn't go to MotionVectorsJobStart");
                }
                if (!re::startDrawCount()) {
                    return Step::fail("the draws can't be counted: " + re::drawCountFailure());
                }
                if (!g_motion.put(slot, reinterpret_cast<const void*>(&motionHook))) {
                    disarm();
                    return Step::fail("the motion vectors' job can't be watched: " + g_motion.failure());
                }
                // Submit is the compositor's sixth method
                if (auto* compositor = g_compositor.load();
                    compositor && !g_submit.put(at<const std::uintptr_t>(compositor, 0) + 0x28, reinterpret_cast<const void*>(&submitHook))) {
                    ctx.note("the compositor's Submit", g_submit.failure());
                }
                g_armed.store(true, std::memory_order_release);
                return Step::next();
            }
            if (ctx.step() < FRAMES) {
                return Step::next();
            }
            disarm();
            ctx.note("the sites' own bytes at load", g_patched.empty() ? "all as declared" : "changed before the bench: " + g_patched);
            ctx.note("HookSites::MotionVectorsJobStart", g_motionTally.text());
            auto step = watches().judge(ctx);
            if (g_motionTally.state() == EffectState::Wrong) {
                return Step::fail("HookSites::MotionVectorsJobStart: " + g_motionTally.text());
            }
            return step;
        }
    }

    REBENCH_PROBE("R37", "stage-jobs", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "the hook sites of the stages' jobs by the targets they bind and the draws they make, and each eye's picture as the compositor gets it",
            .atLoad = atLoad,
        },
        watchStages);
}
