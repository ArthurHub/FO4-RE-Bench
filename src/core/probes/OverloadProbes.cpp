// The overload order (int18): MSVC lays a class's overloaded virtuals of one name out in the reverse of their declared
// order. Each probe calls every overload of a family through a vtable of recorders, which says the slot the call took,
// and compares it with the slot the exes give that overload; the live object's function in that slot must be the one
// of that overload by its Address Library ID; and where the effect tells the overloads apart, the real call shows it.

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::overloads
{
    namespace
    {
        constexpr std::size_t RECORDERS = 0x100;
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr std::uint32_t PLACING_FRAMES = 900;

        std::atomic<int> g_reached{ -1 };

        /**
         * Slot S of the recorders' vtable: notes S and returns the second argument, so a call that gets a class back
         * through a hidden place (rdx) gets that place back.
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

        const std::array<const void*, RECORDERS>& recorders()
        {
            static const auto table = makeRecorders(std::make_index_sequence<RECORDERS>{});
            return table;
        }

        /**
         * The vtable slot a virtual call through T reaches: a_call gets an object whose vtable is the recorders', so the
         * call runs no game code. -1 when no slot was reached.
         */
        template <class T, class F>
        int reachedSlot(F&& a_call)
        {
            struct alignas(16) Fake
            {
                const void* const* vtable;
                std::array<std::uint64_t, 0x40> rest{};
            };

            Fake fake{ recorders().data() };
            g_reached.store(-1);
            a_call(reinterpret_cast<T*>(&fake));
            return g_reached.load();
        }

        /**
         * The function in slot a_slot of an object's vtable.
         */
        std::uintptr_t liveSlot(const void* a_object, const int a_slot)
        {
            return (*static_cast<const std::uintptr_t* const*>(a_object))[a_slot];
        }

        template <class ID>
        std::uintptr_t addressOf(const ID a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        /**
         * One overload: the slot the declaration's call reaches against the game's slot for it, and the live object's
         * function there against the overload's function by ID. Notes it; the failure, if any, into a_failure.
         */
        void judge(Context& ctx, std::string& a_failure, const std::string_view a_overload, const int a_reached, const int a_game, const void* a_object,
            const std::uintptr_t a_function)
        {
            const auto live = a_object && a_reached >= 0 ? liveSlot(a_object, a_reached) : 0;
            ctx.note(std::string(a_overload),
                std::format("slot {:#x} (the game's {:#x}); the object's function there {:#x}, the overload's {:#x}", a_reached, a_game, live, a_function));
            if (!a_failure.empty()) {
                return;
            }
            if (a_reached != a_game) {
                a_failure = std::format("{} calls slot {:#x}, the game has it in {:#x}", a_overload, a_reached, a_game);
            } else if (a_object && live != a_function) {
                a_failure = std::format("{}: the object's slot {:#x} holds {:#x}, not the overload's function {:#x}", a_overload, a_reached, live, a_function);
            }
        }

        std::string className(const void* a_object)
        {
            const auto rtti = re::rttiName(a_object);
            return rtti ? rtti->name : "no RTTI";
        }

        // ---- TESObjectREFR::GetEditorLocation

        struct Placed
        {
            RE::NiPointer<RE::TESObjectREFR> box;
            std::uint32_t waited = 0;
        };

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx)
        {
            const auto base = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
            if (!base) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            auto position = player.data.location;
            position.x += std::sin(player.data.angle.z) * 150.0f;
            position.y += std::cos(player.data.angle.z) * 150.0f;
            const auto handle = f4cf::game::placeInWorld(*base, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        /**
         * GetEditorLocation() is slot 4C (og 337503 reads no argument and gives a BGSLocation), the four-argument one 4D
         * (og 500755 reads rdx, r8, r9 and the stack): on a placed toolbox whose ExtraStartingPosition the probe sets, the
         * four-argument call answers true with that position and angle.
         */
        Step editorLocation(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                if (placed.box) {
                    const auto reference = placed.box;
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                    placed.box = nullptr;
                }
                return a_answer;
            };
            if (ctx.step() == 0) {
                placed.box = place(ctx);
                return placed.box ? Step::next() : Step::fail("the toolbox wasn't placed");
            }
            if (!placed.box->extraList) {
                return ++placed.waited < PLACING_FRAMES ? Step::next() : finish(Step::fail("the placed toolbox got no extra data"));
            }
            auto& box = *placed.box;
            auto* location = [] {
                const auto& forms = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>();
                return forms.empty() ? nullptr : forms[0];
            }();
            const RE::NiPoint3 position{ 10.0f, 20.0f, 30.0f };
            const RE::NiPoint3 angle{ 0.0f, 0.0f, 1.0f };
            box.extraList->SetStartingLocation(&box, position, angle, location);

            std::string failure;
            RE::NiPoint3 gotPosition{}, gotAngle{};
            RE::TESForm* gotForm = nullptr;
            judge(ctx,
                failure,
                "GetEditorLocation()",
                reachedSlot<RE::TESObjectREFR>([](auto* a_ref) {
                    (void)a_ref->GetEditorLocation();
                }),
                0x4C,
                &box,
                addressOf(REL::RelocationID(337503, 2201164)));
            judge(ctx,
                failure,
                "GetEditorLocation(position, angle, form, form)",
                reachedSlot<RE::TESObjectREFR>([&](auto* a_ref) {
                    (void)a_ref->GetEditorLocation(gotPosition, gotAngle, gotForm, nullptr);
                }),
                0x4D,
                &box,
                addressOf(REL::RelocationID(500755, 2200733)));
            if (!failure.empty()) {
                return finish(Step::fail(failure));
            }

            const auto* editor = box.GetEditorLocation();
            const bool found = box.GetEditorLocation(gotPosition, gotAngle, gotForm, location);
            ctx.note("calls",
                std::format("GetEditorLocation() {} ({}); four arguments {}: form {}, position {} {} {}, angle {} {} {}",
                    static_cast<const void*>(editor),
                    editor ? className(editor) : "null",
                    found,
                    gotForm ? className(gotForm) : "null",
                    gotPosition.x,
                    gotPosition.y,
                    gotPosition.z,
                    gotAngle.x,
                    gotAngle.y,
                    gotAngle.z));
            if (editor && className(editor) != "BGSLocation") {
                return finish(Step::fail("GetEditorLocation() gave something other than a BGSLocation"));
            }
            const bool atStart = common::fEqual(gotPosition.y, 20.0f) && common::fEqual(gotPosition.z, 30.0f) && common::fEqual(gotAngle.z, 1.0f);
            if (!found || !gotForm || !atStart) {
                return finish(Step::fail("the four-argument GetEditorLocation didn't answer true with a form and ExtraStartingPosition's position and angle"));
            }
            return finish(Step::pass("both overloads reach their slots and functions; the four-argument one gives the starting position"));
        }

        // ---- IVMSaveLoadInterface::GetObjectBySaveHandle

        /**
         * GetObjectBySaveHandle(handle, type, out) is slot 0A of the VM's save-load interface (og 703850 reads r9), the
         * one without the type 0B (og 889912): both look the handle up under the VM's lock, so an unused handle gives
         * false and leaves the pointer null.
         */
        Step saveHandle(Context& ctx)
        {
            const auto vmPointer = RE::GameVM::GetSingleton() ? RE::GameVM::GetSingleton()->GetVM() : nullptr;
            auto* vm = static_cast<RE::BSScript::Internal::VirtualMachine*>(vmPointer.get());
            if (!vm) {
                return Step::fail("no script VM");
            }
            const RE::BSScript::IVMSaveLoadInterface* saveLoad = vm;
            ctx.note("VM", className(vm));
            std::string failure;
            const RE::BSScript::TypeInfo type{};
            RE::BSTSmartPointer<RE::BSScript::Object> object;
            judge(ctx,
                failure,
                "GetObjectBySaveHandle(handle, type, out)",
                reachedSlot<RE::BSScript::IVMSaveLoadInterface>([&](auto* a_vm) {
                    (void)a_vm->GetObjectBySaveHandle(0, type, object);
                }),
                0x0A,
                saveLoad,
                addressOf(REL::VariantID(703850, 2315202, 0x270AB80)));
            judge(ctx,
                failure,
                "GetObjectBySaveHandle(handle, out)",
                reachedSlot<RE::BSScript::IVMSaveLoadInterface>([&](auto* a_vm) {
                    (void)a_vm->GetObjectBySaveHandle(0, object);
                }),
                0x0B,
                saveLoad,
                addressOf(REL::VariantID(889912, 2315201, 0x270AAA0)));
            if (!failure.empty()) {
                return Step::fail(failure);
            }
            constexpr std::uint64_t UNUSED = 0xFFFFFFFFFFFFFF00ull;
            const bool typed = saveLoad->GetObjectBySaveHandle(UNUSED, type, object);
            const bool typedNull = !object;
            const bool plain = saveLoad->GetObjectBySaveHandle(UNUSED, object);
            ctx.note("calls", std::format("an unused handle: with the type {} (pointer null {}), without {} (pointer null {})", typed, typedNull, plain, !object));
            if (typed || plain || !typedNull || object) {
                return Step::fail("an unused save handle found an object");
            }
            return Step::pass("both overloads reach their slots and functions");
        }

        // ---- hkMemorySystem::SetHeapSoftLimit / GetHeapSoftLimit

        /**
         * The address a rip-relative instruction at a_at names, its opcode bytes a_opcode first (the displacement after
         * them, the instruction a_length long); 0 when other bytes are there.
         */
        std::uintptr_t ripTarget(const std::uintptr_t a_at, const std::array<std::uint8_t, 3> a_opcode, const std::size_t a_length)
        {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(a_at);
            if (std::memcmp(bytes, a_opcode.data(), a_opcode.size()) != 0) {
                return 0;
            }
            std::int32_t displacement = 0;
            std::memcpy(&displacement, bytes + a_opcode.size(), sizeof(displacement));
            return a_at + a_length + displacement;
        }

        /**
         * SetHeapSoftLimit(int) is slot 05 (og 410507 writes kFailure into the result's place), GetHeapSoftLimit() 06
         * (og 849420 returns -1). The game's bhkMemorySystem vtable comes from its constructor (og 1144148, `push rbx;
         * sub rsp, 0x20; lea rax, [rip + vtable]`): the installed instance can be a plugin's (Buffout 4 replaces it), so
         * the calls go to an object of the probe's own with the game's vtable; both functions leave `this` alone.
         */
        Step heapSoftLimit(Context& ctx)
        {
            const auto ctor = addressOf(REL::RelocationID(1144148, 2278852));
            const auto table = ripTarget(ctor + 6, { 0x48, 0x8D, 0x05 }, 7);
            const auto instanceAt = ripTarget(addressOf(REL::RelocationID(51342, 2266165)), { 0x48, 0x89, 0x0D }, 7);
            if (!table || !instanceAt) {
                return Step::fail("bhkMemorySystem's constructor or hkMemorySystem::replaceInstance doesn't start as expected");
            }
            const auto* installed = *reinterpret_cast<const void* const*>(instanceAt);
            ctx.note("instance", installed ? className(installed) : "none");

            struct alignas(16) Own
            {
                std::uintptr_t vtable;
                std::array<std::uint64_t, 0x20> rest{};
            } own{ table };

            auto* system = reinterpret_cast<RE::hkMemorySystem*>(&own);
            std::string failure;
            judge(ctx,
                failure,
                "SetHeapSoftLimit(int)",
                reachedSlot<RE::hkMemorySystem>([](auto* a_system) {
                    (void)a_system->SetHeapSoftLimit(0x100000);
                }),
                0x05,
                system,
                addressOf(REL::VariantID(410507, 2266158, 0x1B013A0)));
            judge(ctx,
                failure,
                "GetHeapSoftLimit()",
                reachedSlot<RE::hkMemorySystem>([](auto* a_system) {
                    (void)a_system->GetHeapSoftLimit();
                }),
                0x06,
                system,
                addressOf(REL::VariantID(849420, 2266159, 0x1B013B0)));
            if (!failure.empty()) {
                return Step::fail(failure);
            }
            const auto limit = system->GetHeapSoftLimit();
            const auto set = system->SetHeapSoftLimit(0x100000);
            ctx.note("calls", std::format("GetHeapSoftLimit() {}, SetHeapSoftLimit(0x100000) {}", limit, set == RE::hkResultEnum::kFailure ? "kFailure" : "kSuccess"));
            if (limit != -1 || !(set == RE::hkResultEnum::kFailure)) {
                return Step::fail("GetHeapSoftLimit() isn't -1, or the setter doesn't answer kFailure");
            }
            return Step::pass("both virtuals reach their slots and the game's functions: -1, and kFailure for the setter");
        }

        // ---- BSFile::ReadString / WriteString

        /**
         * A BSFile the engine's constructor makes in storage of the probe's own (BSFile(path, mode, bufferSize, bool),
         * OG 10739 / NG 2268933): mode 1 creates the file for writing, mode 3 opens it to read and write. The destructor
         * is the engine's (vtable slot 0, without freeing).
         */
        class OwnBSFile
        {
        public:
            OwnBSFile(const std::filesystem::path& a_path, const std::int32_t a_mode)
            {
                using ctor_t = RE::BSFile* (*)(void*, const char*, std::int32_t, std::uint64_t, bool);
                static REL::Relocation<ctor_t> ctor{ REL::RelocationID(10739, 2268933) };
                const auto text = a_path.string();
                _file = ctor(_storage->bytes.data(), text.c_str(), a_mode, 0x800, false);
            }

            OwnBSFile(const OwnBSFile&) = delete;
            OwnBSFile& operator=(const OwnBSFile&) = delete;

            ~OwnBSFile()
            {
                if (_file) {
                    using dtor_t = void* (*)(void*, std::uint32_t);
                    (*reinterpret_cast<dtor_t* const*>(_file))[0](_file, 0);
                }
            }

            [[nodiscard]] RE::BSFile* get() const noexcept
            {
                return _file;
            }

        private:
            struct alignas(16) Storage
            {
                std::array<std::byte, sizeof(RE::BSFile)> bytes{};
            };

            std::unique_ptr<Storage> _storage{ std::make_unique<Storage>() };
            RE::BSFile* _file = nullptr;
        };

        /**
         * A BSStringT<wchar_t> over a wide literal, as WriteString reads one: the data at 00, the length at 08.
         */
        struct WideView
        {
            const wchar_t* data;
            std::uint16_t size;
            std::uint16_t capacity;
            std::uint32_t pad = 0;
        };

        static_assert(sizeof(WideView) == sizeof(RE::BSStringT<wchar_t>));

        /**
         * ReadString(char) is slot 0C and ReadString(wchar_t) 0D, WriteString(char) 0F and WriteString(wchar_t) 10 (og
         * 871808 reads a byte at a time, 446653 two; 1283176 writes the length plus a NUL, 937623 twice that): the
         * probe's file gets "abc\0" and L"xyz\0" and reads them back.
         */
        Step bsFileStrings(Context& ctx)
        {
            const auto path = std::filesystem::temp_directory_path() / "REBench-overloads-bsfile.tmp";
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
            const auto cleanup = [&](Step a_answer) {
                std::filesystem::remove(path, ignored);
                return a_answer;
            };
            static constexpr wchar_t WIDE[] = L"xyz";
            const WideView wideView{ WIDE, 3, 4 };
            const auto& wide = *reinterpret_cast<const RE::BSStringT<wchar_t>*>(&wideView);
            RE::BSStringT<char> narrow;
            narrow.Set("abc", 0);

            std::string failure;
            {
                OwnBSFile own(path, 1);
                auto* file = own.get();
                if (!file || className(file) != "BSFile") {
                    return cleanup(Step::fail(std::format("the engine's constructor made a {}", file ? className(file) : "null")));
                }
                RE::BSStringT<char> readNarrow;
                RE::BSStringT<wchar_t> readWide;
                judge(ctx,
                    failure,
                    "ReadString(char)",
                    reachedSlot<RE::BSFile>([&](auto* a_file) {
                        (void)a_file->ReadString(readNarrow, 260);
                    }),
                    0x0C,
                    file,
                    addressOf(REL::VariantID(871808, 2268943, 0x1BD4E60)));
                judge(ctx,
                    failure,
                    "ReadString(wchar_t)",
                    reachedSlot<RE::BSFile>([&](auto* a_file) {
                        (void)a_file->ReadString(readWide, 260);
                    }),
                    0x0D,
                    file,
                    addressOf(REL::VariantID(446653, 2268942, 0x1BD4D30)));
                judge(ctx,
                    failure,
                    "WriteString(char)",
                    reachedSlot<RE::BSFile>([&](auto* a_file) {
                        (void)a_file->WriteString(narrow, true);
                    }),
                    0x0F,
                    file,
                    addressOf(REL::VariantID(1283176, 2268946, 0x1BD50B0)));
                judge(ctx,
                    failure,
                    "WriteString(wchar_t)",
                    reachedSlot<RE::BSFile>([&](auto* a_file) {
                        (void)a_file->WriteString(wide, true);
                    }),
                    0x10,
                    file,
                    addressOf(REL::VariantID(937623, 2268945, 0x1BD5030)));
                if (!failure.empty()) {
                    return cleanup(Step::fail(failure));
                }
                const auto wroteNarrow = file->WriteString(narrow, true);
                const auto wroteWide = file->WriteString(wide, true);
                file->Close();
                ctx.note("WriteString", std::format("char {} bytes, wchar_t {} bytes", wroteNarrow, wroteWide));
            }
            std::string bytes;
            {
                std::ifstream in{ path, std::ios::binary };
                bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            const std::string want{ "abc\0x\0y\0z\0\0\0", 12 };
            ctx.note("file", std::format("{} bytes, as written {}", bytes.size(), bytes == want));
            if (bytes != want) {
                return cleanup(Step::fail("the file doesn't hold \"abc\\0\" then L\"xyz\\0\""));
            }

            RE::BSStringT<char> readNarrow;
            RE::BSStringT<wchar_t> readWide;
            std::uint32_t narrowLength = 0, wideLength = 0;
            {
                OwnBSFile own(path, 3);
                auto* file = own.get();
                if (!file || !file->good) {
                    return cleanup(Step::fail("the engine's constructor didn't open the written file"));
                }
                narrowLength = file->ReadString(readNarrow, 260);
                wideLength = file->ReadString(readWide, 260);
                file->Close();
            }
            const std::string_view gotNarrow{ readNarrow.data() ? readNarrow.data() : "", readNarrow.size() };
            const std::wstring_view gotWide{ readWide.data() ? readWide.data() : L"", readWide.size() };
            ctx.note("ReadString", std::format("char '{}' ({}), wchar_t {} characters ({}), L\"xyz\" {}", gotNarrow, narrowLength, gotWide.size(), wideLength, gotWide == L"xyz"));
            if (gotNarrow != "abc" || gotWide != L"xyz") {
                return cleanup(Step::fail("ReadString didn't give back \"abc\" and L\"xyz\""));
            }
            return cleanup(Step::pass("each overload reaches its slot and function; the file round-trips both strings"));
        }

        // ---- IAnimationGraphManagerHolder::GetGraphVariableImpl

        /**
         * GetGraphVariableImpl(id, float&) is slot 10, (id, bool&) 11, (id, int&) 12 (the game's callers read slot 10's
         * result with movss, 11's as a byte, 12's with an integer compare): the player's overrides (Actor's) by ID.
         * Actor's float and int getters run the same code (a dword copy), so only the IDs tell them apart.
         */
        Step graphVariables(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return Step::fail("no player");
            }
            const RE::IAnimationGraphManagerHolder* holder = player;
            std::string failure;
            float asFloat = 0.0f;
            bool asBool = false;
            std::int32_t asInt = 0;
            judge(ctx,
                failure,
                "GetGraphVariableImpl(id, float&)",
                reachedSlot<RE::IAnimationGraphManagerHolder>([&](auto* a_holder) {
                    (void)a_holder->GetGraphVariableImpl(0, asFloat);
                }),
                0x10,
                holder,
                addressOf(REL::VariantID(455758, 2230542, 0xE15290)));
            judge(ctx,
                failure,
                "GetGraphVariableImpl(id, bool&)",
                reachedSlot<RE::IAnimationGraphManagerHolder>([&](auto* a_holder) {
                    (void)a_holder->GetGraphVariableImpl(0, asBool);
                }),
                0x11,
                holder,
                addressOf(REL::VariantID(1506613, 2230543, 0xE152F0)));
            judge(ctx,
                failure,
                "GetGraphVariableImpl(id, int&)",
                reachedSlot<RE::IAnimationGraphManagerHolder>([&](auto* a_holder) {
                    (void)a_holder->GetGraphVariableImpl(0, asInt);
                }),
                0x12,
                holder,
                addressOf(REL::VariantID(974083, 2230544, 0xE15350)));
            return failure.empty() ? Step::pass("each overload reaches its slot and Actor's function for it") : Step::fail(failure);
        }

        // ---- Scaleform::MemoryHeap Alloc / AllocAutoHeap

        /**
         * The SDK's order, which the game's callers confirm: Alloc(size, info) is slot 0A (327 calls pass a size and a
         * null info), Alloc(size, align, info) 09, AllocAutoHeap(ptr, size, info) 0E, (ptr, size, align, info) 0D. On
         * the global heap: an aligned Alloc honours the alignment, AllocAutoHeap allocates from the heap the pointer is in.
         */
        Step scaleformHeap(Context& ctx)
        {
            auto* heap = RE::Scaleform::Memory::GetGlobalHeap();
            if (!heap) {
                return Step::fail("no global Scaleform heap");
            }
            std::string failure;
            judge(ctx,
                failure,
                "Alloc(size, info)",
                reachedSlot<RE::Scaleform::MemoryHeap>([](auto* a_heap) {
                    (void)a_heap->Alloc(64);
                }),
                0x0A,
                nullptr,
                0);
            judge(ctx,
                failure,
                "Alloc(size, align, info)",
                reachedSlot<RE::Scaleform::MemoryHeap>([](auto* a_heap) {
                    (void)a_heap->Alloc(64, 256);
                }),
                0x09,
                nullptr,
                0);
            judge(ctx,
                failure,
                "AllocAutoHeap(ptr, size, info)",
                reachedSlot<RE::Scaleform::MemoryHeap>([&](auto* a_heap) {
                    (void)a_heap->AllocAutoHeap(heap, 32);
                }),
                0x0E,
                nullptr,
                0);
            judge(ctx,
                failure,
                "AllocAutoHeap(ptr, size, align, info)",
                reachedSlot<RE::Scaleform::MemoryHeap>([&](auto* a_heap) {
                    (void)a_heap->AllocAutoHeap(heap, 32, 128);
                }),
                0x0D,
                nullptr,
                0);
            if (!failure.empty()) {
                return Step::fail(failure);
            }
            auto* plain = heap->Alloc(64);
            auto* aligned = heap->Alloc(64, 256);
            auto* autoPlain = plain ? heap->AllocAutoHeap(plain, 32) : nullptr;
            auto* autoAligned = plain ? heap->AllocAutoHeap(plain, 32, 128) : nullptr;
            const auto usable = plain ? heap->GetUsableSize(plain) : 0;
            const bool sameHeap = autoPlain && heap->GetAllocHeap(autoPlain) == heap->GetAllocHeap(plain);
            const auto offAligned = reinterpret_cast<std::uintptr_t>(aligned) % 256;
            const auto offAutoAligned = reinterpret_cast<std::uintptr_t>(autoAligned) % 128;
            ctx.note("calls",
                std::format("Alloc(64) usable {}; Alloc(64, 256) at +{} of 256; AllocAutoHeap same heap {}; AllocAutoHeap(…, 128) at +{} of 128",
                    usable,
                    offAligned,
                    sameHeap,
                    offAutoAligned));
            for (auto* block : { autoAligned, autoPlain, aligned, plain }) {
                if (block) {
                    heap->Free(block);
                }
            }
            if (!plain || !aligned || !autoPlain || !autoAligned || usable < 64 || offAligned || offAutoAligned || !sameHeap) {
                return Step::fail("an allocation failed, came out misaligned, or AllocAutoHeap used another heap");
            }
            return Step::pass("each overload reaches the slot the game's callers use; the allocations honour their alignments");
        }
    }

    REBENCH_PROBE("OVL", "editor-location", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "TESObjectREFR::GetEditorLocation's two overloads reach slots 4C / 4D and their functions; the four-argument one "
                           "gives a placed toolbox's starting position",
        },
        editorLocation);

    REBENCH_PROBE("OVL", "save-handle", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "IVMSaveLoadInterface::GetObjectBySaveHandle's two overloads reach slots 0A / 0B and the VM's functions; an "
                           "unused handle finds nothing",
        },
        saveHandle);

    REBENCH_PROBE("OVL", "heap-soft-limit", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "hkMemorySystem::SetHeapSoftLimit and GetHeapSoftLimit reach slots 05 / 06 and their functions: -1, and kFailure for "
                           "the setter",
        },
        heapSoftLimit);

    REBENCH_PROBE("OVL", "bsfile-strings", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "BSFile::ReadString / WriteString's char and wchar_t overloads reach slots 0C / 0D and 0F / 10 and their "
                           "functions; a file of the probe's own round-trips both strings",
        },
        bsFileStrings);

    REBENCH_PROBE("OVL", "graph-variables", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "IAnimationGraphManagerHolder::GetGraphVariableImpl's float, bool and int overloads reach slots 10 / 11 / 12 and "
                           "the player's functions for them",
        },
        graphVariables);

    REBENCH_PROBE("OVL", "scaleform-heap", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "Scaleform MemoryHeap's Alloc and AllocAutoHeap overloads reach the slots the game's callers use; aligned "
                           "allocations on the global heap honour their alignment",
        },
        scaleformHeap);
}
