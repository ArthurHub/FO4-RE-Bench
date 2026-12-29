// The lists of jobs the engine's threads share, with lists of the bench's own that have no thread: the calling thread does their work.

#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "RE/Bethesda/BSTaskJobber.h"
#include "RE/Bethesda/BSThread.h"

#include "core/probes/R44_common.h"

namespace re_bench::probe::r44
{
    namespace
    {
        using LocalList = RE::BSJobs::JobListLocal;

        /**
         * What the jobs did, in their order: each writes its number, and the thread it ran on.
         */
        struct Work
        {
            std::string order;
            bool elsewhere{ false };

            void did(const std::uintptr_t a_number)
            {
                order += std::format("{} ", a_number);
                elsewhere = elsewhere || GetCurrentThreadId() != thread;
            }

            std::uint32_t thread{ GetCurrentThreadId() };
        };

        Work* work = nullptr;

        void doJob(void* a_number)
        {
            if (work) {
                work->did(reinterpret_cast<std::uintptr_t>(a_number));
            }
        }

        /**
         * A list without threads, not given to anyone yet.
         */
        class OwnList
        {
        public:
            explicit OwnList(const std::uint32_t a_jobs = 0)
            {
                constexpr std::uint32_t NOT_SUBMITTED = 1U << 1;
                _list->flags = NOT_SUBMITTED;
                for (std::uintptr_t i = 1; i <= a_jobs; ++i) {
                    _list->jobs.push_back({ reinterpret_cast<void*>(&doJob), reinterpret_cast<void*>(i), nullptr });
                }
            }

            OwnList(const OwnList&) = delete;
            OwnList& operator=(const OwnList&) = delete;

            ~OwnList()
            {
                const auto drop = [](auto& a_array) {
                    a_array.clear();
                    a_array.shrink_to_fit();
                };
                drop(_list->jobs);
                drop(_list->signalJobCounts);
                drop(_list->signalJobCountsStatic);
                drop(_list->stalledJobCounts);
            }

            LocalList& operator*()
            {
                return *_list;
            }

            LocalList* operator->()
            {
                return &*_list;
            }

        private:
            Blank<LocalList> _list;
        };

        /**
         * A list without threads is done on the calling thread before Submit is back, whether that is asked for or not. The list gets its
         * end, the guard of the round is taken and given back, and the list to wait for is noted by its own guard.
         */
        void judgeSubmit(Checks& a_tally)
        {
            constexpr auto BINDING = "BSJobs::JobListLocal::Submit";
            constexpr std::uint32_t HAS_END = 1U << 3;
            for (const bool alone : { true, false }) {
                OwnList before;
                before->currentDoneGuard = 2;
                OwnList list(3);
                Work done;
                work = &done;
                list->Submit(alone ? nullptr : &*before, alone);
                work = nullptr;
                a_tally.check(BINDING, done.order == "1 2 3 " && !done.elsewhere, [&] {
                    return std::format("the jobs that ran are {}, on another thread {}", done.order, done.elsewhere);
                });
                a_tally.check(BINDING, list->jobs.size() == 4 && (list->flags & HAS_END) != 0 && list->currentDoneGuard == 1 && list->doneGuards[1] == 0, [&] {
                    return std::format("the list has {} jobs and the flags {:#x}, and guard {} is at {}",
                        list->jobs.size(),
                        list->flags,
                        list->currentDoneGuard,
                        list->doneGuards[1]);
                });
                a_tally.check(BINDING, list->waitForGuard == (alone ? nullptr : &before->doneGuards[2]), "it waits for another guard");
            }
        }

        /**
         * One job at a time, each once and in their order; the answer says that one ran, and with the last one that the list is done. A
         * state of another round runs nothing.
         */
        void judgeRun(Checks& a_tally)
        {
            constexpr auto BINDING = "BSJobs::JobListLocal::RunJobsInternal";
            constexpr std::int32_t RAN = 1;
            constexpr std::int32_t DONE = 2;
            constexpr std::int32_t OTHER_ROUND = 0x20;
            const auto start = [](OwnList& a_list) {
                RE::BSTAtomicValue<std::int64_t> count{};
                at<std::int64_t>(&count, 0) = static_cast<std::int64_t>(a_list->jobs.size());
                a_list->signalJobCounts.push_back(count);
                a_list->doneGuards[0] = 1;
                a_list->version = 7;
                RE::BSJobs::ThreadJobListState state{};
                state.jobList = &*a_list;
                state.version = 7;
                state.singleThreaded = true;
                return state;
            };
            const auto run = [&](OwnList& a_list, RE::BSJobs::ThreadJobListState& a_state, const bool a_single, const std::int32_t a_answer, const std::string_view a_order) {
                Work done;
                work = &done;
                const auto answered = a_list->RunJobsInternal(0, a_state, a_single);
                work = nullptr;
                a_tally.check(BINDING, answered == a_answer && done.order == a_order, [&] {
                    return std::format("it answers {:#x} and ran {}, not {:#x} and {}", answered, done.order, a_answer, a_order);
                });
            };
            {
                OwnList list(3);
                auto state = start(list);
                run(list, state, true, RAN, "1 ");
                run(list, state, true, RAN, "2 ");
                a_tally.check(BINDING, list->doneGuards[0] == 1, "the list is done before its last job");
                run(list, state, true, RAN | DONE, "3 ");
                a_tally.check(BINDING, list->doneGuards[0] == 0, "the list isn't done after its last job");
            }
            {
                OwnList list(3);
                auto state = start(list);
                run(list, state, false, RAN | DONE, "1 2 3 ");
            }
            {
                OwnList list(3);
                auto state = start(list);
                state.version = 6;
                run(list, state, false, OTHER_ROUND, "");
                a_tally.check(BINDING, list->currentJob == 0 && list->doneGuards[0] == 1, "a state of another round changes the list");
            }
        }

        /**
         * A task that writes its number down.
         */
        class OwnTask : public Fake<0x20, 4>
        {
        public:
            explicit OwnTask(const std::uint32_t a_number)
            {
                answer(1, &process);
                member<std::uint32_t>(NUMBER) = a_number;
            }

            void*& next()
            {
                return member<void*>(8);
            }

        private:
            static constexpr std::size_t NUMBER = 0x18;

            static void process(void* a_task)
            {
                doJob(reinterpret_cast<void*>(static_cast<std::uintptr_t>(at<std::uint32_t>(a_task, NUMBER))));
            }
        };

        /**
         * Four tasks wait for a jobber whose lists take two each: both lists are filled and given away, one after the other, and none waits
         * any more. While another thread adds to the jobber, nothing happens.
         */
        void judgeJobber(Checks& a_tally)
        {
            constexpr auto BINDING = "BSTaskJobber::Flush";
            for (const bool isTaken : { false, true }) {
                std::array<OwnTask, 4> tasks{ OwnTask(1), OwnTask(2), OwnTask(3), OwnTask(4) };
                for (std::size_t i = 0; i + 1 < tasks.size(); ++i) {
                    tasks[i].next() = tasks[i + 1].as<void>();
                }
                OwnList first;
                OwnList second;
                std::array<RE::BSJobs::JobList, 2> lists{ { { &*first }, { &*second } } };
                Blank<RE::BSTaskJobber> jobber;
                jobber->jobLists[0] = &lists[0];
                jobber->jobLists[1] = &lists[1];
                jobber->yieldingTaskHead = tasks[0].as<RE::BSTaskJobber::Task>();
                at<void*>(&jobber->yieldingTaskTail, 0) = &tasks.back().next();
                jobber->maxJobs = 2;
                jobber->addLock.lock = isTaken ? 1 : 0;
                Work done;
                work = &done;
                jobber->Flush();
                work = nullptr;
                a_tally.answer(BINDING, done.order == "1 2 3 4 ", !isTaken, [&] {
                    return std::format("the tasks that ran are {}, with the jobber taken {}", done.order, isTaken);
                });
                const auto count = [](OwnList& a_list) {
                    return a_list->jobs.size();
                };
                if (isTaken) {
                    a_tally.check(BINDING,
                        done.order.empty() && jobber->yieldingTaskHead == tasks[0].as<RE::BSTaskJobber::Task>() && jobber->addLock.lock == 1,
                        "a jobber that is taken loses its tasks or its lock");
                } else {
                    // two tasks in each list, and the end that giving it away adds
                    a_tally.check(BINDING,
                        count(first) == 3 && count(second) == 3 && !jobber->yieldingTaskHead && jobber->whichJobListAdding == 0 && jobber->addedCount[0] == 0,
                        [&] {
                            return std::format("the lists have {} and {} jobs, the next one is {} with {}, and a task waits {}",
                                count(first),
                                count(second),
                                jobber->whichJobListAdding,
                                jobber->addedCount[0],
                                jobber->yieldingTaskHead != nullptr);
                        });
                    a_tally.check(BINDING,
                        at<void*>(&jobber->yieldingTaskTail, 0) == &jobber->yieldingTaskHead && jobber->listLock.lock == 0 && jobber->addLock.lock == 0,
                        "the jobber's end or its locks aren't as for an empty one");
                }
            }
        }

        Step judgeJobs(Context& a_ctx)
        {
            Checks tally;
            judgeRun(tally);
            judgeSubmit(tally);
            judgeJobber(tally);
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R44", "own-jobs", Safety::Mutating,
            { .kind = Kind::Call, .description = "own calls on lists of jobs and a task jobber that have no thread: which jobs run, in which order, and what the lists are after" },
            judgeJobs);
    }
}
