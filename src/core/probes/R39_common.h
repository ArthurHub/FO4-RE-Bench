#pragma once

// What the Strict3 probes share: short names for the watches that see effects, and reads of members by their offset.

#include <Windows.h>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/probe/EffectTally.h"
#include "core/probe/Probe.h"
#include "core/probes/R31_common.h"
#include "core/probes/R38_common.h"
#include "core/re/EffectWatch.h"

namespace re_bench::probe::r39
{
    using Call = re::WatchCall;
    using r31_common::isA;
    using r38::Phase;
    using r38::Swapped;
    using r38::Tally;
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
    const T& at(const void* a_object, const std::size_t a_offset)
    {
        return *reinterpret_cast<const T*>(static_cast<const std::byte*>(a_object) + a_offset);
    }

    /**
     * A float the caller passed on the stack: the watch keeps those as integers.
     */
    inline float stackFloat(const Call& a_call, const std::size_t a_index)
    {
        return std::bit_cast<float>(static_cast<std::uint32_t>(a_call.args[a_index]));
    }

    inline bool answer(const Call& a_call)
    {
        return (a_call.result & 0xFF) != 0;
    }

    inline bool isNear(const float a_one, const float a_other, const float a_most = 1e-4F)
    {
        return std::abs(a_one - a_other) <= a_most;
    }

    /**
     * Whether this is the thread the game runs its frame on, which is also the one that loads the plugins.
     */
    inline bool onGameThread()
    {
        static const auto LOADED_ON = GetCurrentThreadId();
        return GetCurrentThreadId() == LOADED_ON;
    }

    inline std::vector<re::EffectRow> joined(std::vector<std::vector<re::EffectRow>> a_parts)
    {
        // the first call of onGameThread, made while the plugin loads
        onGameThread();
        std::vector<re::EffectRow> all;
        for (auto& part : a_parts) {
            for (auto& one : part) {
                all.push_back(std::move(one));
            }
        }
        return all;
    }
}

#include "core/probes/R39_table.h"
