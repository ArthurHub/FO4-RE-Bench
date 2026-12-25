// Round 16b (r16b), part leads: the bindings r15a's leads carried (port/r16b/leads/notes.md). InterfaceStrings::QPipboyMenu
// against the interned menu name; BSPreCulledObjects::SetWantEnabled against the engine's own flag byte (a data ID, not
// QWantEnabled's code); ImageSpaceEffectVatsTarget's UpdateParams slot on the live effect, found by RTTI.

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

namespace re_bench::probe
{
    namespace
    {
        /**
         * QPipboyMenu returns the same static on each call, and it is the interned "PipboyMenu": equal to a
         * BSFixedString made from PipboyMenu::MENU_NAME, with the same pool entry.
         */
        Step l16b_pipboyString_step(Context& ctx)
        {
            const RE::BSFixedString& first = RE::InterfaceStrings::QPipboyMenu();
            const RE::BSFixedString& second = RE::InterfaceStrings::QPipboyMenu();
            const RE::BSFixedString made{ RE::PipboyMenu::MENU_NAME };
            const char* text = first.c_str();
            ctx.note("QPipboyMenu",
                std::format("{} at {:X}; made {:X}", text ? text : "null", reinterpret_cast<std::uintptr_t>(text), reinterpret_cast<std::uintptr_t>(made.c_str())));
            if (&first != &second) {
                return Step::fail("QPipboyMenu returned two different objects");
            }
            if (!text || std::string_view{ text } != RE::PipboyMenu::MENU_NAME) {
                return Step::fail("QPipboyMenu isn't \"PipboyMenu\"");
            }
            if (text != made.c_str()) {
                return Step::fail("QPipboyMenu's string isn't the pool's \"PipboyMenu\"");
            }
            return Step::pass("QPipboyMenu is the interned \"PipboyMenu\", the same static each call");
        }

        /**
         * SetWantEnabled moves the engine's own flag byte (og 493183, ng/ae 2712638: the byte QWantEnabled reads) to each
         * value and back; QWantEnabled agrees each time. Leaves the flag as it found it.
         */
        Step l16b_preCulledWant_step(Context& ctx)
        {
            static REL::Relocation<const bool*> flag{ REL::RelocationID(493183, 2712638) };
            const bool was = *flag;
            RE::BSPreCulledObjects::SetWantEnabled(!was);
            const bool flipped = *flag;
            const bool flippedQ = RE::BSPreCulledObjects::QWantEnabled();
            RE::BSPreCulledObjects::SetWantEnabled(was);
            const bool back = *flag;
            const bool backQ = RE::BSPreCulledObjects::QWantEnabled();
            ctx.note("flag", std::format("{} -> {} (QWantEnabled {}) -> {} (QWantEnabled {})", was, flipped, flippedQ, back, backQ));
            if (flipped == was || back != was) {
                return Step::fail("the flag byte doesn't follow SetWantEnabled");
            }
            if (flippedQ != flipped || backQ != back) {
                return Step::fail("QWantEnabled disagrees with the flag byte");
            }
            return Step::pass("SetWantEnabled sets the flag byte QWantEnabled reads, both ways");
        }

        /**
         * The image-space manager's VATS target effect, found by RTTI in its effect list: slot 09 of its vtable is the
         * PDB's ImageSpaceEffectVatsTarget::UpdateParams (og 1042583, ng/ae 2317983, VR 0x282D460), and the vtable is
         * VTABLE::ImageSpaceEffectVatsTarget's.
         */
        Step l16b_vatsTargetSlot_step(Context& ctx)
        {
            auto* manager = RE::ImageSpaceManager::GetSingleton();
            if (!manager) {
                return Step::fail("no image-space manager");
            }
            const void* found = nullptr;
            using Size = decltype(manager->effectList.size());
            Size index = 0;
            for (Size i = 0; i < manager->effectList.size(); ++i) {
                const auto* effect = manager->effectList[i];
                const auto name = effect ? re::rttiName(effect) : std::nullopt;
                if (name && name->name == "ImageSpaceEffectVatsTarget") {
                    found = effect;
                    index = i;
                    break;
                }
            }
            if (!found) {
                return Step::fail(std::format("no ImageSpaceEffectVatsTarget among the manager's {} effects", manager->effectList.size()));
            }
            const auto vtable = *static_cast<const std::uintptr_t*>(found);
            const auto expectedTable = REL::Relocation<std::uintptr_t>{ RE::VTABLE::ImageSpaceEffectVatsTarget[0] }.address();
            const auto slot = reinterpret_cast<const std::uintptr_t*>(vtable)[9];
            const auto expected = REL::Relocation<std::uintptr_t>{ REL::VariantID(1042583, 2317983, 0x282D460) }.address();
            ctx.note("effect", std::format("index {}, vtable {:X} (VTABLE {:X}), slot 09 {:X}, expected {:X}", index, vtable, expectedTable, slot, expected));
            if (vtable != expectedTable) {
                return Step::fail("the live effect's vtable isn't VTABLE::ImageSpaceEffectVatsTarget");
            }
            if (slot != expected) {
                return Step::fail("slot 09 isn't ImageSpaceEffectVatsTarget::UpdateParams");
            }
            return Step::pass("the live VATS target effect's slot 09 is its own UpdateParams");
        }
    }

    REBENCH_PROBE("R16b", "leads-pipboy-string", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "InterfaceStrings::QPipboyMenu is the interned \"PipboyMenu\"",
        },
        l16b_pipboyString_step);

    REBENCH_PROBE("R16b", "leads-precull-want", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "BSPreCulledObjects::SetWantEnabled moves the engine's flag byte both ways, QWantEnabled agreeing",
        },
        l16b_preCulledWant_step);

    REBENCH_PROBE("R16b", "leads-vats-target-slot", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 3,
            .description = "the live ImageSpaceEffectVatsTarget's slot 09 is its own UpdateParams",
        },
        l16b_vatsTargetSlot_step);
}
