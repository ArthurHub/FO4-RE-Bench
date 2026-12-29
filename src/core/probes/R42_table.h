#pragma once

// The functions the R42 probes watch: where each is, and the whole instructions a hook on its start replaces (1.10.163, 1.10.984,
// 1.11.240, VR). Empty where that version has no such function, or no room for a hook.

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string_view>
#include <utility>

#include "core/re/EffectWatch.h"

namespace re_bench::probe::r42
{
    struct Place
    {
        std::uintptr_t (*function)();
        std::array<std::string_view, 4> prologues;
    };

    inline const std::map<std::string_view, Place>& places()
    {
        // clang-format off
        static const std::map<std::string_view, Place> all{
            { "ExtraAliasInstanceArray::SaveGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1301296, 2191298) }.address(); }, { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" } } },
            { "ExtraKeywords::SaveGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1265117, 2191404) }.address(); }, { "488BC45553", "488BC45553", "488BC45553", "488BC45553" } } },
            { "ExtraTextDisplayData::SaveGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1520345, 2191326) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "TESForm::SaveGameUnloadedFormData", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1179587, 2193099, 0x159D50) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BGSRefAliasInstanceData::LoadGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1414277, 2191283) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BGSPlayerMusicChanger::Revert", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(482479, 2232684) }.address(); }, { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" } } },
            { "TESFile::SetDependenciesChecked", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(702680, 2192511) }.address(); }, { "4889742418", "4889742418", "4889742418", "4889742418" } } },
            { "BSStream::Load", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(160035, 2276168) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSSystemFileStreamer::Streamer::WaitOnSignalCount", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(316643, 2268849) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "EyeTrackingService::TrackTargetFor", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1137752, 2219240) }.address(); }, { "40534883EC30", "41564883EC30", "41564883EC30", "40534883EC30" } } },
            { "EyeTrackingService::ChangeEyeTarget", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(740637, 2219238) }.address(); }, { "40554883EC40", "41544883EC40", "41544883EC40", "40554883EC40" } } },
            { "TESObjectREFR::SetSequencePosition", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(854236, 2200766) }.address(); }, { "405541544155", "405541544155", "405541544155", "405541544155" } } },
            { "Actor::GetAttackArray", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(849116, 2231105) }.address(); }, { "405356574883EC20", "405356574883EC20", "405356574883EC20", "405356574883EC20" } } },
            { "Actor::UpdateLowMovement", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(404578, 2229754) }.address(); }, { "48895C2420", "4889742420", "4889742420", "48895C2420" } } },
            { "BGSScene::CopyInheritedPhasesAndActions", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1106085, 2206829) }.address(); }, { "40534883EC40", "4C8BDC4155", "4C8BDC4155", "40534883EC40" } } },
            { "BSGraphics::Renderer::DrawInstancedTriShape", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1240292, 2276849, 0x1D8ECA0) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "Precipitation::RenderOcclusionMapImpl", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(856638, 2208823, 0x6350C0) }.address(); }, { "488BC4554156", "488BC4554157", "488BC4554157", "488BC4554156" } } },
            { "BSShaderAccumulator::RenderGroup", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x281E400) }.address(); }, { "", "", "", "48896C2418" } } },
            { "BSGraphics::Renderer::DrawHiddenAreaMesh", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x1D97650) }.address(); }, { "", "", "", "40554883EC40" } } },
            { "BSGraphics::State::UpdateTemporalData", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(376068, 2277095, 0x1DAA1B0) }.address(); }, { "40574883EC20", "40574883EC40", "40574883EC40", "40574883EC20" } } },
            { "BSGraphics::State::UpdateAllPreviousFrameCameraData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(875771, 2277089) }.address(); }, { "4883EC2848894C2430", "8B8150010000", "8B8150010000", "48895C2418" } } },
            { "BSGraphics::Renderer::Begin", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(288964, 2276833, 0x1D8D860) }.address(); }, { "415441564883EC68", "405541544157", "405541544157", "415441564883EC68" } } },
            { "DrawWorld::Begin", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(502840, 2318286, 0x2841530) }.address(); }, { "488BC4534881ECB0000000", "488BC4534881ECB0000000", "488BC4534881ECB0000000", "4881EC98000000" } } },
            { "BSBatchRenderer::BeginPass", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x2891280) }.address(); }, { "", "", "", "48895C2408" } } },
            { "BSBatchRenderer::RenderPassImmediatelyVR", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x2891040) }.address(); }, { "", "", "", "4889742420" } } },
            { "BSShader::BeginTechniqueVR", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x2814BE0) }.address(); }, { "", "", "", "48895C2408" } } },
            { "BGSCharacterTint::Entries::SetEntryData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1092649, 2196512) }.address(); }, { "4C8BDC5355", "405741544155", "405741544155", "4C8BDC5355" } } },
            { "BSFaceGenNiNode::UpdateMorphing", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(317245, 2209487) }.address(); }, { "48895C2420", "48895C2420", "48895C2420", "48895C2420" } } },
            { "BSFaceGenNiNode::UpdateAllChildrenMorphData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(213436, 2209481) }.address(); }, { "4C8BDC534881EC90000000", "4C8BDC534881EC90000000", "4C8BDC534881EC90000000", "4C8BDC534881EC90000000" } } },
            { "BSFaceGenUtils::PrepareHeadPart", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(840416, 2209534) }.address(); }, { "48894C2408", "48894C2408", "48894C2408", "48894C2408" } } },
            { "BSD3DResourceCreator::AddBufferToCreate", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(604491, 2277417) }.address(); }, { "48895C2408", "405741544155", "405741544155", "48895C2408" } } },
            { "BSD3DResourceCreator::CreateBufferRequested", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1579954, 2277441, 0x1DD4050) }.address(); }, { "40564883EC50", "40564883EC50", "40564883EC50", "40564883EC50" } } },
            { "BSD3DResourceCreator::CreateSRVRequested", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(858265, 2277448, 0x1DD4980) }.address(); }, { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" } } },
            { "BSD3DResourceCreator::ReleaseBufferRequested", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1283253, 2277450) }.address(); }, { "48895C2408", "405741544155", "405741544155", "48895C2408" } } },
            { "BSGraphics::CreateStreamingDDSTexture", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(823682, 2277293) }.address(); }, { "48895C2418", "4889542410", "4889542410", "48895C2418" } } },
            { "BSGraphics::Renderer::CreateTextureArrayLike", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1056734, 2276934) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSGraphics::Renderer::StreamingTextureUpgrade", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(580617, 2277276) }.address(); }, { "415641574883EC28", "405541574883EC28", "405541574883EC28", "415641574883EC28" } } },
            { "BSGraphics::Renderer::CreateStreamingTextureArraySlice", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(165734, 2276937) }.address(); }, { "48895C2408", "4056574156", "4056574156", "48895C2408" } } },
            { "BSGraphics::Renderer::CreateTextureStreamData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(279232, 2277265) }.address(); }, { "44894C2420", "44894C2420", "44894C2420", "44894C2420" } } },
            { "NiTexture::CreateStreaming", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1189766, 2270137) }.address(); }, { "48895C2410", "48895C2408", "48895C2408", "48895C2410" } } },
            { "BSResource::Archive2::Index::AddDataFile", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(270048, 2269366) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "Scaleform::Render::TreeNode::SetMatrix", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(296525, 2290678) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "Scaleform::Render::TreeRoot::SetViewport", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1530610, 2290685) }.address(); }, { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } } },
            { "Scaleform::Render::TreeContainer::Insert", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1366481, 2290665) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSCullingGroup::StartAdding", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1549363, 2317633) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSCullingGroup::Cleanup", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(519696, 2275920) }.address(); }, { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } } },
            { "BSCullingGroup::Add", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1175493, 2275917) }.address(); }, { "48895C2420", "48895C2420", "48895C2420", "48895C2420" } } },
            { "BSCullingGroup::AddP1", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(357475, 2275927) }.address(); }, { "48895C2408", "4C89442418", "4C89442418", "48895C2408" } } },
            { "BSMultiStreamInstanceTriShape::AddInstances", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(572756, 2275764, 0x1D432C0) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSMultiStreamInstanceTriShape::CullGroups", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(324948, 2275776, 0x1D44700) }.address(); }, { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" } } },
            { "BSPackedCombinedGeomDataExtra::BuildTriShapeData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(503821, 2318210) }.address(); }, { "488BC44C894018", "488BC44C894018", "488BC44C894018", "488BC44C894018" } } },
            { "BSPackedCombinedGeomDataExtra::BuildMergeInstancedTriShapeData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(657056, 2318211) }.address(); }, { "4C89442418", "4C89442418", "4C89442418", "4C89442418" } } },
            { "ShadowSceneNode::ProcessQueuedLights", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1369106, 2317467) }.address(); }, { "48895C2410", "488BC448895010", "488BC448895010", "48895C2410" } } },
            { "ShadowSceneNode::RemoveQueuedLight", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(160251, 2317465) }.address(); }, { "48895C2408", "41564883EC40", "41564883EC40", "48895C2408" } } },
            { "ShadowSceneNode::UpdateQueuedLight", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(222957, 2317472) }.address(); }, { "4889742420", "4889542410", "4889542410", "4889742420" } } },
            { "ShadowSceneNode::SetPortalGraph", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(152805, 2317496) }.address(); }, { "4889542410", "488BC448895010", "488BC448895010", "4889542410" } } },
            { "ShadowSceneNode::RemoveDecal", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(42224, 2317461) }.address(); }, { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } } },
            { "BSLight::AddFadeNodeLocked", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1210164, 2318420) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSLight::UpdateGoboProjection", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(920980, 2318438, 0x286FC30) }.address(); }, { "48895C2410", "488BC448895810", "488BC448895810", "48895C2410" } } },
            { "BSDeferredDecal::DecalShaderData::Set", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1422094, 2318403, 0x28643B0) }.address(); }, { "40534883EC30", "40534883EC30", "40534883EC30", "40534883EC30" } } },
            { "BSShadowLight::ctor", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(162780, 2319304, 0x2931240) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSShadowFrustumLight::ctor", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(191363, 2319635, 0x29120E0) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSShadowParabolicLight::ctor", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1166515, 2319644, 0x2915210) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSShadowDirectionalLight::ctor", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1113565, 2319332, 0x290CC30) }.address(); }, { "488BC45356", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BSPrecomputedVisibility::MultiCellVisibilityData::RegisterDynamicObject", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(272586, 2317373) }.address(); }, { "405641554156", "405641554156", "405641554156", "405641554156" } } },
            { "BSPrecomputedVisibility::MultiCellVisibilityData::UnregisterDynamicObject", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(697930, 2317374) }.address(); }, { "405641554156", "405641554156", "405641554156", "405641554156" } } },
            { "BSPrecomputedVisibility::MultiCellVisibilityData::TrySwapTomes", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1377511, 2317369, 0x277DA00) }.address(); }, { "40574883EC20", "40574883EC20", "40574883EC20", "40574883EC20" } } },
            { "BSPrecomputedVisibility::BSVisDB::Request", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(610876, 2318164) }.address(); }, { "48895C2410", "48895C2418", "48895C2418", "48895C2410" } } },
            { "BGSCombinedCellGeometryDB::UpdateRequest", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(739340, 2199268) }.address(); }, { "44894C2420", "44894C2420", "44894C2420", "44894C2420" } } },
            { "BSScript::Internal::VirtualMachine::AttemptFunctionCall", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1500402, 2315231) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSScript::Internal::VirtualMachine::AttemptFunctionReturn", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(4306, 2315232) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSScript::Internal::CodeTasklet::ReturnFromFunction", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(891214, 2315661) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSScript::Internal::VirtualMachine::PopNextStackToResume", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(121235, 2315250) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "GameVM::DispatchPostRenderCalls", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(890788, 2251306) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "GameVM::DispatchRenderSafeCalls", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1343068, 2251305) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "GameVM::LoadGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(428960, 2251331) }.address(); }, { "415441564883EC68", "415441564883EC68", "415441564883EC68", "415441564883EC68" } } },
            { "BSScript::CreateVirtualMachine", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(424587, 2314605) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSScript::ObjectTypeInfo::Clear", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(40343, 2314544) }.address(); }, { "488BC4885010", "405355574154", "405355574154", "488BC4885010" } } },
            { "BSScript::ObjectTypeInfo::CopyFromLinkedData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(210398, 2314545) }.address(); }, { "4C89442418", "4C89442418", "4C89442418", "4C89442418" } } },
            { "BSScript::Internal::VirtualMachine::PreSave", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 2315264, 0x2712590) }.address(); }, { "", "48895C2418", "48895C2418", "4055535657" } } },
            { "BSScript::Internal::WritableStringTable::AddToStringTable", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(178219, 2314802) }.address(); }, { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } } },
            { "BSScript::Internal::WritableStringTable::Write", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1387067, 2314804, 0x26DCFC0) }.address(); }, { "48895C2408", "4053564154", "4053564154", "48895C2408" } } },
            { "BSScript::Internal::WritableStringTable::WriteString", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(934731, 2314805) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BSScript::Internal::WritableTypeTable::AddToTypeTable", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1432949, 2314820) }.address(); }, { "405356574155", "4053574156", "4053574156", "405356574155" } } },
            { "BSScript::Object::PreSave", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(216040, 2314432) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSScript::Variable::PreSave", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(287744, 2314479) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSScript::Object::SaveObject", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(999940, 2314433) }.address(); }, { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" } } },
            { "BSScript::Object::LoadObject", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(745082, 2314435) }.address(); }, { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" } } },
            { "BSGeometry::CopyMembers", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(343352, 2270391) }.address(); }, { "48896C2418", "48896C2418", "48896C2418", "48896C2418" } } },
            { "BSTriShape::CopyMembers", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1025408, 2270509) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSShaderProperty::CopyMembers", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(791618, 2316259) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "NiTimeController::CopyMembers", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(596875, 2270160) }.address(); }, { "4055564883EC28", "4055564883EC28", "4055564883EC28", "4055564883EC28" } } },
            { "BSDynamicTriShape::SetDynamicDataSize", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(101430, 2270752) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "NiParticleSystem::UpdateSystemTransform", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(965631, 2273759) }.address(); }, { "80B99E01000000", "80B99E01000000", "80B99E01000000", "80B9EE01000000" } } },
            { "BSShaderManager::SetExternalEmittanceRecurse", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(591313, 2316545) }.address(); }, { "4883EC284885C9", "4883EC284885C9", "4883EC284885C9", "4883EC284885C9" } } },
            { "BSEffectShaderMaterial::LoadTextures", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1047095, 2318776) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BSShaderPropertyLightData::AttachLight", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(37746, 2319060) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BSShaderData::CopyTemplateData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1570304, 2316354) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BSShaderData::SetupEffectShaderProperty", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(583873, 2316343) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "Precipitation::CreatePrecip", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(338325, 2208822) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSRenderPass::SetLights", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(231947, 2318682, 0x28904B0) }.address(); }, { "48895C2408", "4055564156", "4055564156", "48895C2408" } } },
            { "BSRenderPass::ctorVR", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x2890350) }.address(); }, { "", "", "", "40534883EC20" } } },
        };
        // clang-format on
        return all;
    }

    /**
     * A watched function by its binding's name: a name that isn't in the table stops the load, as no probe should lose a row quietly.
     */
    inline re::EffectRow row(const std::string_view a_binding, const Needs a_needs, std::function<re::Judge(const re::WatchCall&)> a_start,
        const re::WatchShape a_shape = re::WatchShape::Ints)
    {
        const auto& place = places().at(a_binding);
        return { .binding = a_binding, .function = place.function, .prologues = place.prologues, .needs = a_needs, .start = std::move(a_start), .shape = a_shape };
    }
}
