// r14 save area probes (R14/save-*), four families: form (the inventory's,
// object instances', camera's, AI data's and actor values' writers and readers, the save buffer's shift, the form system's
// load steps), extra (ExtraDataList's save/load/LOD steps and the extras' writers), vm (the Papyrus VM's object lifecycle,
// save/load, linker and natives), quest (TESQuest's load/fill internals, scenes, aliases, the story teller's sink).

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

// r14 save/form probes: the save writers and load readers of the inventory, object instances, the camera, the AI data and
// actor values, the save buffer's shift, the save manager's small steps and the form system's load-time steps:
// - direct calls on objects of the probe's own (its own save and load buffers, an ActorValueStorage, a byte copy of a
//   TESAIForm, object instances), checked by the bytes the tested BGSSaveGameBuffer writers make and the tested getters;
// - the engine's own calls, watched: a save of the probe's own and its load (byName), and the plugins' load (Kind::Load).

namespace re_bench::probe::r14_save_form
{
    namespace
    {
        using namespace d_common;

        constexpr RE::TESFormID PLAYER_BASE = 0x7;
        constexpr RE::TESFormID BOBBY_PIN = 0xA;
        constexpr RE::TESFormID PISTOL_10MM = 0x4822C;

        template <class ID>
        std::uintptr_t addressOf(const ID& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        const void* ptr(const std::uint64_t a_arg)
        {
            return reinterpret_cast<const void*>(a_arg);
        }

        template <class T>
        void put(void* a_base, const std::size_t a_offset, const T a_value)
        {
            std::memcpy(static_cast<std::byte*>(a_base) + a_offset, &a_value, sizeof(T));
        }

        template <class T>
        T at(const void* a_base, const std::size_t a_offset)
        {
            T value{};
            std::memcpy(&value, static_cast<const std::byte*>(a_base) + a_offset, sizeof(T));
            return value;
        }

        std::string hex(const std::vector<std::uint8_t>& a_bytes)
        {
            std::string text;
            for (const auto byte : a_bytes) {
                text += std::format("{:02X}", byte);
            }
            return text;
        }

        bool isInWorld()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetParentCell() && !RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
        }

        /**
         * A BGSSaveGameBuffer of the probe's own, made and destroyed by the engine's constructor and destructor, in storage
         * of a BGSSaveFormBuffer's size: the form buffer's change flags (the dword at +0x1B) can be set for the writers
         * that read them.
         */
        class OwnSaveBuffer
        {
        public:
            explicit OwnSaveBuffer(const std::uint32_t a_changeFlags = 0)
            {
                static REL::Relocation<void* (*)(void*)> ctor{ RE::BGSSaveGameBuffer::ConstructorID };
                _buffer = static_cast<RE::BGSSaveGameBuffer*>(ctor(_storage.data()));
                put(_storage.data(), 0x1B, a_changeFlags);
                _buffer->ExpandBuffer(256);
            }

            OwnSaveBuffer(const OwnSaveBuffer&) = delete;
            OwnSaveBuffer& operator=(const OwnSaveBuffer&) = delete;

            ~OwnSaveBuffer()
            {
                static REL::Relocation<void (*)(void*)> dtor{ RE::BGSSaveGameBuffer::DestructorID };
                dtor(_buffer);
            }

            RE::BGSSaveGameBuffer* get() const
            {
                return _buffer;
            }

            RE::BGSSaveFormBuffer* asForm() const
            {
                return reinterpret_cast<RE::BGSSaveFormBuffer*>(_buffer);
            }

            [[nodiscard]] std::vector<std::uint8_t> bytes() const
            {
                const auto* data = static_cast<const std::uint8_t*>(_buffer->buffer);
                return { data, data + _buffer->bufferPosition };
            }

            std::vector<std::uint8_t> take()
            {
                auto all = bytes();
                _buffer->bufferPosition = 0;
                return all;
            }

        private:
            alignas(8) std::array<std::byte, sizeof(RE::BGSSaveFormBuffer)> _storage{};
            RE::BGSSaveGameBuffer* _buffer = nullptr;
        };

        /**
         * A BGSLoadGameBuffer of the probe's own that reads a_bytes; it hands the bytes back before its destructor runs.
         */
        class OwnLoadBuffer
        {
        public:
            explicit OwnLoadBuffer(std::vector<std::uint8_t> a_bytes)
                : _bytes(std::move(a_bytes))
            {
                static REL::Relocation<void* (*)(void*)> ctor{ RE::BGSLoadGameBuffer::ConstructorID };
                _buffer = static_cast<RE::BGSLoadGameBuffer*>(ctor(_storage.data()));
                _buffer->buffer = _bytes.data();
                _buffer->bufferSize = static_cast<std::uint32_t>(_bytes.size());
                _buffer->bufferPosition = 0;
            }

            OwnLoadBuffer(const OwnLoadBuffer&) = delete;
            OwnLoadBuffer& operator=(const OwnLoadBuffer&) = delete;

            ~OwnLoadBuffer()
            {
                _buffer->buffer = nullptr;
                _buffer->bufferSize = 0;
                static REL::Relocation<void (*)(void*)> dtor{ RE::BGSLoadGameBuffer::DestructorID };
                dtor(_buffer);
            }

            RE::BGSLoadGameBuffer* get() const
            {
                return _buffer;
            }

            void rewind() const
            {
                _buffer->bufferPosition = 0;
            }

        private:
            std::vector<std::uint8_t> _bytes;
            alignas(8) std::array<std::byte, sizeof(RE::BGSLoadGameBuffer)> _storage{};
            RE::BGSLoadGameBuffer* _buffer = nullptr;
        };

        // ---- R14/save-form-buffers: the writers on the probe's own objects and buffers

        re::WatchSpec shiftSpec()
        {
            return { .binding = "BGSSaveGameBuffer::ShiftBuffer",
                .function = addressOf(REL::RelocationID(991251, 2228324)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        std::optional<std::string> checkShift(Context& ctx)
        {
            auto& watch = re::installWatch(shiftSpec());
            if (!watch.written()) {
                return "no hook on ShiftBuffer: " + watch.failure();
            }
            OwnSaveBuffer own;
            auto* buffer = own.get();
            buffer->SaveDataEndian("ABCDEFGH", 8);
            buffer->ShiftBuffer(2, 3);
            const auto shifted = own.take();
            ctx.note("ShiftBuffer(2, 3) on ABCDEFGH", hex(shifted));
            if (shifted.size() != 11 || std::memcmp(shifted.data(), "AB", 2) != 0 || std::memcmp(shifted.data() + 5, "CDEFGH", 6) != 0) {
                return std::format("ShiftBuffer(2, 3) left {} bytes: {}", shifted.size(), hex(shifted));
            }
            // the tested SaveVariableSizedValue(value, offset) makes room for a 2-byte value through ShiftBuffer(offset, 1)
            watch.clear();
            buffer->SaveDataEndian("XY", 2);
            const auto offset = buffer->StartVariableSizedValue();
            buffer->SaveDataEndian("Z", 1);
            buffer->SaveVariableSizedValue(300, offset);
            const auto calls = watch.recent();
            const auto mine = std::ranges::count_if(calls, [&](const re::WatchCall& a_call) {
                return ptr(a_call.args[0]) == buffer && static_cast<std::uint32_t>(a_call.args[1]) == offset && static_cast<std::int32_t>(a_call.args[2]) == 1;
            });
            const auto value = own.take();
            ctx.note("SaveVariableSizedValue(300) after XY", std::format("{}; ShiftBuffer calls on the buffer {}", hex(value), mine));
            if (mine != 1 || value.size() != 5 || value[4] != 'Z') {
                return std::format("SaveVariableSizedValue(300, {}) called ShiftBuffer(buffer, offset, 1) {} times and left {}", offset, mine, hex(value));
            }
            return std::nullopt;
        }

        std::optional<std::string> checkActorValues(Context& ctx)
        {
            // three actor value forms of Fallout4.esm (Health, Action Points, Strength); any IDs do, the tested writers map them alike
            constexpr std::array<RE::TESFormID, 3> IDS{ 0x2D4, 0x2D5, 0x2C2 };
            RE::ActorValueStorage storage{};
            storage.baseValues.push_back(RE::BSTTuple<std::uint32_t, float>{ IDS[0], 125.0F });
            storage.baseValues.push_back(RE::BSTTuple<std::uint32_t, float>{ IDS[1], 90.5F });
            storage.modifiers.push_back(RE::BSTTuple<std::uint32_t, RE::Modifiers>{ IDS[2], RE::Modifiers{ { 1.0F, -2.0F, 3.5F } } });
            OwnSaveBuffer own;
            storage.SaveGame(own.asForm());
            const auto saved = own.take();
            auto* buffer = own.get();
            // the same values through the tested writers
            auto count = buffer->StartVariableSizedValue();
            for (const auto& entry : storage.baseValues) {
                buffer->SaveFormID(entry.first);
                buffer->SaveDataEndian(&entry.second, 4);
            }
            buffer->SaveVariableSizedValue(static_cast<std::uint32_t>(storage.baseValues.size()), count);
            count = buffer->StartVariableSizedValue();
            for (const auto& entry : storage.modifiers) {
                buffer->SaveFormID(entry.first);
                for (const auto modifier : entry.second.modifiers) {
                    buffer->SaveDataEndian(&modifier, 4);
                }
            }
            buffer->SaveVariableSizedValue(static_cast<std::uint32_t>(storage.modifiers.size()), count);
            const auto expected = own.take();
            ctx.note("ActorValueStorage::SaveGame", hex(saved));
            if (saved != expected) {
                return std::format("ActorValueStorage::SaveGame wrote {}, the tested writers {}", hex(saved), hex(expected));
            }
            return std::nullopt;
        }

        std::optional<std::string> checkAIData(Context& ctx)
        {
            auto* npc = RE::TESForm::GetFormByID(PLAYER_BASE) ? RE::TESForm::GetFormByID(PLAYER_BASE)->As<RE::TESNPC>() : nullptr;
            if (!npc) {
                return "no player base TESNPC";
            }
            const RE::TESAIForm& real = *npc;
            // a byte copy: SaveGame only reads aiData
            alignas(8) std::array<std::byte, sizeof(RE::TESAIForm)> copy{};
            std::memcpy(copy.data(), &real, sizeof(RE::TESAIForm));
            const auto* ai = reinterpret_cast<const RE::TESAIForm*>(copy.data());
            OwnSaveBuffer none;
            ai->SaveGame(none.asForm());
            if (!none.bytes().empty()) {
                return std::format("TESAIForm::SaveGame wrote {} bytes without the AI data change flag", none.bytes().size());
            }
            OwnSaveBuffer own(8);
            ai->SaveGame(own.asForm());
            const auto saved = own.bytes();
            ctx.note("TESAIForm::SaveGame (player base)", hex(saved));
            if (saved.size() != 0x18) {
                return std::format("TESAIForm::SaveGame wrote {} bytes, not 0x18", saved.size());
            }
            const auto radius = [&](const std::size_t a_at) {
                return at<std::uint32_t>(saved.data(), a_at);
            };
            if (saved[0] != real.GetAggression() || saved[1] != real.GetConfidence() || radius(8) != real.GetAggroRadius(0) || radius(0xC) != real.GetAggroRadius(1) ||
                radius(0x10) != real.GetAggroRadius(2)) {
                return std::format("TESAIForm::SaveGame wrote aggression {}, confidence {}, radii {} {} {}; the getters say {} {} {} {} {}",
                    saved[0],
                    saved[1],
                    radius(8),
                    radius(0xC),
                    radius(0x10),
                    real.GetAggression(),
                    real.GetConfidence(),
                    real.GetAggroRadius(0),
                    real.GetAggroRadius(1),
                    real.GetAggroRadius(2));
            }
            return std::nullopt;
        }

        std::optional<std::string> checkObjectInstance(Context& ctx)
        {
            auto* pin = RE::TESForm::GetFormByID(BOBBY_PIN);
            if (!pin) {
                return "no bobby pin";
            }
            // an instance of the probe's own: the pin, no instance data
            alignas(8) std::array<std::byte, sizeof(RE::BGSObjectInstance)> raw{};
            put(raw.data(), 0, pin);
            const auto* instance = reinterpret_cast<const RE::BGSObjectInstance*>(raw.data());
            OwnSaveBuffer own;
            auto* buffer = own.get();
            buffer->SaveFormID(pin);
            constexpr std::int32_t NO_STACK = -1;
            buffer->SaveDataEndian(&NO_STACK, 4);
            const auto expected = own.take();
            instance->SaveGame(buffer, nullptr, false);
            const auto byRef = own.take();
            instance->SaveGame(buffer, RE::ObjectRefHandle{});
            const auto byHandle = own.take();
            instance->SaveGame(own.asForm());
            const auto byForm = own.take();
            ctx.note("BGSObjectInstance::SaveGame (pin, no data)", std::format("{} / {} / {}; tested writers {}", hex(byRef), hex(byHandle), hex(byForm), hex(expected)));
            if (byRef != expected || byHandle != expected || byForm != expected) {
                return "a BGSObjectInstance::SaveGame overload wrote other bytes than the tested SaveFormID and -1";
            }
            // the readers: a second instance of the probe's own becomes the pin again
            OwnLoadBuffer load(expected);
            alignas(8) std::array<std::byte, sizeof(RE::BGSObjectInstance)> read{};
            auto* back = reinterpret_cast<RE::BGSObjectInstance*>(read.data());
            back->LoadGame(load.get(), static_cast<RE::TESObjectREFR*>(nullptr));
            const bool first = back->object == pin && !back->instanceData && load.get()->bufferPosition == expected.size();
            put(read.data(), 0, static_cast<RE::TESForm*>(nullptr));
            load.rewind();
            back->LoadGame(load.get(), RE::ObjectRefHandle{});
            const bool second = back->object == pin && !back->instanceData && load.get()->bufferPosition == expected.size();
            put(read.data(), 0, static_cast<RE::TESForm*>(nullptr));
            if (!first || !second) {
                return std::format("BGSObjectInstance::LoadGame read back the pin: by reference {}, by handle {}", first, second);
            }
            return std::nullopt;
        }

        std::optional<std::string> checkDataSize(Context& ctx)
        {
            std::string seen;
            for (const auto id : { BOBBY_PIN, PISTOL_10MM, PLAYER_BASE }) {
                const auto* form = RE::TESForm::GetFormByID(id);
                if (!form) {
                    continue;
                }
                const std::uint32_t expected = (form->As<RE::TESValueForm>() ? 4 : 0) + (form->As<RE::TESHealthForm>() ? 4 : 0) + (form->As<RE::TESWeightForm>() ? 4 : 0) +
                                               (form->As<RE::TESAttackDamageForm>() ? 2 : 0);
                const auto size = form->GetDataSizeAdded();
                seen += std::format("{:08X} {} ({}); ", id, size, expected);
                if (size != expected) {
                    ctx.note("GetDataSizeAdded", seen);
                    return std::format("GetDataSizeAdded of {:08X} is {}, its components make {}", id, size, expected);
                }
            }
            ctx.note("GetDataSizeAdded (CL's component casts)", seen);
            return std::nullopt;
        }

        std::optional<std::string> checkManager(Context& ctx)
        {
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (!manager->CanSave(-1)) {
                return "CanSave(-1) is false";
            }
            const auto* setting = RE::GetINISetting("fAutosaveEveryXMins:SaveGame");
            if (!setting) {
                return "no fAutosaveEveryXMins:SaveGame";
            }
            const auto kept = manager->lastSaveTime;
            const std::uint64_t now = ::GetTickCount64();
            const auto interval = static_cast<std::uint64_t>(setting->GetFloat() * 60000.0F);
            manager->lastSaveTime = now;
            const bool fresh = manager->IsAutosaveTimerUp();
            manager->lastSaveTime = now > interval + 60000 ? now - interval - 60000 : 0;
            const bool old = manager->IsAutosaveTimerUp();
            manager->lastSaveTime = kept;
            ctx.note("IsAutosaveTimerUp", std::format("saved now: {}, saved {} ms ago: {} (interval {} ms)", fresh, interval + 60000, old, interval));
            if (fresh || !old) {
                return std::format("IsAutosaveTimerUp is {} for a save now and {} for one past the interval", fresh, old);
            }
            return std::nullopt;
        }

        Step buffersStep(Context& ctx)
        {
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (!manager || manager->simulatedMode) {
                return Step::fail("no save manager, or it only measures (simulatedMode)");
            }
            const auto wrong = firstOf({ checkShift(ctx), checkActorValues(ctx), checkAIData(ctx), checkObjectInstance(ctx), checkDataSize(ctx), checkManager(ctx) });
            return wrong ? Step::fail(*wrong) : Step::pass("the writers' bytes match the tested writers and getters; the readers read them back");
        }

        // ---- R14/save-form-save-load: the save writers and the load readers on a save of the probe's own

        struct Tally
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uint32_t> bad{ 0 };
            std::atomic<std::uint32_t> own{ 0 };
            std::atomic<std::uint64_t> ownTarget{ 0 };
            std::mutex lock;
            std::string firstBad;

            void reset(const std::uint64_t a_ownTarget = 0)
            {
                calls = 0;
                bad = 0;
                own = 0;
                ownTarget = a_ownTarget;
                const std::scoped_lock guard(lock);
                firstBad.clear();
            }

            void wrong(std::string a_why)
            {
                if (bad++ == 0) {
                    const std::scoped_lock guard(lock);
                    firstBad = std::move(a_why);
                }
            }

            std::string text()
            {
                const std::scoped_lock guard(lock);
                return std::format("{} calls, {} on the probe's target, {} wrong{}{}", calls.load(), own.load(), bad.load(), firstBad.empty() ? "" : ": ", firstBad);
            }
        };

        enum Watched : std::size_t
        {
            kCameraSave,
            kCameraRevert,
            kCameraLoad,
            kCameraBody,
            kCameraMove,
            kAISave,
            kAILoad,
            kAVSave,
            kItemSave,
            kStackSave,
            kItemLoad,
            kItemInit,
            kItemFinish,
            kInstanceSave,
            kInstanceLoad,
            kUnloadedIDs,
            kWatched
        };

        std::array<Tally, kWatched>& tallies()
        {
            static std::array<Tally, kWatched> all;
            return all;
        }

        std::vector<std::uintptr_t> sitesOf(const std::array<std::vector<std::uintptr_t>, 4>& a_sites)
        {
            std::vector<std::uintptr_t> sites;
            const auto base = REL::Module::get().base();
            for (const auto rva : a_sites[re::runtimeIndex()]) {
                sites.push_back(base + rva);
            }
            return sites;
        }

        std::vector<re::WatchSpec> saveLoadSpecs()
        {
            // the E8 calls of the two whose start is a branch (FinishLoadGame `jmp MergeStacks`, MovePhysicsBodyToWorld `test r8, r8; je`):
            // every E8 call of each in the exe, og, ng, ae, vr
            static const std::array<std::vector<std::uintptr_t>, 4> FINISH{
                { { 0x1AD456, 0x1ADE30, 0x1AF9F9, 0x1AFA79 }, { 0x2FA966 }, { 0x34F056 }, { 0x1B54B6, 0x1B5E90, 0x1B7A59, 0x1B7AD9 } }
            };
            static const std::array<std::vector<std::uintptr_t>, 4> MOVE{ { { 0xEA0490 }, { 0xCD671C }, { 0xD5C73C }, { 0xF098AC } } };
            return {
                { .binding = "PlayerCamera::SaveGame",
                    .function = addressOf(REL::VariantID(168565, 2248411, 0x12CEEF0)),
                    .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                { .binding = "PlayerCamera::Revert",
                    .function = addressOf(REL::VariantID(44384, 2248413, 0x12CF910)),
                    .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                { .binding = "PlayerCamera::LoadGame",
                    .function = addressOf(REL::VariantID(617926, 2248412, 0x12CF4E0)),
                    .prologues = { "405356574157", "488BC45553", "488BC45553", "405356574157" } },
                { .binding = "PlayerCamera::UpdateCameraRigidBodyPos",
                    .function = addressOf(REL::RelocationID(516861, 2248396)),
                    .prologues = { "488BC4554881EC80000000", "488BC4564157", "488BC4564157", "488BC4554881EC80000000" } },
                { .binding = "PlayerCamera::MovePhysicsBodyToWorld", .function = addressOf(REL::VariantID(758667, 2248395, 0x12CE290)), .sites = sitesOf(MOVE) },
                { .binding = "TESAIForm::SaveGame",
                    .function = addressOf(REL::RelocationID(261971, 2192961)),
                    .prologues = { "4883EC588B421B", "4883EC588B421B", "4883EC588B421B", "4883EC588B421B" } },
                { .binding = "TESAIForm::LoadGame",
                    .function = addressOf(REL::RelocationID(780477, 2192962)),
                    .prologues = { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" } },
                { .binding = "ActorValueStorage::SaveGame",
                    .function = addressOf(REL::RelocationID(375837, 2231499)),
                    .prologues = { "40574883EC50", "488BC4574883EC50", "488BC4574883EC50", "40574883EC50" } },
                { .binding = "BGSInventoryItem::SaveGame",
                    .function = addressOf(REL::RelocationID(1234736, 2194081)),
                    .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                { .binding = "BGSInventoryItem::Stack::SaveGame",
                    .function = addressOf(REL::RelocationID(149217, 2194058)),
                    .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                { .binding = "BGSInventoryItem::LoadGame",
                    .function = addressOf(REL::RelocationID(343255, 2194082)),
                    .prologues = { "48895C2418", "4053564154", "4053564154", "48895C2418" } },
                { .binding = "BGSInventoryItem::InitLoadGame",
                    .function = addressOf(REL::RelocationID(222749, 2194083)),
                    .prologues = { "4055574883EC28", "405641564883EC28", "405641564883EC28", "4055574883EC28" } },
                { .binding = "BGSInventoryItem::FinishLoadGame", .function = addressOf(REL::VariantID(820395, 2194084, 0x1AEB60)), .sites = sitesOf(FINISH) },
                { .binding = "BGSObjectInstance::SaveGame(BGSSaveGameBuffer*, TESObjectREFR*, bool)",
                    .function = addressOf(REL::RelocationID(191013, 2197568)),
                    .prologues = { "4053564156", "4053574156", "4053574156", "4053564156" } },
                { .binding = "BGSObjectInstance::LoadGame(BGSLoadGameBuffer*, TESObjectREFR*)",
                    .function = addressOf(REL::RelocationID(83780, 2197569)),
                    .prologues = { "488BC45357", "488BC45357", "488BC45357", "488BC45357" } },
                { .binding = "TESForm::SaveGameUnloadedFormData",
                    .function = addressOf(REL::VariantID(1179587, 2193099, 0x159D50)),
                    .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
            };
        }

        /**
         * The after-checks: each call's objects by RTTI, read while the call's arguments are live.
         */
        void setChecks(const std::vector<re::Watch*>& a_watches)
        {
            auto& all = tallies();
            const auto onCamera = [](Tally* a_tally, std::string a_buffer) {
                return [a_tally, a_buffer](const re::WatchCall& a_call) {
                    ++a_tally->calls;
                    if (ptr(a_call.args[0]) != RE::PlayerCamera::GetSingleton()) {
                        a_tally->wrong("called on a " + className(ptr(a_call.args[0])));
                    } else if (!a_buffer.empty() && className(ptr(a_call.args[1])) != a_buffer) {
                        a_tally->wrong("the buffer is a " + className(ptr(a_call.args[1])));
                    } else {
                        ++a_tally->own;
                    }
                };
            };
            a_watches[kCameraSave]->setAfter(onCamera(&all[kCameraSave], "BGSSaveFormBuffer"));
            a_watches[kCameraRevert]->setAfter(onCamera(&all[kCameraRevert], "BGSLoadFormBuffer"));
            a_watches[kCameraLoad]->setAfter(onCamera(&all[kCameraLoad], "BGSLoadFormBuffer"));
            a_watches[kCameraBody]->setAfter(onCamera(&all[kCameraBody], {}));
            a_watches[kCameraMove]->setAfter([t = &all[kCameraMove]](const re::WatchCall& a_call) {
                ++t->calls;
                if (ptr(a_call.args[0]) != RE::PlayerCamera::GetSingleton() || (a_call.args[2] && className(ptr(a_call.args[2])) != "TESObjectCELL")) {
                    t->wrong(std::format("called on a {} for a {}", className(ptr(a_call.args[0])), className(ptr(a_call.args[2]))));
                } else if (ptr(a_call.args[2]) == RE::PlayerCharacter::GetSingleton()->GetParentCell()) {
                    ++t->own;
                }
            });
            const auto onAI = [](Tally* a_tally, std::string a_buffer) {
                return [a_tally, a_buffer](const re::WatchCall& a_call) {
                    ++a_tally->calls;
                    if (className(ptr(a_call.args[1])) != a_buffer) {
                        a_tally->wrong("the buffer is a " + className(ptr(a_call.args[1])));
                    } else if (a_call.args[0] == a_tally->ownTarget) {
                        ++a_tally->own;
                    }
                };
            };
            a_watches[kAISave]->setAfter(onAI(&all[kAISave], "BGSSaveFormBuffer"));
            a_watches[kAILoad]->setAfter(onAI(&all[kAILoad], "BGSLoadFormBuffer"));
            a_watches[kAVSave]->setAfter([t = &all[kAVSave]](const re::WatchCall& a_call) {
                ++t->calls;
                if (className(ptr(a_call.args[1])) != "BGSSaveFormBuffer") {
                    t->wrong("the buffer is a " + className(ptr(a_call.args[1])));
                }
            });
            const auto onItem = [](Tally* a_tally, std::string a_buffer) {
                return [a_tally, a_buffer](const re::WatchCall& a_call) {
                    ++a_tally->calls;
                    const auto* item = static_cast<const RE::BGSInventoryItem*>(ptr(a_call.args[0]));
                    // no buffer expected (FinishLoadGame takes only the item): rdx holds the caller's leftover load buffer
                    if (!a_buffer.empty() && a_call.args[1] && className(ptr(a_call.args[1])) != a_buffer) {
                        a_tally->wrong("the buffer is a " + className(ptr(a_call.args[1])));
                    } else if (item->object && className(item->object).empty()) {
                        a_tally->wrong("the item's object has no class");
                    } else if (a_tally->ownTarget && item->object && item->object->GetFormID() == a_tally->ownTarget) {
                        ++a_tally->own;
                    }
                };
            };
            a_watches[kItemSave]->setAfter(onItem(&all[kItemSave], "BGSSaveFormBuffer"));
            a_watches[kItemLoad]->setAfter(onItem(&all[kItemLoad], "BGSLoadFormBuffer"));
            a_watches[kItemInit]->setAfter(onItem(&all[kItemInit], "BGSLoadFormBuffer"));
            a_watches[kItemFinish]->setAfter(onItem(&all[kItemFinish], {}));
            a_watches[kStackSave]->setAfter([t = &all[kStackSave]](const re::WatchCall& a_call) {
                ++t->calls;
                if (className(ptr(a_call.args[0])) != "BGSInventoryItem::Stack" || className(ptr(a_call.args[1])) != "BGSSaveFormBuffer") {
                    t->wrong(std::format("called on a {} with a {}", className(ptr(a_call.args[0])), className(ptr(a_call.args[1]))));
                }
            });
            a_watches[kInstanceSave]->setAfter([t = &all[kInstanceSave]](const re::WatchCall& a_call) {
                ++t->calls;
                const auto buffer = className(ptr(a_call.args[1]));
                if (!buffer.starts_with("BGSSave") || (a_call.args[2] && className(ptr(a_call.args[2])).empty())) {
                    t->wrong(std::format("the buffer is a {}, the owner a {}", buffer, className(ptr(a_call.args[2]))));
                }
            });
            a_watches[kInstanceLoad]->setAfter([t = &all[kInstanceLoad]](const re::WatchCall& a_call) {
                ++t->calls;
                const auto buffer = className(ptr(a_call.args[1]));
                const auto* instance = static_cast<const RE::BGSObjectInstance*>(ptr(a_call.args[0]));
                if (!buffer.starts_with("BGSLoad") || (instance->object && className(instance->object).empty())) {
                    t->wrong(std::format("the buffer is a {}; the object read a {}", buffer, className(instance->object)));
                }
            });
            a_watches[kUnloadedIDs]->setAfter([t = &all[kUnloadedIDs]](const re::WatchCall& a_call) {
                ++t->calls;
                if (const auto name = className(ptr(a_call.args[0])); name != "BGSSaveGameBuffer") {
                    t->wrong("the buffer is a " + name);
                }
            });
        }

        struct SaveLoadState
        {
            std::string name;
            RE::TESNPC* npc = nullptr;
            std::uint8_t original = 0;
            std::uint8_t saved = 0;
            int phase = 0;
            int settled = 0;
            std::uint32_t since = 0;
            std::vector<std::string> notes;
        };

        // the bindings each half must have seen called; the rest (a second stack, an object instance in an extra, the cell
        // change, the inventory's last load step) are judged only when the engine calls them
        constexpr std::array<Watched, 5> SAVE_NEEDED{ kCameraSave, kAISave, kAVSave, kItemSave, kUnloadedIDs };
        constexpr std::array<Watched, 5> LOAD_NEEDED{ kCameraRevert, kCameraLoad, kAILoad, kItemLoad, kItemInit };
        constexpr std::array<Watched, 6> JUDGED_IF_CALLED{ kStackSave, kInstanceSave, kInstanceLoad, kItemFinish, kCameraMove, kCameraBody };

        std::optional<std::string> judgeHalf(Context& ctx, const std::vector<re::WatchSpec>& a_specs, std::span<const Watched> a_needed, const char* a_half)
        {
            auto& all = tallies();
            for (const auto which : a_needed) {
                auto& tally = all[which];
                ctx.note(std::format("{}: {}", a_half, a_specs[which].binding), tally.text());
                if (tally.calls == 0) {
                    return std::format("the {} never called {}", a_half, a_specs[which].binding);
                }
                if (tally.bad > 0) {
                    return std::format("{} in the {}: {}", a_specs[which].binding, a_half, tally.text());
                }
            }
            return std::nullopt;
        }

        Step saveLoadStep(Context& ctx)
        {
            constexpr int SETTLING_FRAMES = 60;
            constexpr std::uint32_t SAVING_FRAMES = 1800;
            constexpr std::uint32_t LOAD_FRAMES = 9000;
            auto& state = ctx.state<SaveLoadState>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            const auto specs = saveLoadSpecs();
            std::vector<re::Watch*> watches;
            for (const auto& spec : specs) {
                watches.push_back(&re::installWatch(spec));
            }
            auto& all = tallies();
            if (ctx.step() == 0) {
                if (!manager || manager->simulatedMode) {
                    return Step::fail("no save manager, or it only measures");
                }
                for (std::size_t i = 0; i < watches.size(); ++i) {
                    if (!watches[i]->written()) {
                        return Step::fail(std::format("no hook on {}: {}", specs[i].binding, watches[i]->failure()));
                    }
                }
                auto* base = RE::TESForm::GetFormByID(PLAYER_BASE);
                state.npc = base ? base->As<RE::TESNPC>() : nullptr;
                if (!state.npc) {
                    return Step::fail("no player base TESNPC");
                }
                // the AI data marked changed (AddChange(8)), so the save writes it through TESAIForm::SaveGame
                RE::TESAIForm& ai = *state.npc;
                state.original = ai.GetAggression();
                state.saved = static_cast<std::uint8_t>((state.original + 1) % 4);
                ai.SetAggression(state.saved, true);
                for (auto& tally : all) {
                    tally.reset();
                }
                all[kAISave].ownTarget = reinterpret_cast<std::uint64_t>(&ai);
                all[kAILoad].ownTarget = reinterpret_cast<std::uint64_t>(&ai);
                for (const auto which : { kItemSave, kItemLoad, kItemInit, kItemFinish }) {
                    all[which].ownTarget = BOBBY_PIN;
                }
                setChecks(watches);
                // an item the save must write: bobby pins in the player's inventory
                RE::Console::ExecuteCommand("player.additem A 3");
                state.since = ctx.frame();
                return Step::next();
            }
            if (state.phase == 0 && state.name.empty()) {
                if (ctx.frame() - state.since < 10) {
                    return Step::next();
                }
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                return Step::next();
            }
            if (state.phase == 0) {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
                if (state.settled < SETTLING_FRAMES) {
                    return ctx.frame() < SAVING_FRAMES ? Step::next() : Step::fail(std::format("the save wasn't written, the last is {}", recent ? recent : "none"));
                }
                if (const auto wrong = judgeHalf(ctx, specs, SAVE_NEEDED, "save")) {
                    ctx.destroySave(state.name, [&] {
                        manager->DeleteSaveFile(state.name.c_str());
                    });
                    return Step::fail(*wrong);
                }
                if (all[kAISave].own == 0 || all[kItemSave].own == 0) {
                    ctx.destroySave(state.name, [&] {
                        manager->DeleteSaveFile(state.name.c_str());
                    });
                    return Step::fail(std::format("the save wrote the player base's AI data (marked changed) {} times, the player's bobby pins {} times",
                        all[kAISave].own.load(),
                        all[kItemSave].own.load()));
                }
                // changed again before the load: the load must put the saved value back
                RE::TESAIForm& ai = *state.npc;
                ai.SetAggression(static_cast<std::uint8_t>((state.saved + 1) % 4), true);
                for (const auto which : LOAD_NEEDED) {
                    all[which].calls = 0;
                }
                state.phase = 1;
                state.settled = 0;
                state.since = ctx.frame();
                RE::Console::ExecuteCommand(std::format("load \"{}\"", state.name).c_str());
                return Step::next();
            }
            state.settled = all[kCameraLoad].calls > 0 && isInWorld() ? state.settled + 1 : 0;
            if (state.settled < SETTLING_FRAMES) {
                return ctx.frame() - state.since < LOAD_FRAMES ? Step::next() : Step::fail("the load never finished");
            }
            ctx.destroySave(state.name, [&] {
                manager->DeleteSaveFile(state.name.c_str());
            });
            const RE::TESAIForm& ai = *state.npc;
            const auto loaded = ai.GetAggression();
            ctx.note("player base aggression", std::format("{} before, {} saved, {} after the load", state.original, state.saved, loaded));
            if (const auto wrong = judgeHalf(ctx, specs, LOAD_NEEDED, "load")) {
                return Step::fail(*wrong);
            }
            for (const auto which : JUDGED_IF_CALLED) {
                ctx.note(std::format("save and load: {}", specs[which].binding), all[which].text());
                if (all[which].bad > 0) {
                    return Step::fail(std::format("{}: {}", specs[which].binding, all[which].text()));
                }
            }
            if (all[kItemLoad].own == 0 || all[kItemInit].own == 0) {
                return Step::fail(
                    std::format("the load read the player's bobby pins {} times (LoadGame), {} (InitLoadGame)", all[kItemLoad].own.load(), all[kItemInit].own.load()));
            }
            if (all[kAILoad].own == 0 || loaded != state.saved) {
                return Step::fail(
                    std::format("the load read the player base's AI data {} times; its aggression is {}, the save had {}", all[kAILoad].own.load(), loaded, state.saved));
            }
            return Step::pass("the save's writers and the load's readers ran on the engine's buffers; the loaded aggression is the saved one");
        }

        // ---- R14/save-form-record-load: the form system's load steps, watched from plugin load

        enum Recorded : std::size_t
        {
            kInitComponents,
            kClearComponents,
            kLoadData,
            kInitStructures,
            kReleaseStructures,
            kRecorded
        };

        std::array<Tally, kRecorded>& recorded()
        {
            static std::array<Tally, kRecorded> all;
            return all;
        }

        std::vector<re::WatchSpec> recordSpecs()
        {
            return {
                { .binding = "TESForm::InitializeDataAllComponents",
                    .function = addressOf(REL::RelocationID(933335, 2193071)),
                    .prologues = { "40534881EC90010000", "40534881EC90010000", "40534881EC90010000", "40534881EC90010000" } },
                { .binding = "TESForm::ClearDataAllComponents",
                    .function = addressOf(REL::RelocationID(41964, 2193074)),
                    .prologues = { "40534881EC90010000", "40534881EC90010000", "40534881EC90010000", "40534881EC90010000" } },
                { .binding = "TESForm::LoadData",
                    .function = addressOf(REL::RelocationID(1344469, 2193076)),
                    .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                { .binding = "TESForm::InitializeFormDataStructures",
                    .function = addressOf(REL::RelocationID(1208907, 2193156)),
                    .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                { .binding = "TESForm::ReleaseFormDataStructures",
                    .function = addressOf(REL::RelocationID(783949, 2193153)),
                    .prologues = { "48895C2408", "48895C2418", "48895C2418", "48895C2408" } },
            };
        }

        /**
         * Whether a_file is one of TESDataHandler's files by name: the load hands LoadData the reading thread's copy of a
         * file (GetThreadSafeFileForThread), not the handler's own, and TESFile has no vtable for RTTI to name. The last
         * match is kept per thread: the calls come in runs on one file.
         */
        bool namesDataFile(const RE::TESFile* a_file)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!a_file || !handler) {
                return false;
            }
            thread_local const RE::TESFile* lastFile = nullptr;
            thread_local std::string lastName;
            const std::string name(a_file->GetFilename());
            if (a_file == lastFile && name == lastName) {
                return true;
            }
            for (const auto* file : handler->files) {
                if (file && (file == a_file || _stricmp(std::string(file->GetFilename()).c_str(), name.c_str()) == 0)) {
                    lastFile = a_file;
                    lastName = name;
                    return true;
                }
            }
            return false;
        }

        void recordAtLoad()
        {
            const auto specs = recordSpecs();
            auto& all = recorded();
            for (std::size_t i = 0; i < specs.size(); ++i) {
                auto& watch = re::installWatch(specs[i], true);
                if (!watch.written()) {
                    logger::warn("REBench load watch {}: {}", specs[i].binding, watch.failure());
                    continue;
                }
                auto* tally = &all[i];
                if (i == kInitComponents || i == kClearComponents) {
                    watch.setAfter([tally](const re::WatchCall& a_call) {
                        ++tally->calls;
                        const auto* form = static_cast<const RE::TESForm*>(ptr(a_call.args[0]));
                        if (!form || className(form).empty()) {
                            tally->wrong("called on an object with no class");
                        } else {
                            ++tally->own;
                        }
                    });
                } else if (i == kLoadData) {
                    watch.setAfter([tally](const re::WatchCall& a_call) {
                        ++tally->calls;
                        // a record's DATA copied to data (size bytes), or (null, 0) from a form that reads only its value,
                        // health, weight and damage components (BGSComponent's load and others pass no buffer)
                        const auto form = className(ptr(a_call.args[0]));
                        const auto* file = static_cast<const RE::TESFile*>(ptr(a_call.args[1]));
                        const auto size = static_cast<std::uint16_t>(a_call.args[3]);
                        const bool sized = a_call.args[2] ? size <= 0x1000 : size == 0;
                        if (form == "?" || form == "no object" || !namesDataFile(file) || !sized) {
                            tally->wrong(std::format("called on a {} with {} and {} bytes at {:X}",
                                form,
                                file ? std::string(file->GetFilename()) : std::string("no file"),
                                size,
                                a_call.args[2]));
                        } else {
                            ++tally->own;
                        }
                    });
                } else {
                    watch.setAfter([tally](const re::WatchCall&) {
                        ++tally->calls;
                        ++tally->own;
                    });
                }
            }
        }

        Step recordStep(Context& ctx)
        {
            const auto specs = recordSpecs();
            auto& all = recorded();
            for (std::size_t i = 0; i < specs.size(); ++i) {
                if (!re::installWatch(specs[i], true).written()) {
                    return Step::fail(std::format("no hook on {}", specs[i].binding));
                }
                ctx.note(std::string(specs[i].binding), all[i].text());
            }
            if (all[kInitComponents].calls == 0 || all[kLoadData].calls == 0) {
                return Step::skip("no form was made or read since the plugin loaded");
            }
            for (const auto which : { kInitComponents, kClearComponents, kLoadData }) {
                if (all[which].bad > 0) {
                    return Step::fail(std::format("{}: {}", specs[which].binding, all[which].text()));
                }
            }
            // 1.10.984 and later have TESForm's constructor, its one caller, inlined for nearly every form
            const std::string_view structures = all[kInitStructures].calls == 0 ? "; InitializeFormDataStructures wasn't called: not judged" : "";
            return Step::pass(std::format("the data load made forms through InitializeDataAllComponents and read records' DATA through LoadData{}", structures));
        }
    }

    REBENCH_PROBE("R14", "save-form-buffers", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ShiftBuffer (and SaveVariableSizedValue's call of it), ActorValueStorage::SaveGame, TESAIForm::SaveGame on a copy, BGSObjectInstance's "
                           "SaveGame x3 / LoadGame x2 on the probe's own buffers against the tested writers and getters; GetDataSizeAdded against the "
                           "components; CanSave; IsAutosaveTimerUp with lastSaveTime set for a moment and put back" },
        buffersStep);

    REBENCH_PROBE("R14", "save-form-save-load", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "SAVES AND LOADS: the player base's aggression marked changed, a save of the probe's own and its load: the camera's, AI data's, actor "
                           "values', inventory items' and stacks', object instances' writers and readers and SaveGameUnloadedFormData watched; the loaded "
                           "aggression is the saved one; the save deleted" },
        saveLoadStep);

    REBENCH_PROBE("R14", "save-form-record-load", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "TESForm::InitializeDataAllComponents, ClearDataAllComponents, LoadData, InitializeFormDataStructures, ReleaseFormDataStructures, "
                           "watched from plugin load: each call on a form by RTTI, LoadData with a file the data handler has (by name) and a buffer or none",
            .atLoad = recordAtLoad },
        recordStep);
}

// r14 save/extra probes: ExtraDataList's save, load, LOD and cell-transition steps, the extras' save writers, RagDollData,
// BGSRefAliasInstanceData::LoadGame, Workshop::ExtraData::SaveGame, ProcessLists::ReferDestructorNullOut and
// Script::RemoveDelayedScriptActionReference:
// - direct calls on objects of the probe's own (an ExtraDataList, extras laid out by hand, its own BGSSaveGameBuffer,
//   RagDollData copies), checked by the tested getters, the extras' fields and bytes the tested save writers make;
// - the engine's own calls, watched: a save of the probe's own and its load (byName), and the plugins' load (Kind::Load).

namespace re_bench::probe::r14_save_extra
{
    namespace
    {
        using namespace d_common;
        using Type = RE::EXTRA_DATA_TYPE;

        template <class ID>
        std::uintptr_t addressOf(const ID& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        const void* ptr(const std::uint64_t a_arg)
        {
            return reinterpret_cast<const void*>(a_arg);
        }

        template <class T>
        void put(void* a_base, const std::size_t a_offset, const T a_value)
        {
            std::memcpy(static_cast<std::byte*>(a_base) + a_offset, &a_value, sizeof(T));
        }

        template <class T>
        T at(const void* a_base, const std::size_t a_offset)
        {
            T value{};
            std::memcpy(&value, static_cast<const std::byte*>(a_base) + a_offset, sizeof(T));
            return value;
        }

        std::string hex(const std::vector<std::uint8_t>& a_bytes)
        {
            std::string text;
            for (const auto byte : a_bytes) {
                text += std::format("{:02X}", byte);
            }
            return text;
        }

        bool isInWorld()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetParentCell() && !RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
        }

        // ---- R14/save-extra-list-steps: ExtraDataList's cell-transition, large-reference, distant-data, missing-ID
        //      and occlusion-plane steps on a list of the probe's own

        std::string checkTransitions(Context& ctx, RE::ExtraDataList& a_list)
        {
            const auto before = a_list.GetTransCellCount();
            const auto first = a_list.IncTransCellCount();
            const auto second = a_list.IncTransCellCount();
            const auto held = a_list.GetTransCellCount();
            const auto* extra = a_list.GetByType(Type::kCellTransCount);
            // ExtraTransitionCellCount's count at +0x18 (VR 0x8AB90 increments [extra + 0x18])
            const auto field = extra ? at<std::uint32_t>(extra, 0x18) : 0xFFFFFFFFu;
            const auto name = className(extra);
            const auto down = a_list.DecTransCellCount();
            const auto last = a_list.DecTransCellCount();
            const bool gone = !a_list.HasType(Type::kCellTransCount);
            const auto none = a_list.DecTransCellCount();
            ctx.note("transition count",
                std::format("before {}, Inc gives {} then {}, Get {} (extra {} field {}), Dec gives {} then {}, extra gone {}, Dec without it {}",
                    before,
                    first,
                    second,
                    held,
                    name,
                    field,
                    down,
                    last,
                    gone,
                    none));
            if (before != 0 || first != 0 || second != 1 || held != 2 || field != 2 || name != "ExtraTransitionCellCount" || down != 1 || last != 0 || !gone || none != 0) {
                return "Inc/Dec/GetTransCellCount don't count ExtraTransitionCellCount as its field does";
            }
            return {};
        }

        std::string checkLargeRefCells(Context& ctx, RE::ExtraDataList& a_list, RE::TESObjectCELL* a_cell)
        {
            a_list.AddLargeRefOwnerCell(nullptr);
            const bool nullAdds = a_list.HasType(Type::kLargeRefOwnerCells);
            a_list.AddLargeRefOwnerCell(a_cell);
            const auto* extra = a_list.GetByType(Type::kLargeRefOwnerCells);
            // the cells' BSTArray at +0x18: data +0x18, size +0x28 (VR 0x8A4C4 adds at +0x18, 0x8A586 reads +0x28)
            const auto size = extra ? at<std::uint32_t>(extra, 0x28) : 0u;
            const auto* data = extra ? at<RE::TESObjectCELL**>(extra, 0x18) : nullptr;
            const bool listed = size == 1 && data && data[0] == a_cell;
            const auto name = className(extra);
            a_list.RemoveLargeRefOwnerCell(a_cell);
            const bool gone = !a_list.HasType(Type::kLargeRefOwnerCells);
            ctx.note("large reference cells", std::format("null adds {}, the cell listed {} ({} of {}), the extra gone after the removal {}", nullAdds, listed, size, name, gone));
            if (nullAdds || !listed || name != "ExtraLargeRefOwnerCells" || !gone) {
                return "Add/RemoveLargeRefOwnerCell don't keep the cell in ExtraLargeRefOwnerCells";
            }
            return {};
        }

        std::string checkDistantData(Context& ctx, RE::ExtraDataList& a_list)
        {
            RE::NiPoint3 normal{ 0.25F, -0.5F, 0.75F };
            a_list.SetDistantDataNormal(normal);
            const auto got = a_list.GetDistantDataNormal();
            const auto* extra = a_list.GetByType(Type::kDistantData);
            const auto fx = extra ? at<float>(extra, 0x18) : 0.0F;
            const auto fy = extra ? at<float>(extra, 0x1C) : 0.0F;
            const auto fz = extra ? at<float>(extra, 0x20) : 0.0F;
            const bool set = f4cf::common::fEqual(got.x, 0.25F) && f4cf::common::fEqual(got.y, -0.5F) && f4cf::common::fEqual(got.z, 0.75F) && f4cf::common::fEqual(fx, 0.25F) &&
                             f4cf::common::fEqual(fy, -0.5F) && f4cf::common::fEqual(fz, 0.75F) && className(extra) == "ExtraDistantData";
            a_list.UpdateDistantData(nullptr, normal);
            const bool gone = !a_list.HasType(Type::kDistantData);
            const auto fallback = a_list.GetDistantDataNormal();
            const bool defaulted = f4cf::common::fEqual(fallback.x, 0.0F) && f4cf::common::fEqual(fallback.y, 0.0F) && f4cf::common::fEqual(fallback.z, 0.97F);
            ctx.note("distant data",
                std::format("set gives ({}, {}, {}), field ({}, {}, {}); a null land removes it {}; without it ({}, {}, {})",
                    got.x,
                    got.y,
                    got.z,
                    fx,
                    fy,
                    fz,
                    gone,
                    fallback.x,
                    fallback.y,
                    fallback.z));
            if (!set || !gone || !defaulted) {
                return "Set/GetDistantDataNormal or UpdateDistantData(null) don't follow ExtraDistantData";
            }
            return {};
        }

        std::string checkMissingIDs(Context& ctx, RE::ExtraDataList& a_list)
        {
            const void* made = a_list.GetOrCreateMissingIDExtra();
            const void* again = a_list.GetOrCreateMissingIDExtra();
            const void* found = a_list.GetByType(Type::kMissingRefIDs);
            const auto name = className(made);
            ctx.note("missing IDs", std::format("made a {}, the second call the same {}, the list's {}", name, made == again, made == found));
            if (!made || made != again || made != found || name != "ExtraMissingRefIDs") {
                return "GetOrCreateMissingIDExtra doesn't give the list's one ExtraMissingRefIDs";
            }
            return {};
        }

        std::string checkLinkedPlane(Context& ctx, RE::ExtraDataList& a_list, const RE::ObjectRefHandle& a_player)
        {
            a_list.SetLinkedPlaneRef(RE::ObjectRefHandle{}, 0);
            const bool emptyAdds = a_list.HasType(Type::kOcclusionPlaneRefData);
            a_list.SetLinkedPlaneRef(a_player, 1);
            const auto* data = a_list.GetOcclusionPlaneLinkedRefData();
            std::array<std::byte, 0x10> zero{};
            const bool zeroed = data && std::memcmp(data, zero.data(), zero.size()) == 0;
            const bool empty = !a_list.GetLinkedPlaneRef(0) && !a_list.GetLinkedPlaneRef(1);
            a_list.SetLinkedPlaneRef(a_player, 0);
            const bool kept = a_list.GetOcclusionPlaneLinkedRefData() == data;
            ctx.note("linked plane",
                std::format("an empty handle adds the extra {}; the player's adds data {} (zeroed {}), the planes still empty {}, a second call keeps it {}",
                    emptyAdds,
                    data != nullptr,
                    zeroed,
                    empty,
                    kept));
            if (emptyAdds || !data || !zeroed || !empty || !kept) {
                return "SetLinkedPlaneRef doesn't add one empty ExtraOcclusionPlaneRefData";
            }
            return {};
        }

        Step listStepsStep(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            if (!cell) {
                return Step::fail("the player has no cell");
            }
            auto* list = new RE::ExtraDataList();
            std::string wrong = checkTransitions(ctx, *list);
            for (auto&& next : { std::function<std::string()>{ [&] {
                                    return checkLargeRefCells(ctx, *list, cell);
                                } },
                     std::function<std::string()>{ [&] {
                         return checkDistantData(ctx, *list);
                     } },
                     std::function<std::string()>{ [&] {
                         return checkMissingIDs(ctx, *list);
                     } },
                     std::function<std::string()>{ [&] {
                         return checkLinkedPlane(ctx, *list, player->GetHandle());
                     } } }) {
                if (wrong.empty()) {
                    wrong = next();
                }
            }
            {
                const RE::BSAutoWriteLock lock{ list->extraRWLock };
                list->extraData.RemoveAllDefault(true);
            }
            delete list;
            return wrong.empty() ? Step::pass("each step leaves its extra as its fields and the tested getters say") : Step::fail(wrong);
        }

        // ---- R14/save-extra-writers: the extras' SaveGame on extras laid out by the probe, into its own buffer, against the
        //      bytes the tested BGSSaveGameBuffer writers make for the same values

        class OwnBuffer
        {
        public:
            OwnBuffer()
            {
                static REL::Relocation<void* (*)(void*)> ctor{ RE::BGSSaveGameBuffer::ConstructorID };
                _buffer = static_cast<RE::BGSSaveGameBuffer*>(ctor(_storage.data()));
                _buffer->ExpandBuffer(256);
            }

            OwnBuffer(const OwnBuffer&) = delete;
            OwnBuffer& operator=(const OwnBuffer&) = delete;

            ~OwnBuffer()
            {
                static REL::Relocation<void (*)(void*)> dtor{ RE::BGSSaveGameBuffer::DestructorID };
                dtor(_buffer);
            }

            RE::BGSSaveGameBuffer* get() const
            {
                return _buffer;
            }

            // the engine's writers take the save's form buffer; they only use its BGSSaveGameBuffer part
            RE::BGSSaveFormBuffer* asForm() const
            {
                return reinterpret_cast<RE::BGSSaveFormBuffer*>(_buffer);
            }

            std::vector<std::uint8_t> take()
            {
                const auto* data = static_cast<const std::uint8_t*>(_buffer->buffer);
                std::vector<std::uint8_t> bytes(data, data + _buffer->bufferPosition);
                _buffer->bufferPosition = 0;
                return bytes;
            }

        private:
            alignas(8) std::array<std::byte, sizeof(RE::BGSSaveGameBuffer)> _storage{};
            RE::BGSSaveGameBuffer* _buffer = nullptr;
        };

        /**
         * The expected bytes, built from the tested writers' pieces and raw values.
         */
        class Expected
        {
        public:
            explicit Expected(OwnBuffer& a_reference)
                : _reference(a_reference)
            {}

            Expected& form(RE::TESForm* a_form)
            {
                _reference.get()->SaveFormID(a_form);
                return append(_reference.take());
            }

            Expected& formID(const std::uint32_t a_formID)
            {
                _reference.get()->SaveFormID(a_formID);
                return append(_reference.take());
            }

            Expected& count(const std::uint32_t a_value)
            {
                _reference.get()->SaveVariableSizedValue(a_value);
                return append(_reference.take());
            }

            template <class T>
            Expected& raw(const T a_value)
            {
                std::array<std::uint8_t, sizeof(T)> bytes{};
                std::memcpy(bytes.data(), &a_value, sizeof(T));
                return append({ bytes.begin(), bytes.end() });
            }

            const std::vector<std::uint8_t>& bytes() const
            {
                return _bytes;
            }

        private:
            Expected& append(const std::vector<std::uint8_t>& a_more)
            {
                _bytes.insert(_bytes.end(), a_more.begin(), a_more.end());
                return *this;
            }

            OwnBuffer& _reference;
            std::vector<std::uint8_t> _bytes;
        };

        /**
         * An extra of class T laid out by hand: zeroed, its vtable written, its fields put by offset.
         */
        template <class T>
        struct OwnExtra
        {
            OwnExtra()
            {
                const REL::Relocation<std::uintptr_t> vtable{ T::VTABLE[0] };
                put(bytes.data(), 0, vtable.address());
                put(bytes.data(), 0x12, static_cast<std::uint8_t>(T::TYPE));
            }

            T* get()
            {
                return reinterpret_cast<T*>(bytes.data());
            }

            alignas(8) std::array<std::byte, (sizeof(T) < 0x40 ? std::size_t{ 0x40 } : sizeof(T))> bytes{};
        };

        std::optional<std::string> compareWriter(Context& ctx, const char* a_what, OwnBuffer& a_out, const Expected& a_expected)
        {
            const auto got = a_out.take();
            ctx.note(a_what, std::format("wrote {}, expected {}", hex(got), hex(a_expected.bytes())));
            if (got != a_expected.bytes()) {
                return std::format("{} wrote {}, not {}", a_what, hex(got), hex(a_expected.bytes()));
            }
            return std::nullopt;
        }

        Step writersStep(Context& ctx)
        {
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!manager || manager->simulatedMode || !player) {
                return Step::fail("no save manager or player, or the manager only measures (simulatedMode)");
            }
            OwnBuffer out;
            OwnBuffer reference;
            const auto playerID = player->GetFormID();
            std::vector<std::optional<std::string>> checks;

            // ExtraBendableSplineParams: its 0x18 bytes as they are
            {
                OwnExtra<RE::ExtraBendableSplineParams> extra;
                const std::array<float, 5> params{ 0.5F, 2.0F, 1.0F, 2.0F, 3.0F };
                std::memcpy(extra.bytes.data() + 0x18, params.data(), sizeof(params));
                put(extra.bytes.data(), 0x2C, std::uint32_t{ 1 });
                extra.get()->SaveGame(out.asForm());
                Expected want{ reference };
                for (std::size_t offset = 0x18; offset < 0x30; offset += 4) {
                    want.raw(at<std::uint32_t>(extra.bytes.data(), offset));
                }
                checks.push_back(compareWriter(ctx, "ExtraBendableSplineParams::SaveGame", out, want));
            }
            // ExtraPowerLinks: the count, then each link's form ID and type
            {
                OwnExtra<RE::ExtraPowerLinks> extra;
                std::array<RE::ExtraPowerLinks::Element, 2> links{ { { 0x7, 5 }, { playerID, 9 } } };
                put(extra.bytes.data(), 0x18, links.data());
                put(extra.bytes.data(), 0x20, std::uint32_t{ 2 });
                put(extra.bytes.data(), 0x28, std::uint32_t{ 2 });
                extra.get()->SaveGame(out.asForm());
                Expected want{ reference };
                want.count(2).formID(0x7).raw(std::uint32_t{ 5 }).formID(playerID).raw(std::uint32_t{ 9 });
                checks.push_back(compareWriter(ctx, "ExtraPowerLinks::SaveGame", out, want));
            }
            // ExtraPowerArmor: an empty frame handle (a null form), then the state byte
            {
                OwnExtra<RE::ExtraPowerArmor> extra;
                put(extra.bytes.data(), 0x1C, std::int32_t{ -1 });
                put(extra.bytes.data(), 0x28, std::int8_t{ 3 });
                extra.get()->SaveGame(out.asForm());
                Expected want{ reference };
                want.form(nullptr).raw(std::uint8_t{ 3 });
                checks.push_back(compareWriter(ctx, "ExtraPowerArmor::SaveGame", out, want));
            }
            // ExtraRadioRepeater: an empty transmitter handle, the two radii, the unlimited byte
            {
                OwnExtra<RE::ExtraRadioRepeater> extra;
                put(extra.bytes.data(), 0x1C, 100.5F);
                put(extra.bytes.data(), 0x20, 250.25F);
                put(extra.bytes.data(), 0x24, std::uint8_t{ 1 });
                extra.get()->SaveGame(out.asForm());
                Expected want{ reference };
                want.form(nullptr).raw(100.5F).raw(250.25F).raw(std::uint8_t{ 1 });
                checks.push_back(compareWriter(ctx, "ExtraRadioRepeater::SaveGame", out, want));
            }
            // ExtraRadioReceiver: the floats at +0x20 and +0x24, the byte at +0x28, the form at +0x18's ID
            {
                OwnExtra<RE::ExtraRadioReceiver> extra;
                put(extra.bytes.data(), 0x18, static_cast<RE::TESForm*>(player));
                put(extra.bytes.data(), 0x20, 1.5F);
                put(extra.bytes.data(), 0x24, -2.0F);
                put(extra.bytes.data(), 0x28, std::uint8_t{ 1 });
                extra.get()->SaveGame(out.asForm());
                Expected want{ reference };
                want.raw(1.5F).raw(-2.0F).raw(std::uint8_t{ 1 }).formID(playerID);
                checks.push_back(compareWriter(ctx, "ExtraRadioReceiver::SaveGame", out, want));
            }
            // ExtraLinkedRef: one link in place (capacity's high bit), no keyword, kept by form ID (transientRefs)
            {
                OwnExtra<RE::ExtraLinkedRef> extra;
                put(extra.bytes.data(), 0x18, std::uint32_t{ 0x80000001 });
                put(extra.bytes.data(), 0x28, std::uint64_t{ playerID });
                put(extra.bytes.data(), 0x30, std::uint32_t{ 1 });
                put(extra.bytes.data(), 0x38, std::uint8_t{ 1 });
                extra.get()->SaveGame(out.asForm());
                Expected want{ reference };
                want.count(1).form(nullptr).formID(playerID);
                checks.push_back(compareWriter(ctx, "ExtraLinkedRef::SaveGame", out, want));
            }
            if (const auto wrong = firstOf(checks)) {
                return Step::fail(*wrong);
            }
            return Step::pass("each writer's bytes are the tested writers' bytes for the extra's fields");
        }

        // ---- R14/save-extra-ragdoll: SetRagDollData's steps watched on a list of the probe's own for a settler of its own,
        //      then Copy, Compare, CreateRagDollBoneArray, UpdateDataFromReference and UpdateRagDollDataFromNode called on
        //      poses of the probe's own

        re::WatchSpec updateFromReferenceSpec()
        {
            return { .binding = "RagDollData::UpdateDataFromReference",
                .function = addressOf(REL::VariantID(398572, 2194770, 0x1F0EB0)),
                .prologues = { "40564883EC20", "40554883EC30", "40554883EC30", "40564883EC20" } };
        }

        re::WatchSpec createBonesSpec()
        {
            return { .binding = "RagDollData::CreateRagDollBoneArray",
                .function = addressOf(REL::RelocationID(1379903, 2194773)),
                .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        re::WatchSpec fromNodeSpec()
        {
            return { .binding = "RagDollData::UpdateRagDollDataFromNode",
                .function = addressOf(REL::RelocationID(50018, 2194774)),
                .prologues = { "48895C2418", "48895C2420", "48895C2420", "48895C2418" } };
        }

        struct RagdollState
        {
            RE::ObjectRefHandle settler;
        };

        bool calledOn(const re::Watch& a_watch, const void* a_this, const void* a_arg)
        {
            for (const auto& call : a_watch.recent()) {
                if (ptr(call.args[0]) == a_this && (!a_arg || ptr(call.args[1]) == a_arg)) {
                    return true;
                }
            }
            return false;
        }

        std::string checkPoses(Context& ctx, RE::TESObjectREFR& a_settler, RE::RagDollData& a_engine)
        {
            std::string wrong;
            // Copy into a pose of the probe's own, and Compare both ways
            RE::RagDollData copy{};
            copy.Copy(&a_engine);
            const auto bytes = static_cast<std::size_t>(a_engine.boneCount) * sizeof(RE::RagDollBone);
            const bool copied = copy.boneCount == a_engine.boneCount && copy.boneArray && copy.boneArray != a_engine.boneArray &&
                                std::memcmp(copy.boneArray, a_engine.boneArray, bytes) == 0 && f4cf::common::fEqual(copy.bip01Rot.z, a_engine.bip01Rot.z);
            // Compare answers "differs": false only for an equal pose, true for a null one
            const bool same = !copy.Compare(&a_engine);
            const bool nullDiffers = copy.Compare(nullptr);
            if (copy.boneArray) {
                copy.boneArray[0].bonePos.x += 10.0F;
            }
            const bool differs = copy.Compare(&a_engine);
            ctx.note("copy and compare",
                std::format("copied {} bones {}, equal gives {}, null gives {}, a moved bone gives {}", copy.boneCount, copied, !same, nullDiffers, differs));
            if (!copied || !same || !nullDiffers || !differs) {
                wrong = "Copy doesn't make an equal pose of its own, or Compare doesn't say when they differ";
            }
            // CreateRagDollBoneArray and UpdateDataFromReference on another pose of the probe's own
            RE::RagDollData built{};
            built.CreateRagDollBoneArray(&a_settler);
            bool ids = built.boneCount == a_engine.boneCount && built.boneArray;
            for (std::uint32_t i = 0; ids && i < built.boneCount; ++i) {
                ids = built.boneArray[i].boneID == a_engine.boneArray[i].boneID;
            }
            const bool updated = built.UpdateDataFromReference(&a_settler);
            auto* root = a_settler.Get3D();
            auto* node = root ? root->IsNode() : nullptr;
            std::uint32_t index = 0;
            const bool fromNode = node && built.UpdateRagDollDataFromNode(node, index, false);
            ctx.note("built pose",
                std::format("{} bones (the engine's {}), IDs alike {}, UpdateDataFromReference {}, UpdateRagDollDataFromNode {} to index {}",
                    built.boneCount,
                    a_engine.boneCount,
                    ids,
                    updated,
                    fromNode,
                    index));
            if (wrong.empty() && (!ids || !updated || !fromNode || index != built.boneCount)) {
                wrong = "CreateRagDollBoneArray / UpdateDataFromReference / UpdateRagDollDataFromNode don't give the engine's bones";
            }
            RE::free(copy.boneArray);
            RE::free(built.boneArray);
            return wrong;
        }

        Step ragdollStep(Context& ctx)
        {
            constexpr std::uint32_t LOAD_FRAMES = 900;
            auto& state = ctx.state<RagdollState>();
            if (ctx.step() == 0) {
                state.settler = placeSettler(ctx);
                return state.settler ? Step::next() : Step::fail("no settler placed");
            }
            const auto settler = state.settler.get();
            if (!settler || !settler->Get3D()) {
                if (ctx.frame() < LOAD_FRAMES) {
                    return Step::next();
                }
                removeSettler(ctx, state.settler);
                return Step::fail("the settler's 3D never loaded");
            }
            auto& update = re::installWatch(updateFromReferenceSpec());
            auto& create = re::installWatch(createBonesSpec());
            auto& node = re::installWatch(fromNodeSpec());
            std::string wrong;
            for (const auto* watch : { &update, &create, &node }) {
                if (!watch->written()) {
                    wrong = "no hook: " + watch->failure();
                }
            }
            auto* list = new RE::ExtraDataList();
            if (wrong.empty()) {
                update.clear();
                create.clear();
                node.clear();
                list->SetRagDollData(settler.get());
                auto* data = list->GetRagDollData();
                const bool watched = data && calledOn(update, data, settler.get()) && calledOn(create, data, settler.get()) && calledOn(node, data, nullptr);
                ctx.note("SetRagDollData",
                    std::format("{} bones; UpdateDataFromReference {} calls, CreateRagDollBoneArray {}, UpdateRagDollDataFromNode {}, all on the extra's pose {}",
                        data ? data->boneCount : 0,
                        update.calls(),
                        create.calls(),
                        node.calls(),
                        watched));
                if (!data || data->boneCount == 0 || !data->boneArray || !watched) {
                    wrong = "SetRagDollData's pose wasn't made through UpdateDataFromReference, CreateRagDollBoneArray and UpdateRagDollDataFromNode";
                } else {
                    wrong = checkPoses(ctx, *settler, *data);
                }
            }
            {
                const RE::BSAutoWriteLock lock{ list->extraRWLock };
                list->extraData.RemoveAllDefault(true);
            }
            delete list;
            removeSettler(ctx, state.settler);
            return wrong.empty() ? Step::pass("the engine builds the pose through the three steps; the probe's own poses copy, compare and rebuild alike") : Step::fail(wrong);
        }

        // ---- R14/save-extra-save-load: a save of the probe's own and its load, every save and load step of the family
        //      watched while the engine runs it; a reference of the probe's own carries five extras through it

        /**
         * What the watches' after-checks saw, kept for the whole session (the hooks stay).
         */
        struct Tally
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uint32_t> bad{ 0 };
            std::atomic<std::uint32_t> own{ 0 };
            std::atomic<std::uint64_t> ownTarget{ 0 };
            std::mutex lock;
            std::string firstBad;

            void reset(const std::uint64_t a_ownTarget = 0)
            {
                calls = 0;
                bad = 0;
                own = 0;
                ownTarget = a_ownTarget;
                const std::scoped_lock guard(lock);
                firstBad.clear();
            }

            void wrong(std::string a_why)
            {
                if (bad++ == 0) {
                    const std::scoped_lock guard(lock);
                    firstBad = std::move(a_why);
                }
            }

            std::string text()
            {
                const std::scoped_lock guard(lock);
                return std::format("{} calls, {} wrong{}{}, {} on the probe's own", calls.load(), bad.load(), firstBad.empty() ? "" : ": ", firstBad, own.load());
            }
        };

        struct Writer
        {
            const char* binding;
            const char* cls;
            int og;
            int ng;
            std::array<std::string_view, 4> prologues;
        };

        // the writers ExtraDataList::SaveGame calls (each its only caller)
        constexpr std::array<Writer, 10> WRITERS{ {
            { "ExtraAliasInstanceArray::SaveGame", "ExtraAliasInstanceArray", 1301296, 2191298, { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" } },
            { "ExtraBendableSplineParams::SaveGame", "ExtraBendableSplineParams", 1388613, 2191395, { "4883EC38488BC2", "4883EC38488BC2", "4883EC38488BC2", "4883EC38488BC2" } },
            { "ExtraKeywords::SaveGame", "ExtraKeywords", 1265117, 2191404, { "488BC45553", "488BC45553", "488BC45553", "488BC45553" } },
            { "ExtraLinkedRef::SaveGame", "ExtraLinkedRef", 1126706, 2191124, { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
            { "ExtraPowerArmor::SaveGame", "ExtraPowerArmor", 771456, 2191411, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
            { "ExtraPowerLinks::SaveGame", "ExtraPowerLinks", 366971, 2191132, { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
            { "ExtraRadioReceiver::SaveGame", "ExtraRadioReceiver", 449959, 2191426, { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
            { "ExtraRadioRepeater::SaveGame", "ExtraRadioRepeater", 515965, 2191429, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
            { "ExtraTextDisplayData::SaveGame", "ExtraTextDisplayData", 1520345, 2191326, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
            { "Workshop::ExtraData::SaveGame", "ExtraData", 1460918, 2195010, { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
        } };

        enum Step_ : std::size_t
        {
            kListSave,
            kListLoad,
            kAliasLoad,
            kHavok,
            kProcessLists,
            kDelayedScript,
            kTransCount,
            kFirstWriter,
            kTallies = kFirstWriter + WRITERS.size()
        };

        std::array<Tally, kTallies>& tallies()
        {
            static std::array<Tally, kTallies> all;
            return all;
        }

        re::WatchSpec writerSpec(const Writer& a_writer)
        {
            return { .binding = a_writer.binding, .function = addressOf(REL::RelocationID(a_writer.og, a_writer.ng)), .prologues = a_writer.prologues };
        }

        std::vector<re::WatchSpec> saveLoadSpecs()
        {
            const auto base = REL::Module::get().base();
            static const std::array<std::array<std::uintptr_t, 2>, 4> DELAYED_SITES{
                { { 0x3EB99B, 0x4F6570 }, { 0x49D627, 0x5707B9 }, { 0x4F1897, 0x5C4A69 }, { 0x3D3C4B, 0x4DF610 } }
            };
            std::vector<std::uintptr_t> delayed;
            for (const auto rva : DELAYED_SITES[re::runtimeIndex()]) {
                delayed.push_back(base + rva);
            }
            std::vector<re::WatchSpec> specs{
                { .binding = "ExtraDataList::SaveGame",
                    .function = addressOf(REL::RelocationID(605470, 2190663)),
                    .prologues = { "48894C2408", "48894C2408", "48894C2408", "48894C2408" } },
                { .binding = "ExtraDataList::InitLoadGame",
                    .function = addressOf(REL::RelocationID(1556712, 2190665)),
                    .prologues = { "405556574154", "48895C2408", "48895C2408", "405556574154" } },
                { .binding = "BGSRefAliasInstanceData::LoadGame",
                    .function = addressOf(REL::RelocationID(1414277, 2191283)),
                    .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                { .binding = "ExtraDataList::RestoreSavedHavokData",
                    .function = addressOf(REL::RelocationID(219894, 2190495)),
                    .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                { .binding = "ProcessLists::ReferDestructorNullOut",
                    .function = addressOf(REL::RelocationID(401853, 2234045)),
                    .prologues = { "4889542410", "4889542410", "4889542410", "4889542410" } },
                // its start is a branch on every runtime: a watch on each of its two calls
                { .binding = "Script::RemoveDelayedScriptActionReference", .function = addressOf(REL::RelocationID(314166, 2204307)), .sites = delayed },
                { .binding = "ExtraDataList::GetTransCellCount",
                    .function = addressOf(REL::VariantID(855089, 2190183, 0x8AD40)),
                    .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
            };
            for (const auto& writer : WRITERS) {
                specs.push_back(writerSpec(writer));
            }
            return specs;
        }

        /**
         * The after-checks: each call's objects by RTTI, read while the call's arguments are live.
         */
        void setChecks(const std::vector<re::Watch*>& a_watches)
        {
            auto& all = tallies();
            a_watches[kListSave]->setAfter([t = &all[kListSave]](const re::WatchCall& a_call) {
                ++t->calls;
                auto* buffer = reinterpret_cast<RE::BGSSaveGameBuffer*>(a_call.args[1]);
                if (const auto name = className(buffer); name != "BGSSaveFormBuffer") {
                    t->wrong("the buffer is a " + name);
                    return;
                }
                const auto* ref = buffer->GetReference();
                if (ref && ref->GetFormID() == t->ownTarget) {
                    // the probe's reference: its own list
                    if (ref->extraList.get() == ptr(a_call.args[0])) {
                        ++t->own;
                    } else {
                        t->wrong("the probe's reference was saved with another list");
                    }
                }
            });
            a_watches[kListLoad]->setAfter([t = &all[kListLoad]](const re::WatchCall& a_call) {
                ++t->calls;
                if (const auto name = className(ptr(a_call.args[1])); name != "BGSLoadFormBuffer") {
                    t->wrong("the buffer is a " + name);
                }
            });
            a_watches[kAliasLoad]->setAfter([t = &all[kAliasLoad]](const re::WatchCall& a_call) {
                ++t->calls;
                const auto* data = static_cast<const RE::BGSRefAliasInstanceData*>(ptr(a_call.args[0]));
                if (const auto name = className(ptr(a_call.args[1])); name != "BGSLoadFormBuffer") {
                    t->wrong("the buffer is a " + name);
                } else if (data->quest && className(data->quest) != "TESQuest") {
                    t->wrong("the entry read has a " + className(data->quest) + " for its quest");
                }
            });
            a_watches[kHavok]->setAfter([t = &all[kHavok]](const re::WatchCall& a_call) {
                ++t->calls;
                const auto* ref = static_cast<const RE::TESObjectREFR*>(ptr(a_call.args[1]));
                if (!ref || ref->extraList.get() != ptr(a_call.args[0])) {
                    t->wrong(std::format("called on a list that isn't {}'s", className(ref)));
                }
            });
            a_watches[kProcessLists]->setAfter([t = &all[kProcessLists]](const re::WatchCall& a_call) {
                ++t->calls;
                if (ptr(a_call.args[0]) != RE::ProcessLists::GetSingleton() || className(ptr(a_call.args[1])).empty()) {
                    t->wrong(std::format("called on {} for a {}", className(ptr(a_call.args[0])), className(ptr(a_call.args[1]))));
                }
            });
            a_watches[kDelayedScript]->setAfter([t = &all[kDelayedScript]](const re::WatchCall& a_call) {
                ++t->calls;
                const auto* form = static_cast<const RE::TESForm*>(ptr(a_call.args[0]));
                if (!form || !form->IsReference()) {
                    t->wrong("called for a " + className(form));
                }
            });
            a_watches[kTransCount]->setAfter([t = &all[kTransCount]](const re::WatchCall& a_call) {
                ++t->calls;
                const auto* list = static_cast<const RE::ExtraDataList*>(ptr(a_call.args[0]));
                const auto* extra = list->GetByType(Type::kCellTransCount);
                const auto field = extra ? at<std::uint32_t>(extra, 0x18) : 0u;
                if (static_cast<std::uint32_t>(a_call.result) != field) {
                    t->wrong(std::format("gave {} for a count of {}", static_cast<std::uint32_t>(a_call.result), field));
                }
            });
            for (std::size_t i = 0; i < WRITERS.size(); ++i) {
                a_watches[kFirstWriter + i]->setAfter([t = &all[kFirstWriter + i], cls = std::string(WRITERS[i].cls)](const re::WatchCall& a_call) {
                    ++t->calls;
                    const auto self = className(ptr(a_call.args[0]));
                    const auto buffer = className(ptr(a_call.args[1]));
                    if (!self.ends_with(cls) || buffer != "BGSSaveFormBuffer") {
                        t->wrong(std::format("called on a {} with a {}", self, buffer));
                    }
                    if (t->ownTarget && a_call.args[0] == t->ownTarget) {
                        ++t->own;
                    }
                });
            }
        }

        constexpr RE::TESFormID BOBBY_PIN = 0xA;
        constexpr const char* OWN_NAME = "REBench R14 save";
        constexpr float OWN_THICKNESS = 2.5F;
        constexpr float OWN_SLACK = 0.25F;

        struct SaveLoadState
        {
            std::string name;
            RE::TESFormID own = 0;
            RE::BGSKeyword* keyword = nullptr;
            int phase = 0;
            int settled = 0;
            std::uint32_t since = 0;
            std::vector<std::string> saved;
        };

        /**
         * Places the probe's misc reference and gives it five extras through the tested setters; their places go to
         * the writers' tallies, so the save's calls on them are counted.
         */
        std::optional<std::string> placeOwn(Context& ctx, SaveLoadState& a_state)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* base = RE::TESForm::GetFormByID(BOBBY_PIN);
            auto* object = base ? base->As<RE::TESBoundObject>() : nullptr;
            const auto& keywords = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>();
            a_state.keyword = keywords.empty() ? nullptr : keywords[0];
            if (!object || !a_state.keyword) {
                return "no bobby pin or keyword";
            }
            auto position = player->data.location;
            position.z += 50.0F;
            const auto handle = f4cf::game::placeInWorld(*object, position, 0.0F);
            const auto ref = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!ref) {
                return "the bobby pin wasn't placed";
            }
            a_state.own = ref->GetFormID();
            ctx.ownRef(a_state.own);
            auto* list = ref->extraList.get();
            if (!list) {
                return "the placed reference has no extra list";
            }
            list->SetOverrideName(OWN_NAME);
            list->AddKeywordOverride(*a_state.keyword, true);
            list->SetLinkedRefData(player, nullptr, false);
            list->AddPowerLink(*player, 3);
            float thickness = OWN_THICKNESS;
            float slack = OWN_SLACK;
            list->SetBendableSplineInfo(&thickness, &slack);
            // the list's setters mark nothing, and ExtraDataList::SaveGame writes an extra only when the reference's change
            // flags meet its type's mask (a table by type, VR 0x9CC97): keywords and spline kRefrExtraGameOnly, linked ref
            // kRefrExtraLinkRef, power links kRefrExtraWorkshop, the name 0x80000400
            ref->AddChange(RE::CHANGE_TYPES::kRefrExtraGameOnly | RE::CHANGE_TYPES::kRefrExtraLinkRef | RE::CHANGE_TYPES::kRefrExtraWorkshop);
            auto& all = tallies();
            for (std::size_t i = 0; i < kTallies; ++i) {
                all[i].reset();
            }
            all[kListSave].ownTarget = a_state.own;
            const std::array<std::pair<std::size_t, Type>, 5> owned{
                { { 1, Type::kBendableSplineParams }, { 2, Type::kKeywords }, { 3, Type::kLinkedRef }, { 5, Type::kPowerLinks }, { 8, Type::kTextDisplayData } }
            };
            for (const auto& [writer, type] : owned) {
                all[kFirstWriter + writer].ownTarget = reinterpret_cast<std::uint64_t>(list->GetByType(type));
            }
            return std::nullopt;
        }

        /**
         * The own reference after the load: each extra holds what the probe gave it, read through the tested getters.
         */
        std::optional<std::string> checkRestored(Context& ctx, const SaveLoadState& a_state)
        {
            auto* form = RE::TESForm::GetFormByID(a_state.own);
            auto* ref = form ? form->IsReference() : nullptr;
            auto* list = ref ? ref->extraList.get() : nullptr;
            if (!list) {
                return "the probe's reference (or its list) isn't there after the load";
            }
            const auto* text = list->GetByType<RE::ExtraTextDisplayData>();
            const bool named = text && std::string_view(text->displayName.c_str()) == OWN_NAME;
            bool has = false;
            const bool keyworded = list->GetKeywordOverride(*a_state.keyword, has) && has;
            const bool linked = list->GetLinkedRef(nullptr) == RE::PlayerCharacter::GetSingleton();
            const bool powered = list->IsPowerLink(RE::PlayerCharacter::GetSingleton()->GetFormID());
            float thickness = 0.0F;
            float slack = 0.0F;
            const bool spline = list->GetBendableSplineInfo(&thickness, &slack) && f4cf::common::fEqual(thickness, OWN_THICKNESS) && f4cf::common::fEqual(slack, OWN_SLACK);
            ctx.note("restored", std::format("name {}, keyword {}, linked {}, power link {}, spline {} ({}, {})", named, keyworded, linked, powered, spline, thickness, slack));
            if (!named || !keyworded || !linked || !powered || !spline) {
                return "the load didn't give the probe's reference back the extras it was saved with";
            }
            return std::nullopt;
        }

        std::optional<std::string> judgeTallies(Context& ctx, const SaveLoadState& a_state)
        {
            auto& all = tallies();
            const std::array<const char*, kFirstWriter> names{ "ExtraDataList::SaveGame",
                "ExtraDataList::InitLoadGame",
                "BGSRefAliasInstanceData::LoadGame",
                "ExtraDataList::RestoreSavedHavokData",
                "ProcessLists::ReferDestructorNullOut",
                "Script::RemoveDelayedScriptActionReference",
                "ExtraDataList::GetTransCellCount" };
            std::optional<std::string> wrong;
            for (std::size_t i = 0; i < kTallies; ++i) {
                const auto* name = i < kFirstWriter ? names[i] : WRITERS[i - kFirstWriter].binding;
                ctx.note(name, all[i].text());
                if (!wrong && all[i].bad > 0) {
                    wrong = std::string(name) + ": " + all[i].text();
                }
            }
            for (const auto& line : a_state.saved) {
                ctx.note("at the save", line);
            }
            if (wrong) {
                return wrong;
            }
            if (all[kListSave].own == 0 || all[kListLoad].calls == 0) {
                return "ExtraDataList::SaveGame never saved the probe's reference, or InitLoadGame never ran";
            }
            for (const std::size_t writer : { 1, 2, 3, 5, 8 }) {
                if (all[kFirstWriter + writer].own == 0) {
                    return std::string(WRITERS[writer].binding) + " never wrote the probe's extra";
                }
            }
            return std::nullopt;
        }

        Step saveLoadStep(Context& ctx)
        {
            constexpr int SETTLING_FRAMES = 60;
            constexpr std::uint32_t SAVING_FRAMES = 1800;
            constexpr std::uint32_t LOAD_FRAMES = 9000;
            auto& state = ctx.state<SaveLoadState>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            const auto specs = saveLoadSpecs();
            std::vector<re::Watch*> watches;
            for (const auto& spec : specs) {
                watches.push_back(&re::installWatch(spec));
            }
            if (ctx.step() == 0) {
                if (!manager || manager->simulatedMode) {
                    return Step::fail("no save manager, or it only measures");
                }
                for (std::size_t i = 0; i < watches.size(); ++i) {
                    if (!watches[i]->written()) {
                        return Step::fail(std::format("no hook on {}: {}", specs[i].binding, watches[i]->failure()));
                    }
                }
                if (const auto wrong = placeOwn(ctx, state)) {
                    return Step::fail(*wrong);
                }
                setChecks(watches);
                state.since = ctx.frame();
                return Step::next();
            }
            auto& all = tallies();
            switch (state.phase) {
            case 0: // let the reference settle, then save
                if (ctx.frame() - state.since < 10) {
                    return Step::next();
                }
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                state.phase = 1;
                return Step::next();
            case 1: // the save written: what it called, then the load
            {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
                if (state.settled < SETTLING_FRAMES) {
                    return ctx.frame() < SAVING_FRAMES ? Step::next() : Step::fail(std::format("the save wasn't written, the last is {}", recent ? recent : "none"));
                }
                for (std::size_t i = 0; i < kTallies; ++i) {
                    if (all[i].calls > 0) {
                        state.saved.push_back(std::format("{}: {} calls", specs[i].binding, all[i].calls.load()));
                    }
                }
                state.phase = 2;
                state.settled = 0;
                state.since = ctx.frame();
                RE::Console::ExecuteCommand(std::format("load \"{}\"", state.name).c_str());
                return Step::next();
            }
            default: // the load done: the reference back with its extras
                break;
            }
            state.settled = all[kListLoad].calls > 0 && isInWorld() ? state.settled + 1 : 0;
            if (state.settled < SETTLING_FRAMES) {
                return ctx.frame() - state.since < LOAD_FRAMES ? Step::next() : Step::fail("the load never finished");
            }
            const auto restored = checkRestored(ctx, state);
            if (auto* form = RE::TESForm::GetFormByID(state.own); form && form->IsReference()) {
                auto* ref = form->IsReference();
                ctx.destroyRef(state.own, [&] {
                    f4cf::game::deleteReference(*ref);
                });
            }
            ctx.destroySave(state.name, [&] {
                manager->DeleteSaveFile(state.name.c_str());
            });
            if (const auto wrong = judgeTallies(ctx, state)) {
                return Step::fail(*wrong);
            }
            if (restored) {
                return Step::fail(*restored);
            }
            return Step::pass("the save wrote the probe's reference and its five extras through the watched writers; the load read them back");
        }

        // ---- R14/save-extra-record-load: ExtraDataList::Load watched from plugin load, on each reference record

        re::WatchSpec recordLoadSpec()
        {
            return { .binding = "ExtraDataList::Load",
                .function = addressOf(REL::VariantID(39694, 2190101, 0x83500)),
                .prologues = { "48895C2408", "488BC448895808", "488BC448895808", "48895C2408" } };
        }

        Tally& recordLoadTally()
        {
            static Tally tally;
            return tally;
        }

        void recordLoadAtLoad()
        {
            auto& watch = re::installWatch(recordLoadSpec(), true);
            if (!watch.written()) {
                logger::warn("REBench load watch ExtraDataList::Load: {}", watch.failure());
                return;
            }
            // TESObjectREFR::Load passes the reference's own list (VR 0x3D537D: rcx = [ref + 0x100], r8 = ref), the cell's
            // record loader the cell's (VR 0x394476: rcx = [cell + 0x48])
            watch.setAfter([](const re::WatchCall& a_call) {
                auto& tally = recordLoadTally();
                ++tally.calls;
                const auto* form = static_cast<const RE::TESForm*>(ptr(a_call.args[2]));
                const RE::ExtraDataList* owner = nullptr;
                if (const auto* ref = form ? form->IsReference() : nullptr) {
                    owner = ref->extraList.get();
                } else if (form && form->GetFormType() == RE::ENUM_FORM_ID::kCELL) {
                    owner = static_cast<const RE::TESObjectCELL*>(form)->extraList.get();
                }
                if (owner && owner == ptr(a_call.args[0])) {
                    ++tally.own;
                } else {
                    tally.wrong("called for a " + className(form) + " with another list");
                }
            });
        }

        Step recordLoadStep(Context& ctx)
        {
            const auto& watch = re::installWatch(recordLoadSpec(), true);
            if (!watch.written()) {
                return Step::fail("no hook: " + watch.failure());
            }
            auto& tally = recordLoadTally();
            ctx.note("ExtraDataList::Load",
                std::format("{} calls, {} on the record's own list (a reference's or a cell's), {} not", tally.calls.load(), tally.own.load(), tally.bad.load()));
            if (tally.calls == 0) {
                return Step::skip("no reference record loaded since the plugin loaded");
            }
            if (tally.bad > 0 || tally.own == 0) {
                return Step::fail("ExtraDataList::Load: " + tally.text());
            }
            return Step::pass("every record's extra data loaded into its reference's or cell's own list");
        }
    }

    REBENCH_PROBE("R14", "save-extra-list-steps", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ExtraDataList's Inc/Dec/GetTransCellCount, Add/RemoveLargeRefOwnerCell, Set/GetDistantDataNormal, UpdateDistantData(null), "
                           "GetOrCreateMissingIDExtra and SetLinkedPlaneRef on a list of the probe's own: each extra by its class and fields" },
        listStepsStep);

    REBENCH_PROBE("R14", "save-extra-writers", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "The SaveGame writers of ExtraBendableSplineParams, ExtraPowerLinks, ExtraPowerArmor, ExtraRadioRepeater, ExtraRadioReceiver and "
                           "ExtraLinkedRef on extras laid out by the probe, into its own buffer: the bytes the tested BGSSaveGameBuffer writers make" },
        writersStep);

    REBENCH_PROBE("R14", "save-extra-ragdoll", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1200,
            .description = "PLACES A SETTLER: SetRagDollData on a list of the probe's own runs UpdateDataFromReference, CreateRagDollBoneArray and "
                           "UpdateRagDollDataFromNode on the extra's pose; Copy, Compare and the three on poses of the probe's own; the settler deleted" },
        ragdollStep);

    REBENCH_PROBE("R14", "save-extra-save-load", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "SAVES AND LOADS: a bobby pin of the probe's own with five extras (marked changed for them), a save of its own and its load: "
                           "ExtraDataList::SaveGame and the "
                           "extras' writers on it, InitLoadGame, BGSRefAliasInstanceData::LoadGame, RestoreSavedHavokData, ReferDestructorNullOut, "
                           "RemoveDelayedScriptActionReference, GetTransCellCount watched; the extras back after the load; the pin and the save deleted" },
        saveLoadStep);

    REBENCH_PROBE("R14", "save-extra-record-load", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "ExtraDataList::Load, watched from plugin load: each call reads a reference's or a cell's record into that form's own list",
            .atLoad = recordLoadAtLoad },
        recordLoadStep);
}

// r14 save/vm: the Papyrus VM's object lifecycle and save/load, the linker's type steps, the debug dumps, the
// GameScript natives' bodies and SetMotionTypeFunctor's slots.

namespace re_bench::probe::r14_save_vm
{
    namespace
    {
        using namespace d_common;

        constexpr RE::TESFormID PLAYER_REF = 0x14;
        constexpr RE::TESFormID CAPS = 0x0F;
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr int SETTLING_FRAMES = 60;
        constexpr std::uint32_t SAVING_FRAMES = 1800;
        constexpr std::uint32_t LOAD_FRAMES = 9000;

        template <class ID>
        std::uintptr_t addressOf(const ID& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        std::uint64_t asArg(const void* a_object)
        {
            return reinterpret_cast<std::uint64_t>(a_object);
        }

        RE::BSTSmartPointer<RE::BSScript::IVirtualMachine> virtualMachine()
        {
            auto* game = RE::GameVM::GetSingleton();
            return game ? game->GetVM() : nullptr;
        }

        /**
         * The VM as the engine's save code passes it: its IVMSaveLoadInterface base (the game's VirtualMachine holds it
         * at +0x18), by address only.
         */
        const void* saveLoadInterface(RE::BSScript::IVirtualMachine& a_vm)
        {
            auto& internal = static_cast<RE::BSScript::Internal::VirtualMachine&>(a_vm);
            return static_cast<RE::BSScript::IVMSaveLoadInterface*>(std::addressof(internal));
        }

        bool isInWorld()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetParentCell() && !RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
        }

        // ---- the watch specs: CL's relocation of each binding, the prologue read off the four exes (og, ng, ae, vr); every
        //      start has int3 padding before it

        re::WatchSpec objectPreSaveSpec()
        {
            return { .binding = "BSScript::Object::PreSave",
                .function = addressOf(REL::RelocationID(216040, 2314432)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec variablePreSaveSpec()
        {
            return { .binding = "BSScript::Variable::PreSave",
                .function = addressOf(REL::RelocationID(287744, 2314479)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec addToTypeTableSpec()
        {
            return { .binding = "BSScript::Internal::WritableTypeTable::AddToTypeTable",
                .function = addressOf(REL::RelocationID(1432949, 2314820)),
                .prologues = { "405356574155", "4053574156", "4053574156", "405356574155" } };
        }

        re::WatchSpec saveObjectSpec()
        {
            return { .binding = "BSScript::Object::SaveObject",
                .function = addressOf(REL::RelocationID(999940, 2314433)),
                .prologues = { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" } };
        }

        re::WatchSpec saveEmptyObjectSpec()
        {
            return { .binding = "BSScript::Object::SaveEmptyObject",
                .function = addressOf(REL::RelocationID(240371, 2314434)),
                .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        re::WatchSpec loadObjectSpec()
        {
            return { .binding = "BSScript::Object::LoadObject",
                .function = addressOf(REL::RelocationID(745082, 2314435)),
                .prologues = { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" } };
        }

        re::WatchSpec copyFromLinkedDataSpec()
        {
            return { .binding = "BSScript::ObjectTypeInfo::CopyFromLinkedData",
                .function = addressOf(REL::RelocationID(210398, 2314545)),
                .prologues = { "4C89442418", "4C89442418", "4C89442418", "4C89442418" } };
        }

        re::WatchSpec typeClearSpec()
        {
            return { .binding = "BSScript::ObjectTypeInfo::Clear",
                .function = addressOf(REL::RelocationID(40343, 2314544)),
                .prologues = { "488BC4885010", "405355574154", "405355574154", "488BC4885010" } };
        }

        re::WatchSpec mergeGroupsSpec()
        {
            return { .binding = "BSScript::ObjectTypeInfo::MergePropertyGroups",
                .function = addressOf(REL::RelocationID(1463971, 2314542)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec mergeGroupsImplSpec()
        {
            return { .binding = "BSScript::ObjectTypeInfo::MergePropertyGroupsImpl",
                .function = addressOf(REL::RelocationID(1100223, 2314547)),
                .prologues = { "4489442418", "4489442418", "4489442418", "4489442418" } };
        }

        re::WatchSpec arrayDumpSpec()
        {
            return { .binding = "BSScript::Array::DumpToLogIfObjIs",
                .function = addressOf(REL::RelocationID(1441254, 2314919)),
                .prologues = { "405556574156", "4053555657", "4053555657", "405556574156" } };
        }

        /**
         * The name of the type a_object's type pointer names (an Object's or a BSTSmartPointer's first qword), read while
         * the call runs.
         */
        std::string typeNameAt(const RE::BSScript::ObjectTypeInfo* a_type)
        {
            if (!a_type) {
                return "no type";
            }
            const auto* name = a_type->GetName();
            return name ? name : "unnamed";
        }

        // ---- R14/save-vm-object: an own script object's lifecycle, with the type's own initial values as the check

        struct Pick
        {
            RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
            std::uint32_t index = 0;
            std::int32_t initial = 0;
            std::string variable;
        };

        /**
         * A linked type with an Int variable whose initial value isn't 0 (GetVariableInitialValue), read from the VM's
         * type map under its lock; skips the ones in a_tried.
         */
        std::optional<Pick> pickType(RE::BSScript::IVirtualMachine& a_vm, const std::vector<std::string>& a_tried)
        {
            auto& internal = static_cast<RE::BSScript::Internal::VirtualMachine&>(a_vm);
            const RE::BSAutoLock lock{ internal.typeInfoLock };
            for (const auto& [name, type] : internal.objectTypeMap) {
                if (!type || !type->Valid() || std::ranges::find(a_tried, std::string(name.c_str())) != a_tried.end()) {
                    continue;
                }
                const auto count = type->GetVariableCount();
                for (std::uint32_t i = 0; i < count && count < 64; ++i) {
                    const auto* info = type->GetVariableFromIndex(i);
                    if (!info || info->type.GetRawType() != RE::BSScript::TypeInfo::RawType::kInt) {
                        continue;
                    }
                    RE::BSScript::Variable value;
                    if (type->GetVariableInitialValue(info->name, value, true) && value.is<std::int32_t>() && RE::BSScript::get<std::int32_t>(value) != 0) {
                        return Pick{ type, i, RE::BSScript::get<std::int32_t>(value), info->name.c_str() };
                    }
                }
            }
            return std::nullopt;
        }

        std::optional<std::int32_t> intOf(const RE::BSScript::Variable& a_variable)
        {
            if (!a_variable.is<std::int32_t>()) {
                return std::nullopt;
            }
            return RE::BSScript::get<std::int32_t>(a_variable);
        }

        /**
         * Records the text of each LogEvent that carries a_marker while it is registered.
         */
        struct DumpSink : RE::BSTEventSink<RE::BSScript::LogEvent>
        {
            std::string marker;
            std::vector<std::string> texts;

            RE::BSEventNotifyControl ProcessEvent(const RE::BSScript::LogEvent& a_event, RE::BSTEventSource<RE::BSScript::LogEvent>*) override
            {
                RE::BSFixedString text;
                a_event.errorMsg.GetErrorMsg(text);
                if (text.c_str() && std::string_view(text.c_str()).contains(marker)) {
                    texts.emplace_back(text.c_str());
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        Step objectStep(Context& ctx)
        {
            using namespace RE::BSScript;
            const auto vm = virtualMachine();
            if (!vm || className(vm.get()) != "BSScript::Internal::VirtualMachine") {
                return Step::fail("the VM is a " + (vm ? className(vm.get()) : std::string("null")));
            }
            std::vector<std::string> tried;
            std::optional<Pick> pick;
            RE::BSTSmartPointer<Object> object;
            for (int attempt = 0; attempt < 8 && !object; ++attempt) {
                pick = pickType(*vm, tried);
                if (!pick) {
                    break;
                }
                tried.push_back(pick->type->GetName());
                if (!vm->CreateObject(RE::BSFixedString(pick->type->GetName()), object) || !object || object->type.get() != pick->type.get()) {
                    object.reset();
                }
            }
            if (!object) {
                return Step::skip("no linked type with a non-zero Int initial value the VM would make an object of");
            }
            ctx.note("type", std::format("{} variable {} '{}' initial {}", pick->type->GetName(), pick->index, pick->variable, pick->initial));
            auto* variables = object->variables;
            auto& held = variables[pick->index];
            const std::uint32_t remaining = object->remainingPropsToInit;
            std::string wrong;
            if (!object->IsConstructed() || intOf(held) != pick->initial) {
                return Step::fail("CreateObject's object isn't constructed with the initial value");
            }
            // Reset: the variables back to the type's initial values, remainingPropsToInit set
            held = static_cast<std::int32_t>(pick->initial + 1000);
            object->Reset(remaining + 3);
            if (!object->IsConstructed() || intOf(held) != pick->initial || object->remainingPropsToInit != remaining + 3) {
                wrong += std::format(" Reset: constructed {} value {} remaining {}",
                    object->IsConstructed(),
                    intOf(held).value_or(-1),
                    static_cast<std::uint32_t>(object->remainingPropsToInit));
            }
            object->Reset(remaining);
            // DestructVariables clears constructed and initialized; Construct builds the variables again
            held = static_cast<std::int32_t>(pick->initial + 2000);
            object->DestructVariables();
            const bool destructed = !object->IsConstructed() && !object->IsInitialized();
            object->Construct();
            if (!destructed || !object->IsConstructed() || intOf(held) != pick->initial) {
                wrong += std::format(" DestructVariables/Construct: cleared {} constructed {} value {}", destructed, object->IsConstructed(), intOf(held).value_or(-1));
            }
            // the reset lock: bit 0 of lockStructure
            const auto lockBits = [&] {
                return reinterpret_cast<std::uintptr_t>(object->lockStructure);
            };
            const auto lockBefore = lockBits();
            object->LockForReset();
            const auto locked = lockBits();
            object->UnlockForReset();
            if ((lockBefore & 1) != 0 || (locked & 1) == 0 || lockBits() != lockBefore) {
                wrong += std::format(" reset lock {:X} -> {:X} -> {:X}", lockBefore, locked, lockBits());
            }
            // ConstructObjectMemberVars into an array of the probe's own
            std::vector<Variable> own(pick->type->GetVariableCount());
            pick->type->ConstructObjectMemberVars(own.data());
            if (intOf(own[pick->index]) != pick->initial) {
                wrong += std::format(" ConstructObjectMemberVars gave {}", intOf(own[pick->index]).value_or(-1));
            }
            // the dumps: the variable holding a second object of the probe's, then an array holding it
            RE::BSTSmartPointer<Object> other;
            if (!vm->CreateObject(RE::BSFixedString(pick->type->GetName()), other) || !other) {
                return Step::fail("the VM made no second object");
            }
            auto& logger = vm->GetErrorLogger();
            const std::string prefix = "REBench R14 save-vm-object";
            DumpSink sink;
            sink.marker = prefix;
            auto& arrayWatch = re::installWatch(arrayDumpSpec());
            if (!arrayWatch.written()) {
                return Step::fail("no hook: " + arrayWatch.failure());
            }
            arrayWatch.clear();
            logger.RegisterSink(std::addressof(sink));
            held = other;
            object->DumpVarsPointingAtObjToLog(prefix.c_str(), other->GetHandle(), logger);
            const auto direct = sink.texts.size();
            RE::BSTSmartPointer<Array> array;
            const bool madeArray = vm->CreateArray(TypeInfo(pick->type.get()), 1, array) && array;
            if (madeArray) {
                array->elements[0] = other;
                held = array;
                object->DumpVarsPointingAtObjToLog(prefix.c_str(), other->GetHandle(), logger);
            }
            logger.UnregisterSink(std::addressof(sink));
            const auto arrayCalls = arrayWatch.recent();
            held = static_cast<std::int32_t>(pick->initial);
            for (std::size_t i = 0; i < sink.texts.size() && i < 2; ++i) {
                ctx.note(std::format("dump line {}", i), sink.texts[i]);
            }
            if (direct == 0) {
                wrong += " DumpVarsPointingAtObjToLog logged nothing for the variable holding the object";
            }
            const bool arraySeen = std::ranges::any_of(arrayCalls, [&](const re::WatchCall& a_call) {
                return a_call.args[0] == asArg(array.get()) && a_call.args[1] == asArg(std::addressof(logger));
            });
            if (!madeArray || !arraySeen || sink.texts.size() <= direct) {
                wrong += std::format(" the array dump: made {}, Array::DumpToLogIfObjIs on it {}, lines {}", madeArray, arraySeen, sink.texts.size() - direct);
            }
            return wrong.empty() ? Step::pass("Reset, DestructVariables, Construct, the reset lock, ConstructObjectMemberVars and both dumps on objects of the probe's own")
                                 : Step::fail("wrong:" + wrong);
        }

        // ---- R14/save-vm-save and save-vm-load: the VM's save writers and the object reader, watched on a save of the probe's own

        struct SaveState
        {
            std::string name;
            bool loading = false;
            int settled = 0;
            std::uint32_t since = 0;
        };

        std::vector<re::WatchSpec> saveSpecs()
        {
            return { objectPreSaveSpec(), variablePreSaveSpec(), addToTypeTableSpec(), saveObjectSpec(), saveEmptyObjectSpec() };
        }

        void keepSaveTexts(const std::vector<re::Watch*>& a_watches)
        {
            // Object::PreSave: the object's type; AddToTypeTable: the type its smart pointer holds; the writers: the storage's class
            keepText(*a_watches[0], [](const re::WatchCall& a_call) {
                const auto* object = reinterpret_cast<const RE::BSScript::Object*>(a_call.args[0]);
                return object ? typeNameAt(object->type.get()) : std::string("null");
            });
            keepText(*a_watches[2], [](const re::WatchCall& a_call) {
                const auto* type = reinterpret_cast<const RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo>*>(a_call.args[1]);
                return type ? typeNameAt(type->get()) : std::string("null");
            });
            keepText(*a_watches[3], [](const re::WatchCall& a_call) {
                return className(reinterpret_cast<const void*>(a_call.args[1]));
            });
            keepText(*a_watches[4], [](const re::WatchCall& a_call) {
                return className(reinterpret_cast<const void*>(a_call.args[0]));
            });
        }

        /**
         * Saves into a new save of the probe's own; true once BGSSaveLoadManager names it as the last save for a second.
         */
        std::optional<Step> waitForSave(Context& ctx, SaveState& a_state)
        {
            const auto* recent = RE::BGSSaveLoadManager::GetSingleton()->mostRecentSaveGame;
            a_state.settled = recent && std::string_view(recent).contains(a_state.name) ? a_state.settled + 1 : 0;
            if (a_state.settled < SETTLING_FRAMES) {
                return ctx.frame() < SAVING_FRAMES ? Step::next() : Step::fail(std::format("the save wasn't written, the last is {}", recent ? recent : "none"));
            }
            return std::nullopt;
        }

        std::optional<std::string> judgeSave(Context& ctx, const std::vector<re::WatchSpec>& a_specs, const std::vector<re::Watch*>& a_watches, const void* a_iface,
            const void* a_vm)
        {
            const auto named = [](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto text = keptText(a_call);
                if (text == "(not kept)" || text == "null" || text == "no type") {
                    return "no type at the call: " + text;
                }
                return std::nullopt;
            };
            const auto storage = [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto text = keptText(a_call);
                if (!text.contains("Storage") && !text.contains("Stream") && !text.contains("Buffer")) {
                    return "the storage is a " + text;
                }
                return std::nullopt;
            };
            std::vector<std::optional<std::string>> checks;
            checks.push_back(judge(ctx, a_specs[0], *a_watches[0], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                return firstOf({ argIs(1, a_iface, "the VM's IVMSaveLoadInterface")(a_call), named(a_call) });
            }));
            checks.push_back(judge(ctx, a_specs[1], *a_watches[1], argIs(1, a_iface, "the VM's IVMSaveLoadInterface")));
            checks.push_back(judge(ctx, a_specs[2], *a_watches[2], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                return firstOf({ argIs(2, a_iface, "the VM's IVMSaveLoadInterface")(a_call), named(a_call) });
            }));
            checks.push_back(judge(ctx, a_specs[3], *a_watches[3], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                if ((a_call.result & 0xFF) != 1) {
                    return std::string("a write failed");
                }
                return firstOf({ argIs(2, a_iface, "the VM's IVMSaveLoadInterface")(a_call), argIs(3, a_vm, "the VM")(a_call), storage(a_call) });
            }));
            checks.push_back(judgeSeen(ctx, a_specs[4], *a_watches[4], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                if ((a_call.result & 0xFF) != 1) {
                    return std::string("a write failed");
                }
                return firstOf({ argIs(1, a_iface, "the VM's IVMSaveLoadInterface")(a_call), storage(a_call) });
            }));
            for (const auto& call : a_watches[3]->recent()) {
                ctx.note("storage", keptText(call));
                break;
            }
            for (const auto& call : a_watches[0]->recent()) {
                ctx.note("a pre-saved object's type", keptText(call));
                break;
            }
            return firstOf(checks);
        }

        Step saveStep(Context& ctx)
        {
            auto& state = ctx.state<SaveState>();
            const auto specs = saveSpecs();
            const auto watches = installAll(ctx, specs);
            const auto vm = virtualMachine();
            if (!vm) {
                return Step::fail("no VM");
            }
            if (ctx.step() == 0) {
                for (const auto* watch : watches) {
                    if (!watch->written()) {
                        return Step::fail("no hook: " + watch->failure());
                    }
                }
                for (auto* watch : watches) {
                    watch->clear();
                }
                keepSaveTexts(watches);
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                return Step::next();
            }
            if (const auto wait = waitForSave(ctx, state)) {
                return *wait;
            }
            ctx.destroySave(state.name, [&] {
                RE::BGSSaveLoadManager::GetSingleton()->DeleteSaveFile(state.name.c_str());
            });
            if (const auto why = judgeSave(ctx, specs, watches, saveLoadInterface(*vm), vm.get())) {
                return Step::fail(*why);
            }
            return Step::pass("the save pre-saved and wrote the VM's objects through the VM's own interfaces");
        }

        Step loadStep(Context& ctx)
        {
            auto& state = ctx.state<SaveState>();
            const auto spec = loadObjectSpec();
            auto& watch = re::installWatch(spec);
            if (ctx.step() == 0) {
                if (!watch.written()) {
                    return Step::fail("no hook: " + watch.failure());
                }
                watch.clear();
                // after each call: the object it read into, and its type
                keepText(watch, [](const re::WatchCall& a_call) {
                    const auto* object = reinterpret_cast<const RE::BSScript::Object*>(a_call.args[0]);
                    return object ? typeNameAt(object->type.get()) : std::string("null object");
                });
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                return Step::next();
            }
            if (!state.loading) {
                if (const auto wait = waitForSave(ctx, state)) {
                    return *wait;
                }
                state.loading = true;
                state.settled = 0;
                state.since = ctx.frame();
                watch.clear();
                RE::Console::ExecuteCommand(std::format("load \"{}\"", state.name).c_str());
                return Step::next();
            }
            state.settled = watch.calls() > 0 && isInWorld() ? state.settled + 1 : 0;
            if (state.settled < SETTLING_FRAMES) {
                return ctx.frame() - state.since < LOAD_FRAMES ? Step::next() : Step::fail("the load never read a script object");
            }
            ctx.destroySave(state.name, [&] {
                RE::BGSSaveLoadManager::GetSingleton()->DeleteSaveFile(state.name.c_str());
            });
            const auto vm = virtualMachine();
            if (!vm) {
                return Step::fail("no VM after the load");
            }
            const auto* iface = saveLoadInterface(*vm);
            std::uint32_t named = 0;
            const auto why = judge(ctx, spec, watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                if ((a_call.result & 0xFF) != 1) {
                    return std::string("a read failed");
                }
                const auto text = keptText(a_call);
                if (text != "null object" && text != "no type" && text != "(not kept)") {
                    ++named;
                }
                return firstOf({ argIs(2, iface, "the VM's IVMSaveLoadInterface")(a_call), argIs(3, vm.get(), "the VM")(a_call) });
            });
            if (why) {
                return Step::fail(*why);
            }
            if (named == 0) {
                return Step::fail("no object read had a type after the read");
            }
            return Step::pass(std::format("{} objects read, {} of the last ones typed after the read", watch.calls(), named));
        }

        // ---- R14/save-vm-linker: a type the VM hasn't loaded, loaded and linked, then reloaded; ShowQuestVars's merge of groups

        // vanilla scripts in no form of qasmoke's or the start's: global ones and a few quest and reference ones (a name the
        // game lacks is just not found)
        constexpr std::array CANDIDATES{ "Math",
            "Debug",
            "Utility",
            "Input",
            "InstanceData",
            "CommonArrayFunctions",
            "Hardcore:HC_ManagerScript",
            "WorkshopObjectScript",
            "WorkshopNPCScript",
            "DefaultRef",
            "defaultActivateSelf",
            "DefaultAliasOnDeath",
            "CompanionActorScript",
            "FollowersScript",
            "MinutemenCentralScript",
            "DN015_ElevatorScript",
            "DefaultCounter",
            "DefaultEmptyScript" };

        struct LinkerState
        {
            std::string chosen;
            const RE::BSScript::ObjectTypeInfo* type = nullptr;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            std::uint32_t copiesAtLoad = 0;
        };

        Step linkerStep(Context& ctx)
        {
            auto& state = ctx.state<LinkerState>();
            const auto vm = virtualMachine();
            if (!vm || className(vm.get()) != "BSScript::Internal::VirtualMachine") {
                return Step::fail("no game VM");
            }
            auto& internal = static_cast<RE::BSScript::Internal::VirtualMachine&>(*vm);
            const std::vector specs{ copyFromLinkedDataSpec(), typeClearSpec(), mergeGroupsSpec(), mergeGroupsImplSpec() };
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    if (!watch->written()) {
                        return Step::fail("no hook: " + watch->failure());
                    }
                    watch->clear();
                }
                // the type's class, and its name (CopyFromLinkedData's this has it once copied), read as each call returns:
                // the reload may free a type before the judgment
                keepText(*watches[0], [](const re::WatchCall& a_call) {
                    return std::format("{} {}",
                        className(reinterpret_cast<const void*>(a_call.args[0])),
                        typeNameAt(reinterpret_cast<const RE::BSScript::ObjectTypeInfo*>(a_call.args[0])));
                });
                keepText(*watches[1], [](const re::WatchCall& a_call) {
                    return className(reinterpret_cast<const void*>(a_call.args[0]));
                });
                for (std::size_t i = 2; i < 4; ++i) {
                    keepText(*watches[i], [](const re::WatchCall& a_call) {
                        const auto* groups = reinterpret_cast<const RE::BSTArray<RE::BSTSmartPointer<RE::BSScript::PropertyGroupInfo>>*>(a_call.args[1]);
                        return std::format("{} {} groups", className(reinterpret_cast<const void*>(a_call.args[0])), groups ? groups->size() : 0);
                    });
                }
                for (const auto* name : CANDIDATES) {
                    RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
                    if (vm->GetScriptObjectTypeNoLoad(RE::BSFixedString(name), type) && type) {
                        continue;
                    }
                    if (vm->GetScriptObjectType(RE::BSFixedString(name), type) && type) {
                        state.chosen = name;
                        state.type = type.get();
                        break;
                    }
                }
                if (state.chosen.empty()) {
                    return Step::skip("every candidate type is loaded already (or missing): a new session has some unloaded");
                }
                ctx.note("loaded", state.chosen);
                state.copiesAtLoad = watches[0]->calls();
                return Step::next();
            }
            if (state.phase == 0) {
                // the load linked it: CopyFromLinkedData filled the chosen type, the linker's error logger beside it
                const auto* logger = static_cast<const void*>(internal.linker.errorLogger);
                const auto calls = watches[0]->recent();
                const bool copied = std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                    return a_call.args[0] == asArg(state.type) && (a_call.result & 0xFF) == 1 && a_call.args[2] == asArg(logger) &&
                           _stricmp(keptText(a_call).c_str(), ("BSScript::ObjectTypeInfo " + state.chosen).c_str()) == 0;
                });
                ctx.note("CopyFromLinkedData", std::format("{} calls for the load of {} and its parents", state.copiesAtLoad, state.chosen));
                if (!copied) {
                    return Step::fail(std::format("no CopyFromLinkedData call filled {} (true, with the linker's error logger)", state.chosen));
                }
                watches[1]->clear();
                watches[0]->clear();
                static_cast<void>(vm->ReloadType(state.chosen.c_str()));
                RE::Console::ExecuteCommand("sqv MQ101");
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            if (ctx.frame() - state.since < 5) {
                return Step::next();
            }
            // the reload: Clear on a type (judged where it was called), CopyFromLinkedData again; the merges from sqv
            std::vector<std::optional<std::string>> checks;
            checks.push_back(judgeSeen(ctx, specs[1], *watches[1], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                if (const auto kept = keptText(a_call); kept != "BSScript::ObjectTypeInfo") {
                    return "called on a " + kept;
                }
                return std::nullopt;
            }));
            checks.push_back(judgeSeen(ctx, specs[0], *watches[0], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                if (const auto kept = keptText(a_call); !kept.starts_with("BSScript::ObjectTypeInfo ")) {
                    return "called on " + kept;
                }
                return std::nullopt;
            }));
            for (std::size_t i = 2; i < 4; ++i) {
                checks.push_back(judgeSeen(ctx, specs[i], *watches[i], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto text = keptText(a_call);
                    if (!text.starts_with("BSScript::ObjectTypeInfo ")) {
                        return "called on " + text;
                    }
                    if (a_call.args[2] > 2) {
                        return std::format("traversal order {}", a_call.args[2]);
                    }
                    return std::nullopt;
                }));
                for (const auto& call : watches[i]->recent()) {
                    ctx.note(std::string(specs[i].binding) + " last", std::format("{} order {}", keptText(call), call.args[2] & 0xFFFFFFFF));
                }
            }
            if (const auto why = firstOf(checks)) {
                return Step::fail(*why);
            }
            const bool cleared = watches[1]->calls() > 0;
            const bool merged = watches[2]->calls() > 0;
            return Step::pass(std::format("{} linked by its load (CopyFromLinkedData); reload: Clear {}, merges from sqv {}",
                state.chosen,
                cleared ? "seen" : "not seen",
                merged ? "seen" : "not seen"));
        }

        // ---- R14/save-vm-natives: the natives' bodies called as the VM calls them, stack 0 (no stack: errors log without
        //      one, a latent return finds no stack to resume)

        struct NativeState
        {
            RE::ObjectRefHandle box;
            RE::TESFormID boxId = 0;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            const RE::TESBoundObject* first = nullptr;
            std::uint32_t firstCount = 0;
            std::string wrong;
        };

        std::string directNatives(RE::BSScript::IVirtualMachine& a_vm)
        {
            std::string wrong;
            auto* player = RE::PlayerCharacter::GetSingleton();
            // GetFormFromFile: Fallout4.esm's 0x14 is the player's reference; a file the game hasn't loaded gives null
            const auto* found = RE::GameScript::GetFormFromFile(std::addressof(a_vm), 0, nullptr, 0x14, RE::BSFixedString("Fallout4.esm"));
            const auto* missing = RE::GameScript::GetFormFromFile(std::addressof(a_vm), 0, nullptr, 0x14, RE::BSFixedString("REBenchNoSuchFile.esp"));
            if (found != RE::TESForm::GetFormByID(PLAYER_REF) || missing) {
                wrong += " GetFormFromFile";
            }

            // GetBaseObject on the player as a reference (RefrOrInventoryObj's layout: reference, container, unique ID)
            struct Self
            {
                RE::TESObjectREFR* ref;
                RE::TESObjectREFR* container;
                std::uint16_t uniqueID;
            } self{ player, nullptr, 0 };

            static_assert(sizeof(Self) == sizeof(RE::GameScript::RefrOrInventoryObj));
            const auto* base = RE::GameScript::GetBaseObject(std::addressof(a_vm), 0, reinterpret_cast<const RE::GameScript::RefrOrInventoryObj*>(&self));
            if (!base || base != player->GetObjectReference()) {
                wrong += " GetBaseObject";
            }
            // the GetItemCount native against its worker (tested)
            auto* caps = RE::TESForm::GetFormByID(CAPS);
            const auto native = RE::GameScript::ObjectReferenceGetItemCount(std::addressof(a_vm), 0, player, caps);
            const auto worker = RE::GameScript::GetItemCount(player, caps, false, std::addressof(a_vm), 0);
            if (native < 0 || static_cast<std::uint32_t>(native) != worker) {
                wrong += std::format(" ObjectReferenceGetItemCount {} (worker {})", native, worker);
            }
            // SetINIBool / SetINIInt: set, read back through the setting, put back; the wrong type is refused. The natives
            // look in INISettingCollection, then INIPrefSettingCollection: the bool is an INI setting, the int an INIPref
            // one (a SettingT<INIPrefSettingCollection>), so both lookups run
            auto* ini = RE::INISettingCollection::GetSingleton();
            auto* prefs = RE::INIPrefSettingCollection::GetSingleton();
            auto* flag = ini ? ini->GetSetting("bPreloadLinkedAreas:General") : nullptr;
            auto* number = prefs ? prefs->GetSetting("iStoryManagerLoggingEvent:General") : nullptr;
            if (!flag || !number) {
                return wrong + std::format(" (no INI settings to set: bPreloadLinkedAreas {}, iStoryManagerLoggingEvent {})", flag != nullptr, number != nullptr);
            }
            const RE::BSFixedString flagName{ "bPreloadLinkedAreas:General" };
            const RE::BSFixedString numberName{ "iStoryManagerLoggingEvent:General" };
            const bool flagBefore = flag->GetBinary();
            const auto numberBefore = number->GetInt();
            RE::GameScript::SetINIBool(std::addressof(a_vm), 0, nullptr, flagName, !flagBefore);
            const bool flagSet = flag->GetBinary();
            RE::GameScript::SetINIBool(std::addressof(a_vm), 0, nullptr, numberName, true);
            const auto numberAfterWrongType = number->GetInt();
            RE::GameScript::SetINIInt(std::addressof(a_vm), 0, nullptr, numberName, numberBefore + 7);
            const auto numberSet = number->GetInt();
            RE::GameScript::SetINIBool(std::addressof(a_vm), 0, nullptr, flagName, flagBefore);
            RE::GameScript::SetINIInt(std::addressof(a_vm), 0, nullptr, numberName, numberBefore);
            if (flagSet == flagBefore || flag->GetBinary() != flagBefore || numberAfterWrongType != numberBefore || numberSet != numberBefore + 7 ||
                number->GetInt() != numberBefore) {
                wrong += std::format(" SetINIBool/SetINIInt: {} -> {} -> {}, {} -> {} (wrong type) -> {} -> {}",
                    flagBefore,
                    flagSet,
                    flag->GetBinary(),
                    numberBefore,
                    numberAfterWrongType,
                    numberSet,
                    number->GetInt());
            }
            return wrong;
        }

        Step nativesStep(Context& ctx)
        {
            auto& state = ctx.state<NativeState>();
            const auto vm = virtualMachine();
            if (!vm) {
                return Step::fail("no VM");
            }
            auto* caps = RE::TESForm::GetFormByID(CAPS);
            if (ctx.step() == 0) {
                state.wrong = directNatives(*vm);
                // a toolbox of the probe's own, 120 units ahead, for the latent natives
                auto* toolbox = RE::TESForm::GetFormByID<RE::TESObjectCONT>(TOOLBOX);
                const auto* player = RE::PlayerCharacter::GetSingleton();
                if (!toolbox || !caps) {
                    return Step::fail("no toolbox or caps form");
                }
                auto where = player->data.location;
                where.x += 120.0F * std::sin(player->data.angle.z);
                where.y += 120.0F * std::cos(player->data.angle.z);
                state.box = f4cf::game::placeInWorld(*toolbox, where, 0.0F);
                const auto box = state.box.get();
                if (!box) {
                    return Step::fail("the toolbox wasn't placed");
                }
                state.boxId = box->GetFormID();
                ctx.ownRef(state.boxId);
                RE::GameScript::FormOrInventoryObj item;
                item.form = caps;
                if (!RE::GameScript::AddItem(vm.get(), 0, box.get(), item, 5, true)) {
                    state.wrong += " AddItem returned false";
                }
                state.since = ctx.frame();
                return Step::next();
            }
            const auto box = state.box.get();
            if (!box) {
                return Step::fail("the toolbox is gone");
            }
            const auto count = [&](const RE::TESForm* a_item) {
                return RE::GameScript::GetItemCount(box.get(), const_cast<RE::TESForm*>(a_item), false, vm.get(), 0);
            };
            if (state.phase == 0) {
                // AddItem's functor runs on the game thread a few frames later
                if (count(caps) < 5) {
                    if (ctx.frame() - state.since < 300) {
                        return Step::next();
                    }
                    state.wrong += std::format(" AddItem: {} caps in the box", count(caps));
                }
                const auto* first = box->GetInventoryItemAt(0);
                state.first = first ? first->object : nullptr;
                state.firstCount = state.first ? count(state.first) : 0;
                ctx.note("first item", std::format("{:08X} x{}", state.first ? state.first->GetFormID() : 0, state.firstCount));
                if (!state.first || !RE::GameScript::DropFirstObject(vm.get(), 0, box.get(), false)) {
                    state.wrong += " DropFirstObject wasn't queued";
                }
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            const bool dropped = state.first && count(state.first) < state.firstCount;
            if (!dropped && ctx.frame() - state.since < 300) {
                return Step::next();
            }
            if (!dropped) {
                state.wrong += std::format(" DropFirstObject: {:08X} still x{}", state.first ? state.first->GetFormID() : 0, state.first ? count(state.first) : 0);
            }
            ctx.destroyRef(state.boxId, [&] {
                f4cf::game::deleteReference(*box);
            });
            return state.wrong.empty()
                       ? Step::pass(
                             "GetFormFromFile, GetBaseObject, the GetItemCount native, SetINIBool/Int, and the latent AddItem and DropFirstObject on a box of the probe's own")
                       : Step::fail("wrong:" + state.wrong);
        }

        // ---- R14/save-vm-functor: SetMotionTypeFunctor's vtable through CL's declaration, on an object that is only the vtable

        Step functorStep(Context& ctx)
        {
            const REL::Relocation<std::uintptr_t> vtable{ RE::GameScript::SetMotionTypeFunctor::VTABLE[0] };
            alignas(8) std::array<std::uintptr_t, 6> fake{ vtable.address() };
            const auto name = className(fake.data());
            ctx.note("class", name);
            if (!name.contains("SetMotionTypeFunctor")) {
                return Step::fail("the vtable's RTTI names " + name);
            }
            const auto* slots = reinterpret_cast<const std::uintptr_t*>(vtable.address());
            const auto bound = addressOf(REL::VariantID(656686, 2253642, 0x14B22B0));
            if (slots[1] != bound) {
                return Step::fail(std::format("slot 1 is {:X}, the binding {:X}", slots[1], bound));
            }
            // the slots CL compiles to: GetType (04) and IsLatent (02) read nothing of the object
            auto* functor = reinterpret_cast<RE::GameScript::SetMotionTypeFunctor*>(fake.data());
            const auto type = functor->GetType();
            const bool latent = functor->IsLatent();
            if (type != RE::GameScript::DelayFunctor::FunctorType::kSetMotionType || !latent) {
                return Step::fail(std::format("GetType {} IsLatent {}", std::to_underlying(type), latent));
            }
            return Step::pass("the vtable is SetMotionTypeFunctor's; slot 1 is the operator() binding; GetType and IsLatent reach their slots");
        }
    }

    REBENCH_PROBE("R14", "save-vm-object", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BSScript::Object Reset/DestructVariables/Construct/LockForReset/UnlockForReset/DumpVarsPointingAtObjToLog, ObjectTypeInfo::"
                           "ConstructObjectMemberVars, Array::DumpToLogIfObjIs (watched) on script objects of the probe's own, against the type's initial values "
                           "and the logger's LogEvents" },
        objectStep);

    REBENCH_PROBE("R14", "save-vm-save", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 2400,
            .description = "SAVES: a save of the probe's own; Object::PreSave, Variable::PreSave, WritableTypeTable::AddToTypeTable, Object::SaveObject and "
                           "SaveEmptyObject watched: the VM's own interfaces, typed objects, a storage; the save is deleted" },
        saveStep);

    REBENCH_PROBE("R14", "save-vm-load", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "SAVES AND LOADS: a save of the probe's own, loaded: Object::LoadObject watched (true, the VM's interfaces, typed objects after); "
                           "the save is deleted" },
        loadStep);

    REBENCH_PROBE("R14", "save-vm-linker", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "LOADS A SCRIPT TYPE: a vanilla type the VM hasn't loaded (GetScriptObjectType): CopyFromLinkedData fills it with the linker's logger; "
                           "ReloadType watches ObjectTypeInfo::Clear; console sqv MQ101 watches MergePropertyGroups(Impl)" },
        linkerStep);

    REBENCH_PROBE("R14", "save-vm-natives", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "GameScript natives: GetFormFromFile, GetBaseObject, ObjectReferenceGetItemCount, SetINIBool (an INI setting) / SetINIInt (an "
                           "INIPref setting), put back, the latent AddItem "
                           "and DropFirstObject on a toolbox of the probe's own (deleted)" },
        nativesStep);

    REBENCH_PROBE("R14", "save-vm-functor", Safety::Safe,
        { .kind = Kind::Layout,
            .frameBudget = 5,
            .description = "GameScript::SetMotionTypeFunctor: its vtable by RTTI, slot 1 = the operator() binding, GetType/IsLatent through CL's slots" },
        functorStep);
}

// The r14 save/quest probes: TESQuest's load and teardown steps on a quest of the probe's own (its form factory's, formID
// 0, in no list), the engine's scratch alias-test references, BGSScenePhase's save steps on own buffers and BGSScene's
// script callbacks on a scene put back in the same step, PackageList::GetIsValidPackage over every package, the story
// teller's sink by its live vtable, and a save of the probe's own loaded with the save/load steps watched.

namespace re_bench::probe::r14_save_quest
{
    namespace
    {
        using namespace d_common;

        template <class ID>
        std::uintptr_t addressOf(const ID& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        bool isInWorld()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetParentCell() && !RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
        }

        // ---- R14/save-quest-own-quest

        /**
         * A TESQuest of the probe's own, as its form factory makes it: form ID 0 (so AddChange records nothing), in no list,
         * with empty arrays and tables. It is never freed: the topic arrays it got hold no pointer of the engine's after.
         */
        RE::TESQuest* makeQuest()
        {
            auto* factory = RE::ConcreteFormFactory<RE::TESQuest>::GetFormFactory();
            return factory ? factory->Create() : nullptr;
        }

        /**
         * A zeroed object on the engine's heap (MemoryManager), as the quest's clears free their elements: the destructors
         * of BGSQuestObjective and TESQuestStage take the all-zero state (no text, no targets, no items).
         */
        template <class T>
        T* makeZeroed()
        {
            void* memory = RE::malloc(sizeof(T));
            std::memset(memory, 0, sizeof(T));
            return static_cast<T*>(memory);
        }

        RE::TESTopic* findBranchedTopic()
        {
            for (auto* topic : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESTopic>()) {
                if (topic && topic->ownerBranch) {
                    return topic;
                }
            }
            return nullptr;
        }

        Step ownQuestStep(Context& ctx)
        {
            auto* quest = makeQuest();
            if (!quest || className(quest) != "TESQuest") {
                return Step::fail(std::format("the quest factory made {}", className(quest)));
            }

            // topics: AddTopic / RemoveTopic, seen by the tested GetContainsDialogueOfSubtype
            auto* topic = findBranchedTopic();
            if (!topic) {
                return Step::fail("no topic with a branch in the data");
            }
            const auto subtype = static_cast<RE::DIALOGUE_SUBTYPE>(topic->data.subtype);
            auto* const owner = topic->ownerQuest;
            if (quest->GetContainsDialogueOfSubtype(subtype, topic->ownerBranch)) {
                return Step::fail("a new quest already has the topic");
            }
            quest->AddTopic(topic);
            const bool added = quest->GetContainsDialogueOfSubtype(subtype, topic->ownerBranch) == topic;
            const bool owned = topic->ownerQuest == quest;
            quest->RemoveTopic(topic);
            const bool removed = quest->GetContainsDialogueOfSubtype(subtype, topic->ownerBranch) == nullptr;
            topic->ownerQuest = owner; // AddTopic made the probe's quest its owner; RemoveTopic leaves it
            ctx.note("topic", std::format("{:08X} subtype {}: added {}, owner set {}, removed {}", topic->GetFormID(), topic->data.subtype, added, owned, removed));
            if (!added || !owned || !removed) {
                return Step::fail("AddTopic / RemoveTopic didn't put the topic in and out of the quest's topics, or AddTopic didn't own it");
            }

            // a branch: AddBranch puts it in branchedDialogues with no array yet (AddTopic makes one) and sets
            // kHasDialogueData, read from the map and the flags themselves; the tested GetTopicArray still finds no array
            auto& branches = quest->branchedDialogues[std::to_underlying(RE::DIALOGUE_TYPE::kPlayerDialogue)];
            const auto entryOf = [&](const RE::BGSDialogueBranch* a_branch) -> std::optional<const RE::BSTArray<RE::TESTopic*>*> {
                for (const auto& [key, topics] : branches) {
                    if (key == a_branch) {
                        return topics;
                    }
                }
                return std::nullopt;
            };
            RE::BGSDialogueBranch* branch = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSDialogueBranch>()) {
                if (candidate && !entryOf(candidate)) {
                    branch = candidate;
                    break;
                }
            }
            if (!branch) {
                return Step::fail("no branch the new quest doesn't have already");
            }
            constexpr auto HAS_DIALOGUE = std::to_underlying(RE::QuestFlag::kHasDialogueData);
            const auto entries = branches.size();
            quest->data.flags = static_cast<std::uint16_t>(quest->data.flags & ~HAS_DIALOGUE);
            quest->AddBranch(RE::DIALOGUE_TYPE::kPlayerDialogue, branch);
            const auto entry = entryOf(branch);
            const bool flagged = (quest->data.flags & HAS_DIALOGUE) != 0;
            quest->AddBranch(RE::DIALOGUE_TYPE::kPlayerDialogue, branch);
            const bool once = branches.size() == entries + 1;
            const bool noArray = !quest->GetTopicArray(RE::DIALOGUE_TYPE::kPlayerDialogue, branch);
            ctx.note("branch",
                std::format("{:08X}: in the map {}, its array null {}, kHasDialogueData {}, one entry after two calls {}, GetTopicArray null {}",
                    branch->GetFormID(),
                    entry.has_value(),
                    entry && !*entry,
                    flagged,
                    once,
                    noArray));
            if (!entry || *entry || !flagged || !once || !noArray) {
                return Step::fail("AddBranch didn't put the branch in branchedDialogues once with no array, or didn't set kHasDialogueData");
            }

            // objectives in index order, stages, then the search tables the tested GetObjective / IsStageDone read
            auto* o20 = makeZeroed<RE::BGSQuestObjective>();
            auto* o10 = makeZeroed<RE::BGSQuestObjective>();
            auto* o15 = makeZeroed<RE::BGSQuestObjective>();
            o20->index = 20;
            o10->index = 10;
            o15->index = 15;
            quest->AddObjectiveSorted(o20);
            quest->AddObjectiveSorted(o10);
            quest->AddObjectiveSorted(o15);
            const auto& objectives = quest->objectives;
            if (objectives.size() != 3 || objectives[0] != o10 || objectives[1] != o15 || objectives[2] != o20) {
                return Step::fail(std::format("AddObjectiveSorted left {} objectives out of index order", objectives.size()));
            }
            if (o10->ownerQuest != quest || o15->ownerQuest != quest || o20->ownerQuest != quest) {
                return Step::fail("AddObjectiveSorted didn't make the quest the objectives' owner");
            }
            auto* s10 = makeZeroed<RE::TESQuestStage>();
            auto* s20 = makeZeroed<RE::TESQuestStage>();
            s10->data.index = 10;
            s10->data.flags = static_cast<std::uint8_t>(RE::QUEST_STAGE_DATA::Flag::kDone);
            s20->data.index = 20;
            quest->stages.push_back(s10);
            quest->stages.push_back(s20);
            if (quest->GetObjective(15) || quest->IsStageDone(10)) {
                return Step::fail("the lookups find the objective or stage before the tables are built");
            }
            quest->InitSearchTables();
            const bool tables = quest->GetObjective(15) == o15 && quest->GetObjective(10) == o10 && !quest->GetObjective(99) && quest->IsStageDone(10) && !quest->IsStageDone(20) &&
                                quest->aliasedHandles.empty();
            if (!tables) {
                return Step::fail("after InitSearchTables GetObjective / IsStageDone don't find the quest's own objectives and stages");
            }

            // CollectInstanceData: the next instance, found by the tested GetInstanceData. It makes one only when
            // CreateInstanceData has something to keep (a kStoreName alias, a text global, a journal entry), so the quest
            // has one text global of the data's for the call; the instance keeps the global and its value
            RE::TESGlobal* global = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESGlobal>()) {
                if (candidate) {
                    global = candidate;
                    break;
                }
            }
            if (!global) {
                return Step::fail("no global in the data");
            }
            RE::BSTArray<RE::TESGlobal*> textGlobals;
            textGlobals.push_back(global);
            quest->textGlobal = &textGlobals;
            quest->CollectInstanceData();
            quest->textGlobal = nullptr;
            const auto* instance = quest->instanceData.empty() ? nullptr : quest->instanceData[0];
            const bool kept = instance && instance->id == 1 && instance->valueData.size() == 1 && instance->valueData[0].global == global &&
                              f4cf::common::fEqual(instance->valueData[0].value, global->GetValue());
            ctx.note("instance",
                std::format("global {:08X}: current instance {}, {} instances, instance {} keeps the global and its value {}",
                    global->GetFormID(),
                    quest->currentInstanceID,
                    quest->instanceData.size(),
                    instance ? instance->id : 0,
                    kept));
            if (quest->currentInstanceID != 1 || quest->instanceData.size() != 1 || quest->GetInstanceData(1) != instance || !kept) {
                return Step::fail(std::format("CollectInstanceData left instance {} and {} instances", quest->currentInstanceID, quest->instanceData.size()));
            }

            // the clears: the engine frees the probe's objectives and stages (they are on its heap)
            quest->ClearObjectiveList();
            if (!quest->objectives.empty() || quest->GetObjective(15)) {
                return Step::fail("ClearObjectiveList left objectives, or GetObjective still finds one");
            }
            quest->ClearStageList();
            if (!quest->stages.empty() || quest->IsStageDone(10)) {
                return Step::fail("ClearStageList left stages, or IsStageDone still finds stage 10");
            }
            quest->ClearAliasArray();
            if (!quest->aliases.empty() || quest->GetAlias(0)) {
                return Step::fail("ClearAliasArray left aliases");
            }
            return Step::pass("topics in and out, a branch's array, objectives sorted, tables built and used, an instance made, the lists cleared");
        }

        // ---- R14/save-quest-test-refs

        Step testRefsStep(Context& ctx)
        {
            auto* character = RE::TESQuest::GetAliasTestCharacter();
            if (!character || className(character) != "Actor" || RE::TESQuest::GetAliasTestCharacter() != character) {
                return Step::fail(std::format("GetAliasTestCharacter gave {} (not one Actor kept)", className(character)));
            }
            const auto handle = RE::TESQuest::GetAliasTestCharacterHandle();
            const auto resolved = handle.get();
            if (static_cast<const void*>(resolved.get()) != static_cast<const void*>(character)) {
                return Step::fail(std::format("GetAliasTestCharacterHandle's handle {:08X} resolves to {}", handle.native_handle(), className(resolved.get())));
            }
            const auto good = RE::TESQuest::GetGoodLocationsTestCharacter();
            const auto again = RE::TESQuest::GetGoodLocationsTestCharacter();
            if (!good || good.get() != again.get() || className(good.get()) != "TESObjectREFR") {
                return Step::fail(std::format("GetGoodLocationsTestCharacter gave {} (not one TESObjectREFR kept)", className(good.get())));
            }
            ctx.note("refs", std::format("{:p} handle {:08X}, {:p}", static_cast<const void*>(character), handle.native_handle(), static_cast<const void*>(good.get())));
            return Step::pass("one Actor kept, its handle resolves to it, one scratch reference kept");
        }

        // ---- R14/save-quest-scene

        constexpr std::uint32_t ACTIVE = 0x1;
        constexpr std::uint32_t SCRIPT_FINISHED = 0x8;

        Step sceneStep(Context& ctx)
        {
            alignas(8) std::byte saveStorage[sizeof(RE::BGSSaveGameBuffer)]{};
            alignas(8) std::byte loadStorage[sizeof(RE::BGSLoadGameBuffer)]{};
            static REL::Relocation<void* (*)(void*)> saveCtor{ RE::BGSSaveGameBuffer::ConstructorID };
            static REL::Relocation<void (*)(void*)> saveDtor{ RE::BGSSaveGameBuffer::DestructorID };
            static REL::Relocation<void* (*)(void*)> loadCtor{ RE::BGSLoadGameBuffer::ConstructorID };
            static REL::Relocation<void (*)(void*)> loadDtor{ RE::BGSLoadGameBuffer::DestructorID };
            auto* save = static_cast<RE::BGSSaveGameBuffer*>(saveCtor(saveStorage));
            auto* load = static_cast<RE::BGSLoadGameBuffer*>(loadCtor(loadStorage));

            // phases of the probe's own (raw bytes: no conditions); the writers use only the buffers' base parts
            alignas(8) std::byte firstStorage[sizeof(RE::BGSScenePhase)]{};
            alignas(8) std::byte secondStorage[sizeof(RE::BGSScenePhase)]{};
            auto* first = reinterpret_cast<RE::BGSScenePhase*>(firstStorage);
            auto* second = reinterpret_cast<RE::BGSScenePhase*>(secondStorage);
            first->phaseFlags = 0x1234;
            first->active = true;
            first->scriptEndRun = true;
            first->runEnd = false;
            std::string failure;
            first->SaveGame(reinterpret_cast<RE::BGSSaveFormBuffer*>(save));
            const auto* bytes = static_cast<const std::uint8_t*>(save->buffer);
            if (save->bufferPosition != 3 || !bytes || bytes[0] != 0 || bytes[1] != 1 || bytes[2] != 1) {
                failure = std::format("SaveGame wrote {} bytes, not runEnd 0, scriptEndRun 1, active 1", save->bufferPosition);
            }
            if (failure.empty()) {
                load->buffer = save->buffer;
                load->bufferSize = save->bufferPosition;
                load->bufferPosition = 0;
                second->LoadGame(reinterpret_cast<RE::BGSLoadFormBuffer*>(load));
                if (load->bufferPosition != 3 || !second->active || !second->scriptEndRun || second->runEnd) {
                    failure = std::format("LoadGame read {} bytes into active {}, scriptEndRun {}, runEnd {}",
                        load->bufferPosition,
                        second->active,
                        second->scriptEndRun,
                        second->runEnd);
                }
                load->buffer = nullptr; // the save buffer's: its own destructor frees it
                load->bufferSize = 0;
            }
            loadDtor(load);
            saveDtor(save);
            if (!failure.empty()) {
                return Step::fail(failure);
            }
            first->runEnd = true;
            first->Revert(nullptr);
            if (first->active || first->scriptEndRun || first->runEnd || first->phaseFlags != 0x1234) {
                return Step::fail("Revert didn't clear exactly active, scriptEndRun and runEnd");
            }

            // the callbacks on an inactive scene with phases, its state put back before the step ends
            RE::BGSScene* scene = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSScene>()) {
                if (candidate && !(candidate->niFlags.flags & ACTIVE) && !candidate->phases.empty() && candidate->phases[0]) {
                    scene = candidate;
                    break;
                }
            }
            if (!scene) {
                return Step::fail("no inactive scene with a phase");
            }
            const auto flags = scene->niFlags.flags;
            auto* phase = scene->phases[0];
            const bool runEnd = phase->runEnd;
            RE::BGSScene::ScriptCallback(scene->GetFormID());
            const bool inactiveKept = scene->niFlags.flags == flags;
            phase->runEnd = false;
            RE::BGSScenePhase::ScriptCallback(scene->GetFormID(), 0);
            const bool inactivePhaseKept = !phase->runEnd;
            scene->niFlags.flags = flags | ACTIVE;
            RE::BGSScene::ScriptCallback(scene->GetFormID());
            const bool finished = (scene->niFlags.flags & SCRIPT_FINISHED) != 0;
            RE::BGSScenePhase::ScriptCallback(scene->GetFormID(), 0);
            const bool ended = phase->runEnd;
            phase->runEnd = false;
            RE::BGSScenePhase::ScriptCallback(scene->GetFormID(), scene->phases.size());
            const bool outOfRange = !phase->runEnd;
            scene->niFlags.flags = flags;
            phase->runEnd = runEnd;
            ctx.note("scene",
                std::format("{:08X}, {} phases: inactive kept {}/{}, finished {}, phase ended {}, out of range {}",
                    scene->GetFormID(),
                    scene->phases.size(),
                    inactiveKept,
                    inactivePhaseKept,
                    finished,
                    ended,
                    outOfRange));
            if (!inactiveKept || !inactivePhaseKept || !finished || !ended || !outOfRange) {
                return Step::fail("the callbacks acted on an inactive scene, missed an active one, or wrote past the phases");
            }
            return Step::pass("a phase saved, loaded and reverted through own buffers; both callbacks act only on an active scene");
        }

        // ---- R14/save-quest-package

        Step packageStep(Context& ctx)
        {
            RE::BSStringT<char> nullError;
            if (RE::PackageList::GetIsValidPackage(nullptr, nullError, nullptr) || nullError.empty()) {
                return Step::fail("a null package is valid, or has no message");
            }
            std::uint32_t valid = 0;
            std::uint32_t invalid = 0;
            for (auto* package : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESPackage>()) {
                if (!package) {
                    continue;
                }
                const bool expected = package->data.packType != 0x13 && package->data.interruptOverrideType != 4 && !package->ownerQuest;
                RE::BSStringT<char> error;
                const bool got = RE::PackageList::GetIsValidPackage(package, error, nullptr);
                if (got != expected || error.empty() != got) {
                    return Step::fail(std::format("{:08X}: valid {}, expected {} (type {}, override {}, quest {}), message '{}'",
                        package->GetFormID(),
                        got,
                        expected,
                        package->data.packType,
                        package->data.interruptOverrideType,
                        package->ownerQuest != nullptr,
                        error.c_str()));
                }
                ++(got ? valid : invalid);
            }
            ctx.note("packages", std::format("{} valid, {} not; the null package's message: {}", valid, invalid, nullError.c_str()));
            if (valid == 0 || invalid == 0) {
                return Step::fail("the data has no package of one of the two kinds");
            }
            return Step::pass("every package's answer matches its type, interrupt override and owner quest");
        }

        // ---- R14/save-quest-story-sink

        Step storySinkStep(Context& ctx)
        {
            auto* teller = RE::BGSStoryTeller::GetSingleton();
            if (!teller || className(teller) != "BGSStoryTeller") {
                return Step::fail(std::format("the story teller is {}", className(teller)));
            }
            const auto* vtable = *reinterpret_cast<const std::uintptr_t* const*>(teller);
            const auto bound = addressOf(REL::VariantID(651290, 2214203, 0x7E94F0));
            ctx.note("slot 01", std::format("{:#x}, bound {:#x}", vtable[1] - REL::Module::get().base(), bound - REL::Module::get().base()));
            if (vtable[1] != bound) {
                return Step::fail("the story teller's slot 01 isn't the bound ProcessEvent");
            }
            // a quest no story teller entry waits on: the handler finds nothing and the sink continues
            const RE::TESQuestStageItemDoneEvent event{ .formID = 0, .stage = 0, .item = 0 };
            if (teller->ProcessEvent(event, RE::TESQuestStageItemDoneEvent::GetEventSource()) != RE::BSEventNotifyControl::kContinue) {
                return Step::fail("ProcessEvent didn't continue");
            }
            return Step::pass("the live vtable's slot 01 is the binding, and it continues");
        }

        // ---- R14/save-quest-child-data: LoadAllChildDataFromFile, watched from plugin load

        re::WatchSpec childDataSpec()
        {
            return { .binding = "TESQuest::LoadAllChildDataFromFile",
                .function = addressOf(REL::RelocationID(520558, 2207831)),
                .prologues = { "48896C2418", "48896C2418", "48896C2418", "48896C2418" } };
        }

        /**
         * The class of each call's quest and its file's name, read while the call ran at data load.
         */
        std::map<std::string, std::uint32_t>& childDataClasses()
        {
            static std::map<std::string, std::uint32_t> classes;
            return classes;
        }

        std::mutex& childDataLock()
        {
            static std::mutex lock;
            return lock;
        }

        void childDataAtLoad()
        {
            auto& watch = re::installWatch(childDataSpec(), true);
            if (!watch.written()) {
                logger::warn("REBench load watch TESQuest::LoadAllChildDataFromFile: {}", watch.failure());
                return;
            }
            watch.setAfter([](const re::WatchCall& a_call) {
                // the file has no RTTI: its name, which the step looks up in the data handler's files
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[1]);
                const auto text =
                    file ? std::string(std::string_view(file->filename, sizeof(file->filename)).substr(0, std::string_view(file->filename, sizeof(file->filename)).find('\0')))
                         : std::string("null");
                auto name = className(reinterpret_cast<const void*>(a_call.args[0])) + " / " + text;
                const std::scoped_lock lock(childDataLock());
                ++childDataClasses()[name];
            });
        }

        Step childDataStep(Context& ctx)
        {
            const auto spec = childDataSpec();
            auto& watch = re::installWatch(spec, true);
            if (!watch.written()) {
                return Step::fail("no hook: " + watch.failure());
            }
            const std::scoped_lock lock(childDataLock());
            std::string seenText;
            for (const auto& [name, count] : childDataClasses()) {
                seenText += std::format("{} x{}; ", name, count);
            }
            ctx.note("calls", std::format("{}: {}", watch.calls(), seenText));
            if (watch.calls() == 0) {
                return Step::fail("the data load never called it");
            }
            auto* handler = RE::TESDataHandler::GetSingleton();
            for (const auto& [name, count] : childDataClasses()) {
                if (!name.starts_with("TESQuest / ") || !handler->LookupModByName(name.substr(11))) {
                    return Step::fail("called on " + name);
                }
            }
            return Step::pass("the data load called it on quests, with files the data handler has");
        }

        // ---- R14/save-quest-load: the save/load steps watched over a save of the probe's own

        re::WatchSpec phaseSaveSpec()
        {
            return { .binding = "BGSScenePhase::SaveGame",
                .function = addressOf(REL::VariantID(1022926, 2207060, 0x58A2B0)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec phaseLoadSpec()
        {
            return { .binding = "BGSScenePhase::LoadGame",
                .function = addressOf(REL::RelocationID(1555270, 2207059)),
                .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } };
        }

        re::WatchSpec phaseRevertSpec()
        {
            return { .binding = "BGSScenePhase::Revert",
                .function = addressOf(REL::RelocationID(1102605, 2207061)),
                .prologues = { "66C741130000", "66C741130000", "66C741130000", "66C741130000" } };
        }

        re::WatchSpec clearConditionalSpec()
        {
            return { .binding = "TESQuest::ClearConditionalAliasStateData",
                .function = addressOf(REL::RelocationID(713533, 2207818)),
                .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
        }

        /**
         * Whether the load's mark is its quest data reset (2207774) rather than ClearConditionalAliasStateData: 1.10.984
         * and 1.11.240 inline that clear into its callers and call 2207818 only from TESDataHandler::ClearData.
         */
        bool resetMarksLoad()
        {
            const auto runtime = re::runtimeIndex();
            return runtime == 1 || runtime == 2;
        }

        /**
         * The quest data reset a save's load runs: BGSSaveLoadGame::LoadGame (2227920) -> 2227962 -> 2227964 -> 2207774,
         * the twin of og 685691, which calls ClearPartialQuestData and so ClearConditionalAliasStateData on og and VR;
         * 2207774 has both inlined. Not bound in CL: watched only as the load's mark where resetMarksLoad() holds.
         */
        re::WatchSpec loadResetSpec()
        {
            return { .binding = "TESQuest load reset (2207774)", .function = addressOf(REL::ID(2207774)), .prologues = { "", "48895C2408", "48895C2408", "" } };
        }

        /**
         * The calls that mark the load's quest data clear: ClearConditionalAliasStateData's, and the load reset's where
         * that clear is inlined.
         */
        std::uint32_t loadMarks(const re::WatchSpec& a_clearConditional)
        {
            auto calls = re::installWatch(a_clearConditional).calls();
            if (resetMarksLoad()) {
                calls += re::installWatch(loadResetSpec()).calls();
            }
            return calls;
        }

        re::WatchSpec finishedLoadingSpec()
        {
            return { .binding = "TESQuest::FinishedLoadingQuestReferences",
                .function = addressOf(REL::VariantID(811172, 2207833, 0x5C9420)),
                .prologues = { "4C8BDC49894B08", "4C8BDC49894B08", "4C8BDC49894B08", "4C8BDC49894B08" } };
        }

        /**
         * TESQuest::FindRefsForAlias: rcx the quest, rdx the result's place (a member's class result), r8 the alias.
         */
        re::WatchSpec findRefsSpec()
        {
            return { .binding = "TESQuest::FindRefsForAlias",
                .function = addressOf(REL::RelocationID(771548, 2207851)),
                .prologues = { "488BC44C894820", "4C8BDC4D894B20", "4C8BDC4D894B20", "488BC44C894820" } };
        }

        /**
         * BGSBaseAlias::LinkToAlias opens with `test rdx, rdx; je`, so its calls are watched: 8 on og and VR, 2 on
         * 1.10.984 and 1.11.240 (their callers inline the rest), read off the exes.
         */
        re::WatchSpec linkToAliasSpec()
        {
            static const std::array<std::vector<std::uintptr_t>, 4> SITES{ {
                { 0x5d9066, 0x5df676, 0x5e417c, 0x5e41c9, 0x5e47ac, 0x5e47f9, 0x5e7cf6, 0x5e7f06 },
                { 0x619886, 0x620d56 },
                { 0x66d556, 0x674a16 },
                { 0x5c3b26, 0x5ca146, 0x5cec4c, 0x5cec99, 0x5cf1dc, 0x5cf229, 0x5d27e6, 0x5d2946 },
            } };
            std::vector<std::uintptr_t> sites;
            for (const auto rva : SITES[re::runtimeIndex()]) {
                sites.push_back(REL::Module::get().base() + rva);
            }
            return { .binding = "BGSBaseAlias::LinkToAlias", .function = addressOf(REL::RelocationID(720914, 2207994)), .sites = sites };
        }

        /**
         * What the after-hooks saw, read while each call ran: a phase's three bytes by phase, the classes of the other
         * calls' objects, and the reverts that left a byte set.
         */
        struct Seen
        {
            std::mutex lock;
            std::map<std::uint64_t, std::array<std::uint8_t, 3>> saved;
            std::map<std::uint64_t, std::array<std::uint8_t, 3>> loaded;
            std::uint32_t revertsLeftSet = 0;
            std::uint32_t loadedNotBool = 0;
            std::map<std::string, std::uint32_t> finishedClasses;
            std::map<std::string, std::uint32_t> linkClasses;
            std::map<std::string, std::uint32_t> findClasses;
        };

        Seen& seen()
        {
            static Seen state;
            return state;
        }

        std::array<std::uint8_t, 3> phaseBytes(const std::uint64_t a_phase)
        {
            const auto* phase = reinterpret_cast<const RE::BGSScenePhase*>(a_phase);
            return { static_cast<std::uint8_t>(phase->active), static_cast<std::uint8_t>(phase->scriptEndRun), static_cast<std::uint8_t>(phase->runEnd) };
        }

        struct LoadState
        {
            std::string name;
            bool loading = false;
            int settled = 0;
            std::uint32_t since = 0;
        };

        Step loadStep(Context& ctx)
        {
            constexpr int SETTLING_FRAMES = 60;
            constexpr std::uint32_t SAVING_FRAMES = 1800;
            constexpr std::uint32_t LOAD_FRAMES = 9000;
            auto& state = ctx.state<LoadState>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            const std::vector<re::WatchSpec>
                specs{ phaseSaveSpec(), phaseLoadSpec(), phaseRevertSpec(), clearConditionalSpec(), finishedLoadingSpec(), linkToAliasSpec(), findRefsSpec() };
            if (ctx.step() == 0) {
                const auto watches = installAll(ctx, specs);
                for (auto* watch : watches) {
                    if (!watch->written()) {
                        return Step::fail("a watch couldn't be written");
                    }
                    watch->clear();
                }
                if (resetMarksLoad()) {
                    auto& reset = re::installWatch(loadResetSpec());
                    if (!reset.written()) {
                        return Step::fail("no hook on the load's quest data reset (2207774): " + reset.failure());
                    }
                    reset.clear();
                }
                {
                    auto& s = seen();
                    const std::scoped_lock lock(s.lock);
                    s.saved.clear();
                    s.loaded.clear();
                    s.revertsLeftSet = s.loadedNotBool = 0;
                    s.finishedClasses.clear();
                    s.linkClasses.clear();
                    s.findClasses.clear();
                }
                watches[0]->setAfter([](const re::WatchCall& a_call) {
                    auto& s = seen();
                    const std::scoped_lock lock(s.lock);
                    s.saved[a_call.args[0]] = phaseBytes(a_call.args[0]);
                });
                watches[1]->setAfter([](const re::WatchCall& a_call) {
                    auto& s = seen();
                    const auto bytes = phaseBytes(a_call.args[0]);
                    const std::scoped_lock lock(s.lock);
                    s.loaded[a_call.args[0]] = bytes;
                    s.loadedNotBool += (bytes[0] > 1 || bytes[1] > 1 || bytes[2] > 1) ? 1 : 0;
                });
                watches[2]->setAfter([](const re::WatchCall& a_call) {
                    auto& s = seen();
                    const auto bytes = phaseBytes(a_call.args[0]);
                    const std::scoped_lock lock(s.lock);
                    s.revertsLeftSet += (bytes[0] || bytes[1] || bytes[2]) ? 1 : 0;
                });
                watches[4]->setAfter([](const re::WatchCall& a_call) {
                    auto name = className(reinterpret_cast<const void*>(a_call.args[0]));
                    auto& s = seen();
                    const std::scoped_lock lock(s.lock);
                    ++s.finishedClasses[name];
                });
                watches[5]->setAfter([](const re::WatchCall& a_call) {
                    auto name = className(reinterpret_cast<const void*>(a_call.args[0])) + " -> " + className(reinterpret_cast<const void*>(a_call.args[1]));
                    auto& s = seen();
                    const std::scoped_lock lock(s.lock);
                    ++s.linkClasses[name];
                });
                watches[6]->setAfter([](const re::WatchCall& a_call) {
                    // the result: a handle that is the invalid one or resolves to a reference
                    const auto* result = reinterpret_cast<const RE::ObjectRefHandle*>(a_call.args[1]);
                    const auto found = result ? result->get() : RE::NiPointer<RE::TESObjectREFR>{};
                    auto name = className(reinterpret_cast<const void*>(a_call.args[0])) + " / " + className(reinterpret_cast<const void*>(a_call.args[2])) + " -> " +
                                (found ? className(found.get()) : std::string("none"));
                    auto& s = seen();
                    const std::scoped_lock lock(s.lock);
                    ++s.findClasses[name];
                });
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                ctx.note("1 save", std::format("asked for \"{}\" at frame {}", state.name, ctx.frame()));
                return Step::next();
            }
            if (!state.loading) {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
                if (state.settled < SETTLING_FRAMES) {
                    return ctx.frame() < SAVING_FRAMES ? Step::next() : Step::fail(std::format("the save wasn't written, the last is {}", recent ? recent : "none"));
                }
                ctx.note("2 saved", std::format("the manager's last save named it at frame {}; BGSScenePhase::SaveGame {} calls", ctx.frame(), re::installWatch(specs[0]).calls()));
                state.loading = true;
                state.settled = 0;
                state.since = ctx.frame();
                RE::Console::ExecuteCommand(std::format("load \"{}\"", state.name).c_str());
                ctx.note("3 load", std::format("asked at frame {}", ctx.frame()));
                return Step::next();
            }
            const auto marks = loadMarks(specs[3]);
            const bool inWorld = isInWorld();
            state.settled = marks > 0 && inWorld ? state.settled + 1 : 0;
            if (state.settled < SETTLING_FRAMES) {
                if (ctx.frame() - state.since < LOAD_FRAMES) {
                    return Step::next();
                }
                ctx.note("4 at the timeout",
                    std::format("ClearConditionalAliasStateData {} calls, the load reset (2207774) {}; BGSScenePhase::LoadGame {}, FinishedLoadingQuestReferences {}; in "
                                "the world {}, LoadingMenu open {}",
                        re::installWatch(specs[3]).calls(),
                        resetMarksLoad() ? std::format("{} calls", re::installWatch(loadResetSpec()).calls()) : std::string("not watched"),
                        re::installWatch(specs[1]).calls(),
                        re::installWatch(specs[4]).calls(),
                        inWorld,
                        RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu")));
                ctx.destroySave(state.name, [&] {
                    manager->DeleteSaveFile(state.name.c_str());
                });
                return Step::fail("the load never reached its quest data clear (ClearConditionalAliasStateData, inlined in the load reset 2207774 on 1.10.984+), or never ended");
            }
            ctx.note("4 loaded", std::format("the quest data clear seen and the world back {} frames after the load was asked", ctx.frame() - state.since));
            if (resetMarksLoad()) {
                ctx.note("TESQuest load reset (2207774)",
                    std::format("{} calls (ClearConditionalAliasStateData inlined, not judged here: 2207818 is ClearData's only)", re::installWatch(loadResetSpec()).calls()));
            }
            ctx.destroySave(state.name, [&] {
                manager->DeleteSaveFile(state.name.c_str());
            });
            for (const auto& spec : specs) {
                ctx.note(std::string(spec.binding), std::format("{} calls", re::installWatch(spec).calls()));
            }
            auto& s = seen();
            const std::scoped_lock lock(s.lock);
            std::uint32_t both = 0;
            std::uint32_t same = 0;
            for (const auto& [phase, bytes] : s.saved) {
                if (const auto found = s.loaded.find(phase); found != s.loaded.end()) {
                    ++both;
                    same += found->second == bytes ? 1 : 0;
                }
            }
            std::string finished;
            for (const auto& [name, count] : s.finishedClasses) {
                finished += std::format("{} x{} ", name, count);
            }
            std::string links;
            for (const auto& [name, count] : s.linkClasses) {
                links += std::format("{} x{}; ", name, count);
            }
            ctx.note("phases",
                std::format("{} saved, {} loaded, {} in both, {} the same; {} loaded not 0/1; {} reverts left a byte",
                    s.saved.size(),
                    s.loaded.size(),
                    both,
                    same,
                    s.loadedNotBool,
                    s.revertsLeftSet));
            ctx.note("FinishedLoadingQuestReferences on", finished.empty() ? "nothing" : finished);
            ctx.note("LinkToAlias on", links.empty() ? "nothing" : links);
            if (s.loadedNotBool || s.revertsLeftSet) {
                return Step::fail("LoadGame read a byte that isn't a bool, or Revert left one set");
            }
            if (both && same * 10 < both * 9) {
                return Step::fail("fewer than 9 in 10 phases loaded what they saved");
            }
            for (const auto& [name, count] : s.finishedClasses) {
                if (name != "TESQuest") {
                    return Step::fail("FinishedLoadingQuestReferences ran on a " + name);
                }
            }
            for (const auto& [name, count] : s.linkClasses) {
                if (!name.starts_with("BGS") || name.find("Alias") == std::string::npos || name.find("Alias", name.find("->")) == std::string::npos) {
                    return Step::fail("LinkToAlias ran on " + name);
                }
            }
            std::string finds;
            for (const auto& [name, count] : s.findClasses) {
                finds += std::format("{} x{}; ", name, count);
            }
            ctx.note("FindRefsForAlias on", finds.empty() ? "nothing" : finds);
            for (const auto& [name, count] : s.findClasses) {
                if (!name.starts_with("TESQuest / BGSRef")) {
                    return Step::fail("FindRefsForAlias ran on " + name);
                }
            }
            return Step::pass("the load ran ClearConditionalAliasStateData; the phase, quest and alias steps it reached hold (see the notes)");
        }
    }

    REBENCH_PROBE("R14", "save-quest-own-quest", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESQuest AddTopic/RemoveTopic/AddBranch/AddObjectiveSorted/InitSearchTables/CollectInstanceData/ClearObjectiveList/ClearStageList/"
                           "ClearAliasArray on a quest of the probe's own (factory-made, form ID 0), seen through the tested GetContainsDialogueOfSubtype, "
                           "GetTopicArray, GetObjective, IsStageDone, GetInstanceData and the quest's branch map and flags; a real topic's ownerQuest put back; "
                           "a data global lent as the quest's text global for CollectInstanceData" },
        ownQuestStep);

    REBENCH_PROBE("R14", "save-quest-test-refs", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESQuest::GetAliasTestCharacter (one Actor, kept), GetAliasTestCharacterHandle (resolves to it), GetGoodLocationsTestCharacter "
                           "(one TESObjectREFR, kept); the first calls may make them, as the engine's alias fills do" },
        testRefsStep);

    REBENCH_PROBE("R14", "save-quest-scene", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BGSScenePhase::SaveGame/LoadGame/Revert on phases of the probe's own through engine-made buffers (the bytes against the format); "
                           "BGSScene::ScriptCallback and BGSScenePhase::ScriptCallback on an inactive scene, then on it marked active, its flags and phase put back" },
        sceneStep);

    REBENCH_PROBE("R14", "save-quest-package", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "PackageList::GetIsValidPackage on null and on every package: valid exactly when its type isn't 0x13, its interrupt override isn't 4 and it "
                           "has no owner quest, with a message exactly when it isn't" },
        packageStep);

    REBENCH_PROBE("R14", "save-quest-story-sink", Safety::Safe,
        { .kind = Kind::Read,
            .frameBudget = 5,
            .description = "BGSStoryTeller::ProcessEvent is slot 01 of the live story teller's vtable, and continues for a quest nothing waits on" },
        storySinkStep);

    REBENCH_PROBE("R14", "save-quest-child-data", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "TESQuest::LoadAllChildDataFromFile, recorded from plugin load: the data load calls it, on a quest and a file the data handler has, each time",
            .atLoad = childDataAtLoad },
        childDataStep);

    REBENCH_PROBE("R14", "save-quest-load", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "SAVES AND LOADS: a save of the probe's own, loaded: the load runs TESQuest::ClearConditionalAliasStateData (inlined in "
                           "the load's quest data reset 2207774 on 1.10.984+, watched there instead); BGSScenePhase::SaveGame/"
                           "LoadGame/Revert, TESQuest::FinishedLoadingQuestReferences, FindRefsForAlias and BGSBaseAlias::LinkToAlias judged where reached; the save is deleted" },
        loadStep);
}
