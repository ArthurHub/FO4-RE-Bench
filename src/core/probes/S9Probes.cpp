// Slice S9: the Papyrus registries and the F4SE interface. The bench has no scripts of its own, so an event goes to the
// base ObjectReference script the VM binds to references the probe places: its empty events run, and the VM calls the
// probe's stack callback once per delivered event, which counts them.

#include <atomic>
#include "F4SE/RegistrationMap.h"
#include "F4SE/RegistrationMapUnique.h"
#include "F4SE/RegistrationSet.h"
#include "F4SE/RegistrationSetUnique.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr RE::TESFormID STIMPAK = 0x23736;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        RE::BSTSmartPointer<RE::BSScript::IVirtualMachine> virtualMachine()
        {
            const auto game = RE::GameVM::GetSingleton();
            return game ? game->GetVM() : nullptr;
        }

        /**
         * A stack callback that counts the event calls the VM finished: it calls operator() when each returns.
         */
        class CountingCallback : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit CountingCallback(std::shared_ptr<std::atomic<int>> a_count)
                : count(std::move(a_count))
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
                ++*count;
            }

            std::shared_ptr<std::atomic<int>> count;
        };

        /**
         * The game's persist count of a VM handle, read from GameScript::HandlePolicy's own map; -1 when the policy isn't
         * the game's.
         */
        int persistCount(RE::BSScript::IVirtualMachine& vm, const RE::VMHandle handle)
        {
            auto& policy = vm.GetObjectHandlePolicy();
            if (className(&policy) != "GameScript::HandlePolicy") {
                return -1;
            }
            const auto& counts = static_cast<RE::GameScript::HandlePolicy&>(policy).persistRefCount;
            const auto it = counts.find(handle);
            return it == counts.end() ? 0 : static_cast<int>(it->second);
        }

        /**
         * A reference's VM handle, with the base ObjectReference script bound to it (PackVariable binds one when it has
         * none), so events sent to the handle run that script's empty events.
         */
        RE::VMHandle boundHandle(RE::BSScript::IVirtualMachine& vm, RE::TESObjectREFR* reference)
        {
            RE::BSScript::Variable variable;
            RE::BSScript::PackVariable(variable, static_cast<const RE::TESObjectREFR*>(reference));
            auto& policy = vm.GetObjectHandlePolicy();
            const auto handle = policy.GetHandleForObject(RE::BSScript::ENUM_TYPE_ID::kObjectReference, reference);
            return handle == policy.EmptyHandle() ? 0 : handle;
        }

        /**
         * F4SE's serialization interface over a byte buffer, for a Save / Load round trip: handles and form IDs map to
         * themselves.
         */
        struct FakeSerialization
        {
            static inline std::vector<std::uint8_t> buffer;
            static inline std::size_t readAt = 0;

            static bool writeData(const void* data, std::uint32_t length)
            {
                const auto bytes = static_cast<const std::uint8_t*>(data);
                buffer.insert(buffer.end(), bytes, bytes + length);
                return true;
            }

            static std::uint32_t readData(void* data, std::uint32_t length)
            {
                const auto count = static_cast<std::uint32_t>(std::min<std::size_t>(length, buffer.size() - readAt));
                std::memcpy(data, buffer.data() + readAt, count);
                readAt += count;
                return count;
            }

            static bool openRecord(std::uint32_t, std::uint32_t)
            {
                return true;
            }

            static bool resolveHandle(std::uint64_t handle, std::uint64_t* out)
            {
                *out = handle;
                return true;
            }

            static bool resolveFormID(std::uint32_t formID, std::uint32_t* out)
            {
                *out = formID;
                return true;
            }

            static const F4SE::SerializationInterface* get()
            {
                static const F4SE::detail::F4SESerializationInterface table{
                    .version = 1,
                    .OpenRecord = openRecord,
                    .WriteRecordData = writeData,
                    .ReadRecordData = readData,
                    .ResolveHandle = resolveHandle,
                    .ResolveFormID = resolveFormID,
                };
                buffer.clear();
                readAt = 0;
                return reinterpret_cast<const F4SE::SerializationInterface*>(&table);
            }
        };

        /**
         * The smallest filter a RegistrationMapUnique takes: ordered, and saved by its own Save / Load.
         */
        struct KeyFilter
        {
            std::uint32_t key = 0;

            bool operator<(const KeyFilter& a_rhs) const
            {
                return key < a_rhs.key;
            }

            bool Save(const F4SE::SerializationInterface* a_intfc) const
            {
                return a_intfc->WriteRecordData(key);
            }

            bool Load(const F4SE::SerializationInterface* a_intfc)
            {
                return a_intfc->ReadRecordData(key) == sizeof(key);
            }
        };

        /**
         * A string-filtered map that shows what it holds, for the Load check.
         */
        struct LoadedMap : F4SE::RegistrationMap<std::string, float>
        {
            using RegistrationMap::RegistrationMap;

            [[nodiscard]] const auto& registrations() const
            {
                return _regs;
            }
        };

        Step typeIDs()
        {
            const auto vm = virtualMachine();
            if (!vm) {
                return Step::fail("no VM");
            }
            using namespace RE::BSScript;
            const std::pair<ENUM_TYPE_ID, std::string_view> sample[] = {
                { kForm, "Form" },
                { kKeyword, "Keyword" },
                { kWeapon, "Weapon" },
                { kActorBase, "ActorBase" },
                { kObjectReference, "ObjectReference" },
                { kActor, "Actor" },
                { kQuest, "Quest" },
                { kActorValue, "ActorValue" },
                { kAlias, "Alias" },
                { kReferenceAlias, "ReferenceAlias" },
                { kLocationAlias, "LocationAlias" },
                { kActiveMagicEffect, "ActiveMagicEffect" },
                { kInputEnableLayer, "InputEnableLayer" },
                { kRefCollectionAlias, "RefCollectionAlias" },
                { kInstanceNamingRules, "InstanceNamingRules" },
                { kSoundCategorySnapshot, "SoundCategorySnapshot" },
                { kMatSwap, "MatSwap" },
            };
            std::string wrong;
            for (const auto& [id, name] : sample) {
                RE::BSTSmartPointer<ObjectTypeInfo> type;
                std::uint32_t back = 0;
                const bool found = vm->GetScriptObjectType(id, type) && type;
                // the VM keeps the name as it was first interned (F4SE's MatSwap is "matswap"): compare without case
                if (!found || _stricmp(type->GetName(), name.data()) != 0) {
                    wrong += std::format(" {}={}", static_cast<std::uint32_t>(id), found ? type->GetName() : "none");
                } else if (!vm->GetTypeIDForScriptObject(RE::BSFixedString(name), back) || back != id) {
                    wrong += std::format(" {}<-{}", name, back);
                }
            }
            return wrong.empty() ? Step::pass(std::format("{} type IDs name their type, both ways", std::size(sample))) : Step::fail("wrong:" + wrong);
        }

        Step zeroArguments()
        {
            RE::BSScrapArray<RE::BSScript::Variable> arguments(3);
            arguments[0] = static_cast<std::int32_t>(7);
            arguments[1] = RE::BSFixedString("S9 zero");
            arguments[2] = true;
            const bool result = RE::BSScript::ZeroFunctionArguments(arguments);
            if (!result || !arguments.empty()) {
                return Step::fail(std::format("returned {}, {} arguments left", result, arguments.size()));
            }
            return Step::pass("three arguments cleared, true returned");
        }

        Step arrayConstructor()
        {
            using RE::BSScript::TypeInfo;
            const RE::BSTSmartPointer<RE::BSScript::Array> numbers{ new RE::BSScript::Array(TypeInfo(TypeInfo::RawType::kInt), 4) };
            // type() is the array's own type (Int[]), elementType its elements'
            if (numbers->size() != 4 || numbers->elementType.GetRawType() != TypeInfo::RawType::kInt || numbers->type() != TypeInfo::RawType::kArrayInt) {
                return Step::fail(std::format("{} elements of type {}, array type {}",
                    numbers->size(),
                    std::to_underlying(numbers->elementType.GetRawType()),
                    std::to_underlying(numbers->type())));
            }
            for (auto& element : *numbers) {
                if (!element.is<std::int32_t>() || RE::BSScript::get<std::int32_t>(element) != 0) {
                    return Step::fail("an element isn't an Int 0");
                }
            }
            // the VM's own array of the same type agrees on what each element is
            const auto vm = virtualMachine();
            RE::BSTSmartPointer<RE::BSScript::Array> theirs;
            if (!vm || !vm->CreateArray(TypeInfo(TypeInfo::RawType::kInt), 4, theirs) || !theirs) {
                return Step::fail("the VM made no array");
            }
            if (theirs->size() != numbers->size() || theirs->type() != numbers->type()) {
                return Step::fail("the VM's array differs");
            }
            return Step::pass("4 Int elements, like the VM's own array");
        }

        Step linker()
        {
            const auto vm = virtualMachine();
            if (!vm || className(vm.get()) != "BSScript::Internal::VirtualMachine") {
                return Step::fail("the VM is a " + className(vm.get()));
            }
            const auto& internal = static_cast<const RE::BSScript::Internal::VirtualMachine&>(*vm);
            const auto& linker = internal.linker;
            if (className(&linker) != "BSScript::LinkerProcessor") {
                return Step::fail("VirtualMachine::linker is a " + className(&linker));
            }
            if (static_cast<const void*>(linker.virtualMachine) != static_cast<const void*>(&internal)) {
                return Step::fail("the linker's VM isn't the VM");
            }
            // +0x28 is the force-reload bool ReloadType sets around Process (declared unk28, a char*, for now)
            const auto raw = *reinterpret_cast<const std::uint8_t*>(&linker.unk28);
            if (raw > 1) {
                return Step::fail(std::format("forceReload holds {}", raw));
            }
            return Step::pass(std::format("the VM's own linker, forceReload {}", raw));
        }

        Step f4seInterface()
        {
            const auto version = F4SE::GetF4SEVersion();
            const auto folder = F4SE::GetSaveFolderName();
            const auto directory = F4SE::log::log_directory();
            if (!directory || !std::filesystem::exists(*directory)) {
                return Step::fail(std::format("no folder My Games/{}/F4SE", folder));
            }
            // F4SEVR 0.6.21's interface has no GetPluginInfo: the accessor is left empty there, not read past its end
            const auto info = F4SE::GetPluginInfo(F4SE::GetPluginName());
            const bool hasInfo = !REL::Module::IsVR() && version >= REL::Version(0, 6, 22, 0);
            if (info.has_value() != hasInfo) {
                return Step::fail(std::format("GetPluginInfo: {} on F4SE {}", info.has_value(), version));
            }
            if (info && (!info->name || F4SE::GetPluginName() != info->name)) {
                return Step::fail("GetPluginInfo names another plugin");
            }
            return Step::pass(std::format("F4SE {}, saves in {}, own plugin info {}", version, folder, hasInfo ? "found" : "none (F4SE lacks it)"));
        }
    }

    REBENCH_PROBE("S9", "type-ids", Safety::Safe,
        { .kind = Kind::Read, .frameBudget = 30, .description = "ENUM_TYPE_ID: the VM's script type of each sampled ID has the enumerator's name, and back" },
        [](Context&) -> Step {
            return typeIDs();
        });

    REBENCH_PROBE("S9", "zero-arguments", Safety::Safe,
        { .kind = Kind::Call, .frameBudget = 30, .description = "BSScript::ZeroFunctionArguments empties an argument array and returns true" }, [](Context&) -> Step {
            return zeroArguments();
        });

    REBENCH_PROBE("S9", "array-ctor", Safety::Safe,
        { .kind = Kind::Call, .frameBudget = 30, .description = "BSScript::Array(TypeInfo, size) makes the array IVirtualMachine::CreateArray makes" }, [](Context&) -> Step {
            return arrayConstructor();
        });

    REBENCH_PROBE("S9", "linker", Safety::Safe,
        { .kind = Kind::Layout, .frameBudget = 30, .description = "VirtualMachine::linker is a LinkerProcessor pointing back at the VM; forceReload is a bool" },
        [](Context&) -> Step {
            return linker();
        });

    REBENCH_PROBE("S9", "f4se-interface", Safety::Safe,
        { .kind = Kind::Read, .frameBudget = 30, .description = "GetSaveFolderName names a folder that exists; GetPluginInfo only where F4SE has it, naming the bench" },
        [](Context&) -> Step {
            return f4seInterface();
        });

    // AddTaskPermanent: on F4SE 0.7.0+ (flat) a permanent task runs every frame; F4SE for 1.10.163 and F4SEVR lack it, and
    // the call says so. The task stays for the session: it only counts.
    REBENCH_PROBE("S9", "task-permanent", Safety::Mutating,
        { .kind = Kind::Hook, .frameBudget = 60, .description = "TaskInterface::AddTaskPermanent runs its task every frame where F4SE has it, and refuses where not" },
        [](Context& ctx) -> Step {
            static std::atomic<std::uint32_t> runs{ 0 };
            static bool added = false;
            struct Seen
            {
                std::uint32_t first = 0;
            };
            auto& seen = ctx.state<Seen>();
            const auto task = F4SE::GetTaskInterface();
            if (!task) {
                return Step::fail("no task interface");
            }
            const bool expected = !REL::Module::IsVR() && F4SE::GetF4SEVersion() >= REL::Version(0, 7, 0, 0);
            if (ctx.step() == 0) {
                if (!expected) {
                    const bool refused = !task->AddTaskPermanent([] {
                        ++runs;
                    });
                    return refused ? Step::pass(std::format("F4SE {} lacks it, and AddTaskPermanent said so", F4SE::GetF4SEVersion()))
                                   : Step::fail("AddTaskPermanent took a task F4SE can't run");
                }
                if (!added && !task->AddTaskPermanent([] {
                        ++runs;
                    })) {
                    return Step::fail("AddTaskPermanent refused on F4SE 0.7+");
                }
                added = true;
                seen.first = runs.load();
                return Step::next();
            }
            if (ctx.frame() < 10) {
                return Step::next();
            }
            const auto count = runs.load() - seen.first;
            const auto message = std::format("ran {} times in {} frames", count, ctx.frame());
            return count >= 5 ? Step::pass(message) : Step::fail(message);
        });

    // SendEventPacked through the scrap-function callable on OG / VR (std::function on NG / AE): two placed stimpaks, each
    // bound to the base ObjectReference script, get an event that script has; the stack callback counts two returns. An
    // event no script has delivers nothing.
    REBENCH_PROBE("S9", "send-event", Safety::Mutating,
        { .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 240,
            .description = "IVirtualMachine::SendEventPacked delivers once per bound script, and not where no script has the event" },
        [](Context& ctx) -> Step {
            struct State
            {
                std::vector<RE::ObjectRefHandle> placed;
                std::shared_ptr<std::atomic<int>> delivered = std::make_shared<std::atomic<int>>(0);
                std::shared_ptr<std::atomic<int>> stray = std::make_shared<std::atomic<int>>(0);
                std::string eventName;
                std::uint32_t since = 0;
            };
            auto& state = ctx.state<State>();
            const auto vm = virtualMachine();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!vm || !player) {
                return Step::fail("no VM or player");
            }
            if (ctx.step() == 0) {
                const auto stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                for (int i = 0; stimpak && i < 2; ++i) {
                    auto position = player->data.location;
                    position.z += 100.0f + 20.0f * static_cast<float>(i);
                    const auto handle = f4cf::game::placeInWorld(*stimpak, position, 0.0f);
                    if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                        ctx.ownRef(reference->GetFormID());
                        state.placed.push_back(handle);
                    }
                }
                return state.placed.size() == 2 ? Step::next() : Step::fail("the stimpaks weren't placed");
            }
            if (ctx.step() == 1) {
                std::vector<RE::VMHandle> handles;
                for (const auto& placed : state.placed) {
                    const auto reference = placed.get();
                    const auto handle = reference ? boundHandle(*vm, reference.get()) : 0;
                    if (!handle) {
                        return Step::fail("a stimpak has no VM handle");
                    }
                    handles.push_back(handle);
                }
                for (const auto name : { "OnLoad", "OnCellAttach", "OnUnload", "OnInit" }) {
                    if (vm->HandleImplementsEvent(handles[0], RE::BSFixedString(name))) {
                        state.eventName = name;
                        break;
                    }
                }
                if (state.eventName.empty()) {
                    return Step::fail("ObjectReference has none of the events tried");
                }
                const RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new CountingCallback(state.delivered) };
                const RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> strayCallback{ new CountingCallback(state.stray) };
                const RE::BSScrapArray<RE::BSScript::Variable> none;
                for (const auto handle : handles) {
                    vm->SendEventPacked(handle, RE::BSFixedString(state.eventName), none, callback);
                    vm->SendEventPacked(handle, RE::BSFixedString("OnS9NoSuchEvent"), none, strayCallback);
                }
                state.since = ctx.frame();
                ctx.note("event", state.eventName);
                return Step::next();
            }
            const auto delivered = state.delivered->load();
            if (delivered < 2 && ctx.frame() - state.since < 180) {
                return Step::next();
            }
            for (const auto& placed : state.placed) {
                if (const auto reference = placed.get()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
            }
            if (delivered != 2 || state.stray->load() != 0) {
                return Step::fail(std::format("{} deliveries of {}, {} of an event no script has", delivered, state.eventName, state.stray->load()));
            }
            return Step::pass(std::format("{} delivered to both stimpaks' scripts, the unknown event to none", state.eventName));
        });

    // The registries: each Register persists the handle once in the game's own HandlePolicy (its count read from the
    // policy's map), a second Register of the same is refused, Unregister gives the count back; a Save / Load round trip
    // through a fake serialization keeps every registration, a std::string filter's text included.
    REBENCH_PROBE("S9", "registrations", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "RegistrationSet/Map and their Unique forms persist, refuse twins, release, and survive Save/Load" },
        [](Context& ctx) -> Step {
            const auto vm = virtualMachine();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
            if (!vm || !player || !stimpak) {
                return Step::fail("no VM, player or stimpak");
            }
            auto position = player->data.location;
            position.z += 100.0f;
            const auto placed = f4cf::game::placeInWorld(*stimpak, position, 0.0f);
            const auto reference = placed ? placed.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return Step::fail("the stimpak wasn't placed");
            }
            ctx.ownRef(reference->GetFormID());
            const auto finish = [&](Step step) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
                return step;
            };
            const auto handle = boundHandle(*vm, reference.get());
            if (!handle) {
                return finish(Step::fail("no VM handle"));
            }

            const int before = persistCount(*vm, handle);
            if (before < 0) {
                return finish(Step::fail("the handle policy is a " + className(&vm->GetObjectHandlePolicy())));
            }
            std::string wrong;
            const auto expect = [&](bool ok, std::string_view what) {
                if (!ok) {
                    wrong += std::format(" {} ({});", what, persistCount(*vm, handle) - before);
                }
            };
            {
                F4SE::RegistrationSet<std::int32_t> set{ "OnS9Set" };
                expect(set.Register(reference.get()), "set register");
                expect(!set.Register(reference.get()), "set twin refused");
                expect(persistCount(*vm, handle) == before + 1, "set persists once");
                set.SendEvent(1);

                F4SE::RegistrationMap<std::string, float> map{ "OnS9Map" };
                expect(map.Register(reference.get(), "alpha"), "map register");
                expect(map.Register(reference.get(), "beta"), "map second filter");
                expect(persistCount(*vm, handle) == before + 3, "map persists per filter");
                map.SendEvent("alpha", 2.0f);

                const auto intfc = FakeSerialization::get();
                expect(map.Save(intfc), "map save");
                {
                    LoadedMap loaded{ "OnS9Map" };
                    expect(loaded.Load(intfc), "map load");
                    const auto& regs = loaded.registrations();
                    expect(regs.size() == 2 && regs.contains("alpha") && regs.contains("beta") && regs.at("alpha").contains(handle),
                        "the loaded map has both string filters and the handle");
                    // a game load restores the persist counts the save had; here the two the loaded map releases at its end
                    vm->GetObjectHandlePolicy().PersistHandle(handle);
                    vm->GetObjectHandlePolicy().PersistHandle(handle);
                }
                expect(persistCount(*vm, handle) == before + 3, "the loaded map's releases count");

                F4SE::RegistrationSetUnique<> unique{ "OnS9Unique" };
                expect(unique.Register(reference.get()), "unique register");
                expect(persistCount(*vm, handle) == before + 4, "unique persists");
                unique.SendEvent(reference.get());
                expect(unique.Unregister(reference->GetFormID()), "unique unregister by reference");

                F4SE::RegistrationMapUnique<KeyFilter, bool> mapUnique{ "OnS9MapUnique" };
                expect(mapUnique.Register(reference.get(), KeyFilter{ 1 }, true), "unique map register");
                expect(!mapUnique.Register(reference.get(), KeyFilter{ 1 }, true), "unique map twin refused");
                std::uint32_t passed = 0;
                mapUnique.SendEvent(
                    reference.get(),
                    [&](const KeyFilter& a_filter, bool a_match) {
                        return ++passed, a_filter.key == 1 && a_match;
                    },
                    true);
                expect(passed == 1, "unique map asks its filter once");
                mapUnique.UnregisterAll(reference.get());
                expect(persistCount(*vm, handle) == before + 3, "unique map releases");

                // what QueueEvent keeps: a form by its ID, a reference by a counted pointer
                F4SE::Impl::VMArg form(static_cast<RE::TESForm*>(stimpak));
                F4SE::Impl::VMArg kept(reference.get());
                expect(form.Unpack() == stimpak && kept.Unpack() == reference.get(), "VMArg gives back what it took");

                map.UnregisterAll(reference.get());
                expect(!map.Unregister(reference.get(), "alpha"), "map emptied");
                expect(set.Unregister(reference.get()), "set unregister");
                expect(persistCount(*vm, handle) == before, "every release counted");
            }
            if (!wrong.empty()) {
                return finish(Step::fail("wrong:" + wrong));
            }
            return finish(Step::pass(std::format("persist count {}, {} at its peak, back to {}", before, before + 5, persistCount(*vm, handle))));
        });

    // Script::MoveToFunctionBase: a placed stimpak goes to the player with an offset in world axes, as read back from
    // its own position.
    REBENCH_PROBE("S9", "move-to", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .frameBudget = 30, .description = "Script::MoveToFunctionBase moves a reference to a target plus a world offset" },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
            if (!player || !stimpak) {
                return Step::fail("no player or stimpak");
            }
            auto start = player->data.location;
            start.x += 300.0f;
            const auto placed = f4cf::game::placeInWorld(*stimpak, start, 0.0f);
            const auto reference = placed ? placed.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return Step::fail("the stimpak wasn't placed");
            }
            ctx.ownRef(reference->GetFormID());
            RE::Script::MoveToFunctionBase(reference.get(), player, 10.0f, 20.0f, 150.0f);
            const auto at = reference->GetPosition();
            const auto target = player->GetPosition();
            const float error = std::abs(at.x - (target.x + 10.0f)) + std::abs(at.y - (target.y + 20.0f)) + std::abs(at.z - (target.z + 150.0f));
            ctx.note("error", std::format("{:.2f}", error));
            ctx.destroyRef(reference->GetFormID(), [&] {
                f4cf::game::deleteReference(*reference);
            });
            const auto message = std::format("at ({:.0f}, {:.0f}, {:.0f}), the player at ({:.0f}, {:.0f}, {:.0f})", at.x, at.y, at.z, target.x, target.y, target.z);
            return error < 1.0f ? Step::pass(message) : Step::fail(message);
        });
}
