#include "core/re/DrawCount.h"

#include <Windows.h>

#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <utility>

#include "RE/Bethesda/BSGraphics.h"

#include "core/re/SlotSwap.h"

namespace re_bench::re
{
    namespace
    {
        enum class Method : std::uint8_t
        {
            Draw,
            Instanced,
            Dispatch,
        };

        struct Slot
        {
            std::size_t index;
            Method method;
        };

        // more than any version of the interface has
        constexpr std::size_t TABLE_SIZE = 256;

        // the methods of ID3D11DeviceContext that make the GPU draw or compute, by their place in its vtable
        constexpr std::array SLOTS{
            Slot{ 12, Method::Draw }, // DrawIndexed
            Slot{ 13, Method::Draw }, // Draw
            Slot{ 20, Method::Instanced }, // DrawIndexedInstanced
            Slot{ 21, Method::Instanced }, // DrawInstanced
            Slot{ 38, Method::Draw }, // DrawAuto
            Slot{ 39, Method::Instanced }, // DrawIndexedInstancedIndirect
            Slot{ 40, Method::Instanced }, // DrawInstancedIndirect
            Slot{ 41, Method::Dispatch }, // Dispatch
            Slot{ 42, Method::Dispatch }, // DispatchIndirect
        };

        struct Counter
        {
            std::atomic<std::uint32_t> thread{ 0 };
            std::atomic<std::uint32_t> draws{ 0 };
            std::atomic<std::uint32_t> instanced{ 0 };
            std::atomic<std::uint32_t> dispatches{ 0 };

            [[nodiscard]] DrawCounts read() const
            {
                return { thread.load(), draws.load(), instanced.load(), dispatches.load() };
            }
        };

        // threads past these share the last counter
        std::array<Counter, 32> g_counters;
        SlotSwap g_swap;
        std::atomic<const void*> g_context{ nullptr };
        // the context's own table, which Direct3D writes to while the game draws
        std::atomic<const std::uintptr_t*> g_own{ nullptr };
        std::string g_failure;

        /**
         * The calling thread's counter: found once, then kept.
         */
        Counter& ownCounter()
        {
            thread_local Counter* own = nullptr;
            if (own) {
                return *own;
            }
            const std::uint32_t thread = GetCurrentThreadId();
            for (auto& counter : g_counters) {
                std::uint32_t none = 0;
                if (counter.thread.compare_exchange_strong(none, thread) || none == thread) {
                    own = &counter;
                    return *own;
                }
            }
            own = &g_counters.back();
            return *own;
        }

        // the most any of the methods takes: the context and five numbers. One that takes fewer never looks at the rest
        using MethodFn = void (*)(void*, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t);

        template <std::size_t I>
        void hook(void* a_context, const std::uint64_t a, const std::uint64_t b, const std::uint64_t c, const std::uint64_t d, const std::uint64_t e)
        {
            if (a_context == g_context.load(std::memory_order_relaxed)) {
                auto& own = ownCounter();
                (SLOTS[I].method == Method::Dispatch ? own.dispatches : own.draws).fetch_add(1, std::memory_order_relaxed);
                if (SLOTS[I].method == Method::Instanced) {
                    own.instanced.fetch_add(1, std::memory_order_relaxed);
                }
            }
            const auto* method = g_own.load(std::memory_order_acquire) + SLOTS[I].index;
            reinterpret_cast<MethodFn>(*static_cast<const volatile std::uintptr_t*>(method))(a_context, a, b, c, d, e);
        }

        template <std::size_t... I>
        constexpr std::array<MethodFn, SLOTS.size()> hookTable(std::index_sequence<I...>)
        {
            return { &hook<I>... };
        }

        constexpr auto HOOKS = hookTable(std::make_index_sequence<SLOTS.size()>{});

        /**
         * A table for the context whose methods go on to a_own's, each read at the call, with the counting ones in their places. It stays for
         * the session, as a call can still be in it after the count has stopped. Null when there is no memory for its code.
         */
        const std::uintptr_t* countingTable(const std::uintptr_t* a_own)
        {
            // mov rax, <the slot of the own table>; jmp [rax]
            constexpr std::array<std::uint8_t, 2> LOAD{ 0x48, 0xB8 };
            constexpr std::array<std::uint8_t, 2> JUMP{ 0xFF, 0x20 };
            constexpr std::size_t STUB_SIZE = 16;
            static std::array<std::uintptr_t, TABLE_SIZE> table{};
            if (g_own.load() == a_own) {
                return table.data();
            }
            auto* code = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, TABLE_SIZE * STUB_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            if (!code) {
                return nullptr;
            }
            for (std::size_t i = 0; i < TABLE_SIZE; ++i) {
                auto* stub = code + i * STUB_SIZE;
                const auto* slot = a_own + i;
                std::memcpy(stub, LOAD.data(), LOAD.size());
                std::memcpy(stub + LOAD.size(), &slot, sizeof(slot));
                std::memcpy(stub + LOAD.size() + sizeof(slot), JUMP.data(), JUMP.size());
                table[i] = reinterpret_cast<std::uintptr_t>(stub);
            }
            for (std::size_t i = 0; i < SLOTS.size(); ++i) {
                table[SLOTS[i].index] = reinterpret_cast<std::uintptr_t>(HOOKS[i]);
            }
            DWORD before = 0;
            if (!VirtualProtect(code, TABLE_SIZE * STUB_SIZE, PAGE_EXECUTE_READ, &before)) {
                VirtualFree(code, 0, MEM_RELEASE);
                return nullptr;
            }
            FlushInstructionCache(GetCurrentProcess(), code, TABLE_SIZE * STUB_SIZE);
            g_own.store(a_own, std::memory_order_release);
            return table.data();
        }
    }

    /**
     * Counts from here on, on the game thread. The context gets a table of the bench's own: its real one lies in the context itself, and
     * Direct3D changes the methods in it while the game draws, so a hook in one of its slots is gone at once. False when that can't be done:
     * then nothing is counted. Every startDrawCount needs its stopDrawCount.
     */
    bool startDrawCount()
    {
        const auto* data = RE::BSGraphics::RendererData::GetSingleton();
        const void* context = data ? data->context : nullptr;
        if (!context) {
            g_failure = "the renderer has no Direct3D context yet";
            return false;
        }
        if (g_swap.isPut()) {
            // the last count couldn't take its table back, so it is still there
            g_context.store(context);
            return true;
        }
        const auto* own = *static_cast<const std::uintptr_t* const*>(context);
        const auto* table = countingTable(own);
        if (!table) {
            g_failure = "no memory for the counting table";
            return false;
        }
        g_context.store(context);
        if (!g_swap.put(reinterpret_cast<std::uintptr_t>(context), table)) {
            g_failure = std::format("the context's table: {}", g_swap.failure());
            stopDrawCount();
            return false;
        }
        g_failure.clear();
        return true;
    }

    /**
     * Gives the context its own table back. When something else has put another over it since, that stays, and calls on through this one.
     */
    void stopDrawCount()
    {
        g_swap.takeBack();
        g_context.store(nullptr);
    }

    std::string drawCountFailure()
    {
        return g_failure;
    }

    DrawCounts ownDraws()
    {
        return ownCounter().read();
    }

    std::vector<DrawCounts> allDraws()
    {
        std::vector<DrawCounts> all;
        for (const auto& counter : g_counters) {
            if (counter.thread.load() != 0) {
                all.push_back(counter.read());
            }
        }
        return all;
    }
}
