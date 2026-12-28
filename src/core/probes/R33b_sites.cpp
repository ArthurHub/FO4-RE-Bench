// Round 33b (R33b): the round's hook sites, read at plugin load and again in the game: the game's own code is there, or a jump or
// call to another module's, which is a mod that hooks the site.

#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/HookSites.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r33b_sites
{
    namespace
    {
        struct Site
        {
            std::string_view name;
            std::uintptr_t address;
            bool own;
        };

        template <class T>
        Site siteOf(const std::string_view a_name, const T& a_site)
        {
            const auto at = a_site.address();
            return { a_name, at, at != 0 && a_site.Verify() };
        }

        std::vector<Site> sites()
        {
            namespace hooks = RE::HookSites;
            return {
                siteOf("GameVMCreateVirtualMachine", hooks::GameVMCreateVirtualMachine),
                siteOf("ArrayCreateSizeLimit", hooks::ArrayCreateSizeLimit),
                siteOf("ConvertVariableTypeInvalidLink", hooks::ConvertVariableTypeInvalidLink),
                siteOf("HandleOverflowsDump", hooks::HandleOverflowsDump),
                siteOf("ScriptLogErrorSeverity", hooks::ScriptLogErrorSeverity),
                siteOf("TaskletProcessPushTask", hooks::TaskletProcessPushTask),
                siteOf("HandleTableFullHazard", hooks::HandleTableFullHazard),
                siteOf("HandleTableFullProjectile", hooks::HandleTableFullProjectile),
                siteOf("HandleTableFullExplosion", hooks::HandleTableFullExplosion),
                siteOf("StartUpInitHandles", hooks::StartUpInitHandles),
                siteOf("DecompressFormInflateInit", hooks::DecompressFormInflateInit),
                siteOf("DecompressFormInflate", hooks::DecompressFormInflate),
                siteOf("PluginsFileSetAttributes", hooks::PluginsFileSetAttributes),
                siteOf("ScriptAddedLeveledObject", hooks::ScriptAddedLeveledObject),
                siteOf("CellLocationFromExtra", hooks::CellLocationFromExtra),
                siteOf("PlayerLevelUpActorUpdate", hooks::PlayerLevelUpActorUpdate),
                siteOf("AddInventoryItemCount", hooks::AddInventoryItemCount),
                siteOf("SetParentCellDistantRelease", hooks::SetParentCellDistantRelease),
                siteOf("SetParentCellDistantAdd", hooks::SetParentCellDistantAdd),
                siteOf("PairedStopRemoveScenes", hooks::PairedStopRemoveScenes),
                siteOf("EventlessTransitionIndex", hooks::EventlessTransitionIndex),
                siteOf("NPCLoadTintValue", hooks::NPCLoadTintValue),
                siteOf("NPCLoadTintIndex", hooks::NPCLoadTintIndex),
                siteOf("NPCFreeTintingData", hooks::NPCFreeTintingData),
                siteOf("QueueHeadPartsFaceNPC", hooks::QueueHeadPartsFaceNPC),
                siteOf("LoadMovieBackgroundAlpha", hooks::LoadMovieBackgroundAlpha),
                siteOf("LoadingMenuPickGate", hooks::LoadingMenuPickGate),
                siteOf("LoadScreenPick", hooks::LoadScreenPick),
                siteOf("LoadingMenuRenderUI", hooks::LoadingMenuRenderUI),
                siteOf("WorkshopMenuInterpolating", hooks::WorkshopMenuInterpolating),
                siteOf("HUDMessageArenaNextPage", hooks::HUDMessageArenaNextPage),
                siteOf("HUDMessagesQueueRead", hooks::HUDMessagesQueueRead),
                siteOf("MoonBillboardMode", hooks::MoonBillboardMode),
                siteOf("RegisterWindowClass", hooks::RegisterWindowClass),
                siteOf("XAudio2CreateInstance", hooks::XAudio2CreateInstance),
                siteOf("ArchiveIndexFileArchive", hooks::ArchiveIndexFileArchive),
                siteOf("ArchiveRetrieveStreamCheck", hooks::ArchiveRetrieveStreamCheck),
                siteOf("ArchiveRetrieveStreamGet", hooks::ArchiveRetrieveStreamGet),
                siteOf("ArchiveRetrieveStreamName", hooks::ArchiveRetrieveStreamName),
                siteOf("ArchiveRetrieveAsyncCheck", hooks::ArchiveRetrieveAsyncCheck),
                siteOf("ArchiveRetrieveAsyncGet", hooks::ArchiveRetrieveAsyncGet),
                siteOf("ArchiveReplicateDir", hooks::ArchiveReplicateDir),
                siteOf("ArchiveTextureChunks", hooks::ArchiveTextureChunks),
                siteOf("ArchiveTextureStreamData", hooks::ArchiveTextureStreamData),
                siteOf("ArchiveTextureReadDesc", hooks::ArchiveTextureReadDesc),
                siteOf("ArchiveTextureLoad", hooks::ArchiveTextureLoad),
                siteOf("ExternalTextureMountImage", hooks::ExternalTextureMountImage),
            };
        }

        std::vector<Site>& atLoad()
        {
            static std::vector<Site> read;
            return read;
        }

        /**
         * The module a call or jump at a_at leads to, through a mod's trampoline; empty where there is neither.
         */
        std::string leadsTo(const std::uintptr_t a_at)
        {
            const auto opcode = REL::guarded_read<std::uint8_t>(a_at);
            const auto distance = REL::guarded_read<std::int32_t>(a_at + 1);
            if (!opcode || !distance || *opcode != 0xE8 && *opcode != 0xE9) {
                return {};
            }
            auto target = a_at + 5 + static_cast<std::intptr_t>(*distance);
            // jmp [rip + n], as a trampoline has it
            if (const auto jump = REL::guarded_read<std::uint16_t>(target); jump && *jump == 0x25FF) {
                const auto to = REL::guarded_read<std::int32_t>(target + 2);
                target = to ? REL::guarded_read<std::uintptr_t>(target + 6 + static_cast<std::intptr_t>(*to)).value_or(0) : 0;
            }
            return d_common::moduleOf(reinterpret_cast<const void*>(target));
        }

        /**
         * Whether the test before LoadingMenuPickGate's jump is the one of the game's flag, by its bytes: cmp byte [rip + n], a register
         * that is 0. The tests around it jump with the same instruction, but compare a member.
         */
        bool pickGateTestsFlag()
        {
            const auto at = RE::HookSites::LoadingMenuPickGate.address();
            const auto test = REL::guarded_read<std::array<std::uint8_t, 3>>(at - 7);
            // the REX prefix gives the register: 40 or 44, then 38 and a mod/rm of [rip + n]
            return test && ((*test)[0] & 0xF0) == 0x40 && (*test)[1] == 0x38 && ((*test)[2] & 0xC7) == 0x05;
        }

        Step readSites(Context& ctx)
        {
            if (!pickGateTestsFlag()) {
                return Step::fail("LoadingMenuPickGate isn't behind the test of the game's flag");
            }
            const auto now = sites();
            int own = 0;
            int hooked = 0;
            int patched = 0;
            for (std::size_t i = 0; i < now.size(); ++i) {
                const auto& site = now[i];
                const std::string name(site.name);
                if (!site.address) {
                    ctx.note(name, "not on this version");
                    continue;
                }
                if (site.own || i < atLoad().size() && atLoad()[i].own) {
                    ctx.note(name, site.own ? "the game's own code" : "the game's own code at plugin load, changed since: " + leadsTo(site.address));
                    ++own;
                } else if (const auto module = leadsTo(site.address); !module.empty() && module != "game") {
                    ctx.note(name, "hooked by " + module);
                    ++hooked;
                } else {
                    std::string bytes;
                    for (std::uintptr_t at = site.address; at < site.address + 8; ++at) {
                        bytes += std::format("{:02X}", REL::guarded_read<std::uint8_t>(at).value_or(0));
                    }
                    ctx.note(name, "not judged: a mod wrote over it in place before the bench was loaded, now " + bytes);
                    ++patched;
                }
            }
            const auto counts = std::format("{} sites have the game's own code, {} are hooked by a mod, {} are written over in place", own, hooked, patched);
            // mods write over single sites; when more differ than not, the places are wrong
            return own > patched ? Step::pass(counts) : Step::fail(counts);
        }
    }

    REBENCH_PROBE("R33b", "hook-sites", Safety::Safe,
        {
            .kind = Kind::Load,
            .description = "the round's hook sites: the code FO4-CommonLib expects there, at plugin load or now",
            .atLoad =
                [] {
                    atLoad() = sites();
                },
        },
        readSites);
}
