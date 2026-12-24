// Round 16a (r16a), the coordinator's own part: Scaleform's Event::Wait / WaitCondition::Wait on objects of the probe's
// own (the engine never calls them), the Bink player Movie's functions as the engine runs them, and the two engine
// constructors bound as Ctor() (HUDComponentBase, TESNPC). See port/r16a/notes.md.

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r16a_own
{
    namespace
    {
        using namespace d_common;

        // ---- own-scaleform-waits: an Event and a WaitCondition of the probe's own, on Win32 objects it made

        /**
         * Scaleform's Win32 MutexImpl as DoLock / Unlock / WaitCondition::Wait read it on all four exes: the semaphore
         * (or mutex, when recursive), the recursive flag, the lock count.
         */
        struct OwnMutexImpl
        {
            HANDLE handle; // 00
            bool recursive; // 08
            std::uint32_t lockCount; // 0C
        };

        static_assert(offsetof(OwnMutexImpl, lockCount) == 0xC);

        /**
         * One waiter of a WaitConditionImpl: a manual-reset Win32 event, linked into the free list (next) or the
         * waiting list (next, prev).
         */
        struct OwnWaiter
        {
            HANDLE event; // 00
            OwnWaiter* next; // 08
            OwnWaiter* prev; // 10
        };

        static_assert(sizeof(OwnWaiter) == 0x18);

        /**
         * Scaleform's Win32 WaitConditionImpl: its critical section, the free waiters (popped before the heap is asked
         * for one, so the probe's pre-made waiters keep Scaleform's heap out of it) and the waiting list.
         */
        struct OwnConditionImpl
        {
            CRITICAL_SECTION section; // 00
            OwnWaiter* freeList; // 28
            OwnWaiter* waitingHead; // 30
            OwnWaiter* waitingTail; // 38
        };

        static_assert(offsetof(OwnConditionImpl, freeList) == 0x28);

        /**
         * The probe's Scaleform::Event: zeroed storage with CL's layout, its mutex and condition on the impls above.
         * The handlers (Waitable::handlers of the event and of its mutex) stay null, so no wait handler runs.
         */
        struct OwnEvent
        {
            alignas(16) std::byte storage[sizeof(RE::Scaleform::Event)]{};
            OwnMutexImpl mutex{};
            OwnConditionImpl condition{};
            OwnWaiter waiters[2]{};

            OwnEvent()
            {
                mutex.handle = CreateSemaphoreW(nullptr, 1, 1, nullptr);
                InitializeCriticalSection(&condition.section);
                for (auto& waiter : waiters) {
                    waiter.event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                }
                waiters[0].next = &waiters[1];
                condition.freeList = &waiters[0];
                event()->stateMutex.impl = reinterpret_cast<RE::Scaleform::MutexImpl*>(&mutex);
                event()->stateWaitCondition.impl = reinterpret_cast<RE::Scaleform::WaitConditionImpl*>(&condition);
            }

            OwnEvent(const OwnEvent&) = delete;
            OwnEvent& operator=(const OwnEvent&) = delete;

            ~OwnEvent()
            {
                for (auto& waiter : waiters) {
                    CloseHandle(waiter.event);
                }
                DeleteCriticalSection(&condition.section);
                CloseHandle(mutex.handle);
            }

            RE::Scaleform::Event* event()
            {
                return reinterpret_cast<RE::Scaleform::Event*>(storage);
            }

            [[nodiscard]] std::size_t freeWaiters() const
            {
                std::size_t count = 0;
                for (auto* waiter = condition.freeList; waiter && count < 8; waiter = waiter->next) {
                    ++count;
                }
                return count;
            }
        };

        /**
         * What WaitCondition::Notify does to wake the first waiter, done by the probe's signalling thread: unlink it
         * under the condition's section and set its event. Waits up to a second for a waiter to arrive.
         */
        bool notifyFirstWaiter(OwnConditionImpl& a_condition)
        {
            for (int tries = 0; tries < 1000; ++tries) {
                EnterCriticalSection(&a_condition.section);
                if (auto* waiter = a_condition.waitingHead) {
                    a_condition.waitingHead = waiter->next;
                    if (waiter->next) {
                        waiter->next->prev = nullptr;
                    } else {
                        a_condition.waitingTail = nullptr;
                    }
                    SetEvent(waiter->event);
                    LeaveCriticalSection(&a_condition.section);
                    return true;
                }
                LeaveCriticalSection(&a_condition.section);
                Sleep(1);
            }
            return false;
        }

        long long millisSince(const std::chrono::steady_clock::time_point a_start)
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - a_start).count();
        }

        /**
         * Every check of the probe's own Event and WaitCondition, in order; the first that fails is the answer. Without
         * a_threads the two checks that need a second thread are left out: plugin load holds the loader lock, so a
         * thread started then never runs and the wait for it hangs the game.
         */
        std::optional<std::string> runOwnWaits(std::vector<std::pair<std::string, std::string>>& a_notes, const bool a_threads = true)
        {
            OwnEvent own;
            auto* event = own.event();
            auto& mutex = event->stateMutex;
            auto& condition = event->stateWaitCondition;
            if (!own.mutex.handle || !own.waiters[0].event || !own.waiters[1].event) {
                return "the probe's Win32 objects could not be made";
            }

            // a condition waited on without its mutex locked: Wait gives up at once
            auto start = std::chrono::steady_clock::now();
            if (condition.Wait(&mutex, 2000)) {
                return "WaitCondition::Wait with the mutex unlocked returned true";
            }
            if (millisSince(start) > 500 || own.freeWaiters() != 2) {
                return std::format("WaitCondition::Wait with the mutex unlocked waited {} ms or took a waiter ({} free)", millisSince(start), own.freeWaiters());
            }

            // locked, nobody signals: a 20 ms wait times out, and the mutex is locked again after
            mutex.DoLock();
            start = std::chrono::steady_clock::now();
            const bool timedOutSignalled = condition.Wait(&mutex, 20);
            const auto timedOutMs = millisSince(start);
            a_notes.emplace_back("WaitCondition::Wait(20 ms), no signal",
                std::format("returned {} after {} ms, lock count {}", timedOutSignalled, timedOutMs, own.mutex.lockCount));
            if (timedOutSignalled || timedOutMs < 15 || timedOutMs > 1000 || own.mutex.lockCount != 1 || WaitForSingleObject(own.mutex.handle, 0) != WAIT_TIMEOUT) {
                mutex.Unlock();
                return "WaitCondition::Wait(20 ms) with no signal didn't time out holding the mutex again";
            }
            if (own.freeWaiters() != 2 || own.condition.waitingHead || WaitForSingleObject(own.waiters[0].event, 0) != WAIT_TIMEOUT) {
                mutex.Unlock();
                return "a timed-out WaitCondition::Wait left its waiter linked or its event set";
            }

            // locked, another thread signals after 10 ms: the wait comes back true well before its 3 s limit
            if (a_threads) {
                std::thread signaller([&own] {
                    Sleep(10);
                    notifyFirstWaiter(own.condition);
                });
                start = std::chrono::steady_clock::now();
                const bool signalled = condition.Wait(&mutex, 3000);
                const auto signalledMs = millisSince(start);
                signaller.join();
                a_notes.emplace_back("WaitCondition::Wait(3 s), signalled at 10 ms",
                    std::format("returned {} after {} ms, lock count {}", signalled, signalledMs, own.mutex.lockCount));
                mutex.Unlock();
                if (!signalled || signalledMs > 1000 || own.freeWaiters() != 2) {
                    return "WaitCondition::Wait didn't come back true when its waiter was signalled";
                }
            } else {
                mutex.Unlock();
            }

            // the event: unset, a zero wait answers false at once and a 20 ms wait times out
            event->state = false;
            event->temporary = false;
            start = std::chrono::steady_clock::now();
            if (event->Wait(0) || millisSince(start) > 500) {
                return "Event::Wait(0) on an unset event didn't answer false at once";
            }
            start = std::chrono::steady_clock::now();
            const bool unsetWait = event->Wait(20);
            const auto unsetMs = millisSince(start);
            a_notes.emplace_back("Event::Wait(20 ms), unset", std::format("returned {} after {} ms", unsetWait, unsetMs));
            if (unsetWait || unsetMs < 15 || unsetMs > 1000 || own.mutex.lockCount != 0) {
                return "Event::Wait(20 ms) on an unset event didn't time out and give its mutex back";
            }

            // set and temporary: an infinite wait answers true at once and resets both flags
            event->state = true;
            event->temporary = true;
            start = std::chrono::steady_clock::now();
            const bool setWait = event->Wait();
            a_notes.emplace_back("Event::Wait(), set and temporary",
                std::format("returned {}, state {} temporary {}", setWait, static_cast<bool>(event->state), static_cast<bool>(event->temporary)));
            if (!setWait || millisSince(start) > 500 || event->state || event->temporary) {
                return "Event::Wait() on a set, temporary event didn't answer true and reset it";
            }

            if (!a_threads) {
                return std::nullopt;
            }
            // unset, another thread sets it under the mutex and wakes the waiter: a 3 s wait answers true
            std::thread setter([&own, event] {
                Sleep(10);
                event->stateMutex.DoLock();
                event->state = true;
                notifyFirstWaiter(own.condition);
                event->stateMutex.Unlock();
            });
            start = std::chrono::steady_clock::now();
            const bool woken = event->Wait(3000);
            const auto wokenMs = millisSince(start);
            setter.join();
            a_notes.emplace_back("Event::Wait(3 s), set at 10 ms", std::format("returned {} after {} ms", woken, wokenMs));
            if (!woken || wokenMs > 1000 || own.mutex.lockCount != 0 || own.freeWaiters() != 2) {
                return "Event::Wait didn't come back true when another thread set the event";
            }
            return std::nullopt;
        }

        struct LoadRun
        {
            std::atomic<bool> ran{ false };
            std::optional<std::string> failure;
            std::vector<std::pair<std::string, std::string>> notes;
        };

        LoadRun& loadRun()
        {
            static LoadRun run;
            return run;
        }

        Step scaleformWaitsStep(Context& ctx)
        {
            auto& load = loadRun();
            if (load.ran) {
                for (const auto& [key, value] : load.notes) {
                    ctx.note("at plugin load: " + key, value);
                }
                if (load.failure) {
                    return Step::fail("at plugin load: " + *load.failure);
                }
            }
            std::vector<std::pair<std::string, std::string>> notes;
            const auto failure = runOwnWaits(notes);
            for (const auto& [key, value] : notes) {
                ctx.note(key, value);
            }
            if (failure) {
                return Step::fail(*failure);
            }
            return Step::pass(std::format("Event::Wait and WaitCondition::Wait time out, wake and reset as Scaleform's kernel does, on objects of the probe's own{}",
                load.ran ? ", at plugin load and now" : ""));
        }

        // ---- own-movie: the engine's Bink player as it runs (the main menu's background loop, the Pip-Boy's videos)

        std::uintptr_t at(const REL::RelocationID a_id)
        {
            const REL::Relocation<std::uintptr_t> where{ a_id };
            return where.address();
        }

        std::uintptr_t at(const REL::VariantID a_id)
        {
            const REL::Relocation<std::uintptr_t> where{ a_id };
            return where.address();
        }

        std::vector<re::WatchSpec> movieSpecs()
        {
            return {
                { .binding = "Movie::Play", .function = at(REL::RelocationID(940123, 2300546)), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                { .binding = "Movie::PlayBackground",
                    .function = at(REL::VariantID(753981, 2300547, 0x250D9C0)),
                    .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                { .binding = "Movie::Stop", .function = at(REL::RelocationID(221791, 2300548)), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                { .binding = "Movie::OpenBink",
                    .function = at(REL::RelocationID(1435418, 2300583)),
                    .prologues = { "4055535657", "405355574881EC70020000", "405355574881EC70020000", "4055535657" } },
                { .binding = "Movie::LoadBink", .function = at(REL::RelocationID(1235476, 2300584)), .prologues = { "48895C2408", "48895C2408", "48895C2410", "40534883EC40" } },
                { .binding = "Movie::Update", .function = at(REL::RelocationID(783050, 2300585)), .prologues = { "48895C2418", "405541544155", "405541544155", "48896C2418" } },
                { .binding = "Movie::SetupAudioHandler",
                    .function = at(REL::RelocationID(633128, 2300553)),
                    .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                { .binding = "Movie::SetSoundVolume",
                    .function = at(REL::VariantID(100939, 2300554, 0x250DCD0)),
                    .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" },
                    .shape = re::WatchShape::ThisFloats },
                { .binding = "Movie::ProcessEvent",
                    .function = at(REL::VariantID(459836, 2300552, 0x250DC30)),
                    .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
            };
        }

        /**
         * The RTTI class of each call's `this`, read as the call returns (a stopped movie may be freed later).
         */
        void keepMovieClass(re::Watch& a_watch)
        {
            keepText(a_watch, [](const re::WatchCall& a_call) {
                return className(reinterpret_cast<const void*>(a_call.args[0]));
            });
        }

        Step movieStep(Context& ctx)
        {
            const auto specs = movieSpecs();
            const auto watches = installAll(ctx, specs);
            std::vector<std::optional<std::string>> checks;
            std::size_t seen = 0;
            for (std::size_t i = 0; i < specs.size(); ++i) {
                if (watches[i]->written() && watches[i]->calls() > 0) {
                    ++seen;
                }
                checks.push_back(judgeSeen(ctx, specs[i], *watches[i], [&specs, i, watch = watches[i]](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto kept = keptText(*watch, a_call);
                    if (kept != "(not kept)" && kept != "Movie") {
                        return std::format("`this` is a {}, not a Movie", kept);
                    }
                    const std::string_view binding = specs[i].binding;
                    if (binding == "Movie::ProcessEvent" && static_cast<std::int32_t>(a_call.result) != 0) {
                        return std::format("answered {}, not kContinue", static_cast<std::int32_t>(a_call.result));
                    }
                    if (binding == "Movie::SetupAudioHandler" && a_call.args[1] > 0xFF) {
                        return std::format("sound track {} is out of Bink's range", a_call.args[1]);
                    }
                    if (binding == "Movie::SetSoundVolume" && !(a_call.floats[0] >= 0.0F && a_call.floats[0] <= 1.0F)) {
                        return std::format("volume {} is outside 0..1", a_call.floats[0]);
                    }
                    return std::nullopt;
                }));
            }

            // GetPreloadSizeLimit: the INI setting it reads (one of the two, by the defaults flag)
            const auto limit = RE::Movie::GetPreloadSizeLimit();
            auto* setting = RE::GetINISetting("iPreloadSizeLimit:General");
            auto* fallback = RE::GetINISetting("iPreloadSizeLimitDefault:General");
            // the settings are ints ('i'): read by their type, since a getter of another type asserts in a debug build
            const auto value = [](const RE::Setting* a_setting) -> std::optional<std::uint32_t> {
                if (!a_setting) {
                    return std::nullopt;
                }
                return a_setting->GetType() == RE::Setting::SETTING_TYPE::kInt ? static_cast<std::uint32_t>(a_setting->GetInt()) : a_setting->GetUInt();
            };
            const auto set = value(setting);
            const auto byDefault = value(fallback);
            ctx.note("GetPreloadSizeLimit",
                std::format("{} (INI {} / default {})", limit, set ? std::format("{}", *set) : "none", byDefault ? std::format("{}", *byDefault) : "none"));
            if (set != limit && byDefault != limit) {
                checks.emplace_back(std::format("GetPreloadSizeLimit answered {}, neither iPreloadSizeLimit nor its default", limit));
            }

            // AppendSuffixToFilename: the suffix goes before the extension of a name in a buffer of the probe's own
            char name[64] = "Video\\RE_Bench.bk2";
            RE::Movie::AppendSuffixToFilename(name, sizeof(name), "_hd");
            ctx.note("AppendSuffixToFilename", name);
            if (std::string_view(name) != "Video\\RE_Bench_hd.bk2") {
                checks.emplace_back(std::format("AppendSuffixToFilename gave \"{}\", not \"Video\\RE_Bench_hd.bk2\"", name));
            }

            // SelectSoundTrack: Bink's sound-track flag (BINKSNDTRACK 0x4000) set in the caller's open flags; track 0 is
            // the one Bink opens anyway
            std::uint32_t flags = 0x10;
            RE::Movie::SelectSoundTrack(0, flags);
            ctx.note("SelectSoundTrack(0) flags", std::format("{:#x}", flags));
            if (flags != 0x4010) {
                checks.emplace_back(std::format("SelectSoundTrack left the open flags {:#x}, not 0x4010", flags));
            }

            if (const auto failure = firstOf(checks)) {
                return Step::fail(*failure);
            }
            ctx.note("Movie bindings the engine called since plugin load", std::format("{} of {}", seen, specs.size()));
            return Step::pass(seen == 0 ? "no movie played this session (nothing to judge by watch); GetPreloadSizeLimit, AppendSuffixToFilename and SelectSoundTrack hold"
                                        : "every Movie call the engine made has a Movie `this` and sane arguments; the three static functions hold");
        }

        // ---- own-hud-ctor: the engine's own HUDComponentBase constructor calls, from plugin load

        re::WatchSpec hudCtorSpec()
        {
            return { .binding = "HUDComponentBase::Ctor",
                .function = at(REL::RelocationID(1306722, 2220240)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        struct HudCtorRecord
        {
            std::mutex lock;
            std::uint32_t calls = 0;
            std::uint32_t bad = 0;
            std::string firstBad;
        };

        HudCtorRecord& hudCtorRecord()
        {
            static HudCtorRecord record;
            return record;
        }

        /**
         * After each engine call: the result is `this`, `this` is a HUDComponentBase by RTTI (the derived constructor
         * hasn't run yet), and its HUD modes are the ones a_params named.
         */
        void judgeHudCtor(const re::WatchCall& a_call)
        {
            auto* widget = reinterpret_cast<RE::HUDComponentBase*>(a_call.args[0]);
            const auto* params = reinterpret_cast<const RE::HUDModeInitParams*>(a_call.args[3]);
            std::string why;
            if (a_call.result != a_call.args[0]) {
                why = "the result isn't this";
            } else if (const auto name = className(widget); name != "HUDComponentBase") {
                why = std::format("this is a {} as the constructor returns", name);
            } else if (params && widget->hudModes.validHUDModes.size() != params->numHUDModes) {
                why = std::format("{} HUD modes kept of the {} given", widget->hudModes.validHUDModes.size(), params->numHUDModes);
            }
            auto& record = hudCtorRecord();
            const std::scoped_lock lock(record.lock);
            ++record.calls;
            if (!why.empty() && record.bad++ == 0) {
                record.firstBad = why;
            }
        }

        Step hudCtorStep(Context& ctx)
        {
            auto& watch = re::installWatch(hudCtorSpec(), true);
            if (!watch.written()) {
                return Step::fail("no hook: " + watch.failure());
            }
            auto& record = hudCtorRecord();
            const std::scoped_lock lock(record.lock);
            ctx.note("engine calls since plugin load", std::format("{} ({} wrong)", record.calls, record.bad));
            if (record.calls == 0) {
                return Step::skip("the engine built no HUD widget since plugin load");
            }
            if (record.bad > 0) {
                return Step::fail(record.firstBad);
            }
            return Step::pass(std::format("{} engine constructions: each returned this as a HUDComponentBase with the HUD modes it was given", record.calls));
        }

        // ---- own-npc-ctor: TESNPC's constructor as the form factory runs it, and called on memory of the probe's own

        re::WatchSpec npcCtorSpec()
        {
            return { .binding = "TESNPC::Ctor", .function = at(REL::RelocationID(459479, 2207351)), .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } };
        }

        Step npcCtorStep(Context& ctx)
        {
            const auto spec = npcCtorSpec();
            auto& watch = re::installWatch(spec);
            if (!watch.written()) {
                return Step::fail("no hook: " + watch.failure());
            }
            auto* factory = RE::ConcreteFormFactory<RE::TESNPC>::GetFormFactory();
            const auto before = watch.calls();
            auto* made = factory ? factory->Create() : nullptr;
            if (!made) {
                return Step::fail("the TESNPC factory made nothing");
            }
            const auto calls = watch.recent();
            ctx.note("factory Create", std::format("{} constructor call(s); {}", watch.calls() - before, className(made)));
            if (watch.calls() - before != 1 || calls.empty() || calls.back().args[0] != reinterpret_cast<std::uint64_t>(made) || calls.back().result != calls.back().args[0]) {
                return Step::fail("the factory's Create didn't run the bound constructor once on the form it returned");
            }

            // a direct call on game-heap memory of the probe's own; the form is in no list and stays for the session
            auto* memory = RE::malloc(sizeof(RE::TESNPC));
            std::memset(memory, 0, sizeof(RE::TESNPC));
            auto* own = static_cast<RE::TESNPC*>(memory)->Ctor();
            const auto name = className(own);
            ctx.note("Ctor on own memory", std::format("{}, form type {}, form ID {:#x}", name, static_cast<std::uint32_t>(own->GetFormType()), own->GetFormID()));
            // the form ID is noted, not judged: VR's constructor gives the form a dynamic ID (0xFF......)
            if (own != memory || name != "TESNPC" || own->GetFormType() != RE::ENUM_FORM_ID::kNPC_) {
                return Step::fail("Ctor() on own memory didn't make an NPC_ form and return it");
            }
            return Step::pass("the factory's Create runs the bound constructor once; Ctor() on own memory makes an empty NPC_ form (RTTI, form type)");
        }
    }

    REBENCH_PROBE("R16a", "own-scaleform-waits", Safety::Crashy,
        {
            .kind = Kind::Call,
            .frameBudget = 30,
            .byName = true,
            .description = "Scaleform Event::Wait and WaitCondition::Wait (never called by the engine) on an Event of the probe's own whose mutex and condition "
                           "sit on Win32 objects it made (the kernel's MutexImpl / WaitConditionImpl layout, pre-made waiters): unlocked wait gives up, 20 ms "
                           "waits time out holding the mutex again, a waiter signalled from a second thread comes back true, a set temporary event answers "
                           "true and resets. Also at plugin load when the config's aLoadTimeProbes names R16a/own-scaleform-waits",
            .atLoad =
                [] {
                    auto& load = loadRun();
                    load.failure = runOwnWaits(load.notes, false);
                    load.ran = true;
                },
            .atLoadOptIn = true,
        },
        scaleformWaitsStep);

    REBENCH_PROBE("R16a", "own-movie", Safety::Safe,
        {
            .kind = Kind::Load,
            .frameBudget = 10,
            .description = "LOAD: watches on the Bink player Movie's Play, PlayBackground, Stop, OpenBink, LoadBink, Update, SetupAudioHandler, SetSoundVolume "
                           "and ProcessEvent since plugin load (the main menu's MainMenuLoop.bk2, the Pip-Boy's S.P.E.C.I.A.L. videos): `this` a Movie by RTTI "
                           "as each returns, sane arguments; GetPreloadSizeLimit = the INI setting; AppendSuffixToFilename and SelectSoundTrack on the probe's own",
            .atLoad =
                [] {
                    const auto specs = movieSpecs();
                    installAtLoad(specs);
                    for (const auto& spec : specs) {
                        keepMovieClass(re::installWatch(spec, true));
                    }
                },
        },
        movieStep);

    REBENCH_PROBE("R16a", "own-hud-ctor", Safety::Safe,
        {
            .kind = Kind::Load,
            .frameBudget = 10,
            .description = "LOAD: a watch on HUDComponentBase's constructor (HUDComponentBase::Ctor) from plugin load: each engine call returns this, a "
                           "HUDComponentBase by RTTI as it returns, with as many HUD modes as its HUDModeInitParams named",
            .atLoad =
                [] {
                    re::installWatch(hudCtorSpec(), true).setAfter(judgeHudCtor);
                },
        },
        hudCtorStep);

    REBENCH_PROBE("R16a", "own-npc-ctor", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "TESNPC::Ctor: the TESNPC form factory's Create runs it once on the form it returns (a watch); Ctor() on game-heap memory of the "
                           "probe's own makes a TESNPC by RTTI with form type NPC_, its form ID noted (both forms stay for the session)",
        },
        npcCtorStep);
}
