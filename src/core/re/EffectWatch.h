#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "core/probe/EffectTally.h"
#include "core/probe/Probe.h"
#include "core/re/Watch.h"

// Game side: watches that see what a function does and not only how it is called. Each looks at the start of a call at what the function is
// about to change, and at its return at what became of it.
namespace re_bench::re
{
    /**
     * What a call is judged by after it returned, with what was read at its start inside it. Empty for a call there is nothing to judge.
     */
    using Judge = std::function<void(const WatchCall&, probe::EffectTally&)>;

    /**
     * One watched function. `start` runs on the calling thread before the function, with the arguments only, and gives the judge that runs
     * on the same thread right after it.
     */
    struct EffectRow
    {
        std::string_view binding;
        // its address; not to be asked for where the runtime's prologue is empty
        std::uintptr_t (*function)();
        std::array<std::string_view, 4> prologues;
        probe::Needs needs;
        std::function<Judge(const WatchCall&)> start;
        WatchShape shape = WatchShape::Ints;
    };

    /**
     * The rows of one probe with their watches and tallies. The watches have names of their own, so they go on top of another probe's watch
     * of the same function and leave that one's checks alone. Written at plugin load, where a hook on a hook can be.
     */
    class EffectWatches
    {
    public:
        explicit EffectWatches(std::vector<EffectRow> a_rows);
        void install(bool a_atLoad);
        probe::Step judge(probe::Context& a_ctx) const;

    private:
        struct Entry
        {
            EffectRow row;
            std::string name;
            probe::EffectTally tally;
            Watch* watch = nullptr;

            explicit Entry(EffectRow a_row);
        };

        std::vector<std::unique_ptr<Entry>> _entries;
    };

    /**
     * An argument of a call as the pointer it is.
     */
    template <class T>
    T* argument(const WatchCall& a_call, const std::size_t a_index)
    {
        return reinterpret_cast<T*>(a_call.args[a_index]);
    }
}
