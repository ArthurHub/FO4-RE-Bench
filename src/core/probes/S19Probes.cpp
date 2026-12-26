// Slice S19, the part both games share: the look caster (ViewCaster). Its members are checked by the RTTI of what sits
// where the layout puts it; its functions against each other and against a reference the probe places in its ray.
// The VR-only part of the slice is in src/vr/probes/S19Probes.cpp.

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/RayTarget.h"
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
        // Places a container on the look caster's own ray, half its reach out but at most 100 units, and waits for the
        // caster to pick it. The AutoAim_PickRef job (OG 787300 -> 37890 -> cast 795749) casts from the world camera's
        // translate along row 0 of its world rotate, as far as fActivatePickLength:Interface (180 by default), and only in
        // the first person, third person and mount camera states. Flat only: on VR the wands pick.
        Step viewCasterPick(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle placed;
                std::uint32_t formId = 0;
            };

            auto& state = ctx.state<State>();
            auto* caster = RE::ViewCaster::GetSingleton();
            if (ctx.step() == 0) {
                auto* camera = RE::Main::WorldRootCamera();
                if (!caster || !camera) {
                    return Step::fail("no caster or world camera");
                }
                const auto& world = camera->world;
                const RE::NiPoint3 along{ world.rotate.entry[0][0], world.rotate.entry[0][1], world.rotate.entry[0][2] };
                const auto* setting = RE::GetINISetting("fActivatePickLength:Interface");
                const float reach = setting ? setting->GetFloat() : 180.0f;
                const float distance = std::min(100.0f, reach / 2.0f);
                ctx.note("ray",
                    std::format("from {:.0f} {:.0f} {:.0f} along {:.2f} {:.2f} {:.2f}; the target {:.0f} of {:.0f} units out",
                        world.translate.x,
                        world.translate.y,
                        world.translate.z,
                        along.x,
                        along.y,
                        along.z,
                        distance,
                        reach));
                state.placed = re::placeContainerAt(world.translate + along * distance);
                const auto reference = state.placed.get();
                if (!reference) {
                    return Step::fail("no container was placed (the cell has none to copy)");
                }
                state.formId = reference->GetFormID();
                ctx.ownRef(state.formId);
                return Step::next();
            }
            const auto reference = state.placed.get();
            const bool picked = reference && caster->QActivatePickRef() == state.placed;
            if (!picked && ctx.step() < 300) {
                return Step::next();
            }
            ctx.note("frames", std::to_string(ctx.step()));
            bool isPart = true;
            if (picked) {
                // the 3D the pick hit is a part of the reference it gives
                const auto& data = caster->GetViewCasterDataRef();
                const RE::NiAVObject* part = data.pickObject;
                while (part && part != reference->Get3D()) {
                    part = part->parent;
                }
                isPart = !data.pickObject || part;
                ctx.note("ViewCasterData::pickObject", data.pickObject ? std::format("a {}, a part of the pick {}", classOf(data.pickObject), part != nullptr) : "none");
            }
            if (!picked) {
                const auto* camera = RE::PlayerCamera::GetSingleton();
                ctx.note("pick", std::format("{:08X}", caster->QActivatePickRef().native_handle()));
                ctx.note("camera state", camera && camera->currentState ? classOf(camera->currentState.get()) : "none");
            }
            if (reference) {
                ctx.destroyRef(state.formId, [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            if (!isPart) {
                return Step::fail("the caster's pickObject is no part of the reference it picked");
            }
            return picked ? Step::pass("QActivatePickRef gives the container placed on the look caster's ray")
                          : Step::fail("the container placed on the look caster's ray was never picked in 300 frames");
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
            .description = "ViewCaster::QActivatePickRef picks a container the probe places on the look caster's own ray (the world camera's row 0), 100 units out "
                           "(flat)",
        },
        viewCasterPick);
#endif
}
