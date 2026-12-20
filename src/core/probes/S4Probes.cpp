// Slice S4: the inventory and equipping. The probes that change an inventory use a vanilla weapon the player has none of,
// and take every copy of it away again when they end, however they end.

#include "core/common/CommonUtils.h"
#include "core/game/Equipping.h"
#include "core/game/Inventory.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <atomic>
#include <ranges>
#include <set>

namespace re_bench::probe
{
    namespace
    {
        using Item = RE::BGSInventoryItem;
        using Stack = RE::BGSInventoryItem::Stack;
        using ListEvent = RE::BGSInventoryListEvent::Event;
        using ListEventType = RE::BGSInventoryListEvent::Type;

        constexpr auto NONE = static_cast<std::uint32_t>(-1);

        /**
         * A weapon for a probe to add to the player's inventory. Its end removes every copy.
         */
        class GivenWeapon
        {
        public:
            explicit GivenWeapon(RE::TESObjectWEAP& weapon)
                : weapon(weapon)
            {}

            GivenWeapon(const GivenWeapon&) = delete;
            GivenWeapon& operator=(const GivenWeapon&) = delete;

            ~GivenWeapon()
            {
                take();
            }

            void take() const
            {
                auto& player = *RE::PlayerCharacter::GetSingleton();
                const auto stacks = f4cf::game::getInventoryStacks(player, weapon);
                for (const auto& stack : std::views::reverse(stacks)) {
                    f4cf::game::removeStack(player, stack);
                }
            }

            RE::TESObjectWEAP& weapon;
        };

        /**
         * A vanilla weapon the player has none of, null when it has one of each.
         */
        std::shared_ptr<GivenWeapon> findFreshWeapon()
        {
            // the 10mm pistol, the laser gun and the pipe gun
            for (const RE::TESFormID id : { 0x4822u, 0x9983Bu, 0x24F55u }) {
                auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                if (weapon && RE::PlayerCharacter::GetSingleton()->GetInventoryObjectCount(weapon) == 0) {
                    return std::make_shared<GivenWeapon>(*weapon);
                }
            }
            return nullptr;
        }

        /**
         * Keeps the events of an inventory list about one object, in the order they came.
         */
        class ListEvents final : public RE::BSTEventSink<ListEvent>
        {
        public:
            ListEvents(RE::BGSInventoryList& list, const RE::TESBoundObject& object)
                : _list(list),
                  _object(object)
            {
                _list.RegisterSink(this);
            }

            ~ListEvents() override
            {
                _list.UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const ListEvent& event, RE::BSTEventSource<ListEvent>*) override
            {
                if (event.objAffected == &_object) {
                    types.push_back(event.changeType.get());
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            [[nodiscard]] bool has(const ListEventType type) const
            {
                return std::ranges::find(types, type) != types.end();
            }

            std::vector<ListEventType> types;

        private:
            RE::BGSInventoryList& _list;
            const RE::TESBoundObject& _object;
        };

        /**
         * A stack of the probe's own, as the engine makes one on its stack to add it: CommonLib doesn't define Stack's
         * destructor, so it is laid out by hand. The engine copies it.
         */
        class OwnStack
        {
        public:
            explicit OwnStack(const std::uint32_t count)
                : _extra(new RE::ExtraDataList())
            {
                const auto vtable = Stack::VTABLE[0].address();
                const auto* extra = _extra.get();
                const std::uint32_t references = 1;
                std::memcpy(_bytes, &vtable, sizeof(vtable));
                std::memcpy(_bytes + 0x08, &references, sizeof(references));
                std::memcpy(_bytes + offsetof(Stack, extra), &extra, sizeof(extra));
                std::memcpy(_bytes + offsetof(Stack, count), &count, sizeof(count));
            }

            [[nodiscard]] const Stack& get() const
            {
                return *reinterpret_cast<const Stack*>(_bytes);
            }

        private:
            alignas(Stack) std::byte _bytes[sizeof(Stack)]{};
            RE::BSTSmartPointer<RE::ExtraDataList> _extra;
        };

        /**
         * Compares BGSInventoryList::GetCount with three others: the engine's TESObjectREFR::GetInventoryObjectCount and
         * GetItemCount, and the sum over the list. Gives what is wrong, nothing when all are the expected count.
         */
        std::string checkCount(const std::string_view when, RE::TESObjectWEAP& weapon, const std::uint32_t expected)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto& list = *player.inventoryList;
            const auto ported = list.GetCount(&weapon);
            const auto engine = player.GetInventoryObjectCount(&weapon);
            std::uint32_t papyrus = 0;
            player.GetItemCount(papyrus, &weapon, false);
            std::uint32_t sum = 0;
            for (const auto& item : list.data) {
                sum += item.object == &weapon ? item.GetCount() : 0;
            }
            if (ported == expected && engine == expected && papyrus == expected && sum == expected) {
                return {};
            }
            return std::format("{}: {} expected, GetCount {}, GetInventoryObjectCount {}, GetItemCount {}, the stacks {}", when, expected, ported, engine, papyrus, sum);
        }

        /**
         * The weapon's item in the player's inventory, null without one. Adding or removing any item may move it.
         */
        Item* findItem(const RE::TESObjectWEAP& weapon)
        {
            auto& data = RE::PlayerCharacter::GetSingleton()->inventoryList->data;
            const auto found = std::ranges::find_if(data, [&](const Item& item) {
                return item.object == &weapon;
            });
            return found != data.end() ? &*found : nullptr;
        }

        std::vector<Stack*> getStacks(const Item& item)
        {
            std::vector<Stack*> stacks;
            for (std::uint32_t i = 0; auto* stack = item.GetStackByID(i); ++i) {
                stacks.push_back(stack);
            }
            return stacks;
        }

        bool isEqual(const float a, const float b)
        {
            return f4cf::common::fEqual(a, b, 0.01f);
        }
    }

    // Every item the player carries, read by the ported functions and by its stacks
    REBENCH_PROBE("S4", "read-inventory", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the list's and the items' getters agree with the stacks on every item the player carries; -1 and 0 for one it has none of",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto* list = player.inventoryList;
            if (!list || list->data.empty()) {
                return Step::fail("the player carries nothing");
            }
            std::set<std::uint16_t> uniqueIDs;
            std::size_t stackCount = 0;
            std::size_t equippedCount = 0;
            std::uint32_t index = 0;
            for (const auto& item : list->data) {
                const auto name = std::format("item {:08X}", item.object->GetFormID());
                const auto stacks = getStacks(item);
                const auto equipped = std::ranges::find_if(stacks, [](const Stack* stack) {
                    return stack->IsEquipped();
                });
                const auto equippedID = item.GetEquippedStackID();
                if (list->FindItemIndex(item.object) != index++) {
                    return Step::fail(name + ": FindItemIndex gives another place");
                }
                if (list->GetCount(item.object) != item.GetCount() || list->GetQuestItemCount(item.object) > item.GetCount()) {
                    return Step::fail(name + ": a count is not its stacks'");
                }
                if (equipped == stacks.end() ? equippedID != NONE : equippedID >= stacks.size() || !stacks[equippedID]->IsEquipped()) {
                    return Step::fail(std::format("{}: GetEquippedStackID gives {}", name, static_cast<std::int32_t>(equippedID)));
                }
                for (std::uint32_t i = 0; i < stacks.size(); ++i) {
                    auto* extra = stacks[i]->extra.get();
                    if (item.GetExtraDataAt(i) != extra || item.IsEquipped(i) != stacks[i]->IsEquipped()) {
                        return Step::fail(std::format("{}: stack {} is read as another", name, i));
                    }
                    if (!extra) {
                        continue;
                    }
                    const auto* own = extra->GetByType<RE::ExtraInstanceData>();
                    const auto* mods = extra->GetByType<RE::BGSObjectInstanceExtra>();
                    if (extra->GetInstanceData() != (own ? own->data.get() : nullptr) || (mods && mods->GetNumMods(false) != mods->GetIndexData().size())) {
                        return Step::fail(std::format("{}: stack {}'s extra data is read as another", name, i));
                    }
                    for (const auto& mod : mods ? mods->GetIndexData() : std::span<RE::BGSMod::ObjectIndexData>{}) {
                        if (RE::BGSObjectInstanceExtra::GetModFromID(mod.objectID) != RE::TESForm::GetFormByID(mod.objectID)) {
                            return Step::fail(std::format("{}: GetModFromID({:08X})", name, mod.objectID));
                        }
                    }
                    if (RE::BGSInventoryItemUtils::GetInventoryValue(item.object, *extra) != item.GetInventoryValue(i, false)) {
                        return Step::fail(std::format("{}: stack {} has two values", name, i));
                    }
                    const std::string_view byExtra = item.GetDisplayFullName(*extra);
                    const std::string_view byStack = const_cast<Item&>(item).GetDisplayFullName(i);
                    if (byExtra != byStack) {
                        return Step::fail(std::format("{}: '{}' by its extra data, '{}' by its stack", name, byExtra, byStack));
                    }
                    if (const auto* unique = extra->GetByType<RE::ExtraUniqueID>()) {
                        uniqueIDs.insert(unique->uniqueID);
                    }
                }
                if (item.GetExtraDataAt(static_cast<std::uint32_t>(stacks.size())) || item.IsEquipped(static_cast<std::uint32_t>(stacks.size()))) {
                    return Step::fail(name + ": there is a stack past the last one");
                }
                stackCount += stacks.size();
                equippedCount += equipped != stacks.end() ? 1 : 0;
            }
            ctx.note("items", std::format("{}, {} stacks, {} equipped", list->data.size(), stackCount, equippedCount));
            const auto uniqueID = player.GetNextUniqueID();
            ctx.note("next unique ID", std::format("{}, {} in use", uniqueID, uniqueIDs.size()));
            if (uniqueID == 0 || uniqueIDs.contains(uniqueID)) {
                return Step::fail("GetNextUniqueID gives none, or one in use");
            }
            if (const auto fresh = findFreshWeapon(); fresh && (list->FindItemIndex(&fresh->weapon) != NONE || list->GetCount(&fresh->weapon) != 0)) {
                return Step::fail("the list has an item the player has none of");
            }
            return Step::pass(std::format("{} stacks of {} items", stackCount, list->data.size()));
        });

    // Adds and removes copies of a weapon through BGSInventoryList, each time with the counts of four others
    REBENCH_PROBE("S4", "add-and-remove", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSInventoryList's AddItem (both), AddItem_PostLock and RemoveFromItem change the counts the engine's other calls give, and send the list's events",
        },
        [](Context& ctx) -> Step {
            auto* list = RE::PlayerCharacter::GetSingleton()->inventoryList;
            const auto given = list ? findFreshWeapon() : nullptr;
            if (!given) {
                return Step::fail("no weapon the player has none of");
            }
            auto& weapon = given->weapon;
            const ListEvents events(*list, weapon);
            ctx.note("weapon", std::format("{:08X} {}", weapon.GetFormID(), weapon.GetFullName()));

            if (auto wrong = checkCount("at first", weapon, 0); !wrong.empty()) {
                return Step::fail(wrong);
            }
            list->AddItem(&weapon, 3, new RE::ExtraDataList());
            if (auto wrong = checkCount("after adding 3", weapon, 3); !wrong.empty()) {
                return Step::fail(wrong);
            }
            const auto index = list->FindItemIndex(&weapon);
            if (index >= list->data.size() || list->data[index].object != &weapon) {
                return Step::fail(std::format("FindItemIndex gives {} of {}", index, list->data.size()));
            }
            std::uint32_t oldCount = 0;
            std::uint32_t newCount = 0;
            list->AddItem(&weapon, OwnStack(2).get(), &oldCount, &newCount);
            if (oldCount != 3 || newCount != 5) {
                return Step::fail(std::format("AddItem of a stack says {} to {}, not 3 to 5", oldCount, newCount));
            }
            if (auto wrong = checkCount("after a stack of 2", weapon, 5); !wrong.empty()) {
                return Step::fail(wrong);
            }
            {
                const RE::BSAutoWriteLock lock{ list->rwLock };
                list->AddItem_PostLock(&weapon, OwnStack(1).get(), &oldCount, &newCount);
            }
            if (oldCount != 5 || newCount != 6) {
                return Step::fail(std::format("AddItem_PostLock says {} to {}, not 5 to 6", oldCount, newCount));
            }
            if (auto wrong = checkCount("after a stack of 1", weapon, 6); !wrong.empty()) {
                return Step::fail(wrong);
            }
            const auto remove = [&](const std::uint32_t count) {
                const RE::BSAutoWriteLock lock{ list->rwLock };
                return list->RemoveFromItem(&weapon, 0, count);
            };
            if (const auto removed = remove(4); removed != 4) {
                return Step::fail(std::format("RemoveFromItem of 4 took {}", removed));
            }
            if (auto wrong = checkCount("after removing 4", weapon, 2); !wrong.empty()) {
                return Step::fail(wrong);
            }
            if (const auto removed = remove(2); removed != 2) {
                return Step::fail(std::format("RemoveFromItem of the last 2 took {}", removed));
            }
            if (auto wrong = checkCount("after removing all", weapon, 0); !wrong.empty()) {
                return Step::fail(wrong);
            }
            if (list->FindItemIndex(&weapon) != NONE) {
                return Step::fail("the item is still in the list");
            }
            ctx.note("events", std::to_string(events.types.size()));
            if (!events.has(ListEventType::kAddNewItem) || !events.has(ListEventType::kChangedStack) || !events.has(ListEventType::kRemoveItem)) {
                return Step::fail("the list didn't send the events of a new item, a changed stack and a removed item");
            }
            return Step::pass("0, 3, 5, 6, 2 and 0 copies by all counts");
        });

    // The engine's functors on the stacks of a weapon of the probe's own, each write read back from the stacks
    REBENCH_PROBE("S4", "stack-functors", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the engine's compare and write functors find and change a stack; CompareList tells the stacks apart; MergeStacks joins equal ones",
        },
        [](Context& ctx) -> Step {
            auto* list = RE::PlayerCharacter::GetSingleton()->inventoryList;
            const auto given = list ? findFreshWeapon() : nullptr;
            if (!given) {
                return Step::fail("no weapon the player has none of");
            }
            auto& weapon = given->weapon;
            list->AddItem(&weapon, 3, new RE::ExtraDataList());
            const RE::ObjectRefHandle noOwner;
            const auto containerQualifier = RE::ComparisonQualifiers::GetContainerQualifier();
            const auto uiQualifier = RE::ComparisonQualifiers::GetUIQualifier();

            const RE::BSAutoWriteLock lock{ list->rwLock };
            auto* item = findItem(weapon);
            if (!item || getStacks(*item).size() != 1) {
                return Step::fail("3 copies aren't one stack");
            }

            // one copy of three gets a health of its own
            Item::CheckStackIDFunctor first{ 0 };
            Item::SetHealthFunctor halfHealth{ 0.5f };
            if (!item->FindAndWriteStackData(first, halfHealth, false, noOwner)) {
                return Step::fail("SetHealthFunctor found no stack");
            }
            auto stacks = getStacks(*item);
            if (stacks.size() != 2 || item->GetStackCount() != 2) {
                return Step::fail(std::format("{} stacks after SetHealthFunctor, GetStackCount {}", stacks.size(), item->GetStackCount()));
            }
            const auto isWhole = [](const Stack* stack) {
                return !stack->extra->HasType<RE::ExtraHealth>();
            };
            auto* whole = isWhole(stacks[0]) ? stacks[0] : stacks[1];
            auto* damaged = whole == stacks[0] ? stacks[1] : stacks[0];
            const auto* health = damaged->extra->GetByType<RE::ExtraHealth>();
            if (!health || !isEqual(health->health, 0.5f) || whole->count != 2 || damaged->count != 1) {
                return Step::fail("SetHealthFunctor didn't give one copy of three a health of 0.5");
            }
            if (!damaged->extra->IsDamaged() || damaged->extra->IsItemBroken() || whole->extra->IsDamaged() || whole->extra->IsItemBroken()) {
                return Step::fail("IsDamaged or IsItemBroken is wrong at half health");
            }
            if (!whole->extra->CompareList(*damaged->extra, containerQualifier) || !damaged->extra->CompareList(*whole->extra, containerQualifier) ||
                whole->extra->CompareList(*whole->extra, containerQualifier)) {
                return Step::fail("CompareList doesn't tell the damaged stack from the whole one");
            }

            // the damaged stack found by its type of extra data, then by its very list
            Item::HasExtraDataFunctor withHealth{ RE::EXTRA_DATA_TYPE::kHealth };
            Item::SetHealthFunctor broken{ 0.0f };
            if (!item->FindAndWriteStackData(withHealth, broken, true, noOwner) || !damaged->extra->IsItemBroken()) {
                return Step::fail("HasExtraDataFunctor didn't find the damaged stack to break");
            }
            Item::CheckExtraDataFunctor byList{ damaged->extra.get() };
            Item::ModCountFunctor twoMore{ 2 };
            twoMore.shouldSplitStacks = false;
            if (!item->FindAndWriteStackData(byList, twoMore, true, noOwner) || damaged->count != 3) {
                return Step::fail(std::format("ModCountFunctor of 2 leaves {} copies of 1", damaged->count));
            }

            // its flags: the lock by its bit, then the first equip slot, which makes it the equipped one
            for (const std::uint32_t bit : { 3u, 0u }) {
                Item::SetFlagFunctor setFlag{ bit, true };
                setFlag.shouldSplitStacks = false;
                item->FindAndWriteStackData(byList, setFlag, true, noOwner);
            }
            stacks = getStacks(*item);
            const auto damagedID = static_cast<std::uint32_t>(std::ranges::find(stacks, damaged) - stacks.begin());
            if (!damaged->flags.all(Stack::Flag::kEquipStateLocked, Stack::Flag::kSlotIndex1) || !item->IsEquipped(damagedID) || item->GetEquippedStackID() != damagedID) {
                return Step::fail(
                    std::format("SetFlagFunctor gives the flags {:#x}; GetEquippedStackID {} of {}", damaged->flags.underlying(), item->GetEquippedStackID(), damagedID));
            }
            Item::FindEquippedStackFunctor equipped;
            Item::ClearEquipFlagsFunctor clearFlags;
            clearFlags.shouldSplitStacks = false;
            if (!item->FindAndWriteStackData(equipped, clearFlags, true, noOwner) || damaged->flags.underlying() != 0 || item->GetEquippedStackID() != NONE) {
                return Step::fail("ClearEquipFlagsFunctor leaves flags on the stack FindEquippedStackFunctor finds");
            }

            // one copy split off the whole stack, the same in all: a menu's one, and MergeStacks' too
            Item::CheckExtraDataFunctor byWholeList{ whole->extra.get() };
            Item::ModCountFunctor nothing{ 0 };
            item->FindAndWriteStackData(byWholeList, nothing, true, noOwner);
            stacks = getStacks(*item);
            const auto copy = std::ranges::find_if(stacks, [&](const Stack* stack) {
                return stack != whole && stack != damaged;
            });
            if (stacks.size() != 3 || copy == stacks.end()) {
                return Step::fail(std::format("{} stacks after splitting a copy off", stacks.size()));
            }
            Item::IsUIEquivalentStackFunctor likeWhole{ whole };
            RE::BGSInventoryItem::StackDataCompareFunctor& compare = likeWhole;
            if (!compare.CompareData(**copy) || compare.CompareData(*damaged) || compare.CompareData(*whole)) {
                return Step::fail("IsUIEquivalentStackFunctor doesn't match the copy alone");
            }
            if (whole->extra->CompareList(*(*copy)->extra, uiQualifier) || whole->extra->CompareList(*(*copy)->extra, containerQualifier) ||
                !whole->extra->CompareList(*damaged->extra, uiQualifier)) {
                return Step::fail("CompareList doesn't tell equal from damaged by the UI's qualifier");
            }
            const float weight = item->GetTotalWeight();
            ctx.note("weight", std::format("{:.2f} for {} of {:.2f}", weight, item->GetCount(), weapon.weaponData.weight));
            if (item->GetCount() != 5 || !isEqual(weight, 5.0f * weapon.weaponData.weight)) {
                return Step::fail("GetTotalWeight isn't five times the weapon's");
            }
            item->MergeStacks();
            stacks = getStacks(*item);
            if (stacks.size() != 2 || item->GetCount() != 5) {
                return Step::fail(std::format("{} stacks of {} copies after MergeStacks", stacks.size(), item->GetCount()));
            }
            return Step::pass();
        });

    // Extra data lists of the probe's own: what is set is read back as the class the engine names, and by its copy
    REBENCH_PROBE("S4", "extra-data", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ammo count, unique ID, favorite, leveled item and outfit set on a list of the probe's own read back, also from the engine's CopyList of it",
        },
        [](Context&) -> Step {
            constexpr RE::TESFormID LIST_ID = 0x1234;
            constexpr RE::TESFormID OUTFIT_ID = 0x5678;
            constexpr std::uint32_t BASE_ID = 0x4822;

            const RE::BSTSmartPointer<RE::ExtraDataList> list(new RE::ExtraDataList());
            list->SetAmmoCount(7);
            list->SetUniqueID(9, BASE_ID);
            list->SetFavorite(3);
            list->AddExtra(new RE::ExtraLeveledItem(LIST_ID));
            list->AddExtra(new RE::ExtraOutfitItem(OUTFIT_ID));

            const auto* ammo = list->GetByType<RE::ExtraAmmo>();
            const auto* unique = list->GetByType<RE::ExtraUniqueID>();
            const auto* favorite = list->GetByType<RE::ExtraFavorite>();
            for (const auto& [object, expected] : { std::pair<const void*, std::string_view>{ ammo, "ExtraAmmo" },
                     { unique, "ExtraUniqueID" },
                     { favorite, "ExtraFavorite" },
                     { list->GetByType<RE::ExtraLeveledItem>(), "ExtraLeveledItem" },
                     { list->GetByType<RE::ExtraOutfitItem>(), "ExtraOutfitItem" } }) {
                const auto rtti = object ? re::rttiName(object) : std::nullopt;
                if (!rtti || rtti->name != expected) {
                    return Step::fail(std::format("the list's {} is {}", expected, rtti ? rtti->name : "missing"));
                }
            }
            std::uint16_t uniqueID = 0;
            std::uint32_t baseID = 0;
            list->GetUniqueID(uniqueID, baseID);
            if (ammo->count != 7 || list->GetAmmoCount() != 7) {
                return Step::fail(std::format("an ammo count of 7 reads {} and {}", ammo->count, list->GetAmmoCount()));
            }
            if (uniqueID != 9 || baseID != BASE_ID || unique->uniqueID != 9 || unique->baseID != BASE_ID) {
                return Step::fail(std::format("unique ID 9 of {:X} reads {} of {:X}", BASE_ID, uniqueID, baseID));
            }
            if (favorite->quickkeyIndex != 3 || !list->IsFavorite()) {
                return Step::fail("SetFavorite(3) doesn't make a favorite of slot 3");
            }

            const RE::BSTSmartPointer<RE::ExtraDataList> copy(new RE::ExtraDataList());
            copy->CopyList(list.get());
            const auto* copiedAmmo = copy->GetByType<RE::ExtraAmmo>();
            const auto* copiedItem = copy->GetByType<RE::ExtraLeveledItem>();
            const auto* copiedOutfit = copy->GetByType<RE::ExtraOutfitItem>();
            if (!copiedAmmo || !copiedItem || !copiedOutfit || copiedAmmo == ammo) {
                return Step::fail("CopyList left one out");
            }
            if (copiedAmmo->count != 7 || copiedItem->levItem != LIST_ID || copiedOutfit->outfit != OUTFIT_ID) {
                return Step::fail(std::format("the engine's copy has {}, {:X} and {:X}", copiedAmmo->count, copiedItem->levItem, copiedOutfit->outfit));
            }

            list->SetAmmoCount(0);
            list->SetUniqueID(0, 0);
            list->SetFavorite(-2);
            if (list->HasType<RE::ExtraAmmo>() || list->HasType<RE::ExtraUniqueID>() || list->IsFavorite()) {
                return Step::fail("0, 0 and -2 don't take the ammo count, the unique ID and the favorite away");
            }
            RE::ObjectRefHandle frame;
            if (list->GetPrimitive() || list->GetInstanceData() || list->GetPowerArmorHandle(frame) || frame || list->IsDamaged() || list->IsItemBroken()) {
                return Step::fail("a list without them has a primitive, instance data, a power armor or a health");
            }
            return Step::pass();
        });

    // What the ported form functions answer, against the records they answer from
    REBENCH_PROBE("S4", "forms", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "recipes, object mods, leveled lists, weapons and armors answer as their records say",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* data = RE::TESDataHandler::GetSingleton();

            int recipes = 0;
            int passing = 0;
            for (auto* recipe : data->GetFormArray<RE::BGSConstructibleObject>()) {
                const auto* created = recipe ? recipe->createdItem : nullptr;
                if (!created || created->Is(RE::ENUM_FORM_ID::kFLST)) {
                    continue;
                }
                const auto* found = RE::BGSConstructibleObject::FindRecipeForCreatedForm(created);
                if (!found || (found->createdItem != created && !(found->createdItem && found->createdItem->Is(RE::ENUM_FORM_ID::kFLST)))) {
                    return Step::fail(std::format("no recipe found for what {:08X} makes", recipe->GetFormID()));
                }
                const bool passes = recipe->PlayerPassesConditions();
                if (passes != (!recipe->conditions || recipe->conditions.IsTrue(&player, &player))) {
                    return Step::fail(std::format("PlayerPassesConditions of {:08X}", recipe->GetFormID()));
                }
                passing += passes ? 1 : 0;
                if (++recipes == 200) {
                    break;
                }
            }
            ctx.note("recipes", std::format("{}, {} pass", recipes, passing));

            int mods = 0;
            for (const auto* mod : data->GetFormArray<RE::BGSMod::Attachment::Mod>()) {
                if (!mod) {
                    continue;
                }
                using Container = RE::BGSMod::Container;
                using BlockID = RE::BGSMod::Property::BLOCKIDS;
                const Container& container = *mod;
                const auto properties = container.GetBuffer<RE::BGSMod::Property::Mod>(static_cast<std::uint8_t>(BlockID::kPMOD));
                const auto attachments = container.GetBuffer<RE::BGSMod::Attachment::Instance>(static_cast<std::uint8_t>(BlockID::kOMOD));
                Container::Data read{};
                container.GetData(read);
                if (read.propertyModCount != properties.size() || read.attachmentCount != attachments.size() || (!properties.empty() && read.propertyMods != properties.data()) ||
                    RE::BGSObjectInstanceExtra::GetModFromID(mod->GetFormID()) != mod) {
                    return Step::fail(std::format("object mod {:08X}: {} and {} read for {} and {}",
                        mod->GetFormID(),
                        read.propertyModCount,
                        read.attachmentCount,
                        properties.size(),
                        attachments.size()));
                }
                // a copy of the probe's own, of a mod that has properties
                if (mods == 0 && !properties.empty()) {
                    Container copy{};
                    Container::Data copied{};
                    copy.Set(read);
                    copy.GetData(copied);
                    const bool isSame =
                        copied.propertyModCount == read.propertyModCount && copied.propertyMods != read.propertyMods && copied.propertyMods->target == read.propertyMods->target;
                    copy.FreeBuffer();
                    if (!isSame || copy.buffer) {
                        return Step::fail(std::format("object mod {:08X}: Set doesn't copy it, or FreeBuffer doesn't free the copy", mod->GetFormID()));
                    }
                    ++mods;
                } else if (mods > 0) {
                    ++mods;
                }
            }
            ctx.note("object mods", std::to_string(mods));
            if (RE::BGSObjectInstanceExtra::GetModFromID(player.GetFormID())) {
                return Step::fail("the player is an object mod");
            }

            int useAll = 0;
            for (auto* leveled : data->GetFormArray<RE::TESLevItem>()) {
                const bool flag = leveled && (static_cast<std::uint8_t>(leveled->llFlags) & std::to_underlying(RE::TESLeveledList::Flag::kUseAll));
                if (leveled && leveled->GetUseAll() != flag) {
                    return Step::fail(std::format("leveled list {:08X}: GetUseAll isn't its flag", leveled->GetFormID()));
                }
                useAll += flag ? 1 : 0;
            }
            ctx.note("leveled lists that use all", std::to_string(useAll));

            int projectiles = 0;
            for (auto* weapon : data->GetFormArray<RE::TESObjectWEAP>()) {
                if (!weapon) {
                    continue;
                }
                const auto& record = weapon->weaponData;
                const auto* own = record.rangedData ? record.rangedData->overrideProjectile : nullptr;
                const auto* expected = own ? own : record.ammo ? record.ammo->data.projectile : nullptr;
                const auto* projectile = weapon->GetProjectile(record.ammo, nullptr);
                if (projectile != expected || weapon->GetProjectile(record.ammo, &record) != expected || (projectile && !projectile->Is(RE::ENUM_FORM_ID::kPROJ))) {
                    return Step::fail(std::format("weapon {:08X}: GetProjectile", weapon->GetFormID()));
                }
                const float zoom = record.zoomData ? record.zoomData->zoomData.fovMult : 1.0f;
                if (const float read = weapon->GetIronSightFOV(nullptr); !isEqual(read, zoom) || !isEqual(weapon->GetIronSightFOV(&record), zoom)) {
                    return Step::fail(std::format("weapon {:08X}: its field of view multiplier is {}, not {}", weapon->GetFormID(), read, zoom));
                }
                if (RE::BGSEquipType::GetEquipSlotForForm(weapon, nullptr) != weapon->BGSEquipType::equipSlot) {
                    return Step::fail(std::format("weapon {:08X}: GetEquipSlotForForm isn't its record's slot", weapon->GetFormID()));
                }
                projectiles += projectile ? 1 : 0;
            }
            ctx.note("weapons with a projectile", std::to_string(projectiles));

            const auto* head = RE::ActorValue::GetSingleton()->perceptionCondition;
            int helmets = 0;
            int armors = 0;
            for (auto* armor : data->GetFormArray<RE::TESObjectARMO>()) {
                if (!armor) {
                    continue;
                }
                const bool protects = armor->Protects(head, false);
                if (!protects && armor->Protects(head, true)) {
                    return Step::fail(std::format("armor {:08X} protects the head alone, but not the head", armor->GetFormID()));
                }
                ++armors;
                helmets += protects ? 1 : 0;
            }
            ctx.note("armors", std::format("{}, {} for the head", armors, helmets));
            return recipes > 0 && mods > 0 && useAll > 0 && projectiles > 0 && helmets > 0 && helmets < armors ? Step::pass() : Step::fail("one kind of form answers nothing");
        });

    namespace
    {
        /**
         * Keeps whether the player's equip events of one object came: equipped, then unequipped.
         */
        class EquipEvents final : public RE::BSTEventSink<RE::TESEquipEvent>
        {
        public:
            explicit EquipEvents(const std::uint32_t object)
                : _object(object)
            {
                RE::TESEquipEvent::GetEventSource()->RegisterSink(this);
            }

            ~EquipEvents() override
            {
                RE::TESEquipEvent::GetEventSource()->UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent& event, RE::BSTEventSource<RE::TESEquipEvent>*) override
            {
                if (event.actor.get() == RE::PlayerCharacter::GetSingleton() && event.baseObject == _object) {
                    ++(event.equipped ? equipped : unequipped);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            std::atomic<int> equipped = 0;
            std::atomic<int> unequipped = 0;

        private:
            std::uint32_t _object;
        };

        struct EquipState
        {
            std::shared_ptr<GivenWeapon> given;
            std::shared_ptr<EquipEvents> events;
            // what the player held before, equipped again at the end
            RE::TESBoundObject* held = nullptr;
            std::uint32_t since = 0;
        };

        const RE::BGSEquipIndex WEAPON_INDEX{ 0 };

        /**
         * What the player has equipped as a weapon, by the engine's GetEquippedItem.
         */
        RE::TESForm* getEquippedWeapon()
        {
            return RE::PlayerCharacter::GetSingleton()->GetEquippedItem(WEAPON_INDEX).object;
        }

        /**
         * The checks of a weapon the player has just equipped. Gives what is wrong, nothing when all is right.
         */
        std::string checkEquipped(Context& ctx, RE::TESObjectWEAP& weapon)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto* item = findItem(weapon);
            const auto stackID = item ? item->GetEquippedStackID() : NONE;
            if (stackID == NONE || !item->IsEquipped(stackID)) {
                return "the item has no equipped stack";
            }
            const auto held = player.GetCurrentWeapon(WEAPON_INDEX);
            if (held.object != &weapon) {
                return "GetCurrentWeapon gives another weapon";
            }
            const float health = player.GetEquippedItemHealth(WEAPON_INDEX);
            ctx.note("health", std::format("{:.2f}", health));
            if (!isEqual(health, 1.0f)) {
                return std::format("GetEquippedItemHealth is {}", health);
            }

            // its slot, both ways, from the bit the stack has
            const auto slotBits = item->GetStackByID(stackID)->flags.underlying() & std::to_underlying(Stack::Flag::kSlotMask);
            const auto bit = static_cast<std::uint32_t>(std::countr_zero(static_cast<unsigned>(slotBits)));
            const RE::BGSObjectInstance instance{ &weapon, held.instanceData.get() };
            const auto* slot = RE::BGSEquipType::GetEquipSlot(instance, bit);
            const auto rtti = slot ? re::rttiName(slot) : std::nullopt;
            if (!rtti || rtti->name != "BGSEquipSlot" || RE::BGSEquipType::GetEquipSlotIndex(instance, slot) != bit) {
                return std::format("bit {}'s slot is {}, of index {}", bit, rtti ? rtti->name : "none", RE::BGSEquipType::GetEquipSlotIndex(instance, slot));
            }

            // the inventory handle the game keeps for an equipped item
            const auto* handles = RE::BGSInventoryInterface::GetSingleton();
            for (const auto& agent : handles->agentArray) {
                if (agent.refCount == 0 || agent.itemOwner.get().get() != &player || handles->RequestInventoryItem(agent.handleID) != item) {
                    continue;
                }
                RE::BGSInventoryInterface::EquippedItemData read;
                handles->GetEquippedItemData(agent.handleID, stackID, read);
                if (read.item.object != &weapon || read.count != 1 || read.equipSlots != static_cast<std::uint32_t>(slotBits) || read.equipStateLocked) {
                    return std::format("GetEquippedItemData: {} copies, slots {:#x}", read.count, read.equipSlots);
                }
                using Result = RE::ActorEquipManager::CanEquipResult;
                if (const auto result = RE::ActorEquipManager::GetSingleton()->CanEquip(&player, agent.handleID, stackID); result != Result::kSuccess) {
                    return std::format("CanEquip answers {}", std::to_underlying(result));
                }
                RE::InventoryUserUIInterfaceEntry entry{};
                entry.invHandle.id = agent.handleID;
                entry.stackIndex.push_back(static_cast<std::uint16_t>(stackID));
                const RE::InventoryItemDisplayData shown{ RE::ObjectRefHandle{ &player }, entry };
                ctx.note("in a menu", std::format("state {}, filter {:#x}", shown.equipState, shown.filterFlag));
                const auto state = static_cast<RE::EQUIP_TYPE>(shown.equipState);
                if ((state != RE::EQUIP_TYPE::kRightHandEquip && state != RE::EQUIP_TYPE::kBothHandEquip) ||
                    !(shown.filterFlag & std::to_underlying(RE::ITEM_CHANGE_FILTER::kWeapons))) {
                    return "a menu would not show it as an equipped weapon";
                }
                return {};
            }
            return "the equipped item has no inventory handle";
        }
    }

    // Equips a weapon of the probe's own and unequips it by UnequipItem, seen by the engine's equip events
    REBENCH_PROBE("S4", "equip-and-unequip", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "a weapon equipped by EquipObject is what GetEquippedItem gives, with its health, slot, handle and menu state; UnequipItem takes it off; the equip "
                           "events say the same",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* manager = RE::ActorEquipManager::GetSingleton();
            auto& state = ctx.state<EquipState>();
            if (ctx.step() == 0) {
                state.given = findFreshWeapon();
                if (!state.given) {
                    return Step::fail("no weapon the player has none of");
                }
                auto* held = getEquippedWeapon();
                state.held = held ? held->As<RE::TESBoundObject>() : nullptr;
                state.events = std::make_shared<EquipEvents>(state.given->weapon.GetFormID());
                auto& weapon = state.given->weapon;
                ctx.note("weapon", std::format("{:08X} {}", weapon.GetFormID(), weapon.GetFullName()));
                f4cf::game::addToInventory(player, weapon, 1);
                const auto* item = findItem(weapon);
                auto* extra = item ? item->GetExtraDataAt(0) : nullptr;
                const RE::BGSObjectInstance instance{ &weapon, extra ? extra->GetInstanceData() : nullptr };
                manager->EquipObject(&player, instance, 0, 1, nullptr, false, false, false, true, false);
                return Step::next();
            }
            if (!state.given) {
                return Step::fail("the probe's state is gone");
            }
            auto& weapon = state.given->weapon;
            if (state.since == 0) {
                // equipped, and its event sent
                if (getEquippedWeapon() != &weapon || state.events->equipped == 0) {
                    return Step::next();
                }
                if (auto wrong = checkEquipped(ctx, weapon); !wrong.empty()) {
                    return Step::fail(wrong);
                }
                // the request is seen in the flags the process keeps until it has rebuilt the 3D
                auto* process = player.currentProcess ? player.currentProcess->middleHigh : nullptr;
                if (!process) {
                    return Step::fail("the player has no process");
                }
                const auto flagsBefore = process->update3DModel;
                player.RedressIfNeeded(false);
                const auto flagsAfter = process->update3DModel;
                ctx.note("3D update flags", std::format("{:#x} to {:#x}", flagsBefore, flagsAfter));
                if ((flagsAfter & 0x41) != 0x41) {
                    return Step::fail("RedressIfNeeded asks for no 3D update");
                }
                std::optional<RE::EquippedItem> equipped;
                {
                    const RE::BSAutoLock lock{ process->equippedItemsLock };
                    for (const auto& item : process->equippedItems) {
                        if (item.item.object == &weapon) {
                            equipped.emplace(item);
                        }
                    }
                }
                if (!equipped) {
                    return Step::fail("the process has no such equipped item");
                }
                manager->UnequipItem(&player, *equipped, false);
                state.since = ctx.frame();
                return Step::next();
            }
            if (getEquippedWeapon() == &weapon || state.events->unequipped == 0) {
                return Step::next();
            }
            const auto* item = findItem(weapon);
            if (!item || item->GetEquippedStackID() != NONE || player.GetCurrentWeapon(WEAPON_INDEX).object == &weapon) {
                return Step::fail("the weapon is gone, or still marked as equipped");
            }
            ctx.note("events", std::format("{} equipped, {} unequipped", state.events->equipped.load(), state.events->unequipped.load()));
            state.given->take();
            if (state.held) {
                if (const auto stacks = f4cf::game::getInventoryStacks(player, *state.held); !stacks.empty()) {
                    f4cf::game::equipStack(player, stacks.front());
                }
            }
            return Step::pass(std::format("off {} frames after UnequipItem", ctx.frame() - state.since));
        });

#ifdef ENABLE_FALLOUT_VR
    namespace
    {
        enum class SiteState
        {
            Own,
            Redirected,
            Wrong
        };

        /**
         * What is at a call site now: the game's call, one to code outside the exe, which is another mod's, or neither.
         */
        SiteState readSite(const RE::VRHookSites::CallSite& site)
        {
            if (site.Verify()) {
                return SiteState::Own;
            }
            std::int32_t rel = 0;
            std::memcpy(&rel, reinterpret_cast<const void*>(site.address() + 1), sizeof(rel));
            const auto target = site.address() + 5 + rel;
            const auto base = REL::Module::get().base();
            std::uint32_t header = 0;
            std::uint32_t imageSize = 0;
            std::memcpy(&header, reinterpret_cast<const void*>(base + 0x3C), sizeof(header));
            std::memcpy(&imageSize, reinterpret_cast<const void*>(base + header + 0x50), sizeof(imageSize));
            const bool isCall = *reinterpret_cast<const std::uint8_t*>(site.address()) == 0xE8;
            return isCall && (target < base || target >= base + imageSize) ? SiteState::Redirected : SiteState::Wrong;
        }

        SiteState readSite(const RE::VRHookSites::PatchSite& site)
        {
            return site.Verify() ? SiteState::Own : SiteState::Wrong;
        }
    }

    // The call and patch sites of equipping are the game's own, or a call that another mod has redirected
    REBENCH_PROBE("S4", "equip-sites", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "VRHookSites' equip, recoil, weapon alpha and inventory 3D sites are the game's own, or a call another mod redirected",
        },
        [](Context& ctx) -> Step {
            using namespace RE::VRHookSites;
            const std::pair<std::string_view, SiteState> sites[]{
                { "ToggleEquipItemGetSlot", readSite(ToggleEquipItemGetSlot) },
                { "ToggleEquipItemQueues", readSite(ToggleEquipItemQueues) },
                { "EquipSpellRestoreOneHand", readSite(EquipSpellRestoreOneHand) },
                { "EquipItemRestoreOneHand", readSite(EquipItemRestoreOneHand) },
                { "UnequipSpellRestoreOneHand", readSite(UnequipSpellRestoreOneHand) },
                { "UnequipItemRestoreOneHand", readSite(UnequipItemRestoreOneHand) },
                { "UnequipStackGetSlot", readSite(UnequipStackGetSlot) },
                { "EquippedModelFindExtra", readSite(EquippedModelFindExtra) },
                { "WeaponFireRecoil", readSite(WeaponFireRecoil) },
                { "Inventory3DComposite", readSite(Inventory3DComposite) },
                { "EquipItemGetSlot", readSite(EquipItemGetSlot) },
                { "PlayerWeaponAlpha", readSite(PlayerWeaponAlpha) },
            };
            std::string wrong;
            std::string redirected;
            for (const auto& [name, state] : sites) {
                if (state != SiteState::Own) {
                    (state == SiteState::Wrong ? wrong : redirected) += std::format("{} ", name);
                }
            }
            ctx.note("sites", std::format("{}, redirected by a mod: {}", std::size(sites), redirected.empty() ? "none" : redirected));
            return wrong.empty() ? Step::pass() : Step::fail("not the game's own: " + wrong);
        });
#endif
}
