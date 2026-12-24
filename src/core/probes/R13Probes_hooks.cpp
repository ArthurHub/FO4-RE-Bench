// Round 13 (r13), hooks: who wrote each mod-patched hook site on this install (the hops a redirect takes, the patch
// code at its end matched against the mod's source, the plugin whose trampoline holds that code), and VRHookSites'
// group sites seen in use: watches on each call, or on the call the patched bytes lead to, while the probe lets the
// frame run, prints a console line, equips, draws, fires, picks up and drops things of its own. VR only: the sites are.

#include <Windows.h>

#include <TlHelp32.h>

#include <cstdarg>
#include <filesystem>
#include <ranges>
#include <set>

#include "core/common/CommonUtils.h"
#include "core/game/Equipping.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r13_hooks
{
#ifdef ENABLE_FALLOUT_VR
    namespace
    {
        using namespace d_common;

        // ---------------------------------------------------------------------------------------------------------
        // Reading code: jumps, modules, the plugin a trampoline belongs to

        /**
         * Whether a_size bytes at a_at are committed memory the process can read.
         */
        bool readable(const std::uintptr_t a_at, const std::size_t a_size)
        {
            MEMORY_BASIC_INFORMATION info{};
            if (!a_at || VirtualQuery(reinterpret_cast<LPCVOID>(a_at), &info, sizeof(info)) != sizeof(info)) {
                return false;
            }
            const auto end = reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize;
            constexpr DWORD NONE = PAGE_NOACCESS | PAGE_GUARD;
            return info.State == MEM_COMMIT && (info.Protect & NONE) == 0 && a_at + a_size <= end;
        }

        bool inExe(const std::uintptr_t a_at)
        {
            const auto text = REL::Module::get().segment(REL::Segment::text);
            return a_at >= text.address() && a_at < text.address() + text.size();
        }

        /**
         * The file name of the module an address is in, empty for memory no module owns.
         */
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
         * Whether an address is in this DLL, the bench's own code.
         */
        bool isBench(const std::uintptr_t a_at)
        {
            static const auto own = moduleName(reinterpret_cast<std::uintptr_t>(&isBench));
            return !own.empty() && moduleName(a_at) == own;
        }

        /**
         * Where a jump or call at a_at leads (E8 / E9 rel32, FF 25 / FF 15 [rip], mov rax, imm64; jmp or call rax), 0
         * when it isn't one.
         */
        std::uintptr_t jumpAt(const std::uintptr_t a_at)
        {
            if (!readable(a_at, 12)) {
                return 0;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
            std::int32_t displacement = 0;
            std::uintptr_t target = 0;
            if (code[0] == 0xE8 || code[0] == 0xE9) {
                std::memcpy(&displacement, code + 1, sizeof(displacement));
                return a_at + 5 + displacement;
            }
            if (code[0] == 0xFF && (code[1] == 0x25 || code[1] == 0x15)) {
                std::memcpy(&displacement, code + 2, sizeof(displacement));
                const auto slot = a_at + 6 + displacement;
                if (readable(slot, sizeof(target))) {
                    std::memcpy(&target, reinterpret_cast<const void*>(slot), sizeof(target));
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
         * Where a mod's jump leads: its hops, the module whose code it reaches (empty when it ends in memory no module
         * owns: the patch code itself, in a trampoline) and that code's address.
         */
        struct Path
        {
            std::uintptr_t end = 0;
            std::string module;
            std::string hops;
            bool throughBench = false;
        };

        /**
         * Follows the jump at a_at (in the code of the site at a_site) through up to six hops: stubs (`jmp [rip+0]`,
         * rel32, mov rax; jmp rax), and the bench's own call watches, which it passes to what they chain onto, so the
         * bench's hook doesn't hide the mod's behind it. Stops at the exe, at a module, or at code that is no jump.
         */
        Path follow(const std::uintptr_t a_site, const std::uintptr_t a_at)
        {
            Path path;
            auto target = jumpAt(a_at);
            for (int hop = 0; hop < 6 && target; ++hop) {
                path.hops += std::format(" -> {:X}", target);
                path.end = target;
                if (inExe(target)) {
                    path.module = "the exe";
                    return path;
                }
                if (isBench(target)) {
                    const auto chained = re::chainedTarget(a_site);
                    if (!chained || path.throughBench) {
                        path.module = moduleName(target);
                        return path;
                    }
                    path.throughBench = true;
                    path.hops += " (the bench's watch)";
                    target = chained;
                    continue;
                }
                if (auto name = moduleName(target); !name.empty()) {
                    path.module = std::move(name);
                    return path;
                }
                const auto next = jumpAt(target);
                if (!next) {
                    return path;
                }
                target = next;
            }
            return path;
        }

        /**
         * The smallest trampoline record in [a_begin, a_end) that holds a_code: CommonLib's F4SE::Trampoline keeps
         * `_data, _capacity, _size` in a row, and a_code lies in its used part. Read region by region, committed and
         * readable ones only; a_smallest is the capacity to beat, lowered when one is found.
         */
        bool findTrampoline(const std::uintptr_t a_begin, const std::uintptr_t a_end, const std::uintptr_t a_code, std::size_t& a_smallest)
        {
            bool found = false;
            for (auto at = a_begin; at < a_end;) {
                MEMORY_BASIC_INFORMATION info{};
                if (VirtualQuery(reinterpret_cast<LPCVOID>(at), &info, sizeof(info)) != sizeof(info)) {
                    break;
                }
                const auto regionEnd = (std::min)(a_end, reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize);
                if (info.State == MEM_COMMIT && (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0) {
                    for (auto q = (at + 7) & ~std::uintptr_t{ 7 }; q + 24 <= regionEnd; q += 8) {
                        const auto* record = reinterpret_cast<const std::uintptr_t*>(q);
                        const auto data = record[0];
                        const auto capacity = record[1];
                        const auto used = record[2];
                        if (data && used && used <= capacity && capacity < a_smallest && data <= a_code && a_code < data + used) {
                            a_smallest = capacity;
                            found = true;
                        }
                    }
                }
                at = regionEnd;
            }
            return found;
        }

        /**
         * The plugin that allocated the code at a_code from its trampoline: the module whose writable sections hold the
         * smallest CommonLib trampoline record around the code (findTrampoline). F4SE's own branch pool holds every
         * plugin's share, so F4SE itself is left out. Empty when no plugin's data has one.
         */
        std::string trampolineOwner(const std::uintptr_t a_code)
        {
            const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
            if (snapshot == INVALID_HANDLE_VALUE) {
                return {};
            }
            wchar_t windows[MAX_PATH]{};
            GetWindowsDirectoryW(windows, MAX_PATH);
            const std::wstring_view system{ windows };
            const auto exe = REL::Module::get().base();
            std::string owner;
            std::size_t smallest = std::size_t{ 1 } << 26;
            MODULEENTRY32W entry{};
            entry.dwSize = sizeof(entry);
            for (auto more = Module32FirstW(snapshot, &entry); more; more = Module32NextW(snapshot, &entry)) {
                const auto base = reinterpret_cast<std::uintptr_t>(entry.modBaseAddr);
                const std::wstring_view file{ entry.szModule };
                if (base == exe || std::wstring_view{ entry.szExePath }.starts_with(system) || file.starts_with(L"f4se")) {
                    continue;
                }
                const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
                const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
                const auto* section = IMAGE_FIRST_SECTION(nt);
                for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
                    const auto begin = base + section->VirtualAddress;
                    if ((section->Characteristics & IMAGE_SCN_MEM_WRITE) != 0 && findTrampoline(begin, begin + section->Misc.VirtualSize, a_code, smallest)) {
                        char name[MAX_PATH]{};
                        WideCharToMultiByte(CP_UTF8, 0, entry.szModule, -1, name, MAX_PATH, nullptr, nullptr);
                        owner = name;
                    }
                }
            }
            CloseHandle(snapshot);
            return owner;
        }

        /**
         * Whether the bytes at a_at are a_pattern, hex with `??` for any byte.
         */
        bool matches(const std::uintptr_t a_at, const std::string_view a_pattern)
        {
            const auto count = (a_pattern.size() + 1) / 3;
            if (!count || !readable(a_at, count)) {
                return false;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
            for (std::size_t i = 0; i < count; ++i) {
                const auto hex = a_pattern.substr(i * 3, 2);
                if (hex == "??") {
                    continue;
                }
                if (code[i] != static_cast<std::uint8_t>(std::stoi(std::string(hex), nullptr, 16))) {
                    return false;
                }
            }
            return true;
        }

        /**
         * The places the first a_size bytes of patch code lead to by an absolute or rip-relative operand: `FF 25` / `FF 15`
         * slots, `mov r64, imm64` values, rel32 calls and jumps. Only places in the exe's code (as RVAs) or in a module
         * (by name) count; a byte run that only looks like one lands nowhere and is left out.
         */
        void exitsOf(const std::uintptr_t a_code, const std::size_t a_size, std::set<std::uintptr_t>& a_exe, std::set<std::string>& a_modules)
        {
            if (!readable(a_code, a_size + 10)) {
                return;
            }
            const auto base = REL::Module::get().base();
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_code);
            const auto add = [&](const std::uintptr_t a_to) {
                if (inExe(a_to)) {
                    a_exe.insert(a_to - base);
                } else if (auto name = moduleName(a_to); !name.empty()) {
                    a_modules.insert(std::move(name));
                }
            };
            for (std::size_t i = 0; i < a_size; ++i) {
                std::int32_t displacement = 0;
                std::uintptr_t value = 0;
                if (code[i] == 0xFF && (code[i + 1] == 0x25 || code[i + 1] == 0x15)) {
                    std::memcpy(&displacement, code + i + 2, sizeof(displacement));
                    const auto slot = a_code + i + 6 + displacement;
                    if (readable(slot, sizeof(value))) {
                        std::memcpy(&value, reinterpret_cast<const void*>(slot), sizeof(value));
                        add(value);
                    }
                } else if ((code[i] == 0x48 || code[i] == 0x49) && (code[i + 1] & 0xF8) == 0xB8) {
                    std::memcpy(&value, code + i + 2, sizeof(value));
                    add(value);
                } else if (code[i] == 0xE8 || code[i] == 0xE9) {
                    std::memcpy(&displacement, code + i + 1, sizeof(displacement));
                    add(a_code + i + 5 + displacement);
                }
            }
        }

        // ---------------------------------------------------------------------------------------------------------
        // R13/hooks-owners: each mod-patched site's writer, named

        /**
         * A site and the write the mod the CL doc names (or the one installed) makes there, from the mod's source. With
         * code, the jump at site + jumpAt ends in the mod's patch code, which starts with code and continues at or calls
         * the exe RVAs in exits (and calls into the module calls); without, the jump reaches the mod's own module file.
         * nops: the mod NOPs the call (5 bytes) instead.
         */
        struct KnownWrite
        {
            const char* site;
            std::uintptr_t address;
            bool gameOwn;
            std::size_t jumpAt = 0;
            const char* mod = "";
            const char* file = "";
            const char* code = "";
            std::vector<std::uintptr_t> exits{};
            const char* calls = "";
            bool nops = false;
        };

        std::vector<KnownWrite> knownWrites()
        {
            using namespace RE;
            return {
                // the five redirects into trampolines R3 and R6 couldn't name
                { "EffectShaderSetup",
                    HookSites::EffectShaderSetup.address(),
                    HookSites::EffectShaderSetup.Verify(),
                    0,
                    "FRIK",
                    "FRIK.dll",
                    "4C 8B 7E 78 4D 85 FF",
                    { 0x2813560, 0x28D323F, 0x28D4EC8 } },
                // Buffout 4's WorkBench Swap fix; FRIK writes the same patch only while the bytes are still the game's
                { "LockForReadSpin",
                    HookSites::LockForReadSpin.address(),
                    HookSites::LockForReadSpin.Verify(),
                    0,
                    "Buffout 4",
                    "Buffout4.dll",
                    "81 67 04 FF FF FF 0F",
                    { 0x1B932FD } },
                { "GeometryRecordStore",
                    HookSites::GeometryRecordStore.address(),
                    HookSites::GeometryRecordStore.Verify(),
                    0,
                    "Buffout 4",
                    "Buffout4.dll",
                    "48 89 5C 24 60 48 85 DB",
                    { 0x1D97D89, 0x1D98959 } },
                { "AddFileLoop",
                    HookSites::AddFileLoop.address(),
                    HookSites::AddFileLoop.Verify(),
                    0x22,
                    "Daytripper 4",
                    "Daytripper4.dll",
                    "48 89 F1 4C 89 EA 48 B8",
                    { 0x123E84 },
                    "Daytripper4.dll" },
                // VRHookSites' patch FRIK writes with write_branch<6> (S31 reads its FF)
                { "AppendNavmeshLoopEnd",
                    VRHookSites::AppendNavmeshLoopEnd.address(),
                    VRHookSites::AppendNavmeshLoopEnd.Verify(),
                    0,
                    "FRIK",
                    "FRIK.dll",
                    "81 E7 FF FF 00 00 41 BC FF FF 00 00",
                    { 0x256766A } },
                // redirects into a module: the hook-site rule's own evidence, read again through the bench's watches
                { "Inventory3DComposite", VRHookSites::Inventory3DComposite.address(), VRHookSites::Inventory3DComposite.Verify(), 0, "Inventory 3D Fix", "Inventory3DFix.dll" },
                { "MainRunMessageLoop", HookSites::MainRunMessageLoop.address(), HookSites::MainRunMessageLoop.Verify(), 0, "Virtual Holsters", "VirtualHolsters.dll" },
                { "Inventory3DRendererRender",
                    HookSites::Inventory3DRendererRender.address(),
                    HookSites::Inventory3DRendererRender.Verify(),
                    0,
                    "Inventory 3D Fix",
                    "Inventory3DFix.dll" },
                { "Inventory3DAccumulateScene",
                    HookSites::Inventory3DAccumulateScene.address(),
                    HookSites::Inventory3DAccumulateScene.Verify(),
                    0,
                    "Inventory 3D Fix",
                    "Inventory3DFix.dll" },
                { "RenderSceneForwardPass", HookSites::RenderSceneForwardPass.address(), HookSites::RenderSceneForwardPass.Verify(), 0, "Inventory 3D Fix", "Inventory3DFix.dll" },
                { "OnIdleVRUpdate", HookSites::OnIdleVRUpdate.address(), HookSites::OnIdleVRUpdate.Verify(), 0, "Comfort Swim", "F4VRComfortSwim.dll" },
                { "WorkshopUpdateRedState",
                    HookSites::WorkshopUpdateRedState.address(),
                    HookSites::WorkshopUpdateRedState.Verify(),
                    0,
                    "Place in Red",
                    "placeinred_vr.dll",
                    "",
                    {},
                    "",
                    true },
                { "WorkshopNewReferenceOverrideColor",
                    HookSites::WorkshopNewReferenceOverrideColor.address(),
                    HookSites::WorkshopNewReferenceOverrideColor.Verify(),
                    0,
                    "Place in Red",
                    "placeinred_vr.dll",
                    "",
                    {},
                    "",
                    true },
            };
        }

        /**
         * One site's reading: the game's own, the known mod's write (with its path and owner), or something else.
         */
        std::optional<std::string> readOwner(Context& ctx, const KnownWrite& a_write)
        {
            if (!a_write.address) {
                return std::string("no address on VR");
            }
            if (a_write.gameOwn) {
                ctx.note(a_write.site, "the game's own: " + std::string(a_write.mod) + " didn't write it in this session");
                return std::nullopt;
            }
            const bool loaded = GetModuleHandleA(a_write.file) != nullptr;
            if (a_write.nops) {
                const bool isNops = matches(a_write.address, "90 90 90 90 90");
                ctx.note(a_write.site, std::format("{}, {} {}", isNops ? "five NOPs" : "other bytes", a_write.file, loaded ? "loaded" : "not loaded"));
                return isNops && loaded ? std::nullopt : std::optional<std::string>("not the NOPs of a loaded " + std::string(a_write.mod));
            }
            const auto path = follow(a_write.address, a_write.address + a_write.jumpAt);
            if (!path.end) {
                return std::format("no jump at +{:X}", a_write.jumpAt);
            }
            std::string owner = path.module;
            std::string how = "jumps" + path.hops;
            if (owner.empty()) {
                owner = trampolineOwner(path.end);
                how += owner.empty() ? ", trampoline of no module's" : ", in " + owner + "'s trampoline";
            }
            if (!*a_write.code) {
                ctx.note(a_write.site, std::format("{}: {}", how, owner.empty() ? "unnamed" : owner));
                return _stricmp(owner.c_str(), a_write.file) == 0
                           ? std::nullopt
                           : std::optional<std::string>("leads into " + (owner.empty() ? "unnamed memory" : owner) + ", not " + a_write.file);
            }
            std::set<std::uintptr_t> exe;
            std::set<std::string> modules;
            exitsOf(path.end, 0x60, exe, modules);
            std::string seen;
            for (const auto rva : exe) {
                seen += std::format(" {:X}", rva);
            }
            for (const auto& name : modules) {
                seen += " " + name;
            }
            const bool isCode = matches(path.end, a_write.code);
            if (!isCode && readable(path.end, 16)) {
                // the bytes there, for a mod build whose code differs from the source the table has
                std::string bytes;
                for (std::size_t i = 0; i < 16; ++i) {
                    bytes += std::format("{:02X} ", reinterpret_cast<const std::uint8_t*>(path.end)[i]);
                }
                ctx.note(std::string(a_write.site) + " bytes", bytes);
            }
            const bool hasExits = std::ranges::all_of(a_write.exits, [&](const std::uintptr_t a_rva) {
                return exe.contains(a_rva);
            });
            const bool hasCall = !*a_write.calls || std::ranges::any_of(modules, [&](const std::string& a_name) {
                return _stricmp(a_name.c_str(), a_write.calls) == 0;
            });
            ctx.note(a_write.site, std::format("{}; code {}{}; exits{}", how, isCode ? "is " : "isn't ", a_write.mod, seen.empty() ? " none" : seen));
            if (!isCode || !hasExits || !hasCall) {
                return std::string("not ") + a_write.mod + "'s patch code (start, exits or its call)";
            }
            if (!owner.empty() && _stricmp(owner.c_str(), a_write.file) != 0) {
                return std::format("{}'s code, but in {}'s trampoline", a_write.mod, owner);
            }
            return std::nullopt;
        }

        Step ownersStep(Context& ctx)
        {
            std::string wrong;
            for (const auto& write : knownWrites()) {
                if (const auto why = readOwner(ctx, write)) {
                    wrong += std::format("{}: {}; ", write.site, *why);
                }
            }
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }

        // ---------------------------------------------------------------------------------------------------------
        // Watches on VRHookSites' calls

        /**
         * A watch on one VRHookSites call: the site's name is the binding, so each site has its own slot.
         */
        re::WatchSpec siteSpec(const char* a_name, const RE::VRHookSites::CallSite& a_site)
        {
            return { .binding = a_name, .function = a_site.callee(), .site = a_site.address() };
        }

        /**
         * A watch on a call the probe finds itself (an E8 at a VR address), named after the site whose code it reaches.
         */
        re::WatchSpec callSpec(const char* a_name, const std::uintptr_t a_siteRva, const std::uintptr_t a_calleeRva)
        {
            const auto base = REL::Module::get().base();
            return { .binding = a_name, .function = base + a_calleeRva, .site = base + a_siteRva };
        }

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        /**
         * Every recorded call ran on a_thread; the reason otherwise.
         */
        std::optional<std::string> onThread(const re::WatchCall& a_call, const std::uint32_t a_thread)
        {
            return a_call.thread == a_thread ? std::nullopt : std::optional<std::string>(std::format("called on thread {}, not the main thread {}", a_call.thread, a_thread));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R13/hooks-main-loop: the five unmarked main-loop calls, once a frame, on the main thread, with their objects

        struct MainLoopState
        {
            std::uint32_t thread = 0;
        };

        Step mainLoopStep(Context& ctx)
        {
            using namespace RE::VRHookSites;
            const std::vector<re::WatchSpec> specs{ siteSpec("VRHookSites::MainUpdateSwap", MainUpdateSwap),
                siteSpec("VRHookSites::MainUpdateMultiBoundCulling", MainUpdateMultiBoundCulling),
                siteSpec("VRHookSites::MainUpdateBoneTreeUpdate", MainUpdateBoneTreeUpdate),
                siteSpec("VRHookSites::MainUpdateEnd", MainUpdateEnd),
                siteSpec("VRHookSites::DrawWorldAndUIDraw", DrawWorldAndUIDraw) };
            const auto watches = installAll(ctx, specs);
            auto& state = ctx.state<MainLoopState>();
            if (ctx.step() == 0) {
                state.thread = GetCurrentThreadId();
                for (auto* watch : watches) {
                    watch->clear();
                }
                return Step::next();
            }
            constexpr std::uint32_t FRAMES = 60;
            if (ctx.frame() < FRAMES) {
                return Step::next();
            }
            const auto* source = static_cast<RE::BSTEventSource<RE::PlayerUpdateEvent>*>(RE::PlayerUpdateEvent::GetEventSource());
            const auto isMain = [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                return firstOf({ onThread(a_call, state.thread), argClass(0, "Main")(a_call) });
            };
            std::vector<std::optional<std::string>> checks{
                judge(ctx, specs[0], *watches[0], isMain),
                judge(ctx, specs[1], *watches[1], isMain),
                judge(ctx,
                    specs[2],
                    *watches[2],
                    [&](const re::WatchCall& a_call) {
                        return firstOf({ onThread(a_call, state.thread), argIs(0, &player(), "the player")(a_call) });
                    }),
                judge(ctx,
                    specs[3],
                    *watches[3],
                    [&](const re::WatchCall& a_call) {
                        return firstOf({ onThread(a_call, state.thread), argIs(0, source, "PlayerUpdateEvent's source")(a_call) });
                    }),
                judge(ctx, specs[4], *watches[4], isMain),
            };
            // about once a frame: Swap waits while the fader menu is open, the others don't
            for (std::size_t i = 1; i < watches.size(); ++i) {
                if (watches[i]->calls() + 5 < FRAMES - 1) {
                    checks.push_back(std::format("{}: {} calls in {} frames, fewer than one a frame", specs[i].binding, watches[i]->calls(), FRAMES - 1));
                }
            }
            const auto why = firstOf(checks);
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---------------------------------------------------------------------------------------------------------
        // R13/hooks-console: ConsoleLog::Print hands its formatted line to AddString at ConsolePrintAddString

        void printLine(RE::ConsoleLog& a_log, const char* a_format, ...)
        {
            std::va_list args;
            va_start(args, a_format);
            a_log.Print(a_format, args);
            va_end(args);
        }

        Step consoleStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ siteSpec("VRHookSites::ConsolePrintAddString", RE::VRHookSites::ConsolePrintAddString) };
            const auto watches = installAll(ctx, specs);
            auto* log = RE::ConsoleLog::GetSingleton();
            if (!log) {
                return Step::fail("no console log");
            }
            keepStringArg(*watches[0], 1);
            const auto token = static_cast<std::uint32_t>(GetTickCount64() & 0xFFFFFF);
            const auto line = std::format("RE Bench r13 hooks {}\n", token);
            watches[0]->clear();
            // AddString drops a line past 0xFFFE bytes, and only the Console menu empties the buffer: before the menu
            // is first made the buffer fills up and the line can't be there
            const std::size_t before = log->buffer.c_str() ? std::string_view(log->buffer.c_str()).size() : 0;
            const bool full = before + line.size() > 0xFFFE;
            printLine(*log, "RE Bench r13 hooks %u", token);
            const std::string_view buffer = log->buffer.c_str() ? log->buffer.c_str() : "";
            ctx.note("in the log's buffer", buffer.contains(line) ? "yes" : full ? std::format("no: the buffer held {} bytes, full", before) : "no");
            bool seen = false;
            const auto bare = line.substr(0, line.size() - 1);
            const auto why = judge(ctx, specs[0], *watches[0], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                // Print may hand AddString the line with its newline or without
                if (const auto kept = keptText(a_call); kept == line || kept == bare) {
                    seen = true;
                }
                return argIs(0, log, "the console log")(a_call);
            });
            if (why) {
                return Step::fail(*why);
            }
            if (!seen) {
                return Step::fail("no call at the site carried the printed line");
            }
            return buffer.contains(line) || full ? Step::pass() : Step::fail("the line went through the site but isn't in the log's buffer");
        }

        // ---------------------------------------------------------------------------------------------------------
        // R13/hooks-weapon-alpha: PlayerWeaponAlpha's compare, seen by poking the player's cached alpha

        // the player update's calls around the patch: of the alpha function, and of the two commits that follow a change
        constexpr std::uintptr_t ALPHA_CALL = 0xEF1AC3; // -> 0xEF7B00, rcx the player
        constexpr std::uintptr_t ALPHA_COMMIT_3D = 0xEF7EE4; // -> 0xF4B270 (weapon 3D, &alpha)
        constexpr std::uintptr_t ALPHA_COMMIT = 0xEF7F15; // -> 0xF022B0 (no weapon 3D)
        constexpr std::uintptr_t CACHED_ALPHA = 0x910; // PlayerCharacter's, the [rdi+910h] of the patch's ucomiss

        struct AlphaState
        {
            std::uint32_t before = 0;
            std::uint32_t pokedAt = 0;
        };

        float& cachedAlpha()
        {
            return *reinterpret_cast<float*>(reinterpret_cast<std::uintptr_t>(&player()) + CACHED_ALPHA);
        }

        Step weaponAlphaStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ callSpec("PlayerWeaponAlpha: the alpha update", ALPHA_CALL, 0xEF7B00),
                callSpec("PlayerWeaponAlpha: commit to the weapon's 3D", ALPHA_COMMIT_3D, 0xF4B270),
                callSpec("PlayerWeaponAlpha: commit", ALPHA_COMMIT, 0xF022B0) };
            const auto watches = installAll(ctx, specs);
            auto& state = ctx.state<AlphaState>();
            // the 3D commit's alpha (rdx points at it), read while the call runs
            keepText(*watches[1], [](const re::WatchCall& a_call) {
                return std::format("{}", *reinterpret_cast<const float*>(a_call.args[1]));
            });
            const auto commits = [&] {
                return watches[1]->calls() + watches[2]->calls();
            };
            constexpr std::uint32_t QUIET = 30;
            constexpr float POKED = -1.0f; // below every alpha the update computes (it clamps to [min, 1])
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    watch->clear();
                }
                return Step::next();
            }
            if (ctx.frame() < QUIET) {
                return Step::next();
            }
            if (state.pokedAt == 0) {
                state.before = commits();
                ctx.note("commits while the alpha stays", std::format("{} in {} frames", state.before, QUIET));
                ctx.note("cached alpha", std::format("{}", cachedAlpha()));
                cachedAlpha() = POKED;
                state.pokedAt = ctx.frame();
                return Step::next();
            }
            if (ctx.frame() < state.pokedAt + 5) {
                return Step::next();
            }
            const auto after = commits() - state.before;
            const auto now = cachedAlpha();
            ctx.note("after the poke", std::format("{} commits, cached alpha {}", after, now));
            if (const auto why = judge(ctx, specs[0], *watches[0], argIs(0, &player(), "the player"))) {
                return Step::fail(*why);
            }
            if (common::fEqual(now, POKED)) {
                return Step::fail("the update never stored its alpha over the poked one: the compare at the patch site doesn't read the player's +910");
            }
            if (after == 0) {
                return Step::fail("the cached alpha changed but neither commit call ran");
            }
            for (const auto& call : watches[1]->recent()) {
                if (call.frame >= state.pokedAt && keptText(call) != "(not kept)" && keptText(call) != std::format("{}", now)) {
                    return Step::fail(std::format("the 3D commit got alpha {}, the player keeps {}", keptText(call), now));
                }
            }
            return Step::pass(std::format("a poked alpha made the update commit ({} calls) and store {} back", after, now));
        }

        // ---------------------------------------------------------------------------------------------------------
        // A gun of the probe's own in the player's hands (equip, draw, fire, sheathe, toggle, unequip)

        constexpr auto NONE = static_cast<std::uint32_t>(-1);

        /**
         * Copies of an object the probe added to the player, who had none; its end removes them all.
         */
        class Given
        {
        public:
            explicit Given(RE::TESBoundObject& a_object, const std::uint32_t a_count)
                : _object(a_object)
            {
                game::addToInventory(player(), a_object, a_count);
            }

            Given(const Given&) = delete;
            Given& operator=(const Given&) = delete;

            ~Given()
            {
                const auto stacks = game::getInventoryStacks(player(), _object);
                for (const auto& stack : std::views::reverse(stacks)) {
                    game::removeStack(player(), stack);
                }
            }

        private:
            RE::TESBoundObject& _object;
        };

        /**
         * A vanilla gun the player has none of, null when the player has both.
         */
        RE::TESObjectWEAP* freshGun()
        {
            for (const RE::TESFormID id : { 0x4822u, 0x24F55u }) {
                auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                if (weapon && weapon->weaponData.ammo && player().GetInventoryObjectCount(weapon) == 0) {
                    return weapon;
                }
            }
            return nullptr;
        }

        /**
         * The inventory handle the game keeps for an item of the player (an equipped one has one).
         */
        std::optional<std::uint32_t> handleOf(const RE::BGSInventoryItem& a_item)
        {
            const auto* inventory = RE::BGSInventoryInterface::GetSingleton();
            for (const auto& agent : inventory->agentArray) {
                if (agent.refCount != 0 && agent.itemOwner.get().get() == &player() && inventory->RequestInventoryItem(agent.handleID) == &a_item) {
                    return agent.handleID;
                }
            }
            return std::nullopt;
        }

        RE::BGSInventoryItem* itemOf(const RE::TESBoundObject& a_object)
        {
            for (auto& item : player().inventoryList->data) {
                if (item.object == &a_object) {
                    return &item;
                }
            }
            return nullptr;
        }

        /**
         * The equip group's watches: the five sound calls, the equipping calls, and the call the EquipItemGetSlot
         * bytes' result reaches (BGSEquipSlot::ForEachBaseSlot at 0xE72E8B, rcx the slot their virtual call gave).
         */
        std::vector<re::WatchSpec> equipSpecs()
        {
            using namespace RE::VRHookSites;
            return {
                siteSpec("VRHookSites::EquipSound1", EquipSound1),
                siteSpec("VRHookSites::EquipSound2", EquipSound2),
                siteSpec("VRHookSites::UnequipSound1", UnequipSound1),
                siteSpec("VRHookSites::UnequipSound2", UnequipSound2),
                siteSpec("VRHookSites::FastEquipSound", FastEquipSound),
                siteSpec("VRHookSites::ToggleEquipItemGetSlot", ToggleEquipItemGetSlot),
                siteSpec("VRHookSites::ToggleEquipItemQueues", ToggleEquipItemQueues),
                siteSpec("VRHookSites::EquipItemRestoreOneHand", EquipItemRestoreOneHand),
                siteSpec("VRHookSites::UnequipItemRestoreOneHand", UnequipItemRestoreOneHand),
                siteSpec("VRHookSites::UnequipStackGetSlot", UnequipStackGetSlot),
                siteSpec("VRHookSites::EquippedModelFindExtra", EquippedModelFindExtra),
                siteSpec("VRHookSites::WeaponFireRecoil", WeaponFireRecoil),
                callSpec("VRHookSites::EquipItemGetSlot: its slot", 0xE72E8B, 0xE73C00),
            };
        }

        enum EquipWatch : std::size_t
        {
            kEquipSound1,
            kEquipSound2,
            kUnequipSound1,
            kUnequipSound2,
            kFastEquipSound,
            kToggleGetSlot,
            kToggleQueues,
            kEquipRestore,
            kUnequipRestore,
            kUnequipStackGetSlot,
            kModelFindExtra,
            kFireRecoil,
            kEquipGetSlot,
        };

        struct EquipState
        {
            std::shared_ptr<Given> gun;
            std::shared_ptr<Given> ammo;
            RE::TESObjectWEAP* weapon = nullptr;
            int phase = 0;
            std::uint32_t since = 0;
            std::uint32_t thread = 0;
            // what the player held before the probe, given back at the end
            RE::BGSObjectInstance before{ nullptr, nullptr };
        };

        /**
         * What a sound call carried, read while it runs: "" when it is the player's, with the gun's sound a_member of
         * its instance or record, at the player's position and following the player's 3D; else why not, or "other"
         * for another actor's.
         */
        void keepSoundCheck(re::Watch& a_watch, RE::TESObjectWEAP* a_gun, RE::BGSSoundDescriptorForm* RE::TESObjectWEAP::InstanceData::* a_member)
        {
            keepText(a_watch, [a_gun, a_member](const re::WatchCall& a_call) -> std::string {
                auto& me = player();
                if (a_call.args[2] != reinterpret_cast<std::uint64_t>(&me.data.location)) {
                    return "other";
                }
                const auto held = game::getHeldWeapon(me);
                const auto* instance = held && held->weapon == a_gun ? static_cast<const RE::TESObjectWEAP::InstanceData*>(held->instance.get()) : nullptr;
                const auto descriptor = a_call.args[0];
                const bool isGuns =
                    descriptor == reinterpret_cast<std::uint64_t>(a_gun->weaponData.*a_member) || (instance && descriptor == reinterpret_cast<std::uint64_t>(instance->*a_member));
                if (!isGuns) {
                    return std::format("the descriptor {:#x} ({}) isn't the gun's", descriptor, className(reinterpret_cast<const void*>(descriptor)));
                }
                return a_call.args[3] == reinterpret_cast<std::uint64_t>(me.Get3D()) ? "" : "it doesn't follow the player's 3D";
            });
        }

        /**
         * Judges a watch by what its after-check kept: each kept verdict must be "" or "other", and one must be "" (the
         * player's). A watch with no calls is noted and not judged.
         */
        std::optional<std::string> judgeKept(Context& ctx, const re::WatchSpec& a_spec, const re::Watch& a_watch)
        {
            if (a_watch.written() && a_watch.calls() == 0) {
                ctx.note(std::string(a_spec.binding), "0 calls");
                return std::nullopt;
            }
            bool mine = false;
            const auto why = judge(ctx, a_spec, a_watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto kept = keptText(a_call);
                mine = mine || kept.empty();
                return kept.empty() || kept == "other" || kept == "(not kept)" ? std::nullopt : std::optional<std::string>(kept);
            });
            if (why) {
                return why;
            }
            return mine ? std::nullopt : std::optional<std::string>(std::string(a_spec.binding) + ": no call of the player's");
        }

        void keepEquipChecks(const std::vector<re::Watch*>& a_watches, RE::TESObjectWEAP* a_gun)
        {
            using Data = RE::TESObjectWEAP::InstanceData;
            keepSoundCheck(*a_watches[kEquipSound1], a_gun, &Data::equipSound);
            keepSoundCheck(*a_watches[kEquipSound2], a_gun, &Data::equipSound);
            keepSoundCheck(*a_watches[kUnequipSound1], a_gun, &Data::unEquipSound);
            keepSoundCheck(*a_watches[kUnequipSound2], a_gun, &Data::unEquipSound);
            keepSoundCheck(*a_watches[kFastEquipSound], a_gun, &Data::fastEquipSound);
            // GetEquipSlotForForm(form, instance data): the gun, and a slot back
            keepText(*a_watches[kToggleGetSlot], [a_gun](const re::WatchCall& a_call) -> std::string {
                if (a_call.args[0] != reinterpret_cast<std::uint64_t>(a_gun)) {
                    return "other";
                }
                const auto slot = className(reinterpret_cast<const void*>(a_call.result));
                return slot == "BGSEquipSlot" ? "" : "it gave a " + slot;
            });
            // ShouldQueueEquipObject(actor, form)
            keepText(*a_watches[kToggleQueues], [a_gun](const re::WatchCall& a_call) -> std::string {
                if (a_call.args[1] != reinterpret_cast<std::uint64_t>(a_gun)) {
                    return "other";
                }
                return a_call.args[0] == reinterpret_cast<std::uint64_t>(&player()) ? "" : "the actor isn't the player";
            });
            // RestoreLastOneHandItem(manager, actor, instance, slot): rcx is the manager's this, rdx the actor
            for (const auto index : { kEquipRestore, kUnequipRestore }) {
                keepText(*a_watches[index], [](const re::WatchCall& a_call) -> std::string {
                    if (a_call.args[1] != reinterpret_cast<std::uint64_t>(&player())) {
                        return "other";
                    }
                    const auto slot = a_call.args[3] ? className(reinterpret_cast<const void*>(a_call.args[3])) : std::string("BGSEquipSlot");
                    return a_call.args[0] == reinterpret_cast<std::uint64_t>(RE::ActorEquipManager::GetSingleton()) && slot == "BGSEquipSlot" ? "" : "not the manager, or no slot";
                });
            }
            // GetEquipSlot(instance, bit): the instance is the gun's, the slot its own
            keepText(*a_watches[kUnequipStackGetSlot], [a_gun](const re::WatchCall& a_call) -> std::string {
                const auto* instance = reinterpret_cast<const RE::BGSObjectInstance*>(a_call.args[0]);
                if (!instance || instance->object != a_gun) {
                    return "other";
                }
                const auto slot = className(reinterpret_cast<const void*>(a_call.result));
                return a_call.result == 0 || slot == "BGSEquipSlot" ? "" : "it gave a " + slot;
            });
            // ForEachStack<FindEquippedExtraDataFunctor>(item, functor): the gun's inventory item
            keepText(*a_watches[kModelFindExtra], [a_gun](const re::WatchCall& a_call) -> std::string {
                const auto* item = reinterpret_cast<const RE::BGSInventoryItem*>(a_call.args[0]);
                return item && item->object == a_gun ? "" : "other";
            });
            // the player's recoil: rcx the player
            keepText(*a_watches[kFireRecoil], [](const re::WatchCall& a_call) -> std::string {
                return a_call.args[0] == reinterpret_cast<std::uint64_t>(&player()) ? "" : "not the player";
            });
            // ForEachBaseSlot(slot, ...) after EquipItemGetSlot's virtual call: the slot GetEquipSlotForForm gives the gun
            // the hook stays for the session and sees every actor's equip on any thread: the record's slot needs no lock;
            // the held instance's (the player's equipped-items lock) is read on the game thread only
            keepText(*a_watches[kEquipGetSlot], [a_gun, gameThread = GetCurrentThreadId()](const re::WatchCall& a_call) -> std::string {
                const auto slot = reinterpret_cast<const RE::BGSEquipSlot*>(a_call.args[0]);
                if (slot == RE::BGSEquipType::GetEquipSlotForForm(a_gun, nullptr)) {
                    return "";
                }
                if (a_call.thread != gameThread) {
                    return "other";
                }
                const auto held = game::getHeldWeapon(player());
                const auto* instance = held && held->weapon == a_gun ? held->instance.get() : nullptr;
                if (slot == RE::BGSEquipType::GetEquipSlotForForm(a_gun, instance)) {
                    return "";
                }
                return className(slot) == "BGSEquipSlot" ? "other" : "not a slot: " + className(slot);
            });
        }

        /**
         * Takes the gun away, and answers with the outcome.
         */
        Step finishEquip(EquipState& a_state, Step a_outcome)
        {
            if (a_state.weapon) {
                const auto held = game::getHeldWeapon(player());
                if (held && held->weapon == a_state.weapon) {
                    const RE::BGSObjectInstance instance{ a_state.weapon, nullptr };
                    RE::ActorEquipManager::GetSingleton()->UnequipObject(&player(), &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
                }
            }
            a_state.gun = nullptr;
            a_state.ammo = nullptr;
            a_state.weapon = nullptr;
            // the player's own weapon back: a later probe that equips needs the hand as the run started
            if (a_state.before.object && player().GetInventoryObjectCount(static_cast<RE::TESBoundObject*>(a_state.before.object)) > 0) {
                RE::ActorEquipManager::GetSingleton()->EquipObject(&player(), a_state.before, 0, 1, nullptr, false, false, false, true, false);
            }
            a_state.before = { nullptr, nullptr };
            return a_outcome;
        }

        bool inHand(const EquipState& a_state)
        {
            const auto held = game::getHeldWeapon(player());
            return held && held->weapon == a_state.weapon && held->equipped;
        }

        /**
         * Equip with sounds, wait for the hand, draw, fire, sheathe, unequip with the Pip-Boy's toggle, equip and
         * unequip again; then every equip-group watch the actions reached is judged.
         */
        Step equipStep(Context& ctx)
        {
            const auto specs = equipSpecs();
            const auto watches = installAll(ctx, specs);
            auto& state = ctx.state<EquipState>();
            auto* manager = RE::ActorEquipManager::GetSingleton();
            const auto wait = [&](const bool a_done, const char* a_what, const std::uint32_t a_frames) -> std::optional<Step> {
                if (a_done) {
                    state.since = ctx.frame();
                    ++state.phase;
                    return std::nullopt;
                }
                if (ctx.frame() > state.since + a_frames) {
                    return finishEquip(state, Step::fail(a_what));
                }
                return Step::next();
            };
            const auto later = [&](const std::uint32_t a_frames) {
                return ctx.frame() >= state.since + a_frames;
            };
            switch (state.phase) {
            case 0:
                state.weapon = freshGun();
                if (!state.weapon) {
                    return Step::fail("no vanilla gun the player has none of");
                }
                if (player().GetInventoryObjectCount(state.weapon->weaponData.ammo) == 0) {
                    state.ammo = std::make_shared<Given>(*state.weapon->weaponData.ammo, 10);
                }
                state.gun = std::make_shared<Given>(*state.weapon, 1);
                state.before = player().GetCurrentWeapon(RE::BGSEquipIndex{ 0 });
                ctx.note("gun", std::format("{:08X}", state.weapon->GetFormID()));
                for (auto* watch : watches) {
                    watch->clear();
                }
                keepEquipChecks(watches, state.weapon);
                state.thread = GetCurrentThreadId();
                manager->EquipObject(&player(), RE::BGSObjectInstance(state.weapon, nullptr), 0, 1, nullptr, false, false, true, true, false);
                state.since = ctx.frame();
                state.phase = 1;
                return Step::next();
            case 1:
                if (auto step = wait(inHand(state), "the gun never got into the player's hand", 400)) {
                    return *step;
                }
                player().DrawWeaponMagicHands(true);
                return Step::next();
            case 2:
                if (!later(60)) {
                    return Step::next();
                }
                if (const auto held = game::getHeldWeapon(player()); held && held->weapon == state.weapon) {
                    RE::TESObjectWEAP::Fire({ held->weapon, held->instance.get() }, &player(), held->equipIndex, state.weapon->weaponData.ammo, nullptr);
                }
                state.since = ctx.frame();
                ++state.phase;
                return Step::next();
            case 3:
                if (!later(30)) {
                    return Step::next();
                }
                player().DrawWeaponMagicHands(false);
                state.since = ctx.frame();
                ++state.phase;
                return Step::next();
            case 4: {
                if (!later(60)) {
                    return Step::next();
                }
                auto* item = itemOf(*state.weapon);
                const auto handle = item ? handleOf(*item) : std::nullopt;
                if (!handle || !manager->ToggleEquipItem(&player(), *handle, item->GetEquippedStackID(), nullptr, true, false)) {
                    ctx.note("toggle", "no handle, or the toggle is refused");
                }
                state.since = ctx.frame();
                ++state.phase;
                return Step::next();
            }
            case 5:
                if (auto step = wait(!inHand(state), "the toggle never took the gun off", 300)) {
                    return *step;
                }
                manager->EquipObject(&player(), RE::BGSObjectInstance(state.weapon, nullptr), 0, 1, nullptr, false, false, true, true, false);
                return Step::next();
            case 6: {
                if (auto step = wait(inHand(state), "the second equip never got the gun into the hand", 300)) {
                    return *step;
                }
                const RE::BGSObjectInstance instance{ state.weapon, nullptr };
                manager->UnequipObject(&player(), &instance, 1, nullptr, NONE, false, true, true, true, nullptr);
                return Step::next();
            }
            case 7:
                if (auto step = wait(!inHand(state), "the unequip never took the gun off", 300)) {
                    return *step;
                }
                return Step::next();
            default:
                break;
            }
            if (!later(30)) {
                return Step::next();
            }
            std::vector<std::optional<std::string>> checks;
            for (std::size_t i = 0; i < specs.size(); ++i) {
                checks.push_back(judgeKept(ctx, specs[i], *watches[i]));
            }
            const auto why = firstOf(checks);
            return finishEquip(state, why ? Step::fail(*why) : Step::pass());
        }

        // ---------------------------------------------------------------------------------------------------------
        // R13/hooks-item-sound: PlayerItemSound as the player picks up and drops a bobby pin of the probe's own

        constexpr RE::TESFormID BOBBY_PIN = 0xA;

        struct ItemSoundState
        {
            RE::ObjectRefHandle placed;
            RE::ObjectRefHandle dropped;
            std::uint32_t since = 0;
            int phase = 0;
        };

        /**
         * Deletes the probe's references, and answers with the outcome.
         */
        Step finishItemSound(Context& ctx, ItemSoundState& a_state, Step a_outcome)
        {
            for (auto* handle : { &a_state.placed, &a_state.dropped }) {
                // the picked-up pin is already deleted by the pickup
                if (const auto reference = *handle ? handle->get() : RE::NiPointer<RE::TESObjectREFR>(); reference && !reference->IsDeleted()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        game::deleteReference(*reference);
                    });
                }
                *handle = {};
            }
            return a_outcome;
        }

        Step itemSoundStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ siteSpec("VRHookSites::PlayerItemSound", RE::VRHookSites::PlayerItemSound) };
            const auto watches = installAll(ctx, specs);
            auto& state = ctx.state<ItemSoundState>();
            auto& me = player();
            auto* pin = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
            if (!pin) {
                return Step::fail("no bobby pin");
            }
            switch (state.phase) {
            case 0: {
                watches[0]->clear();
                // GetItemSound(actor, item, pickup, use): the player, the pin; "1" for a pickup, "0" for a drop
                keepText(*watches[0], [pin](const re::WatchCall& a_call) -> std::string {
                    if (a_call.args[0] != reinterpret_cast<std::uint64_t>(&player()) || a_call.args[1] != reinterpret_cast<std::uint64_t>(pin)) {
                        return "other";
                    }
                    return (a_call.args[2] & 0xFF) ? "1" : "0";
                });
                auto ahead = me.data.location;
                ahead.z += 40.0f;
                state.placed = game::placeInWorld(*pin, ahead, 0.0f);
                const auto reference = state.placed ? state.placed.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the pin wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                state.since = ctx.frame();
                state.phase = 1;
                return Step::next();
            }
            case 1: {
                const auto reference = state.placed.get();
                if (!reference || !reference->Get3D()) {
                    return ctx.frame() < state.since + 120 ? Step::next() : finishItemSound(ctx, state, Step::fail("the pin's 3D never loaded"));
                }
                reference->ActivateRef(&me, nullptr, 1, false, false, false);
                state.since = ctx.frame();
                state.phase = 2;
                return Step::next();
            }
            case 2:
                if (ctx.frame() < state.since + 10) {
                    return Step::next();
                }
                state.dropped = me.DropObject(RE::BGSObjectInstance(pin, nullptr), nullptr, 1, nullptr, nullptr);
                if (const auto dropped = state.dropped ? state.dropped.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.ownRef(dropped->GetFormID());
                }
                state.since = ctx.frame();
                state.phase = 3;
                return Step::next();
            default:
                break;
            }
            if (ctx.frame() < state.since + 10) {
                return Step::next();
            }
            bool pickedUp = false;
            bool putDown = false;
            const auto why = judge(ctx, specs[0], *watches[0], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto kept = keptText(a_call);
                pickedUp = pickedUp || kept == "1";
                putDown = putDown || kept == "0";
                return std::nullopt;
            });
            ctx.note("seen", std::format("pickup {}, drop {}", pickedUp, putDown));
            if (why) {
                return finishItemSound(ctx, state, Step::fail(*why));
            }
            return finishItemSound(ctx, state, pickedUp && putDown ? Step::pass() : Step::fail("the site wasn't called for the pin's pickup and its drop"));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R13/hooks-equip-spell: the spell equip and unequip's RestoreLastOneHandItem, with a gun in hand

        struct SpellState
        {
            std::shared_ptr<Given> gun;
            RE::TESObjectWEAP* weapon = nullptr;
            RE::SpellItem* spell = nullptr;
            std::uint32_t since = 0;
            int phase = 0;
            // what the player held before the probe, given back at the end
            RE::BGSObjectInstance before{ nullptr, nullptr };
        };

        /**
         * A spell the player can hold: a SpellItem with an equip slot, of the player's kind of spell (not an ability).
         */
        RE::SpellItem* handSpell()
        {
            for (auto* spell : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::SpellItem>()) {
                if (spell && spell->data.spellType.get() == RE::MagicSystem::SpellType::kSpell && RE::BGSEquipType::GetEquipSlotForForm(spell, nullptr)) {
                    return spell;
                }
            }
            return nullptr;
        }

        Step equipSpellStep(Context& ctx)
        {
            using namespace RE::VRHookSites;
            using SpellFn = void (*)(RE::ActorEquipManager*, RE::Actor*, RE::SpellItem*, const RE::BGSEquipSlot*);
            static const REL::Relocation<SpellFn> equipSpell{ REL::VariantID(0, 0, 0xE70150) };
            static const REL::Relocation<SpellFn> unequipSpell{ REL::VariantID(0, 0, 0xE70440) };
            const std::vector<re::WatchSpec> specs{ siteSpec("VRHookSites::EquipSpellRestoreOneHand", EquipSpellRestoreOneHand),
                siteSpec("VRHookSites::UnequipSpellRestoreOneHand", UnequipSpellRestoreOneHand) };
            const auto watches = installAll(ctx, specs);
            auto& state = ctx.state<SpellState>();
            auto* manager = RE::ActorEquipManager::GetSingleton();
            const auto finish = [&](Step a_outcome) {
                if (state.spell) {
                    unequipSpell(manager, &player(), state.spell, nullptr);
                }
                if (state.weapon) {
                    const RE::BGSObjectInstance instance{ state.weapon, nullptr };
                    manager->UnequipObject(&player(), &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
                }
                state.gun = nullptr;
                state.spell = nullptr;
                state.weapon = nullptr;
                if (state.before.object && player().GetInventoryObjectCount(static_cast<RE::TESBoundObject*>(state.before.object)) > 0) {
                    manager->EquipObject(&player(), state.before, 0, 1, nullptr, false, false, false, true, false);
                }
                state.before = { nullptr, nullptr };
                return a_outcome;
            };
            switch (state.phase) {
            case 0:
                state.weapon = freshGun();
                state.spell = handSpell();
                if (!state.weapon || !state.spell) {
                    return Step::fail("no fresh gun, or no spell with an equip slot");
                }
                ctx.note("spell", std::format("{:08X}", state.spell->GetFormID()));
                state.gun = std::make_shared<Given>(*state.weapon, 1);
                state.before = player().GetCurrentWeapon(RE::BGSEquipIndex{ 0 });
                for (auto* watch : watches) {
                    watch->clear();
                    keepText(*watch, [](const re::WatchCall& a_call) -> std::string {
                        return a_call.args[1] == reinterpret_cast<std::uint64_t>(&player()) ? "" : "other";
                    });
                }
                manager->EquipObject(&player(), RE::BGSObjectInstance(state.weapon, nullptr), 0, 1, nullptr, false, false, false, true, false);
                state.since = ctx.frame();
                state.phase = 1;
                return Step::next();
            case 1: {
                const auto held = game::getHeldWeapon(player());
                if (!held || held->weapon != state.weapon) {
                    return ctx.frame() < state.since + 400 ? Step::next() : finish(Step::fail("the gun never got into the hand"));
                }
                equipSpell(manager, &player(), state.spell, nullptr);
                state.since = ctx.frame();
                state.phase = 2;
                return Step::next();
            }
            case 2:
                if (ctx.frame() < state.since + 60) {
                    return Step::next();
                }
                unequipSpell(manager, &player(), state.spell, nullptr);
                state.spell = nullptr;
                state.since = ctx.frame();
                state.phase = 3;
                return Step::next();
            default:
                break;
            }
            if (ctx.frame() < state.since + 60) {
                return Step::next();
            }
            const auto why = firstOf({ judgeKept(ctx, specs[0], *watches[0]), judgeKept(ctx, specs[1], *watches[1]) });
            if (why) {
                return finish(Step::fail(*why));
            }
            if (watches[0]->calls() == 0 && watches[1]->calls() == 0) {
                return finish(Step::skip("neither restore call ran: the spell's equip remembered no one-hand item"));
            }
            return finish(Step::pass());
        }
    }

    REBENCH_PROBE("R13", "hooks-owners", Safety::Safe,
        { .kind = Kind::Read,
            .frameBudget = 10,
            .description = "each mod-patched hook site's writer: the redirect's hops (through the bench's own watches), the patch code matched with the mod's "
                           "source and its exits, the plugin whose trampoline holds it" },
        ownersStep);

    REBENCH_PROBE("R13", "hooks-main-loop", Safety::Safe,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "VRHookSites' unmarked main-loop calls (Swap, MultiBoundCulling, the 3rd person scene graph, PlayerUpdateEvent, DrawWorld_And_UI) "
                           "watched: once a frame on the main thread, on Main, the player and the event's source" },
        mainLoopStep);

    REBENCH_PROBE("R13", "hooks-console", Safety::Safe,
        { .kind = Kind::Hook,
            .frameBudget = 10,
            .description =
                "ConsoleLog::Print hands the line it formatted to AddString at ConsolePrintAddString: the watch there sees the probe's line, and the log's buffer has it" },
        consoleStep);

    REBENCH_PROBE("R13", "hooks-weapon-alpha", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "PlayerWeaponAlpha: with the player's cached weapon alpha (+910) poked, the update's compare falls through, a commit runs and the alpha "
                           "is stored back; none while it stays" },
        weaponAlphaStep);

    REBENCH_PROBE("R13", "hooks-equip", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 2000,
            .description = "a gun of the probe's own equipped, drawn, fired, sheathed, toggled off, equipped and unequipped: the equip sounds, equipping calls, "
                           "recoil and EquipItemGetSlot's slot, watched at their sites, carry the gun and the player" },
        equipStep);

    REBENCH_PROBE("R13", "hooks-item-sound", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "PlayerItemSound: the player picks up and drops a bobby pin of the probe's own; the call at the site carries the player, the pin and the "
                           "pickup flag" },
        itemSoundStep);

    REBENCH_PROBE("R13", "hooks-equip-spell", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 700,
            .byName = true,
            .description = "a spell with an equip slot equipped and unequipped on the player with a gun in hand: the spell paths' RestoreLastOneHandItem calls, "
                           "watched; skipped when neither runs" },
        equipSpellStep);
#endif
}
