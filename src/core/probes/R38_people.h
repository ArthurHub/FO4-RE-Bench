#pragma once

// What the probes of R38 that place an actor of their own share: when he is ready, and what he holds and wears.

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESObjectREFRs.h"

namespace re_bench::probe::r38
{
    /**
     * The actor behind a handle once he is loaded, has his 3D and an AI process with its middle-high data; null until then.
     */
    inline RE::NiPointer<RE::Actor> loadedActor(const RE::ObjectRefHandle& a_handle)
    {
        const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
        auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
        if (!actor || !actor->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh) {
            return {};
        }
        return RE::NiPointer<RE::Actor>(actor);
    }

    /**
     * The entry of the process's own list of equipped items for an object, null when it isn't equipped.
     */
    inline RE::EquippedItem* equippedItem(const RE::Actor& a_actor, const RE::TESForm* a_object)
    {
        auto* data = a_actor.currentProcess ? a_actor.currentProcess->middleHigh : nullptr;
        if (!data) {
            return nullptr;
        }
        const RE::BSAutoLock lock(data->equippedItemsLock);
        for (auto& item : data->equippedItems) {
            if (item.item.object == a_object) {
                return &item;
            }
        }
        return nullptr;
    }

    /**
     * Whether a stack of an object in the actor's inventory has its equipped flag. The equip code sets it, so it is what an equip did.
     */
    inline bool isWorn(const RE::Actor& a_actor, const RE::TESForm* a_object)
    {
        const auto* list = a_actor.inventoryList;
        if (!list) {
            return false;
        }
        for (const auto& item : list->data) {
            for (const auto* stack = item.object == a_object ? item.stackData.get() : nullptr; stack; stack = stack->nextStack.get()) {
                if (stack->IsEquipped()) {
                    return true;
                }
            }
        }
        return false;
    }

    inline void give(RE::Actor& a_actor, RE::TESBoundObject& a_object)
    {
        a_actor.AddObjectToContainer(&a_object, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
    }

    /**
     * Has an actor hold a weapon at once, whatever is loaded.
     */
    inline void equip(RE::Actor& a_actor, RE::TESObjectWEAP& a_weapon)
    {
        const RE::BGSObjectInstance instance{ &a_weapon, nullptr };
        RE::ActorEquipManager::GetSingleton()->EquipObject(&a_actor, instance, 0, 1, nullptr, false, false, false, true, false);
    }
}
