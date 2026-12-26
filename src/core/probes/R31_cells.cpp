// The engine's map from editor IDs to forms, and the cells it gives back.

#include <Windows.h>

#include <cstdint>
#include <filesystem>
#include <format>
#include <string>

#include "RE/Bethesda/TESForms.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r31_cells
{
    namespace
    {
        using namespace d_common;

        /**
         * The file name of the module an address is in.
         */
        std::string moduleOf(const std::uintptr_t a_address)
        {
            HMODULE module = nullptr;
            wchar_t path[MAX_PATH]{};
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(a_address), &module) ||
                !GetModuleFileNameW(module, path, MAX_PATH)) {
                return "no module";
            }
            return std::filesystem::path(path).filename().string();
        }

        /**
         * Looks an exterior cell up by its editor ID. The game keeps no exterior cell in that map; a mod that adds every form's editor
         * ID puts them in, and nobody takes one out when the engine frees the cell. `coc` then loads freed memory.
         */
        Step cellByName(Context& ctx)
        {
            constexpr std::size_t SET_FORM_EDITOR_ID = 0x3B;
            const REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE::TESObjectCELL[0] };
            ctx.note("TESObjectCELL::SetFormEditorID", moduleOf(reinterpret_cast<const std::uintptr_t*>(vtable.address())[SET_FORM_EDITOR_ID]));
            const auto* form = RE::TESForm::GetFormByEditorID("SanctuaryExt");
            if (!form) {
                return Step::pass("the map has no SanctuaryExt: coc makes the cell from the plugin");
            }
            const auto name = className(form);
            ctx.note("SanctuaryExt", std::format("{:p}, {}", static_cast<const void*>(form), name));
            return name == "TESObjectCELL" ? Step::pass("the map has the cell, alive") : Step::fail("the map gives a freed cell: coc SanctuaryExt would load it");
        }

        REBENCH_PROBE("R31", "cell-by-name", Safety::Safe,
            {
                .kind = Kind::Read,
                .needs = { "world" },
                .frameBudget = 10,
                .byName = true,
                .description = "whether the map of editor IDs holds the exterior cell SanctuaryExt, and whether that cell still lives; run it before a coc in a long session",
            },
            cellByName);
    }
}
