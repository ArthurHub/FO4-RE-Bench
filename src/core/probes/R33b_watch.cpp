// Round 33b (R33b): the round's functions, seen where the engine calls them by itself. The watches are written at plugin load, so
// they see the calls while the session loads, saves and runs its scripts.

#include <array>
#include <atomic>
#include <format>
#include <functional>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BGSSynchronizedAnimationManager.h"
#include "RE/Bethesda/BSScript/Internal/CodeTasklet.h"
#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r33b_watch
{
    namespace
    {
        using namespace d_common;
        using Call = re::WatchCall;
        using Machine = RE::BSScript::Internal::VirtualMachine;
        using Tasklet = RE::BSScript::Internal::CodeTasklet;
        using StringTable = RE::BSScript::Internal::WritableStringTable;

        /**
         * One watched binding: why a call isn't what the binding says, or nothing. Asked right after the call, while its
         * arguments still live, for the first calls only. givesAway: the function hands an argument to another thread, so it is asked
         * before the call.
         */
        struct Watched
        {
            re::WatchSpec spec;
            std::function<std::string(const Call&)> why;
            bool givesAway = false;
        };

        struct Judged
        {
            std::atomic<std::uint32_t> held{ 0 };
            std::mutex lock;
            std::string wrong;
        };

        constexpr std::uint32_t JUDGED_CALLS = 500;

        template <class T>
        const T* arg(const Call& a_call, const std::size_t a_index)
        {
            return reinterpret_cast<const T*>(a_call.args[a_index]);
        }

        template <class Id>
        std::uintptr_t address(const Id& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        std::string isClass(const Call& a_call, const std::size_t a_index, const std::string_view a_class)
        {
            const auto name = className(arg<void>(a_call, a_index));
            return name == a_class ? "" : std::format("argument {} is a {}, not a {}", a_index, name, a_class);
        }

        std::string isBool(const std::uint64_t a_value, const std::string_view a_what)
        {
            return (a_value & 0xFF) <= 1 ? "" : std::format("{} is {}, not a bool", a_what, a_value & 0xFF);
        }

        /**
         * The first of some answers that names something wrong.
         */
        std::string first(const std::initializer_list<std::string> a_answers)
        {
            for (const auto& answer : a_answers) {
                if (!answer.empty()) {
                    return answer;
                }
            }
            return {};
        }

        std::string isMachine(const Call& a_call)
        {
            return isClass(a_call, 0, "BSScript::Internal::VirtualMachine");
        }

        /**
         * That an address is a script stack's: it has the VM's own page policy. A stack that ended in the call is freed, so the read
         * is guarded.
         */
        std::string isStack(const std::uint64_t a_stack)
        {
            const auto policy = REL::guarded_read<std::uintptr_t>(a_stack + offsetof(RE::BSScript::Stack, policy));
            return policy && *policy == reinterpret_cast<std::uintptr_t>(Machine::GetSingleton()->memoryPagePolicy) ? "" : "its stack isn't one of the VM's";
        }

        std::uint64_t firstMember(const Call& a_call, const std::size_t a_index)
        {
            return REL::guarded_read<std::uint64_t>(a_call.args[a_index]).value_or(0);
        }

        std::string isTasklet(const Call& a_call, const std::size_t a_index)
        {
            return isClass(a_call, a_index, "BSScript::Internal::CodeTasklet");
        }

        /**
         * That CreateStack's last argument holds a stack of the type and callback that were asked for.
         */
        std::string madeStack(const Call& a_call)
        {
            const auto address = firstMember(a_call, 4);
            if (auto wrong = isStack(address); !wrong.empty()) {
                return wrong;
            }
            const auto* stack = reinterpret_cast<const RE::BSScript::Stack*>(address);
            const auto type = static_cast<std::uint32_t>(a_call.args[1]);
            return static_cast<std::uint32_t>(stack->stackType.underlying()) == type && type <= 2 &&
                           reinterpret_cast<std::uint64_t>(stack->callback.get()) == firstMember(a_call, 2)
                       ? ""
                       : std::format("a stack of type {} was asked for, it has {}", type, stack->stackType.underlying());
        }

        /**
         * That a save's strings are collected once PreSave ran.
         */
        std::string hasStrings(const Call& a_call)
        {
            const auto& map = arg<Machine>(a_call, 0)->writableStringTable.stringReferenceMap;
            return map && !map->empty() ? "" : "the save has no strings after it";
        }

        std::string isObject(const Call& a_call, const std::size_t a_index)
        {
            const auto* object = reinterpret_cast<const RE::BSScript::Object*>(firstMember(a_call, a_index));
            const auto name = object ? className(object->type.get()) : "no object";
            return name == "BSScript::ObjectTypeInfo" ? "" : std::format("argument {} is no script object: its type is a {}", a_index, name);
        }

        /**
         * That a tasklet whose caller goes on stands at its stack's top frame.
         */
        std::string hasTopFrame(const Call& a_call)
        {
            const auto* tasklet = arg<Tasklet>(a_call, 0);
            return tasklet->topFrame && tasklet->topFrame == tasklet->stack->top ? "" : "it answers true, and the tasklet isn't at its stack's top frame";
        }

        std::string isSavedTable(const Call& a_call)
        {
            return arg<StringTable>(a_call, 0) == &Machine::GetSingleton()->writableStringTable ? "" : "it isn't the VM's table";
        }

        /**
         * That WriteString answers true just for a string the table has.
         */
        std::string wroteKnown(const Call& a_call)
        {
            const auto& map = *arg<StringTable>(a_call, 0)->stringReferenceMap;
            const bool known = map.find(*arg<RE::BSFixedString>(a_call, 2)) != map.end();
            return ((a_call.result & 0xFF) != 0) == known ? "" : std::format("it answers {} for a string the table {}", a_call.result & 0xFF, known ? "has" : "hasn't got");
        }

        std::string madeMachine(const Call& a_call)
        {
            const auto made = firstMember(a_call, 0);
            const auto name = className(reinterpret_cast<const void*>(made));
            if ((a_call.result & 0xFF) != 1 || name != "BSScript::Internal::VirtualMachine") {
                return std::format("it answers {} and makes a {}", a_call.result & 0xFF, name);
            }
            const auto* machine = reinterpret_cast<const Machine*>(made);
            const bool parts = firstMember(a_call, 1) == reinterpret_cast<std::uint64_t>(static_cast<const RE::BSScript::IVMSaveLoadInterface*>(machine)) &&
                               firstMember(a_call, 2) == reinterpret_cast<std::uint64_t>(static_cast<const RE::BSScript::IVMDebugInterface*>(machine));
            return parts && reinterpret_cast<std::uint64_t>(machine->errorLogger) == a_call.args[3] ? "" : "its interfaces or its logger aren't the new VM's";
        }

        /**
         * That FindSceneCharacters gives the reference itself among the others, and nobody without a scene.
         */
        std::string hasItself(const Call& a_call)
        {
            const auto& found = *arg<RE::BSScrapArray<RE::ObjectRefHandle>>(a_call, 2);
            const bool in = std::ranges::contains(found, *arg<RE::ObjectRefHandle>(a_call, 1));
            return in || (a_call.result & 0xFF) == 0 ? "" : std::format("it answers true with {} others and not the reference", found.size());
        }

        /**
         * That the new table's list goes from its first entry to its last.
         */
        std::string wholeList(const Call&)
        {
            using Manager = RE::HandleManager;
            const auto entries = Manager::GetEntries();
            return Manager::GetFirstFree() == 0 && Manager::GetLastFree() == Manager::kIndexMask && (entries[5].controlBits & Manager::kIndexMask) == 6
                       ? ""
                       : std::format("the list goes from {:#x} to {:#x}", Manager::GetFirstFree(), Manager::GetLastFree());
        }

        std::vector<Watched> watchedBindings()
        {
            return {
                { { .binding = "VirtualMachine::StartScriptExecution",
                      .function = address(REL::RelocationID(370149, 2315230)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), isStack(c.args[1]), isBool(c.result, "its answer") });
                    } },
                { { .binding = "VirtualMachine::AttemptFunctionReturn",
                      .function = address(REL::RelocationID(4306, 2315232)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), isBool(c.args[2], "argument 2"), isBool(c.args[3], "argument 3"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "VirtualMachine::ProcessResumeQueue",
                      .function = address(REL::RelocationID(464818, 2315238)),
                      .prologues = { "4053555657", "4C89442418", "4C89442418", "4053555657" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c),
                            c.floats[0] >= 0.0F && c.floats[0] < 1000.0F ? "" : std::format("its budget is {}", c.floats[0]),
                            *arg<std::uint32_t>(c, 2) < 1000000 ? "" : "its count isn't one" });
                    } },
                { { .binding = "VirtualMachine::SuspendStack",
                      .function = address(REL::RelocationID(1292242, 2315249)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), isStack(c.args[1]), (c.result & 0xFF) == 1 ? "" : "it isn't true" });
                    } },
                { { .binding = "VirtualMachine::PopNextStackToResume",
                      .function = address(REL::RelocationID(121235, 2315250)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), isBool(c.result, "its answer"), (c.result & 0xFF) ? isStack(firstMember(c, 1)) : "" });
                    } },
                { { .binding = "VirtualMachine::CreateStack",
                      .function = address(REL::RelocationID(107558, 2315251)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), madeStack(c) });
                    } },
                { { .binding = "VirtualMachine::PopNextFunctionMessage",
                      .function = address(REL::RelocationID(153591, 2315260)),
                      .prologues = { "48895C2410", "48895C2418", "48895C2418", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), isBool(c.result, "its answer") });
                    } },
                { { .binding = "VirtualMachine::PushTask",
                      .function = address(REL::RelocationID(497808, 2315569)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), isTasklet(c, 1) });
                    },
                    true },
                { { .binding = "VirtualMachine::PreSave",
                      .function = REL::Module::IsF4() ? 0 : address(REL::VariantID(0, 2315264, 0x2712590)),
                      .prologues = { "", "48895C2418", "48895C2418", "4055535657" } },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), hasStrings(c) });
                    } },
                { { .binding = "VirtualMachine::CallOnInit",
                      .function = address(REL::RelocationID(888703, 2315256)),
                      .prologues = { "488BC4554156", "488BC4554156", "488BC4554156", "488BC4554156" } },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), isObject(c, 1) });
                    } },
                { { .binding = "CodeTasklet::ReturnFromFunction",
                      .function = address(REL::RelocationID(891214, 2315661)),
                      // 1.10.984 and later have it inlined in Process and never call it
                      .prologues = { "48895C2408", "", "", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isTasklet(c, 0), isBool(c.result, "its answer"), (c.result & 0xFF) ? hasTopFrame(c) : "" });
                    } },
                { { .binding = "CodeTasklet::HandleArrayCreate",
                      .function = address(REL::RelocationID(1337567, 2315689)),
                      .prologues = { "4055535657", "4055535657", "4055535657", "4055535657" } },
                    [](const Call& c) -> std::string {
                        return isTasklet(c, 0);
                    } },
                { { .binding = "CodeTasklet::HandleArrayAddElements",
                      .function = address(REL::RelocationID(1553607, 2315695)),
                      .prologues = { "488BC455488DA888FBFFFF", "488BC455488DA868FBFFFF", "488BC455488DA868FBFFFF", "488BC455488DA888FBFFFF" } },
                    [](const Call& c) -> std::string {
                        return isTasklet(c, 0);
                    } },
                { { .binding = "CodeTasklet::HandleArrayInsertElement",
                      .function = address(REL::RelocationID(1311834, 2315696)),
                      .prologues = { "488BC455488DA868FBFFFF", "488BC455488DA858FBFFFF", "488BC455488DA858FBFFFF", "488BC455488DA868FBFFFF" } },
                    [](const Call& c) -> std::string {
                        return isTasklet(c, 0);
                    } },
                { { .binding = "WritableStringTable::Write",
                      .function = address(REL::VariantID(1387067, 2314804, 0x26DCFC0)),
                      .prologues = { "48895C2408", "4053564154", "4053564154", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isSavedTable(c), isBool(c.result, "its answer") });
                    } },
                { { .binding = "WritableStringTable::WriteString",
                      .function = address(REL::RelocationID(934731, 2314805)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isSavedTable(c), wroteKnown(c) });
                    } },
                { { .binding = "BSScript::CreateVirtualMachine",
                      .function = address(REL::RelocationID(424587, 2314605)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return madeMachine(c);
                    } },
                { { .binding = "BGSSynchronizedAnimationManager::AreReferencesInSameScene",
                      .function = address(REL::RelocationID(1499752, 2214440)),
                      .prologues = { "488BC448895808", "48895C2408", "48895C2408", "488BC448895808" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "BGSSynchronizedAnimationManager"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "BGSSynchronizedAnimationManager::FindSceneCharacters",
                      .function = address(REL::RelocationID(410688, 2214435)),
                      .prologues = { "48895C2410", "488BC448895010", "488BC448895010", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "BGSSynchronizedAnimationManager"), isBool(c.result, "its answer"), hasItself(c) });
                    } },
                { { .binding = "TESDataHandler::InitAllForms",
                      .function = address(REL::RelocationID(189223, 2192344)),
                      .prologues = { "48895C2410", "4053555657", "4053555657", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return arg<void>(c, 0) == RE::TESDataHandler::GetSingleton() ? "" : "it isn't the data handler";
                    } },
                { { .binding = "HandleManager::InitSDM",
                      .function = REL::Module::IsNG() ? 0 : address(REL::RelocationID(354567, 0)),
                      .prologues = { "48895C2408", "", "", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return wholeList(c);
                    } },
            };
        }

        std::vector<std::unique_ptr<Judged>>& judgedCalls()
        {
            static std::vector<std::unique_ptr<Judged>> judged;
            return judged;
        }

        /**
         * Writes the watches, once a session, and has each judge its first calls while they run.
         */
        std::vector<Watched>& watchAll(const bool a_atLoad)
        {
            static auto bindings = watchedBindings();
            auto& judged = judgedCalls();
            if (!judged.empty()) {
                return bindings;
            }
            for (const auto& binding : bindings) {
                auto& own = *judged.emplace_back(std::make_unique<Judged>());
                auto& watch = re::installWatch(binding.spec, a_atLoad);
                if (!watch.written()) {
                    continue;
                }
                auto judge = [&own, why = binding.why](const Call& a_call) {
                    if (own.held.load(std::memory_order_relaxed) >= JUDGED_CALLS) {
                        return;
                    }
                    const auto wrong = why(a_call);
                    const std::scoped_lock lock(own.lock);
                    if (wrong.empty()) {
                        ++own.held;
                    } else if (own.wrong.empty()) {
                        own.wrong = wrong;
                    }
                };
                if (binding.givesAway) {
                    watch.setBefore(std::move(judge));
                } else {
                    watch.setAfter(std::move(judge));
                }
            }
            return bindings;
        }

        Step watch(Context& ctx)
        {
            const auto& bindings = watchAll(false);
            if (ctx.step() < 30) {
                return Step::next();
            }
            std::uint32_t seen = 0;
            std::string wrong;
            for (std::size_t i = 0; i < bindings.size(); ++i) {
                const auto& installed = re::installWatch(bindings[i].spec);
                const std::string name(bindings[i].spec.binding);
                if (!installed.written()) {
                    ctx.note(name, "no hook: " + installed.failure());
                    continue;
                }
                auto& judged = *judgedCalls()[i];
                const std::scoped_lock lock(judged.lock);
                ctx.note(name, std::format("{} calls", installed.calls()));
                if (!judged.wrong.empty()) {
                    wrong += std::format("{}{}: {} ({} calls held)", wrong.empty() ? "" : "; ", name, judged.wrong, judged.held.load());
                } else if (judged.held > 0) {
                    ++seen;
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return seen ? Step::pass(std::format("{} of {} bindings seen, each called as declared", seen, bindings.size())) : Step::skip("the engine called none of them");
        }
    }

    REBENCH_PROBE("R33b", "watch-calls", Safety::Mutating,
        {
            .kind = Kind::Load,
            .frameBudget = 60,
            .description = "the engine's own calls of the round's functions since the game started, each judged by its arguments or by what it left behind: run "
                           "it after a save, a load and a paired animation",
            .atLoad =
                [] {
                    watchAll(true);
                },
        },
        watch);
}
