// What the engine's own calls change in the script machine: its stacks, its types, the tables of a save, and the calls it keeps for a
// later place of the frame.

#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "RE/Bethesda/BSScript/IVMSaveLoadInterface.h"
#include "RE/Bethesda/BSScript/Internal/CodeTasklet.h"
#include "RE/Bethesda/BSScript/Internal/ReadableStringTable.h"
#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"
#include "RE/Bethesda/BSScript/Internal/WritableStringTable.h"
#include "RE/Bethesda/BSScript/Internal/WritableTypeTable.h"
#include "RE/Bethesda/BSScript/Object.h"
#include "RE/Bethesda/BSScript/ObjectTypeInfo.h"
#include "RE/Bethesda/BSScript/Stack.h"
#include "RE/Bethesda/BSScript/StackFrame.h"
#include "RE/Bethesda/BSScript/Variable.h"
#include "RE/Bethesda/BSStorage.h"
#include "RE/Bethesda/GameScript.h"

#include "core/probes/R42_common.h"

namespace re_bench::probe::r42
{
    namespace
    {
        namespace bs = RE::BSScript;
        using bs::Internal::WritableStringTable;
        using bs::Internal::WritableTypeTable;
        using Linked = bs::ObjectTypeInfo::LinkValidState;

        const WritableStringTable* strings(bs::IVMSaveLoadInterface* a_save)
        {
            return &std::as_const(*a_save).GetWritableStringTable();
        }

        bool has(const WritableStringTable* a_table, const RE::BSFixedString& a_string)
        {
            const auto* map = a_table->stringReferenceMap.get();
            return map && map->find(a_string) != map->end();
        }

        std::uint32_t count(const WritableStringTable* a_table)
        {
            const auto* map = a_table->stringReferenceMap.get();
            return map ? static_cast<std::uint32_t>(map->size()) : 0;
        }

        /**
         * The queue of stacks that wait to go on. One thread takes from it, and any may put one in.
         */
        class Waiting
        {
        public:
            explicit Waiting(const bs::Internal::VirtualMachine* a_machine)
                : _ring(at<const std::byte>(a_machine->stacksToResume->locklessQueue, 0x800))
            {}

            /**
             * How many were taken so far.
             */
            [[nodiscard]] std::uint32_t read() const
            {
                return at<std::uint32_t>(&_ring, 0x800);
            }

            /**
             * The next stack that will be taken, null when none waits.
             */
            [[nodiscard]] const bs::Stack* first() const
            {
                const auto* const* one = at<const bs::Stack* const*>(&_ring, (read() & 0xFF) * sizeof(void*));
                return one ? *one : nullptr;
            }

        private:
            const std::byte& _ring;
        };

        /**
         * Whether the save's type table has the type and every parent of it.
         */
        bool hasTypes(const WritableTypeTable& a_table, const bs::ObjectTypeInfo* a_type)
        {
            for (const auto* type = a_type; type; type = type->parentTypeInfo.get()) {
                if (!a_table.objectTypeMap || a_table.objectTypeMap->find(type->name) == a_table.objectTypeMap->end()) {
                    return false;
                }
            }
            return true;
        }

        std::uint32_t countTypes(const WritableTypeTable& a_table)
        {
            return a_table.objectTypeMap ? static_cast<std::uint32_t>(a_table.objectTypeMap->size()) : 0;
        }

        /**
         * The number of bytes a save's tables write an index with.
         */
        std::size_t indexSize(const WritableStringTable* a_table)
        {
            return a_table->indexSize == bs::Internal::StringIndexSize::kLarge ? 4 : 2;
        }

        // ---- stacks

        Rows stackRows()
        {
            return {
                row("BSScript::Internal::VirtualMachine::AttemptFunctionCall",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        // a call from another thread's message leaves the stack to a tasklet that may run at once
                        const auto* stack = arg<bs::Stack>(a_call, 1);
                        if (!stack || !flag(a_call, 3)) {
                            return {};
                        }
                        return [stack, before = stack->frames](const Call& a_done, EffectTally& a_tally) {
                            const auto status = static_cast<std::uint32_t>(a_done.result);
                            if (status == 0) {
                                a_tally.check(stack->frames == before + 1, [&] {
                                    return std::format("0 is answered with {} frames after {}", stack->frames, before);
                                });
                                a_tally.changed();
                            } else if (status == 1) {
                                a_tally.check(stack->frames == before, [&] {
                                    return std::format("1 is answered with {} frames after {}", stack->frames, before);
                                });
                            }
                        };
                    }),
                row("BSScript::Internal::VirtualMachine::AttemptFunctionReturn",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* stack = arg<bs::Stack>(a_call, 1);
                        if (!stack) {
                            return {};
                        }
                        return [stack, before = stack->frames, pops = flag(a_call, 2)](const Call& a_done, EffectTally& a_tally) {
                            // on false the stack is finished or another thread's
                            if (!answer(a_done)) {
                                return;
                            }
                            a_tally.check(stack->frames == before - (pops ? 1 : 0), [&] {
                                return std::format("{} frames are {} after it", before, stack->frames);
                            });
                            if (pops) {
                                a_tally.changed();
                            }
                        };
                    }),
#ifdef ENABLE_FALLOUT_VR
                row("BSScript::Internal::CodeTasklet::ReturnFromFunction",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* tasklet = arg<bs::Internal::CodeTasklet>(a_call, 0);
                        const auto* stack = tasklet->stack;
                        if (!stack || !stack->top) {
                            return {};
                        }
                        return [tasklet, stack, before = stack->frames, caller = stack->top->previousFrame](const Call& a_done, EffectTally& a_tally) {
                            if (!answer(a_done)) {
                                return;
                            }
                            a_tally.check(stack->frames == before - 1 && stack->top == caller && tasklet->topFrame == caller, "the tasklet doesn't go on in the caller's frame");
                            a_tally.changed();
                        };
                    }),
#endif
                row("BSScript::Internal::VirtualMachine::PopNextStackToResume",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* taken = arg<bs::Stack*>(a_call, 1);
                        const Waiting waiting(arg<bs::Internal::VirtualMachine>(a_call, 0));
                        return [taken, waiting, before = *taken, first = waiting.first(), read = waiting.read()](const Call& a_done, EffectTally& a_tally) {
                            if (!answer(a_done)) {
                                a_tally.check(*taken == before, "false is answered with another stack");
                                return;
                            }
                            // without one in the queue it is from the overflow
                            if (first && waiting.read() == read + 1) {
                                a_tally.check(*taken == first, "the queue's first stack is taken, and another is answered");
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ---- the machine's frame

        /**
         * Whether the two queues of delayed calls change places. a_read is the offset of the pointer the calls are taken through; the one they
         * are put in through is next to it.
         */
        Start swapsQueues(const std::size_t a_read)
        {
            return [a_read](const Call& a_call) -> Judge {
                const auto* machine = arg<RE::GameVM>(a_call, 0);
                const auto place = a_read + (REL::Module::IsAE() ? 0x10 : 0);
                return [machine, place, taken = at<void*>(machine, place), put = at<void*>(machine, place + 8)](const Call&, EffectTally& a_tally) {
                    a_tally.check(taken && put && taken != put && at<void*>(machine, place) == put && at<void*>(machine, place + 8) == taken,
                        "the queues it takes calls from and puts them in didn't change places");
                    a_tally.changed();
                };
            };
        }

        Rows machineRows()
        {
            return {
                row("GameVM::DispatchPostRenderCalls", Needs::Change, swapsQueues(0x8740), re::WatchShape::ThisFloats),
                row("GameVM::DispatchRenderSafeCalls", Needs::Change, swapsQueues(0x8728), re::WatchShape::ThisFloats),
                row("GameVM::LoadGame",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(position(arg<RE::BSStorage>(a_call, 1)));
                        },
                        [](const std::size_t a_before, const std::size_t a_after, const Call&) {
                            return a_after > a_before;
                        },
                        "nothing was read from the save")),
                row("BSScript::CreateVirtualMachine", Needs::Check, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* machine = *arg<bs::Internal::VirtualMachine*>(a_done, 0);
                    a_tally.check(answer(a_done) && className(machine) == "BSScript::Internal::VirtualMachine", "it answers false or gives no script machine");
                    if (!machine) {
                        return;
                    }
                    a_tally.check(static_cast<const bs::IVMSaveLoadInterface*>(machine) == *arg<bs::IVMSaveLoadInterface*>(a_done, 1) &&
                                      static_cast<const bs::IVMDebugInterface*>(machine) == *arg<bs::IVMDebugInterface*>(a_done, 2),
                        "the two interfaces aren't the new machine's");
                    a_tally.check(machine->errorLogger == arg<bs::ErrorLogger>(a_done, 3) && machine->memoryPagePolicy == arg<bs::IMemoryPagePolicy>(a_done, 4) &&
                                      machine->handlePolicy == arg<bs::IObjectHandlePolicy>(a_done, 5) && machine->objectBindPolicy == arg<bs::ObjectBindPolicy>(a_done, 6) &&
                                      machine->clientVM == arg<bs::IClientVM>(a_done, 7),
                        "the machine keeps other parts than it was given");
                })),
            };
        }

        // ---- types

        Rows typeRows()
        {
            return {
                row("BSScript::ObjectTypeInfo::Clear",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* type = arg<bs::ObjectTypeInfo>(a_call, 0);
                        const bool linked = type->linkedValid != Linked::kNotLinked;
                        return [type, linked, reload = flag(a_call, 1)](const Call&, EffectTally& a_tally) {
                            a_tally.check(type->linkedValid == Linked::kNotLinked && type->GetNumVariables() == 0 && type->GetNumProperties() == 0 &&
                                              type->GetNumGlobalFuncs() == 0 && type->GetNumMemberFuncs() == 0 && type->GetNumNamedStates() == 0,
                                "the type still counts variables, properties, functions or states");
                            a_tally.check(reload || (type->name.empty() && !type->parentTypeInfo), "a type cleared for good keeps its name or its parent");
                            if (linked) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSScript::ObjectTypeInfo::CopyFromLinkedData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* type = arg<bs::ObjectTypeInfo>(a_call, 0);
                        const bool linked = type->linkedValid == Linked::kLinkedValid || type->linkedValid == Linked::kLinkedInvalid;
                        // the linker's lists of variables and properties: a pair of room and free places each
                        const auto* from = arg<void>(a_call, 1);
                        const std::uint32_t variables = at<std::uint32_t>(from, 0x54) - at<std::uint32_t>(from, 0x58);
                        const std::uint32_t properties = at<std::uint32_t>(from, 0x114) - at<std::uint32_t>(from, 0x118);
                        return [type, linked, variables, properties, before = type->data](const Call& a_done, EffectTally& a_tally) {
                            const bool now = type->linkedValid == Linked::kLinkedValid || type->linkedValid == Linked::kLinkedInvalid;
                            a_tally.check(now, "the type isn't linked after it");
                            a_tally.check(!linked || (!answer(a_done) && type->data == before), "a type that was linked already got other data, or true is answered");
                            const auto parts = type->GetNumVariables() + type->GetNumProperties() + type->GetNumGlobalFuncs() + type->GetNumMemberFuncs();
                            a_tally.check(linked || parts == 0 || type->data, "the type counts parts and has no data");
                            if (!linked && parts != 0) {
                                a_tally.check(type->GetNumVariables() == variables && type->GetNumProperties() == properties, [&] {
                                    return std::format("{} variables and {} properties of the linker are {} and {}",
                                        variables,
                                        properties,
                                        type->GetNumVariables(),
                                        type->GetNumProperties());
                                });
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ---- a save

        Rows tableRows()
        {
            return {
                row("BSScript::Internal::VirtualMachine::PreSave",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* save = static_cast<bs::IVMSaveLoadInterface*>(arg<bs::Internal::VirtualMachine>(a_call, 0));
                        return [save](const Call&, EffectTally& a_tally) {
                            const auto* table = strings(save);
                            const auto& types = std::as_const(*save).GetWritableTypeTable();
                            a_tally.check(count(table) > 100 && countTypes(types) > 10, [&] {
                                return std::format("the save's tables have {} strings and {} types", count(table), countTypes(types));
                            });
                            if (!types.objectTypeMap) {
                                return;
                            }
                            std::uint32_t missing = 0;
                            for (const auto& [name, type] : *types.objectTypeMap) {
                                missing += has(table, name) && hasTypes(types, type.get()) ? 0 : 1;
                            }
                            a_tally.check(missing == 0, [&] {
                                return std::format("{} types of the save have no name or no parent in its tables", missing);
                            });
                            a_tally.changed();
                        };
                    }),
                row("BSScript::Internal::WritableStringTable::AddToStringTable",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* table = arg<WritableStringTable>(a_call, 0);
                        const auto* string = arg<RE::BSFixedString>(a_call, 1);
                        return [table, string, known = has(table, *string), before = count(table)](const Call&, EffectTally& a_tally) {
                            const bool now = has(table, *string);
                            a_tally.check(now && count(table) == before + (known ? 0 : 1), "the string isn't in the table once");
                            if (!known && now) {
                                const auto index = table->stringReferenceMap->find(*string)->second;
                                a_tally.check(index == before, [&] {
                                    return std::format("the string number {} got the index {}", before, index);
                                });
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSScript::Internal::WritableStringTable::Write",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* table = arg<WritableStringTable>(a_call, 0);
                        const auto* storage = arg<RE::BSStorage>(a_call, 1);
                        if (!table->stringReferenceMap) {
                            return {};
                        }
                        return [table, storage, before = position(storage)](const Call& a_done, EffectTally& a_tally) {
                            const auto written = position(storage) - before;
                            std::size_t letters = 0;
                            for (const auto& [string, index] : *table->stringReferenceMap) {
                                letters += string.length();
                            }
                            // the count takes as much as an index, and each string has its length before it
                            const auto wanted = indexSize(table) + count(table) * sizeof(std::uint16_t) + letters;
                            a_tally.check(answer(a_done) && written == wanted, [&] {
                                return std::format("{} bytes were written, not {}, for {} strings of {} letters", written, wanted, count(table), letters);
                            });
                            if (letters > 0) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSScript::Internal::WritableStringTable::WriteString",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* table = arg<WritableStringTable>(a_call, 0);
                        const auto* storage = arg<RE::BSStorage>(a_call, 1);
                        const auto* string = arg<RE::BSFixedString>(a_call, 2);
                        return [table, storage, string, before = position(storage)](const Call& a_done, EffectTally& a_tally) {
                            const auto written = position(storage) - before;
                            const auto size = indexSize(table);
                            const bool known = has(table, *string);
                            a_tally.check(answer(a_done) == known, "the answer isn't whether the table has the string");
                            a_tally.check(written == (known ? size : 0), [&] {
                                return std::format("{} bytes were written for an index of {}", written, size);
                            });
                            const auto* buffer = storage->buf;
                            if (!known || written != size || !storage->usingStreambuffer || !buffer) {
                                return;
                            }
                            const auto* index = static_cast<const std::byte*>(buffer->ptrCur) - size;
                            const auto number = size == 4 ? readAt<std::uint32_t>(index, 0) : readAt<std::uint16_t>(index, 0);
                            const auto wanted = table->stringReferenceMap->find(*string)->second;
                            a_tally.check(number == wanted, [&] {
                                return std::format("the index {} was written for the string number {}", number, wanted);
                            });
                            a_tally.changed();
                        };
                    }),
                row("BSScript::Internal::WritableTypeTable::AddToTypeTable",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* table = arg<WritableTypeTable>(a_call, 0);
                        const auto* type = *arg<bs::ObjectTypeInfo*>(a_call, 1);
                        auto* save = arg<bs::IVMSaveLoadInterface>(a_call, 2);
                        if (!type) {
                            return {};
                        }
                        return [table, type, save, known = hasTypes(*table, type)](const Call&, EffectTally& a_tally) {
                            a_tally.check(hasTypes(*table, type) && has(strings(save), type->name), "the type, a parent or its name isn't in the save's tables");
                            if (!known) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        Rows objectRows()
        {
            return {
                row("BSScript::Object::PreSave",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* object = arg<bs::Object>(a_call, 0);
                        auto* save = arg<bs::IVMSaveLoadInterface>(a_call, 1);
                        const auto known = count(strings(save)) + countTypes(std::as_const(*save).GetWritableTypeTable());
                        return [object, save, known](const Call&, EffectTally& a_tally) {
                            const auto& types = std::as_const(*save).GetWritableTypeTable();
                            a_tally.check(has(strings(save), object->currentState) && hasTypes(types, object->type.get()), "the object's state or type isn't in the save's tables");
                            if (count(strings(save)) + countTypes(types) != known) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSScript::Variable::PreSave",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* variable = arg<bs::Variable>(a_call, 0);
                        auto* save = arg<bs::IVMSaveLoadInterface>(a_call, 1);
                        if (!variable->is<RE::BSFixedString>()) {
                            return {};
                        }
                        // a string that isn't there is saved as the engine's own empty one
                        static REL::Relocation<RE::BSFixedString*> nothing{ REL::RelocationID(92612, 2712206) };
                        const auto string = at<const void*>(variable, 8) ? bs::get<RE::BSFixedString>(*variable) : *nothing;
                        return [save, string, known = has(strings(save), string)](const Call&, EffectTally& a_tally) {
                            a_tally.check(has(strings(save), string), "the variable's string isn't in the save's table");
                            if (!known) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSScript::Object::SaveObject",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* object = arg<bs::Object>(a_call, 0);
                        const auto* storage = arg<RE::BSStorage>(a_call, 1);
                        auto* save = arg<bs::IVMSaveLoadInterface>(a_call, 2);
                        return [object, storage, save, before = position(storage)](const Call& a_done, EffectTally& a_tally) {
                            if (!answer(a_done)) {
                                return;
                            }
                            // the flags, the state's name, and at least a byte for each variable
                            const auto written = position(storage) - before;
                            const auto variables = object->IsConstructed() && object->type ? object->type->GetVariableCount() : 0;
                            a_tally.check(written >= 1 + indexSize(strings(save)) + variables, [&] {
                                return std::format("{} bytes were written for an object of {} variables", written, variables);
                            });
                            const auto* buffer = storage->buf;
                            if (!storage->usingStreambuffer || !buffer) {
                                return;
                            }
                            // a buffer that was emptied on the way has the object's start no more
                            const auto* end = static_cast<const std::byte*>(buffer->ptrCur);
                            const auto* start = at<const std::byte*>(buffer, 8);
                            if (static_cast<std::size_t>(end - start) < written) {
                                return;
                            }
                            const auto flags = readAt<std::uint8_t>(end - written, 0);
                            a_tally.check(((flags & 1) != 0) == object->IsConstructed() && ((flags & 8) != 0) == object->IsInitialized() && ((flags & 2) != 0) == object->IsValid(),
                                [&] {
                                    return std::format("the flags {:#x} aren't the object's", flags);
                                });
                            a_tally.changed();
                        };
                    }),
                row("BSScript::Object::LoadObject",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* object = arg<bs::Object>(a_call, 0);
                        const auto* storage = arg<RE::BSStorage>(a_call, 1);
                        return [object, storage, before = position(storage)](const Call& a_done, EffectTally& a_tally) {
                            if (!answer(a_done)) {
                                return;
                            }
                            // the flags, a name's index and a count at least
                            a_tally.check(position(storage) >= before + 7, "true is answered and less was read than an object takes");
                            if (object) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all(together(stackRows, machineRows, typeRows, tableRows, objectRows));
            return all;
        }

        REBENCH_PROBE("R42", "script-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls change in script stacks, types and the tables of a save: run it after a minute of play, a save and a load",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& a_ctx) -> Step {
                return watches().judge(a_ctx);
            });
    }
}
