#include "core/re/SlotSwap.h"

#include <Windows.h>

#include "REL/Guarded.h"

namespace re_bench::re
{
    namespace
    {
        /**
         * Changes a slot from one function to another in one store, so that another thread's call sees either. False when it holds
         * something else, or can't be written.
         */
        bool exchange(const std::uintptr_t a_slot, const std::uintptr_t a_from, const std::uintptr_t a_to)
        {
            auto* slot = reinterpret_cast<PVOID*>(a_slot);
            DWORD before = 0;
            if (!VirtualProtect(slot, sizeof(PVOID), PAGE_READWRITE, &before)) {
                return false;
            }
            const auto held = InterlockedCompareExchangePointer(slot, reinterpret_cast<PVOID>(a_to), reinterpret_cast<PVOID>(a_from));
            DWORD ignored = 0;
            VirtualProtect(slot, sizeof(PVOID), before, &ignored);
            return held == reinterpret_cast<PVOID>(a_from);
        }
    }

    /**
     * Puts a_function in the slot, on the game thread. True when it is there, also from an earlier call for the same slot.
     */
    bool SlotSwap::put(const std::uintptr_t a_slot, const void* a_function)
    {
        if (_slot) {
            return _slot == a_slot && _function == a_function;
        }
        const auto held = REL::guarded_read<std::uintptr_t>(a_slot);
        if (!held || !*held) {
            _failure = "the slot can't be read";
            return false;
        }
        // before the slot changes: a call can come right after
        _original.store(*held, std::memory_order_release);
        if (!exchange(a_slot, *held, reinterpret_cast<std::uintptr_t>(a_function))) {
            _failure = "the slot can't be written";
            return false;
        }
        _slot = a_slot;
        _function = a_function;
        _failure.clear();
        return true;
    }

    /**
     * Gives the slot back what it had. It stays when somebody else has written over it since: that one calls on to the probe's.
     */
    bool SlotSwap::takeBack()
    {
        if (!_slot) {
            return true;
        }
        if (!exchange(_slot, reinterpret_cast<std::uintptr_t>(_function), original())) {
            _failure = "somebody else has written over the slot";
            return false;
        }
        _slot = 0;
        _failure.clear();
        return true;
    }
}
