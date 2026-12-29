#pragma once

// The functions the R40 probes watch: where each is, and the whole instructions a hook on its start replaces (1.10.163, 1.10.984,
// 1.11.240, VR). Empty where that version has no such function, or no room for a hook.

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string_view>
#include <utility>

#include "core/re/EffectWatch.h"

namespace re_bench::probe::r40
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
            { "MuzzleFlash::SpawnMuzzleFlash", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(962811, 2236923) }.address(); }, { "4883EC284885C9", "4883EC284885C9", "4883EC284885C9", "4883EC284885C9" } } },
            { "MuzzleFlash::AttachLight", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1163239, 2236920) }.address(); }, { "40574883EC50", "40574883EC50", "40574883EC50", "40574883EC50" } } },
            { "MuzzleFlash::UpdateLight", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(976501, 2236921) }.address(); }, { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } } },
            { "MuzzleFlash::Position3D", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1311341, 2236918) }.address(); }, { "405556574881EC80010000", "405556574881EC90010000", "405556574881EC90010000", "405556574881EC30010000" } } },
            { "ActorEquipManager::Unequip", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1265292, 2231422) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BGSMod::Template::Items::CreateInstanceDataForReference", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(67834, 2189243) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "TESObjectARMO::AddToBiped", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(724793, 2198529) }.address(); }, { "4C89442418", "4C89442418", "4C89442418", "4C89442418" } } },
            { "Actor::MovetoHigh", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1222916, 2230041) }.address(); }, { "4053574154", "405356574154", "405356574154", "4053574154" } } },
            { "AIProcess::MoveToHigh", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(226946, 2231697) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "Actor::DoDeathStuff", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1035287, 2230161) }.address(); }, { "40574883EC40", "40574883EC40", "40574883EC40", "40574883EC40" } } },
            { "BSFlattenedBoneTree::ConvertNodeTree", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(633230, 2270063) }.address(); }, { "40554157488D6C24B8", "48894C2408", "48894C2408", "40554157488D6C24B8" } } },
            { "Inventory3DManager::LoadInventoryItem", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(75489, 2249088) }.address(); }, { "44894C2420", "48895C2410", "48895C2410", "44894C2420" } } },
            { "Inventory3DManager::UnloadInventoryItem", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(524897, 2249089) }.address(); }, { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } } },
            { "Inventory3DManager::RotateModel", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1210026, 2249111) }.address(); }, { "4C8BDC49897B20", "4C8BDC5556", "4C8BDC5556", "4C8BDC49897B20" } } },
            { "Inventory3DManager::Display", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(475804, 2249085, 0x1306E70) }.address(); }, { "48896C2418", "48896C2418", "48896C2418", "48896C2418" } } },
            { "WorkbenchMenuBase::BuildSharedContainer", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(589226, 2224943) }.address(); }, { "4055535657", "48894C2408", "48894C2408", "4055535657" } } },
            { "CalculateCompassMarkersFunctor::CalculateCompassAngle", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(915287, 2220615) }.address(); }, { "48895C2418", "4C8BDC49895B18", "4C8BDC49895B18", "48895C2418" } } },
            { "BShkbUtils::GraphTraverser::Next", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(849404, 2258082) }.address(); }, { "4055534154", "4055534154", "4055534154", "4055534154" } } },
            { "IAnimationGraphManagerHolder::CreateAnimationGraphManager", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(532453, 2214553) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "NiExtraDataContainer::LinkObject", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(19042, 2269901) }.address(); }, { "40534883EC50", "40534883EC50", "40534883EC50", "40534883EC50" } } },
            { "BSConnectPoint::FindOrCreateNode", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(629285, 2277627) }.address(); }, { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } } },
            { "BGSAnimationSystemUtils::ReleaseSubGraph", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(143557, 2236386) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "QueuedFile::QueueMe", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(312704, 2275108) }.address(); }, { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } } },
            { "BGSInventoryItem::Stack::SaveGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(149217, 2194058) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BGSInventoryItem::SaveGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1234736, 2194081) }.address(); }, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } } },
            { "BGSInventoryItem::LoadGame", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(343255, 2194082) }.address(); }, { "48895C2418", "4053564154", "4053564154", "48895C2418" } } },
            { "ExtraDataList::RestoreSavedHavokData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(219894, 2190495) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BGSKeywordForm::Load", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(924700, 2192758) }.address(); }, { "4C8BDC5355", "4C8BDC5355", "4C8BDC5355", "4C8BDC5355" } } },
            { "GameScript::QuestCallbackMgr::WaitForQuestStage", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1302675, 2250898) }.address(); }, { "48895C2420", "488BC444894018", "488BC444894018", "48895C2420" } } },
            { "TESObjectREFR::CreateReference", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(744432, 2200771) }.address(); }, { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } } },
            { "BSAudioManager::AcquireMessage", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(358552, 2267191) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "BGSLocalizedStringIL::LoadChunk", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(604066, 2194240, 0x1BB800) }.address(); }, { "48895C2410", "4053555657", "4053555657", "48895C2410" } } },
            { "TESDescription::LoadDescriptionData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(948516, 2193021) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "TESModel::LoadFlags", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1201840, 2193296, 0x166C20) }.address(); }, { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } } },
            { "TESModel::LoadModelChildDataChunkIntoArrays", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(908241, 2193302) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "TESFile::LoadForm", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(1183915, 2192544, 0x138950) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "TESForm::LoadForm", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(759477, 2193140) }.address(); }, { "488BC2488BD1", "488BC2488BD1", "488BC2488BD1", "488BC2488BD1" } } },
            { "TESFile::DecompressCurrentForm", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(116758, 2192561) }.address(); }, { "4053564156", "4053564156", "4053564156", "4053564156" } } },
            { "TESForm::LoadData", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1344469, 2193076) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
            { "MagicItem::LoadEffectItemList", { [] { return REL::Relocation<std::uintptr_t>{ REL::VariantID(282300, 2189830, 0x78A30) }.address(); }, { "48896C2410", "48896C2410", "48896C2410", "48896C2410" } } },
            { "BGSMod::Template::Items::Load", { [] { return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1159322, 2189241) }.address(); }, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } } },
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
