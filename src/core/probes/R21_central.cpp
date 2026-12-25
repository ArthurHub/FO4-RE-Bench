// Round 21 (r21), central: a binding that reached other code than its name says, judged by the change it makes to what
// the engine keeps: the loose mod map.

#include <format>

#include "core/probe/Probe.h"

namespace re_bench::probe::r21_central
{
    namespace
    {
        // ---- central-loose-mod: a mod without a loose item gets one, then loses it again

        Step looseModStep(Context& ctx)
        {
            namespace attachment = RE::BGSMod::Attachment;
            auto* data = RE::TESDataHandler::GetSingleton();
            const auto& loose = attachment::GetAllLooseMods();
            attachment::Mod* mod = nullptr;
            for (auto* each : data->GetFormArray<attachment::Mod>()) {
                if (each && !loose.contains(each)) {
                    mod = each;
                    break;
                }
            }
            const auto& items = data->GetFormArray<RE::TESObjectMISC>();
            if (!mod || items.empty() || !items[0]) {
                return Step::skip("every mod has a loose item");
            }
            const auto before = loose.size();
            mod->SetLooseMod(items[0]);
            const auto entry = loose.find(mod);
            const bool added = entry != loose.end() && entry->second == items[0] && loose.size() == before + 1;
            mod->SetLooseMod(nullptr);
            const bool removed = !loose.contains(mod) && loose.size() == before;
            ctx.note("mod", std::format("{:08X}, item {:08X}, {} entries", mod->GetFormID(), items[0]->GetFormID(), before));
            if (!added) {
                return Step::fail("the map has no entry for the mod after SetLooseMod(item)");
            }
            return removed ? Step::pass() : Step::fail("the map kept the mod after SetLooseMod(null)");
        }

        // ---- central-enable-collision: off and on again on an object of the player's cell

        Step enableCollisionStep(Context& ctx)
        {
            constexpr std::uint32_t NO_COLLISION = 1u << 14;
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            if (!cell) {
                return Step::skip("the player is in no cell");
            }
            std::uint32_t tried = 0;
            for (const auto& reference : cell->references) {
                auto* root = reference ? reference->Get3D() : nullptr;
                auto* collision = root ? RE::bhkNPCollisionObject::GetbhkNPCollisionObject(root) : nullptr;
                if (!collision) {
                    continue;
                }
                const auto before = collision->GetCollisionFilterInfo();
                if (before == 0xFFFFFFFF || (before & NO_COLLISION)) {
                    continue;
                }
                ++tried;
                if (!RE::bhkWorld::EnableCollision(root, false, false, false)) {
                    // its own collision object lacks flag 0x2: the engine leaves it, and so must the filter be
                    if (collision->GetCollisionFilterInfo() != before) {
                        return Step::fail(std::format("{:08X}: refused, but its filter changed", reference->GetFormID()));
                    }
                    continue;
                }
                const auto off = collision->GetCollisionFilterInfo();
                const bool result = RE::bhkWorld::EnableCollision(root, true, false, false);
                const auto on = collision->GetCollisionFilterInfo();
                ctx.note("filter", std::format("{:08X}: {:08X} before, {:08X} off, {:08X} on, after {} tries", reference->GetFormID(), before, off, on, tried));
                return result && off == (before | NO_COLLISION) && on == before ? Step::pass() : Step::fail("bit 14 of the filter didn't follow the calls");
            }
            return Step::skip(std::format("none of the cell's references took it, {} tried", tried));
        }
    }

    REBENCH_PROBE("R21", "central-loose-mod", Safety::Mutating,
        { .kind = Kind::Call, .frameBudget = 5, .description = "Mod::SetLooseMod on a mod without a loose item: GetAllLooseMods gains the entry, and loses it with null" },
        looseModStep);

    REBENCH_PROBE("R21", "central-enable-collision", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "bhkWorld::EnableCollision off and on for an object of the player's cell, against bit 14 of its body's filter" },
        enableCollisionStep);
}
