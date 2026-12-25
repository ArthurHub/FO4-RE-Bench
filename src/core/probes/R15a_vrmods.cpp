// Round 15a (r15a), vrmods: the hook and patch sites Buffout 4 writes (the game's own bytes, or the mod's change), the
// world pass's globals True-Through-Scope reads (by the class of what they point at), AutoScrapBuffer's sized
// constructor (a block of the thread's scrap heap, or of the allocator a mod put there), and AIProcess / BSSkin calls
// the engine makes on its own (watched: the classes of their arguments).

#include <Windows.h>

#include <array>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r15a_vrmods
{
    namespace
    {
        using namespace d_common;

        // ---------------------------------------------------------------------------------------------------------
        // Memory and jumps

        bool readable(const std::uintptr_t a_at, const std::size_t a_size)
        {
            MEMORY_BASIC_INFORMATION info{};
            if (!a_at || !VirtualQuery(reinterpret_cast<LPCVOID>(a_at), &info, sizeof(info))) {
                return false;
            }
            const auto end = reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize;
            return info.State == MEM_COMMIT && (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0 && a_at + a_size <= end;
        }

        std::string moduleName(const std::uintptr_t a_at)
        {
            HMODULE module = nullptr;
            char name[MAX_PATH]{};
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(a_at), &module) && module &&
                GetModuleFileNameA(module, name, MAX_PATH)) {
                return std::filesystem::path(name).filename().string();
            }
            return {};
        }

        /**
         * Where a jump or call at a_at leads (E8/E9 rel32, FF 15/25 [rip], mov rax, imm64; jmp rax), 0 when it is none.
         */
        std::uintptr_t jumpAt(const std::uintptr_t a_at)
        {
            if (!readable(a_at, 12)) {
                return 0;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
            std::int32_t displacement = 0;
            std::uintptr_t target = 0;
            if (code[0] == 0xE9 || code[0] == 0xE8) {
                std::memcpy(&displacement, code + 1, sizeof(displacement));
                return a_at + 5 + displacement;
            }
            if (code[0] == 0xFF && (code[1] == 0x25 || code[1] == 0x15)) {
                std::memcpy(&displacement, code + 2, sizeof(displacement));
                if (readable(a_at + 6 + displacement, sizeof(target))) {
                    std::memcpy(&target, reinterpret_cast<const void*>(a_at + 6 + displacement), sizeof(target));
                }
                return target;
            }
            if (code[0] == 0x48 && code[1] == 0xB8 && code[10] == 0xFF && (code[11] == 0xE0 || code[11] == 0xD0)) {
                std::memcpy(&target, code + 2, sizeof(target));
                return target;
            }
            return 0;
        }

        /**
         * The module a code stub outside every module calls into: the first absolute address in its first 96 bytes (mov
         * r64, imm64, or call / jmp [rip]) that a module other than the exe owns, with " (through a stub)"; empty if none.
         */
        std::string stubModule(const std::uintptr_t a_at)
        {
            constexpr std::size_t SPAN = 96;
            if (!readable(a_at, SPAN + 10)) {
                return {};
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
            const auto exe = REL::Module::get().base();
            for (std::size_t i = 0; i < SPAN; ++i) {
                std::uintptr_t address = 0;
                if ((code[i] == 0x48 || code[i] == 0x49) && code[i + 1] >= 0xB8 && code[i + 1] <= 0xBF) {
                    std::memcpy(&address, code + i + 2, sizeof(address));
                } else if (code[i] == 0xFF && (code[i + 1] == 0x15 || code[i + 1] == 0x25)) {
                    std::int32_t displacement = 0;
                    std::memcpy(&displacement, code + i + 2, sizeof(displacement));
                    const auto slot = a_at + i + 6 + displacement;
                    if (readable(slot, sizeof(address))) {
                        std::memcpy(&address, reinterpret_cast<const void*>(slot), sizeof(address));
                    }
                }
                if (!address) {
                    continue;
                }
                HMODULE module = nullptr;
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(address), &module) &&
                    module && reinterpret_cast<std::uintptr_t>(module) != exe) {
                    return moduleName(address) + " (through a stub)";
                }
            }
            return {};
        }

        /**
         * The module a jump at a_at ends in after up to six stub hops, "the exe" when it stays in the game's code, empty
         * when it is no jump or ends in memory no module owns.
         */
        std::string jumpModule(const std::uintptr_t a_at)
        {
            const auto text = REL::Module::get().segment(REL::Segment::text);
            auto target = jumpAt(a_at);
            for (int hop = 0; hop < 6 && target; ++hop) {
                if (target >= text.address() && target < text.address() + text.size()) {
                    return "the exe";
                }
                if (auto name = moduleName(target); !name.empty()) {
                    return name;
                }
                const auto next = jumpAt(target);
                if (!next) {
                    return stubModule(target);
                }
                target = next;
            }
            return {};
        }

        std::string hex(const std::uintptr_t a_at, const std::size_t a_size)
        {
            std::string out;
            if (!readable(a_at, a_size)) {
                return out;
            }
            for (std::size_t i = 0; i < a_size; ++i) {
                out += std::format("{:02X}", reinterpret_cast<const std::uint8_t*>(a_at)[i]);
            }
            return out;
        }

        // the mods of the test installs that write these sites: Buffout 4 (VR), Addictol (1.11.240)
        std::string sitePatcherLoaded()
        {
            for (const char* name : { "Buffout4.dll", "Addictol.dll" }) {
                if (GetModuleHandleA(name)) {
                    return name;
                }
            }
            return {};
        }

        // ---------------------------------------------------------------------------------------------------------
        // Buffout 4 (VR)'s known writes, as its source (1.38.3) writes them: BakaMaxPapyrusOps.h,
        // SmallBlockAllocatorPatch.h, CreateTexture2DWarning.cpp, FasterWorkshopPatch.cpp

        std::uint64_t read64(const std::uintptr_t a_at)
        {
            std::uint64_t value = 0;
            if (readable(a_at, sizeof(value))) {
                std::memcpy(&value, reinterpret_cast<const void*>(a_at), sizeof(value));
            }
            return value;
        }

        std::int32_t read32(const std::uintptr_t a_at)
        {
            std::int32_t value = 0;
            if (readable(a_at, sizeof(value))) {
                std::memcpy(&value, reinterpret_cast<const void*>(a_at), sizeof(value));
            }
            return value;
        }

        /**
         * Whether the bytes at a_at are a_pattern, where -1 matches any byte.
         */
        bool bytesAre(const std::uintptr_t a_at, const std::initializer_list<int> a_pattern)
        {
            if (!readable(a_at, a_pattern.size())) {
                return false;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
            std::size_t i = 0;
            for (const auto expected : a_pattern) {
                if (expected >= 0 && code[i] != expected) {
                    return false;
                }
                ++i;
            }
            return true;
        }

        /**
         * The code a branch at a_at ends in, through a trampoline's stubs (E9 rel32, FF 25 [rip] with its slot), at most
         * four hops.
         */
        std::uintptr_t branchEnd(std::uintptr_t a_at)
        {
            for (int hop = 0; hop < 4 && readable(a_at, 6); ++hop) {
                if (bytesAre(a_at, { 0xE9 })) {
                    a_at = a_at + 5 + read32(a_at + 1);
                } else if (bytesAre(a_at, { 0xFF, 0x25 })) {
                    a_at = static_cast<std::uintptr_t>(read64(a_at + 6 + read32(a_at + 2)));
                } else {
                    break;
                }
            }
            return a_at;
        }

        struct KnownWrite
        {
            // one of the seven sites, on VR with Buffout4.dll loaded
            bool applies = false;
            bool matches = false;
            std::string what;
        };

        /**
         * Buffout 4's MaxPapyrusOpsPerFrame at CodeTasklet::Process +0x4F0: 13 NOPs, a branch at their start to code of
         * its own that counts the op (inc r14d), tests its budget and jumps back to the loop's start (+0xA0) or past the
         * patch (+0x4FD). Gives the budget, or nothing when the shape isn't there.
         */
        std::optional<std::int32_t> papyrusOpsBudget(const std::uintptr_t a_at)
        {
            if (!bytesAre(a_at, { 0xE9, -1, -1, -1, -1, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 })) {
                return std::nullopt;
            }
            const auto code = branchEnd(a_at);
            if (!readable(code, 48) || !bytesAre(code, { 0x41, 0xFF, 0xC6, 0x41 })) {
                return std::nullopt;
            }
            std::int32_t budget = -1;
            if (bytesAre(code + 4, { 0x83, 0xFE })) {
                budget = static_cast<std::int8_t>(*reinterpret_cast<const std::uint8_t*>(code + 6));
            } else if (bytesAre(code + 4, { 0x81, 0xFE })) {
                budget = read32(code + 6);
            } else {
                return std::nullopt;
            }
            const auto loopStart = a_at - 0x4F0 + 0xA0;
            const auto loopEnd = a_at + 0xD;
            bool start = false;
            bool end = false;
            for (std::uintptr_t i = 0; i < 38; ++i) {
                if (bytesAre(code + i, { 0x48, 0xB9 })) {
                    const auto value = static_cast<std::uintptr_t>(read64(code + i + 2));
                    start = start || value == loopStart;
                    end = end || value == loopEnd;
                }
            }
            return start && end ? std::optional(budget) : std::nullopt;
        }

        /**
         * Buffout 4 (VR)'s own write at the seven sites only it patches on VR, in the shape its source writes there: a
         * pass sees that mod's known write, not just any jump into a DLL.
         */
        KnownWrite buffoutWrite(const std::string_view a_name, const std::uintptr_t a_at)
        {
            constexpr std::string_view BUFFOUT = "Buffout4.dll";
            KnownWrite known;
            if (!REL::Module::IsVR() || !GetModuleHandleA("Buffout4.dll")) {
                return known;
            }
            known.applies = true;
            if (a_name == "GameResetEndSaveLoad" || a_name == "ReloadScriptsEndSaveLoad") {
                // FixToggleScriptsCommand: write_call<5> to its own EndSaveLoad
                known.matches = bytesAre(a_at, { 0xE8 }) && jumpModule(a_at) == BUFFOUT;
                known.what = "FixToggleScriptsCommand's call into Buffout4.dll";
            } else if (a_name == "UserPoolRegister") {
                // SmallBlockAllocatorPatch: the RegisterUserPool call filled with five NOPs
                known.matches = bytesAre(a_at, { 0x90, 0x90, 0x90, 0x90, 0x90 });
                known.what = "SmallBlockAllocatorPatch's five NOPs";
            } else if (a_name == "CodeTaskletOpsLimit") {
                const auto budget = papyrusOpsBudget(a_at);
                known.matches = budget.has_value();
                known.what = budget ? std::format("MaxPapyrusOpsPerFrame's check, {} ops a frame, back into Process", *budget) : "MaxPapyrusOpsPerFrame's branch and check";
            } else if (a_name == "CreateTextureRequestedCall") {
                // CreateTexture2DWarning: 7 NOPs, call [rip] at their start to code that redoes lea r9, [rdi+8] and jumps
                // (mov rax, imm64; jmp rax) to its CreateTexture2D check
                const auto stub = bytesAre(a_at, { 0xFF, 0x15, -1, -1, -1, -1, 0x90 }) ? static_cast<std::uintptr_t>(read64(a_at + 6 + read32(a_at + 2))) : 0;
                known.matches = stub && bytesAre(stub, { 0x4C, 0x8D, 0x4F, 0x08, 0x48, 0xB8 }) && bytesAre(stub + 14, { 0xFF, 0xE0 }) &&
                                moduleName(static_cast<std::uintptr_t>(read64(stub + 6))) == BUFFOUT;
                known.what = "CreateTexture2DWarning's call to lea r9, [rdi+8] and its check in Buffout4.dll";
            } else if (a_name == "WorkshopMenuLeafNodeTest") {
                // FasterWorkshopPatch: a branch to code that loads the context and the keyword, calls its handler and
                // jumps on past the loop (+0x23), both through slots after the code
                const auto code = branchEnd(a_at);
                const bool shape =
                    bytesAre(a_at, { 0xE9 }) && bytesAre(code, { 0x48, 0x8D, 0x4D, 0xD8, 0x48, 0x8B, 0x55, 0xD8, 0x48, 0x8B, 0x12, 0xFF, 0x15, -1, -1, -1, -1, 0xFF, 0x25 });
                const auto handler = shape ? static_cast<std::uintptr_t>(read64(code + 17 + read32(code + 13))) : 0;
                const auto resume = shape ? static_cast<std::uintptr_t>(read64(code + 23 + read32(code + 19))) : 0;
                known.matches = shape && resume == a_at + 0x23 && moduleName(handler) == BUFFOUT;
                known.what = "FasterWorkshopPatch's leaf-node code, its handler in Buffout4.dll, resuming at +0x23";
            } else {
                known.applies = false;
            }
            return known;
        }

        /**
         * Notes a_name's known-write verdict; false (with the reason in a_wrong) when Buffout 4's write isn't there.
         */
        bool judgeKnown(Context& ctx, const char* a_name, const KnownWrite& a_known, const std::string& a_bytes, std::vector<std::string>& a_wrong)
        {
            ctx.note(a_name, std::format("{} -> {}{}", a_bytes, a_known.matches ? "Buffout 4's known write: " : "not Buffout 4's known write: ", a_known.what));
            if (!a_known.matches) {
                a_wrong.push_back(std::format("{}: Buffout4.dll is loaded but the site doesn't hold its known write ({})", a_name, a_bytes));
            }
            return a_known.matches;
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/vrmods-sites

        struct CallEntry
        {
            const char* name;
            const RE::HookSites::CallSite& site;
        };

        struct PatchEntry
        {
            const char* name;
            const RE::HookSites::PatchSite& site;
        };

        const std::array<CallEntry, 18>& callSites()
        {
            using namespace RE::HookSites;
            static const std::array<CallEntry, 18> sites{ {
                { "SaveGameEndSaveLoad", SaveGameEndSaveLoad },
                { "LoadGameEndSaveLoad", LoadGameEndSaveLoad },
                { "GameResetEndSaveLoad", GameResetEndSaveLoad },
                { "ReloadScriptsEndSaveLoad", ReloadScriptsEndSaveLoad },
                { "DumpPersistenceFreeze", DumpPersistenceFreeze },
                { "EnterCommandStateSayCommand", EnterCommandStateSayCommand },
                { "CombatSetTargetStartDialogue", CombatSetTargetStartDialogue },
                { "WarpAgentInitCanWarp", WarpAgentInitCanWarp },
                { "PackageLocationGetPrimitive", PackageLocationGetPrimitive },
                { "MTAEndAccumulationSubmit", MTAEndAccumulationSubmit },
                { "HavokInitMemorySystem", HavokInitMemorySystem },
                { "LevelUpZoomGridUsingGamepad", LevelUpZoomGridUsingGamepad },
                { "ProcessLookInputUsingGamepad", ProcessLookInputUsingGamepad },
                { "ProcessLookControlsUsingGamepad", ProcessLookControlsUsingGamepad },
                { "PitchOffsetChaseUsingGamepad", PitchOffsetChaseUsingGamepad },
                { "UserPoolRegister", UserPoolRegister },
                { "ImageSpaceModifierLoadAdapter", ImageSpaceModifierLoadAdapter },
                { "WorkshopMenuCheckForValidChildren", WorkshopMenuCheckForValidChildren },
            } };
            return sites;
        }

        const std::array<PatchEntry, 9>& patchSites()
        {
            using namespace RE::HookSites;
            static const std::array<PatchEntry, 9> sites{ {
                { "CodeTaskletOpsLimit", CodeTaskletOpsLimit },
                { "CreateSwapChainCall", CreateSwapChainCall },
                { "ApplySkinningBoneCount", ApplySkinningBoneCount },
                { "InputSwitchDtorEntry", InputSwitchDtorEntry },
                { "AutoScrapBufferSizedFreeTop", AutoScrapBufferSizedFreeTop },
                { "D3DResourceThreadCreateTexture", D3DResourceThreadCreateTexture },
                { "CreateTextureRequestedCall", CreateTextureRequestedCall },
                { "CreateDeferredTextureCopyCall", CreateDeferredTextureCopyCall },
                { "WorkshopMenuLeafNodeTest", WorkshopMenuLeafNodeTest },
            } };
            return sites;
        }

        /**
         * Each site: the game's own call or bytes (the instruction read off this runtime's exe), or a change a mod made:
         * a jump into the module that wrote it, or, for a patch site, bytes changed in place while that mod is loaded. On
         * VR with Buffout4.dll loaded, the seven sites only it patches must hold its known write (buffoutWrite).
         */
        Step sitesStep(Context& ctx)
        {
            std::vector<std::string> wrong;
            std::size_t own = 0;
            std::size_t byMod = 0;
            std::size_t absent = 0;
            const auto patcher = sitePatcherLoaded();
            for (const auto& [name, site] : callSites()) {
                if (!site.address()) {
                    ++absent;
                    continue;
                }
                if (site.Verify()) {
                    ++own;
                    continue;
                }
                if (const auto known = buffoutWrite(name, site.address()); known.applies) {
                    byMod += judgeKnown(ctx, name, known, hex(site.address(), 5), wrong) ? 1 : 0;
                    continue;
                }
                // a call a patcher removed: five NOPs in place of the call (Buffout 4's UserPoolRegister)
                if (!patcher.empty() && std::memcmp(reinterpret_cast<const void*>(site.address()), "\x90\x90\x90\x90\x90", 5) == 0) {
                    ctx.note(name, std::format("{} -> the call removed while {} is loaded", hex(site.address(), 5), patcher));
                    ++byMod;
                    continue;
                }
                const auto module = jumpModule(site.address());
                ctx.note(name, std::format("{} -> {}", hex(site.address(), 5), module.empty() ? "no module" : module));
                if (module.empty() || module == "the exe") {
                    const auto target = jumpAt(site.address());
                    ctx.note(std::string(name) + " target", std::format("{:X}: {}", target, hex(target, 24)));
                    wrong.push_back(std::format("{}: neither the call nor a mod's redirect", name));
                } else {
                    ++byMod;
                }
            }
            for (const auto& [name, site] : patchSites()) {
                if (!site.address()) {
                    ++absent;
                    continue;
                }
                if (site.Verify()) {
                    ++own;
                    continue;
                }
                if (const auto known = buffoutWrite(name, site.address()); known.applies) {
                    byMod += judgeKnown(ctx, name, known, hex(site.address(), site.size()), wrong) ? 1 : 0;
                    continue;
                }
                const auto module = jumpModule(site.address());
                ctx.note(name, std::format("{} -> {}", hex(site.address(), site.size()), module.empty() ? "no jump" : module));
                if (!module.empty() && module != "the exe") {
                    ++byMod;
                } else if (!patcher.empty()) {
                    ctx.note(name + std::string(" patcher"), "changed in place while " + patcher + " is loaded");
                    ++byMod;
                } else {
                    wrong.push_back(std::format("{}: neither its bytes nor a mod's change ({})", name, hex(site.address(), site.size())));
                }
            }
            ctx.note("sites", std::format("{} the game's own, {} a mod's, {} not on this runtime", own, byMod, absent));
            if (!wrong.empty()) {
                return Step::fail(wrong.front());
            }
            return Step::pass(std::format("{} sites the game's own, {} changed by a mod", own, byMod));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/vrmods-drawworld

        /**
         * Each DrawWorld global by its own identity in a loaded world: the accumulator, the first-person camera and the
         * culling processes hold an object of exactly their class (RTTI), the two geometry-list ones two objects; the
         * first-person root is the player's first-person 3D, the node Main's start-up hands DrawWorld (PlayerCharacter
         * Get3D(true), VR 0xD893A7); the first-person camera, which DrawWorld makes and never attaches, isn't the world's.
         */
        Step drawWorldStep(Context& ctx)
        {
            struct Global
            {
                const char* name;
                const void* object;
                const char* className;
            };

            const std::array<Global, 5> globals{ {
                { "DrawWorld accumulator", RE::DrawWorld::GetDrawWorldAccumulator().get(), "BSShaderAccumulator" },
                { "first-person camera", RE::DrawWorld::GetFirstPersonCamera(), "NiCamera" },
                { "culling process", RE::DrawWorld::GetCullingProcess(), "BSCullingProcess" },
                { "geometry-list culling process", RE::DrawWorld::GetGeometryListCullingProcess(), "BSGeometryListCullingProcess" },
                { "geometry-list culling process 2", RE::DrawWorld::GetGeometryListCullingProcess2(), "BSGeometryListCullingProcess" },
            } };
            std::string wrong;
            for (const auto& global : globals) {
                const auto name = className(global.object);
                ctx.note(global.name, std::format("{} at {:#x}", name, reinterpret_cast<std::uintptr_t>(global.object)));
                if (name != global.className) {
                    wrong += std::format(" the {} is a {}, not a {};", global.name, name, global.className);
                }
            }
            if (globals[3].object && globals[3].object == globals[4].object) {
                wrong += " the two geometry-list culling processes are one object;";
            }
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* root = RE::DrawWorld::GetFirstPersonRoot();
            const auto* firstPerson = player ? player->Get3D(true) : nullptr;
            ctx.note("first-person root",
                std::format("{} at {:#x}; the player's first-person 3D {} at {:#x}",
                    className(root),
                    reinterpret_cast<std::uintptr_t>(root),
                    className(firstPerson),
                    reinterpret_cast<std::uintptr_t>(firstPerson)));
            if (!root || root != firstPerson) {
                wrong += " the first-person root isn't the player's first-person 3D;";
            }
            const auto* camera = RE::DrawWorld::GetFirstPersonCamera();
            const auto* worldCamera = RE::Main::WorldRootCamera();
            ctx.note("world camera", std::format("{} at {:#x}", className(worldCamera), reinterpret_cast<std::uintptr_t>(worldCamera)));
            if (camera) {
                ctx.note("first-person camera parent", className(camera->parent));
                if (camera == worldCamera) {
                    wrong += " the first-person camera is the world's camera;";
                }
            }
            if (!wrong.empty()) {
                return Step::fail("wrong:" + wrong);
            }
            return Step::pass("each global holds its class; the first-person root is the player's first-person 3D");
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/vrmods-autoscrap

        /**
         * AutoScrapBuffer(64, 16) gives a 16-aligned block the probe can write, inside the thread's scrap heap; with a
         * mod's allocator in its place (the AutoScrapBufferSizedFreeTop site changed) only the alignment is judged.
         */
        Step autoScrapStep(Context& ctx)
        {
            auto* heap = RE::MemoryManager::GetSingleton().GetThreadScrapHeap();
            const bool replaced = !RE::HookSites::AutoScrapBufferSizedFreeTop.Verify();
            RE::MemoryManager::AutoScrapBuffer buffer(64, 16);
            const auto at = reinterpret_cast<std::uintptr_t>(buffer.GetPtr());
            ctx.note("block", std::format("{:#x}{}", at, replaced ? " (the allocation site is a mod's)" : ""));
            if (!at || (at & 0xF) != 0) {
                return Step::fail(std::format("the block at {:#x} is null or not 16-aligned", at));
            }
            std::memset(buffer.GetPtr(), 0x5A, 64);
            if (replaced) {
                return Step::pass("a mod's allocator: 16-aligned and writable");
            }
            if (!heap || !heap->baseAddress || at < reinterpret_cast<std::uintptr_t>(heap->baseAddress) || at + 64 > reinterpret_cast<std::uintptr_t>(heap->endAddress)) {
                return Step::fail("the block isn't inside the thread's scrap heap");
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/vrmods-watch

        enum Watched : std::size_t
        {
            kCheckForNewPackage,
            kChangeProcessLevel,
            kUpdateModelBound,
            kWatchedCount
        };

        const std::vector<re::WatchSpec>& watchSpecs()
        {
            static const std::vector<re::WatchSpec> specs{
                { .binding = "AIProcess::CheckForNewPackage",
                    .function = REL::Relocation<std::uintptr_t>{ REL::RelocationID(609985, 2231539) }.address(),
                    .prologues = { "48895C2408", "48896C2420", "48896C2420", "48895C2408" } },
                { .binding = "Actor::ChangeProcessLevel",
                    .function = REL::Relocation<std::uintptr_t>{ REL::RelocationID(408476, 2229929) }.address(),
                    .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                { .binding = "BSSkin::Instance::UpdateModelBound",
                    .function = REL::Relocation<std::uintptr_t>{ REL::RelocationID(1084965, 2270467) }.address(),
                    .prologues = { "488BC44881ECB8000000", "488BC44881ECA8000000", "488BC44881ECA8000000", "488BC44881ECB8000000" } },
            };
            return specs;
        }

        bool isActorClass(const std::uint64_t a_object)
        {
            const auto name = className(reinterpret_cast<const void*>(a_object));
            return name == "Actor" || name == "PlayerCharacter";
        }

        constexpr std::uint32_t WATCH_FRAMES = 300;

        // the first actor argument that wasn't an actor while the call ran, per watch (CheckForNewPackage, ChangeProcessLevel)
        std::atomic<std::uint32_t> g_notActor[2]{};
        std::string g_notActorName[2];

        /**
         * Checks argument a_index of each call as it runs (an actor; CheckForNewPackage also takes null and returns at once)
         * and keeps the first that isn't one.
         */
        void checkActorLive(re::Watch& a_watch, const std::size_t a_slot, const std::size_t a_index)
        {
            a_watch.setAfter([=](const re::WatchCall& a_call) {
                const auto object = a_call.args[a_index];
                if (object != 0 && !isActorClass(object) && g_notActor[a_slot].fetch_add(1) == 0) {
                    g_notActorName[a_slot] = className(reinterpret_cast<const void*>(object));
                }
            });
        }

        /**
         * Watches the three while the world runs for WATCH_FRAMES: CheckForNewPackage gets an actor (rdx), ChangeProcessLevel
         * is called on an actor, UpdateModelBound on a BSSkin::Instance. One the engine didn't call is noted, not judged.
         */
        Step watchStep(Context& ctx)
        {
            if (ctx.step() == 0) {
                const auto installed = installAll(ctx, watchSpecs());
                checkActorLive(*installed[kCheckForNewPackage], 0, 1);
                checkActorLive(*installed[kChangeProcessLevel], 1, 0);
                return Step::next();
            }
            if (ctx.step() < WATCH_FRAMES) {
                return Step::next();
            }
            const auto& specs = watchSpecs();
            std::vector<re::Watch*> watches;
            for (const auto& spec : specs) {
                watches.push_back(&re::installWatch(spec));
            }
            // judged in the hook (checkActorLive): an actor freed since may have no RTTI left by now
            const auto actorArg = [](const std::size_t a_slot, const std::size_t a_index) {
                return [=](const re::WatchCall&) -> std::optional<std::string> {
                    return g_notActor[a_slot] == 0 ? std::nullopt
                                                   : std::optional<std::string>(std::format("{} call(s) with argument {} not an actor while it ran, the first a {}",
                                                         g_notActor[a_slot].load(),
                                                         a_index,
                                                         g_notActorName[a_slot]));
                };
            };
            const auto why = firstOf({
                judgeSeen(ctx, specs[kCheckForNewPackage], *watches[kCheckForNewPackage], actorArg(0, 1)),
                judgeSeen(ctx, specs[kChangeProcessLevel], *watches[kChangeProcessLevel], actorArg(1, 0)),
                judgeSeen(ctx, specs[kUpdateModelBound], *watches[kUpdateModelBound], argClass(0, "BSSkin::Instance")),
            });
            if (why) {
                return Step::fail(*why);
            }
            std::size_t seen = 0;
            for (const auto* watch : watches) {
                seen += watch->calls() > 0 ? 1 : 0;
            }
            if (seen == 0) {
                return Step::skip(std::format("the engine called none of the three in {} frames", WATCH_FRAMES));
            }
            return Step::pass(std::format("{} of 3 watched calls seen and judged", seen));
        }
    }

    REBENCH_PROBE("R15a", "vrmods-sites", Safety::Safe,
        { .kind = Kind::Hook,
            .description = "Buffout 4's 27 hook and patch sites (8 absent on 1.10.984 and 1.11.x): the game's own call or bytes, or the mod's change "
                           "(on VR, Buffout 4's known write at the seven sites only it patches)" },
        sitesStep);

    REBENCH_PROBE("R15a", "vrmods-drawworld", Safety::Safe,
        { .kind = Kind::Read,
            .needs = { "world" },
            .description = "DrawWorld's globals hold their classes (RTTI); the first-person root is the player's first-person 3D, the camera "
                           "not the world's" },
        drawWorldStep);

    REBENCH_PROBE("R15a", "vrmods-autoscrap", Safety::Safe, { .kind = Kind::Call, .description = "AutoScrapBuffer(size, alignment): an aligned block of the thread's scrap heap" },
        autoScrapStep);

    REBENCH_PROBE("R15a", "vrmods-watch", Safety::Safe,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "CheckForNewPackage, ChangeProcessLevel and BSSkin::Instance::UpdateModelBound as the engine calls them" },
        watchStep);
}

namespace re_bench::probe::r15a_vrmods
{
    namespace
    {
        // ---------------------------------------------------------------------------------------------------------
        // R15a/vrmods-aiprocess

        constexpr std::uint32_t SETTLER_FRAMES = 900;

        const re::WatchSpec& forceWeaponSpec()
        {
            static const re::WatchSpec spec{ .binding = "AIProcess::ForceWeaponDrawnSheathed",
                .function = REL::Relocation<std::uintptr_t>{ REL::RelocationID(701511, 2232341) }.address(),
                .prologues = { "48895C2418", "405641564157", "405641564157", "48895C2418" } };
            return spec;
        }

        struct AIRun
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
        };

        /**
         * The command, timer and ignore-combat setters on the probe's settler, each read back through CL's
         * HighProcessData / AIProcess fields (the offsets the four exes' setters write, read the same on all four).
         */
        std::optional<std::string> setterChecks(Context& ctx, RE::Actor& a_actor, RE::AIProcess& a_process)
        {
            auto& high = *a_process.high;
            const auto saved = std::make_tuple(high.packageEvalTimer,
                high.procedureEvalTimer,
                high.commandPackage,
                high.doingCommand,
                high.inCommandState,
                high.inWorkShopCommandState,
                high.commandType);
            const auto restore = [&]() {
                std::tie(high.packageEvalTimer,
                    high.procedureEvalTimer,
                    high.commandPackage,
                    high.doingCommand,
                    high.inCommandState,
                    high.inWorkShopCommandState,
                    high.commandType) = saved;
            };

            a_process.SetEvalTimer(2.5F);
            a_process.SetProcedureEvalTimer(1.5F);
            if (!common::fEqual(high.packageEvalTimer, 2.5F) || !common::fEqual(high.procedureEvalTimer, 1.5F)) {
                restore();
                return std::format("timers read {} / {} after SetEvalTimer(2.5) / SetProcedureEvalTimer(1.5)", high.packageEvalTimer, high.procedureEvalTimer);
            }

            a_process.SetDoingCommand(true);
            const bool doingOn = high.doingCommand;
            a_process.SetDoingCommand(false);
            if (!doingOn || high.doingCommand) {
                restore();
                return "SetDoingCommand(true / false) didn't set and clear doingCommand";
            }

            auto& packages = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESPackage>();
            auto* package = packages.empty() ? nullptr : packages[0];
            if (package) {
                a_process.SetCommandPackage(package);
                const bool set = high.commandPackage == package && high.doingCommand;
                a_process.SetCommandPackage(nullptr);
                if (!set || high.commandPackage || high.doingCommand) {
                    restore();
                    return "SetCommandPackage(package / null) didn't set and clear commandPackage and doingCommand";
                }
            }

            // commanded and in a workshop command: then the release clears the command package, doing flag and type
            high.commandPackage = package;
            high.doingCommand = true;
            a_process.SetCommandState(true, true, &a_actor);
            const bool entered = high.inCommandState && high.inWorkShopCommandState;
            a_process.SetCommandState(false, false, &a_actor);
            const bool released = !high.inCommandState && !high.inWorkShopCommandState && !high.commandPackage && !high.doingCommand && std::to_underlying(high.commandType) == 0;
            restore();
            if (!entered || !released) {
                return std::format("SetCommandState: entered {}, released and cleared {}", entered, released);
            }

            // the engine computed ignoringCombat when the running package started; recomputing gives it back
            if (a_process.currentPackage.package) {
                const bool engine = a_process.ignoringCombat;
                a_process.ignoringCombat = !engine;
                a_process.CalculateIgnoreCombatState(&a_actor);
                const bool again = a_process.ignoringCombat;
                a_process.ignoringCombat = engine;
                ctx.note("ignoringCombat", std::format("engine {}, recomputed {}", engine, again));
                if (again != engine) {
                    return "CalculateIgnoreCombatState gave another ignoringCombat than the engine's for the same package";
                }
            } else {
                ctx.note("ignoringCombat", "the settler runs no package: not judged");
            }
            return std::nullopt;
        }

        /**
         * Watches ForceWeaponDrawnSheathed (the engine calls it from BipedAnim::AttachBipedWeapon), places a settler of
         * its own, runs the setter checks on it once it has a high process and 3D, then judges the watched calls:
         * `this` is the actor's own process, the biped pointer is set, the actor is an actor.
         */
        Step aiProcessStep(Context& ctx)
        {
            auto& run = ctx.state<AIRun>();
            if (ctx.step() == 0) {
                for (auto* watch : installAll(ctx, { forceWeaponSpec() })) {
                    // the biped pointer is the caller's own: read while the call runs
                    keepText(*watch, [](const re::WatchCall& a_call) -> std::string {
                        const auto* biped = reinterpret_cast<const RE::BSTSmartPointer<RE::BipedAnim>*>(a_call.args[1]);
                        return biped && biped->get() ? "a biped" : "no biped";
                    });
                }
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* process = actor ? actor->currentProcess : nullptr;
            if (!process || !process->high || !actor->Get3D()) {
                if (++run.waited < SETTLER_FRAMES) {
                    return Step::next();
                }
                removeSettler(ctx, run.handle);
                return Step::fail(std::format("the settler got no high process or 3D in {} frames", SETTLER_FRAMES));
            }
            const auto why = setterChecks(ctx, *actor, *process);
            removeSettler(ctx, run.handle);
            if (why) {
                return Step::fail(*why);
            }
            const auto& watch = re::installWatch(forceWeaponSpec());
            const auto watched = judgeSeen(ctx, forceWeaponSpec(), watch, [](const re::WatchCall& a_call) -> std::optional<std::string> {
                if (!isActorClass(a_call.args[2])) {
                    return std::format("argument 2 is a {}, not an actor", className(reinterpret_cast<const void*>(a_call.args[2])));
                }
                const auto* caller = reinterpret_cast<const RE::Actor*>(a_call.args[2]);
                if (a_call.args[0] != reinterpret_cast<std::uint64_t>(caller->currentProcess)) {
                    return "this isn't the actor's own process";
                }
                if (keptText(a_call) == "no biped") {
                    return "the biped smart pointer is empty";
                }
                return std::nullopt;
            });
            if (watched) {
                return Step::fail(*watched);
            }
            return Step::pass(std::format("setters read back; ForceWeaponDrawnSheathed seen {} times", watch.calls()));
        }
    }

    REBENCH_PROBE("R15a", "vrmods-aiprocess", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "AIProcess command / timer / ignore-combat setters on a settler of the probe's own; ForceWeaponDrawnSheathed watched" },
        aiProcessStep);
}
