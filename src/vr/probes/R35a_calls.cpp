// Round 35 (R35a), VR only: FO4VR's own forms of functions called by the probe: the visibility query of one object, the view
// caster's long ray, and the button names of every kind of controller.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "RE/Bethesda/BSPrecomputedVisibility.h"
#include "RE/Bethesda/ControlMap.h"
#include "RE/Bethesda/InventoryUserUIUtils.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/UserEvents.h"
#include "RE/Bethesda/ViewCaster.h"
#include "RE/NetImmerse/NiCamera.h"

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"
#include "core/re/RayTarget.h"

namespace re_bench::probe::r35a_calls
{
    namespace
    {
        namespace Visibility = RE::BSPrecomputedVisibility;
        using ObjectList = Visibility::DynamicObjectQuery::ObjectList;

        /**
         * How far an object is ahead of the camera, along its look; negative behind it.
         */
        float ahead(const RE::NiCamera& a_camera, const RE::NiAVObject& a_object)
        {
            const auto& look = a_camera.world.rotate.entry[0];
            const auto way = a_object.worldBound.center - a_camera.world.translate;
            return look[0] * way.x + look[1] * way.y + look[2] * way.z;
        }

        bool isWithin(const RE::NiAVObject* a_object, const RE::NiAVObject& a_root)
        {
            for (const auto* at = a_object; at; at = at->parent) {
                if (at == &a_root) {
                    return true;
                }
            }
            return false;
        }

        /**
         * The objects of the player's cell, each asked for alone: what is behind the camera isn't seen, some of what is ahead is, and
         * the list gets shapes of the object that was asked for.
         */
        Step visibleObjects(Context& ctx)
        {
            const auto* data = Visibility::MultiCellVisibilityData::GetSingleton();
            auto* camera = RE::Main::WorldRootCamera();
            if (!data || !data->occlusionBuffer || !camera) {
                return Step::skip("no precomputed visibility, or no camera");
            }

            struct Counts
            {
                std::uint32_t seen = 0;
                std::uint32_t hidden = 0;
            };

            Counts front;
            Counts behind;
            Counts shapeFront;
            Counts shapeBehind;
            std::string wrong;
            const auto test = [&](RE::NiAVObject& a_root) {
                const float at = ahead(*camera, a_root);
                const float radius = a_root.worldBound.fRadius;
                const bool isAhead = at > radius + 30.0F;
                if ((!isAhead && at > -radius - 100.0F) || radius <= 1.0F) {
                    return;
                }
                ObjectList list;
                Visibility::DynamicObjectQuery query{};
                query.occlusionBuffer = data->occlusionBuffer;
                query.visibleObjects = &list;
                query.camera = camera;
                const bool seen = Visibility::TestDynamicObjectVR(&a_root, &query);
                auto& counts = isAhead ? front : behind;
                ++(seen ? counts.seen : counts.hidden);
                if (!seen && !list.empty()) {
                    wrong = "an object that isn't seen is in the list";
                }
                for (const auto& record : list) {
                    if (!isWithin(record.obj, a_root)) {
                        wrong = "the list has a shape of another object";
                    }
                }

                // the same object as one shape: TestFadeNodeGeometry with the functor FO4VR's TestDynamicObjectVR makes
                ObjectList shapes;
                query.visibleObjects = &shapes;
                bool any = false;
                struct
                {
                    Visibility::DynamicObjectQuery* query;
                    bool* any;
                } functor{ &query, &any };
                Visibility::VisibilityRenderData shape{};
                shape.center = a_root.worldBound.center;
                shape.radius = radius;
                shape.record.obj = &a_root;
                if (!Visibility::TestFadeNodeGeometry(&functor, shape) || !any) {
                    wrong = "TestFadeNodeGeometry doesn't answer true and set the bool";
                }
                auto& ofShape = isAhead ? shapeFront : shapeBehind;
                ++(shapes.empty() ? ofShape.hidden : ofShape.seen);
                if (!shapes.empty() && (*shapes.begin()).obj != &a_root) {
                    wrong = "TestFadeNodeGeometry's list has another object than the shape's";
                }

                if (auto* fadeNode = a_root.IsFadeNode()) {
                    ObjectList all;
                    query.visibleObjects = &all;
                    Visibility::TestFadeNodeGeometries(fadeNode, &functor);
                    for (const auto& record : all) {
                        if (!isWithin(record.obj, a_root)) {
                            wrong = "TestFadeNodeGeometries' list has a shape of another node";
                        }
                    }
                }
            };
            std::uint32_t tested = 0;
            re::findInPlayerCell([&](RE::TESObjectREFR& a_reference) {
                if (auto* root = a_reference.Get3D(); root && !a_reference.IsPlayerRef()) {
                    test(*root);
                    ++tested;
                }
                return tested >= 400;
            });
            const auto text = [](const Counts& a_ahead, const Counts& a_behind) {
                return std::format("{} calls: ahead {} seen and {} not, behind {} seen and {} not",
                    a_ahead.seen + a_ahead.hidden + a_behind.seen + a_behind.hidden,
                    a_ahead.seen,
                    a_ahead.hidden,
                    a_behind.seen,
                    a_behind.hidden);
            };
            ctx.note("BSPrecomputedVisibility::TestDynamicObjectVR", text(front, behind));
            ctx.note("BSPrecomputedVisibility::TestFadeNodeGeometry", text(shapeFront, shapeBehind));
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            if (front.seen == 0 || behind.hidden == 0) {
                return Step::skip(behind.hidden == 0 ? "every box counts as visible: no query has filled the occlusion buffer here" : "nothing ahead of the camera is seen");
            }
            return behind.seen == 0 && shapeBehind.seen == 0 ? Step::pass("what is behind the camera isn't seen, and what is ahead is where nothing covers it")
                                                             : Step::fail("something behind the camera counts as seen");
        }

        REBENCH_PROBE("R35a", "visible-objects", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "exterior" },
                .frameBudget = 10,
                .description = "TestDynamicObjectVR, TestFadeNodeGeometry and TestFadeNodeGeometries with a query of the probe's own see some of the cell's objects ahead of the "
                               "camera, none behind it, and give the shapes of the object asked for" },
            visibleObjects);

        struct Pick
        {
            RE::ObjectRefHandle placed;
            std::uint32_t formId = 0;
            float length = 0.0F;
            RE::NiPoint3 middle;
        };

        /**
         * What the caster keeps of a ray straight down on the container from a_height above its middle.
         */
        RE::ViewCasterData castDown(const Pick& a_pick, const float a_height, const bool a_extended)
        {
            // the player's own group when he has no controller (UpdatePickRef's caller, VR 0xF212C0)
            constexpr std::uint32_t PLAYER_GROUP = 6;
            auto* caster = RE::ViewCaster::GetSingleton();
            auto* world = RE::PlayerCharacter::GetSingleton()->GetParentCell()->GetbhkWorld();
            caster->UpdatePickRefVR(world, a_pick.middle + RE::NiPoint3{ 0.0F, 0.0F, a_height }, { 0.0F, 0.0F, -1.0F }, PLAYER_GROUP, a_extended);
            RE::ViewCasterData data{};
            caster->GetViewCasterData(data);
            return data;
        }

        /**
         * Whether a ray met the container, whatever the caster made of it: one of the objects it kept is the container's, or the reference
         * for the magnetism is.
         */
        bool meets(const Pick& a_pick, const RE::ViewCasterData& a_data)
        {
            const auto reference = a_pick.placed.get();
            const auto isIts = [&](RE::NiAVObject* a_object) {
                return a_object && RE::TESObjectREFR::FindReferenceFor3D(a_object) == reference.get();
            };
            return a_data.magnetismRef == a_pick.placed || isIts(a_data.pickObject) || isIts(a_data.shapeCastObject);
        }

        /**
         * A container in the air, looked at from above: near, then from three times as far as the ray reaches, without and with
         * a_extended. The long ray meets it, but nothing further away than fActivatePickLength is picked for activation (VR 0x9D29B8)
         * unless the player commands an actor. The game's next update puts the caster's own pick back.
         */
        Step longRay(Context& ctx)
        {
            auto& state = ctx.state<Pick>();
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player->GetParentCell();
            const auto finish = [&](Step a_outcome) {
                if (const auto reference = state.placed ? state.placed.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(state.formId, [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                return a_outcome;
            };
            if (ctx.step() == 0) {
                const auto* setting = RE::GetINISetting("fActivatePickLength:Interface");
                if (!setting || !cell || !cell->GetbhkWorld() || !RE::ViewCaster::GetSingleton()) {
                    return Step::fail("no setting, no physics world, or no view caster");
                }
                // the caster takes the greater of the setting and the player's own, player+1144 (0x9D15F4)
                const float own = *reinterpret_cast<const float*>(reinterpret_cast<const std::byte*>(player) + 0x1144);
                state.length = (std::max)(setting->GetFloat(), own);
                state.placed =
                    re::placeContainerAt(player->data.location + RE::NiPoint3{ std::sin(player->data.angle.z) * 200.0F, std::cos(player->data.angle.z) * 200.0F, 300.0F });
                const auto reference = state.placed ? state.placed.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::skip("the cell has no container to copy");
                }
                state.formId = reference->GetFormID();
                ctx.ownRef(state.formId);
                return Step::next();
            }
            const auto reference = state.placed.get();
            const auto* root = reference ? reference->Get3D() : nullptr;
            if (!root) {
                return ctx.frame() < 200 ? Step::next() : finish(Step::fail("the container has no 3D after 200 frames"));
            }
            state.middle = root->worldBound.center;
            const float radius = root->worldBound.fRadius;
            if (castDown(state, radius + state.length * 0.3F, false).activatePickRef != state.placed) {
                return ctx.frame() < 300 ? Step::next() : finish(Step::fail("the caster doesn't pick the container right below it"));
            }
            const float height = radius + state.length * 3.0F;
            const auto near = castDown(state, height, false);
            const auto far = castDown(state, height, true);
            ctx.note("ViewCaster::UpdatePickRefVR",
                std::format("3 calls: a ray of {:.0f} from {:.0f} above {} the container without a_extended and {} it with it; picked {:08X} and {:08X} of {:08X}",
                    state.length,
                    height,
                    meets(state, near) ? "meets" : "misses",
                    meets(state, far) ? "meets" : "misses",
                    near.activatePickRef.native_handle(),
                    far.activatePickRef.native_handle(),
                    state.placed.native_handle()));
            if (meets(state, near) || near.activatePickRef || far.activatePickRef) {
                return finish(Step::fail("the plain ray reaches three times its length, or something that far is picked"));
            }
            return finish(meets(state, far) ? Step::pass("only the extended ray meets the container") : Step::fail("the extended ray doesn't meet the container"));
        }

        REBENCH_PROBE("R35a", "long-ray", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "exterior" },
                .frameBudget = 400,
                .description = "the view caster picks a container of the probe's own right below it; from three times its reach a_extended alone meets it" },
            longRay);

        /**
         * The event's names for each device, beside the control map's own answer for that device.
         */
        Step buttonNames(Context& ctx)
        {
            // ControlMap::GetButtonNameFromUserEvent, not bound: the map, the event, the device, a context or -1, the name
            const auto nameOf = [](const RE::BSFixedString& a_event, const std::int32_t a_device, RE::BSFixedStringCS& a_name) {
                using func_t = bool (*)(RE::ControlMap*, const RE::BSFixedString&, std::int32_t, std::uint32_t, RE::BSFixedStringCS&);
                static REL::Relocation<func_t> func{ REL::RelocationID(1003839, 0) };
                return func(RE::ControlMap::GetSingleton(), a_event, a_device, 0xFFFFFFFF, a_name);
            };

            enum : std::int32_t
            {
                kKeyboard,
                kMouse,
                kGamepad,
                kVive,
                kOculus,
                kWindowsMR
            };

            std::uint32_t named = 0;
            std::string wrong;
            for (const char* name : { "Activate", "Jump", "Forward", "ReadyWeapon", "PrimaryAttack", "Pipboy", "Pause" }) {
                const RE::BSFixedString event(name);
                std::array<RE::BSFixedStringCS, 5> given;
                RE::UIUtils::GetAllButtonsForUserEventVR(event, given[0], given[1], given[2], given[3], given[4]);
                std::array<RE::BSFixedStringCS, 5> asked;
                if (!nameOf(event, kKeyboard, asked[0])) {
                    nameOf(event, kMouse, asked[0]);
                }
                nameOf(event, kGamepad, asked[1]);
                nameOf(event, kVive, asked[2]);
                nameOf(event, kOculus, asked[3]);
                nameOf(event, kWindowsMR, asked[4]);
                std::string line;
                for (std::size_t i = 0; i < given.size(); ++i) {
                    const std::string_view mine(given[i].c_str());
                    line += std::format("{}'{}'", i ? ", " : "", mine);
                    named += !mine.empty();
                    if (mine != std::string_view(asked[i].c_str())) {
                        wrong = std::format("{}'s name {} is '{}', the control map says '{}'", name, i, mine, asked[i].c_str());
                    }
                }
                ctx.note(name, line);
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return named >= 10 ? Step::pass(std::format("{} names, each as the control map has it for its device", named)) : Step::skip(std::format("only {} names", named));
        }

        REBENCH_PROBE("R35a", "button-names", Safety::Safe,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description =
                    "GetAllButtonsForUserEventVR gives the control map's names for the keyboard or mouse, the gamepad and the three kinds of wand, each in its own string" },
            buttonNames);
    }
}
