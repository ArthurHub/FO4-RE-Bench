#include "core/re/DrawPass.h"

#include <atomic>
#include <mutex>

namespace re_bench::re
{
    namespace
    {
        /**
         * The one job waiting for a frame: the runner runs one probe at a time, so one slot is enough. The draw callback
         * takes it under the lock, runs it, and leaves the answer for the probe's next step.
         */
        struct Slot
        {
            std::mutex lock;
            DrawJob job;
            bool pending = false;
            bool done = false;
            std::optional<std::string> answer;
            std::uint32_t postedAt = 0;
        };

        Slot& slot()
        {
            static Slot s;
            return s;
        }

        /**
         * The bench's draw callback, registered once and active only while a job waits.
         */
        f4cf::render::DrawCallbackId callbackId()
        {
            static const auto id = f4cf::render::registerDrawCallback(
                "REBench probe draw pass",
                [](const f4cf::render::DrawFrame& a_frame) {
                    auto& s = slot();
                    const std::scoped_lock lock(s.lock);
                    if (!s.pending) {
                        return;
                    }
                    s.pending = false;
                    try {
                        s.answer = s.job(a_frame);
                    } catch (const std::exception& ex) {
                        s.answer = std::string("the job threw: ") + ex.what();
                    }
                    s.done = true;
                },
                f4cf::render::DRAW_ORDER_DEFAULT);
            return id;
        }
    }

    probe::Step runInDrawPass(probe::Context& ctx, const DrawJob& a_job, const std::uint32_t a_frames)
    {
        f4cf::render::ensureInstalled();
        auto& s = slot();
        const auto id = callbackId();
        {
            const std::scoped_lock lock(s.lock);
            if (!s.pending && !s.done) {
                s.job = a_job;
                s.pending = true;
                s.postedAt = ctx.frame();
                f4cf::render::setDrawCallbackActive(id, true, false);
                return probe::Step::next();
            }
            if (s.done) {
                s.done = false;
                s.job = {};
                f4cf::render::setDrawCallbackActive(id, false, false);
                const auto answer = std::move(s.answer);
                s.answer.reset();
                return answer ? probe::Step::fail(*answer) : probe::Step::pass();
            }
            if (ctx.frame() - s.postedAt > a_frames) {
                s.pending = false;
                s.job = {};
                f4cf::render::setDrawCallbackActive(id, false, false);
                return probe::Step::fail(std::format("the draw pass didn't run the job in {} frames (no host, or a loading screen)", a_frames));
            }
        }
        return probe::Step::next();
    }
}
