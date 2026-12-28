// Round 31 (R31): the round's hook sites. Read at plugin load and again in the game: the game's own code is there, or a jump or call
// to another module's, which is a mod that hooks the site.

#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/HookSites.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r31_sites
{
    namespace
    {
        using namespace d_common;

        struct Site
        {
            std::string_view name;
            std::uintptr_t address;
            bool own;
        };

        template <class T>
        Site siteOf(const T& a_site)
        {
            const auto at = a_site.address();
            return { {}, at, at != 0 && a_site.Verify() };
        }

        struct Named
        {
            std::string_view name;
            Site site;
        };

        std::vector<Named> sites()
        {
            return {
                { "CopyInventoryListClear", siteOf(RE::HookSites::CopyInventoryListClear) },
                { "RemoveAllItemsClear", siteOf(RE::HookSites::RemoveAllItemsClear) },
                { "ShaderPackageStream", siteOf(RE::HookSites::ShaderPackageStream) },
                { "GridArrayLoadCombinedArt", siteOf(RE::HookSites::GridArrayLoadCombinedArt) },
                { "GridArrayLoad3D", siteOf(RE::HookSites::GridArrayLoad3D) },
                { "StartUpInitGameData", siteOf(RE::HookSites::StartUpInitGameData) },
                { "InterfaceRendererCreateReset", siteOf(RE::HookSites::InterfaceRendererCreateReset) },
                { "InterfaceRendererDestroyReset", siteOf(RE::HookSites::InterfaceRendererDestroyReset) },
                { "ScopeMenuFadeOutPlayerCull", siteOf(RE::HookSites::ScopeMenuFadeOutPlayerCull) },
                { "ScopeMenuFadeInPlayerCull", siteOf(RE::HookSites::ScopeMenuFadeInPlayerCull) },
                { "VATSModePlayerCull", siteOf(RE::HookSites::VATSModePlayerCull) },
                { "VATSEndPlayerCull", siteOf(RE::HookSites::VATSEndPlayerCull) },
                { "IronSightsOverlayPlayerCull", siteOf(RE::HookSites::IronSightsOverlayPlayerCull) },
                { "IronSightsPlayerCull", siteOf(RE::HookSites::IronSightsPlayerCull) },
                { "MainVisibilityQuery", siteOf(RE::HookSites::MainVisibilityQuery) },
                { "PlayerCameraUpdateBase", siteOf(RE::HookSites::PlayerCameraUpdateBase) },
                { "PlayerCameraForcedVanity", siteOf(RE::HookSites::PlayerCameraForcedVanity) },
                { "PlayerCameraIdleVanity", siteOf(RE::HookSites::PlayerCameraIdleVanity) },
                { "PreCulledVisibilityCallbacks", siteOf(RE::HookSites::PreCulledVisibilityCallbacks) },
                { "VisibilityQueryBlockCount", siteOf(RE::HookSites::VisibilityQueryBlockCount) },
                { "VisibilityQueryBlockCount2", siteOf(RE::HookSites::VisibilityQueryBlockCount2) },
                { "VisibilityQueryJob", siteOf(RE::HookSites::VisibilityQueryJob) },
                { "VisibilityQueryAddJob", siteOf(RE::HookSites::VisibilityQueryAddJob) },
                { "VisibilityQueryJob2", siteOf(RE::HookSites::VisibilityQueryJob2) },
                { "VisibilityQueryAddJob2", siteOf(RE::HookSites::VisibilityQueryAddJob2) },
                { "VisibilityQueryJobBlocks", siteOf(RE::HookSites::VisibilityQueryJobBlocks) },
                { "VisibilityResultBlockCount", siteOf(RE::HookSites::VisibilityResultBlockCount) },
                { "PreUIVisibilityResults", siteOf(RE::HookSites::PreUIVisibilityResults) },
                { "LightUpdateFirstPersonHidden", siteOf(RE::HookSites::LightUpdateFirstPersonHidden) },
                { "AccumulateFirstPersonHidden", siteOf(RE::HookSites::AccumulateFirstPersonHidden) },
                { "AccumulateFirstPersonShown", siteOf(RE::HookSites::AccumulateFirstPersonShown) },
                { "AccumulateFirstPersonEnd", siteOf(RE::HookSites::AccumulateFirstPersonEnd) },
                { "DeferredLightsFirstPersonShown", siteOf(RE::HookSites::DeferredLightsFirstPersonShown) },
                { "DeferredLightsSunShadowCull", siteOf(RE::HookSites::DeferredLightsSunShadowCull) },
                { "RenderUIEffects", siteOf(RE::HookSites::RenderUIEffects) },
                { "CascadeDepthTarget", siteOf(RE::HookSites::CascadeDepthTarget) },
                { "LockpickRotationVibration", siteOf(RE::HookSites::LockpickRotationVibration) },
                { "EffectConstantsSetup", siteOf(RE::HookSites::EffectConstantsSetup) },
                { "EffectConstantsSetupJump", siteOf(RE::HookSites::EffectConstantsSetupJump) },
                { "EffectConstantsSetupEnd", siteOf(RE::HookSites::EffectConstantsSetupEnd) },
                { "ShadowCascadeCameraUpdate", siteOf(RE::HookSites::ShadowCascadeCameraUpdate) },
                { "ExamineMenuSitCheck", siteOf(RE::HookSites::ExamineMenuSitCheck) },
                { "WorkbenchShutdownSitCheck", siteOf(RE::HookSites::WorkbenchShutdownSitCheck) },
                { "SwapFrameStart", siteOf(RE::HookSites::SwapFrameStart) },
                { "OnIdleWaitForJobs", siteOf(RE::HookSites::OnIdleWaitForJobs) },
                { "SwapHighActorCull", siteOf(RE::HookSites::SwapHighActorCull) },
                { "SunShadowsPreCulledCheck", siteOf(RE::HookSites::SunShadowsPreCulledCheck) },
                { "SunShadowsProcess", siteOf(RE::HookSites::SunShadowsProcess) },
                { "SunShadowsAccumulate", siteOf(RE::HookSites::SunShadowsAccumulate) },
                { "SunShadowsAccumulateNoPrevis", siteOf(RE::HookSites::SunShadowsAccumulateNoPrevis) },
                { "AccumulatePassesThreaded", siteOf(RE::HookSites::AccumulatePassesThreaded) },
                { "SunShadowsCameraCheck", siteOf(RE::HookSites::SunShadowsCameraCheck) },
                { "SunShadowsBatchCheck", siteOf(RE::HookSites::SunShadowsBatchCheck) },
                { "DeferredLightsBatchCheck", siteOf(RE::HookSites::DeferredLightsBatchCheck) },
                { "SunGlareQueryResults", siteOf(RE::HookSites::SunGlareQueryResults) },
                { "LightUpdateQueuedLights", siteOf(RE::HookSites::LightUpdateQueuedLights) },
                { "FadeNodeVisibleLighting", siteOf(RE::HookSites::FadeNodeVisibleLighting) },
                { "JobThreadEventFlag", siteOf(RE::HookSites::JobThreadEventFlag) },
                { "ServingThreadSetContext", siteOf(RE::HookSites::ServingThreadSetContext) },
                { "PassDrawLODTriangles", siteOf(RE::HookSites::PassDrawLODTriangles) },
                { "PassDrawLODStart", siteOf(RE::HookSites::PassDrawLODStart) },
                { "PassDrawLODDraw", siteOf(RE::HookSites::PassDrawLODDraw) },
                { "ResourceCreatorFrame", siteOf(RE::HookSites::ResourceCreatorFrame) },
                { "Interface3DGetAmbient", siteOf(RE::HookSites::Interface3DGetAmbient) },
                { "Interface3DSetAmbient", siteOf(RE::HookSites::Interface3DSetAmbient) },
                { "Interface3DRestoreAmbient", siteOf(RE::HookSites::Interface3DRestoreAmbient) },
                { "PrePassTextures", siteOf(RE::HookSites::PrePassTextures) },
                { "PickRefShapeCastRef", siteOf(RE::HookSites::PickRefShapeCastRef) },
                { "PickRefRayRef", siteOf(RE::HookSites::PickRefRayRef) },
                { "MenusSetRenderTarget", siteOf(RE::HookSites::MenusSetRenderTarget) },
                { "PauseButtonToggle", siteOf(RE::HookSites::PauseButtonToggle) },
                { "ConsoleKeyToggle", siteOf(RE::HookSites::ConsoleKeyToggle) },
                { "WorkshopButtonStart", siteOf(RE::HookSites::WorkshopButtonStart) },
                { "WorkshopPromptStart", siteOf(RE::HookSites::WorkshopPromptStart) },
                { "ReloadButtonAction", siteOf(RE::HookSites::ReloadButtonAction) },
            };
        }

        std::vector<Named>& atLoad()
        {
            static std::vector<Named> read;
            return read;
        }

        /**
         * Where a call or jump at a_at leads, by its module; empty where there is neither.
         */
        std::string leadsTo(const std::uintptr_t a_at)
        {
            const auto code = REL::guarded_read<std::array<std::uint8_t, 6>>(a_at);
            if (!code || (*code)[0] != 0xE8 && (*code)[0] != 0xE9 && !((*code)[0] == 0xFF && ((*code)[1] == 0x15 || (*code)[1] == 0x25))) {
                return {};
            }
            const bool indirect = (*code)[0] == 0xFF;
            std::int32_t distance = 0;
            std::memcpy(&distance, code->data() + (indirect ? 2 : 1), sizeof(distance));
            auto target = a_at + (indirect ? 6 : 5) + static_cast<std::intptr_t>(distance);
            // a mod's jump goes through its trampoline: follow up to three more
            for (int i = 0; i < 4; ++i) {
                if (indirect && i == 0) {
                    target = REL::guarded_read<std::uintptr_t>(target).value_or(0);
                    continue;
                }
                const auto next = REL::guarded_read<std::array<std::uint8_t, 14>>(target);
                if (!next || (*next)[0] != 0xFF || (*next)[1] != 0x25) {
                    break;
                }
                std::memcpy(&distance, next->data() + 2, sizeof(distance));
                target = REL::guarded_read<std::uintptr_t>(target + 6 + static_cast<std::intptr_t>(distance)).value_or(0);
            }
            return moduleOf(reinterpret_cast<const void*>(target));
        }

        Step readSites(Context& ctx)
        {
            const auto now = sites();
            std::string wrong;
            int own = 0;
            int hooked = 0;
            for (std::size_t i = 0; i < now.size(); ++i) {
                const auto& [name, site] = now[i];
                if (!site.address) {
                    ctx.note(std::string(name), "not on this version");
                    continue;
                }
                if (site.own || i < atLoad().size() && atLoad()[i].site.own) {
                    ctx.note(std::string(name), site.own ? "the game's own code" : "the game's own code at plugin load, hooked since: " + leadsTo(site.address));
                    ++own;
                } else if (const auto module = leadsTo(site.address); !module.empty() && module != "game") {
                    ctx.note(std::string(name), "hooked by " + module);
                    ++hooked;
                } else if (const auto start = REL::guarded_read<std::uint32_t>(site.address); start && *start == 0xCCCCCCCC) {
                    // a mod that puts its own function in the game's place clears the code it doesn't need any more
                    ctx.note(std::string(name), "not judged: a mod replaced the whole function");
                } else {
                    const auto code = REL::guarded_read<std::array<std::uint8_t, 8>>(site.address).value_or(std::array<std::uint8_t, 8>{});
                    std::string bytes;
                    for (const auto byte : code) {
                        bytes += std::format(" {:02X}", byte);
                    }
                    wrong += std::format("{}{} has other code:{}, leads to {}", wrong.empty() ? "" : "; ", name, bytes, module.empty() ? "no module" : module);
                }
            }
            return wrong.empty() ? Step::pass(std::format("{} sites have the game's own code, {} are hooked by a mod", own, hooked)) : Step::fail(wrong);
        }
    }

    REBENCH_PROBE("R31", "hook-sites", Safety::Safe,
        {
            .kind = Kind::Load,
            .description = "the round's hook sites: the code FO4-CommonLib expects there, at plugin load or now",
            .atLoad =
                [] {
                    atLoad() = sites();
                },
        },
        readSites);
}
