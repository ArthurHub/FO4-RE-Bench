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
         * a jump into the module that wrote it, or, for a patch site, bytes changed in place while that mod is loaded.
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
         * Each DrawWorld global points at an object of the class it is named for (by its vtable's RTTI), or is null.
         * Null is noted; at least the accumulator and the culling process must be set in a loaded world.
         */
        Step drawWorldStep(Context& ctx)
        {
            struct Global
            {
                const char* name;
                const void* object;
                const char* classPart;
                bool required;
            };

            const std::array<Global, 6> globals{ {
                { "DrawWorld accumulator", RE::DrawWorld::GetDrawWorldAccumulator().get(), "Accumulator", true },
                { "first-person camera", RE::DrawWorld::GetFirstPersonCamera(), "Camera", false },
                { "culling process", RE::DrawWorld::GetCullingProcess(), "CullingProcess", true },
                { "geometry-list culling process", RE::DrawWorld::GetGeometryListCullingProcess(), "CullingProcess", false },
                { "geometry-list culling process 2", RE::DrawWorld::GetGeometryListCullingProcess2(), "CullingProcess", false },
                { "first-person root", RE::DrawWorld::GetFirstPersonRoot(), "Node", false },
            } };
            for (const auto& global : globals) {
                if (!global.object) {
                    ctx.note(global.name, "null");
                    if (global.required) {
                        return Step::fail(std::string(global.name) + " is null in a loaded world");
                    }
                    continue;
                }
                const auto name = className(global.object);
                ctx.note(global.name, name);
                if (name.find(global.classPart) == std::string::npos) {
                    return Step::fail(std::format("the {} is a {}, not a ...{}", global.name, name.empty() ? "pointer with no RTTI" : name, global.classPart));
                }
            }
            return Step::pass();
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
        { .kind = Kind::Hook, .description = "Buffout 4's 27 hook and patch sites (8 absent on 1.10.984 and 1.11.x): the game's own call or bytes, or the mod's change" },
        sitesStep);

    REBENCH_PROBE("R15a", "vrmods-drawworld", Safety::Safe,
        { .kind = Kind::Read, .needs = { "world" }, .description = "DrawWorld's globals point at objects of their classes (RTTI)" }, drawWorldStep);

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
                installAll(ctx, { forceWeaponSpec() });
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
                const auto* biped = reinterpret_cast<const RE::BSTSmartPointer<RE::BipedAnim>*>(a_call.args[1]);
                if (!biped || !biped->get()) {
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
