#pragma once

// The waters of the water system, for the R41 probes that watch it.

#include <algorithm>
#include <cstdint>
#include <mutex>

#include "RE/Bethesda/BSLock.h"
#include "RE/Bethesda/TESWaterForm.h"
#include "RE/Bethesda/TESWaterObject.h"
#include "RE/NetImmerse/NiNode.h"

namespace re_bench::probe::r41
{
    /**
     * The water system's list, held against other threads as the engine's own functions that add and remove water hold it.
     */
    class HeldWaters
    {
    public:
        explicit HeldWaters(const RE::TESWaterSystem& a_system)
            : _system(a_system),
              _guard(const_cast<RE::BSSpinLock&>(a_system.lock))
        {}

        /**
         * Whether one of the waters is this object's, and of this form when there is one.
         */
        [[nodiscard]] bool has(const RE::NiAVObject* a_object, const RE::TESWaterForm* a_form = nullptr) const
        {
            return std::ranges::any_of(_system.waterObjects, [&](const auto& a_water) {
                return a_water && a_water->waterObject.get() == a_object && (!a_form || a_water->waterType == a_form);
            });
        }

        /**
         * How many of the waters are a_root or below it.
         */
        [[nodiscard]] std::uint32_t below(const RE::NiAVObject* a_root) const
        {
            std::uint32_t count = 0;
            for (const auto& water : _system.waterObjects) {
                const RE::NiAVObject* object = water ? water->waterObject.get() : nullptr;
                while (object && object != a_root) {
                    object = object->parent;
                }
                count += object ? 1 : 0;
            }
            return count;
        }

    private:
        const RE::TESWaterSystem& _system;
        std::scoped_lock<RE::BSSpinLock> _guard;
    };

    inline bool hasWater(const RE::TESWaterSystem& a_system, const RE::NiAVObject* a_object, const RE::TESWaterForm* a_form = nullptr)
    {
        return HeldWaters(a_system).has(a_object, a_form);
    }

    inline std::uint32_t watersBelow(const RE::TESWaterSystem& a_system, const RE::NiAVObject* a_root)
    {
        return HeldWaters(a_system).below(a_root);
    }
}
