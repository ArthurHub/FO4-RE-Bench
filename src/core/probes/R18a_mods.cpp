// Round 18a (r18a), mods: two Papyrus bindings the mods brought in that no probe reached. mods-struct-dtor runs
// BSScript::Struct's engine destructor (CL binds it privately, so the probe calls the same IDs) on a struct the VM made;
// mods-custom-event sends a CustomEvent through IVirtualMachine::SendCustomEventPacked to a receiver the engine's own
// CustomEventHandler registered, and watches the handler and the relay get the probe's sender, name and argument.

#include <Windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <string>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r18a_mods
{
    namespace
    {
        using namespace d_common;
        using RE::BSScript::Variable;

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

        // ---- R18a/mods-struct-dtor

        // vanilla on every runtime (R16a/papyrus-struct made one on VR and 1.11.240): QuestToSet (object), StageToSet (Int)
        constexpr const char* STRUCT_TYPE = "Quest#QuestStage";
        constexpr int STRUCT_TRIES = 3;

        /**
         * One try: a struct CreateStruct made, each of its variables holding a second struct, then the engine's destructor.
         * Answers why it is wrong, or nothing. The engine's Variable::Cleanup drops each reference and leaves the pointer,
         * so the probe zeroes the variables (None) and takes the type's reference back before the struct's own release.
         */
        std::optional<std::string> destroyOne(Context& ctx, RE::BSScript::IVirtualMachine& a_vm, const int a_try)
        {
            RE::BSTSmartPointer<RE::BSScript::Struct> made;
            RE::BSTSmartPointer<RE::BSScript::Struct> held;
            const RE::BSFixedString typeName(STRUCT_TYPE);
            if (!a_vm.CreateStruct(typeName, made) || !made || !made->type || !a_vm.CreateStruct(typeName, held) || !held) {
                return std::format("CreateStruct made no {}", STRUCT_TYPE);
            }
            auto* type = made->type.get();
            const auto count = type->variables.size();
            const auto ownRefs = held->QRefCount(); // the VM may hold a new struct too, so the count needn't be 1
            for (std::uint32_t i = 0; i < count; ++i) {
                made->variables[i] = held;
            }
            if (count == 0 || !made->constructed) {
                return std::format("the {} has no variable or isn't constructed", STRUCT_TYPE);
            }
            using dtor_t = void (*)(RE::BSScript::Struct*);
            static const REL::Relocation<dtor_t> dtor{ REL::RelocationID(877265, 2314957) }; // CL's private Struct::dtor
            const auto heldRefs = held->QRefCount();
            const auto typeRefs = type->QRefCount();
            dtor(made.get());
            const auto typeRefsAfter = type->QRefCount();
            const auto heldRefsAfter = held->QRefCount();
            const bool constructed = made->constructed;
            std::memset(static_cast<void*>(&made->variables[0]), 0, count * sizeof(Variable));
            type->IncRef();
            ctx.note(std::format("try {}", a_try),
                std::format("{} variables, each holding one struct: its references {} (before) {} -> {}; constructed {}; type references {} -> {}",
                    count,
                    ownRefs,
                    heldRefs,
                    heldRefsAfter,
                    constructed,
                    typeRefs,
                    typeRefsAfter));
            if (constructed || heldRefs != ownRefs + count || heldRefsAfter != ownRefs) {
                return std::string("the destructor left the struct constructed, or didn't release what each variable held");
            }
            if (typeRefsAfter + 1 != typeRefs) {
                return std::format("the type's references went {} -> {}, not one fewer", typeRefs, typeRefsAfter);
            }
            return std::nullopt;
        }

        /**
         * Struct's engine destructor on a Quest#QuestStage the VM made: what each variable held is released, the
         * constructed flag cleared, the type released once. A type reference count another thread moved in
         * between is retried, up to three times.
         */
        Step structDtorStep(Context& ctx)
        {
            const auto vm = virtualMachine();
            if (!vm) {
                return Step::fail("no VM");
            }
            std::optional<std::string> why;
            for (int attempt = 1; attempt <= STRUCT_TRIES; ++attempt) {
                why = destroyOne(ctx, *vm, attempt);
                if (!why || why->find("references") == std::string::npos) {
                    break;
                }
            }
            if (why) {
                return Step::fail(*why);
            }
            return Step::pass("the engine's destructor released what each variable held, cleared constructed and released the type once");
        }

        // ---- R18a/mods-custom-event

        constexpr const char* EVENT_NAME = "REBenchProbe_CustomEvent";
        constexpr std::int32_t EVENT_VALUE = 7357;

        using registerFn_t = void (*)(void*, const RE::BSTSmartPointer<RE::BSScript::Object>&, const RE::BSFixedString&, const RE::BSTSmartPointer<RE::BSScript::Object>&);

        /**
         * What the hooks saw of the probe's own event: they run on the calling thread, inside the probe's send, and look
         * at a call only while `sender` is the probe's.
         */
        struct EventSeen
        {
            std::atomic<const void*> sender{ nullptr };
            std::mutex lock;
            std::uint32_t handlerCalls = 0;
            std::uint32_t relayCalls = 0;
            std::string handlerWhat;
            std::string relayWhat;
            bool handlerRight = false;
            bool relayRight = false;
        };

        EventSeen& seen()
        {
            static EventSeen state;
            return state;
        }

        /**
         * A call's (sender&, name&, BSScrapArray<Variable>&) at args 1-3, judged against the probe's: whether they are
         * its sender, its event name and its one Int; a_what gets what the call had.
         */
        bool judgeEventCall(const re::WatchCall& a_call, std::string& a_what)
        {
            const auto* name = reinterpret_cast<const RE::BSFixedString*>(a_call.args[2]);
            const auto* arguments = reinterpret_cast<const RE::BSScrapArray<Variable>*>(a_call.args[3]);
            const std::string text = name && name->c_str() ? name->c_str() : "";
            std::optional<std::int32_t> value;
            if (arguments && arguments->size() == 1 && (*arguments)[0].is<std::int32_t>()) {
                value = RE::BSScript::get<std::int32_t>((*arguments)[0]);
            }
            a_what = std::format("name '{}', {} argument(s), the first {}", text, arguments ? arguments->size() : 0, value ? std::to_string(*value) : std::string("not an Int"));
            return _stricmp(text.c_str(), EVENT_NAME) == 0 && value == EVENT_VALUE;
        }

        /**
         * Keeps the first call of the probe's sender a watch sees, judged at the call while its arguments are live.
         */
        void watchEvent(re::Watch& a_watch, const bool a_relay)
        {
            a_watch.setAfter([a_relay](const re::WatchCall& a_call) {
                auto& state = seen();
                const auto* ours = state.sender.load(std::memory_order_acquire);
                const auto* sender = reinterpret_cast<const RE::BSTSmartPointer<RE::BSScript::Object>*>(a_call.args[1]);
                if (!ours || !sender || sender->get() != ours) {
                    return;
                }
                const std::scoped_lock guard{ state.lock };
                auto& calls = a_relay ? state.relayCalls : state.handlerCalls;
                if (calls++ == 0) {
                    (a_relay ? state.relayRight : state.handlerRight) = judgeEventCall(a_call, a_relay ? state.relayWhat : state.handlerWhat);
                }
            });
        }

        re::WatchSpec handlerSendSpec()
        {
            return { .binding = "GameScript::CustomEventHandler::SendCustomEvent",
                .function = addressOf(REL::RelocationID(1336264, 2250414)),
                .prologues = { "4055564156", "48896C2420", "48896C2420", "4055564156" } };
        }

        re::WatchSpec relaySpec()
        {
            return { .binding = "GameScript::Internal::CustomEventRelay::RelayEvent",
                .function = addressOf(REL::RelocationID(801646, 2250422)),
                .prologues = { "488BC448895810", "48895C2418", "48895C2418", "488BC448895810" } };
        }

        /**
         * The player's script object sends a CustomEvent of the probe's own name to itself: the engine's
         * CustomEventHandler::RegisterForCustomEvent registers it, SendCustomEventPacked sends one Int, and the handler's
         * SendCustomEvent and the relay's RelayEvent (watched) must each get that sender, name and Int; the registration is
         * removed again (UnregisterForCustomEvent). The player's scripts have no handler for it: nothing runs.
         */
        Step customEventStep(Context& ctx)
        {
            const auto vm = virtualMachine();
            auto* player = RE::PlayerCharacter::GetSingleton();
            static const REL::Relocation<void**> handlerSingleton{ REL::RelocationID(7183, 2701855) };
            void* handler = *handlerSingleton;
            if (!vm || !player) {
                return Step::fail("no VM or player");
            }
            ctx.note("handler", className(handler));
            if (className(handler) != "GameScript::CustomEventHandler") {
                return Step::fail("the custom event handler is a " + className(handler));
            }
            Variable bound;
            RE::BSScript::PackVariable(bound, static_cast<const RE::TESObjectREFR*>(player));
            if (!bound.is<RE::BSScript::Object>()) {
                return Step::fail("the player has no script object to send from");
            }
            const auto sender = RE::BSScript::get<RE::BSScript::Object>(bound);
            if (!sender) {
                return Step::fail("the player's script object is empty");
            }
            auto& handlerWatch = re::installWatch(handlerSendSpec());
            auto& relayWatch = re::installWatch(relaySpec());
            if (!handlerWatch.written() || !relayWatch.written()) {
                return Step::skip("no hook: " + (handlerWatch.written() ? relayWatch.failure() : handlerWatch.failure()));
            }
            watchEvent(handlerWatch, false);
            watchEvent(relayWatch, true);
            static const REL::Relocation<registerFn_t> registerForEvent{ REL::RelocationID(1125438, 2250411) };
            static const REL::Relocation<registerFn_t> unregisterForEvent{ REL::RelocationID(1536927, 2250412) };
            const RE::BSFixedString name(EVENT_NAME);
            auto& state = seen();
            {
                const std::scoped_lock guard{ state.lock };
                state.handlerCalls = state.relayCalls = 0;
                state.handlerRight = state.relayRight = false;
                state.handlerWhat.clear();
                state.relayWhat.clear();
            }
            registerForEvent(handler, sender, name, sender);
            RE::BSScrapArray<Variable> arguments(1);
            arguments[0] = EVENT_VALUE;
            state.sender.store(sender.get(), std::memory_order_release);
            const bool sent = vm->SendCustomEventPacked(sender, name, std::move(arguments));
            state.sender.store(nullptr, std::memory_order_release);
            unregisterForEvent(handler, sender, name, sender);

            const std::scoped_lock guard{ state.lock };
            ctx.note("SendCustomEvent", std::format("{} call(s): {}", state.handlerCalls, state.handlerWhat));
            ctx.note("RelayEvent", std::format("{} call(s): {}", state.relayCalls, state.relayWhat));
            std::string wrong;
            if (!sent) {
                wrong += " SendCustomEventPacked returned false;";
            }
            if (state.handlerCalls != 1 || !state.handlerRight) {
                wrong += " the handler's SendCustomEvent didn't get the probe's sender, name and Int once;";
            }
            if (state.relayCalls != 1 || !state.relayRight) {
                wrong += " the relay didn't get the event for the registered receiver once;";
            }
            if (!wrong.empty()) {
                return Step::fail("wrong:" + wrong);
            }
            return Step::pass("the handler and the relay got the probe's sender, event name and Int");
        }
    }

    REBENCH_PROBE("R18a", "mods-struct-dtor", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BSScript::Struct's engine destructor on a struct the VM made: what its variables hold released, constructed cleared, the type released once" },
        structDtorStep);

    REBENCH_PROBE("R18a", "mods-custom-event", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "SendCustomEventPacked to a receiver the engine registered: the handler and the relay get the sender, event name and Int (watched)" },
        customEventStep);
}
