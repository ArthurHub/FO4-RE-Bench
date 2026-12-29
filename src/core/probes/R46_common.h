#pragma once

// What the R46 probes share: the R43 probes' helpers, and things of the bench's own in the world.

#include <cmath>
#include <format>
#include <string>
#include <vector>

#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"

#include "core/game/Placing.h"
#include "core/probes/R43_common.h"

namespace re_bench::probe::r46
{
    using namespace r43;
    using Reference = RE::NiPointer<RE::TESObjectREFR>;

    /**
     * A place in front of the player on his floor, a_side units to his right.
     */
    inline RE::NiPoint3 ahead(const float a_forward, const float a_side = 0.0F, const float a_up = 0.0F)
    {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const float heading = player->data.angle.z;
        const auto& feet = player->data.location;
        return { feet.x + std::sin(heading) * a_forward + std::cos(heading) * a_side, feet.y + std::cos(heading) * a_forward - std::sin(heading) * a_side, feet.z + a_up };
    }

    /**
     * The references a probe has made. They are kept by their handles, and the probe takes them away with it.
     */
    class Things
    {
    public:
        /**
         * One reference of a base at a place; an empty handle when it isn't made.
         */
        RE::ObjectRefHandle place(Context& a_ctx, RE::TESBoundObject* a_base, const RE::NiPoint3& a_spot, const float a_heading = 0.0F)
        {
            if (!a_base) {
                return {};
            }
            const auto handle = f4cf::game::placeInWorld(*a_base, a_spot, a_heading);
            if (const auto reference = handle ? handle.get() : Reference()) {
                adopt(a_ctx, *reference);
                return handle;
            }
            return {};
        }

        /**
         * Takes a reference over that the engine made for a call of the probe's.
         */
        void adopt(Context& a_ctx, RE::TESObjectREFR& a_reference)
        {
            a_ctx.ownRef(a_reference.GetFormID());
            _handles.push_back(a_reference.GetHandle());
        }

        /**
         * Whether each of them has its 3D.
         */
        [[nodiscard]] bool isLoaded() const
        {
            return std::ranges::all_of(_handles, [](const RE::ObjectRefHandle& a_handle) {
                const auto reference = a_handle ? a_handle.get() : Reference();
                return reference && reference->Get3D();
            });
        }

        /**
         * The bases of those that have no 3D, for a message.
         */
        [[nodiscard]] std::string unloaded() const
        {
            std::string bases;
            for (const auto& handle : _handles) {
                const auto reference = handle ? handle.get() : Reference();
                if (!reference || !reference->Get3D()) {
                    const auto* base = reference ? reference->GetObjectReference() : nullptr;
                    bases += std::format("{}{:08X}", bases.empty() ? "" : ", ", base ? base->GetFormID() : 0);
                }
            }
            return bases;
        }

        void removeAll(Context& a_ctx)
        {
            for (const auto& handle : _handles) {
                const auto reference = handle ? handle.get() : Reference();
                if (reference && !reference->IsDeleted()) {
                    a_ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
            }
            _handles.clear();
        }

    private:
        std::vector<RE::ObjectRefHandle> _handles;
    };
}
