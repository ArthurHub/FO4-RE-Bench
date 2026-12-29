// Round 37, VR only: what the jobs of the thread that draws do when they run. A watch on each queue function keeps the call, and a stand-in
// for the job's call operator takes the calls in their order, runs the job and looks at what became of the renderer.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <format>
#include <functional>
#include <mutex>
#include <string>
#include <utility>

#include "core/re/DrawCount.h"
#include "core/re/SlotSwap.h"

#include "R37_queue.h"

namespace re_bench::probe::r37
{
    namespace
    {
        // the argument that is the state of the batch, 0 for a function without one
        constexpr std::array<std::size_t, QUEUE_KINDS> STATE_ARGUMENT{ 0, 0, 0, 0, 0, 1, 1, 2, 2, 2, 1 };

        std::optional<std::uint8_t> groupOf(const QueueKind a_kind, const Call& a_call)
        {
            switch (a_kind) {
            case DECALS:
                return std::uint8_t{ 5 };
            case BLENDED_DECALS:
                return std::uint8_t{ 6 };
            case GROUP:
            case SORTED_GROUP:
                return static_cast<std::uint8_t>(a_call.args[1]);
            default:
                return std::nullopt;
            }
        }

        /**
         * A call that has pushed a job, until the job runs.
         */
        struct Queued
        {
            Call call;
            const RE::BSShaderAccumulator* accumulator = nullptr;
            // the one pass that was given
            const void* pass = nullptr;
        };

        // what a job is held against after it ran, with the draws it made
        using JobJudge = std::function<void(std::uint32_t, EffectTally&)>;

        struct Jobs
        {
            std::mutex lock;
            std::deque<Queued> queued;
            re::SlotSwap swap;
            EffectTally tally{ Needs::Change };
        };

        std::atomic<bool> g_armed{ false };
        // the projections QueueInverseCameraMatrices's job found, by whether all of their numbers are finite
        std::atomic<std::uint32_t> g_finite{ 0 };
        std::atomic<std::uint32_t> g_endless{ 0 };

        std::array<Jobs, QUEUE_KINDS>& jobs()
        {
            static std::array<Jobs, QUEUE_KINDS> all;
            return all;
        }

        /**
         * Ahead of each call of a queue function: notes it for the function around it, and keeps it for its job. The functions count a job
         * only after they gave it to the thread, so the call has to wait here before the function runs.
         */
        void onQueue(const QueueKind a_kind, const Call& a_call)
        {
            if (auto& nested = nestedCalls()) {
                NestedCall call{ .kind = a_kind, .group = groupOf(a_kind, a_call).value_or(0) };
                if (a_kind == CAMERA) {
                    call.camera = arg<const void>(a_call, 1);
                    call.minDepth = a_call.floats[0];
                    call.maxDepth = stackFloat(a_call, 4);
                }
                nested->push_back(call);
            }
            if (!g_armed.load(std::memory_order_acquire) || !pushesJob(a_kind, a_call)) {
                return;
            }
            Queued queued{ .call = a_call };
            if (const auto* state = batchState(a_kind, a_call)) {
                queued.accumulator = state->accumulator;
            }
            if (a_kind == PASS) {
                queued.pass = arg<const void>(a_call, 1);
            }
            auto& own = jobs()[a_kind];
            const std::scoped_lock lock(own.lock);
            own.queued.push_back(std::move(queued));
        }

        /**
         * The batch in a job is made of the accumulator that was given, QueuePass's begins with its pass, and drawing it reaches Direct3D.
         */
        JobJudge judgeBatch(const void* a_job, const Queued& a_queued)
        {
            // the batch is freed at the job's end
            const auto* batch = at<const RE::GroupBatch* const>(a_job, 0x8);
            const bool hasState = batch && batch->state.accumulator == a_queued.accumulator;
            // the batch keeps where its list of passes is
            const auto* passes = batch ? at<const void* const* const>(batch, 0x3D0) : nullptr;
            const bool hasPass = !a_queued.pass || (passes && *passes == a_queued.pass);
            return [=](const std::uint32_t a_draws, EffectTally& a_tally) {
                a_tally.check(hasState, "the batch it draws has another accumulator than the state that was given");
                a_tally.check(hasPass, "the batch it draws doesn't begin with the pass that was given");
                if (a_draws > 0) {
                    a_tally.changed();
                }
            };
        }

        /**
         * After SetCameraData the view to draw with has the depths that were given, and the matrix the renderer keeps of that camera.
         */
        JobJudge judgeCamera(const Queued& a_queued)
        {
            const float before = shadowState()->viewData[0].viewDepthRange.y;
            return [before, call = a_queued.call](std::uint32_t, EffectTally& a_tally) {
                const auto& view = shadowState()->viewData[0];
                a_tally.check(isNear(view.viewDepthRange.x, call.floats[0]), [&] {
                    return std::format("the view begins at depth {}, not {}", view.viewDepthRange.x, call.floats[0]);
                });
                a_tally.became("the depth the view ends at", before, static_cast<float>(view.viewDepthRange.y), stackFloat(call, 4));
                for (const auto& kept : RE::BSGraphics::State::GetSingleton()->cameraDataCache) {
                    if (kept.referenceCamera == arg<const RE::NiCamera>(call, 1) && kept.useJitter == flagArgument(call, 2)) {
                        a_tally.check(std::memcmp(&kept.camViewData[0].viewProjMat, &view.viewProjMat, sizeof(view.viewProjMat)) == 0, "the view's matrix isn't that camera's");
                    }
                }
            };
        }

        using Matrix = std::array<float, 16>;

        template <class T>
        Matrix readMatrix(const T& a_matrix)
        {
            static_assert(sizeof(T) == sizeof(Matrix));
            Matrix out;
            std::memcpy(out.data(), &a_matrix, sizeof(out));
            return out;
        }

        /**
         * Whether a_inverse, turned over, is the inverse of a_matrix. Its terms grow with the view's depth, so the sums are held to the
         * largest term of each.
         */
        bool isInverse(const Matrix& a_matrix, const Matrix& a_inverse)
        {
            for (std::size_t row = 0; row < 4; ++row) {
                for (std::size_t column = 0; column < 4; ++column) {
                    float sum = 0.0F;
                    float largest = 1.0F;
                    for (std::size_t i = 0; i < 4; ++i) {
                        const float term = a_matrix[row * 4 + i] * a_inverse[column * 4 + i];
                        sum += term;
                        largest = (std::max)(largest, std::abs(term));
                    }
                    if (!isNear(sum, row == column ? 1.0F : 0.0F, largest * 1e-3F)) {
                        return false;
                    }
                }
            }
            return true;
        }

        /**
         * The job works out the inverse of each eye's projection. The old ones are emptied first, as they are often the same from frame to
         * frame; the job reads the projection alone. The game's own there can have numbers that aren't finite, and so its inverse too: each eye
         * gets one of the probe's for the job then, and the game's back after it.
         */
        JobJudge judgeInverse()
        {
            auto* state = shadowState();
            std::array<Matrix, 2> before{};
            std::array<Matrix, 2> projections{};
            std::array<bool, 2> isOwn{};
            for (std::uint32_t eye = 0; eye < 2; ++eye) {
                auto& view = state->viewData[eye];
                before[eye] = readMatrix(view.inv1stPersonProjMat);
                std::memset(&view.inv1stPersonProjMat, 0, sizeof(Matrix));
                projections[eye] = readMatrix(view.projMat);
                isOwn[eye] = !std::ranges::all_of(projections[eye], [](const float a_term) {
                    return std::isfinite(a_term);
                });
                ++(isOwn[eye] ? g_endless : g_finite);
                if (isOwn[eye]) {
                    const float side = eye == 0 ? -0.05F : 0.05F;
                    const Matrix own{ 0.8F, 0.0F, 0.0F, 0.0F, 0.0F, 1.5F, 0.0F, 0.0F, side, 0.0F, 1.0F, 1.0F, 0.0F, 0.0F, -5.0F, 0.0F };
                    std::memcpy(&view.projMat, own.data(), sizeof(Matrix));
                }
            }
            return [before, projections, isOwn, state](std::uint32_t, EffectTally& a_tally) {
                for (std::uint32_t eye = 0; eye < 2; ++eye) {
                    auto& view = state->viewData[eye];
                    const bool holds = isInverse(readMatrix(view.projMat), readMatrix(view.inv1stPersonProjMat));
                    a_tally.check(holds, [&] {
                        return std::format("the matrix of eye {} isn't the inverse of its projection", eye);
                    });
                    if (holds) {
                        a_tally.changed();
                    }
                    if (isOwn[eye]) {
                        std::memcpy(&view.projMat, projections[eye].data(), sizeof(Matrix));
                    }
                    if (isOwn[eye] || !holds) {
                        std::memcpy(&view.inv1stPersonProjMat, before[eye].data(), sizeof(Matrix));
                    }
                }
            };
        }

        JobJudge judgeTarget(const Queued& a_queued)
        {
            const auto slot = static_cast<std::uint32_t>(a_queued.call.args[1]);
            const auto target = static_cast<std::int32_t>(a_queued.call.args[2]);
            if (slot >= 8) {
                return {};
            }
            return [=, before = static_cast<std::int32_t>(shadowState()->renderTargets[slot])](std::uint32_t, EffectTally& a_tally) {
                a_tally.became("the slot's render target", before, static_cast<std::int32_t>(shadowState()->renderTargets[slot]), platformTarget(target));
            };
        }

        /**
         * The depth pass draws when shapes were collected for it, by the renderer's own six counts side by side, and nothing otherwise.
         */
        void judgeDepthPass(const std::uint32_t a_draws, EffectTally& a_tally)
        {
            const auto* counts = reinterpret_cast<const std::uint32_t*>(&RE::BSGraphics::GetZPrePassDrawCount());
            std::uint32_t collected = 0;
            for (std::size_t i = 0; i < 6; ++i) {
                collected += counts[i];
            }
            // the headset's lens mask is drawn even when no shape was collected
            a_tally.check(collected == 0 || a_draws > 0, [&] {
                return std::format("{} shapes were collected for the depth pass, and it made {} draws", collected, a_draws);
            });
            if (collected > 0 && a_draws > 0) {
                a_tally.changed();
            }
        }

        JobJudge startJob(const QueueKind a_kind, const void* a_job, const Queued& a_queued)
        {
            switch (a_kind) {
            case CAMERA:
                return judgeCamera(a_queued);
            case INVERSE:
                return judgeInverse();
            case TARGET:
                return judgeTarget(a_queued);
            case STEREO:
                return [wanted = flagArgument(a_queued.call, 1), before = RE::BSGraphics::Renderer::GetSingleton()->stereo](std::uint32_t, EffectTally& a_tally) {
                    a_tally.became("the renderer's stereo", before, RE::BSGraphics::Renderer::GetSingleton()->stereo, wanted);
                };
            case DEPTH_PASS:
                return judgeDepthPass;
            default:
                return judgeBatch(a_job, a_queued);
            }
        }

        /**
         * In the place of a job's call operator: takes the call that queued it, runs the job, and judges it.
         */
        void runJob(const QueueKind a_kind, void* a_job)
        {
            auto& own = jobs()[a_kind];
            const auto run = reinterpret_cast<void (*)(void*)>(own.swap.original());
            if (!g_armed.load(std::memory_order_acquire)) {
                run(a_job);
                return;
            }
            std::optional<Queued> queued;
            {
                const std::scoped_lock lock(own.lock);
                if (!own.queued.empty()) {
                    queued = std::move(own.queued.front());
                    own.queued.pop_front();
                }
            }
            own.tally.check(GetCurrentThreadId() == Submission::GetSingleton()->threadID, "the job runs on another thread than the one with the object's ID");
            own.tally.check(queued.has_value(), "a job ran that no call had queued");
            const auto judge = queued && own.tally.wantsMore() ? startJob(a_kind, a_job, *queued) : JobJudge();
            const auto before = re::ownDraws().all();
            run(a_job);
            if (judge) {
                judge(re::ownDraws().all() - before, own.tally);
            }
        }

        template <std::size_t K>
        void jobHook(void* a_job)
        {
            runJob(static_cast<QueueKind>(K), a_job);
        }

        template <std::size_t... K>
        constexpr std::array<void (*)(void*), QUEUE_KINDS> jobHooks(std::index_sequence<K...>)
        {
            return { &jobHook<K>... };
        }

        constexpr auto JOB_HOOKS = jobHooks(std::make_index_sequence<QUEUE_KINDS>{});

        void disarm()
        {
            g_armed.store(false, std::memory_order_release);
            re::stopDrawCount();
            for (auto& own : jobs()) {
                own.swap.takeBack();
            }
        }

        /**
         * Puts the stand-ins in the jobs' tables, their third slot, and starts counting draws. Empty when it worked, else why not.
         */
        std::string arm()
        {
            for (std::size_t kind = 0; kind < QUEUE_KINDS; ++kind) {
                auto& own = jobs()[kind];
                {
                    const std::scoped_lock lock(own.lock);
                    own.queued.clear();
                }
                if (!own.swap.put(vrAddress(QUEUE_FUNCTIONS[kind].jobTable) + 0x10, reinterpret_cast<const void*>(JOB_HOOKS[kind]))) {
                    return std::string(QUEUE_FUNCTIONS[kind].binding) + ": " + own.swap.failure();
                }
            }
            if (!re::startDrawCount()) {
                return re::drawCountFailure();
            }
            g_armed.store(true, std::memory_order_release);
            return "";
        }

        struct JobRun
        {
            std::uint32_t armedAt = 0;
            bool isArmed = false;
        };

        /**
         * Watches the jobs of 120 frames. It begins and ends between two frames with the queue empty, so that every job has the call that
         * queued it.
         */
        Step watchJobs(Context& ctx)
        {
            constexpr std::uint32_t FRAMES = 120;
            auto& run = ctx.state<JobRun>();
            const auto* thread = Submission::GetSingleton();
            if (!thread) {
                return Step::fail("there is no thread that draws");
            }
            const bool idle = isIdle(*thread);
            if (!run.isArmed) {
                if (!idle) {
                    return ctx.step() < 200 ? Step::next() : Step::skip("the queue was never empty between two frames");
                }
                if (const auto why = arm(); !why.empty()) {
                    disarm();
                    return Step::fail("the jobs can't be watched: " + why);
                }
                run = { .armedAt = ctx.step(), .isArmed = true };
                return Step::next();
            }
            const auto watched = ctx.step() - run.armedAt;
            if (watched < FRAMES || (!idle && watched < FRAMES + 60)) {
                return Step::next();
            }
            disarm();
            Verdict verdict(ctx);
            for (std::size_t kind = 0; kind < QUEUE_KINDS; ++kind) {
                auto& own = jobs()[kind];
                {
                    const std::scoped_lock lock(own.lock);
                    if (idle && !own.queued.empty()) {
                        own.tally.check(false, std::format("{} jobs that were queued never ran", own.queued.size()));
                    }
                }
                verdict.add(QUEUE_FUNCTIONS[kind].binding, own.tally);
            }
            ctx.note("the projections that were inverted", std::format("{} finite, {} not", g_finite.load(), g_endless.load()));
            return verdict.step();
        }
    }

    RE::GroupBatchState* batchState(const QueueKind a_kind, const Call& a_call)
    {
        const auto place = STATE_ARGUMENT[a_kind];
        return place ? arg<RE::GroupBatchState>(a_call, place) : nullptr;
    }

    /**
     * Whether the call has anything to push, read from the accumulator before it.
     */
    bool pushesJob(const QueueKind a_kind, const Call& a_call)
    {
        const auto* state = batchState(a_kind, a_call);
        if (!state || a_kind == PASS) {
            return true;
        }
        const auto* accumulator = state->accumulator;
        if (a_kind == ALPHA) {
            return !accumulator->unkF5E8.empty();
        }
        const bool mayDraw = (a_kind != DECALS && a_kind != BLENDED_DECALS) || accumulator->renderDecals;
        return mayDraw && !accumulator->groups[*groupOf(a_kind, a_call)].IsEmpty();
    }

    /**
     * The queue functions the calling thread's QueueForwardAlpha or QueueRefraction has called so far; no value outside of them.
     */
    std::optional<std::vector<NestedCall>>& nestedCalls()
    {
        thread_local std::optional<std::vector<NestedCall>> calls;
        return calls;
    }

    /**
     * A second watch on each queue function, at plugin load: the ones that judge the calls stop looking once they have seen enough, and a
     * job needs the call that queued it.
     */
    void watchQueue()
    {
        static const auto NAMES = [] {
            std::array<std::string, QUEUE_KINDS> names;
            for (std::size_t kind = 0; kind < QUEUE_KINDS; ++kind) {
                names[kind] = "the job of " + std::string(QUEUE_FUNCTIONS[kind].binding);
            }
            return names;
        }();
        for (std::size_t kind = 0; kind < QUEUE_KINDS; ++kind) {
            const auto& function = QUEUE_FUNCTIONS[kind];
            auto& watch =
                re::installWatch({ .binding = NAMES[kind], .function = vrAddress(function.rva), .prologues = { "", "", "", function.prologue }, .shape = function.shape }, true);
            watch.setBefore([kind](const Call& a_call) {
                onQueue(static_cast<QueueKind>(kind), a_call);
            });
        }
    }

    REBENCH_PROBE("R37", "submission-jobs", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 500,
            .description =
                "120 frames' jobs on the thread that draws, each held against the call that queued it: the camera, the targets, stereo, the depth pass, the groups' draws",
        },
        watchJobs);
}
