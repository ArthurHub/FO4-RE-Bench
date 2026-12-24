// r14 llfp: the engine items behind LLFP-VR's flat addresses (r14/llfp/notes.md). The Papyrus array-limit patch sites
// are read against the game's own test; the FX-camera flag is found through the console's tfc code; the functions CL
// lacked are judged on a settler of the probe's own, through the fields and tested bindings they change.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::r14_llfp
{
    namespace
    {
        constexpr std::uint32_t PLACING_FRAMES = 900;
        // LOADED_REF_DATA::flags bit TESObjectREFR::SetNoCollision sets, on all four exes
        constexpr std::uint16_t NO_COLLISION = 0x800;
        // MiddleHighProcessData::update3DModel bit Set3DUpdateFlag(kScale) asks for (S8/process-writes)
        constexpr std::uint16_t SCALE_UPDATE = 0x10;

        /**
         * The module a jump or call at a_at (E8/E9 rel32, FF 25 [rip+0]) lands in when it leaves the exe; empty when it
         * stays in the exe or isn't one.
         */
        std::string outsideModule(const std::uintptr_t a_at)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
            std::uintptr_t target = 0;
            if (code[0] == 0xFF && code[1] == 0x25) {
                std::int32_t displacement = 0;
                std::memcpy(&displacement, code + 2, sizeof(displacement));
                std::memcpy(&target, code + 6 + displacement, sizeof(target));
            } else if (code[0] == 0xE8 || code[0] == 0xE9) {
                std::int32_t displacement = 0;
                std::memcpy(&displacement, code + 1, sizeof(displacement));
                target = a_at + 5 + displacement;
            } else {
                return {};
            }
            const auto text = REL::Module::get().segment(REL::Segment::text);
            if (target >= text.address() && target < text.address() + text.size()) {
                return {};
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
         * One Papyrus limit test: the game's `cmp reg, 80h` followed by its conditional jump (a_jump), the same test with
         * another limit (LL_fourPlay's write), or a mod's jump out of the exe after a prefix of the game's bytes. Answers
         * what it holds; a_wrong collects a site that is none of them.
         */
        std::string readLimit(const std::string_view a_name, const RE::HookSites::PatchSite& a_site, const std::size_t a_immediate, const std::uint8_t a_jump, std::string& a_wrong)
        {
            const auto at = a_site.address();
            if (!at) {
                a_wrong += std::format("{} (absent) ", a_name);
                return "absent";
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(at);
            std::size_t same = 0;
            while (same < a_site.size() && code[same] == a_site.expected[same]) {
                ++same;
            }
            if (same == a_site.size() && code[a_site.size()] == a_jump) {
                return "the game's own (limit 128)";
            }
            if (same >= a_immediate && code[a_site.size()] == a_jump) {
                std::uint32_t limit = 0;
                std::memcpy(&limit, code + a_immediate, sizeof(limit));
                return std::format("patched by a mod: limit {}", limit);
            }
            if (const auto owner = outsideModule(at + same); !owner.empty()) {
                return std::format("redirected to {} at +{:X}", owner, same);
            }
            a_wrong += std::format("{} ", a_name);
            return "other bytes";
        }

        /**
         * The byte the console's ToggleFlyCam (tfc) tests first: the operand of its first `cmp byte ptr [rip+disp], 0`
         * (80 3D disp32 00) in the data segment; 0 when there is none.
         */
        std::uintptr_t tfcFlag()
        {
            const auto* command = RE::SCRIPT_FUNCTION::LocateConsoleCommand("ToggleFlyCam");
            if (!command || !command->executeFunction) {
                return 0;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(command->executeFunction);
            const auto data = REL::Module::get().segment(REL::Segment::data);
            for (std::size_t i = 0; i + 7 <= 0x80; ++i) {
                if (code[i] == 0x80 && code[i + 1] == 0x3D && code[i + 6] == 0) {
                    std::int32_t displacement = 0;
                    std::memcpy(&displacement, code + i + 2, sizeof(displacement));
                    const auto flag = reinterpret_cast<std::uintptr_t>(code + i + 7) + displacement;
                    if (flag >= data.address() && flag < data.address() + data.size()) {
                        return flag;
                    }
                }
            }
            return 0;
        }

        // ---- R14/llfp-settler

        struct Run
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
        };

        /**
         * SetNoCollision against the loaded data's flag it writes; the flag is put back.
         */
        std::optional<std::string> checkNoCollision(RE::Actor& a_actor)
        {
            auto* loaded = a_actor.loadedData;
            if (!loaded) {
                return "the settler has no loaded data";
            }
            const bool was = (loaded->flags & NO_COLLISION) != 0;
            a_actor.SetNoCollision(true);
            const bool set = (loaded->flags & NO_COLLISION) != 0;
            a_actor.SetNoCollision(false);
            const bool cleared = (loaded->flags & NO_COLLISION) == 0;
            a_actor.SetNoCollision(was);
            if (!set || !cleared) {
                return std::format("SetNoCollision(true) leaves the flag {}, (false) {}", set ? "set" : "clear", cleared ? "clear" : "set");
            }
            return std::nullopt;
        }

        /**
         * DisableCollision / EnableCollision against the character controller's kNoSim flag (CL's layout, the controller
         * by Actor::GetCharController, tested).
         */
        std::optional<std::string> checkCollision(Context& ctx, RE::Actor& a_actor)
        {
            auto* controller = a_actor.GetCharController();
            if (!controller) {
                return "the settler has no character controller";
            }
            const auto noSim = std::to_underlying(RE::CHARACTER_FLAGS::kNoSim);
            const bool was = (controller->flags & noSim) != 0;
            a_actor.DisableCollision();
            const bool off = (controller->flags & noSim) != 0;
            a_actor.EnableCollision();
            const bool on = (controller->flags & noSim) == 0;
            ctx.note("collision", std::format("kNoSim {} before, {} after DisableCollision, {} after EnableCollision", was, off, !on));
            if (!off || !on) {
                return "DisableCollision / EnableCollision don't set and clear the controller's kNoSim";
            }
            return std::nullopt;
        }

        /**
         * Get/SetIgnoringCombat against AIProcess::ignoringCombat; the value is put back.
         */
        std::optional<std::string> checkIgnoringCombat(RE::AIProcess& a_process)
        {
            const bool was = a_process.ignoringCombat;
            a_process.SetIgnoringCombat(!was);
            const bool field = a_process.ignoringCombat;
            const bool read = a_process.GetIgnoringCombat();
            a_process.SetIgnoringCombat(was);
            if (field != !was || read != !was || a_process.ignoringCombat != was) {
                return std::format("SetIgnoringCombat({}) leaves the field {} and GetIgnoringCombat {}", !was, field, read);
            }
            return std::nullopt;
        }

        /**
         * WornHasKeyword is true for the first keyword of every armor the settler's biped holds.
         */
        std::optional<std::string> checkWornKeyword(Context& ctx, RE::Actor& a_actor)
        {
            auto* biped = a_actor.biped.get();
            if (!biped) {
                return "the settler has no biped";
            }
            std::uint32_t checked = 0;
            for (const auto& part : biped->object) {
                auto* form = part.parent.object;
                const auto rtti = form ? re::rttiName(form) : std::nullopt;
                if (!rtti || rtti->name != "TESObjectARMO") {
                    continue;
                }
                auto* keywords = static_cast<RE::BGSKeywordForm*>(static_cast<RE::TESObjectARMO*>(form));
                if (!keywords->keywords || keywords->GetNumKeywords() == 0 || !keywords->keywords[0]) {
                    continue;
                }
                ++checked;
                if (!a_actor.WornHasKeyword(keywords->keywords[0])) {
                    return std::format("WornHasKeyword is false for keyword {:08X} of worn armor {:08X}", keywords->keywords[0]->GetFormID(), form->GetFormID());
                }
            }
            ctx.note("worn keywords", std::format("{} worn armor keywords found by WornHasKeyword", checked));
            return std::nullopt;
        }

        /**
         * GetDataXandY on the settler's cell against the cell's exterior data (CL's layout), 0 and 0 inside, and against
         * GetDataX / GetDataY.
         */
        std::optional<std::string> checkCellXY(Context& ctx, RE::Actor& a_actor)
        {
            auto* cell = a_actor.GetParentCell();
            if (!cell) {
                return "the settler has no cell";
            }
            std::int32_t x = -1;
            std::int32_t y = -1;
            cell->GetDataXandY(x, y);
            const auto* coordinates = cell->GetCoordinates();
            const auto wantX = coordinates ? coordinates->cellX : 0;
            const auto wantY = coordinates ? coordinates->cellY : 0;
            ctx.note("cell grid", std::format("{} cell: GetDataXandY {}, {}", cell->IsInterior() ? "interior" : "exterior", x, y));
            if (x != wantX || y != wantY || x != cell->GetDataX() || y != cell->GetDataY()) {
                return std::format("GetDataXandY gives {}, {}; the cell's data says {}, {}", x, y, wantX, wantY);
            }
            return std::nullopt;
        }

        /**
         * Forces the settler into an empty reference alias of a running quest (not a quest object) and finds it there
         * by GetAliasedRef (tested), then clears it again with ClearAliasFromRef (tested). No such alias: a note.
         */
        std::optional<std::string> checkForceRef(Context& ctx, RE::Actor& a_actor)
        {
            const auto handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return "no data handler";
            }
            const auto mine = a_actor.GetHandle();
            for (auto* quest : handler->GetFormArray<RE::TESQuest>()) {
                if (!quest || !quest->HasFlag(RE::QuestFlag::kEnabled)) {
                    continue;
                }
                for (auto* alias : quest->aliases) {
                    const auto rtti = alias ? re::rttiName(alias) : std::nullopt;
                    if (!rtti || rtti->name != "BGSRefAlias" || alias->IsQuestObject()) {
                        continue;
                    }
                    RE::ObjectRefHandle held;
                    quest->GetAliasedRef(&held, alias->aliasID);
                    if (held) {
                        continue;
                    }
                    quest->ForceRefIntoAlias(alias->aliasID, &a_actor);
                    RE::ObjectRefHandle forced;
                    quest->GetAliasedRef(&forced, alias->aliasID);
                    quest->ClearAliasFromRef(*static_cast<RE::BGSRefAlias*>(alias), a_actor);
                    RE::ObjectRefHandle after;
                    quest->GetAliasedRef(&after, alias->aliasID);
                    ctx.note("forced into", std::format("quest {:08X} alias {}, cleared again: {}", quest->GetFormID(), alias->aliasID, !after));
                    if (forced != mine) {
                        return std::format("after ForceRefIntoAlias quest {:08X}'s alias {} doesn't hold the settler", quest->GetFormID(), alias->aliasID);
                    }
                    return std::nullopt;
                }
            }
            ctx.note("forced into", "no empty reference alias of a running quest: not judged");
            return std::nullopt;
        }

        /**
         * Places a settler of the probe's own, waits for its AI and 3D, runs every check once and removes it.
         */
        Step settlerSteps(Context& ctx)
        {
            auto& run = ctx.state<Run>();
            if (ctx.step() == 0) {
                run.handle = d_common::placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* process = actor ? actor->currentProcess : nullptr;
            if (!process || !process->middleHigh || !actor->Get3D()) {
                if (++run.waited < PLACING_FRAMES) {
                    return Step::next();
                }
                d_common::removeSettler(ctx, run.handle);
                return Step::fail(std::format("the settler got no AI or 3D in {} frames", PLACING_FRAMES));
            }
            const auto marker = actor->GetMarkerUser(0, false);
            ctx.note("marker user", std::format("a settler (no furniture) gives {}", marker ? "a handle" : "none"));
            auto failure = d_common::firstOf({
                marker ? std::optional<std::string>{ "GetMarkerUser gives a user of marker 0 on a settler" } : std::nullopt,
                checkNoCollision(*actor),
                checkCollision(ctx, *actor),
                checkIgnoringCombat(*process),
                checkWornKeyword(ctx, *actor),
                checkCellXY(ctx, *actor),
                checkForceRef(ctx, *actor),
            });
            if (!failure) {
                process->ClearCurrentDataforProcess(actor);
                ctx.note("ClearCurrentDataforProcess", std::format("returned; acquireObject {}", process->acquireObject ? "set" : "null"));
                if (actor->currentProcess != process) {
                    failure = "the settler lost its process in ClearCurrentDataforProcess";
                }
            }
            d_common::removeSettler(ctx, run.handle);
            return failure ? Step::fail(*failure) : Step::pass();
        }
    }

    // The two Papyrus array limit tests LL_fourPlay patches: on every runtime the game's own `cmp reg, 80h` at
    // function(ID) + offset with its conditional jump after it, or a mod's other limit or jump.
    REBENCH_PROBE("R14", "llfp-patch-sites", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 5,
            .description = "HookSites::PapyrusArrayAddLimit and PapyrusArrayInsertLimit hold the game's 128-element test "
                           "(followed by its jbe / jb), or a mod's other limit or jump",
        },
        [](Context& ctx) -> Step {
            std::string wrong;
            ctx.note("PapyrusArrayAddLimit", readLimit("PapyrusArrayAddLimit", RE::HookSites::PapyrusArrayAddLimit, 2, 0x76, wrong));
            ctx.note("PapyrusArrayInsertLimit", readLimit("PapyrusArrayInsertLimit", RE::HookSites::PapyrusArrayInsertLimit, 1, 0x72, wrong));
            return wrong.empty() ? Step::pass() : Step::fail("neither the game's test nor a mod's: " + wrong);
        });

    // PlayerCamera::IsFXCameraActive reads the byte the console's tfc tests, found in tfc's own code: set to 1 and to 0
    // for one call each, then put back.
    REBENCH_PROBE("R14", "llfp-fx-camera", Safety::Mutating,
        {
            .kind = Kind::Read,
            .frameBudget = 5,
            .description = "PlayerCamera::IsFXCameraActive follows the byte ToggleFlyCam's code tests (set and cleared for a moment)",
        },
        [](Context& ctx) -> Step {
            const auto flag = tfcFlag();
            if (!flag) {
                return Step::fail("no `cmp byte ptr [rip+disp], 0` into the data segment in ToggleFlyCam's code");
            }
            auto* byte = reinterpret_cast<volatile std::uint8_t*>(flag);
            const auto saved = *byte;
            const bool before = RE::PlayerCamera::IsFXCameraActive();
            *byte = 1;
            const bool on = RE::PlayerCamera::IsFXCameraActive();
            *byte = 0;
            const bool off = RE::PlayerCamera::IsFXCameraActive();
            *byte = saved;
            ctx.note("tfc's flag", std::format("exe +{:X}, holds {}", flag - REL::Module::get().base(), saved));
            if (before != (saved != 0) || !on || off) {
                return Step::fail(std::format("IsFXCameraActive gives {} / {} / {} for {} / 1 / 0", before, on, off, saved));
            }
            return Step::pass();
        });

    REBENCH_PROBE("R14", "llfp-settler", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "On a settler of the probe's own: SetNoCollision against its loaded data's flag, Disable/EnableCollision "
                           "against the controller's kNoSim, Get/SetIgnoringCombat against the process field, WornHasKeyword "
                           "against its armor's keywords, GetDataXandY against the cell's data, ForceRefIntoAlias against "
                           "GetAliasedRef, GetMarkerUser and ClearCurrentDataforProcess called",
        },
        [](Context& ctx) {
            return settlerSteps(ctx);
        });

    // UpdatePlayer3D runs the player's process's Update3dModel (queued): it queues or does the scale update
    // Set3DUpdateFlag asks for and clears the request before it returns (AIProcess::Update3dModel's code, all four exes).
    REBENCH_PROBE("R14", "llfp-player-3d", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "PlayerCharacter::UpdatePlayer3D takes up the 3D update Set3DUpdateFlag(kScale) asked for on the player",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* process = player ? player->currentProcess : nullptr;
            auto* middleHigh = process ? process->middleHigh : nullptr;
            if (!middleHigh) {
                return Step::fail("the player has no middle-high process data");
            }
            process->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kScale);
            const auto asked = middleHigh->update3DModel;
            player->UpdatePlayer3D();
            const auto done = middleHigh->update3DModel;
            ctx.note("3D update flags", std::format("{:#x}, then {:#x}", asked, done));
            if ((asked & SCALE_UPDATE) == 0) {
                return Step::fail("Set3DUpdateFlag(kScale) asks for no update");
            }
            return (done & SCALE_UPDATE) == 0 ? Step::pass() : Step::fail("UpdatePlayer3D leaves the update asked for");
        });
}
