#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

// Game side: a hook a probe writes on a bound function, or on one call of it, that records each call the engine makes
// on its own (the thread, the register arguments, the result) and calls on. Written while the game runs, or at plugin
// load for a probe of kind Load, and never removed: a second run of the probe reads the same records.
namespace re_bench::re
{
    /**
     * How the hook takes the arguments and hands them on: up to twelve (the four registers, then eight stack slots, read
     * and passed on whether the function has them or not); the first eight are recorded. Ints: integers or pointers.
     * ThisFloats: `this`, then three floats (xmm1-xmm3), then the stack, for a function such as SetClearColor whose floats a hook
     * declared with integers would drop. ThisFloatInts: `this`, one float (xmm1), then integers (r8, r9, the stack), for
     * a function such as UpdateVRUI(this, float, bool), whose third argument ThisFloats would not pass on.
     * ThisIntFloat: a pointer, an integer (rdx), one float (xmm2), then integers (r9, the stack), for a function such as
     * Workshop::UpdateItemHoldDistance(ContextData&, bool, float). ThisIntTwoFloats: two integers (rcx, rdx), two floats
     * (xmm2, xmm3), then the stack, for ProcessLists::UpdateClothLOD(Actor&, float, float, uint32_t&, float&).
     * ThreeIntsFloat: three integers or pointers, one float (xmm3), then the stack, for a function such as
     * TESWaterSystem::AddWaterRecurse(this, object, form, float, ...).
     * FloatInts: one float (xmm0), then integers (rdx, r8, r9, the stack), for a free function such as
     * EyeTrackingService::UpdateEyeTracking(float).
     * FloatResult: Ints' arguments, for a function that returns a float: the result (xmm0) is recorded in
     * floats[0] and handed back. Ints on a float-returning function hands its callers whatever xmm0 the hook left.
     */
    enum class WatchShape : std::uint8_t
    {
        Ints,
        ThisFloats,
        ThisFloatInts,
        ThisIntFloat,
        ThisIntTwoFloats,
        ThreeIntsFloat,
        FloatResult,
        FloatInts,
    };

    /**
     * Where the hook goes on each runtime, in the order og, ng, ae, vr. A start hook gives the function's address and
     * the first whole instructions it expects there (hex, at least five bytes, no rip-relative operand); a call-site
     * hook gives the call's address and the function it calls. An empty prologue or a zero site leaves that runtime out.
     */
    struct WatchSpec
    {
        std::string_view binding;
        // the function CL binds; with a site, the callee the call must reach
        std::uintptr_t function = 0;
        std::array<std::string_view, 4> prologues{};
        // a call of the function (E8 rel32) to hook instead of its start
        std::uintptr_t site = 0;
        WatchShape shape = WatchShape::Ints;
        // every call of the function (absolute addresses): one hook each, all recording into one watch
        std::vector<std::uintptr_t> sites{};
    };

    /**
     * One call a watch saw.
     */
    struct WatchCall
    {
        std::array<std::uint64_t, 8> args{};
        std::array<float, 3> floats{};
        std::uint64_t result = 0;
        std::uint32_t thread = 0;
        // the game frames the bench had counted when the call came (ProbeTool's counter)
        std::uint64_t frame = 0;
    };

    /**
     * A hook slot: its records, the last calls (at most KEPT), and an optional check the hook runs after the original
     * returns, on the calling thread, while the call's arguments still point at live data. Where the original gives an argument away
     * (to a queue another thread empties) the check has to run before it: setBefore, for WatchShape::Ints only.
     */
    class Watch
    {
    public:
        static constexpr std::size_t KEPT = 32;

        [[nodiscard]] bool written() const
        {
            return _written;
        }

        [[nodiscard]] const std::string& failure() const
        {
            return _failure;
        }

        [[nodiscard]] std::uint32_t calls() const
        {
            return _calls.load(std::memory_order_acquire);
        }

        // the last calls kept, oldest first
        [[nodiscard]] std::vector<WatchCall> recent() const;
        void setAfter(std::function<void(const WatchCall&)> after);
        void setBefore(std::function<void(const WatchCall&)> before);
        void clear();

        // the hooks' side, public for the generated hook functions
        void announce(const WatchCall& call);
        void record(const WatchCall& call);
        std::uintptr_t original = 0;

    private:
        friend Watch& installWatch(const WatchSpec& spec, bool atLoad);

        bool _tried = false;
        bool _written = false;
        // a site's watch of a group (WatchSpec::sites) records into the group's
        Watch* _group = nullptr;
        std::string _failure;
        std::atomic<std::uint32_t> _calls{ 0 };
        mutable std::mutex _lock;
        // a ring of the last KEPT calls: a load-time watch may see millions (TESFile::ReadFormHeader)
        std::array<WatchCall, KEPT> _ring{};
        std::size_t _next = 0;
        std::function<void(const WatchCall&)> _after;
        std::function<void(const WatchCall&)> _before;
        std::atomic<bool> _hasBefore{ false };
    };

    /**
     * While one lives, no watch records or judges a call made on its thread: for calls on objects of a probe's own, which another probe's
     * checks would take for the game's.
     */
    class WatchPause
    {
    public:
        WatchPause();
        WatchPause(const WatchPause&) = delete;
        WatchPause& operator=(const WatchPause&) = delete;
        ~WatchPause();
    };

    /**
     * The watch of spec.binding (and spec.site, where given): written on the first call, returned as it is after. Game
     * thread, or plugin load with atLoad. A spec that can't be written keeps its failure().
     */
    Watch& installWatch(const WatchSpec& spec, bool atLoad = false);
    std::string watchRoom();
    std::uintptr_t chainedTarget(std::uintptr_t site);

    /**
     * The runtime's index in WatchSpec::prologues: 0 og, 1 ng, 2 ae, 3 vr.
     */
    std::size_t runtimeIndex();

    /**
     * The game frames ProbeTool has counted; WatchCall::frame is this at the call.
     */
    std::uint64_t frameCount();
    void countFrame();
}
