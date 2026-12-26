// Round 6 of the mod index (r6): the patch sites mods overwrite bytes at, RE::HookSites::PatchSite, and the call sites
// r3 left. The probes read each site's bytes and never write to the game's code. Generated from the exes.

#include "core/probe/Probe.h"

#include <algorithm>
#include <filesystem>

namespace re_bench::probe
{
    namespace
    {
        enum class R6Site
        {
            Own, // the game's own bytes
            Redirected, // a call or jump into another module: a mod's hook
            Patched, // the bytes a mod named in the table writes there, or NOPs
            Absent, // the runtime has no such site
            Wrong // something else
        };

        /**
         * The module a call or jump at a_site lands in when it leaves the game's exe (E8/E9 rel32, or FF 25 [rip+0]),
         * through one `jmp [rip+0]` trampoline; its address when no module holds it. Empty when it stays in the exe.
         */
        std::string r6Owner(const std::uintptr_t a_site)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_site);
            std::uintptr_t target = 0;
            if (code[0] == 0xFF && code[1] == 0x25) {
                std::int32_t displacement = 0;
                std::memcpy(&displacement, code + 2, sizeof(displacement));
                std::memcpy(&target, code + 6 + displacement, sizeof(target));
            } else {
                std::int32_t displacement = 0;
                std::memcpy(&displacement, code + 1, sizeof(displacement));
                target = a_site + 5 + displacement;
            }
            const auto text = REL::Module::get().segment(REL::Segment::text);
            if (target >= text.address() && target < text.address() + text.size()) {
                return {};
            }
            const auto* jump = reinterpret_cast<const std::uint8_t*>(target);
            if (jump[0] == 0xFF && jump[1] == 0x25 && jump[2] == 0 && jump[3] == 0 && jump[4] == 0 && jump[5] == 0) {
                std::memcpy(&target, jump + 6, sizeof(target));
            }
            REX::W32::MEMORY_BASIC_INFORMATION memory{};
            char name[260]{};
            if (REX::W32::VirtualQuery(reinterpret_cast<const void*>(target), &memory, sizeof(memory)) && memory.allocationBase &&
                REX::W32::GetModuleFileNameA(static_cast<REX::W32::HMODULE>(memory.allocationBase), name, sizeof(name))) {
                return std::filesystem::path{ name }.filename().string();
            }
            return std::format("{:X}", target);
        }

        /**
         * Whether the bytes at a_at are a_pattern, hex text with `??` for a byte the mod computes (a rel32).
         */
        bool r6Matches(const std::uintptr_t a_at, const std::string_view a_pattern)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
            for (std::size_t i = 0; i * 3 + 1 < a_pattern.size(); ++i) {
                const auto hi = a_pattern[i * 3];
                if (hi == '?') {
                    continue;
                }
                const auto value = static_cast<std::uint8_t>(std::stoi(std::string(a_pattern.substr(i * 3, 2)), nullptr, 16));
                if (code[i] != value) {
                    return false;
                }
            }
            return !a_pattern.empty();
        }

        /**
         * What a site holds now: the game's own bytes, a mod's jump or call out of the exe (a_owner names the module),
         * the bytes a_modWrite says a mod writes there or NOPs, nothing on this runtime, or other bytes.
         */
        template <class Site>
        R6Site r6Read(const Site& a_site, const std::string_view a_modWrite, std::string& a_owner)
        {
            const auto at = a_site.address();
            if (!at) {
                return R6Site::Absent;
            }
            if (a_site.Verify()) {
                return R6Site::Own;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(at);
            if (code[0] == 0xE8 || code[0] == 0xE9 || (code[0] == 0xFF && code[1] == 0x25)) {
                a_owner = r6Owner(at);
                if (!a_owner.empty()) {
                    return R6Site::Redirected;
                }
            }
            if (code[0] == 0x90 || r6Matches(at, a_modWrite)) {
                return R6Site::Patched;
            }
            // a patch site whose first bytes are still the game's: a mod that keeps them and jumps out further in
            // (the installed FalloutVRESL keeps AddFileLoop's first 0x22 bytes)
            if constexpr (requires { a_site.expected; }) {
                std::size_t same = 0;
                while (same < a_site.size() && code[same] == a_site.expected[same]) {
                    ++same;
                }
                const auto* rest = code + same;
                if (same < a_site.size() && (rest[0] == 0xE8 || rest[0] == 0xE9 || (rest[0] == 0xFF && rest[1] == 0x25))) {
                    a_owner = r6Owner(at + same);
                    if (!a_owner.empty()) {
                        a_owner += std::format(" at +{:X}", same);
                        return R6Site::Redirected;
                    }
                }
            }
            return R6Site::Wrong;
        }

        enum R6Where
        {
            kAll,
            kOgVr,
            kVr
        };

        struct R6Entry
        {
            std::string_view name;
            R6Site state;
            std::string owner;
        };

        /**
         * The verdict over a list of sites: fails on a site present where it shouldn't be (or absent where it should),
         * or holding bytes that are neither the game's nor a known mod's; notes the redirected and patched ones.
         */
        Step r6Verdict(Context& a_ctx, const std::vector<R6Entry>& a_sites, const std::string& a_misplaced)
        {
            std::string wrong;
            std::string redirected;
            std::string patched;
            std::size_t own = 0;
            std::size_t absent = 0;
            for (const auto& site : a_sites) {
                switch (site.state) {
                case R6Site::Own:
                    ++own;
                    break;
                case R6Site::Redirected:
                    redirected += std::format("{} ({}) ", site.name, site.owner);
                    break;
                case R6Site::Patched:
                    patched += std::format("{} ", site.name);
                    break;
                case R6Site::Absent:
                    ++absent;
                    break;
                case R6Site::Wrong:
                    wrong += std::format("{} ", site.name);
                    break;
                }
            }
            a_ctx.note("sites", std::format("{} listed, {} the game's own, {} absent on this runtime", a_sites.size(), own, absent));
            a_ctx.note("redirected by a mod", redirected.empty() ? "none" : redirected);
            a_ctx.note("patched by a mod", patched.empty() ? "none" : patched);
            if (!a_misplaced.empty()) {
                return Step::fail("present where it shouldn't be, or absent where it should: " + a_misplaced);
            }
            if (!wrong.empty()) {
                return Step::fail("neither the game's bytes nor a known mod's: " + wrong);
            }
            return Step::pass();
        }

        /**
         * Reads one site into a_sites; a_misplaced collects the ones whose presence isn't what a_where says.
         */
        template <class Site>
        void r6Add(std::vector<R6Entry>& a_sites, std::string& a_misplaced, std::string_view a_name, const Site& a_site, R6Where a_where, std::string_view a_modWrite = {})
        {
            const bool vr = REL::Module::IsVR();
            const bool og = !vr && REL::Module::GetRuntime() == REL::Module::Runtime::F4;
            std::string owner;
            const auto state = r6Read(a_site, a_modWrite, owner);
            const bool expected = a_where == kAll || vr || (a_where == kOgVr && og);
            if (expected == (state == R6Site::Absent)) {
                a_misplaced += std::format("{} ", a_name);
            }
            a_sites.push_back({ a_name, state, std::move(owner) });
        }
    }

    // The call sites r6 adds to RE::HookSites, and MeleeCombatHit1 now that it has its 1.10.984 / 1.11.x site: each is
    // the game's call of its callee at function(ID) + offset on the runtimes it claims (the function's and the callee's
    // IDs are separate entries of the Address Library), or a call another mod redirected; elsewhere its address is 0.
    REBENCH_PROBE("R6", "hook-sites", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "5 RE::HookSites call sites from r6 (4 on every runtime, 1 VR only) are the game's calls of their callees, or a mod's redirect",
        },
        [](Context& ctx) -> Step {
            using namespace RE::HookSites;
            std::vector<R6Entry> sites;
            std::string misplaced;
            r6Add(sites, misplaced, "HandleItemEquipHideWeapon", HandleItemEquipHideWeapon, kAll);
            r6Add(sites, misplaced, "InitPipboyHideWeapon", InitPipboyHideWeapon, kAll);
            r6Add(sites, misplaced, "MeleeCombatHit1", MeleeCombatHit1, kAll);
            r6Add(sites, misplaced, "QuickLootPanelLock", QuickLootPanelLock, kVr);
            r6Add(sites, misplaced, "SheatheHideWeapon", SheatheHideWeapon, kAll);
            return r6Verdict(ctx, sites, misplaced);
        });

    // Every RE::HookSites::PatchSite holds its expected bytes at function(ID) + offset on the runtimes it claims, read
    // from the running game through the Address Library, or the bytes the mod that patches it writes there (VR's, from
    // the mod's source), or a mod's jump out of the exe; elsewhere its address is 0.
    REBENCH_PROBE("R6", "patch-sites", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "RE::HookSites' 81 patch sites (35 on every runtime, 14 on 1.10.163 and VR, 32 VR only) hold the game's bytes, or a known mod's",
        },
        [](Context& ctx) -> Step {
            using namespace RE::HookSites;
            std::vector<R6Entry> sites;
            std::string misplaced;
            r6Add(sites, misplaced, "ActorMoveEarlyCall", ActorMoveEarlyCall, kAll, "FF 15 ?? ?? ?? ??");
            r6Add(sites, misplaced, "ActorMoveLateCall", ActorMoveLateCall, kAll, "FF 15 ?? ?? ?? ??");
            r6Add(sites,
                misplaced,
                "AddFileLoop",
                AddFileLoop,
                kVr,
                "48 83 EC 20 FF 15 10 00 00 00 48 83 C4 20 48 B9 ?? ?? ?? ?? ?? ?? ?? ?? FF E1 ?? ?? ?? ?? ?? ?? ?? ?? 90 90 90 90 90 90 90 90 90 90 90 90 90 90 90 90 90 90 90 90 "
                "90 90 90 90 90 90 90 90 90");
            r6Add(sites, misplaced, "AddOnSecondWeaponTest1", AddOnSecondWeaponTest1, kVr, "E9 ?? ?? ?? ?? 90 90 90");
            r6Add(sites, misplaced, "AddOnSecondWeaponTest2", AddOnSecondWeaponTest2, kVr, "E9 ?? ?? ?? ?? 90 90 90");
            r6Add(sites, misplaced, "AddOnSecondWeaponTest3", AddOnSecondWeaponTest3, kVr, "E9 ?? ?? ?? ?? 90 90 90");
            r6Add(sites, misplaced, "Biped3DDetachBody", Biped3DDetachBody, kOgVr, "FF 25 00 00 00 00 ?? ?? ?? ?? ?? ?? ?? ?? 90");
            r6Add(sites, misplaced, "CellFindInFileFastMasterGate", CellFindInFileFastMasterGate, kAll, "90 90");
            r6Add(sites, misplaced, "CellLoadFileOffsetMasterGate", CellLoadFileOffsetMasterGate, kAll, "90 90");
            r6Add(sites, misplaced, "CellLoadOffsetMaxMasterGate", CellLoadOffsetMaxMasterGate, kAll, "90 90 90 90 90 90");
            r6Add(sites, misplaced, "CellLoadOffsetMinMasterGate", CellLoadOffsetMinMasterGate, kAll, "90 90 90 90 90 90");
            r6Add(sites, misplaced, "CellLoadPartialMaxMasterGate", CellLoadPartialMaxMasterGate, kAll, "90 90 90 90 90 90");
            r6Add(sites, misplaced, "CellLoadPartialMinMasterGate", CellLoadPartialMinMasterGate, kAll, "90 90");
            r6Add(sites, misplaced, "ClearDataLoadedFileCount", ClearDataLoadedFileCount, kVr, "90 90 90 90 90 90 90");
            r6Add(sites, misplaced, "CommandTravelAnimEvent", CommandTravelAnimEvent, kAll, "0F 1F 40 00");
            r6Add(sites, misplaced, "GeometryRecordStore", GeometryRecordStore, kVr, "E9 ?? ?? ?? ??");
            r6Add(sites, misplaced, "LoadingScreenLoopExit", LoadingScreenLoopExit, kAll, "0F 1F 44 00 00 0F 1F 44 00 00");
            r6Add(sites, misplaced, "LockForReadSpin", LockForReadSpin, kAll, "E9 ?? ?? ?? ??");
            r6Add(sites, misplaced, "MeleeBashWandLoad", MeleeBashWandLoad, kVr, "E8 ?? ?? ?? ?? 90 90");
            r6Add(sites, misplaced, "MeleeHitVelocityWandLoad", MeleeHitVelocityWandLoad, kVr, "E8 ?? ?? ?? ?? 90 90");
            r6Add(sites, misplaced, "MeleeHitWandLoad", MeleeHitWandLoad, kVr, "E8 ?? ?? ?? ?? 90 90");
            r6Add(sites, misplaced, "MeleeVelocityWandLoad", MeleeVelocityWandLoad, kVr, "E8 ?? ?? ?? ?? 90 90");
            r6Add(sites, misplaced, "NewGameBodyTest", NewGameBodyTest, kOgVr, "74");
            r6Add(sites, misplaced, "PassDrawTailJump1", PassDrawTailJump1, kAll, "E9 ?? ?? ?? ??");
            r6Add(sites, misplaced, "PassDrawTailJump2", PassDrawTailJump2, kVr, "E9 ?? ?? ?? ??");
            r6Add(sites, misplaced, "PerformActionTailJump", PerformActionTailJump, kAll, "E9 ?? ?? ?? ??");
            r6Add(sites, misplaced, "QueueBiped3DDetachBody", QueueBiped3DDetachBody, kAll, "FF 25 00 00 00 00 ?? ?? ?? ?? ?? ?? ?? ?? 90");
            r6Add(sites, misplaced, "ReadyWeaponGripCheck", ReadyWeaponGripCheck, kVr, "31 FF 90 90");
            r6Add(sites, misplaced, "ScopeConeFadeTest", ScopeConeFadeTest, kVr, "84 C0");
            r6Add(sites, misplaced, "ScopeGeometryHasScope", ScopeGeometryHasScope, kVr, "E9 ?? ?? ?? ?? 90");
            r6Add(sites, misplaced, "ScopeMenuHasScope", ScopeMenuHasScope, kOgVr, "E9 ?? ?? ?? ??");
            r6Add(sites, misplaced, "ShadowCascadeCountCompare", ShadowCascadeCountCompare, kVr, "04");
            r6Add(sites, misplaced, "ShadowCascadeCountRead1", ShadowCascadeCountRead1, kAll, "BD 04 00 00 00 90");
            r6Add(sites, misplaced, "ShadowCascadeCountRead2", ShadowCascadeCountRead2, kVr, "B8 04 00 00 00 90");
            r6Add(sites, misplaced, "ShadowCascadeCountRead3", ShadowCascadeCountRead3, kVr, "B8 04 00 00 00 90");
            r6Add(sites, misplaced, "ShadowCascadeEntryStore", ShadowCascadeEntryStore, kVr, "E9 ?? ?? ?? ?? 90 90 90");
            r6Add(sites, misplaced, "ShadowCascadeMaskFallback", ShadowCascadeMaskFallback, kVr, "03");
            r6Add(sites, misplaced, "ShadowCascadeMaskInitial", ShadowCascadeMaskInitial, kVr, "03");
            r6Add(sites, misplaced, "ShadowCascadeMaskRotation1", ShadowCascadeMaskRotation1, kVr, "03");
            r6Add(sites, misplaced, "ShadowCascadeMaskRotation3", ShadowCascadeMaskRotation3, kVr, "03");
            r6Add(sites, misplaced, "ShadowCascadePointerTest", ShadowCascadePointerTest, kAll, "E9 ?? ?? ?? ?? 90 90 90 90");
            r6Add(sites, misplaced, "ShadowMapActivateEye", ShadowMapActivateEye, kVr, "50");
            r6Add(sites, misplaced, "ShadowMapDispatchEye", ShadowMapDispatchEye, kVr, "50");
            r6Add(sites, misplaced, "ShadowNodeLoad", ShadowNodeLoad, kVr, "E9 ?? ?? ?? ?? 90 90");
            r6Add(sites, misplaced, "ShadowShaderArraySize", ShadowShaderArraySize, kOgVr, "04");
            r6Add(sites, misplaced, "ShadowShaderCascadeCount", ShadowShaderCascadeCount, kOgVr, "04");
            r6Add(sites, misplaced, "ShadowStereoDispatchTest", ShadowStereoDispatchTest, kVr, "EB");
            r6Add(sites, misplaced, "Show1stPersonArgument", Show1stPersonArgument, kOgVr, "31 D2 90 90");
            // the mod keeps the instruction and writes the flags; the register is the runtime's (esi on VR and 1.10.163, edi on
            // 1.10.984 and 1.11.x)
            r6Add(sites, misplaced, "SystemFileOpenFlagsOverlapped", SystemFileOpenFlagsOverlapped, kAll, "?? 00 00 00 50");
            r6Add(sites, misplaced, "SystemFileOpenFlagsRead", SystemFileOpenFlagsRead, kAll, "?? 00 00 00 10");
            r6Add(sites, misplaced, "SystemFileOpenFlagsUnbuffered", SystemFileOpenFlagsUnbuffered, kAll, "B8 00 00 00 10");
            r6Add(sites, misplaced, "TerminalPipboyTest1", TerminalPipboyTest1, kVr, "EB");
            r6Add(sites, misplaced, "TerminalPipboyTest2", TerminalPipboyTest2, kVr, "EB");
            r6Add(sites, misplaced, "TiledLightingBufferGate", TiledLightingBufferGate, kAll, "90 90 90 90 90 90");
            r6Add(sites, misplaced, "TiledLightingDimensionGate", TiledLightingDimensionGate, kAll, "90 90");
            r6Add(sites, misplaced, "TiledLightingTargetGate1", TiledLightingTargetGate1, kVr, "90 90");
            r6Add(sites, misplaced, "TiledLightingTargetGate2", TiledLightingTargetGate2, kVr, "90 90");
            r6Add(sites, misplaced, "TimerFrameClampRead", TimerFrameClampRead, kAll, "38");
            r6Add(sites, misplaced, "TimerMinFrameTime", TimerMinFrameTime, kAll, "00");
            r6Add(sites, misplaced, "UpdateLightListVRSkip", UpdateLightListVRSkip, kVr, "90 90");
            r6Add(sites, misplaced, "VatsOutlineFlag", VatsOutlineFlag, kAll, "00");
            r6Add(sites, misplaced, "VatsOutlineJump", VatsOutlineJump, kAll, "EB");
            r6Add(sites, misplaced, "VatsTargetOverrideColorFlag", VatsTargetOverrideColorFlag, kOgVr, "00");
            r6Add(sites, misplaced, "WorkshopCanSelectFlags", WorkshopCanSelectFlags, kAll, "90 90 90");
            r6Add(sites, misplaced, "WorkshopGroundSnapJump", WorkshopGroundSnapJump, kAll, "85");
            r6Add(sites, misplaced, "WorkshopPlacementRedArgument", WorkshopPlacementRedArgument, kAll, "00");
            r6Add(sites, misplaced, "WorkshopPlacementTest", WorkshopPlacementTest, kOgVr, "EB 29");
            r6Add(sites, misplaced, "WorkshopPlacementValidSet", WorkshopPlacementValidSet, kOgVr, "98");
            r6Add(sites, misplaced, "WorkshopRedColor", WorkshopRedColor, kAll, "01");
            r6Add(sites, misplaced, "WorkshopRedFlag", WorkshopRedFlag, kAll, "00");
            r6Add(sites, misplaced, "WorkshopRemoveConnectionTest", WorkshopRemoveConnectionTest, kAll, "EB");
            r6Add(sites, misplaced, "WorkshopSnapDistance", WorkshopSnapDistance, kVr, "0F 57 F6 0F 1F 44 00 00");
            r6Add(sites, misplaced, "WorkshopSplineLengthTest", WorkshopSplineLengthTest, kAll, "EB");
            r6Add(sites, misplaced, "WorkshopTimerTest", WorkshopTimerTest, kOgVr, "E9 DE 00 00 00 90");
            r6Add(sites, misplaced, "WorkshopValidResult", WorkshopValidResult, kAll, "00");
            r6Add(sites, misplaced, "WorkshopValidityJump", WorkshopValidityJump, kOgVr, "EB 1A 90 90 90 90");
            r6Add(sites, misplaced, "WorkshopValidityRead1", WorkshopValidityRead1, kOgVr, "31 C0 0F 1F 44 00 00");
            r6Add(sites, misplaced, "WorkshopValidityRead2", WorkshopValidityRead2, kOgVr, "31 C0 B0 01 90 90 90");
            r6Add(sites, misplaced, "WorkshopValidityStore", WorkshopValidityStore, kAll, "90 90 90 90 90 90");
            r6Add(sites, misplaced, "WorldSpaceFindCellMasterGate", WorldSpaceFindCellMasterGate, kAll, "90 90");
            r6Add(sites, misplaced, "WorldSpaceFindInFileFastMasterGate", WorldSpaceFindInFileFastMasterGate, kAll, "90 90");
            return r6Verdict(ctx, sites, misplaced);
        });
}
