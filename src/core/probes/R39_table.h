#pragma once

// The functions the Strict3 probes watch: where each is, and the whole instructions a hook on its start replaces (1.10.163, 1.10.984,
// 1.11.240, VR). Empty where that version has no such function, or no room for a hook.

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string_view>
#include <utility>

#include "core/re/EffectWatch.h"

namespace re_bench::probe::r39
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
            { "BSGraphics::Renderer::SetCameraState", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1105256, 0, 0x1DAA860) }.address(); }, { "40534883EC20", "", "", "48895C2410" } } },
            { "BSGraphics::State::FindCameraStateData", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(279742, 0, 0x1DAAF30) }.address(); }, { "48895C2410", "", "", "48895C2410" } } },
            { "BSGraphics::State::CacheCameraData", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(969049, 2277088, 0x1DA8C40) }.address(); }, { "48896C2410", "40574883EC40", "40574883EC40", "48896C2410" } } },
            { "BSGraphics::SetDirtyStates", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1557284, 2277017, 0x1D9B5D0) }.address(); }, { "88542410884C2408", "48895C2410", "48895C2410", "88542410884C2408" } } },
            { "BSGraphics::WaitBufferUntilReady", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(21070, 2276803) }.address(); }, { "40534883EC20", "", "", "40534883EC20" } } },
            { "BSGraphics::Renderer::CreatePixelShaderFromStream", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(957517, 2276951) }.address(); }, { "4883EC48807A1000", "40564883EC40", "40564883EC40", "4883EC48807A1000" } } },
            { "BSGraphics::Renderer::GetOcclusionQueryResults", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1030798, 2276965) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSShaderManager::SetDirectionalAmbientColors", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1427080, 2316552, 0x27F57A0) }.address(); }, { "4883EC288B01", "488BC44881ECA8000000", "488BC44881ECA8000000", "4055488BEC" } } },
            { "BSShaderManager::SetLoadedRange", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(864616, 2316561, 0x27AE360) }.address(); }, { "448B098B4108", "448B098B4104", "448B098B4104", "40534883EC20" } } },
            { "BSGeometry::AttachProperty", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(940139, 0) }.address(); }, { "48895C2410", "", "", "48895C2410" } } },
            { "BSGeometry::QShaderProperty", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1286348, 0) }.address(); }, { "488B8138010000", "", "", "488B8178010000" } } },
            { "BSSkin::Instance::UpdateModelBound", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1084965, 2270467) }.address(); }, { "488BC44881ECB8000000", "488BC44881ECA8000000", "488BC44881ECA8000000", "488BC44881ECB8000000" } } },
            { "BSShaderPropertyLightData::RemoveLight", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(981017, 2319061) }.address(); }, { "4889542410", "48895C2410", "48895C2410", "4889542410" } } },
            { "BSLightingShaderMaterialBase::LoadTextureSet", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1330664, 2317661) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BSLightingShaderProperty::ApplyMaterial", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(515793, 0, 0x54DB0) }.address(); }, { "40534883EC20", "", "", "40534883EC20" } } },
            { "BSShaderData::SetupShaderFlags", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1253344, 2316339) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSShaderData::SetupDataLightingShader", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(559354, 2316342) }.address(); }, { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" } } },
            { "DrawWorld::AddVisibleDecal", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(165434, 2318386, 0x2846B10) }.address(); }, { "4889542410", "48894C2408", "48894C2408", "4889542410" } } },
            { "DrawWorld::RenderDeferredDecals", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(223495, 2318310, 0x2845CC0) }.address(); }, { "488BC4895010", "488BC4895010", "488BC4895010", "488BC4895010" } } },
            { "BSShaderUtil::SceneRenderState::SceneRenderState", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x2812BE0) }.address(); }, { "", "", "", "48895C2408" } } },
            { "BSShaderAccumulator::ctorVR", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x281B790) }.address(); }, { "", "", "", "48895C2408" } } },
            { "BSShaderAccumulator::ClearRenderPasses", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x281EC00) }.address(); }, { "", "", "", "48895C2410" } } },
            { "BSShaderAccumulator::MakeSortedGroupBatch", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x281DF50) }.address(); }, { "", "", "", "48895C2408" } } },
            { "BSGraphics::Renderer::SetupDynamicTriShape", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(0, 0, 0x1DA7420) }.address(); }, { "", "", "", "405641564157" } } },
            { "BSScript::Internal::VirtualMachine::AttemptStackThaw", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(428326, 2315248) }.address(); }, { "488BC448896818", "488BC448896818", "488BC448896818", "488BC448896818" } } },
            { "BSScript::Internal::VirtualMachine::StartScriptExecution", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(370149, 2315230) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSScript::Internal::VirtualMachine::PopNextFunctionMessage", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(153591, 2315260) }.address(); }, { "48895C2410", "48895C2418", "48895C2418", "48895C2410" } } },
            { "BSScript::Internal::VirtualMachine::CallOnInit", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(888703, 2315256) }.address(); }, { "488BC4554156", "488BC4554156", "488BC4554156", "488BC4554156" } } },
            { "GameVM::UpdateTime", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1304916, 2251301, 0x13F6BE0) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSCullingGroup::SetCamera", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(260488, 2319330) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSCompoundFrustum::SetCamera", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(645668, 2276370) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "ShadowSceneNode::SetSunLight", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(803964, 2317477) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "ShadowSceneNode::SetCloudSunLight", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1574480, 2317478) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BSLight::CreateConeGeometry", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(879696, 2318439, 0x286FFA0) }.address(); }, { "48895C2410", "4889742418", "4889742418", "48895C2410" } } },
            { "CombatGroup::RemoveTarget", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(109011, 2238106) }.address(); }, { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } } },
            { "CombatController::AddAimController", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1076066, 2216423) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "CombatController::RemoveAimController", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1155554, 2216424) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "CombatController::AddTargetSelector", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1537826, 2216404) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "CombatInventory::AddCompositeItem", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1191310, 2238356) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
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
