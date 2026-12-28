// Round 16a, load: the start-up, data-load, save/load and shutdown functions still only checked. Start-up steps the engine
// runs after plugin load are watched from there; the ones before it (MemoryManager's) and the teardown ones run on objects
// of the probe's own, or with the engine's globals swapped for its own and put back, and are compared with the game's.

#include <Windows.h>

#include <TlHelp32.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DSites.h"
#include "core/probes/DWatches.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r16a_load
{
    namespace
    {
        using namespace d_common;

        using SiteList = std::array<std::vector<std::uintptr_t>, 4>;

        /**
         * A start hook on a_id's function with its prologue per runtime (og, ng, ae, vr).
         */
        template <class ID>
        re::WatchSpec startSpec(const std::string_view a_binding, const ID a_id, const std::array<std::string_view, 4> a_prologues)
        {
            const REL::Relocation<std::uintptr_t> at{ a_id };
            return { .binding = a_binding, .function = at.address(), .prologues = a_prologues };
        }

        /**
         * One hook on each call of a_id's function at a_sites (RVAs per runtime), all recording into one watch.
         */
        template <class ID>
        re::WatchSpec sitesSpec(const std::string_view a_binding, const ID a_id, const SiteList& a_sites)
        {
            const REL::Relocation<std::uintptr_t> at{ a_id };
            return { .binding = a_binding, .function = at.address(), .sites = d_sites::absolute(a_sites) };
        }

        /**
         * The calls a_watch made after a_since calls (its ring keeps the last 32).
         */
        std::vector<re::WatchCall> callsSince(const re::Watch& a_watch, const std::uint32_t a_since)
        {
            const auto all = a_watch.recent();
            const auto fresh = static_cast<std::size_t>(a_watch.calls() - a_since);
            if (fresh >= all.size()) {
                return all;
            }
            return { all.end() - static_cast<std::ptrdiff_t>(fresh), all.end() };
        }

        /**
         * The calls of a_calls made on this thread.
         */
        std::vector<re::WatchCall> ownThread(std::vector<re::WatchCall> a_calls)
        {
            const auto self = static_cast<std::uint32_t>(GetCurrentThreadId());
            std::erase_if(a_calls, [&](const re::WatchCall& a_call) {
                return a_call.thread != self;
            });
            return a_calls;
        }

        std::string lower(std::string a_text)
        {
            std::ranges::transform(a_text, a_text.begin(), [](const char a_c) {
                return static_cast<char>(std::tolower(static_cast<unsigned char>(a_c)));
            });
            return a_text;
        }

        std::string hex(const void* a_pointer)
        {
            return std::format("{:#x}", reinterpret_cast<std::uintptr_t>(a_pointer));
        }

        /**
         * A probe file a_name in Data\REBenchProbe_load, its folder made.
         */
        std::filesystem::path probeFile(const std::string_view a_name)
        {
            const auto folder = std::filesystem::current_path() / "Data" / "REBenchProbe_load";
            std::error_code ignored;
            std::filesystem::create_directories(folder, ignored);
            return folder / std::string(a_name);
        }

        std::string readBytes(const std::filesystem::path& a_path)
        {
            std::ifstream in{ a_path, std::ios::binary };
            return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
        }

        void writeBytes(const std::filesystem::path& a_path, const std::string& a_bytes)
        {
            std::ofstream out{ a_path, std::ios::binary | std::ios::trunc };
            out.write(a_bytes.data(), static_cast<std::streamsize>(a_bytes.size()));
        }

        std::uint32_t dwordAt(const std::string& a_bytes, const std::size_t a_at)
        {
            std::uint32_t value = 0;
            if (a_at + 4 <= a_bytes.size()) {
                std::memcpy(&value, a_bytes.data() + a_at, 4);
            }
            return value;
        }

        /**
         * The compiled files GetCompiledFile (tested) gives, in index order.
         */
        std::vector<RE::TESFile*> compiledFiles()
        {
            std::vector<RE::TESFile*> files;
            auto* handler = RE::TESDataHandler::GetSingleton();
            for (std::int32_t i = 0; handler && i < 0x100; ++i) {
                auto* file = handler->GetCompiledFile(i);
                if (!file) {
                    break;
                }
                files.push_back(file);
            }
            return files;
        }

        // ================================================================ load-archives: BSResource::Register (Archive2)

        // BSResource::Archive2::Register's start is test rcx / je rel32 (no hook): every call of it, per runtime. They sit
        // in BSResource::RegisterArchive and the archive-list walkers (og 1261045, 1167713, 235299, 1019332, 927737 x2,
        // 648203 x2; ng/ae 2269498, 2269499, 2269520 x2, 2269521 x2).
        const SiteList& registerSites()
        {
            static const SiteList SITES{ { { 0x1b7d935, 0x1b7d99b, 0x1b7de12, 0x1b7de98, 0x1b7fbfb, 0x1b7fc7c, 0x1b7fd4f, 0x1b7fdd5 },
                { 0x158e145, 0x158e1ab, 0x158ee65, 0x158eee9, 0x158efba, 0x158f033 },
                { 0x16a9035, 0x16a90fb, 0x16a9ef5, 0x16a9f79, 0x16aa04a, 0x16aa0c3 },
                { 0x1bfcd45, 0x1bfcdab, 0x1bfd222, 0x1bfd2a8, 0x1bff00b, 0x1bff08c, 0x1bff15f, 0x1bff1e5 } } };
            return SITES;
        }

        re::WatchSpec registerSpec()
        {
            return sitesSpec("BSResource::Archive2::Register", REL::RelocationID(1566228, 2269272), registerSites());
        }

        /**
         * The archives Register was called with since plugin load: name -> the location's class. Calls at load share a
         * frame and often their argument pointers, so a key by call would lose all but the last: kept by name.
         */
        struct Registered
        {
            std::mutex lock;
            std::map<std::string, std::string> byName;
            std::uint64_t calls = 0;
        };

        Registered& registered()
        {
            static auto* kept = new Registered();
            return *kept;
        }

        /**
         * Keeps each Register call's archive name and location class while it runs.
         */
        void keepRegister(re::Watch& a_watch)
        {
            a_watch.setAfter([](const re::WatchCall& a_call) {
                const auto* name = reinterpret_cast<const char*>(a_call.args[0]);
                auto location = className(reinterpret_cast<const void*>(a_call.args[1]));
                auto& kept = registered();
                const std::scoped_lock lock(kept.lock);
                ++kept.calls;
                kept.byName.insert_or_assign(name ? name : "null", std::move(location));
            });
        }

        /**
         * Each archive the engine registered since plugin load: the name is a .ba2, the location an object of a
         * BSResource location class by RTTI; most of them files in Data (an INI list may name one that isn't there).
         */
        Step archivesStep(Context& ctx)
        {
            const auto spec = registerSpec();
            auto& watch = re::installWatch(spec, true);
            if (!watch.written()) {
                return Step::fail("no hook on Register: " + watch.failure());
            }
            auto& kept = registered();
            const std::scoped_lock lock(kept.lock);
            std::size_t found = 0;
            std::string seen;
            std::string missing;
            std::optional<std::string> wrong;
            for (const auto& [name, location] : kept.byName) {
                if (seen.size() < 400) {
                    seen += name + "; ";
                }
                if (!wrong && !lower(name).ends_with(".ba2")) {
                    wrong = std::format("'{}' isn't a .ba2 archive", name);
                }
                if (!wrong && location.find("Location") == std::string::npos) {
                    wrong = std::format("'{}' was registered at a {}, not a location", name, location);
                }
                std::error_code ignored;
                if (std::filesystem::exists(std::filesystem::current_path() / "Data" / name, ignored) || std::filesystem::exists(name, ignored)) {
                    ++found;
                } else {
                    missing += name + "; ";
                }
            }
            ctx.note("calls / archives", std::format("{} / {}", kept.calls, kept.byName.size()));
            ctx.note("archives", seen);
            if (!missing.empty()) {
                ctx.note("registered, no file in Data", missing);
            }
            if (wrong) {
                return Step::fail(*wrong);
            }
            if (kept.byName.empty()) {
                return Step::fail("no Register call was kept since plugin load");
            }
            if (found == 0) {
                return Step::fail("no registered archive is a file in Data");
            }
            return Step::pass(std::format("{} archives registered by the data load, each a .ba2 at a location ({} files in Data)", kept.byName.size(), found));
        }

        // ================================================================ load-transient-types: GetTypeForTransientFormID

        // TESFile's unnamed setter of the transient form-ID map (OG 684368, NG/AE 2192570: the neighbour of
        // GetTypeForTransientFormID's 2192569, matched by IDMatch at 0.76): TESDataHandler::ConstructObject calls it with the
        // form ID and its type to add an entry, with type 0 to remove it.
        re::WatchSpec transientSetterSpec()
        {
            return startSpec("TESFile transient type setter (OG 684368)",
                REL::VariantID(684368, 2192570, 0x139C50),
                { "89542410894C2408", "89542410894C2408", "89542410894C2408", "89542410894C2408" });
        }

        struct TransientTally
        {
            std::atomic<std::uint32_t> added{ 0 };
            std::atomic<std::uint32_t> removed{ 0 };
            std::atomic<std::uint32_t> wrong{ 0 };
            std::mutex lock;
            std::string firstWrong;
        };

        TransientTally& transientTally()
        {
            static TransientTally tally;
            return tally;
        }

        /**
         * After each engine call of the setter, on its thread: GetTypeForTransientFormID of the form ID must give the type
         * just set, or kNONE after a removal.
         */
        void onTransientSet(const re::WatchCall& a_call)
        {
            const auto formID = static_cast<std::uint32_t>(a_call.args[0]);
            const auto type = static_cast<std::uint32_t>(a_call.args[1]);
            const auto found = static_cast<std::uint32_t>(std::to_underlying(RE::TESFile::GetTypeForTransientFormID(formID)));
            auto& tally = transientTally();
            (type ? tally.added : tally.removed).fetch_add(1);
            if (found != type) {
                if (tally.wrong.fetch_add(1) == 0) {
                    const std::scoped_lock lock(tally.lock);
                    tally.firstWrong = std::format("form {:08X}: set to type {}, the lookup gives {}", formID, type, found);
                }
            }
        }

        Step transientStep(Context& ctx)
        {
            const auto spec = transientSetterSpec();
            const auto& watch = re::installWatch(spec, true);
            if (!watch.written()) {
                return Step::fail("no hook on the setter: " + watch.failure());
            }
            auto& tally = transientTally();
            ctx.note("setter calls", std::format("{} adds, {} removals, {} looked up wrong", tally.added.load(), tally.removed.load(), tally.wrong.load()));
            if (tally.wrong.load() > 0) {
                const std::scoped_lock lock(tally.lock);
                return Step::fail("GetTypeForTransientFormID disagrees with the engine's own set: " + tally.firstWrong);
            }
            if (tally.added.load() == 0) {
                return Step::skip("the engine set no transient form ID since plugin load (no cell's temporary references were read)");
            }
            return Step::pass(
                std::format("each of {} transient form IDs the engine set looked up as the type it set; {} removals as kNONE", tally.added.load(), tally.removed.load()));
        }

        void transientAtLoad()
        {
            auto& watch = re::installWatch(transientSetterSpec(), true);
            if (watch.written()) {
                watch.setAfter(onTransientSet);
            } else {
                logger::warn("REBench load watch {}: {}", transientSetterSpec().binding, watch.failure());
            }
        }

        // ================================================================ load-type-text: hkTypeManager::Type::AsText x2

        using Type = RE::hkTypeManager::Type;
        using SubType = Type::SubType;

        // hkArray<char, hkContainerHeapAllocator>: data, size, capacity and flags (0x80000000: the buffer isn't owned)
        struct CharArray
        {
            char* data{ nullptr };
            std::int32_t size{ 0 };
            std::uint32_t capacityAndFlags{ 0x80000000 };
        };

        /**
         * A hkOstream the engine's constructor makes over a char array of the probe's own (hkOstream(hkArray<char>&), as
         * AsString makes its own), destroyed by the engine's destructor. The array's buffer is the container heap's: left.
         */
        class OwnTextStream
        {
        public:
            OwnTextStream()
            {
                static REL::Relocation<void* (*)(void*, CharArray*)> ctor{ REL::RelocationID(851741, 2258536) };
                ctor(_storage.data(), &_text);
            }

            OwnTextStream(const OwnTextStream&) = delete;
            OwnTextStream& operator=(const OwnTextStream&) = delete;

            ~OwnTextStream()
            {
                static REL::Relocation<void (*)(void*)> dtor{ REL::RelocationID(745025, 2258538) };
                dtor(_storage.data());
            }

            [[nodiscard]] RE::hkOstream& stream() noexcept
            {
                return *reinterpret_cast<RE::hkOstream*>(_storage.data());
            }

            [[nodiscard]] std::string text() const
            {
                return _text.data && _text.size > 0 ? std::string(_text.data, static_cast<std::size_t>(_text.size)) : std::string();
            }

        private:
            alignas(16) std::array<std::byte, 0x40> _storage{};
            CharArray _text;
        };

        Type makeType(const SubType a_subType, Type* a_parent)
        {
            Type type{};
            type.subType = a_subType;
            type.parent = a_parent;
            type.extra.name = nullptr;
            return type;
        }

        // the member AsText's one direct call, in AsString (the member's start is a jmp rel32, the static's a je rel32)
        re::WatchSpec memberTextSiteSpec()
        {
            const REL::Relocation<std::uintptr_t> member{ REL::VariantID(494854, 2262144, 0x19B7EF0) };
            static constexpr std::array<std::uintptr_t, 4> SITE{ 0x1935c10, 0x13f1900, 0x150bf40, 0x19b7f40 };
            return { .binding = "hkTypeManager::Type::AsText (AsString's call)", .function = member.address(), .site = REL::Module::get().base() + SITE[re::runtimeIndex()] };
        }

        /**
         * AsString (tested) names the probe's types; the member AsText and the static one write into a hkOstream of the
         * probe's own the same names, one after the other; the member AsText's call from AsString is watched.
         */
        Step typeTextStep(Context& ctx)
        {
            static constexpr char CLASS_NAME[] = "hkReBenchProbeLoadClass";
            auto integer = makeType(SubType::kInt, nullptr);
            auto real = makeType(SubType::kReal, nullptr);
            auto named = makeType(SubType::kClass, nullptr);
            named.extra.name = CLASS_NAME;
            auto pointer = makeType(SubType::kPointer, &named);
            const auto asString = [](const Type& a_type) {
                RE::hkStringPtr result;
                a_type.AsString(result);
                return std::string(result.c_str() ? result.c_str() : "");
            };
            const auto spec = memberTextSiteSpec();
            auto& watch = re::installWatch(spec);
            const auto before = watch.calls();
            const auto expected = asString(integer) + asString(real) + asString(pointer);
            ctx.note("AsString", std::format("'{}' '{}' '{}'", asString(integer), asString(real), asString(pointer)));
            if (asString(integer) != "int" || asString(real) != "real") {
                return Step::fail("AsString doesn't name int and real as Havok does");
            }
            std::string written;
            {
                OwnTextStream own;
                integer.AsText(own.stream());
                Type::AsText(&real, own.stream());
                pointer.AsText(own.stream());
                Type::AsText(nullptr, own.stream());
                written = own.text();
            }
            ctx.note("AsText into the probe's stream", written);
            if (written != expected) {
                return Step::fail(std::format("AsText wrote '{}', AsString's names are '{}'", written, expected));
            }
            if (!watch.written()) {
                ctx.note(std::string(spec.binding), "no hook: " + watch.failure());
            } else {
                const auto calls = callsSince(watch, before);
                ctx.note(std::string(spec.binding), std::format("{} calls from AsString", calls.size()));
                const std::set<std::uint64_t> types{ reinterpret_cast<std::uint64_t>(&integer), reinterpret_cast<std::uint64_t>(&real), reinterpret_cast<std::uint64_t>(&pointer) };
                if (calls.size() < 3 || std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                        return !types.contains(a_call.args[0]);
                    })) {
                    return Step::fail("AsString's call of the member AsText wasn't seen on the probe's types");
                }
            }
            return Step::pass("the member and static AsText write AsString's names into a stream of the probe's own; null writes nothing");
        }

        // ================================================================ load-mem-layout: MemoryManager::SpecifyMemoryLayout

        struct alignas(16) ManagerStorage
        {
            std::array<std::byte, sizeof(RE::MemoryManager)> bytes{};
        };

        /**
         * The index of a_heap in a_manager's heaps, -1 for null, -2 when it isn't one of them.
         */
        int heapIndex(const RE::MemoryManager& a_manager, const RE::IMemoryHeap* a_heap)
        {
            if (!a_heap) {
                return -1;
            }
            for (std::uint16_t i = 0; a_manager.heaps && i < a_manager.numHeaps; ++i) {
                if (a_manager.heaps[i] == a_heap) {
                    return i;
                }
            }
            return -2;
        }

        /**
         * SpecifyMemoryLayout on a zeroed MemoryManager of the probe's own: it makes the same heaps as the game's start-up
         * made in the game's (count, class by RTTI, name) and maps every memory context to the heap of the same index.
         * Its new heaps are left (the engine has no teardown for them): ~2.5 GB of address space reserved.
         */
        Step memLayoutStep(Context& ctx)
        {
            auto& game = RE::MemoryManager::GetSingleton();
            if (game.numHeaps == 0) {
                // Buffout 4 / Addictol replace the manager before its start-up layout runs: nothing to compare with
                return Step::skip("the game's manager has no heaps: a memory-manager patch (Buffout 4 / Addictol) replaced it; run with it off");
            }
            auto storage = std::make_unique<ManagerStorage>();
            auto& own = *reinterpret_cast<RE::MemoryManager*>(storage->bytes.data());
            own.SpecifyMemoryLayout();
            ctx.note("heaps", std::format("own {}, the game's {}", own.numHeaps, game.numHeaps));
            if (own.numHeaps == 0) {
                // a memory-manager patch (Addictol) jumps from the function's start into its own DLL and makes no heaps
                const REL::Relocation<std::uintptr_t> function{ REL::RelocationID(433356, 2228360) };
                const auto* code = reinterpret_cast<const std::uint8_t*>(function.address());
                if (code[0] == 0xE9) {
                    const auto target = function.address() + 5 + *reinterpret_cast<const std::int32_t*>(code + 1);
                    if (const auto module = moduleOf(reinterpret_cast<const void*>(target)); module != "game") {
                        return Step::skip(std::format("SpecifyMemoryLayout jumps into {} (a memory-manager patch): run with it off", module));
                    }
                }
                // a patch that leaves the start alone but still makes no heaps (Addictol on 1.11.240, with the game's 3)
                for (const auto* patcher : { "Addictol.dll", "Buffout4.dll" }) {
                    if (GetModuleHandleA(patcher)) {
                        ctx.note("first bytes", std::format("{:02X} {:02X} {:02X} {:02X} {:02X}", code[0], code[1], code[2], code[3], code[4]));
                        return Step::skip(std::format("SpecifyMemoryLayout made no heaps while {} (a memory-manager patch) is loaded: run with it off", patcher));
                    }
                }
            }
            if (own.numHeaps == 0 || !own.heaps || game.numHeaps < own.numHeaps) {
                return Step::fail("SpecifyMemoryLayout didn't make the heaps the game's start-up made");
            }
            std::string names;
            for (std::uint16_t i = 0; i < own.numHeaps; ++i) {
                const auto* mine = own.heaps[i];
                const auto* theirs = game.heaps[i];
                const std::string mineName = mine ? mine->GetName() : "null";
                const std::string theirName = theirs ? theirs->GetName() : "null";
                names += std::format("{} {} / {}; ", i, className(mine), mineName);
                if (!mine || mine == theirs || className(mine) != className(theirs) || mineName != theirName) {
                    ctx.note("own heaps", names);
                    return Step::fail(std::format("heap {}: own {} '{}', the game's {} '{}'", i, className(mine), mineName, className(theirs), theirName));
                }
            }
            ctx.note("own heaps", names);
            std::uint32_t mapped = 0;
            std::uint32_t repointed = 0;
            for (std::size_t context = 0; context < std::size(own.heapsByContext); ++context) {
                const auto mine = heapIndex(own, own.heapsByContext[context]);
                const auto theirs = heapIndex(game, game.heapsByContext[context]);
                if (theirs == -2) {
                    ++repointed; // the game moved it to a heap made after start-up (not SpecifyMemoryLayout's)
                    continue;
                }
                if (mine != theirs) {
                    return Step::fail(std::format("memory context {}: own heap {}, the game's {}", context, mine, theirs));
                }
                mapped += mine >= 0 ? 1 : 0;
            }
            for (const auto& [what, mine, theirs] : { std::tuple{ "bigAllocHeap", own.bigAllocHeap, game.bigAllocHeap },
                     std::tuple{ "emergencyHeap", own.emergencyHeap, game.emergencyHeap },
                     std::tuple{ "defaultHeap", own.defaultHeap, game.defaultHeap } }) {
                if (mine && heapIndex(own, mine) != heapIndex(game, theirs)) {
                    return Step::fail(std::format("{}: own heap {}, the game's {}", what, heapIndex(own, mine), heapIndex(game, theirs)));
                }
            }
            ctx.note("contexts", std::format("{} on a heap as the game's, {} the game moved off its start-up heaps (not compared)", mapped, repointed));
            return Step::pass(std::format("{} heaps of the game's classes and names; {} of 127 memory contexts mapped as the game maps them", own.numHeaps, mapped));
        }

        // ================================================================ load-mem-problem: ProcessMemoryProblem(Impl)

        re::WatchSpec problemImplSpec()
        {
            return startSpec("MemoryManager::ProcessMemoryProblemImpl", REL::RelocationID(706180, 2228358), { "48895C2408", "4489442418", "4489442418", "48895C2408" });
        }

        re::WatchSpec cleanUpTexturesSpec()
        {
            return startSpec("TES::CleanUpUnusedTextures", REL::RelocationID(1185243, 2192028), { "80B9CA00000000", "80B9CA00000000", "80B9CA00000000", "80B9CA00000000" });
        }

        /**
         * ProcessMemoryProblem pass 0, then ProcessMemoryProblemImpl pass 0, on the game's manager from the game thread: the
         * Impl watch sees the outer call hand its arguments on and its result come back; pass 0 on the main thread runs
         * TES::CleanUpUnusedTextures(false) (watched); both answer the next pass, 1. The heap argument isn't read.
         */
        Step memProblemStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ problemImplSpec(), cleanUpTexturesSpec() };
            const auto watches = installAll(ctx, specs);
            for (std::size_t i = 0; i < specs.size(); ++i) {
                if (!watches[i]->written()) {
                    return Step::fail(std::format("no hook on {}: {}", specs[i].binding, watches[i]->failure()));
                }
            }
            auto& manager = RE::MemoryManager::GetSingleton();
            auto* tes = RE::TES::GetSingleton();
            std::uint64_t marker = 0;
            auto* heap = reinterpret_cast<RE::IMemoryHeap*>(&marker);
            bool flag = false;
            const auto implBefore = watches[0]->calls();
            const auto cleanBefore = watches[1]->calls();
            const auto outer = manager.ProcessMemoryProblem(heap, 0, &flag, 0x100);
            const auto implCalls = ownThread(callsSince(*watches[0], implBefore));
            const auto cleanCalls = ownThread(callsSince(*watches[1], cleanBefore));
            ctx.note("ProcessMemoryProblem", std::format("answered {}; Impl {} calls, CleanUpUnusedTextures {} calls", outer, implCalls.size(), cleanCalls.size()));
            if (outer != 1) {
                return Step::fail(std::format("ProcessMemoryProblem(pass 0) answered {}, not the next pass 1", outer));
            }
            const auto handedOn = [&](const re::WatchCall& a_call) {
                return a_call.args[0] == reinterpret_cast<std::uint64_t>(&manager) && a_call.args[1] == reinterpret_cast<std::uint64_t>(heap) &&
                       static_cast<std::uint32_t>(a_call.args[2]) == 0 && a_call.args[3] == reinterpret_cast<std::uint64_t>(&flag) &&
                       static_cast<std::int32_t>(a_call.result) == outer;
            };
            if (implCalls.size() != 1 || !handedOn(implCalls[0])) {
                return Step::fail("ProcessMemoryProblem didn't hand its manager, heap, pass and flag to one Impl call that answered its result");
            }
            const auto onTES = [&](const std::vector<re::WatchCall>& a_calls) {
                return a_calls.size() == 1 && a_calls[0].args[0] == reinterpret_cast<std::uint64_t>(tes) && (a_calls[0].args[1] & 0xFF) == 0;
            };
            if (!onTES(cleanCalls)) {
                return Step::fail("pass 0 didn't run TES::CleanUpUnusedTextures(false) once on TES");
            }
            const auto cleanBeforeImpl = watches[1]->calls();
            const auto inner = manager.ProcessMemoryProblemImpl(heap, 0, &flag);
            const auto innerClean = ownThread(callsSince(*watches[1], cleanBeforeImpl));
            ctx.note("ProcessMemoryProblemImpl", std::format("answered {}; CleanUpUnusedTextures {} calls", inner, innerClean.size()));
            if (inner != 1 || !onTES(innerClean)) {
                return Step::fail("ProcessMemoryProblemImpl(pass 0) didn't answer 1 after one CleanUpUnusedTextures(false) on TES");
            }
            return Step::pass("both run memory problem pass 0 (TES::CleanUpUnusedTextures(false)) and answer pass 1; the outer one hands its arguments to Impl");
        }

        // ================================================================ load-file-container-kill: TESFileContainer::KillAll

        // TESFileArray::GetOrCreate's shared lists: a BSTArray<TESFileArray*> (data, capacity, size at +0x10)
        std::byte* fileArrayList()
        {
            static REL::Relocation<std::byte*> list{ REL::RelocationID(908576, 2689170, 908576, 4796457) };
            return list.get();
        }

        std::uint32_t listSize()
        {
            std::uint32_t size = 0;
            std::memcpy(&size, fileArrayList() + 0x10, sizeof(size));
            return size;
        }

        void* listData()
        {
            void* data = nullptr;
            std::memcpy(&data, fileArrayList(), sizeof(data));
            return data;
        }

        /**
         * KillAll with the engine's list of shared file lists swapped for an empty one, put back after: GetOrCreate (tested)
         * fills it with lists of the probe's files; KillAll empties it, so GetOrCreate of the same files makes a new list.
         * The window is a few calls on the game thread; a loader thread's GetOrCreate in it would lose its list.
         */
        Step fileContainerStep(Context& ctx)
        {
            const auto files = compiledFiles();
            if (files.empty()) {
                return Step::fail("no compiled file");
            }
            std::array<RE::TESFile*, 2> both{ files[0], files.size() > 1 ? files[1] : files[0] };
            const std::size_t lists = files.size() > 1 ? 2 : 1;
            std::array<std::byte, 0x18> saved{};
            std::memcpy(saved.data(), fileArrayList(), saved.size());
            std::memset(fileArrayList(), 0, saved.size());
            const auto* single = RE::TESFileArray::GetOrCreate(both.data(), 1);
            const auto* pair = lists > 1 ? RE::TESFileArray::GetOrCreate(both.data(), 2) : single;
            const auto made = listSize();
            const auto* data = static_cast<const RE::TESFileArray* const*>(listData());
            const bool listed = data && made == lists && data[0] == single && (lists == 1 || data[1] == pair);
            RE::TESFileContainer::KillAll();
            const auto afterSize = listSize();
            const auto afterData = listData();
            const auto* again = RE::TESFileArray::GetOrCreate(both.data(), 1);
            const auto remade = listSize();
            RE::TESFileContainer::KillAll();
            const auto cleared = listSize();
            std::memcpy(fileArrayList(), saved.data(), saved.size());
            ctx.note("lists",
                std::format("made {} (listed as GetOrCreate's {}), after KillAll size {} data {}, GetOrCreate again made {} ({}), KillAll again left {}",
                    made,
                    listed,
                    afterSize,
                    afterData ? "kept" : "freed",
                    remade,
                    again ? "a list" : "none",
                    cleared));
            if (!listed) {
                return Step::fail("GetOrCreate didn't put its lists in the swapped list");
            }
            if (afterSize != 0 || afterData) {
                return Step::fail("KillAll didn't free and empty the list of shared file lists");
            }
            if (remade != 1 || !again || cleared != 0) {
                return Step::fail("after KillAll, GetOrCreate of the same file didn't make a new list (or the second KillAll didn't free it)");
            }
            return Step::pass("KillAll freed every shared file list and emptied the list: GetOrCreate made the same file's list anew; the engine's list is back");
        }

        // ================================================================ load-form-buffer: TESFile::AddTESForm, TESForm::FreeFormBuffer

        constexpr std::uint32_t GRUP = 0x50555247;
        constexpr std::uint32_t MISC = 0x4353494D;
        constexpr std::uint32_t EDID = 0x44494445;
        constexpr char EDITOR_ID[] = "REBenchProbe";

        // the form system's shared save buffer and its size (TESFile::AddTESForm writes them out)
        void** formBuffer()
        {
            static REL::Relocation<void**> buffer{ REL::RelocationID(861812, 2689180, 861812, 4796467) };
            return buffer.get();
        }

        std::uint32_t* formBufferSize()
        {
            static REL::Relocation<std::uint32_t*> size{ REL::RelocationID(1081212, 2689181, 1081212, 4796468) };
            return size.get();
        }

        re::WatchSpec freeFormBufferSpec()
        {
            return startSpec("TESForm::FreeFormBuffer", REL::RelocationID(742714, 2193157), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" });
        }

        /**
         * A BSFile the engine's constructor makes in storage of the probe's own (as R14 files' OwnBSFile): mode 1 creates
         * the file to write. The destructor is the engine's (vtable slot 0, without freeing).
         */
        class OwnBSFile
        {
        public:
            OwnBSFile(const std::filesystem::path& a_path, const std::int32_t a_mode)
            {
                using ctor_t = RE::BSFile* (*)(void*, const char*, std::int32_t, std::uint64_t, bool);
                static REL::Relocation<ctor_t> ctor{ REL::RelocationID(10739, 2268933) };
                const auto text = a_path.string();
                _file = ctor(_storage->bytes.data(), text.c_str(), a_mode, 0x800, false);
            }

            OwnBSFile(const OwnBSFile&) = delete;
            OwnBSFile& operator=(const OwnBSFile&) = delete;

            ~OwnBSFile()
            {
                if (_file) {
                    using dtor_t = void* (*)(void*, std::uint32_t);
                    (*reinterpret_cast<dtor_t* const*>(_file))[0](_file, 0);
                }
            }

            [[nodiscard]] RE::BSFile* get() const noexcept
            {
                return _file;
            }

        private:
            struct alignas(16) Storage
            {
                std::array<std::byte, sizeof(RE::BSFile)> bytes{};
            };

            std::unique_ptr<Storage> _storage{ std::make_unique<Storage>() };
            RE::BSFile* _file = nullptr;
        };

        struct alignas(16) TESFileStorage
        {
            std::array<std::byte, sizeof(RE::TESFile)> bytes{};
        };

        /**
         * Caps' record (MISC 0xF) with one EDID chunk, as a form's CK save leaves it in the form buffer: 43 bytes.
         */
        std::string capsRecord()
        {
            std::string record(24, '\0');
            const std::uint32_t size = 6 + sizeof(EDITOR_ID);
            const std::uint32_t id = 0xF;
            std::memcpy(record.data(), &MISC, 4);
            std::memcpy(record.data() + 4, &size, 4);
            std::memcpy(record.data() + 12, &id, 4);
            record.append(reinterpret_cast<const char*>(&EDID), 4);
            const std::uint16_t length = sizeof(EDITOR_ID);
            record.append(reinterpret_cast<const char*>(&length), 2);
            record.append(EDITOR_ID, sizeof(EDITOR_ID));
            return record;
        }

        /**
         * A buffer on the engine's heap holding a_bytes, made the form buffer.
         */
        void setFormBuffer(const std::string& a_bytes)
        {
            auto* buffer = RE::malloc(a_bytes.size());
            std::memcpy(buffer, a_bytes.data(), a_bytes.size());
            *formBuffer() = buffer;
            *formBufferSize() = static_cast<std::uint32_t>(a_bytes.size());
        }

        /**
         * AddTESForm on a zeroed TESFile of the probe's own writing a file of its own, with the form buffer holding Caps'
         * record: the file gets Caps' MISC group (StartAndEndGroupsForForm) and the buffer's bytes, and AddTESForm's call of
         * FreeFormBuffer (watched) frees and nulls the buffer. FreeFormBuffer alone then frees a second buffer. The form
         * buffer and its size are put back.
         */
        Step formBufferStep(Context& ctx)
        {
            auto* caps = RE::TESForm::GetFormByID(0xF);
            if (!caps || caps->GetFormType() != RE::ENUM_FORM_ID::kMISC) {
                return Step::fail("no MISC form 0xF (Caps)");
            }
            const auto spec = freeFormBufferSpec();
            auto& watch = re::installWatch(spec);
            if (!watch.written()) {
                return Step::fail("no hook on FreeFormBuffer: " + watch.failure());
            }
            auto* const savedBuffer = *formBuffer();
            const auto savedSize = *formBufferSize();
            const auto path = probeFile("addtesform.esp");
            const RemoveOnExit remove{ path };
            const auto record = capsRecord();
            auto storage = std::make_unique<TESFileStorage>();
            auto* tes = reinterpret_cast<RE::TESFile*>(storage->bytes.data());
            RE::TES_RETURN_CODE added{};
            std::uint32_t freedByAdd = 0;
            void* leftByAdd = nullptr;
            {
                OwnBSFile own(path, 1);
                if (!own.get()) {
                    return Step::fail("the engine's BSFile constructor made nothing");
                }
                tes->SetFile(own.get());
                setFormBuffer(record);
                const auto before = watch.calls();
                added = tes->AddTESForm(caps);
                freedByAdd = watch.calls() - before;
                leftByAdd = *formBuffer();
                tes->EndGroup();
                tes->file = nullptr;
                own.get()->Close();
            }
            const auto bytes = readBytes(path);
            const bool group = bytes.size() == 24 + record.size() && dwordAt(bytes, 0) == GRUP && dwordAt(bytes, 4) == bytes.size() && dwordAt(bytes, 8) == MISC;
            const bool body = bytes.size() >= 24 + record.size() && bytes.compare(24, record.size(), record) == 0;
            ctx.note("AddTESForm",
                std::format("answered {}, FreeFormBuffer {} calls, the buffer {}; on disk {} bytes: GRUP MISC {}, Caps' record {}",
                    std::to_underlying(added),
                    freedByAdd,
                    leftByAdd ? "kept" : "nulled",
                    bytes.size(),
                    group,
                    body));
            const auto before = watch.calls();
            setFormBuffer("REBench");
            RE::TESForm::FreeFormBuffer();
            const auto freedAlone = watch.calls() - before;
            const auto leftAlone = *formBuffer();
            *formBuffer() = savedBuffer;
            *formBufferSize() = savedSize;
            ctx.note("FreeFormBuffer", std::format("{} calls, the buffer {}", freedAlone, leftAlone ? "kept" : "nulled"));
            if (added != RE::TES_RETURN_CODE::kNone || !group || !body) {
                return Step::fail("AddTESForm didn't write Caps' MISC group around the form buffer's record");
            }
            if (freedByAdd != 1 || leftByAdd) {
                return Step::fail("AddTESForm didn't free the form buffer through FreeFormBuffer");
            }
            if (freedAlone != 1 || leftAlone) {
                return Step::fail("FreeFormBuffer didn't free and null the form buffer");
            }
            return Step::pass("AddTESForm wrote Caps' group and the buffer's record and freed the buffer (FreeFormBuffer seen); FreeFormBuffer alone nulls it");
        }

        // ================================================================ load-delete-file-list: TESFile::DeleteFileList

        re::WatchSpec tesFileDtorSpec()
        {
            return startSpec("TESFile::~TESFile", REL::RelocationID(226797, 2192487), { "48895C2410", "48895C2410", "48895C2410", "48895C2410" });
        }

        /**
         * DeleteFileList on a list of the probe's own holding two zeroed TESFiles on the engine's heap: the engine destroys
         * each (~TESFile watched, in list order) and frees it, and empties the list.
         */
        Step deleteFileListStep(Context& ctx)
        {
            const auto spec = tesFileDtorSpec();
            auto& watch = re::installWatch(spec);
            if (!watch.written()) {
                return Step::fail("no hook on ~TESFile: " + watch.failure());
            }
            std::array<RE::TESFile*, 2> files{};
            for (auto& file : files) {
                file = static_cast<RE::TESFile*>(RE::malloc(sizeof(RE::TESFile)));
                std::memset(static_cast<void*>(file), 0, sizeof(RE::TESFile));
            }
            RE::BSSimpleList<RE::TESFile*> list;
            list.push_front(files[1]);
            list.push_front(files[0]);
            const auto before = watch.calls();
            RE::TESFile::DeleteFileList(&list);
            const auto calls = callsSince(watch, before);
            std::vector<std::uint64_t> destroyed;
            for (const auto& call : calls) {
                if (call.args[0] == reinterpret_cast<std::uint64_t>(files[0]) || call.args[0] == reinterpret_cast<std::uint64_t>(files[1])) {
                    destroyed.push_back(call.args[0]);
                }
            }
            ctx.note("destroyed", std::format("{} of the probe's 2 files ({} ~TESFile calls), the list {}", destroyed.size(), calls.size(), list.empty() ? "empty" : "not empty"));
            if (destroyed.size() != 2 || destroyed[0] != reinterpret_cast<std::uint64_t>(files[0]) || destroyed[1] != reinterpret_cast<std::uint64_t>(files[1])) {
                return Step::fail("DeleteFileList didn't destroy the list's two files in order");
            }
            if (!list.empty()) {
                return Step::fail("DeleteFileList didn't empty the list");
            }
            return Step::pass("both files destroyed by ~TESFile in list order and the list emptied");
        }

        // ================================================================ load-stack-init-load: BGSInventoryItem::Stack::InitLoadGame

        /**
         * Stack::InitLoadGame on a stack of the probe's own whose extra data names a reference of the probe's own as its
         * original. The function tests GetOriginalReferenceHandle (tested), which reads ExtraReferenceHandles (0x1C), not
         * ExtraOriginalReference: with a valid handle it reads no buffer and makes the stack share the reference's extra
         * data list; without one it reads the buffer (a null one crashes). The engine never calls it (BGSInventoryItem::
         * InitLoadGame inlines it), so the buffer branch can't be watched.
         */
        Step stackInitStep(Context& ctx)
        {
            auto* form = RE::TESForm::GetFormByID(0xF);
            auto* object = form ? form->As<RE::TESBoundObject>() : nullptr;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (!object || !player) {
                return Step::fail("no Caps or no player");
            }
            auto position = player->data.location;
            position.x += 100.0F;
            const auto handle = f4cf::game::placeInWorld(*object, position, 0.0F);
            const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return Step::fail("no reference placed");
            }
            ctx.ownRef(reference->GetFormID());
            const auto destroy = [&](Step a_step) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
                return a_step;
            };
            auto* shared = reference->extraList.get();
            if (!shared) {
                return destroy(Step::fail("the placed reference has no extra data list"));
            }
            // an ExtraReferenceHandles of the probe's own on the game heap (the list frees it), naming the reference as original
            auto* memory = static_cast<std::byte*>(RE::malloc(sizeof(RE::ExtraReferenceHandles)));
            if (!memory) {
                return destroy(Step::fail("no memory for an ExtraReferenceHandles"));
            }
            std::memset(memory, 0, sizeof(RE::ExtraReferenceHandles));
            auto* handles = reinterpret_cast<RE::ExtraReferenceHandles*>(memory);
            RE::stl::emplace_vtable(handles);
            memory[0x12] = static_cast<std::byte>(RE::EXTRA_DATA_TYPE::kReferenceHandle);
            handles->originalRef = handle;
            auto* extra = new RE::ExtraDataList();
            RE::BSTSmartPointer<RE::ExtraDataList> owner(extra);
            extra->AddExtra(handles);
            const bool named = extra->GetOriginalReferenceHandle() == handle;
            if (!named) {
                // a stack without a valid original reference takes the buffer branch: no call
                owner.reset();
                return destroy(Step::fail("ExtraReferenceHandles didn't name the reference as original (GetOriginalReferenceHandle, tested)"));
            }
            alignas(16) std::array<std::byte, sizeof(RE::BGSInventoryItem::Stack)> storage{};
            auto* stack = reinterpret_cast<RE::BGSInventoryItem::Stack*>(storage.data());
            stack->extra = owner;
            owner.reset();
            stack->InitLoadGame(nullptr);
            const auto* after = stack->extra.get();
            stack->extra.reset();
            ctx.note("stack", std::format("original reference named {}; the stack's extra data {} (the reference's {})", named, hex(after), hex(shared)));
            if (after != shared) {
                return destroy(Step::fail("InitLoadGame didn't make the stack share its original reference's extra data list"));
            }
            return destroy(Step::pass("the stack's extra data became its original reference's list, as the load does for a stack taken from a reference"));
        }

        // ================================================================ load-nistream-sdm-startup: NiStream::SDMInit at start-up

        // NiStream's static data: the loader map, the post-process array, the made flag
        void** sdmLoaders()
        {
            static REL::Relocation<void**> loaders{ REL::RelocationID(1053925, 2703535) };
            return loaders.get();
        }

        void** sdmPostProcess()
        {
            static REL::Relocation<void**> array{ REL::RelocationID(1273397, 2703536) };
            return array.get();
        }

        bool* sdmMade()
        {
            static REL::Relocation<bool*> made{ REL::RelocationID(1493021, 2703537) };
            return made.get();
        }

        // SDMInit's start reads rip-relative memory in its 5th byte: its one call, in NiMain's library init (og 1520477,
        // ng/ae 2270815), at start-up from Main::StartUp
        re::WatchSpec sdmInitSiteSpec()
        {
            const REL::Relocation<std::uintptr_t> at{ REL::VariantID(107101, 2270601, 0x1C3ABC0) };
            static constexpr std::array<std::uintptr_t, 4> SITE{ 0x1bc5f4c, 0x15ccabc, 0x16e7b6c, 0x1c469ac };
            return { .binding = "NiStream::SDMInit (NiMain's init)", .function = at.address(), .site = REL::Module::get().base() + SITE[re::runtimeIndex()] };
        }

        /**
         * Kept right after the start-up's SDMInit returned: the loader map and post-process array it made, by address and
         * RTTI class, and the made flag.
         */
        std::string sdmText()
        {
            return std::format("{}|{}|{}|{}|{}", hex(*sdmLoaders()), className(*sdmLoaders()), hex(*sdmPostProcess()), className(*sdmPostProcess()), *sdmMade());
        }

        Step sdmStartupStep(Context& ctx)
        {
            const auto spec = sdmInitSiteSpec();
            const auto& watch = re::installWatch(spec, true);
            if (!watch.written()) {
                return Step::fail("no hook on SDMInit's call: " + watch.failure());
            }
            const auto calls = watch.recent();
            if (calls.empty()) {
                return Step::fail("the start-up's SDMInit call wasn't seen (the hook went in after it?)");
            }
            const auto kept = keptText(watch, calls.back());
            const auto now = sdmText();
            ctx.note("at start-up", kept);
            ctx.note("now", now);
            const auto loaders = className(*sdmLoaders());
            const auto array = className(*sdmPostProcess());
            if (watch.calls() != 1) {
                return Step::fail(std::format("SDMInit ran {} times at start-up", watch.calls()));
            }
            if (loaders.find("NiTString") == std::string::npos || array.find("NiTPrimitiveArray") == std::string::npos || !*sdmMade()) {
                return Step::fail(std::format("NiStream's static data isn't a loader map and a post-process array: {} / {}", loaders, array));
            }
            if (kept.substr(0, kept.rfind('|')) != now.substr(0, now.rfind('|'))) {
                return Step::fail("NiStream's static data isn't what the start-up's SDMInit made");
            }
            return Step::pass("the start-up's one SDMInit made NiStream's loader map and post-process array, kept since");
        }

        void sdmStartupAtLoad()
        {
            auto& watch = re::installWatch(sdmInitSiteSpec(), true);
            if (!watch.written()) {
                logger::warn("REBench load watch {}: {}", sdmInitSiteSpec().binding, watch.failure());
                return;
            }
            keepText(watch, [](const re::WatchCall&) {
                return sdmText();
            });
        }

        // ================================================================ load-nistream-sdm-cycle: SDMInit, SDMShutdown (Crashy)

        struct DeleteRecord
        {
            void* object{ nullptr };
            std::uint32_t flags{ 0 };
        };

        // the deleting destructors the probe's vtable copies call on
        struct SdmDeletes
        {
            void* (*loadersDelete)(void*, std::uint32_t){ nullptr };
            void* (*arrayDelete)(void*, std::uint32_t){ nullptr };
            std::vector<DeleteRecord> seen;
        };

        SdmDeletes& sdmDeletes()
        {
            static SdmDeletes deletes;
            return deletes;
        }

        void* recordLoadersDelete(void* a_self, const std::uint32_t a_flags)
        {
            sdmDeletes().seen.push_back({ a_self, a_flags });
            return sdmDeletes().loadersDelete(a_self, a_flags);
        }

        void* recordArrayDelete(void* a_self, const std::uint32_t a_flags)
        {
            sdmDeletes().seen.push_back({ a_self, a_flags });
            return sdmDeletes().arrayDelete(a_self, a_flags);
        }

        /**
         * Points a_object at a copy of its vtable (a_slots slots) whose slot 0 is a_record; gives the original slot 0.
         */
        template <std::size_t N>
        void* divertDelete(void* a_object, std::array<void*, N>& a_copy, void* a_record)
        {
            auto* const* vtable = *static_cast<void* const* const*>(a_object);
            std::copy_n(vtable, N, a_copy.begin());
            void* original = a_copy[0];
            a_copy[0] = a_record;
            *static_cast<void***>(a_object) = a_copy.data();
            return original;
        }

        /**
         * SDMInit, then SDMShutdown, with NiStream's static data saved and put back after: SDMInit makes a new loader map and
         * post-process array (RTTI); SDMShutdown deletes exactly those two (their vtables pointed at copies whose deleting
         * destructor records the call). A model load on another thread in between would find no loader: run it alone, at
         * the main menu.
         */
        Step sdmCycleStep(Context& ctx)
        {
            ctx.note("RESTART", "Crashy: restart the game after this probe");
            const auto savedLoaders = *sdmLoaders();
            const auto savedArray = *sdmPostProcess();
            const auto savedMade = *sdmMade();
            static std::array<void*, 24> loadersTable{};
            static std::array<void*, 24> arrayTable{};
            auto& deletes = sdmDeletes();
            deletes.seen.clear();
            deletes.seen.reserve(8);
            *sdmMade() = false;
            RE::NiStream::SDMInit();
            auto* const madeLoaders = *sdmLoaders();
            auto* const madeArray = *sdmPostProcess();
            const bool made = *sdmMade();
            const auto loadersClass = className(madeLoaders);
            const auto arrayClass = className(madeArray);
            const bool fresh = madeLoaders && madeArray && madeLoaders != savedLoaders && madeArray != savedArray;
            if (fresh) {
                deletes.loadersDelete = reinterpret_cast<void* (*)(void*, std::uint32_t)>(divertDelete(madeLoaders, loadersTable, reinterpret_cast<void*>(&recordLoadersDelete)));
                deletes.arrayDelete = reinterpret_cast<void* (*)(void*, std::uint32_t)>(divertDelete(madeArray, arrayTable, reinterpret_cast<void*>(&recordArrayDelete)));
                RE::NiStream::SDMShutdown();
            }
            *sdmLoaders() = savedLoaders;
            *sdmPostProcess() = savedArray;
            *sdmMade() = savedMade;
            ctx.note("SDMInit", std::format("loaders {} {}, post-process {} {}, made {}", hex(madeLoaders), loadersClass, hex(madeArray), arrayClass, made));
            if (!fresh || !made || loadersClass.find("NiTString") == std::string::npos || arrayClass.find("NiTPrimitiveArray") == std::string::npos) {
                return Step::fail("SDMInit didn't make a new loader map and post-process array and set the made flag");
            }
            std::string seen;
            for (const auto& record : deletes.seen) {
                seen += std::format("{} flags {}; ", hex(record.object), record.flags);
            }
            ctx.note("SDMShutdown deleted", seen);
            const auto deleted = [&](const void* a_object) {
                return std::ranges::any_of(deletes.seen, [&](const DeleteRecord& a_record) {
                    return a_record.object == a_object && (a_record.flags & 1) != 0;
                });
            };
            if (deletes.seen.size() != 2 || !deleted(madeLoaders) || !deleted(madeArray)) {
                return Step::fail("SDMShutdown didn't delete the loader map and the post-process array SDMInit made");
            }
            return Step::pass("SDMInit made a loader map and a post-process array; SDMShutdown deleted both; the game's static data is back");
        }

        // ================================================================ load-mem-pools: MemoryManager::SpecifyPools (Crashy)

        constexpr std::size_t SMALL_BLOCK_ALLOCATOR_SIZE = 0x1268;

        // the engine's one BSSmallBlockAllocator, which SpecifyPools constructs in place
        std::byte* smallBlockAllocator()
        {
            static REL::Relocation<std::byte*> allocator{ REL::RelocationID(1268250, 2703164) };
            return allocator.get();
        }

        /**
         * The process's other threads, suspended while it lives and resumed after.
         */
        class SuspendOthers
        {
        public:
            SuspendOthers()
            {
                const auto self = GetCurrentThreadId();
                const auto process = GetCurrentProcessId();
                const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
                if (snapshot == INVALID_HANDLE_VALUE) {
                    return;
                }
                THREADENTRY32 entry{ .dwSize = sizeof(THREADENTRY32) };
                std::vector<DWORD> ids;
                for (auto more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
                    if (entry.th32OwnerProcessID == process && entry.th32ThreadID != self) {
                        ids.push_back(entry.th32ThreadID);
                    }
                }
                CloseHandle(snapshot);
                _threads.reserve(ids.size());
                for (const auto id : ids) {
                    if (auto* thread = OpenThread(THREAD_SUSPEND_RESUME, FALSE, id)) {
                        if (SuspendThread(thread) != static_cast<DWORD>(-1)) {
                            _threads.push_back(thread);
                        } else {
                            CloseHandle(thread);
                        }
                    }
                }
            }

            SuspendOthers(const SuspendOthers&) = delete;
            SuspendOthers& operator=(const SuspendOthers&) = delete;

            ~SuspendOthers()
            {
                for (auto* thread : _threads) {
                    ResumeThread(thread);
                    CloseHandle(thread);
                }
            }

            [[nodiscard]] std::size_t count() const noexcept
            {
                return _threads.size();
            }

        private:
            std::vector<HANDLE> _threads;
        };

        template <class T>
        T fieldAt(const std::byte* a_base, const std::size_t a_offset)
        {
            T value{};
            std::memcpy(&value, a_base + a_offset, sizeof(T));
            return value;
        }

        /**
         * SpecifyPools on a zeroed MemoryManager of the probe's own, with the process's other threads suspended and the
         * engine's small-block allocator saved and put back byte for byte: it constructs the allocator in place (the
         * engine's object: a second construction there is the binding's whole effect) with the 1 GB pool size the game's
         * start-up gave it, a new reservation, and points the probe's manager at it. Nothing is allocated meanwhile; the
         * new reservation is released after.
         */
        Step memPoolsStep(Context& ctx)
        {
            ctx.note("RESTART", "Crashy: restart the game after this probe");
            auto storage = std::make_unique<ManagerStorage>();
            auto& own = *reinterpret_cast<RE::MemoryManager*>(storage->bytes.data());
            auto saved = std::make_unique<std::array<std::byte, SMALL_BLOCK_ALLOCATOR_SIZE>>();
            auto made = std::make_unique<std::array<std::byte, SMALL_BLOCK_ALLOCATOR_SIZE>>();
            auto* const allocator = smallBlockAllocator();
            std::size_t suspended = 0;
            {
                const SuspendOthers others;
                suspended = others.count();
                std::memcpy(saved->data(), allocator, saved->size());
                own.SpecifyPools();
                std::memcpy(made->data(), allocator, made->size());
                std::memcpy(allocator, saved->data(), saved->size());
            }
            const auto savedVtable = fieldAt<std::uintptr_t>(saved->data(), 0);
            const auto madeVtable = fieldAt<std::uintptr_t>(made->data(), 0);
            const auto savedPool = fieldAt<std::uint32_t>(saved->data(), 0x1230);
            const auto madePool = fieldAt<std::uint32_t>(made->data(), 0x1230);
            const auto savedBase = fieldAt<void*>(saved->data(), 0x1238);
            const auto madeBase = fieldAt<void*>(made->data(), 0x1238);
            if (madeBase && madeBase != savedBase) {
                VirtualFree(madeBase, 0, MEM_RELEASE);
            }
            ctx.note("SpecifyPools",
                std::format("{} threads suspended; the manager's allocator {} (the engine's {}); class {}, the game's {}; pool size {:#x} (the game's {:#x}); reservation {} (the "
                            "game's {})",
                    suspended,
                    hex(own.smallBlockAllocator),
                    hex(allocator),
                    className(allocator),
                    madeVtable == savedVtable ? "the same vtable" : "another vtable",
                    madePool,
                    savedPool,
                    hex(madeBase),
                    hex(savedBase)));
            if (reinterpret_cast<const std::byte*>(own.smallBlockAllocator) != allocator) {
                return Step::fail("SpecifyPools didn't point the manager at the engine's small-block allocator");
            }
            if (savedPool == 0 && !savedBase) {
                // Buffout 4 / Addictol replace the manager before start-up constructs the allocator: nothing to compare with
                return Step::skip("the game's small-block allocator was never constructed: a memory-manager patch replaced it; run with it off");
            }
            if (madeVtable != savedVtable || madePool != savedPool || !madeBase || madeBase == savedBase) {
                return Step::fail("SpecifyPools didn't construct a small-block allocator like the game's start-up did, with a reservation of its own");
            }
            return Step::pass("SpecifyPools constructed the small-block allocator in place as the start-up did (class, 1 GB pool) and pointed the manager at it");
        }

        // ================================================================ load-form-structures: TESForm::ReleaseFormDataStructures (Crashy)

        using FormMap = RE::BSTHashMap<std::uint32_t, RE::TESForm*>;
        using EditorIDMap = RE::BSTHashMap<RE::BSFixedString, RE::TESForm*>;

        FormMap** allFormsPlace()
        {
            static REL::Relocation<FormMap**> place{ REL::RelocationID(422985, 2689178, 422985, 4796465) };
            return place.get();
        }

        EditorIDMap** allFormsByEditorIDPlace()
        {
            static REL::Relocation<EditorIDMap**> place{ REL::RelocationID(642758, 2689179, 642758, 4796466) };
            return place.get();
        }

        /**
         * ReleaseFormDataStructures with the form maps swapped for maps of the probe's own on the engine's heap (one entry
         * each), under both maps' write locks, put back after: it must free the probe's maps and null both places, which
         * GetAllForms / GetAllFormsByEditorID (tested) then read.
         */
        Step formStructuresStep(Context& ctx)
        {
            ctx.note("RESTART", "Crashy: restart the game after this probe");
            auto* caps = RE::TESForm::GetFormByID(0xF);
            auto* ownForms = new (RE::malloc(sizeof(FormMap))) FormMap();
            ownForms->emplace(0xF, caps);
            auto* ownEditorIDs = new (RE::malloc(sizeof(EditorIDMap))) EditorIDMap();
            ownEditorIDs->emplace(RE::BSFixedString("REBenchProbeLoad"), caps);
            const auto& [forms, formsLock] = RE::TESForm::GetAllForms();
            const auto& [editorIDs, editorIDsLock] = RE::TESForm::GetAllFormsByEditorID();
            (void)forms;
            (void)editorIDs;
            bool formsNulled = false;
            bool editorIDsNulled = false;
            {
                const RE::BSAutoWriteLock formsGuard{ formsLock.get() };
                const RE::BSAutoWriteLock editorIDsGuard{ editorIDsLock.get() };
                auto* const savedForms = *allFormsPlace();
                auto* const savedEditorIDs = *allFormsByEditorIDPlace();
                *allFormsPlace() = ownForms;
                *allFormsByEditorIDPlace() = ownEditorIDs;
                RE::TESForm::ReleaseFormDataStructures();
                formsNulled = RE::TESForm::GetAllForms().first == nullptr;
                editorIDsNulled = RE::TESForm::GetAllFormsByEditorID().first == nullptr;
                *allFormsPlace() = savedForms;
                *allFormsByEditorIDPlace() = savedEditorIDs;
            }
            ctx.note("after the call", std::format("allForms {}, allFormsByEditorID {}", formsNulled ? "null" : "kept", editorIDsNulled ? "null" : "kept"));
            if (!formsNulled || !editorIDsNulled) {
                return Step::fail("ReleaseFormDataStructures didn't free and null both form maps");
            }
            return Step::pass("both form maps (the probe's) freed and nulled; the game's maps are back");
        }

        // ================================================================ load-kill-statics: TESObjectCELL::KillStatics (Crashy, byName)

        re::WatchSpec islandRemoveSpec()
        {
            return startSpec("FOIslandActivationListener::RemoveFromWorld",
                REL::RelocationID(1263596, 2208580),
                { "4883EC384885C9", "4883EC384885C9", "4883EC384885C9", "4883EC384885C9" });
        }

        re::WatchSpec combinedGeometryKillSpec()
        {
            return startSpec("BGSCombinedCellGeometryDB::KillSDM", REL::RelocationID(1333500, 2199277), { "40534883EC20", "40564883EC20", "40564883EC20", "40534883EC20" });
        }

        // the static KillStatics releases and frees after the geometry database (OG 108027)
        void** killStaticsHolder()
        {
            static REL::Relocation<void**> holder{ REL::RelocationID(108027, 2690830, 108027, 4798119) };
            return holder.get();
        }

        /**
         * KillStatics for real (no game path reaches it on qqq: Main::Shutdown never runs there): the island listener
         * leaves the exterior physics world (watched: the world ExteriorCellSingleton held), the combined geometry
         * database's statics go (watched), ExteriorCellSingleton (tested) and the static at OG 108027 are null after.
         * The exterior world is gone: the session must restart.
         */
        Step killStaticsStep(Context& ctx)
        {
            ctx.note("RESTART", "the exterior physics world is gone: restart the game after this probe");
            auto* singleton = RE::ExteriorCellSingleton::GetSingleton();
            if (!singleton || !singleton->exteriorWorld) {
                return Step::skip("no exterior cell singleton with a world in this session (KillStatics reads it)");
            }
            const auto* world = singleton->exteriorWorld.get();
            const std::vector<re::WatchSpec> specs{ islandRemoveSpec(), combinedGeometryKillSpec() };
            const auto watches = installAll(ctx, specs);
            for (std::size_t i = 0; i < specs.size(); ++i) {
                if (!watches[i]->written()) {
                    return Step::fail(std::format("no hook on {}: {}", specs[i].binding, watches[i]->failure()));
                }
            }
            const auto removeBefore = watches[0]->calls();
            const auto killBefore = watches[1]->calls();
            const bool held = *killStaticsHolder() != nullptr;
            RE::TESObjectCELL::KillStatics();
            const auto removes = callsSince(*watches[0], removeBefore);
            const auto kills = watches[1]->calls() - killBefore;
            const bool singletonGone = RE::ExteriorCellSingleton::GetSingleton() == nullptr;
            const bool holderGone = *killStaticsHolder() == nullptr;
            ctx.note("KillStatics",
                std::format("RemoveFromWorld {} calls (on the exterior world {}), geometry KillSDM {} calls, ExteriorCellSingleton {}, OG 108027 {} -> {}",
                    removes.size(),
                    !removes.empty() && removes.back().args[0] == reinterpret_cast<std::uint64_t>(world),
                    kills,
                    singletonGone ? "null" : "kept",
                    held ? "set" : "null",
                    holderGone ? "null" : "set"));
            if (removes.size() != 1 || removes[0].args[0] != reinterpret_cast<std::uint64_t>(world)) {
                return Step::fail("KillStatics didn't take the island listener out of the exterior world");
            }
            if (kills != 1 || !singletonGone || !holderGone) {
                return Step::fail("KillStatics didn't kill the geometry database's statics and null its two statics");
            }
            return Step::pass("the island listener left the exterior world, the combined geometry database's statics were killed, both statics nulled");
        }

        // ================================================================ load-full-reset-run: TESDataHandler::ClearData (Crashy, byName)

        re::WatchSpec releaseStructuresSpec()
        {
            return startSpec("TESForm::ReleaseFormDataStructures", REL::RelocationID(783949, 2193153), { "48895C2408", "48895C2418", "48895C2418", "48895C2408" });
        }

        struct ResetState
        {
            bool armed = false;
            std::uint32_t clearCalls = 0;
            std::uint32_t compileCalls = 0;
            std::uint32_t releaseCalls = 0;
            std::size_t formsBefore = 0;
        };

        // what ClearData left, read on its thread as it returned
        struct ClearedText
        {
            std::mutex lock;
            std::string text;
        };

        ClearedText& clearedText()
        {
            static ClearedText kept;
            return kept;
        }

        std::size_t formCount()
        {
            const auto& [map, lock] = RE::TESForm::GetAllForms();
            return map ? map->size() : 0;
        }

        // the hang trail: the first after this long without a step (a full reload of the test installs takes 20-100 s), then
        // one a minute, at most TRAIL_COUNT; the first lists every thread, the later ones the game thread only
        constexpr std::int64_t TRAIL_QUIET_MS = 120000;
        constexpr std::int64_t TRAIL_EVERY_MS = 60000;
        constexpr int TRAIL_COUNT = 4;
        constexpr std::size_t TRAIL_FRAMES = 24;
        constexpr std::size_t TRAIL_MODULES = 512;
        // NtQueryInformationThread's ThreadQuerySetWin32StartAddress
        constexpr int THREAD_START_ADDRESS = 9;

        using QueryThreadFn = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);

        struct TrailModule
        {
            std::uintptr_t base = 0;
            std::uintptr_t end = 0;
            std::array<char, 64> name{};
        };

        // static and trivially destructible: the trail's thread is detached and may outlive the probe
        struct HangTrail
        {
            std::atomic<bool> running = false;
            std::atomic<bool> stop = false;
            std::atomic<std::int64_t> heartbeat = 0;
            std::atomic<int> trails = 0;
            std::uint32_t gameThread = 0;
            QueryThreadFn queryThread = nullptr;
            std::size_t moduleCount = 0;
            std::array<TrailModule, TRAIL_MODULES> modules{};
        };

        HangTrail& hangTrail()
        {
            static HangTrail trail;
            return trail;
        }

        std::int64_t nowMs()
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        /**
         * The process's modules (base, end, name) for naming the trail's frames, read on the game thread when the trail starts:
         * the module walk and GetModuleHandle can wait on loader locks, which a stopped game thread may hold.
         */
        void snapshotModules(HangTrail& a_trail)
        {
            a_trail.moduleCount = 0;
            const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
            if (snapshot == INVALID_HANDLE_VALUE) {
                return;
            }
            MODULEENTRY32W entry{ .dwSize = sizeof(MODULEENTRY32W) };
            for (auto more = Module32FirstW(snapshot, &entry); more && a_trail.moduleCount < TRAIL_MODULES; more = Module32NextW(snapshot, &entry)) {
                auto& module = a_trail.modules[a_trail.moduleCount++];
                module.base = reinterpret_cast<std::uintptr_t>(entry.modBaseAddr);
                module.end = module.base + entry.modBaseSize;
                std::size_t i = 0;
                for (; i + 1 < module.name.size() && entry.szModule[i] != L'\0'; ++i) {
                    module.name[i] = entry.szModule[i] < 0x80 ? static_cast<char>(entry.szModule[i]) : '?';
                }
                module.name[i] = '\0';
            }
            CloseHandle(snapshot);
        }

        std::string frameName(const HangTrail& a_trail, const std::uintptr_t a_address)
        {
            for (std::size_t i = 0; i < a_trail.moduleCount; ++i) {
                const auto& module = a_trail.modules[i];
                if (a_address >= module.base && a_address < module.end) {
                    return std::format("{}+0x{:X}", module.name.data(), a_address - module.base);
                }
            }
            return std::format("0x{:X}", a_address);
        }

        /**
         * One frame up from a_context under SEH: a frame without unwind data is a leaf (its return address at Rsp). False
         * when a read faults or there is no caller. No C++ object here: __try needs none to unwind.
         */
        bool unwindOnce(CONTEXT& a_context)
        {
            __try {
                DWORD64 imageBase = 0;
                auto* entry = RtlLookupFunctionEntry(a_context.Rip, &imageBase, nullptr);
                if (!entry) {
                    a_context.Rip = *reinterpret_cast<const DWORD64*>(a_context.Rsp);
                    a_context.Rsp += sizeof(DWORD64);
                } else {
                    void* handlerData = nullptr;
                    DWORD64 establisher = 0;
                    RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, a_context.Rip, entry, &a_context, &handlerData, &establisher, nullptr);
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
            return a_context.Rip != 0;
        }

        /**
         * Up to TRAIL_FRAMES return addresses of a_threadId's stack, innermost first. The thread is suspended only while its
         * registers are read, then walked on its live stack: a blocked thread's stack holds still, and every read is
         * guarded, so a running thread gives a wrong walk, never a fault. Nothing that can take a lock runs while it is suspended.
         */
        std::vector<std::uintptr_t> captureThread(const std::uint32_t a_threadId)
        {
            std::vector<std::uintptr_t> frames;
            const auto thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, a_threadId);
            if (!thread) {
                return frames;
            }
            CONTEXT context{};
            context.ContextFlags = CONTEXT_FULL;
            bool read = false;
            if (SuspendThread(thread) != static_cast<DWORD>(-1)) {
                read = GetThreadContext(thread, &context) != FALSE;
                ResumeThread(thread);
            }
            CloseHandle(thread);
            if (!read) {
                return frames;
            }
            const auto top = context.Rsp;
            frames.push_back(context.Rip);
            while (frames.size() < TRAIL_FRAMES && unwindOnce(context) && context.Rsp > top && context.Rsp - top < 0x100000) {
                frames.push_back(context.Rip);
            }
            return frames;
        }

        /**
         * Logs the game thread's stack and, with a_allThreads, every other thread's with its start address, as module+offset.
         */
        void logTrail(const bool a_allThreads, const std::int64_t a_quietMs)
        {
            const auto& trail = hangTrail();
            const auto describe = [&trail](const std::vector<std::uintptr_t>& a_frames) {
                std::string text;
                for (const auto frame : a_frames) {
                    text += (text.empty() ? "" : " < ") + frameName(trail, frame);
                }
                return text.empty() ? std::string("(not read)") : text;
            };
            logger::warn("probe R16a/load-full-reset-run: no step for {} s; stacks innermost first", a_quietMs / 1000);
            logger::warn("  game thread {}: {}", trail.gameThread, describe(captureThread(trail.gameThread)));
            if (!a_allThreads) {
                return;
            }
            const auto self = GetCurrentThreadId();
            const auto process = GetCurrentProcessId();
            const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            if (snapshot == INVALID_HANDLE_VALUE) {
                return;
            }
            THREADENTRY32 entry{ .dwSize = sizeof(THREADENTRY32) };
            for (auto more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
                if (entry.th32OwnerProcessID != process || entry.th32ThreadID == trail.gameThread || entry.th32ThreadID == self) {
                    continue;
                }
                std::uintptr_t start = 0;
                if (trail.queryThread) {
                    if (const auto thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, entry.th32ThreadID)) {
                        trail.queryThread(thread, THREAD_START_ADDRESS, &start, sizeof(start), nullptr);
                        CloseHandle(thread);
                    }
                }
                logger::warn("  thread {} (starts at {}): {}", entry.th32ThreadID, frameName(trail, start), describe(captureThread(entry.th32ThreadID)));
            }
            CloseHandle(snapshot);
        }

        /**
         * Starts the hang trail on the game thread: a detached thread that logs the stacks once no step has run for
         * TRAIL_QUIET_MS (the reset runs inside Main::Run, so no frame reaches the probe until it ends), then every
         * TRAIL_EVERY_MS, at most TRAIL_COUNT times, and ends when the probe ends.
         */
        void startHangTrail()
        {
            auto& trail = hangTrail();
            trail.heartbeat = nowMs();
            trail.stop = false;
            if (trail.running.exchange(true)) {
                return;
            }
            trail.trails = 0;
            trail.gameThread = GetCurrentThreadId();
            if (const auto ntdll = GetModuleHandleW(L"ntdll.dll")) {
                trail.queryThread = reinterpret_cast<QueryThreadFn>(GetProcAddress(ntdll, "NtQueryInformationThread"));
            }
            snapshotModules(trail);
            std::thread([] {
                auto& trail = hangTrail();
                std::int64_t last = 0;
                while (!trail.stop && trail.trails < TRAIL_COUNT) {
                    std::this_thread::sleep_for(std::chrono::seconds(1));
                    const auto now = nowMs();
                    const auto quiet = now - trail.heartbeat.load();
                    if (!trail.stop && quiet >= TRAIL_QUIET_MS && now - last >= TRAIL_EVERY_MS) {
                        logTrail(trail.trails == 0, quiet);
                        last = now;
                        ++trail.trails;
                    }
                }
                trail.running = false;
            }).detach();
        }

        /**
         * The full reset a changed plugin list asks for at the main menu, its watches written when the probe runs (none at
         * plugin load): Main::PerformGameReset calls ClearData once on TESDataHandler, which returns with clearingData off
         * and the form map holding a small part of the forms (or freed: ReleaseFormDataStructures, watched, runs when the
         * last form goes); CompileFiles loads the data again and the main menu comes back with Fallout4.esm at index 0.
         */
        Step fullResetBody(Context& ctx)
        {
            ctx.note("RESTART", "Crashy: restart the game after this probe");
            auto& state = ctx.state<ResetState>();
            if (!state.armed) {
                std::string loaded;
                for (const auto* module :
                    { L"po3_SpellPerkItemDistributorF4.dll", L"Buffout4.dll", L"Addictol.dll", L"FusionFramework.dll", L"FusionMap.dll", L"FusionTools.dll", L"FusionHUD.dll" }) {
                    if (GetModuleHandleW(module)) {
                        loaded += std::filesystem::path(module).string() + " ";
                    }
                }
                ctx.note("hooking mods loaded", loaded.empty() ? std::string("none of SPID-F4, Buffout4, Addictol, the Fusion family") : loaded);
                if (GetModuleHandleW(L"po3_SpellPerkItemDistributorF4.dll")) {
                    return Step::skip(
                        "SPID-F4 (po3_SpellPerkItemDistributorF4.dll) is loaded: its GameDataReady handler calls null when the reset's reload ends "
                        "(VR crash-2026-12-24-12-26-30); run in a session without it");
                }
                if (GetModuleHandleW(L"GardenOfEdenPapyrusExtender.dll")) {
                    return Step::skip(
                        "Garden of Eden Papyrus Script Extender (GardenOfEdenPapyrusExtender.dll) is loaded: it installs itself again on the reset's second "
                        "data load and stops the game thread on its own message box (GOESE::Install::293, v23.7); run in a session without it");
                }
            }
            const std::vector<re::WatchSpec> specs{ d_watch::TESDataHandler__ClearData(), d_watch::TESDataHandler__CompileFiles(), releaseStructuresSpec() };
            const auto watches = installAll(ctx, specs);
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!state.armed) {
                for (std::size_t i = 0; i < specs.size(); ++i) {
                    if (!watches[i]->written()) {
                        return Step::fail(std::format("no hook on {}: {}", specs[i].binding, watches[i]->failure()));
                    }
                }
                watches[0]->setAfter([](const re::WatchCall& a_call) {
                    const auto* data = reinterpret_cast<const RE::TESDataHandler*>(a_call.args[0]);
                    const auto text = std::format("{}|{}|{}", hex(data), data ? data->GetRuntimeData().clearingData : true, formCount());
                    logger::info("probe R16a/load-full-reset-run: ClearData returned (handler|clearingData|forms) {}", text);
                    const std::scoped_lock lock(clearedText().lock);
                    clearedText().text = text;
                });
                state = { true, watches[0]->calls(), watches[1]->calls(), watches[2]->calls(), formCount() };
                startHangTrail();
                auto* main = RE::Main::GetSingleton();
                main->resetGame = true;
                main->fullReset = true;
                return Step::next();
            }
            const auto* ui = RE::UI::GetSingleton();
            const bool back = watches[1]->calls() > state.compileCalls && RE::Main::QGameDataLoaded() && ui && ui->GetMenuOpen("MainMenu") && !ui->GetMenuOpen("LoadingMenu");
            if (!back) {
                return ctx.frame() < 18000 ? Step::next() : Step::fail("the game didn't come back to the main menu with its data loaded");
            }
            std::string cleared;
            {
                const std::scoped_lock lock(clearedText().lock);
                cleared = clearedText().text;
            }
            const auto clears = watches[0]->calls() - state.clearCalls;
            const auto releases = watches[2]->calls() - state.releaseCalls;
            ctx.note("calls", std::format("ClearData {}, CompileFiles {}, ReleaseFormDataStructures {}", clears, watches[1]->calls() - state.compileCalls, releases));
            ctx.note("forms", std::format("{} before; ClearData returned with (handler|clearingData|forms) {}; {} now", state.formsBefore, cleared, formCount()));
            if (clears != 1) {
                return Step::fail(std::format("the reset called ClearData {} times", clears));
            }
            const auto first = cleared.find('|');
            const auto second = cleared.find('|', first + 1);
            if (first == std::string::npos || second == std::string::npos || cleared.substr(0, first) != hex(handler)) {
                return Step::fail("ClearData ran on another object than TESDataHandler");
            }
            if (cleared.substr(first + 1, second - first - 1) != "false") {
                return Step::fail("ClearData returned with clearingData still set");
            }
            const auto left = static_cast<std::size_t>(std::stoull(cleared.substr(second + 1)));
            if (left * 2 > state.formsBefore) {
                return Step::fail(std::format("ClearData left {} of {} forms", left, state.formsBefore));
            }
            const auto files = compiledFiles();
            if (files.empty() || _stricmp(std::string(files[0]->GetFilename()).c_str(), "Fallout4.esm") != 0) {
                return Step::fail("the data didn't load again after ClearData: no Fallout4.esm at index 0");
            }
            return Step::pass(std::format("ClearData freed the forms ({} of {} left) and cleared clearingData; the data loaded again{}",
                left,
                state.formsBefore,
                releases ? "; ReleaseFormDataStructures ran when the last form went" : ""));
        }

        /**
         * The reset's step with its hang trail: each step is the trail's heartbeat, and the trail stops when the probe ends.
         */
        Step fullResetStep(Context& ctx)
        {
            hangTrail().heartbeat = nowMs();
            auto result = fullResetBody(ctx);
            if (result.outcome != Step::Outcome::Next) {
                hangTrail().stop = true;
                if (const auto trails = hangTrail().trails.load(); trails > 0) {
                    ctx.note("hang trail", std::format("{} stack dumps in the log (no step for 120 s or more)", trails));
                }
            }
            return result;
        }

        // ================================================================ load-save-convert: ConvertSaveGames, CalculateSaveGameNumbers (byName)

        re::WatchSpec buildSaveListSpec()
        {
            return startSpec("BGSSaveLoadManager::BuildSaveGameList", REL::RelocationID(1342984, 2228053), { "4889542410", "4055535657", "4055535657", "4889542410" });
        }

        struct ListText
        {
            std::mutex lock;
            std::string text;
        };

        ListText& listText()
        {
            static ListText kept;
            return kept;
        }

        // ConvertSaveGames' Xbox layout (VR 0xD37D50, AE 2228049): a 0xD000-byte header, then chunks of 0xA9000 (the first)
        // and 0xAA000 bytes, each followed by a gap of 0x4000 (the first) or 0x2000. Its copy loop subtracts each chunk read
        // and its gap from the size left and stops only at exactly 0: a file of any other size never ends it
        constexpr std::size_t XBOX_HEADER = 0xD000;

        /**
         * a_save laid out as the Xbox save ConvertSaveGames converts: the header, then the save in chunks with their gaps,
         * the last chunk padded with zeros to its full size, so every pass of the engine's loop reads a whole chunk and the
         * loop ends at the file's end. a_converted gets what the engine writes: the save and the padding.
         */
        std::string xboxLayout(const std::string& a_save, std::string& a_converted)
        {
            std::string file(XBOX_HEADER, '\xEE');
            a_converted.clear();
            std::size_t at = 0;
            bool first = true;
            do {
                const std::size_t chunk = first ? 0xA9000 : 0xAA000;
                const std::size_t gap = first ? 0x4000 : 0x2000;
                std::string piece = a_save.substr(at, chunk);
                piece.resize(chunk, '\0');
                file += piece;
                a_converted += piece;
                file.append(gap, '\xDD');
                at += chunk;
                first = false;
            } while (at < a_save.size());
            return file;
        }

        struct ConvertState
        {
            int phase = 0;
            std::string name;
            int settled = 0;
            std::string folderName;
            std::filesystem::path probeFolder;
            std::filesystem::path xboxFolder;
            bool madeXbox = false;
        };

        /**
         * The save of a_name's file in the saves folder GetSaveDirectoryPath (tested) gives.
         */
        std::filesystem::path saveFile(RE::BGSSaveLoadManager& a_manager, const std::string& a_name)
        {
            char folder[260]{};
            a_manager.GetSaveDirectoryPath(folder);
            auto file = std::filesystem::path(folder) / a_name;
            if (file.extension() != ".fos") {
                file += ".fos";
            }
            return file;
        }

        /**
         * The probe's own save, laid out as an Xbox save in <game>\XBoxSaves (refused when that folder holds anything);
         * sLocalSavePath pointed at My Games\<game>\REBenchProbeLoad\ (the engine prefixes the My Games folder), outside
         * the user's saves and MO2's saves mapping. ConvertSaveGames writes the save (and the last chunk's padding) there
         * and deletes the Xbox file; CalculateSaveGameNumbers builds the list there (BuildSaveGameList, tested, watched: the
         * one save, for the player's ID) and frees it again. Then the setting is put back, the folders and the save
         * deleted, the list rebuilt from the user's folder (read only).
         */
        Step saveConvertStep(Context& ctx)
        {
            constexpr int SETTLING_FRAMES = 60;
            auto& state = ctx.state<ConvertState>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            auto* setting = RE::GetINISetting("sLocalSavePath:General");
            if (!manager || !setting) {
                return Step::fail("no save manager or no sLocalSavePath:General");
            }
            if (state.phase == 0) {
                state.xboxFolder = std::filesystem::current_path() / "XBoxSaves";
                std::error_code error;
                if (std::filesystem::exists(state.xboxFolder, error) && !std::filesystem::is_empty(state.xboxFolder, error)) {
                    return Step::fail("refused: <game>\\XBoxSaves holds files that aren't the probe's (ConvertSaveGames would move them)");
                }
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                state.phase = 1;
                return Step::next();
            }
            if (state.phase == 1) {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
                if (state.settled < SETTLING_FRAMES) {
                    if (ctx.frame() < 1800) {
                        return Step::next();
                    }
                    // a save finished after the window is still the probe's own: delete it
                    ctx.destroySave(state.name, [&] {
                        manager->DeleteSaveFile(state.name.c_str());
                    });
                    return Step::fail("the save wasn't written");
                }
                state.phase = 2;
                return Step::next();
            }
            const auto deleteSave = [&] {
                ctx.destroySave(state.name, [&] {
                    manager->DeleteSaveFile(state.name.c_str());
                });
            };
            const auto source = saveFile(*manager, std::string(manager->mostRecentSaveGame ? manager->mostRecentSaveGame : state.name.c_str()));
            std::error_code error;
            if (!std::filesystem::exists(source, error)) {
                deleteSave();
                return Step::fail("the probe's save isn't in the saves folder: " + source.string());
            }
            const auto original = readBytes(source);
            if (original.empty()) {
                deleteSave();
                return Step::fail("the probe's save reads empty: " + source.string());
            }
            std::string converted;
            const auto layout = xboxLayout(original, converted);
            const auto copyName = std::format("REBenchConvert-{}.fos", ctx.frame());
            state.madeXbox = !std::filesystem::exists(state.xboxFolder, error);
            std::filesystem::create_directories(state.xboxFolder, error);
            const auto copy = state.xboxFolder / copyName;
            writeBytes(copy, layout);
            ctx.note("usvfs (MO2)", GetModuleHandleW(L"usvfs_x64.dll") ? "loaded: XBoxSaves is the overwrite folder's" : "not loaded");
            ctx.note("Xbox layout", std::format("the {}-byte save in {} bytes ({} converted)", original.size(), layout.size(), converted.size()));

            // sLocalSavePath -> REBenchProbeLoad\ under the My Games folder (a string of the probe's, live while swapped)
            auto* const savedPath = const_cast<char*>(setting->GetString().data());
            static std::string probePath;
            probePath = "REBenchProbeLoad\\";
            setting->SetString(probePath.data());
            char folder[260]{};
            manager->GetSaveDirectoryPath(folder);
            state.probeFolder = folder;
            if (!state.probeFolder.has_filename()) {
                state.probeFolder = state.probeFolder.parent_path();
            }
            const bool ownFolder = state.probeFolder.filename() == "REBenchProbeLoad";
            const auto restore = [&] {
                setting->SetString(savedPath);
                if (ownFolder) {
                    std::filesystem::remove_all(state.probeFolder, error);
                }
                std::filesystem::remove(copy, error);
                if (state.madeXbox) {
                    std::filesystem::remove(state.xboxFolder, error);
                }
                deleteSave();
                manager->BuildSaveGameList(manager->currentPlayerID);
            };
            if (!ownFolder) {
                restore();
                return Step::fail(std::format("the swapped sLocalSavePath didn't move the saves folder: {}", folder));
            }

            manager->ConvertSaveGames();
            const auto moved = state.probeFolder / copyName;
            const bool arrived = readBytes(moved) == converted;
            const bool left = !std::filesystem::exists(copy, error);
            ctx.note("ConvertSaveGames", std::format("{} bytes to {}: arrived as converted {}, gone from XBoxSaves {}", layout.size(), moved.string(), arrived, left));

            const auto spec = buildSaveListSpec();
            auto& watch = re::installWatch(spec);
            const auto playerID = manager->currentPlayerID;
            std::string built;
            std::size_t calls = 0;
            if (watch.written()) {
                watch.setAfter([](const re::WatchCall& a_call) {
                    const auto* owner = reinterpret_cast<const RE::BGSSaveLoadManager*>(a_call.args[0]);
                    std::string text = std::format("{}|{:x}|{}|", hex(owner), a_call.args[1], owner ? owner->saveGameList.size() : 0);
                    for (std::uint32_t i = 0; owner && i < owner->saveGameList.size(); ++i) {
                        const auto* entry = owner->saveGameList[i];
                        text += entry && entry->fileName ? entry->fileName : "null";
                        text += ";";
                    }
                    const std::scoped_lock lock(listText().lock);
                    listText().text = text;
                });
                const auto before = watch.calls();
                manager->CalculateSaveGameNumbers(playerID);
                calls = watch.calls() - before;
                watch.setAfter({});
                const std::scoped_lock lock(listText().lock);
                built = listText().text;
            }
            const bool freed = manager->saveGameList.empty() && !manager->isSaveListBuilt && manager->saveGameCount == 0;
            ctx.note("CalculateSaveGameNumbers",
                std::format("BuildSaveGameList {} calls: (manager|player|count|files) {}; after: list empty, unbuilt, count 0 {}", calls, built, freed));
            restore();
            if (!arrived || !left) {
                return Step::fail("ConvertSaveGames didn't convert the XBoxSaves file into the saves folder (header and gaps dropped) and delete it");
            }
            if (!watch.written()) {
                return Step::fail("no hook on BuildSaveGameList: " + watch.failure());
            }
            const auto expected = std::format("{}|{:x}|1|", hex(manager), playerID);
            if (calls != 1 || !built.starts_with(expected) || !lower(built).contains(lower(copyName.substr(0, copyName.size() - 4)))) {
                return Step::fail("CalculateSaveGameNumbers didn't build the list of the folder's one save for the player's ID");
            }
            if (!freed) {
                return Step::fail("CalculateSaveGameNumbers left the save list built");
            }
            return Step::pass(
                "the Xbox save became the save in the (probe's) saves folder, header and gaps dropped, and left XBoxSaves; the numbers' list held it "
                "alone and was freed again");
        }

        // ================================================================ load-save-instances: BGSObjectInstance::LoadGame(BGSLoadFormBuffer*) (byName)

        re::WatchSpec instanceLoadSpec()
        {
            return startSpec("BGSObjectInstance::LoadGame(BGSLoadFormBuffer*)", REL::RelocationID(1465849, 2197571), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" });
        }

        struct InstanceTally
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uint32_t> wrong{ 0 };
            std::atomic<std::uint32_t> weapon{ 0 };
            std::atomic<std::uint64_t> wanted{ 0 };
            std::mutex lock;
            std::string firstWrong;
        };

        InstanceTally& instanceTally()
        {
            static InstanceTally tally;
            return tally;
        }

        /**
         * After each load of an instance, on the loading thread: the buffer is a BGSLoadFormBuffer by RTTI and the
         * instance's object a form; counts the loads of the weapon the player held when the probe saved.
         */
        void onInstanceLoad(const re::WatchCall& a_call)
        {
            auto& tally = instanceTally();
            tally.calls.fetch_add(1);
            const auto* instance = reinterpret_cast<const RE::BGSObjectInstance*>(a_call.args[0]);
            const auto buffer = className(reinterpret_cast<const void*>(a_call.args[1]));
            const auto* object = instance ? instance->object : nullptr;
            std::string why;
            if (buffer != "BGSLoadFormBuffer") {
                why = "the buffer is a " + buffer;
            } else if (object && !object->GetFormID()) {
                why = "the object has no form ID";
            }
            if (!why.empty()) {
                if (tally.wrong.fetch_add(1) == 0) {
                    const std::scoped_lock lock(tally.lock);
                    tally.firstWrong = why;
                }
                return;
            }
            if (object && reinterpret_cast<std::uint64_t>(object) == tally.wanted.load()) {
                tally.weapon.fetch_add(1);
            }
        }

        constexpr RE::TESFormID COMBAT_KNIFE = 0x913CA;

        struct InstanceState
        {
            int phase = 0;
            bool isKnifeOurs = false;
            std::string name;
            int settled = 0;
            std::uint32_t since = 0;
        };

        /**
         * A save of the probe's own and its load: the load reads each actor's equipped items (EquippedItem::LoadGame) through
         * BGSObjectInstance::LoadGame(BGSLoadFormBuffer*), watched: on the engine's form buffers, and at least once the
         * weapon the player held. An unarmed player holds a combat knife for it, as an unarmed save has no instance to
         * read: a gun would run into the mods that count ammunition after a load. The save is deleted.
         */
        Step saveInstancesStep(Context& ctx)
        {
            constexpr int SETTLING_FRAMES = 60;
            const RE::BGSEquipIndex mainHand{ 0 };
            auto& state = ctx.state<InstanceState>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto spec = instanceLoadSpec();
            auto& watch = re::installWatch(spec);
            auto& tally = instanceTally();
            if (state.phase == 0) {
                if (!watch.written()) {
                    return Step::fail("no hook: " + watch.failure());
                }
                constexpr std::uint32_t MOST_EQUIP_FRAMES = 300;
                const auto weapon = player->GetCurrentWeapon(mainHand);
                if (!weapon.object && ctx.step() < MOST_EQUIP_FRAMES) {
                    if (ctx.step() == 0) {
                        auto* knife = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(COMBAT_KNIFE);
                        if (!knife) {
                            return Step::fail("no combat knife in the game's data");
                        }
                        state.isKnifeOurs = true;
                        player->AddObjectToContainer(knife, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                        RE::ActorEquipManager::GetSingleton()->EquipObject(player, RE::BGSObjectInstance(knife, nullptr), 0, 1, nullptr, false, false, false, true, false);
                    }
                    return Step::next();
                }
                tally.calls = 0;
                tally.wrong = 0;
                tally.weapon = 0;
                tally.wanted = reinterpret_cast<std::uint64_t>(weapon.object);
                ctx.note("weapon", weapon.object ? std::format("{:08X}", weapon.object->GetFormID()) : std::string("none held"));
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                state.phase = 1;
                return Step::next();
            }
            if (state.phase == 1) {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
                if (state.settled < SETTLING_FRAMES) {
                    if (ctx.frame() < 1800) {
                        return Step::next();
                    }
                    // a save finished after the window is still the probe's own: delete it
                    ctx.destroySave(state.name, [&] {
                        manager->DeleteSaveFile(state.name.c_str());
                    });
                    return Step::fail("the save wasn't written");
                }
                watch.setAfter(onInstanceLoad);
                state.since = ctx.frame();
                state.settled = 0;
                state.phase = 2;
                RE::Console::ExecuteCommand(std::format("load \"{}\"", state.name).c_str());
                return Step::next();
            }
            const bool inWorld = player && player->GetParentCell() && !RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
            state.settled = tally.calls.load() > 0 && inWorld ? state.settled + 1 : 0;
            if (state.settled < SETTLING_FRAMES) {
                if (ctx.frame() - state.since < 9000) {
                    return Step::next();
                }
                watch.setAfter({});
                ctx.destroySave(state.name, [&] {
                    manager->DeleteSaveFile(state.name.c_str());
                });
                return Step::fail("the load never finished, or read no object instance");
            }
            ctx.destroySave(state.name, [&] {
                manager->DeleteSaveFile(state.name.c_str());
            });
            watch.setAfter({});
            if (state.isKnifeOurs) {
                RE::Console::ExecuteCommand(std::format("player.removeitem {:X} 1", COMBAT_KNIFE).c_str());
            }
            ctx.note("loads", std::format("{} instances, {} wrong, {} of the player's weapon", tally.calls.load(), tally.wrong.load(), tally.weapon.load()));
            if (tally.wrong.load() > 0) {
                const std::scoped_lock lock(tally.lock);
                return Step::fail(tally.firstWrong);
            }
            if (tally.wanted.load() != 0 && tally.weapon.load() == 0) {
                return Step::fail("the load never read the instance of the weapon the player held");
            }
            return Step::pass("the load read equipped instances on its form buffers, the player's weapon among them");
        }

        // ================================================================ load-anim-graphs: LoadIdle, AddStateMachineTemplateToMap,
        //                                                                  ConvertAnimationAnnotations, FG Create (Kind::Load)

        std::vector<re::WatchSpec> animSpecs()
        {
            return { startSpec("`anonymous namespace'::LoadIdle",
                         REL::RelocationID(1500522, 2257464),
                         { "48895C2418", "405355574881EC60010000", "405355574881EC60010000", "48895C2418" }),
                startSpec("`anonymous namespace'::AddStateMachineTemplateToMap", REL::RelocationID(1160523, 2257984), { "48895C2408", "48895C2408", "48895C2408", "48895C2408" }),
                startSpec("BShkbUtils::ConvertAnimationAnnotations", REL::RelocationID(1225653, 2258077), { "4C8BDC4155", "4C8BDC4155", "4C8BDC4155", "4C8BDC4155" }),
                startSpec("BSFaceGenDB::FG::DBTraits::Create", REL::RelocationID(1191819, 2209179), { "4C8BDC49895B08", "48895C2408", "48895C2408", "4C8BDC49895B08" }) };
        }

        enum Anim : std::size_t
        {
            kLoadIdle,
            kStateMachines,
            kAnnotations,
            kFaceGen,
        };

        /**
         * What each watched call left, read on its thread as it returned: "ok <what>" or "bad <why>".
         */
        void keepAnim(const std::vector<re::Watch*>& a_watches)
        {
            keepText(*a_watches[kLoadIdle], [](const re::WatchCall& a_call) -> std::string {
                const auto* name = reinterpret_cast<const RE::BSFixedString*>(a_call.args[0]);
                const auto* handle = reinterpret_cast<void* const*>(a_call.args[1]);
                const bool loaded = (a_call.result & 0xFF) != 0;
                const std::string text = name && name->c_str() ? name->c_str() : "";
                if (text.empty()) {
                    return "bad no idle name";
                }
                if (loaded && (!handle || !*handle)) {
                    return "bad answered true with an empty handle for " + text;
                }
                return std::format("ok {} {}", text, loaded ? "loaded" : "not loaded");
            });
            keepText(*a_watches[kStateMachines], [](const re::WatchCall& a_call) -> std::string {
                const auto* map = reinterpret_cast<const RE::BSTHashMap<std::uint16_t, void*>*>(a_call.args[0]);
                if (!map) {
                    return "bad no map";
                }
                for (const auto& [id, machine] : *map) {
                    if (const auto name = className(machine); name.find("StateMachine") == std::string::npos) {
                        return std::format("bad state machine {} is a {}", id, name);
                    }
                }
                return std::format("ok {} state machines", map->size());
            });
            keepText(*a_watches[kAnnotations], [](const re::WatchCall& a_call) -> std::string {
                const auto binding = className(reinterpret_cast<const void*>(a_call.args[1]));
                const auto* clip = reinterpret_cast<const char*>(a_call.args[2]);
                if (binding.find("AnimationBinding") == std::string::npos) {
                    return "bad the binding is a " + binding;
                }
                return std::format("ok {} {}", binding, clip ? clip : "null");
            });
            keepText(*a_watches[kFaceGen], [](const re::WatchCall& a_call) -> std::string {
                const auto* name = reinterpret_cast<const char*>(a_call.args[1]);
                const auto* result = reinterpret_cast<void* const*>(a_call.args[3]);
                if (!name || !*name) {
                    return "bad no file name";
                }
                return std::format("ok {} {}", name, result && *result ? "made" : "none");
            });
        }

        struct AnimState
        {
            RE::ObjectRefHandle settler;
            std::uint32_t since = 0;
        };

        /**
         * The four, watched from plugin load; a settler of the probe's own makes a behavior graph, its clips and a face
         * load meanwhile. Each call kept was judged as it returned: an idle's name and a filled handle when it answered
         * true; every state machine the map got is one by RTTI; the annotations' binding by RTTI; a FaceGen file's name.
         * A function no load reached is noted "0 calls".
         */
        Step animStep(Context& ctx)
        {
            auto& state = ctx.state<AnimState>();
            const auto specs = animSpecs();
            const auto watches = installAll(ctx, specs, true);
            if (ctx.step() == 0) {
                state.settler = placeSettler(ctx);
                state.since = ctx.frame();
                return state.settler ? Step::next() : Step::fail("no settler placed");
            }
            if (ctx.frame() - state.since < 300) {
                return Step::next();
            }
            removeSettler(ctx, state.settler);
            std::size_t judged = 0;
            for (std::size_t i = 0; i < specs.size(); ++i) {
                const auto wrong = judgeSeen(ctx, specs[i], *watches[i], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto text = keptText(*watches[i], a_call);
                    if (text.starts_with("bad ")) {
                        return text.substr(4);
                    }
                    return std::nullopt;
                });
                if (wrong) {
                    return Step::fail(*wrong);
                }
                judged += watches[i]->calls() > 0 ? 1 : 0;
                if (const auto calls = watches[i]->recent(); !calls.empty()) {
                    ctx.note(std::format("{} last", specs[i].binding), keptText(*watches[i], calls.back()));
                }
            }
            if (judged == 0) {
                return Step::skip("no idle, graph, clip or FaceGen load reached the four since plugin load");
            }
            return Step::pass(std::format("{} of the 4 were reached by the engine's loads and judged", judged));
        }

        void animAtLoad()
        {
            std::vector<re::Watch*> watches;
            for (const auto& spec : animSpecs()) {
                auto& watch = re::installWatch(spec, true);
                if (!watch.written()) {
                    logger::warn("REBench load watch {}: {}", spec.binding, watch.failure());
                }
                watches.push_back(&watch);
            }
            keepAnim(watches);
        }
    }

    REBENCH_PROBE("R16a", "load-archives", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "BSResource::Archive2::Register, every call site watched from plugin load: each archive the data load registered is a .ba2 in Data, "
                           "at an object of a BSResource location class by RTTI",
            .atLoad =
                [] {
                    auto& watch = re::installWatch(registerSpec(), true);
                    if (watch.written()) {
                        keepRegister(watch);
                    } else {
                        logger::warn("REBench load watch {}: {}", registerSpec().binding, watch.failure());
                    }
                } },
        archivesStep);

    REBENCH_PROBE("R16a", "load-transient-types", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "TESFile::GetTypeForTransientFormID called after each engine call of the map's setter (OG 684368, watched from plugin load): it gives "
                           "the type just set, kNONE after a removal",
            .atLoad = transientAtLoad },
        transientStep);

    REBENCH_PROBE("R16a", "load-type-text", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "hkTypeManager::Type::AsText (member and static) into a hkOstream of the probe's own (the engine's constructor) write AsString's (tested) "
                           "names of int, real and a class pointer; AsString's call of the member AsText is watched on the probe's types" },
        typeTextStep);

    REBENCH_PROBE("R16a", "load-mem-layout", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "MemoryManager::SpecifyMemoryLayout on a zeroed manager of the probe's own: the game's heap count, classes (RTTI) and names, every "
                           "memory context on the heap of the game's index (its heaps are left: ~2.5 GB of address space)" },
        memLayoutStep);

    REBENCH_PROBE("R16a", "load-mem-problem", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "MemoryManager::ProcessMemoryProblem and ProcessMemoryProblemImpl, pass 0 on the game's manager: Impl (watched) gets the outer call's "
                           "arguments and answers its result, 1; TES::CleanUpUnusedTextures(false) (watched) runs once for each" },
        memProblemStep);

    REBENCH_PROBE("R16a", "load-file-container-kill", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESFileContainer::KillAll with the engine's list of shared file lists swapped for an empty one and put back: GetOrCreate's (tested) "
                           "lists of the probe's files are freed, the list emptied, GetOrCreate of the same file makes a new one" },
        fileContainerStep);

    REBENCH_PROBE("R16a", "load-form-buffer", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESFile::AddTESForm on a TESFile and file of the probe's own with the form buffer holding Caps' record: the disk gets Caps' MISC group "
                           "and the record, FreeFormBuffer (watched) frees the buffer; FreeFormBuffer alone nulls a second; the form buffer is put back" },
        formBufferStep);

    REBENCH_PROBE("R16a", "load-delete-file-list", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESFile::DeleteFileList on a list of the probe's own holding two zeroed TESFiles on the engine's heap: ~TESFile (watched) runs on each, "
                           "in list order, and the list is empty" },
        deleteFileListStep);

    REBENCH_PROBE("R16a", "load-stack-init-load", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BGSInventoryItem::Stack::InitLoadGame on a stack of the probe's own whose extra data names a placed reference of its own as original "
                           "(an ExtraReferenceHandles of its own; GetOriginalReferenceHandle, tested, gives it back): no buffer read, the stack shares the "
                           "reference's extra data list" },
        stackInitStep);

    REBENCH_PROBE("R16a", "load-nistream-sdm-startup", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "NiStream::SDMInit's one call at start-up (NiMain's init, call-site watch from plugin load) made the loader map (NiTStringMap) and the "
                           "post-process array (NiTPrimitiveArray) NiStream still holds",
            .atLoad = sdmStartupAtLoad },
        sdmStartupStep);

    REBENCH_PROBE("R16a", "load-nistream-sdm-cycle", Safety::Crashy,
        { .kind = Kind::Call,
            .needs = { "menu:MainMenu" },
            .frameBudget = 5,
            .description = "CRASHY, ALONE AT THE MAIN MENU: NiStream::SDMInit then SDMShutdown with NiStream's static data saved and put back: a new loader map "
                           "and post-process array (RTTI), both deleted by SDMShutdown (their vtables diverted to copies recording the deleting destructor)" },
        sdmCycleStep);

    REBENCH_PROBE("R16a", "load-mem-pools", Safety::Crashy,
        { .kind = Kind::Call,
            .needs = { "menu:MainMenu" },
            .frameBudget = 5,
            .description = "CRASHY, ALONE AT THE MAIN MENU: MemoryManager::SpecifyPools on a manager of the probe's own, the other threads suspended and the "
                           "engine's small-block allocator saved and put back: constructed in place as at start-up (class, 1 GB pool), a new reservation" },
        memPoolsStep);

    REBENCH_PROBE("R16a", "load-form-structures", Safety::Crashy,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "CRASHY: TESForm::ReleaseFormDataStructures with both form maps swapped for the probe's under their write locks and put back: both freed "
                           "and nulled (GetAllForms / GetAllFormsByEditorID, tested)" },
        formStructuresStep);

    REBENCH_PROBE("R16a", "load-kill-statics", Safety::Crashy,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .byName = true,
            .description = "CRASHY, LAST, RESTART AFTER: TESObjectCELL::KillStatics for real: the island listener leaves the exterior world "
                           "(RemoveFromWorld watched), the combined geometry database's KillSDM (watched), ExteriorCellSingleton (tested) and OG 108027 null" },
        killStaticsStep);

    REBENCH_PROBE("R16a", "load-full-reset-run", Safety::Crashy,
        { .kind = Kind::Hook,
            .needs = { "menu:MainMenu" },
            .frameBudget = 18100,
            .byName = true,
            .description = "CRASHY, LAST, RESTART AFTER: the full reset at the main menu, watches written when it runs (none at load): ClearData once on "
                           "TESDataHandler, back with clearingData off and half the forms at most; ReleaseFormDataStructures noted; the data loads again. Skips "
                           "while SPID-F4 is loaded (its reload handler calls null). After 120 s without a step it logs the threads' stacks (hang trail)" },
        fullResetStep);

    REBENCH_PROBE("R16a", "load-save-convert", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2400,
            .byName = true,
            .description = "SAVES: BGSSaveLoadManager::ConvertSaveGames and CalculateSaveGameNumbers with sLocalSavePath on My Games\\<game>\\REBenchProbeLoad: "
                           "the probe's save laid out as an Xbox save in <game>\\XBoxSaves arrives there as the save, header and gaps dropped; the numbers' list "
                           "(BuildSaveGameList watched) holds it alone, freed after" },
        saveConvertStep);

    REBENCH_PROBE("R16a", "load-save-instances", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "SAVES AND LOADS: a save of the probe's own and its load: BGSObjectInstance::LoadGame(BGSLoadFormBuffer*) (watched) reads equipped "
                           "instances on BGSLoadFormBuffers (RTTI), the player's weapon among them; the save deleted" },
        saveInstancesStep);

    REBENCH_PROBE("R16a", "load-anim-graphs", Safety::Mutating,
        { .kind = Kind::Load,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "LoadIdle, AddStateMachineTemplateToMap, BShkbUtils::ConvertAnimationAnnotations, BSFaceGenDB::FG::DBTraits::Create watched from "
                           "plugin load, a settler of the probe's own placed meanwhile: each call judged as it returned (names, filled handles, RTTI)",
            .atLoad = animAtLoad },
        animStep);
}
