// Round 15c (r15c), part types: the allocation trace. A load-time watch on MemoryManager::Allocate keeps each
// allocation's (block, requested size); a later run reads each kept block's vtable by RTTI and counts, per pending
// class, the sizes the engine allocated it with (the allocation rule, observed). Generated from the exes.

#include <algorithm>
#include <atomic>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>

#include "core/probe/Probe.h"
#include "core/probes/AllocTargets.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r15_types
{
    namespace
    {
        using namespace alloc_targets;

        struct Entry
        {
            std::uintptr_t block;
            std::uint64_t size;
        };

        // 4M entries (64 MiB, not the game's heap): the first half is kept from plugin load, the second half wraps
        constexpr std::size_t ENTRIES = std::size_t{ 1 } << 22;
        constexpr std::size_t KEEP = ENTRIES / 2;
        constexpr std::uint64_t MAX_SIZE = 0x2000;
        std::unique_ptr<Entry[]> g_entries;
        std::atomic<std::uint64_t> g_next{ 0 };

        re::WatchSpec allocateSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(652767, 2267872) };
            return { .binding = "MemoryManager::Allocate", .function = at.address(), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        /**
         * Keeps one allocation. Runs on the allocating thread after Allocate returns: no lock, no game allocation.
         */
        void keep(const re::WatchCall& call)
        {
            const auto size = call.args[1];
            if (!call.result || size < 8 || size > MAX_SIZE || !g_entries) {
                return;
            }
            const auto n = g_next.fetch_add(1, std::memory_order_relaxed);
            const auto slot = n < KEEP ? n : KEEP + (n - KEEP) % (ENTRIES - KEEP);
            g_entries[slot] = { call.result, size };
        }

        void installAtLoad()
        {
            g_entries = std::make_unique<Entry[]>(ENTRIES);
            re::installWatch(allocateSpec(), true).setAfter(keep);
        }

        /**
         * The middle part of an object's decorated class name, by its vtable's RTTI; empty when it has none.
         */
        std::string innerName(const std::uintptr_t block)
        {
            const auto name = re::rttiName(reinterpret_cast<const void*>(block));
            if (!name || name->decorated.size() < 6) {
                return {};
            }
            return name->decorated.substr(4, name->decorated.size() - 6);
        }

        struct State
        {
            std::unordered_map<std::uintptr_t, std::uint64_t> last;
            std::vector<std::pair<std::uintptr_t, std::uint64_t>> blocks;
            std::size_t at = 0;
            std::unordered_map<std::uintptr_t, std::string> byVtable;
            std::map<std::string, std::map<std::uint64_t, int>, std::less<>> seen;
        };

        Step traceStep(Context& ctx)
        {
            auto& s = ctx.state<State>();
            if (ctx.step() == 0) {
                if (!g_entries) {
                    return Step::skip("its load-time hook isn't armed this session: list R15/types-alloc-trace in the config's aLoadTimeProbes");
                }
                auto& watch = re::installWatch(allocateSpec(), true);
                if (!watch.written()) {
                    return Step::skip("Allocate's hook isn't written (Buffout 4 / Addictol replace MemoryManager: run with it off): " + watch.failure());
                }
                const auto total = g_next.load();
                const auto kept = std::min<std::uint64_t>(total, ENTRIES);
                // the last allocation of each block wins: an older entry of a freed and reused block is dropped
                for (std::uint64_t i = 0; i < kept; ++i) {
                    s.last[g_entries[i].block] = g_entries[i].size;
                }
                s.blocks.assign(s.last.begin(), s.last.end());
                ctx.note("allocations", std::to_string(total));
                ctx.note("blocks", std::to_string(s.blocks.size()));
                return Step::next();
            }
            const auto end = std::min(s.at + 65536, s.blocks.size());
            for (; s.at < end; ++s.at) {
                const auto [block, size] = s.blocks[s.at];
                const auto vtable = REL::guarded_read<std::uintptr_t>(block);
                if (!vtable || *vtable < REL::Module::get().base() || *vtable >= REL::Module::get().base() + 0x8000000) {
                    continue;
                }
                auto it = s.byVtable.find(*vtable);
                if (it == s.byVtable.end()) {
                    it = s.byVtable.emplace(*vtable, innerName(block)).first;
                }
                if (!it->second.empty()) {
                    ++s.seen[it->second][size];
                }
            }
            if (s.at < s.blocks.size()) {
                return Step::next();
            }
            const auto rt = re::runtimeIndex();
            std::string problem;
            for (const auto& control : CONTROLS) {
                if (const auto c = s.seen.find(control.inner); c != s.seen.end()) {
                    for (const auto& [size, count] : c->second) {
                        if (size != control.size && count > 1) {
                            problem += std::format("control {} allocated 0x{:X} x{} (CL 0x{:X}); ", control.inner, size, count, control.size);
                        }
                    }
                    ctx.note(std::format("control {}", control.inner), std::format("{} sizes", c->second.size()));
                }
            }
            int found = 0;
            for (const auto& target : TARGETS) {
                const auto window = target.windows[rt];
                const auto t = s.seen.find(target.inner);
                if (!window.lo || t == s.seen.end()) {
                    continue;
                }
                std::string sizes;
                for (const auto& [size, count] : t->second) {
                    sizes += std::format("{}0x{:X} x{}{}", sizes.empty() ? "" : ", ", size, count, size < window.lo || size > window.hi ? " (outside the static window)" : "");
                }
                ctx.note(std::string(target.inner), sizes);
                ++found;
            }
            if (!problem.empty()) {
                return Step::fail(problem);
            }
            return Step::pass(std::format("{} of {} pending classes seen allocated", found, std::size(TARGETS)));
        }
    }

    REBENCH_PROBE("R15", "types-alloc-trace", Safety::Safe,
        { .kind = Kind::Load,
            .needs = { "world" },
            .frameBudget = 200,
            .byName = true,
            .description = "MemoryManager::Allocate watched from plugin load: the sizes the engine allocates each pending class with (by the block's RTTI), "
                           "CL-tested controls judged; needs MemoryManager replacement off (Buffout 4 MemoryManager=false / Addictol bMemoryManager=false) and the probe in the "
                           "config's aLoadTimeProbes",
            .atLoad = installAtLoad,
            .atLoadOptIn = true },
        traceStep);
}
