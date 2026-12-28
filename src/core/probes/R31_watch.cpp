// Round 31 (R31): the round's functions, seen where the engine calls them by itself. The watches are written at plugin load, so
// they see the calls while the session loads and the other probes play their scenes.

#include <atomic>
#include <bit>
#include <charconv>
#include <cmath>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R31_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r31_watch
{
    namespace
    {
        using namespace d_common;
        using Call = re::WatchCall;

        /**
         * One watched function. `checks` has what a call must hold, one word each, starting with the argument's index:
         * "0=Actor" an object of that class or one made from it, "1?Actor" the same or null, "2*?Actor" a pointer to such a
         * pointer, "3!" not null, "4b" a bool, "2#Actor" like "?", or a form ID the engine hasn't looked up yet, "5n" a name, "6f" a
         * float on the stack. "x0" is the first float that came in a register, "rb" a bool as the result, "r?Actor" an object as the
         * result. A word after an "o" holds only on 1.10.163 and VR, for an argument the newer compiler has changed or left out.
         */
        struct Row
        {
            std::string_view binding;
            // its address; not to be asked for where the game's version has no such function
            std::uintptr_t (*function)();
            std::array<std::string_view, 4> prologues;
            std::string_view checks;
            re::WatchShape shape = re::WatchShape::Ints;
        };

        struct Judged
        {
            std::atomic<std::uint32_t> held{ 0 };
            std::mutex lock;
            std::string wrong;
        };

        constexpr std::uint32_t JUDGED_CALLS = 500;

        template <class Id>
        std::uintptr_t address(const Id& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        const std::vector<Row>& rows()
        {
            static const std::vector<Row> all{
                { "AIProcess::AlignToFurnitureAndAddPostAnimSitSleep",
                    [] {
                        return address(REL::RelocationID(1468710, 2232357));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1=Actor" },
                { "AIProcess::CheckForNewPackagePriv",
                    [] {
                        return address(REL::RelocationID(463097, 2231649));
                    },
                    { "405556574156", "48895C2410", "48895C2410", "405556574156" },
                    "0! 1?Actor 2b rb" },
                { "AIProcess::GetBoneScaleMap",
                    [] {
                        return address(REL::RelocationID(628510, 2231575));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1=Actor 2b 3?NiAVObject" },
                { "AIProcess::GetDirection",
                    [] {
                        return address(REL::RelocationID(508460, 2232368));
                    },
                    { "488B41084885C0", "488B41084885C0", "488B41084885C0", "488B41084885C0" },
                    "0! x0",
                    re::WatchShape::FloatResult },
                { "AIProcess::GetFurnitureIdle",
                    [] {
                        return address(REL::RelocationID(206000, 0));
                    },
                    { "488B41084885C0", "", "", "488B41084885C0" },
                    "0! r?TESIdleForm" },
                { "AIProcess::GetQueuedModifyInitialAnimationPose",
                    [] {
                        return address(REL::RelocationID(355418, 2232337));
                    },
                    { "488B41084885C0", "488B41084885C0", "488B41084885C0", "488B41084885C0" },
                    "0! rb" },
                { "AIProcess::MoveToHigh",
                    [] {
                        return address(REL::RelocationID(226946, 2231697));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1=Actor" },
                { "AIProcessUtils::UnLockDoorsatLocation",
                    [] {
                        return address(REL::RelocationID(1334205, 2231530));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0?TESObjectREFR 1?Actor rb" },
                { "ActiveTriggers::BodyInTrigger",
                    [] {
                        return address(REL::VariantID(617804, 2208756, 0x62C450));
                    },
                    { "405541564157", "4889542410", "4889542410", "405541564157" },
                    "0! 1*?TESObjectREFR" },
                { "ActiveTriggers::BodyLeftTrigger",
                    [] {
                        return address(REL::RelocationID(921841, 2208757));
                    },
                    { "4889542410", "4889542410", "4889542410", "4889542410" },
                    "0! 1*?TESObjectREFR" },
                { "Actor::DispelPermanentMagic",
                    [] {
                        return address(REL::RelocationID(821197, 2231288));
                    },
                    { "488BC444884820", "488BC45356", "488BC45356", "488BC444884820" },
                    "0=Actor 1b 2b 3b 4b 5b" },
                { "Actor::FatigueModifiedCallback",
                    [] {
                        return address(REL::RelocationID(199183, 2231007));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0?Actor 1=ActorValueInfo x0 x1 4?Actor",
                    re::WatchShape::ThisIntTwoFloats },
                { "Actor::GetAttackArray",
                    [] {
                        return address(REL::RelocationID(849116, 2231105));
                    },
                    { "405356574883EC20", "405356574883EC20", "405356574883EC20", "405356574883EC20" },
                    "0=Actor 1! rb" },
                { "Actor::InitiateMovementBlockedPackage",
                    [] {
                        return address(REL::RelocationID(588609, 2229815));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=Actor" },
                { "Actor::InitiateStealWarning",
                    [] {
                        return address(REL::RelocationID(1370461, 2229987));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=Actor 1?TESForm" },
                { "Actor::InitiateUseWeaponPackage",
                    [] {
                        return address(REL::RelocationID(169672, 2229808));
                    },
                    { "4C8BDC49895B10", "4C8BDC49895B10", "4C8BDC49895B10", "4C8BDC49895B10" },
                    "0=Actor 1?TESBoundObject 2?TESObjectREFR 3?TESObjectREFR 5?TESObjectREFR 6b 7b" },
                { "Actor::ModifyMovementTypeBasedOnCurrentState",
                    [] {
                        return address(REL::RelocationID(1149924, 2230530));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=Actor 1!" },
                { "Actor::MovetoHigh",
                    [] {
                        return address(REL::RelocationID(1222916, 2230041));
                    },
                    { "4053574154", "405356574154", "405356574154", "4053574154" },
                    "0=Actor rb" },
                { "ActorKnowledge::AddDetectionListener",
                    [] {
                        return address(REL::RelocationID(168425, 2235114));
                    },
                    { "48895C2408", "4053555657", "4053555657", "48895C2408" },
                    "0=ActorKnowledge 1?DetectionListener" },
                { "ActorStateManager::SetStatesAfterAction",
                    [] {
                        return address(REL::RelocationID(267243, 2231478));
                    },
                    { "4C8BDC5356", "4C8BDC5356", "4C8BDC5356", "4C8BDC5356" },
                    "0=BGSActionData 1b" },
                { "ActorStateManager::SetStatesBeforeAction",
                    [] {
                        return address(REL::RelocationID(121956, 2231477));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=BGSActionData" },
                { "ActorStateManager::TestAction",
                    [] {
                        return address(REL::RelocationID(857217, 2231475));
                    },
                    { "4055535657", "4055535657", "4055535657", "4055535657" },
                    "0=BGSActionData rb" },
                { "ActorValue::RegisterActorValues",
                    [] {
                        return address(REL::RelocationID(378037, 2209707));
                    },
                    { "488BC45553", "488BC45557", "488BC45557", "488BC45553" },
                    "0!" },
                { "ActorValueInfo::ctor",
                    [] {
                        return address(REL::RelocationID(1469980, 2209711));
                    },
                    { "48895C2408", "48895C2410", "48895C2410", "48895C2408" },
                    "0=ActorValueInfo r?ActorValueInfo" },
                { "AnimationClipDataSingleton::GetClipInformation",
                    [] {
                        return address(REL::RelocationID(1039027, 2256735));
                    },
                    { "48895C2410", "4C894C2420", "4C894C2420", "48895C2410" },
                    "0=AnimationClipDataSingleton 1! 2n 3n 4! rb" },
                { "AnimationClipDataSingleton::GetClipInformation (2)",
                    [] {
                        return address(REL::RelocationID(254964, 2256734));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=AnimationClipDataSingleton 1! 2n 3! rb" },
                { "AnimationEventLookupSingleton::ForEachImportantEventData",
                    [] {
                        return address(REL::RelocationID(744630, 2188799));
                    },
                    { "4C8BC2488BD1", "48895C2408", "48895C2408", "4C8BC2488BD1" },
                    "0n 1=IAnimationEventDataForEachFunctor" },
                { "AnimationFileManagerSingleton::UpdateForManager",
                    [] {
                        return address(REL::RelocationID(1402044, 2257431));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=AnimationFileManagerSingleton 1!" },
                { "AnimationSystemUtils::GetActiveContourFromHolder",
                    [] {
                        return address(REL::RelocationID(1388221, 2214292));
                    },
                    { "48895C2410", "48895C2408", "48895C2408", "48895C2410" },
                    "0=IAnimationGraphManagerHolder 1*?AnimationSpeedContour rb" },
                { "AnimationSystemUtils::GetContourInformation",
                    [] {
                        return address(REL::VariantID(0, 2214291, 0));
                    },
                    { "", "4C8BDC534155", "4C8BDC534155", "" },
                    "0=IAnimationGraphManagerHolder 1! 2n rb" },
                { "AnimationSystemUtils::GetTimesForClipDataFromEvent",
                    [] {
                        return address(REL::RelocationID(45902, 2214276));
                    },
                    { "488BC45556", "488BC45556", "488BC45556", "488BC45556" },
                    "0! 1n 2! 3! 4b rb" },
                { "Scaleform::GFx::AS3::AS3indexOf",
                    [] {
                        return address(REL::VariantID(415224, 0, 0));
                    },
                    { "48895C2418", "", "", "" },
                    "0!" },
                { "Scaleform::HeapPT::TreeBin::FindBest",
                    [] {
                        return address(REL::RelocationID(1031064, 2295478, 1031064, 4494846));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0!" },
                { "Scaleform::HeapPT::TreeBin::PullNode",
                    [] {
                        return address(REL::RelocationID(1519165, 2295487, 1519165, 4494855));
                    },
                    { "48895C2408", "4C8B024C8BD9", "4C8B024C8BD9", "48895C2408" },
                    "0!" },
                { "Scaleform::HeapPT::FreeBin::Push",
                    [] {
                        return address(REL::RelocationID(1332259, 2295488, 1332259, 4494856));
                    },
                    { "8B42184C8BC1", "40534883EC20", "40534883EC20", "8B42184C8BC1" },
                    "0!" },
                { "Scaleform::Render::StateBag::GetState",
                    [] {
                        return address(REL::RelocationID(573337, 2290624));
                    },
                    { "4C8B014D85C0", "4C8B014C8BC9", "4C8B014C8BC9", "4C8B014D85C0" },
                    "0!" },
                { "Scaleform::System::Init",
                    [] {
                        return address(REL::RelocationID(303712, 2284709));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1!" },
                { "StreamContactSolver::buildContact",
                    [] {
                        return address(REL::RelocationID(253820, 2257614));
                    },
                    { "4055535657", "4055535657", "4055535657", "4055535657" },
                    "" },
                { "UIUtils::GetAllButtonsForUserEvent",
                    [] {
                        return address(REL::VariantID(653484, 2249715, 0, 0));
                    },
                    { "48895C2408", "48895C2408", "", "" },
                    "0n 1! 2!" },
                { "Umbra::OcclusionBuffer::TestAABBVisibility",
                    [] {
                        return address(REL::VariantID(29920, 2319633, 0x28F1000));
                    },
                    { "48895C2418", "48895C2418", "48895C2418", "48895C2418" },
                    "0! 1! 2!" },
                { "VATS::GetCurrentCamera",
                    [] {
                        return address(REL::VariantID(1323516, 2237207, 0));
                    },
                    { "488B4148488B4018", "488B4148488B4018", "488B4148488B4018", "" },
                    "0=VATS r?BGSCameraShot" },
                { "VATSMenuPrivate::CollectPotentialTargets",
                    [] {
                        return address(REL::VariantID(1414565, 2224731, 0xBEBCD0));
                    },
                    { "884C24084C8BDC", "488BC4884808", "488BC4884808", "884C24084C8BDC" },
                    "0b" },
                { "NiCamera::SetCombinedFrustum",
                    [] {
                        return address(REL::VariantID(0, 0, 0x1C2BEE0));
                    },
                    { "", "", "", "8B421041894010" },
                    "0=NiCamera 1! 2!" },
                { "NiCamera::SetOwnCombinedFrustum",
                    [] {
                        return address(REL::VariantID(0, 0, 0x1C2BF80));
                    },
                    { "", "", "", "4C8B8100020000" },
                    "0=NiCamera 1!" },
                { "BSGraphics::SetDirtyRenderTargets",
                    [] {
                        return address(REL::VariantID(361475, 2277016, 0x1D9B190));
                    },
                    { "4053554154", "405341544156", "405341544156", "40534881EC80000000" },
                    "" },
                { "BSGraphics::Renderer::SetCameraState",
                    [] {
                        return address(REL::VariantID(1105256, 0, 0x1DAA860));
                    },
                    { "40534883EC20", "", "", "48895C2410" },
                    "0! x0 4f",
                    re::WatchShape::ThreeIntsFloat },
                { "BSGraphics::Renderer::SetRenderTarget",
                    [] {
                        return address(REL::VariantID(1373587, 0, 0x1DBD380));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0!" },
                { "VATS::ClearHighlightTarget",
                    [] {
                        return address(REL::VariantID(1134328, 0, 0x1F8BB0));
                    },
                    { "4883EC284533C9", "", "", "4883EC284533C9" },
                    "" },
                { "BSLightingShaderProperty::GetRenderPasses_Forward",
                    [] {
                        return address(REL::VariantID(2989, 2316433, 0x27A3F90));
                    },
                    { "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20" },
                    "0=BSLightingShaderProperty 1?BSGeometry 3?BSShaderAccumulator" },
                { "ImageSpaceManager::RenderEffect",
                    [] {
                        return address(REL::VariantID(325252, 0, 0));
                    },
                    { "4C8BDC49895B08", "", "", "" },
                    "0! 1?ImageSpaceEffect 4?ImageSpaceEffectParam" },
                { "ImageSpaceManager::RenderEffectByID",
                    [] {
                        return address(REL::VariantID(1309722, 2316595, 0));
                    },
                    { "48895C2408", "4C8BDC49895B08", "4C8BDC49895B08", "" },
                    "0! 4?ImageSpaceEffectParam" },
                { "ImageSpaceManager::RenderEffectByIDVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x27B0010));
                    },
                    { "", "", "", "48895C2408" },
                    "0! 1! 5?ImageSpaceEffectParam" },
                { "ImageSpaceManager::RenderEffectVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x27B01A0));
                    },
                    { "", "", "", "4C8BDC49895B08" },
                    "0! 1! 2?ImageSpaceEffect 5?ImageSpaceEffectParam" },
                { "BSPreCulledObjects::BeginFrame",
                    [] {
                        return address(REL::VariantID(1332111, 2317311, 0x27DFF70));
                    },
                    { "40574883EC20", "40574883EC20", "40574883EC20", "48895C2408" },
                    "" },
                { "BSShaderAccumulator::ClearRenderPasses",
                    [] {
                        return address(REL::VariantID(0, 0, 0x281EC00));
                    },
                    { "", "", "", "48895C2410" },
                    "0=BSShaderAccumulator" },
                { "DrawWorld::PrepareSunShadowVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x28440C0));
                    },
                    { "", "", "", "48895C2408" },
                    "" },
                { "DrawWorld::DrawSunLight",
                    [] {
                        return address(REL::VariantID(0, 0, 0x2849990));
                    },
                    { "", "", "", "48895C2408" },
                    "0!" },
                { "BSLight::TestFrustumCull",
                    [] {
                        return address(REL::VariantID(1440624, 2318414, 0));
                    },
                    { "48895C2410", "488BC448895818", "488BC448895818", "" },
                    "0=BSLight 1=NiCullingProcess" },
                { "BSLight::TestFrustumCullVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x286D890));
                    },
                    { "", "", "", "48895C2408" },
                    "0=BSLight 1=NiCullingProcess 2b" },
                { "BSLight::UpdateGoboProjection",
                    [] {
                        return address(REL::VariantID(920980, 2318438, 0x286FC30));
                    },
                    { "48895C2410", "488BC448895810", "488BC448895810", "48895C2410" },
                    "0=BSLight" },
                { "BSRenderPass::ctor",
                    [] {
                        return address(REL::VariantID(1482704, 2318679, 0));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "" },
                    "0! 1?BSShader 2?BSShaderProperty 3?BSGeometry" },
                { "BSRenderPass::ctorVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x2890350));
                    },
                    { "", "", "", "40534883EC20" },
                    "0! 1?BSShader 2?BSShaderProperty 5?BSGeometry" },
                { "BSBatchRenderer::BeginPass",
                    [] {
                        return address(REL::VariantID(0, 0, 0x2891280));
                    },
                    { "", "", "", "48895C2408" },
                    "1?BSShader rb" },
                { "BSBatchRenderer::EndPass",
                    [] {
                        return address(REL::VariantID(0, 0, 0x2891300));
                    },
                    { "", "", "", "40534883EC20" },
                    "" },
                { "BSBatchRenderer::RenderPassImmediately",
                    [] {
                        return address(REL::VariantID(244233, 2318699, 0));
                    },
                    { "4056574154", "4056574154", "4056574154", "" },
                    "2b rb" },
                { "BSBatchRenderer::RenderPassImmediatelyVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x2891040));
                    },
                    { "", "", "", "4889742420" },
                    "1b rb" },
                { "GroupBatch::WaitForPackets",
                    [] {
                        return address(REL::VariantID(0, 0, 0x28AAD50));
                    },
                    { "", "", "", "40564883EC40" },
                    "0!" },
                { "GroupBatch::RecordPass",
                    [] {
                        return address(REL::VariantID(0, 0, 0x28AAE20));
                    },
                    { "", "", "", "48895C2408" },
                    "0!" },
                { "GroupBatch::DrawPackets",
                    [] {
                        return address(REL::VariantID(0, 0, 0x28AAF00));
                    },
                    { "", "", "", "48895C2408" },
                    "" },
                { "BSShaderAccumulator::MakeSortedGroupBatch",
                    [] {
                        return address(REL::VariantID(0, 0, 0x281DF50));
                    },
                    { "", "", "", "48895C2408" },
                    "0=BSShaderAccumulator" },
                { "GroupBatchQueue::QueueGroup",
                    [] {
                        return address(REL::VariantID(0, 0, 0x28BC680));
                    },
                    { "", "", "", "48895C2408" },
                    "0! 3b" },
                { "BSCullingGroup::ctor",
                    [] {
                        return address(REL::VariantID(0, 0, 0x6373E0));
                    },
                    { "", "", "", "33D28911895104" },
                    "0!" },
                { "VRPrimaryWandController::RestoreMode",
                    [] {
                        return address(REL::VariantID(0, 0, 0xC64930));
                    },
                    { "", "", "", "40574883EC20" },
                    "0!" },
                { "VRWorldSpaceUI::DrawScene",
                    [] {
                        return address(REL::VariantID(0, 0, 0xC87320));
                    },
                    { "", "", "", "48895C2408" },
                    "0!" },
                { "VRWorldSpaceUI::Render",
                    [] {
                        return address(REL::VariantID(0, 0, 0xC875F0));
                    },
                    { "", "", "", "488BC448895810" },
                    "0!" },
                { "WSScopeModel::ctor",
                    [] {
                        return address(REL::VariantID(0, 0, 0xC8DA70));
                    },
                    { "", "", "", "48895C2410" },
                    "0!" },
                { "PlayerCharacter::UpdateHeldWeapon",
                    [] {
                        return address(REL::VariantID(0, 0, 0xEF5BE0));
                    },
                    { "", "", "", "405553564156" },
                    "0=PlayerCharacter" },
                { "PlayerCharacter::StartGrabObject",
                    [] {
                        return address(REL::VariantID(582188, 2233044, 0));
                    },
                    { "488BC4574883EC60", "40534883EC50", "40534883EC50", "" },
                    "0=PlayerCharacter" },
                { "PlayerCharacter::StartGrabObjectVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0xF18EE0));
                    },
                    { "", "", "", "4055564881EC88000000" },
                    "0=PlayerCharacter" },
                { "PlayerCharacter::CreateHandMouseSpring",
                    [] {
                        return address(REL::VariantID(0, 0, 0xF19250));
                    },
                    { "", "", "", "44894C2420" },
                    "0=PlayerCharacter 2?TESObjectREFR 4f 5?NiAVObject 6! rb" },
                { "PlayerCharacter::UpdatePipboyLook",
                    [] {
                        return address(REL::VariantID(0, 0, 0xEF67B0));
                    },
                    { "", "", "", "40534881EC00010000" },
                    "0=PlayerCharacter" },
                { "PlayerCharacter::SetGeometryAlpha",
                    [] {
                        return address(REL::VariantID(0, 0, 0xF4B270));
                    },
                    { "", "", "", "405355574883EC20" },
                    "0?NiAVObject 1! rb" },
                { "HUDQuickContainerDataModel::ShouldOpenForRef",
                    [] {
                        return address(REL::VariantID(0, 0, 0xA94EA0));
                    },
                    { "", "", "", "48895C2408" },
                    "0=HUDQuickContainerDataModel 1! rb" },
                { "VatsEffectTarget::dtor",
                    [] {
                        return address(REL::RelocationID(1073050, 2194797));
                    },
                    { "48895C2410", "48895C2408", "48895C2408", "48895C2410" },
                    "0!" },
                { "RadioManager::AddDetectedTransmitter",
                    [] {
                        return address(REL::RelocationID(848510, 2227745));
                    },
                    { "4055535657", "4055535657", "4055535657", "4055535657" },
                    "0!" },
                { "RadioManager::RemoveDetectedTransmitter",
                    [] {
                        return address(REL::RelocationID(1302608, 2227785));
                    },
                    { "4055535657", "488BC45553", "488BC45553", "4055535657" },
                    "0!" },
                { "BSFaceGenUtils::CreateHeadHelper",
                    [] {
                        return address(REL::RelocationID(159356, 2209355));
                    },
                    { "405741564157", "405741564157", "405741564157", "405741564157" },
                    "1*?BSFaceGenNiNode 3b 4b" },
                { "BSFaceGenUtils::UpdateBodyTintHelper",
                    [] {
                        return address(REL::RelocationID(825803, 2209372));
                    },
                    { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" },
                    "1?NiAVObject" },
                { "bhkCharRigidBodyController::AfterWholePhysicsUpdate",
                    [] {
                        return address(REL::RelocationID(1105281, 2278655));
                    },
                    { "488BC4564883EC70", "488BC4564883EC70", "488BC4564883EC70", "488BC4564883EC70" },
                    "0=bhkCharRigidBodyController" },
                { "bhkMultithreadedSystem::InitMTSystem",
                    [] {
                        return address(REL::RelocationID(1189995, 2278447));
                    },
                    { "488BC45355", "48895C2410", "48895C2410", "488BC45355" },
                    "0! 1! 2b" },
                { "bhkThreadMemorySource::ctor",
                    [] {
                        return address(REL::RelocationID(760285, 2281069));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! r!" },
                { "GameScript::PlayIdleAction",
                    [] {
                        return address(REL::RelocationID(1451490, 2251634));
                    },
                    { "488BC448895810", "48895C2408", "48895C2408", "488BC448895810" },
                    // 1.10.984 and 1.11.x take a native's own order, the VM and the stack first
                    REL::Module::IsNG() ? "0?BSScript::IVirtualMachine 2?Actor 3?BGSAction rb" : "0?Actor 1?BGSAction 2?TESObjectREFR 3?BSScript::IVirtualMachine rb" },
                { "PlayerCamera::UpdateCamera",
                    [] {
                        return address(REL::VariantID(779851, 2248327, 0x12CB4E0));
                    },
                    { "40534881EC80000000", "488BC4574881ECB0000000", "488BC4574881ECB0000000", "40534881EC80000000" },
                    "0=PlayerCamera" },
                { "BGSChargenUtils::ChangeSex",
                    [] {
                        return address(REL::VariantID(723837, 2227266, 0xCF3FD0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0!" },
                { "hclWorld::addClothJobs",
                    [] {
                        return address(REL::RelocationID(1469635, 2278751));
                    },
                    { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" },
                    "0=hclWorld x0",
                    re::WatchShape::ThreeIntsFloat },
                { "hkbAnimationBindingWithTriggers::ctor",
                    [] {
                        return address(REL::RelocationID(374483, 2260595));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=hkbAnimationBindingWithTriggers r?hkbAnimationBindingWithTriggers" },
                { "hkbBehaviorGraph::processEventlessGlobalTransitions",
                    [] {
                        return address(REL::RelocationID(919820, 2260478));
                    },
                    { "488BC448895010", "488BC448895010", "488BC448895010", "488BC448895010" },
                    "0=hkbBehaviorGraph 1!" },
                { "hkbContext::ctor",
                    [] {
                        return address(REL::RelocationID(1381136, 2258328));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0! 1?hkbCharacter 2?hkbPhysicsInterface" },
                { "hknpSolverBuildJacobianFromAtomsNotContact",
                    [] {
                        return address(REL::RelocationID(1425267, 2263389));
                    },
                    { "4C8BDC5556", "4C8BDC49894B08", "4C8BDC49894B08", "4C8BDC5556" },
                    "" },
                { "BSShaderAccumulator::ctorVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x281B790));
                    },
                    { "", "", "", "48895C2408" },
                    "0=BSShaderAccumulator r?BSShaderAccumulator" },
                { "BSShaderAccumulator::PassGroup::Clear",
                    [] {
                        return address(REL::VariantID(0, 0, 0x281ECB0));
                    },
                    { "", "", "", "48895C2408" },
                    "0!" },
                { "DrawWorld::AddVisibleDecal",
                    [] {
                        return address(REL::VariantID(165434, 2318386, 0x2846B10));
                    },
                    { "4889542410", "48894C2408", "48894C2408", "4889542410" },
                    "1?BSDeferredDecal::BSDFDecal" },
                { "DrawWorld::RenderDeferredDecals",
                    [] {
                        return address(REL::VariantID(223495, 2318310, 0x2845CC0));
                    },
                    { "488BC4895010", "488BC4895010", "488BC4895010", "488BC4895010" },
                    "0! 2b" },
                { "BSGraphics::Renderer::SetupDynamicTriShape",
                    [] {
                        return address(REL::VariantID(0, 0, 0x1DA7420));
                    },
                    { "", "", "", "405641564157" },
                    "0?BSDynamicTriShape" },
                { "BSGraphics::State::FindCameraStateData",
                    [] {
                        return address(REL::VariantID(279742, 0, 0x1DAAF30));
                    },
                    { "48895C2410", "", "", "48895C2410" },
                    "0! 1?NiCamera 2b" },
                { "nsPipboy_LocalMap::InitRenderer",
                    [] {
                        return address(REL::RelocationID(433445, 2224093));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0b" },
                { "Actor::DamageExternalLimb",
                    [] {
                        return address(REL::VariantID(1031548, 2219520, 0x9C35E0));
                    },
                    { "4055535657", "4C89442418", "4C89442418", "4055535657" },
                    "0=Actor 1! 2!" },
                { "Umbra::QueryExt::queryShadowCullerInternal",
                    [] {
                        return address(REL::RelocationID(507955, 2319587));
                    },
                    { "488BC45553", "488BC45553", "488BC45553", "488BC45553" },
                    "0! 4!" },
                { "BSCullingGroup::Reset",
                    [] {
                        return address(REL::RelocationID(1303801, 2275921));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0!" },
                { "BSCullingGroup::StartAdding",
                    [] {
                        return address(REL::RelocationID(1549363, 2317633));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1?NiCamera" },
                { "zlib::inflate",
                    [] {
                        return address(REL::RelocationID(224011, 2168026));
                    },
                    { "8954241048894C2408", "8954241048894C2408", "8954241048894C2408", "8954241048894C2408" },
                    "" },
                { "HUDQuickContainerDataModel::UpdateHUDModel",
                    [] {
                        return address(REL::VariantID(352670, 2221633, 0xA92290));
                    },
                    { "488BC45557", "4055535657", "4055535657", "4055535657" },
                    "0=HUDQuickContainerDataModel" },
                { "HUDRolloverModel::HasRolloverValue",
                    [] {
                        return address(REL::VariantID(428258, 0, 0xAC5C30));
                    },
                    { "48895C2408", "", "", "48895C2410" },
                    "rb" },
                { "HUDRolloverModel::IsRolloverWanted",
                    [] {
                        return address(REL::VariantID(0, 0, 0xAC7E10));
                    },
                    { "", "", "", "40534883EC20" },
                    "rb" },
                { "HUDRolloverModel::ShouldShowRollover",
                    [] {
                        return address(REL::VariantID(827607, 2222147, 0xAC7F60));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2410" },
                    "rb" },
                { "PlayerCharacter::SetupVRNodes",
                    [] {
                        return address(REL::VariantID(0, 0, 0xEF21A0));
                    },
                    { "", "", "", "488BC4554156" },
                    "0=PlayerCharacter" },
                { "ViewCasterBase::GetViewCasterData",
                    [] {
                        return address(REL::VariantID(1116441, 2219548, 0x9D0EA0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1!" },
                { "ScreenSplatter::Init",
                    [] {
                        return address(REL::VariantID(1212328, 2194784, 0x1F2980));
                    },
                    { "4C8BDC5356", "4C8BDC5356", "4C8BDC5356", "4C8BDC5356" },
                    "" },
                { "Workshop::UpdateForegroundReferenceJob",
                    [] {
                        return address(REL::VariantID(882546, 2194909, 0x202550));
                    },
                    { "40574883EC20", "40574883EC20", "40574883EC20", "40574883EC20" },
                    "0!" },
                { "Workshop::SetAdjustmentMode",
                    [] {
                        return address(REL::VariantID(58338, 2195143, 0x21ADE0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1b" },
                { "HUDEnemyHealthDisplayEvent::Send",
                    [] {
                        return address(REL::VariantID(0, 2220923, 0));
                    },
                    { "", "4889742410", "4889742410", "" },
                    "0!" },
                { "HUDEnemyHealthDisplayEvent::SendKeptValue",
                    [] {
                        return address(REL::VariantID(80907, 2221048, 0xA5FCF0));
                    },
                    { "48895C2408", "48897C2420", "48897C2420", "48895C2408" },
                    "" },
                { "nsPipboy_LocalMap::RenderLocalMap",
                    [] {
                        return address(REL::VariantID(1536138, 2224097, 0xB95150));
                    },
                    { "40574883EC20", "40554883EC20", "40554883EC20", "40574883EC20" },
                    "" },
                { "VATSMenuPrivate::VatsMenuObj::ExecuteCritical",
                    [] {
                        return address(REL::VariantID(811362, 2224752, 0xBEEDF0));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "" },
                    "0=VATSMenuPrivate::VatsMenuObj" },
                { "Actor::IsRagdollAtRest",
                    [] {
                        return address(REL::VariantID(1553593, 2230116, 0xDF5570));
                    },
                    { "4889742410", "4889742410", "4889742410", "4889742410" },
                    "0=Actor rb" },
                { "Actor::IsBlocking",
                    [] {
                        return address(REL::VariantID(652826, 2230405, 0xE09400));
                    },
                    { "4883EC28488B4148", "4883EC28488B4148", "4883EC28488B4148", "4883EC28488B4148" },
                    "0=Actor rb" },
                { "Actor::SetHitDirection",
                    [] {
                        return address(REL::VariantID(1374848, 2231138, 0xE52260));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=Actor 1?TESObjectREFR" },
                { "PlayerCharacter::UpdateHomingTargetActor",
                    [] {
                        return address(REL::VariantID(689133, 2233941, 0xF7A600));
                    },
                    { "40554883EC60", "40554883EC50", "40554883EC50", "40554883EC60" },
                    "0=PlayerCharacter" },
                { "PlayerCharacter::UpdateAutoAimActor",
                    [] {
                        return address(REL::VariantID(395197, 2233942, 0xF7A870));
                    },
                    { "405553564155", "405553564155", "405553564155", "405553564155" },
                    "0=PlayerCharacter x0 2b",
                    re::WatchShape::ThisFloatInts },
                { "GameScript::mem_ObjectReference_Say",
                    [] {
                        return address(REL::VariantID(19872, 2253528, 0x1493450));
                    },
                    { "4D8BD94D8BD0", "4D8BD94D8BD0", "4D8BD94D8BD0", "4D8BD94D8BD0" },
                    "0?BSScript::IVirtualMachine 2?TESObjectREFR 3?TESTopic 4?Actor 5b 6?TESObjectREFR" },
                { "BSGraphics::RenderTargetManager::UpdateDynamicResolution",
                    [] {
                        return address(REL::VariantID(1115215, 2277195, 0x1DBA040));
                    },
                    { "83B9B40F000000", "", "", "83B99016000000" },
                    "0! 1! 2! 3! 4!" },
                { "ShadowSceneNode::UpdateRoomAndPortalVisibility",
                    [] {
                        return address(REL::VariantID(759713, 2317489, 0x27EC780));
                    },
                    { "48895C2420", "48895C2420", "48895C2420", "48895C2420" },
                    "0=ShadowSceneNode 1?BSMultiBoundRoom 2?BSCullingProcess 3! 4b 5b" },
                { "ShadowSceneNode::BuildSharedCompoundFrustum",
                    [] {
                        return address(REL::VariantID(742952, 2317490, 0x27ED010));
                    },
                    { "4053555657", "4053555657", "4053555657", "4053555657" },
                    "0=ShadowSceneNode 1?BSCullingProcess 2?BSPortal" },
                { "DrawWorld::ClearDrawnMarks",
                    [] {
                        return address(REL::VariantID(1248183, 2318369, 0x284F210));
                    },
                    { "4533C9418BC1", "4533C9418BC1", "4533C9418BC1", "4533C9418BC1" },
                    "" },
                { "Workshop::GroundInfo::ClampToGround",
                    [] {
                        return address(REL::VariantID(1215825, 2195553, 0x250DD0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1! 2! 3b rb" },
                { "GetWeaponAttackActionPoints",
                    [] {
                        return address(REL::VariantID(85995, 2209661, 0x6874C0));
                    },
                    { "40534883EC30", "40534883EC30", "40534883EC30", "40534883EC30" },
                    "0! 1b 2b x0",
                    re::WatchShape::FloatResult },
                { "VATSCamera::BaseCamera::Update",
                    [] {
                        return address(REL::VariantID(1013966, 2214907, 0x82E0A0));
                    },
                    { "488BC448895810", "488BC448895810", "488BC448895810", "488BC448895810" },
                    "0! x0",
                    re::WatchShape::ThisFloatInts },
                { "ViewCaster::UpdatePickRef",
                    [] {
                        return address(REL::VariantID(795749, 2219554, 0));
                    },
                    { "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20", "" },
                    "0! 1?bhkWorld 2! 3!" },
                { "Interface3D::Renderer::Reset",
                    [] {
                        return address(REL::VariantID(445986, 2222564, 0xB02980));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0!" },
                { "Interface3D::Renderer::ClearShapePasses",
                    [] {
                        return address(REL::VariantID(659185, 2222577, 0xB04BC0));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0!" },
                { "SPECIALMenu::OnVirtualKeyboardCancel",
                    [] {
                        return address(REL::VariantID(1514457, 2223009, 0xBCA080));
                    },
                    { "40534883EC60", "", "", "40534883EC60" },
                    "0=SPECIALMenu" },
                { "ScopeMenu::SetFadeState",
                    [] {
                        return address(REL::VariantID(1347295, 2224485, 0xBC8F50));
                    },
                    { "40534883EC50", "48895C2420", "48895C2420", "40534883EC30" },
                    "" },
                { "VATSMenuPrivate::GetNumVATSRoundsToFire",
                    [] {
                        return address(REL::VariantID(1076921, 2224734, 0x1068470));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0!" },
                { "VATSMenuPrivate::GameState::ChangeState",
                    [] {
                        return address(REL::VariantID(358301, 2224736, 0xBEC9E0));
                    },
                    { "48895C2420", "48895C2410", "48895C2410", "48895C2420" },
                    "0!" },
                { "VATSMenuPrivate::VatsMenuObj::SetMenuState",
                    [] {
                        return address(REL::VariantID(1368828, 2224745, 0xBEE780));
                    },
                    { "48894C2408", "488BC45556", "488BC45556", "4056574883EC48" },
                    "0=VATSMenuPrivate::VatsMenuObj" },
                { "VATSMenuPrivate::VatsMenuObj::SelectPart",
                    [] {
                        return address(REL::VariantID(1376525, 2224746, 0xBEEBA0));
                    },
                    { "488BC45356", "48895C2418", "48895C2418", "405356574883EC20" },
                    "0=VATSMenuPrivate::VatsMenuObj" },
                { "VATSMenuPrivate::VatsMenuObj::CycleTarget",
                    [] {
                        return address(REL::VariantID(292739, 2224750, 0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "" },
                    "0=VATSMenuPrivate::VatsMenuObj 1b" },
                { "VATSMenuPrivate::VatsMenuObj::UpdateTargets",
                    [] {
                        return address(REL::VariantID(248713, 2224763, 0xBEF810));
                    },
                    { "4056574883EC48", "4889742420", "4889742420", "40555357488DAC2430FEFFFF" },
                    "0=VATSMenuPrivate::VatsMenuObj x0",
                    re::WatchShape::ThisFloatInts },
                { "VATSMenuPrivate::VatsMenuObj::SelectTarget",
                    [] {
                        return address(REL::VariantID(470131, 2224767, 0));
                    },
                    { "488BC45556", "488BC448894808", "488BC448894808", "" },
                    "0=VATSMenuPrivate::VatsMenuObj" },
                { "VATSMenuPrivate::VatsMenuObj::UpdateState",
                    [] {
                        return address(REL::VariantID(343428, 2224771, 0xBF1060));
                    },
                    { "488BC45553", "488BC45553", "488BC45553", "48895C2408" },
                    "0=VATSMenuPrivate::VatsMenuObj x0",
                    re::WatchShape::ThisFloatInts },
                { "PlayerCharacter::UpdateCamera",
                    [] {
                        return address(REL::VariantID(775548, 2232922, 0xF07720));
                    },
                    { "40574883EC60", "4053574883EC58", "4053574883EC58", "405356574883EC50" },
                    "0=PlayerCharacter" },
                { "PlayerCharacter::UpdatePickRef",
                    [] {
                        return address(REL::VariantID(37890, 2233116, 0xF210E0));
                    },
                    { "488BC45556", "4055535657", "4055535657", "405557488D6C24E8" },
                    "0=PlayerCharacter" },
                { "AttackBlockHandler::HandleAimPress",
                    [] {
                        return address(REL::VariantID(199244, 2234843, 0xFC4660));
                    },
                    { "40534883EC30", "40534883EC30", "40534883EC30", "40534883EC30" },
                    "" },
                { "AttackBlockHandler::HandlePowerAttacks",
                    [] {
                        return address(REL::VariantID(659734, 2234895, 0xFCB060));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=AttackBlockHandler x0",
                    re::WatchShape::ThisFloatInts },
                { "VATS::GetUpdateMult",
                    [] {
                        return address(REL::VariantID(819285, 2237204, 0x1067470));
                    },
                    { "", "405541544156", "405541544156", "4C8BC14885D2" },
                    "0=VATS 1?TESObjectREFR x0",
                    re::WatchShape::FloatResult },
                { "VATS::IncreaseCriticalCharge",
                    [] {
                        return address(REL::VariantID(197436, 2237284, 0));
                    },
                    { "488BC448895810", "488BC448895810", "488BC448895810", "" },
                    "" },
                { "VATS::IncreaseCriticalChargeVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x106B0D0));
                    },
                    { "", "", "", "488BC448895810" },
                    "0!" },
                { "VATSCameraContext::UpdateCamera",
                    [] {
                        return address(REL::VariantID(1311933, 2237308, 0));
                    },
                    { "488BC4554156", "488BC44C894820", "488BC44C894820", "" },
                    "0! 1! 2*?Actor 3*?TESObjectREFR 4f 5f 6*?Projectile 7*?Projectile" },
                { "GameScript::mem_Actor_EvaluatePackage",
                    [] {
                        return address(REL::VariantID(0, 2251587, 0));
                    },
                    { "", "41F7401020080000", "41F7401020080000", "" },
                    "0?BSScript::IVirtualMachine 2?Actor 3b" },
                { "GameScript::mem_Actor_SendAssaultAlarm",
                    [] {
                        return address(REL::VariantID(308040, 2251635, 0x140F250));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0?BSScript::IVirtualMachine 2?Actor" },
                { "GameScript::mem_Actor_StopCombatAlarm",
                    [] {
                        return address(REL::VariantID(0, 2251667, 0));
                    },
                    { "", "40534883EC20", "40534883EC20", "" },
                    "0?BSScript::IVirtualMachine 2?Actor" },
                { "GameScript::mem_Actor_IsPlayerTeammate",
                    [] {
                        return address(REL::VariantID(0, 2251864, 0));
                    },
                    { "", "418B80D0020000", "418B80D0020000", "" },
                    "0?BSScript::IVirtualMachine 2?Actor rb" },
                { "Rumble::ModifyContinuous",
                    [] {
                        return address(REL::VariantID(1205875, 2268320, 0x1BB2430));
                    },
                    { "40534883EC30", "41564883EC30", "41564883EC30", "40534883EC30" },
                    "x0",
                    re::WatchShape::ThisFloatInts },
                { "BSGraphics::Utility::PackDynamicParticleData",
                    [] {
                        return address(REL::VariantID(854665, 2277107, 0x1DACD00));
                    },
                    { "488BC4894808", "488BC45556", "488BC45556", "488BC4894808" },
                    "1?NiParticles" },
                { "BSPrecomputedVisibility::MultiCellVisibilityData::LaunchQuery",
                    [] {
                        return address(REL::VariantID(1276848, 2317367, 0x277CDB0));
                    },
                    { "48895C2418", "4889542410", "4889542410", "48895C2418" },
                    "0! 1?NiCamera" },
                { "BSPrecomputedVisibility::BackgroundQuery::Run",
                    [] {
                        return address(REL::VariantID(868835, 2317385, 0x27871A0));
                    },
                    { "40534881ECD0000000", "40534881ECD0000000", "40534881ECD0000000", "40534881ECD0000000" },
                    "" },
                { "BSPrecomputedVisibility::BackgroundQuery::dtor",
                    [] {
                        return address(REL::VariantID(1396211, 2317433, 0x27854D0));
                    },
                    { "48895C2420", "48896C2420", "48896C2420", "48895C2420" },
                    "0!" },
                { "BSShaderAccumulator::RenderAlphaGeometry",
                    [] {
                        return address(REL::VariantID(1445970, 2317903, 0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "" },
                    "0=BSShaderAccumulator" },
                { "Umbra::CameraTransform::ctor",
                    [] {
                        return address(REL::VariantID(66055, 2319545, 0x28DF490));
                    },
                    { "40534883EC30", "40534883EC20", "40534883EC20", "40534883EC30" },
                    "0!" },
                { "Umbra::OcclusionBuffer::ctor",
                    [] {
                        return address(REL::VariantID(844204, 2319557, 0x28E0420));
                    },
                    { "40534883EC30", "48895C2408", "48895C2408", "40534883EC30" },
                    "0!" },
                { "Umbra::Query::ctor",
                    [] {
                        return address(REL::VariantID(0, 2319564, 0));
                    },
                    { "", "40534883EC20", "40534883EC20", "" },
                    "0!" },
                { "Umbra::ReceiverMask::AddReceiver",
                    [] {
                        return address(REL::VariantID(0, 2319582, 0));
                    },
                    { "", "48894C2408", "48894C2408", "" },
                    "0! 1! 2! rb" },
                { "VATSMenuPrivate::VatsMenuObj::SelectTargetVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0xBF0570));
                    },
                    { "", "", "", "4889542410" },
                    "0=VATSMenuPrivate::VatsMenuObj 1*?TESObjectREFR" },
                { "Workshop::GetSnappedReferenceAE",
                    [] {
                        return address(REL::VariantID(0, 2195571, 0));
                    },
                    { "", "488BC44C894018", "488BC44C894018", "" },
                    "0?TESObjectREFR 1! 2?bhkWorld 3! 4f r?TESObjectREFR" },
                { "Workshop::RecipeBuildCount::Count",
                    [] {
                        return address(REL::VariantID(438214, 0, 0x20F6C0));
                    },
                    { "48895C2410", "", "", "48895C2410" },
                    "0! 1?TESForm rb" },
                { "Workshop::GetRecipeBuildCount",
                    [] {
                        return address(REL::VariantID(0, 2195563, 0));
                    },
                    { "", "4C894C2420", "4C894C2420", "" },
                    "0?BGSConstructibleObject 2b 3! rb" },
                { "TESDataHandler::ArchiveRegistrationListener::AddArchive",
                    [] {
                        return address(REL::VariantID(0, 2192371, 0));
                    },
                    { "", "48895C2410", "48895C2410", "" },
                    "1n 2! rb" },
                { "BSResource::Archive2::Manager::ctor",
                    [] {
                        return address(REL::VariantID(0, 2269342, 0));
                    },
                    { "", "48895C2418", "48895C2418", "" },
                    "0!" },
                { "BSPreCulledObjects::Get3DForID",
                    [] {
                        return address(REL::VariantID(1087700, 2317330, 0x27E0980));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "40534883EC20" },
                    "r?NiAVObject" },
                { "TaskQueueInterface::QueueCullPlayer3D",
                    [] {
                        return address(REL::VariantID(1548154, 2229282, 0xDAE9F0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1b 2b" },
                { "BSPathManager::QInstance",
                    [] {
                        return address(REL::RelocationID(1381662, 2188695));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "" },
                { "Workshop::RegisterForPrimaryPickRefChangeEventVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x203970));
                    },
                    { "", "", "", "40534883EC20" },
                    "" },
                { "Workshop::UnregisterForPrimaryPickRefChangeEventVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x2039A0));
                    },
                    { "", "", "", "40534883EC20" },
                    "" },
                { "BGSAIOperationsMeter::CheckPermissionForUpdateDetection",
                    [] {
                        return address(REL::VariantID(115493, 2209760, 0x691080));
                    },
                    { "8B513039512C", "8B413039412C", "8B413039412C", "8B513039512C" },
                    "0! rb" },
                { "BGSAIOperationsMeter::NewFrame",
                    [] {
                        return address(REL::RelocationID(129252, 2209753));
                    },
                    { "8B5104395118", "8B5104395118", "8B5104395118", "8B5104395118" },
                    "0!" },
                { "BGSAIWorldLocationRefRadius::ctor",
                    [] {
                        return address(REL::RelocationID(964254, 2188379));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BGSAIWorldLocationRefRadius 1*?TESObjectREFR x0 x1 r?BGSAIWorldLocationRefRadius",
                    re::WatchShape::ThisIntTwoFloats },
                { "BGSAnimationSubGraphDataSingleton::RetrieveSubGraphData",
                    [] {
                        return address(REL::RelocationID(1291992, 2188860));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 2! 3n 4! rb" },
                { "BGSAnimationSystemUtils::GatherAnimationSubGraph",
                    [] {
                        return address(REL::RelocationID(516584, 2236384));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=Actor 1! 2! 3!" },
                { "BGSAnimationSystemUtils::ReleaseSubGraph",
                    [] {
                        return address(REL::RelocationID(143557, 2236386));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=Actor 1! 2b" },
                { "BGSAutoWater::GenerateMultibounds",
                    [] {
                        return address(REL::RelocationID(442274, 2213814));
                    },
                    { "48895C2420", "4055534156", "4055534156", "48895C2420" },
                    "0! 1?TESObjectCELL" },
                { "BGSCharacterTint::Entries::SetEntryData",
                    [] {
                        return address(REL::RelocationID(1092649, 2196512));
                    },
                    { "4C8BDC5355", "405741544155", "405741544155", "4C8BDC5355" },
                    "0! 1! x0",
                    re::WatchShape::ThreeIntsFloat },
                { "BGSChargenUtils::DoUpdate",
                    [] {
                        return address(REL::RelocationID(32312, 2227340));
                    },
                    { "40534883EC70", "40554883EC60", "40554883EC60", "40534883EC70" },
                    "0!" },
                { "BGSChargenUtils::Initialize",
                    [] {
                        return address(REL::RelocationID(891619, 2227262));
                    },
                    { "4489442418", "4489442418", "4489442418", "4489442418" },
                    "0! 1?TESObjectREFR" },
                { "BGSDecalManager::RemoveAllPermanentDecals",
                    [] {
                        return address(REL::RelocationID(765386, 0));
                    },
                    { "48895C2418", "", "", "48895C2418" },
                    "0!" },
                { "BGSDismembermentManager::DoCut",
                    [] {
                        return address(REL::RelocationID(1477377, 2196669));
                    },
                    { "4055535657", "4055535657", "4055535657", "4055535657" },
                    "0! 1! 2*?NiNode rb" },
                { "BGSFootIkRaycastInterfaceDB::ctor",
                    [] {
                        return address(REL::VariantID(1220813, 2214351, 0x7F7EC0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BGSFootIkRaycastInterfaceDB r?BGSFootIkRaycastInterfaceDB" },
                { "BGSGrassManager::AddCellGrass",
                    [] {
                        return address(REL::RelocationID(171173, 2193854));
                    },
                    { "4C8BDC4D894318", "4C8BDC4D894318", "4C8BDC4D894318", "4C8BDC4D894318" },
                    "0! 1=TESObjectCELL" },
                { "BGSGrassManager::CreateGrass",
                    [] {
                        return address(REL::RelocationID(583964, 2193864));
                    },
                    { "4C8BDC5553", "4C8BDC5553", "4C8BDC5553", "4C8BDC5553" },
                    "0! 1!" },
                { "BGSGrassManager::LoadGrassType",
                    [] {
                        return address(REL::RelocationID(273529, 2193866));
                    },
                    { "44894C2420", "44894C2420", "44894C2420", "44894C2420" },
                    "0! 4! 5n r?BSInstanceTriShape" },
                { "BGSGrassManager::RemoveCellGrass",
                    [] {
                        return address(REL::RelocationID(334567, 2193857));
                    },
                    { "4889542410", "488BC448895010", "488BC448895010", "4889542410" },
                    "0! 1=TESObjectCELL" },
                { "BGSImpactData::CalculateOrientationVector",
                    [] {
                        return address(REL::RelocationID(1081454, 0));
                    },
                    { "4883EC1885C9", "", "", "4883EC1885C9" },
                    "1! 2! 3b 4!" },
                { "BGSInventoryItem::GetStackAt",
                    [] {
                        return address(REL::RelocationID(1398059, 2194108));
                    },
                    { "488B41084885C0", "488B41084885C0", "488B41084885C0", "488B41084885C0" },
                    "0! r?BGSInventoryItem::Stack" },
                { "BGSInventoryItem::SumStackCounts",
                    [] {
                        return address(REL::RelocationID(1196488, 2194071));
                    },
                    { "488B490833C0", "488B490833C0", "488B490833C0", "488B490833C0" },
                    "0!" },
                { "BGSKeyword::GetIndexForTypedKeyword",
                    [] {
                        return address(REL::RelocationID(607433, 2206422));
                    },
                    { "48895C2408", "40578D42FF", "40578D42FF", "48895C2408" },
                    "0?BGSKeyword" },
                { "BGSMod::Attachment::Mod::GetModAssociationArray",
                    [] {
                        return address(REL::RelocationID(698469, 2197534));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=BGSMod::Attachment::Mod" },
                { "BGSMod::Property::Mod::ClearData",
                    [] {
                        return address(REL::RelocationID(122164, 2197643));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0!" },
                { "BGSObjectInstanceExtra::Attach3D",
                    [] {
                        return address(REL::RelocationID(808188, 0));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0=BGSObjectInstanceExtra 1!" },
                { "BGSObjectVisibilityManager::ctor",
                    [] {
                        return address(REL::VariantID(584591, 2194267, 0x1C08B0));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=BGSObjectVisibilityManager r?BGSObjectVisibilityManager" },
                { "BGSPickPocket::ctor",
                    [] {
                        return address(REL::RelocationID(601363, 2214046));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1?TESObjectREFR" },
                { "BGSPlayerMusicChanger::Revert",
                    [] {
                        return address(REL::RelocationID(482479, 2232684));
                    },
                    { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" },
                    "0=BGSPlayerMusicChanger" },
                { "BGSSaveLoadGame::DeleteForm",
                    [] {
                        return address(REL::RelocationID(999620, 2227909));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1?TESForm" },
                { "BGSSaveLoadGame::InitForms",
                    [] {
                        return address(REL::RelocationID(1370961, 2227888));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1b" },
                { "BGSSaveLoadGame::CheckInitialData",
                    [] {
                        return address(REL::VariantID(244754, 2227923, 0xD29120));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0!" },
                { "BGSSaveLoadInitialData::SaveInitialData",
                    [] {
                        return address(REL::RelocationID(662910, 2228015));
                    },
                    { "4489442418", "4055535657", "4055535657", "4489442418" },
                    "0?BGSSaveFormBuffer 1?TESForm" },
                { "BGSScene::ComputeSceneActorFlagValue",
                    [] {
                        return address(REL::RelocationID(55778, 2206828));
                    },
                    { "48895C2408", "48895C2418", "48895C2418", "48895C2408" },
                    "0=BGSScene 1?TESObjectREFR rb" },
                { "BGSScene::GetSceneProgressionType",
                    [] {
                        return address(REL::RelocationID(269995, 2206823));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BGSScene" },
                { "BGSStoryTeller::AddQuestToTopicArrays",
                    [] {
                        return address(REL::RelocationID(172929, 2214221));
                    },
                    { "48895C2408", "48895C2410", "48895C2410", "48895C2408" },
                    "0! 1=TESQuest" },
                { "BGSSynchronizedAnimationInstance::AddCharacter",
                    [] {
                        return address(REL::RelocationID(537664, 2214402));
                    },
                    { "4889742418", "4889542410", "4889542410", "4889742418" },
                    "0=BGSSynchronizedAnimationInstance 1! 2n rb" },
                { "BGSSynchronizedAnimationManager::EvaluateAction",
                    [] {
                        return address(REL::RelocationID(666374, 2214431));
                    },
                    { "4C89442418", "4C89442418", "4C89442418", "4C89442418" },
                    "0=BGSSynchronizedAnimationManager 1=BGSActionData 2! rb" },
                { "BGSTerrainNode::CheckIntersectsLoadedRange",
                    [] {
                        return address(REL::RelocationID(663765, 2213659));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0!" },
                { "BSAnimationGraphManager::Activate",
                    [] {
                        return address(REL::RelocationID(950096, 0));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0! rb" },
                { "BGSDismembermentManager::QueueDismemberment",
                    [] {
                        return address(REL::RelocationID(102565, 0));
                    },
                    { "83BA8C0000000F", "", "", "83BA8C0000000F" },
                    "0! 1!" },
                { "BSAudioManager::AcquireMessage",
                    [] {
                        return address(REL::RelocationID(358552, 2267191));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 5?NiAVObject 6!" },
                { "BSAudioManager::ClearMaps",
                    [] {
                        return address(REL::RelocationID(583644, 2267194));
                    },
                    { "48895C2418", "48895C2410", "48895C2410", "48895C2418" },
                    "0!" },
                { "BSAudioManager::GetSoundType",
                    [] {
                        return address(REL::RelocationID(55579, 2267124));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0!" },
                { "BSAudioManager::Initialize",
                    [] {
                        return address(REL::RelocationID(40086, 2267098));
                    },
                    { "4053555657", "48895C2418", "48895C2418", "4053555657" },
                    "0! 1!" },
                { "BSAudioManager::Shutdown",
                    [] {
                        return address(REL::VariantID(64750, 2267099, 0x1B4CB10));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0!" },
                { "BSAudioManagerThread::ThreadProc",
                    [] {
                        return address(REL::VariantID(225971, 2267207, 0x1B56A70));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=BSAudioManagerThread" },
                { "BSBatchRenderer::RenderBatches",
                    [] {
                        return address(REL::VariantID(1083446, 2318697, 0));
                    },
                    { "44894C2420", "4C8BDC45894B20", "4C8BDC45894B20", "" },
                    "0=BSBatchRenderer 2b" },
                { "BSBatchRenderer::RenderBatchesInOrder",
                    [] {
                        return address(REL::VariantID(1242640, 2318698, 0));
                    },
                    { "488BC4895010", "48895C2418", "48895C2418", "" },
                    "0=BSBatchRenderer 2b" },
                { "BSBatchRenderer::RenderPassImpl",
                    [] {
                        return address(REL::VariantID(1543785, 2318710, 0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "" },
                    "3b" },
                { "BSClothExtraData::SetSettleOnTransitionToSim",
                    [] {
                        return address(REL::RelocationID(638869, 0));
                    },
                    { "4533C0440FB6CA", "", "", "4533C0440FB6CA" },
                    "0=BSClothExtraData 1b" },
                { "BSCompoundFrustum::SetCamera",
                    [] {
                        return address(REL::RelocationID(645668, 2276370));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1?NiCamera" },
                { "BSComputeShader::LoadTechniquesFromStream",
                    [] {
                        return address(REL::RelocationID(166975, 2319682));
                    },
                    { "488BC44154", "488BC45556", "488BC45556", "488BC44154" },
                    "0=BSComputeShader 1?BSIStream" },
                { "BSCuller::ProcessVectorFrustum",
                    [] {
                        return address(REL::RelocationID(1527196, 2275911));
                    },
                    { "488BC44881EC88020000", "4C8BDC55498DABC8FEFFFF", "4C8BDC55498DABC8FEFFFF", "488BC44881EC88020000" },
                    "0! 1b" },
                { "BSCullingGroup::AddP1FadeNode",
                    [] {
                        return address(REL::RelocationID(166850, 2275956));
                    },
                    { "48895C2408", "48895C2410", "48895C2410", "48895C2408" },
                    "0! 1?BSFadeNode" },
                { "BSCullingGroup::Process",
                    [] {
                        return address(REL::RelocationID(1147875, 2275918));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0! 1b" },
                { "BSCullingGroup::SetCamera",
                    [] {
                        return address(REL::RelocationID(260488, 2319330));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1?NiCamera" },
                { "BSCullingGroup::SetCompoundFrustum",
                    [] {
                        return address(REL::VariantID(158202, 0, 0x2864660));
                    },
                    { "4055488BEC", "", "", "4055488BEC" },
                    "0!" },
                { "BSD3DResourceCreator::AddBufferToCreate",
                    [] {
                        return address(REL::RelocationID(604491, 2277417));
                    },
                    { "48895C2408", "405741544155", "405741544155", "48895C2408" },
                    "0=BSD3DResourceCreator 1!" },
                { "BSD3DResourceCreator::AddSRVToCreate",
                    [] {
                        return address(REL::RelocationID(788160, 2277422));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSD3DResourceCreator" },
                { "BSD3DResourceCreator::CreateBufferRequested",
                    [] {
                        return address(REL::VariantID(1579954, 2277441, 0x1DD4050));
                    },
                    { "40564883EC50", "40564883EC50", "40564883EC50", "40564883EC50" },
                    "0=BSD3DResourceCreator 1!" },
                { "BSD3DResourceCreator::CreateSRVRequested",
                    [] {
                        return address(REL::VariantID(858265, 2277448, 0x1DD4980));
                    },
                    { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" },
                    "0=BSD3DResourceCreator" },
                { "BSD3DResourceCreator::Flush",
                    [] {
                        return address(REL::RelocationID(1210092, 2277436));
                    },
                    { "4C8D8930910900", "4C8D8930910900", "4C8D8930910900", "4C8D89708C0900" },
                    "0=BSD3DResourceCreator" },
                { "BSD3DResourceCreator::FrameUpdate",
                    [] {
                        return address(REL::VariantID(1130247, 2277435, 0x1DD3A90));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSD3DResourceCreator" },
                { "BSD3DResourceCreator::ReleaseBufferRequested",
                    [] {
                        return address(REL::RelocationID(1283253, 2277450));
                    },
                    { "48895C2408", "405741544155", "405741544155", "48895C2408" },
                    "0=BSD3DResourceCreator" },
                { "BSDeferredDecal::BSDFDecal::ctor",
                    [] {
                        return address(REL::RelocationID(186253, 2317450));
                    },
                    { "488BC45357", "488BC45357", "488BC45357", "488BC45357" },
                    "0=BSDeferredDecal::BSDFDecal 1! 2! 3! r?BSDeferredDecal::BSDFDecal" },
                { "BSDismember::GetReferencePoseForBone",
                    [] {
                        return address(REL::RelocationID(376742, 0));
                    },
                    { "48896C2418", "", "", "48896C2418" },
                    "0?TESRace 1n 2! rb" },
                { "BSDistantObjectInstanceRenderer::QInstance",
                    [] {
                        return address(REL::RelocationID(1094113, 2194712));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "" },
                { "BSDistantObjectInstanceRenderer::Render",
                    [] {
                        return address(REL::VariantID(148163, 2317917, 0));
                    },
                    { "41574883EC60", "41574883EC60", "41574883EC60", "" },
                    "0!" },
                { "BSEffectShaderMaterial::LoadTextures",
                    [] {
                        return address(REL::RelocationID(1047095, 2318776));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=BSEffectShaderMaterial 1b" },
                { "BSFaceGenManager::RefreshMeshFromBaseMorphExtraData",
                    [] {
                        return address(REL::RelocationID(775390, 2209300));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "1?BSTriShape" },
                { "BSFaceGenManager::OnFinishUpdateCustomization",
                    [] {
                        return address(REL::RelocationID(1215801, 2209318));
                    },
                    { "40574883EC40", "40574883EC40", "40574883EC40", "40574883EC40" },
                    "1!" },
                { "BSFaceGenManager::PreLoadPresetsTextures",
                    [] {
                        return address(REL::RelocationID(988899, 2209298));
                    },
                    { "48895C2408", "48895C2420", "48895C2420", "48895C2408" },
                    "0! 1!" },
                { "BSFaceGenManager::QueueCustomizationTexturesForNPC",
                    [] {
                        return address(REL::RelocationID(1336045, 2209317));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 2?NiAVObject 3b 4b 5?BSFaceGenPendingHeadData" },
                { "BSFaceGenManager::QueueCustomizationTexturesForNPC (2)",
                    [] {
                        return address(REL::RelocationID(47366, 2209315));
                    },
                    { "4883EC58488B8424A0000000", "4883EC58488B8424A0000000", "4883EC58488B8424A0000000", "4883EC58488B8424A0000000" },
                    "0! 2?NiAVObject 3b 4b" },
                { "BSFaceGenManager::QueueHeadParts",
                    [] {
                        return address(REL::RelocationID(1211128, 2209307));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "3?QueuedFile" },
                { "BSFaceGenUtils::PickFaceRegion",
                    [] {
                        return address(REL::RelocationID(803970, 2209550));
                    },
                    { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" },
                    "0?TESObjectREFR 1! 2! 3! 4! 6b" },
                { "BSFaceGenUtils::PrepareHeadPart",
                    [] {
                        return address(REL::RelocationID(840416, 2209534));
                    },
                    { "48894C2408", "48894C2408", "48894C2408", "48894C2408" },
                    "0?BSFaceGenNiNode 1?BGSHeadPart 3b" },
                { "BSFadeNode::ComputeFadeAmount",
                    [] {
                        return address(REL::RelocationID(1040250, 2316481));
                    },
                    { "0FB6811C010000", "0FB6811C010000", "0FB6811C010000", "40534883EC30" },
                    "0=BSFadeNode 1! 2! x0",
                    re::WatchShape::FloatResult },
                { "BSFadeNode::UpdateFadeAmount",
                    [] {
                        return address(REL::VariantID(928617, 2316463, 0x27A8650));
                    },
                    { "40534883EC50", "40534883EC50", "40534883EC50", "40534883EC50" },
                    "0=BSFadeNode x0 2! rb",
                    re::WatchShape::ThisFloatInts },
                { "BSFile::PageCache::PrefetchAt",
                    [] {
                        return address(REL::RelocationID(491130, 2268930));
                    },
                    { "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20" },
                    "0! 1! 3!" },
                { "BSFlattenedBoneTree::ConvertNodeTree",
                    [] {
                        return address(REL::RelocationID(633230, 2270063));
                    },
                    { "40554157488D6C24B8", "48894C2408", "48894C2408", "40554157488D6C24B8" },
                    "0! r?NiAVObject" },
                { "BSGameSound::Stop",
                    [] {
                        return address(REL::RelocationID(872335, 2267467));
                    },
                    { "488B0181A198000000FFDFFFFF", "488B0181A198000000FFDFFFFF", "488B0181A198000000FFDFFFFF", "488B0181A198000000FFDFFFFF" },
                    "0=BSGameSound 1b" },
                { "BSGeometry::AttachProperty",
                    [] {
                        return address(REL::RelocationID(940139, 0));
                    },
                    { "48895C2410", "", "", "48895C2410" },
                    "0=BSGeometry 1?NiShadeProperty" },
                { "BSGeometry::QShaderProperty",
                    [] {
                        return address(REL::RelocationID(1286348, 0));
                    },
                    { "488B8138010000", "", "", "488B8178010000" },
                    "0=BSGeometry r?NiShadeProperty" },
                { "BSGraphics::CreateRasterStateObjects",
                    [] {
                        return address(REL::RelocationID(286739, 2277495));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "" },
                { "BSMTAManager::RegisterObjects",
                    [] {
                        return address(REL::RelocationID(883019, 2318478));
                    },
                    { "48895C2410", "405341544155", "405341544155", "48895C2418" },
                    "0!" },
                { "BSAudioManager::ComposeMessage",
                    [] {
                        return address(REL::RelocationID(1242221, 2267167));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 5?NiAVObject 6!" },
                { "BSClothUtils::CreateClothFor3d",
                    [] {
                        return address(REL::RelocationID(1322043, 2278338));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=NiAVObject 2! 3?NiAVObject r?BSClothExtraData" },
                { "BSDFCompositeShaderEnvmapAccumulator::AssignUsedTexture",
                    [] {
                        return address(REL::VariantID(1396762, 2318986, 0x28B5330));
                    },
                    { "40534883EC20", "40574883EC20", "40574883EC20", "40534883EC20" },
                    "" },
                { "BSDFCompositeShaderEnvmapAccumulator::CopyPendingTexturesToArray",
                    [] {
                        return address(REL::VariantID(412278, 2318987, 0x28B54A0));
                    },
                    { "40564883EC20", "40564883EC20", "40564883EC20", "40564883EC20" },
                    "" },
                { "BSDFCompositeShader::SetupDecalGeometry",
                    [] {
                        return address(REL::VariantID(1107481, 2318629, 0));
                    },
                    { "48894C2408", "48894C2408", "48894C2408", "" },
                    "0=BSDFCompositeShader 1?BSDeferredDecal::BSDFDecal 3b" },
                { "BSDFLightShader::SetupPointLightGeometry",
                    [] {
                        return address(REL::VariantID(212931, 2319153, 0));
                    },
                    { "44884C2420", "44884C2420", "44884C2420", "" },
                    "0=BSDFLightShader 1?BSLight 3b rb" },
                { "BSDFPrePassShader::CreateCommandBuffer",
                    [] {
                        return address(REL::VariantID(1285447, 2318501, 0));
                    },
                    { "4889542410", "4889542410", "4889542410", "" },
                    "0=BSDFPrePassShader" },
                { "BSUtilityShader::CreateCommandBuffer",
                    [] {
                        return address(REL::VariantID(768994, 2319078, 0));
                    },
                    { "4889542410", "48895C2408", "48895C2408", "" },
                    "0=BSUtilityShader" },
                { "BSGraphics::Renderer::CleanupCommandBuffer",
                    [] {
                        return address(REL::VariantID(1544902, 2276988, 0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "" },
                    "0!" },
                { "BSGraphics::Renderer::ProcessCommandBuffer",
                    [] {
                        return address(REL::VariantID(673619, 2276979, 0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "" },
                    "" },
                { "BSShader::BuildCommandBuffer",
                    [] {
                        return address(REL::VariantID(833764, 2318870, 0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "" },
                    "" },
                { "BSDFTiledLighting::UpdateLightListTiledPackingCallback",
                    [] {
                        return address(REL::VariantID(999390, 2317525, 0x27EE6C0));
                    },
                    { "405741544157", "405741544157", "405741544157", "405341544157" },
                    "1*?BSLight 2!" },
                { "BSFaceGenUtils::BuildHeadNodeForNPC",
                    [] {
                        return address(REL::RelocationID(615787, 2209533));
                    },
                    { "48894C2408", "48894C2408", "48894C2408", "48894C2408" },
                    "1*?BSFaceGenNiNode 2! rb" },
                { "BSGFxShaderFXTarget::GetColorBoundRects",
                    [] {
                        return address(REL::RelocationID(1539756, 2287035));
                    },
                    { "48896C2418", "48895C2418", "48895C2418", "48896C2418" },
                    "0=BSGFxShaderFXTarget 1!" },
                { "BSGraphics::Renderer::CopyTexturesOffline",
                    [] {
                        return address(REL::VariantID(44671, 2276941, 0x1D929A0));
                    },
                    { "4889542410", "", "", "4889542410" },
                    "0!" },
                { "BSMeshCombiner::AddTriShape",
                    [] {
                        return address(REL::RelocationID(797154, 2318102));
                    },
                    { "488BC46644894820", "488BC46644894820", "488BC46644894820", "488BC46644894820" },
                    "0! 1?BSTriShape 2b 6?BSLeafAnimNode" },
                { "BSMeshCombiner::DoCombine",
                    [] {
                        return address(REL::RelocationID(635091, 2318105));
                    },
                    { "4889742418", "4056574154", "4056574154", "4889742418" },
                    "0! r?NiAVObject" },
                { "BSMeshCombiner::MaterialsCompatible",
                    [] {
                        return address(REL::RelocationID(1546307, 0));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0?BSTriShape 1?BSTriShape rb" },
                { "BSModelDB::QueuedHandles::AddRequest",
                    [] {
                        return address(REL::RelocationID(1436314, 2275160));
                    },
                    { "488BC44C894018", "488BC45557", "488BC45557", "488BC44C894018" },
                    "0=BSModelDB::QueuedHandles 2!" },
                { "BSModelDB::Request",
                    [] {
                        return address(REL::RelocationID(202895, 2275152));
                    },
                    { "488BC45556", "488BC45556", "488BC45556", "488BC45556" },
                    "1! 2!" },
                { "BSMultiStreamInstanceTriShape::AddGroup",
                    [] {
                        return address(REL::RelocationID(545341, 2275767));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSMultiStreamInstanceTriShape 1!" },
                { "BSMultiStreamInstanceTriShape::AddInstances",
                    [] {
                        return address(REL::VariantID(572756, 2275764, 0x1D432C0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSMultiStreamInstanceTriShape" },
                { "BSMultisound::GetForwardingList",
                    [] {
                        return address(REL::RelocationID(2026, 2267485));
                    },
                    { "48895C2420", "48895C2420", "48895C2420", "48895C2420" },
                    "0! 2!" },
                { "BSNavmesh::FindInterectingEdge2",
                    [] {
                        return address(REL::RelocationID(553284, 2301061));
                    },
                    { "48895C2410", "48895C2408", "48895C2408", "48895C2410" },
                    "0=BSNavmesh 1! 4! 5!" },
                { "BSPCKeyboardDevice::ProcessWinPCRawInput",
                    [] {
                        return address(REL::RelocationID(789103, 2268457));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=BSPCKeyboardDevice" },
                { "BSPositionData::CreateFromVertexIndexData",
                    [] {
                        return address(REL::RelocationID(396524, 2270283));
                    },
                    { "44894C2420", "44894C2420", "44894C2420", "44894C2420" },
                    "4! 5b r?BSPositionData" },
                { "BSPreCulledObjects::CallVisibilityCallbacks",
                    [] {
                        return address(REL::VariantID(887475, 0, 0x27E1940));
                    },
                    { "48895C2418", "", "", "48895C2418" },
                    "" },
                { "BSPrecomputedVisibility::MultiCellVisibilityData::ctor",
                    [] {
                        return address(REL::RelocationID(1068766, 2317361));
                    },
                    { "48895C2418", "48895C2418", "48895C2418", "4053555657" },
                    "0!" },
                { "BSPrecomputedVisibility::TestShadowCasterAABB",
                    [] {
                        return address(REL::VariantID(904323, 2319607, 0x28E9630));
                    },
                    { "40534881ECC0000000", "40534881ECC0000000", "40534881ECC0000000", "40534881ECC0000000" },
                    "1! 2! rb" },
                { "BSPrecomputedVisibility::TestFadeNodeGeometry",
                    [] {
                        return address(REL::VariantID(1379163, 0, 0));
                    },
                    { "48895C2408", "", "", "" },
                    "1! rb" },
                { "BSPrecomputedVisibility::TestFadeNodeGeometries",
                    [] {
                        return address(REL::VariantID(0, 2317408, 0));
                    },
                    { "", "4C8BDC564881ECA0000000", "4C8BDC564881ECA0000000", "" },
                    "0=BSFadeNode 1!" },
                { "BSPrecomputedVisibility::TestFadeNodeShadowCasterGeometry",
                    [] {
                        return address(REL::VariantID(287701, 0, 0));
                    },
                    { "48895C2408", "", "", "" },
                    "1! rb" },
                { "BSPrecomputedVisibility::TestFadeNodeShadowCasterGeometries",
                    [] {
                        return address(REL::VariantID(0, 2317410, 0));
                    },
                    { "", "4C8BDC564881EC90000000", "4C8BDC564881EC90000000", "" },
                    "0=BSFadeNode 1!" },
                { "BSPrecomputedVisibility::TestDynamicObject",
                    [] {
                        return address(REL::VariantID(548073, 2317412, 0));
                    },
                    { "488BC444884820", "488BC44C894018", "488BC44C894018", "" },
                    "0?NiCamera 1?NiAVObject 3b rb" },
                { "BSPrecomputedVisibility::TestDynamicShadowCaster",
                    [] {
                        return address(REL::VariantID(904058, 2317414, 0));
                    },
                    { "488BC444884820", "488BC44C894018", "488BC44C894018", "" },
                    "0?NiCamera 1?NiAVObject 3b rb" },
                { "BSResource::Archive2::BSALoader::ctor",
                    [] {
                        return address(REL::RelocationID(485331, 2269339));
                    },
                    { "4488442418", "4488442418", "4488442418", "4488442418" },
                    "0! 1! 2b" },
                { "BSResource::Archive2::Manager::RegisterBSA",
                    [] {
                        return address(REL::RelocationID(17474, 2269416));
                    },
                    { "4C894C2420", "4C89442418", "4C89442418", "4C894C2420" },
                    "0! 1! 2! 3?BSResource::ArchiveFoundStreamCB" },
                { "BSResource::Archive2::scrapAlloc",
                    [] {
                        return address(REL::RelocationID(1081395, 2269320));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "" },
                { "BSScript::BoundScript::ClearProperties",
                    [] {
                        return address(REL::RelocationID(1314501, 2314644));
                    },
                    { "40574883EC20", "40564883EC20", "40564883EC20", "40574883EC20" },
                    "0!" },
                { "BSScript::Internal::CodeTasklet::HandleStructCreate",
                    [] {
                        return address(REL::RelocationID(587593, 2315700));
                    },
                    { "488BC455488D68D8", "488BC455488D6C2480", "488BC455488D6C2480", "488BC455488D68D8" },
                    "0=BSScript::Internal::CodeTasklet 1!" },
                { "BSScript::Internal::VirtualMachine::AttemptStackThaw",
                    [] {
                        return address(REL::RelocationID(428326, 2315248));
                    },
                    { "488BC448896818", "488BC448896818", "488BC448896818", "488BC448896818" },
                    "0=BSScript::Internal::VirtualMachine rb" },
                { "BSScript::Internal::VirtualMachine::DispatchMethodCallImpl",
                    [] {
                        return address(REL::RelocationID(1334919, 2315262));
                    },
                    { "4C89442418", "4C89442418", "4C89442418", "4C89442418" },
                    "0=BSScript::Internal::VirtualMachine 1! 2n 3! 4*?BSScript::IStackCallbackFunctor 5b rb" },
                { "BSScript::Internal::VirtualMachine::GetMethod",
                    [] {
                        return address(REL::RelocationID(549268, 2315224));
                    },
                    { "4C894C2420", "48895C2410", "48895C2410", "4C894C2420" },
                    "0=BSScript::Internal::VirtualMachine 1*?BSScript::ObjectTypeInfo 2n 3n 4*?BSScript::ObjectTypeInfo 5*?BSScript::IFunction rb" },
                { "BSScript::Internal::VirtualMachine::GetProperty",
                    [] {
                        return address(REL::RelocationID(1201966, 2315222));
                    },
                    { "4C8BDC4D894318", "488BC45355", "488BC45355", "4C8BDC4D894318" },
                    "0=BSScript::Internal::VirtualMachine 1*?BSScript::ObjectTypeInfo 3*?BSScript::ObjectTypeInfo 4! rb" },
                { "BSScript::Internal::VirtualMachine::ProcessObjectCleanup",
                    [] {
                        return address(REL::RelocationID(1111819, 2315241));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=BSScript::Internal::VirtualMachine x0 2! rb",
                    re::WatchShape::ThisFloatInts },
                { "BSScript::Internal::VirtualMachine::QueueFunctionCall",
                    [] {
                        return address(REL::RelocationID(1039670, 0));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0=BSScript::Internal::VirtualMachine 2*?BSScript::Internal::IFuncCallQuery rb" },
                { "BSScript::Internal::VirtualMachine::QueueReturn",
                    [] {
                        return address(REL::RelocationID(1185086, 0));
                    },
                    { "48895C2418", "", "", "48895C2418" },
                    "0=BSScript::Internal::VirtualMachine rb" },
                { "BSScript::Internal::ValidateSignatureAndFixupNones",
                    [] {
                        return address(REL::RelocationID(713830, 2315603));
                    },
                    { "48895C2420", "4889542410", "4889542410", "48895C2420" },
                    "0*?BSScript::IFunction 1! rb" },
                { "BSScript::NF_util::NativeFunctionBase::GetVarNameForStackIndex",
                    [] {
                        return address(REL::VariantID(0, 2314777, 0));
                    },
                    { "", "48895C2408", "48895C2408", "" },
                    "0=BSScript::NF_util::NativeFunctionBase 2n rb" },
                { "BSScript::Stack::DumpBaseDebugInfo",
                    [] {
                        return address(REL::RelocationID(1441781, 2314695));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1=BSScript::ErrorLogger" },
                { "BSShaderAccumulator::RenderBatches",
                    [] {
                        return address(REL::VariantID(1048494, 2317894, 0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "" },
                    "0=BSShaderAccumulator 2b" },
                { "BGSDecalManager::InitializeSkinnedDecal",
                    [] {
                        return address(REL::RelocationID(451104, 2193651));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1!" },
                { "BGSEquipSlot::GetBaseSlot",
                    [] {
                        return address(REL::RelocationID(133107, 2206322));
                    },
                    { "4C8BDC4883EC38", "4C8BDC4883EC38", "4C8BDC4883EC38", "4C8BDC4883EC38" },
                    "0=BGSEquipSlot r?BGSEquipSlot" },
                { "BSGFxShaderFXTarget::GetFlashObjectShadedBackgroundSettings",
                    [] {
                        return address(REL::VariantID(755653, 2287034, 0x217BEA0));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=BSGFxShaderFXTarget" },
                { "BSGeometry::CopyMembers",
                    [] {
                        return address(REL::RelocationID(343352, 2270391));
                    },
                    { "48896C2418", "48896C2418", "48896C2418", "48896C2418" },
                    "0=BSGeometry 1?BSGeometry 2!" },
                { "NiTimeController::CopyMembers",
                    [] {
                        return address(REL::RelocationID(596875, 2270160));
                    },
                    { "4055564883EC28", "4055564883EC28", "4055564883EC28", "4055564883EC28" },
                    "0=NiTimeController 1?NiTimeController 2!" },
                { "BSShaderProperty::CopyMembers",
                    [] {
                        return address(REL::RelocationID(791618, 2316259));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSShaderProperty 1?BSShaderProperty 2!" },
                { "BaseExtraList::RemoveAll",
                    [] {
                        return address(REL::RelocationID(787543, 2190077));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! o1b" },
                { "ExtraDataList::GetBoneScaleMap",
                    [] {
                        return address(REL::RelocationID(7079, 2190661));
                    },
                    { "4883EC28B2CB", "4883EC28B2CB", "4883EC28B2CB", "4883EC28B2CB" },
                    "0!" },
                { "ExtraDataList::GetInteraction",
                    [] {
                        return address(REL::VariantID(488964, 2190593, 0x9A2E0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1*?RefrInteraction rb" },
                { "TESObjectREFR::GetInteraction",
                    [] {
                        return address(REL::RelocationID(1290196, 2200870));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=TESObjectREFR 1*?RefrInteraction rb" },
                { "ExtraDataList::GetModelSwap",
                    [] {
                        return address(REL::RelocationID(8292, 2190484));
                    },
                    { "4883EC28B258", "4883EC28B258", "4883EC28B258", "4883EC28B258" },
                    "0! r?BGSMaterialSwap" },
                { "ExtraDataList::GetPackageStartLocation",
                    [] {
                        return address(REL::RelocationID(953086, 2190239));
                    },
                    { "4883EC28B218", "4883EC28B218", "4883EC28B218", "4883EC28B218" },
                    "0!" },
                { "PlayerCharacter::QSceneAllowsDialogueCamera",
                    [] {
                        return address(REL::RelocationID(1059149, 2206932));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=PlayerCharacter r?BGSScene" },
                { "BSGraphics::Renderer::DrawLineShape",
                    [] {
                        return address(REL::VariantID(38328, 2276861, 0x1D8F8A0));
                    },
                    { "48895C2408", "", "", "48895C2418" },
                    "0!" },
                { "BSShaderData::LoadBinary",
                    [] {
                        return address(REL::RelocationID(621998, 2316346));
                    },
                    { "4055535657", "4055535657", "4055535657", "4055535657" },
                    "0! 1!" },
                { "BSShaderUtil::SetCameraFOV",
                    [] {
                        return address(REL::RelocationID(1491349, 2317601));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0?BSSceneGraph x0 2b 3?NiCamera 4b",
                    re::WatchShape::ThisFloatInts },
                { "BSShadowDirectionalLight::ctor",
                    [] {
                        return address(REL::VariantID(1113565, 2319332, 0x290CC30));
                    },
                    { "488BC45356", "48895C2410", "48895C2410", "48895C2410" },
                    "0=BSShadowDirectionalLight r?BSShadowDirectionalLight" },
                { "BSShadowFrustumLight::ctor",
                    [] {
                        return address(REL::VariantID(191363, 2319635, 0x29120E0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSShadowFrustumLight x0 x1 x2 4f 5f r?BSShadowFrustumLight",
                    re::WatchShape::ThisFloats },
                { "BSShadowLight::ctor",
                    [] {
                        return address(REL::VariantID(162780, 2319304, 0x2931240));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSShadowLight r?BSShadowLight" },
                { "BSShadowParabolicLight::ctor",
                    [] {
                        return address(REL::VariantID(1166515, 2319644, 0x2915210));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSShadowParabolicLight 1b r?BSShadowParabolicLight" },
                { "BSSmallBlockAllocatorUtil::UserPoolBase::BaseAllocate",
                    [] {
                        return address(REL::RelocationID(674967, 2268154));
                    },
                    { "488D5108488B4928", "488D510841B001", "488D510841B001", "488D5108488B4928" },
                    "0=BSSmallBlockAllocatorUtil::UserPoolBase" },
                { "BSSmallBlockAllocatorUtil::UserPoolBase::BaseDeallocate",
                    [] {
                        return address(REL::RelocationID(1552278, 2268155));
                    },
                    { "4C8BC2488BD1", "48895C2408", "48895C2408", "4C8BC2488BD1" },
                    "0=BSSmallBlockAllocatorUtil::UserPoolBase" },
                { "BSStream::Load",
                    [] {
                        return address(REL::RelocationID(160035, 2276168));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSStream 2?NiBinaryStream rb" },
                { "BSSystemFile::DoReadAsync",
                    [] {
                        return address(REL::RelocationID(894224, 2268784));
                    },
                    { "48896C2410", "48896C2410", "48896C2410", "48896C2410" },
                    "0! 4=BSSystemFileAsyncFunctor" },
                { "BSSystemFile::DoWriteAsync",
                    [] {
                        return address(REL::RelocationID(1412169, 2268785));
                    },
                    { "48896C2410", "48896C2410", "48896C2410", "48896C2410" },
                    "0! 4=BSSystemFileAsyncFunctor" },
                { "BSSystemFileStreamer::Streamer::FindSlot",
                    [] {
                        return address(REL::RelocationID(351502, 0));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0!" },
                { "BSSystemFileStreamer::Streamer::RunControl",
                    [] {
                        return address(REL::VariantID(166931, 2268844, 0x1BCCD20));
                    },
                    { "4055535657", "4055535657", "4055535657", "4055535657" },
                    "0!" },
                { "BSSystemFileStreamer::Streamer::RunPhysicalRead",
                    [] {
                        return address(REL::VariantID(854720, 2268845, 0x1BCD560));
                    },
                    { "4C8BDC4157", "40554883EC50", "40554883EC50", "4C8BDC4157" },
                    "0!" },
                { "BSTaskJobber::Flush",
                    [] {
                        return address(REL::RelocationID(955202, 2269116));
                    },
                    { "405641544883EC28", "405641544883EC28", "405641544883EC28", "405641544883EC28" },
                    "0=BSTaskJobber" },
                { "BSTempEffectGeometryDecal::DecalProjection",
                    [] {
                        return address(REL::RelocationID(825090, 2212077));
                    },
                    { "488BC448894808", "488BC448894808", "488BC448894808", "488BC448894808" },
                    "0=BSTempEffectGeometryDecal" },
                { "BSTextureDB::GetDBID",
                    [] {
                        return address(REL::RelocationID(1500054, 2274880));
                    },
                    { "4053564881EC58010000", "40534881EC40010000", "40534881EC40010000", "4053564881EC58010000" },
                    "1! rb" },
                { "BSXAudio2DataSrc::DoQueuedSyncOpen",
                    [] {
                        return address(REL::RelocationID(363610, 2267597));
                    },
                    { "488BC45553", "4C8BDC5553", "4C8BDC5553", "488BC45553" },
                    "0=BSXAudio2DataSrc 1! rb" },
                { "BSXAudio2DataSrc::DoTestAsyncOpenReady",
                    [] {
                        return address(REL::RelocationID(1079185, 2267599));
                    },
                    { "4056574883EC78", "40574881EC90000000", "40574881EC90000000", "4056574883EC78" },
                    "0=BSXAudio2DataSrc rb" },
                { "BShkbAnimationGraph::ActivateImpl",
                    [] {
                        return address(REL::RelocationID(109203, 2256856));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BShkbAnimationGraph rb" },
                { "BShkbAnimationGraph::DeactivateImpl",
                    [] {
                        return address(REL::RelocationID(1281964, 2256872));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BShkbAnimationGraph rb" },
                { "BShkbAnimationGraph::GenerateImpl",
                    [] {
                        return address(REL::RelocationID(997127, 2256860));
                    },
                    { "48895C2408", "48895C2410", "48895C2410", "48895C2408" },
                    "0=BShkbAnimationGraph" },
                { "BShkbAnimationGraph::ReceiveChannelsImpl",
                    [] {
                        return address(REL::RelocationID(12398, 2256861));
                    },
                    { "405541564883EC28", "405541564883EC28", "405541564883EC28", "405541564883EC28" },
                    "0=BShkbAnimationGraph 1!" },
                { "BShkbAnimationGraph::ReceiveRequestImpl",
                    [] {
                        return address(REL::RelocationID(876457, 2256862));
                    },
                    { "4C8BDC49896B20", "4C8BDC49895B10", "4C8BDC49895B10", "4C8BDC49896B20" },
                    "0=BShkbAnimationGraph 1n rb" },
                { "BShkbAnimationGraph::SyncFromTargetImpl",
                    [] {
                        return address(REL::RelocationID(1537207, 2256868));
                    },
                    { "405556574883EC40", "48895C2418", "48895C2418", "405556574883EC40" },
                    "0=BShkbAnimationGraph" },
                { "BShkbAnimationGraph::VisitGraph",
                    [] {
                        return address(REL::RelocationID(194777, 2256830));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BShkbAnimationGraph 1=BSAnimGraphVisit::BShkbVisitor" },
                { "BShkbAnimationGraphHelpers::GetGraphFromContext",
                    [] {
                        return address(REL::RelocationID(675502, 0));
                    },
                    { "488B41084885C0", "", "", "488B41084885C0" },
                    "0! r?BShkbAnimationGraph" },
                { "CalculateCompassMarkersFunctor::UpdateEnemyMarkers",
                    [] {
                        return address(REL::RelocationID(1005363, 2220618));
                    },
                    { "41564883EC70", "40554883EC60", "40554883EC60", "41564883EC70" },
                    "0!" },
                { "CalculateCompassMarkersFunctor::UpdateLocationMarkers",
                    [] {
                        return address(REL::RelocationID(1153736, 2220617));
                    },
                    { "488BC4554154", "488BC4554154", "488BC4554154", "488BC4554154" },
                    "0!" },
                { "Clouds::SetBaseTexturesFromWeather",
                    [] {
                        return address(REL::RelocationID(359489, 2208798));
                    },
                    { "488BC45556", "488BC4554154", "488BC4554154", "488BC45556" },
                    "0=Clouds 1=TESWeather" },
                { "CombatAIFormulas::CalcGroupOffensiveMult",
                    [] {
                        return address(REL::RelocationID(1468495, 2248134));
                    },
                    { "40574883EC30", "40534883EC30", "40534883EC30", "40574883EC30" },
                    "0?Actor x0",
                    re::WatchShape::FloatResult },
                { "CombatAimController::ctor",
                    [] {
                        return address(REL::RelocationID(998485, 2237311));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=CombatAimController r?CombatAimController" },
                { "CombatAnimation::Execute",
                    [] {
                        return address(REL::RelocationID(608040, 2237488));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0?Actor rb" },
                { "CombatController::ctor",
                    [] {
                        return address(REL::RelocationID(1352385, 2216378));
                    },
                    { "48895C2410", "48895C2418", "48895C2418", "48895C2410" },
                    "0! 1?Actor" },
                { "CombatController::RemoveAimController",
                    [] {
                        return address(REL::RelocationID(1155554, 2216424));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1?CombatAimController" },
                { "CombatController::UpdateAimLocation",
                    [] {
                        return address(REL::RelocationID(846840, 2216462));
                    },
                    { "4053564883EC78", "4053555657", "4053555657", "4053564883EC78" },
                    "0!" },
                { "CombatController::UpdatePackageData",
                    [] {
                        return address(REL::RelocationID(445888, 2216408));
                    },
                    { "40574883EC40", "40574883EC20", "40574883EC20", "40574883EC40" },
                    "0! 1?TESPackage" },
                { "CombatDialogueManager::StartDialogue",
                    [] {
                        return address(REL::RelocationID(1512408, 2238049));
                    },
                    { "4C8BDC49895B08", "488BC448895808", "488BC448895808", "4C8BDC49895B08" },
                    "0! 4b 5f rb" },
                { "CombatDialogueManager::StartDialogue (2)",
                    [] {
                        return address(REL::RelocationID(966312, 2238050));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1?Actor 2?TESObjectREFR 5b 6f rb" },
                { "CombatFormulas::CalcAttackStagger",
                    [] {
                        return address(REL::RelocationID(1336123, 2209012));
                    },
                    { "4053555657", "48895C2410", "48895C2410", "4053555657" },
                    "0?ActorValueOwner 1?ActorValueOwner 2!" },
                { "CombatGroup::CheckSplitGroupForTarget",
                    [] {
                        return address(REL::RelocationID(693266, 2238110));
                    },
                    { "4889542410", "4889542410", "4889542410", "4889542410" },
                    "0! 1=Actor rb" },
                { "CombatGroup::FinishLoadGame",
                    [] {
                        return address(REL::RelocationID(909070, 2238211));
                    },
                    { "4055535657", "48895C2410", "48895C2410", "4055535657" },
                    "0! 1?BGSLoadGameBuffer" },
                { "CombatGroup::RemoveMemberByIndex",
                    [] {
                        return address(REL::RelocationID(382, 2238219));
                    },
                    { "48895C2418", "48895C2408", "48895C2408", "48895C2418" },
                    "0!" },
                { "CombatGroup::RemoveTargetByIndex",
                    [] {
                        return address(REL::RelocationID(160109, 2238220));
                    },
                    { "4C8BDC49895B08", "4C8BDC49895B08", "4C8BDC49895B08", "4C8BDC49895B08" },
                    "0!" },
                { "CombatGroup::SplitGroup",
                    [] {
                        return address(REL::RelocationID(393233, 2238128));
                    },
                    { "488BC448895010", "488BC45553", "488BC45553", "488BC448895010" },
                    "0! 1!" },
                { "CombatGroup::UpdateAttackerCounts",
                    [] {
                        return address(REL::RelocationID(198394, 2238224));
                    },
                    { "405541544883EC48", "405541544883EC48", "405541544883EC48", "405541544883EC48" },
                    "0!" },
                { "CombatGroup::UpdateCounts",
                    [] {
                        return address(REL::RelocationID(650910, 2238223));
                    },
                    { "4053574156", "4053574156", "4053574156", "4053574156" },
                    "0!" },
                { "CombatGroup::UpdateMembers",
                    [] {
                        return address(REL::RelocationID(1393452, 2238226));
                    },
                    { "488BC4554156", "488BC4554156", "488BC4554156", "488BC4554156" },
                    "0!" },
                { "CombatGroup::UpdateSearch",
                    [] {
                        return address(REL::RelocationID(604634, 2238187));
                    },
                    { "4055574156", "4055535657", "4055535657", "4055574156" },
                    "0!" },
                { "CombatGroup::UpdateStealthPoints",
                    [] {
                        return address(REL::RelocationID(1193510, 2238227));
                    },
                    { "40564881EC20010000", "40564881EC20010000", "40564881EC20010000", "40564881EC20010000" },
                    "0!" },
                { "CombatGroup::UpdateTargets",
                    [] {
                        return address(REL::RelocationID(1327785, 2238225));
                    },
                    { "488BC45557", "488BC448895820", "488BC448895820", "488BC45557" },
                    "0!" },
                { "CombatInventory::AddCompositeItem",
                    [] {
                        return address(REL::RelocationID(1191310, 2238356));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1! 2?TESForm rb" },
                { "CombatInventory::AddRangedWeapon",
                    [] {
                        return address(REL::RelocationID(179476, 2238360));
                    },
                    { "4C8BDC5556", "4C8BDC5556", "4C8BDC5556", "4C8BDC5556" },
                    "0! 1! 2?TESAmmo rb" },
                { "CombatInventory::UpdateInventory",
                    [] {
                        return address(REL::RelocationID(1093376, 2238349));
                    },
                    { "4055535657", "48894C2408", "48894C2408", "4055535657" },
                    "0!" },
                { "CombatInventory::VerifyEquippedItems",
                    [] {
                        return address(REL::RelocationID(986368, 2238372));
                    },
                    { "488BC45556", "4C8BDC564881ECC0000000", "4C8BDC564881ECC0000000", "488BC45556" },
                    "0!" },
                { "CombatProjectileAimController::StartFiring",
                    [] {
                        return address(REL::RelocationID(601580, 2237371));
                    },
                    { "816134FFFEFFFF", "816134FFFEFFFF", "816134FFFEFFFF", "816134FFFEFFFF" },
                    "0=CombatProjectileAimController" },
                { "CombatState::StartedRangedAttack",
                    [] {
                        return address(REL::RelocationID(727995, 2240081));
                    },
                    { "40534883EC30", "40534883EC30", "40534883EC30", "40534883EC30" },
                    "0!" },
                { "CombatState::UpdateThreatRatio",
                    [] {
                        return address(REL::RelocationID(998057, 2240103));
                    },
                    { "4C8BDC564883EC50", "4889742420", "4889742420", "4C8BDC564883EC50" },
                    "0!" },
                { "CombatTargetSelectorFixed::ctor",
                    [] {
                        return address(REL::RelocationID(1121685, 2240438));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=CombatTargetSelectorFixed 2?Actor r?CombatTargetSelectorFixed" },
                { "CombatTargetSelectorStandard::ctor",
                    [] {
                        return address(REL::RelocationID(730724, 2240421));
                    },
                    { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" },
                    "0=CombatTargetSelectorStandard r?CombatTargetSelectorStandard" },
                { "CombatUtilities::IsTargetWithinStrikeAngle",
                    [] {
                        return address(REL::RelocationID(1347011, 2240613));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0?Actor 1?TESObjectREFR 2?BGSAttackData x0 5b rb",
                    re::WatchShape::ThreeIntsFloat },
                { "ControlMap::MapToUserEvent",
                    [] {
                        return address(REL::RelocationID(647956, 0));
                    },
                    { "48894C2408", "", "", "48894C2408" },
                    "0! 1?InputEvent" },
                { "Crime::IsCrimeViolent",
                    [] {
                        return address(REL::RelocationID(1048076, 2234960));
                    },
                    { "8B410432D2", "8B410483C0FD", "8B410483C0FD", "8B410432D2" },
                    "0! rb" },
                { "DECAL_CREATION_DATA::ctor",
                    [] {
                        return address(REL::RelocationID(78669, 0));
                    },
                    { "33D2895160", "", "", "33D2895160" },
                    "0!" },
                { "DialogueResponse::ctor",
                    [] {
                        return address(REL::RelocationID(755245, 2227131));
                    },
                    { "48895C2418", "48895C2410", "48895C2410", "48895C2418" },
                    "0! 1?TESTopic 2?TESTopicInfo 3?TESObjectREFR 5?TESQuest" },
                { "DrawWorld::Add1stPersonGeomToCuller",
                    [] {
                        return address(REL::VariantID(414086, 2318290, 0x2842BC0));
                    },
                    { "40564883EC50", "40564883EC50", "40564883EC50", "40564883EC50" },
                    "" },
                { "DrawWorld::DoUmbraQuery",
                    [] {
                        return address(REL::VariantID(1264353, 2318291, 0x2842E60));
                    },
                    { "4881EC98000000", "4881EC98000000", "4881EC98000000", "4881ECA8000000" },
                    "" },
                { "DrawWorld::Move1stPersonToOrigin",
                    [] {
                        return address(REL::VariantID(76526, 2318293, 0x2843A70));
                    },
                    { "48895C2410", "40534881EC90000000", "40534881EC90000000", "48895C2410" },
                    "" },
                { "DrawWorld::OpaqueWireframe",
                    [] {
                        return address(REL::VariantID(1268987, 2318299, 0x2844620));
                    },
                    { "", "", "", "4C8BDC4881EC08030000" },
                    "" },
                { "EvaluateSpeechChallengeText",
                    [] {
                        return address(REL::RelocationID(1351129, 2196828));
                    },
                    { "48895C2410", "48895C2408", "48895C2408", "48895C2410" },
                    "0?TESTopicInfo 2?TESTopicInfo 3?TESQuest" },
                { "Explosion::RunLOSPick",
                    [] {
                        return address(REL::RelocationID(456775, 2236667));
                    },
                    { "405553574154", "48895C2410", "48895C2410", "405553574154" },
                    "0?Explosion 1! 2?TESObjectREFR 3! 4! rb" },
                { "Explosion::SpawnExplosion",
                    [] {
                        return address(REL::RelocationID(1013178, 2236642));
                    },
                    { "4056574154", "4056574155", "4056574155", "4056574154" },
                    "0! r?Explosion" },
                { "ExtraDataList::LoadGame",
                    [] {
                        return address(REL::RelocationID(516776, 2190664));
                    },
                    { "4889542410", "4889542410", "4889542410", "4889542410" },
                    "0! 1?BGSLoadFormBuffer" },
                { "ExtraTextDisplayData::ReplaceTagsInString",
                    [] {
                        return address(REL::RelocationID(1229720, 2191322));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=ExtraTextDisplayData 1!" },
                { "FOCollisionListener::StoreObjectDamageHelper",
                    [] {
                        return address(REL::RelocationID(803500, 2208570));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "x0 2?bhkNPCollisionObject 3?bhkNPCollisionObject 4?TESObjectREFR 5?TESObjectREFR",
                    re::WatchShape::ThisFloatInts },
                { "GameScript::PlaceAtMeHelper",
                    [] {
                        return address(REL::RelocationID(1267617, 2254270));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0! 1! 2?TESObjectCELL 3?TESWorldSpace 4=TESForm 7b r?TESObjectREFR" },
                { "GameScript::PostModifyInventoryItemMod",
                    [] {
                        return address(REL::RelocationID(1153963, 2254271));
                    },
                    { "48896C2410", "48896C2410", "48896C2410", "48896C2410" },
                    "0?TESObjectREFR 1?TESBoundObject 2b" },
                { "GameScript::QuestCallbackMgr::WaitForQuestStage",
                    [] {
                        return address(REL::RelocationID(1302675, 2250898));
                    },
                    { "48895C2420", "488BC444894018", "488BC444894018", "48895C2420" },
                    "0=GameScript::QuestCallbackMgr 4?BSScript::IVirtualMachine rb" },
                { "GameScript::QuestCallbackMgr::WaitForQuestStartImpl",
                    [] {
                        return address(REL::RelocationID(1186741, 2250906));
                    },
                    { "44894C2420", "44894C2420", "44894C2420", "44894C2420" },
                    "0=GameScript::QuestCallbackMgr 2b 5?BSScript::IVirtualMachine" },
                { "GameScript::RemoveNonRefItem",
                    [] {
                        return address(REL::RelocationID(892338, 2254288));
                    },
                    { "488BC444894018", "488BC444894018", "488BC444894018", "488BC444894018" },
                    "0?TESObjectREFR 1?TESForm 3b 4?TESObjectREFR 5b 7?BSScript::IVirtualMachine" },
                { "GameScript::SetCurrentStageID_Latent",
                    [] {
                        return address(REL::RelocationID(844510, 2254380));
                    },
                    { "48895C2408", "488BC448895808", "488BC448895808", "48895C2408" },
                    "0?BSScript::IVirtualMachine 2?TESQuest rb" },
                { "BSFaceGenUtils::GetFaceCustomizationTextureFileName",
                    [] {
                        return address(REL::VariantID(1464710, 2207434, 0x5A02D0));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2408" },
                    "rb" },
                { "HUDAmmoCountModel::UpdateAmmoCount",
                    [] {
                        return address(REL::RelocationID(1377943, 2220139));
                    },
                    { "4055535657", "4055535657", "4055535657", "4055535657" },
                    "0!" },
                { "HUDCompassMarker::SetCompassMarkerData",
                    [] {
                        return address(REL::RelocationID(756668, 2220221));
                    },
                    { "488BC45553", "488BC45553", "488BC45553", "488BC45553" },
                    "0=HUDCompassMarker 1!" },
                { "HUDFloatingQuestMarkers::UpdateFloatingQuestMarkers",
                    [] {
                        return address(REL::RelocationID(1041846, 2220476));
                    },
                    { "48895C2408", "488BC45553", "488BC45553", "48895C2408" },
                    "0=HUDFloatingQuestMarkers" },
                { "HUDMarkerData::CalculateFloatingMarkerPositionAndVisiblity",
                    [] {
                        return address(REL::RelocationID(960981, 2220506));
                    },
                    { "48895C2410", "48895C2408", "48895C2408", "48895C2410" },
                    "0! 1! rb" },
                { "HUDMenu::OnHUDModeChanged",
                    [] {
                        return address(REL::RelocationID(1224312, 2248859));
                    },
                    { "48895C2410", "4883EC2848895C2438", "4883EC2848895C2440", "48895C2410" },
                    "0=HUDMenu" },
                { "HUDMenu::UpdateHUD",
                    [] {
                        return address(REL::RelocationID(83681, 2248849));
                    },
                    { "48895C2408", "40534883EC20", "40534883EC20", "48895C2408" },
                    "0=HUDMenu" },
                { "HUDNotificationsModel::CanDisplayXPChange",
                    [] {
                        return address(REL::RelocationID(1541491, 2221154));
                    },
                    { "4883EC28807A0C00", "4883EC28807A0C00", "4883EC28807A0C00", "4883EC28807A0C00" },
                    "0=HUDNotificationsModel 1! rb" },
                { "HUDNotificationsModel::ClearSyncedXPUpdate",
                    [] {
                        return address(REL::RelocationID(449586, 0));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0=HUDNotificationsModel" },
                { "HUDNotificationsModel::IsExperienceMeterDoneShowingSyncedXP",
                    [] {
                        return address(REL::RelocationID(1566176, 0));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0=HUDNotificationsModel 1! rb" },
                { "HUDNotificationsModel::IsExperienceMeterReadyToShowSyncedXP",
                    [] {
                        return address(REL::RelocationID(170386, 0));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0=HUDNotificationsModel 1! rb" },
                { "HUDNotificationsModel::SetSyncedXPUpdate",
                    [] {
                        return address(REL::RelocationID(543361, 0));
                    },
                    { "80B94002000000", "", "", "80B94002000000" },
                    "0=HUDNotificationsModel 1!" },
                { "HUDNotificationsModel::UpdateDisplayTimers",
                    [] {
                        return address(REL::RelocationID(27517, 2221152));
                    },
                    { "48895C2408", "405741544156", "405741544156", "48895C2408" },
                    "0=HUDNotificationsModel" },
                { "HUDNotificationsModel::UpdateExperienceMeter",
                    [] {
                        return address(REL::RelocationID(1237281, 2221153));
                    },
                    { "48897C2420", "488BC4574157", "488BC4574157", "48897C2420" },
                    "0=HUDNotificationsModel" },
                { "HUDNotificationsModel::UpdateLocationVignette",
                    [] {
                        return address(REL::RelocationID(307644, 2221151));
                    },
                    { "48895C2408", "48895C2410", "48895C2410", "48895C2408" },
                    "0=HUDNotificationsModel" },
                { "HUDNotificationsModel::UpdateQuestVignette_QuestCompleted",
                    [] {
                        return address(REL::RelocationID(1305825, 2221150));
                    },
                    { "48895C2410", "40534883EC30", "40534883EC30", "48895C2410" },
                    "0=HUDNotificationsModel" },
                { "InteractionUtils::CollectCombatData",
                    [] {
                        return address(REL::RelocationID(52100, 2193925));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=TESRace 2! 3! rb" },
                { "LoadingMenu::Render",
                    [] {
                        return address(REL::VariantID(135719, 2249225, 0x1314B70));
                    },
                    { "40574881ECA0000000", "40574881ECA0000000", "40574881ECA0000000", "4055488DAC2490FDFFFF" },
                    "" },
                { "LockpickingMenu::RotateLockInputHelper",
                    [] {
                        return address(REL::VariantID(888257, 2249280, 0x131DF10));
                    },
                    { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" },
                    "0=LockpickingMenu x0",
                    re::WatchShape::ThisFloatInts },
                { "Main::InitTES",
                    [] {
                        return address(REL::RelocationID(708657, 2228911));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "1?NiNode" },
                { "Main::OnIdle_MultiBoundCulling",
                    [] {
                        return address(REL::RelocationID(1013897, 2228923));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "" },
                { "Main::OnIdle_UpdateVegetationCollisions",
                    [] {
                        return address(REL::VariantID(876338, 2228934, 0xD85410));
                    },
                    { "40554156488D6C24B1", "40554157488D6C24B1", "40554157488D6C24B1", "488BC45557" },
                    "0!" },
                { "Main::DrawWorld_PreRender",
                    [] {
                        return address(REL::VariantID(378257, 2228974, 0xD88F90));
                    },
                    { "488BC4895010", "488BC4895010", "488BC4895010", "488BC4895010" },
                    "0!" },
                { "MemoryManager::CreatePoolStore",
                    [] {
                        return address(REL::VariantID(1557709, 2267868, 0x1B91730));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0!" },
                { "ModManagerPluginUtility::GetPluginFilesFromManifest",
                    [] {
                        return address(REL::RelocationID(72534, 2227429, 72534, 4483729));
                    },
                    { "405541564883EC58", "405541564157", "405541564157", "405541564883EC58" },
                    "0=BSSystemFileStorage 1!" },
                { "MuzzleFlash::Position3D",
                    [] {
                        return address(REL::RelocationID(1311341, 2236918));
                    },
                    { "405556574881EC80010000", "405556574881EC90010000", "405556574881EC90010000", "405556574881EC30010000" },
                    "0! 1?TESObjectREFR 2b" },
                { "NVGodrays::BeginAccumulation",
                    [] {
                        return address(REL::VariantID(51117, 2318638, 0));
                    },
                    { "488BC448895808", "488BC448895808", "488BC448895808", "" },
                    "0?NiCamera" },
                { "NVGodrays::RenderVolume",
                    [] {
                        return address(REL::VariantID(1070837, 2318640, 0));
                    },
                    { "4055535657", "8954241055", "8954241055", "" },
                    "0?BSShadowLight" },
                { "NavMeshObstacleCoverManager::ctor",
                    [] {
                        return address(REL::VariantID(463901, 2196118, 0x26CBA0));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=NavMeshObstacleCoverManager r?NavMeshObstacleCoverManager" },
                { "NiBillboardNode::CreateObject",
                    [] {
                        return address(REL::VariantID(616101, 2270556, 0x1C38220));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "r?NiObject" },
                { "NiControllerSequence::SetInterpsWeightAndTime",
                    [] {
                        return address(REL::RelocationID(1505243, 0));
                    },
                    { "4533C04C8BC9", "", "", "4533C04C8BC9" },
                    "0=NiControllerSequence x0 x1 x2",
                    re::WatchShape::ThisFloats },
                { "NiExtraDataContainer::LinkObject",
                    [] {
                        return address(REL::RelocationID(19042, 2269901));
                    },
                    { "40534883EC50", "40534883EC50", "40534883EC50", "40534883EC50" },
                    "0! 1=NiStream" },
                { "NiParticleSystem::UpdateSystemTransform",
                    [] {
                        return address(REL::RelocationID(965631, 2273759));
                    },
                    { "80B99E01000000", "80B99E01000000", "80B99E01000000", "80B9EE01000000" },
                    "0=NiParticleSystem 1!" },
                { "NiTexture::CreateStreaming",
                    [] {
                        return address(REL::RelocationID(1189766, 2270137));
                    },
                    { "48895C2410", "48895C2408", "48895C2408", "48895C2410" },
                    "3b 4b 5b r?NiTexture" },
                { "PathManagerImpl::BuildPath",
                    [] {
                        return address(REL::RelocationID(1214536, 2300926));
                    },
                    { "4056574156", "4055574156", "4055574156", "4056574156" },
                    "0! 1*?BSPathingRequest 2! rb" },
                { "Pathing::BuildTeleportDoorPath",
                    [] {
                        return address(REL::RelocationID(1112543, 2212598));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "1! 2! 5f 6?BSPathingLockData rb" },
                { "Pathing::MakePathingLocationInCell",
                    [] {
                        return address(REL::RelocationID(595941, 2212579));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=Pathing 1! 2! 3?TESObjectCELL" },
                { "PathingTaskData::Process",
                    [] {
                        return address(REL::RelocationID(877770, 2300915));
                    },
                    { "4055574155", "48895C2410", "48895C2410", "4055574155" },
                    "0!" },
                { "PipboyMenu::ctor",
                    [] {
                        return address(REL::VariantID(712982, 2224179, 0xB9F710));
                    },
                    { "48895C2410", "48895C2408", "48895C2408", "48895C2410" },
                    "0=PipboyMenu r?PipboyMenu" },
                { "PipboyInventoryData::GetAbbrev",
                    [] {
                        return address(REL::RelocationID(1220946, 2225249));
                    },
                    { "48896C2410", "48895C2408", "48895C2408", "48896C2410" },
                    "0! 1!" },
                { "PipboyInventoryData::PopulateComparisonInfoForSection",
                    [] {
                        return address(REL::RelocationID(777739, 2225272));
                    },
                    { "488BC455488D68A1", "488BC455488D68A1", "488BC455488D68A1", "488BC455488D68A1" },
                    "0=PipboyInventoryData" },
                { "PipboyMapData::PopulateTravelLocations",
                    [] {
                        return address(REL::RelocationID(1457538, 2225545));
                    },
                    { "40574883EC50", "40574883EC50", "40574883EC50", "40574883EC50" },
                    "0=PipboyMapData 1=PipboyArray" },
                { "PipboyMenu::RefreshCursor",
                    [] {
                        return address(REL::RelocationID(1533778, 2224196));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=PipboyMenu" },
                { "PipboyQuestData::GenerateStandardQuest",
                    [] {
                        return address(REL::RelocationID(753912, 2225734));
                    },
                    { "48895C2420", "48895C2418", "48895C2418", "48895C2420" },
                    "0=PipboyQuestData r?PipboyObject" },
                { "PlayerCamera::ApplyCameraShake",
                    [] {
                        return address(REL::RelocationID(1227829, 2248391));
                    },
                    { "48895C2408", "488BC448895808", "488BC448895808", "418B008902" },
                    "0=PlayerCamera 1!" },
                { "PlayerCharacter::FindActorsToDisplayOnTheHUD",
                    [] {
                        return address(REL::RelocationID(1095403, 2233931));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "0=PlayerCharacter" },
                { "PlayerCharacter::UpdateMainThread",
                    [] {
                        return address(REL::VariantID(1134912, 2233008, 0xF112B0));
                    },
                    { "", "", "", "40534883EC30" },
                    "0=PlayerCharacter" },
                { "PlayerRegionState::DetermineRegionStateFromLocation",
                    [] {
                        return address(REL::RelocationID(192570, 2233969));
                    },
                    { "488BC448895810", "488BC448895810", "488BC448895810", "488BC448895810" },
                    "0=TESObjectCELL 1! 2!" },
                { "PlayerRegionState::GetRegionSoundsCopy",
                    [] {
                        return address(REL::RelocationID(1097292, 2233965));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=PlayerRegionState 1!" },
                { "PowerArmor::HandleFurniture3DLoad",
                    [] {
                        return address(REL::RelocationID(201688, 2219452));
                    },
                    { "4533C94533C0", "4533C94533C0", "4533C94533C0", "4533C94533C0" },
                    "0=TESObjectREFR" },
                { "PowerArmor::SwitchFromPowerArmorActorLoaded",
                    [] {
                        return address(REL::RelocationID(764308, 2219449));
                    },
                    { "4C8BDC4154", "8954241055", "8954241055", "4C8BDC4154" },
                    "0=Actor" },
                { "PowerUtils::GatherPotentialConnectionsAroundRadiator",
                    [] {
                        return address(REL::RelocationID(668080, 2195084));
                    },
                    { "4889742420", "4889742420", "4889742420", "4889742420" },
                    "0=TESObjectREFR 1!" },
                { "PowerUtils::PowerGrid::GatherPowered",
                    [] {
                        return address(REL::RelocationID(1175967, 2195569));
                    },
                    { "44884C2420", "488BC444884820", "488BC444884820", "44884C2420" },
                    "0! 1! 2?TESObjectREFR 3b rb" },
                { "ProcessLists::IsCrimeinGlobalCrimeList",
                    [] {
                        return address(REL::RelocationID(1212647, 2234061));
                    },
                    { "488BC44C894018", "48895C2408", "48895C2408", "488BC44C894018" },
                    "0=ProcessLists 1?Actor 2?Actor 3?Actor 5?TESForm rb" },
                { "ProcessLists::NullOutActorInCrimeList",
                    [] {
                        return address(REL::RelocationID(1071518, 2234041));
                    },
                    { "4C8BDC4155", "415441554883EC58", "415441554883EC58", "4C8BDC4155" },
                    "0=ProcessLists 1?TESObjectREFR" },
                { "ProcessLists::RemoveStaleHandles",
                    [] {
                        return address(REL::RelocationID(1372310, 2233999));
                    },
                    { "488BC44154", "41544883EC50", "41544883EC50", "488BC44154" },
                    "0=ProcessLists" },
                { "ProcessLists::UpdateActorsMovementImmediate",
                    [] {
                        return address(REL::RelocationID(1075994, 2234008));
                    },
                    { "4883EC4880B91502000000", "4883EC3880B91502000000", "4883EC3880B91502000000", "4883EC4880B91502000000" },
                    "0=ProcessLists x0",
                    re::WatchShape::ThisFloatInts },
                { "Projectile::MoveForTime",
                    [] {
                        return address(REL::RelocationID(1438823, 2237048));
                    },
                    { "40574883EC50", "488BC4534881ECE0000000", "488BC4534881ECE0000000", "40574883EC50" },
                    "0=Projectile x0",
                    re::WatchShape::ThisFloatInts },
                { "Projectile::PickSceneGraph",
                    [] {
                        return address(REL::RelocationID(862306, 2237016));
                    },
                    { "488BC4554156", "488BC4554156", "488BC4554156", "488BC4554156" },
                    "0?NiAVObject 1! 2! 3! 4b r?NiAVObject" },
                { "Projectile::Reset",
                    [] {
                        return address(REL::RelocationID(1005842, 2236984));
                    },
                    { "4881A160020000FFFDFFFD", "4881A160020000FFFDFFFD", "4881A160020000FFFDFFFD", "4881A160020000FFFDFFFD" },
                    "0=Projectile" },
                { "RadioManager::RadioFile",
                    [] {
                        return address(REL::RelocationID(822534, 2227677));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "1=TESObjectREFR 2! 3!" },
                { "BSGraphics::RenderTargetManager::CreateRenderTarget",
                    [] {
                        return address(REL::VariantID(43433, 2277176, 0x1DB94B0));
                    },
                    { "4056574156", "405741564157", "405741564157", "4056574156" },
                    "0! 2!" },
                { "BSGraphics::Renderer::DoZPrePass",
                    [] {
                        return address(REL::VariantID(1491502, 2276973, 0x1D955E0));
                    },
                    { "488BC45553", "488BC45553", "488BC45553", "488BC44C894018" },
                    "0! x0 4f 5f 6f",
                    re::WatchShape::ThreeIntsFloat },
                { "Scaleform::Render::TreeContainer::GetSize",
                    [] {
                        return address(REL::RelocationID(1224152, 2286005));
                    },
                    { "4C8BC148B82549922449922449", "4C8BC148B82549922449922449", "4C8BC148B82549922449922449", "4C8BC148B82549922449922449" },
                    "0!" },
                { "SourceActionMap::DoAction",
                    [] {
                        return address(REL::RelocationID(816575, 2226114));
                    },
                    { "48895C2408", "40534881EC90000000", "40534881EC90000000", "48895C2408" },
                    "0?TESObjectREFR rb" },
                { "TES::HandleQueuedLoadedAreaShift",
                    [] {
                        return address(REL::VariantID(431181, 2192025, 0xF5DE0));
                    },
                    { "40534883EC60", "40564881EC80000000", "40564881EC80000000", "40534883EC70" },
                    "0=TES" },
                { "TESCondition::CheckValue",
                    [] {
                        return address(REL::RelocationID(650626, 2211992));
                    },
                    { "B20183F905", "B20183F905", "B20183F905", "B20183F905" },
                    "x0 x1 rb",
                    re::WatchShape::ThisFloats },
                { "TESCondition::IsTrueFor",
                    [] {
                        return address(REL::RelocationID(743921, 2211990));
                    },
                    { "4C8D442418", "405355574883EC60", "405355574883EC60", "4C8D442418" },
                    "0! 1! rb" },
                { "TESCustomPackageData::BuildWarnToLeaveProcedureTree",
                    [] {
                        return address(REL::RelocationID(399038, 2211790));
                    },
                    { "48895C2418", "48895C2410", "48895C2410", "48895C2418" },
                    "0=TESCustomPackageData" },
                { "TESDataHandler::ctor",
                    [] {
                        return address(REL::RelocationID(1403410, 2192266));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0!" },
                { "TESDescription::GetDescriptionFormatted",
                    [] {
                        return address(REL::VariantID(1574024, 2193020, 0x156780));
                    },
                    { "48895C2408", "4C8BDC534883EC70", "4C8BDC534883EC70", "48895C2408" },
                    "0=TESDescription 1! 4?TESForm" },
                { "TESFile::GetTempIDCanLoadFromFile",
                    [] {
                        return address(REL::RelocationID(1268081, 2192572));
                    },
                    { "48896C2410", "48896C2410", "48896C2410", "48896C2410" },
                    "rb" },
                { "TESForm::GetDisabledOrDeleted",
                    [] {
                        return address(REL::RelocationID(395330, 0));
                    },
                    { "8B51108BC2", "", "", "8B51108BC2" },
                    "0=TESForm rb" },
                { "TESHavokUtilities::GetClosestBipedAVObject",
                    [] {
                        return address(REL::RelocationID(840641, 2208700));
                    },
                    { "4488442418", "4488442418", "4488442418", "4488442418" },
                    "0?NiAVObject 1! 2b r?NiAVObject" },
                { "TESLeveledList::AddCalcedObject",
                    [] {
                        return address(REL::RelocationID(1077611, 2193263));
                    },
                    { "48895C2420", "48895C2420", "48895C2420", "48895C2420" },
                    "0! 1?TESBoundObject r?TESLeveledList" },
                { "TESMagicWardHitEvent::GetEventSource",
                    [] {
                        return address(REL::RelocationID(968652, 2201852));
                    },
                    { "", "4883EC2865488B042558000000", "4883EC2865488B042558000000", "" },
                    "" },
                { "ArchiveManager::OpenMasterArchives",
                    [] {
                        return address(REL::VariantID(879759, 2269015, 0x1BD9CD0));
                    },
                    { "488BC4554155", "488BC4554155", "488BC4554155", "488BC4554155" },
                    "rb" },
                { "TESNPC::FillBoneScaleMap",
                    [] {
                        return address(REL::RelocationID(1091278, 2207360));
                    },
                    { "488BC448895810", "48895C2410", "48895C2410", "488BC448895810" },
                    "0! 1?NiAVObject" },
                { "TESNPC::CalculateBodyTintColor",
                    [] {
                        return address(REL::RelocationID(134537, 2207435));
                    },
                    { "48895C2410", "48895C2408", "48895C2408", "48895C2410" },
                    "0! 1! 2?BGSCharacterTint::Entry 3b 4b" },
                { "TESNPC::InitParts",
                    [] {
                        return address(REL::RelocationID(1336090, 2207452));
                    },
                    { "48896C2418", "48896C2418", "48896C2418", "48896C2418" },
                    "0! 1?TESObjectREFR 2! 3b" },
                { "TESNPC::InitWornObject",
                    [] {
                        return address(REL::RelocationID(1374346, 2207455));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1! 2! rb" },
                { "TESNPC::SetFacialBoneMorphIntensity",
                    [] {
                        return address(REL::VariantID(1256673, 2207415, 0x59F710));
                    },
                    { "F30F114C2410", "F30F114C2410", "F30F114C2410", "F30F114C2410" },
                    "0! x0",
                    re::WatchShape::ThisFloatInts },
                { "TESObjectARMA::UseModel",
                    [] {
                        return address(REL::RelocationID(976291, 0));
                    },
                    { "4C8BC948395128", "", "", "4C8BC948395128" },
                    "0=TESObjectARMA 1?TESRace rb" },
                { "TESObjectCELL::CalcCollectedObjectKeyForRef",
                    [] {
                        return address(REL::RelocationID(1159863, 2200307));
                    },
                    { "488BC448895010", "488BC448895010", "488BC448895010", "488BC448895010" },
                    "0=TESObjectCELL 1=TESObjectREFR 2!" },
                { "TESObjectCELL::ClearReference3D",
                    [] {
                        return address(REL::RelocationID(1084894, 2200327));
                    },
                    { "405355574154", "405355574154", "405355574154", "405355574154" },
                    "0=TESObjectCELL" },
                { "TESObjectCELL::GetLowestProcessMiddleLow",
                    [] {
                        return address(REL::RelocationID(1452987, 2200181));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=TESObjectCELL rb" },
                { "TESObjectCELL::GetOverlappedCells",
                    [] {
                        return address(REL::RelocationID(347426, 2200187));
                    },
                    { "405356574155", "4C89442418", "4C89442418", "405356574155" },
                    "0! 1! 2!" },
                { "TESObjectLAND::CreateGeometry",
                    [] {
                        return address(REL::RelocationID(624032, 2200097));
                    },
                    { "8954241048894C2408", "8954241048894C2408", "8954241048894C2408", "8954241048894C2408" },
                    "" },
                { "TESObjectREFR::AddObjectsAsLeveledItem",
                    [] {
                        return address(REL::RelocationID(44391, 2200957));
                    },
                    { "488BC44C894820", "488BC44C894820", "488BC44C894820", "488BC44C894820" },
                    "0=TESObjectREFR 1! 3?BGSOutfit" },
                { "TESObjectREFR::CreateReference",
                    [] {
                        return address(REL::RelocationID(744432, 2200771));
                    },
                    { "48895C2418", "48895C2418", "48895C2418", "48895C2418" },
                    "0! 2b" },
                { "TESObjectREFR::CalcLevel",
                    [] {
                        return address(REL::RelocationID(1134005, 2202630));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=TESObjectREFR 1b" },
                { "TESObjectREFR::GetDistant3DDataFromFile",
                    [] {
                        return address(REL::VariantID(1297504, 2201153, 0x3F6CF0));
                    },
                    { "48895C2420", "48895C2420", "48895C2420", "48895C2420" },
                    "rb" },
                { "TESObjectREFR::HasLeveledCreatureCalced",
                    [] {
                        return address(REL::RelocationID(544297, 2202656));
                    },
                    { "488B81E0000000", "488B81E0000000", "488B81E0000000", "488B81E0000000" },
                    "0=TESObjectREFR rb" },
                { "TESObjectREFR::InvalidatesPreCalcDataForCell",
                    [] {
                        return address(REL::RelocationID(332226, 2201029));
                    },
                    { "4C8BC24885D2", "4C8BC24885D2", "4C8BC24885D2", "4C8BC24885D2" },
                    "0=TESObjectREFR 1?TESObjectCELL rb" },
                { "TESObjectREFR::Is3DHighPriority",
                    [] {
                        return address(REL::RelocationID(1239016, 2201047));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=TESObjectREFR rb" },
                { "TESObjectREFR::SetDismembered",
                    [] {
                        return address(REL::RelocationID(706134, 2201103));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=TESObjectREFR 2! 5b 6n 7f" },
                { "TESObjectREFR_Events::RegisterForLoadGame",
                    [] {
                        return address(REL::RelocationID(532497, 2201657));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "" },
                { "TESObjectREFR_Events::RegisterForPackage",
                    [] {
                        return address(REL::RelocationID(1448133, 2201672));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "" },
                { "TESObjectREFR_Events::SendCommandModeGiveCommand",
                    [] {
                        return address(REL::RelocationID(420514, 2201591));
                    },
                    { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" },
                    "0*?TESObjectREFR 1*?TESObjectREFR" },
                { "TESObjectREFR_Events::SendTopicInfo",
                    [] {
                        return address(REL::RelocationID(1469712, 2201722));
                    },
                    { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" },
                    "1*?TESObjectREFR 4*?REFREventCallbacks::IEventCallback" },
                { "TESObjectREFR_Events::SendWNPCTransferEvent",
                    [] {
                        return address(REL::RelocationID(387081, 2201647));
                    },
                    { "4883EC48488B01", "4883EC48488B01", "4883EC48488B01", "4883EC48488B01" },
                    "0! 1?BGSLocation 2?BGSKeyword" },
                { "TESObjectREFR_Events::UnregisterForPackage",
                    [] {
                        return address(REL::RelocationID(1182113, 2201673));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "" },
                { "TESPackage::IsInterruptPackage",
                    [] {
                        return address(REL::RelocationID(1383213, 2211734));
                    },
                    { "0FBE412432D2", "0FBE412432D2", "0FBE412432D2", "0FBE412432D2" },
                    "0=TESPackage rb" },
                { "TESQuest::ClearCachedTextDataOnAliases",
                    [] {
                        return address(REL::RelocationID(1535486, 2207874));
                    },
                    { "48895C2410", "4C8BDC4883EC48", "4C8BDC4883EC48", "48895C2410" },
                    "0! o0=TESQuest" },
                { "TESQuest::ClearPartialAliasFill",
                    [] {
                        return address(REL::RelocationID(835279, 2207788));
                    },
                    { "40574883EC30", "40574883EC50", "40574883EC50", "40574883EC30" },
                    "0=TESQuest" },
                { "TESQuest::FillAliases",
                    [] {
                        return address(REL::RelocationID(1252688, 2207786));
                    },
                    { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" },
                    "0=TESQuest rb" },
                { "TESQuest::VisitMatchingInfos",
                    [] {
                        return address(REL::RelocationID(1242216, 2207828));
                    },
                    { "48895C2408", "4889742420", "4889742420", "48895C2408" },
                    "0=TESQuest 1! rb" },
                { "TESQuest::SetWantDormant",
                    [] {
                        return address(REL::RelocationID(1449641, 2207728));
                    },
                    { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    "0=TESQuest 1b" },
                { "TESQuest::ShutDown",
                    [] {
                        return address(REL::RelocationID(1438949, 2207785));
                    },
                    { "48895C2408", "40574883EC30", "40574883EC30", "48895C2408" },
                    "0=TESQuest" },
                { "TESQuest::StartUp",
                    [] {
                        return address(REL::RelocationID(710337, 2207784));
                    },
                    { "488BC45553", "488BC448894808", "488BC448894808", "488BC45553" },
                    "0=TESQuest" },
                { "TESQuestStageItem::Resolve",
                    [] {
                        return address(REL::RelocationID(835423, 2208070));
                    },
                    { "40534881EC90000000", "48895C2410", "48895C2410", "40534881EC90000000" },
                    "0! 1b" },
                { "TESRace::GetMovementTypeDataForMovementType",
                    [] {
                        return address(REL::RelocationID(442785, 2208122));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=TESRace 1?BGSMovementType 2! rb" },
                { "TESRegionList::GetDerivedData",
                    [] {
                        return address(REL::RelocationID(931141, 2196341));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=TESRegionList 2! 3?TESWorldSpace" },
                { "TESTopicInfo::SetScene",
                    [] {
                        return address(REL::RelocationID(979656, 2208455));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=TESTopicInfo 1#BGSScene" },
                { "TESWorldSpace::PrefetchCellData",
                    [] {
                        return address(REL::RelocationID(719753, 2202848));
                    },
                    { "48896C2418", "48896C2418", "48896C2418", "48896C2418" },
                    "0=TESWorldSpace" },
                { "TaskQueueInterface::QueueCombatEvent",
                    [] {
                        return address(REL::RelocationID(245384, 2229209));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1! 2?CombatQueuedEvent" },
                { "ThirdPersonState::HandleCameraCollision",
                    [] {
                        return address(REL::RelocationID(1324230, 2248477));
                    },
                    { "488BC455488DA8D8FEFFFF", "488BC455488DA8E8FEFFFF", "488BC455488DA8E8FEFFFF", "488BC455488DA8D8FEFFFF" },
                    "0=ThirdPersonState 1?NiAVObject" },
                { "UI::ScreenSpace_RenderMenus",
                    [] {
                        return address(REL::RelocationID(230711, 2284762));
                    },
                    { "48895C2408", "48895C2420", "48895C2420", "48895C2408" },
                    "0=UI" },
                { "UISaveLoadManager::PerformSaveValidityChecks",
                    [] {
                        return address(REL::RelocationID(1281237, 2249680));
                    },
                    { "4883EC284885D2", "4883EC284885D2", "4883EC284885D2", "4883EC284885D2" },
                    "rb" },
                { "VATS::InitPlayerDeath",
                    [] {
                        return address(REL::RelocationID(60807, 2237190));
                    },
                    { "48895C2410", "48895C2408", "48895C2408", "48895C2418" },
                    "0=VATS" },
                { "Workshop::BuildWorkShopMenuNodeTree",
                    [] {
                        return address(REL::RelocationID(1515994, 0));
                    },
                    { "4C8BDC564883EC60", "", "", "4C8BDC564883EC60" },
                    "" },
                { "Workshop::CheckSnappedPowerConnections",
                    [] {
                        return address(REL::RelocationID(1169064, 2195213));
                    },
                    { "48894C2408", "4889542410", "4889542410", "48894C2408" },
                    "0! 1=TESObjectREFR 2!" },
                { "Workshop::ExtraData::GetPowerGrid",
                    [] {
                        return address(REL::RelocationID(1529707, 2195002));
                    },
                    { "48895C2410", "41564883EC30", "41564883EC30", "48895C2410" },
                    "0=Workshop::ExtraData 1=TESObjectREFR" },
                { "Workshop::FindAndRemoveHolotapeFromTerminal",
                    [] {
                        return address(REL::RelocationID(1271194, 2195190));
                    },
                    { "4883EC58488B81E0000000", "4881EC68010000", "4881EC68010000", "4883EC58488B81E0000000" },
                    "0=TESObjectREFR" },
                { "Workshop::FinishDestroyItem",
                    [] {
                        return address(REL::RelocationID(798394, 2195123));
                    },
                    { "488BC45556", "488BC448895010", "488BC448895010", "488BC45556" },
                    "0! 1*?TESObjectREFR 2b" },
                { "Workshop::InitItemRecipeMaps",
                    [] {
                        return address(REL::RelocationID(1115139, 2195188));
                    },
                    { "48895C2418", "48895C2418", "48895C2418", "48895C2418" },
                    "" },
                { "Workshop::PlacementItemData::Clear",
                    [] {
                        return address(REL::RelocationID(1395813, 2195555));
                    },
                    { "48895C2418", "48895C2410", "48895C2410", "48895C2418" },
                    "0!" },
                { "Workshop::RequestScrapPlacementItem",
                    [] {
                        return address(REL::VariantID(1292439, 2194966, 0x204C40));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! rb" },
                { "Workshop::UpdateForegroundPowerGenerator",
                    [] {
                        return address(REL::RelocationID(326169, 2195312));
                    },
                    { "48894C2408", "48894C2408", "48894C2408", "48894C2408" },
                    "0! 1! 2b" },
                { "Workshop::UpdateForegroundEditItem",
                    [] {
                        return address(REL::RelocationID(1411424, 2195314));
                    },
                    { "48894C2408", "48894C2408", "48894C2408", "48894C2408" },
                    "0! 1! 2b" },
                { "Workshop::UpdatePlacementItemTransl",
                    [] {
                        return address(REL::RelocationID(1087215, 2195136));
                    },
                    { "488BC448895808", "488BC4534881ECD0000000", "488BC4534881ECD0000000", "488BC448895808" },
                    "0! 1!" },
                { "PlayAddonLoopingSound",
                    [] {
                        return address(REL::RelocationID(160635, 2197230));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1=BGSSoundDescriptorForm x0 3=NiAVObject",
                    re::WatchShape::ThisIntFloat },
                { "bhkCharacterController::IntegrateStep",
                    [] {
                        return address(REL::RelocationID(184333, 2278243, 184333, 4492556));
                    },
                    { "F30F108108030000", "F30F108108030000", "F30F108108030000", "F30F108108030000" },
                    "0=bhkCharacterController" },
                { "bhkCharacterController::Move",
                    [] {
                        return address(REL::RelocationID(678028, 2278207));
                    },
                    { "488BC448895010", "488BC448895010", "488BC448895010", "488BC448895010" },
                    "0=bhkCharacterController 1!" },
                { "bhkCharacterController::SetSize",
                    [] {
                        return address(REL::RelocationID(1305828, 2278196));
                    },
                    { "488BD1488B8968020000", "488BD10F28D1", "488BD10F28D1", "488BD1488B8968020000" },
                    "0=bhkCharacterController x0",
                    re::WatchShape::ThisFloatInts },
                { "bhkCharacterControllerShapeManager::GetCapsuleShape",
                    [] {
                        return address(REL::RelocationID(1526865, 2278282));
                    },
                    { "488BC448895810", "488BC448895810", "488BC448895810", "488BC448895810" },
                    "0! 1! 2! x0 r?hknpShape",
                    re::WatchShape::ThreeIntsFloat },
                { "BSD3DResourceCreator::AddTextureToRelease",
                    [] {
                        return address(REL::RelocationID(639849, 2277429));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSD3DResourceCreator" },
                { "Actor::FindActorOwner",
                    [] {
                        return address(REL::RelocationID(1336304, 2229577));
                    },
                    { "48895C2410", "4883EC480F57C0", "4883EC480F57C0", "48895C2410" },
                    "0?TESFaction r?Actor" },
                { "BGSObjectInstanceExtra::LoadAndAttach3D",
                    [] {
                        return address(REL::VariantID(1578610, 2189024, 0));
                    },
                    { "488BC448897018", "488BC448897020", "488BC448897020", "" },
                    "0=BGSObjectInstanceExtra 1?NiNode 2! 3?TESObjectREFR 5b 6?TBO_InstanceData 7b" },
                { "BSDFTiledLighting::InitSDM",
                    [] {
                        return address(REL::VariantID(186923, 2318543, 0x2889A80));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0?BSIStream" },
                { "BSGraphics::CreateTextureArrayHelper",
                    [] {
                        return address(REL::RelocationID(864559, 2277031));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1!" },
                { "BSGraphics::RenderAlphaTestZPrePass",
                    [] {
                        return address(REL::VariantID(767228, 2277053, 0x1DA0710));
                    },
                    { "4C894C2420", "4C89442418", "4C89442418", "48894C2408" },
                    "0! 1! 2! 3! 4!" },
                { "BSGraphics::RenderZPrePass",
                    [] {
                        return address(REL::VariantID(901559, 2277052, 0x1DA03D0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1! 2! 3! 4!" },
                { "BSGraphics::Renderer::StreamingTextureUpgrade",
                    [] {
                        return address(REL::RelocationID(580617, 2277276));
                    },
                    { "415641574883EC28", "405541574883EC28", "405541574883EC28", "415641574883EC28" },
                    "3b 6! rb" },
                { "BSImagespaceShaderLensFlare::RenderLensFlare",
                    [] {
                        return address(REL::VariantID(676108, 2317547, 0));
                    },
                    { "40554883EC30", "40574883EC30", "40574883EC30", "" },
                    "0=NiCamera" },
                { "BSJobs::JobListLocal::RunJobsInternal",
                    [] {
                        return address(REL::RelocationID(329005, 2268897));
                    },
                    { "4053574156", "4053574156", "4053574156", "4053574156" },
                    "0! 2! 3b" },
                { "BSJobs::JobListLocal::Submit",
                    [] {
                        return address(REL::VariantID(1579633, 2268895, 0x1BD0620));
                    },
                    { "48895C2408", "4C8BDC5556", "4C8BDC5556", "48895C2408" },
                    "0! 2b" },
                { "BSLightingShaderProperty::LoadTextureSet",
                    [] {
                        return address(REL::RelocationID(410015, 2316425));
                    },
                    { "8B4130488B4958", "8B413048A900100000", "8B413048A900100000", "8B4130488B4958" },
                    "0=BSLightingShaderProperty" },
                { "BSMaterialDB::DBTraits::Create",
                    [] {
                        return address(REL::VariantID(931226, 2274954, 0x1D1C7E0));
                    },
                    { "405341544156", "405341544155", "405341544155", "405341544156" },
                    "0! 2!" },
                { "BSShaderAccumulator::ResetSunOcclusion",
                    [] {
                        return address(REL::VariantID(371166, 2317889, 0));
                    },
                    { "48895C2408", "488BC448895808", "488BC448895808", "" },
                    "0=BSShaderAccumulator" },
                { "BSLight::CreateConeGeometry",
                    [] {
                        return address(REL::VariantID(879696, 2318439, 0x286FFA0));
                    },
                    { "48895C2410", "4889742418", "4889742418", "48895C2410" },
                    "0=BSLight" },
                { "BSShadowFrustumLight::UpdateCameraFocused",
                    [] {
                        return address(REL::VariantID(122284, 2319640, 0x29126C0));
                    },
                    { "488BC448895810", "488BC448895810", "488BC448895810", "488BC448895810" },
                    "0=BSShadowFrustumLight 1! 2! 3?NiCamera" },
                { "BSXAudio2GameSound::ClearDefaultOutputMatrices",
                    [] {
                        return address(REL::RelocationID(614973, 2267669));
                    },
                    { "40534883EC20", "", "", "40534883EC20" },
                    "" },
                { "BSXAudio2GameSound::SetupDefaultOutputMatrices",
                    [] {
                        return address(REL::RelocationID(30463, 2267668));
                    },
                    { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                    "" },
                { "CELLJobs::Clear",
                    [] {
                        return address(REL::RelocationID(316802, 2200153));
                    },
                    { "48895C2418", "48895C2418", "48895C2418", "48895C2418" },
                    "0b" },
                { "CombatBehaviorContextGun::StartFiring",
                    [] {
                        return address(REL::RelocationID(853454, 2216142));
                    },
                    { "48895C2418", "48895C2418", "48895C2418", "48895C2418" },
                    "0! rb" },
                { "CombatBehaviorContextMelee::CalculateAnimationData",
                    [] {
                        return address(REL::RelocationID(891003, 2243572));
                    },
                    { "488BC448894808", "488BC448894808", "488BC448894808", "488BC448894808" },
                    "0!" },
                { "CombatBehaviorFindObject::EvaluateArmor",
                    [] {
                        return address(REL::RelocationID(1333384, 2241004));
                    },
                    { "488BC448894808", "488BC448894808", "488BC448894808", "488BC448894808" },
                    "0! 1?TESObjectREFR x0 3!",
                    re::WatchShape::ThisIntFloat },
                { "CombatBehaviorGunFire::Enter",
                    [] {
                        return address(REL::RelocationID(1428184, 2216166));
                    },
                    { "4C8BDC49895B08", "48895C2408", "48895C2408", "4C8BDC49895B08" },
                    "0!" },
                { "ActiveTriggers::ContactEvent",
                    [] {
                        return address(REL::RelocationID(343907, 2208739));
                    },
                    { "405641574883EC38", "415541564883EC38", "415541564883EC38", "405641574883EC38" },
                    "0! 1!" },
                { "DrawWorld::BuildSceneLists",
                    [] {
                        return address(REL::VariantID(1138818, 2318289, 0x2841BE0));
                    },
                    { "488BC44C894018", "488BC44C894018", "488BC44C894018", "4C89442418" },
                    "0?BSCullingProcess 1! 2! 3! 4! 5b" },
                { "ExteriorCellLoader::LoadCellData",
                    [] {
                        return address(REL::RelocationID(1133249, 2199881));
                    },
                    { "40534883EC30", "40534883EC30", "40534883EC30", "40534883EC30" },
                    "0!" },
                { "GameScript::HasPerk",
                    [] {
                        return address(REL::VariantID(581736, 2251564, 0x140BF30));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0?BSScript::IVirtualMachine 2?Actor 3?BGSPerk rb" },
                { "Workshop::GetWorkshopMenuNodeOriginFileIndex",
                    [] {
                        return address(REL::VariantID(454847, 2225018, 0xC09E80));
                    },
                    { "48895C2418", "48895C2418", "48895C2418", "48895C2418" },
                    "0!" },
                { "HolotapeMenu::GetTextReplaceForm",
                    [] {
                        return address(REL::RelocationID(1054073, 2224035));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "r?TESForm" },
                { "ImageSpaceManager::InitEffects",
                    [] {
                        return address(REL::VariantID(889489, 2316625, 0x27B1730));
                    },
                    { "48895C2408", "48895C2418", "48895C2418", "48895C2408" },
                    "0!" },
                { "LocalMapRenderer::Render",
                    [] {
                        return address(REL::RelocationID(213532, 2194685));
                    },
                    { "488BC4885010", "488BC4885010", "488BC4885010", "488BC4885010" },
                    "0! 1b r?NiTexture" },
                { "LooksMenu::MoveSculptCursor",
                    [] {
                        return address(REL::RelocationID(187054, 2223363, 187054, 0));
                    },
                    { "48895C2408", "48895C2408", "", "48895C2408" },
                    "0=LooksMenu x0 x1",
                    re::WatchShape::ThisFloats },
                { "MagicItem::LoadEffectItemList",
                    [] {
                        return address(REL::VariantID(282300, 2189830, 0x78A30));
                    },
                    { "48896C2410", "48896C2410", "48896C2410", "48896C2410" },
                    "0=MagicItem" },
                { "Main::RunCameraPath",
                    [] {
                        return address(REL::VariantID(635170, 2228936, 0xD85960));
                    },
                    { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" },
                    "" },
                { "GameScript::IsHostileToActor",
                    [] {
                        return address(REL::RelocationID(1022223, 0));
                    },
                    { "498BD1498BC8", "", "", "498BD1498BC8" },
                    "0?BSScript::IVirtualMachine 2?Actor 3?Actor rb" },
                { "BSPreCulledObjects::AddToCullingGroupVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x27E0E10));
                    },
                    { "", "", "", "48896C2420" },
                    "" },
                { "AnimationSpeedContour::GetGraphSpeedForRequestedSpeedAndDirection",
                    [] {
                        return address(REL::RelocationID(289793, 2257819));
                    },
                    { "48895C2408", "48895C2410", "48895C2410", "48895C2408" },
                    "0=AnimationSpeedContour 1! x0 3! 4! 5!",
                    re::WatchShape::ThisIntFloat },
                { "BSLightingShaderProperty::ApplyMaterial",
                    [] {
                        return address(REL::VariantID(515793, 0, 0x54DB0));
                    },
                    { "40534883EC20", "", "", "40534883EC20" },
                    "0=BSLightingShaderProperty rb" },
                { "BGSCombinedCellGeometryDB::UpdateRequest",
                    [] {
                        return address(REL::RelocationID(739340, 2199268));
                    },
                    { "44894C2420", "44894C2420", "44894C2420", "44894C2420" },
                    "1*?QueuedFile 2?TESObjectCELL" },
                { "BGSLocation::FindUnloadedSpecialRefs",
                    [] {
                        return address(REL::RelocationID(293207, 2207884));
                    },
                    { "4C8BDC534156", "4C8BDC49894B08", "4C8BDC49894B08", "4C8BDC534156" },
                    "0=BGSLocation 1!" },
                { "BGSCombinedCellGeometryDB::CDXTree::CursorGoto",
                    [] {
                        return address(REL::RelocationID(939871, 0));
                    },
                    { "48895C2410", "", "", "48895C2410" },
                    "0! 1! 2! rb" },
                { "BSFile::PageCache::dtor",
                    [] {
                        return address(REL::RelocationID(719458, 2268966));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0!" },
                { "BSNavmesh::FindNextSphereIntersectingEdge",
                    [] {
                        return address(REL::RelocationID(1468980, 2301063));
                    },
                    { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" },
                    "0=BSNavmesh 1! 4! 6!" },
                { "BSPrecomputedVisibility::BSVisDB::Demand",
                    [] {
                        return address(REL::RelocationID(51152, 2318167));
                    },
                    { "40534881EC40010000", "48895C2408", "48895C2408", "40534881EC40010000" },
                    "" },
                { "BSPrecomputedVisibility::BSVisDB::Request",
                    [] {
                        return address(REL::RelocationID(1474803, 2318165));
                    },
                    { "48895C2408", "48895C2410", "48895C2410", "48895C2408" },
                    "" },
                { "BSResource::SDirectory2::ReplicateTo",
                    [] {
                        return address(REL::RelocationID(873417, 2269310));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1!" },
                { "BSResource::SDirectory2::QSize",
                    [] {
                        return address(REL::VariantID(963665, 2269318, 0x1BF14E0));
                    },
                    { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" },
                    "0!" },
                { "BSResource::SDirectory2::Register",
                    [] {
                        return address(REL::VariantID(1325822, 2269309, 0x1BF0CD0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1! 2n 3?BSResource::Location" },
                { "BSScript::Variable::DumpToLogIfObjIs",
                    [] {
                        return address(REL::RelocationID(506583, 2314483));
                    },
                    { "48895C2408", "48895C2410", "48895C2410", "48895C2408" },
                    "0! 1=BSScript::ErrorLogger 2! 3!" },
                { "BSShader::BeginTechnique",
                    [] {
                        return address(REL::VariantID(1041640, 2318876, 0));
                    },
                    { "4883EC384C8B5948", "4889742418", "4889742418", "" },
                    "0=BSShader rb" },
                { "BSShader::BeginTechniqueVR",
                    [] {
                        return address(REL::VariantID(0, 0, 0x2814BE0));
                    },
                    { "", "", "", "48895C2408" },
                    "0=BSShader rb" },
                { "BSShaderUtil::GenerateWorldSpaceProjectionFromWorldSpaceVector",
                    [] {
                        return address(REL::RelocationID(406838, 2317587));
                    },
                    { "40534883EC60", "40534883EC60", "40534883EC60", "40534883EC60" },
                    "0! 1!" },
                { "BSShadowDirectionalLight::ComputeCullingPlanesFromHull",
                    [] {
                        return address(REL::VariantID(1015816, 2319340, 0x290F940));
                    },
                    { "488BC44C894820", "4C894C2420", "4C894C2420", "488BC44C894820" },
                    "0=BSShadowDirectionalLight 1! 5! 6!" },
                { "BSSystemUtility::QInstance",
                    [] {
                        return address(REL::RelocationID(1157942, 2255102, 1157942, 4487665));
                    },
                    { "40534883EC20", "40534883EC30", "40534883EC30", "40534883EC20" },
                    "r?BSSystemUtility" },
                { "BSTSmallIndexScatterTableUtil::NewTable",
                    [] {
                        return address(REL::RelocationID(908309, 2268030));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "" },
                { "BSTextureStreamer::Manager::LoadChunks",
                    [] {
                        return address(REL::RelocationID(979945, 2275550));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "" },
                { "BSTextureStreamer::Manager::StartStreamingChunks",
                    [] {
                        return address(REL::RelocationID(844246, 2275576));
                    },
                    { "488BC448894808", "488BC448894808", "488BC448894808", "488BC448894808" },
                    "0!" },
                { "BSTextureStreamer::ReadMipsToTexture",
                    [] {
                        return address(REL::RelocationID(916914, 0));
                    },
                    { "488B41184885C0", "", "", "488B41184885C0" },
                    "0!" },
                { "BSUtilityShader::CreateShaders",
                    [] {
                        return address(REL::RelocationID(527640, 0));
                    },
                    { "40534883EC40", "", "", "40534883EC40" },
                    "" },
                { "BShkbUtils::GraphTraverser::Next",
                    [] {
                        return address(REL::RelocationID(849404, 2258082));
                    },
                    { "4055534154", "4055534154", "4055534154", "4055534154" },
                    "0! r?hkbNode" },
                { "ExamineMenu::CheckRequirements",
                    [] {
                        return address(REL::RelocationID(1484640, 2223051));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=ExamineMenu 1! rb" },
                { "BSFaceGenUtils::UpdateFaceCustomizationTexturesFunctor::Apply",
                    [] {
                        return address(REL::VariantID(308794, 2209592, 0x681A80));
                    },
                    { "48895C2418", "48895C2420", "48895C2420", "48895C2418" },
                    "0! 1?BSGeometry" },
                { "BSPreCulledObjects::StartTrackVisibilityJobs",
                    [] {
                        return address(REL::VariantID(0, 0, 0x2875720));
                    },
                    { "", "", "", "48895C2408" },
                    "" },
                { "BSPreCulledObjects::TrackVisibility",
                    [] {
                        return address(REL::VariantID(1167260, 0, 0x27E0C20));
                    },
                    { "894C240853", "", "", "894C240853" },
                    "" },
                { "BSPreCulledObjects::AddVisibleShadowObject",
                    [] {
                        return address(REL::VariantID(0, 0, 0x27E05F0));
                    },
                    { "", "", "", "4889742410" },
                    "" },
                { "GameScript::latentMem_ObjectReference_RemoveItem",
                    [] {
                        return address(REL::RelocationID(492460, 2253517));
                    },
                    { "48896C2418", "48895C2410", "48895C2410", "48896C2418" },
                    "0?BSScript::IVirtualMachine 2?TESObjectREFR 3! 5b 6?TESObjectREFR rb" },
                { "GameScript::mem_Actor_EquipItem",
                    [] {
                        return address(REL::RelocationID(1466867, 2251583));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "" },
                    "0?BSScript::IVirtualMachine 2?Actor 3?TESForm 4b 5b" },
                { "HeightFieldCaster::Cast",
                    [] {
                        return address(REL::RelocationID(1132802, 2189438));
                    },
                    { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" },
                    "0! 1! 2*?TESObjectREFR 3! 4! rb" },
                { "HelpMessageManager::AddHelpMessage",
                    [] {
                        return address(REL::RelocationID(485511, 2248805));
                    },
                    { "488BC448895010", "488BC45556", "488BC45556", "488BC448895010" },
                    "0=HelpMessageManager 1?BGSMessage 2n x0 4f 6n",
                    re::WatchShape::ThreeIntsFloat },
                { "LoadedAreaBound::WarpPhysicsBody",
                    [] {
                        return address(REL::RelocationID(560771, 2208667));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=LoadedAreaBound 1=hknpBSWorld 3! rb" },
                { "Main::DrawGamePause",
                    [] {
                        return address(REL::VariantID(572620, 2228977, 0xD89DA0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "40534881EC10030000" },
                    "0! rb" },
                { "Pathing::GetPathingCell",
                    [] {
                        return address(REL::RelocationID(239739, 2212624));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=Pathing 1?TESObjectREFR 2*?BSPathingCell rb" },
                { "TESObjectCELL::FindLandDataInFile",
                    [] {
                        return address(REL::RelocationID(898709, 2200370));
                    },
                    { "40534883EC20", "48895C2408", "48895C2408", "40534883EC20" },
                    "rb" },
                { "TESObjectCELL::PerformCellNodeAttach",
                    [] {
                        return address(REL::VariantID(90562, 2200656, 0x3CB870));
                    },
                    { "48894C2408", "48894C2408", "48894C2408", "48894C2408" },
                    "0=TESObjectCELL 1?TESObjectREFR 2?NiNode 3b" },
                { "BSShaderAccumulator::ClearActivePasses",
                    [] {
                        return address(REL::VariantID(596187, 2317896, 0));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "" },
                    "0=BSShaderAccumulator 1b" },
                { "BSShaderAccumulator::SortAlphaPasses",
                    [] {
                        return address(REL::VariantID(582406, 2317898, 0));
                    },
                    { "488BD14881C1C8000000", "488BD14881C1C8000000", "488BD14881C1C8000000", "" },
                    "0=BSShaderAccumulator" },
                { "BSShaderAccumulator::RenderOrClearGeometryGroup",
                    [] {
                        return address(REL::VariantID(226148, 2317884, 0));
                    },
                    { "4863C2488B8CC120040000", "4863C2488B8CC120040000", "4863C2488B8CC120040000", "" },
                    "0=BSShaderAccumulator 2b" },
                { "BSBatchRenderer::GetCommandBufferPasses",
                    [] {
                        return address(REL::VariantID(481249, 2318733, 0));
                    },
                    // 1.10.984 and later have it inlined in RenderBatches and never call it
                    { "48895C2408", "", "", "" },
                    "0=BSBatchRenderer" },
                { "BSBatchRenderer::UpdateCommandBufferPasses",
                    [] {
                        return address(REL::VariantID(336069, 2318732, 0));
                    },
                    { "4C894C2420", "4C894C2420", "4C894C2420", "" },
                    "0=BSBatchRenderer" },
                { "BSCullingGroup::AccumulatePasses",
                    [] {
                        return address(REL::VariantID(626862, 2275919, 0x1D4CF30));
                    },
                    { "48895C2408", "4883EC2848895C2430", "4883EC2848895C2430", "48895C2408" },
                    "0! 1=BSShaderAccumulator" },
                { "BSCullingGroup::AddP1",
                    [] {
                        return address(REL::RelocationID(357475, 2275927));
                    },
                    { "48895C2408", "4C89442418", "4C89442418", "48895C2408" },
                    "0! 1=BSGeometry 2! 3b 4b 5b" },
                { "BSCullingGroup::Cleanup",
                    [] {
                        return address(REL::RelocationID(519696, 2275920));
                    },
                    { "48895C2408", "48895C2410", "48895C2410", "48895C2408" },
                    "0! 1b 2b" },
                { "BSGraphics::State::BuildCameraStateData",
                    [] {
                        return address(REL::VariantID(2424, 2277097, 0x1DAA370));
                    },
                    { "48895C2408", "488BC448895808", "488BC448895808", "488BC444884820" },
                    "0! 1! 2=NiCamera 3b" },
                { "BSGraphics::Renderer::GetOcclusionQueryResults",
                    [] {
                        return address(REL::RelocationID(1030798, 2276965));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1! 2b 3b" },
                { "BSGraphics::Utility::CalcBoneMatrices",
                    [] {
                        return address(REL::VariantID(795227, 2277105, 0));
                    },
                    { "405553574154", "4055535657", "4055535657", "" },
                    "0=BSTriShape" },
                { "BSMultiStreamInstanceTriShape::CullGroups",
                    [] {
                        return address(REL::VariantID(324948, 2275776, 0x1D44700));
                    },
                    { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" },
                    "0=BSMultiStreamInstanceTriShape 1! 2?NiCamera rb" },
                { "BSMeshLODTriShape::GetStartIndex",
                    [] {
                        return address(REL::VariantID(759964, 2319094, 0x28F9920));
                    },
                    { "40534533C0", "40574533C0", "40574533C0", "40534533C0" },
                    "0=BSMeshLODTriShape" },
                { "BSTriShape::CopyMembers",
                    [] {
                        return address(REL::RelocationID(1025408, 2270509));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=BSTriShape 1=BSTriShape 2!" },
                { "BSCubeMapCamera::SetupTransformation",
                    [] {
                        return address(REL::VariantID(1166706, 2318828, 0x2898BF0));
                    },
                    { "488BC4534881ECB0000000", "488BC4534881ECB0000000", "488BC4534881ECB0000000", "488BC4534881ECB0000000" },
                    "0=BSCubeMapCamera" },
                { "ShadowSceneNode::UpdateQueuedObjectLightingStart",
                    [] {
                        return address(REL::RelocationID(1311210, 2317475));
                    },
                    { "44884C2420", "44884C2420", "44884C2420", "44884C2420" },
                    "0=BSFadeNode 1?ShadowSceneNode 2b 3b 4b 5b rb" },
                { "BSDeferredDecal::DecalShaderData::Set",
                    [] {
                        return address(REL::VariantID(1422094, 2318403, 0x28643B0));
                    },
                    { "40534883EC30", "40534883EC30", "40534883EC30", "40534883EC30" },
                    "0! 1! 2b" },
                { "BSUtilities::ReflectCamera",
                    [] {
                        return address(REL::RelocationID(1452194, 2274848));
                    },
                    { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" },
                    "0=NiCamera 1! 2=NiCamera" },
                { "TESWaterReflections::Update",
                    [] {
                        return address(REL::RelocationID(907876, 2213919));
                    },
                    { "40574881ECB0000000", "40574881ECB0000000", "40574881ECB0000000", "488BC45355" },
                    "0=TESWaterReflections rb" },
                { "ProcessObjects::UpdateRec",
                    [] {
                        return address(REL::RelocationID(145470, 2229528));
                    },
                    { "48895C2420", "48895C2418", "48895C2418", "48895C2420" },
                    "0! 1?NiAVObject" },
                { "BGSDestructibleObjectForm::DamageObject (2)",
                    [] {
                        return address(REL::VariantID(210663, 2192675, 0x141210));
                    },
                    { "4C8BDC45884B20", "4C8BDC45884B20", "4C8BDC45884B20", "4C8BDC45884B20" },
                    "0! 1=TESObjectREFR x0 3b",
                    re::WatchShape::ThisIntFloat },
                { "PlayerCharacter::UpdateHighSpeedLoadingFlag",
                    [] {
                        return address(REL::VariantID(999772, 2233199, 0xF273D0));
                    },
                    { "48895C2418", "48895C2418", "48895C2418", "48895C2418" },
                    "0=PlayerCharacter" },
                { "TESObjectCELL::QueueGrassData",
                    [] {
                        return address(REL::RelocationID(714474, 2200438));
                    },
                    { "4883EC284883795800", "4883EC284883795800", "4883EC284883795800", "4883EC284883795800" },
                    "0=TESObjectCELL" },
                { "ViewCaster::IsActivatable",
                    [] {
                        return address(REL::VariantID(1263461, 2219555, 0x9D2E30));
                    },
                    { "488BC448895808", "48895C2408", "48895C2408", "488BC448895808" },
                    "0! 1?TESObjectREFR rb" },
                { "BShkbAnimationGraph::SetVariableImpl (NiPoint3)",
                    [] {
                        return address(REL::RelocationID(297320, 2256878));
                    },
                    { "4883EC38F3410F1000", "4883EC38F3410F1000", "4883EC38F3410F1000", "4883EC38F3410F1000" },
                    "0=BShkbAnimationGraph 1n 2! rb" },
                { "BShkbAnimationGraph::SetVariableImpl (NiQuaternion)",
                    [] {
                        return address(REL::VariantID(909048, 2256879, 0x16AE440));
                    },
                    { "4883EC38F3410F104004", "4883EC38F3410F104004", "4883EC38F3410F104004", "4883EC38F3410F104004" },
                    "0=BShkbAnimationGraph 1n 2! rb" },
                { "BShkbAnimationGraph::GetVariableImpl (bool)",
                    [] {
                        return address(REL::VariantID(815875, 2256880, 0x16AE4B0));
                    },
                    { "", "48895C2410", "48895C2410", "" },
                    "0=BShkbAnimationGraph 1n 2! rb" },
                { "BShkbAnimationGraph::GetVariableImpl (float)",
                    [] {
                        return address(REL::VariantID(1254547, 2256881, 0x16AE4C0));
                    },
                    { "", "48895C2410", "48895C2410", "" },
                    "0=BShkbAnimationGraph 1n 2! rb" },
                { "BShkbAnimationGraph::GetVariableImpl (int)",
                    [] {
                        return address(REL::VariantID(110974, 2256882, 0x16AE4D0));
                    },
                    { "", "48895C2410", "48895C2410", "" },
                    "0=BShkbAnimationGraph 1n 2! rb" },
                { "BSResource::RegisterStreamAt",
                    [] {
                        return address(REL::RelocationID(210839, 2269497));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0! 1=BSResource::Location" },
                { "bhkStream::LoadBinary",
                    [] {
                        return address(REL::VariantID(928590, 2278474, 0x1E42F10));
                    },
                    { "4C8BDC49895310", "4C8BDC49895310", "4C8BDC49895310", "4C8BDC49895310" },
                    "0=NiStream" },
                { "BSClothExtraData::CreateInstance",
                    [] {
                        return address(REL::RelocationID(1470471, 2278305));
                    },
                    { "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20" },
                    "0=BSClothExtraData 1=NiAVObject 2! 3?NiAVObject rb" },
                { "hclWorld::addClothInstance",
                    [] {
                        return address(REL::RelocationID(301316, 2278747));
                    },
                    { "4053554155", "4053554155", "4053554155", "4053554155" },
                    "0=hclWorld 1=hclClothInstance" },
                { "BSPrecomputedVisibility::TestDynamicObjects",
                    [] {
                        return address(REL::VariantID(162587, 2317383, 0));
                    },
                    { "48895C2408", "4055564154", "4055564154", "" },
                    "0! 1=NiCamera 3b" },
                { "TESObjectREFR::GetSplineGenerationParams",
                    [] {
                        return address(REL::RelocationID(1187357, 2201120));
                    },
                    { "488BC448895810", "488BC448895810", "488BC448895810", "488BC448895810" },
                    "0=TESObjectREFR 1!" },
                { "hknpPhysicsSystemData::ScaleSystem",
                    [] {
                        return address(REL::RelocationID(1350542, 2278059));
                    },
                    { "4C89442418", "4C89442418", "4C89442418", "4C89442418" },
                    "0=hknpPhysicsSystemData 1=hknpPhysicsSystemData 2!" },
                { "ExtraCombinedRefs::ctor",
                    [] {
                        return address(REL::RelocationID(520544, 0));
                    },
                    { "48895C2408", "", "", "48895C2408" },
                    "0=ExtraCombinedRefs r=ExtraCombinedRefs" },
                { "hclWorld::ctor",
                    [] {
                        return address(REL::RelocationID(90502, 2278744));
                    },
                    { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    "0=hclWorld 1! r=hclWorld" },
                { "hclWorld::calcStepBufferSize",
                    [] {
                        return address(REL::RelocationID(948136, 2278755));
                    },
                    { "4883EC284C8D4C2448", "4883EC284C8D4C2448", "4883EC284C8D4C2448", "4883EC284C8D4C2448" },
                    "0=hclWorld" },
            };
            return all;
        }

        std::string objectWrong(const std::uint64_t a_object, const std::string_view a_class, const std::string_view a_what)
        {
            const auto* object = reinterpret_cast<const void*>(a_object);
            return r31_common::isA(object, a_class) ? "" : std::format("{} is a {}, not a {}", a_what, className(object), a_class);
        }

        std::string boolWrong(const std::uint64_t a_value, const std::string_view a_what)
        {
            return (a_value & 0xFF) <= 1 ? "" : std::format("{} is {}, not a bool", a_what, a_value & 0xFF);
        }

        std::string floatWrong(const float a_value, const std::string_view a_what)
        {
            return std::isfinite(a_value) ? "" : std::format("{} is no number", a_what);
        }

        std::string nameWrong(const std::uint64_t a_name, const std::string_view a_what)
        {
            const auto entry = REL::guarded_read<std::uintptr_t>(a_name);
            if (!entry) {
                return std::format("{} is no name", a_what);
            }
            // a name is a pointer into the string pool, whose text a plain read of a wrong argument would crash on
            const auto text = *entry ? reinterpret_cast<const RE::BSFixedString*>(a_name)->c_str() : "";
            const auto first = REL::guarded_read<char>(text);
            return first && (*first == 0 || static_cast<unsigned char>(*first) >= 0x20) ? "" : std::format("{} is no name", a_what);
        }

        /**
         * Why a call doesn't hold one word of Row::checks, or nothing.
         */
        std::string wrongWith(const Call& a_call, std::string_view a_check)
        {
            if (a_check.starts_with('o')) {
                return re::runtimeIndex() == 1 || re::runtimeIndex() == 2 ? "" : wrongWith(a_call, a_check.substr(1));
            }
            const bool result = a_check.starts_with('r');
            if (a_check.starts_with('x')) {
                return floatWrong(a_call.floats[a_check[1] - '0'], std::format("float {}", a_check.substr(1)));
            }
            const auto index = result ? 0 : static_cast<std::size_t>(a_check[0] - '0');
            const auto value = result ? a_call.result : a_call.args[index];
            const auto what = result ? std::string("the result") : std::format("argument {}", index);
            const auto kind = a_check[1];
            const auto rest = a_check.substr(2);
            switch (kind) {
            case 'b':
                return boolWrong(value, what);
            case '#':
                return value <= 0xFFFFFFFF ? "" : objectWrong(value, rest, what);
            case 'n':
                return nameWrong(value, what);
            case 'f':
                return floatWrong(std::bit_cast<float>(static_cast<std::uint32_t>(value)), what);
            case '!':
                return value ? "" : what + " is null";
            case '=':
                return objectWrong(value, rest, what);
            case '?':
                return value ? objectWrong(value, rest, what) : "";
            case '*': {
                const auto held = REL::guarded_read<std::uint64_t>(value);
                if (!held) {
                    return what + " points at nothing";
                }
                return *held ? objectWrong(*held, rest.substr(1), what) : "";
            }
            default:
                return std::format("no such check: {}", a_check);
            }
        }

        std::string wrongWithAny(const Call& a_call, std::string_view a_checks)
        {
            while (!a_checks.empty()) {
                const auto end = a_checks.find(' ');
                if (auto wrong = wrongWith(a_call, a_checks.substr(0, end)); !wrong.empty()) {
                    return wrong;
                }
                a_checks = end == std::string_view::npos ? std::string_view{} : a_checks.substr(end + 1);
            }
            return {};
        }

        /**
         * Whether the checks look at more than null pointers: only then does a call say that the arguments are the declared ones.
         */
        bool judges(std::string_view a_checks)
        {
            const bool isNew = re::runtimeIndex() == 1 || re::runtimeIndex() == 2;
            while (!a_checks.empty()) {
                const auto end = a_checks.find(' ');
                const auto word = a_checks.substr(0, end);
                if (!word.ends_with('!') && !(isNew && word.starts_with('o'))) {
                    return true;
                }
                a_checks = end == std::string_view::npos ? std::string_view{} : a_checks.substr(end + 1);
            }
            return false;
        }

        re::WatchSpec specOf(const Row& a_row)
        {
            return { .binding = a_row.binding, .function = a_row.function(), .prologues = a_row.prologues, .shape = a_row.shape };
        }

        std::vector<std::unique_ptr<Judged>>& judgedCalls()
        {
            static std::vector<std::unique_ptr<Judged>> judged;
            return judged;
        }

        /**
         * Whether a row's watch waits for the probe's first run: the mod Upscaling (1.11.240) copies this function's start after
         * the bench has loaded, and its copy of a watched one leaves out the first instruction, which crashes the first frame.
         * Once the mod's jump is there, the watch isn't written and the row says so.
         */
        bool waitsForRun(const Row& a_row)
        {
            return a_row.binding == "BSImagespaceShaderLensFlare::RenderLensFlare";
        }

        /**
         * Writes a row's watch and has it judge its first calls right after they ran, while the arguments still live.
         */
        void watchRow(const Row& a_row, Judged& a_own, const bool a_atLoad)
        {
            auto& watch = re::installWatch(specOf(a_row), a_atLoad);
            if (!watch.written()) {
                return;
            }
            watch.setAfter([&own = a_own, &row = a_row](const Call& a_call) {
                if (own.held.load(std::memory_order_relaxed) >= JUDGED_CALLS) {
                    return;
                }
                const auto wrong = wrongWithAny(a_call, row.checks);
                const std::scoped_lock lock(own.lock);
                if (wrong.empty()) {
                    ++own.held;
                } else if (own.wrong.empty()) {
                    own.wrong = wrong;
                }
            });
        }

        /**
         * Writes the watches, once a session, but for the ones that wait.
         */
        void watchAll()
        {
            auto& judged = judgedCalls();
            if (!judged.empty()) {
                return;
            }
            for (const auto& row : rows()) {
                auto& own = *judged.emplace_back(std::make_unique<Judged>());
                if (!row.prologues[re::runtimeIndex()].empty() && !waitsForRun(row)) {
                    watchRow(row, own, true);
                }
            }
        }

        Step watch(Context& ctx)
        {
            if (judgedCalls().empty()) {
                return Step::skip("the watches weren't written at plugin load");
            }
            if (ctx.step() == 0) {
                for (std::size_t i = 0; i < rows().size(); ++i) {
                    if (waitsForRun(rows()[i]) && !rows()[i].prologues[re::runtimeIndex()].empty()) {
                        watchRow(rows()[i], *judgedCalls()[i], false);
                    }
                }
            }
            if (ctx.step() < 30) {
                return Step::next();
            }
            std::uint32_t seen = 0;
            std::uint32_t here = 0;
            std::string wrong;
            for (std::size_t i = 0; i < rows().size(); ++i) {
                const auto& row = rows()[i];
                if (row.prologues[re::runtimeIndex()].empty()) {
                    continue;
                }
                ++here;
                const std::string name(row.binding);
                const auto& watch = re::installWatch(specOf(row));
                if (!watch.written()) {
                    ctx.note(name, "no hook: " + watch.failure());
                    continue;
                }
                auto& judged = *judgedCalls()[i];
                const std::scoped_lock lock(judged.lock);
                // RoundClose takes no note that starts with "not judged" as a proof
                ctx.note(name, std::format("{}{} calls", judges(row.checks) || watch.calls() == 0 ? "" : "not judged, no argument has a type to check: ", watch.calls()));
                if (!judged.wrong.empty()) {
                    wrong += std::format("{}{}: {} ({} calls held)", wrong.empty() ? "" : "; ", name, judged.wrong, judged.held.load());
                } else if (judged.held > 0) {
                    ++seen;
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return seen ? Step::pass(std::format("{} of {} functions seen, each called as declared", seen, here)) : Step::skip("the engine called none of them");
        }
    }

    REBENCH_PROBE("R31", "watch-functions", Safety::Mutating,
        {
            .kind = Kind::Load,
            .frameBudget = 60,
            .description = "the engine's own calls of the round's functions since the game started, each judged by its arguments while it ran: run it after the scenes that "
                           "make them",
            .atLoad = watchAll,
        },
        watch);
}
