// Round 32 (R32), third batch, the engine's systems: the IO manager and its tasks, the platform's system utility and the members whose
// place differs from version to version.

#include <atomic>
#include <chrono>
#include <thread>

#include <Windows.h>

#include "RE/Bethesda/BSSystemUtility.h"
#include "RE/Bethesda/IOTask.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32c_systems
{
    namespace
    {
        using namespace r32_common;

        constexpr std::size_t SLOTS = 10;
        constexpr std::uint32_t DLCS = 7;

        /**
         * A task with the engine's own virtual functions, but for the few that would let the engine delete it, and Run and
         * Cancel, which say that they were called. It is static, so the engine may keep a pointer to it.
         */
        struct OwnTask
        {
            // laid out as RE::IOTask
            void* const* table = nullptr;
            std::uint8_t task[0x38]{};

            void* slots[SLOTS]{};
            std::atomic<int> runs = 0;
            std::atomic<int> done = 0;
            std::atomic<int> cancels = 0;
            std::atomic<std::uint32_t> thread = 0;
            std::atomic<void*> owner = nullptr;
            int waitMs = 0;

            RE::IOTask& get()
            {
                return *reinterpret_cast<RE::IOTask*>(this);
            }

            [[nodiscard]] RE::BS_TASK_STATE state()
            {
                return static_cast<RE::BS_TASK_STATE>(std::atomic_ref(get().state).load());
            }

            static void* destroy(OwnTask* a_task, std::uint32_t)
            {
                return a_task;
            }

            static void run(OwnTask* a_task)
            {
                ++a_task->runs;
                a_task->thread = ::GetCurrentThreadId();
                std::this_thread::sleep_for(std::chrono::milliseconds(a_task->waitMs));
                ++a_task->done;
            }

            static void finish(OwnTask*)
            {}

            static void cancel(OwnTask* a_task, RE::BS_TASK_STATE, void* a_owner)
            {
                a_task->owner = a_owner;
                ++a_task->cancels;
            }

            /**
             * Puts the task back to one that was just made, of a priority.
             */
            void make(const RE::IO_TASK_PRIORITY a_priority)
            {
                const REL::Relocation<void* const*> engines{ RE::IOTask::VTABLE[0] };
                std::copy_n(engines.get(), SLOTS, slots);
                slots[0x0] = reinterpret_cast<void*>(&destroy);
                slots[0x2] = reinterpret_cast<void*>(&run);
                slots[0x3] = reinterpret_cast<void*>(&finish);
                slots[0x4] = reinterpret_cast<void*>(&cancel);
                std::ranges::fill(task, std::uint8_t{ 0 });
                table = slots;
                runs = done = cancels = 0;
                thread = 0;
                owner = nullptr;
                get().refCount = 1000;
                get().key = static_cast<std::uint64_t>(a_priority) << 56;
            }
        };

        static_assert(offsetof(OwnTask, slots) == sizeof(RE::IOTask));

        /**
         * A task runs on the manager's thread and is waited for; two others are canceled, of which one runs.
         */
        Step tasks(Context& ctx)
        {
            constexpr std::uint32_t GIVEN_UP = 280;
            static OwnTask task;
            static OwnTask pending;
            auto* manager = RE::IOManager::GetSingleton();
            if (!manager) {
                return Step::fail("there is no IO manager");
            }
            if (ctx.step() == 0) {
                pending.make(RE::IO_TASK_PRIORITY::kMid);
                manager->CancelTask(&pending.get(), &ctx);
                if (pending.state() != RE::BS_TASK_STATE::kCanceled || pending.cancels != 1 || pending.owner != &ctx) {
                    return Step::fail(std::format("CancelTask left state {} after {} calls of Cancel", std::to_underlying(pending.state()), pending.cancels.load()));
                }
                pending.make(RE::IO_TASK_PRIORITY::kMid);
                const bool first = manager->TryCancelTask(&pending.get(), &ctx);
                const bool second = manager->TryCancelTask(&pending.get(), &ctx);
                // the second call finds it canceled: true again, with no second Cancel
                if (!first || !second || pending.cancels != 1 || pending.owner != &ctx) {
                    return Step::fail(std::format("TryCancelTask said {}, then {}, after {} calls of Cancel", first, second, pending.cancels.load()));
                }
                task.make(RE::IO_TASK_PRIORITY::kCritical);
                task.waitMs = 100;
                manager->AddTask(&task.get());
                return Step::next();
            }
            if (task.state() == RE::BS_TASK_STATE::kRunning && task.done == 0) {
                const bool refused = !manager->TryCancelTask(&task.get(), &ctx);
                manager->WaitForTask(&task.get());
                ctx.note("waited", std::format("TryCancelTask {} while it ran; {} runs done after WaitForTask", refused ? "refused" : "agreed", task.done.load()));
                if (task.done != 1) {
                    return Step::fail("WaitForTask came back before the task was done");
                }
            }
            if (task.runs == 0 || task.done == 0) {
                return ctx.step() < GIVEN_UP ? Step::next() : Step::fail("the manager never ran the task");
            }
            ctx.note("task",
                std::format("ran {} times on thread {}, the game's is {}, state {}",
                    task.runs.load(),
                    task.thread.load(),
                    ::GetCurrentThreadId(),
                    std::to_underlying(task.state())));
            if (task.runs != 1 || task.thread == ::GetCurrentThreadId() || task.thread != manager->GetThreadID()) {
                return Step::fail("the task didn't run once on the manager's thread");
            }
            return ctx.notes().size() > 1 ? Step::pass("run, waited for and canceled") : Step::fail("the task was never seen running, so WaitForTask wasn't judged");
        }

        /**
         * What the IO manager says of its thread, queue and priority.
         */
        Step ioManager(Context& ctx)
        {
            Tally tally;
            auto* manager = RE::IOManager::GetSingleton();
            tally.isA(manager->GetThread(), { "IOManagerThread" }, "IOManager::GetThread", false);
            const auto priority = static_cast<std::uint32_t>(manager->GetLoadingPriority());
            tally.that(priority <= 7, "IOManager::GetLoadingPriority", [&] {
                return std::to_string(priority);
            });
            std::uint32_t queued = 0;
            const auto* counts = manager->GetBucketCounts();
            for (std::uint32_t i = 0; counts && i < RE::IOManager::kBucketCount; ++i) {
                queued += counts[i];
            }
            tally.that(counts && queued < 100000 && manager->GetQueuedCount() < 100000, "IOManager::GetBucketCounts", [&] {
                return std::format("{} in the buckets, {} queued", queued, manager->GetQueuedCount());
            });
            tally.that(manager->GetPostProcessCount() < 100000, "IOManager::GetPostProcessCount", [&] {
                return std::to_string(manager->GetPostProcessCount());
            });
            for (const auto callback :
                { reinterpret_cast<std::uintptr_t>(manager->GetExternalCountCallback()), reinterpret_cast<std::uintptr_t>(manager->GetLoadProgressCallback()) }) {
                const auto text = REL::Module::get().segment(REL::Segment::text);
                tally.that(callback == 0 || (callback >= text.address() && callback < text.address() + text.size()), "IOManager::GetExternalCountCallback", [&] {
                    return std::format("{:#x} is outside the game's code", callback);
                });
            }
            const auto& paused = manager->IsPaused();
            tally.isFlag(paused, "IOManager::IsPaused");
            return tally.result(ctx);
        }

        /**
         * What Steam itself says, through its own library, about a DLC of the list.
         */
        struct Steam
        {
            void* apps = nullptr;
            bool (*data)(void*, int, std::uint32_t*, bool*, char*, int) = nullptr;
            bool (*installed)(void*, std::uint32_t) = nullptr;

            Steam()
            {
                const auto library = ::GetModuleHandleW(L"steam_api64.dll");
                const auto find = [&](const char* a_name) {
                    return library ? reinterpret_cast<void*>(::GetProcAddress(library, a_name)) : nullptr;
                };
                for (const auto* name : { "SteamApps", "SteamAPI_SteamApps_v008" }) {
                    if (auto* getter = find(name); getter && !apps) {
                        apps = reinterpret_cast<void* (*)()>(getter)();
                    }
                }
                data = reinterpret_cast<decltype(data)>(find("SteamAPI_ISteamApps_BGetDLCDataByIndex"));
                installed = reinterpret_cast<decltype(installed)>(find("SteamAPI_ISteamApps_BIsDlcInstalled"));
            }
        };

        Step systemUtility(Context& ctx)
        {
            Tally tally;
            auto* utility = RE::BSSystemUtility::QInstance();
            tally.that(!utility->GetQuitRequested(), "BSSystemUtility::GetQuitRequested");
            tally.isFlag(utility->GetLostFocus(), "BSSystemUtility::GetLostFocus");
            tally.isFlag(utility->GetUserEngaged(), "BSSystemUtility::GetUserEngaged");
            tally.that(utility->GetAdditionalContentIsOwned(0), "BSSystemUtility::GetAdditionalContentIsOwned", [] {
                return std::string("not the game itself");
            });
            tally.that(utility->GetAdditionalContentIsInstalled(0), "BSSystemUtility::GetAdditionalContentIsInstalled", [] {
                return std::string("not the game itself");
            });
            const Steam steam;
            ctx.note("Steam", steam.apps && steam.data && steam.installed ? "asked" : "its library has no such functions");
            for (std::uint32_t index = 1; steam.apps && steam.data && steam.installed && index < DLCS; ++index) {
                std::uint32_t app = 0;
                bool available = false;
                char name[0x104]{};
                if (steam.data(steam.apps, static_cast<int>(index), &app, &available, name, sizeof(name))) {
                    const bool got = utility->GetAdditionalContentIsInstalled(index);
                    tally.that(got == steam.installed(steam.apps, app), "BSSystemUtility::GetAdditionalContentIsInstalled", [&] {
                        return std::format("{} for {} ({})", got, name, app);
                    });
                    tally.that(utility->GetAdditionalContentIsOwned(index) || !got, "BSSystemUtility::GetAdditionalContentIsOwned", [&] {
                        return std::format("{} is installed and not owned", name);
                    });
                }
            }
            auto* data = RE::BSGameDataSystemUtility::QInstance();
            tally.isA(data, { "BSWin32GameDataSystemUtility" }, "BSGameDataSystemUtility::QInstance", false);
            if (data) {
                const auto* apps = data->GetInstalledDLCApps();
                tally.that((apps != nullptr) == REL::Module::IsAE(), "BSGameDataSystemUtility::GetInstalledDLCApps");
                for (std::uint32_t i = 0; apps && i < apps->size(); ++i) {
                    const std::string_view text = (*apps)[i].c_str();
                    tally.that(!text.empty() && text.find_first_not_of("0123456789") == std::string_view::npos, "BSGameDataSystemUtility::GetInstalledDLCApps", [&] {
                        return std::format("'{}' is no app ID", text);
                    });
                }
            }
            return tally.result(ctx);
        }
    }

    REBENCH_PROBE("R32", "io-tasks", Safety::Crashy,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "a task of the probe's own goes through IOManager's AddTask and WaitForTask on its thread, two others through CancelTask and TryCancelTask",
        },
        tasks);

    REBENCH_PROBE("R32", "io-manager", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .description = "IOManager's getters: the thread by its class, the counts, the priority and the callbacks in the game's code",
        },
        ioManager);

    REBENCH_PROBE("R32", "system-utility", Safety::Safe,
        {
            .kind = Kind::Call,
            .description = "BSSystemUtility's getters and its two DLC questions, the latter against Steam's own library; the app IDs of 1.11.x",
        },
        systemUtility);
}
