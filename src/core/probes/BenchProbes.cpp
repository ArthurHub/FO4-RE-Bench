// The bench's own probes: they prove the probe model and the RTTI reader on each runtime, not a ported item.

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    // PlayerCharacter::GetSingleton() (FO4-CommonLib, RelocationID 303410 / 2698073, the global Main_CreatePlayerCharacter
    // sets) resolves to the player: its RTTI, read from the vtable's complete object locator and not through the binding,
    // names PlayerCharacter; it is form 0x14 and what the constructor's own global (412034 / 2690919 / 4798212) holds; and
    // the next frame it is the same object (a two-step probe)
    REBENCH_PROBE("bench", "player-singleton-rtti", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "PlayerCharacter::GetSingleton() is an object whose RTTI names PlayerCharacter, the same object a frame later",
        },
        [](Context& ctx) -> Step {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            auto& first = ctx.state<std::uintptr_t>();

            if (ctx.step() == 0) {
                if (!player) {
                    return Step::fail("GetSingleton() returned null");
                }
                const auto rtti = re::rttiName(player);
                if (!rtti) {
                    return Step::fail("no RTTI behind the singleton's vtable: not a polymorphic object");
                }
                ctx.note("rtti", rtti->decorated);
                if (rtti->name != "PlayerCharacter") {
                    return Step::fail(std::format("the singleton's RTTI names {}, not PlayerCharacter", rtti->name));
                }
                const auto* form = RE::TESForm::GetFormByID(0x14);
                const REL::Relocation<RE::PlayerCharacter**> constructed{ REL::RelocationID(412034, 2690919, 412034, 4798212) };
                ctx.note("form 0x14 / constructor's global", std::format("{} / {}", form == player, *constructed == player));
                if (form != player || *constructed != player) {
                    return Step::fail("the singleton isn't form 0x14 or the constructor's global's player");
                }
                first = reinterpret_cast<std::uintptr_t>(player);
                return Step::next();
            }

            if (reinterpret_cast<std::uintptr_t>(player) != first) {
                return Step::fail("GetSingleton() returned another object a frame later");
            }
            return Step::pass("PlayerCharacter, the same object a frame later");
        });
}
