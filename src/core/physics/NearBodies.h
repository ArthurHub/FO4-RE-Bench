#pragma once

#include <vector>

#include "core/physics/PhysicsSettings.h"

namespace re_bench::physics
{
    /**
     * The bodies of one physics world that have another quality or other motion properties than the game gave them: clutter
     * and weapons near the player, and what is held. Each gets its own back when it is no longer near, or its switch goes
     * off. Only for the thread that updates the world, before a step.
     */
    class NearBodies
    {
    public:
        void update(RE::hknpBSWorld& world, const RE::hkVector4f& player, const Settings& settings);
        void forget();

        [[nodiscard]] std::size_t size() const
        {
            return _changed.size();
        }

    private:
        struct Changed
        {
            RE::hknpBodyId id;
            std::uintptr_t owner = 0; // the body's collision object: another one has the ID when it differs
            std::uint8_t quality = 0;
            bool hasQuality = false;
            std::uint16_t properties = 0;
            std::uint16_t stabilized = 0;
            bool hasProperties = false;
        };

        void change(RE::hknpBSWorld& world, Changed& body, const Settings& settings);
        std::uint16_t stabilizedLike(RE::hknpBSWorld& world, std::uint16_t properties);

        std::vector<Changed> _changed;
        // the world's motion properties, and the entry made of each
        std::vector<std::pair<std::uint16_t, std::uint16_t>> _stabilized;
    };
}
