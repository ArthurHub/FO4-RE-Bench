#pragma once

#include <optional>

#include "core/game/Placing.h"
#include "core/re/MenuScene.h"

// Game side: a target for a caster's ray, for the picking probes.
namespace re_bench::re
{
    struct Ray
    {
        RE::NiPoint3 from;
        RE::NiPoint3 along;
        float length = 0.0F;
    };

    /**
     * The ray that picks what to activate or grab: the camera's on flat, on VR the primary wand's, as S19/wand-pick has it. Its length is
     * one the game picks at.
     */
    inline std::optional<Ray> pickRay()
    {
#ifdef ENABLE_FALLOUT_VR
        const auto* nodes = RE::PlayerCharacter::GetSingleton()->GetVRNodes();
        if (!nodes || !nodes->primaryWandNode) {
            return std::nullopt;
        }
        const auto* aim = nodes->primaryWeaponOffsetNode ? nodes->primaryWeaponOffsetNode : nodes->primaryWandNode;
        const auto& row = aim->world.rotate.entry[1];
        return Ray{ .from = nodes->primaryWandNode->world.translate, .along = { row[0], row[1], row[2] }, .length = 60.0F };
#else
        const auto* camera = RE::Main::WorldRootCamera();
        if (!camera) {
            return std::nullopt;
        }
        const auto& row = camera->world.rotate.entry[0];
        return Ray{ .from = camera->world.translate, .along = { row[0], row[1], row[2] }, .length = 110.0F };
#endif
    }

    /**
     * What the game picks along that ray.
     */
    inline RE::ObjectRefHandle picked()
    {
#ifdef ENABLE_FALLOUT_VR
        return RE::ViewCasterPrimaryWand::GetSingleton()->QActivatePickRef();
#else
        return RE::ViewCaster::GetSingleton()->QActivatePickRef();
#endif
    }

    /**
     * Places a container of the kind the player's cell has with the middle of its bounds at a_point, turned to heading
     * 0 so the bounds stay axis-aligned. A container holds still where it is put (no physics) and the activation pick
     * takes it. An empty handle without a container in the cell.
     */
    inline RE::ObjectRefHandle placeContainerAt(const RE::NiPoint3& a_point)
    {
        const auto model = findInPlayerCell([](RE::TESObjectREFR& reference) {
            return reference.GetObjectReference()->GetFormType() == RE::ENUM_FORM_ID::kCONT;
        });
        auto* base = model ? model->GetObjectReference() : nullptr;
        if (!base) {
            return {};
        }
        const auto& bounds = base->boundData;
        const RE::NiPoint3 middle{ (bounds.boundMin.x + bounds.boundMax.x) / 2.0f, (bounds.boundMin.y + bounds.boundMax.y) / 2.0f, (bounds.boundMin.z + bounds.boundMax.z) / 2.0f };
        return f4cf::game::placeInWorld(*base, a_point - middle, 0.0f);
    }
}
