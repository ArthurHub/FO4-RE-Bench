#pragma once

// What the R41 probes share: reads of members by their offset, and short forms of a watched function's row.

#include <Windows.h>

#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <optional>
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

namespace re_bench::probe::r41
{
    using Call = re::WatchCall;
    using Rows = std::vector<re::EffectRow>;
    using Start = std::function<re::Judge(const Call&)>;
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
     * An argument of a call as the number it is, without what the caller left in the register above it.
     */
    template <std::integral T>
    T number(const Call& a_call, const std::size_t a_index)
    {
        return static_cast<T>(a_call.args[a_index]);
    }

    inline bool flag(const Call& a_call, const std::size_t a_index)
    {
        return (a_call.args[a_index] & 0xFF) != 0;
    }

    inline bool answer(const Call& a_call)
    {
        return (a_call.result & 0xFF) != 0;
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
     * A value of a buffer that needn't be aligned.
     */
    template <class T>
    T readAt(const void* a_buffer, const std::size_t a_offset)
    {
        T value{};
        std::memcpy(&value, static_cast<const std::byte*>(a_buffer) + a_offset, sizeof(T));
        return value;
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
     * A reference as an object of its class. Null for one of another class, and for a handle without one.
     */
    template <class T>
    RE::NiPointer<T> held(const RE::ObjectRefHandle& a_handle)
    {
        const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
        return RE::NiPointer<T>(reference ? reference->As<T>() : nullptr);
    }

    template <class T>
    bool differs(const T& a_one, const T& a_other)
    {
        if constexpr (std::floating_point<T>) {
            return !isNear(a_one, a_other, T(1e-5));
        } else {
            return !(a_one == a_other);
        }
    }

    /**
     * The start of a row that looks at one thing. a_read takes it from the arguments, before and after the call; one it can't take leaves the
     * call unjudged. a_holds says whether the two fit what the call was told and answered, and a_wrong is what a call that doesn't fit gets.
     */
    template <class Read, class Holds>
    Start looksAt(Read a_read, Holds a_holds, const std::string_view a_wrong)
    {
        return [a_read, a_holds, a_wrong](const Call& a_call) -> Judge {
            auto before = a_read(a_call);
            if (!before) {
                return {};
            }
            return [a_read, a_holds, a_wrong, before = std::move(before)](const Call& a_done, EffectTally& a_tally) {
                const auto after = a_read(a_done);
                if (!after) {
                    return;
                }
                a_tally.check(a_holds(*before, *after, a_done), a_wrong);
                if (differs(*before, *after)) {
                    a_tally.changed();
                }
            };
        };
    }

    /**
     * The start of a row for a thing that becomes what the arguments say. a_read takes it before and after the call, a_wanted gives what it
     * has to be from the arguments.
     */
    template <class Read, class Wanted>
    Start becomes(const std::string_view a_what, Read a_read, Wanted a_wanted)
    {
        return [a_what, a_read, a_wanted](const Call& a_call) -> Judge {
            return [a_what, a_read, before = a_read(a_call), wanted = a_wanted(a_call)](const Call& a_done, EffectTally& a_tally) {
                a_tally.became(a_what, before, a_read(a_done), wanted);
            };
        };
    }

    /**
     * The start of a row that is judged by what is there after the call alone.
     */
    template <class Look>
    Start after(Look a_look)
    {
        return [a_look](const Call&) -> Judge {
            return a_look;
        };
    }
}
