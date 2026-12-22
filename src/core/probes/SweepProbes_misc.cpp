// The VR: checked sweep, area misc: ExtraDataList setters on a list of the probe's own, each extra read back by its
// RTTI and its field.

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_misc
{
    namespace
    {
        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        /**
         * The engine's own lists keep a pointer to the place of the last node's link at +0x10 (the constructor, VR
         * 0x81360, points it at the head at +0x08): following the links from the head ends at that place.
         */
        std::optional<std::string> checkEngineList(const RE::ExtraDataList* a_list, const std::string_view a_whose)
        {
            if (!a_list) {
                return std::nullopt;
            }
            const auto base = reinterpret_cast<std::uintptr_t>(a_list);
            const auto tail = *reinterpret_cast<const std::uintptr_t*>(base + 0x10);
            std::uintptr_t link = base + 0x08;
            for (int i = 0; i < 4096 && *reinterpret_cast<const std::uintptr_t*>(link); ++i) {
                // a BSExtraData's next is at +0x08
                link = *reinterpret_cast<const std::uintptr_t*>(link) + 0x08;
            }
            if (link != tail) {
                return std::format("{} extra list's tail pointer isn't the place of its last link", a_whose);
            }
            return std::nullopt;
        }

        /**
         * A list made by ExtraDataList's constructor, before anything is added: no extras, the tail at its own head,
         * no presence bits and an unlocked lock, as the engine's own empty lists are.
         */
        std::optional<std::string> checkFresh(const RE::ExtraDataList& a_list)
        {
            const auto base = reinterpret_cast<std::uintptr_t>(&a_list);
            const auto word = [&](const std::size_t a_offset) {
                return *reinterpret_cast<const std::uintptr_t*>(base + a_offset);
            };
            if (word(0x08) != 0 || word(0x10) != base + 0x08 || word(0x18) != 0 || word(0x20) != 0) {
                return std::format("the new list's head {:X}, tail {:X} (its head is {:X}), presence {:X}, lock {:X}", word(0x08), word(0x10), base + 0x08, word(0x18), word(0x20));
            }
            return checkEngineList(&a_list, "the new");
        }

        Step checkExtraSetters(Context& ctx)
        {
            auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            if (!cell) {
                return Step::fail("the player has no cell");
            }
            // ExtraCount's count and ExtraPersistentCell's cell are at 0x18 (VR constructors 0xB92A0, 0xB9AE0)
            const RE::BSTSmartPointer<RE::ExtraDataList> list(new RE::ExtraDataList());
            if (const auto wrong = checkFresh(*list)) {
                return Step::fail(*wrong);
            }
            if (const auto wrong = checkEngineList(RE::PlayerCharacter::GetSingleton()->extraList.get(), "the player's")) {
                return Step::fail(*wrong);
            }
            list->SetCount(5);
            const auto* count = list->GetByType(RE::EXTRA_DATA_TYPE::kCount);
            list->SetPersistentCell(cell);
            const auto* persistent = list->GetByType(RE::EXTRA_DATA_TYPE::kPersistentCell);
            ctx.note("extras", std::format("{}, {}", className(count), className(persistent)));
            if (className(count) != "ExtraCount" || static_cast<const RE::ExtraCount*>(count)->count != 5) {
                return Step::fail("SetCount(5) made no ExtraCount of 5");
            }
            if (className(persistent) != "ExtraPersistentCell" || static_cast<const RE::ExtraPersistentCell*>(persistent)->persistentCell != cell) {
                return Step::fail("SetPersistentCell made no ExtraPersistentCell of the player's cell");
            }
            // a count of 1 takes the extra away (VR 0x87BF6 compares with 1)
            list->SetCount(1);
            if (list->GetByType(RE::EXTRA_DATA_TYPE::kCount)) {
                return Step::fail("SetCount(1) left an ExtraCount");
            }
            if (const auto wrong = checkEngineList(list.get(), "the new list after its extras")) {
                return Step::fail(*wrong);
            }
            return Step::pass();
        }
    }

    // The count and persistent cell of a list of the probe's own
    REBENCH_PROBE("Sweep", "extra-list-setters", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ExtraDataList's constructor leaves an empty list as the engine keeps one (tail at the head; the player's list by the same rule); SetCount and "
                           "SetPersistentCell on a list of the probe's own make an ExtraCount and an ExtraPersistentCell (RTTI) "
                           "with the value; SetCount(1) takes the count away",
        },
        checkExtraSetters);
}
