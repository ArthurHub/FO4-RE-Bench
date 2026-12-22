// Round 3 of the mod index: the call sites mods hard-code, RE::HookSites. The probe reads each site's bytes and never
// writes to the game's code.

#include "core/probe/Probe.h"

#include <algorithm>
#include <filesystem>

namespace re_bench::probe
{
    namespace
    {
        enum class R3Site
        {
            Own, // the game's own call of the callee
            Redirected, // a call or jump into another module: a mod's hook
            Patched, // five NOPs: a mod took the call out
            Absent, // the runtime has no such site
            Wrong // something else
        };

        /**
         * The module that a call or jump at a_site lands in when it leaves the game's exe, through one `jmp [rip+0]`
         * trampoline; its address when no module holds it. Empty when it stays in the exe.
         */
        std::string r3Owner(const std::uintptr_t a_site)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_site);
            std::int32_t displacement = 0;
            std::memcpy(&displacement, code + 1, sizeof(displacement));
            auto target = a_site + 5 + displacement;
            const auto text = REL::Module::get().segment(REL::Segment::text);
            if (target >= text.address() && target < text.address() + text.size()) {
                return {};
            }
            const auto* jump = reinterpret_cast<const std::uint8_t*>(target);
            if (jump[0] == 0xFF && jump[1] == 0x25 && jump[2] == 0 && jump[3] == 0 && jump[4] == 0 && jump[5] == 0) {
                std::memcpy(&target, jump + 6, sizeof(target));
            }
            REX::W32::MEMORY_BASIC_INFORMATION memory{};
            char name[260]{};
            if (REX::W32::VirtualQuery(reinterpret_cast<const void*>(target), &memory, sizeof(memory)) && memory.allocationBase &&
                REX::W32::GetModuleFileNameA(static_cast<REX::W32::HMODULE>(memory.allocationBase), name, sizeof(name))) {
                return std::filesystem::path{ name }.filename().string();
            }
            return std::format("{:X}", target);
        }

        /**
         * What a call site holds now: the game's call of its callee, another mod's redirect (a_owner names the module),
         * five NOPs (a mod took the call out), nothing on this runtime, or other bytes.
         */
        template <class Site>
        R3Site r3Read(const Site& a_site, std::string& a_owner)
        {
            const auto at = a_site.address();
            if (!at) {
                return R3Site::Absent;
            }
            if (a_site.Verify()) {
                return R3Site::Own;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(at);
            if (std::all_of(code, code + 5, [](std::uint8_t a_byte) {
                    return a_byte == 0x90;
                })) {
                return R3Site::Patched;
            }
            const auto first = code[0];
            if (first == 0xE8 || first == 0xE9) {
                a_owner = r3Owner(at);
                if (!a_owner.empty()) {
                    return R3Site::Redirected;
                }
            }
            return R3Site::Wrong;
        }

        struct R3Entry
        {
            std::string_view name;
            R3Site state;
            std::string owner;
        };

        /**
         * The probe's verdict over a list of sites: fails on a site that holds other bytes, or on more absent sites than
         * the runtime is known to lack; notes the redirected ones with the module.
         */
        Step r3Verdict(Context& a_ctx, const std::vector<R3Entry>& a_sites, const std::size_t a_absentAllowed)
        {
            std::string wrong;
            std::string redirected;
            std::string patched;
            std::string absent;
            std::size_t own = 0;
            std::size_t absentCount = 0;
            for (const auto& site : a_sites) {
                switch (site.state) {
                case R3Site::Own:
                    ++own;
                    break;
                case R3Site::Redirected:
                    redirected += std::format("{} ({}) ", site.name, site.owner);
                    break;
                case R3Site::Patched:
                    patched += std::format("{} ", site.name);
                    break;
                case R3Site::Absent:
                    ++absentCount;
                    absent += std::format("{} ", site.name);
                    break;
                case R3Site::Wrong:
                    wrong += std::format("{} ", site.name);
                    break;
                }
            }
            a_ctx.note("sites", std::format("{} listed, {} the game's own, {} absent on this runtime", a_sites.size(), own, absentCount));
            a_ctx.note("redirected by a mod", redirected.empty() ? "none" : redirected);
            if (!patched.empty()) {
                a_ctx.note("NOPed by a mod", patched);
            }
            if (!absent.empty()) {
                a_ctx.note("absent", absent);
            }
            if (!wrong.empty()) {
                return Step::fail("not the game's own: " + wrong);
            }
            if (absentCount > a_absentAllowed) {
                return Step::fail(std::format("{} sites absent, {} expected", absentCount, a_absentAllowed));
            }
            return Step::pass();
        }
    }

    // Every RE::HookSites call site is the game's call of its callee at function(ID) + offset on the runtimes it claims, or
    // a call another mod redirected; on the others its address is 0. The function's and the callee's IDs are separate
    // entries of the Address Library, the call between them the engine's own. 81 sites are on every runtime,
    // 23 on 1.10.163 and VR only, 34 on VR only.
    REBENCH_PROBE("R3", "hook-sites", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "RE::HookSites' 138 call sites are the game's calls of their callees where they exist, or a call another mod redirected",
        },
        [](Context& ctx) -> Step {
            using namespace RE::HookSites;
            const auto runtime = REL::Module::GetRuntime();
            const bool vr = REL::Module::IsVR();
            const bool og = !vr && runtime == REL::Module::Runtime::F4;
            enum Where
            {
                kAll,
                kOgVr,
                kVr
            };
            std::vector<R3Entry> sites;
            std::string misplaced;
            const auto add = [&](std::string_view a_name, const CallSite& a_site, Where a_where) {
                std::string owner;
                const auto state = r3Read(a_site, owner);
                const bool expected = a_where == kAll || vr || (a_where == kOgVr && og);
                if (expected == (state == R3Site::Absent)) {
                    misplaced += std::format("{} ", a_name);
                }
                sites.push_back({ a_name, state, std::move(owner) });
            };
            add("ActorMediatorRedispatch", ActorMediatorRedispatch, kAll);
            add("ActorMoveRagdollQuery", ActorMoveRagdollQuery, kOgVr);
            add("ActorMoveRouteEarly", ActorMoveRouteEarly, kAll);
            add("AddDecalSkinnedWalk", AddDecalSkinnedWalk, kAll);
            add("AddOnAttachCollision", AddOnAttachCollision, kAll);
            add("AttachBipedWeaponLoadAddOn", AttachBipedWeaponLoadAddOn, kAll);
            add("CharControllerNodeFromBody", CharControllerNodeFromBody, kAll);
            add("CharProxyHurtfulBody", CharProxyHurtfulBody, kAll);
            add("CharRigidBodyHurtfulBody", CharRigidBodyHurtfulBody, kAll);
            add("CommandTravelStopIdle", CommandTravelStopIdle, kAll);
            add("ContactHitDataBuild", ContactHitDataBuild, kAll);
            add("CreateReferenceSetLocation", CreateReferenceSetLocation, kAll);
            add("DebrisInitHavokAttach", DebrisInitHavokAttach, kAll);
            add("DismemberQueue", DismemberQueue, kOgVr);
            add("DistantTreeVisibilityFileForTempID", DistantTreeVisibilityFileForTempID, kVr);
            add("DoHitMeBloodHandler", DoHitMeBloodHandler, kAll);
            add("DoHitMeCharController", DoHitMeCharController, kAll);
            add("DoHitMeDismember1", DoHitMeDismember1, kAll);
            add("DoHitMeDismember2", DoHitMeDismember2, kAll);
            add("DoHitMeDismember3", DoHitMeDismember3, kAll);
            add("DoHitMeDoDamage", DoHitMeDoDamage, kAll);
            add("DoHitMeLimbCritical", DoHitMeLimbCritical, kAll);
            add("DoHitMeLimbDamage1", DoHitMeLimbDamage1, kAll);
            add("DoHitMeLimbDamage2", DoHitMeLimbDamage2, kAll);
            add("DoHitMeStagger", DoHitMeStagger, kAll);
            add("DrawWorldAccumulatorClear", DrawWorldAccumulatorClear, kAll);
            add("DropCreateReference", DropCreateReference, kAll);
            add("EffectShaderSetup", EffectShaderSetup, kVr);
            add("EquipObjectPrepare", EquipObjectPrepare, kVr);
            add("FootIKCall1", FootIKCall1, kAll);
            add("FootIKCall2", FootIKCall2, kAll);
            add("GFxInputRingAllocate1", GFxInputRingAllocate1, kOgVr);
            add("GFxInputRingAllocate2", GFxInputRingAllocate2, kOgVr);
            add("GFxInputRingAllocate3", GFxInputRingAllocate3, kOgVr);
            add("GFxInputRingAllocate4", GFxInputRingAllocate4, kOgVr);
            add("GFxInputRingAllocate5", GFxInputRingAllocate5, kOgVr);
            add("GFxInputRingAllocate6", GFxInputRingAllocate6, kOgVr);
            add("GFxInputRingAllocateKey", GFxInputRingAllocateKey, kOgVr);
            add("GFxKeyDispatch", GFxKeyDispatch, kAll);
            add("GeometryDecalRandomRotation", GeometryDecalRandomRotation, kAll);
            add("GraphEventQueueCopy1", GraphEventQueueCopy1, kAll);
            add("GraphEventQueueCopy2", GraphEventQueueCopy2, kAll);
            add("GraphVariableCache1", GraphVariableCache1, kAll);
            add("GraphVariableCache2", GraphVariableCache2, kAll);
            add("GraphVariableCache3", GraphVariableCache3, kAll);
            add("GraphVariableCache4", GraphVariableCache4, kAll);
            add("GraphVariableCache5", GraphVariableCache5, kAll);
            add("GraphVariableCache6", GraphVariableCache6, kAll);
            add("Inventory3DAccumulateScene", Inventory3DAccumulateScene, kAll);
            add("Inventory3DRendererRender", Inventory3DRendererRender, kAll);
            add("LoadAndAttachAddOnConnect", LoadAndAttachAddOnConnect, kAll);
            add("MainRunMessageLoop", MainRunMessageLoop, kAll);
            add("MeleeCombatHit1", MeleeCombatHit1, kOgVr);
            add("MeleeCombatHit2", MeleeCombatHit2, kOgVr);
            add("MeleeCombatHit3", MeleeCombatHit3, kAll);
            add("MeleeCombatHit4", MeleeCombatHit4, kVr);
            add("MeleeCombatHit5", MeleeCombatHit5, kOgVr);
            add("MeleeHitDataTargetedLimb", MeleeHitDataTargetedLimb, kAll);
            add("NonSkinnedDecalAllocate", NonSkinnedDecalAllocate, kOgVr);
            add("OnIdleResourceReload", OnIdleResourceReload, kAll);
            add("OnIdleScopeEyeGate", OnIdleScopeEyeGate, kVr);
            add("OnIdleVRUpdate", OnIdleVRUpdate, kVr);
            add("PassDraw1", PassDraw1, kAll);
            add("PassDraw2", PassDraw2, kAll);
            add("PassDraw3", PassDraw3, kAll);
            add("PassDraw4", PassDraw4, kAll);
            add("PassDraw5", PassDraw5, kVr);
            add("PipboyDropItem", PipboyDropItem, kAll);
            add("PipboyDropItemDeferred", PipboyDropItemDeferred, kAll);
            add("PipboyHandSendEvent1", PipboyHandSendEvent1, kVr);
            add("PipboyHandSendEvent2", PipboyHandSendEvent2, kVr);
            add("PipboyLightHoldQuery", PipboyLightHoldQuery, kVr);
            add("PipboySameRowMergeable", PipboySameRowMergeable, kOgVr);
            add("PipboySelectItemUseItem", PipboySelectItemUseItem, kAll);
            add("PreCulledGet3DForID", PreCulledGet3DForID, kVr);
            add("ProjectileImpactForce", ProjectileImpactForce, kAll);
            add("RagdollAddCall1", RagdollAddCall1, kAll);
            add("RagdollAddCall2", RagdollAddCall2, kAll);
            add("RagdollAddCall3", RagdollAddCall3, kOgVr);
            add("RagdollAddCall4", RagdollAddCall4, kAll);
            add("RagdollAddCall5", RagdollAddCall5, kAll);
            add("RagdollAddCall6", RagdollAddCall6, kAll);
            add("RagdollAddCall7", RagdollAddCall7, kAll);
            add("RagdollAddCall8", RagdollAddCall8, kOgVr);
            add("RagdollDriveToPose", RagdollDriveToPose, kAll);
            add("RagdollMapPoseToAnimation1", RagdollMapPoseToAnimation1, kAll);
            add("RagdollMapPoseToAnimation2", RagdollMapPoseToAnimation2, kAll);
            add("RagdollMapPoseToLowRes", RagdollMapPoseToLowRes, kAll);
            add("RagdollPostPhysics", RagdollPostPhysics, kAll);
            add("RagdollResetCall1", RagdollResetCall1, kOgVr);
            add("RagdollResetCall2", RagdollResetCall2, kOgVr);
            add("RagdollResetCall3", RagdollResetCall3, kOgVr);
            add("RagdollSetWorldCall1", RagdollSetWorldCall1, kAll);
            add("RagdollSetWorldCall10", RagdollSetWorldCall10, kOgVr);
            add("RagdollSetWorldCall2", RagdollSetWorldCall2, kAll);
            add("RagdollSetWorldCall3", RagdollSetWorldCall3, kAll);
            add("RagdollSetWorldCall4", RagdollSetWorldCall4, kAll);
            add("RagdollSetWorldCall5", RagdollSetWorldCall5, kOgVr);
            add("RagdollSetWorldCall6", RagdollSetWorldCall6, kAll);
            add("RagdollSetWorldCall7", RagdollSetWorldCall7, kOgVr);
            add("RagdollSetWorldCall8", RagdollSetWorldCall8, kAll);
            add("RagdollSetWorldCall9", RagdollSetWorldCall9, kOgVr);
            add("RecordDraw1", RecordDraw1, kVr);
            add("RecordDraw2", RecordDraw2, kVr);
            add("RecordDraw3", RecordDraw3, kVr);
            add("RecordDraw4", RecordDraw4, kVr);
            add("RenderSceneForwardPass", RenderSceneForwardPass, kVr);
            add("ReplayGroup1", ReplayGroup1, kVr);
            add("ReplayGroup2", ReplayGroup2, kVr);
            add("ReplayGroup3", ReplayGroup3, kVr);
            add("ResolveAccumBind0", ResolveAccumBind0, kVr);
            add("ResolveAccumBind1", ResolveAccumBind1, kAll);
            add("ResolveDecalGroup5", ResolveDecalGroup5, kAll);
            add("ResolveDecalGroup6", ResolveDecalGroup6, kAll);
            add("RightAttackDoAction", RightAttackDoAction, kAll);
            add("ScopeApproachFade", ScopeApproachFade, kVr);
            add("ScopeArmWrite", ScopeArmWrite, kVr);
            add("ScopeEyeGateVerdict", ScopeEyeGateVerdict, kVr);
            add("ScopeMenuBlackoutImodA", ScopeMenuBlackoutImodA, kAll);
            add("ScopeMenuBlackoutImodB", ScopeMenuBlackoutImodB, kAll);
            add("ScopeMenuSetUpButtonBar", ScopeMenuSetUpButtonBar, kAll);
            add("ScopeStateRead", ScopeStateRead, kVr);
            add("SecondaryAimModel1", SecondaryAimModel1, kVr);
            add("SecondaryAimModel2", SecondaryAimModel2, kVr);
            add("SecondaryAimModel3", SecondaryAimModel3, kVr);
            add("SecondaryMeleeActorHit", SecondaryMeleeActorHit, kVr);
            add("SecondaryMeleeObjectImpact", SecondaryMeleeObjectImpact, kVr);
            add("SecondaryMeleeWeapon1", SecondaryMeleeWeapon1, kVr);
            add("SecondaryMeleeWeapon2", SecondaryMeleeWeapon2, kVr);
            add("SetCameraFOVEyeProjection", SetCameraFOVEyeProjection, kVr);
            add("SubmitStereoTextureFull", SubmitStereoTextureFull, kVr);
            add("SubmitStereoTextureSpecial", SubmitStereoTextureSpecial, kVr);
            add("TaskUnpackDoHitMe", TaskUnpackDoHitMe, kAll);
            add("UpdateTimerSetDeltaTime", UpdateTimerSetDeltaTime, kAll);
            add("VATSDecision", VATSDecision, kAll);
            add("WeaponKillDeathForce", WeaponKillDeathForce, kAll);
            add("WorkshopNewReferenceOverrideColor", WorkshopNewReferenceOverrideColor, kAll);
            add("WorkshopUpdateRedState", WorkshopUpdateRedState, kAll);
            if (!misplaced.empty()) {
                return Step::fail("present where it shouldn't be, or absent where it should: " + misplaced);
            }
            const std::size_t absent = vr ? 0 : og ? 34 : 57;
            return r3Verdict(ctx, sites, absent);
        });
}
