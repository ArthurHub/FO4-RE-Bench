#include "core/physics/NearBodies.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace
{
    constexpr std::uint8_t HIGH_QUALITY = 7;
    constexpr std::uint16_t NO_PROPERTIES = 0xFFFF;
    // the grab spring sets this flag on the body it holds
    constexpr std::uint32_t HELD_FLAG = 0x08000000;

    bool isHeld(const RE::hknpBody& body)
    {
        return (body.flags & HELD_FLAG) != 0;
    }

    /**
     * Whether a body is a thing of the kinds to change: clutter or a weapon that the solver moves. Ragdolls, characters,
     * debris and what moves only as it is told are not.
     */
    bool isClutter(const RE::hknpBody& body)
    {
        const auto layer = static_cast<RE::COL_LAYER>(body.collisionFilterInfo & 0x7F);
        return RE::IsBodyDynamic(body) && (layer == RE::COL_LAYER::kClutter || layer == RE::COL_LAYER::kClutterLarge || layer == RE::COL_LAYER::kWeapon);
    }

    float distance(const RE::hknpBody& body, const RE::hkVector4f& place)
    {
        const float x = body.translation[0] - place.x;
        const float y = body.translation[1] - place.y;
        const float z = body.translation[2] - place.z;
        return std::sqrt(x * x + y * y + z * z);
    }
}

namespace re_bench::physics
{
    /**
     * Gives the awake clutter near `player` (a place in Havok's units) what `settings` ask for, and each body that has gone
     * its own values back. A body stays changed until it is a fifth farther away than the radius.
     */
    void NearBodies::update(RE::hknpBSWorld& world, const RE::hkVector4f& player, const Settings& settings)
    {
        const float radius = settings.nearRadius * RE::BS_TO_HK_SCALE;
        const auto& bodies = world.bodyManager.bodies;
        const auto wanted = [&](const RE::hknpBody& body, const float reach) {
            return settings.changesBodies() && isClutter(body) && (isHeld(body) || distance(body, player) <= reach);
        };

        std::vector<Changed> kept;
        for (auto& changed : _changed) {
            if (changed.id.value >= static_cast<std::uint32_t>(bodies.size())) {
                continue;
            }
            const auto& body = world.GetBody(changed.id);
            if (body.userData != changed.owner || !RE::IsBodyDynamic(body)) {
                continue;
            }
            const bool stays = wanted(body, radius * 1.2F);
            change(world, changed, stays ? settings : Settings{});
            if (stays) {
                kept.push_back(changed);
            }
        }
        _changed = std::move(kept);

        if (!settings.changesBodies()) {
            return;
        }
        // a copy: a change of a body may change the list
        std::vector<RE::hknpBodyId> active(world.bodyManager.activeBodyIds.begin(), world.bodyManager.activeBodyIds.end());
        for (const auto id : active) {
            const auto& body = world.GetBody(id);
            const bool isKnown = std::ranges::any_of(_changed, [&](const Changed& changed) {
                return changed.id.value == id.value;
            });
            if (!isKnown && wanted(body, radius)) {
                Changed changed{ .id = id, .owner = body.userData };
                change(world, changed, settings);
                _changed.push_back(changed);
            }
        }
    }

    /**
     * Drops what is known of a world that is gone.
     */
    void NearBodies::forget()
    {
        _changed.clear();
        _stabilized.clear();
    }

    /**
     * Brings one body to what the settings ask for, keeping its own values the first time and putting them back when they
     * no longer do. A value that something else has written since stays.
     */
    void NearBodies::change(RE::hknpBSWorld& world, Changed& body, const Settings& settings)
    {
        if (settings.highQualityNear && !body.hasQuality) {
            body.quality = world.GetBody(body.id).qualityId;
            body.hasQuality = true;
            world.SetBodyQuality(body.id, HIGH_QUALITY);
        } else if (!settings.highQualityNear && body.hasQuality) {
            body.hasQuality = false;
            if (world.GetBody(body.id).qualityId == HIGH_QUALITY) {
                world.SetBodyQuality(body.id, body.quality);
            }
        }

        const auto* motion = world.GetBodyMotion(body.id);
        if (!motion) {
            return;
        }
        if (settings.stabilizeNear && !body.hasProperties) {
            const auto own = motion->motionPropertiesId;
            if (const auto stabilized = stabilizedLike(world, own); stabilized != NO_PROPERTIES) {
                body.properties = own;
                body.stabilized = stabilized;
                body.hasProperties = true;
                world.SetBodyMotionProperties(body.id, RE::hknpMotionPropertiesId_Handle{ stabilized });
            }
        } else if (!settings.stabilizeNear && body.hasProperties) {
            body.hasProperties = false;
            if (motion->motionPropertiesId == body.stabilized) {
                world.SetBodyMotionProperties(body.id, RE::hknpMotionPropertiesId_Handle{ body.properties });
            }
        }
    }

    /**
     * The world's entry that is `properties` with the solver's stabilization at the third of its four strengths, made once.
     * The entry known is compared with the wanted one: another world can come to lie where a freed one was, and its library
     * has something else, or nothing, at that place.
     */
    std::uint16_t NearBodies::stabilizedLike(RE::hknpBSWorld& world, const std::uint16_t properties)
    {
        auto* library = world.motionPropertiesLibrary;
        const auto size = library ? static_cast<std::uint32_t>(library->entries.elements.size()) : 0U;
        if (properties >= size) {
            return NO_PROPERTIES;
        }
        auto entry = library->entries.elements[properties].pod;
        const float gravity = std::sqrt(world.gravity.x * world.gravity.x + world.gravity.y * world.gravity.y + world.gravity.z * world.gravity.z);
        entry.SetSolverStabilization(RE::hknpMotionProperties::SolverStabilizationType::kHigh, gravity);
        const auto isKnown = [&](const std::pair<std::uint16_t, std::uint16_t>& known) {
            return known.first == properties && known.second < size && std::memcmp(&library->entries.elements[known.second].pod, &entry, sizeof(entry)) == 0;
        };
        if (const auto known = std::ranges::find_if(_stabilized, isKnown); known != _stabilized.end()) {
            return known->second;
        }
        std::erase_if(_stabilized, [&](const auto& known) {
            return known.first == properties;
        });
        const auto made = library->AddEntry(entry).value;
        _stabilized.emplace_back(properties, made);
        return made;
    }
}
