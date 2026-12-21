// Slice S19, the part both games share: the look caster (ViewCaster). Its members are checked by the RTTI of what sits
// where the layout puts it; its functions against each other and against a reference the probe places in its ray.
// The VR-only part of the slice is in src/vr/probes/S19Probes.cpp.

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr RE::TESFormID PISTOL_10MM = 0x4822;

        // The C++ name RTTI gives an object, or "" when it has none.
        std::string classOf(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : std::string{};
        }

        // What GetViewCasterDataRef answers: a function on flat, a virtual one on VR.
        RE::ObjectRefHandle dataRefPick(RE::ViewCasterBase& caster)
        {
            return caster.GetViewCasterDataRef().activatePickRef;
        }

        Step viewCasterLayout(Context& ctx)
        {
            auto* caster = RE::ViewCaster::GetSingleton();
            if (!caster) {
                return Step::fail("ViewCaster::GetSingleton() is null with a world loaded");
            }
#ifdef ENABLE_FALLOUT_VR
            // VR gives the caster a vtable: the object itself names its class
            if (const auto name = classOf(caster); name != "ViewCaster") {
                return Step::fail(std::format("the singleton is a '{}', not a ViewCaster", name));
            }
#endif
            // the event source at updateEventSource and the shape at sphereShape, by their own vtables
            const auto source = classOf(caster->updateEventSource);
            ctx.note("updateEventSource", source);
            if (!source.contains("BSTValueEventSource") || !source.contains("ViewCasterUpdateEvent")) {
                return Step::fail(std::format("updateEventSource holds a '{}'", source));
            }
            const auto shape = classOf(caster->sphereShape.get());
            ctx.note("sphereShape", shape);
            if (shape != "hknpSphereShape") {
                return Step::fail(std::format("sphereShape is a '{}'", shape));
            }

            // the three ways to the pick agree; GetGrabObjectData also gives the caster's point
            const auto pick = caster->QActivatePickRef();
            RE::ViewCasterBase::GrabObjectData grab{};
            caster->GetGrabObjectData(grab);
            const auto data = dataRefPick(*caster);
            ctx.note("pick", std::format("{:08X}, grab {:08X}, data {:08X}", pick.native_handle(), grab.activatePickRef.native_handle(), data.native_handle()));
            ctx.note("point", std::format("{} {} {}", grab.unk00.x, grab.unk00.y, grab.unk00.z));
            if (pick != grab.activatePickRef || pick != data) {
                return Step::fail("QActivatePickRef, GetGrabObjectData and GetViewCasterDataRef give different picks");
            }
            if (caster != RE::ViewCaster::GetSingleton()) {
                return Step::fail("another object on the second call");
            }
            return Step::pass("the event source and the sphere shape sit where the layout has them, and the pick reads alike three ways");
        }

#ifndef ENABLE_FALLOUT_VR
        // Turns the player's look 63 degrees down, places a pistol on the floor where the camera's +Y meets it and waits
        // for the look caster to pick it. Flat only: on VR the wands pick.
        Step viewCasterPick(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle placed;
                std::uint32_t formId = 0;
                std::uint32_t placedAt = 0;
            };

            auto& state = ctx.state<State>();
            auto* caster = RE::ViewCaster::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                // the look down (pitch, radians, positive down) is lasting, which is fine
                const auto angle = player->data.angle;
                player->SetAngleOnReference({ 1.1f, angle.y, angle.z });
                return Step::next();
            }
            if (state.placedAt == 0) {
                if (ctx.step() < 10) {
                    return Step::next();
                }
                auto* camera = RE::PlayerCamera::GetSingleton();
                auto* pistol = RE::TESForm::GetFormByID<RE::TESBoundObject>(PISTOL_10MM);
                if (!caster || !camera || !camera->cameraRoot || !pistol) {
                    return Step::fail("no caster, camera or 10mm pistol");
                }
                const auto& world = camera->cameraRoot->world;
                const RE::NiPoint3 forward{ world.rotate.entry[0][1], world.rotate.entry[1][1], world.rotate.entry[2][1] };
                const float drop = world.translate.z - player->data.location.z;
                if (forward.z > -0.2f || drop < 10.0f) {
                    return Step::fail(std::format("the camera doesn't look down at the floor (+Y z {:.2f})", forward.z));
                }
                auto at = world.translate + forward * (drop / -forward.z);
                at.z = player->data.location.z + 5.0f;
                ctx.note("placed at", std::format("{:.0f} units along the camera", drop / -forward.z));
                state.placed = f4cf::game::placeInWorld(*pistol, at, 0.0f);
                const auto reference = state.placed.get();
                if (!reference) {
                    return Step::fail("the pistol wasn't placed");
                }
                state.formId = reference->GetFormID();
                state.placedAt = ctx.step();
                ctx.ownRef(state.formId);
                return Step::next();
            }
            const auto reference = state.placed.get();
            const bool picked = reference && caster->QActivatePickRef() == state.placed;
            if (!picked && ctx.step() < state.placedAt + 300) {
                return Step::next();
            }
            ctx.note("frames", std::to_string(ctx.step() - state.placedAt));
            if (reference) {
                ctx.destroyRef(state.formId, [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            return picked ? Step::pass("QActivatePickRef gives the pistol placed where the camera looks")
                          : Step::fail("the pistol placed where the camera's +Y meets the floor was never picked in 300 frames");
        }
#endif
    }

    REBENCH_PROBE("S19", "view-caster", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 2,
            .description = "ViewCaster: the singleton, the RTTI of its event source and sphere shape at their offsets, and QActivatePickRef, GetGrabObjectData and "
                           "GetViewCasterDataRef agree",
        },
        viewCasterLayout);

#ifndef ENABLE_FALLOUT_VR
    REBENCH_PROBE("S19", "view-caster-pick", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 330,
            .byName = true,
            .description = "ViewCaster::QActivatePickRef picks a pistol the probe places on the floor where the camera looks, turned 63 degrees down (flat). "
                           "Not passed yet: the caster never picked anything with the game in the background",
        },
        viewCasterPick);
#endif
}
