// The VR: checked sweep, area hook IDs: the ID constants CL exposes for hooking, each found as the callee of a call in
// its caller's code, as S29/hook-targets does for TESFile's. The callers are named by another constant or by the VR
// Address Library; the edges are read on VR only (the flat runtimes keep their static check).

#include <cstring>
#include <filesystem>
#include <format>

#include "core/probe/Probe.h"

namespace re_bench::probe::sweep_hookids
{
    namespace
    {
        /**
         * Whether the code at a_function has a call or jump (E8, E9 or a 0F 8x conditional jump) to a_target within
         * a_bytes: how a hook target's ID is checked without calling it.
         */
        bool reaches(const std::uintptr_t a_function, const std::uintptr_t a_target, const std::size_t a_bytes)
        {
            if (!a_function || !a_target) {
                return false;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_function);
            for (std::size_t i = 0; i + 6 <= a_bytes; ++i) {
                std::int32_t rel = 0;
                if (code[i] == 0xE8 || code[i] == 0xE9) {
                    std::memcpy(&rel, code + i + 1, 4);
                    if (a_function + i + 5 + rel == a_target) {
                        return true;
                    }
                } else if (code[i] == 0x0F && (code[i + 1] & 0xF0) == 0x80) {
                    std::memcpy(&rel, code + i + 2, 4);
                    if (a_function + i + 6 + rel == a_target) {
                        return true;
                    }
                }
            }
            return false;
        }

        /**
         * The module a patch leads into, through one `jmp [rip+0]` trampoline (a mod's branch pool): its file name, or
         * the address when no module holds it (a heap trampoline of another kind).
         */
        std::string moduleOf(std::uintptr_t a_target)
        {
            const auto* jump = reinterpret_cast<const std::uint8_t*>(a_target);
            if (jump[0] == 0xFF && jump[1] == 0x25 && jump[2] == 0 && jump[3] == 0 && jump[4] == 0 && jump[5] == 0) {
                std::memcpy(&a_target, jump + 6, sizeof(a_target));
            }
            REX::W32::MEMORY_BASIC_INFORMATION memory{};
            char name[260]{};
            if (REX::W32::VirtualQuery(reinterpret_cast<const void*>(a_target), &memory, sizeof(memory)) && memory.allocationBase &&
                REX::W32::GetModuleFileNameA(static_cast<REX::W32::HMODULE>(memory.allocationBase), name, sizeof(name))) {
                return std::filesystem::path{ name }.filename().string();
            }
            return std::format("{:X}", a_target);
        }

        /**
         * Where other modules have patched the code at a_function within a_bytes, every place: a call or jump (E8, E9)
         * into committed executable memory outside the exe's .text, or a run of five or more NOPs. A mod that hooks a
         * call site leaves one of the two; a caller can carry several mods' patches (VR's Main::OnIdle). Empty when the
         * window holds only the game's code.
         */
        std::string patchIn(const std::uintptr_t a_function, const std::size_t a_bytes)
        {
            const auto text = REL::Module::get().segment(REL::Segment::text);
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_function);
            std::string found;
            const auto add = [&](const std::string& a_what) {
                found += (found.empty() ? "" : ", ") + a_what;
            };
            std::size_t nops = 0;
            for (std::size_t i = 0; i + 5 <= a_bytes; ++i) {
                nops = code[i] == 0x90 ? nops + 1 : 0;
                if (nops == 5) {
                    add(std::format("NOPs at +{:X}", i - 4));
                }
                if (code[i] != 0xE8 && code[i] != 0xE9) {
                    continue;
                }
                std::int32_t rel = 0;
                std::memcpy(&rel, code + i + 1, 4);
                const auto target = a_function + i + 5 + rel;
                if (target >= text.address() && target < text.address() + text.size()) {
                    continue;
                }
                REX::W32::MEMORY_BASIC_INFORMATION memory{};
                constexpr std::uint32_t ANY_EXECUTE = 0xF0; // PAGE_EXECUTE, _READ, _READWRITE, _WRITECOPY
                if (REX::W32::VirtualQuery(reinterpret_cast<const void*>(target), &memory, sizeof(memory)) && memory.state == REX::W32::MEM_COMMIT &&
                    (memory.protect & ANY_EXECUTE) != 0) {
                    add(std::format("{} at +{:X} to {:X} ({})", code[i] == 0xE8 ? "call" : "jmp", i, target, moduleOf(target)));
                    i += 4;
                }
            }
            return found;
        }

        /**
         * One call edge: the caller's address, the constant's, and how far into the caller the call is (VR offset + 0x20).
         */
        struct Edge
        {
            const char* name;
            std::uintptr_t from;
            std::uintptr_t to;
            std::size_t within;
        };

        /**
         * The VR edges; each caller's VR address is its OG ID's in the VR Address Library (VariantID(og, 0, vr): VR and
         * 1.10.163 only, never read on 1.10.984 and later).
         */
        std::vector<Edge> vrEdges()
        {
            static REL::Relocation<std::uintptr_t> makeSaveLoadGame{ REL::VariantID(1094472, 0, 0xD25560) };
            static REL::Relocation<std::uintptr_t> freeSaveLoadGame{ REL::VariantID(1001037, 0, 0xD255D0) };
            static REL::Relocation<std::uintptr_t> statsCaller{ REL::VariantID(819819, 0, 0xD4A230) };
            static REL::Relocation<std::uintptr_t> fontCaller{ REL::VariantID(903830, 0, 0x219A300) };
            static REL::Relocation<std::uintptr_t> boundInfoCaller{ REL::VariantID(707714, 0, 0x15AE60) };
            static REL::Relocation<std::uintptr_t> swapChunkCaller{ REL::VariantID(137064, 0, 0x140280) };
            static REL::Relocation<std::uintptr_t> dataHandlerCaller{ REL::VariantID(101967, 0, 0x125CB0) };
            static REL::Relocation<std::uintptr_t> ownedMapCaller{ REL::VariantID(440700, 0, 0x11EDE0) };
            static REL::Relocation<std::uintptr_t> dependenciesCaller{ REL::VariantID(57137, 0, 0x11E8E0) };
            static REL::Relocation<std::uintptr_t> onIdle{ REL::VariantID(633524, 0, 0xD83DE0) };
            return {
                { "OG 1094472 -> BGSSaveLoadGame::ConstructorID", makeSaveLoadGame.address(), RE::BGSSaveLoadGame::ConstructorID.address(), 0x60 },
                { "OG 1001037 -> BGSSaveLoadGame::DestructorID", freeSaveLoadGame.address(), RE::BGSSaveLoadGame::DestructorID.address(), 0x40 },
                { "SaveGameID -> SavePluginListID", RE::BGSSaveLoadGame::SaveGameID.address(), RE::BGSSaveLoadGame::SavePluginListID.address(), 0x120 },
                { "LoadGameID -> LoadPluginListID", RE::BGSSaveLoadGame::LoadGameID.address(), RE::BGSSaveLoadGame::LoadPluginListID.address(), 0x150 },
                { "LoadGameID -> BGSSaveLoadFormIDMap::LoadID", RE::BGSSaveLoadGame::LoadGameID.address(), RE::BGSSaveLoadFormIDMap::LoadID.address(), 0x220 },
                { "BGSSaveLoadGame::DestructorID -> BGSSaveLoadFormIDMap::DestructorID",
                    RE::BGSSaveLoadGame::DestructorID.address(),
                    RE::BGSSaveLoadFormIDMap::DestructorID.address(),
                    0x140 },
                { "OG 819819 -> BGSSaveLoadStatsMap::BuildStatsMapID", statsCaller.address(), RE::BGSSaveLoadStatsMap::BuildStatsMapID.address(), 0x140 },
                { "OG 903830 -> BSScaleformManager::ParseFontConfigID", fontCaller.address(), RE::BSScaleformManager::ParseFontConfigID.address(), 0x350 },
                { "OG 707714 -> ObjectBindPolicy::LoadFromBoundInfoBufferID",
                    boundInfoCaller.address(),
                    RE::BSScript::ObjectBindPolicy::LoadFromBoundInfoBufferID.address(),
                    0x230 },
                { "OG 137064 -> LoadModelMaterialSwapChunkID", swapChunkCaller.address(), RE::BGSModelMaterialSwap::LoadModelMaterialSwapChunkID.address(), 0x2D0 },
                { "OG 137064 -> LoadColorRemappingIndexChunkID", swapChunkCaller.address(), RE::BGSModelMaterialSwap::LoadColorRemappingIndexChunkID.address(), 0x200 },
                { "OG 101967 -> TESFile::AddToDataHandlerID", dataHandlerCaller.address(), RE::TESFile::AddToDataHandlerID.address(), 0x140 },
                { "OG 440700 -> TESFile::RemoveFromOwnedIDMapID", ownedMapCaller.address(), RE::TESFile::RemoveFromOwnedIDMapID.address(), 0x9A0 },
                { "OG 57137 -> TESFile::SetDependenciesCheckedID", dependenciesCaller.address(), RE::TESFile::SetDependenciesCheckedID.address(), 0x130 },
                { "OG 57137 -> TESFile::GenIndexTableID", dependenciesCaller.address(), RE::TESFile::GenIndexTableID.address(), 0x100 },
                { "Main::OnIdle (OG 633524) -> TaskQueueInterface::ProcessQueuesID", onIdle.address(), RE::TaskQueueInterface::ProcessQueuesID.address(), 0x830 },
            };
        }

        Step checkEdges(Context& ctx)
        {
            if (!REL::Module::IsVR()) {
                ctx.note("edges", "read on VR only");
                return Step::pass();
            }
            std::string missing;
            std::string patched;
            std::size_t found = 0;
            for (const auto& edge : vrEdges()) {
                if (reaches(edge.from, edge.to, edge.within)) {
                    ++found;
                } else if (const auto patch = edge.from ? patchIn(edge.from, edge.within) : std::string{}; !patch.empty()) {
                    // another mod rewrote the caller's code: the game's call can't be read live
                    patched += std::format("{}{} ({})", patched.empty() ? "" : "; ", edge.name, patch);
                } else {
                    missing += std::string(missing.empty() ? "" : "; ") + edge.name;
                }
            }
            ctx.note("edges found", std::to_string(found));
            if (!patched.empty()) {
                ctx.note("not checked, patched by a mod", patched);
            }
            return missing.empty() ? Step::pass() : Step::fail("no call: " + missing);
        }
    }

    // The hook ID constants, each called where its caller's code says
    REBENCH_PROBE("Sweep", "hook-id-edges", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "BGSSaveLoadGame's, BGSSaveLoadFormIDMap's, BGSSaveLoadStatsMap's, TESFile's, the material swap's, ParseFontConfig's, "
                           "ObjectBindPolicy's and TaskQueueInterface::ProcessQueues' hook IDs are the callees of their callers' calls (VR)",
        },
        checkEdges);
}
