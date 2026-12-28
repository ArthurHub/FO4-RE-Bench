// Round 31 (R31): the sizes the engine allocates the round's classes with. MemoryManager::Allocate is watched from plugin load to the
// end of the session. Each thread looks back at its own earlier allocations, when their constructors have run, and counts
// the size by the class the block's vtable names. Every scene another probe plays adds to it: run this one last.

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include "core/probe/Probe.h"
#include "core/probes/R31_alloc_sizes.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r31_types
{
    namespace
    {
        using namespace r31_alloc_sizes;

        // how many of the thread's allocations later a block is looked at: most constructors are done after the first few, so
        // that a short-lived object is still there; the later look is the one that counts, when no constructor can be at work
        constexpr std::size_t EARLY = 4;
        constexpr std::size_t LATE = 64;
        constexpr std::uint64_t MAX_SIZE = 0x4000;

        struct Block
        {
            std::uintptr_t at = 0;
            std::uint64_t size = 0;
        };

        struct Ring
        {
            std::array<Block, LATE + 1> blocks;
            std::size_t next = 0;
        };

        struct Counts
        {
            std::map<std::uint64_t, std::uint32_t> early;
            std::map<std::uint64_t, std::uint32_t> late;
        };

        thread_local Ring t_ring;
        thread_local bool t_busy = false;
        std::atomic<bool> g_on{ false };
        std::atomic<std::uint64_t> g_looked{ 0 };

        std::mutex& countsLock()
        {
            static std::mutex lock;
            return lock;
        }

        std::array<Counts, std::size(SIZED)>& counts()
        {
            static std::array<Counts, std::size(SIZED)> all;
            return all;
        }

        /**
         * The place in SIZED of the class a vtable belongs to, -1 for another. An answer is kept in a table
         * that threads read without a lock: a slot holds the vtable's offset in the image and the index.
         */
        int indexOf(const std::uintptr_t a_object, const std::uintptr_t a_vtable, const std::uintptr_t a_base)
        {
            static std::array<std::atomic<std::uint64_t>, 1 << 16> known{};
            const auto offset = static_cast<std::uint32_t>(a_vtable - a_base);
            auto& slot = known[(offset >> 3) & 0xFFFF];
            if (const auto kept = slot.load(std::memory_order_acquire); static_cast<std::uint32_t>(kept >> 32) == offset) {
                return static_cast<int>(static_cast<std::uint32_t>(kept));
            }
            static const auto byName = [] {
                std::unordered_map<std::string_view, int> names;
                for (int i = 0; i < static_cast<int>(std::size(SIZED)); ++i) {
                    names.emplace(SIZED[i].inner, i);
                }
                return names;
            }();
            int index = -1;
            if (const auto name = re::rttiName(reinterpret_cast<const void*>(a_object)); name && name->decorated.size() > 6) {
                const auto found = byName.find(std::string_view(name->decorated).substr(4, name->decorated.size() - 6));
                index = found == byName.end() ? -1 : found->second;
            }
            slot.store(std::uint64_t{ offset } << 32 | static_cast<std::uint32_t>(index), std::memory_order_release);
            return index;
        }

        void look(const Block& a_block, const bool a_late)
        {
            static const auto base = REL::Module::get().base();
            const auto vtable = a_block.at ? REL::guarded_read<std::uintptr_t>(a_block.at) : std::nullopt;
            if (!vtable || *vtable < base || *vtable >= base + 0x8000000) {
                return;
            }
            const auto index = indexOf(a_block.at, *vtable, base);
            if (index < 0) {
                return;
            }
            const std::scoped_lock lock(countsLock());
            auto& own = counts()[static_cast<std::size_t>(index)];
            ++(a_late ? own.late : own.early)[a_block.size];
        }

        /**
         * Keeps one allocation and looks back at two earlier ones of the same thread. Runs after Allocate returns; nothing in it
         * allocates from the game.
         */
        void onAllocate(const re::WatchCall& a_call)
        {
            if (!g_on.load(std::memory_order_relaxed) || t_busy) {
                return;
            }
            t_busy = true;
            auto& ring = t_ring;
            const auto size = a_call.args[1];
            const bool keep = a_call.result && size >= 8 && size <= MAX_SIZE;
            constexpr auto SLOTS = LATE + 1;
            ring.blocks[ring.next] = keep ? Block{ a_call.result, size } : Block{};
            look(ring.blocks[(ring.next + SLOTS - EARLY) % SLOTS], false);
            look(ring.blocks[(ring.next + 1) % SLOTS], true);
            ring.next = (ring.next + 1) % SLOTS;
            g_looked.fetch_add(1, std::memory_order_relaxed);
            t_busy = false;
        }

        re::WatchSpec allocateSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(652767, 2267872) };
            return { .binding = "MemoryManager::Allocate", .function = at.address(), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        void installAtLoad()
        {
            re::installWatch(allocateSpec(), true).setAfter(onAllocate);
            g_on = true;
        }

        /**
         * "Render::Image" for "Image@Render".
         */
        std::string className(std::string_view a_inner)
        {
            std::string name;
            while (!a_inner.empty()) {
                const auto at = a_inner.rfind('@');
                name += std::format("{}{}", name.empty() ? "" : "::", at == std::string_view::npos ? a_inner : a_inner.substr(at + 1));
                a_inner = at == std::string_view::npos ? std::string_view{} : a_inner.substr(0, at);
            }
            return name;
        }

        std::string text(const std::map<std::uint64_t, std::uint32_t>& a_sizes)
        {
            std::string all;
            for (const auto& [size, count] : a_sizes) {
                all += std::format("{}0x{:X} x{}", all.empty() ? "" : ", ", size, count);
            }
            return all;
        }

        Step report(Context& ctx)
        {
            if (!g_on) {
                return Step::skip("its load-time watch isn't on this session: list R31/types-sizes in the config's aLoadTimeProbes");
            }
            if (const auto& watch = re::installWatch(allocateSpec(), true); !watch.written()) {
                return Step::skip("Allocate's hook isn't written (Buffout 4 / Addictol replace MemoryManager: run with it off): " + watch.failure());
            }
            ctx.note("allocations", std::to_string(g_looked.load()));
            const std::scoped_lock lock(countsLock());
            const auto runtime = re::runtimeIndex();
            int right = 0;
            int found = 0;
            std::string wrong;
            for (std::size_t i = 0; i < std::size(SIZED); ++i) {
                const auto& [early, late] = counts()[i];
                const auto want = SIZED[i].sizes[runtime];
                if (early.empty() && late.empty()) {
                    continue;
                }
                const auto name = className(SIZED[i].inner);
                const auto seen = late.empty() ? "early only: " + text(early) : text(late);
                if (!want) {
                    ctx.note(name, seen + " (size not known)");
                    ++found;
                    continue;
                }
                // a block that was freed and used again within the look back can show another object's size, a rare one
                const auto& judged = late.empty() ? early : late;
                std::uint32_t all = 0;
                for (const auto& [size, count] : judged) {
                    all += count;
                }
                const auto hit = judged.find(want);
                if (hit != judged.end() && hit->second * 2 >= all) {
                    ctx.note(name, seen);
                    ++right;
                } else if (late.empty()) {
                    // the early look can meet a base's vtable while the constructor runs
                    ctx.note(name, std::format("{}, not judged: declared 0x{:X}", seen, want));
                } else if (std::ranges::none_of(judged, [&](const auto& a_size) {
                               return a_size.second * 2 >= all && a_size.first < 2 * want;
                           })) {
                    // an array of them, or the first object in the pages of a heap of their own: the block isn't one object
                    ctx.note(name, std::format("{}, not judged: larger blocks that begin with one, declared 0x{:X}", seen, want));
                } else {
                    ctx.note(name, std::format("{}, WRONG: declared 0x{:X}", seen, want));
                    wrong += std::format("{}{}: {}, declared 0x{:X}", wrong.empty() ? "" : "; ", name, seen, want);
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return right ? Step::pass(std::format("{} classes are allocated with the size they are declared with; {} more of no known size were seen", right, found))
                         : Step::skip("none of the classes was allocated");
        }
    }

    REBENCH_PROBE("R31", "types-sizes", Safety::Safe,
        {
            .kind = Kind::Load,
            .byName = true,
            .description = "the sizes the engine allocated the round's classes with since plugin load, by the class each block's vtable names. Needs the game's own "
                           "MemoryManager (Buffout 4 MemoryManager=false / Addictol bMemoryManager=false) and the probe in the config's aLoadTimeProbes; run it after the "
                           "scenes",
            .atLoad = installAtLoad,
            .atLoadOptIn = true,
        },
        report);
}
