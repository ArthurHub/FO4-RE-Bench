#pragma once

// The functions Main gives the draw each frame, by what they draw. Several probes compare what a slot of DrawWorld holds with them.

#include <cstdint>

#include "REL/Relocation.h"

namespace re_bench::probe
{
    enum class DrawFunction : std::uint8_t
    {
        UpdateWater,
        CompanionLocalMap,
        Interface3D,
        Interface3DPost,
        OcclusionMap,
    };

    /**
     * The game's own function for a slot, read in the exes where Main hands it to the slot's setter.
     */
    inline const void* drawFunction(const DrawFunction a_function)
    {
        const auto id = [&] {
            switch (a_function) {
            case DrawFunction::UpdateWater:
                return REL::VariantID(266071, 2213952, 0x7CE9E0);
            case DrawFunction::CompanionLocalMap:
                return REL::VariantID(1522467, 2224098, 0xB95270);
            case DrawFunction::Interface3D:
                return REL::VariantID(1530306, 2222550, 0xB01520);
            case DrawFunction::Interface3DPost:
                return REL::VariantID(386550, 2222551, 0xB01550);
            default:
                return REL::VariantID(1114882, 2208812, 0x634300);
            }
        }();
        return reinterpret_cast<const void*>(REL::Relocation<std::uintptr_t>{ id }.address());
    }
}
