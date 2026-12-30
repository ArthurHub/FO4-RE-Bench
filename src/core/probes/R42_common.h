#pragma once

// What the R42 probes share: the R41 probes' short forms of a watched function's row, and a few reads of their own.

#include <cstddef>
#include <cstdint>
#include <utility>

#include "RE/Bethesda/BSStorage.h"

#include "core/probes/R41_common.h"
#include "core/probes/R42_table.h"

namespace re_bench::probe::r42
{
    using namespace r41;

    /**
     * How far a storage has been read or written, with what is still in its stream buffer.
     */
    inline std::size_t position(const RE::BSStorage* a_storage)
    {
        return a_storage->GetPosition();
    }

    /**
     * The value of an offset on this runtime: VR's and 1.10.163's, or that of 1.10.984 and later.
     */
    inline std::size_t offset(const std::size_t a_old, const std::size_t a_new)
    {
        return REL::Module::IsNG() ? a_new : a_old;
    }

    /**
     * The value of an offset that is VR's alone, or that of every flat version.
     */
    inline std::size_t vrOffset(const std::size_t a_vr, const std::size_t a_flat)
    {
        return REL::Module::IsVR() ? a_vr : a_flat;
    }

    /**
     * All rows of a probe's areas in one list.
     */
    template <class... Parts>
    Rows together(Parts... a_parts)
    {
        Rows every;
        const auto add = [&](Rows a_part) {
            for (auto& one : a_part) {
                every.push_back(std::move(one));
            }
        };
        (add(a_parts()), ...);
        return every;
    }
}
