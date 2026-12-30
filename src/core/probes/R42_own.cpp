// Calls of the bench's own on things it makes or puts back: script types, forms, the delayed script actions and the precomputed visibility.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/BSPreCulledObjects.h"
#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"
#include "RE/Bethesda/BSScript/ObjectTypeInfo.h"
#include "RE/Bethesda/BSScript/PropertyGroupInfo.h"
#include "RE/Bethesda/GameScript.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/Script.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESForms.h"

#include "core/probes/R42_common.h"

namespace re_bench::probe::r42
{
    namespace
    {
        namespace bs = RE::BSScript;

        // ---- script types

        using Groups = RE::BSTArray<RE::BSTSmartPointer<bs::PropertyGroupInfo>>;
        using Order = bs::ObjectTypeInfo::ParentTraversalOrder;
        using TypePointer = RE::BSTSmartPointer<bs::ObjectTypeInfo>;

        /**
         * A group the merge has to make: its name, and the interned texts of the properties' names.
         */
        struct Expected
        {
            RE::BSFixedString name;
            std::vector<const char*> properties;
        };

        Expected& groupOf(std::vector<Expected>& a_groups, const RE::BSFixedString& a_name)
        {
            for (auto& group : a_groups) {
                if (group.name == a_name) {
                    return group;
                }
            }
            return a_groups.emplace_back(a_name);
        }

        /**
         * Adds what the merge of a type has to give: its own groups, or, for a type without any, one group of all its properties under the
         * name that stands for no group.
         */
        void expectGroups(std::vector<Expected>& a_groups, const bs::ObjectTypeInfo& a_type, const Order a_order)
        {
            static REL::Relocation<RE::BSFixedString*> ungrouped{ REL::RelocationID(45802, 2712212) };
            const auto* parent = a_type.parentTypeInfo.get();
            if (parent && a_order == Order::kParentsFirst) {
                expectGroups(a_groups, *parent, a_order);
            }
            for (const auto& own : a_type.propertyGroups) {
                if (own) {
                    auto& group = groupOf(a_groups, own->groupName);
                    for (const auto& name : own->propertyNames) {
                        group.properties.push_back(name.c_str());
                    }
                }
            }
            if (a_type.propertyGroups.empty() && a_type.GetNumProperties() > 0) {
                auto& group = groupOf(a_groups, *ungrouped);
                const auto* property = a_type.GetPropertyIter();
                for (std::uint32_t i = 0; i < a_type.GetNumProperties(); ++i) {
                    group.properties.push_back(property[i].name.c_str());
                }
            }
            if (parent && a_order == Order::kParentsLast) {
                expectGroups(a_groups, *parent, a_order);
            }
        }

        /**
         * What is wrong with merged groups, or nothing. The order of the groups counts, that of the names in one doesn't.
         */
        std::string wrongGroups(const Groups& a_groups, std::vector<Expected>& a_expected)
        {
            if (a_groups.size() != a_expected.size()) {
                return std::format("{} groups, not {}", a_groups.size(), a_expected.size());
            }
            for (std::uint32_t i = 0; i < a_groups.size(); ++i) {
                auto& expected = a_expected[i];
                if (!a_groups[i] || a_groups[i]->groupName != expected.name) {
                    return std::format("group {} isn't \"{}\"", i, expected.name.c_str());
                }
                std::vector<const char*> names;
                for (const auto& name : a_groups[i]->propertyNames) {
                    names.push_back(name.c_str());
                }
                std::ranges::sort(names);
                std::ranges::sort(expected.properties);
                if (names != expected.properties) {
                    return std::format("group \"{}\" has {} names, not the {} it should have", expected.name.c_str(), names.size(), expected.properties.size());
                }
            }
            return {};
        }

        /**
         * What is wrong with the merges of one type, in each order into a filled array and once more into the result, or nothing.
         */
        std::string wrongMerges(const bs::ObjectTypeInfo& a_type)
        {
            Groups groups;
            for (const auto order : { Order::kThisOnly, Order::kParentsFirst, Order::kParentsLast }) {
                std::vector<Expected> expected;
                expectGroups(expected, a_type, order);
                a_type.MergePropertyGroups(groups, order);
                if (const auto wrong = wrongGroups(groups, expected); !wrong.empty()) {
                    return std::format("MergePropertyGroups in order {}: {}", std::to_underlying(order), wrong);
                }
                expectGroups(expected, a_type, order);
                a_type.MergePropertyGroupsImpl(groups, order);
                if (const auto wrong = wrongGroups(groups, expected); !wrong.empty()) {
                    return std::format("MergePropertyGroupsImpl in order {}: {}", std::to_underlying(order), wrong);
                }
            }
            return {};
        }

        bool parentHasProperties(const bs::ObjectTypeInfo& a_type)
        {
            for (const auto* parent = a_type.parentTypeInfo.get(); parent; parent = parent->parentTypeInfo.get()) {
                if (parent->GetNumProperties() > 0) {
                    return true;
                }
            }
            return false;
        }

        /**
         * The loaded script types with properties, up to a number of those whose parents have some too and of the others.
         */
        std::vector<TypePointer> typesWithProperties(bs::Internal::VirtualMachine& a_machine)
        {
            constexpr std::uint32_t MOST = 60;
            std::vector<TypePointer> types;
            std::array<std::uint32_t, 2> taken{};
            const RE::BSAutoLock lock{ a_machine.typeInfoLock };
            for (const auto& [name, type] : a_machine.objectTypeMap) {
                if (type && type->Valid() && type->GetNumProperties() > 0 && taken[parentHasProperties(*type) ? 1 : 0]++ < MOST) {
                    types.push_back(type);
                }
            }
            return types;
        }

        Step propertyGroups(Context&)
        {
            auto* game = RE::GameVM::GetSingleton();
            auto* machine = game ? static_cast<bs::Internal::VirtualMachine*>(game->GetVM().get()) : nullptr;
            if (!machine) {
                return Step::fail("there is no script machine");
            }
            const auto types = typesWithProperties(*machine);
            std::uint32_t withParents = 0;
            std::uint32_t withGroups = 0;
            for (const auto& type : types) {
                if (const auto wrong = wrongMerges(*type); !wrong.empty()) {
                    return Step::fail(std::format("{}: {}", type->name.c_str(), wrong));
                }
                withParents += parentHasProperties(*type) ? 1 : 0;
                withGroups += type->propertyGroups.empty() ? 0 : 1;
            }
            return withParents > 0
                       ? Step::pass(
                             std::format("the groups of {} types are right, {} with properties of parents and {} with groups of their own", types.size(), withParents, withGroups))
                       : Step::skip(std::format("none of the {} loaded types has a parent with properties", types.size()));
        }

        REBENCH_PROBE("R42", "property-groups", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = "world",
                .description =
                    "the merged property groups of loaded script types have the properties of the type, and those of its parents where asked for, twice after one more merge",
            },
            propertyGroups);

        // ---- forms

        /**
         * A form of the bench's own from its factory. It has no form ID and stays for the session, as nothing deletes one that isn't in the
         * game's data.
         */
        template <class T>
        T* makeForm()
        {
            auto* factory = RE::ConcreteFormFactory<T>::GetFormFactory();
            return factory ? factory->Create() : nullptr;
        }

        Step ownForms(Context&)
        {
            static auto* misc = makeForm<RE::TESObjectMISC>();
            static auto* list = makeForm<RE::TESLevItem>();
            auto* cap = RE::TESForm::GetFormByID<RE::TESBoundObject>(0xF);
            if (!misc || !list || !cap) {
                return Step::fail("the forms can't be made");
            }
            const auto& messages = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSMessage>();
            if (messages.empty()) {
                return Step::fail("the game has no messages");
            }

            auto& value = static_cast<RE::TESValueForm*>(misc)->value;
            auto& weight = static_cast<RE::TESWeightForm*>(misc)->weight;
            auto& model = static_cast<RE::TESModel&>(*misc);
            auto& message = static_cast<RE::BGSFeaturedItemMessage*>(misc)->featuredItemMessage;
            const auto hasName = [] {
                return RE::TESFullName::GetFullName(*misc).length() > 0;
            };
            const auto hasSparseName = [] {
                return RE::TESFullName::GetSparseFullNameMap().contains(misc);
            };
            // the counts stand for textures and add-ons that aren't there, as their arrays are null
            value = 1234;
            weight = 5.5F;
            model.numTextures = 2;
            model.numTexturesSRGB = 1;
            model.numAddons = 2;
            message = messages[0];
            RE::TESFullName::SetFullName(*misc, "RE Bench");
            RE::BGSLocalizedString sparse;
            sparse = std::string_view("RE Bench");
            RE::TESFullName::SetSparseFullName(misc, sparse);
            if (!hasName() || !hasSparseName()) {
                return Step::fail("the item takes no name");
            }
            misc->ClearDataAllComponents();
            if (hasSparseName() || message || model.numTextures != 0 || model.numTexturesSRGB != 0 || model.numAddons != 0) {
                return Step::fail(std::format("ClearDataAllComponents leaves: the sparse name {}, the message {}, {} textures, {} add-ons",
                    hasSparseName(),
                    message != nullptr,
                    model.numTextures,
                    model.numAddons));
            }
            if (!hasName() || value != 1234 || !isNear(weight, 5.5F)) {
                return Step::fail(std::format("ClearDataAllComponents takes a plain value: the name is there {}, the value is {}, the weight {:.2f}", hasName(), value, weight));
            }
            misc->InitializeDataAllComponents();
            if (hasName() || value != 0 || !isNear(weight, 0.0F)) {
                return Step::fail(std::format("InitializeDataAllComponents leaves: a name {}, the value {}, the weight {:.2f}", hasName(), value, weight));
            }

            auto& entries = static_cast<RE::TESLeveledList&>(*list);
            entries.AddLeveledObject(1, 1, 0, cap, nullptr);
            entries.AddLeveledObject(5, 2, 0, cap, nullptr);
            const auto added = entries.baseListCount;
            if (added != 2 || !entries.leveledLists) {
                return Step::fail(std::format("the list has {} entries of 2", added));
            }
            entries.FreeLeveledList();
            if (entries.baseListCount != 0 || entries.scriptListCount != 0 || entries.leveledLists || entries.scriptAddedLists) {
                return Step::fail(std::format("FreeLeveledList leaves {} entries, or their memory", entries.baseListCount));
            }
            return Step::pass(
                "ClearDataAllComponents takes the sparse name, the message and the model's counts and leaves the name, the value and the weight, which "
                "InitializeDataAllComponents takes, and FreeLeveledList takes the list's 2 entries");
        }

        REBENCH_PROBE("R42", "own-forms", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = "world",
                .description = "an own item loses what its components hold, then its name, value and weight, and an own leveled list its entries",
            },
            ownForms);

        // ---- the delayed script actions

        struct RefList
        {
            const void* reference;
            const void* next;
        };

        /**
         * The four lists of references whose script action waits for the end of the scripts' run.
         */
        std::array<RefList*, 4> delayedLists()
        {
            static REL::Relocation<RefList*> first{ REL::VariantID(618866, 2691956, 0x5A3B620, 4799249) };
            static REL::Relocation<RefList*> second{ REL::VariantID(180225, 2691954, 0x5A3B610, 4799247) };
            static REL::Relocation<RefList*> third{ REL::VariantID(1496609, 2691960, 0x5A3B640, 4799253) };
            static REL::Relocation<RefList*> fourth{ REL::VariantID(1057396, 2691958, 0x5A3B630, 4799251) };
            return { first.get(), second.get(), third.get(), fourth.get() };
        }

        Step delayedActions(Context&)
        {
            const auto lists = delayedLists();
            for (const auto* list : lists) {
                if (list->reference || list->next) {
                    return Step::skip("an action is waiting, so the lists aren't touched");
                }
            }
            // the function only compares it
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto held = [&] {
                std::uint32_t found = 0;
                for (const auto* list : lists) {
                    found += list->reference == player ? 1 : 0;
                }
                return found;
            };
            for (auto* list : lists) {
                list->reference = player;
            }
            RE::Script::RemoveDelayedScriptActionReference(nullptr);
            const auto afterNull = held();
            RE::Script::RemoveDelayedScriptActionReference(player);
            const auto afterIt = held();
            for (auto* list : lists) {
                list->reference = nullptr;
            }
            return afterNull == 4 && afterIt == 0 ? Step::pass("the reference goes from all four lists, and null changes nothing")
                                                  : Step::fail(std::format("of 4 lists {} have the reference after null, and {} after it", afterNull, afterIt));
        }

        REBENCH_PROBE("R42", "delayed-actions", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = "world",
                .description = "RemoveDelayedScriptActionReference takes a reference out of the four lists of waiting script actions, which are empty before and after",
            },
            delayedActions);

        // ---- the precomputed visibility

        using Previs = RE::BSPreCulledObjects;
        using Callback = Previs::VisibilityCallback;

        // The high byte is the object's number, and 1.10.984 and later keep the highest one they are given for the session: 0 raises nothing.
        constexpr std::uint32_t OWN_ID = 0x00FFFFF0;

        void ownCallback(void*, bool)
        {}

        /**
         * The callbacks of the IDs and those of the objects: the two maps behind that of the IDs' 3D.
         */
        template <class Key>
        RE::BSTHashMap<Key, Callback>& callbacks(const std::size_t a_place)
        {
            return at<RE::BSTHashMap<Key, Callback>>(&Previs::GetIDTo3DMap(), 0x30 * a_place);
        }

        /**
         * Whether a map has an own callback for a key: 0 for none, 1 for the own one, 2 for another. It goes through the map under its lock,
         * as FO4VR and 1.10.163 place these keys by another hash than BSTHashMap's find.
         */
        template <class Key>
        std::uint32_t callbackOf(const std::size_t a_place, const Key a_key, const void* a_mark)
        {
            static REL::Relocation<RE::BSSpinLock*> callbackLock{ REL::RelocationID(180924, 2712653) };
            const RE::BSAutoLock lock{ *callbackLock };
            for (const auto& [key, callback] : callbacks<Key>(a_place)) {
                if (key == a_key) {
                    return callback.first == &ownCallback && callback.second == a_mark ? 1U : 2U;
                }
            }
            return 0;
        }

        /**
         * The mod whose code runs in place of UpdateIDto3DMap, as Addictol's and Buffout 4's do with a map of their own; empty where the game's runs.
         */
        std::string replacedBy()
        {
            const auto start = REL::Relocation<std::uintptr_t>{ REL::RelocationID(1162647, 2317305) }.address();
            // mov rax, <address>; jmp rax
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(start);
            if (bytes[0] == 0x48 && bytes[1] == 0xB8 && bytes[10] == 0xFF && bytes[11] == 0xE0) {
                return d_common::moduleOf(*reinterpret_cast<void* const*>(start + 2));
            }
            if (bytes[0] != 0xE9) {
                return {};
            }
            // the jump leads to a trampoline, and that one's jump to the mod
            const auto stub = start + 5 + static_cast<std::intptr_t>(*reinterpret_cast<const std::int32_t*>(start + 1));
            const bool indirect = *reinterpret_cast<const std::uint16_t*>(stub) == 0x25FF && *reinterpret_cast<const std::int32_t*>(stub + 2) == 0;
            return d_common::moduleOf(indirect ? *reinterpret_cast<void* const*>(stub + 6) : reinterpret_cast<const void*>(stub));
        }

        Step previsMaps(Context& a_ctx)
        {
            if (!Previs::QEnabled()) {
                return Step::skip("the precomputed visibility is off here");
            }
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const RE::NiPointer<RE::NiAVObject> object(player ? player->Get3D() : nullptr);
            if (!object) {
                return Step::fail("the player has no 3D");
            }
            static std::uint32_t mark = 0;
            const Callback callback{ &ownCallback, &mark };
            const auto idCallback = [] {
                return callbackOf<std::uint32_t>(1, OWN_ID, &mark);
            };
            const auto objectCallback = [&] {
                return callbackOf<RE::NiAVObject*>(2, object.get(), &mark);
            };
            if (Previs::Get3DForID(OWN_ID) || idCallback() != 0 || objectCallback() != 0) {
                return Step::skip("the ID or the player's 3D is in use");
            }

            Previs::AddVisibilityCallBackForID(OWN_ID, callback);
            const auto idAdded = idCallback();
            Previs::RemoveVisibilityCallBackForID(OWN_ID);
            const auto idRemoved = idCallback();

            Previs::AddVisibilityCallBackForObj(object.get(), callback);
            const auto objectAdded = objectCallback();
            Previs::RemoveVisibilityCallBackForObj(object.get());
            const auto objectRemoved = objectCallback();

            Previs::UpdateIDto3DMap(OWN_ID, object.get());
            const auto* found = Previs::Get3DForID(OWN_ID);
            Previs::AddVisibilityCallBackForID(OWN_ID, callback);
            Previs::UpdateIDto3DMap(OWN_ID, nullptr);
            const auto* gone = Previs::Get3DForID(OWN_ID);
            const auto callbackAfterNull = idCallback();
            Previs::RemoveVisibilityCallBackForID(OWN_ID);

            if (idAdded != 1 || idRemoved != 0) {
                return Step::fail(std::format("the ID's callback is {} after it is added and {} after it is removed", idAdded, idRemoved));
            }
            if (objectAdded != 1 || objectRemoved != 0) {
                return Step::fail(std::format("the object's callback is {} after it is added and {} after it is removed", objectAdded, objectRemoved));
            }
            if (const auto mod = replacedBy(); !found && !mod.empty()) {
                a_ctx.note("BSPreCulledObjects::UpdateIDto3DMap", std::format("0 calls judged: {} runs in its place, and the game's map stays empty", mod));
                a_ctx.note("BSPreCulledObjects::Get3DForID", std::format("0 calls judged: it reads the game's map, which {} doesn't fill", mod));
                return Step::pass("an own ID and the player's 3D get a callback and lose it; the IDs' 3D isn't judged");
            }
            if (found != object.get() || gone || callbackAfterNull != 0) {
                return Step::fail(
                    std::format("the ID's 3D: found {}, still there after null {}, and the ID's callback then {}", found == object.get(), gone != nullptr, callbackAfterNull));
            }
            return Step::pass("an own ID and the player's 3D get a callback and lose it, and the ID gets the 3D and loses it with its callback");
        }

        REBENCH_PROBE("R42", "previs-maps", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = "world",
                .description = "an own ID of the precomputed visibility and the player's 3D get a callback and lose it, and the ID gets a 3D and loses it with its callback",
            },
            previsMaps);
    }
}
