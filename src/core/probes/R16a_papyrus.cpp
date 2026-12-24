// Round 16a (r16a), papyrus: the Papyrus VM bindings left `checked`. Structs, errors and reference counts are judged on
// objects and calls of the probe's own; the garbage collection, the cleanup pass and the empty-object writer on a save
// of the probe's own; the array-limit patch sites through the opcode handlers running a vanilla script's array add.

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r16a_papyrus
{
    namespace
    {
        using namespace d_common;
        using RE::BSScript::Variable;

        constexpr RE::TESFormID STIMPAK = 0x23736;
        constexpr std::uint32_t SAVING_FRAMES = 1800;
        constexpr int SETTLING_FRAMES = 60;

        template <class ID>
        std::uintptr_t addressOf(const ID& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        RE::BSTSmartPointer<RE::BSScript::IVirtualMachine> virtualMachine()
        {
            auto* game = RE::GameVM::GetSingleton();
            return game ? game->GetVM() : nullptr;
        }

        RE::BSScript::Internal::VirtualMachine& internalOf(RE::BSScript::IVirtualMachine& a_vm)
        {
            return static_cast<RE::BSScript::Internal::VirtualMachine&>(a_vm);
        }

        /**
         * The VM as the engine's save code passes it: its IVMSaveLoadInterface base, by address only.
         */
        const void* saveLoadInterface(RE::BSScript::IVirtualMachine& a_vm)
        {
            return static_cast<RE::BSScript::IVMSaveLoadInterface*>(std::addressof(internalOf(a_vm)));
        }

        bool isZero(const float a_value)
        {
            return std::abs(a_value) < 1e-6f;
        }

        std::optional<std::int32_t> intOf(const Variable& a_variable)
        {
            if (!a_variable.is<std::int32_t>()) {
                return std::nullopt;
            }
            return RE::BSScript::get<std::int32_t>(a_variable);
        }

        /**
         * The absolute addresses of this runtime's RVAs in a_sites (og, ng, ae, vr).
         */
        std::vector<std::uintptr_t> absoluteSites(const std::array<std::vector<std::uintptr_t>, 4>& a_sites)
        {
            std::vector<std::uintptr_t> addresses;
            const auto base = REL::Module::get().base();
            for (const auto rva : a_sites[re::runtimeIndex()]) {
                addresses.push_back(base + rva);
            }
            return addresses;
        }

        // ---- R16a/papyrus-struct: Struct::Construct watched in CreateStruct and called again; CastToString's text

        struct StructPick
        {
            std::string name;
            std::vector<std::string> names;
            std::vector<bool> isInt;
            std::vector<std::int32_t> initial;
        };

        /**
         * A linked struct type whose variables are all Ints or objects, with at least one Int, read from the VM's struct
         * map under its lock; Quest#QuestStage (vanilla) when it is there. Names by index from varNameIndexMap.
         */
        std::optional<StructPick> pickStruct(RE::BSScript::IVirtualMachine& a_vm)
        {
            using RawType = RE::BSScript::TypeInfo::RawType;
            auto& internal = internalOf(a_vm);
            const RE::BSAutoLock lock{ internal.typeInfoLock };
            std::optional<StructPick> chosen;
            for (const auto& [name, type] : internal.structTypeMap) {
                if (!type || type->linkedValid != RE::BSScript::StructTypeInfo::LinkValidState::kLinkedValid) {
                    continue;
                }
                const auto count = type->variables.size();
                if (count == 0 || count > 8) {
                    continue;
                }
                StructPick pick{ .name = name.c_str(), .names = std::vector<std::string>(count), .isInt = std::vector<bool>(count), .initial = std::vector<std::int32_t>(count) };
                bool usable = true;
                bool anyInt = false;
                for (std::uint32_t i = 0; i < count && usable; ++i) {
                    const auto& variable = type->variables[i];
                    const auto raw = variable.varType.GetRawType();
                    pick.isInt[i] = raw == RawType::kInt;
                    usable = pick.isInt[i] || raw == RawType::kObject;
                    anyInt = anyInt || pick.isInt[i];
                    pick.initial[i] = intOf(variable.initialValue).value_or(0);
                }
                for (const auto& [variableName, index] : type->varNameIndexMap) {
                    if (index < count) {
                        pick.names[index] = variableName.c_str();
                    }
                }
                usable = usable && anyInt && std::ranges::none_of(pick.names, [](const std::string& a_name) {
                    return a_name.empty();
                });
                if (!usable) {
                    continue;
                }
                if (_stricmp(pick.name.c_str(), "Quest#QuestStage") == 0) {
                    return pick;
                }
                if (!chosen) {
                    chosen = std::move(pick);
                }
            }
            return chosen;
        }

        re::WatchSpec structConstructSpec()
        {
            return { .binding = "BSScript::Struct::Construct",
                .function = addressOf(REL::RelocationID(459744, 2314964)),
                .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
        }

        Step structStep(Context& ctx)
        {
            const auto vm = virtualMachine();
            if (!vm || className(vm.get()) != "BSScript::Internal::VirtualMachine") {
                return Step::fail("the VM is a " + (vm ? className(vm.get()) : std::string("null")));
            }
            const auto pick = pickStruct(*vm);
            if (!pick) {
                return Step::fail("no linked struct type of Ints and objects in the VM's struct map");
            }
            ctx.note("type", pick->name);
            const auto spec = structConstructSpec();
            auto& watch = re::installWatch(spec);
            if (!watch.written()) {
                return Step::fail("no hook: " + watch.failure());
            }
            watch.clear();
            RE::BSTSmartPointer<RE::BSScript::Struct> made;
            if (!vm->CreateStruct(RE::BSFixedString(pick->name.c_str()), made) || !made) {
                return Step::fail("CreateStruct made no " + pick->name);
            }
            std::string wrong;
            // the engine's own call: CreateStruct constructs the new struct
            const auto calls = watch.recent();
            const bool seen = std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                return a_call.args[0] == reinterpret_cast<std::uint64_t>(made.get());
            });
            ctx.note("Construct calls in CreateStruct", std::to_string(calls.size()));
            if (!seen) {
                wrong += " CreateStruct didn't call Struct::Construct on its struct";
            }
            const auto count = pick->names.size();
            auto* variables = made->variables;
            const auto atInitial = [&] {
                for (std::size_t i = 0; i < count; ++i) {
                    if (pick->isInt[i] && intOf(variables[i]) != pick->initial[i]) {
                        return false;
                    }
                }
                return true;
            };
            if (!made->constructed || !made->valid || !atInitial()) {
                wrong += " the new struct isn't constructed with the type's initial values";
            }
            // Construct again: the Ints the probe changed go back to the type's initial values
            for (std::size_t i = 0; i < count; ++i) {
                if (pick->isInt[i]) {
                    variables[i] = static_cast<std::int32_t>(pick->initial[i] + 4321);
                }
            }
            made->Construct();
            if (!made->constructed || !made->valid || !atInitial()) {
                wrong += " Construct didn't put the initial values back";
            }
            // CastToString: "[<name> = <value>, ...]" by index; an Int prints as its number, an empty object as None
            std::string expected = "[";
            for (std::size_t i = 0; i < count; ++i) {
                if (pick->isInt[i]) {
                    variables[i] = static_cast<std::int32_t>(1000 + i);
                }
                expected += std::format("{}{} = {}", i ? ", " : "", pick->names[i], pick->isInt[i] ? std::to_string(1000 + i) : std::string("None"));
            }
            expected += "]";
            // the buffer must hold the whole text: the engine's secure CRT copy fast-fails the game on a short one
            char full[512]{};
            char handleOnly[512]{};
            made->CastToString(full, sizeof(full), false);
            made->CastToString(handleOnly, sizeof(handleOnly), true);
            ctx.note("as string", full);
            if (expected != full) {
                wrong += std::format(" CastToString '{}', expected '{}'", full, expected);
            }
            if (std::strcmp(full, handleOnly) != 0) {
                wrong += std::format(" with handleOnly '{}' (no object to shorten)", handleOnly);
            }
            return wrong.empty() ? Step::pass(std::format("CreateStruct's Construct, Construct again and CastToString on a {}", pick->name)) : Step::fail("wrong:" + wrong);
        }

        // ---- R16a/papyrus-format-error: a native call that must fail, the VM's own error text against FormatError's

        // NativeFunctionBase::Call's four FormatError calls (og 571037), og, ng, ae, vr: FormatError's start is
        // `test r9, r9; je rel32`, which a start hook can't move
        const std::array<std::vector<std::uintptr_t>, 4> FORMAT_ERROR_SITES{ { { 0x270D6C8, 0x270D7C3, 0x270D83C, 0x270D8EC },
            { 0x1FA4255, 0x1FA4366, 0x1FA43DF, 0x1FA4496 },
            { 0x2101445, 0x2101556, 0x21015CF, 0x2101686 },
            { 0x26DBDB8, 0x26DBEB3, 0x26DBF2C, 0x26DBFDC } } };

        re::WatchSpec formatErrorSpec()
        {
            return { .binding = "BSScript::FormatError", .function = addressOf(REL::RelocationID(986321, 2314742)), .sites = absoluteSites(FORMAT_ERROR_SITES) };
        }

        /**
         * Keeps the text of each LogEvent that names a_marker; the VM posts them from its own threads.
         */
        struct ErrorSink : RE::BSTEventSink<RE::BSScript::LogEvent>
        {
            std::mutex lock;
            std::string marker;
            std::vector<std::pair<std::string, RE::BSScript::ErrorLogger::Severity>> texts;

            RE::BSEventNotifyControl ProcessEvent(const RE::BSScript::LogEvent& a_event, RE::BSTEventSource<RE::BSScript::LogEvent>*) override
            {
                RE::BSFixedString text;
                a_event.errorMsg.GetErrorMsg(text);
                const std::scoped_lock guard{ lock };
                if (text.c_str() && !marker.empty() && std::string_view(text.c_str()).contains(marker)) {
                    texts.emplace_back(text.c_str(), a_event.severity);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        ErrorSink& errorSink()
        {
            static ErrorSink sink;
            return sink;
        }

        struct ErrorRun
        {
            int phase = 0;
            std::uint32_t since = 0;
            RE::BSTSmartPointer<RE::BSScript::Object> object;
        };

        std::string formatDirect(const char* a_text, const RE::BSScript::ErrorLogger::Severity a_severity, const std::uint32_t a_size = 1024)
        {
            std::vector<char> out(a_size + 1, 'x');
            RE::BSScript::FormatError(nullptr, a_text, a_severity, out.data(), a_size);
            return std::string(out.data(), strnlen(out.data(), a_size));
        }

        Step formatErrorStep(Context& ctx)
        {
            using Severity = RE::BSScript::ErrorLogger::Severity;
            auto& run = ctx.state<ErrorRun>();
            const auto vm = virtualMachine();
            if (!vm) {
                return Step::fail("no VM");
            }
            const auto spec = formatErrorSpec();
            auto& watch = re::installWatch(spec);
            auto& sink = errorSink();
            if (run.phase == 0) {
                if (!watch.written()) {
                    return Step::fail("no hook: " + watch.failure());
                }
                watch.clear();
                // the text FormatError wrote, read in the caller's buffer before the caller posts it
                keepText(watch, [](const re::WatchCall& a_call) {
                    const auto* out = reinterpret_cast<const char*>(a_call.args[3]);
                    return out ? std::string(out, strnlen(out, static_cast<std::size_t>(a_call.args[4] & 0xFFFFFFFF))) : std::string("null");
                });
                {
                    const std::scoped_lock guard{ sink.lock };
                    sink.marker = "GetPositionX";
                    sink.texts.clear();
                }
                vm->GetErrorLogger().RegisterSink(std::addressof(sink));
                // an ObjectReference script object the VM made with no handle: its native GetPositionX has no reference
                if (!vm->CreateObject(RE::BSFixedString("ObjectReference"), run.object) || !run.object) {
                    vm->GetErrorLogger().UnregisterSink(std::addressof(sink));
                    return Step::fail("the VM made no ObjectReference object");
                }
                const bool queued = vm->DispatchMethodCallPacked(run.object,
                    RE::BSFixedString("GetPositionX"),
                    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>{},
                    RE::BSScrapArray<Variable>{});
                ctx.note("call queued", queued ? "yes" : "no");
                run.phase = 1;
                run.since = ctx.frame();
                return Step::next();
            }
            std::vector<std::pair<std::string, Severity>> texts;
            {
                const std::scoped_lock guard{ sink.lock };
                texts = sink.texts;
            }
            if (texts.empty() && ctx.frame() - run.since < 300) {
                return Step::next();
            }
            vm->GetErrorLogger().UnregisterSink(std::addressof(sink));
            run.object.reset();
            const auto calls = watch.recent();
            ctx.note("FormatError calls at NativeFunctionBase::Call", std::to_string(watch.calls()));
            if (texts.empty()) {
                return watch.calls() == 0 ? Step::skip("the VM ran no failing native call for the probe in 300 frames (no FormatError call, no LogEvent)")
                                          : Step::fail("FormatError ran but the VM posted no error naming GetPositionX");
            }
            const auto& [engine, severity] = texts.front();
            ctx.note("the VM's error", engine);
            std::string wrong;
            if (severity != Severity::kError) {
                wrong += std::format(" the LogEvent's severity is {}", std::to_underlying(severity));
            }
            // the engine's own call: the text the VM posted is what FormatError wrote, with severity kError
            const bool watched = std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                return (a_call.args[2] & 0xFFFFFFFF) == static_cast<std::uint64_t>(std::to_underlying(Severity::kError)) && keptText(watch, a_call) == engine;
            });
            if (!watched) {
                wrong += " no watched FormatError call wrote the VM's text";
            }
            // the direct call: the same message and severity with no stack give the VM's text up to its stack lines
            const auto header = engine.find("\nstack:");
            const auto colon = engine.find(": ");
            if (header == std::string::npos || colon == std::string::npos || colon > header) {
                return Step::fail("the VM's error isn't '<severity>: <text>\\nstack:...': " + engine);
            }
            const auto message = engine.substr(colon + 2, header - colon - 2);
            const auto direct = formatDirect(message.c_str(), Severity::kError);
            const auto warning = formatDirect(message.c_str(), Severity::kWarning);
            const auto tiny = formatDirect(message.c_str(), Severity::kError, 4);
            ctx.note("direct, no stack", direct);
            const auto lead = engine.substr(0, header + 7);
            if (!direct.starts_with(lead) || !direct.substr(lead.size()).starts_with("\n\t")) {
                wrong += " FormatError's own text doesn't start as the VM's: " + direct;
            }
            if (warning == direct || !warning.contains(": " + message + "\nstack:")) {
                wrong += " a warning formats as the error does: " + warning;
            }
            if (!tiny.empty()) {
                wrong += " a 4-byte buffer got '" + tiny + "'";
            }
            return wrong.empty() ? Step::pass("the VM's own error text is FormatError's; a direct call with no stack gives its first line") : Step::fail("wrong:" + wrong);
        }

        // ---- R16a/papyrus-count-refs: Object::CountRefsToRef on two objects of the probe's own that hold each other,
        //      with a visited set built as the engine builds it (the variable helper og 199532 / ng 2314486)

        /**
         * BSTScrapSet<std::uint64_t>: a scrap-heap B-tree (0x20 bytes), opaque but for what the engine sets up.
         */
        struct alignas(8) ScrapSet
        {
            std::uint64_t allocator = 0; // 00 the thread's scrap heap
            std::uint32_t used = 0; // 08
            std::uint32_t order = 6; // 0C
            void* root = nullptr; // 10
            std::uint64_t unk18 = 0; // 18
        };

        static_assert(sizeof(ScrapSet) == 0x20);

        /**
         * A fresh visited set on the game thread's scrap heap, as the engine makes one, and its destruction after use.
         */
        class VisitedSet
        {
        public:
            VisitedSet()
            {
                using ctor_t = void (*)(ScrapSet*);
                using allocate_t = std::uint8_t* (*)(ScrapSet*, std::uint32_t);
                static const REL::Relocation<ctor_t> ctor{ REL::VariantID(822531, 2267964, 0x1B961B0) }; // BSTObjectArenaScrapAllocBase
                static const REL::Relocation<allocate_t> allocate{ REL::VariantID(729563, 2267967, 0x1B96220) }; // BSTObjectArenaScrapAlloc::Allocate
                ctor(&_set);
                _set.used = 0;
                _set.order = 6;
                _set.root = nullptr;
                _set.unk18 = 0;
                auto* root = allocate(&_set, 0x80);
                std::memset(root + 0x68, 0, sizeof(std::uint32_t));
                std::memset(root + 0x30, 0, sizeof(std::uint64_t));
                _set.root = root;
            }

            VisitedSet(const VisitedSet&) = delete;
            VisitedSet& operator=(const VisitedSet&) = delete;

            ~VisitedSet()
            {
                using dtor_t = void (*)(ScrapSet*);
                static const REL::Relocation<dtor_t> dtor{ REL::VariantID(17035, 2314493, 0x26C07D0) }; // BSTBTreePolicy<...ScrapSet...>::~
                dtor(&_set);
            }

            void* get()
            {
                return &_set;
            }

        private:
            ScrapSet _set;
        };

        /**
         * A linked object type with 1..16 variables, read from the VM's type map under its lock.
         */
        RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> pickObjectType(RE::BSScript::IVirtualMachine& a_vm)
        {
            auto& internal = internalOf(a_vm);
            const RE::BSAutoLock lock{ internal.typeInfoLock };
            for (const auto& [name, type] : internal.objectTypeMap) {
                if (type && type->Valid() && type->GetVariableCount() >= 1 && type->GetVariableCount() <= 16) {
                    return type;
                }
            }
            return {};
        }

        std::uint32_t countRefs(RE::BSScript::Object& a_in, const RE::BSScript::Object& a_to, const std::uint32_t a_depth)
        {
            VisitedSet visited;
            return a_in.CountRefsToRef(reinterpret_cast<std::uint64_t>(std::addressof(a_to)), visited.get(), a_depth);
        }

        Step countRefsStep(Context& ctx)
        {
            using namespace RE::BSScript;
            const auto vm = virtualMachine();
            if (!vm || className(vm.get()) != "BSScript::Internal::VirtualMachine") {
                return Step::fail("the VM is a " + (vm ? className(vm.get()) : std::string("null")));
            }
            const auto type = pickObjectType(*vm);
            if (!type) {
                return Step::fail("no linked object type with variables");
            }
            const RE::BSFixedString typeName{ type->GetName() };
            RE::BSTSmartPointer<Object> a, b, c;
            if (!vm->CreateObject(typeName, a) || !vm->CreateObject(typeName, b) || !vm->CreateObject(typeName, c) || !a || !b || !c) {
                return Step::fail(std::format("the VM made no three {} objects", type->GetName()));
            }
            ctx.note("type", std::format("{} ({} variables)", type->GetName(), type->GetVariableCount()));
            const auto empty = vm->GetObjectHandlePolicy().EmptyHandle();
            if (a->GetHandle() != empty || b->GetHandle() != empty) {
                return Step::fail("CreateObject's objects have handles");
            }
            // a and b hold each other in their first variable; c holds neither
            const Variable keptA = a->variables[0];
            const Variable keptB = b->variables[0];
            a->variables[0] = b;
            b->variables[0] = a;
            const auto bToA0 = countRefs(*b, *a, 0);
            const auto bToA1 = countRefs(*b, *a, 1);
            const auto bToA4 = countRefs(*b, *a, 4);
            const auto aToA4 = countRefs(*a, *a, 4);
            const auto cToA4 = countRefs(*c, *a, 4);
            a->variables[0] = keptA;
            b->variables[0] = keptB;
            const auto afterBreak = countRefs(*b, *a, 4);
            ctx.note("b to a at depth 0 / 1 / 4, a to itself, c to a, b to a unlinked", std::format("{} / {} / {}, {}, {}, {}", bToA0, bToA1, bToA4, aToA4, cToA4, afterBreak));
            // depth 1: b's own reference; depth 4: walked into a and back through b (a is visited then); a to itself
            // comes back once through b; c and the unlinked b hold none
            if (bToA0 != 0 || bToA1 != 1 || bToA4 != 2 || aToA4 != 1 || cToA4 != 0 || afterBreak != 0) {
                return Step::fail("CountRefsToRef's counts aren't the references the probe made");
            }
            return Step::pass("CountRefsToRef counts the references of two objects that hold each other, by depth, through the engine's visited set");
        }

        // ---- R16a/papyrus-gc-save: ForceFullGarbageCollection and ProcessArrayCleanup(0) in a save of the probe's own;
        //      SaveEmptyObject called inside the save's object writer, into a storage of the probe's own

        /**
         * A BSStorage shaped object (vtable, refcount, buf, usingStreambuffer) whose Write appends to bytes; the
         * engine's writers call nothing else when usingStreambuffer is false.
         */
        struct FakeStorage
        {
            const void* const* vtable;
            std::uint32_t refCount;
            std::uint32_t pad0C;
            void* buf;
            bool usingStreambuffer;
            std::uint8_t pad19[7];
            std::vector<std::uint8_t>* bytes;
        };

        static_assert(offsetof(FakeStorage, buf) == 0x10 && offsetof(FakeStorage, usingStreambuffer) == 0x18);

        void storageDestroy(FakeStorage*, std::uint32_t)
        {}

        std::size_t storageSize(const FakeStorage* a_self)
        {
            return a_self->bytes->size();
        }

        std::uint32_t storageSeek(const FakeStorage*, std::size_t, std::uint32_t)
        {
            return 1;
        }

        std::uint32_t storageRead(const FakeStorage*, std::size_t, std::byte*)
        {
            return 1;
        }

        std::uint32_t storageWrite(FakeStorage* a_self, const std::size_t a_size, const std::byte* a_bytes)
        {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(a_bytes);
            a_self->bytes->insert(a_self->bytes->end(), bytes, bytes + a_size);
            return 0;
        }

        const void* const STORAGE_VTABLE[6]{ reinterpret_cast<const void*>(&storageDestroy),
            reinterpret_cast<const void*>(&storageSize),
            reinterpret_cast<const void*>(&storageSize),
            reinterpret_cast<const void*>(&storageSeek),
            reinterpret_cast<const void*>(&storageRead),
            reinterpret_cast<const void*>(&storageWrite) };

        /**
         * What the save's hooks saw, written on the save's thread: the watches outlive a run, so this is static.
         */
        struct SaveSeen
        {
            std::atomic<bool> armed{ false };
            std::mutex lock;
            bool emptyCalled = false;
            bool emptyResult = false;
            const void* emptyInterface = nullptr;
            std::vector<std::uint8_t> emptyBytes;
        };

        SaveSeen& saveSeen()
        {
            static SaveSeen seen;
            return seen;
        }

        re::WatchSpec gcSpec()
        {
            return { .binding = "BSScript::Internal::VirtualMachine::ForceFullGarbageCollection",
                .function = addressOf(REL::RelocationID(1202197, 2315243)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec arrayCleanupSpec()
        {
            return { .binding = "BSScript::Internal::VirtualMachine::ProcessArrayCleanup",
                .function = addressOf(REL::RelocationID(780305, 2315239)),
                .prologues = { "48895C2410", "405355574155", "405355574155", "48895C2410" },
                .shape = re::WatchShape::ThisFloats };
        }

        // ForceFullGarbageCollection's call of ProcessArrayCleanup (budget 0), og, ng, ae, vr
        const std::array<std::uintptr_t, 4> GC_ARRAY_CLEANUP_SITE{ 0x2741734, 0x1FCA25D, 0x212744D, 0x270FE24 };

        re::WatchSpec gcArrayCleanupSpec()
        {
            return { .binding = "BSScript::Internal::VirtualMachine::ProcessArrayCleanup",
                .function = addressOf(REL::RelocationID(780305, 2315239)),
                .site = REL::Module::get().base() + GC_ARRAY_CLEANUP_SITE[re::runtimeIndex()],
                .shape = re::WatchShape::ThisFloats };
        }

        re::WatchSpec writeObjectSpec()
        {
            return { .binding = "BSScript::Internal::WriteSingleObjectFunctor::WriteObjectToDisk",
                .function = addressOf(REL::VariantID(1110868, 2315604, 0x2719B60)),
                .prologues = { "4055535657", "405553564156", "405553564156", "4055535657" } };
        }

        /**
         * The object writer's after-call: the first write of an armed run calls SaveEmptyObject with the functor's own
         * IVMSaveLoadInterface, on the save's thread while the save's string table is live.
         */
        void setWriteAfter(re::Watch& a_write)
        {
            a_write.setAfter([](const re::WatchCall& a_call) {
                auto& seen = saveSeen();
                if (!seen.armed.exchange(false)) {
                    return;
                }
                // WriteSingleObjectFunctor: +0 the storage, +0x10 the IVMSaveLoadInterface, +0x18 the VM (og, ng, vr)
                const auto* functor = reinterpret_cast<const std::uint8_t*>(a_call.args[0]);
                void* iface = nullptr;
                std::memcpy(&iface, functor + 0x10, sizeof(iface));
                std::vector<std::uint8_t> bytes;
                FakeStorage storage{ STORAGE_VTABLE, 1, 0, nullptr, false, {}, &bytes };
                const bool result =
                    iface && RE::BSScript::Object::SaveEmptyObject(*reinterpret_cast<RE::BSStorage*>(&storage), *static_cast<RE::BSScript::IVMSaveLoadInterface*>(iface));
                const std::scoped_lock guard{ seen.lock };
                seen.emptyCalled = true;
                seen.emptyResult = result;
                seen.emptyInterface = iface;
                seen.emptyBytes = std::move(bytes);
            });
        }

        /**
         * Plugin load, when the config's aLoadTimeProbes names R16a/papyrus-gc-save: writes the object writer's watch
         * where the 5 bytes before the function aren't int3 padding (1.11.240: C3 CC CC CC CC), since the framework writes
         * such a start hook only at load. Elsewhere the step writes it while running.
         */
        void gcSaveAtLoad()
        {
            const auto spec = writeObjectSpec();
            if (!spec.function) {
                return;
            }
            const auto* before = reinterpret_cast<const std::uint8_t*>(spec.function - 5);
            if (std::all_of(before, before + 5, [](const std::uint8_t a_byte) {
                    return a_byte == 0xCC;
                })) {
                return;
            }
            if (auto& watch = re::installWatch(spec, true); !watch.written()) {
                logger::warn("REBench load watch {}: {}", spec.binding, watch.failure());
            }
        }

        struct GcRun
        {
            int phase = 0;
            std::string name;
            int settled = 0;
        };

        Step gcSaveStep(Context& ctx)
        {
            auto& run = ctx.state<GcRun>();
            auto& seen = saveSeen();
            const auto vm = virtualMachine();
            if (!vm) {
                return Step::fail("no VM");
            }
            const std::vector<re::WatchSpec> specs{ gcSpec(), gcArrayCleanupSpec(), writeObjectSpec() };
            const auto watches = installAll(ctx, specs);
            if (run.phase == 0) {
                for (const auto* watch : watches) {
                    if (!watch->written() && watch->failure().contains("only at game load")) {
                        return Step::skip(
                            "this runtime takes the object writer's hook only at plugin load: name R16a/papyrus-gc-save in [Main] aLoadTimeProbes (" + watch->failure() + ")");
                    }
                    if (!watch->written()) {
                        return Step::fail("no hook: " + watch->failure());
                    }
                }
                for (auto* watch : watches) {
                    watch->clear();
                }
                {
                    const std::scoped_lock guard{ seen.lock };
                    seen.emptyCalled = false;
                    seen.emptyBytes.clear();
                }
                setWriteAfter(*watches[2]);
                seen.armed = true;
                run.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", run.name).c_str());
                run.phase = 1;
                return Step::next();
            }
            const auto* recent = RE::BGSSaveLoadManager::GetSingleton()->mostRecentSaveGame;
            run.settled = recent && std::string_view(recent).contains(run.name) ? run.settled + 1 : 0;
            if (run.settled < SETTLING_FRAMES) {
                if (ctx.frame() < SAVING_FRAMES) {
                    return Step::next();
                }
                seen.armed = false;
                ctx.destroySave(run.name, [&] {
                    RE::BGSSaveLoadManager::GetSingleton()->DeleteSaveFile(run.name.c_str());
                });
                return Step::fail(std::format("the save wasn't written, the last is {}", recent ? recent : "none"));
            }
            seen.armed = false;
            ctx.destroySave(run.name, [&] {
                RE::BGSSaveLoadManager::GetSingleton()->DeleteSaveFile(run.name.c_str());
            });
            std::vector<std::optional<std::string>> checks;
            // ForceFullGarbageCollection on the game's VM during the save
            checks.push_back(judge(ctx, specs[0], *watches[0], argIs(0, vm.get(), "the VM")));
            // ProcessArrayCleanup at FFGC's own call: budget 0, on the game's VM
            checks.push_back(judge(ctx, specs[1], *watches[1], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                if (!isZero(a_call.floats[0])) {
                    return std::format("a budget of {} from ForceFullGarbageCollection", a_call.floats[0]);
                }
                return argIs(0, vm.get(), "the VM")(a_call);
            }));
            // SaveEmptyObject: a zero flags byte, the empty string's index (2 or 4 bytes, or none in the table's third
            // mode), three zero counts, written through the save's own string table
            {
                const std::scoped_lock guard{ seen.lock };
                const auto& bytes = seen.emptyBytes;
                std::string hex;
                for (const auto byte : bytes) {
                    hex += std::format("{:02X}", byte);
                }
                ctx.note("SaveEmptyObject in the save", std::format("{} -> {} bytes {}", seen.emptyResult, bytes.size(), hex));
                if (!seen.emptyCalled) {
                    checks.emplace_back("the save wrote no object (no WriteObjectToDisk call)");
                } else if (seen.emptyInterface != saveLoadInterface(*vm)) {
                    checks.emplace_back("the object writer's IVMSaveLoadInterface isn't the VM's");
                } else {
                    const bool shaped = (bytes.size() == 13 || bytes.size() == 15 || bytes.size() == 17) && bytes[0] == 0 &&
                                        std::all_of(bytes.end() - 12, bytes.end(), [](const std::uint8_t a_byte) {
                                            return a_byte == 0;
                                        });
                    if (!seen.emptyResult || !shaped) {
                        checks.emplace_back("SaveEmptyObject didn't write a flags byte, a string index and three zero counts");
                    }
                }
            }
            if (const auto why = firstOf(checks)) {
                return Step::fail(*why);
            }
            return Step::pass("a save ran ForceFullGarbageCollection and its ProcessArrayCleanup(0) on the VM; SaveEmptyObject wrote an empty object in it");
        }

        // ---- R16a/papyrus-cleanup: ProcessArrayCleanup per frame, with an array of the probe's own let go

        Step cleanupStep(Context& ctx)
        {
            struct State
            {
                re::Watch* watch = nullptr;
                std::uint32_t since = 0;
            };

            auto& state = ctx.state<State>();
            const auto vm = virtualMachine();
            if (!vm) {
                return Step::fail("no VM");
            }
            if (ctx.step() == 0) {
                state.watch = &re::installWatch(arrayCleanupSpec());
                if (!state.watch->written()) {
                    return Step::fail("no hook: " + state.watch->failure());
                }
                state.watch->clear();
                // an array the VM keeps alone once the probe lets it go: the cleanup pass frees it
                RE::BSTSmartPointer<RE::BSScript::Array> array;
                if (!vm->CreateArray(RE::BSScript::TypeInfo(RE::BSScript::TypeInfo::RawType::kInt), 3, array) || !array) {
                    return Step::fail("the VM made no array");
                }
                state.since = ctx.frame();
                return Step::next();
            }
            if (state.watch->calls() == 0 && ctx.frame() - state.since < 240) {
                return Step::next();
            }
            const auto calls = state.watch->recent();
            ctx.note("calls", std::to_string(state.watch->calls()));
            if (calls.empty()) {
                return Step::skip("the VM ran no array cleanup in 240 frames");
            }
            for (const auto& call : calls) {
                if (call.args[0] != reinterpret_cast<std::uint64_t>(vm.get())) {
                    return Step::fail("ProcessArrayCleanup ran on something other than the game's VM");
                }
            }
            ctx.note("budget", std::format("{}", calls.back().floats[0]));
            return Step::pass("the engine runs ProcessArrayCleanup on the game's VM each frame");
        }

        // ---- R16a/papyrus-array-limits: the two patch sites, and the opcode handlers they sit in running a vanilla
        //      script's array add on references of the probe's own

        /**
         * One Papyrus limit test: the game's bytes, a mod's other limit (same instruction, other immediate) or a jump
         * out of the exe. Answers what it holds; a_wrong collects a site that is none of them.
         */
        std::string readLimit(const std::string_view a_name, const RE::HookSites::PatchSite& a_site, const std::size_t a_immediate, std::string& a_wrong)
        {
            const auto at = a_site.address();
            if (!at) {
                a_wrong += std::format("{} (absent) ", a_name);
                return "absent";
            }
            if (a_site.Verify()) {
                return "the game's own (limit 128)";
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(at);
            std::size_t same = 0;
            while (same < a_immediate && code[same] == a_site.expected[same]) {
                ++same;
            }
            if (same == a_immediate) {
                std::uint32_t limit = 0;
                std::memcpy(&limit, code + a_immediate, sizeof(limit));
                return std::format("patched by a mod: limit {}", limit);
            }
            if (code[0] == 0xE9 || code[0] == 0xE8 || (code[0] == 0xFF && code[1] == 0x25)) {
                return "redirected by a mod";
            }
            a_wrong += std::format("{} ", a_name);
            return "other bytes";
        }

        re::WatchSpec arrayAddSpec()
        {
            return { .binding = "BSScript::Internal::CodeTasklet::HandleArrayAddElements",
                .function = addressOf(REL::VariantID(1553607, 2315695, 0x2743EF0)),
                .prologues = { "488BC455488DA888FBFFFF", "488BC455488DA868FBFFFF", "488BC455488DA868FBFFFF", "488BC455488DA888FBFFFF" } };
        }

        re::WatchSpec arrayInsertSpec()
        {
            return { .binding = "BSScript::Internal::CodeTasklet::HandleArrayInsertElement",
                .function = addressOf(REL::VariantID(1311834, 2315696, 0x2744450)),
                .prologues = { "488BC455488DA868FBFFFF", "488BC455488DA858FBFFFF", "488BC455488DA858FBFFFF", "488BC455488DA868FBFFFF" } };
        }

        /**
         * What GetLinkedRefArray returned to the probe: the array's size and its first element's handle.
         */
        struct ArrayResult
        {
            std::atomic<bool> done{ false };
            std::atomic<std::int64_t> size{ -1 };
            std::atomic<std::uint64_t> firstHandle{ 0 };
        };

        class ArrayCallback : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit ArrayCallback(std::shared_ptr<ArrayResult> a_result)
                : result(std::move(a_result))
            {}

            void CallQueued() override
            {}

            void CallCanceled() override
            {
                result->done = true;
            }

            void StartMultiDispatch() override
            {}

            void EndMultiDispatch() override
            {}

            void operator()(RE::BSScript::Variable a_value) override
            {
                if (a_value.is<RE::BSScript::Array>()) {
                    if (const auto array = RE::BSScript::get<RE::BSScript::Array>(a_value)) {
                        result->size = array->elements.size();
                        if (!array->elements.empty() && array->elements[0].is<RE::BSScript::Object>()) {
                            if (const auto object = RE::BSScript::get<RE::BSScript::Object>(array->elements[0])) {
                                result->firstHandle = object->GetHandle();
                            }
                        }
                    }
                }
                result->done = true;
            }

            std::shared_ptr<ArrayResult> result;
        };

        /**
         * Counts the opcode handlers' calls in their after-calls (a watch keeps 32): every script of the session.
         */
        struct OpcodeCounts
        {
            std::atomic<std::uint32_t> adds{ 0 };
            std::atomic<std::uint32_t> inserts{ 0 };
        };

        OpcodeCounts& opcodeCounts()
        {
            static OpcodeCounts counts;
            return counts;
        }

        struct LimitRun
        {
            int phase = 0;
            std::uint32_t since = 0;
            std::uint32_t addsBefore = 0;
            std::vector<RE::ObjectRefHandle> placed;
            RE::BGSKeyword* keyword = nullptr;
            std::uint64_t secondHandle = 0;
            std::shared_ptr<ArrayResult> result = std::make_shared<ArrayResult>();
        };

        /**
         * A reference's VM handle with the base ObjectReference script bound to it (PackVariable binds one).
         */
        std::uint64_t boundHandle(RE::BSScript::IVirtualMachine& a_vm, RE::TESObjectREFR* a_reference)
        {
            Variable variable;
            RE::BSScript::PackVariable(variable, static_cast<const RE::TESObjectREFR*>(a_reference));
            auto& policy = a_vm.GetObjectHandlePolicy();
            const auto handle = policy.GetHandleForObject(static_cast<std::uint32_t>(RE::BSScript::ENUM_TYPE_ID::kObjectReference), a_reference);
            return handle == policy.EmptyHandle() ? 0 : handle;
        }

        void removePlaced(Context& ctx, LimitRun& a_run)
        {
            for (const auto& placed : a_run.placed) {
                if (const auto reference = placed.get()) {
                    if (a_run.keyword) {
                        reference->SetLinkedRef(nullptr, a_run.keyword);
                    }
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
            }
            a_run.placed.clear();
        }

        Step arrayLimitsStep(Context& ctx)
        {
            auto& run = ctx.state<LimitRun>();
            const auto vm = virtualMachine();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!vm || !player) {
                return Step::fail("no VM or player");
            }
            auto& addWatch = re::installWatch(arrayAddSpec());
            auto& insertWatch = re::installWatch(arrayInsertSpec());
            auto& counts = opcodeCounts();
            if (run.phase == 0) {
                std::string wrong;
                ctx.note("PapyrusArrayAddLimit", readLimit("PapyrusArrayAddLimit", RE::HookSites::PapyrusArrayAddLimit, 2, wrong));
                ctx.note("PapyrusArrayInsertLimit", readLimit("PapyrusArrayInsertLimit", RE::HookSites::PapyrusArrayInsertLimit, 1, wrong));
                if (!wrong.empty()) {
                    return Step::fail("neither the game's test nor a mod's: " + wrong);
                }
                if (!addWatch.written() || !insertWatch.written()) {
                    return Step::fail("no hook: " + addWatch.failure() + " " + insertWatch.failure());
                }
                addWatch.setAfter([](const re::WatchCall&) {
                    ++opcodeCounts().adds;
                });
                insertWatch.setAfter([](const re::WatchCall&) {
                    ++opcodeCounts().inserts;
                });
                const auto stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                for (int i = 0; stimpak && i < 2; ++i) {
                    auto position = player->data.location;
                    position.z += 100.0f + 20.0f * static_cast<float>(i);
                    const auto handle = f4cf::game::placeInWorld(*stimpak, position, 0.0f);
                    if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                        ctx.ownRef(reference->GetFormID());
                        run.placed.push_back(handle);
                    }
                }
                const auto& keywords = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>();
                run.keyword = keywords.empty() ? nullptr : keywords[0];
                if (run.placed.size() != 2 || !run.keyword) {
                    removePlaced(ctx, run);
                    return Step::fail("the stimpaks weren't placed, or the game has no keyword");
                }
                run.phase = 1;
                return Step::next();
            }
            if (run.phase == 1) {
                const auto first = run.placed[0].get();
                const auto second = run.placed[1].get();
                if (!first || !second) {
                    removePlaced(ctx, run);
                    return Step::fail("a placed stimpak is gone");
                }
                // the first links to the second: GetLinkedRefArray makes an empty array and adds the second to it
                first->SetLinkedRef(second.get(), run.keyword);
                const auto handle = boundHandle(*vm, first.get());
                run.secondHandle = boundHandle(*vm, second.get());
                if (!handle || !run.secondHandle) {
                    removePlaced(ctx, run);
                    return Step::fail("a stimpak has no VM handle");
                }
                Variable keywordArgument;
                RE::BSScript::PackVariable(keywordArgument, static_cast<const RE::BGSKeyword*>(run.keyword));
                RE::BSScrapArray<Variable> arguments;
                arguments.push_back(keywordArgument);
                run.addsBefore = counts.adds;
                const RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new ArrayCallback(run.result) };
                if (!vm->DispatchMethodCallPacked(handle, RE::BSFixedString("ObjectReference"), RE::BSFixedString("GetLinkedRefArray"), callback, std::move(arguments))) {
                    removePlaced(ctx, run);
                    return Step::fail("the VM didn't queue ObjectReference.GetLinkedRefArray");
                }
                run.since = ctx.frame();
                run.phase = 2;
                return Step::next();
            }
            if (!run.result->done && ctx.frame() - run.since < 300) {
                return Step::next();
            }
            removePlaced(ctx, run);
            const auto adds = counts.adds - run.addsBefore;
            ctx.note("GetLinkedRefArray: size, first is the linked ref", std::format("{}, {}", run.result->size.load(), run.result->firstHandle.load() == run.secondHandle));
            ctx.note("array adds while it ran (any script)", std::to_string(adds));
            ctx.note("array inserts in the session (any script)", std::to_string(counts.inserts.load()));
            if (!run.result->done) {
                return Step::fail("GetLinkedRefArray never returned");
            }
            if (run.result->size != 1 || run.result->firstHandle != run.secondHandle) {
                return Step::fail("GetLinkedRefArray didn't return the linked reference alone");
            }
            if (adds == 0) {
                return Step::fail("the ArrayAdd handler didn't run while the script added to its array");
            }
            return Step::pass("both limit sites hold the game's test or a mod's; the ArrayAdd handler ran the script's add");
        }
    }

    REBENCH_PROBE("R16a", "papyrus-struct", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "CreateStruct (Quest#QuestStage, else a struct of Ints and objects) calls Struct::Construct (watched) on its struct; Construct "
                           "again restores the type's initial values; CastToString gives '[name = value, ...]' from the type's names and the probe's values",
        },
        structStep);

    REBENCH_PROBE("R16a", "papyrus-format-error", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 320,
            .description = "GetPositionX dispatched on an ObjectReference object with no handle: the VM's LogEvent text is what FormatError (watched at "
                           "NativeFunctionBase::Call's calls) wrote; FormatError called with no stack gives the same first line",
        },
        formatErrorStep);

    REBENCH_PROBE("R16a", "papyrus-count-refs", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Object::CountRefsToRef on two objects of the probe's own that hold each other, with a visited set built as the engine "
                           "builds it: 0 / 1 / 2 by depth, 1 to itself, 0 for a third object and once the link is gone",
        },
        countRefsStep);

    REBENCH_PROBE("R16a", "papyrus-gc-save", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = SAVING_FRAMES + 30,
            .description = "a save of the probe's own (deleted): ForceFullGarbageCollection on the VM and its own call of ProcessArrayCleanup with budget 0, watched; "
                           "SaveEmptyObject called in the save's object writer with its IVMSaveLoadInterface, into a storage of the probe's own. Where the "
                           "writer's hook goes in only at plugin load (1.11.240), name the probe in [Main] aLoadTimeProbes",
            .atLoad = gcSaveAtLoad,
            .atLoadOptIn = true,
        },
        gcSaveStep);

    REBENCH_PROBE("R16a", "papyrus-cleanup", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 260,
            .description = "the engine calls VirtualMachine::ProcessArrayCleanup (watched at its start) on the game's VM each frame, an array of "
                           "the probe's own let go; the budget noted",
        },
        cleanupStep);

    REBENCH_PROBE("R16a", "papyrus-array-limits", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 330,
            .description = "HookSites::PapyrusArrayAddLimit / InsertLimit hold the game's test or a mod's; ObjectReference.GetLinkedRefArray on a "
                           "stimpak of the probe's own linked to a second returns [the second] while the ArrayAdd handler runs (watched); inserts counted",
        },
        arrayLimitsStep);
}
