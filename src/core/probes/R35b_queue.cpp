// Round 35 (R35b): the lockless queue the script machine keeps suspended stacks in, whose counters are 0x40 bytes apart on VR and 0x80 on flat.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r35b_queue
{
    namespace
    {
        using namespace d_common;
        using Suspended = RE::BSScript::Internal::SuspendedStack;
        using Machine = RE::BSScript::Internal::VirtualMachine;

        constexpr std::uint32_t ELEMENTS = 128;
        constexpr std::uint32_t PLACES = 256;

        /**
         * A list's four counters. They only ever grow, and the lowest byte of one is a place in the list.
         */
        struct Counters
        {
            std::uint32_t start = 0;
            std::uint32_t fetched = 0;
            std::uint32_t end = 0;
            std::uint32_t allocated = 0;

            [[nodiscard]] std::string text() const
            {
                return std::format("start {} fetched {} end {} allocated {}", start, fetched, end, allocated);
            }
        };

        template <class List>
        Counters countersOf(const List& list)
        {
            return { .start = list.start, .fetched = list.fetched, .end = list.end, .allocated = list.allocated };
        }

        /**
         * How far one list's counters moved, as start, fetched, end, allocated.
         */
        std::array<std::uint32_t, 4> moved(const Counters& before, const Counters& after)
        {
            return { after.start - before.start, after.fetched - before.fetched, after.end - before.end, after.allocated - before.allocated };
        }

        /**
         * What is wrong with a list nobody works on: a place is empty exactly where the counters say so, and what is in the others points at an
         * element of the queue.
         */
        template <class Queue, class List>
        std::optional<std::string> checkList(const Queue& queue, const List& list, const char* name)
        {
            const auto counters = countersOf(list);
            const auto used = counters.end - counters.start;
            if (used > ELEMENTS || counters.fetched != counters.start || counters.allocated != counters.end) {
                return std::format("{}: {}", name, counters.text());
            }
            for (std::uint32_t i = 0; i < PLACES; ++i) {
                const auto* element = list.data[(counters.start + i) % PLACES];
                const auto offset = reinterpret_cast<std::uintptr_t>(element) - reinterpret_cast<std::uintptr_t>(&queue.data[0]);
                const bool isElement = offset < sizeof(queue.data) && offset % sizeof(Suspended) == 0;
                if (i < used ? !isElement : element != nullptr) {
                    return std::format("{}: place {} of {} in use has {:p}", name, i, used, static_cast<const void*>(element));
                }
            }
            return std::nullopt;
        }

        /**
         * The engine's own push and pop of a stack that doesn't exist, on the queue while it is empty and its lock is held, so no thread of the
         * script machine sees it. Its reference count is all of it they touch, and it starts high enough to never reach 0.
         */
        std::optional<std::string> pushAndPop(Context& ctx, RE::BSTCommonStaticMessageQueue_SuspendedStack_128& messages)
        {
            alignas(RE::BSScript::Stack) static std::array<std::byte, sizeof(RE::BSScript::Stack)> s_noStack{};
            constexpr std::uint32_t REFERENCES = 1000;
            std::memcpy(s_noStack.data(), &REFERENCES, sizeof(REFERENCES));
            auto* marker = reinterpret_cast<RE::BSScript::Stack*>(s_noStack.data());

            auto& queue = *messages.locklessQueue;
            using Moves = std::array<std::uint32_t, 4>;
            constexpr Moves NOTHING{ 0, 0, 0, 0 };
            constexpr Moves TAKEN{ 1, 1, 0, 0 };
            constexpr Moves ADDED{ 0, 0, 1, 1 };

            const auto queuedBefore = countersOf(queue.queued);
            const auto freeBefore = countersOf(queue.free);
            Suspended message;
            message.stack = RE::BSTSmartPointer<RE::BSScript::Stack>(marker);
            if (!messages.TryPush(message)) {
                return "TryPush refuses with the queue empty";
            }
            const auto queuedPushed = countersOf(queue.queued);
            const auto freePushed = countersOf(queue.free);
            const auto* element = queue.queued.data[queuedBefore.end % PLACES];
            const bool isMarked = element && element->stack.get() == marker;

            Suspended popped;
            const bool isPopped = messages.TryPop(popped);
            const auto queuedPopped = countersOf(queue.queued);
            const auto freePopped = countersOf(queue.free);

            ctx.note("queued", std::format("{}, pushed {}, popped {}", queuedBefore.text(), queuedPushed.text(), queuedPopped.text()));
            ctx.note("free", std::format("{}, pushed {}, popped {}", freeBefore.text(), freePushed.text(), freePopped.text()));
            if (!isMarked) {
                return "what was pushed isn't at the queue's old end";
            }
            if (!isPopped || popped.stack.get() != marker) {
                return "TryPop doesn't give back what was pushed";
            }
            if (moved(queuedBefore, queuedPushed) != ADDED || moved(freeBefore, freePushed) != TAKEN) {
                return "a push moves other counters";
            }
            if (moved(queuedPushed, queuedPopped) != TAKEN || moved(freePushed, freePopped) != ADDED) {
                return "a pop moves other counters";
            }
            return moved(queuedPopped, countersOf(queue.queued)) == NOTHING ? std::nullopt : std::optional<std::string>("somebody else works on the queue");
        }

        struct Waiting
        {
            const void* stack = nullptr;
            std::uint32_t id = 0;
        };

        struct Run
        {
            bool isPushed = false;
            std::uint32_t looks = 0;
            std::uint32_t seen = 0;
            std::uint32_t running = 0;
        };

        /**
         * How many of the stacks that were in the queue the machine has among its running ones, under the ID each has itself. A stack may end
         * between the two looks, so not every one has to be there.
         */
        std::uint32_t countRunning(Machine& machine, const std::vector<Waiting>& waiting)
        {
            const RE::BSAutoLock lock{ machine.runningStacksLock };
            return static_cast<std::uint32_t>(std::ranges::count_if(waiting, [&](const Waiting& one) {
                const auto found = machine.allRunningStacks.find(one.id);
                return found != machine.allRunningStacks.end() && found->second.get() == one.stack;
            }));
        }

        /**
         * One look a frame at the queue stacks are suspended into, under its lock: its lists are consistent, once while it is empty the engine
         * pushes and pops through it, and the stacks that wait in it are ones the machine runs.
         */
        Step locklessQueue(Context& ctx)
        {
            constexpr std::uint32_t LOOKS = 900;
            constexpr std::uint32_t ENOUGH = 3;
            const auto game = RE::GameVM::GetSingleton();
            const auto vm = game ? game->GetVM() : nullptr;
            if (!vm || className(vm.get()) != "BSScript::Internal::VirtualMachine") {
                return Step::skip("the script machine isn't there");
            }
            auto& machine = static_cast<Machine&>(*vm);
            auto& run = ctx.state<Run>();
            std::vector<Waiting> waiting;
            {
                const RE::BSAutoLock lock{ machine.suspendQueueLock };
                auto* messages = machine.stacksToSuspend;
                if (!className(messages).contains("BSTCommonStaticMessageQueue")) {
                    return Step::fail(std::format("the queue is a {}", className(messages)));
                }
                const auto at = reinterpret_cast<std::uintptr_t>(messages->locklessQueue) - reinterpret_cast<std::uintptr_t>(&messages->queueBuffer);
                if (at + sizeof(*messages->locklessQueue) > sizeof(messages->queueBuffer)) {
                    return Step::fail(std::format("the lockless queue is at {:X} of the buffer", at));
                }
                const auto& queue = *messages->locklessQueue;
                for (const auto& problem : { checkList(queue, queue.queued, "queued"), checkList(queue, queue.free, "free") }) {
                    if (problem) {
                        return Step::fail(*problem);
                    }
                }
                const auto queued = queue.queued.end - queue.queued.start;
                const auto free = queue.free.end - queue.free.start;
                if (queued + free != ELEMENTS) {
                    return Step::fail(std::format("{} queued and {} free are not {}", queued, free, ELEMENTS));
                }
                for (std::uint32_t i = 0; i < queued; ++i) {
                    if (const auto* stack = queue.queued.data[(queue.queued.start + i) % PLACES]->stack.get()) {
                        waiting.push_back({ .stack = stack, .id = stack->stackID });
                    }
                }
                if (!run.isPushed && queued == 0) {
                    run.isPushed = true;
                    if (const auto problem = pushAndPop(ctx, *messages)) {
                        return Step::fail(*problem);
                    }
                }
            }
            ++run.looks;
            if (!waiting.empty()) {
                run.seen += static_cast<std::uint32_t>(waiting.size());
                run.running += countRunning(machine, waiting);
            }
            const bool isDone = run.isPushed && run.running >= ENOUGH;
            if (!isDone && run.looks < LOOKS) {
                return Step::next();
            }
            ctx.note("in use", std::format("{} waiting stacks seen in {} looks, {} of them running", run.seen, run.looks, run.running));
            if (!run.isPushed) {
                return Step::skip("the queue was never empty");
            }
            if (run.seen >= ENOUGH && run.running == 0) {
                return Step::fail("the machine runs none of the stacks that wait");
            }
            return run.seen > 0 ? Step::pass() : Step::pass("pushed and popped; no stack waited while it was looked at");
        }

        REBENCH_PROBE("R35b", "lockless-queue", Safety::Mutating,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 1000,
                .description = "BSTLocklessQueue as the script machine uses it: the counters an engine push and pop move, 128 elements in all, the waiting stacks run",
            },
            [](Context& ctx) -> Step {
                return locklessQueue(ctx);
            });
    }
}
