// Round 16a (R16a), group workshop: the power grid's six functions R13/ui-ws-power left checked (called on items of the
// probe's own once their 3D and collision are in, and watched while workshop mode's own grab and drop runs them), the
// IsGodMode call sites Daytripper 4 rewrites (its known patch code, live), and VRHookSites' equip sound, one-hand restore
// and equip-slot sites, each run on a gun of the probe's own with a watch at the site.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/game/Equipping.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

// Windows.h (through CommonUtils.h) defines near and far as empty macros: NiFrustum has members of those names.
#undef near
#undef far

namespace re_bench::probe::r16a_workshop
{
    namespace
    {
        using namespace d_common;
        namespace game = f4cf::game;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "none";
        }

        /**
         * Whether a_size bytes at a_at are committed memory the process can read.
         */
        bool readable(const std::uintptr_t a_at, const std::size_t a_size)
        {
            MEMORY_BASIC_INFORMATION info{};
            if (!a_at || VirtualQuery(reinterpret_cast<LPCVOID>(a_at), &info, sizeof(info)) != sizeof(info)) {
                return false;
            }
            const auto end = reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize;
            return info.State == MEM_COMMIT && (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0 && a_at + a_size <= end;
        }

        /**
         * The file name of the module an address is in, empty for memory no module owns.
         */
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
         * The texts keepText kept of a_watch's calls from frame a_from on, with each call's frame: up to 4096, where the
         * watch's own record keeps 32 and a busy engine function pushes the probe's calls out of those.
         */
        std::vector<std::pair<std::uint64_t, std::string>> keptSince(const re::Watch& a_watch, const std::uint64_t a_from)
        {
            const std::scoped_lock lock(keptLock());
            std::vector<std::pair<std::uint64_t, std::string>> out;
            const auto kept = keptTexts().find(&a_watch);
            if (kept == keptTexts().end()) {
                return out;
            }
            for (const auto& [key, text] : kept->second.texts) {
                if (std::get<1>(key) >= a_from) {
                    out.emplace_back(std::get<1>(key), text);
                }
            }
            return out;
        }

        // =====================================================================================================================
        // R16a/workshop-godmode-sites: Daytripper 4's IsGodMode and node-file writes, and the sites' callee

        /**
         * Where a branch at a_at leads (E9 rel32, or a trampoline stub's FF 25 [rip+0]), 0 when it is neither.
         */
        std::uintptr_t branchAt(const std::uintptr_t a_at)
        {
            if (!readable(a_at, 14)) {
                return 0;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
            std::int32_t displacement = 0;
            if (code[0] == 0xE9) {
                std::memcpy(&displacement, code + 1, sizeof(displacement));
                return a_at + 5 + displacement;
            }
            if (code[0] == 0xFF && code[1] == 0x25) {
                std::memcpy(&displacement, code + 2, sizeof(displacement));
                std::uintptr_t target = 0;
                if (readable(a_at + 6 + displacement, sizeof(target))) {
                    std::memcpy(&target, reinterpret_cast<const void*>(a_at + 6 + displacement), sizeof(target));
                }
                return target;
            }
            return 0;
        }

        /**
         * Daytripper 4's patch code as its InstallPatch writes it (PatchLib.cpp: the site NOP-filled, write_branch<5> to the
         * code in its trampoline): `mov rax, <its function>; call rax; mov rcx, <the site's end>; jmp rcx`.
         */
        struct DaytripperCode
        {
            std::uintptr_t code = 0;
            std::uintptr_t function = 0;
            std::uintptr_t back = 0;
        };

        std::optional<DaytripperCode> daytripperCode(const std::uintptr_t a_site)
        {
            auto at = a_site;
            for (int hop = 0; hop < 4; ++hop) {
                at = branchAt(at);
                if (!at || !readable(at, 24)) {
                    return std::nullopt;
                }
                const auto* code = reinterpret_cast<const std::uint8_t*>(at);
                if (code[0] == 0x48 && code[1] == 0xB8 && code[10] == 0xFF && code[11] == 0xD0 && code[12] == 0x48 && code[13] == 0xB9 && code[22] == 0xFF && code[23] == 0xE1) {
                    DaytripperCode found{ .code = at };
                    std::memcpy(&found.function, code + 2, sizeof(found.function));
                    std::memcpy(&found.back, code + 14, sizeof(found.back));
                    return found;
                }
            }
            return std::nullopt;
        }

        /**
         * One site read live: the game's own bytes, or Daytripper's patch for exactly this site (the code's return is the
         * site's end, a_span bytes on, its call into Daytripper4.dll, the bytes between the jump and the end NOPs).
         * Answers why not, or nothing.
         */
        std::optional<std::string> readDaytripperSite(Context& ctx, const char* a_name, const std::uintptr_t a_site, const bool a_gameOwn, const std::size_t a_span)
        {
            if (!a_site) {
                ctx.note(a_name, "not on this runtime");
                return std::nullopt;
            }
            if (a_gameOwn) {
                ctx.note(a_name, "the game's own bytes (Daytripper 4 didn't write here in this session)");
                return std::nullopt;
            }
            const auto found = daytripperCode(a_site);
            if (!found) {
                return std::format("{}: neither the game's bytes nor Daytripper 4's patch code behind a branch", a_name);
            }
            const auto module = moduleName(found->function);
            bool nops = true;
            for (std::size_t i = 5; i < a_span; ++i) {
                nops = nops && reinterpret_cast<const std::uint8_t*>(a_site)[i] == 0x90;
            }
            ctx.note(a_name,
                std::format("Daytripper's patch code at {:X}: calls {:X} ({}), returns to site +{:X}, NOPs after the jump {}",
                    found->code,
                    found->function,
                    module.empty() ? "no module" : module,
                    found->back - a_site,
                    nops));
            if (_stricmp(module.c_str(), "Daytripper4.dll") != 0) {
                return std::format("{}: the patch code calls into {}, not Daytripper4.dll", a_name, module.empty() ? "no module" : module);
            }
            if (found->back != a_site + a_span || !nops) {
                return std::format("{}: the patch returns to site +{:X} (the site is {} bytes) or the bytes after its jump aren't NOPs", a_name, found->back - a_site, a_span);
            }
            return std::nullopt;
        }

        Step godModeSitesStep(Context& ctx)
        {
            struct Site
            {
                const char* name;
                const RE::HookSites::CallSite& site;
            };

            const std::array<Site, 4> sites{ {
                { "WorkshopRepairIsGodMode", RE::HookSites::WorkshopRepairIsGodMode },
                { "WorkshopMenuIsGodMode", RE::HookSites::WorkshopMenuIsGodMode },
                { "WorkshopCountIsGodMode", RE::HookSites::WorkshopCountIsGodMode },
                { "WorkshopMenuIsGodModeVR", RE::HookSites::WorkshopMenuIsGodModeVR },
            } };
            // the callee every site names: PlayerCharacter::IsGodMode, which CL binds by the same IDs and a probe tested
            const REL::Relocation<std::uintptr_t> isGodMode{ REL::RelocationID(1032309, 2232986) };
            std::vector<std::optional<std::string>> checks;
            std::size_t byMod = 0;
            for (const auto& [name, site] : sites) {
                const auto at = site.address();
                checks.push_back(readDaytripperSite(ctx, name, at, at && site.Verify(), 5));
                byMod += at && !site.Verify() ? 1 : 0;
                const auto callee = site.callee();
                if (callee != isGodMode.address()) {
                    checks.push_back(std::format("{}: its callee {:X} isn't PlayerCharacter::IsGodMode {:X}", name, callee, isGodMode.address()));
                }
            }
            // the callee called: it answers as the tested binding does
            using IsGodModeFn = bool (*)(RE::PlayerCharacter*);
            const bool viaSite = reinterpret_cast<IsGodModeFn>(RE::HookSites::WorkshopRepairIsGodMode.callee())(&player());
            const bool viaCL = player().IsGodMode();
            ctx.note("PlayerCharacter::IsGodMode", std::format("through the sites' callee {}, through CL's binding {}", viaSite, viaCL));
            if (viaSite != viaCL) {
                checks.push_back("the sites' callee answers otherwise than PlayerCharacter::IsGodMode");
            }
            const auto& patch = RE::HookSites::WorkshopMenuNodeCompiledFile;
            checks.push_back(readDaytripperSite(ctx, "WorkshopMenuNodeCompiledFile", patch.address(), patch.address() && patch.Verify(), patch.size()));
            byMod += patch.address() && !patch.Verify() ? 1 : 0;
            if (const auto why = firstOf(checks)) {
                return Step::fail(*why);
            }
            return Step::pass(std::format("{} of the sites carry Daytripper 4's own patch for exactly that site, the rest the game's bytes; the callee is IsGodMode", byMod));
        }

        // =====================================================================================================================
        // R16a/workshop-power: the six power grid functions, called on the probe's items and watched as the engine calls them

        RE::NiPoint3 ahead(const float a_forward, const float a_right)
        {
            const auto* me = RE::PlayerCharacter::GetSingleton();
            const float heading = me->data.angle.z;
            auto position = me->data.location;
            position.x += std::sin(heading) * a_forward + std::cos(heading) * a_right;
            position.y += std::cos(heading) * a_forward - std::sin(heading) * a_right;
            return position;
        }

        /**
         * The probe's own references, their form IDs shared with the watches' after-checks (which run on the engine's
         * thread and must tell the probe's items from the settlement's).
         */
        struct Owned
        {
            std::vector<RE::ObjectRefHandle> refs;
            std::shared_ptr<std::set<std::uint32_t>> ids = std::make_shared<std::set<std::uint32_t>>();

            RE::NiPointer<RE::TESObjectREFR> place(Context& a_ctx, RE::TESBoundObject& a_object, const RE::NiPoint3& a_position)
            {
                const auto handle = game::placeInWorld(a_object, a_position, player().data.angle.z);
                auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (reference) {
                    a_ctx.ownRef(reference->GetFormID());
                    refs.push_back(handle);
                    ids->insert(reference->GetFormID());
                }
                return reference;
            }

            void destroyAll(Context& a_ctx)
            {
                for (auto& handle : refs) {
                    if (const auto reference = handle.get(); reference && !reference->IsDeleted()) {
                        a_ctx.destroyRef(reference->GetFormID(), [&] {
                            game::deleteReference(*reference);
                        });
                    }
                }
                refs.clear();
            }
        };

        RE::BGSKeyword* workshopItemKeyword()
        {
            for (auto* keyword : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>()) {
                if (keyword && _stricmp(keyword->GetFormEditorID(), "WorkshopItemKeyword") == 0) {
                    return keyword;
                }
            }
            return nullptr;
        }

        float propertyOf(const RE::TESForm& a_form, const RE::ActorValueInfo* a_value)
        {
            const auto* sheet = a_form.As<RE::BGSPropertySheet>();
            if (!sheet || !sheet->properties || !a_value) {
                return 0.0F;
            }
            for (const auto& [form, value] : *sheet->properties) {
                if (form == a_value) {
                    return value.f;
                }
            }
            return 0.0F;
        }

        bool hasKeyword(const RE::TESForm& a_form, const RE::TESForm* a_keyword)
        {
            const auto* keywords = a_form.As<RE::BGSKeywordForm>();
            bool found = false;
            if (keywords && a_keyword) {
                keywords->ForEachKeyword([&](RE::BGSKeyword* a_each) {
                    found = a_each == a_keyword;
                    return found ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
                });
            }
            return found;
        }

        bool hasTerminalLinkKeyword(const RE::TESForm& a_form)
        {
            const auto* keywords = a_form.As<RE::BGSKeywordForm>();
            bool found = false;
            if (keywords) {
                keywords->ForEachKeyword([&](RE::BGSKeyword* a_keyword) {
                    found = std::string_view(a_keyword->GetFormEditorID()).starts_with("LinkTerminal");
                    return found ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
                });
            }
            return found;
        }

        /**
         * The default objects PowerUtils::ItemIsPowerReceiver reads ("CanBePowered", "CanBePoweredAV", "PowerConnection"),
         * as R13/ui-ws-power binds them.
         */
        template <class T>
        T* receiverDefault(const int a_which)
        {
            static const REL::Relocation<T**> canBePowered{ REL::VariantID(829709, 2689895, 0x5941720, 4797185) };
            static const REL::Relocation<T**> canBePoweredAV{ REL::VariantID(783297, 2689897, 0x5941758, 4797187) };
            static const REL::Relocation<T**> powerConnection{ REL::VariantID(643407, 2689902, 0x5941800, 4797192) };
            return *(a_which == 0 ? canBePowered : a_which == 1 ? canBePoweredAV : powerConnection).get();
        }

        bool receivesPower(const RE::TESForm& a_object)
        {
            const auto* values = RE::ActorValue::GetSingleton();
            auto* canBePowered = receiverDefault<RE::BGSKeyword>(0);
            auto* canBePoweredAV = receiverDefault<RE::ActorValueInfo>(1);
            auto* powerConnection = receiverDefault<RE::BGSKeyword>(2);
            const bool powered = hasKeyword(a_object, canBePowered) || (canBePoweredAV && !common::fEqual(propertyOf(a_object, canBePoweredAV), 0.0F));
            return powered && !hasKeyword(a_object, powerConnection) && common::fEqual(propertyOf(a_object, values->workshopPowerConnection), 0.0F) &&
                   propertyOf(a_object, values->powerRadation) <= 0.0F && common::fEqual(propertyOf(a_object, values->workshopSnapTransmitsPower), 0.0F);
        }

        /**
         * The pieces, by what the engine reads of them (R13/ui-ws-power's picks), and a snap conduit: an item with
         * WorkshopSnapTransmitsPower, whose drop in workshop mode runs CheckSnappedPowerConnections over its connect points.
         */
        struct Pieces
        {
            RE::TESBoundObject* generator = nullptr;
            RE::TESBoundObject* lamp = nullptr;
            RE::TESBoundObject* terminal = nullptr;
            RE::TESBoundObject* radiator = nullptr;
            RE::TESBoundObject* wire = nullptr;
            RE::TESBoundObject* receiver = nullptr;
            RE::TESBoundObject* conduit = nullptr;
        };

        Pieces findPieces()
        {
            Pieces pieces;
            const auto* values = RE::ActorValue::GetSingleton();
            RE::TESBoundObject* anyLamp = nullptr;
            for (auto* recipe : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSConstructibleObject>()) {
                auto* created = recipe ? recipe->GetCreatedItem() : nullptr;
                auto* object = created ? created->As<RE::TESBoundObject>() : nullptr;
                if (!object) {
                    continue;
                }
                if (!pieces.terminal && object->GetFormType() == RE::ENUM_FORM_ID::kTERM) {
                    pieces.terminal = object;
                }
                if (!pieces.generator && propertyOf(*object, values->powerGenerated) > 0.0F) {
                    pieces.generator = object;
                }
                if (!pieces.radiator && propertyOf(*object, values->powerRadation) > 0.0F) {
                    pieces.radiator = object;
                }
                if (!pieces.conduit && propertyOf(*object, values->workshopSnapTransmitsPower) > 0.0F && propertyOf(*object, values->powerGenerated) <= 0.0F) {
                    pieces.conduit = object;
                }
                // a turret needs power too, but its NPC_ record is placed as an Actor: the lamp is a plain reference
                if (propertyOf(*object, values->powerRequired) > 0.0F && object->GetFormType() != RE::ENUM_FORM_ID::kNPC_) {
                    anyLamp = anyLamp ? anyLamp : object;
                    if (!pieces.lamp && hasTerminalLinkKeyword(*object)) {
                        pieces.lamp = object;
                    }
                }
                if (!pieces.receiver && receivesPower(*object)) {
                    pieces.receiver = object;
                }
            }
            pieces.lamp = pieces.lamp ? pieces.lamp : anyLamp;
            static REL::Relocation<RE::Workshop::WorkshopMenuNode*> wireNode{ REL::RelocationID(450339, 2690085, 450339, 4797373) };
            if (auto* form = wireNode->form; form && form->GetFormType() == RE::ENUM_FORM_ID::kBNDS) {
                pieces.wire = form->As<RE::TESBoundObject>();
            }
            if (!pieces.wire) {
                auto& splines = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSBendableSpline>();
                pieces.wire = splines.empty() ? nullptr : splines[0];
            }
            return pieces;
        }

        RE::Workshop::ExtraData* workshopExtra(RE::TESObjectREFR& a_workshop)
        {
            return a_workshop.extraList ? a_workshop.extraList->GetByType<RE::Workshop::ExtraData>() : nullptr;
        }

        /**
         * A BSTScatterTable's entries read raw (capacity at 0C, entries at 28, each a_entry bytes, next pointer last), as
         * R13/ui-ws-power reads the grids' adjacency maps.
         */
        template <class F>
        void forEachEntry(const std::uintptr_t a_table, const std::size_t a_entry, F&& a_each)
        {
            const auto capacity = (std::min)(REL::guarded_read<std::uint32_t>(a_table + 0x0C).value_or(0), 65536u);
            const auto entries = REL::guarded_read<std::uintptr_t>(a_table + 0x28).value_or(0);
            for (std::uint32_t i = 0; entries && i < capacity; ++i) {
                const auto entry = entries + i * a_entry;
                if (REL::guarded_read<std::uintptr_t>(entry + a_entry - 8).value_or(0) != 0) {
                    a_each(entry);
                }
            }
        }

        std::set<std::uint32_t> neighbours(const RE::Workshop::ExtraData& a_extra, const std::uint32_t a_node)
        {
            std::set<std::uint32_t> out;
            for (const auto* grid : a_extra.powerGrid) {
                if (!grid) {
                    continue;
                }
                forEachEntry(reinterpret_cast<std::uintptr_t>(grid), 0x18, [&](const std::uintptr_t a_entry) {
                    if (REL::guarded_read<std::uint32_t>(a_entry).value_or(0) != a_node) {
                        return;
                    }
                    if (const auto set = REL::guarded_read<std::uintptr_t>(a_entry + 8).value_or(0)) {
                        forEachEntry(set, 0x10, [&](const std::uintptr_t a_connection) {
                            out.insert(REL::guarded_read<std::uint32_t>(a_connection).value_or(0));
                        });
                    }
                });
            }
            return out;
        }

        /**
         * Whether the grids connect a and b, directly or through one node between them (a wire).
         */
        bool connected(const RE::Workshop::ExtraData& a_extra, const std::uint32_t a_a, const std::uint32_t a_b)
        {
            const auto fromA = neighbours(a_extra, a_a);
            if (fromA.contains(a_b) || neighbours(a_extra, a_b).contains(a_a)) {
                return true;
            }
            return std::ranges::any_of(fromA, [&](const std::uint32_t a_middle) {
                return neighbours(a_extra, a_middle).contains(a_b);
            });
        }

        /**
         * The targets of a reference's ExtraLinkedRef by form ID (a link kept by form ID or by pointer).
         */
        std::set<std::uint32_t> linkTargets(RE::TESObjectREFR& a_reference)
        {
            std::set<std::uint32_t> targets;
            auto* extra = a_reference.extraList ? a_reference.extraList->GetByType<RE::ExtraLinkedRef>() : nullptr;
            if (!extra) {
                return targets;
            }
            for (const auto& link : extra->linkedRefs) {
                const auto word = REL::guarded_read<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&link) + 8).value_or(0);
                targets.insert((word >> 32) == 0 ? static_cast<std::uint32_t>(word) : link.ref ? link.ref->GetFormID() : 0);
            }
            return targets;
        }

        // the engine's ExtraData::RemoveItem (as R13/ui-ws-power binds it): the probe's items out of the grids before they go
        void removeFromGrids(RE::Workshop::ExtraData& a_extra, RE::TESObjectREFR& a_item)
        {
            using func_t = void (*)(RE::Workshop::ExtraData*, RE::TESObjectREFR*);
            static REL::Relocation<func_t> func{ REL::VariantID(1456203, 2194997, 0x2062D0) };
            func(&a_extra, &a_item);
        }

        // the engine's Workshop::HasActiveEditItem (as R13/ui-ws-mode binds it)
        bool hasActiveEditItem()
        {
            using func_t = bool (*)();
            static REL::Relocation<func_t> func{ REL::VariantID(549397, 2195149, 0x21B0E0) };
            return func();
        }

        /**
         * Answers an open message box with its first button (the workshop tutorial), as R13/ui-ws-power does.
         */
        void answerMessageBox()
        {
            const auto ui = RE::UI::GetSingleton();
            if (!ui->GetMenuOpen<RE::MessageBoxMenu>()) {
                return;
            }
            const auto box = ui->GetMenu<RE::MessageBoxMenu>();
            if (auto* menu = static_cast<RE::MessageBoxMenu*>(box.get()); menu && menu->GetCurrentMessage()) {
                menu->OnButtonPress(0);
            } else {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            }
        }

        bool workshopMenuOpen()
        {
            return RE::UI::GetSingleton()->GetMenuOpen<RE::WorkshopMenu>();
        }

        /**
         * The six watches: function starts (int3 padding before each on all four exes). GetSnappedReference is inlined on
         * 1.10.984 and 1.11.x: no prologue there. Its distance comes in xmm3, which no WatchShape records; the Ints hook
         * calls on first thing, so the float passes through.
         */
        std::vector<re::WatchSpec> powerSpecs()
        {
            static const REL::Relocation<std::uintptr_t> addConnection{ REL::RelocationID(523652, 2194998) };
            static const REL::Relocation<std::uintptr_t> addItem{ REL::VariantID(1030944, 2194996, 0x2061A0) };
            static const REL::Relocation<std::uintptr_t> updateSpline{ REL::RelocationID(1150803, 2195071) };
            static const REL::Relocation<std::uintptr_t> terminalLinks{ REL::RelocationID(608512, 2195102) };
            static const REL::Relocation<std::uintptr_t> movingWireless{ REL::RelocationID(958345, 2195088) };
            std::vector<re::WatchSpec> specs{
                { .binding = "Workshop::ExtraData::AddConnection", .function = addConnection.address(), .prologues = { "48895C2418", "4C894C2420", "4C894C2420", "48895C2418" } },
                { .binding = "Workshop::ExtraData::AddItem", .function = addItem.address(), .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                { .binding = "SplineUtils::UpdateSpline", .function = updateSpline.address(), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                { .binding = "TerminalUtils::EstablishTerminalLinks",
                    .function = terminalLinks.address(),
                    .prologues = { "405556488D6C24D8", "405556488D6C24B8", "405556488D6C24B8", "405556488D6C24D8" } },
                { .binding = "PowerUtils::UpdateMovingWirelessItem",
                    .function = movingWireless.address(),
                    .prologues = { "405553564155", "4055534154", "4055534154", "405553564155" } },
            };
            if (!REL::Module::IsNG()) {
                static const REL::Relocation<std::uintptr_t> snapped{ REL::RelocationID(828312, 0) };
                specs.push_back({ .binding = "Workshop::GetSnappedReference", .function = snapped.address(), .prologues = { "48895C2408", "", "", "48895C2408" } });
            }
            return specs;
        }

        enum PowerWatch : std::size_t
        {
            kAddConnection,
            kAddItem,
            kUpdateSpline,
            kTerminalLinks,
            kMovingWireless,
            kSnapped,
        };

        /**
         * Whether an argument is a reference by its RTTI: a TESObjectREFR, or an Actor (a workshop turret, an engine call
         * on a settler).
         */
        bool isRef(const std::uint64_t a_arg)
        {
            const auto name = className(reinterpret_cast<const void*>(a_arg));
            return name == "TESObjectREFR" || name == "Actor";
        }

        std::uint32_t refId(const std::uint64_t a_arg)
        {
            return isRef(a_arg) ? reinterpret_cast<const RE::TESObjectREFR*>(a_arg)->GetFormID() : 0;
        }

        /**
         * Each watch keeps, per call and on the calling thread, "" for a well-formed call on one of the probe's items,
         * "other" for one on another item, else what is wrong with it (the arguments' classes by RTTI, as CL declares
         * the functions).
         */
        void keepPowerChecks(const std::vector<re::Watch*>& a_watches, const std::shared_ptr<std::set<std::uint32_t>>& a_ids)
        {
            const auto mine = [a_ids](const std::uint64_t a_arg) {
                return a_ids->contains(refId(a_arg));
            };
            const auto isExtra = [](const std::uint64_t a_arg) {
                return className(reinterpret_cast<const void*>(a_arg)) == "Workshop::ExtraData";
            };
            // AddConnection(this, a, b, wire or null)
            keepText(*a_watches[kAddConnection], [=](const re::WatchCall& a_call) -> std::string {
                if (!mine(a_call.args[1]) && !mine(a_call.args[2])) {
                    return "other";
                }
                if (!isExtra(a_call.args[0]) || !isRef(a_call.args[1]) || !isRef(a_call.args[2]) || (a_call.args[3] && !isRef(a_call.args[3]))) {
                    return "this isn't a Workshop::ExtraData, or an end or the wire isn't a reference";
                }
                return "";
            });
            // AddItem(this, item)
            keepText(*a_watches[kAddItem], [=](const re::WatchCall& a_call) -> std::string {
                if (!mine(a_call.args[1])) {
                    return "other";
                }
                return isExtra(a_call.args[0]) ? "" : "this isn't a Workshop::ExtraData";
            });
            // UpdateSpline(context, wire, end 1, link type, end 2, link type): a bool back
            keepText(*a_watches[kUpdateSpline], [=](const re::WatchCall& a_call) -> std::string {
                if (!mine(a_call.args[1])) {
                    return "other";
                }
                if (!isRef(a_call.args[2]) || !isRef(a_call.args[4]) || (a_call.result & 0xFF) > 1) {
                    return std::format("an end isn't a reference, or the result {:#x} isn't a bool", a_call.result & 0xFF);
                }
                return "";
            });
            // EstablishTerminalLinks(item)
            keepText(*a_watches[kTerminalLinks], [=](const re::WatchCall& a_call) -> std::string {
                return mine(a_call.args[0]) ? "" : "other";
            });
            // UpdateMovingWirelessItem(item, workshop data)
            keepText(*a_watches[kMovingWireless], [=](const re::WatchCall& a_call) -> std::string {
                if (!mine(a_call.args[0])) {
                    return "other";
                }
                return isExtra(a_call.args[1]) ? "" : "the second argument isn't a Workshop::ExtraData";
            });
            if (a_watches.size() > kSnapped) {
                // GetSnappedReference(asker, point, world, distance): a point near the asker, the cell's world, a reference
                // other than the asker (or none) back
                keepText(*a_watches[kSnapped], [=](const re::WatchCall& a_call) -> std::string {
                    if (!mine(a_call.args[0])) {
                        return "other";
                    }
                    const auto* asker = reinterpret_cast<const RE::TESObjectREFR*>(a_call.args[0]);
                    const auto x = REL::guarded_read<float>(a_call.args[1]);
                    const auto y = REL::guarded_read<float>(a_call.args[1] + 4);
                    const auto z = REL::guarded_read<float>(a_call.args[1] + 8);
                    if (!x || !y || !z || !std::isfinite(*x) || asker->data.location.GetDistance({ *x, *y, *z }) > 2000.0F) {
                        return "the point isn't a position near the asking item";
                    }
                    auto* cell = asker->GetParentCell();
                    if (!cell || a_call.args[2] != reinterpret_cast<std::uint64_t>(cell->GetbhkWorld())) {
                        return std::format("the world isn't the item's cell's bhkWorld ({})", className(reinterpret_cast<const void*>(a_call.args[2])));
                    }
                    if (a_call.result && (!isRef(a_call.result) || a_call.result == a_call.args[0])) {
                        return "it gave the asking item itself, or no reference";
                    }
                    return a_call.result ? std::format("gave {:08X}", refId(a_call.result)) : "gave none";
                });
            }
        }

        enum Part : std::size_t
        {
            kGenerator,
            kLamp,
            kTerminal,
            kWire1,
            kWire2,
            kRadiator,
            kReceiver,
            kReceiver2,
            kConduit,
            kPartCount,
        };

        struct PowerState
        {
            int phase = 0;
            std::uint32_t since = 0;
            Owned owned;
            Pieces pieces;
            RE::ObjectRefHandle workshop;
            RE::BGSKeyword* keyword = nullptr;
            bool moved = false;
            bool started = false;
            std::optional<RE::NiPoint3> movedFrom;
            bool movedBack = false;
            std::array<RE::ObjectRefHandle, kPartCount> parts{};
            std::vector<re::Watch*> watches;
            std::uint32_t tries = 0;
            // bench frames at the watches' install and at the workshop-mode phase: the kept calls are counted from there
            std::uint64_t startFrame = 0;
            std::uint64_t engineFrom = 0;
            bool modeStarted = false;
            std::uint32_t lastOpen = 0;
            std::vector<std::optional<std::string>> checks;
            std::optional<Step> outcome;
        };

        RE::NiPointer<RE::TESObjectREFR> part(const PowerState& a_state, const Part a_part)
        {
            return a_state.parts[a_part] ? a_state.parts[a_part].get() : RE::NiPointer<RE::TESObjectREFR>();
        }

        /**
         * Whether a placed item is in: its 3D and its collision object (bodies reach the cell's physics world a few
         * frames later; the caller waits on after this).
         */
        /**
         * Whether a_object or a node under it (to depth 4) has a collision object: VR's models keep it on a child.
         */
        bool hasCollision(const RE::NiAVObject* a_object, const int a_depth = 0)
        {
            if (!a_object || a_depth > 4) {
                return false;
            }
            if (a_object->collisionObject) {
                return true;
            }
            const auto* node = const_cast<RE::NiAVObject*>(a_object)->IsNode();
            if (!node) {
                return false;
            }
            for (const auto& child : node->children) {
                if (hasCollision(child.get(), a_depth + 1)) {
                    return true;
                }
            }
            return false;
        }

        bool settled(const RE::TESObjectREFR& a_reference)
        {
            return hasCollision(a_reference.Get3D());
        }

        /**
         * The settlement's workshop with its Workshop::ExtraData, the ways R13/ui-ws-power finds one.
         */
        RE::TESObjectREFR* findWorkshop(Context& a_ctx)
        {
            auto* nearest = RE::Workshop::FindNearestValidWorkshop(player());
            RE::Workshop::StartWorkshopStatus status{};
            auto* nearby = RE::Workshop::FindNearbyWorkshop(status);
            auto* sanctuary = RE::TESForm::GetFormByID<RE::TESObjectREFR>(0x000250FE);
            a_ctx.note("workshop search",
                std::format("FindNearestValidWorkshop {}, FindNearbyWorkshop {}, Sanctuary's {}", formText(nearest), formText(nearby), formText(sanctuary)));
            for (auto* candidate : { nearest, nearby, sanctuary }) {
                if (candidate && workshopExtra(*candidate)) {
                    return candidate;
                }
            }
            return nearest ? nearest : nearby ? nearby : sanctuary;
        }

        /**
         * One wire between two items, the order PlaceCurrentReference's wire branch runs (VR 0x21C7E0): UpdateSpline,
         * ConnectSpline, AddItem, AddConnection, UpdateMovingWirelessItem on both ends. Answers UpdateSpline's result.
         */
        bool attachWire(RE::Workshop::ExtraData& a_extra, RE::TESObjectREFR& a_wire, RE::TESObjectREFR& a_from, RE::TESObjectREFR& a_to)
        {
            RE::Workshop::ContextData context(RE::PlayerCharacter::GetSingleton());
            const bool spline = RE::SplineUtils::UpdateSpline(&context, a_wire, a_to, 0, a_from, 0);
            RE::SplineUtils::ConnectSpline(&a_from, 0, &a_to, 0, &a_wire);
            a_extra.AddItem(a_wire);
            a_extra.AddConnection(a_from, a_to, &a_wire);
            RE::PowerUtils::UpdateMovingWirelessItem(a_from, a_extra);
            RE::PowerUtils::UpdateMovingWirelessItem(a_to, a_extra);
            return spline;
        }

        /**
         * Every watch judged by what its after-check kept: each call on the probe's items well formed; how many came
         * from the engine (frames from the workshop-mode phase on) noted. A watch with no call of the probe's items fails,
         * but GetSnappedReference, which only the engine's drop of the conduit calls, is noted and not judged then.
         */
        void judgePower(Context& ctx, PowerState& a_state, const std::vector<re::WatchSpec>& a_specs)
        {
            for (std::size_t i = 0; i < a_specs.size(); ++i) {
                const auto& watch = *a_state.watches[i];
                if (!watch.written()) {
                    a_state.checks.push_back(std::string(a_specs[i].binding) + ": no hook (" + watch.failure() + ")");
                    continue;
                }
                std::size_t mineCount = 0;
                std::size_t engine = 0;
                std::string seen;
                std::optional<std::string> why;
                for (const auto& [frame, kept] : keptSince(watch, a_state.startFrame)) {
                    if (kept == "other") {
                        continue;
                    }
                    if (!kept.empty() && !kept.starts_with("gave")) {
                        why = why ? why : std::optional<std::string>(std::string(a_specs[i].binding) + ": " + kept);
                        continue;
                    }
                    ++mineCount;
                    engine += frame >= a_state.engineFrom ? 1 : 0;
                    if (kept.starts_with("gave") && seen.size() < 80) {
                        seen += kept + "; ";
                    }
                }
                ctx.note(std::string(a_specs[i].binding),
                    std::format("{} calls in all, {} on the probe's items, {} of those from workshop mode's grab and drop {}", watch.calls(), mineCount, engine, seen));
                if (i == kSnapped && !why && mineCount == 0) {
                    ctx.note("Workshop::GetSnappedReference", "the engine's drop of the conduit didn't ask: not judged");
                    continue;
                }
                a_state.checks.push_back(why ? why : mineCount ? std::nullopt : std::optional<std::string>(std::string(a_specs[i].binding) + ": no call on the probe's items"));
            }
        }

        Step finishPower(Context& ctx, PowerState& a_state)
        {
            if (workshopMenuOpen()) {
                answerMessageBox();
                if ((ctx.frame() - a_state.since) % 60 == 0) {
                    RE::Workshop::RequestExitWorkshop(false);
                }
                if (ctx.frame() - a_state.since < 600) {
                    return Step::next();
                }
            }
            const auto workshop = a_state.workshop ? a_state.workshop.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (auto* extra = workshop ? workshopExtra(*workshop) : nullptr) {
                for (const auto index : { kWire1, kWire2 }) {
                    if (const auto wire = part(a_state, index)) {
                        RE::SplineUtils::DisconnectSpline(*wire);
                    }
                }
                for (const auto& handle : a_state.parts) {
                    if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                        removeFromGrids(*extra, *reference);
                    }
                }
            }
            a_state.parts = {};
            a_state.owned.destroyAll(ctx);
            if (a_state.movedFrom && !a_state.movedBack) {
                for (const auto& [axis, value] : { std::pair{ 'x', a_state.movedFrom->x }, std::pair{ 'y', a_state.movedFrom->y }, std::pair{ 'z', a_state.movedFrom->z } }) {
                    RE::Console::ExecuteCommand(std::format("player.setpos {} {:.1f}", axis, value).c_str());
                }
                a_state.movedBack = true;
                a_state.since = ctx.frame();
                return Step::next();
            }
            if (a_state.movedFrom && ctx.frame() - a_state.since < 120) {
                return Step::next();
            }
            return a_state.outcome.value_or(Step::fail("no outcome"));
        }

        void endPower(Context& ctx, PowerState& a_state, Step a_outcome)
        {
            a_state.outcome = std::move(a_outcome);
            a_state.since = ctx.frame();
        }

        /**
         * Grabs an item of the probe's own in workshop mode and drops it again, as the player's selection and trigger
         * do: SetSelectedEditItem, then UpdateActiveEdit twice (R13/ui-ws-mode's path). A drop the placement check
         * refuses keeps the edit active; the next grab or the exit ends it.
         */
        void grab(const RE::ObjectRefHandle& a_item)
        {
            RE::Workshop::ContextData context(RE::PlayerCharacter::GetSingleton());
            RE::Workshop::SetSelectedEditItem(a_item);
            RE::Workshop::UpdateActiveEdit(context, false);
        }

        void drop()
        {
            RE::Workshop::ContextData context(RE::PlayerCharacter::GetSingleton());
            if (hasActiveEditItem()) {
                RE::Workshop::UpdateActiveEdit(context, false);
            }
        }

        /**
         * HaveSharedPowerGrid on two of the probe's items, either way round, against whether the workshop's grids connect them.
         */
        std::optional<std::string> checkSharedGrid(const RE::Workshop::ExtraData& a_extra, RE::TESObjectREFR& a_first, RE::TESObjectREFR& a_second, const bool a_expected)
        {
            const bool isConnected = connected(a_extra, a_first.GetFormID(), a_second.GetFormID());
            const bool isShared = RE::Workshop::HaveSharedPowerGrid(a_first, a_second);
            const bool isSharedBack = RE::Workshop::HaveSharedPowerGrid(a_second, a_first);
            if (isConnected == a_expected && isShared == a_expected && isSharedBack == a_expected) {
                return std::nullopt;
            }
            return std::format("HaveSharedPowerGrid of {} and {} is {} and {}, the grids connect them {}, expected {}",
                formText(&a_first),
                formText(&a_second),
                isShared,
                isSharedBack,
                isConnected,
                a_expected);
        }

        Step powerStep(Context& ctx)
        {
            auto& state = ctx.state<PowerState>();
            if (state.outcome) {
                return finishPower(ctx, state);
            }
            const auto specs = powerSpecs();
            const auto waited = ctx.frame() - state.since;
            const auto workshop = state.workshop ? state.workshop.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* extra = workshop ? workshopExtra(*workshop) : nullptr;
            const auto advance = [&](const int a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
                return Step::next();
            };
            answerMessageBox();
            switch (state.phase) {
            case 0: {
                auto* found = findWorkshop(ctx);
                // FindNearestValidWorkshop takes a workbench whose buildable area holds the player: go there first
                if (!state.moved && found && !RE::Workshop::FindNearestValidWorkshop(player())) {
                    state.movedFrom = player().data.location;
                    RE::Console::ExecuteCommand(std::format("player.moveto {:08X}", found->GetFormID()).c_str());
                    state.moved = true;
                    return advance(1);
                }
                if (found && !workshopExtra(*found) && !state.started) {
                    // a workbench gets its Workshop::ExtraData from StartWorkshop: in and out of workshop mode once
                    state.workshop = RE::ObjectRefHandle(found);
                    RE::Workshop::StartWorkshop(found);
                    state.started = true;
                    return advance(2);
                }
                state.keyword = workshopItemKeyword();
                state.pieces = findPieces();
                const auto& p = state.pieces;
                ctx.note("pieces",
                    std::format("generator {}, lamp {}, terminal {}, radiator {}, wire {}, receiver {}, conduit {}",
                        formText(p.generator),
                        formText(p.lamp),
                        formText(p.terminal),
                        formText(p.radiator),
                        formText(p.wire),
                        formText(p.receiver),
                        formText(p.conduit)));
                if (!found || !workshopExtra(*found) || !state.keyword) {
                    endPower(ctx, state, Step::fail("no workshop with Workshop::ExtraData near the player, or no WorkshopItemKeyword: run it in a settlement (coc SanctuaryExt)"));
                    return Step::next();
                }
                if (!p.generator || !p.lamp || !p.wire || !p.radiator || !p.receiver) {
                    endPower(ctx, state, Step::fail("no generator, lamp, wire, radiator or wireless receiver among the workshop recipes"));
                    return Step::next();
                }
                state.workshop = RE::ObjectRefHandle(found);
                ctx.note("workshop", formText(found));
                const auto put = [&](const Part a_part, RE::TESBoundObject* a_object, const RE::NiPoint3& a_at) {
                    if (a_object) {
                        if (const auto reference = state.owned.place(ctx, *a_object, a_at)) {
                            reference->SetLinkedRef(found, state.keyword);
                            state.parts[a_part] = RE::ObjectRefHandle(reference.get());
                        }
                    }
                };
                put(kGenerator, p.generator, ahead(300.0F, 0.0F));
                put(kLamp, p.lamp, ahead(300.0F, 250.0F));
                put(kTerminal, p.terminal, ahead(300.0F, 500.0F));
                put(kWire1, p.wire, ahead(300.0F, 0.0F));
                put(kWire2, p.terminal ? p.wire : nullptr, ahead(300.0F, 250.0F));
                put(kRadiator, p.radiator, ahead(300.0F, -600.0F));
                put(kReceiver, p.receiver, ahead(380.0F, -600.0F));
                put(kConduit, p.conduit, ahead(300.0F, -120.0F));
                if (!part(state, kGenerator) || !part(state, kLamp) || !part(state, kWire1) || !part(state, kRadiator) || !part(state, kReceiver)) {
                    endPower(ctx, state, Step::fail("the generator, lamp, wire, radiator or receiver wasn't placed"));
                    return Step::next();
                }
                state.watches = installAll(ctx, specs);
                for (auto* watch : state.watches) {
                    watch->clear();
                }
                keepPowerChecks(state.watches, state.owned.ids);
                state.startFrame = re::frameCount();
                state.engineFrom = ~std::uint64_t{ 0 };
                return advance(4);
            }
            case 1:
                // after the move: the cells around the workshop load before the search runs again
                return waited < 180 ? Step::next() : advance(0);
            case 2:
                // workshop mode opened to make the workshop's data: out again
                if (!workshopMenuOpen() || waited < 30) {
                    if (waited < 500) {
                        return Step::next();
                    }
                    endPower(ctx, state, Step::fail("StartWorkshop opened no WorkshopMenu to make the workshop's data"));
                    return Step::next();
                }
                RE::Workshop::RequestExitWorkshop(false);
                return advance(3);
            case 3:
                if (workshopMenuOpen()) {
                    if (waited % 60 == 59) {
                        RE::Workshop::RequestExitWorkshop(false);
                    }
                    state.lastOpen = ctx.frame();
                    return waited < 600 ? Step::next() : (endPower(ctx, state, Step::fail("WorkshopMenu didn't close")), Step::next());
                }
                return ctx.frame() - state.lastOpen < 60 ? Step::next() : advance(0);
            case 4: {
                // every placed item (the wires have no 3D before UpdateSpline) with its 3D and collision object, then a
                // second for the bodies to reach the cell's physics world: a radiator's AddItem finds receivers by a
                // physics query, which sees no body the world doesn't have yet
                const bool ready = std::ranges::all_of(std::array{ kGenerator, kLamp, kTerminal, kRadiator, kReceiver, kConduit }, [&](const Part a_part) {
                    const auto reference = part(state, a_part);
                    return !state.parts[a_part] || (reference && settled(*reference));
                });
                if (!ready) {
                    if (waited < 400) {
                        return Step::next();
                    }
                    std::string missing;
                    constexpr std::array NAMES{ "generator", "lamp", "terminal", "wire 1", "wire 2", "radiator", "receiver", "receiver 2", "conduit" };
                    for (const auto a_part : { kGenerator, kLamp, kTerminal, kRadiator, kReceiver, kConduit }) {
                        const auto reference = part(state, a_part);
                        if (state.parts[a_part] && !(reference && settled(*reference))) {
                            missing += std::format(" {} ({})", NAMES[a_part], !reference ? "gone" : !reference->Get3D() ? "no 3D" : "no collision object under its root");
                        }
                    }
                    endPower(ctx, state, Step::fail("the probe's items' 3D or collision never loaded:" + missing));
                    return Step::next();
                }
                return advance(5);
            }
            case 5: {
                if (waited < 60 + state.tries * 60) {
                    return Step::next();
                }
                const auto radiator = part(state, kRadiator);
                const auto receiver = part(state, kReceiver);
                if (!extra || !radiator || !receiver) {
                    endPower(ctx, state, Step::fail("the workshop's data or the radiator is gone"));
                    return Step::next();
                }
                // AddItem on the radiator connects each receiver its physics query finds in range
                extra->AddItem(*radiator);
                ++state.tries;
                const bool wireless = connected(*extra, radiator->GetFormID(), receiver->GetFormID());
                if (!wireless && state.tries < 4) {
                    return Step::next();
                }
                ctx.note("AddItem on the radiator", std::format("the receiver connected {} ({} tries)", wireless, state.tries));
                state.checks.push_back(wireless ? std::nullopt : std::optional<std::string>("AddItem on the radiator didn't connect the receiver in its range"));
                const auto generator = part(state, kGenerator);
                const auto lamp = part(state, kLamp);
                state.checks.push_back(checkSharedGrid(*extra, *generator, *lamp, false));
                const bool spline = attachWire(*extra, *part(state, kWire1), *generator, *lamp);
                state.checks.push_back(checkSharedGrid(*extra, *generator, *lamp, true));
                state.checks.push_back(checkSharedGrid(*extra, *generator, *radiator, false));
                ctx.note("HaveSharedPowerGrid", "generator and lamp before the wire and after, generator and radiator");
                auto* params = part(state, kWire1)->extraList ? part(state, kWire1)->extraList->GetByType<RE::ExtraBendableSplineParams>() : nullptr;
                state.checks.push_back(spline && params ? std::nullopt : std::optional<std::string>("UpdateSpline answered false, or the wire has no ExtraBendableSplineParams"));
                state.checks.push_back(
                    connected(*extra, generator->GetFormID(), lamp->GetFormID()) ? std::nullopt : std::optional<std::string>("AddConnection left the generator and lamp apart"));
                if (const auto terminal = part(state, kTerminal); terminal && part(state, kWire2)) {
                    const auto before = linkTargets(*lamp);
                    attachWire(*extra, *part(state, kWire2), *lamp, *terminal);
                    RE::TerminalUtils::EstablishTerminalLinks(*part(state, kWire2));
                    const auto after = linkTargets(*lamp);
                    const bool linked = !before.contains(terminal->GetFormID()) && after.contains(terminal->GetFormID());
                    const bool linkedBack = linkTargets(*terminal).contains(lamp->GetFormID());
                    ctx.note("EstablishTerminalLinks",
                        std::format("the lamp links the terminal {} (before {}), the terminal the lamp {}; LinkTerminal keyword on the lamp {}",
                            after.contains(terminal->GetFormID()),
                            before.contains(terminal->GetFormID()),
                            linkedBack,
                            hasTerminalLinkKeyword(*state.pieces.lamp)));
                    state.checks.push_back(linked || linkedBack || !hasTerminalLinkKeyword(*state.pieces.lamp)
                                               ? std::nullopt
                                               : std::optional<std::string>("EstablishTerminalLinks didn't link the wired lamp and terminal"));
                }
                RE::TerminalUtils::EstablishTerminalLinks(*part(state, kWire1));
                // a second receiver in range after the radiator joined a grid: the radiator's own moving update connects it
                if (const auto second = state.owned.place(ctx, *state.pieces.receiver, ahead(300.0F, -680.0F))) {
                    second->SetLinkedRef(workshop.get(), state.keyword);
                    state.parts[kReceiver2] = RE::ObjectRefHandle(second.get());
                }
                state.tries = 0;
                return advance(6);
            }
            case 6: {
                const auto second = part(state, kReceiver2);
                const auto radiator = part(state, kRadiator);
                if (!second || !radiator || !extra) {
                    state.checks.push_back("the second receiver wasn't placed");
                    return advance(7);
                }
                if (!settled(*second) || waited < 60 + state.tries * 60) {
                    return waited < 600 ? Step::next() : (state.checks.push_back("the second receiver's 3D never loaded"), advance(7));
                }
                const bool before = state.tries == 0 && connected(*extra, radiator->GetFormID(), second->GetFormID());
                RE::PowerUtils::UpdateMovingWirelessItem(*radiator, *extra);
                ++state.tries;
                const bool after = connected(*extra, radiator->GetFormID(), second->GetFormID());
                if (!after && state.tries < 4) {
                    return Step::next();
                }
                ctx.note("UpdateMovingWirelessItem on the radiator", std::format("the second receiver connected before {}, after {} ({} tries)", before, after, state.tries));
                state.checks.push_back(
                    !before && after ? std::nullopt : std::optional<std::string>("UpdateMovingWirelessItem on the radiator didn't connect a receiver placed in its range"));
                return advance(7);
            }
            case 7:
                // workshop mode: the engine's own grab and drop of the probe's items
                if (!state.modeStarted) {
                    state.modeStarted = true;
                    RE::Workshop::StartWorkshop(workshop.get());
                }
                if (!workshopMenuOpen() || waited < 60) {
                    if (waited < 500) {
                        return Step::next();
                    }
                    state.checks.push_back("StartWorkshop opened no WorkshopMenu for the engine's grab and drop");
                    return advance(12);
                }
                state.engineFrom = re::frameCount();
                // the conduit first: its drop runs CheckSnappedPowerConnections, which asks GetSnappedReference
                grab(state.parts[kConduit] ? state.parts[kConduit] : state.parts[kReceiver]);
                return advance(8);
            case 8:
                if (waited < 30) {
                    return Step::next();
                }
                drop();
                return advance(9);
            case 9:
                if (waited < 30) {
                    return Step::next();
                }
                // the receiver: its move and drop run UpdateMovingWirelessItem (and AddConnection to the radiator)
                grab(state.parts[kReceiver]);
                return advance(10);
            case 10:
                if (waited < 30) {
                    return Step::next();
                }
                drop();
                return advance(11);
            case 11:
                if (waited < 30) {
                    return Step::next();
                }
                ctx.note("workshop mode", std::format("an edit still active after the drops {}", hasActiveEditItem()));
                RE::Workshop::RequestExitWorkshop(false);
                return advance(12);
            case 12:
                if (workshopMenuOpen()) {
                    if (waited % 60 == 59) {
                        RE::Workshop::RequestExitWorkshop(false);
                    }
                    state.lastOpen = ctx.frame();
                    if (waited < 600) {
                        return Step::next();
                    }
                    state.checks.push_back("WorkshopMenu didn't close after the grab and drop");
                }
                if (ctx.frame() - state.lastOpen < 30) {
                    return Step::next();
                }
                judgePower(ctx, state, specs);
                if (const auto why = firstOf(state.checks)) {
                    endPower(ctx, state, Step::fail(*why));
                } else {
                    endPower(ctx,
                        state,
                        Step::pass("AddItem, AddConnection, UpdateSpline, EstablishTerminalLinks, UpdateMovingWirelessItem on the probe's items as the grids and links "
                                   "read; every call the watches saw on them well formed, workshop mode's own included"));
                }
                return Step::next();
            default:
                return Step::fail("no such phase");
            }
        }

#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
        // =====================================================================================================================
        // VR's equip sites: a gun of the probe's own

        constexpr auto NONE = static_cast<std::uint32_t>(-1);

        /**
         * Copies of an object the probe added to the player; its end removes them all.
         */
        class Given
        {
        public:
            explicit Given(RE::TESBoundObject& a_object, const std::uint32_t a_count)
                : _object(a_object)
            {
                game::addToInventory(player(), a_object, a_count);
            }

            Given(const Given&) = delete;
            Given& operator=(const Given&) = delete;

            ~Given()
            {
                const auto stacks = game::getInventoryStacks(player(), _object);
                for (auto it = stacks.rbegin(); it != stacks.rend(); ++it) {
                    game::removeStack(player(), *it);
                }
            }

        private:
            RE::TESBoundObject& _object;
        };

        /**
         * A vanilla gun the player has none of (as R13/hooks-equip picks), null when the player has both.
         */
        RE::TESObjectWEAP* freshGun()
        {
            for (const RE::TESFormID id : { 0x4822u, 0x24F55u }) {
                auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                if (weapon && weapon->weaponData.ammo && player().GetInventoryObjectCount(weapon) == 0) {
                    return weapon;
                }
            }
            return nullptr;
        }

        bool holds(const RE::TESObjectWEAP* a_weapon)
        {
            const auto held = game::getHeldWeapon(player());
            return held && held->weapon == a_weapon;
        }

        std::uint32_t weaponState()
        {
            return static_cast<std::uint32_t>(player().GetWeaponState());
        }

        re::WatchSpec siteSpec(const char* a_name, const RE::VRHookSites::CallSite& a_site)
        {
            return { .binding = a_name, .function = a_site.callee(), .site = a_site.address() };
        }

        re::WatchSpec callSpec(const char* a_name, const std::uintptr_t a_siteRva, const std::uintptr_t a_calleeRva)
        {
            const auto base = REL::Module::get().base();
            return { .binding = a_name, .function = base + a_calleeRva, .site = base + a_siteRva };
        }

        // ---------------------------------------------------------------------------------------- workshop-equip-sounds

        using SoundMember = RE::BGSSoundDescriptorForm* RE::TESObjectWEAP::InstanceData::*;

        /**
         * A sound call's verdict, read while it runs: "" for the player's with the gun's a_member sound (its instance's
         * or record's) at the player's position and following the player's 3D, "other" for another actor's.
         */
        void keepSoundCheck(re::Watch& a_watch, RE::TESObjectWEAP* a_gun, SoundMember a_member)
        {
            keepText(a_watch, [a_gun, a_member](const re::WatchCall& a_call) -> std::string {
                auto& me = player();
                if (a_call.args[2] != reinterpret_cast<std::uint64_t>(&me.data.location)) {
                    return "other";
                }
                const auto held = game::getHeldWeapon(me);
                const auto* instance = held && held->weapon == a_gun ? static_cast<const RE::TESObjectWEAP::InstanceData*>(held->instance.get()) : nullptr;
                const auto descriptor = a_call.args[0];
                if (descriptor != reinterpret_cast<std::uint64_t>(a_gun->weaponData.*a_member) &&
                    (!instance || descriptor != reinterpret_cast<std::uint64_t>(instance->*a_member))) {
                    return std::format("the descriptor {:#x} ({}) isn't the gun's", descriptor, className(reinterpret_cast<const void*>(descriptor)));
                }
                return a_call.args[3] == reinterpret_cast<std::uint64_t>(me.Get3D()) ? "" : "it doesn't follow the player's 3D";
            });
        }

        enum SoundWatch : std::size_t
        {
            kEquipSound1,
            kEquipSound2,
            kUnequipSound1,
            kFastEquipSound,
        };

        std::vector<re::WatchSpec> soundSpecs()
        {
            using namespace RE::VRHookSites;
            return { siteSpec("VRHookSites::EquipSound1", EquipSound1),
                siteSpec("VRHookSites::EquipSound2", EquipSound2),
                siteSpec("VRHookSites::UnequipSound1", UnequipSound1),
                siteSpec("VRHookSites::FastEquipSound", FastEquipSound) };
        }

        struct SoundState
        {
            int phase = 0;
            std::uint32_t since = 0;
            std::shared_ptr<Given> gun;
            std::shared_ptr<Given> ammo;
            RE::TESObjectWEAP* weapon = nullptr;
            RE::BGSObjectInstance before{ nullptr, nullptr };
            bool wasDrawn = false;
            std::array<std::uint32_t, 4> engineCalls{};
            // per site: whether the gun (its held instance, else its record) had the site's sound during the probe's calls
            std::array<bool, 4> hadSound{};
            std::optional<Step> outcome;
        };

        /**
         * The first weapon record other than a_gun with the a_member sound, null when none has it.
         */
        RE::BGSSoundDescriptorForm* soundOfAnother(const RE::TESObjectWEAP* a_gun, SoundMember a_member)
        {
            for (auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                if (weapon && weapon != a_gun && weapon->weaponData.*a_member) {
                    return weapon->weaponData.*a_member;
                }
            }
            return nullptr;
        }

        /**
         * Sounds the probe lent the gun (its record's and its held instance's empty fields, from other weapons), so each
         * site's code reaches its sound call; the destructor puts the fields back.
         */
        class LentSounds
        {
        public:
            LentSounds(RE::TESObjectWEAP* a_gun, RE::TESObjectWEAP::InstanceData* a_instance)
            {
                using Data = RE::TESObjectWEAP::InstanceData;
                for (const SoundMember member : { &Data::equipSound, &Data::unEquipSound, &Data::fastEquipSound }) {
                    auto* sound = a_gun->weaponData.*member ? a_gun->weaponData.*member : a_instance && a_instance->*member ? a_instance->*member : soundOfAnother(a_gun, member);
                    lend(a_gun->weaponData.*member, sound);
                    if (a_instance) {
                        lend(a_instance->*member, sound);
                    }
                }
            }

            LentSounds(const LentSounds&) = delete;
            LentSounds& operator=(const LentSounds&) = delete;

            ~LentSounds()
            {
                for (const auto& [field, before] : _lent) {
                    *field = before;
                }
            }

            [[nodiscard]] std::size_t count() const
            {
                return _lent.size();
            }

        private:
            void lend(RE::BGSSoundDescriptorForm*& a_field, RE::BGSSoundDescriptorForm* a_sound)
            {
                if (!a_field && a_sound) {
                    _lent.emplace_back(&a_field, a_field);
                    a_field = a_sound;
                }
            }

            std::vector<std::pair<RE::BGSSoundDescriptorForm**, RE::BGSSoundDescriptorForm*>> _lent;
        };

        /**
         * An animation event handler of the engine's class, called as the animation system calls it: an object whose
         * vtable is the class's (only the vtable is read: neither handler reads its own members), slot 1 ExecuteHandler.
         */
        template <class Handler>
        bool runHandler(const REL::Relocation<std::uintptr_t>& a_vtable, const char* a_event)
        {
            alignas(16) std::array<std::uintptr_t, 2> object{ a_vtable.address(), 0 };
            const RE::BSFixedString payload(a_event);
            return reinterpret_cast<Handler*>(object.data())->ExecuteHandler(player(), payload);
        }

        /**
         * Takes the gun away (sheathed first when the player's weapon wasn't drawn before), gives the player's own
         * weapon back, and answers with the outcome.
         */
        Step finishSounds(Context& ctx, SoundState& a_state)
        {
            if (!a_state.wasDrawn && weaponState() == 3 && a_state.phase != 99) {
                player().DrawWeaponMagicHands(false);
                a_state.phase = 99;
                a_state.since = ctx.frame();
                return Step::next();
            }
            if (a_state.phase == 99 && weaponState() != 0 && ctx.frame() - a_state.since < 120) {
                return Step::next();
            }
            auto* manager = RE::ActorEquipManager::GetSingleton();
            if (a_state.weapon && holds(a_state.weapon)) {
                const RE::BGSObjectInstance instance{ a_state.weapon, nullptr };
                manager->UnequipObject(&player(), &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
            }
            a_state.gun = nullptr;
            a_state.ammo = nullptr;
            a_state.weapon = nullptr;
            if (a_state.before.object && player().GetInventoryObjectCount(static_cast<RE::TESBoundObject*>(a_state.before.object)) > 0) {
                manager->EquipObject(&player(), a_state.before, 0, 1, nullptr, false, false, false, true, false);
            }
            a_state.before = { nullptr, nullptr };
            return a_state.outcome.value_or(Step::fail("no outcome"));
        }

        Step soundsStep(Context& ctx)
        {
            const auto specs = soundSpecs();
            const auto watches = installAll(ctx, specs);
            auto& state = ctx.state<SoundState>();
            if (state.outcome) {
                return finishSounds(ctx, state);
            }
            const auto waited = ctx.frame() - state.since;
            const auto end = [&](Step a_outcome) {
                state.outcome = std::move(a_outcome);
                state.since = ctx.frame();
                return Step::next();
            };
            switch (state.phase) {
            case 0: {
                const auto settledState = weaponState();
                if (settledState != 0 && settledState != 3) {
                    return waited < 120 ? Step::next() : Step::fail("the player's weapon never settled drawn or sheathed");
                }
                state.weapon = freshGun();
                if (!state.weapon) {
                    return Step::fail("no vanilla gun the player has none of");
                }
                state.wasDrawn = settledState == 3;
                if (player().GetInventoryObjectCount(state.weapon->weaponData.ammo) == 0) {
                    state.ammo = std::make_shared<Given>(*state.weapon->weaponData.ammo, 10);
                }
                state.gun = std::make_shared<Given>(*state.weapon, 1);
                state.before = player().GetCurrentWeapon(RE::BGSEquipIndex{ 0 });
                ctx.note("gun", formText(state.weapon));
                for (auto* watch : watches) {
                    watch->clear();
                }
                using Data = RE::TESObjectWEAP::InstanceData;
                keepSoundCheck(*watches[kEquipSound1], state.weapon, &Data::equipSound);
                keepSoundCheck(*watches[kEquipSound2], state.weapon, &Data::equipSound);
                keepSoundCheck(*watches[kUnequipSound1], state.weapon, &Data::unEquipSound);
                keepSoundCheck(*watches[kFastEquipSound], state.weapon, &Data::fastEquipSound);
                RE::ActorEquipManager::GetSingleton()->EquipObject(&player(), RE::BGSObjectInstance(state.weapon, nullptr), 0, 1, nullptr, false, false, true, true, false);
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 1:
                if (!holds(state.weapon) || (weaponState() != 0 && weaponState() != 3)) {
                    return waited < 400 ? Step::next() : end(Step::fail("the gun never got into the player's hand"));
                }
                if (weaponState() == 0) {
                    player().DrawWeaponMagicHands(true);
                }
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            case 2: {
                // drawn: WeaponBeginDrawHandler past its sound reads the weapon state and leaves the camera alone at 3
                if (weaponState() != 3) {
                    return waited < 300 ? Step::next() : end(Step::fail("the gun was never drawn"));
                }
                for (std::size_t i = 0; i < watches.size(); ++i) {
                    state.engineCalls[i] = watches[i]->calls();
                }
                // the sites' code skips the sound call for a sound the gun lacks: lent for these calls, back when the step ends
                const auto lentFor = game::getHeldWeapon(player());
                auto* lentInstance = lentFor ? static_cast<RE::TESObjectWEAP::InstanceData*>(lentFor->instance.get()) : nullptr;
                const LentSounds lent(state.weapon, lentInstance);
                using Data = RE::TESObjectWEAP::InstanceData;
                const auto has = [&](const SoundMember a_member) {
                    return lentInstance ? lentInstance->*a_member != nullptr : state.weapon->weaponData.*a_member != nullptr;
                };
                state.hadSound = { has(&Data::equipSound), has(&Data::equipSound), has(&Data::unEquipSound), has(&Data::fastEquipSound) };
                ctx.note("lent sounds", std::format("{} fields (record and held instance {})", lent.count(), lentInstance != nullptr));
                static const REL::Relocation<std::uintptr_t> fastEquipVtable{ RE::VTABLE::PlayerFastEquipSoundHandler[0] };
                static const REL::Relocation<std::uintptr_t> beginDrawVtable{ RE::VTABLE::WeaponBeginDrawHandler[0] };
                const bool fast = runHandler<RE::PlayerFastEquipSoundHandler>(fastEquipVtable, "PlayerFastEquipSound");
                const bool draw = runHandler<RE::WeaponBeginDrawHandler>(beginDrawVtable, "weaponDraw");
                // the equip and unequip lambdas (0xFF4870, 0xFF4900): (capture {Actor*}, item {form, instance}); no code
                // reaches them in the exe, so the probe runs them as their functor thunks would
                using Lambda = bool (*)(RE::Actor* const*, const RE::BGSObjectInstance*);
                static const REL::Relocation<Lambda> equipLambda{ REL::VariantID(0, 0, 0xFF4870) };
                static const REL::Relocation<Lambda> unequipLambda{ REL::VariantID(0, 0, 0xFF4900) };
                const auto held = game::getHeldWeapon(player());
                const RE::BGSObjectInstance item{ state.weapon, held ? held->instance.get() : nullptr };
                RE::Actor* const actor = &player();
                const bool equipped = equipLambda(&actor, &item);
                const bool unequipped = unequipLambda(&actor, &item);
                ctx.note("called",
                    std::format("PlayerFastEquipSoundHandler {}, WeaponBeginDrawHandler {}, the equip lambda {}, the unequip lambda {}", fast, draw, equipped, unequipped));
                state.phase = 3;
                state.since = ctx.frame();
                return Step::next();
            }
            default:
                break;
            }
            if (waited < 10) {
                return Step::next();
            }
            std::vector<std::optional<std::string>> checks;
            std::size_t judged = 0;
            for (std::size_t i = 0; i < specs.size(); ++i) {
                ctx.note(std::string(specs[i].binding) + " before the probe's calls", std::format("{} engine calls", state.engineCalls[i]));
                if (!state.hadSound[i] && watches[i]->calls() == 0) {
                    ctx.note(std::string(specs[i].binding), "no weapon record has such a sound to lend: the code skips the call");
                    continue;
                }
                bool mine = false;
                checks.push_back(judge(ctx, specs[i], *watches[i], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto kept = keptText(*watches[i], a_call);
                    mine = mine || kept.empty();
                    return kept.empty() || kept == "other" || kept == "(not kept)" ? std::nullopt : std::optional<std::string>(kept);
                }));
                if (!mine) {
                    checks.push_back(std::string(specs[i].binding) + ": no call of the player's with the gun");
                }
                ++judged;
            }
            if (const auto why = firstOf(checks)) {
                return end(Step::fail(*why));
            }
            return end(judged ? Step::pass(std::format("{} sound sites called PlaySoundDescriptor with the gun's sound, the player's position and 3D", judged))
                              : Step::skip("the gun has none of the sounds"));
        }

        // ---------------------------------------------------------------------------------------- workshop-equip-slots

        enum SlotWatch : std::size_t
        {
            kEquipSpellRestore,
            kEquipItemRestore,
            kUnequipSpellRestore,
            kUnequipItemRestore,
            kUnequipStackGetSlot,
            kGetItemsInSlot,
            kGetEquipIndex,
        };

        /**
         * The restore sites, UnequipStackGetSlot, and two calls EquipItemGetSlot's virtual call's result reaches in
         * Equip<object> (AIProcess::GetItemsInSlot at 0xE72F10, rdx; TESObjectREFR::GetEquipIndex at 0xE73022, r8).
         */
        std::vector<re::WatchSpec> slotSpecs()
        {
            using namespace RE::VRHookSites;
            return {
                siteSpec("VRHookSites::EquipSpellRestoreOneHand", EquipSpellRestoreOneHand),
                siteSpec("VRHookSites::EquipItemRestoreOneHand", EquipItemRestoreOneHand),
                siteSpec("VRHookSites::UnequipSpellRestoreOneHand", UnequipSpellRestoreOneHand),
                siteSpec("VRHookSites::UnequipItemRestoreOneHand", UnequipItemRestoreOneHand),
                siteSpec("VRHookSites::UnequipStackGetSlot", UnequipStackGetSlot),
                callSpec("VRHookSites::EquipItemGetSlot: GetItemsInSlot", 0xE72F10, 0xE804F0),
                callSpec("VRHookSites::EquipItemGetSlot: GetEquipIndex", 0xE73022, 0x3E6840),
            };
        }

        constexpr std::uint32_t ITEM_SLOT_FLAG = 1u << 2;

        bool isItemSlot(const RE::BGSEquipSlot* a_slot)
        {
            return a_slot && (a_slot->flags & ITEM_SLOT_FLAG) != 0;
        }

        struct SlotState
        {
            int phase = 0;
            std::uint32_t since = 0;
            std::shared_ptr<Given> gun;
            std::shared_ptr<Given> other;
            RE::TESObjectWEAP* weapon = nullptr;
            RE::TESObjectWEAP* oneHand = nullptr;
            // a weapon record whose slot the probe set (to P2), with the slot it had
            RE::TESObjectWEAP* slotChanged = nullptr;
            RE::BGSEquipSlot* slotChangedBefore = nullptr;
            RE::BGSObjectInstance before{ nullptr, nullptr };
            bool wasDrawn = false;
            std::array<RE::SpellItem*, 3> spells{};
            std::array<RE::BGSEquipSlot*, 3> spellSlotsBefore{};
            RE::BGSEquipSlot* gunSlot = nullptr;
            RE::BGSEquipSlot* two = nullptr;
            RE::BGSEquipSlot* p1 = nullptr;
            RE::BGSEquipSlot* p2 = nullptr;
            // the base slot the unequip-stack functor's bit stands for: what its GetEquipSlot call must answer
            const RE::BGSEquipSlot* stackSlot = nullptr;
            bool gunIsTwo = false;
            bool stackLeft = false;
            bool restored = false;
            bool drawAsked = false;
            // the bench frame at the watches' clear: kept calls count from there
            std::uint64_t startFrame = 0;
            std::optional<Step> outcome;
        };

        using SpellFn = void (*)(RE::ActorEquipManager*, RE::Actor*, RE::SpellItem*, const RE::BGSEquipSlot*);

        /**
         * The a_index-th slot with no parents under a_slot, depth first (a_slot itself when it has none), read from the
         * slots' parent lists: the base slot a bit of an item's slot mask stands for. a_index counts down as leaves pass.
         */
        const RE::BGSEquipSlot* baseSlot(const RE::BGSEquipSlot* a_slot, std::uint32_t& a_index, const int a_depth = 0)
        {
            if (!a_slot || a_depth > 8) {
                return nullptr;
            }
            if (a_slot->parentSlots.size() == 0) {
                return a_index-- == 0 ? a_slot : nullptr;
            }
            for (const auto* parent : a_slot->parentSlots) {
                if (const auto* found = baseSlot(parent, a_index, a_depth + 1)) {
                    return found;
                }
            }
            return nullptr;
        }

        void equipSpell(RE::SpellItem* a_spell)
        {
            static const REL::Relocation<SpellFn> func{ REL::VariantID(0, 0, 0xE70150) };
            func(RE::ActorEquipManager::GetSingleton(), &player(), a_spell, nullptr);
        }

        void unequipSpell(RE::SpellItem* a_spell)
        {
            static const REL::Relocation<SpellFn> func{ REL::VariantID(0, 0, 0xE70440) };
            func(RE::ActorEquipManager::GetSingleton(), &player(), a_spell, nullptr);
        }

        void setSpellSlot(RE::SpellItem* a_spell, RE::BGSEquipSlot* a_slot)
        {
            static_cast<RE::BGSEquipType*>(a_spell)->equipSlot = a_slot;
        }

        /**
         * The slot roles: T an item slot with more than one parent (the gun's own when it is one), P1 and P2 two of its
         * parents that are item slots with at most one parent. An equip into T records what it displaces from P1 as the
         * player's last one-hand items; an equip into P2 or the unequip from T restores them at the sites.
         */
        bool findSlots(SlotState& a_state)
        {
            const auto qualifiesTwo = [](const RE::BGSEquipSlot* a_slot) {
                return isItemSlot(a_slot) && a_slot->parentSlots.size() > 1;
            };
            a_state.gunIsTwo = qualifiesTwo(a_state.gunSlot);
            a_state.two = a_state.gunIsTwo ? a_state.gunSlot : nullptr;
            if (!a_state.two) {
                for (auto* slot : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSEquipSlot>()) {
                    if (qualifiesTwo(slot)) {
                        a_state.two = slot;
                        break;
                    }
                }
            }
            if (!a_state.two) {
                return false;
            }
            for (auto* parent : a_state.two->parentSlots) {
                if (isItemSlot(parent) && parent->parentSlots.size() <= 1 && parent != a_state.p1) {
                    (a_state.p1 ? a_state.p2 : a_state.p1) = parent;
                }
            }
            return a_state.p1 && a_state.p2;
        }

        /**
         * Three spells the player can hold (kSpell with an equip type), none the player has equipped.
         */
        bool findSpells(SlotState& a_state)
        {
            std::size_t found = 0;
            for (auto* spell : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::SpellItem>()) {
                if (found < a_state.spells.size() && spell && spell->data.spellType.get() == RE::MagicSystem::SpellType::kSpell &&
                    RE::BGSEquipType::GetEquipSlotForForm(spell, nullptr)) {
                    a_state.spells[found] = spell;
                    a_state.spellSlotsBefore[found] = static_cast<RE::BGSEquipType*>(spell)->equipSlot;
                    ++found;
                }
            }
            return found == a_state.spells.size();
        }

        /**
         * A weapon for EquipItemRestoreOneHand's equip: one the player lacks in an item slot with at most one parent other
         * than P1 by its own record; else a second gun whose record's slot the probe sets to P2 until the end (an item
         * given after that gets its instance data from the record).
         */
        void findOneHand(SlotState& a_state)
        {
            for (auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                auto* slot = weapon ? RE::BGSEquipType::GetEquipSlotForForm(weapon, nullptr) : nullptr;
                if (slot && slot != a_state.p1 && isItemSlot(slot) && slot->parentSlots.size() <= 1 && player().GetInventoryObjectCount(weapon) == 0) {
                    a_state.oneHand = weapon;
                    return;
                }
            }
            for (auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                if (weapon && weapon != a_state.weapon && weapon->weaponData.ammo && RE::BGSEquipType::GetEquipSlotForForm(weapon, nullptr) == a_state.gunSlot &&
                    player().GetInventoryObjectCount(weapon) == 0) {
                    a_state.oneHand = weapon;
                    a_state.slotChanged = weapon;
                    a_state.slotChangedBefore = static_cast<RE::BGSEquipType*>(weapon)->equipSlot;
                    static_cast<RE::BGSEquipType*>(weapon)->equipSlot = a_state.p2;
                    return;
                }
            }
        }

        /**
         * Puts everything back: the spells off and their slots as they were, the weapons off and taken away, the record
         * slot restored, the player's own weapon in hand again. Runs on every way out.
         */
        void restoreSlots(SlotState& a_state)
        {
            auto* manager = RE::ActorEquipManager::GetSingleton();
            for (std::size_t i = a_state.spells.size(); i-- > 0;) {
                if (a_state.spells[i]) {
                    unequipSpell(a_state.spells[i]);
                }
            }
            for (std::size_t i = 0; i < a_state.spells.size(); ++i) {
                if (a_state.spells[i]) {
                    setSpellSlot(a_state.spells[i], a_state.spellSlotsBefore[i]);
                }
            }
            for (auto* weapon : { a_state.oneHand, a_state.weapon }) {
                if (weapon && holds(weapon)) {
                    const RE::BGSObjectInstance instance{ weapon, nullptr };
                    manager->UnequipObject(&player(), &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
                }
            }
            a_state.gun = nullptr;
            a_state.other = nullptr;
            if (a_state.slotChanged) {
                static_cast<RE::BGSEquipType*>(a_state.slotChanged)->equipSlot = a_state.slotChangedBefore;
                a_state.slotChanged = nullptr;
            }
            if (a_state.before.object && player().GetInventoryObjectCount(static_cast<RE::TESBoundObject*>(a_state.before.object)) > 0) {
                manager->EquipObject(&player(), a_state.before, 0, 1, nullptr, false, false, false, true, false);
            }
            a_state.before = { nullptr, nullptr };
            a_state.spells = {};
        }

        /**
         * A restore site's verdict, read while it runs: RestoreLastOneHandItem(manager, actor, entry, slot) for the player
         * gives "<form>:<slot>" of the entry it restores; "other" for another actor.
         */
        void keepRestore(re::Watch& a_watch)
        {
            keepText(a_watch, [](const re::WatchCall& a_call) -> std::string {
                if (a_call.args[1] != reinterpret_cast<std::uint64_t>(&player())) {
                    return "other";
                }
                if (a_call.args[0] != reinterpret_cast<std::uint64_t>(RE::ActorEquipManager::GetSingleton())) {
                    return "not the ActorEquipManager";
                }
                const auto form = REL::guarded_read<std::uintptr_t>(a_call.args[2]).value_or(0);
                const auto* object = reinterpret_cast<const RE::TESForm*>(form);
                if (className(reinterpret_cast<const void*>(a_call.args[3])) != "BGSEquipSlot" || !object) {
                    return "no entry form or no slot";
                }
                return std::format("{:08X}:{:08X}", object->GetFormID(), reinterpret_cast<const RE::TESForm*>(a_call.args[3])->GetFormID());
            });
        }

        /**
         * The slot a site's watch saw going to the call of a_index (GetItemsInSlot's rdx: argument 1; GetEquipIndex's r8:
         * argument 2), for the player's process or the player: "<slot>", else "other".
         */
        void keepSlotArg(re::Watch& a_watch, const std::size_t a_index, const bool a_process)
        {
            keepText(a_watch, [a_index, a_process](const re::WatchCall& a_call) -> std::string {
                const auto who = a_process ? reinterpret_cast<std::uint64_t>(player().currentProcess) : reinterpret_cast<std::uint64_t>(&player());
                if (a_call.args[0] != who) {
                    return "other";
                }
                const auto* slot = reinterpret_cast<const void*>(a_call.args[a_index]);
                return className(slot) == "BGSEquipSlot" ? std::format("{:08X}", static_cast<const RE::TESForm*>(slot)->GetFormID()) : "not a slot: " + className(slot);
            });
        }

        /**
         * Whether a watch saw a_want among its kept texts; a kept text that is no form pair or slot is the failure.
         */
        std::optional<std::string> sawKept(Context& ctx, const re::WatchSpec& a_spec, const re::Watch& a_watch, const std::uint64_t a_from, const std::string& a_want, bool& a_seen)
        {
            const auto binding = std::string(a_spec.binding);
            if (!a_watch.written()) {
                return binding + ": no hook (" + a_watch.failure() + ")";
            }
            std::string all;
            std::optional<std::string> why;
            std::size_t count = 0;
            for (const auto& [frame, kept] : keptSince(a_watch, a_from)) {
                ++count;
                a_seen = a_seen || kept == a_want;
                if (all.size() < 120 && kept != "other") {
                    all += kept + " ";
                }
                if (!why && (kept.starts_with("not") || kept.starts_with("no "))) {
                    why = binding + ": " + kept;
                }
            }
            ctx.note(binding, std::format("{} calls kept: {}(want {})", count, all, a_want));
            return why;
        }

        Step slotsStep(Context& ctx)
        {
            const auto specs = slotSpecs();
            const auto watches = installAll(ctx, specs);
            auto& state = ctx.state<SlotState>();
            auto* manager = RE::ActorEquipManager::GetSingleton();
            const auto waited = ctx.frame() - state.since;
            if (state.outcome) {
                // everything back, then the weapon drawn again when it was drawn before (from a settled state)
                if (!state.restored) {
                    restoreSlots(state);
                    state.restored = true;
                    state.since = ctx.frame();
                    return Step::next();
                }
                if (state.wasDrawn && weaponState() != 3 && waited < 240) {
                    if (weaponState() == 0 && waited > 30 && !state.drawAsked) {
                        player().DrawWeaponMagicHands(true);
                        state.drawAsked = true;
                    }
                    return Step::next();
                }
                return *state.outcome;
            }
            const auto advance = [&](const int a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
                return Step::next();
            };
            const auto fail = [&](std::string a_why) {
                state.outcome = Step::fail(std::move(a_why));
                return Step::next();
            };
            const auto equipGun = [&] {
                manager->EquipObject(&player(), RE::BGSObjectInstance(state.weapon, nullptr), 0, 1, nullptr, false, false, false, true, false);
            };
            const auto unequipGun = [&] {
                const RE::BGSObjectInstance instance{ state.weapon, nullptr };
                manager->UnequipObject(&player(), &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
            };
            switch (state.phase) {
            case 0: {
                const auto settledState = weaponState();
                if (settledState != 0 && settledState != 3) {
                    return waited < 120 ? Step::next() : Step::fail("the player's weapon never settled drawn or sheathed");
                }
                state.wasDrawn = settledState == 3;
                state.weapon = freshGun();
                if (!state.weapon) {
                    return Step::fail("no vanilla gun the player has none of");
                }
                state.gunSlot = RE::BGSEquipType::GetEquipSlotForForm(state.weapon, nullptr);
                if (!findSlots(state) || !findSpells(state)) {
                    state.spells = {};
                    return Step::fail("no item slot with two one-parent item slots under it, or no three spells with an equip type");
                }
                ctx.note("slots",
                    std::format("gun {} slot {} ({} parents, item slot {}), T {}, P1 {}, P2 {}",
                        formText(state.weapon),
                        formText(state.gunSlot),
                        state.gunSlot ? state.gunSlot->parentSlots.size() : 0,
                        isItemSlot(state.gunSlot),
                        formText(state.two),
                        formText(state.p1),
                        formText(state.p2)));
                ctx.note("spells", std::format("{} {} {}", formText(state.spells[0]), formText(state.spells[1]), formText(state.spells[2])));
                state.gun = std::make_shared<Given>(*state.weapon, 1);
                state.before = player().GetCurrentWeapon(RE::BGSEquipIndex{ 0 });
                for (auto* watch : watches) {
                    watch->clear();
                }
                for (const auto index : { kEquipSpellRestore, kEquipItemRestore, kUnequipSpellRestore, kUnequipItemRestore }) {
                    keepRestore(*watches[index]);
                }
                // GetEquipSlot(instance, bit): the gun's instance, its slot back
                keepText(*watches[kUnequipStackGetSlot], [gun = state.weapon](const re::WatchCall& a_call) -> std::string {
                    const auto* instance = reinterpret_cast<const RE::BGSObjectInstance*>(a_call.args[0]);
                    if (!instance || instance->object != gun) {
                        return "other";
                    }
                    const auto* slot = reinterpret_cast<const void*>(a_call.result);
                    return className(slot) == "BGSEquipSlot" ? std::format("{:08X}", static_cast<const RE::TESForm*>(slot)->GetFormID()) : "not a slot: " + className(slot);
                });
                keepSlotArg(*watches[kGetItemsInSlot], 1, true);
                keepSlotArg(*watches[kGetEquipIndex], 2, false);
                state.startFrame = re::frameCount();
                // Equip<object> with no slot given: the slot both calls get is EquipItemGetSlot's virtual call's result
                equipGun();
                return advance(1);
            }
            case 1: {
                if (!holds(state.weapon)) {
                    return waited < 400 ? Step::next() : fail("the gun never got into the player's hand");
                }
                // UnequipStackGetSlot's functor (0xE202E0, capture {Actor**, instance*}, the slot bit): no code reaches it in
                // the exe, so the probe runs it as its caller would; it asks GetEquipSlot(instance, bit) at the site, which
                // answers the bit's base slot (0x54EED0: the bit-th slot with no parents under the item's), then unequips
                // the item from that slot
                const auto held = game::getHeldWeapon(player());
                const RE::BGSObjectInstance instance{ state.weapon, held ? held->instance.get() : nullptr };
                const auto heldSlot = RE::BGSEquipType::GetEquipSlotForForm(state.weapon, instance.instanceData.get());
                const auto bit = RE::BGSEquipType::GetEquipSlotIndex(instance, heldSlot);
                RE::Actor* actor = &player();

                struct Capture
                {
                    RE::Actor** actor;
                    const RE::BGSObjectInstance* instance;
                } capture{ &actor, &instance };

                using StackFn = bool (*)(Capture*, std::uint32_t);
                static const REL::Relocation<StackFn> unequipStack{ REL::VariantID(0, 0, 0xE202E0) };
                state.gunSlot = heldSlot ? heldSlot : state.gunSlot;
                auto countdown = bit;
                state.stackSlot = baseSlot(state.gunSlot, countdown);
                ctx.note("held slot", std::format("{} (bit {}, its base slot {})", formText(heldSlot), bit, formText(state.stackSlot)));
                const bool answered = unequipStack(&capture, bit);
                ctx.note("the unequip-stack functor", std::format("answered {}", answered));
                return advance(2);
            }
            case 2:
                if (holds(state.weapon)) {
                    return waited < 300 ? Step::next() : fail("the unequip-stack functor left the gun in the hand");
                }
                state.stackLeft = true;
                // the spell pair: S1 into P1, S2 into T displaces it
                setSpellSlot(state.spells[0], state.p1);
                equipSpell(state.spells[0]);
                return advance(3);
            case 3:
                if (waited < 30) {
                    return Step::next();
                }
                setSpellSlot(state.spells[1], state.two);
                equipSpell(state.spells[1]);
                return advance(4);
            case 4:
                if (waited < 30) {
                    return Step::next();
                }
                // off T: UnequipSpellRestoreOneHand gives S1 back
                unequipSpell(state.spells[1]);
                return advance(5);
            case 5:
                if (waited < 30) {
                    return Step::next();
                }
                equipSpell(state.spells[1]);
                return advance(6);
            case 6:
                if (waited < 30) {
                    return Step::next();
                }
                // S3 into P2: EquipSpellRestoreOneHand gives S1 (slot P1) back
                setSpellSlot(state.spells[2], state.p2);
                equipSpell(state.spells[2]);
                return advance(7);
            case 7:
                if (waited < 30) {
                    return Step::next();
                }
                unequipSpell(state.spells[1]);
                return advance(8);
            case 8:
                if (waited < 30) {
                    return Step::next();
                }
                unequipSpell(state.spells[2]);
                unequipSpell(state.spells[0]);
                if (!state.gunIsTwo) {
                    ctx.note("the item pair", "the gun's slot isn't an item slot with two parents: EquipItemRestoreOneHand and UnequipItemRestoreOneHand not reached");
                    return advance(20);
                }
                return advance(9);
            case 9:
                if (waited < 30) {
                    return Step::next();
                }
                // the item pair: S1 into P1, then the two-handed gun displaces it
                equipSpell(state.spells[0]);
                return advance(10);
            case 10:
                if (waited < 30) {
                    return Step::next();
                }
                equipGun();
                return advance(11);
            case 11:
                if (!holds(state.weapon)) {
                    return waited < 400 ? Step::next() : fail("the gun never got into the player's hand over the spell");
                }
                // off T: UnequipItemRestoreOneHand gives S1 back
                unequipGun();
                return advance(12);
            case 12:
                if (holds(state.weapon) || waited < 30) {
                    return waited < 300 ? Step::next() : fail("the gun's unequip never took it off");
                }
                equipGun();
                return advance(13);
            case 13:
                if (!holds(state.weapon)) {
                    return waited < 400 ? Step::next() : fail("the gun never got back into the player's hand");
                }
                findOneHand(state);
                ctx.note("one-hand weapon", state.oneHand ? std::format("{}{}", formText(state.oneHand), state.slotChanged ? " (record slot set to P2)" : "") : "none");
                if (!state.oneHand) {
                    return advance(20);
                }
                state.other = std::make_shared<Given>(*state.oneHand, 1);
                // into a one-parent item slot other than P1: EquipItemRestoreOneHand gives S1 back
                manager->EquipObject(&player(), RE::BGSObjectInstance(state.oneHand, nullptr), 0, 1, nullptr, false, false, false, true, false);
                return advance(20);
            case 20:
                if (waited < 60) {
                    return Step::next();
                }
                break;
            default:
                return fail("no such phase");
            }

            // judged with the gun and spells still as the run left them; restoreSlots runs on the next step
            std::vector<std::optional<std::string>> checks;
            const auto spellEntry = std::format("{:08X}:{:08X}", state.spells[0]->GetFormID(), state.p1->GetFormID());
            std::array<bool, 4> seen{};
            std::size_t reached = 0;
            for (const auto index : { kEquipSpellRestore, kEquipItemRestore, kUnequipSpellRestore, kUnequipItemRestore }) {
                checks.push_back(sawKept(ctx, specs[index], *watches[index], state.startFrame, spellEntry, seen[index]));
                if (watches[index]->calls()) {
                    ++reached;
                    if (!seen[index]) {
                        checks.push_back(std::string(specs[index].binding) + ": no call restoring the displaced spell into P1");
                    }
                }
            }
            bool stackSeen = false;
            checks.push_back(sawKept(ctx, specs[kUnequipStackGetSlot], *watches[kUnequipStackGetSlot], state.startFrame, formText(state.stackSlot), stackSeen));
            checks.push_back(stackSeen && state.stackLeft
                                 ? std::nullopt
                                 : std::optional<std::string>("UnequipStackGetSlot: no call with the base slot of the gun's slot bit, or the gun stayed in the hand"));
            bool itemsSeen = false;
            bool indexSeen = false;
            checks.push_back(sawKept(ctx, specs[kGetItemsInSlot], *watches[kGetItemsInSlot], state.startFrame, formText(state.gunSlot), itemsSeen));
            checks.push_back(sawKept(ctx, specs[kGetEquipIndex], *watches[kGetEquipIndex], state.startFrame, formText(state.gunSlot), indexSeen));
            checks.push_back(
                itemsSeen || indexSeen ? std::nullopt : std::optional<std::string>("EquipItemGetSlot: neither call after it got the gun's slot from the player's equip"));
            if (!RE::VRHookSites::EquipItemGetSlot.Verify()) {
                ctx.note("VRHookSites::EquipItemGetSlot", std::format("not the game's bytes: written by {}", moduleName(branchAt(RE::VRHookSites::EquipItemGetSlot.address()))));
            }
            if (const auto why = firstOf(checks)) {
                return fail(*why);
            }
            state.outcome =
                Step::pass(std::format("{} of the 4 restore sites restored the displaced spell; UnequipStackGetSlot's slot is the base slot of the gun's slot bit, "
                                       "EquipItemGetSlot's the gun's",
                    reached));
            return Step::next();
        }
#endif
    }

    // Daytripper 4's free-build sites as the running game has them, and their callee
    REBENCH_PROBE("R16a", "workshop-godmode-sites", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the four IsGodMode CallSites and WorkshopMenuNodeCompiledFile hold the game's bytes or Daytripper 4's patch code for exactly that "
                           "site (its return is the site's end, its call in Daytripper4.dll); the sites' callee is PlayerCharacter::IsGodMode (tested) and "
                           "answers as it does",
        },
        godModeSitesStep);

    // the power grid's six functions on items of the probe's own, and watched through workshop mode's grab and drop
    REBENCH_PROBE("R16a", "workshop-power", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "exterior" },
            .frameBudget = 4000,
            .byName = true,
            .description =
                "in a settlement: AddItem (a radiator once its receivers' collision is in), UpdateSpline, AddConnection, EstablishTerminalLinks, "
                "UpdateMovingWirelessItem and HaveSharedPowerGrid on the probe's pieces, judged by the grids and links; watches on all six (GetSnappedReference on og/VR) "
                "judge every call on the probe's items, workshop mode's grab and drop of its conduit and receiver included",
        },
        powerStep);

#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
    // VRHookSites' equip sound calls: the handlers and lambdas that hold them, on a gun of the probe's own
    REBENCH_PROBE("R16a", "workshop-equip-sounds", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "a gun of the probe's own drawn, lent the sounds its record lacks (put back in the same step); PlayerFastEquipSoundHandler and "
                           "WeaponBeginDrawHandler run through their vtables, the equip and unequip lambdas (no caller in the exe) run directly: "
                           "FastEquipSound, EquipSound2, EquipSound1, UnequipSound1 watched carry the gun's sound, the player's position and 3D",
        },
        soundsStep);

    // VRHookSites' one-hand restore calls, UnequipStackGetSlot and EquipItemGetSlot, on spells whose slots the probe sets
    REBENCH_PROBE("R16a", "workshop-equip-slots", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 3000,
            .byName = true,
            .description = "spells set (in memory, put back) to a two-parent item slot and two of its one-parent children, and a gun of the probe's own: each "
                           "RestoreOneHand site restores the displaced spell; the unequip-stack functor's UnequipStackGetSlot call answers the base slot of "
                           "the gun's slot bit (by the slots' parent lists); the slot EquipItemGetSlot's call gives reaches GetItemsInSlot / GetEquipIndex",
        },
        slotsStep);
#endif
}
