// Round 33b (R33b): functions and data the probe can use by itself: a script stack of its own, the types a script name stands for,
// the exe's zlib, the table of reference handles, a placed actor.

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <numbers>
#include <span>
#include <string>
#include <string_view>

#include "RE/Bethesda/BGSDefaultObjectManager.h"
#include "RE/Bethesda/BSMemStorage.h"
#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"
#include "RE/Bethesda/BSSystemFile.h"
#include "RE/Bethesda/TESCamera.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r33b_calls
{
    namespace
    {
        using d_common::className;

        // ---- script-stack

        /**
         * Counts the results a stack hands over.
         */
        class Callback : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit Callback(std::shared_ptr<std::atomic<int>> a_count)
                : _count(std::move(a_count))
            {}

            void CallQueued() override
            {}

            void CallCanceled() override
            {}

            void StartMultiDispatch() override
            {}

            void EndMultiDispatch() override
            {}

            void operator()(RE::BSScript::Variable) override
            {
                ++*_count;
            }

        private:
            std::shared_ptr<std::atomic<int>> _count;
        };

        /**
         * A function of a type that takes no argument; null when it has none.
         */
        RE::BSTSmartPointer<RE::BSScript::IFunction> plainFunction(RE::BSScript::ObjectTypeInfo& a_type)
        {
            const auto* functions = a_type.GetMemberFuncIter();
            for (std::uint32_t i = 0; i < a_type.GetNumMemberFuncs(); ++i) {
                if (functions[i].func && functions[i].func->GetParamCount() == 0 && !functions[i].func->GetIsStatic()) {
                    return functions[i].func;
                }
            }
            return {};
        }

        /**
         * Pushes a frame on an empty stack and pops it again, with what the stack's members say each time.
         */
        std::string frameWrong(RE::BSScript::Internal::VirtualMachine& a_machine, RE::BSScript::Stack& a_stack)
        {
            if (a_stack.PopFrame()) {
                return "PopFrame says true for a stack without a frame";
            }
            RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
            if (!a_machine.GetScriptObjectTypeNoLoad("Form", type) || !type) {
                return "set up: the VM has no type Form";
            }
            const auto function = plainFunction(*type);
            if (!function) {
                return "set up: Form has no function without an argument";
            }
            RE::BSScript::Variable self;
            RE::BSScrapArray<RE::BSScript::Variable> arguments;
            const auto status = a_stack.PushFrame(function, type, self, arguments);
            const auto* top = a_stack.top;
            if (status != RE::BSScript::IMemoryPagePolicy::AllocationStatus::kSucceeded || a_stack.frames != 1 || !top || top->owningFunction != function ||
                top->owningObjectType != type || top->parent != &a_stack) {
                return std::format("PushFrame gave {} and left {} frames, or a frame of another function", std::to_underlying(status), a_stack.frames);
            }
            if (!a_stack.PopFrame() || a_stack.frames != 0 || a_stack.top) {
                return std::format("PopFrame left {} frames", a_stack.frames);
            }
            return {};
        }

        Step scriptStack(Context&)
        {
            using RE::BSScript::Stack;
            auto* machine = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            const auto results = std::make_shared<std::atomic<int>>(0);
            RE::BSTSmartPointer<Stack> held;
            {
                const RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new Callback(results) };
                machine->CreateStack(Stack::StackType::kNormal, callback, {}, held);
            }
            auto* stack = held.get();
            if (!stack || stack->policy != machine->memoryPagePolicy || stack->stackType != Stack::StackType::kNormal || !stack->callback) {
                return Step::fail("CreateStack gave no stack of the VM's with the type and callback");
            }
            const auto number = stack->stackID;
            RE::BSTSmartPointer<Stack> found;
            const bool running = machine->GetStackByID(number, found) && found == held;
            found.reset();
            auto wrong = running ? frameWrong(*machine, *stack) : std::format("the VM doesn't know the new stack {}", number);
            stack->SetState(Stack::State::kFinished, *machine);
            if (wrong.empty() && (stack->state != Stack::State::kFinished || *results != 1 || stack->callback)) {
                wrong = std::format("SetState(kFinished) handed over {} results", results->load());
            }
            // the engine's own map keeps the last reference, so the engine frees the stack
            held.reset();
            machine->CleanUpStack(stack);
            if (machine->GetStackByID(number, found)) {
                found.reset();
                return Step::fail("CleanUpStack left the stack among the running ones");
            }
            return wrong.empty() ? Step::pass("a stack of the probe's own was made, got a frame, lost it, ended and is gone") : Step::fail(wrong);
        }

        // ---- script-types

        std::string typeWrong(RE::BSScript::Internal::VirtualMachine& a_machine, const char* a_name, const RE::BSScript::TypeInfo::RawType a_want)
        {
            RE::BSScript::TypeInfo type;
            const RE::BSFixedString name(a_name);
            const bool known = a_machine.linker.ConvertVariableType(name, type);
            return known && type.GetRawType() == a_want ? "" : std::format("{} gives {} with raw type {}", a_name, known, std::to_underlying(type.GetRawType()));
        }

        /**
         * What an auto property's getter and setter are made as, and that a property without either gets none.
         */
        std::string propertyWrong()
        {
            RE::BSScript::PropertyTypeInfo property{};
            property.parentObjName = "Form";
            property.propertyName = "REBench";
            property.type = RE::BSScript::TypeInfo::RawType::kInt;
            property.autoVarIndex = 0;
            RE::BSTSmartPointer<RE::BSScript::IFunction> get;
            RE::BSTSmartPointer<RE::BSScript::IFunction> set;
            property.GetGetFunction(get);
            property.GetSetFunction(set);
            if (!className(get.get()).ends_with("AutoPropGetFunction") || !className(set.get()).ends_with("AutoPropSetFunction")) {
                return std::format("an auto property's functions are a {} and a {}", className(get.get()), className(set.get()));
            }
            property.autoVarIndex = static_cast<std::uint32_t>(-1);
            RE::BSTSmartPointer<RE::BSScript::IFunction> none;
            property.GetGetFunction(none);
            property.GetSetFunction(none);
            if (none) {
                return "a property without a variable got a function";
            }
            property.getFunction = get;
            property.GetGetFunction(none);
            return none == get ? "" : "a property's own getter isn't what it gives";
        }

        Step scriptTypes(Context&)
        {
            using Raw = RE::BSScript::TypeInfo::RawType;
            auto* machine = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            const std::scoped_lock lock(machine->typeInfoLock);
            // only types the VM has linked long ago: another name would be queued to be loaded
            for (const auto& [name, want] : { std::pair{ "int", Raw::kInt },
                     std::pair{ "float", Raw::kFloat },
                     std::pair{ "string", Raw::kString },
                     std::pair{ "bool[]", Raw::kArrayBool },
                     std::pair{ "Form", Raw::kObject },
                     std::pair{ "Form[]", Raw::kArrayObject } }) {
                if (const auto wrong = typeWrong(*machine, name, want); !wrong.empty()) {
                    return Step::fail(wrong);
                }
            }
            const auto wrong = propertyWrong();
            return wrong.empty() ? Step::pass("six names give their types, and an auto property gets its two functions made") : Step::fail(wrong);
        }

        // ---- string-page

        /**
         * A storage over a block of the probe's own, with the engine's virtual functions.
         */
        struct Storage
        {
            Storage(const std::span<const char> a_text)
            {
                const auto vtable = REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMemStorage[0] }.address();
                std::memcpy(bytes.data(), &vtable, sizeof(vtable));
                get()->size = a_text.size();
                get()->buffer = reinterpret_cast<std::byte*>(const_cast<char*>(a_text.data()));
            }

            RE::BSMemStorage* get()
            {
                return reinterpret_cast<RE::BSMemStorage*>(bytes.data());
            }

            alignas(16) std::array<std::byte, sizeof(RE::BSMemStorage)> bytes{};
        };

        Step stringPage(Context&)
        {
            using Table = RE::BSScript::Internal::ReadableStringTable;
            constexpr std::string_view TEXT = "REBenchString";
            alignas(16) static std::array<std::byte, sizeof(Table::StringTableScrapPage)> memory{};
            memory.fill(std::byte{ 0x7F });
            auto* page = reinterpret_cast<Table::StringTableScrapPage*>(memory.data());
            page->curr = page->buffer;
            Storage storage(TEXT);
            Table::StringEntry entry{};
            if (!page->ReadStringIntoBuffer(*storage.get(), 7, entry) || entry.originalData != page->buffer || std::string_view(page->buffer) != "REBench" ||
                page->curr != page->buffer + 8 || !entry.convertedString.empty()) {
                return Step::fail(std::format("7 characters gave '{:.12}' and moved the page by {}", page->buffer, page->curr - page->buffer));
            }
            // more than the storage has left
            if (page->ReadStringIntoBuffer(*storage.get(), 100, entry) || entry.originalData || page->curr != page->buffer + 8) {
                return Step::fail("a read past the storage's end wasn't refused");
            }
            return Step::pass("a string of a storage of the probe's own came into the page, and one too long didn't");
        }

        // ---- zlib

        /**
         * The start of zlib's z_stream, as version 1.2.7 has it on Windows.
         */
        struct Stream
        {
            const std::uint8_t* in = nullptr; // 00
            std::uint32_t inLeft = 0; // 08
            std::uint32_t inTotal = 0; // 0C
            std::uint8_t* out = nullptr; // 10
            std::uint32_t outLeft = 0; // 18
            std::uint32_t outTotal = 0; // 1C
            const char* message = nullptr; // 20
            void* state = nullptr; // 28
            std::array<std::uint8_t, 0x28> rest{}; // 30
        };

        static_assert(sizeof(Stream) == 0x58);

        // "REBENCH" as one stored block behind zlib's two bytes of header, with its Adler-32
        constexpr std::array<std::uint8_t, 18> PACKED{ 0x78, 0x01, 0x01, 0x07, 0x00, 0xF8, 0xFF, 'R', 'E', 'B', 'E', 'N', 'C', 'H', 0x07, 0xF9, 0x01, 0xF8 };
        constexpr std::string_view UNPACKED = "REBENCH";

        std::string unpackWrong(Stream& a_stream, const std::span<const std::uint8_t> a_packed, const std::string_view a_what)
        {
            constexpr std::int32_t FINISH = 4;
            constexpr std::int32_t STREAM_END = 1;
            std::array<std::uint8_t, 32> out{};
            a_stream.in = a_packed.data();
            a_stream.inLeft = static_cast<std::uint32_t>(a_packed.size());
            a_stream.out = out.data();
            a_stream.outLeft = static_cast<std::uint32_t>(out.size());
            const auto result = RE::zlib::inflate(&a_stream, FINISH);
            const std::string_view text(reinterpret_cast<const char*>(out.data()), (std::min)(a_stream.outTotal, 32U));
            return result == STREAM_END && text == UNPACKED ? "" : std::format("{}: inflate gives {} and '{}'", a_what, result, text);
        }

        Step zlib(Context&)
        {
            namespace z = RE::zlib;
            constexpr auto SIZE = static_cast<std::int32_t>(sizeof(Stream));
            Stream stream;
            if (const auto made = z::inflateInit_(&stream, "1.2.7", SIZE); made != 0 || !stream.state) {
                return Step::fail(std::format("inflateInit_ gives {}", made));
            }
            auto wrong = unpackWrong(stream, PACKED, "after inflateInit_");
            if (const auto again = z::inflateReset(&stream); wrong.empty() && (again != 0 || stream.outTotal != 0 || stream.inTotal != 0)) {
                wrong = std::format("inflateReset gives {} and leaves {} bytes counted", again, stream.outTotal);
            }
            if (wrong.empty()) {
                wrong = unpackWrong(stream, PACKED, "after inflateReset");
            }
            if (const auto ended = z::inflateEnd(&stream); wrong.empty() && (ended != 0 || stream.state)) {
                wrong = std::format("inflateEnd gives {} and leaves the state", ended);
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            Stream bare;
            if (const auto made = z::inflateInit2_(&bare, -15, "1.2.7", SIZE); made != 0) {
                return Step::fail(std::format("inflateInit2_ gives {}", made));
            }
            // without header and checksum, which a stream with 15 bits would refuse
            wrong = unpackWrong(bare, std::span(PACKED).subspan(2, 12), "after inflateInit2_");
            z::inflateEnd(&bare);
            return wrong.empty() ? Step::pass("a block of the probe's own was unpacked three times") : Step::fail(wrong);
        }

        // ---- handle-list

        /**
         * Walks the free entries from the first to the last under the table's lock: none is in use, and with the used ones they are
         * the whole table.
         */
        Step handleList(Context& ctx)
        {
            using Manager = RE::HandleManager;
            const auto entries = Manager::GetEntries();
            const RE::BSAutoReadLock guard(Manager::GetLock());
            std::size_t used = 0;
            for (const auto& entry : entries) {
                used += entry.IsInUse() ? 1 : 0;
            }
            std::size_t free = 0;
            const auto last = Manager::GetLastFree();
            for (auto at = Manager::GetFirstFree(); at != Manager::kNoFreeEntry; at = entries[at].controlBits & Manager::kIndexMask) {
                if (at >= Manager::kEntryCount || entries[at].IsInUse() || ++free > Manager::kEntryCount) {
                    return Step::fail(std::format("the free list has {:#x} after {} entries, which isn't free", at, free));
                }
                if (at == last) {
                    break;
                }
            }
            ctx.note("entries", std::format("{} used, {} free, last {:#x}", used, free, last));
            // an entry used before its object is there would be missing from both, so the sum is exact
            return used + free == Manager::kEntryCount ? Step::pass(std::format("{} used and {} free entries are the whole table", used, free))
                                                       : Step::fail(std::format("{} used and {} free entries aren't {}", used, free, Manager::kEntryCount));
        }

        // ---- values

        Step values(Context& ctx)
        {
            const auto* keyword = RE::DefaultObjects::GetPlayerChildKeyword();
            if (keyword->formEditorID != "PlayerChildKeyword_DO") {
                return Step::fail(std::format("the default object is named {}", keyword->formEditorID.c_str()));
            }
            if (const float speed = RE::FirstPersonState::GetMaxDampedSpeed(); !common::fEqual(speed, 500.0F)) {
                ctx.note("FirstPersonState::GetMaxDampedSpeed", std::format("not judged: {}, which a mod sets; the game's own is 500", speed));
                return speed > 0.0F && speed < 10000.0F ? Step::pass("the default object has its name") : Step::fail(std::format("the first person camera's speed is {}", speed));
            }
            return Step::pass("the default object has its name, the camera's speed is 500");
        }

        // ---- player-level

        struct Placed
        {
            RE::ObjectRefHandle handle;
        };

        RE::ObjectRefHandle placeRoach(Context& ctx)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
                const auto* race = base ? base->GetFormRace() : nullptr;
                if (!race || race->formEditorID != std::string_view("RadRoachRace") || base->IsUnique() || base->IsEssential() || base->IsProtected()) {
                    continue;
                }
                auto at = player.data.location;
                at.x += std::sin(player.data.angle.z) * 300.0F;
                at.y += std::cos(player.data.angle.z) * 300.0F;
                const auto handle = f4cf::game::placeInWorld(*base, at, player.data.angle.z + std::numbers::pi_v<float>);
                if (const auto placed = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.ownRef(placed->GetFormID());
                }
                return handle;
            }
            return {};
        }

        /**
         * A health the probe gives an actor of its own is gone once its level is worked out again.
         */
        Step playerLevel(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            if (!placed.handle) {
                placed.handle = placeRoach(ctx);
                return placed.handle ? Step::next() : Step::skip("the game has no radroach to place");
            }
            const auto reference = placed.handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return Step::fail("set up: the radroach is gone");
            }
            if (!actor->currentProcess && ctx.step() < 120) {
                return Step::next();
            }
            auto& health = *RE::ActorValue::GetSingleton()->health;
            const float before = actor->GetBaseActorValue(health);
            const float other = before + 700.0F;
            actor->SetBaseActorValue(health, other);
            const float set = actor->GetBaseActorValue(health);
            actor->HandleUpdatePlayerLevel();
            const float after = actor->GetBaseActorValue(health);
            ctx.destroyRef(reference->GetFormID(), [&] {
                f4cf::game::deleteReference(*reference);
            });
            if (!common::fEqual(set, other)) {
                return Step::fail(std::format("set up: the health is {} after it was set to {}", set, other));
            }
            return common::fEqual(after, before) ? Step::pass(std::format("a health of {} went back to {}", set, after))
                                                 : Step::fail(std::format("the health was {}, set to {}, and is {} after the call", before, set, after));
        }
    }

    REBENCH_PROBE("R33b", "script-stack", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "a script stack of the probe's own: CreateStack, PushFrame and PopFrame, SetState with a callback, CleanUpStack, against the VM's own look-up and the "
                           "stack's members",
        },
        scriptStack);

    REBENCH_PROBE("R33b", "script-types", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "LinkerProcessor::ConvertVariableType for names of known types, and the functions of a property of the probe's own by RTTI",
        },
        scriptTypes);

    REBENCH_PROBE("R33b", "string-page", Safety::Mutating,
        {
            .kind = Kind::Call,
            .description = "StringTableScrapPage::ReadStringIntoBuffer on a page and a storage of the probe's own",
        },
        stringPage);

    REBENCH_PROBE("R33b", "zlib", Safety::Mutating,
        {
            .kind = Kind::Call,
            .description = "the exe's inflateInit_, inflateInit2_, inflateReset and inflateEnd on a packed text of the probe's own",
        },
        zlib);

    REBENCH_PROBE("R33b", "handle-list", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .description = "HandleManager's free list, first to last, under its lock: its entries are free, and with the used ones they are the whole table",
        },
        handleList);

    REBENCH_PROBE("R33b", "values", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .description = "the default object PlayerChildKeyword_DO by its name, and the first person camera's speed limit of 500",
        },
        values);

    REBENCH_PROBE("R33b", "player-level", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "Actor::HandleUpdatePlayerLevel on a radroach of the probe's own: a base health the probe set is gone",
        },
        playerLevel);
}
