// Round 14 (r14), part havok: Havok's tagged-data object of a struct array, the container temp and debug allocators, Havok
// Script's classes, hkTypeManager::Type and the hknp helpers. Each probe checks through something the binding doesn't
// control: RTTI, the game's vtable against the function's Address Library ID, a recording allocator the game's code calls,
// or a value Havok's own definition fixes.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::r14_havok
{
    namespace
    {
        constexpr std::size_t RECORDERS = 0x40;

        std::atomic<int> g_reached{ -1 };

        /**
         * Slot S of the recorders' vtable: notes S and returns the second argument (a hidden result place comes back).
         */
        template <std::size_t S>
        std::uint64_t recordSlot(void*, const std::uint64_t a_second, std::uint64_t, std::uint64_t)
        {
            g_reached.store(static_cast<int>(S));
            return a_second;
        }

        template <std::size_t... S>
        std::array<const void*, sizeof...(S)> makeRecorders(std::index_sequence<S...>)
        {
            return { reinterpret_cast<const void*>(&recordSlot<S>)... };
        }

        /**
         * The vtable slot a virtual call through T reaches: the call gets an object whose vtable is the recorders'.
         */
        template <class T, class F>
        int reachedSlot(F&& a_call)
        {
            static const auto table = makeRecorders(std::make_index_sequence<RECORDERS>{});

            struct alignas(16) Fake
            {
                const void* const* vtable;
                std::array<std::uint64_t, 7> rest{};
            } fake{ table.data() };

            g_reached.store(-1);
            a_call(reinterpret_cast<T*>(&fake));
            return g_reached.load();
        }

        template <class ID>
        std::uintptr_t addressOf(const ID a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        std::uintptr_t slotOf(const std::uintptr_t a_vtable, const int a_slot)
        {
            return reinterpret_cast<const std::uintptr_t*>(a_vtable)[a_slot];
        }

        std::string decoratedOf(const std::uintptr_t a_vtable)
        {
            const auto name = re::rttiName(&a_vtable);
            return name ? name->decorated : std::string("no RTTI");
        }

        /**
         * One virtual: the slot the declaration reaches must be the game's, and the game's vtable must hold the
         * function of the row's ID there. The first failure goes to a_failure.
         */
        void judgeSlot(Context& ctx, std::string& a_failure, const std::string_view a_what, const int a_reached, const int a_game, const std::uintptr_t a_vtable,
            const std::uintptr_t a_function)
        {
            const auto live = a_reached >= 0 ? slotOf(a_vtable, a_reached) : 0;
            ctx.note(std::string(a_what), std::format("slot {:#x} (the game's {:#x}): {:#x}, the ID's {:#x}", a_reached, a_game, live, a_function));
            if (!a_failure.empty()) {
                return;
            }
            if (a_reached != a_game) {
                a_failure = std::format("{} calls slot {:#x}, the game has it in {:#x}", a_what, a_reached, a_game);
            } else if (live != a_function) {
                a_failure = std::format("{}: the game's slot {:#x} holds {:#x}, not the ID's function {:#x}", a_what, a_reached, live, a_function);
            }
        }

        // ---- StructArrayImplementation::Object

        using Object = RE::StructArrayImplementation::Object;
        using Handle = RE::_hkDataObject_MemberHandle;

        Step objectSlots(Context& ctx)
        {
            const auto vtable = RE::VTABLE::StructArrayImplementation__Object[0].address();
            const auto decorated = decoratedOf(vtable);
            ctx.note("vtable", decorated);
            // the game declares Object a struct: .?AU on all four runtimes
            if (decorated != ".?AUObject@StructArrayImplementation@@") {
                return Step::fail("VTABLE::StructArrayImplementation__Object isn't the class's vtable by RTTI");
            }
            Handle* const h = nullptr;
            std::string failure;
            const auto slot = [&](const std::string_view a_what, const int a_reached, const int a_game, const auto a_id) {
                judgeSlot(ctx, failure, a_what, a_reached, a_game, vtable, addressOf(a_id));
            };
            // clang-format off
            slot("AccessByName", reachedSlot<Object>([](auto* o) { (void)o->AccessByName(""); }), 0x03, REL::VariantID(637605, 2259426, 0x18545F0));
            slot("HasMember", reachedSlot<Object>([](auto* o) { (void)o->HasMember(""); }), 0x04, REL::VariantID(1214239, 2259604, 0x1857B70));
            slot("AsArray", reachedSlot<Object>([h](auto* o) { (void)o->AsArray(h); }), 0x0A, REL::VariantID(330179, 2259431, 0x1854980));
            slot("AsString", reachedSlot<Object>([h](auto* o) { (void)o->AsString(h); }), 0x0B, REL::VariantID(1297827, 2259473, 0x18550A0));
            slot("AsInt", reachedSlot<Object>([h](auto* o) { (void)o->AsInt(h); }), 0x0C, REL::VariantID(741703, 2259444, 0x1854BD0));
            slot("AsVec", reachedSlot<Object>([h](auto* o) { (void)o->AsVec(h, 4); }), 0x0E, REL::VariantID(1377155, 2259477, 0x1855150));
            slot("AsReal", reachedSlot<Object>([h](auto* o) { (void)o->AsReal(h); }), 0x0F, REL::VariantID(1418450, 2259455, 0x1854DF0));
            slot("Assign(int64)", reachedSlot<Object>([h](auto* o) { o->Assign(h, std::int64_t{ 1 }); }), 0x10, REL::VariantID(272242, 2259492, 0x1855570));
            slot("Assign(int32)", reachedSlot<Object>([h](auto* o) { o->Assign(h, std::int32_t{ 1 }); }), 0x11, REL::VariantID(738701, 2259485, 0x1855340));
            slot("Assign(const float*, int)", reachedSlot<Object>([h](auto* o) { o->Assign(h, static_cast<const float*>(nullptr), 0); }), 0x12, REL::VariantID(631612, 2259490, 0x18554D0));
            slot("Assign(float)", reachedSlot<Object>([h](auto* o) { o->Assign(h, 1.0f); }), 0x14, REL::VariantID(1349654, 2259486, 0x1855390));
            slot("Assign(const char*)", reachedSlot<Object>([h](auto* o) { o->Assign(h, ""); }), 0x15, REL::VariantID(19452, 2259489, 0x1855480));
            slot("Assign(hkDataArrayImpl*)", reachedSlot<Object>([h](auto* o) { o->Assign(h, static_cast<RE::hkDataArrayImpl*>(nullptr)); }), 0x16, REL::VariantID(379094, 2259487, 0x18553E0));
            slot("Assign(hkDataObjectImpl*)", reachedSlot<Object>([h](auto* o) { o->Assign(h, static_cast<RE::hkDataObjectImpl*>(nullptr)); }), 0x17, REL::VariantID(990339, 2259488, 0x1855430));
            slot("Assign(const hkDataObject_Value&)", reachedSlot<Object>([h](auto* o) { o->Assign(h, RE::hkDataObject_Value{}); }), 0x18, REL::VariantID(486122, 2259482, 0x1855250));
            slot("Intern", reachedSlot<Object>([](auto* o) { const char* r = nullptr; (void)o->Intern(&r, ""); }), 0x1F, REL::VariantID(920365, 2259610, 0x1857DE0));
            slot("AsHalf", reachedSlot<Object>([h](auto* o) { (void)o->AsHalf(h); }), 0x21, REL::VariantID(50299, 2259436, 0x1854AD0));
            slot("Assign(int16)", reachedSlot<Object>([h](auto* o) { o->Assign(h, std::int16_t{ 1 }); }), 0x22, REL::VariantID(126904, 2259484, 0x18552F0));
            slot("Assign(int8)", reachedSlot<Object>([h](auto* o) { o->Assign(h, std::int8_t{ 1 }); }), 0x23, REL::VariantID(1097718, 2259483, 0x18552A0));
            // clang-format on
            if (!failure.empty()) {
                return Step::fail(failure);
            }
            return Step::pass("the 19 virtuals reach the game's slots, which hold the functions of their IDs");
        }

        // ---- a recording allocator, put in the router's places for one call

        /**
         * Notes every call and hands it on to the allocator it stands in for, so memory stays the game's.
         */
        class Recorder : public RE::hkMemoryAllocator
        {
        public:
            explicit Recorder(RE::hkMemoryAllocator* a_next)
                : next(a_next)
            {}

            void* BlockAlloc(std::int32_t a_numBytes) override
            {
                calls.push_back(std::format("BlockAlloc({:#x})", a_numBytes));
                return next ? next->BlockAlloc(a_numBytes) : nullptr;
            }

            void BlockFree(void* a_ptr, std::int32_t a_numBytes) override
            {
                calls.push_back(std::format("BlockFree({}, {:#x})", a_ptr, a_numBytes));
                frees.emplace_back(a_ptr, a_numBytes);
                if (next) {
                    next->BlockFree(a_ptr, a_numBytes);
                }
            }

            void* BufAlloc(std::int32_t& a_reqNumBytesInOut) override
            {
                calls.push_back(std::format("BufAlloc({:#x})", a_reqNumBytesInOut));
                return next ? next->BufAlloc(a_reqNumBytesInOut) : nullptr;
            }

            void BufFree(void* a_ptr, std::int32_t a_numBytes) override
            {
                calls.push_back(std::format("BufFree({}, {:#x})", a_ptr, a_numBytes));
                if (next) {
                    next->BufFree(a_ptr, a_numBytes);
                }
            }

            void* BufRealloc(void* a_old, std::int32_t a_oldNumBytes, std::int32_t& a_reqNumBytesInOut) override
            {
                calls.push_back(std::format("BufRealloc({}, {:#x}, {:#x})", a_old, a_oldNumBytes, a_reqNumBytesInOut));
                return next ? next->BufRealloc(a_old, a_oldNumBytes, a_reqNumBytesInOut) : nullptr;
            }

            void GetMemoryStatistics(MemoryStatistics& a_stats) const override
            {
                calls.push_back(std::format("GetMemoryStatistics({})", static_cast<const void*>(&a_stats)));
            }

            std::int32_t GetAllocatedSize(const void* a_obj, std::int32_t a_numBytes) const override
            {
                calls.push_back(std::format("GetAllocatedSize({}, {:#x})", a_obj, a_numBytes));
                return a_numBytes + 1;
            }

            void ResetPeakMemoryStatistics() override
            {
                calls.push_back("ResetPeakMemoryStatistics()");
            }

            RE::hkMemoryAllocator* next;
            mutable std::vector<std::string> calls;
            std::vector<std::pair<void*, std::int32_t>> frees;
        };

        /**
         * Puts a_recorder in one of the router's places while it lives.
         */
        class Swap
        {
        public:
            Swap(RE::hkMemoryAllocator*& a_place, RE::hkMemoryAllocator* a_recorder)
                : place(a_place),
                  old(a_place)
            {
                place = a_recorder;
            }

            ~Swap()
            {
                place = old;
            }

            Swap(const Swap&) = delete;
            Swap& operator=(const Swap&) = delete;

            RE::hkMemoryAllocator*& place;
            RE::hkMemoryAllocator* old;
        };

        /**
         * One container allocator: its singleton's vtable by RTTI, its slots against the IDs, and each call handed on to
         * the router's allocator at a_place with the same arguments.
         */
        template <class A>
        void checkContainer(Context& ctx, std::string& a_failure, const std::string_view a_name, const std::string_view a_decorated, RE::hkMemoryAllocator*& a_place,
            const std::array<std::uintptr_t, 7>& a_ids)
        {
            auto* const allocator = A::GetSingleton();
            const auto vtable = *reinterpret_cast<const std::uintptr_t*>(allocator);
            const auto decorated = decoratedOf(vtable);
            ctx.note(std::format("{} singleton", a_name), decorated);
            if (decorated != a_decorated) {
                a_failure = std::format("{}::GetSingleton isn't an object of the class by RTTI", a_name);
                return;
            }
            constexpr std::array<int, 7> slots{ 0x01, 0x02, 0x03, 0x04, 0x05, 0x08, 0x09 };
            for (std::size_t i = 0; i < slots.size() && a_failure.empty(); ++i) {
                if (slotOf(vtable, slots[i]) != a_ids[i]) {
                    a_failure = std::format("{}: slot {:#x} holds {:#x}, not the ID's {:#x}", a_name, slots[i], slotOf(vtable, slots[i]), a_ids[i]);
                }
            }
            if (!a_failure.empty()) {
                return;
            }
            Recorder recorder{ a_place };
            std::vector<std::string> expected;
            {
                Swap swap{ a_place, &recorder };
                auto* block = allocator->BlockAlloc(0x40);
                allocator->BlockFree(block, 0x40);
                std::int32_t size = 0x30;
                auto* buffer = allocator->BufAlloc(size);
                std::int32_t grown = 0x60;
                auto* bigger = allocator->BufRealloc(buffer, size, grown);
                allocator->BufFree(bigger, grown);
                alignas(16) std::array<std::byte, 0x100> statistics{};
                allocator->GetMemoryStatistics(*reinterpret_cast<RE::hkMemoryAllocator::MemoryStatistics*>(statistics.data()));
                const auto answered = allocator->GetAllocatedSize(block, 0x22);
                expected = { std::format("BlockAlloc({:#x})", 0x40),
                    std::format("BlockFree({}, {:#x})", block, 0x40),
                    std::format("BufAlloc({:#x})", 0x30),
                    std::format("BufRealloc({}, {:#x}, {:#x})", buffer, size, 0x60),
                    std::format("BufFree({}, {:#x})", bigger, grown),
                    std::format("GetMemoryStatistics({})", static_cast<const void*>(statistics.data())),
                    std::format("GetAllocatedSize({}, {:#x})", static_cast<const void*>(block), 0x22) };
                if (answered != 0x23) {
                    a_failure = std::format("{}::GetAllocatedSize answered {:#x}, the router's allocator {:#x}", a_name, answered, 0x23);
                }
            }
            std::string seen;
            for (const auto& call : recorder.calls) {
                seen += call + "; ";
            }
            ctx.note(std::format("{} calls", a_name), seen);
            // BufAlloc/BufRealloc of the real allocator may call BlockAlloc on itself, never through the router's place:
            // the recorder sees exactly the forwarder's calls
            if (a_failure.empty() && recorder.calls != expected) {
                a_failure = std::format("{} didn't hand its 7 calls to the router's allocator unchanged", a_name);
            }
        }

        Step containerAllocators(Context& ctx)
        {
            auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (!router) {
                return Step::skip("the thread has no hkMemoryRouter");
            }
            std::string failure;
            // the game declares both Allocators structs: .?AU on all four runtimes
            checkContainer<RE::hkContainerTempAllocator>(ctx,
                failure,
                "hkContainerTempAllocator",
                ".?AUAllocator@hkContainerTempAllocator@@",
                router->temp,
                { addressOf(REL::VariantID(1349903, 2256138, 0x158BBF0)),
                    addressOf(REL::VariantID(1084087, 2256139, 0x158BC20)),
                    addressOf(REL::VariantID(1256948, 2256140, 0x158BC60)),
                    addressOf(REL::VariantID(990575, 2256141, 0x158BC90)),
                    addressOf(REL::VariantID(1163693, 2256142, 0x158BCD0)),
                    addressOf(REL::VariantID(193197, 2256143, 0x158BD20)),
                    addressOf(REL::VariantID(1509438, 2256144, 0x158BD50)) });
            if (failure.empty()) {
                checkContainer<RE::hkContainerDebugAllocator>(ctx,
                    failure,
                    "hkContainerDebugAllocator",
                    ".?AUAllocator@hkContainerDebugAllocator@@",
                    router->debug,
                    { addressOf(REL::VariantID(431087, 2256152, 0x158BF30)),
                        addressOf(REL::VariantID(165503, 2256153, 0x158BF60)),
                        addressOf(REL::VariantID(338065, 2256154, 0x158BFA0)),
                        addressOf(REL::VariantID(72160, 2256155, 0x158BFD0)),
                        addressOf(REL::VariantID(244910, 2256156, 0x158C010)),
                        addressOf(REL::VariantID(856341, 2256157, 0x158C060)),
                        addressOf(REL::VariantID(590594, 2256158, 0x158C090)) });
            }
            if (!failure.empty()) {
                return Step::fail(failure);
            }

            // ResetPeakMemoryStatistics: each of the four places gets slot 0A once
            Recorder temp{ nullptr }, heap{ nullptr }, debug{ nullptr }, solver{ nullptr };
            {
                Swap a{ router->temp, &temp }, b{ router->heap, &heap }, c{ router->debug, &debug }, d{ router->solver, &solver };
                router->ResetPeakMemoryStatistics();
            }
            const auto once = [](const Recorder& a_recorder) {
                return a_recorder.calls == std::vector<std::string>{ "ResetPeakMemoryStatistics()" };
            };
            ctx.note("ResetPeakMemoryStatistics",
                std::format("temp {}, heap {}, debug {}, solver {} calls", temp.calls.size(), heap.calls.size(), debug.calls.size(), solver.calls.size()));
            if (!once(temp) || !once(heap) || !once(debug) || !once(solver)) {
                return Step::fail("hkMemoryRouter::ResetPeakMemoryStatistics didn't reset each of the four allocators once");
            }
            return Step::pass(
                "both singletons are their classes by RTTI, their slots hold the IDs' functions, each call reached the router's "
                "temp / debug allocator unchanged, and ResetPeakMemoryStatistics reset all four allocators");
        }

        // ---- the vtable IDs of the new classes

        Step vtableIds(Context& ctx)
        {
            int checked = 0, withoutId = 0;
            std::string problem;
            const auto entry = [&](const std::string_view a_decorated, const auto& a_ids) {
                if (!problem.empty()) {
                    return;
                }
                if (a_ids[0].id() == 0) {
                    ++withoutId;
                    return;
                }
                const auto found = decoratedOf(a_ids[0].address());
                if (found != a_decorated) {
                    problem = std::format("{}: ID {} is the vtable of {}", a_decorated, a_ids[0].id(), found);
                }
                ++checked;
            };
            namespace V = RE::VTABLE;
            entry(".?AVLuaStateOutFile@LuaPlus@hkbInternal@@", V::hkbInternal__LuaPlus__LuaStateOutFile);
            entry(".?AVChunkVisitor@hks@hkbInternal@@", V::hkbInternal__hks__ChunkVisitor);
            entry(".?AVCodeGenerator@hks@hkbInternal@@", V::hkbInternal__hks__CodeGenerator);
            entry(".?AVCompilerParseAcceptor@hks@hkbInternal@@", V::hkbInternal__hks__CompilerParseAcceptor);
            entry(".?AVCompilerStateInterface@hks@hkbInternal@@", V::hkbInternal__hks__CompilerStateInterface);
            entry(".?AVFrequencyProfiler@hks@hkbInternal@@", V::hkbInternal__hks__FrequencyProfiler);
            entry(".?AVGettableProfiler@hks@hkbInternal@@", V::hkbInternal__hks__GettableProfiler);
            entry(".?AVHeapVisualizer@hks@hkbInternal@@", V::hkbInternal__hks__HeapVisualizer);
            entry(".?AVIProfiler@hks@hkbInternal@@", V::hkbInternal__hks__IProfiler);
            entry(".?AVMemoryAllocationsByType@hks@hkbInternal@@", V::hkbInternal__hks__MemoryAllocationsByType);
            entry(".?AVPreprocessor@hks@hkbInternal@@", V::hkbInternal__hks__Preprocessor);
            entry(".?AVPreprocessorStateProxy@Preprocessor@hks@hkbInternal@@", V::hkbInternal__hks__Preprocessor__PreprocessorStateProxy);
            entry(".?AVReachableChunksAreValid@hks@hkbInternal@@", V::hkbInternal__hks__ReachableChunksAreValid);
            entry(".?AVSimpleCompilerState@hks@hkbInternal@@", V::hkbInternal__hks__SimpleCompilerState);
            entry(".?AVVisitor@hks@hkbInternal@@", V::hkbInternal__hks__Visitor);
            entry(".?AVnetTransport@hks@hkbInternal@@", V::hkbInternal__hks__netTransport);
            entry(".?AVnetTransportTCPIP@hks@hkbInternal@@", V::hkbInternal__hks__netTransportTCPIP);
            entry(".?AUAllocator@hkContainerTempAllocator@@", V::hkContainerTempAllocator__Allocator);
            entry(".?AUAllocator@hkContainerDebugAllocator@@", V::hkContainerDebugAllocator__Allocator);
            ctx.note("vtables", std::format("{} checked, {} without an ID on this runtime", checked, withoutId));
            if (!problem.empty()) {
                return Step::fail(problem);
            }
            return Step::pass(std::format("{} vtable IDs are their classes' vtables by RTTI", checked));
        }

        // ---- hkTypeManager::Type

        using Type = RE::hkTypeManager::Type;
        using SubType = Type::SubType;

        Type makeType(const SubType a_subType, Type* a_parent)
        {
            Type type{};
            type.subType = a_subType;
            type.parent = a_parent;
            type.extra.name = nullptr;
            return type;
        }

        Step typeManagerType(Context& ctx)
        {
            static constexpr char CLASS_NAME[] = "hkReBenchProbeClass";
            auto terminal = makeType(SubType::kInt, nullptr);
            auto tuple = makeType(SubType::kTuple, &terminal);
            tuple.extra.size = 3;
            auto pointer = makeType(SubType::kPointer, &tuple);
            auto named = makeType(SubType::kClass, nullptr);
            named.extra.name = CLASS_NAME;
            auto otherTerminal = makeType(SubType::kInt, nullptr);
            auto otherTuple = makeType(SubType::kTuple, &otherTerminal);
            otherTuple.extra.size = 3;
            auto real = makeType(SubType::kReal, nullptr);
            // Equals compares one node: subtype, the parent by address, and a tuple's size (all four runtimes); the
            // siblings share tuple's parent, otherTuple only matches it in content
            auto sibling = makeType(SubType::kTuple, &terminal);
            sibling.extra.size = 3;
            auto wider = makeType(SubType::kTuple, &terminal);
            wider.extra.size = 4;

            const auto text = [](const Type& a_type) {
                RE::hkStringPtr result;
                a_type.AsString(result);
                return std::string(result.c_str() ? result.c_str() : "");
            };
            const auto intText = text(terminal);
            const auto classText = text(named);
            ctx.note("AsString", std::format("int: '{}', class: '{}', pointer: '{}'", intText, classText, text(pointer)));
            if (intText != "int" || classText != std::string("class ") + CLASS_NAME) {
                return Step::fail("AsString doesn't give Havok's names: 'int' and 'class <name>'");
            }
            if (pointer.FindTerminal() != &terminal || terminal.FindTerminal() != &terminal) {
                return Step::fail("FindTerminal isn't the end of the parent chain");
            }
            if (tuple.GetTupleSize() != 3 || terminal.GetTupleSize() != -1) {
                return Step::fail(std::format("GetTupleSize: tuple {}, int {} (3 and -1 expected)", tuple.GetTupleSize(), terminal.GetTupleSize()));
            }
            if (named.GetTypeName() != CLASS_NAME || terminal.GetTypeName() != nullptr) {
                return Step::fail("GetTypeName isn't the class's name, or not null for an int");
            }
            const bool same = tuple.Equals(sibling);
            const bool otherSize = tuple.Equals(wider);
            const bool otherParent = tuple.Equals(otherTuple);
            const bool otherSubType = terminal.Equals(real);
            ctx.note("Equals",
                std::format("int[3] on the same int: {}, int[4] on it: {}, int[3] on another int: {}, int and real: {}", same, otherSize, otherParent, otherSubType));
            if (!same || otherSize || otherParent || otherSubType) {
                return Step::fail("Equals isn't true only for the same subtype, parent object and tuple size");
            }
            const auto raw = Type::CalcHash(&tuple);
            const auto hash = tuple.CalcHash();
            ctx.note("CalcHash", std::format("raw {:#x}, member {:#x}, the equal chain {:#x}", raw, hash, otherTuple.CalcHash()));
            if (hash != (raw == 0xFFFF'FFFF ? 0x7AF1F32A : raw) || hash != otherTuple.CalcHash() || hash == real.CalcHash()) {
                return Step::fail("CalcHash isn't the raw hash with -1 replaced, or equal chains hash apart");
            }
            return Step::pass(
                "AsString names int and class as Havok does; FindTerminal, GetTupleSize and GetTypeName agree with the chains "
                "the probe built; Equals compares one node with the parent by address; both CalcHashes hash by content");
        }

        // ---- hknpWorldCinfo setters

        Step worldCinfoSetters(Context& ctx)
        {
            alignas(16) std::array<std::byte, sizeof(RE::hknpWorldCinfo)> storage{};
            auto& cinfo = *reinterpret_cast<RE::hknpWorldCinfo*>(storage.data());
            cinfo.SetBroadPhaseSize(200.0f);
            const auto& box = cinfo.broadPhaseAabb;
            ctx.note("broad phase", std::format("min ({}, {}, {}), max ({}, {}, {})", box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z));
            for (const float v : { box.min.x, box.min.y, box.min.z }) {
                if (!common::fEqual(v, -100.0f)) {
                    return Step::fail("SetBroadPhaseSize(200) doesn't put the box's min at -100");
                }
            }
            for (const float v : { box.max.x, box.max.y, box.max.z }) {
                if (!common::fEqual(v, 100.0f)) {
                    return Step::fail("SetBroadPhaseSize(200) doesn't put the box's max at 100");
                }
            }
            std::string seen;
            for (int type = 1; type <= 9; ++type) {
                cinfo.solverIterations = 0;
                cinfo.SetSolverType(static_cast<RE::hknpWorldCinfo::SolverType>(type));
                const int expected = type <= 3 ? 2 : (type <= 6 ? 4 : 8);
                seen += std::format("{}: {} ({}, {}); ", type, cinfo.solverIterations, cinfo.solverTau, cinfo.solverDamp);
                if (cinfo.solverIterations != expected) {
                    ctx.note("solver types", seen);
                    return Step::fail(std::format("SetSolverType({}) gives {} iterations, not {}", type, cinfo.solverIterations, expected));
                }
            }
            cinfo.solverIterations = 77;
            cinfo.SetSolverType(RE::hknpWorldCinfo::SolverType::kInvalid);
            ctx.note("solver types", seen);
            if (cinfo.solverIterations != 77) {
                return Step::fail("SetSolverType(kInvalid) changed solverIterations");
            }
            return Step::pass("SetBroadPhaseSize centres the cube on the origin; SetSolverType's presets give 2, 4 and 8 iterations");
        }

        // ---- hknpBodyQualityLibrary::Initialize

        Step bodyQualityInitialize(Context& ctx)
        {
            alignas(16) std::array<std::byte, sizeof(RE::hknpBodyQualityLibrary)> storage{};
            auto& library = *reinterpret_cast<RE::hknpBodyQualityLibrary*>(storage.data());
            // Havok's presets (Initialize on all four runtimes): kEnableContactCaching is supported by every quality when the
            // cinfo enables it, but never by 5 and 8 to 11; quality 3 requests neighbour welding with
            // enableWeldingForDefaultObjects, quality 7 with enableWeldingForCriticalObjects
            constexpr std::uint32_t CACHING = RE::hknpBodyQuality::kEnableContactCaching;
            constexpr std::uint32_t WELDING = RE::hknpBodyQuality::kEnableNeighborWelding;
            const auto supportsCaching = [](const std::int32_t a_quality) {
                return a_quality != 5 && (a_quality < 8 || a_quality > 11);
            };
            for (const bool caching : { true, false }) {
                RE::hknpBodyQualityLibraryCinfo cinfo{};
                cinfo.unitScale = 1.0f;
                cinfo.enableContactCaching = caching;
                cinfo.enableWeldingForDefaultObjects = caching;
                cinfo.enableWeldingForCriticalObjects = !caching;
                library.Initialize(cinfo);
                ctx.note(caching ? "with caching" : "without caching",
                    std::format("quality 31: priority {}, supported {:#x}, threshold {}",
                        library.qualities[31].priority,
                        library.qualities[31].supportedFlags,
                        library.qualities[31].contactCachingRelativeMovementThreshold));
                for (std::int32_t i = 0; i < 32; ++i) {
                    const auto& quality = library.qualities[i];
                    if (quality.priority != 10 * i) {
                        return Step::fail(std::format("quality {} has priority {}, not {}", i, quality.priority, 10 * i));
                    }
                    if (((quality.supportedFlags & CACHING) != 0) != (caching && supportsCaching(i))) {
                        return Step::fail(std::format("quality {}'s supported flag 0x400 is {:#x} with enableContactCaching {}", i, quality.supportedFlags & CACHING, caching));
                    }
                }
                const bool defaultWelds = (library.qualities[3].requestedFlags & WELDING) != 0;
                const bool criticalWelds = (library.qualities[7].requestedFlags & WELDING) != 0;
                if (defaultWelds != caching || criticalWelds == caching) {
                    return Step::fail(
                        std::format("welding for default objects {}, critical {}: quality 3 requests welding {}, quality 7 {}", caching, !caching, defaultWelds, criticalWelds));
                }
            }
            return Step::pass(
                "the 32 qualities get priority 10 i; flag 0x400 follows enableContactCaching except in qualities 5 and 8 to 11, "
                "which never support it; qualities 3 and 7 request welding from the two welding flags");
        }

        // ---- hknpConstraint::Init and Destroy

        Step constraintInitDestroy(Context& ctx)
        {
            auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (!router || !router->heap) {
                return Step::skip("the thread has no hkMemoryRouter heap");
            }
            alignas(16) static std::byte dataStorage[sizeof(RE::hkpBallAndSocketConstraintData)];
            auto* data = new (dataStorage) RE::hkpBallAndSocketConstraintData();
            // a memory size makes the engine count references (it skips objects whose size is 0, i.e. static ones);
            // the count stays at 1 or more, so nothing frees the probe's storage
            auto& word = *reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::byte*>(data) + 8);
            const auto before = word;
            word = (0x70u << 16) | 1;

            RE::hknpConstraintCinfo cinfo{};
            cinfo.constraintData = data;
            cinfo.bodyIdA = 5;
            cinfo.bodyIdB = 6;
            RE::hknpConstraintId id{};
            id.value = 42;

            auto* constraint = static_cast<RE::hknpConstraint*>(router->heap->BlockAlloc(sizeof(RE::hknpConstraint)));
            std::memset(constraint, 0, sizeof(RE::hknpConstraint));
            constraint->Init(cinfo, id);
            const auto references = word & 0xFFFF;
            ctx.note("after Init",
                std::format("bodies {} / {}, data {}, id {}, immediate id {:#x}, type {}, runtime {} bytes, references {}",
                    constraint->bodyIdA,
                    constraint->bodyIdB,
                    static_cast<const void*>(constraint->constraintData),
                    constraint->constraintId,
                    constraint->immediateId,
                    constraint->constraintType,
                    constraint->runtimeSize,
                    references));
            const bool initOk = constraint->bodyIdA == 5 && constraint->bodyIdB == 6 && constraint->constraintData == data && constraint->constraintId == 42 &&
                                constraint->immediateId == 0xFFFF && constraint->constraintType == 0 && references == 2;

            Recorder recorder{ router->heap };
            const auto runtime = constraint->runtimeData;
            const auto runtimeSize = static_cast<std::int32_t>(static_cast<std::uint16_t>(constraint->runtimeSize));
            {
                Swap swap{ router->heap, &recorder };
                constraint->Destroy(1);
            }
            const auto afterRelease = word & 0xFFFF;
            word = before;
            std::string frees;
            for (const auto& [ptr, size] : recorder.frees) {
                frees += std::format("({}, {:#x}) ", ptr, size);
            }
            ctx.note("Destroy(1) frees", frees);
            ctx.note("references after Destroy", std::to_string(afterRelease));
            if (!initOk) {
                return Step::fail("Init didn't fill the bodies, data, ID, link and type, or didn't take a reference");
            }
            const bool selfFreed = !recorder.frees.empty() && recorder.frees.back() == std::pair<void*, std::int32_t>{ constraint, 0x38 };
            const bool runtimeFreed =
                reinterpret_cast<std::uintptr_t>(runtime) <= 1 || std::ranges::find(recorder.frees, std::pair<void*, std::int32_t>{ runtime, runtimeSize }) != recorder.frees.end();
            if (afterRelease != 1 || !selfFreed || !runtimeFreed) {
                return Step::fail("Destroy(1) didn't release the data, free the runtime buffer, or free the 0x38 bytes of the constraint");
            }
            return Step::pass(
                "Init fills the row and takes a reference to the data; Destroy(1) releases it, frees the runtime buffer and the "
                "constraint's 0x38 bytes through the router's heap");
        }
    }

    REBENCH_PROBE("R14", "havok-object-slots", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 3,
            .description = "StructArrayImplementation::Object's 19 declared virtuals reach the game's slots, which hold the functions of their IDs",
        },
        objectSlots);

    REBENCH_PROBE("R14", "havok-allocators", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "the container temp and debug allocators hand each call to the router's temp / debug allocator (a recorder put "
                           "there for the call); hkMemoryRouter::ResetPeakMemoryStatistics resets all four",
        },
        containerAllocators);

    REBENCH_PROBE("R14", "havok-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 3,
            .description = "the vtable IDs of Havok Script's classes and the container allocators are their classes' vtables by RTTI",
        },
        vtableIds);

    REBENCH_PROBE("R14", "havok-type-manager-type", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "hkTypeManager::Type's functions on type chains the probe builds: names, terminal, tuple size, class name, "
                           "equality and hash",
        },
        typeManagerType);

    REBENCH_PROBE("R14", "havok-world-cinfo-setters", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "hknpWorldCinfo::SetBroadPhaseSize and SetSolverType on a creation info of the probe's own",
        },
        worldCinfoSetters);

    REBENCH_PROBE("R14", "havok-body-quality-init", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "hknpBodyQualityLibrary::Initialize on a library of the probe's own: priorities 10 i, the caching flag where "
                           "Havok supports it, the two welding flags",
        },
        bodyQualityInitialize);

    REBENCH_PROBE("R14", "havok-constraint-init-destroy", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "hknpConstraint::Init fills a constraint of the probe's own from a ball-and-socket's creation info; Destroy(1) "
                           "releases the data and frees the runtime buffer and the constraint through the router's heap",
        },
        constraintInitDestroy);
}
