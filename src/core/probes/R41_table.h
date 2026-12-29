#pragma once

// The functions the R41 probes watch: where each is, and the whole instructions a hook on its start replaces (1.10.163, 1.10.984,
// 1.11.240, VR). Empty where that version has no such function, or no room for a hook.

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string_view>
#include <utility>

#include "core/re/EffectWatch.h"

namespace re_bench::probe::r41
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
            { "AIProcess::CheckForNewPackagePriv", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(463097, 2231649) }.address(); }, { "405556574156", "48895C2410", "48895C2410", "405556574156" } } },
            { "AIProcess::CheckForNewPackage", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(609985, 2231539) }.address(); }, { "48895C2408", "48896C2420", "48896C2420", "48895C2408" } } },
            { "Actor::InitiateMovementBlockedPackage", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(588609, 2229815) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "Actor::RemoveActorWornItem", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1275286, 2230483, 0xE11E00) }.address(); }, { "4489442418", "4489442418", "4489442418", "4489442418" } } },
            { "Actor::InitializeChairBedQuickPosition", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(916591, 2229727) }.address(); }, { "40555657488DAC2450FFFFFF", "40555657488D6C24C0", "40555657488D6C24C0", "40555657488DAC2450FFFFFF" } } },
            { "Actor::CreateDismemberedLimbs", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1033243, 2230063) }.address(); }, { "405341554883EC38", "4053564883EC38", "4053564883EC38", "405341554883EC38" } } },
            { "TESActorBaseData::CalcTemplateForRef", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(382446, 2192884) }.address(); }, { "4488442418", "4488442418", "4488442418", "4488442418" } } },
            { "AIProcess::FadeUpdate", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(175926, 2231941) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "AIProcess::CalculateLightValue", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1060452, 2232431) }.address(); }, { "405553564156", "405553564157", "405553564157", "405553564156" } } },
            { "bhkCharacterController::IntegrateStep", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(184333, 2278243, 184333, 4492556) }.address(); }, { "F30F108108030000", "F30F108108030000", "F30F108108030000", "F30F108108030000" } } },
            { "ProcessLists::UpdateClothLOD", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(440241, 2234079) }.address(); }, { "4053554883EC68", "4055574883EC68", "4055574883EC68", "4053564883EC68" } } },
            { "Actor::ModifyMovementTypeBasedOnAnimationState", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(986686, 2230293) }.address(); }, { "488BC455488D68A1", "488BC455488D68A1", "488BC455488D68A1", "488BC455488D68A1" } } },
            { "Actor::ModifyMovementTypeBasedOnCurrentState", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1149924, 2230530) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "ProcessLists::NullOutActorInCrimeList", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1071518, 2234041) }.address(); }, { "4C8BDC4155", "415441554883EC58", "415441554883EC58", "4C8BDC4155" } } },
            { "ActorValueInfo::ctor", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1469980, 2209711) }.address(); }, { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } } },
            { "TESAIForm::LoadGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(780477, 2192962) }.address(); }, { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" } } },
            { "PlayerCamera::Revert", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(44384, 2248413, 0x12CF910) }.address(); }, { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } } },
            { "PlayerCamera::LoadGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(617926, 2248412, 0x12CF4E0) }.address(); }, { "405356574157", "488BC45553", "488BC45553", "405356574157" } } },
            { "PlayerCamera::SaveGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(168565, 2248411, 0x12CEEF0) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "PlayerCharacter::UpdateCamera", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(775548, 2232922, 0xF07720) }.address(); }, { "40574883EC60", "4053574883EC58", "4053574883EC58", "405356574883EC50" } } },
            { "TES::SetWorldSpace", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1217659, 2192046) }.address(); }, { "4883EC484889742468", "4883EC484889742468", "4883EC484889742468", "4883EC484889742468" } } },
            { "TES::LoadInterior", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1096651, 2192047) }.address(); }, { "4053555657", "4C89442418", "4C89442418", "4053555657" } } },
            { "TES::LeaveInterior", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1386854, 2192048) }.address(); }, { "488BC4534883EC70", "48895C2410", "48895C2410", "488BC4534883EC70" } } },
            { "TES::DetachGridCells", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(98738, 2192160, 0x100110) }.address(); }, { "40574883EC20", "40574883EC20", "40574883EC20", "40574883EC20" } } },
            { "TES::HandleQueuedLoadedAreaShift", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(431181, 2192025, 0xF5DE0) }.address(); }, { "40534883EC60", "40564881EC80000000", "40564881EC80000000", "40534883EC70" } } },
            { "GridCellArray::AttachToWorld", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1154471, 2194581) }.address(); }, { "48895C2410", "4056574157", "4056574157", "48895C2410" } } },
            { "GridCellArray::AttachAllLand3D", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1354567, 2194578) }.address(); }, { "41564883EC30", "41564883EC30", "41564883EC30", "41564883EC30" } } },
            { "GridCellArray::PerformQueuedCellAttachDetach", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(833533, 2194587) }.address(); }, { "4053574883EC28", "4055574883EC28", "4055574883EC28", "4053574883EC28" } } },
            { "BGSTerrainNode::BuildCellCache", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1079398, 2213679) }.address(); }, { "48895C2418", "4889542410", "4889542410", "48895C2418" } } },
            { "BGSTerrainChunk::Attach", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1118335, 2213538) }.address(); }, { "48895C2420", "48895C2420", "48895C2420", "48895C2420" } } },
            { "BGSTerrainChunk::Detach", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(824959, 2213540) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BGSTerrainChunk::Prepare", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1339886, 2213552) }.address(); }, { "4055574154", "4C8BDC5557", "4C8BDC5557", "4055574154" } } },
            { "BSNavmeshGrid::Read", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(456726, 2302219) }.address(); }, { "48895C2420", "48895C2418", "48895C2418", "48895C2420" } } },
            { "NavMeshObstacleCoverManager::ctor", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(463901, 2196118, 0x26CBA0) }.address(); }, { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } } },
            { "TESWaterSystem::AddWater", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1169411, 2213934) }.address(); }, { "488BC44C894018", "488BC44C894018", "488BC44C894018", "488BC44C894018" } } },
            { "TESWaterSystem::AddWaterRecurse", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(558036, 2213933) }.address(); }, { "4883EC48488B442470", "4883EC48488B442470", "4883EC48488B442470", "4883EC48488B442470" } } },
            { "TESWaterSystem::RemoveWaterRecurse", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(406469, 2213936) }.address(); }, { "4883EC28488BCA", "4883EC28488BCA", "4883EC28488BCA", "4883EC28488BCA" } } },
            { "TESWaterSystem::RemoveLODWater", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1357255, 2213948) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "TESObjectREFR::AddWaterRefToWaterSystem", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1524174, 2201187) }.address(); }, { "41564883EC40", "41564883EC40", "41564883EC40", "41564883EC40" } } },
            { "TESWaterForm::SetWaterMaterial", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1044460, 2202769) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "Actor::AddCrimeTrackingFactionCrimeGold", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(893081, 2230103) }.address(); }, { "", "", "", "" } } },
            { "PlayerCamera::MovePhysicsBodyToWorld", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(758667, 2248395, 0x12CE290) }.address(); }, { "", "", "", "" } } },
            { "TESWaterSystem::AddLODWater", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(759998, 2213947) }.address(); }, { "", "", "", "" } } },
            { "TESWorldSpace::AssignPersistentRefsToCell", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(190856, 2202915) }.address(); }, { "", "", "", "" } } },
            { "ValueModifierEffect::ModifyActorValue", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(703726, 2226901) }.address(); }, { "", "", "", "" } } },
            { "TESObjectCELL::AttachToWorld", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1105920, 2200231) }.address(); }, { "4C8BDC534156", "488BC4534155", "488BC4534155", "4C8BDC534156" } } },
            { "TESObjectCELL::Detach", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1226169, 2200400) }.address(); }, { "4C8BDC5553", "488BC45553", "488BC45553", "4C8BDC5553" } } },
            { "TESObjectCELL::CreateCellData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(917757, 2200190) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "TESObjectCELL::CreateWorld", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(21152, 2200459) }.address(); }, { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" } } },
            { "TESObjectCELL::MoveExteriorWorld", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1123706, 2200460) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "TESObjectCELL::LoadAndAttachVisibilityData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(558001, 2200383) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "TESObjectCELL::PerformCellNodeAttach", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(90562, 2200656, 0x3CB870) }.address(); }, { "48894C2408", "48894C2408", "48894C2408", "48894C2408" } } },
            { "TESObjectCELL::UpdateAllRefsLoaded", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(374552, 2200415) }.address(); }, { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } } },
            { "TESObjectCELL::ClearReference3D", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1084894, 2200327) }.address(); }, { "405355574154", "405355574154", "405355574154", "405355574154" } } },
            { "TESObjectCELL::LoadAllTempData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(657440, 2200376) }.address(); }, { "40564883EC40", "40574883EC40", "40574883EC40", "40564883EC40" } } },
            { "TESObjectLAND::Attach3D", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(40873, 2200047) }.address(); }, { "488BC4885010", "8854241055", "8854241055", "488BC4885010" } } },
            { "BGSGrassManager::RemoveCellGrass", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(334567, 2193857) }.address(); }, { "4889542410", "488BC448895010", "488BC448895010", "4889542410" } } },
            { "BGSGrassManager::AddCellGrass", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(171173, 2193854) }.address(); }, { "4C8BDC4D894318", "4C8BDC4D894318", "4C8BDC4D894318", "4C8BDC4D894318" } } },
            { "TESWorldSpace::AddCell", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(707641, 2202891) }.address(); }, { "4889542410", "4889542410", "4889542410", "4889542410" } } },
            { "TESWorldSpace::ReleaseCell", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(773166, 2202892) }.address(); }, { "405356574156", "4C8BDC5557", "4C8BDC5557", "405356574156" } } },
            { "TESWorldSpace::RemoveFromPersistentRefData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(539297, 2202906) }.address(); }, { "405355574157", "4889542410", "4889542410", "405355574157" } } },
            { "TESWorldSpace::CreatePortalGraph", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1367344, 2202899) }.address(); }, { "4053554157", "4053554157", "4053554157", "4053554157" } } },
            { "TESWorldSpace::ClearPortalGraph", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(621725, 2202900) }.address(); }, { "40534883EC50", "40534883EC30", "40534883EC30", "40534883EC50" } } },
            { "TESWorldSpace::AttachMultiBoundNodes", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1112348, 2202903) }.address(); }, { "40554883EC30", "41564883EC30", "41564883EC30", "40554883EC30" } } },
            { "TESWorldSpace::LoadLowResMaxHeightData", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(181666, 2202929, 0x480290) }.address(); }, { "405355564883EC20", "405355564883EC20", "405355564883EC20", "405355564883EC20" } } },
            { "CombatController::ctor", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1352385, 2216378) }.address(); }, { "48895C2410", "48895C2418", "48895C2418", "48895C2410" } } },
            { "CombatTargetSelectorStandard::ctor", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(730724, 2240421) }.address(); }, { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" } } },
            { "CombatController::UpdateTarget", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(62393, 2216403) }.address(); }, { "48895C2420", "4053574883EC48", "4053574883EC48", "48895C2420" } } },
            { "CombatController::AddCombatObject", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1415304, 2216442) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "CombatController::AddViewController", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1138755, 2216433) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "CombatController::UpdatePackageData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(445888, 2216408) }.address(); }, { "40574883EC40", "40574883EC20", "40574883EC20", "40574883EC40" } } },
            { "CombatInventory::AddRangedWeapon", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(179476, 2238360) }.address(); }, { "4C8BDC5556", "4C8BDC5556", "4C8BDC5556", "4C8BDC5556" } } },
            { "CombatProjectileAimController::StartFiring", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(601580, 2237371) }.address(); }, { "816134FFFEFFFF", "816134FFFEFFFF", "816134FFFEFFFF", "816134FFFEFFFF" } } },
            { "CombatBehaviorContextGun::StartFiring", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(853454, 2216142) }.address(); }, { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } } },
            { "Projectile::MoveForTime", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1438823, 2237048) }.address(); }, { "40574883EC50", "488BC4534881ECE0000000", "488BC4534881ECE0000000", "40574883EC50" } } },
            { "CombatGroup::StartSearch", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(760732, 2238189) }.address(); }, { "488BC45553", "488BC45356", "488BC45356", "488BC45553" } } },
            { "CombatGroup::FindTargetNearLocation", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(589410, 2238158) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "CombatGroup::CheckSplitGroupForTarget", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(693266, 2238110) }.address(); }, { "4889542410", "4889542410", "4889542410", "4889542410" } } },
            { "Explosion::SpawnExplosion", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1013178, 2236642) }.address(); }, { "4056574154", "4056574155", "4056574155", "4056574154" } } },
            { "Explosion::CreateLight", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(360666, 2236672, 0x1034440) }.address(); }, { "40534883EC50", "40534883EC50", "40534883EC50", "40534883EC50" } } },
            { "Explosion::CheckInit3D", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1166533, 2236681) }.address(); }, { "405556574156", "4055535657", "4055535657", "405556574156" } } },
            { "Explosion::ApplyImpactDecals", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1540997, 2236666) }.address(); }, { "40554154488DAC24C8F3FFFF", "48894C2408", "48894C2408", "40554154488DAC24C8F3FFFF" } } },
            { "BGSDestructibleObjectForm::DamageObject", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(210663, 2192675, 0x141210) }.address(); }, { "4C8BDC45884B20", "4C8BDC45884B20", "4C8BDC45884B20", "4C8BDC45884B20" } } },
            { "BSClothUtils::CreateClothFor3d", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1322043, 2278338) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BSClothExtraData::CreateInstance", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1470471, 2278305) }.address(); }, { "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20", "4C8BDC4D894B20" } } },
            { "BSClothExtraData::SetWorld", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(19064, 2278307) }.address(); }, { "405356574155", "405356574154", "405356574154", "405356574155" } } },
            { "BSClothExtraData::SetSettleOnTransitionToSim", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(638869, 0) }.address(); }, { "4533C0440FB6CA", "", "", "4533C0440FB6CA" } } },
            { "hclWorld::addClothInstance", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(301316, 2278747) }.address(); }, { "4053554155", "4053554155", "4053554155", "4053554155" } } },
            { "bhkStream::LoadBinary", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(928590, 2278474, 0x1E42F10) }.address(); }, { "4C8BDC49895310", "4C8BDC49895310", "4C8BDC49895310", "4C8BDC49895310" } } },
            { "hknpPhysicsSystemData::ScaleSystem", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1350542, 2278059) }.address(); }, { "4C89442418", "4C89442418", "4C89442418", "4C89442418" } } },
            { "AddStateMachineTemplateToMap", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1160523, 2257984) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "hknpWorld::PreCollide", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1492137, 2255741) }.address(); }, { "405641554883EC38", "405641554883EC38", "405641554883EC38", "405641554883EC38" } } },
            { "hknpWorld::GenerateCollideTasks", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1101628, 2255674) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "hknpWorld::GenerateSolveTasks", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(635523, 2255675) }.address(); }, { "405341564883EC28", "4053554883EC28", "4053554883EC28", "405341564883EC28" } } },
            { "hknpEaseConstraintsAction::LoosenConstraints", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1159472, 2260679) }.address(); }, { "488BC2488D5130", "488BC2C74128000080BF", "488BC2C74128000080BF", "488BC2488D5130" } } },
            { "hknpEaseConstraintsAction::RestoreConstraints", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(893490, 2260680) }.address(); }, { "0F57C0F30F115128", "0F57C0F30F115128", "0F57C0F30F115128", "0F57C0F30F115128" } } },
            { "TESObjectREFR::InitAnimation", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1314665, 2201485) }.address(); }, { "40574883EC70", "40574883EC70", "40574883EC70", "40574883EC70" } } },
            { "TESObjectREFR::AddObjectsAsLeveledItem", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(44391, 2200957) }.address(); }, { "488BC44C894820", "488BC44C894820", "488BC44C894820", "488BC44C894820" } } },
            { "BGSInventoryInterface::HandleItemRemoval", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(199722, 2194034) }.address(); }, { "48895C2418", "48895C2408", "48895C2408", "48895C2418" } } },
            { "TESObjectREFR::DamageObject", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(771685, 2200750) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "ExtraDataList::SaveGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(605470, 2190663) }.address(); }, { "48894C2408", "48894C2408", "48894C2408", "48894C2408" } } },
            { "BipedAnim::AttachSkinnedObject", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1575810, 2194388) }.address(); }, { "44894C2420", "44894C2420", "44894C2420", "44894C2420" } } },
            { "TESNPC::InitWornObject", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1374346, 2207455) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "TESNPC::InitParts", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1336090, 2207452) }.address(); }, { "48896C2418", "48896C2418", "48896C2418", "48896C2418" } } },
            { "BSFaceGenAnimationData::Update", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(3139, 2209139) }.address(); }, { "488BC448896818", "488BC45657", "488BC45657", "488BC448896818" } } },
            { "BSFaceGenUtils::BuildHeadNodeForNPC", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(615787, 2209533) }.address(); }, { "48894C2408", "48894C2408", "48894C2408", "48894C2408" } } },
            { "BSFaceGenUtils::CreateHeadHelper", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(159356, 2209355) }.address(); }, { "405741564157", "405741564157", "405741564157", "405741564157" } } },
            { "MagicCaster::ReleaseCast", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(549963, 2226293) }.address(); }, { "4056574156", "4056574156", "4056574156", "4056574156" } } },
            { "MagicItem::Preload", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(68426, 2189833) }.address(); }, { "40574883EC70", "405641574881EC88000000", "405641574881EC88000000", "40574883EC70" } } },
            { "VATS::SetMode", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(602086, 2237182, 0x1064F60) }.address(); }, { "4055564881EC98000000", "488BC45556", "488BC45556", "405341574883EC38" } } },
            { "VATSMenuPrivate::VatsMenuObj::SetMenuState", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1368828, 2224745, 0xBEE780) }.address(); }, { "48894C2408", "488BC45556", "488BC45556", "4056574883EC48" } } },
            { "VATSMenuPrivate::VatsMenuObj::SelectPart", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1376525, 2224746, 0xBEEBA0) }.address(); }, { "488BC45356", "48895C2418", "48895C2418", "405356574883EC20" } } },
            { "Interface3D::Renderer::UpdateLights", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(990334, 2222580, 0xB04D60) }.address(); }, { "488BC4554154", "488BC4554154", "488BC4554154", "488BC4554154" } } },
            { "Sky::Update", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1322941, 2208846) }.address(); }, { "4C8BDC5556", "4C8BDC5556", "4C8BDC5556", "4C8BDC5556" } } },
            { "TESFile::ReadFormHeader", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1583129, 2192562) }.address(); }, { "4889742410", "48895C2418", "48895C2418", "48895C2410" } } },
            { "TESDataHandler::ConstructObjectList", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1043280, 2192326) }.address(); }, { "48895C2418", "48895C2410", "48895C2410", "48895C2418" } } },
            { "TESDataHandler::FindAndInsertFiles", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1258854, 2192315) }.address(); }, { "405541544155", "405541544157", "405541544157", "405541544155" } } },
            { "TESDataHandler::InitAllForms", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(189223, 2192344) }.address(); }, { "48895C2410", "4053555657", "4053555657", "48895C2410" } } },
            { "Main::InitTES", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(708657, 2228911) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BGSAnimationSubGraphDataSingleton::RetrieveSubGraphData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1291992, 2188860) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BGSSaveLoadInitialData::SaveInitialData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(662910, 2228015) }.address(); }, { "4489442418", "4055535657", "4055535657", "4489442418" } } },
            { "BGSSaveLoadGame::DeleteForm", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(999620, 2227909) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "ExtraDataList::LoadGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(516776, 2190664) }.address(); }, { "4889542410", "4889542410", "4889542410", "4889542410" } } },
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
