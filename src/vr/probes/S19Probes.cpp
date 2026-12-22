// Slice S19, the VR-only part: the wands' casters and controllers, the world-space interface, the VR handlers and
// camera state, the wand devices, the game's OpenVR handles and the VR settings. Each object is checked by its own
// RTTI and against a binding already tested (VRSettings, PlayerControls, PlayerCamera), the offsets VR mods read, or OpenVR itself.

#include "../../../external/FO4-CommonFramework/external/openvr/openvr.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/RayTarget.h"
#include "core/re/Rtti.h"

#include <Windows.h>
#include <cmath>

namespace re_bench::probe
{
    namespace
    {
        constexpr RE::TESFormID PISTOL_10MM = 0x4822;

        std::string classOf(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : std::string{};
        }

        // openvr_api.dll's own VR_GetGenericInterface, from the module the game loaded.
        void* genericInterface(const char* a_version)
        {
            using func_t = void* (*)(const char*, vr::EVRInitError*);
            const auto module = ::GetModuleHandleW(L"openvr_api.dll");
            const auto func = module ? reinterpret_cast<func_t>(::GetProcAddress(module, "VR_GetGenericInterface")) : nullptr;
            vr::EVRInitError error = vr::VRInitError_None;
            return func ? func(a_version, &error) : nullptr;
        }

        template <class T>
        bool isSingletonOf(Context& ctx, std::string_view a_name, std::vector<std::string>& a_wrong)
        {
            const auto object = T::GetSingleton();
            const auto name = classOf(object);
            if (!object && a_name.contains("Seated")) {
                // made only for seated play: noted, not counted
                ctx.note(std::string(a_name), "not made (standing play)");
                return false;
            }
            if (name != a_name) {
                a_wrong.push_back(std::format("{} is '{}'", a_name, name));
                return false;
            }
            return true;
        }

        Step wandCasters(Context& ctx)
        {
            auto* primary = RE::ViewCasterPrimaryWand::GetSingleton();
            auto* secondary = RE::ViewCasterSecondaryWand::GetSingleton();
            if (classOf(primary) != "ViewCasterPrimaryWand" || classOf(secondary) != "ViewCasterSecondaryWand") {
                return Step::fail(std::format("the casters are '{}' and '{}'", classOf(primary), classOf(secondary)));
            }
            // what the removed VRViewCaster read (tested by mods): the holder at VR 0x5AC72B0, vtable slot 2 at 0x9D5780, and
            // the pick record at +0x90 while the byte at +0xD0 is set
            const auto holder = *reinterpret_cast<void* const*>(REL::Offset(0x5AC72B0).address());
            const auto slot2 = reinterpret_cast<const std::uintptr_t* const*>(primary)[0][2];
            if (holder != primary || slot2 != REL::Offset(0x9D5780).address()) {
                return Step::fail("the primary caster isn't the holder's object with slot 2 at 0x9D5780");
            }
            const auto self = reinterpret_cast<const std::byte*>(primary);
            const auto pick = primary->QActivatePickRef();
            const auto record = *reinterpret_cast<const std::uint8_t*>(self + 0xD0) ? *reinterpret_cast<const RE::ObjectRefHandle*>(self + 0x90) : RE::ObjectRefHandle{};
            ctx.note("primary pick", std::format("{:08X}, the record {:08X}", pick.native_handle(), record.native_handle()));
            if (pick != record) {
                return Step::fail("QActivatePickRef and the pick record at +0x90 differ");
            }
            for (RE::ViewCasterWandBase* wand : { static_cast<RE::ViewCasterWandBase*>(primary), static_cast<RE::ViewCasterWandBase*>(secondary) }) {
                const auto shape = classOf(wand->sphereShape.get());
                const auto own = classOf(reinterpret_cast<std::byte*>(wand) + 0x88);
                const auto base = classOf(wand->updateEventSource);
                ctx.note(classOf(wand), std::format("shape {}, source {}, base source {}, Unk_03 {}", shape, own, base, wand->Unk_03()));
                if (shape != "hknpSphereShape" || !own.contains("WandViewCasterUpdateEvent") || !base.contains("ViewCasterUpdateEvent") || base.contains("Wand")) {
                    return Step::fail(std::format("{}: shape '{}', sources '{}' and '{}'", classOf(wand), shape, own, base));
                }
                RE::ViewCasterBase::GrabObjectData grab{};
                wand->GetGrabObjectData(grab);
                if (grab.activatePickRef != wand->QActivatePickRef() || wand->GetViewCasterDataRef().activatePickRef != grab.activatePickRef) {
                    return Step::fail(std::format("{}: the three picks differ", classOf(wand)));
                }
            }
            return Step::pass("both wand casters by RTTI, their shapes and sources at their offsets, the primary's pick record as VR mods read it");
        }

        // Places a pistol on the floor where the primary wand node's +Y meets it and waits for the primary caster to pick
        // it. The wand must point down at the floor: pose it first (devbench input pose, the right hand pitched -50).
        // Places a container on the primary wand caster's own ray, 60 units out, and waits for the caster to pick it. VR
        // casts (0xF214F0, cast 0x9D37A0) from PrimaryWandNode's translate along row 1 of PrimaryWeaponOffsetNode's world
        // rotate (PrimaryWandNode's while a melee weapon is drawn, 0xEF98F0), as far as fPrimaryWandMaxGrabDistance:VRWand
        // x fPickDistanceMultiplierForCompanion:VRWand (96 x 30) outside command mode, and not while the hand grabs.
        Step wandPick(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle placed;
                std::uint32_t formId = 0;
            };

            auto& state = ctx.state<State>();
            auto* caster = RE::ViewCasterPrimaryWand::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                const auto nodes = player ? player->GetVRNodes() : nullptr;
                if (!caster || !nodes || !nodes->primaryWandNode) {
                    return Step::fail("no caster or wand node");
                }
                const auto* aim = nodes->primaryWeaponOffsetNode ? nodes->primaryWeaponOffsetNode : nodes->primaryWandNode;
                const auto& rotate = aim->world.rotate;
                const RE::NiPoint3 along{ rotate.entry[1][0], rotate.entry[1][1], rotate.entry[1][2] };
                const auto& from = nodes->primaryWandNode->world.translate;
                ctx.note("ray",
                    std::format("from {:.0f} {:.0f} {:.0f} along {:.2f} {:.2f} {:.2f} ({})",
                        from.x,
                        from.y,
                        from.z,
                        along.x,
                        along.y,
                        along.z,
                        nodes->primaryWeaponOffsetNode ? "PrimaryWeaponOffsetNode" : "PrimaryWandNode"));
                state.placed = re::placeContainerAt(from + along * 60.0f);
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
            if (!picked) {
                // what else 0xF214F0 tests before the primary wand's cast
                const auto base = REL::Module::get().base();
                const auto* bytes = reinterpret_cast<const std::uint8_t*>(player);
                ctx.note("gates",
                    std::format("player+8A4 {:.2f} (casts at 0 or less), primary grabs {} (+9E8), global 5BBEAB0 {:X} (casts when set), weapon state {}",
                        *reinterpret_cast<const float*>(bytes + 0x8A4),
                        *reinterpret_cast<const std::uint32_t*>(bytes + 0x9E8),
                        *reinterpret_cast<const std::uintptr_t*>(base + 0x5BBEAB0),
                        std::to_underlying(player->GetWeaponState())));
                ctx.note("pick", std::format("{:08X}", caster->QActivatePickRef().native_handle()));
            }
            if (reference) {
                ctx.destroyRef(state.formId, [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            return picked ? Step::pass("the primary wand's caster picks the container placed on its ray")
                          : Step::fail("the container placed on the primary wand caster's ray was never picked in 300 frames");
        }

        Step wandControllers(Context& ctx)
        {
            auto* primary = RE::VRPrimaryWandController::GetSingleton();
            auto* secondary = RE::VRSecondaryWandController::GetSingleton();
            if (classOf(primary) != "VRPrimaryWandController" || classOf(secondary) != "VRSecondaryWandController") {
                return Step::fail(std::format("the controllers are '{}' and '{}'", classOf(primary), classOf(secondary)));
            }
            for (RE::VRWandController* controller : { static_cast<RE::VRWandController*>(primary), static_cast<RE::VRWandController*>(secondary) }) {
                const auto processor = classOf(&controller->touchpadActionProcessor);
                ctx.note(classOf(controller), std::format("processor {}, unk358 {}, unk08 {}", processor, controller->unk358, controller->unk08));
                if (processor != "VRTouchpadActionProcessor") {
                    return Step::fail(std::format("touchpadActionProcessor holds a '{}'", processor));
                }
            }
            // the constructors give the two wands the two hands of bLeftHandedMode:VR
            ctx.note("left-handed", RE::VRSettings::IsLeftHandedMode() ? "yes" : "no");
            if (primary->unk358 > 1 || secondary->unk358 > 1 || primary->unk358 == secondary->unk358 || primary->unk08 == secondary->unk08) {
                return Step::fail("the two controllers have the same hand");
            }
            if (classOf(RE::VRWandSettingsManager::GetSingleton()) != "VRWandSettingsManager") {
                return Step::fail(std::format("VRWandSettingsManager's singleton is '{}'", classOf(RE::VRWandSettingsManager::GetSingleton())));
            }
            return Step::pass("both controllers and the settings manager by RTTI, the touchpad processor at its offset, one hand each");
        }

        Step worldSpaceUI(Context& ctx)
        {
            std::vector<std::string> wrong;
            int models = 0;
            const auto check = [&]<class T>(std::string_view a_name) {
                models += isSingletonOf<T>(ctx, a_name, wrong);
            };
#define S19_MODEL(T) check.template operator()<RE::T>(#T)
            S19_MODEL(WSBookMenuModel);
            S19_MODEL(WSButtonBarModel);
            S19_MODEL(WSCompassModel);
            S19_MODEL(WSContainerModel);
            S19_MODEL(WSCrosshairsModel);
            S19_MODEL(WSDialogueInputModel);
            S19_MODEL(WSEnemyHealthModel);
            S19_MODEL(WSExamineMenuModel);
            S19_MODEL(WSFavoritesModel);
            S19_MODEL(WSHMDHUDInfoModel);
            S19_MODEL(WSHMDHUDStatusModel);
            S19_MODEL(WSHMDHUDStatusSeatedModel);
            S19_MODEL(WSInteractRolloverPrimaryModel);
            S19_MODEL(WSInteractRolloverSeatedModel);
            S19_MODEL(WSInteractRolloverSecondaryModel);
            S19_MODEL(WSLevelUpMenuModel);
            S19_MODEL(WSLoadingMenuModel);
            S19_MODEL(WSLockpickingModel);
            S19_MODEL(WSLooksModel);
            S19_MODEL(WSLootModel);
            S19_MODEL(WSMainMenuModel);
            S19_MODEL(WSMessageBoxModel);
            S19_MODEL(WSMoviePlayerModel);
            S19_MODEL(WSMultiActivateMenuModel);
            S19_MODEL(WSPauseMenuModel);
            S19_MODEL(WSPrimaryTouchpadInputModel);
            S19_MODEL(WSPrimaryWandHUDModel);
            S19_MODEL(WSSPECIALModel);
            S19_MODEL(WSScopeModel);
            S19_MODEL(WSSecondaryTouchpadInputModel);
            S19_MODEL(WSSleepWaitModel);
            S19_MODEL(WSVATSModel);
            S19_MODEL(WSWorkbenchModel);
            S19_MODEL(WSWorkshopModel);
            S19_MODEL(WSWorkshopPrimaryModel);
            S19_MODEL(WSWorkshop_CaravanModel);
#undef S19_MODEL
            ctx.note("models", std::format("{} of 36 by RTTI", models));

            // every menu is registered under MENU_NAME; one that is open is its class, with its model's renderer name
            auto* ui = RE::UI::GetSingleton();
            int registered = 0;
            int open = 0;
            const auto menu = [&]<class T>(const RE::BSFixedString& a_model) {
                const RE::BSFixedString name{ T::MENU_NAME };
                registered += ui->menuMap.contains(name);
                if (!ui->menuMap.contains(name)) {
                    wrong.push_back(std::format("{} isn't registered", T::MENU_NAME));
                }
                const auto instance = ui->GetMenu(name);
                if (instance) {
                    ++open;
                    if (classOf(instance.get()) != T::MENU_NAME) {
                        wrong.push_back(std::format("the open {} is '{}'", T::MENU_NAME, classOf(instance.get())));
                    } else if (!a_model.empty() && instance->customRendererName != a_model) {
                        wrong.push_back(std::format("{} renders on '{}', its model names '{}'", T::MENU_NAME, instance->customRendererName.c_str(), a_model.c_str()));
                    }
                }
            };
            const auto rendererOf = [](auto* a_model) {
                return a_model ? a_model->customRendererName : RE::BSFixedString{};
            };
            menu.template operator()<RE::WSCompass>(rendererOf(RE::WSCompassModel::GetSingleton()));
            menu.template operator()<RE::WSCrosshairs>(rendererOf(RE::WSCrosshairsModel::GetSingleton()));
            menu.template operator()<RE::WSEnemyHealth>(rendererOf(RE::WSEnemyHealthModel::GetSingleton()));
            menu.template operator()<RE::WSInteractRolloverPrimary>(rendererOf(RE::WSInteractRolloverPrimaryModel::GetSingleton()));
            menu.template operator()<RE::WSInteractRolloverSecondary>(rendererOf(RE::WSInteractRolloverSecondaryModel::GetSingleton()));
            menu.template operator()<RE::WSInteractRolloverSeated>(rendererOf(RE::WSInteractRolloverSeatedModel::GetSingleton()));
            menu.template operator()<RE::WSLootMenu>(rendererOf(RE::WSLootModel::GetSingleton()));
            menu.template operator()<RE::WSPowerArmorOverlay>({});
            menu.template operator()<RE::WSPrimaryTouchpadInput>({});
            menu.template operator()<RE::WSScope>(rendererOf(RE::WSScopeModel::GetSingleton()));
            menu.template operator()<RE::WSSecondaryTouchpadInput>({});
            menu.template operator()<RE::WSWorkshopPrimary>(rendererOf(RE::WSWorkshopPrimaryModel::GetSingleton()));
            menu.template operator()<RE::WSHMDHUDInfo>(rendererOf(RE::WSHMDHUDInfoModel::GetSingleton()));
            menu.template operator()<RE::WSHMDHUDStatus>(rendererOf(RE::WSHMDHUDStatusModel::GetSingleton()));
            menu.template operator()<RE::WSHMDHUDStatusSeated>(rendererOf(RE::WSHMDHUDStatusSeatedModel::GetSingleton()));
            menu.template operator()<RE::WSPrimaryWandHUD>(rendererOf(RE::WSPrimaryWandHUDModel::GetSingleton()));
            ctx.note("menus", std::format("{} of 16 registered, {} open", registered, open));
            if (!wrong.empty()) {
                return Step::fail(wrong.front() + std::format(" ({} findings)", wrong.size()));
            }
            return Step::pass(
                std::format("{} models by RTTI (the seated ones only in seated play), the 16 menus registered, the open ones their class on their model's renderer", models));
        }

        Step handlersAndCamera(Context& ctx)
        {
            auto* controls = RE::PlayerControls::GetSingleton();
            const auto teleport = classOf(controls->teleportHandler);
            const auto light = classOf(controls->pipboyLightHandler);
            const auto swim = classOf(controls->vrSwimHandler);
            ctx.note("handlers", std::format("{}, {}, {}", teleport, light, swim));
            if (teleport != "TeleportHandler" || light != "PipboyLightHandler" || swim != "VrSwimHandler") {
                return Step::fail("a VR handler isn't its class");
            }
            auto* camera = RE::PlayerCamera::GetSingleton();
            const auto state = camera->GetState<RE::VrCameraState>();
            if (classOf(state.get()) != "VrCameraState") {
                return Step::fail(std::format("cameraStates[kVR] is '{}'", classOf(state.get())));
            }
            if (state->camera != camera || state->id != RE::CameraStates::kVR) {
                return Step::fail("the VR state's camera or id is wrong");
            }
            return Step::pass("the three VR handlers and the VR camera state by RTTI, the state pointing back at the camera");
        }

        Step wandDevices(Context& ctx)
        {
            auto* manager = RE::BSInputDeviceManager::GetSingleton();
            int found = 0;
            for (const auto which : { RE::BSInputDeviceManager::BS_DEVICES::kLeftWand, RE::BSInputDeviceManager::BS_DEVICES::kRightWand }) {
                auto* device = static_cast<RE::BSPCVIVEControllerDevice*>(manager->devices[std::to_underlying(which)]);
                if (!device) {
                    continue;
                }
                const auto name = classOf(device);
                const auto type = device->deviceType.get();
                ctx.note(std::format("device {}", std::to_underlying(which)), std::format("{}, type {}, unk74 {}", name, std::to_underlying(type), device->unk74));
                if (name != "BSPCVIVEControllerDevice") {
                    return Step::fail(std::format("wand device {} is a '{}'", std::to_underlying(which), name));
                }
                if (type != RE::INPUT_DEVICE::kVive && type != RE::INPUT_DEVICE::kOculus && type != RE::INPUT_DEVICE::kWindowsMR) {
                    return Step::fail("a wand device's type isn't a tracking system");
                }
                ++found;
            }
            return found ? Step::pass(std::format("{} wand devices by RTTI, each typed by its tracking system", found)) : Step::fail("no wand device in BSInputDeviceManager");
        }

        Step openVR(Context& ctx)
        {
            auto* context = RE::VROpenVR::GetContext();
            void* system = RE::VROpenVR::GetVRSystem();
            // the versions the game links: openvr.h's own may be newer, and another version is another object
            void* fromApi = genericInterface("IVRSystem_019");
            ctx.note("IVRSystem", std::format("context {}, game {}, openvr_api {}", context ? context->vrSystem : nullptr, system, fromApi));
            if (!system || !fromApi || !context || context->vrSystem != system) {
                return Step::fail("the game's IVRSystem isn't its OpenVR context's, or openvr_api has none");
            }
            // a hook (devbench's synthetic input) can wrap the game's object: compare the answers, not the pointers.
            // GetRecommendedRenderTargetSize is IVRSystem's slot 0, GetTrackingSpace IVRCompositor's slot 1, in every version.
            std::uint32_t gameSize[2]{}, apiSize[2]{};
            static_cast<vr::IVRSystem*>(system)->GetRecommendedRenderTargetSize(&gameSize[0], &gameSize[1]);
            static_cast<vr::IVRSystem*>(fromApi)->GetRecommendedRenderTargetSize(&apiSize[0], &apiSize[1]);
            ctx.note("render target", std::format("game {}x{}, openvr_api {}x{}", gameSize[0], gameSize[1], apiSize[0], apiSize[1]));
            if (gameSize[0] == 0 || gameSize[0] != apiSize[0] || gameSize[1] != apiSize[1]) {
                return Step::fail("the game's IVRSystem answers another render target size than openvr_api's");
            }
            if (auto* compositor = static_cast<vr::IVRCompositor*>(context->vrCompositor)) {
                auto* apiCompositor = static_cast<vr::IVRCompositor*>(genericInterface("IVRCompositor_022"));
                if (!apiCompositor || compositor->GetTrackingSpace() != apiCompositor->GetTrackingSpace()) {
                    return Step::fail("the context's compositor answers another tracking space than openvr_api's");
                }
            }

            // the conversion against a hand-made one: rows of the result from OpenVR's columns, y and z swapped
            vr::HmdMatrix34_t matrix{};
            float value = 0.1f;
            for (auto& row : matrix.m) {
                for (auto& cell : row) {
                    cell = value;
                    value += 0.1f;
                }
            }
            RE::VROpenVR::TrackedDeviceTransform out{};
            RE::VROpenVR::HmdMatrixToNiTransform(out, &matrix);
            const auto& m = matrix.m;
            const float expected[3][3]{ { m[0][0], -m[2][0], m[1][0] }, { -m[0][2], m[2][2], -m[1][2] }, { m[0][1], -m[2][1], m[1][1] } };
            for (int r = 0; r < 3; ++r) {
                for (int c = 0; c < 3; ++c) {
                    if (std::abs(out.rotate.entry[r][c] - expected[r][c]) > 1e-5f) {
                        return Step::fail(std::format("rotation [{}][{}] is {}, by hand {}", r, c, out.rotate.entry[r][c], expected[r][c]));
                    }
                }
            }
            const float scale = out.translate.x / m[0][3];
            ctx.note("units per meter", std::to_string(scale));
            if (!(scale > 10.0f && scale < 200.0f) || std::abs(out.translate.y + scale * m[2][3]) > 1e-3f || std::abs(out.translate.z - scale * m[1][3]) > 1e-3f || !out.unk3C) {
                return Step::fail("the translation isn't OpenVR's in game units, y and z swapped");
            }

            // the hands by OpenVR's own controller roles
            auto* vrSystem = static_cast<vr::IVRSystem*>(fromApi);
            const auto left = vrSystem->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_LeftHand);
            const auto right = vrSystem->GetTrackedDeviceIndexForControllerRole(vr::TrackedControllerRole_RightHand);
            ctx.note("hands", std::format("left device {}, right device {}", left, right));
            if (RE::VROpenVR::GetHandForTrackedDevice(vr::k_unTrackedDeviceIndex_Hmd) != 3) {
                return Step::fail("the headset is taken for a hand");
            }
            if ((left != vr::k_unTrackedDeviceIndexInvalid && RE::VROpenVR::GetHandForTrackedDevice(left) != 0) ||
                (right != vr::k_unTrackedDeviceIndexInvalid && RE::VROpenVR::GetHandForTrackedDevice(right) != 1)) {
                return Step::fail("a hand's device isn't its hand");
            }

            // the headset's render pose the game stored this frame
            const auto& hmd = RE::VROpenVR::GetTrackedDeviceTransforms(true)[vr::k_unTrackedDeviceIndex_Hmd];
            ctx.note("headset", std::format("{} {} {}, written {}", hmd.translate.x, hmd.translate.y, hmd.translate.z, hmd.unk3C));
            if (!hmd.unk3C) {
                return Step::fail("the game stored no headset pose");
            }
            return Step::pass("IVRSystem alike three ways, HmdMatrixToNiTransform as by hand, the hands by OpenVR's roles, the headset's pose stored");
        }

        Step vrSettings(Context& ctx)
        {
            const std::pair<RE::Setting*, std::string_view> settings[]{
                { RE::VRSettings::RotationSpeedMin(), "fRotationSpeedMin:VR" },
                { RE::VRSettings::RotationSpeedMax(), "fRotationSpeedMax:VR" },
                { RE::VRSettings::PipboyScaleInnerAngle(), "fPipboyScaleInnerAngle:VRPipboy" },
                { RE::VRSettings::PipboyScaleOuterAngle(), "fPipboyScaleOuterAngle:VRPipboy" },
                { RE::VRSettings::HMDToPipboyScaleInnerAngle(), "fHMDToPipboyScaleInnerAngle:VRPipboy" },
                { RE::VRSettings::HMDToPipboyScaleOuterAngle(), "fHMDToPipboyScaleOuterAngle:VRPipboy" },
                { RE::VRSettings::HMDScopeOffsetX(), "fHMDScopeOffsetX:VRInput" },
                { RE::VRSettings::HMDScopeOffsetY(), "fHMDScopeOffsetY:VRInput" },
                { RE::VRSettings::HMDScopeOffsetZ(), "fHMDScopeOffsetZ:VRInput" },
                { RE::VRSettings::HmdToWeaponAngleEnterScopeConeDegrees(), "fHmdToWeaponAngleEnterScopeConeDegrees:VRInput" },
                { RE::VRSettings::HmdToWeaponAngleExitScopeConeDegrees(), "fHmdToWeaponAngleExitScopeConeDegrees:VRInput" },
                { RE::VRSettings::WeaponAngleEnterScopeConeDegrees(), "fWeaponAngleEnterScopeConeDegrees:VRInput" },
                { RE::VRSettings::WeaponAngleExitScopeConeDegrees(), "fWeaponAngleExitScopeConeDegrees:VRInput" },
                { RE::VRSettings::WeaponDistEnterScope(), "fWeaponDistEnterScope:VRInput" },
                { RE::VRSettings::BookModelY(), "fBookModelY:VRUI" },
                { RE::VRSettings::BookModelPitch(), "fBookModelPitch:VRUI" },
            };
            for (const auto& [setting, name] : settings) {
                if (!setting || setting->GetKey() != name) {
                    return Step::fail(std::format("{} reads '{}'", name, setting ? setting->GetKey() : "nothing"));
                }
                // the collection's own lookup by name finds the same object
                if (RE::GetINISetting(name) != setting) {
                    return Step::fail(std::format("GetINISetting(\"{}\") is another object", name));
                }
            }
            ctx.note("settings", std::to_string(std::size(settings)));
            return Step::pass("each setting by its name, the same object the collection's lookup finds");
        }
    }

    REBENCH_PROBE("S19", "wand-casters", Safety::Safe,
        { .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 2,
            .description =
                "ViewCasterPrimaryWand and ViewCasterSecondaryWand: RTTI, shape and sources at their offsets, picks alike, the primary's pick record as VR mods read it" },
        wandCasters);

    REBENCH_PROBE("S19", "wand-pick", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 310,
            .byName = true,
            .description = "The primary wand's caster picks a container the probe places on the caster's own ray (the aim node's row 1), 60 units out" },
        wandPick);

    REBENCH_PROBE("S19", "wand-controllers", Safety::Safe,
        { .kind = Kind::Layout,
            .frameBudget = 2,
            .description = "VRPrimaryWandController, VRSecondaryWandController, VRWandSettingsManager: RTTI, the touchpad processor at its offset, one hand each" },
        wandControllers);

    REBENCH_PROBE("S19", "world-space-ui", Safety::Safe,
        { .kind = Kind::Layout,
            .frameBudget = 2,
            .description = "The 36 WS*Model singletons by RTTI; the 16 WS menus registered, the open ones their class with their model's renderer name" },
        worldSpaceUI);

    REBENCH_PROBE("S19", "vr-handlers-camera", Safety::Safe,
        { .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 2,
            .description = "TeleportHandler, PipboyLightHandler, VrSwimHandler and VrCameraState by RTTI; the state's camera and id" },
        handlersAndCamera);

    REBENCH_PROBE("S19", "wand-devices", Safety::Safe,
        { .kind = Kind::Layout, .frameBudget = 2, .description = "BSPCVIVEControllerDevice: the wand devices by RTTI and their tracking-system type" }, wandDevices);

    REBENCH_PROBE("S19", "openvr", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 2,
            .description = "VROpenVR: the IVRSystem alike in the game, its context and openvr_api; HmdMatrixToNiTransform by hand; the hands by OpenVR's roles" },
        openVR);

    REBENCH_PROBE("S19", "vr-settings", Safety::Safe,
        { .kind = Kind::Read, .frameBudget = 2, .description = "The new VRSettings accessors: each Setting's name, and the same object GetINISetting finds" }, vrSettings);
}
