// Round 14 (r14), mods: the equip code ROCK detours (the functor template instances of BGSInventoryItem, ActorEquipManager's
// Equip and Unequip, Actor::SetupWeaponEnchantment) on a weapon of the probe's own; the engine functions Daytripper4 and
// F4SE patch or hook (their starts and call sites as the running game has them: the game's own bytes, or a jump into
// the module that hooked them); BGSStaticCollection's combined mesh name; TESPackage's procedure lists on a settler.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Equipping.h"
#include "core/game/Inventory.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r14_mods
{
    namespace
    {
        using namespace d_common;

        constexpr auto NONE = static_cast<std::uint32_t>(-1);
        const RE::BGSEquipIndex WEAPON_INDEX{ 0 };

        // ---------------------------------------------------------------------------------------------------------
        // The equip code

        /**
         * A vanilla weapon the player has none of, given by the probe; its end takes every copy away again.
         */
        class GivenWeapon
        {
        public:
            explicit GivenWeapon(RE::TESObjectWEAP& a_weapon)
                : weapon(a_weapon)
            {}

            GivenWeapon(const GivenWeapon&) = delete;
            GivenWeapon& operator=(const GivenWeapon&) = delete;

            ~GivenWeapon()
            {
                auto& player = *RE::PlayerCharacter::GetSingleton();
                const auto stacks = f4cf::game::getInventoryStacks(player, weapon);
                for (const auto& stack : std::views::reverse(stacks)) {
                    f4cf::game::removeStack(player, stack);
                }
            }

            RE::TESObjectWEAP& weapon;
        };

        std::shared_ptr<GivenWeapon> giveFreshWeapon()
        {
            // the 10mm pistol, the laser gun and the pipe gun
            auto& player = *RE::PlayerCharacter::GetSingleton();
            for (const RE::TESFormID id : { 0x4822u, 0x9983Bu, 0x24F55u }) {
                auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                if (weapon && player.GetInventoryObjectCount(weapon) == 0) {
                    auto given = std::make_shared<GivenWeapon>(*weapon);
                    f4cf::game::addToInventory(player, *weapon, 1);
                    return given;
                }
            }
            return nullptr;
        }

        RE::BGSInventoryItem* findItem(const RE::TESBoundObject& a_object)
        {
            auto* list = RE::PlayerCharacter::GetSingleton()->inventoryList;
            if (!list) {
                return nullptr;
            }
            const auto found = std::ranges::find_if(list->data, [&](const RE::BGSInventoryItem& a_item) {
                return a_item.object == &a_object;
            });
            return found != list->data.end() ? &*found : nullptr;
        }

        /**
         * The first equipped stack of an item and its index, walking stackData itself (the engine invariant the functors
         * implement): null and the stack count when none is.
         */
        std::pair<RE::BGSInventoryItem::Stack*, std::uint32_t> firstEquipped(const RE::BGSInventoryItem& a_item)
        {
            std::uint32_t index = 0;
            for (auto* stack = a_item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
                if (stack->IsEquipped()) {
                    return { stack, index };
                }
            }
            return { nullptr, index };
        }

        bool anyEquipped(const RE::BGSInventoryItem& a_item)
        {
            return firstEquipped(a_item).first != nullptr;
        }

        void equip(RE::TESObjectWEAP& a_weapon)
        {
            const auto* item = findItem(a_weapon);
            auto* extra = item ? item->GetExtraDataAt(0) : nullptr;
            const RE::BGSObjectInstance instance{ &a_weapon, extra ? extra->GetInstanceData() : nullptr };
            RE::ActorEquipManager::GetSingleton()->EquipObject(RE::PlayerCharacter::GetSingleton(), instance, 0, 1, nullptr, false, false, false, true, false);
        }

        // ActorEquipManager::Equip
        inline re::WatchSpec equipSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1474878, 2231415) };
            return { .binding = "ActorEquipManager::Equip", .function = at.address(), .prologues = { "4C894C2420", "488BC44C894018", "488BC44C894018", "4C894C2420" } };
        }

        // ActorEquipManager::Unequip
        inline re::WatchSpec unequipSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1265292, 2231422) };
            return { .binding = "ActorEquipManager::Unequip", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        // Actor::SetupWeaponEnchantment
        inline re::WatchSpec enchantmentSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(703865, 2231286, 0xE66960) };
            return { .binding = "Actor::SetupWeaponEnchantment", .function = at.address(), .prologues = { "4489442418", "4053554156", "4053554156", "4489442418" } };
        }

        struct EquipState
        {
            std::shared_ptr<GivenWeapon> given;
            RE::TESBoundObject* held = nullptr;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            // the objects SetupWeaponEnchantment saw, read while its call was live
            std::shared_ptr<std::vector<const RE::TESForm*>> enchanted = std::make_shared<std::vector<const RE::TESForm*>>();
        };

        /**
         * The checks of ForEachStack's three functors on the equipped item, each against the stacks walked by hand or a
         * tested binding. Gives what is wrong, nothing when all is right.
         */
        std::optional<std::string> checkFunctors(Context& ctx, RE::TESObjectWEAP& a_weapon)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto* item = findItem(a_weapon);
            if (!item) {
                return "the weapon has no item";
            }
            const auto [equipped, index] = firstEquipped(*item);
            if (!equipped) {
                return "no stack is equipped";
            }
            const RE::BGSObjectInstance instance{ &a_weapon, equipped->extra ? equipped->extra->GetInstanceData() : nullptr };
            const auto* slot = RE::BGSEquipType::GetEquipSlot(instance, 0);

            // GetEquippedStackFunctor: any slot, then the weapon's own slot
            for (const auto* want : { static_cast<const RE::BGSEquipSlot*>(nullptr), slot }) {
                RE::BGSInventoryItem::GetEquippedStackFunctor found{ .object = &a_weapon, .slot = want };
                item->ForEachStack(found);
                if (found.stack != equipped || found.stackIndex != index || item->GetEquippedStackID() != index) {
                    return std::format("GetEquippedStackFunctor ({} slot): stack {} index {}, the walk's index {}, GetEquippedStackID {}",
                        want ? "the weapon's" : "any",
                        static_cast<const void*>(found.stack),
                        found.stackIndex,
                        index,
                        item->GetEquippedStackID());
                }
            }

            // FindEquippedExtraDataFunctor: the instance data and the health extra, against the equipped stack's list
            for (const auto type : { RE::EXTRA_DATA_TYPE::kInstanceData, RE::EXTRA_DATA_TYPE::kHealth }) {
                RE::FindEquippedExtraDataFunctor found{};
                found.type = type;
                item->ForEachStack(found);
                const auto* want = equipped->extra ? equipped->extra->GetByType(type) : nullptr;
                if (found.extra != want || found.stackIndex != index) {
                    return std::format("FindEquippedExtraDataFunctor (type {:#x}): extra {} index {}, the stack's {} index {}",
                        static_cast<std::uint32_t>(type),
                        static_cast<const void*>(found.extra),
                        found.stackIndex,
                        static_cast<const void*>(want),
                        index);
                }
            }

            // GetCurrentWeaponHealthPctFunctor, against GetEquippedItemHealth (tested); 1.10.984 and later have none
            RE::GetCurrentWeaponHealthPctFunctor health{ .object = &a_weapon, .slot = slot };
            item->ForEachStack(health);
            const auto want = player.GetEquippedItemHealth(WEAPON_INDEX);
            ctx.note("health", std::format("{} (GetEquippedItemHealth {}), notFound {}", health.health, want, health.notFound));
            if (REL::Module::IsNG()) {
                if (health.notFound != 1) {
                    return "GetCurrentWeaponHealthPctFunctor ran on a runtime that has no such function";
                }
            } else if (health.notFound != 0 || std::fabs(health.health - want) > 0.001F) {
                return std::format("GetCurrentWeaponHealthPctFunctor: health {} notFound {}, GetEquippedItemHealth {}", health.health, health.notFound, want);
            }
            return std::nullopt;
        }

        Step equipStep(Context& ctx)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto& state = ctx.state<EquipState>();
            const std::vector<re::WatchSpec> specs{ equipSpec(), unequipSpec(), enchantmentSpec() };
            if (ctx.step() == 0) {
                const auto watches = installAll(ctx, specs);
                for (auto* watch : watches) {
                    watch->clear();
                }
                auto seen = state.enchanted;
                watches[2]->setAfter([seen](const re::WatchCall& a_call) {
                    const auto* instance = reinterpret_cast<const RE::BGSObjectInstance*>(a_call.args[1]);
                    seen->push_back(instance ? instance->object : nullptr);
                });
                const auto held = player.GetEquippedItem(WEAPON_INDEX).object;
                state.held = held ? held->As<RE::TESBoundObject>() : nullptr;
                state.given = giveFreshWeapon();
                if (!state.given) {
                    return Step::fail("no weapon the player has none of");
                }
                ctx.note("weapon", std::format("{:08X} {}", state.given->weapon.GetFormID(), state.given->weapon.GetFullName()));
                equip(state.given->weapon);
                return Step::next();
            }
            if (!state.given) {
                return Step::fail("the probe's state is gone");
            }
            auto& weapon = state.given->weapon;
            auto* item = findItem(weapon);
            if (!item) {
                return Step::fail("the weapon has no item");
            }
            // installWatch gives the watch step 0 wrote
            auto& equipWatch = re::installWatch(specs[0]);
            auto& unequipWatch = re::installWatch(specs[1]);
            auto& enchantWatch = re::installWatch(specs[2]);
            const auto* manager = RE::ActorEquipManager::GetSingleton();

            switch (state.phase) {
            case 0: {
                // equipped by EquipObject: the functors, then Equip's and SetupWeaponEnchantment's calls
                if (player.GetEquippedItem(WEAPON_INDEX).object != &weapon || !anyEquipped(*item)) {
                    return ctx.frame() > 400 ? Step::fail("EquipObject didn't equip the weapon") : Step::next();
                }
                if (const auto wrong = checkFunctors(ctx, weapon)) {
                    return Step::fail(*wrong);
                }
                if (const auto wrong = judge(ctx,
                        specs[0],
                        equipWatch,
                        [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                            if (a_call.args[0] != reinterpret_cast<std::uint64_t>(manager) || a_call.args[1] != reinterpret_cast<std::uint64_t>(&player)) {
                                return "a call not on the manager and the player";
                            }
                            return (a_call.result & 0xFF) ? std::nullopt : std::optional<std::string>("it answered false for an item it equipped");
                        });
                    wrong && equipWatch.written()) {
                    return Step::fail(*wrong);
                }
                if (const auto wrong = judgeSeen(ctx, specs[2], enchantWatch, argIs(0, &player, "the player"))) {
                    return Step::fail(*wrong);
                }
                if (enchantWatch.calls() > 0 && std::ranges::find(*state.enchanted, &weapon) == state.enchanted->end()) {
                    return Step::fail("SetupWeaponEnchantment never got the weapon's instance");
                }
                // the engine's Unequip<UnequipObjectFunctor> takes it off through UnequipObject
                unequipWatch.clear();
                // 1.10.984 and 1.11.x have no function of either Unequip instance (inlined): UnequipObject takes it off there
                if (REL::Module::IsNG()) {
                    ctx.note("Unequip functors", "1.10.984 and 1.11.x inline both into their callers: not judged");
                    const RE::BGSObjectInstance instance{ &weapon, nullptr };
                    RE::ActorEquipManager::GetSingleton()->UnequipObject(&player, &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
                } else {
                    RE::UnequipObjectFunctor off{ &player };
                    item->Unequip(off);
                }
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 1: {
                if (anyEquipped(*item) || player.GetEquippedItem(WEAPON_INDEX).object == &weapon) {
                    return ctx.frame() - state.since > 300 ? Step::fail("Unequip(UnequipObjectFunctor) left the weapon equipped") : Step::next();
                }
                if (const auto wrong = judge(ctx,
                        specs[1],
                        unequipWatch,
                        [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                            if (a_call.args[0] != reinterpret_cast<std::uint64_t>(manager) || a_call.args[1] != reinterpret_cast<std::uint64_t>(&player)) {
                                return "a call not on the manager and the player";
                            }
                            return std::nullopt;
                        });
                    wrong && unequipWatch.written()) {
                    return Step::fail(*wrong);
                }
                ctx.note("unequipped by UnequipObjectFunctor", std::format("{} frames", ctx.frame() - state.since));
                equip(weapon);
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            }
            case 2: {
                if (!anyEquipped(*item)) {
                    return ctx.frame() - state.since > 400 ? Step::fail("the second EquipObject didn't equip the weapon") : Step::next();
                }
                // CompletelyRemoveWornFunctor: PostRemoveWornObject, then the stacks' equip flags cleared at once
                if (REL::Module::IsNG()) {
                    const RE::BGSObjectInstance instance{ &weapon, nullptr };
                    RE::ActorEquipManager::GetSingleton()->UnequipObject(&player, &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
                    state.phase = 3;
                    state.since = ctx.frame();
                    return Step::next();
                }
                RE::CompletelyRemoveWornFunctor worn{ .ref = &player };
                item->Unequip(worn);
                if (anyEquipped(*item)) {
                    return Step::fail("Unequip(CompletelyRemoveWornFunctor) left a stack equipped");
                }
                state.phase = 3;
                state.since = ctx.frame();
                return Step::next();
            }
            default: {
                // a few frames for the worn removal to settle before the weapon goes and the old one comes back
                if (ctx.frame() - state.since < 30) {
                    return Step::next();
                }
                state.given.reset();
                if (state.held) {
                    if (const auto stacks = f4cf::game::getInventoryStacks(player, *state.held); !stacks.empty()) {
                        f4cf::game::equipStack(player, stacks.front());
                    }
                }
                return Step::pass("ForEachStack's functors, both Unequip functors, Equip, Unequip and SetupWeaponEnchantment agree with the stacks and the engine");
            }
            }
        }

        // ---------------------------------------------------------------------------------------------------------
        // BGSStaticCollection

        Step scolStep(Context& ctx)
        {
            // the combined mesh name of the player's base form, from Fallout4.esm
            const auto* form = RE::TESForm::GetFormByID(0x7);
            const auto* file = form ? form->GetFile(0) : nullptr;
            if (!file) {
                return Step::fail("the player's base form has no file");
            }
            char name[260]{};
            RE::BGSStaticCollection::BuildCreatedNIFName(form, name, sizeof(name));
            const auto want = std::format("SCOL\\{}\\CM{:08X}.NIF", file->GetFilename(), form->GetFormID() & 0xFFFFFF);
            ctx.note("name", name);
            if (want != name) {
                return Step::fail(std::format("BuildCreatedNIFName wrote {}, not {}", name, want));
            }
            // InitItemImplID is the collection's vtable slot 0x16 (the vtable by its tested ID)
            const auto* vtable = reinterpret_cast<const std::uintptr_t*>(RE::BGSStaticCollection::VTABLE[0].address());
            const auto slot = vtable[0x16];
            const auto id = RE::BGSStaticCollection::InitItemImplID.address();
            if (slot != id) {
                return Step::fail(std::format("vtable slot 16 is {:X}, InitItemImplID {:X}", slot, id));
            }
            return Step::pass(std::format("{}; InitItemImpl is slot 16", name));
        }

        // ---------------------------------------------------------------------------------------------------------
        // F4SE's and Daytripper4's targets, as the running game has them

        bool readable(const std::uintptr_t a_at, const std::size_t a_size)
        {
            MEMORY_BASIC_INFORMATION info{};
            if (!a_at || VirtualQuery(reinterpret_cast<LPCVOID>(a_at), &info, sizeof(info)) != sizeof(info)) {
                return false;
            }
            const auto end = reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize;
            return info.State == MEM_COMMIT && (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0 && a_at + a_size <= end;
        }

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
         * Where a jump at a_at leads (E9 rel32, FF 25 [rip], mov rax, imm64; jmp rax), 0 when it is none.
         */
        std::uintptr_t jumpAt(const std::uintptr_t a_at)
        {
            if (!readable(a_at, 12)) {
                return 0;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
            std::int32_t displacement = 0;
            std::uintptr_t target = 0;
            if (code[0] == 0xE9 || code[0] == 0xE8) {
                std::memcpy(&displacement, code + 1, sizeof(displacement));
                return a_at + 5 + displacement;
            }
            if (code[0] == 0xFF && (code[1] == 0x25 || code[1] == 0x15)) {
                std::memcpy(&displacement, code + 2, sizeof(displacement));
                if (readable(a_at + 6 + displacement, sizeof(target))) {
                    std::memcpy(&target, reinterpret_cast<const void*>(a_at + 6 + displacement), sizeof(target));
                }
                return target;
            }
            if (code[0] == 0x48 && code[1] == 0xB8 && code[10] == 0xFF && (code[11] == 0xE0 || code[11] == 0xD0)) {
                std::memcpy(&target, code + 2, sizeof(target));
                return target;
            }
            return 0;
        }

        /**
         * The module a jump at a_at ends in after up to six stub hops (a trampoline's jumps), empty when it ends in memory
         * no module owns or in the exe.
         */
        std::string jumpModule(const std::uintptr_t a_at)
        {
            const auto text = REL::Module::get().segment(REL::Segment::text);
            auto target = jumpAt(a_at);
            for (int hop = 0; hop < 6 && target; ++hop) {
                if (target >= text.address() && target < text.address() + text.size()) {
                    return "the exe";
                }
                if (auto name = moduleName(target); !name.empty()) {
                    return name;
                }
                target = jumpAt(target);
            }
            return {};
        }

        std::string hex(const std::uintptr_t a_at, const std::size_t a_size)
        {
            std::string out;
            if (!readable(a_at, a_size)) {
                return out;
            }
            for (std::size_t i = 0; i < a_size; ++i) {
                out += std::format("{:02X}", reinterpret_cast<const std::uint8_t*>(a_at)[i]);
            }
            return out;
        }

        bool isF4SE(std::string a_module)
        {
            std::ranges::transform(a_module, a_module.begin(), [](const unsigned char a_char) {
                return static_cast<char>(std::tolower(a_char));
            });
            return a_module.starts_with("f4se");
        }

        Step hookTargetsStep(Context& ctx)
        {
            std::vector<std::string> wrong;

            // a function F4SE hooks: the game's own first instruction (as read off this runtime's exe), or F4SE's jump
            struct Start
            {
                const char* name;
                std::uintptr_t at;
                const char* prologue;
            };

            const std::array<Start, 3> starts{ {
                { "ControlMap::DoLoadControlMapFile", REL::Relocation<std::uintptr_t>{ REL::RelocationID(1499827, 2268353) }.address(), "48895C2410" },
                { "PlayerControls::CreatePlayerControlHandlersID", RE::PlayerControls::CreatePlayerControlHandlersID.address(), "48895C2408" },
                { "BSScaleformManager::ConstructorID", RE::BSScaleformManager::ConstructorID.address(), "4055535657" },
            } };
            std::size_t byF4SE = 0;
            for (const auto& start : starts) {
                const auto bytes = hex(start.at, 5);
                if (bytes == start.prologue) {
                    ctx.note(start.name, "the game's own start");
                    continue;
                }
                const auto module = jumpModule(start.at);
                ctx.note(start.name, std::format("{} -> {}", bytes, module.empty() ? "no module" : module));
                if (isF4SE(module)) {
                    ++byF4SE;
                } else {
                    wrong.push_back(std::format("{}: neither its start nor F4SE's jump ({})", start.name, bytes));
                }
            }

            // the call sites: the game's own call, or a redirect into the module that patched it
            struct Site
            {
                const char* name;
                const RE::HookSites::CallSite& site;
            };

            const std::array<Site, 5> sites{ {
                { "WorkshopRepairIsGodMode", RE::HookSites::WorkshopRepairIsGodMode },
                { "WorkshopMenuIsGodMode", RE::HookSites::WorkshopMenuIsGodMode },
                { "WorkshopCountIsGodMode", RE::HookSites::WorkshopCountIsGodMode },
                { "WorkshopMenuIsGodModeVR", RE::HookSites::WorkshopMenuIsGodModeVR },
                { "UIProcessEventQueue", RE::HookSites::UIProcessEventQueue },
            } };
            for (const auto& [name, site] : sites) {
                if (!site.address()) {
                    ctx.note(name, "not on this runtime");
                    continue;
                }
                if (site.Verify()) {
                    ctx.note(name, "the game's own call");
                    continue;
                }
                const auto module = jumpModule(site.address());
                ctx.note(name, std::format("{} -> {}", hex(site.address(), 5), module.empty() ? "no module" : module));
                if (module.empty() || module == "the exe") {
                    wrong.push_back(std::format("{}: neither the call nor a mod's redirect", name));
                }
            }
            if (const auto& patch = RE::HookSites::WorkshopMenuNodeCompiledFile; patch.address()) {
                if (patch.Verify()) {
                    ctx.note("WorkshopMenuNodeCompiledFile", "the game's own bytes");
                } else if (const auto module = jumpModule(patch.address()); !module.empty() && module != "the exe") {
                    ctx.note("WorkshopMenuNodeCompiledFile", "patched by " + module);
                } else {
                    wrong.push_back("WorkshopMenuNodeCompiledFile: neither its bytes nor a mod's jump (" + hex(patch.address(), 8) + ")");
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong.front());
            }
            return Step::pass(std::format("{} of 3 starts hooked by F4SE; the sites are the game's or a mod's", byF4SE));
        }

        // ---------------------------------------------------------------------------------------------------------
        // TESPackage's procedure lists

        struct PackageState
        {
            RE::ObjectRefHandle settler;
        };

        /**
         * The length of a procedure list up to its 0x37, or nothing when it has none in 64 entries or an entry past it.
         */
        std::optional<std::size_t> listLength(const std::int32_t* a_list)
        {
            for (std::size_t i = 0; a_list && i < 64; ++i) {
                if (a_list[i] == 0x37) {
                    return i;
                }
                if (a_list[i] < 0 || a_list[i] > 0x37) {
                    return std::nullopt;
                }
            }
            return std::nullopt;
        }

        Step packagesStep(Context& ctx)
        {
            auto& state = ctx.state<PackageState>();
            if (ctx.step() == 0) {
                const auto* lists = RE::TESPackage::GetProcedureLists();
                for (std::size_t type = 0; type < RE::TESPackage::PROCEDURE_LIST_COUNT; ++type) {
                    if (!listLength(lists[type])) {
                        return Step::fail(std::format("procedure list {} has no 0x37 end", type));
                    }
                }
                state.settler = placeSettler(ctx);
                return state.settler ? Step::next() : Step::fail("no settler placed");
            }
            const auto reference = state.settler.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* process = actor ? actor->currentProcess : nullptr;
            auto* package = process ? process->GetPackageThatIsRunning() : nullptr;
            if (!package) {
                if (ctx.frame() > 300) {
                    removeSettler(ctx, state.settler);
                    return Step::fail("the settler runs no package");
                }
                return Step::next();
            }
            const auto type = package->procedureType.underlying();
            const auto index = process->GetProcedureIndexRunning();
            const auto* lists = RE::TESPackage::GetProcedureLists();
            const auto length = type >= 0 && static_cast<std::size_t>(type) < RE::TESPackage::PROCEDURE_LIST_COUNT ? listLength(lists[type]) : std::nullopt;
            removeSettler(ctx, state.settler);
            if (!length || index < 0 || static_cast<std::size_t>(index) >= *length) {
                return Step::fail(std::format("package {:08X} type {} runs procedure index {}, past its list ({})", package->GetFormID(), type, index, length ? *length : 0));
            }
            return Step::pass(std::format("package {:08X} type {}: procedure {} of {} is {:#x}", package->GetFormID(), type, index, *length, lists[type][index]));
        }
    }

    // ROCK's equip code: the functor template instances on a weapon of the probe's own, and Equip/Unequip/SetupWeaponEnchantment watched
    REBENCH_PROBE("R14", "mods-equip-code", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "ForEachStack with GetEquippedStackFunctor, FindEquippedExtraDataFunctor and GetCurrentWeaponHealthPctFunctor find the stack walked by hand "
                           "and GetEquippedItemHealth's health; Unequip with UnequipObjectFunctor and CompletelyRemoveWornFunctor take the weapon off; "
                           "EquipObject and the unequip run Equip, Unequip and SetupWeaponEnchantment on the player",
        },
        equipStep);

    // BGSStaticCollection's combined mesh name and InitItemImpl's slot
    REBENCH_PROBE("R14", "mods-scol", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "BuildCreatedNIFName writes SCOL\\<file>\\CM<id>.NIF for a form of Fallout4.esm; InitItemImplID is the collection's vtable slot 0x16",
        },
        scolStep);

    // F4SE's hook targets and Daytripper4's sites as the running game has them
    REBENCH_PROBE("R14", "mods-hook-targets", Safety::Safe,
        {
            .kind = Kind::Read,
            .description = "DoLoadControlMapFile, CreatePlayerControlHandlers and the Scaleform manager's constructor start with the game's own code or F4SE's "
                           "jump; the IsGodMode, event queue and compiled-file sites hold the game's call or a mod's redirect",
        },
        hookTargetsStep);

    // TESPackage's procedure lists, on a settler of the probe's own
    REBENCH_PROBE("R14", "mods-package-procedures", Safety::Mutating,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "each of the 52 procedure lists ends with 0x37; a settler's running procedure index lies inside its package's list",
        },
        packagesStep);
}
