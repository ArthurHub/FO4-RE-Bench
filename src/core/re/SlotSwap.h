#pragma once

#include <atomic>
#include <cstdint>
#include <string>

// Game side: one pointer of a table of functions (a vtable) replaced for a while. For what a start hook can't be written on: a job's small
// call operator, a method of Direct3D's, a virtual function that a class shares its code of.
namespace re_bench::re
{
    /**
     * A slot that calls the probe's function until takeBack(). It has to outlive the calls: keep it static. A call that is under way when the
     * slot goes back still asks original().
     */
    class SlotSwap
    {
    public:
        bool put(std::uintptr_t a_slot, const void* a_function);
        bool takeBack();

        [[nodiscard]] std::uintptr_t original() const
        {
            return _original.load(std::memory_order_acquire);
        }

        [[nodiscard]] bool isPut() const
        {
            return _slot != 0;
        }

        // why put() or takeBack() failed, empty when it didn't
        [[nodiscard]] const std::string& failure() const
        {
            return _failure;
        }

    private:
        std::uintptr_t _slot = 0;
        const void* _function = nullptr;
        std::atomic<std::uintptr_t> _original{ 0 };
        std::string _failure;
    };
}
