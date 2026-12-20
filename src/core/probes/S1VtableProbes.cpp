// Slice S1: RE/VTABLE_IDs.h against the running game's own RTTI.

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include "REL/Guarded.h"

namespace
{
    using re_bench::probe::Context;
    using re_bench::probe::Step;

    /**
     * The offset of the base class a vtable is for, from the vtable's complete object locator.
     */
    std::optional<std::uint32_t> baseOffset(const std::uintptr_t vtable)
    {
        const auto locator = REL::guarded_read<std::uintptr_t>(vtable - sizeof(std::uintptr_t));
        const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
        return col ? std::optional{ col->offset } : std::nullopt;
    }

    /**
     * Counts what the entries of the table are in the running game and keeps the first one that isn't its class's vtable.
     */
    struct Checked
    {
        int vtables = 0;
        int withoutId = 0;
        std::string lacking;
        std::string problem;

        /**
         * Checks one class's entry: each ID is at a vtable of that class by RTTI, the first one's base is at 0 and the
         * others' follow in order. An ID of 0 isn't resolved, since that stops the plugin. `decorated` is the start of
         * the class's RTTI name.
         */
        template <class T, std::size_t N>
        void entry(const std::string_view decorated, const std::array<T, N>& ids)
        {
            std::int64_t last = -1;
            for (std::size_t i = 0; i < N && problem.empty(); ++i) {
                if (ids[i].id() == 0) {
                    ++withoutId;
                    lacking += std::format("{}{}[{}]", lacking.empty() ? "" : ", ", decorated, i);
                    continue;
                }
                const std::uintptr_t vtable = ids[i].address();
                const auto name = re_bench::re::rttiName(&vtable);
                const auto offset = baseOffset(vtable);
                if (!name || !offset) {
                    problem = std::format("{}[{}]: ID {} is at no vtable", decorated, i, ids[i].id());
                } else if (!name->decorated.starts_with(decorated)) {
                    problem = std::format("{}[{}]: ID {} is the vtable of {}", decorated, i, ids[i].id(), name->decorated);
                } else if (*offset <= last || (i == 0 && *offset != 0)) {
                    problem = std::format("{}[{}]: ID {} is for the base at {:#x}, after {:#x}", decorated, i, ids[i].id(), *offset, last);
                } else {
                    last = *offset;
                    ++vtables;
                }
            }
        }
    };

    Step checkVtableIds(Context& ctx)
    {
        namespace VTABLE = RE::VTABLE;
        Checked checked;

        // one ID for every runtime, with one vtable and with many
        checked.entry(".?AVPlayerCharacter@@", VTABLE::PlayerCharacter);
        checked.entry(".?AVActor@@", VTABLE::Actor);
        checked.entry(".?AVTESObjectREFR@@", VTABLE::TESObjectREFR);
        checked.entry(".?AVTESNPC@@", VTABLE::TESNPC);
        checked.entry(".?AVTESObjectWEAP@@", VTABLE::TESObjectWEAP);
        checked.entry(".?AVMainMenu@@", VTABLE::MainMenu);
        checked.entry(".?AVHUDMenu@@", VTABLE::HUDMenu);
        checked.entry(".?AVCursorMenu@@", VTABLE::CursorMenu);
        checked.entry(".?AVBSImagespaceShader@@", VTABLE::BSImagespaceShader);
        checked.entry(".?AVUI@@", VTABLE::UI);
        checked.entry(".?AVNiAlphaProperty@@", VTABLE::NiAlphaProperty);
        checked.entry(".?AVNiNode@@", VTABLE::NiNode);
        checked.entry(".?AVBSFadeNode@@", VTABLE::BSFadeNode);
        checked.entry(".?AVbhkWorld@@", VTABLE::bhkWorld);

        // 1.10.984 has its own ID, and 1.11.x another
        checked.entry(".?AVMainStatusHandler@?A0x", VTABLE::__MainStatusHandler);
        checked.entry(".?AV?$BSAsyncRequest@V?$function@", VTABLE::BSPlatform__BSAsyncRequest_std__function_void__);
        checked.entry(".?AVSysAlloc@Scaleform@@", VTABLE::Scaleform__SysAlloc);

        // the vtables of their event sinks have another ID on 1.11.x than on the other runtimes
        checked.entry(".?AVPlayerControls@@", VTABLE::PlayerControls);
#ifndef ENABLE_FALLOUT_VR
        // the VR Address Library lacks the last one's ID, and resolving it would stop the game
        checked.entry(".?AVVATS@@", VTABLE::VATS);
#endif

        // 1.10.984's and 1.11.x's Address Libraries have no ID for these
        checked.entry(".?AVNiProperty@@", VTABLE::NiProperty);
        checked.entry(".?AVBSTextureSet@@", VTABLE::BSTextureSet);
        checked.entry(".?AVTESCameraState@@", VTABLE::TESCameraState);
        checked.entry(".?AVPlayerInputHandler@@", VTABLE::PlayerInputHandler);
        checked.entry(".?AVHeldStateHandler@@", VTABLE::HeldStateHandler);
        checked.entry(".?AVStream@BSResource@@", VTABLE::BSResource__Stream);
        checked.entry(".?AVImageSpaceEffectOption@@", VTABLE::ImageSpaceEffectOption);
        checked.entry(".?AVBridgeI@Property@BGSMod@@", VTABLE::BGSMod__Property__BridgeI);

        ctx.note("vtables", std::to_string(checked.vtables));
        ctx.note("no ID on this runtime", std::format("{}: {}", checked.withoutId, checked.lacking));
        if (!checked.problem.empty()) {
            return Step::fail(checked.problem);
        }
        return Step::pass(std::format("{} vtables are their class's, {} entries have no ID here", checked.vtables, checked.withoutId));
    }
}

namespace re_bench::probe
{
    // the compiler's RTTI in the running game names the class and the base each vtable is for, whatever the table says
    REBENCH_PROBE("S1", "vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "A spread of RE::VTABLE's entries, corrected ones among them: each ID is its class's vtable by RTTI, its bases in order",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });
}
