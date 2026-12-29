#include "core/re/Watch.h"

#include <Windows.h>

#include <bit>
#include <format>
#include <map>
#include <utility>

#include "core/common/CallSiteHook.h"
#include "core/common/FunctionStartHook.h"
#include "core/re/WatchRoom.h"

namespace re_bench::re
{
    namespace
    {
        // the slots the generated hooks serve
        constexpr std::size_t SLOTS = WATCH_SLOTS;
        std::size_t nextSlot = 0;

        std::atomic<std::uint64_t> g_frames{ 0 };

        // how many WatchPause live on this thread
        thread_local std::uint32_t pauses = 0;

        std::array<Watch, SLOTS>& slots()
        {
            static std::array<Watch, SLOTS> watches;
            return watches;
        }

        // twelve arguments in every shape: a function with fewer never reads the extra ones, but one with more than the hook
        // passes on writes to its own argument slots, which are then the hook's locals (AddLight takes ten)
        using IntsFn = std::uint64_t (*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
            std::uint64_t, std::uint64_t, std::uint64_t);
        using FloatsFn = std::uint64_t (*)(std::uint64_t, float, float, float, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
            std::uint64_t, std::uint64_t);
        using FloatIntsFn = std::uint64_t (*)(std::uint64_t, float, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
            std::uint64_t, std::uint64_t, std::uint64_t);
        using IntFloatFn = std::uint64_t (*)(std::uint64_t, std::uint64_t, float, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
            std::uint64_t, std::uint64_t, std::uint64_t);
        using IntTwoFloatsFn = std::uint64_t (*)(std::uint64_t, std::uint64_t, float, float, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
            std::uint64_t, std::uint64_t, std::uint64_t);
        using ThreeIntsFloatFn = std::uint64_t (*)(std::uint64_t, std::uint64_t, std::uint64_t, float, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
            std::uint64_t, std::uint64_t, std::uint64_t);
        using FloatFirstFn = std::uint64_t (*)(float, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
            std::uint64_t, std::uint64_t, std::uint64_t);
        using FloatResultFn = float (*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t,
            std::uint64_t, std::uint64_t, std::uint64_t);

        /**
         * Slot I's hook for WatchShape::Ints: calls on with every argument as it came (up to twelve), then records the
         * call, its first eight arguments and its result.
         */
        template <std::size_t I>
        std::uint64_t hookInts(const std::uint64_t a, const std::uint64_t b, const std::uint64_t c, const std::uint64_t d, const std::uint64_t e, const std::uint64_t f,
            const std::uint64_t g, const std::uint64_t h, const std::uint64_t i, const std::uint64_t j, const std::uint64_t k, const std::uint64_t l)
        {
            auto& watch = slots()[I];
            watch.announce({ .args = { a, b, c, d, e, f, g, h } });
            const auto result = reinterpret_cast<IntsFn>(watch.original)(a, b, c, d, e, f, g, h, i, j, k, l);
            WatchCall call{ .args = { a, b, c, d, e, f, g, h }, .result = result, .thread = GetCurrentThreadId(), .frame = frameCount() };
            watch.record(call);
            return result;
        }

        /**
         * Slot I's hook for WatchShape::ThisFloats.
         */
        template <std::size_t I>
        std::uint64_t hookFloats(const std::uint64_t a, const float b, const float c, const float d, const std::uint64_t e, const std::uint64_t f, const std::uint64_t g,
            const std::uint64_t h, const std::uint64_t i, const std::uint64_t j, const std::uint64_t k, const std::uint64_t l)
        {
            auto& watch = slots()[I];
            watch.announce({ .args = { a, 0, 0, 0, e, f, g, h }, .floats = { b, c, d } });
            const auto result = reinterpret_cast<FloatsFn>(watch.original)(a, b, c, d, e, f, g, h, i, j, k, l);
            WatchCall call{ .args = { a, 0, 0, 0, e, f, g, h }, .floats = { b, c, d }, .result = result, .thread = GetCurrentThreadId(), .frame = frameCount() };
            watch.record(call);
            return result;
        }

        /**
         * Slot I's hook for WatchShape::ThisFloatInts.
         */
        template <std::size_t I>
        std::uint64_t hookFloatInts(const std::uint64_t a, const float b, const std::uint64_t c, const std::uint64_t d, const std::uint64_t e, const std::uint64_t f,
            const std::uint64_t g, const std::uint64_t h, const std::uint64_t i, const std::uint64_t j, const std::uint64_t k, const std::uint64_t l)
        {
            auto& watch = slots()[I];
            watch.announce({ .args = { a, 0, c, d, e, f, g, h }, .floats = { b, 0.0F, 0.0F } });
            const auto result = reinterpret_cast<FloatIntsFn>(watch.original)(a, b, c, d, e, f, g, h, i, j, k, l);
            WatchCall call{ .args = { a, 0, c, d, e, f, g, h }, .floats = { b, 0.0F, 0.0F }, .result = result, .thread = GetCurrentThreadId(), .frame = frameCount() };
            watch.record(call);
            return result;
        }

        /**
         * Slot I's hook for WatchShape::ThisIntFloat: the float (xmm2) is recorded in floats[0], not in args.
         */
        template <std::size_t I>
        std::uint64_t hookIntFloat(const std::uint64_t a, const std::uint64_t b, const float c, const std::uint64_t d, const std::uint64_t e, const std::uint64_t f,
            const std::uint64_t g, const std::uint64_t h, const std::uint64_t i, const std::uint64_t j, const std::uint64_t k, const std::uint64_t l)
        {
            auto& watch = slots()[I];
            watch.announce({ .args = { a, b, 0, d, e, f, g, h }, .floats = { c, 0.0F, 0.0F } });
            const auto result = reinterpret_cast<IntFloatFn>(watch.original)(a, b, c, d, e, f, g, h, i, j, k, l);
            WatchCall call{ .args = { a, b, 0, d, e, f, g, h }, .floats = { c, 0.0F, 0.0F }, .result = result, .thread = GetCurrentThreadId(), .frame = frameCount() };
            watch.record(call);
            return result;
        }

        /**
         * Slot I's hook for WatchShape::ThisIntTwoFloats: the floats (xmm2, xmm3) are recorded in floats[0] and [1].
         */
        template <std::size_t I>
        std::uint64_t hookIntTwoFloats(const std::uint64_t a, const std::uint64_t b, const float c, const float d, const std::uint64_t e, const std::uint64_t f,
            const std::uint64_t g, const std::uint64_t h, const std::uint64_t i, const std::uint64_t j, const std::uint64_t k, const std::uint64_t l)
        {
            auto& watch = slots()[I];
            watch.announce({ .args = { a, b, 0, 0, e, f, g, h }, .floats = { c, d, 0.0F } });
            const auto result = reinterpret_cast<IntTwoFloatsFn>(watch.original)(a, b, c, d, e, f, g, h, i, j, k, l);
            WatchCall call{ .args = { a, b, 0, 0, e, f, g, h }, .floats = { c, d, 0.0F }, .result = result, .thread = GetCurrentThreadId(), .frame = frameCount() };
            watch.record(call);
            return result;
        }

        /**
         * Slot I's hook for WatchShape::ThreeIntsFloat: the float (xmm3) is recorded in floats[0], not in args.
         */
        template <std::size_t I>
        std::uint64_t hookThreeIntsFloat(const std::uint64_t a, const std::uint64_t b, const std::uint64_t c, const float d, const std::uint64_t e, const std::uint64_t f,
            const std::uint64_t g, const std::uint64_t h, const std::uint64_t i, const std::uint64_t j, const std::uint64_t k, const std::uint64_t l)
        {
            auto& watch = slots()[I];
            watch.announce({ .args = { a, b, c, 0, e, f, g, h }, .floats = { d, 0.0F, 0.0F } });
            const auto result = reinterpret_cast<ThreeIntsFloatFn>(watch.original)(a, b, c, d, e, f, g, h, i, j, k, l);
            WatchCall call{ .args = { a, b, c, 0, e, f, g, h }, .floats = { d, 0.0F, 0.0F }, .result = result, .thread = GetCurrentThreadId(), .frame = frameCount() };
            watch.record(call);
            return result;
        }

        /**
         * Slot I's hook for WatchShape::FloatInts: the float (xmm0) is recorded in floats[0], not in args.
         */
        template <std::size_t I>
        std::uint64_t hookFloatFirst(const float a, const std::uint64_t b, const std::uint64_t c, const std::uint64_t d, const std::uint64_t e, const std::uint64_t f,
            const std::uint64_t g, const std::uint64_t h, const std::uint64_t i, const std::uint64_t j, const std::uint64_t k, const std::uint64_t l)
        {
            auto& watch = slots()[I];
            watch.announce({ .args = { 0, b, c, d, e, f, g, h }, .floats = { a, 0.0F, 0.0F } });
            const auto result = reinterpret_cast<FloatFirstFn>(watch.original)(a, b, c, d, e, f, g, h, i, j, k, l);
            WatchCall call{ .args = { 0, b, c, d, e, f, g, h }, .floats = { a, 0.0F, 0.0F }, .result = result, .thread = GetCurrentThreadId(), .frame = frameCount() };
            watch.record(call);
            return result;
        }

        /**
         * Slot I's hook for WatchShape::FloatResult: the original's float result goes back in xmm0, and into floats[0]
         * (its bits also in result).
         */
        template <std::size_t I>
        float hookFloatResult(const std::uint64_t a, const std::uint64_t b, const std::uint64_t c, const std::uint64_t d, const std::uint64_t e, const std::uint64_t f,
            const std::uint64_t g, const std::uint64_t h, const std::uint64_t i, const std::uint64_t j, const std::uint64_t k, const std::uint64_t l)
        {
            auto& watch = slots()[I];
            watch.announce({ .args = { a, b, c, d, e, f, g, h } });
            const auto result = reinterpret_cast<FloatResultFn>(watch.original)(a, b, c, d, e, f, g, h, i, j, k, l);
            WatchCall call{ .args = { a, b, c, d, e, f, g, h },
                .floats = { result, 0.0F, 0.0F },
                .result = std::bit_cast<std::uint32_t>(result),
                .thread = GetCurrentThreadId(),
                .frame = frameCount() };
            watch.record(call);
            return result;
        }

        template <std::size_t... I>
        constexpr std::array<IntsFn, SLOTS> intsTable(std::index_sequence<I...>)
        {
            return { &hookInts<I>... };
        }

        template <std::size_t... I>
        constexpr std::array<FloatsFn, SLOTS> floatsTable(std::index_sequence<I...>)
        {
            return { &hookFloats<I>... };
        }

        constexpr auto INTS = intsTable(std::make_index_sequence<SLOTS>{});
        constexpr auto FLOATS = floatsTable(std::make_index_sequence<SLOTS>{});

        template <std::size_t... I>
        constexpr std::array<FloatIntsFn, SLOTS> floatIntsTable(std::index_sequence<I...>)
        {
            return { &hookFloatInts<I>... };
        }

        constexpr auto FLOAT_INTS = floatIntsTable(std::make_index_sequence<SLOTS>{});

        template <std::size_t... I>
        constexpr std::array<IntFloatFn, SLOTS> intFloatTable(std::index_sequence<I...>)
        {
            return { &hookIntFloat<I>... };
        }

        constexpr auto INT_FLOAT = intFloatTable(std::make_index_sequence<SLOTS>{});

        template <std::size_t... I>
        constexpr std::array<IntTwoFloatsFn, SLOTS> intTwoFloatsTable(std::index_sequence<I...>)
        {
            return { &hookIntTwoFloats<I>... };
        }

        constexpr auto INT_TWO_FLOATS = intTwoFloatsTable(std::make_index_sequence<SLOTS>{});

        template <std::size_t... I>
        constexpr std::array<ThreeIntsFloatFn, SLOTS> threeIntsFloatTable(std::index_sequence<I...>)
        {
            return { &hookThreeIntsFloat<I>... };
        }

        constexpr auto THREE_INTS_FLOAT = threeIntsFloatTable(std::make_index_sequence<SLOTS>{});

        template <std::size_t... I>
        constexpr std::array<FloatResultFn, SLOTS> floatResultTable(std::index_sequence<I...>)
        {
            return { &hookFloatResult<I>... };
        }

        constexpr auto FLOAT_RESULT = floatResultTable(std::make_index_sequence<SLOTS>{});

        template <std::size_t... I>
        constexpr std::array<FloatFirstFn, SLOTS> floatFirstTable(std::index_sequence<I...>)
        {
            return { &hookFloatFirst<I>... };
        }

        constexpr auto FLOAT_FIRST = floatFirstTable(std::make_index_sequence<SLOTS>{});

        // each call site a watch was written on, and what the first of its hooks calls on to: a later one chains onto that
        std::map<std::uintptr_t, std::uintptr_t>& chained()
        {
            static std::map<std::uintptr_t, std::uintptr_t> all;
            return all;
        }

        std::vector<std::uint8_t> fromHex(const std::string_view hex)
        {
            std::vector<std::uint8_t> bytes;
            for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(i, 2)), nullptr, 16)));
            }
            return bytes;
        }
    }

    std::uint64_t frameCount()
    {
        return g_frames.load(std::memory_order_relaxed);
    }

    void countFrame()
    {
        g_frames.fetch_add(1, std::memory_order_relaxed);
    }

    std::size_t runtimeIndex()
    {
        return REL::Module::IsVR() ? 3 : REL::Module::IsAE() ? 2 : REL::Module::IsNG() ? 1 : 0;
    }

    std::vector<WatchCall> Watch::recent() const
    {
        const std::scoped_lock lock(_lock);
        const auto count = std::min<std::size_t>(_calls.load(std::memory_order_acquire), KEPT);
        std::vector<WatchCall> calls;
        for (std::size_t i = 0; i < count; ++i) {
            calls.push_back(_ring[(_next + KEPT - count + i) % KEPT]);
        }
        return calls;
    }

    /**
     * What the watches of this session have taken, for the log: a full run has to leave room.
     */
    std::string watchRoom()
    {
        const auto& trampoline = F4SE::GetTrampoline();
        return std::format("{} of {} watch slots and {} of {} KB of the trampoline used", nextSlot, SLOTS, trampoline.allocated_size() / 1024, trampoline.capacity() / 1024);
    }

    void Watch::setAfter(std::function<void(const WatchCall&)> after)
    {
        const std::scoped_lock lock(_lock);
        _after = std::move(after);
    }

    void Watch::setBefore(std::function<void(const WatchCall&)> before)
    {
        const std::scoped_lock lock(_lock);
        _before = std::move(before);
        _hasBefore.store(true, std::memory_order_release);
    }

    void Watch::clear()
    {
        const std::scoped_lock lock(_lock);
        _next = 0;
        _calls.store(0, std::memory_order_release);
    }

    WatchPause::WatchPause()
    {
        ++pauses;
    }

    WatchPause::~WatchPause()
    {
        --pauses;
    }

    /**
     * Runs the probe's before-check, where it has one, with a call that is about to be made: only its arguments are filled in.
     */
    void Watch::announce(const WatchCall& call)
    {
        auto& own = _group ? *_group : *this;
        if (pauses > 0 || !own._hasBefore.load(std::memory_order_acquire)) {
            return;
        }
        std::function<void(const WatchCall&)> before;
        {
            const std::scoped_lock lock(own._lock);
            before = own._before;
        }
        before(call);
    }

    /**
     * Keeps the call in the ring (the last KEPT), counts it, and runs the probe's after-check with it outside the lock.
     */
    void Watch::record(const WatchCall& call)
    {
        if (pauses > 0) {
            return;
        }
        if (_group) {
            _group->record(call);
            return;
        }
        std::function<void(const WatchCall&)> after;
        {
            const std::scoped_lock lock(_lock);
            _ring[_next] = call;
            _next = (_next + 1) % KEPT;
            _calls.fetch_add(1, std::memory_order_acq_rel);
            after = _after;
        }
        if (after) {
            after(call);
        }
    }

    /**
     * Writes the watch's hook once a session: on the function's start with the runtime's prologue, or on the call site
     * when one is given (it must still call spec.function). The slot is kept by binding and site, so every probe that
     * names the same spec shares one hook.
     */
    Watch& installWatch(const WatchSpec& spec, const bool atLoad)
    {
        static std::map<std::pair<std::string, std::uintptr_t>, std::size_t> byKey;
        static Watch refused;
        static std::map<std::string, Watch> groups;
        if (!spec.sites.empty()) {
            // one hook on each call, each recording into the group's watch
            auto& group = groups.try_emplace(std::string(spec.binding)).first->second;
            if (group._tried) {
                return group;
            }
            group._tried = true;
            std::size_t hooked = 0;
            for (const auto site : spec.sites) {
                const WatchSpec one{ .binding = spec.binding, .function = spec.function, .site = site, .shape = spec.shape };
                auto& sub = installWatch(one, atLoad);
                if (sub.written()) {
                    sub._group = &group;
                    ++hooked;
                }
            }
            group._written = hooked > 0;
            if (hooked < spec.sites.size()) {
                group._failure = std::format("{} of {} call sites hooked (another hook, or no free slot)", hooked, spec.sites.size());
            }
            return group;
        }
        const auto key = std::make_pair(std::string(spec.binding), spec.site);
        auto found = byKey.find(key);
        if (found == byKey.end()) {
            if (nextSlot == SLOTS) {
                refused._tried = true;
                refused._failure = "no free watch slot";
                return refused;
            }
            found = byKey.emplace(key, nextSlot++).first;
        }
        const auto index = found->second;
        auto& watch = slots()[index];
        if (watch._tried) {
            return watch;
        }
        watch._tried = true;
        std::uintptr_t hook = 0;
        switch (spec.shape) {
        case WatchShape::Ints:
            hook = reinterpret_cast<std::uintptr_t>(INTS[index]);
            break;
        case WatchShape::ThisFloats:
            hook = reinterpret_cast<std::uintptr_t>(FLOATS[index]);
            break;
        case WatchShape::ThisFloatInts:
            hook = reinterpret_cast<std::uintptr_t>(FLOAT_INTS[index]);
            break;
        case WatchShape::ThisIntFloat:
            hook = reinterpret_cast<std::uintptr_t>(INT_FLOAT[index]);
            break;
        case WatchShape::ThisIntTwoFloats:
            hook = reinterpret_cast<std::uintptr_t>(INT_TWO_FLOATS[index]);
            break;
        case WatchShape::ThreeIntsFloat:
            hook = reinterpret_cast<std::uintptr_t>(THREE_INTS_FLOAT[index]);
            break;
        case WatchShape::FloatResult:
            hook = reinterpret_cast<std::uintptr_t>(FLOAT_RESULT[index]);
            break;
        case WatchShape::FloatInts:
            hook = reinterpret_cast<std::uintptr_t>(FLOAT_FIRST[index]);
            break;
        }
        if (spec.site) {
            watch.original = common::writeCallHook(spec.site, spec.function, hook, spec.binding);
            watch._written = watch.original != 0;
            if (watch._written) {
                chained().try_emplace(spec.site, watch.original);
            }
            if (!watch._written) {
                watch._failure = "the call site doesn't call the function (another hook, or another runtime's code)";
            }
            return watch;
        }
        const auto prologue = spec.prologues[runtimeIndex()];
        if (prologue.empty() || !spec.function) {
            watch._failure = "not on this runtime";
            return watch;
        }
        const auto bytes = fromHex(prologue);
        const auto written =
            common::writeFunctionStartHook(spec.function, bytes, hook, watch.original, spec.binding, atLoad ? common::HookMoment::AtLoad : common::HookMoment::WhileRunning);
        watch._written = written.written();
        watch._failure = written.failure();
        return watch;
    }

    /**
     * What the bench's watch of the call at site calls on to: the callee, or another mod's hook that was there when the
     * watch went in. 0 when the bench has no watch on that call. Watches are written on the game thread and never removed.
     */
    std::uintptr_t chainedTarget(const std::uintptr_t site)
    {
        const auto found = chained().find(site);
        return found != chained().end() ? found->second : 0;
    }
}
