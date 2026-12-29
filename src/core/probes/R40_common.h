#pragma once

// What the R40 probes share: reads of members by their offset, and the watches that see what a call changed.

#include <Windows.h>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/EffectTally.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R38_common.h"
#include "core/re/EffectWatch.h"

namespace re_bench::probe::r40
{
    using Call = re::WatchCall;
    using common::fEqual;
    using d_common::className;
    using d_common::placeSettler;
    using d_common::removeSettler;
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
    T& at(const void* a_object, const std::size_t a_offset)
    {
        return *reinterpret_cast<T*>(reinterpret_cast<std::uintptr_t>(a_object) + a_offset);
    }

    inline bool answer(const Call& a_call)
    {
        return (a_call.result & 0xFF) != 0;
    }

    inline bool isNear(const float a_one, const float a_other, const float a_most = 1e-3F)
    {
        return std::abs(a_one - a_other) <= a_most;
    }

    inline bool isNear(const RE::NiPoint3& a_one, const RE::NiPoint3& a_other, const float a_most = 1e-2F)
    {
        return isNear(a_one.x, a_other.x, a_most) && isNear(a_one.y, a_other.y, a_most) && isNear(a_one.z, a_other.z, a_most);
    }

    inline std::string text(const RE::NiPoint3& a_point)
    {
        return std::format("({:.2f}, {:.2f}, {:.2f})", a_point.x, a_point.y, a_point.z);
    }

    /**
     * A reference's own class, null when the handle is empty or it is something else.
     */
    template <class T>
    RE::NiPointer<T> held(const RE::ObjectRefHandle& a_handle)
    {
        const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
        return RE::NiPointer<T>(reference ? reference->As<T>() : nullptr);
    }
}
