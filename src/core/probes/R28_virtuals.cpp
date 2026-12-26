// Round 28: Havok's virtual functions called through their declarations on objects the engine made, and two of them watched
// while the engine calls them: a thread pool's ProcessTaskQueue and an animation's SamplePartialTracks.

#include "R28_common.h"

#include <mutex>

#include "core/re/Watch.h"

namespace re_bench::probe::r28
{
    namespace
    {
        constexpr std::uint32_t MOST_FRAMES = 600;
        constexpr std::uint32_t ENOUGH_SAMPLES = 20;

        /**
         * What the watches' checks saw, on whatever thread the engine called from.
         */
        struct Seen
        {
            std::mutex lock;
            std::uint32_t samples = 0;
            std::uint32_t moving = 0;
            std::uint32_t single = 0;
            std::uint32_t tasks = 0;
            std::string animation;
            std::string pool;
            std::string wrong;
        };

        Seen g_seen;

        void failOnce(std::string a_what)
        {
            const std::scoped_lock lock{ g_seen.lock };
            if (g_seen.wrong.empty()) {
                g_seen.wrong = std::move(a_what);
            }
        }

        bool isSame(const RE::hkQsTransformf& a_left, const RE::hkQsTransformf& a_right)
        {
            // a track is ten floats of use: the fourth of the translation and of the scale are filler
            constexpr std::array<std::size_t, 10> USED{ 0, 1, 2, 4, 5, 6, 7, 8, 9, 10 };
            std::array<float, sizeof(RE::hkQsTransformf) / sizeof(float)> left{};
            std::array<float, sizeof(RE::hkQsTransformf) / sizeof(float)> right{};
            std::memcpy(left.data(), &a_left, sizeof(left));
            std::memcpy(right.data(), &a_right, sizeof(right));
            return std::ranges::all_of(USED, [&](const std::size_t a_index) {
                return isNear(left[a_index], right[a_index], 0.01F);
            });
        }

        /**
         * After the engine sampled an animation: its own output against the animation's other sampling functions at the same
         * time, and what the animation says of itself against its members.
         */
        void onSampled(const re::WatchCall& a_call)
        {
            // SampleTracks may come back through the function watched
            static thread_local bool inside = false;
            if (inside) {
                return;
            }
            {
                const std::scoped_lock lock{ g_seen.lock };
                if (g_seen.samples >= ENOUGH_SAMPLES || !g_seen.wrong.empty()) {
                    return;
                }
                ++g_seen.samples;
            }
            inside = true;
            const auto& animation = *reinterpret_cast<const RE::hkaSplineCompressedAnimation*>(a_call.args[0]);
            const float time = a_call.floats[0];
            const auto mostTransforms = static_cast<std::uint32_t>(a_call.args[2]);
            const auto* transforms = reinterpret_cast<const RE::hkQsTransformf*>(a_call.args[3]);
            const auto mostFloats = static_cast<std::uint32_t>(a_call.args[4]);
            const auto count = static_cast<std::uint32_t>(animation.numberOfTransformTracks);
            const auto floats = static_cast<std::uint32_t>(animation.numberOfFloatTracks);
            if (!(time >= -0.01F && time <= animation.duration + 0.01F) || mostTransforms > 0x1000 || mostFloats > 0x1000 || (mostTransforms && !transforms) || count > 0x1000 ||
                floats > 0x1000) {
                failOnce(std::format("SamplePartialTracks came with time {} of {}, {} transforms at {:X}, {} floats",
                    time,
                    animation.duration,
                    mostTransforms,
                    a_call.args[3],
                    mostFloats));
                inside = false;
                return;
            }
            std::vector<RE::hkQsTransformf> all(count + 4);
            std::vector<float> values(floats + 4);
            animation.SampleTracks(time, all.data(), values.data());
            const auto shared = (std::min)(mostTransforms, count);
            for (std::uint32_t i = 0; i < shared; ++i) {
                if (!isSame(all[i], transforms[i])) {
                    failOnce(std::format("SampleTracks gives another transform for track {} of {}", i, count));
                    break;
                }
            }
            // only an animation compressed for it has the offsets this one reads, unchecked; the game's mostly don't
            const bool single = !animation.transformOffsets.empty();
            if (shared > 0 && single) {
                const std::array<std::int16_t, 1> last{ static_cast<std::int16_t>(shared - 1) };
                std::vector<RE::hkQsTransformf> one(4);
                animation.SampleIndividualTransformTracks(time, last.data(), 1, one.data());
                if (!isSame(one[0], transforms[last[0]])) {
                    failOnce(std::format("SampleIndividualTransformTracks gives another transform for track {}", last[0]));
                }
            }
            const auto frames = animation.GetNumOriginalFrames();
            const auto bytes = animation.GetSizeInBytes();
            if (frames < 1 || frames > 100000 || bytes < static_cast<std::int32_t>(sizeof(RE::hkaAnimation)) || animation.RequiresSkeleton()) {
                failOnce(std::format("the animation says {} frames, {} bytes, needs a skeleton {}", frames, bytes, animation.RequiresSkeleton()));
            }
            if (const auto* motion = animation.extractedMotion.get()) {
                RE::hkQsTransformf own{};
                RE::hkQsTransformf through{};
                motion->GetReferenceFrame(time, own);
                animation.GetExtractedMotionReferenceFrame(time, through);
                if (!isSame(own, through) || !isNear(motion->GetDuration(), animation.duration, 0.05F)) {
                    failOnce(std::format("the extracted motion lasts {} s and the animation {} s, or they give another frame", motion->GetDuration(), animation.duration));
                }
                const std::scoped_lock lock{ g_seen.lock };
                ++g_seen.moving;
            }
            {
                const std::scoped_lock lock{ g_seen.lock };
                g_seen.single += single ? 1 : 0;
                g_seen.animation = std::format("{:.2f} s, {} tracks, {} frames, {} bytes", animation.duration, count, frames, bytes);
            }
            inside = false;
        }

        /**
         * After the engine gave its thread pool a queue of tasks.
         */
        void onTasks(const re::WatchCall& a_call)
        {
            {
                const std::scoped_lock lock{ g_seen.lock };
                if (++g_seen.tasks > ENOUGH_SAMPLES) {
                    return;
                }
            }
            const auto* pool = reinterpret_cast<const RE::hkThreadPool*>(a_call.args[0]);
            const auto mode = static_cast<std::int32_t>(a_call.args[2]);
            const auto threads = pool->GetNumThreads();
            const auto queue = className(reinterpret_cast<const void*>(a_call.args[1]));
            if (queue.find("hkTaskQueue") == std::string::npos || mode < 0 || mode > 1 || threads < 1 || threads > 64) {
                failOnce(std::format("ProcessTaskQueue came with a {}, waiting mode {}, for {} threads", queue, mode, threads));
            }
            const std::scoped_lock lock{ g_seen.lock };
            g_seen.pool = std::format("{} threads, waiting mode {}", threads, mode);
        }

        /**
         * Two blocks taken from an allocator of the game's and given back, and its own count of what is in use.
         */
        std::string checkAllocator(Context& ctx, const std::string_view a_what, RE::hkBlockStreamAllocator& a_allocator)
        {
            std::array<RE::hkBlockStreamAllocator::Block*, 2> blocks{};
            a_allocator.BlockAllocBatch(blocks.data(), static_cast<std::int32_t>(blocks.size()));
            const auto used = a_allocator.GetBytesUsed();
            const auto most = a_allocator.GetMaxBytesUsed();
            const auto capacity = a_allocator.GetCapacity();
            RE::hkMemoryAllocator::MemoryStatistics statistics;
            a_allocator.GetMemoryStatistics(statistics);
            const bool taken = blocks[0] && blocks[1] && blocks[0] != blocks[1];
            if (taken) {
                a_allocator.BlockFreeBatch(blocks.data(), static_cast<std::int32_t>(blocks.size()));
            }
            ctx.note(std::string(a_what),
                std::format("{} of {} bytes in use, {} at most; statistics {} / {} / {}", used, capacity, most, statistics.inUse, statistics.allocated, statistics.peakInUse));
            constexpr std::int32_t TWO_BLOCKS = 0x2000;
            if (!taken || used < TWO_BLOCKS || most < used || capacity < used) {
                return std::format("{}: two blocks {}, {} bytes in use, {} at most, of {}", a_what, taken ? "taken" : "not given", used, most, capacity);
            }
            if (statistics.inUse < TWO_BLOCKS || statistics.allocated < statistics.inUse || statistics.peakInUse < statistics.inUse) {
                return std::format("{}: its statistics say {} in use of {}, {} at most", a_what, statistics.inUse, statistics.allocated, statistics.peakInUse);
            }
            return {};
        }

        /**
         * The names of Havok's class registry, asked for in two ways.
         */
        std::string checkNames(Context& ctx)
        {
            const auto* names = RE::hkDefaultClassNameRegistry::GetSingleton();
            if (!names) {
                return "no class name registry";
            }
            RE::hkArray<const RE::hkClass*> classes;
            names->GetClasses(classes);
            ctx.note("registry", std::format("{} classes, named {}", classes.size(), names->GetName() ? names->GetName() : "nothing"));
            const auto count = static_cast<std::int32_t>(classes.size());
            if (count < 100 || count != static_cast<std::int32_t>(names->classes.size())) {
                return std::format("GetClasses gives {} of {} classes", count, names->classes.size());
            }
            for (const auto* found : classes) {
                if (!found || !names->GetClassByName(found->name)) {
                    return "GetClasses gives a class GetClassByName doesn't know";
                }
            }
            return {};
        }

        /**
         * The watch of the thread pool's ProcessTaskQueue. The bytes before the function are another one's end, so its hook
         * can only be written while the plugins load.
         */
        re::Watch& tasksWatch(const bool a_atLoad)
        {
            static auto& watch = re::installWatch({ .binding = "bhkThreadPool::ProcessTaskQueue",
                                                      .function = reinterpret_cast<const std::uintptr_t*>(RE::VTABLE::bhkThreadPool[0].address())[5],
                                                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                a_atLoad);
            return watch;
        }

        void watchTasksAtLoad()
        {
            tasksWatch(true);
        }

        Step virtuals(Context& ctx)
        {
            // each begins with a save of rbx into the caller's stack
            static auto& sample = re::installWatch({ .binding = "hkaSplineCompressedAnimation::SamplePartialTracks",
                .function = reinterpret_cast<const std::uintptr_t*>(RE::VTABLE::hkaSplineCompressedAnimation[0].address())[5],
                .prologues = { "48895C2420", "48895C2420", "48895C2420", "48895C2420" },
                .shape = re::WatchShape::ThisFloatInts });
            auto& process = tasksWatch(false);
            if (!sample.written() || !process.written()) {
                return Step::fail(std::format("no watch: {} {}", sample.failure(), process.failure()));
            }
            if (ctx.step() == 0) {
                {
                    const std::scoped_lock lock{ g_seen.lock };
                    g_seen.samples = g_seen.moving = g_seen.single = g_seen.tasks = 0;
                    g_seen.wrong.clear();
                }
                sample.setAfter(&onSampled);
                process.setAfter(&onTasks);
                if (!hasHavokHeap() || !OwnWorld::persistentAllocator() || !OwnWorld::stepAllocator()) {
                    return Step::skip("no Havok heap on this thread");
                }
                for (auto& failed : { checkAllocator(ctx, "persistent blocks", *OwnWorld::persistentAllocator()),
                         checkAllocator(ctx, "step blocks", *OwnWorld::stepAllocator()),
                         checkNames(ctx) }) {
                    if (!failed.empty()) {
                        return Step::fail(failed);
                    }
                }
                return Step::next();
            }
            const std::scoped_lock lock{ g_seen.lock };
            if (g_seen.wrong.empty() && g_seen.samples < ENOUGH_SAMPLES && ctx.step() < MOST_FRAMES) {
                return Step::next();
            }
            ctx.note("sampled",
                std::format("{} times, {} with extracted motion, {} with single tracks' offsets; the last: {}", g_seen.samples, g_seen.moving, g_seen.single, g_seen.animation));
            // a quiet scene gives out none, and its absence proves nothing
            ctx.note("tasks", std::format("{} times, {} since the game started; {}", g_seen.tasks, process.calls(), g_seen.pool));
            if (!g_seen.wrong.empty()) {
                return Step::fail(g_seen.wrong);
            }
            if (g_seen.samples == 0) {
                return Step::skip("the engine sampled no animation");
            }
            return Step::pass("the sampling functions agree with what the engine got");
        }
    }

    REBENCH_PROBE("R28", "havok-virtuals", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = MOST_FRAMES + 60,
            .description = "The physics' block allocators, the class names, the animations the engine samples and its thread pool, each by its declared virtual functions",
            .atLoad = watchTasksAtLoad,
        },
        virtuals);
}
