// Round 31 (R31): the round's globals, each read once in a world. A value is judged by its type (a pointer's object by its RTTI), and
// by what the engine is known to keep there.

#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "RE/Bethesda/Archive2.h"
#include "RE/Bethesda/BGSDefaultObjectManager.h"
#include "RE/Bethesda/BGSFootIkRaycastInterfaceDB.h"
#include "RE/Bethesda/BSAudio.h"
#include "RE/Bethesda/BSFaceGenManager.h"
#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSInputEventReceiver.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSMTAManager.h"
#include "RE/Bethesda/BSPreCulledObjects.h"
#include "RE/Bethesda/BSShader.h"
#include "RE/Bethesda/BSShaderAccumulator.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BSTextureStreamer.h"
#include "RE/Bethesda/BSThread.h"
#include "RE/Bethesda/DrawWorld.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/ImageSpaceEffect.h"
#include "RE/Bethesda/Interface3D.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/MoviePlayer.h"
#include "RE/Bethesda/Precipitation.h"
#include "RE/Bethesda/ScreenSplatter.h"
#include "RE/Bethesda/Sky.h"
#include "RE/Bethesda/TESAudio.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/VATS.h"
#include "RE/Bethesda/VRWorldSpaceUI.h"
#include "RE/Bethesda/Workshop.h"
#include "RE/Bethesda/bhkCharacterController.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DrawFunctions.h"
#include "core/probes/R31_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r31_globals
{
    namespace
    {
        using namespace d_common;

        /**
         * What a global held, and why that is wrong, or nothing. `judged` is whether the value could have been wrong: a null, a bare
         * number or an address of an undeclared type fits any global.
         */
        struct Read
        {
            std::string value;
            std::string wrong;
            bool judged = false;
        };

        struct Global
        {
            std::string_view name;
            // og, ng, ae, vr: whether the game's version has it
            std::array<bool, 4> there;
            Read (*read)();
        };

        /**
         * The class RTTI names for a type of FO4-CommonLib that has it declared.
         */
        template <class T>
        std::string classOf()
        {
            const REL::Relocation<std::uintptr_t> descriptor{ T::RTTI };
            return r31_common::detail::typeName(descriptor.address());
        }

        template <class T>
        Read readObject(const T* a_object)
        {
            if (!a_object) {
                return { "null", "" };
            }
            if constexpr (requires { T::RTTI; }) {
                const auto want = classOf<T>();
                const auto is = className(a_object);
                return { is, want.empty() || r31_common::isA(a_object, want) ? "" : std::format("a {}, not a {}", is, want), !want.empty() };
            } else {
                return { std::format("{:p}", static_cast<const void*>(a_object)), REL::guarded_read<std::uint8_t>(a_object) ? "" : "points at nothing" };
            }
        }

        template <class T>
        Read read(const T& a_value)
        {
            if constexpr (std::is_same_v<T, bool>) {
                const auto raw = *reinterpret_cast<const std::uint8_t*>(&a_value);
                return { std::to_string(raw), raw <= 1 ? "" : "no bool" };
            } else if constexpr (std::is_floating_point_v<T>) {
                return { std::to_string(a_value), std::isfinite(a_value) ? "" : "no number" };
            } else if constexpr (std::is_enum_v<T>) {
                return { std::to_string(static_cast<std::int64_t>(a_value)), "" };
            } else if constexpr (std::is_integral_v<T>) {
                return { std::to_string(a_value), "" };
            } else if constexpr (std::is_pointer_v<T>) {
                using Held = std::remove_cv_t<std::remove_pointer_t<T>>;
                if constexpr (std::is_function_v<Held>) {
                    const auto* code = reinterpret_cast<const void*>(a_value);
                    return { code ? moduleOf(code) : "null", !code || moduleOf(code) != "no module" ? "" : "no function", code != nullptr };
                } else if constexpr (std::is_class_v<Held> && requires { sizeof(Held); }) {
                    return readObject<Held>(a_value);
                } else {
                    return { std::format("{:p}", reinterpret_cast<const void*>(a_value)), !a_value || REL::guarded_read<std::uint8_t>(a_value) ? "" : "points at nothing" };
                }
            } else if constexpr (requires {
                                     a_value.get();
                                     a_value.reset();
                                 }) {
                return readObject(a_value.get());
            } else if constexpr (requires {
                                     a_value.size();
                                     a_value.capacity();
                                 }) {
                return { std::format("{} of {}", a_value.size(), a_value.capacity()), a_value.size() <= a_value.capacity() ? "" : "more entries than room", a_value.size() > 0 };
            } else if constexpr (requires { a_value.size(); }) {
                return { std::format("{} entries", a_value.size()), a_value.size() < 10000000 ? "" : "no container" };
            } else {
                return { std::format("{:p}", static_cast<const void*>(&a_value)), "" };
            }
        }

        template <class T>
        Read read(const T& a_value, const bool a_holds, const char* a_why)
        {
            auto result = read(a_value);
            result.judged = true;
            if (result.wrong.empty() && !a_holds) {
                result.wrong = a_why;
            }
            return result;
        }

        const std::vector<Global>& globals()
        {
            static const std::vector<Global> all{
                { "BSPreCulledObjects::GetDynamicObjects",
                    { true, true, true, false },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetDynamicObjects();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetDynamicShadowObjects",
                    { true, true, true, false },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetDynamicShadowObjects();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetDynamicRainObjects",
                    { true, true, true, false },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetDynamicRainObjects();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetDynamicObjectsVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetDynamicObjectsVR();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetDynamicShadowObjectsVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetDynamicShadowObjectsVR();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetDynamicRainObjectsVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetDynamicRainObjectsVR();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetVisibleShadowObjects",
                    { true, true, true, false },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetVisibleShadowObjects();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetVisibleShadowObjectsVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetVisibleShadowObjectsVR();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetVisibleRainObjects",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetVisibleRainObjects();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetIDLockVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetIDLockVR();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetTempDisabled",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetTempDisabled();
                        return read(v);
                    } },
                { "BSShaderManager::GetShaderPackageStream",
                    { true, true, true, true },
                    [] {
                        // the start-up leaves it pointing to a stream that is gone
                        return Read{ std::format("{:p}", static_cast<const void*>(RE::BSShaderManager::GetShaderPackageStream())), "" };
                    } },
                { "BSShaderManager::GetCamera",
                    { true, true, true, false },
                    [] {
                        const auto& v = RE::BSShaderManager::GetCamera();
                        return read(v);
                    } },
                { "DrawWorld::GetScreenSpaceReflectionsEnabled",
                    { true, true, true, false },
                    [] {
                        const auto& v = RE::DrawWorld::GetScreenSpaceReflectionsEnabled();
                        return read(v);
                    } },
                { "DrawWorld::GetVisCamera",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetVisCamera();
                        return read(v, v && r31_common::isA(v, "NiCamera"), "there is no camera");
                    } },
                { "DrawWorld::GetWorldCamera",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetWorldCamera();
                        return read(v, v == RE::Main::WorldRootCamera(), "it isn't Main::WorldRootCamera's");
                    } },
                { "DrawWorld::GetShadowSceneNode",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetShadowSceneNode();
                        return read(v);
                    } },
                { "DrawWorld::GetFirstPersonInWorld",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetFirstPersonInWorld();
                        return read(v);
                    } },
                { "DrawWorld::GetForceWorldFOV",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetForceWorldFOV();
                        return read(v);
                    } },
                { "DrawWorld::GetWorldFOV",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetWorldFOV();
                        return read(v, v > 5.0F && v < 175.0F, "it is no field of view");
                    } },
                { "DrawWorld::GetFirstPersonMinDepth",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetFirstPersonMinDepth();
                        return read(v, v >= 0.0F && v < 0.5F, "it is not near 0");
                    } },
                { "DrawWorld::GetFirstPersonMaxDepth",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetFirstPersonMaxDepth();
                        return read(v, v > 0.0F && v <= 1.0F, "it is no depth");
                    } },
                { "DrawWorld::GetWorldMinDepth",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetWorldMinDepth();
                        return read(v, v >= 0.0F && v < 0.5F, "it is not near 0");
                    } },
                { "DrawWorld::GetWorldMaxDepth",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetWorldMaxDepth();
                        return read(v, v > 0.99F && v <= 1.0F, "it is not 1");
                    } },
                { "DrawWorld::GetFirstPersonCullingGroup",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetFirstPersonCullingGroup();
                        return read(v);
                    } },
                { "DrawWorld::GetFirstPersonAccumulator",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetFirstPersonAccumulator();
                        return read(v);
                    } },
                { "DrawWorld::GetUIAccumulator",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetUIAccumulator();
                        return read(v);
                    } },
                { "DrawWorld::GetSkyRoot",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetSkyRoot();
                        return read(v,
                            RE::Sky::GetSingleton() && static_cast<RE::NiAVObject*>(v) == static_cast<RE::NiAVObject*>(RE::Sky::GetSingleton()->root.get()),
                            "it isn't the sky's root");
                    } },
                { "DrawWorld::GetWeatherRoot",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetWeatherRoot();
                        return read(v);
                    } },
                { "DrawWorld::GetFirstPersonCameraPosition",
                    { true, true, true, false },
                    [] {
                        const auto& v = RE::DrawWorld::GetFirstPersonCameraPosition();
                        return read(v);
                    } },
                { "DrawWorld::GetInterface3DRenderFunc",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetInterface3DRenderFunc();
                        return read(v, reinterpret_cast<const void*>(v) == drawFunction(DrawFunction::Interface3D), "it isn't what Main sets there");
                    } },
                { "DrawWorld::GetInterface3DPostRenderFunc",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetInterface3DPostRenderFunc();
                        return read(v, reinterpret_cast<const void*>(v) == drawFunction(DrawFunction::Interface3DPost), "it isn't what Main sets there");
                    } },
                { "DrawWorld::GetSunCascadeMaskVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetSunCascadeMaskVR();
                        return read(v);
                    } },
                { "BSGraphics::GetZPrePassDrawCount",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSGraphics::GetZPrePassDrawCount();
                        return read(v, v > 0, "nothing was drawn");
                    } },
                { "BSGraphics::GetFirstPersonZPrePassDrawCount",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSGraphics::GetFirstPersonZPrePassDrawCount();
                        return read(v);
                    } },
                { "BSGraphics::GetAlphaTestZPrePassDrawCount",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSGraphics::GetAlphaTestZPrePassDrawCount();
                        return read(v);
                    } },
                { "BSGraphics::GetFirstPersonAlphaTestZPrePassDrawCount",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSGraphics::GetFirstPersonAlphaTestZPrePassDrawCount();
                        return read(v);
                    } },
                { "BSGraphics::GetZPrePassDraws",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSGraphics::GetZPrePassDraws();
                        return read(v);
                    } },
                { "BSGraphics::GetFirstPersonZPrePassDraws",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSGraphics::GetFirstPersonZPrePassDraws();
                        return read(v);
                    } },
                { "BSGraphics::GetAlphaTestZPrePassDraws",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSGraphics::GetAlphaTestZPrePassDraws();
                        return read(v);
                    } },
                { "BSGraphics::GetFirstPersonAlphaTestZPrePassDraws",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSGraphics::GetFirstPersonAlphaTestZPrePassDraws();
                        return read(v);
                    } },
                { "BSGraphics::GetMergeInstancedZPrePassDrawCount",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSGraphics::GetMergeInstancedZPrePassDrawCount();
                        return read(v);
                    } },
                { "BSGraphics::GetMergeInstancedAlphaTestZPrePassDrawCount",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSGraphics::GetMergeInstancedAlphaTestZPrePassDrawCount();
                        return read(v);
                    } },
                { "VatsEffectControl::GetTargets",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::VatsEffectControl::GetTargets();
                        return read(v);
                    } },
                { "HelpMessageManager::GetSingleton",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::HelpMessageManager::GetSingleton();
                        return read(v);
                    } },
                { "HelpMessageManager::GetSingleton",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::HelpMessageManager::GetSingleton();
                        return read(v);
                    } },
                { "ImageSpaceEffectVatsTarget::GetOverrideColorActive",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::ImageSpaceEffectVatsTarget::GetOverrideColorActive();
                        return read(v);
                    } },
                { "ImageSpaceEffectVatsTarget::GetOverrideColor",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::ImageSpaceEffectVatsTarget::GetOverrideColor();
                        return read(v);
                    } },
                { "LockpickingMenu::GetUnlockTime",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::LockpickingMenu::GetUnlockTime();
                        return read(v);
                    } },
                { "LockpickingMenu::GetTarget",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::LockpickingMenu::GetTarget();
                        return read(v);
                    } },
                { "BookMenu::GetBook",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BookMenu::GetBook();
                        return read(v);
                    } },
                { "PipboyMenu::GetCurrentPage",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::PipboyMenu::GetCurrentPage();
                        return read(v, v < 5, "it is no page");
                    } },
                { "Console::GetPicked3D",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::Console::GetPicked3D();
                        return read(v);
                    } },
                { "DialogueCameraState::GetShotContext",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DialogueCameraState::GetShotContext();
                        return read(v);
                    } },
                { "DialogueCameraState::GetCurrentResponse",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DialogueCameraState::GetCurrentResponse();
                        return read(v);
                    } },
                { "DialogueCameraState::GetShortLineTime",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DialogueCameraState::GetShortLineTime();
                        return read(v);
                    } },
                { "DialogueCameraState::GetPlayerResponseDelay",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DialogueCameraState::GetPlayerResponseDelay();
                        return read(v);
                    } },
                { "PlayerCamera::GetShakeStrength",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::PlayerCamera::GetShakeStrength();
                        return read(v);
                    } },
                { "PlayerCamera::GetShakeTime",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::PlayerCamera::GetShakeTime();
                        return read(v);
                    } },
                { "BSDFPrePassShader::GetSingleton",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSDFPrePassShader::GetSingleton();
                        return read(v);
                    } },
                { "BSFaceCustomizationShader::GetTintTextureSize",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSFaceCustomizationShader::GetTintTextureSize();
                        return read(v, v[0] > 0 && v[0] <= 8192 && v[1] > 0 && v[1] <= 8192, "it is no size of a texture");
                    } },
                { "BSEffectShaderProperty::GetLocalLightEnable",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSEffectShaderProperty::GetLocalLightEnable();
                        return read(v);
                    } },
                { "BSShaderAccumulator::GetRegisterObjectFuncs",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSShaderAccumulator::GetRegisterObjectFuncs();
                        return read(v, moduleOf(reinterpret_cast<const void*>(v[0])) == "game", "its first entry isn't the game's code");
                    } },
                { "BSMTAManager::GetShaderAccumulator",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSMTAManager::GetShaderAccumulator();
                        return read(v);
                    } },
                { "BSMTAManager::GetProxyRegisterObjectTasks",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSMTAManager::GetProxyRegisterObjectTasks();
                        return read(v);
                    } },
                { "MoviePlayer::GetVertexShader",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::MoviePlayer::GetVertexShader();
                        return read(v);
                    } },
                { "MoviePlayer::GetPixelShader",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::MoviePlayer::GetPixelShader();
                        return read(v);
                    } },
                { "MoviePlayer::GetVertexShaderData",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::MoviePlayer::GetVertexShaderData();
                        return read(v, std::memcmp(v, "DXBC", 4) == 0, "it is no compiled shader");
                    } },
                { "MoviePlayer::GetPixelShaderData",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::MoviePlayer::GetPixelShaderData();
                        return read(v, std::memcmp(v, "DXBC", 4) == 0, "it is no compiled shader");
                    } },
                { "Workshop::GetPlacementSnapped",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::Workshop::GetPlacementSnapped();
                        return read(v);
                    } },
                { "Workshop::GetFreeMove",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::Workshop::GetFreeMove();
                        return read(v);
                    } },
                { "Workshop::GetNextPlacementStatus",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::Workshop::GetNextPlacementStatus();
                        return read(v);
                    } },
                { "Workshop::GetPlacementAngle",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::Workshop::GetPlacementAngle();
                        return read(v);
                    } },
                { "Workshop::GetPlacementDistance",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::Workshop::GetPlacementDistance();
                        return read(v);
                    } },
                { "TESAudio::GetMenuPauseCount",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::TESAudio::GetMenuPauseCount();
                        return read(v, v < 32, "it is no count");
                    } },
                { "TESAudio::GetLoadingMenuPauseCount",
                    { true, false, false, true },
                    [] {
                        const auto& v = RE::TESAudio::GetLoadingMenuPauseCount();
                        return read(v, v < 32, "it is no count");
                    } },
                { "TESAudio::GetRadioPauseCount",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::TESAudio::GetRadioPauseCount();
                        return read(v, v < 32, "it is no count");
                    } },
                { "TESAudio::GetMenuPauseFadeOutTime",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::TESAudio::GetMenuPauseFadeOutTime();
                        return read(v, v < 20000, "it is no time of a fade");
                    } },
                { "TESAudio::GetMenuPauseFadeInTime",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::TESAudio::GetMenuPauseFadeInTime();
                        return read(v, v < 20000, "it is no time of a fade");
                    } },
                { "TESAudio::GetRegionSoundBlockCount",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::TESAudio::GetRegionSoundBlockCount();
                        return read(v, v >= 0 && v < 100, "it is no count");
                    } },
                { "JobListManager::GetThreadCount",
                    { true, false, false, true },
                    [] {
                        const auto& v = RE::JobListManager::GetThreadCount();
                        return read(v, v == 6, "it is not 6");
                    } },
                { "Interface3D::Renderer::GetRenderersLock",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::Interface3D::Renderer::GetRenderersLock();
                        return read(v);
                    } },
                { "Interface3D::Renderer::GetRenderers",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::Interface3D::Renderer::GetRenderers();
                        return read(v, !v.empty(), "there is no renderer");
                    } },
                { "BSTextureStreamer::GetManager",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSTextureStreamer::GetManager();
                        return read(v);
                    } },
                { "BSResource::Archive2::GetManager",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSResource::Archive2::GetManager();
                        return read(v);
                    } },
                { "BGSFootIkRaycastInterfaceDB::GetSingleton",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BGSFootIkRaycastInterfaceDB::GetSingleton();
                        return read(v);
                    } },
                { "MagicItem::GetCurrentLoadEffect",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::MagicItem::GetCurrentLoadEffect();
                        return read(v);
                    } },
                { "BSFaceGenManager::GetFemaleDummyNPC",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSFaceGenManager::GetFemaleDummyNPC();
                        return read(v, v && v->IsFemale(), "it isn't a woman");
                    } },
                { "BSFaceGenManager::GetMaleDummyNPC",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::BSFaceGenManager::GetMaleDummyNPC();
                        return read(v, v && !v->IsFemale(), "it isn't a man");
                    } },
                { "bhkCharacterController::GetBumperMaterial",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::bhkCharacterController::GetBumperMaterial();
                        return read(v, v != 0, "it is empty");
                    } },
                { "DefaultObjects::GetPipboyClean",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::DefaultObjects::GetPipboyClean();
                        return read(v, v->formEditorID == "PipboyCleanObject_DO", "it has another name");
                    } },
                { "DefaultObjects::GetVATSLongBurst",
                    { true, true, true, true },
                    [] {
                        const auto v = RE::DefaultObjects::GetVATSLongBurst();
                        return read(v, v->formEditorID == "VATSLongBurstKeyword", "it has another name");
                    } },
                { "ScreenSplatter::GetEnabled",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::ScreenSplatter::GetEnabled();
                        return read(v);
                    } },
                { "Precipitation::GetOcclusionMatrix",
                    { true, true, true, false },
                    [] {
                        const auto v = RE::Precipitation::GetOcclusionMatrix();
                        return read(v);
                    } },
                { "BSShadowDirectionalLight::GetDirectionChangeCosine",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSShadowDirectionalLight::GetDirectionChangeCosine();
                        return read(v, v > 0.9F && v <= 1.0F, "it is not the cosine of a small angle");
                    } },
                { "DrawWorld::GetKeptObjectsVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetKeptObjectsVR();
                        return read(v);
                    } },
                { "DrawWorld::GetKeptObjects2VR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetKeptObjects2VR();
                        return read(v);
                    } },
                { "DrawWorld::GetKeptLateObjectsVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetKeptLateObjectsVR();
                        return read(v);
                    } },
                { "BSFaceGenManager::GetMorphIntensities",
                    { true, false, false, true },
                    [] {
                        const auto& v = RE::BSFaceGenManager::GetMorphIntensities();
                        std::size_t count = 0;
                        for (const auto& [actor, intensity] : v) {
                            count += actor && std::isfinite(intensity) ? 1 : 0;
                        }
                        // its slots, 1024 at the start and twice as many each time it grows, at +0C
                        std::uint32_t slots = 0;
                        std::memcpy(&slots, reinterpret_cast<const std::byte*>(&v) + 0xC, sizeof(slots));
                        return read(v, count == v.size() && std::has_single_bit(slots) && slots >= 1024, "it has other entries than it counts, or no slots");
                    } },
                { "DrawWorld::GetOcclusionMapRenderFunc",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetOcclusionMapRenderFunc();
                        return read(v, reinterpret_cast<const void*>(v) == drawFunction(DrawFunction::OcclusionMap), "it isn't what Main sets there");
                    } },
                { "DrawWorld::GetTwoCascadeShadowDistanceVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetTwoCascadeShadowDistanceVR();
                        return read(v, v >= 3000.0F && v < 100000.0F, "it is not 3000, nor what a mod makes of it");
                    } },
                { "DrawWorld::GetSunLightPassVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::DrawWorld::GetSunLightPassVR();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetCascadeCullingGroupsVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetCascadeCullingGroupsVR();
                        return read(v);
                    } },
                { "BSPreCulledObjects::GetIDTo3DMap",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSPreCulledObjects::GetIDTo3DMap();
                        return read(v);
                    } },
#ifdef ENABLE_FALLOUT_VR
                { "WSScopeModel::GetLensVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::WSScopeModel::GetLensVR();
                        return read(v);
                    } },
#endif
                { "Workshop::GetPrimaryPickRefEventSourceVR",
                    { false, false, false, true },
                    [] {
                        const auto& v = RE::Workshop::GetPrimaryPickRefEventSourceVR();
                        return read(v);
                    } },
                { "Workshop::GetEditItemReach",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::Workshop::GetEditItemReach();
                        return read(v, v >= 0.0F && v < 100000.0F, "it is no reach");
                    } },
                { "Workshop::GetPowerGeneratorReach",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::Workshop::GetPowerGeneratorReach();
                        return read(v, v >= 0.0F && v < 100000.0F, "it is no reach");
                    } },
                { "TESAudio::GetMenuPausedCategories",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::TESAudio::GetMenuPausedCategories();
                        return read(v, !v.empty(), "there is none");
                    } },
                { "TESDataHandler::ArchiveRegistrationListener::GetArchives",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::TESDataHandler::ArchiveRegistrationListener::GetArchives();
                        return read(v, !v.empty(), "no archive is registered");
                    } },
                { "TESDataHandler::ArchiveRegistrationListener::GetArchivesLock",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::TESDataHandler::ArchiveRegistrationListener::GetArchivesLock();
                        return read(v);
                    } },
                { "BGSEquipIndex::GetDefault",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BGSEquipIndex::GetDefault();
                        return read(v, v.index == 0, "it isn't the right hand's");
                    } },
                { "BSXAudio2Audio::GetActiveMonitors",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSXAudio2Audio::GetActiveMonitors();
                        return read(v);
                    } },
                { "BSXAudio2Audio::GetInactiveMonitors",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSXAudio2Audio::GetInactiveMonitors();
                        return read(v);
                    } },
                { "BSXAudio2Audio::GetMonitorLock",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSXAudio2Audio::GetMonitorLock();
                        return read(v);
                    } },
                { "BSXAudio2Audio::GetDefaultSpeedOfSound",
                    { true, true, true, true },
                    [] {
                        const auto& v = RE::BSXAudio2Audio::GetDefaultSpeedOfSound();
                        return read(v, v > 24041.0F && v < 24042.0F, "it is not 24041.56");
                    } },
            };
            return all;
        }

        Step readGlobals(Context& ctx)
        {
            // a frame at a time: a wrong address shows in the log as the global that was read last
            if (ctx.step() < globals().size()) {
                const auto& global = globals()[ctx.step()];
                if (global.there[re::runtimeIndex()]) {
                    const auto result = global.read();
                    // RoundClose takes no note that starts with "not judged" as a proof
                    ctx.note(std::string(global.name),
                        !result.wrong.empty() ? std::format("{}: WRONG, {}", result.value, result.wrong) : (result.judged ? "" : "not judged: ") + result.value);
                    if (!result.wrong.empty()) {
                        auto& wrong = ctx.state<std::string>();
                        wrong += std::format("{}{}: {} ({})", wrong.empty() ? "" : "; ", global.name, result.wrong, result.value);
                    }
                }
                return Step::next();
            }
            const auto& wrong = ctx.state<std::string>();
            const auto here = std::ranges::count_if(globals(), [](const Global& a_global) {
                return a_global.there[re::runtimeIndex()];
            });
            return wrong.empty() ? Step::pass(std::format("{} globals hold what they are named for", here)) : Step::fail(wrong);
        }
    }

    REBENCH_PROBE("R31", "read-globals", Safety::Safe,
        { .needs = { "world" }, .frameBudget = 600, .description = "each global of the round read, its type and what is known of its value judged" }, readGlobals);
}
