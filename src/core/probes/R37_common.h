#pragma once

// What the R37 probes share: short names for the watches that see effects, and reads of what they look at.

#include <Windows.h>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "core/probe/EffectTally.h"
#include "core/probe/Probe.h"
#include "core/probes/R31_common.h"
#include "core/re/EffectWatch.h"

namespace re_bench::probe::r37
{
    using Call = re::WatchCall;
    using r31_common::isA;
    using re::Judge;

    template <class T>
    T* arg(const Call& a_call, const std::size_t a_index)
    {
        return re::argument<T>(a_call, a_index);
    }

    /**
     * A member by its offset, for what FO4-CommonLib has no name for.
     */
    template <class T>
    T& at(const void* a_object, const std::size_t a_offset)
    {
        return *reinterpret_cast<T*>(reinterpret_cast<std::uintptr_t>(a_object) + a_offset);
    }

    /**
     * A float the caller passed on the stack: the watch keeps those as integers.
     */
    inline float stackFloat(const Call& a_call, const std::size_t a_index)
    {
        return std::bit_cast<float>(static_cast<std::uint32_t>(a_call.args[a_index]));
    }

    inline bool isNear(const float a_one, const float a_other, const float a_most = 1e-4F)
    {
        return std::abs(a_one - a_other) <= a_most;
    }

    /**
     * Gathers the outcome of several bindings' tallies: a note for each, and what the probe ends with.
     */
    class Verdict
    {
    public:
        explicit Verdict(Context& a_ctx)
            : _ctx(a_ctx)
        {}

        void add(const std::string_view a_binding, const EffectTally& a_tally, const std::string_view a_more = "")
        {
            _ctx.note(std::string(a_binding), a_tally.text() + std::string(a_more));
            switch (a_tally.state()) {
            case EffectState::Wrong:
                _wrong += (_wrong.empty() ? "" : "; ") + std::string(a_binding) + ": " + a_tally.text();
                break;
            case EffectState::Judged:
                ++_judged;
                break;
            default:
                _open += (_open.empty() ? "" : ", ") + std::string(a_binding);
                break;
            }
        }

        /**
         * Fails with what was wrong, skips when nothing was seen, else passes and names what is left.
         */
        [[nodiscard]] Step step() const
        {
            if (!_wrong.empty()) {
                return Step::fail(_wrong);
            }
            if (_judged == 0) {
                return Step::skip("the game did none of it with something to judge: " + _open);
            }
            return Step::pass(std::format("{} did what they say{}{}", _judged, _open.empty() ? "" : "; not judged: ", _open));
        }

    private:
        Context& _ctx;
        std::string _wrong;
        std::string _open;
        std::uint32_t _judged = 0;
    };
}
