// Round 37, VR only: the calls that queue work for the thread that draws the world, and that thread. What each call leaves in the queue's
// counters, the thread by Windows, the frame's wait for it, and a job of the probe's own. What the jobs do is in R37_jobs.cpp.

#include <atomic>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/re/DrawCount.h"
#include "core/re/DrawPass.h"

#include "R37_queue.h"

namespace re_bench::probe::r37
{
    namespace
    {
        /**
         * A queue function's call: the count goes up by one, or stays where there is nothing to draw.
         */
        re::EffectRow queueRow(const QueueKind a_kind, std::uintptr_t (*a_address)())
        {
            const auto& function = QUEUE_FUNCTIONS[a_kind];
            return { .binding = function.binding,
                .function = a_address,
                .prologues = { "", "", "", function.prologue },
                .needs = Needs::Change,
                .start = [a_kind](const Call& a_call) -> Judge {
                    auto* thread = arg<Submission>(a_call, 0);
                    const auto* state = batchState(a_kind, a_call);
                    const bool has = pushesJob(a_kind, a_call);
                    return [=, before = thread->queue.pushed](const Call& a_done, EffectTally& a_tally) {
                        a_tally.check(thread == Submission::GetSingleton(), "it is called on another object than the thread");
                        a_tally.became("the count of jobs pushed", before, thread->queue.pushed, before + (has ? 1 : 0));
                        if (a_kind == CAMERA) {
                            a_tally.check(thread->useJitter == flagArgument(a_done, 2), "the thread doesn't keep whether to jitter");
                        }
                        if (state && has) {
                            const bool blends = a_kind == BLENDED_DECALS || a_kind == ALPHA || (a_kind != DECALS && flagArgument(a_done, 3));
                            a_tally.check(state->alphaBlend == blends, "the state's alphaBlend isn't what the function sets it to");
                        }
                    };
                },
                .shape = function.shape };
        }

        template <std::size_t... K>
        void addQueueRows(std::vector<re::EffectRow>& a_rows, std::index_sequence<K...>)
        {
            (a_rows.push_back(queueRow(
                 static_cast<QueueKind>(K),
                 +[] {
                     return vrAddress(QUEUE_FUNCTIONS[K].rva);
                 })),
                ...);
        }

        std::string describe(const std::vector<NestedCall>& a_calls)
        {
            std::string text;
            for (const auto& call : a_calls) {
                text += text.empty() ? "" : ", ";
                if (call.kind == GROUP) {
                    text += std::format("group {:#x}", call.group);
                } else if (call.kind == CAMERA) {
                    text += std::format("a camera from {} to {}", call.minDepth, call.maxDepth);
                } else {
                    text += QUEUE_FUNCTIONS[call.kind].binding;
                }
            }
            return text.empty() ? "nothing" : text;
        }

        /**
         * The groups the last part of Forward draws, in its order. The water's comes first, and only with water in it. The blended passes
         * between them may be left out by a setting of the game's.
         */
        Judge judgeForward(const Call& a_call)
        {
            const auto* accumulator = arg<RE::GroupBatchState>(a_call, 1)->accumulator;
            auto* thread = arg<Submission>(a_call, 0);
            std::vector<std::uint8_t> wanted{ 0xF, 0x10, 0x9, 0x17 };
            if (!accumulator->groups[0x19].IsEmpty()) {
                wanted.insert(wanted.begin(), std::uint8_t{ 0x19 });
            }
            nestedCalls() = std::vector<NestedCall>();
            return [=, before = thread->queue.pushed](const Call&, EffectTally& a_tally) {
                const auto calls = std::exchange(nestedCalls(), std::nullopt).value_or(std::vector<NestedCall>());
                std::vector<std::uint8_t> groups;
                for (const auto& call : calls) {
                    if (call.kind == GROUP) {
                        groups.push_back(call.group);
                    }
                }
                a_tally.check(groups == wanted, [&] {
                    return "it queued " + describe(calls);
                });
                a_tally.check(thread->queue.pushed > before, "it pushed no job");
                if (groups == wanted) {
                    a_tally.changed();
                }
            };
        }

        /**
         * Group 8 with the camera and the first depths, only once the frame has something in the refraction's normals; then group 7 with the
         * state's camera and the other depths.
         */
        Judge judgeRefraction(const Call& a_call)
        {
            static const REL::Relocation<bool*> hasNormals{ REL::VariantID(0, 0, 0x689B528) };
            const auto* state = arg<RE::GroupBatchState>(a_call, 6);
            auto* thread = arg<Submission>(a_call, 0);
            std::vector<NestedCall> wanted;
            if (*hasNormals && !state->accumulator->groups[8].IsEmpty()) {
                wanted.push_back({ CAMERA, 0, arg<const void>(a_call, 1), a_call.floats[0], a_call.floats[1] });
                wanted.push_back({ GROUP, 8 });
            }
            if (!state->accumulator->groups[7].IsEmpty()) {
                wanted.push_back({ CAMERA, 0, state->camera, stackFloat(a_call, 4), stackFloat(a_call, 5) });
                wanted.push_back({ GROUP, 7 });
            }
            nestedCalls() = std::vector<NestedCall>();
            return [=, before = thread->queue.pushed](const Call&, EffectTally& a_tally) {
                const auto calls = std::exchange(nestedCalls(), std::nullopt).value_or(std::vector<NestedCall>());
                bool same = calls.size() == wanted.size();
                for (std::size_t i = 0; same && i < wanted.size(); ++i) {
                    same = calls[i].kind == wanted[i].kind && calls[i].group == wanted[i].group && calls[i].camera == wanted[i].camera &&
                           isNear(calls[i].minDepth, wanted[i].minDepth) && isNear(calls[i].maxDepth, wanted[i].maxDepth);
                }
                a_tally.check(same, [&] {
                    return std::format("it queued {}, not {}", describe(calls), describe(wanted));
                });
                a_tally.check(thread->queue.pushed > before, "it pushed no job");
                if (same && !wanted.empty()) {
                    a_tally.changed();
                }
            };
        }

        /**
         * The game makes the thread once, while it starts.
         */
        Judge judgeCreate(const Call&)
        {
            return [before = Submission::GetSingleton()](const Call&, EffectTally& a_tally) {
                const auto* made = Submission::GetSingleton();
                a_tally.check(isA(made, "RenderSubmissionThread"), "the global holds no RenderSubmissionThread after it");
                a_tally.check(made && made->threadID != 0 && GetThreadId(made->threadHandle) == made->threadID, "Windows knows no thread of its handle and ID");
                if (!before && made) {
                    a_tally.changed();
                }
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all([] {
                std::vector<re::EffectRow> rows;
                addQueueRows(rows, std::make_index_sequence<QUEUE_KINDS>{});
                rows.push_back({ .binding = "RenderSubmissionThread::QueueForwardAlpha",
                    .function =
                        [] {
                            return vrAddress(0x28BCAD0);
                        },
                    .prologues = { "", "", "", "48895C2408" },
                    .needs = Needs::Change,
                    .start = judgeForward });
                rows.push_back({ .binding = "RenderSubmissionThread::QueueRefraction",
                    .function =
                        [] {
                            return vrAddress(0x28BD1D0);
                        },
                    .prologues = { "", "", "", "48895C2420" },
                    .needs = Needs::Change,
                    .start = judgeRefraction,
                    .shape = re::WatchShape::ThisIntTwoFloats });
                rows.push_back({ .binding = "RenderSubmissionThread::Create",
                    .function =
                        [] {
                            return vrAddress(0x28BBA10);
                        },
                    .prologues = { "", "", "", "40534883EC20" },
                    .needs = Needs::Change,
                    .start = judgeCreate });
                return rows;
            }());
            return all;
        }

        struct Loop
        {
            std::atomic<const void*> queue{ nullptr };
            std::atomic<std::uint32_t> thread{ 0 };
            re::Watch* watch = nullptr;
            re::Watch* wait = nullptr;
            // the jobs that were left as the wait began; the game's thread alone waits
            std::uint64_t left = 0;
            EffectTally waited{ Needs::Change };
        };

        Loop& loop()
        {
            static Loop own;
            return own;
        }

        /**
         * The loop is entered once and never left, so its watch looks at the call as it begins. RenderPreUI has the only call of
         * WaitUntilDone, whose own start has no room for a hook.
         */
        void watchLoop()
        {
            auto& own = loop();
            own.watch =
                &re::installWatch({ .binding = "RenderSubmissionThread::JobQueue::Run (its start)", .function = vrAddress(RUN), .prologues = { "", "", "", "48895C2408" } }, true);
            own.watch->setBefore([&own](const Call& a_call) {
                own.queue.store(arg<const void>(a_call, 0));
                own.thread.store(GetCurrentThreadId());
            });
            own.wait = &re::installWatch({ .binding = "RenderSubmissionThread::WaitUntilDone", .function = vrAddress(0x28BBAC0), .site = vrAddress(0x284EC8F) }, true);
            own.wait->setBefore([&own](const Call& a_call) {
                const volatile auto& queue = arg<Submission>(a_call, 0)->queue;
                own.left = queue.pushed - queue.done;
            });
            own.wait->setAfter([&own](const Call& a_call) {
                const auto* thread = arg<Submission>(a_call, 0);
                own.waited.check(thread == Submission::GetSingleton(), "it is called on another object than the thread");
                own.waited.check(isIdle(*thread), "jobs are left after the wait");
                own.waited.became("the jobs that are left", own.left, std::uint64_t{ thread->queue.pushed - thread->queue.done }, std::uint64_t{ 0 });
            });
        }

        void atLoad()
        {
            watches().install(true);
            watchQueue();
            watchLoop();
        }

        /**
         * Looks at the thread over ten frames.
         */
        Step judgeThread(Context& ctx)
        {
            const auto* thread = Submission::GetSingleton();
            if (!isA(thread, "RenderSubmissionThread") || !isA(thread, "BSThread")) {
                return Step::fail("GetSingleton gives no RenderSubmissionThread");
            }
            auto& before = ctx.state<std::uint64_t>();
            if (ctx.step() == 0) {
                before = thread->queue.done;
                return Step::next();
            }
            if (ctx.step() < 10) {
                return Step::next();
            }
            auto& own = loop();
            const auto windows = GetThreadId(thread->threadHandle);
            ctx.note("jobs a frame", std::format("{:.1f}", static_cast<double>(thread->queue.done - before) / ctx.step()));
            ctx.note("the thread",
                std::format("running {}, stopping {}, {} pushed, {} done", std::uint32_t{ thread->running }, thread->queue.stopping, thread->queue.pushed, thread->queue.done));

            EffectTally run(Needs::Check);
            if (own.watch && own.watch->written() && own.queue.load()) {
                run.check(own.queue.load() == &thread->queue, "the loop runs on another queue than the thread's");
                run.check(own.thread.load() == thread->threadID && windows == thread->threadID, [&] {
                    return std::format("the loop is on thread {}, the object says {}, Windows {}", own.thread.load(), thread->threadID, windows);
                });
                run.check(thread->running && !thread->queue.stopping, "the object doesn't say that the loop runs");
                run.check(thread->queue.done > before, "the count of jobs done stands still while the game draws");
                run.check(isIdle(*thread), "jobs are left between two frames");
            }
            Verdict verdict(ctx);
            verdict.add("RenderSubmissionThread::JobQueue::Run", run);
            verdict.add("RenderSubmissionThread::GetSingleton", run);
            verdict.add("RenderSubmissionThread::WaitUntilDone", own.waited, own.wait && own.wait->written() ? "" : ", its call isn't watched");
            return verdict.step();
        }

        std::string g_notCalled;

        /**
         * Queues SetStereo for the other value and then for the old one, and waits for each: the renderer's member follows. The game's
         * thread may hold the renderer once here, as before RenderPreUI's stages, and lets go of it in the same way. Held twice, the thread
         * that draws would wait for it for ever, so nothing is queued then.
         */
        std::optional<std::string> queueStereo(const f4cf::render::DrawFrame&)
        {
            auto* thread = Submission::GetSingleton();
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            const auto& lock = at<const CRITICAL_SECTION>(&renderer->data.rendererLock, 0);
            const bool isHeld = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(lock.OwningThread)) == GetCurrentThreadId();
            if (!thread || !thread->running || !isIdle(*thread) || (isHeld && lock.RecursionCount != 1)) {
                g_notCalled = std::format("the thread is busy, or the renderer is held {} times", isHeld ? lock.RecursionCount : 0);
                return std::nullopt;
            }
            const bool was = renderer->stereo;
            const auto pushed = thread->queue.pushed;
            const auto done = thread->queue.done;
            if (isHeld) {
                renderer->Unlock();
            }
            thread->QueueSetStereo(!was);
            thread->WaitUntilDone();
            const bool turned = renderer->stereo;
            thread->QueueSetStereo(was);
            thread->WaitUntilDone();
            const bool isBack = renderer->stereo == was;
            if (isHeld) {
                renderer->Lock();
            }
            renderer->stereo = was;
            if (turned == was || !isBack) {
                return "the renderer's stereo doesn't follow what was queued, once the wait is over";
            }
            if (thread->queue.pushed != pushed + 2 || thread->queue.done != done + 2) {
                return std::format("two jobs moved the counts by {} and {}", thread->queue.pushed - pushed, thread->queue.done - done);
            }
            return std::nullopt;
        }

        Step runOwnJob(Context& ctx)
        {
            if (ctx.step() == 0) {
                g_notCalled.clear();
            }
            auto step = re::runInDrawPass(ctx, queueStereo);
            if (step.outcome != Step::Outcome::Pass) {
                return step;
            }
            if (!g_notCalled.empty()) {
                return Step::skip(g_notCalled);
            }
            ctx.note("RenderSubmissionThread::QueueSetStereo", "2 ok");
            ctx.note("RenderSubmissionThread::WaitUntilDone", "2 ok");
            return Step::pass("each queued job had run when the wait for it was over");
        }

        /**
         * A measure, not a proof: how many draws each thread gives Direct3D in a frame.
         */
        Step countDraws(Context& ctx)
        {
            constexpr std::uint32_t FRAMES = 90;
            auto& before = ctx.state<std::vector<re::DrawCounts>>();
            if (ctx.step() == 0) {
                before = re::allDraws();
                return re::startDrawCount() ? Step::next() : Step::fail("the draws can't be counted: " + re::drawCountFailure());
            }
            if (ctx.step() < FRAMES) {
                return Step::next();
            }
            re::stopDrawCount();
            const double frames = ctx.step();
            const auto* thread = Submission::GetSingleton();
            double all = 0.0;
            double own = 0.0;
            for (const auto& now : re::allDraws()) {
                re::DrawCounts was;
                for (const auto& entry : before) {
                    was = entry.thread == now.thread ? entry : was;
                }
                if (now.all() == was.all()) {
                    continue;
                }
                const double draws = (now.draws - was.draws) / frames;
                const bool isOwn = thread && now.thread == thread->threadID;
                all += draws;
                own += isOwn ? draws : 0.0;
                ctx.note(isOwn                                ? "the thread that draws"
                         : now.thread == GetCurrentThreadId() ? "the game's thread"
                                                              : std::format("another thread, {}", now.thread),
                    std::format("{:.1f} draws a frame, {:.1f} of them instanced, and {:.1f} dispatches",
                        draws,
                        (now.instanced - was.instanced) / frames,
                        (now.dispatches - was.dispatches) / frames));
            }
            if (all <= 0.0) {
                return Step::skip("no draw was counted: nothing is drawn, or something wraps the renderer's context");
            }
            return Step::pass(std::format("{:.1f} draws a frame, {:.0f} % of them by the thread that draws", all, 100.0 * own / all));
        }
    }

    REBENCH_PROBE("R37", "submission-calls", Safety::Safe,
        {
            .kind = Kind::Load,
            .description = "each of the game's own calls that queue work for the thread that draws moves its count by one, or by none when there is nothing to draw",
            .atLoad = atLoad,
        },
        [](Context& ctx) -> Step {
            return watches().judge(ctx);
        });

    REBENCH_PROBE("R37", "submission-thread", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .description = "the thread that draws by its type information, its loop's thread by Windows, and RenderPreUI's wait for its jobs",
        },
        judgeThread);

    REBENCH_PROBE("R37", "submission-own-job", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "QueueSetStereo and WaitUntilDone in the frame's draw: the renderer's flag turns, and goes back",
        },
        runOwnJob);

    REBENCH_PROBE("R37", "draws-by-thread", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "how many draws and dispatches each thread gives Direct3D in a frame: a measure, no proof",
        },
        countDraws);
}
