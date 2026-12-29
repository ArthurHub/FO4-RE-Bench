#include "core/re/EffectWatch.h"

#include <format>
#include <string>

namespace re_bench::re
{
    namespace
    {
        /**
         * The judges of this thread's calls that haven't returned.
         */
        probe::OpenCalls<Judge>& openCalls()
        {
            thread_local probe::OpenCalls<Judge> open;
            return open;
        }
    }

    EffectWatches::Entry::Entry(EffectRow a_row)
        : row(std::move(a_row)),
          name("effect of " + std::string(row.binding)),
          tally(row.needs)
    {}

    EffectWatches::EffectWatches(std::vector<EffectRow> a_rows)
    {
        for (auto& row : a_rows) {
            _entries.push_back(std::make_unique<Entry>(std::move(row)));
        }
    }

    /**
     * Writes the watches this runtime has a function for. A second call does nothing.
     */
    void EffectWatches::install(const bool a_atLoad)
    {
        for (const auto& entry : _entries) {
            if (entry->watch || entry->row.prologues[runtimeIndex()].empty()) {
                continue;
            }
            entry->watch = &installWatch({ .binding = entry->name, .function = entry->row.function(), .prologues = entry->row.prologues, .shape = entry->row.shape }, a_atLoad);
            if (!entry->watch->written()) {
                continue;
            }
            // the after-check first: a call that has a before without an after would leave its judge open
            entry->watch->setAfter([own = entry.get()](const WatchCall& a_call) {
                if (const auto judge = openCalls().pop(own); judge && *judge) {
                    (*judge)(a_call, own->tally);
                }
            });
            entry->watch->setBefore([own = entry.get()](const WatchCall& a_call) {
                openCalls().push(own, own->tally.wantsMore() ? own->row.start(a_call) : Judge());
            });
        }
    }

    /**
     * Notes every function. Fails with those whose calls did something else, or whose watch couldn't be written; passes when at least one was
     * judged, and names the others.
     */
    probe::Step EffectWatches::judge(probe::Context& a_ctx) const
    {
        std::string wrong;
        std::string open;
        std::uint32_t judged = 0;
        for (const auto& entry : _entries) {
            const std::string binding(entry->row.binding);
            if (!entry->watch) {
                continue;
            }
            if (!entry->watch->written()) {
                a_ctx.note(binding, "0 calls: not watched, " + entry->watch->failure());
                wrong += (wrong.empty() ? "" : "; ") + binding + " isn't watched: " + entry->watch->failure();
                continue;
            }
            a_ctx.note(binding, std::format("{} (called {} times)", entry->tally.text(), entry->watch->calls()));
            switch (entry->tally.state()) {
            case probe::EffectState::Wrong:
                wrong += (wrong.empty() ? "" : "; ") + binding + ": " + entry->tally.text();
                break;
            case probe::EffectState::Judged:
                ++judged;
                break;
            default:
                open += (open.empty() ? "" : ", ") + binding;
                break;
            }
        }
        if (!wrong.empty()) {
            return probe::Step::fail(wrong);
        }
        if (judged == 0) {
            return probe::Step::skip("the engine called none of them with something to judge yet");
        }
        return probe::Step::pass(std::format("{} functions did what they say{}{}", judged, open.empty() ? "" : "; not judged: ", open));
    }
}
