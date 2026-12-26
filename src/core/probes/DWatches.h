#pragma once

// Generated: the watch specs of the D probes. Each relocation is the one CL writes for the
// binding; a prologue is the first whole instructions on 1.10.163, 1.10.984, 1.11.240 and VR (read off the exes),
// a call site the call's offset in a caller where the start can't take a hook.

#include "core/probes/DSites.h"
#include "core/re/Watch.h"

namespace re_bench::probe::d_watch
{
    // BSGraphics::CreateTexture (D/texture-stream)
    inline std::uintptr_t BSGraphics__CreateTexture_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(270276, 2277286) };
        return at.address();
    }

    inline re::WatchSpec BSGraphics__CreateTexture()
    {
        return { .binding = "BSGraphics::CreateTexture", .function = BSGraphics__CreateTexture_at(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // BSGraphics::LoadTextureData (D/texture-stream)
    inline std::uintptr_t BSGraphics__LoadTextureData_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(415185, 2277289) };
        return at.address();
    }

    inline re::WatchSpec BSGraphics__LoadTextureData()
    {
        return { .binding = "BSGraphics::LoadTextureData", .function = BSGraphics__LoadTextureData_at(), .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } };
    }

    // BSGraphics::CreateDepthStencilStateObjects (D/load-renderer)
    inline std::uintptr_t BSGraphics__CreateDepthStencilStateObjects_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(690745, 2277494) };
        return at.address();
    }

    inline re::WatchSpec BSGraphics__CreateDepthStencilStateObjects()
    {
        return { .binding = "BSGraphics::CreateDepthStencilStateObjects",
            .function = BSGraphics__CreateDepthStencilStateObjects_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // BSGraphics::Renderer::Begin (D/watch-frame)
    inline std::uintptr_t BSGraphics__Renderer__Begin_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(288964, 2276833, 0x1D8D860) };
        return at.address();
    }

    inline re::WatchSpec BSGraphics__Renderer__Begin()
    {
        return { .binding = "BSGraphics::Renderer::Begin",
            .function = BSGraphics__Renderer__Begin_at(),
            .prologues = { "415441564883EC68", "405541544157", "405541544157", "415441564883EC68" } };
    }

    // BSGraphics::Renderer::End (D/watch-frame)
    inline std::uintptr_t BSGraphics__Renderer__End_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(700869, 2276834, 0x1D8DAB0) };
        return at.address();
    }

    inline re::WatchSpec BSGraphics__Renderer__End()
    {
        return { .binding = "BSGraphics::Renderer::End",
            .function = BSGraphics__Renderer__End_at(),
            .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "48895C2408" } };
    }

    // BSGraphics::Renderer::Flush (D/watch-frame)
    inline std::uintptr_t BSGraphics__Renderer__Flush_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(952687, 2276835) };
        return at.address();
    }

    // its start can't take a hook: its call at the offsets below in OG 213532 / NG 2194685 / VR 0x1e8980 (read off the exes)
    inline std::uintptr_t BSGraphics__Renderer__Flush_site()
    {
        static const REL::Relocation<std::uintptr_t> caller{ REL::VariantID(213532, 2194685, 0x1E8980) };
        constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x7be, 0x877, 0x877, 0x805 };
        return caller.address() + OFFSETS[re::runtimeIndex()];
    }

    inline re::WatchSpec BSGraphics__Renderer__Flush()
    {
        return { .binding = "BSGraphics::Renderer::Flush", .function = BSGraphics__Renderer__Flush_at(), .sites = d_sites::absolute(d_sites::BSGraphics__Renderer__Flush()) };
    }

    // BSGraphics::Renderer::ResetZPrePass (D/watch-frame)
    inline std::uintptr_t BSGraphics__Renderer__ResetZPrePass_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1359409, 2276968) };
        return at.address();
    }

    // its start can't take a hook: its call at the offsets below in OG 213532 / NG 2194685 / VR 0x1e8980 (read off the exes)
    inline std::uintptr_t BSGraphics__Renderer__ResetZPrePass_site()
    {
        static const REL::Relocation<std::uintptr_t> caller{ REL::VariantID(213532, 2194685, 0x1E8980) };
        constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x269, 0x265, 0x265, 0x2a7 };
        return caller.address() + OFFSETS[re::runtimeIndex()];
    }

    inline re::WatchSpec BSGraphics__Renderer__ResetZPrePass()
    {
        return { .binding = "BSGraphics::Renderer::ResetZPrePass",
            .function = BSGraphics__Renderer__ResetZPrePass_at(),
            .sites = d_sites::absolute(d_sites::BSGraphics__Renderer__ResetZPrePass()) };
    }

    // BSGraphics::RenderTargetManager::DestroyRenderTargets (D/target-reset)
    inline std::uintptr_t BSGraphics__RenderTargetManager__DestroyRenderTargets_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(456166, 2277229) };
        return at.address();
    }

    inline re::WatchSpec BSGraphics__RenderTargetManager__DestroyRenderTargets()
    {
        return { .binding = "BSGraphics::RenderTargetManager::DestroyRenderTargets",
            .function = BSGraphics__RenderTargetManager__DestroyRenderTargets_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // BSGraphics::RenderTargetManager::InitializeTargets (D/load-renderer)
    inline std::uintptr_t BSGraphics__RenderTargetManager__InitializeTargets_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1199591, 2277232) };
        return at.address();
    }

    inline re::WatchSpec BSGraphics__RenderTargetManager__InitializeTargets()
    {
        return { .binding = "BSGraphics::RenderTargetManager::InitializeTargets",
            .function = BSGraphics__RenderTargetManager__InitializeTargets_at(),
            .prologues = { "4533D24C8BC9", "41B803000000", "41B803000000", "4533D24C8BC1" } };
    }

    // BSGraphics::Utility::CalcBoneMatrices (D/watch-render)
    inline std::uintptr_t BSGraphics__Utility__CalcBoneMatrices_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(0, 0, 0x1DABC60) };
        return at.address();
    }

    inline re::WatchSpec BSGraphics__Utility__CalcBoneMatrices()
    {
        return { .binding = "BSGraphics::Utility::CalcBoneMatrices", .function = BSGraphics__Utility__CalcBoneMatrices_at(), .prologues = { "", "", "", "4055535657" } };
    }

    // bhkWorld::SetOrigin (D/physics-origin)
    inline std::uintptr_t bhkWorld__SetOrigin_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1450435, 2277706) };
        return at.address();
    }

    inline re::WatchSpec bhkWorld__SetOrigin()
    {
        return { .binding = "bhkWorld::SetOrigin", .function = bhkWorld__SetOrigin_at(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // BSScaleformRenderer::BeginScene (D/watch-scaleform)
    inline std::uintptr_t BSScaleformRenderer__BeginScene_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1016804, 2284941) };
        return at.address();
    }

    inline re::WatchSpec BSScaleformRenderer__BeginScene()
    {
        return { .binding = "BSScaleformRenderer::BeginScene",
            .function = BSScaleformRenderer__BeginScene_at(),
            .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
    }

    // BSScaleformRenderer::EndScene (D/watch-scaleform)
    inline std::uintptr_t BSScaleformRenderer__EndScene_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1362130, 2284942) };
        return at.address();
    }

    inline re::WatchSpec BSScaleformRenderer__EndScene()
    {
        return { .binding = "BSScaleformRenderer::EndScene",
            .function = BSScaleformRenderer__EndScene_at(),
            .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
    }

    // BSScaleformRenderer::BeginFrame (D/watch-scaleform)
    inline std::uintptr_t BSScaleformRenderer__BeginFrame_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(671681, 2284939) };
        return at.address();
    }

    inline re::WatchSpec BSScaleformRenderer__BeginFrame()
    {
        return { .binding = "BSScaleformRenderer::BeginFrame",
            .function = BSScaleformRenderer__BeginFrame_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // BSScaleformRenderer::DisplayMovie (D/watch-scaleform)
    inline std::uintptr_t BSScaleformRenderer__DisplayMovie_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1096456, 2284943) };
        return at.address();
    }

    inline re::WatchSpec BSScaleformRenderer__DisplayMovie()
    {
        return { .binding = "BSScaleformRenderer::DisplayMovie",
            .function = BSScaleformRenderer__DisplayMovie_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // BSScaleformRenderer::EndFrame (D/watch-scaleform)
    inline std::uintptr_t BSScaleformRenderer__EndFrame_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1282872, 2284940) };
        return at.address();
    }

    inline re::WatchSpec BSScaleformRenderer__EndFrame()
    {
        return { .binding = "BSScaleformRenderer::EndFrame",
            .function = BSScaleformRenderer__EndFrame_at(),
            .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
    }

    // BSScaleformRenderer::LostDevice (D/scaleform-lost-device)
    inline std::uintptr_t BSScaleformRenderer__LostDevice_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(975466, 2284946, 0x20D7AD0, 4494017) };
        return at.address();
    }

    inline re::WatchSpec BSScaleformRenderer__LostDevice()
    {
        return { .binding = "BSScaleformRenderer::LostDevice",
            .function = BSScaleformRenderer__LostDevice_at(),
            .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
    }

    // BSScaleformRenderer::SetCurrentRenderTarget (D/watch-scaleform)
    inline std::uintptr_t BSScaleformRenderer__SetCurrentRenderTarget_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1175949, 2284944) };
        return at.address();
    }

    inline re::WatchSpec BSScaleformRenderer__SetCurrentRenderTarget()
    {
        return { .binding = "BSScaleformRenderer::SetCurrentRenderTarget",
            .function = BSScaleformRenderer__SetCurrentRenderTarget_at(),
            .prologues = { "40554883EC20", "40554883EC20", "40554883EC20", "40554883EC20" } };
    }

    // BSScaleformManager::ParseFontConfig (D/load-scaleform)
    inline std::uintptr_t BSScaleformManager__ParseFontConfig_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(272576, 2287431) };
        return at.address();
    }

    inline re::WatchSpec BSScaleformManager__ParseFontConfig()
    {
        return { .binding = "BSScaleformManager::ParseFontConfig",
            .function = BSScaleformManager__ParseFontConfig_at(),
            .prologues = { "488BC455488DA818FFFFFF", "488BC448894808", "488BC448894808", "488BC455488DA818FFFFFF" } };
    }

    // BSScaleformManager::SetupTextManager (D/load-scaleform)
    inline std::uintptr_t BSScaleformManager__SetupTextManager_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(908515, 2287432) };
        return at.address();
    }

    inline re::WatchSpec BSScaleformManager__SetupTextManager()
    {
        return { .binding = "BSScaleformManager::SetupTextManager",
            .function = BSScaleformManager__SetupTextManager_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // BSScript::Internal::WritableStringTable::AddToStringTable (D/save-strings)
    inline std::uintptr_t BSScript__Internal__WritableStringTable__AddToStringTable_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(178219, 2314802) };
        return at.address();
    }

    inline re::WatchSpec BSScript__Internal__WritableStringTable__AddToStringTable()
    {
        return { .binding = "BSScript::Internal::WritableStringTable::AddToStringTable",
            .function = BSScript__Internal__WritableStringTable__AddToStringTable_at(),
            .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } };
    }

    // BSScript::ObjectBindPolicy::LoadFromBoundInfoBuffer (D/save-load-binds)
    inline std::uintptr_t BSScript__ObjectBindPolicy__LoadFromBoundInfoBuffer_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(294775, 2314375) };
        return at.address();
    }

    inline re::WatchSpec BSScript__ObjectBindPolicy__LoadFromBoundInfoBuffer()
    {
        return { .binding = "BSScript::ObjectBindPolicy::LoadFromBoundInfoBuffer",
            .function = BSScript__ObjectBindPolicy__LoadFromBoundInfoBuffer_at(),
            .prologues = { "4889542410", "4889542410", "4889542410", "4889542410" } };
    }

    // BSShaderUtil::AccumulateScene (D/watch-render)
    inline std::uintptr_t BSShaderUtil__AccumulateScene_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1551978, 2317574) };
        return at.address();
    }

    // its start can't take a hook: its call at the offsets below in OG 213532 / NG 2194685 / VR 0x1e8980 (read off the exes)
    inline std::uintptr_t BSShaderUtil__AccumulateScene_site()
    {
        static const REL::Relocation<std::uintptr_t> caller{ REL::VariantID(213532, 2194685, 0x1E8980) };
        constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x650, 0x708, 0x708, 0x67a };
        return caller.address() + OFFSETS[re::runtimeIndex()];
    }

    inline re::WatchSpec BSShaderUtil__AccumulateScene()
    {
        return { .binding = "BSShaderUtil::AccumulateScene", .function = BSShaderUtil__AccumulateScene_at(), .sites = d_sites::absolute(d_sites::BSShaderUtil__AccumulateScene()) };
    }

    // BSShaderUtil::AccumulateSceneArray (D/watch-render)
    inline std::uintptr_t BSShaderUtil__AccumulateSceneArray_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(899120, 2317575) };
        return at.address();
    }

    // its start can't take a hook: its call at the offsets below in OG 213532 / NG 2194685 / VR 0x1e8980 (read off the exes)
    inline std::uintptr_t BSShaderUtil__AccumulateSceneArray_site()
    {
        static const REL::Relocation<std::uintptr_t> caller{ REL::VariantID(213532, 2194685, 0x1E8980) };
        constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x628, 0x6df, 0x6df, 0x651 };
        return caller.address() + OFFSETS[re::runtimeIndex()];
    }

    inline re::WatchSpec BSShaderUtil__AccumulateSceneArray()
    {
        return { .binding = "BSShaderUtil::AccumulateSceneArray",
            .function = BSShaderUtil__AccumulateSceneArray_at(),
            .sites = d_sites::absolute(d_sites::BSShaderUtil__AccumulateSceneArray()) };
    }

    // BSShaderUtil::ClearRenderPasses (D/watch-render)
    inline std::uintptr_t BSShaderUtil__ClearRenderPasses_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(613616, 2317600) };
        return at.address();
    }

    // its start can't take a hook: its call at the offsets below in OG 165205 / NG 2194812 / VR 0x1f6240 (read off the exes)
    inline std::uintptr_t BSShaderUtil__ClearRenderPasses_site()
    {
        static const REL::Relocation<std::uintptr_t> caller{ REL::VariantID(165205, 2194812, 0x1F6240) };
        constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x33a, 0x445, 0x445, 0x37a };
        return caller.address() + OFFSETS[re::runtimeIndex()];
    }

    inline re::WatchSpec BSShaderUtil__ClearRenderPasses()
    {
        return { .binding = "BSShaderUtil::ClearRenderPasses",
            .function = BSShaderUtil__ClearRenderPasses_at(),
            .sites = d_sites::absolute(d_sites::BSShaderUtil__ClearRenderPasses()) };
    }

    // BGSMessageIcon::LoadMessageIcon (D/load-forms)
    inline std::uintptr_t BGSMessageIcon__LoadMessageIcon_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1367951, 2192785) };
        return at.address();
    }

    // its start can't take a hook: its call at the offsets below in OG 427112 / NG 2197859 / VR 0x2f2920 (read off the exes)
    inline std::uintptr_t BGSMessageIcon__LoadMessageIcon_site()
    {
        static const REL::Relocation<std::uintptr_t> caller{ REL::VariantID(427112, 2197859, 0x2F2920) };
        constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x431, 0x43a, 0x43a, 0x431 };
        return caller.address() + OFFSETS[re::runtimeIndex()];
    }

    inline re::WatchSpec BGSMessageIcon__LoadMessageIcon()
    {
        return { .binding = "BGSMessageIcon::LoadMessageIcon",
            .function = BGSMessageIcon__LoadMessageIcon_at(),
            .sites = d_sites::absolute(d_sites::BGSMessageIcon__LoadMessageIcon()) };
    }

    // TESModel::LoadModelChildDataChunk (D/load-forms)
    inline std::uintptr_t TESModel__LoadModelChildDataChunk_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1440069, 2193300) };
        return at.address();
    }

    // its start can't take a hook: its call at the offsets below in OG 137064 / NG 2192661 / VR 0x140280 (read off the exes)
    inline std::uintptr_t TESModel__LoadModelChildDataChunk_site()
    {
        static const REL::Relocation<std::uintptr_t> caller{ REL::VariantID(137064, 2192661, 0x140280) };
        constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x28a, 0x313, 0x313, 0x28a };
        return caller.address() + OFFSETS[re::runtimeIndex()];
    }

    inline re::WatchSpec TESModel__LoadModelChildDataChunk()
    {
        return { .binding = "TESModel::LoadModelChildDataChunk",
            .function = TESModel__LoadModelChildDataChunk_at(),
            .sites = d_sites::absolute(d_sites::TESModel__LoadModelChildDataChunk()) };
    }

    // GameVM::Update (D/watch-frame)
    inline std::uintptr_t GameVM__Update_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(759508, 2251303) };
        return at.address();
    }

    inline re::WatchSpec GameVM__Update()
    {
        return { .binding = "GameVM::Update",
            .function = GameVM__Update_at(),
            .prologues = { "40574881EC80000000", "40574881EC80000000", "40574881EC80000000", "40574881EC80000000" } };
    }

    // HUDModes::OnHUDModesChanged (D/hud-modes)
    inline std::uintptr_t HUDModes__OnHUDModesChanged_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1202424, 2220834) };
        return at.address();
    }

    inline re::WatchSpec HUDModes__OnHUDModesChanged()
    {
        return { .binding = "HUDModes::OnHUDModesChanged", .function = HUDModes__OnHUDModesChanged_at(), .prologues = { "48895C2410", "48895C2408", "48895C2408", "48895C2410" } };
    }

    // IMenu::DisplayMenu (D/watch-ui)
    inline std::uintptr_t IMenu__DisplayMenu_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(218939, 2287380) };
        return at.address();
    }

    inline re::WatchSpec IMenu__DisplayMenu()
    {
        return { .binding = "IMenu::DisplayMenu", .function = IMenu__DisplayMenu_at(), .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } };
    }

    // IMenu::ReleaseMenuCodeObject (D/menu-code-object)
    inline std::uintptr_t IMenu__ReleaseMenuCodeObject_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(857853, 2287377, 0x2199110) };
        return at.address();
    }

    inline re::WatchSpec IMenu__ReleaseMenuCodeObject()
    {
        return { .binding = "IMenu::ReleaseMenuCodeObject",
            .function = IMenu__ReleaseMenuCodeObject_at(),
            .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
    }

    // LoadingMenu::PopulateLoadScreens (D/loading-menu)
    inline std::uintptr_t LoadingMenu__PopulateLoadScreens_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(316170, 2249232, 0x1315C00) };
        return at.address();
    }

    inline re::WatchSpec LoadingMenu__PopulateLoadScreens()
    {
        return { .binding = "LoadingMenu::PopulateLoadScreens",
            .function = LoadingMenu__PopulateLoadScreens_at(),
            .prologues = { "488BC4554156", "488BC4534881EC90000000", "488BC4534881EC90000000", "488BC4554156" } };
    }

    // LoadingMenu::StartTestingLoadMenu (D/loading-menu-test)
    inline std::uintptr_t LoadingMenu__StartTestingLoadMenu_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(933696, 2249224, 0x1314AE0) };
        return at.address();
    }

    inline re::WatchSpec LoadingMenu__StartTestingLoadMenu()
    {
        return { .binding = "LoadingMenu::StartTestingLoadMenu", .function = LoadingMenu__StartTestingLoadMenu_at(), .prologues = { "", "", "", "" } };
    }

    // Main::DrawWorld_And_UI (D/watch-frame)
    inline std::uintptr_t Main__DrawWorld_And_UI_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(408683, 2228969) };
        return at.address();
    }

    // its start can't take a hook: its call at the offsets below in OG 1075087 / NG 2228913 / VR 0xd831f0 (read off the exes)
    inline std::uintptr_t Main__DrawWorld_And_UI_site()
    {
        static const REL::Relocation<std::uintptr_t> caller{ REL::VariantID(1075087, 2228913, 0xD831F0) };
        constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x201, 0x1e4, 0x1e4, 0x41b };
        return caller.address() + OFFSETS[re::runtimeIndex()];
    }

    inline re::WatchSpec Main__DrawWorld_And_UI()
    {
        return { .binding = "Main::DrawWorld_And_UI", .function = Main__DrawWorld_And_UI_at(), .sites = d_sites::absolute(d_sites::Main__DrawWorld_And_UI()) };
    }

    // ShadowSceneNode::ProcessQueuedLights (D/watch-lights)
    inline std::uintptr_t ShadowSceneNode__ProcessQueuedLights_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1369106, 2317467) };
        return at.address();
    }

    inline re::WatchSpec ShadowSceneNode__ProcessQueuedLights()
    {
        return { .binding = "ShadowSceneNode::ProcessQueuedLights",
            .function = ShadowSceneNode__ProcessQueuedLights_at(),
            .prologues = { "48895C2410", "488BC448895010", "488BC448895010", "48895C2410" } };
    }

    // ShadowSceneNode::UpdateLightList (D/watch-lights)
    inline std::uintptr_t ShadowSceneNode__UpdateLightList_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1479977, 2317500) };
        return at.address();
    }

    inline re::WatchSpec ShadowSceneNode__UpdateLightList()
    {
        return { .binding = "ShadowSceneNode::UpdateLightList",
            .function = ShadowSceneNode__UpdateLightList_at(),
            .prologues = { "4C8BDC4D894318", "4C8BDC4D894318", "4C8BDC4D894318", "4C8BDC4D894318" } };
    }

    // TESDataHandler::CompileFiles (D/load-data)
    inline std::uintptr_t TESDataHandler__CompileFiles_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(57137, 2192321) };
        return at.address();
    }

    inline re::WatchSpec TESDataHandler__CompileFiles()
    {
        return { .binding = "TESDataHandler::CompileFiles",
            .function = TESDataHandler__CompileFiles_at(),
            .prologues = { "8854241053", "48895C2410", "48895C2410", "8854241053" } };
    }

    // TESDataHandler::ConstructObject (D/load-data)
    inline std::uintptr_t TESDataHandler__ConstructObject_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1333622, 2192328) };
        return at.address();
    }

    inline re::WatchSpec TESDataHandler__ConstructObject()
    {
        return { .binding = "TESDataHandler::ConstructObject",
            .function = TESDataHandler__ConstructObject_at(),
            .prologues = { "4889542410", "4889542410", "4889542410", "4889542410" } };
    }

    // TESDataHandler::RegisterBaseArchivesForFile (D/load-data)
    inline std::uintptr_t TESDataHandler__RegisterBaseArchivesForFile_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1279060, 2192347) };
        return at.address();
    }

    inline re::WatchSpec TESDataHandler__RegisterBaseArchivesForFile()
    {
        return { .binding = "TESDataHandler::RegisterBaseArchivesForFile",
            .function = TESDataHandler__RegisterBaseArchivesForFile_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // TESDataHandler::SortAndLoadPluginsFromPluginsFile (D/load-data)
    inline std::uintptr_t TESDataHandler__SortAndLoadPluginsFromPluginsFile_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(196618, 2192324, 196618, 4476763) };
        return at.address();
    }

    inline re::WatchSpec TESDataHandler__SortAndLoadPluginsFromPluginsFile()
    {
        return { .binding = "TESDataHandler::SortAndLoadPluginsFromPluginsFile",
            .function = TESDataHandler__SortAndLoadPluginsFromPluginsFile_at(),
            .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2408" } };
    }

    // TESDataHandler::GetExtCellDataFromFileByEditorID (D/load-data)
    inline std::uintptr_t TESDataHandler__GetExtCellDataFromFileByEditorID_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1411233, 2192293) };
        return at.address();
    }

    inline re::WatchSpec TESDataHandler__GetExtCellDataFromFileByEditorID()
    {
        return { .binding = "TESDataHandler::GetExtCellDataFromFileByEditorID",
            .function = TESDataHandler__GetExtCellDataFromFileByEditorID_at(),
            .prologues = { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" } };
    }

    // TESDataHandler::ClearData (D/load-data)
    inline std::uintptr_t TESDataHandler__ClearData_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(440700, 2192322) };
        return at.address();
    }

    inline re::WatchSpec TESDataHandler__ClearData()
    {
        return { .binding = "TESDataHandler::ClearData", .function = TESDataHandler__ClearData_at(), .prologues = { "48894C2408", "48894C2408", "48894C2408", "48894C2408" } };
    }

    // TESDataHandler::AddCompiledFile (D/load-data)
    inline std::uintptr_t TESDataHandler__AddCompiledFile_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(118217, 2192312) };
        return at.address();
    }

    inline re::WatchSpec TESDataHandler__AddCompiledFile()
    {
        return { .binding = "TESDataHandler::AddCompiledFile",
            .function = TESDataHandler__AddCompiledFile_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "40534883EC20" } };
    }

    // TESDataHandler::FindAndInsertFiles (D/load-data)
    inline std::uintptr_t TESDataHandler__FindAndInsertFiles_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1258854, 2192315) };
        return at.address();
    }

    inline re::WatchSpec TESDataHandler__FindAndInsertFiles()
    {
        return { .binding = "TESDataHandler::FindAndInsertFiles",
            .function = TESDataHandler__FindAndInsertFiles_at(),
            .prologues = { "405541544155", "405541544157", "405541544157", "405541544155" } };
    }

    // TESFile::AddToDataHandler (D/load-data)
    inline std::uintptr_t TESFile__AddToDataHandler_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(63159, 2714705) };
        return at.address();
    }

    inline re::WatchSpec TESFile__AddToDataHandler()
    {
        return { .binding = "TESFile::AddToDataHandler", .function = TESFile__AddToDataHandler_at(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // TESFile::LoadTESInfo (D/load-data)
    inline std::uintptr_t TESFile__LoadTESInfo_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(883999, 2192494) };
        return at.address();
    }

    inline re::WatchSpec TESFile__LoadTESInfo()
    {
        return { .binding = "TESFile::LoadTESInfo", .function = TESFile__LoadTESInfo_at(), .prologues = { "4053574154", "405355574154", "405355574154", "4053574154" } };
    }

    // TESFile::ReadFormHeader (D/load-data)
    inline std::uintptr_t TESFile__ReadFormHeader_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1583129, 2192562) };
        return at.address();
    }

    inline re::WatchSpec TESFile__ReadFormHeader()
    {
        return { .binding = "TESFile::ReadFormHeader", .function = TESFile__ReadFormHeader_at(), .prologues = { "4889742410", "48895C2418", "48895C2418", "48895C2410" } };
    }

    // TESFile::RemoveFromOwnedIDMap (D/load-data)
    inline std::uintptr_t TESFile__RemoveFromOwnedIDMap_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(722648, 2192574) };
        return at.address();
    }

    inline re::WatchSpec TESFile__RemoveFromOwnedIDMap()
    {
        return { .binding = "TESFile::RemoveFromOwnedIDMap",
            .function = TESFile__RemoveFromOwnedIDMap_at(),
            .prologues = { "48894C2408", "48894C2408", "48894C2408", "48894C2408" } };
    }

    // TESFile::SetCompileIndex (D/load-data)
    inline std::uintptr_t TESFile__SetCompileIndex_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(861150, 2192513, 0x1371A0) };
        return at.address();
    }

    inline re::WatchSpec TESFile__SetCompileIndex()
    {
        return { .binding = "TESFile::SetCompileIndex",
            .function = TESFile__SetCompileIndex_at(),
            .prologues = { "81A130030000FFFFFF00", "81A130030000FFFFFF00", "81A130030000FFFFFF00", "81A130030000FFFFFF00" } };
    }

    // TESFile::SetDependenciesChecked (D/load-data)
    inline std::uintptr_t TESFile__SetDependenciesChecked_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(702680, 2192511) };
        return at.address();
    }

    inline re::WatchSpec TESFile__SetDependenciesChecked()
    {
        return { .binding = "TESFile::SetDependenciesChecked",
            .function = TESFile__SetDependenciesChecked_at(),
            .prologues = { "4889742418", "4889742418", "4889742418", "4889742418" } };
    }

    // TaskQueueInterface::TaskUnpackFunc (D/task-unpack)
    inline std::uintptr_t TaskQueueInterface__TaskUnpackFunc_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1546751, 2229323) };
        return at.address();
    }

    inline re::WatchSpec TaskQueueInterface__TaskUnpackFunc()
    {
        return { .binding = "TaskQueueInterface::TaskUnpackFunc",
            .function = TaskQueueInterface__TaskUnpackFunc_at(),
            .prologues = { "4C8BDC5556", "4C8BDC5553", "4C8BDC5553", "4C8BDC5556" } };
    }

    // UI::AdvanceMenus (D/watch-ui)
    inline std::uintptr_t UI__AdvanceMenus_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(910928, 2284755, 0x20CC210) };
        return at.address();
    }

    inline re::WatchSpec UI__AdvanceMenus()
    {
        return { .binding = "UI::AdvanceMenus", .function = UI__AdvanceMenus_at(), .prologues = { "48895C2420", "48895C2418", "48895C2418", "48895C2420" } };
    }

    // UI::BeginRender (D/watch-ui)
    inline std::uintptr_t UI__BeginRender_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1056045, 2284756, 0x20CC490) };
        return at.address();
    }

    inline re::WatchSpec UI__BeginRender()
    {
        return { .binding = "UI::BeginRender", .function = UI__BeginRender_at(), .prologues = { "48895C2408", "4053574157", "4053574157", "48895C2408" } };
    }

    // UI::CopyQuadsToCustomRenderer (D/watch-ui)
    inline std::uintptr_t UI__CopyQuadsToCustomRenderer_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(164973, 2284759, 0x20CC590) };
        return at.address();
    }

    inline re::WatchSpec UI__CopyQuadsToCustomRenderer()
    {
        return { .binding = "UI::CopyQuadsToCustomRenderer",
            .function = UI__CopyQuadsToCustomRenderer_at(),
            .prologues = { "4883EC38488D442448", "48895C2418", "48895C2418", "4883EC38488D442448" } };
    }

    // UI::ImageSpace_RenderMenus (D/watch-ui)
    inline std::uintptr_t UI__ImageSpace_RenderMenus_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(337550, 2284760, 0x20CC5D0) };
        return at.address();
    }

    inline re::WatchSpec UI__ImageSpace_RenderMenus()
    {
        return { .binding = "UI::ImageSpace_RenderMenus", .function = UI__ImageSpace_RenderMenus_at(), .prologues = { "48895C2408", "4053574154", "4053574154", "48895C2408" } };
    }

    // BSUIScaleformData::SendUIScaleformEvent (D/ui-scaleform-event)
    inline std::uintptr_t BSUIScaleformData__SendUIScaleformEvent_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(922159, 2284983) };
        return at.address();
    }

    inline re::WatchSpec BSUIScaleformData__SendUIScaleformEvent()
    {
        return { .binding = "BSUIScaleformData::SendUIScaleformEvent",
            .function = BSUIScaleformData__SendUIScaleformEvent_at(),
            .prologues = { "48895C2410", "4053574154", "4053574154", "48895C2410" } };
    }

    // bhkPhysicsSystem::ChangeWorld (D/physics-system)
    inline std::uintptr_t bhkPhysicsSystem__ChangeWorld_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(153808, 2278021) };
        return at.address();
    }

    inline re::WatchSpec bhkPhysicsSystem__ChangeWorld()
    {
        return { .binding = "bhkPhysicsSystem::ChangeWorld",
            .function = bhkPhysicsSystem__ChangeWorld_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // hknpBSWorld::ProcessDeferredCommands (D/watch-physics)
    inline std::uintptr_t hknpBSWorld__ProcessDeferredCommands_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(425828, 2277667) };
        return at.address();
    }

    inline re::WatchSpec hknpBSWorld__ProcessDeferredCommands()
    {
        return { .binding = "hknpBSWorld::ProcessDeferredCommands",
            .function = hknpBSWorld__ProcessDeferredCommands_at(),
            .prologues = { "405355564155", "4053555657", "4053555657", "405355564155" } };
    }

    // hknpWorld (D/physics-world)
    inline std::uintptr_t hknpWorld_1_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(864328, 2255669) };
        return at.address();
    }

    inline re::WatchSpec hknpWorld_1()
    {
        return { .binding = "hknpWorld", .function = hknpWorld_1_at(), .prologues = { "4889542410", "4053555657", "4053555657", "4889542410" } };
    }

    // hknpWorld (D/physics-world)
    inline std::uintptr_t hknpWorld_2_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(748654, 2255670) };
        return at.address();
    }

    inline re::WatchSpec hknpWorld_2()
    {
        return { .binding = "hknpWorld", .function = hknpWorld_2_at(), .prologues = { "4053555657", "4053555657", "4053555657", "4053555657" } };
    }

    // hknpWorld::StepCollide (D/watch-physics)
    inline std::uintptr_t hknpWorld__StepCollide_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(687604, 2255676) };
        return at.address();
    }

    inline re::WatchSpec hknpWorld__StepCollide()
    {
        return { .binding = "hknpWorld::StepCollide", .function = hknpWorld__StepCollide_at(), .prologues = { "48895C2410", "48895C2418", "48895C2418", "48895C2410" } };
    }

    // hknpWorld::ShiftBroadPhase (D/physics-origin)
    inline std::uintptr_t hknpWorld__ShiftBroadPhase_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(218299, 2255711) };
        return at.address();
    }

    inline re::WatchSpec hknpWorld__ShiftBroadPhase()
    {
        return { .binding = "hknpWorld::ShiftBroadPhase", .function = hknpWorld__ShiftBroadPhase_at(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // NiAVObject::Cull (D/watch-render)
    inline std::uintptr_t NiAVObject__Cull_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(860960, 2270121) };
        return at.address();
    }

    inline re::WatchSpec NiAVObject__Cull()
    {
        return { .binding = "NiAVObject::Cull", .function = NiAVObject__Cull_at(), .prologues = { "F6810801000001", "F6810801000001", "F6810801000001", "F6810801000001" } };
    }

    // NiStream::ReadLinkID (D/nistream-helpers)
    inline std::uintptr_t NiStream__ReadLinkID_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(866624, 2270590) };
        return at.address();
    }

    inline re::WatchSpec NiStream__ReadLinkID()
    {
        return { .binding = "NiStream::ReadLinkID", .function = NiStream__ReadLinkID_at(), .prologues = { "40534883EC30", "40534883EC30", "40534883EC30", "40534883EC30" } };
    }

    // NiStream::ReadMultipleLinkIDs (D/nistream-helpers)
    inline std::uintptr_t NiStream__ReadMultipleLinkIDs_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(68884, 2270591) };
        return at.address();
    }

    inline re::WatchSpec NiStream__ReadMultipleLinkIDs()
    {
        return { .binding = "NiStream::ReadMultipleLinkIDs",
            .function = NiStream__ReadMultipleLinkIDs_at(),
            .prologues = { "48895C2410", "405355564154", "405355564154", "48895C2410" } };
    }

    // NiStream::ResolveLinkID (D/nistream-helpers)
    inline std::uintptr_t NiStream__ResolveLinkID_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(587257, 2270592) };
        return at.address();
    }

    inline re::WatchSpec NiStream__ResolveLinkID()
    {
        return { .binding = "NiStream::ResolveLinkID", .function = NiStream__ResolveLinkID_at(), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
    }

    // NiStream::GetObjectFromLinkID (D/nistream-helpers)
    inline std::uintptr_t NiStream__GetObjectFromLinkID_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(493636, 2270593) };
        return at.address();
    }

    inline re::WatchSpec NiStream__GetObjectFromLinkID()
    {
        return { .binding = "NiStream::GetObjectFromLinkID",
            .function = NiStream__GetObjectFromLinkID_at(),
            .prologues = { "448B81A8030000", "448B81A8030000", "448B81A8030000", "448B81A8030000" } };
    }

    // NiStream::GetNumberOfLinkIDs (D/nistream-helpers)
    inline std::uintptr_t NiStream__GetNumberOfLinkIDs_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1544142, 2270594) };
        return at.address();
    }

    inline re::WatchSpec NiStream__GetNumberOfLinkIDs()
    {
        return { .binding = "NiStream::GetNumberOfLinkIDs",
            .function = NiStream__GetNumberOfLinkIDs_at(),
            .prologues = { "8B91AC030000", "8B91AC030000", "8B91AC030000", "8B91AC030000" } };
    }

    // NiStream::LoadFixedString (D/nistream-helpers)
    inline std::uintptr_t NiStream__LoadFixedString_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1374106, 2270583) };
        return at.address();
    }

    inline re::WatchSpec NiStream__LoadFixedString()
    {
        return { .binding = "NiStream::LoadFixedString", .function = NiStream__LoadFixedString_at(), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
    }

    // NiStream::SaveFixedString (D/nistream-helpers)
    inline std::uintptr_t NiStream__SaveFixedString_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1014994, 2270584) };
        return at.address();
    }

    inline re::WatchSpec NiStream__SaveFixedString()
    {
        return { .binding = "NiStream::SaveFixedString", .function = NiStream__SaveFixedString_at(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // NiStream::LoadCString (D/nistream-helpers)
    inline std::uintptr_t NiStream__LoadCString_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(949310, 2270581) };
        return at.address();
    }

    inline re::WatchSpec NiStream__LoadCString()
    {
        return { .binding = "NiStream::LoadCString", .function = NiStream__LoadCString_at(), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
    }

    // NiStream::LoadCStringAsFixedString (D/nistream-helpers)
    inline std::uintptr_t NiStream__LoadCStringAsFixedString_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(217160, 2270585) };
        return at.address();
    }

    inline re::WatchSpec NiStream__LoadCStringAsFixedString()
    {
        return { .binding = "NiStream::LoadCStringAsFixedString",
            .function = NiStream__LoadCStringAsFixedString_at(),
            .prologues = { "405355564881EC20040000", "405355564881EC20040000", "405355564881EC20040000", "405355564881EC20040000" } };
    }

    // NiStream::SaveCString (D/nistream-helpers)
    inline std::uintptr_t NiStream__SaveCString_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(590316, 2270582) };
        return at.address();
    }

    inline re::WatchSpec NiStream__SaveCString()
    {
        return { .binding = "NiStream::SaveCString", .function = NiStream__SaveCString_at(), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
    }

    // NiTexture::Create (D/texture-create-path)
    inline std::uintptr_t NiTexture__Create_1_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1071950, 2270134) };
        return at.address();
    }

    inline re::WatchSpec NiTexture__Create_1()
    {
        return { .binding = "NiTexture::Create", .function = NiTexture__Create_1_at(), .prologues = { "48895C2418", "48895C2408", "48895C2408", "48895C2418" } };
    }

    // Scaleform::Render::ContextImpl::RenderNotify::EndFrameContextNotify (D/scaleform-tree)
    inline std::uintptr_t Scaleform__Render__ContextImpl__RenderNotify__EndFrameContextNotify_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(476718, 2288235) };
        return at.address();
    }

    inline re::WatchSpec Scaleform__Render__ContextImpl__RenderNotify__EndFrameContextNotify()
    {
        return { .binding = "Scaleform::Render::ContextImpl::RenderNotify::EndFrameContextNotify",
            .function = Scaleform__Render__ContextImpl__RenderNotify__EndFrameContextNotify_at(),
            .prologues = { "488B4110488D5108", "488B4110488D5108", "488B4110488D5108", "488B4110488D5108" } };
    }

    // Scaleform::Render::ContextImpl::Context::RemoveCaptureNotify (D/scaleform-tree)
    inline std::uintptr_t Scaleform__Render__ContextImpl__Context__RemoveCaptureNotify_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1186292, 2288256) };
        return at.address();
    }

    inline re::WatchSpec Scaleform__Render__ContextImpl__Context__RemoveCaptureNotify()
    {
        return { .binding = "Scaleform::Render::ContextImpl::Context::RemoveCaptureNotify",
            .function = Scaleform__Render__ContextImpl__Context__RemoveCaptureNotify_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // Scaleform::Render::TreeNode::IsBatchingDisabled (D/scaleform-tree)
    inline std::uintptr_t Scaleform__Render__TreeNode__IsBatchingDisabled_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(368430, 2290667) };
        return at.address();
    }

    inline re::WatchSpec Scaleform__Render__TreeNode__IsBatchingDisabled()
    {
        return { .binding = "Scaleform::Render::TreeNode::IsBatchingDisabled",
            .function = Scaleform__Render__TreeNode__IsBatchingDisabled_at(),
            .prologues = { "4883EC284C8BC1", "4883EC284C8BC1", "4883EC284C8BC1", "4883EC284C8BC1" } };
    }

    // Scaleform::Render::TreeNode::SetMatrix (D/scaleform-tree)
    inline std::uintptr_t Scaleform__Render__TreeNode__SetMatrix_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(296525, 2290678) };
        return at.address();
    }

    inline re::WatchSpec Scaleform__Render__TreeNode__SetMatrix()
    {
        return { .binding = "Scaleform::Render::TreeNode::SetMatrix",
            .function = Scaleform__Render__TreeNode__SetMatrix_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // Scaleform::Render::TreeNode::SetVisible (D/scaleform-tree)
    inline std::uintptr_t Scaleform__Render__TreeNode__SetVisible_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(812077, 2290686) };
        return at.address();
    }

    inline re::WatchSpec Scaleform__Render__TreeNode__SetVisible()
    {
        return { .binding = "Scaleform::Render::TreeNode::SetVisible",
            .function = Scaleform__Render__TreeNode__SetVisible_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // Scaleform::Render::TreeContainer::Insert (D/scaleform-tree)
    inline std::uintptr_t Scaleform__Render__TreeContainer__Insert_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1366481, 2290665) };
        return at.address();
    }

    inline re::WatchSpec Scaleform__Render__TreeContainer__Insert()
    {
        return { .binding = "Scaleform::Render::TreeContainer::Insert",
            .function = Scaleform__Render__TreeContainer__Insert_at(),
            .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // Scaleform::Render::TreeContainer::Remove (D/scaleform-tree)
    inline std::uintptr_t Scaleform__Render__TreeContainer__Remove_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(126985, 2290671) };
        return at.address();
    }

    // its start can't take a hook: its call at the offsets below in OG 147680 / NG 2285610 / VR 0x2119780 (read off the exes)
    inline std::uintptr_t Scaleform__Render__TreeContainer__Remove_site()
    {
        static const REL::Relocation<std::uintptr_t> caller{ REL::VariantID(147680, 2285610, 0x2119780) };
        constexpr std::array<std::uintptr_t, 4> OFFSETS{ 0x169, 0x1a5, 0x1a5, 0x169 };
        return caller.address() + OFFSETS[re::runtimeIndex()];
    }

    inline re::WatchSpec Scaleform__Render__TreeContainer__Remove()
    {
        return { .binding = "Scaleform::Render::TreeContainer::Remove",
            .function = Scaleform__Render__TreeContainer__Remove_at(),
            .sites = d_sites::absolute(d_sites::Scaleform__Render__TreeContainer__Remove()) };
    }

    // Scaleform::Render::TreeRoot::SetViewport (D/scaleform-tree)
    inline std::uintptr_t Scaleform__Render__TreeRoot__SetViewport_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1530610, 2290685) };
        return at.address();
    }

    inline re::WatchSpec Scaleform__Render__TreeRoot__SetViewport()
    {
        return { .binding = "Scaleform::Render::TreeRoot::SetViewport",
            .function = Scaleform__Render__TreeRoot__SetViewport_at(),
            .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
    }

    // ObjectTypeInfo::Dtor (D/script-type-dtor)
    inline std::uintptr_t ObjectTypeInfo__Dtor_at()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1047917, 2314513) };
        return at.address();
    }

    inline re::WatchSpec ObjectTypeInfo__Dtor()
    {
        return { .binding = "ObjectTypeInfo::Dtor", .function = ObjectTypeInfo__Dtor_at(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    // Scaleform::Event::Wait (R13/render-scaleform-waits, R15/events-scaleform-waits)
    inline re::WatchSpec Scaleform__Event__Wait()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(771663, 2284633) };
        // 1.10.163 0x203E320, 1.10.984 0x19617E0, 1.11.240 0x1A7CAB0, VR 0x20C6CF0
        return { .binding = "Scaleform::Event::Wait", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
    }

    /**
     * Every E8 call of Scaleform::WaitCondition::Wait (its start is `mov rcx, [rcx]; jmp`: no room for a hook) but the
     * two in Event::Wait, which D/scaleform-tree's watch holds: og 25 - 2, ng / ae 22 - 2, vr 25 - 2 (read off the exes).
     */
    inline re::WatchSpec Scaleform__WaitCondition__Wait_everywhere()
    {
        static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(451792, 2284705) };
        static const std::array<std::vector<std::uintptr_t>, 4> SITES{ {
            { 0x203b96b,
                0x203ba9b,
                0x203c177,
                0x203c18e,
                0x203cab9,
                0x203cade,
                0x203cf6a,
                0x203cf8c,
                0x203d85b,
                0x203d884,
                0x203d8b3,
                0x203e505,
                0x203e520,
                0x213db20,
                0x213dc70,
                0x21f6c5d,
                0x21ff033,
                0x21ff0cb,
                0x21ff16e,
                0x21ff23c,
                0x21ff28d,
                0x23f5d0b,
                0x23f63c0 },
            { 0x195f93d,
                0x195fa8d,
                0x19604ad,
                0x19604d0,
                0x1960f5d,
                0x1960f8b,
                0x1960fb7,
                0x19619c5,
                0x19619ee,
                0x1a24513,
                0x1a24662,
                0x1abe55d,
                0x1ac4795,
                0x1ac482d,
                0x1ac48c4,
                0x1ac4930,
                0x1ac49ce,
                0x1ac4a0f,
                0x1c6ba8d,
                0x1c6c1de },
            { 0x1a7ac0d,
                0x1a7ad5d,
                0x1a7b77d,
                0x1a7b7a0,
                0x1a7c22d,
                0x1a7c25b,
                0x1a7c287,
                0x1a7cc95,
                0x1a7ccbe,
                0x1b3fc43,
                0x1b3fd92,
                0x1bd9c7d,
                0x1bdfeb5,
                0x1bdff4d,
                0x1bdffe4,
                0x1be0050,
                0x1be00ee,
                0x1be012f,
                0x1d9992d,
                0x1d9a07e },
            { 0x20c433b,
                0x20c446b,
                0x20c4b47,
                0x20c4b5e,
                0x20c5489,
                0x20c54ae,
                0x20c593a,
                0x20c595c,
                0x20c622b,
                0x20c6254,
                0x20c6283,
                0x20c6ed5,
                0x20c6ef0,
                0x21c7c30,
                0x21c7d80,
                0x2280d6d,
                0x2289143,
                0x22891db,
                0x228927e,
                0x228934c,
                0x228939d,
                0x247fe1b,
                0x24804d0 },
        } };
        return { .binding = "Scaleform::WaitCondition::Wait (every call)", .function = at.address(), .sites = d_sites::absolute(SITES) };
    }
}
