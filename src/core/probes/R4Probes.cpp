// Round 4 (R4) of the beyond-libxse items: tier-1 and tier-2 functions, globals, events and classes mods use, by area
// (core, files, script, world, refs, scene, render, ui, extra, havok, misc). Each area keeps its helpers in its own namespace.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

// Windows.h (through CommonUtils.h) defines near and far as empty macros: NiFrustum has members of those names.
#undef near
#undef far

// ---- area core
extern "C" __declspec(dllimport) int __stdcall GetThreadPriority(void* a_thread);

namespace re_bench::probe::r4_core
{
    namespace
    {
        /**
         * The serving thread is the engine's (RTTI) and running; SetThreadPriority moves the priority Windows reports for
         * its handle, and back.
         */
        std::optional<std::string> checkServingThread(Context& ctx)
        {
            auto* thread = RE::JobListManager::ServingThread::GetSingleton();
            if (!thread) {
                return "ServingThread::GetSingleton() is null";
            }
            const auto rtti = re::rttiName(thread);
            if (!rtti || rtti->name != "JobListManager::ServingThread") {
                return std::format("the singleton's class is {}", rtti ? rtti->name : "unknown");
            }
            if (!thread->threadHandle || thread->threadID == 0) {
                return "the serving thread has no handle or id";
            }
            // Priorities at or above normal only: a mod may lift a below-normal request (the 1.11.240 install's Addictol
            // keeps every thread above idle), so the restore is a note.
            const int before = GetThreadPriority(thread->threadHandle);
            const int first = before == 1 ? 2 : 1;
            const int second = first == 1 ? 2 : 1;
            thread->SetThreadPriority(first);
            const int movedFirst = GetThreadPriority(thread->threadHandle);
            thread->SetThreadPriority(second);
            const int movedSecond = GetThreadPriority(thread->threadHandle);
            thread->SetThreadPriority(before);
            const int after = GetThreadPriority(thread->threadHandle);
            ctx.note("serving thread priority", std::format("{} -> {} -> {} -> {}", before, movedFirst, movedSecond, after));
            if (movedFirst != first || movedSecond != second) {
                return "SetThreadPriority doesn't move the thread's Windows priority";
            }
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R4", "core-threads", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "JobListManager::ServingThread's singleton is the engine's running thread (RTTI); BSThread::SetThreadPriority moves its Windows priority and back",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkServingThread(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("the serving thread is the engine's; SetThreadPriority moves its priority");
        });

    // RegisterFormFactory puts a factory in an empty slot of the table GetFormFactories reads; UnregisterFormFactory
    // empties it again
    REBENCH_PROBE("R4", "core-formfactory", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "IFormFactory::RegisterFormFactory / UnregisterFormFactory set and clear a slot of the table GetFormFactories() reads",
        },
        [](Context& ctx) -> Step {
            const auto factories = RE::IFormFactory::GetFormFactories();
            RE::IFormFactory* known = nullptr;
            std::size_t empty = factories.size();
            for (std::size_t i = 0; i < factories.size(); ++i) {
                if (factories[i] && !known) {
                    known = factories[i];
                }
                if (!factories[i] && empty == factories.size()) {
                    empty = i;
                }
            }
            if (!known || empty == factories.size()) {
                return Step::fail("no factory, or no empty slot, in the table");
            }
            const auto id = static_cast<RE::ENUM_FORM_ID>(empty);
            RE::IFormFactory::RegisterFormFactory(id, known);
            const bool set = factories[empty] == known;
            RE::IFormFactory::UnregisterFormFactory(id);
            const bool cleared = factories[empty] == nullptr;
            ctx.note("slot", std::to_string(empty));
            if (!set) {
                return Step::fail("RegisterFormFactory didn't fill the slot");
            }
            if (!cleared) {
                return Step::fail("UnregisterFormFactory didn't empty the slot");
            }
            return Step::pass("the slot fills and empties");
        });

    // SPrintF formats into a BSString and a BSStaticStringT<260>; their text and length are what printf gives
    REBENCH_PROBE("R4", "core-sprintf", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BSStringT<char>::SPrintF and BSStaticStringT<260>::SPrintF format like printf and return the length",
        },
        [](Context& ctx) -> Step {
            RE::BSStringT<char> dynamic;
            const int dynamicLength = dynamic.SPrintF("%d-%s", 42, "ab");
            RE::BSStaticStringT<260> fixed;
            const int fixedLength = fixed.SPrintF("%u:%.1f", 7u, 2.5);
            const std::string_view dynamicText = dynamic.c_str() ? dynamic.c_str() : "";
            const std::string_view fixedText = fixed.c_str() ? fixed.c_str() : "";
            ctx.note("BSString", std::format("{} ({})", dynamicText, dynamicLength));
            ctx.note("BSStaticStringT<260>", std::format("{} ({})", fixedText, fixedLength));
            if (dynamicText != "42-ab" || dynamicLength != 5 || dynamic.length() != 5) {
                return Step::fail("BSString's SPrintF gave another text or length");
            }
            if (fixedText != "7:2.5" || fixedLength != 5 || fixed.length() != 5) {
                return Step::fail("BSStaticStringT<260>'s SPrintF gave another text or length");
            }
            return Step::pass("both format like printf");
        });

    // The model processor DBTraits::Create calls is TESModelDB's TESProcessor (RTTI), whose PostCreate sits in the slot
    // BSModelProcessor declares for it
    REBENCH_PROBE("R4", "core-modelprocessor", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BSModelDB::BSModelProcessor::GetSingleton() is TESModelDB's TESProcessor (RTTI) and its slot 1 is TESProcessor::PostCreate",
        },
        [](Context& ctx) -> Step {
            const auto* processor = RE::BSModelDB::BSModelProcessor::GetSingleton();
            if (!processor) {
                return Step::fail("no model processor");
            }
            const auto rtti = re::rttiName(processor);
            ctx.note("class", rtti ? rtti->name : "unknown");
            if (!rtti || rtti->name.find("TESProcessor") == std::string::npos) {
                return Step::fail("the processor isn't TESModelDB's TESProcessor");
            }
            static REL::Relocation<std::uintptr_t> postCreate{ REL::VariantID(957936, 2192618, 0x13EA80) };
            const auto* vtable = *reinterpret_cast<const std::uintptr_t* const*>(processor);
            if (vtable[1] != postCreate.address()) {
                return Step::fail("slot 1 isn't TESProcessor::PostCreate");
            }
            return Step::pass("the processor is TESProcessor, with PostCreate in slot 1");
        });
}

// ---- area files
namespace re_bench::probe::r4_files
{
    namespace
    {
        constexpr std::uint32_t TES4 = 0x34534554; // 'TES4'
        constexpr std::uint32_t HEDR = 0x52444548; // 'HEDR'
        constexpr std::uint32_t FULL = 0x4C4C5546; // 'FULL'
        constexpr RE::TESFormID PISTOL_10MM = 0x4822; // Fallout4.esm's 10mm pistol

        // A zeroed block the size of a TESFile: the flag getters and the index helpers read only a few members, so the
        // engine's functions and FO4-CommonLib's bodies run on the same fake without touching a loaded file.
        struct FakeFile
        {
            alignas(16) std::array<std::byte, sizeof(RE::TESFile)> storage{};

            RE::TESFile* get()
            {
                return reinterpret_cast<RE::TESFile*>(storage.data());
            }

            void setFlags(std::uint32_t a_flags)
            {
                std::memcpy(&get()->flags, &a_flags, sizeof(a_flags));
            }
        };

        /**
         * FO4-CommonLib's inline TESFile flag getters, SetChecked, GetIndexFile and GetThreadSafeParent against the
         * engine's own functions on fake files; AdjustFormIDFileIndex too where the engine has it (VR inlines it).
         */
        std::optional<std::string> checkFileHelpers(Context& ctx)
        {
            using getter_t = bool (*)(const RE::TESFile*);
            static REL::Relocation<getter_t> getChecked{ REL::RelocationID(1581480, 2192552) };
            static REL::Relocation<getter_t> qDelocalized{ REL::RelocationID(517341, 2192554) };
            static REL::Relocation<getter_t> getOptimized{ REL::RelocationID(1408340, 2192550) };
            static REL::Relocation<getter_t> getMaster{ REL::RelocationID(1328908, 2192547) };
            static REL::Relocation<void (*)(RE::TESFile*, bool)> setChecked{ REL::RelocationID(704329, 2192551) };
            static REL::Relocation<RE::TESFile* (*)(const RE::TESFile*, std::uint32_t)> getIndexFile{ REL::RelocationID(121255, 2192503) };
            static REL::Relocation<RE::TESFile* (*)(const RE::TESFile*)> getParent{ REL::RelocationID(1367043, 2192557) };

            FakeFile a, b, c;
            for (const std::uint32_t raw : { 0u, 0x1u, 0x4u, 0x8u, 0xCu, 0x10u, 0x80u, 0x95u, 0xFFFFFFFFu }) {
                a.setFlags(raw);
                auto* file = a.get();
                if (file->IsChecked() != getChecked(file) || file->IsDelocalized() != qDelocalized(file) || file->IsOptimizedFile() != getOptimized(file) ||
                    file->IsMaster() != getMaster(file)) {
                    return std::format("a flag getter differs from the engine's for flags {:08X}", raw);
                }
                for (const bool checked : { true, false }) {
                    a.setFlags(raw);
                    b.setFlags(raw);
                    setChecked(a.get(), checked);
                    b.get()->SetChecked(checked);
                    if (a.get()->flags.underlying() != b.get()->flags.underlying()) {
                        return std::format("SetChecked({}) on {:08X}: the engine gives {:08X}, CL {:08X}", checked, raw, a.get()->flags.underlying(), b.get()->flags.underlying());
                    }
                }
            }

            // a's masters are b and c; c is a thread-safe copy of b, which is one of a
            std::array<RE::TESFile*, 2> masters{ b.get(), c.get() };
            a.get()->masterCount = 2;
            a.get()->masterPtrs = masters.data();
            b.get()->threadSafeParent = a.get();
            c.get()->threadSafeParent = b.get();
            for (std::uint32_t i = 0; i < 5; ++i) {
                if (a.get()->GetIndexFile(i) != getIndexFile(a.get(), i)) {
                    return std::format("GetIndexFile({}) differs from the engine's", i);
                }
            }
            a.get()->masterPtrs = nullptr;
            if (a.get()->GetIndexFile(1) != getIndexFile(a.get(), 1) || a.get()->GetIndexFile(1)) {
                return "GetIndexFile without masterPtrs differs from the engine's";
            }
            for (auto* file : { a.get(), b.get(), c.get() }) {
                if (file->GetThreadSafeParent() != getParent(file)) {
                    return "GetThreadSafeParent differs from the engine's";
                }
            }
            if (c.get()->GetThreadSafeParent() != a.get()) {
                return "GetThreadSafeParent of a copy's copy isn't the first file";
            }

            // the load order index: a full file at 0x45, then a light one at FE:123
            a.get()->compileIndex = 0x45;
            a.get()->smallFileCompileIndex = 0x123;
            std::string adjusted;
            for (const std::uint32_t raw : { 0u, 0x200u }) {
                a.setFlags(raw);
                for (const RE::TESFormID local : { 0x00000800u, 0x01000ABCu, 0xFE123456u }) {
                    auto ours = local;
                    a.get()->AdjustFormIDFileIndex(ours);
                    const auto expected = raw ? 0xFE123000 | (local & 0xFFF) : 0x45000000 | (local & 0xFFFFFF);
                    if (ours != expected) {
                        return std::format("AdjustFormIDFileIndex({:08X}) gives {:08X}, not {:08X}", local, ours, expected);
                    }
                    if (!REL::Module::IsVR()) {
                        static REL::Relocation<void (*)(const RE::TESFile*, RE::TESFormID&)> adjust{ REL::RelocationID(358177, 2192549) };
                        auto engine = local;
                        adjust(a.get(), engine);
                        if (engine != ours) {
                            return std::format("AdjustFormIDFileIndex({:08X}): the engine gives {:08X}, CL {:08X}", local, engine, ours);
                        }
                    }
                }
            }
            ctx.note("AdjustFormIDFileIndex", REL::Module::IsVR() ? "the formula (VR inlines the engine's)" : "against the engine's");
            return std::nullopt;
        }

        /**
         * BGSLocalizedString's QString/QLength/QEmpty/GetEquals against the engine's on a string with an "<ID=" prefix,
         * a plain one and an empty one.
         */
        std::optional<std::string> checkLocalizedStrings(Context& ctx)
        {
            using string_t = const RE::BGSLocalizedString*;
            static REL::Relocation<const char* (*)(string_t)> qString{ REL::RelocationID(1512259, 2194229) };
            static REL::Relocation<std::uint32_t (*)(string_t)> qLength{ REL::RelocationID(1152694, 2194231) };
            static REL::Relocation<bool (*)(string_t)> qEmpty{ REL::RelocationID(620882, 2194232) };
            static REL::Relocation<bool (*)(string_t, const char*)> getEquals{ REL::RelocationID(607142, 2194234) };

            RE::BGSLocalizedString prefixed, plain, empty;
            prefixed = "<ID=00001234>Hello";
            plain = "Plain";
            for (const auto* text : { &prefixed, &plain, &empty }) {
                const char* engine = qString(text);
                const std::string_view engineText = engine ? engine : "";
                if (engineText != text->QString() || qLength(text) != text->QLength() || qEmpty(text) != text->QEmpty()) {
                    return std::format("'{}': the engine gives '{}' ({}), CL '{}' ({})", text->c_str(), engineText, qLength(text), text->QString(), text->QLength());
                }
                if (!text->QEmpty()) {
                    const std::string same{ text->QString() };
                    if (getEquals(text, same.c_str()) != text->GetEquals(same.c_str()) || !text->GetEquals(same.c_str()) ||
                        getEquals(text, text->c_str()) != text->GetEquals(text->c_str())) {
                        return std::format("GetEquals on '{}' differs from the engine's", text->c_str());
                    }
                }
            }
            if (std::string_view{ prefixed.QString() } != "Hello" || prefixed.QLength() != 5) {
                return std::format("the prefixed string reads '{}'", prefixed.QString());
            }
            ctx.note("prefixed", std::format("'{}' -> '{}'", prefixed.c_str(), prefixed.QString()));

            // A prefix alone is empty to the engine (QEmpty) and not to empty(); assigning to a prefixed string keeps the
            // prefix, and length() must stay strlen(c_str()).
            RE::BGSLocalizedString prefixOnly, reassigned;
            prefixOnly = "<ID=00001234>";
            if (qEmpty(&prefixOnly) != prefixOnly.QEmpty() || !prefixOnly.QEmpty()) {
                return std::format("a prefix alone: the engine's QEmpty {}, CL's {}", qEmpty(&prefixOnly), prefixOnly.QEmpty());
            }
            reassigned = "<ID=00001234>Old";
            reassigned = "New";
            ctx.note("reassigned", std::format("'{}': length() {}, strlen {}", reassigned.c_str(), reassigned.length(), std::strlen(reassigned.c_str())));
            if (std::string_view{ reassigned.QString() } != "New" || reassigned.length() != std::strlen(reassigned.c_str()) || qLength(&reassigned) != reassigned.QLength()) {
                return std::format("assigning to a prefixed string: '{}' length() {} (strlen {}), engine QLength {}",
                    reassigned.c_str(),
                    reassigned.length(),
                    std::strlen(reassigned.c_str()),
                    qLength(&reassigned));
            }

            // How many loaded names carry the prefix: c_str() and length() keep it, the engine's getters don't.
            std::size_t named = 0, withPrefix = 0;
            std::string first;
            {
                const auto [forms, lock] = RE::TESForm::GetAllForms();
                const RE::BSAutoReadLock locker(lock.get());
                if (forms) {
                    for (const auto& [id, form] : *forms) {
                        const auto* full = form ? form->As<RE::TESFullName>() : nullptr;
                        if (!full || full->fullName.empty()) {
                            continue;
                        }
                        ++named;
                        if (std::strncmp(full->fullName.c_str(), "<ID=", 4) == 0) {
                            if (withPrefix++ == 0) {
                                first = std::format("{:08X} '{}'", id, full->fullName.c_str());
                            }
                        }
                    }
                }
            }
            ctx.note("names with the <ID= prefix", std::format("{} of {}{}", withPrefix, named, first.empty() ? "" : ", first " + first));
            return std::nullopt;
        }

        /**
         * IEntryDB's static queries: a vanilla archived file is in the resource directory as BSResource::Exists says,
         * a made-up one in neither; whether the main thread may wait for a load is noted.
         */
        std::optional<std::string> checkResourceDirectory(Context& ctx)
        {
            RE::BSResource::ID found, missing;
            found.GenerateFromPath("Interface/fontconfig.txt");
            missing.GenerateFromPath("Interface/REBench-r4-missing.txt");
            const bool inDirectory = RE::BSResource::IEntryDB::ExistsIn(found);
            const bool exists = RE::BSResource::Exists("Interface/fontconfig.txt");
            if (RE::BSResource::IEntryDB::ExistsIn(missing)) {
                return "ExistsIn finds a file that doesn't exist";
            }
            ctx.note("fontconfig.txt", std::format("ExistsIn {}, Exists {}", inDirectory, exists));
            ctx.note("QCanRequestWait (main thread)", RE::BSResource::IEntryDB::QCanRequestWait() ? "yes" : "no");
            return std::nullopt;
        }

        // What the worker thread found in its copy of Fallout4.esm.
        struct PluginRead
        {
            std::string error;
            std::string notes;
            std::string name; // the 10mm pistol's FULL, as LoadChunk read it
        };

        /**
         * On a thread of its own, the thread's copy of Fallout4.esm: the header record through TESRewind, NextChunk,
         * TESRewindChunk and SetOffsetChunk, the next record through GetNextForm, then the 10mm pistol's FULL chunk
         * read by BGSLocalizedString::LoadChunk.
         */
        void readPlugin(RE::TESFile* a_file, RE::TESForm* a_pistol, PluginRead& a_out)
        {
            auto* copy = a_file->GetThreadSafeFile(0x10000);
            if (!copy || copy == a_file) {
                a_out.error = "no thread-safe copy for the worker";
                return;
            }
            copy->TESRewind(true);
            if (copy->currentform.form != TES4 || copy->currentchunkID.underlying() != static_cast<std::int32_t>(HEDR)) {
                a_out.error = std::format("TESRewind(true) is at {:08X}/{:08X}", copy->currentform.form, copy->currentchunkID.underlying());
                return;
            }
            const bool next = copy->NextChunk();
            const auto second = copy->currentchunkID.underlying();
            if (!next || second == static_cast<std::int32_t>(HEDR) || !copy->TESRewindChunk() || copy->currentchunkID.underlying() != static_cast<std::int32_t>(HEDR)) {
                a_out.error = std::format("NextChunk gave {:08X}, TESRewindChunk {:08X}", second, copy->currentchunkID.underlying());
                return;
            }
            static_cast<void>(copy->NextChunk());
            if (!copy->SetOffsetChunk(copy->fileoffset + 0x18) || copy->currentchunkID.underlying() != static_cast<std::int32_t>(HEDR)) {
                a_out.error = std::format("SetOffsetChunk(the first chunk) reads {:08X}", copy->currentchunkID.underlying());
                return;
            }
            if (!copy->GetNextForm() || copy->currentform.form == TES4) {
                a_out.error = std::format("GetNextForm after the header is at {:08X}", copy->currentform.form);
                return;
            }
            a_out.notes = std::format("after TES4: {:08X}; header chunk 2: {:08X}", copy->currentform.form, second);

            if (!copy->FindForm(a_pistol)) {
                a_out.error = "FindForm(10mm pistol) failed";
                return;
            }
            for (std::uint32_t i = 0; i < 300 && copy->currentchunkID.underlying() != static_cast<std::int32_t>(FULL); ++i) {
                if (!copy->NextChunk()) {
                    break;
                }
            }
            if (copy->currentchunkID.underlying() != static_cast<std::int32_t>(FULL)) {
                a_out.error = "the 10mm pistol's record has no FULL chunk";
                return;
            }
            RE::BGSLocalizedString name;
            name.LoadChunk(*copy);
            a_out.name = name.QString();
            a_out.notes += std::format("; delocalized {}", copy->IsDelocalized());
        }

        /**
         * TESFileArray::GetOrCreate gives a form's own shared file list back for the same files.
         */
        std::optional<std::string> checkFileArray(Context& ctx)
        {
            for (const RE::TESFormID id : { PISTOL_10MM, 0x7u, 0x14u, 0x4D4Au }) {
                const auto* form = RE::TESForm::GetFormByID(id);
                const auto* array = form ? form->sourceFiles.array : nullptr;
                if (!array || array->empty()) {
                    continue;
                }
                auto* files = const_cast<RE::TESFile**>(array->data());
                const auto* found = RE::TESFileArray::GetOrCreate(files, array->size());
                if (found != array) {
                    return std::format("GetOrCreate for {:08X}'s {} files gave another list", id, array->size());
                }
                ctx.note("GetOrCreate", std::format("{:08X}'s list ({} files) given back", id, array->size()));
                return std::nullopt;
            }
            return "no form has a source file list";
        }
    }

    // FO4-CommonLib's inline TESFile and BGSLocalizedString helpers against the engine's own functions, and IEntryDB's
    // static queries against BSResource::Exists.
    REBENCH_PROBE("R4", "files-inline-helpers", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "TESFile::IsChecked/IsDelocalized/IsOptimizedFile/SetChecked/GetIndexFile/GetThreadSafeParent/AdjustFormIDFileIndex, "
                           "BGSLocalizedString::QString/QLength/QEmpty/GetEquals against the engine's; IEntryDB::ExistsIn/QCanRequestWait",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkFileHelpers(ctx)) {
                return Step::fail(*error);
            }
            if (const auto error = checkLocalizedStrings(ctx)) {
                return Step::fail(*error);
            }
            if (const auto error = checkResourceDirectory(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("the inline helpers match the engine's functions");
        });

    // Fallout4.esm read through a worker's copy with the new reader calls, the 10mm pistol's FULL against its loaded
    // name, and the pistol's shared file list.
    REBENCH_PROBE("R4", "files-plugin-read", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESFile::TESRewind/TESRewindChunk/SetOffsetChunk/GetNextForm, BGSLocalizedString::LoadChunk, TESFileArray::GetOrCreate",
        },
        [](Context& ctx) -> Step {
            auto* file = const_cast<RE::TESFile*>(RE::TESDataHandler::GetSingleton()->LookupModByName("Fallout4.esm"));
            auto* pistol = RE::TESForm::GetFormByID(PISTOL_10MM);
            auto* weapon = pistol ? pistol->As<RE::TESObjectWEAP>() : nullptr;
            if (!file || !weapon) {
                return Step::fail("Fallout4.esm or its 10mm pistol isn't loaded");
            }
            PluginRead read;
            std::thread worker([&] {
                readPlugin(file, pistol, read);
            });
            worker.join();
            if (!read.error.empty()) {
                return Step::fail(read.error);
            }
            const std::string_view loaded = static_cast<const RE::TESFullName*>(weapon)->GetFullName();
            if (read.name != loaded) {
                return Step::fail(std::format("LoadChunk read '{}', the form's name is '{}'", read.name, loaded));
            }
            ctx.note("read", read.notes);
            ctx.note("10mm pistol", read.name);
            if (const auto error = checkFileArray(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("the header and the pistol's name read through the new reader calls");
        });

    // The save buffer's new writers round trip in memory: engine-made buffers, the variable-size value written after
    // what follows it, points and a raw copy, then the load buffer reads them all back.
    REBENCH_PROBE("R4", "files-save-writes", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSSaveGameBuffer::StartVariableSizedValue/SaveVariableSizedValue(value, offset)/SaveData(NiPoint3A)/SaveDataToBuffer",
        },
        [](Context& ctx) -> Step {
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (!manager || manager->simulatedMode) {
                return Step::fail("no save manager, or it only measures (simulatedMode)");
            }
            alignas(8) std::byte saveStorage[sizeof(RE::BGSSaveGameBuffer)]{};
            alignas(8) std::byte loadStorage[sizeof(RE::BGSLoadGameBuffer)]{};
            static REL::Relocation<void* (*)(void*)> saveCtor{ RE::BGSSaveGameBuffer::ConstructorID };
            static REL::Relocation<void (*)(void*)> saveDtor{ RE::BGSSaveGameBuffer::DestructorID };
            static REL::Relocation<void* (*)(void*)> loadCtor{ RE::BGSLoadGameBuffer::ConstructorID };
            static REL::Relocation<void (*)(void*)> loadDtor{ RE::BGSLoadGameBuffer::DestructorID };
            auto* save = static_cast<RE::BGSSaveGameBuffer*>(saveCtor(saveStorage));
            auto* load = static_cast<RE::BGSLoadGameBuffer*>(loadCtor(loadStorage));

            std::string failure;
            save->ExpandBuffer(64);
            const auto start = save->StartVariableSizedValue();
            save->SaveString("abc");
            const auto beforeValue = save->bufferPosition;
            save->SaveVariableSizedValue(300, start);
            if (start != 0 || beforeValue != 6 || save->bufferPosition != 7) {
                failure = std::format("the value reserved at {}, positions {} then {}", start, beforeValue, save->bufferPosition);
            }
            const RE::NiPoint3A points[2]{ { 1.0F, 2.0F, 3.0F }, { 4.0F, 5.0F, 6.0F } };
            const std::uint32_t marker = 0xC0FFEE11;
            if (failure.empty()) {
                save->SaveData(points, static_cast<std::uint32_t>(sizeof(points)), 4);
                save->SaveDataToBuffer(&marker, static_cast<std::uint32_t>(sizeof(marker)), save->bufferPosition, false);
                if (save->bufferPosition != 7 + 24 + 4) {
                    failure = std::format("SaveData and SaveDataToBuffer moved to {}", save->bufferPosition);
                }
            }
            if (failure.empty()) {
                load->buffer = save->buffer;
                load->bufferSize = save->bufferPosition;
                load->bufferPosition = 0;
                std::uint16_t value = 0;
                char text[16]{};
                float floats[6]{};
                std::uint32_t readMarker = 0;
                load->LoadDataEndian(&value, 2, 2);
                static_cast<void>(load->LoadStringA(text));
                load->LoadDataEndian(floats, static_cast<std::uint32_t>(sizeof(floats)), 4);
                load->LoadDataEndian(&readMarker, 4, 4);
                bool pointsMatch = true;
                for (std::size_t i = 0; i < 6; ++i) {
                    pointsMatch = pointsMatch && common::fEqual(floats[i], static_cast<float>(i + 1));
                }
                if (value != 0x4B1 || std::strcmp(text, "abc") != 0 || !pointsMatch || readMarker != marker || load->bufferPosition != load->bufferSize) {
                    failure = std::format("read back {:X}, '{}', points {}, {:08X}, at {} of {}", value, text, pointsMatch, readMarker, load->bufferPosition, load->bufferSize);
                }
                load->buffer = nullptr; // the save buffer's: its own destructor frees it
                load->bufferSize = 0;
            }
            ctx.note("bytes", std::to_string(save->bufferPosition));
            loadDtor(load);
            saveDtor(save);
            return failure.empty() ? Step::pass("the variable-size value, the points and the raw copy read back") : Step::fail(failure);
        });

    // BSSystemFile::DeleteFileA on a file the probe writes to the system's temporary folder: deleted (0), then
    // the second call fails (6).
    REBENCH_PROBE("R4", "files-delete", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BSSystemFile::DeleteFileA on the probe's own temporary file",
        },
        [](Context& ctx) -> Step {
            const auto path = std::filesystem::temp_directory_path() / "REBench-r4-delete.tmp";
            {
                std::ofstream out{ path, std::ios::binary };
                out << "REBench r4";
            }
            if (!std::filesystem::exists(path)) {
                return Step::fail("the temporary file couldn't be written");
            }
            const auto text = path.string();
            const auto first = RE::BSSystemFile::DeleteFileA(text.c_str());
            const bool gone = !std::filesystem::exists(path);
            const auto second = RE::BSSystemFile::DeleteFileA(text.c_str());
            std::error_code error;
            std::filesystem::remove(path, error);
            ctx.note("codes", std::format("{} then {}", first, second));
            if (first != 0 || !gone || second == 0) {
                return Step::fail(std::format("DeleteFileA gave {} (file gone: {}), then {}", first, gone, second));
            }
            return Step::pass("the file deleted, the second call failed");
        });
}

// ---- area script
namespace re_bench::probe::r4_script
{
    namespace
    {
        constexpr RE::TESFormID STIMPAK = 0x23736;

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "no object";
        }

        RE::BSTSmartPointer<RE::BSScript::IVirtualMachine> virtualMachine()
        {
            const auto game = RE::GameVM::GetSingleton();
            return game ? game->GetVM() : nullptr;
        }

        /**
         * An event source's sink arrays, read by their layout: BSTEventSource keeps them private.
         */
        struct SourceView
        {
            RE::BSSpinLock lock;
            RE::BSTArray<void*> sinks;
            RE::BSTArray<void*> pendingRegisters;
        };

        /**
         * Whether the event's source lists the handler's sink of that event (as a registered or pending sink).
         */
        template <class Event, class Handler>
        bool registered(Handler& a_handler)
        {
            const auto source = Event::GetEventSource();
            if (!source) {
                return false;
            }
            const void* sink = static_cast<RE::BSTEventSink<Event>*>(std::addressof(a_handler));
            const auto& view = *reinterpret_cast<const SourceView*>(source);
            const auto has = [&](const RE::BSTArray<void*>& a_list) {
                return std::find(a_list.begin(), a_list.end(), sink) != a_list.end();
            };
            return has(view.sinks) || has(view.pendingRegisters);
        }

        /**
         * The checks both handlers share: the class by RTTI, and the game VM, its handle policy and its VM.
         */
        template <class Handler>
        std::string checkHandler(Handler* a_handler, std::string_view a_class)
        {
            if (!a_handler) {
                return std::format("{}: no singleton", a_class);
            }
            const auto gameVM = RE::GameVM::GetSingleton();
            std::string wrong;
            if (className(a_handler) != a_class) {
                wrong += std::format(" is a {}", className(a_handler));
            }
            if (a_handler->gameVM != gameVM) {
                wrong += " gameVM";
            }
            if (className(a_handler->handlePolicy) != "GameScript::HandlePolicy") {
                wrong += " handlePolicy is a " + className(a_handler->handlePolicy);
            }
            if (!gameVM || a_handler->vm.get() != gameVM->GetVM().get()) {
                wrong += " vm";
            }
            return wrong.empty() ? std::string() : std::format("{}:{}", a_class, wrong);
        }

        Step handlers(Context& ctx)
        {
            auto* fragments = RE::GameScript::FragmentEventHandler::GetSingleton();
            auto* inventory = RE::GameScript::InventoryEventHandler::GetSingleton();
            std::string wrong = checkHandler(fragments, "GameScript::FragmentEventHandler");
            wrong += checkHandler(inventory, "GameScript::InventoryEventHandler");
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            if (fragments->fragmentSystem != std::addressof(RE::GameVM::GetSingleton()->fragmentSystem)) {
                return Step::fail("FragmentEventHandler::fragmentSystem isn't the game VM's");
            }
            // each sink base sits where its event's source has it registered (HolotapeChatterEvent has no source in CL)
            const std::pair<const char*, bool> sinks[] = {
                { "TerminalMenuItemRunEvent", registered<RE::TerminalMenuItemRunEvent>(*fragments) },
                { "TESPackageEvent", registered<RE::TESPackageEvent>(*fragments) },
                { "TESPerkEntryRunEvent", registered<RE::TESPerkEntryRunEvent>(*fragments) },
                { "TESQuestStageEvent", registered<RE::TESQuestStageEvent>(*fragments) },
                { "TESSceneActionEvent", registered<RE::TESSceneActionEvent>(*fragments) },
                { "TESSceneEvent", registered<RE::TESSceneEvent>(*fragments) },
                { "TESScenePhaseEvent", registered<RE::TESScenePhaseEvent>(*fragments) },
                { "TESTopicInfoEvent", registered<RE::TESTopicInfoEvent>(*fragments) },
                { "HolotapePlayEvent", registered<RE::HolotapePlayEvent>(*inventory) },
                { "TESContainerChangedEvent", registered<RE::TESContainerChangedEvent>(*inventory) },
                { "TESEquipEvent", registered<RE::TESEquipEvent>(*inventory) },
            };
            for (const auto& [name, found] : sinks) {
                if (!found) {
                    wrong += std::string(" ") + name;
                }
            }
            if (!wrong.empty()) {
                return Step::fail("not registered at their sink:" + wrong);
            }
            {
                const RE::BSAutoLock lock{ inventory->inventoryFilterLock };
                ctx.note("inventory filters", std::to_string(inventory->inventoryFilters.size()));
            }
            return Step::pass("both singletons: RTTI, game VM, policy and VM, and 11 sinks registered where declared");
        }

        /**
         * The object types the VM has loaded and linked valid, read from its type map under its lock.
         */
        std::vector<RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo>> linkedTypes(std::string& a_error)
        {
            std::vector<RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo>> types;
            const auto vm = virtualMachine();
            if (!vm || className(vm.get()) != "BSScript::Internal::VirtualMachine") {
                a_error = "the VM is a " + className(vm.get());
                return types;
            }
            const auto& internal = static_cast<const RE::BSScript::Internal::VirtualMachine&>(*vm);
            const RE::BSAutoLock lock{ internal.typeInfoLock };
            for (const auto& [name, type] : internal.objectTypeMap) {
                if (type && type->Valid()) {
                    types.push_back(type);
                }
            }
            return types;
        }

        Step typeInfo(Context& ctx)
        {
            std::string error;
            const auto types = linkedTypes(error);
            if (types.empty()) {
                return Step::fail(error.empty() ? "no linked type" : error);
            }
            if (className(types.front().get()) != "BSScript::ObjectTypeInfo") {
                return Step::fail("a type map value is a " + className(types.front().get()));
            }
            std::string wrong;
            std::uint32_t variables = 0, consts = 0, flags = 0, states = 0, statics = 0, shadowed = 0;
            for (const auto& type : types) {
                if (wrong.size() > 300) {
                    break;
                }
                const char* typeName = type->GetName();
                // variables: index and name both ways, and the name map, against the type's own variable list
                const auto own = type->GetNumVariables();
                const auto parents = type->GetTotalNumVariables() - own;
                if (own > 0 && variables < 2000) {
                    RE::BSTScrapHashMap<RE::BSFixedString, std::uint32_t> all;
                    type->GetVariableHash(all, true);
                    // A script may declare a variable named like an ancestor's (variables are private to their script);
                    // the map keeps one entry per name, so such a name isn't checked by name.
                    std::vector<const char*> chain;
                    for (const auto* t = type.get(); t; t = t->GetParent()) {
                        for (std::uint32_t k = 0; k < t->GetNumVariables(); ++k) {
                            chain.push_back(t->GetVariableIter()[k].name.c_str());
                        }
                    }
                    const auto times = [&](const char* a_name) {
                        return std::count(chain.begin(), chain.end(), a_name);
                    };
                    std::size_t distinct = 0;
                    for (std::size_t k = 0; k < chain.size(); ++k) {
                        distinct += std::find(chain.begin(), chain.begin() + k, chain[k]) == chain.begin() + k ? 1 : 0;
                    }
                    if (all.size() != distinct) {
                        wrong += std::format(" {}: hash of {} for {} names", typeName, all.size(), distinct);
                    }
                    shadowed += static_cast<std::uint32_t>(chain.size() - distinct);
                    const auto* info = type->GetVariableIter();
                    for (std::uint32_t i = 0; i < own; ++i, ++variables) {
                        const auto index = parents + i;
                        RE::BSFixedString name;
                        const auto it = all.find(info[i].name);
                        const bool byName = times(info[i].name.c_str()) == 1;
                        if (!type->GetNameForVariable(name, index) || name != info[i].name ||
                            (byName && (type->GetVariableIndex(info[i].name) != index || it == all.end() || it->second != index))) {
                            wrong += std::format(" {}.{}", typeName, info[i].name.c_str());
                            break;
                        }
                        // the const flag is the low byte at VariableInfo+0x10
                        const bool isConst = (info[i].unk10 & 0xFF) != 0;
                        if (type->GetVariableIsConst(index, true) != isConst) {
                            wrong += std::format(" {}.{} const", typeName, info[i].name.c_str());
                        }
                        consts += isConst ? 1 : 0;
                    }
                    if (type->GetVariableIndex(RE::BSFixedString("RE-Bench no such variable")) != 0xFFFFFFFF) {
                        wrong += std::format(" {}: a missing variable has an index", typeName);
                    }
                }
                // user flags: the mask is 1 << the flag's position in the type's list
                const auto* userFlags = type->GetUserFlagIter();
                for (std::uint32_t i = 0; i < type->GetNumUserFlags() && flags < 2000; ++i, ++flags) {
                    if (type->GetUserFlagValue(userFlags[i].GetUserFlag(), true) != (1u << i)) {
                        wrong += std::format(" {} flag {}", typeName, userFlags[i].GetUserFlag().c_str());
                    }
                }
                // named states, and a function of each through GetStateFunction
                const auto* named = type->GetNamedStateIter();
                for (std::uint32_t i = 0; i < type->GetNumNamedStates() && states < 500; ++i, ++states) {
                    if (type->FindLinkedState(named[i].name.c_str()) != std::addressof(named[i])) {
                        wrong += std::format(" {} state {}", typeName, named[i].name.c_str());
                        continue;
                    }
                    if (named[i].GetNumFuncs() > 0) {
                        const auto& function = named[i].GetFuncIter()[0].func;
                        RE::BSTSmartPointer<RE::BSScript::IFunction> found;
                        if (!function || !type->GetStateFunction(named[i].name, function->GetName(), found, true) || found.get() != function.get()) {
                            wrong += std::format(" {} state {} function", typeName, named[i].name.c_str());
                        }
                    }
                }
                // global functions
                const auto* globals = type->GetGlobalFuncIter();
                for (std::uint32_t i = 0; i < type->GetNumGlobalFuncs() && statics < 2000; ++i, ++statics) {
                    RE::BSTSmartPointer<RE::BSScript::IFunction> found;
                    const auto& function = globals[i].func;
                    if (!function || !type->GetStaticFunction(function->GetName(), found, true) || found.get() != function.get()) {
                        wrong += std::format(" {} global {}", typeName, function ? function->GetName().c_str() : "null");
                    }
                }
            }
            ctx.note("types", std::to_string(types.size()));
            ctx.note("checked", std::format("{} variables ({} const), {} user flags, {} states, {} globals", variables, consts, flags, states, statics));
            ctx.note("variables named like an ancestor's", std::to_string(shadowed));
            if (!wrong.empty()) {
                return Step::fail("wrong:" + wrong.substr(0, 400));
            }
            if (variables == 0 || flags == 0 || states == 0 || statics == 0) {
                return Step::fail("a kind had nothing to check");
            }
            return Step::pass();
        }

        /**
         * A stand-in for a running stack: TryLockForRunning and UnlockForRunning only count references at its start.
         */
        struct FakeStack
        {
            alignas(16) std::uint32_t refCount = 0;
            std::uint32_t pad[31]{};

            RE::BSScript::Stack* get()
            {
                return reinterpret_cast<RE::BSScript::Stack*>(this);
            }
        };

        Step scriptObject(Context& ctx)
        {
            using namespace RE::BSScript;
            const auto vm = virtualMachine();
            RE::BSTSmartPointer<Object> object;
            if (!vm || !vm->CreateObject(RE::BSFixedString("ObjectReference"), object) || !object) {
                return Step::fail("the VM made no ObjectReference object");
            }
            std::string wrong;
            // CastToString: "[<type> <handle>]", the handle's text alone with a_handleOnly
            char full[256]{};
            char handleOnly[256]{};
            object->CastToString(full, sizeof(full), false);
            object->CastToString(handleOnly, sizeof(handleOnly), true);
            const std::string typeName = object->GetTypeInfo()->GetName();
            if (_strnicmp(full, ("[" + typeName).c_str(), typeName.size() + 1) != 0 || !std::strstr(full, handleOnly)) {
                wrong += std::format(" CastToString '{}' / '{}'", full, handleOnly);
            }
            ctx.note("as string", full);
            // GetInUse is "more than a_extraRefs + 1 references". A new object has a second one, held by its queued OnInit
            // call (CreateObject -> CallOnInit -> QueueFunctionCall): find the count, then add one of the probe's own.
            std::uint32_t k = 0; // the least n with GetInUse(n) false: k + 1 references
            while (k < 8 && object->GetInUse(k)) {
                ++k;
            }
            RE::BSTSmartPointer<Object> second = object;
            const bool shared = object->GetInUse(k);
            const bool sharedNext = object->GetInUse(k + 1);
            second.reset();
            const bool back = object->GetInUse(k);
            ctx.note("references after CreateObject", std::to_string(k + 1));
            if (k == 8 || !shared || sharedNext || back) {
                wrong += std::format(" GetInUse from {}: {} {} {}", k, shared, sharedNext, back);
            }
            // SetHandle: GetHandle reads it back; the empty handle restores it
            auto& policy = vm->GetObjectHandlePolicy();
            const auto player = RE::PlayerCharacter::GetSingleton();
            const auto handle = policy.GetHandleForObject(static_cast<std::uint32_t>(ENUM_TYPE_ID::kObjectReference), player);
            const auto before = object->GetHandle();
            object->SetHandle(handle);
            const auto set = object->GetHandle();
            object->SetHandle(before);
            if (set != handle || object->GetHandle() != before) {
                wrong += std::format(" SetHandle {:X} -> {:X}", handle, set);
            }
            // the run lock: a stack takes it, another can't, the first gives it back, then the other can
            FakeStack first, other;
            const bool takeFirst = object->TryLockForRunning(first.get());
            const bool takeOther = object->TryLockForRunning(other.get());
            const bool again = object->TryLockForRunning(first.get());
            const auto heldRefs = first.refCount;
            object->UnlockForRunning(other.get());
            const auto afterWrongUnlock = first.refCount;
            object->UnlockForRunning(first.get());
            const bool takeOtherNow = object->TryLockForRunning(other.get());
            object->UnlockForRunning(other.get());
            if (!takeFirst || takeOther || !again || heldRefs != 1 || afterWrongUnlock != 1 || first.refCount != 0 || !takeOtherNow || other.refCount != 0 ||
                object->lockStructure) {
                wrong +=
                    std::format(" lock {} {} {} refs {} {} {}, then {} {}", takeFirst, takeOther, again, heldRefs, afterWrongUnlock, first.refCount, takeOtherNow, other.refCount);
            }
            // ClearRefVariables: an object and an array let their value go (null, the type kept: Variable::Cleanup writes only the
            // value), an Int and a String keep theirs
            RE::BSTSmartPointer<Array> array;
            if (!vm->CreateArray(TypeInfo(TypeInfo::RawType::kInt), 2, array) || !array) {
                return Step::fail("the VM made no array");
            }
            Variable heldObject, heldArray, number, text;
            heldObject = object;
            heldArray = array;
            number = static_cast<std::int32_t>(7);
            text = RE::BSFixedString("R4 script");
            const bool heldBefore = object->GetInUse(k); // heldObject holds a reference
            for (auto* variable : { &heldObject, &heldArray, &number, &text }) {
                variable->ClearRefVariables();
            }
            if (!heldBefore || object->GetInUse(k) || !heldObject.is<Object>() || get<Object>(heldObject) || !heldArray.is<Array>() || get<Array>(heldArray) ||
                !number.is<std::int32_t>() || get<std::int32_t>(number) != 7 || !text.is<RE::BSFixedString>() || get<RE::BSFixedString>(text) != "R4 script") {
                wrong += " ClearRefVariables";
            }
            return wrong.empty() ? Step::pass() : Step::fail("wrong:" + wrong);
        }

        /**
         * The message the log probe posts.
         */
        struct ProbeMessage : RE::BSScript::ICachedErrorMessage
        {
            void GetErrorMsg(RE::BSFixedString& a_message) const override
            {
                a_message = "RE-Bench R4 script-log: a test message";
            }
        };

        /**
         * Records the LogEvent that carries the probe's message.
         */
        struct LogSink : RE::BSTEventSink<RE::BSScript::LogEvent>
        {
            const RE::BSScript::ICachedErrorMessage* expected = nullptr;
            int seen = 0;
            RE::BSScript::ErrorLogger::Severity severity{};
            RE::BSFixedString module;

            RE::BSEventNotifyControl ProcessEvent(const RE::BSScript::LogEvent& a_event, RE::BSTEventSource<RE::BSScript::LogEvent>*) override
            {
                if (std::addressof(a_event.errorMsg) == expected) {
                    ++seen;
                    severity = a_event.severity;
                    module = a_event.ownerModule;
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        Step errorLog()
        {
            const auto vm = virtualMachine();
            if (!vm) {
                return Step::fail("no VM");
            }
            auto& logger = vm->GetErrorLogger();
            ProbeMessage message;
            LogSink sink;
            sink.expected = std::addressof(message);
            logger.RegisterSink(std::addressof(sink));
            logger.PostCachedError(message, RE::BSScript::ErrorLogger::Severity::kInfo);
            logger.UnregisterSink(std::addressof(sink));
            if (sink.seen != 1 || sink.severity != RE::BSScript::ErrorLogger::Severity::kInfo || sink.module != logger.logName) {
                return Step::fail(std::format("{} events, severity {}, module '{}' (the logger's '{}')",
                    sink.seen,
                    std::to_underlying(sink.severity),
                    sink.module.c_str(),
                    logger.logName.c_str()));
            }
            return Step::pass(std::format("one LogEvent from logger '{}'", logger.logName.c_str()));
        }
    }

    // The two singletons by RTTI, their game VM, handle policy, fragment system and VM, and each sink base registered at
    // its event's source: proves the base order of both classes.
    REBENCH_PROBE("R4", "script-handlers", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .description = "GameScript::FragmentEventHandler and InventoryEventHandler: singletons by RTTI, their members point at the game VM's parts, each event sink base is "
                           "registered at its source",
        },
        [](Context& ctx) -> Step {
            return handlers(ctx);
        });

    // Every loaded type linked valid: variable index and name both ways and the name map, the const flag, user flag masks,
    // named states and a function of each, global functions, against the type's own lists.
    REBENCH_PROBE("R4", "script-typeinfo", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "ObjectTypeInfo's variable, user flag, state and function lookups agree with the type's own lists on every linked type",
        },
        [](Context& ctx) -> Step {
            return typeInfo(ctx);
        });

    // A script object the probe creates: CastToString, GetInUse, SetHandle, the run lock with two stand-in stacks, and
    // ClearRefVariables on variables holding it, an array, an Int and a String.
    REBENCH_PROBE("R4", "script-object", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "BSScript::Object CastToString / GetInUse / SetHandle / TryLockForRunning / UnlockForRunning on a new object; Variable::ClearRefVariables",
        },
        [](Context& ctx) -> Step {
            return scriptObject(ctx);
        });

    // ErrorLogger::PostCachedError on the VM's logger sends one LogEvent carrying the message, its severity and the
    // logger's name, to a sink the probe registers for the call.
    REBENCH_PROBE("R4", "script-log", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .description = "ErrorLogger::PostCachedError sends a LogEvent with the message, severity and the logger's name",
        },
        [](Context&) -> Step {
            return errorLog();
        });

    // GameScript::PlaceAtMe places a stimpak at the player: the reference it returns has the stimpak as its base and is
    // near the player; deleted again.
    REBENCH_PROBE("R4", "script-placeatme", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "GameScript::PlaceAtMe places a stimpak at the player: base and position of the reference it returns",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
            const auto vm = virtualMachine();
            auto* placed = RE::GameScript::PlaceAtMe(vm.get(), 0, player, stimpak, 1, false, false, false);
            if (!placed) {
                return Step::fail("PlaceAtMe returned null");
            }
            ctx.ownRef(placed->GetFormID());
            const auto* base = placed->GetObjectReference();
            const auto distance = placed->data.location.GetDistance(player->data.location);
            ctx.note("distance", std::format("{:.0f}", distance));
            ctx.destroyRef(placed->GetFormID(), [&] {
                f4cf::game::deleteReference(*placed);
            });
            if (base != stimpak || distance > 1000.0f) {
                return Step::fail(std::format("base {:08X}, {:.0f} units away", base ? base->GetFormID() : 0, distance));
            }
            return Step::pass();
        });

    // GameScript::ModifyInventoryItemMod on the player and a weapon he holds none of: true with exactly one (removing all
    // mods), false with two, false for a form that isn't a bound object.
    REBENCH_PROBE("R4", "script-invmod", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "GameScript::ModifyInventoryItemMod: true for the one weapon the player holds, false for two of it or a keyword",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto vm = virtualMachine();
            const auto count = [&](RE::TESForm* a_form) {
                return RE::GameScript::GetItemCount(player, a_form, false, vm.get(), 0);
            };
            RE::TESObjectWEAP* weapon = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                if (candidate && candidate->GetFormID() < 0x01000000 && count(candidate) == 0) {
                    weapon = candidate;
                    break;
                }
            }
            const auto& keywords = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>();
            if (!weapon || keywords.empty()) {
                return Step::fail("no weapon the player lacks, or no keyword");
            }
            ctx.note("weapon", std::format("{:08X}", weapon->GetFormID()));
            player->AddObjectToContainer(weapon, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            const auto one = count(weapon);
            const bool withOne = RE::GameScript::ModifyInventoryItemMod(vm.get(), 0, player, weapon, nullptr, false);
            player->AddObjectToContainer(weapon, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            const auto two = count(weapon);
            const bool withTwo = RE::GameScript::ModifyInventoryItemMod(vm.get(), 0, player, weapon, nullptr, false);
            const bool withKeyword = RE::GameScript::ModifyInventoryItemMod(vm.get(), 0, player, keywords[0], nullptr, false);
            if (one != 1 || two != 2) {
                return Step::fail(std::format("the player holds {} then {} of the weapon", one, two));
            }
            if (!withOne || withTwo || withKeyword) {
                return Step::fail(std::format("one {}, two {}, keyword {}", withOne, withTwo, withKeyword));
            }
            return Step::pass();
        });
}

// ---- area world
namespace re_bench::probe::r4_world
{
    namespace
    {
        constexpr std::uint32_t ATTACH_PARENTS = 'APPA';
        constexpr RE::TESFormID BOBBY_PIN = 0xA;
        constexpr std::string_view PROBE_NAME = "R4 world probe name";

        /**
         * Weapons: GetFormComponent('APPA') is null or the weapon's attachParents, whose own (engine) virtual says
         * 'APPA'; CalculateAttackDamage on the record's data is attackDamage plus the ammo's damage (secondaryDamage
         * for a gun without ammo).
         */
        std::optional<std::string> checkWeapons(Context& ctx, RE::TESDataHandler& a_data)
        {
            std::uint32_t weapons = 0;
            std::uint32_t components = 0;
            for (auto* weapon : a_data.GetFormArray<RE::TESObjectWEAP>()) {
                if (!weapon) {
                    continue;
                }
                ++weapons;
                auto* component = weapon->GetFormComponent(ATTACH_PARENTS);
                if (component) {
                    if (component != static_cast<RE::BaseFormComponent*>(&weapon->attachParents) || component->GetFormComponentType() != ATTACH_PARENTS) {
                        return std::format("weapon {:08X}: GetFormComponent('APPA') isn't its attach parent array", weapon->GetFormID());
                    }
                    ++components;
                }
                auto& data = weapon->weaponData;
                const auto* ammo = data.ammo;
                const bool gun = data.type.get() == RE::WEAPON_TYPE::kGun;
                const float expected = ammo ? static_cast<float>(data.attackDamage) + ammo->data.damage : gun ? data.secondaryDamage : static_cast<float>(data.attackDamage);
                if (!common::fEqual(RE::TESObjectWEAP::CalculateAttackDamage(data, data.ammo), expected, 0.001f)) {
                    return std::format("weapon {:08X}: CalculateAttackDamage isn't the data's damage", weapon->GetFormID());
                }
            }
            ctx.note("weapons", std::format("{}, {} with an 'APPA' component", weapons, components));
            if (components == 0) {
                return "GetFormComponent('APPA') gave no weapon's attach parent array";
            }
            return std::nullopt;
        }

        /**
         * Armors' GetWorldTESModel is worldModel[sex]; NPCs' GetConfidence is aiData's confidence; an activator's
         * QReceiverData fills the data only for a radio (ActiFlags::kIsRadio).
         */
        std::optional<std::string> checkComponents(Context& ctx, RE::TESDataHandler& a_data)
        {
            std::uint32_t armors = 0;
            for (auto* armor : a_data.GetFormArray<RE::TESObjectARMO>()) {
                if (!armor) {
                    continue;
                }
                auto& biped = static_cast<RE::TESBipedModelForm&>(*armor);
                // the female model falls back to the male one when its path is empty (OG 204095's QLength test)
                auto* female = biped.worldModel[1].model.empty() ? &biped.worldModel[0] : &biped.worldModel[1];
                if (biped.GetWorldTESModel(RE::SEX::kMale) != &biped.worldModel[0] || biped.GetWorldTESModel(RE::SEX::kFemale) != female) {
                    return std::format("armor {:08X}: GetWorldTESModel isn't worldModel[sex]", armor->GetFormID());
                }
                ++armors;
            }
            std::uint32_t npcs = 0;
            for (auto* npc : a_data.GetFormArray<RE::TESNPC>()) {
                const auto& ai = static_cast<const RE::TESAIForm&>(*npc);
                if (ai.GetConfidence() != ai.aiData.confidence) {
                    return std::format("npc {:08X}: GetConfidence isn't aiData's", npc->GetFormID());
                }
                if (++npcs == 2000) {
                    break;
                }
            }
            std::uint32_t radios = 0;
            std::uint32_t filled = 0;
            for (auto* activator : a_data.GetFormArray<RE::TESObjectACTI>()) {
                RE::TESObjectACTIDefs::RadioReceiverData data{};
                data.frequency = -1.0f;
                activator->QReceiverData(data);
                const bool radio = (activator->flags & 0x10) != 0;
                const bool got = !common::fEqual(data.frequency, -1.0f);
                if (got && !radio) {
                    return std::format("activator {:08X}: QReceiverData filled the data of a non-radio", activator->GetFormID());
                }
                radios += radio ? 1 : 0;
                filled += got ? 1 : 0;
            }
            ctx.note("components", std::format("{} armors, {} NPCs; {} radio activators, {} with receiver data", armors, npcs, radios, filled));
            return std::nullopt;
        }

        /**
         * A cell's group keys from its grid place (exterior: x >> 5 / x >> 3 in the high half, y in the low; interior:
         * the form ID's last digits), read through GetDataX/GetDataY.
         */
        bool keysMatch(RE::TESObjectCELL& a_cell)
        {
            std::uint32_t block = 0;
            std::uint32_t subBlock = 0;
            if (a_cell.IsInterior()) {
                const auto id = a_cell.GetFormID() & 0xFFFFFF;
                block = id % 10;
                subBlock = (id % 100) / 10;
            } else {
                const auto x = a_cell.GetDataX();
                const auto y = a_cell.GetDataY();
                block = (static_cast<std::uint32_t>(static_cast<std::uint16_t>(x >> 5)) << 16) | static_cast<std::uint16_t>(y >> 5);
                subBlock = (static_cast<std::uint32_t>(static_cast<std::uint16_t>(x >> 3)) << 16) | static_cast<std::uint16_t>(y >> 3);
            }
            return a_cell.GetGroupBlockKey() == block && a_cell.GetGroupSubBlockKey() == subBlock;
        }

        /**
         * The player's cell and the worlds: group keys, GetPersistentCell (false for the player's cell, true for each
         * world's persistent cell), GetNoSky against flags bit 5, GetWorldMapData against the parent walk, IsFixedRef
         * over the persistent references.
         */
        std::optional<std::string> checkCellsAndWorlds(Context& ctx, RE::TESDataHandler& a_data)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* cell = player.GetParentCell();
            if (!cell) {
                return "the player has no cell";
            }
            if (!keysMatch(*cell)) {
                return std::format("cell {:08X}: the group keys aren't its place's", cell->GetFormID());
            }
            if (cell->GetPersistentCell()) {
                return "the player's cell says it is a persistent cell";
            }
            ctx.note("player cell",
                std::format("{:08X} {}: block {:08X}, sub-block {:08X}, detach time {}, player on the lock list: {}",
                    cell->GetFormID(),
                    cell->IsInterior() ? "interior" : "exterior",
                    cell->GetGroupBlockKey(),
                    cell->GetGroupSubBlockKey(),
                    cell->GetDetachTime(),
                    cell->GetActorInLockList(player) ? "yes" : "no"));
            if (RE::TESWorldSpace::IsFixedRef(&player) || RE::TESWorldSpace::IsFixedRef(nullptr)) {
                return "IsFixedRef says the player or null is fixed";
            }
            std::uint32_t worlds = 0;
            std::uint32_t persistent = 0;
            std::uint32_t fixed = 0;
            std::uint32_t moving = 0;
            for (auto* world : a_data.GetFormArray<RE::TESWorldSpace>()) {
                if (!world) {
                    continue;
                }
                ++worlds;
                if (world->GetNoSky() != ((world->flags & 0x20) != 0)) {
                    return std::format("world {:08X}: GetNoSky isn't flags bit 5", world->GetFormID());
                }
                auto* owner = world;
                while (auto* parent = owner->GetParentWorld(RE::TESWorldSpace::PARENT_USE_FLAG::kMap)) {
                    owner = parent;
                }
                if (world->GetWorldMapData() != &owner->worldMapData) {
                    return std::format("world {:08X}: GetWorldMapData isn't the map owner's", world->GetFormID());
                }
                if (auto* store = world->persistentCell) {
                    if (!store->GetPersistentCell()) {
                        return std::format("world {:08X}: its persistent cell says it isn't one", world->GetFormID());
                    }
                    ++persistent;
                    for (const auto& ref : store->references) {
                        if (ref && fixed + moving < 5000) {
                            (RE::TESWorldSpace::IsFixedRef(ref.get()) ? fixed : moving) += 1;
                        }
                    }
                }
            }
            ctx.note("worlds", std::format("{} worlds, {} persistent cells; persistent references: {} fixed, {} not", worlds, persistent, fixed, moving));
            if (persistent == 0) {
                return "no world has a persistent cell";
            }
            return std::nullopt;
        }

        struct FlagSetter
        {
            const char* name;
            void (RE::TESForm::*set)(bool);
            std::uint32_t bit;
            bool (RE::TESForm::*get)() const; // the engine's own getter of that bit, when it has one
        };

        /**
         * Each flag setter on a vanilla misc item's base form, on and back: the engine's virtual getter for the bits
         * that have one (GetKnown, GetObstacle, GetDangerous), formFlags for the others.
         */
        std::optional<std::string> checkFlagSetters(Context& ctx)
        {
            auto* form = RE::TESForm::GetFormByID(BOBBY_PIN);
            if (!form) {
                return "no bobby pin";
            }
            const FlagSetter setters[] = {
                { "SetDisabled", &RE::TESForm::SetDisabled, 11, nullptr },
                { "SetHavokDeath", &RE::TESForm::SetHavokDeath, 16, nullptr },
                { "SetHasSpokenFlag", &RE::TESForm::SetHasSpokenFlag, 6, &RE::TESForm::GetKnown },
                { "SetKnownFlag", &RE::TESForm::SetKnownFlag, 6, &RE::TESForm::GetKnown },
                { "SetDestructible", &RE::TESForm::SetDestructible, 24, nullptr },
                { "SetIgnoreFriendlyHits", &RE::TESForm::SetIgnoreFriendlyHits, 20, nullptr },
                { "SetNeedToChangeProcess", &RE::TESForm::SetNeedToChangeProcess, 17, &RE::TESForm::GetDangerous },
                { "SetFireOff", &RE::TESForm::SetFireOff, 7, nullptr },
                { "SetObstacle", &RE::TESForm::SetObstacle, 25, &RE::TESForm::GetObstacle },
                { "SetFormRetainsID", &RE::TESForm::SetFormRetainsID, 22, nullptr },
            };
            std::uint32_t byGetter = 0;
            for (const auto& setter : setters) {
                const bool was = (form->GetFormFlags() & (1u << setter.bit)) != 0;
                for (const bool value : { !was, was }) {
                    (form->*setter.set)(value);
                    const bool now = setter.get ? (form->*setter.get)() : (form->GetFormFlags() & (1u << setter.bit)) != 0;
                    if (now != value) {
                        (form->*setter.set)(was);
                        return std::format("{}({}) didn't take", setter.name, value);
                    }
                }
                byGetter += setter.get ? 1 : 0;
            }
            ctx.note("flag setters", std::format("{} on {:08X}, {} read back by the engine's getter", std::size(setters), form->GetFormID(), byGetter));
            return std::nullopt;
        }

        /**
         * SetSparseFullName gives a static without a name one that TESFullName::GetFullName reads from the sparse map,
         * and an empty name takes it out again.
         */
        std::optional<std::string> checkSparseName(Context& ctx, RE::TESDataHandler& a_data)
        {
            RE::TESObjectSTAT* target = nullptr;
            for (auto* stat : a_data.GetFormArray<RE::TESObjectSTAT>()) {
                if (stat && RE::TESFullName::GetFullName(*stat, true).empty()) {
                    target = stat;
                    break;
                }
            }
            if (!target) {
                return "no static without a name";
            }
            RE::BGSLocalizedString name;
            name = PROBE_NAME;
            RE::TESFullName::SetSparseFullName(target, name);
            const auto given = std::string(RE::TESFullName::GetFullName(*target, true));
            RE::BGSLocalizedString empty;
            empty = std::string_view{};
            RE::TESFullName::SetSparseFullName(target, empty);
            const auto left = std::string(RE::TESFullName::GetFullName(*target, true));
            ctx.note("sparse name", std::format("{:08X}: '{}', then '{}'", target->GetFormID(), given, left));
            if (given != PROBE_NAME || !left.empty()) {
                return "the sparse full name didn't take or didn't go";
            }
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R4", "world-forms", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 20,
            .description = "TESForm::GetFormComponent, TESObjectWEAP::CalculateAttackDamage, TESBipedModelForm::GetWorldTESModel, TESAIForm::GetConfidence, "
                           "TESObjectACTI::QReceiverData on the vanilla records",
        },
        [](Context& ctx) -> Step {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (const auto error = checkWeapons(ctx, *data)) {
                return Step::fail(*error);
            }
            if (const auto error = checkComponents(ctx, *data)) {
                return Step::fail(*error);
            }
            return Step::pass("the weapons' components and damage, the armors' world models and the NPCs' confidence read right");
        });

    REBENCH_PROBE("R4", "world-cells", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 20,
            .description = "TESObjectCELL::GetGroupBlockKey/GetGroupSubBlockKey/GetPersistentCell/GetDetachTime/GetActorInLockList, "
                           "TESWorldSpace::GetNoSky/GetWorldMapData/IsFixedRef on the player's cell and every world",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkCellsAndWorlds(ctx, *RE::TESDataHandler::GetSingleton())) {
                return Step::fail(*error);
            }
            return Step::pass("the cell's group keys, the persistent cells and the worlds' sky and map data read right");
        });

    REBENCH_PROBE("R4", "world-form-flags", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 20,
            .description = "TESForm's ten flag setters on and back on a base form; TESFullName::SetSparseFullName on a static and back",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkFlagSetters(ctx)) {
                return Step::fail(*error);
            }
            if (const auto error = checkSparseName(ctx, *RE::TESDataHandler::GetSingleton())) {
                return Step::fail(*error);
            }
            return Step::pass("every flag setter set and cleared its bit; the sparse name came and went");
        });
}

// ---- area refs
namespace re_bench::probe::r4_refs
{
    namespace
    {
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID BOBBY_PIN = 0xA;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr std::uint32_t NO_STACK = static_cast<std::uint32_t>(-1);

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, RE::TESBoundObject* a_object, const float a_side)
        {
            if (!a_object) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * 150.0f + std::cos(heading) * a_side;
            position.y += std::cos(heading) * 150.0f - std::sin(heading) * a_side;
            const auto handle = game::placeInWorld(*a_object, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void remove(Context& ctx, const RE::NiPointer<RE::TESObjectREFR>& reference)
        {
            if (reference) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
        }

        /**
         * The objects of a reference's inventory, walked with GetInventoryItemAt (S28, tested) until it gives null.
         */
        std::size_t inventorySize(const RE::TESObjectREFR& a_ref)
        {
            std::size_t count = 0;
            while (count < 10000 && a_ref.GetInventoryItemAt(static_cast<std::uint32_t>(count))) {
                ++count;
            }
            return count;
        }

        /**
         * The first container base whose own entries hold a leveled item list: InitInventoryIfRequired's "required".
         */
        RE::TESObjectCONT* leveledContainer()
        {
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectCONT>()) {
                if (!base) {
                    continue;
                }
                for (std::uint32_t i = 0; i < base->numContainerObjects; ++i) {
                    const auto* entry = base->containerObjects[i];
                    if (entry && entry->obj && entry->obj->GetFormType() == RE::ENUM_FORM_ID::kLVLI) {
                        return base;
                    }
                }
            }
            return nullptr;
        }

        /**
         * Counts the TESInitScriptEvents sent for one reference, for as long as it lives. Events may come on any thread.
         */
        class InitScriptListener final : public RE::BSTEventSink<RE::TESInitScriptEvent>
        {
        public:
            explicit InitScriptListener(const RE::TESObjectREFR* a_ref)
                : _ref(a_ref)
            {
                RE::TESInitScriptEvent::GetEventSource()->RegisterSink(this);
            }

            InitScriptListener(const InitScriptListener&) = delete;
            InitScriptListener& operator=(const InitScriptListener&) = delete;

            ~InitScriptListener() override
            {
                RE::TESInitScriptEvent::GetEventSource()->UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESInitScriptEvent& a_event, RE::BSTEventSource<RE::TESInitScriptEvent>*) override
            {
                if (a_event.hObjectInitialized == _ref) {
                    ++seen;
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            std::atomic<std::uint32_t> seen{ 0 };

        private:
            const RE::TESObjectREFR* _ref;
        };

        struct Placed
        {
            RE::NiPointer<RE::TESObjectREFR> first; // toolbox
            RE::NiPointer<RE::TESObjectREFR> second; // toolbox
            RE::NiPointer<RE::TESObjectREFR> pin; // a bobby pin in the world
            RE::NiPointer<RE::TESObjectREFR> leveled; // a container with leveled entries
            std::shared_ptr<InitScriptListener> listener;
            std::uint32_t waited = 0;
            bool checked = false;
        };

        /**
         * The getters on a placed toolbox, against what its base and extra data say.
         */
        std::optional<std::string> checkGetters(Context& ctx, RE::TESObjectREFR& a_box)
        {
            auto* base = a_box.data.objectReference;
            const auto& bound = static_cast<const RE::TESBoundObject*>(base)->boundData;
            const float height = static_cast<float>(bound.boundMax.z) - static_cast<float>(bound.boundMin.z);
            ctx.note("model bound height", std::format("{} (bound data {})", a_box.GetModelBoundHeight(), height));
            if (!common::fEqual(a_box.GetModelBoundHeight(), height, 0.01f)) {
                return "GetModelBoundHeight isn't the base's bound max z less min z";
            }
            auto& player = *RE::PlayerCharacter::GetSingleton();
            ctx.note("calc level", std::format("toolbox {}, player {} (Actor::GetLevel {})", a_box.GetCalcLevel(), player.GetCalcLevel(), player.GetLevel()));
            ctx.note("must persist", std::format("toolbox {}, player {}", a_box.MustRefPersist(), player.MustRefPersist()));
            ctx.note("open by default", std::format("{}", a_box.GetOriginalOpenByDefaultState()));
            const auto* extent = a_box.GetMultiBoundHalfExtent();
            if (!extent) {
                return "GetMultiBoundHalfExtent gave null";
            }
            ctx.note("multibound half extent", std::format("{} {} {}", extent->x, extent->y, extent->z));
            RE::TESObjectACTIDefs::RadioReceiverData radio{};
            const bool hasRadio = a_box.extraList && a_box.extraList->HasType(RE::EXTRA_DATA_TYPE::kRadioReceiver);
            if (a_box.GetCurrentReceiverData(radio) || hasRadio) {
                return "a toolbox receives a radio";
            }
            return std::nullopt;
        }

        /**
         * A bobby pin picked up into the first toolbox: EnsureStartingPosition on it, AddReferenceItem, MarkAsPickedUp,
         * FreeLoadedData; then the stack lookups, SetItemOwnership and CopyInventoryList into the second toolbox.
         */
        std::optional<std::string> checkPickUp(Context& ctx, Placed& a_placed)
        {
            auto& first = *a_placed.first;
            auto& second = *a_placed.second;
            auto& pin = *a_placed.pin;
            auto* pinBase = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
            auto* pistol = RE::TESForm::GetFormByID<RE::TESBoundObject>(PISTOL);

            const auto hasStart = [&] {
                return pin.extraList && pin.extraList->HasType(RE::EXTRA_DATA_TYPE::kStartingPosition);
            };
            const bool startBefore = hasStart();
            pin.EnsureStartingPosition();
            ctx.note("pin's starting position", std::format("before {}, after {}, can be moved {}", startBefore, hasStart(), pin.CanBeMoved()));
            if (pin.CanBeMoved() && !hasStart()) {
                return "EnsureStartingPosition left a movable pin without ExtraStartingPosition";
            }

            if (!first.MakeInventoryChanges()) {
                return "MakeInventoryChanges made no inventory list";
            }
            const auto before = first.GetInventoryObjectCount(pinBase);
            first.AddReferenceItem(&pin, 2);
            const auto after = first.GetInventoryObjectCount(pinBase);
            ctx.note("AddReferenceItem", std::format("pins {} -> {}", before, after));
            if (after != before + 2) {
                return "AddReferenceItem didn't add two pins";
            }
            pin.MarkAsPickedUp();
            ctx.note("MarkAsPickedUp", std::format("deleted {}, 3D {}", pin.IsDeleted(), className(pin.Get3D())));
            if (!pin.IsDeleted() || pin.Get3D()) {
                return "MarkAsPickedUp left the pin undeleted or with 3D";
            }
            pin.FreeLoadedData();
            if (pin.loadedData) {
                return "FreeLoadedData left loadedData";
            }

            const RE::BGSObjectInstance pinInstance(pinBase, nullptr);
            const RE::BGSObjectInstance pistolInstance(pistol, nullptr);
            const auto stack = first.GetInventoryItemStack(pinInstance);
            ctx.note("stacks", std::format("pin {}, pistol {}", stack, first.GetInventoryItemStack(pistolInstance)));
            if (stack != 0 || first.GetInventoryItemStack(pistolInstance) != NO_STACK) {
                return "GetInventoryItemStack: the pin's isn't 0 or the pistol has one";
            }
            if (!first.HasInventoryItem(pinInstance) || first.HasInventoryItem(pistolInstance) || second.HasInventoryItem(pinInstance)) {
                return "HasInventoryItem is wrong for the pin, the pistol or the empty toolbox";
            }
            if (first.GetInventoryItemInstanceData(pinBase, 0) || first.GetInventoryItemInstanceData(pistol, 0)) {
                return "GetInventoryItemInstanceData gave instance data for a pin or a missing pistol";
            }

            auto* owner = RE::PlayerCharacter::GetSingleton()->data.objectReference;
            // The engine splits one item off a stack of several (WriteStackData) and owns only that one
            first.SetItemOwnership(pinBase, 0, owner);
            const auto* item = first.GetInventoryItem(pinBase);
            std::uint32_t owned = 0, total = 0;
            for (auto* s = item ? item->stackData.get() : nullptr; s; s = s->nextStack.get()) {
                const auto* extra = s->extra.get();
                const auto* ownership = extra ? extra->GetByType<RE::ExtraOwnership>() : nullptr;
                total += s->GetCount();
                if (ownership && ownership->owner == owner) {
                    owned += s->GetCount();
                }
            }
            ctx.note("SetItemOwnership", std::format("owned {} of {}", owned, total));
            if (owned != 1 || total != after) {
                return "SetItemOwnership didn't split one pin off stack 0 with the player's base as its owner";
            }

            first.CopyInventoryList(&second, true, true);
            const auto copied = second.GetInventoryObjectCount(pinBase);
            first.CopyInventoryList(&second, true, true);
            ctx.note("CopyInventoryList", std::format("second's pins {} then {}", copied, second.GetInventoryObjectCount(pinBase)));
            if (copied != after || second.GetInventoryObjectCount(pinBase) != after) {
                return "CopyInventoryList didn't copy the pins, or didn't clear the target first";
            }
            return std::nullopt;
        }

        /**
         * InitInventoryIfRequired is true for a base with leveled entries and false for the empty toolbox; InitLeveledItems
         * adds (or rolls nothing).
         */
        std::optional<std::string> checkLeveled(Context& ctx, Placed& a_placed)
        {
            auto& leveled = *a_placed.leveled;
            auto& second = *a_placed.second;
            const auto start = inventorySize(leveled);
            const bool required = leveled.InitInventoryIfRequired(false);
            const auto middle = inventorySize(leveled);
            leveled.InitLeveledItems();
            const auto end = inventorySize(leveled);
            const bool toolbox = second.InitInventoryIfRequired(false);
            ctx.note("leveled container",
                std::format("{:08X}: items {} -> {} -> {}, required {}; toolbox required {}", leveled.data.objectReference->GetFormID(), start, middle, end, required, toolbox));
            if (!required || toolbox || !leveled.inventoryList || end < middle) {
                return "InitInventoryIfRequired or InitLeveledItems is wrong";
            }
            return std::nullopt;
        }

        /**
         * DisableInputForPlayer gives the toolbox an ExtraInputEnableLayer and ReenableInputForPlayer takes it away; the
         * calls without anything to do on a toolbox run and return.
         */
        std::optional<std::string> checkInputAndNoOps(Context& ctx, RE::TESObjectREFR& a_box)
        {
            const auto hasLayer = [&] {
                return a_box.extraList && a_box.extraList->HasType(RE::EXTRA_DATA_TYPE::kInputEnableLayer);
            };
            a_box.DisableInputForPlayer("REBench", RE::UEFlag::kVATS);
            const bool disabled = hasLayer();
            a_box.ReenableInputForPlayer();
            ctx.note("input layer", std::format("after disable {}, after reenable {}", disabled, hasLayer()));
            if (!disabled || hasLayer()) {
                return "the toolbox's ExtraInputEnableLayer doesn't follow Disable/ReenableInputForPlayer";
            }
            // nothing to do on a toolbox: no ragdoll, no scene, no location ref type, no attach-node flag, not an actor
            a_box.RestoreRagDollData(nullptr);
            a_box.SetCurrentSceneActionComplete(0);
            RE::TESObjectREFR::CleanUpNewSpecialRef(a_box);
            a_box.StoreRefAttachNodeInitialPosition();
            a_box.AttachEmbeddedWeapon(RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL), a_box.Get3D());
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R4", "refs-inventory", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "TESObjectREFR on placed toolboxes, a bobby pin and a leveled container: AddReferenceItem, MarkAsPickedUp, "
                           "the stack lookups, SetItemOwnership, CopyInventoryList, InitInventoryIfRequired, the input layer, InitScripts' event, getters",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                placed.listener.reset();
                remove(ctx, placed.first);
                remove(ctx, placed.second);
                remove(ctx, placed.pin);
                remove(ctx, placed.leveled);
                placed = {};
                return a_answer;
            };
            if (ctx.step() == 0) {
                auto* toolbox = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
                auto* leveledBase = leveledContainer();
                if (!leveledBase) {
                    return Step::fail("no container base with a leveled entry");
                }
                placed.first = place(ctx, toolbox, -60.0f);
                placed.second = place(ctx, toolbox, 60.0f);
                placed.pin = place(ctx, RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN), 0.0f);
                placed.leveled = place(ctx, leveledBase, 150.0f);
                const bool all = placed.first && placed.second && placed.pin && placed.leveled;
                return all ? Step::next() : finish(Step::fail("the references weren't placed"));
            }
            if (!placed.checked) {
                if (!placed.first->Get3D() || !placed.second->Get3D() || !placed.pin->Get3D() || !placed.leveled->Get3D()) {
                    return ++placed.waited > 200 ? finish(Step::fail("no 3D after 200 frames")) : Step::next();
                }
                placed.checked = true;
                placed.waited = 0;
                auto error = checkGetters(ctx, *placed.first);
                error = error ? error : checkPickUp(ctx, placed);
                error = error ? error : checkLeveled(ctx, placed);
                error = error ? error : checkInputAndNoOps(ctx, *placed.first);
                if (error) {
                    return finish(Step::fail(*error));
                }
                placed.listener = std::make_shared<InitScriptListener>(placed.first.get());
                placed.first->InitScripts();
                return Step::next();
            }
            // InitScripts' event, at once or a few frames later
            if (placed.listener->seen == 0) {
                return ++placed.waited > 60 ? finish(Step::fail("no TESInitScriptEvent for the toolbox in 60 frames")) : Step::next();
            }
            ctx.note("init script events", std::format("{} after {} frames", placed.listener->seen.load(), placed.waited));
            return finish(Step::pass("pick-up, stacks, ownership, copy, leveled init, input layer and init-script event as expected"));
        });

    namespace
    {
        /**
         * The first missile base form without an explosion, else any missile; null when the game has none.
         */
        RE::BGSProjectile* missileBase()
        {
            RE::BGSProjectile* found = nullptr;
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSProjectile>()) {
                if (base && (base->data.flags & 0x7F0000) == 0x010000) {
                    if (!base->data.explosionType) {
                        return base;
                    }
                    found = found ? found : base;
                }
            }
            return found;
        }

        /**
         * A missile above the player, flying up, inside the loaded area: Move kills a missile whose target is outside
         * LoadedAreaBound's box (OG 627398) instead of moving it.
         */
        RE::ProjectileHandle launchMissile(RE::BGSProjectile* a_base)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            RE::ProjectileLaunchData data;
            data.origin = { player->data.location.x + 200.0f, player->data.location.y, player->data.location.z + 250.0f };
            data.projectileBase = a_base;
            data.shooter = player;
            data.fromWeapon.object = pistol;
            data.fromAmmo = pistol->weaponData.ammo;
            data.equipIndex.index = 0;
            data.xAngle = -std::numbers::pi_v<float> / 2.0f;
            data.parentCell = player->GetParentCell();
            data.useOrigin = true;
            return RE::Projectile::Launch(data);
        }

        bool samePoint(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right)
        {
            return common::fEqual(a_left.x, a_right.x, 0.01f) && common::fEqual(a_left.y, a_right.y, 0.01f) && common::fEqual(a_left.z, a_right.z, 0.01f);
        }

        /**
         * The update steps on a live missile with 3D: SetProjectileOrientation, Move, Sync3DWithReference, CheckExplosion
         * and ProcessStick (no impact: it returns).
         */
        std::optional<std::string> checkMissile(Context& ctx, RE::MissileProjectile& a_missile)
        {
            ctx.note("missile", std::format("{:08X}, class {}", a_missile.data.objectReference->GetFormID(), className(&a_missile)));
            const float pitchBefore = a_missile.data.angle.x;
            a_missile.SetProjectileOrientation(RE::NiMatrix3::IDENTITY);
            ctx.note("orientation", std::format("x {} -> {}, z {}", pitchBefore, a_missile.data.angle.x, a_missile.data.angle.z));
            if (!common::fEqual(a_missile.data.angle.x, 0.0f, 0.001f) || !common::fEqual(a_missile.data.angle.z, 0.0f, 0.001f)) {
                return "SetProjectileOrientation(identity) didn't zero data.angle's x and z";
            }

            constexpr std::uint64_t KILLED = 1ull << 25; // Projectile::Kill's flag
            if (a_missile.flags & KILLED) {
                return "the missile was already killed (outside the loaded area?)";
            }
            const auto from = a_missile.data.location;
            const RE::NiPoint3 to{ from.x, from.y, from.z + 20.0f };
            a_missile.Move(from, to);
            ctx.note("Move", std::format("z {} -> {} (to {}), killed {}", from.z, a_missile.data.location.z, to.z, (a_missile.flags & KILLED) != 0));
            if (!samePoint(a_missile.data.location, to)) {
                return "Move didn't put the missile at a_to";
            }

            auto* object = a_missile.Get3D();
            if (!object) {
                return "the missile lost its 3D";
            }
            object->local.translate = from;
            a_missile.Sync3DWithReference(true, false, nullptr);
            if (!samePoint(object->local.translate, a_missile.data.location)) {
                return "Sync3DWithReference didn't put the reference's position in the 3D's local translate";
            }

            const auto* explosion = a_missile.CheckExplosion(0.0f);
            ctx.note("CheckExplosion", className(explosion));
            ctx.note("impacts before ProcessStick", std::to_string(a_missile.impacts.size()));
            if (a_missile.impacts.empty()) {
                a_missile.ProcessStick();
            }
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R4", "refs-projectile", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "Projectile::SetProjectileOrientation/Move/Sync3DWithReference/CheckExplosion and MissileProjectile::ProcessStick "
                           "on a missile launched high above the player, then killed",
        },
        [](Context& ctx) -> Step {
            struct Shot
            {
                RE::ProjectileHandle handle;
                int launches = 0;
                float launchZ = 0.0f;
                bool seen = false;
            };
            auto& shot = ctx.state<Shot>();
            if (ctx.step() == 0) {
                auto* base = missileBase();
                if (!base || !RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL)) {
                    return Step::fail("no missile base form or no 10mm pistol");
                }
                shot.handle = launchMissile(base);
                ++shot.launches;
                return Step::next();
            }
            auto projectile = shot.handle.get();
            if (!projectile) {
                if (shot.launches >= 10) {
                    return Step::fail("the missile never lived long enough");
                }
                shot.handle = launchMissile(missileBase());
                ++shot.launches;
                return Step::next();
            }
            if (!projectile->Get3D()) {
                return ctx.step() < 300 ? Step::next() : Step::fail("the missile has no 3D after 300 frames");
            }
            // Move reads the body back: wait until the engine has moved the missile once, so its body is in the world
            if (!shot.seen) {
                shot.seen = true;
                shot.launchZ = projectile->data.location.z;
                return Step::next();
            }
            if (common::fEqual(projectile->data.location.z, shot.launchZ, 0.01f)) {
                return ctx.step() < 300 ? Step::next() : Step::fail("the missile never moved from its launch point");
            }
            if (className(projectile.get()) != "MissileProjectile") {
                return Step::fail(std::format("the projectile is a {}", className(projectile.get())));
            }
            const auto error = checkMissile(ctx, static_cast<RE::MissileProjectile&>(*projectile));
            projectile->Kill();
            return error ? Step::fail(*error) : Step::pass("orientation, move, 3D sync, explosion check and stick step as expected");
        });
}

// ---- area scene
namespace re_bench::probe::r4_scene
{
    namespace
    {
        constexpr float EPSILON = 1e-4F;
        constexpr std::size_t MAX_OBJECTS = 50000;

        bool close(float a_lhs, float a_rhs, float a_epsilon = EPSILON)
        {
            return std::abs(a_lhs - a_rhs) <= a_epsilon;
        }

        bool close(const RE::NiPoint3& a_lhs, const RE::NiPoint3& a_rhs)
        {
            return close(a_lhs.x, a_rhs.x) && close(a_lhs.y, a_rhs.y) && close(a_lhs.z, a_rhs.z);
        }

        bool close(const RE::NiMatrix3& a_lhs, const RE::NiMatrix3& a_rhs)
        {
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t column = 0; column < 3; ++column) {
                    if (!close(a_lhs.entry[row][column], a_rhs.entry[row][column])) {
                        return false;
                    }
                }
            }
            return true;
        }

        bool close(const RE::NiQuaternion& a_lhs, const RE::NiQuaternion& a_rhs)
        {
            return close(a_lhs.w, a_rhs.w) && close(a_lhs.x, a_rhs.x) && close(a_lhs.y, a_rhs.y) && close(a_lhs.z, a_rhs.z);
        }

        std::string className(const void* a_object)
        {
            const auto rtti = a_object ? re::rttiName(a_object) : std::nullopt;
            return rtti ? rtti->name : "no object";
        }

        /**
         * Calls a_visit on a_root and everything under it, breadth first, at most MAX_OBJECTS objects.
         */
        template <class Visit>
        void walk(RE::NiAVObject* a_root, Visit a_visit)
        {
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; i < queue.size() && i < MAX_OBJECTS; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                a_visit(*object);
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        if (child) {
                            queue.push_back(child.get());
                        }
                    }
                }
            }
        }

        std::uint32_t childCount(RE::NiNode& a_node)
        {
            const auto& children = a_node.GetRuntimeData().children;
            return static_cast<std::uint32_t>(std::count_if(children.begin(), children.end(), [](const auto& a_child) {
                return a_child.get() != nullptr;
            }));
        }

        bool isAncestor(const RE::NiAVObject* a_ancestor, const RE::NiAVObject* a_object)
        {
            for (auto* object = a_object; object; object = object->parent) {
                if (object == a_ancestor) {
                    return true;
                }
            }
            return false;
        }

        // ---------------------------------------------------------------------------------------------- math

        /**
         * NiMatrix3's Inverse, TransposeTimes, TransformVertices and Determinant against FO4-CommonLib's own matrix
         * product and transpose.
         */
        std::optional<std::string> checkMatrix(Context& ctx)
        {
            RE::NiMatrix3 rotate;
            rotate.FromEulerAnglesXYZ(0.3F, -0.7F, 1.1F);
            RE::NiMatrix3 scaled = rotate * 2.0F;
            RE::NiMatrix3 inverse;
            if (!scaled.Inverse(inverse) || !close(scaled * inverse, RE::NiMatrix3::IDENTITY)) {
                return "NiMatrix3::Inverse of a scaled rotation isn't its inverse";
            }
            if (!close(rotate.Determinant(), 1.0F) || !close(scaled.Determinant(), 8.0F)) {
                return std::format("Determinant: {} for a rotation, {} for it scaled by 2", rotate.Determinant(), scaled.Determinant());
            }
            RE::NiMatrix3 singular = rotate;
            singular.entry[2] = singular.entry[0];
            RE::NiMatrix3 unused;
            if (singular.Inverse(unused) || !close(singular.Determinant(), 0.0F)) {
                return "NiMatrix3::Inverse inverted a matrix with two equal rows";
            }
            RE::NiMatrix3 other;
            other.FromEulerAnglesXYZ(-1.2F, 0.4F, 0.9F);
            if (!close(rotate.TransposeTimes(other), other * rotate.Transpose())) {
                return "NiMatrix3::TransposeTimes(a) isn't a * Transpose()";
            }
            RE::NiTransform transform;
            transform.rotate = rotate;
            transform.translate = { 10.0F, -20.0F, 30.0F };
            const std::vector<RE::NiPoint3> points{ { 1.0F, 2.0F, 3.0F }, { -4.0F, 5.0F, -6.0F }, { 0.5F, 0.0F, 7.0F }, { 9.0F, -8.0F, 1.0F }, { 3.0F, 3.0F, 3.0F } };
            std::vector<RE::NiPoint3> out(points.size());
            RE::NiMatrix3::TransformVertices(rotate, transform.translate, static_cast<std::uint32_t>(points.size()), points.data(), out.data());
            for (std::size_t i = 0; i < points.size(); ++i) {
                if (!close(out[i], transform * points[i])) {
                    return std::format("TransformVertices: point {} isn't NiTransform's (scale 1)", i);
                }
            }
            ctx.note("matrix", "Inverse, Determinant, TransposeTimes, TransformVertices agree with FO4-CommonLib's math");
            return std::nullopt;
        }

        /**
         * NiQuaternion's FromRotation, UnitInverse, Slerp, Log and Exp against values worked out here.
         */
        std::optional<std::string> checkQuaternion(Context& ctx)
        {
            RE::NiQuaternion identity{};
            identity.FromRotation(RE::NiMatrix3::IDENTITY);
            if (!close(identity, { 1.0F, 0.0F, 0.0F, 0.0F })) {
                return std::format("FromRotation(identity) is ({}, {}, {}, {})", identity.w, identity.x, identity.y, identity.z);
            }
            constexpr float angle = 1.0F;
            RE::NiMatrix3 aboutZ;
            aboutZ.FromEulerAnglesXYZ(0.0F, 0.0F, angle);
            RE::NiQuaternion quat{};
            quat.FromRotation(aboutZ);
            if (!close(quat.w, std::cos(angle / 2)) || !close(std::abs(quat.z), std::sin(angle / 2)) || !close(quat.x, 0.0F) || !close(quat.y, 0.0F)) {
                return std::format("FromRotation of 1 rad about z is ({}, {}, {}, {})", quat.w, quat.x, quat.y, quat.z);
            }
            if (!close(RE::NiQuaternion::UnitInverse(quat), { quat.w, -quat.x, -quat.y, -quat.z })) {
                return "UnitInverse isn't the conjugate";
            }
            const auto start = RE::NiQuaternion::Slerp(0.0F, identity, quat);
            const auto end = RE::NiQuaternion::Slerp(1.0F, identity, quat);
            if (!close(start.w, identity.w, 1e-3F) || !close(start.z, identity.z, 1e-3F) || !close(end.w, quat.w, 1e-3F) || !close(end.z, quat.z, 1e-3F)) {
                return "Slerp's ends aren't its arguments";
            }
            // the game's Slerp approximates the weights: 1e-3 here
            const auto half = RE::NiQuaternion::Slerp(0.5F, identity, quat);
            if (!close(half.w, std::cos(angle / 4), 1e-3F) || !close(std::abs(half.z), std::sin(angle / 4), 1e-3F)) {
                return std::format("Slerp(0.5) is ({}, {}, {}, {}), not half the angle", half.w, half.x, half.y, half.z);
            }
            const auto log = RE::NiQuaternion::Log(quat);
            if (!close(log.w, 0.0F) || !close(std::abs(log.z), angle / 2) || !close(RE::NiQuaternion::Exp(log), quat)) {
                return std::format("Log is ({}, {}, {}, {}); Exp(Log(q)) isn't q", log.w, log.x, log.y, log.z);
            }
            ctx.note("quaternion", "FromRotation, UnitInverse, Slerp, Log, Exp");
            return std::nullopt;
        }

        /**
         * NiPoint3's IsOk and GetUnclampedZAngleFromVector, NiBound::Merge and NiTransform::IsIdentity.
         */
        std::optional<std::string> checkPointBoundTransform(Context& ctx)
        {
            const RE::NiPoint3 finite{ 1.0F, -2.0F, 3.0F };
            const RE::NiPoint3 nan{ 1.0F, std::numeric_limits<float>::quiet_NaN(), 3.0F };
            const RE::NiPoint3 infinite{ 1.0F, 2.0F, std::numeric_limits<float>::infinity() };
            if (!finite.IsOk() || nan.IsOk() || infinite.IsOk()) {
                return "NiPoint3::IsOk doesn't tell finite points from NaN and infinite ones";
            }
            for (const RE::NiPoint3 vector :
                { RE::NiPoint3{ 1.0F, 1.0F, 0.0F }, RE::NiPoint3{ -1.0F, 1.0F, 0.0F }, RE::NiPoint3{ 1.0F, -1.0F, 0.0F }, RE::NiPoint3{ -2.0F, -1.0F, 0.0F } }) {
                const float unclamped = vector.GetUnclampedZAngleFromVector();
                const float expected = std::atan(vector.x / vector.y) + (vector.y < 0.0F ? std::numbers::pi_v<float> : 0.0F);
                const float clamped = vector.GetZAngleFromVector();
                const auto wrap = [](float a_angle) {
                    constexpr float turn = 2 * std::numbers::pi_v<float>;
                    return std::fmod(std::fmod(a_angle, turn) + turn, turn);
                };
                if (!close(unclamped, expected) || !close(wrap(unclamped), wrap(clamped))) {
                    return std::format("GetUnclampedZAngleFromVector({}, {}) is {}, GetZAngleFromVector {}", vector.x, vector.y, unclamped, clamped);
                }
            }
            RE::NiBound bound;
            bound.center = { 0.0F, 0.0F, 0.0F };
            bound.fRadius = 1.0F;
            RE::NiBound other;
            other.center = { 10.0F, 0.0F, 0.0F };
            other.fRadius = 1.0F;
            bound.Merge(&other);
            if (!close(bound.center, { 5.0F, 0.0F, 0.0F }) || !close(bound.fRadius, 6.0F)) {
                return std::format("Merge of two unit spheres 10 apart: center ({}, {}, {}), radius {}", bound.center.x, bound.center.y, bound.center.z, bound.fRadius);
            }
            RE::NiTransform transform;
            transform.MakeIdentity();
            const bool identity = transform.IsIdentity();
            transform.translate.y = 0.5F;
            const bool moved = transform.IsIdentity();
            transform.translate.y = 0.0F;
            transform.scale = 2.0F;
            if (!identity || moved || transform.IsIdentity()) {
                return std::format("NiTransform::IsIdentity: identity {}, translated {}, scaled {}", identity, moved, transform.IsIdentity());
            }
            ctx.note("point, bound, transform", "IsOk, GetUnclampedZAngleFromVector, Merge, IsIdentity");
            return std::nullopt;
        }

        // ---------------------------------------------------------------------------------------------- made objects

        /**
         * A stream over a string, made here: what PutS writes and GetLine reads is seen in the string itself.
         */
        class StringStream : public RE::NiBinaryStream
        {
        public:
            explicit operator bool() const override
            {
                return true;
            }

            void Seek(std::ptrdiff_t a_numBytes) override
            {
                readPos = static_cast<std::size_t>(static_cast<std::ptrdiff_t>(readPos) + a_numBytes);
            }

            std::size_t DoRead(void* a_buffer, std::size_t a_bytes) override
            {
                const auto count = std::min(a_bytes, data.size() - std::min(readPos, data.size()));
                std::memcpy(a_buffer, data.data() + readPos, count);
                readPos += count;
                return count;
            }

            std::size_t DoWrite(const void* a_buffer, std::size_t a_bytes) override
            {
                data.append(static_cast<const char*>(a_buffer), a_bytes);
                return a_bytes;
            }

            std::string data;
            std::size_t readPos = 0;
        };

        std::optional<std::string> checkTextStream(Context& ctx)
        {
            StringStream stream;
            const auto written = stream.PutS("first line\r\nsecond");
            if (written != 18 || stream.data != "first line\r\nsecond" || stream.absoluteCurrentPos != 18) {
                return std::format("PutS wrote {} characters, the stream holds \"{}\"", written, stream.data);
            }
            char line[64]{};
            const auto read = stream.GetLine(line, sizeof(line));
            if (read != 12 || std::string_view(line) != "first line") {
                return std::format("GetLine read {} bytes: \"{}\"", read, line);
            }
            char shortLine[4]{};
            const auto cut = stream.GetLine(shortLine, sizeof(shortLine));
            if (cut != 3 || std::string_view(shortLine) != "sec") {
                return std::format("GetLine into 4 bytes read {}: \"{}\"", cut, shortLine);
            }
            ctx.note("text stream", "PutS and GetLine on a stream of the probe's");
            return std::nullopt;
        }

        /**
         * Nodes of the probe's: AttachParent, DetachFromScenegraph, CopyTransforms, CreateDeepCopy, DetachAllChildren,
         * GetController and RemoveAllExtraData.
         */
        std::optional<std::string> checkNodes(Context& ctx)
        {
            RE::NiPointer<RE::NiNode> parent{ RE::NiNode::Create(2) };
            RE::NiPointer<RE::NiNode> first{ new RE::NiNode(0) };
            RE::NiPointer<RE::NiNode> second{ new RE::NiNode(0) };
            RE::NiPointer<RE::NiNode> third{ new RE::NiNode(0) };
            if (!parent) {
                return "NiNode::Create gave null";
            }
            parent->AttachChild(first.get(), true);
            parent->AttachChild(second.get(), true);
            if (childCount(*parent) != 2 || first->parent != parent.get()) {
                return "AttachChild didn't attach two children";
            }
            first->DetachFromScenegraph();
            if (first->parent || childCount(*parent) != 1 || first->refCount != 1) {
                return std::format("DetachFromScenegraph: parent {:p}, {} children left, reference count {}",
                    static_cast<void*>(first->parent),
                    childCount(*parent),
                    first->refCount);
            }
            first->AttachParent(parent.get());
            const bool attached = first->parent == parent.get() && childCount(*parent) == 1;
            first->DetachParent();
            if (!attached) {
                return "AttachParent didn't set parent alone";
            }
            second->local.translate = { 1.0F, 2.0F, 3.0F };
            second->local.scale = 2.0F;
            second->world.rotate.FromEulerAnglesXYZ(0.1F, 0.2F, 0.3F);
            second->world.translate = { 4.0F, 5.0F, 6.0F };
            third->CopyTransforms(second.get());
            if (third->local != second->local || third->world != second->world) {
                return "CopyTransforms didn't copy local and world";
            }
            second->SetName("REBenchR4Child");
            RE::NiPointer<RE::NiObject> copy;
            parent->CreateDeepCopy(copy);
            auto* copyNode = copy ? copy->IsNode() : nullptr;
            auto* copyChild = copyNode ? copyNode->GetObjectByName("REBenchR4Child") : nullptr;
            if (!copyNode || copyNode == parent.get() || className(copyNode) != "NiNode" || !copyChild || copyChild == second.get() || copyChild->parent != copyNode) {
                return std::format("CreateDeepCopy gave a {} whose child by name is {:p}", className(copy.get()), static_cast<void*>(copyChild));
            }
            parent->DetachAllChildren();
            if (childCount(*parent) != 0 || second->parent || second->refCount != 1) {
                return std::format("DetachAllChildren: {} children left, the child's reference count {}", childCount(*parent), second->refCount);
            }
            static REL::Relocation<const RE::NiRTTI*> managerRTTI{ RE::NiControllerManager::Ni_RTTI };
            if (parent->GetController(managerRTTI.get())) {
                return "GetController found a controller on a node without one";
            }
            parent->RemoveAllExtraData();
            if (parent->extra) {
                return "RemoveAllExtraData left a container";
            }
            ctx.note("nodes", "AttachParent, DetachFromScenegraph, CopyTransforms, CreateDeepCopy, DetachAllChildren");
            return std::nullopt;
        }

        /**
         * The thread's texture load level set and read back, and an empty texture of the probe's.
         */
        std::optional<std::string> checkEmptyTexture(Context& ctx)
        {
            const auto level = RE::NiTexture::QLoadLevel();
            RE::NiTexture::SetLoadLevel(level + 1);
            const auto changed = RE::NiTexture::QLoadLevel();
            RE::NiTexture::SetLoadLevel(level);
            if (changed != level + 1 || RE::NiTexture::QLoadLevel() != level) {
                return std::format("SetLoadLevel({}) then QLoadLevel gave {}", level + 1, changed);
            }
            RE::NiPointer<RE::NiTexture> texture{ RE::NiTexture::CreateEmpty("REBenchR4Empty", true, false) };
            if (!texture || className(texture.get()) != "NiTexture" || texture->GetName() != "REBenchR4Empty" || !texture->isSRGB || texture->rendererTexture) {
                return std::format("CreateEmpty gave a {}", className(texture.get()));
            }
            std::uint32_t width = 1, height = 1, mips = 1, array = 1;
            texture->GetDimensions(width, height, mips, array);
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            if (width || height || mips || array || !renderer || renderer->IsTextureCubeMap(texture.get())) {
                return "an empty texture has dimensions or is a cube map";
            }
            ctx.note("load level", std::to_string(level));
            return std::nullopt;
        }

        // ---------------------------------------------------------------------------------------------- the world

        RE::ShadowSceneNode* worldScene()
        {
            auto* state = RE::BSShaderManager::State::GetSingleton();
            return state ? state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld) : nullptr;
        }

        /**
         * A fade node of the world with 2 to 300 objects under it, at least one a BSTriShape, and no collision object.
         */
        RE::BSFadeNode* smallFadeNode(RE::NiAVObject* a_scene)
        {
            RE::BSFadeNode* found = nullptr;
            walk(a_scene, [&](RE::NiAVObject& a_object) {
                if (found || className(&a_object) != "BSFadeNode") {
                    return;
                }
                std::uint32_t objects = 0, shapes = 0, collisions = 0;
                walk(&a_object, [&](RE::NiAVObject& a_inner) {
                    ++objects;
                    shapes += className(&a_inner) == "BSTriShape" ? 1 : 0;
                    collisions += a_inner.collisionObject ? 1 : 0;
                });
                if (objects >= 2 && objects <= 300 && shapes && !collisions) {
                    found = static_cast<RE::BSFadeNode*>(&a_object);
                }
            });
            return found;
        }

        std::vector<RE::BSShaderProperty*> shaderProperties(RE::NiAVObject* a_root)
        {
            std::vector<RE::BSShaderProperty*> properties;
            walk(a_root, [&](RE::NiAVObject& a_object) {
                auto* geometry = a_object.IsGeometry();
                auto* property = geometry ? geometry->GetRuntimeData().properties[1].get() : nullptr;
                const auto name = className(property);
                if (name == "BSLightingShaderProperty" || name == "BSEffectShaderProperty") {
                    properties.push_back(static_cast<RE::BSShaderProperty*>(property));
                }
            });
            return properties;
        }

        /**
         * On a deep copy of a small fade node: RemoveAllExtraData, the geometry array, FindParentFadeNode, SetFlagRecurse
         * and ClearRenderPasses. Nothing of the original changes.
         */
        std::optional<std::string> checkFadeNodeCopy(Context& ctx, RE::BSFadeNode& a_original)
        {
            // NiStream registers "BSFadeNode" with NiNode's loader (RegisterBSFadeNode, OG 121591): the stream round trip of
            // CreateDeepCopy gives a NiNode of the same name and children; the model loader wraps it in a fade node later.
            RE::NiPointer<RE::NiObject> deep;
            a_original.CreateDeepCopy(deep);
            auto* deepNode = deep ? deep->IsNode() : nullptr;
            if (!deepNode || deepNode == &a_original || className(deepNode) != "NiNode" || std::string_view(deepNode->name.c_str()) != a_original.name.c_str() ||
                childCount(*deepNode) != childCount(a_original)) {
                return std::format("CreateDeepCopy of a {} gave a {}", className(&a_original), className(deep.get()));
            }
            // the fade node to work on comes from Clone, which runs BSFadeNode's own CreateClone
            RE::NiPointer<RE::NiObject> object{ a_original.Clone() };
            auto* copy = object ? object->IsFadeNode() : nullptr;
            if (!copy || copy == &a_original || className(copy) != className(&a_original)) {
                return std::format("Clone of a {} gave a {}", className(&a_original), className(object.get()));
            }
            ctx.note("fade node", std::format("{} \"{}\"", className(copy), copy->name.c_str()));
            const auto extras = copy->GetExtraDataSize();
            copy->RemoveAllExtraData();
            if (copy->extra) {
                return "RemoveAllExtraData left the copy's container";
            }
            ctx.note("extra data removed", std::to_string(extras));

            std::set<const RE::NiAVObject*> inCopy;
            RE::BSGeometry* shape = nullptr;
            walk(copy, [&](RE::NiAVObject& a_object) {
                inCopy.insert(&a_object);
                if (!shape && className(&a_object) == "BSTriShape") {
                    shape = a_object.IsGeometry();
                }
            });
            auto& geomArray = copy->GetFadeNodeRuntimeData().geomArray;
            copy->ComputeGeomArray();
            const auto computed = geomArray.size();
            if (std::any_of(geomArray.begin(), geomArray.end(), [&](const auto& a_entry) {
                    return !inCopy.contains(a_entry.geometry.get());
                })) {
                return "ComputeGeomArray put geometry that isn't under the node in its array";
            }
            copy->ClearGeomArray();
            if (!geomArray.empty()) {
                return "ClearGeomArray left entries";
            }
            copy->SetScenegraphChange();
            const bool rebuilt = copy->AtomicUpdateGeomArray(false);
            if (!rebuilt || geomArray.size() != computed) {
                return std::format("AtomicUpdateGeomArray after SetScenegraphChange: {} with {} entries, ComputeGeomArray made {}", rebuilt, geomArray.size(), computed);
            }
            ctx.note("geometry array", std::to_string(computed));

            auto* parentFade = shape ? RE::BSFadeNode::FindParentFadeNode(shape) : nullptr;
            if (!parentFade || !isAncestor(parentFade, shape) || !parentFade->IsFadeNode()) {
                return std::format("FindParentFadeNode of the copy's shape gave a {} that isn't one of its fade-node parents", className(parentFade));
            }

            const auto copied = shaderProperties(copy);
            const auto originals = shaderProperties(&a_original);
            if (copied.empty() || std::ranges::any_of(copied, [&](auto* a_property) {
                    return std::ranges::find(originals, a_property) != originals.end();
                })) {
                ctx.note("shader flags", "the copy has no shader property of its own: SetFlagRecurse not run");
                return std::nullopt;
            }
            constexpr std::uint32_t bit = 3; // kVertexAlpha
            const auto has = [&](RE::BSShaderProperty* a_property) {
                return (a_property->flags.underlying() >> bit) & 1;
            };
            const bool setReached = RE::BSShaderProperty::SetFlagRecurse(copy, bit, true, false, 64);
            const bool allSet = std::ranges::all_of(copied, has);
            const bool clearReached = RE::BSShaderProperty::SetFlagRecurse(copy, bit, false, false, 64);
            const bool allClear = std::ranges::none_of(copied, has);
            if (!setReached || !allSet || !clearReached || !allClear) {
                return std::format("SetFlagRecurse on {} properties: set {} (all {}), clear {} (all {})", copied.size(), setReached, allSet, clearReached, allClear);
            }
            copied.front()->ClearRenderPasses();
            if (copied.front()->renderPassList.passList) {
                return "ClearRenderPasses left a render pass";
            }
            ctx.note("shader flags", std::format("bit {} set and cleared on {} properties", bit, copied.size()));
            return std::nullopt;
        }

        /**
         * GetController on an object of the world that has controllers, by the first controller's own class.
         */
        std::optional<std::string> checkControllers(Context& ctx, RE::NiAVObject* a_scene)
        {
            RE::NiAVObject* owner = nullptr;
            walk(a_scene, [&](RE::NiAVObject& a_object) {
                owner = owner ? owner : (a_object.controllers ? &a_object : nullptr);
            });
            if (!owner) {
                ctx.note("controllers", "no object of the world has one");
                return std::nullopt;
            }
            auto* first = owner->controllers.get();
            if (owner->GetController(first->GetRTTI()) != first) {
                return std::format("GetController({}) didn't give the first controller", first->GetRTTI()->GetName());
            }
            ctx.note("controllers", std::format("{} on \"{}\"", first->GetRTTI()->GetName(), owner->name.c_str()));
            return std::nullopt;
        }

        /**
         * GetDimensions and IsTextureCubeMap on the textures of the lighting materials under a_root: the size agrees with
         * Renderer::GetTextureDimensions, and a cube map has an array size of 6.
         */
        std::optional<std::string> checkTextures(Context& ctx, RE::NiAVObject* a_root)
        {
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            if (!renderer) {
                return "no renderer";
            }
            std::uint32_t textures = 0, cubeMaps = 0;
            std::string error;
            walk(a_root, [&](RE::NiAVObject& a_object) {
                auto* geometry = a_object.IsGeometry();
                auto* property = geometry ? geometry->GetRuntimeData().properties[1].get() : nullptr;
                if (!error.empty() || textures >= 64 || className(property) != "BSLightingShaderProperty") {
                    return;
                }
                auto* material = static_cast<RE::BSShaderProperty*>(property)->material;
                if (!className(material).starts_with("BSLightingShaderMaterial")) {
                    return;
                }
                RE::NiTexture* list[16]{};
                const auto count = static_cast<RE::BSLightingShaderMaterialBase*>(material)->GetTextures(list, 16);
                for (std::uint32_t i = 0; i < count && i < 16; ++i) {
                    auto* texture = list[i];
                    if (!texture || !texture->rendererTexture) {
                        continue;
                    }
                    std::uint32_t width = 0, height = 0, mips = 0, array = 0, rendererWidth = 0, rendererHeight = 0;
                    texture->GetDimensions(width, height, mips, array);
                    renderer->GetTextureDimensions(texture->rendererTexture, rendererWidth, rendererHeight);
                    const bool cube = renderer->IsTextureCubeMap(texture);
                    if (width != rendererWidth || height != rendererHeight || !width || !mips || !array || (cube && array % 6 != 0)) {
                        error = std::format("{}: {}x{}, {} mips, array {}, cube {}; the renderer says {}x{}",
                            texture->GetName(),
                            width,
                            height,
                            mips,
                            array,
                            cube,
                            rendererWidth,
                            rendererHeight);
                        return;
                    }
                    ++textures;
                    cubeMaps += cube ? 1 : 0;
                }
            });
            if (!error.empty()) {
                return error;
            }
            ctx.note("textures", std::format("{} checked, {} cube maps", textures, cubeMaps));
            return textures ? std::nullopt : std::optional<std::string>("no lighting material texture with a renderer texture found");
        }

        /**
         * CreateActiveLightList of a fade node of the world: each of the scene's own two lights first, then lights of the node's own list.
         */
        std::optional<std::string> checkLightList(Context& ctx, RE::BSFadeNode& a_node, RE::ShadowSceneNode& a_scene)
        {
            auto& lightData = a_node.GetFadeNodeRuntimeData().lightData;
            RE::BSLight* lights[16]{};
            const auto count = lightData.CreateActiveLightList(lights, 16, &a_scene, true);
            if (count < 1 || count > 16 || lights[0] != reinterpret_cast<RE::BSLight*>(a_scene.directionalShadowLight)) {
                return std::format("CreateActiveLightList wrote {} lights, the first {:p}, the scene's sun {:p}",
                    count,
                    static_cast<void*>(lights[0]),
                    static_cast<void*>(a_scene.directionalShadowLight));
            }
            for (std::uint32_t i = 1; i < count; ++i) {
                if (std::find(lightData.lightList.begin(), lightData.lightList.end(), lights[i]) == lightData.lightList.end()) {
                    return std::format("CreateActiveLightList's light {} isn't in the node's list", i);
                }
            }
            RE::BSLight* withSun[16]{};
            if (lightData.CreateActiveLightList(withSun, 16, &a_scene, false) < 1 || withSun[0] != a_scene.sunLight) {
                return std::format("without a_useShadowLight the first is {:p}, the scene's sunLight {:p}", static_cast<void*>(withSun[0]), static_cast<void*>(a_scene.sunLight));
            }
            ctx.note("active lights", std::format("{} of {} in the node's list", count - 1, lightData.lightList.size()));
            return std::nullopt;
        }
    }

    // NiMatrix3, NiQuaternion, NiPoint3, NiBound and NiTransform: the game's functions against FO4-CommonLib's math
    // and values worked out by hand. No game state.
    REBENCH_PROBE("R4", "scene-math", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "Inverse, Determinant, TransposeTimes, TransformVertices; quaternion FromRotation/UnitInverse/Slerp/Log/Exp; IsOk, "
                           "GetUnclampedZAngleFromVector, NiBound::Merge, NiTransform::IsIdentity",
        },
        [](Context& ctx) -> Step {
            for (const auto& check : { checkMatrix, checkQuaternion, checkPointBoundTransform }) {
                if (const auto error = check(ctx)) {
                    return Step::fail(*error);
                }
            }
            return Step::pass("the matrix, quaternion, point, bound and transform functions agree with the math");
        });

    // Objects of the probe's own: a text stream, nodes, an empty texture; the thread's texture load level is put back.
    REBENCH_PROBE("R4", "scene-made", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "PutS/GetLine on a stream of the probe's; AttachParent, DetachFromScenegraph, CopyTransforms, CreateDeepCopy, DetachAllChildren, "
                           "GetController, RemoveAllExtraData on new nodes; QLoadLevel/SetLoadLevel; NiTexture::CreateEmpty, GetDimensions, IsTextureCubeMap",
        },
        [](Context& ctx) -> Step {
            for (const auto& check : { checkTextStream, checkNodes, checkEmptyTexture }) {
                if (const auto error = check(ctx)) {
                    return Step::fail(*error);
                }
            }
            return Step::pass("PutS/GetLine, the node functions and the empty texture behave as the engine's code says");
        });

    // A small fade node of the world, deep-copied: the copy's extra data, geometry array and shader flags change, the
    // original's don't. The original's light list, the world's controllers and lighting textures are only read.
    REBENCH_PROBE("R4", "scene-world", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "CreateDeepCopy of a world BSFadeNode; RemoveAllExtraData, Compute/Clear/AtomicUpdateGeomArray, FindParentFadeNode, SetFlagRecurse, "
                           "ClearRenderPasses on the copy; GetController, NiTexture::GetDimensions, IsTextureCubeMap, CreateActiveLightList on the world",
        },
        [](Context& ctx) -> Step {
            auto* scene = worldScene();
            if (className(scene) != "ShadowSceneNode") {
                return Step::fail("the world's scene root is a " + className(scene));
            }
            auto* fadeNode = smallFadeNode(scene);
            if (!fadeNode) {
                return Step::fail("no small fade node with a BSTriShape and no collision in the world");
            }
            if (const auto error = checkLightList(ctx, *fadeNode, *scene)) {
                return Step::fail(*error);
            }
            if (const auto error = checkFadeNodeCopy(ctx, *fadeNode)) {
                return Step::fail(*error);
            }
            if (const auto error = checkControllers(ctx, scene)) {
                return Step::fail(*error);
            }
            if (const auto error = checkTextures(ctx, scene)) {
                return Step::fail(*error);
            }
            return Step::pass("the copy's geometry array and shader flags, the world's controllers, textures and active lights agree");
        });
}

// ---- area render
namespace re_bench::probe::r4_render
{
    namespace
    {
        // The class RTTI names for an object, or a placeholder.
        std::string className(const void* a_object)
        {
            const auto rtti = a_object ? re::rttiName(a_object) : std::nullopt;
            return rtti ? rtti->name : "no object";
        }

        float at(const __m128 (&a_matrix)[4], int a_row, int a_column)
        {
            alignas(16) float row[4];
            _mm_store_ps(row, a_matrix[a_row]);
            return row[a_column];
        }

        bool close(float a_left, float a_right)
        {
            return std::abs(a_left - a_right) <= 1e-4f * (1.0f + std::abs(a_left) + std::abs(a_right));
        }

        /**
         * State::CalculateCameraViewProj on a camera the probe sets up: the view matrix holds right, up and dir as its
         * first three columns with no translation, and viewProj is view * proj by the probe's own multiplication.
         */
        Step viewProjStep(Context& ctx)
        {
            auto* state = RE::BSGraphics::State::GetSingleton();
            if (!state) {
                return Step::fail("no BSGraphics::State");
            }
            alignas(16) __m128 view[4]{};
            alignas(16) __m128 proj[4]{};
            alignas(16) __m128 viewProj[4]{};
            RE::NiPoint3 dir{ 0.0f, 0.6f, 0.8f };
            RE::NiPoint3 up{ 0.0f, 0.8f, -0.6f };
            RE::NiPoint3 right{ 1.0f, 0.0f, 0.0f };
            RE::NiFrustum frustum{};
            frustum.left = -0.5f;
            frustum.right = 0.5f;
            frustum.top = 0.4f;
            frustum.bottom = -0.4f;
            frustum.near = 5.0f;
            frustum.far = 1000.0f;
            frustum.ortho = false;
            state->CalculateCameraViewProj(view, proj, viewProj, dir, up, right, frustum);

            const RE::NiPoint3* columns[3]{ &right, &up, &dir };
            for (int column = 0; column < 3; ++column) {
                const float expected[3]{ columns[column]->x, columns[column]->y, columns[column]->z };
                for (int row = 0; row < 3; ++row) {
                    if (!close(at(view, row, column), expected[row])) {
                        return Step::fail(std::format("view[{}][{}] is {}, not {}", row, column, at(view, row, column), expected[row]));
                    }
                }
                if (!close(at(view, 3, column), 0.0f)) {
                    return Step::fail(std::format("view[3][{}] is {}, not 0 (no translation)", column, at(view, 3, column)));
                }
            }
            for (int row = 0; row < 4; ++row) {
                for (int column = 0; column < 4; ++column) {
                    float sum = 0.0f;
                    for (int k = 0; k < 4; ++k) {
                        sum += at(view, row, k) * at(proj, k, column);
                    }
                    if (!close(at(viewProj, row, column), sum)) {
                        return Step::fail(std::format("viewProj[{}][{}] is {}, view * proj gives {}", row, column, at(viewProj, row, column), sum));
                    }
                }
            }
            ctx.note("proj[2][3]", std::format("{}", at(proj, 2, 3)));
            return Step::pass("the view matrix has right, up, dir as its columns and viewProj = view * proj");
        }

        struct ArrayState
        {
            RE::NiPointer<RE::BSTextureArray::StaticTextureIndexed> texture;
        };

        /**
         * BSTextureArray::StaticTextureIndexed::Create makes the engine's class (RTTI) with room for the count it was
         * given in its entry array; the NiPointer releases it.
         */
        Step textureArrayStep(Context& ctx)
        {
            auto& state = ctx.state<ArrayState>();
            constexpr std::uint32_t count = 4;
            state.texture.reset(RE::BSTextureArray::StaticTextureIndexed::Create(count, 1, false));
            auto* texture = state.texture.get();
            if (!texture) {
                return Step::fail("Create gave nothing");
            }
            const auto name = className(texture);
            const auto entries = *reinterpret_cast<const std::uint32_t*>(texture->unk60 + 0x10);
            const auto first = texture->unk48;
            state.texture.reset();
            ctx.note("class", name);
            ctx.note("entries", std::to_string(entries));
            if (name != "BSTextureArray::StaticTextureIndexed") {
                return Step::fail(std::format("the new object's class is {}", name));
            }
            if (entries != count || first != count) {
                return Step::fail(std::format("the entry array holds {} and unk48 is {}, not {}", entries, first, count));
            }
            return Step::pass("Create made a BSTextureArray::StaticTextureIndexed with the count's entries");
        }

        /**
         * The shader singletons and the renderer's resource thread are the engine's classes by their RTTI.
         */
        Step singletonsStep(Context& ctx)
        {
            const std::pair<const void*, std::string_view> objects[]{
                { RE::BSLightingShader::GetSingleton(), "BSLightingShader" },
                { RE::BSSkyShader::GetSingleton(), "BSSkyShader" },
                { RE::BSDFLightShader::GetSingleton(), "BSDFLightShader" },
                { RE::BSGraphics::RendererData::GetSingleton() ? RE::BSGraphics::RendererData::GetSingleton()->resourceCreator : nullptr, "BSD3DResourceCreator" },
            };
            for (const auto& [object, expected] : objects) {
                const auto name = className(object);
                ctx.note(std::string(expected), name);
                if (name != expected) {
                    return Step::fail(std::format("{} is {}", expected, name));
                }
            }
            return Step::pass("BSLightingShader, BSSkyShader, BSDFLightShader and the resource creator are what their RTTI says");
        }

        /**
         * The world's ShadowSceneNode keeps the sun's shadow light at directionalShadowLight (VR 248): a
         * BSShadowDirectionalLight, so a BSShadowLight. Its shadowMapCount is noted against the size of shadowMaps.
         */
        Step sunLightStep(Context& ctx)
        {
            auto* shaderState = RE::BSShaderManager::State::GetSingleton();
            auto* node = shaderState ? shaderState->shadowSceneNode[0] : nullptr;
            if (!node) {
                return Step::fail("no world ShadowSceneNode");
            }
            const auto* light = reinterpret_cast<const RE::BSShadowLight*>(node->directionalShadowLight);
            const auto name = className(light);
            ctx.note("directionalShadowLight", name);
            if (name != "BSShadowDirectionalLight") {
                return Step::fail(std::format("the node's directionalShadowLight is {}", name));
            }
            ctx.note("shadowMapCount", std::to_string(light->shadowMapCount));
            ctx.note("shadowMaps size", std::to_string(light->shadowMaps.size()));
            return Step::pass("the sun's light at ShadowSceneNode::directionalShadowLight is a BSShadowDirectionalLight");
        }
    }

    REBENCH_PROBE("R4", "render-viewproj", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "State::CalculateCameraViewProj builds the view from right/up/dir and viewProj = view * proj",
        },
        viewProjStep);

    REBENCH_PROBE("R4", "render-texture-array", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "BSTextureArray::StaticTextureIndexed::Create makes the engine's class with the count's entries",
        },
        textureArrayStep);

    REBENCH_PROBE("R4", "render-singletons", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 3,
            .description = "The lighting, sky and deferred light shader singletons and the resource creator by RTTI",
        },
        singletonsStep);

    REBENCH_PROBE("R4", "render-sun-light", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "ShadowSceneNode::directionalShadowLight is the sun's BSShadowDirectionalLight (a BSShadowLight)",
        },
        sunLightStep);
}

// ---- area ui
namespace re_bench::probe::r4_ui
{
    namespace
    {
        using Value = RE::Scaleform::GFx::Value;

        /**
         * Keeps the button the box was closed with; -1 while none.
         */
        class ButtonCallback final : public RE::IMessageBoxCallback
        {
        public:
            void operator()(std::uint8_t a_button) override
            {
                pressed = a_button;
            }

            std::int32_t pressed = -1;
        };

        /**
         * A member read as a double whatever its number type; nullopt when it is none.
         */
        std::optional<double> numberMember(const Value& a_object, const char* a_name)
        {
            Value value;
            if (!a_object.GetMember(a_name, &value)) {
                return std::nullopt;
            }
            if (value.IsInt()) {
                return value.GetInt();
            }
            if (value.IsUInt()) {
                return value.GetUInt();
            }
            if (value.IsNumber()) {
                return value.GetNumber();
            }
            return std::nullopt;
        }

        std::optional<std::string> stringMember(const Value& a_object, const char* a_name)
        {
            Value value;
            if (!a_object.GetMember(a_name, &value) || !value.IsString()) {
                return std::nullopt;
            }
            return std::string(value.GetString());
        }

        bool within(double a_left, double a_right, double a_tolerance)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        /**
         * BSGFxObject's typed setters, read back through Value's own GetMember, and its typed getters on members Value
         * set; on a plain object of the movie.
         */
        void checkTypedMembers(Context& ctx, RE::Scaleform::GFx::Movie& a_movie, std::vector<std::string>& a_wrong)
        {
            Value plain;
            a_movie.CreateObject(&plain);
            if (!plain.IsObject()) {
                a_wrong.emplace_back("CreateObject gave no object");
                return;
            }
            RE::BSGFxObject object(plain);

            object.SetMemberString("s", "REBench");
            object.SetMemberBool("b", true);
            object.SetMemberUInt("u", 7);
            object.SetMemberFloat("f", 2.5f);
            if (stringMember(plain, "s") != "REBench") {
                a_wrong.emplace_back("SetMemberString: the member isn't \"REBench\"");
            }
            Value flag;
            if (!plain.GetMember("b", &flag) || !flag.IsBoolean() || !flag.GetBoolean()) {
                a_wrong.emplace_back("SetMemberBool: the member isn't true");
            }
            if (const auto u = numberMember(plain, "u"); !u || !within(*u, 7.0, 0.0)) {
                a_wrong.emplace_back("SetMemberUInt: the member isn't 7");
            }
            if (const auto f = numberMember(plain, "f"); !f || !within(*f, 2.5, 1e-6)) {
                a_wrong.emplace_back("SetMemberFloat: the member isn't 2.5");
            }

            plain.SetMember("s2", Value("Other"));
            plain.SetMember("b2", Value(false));
            plain.SetMember("u2", Value(42u));
            plain.SetMember("f2", Value(0.75));
            plain.SetMember("n2", Value(9.9));
            if (const char* s = object.GetMemberString("s2"); !s || std::string_view(s) != "Other") {
                a_wrong.emplace_back("GetMemberString didn't give \"Other\"");
            }
            if (object.GetMemberBool("b2") || !object.GetMemberBool("b")) {
                a_wrong.emplace_back("GetMemberBool didn't give false and true");
            }
            if (object.GetMemberUInt("u2") != 42 || object.GetMemberUInt("n2") != 9) {
                a_wrong.emplace_back(std::format("GetMemberUInt gave {} and {}, not 42 and 9 (a Number truncated)", object.GetMemberUInt("u2"), object.GetMemberUInt("n2")));
            }
            if (!common::fEqual(object.GetMemberFloat("f2"), 0.75f) || !common::fEqual(object.GetMemberFloat("u2"), 42.0f)) {
                a_wrong.emplace_back("GetMemberFloat didn't give 0.75 and 42");
            }
            ctx.note("typed members", "set and read back");
        }

        /**
         * GetBounds of the root's first child in the root's space against AS3's child.getBounds(root). The engine builds
         * the transform only for a target space other than the object itself, so the root can't measure itself.
         */
        void checkBounds(Context& ctx, Value& a_root, std::vector<std::string>& a_wrong)
        {
            Value child;
            const Value first(0.0);
            if (!a_root.Invoke("getChildAt", &child, &first, 1) || !child.IsDisplayObject()) {
                a_wrong.emplace_back("the root has no child display object");
                return;
            }
            RE::BSGFxDisplayObject object(child);
            const auto bounds = object.GetBounds("root");

            Value rect;
            if (!child.Invoke("getBounds", &rect, &a_root, 1) || !rect.IsObject()) {
                a_wrong.emplace_back("child.getBounds(root) gave no rectangle");
                return;
            }
            const auto x = numberMember(rect, "x");
            const auto y = numberMember(rect, "y");
            const auto width = numberMember(rect, "width");
            const auto height = numberMember(rect, "height");
            if (!x || !y || !width || !height) {
                a_wrong.emplace_back("the rectangle has no x, y, width, height");
                return;
            }
            ctx.note("bounds",
                std::format("GetBounds {},{} to {},{}; getBounds x {} y {} w {} h {}", bounds.left, bounds.top, bounds.right, bounds.bottom, *x, *y, *width, *height));
            constexpr double PIXEL = 0.5;
            if (!within(bounds.left, *x, PIXEL) || !within(bounds.top, *y, PIXEL) || !within(bounds.right, *x + *width, PIXEL) || !within(bounds.bottom, *y + *height, PIXEL)) {
                a_wrong.emplace_back("GetBounds differs from AS3's getBounds");
            }
            if (*width <= 0.0 || *height <= 0.0) {
                a_wrong.emplace_back("the child's bounds are empty: nothing to compare");
            }
        }

        /**
         * SetText / SetTextHTML / GetText on a TextField the movie makes, read through the field's text properties.
         */
        void checkText(Context& ctx, RE::Scaleform::GFx::Movie& a_movie, std::vector<std::string>& a_wrong)
        {
            Value field;
            a_movie.CreateObject(&field, "flash.text.TextField");
            if (!field.IsDisplayObject()) {
                a_wrong.emplace_back("CreateObject(flash.text.TextField) gave no display object");
                return;
            }
            if (!field.SetText("REBench text")) {
                a_wrong.emplace_back("SetText returned false");
            }
            if (stringMember(field, "text") != "REBench text") {
                a_wrong.emplace_back(std::format("after SetText the field's text is \"{}\"", stringMember(field, "text").value_or("?")));
            }
            Value text;
            if (!field.GetText(&text) || !text.IsString() || std::string_view(text.GetString()) != "REBench text") {
                a_wrong.emplace_back("GetText didn't give the field's text");
            }
            if (!field.SetTextHTML("<b>REBench</b>")) {
                a_wrong.emplace_back("SetTextHTML returned false");
            }
            if (stringMember(field, "text") != "REBench") {
                a_wrong.emplace_back(std::format("after SetTextHTML the field's plain text is \"{}\"", stringMember(field, "text").value_or("?")));
            }
            Value html;
            if (!field.GetTextHTML(&html) || !html.IsString() || !std::string_view(html.GetString()).contains("REBench")) {
                a_wrong.emplace_back("GetTextHTML didn't give the field's html text");
            }
            ctx.note("html text", html.IsString() ? html.GetString() : "?");
        }

        /**
         * GotoAndStop to the root's first frame label (currentFrame read back, then put back by AS3's gotoAndStop), and
         * a label no clip has on an empty clip, which must fail.
         */
        void checkFrames(Context& ctx, Value& a_root, std::vector<std::string>& a_wrong)
        {
            Value clip;
            if (!a_root.CreateEmptyMovieClip(&clip, "REBenchFrames") || !clip.IsDisplayObject()) {
                a_wrong.emplace_back("CreateEmptyMovieClip gave no clip");
                return;
            }
            if (clip.GotoAndStop("REBenchNoSuchLabel") || clip.GotoAndPlay("REBenchNoSuchLabel")) {
                a_wrong.emplace_back("GotoAndStop / GotoAndPlay to a missing label returned true");
            }
            a_root.Invoke("removeChild", nullptr, &clip, 1);

            Value labels;
            if (!a_root.GetMember("currentLabels", &labels) || !labels.IsArray() || labels.GetArraySize() == 0) {
                ctx.note("labels", "the root has none: only the missing-label path ran");
                return;
            }
            Value label;
            labels.GetElement(0, &label);
            const auto name = stringMember(label, "name");
            const auto frame = numberMember(label, "frame");
            const auto before = numberMember(a_root, "currentFrame");
            if (!name || !frame || !before) {
                a_wrong.emplace_back("the root's first label has no name or frame");
                return;
            }
            ctx.note("label", std::format("{} at frame {}, root at frame {}", *name, *frame, *before));
            if (!a_root.GotoAndStop(name->c_str())) {
                a_wrong.emplace_back("GotoAndStop to the root's own label returned false");
            } else if (const auto now = numberMember(a_root, "currentFrame"); !now || !within(*now, *frame, 0.0)) {
                a_wrong.emplace_back("after GotoAndStop the root isn't at the label's frame");
            }
            const Value back(*before);
            a_root.Invoke("gotoAndStop", nullptr, &back, 1);
        }

        /**
         * RegisterCodeObject maps the menu's functions onto an object's existing BGSCodeObj (it makes none: it returns at once
         * without one); UnregisterCodeObject sets BGSCodeObj back to undefined.
         */
        void checkCodeObject(RE::IMenu& a_menu, RE::Scaleform::GFx::Movie& a_movie, std::vector<std::string>& a_wrong)
        {
            Value object, codeObj;
            a_movie.CreateObject(&object);
            a_movie.CreateObject(&codeObj);
            object.SetMember("BGSCodeObj", codeObj);
            a_menu.RegisterCodeObject(a_movie, object);
            Value code;
            if (!object.GetMember("BGSCodeObj", &code) || !code.IsObject() || !code.HasMember("DoQuicksave")) {
                a_wrong.emplace_back("RegisterCodeObject mapped no PauseMenu function onto BGSCodeObj");
                return;
            }
            a_menu.UnregisterCodeObject(object);
            Value after;
            if (object.GetMember("BGSCodeObj", &after) && !after.IsUndefined()) {
                a_wrong.emplace_back("BGSCodeObj is still set after UnregisterCodeObject");
            }
        }

        /**
         * The pause menu's movie: typed members, bounds, text, frames and the code object, in one frame.
         */
        Step checkGfx(Context& ctx)
        {
            const auto menu = RE::UI::GetSingleton()->GetMenu<RE::PauseMenu>();
            if (!menu || !menu->uiMovie) {
                return Step::fail("PauseMenu has no movie");
            }
            auto& movie = *menu->uiMovie;
            Value root;
            if (!movie.GetVariable(&root, "root") || !root.IsDisplayObject()) {
                return Step::fail("PauseMenu's movie has no root");
            }
            std::vector<std::string> wrong;
            checkTypedMembers(ctx, movie, wrong);
            checkBounds(ctx, root, wrong);
            checkText(ctx, movie, wrong);
            checkFrames(ctx, root, wrong);
            checkCodeObject(*menu, movie, wrong);
            if (!wrong.empty()) {
                std::string all;
                for (const auto& w : wrong) {
                    all += (all.empty() ? "" : "; ") + w;
                }
                return Step::fail(all);
            }
            return Step::pass();
        }
    }

    // A Yes/No box and an OK box the probe shows, pressed by OnButtonPress: the callback gets the button, the box's
    // data has the buttons in the order asked. HasMessage sees a message the probe queues and not another type.
    REBENCH_PROBE("R4", "ui-message-box", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "HasMessage sees a queued update for MessageBoxMenu and not a reshow; CreateYesNoMessage (No first) and "
                           "CreateOKMessage show boxes with those buttons; OnButtonPress closes each and the callback gets the button",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t WAIT = 300;
            struct State
            {
                std::uint32_t phase = 0;
                std::uint32_t since = 0;
                RE::BSTSmartPointer<RE::IMessageBoxCallback> yesNo;
                RE::BSTSmartPointer<RE::IMessageBoxCallback> ok;
                std::vector<std::string> wrong;
            };
            auto& state = ctx.state<State>();
            const auto ui = RE::UI::GetSingleton();
            const bool isOpen = ui->GetMenuOpen<RE::MessageBoxMenu>();
            const auto pressed = [](const RE::BSTSmartPointer<RE::IMessageBoxCallback>& a_callback) {
                return static_cast<const ButtonCallback*>(a_callback.get())->pressed;
            };
            const auto fail = [&](std::string a_why) {
                if (ui->GetMenuOpen<RE::MessageBoxMenu>()) {
                    if (const auto open = ui->GetMenu<RE::MessageBoxMenu>()) {
                        open->OnButtonPress(0); // don't leave a box up for the probes after this one
                    }
                }
                for (const auto& w : state.wrong) {
                    a_why += "; " + w;
                }
                return Step::fail(a_why);
            };
            switch (state.phase) {
            case 0: {
                if (isOpen) {
                    return Step::fail("a message box is already open");
                }
                auto* queue = RE::UIMessageQueue::GetSingleton();
                const RE::BSFixedString name{ RE::MessageBoxMenu::MENU_NAME };
                ctx.note("update queued before", queue->HasMessage(name, RE::UI_MESSAGE_TYPE::kUpdate) ? "yes" : "no");
                queue->AddMessage(name, RE::UI_MESSAGE_TYPE::kUpdate);
                if (!queue->HasMessage(name, RE::UI_MESSAGE_TYPE::kUpdate)) {
                    state.wrong.emplace_back("HasMessage doesn't see the queued update");
                }
                if (queue->HasMessage(name, RE::UI_MESSAGE_TYPE::kReshow)) {
                    state.wrong.emplace_back("HasMessage sees a reshow nobody queued");
                }
                state.yesNo.reset(new ButtonCallback());
                RE::MessageMenuManager::GetSingleton()->CreateYesNoMessage("RE Bench", "RE Bench: yes or no", state.yesNo.get(), RE::WARNING_TYPES::kDefault, true);
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 1:
            case 4: {
                if (!isOpen) {
                    return ctx.frame() - state.since < WAIT ? Step::next() : fail("the box didn't open");
                }
                const auto box = ui->GetMenu<RE::MessageBoxMenu>();
                const auto* message = box->GetCurrentMessage();
                const bool yesNo = state.phase == 1;
                const std::vector<std::string_view> expected = yesNo ? std::vector<std::string_view>{ "$No", "$Yes" } : std::vector<std::string_view>{ "$OK" };
                if (!message || message->buttonText.size() != expected.size()) {
                    state.wrong.emplace_back(std::format("the {} box hasn't {} buttons", yesNo ? "Yes/No" : "OK", expected.size()));
                } else {
                    for (std::size_t i = 0; i < expected.size(); ++i) {
                        if (std::string_view(message->buttonText[static_cast<std::uint32_t>(i)].c_str()) != expected[i]) {
                            state.wrong.emplace_back(std::format("button {} is \"{}\", not \"{}\"", i, message->buttonText[static_cast<std::uint32_t>(i)].c_str(), expected[i]));
                        }
                    }
                }
                box->OnButtonPress(yesNo ? 1 : 0);
                state.phase += 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 2:
            case 5: {
                const bool yesNo = state.phase == 2;
                if (isOpen) {
                    return ctx.frame() - state.since < WAIT ? Step::next() : fail("the box didn't close after OnButtonPress");
                }
                const auto got = pressed(yesNo ? state.yesNo : state.ok);
                if (got != (yesNo ? 1 : 0)) {
                    state.wrong.emplace_back(std::format("the {} callback got {}", yesNo ? "Yes/No" : "OK", got));
                }
                if (!yesNo) {
                    return state.wrong.empty() ? Step::pass() : fail("the boxes");
                }
                state.phase = 3;
                return Step::next();
            }
            default: {
                state.ok.reset(new ButtonCallback());
                RE::MessageMenuManager::GetSingleton()->CreateOKMessage("RE Bench", "RE Bench: OK", state.ok.get(), RE::WARNING_TYPES::kDefault);
                state.phase = 4;
                state.since = ctx.frame();
                return Step::next();
            }
            }
        });

    // Opens PauseMenu and closes it: BSGFxObject's typed members against Value's reads, GetBounds against AS3's
    // getBounds, the text calls against a TextField's properties, GotoAndStop against currentFrame, and
    // UnregisterCodeObject against the BGSCodeObj RegisterCodeObject made.
    REBENCH_PROBE("R4", "ui-gfx", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 60,
            .description = "in PauseMenu's movie: BSGFxObject's Get/SetMember* through Value's reads, GetBounds as AS3's getBounds, "
                           "SetText/GetText on a TextField, GotoAndStop to a label, UnregisterCodeObject clears BGSCodeObj",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = "PauseMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PauseMenu");
                        },
                    .check = checkGfx });
        });

    // VATS's update multiplier for the player outside VATS: a positive number
    REBENCH_PROBE("R4", "ui-vats", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "VATS::GetPlayerUpdateMult gives a positive, finite multiplier outside VATS",
        },
        [](Context& ctx) -> Step {
            auto* vats = RE::VATS::GetSingleton();
            if (!vats) {
                return Step::fail("no VATS");
            }
            const float mult = vats->GetPlayerUpdateMult();
            ctx.note("mult", std::format("{}", mult));
            return std::isfinite(mult) && mult > 0.0f ? Step::pass() : Step::fail("the multiplier isn't a positive number");
        });
}

// ---- area extra
namespace re_bench::probe::r4_extra
{
    namespace
    {
        constexpr RE::TESFormID STIMPAK = 0x23736;
        constexpr RE::TESFormID RAD_X = 0x24057;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr std::uint16_t NO_TRIANGLE = 0xFFFF;
        constexpr std::uint32_t NO_STACK = static_cast<std::uint32_t>(-1);

        using Type = RE::EXTRA_DATA_TYPE;

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        /**
         * The class of the extra of a_type the list holds, "none" without one.
         */
        std::string extraClass(const RE::ExtraDataList& a_list, const Type a_type)
        {
            const auto* extra = a_list.GetByType(a_type);
            return extra ? className(extra) : "none";
        }

        template <class T>
        T* firstForm()
        {
            auto& forms = RE::TESDataHandler::GetSingleton()->GetFormArray<T>();
            return forms.empty() ? nullptr : forms[0];
        }

        /**
         * A setter that adds an extra of a_type (seen by its RTTI class) and removes it again through a_clear.
         */
        std::string addsAndRemoves(RE::ExtraDataList& a_list, const Type a_type, const std::string_view a_class, const char* a_name, const std::function<void()>& a_set,
            const std::function<void()>& a_clear)
        {
            a_set();
            if (const auto found = extraClass(a_list, a_type); found != a_class) {
                return std::format("{} leaves {}, not {}", a_name, found, a_class);
            }
            a_clear();
            return a_list.HasType(a_type) ? std::format("{} with nothing leaves the extra", a_name) : "";
        }

        /**
         * The setters on a fresh list: each one's extra by its type and class, read back through the getters or CL's
         * layouts, then removed; the list is emptied by RemoveAllDefault.
         */
        std::string setOnFreshList(Context& ctx, RE::ExtraDataList& list)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto playerHandle = player->GetHandle();
            const RE::ObjectRefHandle none;
            auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
            auto* radX = RE::TESForm::GetFormByID<RE::AlchemyItem>(RAD_X);
            auto* keyword = firstForm<RE::BGSKeyword>();
            if (!stimpak || !radX || !keyword) {
                return "a stimpak, Rad-X or a keyword is missing";
            }

            list.SetLevelItemExtra(0x1234);
            const auto* leveled = list.GetByType<RE::ExtraLeveledItem>();
            if (className(leveled) != "ExtraLeveledItem" || leveled->levItem != 0x1234) {
                return "SetLevelItemExtra leaves no ExtraLeveledItem holding 0x1234";
            }

            list.SetPoison(stimpak, 0);
            auto* poison = list.GetByType<RE::ExtraPoison>();
            if (className(poison) != "ExtraPoison" || poison->poison != stimpak || poison->count != 1) {
                return "SetPoison(stimpak, 0) leaves no ExtraPoison of one dose";
            }
            poison->SetPoison(radX);
            list.SetPoison(radX, 3);
            if (list.GetByType<RE::ExtraPoison>() != poison || poison->poison != radX || poison->count != 3) {
                return "ExtraPoison::SetPoison or SetPoison(Rad-X, 3) leaves another poison";
            }

            list.SetAttachRef(playerHandle);
            if (const auto* attach = list.GetByType<RE::ExtraAttachRef>(); className(attach) != "ExtraAttachRef" || attach->attachRef != playerHandle) {
                return "SetAttachRef leaves no ExtraAttachRef to the player";
            }
            list.SetAttachRef(none);
            if (list.HasType(Type::kAttachRef)) {
                return "SetAttachRef with no handle leaves the extra";
            }

            list.SetEnableStateParent(playerHandle);
            if (extraClass(list, Type::kEnableStateParent) != "ExtraEnableStateParent" || list.GetEnableStateParent() != playerHandle) {
                return "GetEnableStateParent doesn't give what SetEnableStateParent set";
            }
            list.SetEnableStateParent(none);
            if (list.HasType(Type::kEnableStateParent) || list.GetEnableStateParent()) {
                return "SetEnableStateParent with no handle leaves a parent";
            }

            list.SetLastFinishedSequence("reBenchFirst");
            list.SetLastFinishedSequence("reBenchSecond");
            const auto* sequence = list.GetLastFinishedSequence();
            if (extraClass(list, Type::kLastFinishedSequence) != "ExtraLastFinishedSequence" || !sequence || std::string_view(sequence) != "reBenchSecond") {
                return std::format("GetLastFinishedSequence gives {}, not the second name set", sequence ? sequence : "null");
            }
            list.SetLastFinishedSequence(nullptr);
            if (list.HasType(Type::kLastFinishedSequence) || list.GetLastFinishedSequence()) {
                return "SetLastFinishedSequence(null) leaves a sequence";
            }

            RE::NiTransform transform;
            if (list.GetAttachNodeInitialTransform(transform)) {
                return "GetAttachNodeInitialTransform is true without the extra";
            }
            list.AddAttachRefChild(playerHandle);
            list.AddAttachRefChild(playerHandle);
            const auto* children = list.GetByType<RE::ExtraAttachRefChildren>();
            if (className(children) != "ExtraAttachRefChildren") {
                return "AddAttachRefChild leaves no ExtraAttachRefChildren";
            }
            const auto& childList = children->children;
            std::uint32_t childCount = 0;
            for (const auto& child : childList) {
                childCount += child == playerHandle ? 1 : 0;
            }
            if (childCount != 1 || list.GetAttachNodeInitialTransform(transform)) {
                return std::format("AddAttachRefChild twice lists the player {} times, or the unset transform is given", childCount);
            }
            RE::NiTransform wanted;
            wanted.translate = { 1.0f, 2.0f, 3.0f };
            wanted.scale = 2.0f;
            list.SetAttachNodeInitialTransform(wanted);
            if (!list.GetAttachNodeInitialTransform(transform) || !f4cf::common::fEqual(transform.translate.y, 2.0f) || !f4cf::common::fEqual(transform.scale, 2.0f)) {
                return "GetAttachNodeInitialTransform doesn't give the transform set";
            }

            list.SetLinkedRefData(player, keyword, false);
            const auto* linked = list.GetByType<RE::ExtraLinkedRef>();
            bool isLinked = false;
            if (linked) {
                for (const auto& link : linked->linkedRefs) {
                    isLinked = isLinked || (link.keyword == keyword && link.ref == player);
                }
            }
            if (className(linked) != "ExtraLinkedRef" || !isLinked) {
                return "SetLinkedRefData doesn't link the player under the keyword";
            }
            list.SetLinkedRefData(nullptr, keyword, false);
            for (const auto& link : linked->linkedRefs) {
                if (link.keyword == keyword && link.ref) {
                    return "SetLinkedRefData(null) keeps the link";
                }
            }

            if (auto wrong = addsAndRemoves(
                    list,
                    Type::kAcousticParent,
                    "ExtraAcousticParent",
                    "SetAcousticParent",
                    [&] {
                        list.SetAcousticParent(playerHandle);
                    },
                    [&] {
                        list.SetAcousticParent(none);
                    });
                !wrong.empty()) {
                return wrong;
            }
            if (auto wrong = addsAndRemoves(
                    list,
                    Type::kLockList,
                    "ExtraLockList",
                    "SetLockList",
                    [&] {
                        list.SetLockList(keyword);
                    },
                    [&] {
                        list.SetLockList(nullptr);
                    });
                !wrong.empty()) {
                return wrong;
            }
            if (auto wrong = addsAndRemoves(
                    list,
                    Type::kTeleportMarker,
                    "ExtraRandomTeleportMarker",
                    "SetRandomTeleportMarker",
                    [&] {
                        list.SetRandomTeleportMarker(player);
                    },
                    [&] {
                        list.SetRandomTeleportMarker(nullptr);
                    });
                !wrong.empty()) {
                return wrong;
            }
            if (auto* scene = firstForm<RE::BGSScene>()) {
                if (auto wrong = addsAndRemoves(
                        list,
                        Type::kScene,
                        "ExtraSceneData",
                        "SetSceneExtra",
                        [&] {
                            list.SetSceneExtra(scene);
                        },
                        [&] {
                            list.SetSceneExtra(nullptr);
                        });
                    !wrong.empty()) {
                    return wrong;
                }
            }
            if (auto* water = firstForm<RE::TESWaterForm>()) {
                if (auto wrong = addsAndRemoves(
                        list,
                        Type::kWaterType,
                        "ExtraCellWaterType",
                        "SetWaterType",
                        [&] {
                            list.SetWaterType(water);
                        },
                        [&] {
                            list.SetWaterType(nullptr);
                        });
                    !wrong.empty()) {
                    return wrong;
                }
            }
            // no room, multibound or multibound data of the probe's own: their removing path only
            list.SetRoom(nullptr);
            list.SetMultiBound(nullptr);
            list.SetMultiBoundData(nullptr);

            // the getters on what a fresh list lacks
            RE::BSTSmartPointer<RE::BSInputEnableLayer> layer;
            RE::NiPointer<RE::TESObjectREFR> weapon;
            RE::REFR_LIGHT light;
            list.GetInputEnableLayer(layer);
            list.GetDroppedWeapon(weapon, nullptr);
            list.RemoveDroppedItem(playerHandle);
            list.RemoveActivateParent(player);
            bool has = false;
            if (layer || weapon || list.GetActivateParentList() || list.GetActivateData(player) || list.GetRagDollData() || list.GetPackageExtraIndex() != 0 ||
                list.GetRoomLightingTemplate() || list.GetMasterRoom() || list.GetSpellEffectLight(light) || list.HasKeyWordOnAlias(keyword) ||
                list.GetKeywordOverride(*keyword, has) || !list.GetTeleportName().empty()) {
                return "a getter gives something on a list without its extra";
            }

            list.AddKeywordOverride(*keyword, false);
            if (!list.GetKeywordOverride(*keyword, has) || has) {
                return "GetKeywordOverride doesn't give the override AddKeywordOverride(false) made";
            }
            list.AddKeywordOverride(*keyword, true);
            if (!list.GetKeywordOverride(*keyword, has) || !has) {
                return "GetKeywordOverride doesn't give the override AddKeywordOverride(true) made";
            }

            list.SetRagDollData(player);
            const auto* ragdoll = list.GetByType<RE::ExtraRagDollData>();
            if (!ragdoll || list.GetRagDollData() != ragdoll->ragDollData) {
                return "GetRagDollData isn't ExtraRagDollData's";
            }

            if (!RE::ExtraDataList::IsCopyableExtra(nullptr)) {
                return "IsCopyableExtra(null) is false";
            }
            ctx.note("copyable", std::format("ExtraPoison {}, ExtraLeveledItem {}", RE::ExtraDataList::IsCopyableExtra(poison), RE::ExtraDataList::IsCopyableExtra(leveled)));

            const std::array setTypes{ Type::kLevelItem, Type::kPoison, Type::kAttachRefChildren, Type::kLinkedRef, Type::kKeywords, Type::kRagdollData };
            {
                const RE::BSAutoWriteLock lock{ list.extraRWLock };
                list.extraData.RemoveAllDefault(true);
            }
            for (const auto type : setTypes) {
                if (list.HasType(type)) {
                    return std::format("RemoveAllDefault leaves type {:#x}", std::to_underlying(type));
                }
            }
            return "";
        }

        /**
         * The getters against the extras the cell's references have, found by CL's GetByType.
         */
        std::string getOnCell(Context& ctx)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* cell = player.GetParentCell();
            if (!cell) {
                return "the player has no cell";
            }
            std::vector<RE::NiPointer<RE::TESObjectREFR>> references{ RE::NiPointer<RE::TESObjectREFR>(&player) };
            for (const auto& reference : cell->references) {
                if (reference) {
                    references.push_back(reference);
                }
            }
            std::map<std::string, int> seen;
            for (const auto& reference : references) {
                auto* list = reference->extraList.get();
                if (!list) {
                    continue;
                }
                const auto id = reference->GetFormID();
                auto* activate = list->GetByType(Type::kActivateRef);
                if (list->GetActivateParentList() !=
                    (activate ? reinterpret_cast<RE::BSSimpleList<RE::REF_ACTIVATE_DATA*>*>(reinterpret_cast<std::uintptr_t>(activate) + 0x20) : nullptr)) {
                    return std::format("{:08X}: GetActivateParentList isn't ExtraActivateRef's list", id);
                }
                if (activate) {
                    ++seen["activate parents"];
                }
                if (list->HasType(Type::kPackage)) {
                    ++seen["package"];
                    ctx.note("package index", std::to_string(list->GetPackageExtraIndex()));
                } else if (list->GetPackageExtraIndex() != 0) {
                    return std::format("{:08X}: GetPackageExtraIndex without ExtraPackage", id);
                }
                if ((list->GetLastFinishedSequence() != nullptr) != list->HasType(Type::kLastFinishedSequence)) {
                    return std::format("{:08X}: GetLastFinishedSequence and ExtraLastFinishedSequence disagree", id);
                }
                if (const auto parent = list->GetEnableStateParent()) {
                    ++seen["enable parent"];
                    if (!list->HasType(Type::kEnableStateParent)) {
                        return std::format("{:08X}: an enable parent without ExtraEnableStateParent", id);
                    }
                }
                if (list->HasType(Type::kTeleportName)) {
                    ++seen["teleport name"];
                    ctx.note("teleport name", list->GetTeleportName().c_str());
                } else if (!list->GetTeleportName().empty()) {
                    return std::format("{:08X}: a teleport name without ExtraTeleportName", id);
                }
                const bool isRoom = list->HasType(Type::kRoomRefData);
                if (!isRoom && (list->GetRoomLightingTemplate() || list->GetMasterRoom())) {
                    return std::format("{:08X}: a room's template or master without ExtraRoomRefData", id);
                }
                if (isRoom) {
                    ++seen["room"];
                    const auto* lighting = list->GetRoomLightingTemplate();
                    if (lighting && lighting->GetFormType() != RE::ENUM_FORM_ID::kLGTM) {
                        return std::format("{:08X}: GetRoomLightingTemplate gives a {}", id, className(lighting));
                    }
                    const auto master = list->GetMasterRoom();
                    ctx.note("master room", master ? std::format("{:08X}", master.get() ? master.get()->GetFormID() : 0) : "none");
                }
                RE::REFR_LIGHT light;
                if (list->GetSpellEffectLight(light) != list->HasType(Type::kMagicLight)) {
                    return std::format("{:08X}: GetSpellEffectLight and ExtraMagicLight disagree", id);
                }
                RE::BSTSmartPointer<RE::BSInputEnableLayer> layer;
                list->GetInputEnableLayer(layer);
                if (layer && !list->HasType(Type::kInputEnableLayer)) {
                    return std::format("{:08X}: an input layer without ExtraInputEnableLayer", id);
                }
                if (list->HasType(Type::kDroppedItemList)) {
                    ++seen["dropped"];
                    RE::NiPointer<RE::TESObjectREFR> weapon;
                    list->GetDroppedWeapon(weapon, nullptr);
                    if (weapon && weapon->GetObjectReference()->GetFormType() != RE::ENUM_FORM_ID::kWEAP) {
                        return std::format("{:08X}: GetDroppedWeapon gives a {}", id, className(weapon->GetObjectReference()));
                    }
                }
            }
            std::string summary;
            for (const auto& [what, count] : seen) {
                summary += std::format("{} {}; ", what, count);
            }
            ctx.note("seen", summary.empty() ? "none of the extras" : summary);
            return "";
        }

        /**
         * The stacks of the player's first items: MakeDeepCopy's chain against the original, and GetInstanceDataStack
         * against each stack's instance data.
         */
        std::string checkStacks(Context& ctx)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (!player.inventoryList) {
                return "the player has no inventory";
            }
            const RE::BSAutoReadLock lock(player.inventoryList->rwLock);
            std::uint32_t copied = 0;
            std::uint32_t found = 0;
            for (auto& item : player.inventoryList->data) {
                if (!item.stackData) {
                    continue;
                }
                RE::BSTSmartPointer<RE::BGSInventoryItem::Stack> copy;
                item.stackData->MakeDeepCopy(copy);
                auto* from = item.stackData.get();
                auto* to = copy.get();
                std::uint32_t index = 0;
                const RE::TBO_InstanceData* firstData = nullptr;
                std::uint32_t firstIndex = NO_STACK;
                bool allLists = true;
                for (; from && to; from = from->nextStack.get(), to = to->nextStack.get(), ++index) {
                    if (to == from || to->count != from->count || to->flags != from->flags || to->extra.get() != from->extra.get()) {
                        return std::format("{:08X}: MakeDeepCopy's stack {} differs from the original", item.object->GetFormID(), index);
                    }
                    allLists = allLists && from->extra;
                    if (from->extra && firstIndex == NO_STACK) {
                        if (const auto* data = from->extra->GetInstanceData()) {
                            firstData = data;
                            firstIndex = index;
                        }
                    }
                }
                if (from || to) {
                    return std::format("{:08X}: MakeDeepCopy's chain is not as long as the original", item.object->GetFormID());
                }
                ++copied;
                if (!allLists) {
                    continue;
                }
                if (item.GetInstanceDataStack(reinterpret_cast<const RE::TBO_InstanceData*>(&ctx)) != NO_STACK) {
                    return "GetInstanceDataStack finds instance data no stack has";
                }
                if (firstData) {
                    if (item.GetInstanceDataStack(firstData) != firstIndex) {
                        return std::format("{:08X}: GetInstanceDataStack doesn't give stack {}", item.object->GetFormID(), firstIndex);
                    }
                    ++found;
                }
            }
            ctx.note("stacks", std::format("{} items copied, {} found by instance data", copied, found));
            return copied ? "" : "the player has no stacks to copy";
        }

        /**
         * a_point's distance across from the segment a_a to a_b.
         */
        float distanceToSegment(const RE::NiPoint3& a_point, const RE::NiPoint3& a_a, const RE::NiPoint3& a_b)
        {
            const float dx = a_b.x - a_a.x;
            const float dy = a_b.y - a_a.y;
            const float length = dx * dx + dy * dy;
            float t = length > 0.0f ? ((a_point.x - a_a.x) * dx + (a_point.y - a_a.y) * dy) / length : 0.0f;
            t = std::clamp(t, 0.0f, 1.0f);
            return std::hypot(a_a.x + t * dx - a_point.x, a_a.y + t * dy - a_point.y);
        }

        /**
         * The height of the plane through a triangle's corners at a_point's x and y.
         */
        float planeZ(const RE::NiPoint3& a_point, const RE::NiPoint3& a_0, const RE::NiPoint3& a_1, const RE::NiPoint3& a_2)
        {
            const RE::NiPoint3 u{ a_1.x - a_0.x, a_1.y - a_0.y, a_1.z - a_0.z };
            const RE::NiPoint3 v{ a_2.x - a_0.x, a_2.y - a_0.y, a_2.z - a_0.z };
            const RE::NiPoint3 n{ u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x };
            return std::abs(n.z) < 0.0001f ? a_0.z : a_0.z - (n.x * (a_point.x - a_0.x) + n.y * (a_point.y - a_0.y)) / n.z;
        }

        /**
         * The navmesh under the player: ResolveNavMeshLocation (both) against the triangle's own plane, FindExitEdge
         * against the triangle's edges, FindClosestOpenEdgeForLocation against the neighbours, and the cover and
         * obstacle lookups against coverMap and triangleToObstacleMap.
         */
        std::string checkNavmesh(Context& ctx)
        {
            // A location needs its pathing cell first (only SetLocationAndCell fills its navmeshes): BuildRequest's goal
            // (MakePathingLocation of the player's own position) carries the player's.
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const RE::NiPoint3 position = player.data.location;
            auto request = RE::PathingRequest::Create();
            RE::BSTSmartPointer<RE::BSPathingRequest> asBase{ request };
            player.BuildRequest(asBase, position, player.GetParentCell(), nullptr, 50.0f, nullptr, false);
            const RE::BSTSmartPointer<RE::BSPathingCell> cell = request->goal.location.cell;
            if (!cell) {
                return "BuildRequest gave the player's own position no pathing cell";
            }
            ctx.note("pathing cell", className(cell.get()));
            RE::BSPathingLocation location;
            location.SetLocationAndCell(position, cell);
            if (!location.ResolveNavMeshLocation()) {
                return "no navmesh under the player: run it in an exterior (coc SanctuaryExt)";
            }
            auto* navmesh = location.GetNavMesh();
            const auto triangle = location.triangle;
            if (!navmesh || triangle == NO_TRIANGLE || triangle >= navmesh->triangles.size()) {
                return "ResolveNavMeshLocation is true without a navmesh and a triangle";
            }
            const auto& corners = navmesh->triangles[triangle].vertices;
            const RE::NiPoint3 a = navmesh->vertices[corners[0]].location;
            const RE::NiPoint3 b = navmesh->vertices[corners[1]].location;
            const RE::NiPoint3 c = navmesh->vertices[corners[2]].location;
            const float z = planeZ(location.location, a, b, c);
            if (!navmesh->IsWaterTriangle(triangle) && std::abs(location.location.z - z) > 1.0f) {
                return std::format("ResolveNavMeshLocation's z {} is off the triangle's plane {}", location.location.z, z);
            }
            RE::BSPathingLocation filtered;
            filtered.SetLocationAndCell(position, cell);
            if (!filtered.ResolveNavMeshLocation(RE::BSPathing::GetSingleton()->defaultFilter) || filtered.triangle != triangle ||
                !f4cf::common::fEqual(filtered.location.z, location.location.z, 0.01f)) {
                return "ResolveNavMeshLocation through the default filter finds another place";
            }

            const RE::NiPoint3 centre{ (a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f, (a.z + b.z + c.z) / 3.0f };
            RE::NiPoint3 exit;
            if (navmesh->FindExitEdge(triangle, centre, centre, exit) != -1) {
                return "FindExitEdge gives an edge for a segment that ends inside";
            }
            const RE::NiPoint3 away{ centre.x + 100000.0f, centre.y + 30000.0f, centre.z };
            const auto edge = navmesh->FindExitEdge(triangle, centre, away, exit);
            const RE::NiPoint3 points[3] = { a, b, c };
            if (edge < 0 || edge > 2) {
                return std::format("FindExitEdge gives edge {} for a segment that leaves", edge);
            }
            if (const auto off = distanceToSegment(exit, points[edge], points[(edge + 1) % 3]); off > 1.0f) {
                return std::format("FindExitEdge's crossing is {} off its edge {}", off, edge);
            }

            std::uint16_t openTriangle = NO_TRIANGLE;
            std::int32_t openEdge = -1;
            if (navmesh->FindClosestOpenEdgeForLocation(player.data.location, 4096.0f, &openTriangle, &openEdge, false)) {
                if (openTriangle >= navmesh->triangles.size() || openEdge < 0 || openEdge > 2 || navmesh->triangles[openTriangle].triangles[openEdge] != NO_TRIANGLE) {
                    return std::format("FindClosestOpenEdgeForLocation gives {:#x} edge {}, which has a neighbour", openTriangle, openEdge);
                }
                ctx.note("open edge", std::format("{:#x} edge {}", openTriangle, openEdge));
            } else {
                ctx.note("open edge", "none within 4096");
            }

            if (!navmesh->coverMap.empty()) {
                const auto& [key, cover] = *navmesh->coverMap.begin();
                std::uint16_t coverTriangle = NO_TRIANGLE;
                std::int32_t coverEdge = -1;
                const bool isFound = navmesh->GetEdgeForCoverEdge(cover, coverTriangle, coverEdge);
                bool isMapped = false;
                for (const auto& [otherKey, otherCover] : navmesh->coverMap) {
                    isMapped = isMapped || (otherCover == cover && otherKey >> 2 == coverTriangle);
                }
                if (isFound && !isMapped) {
                    return std::format("GetEdgeForCoverEdge({}) gives triangle {:#x}, which no coverMap key of it names", cover, coverTriangle);
                }
                ctx.note("cover", std::format("{}: found {}, {:#x} edge {} (first key {:#x})", cover, isFound, coverTriangle, coverEdge, key));
            } else {
                ctx.note("cover", "the navmesh has none");
            }
            if (navmesh->triangleToObstacleMap && !navmesh->triangleToObstacleMap->empty()) {
                const auto& [obstacleTriangle, obstacle] = *navmesh->triangleToObstacleMap->begin();
                // BSNavmeshObstacleData is only declared, so the pointer the engine fills is a raw buffer, released by hand
                alignas(RE::NiPointer<RE::BSNavmeshObstacleData>) std::byte buffer[sizeof(RE::NiPointer<RE::BSNavmeshObstacleData>)]{};
                auto& got = *reinterpret_cast<RE::NiPointer<RE::BSNavmeshObstacleData>*>(buffer);
                const bool isFound = navmesh->GetObstacleForTriangle(obstacleTriangle, got);
                auto* const gotObject = got.get();
                if (gotObject) {
                    reinterpret_cast<RE::NiRefObject*>(gotObject)->DecRefCount();
                }
                if (!isFound || gotObject != obstacle.get()) {
                    return "GetObstacleForTriangle doesn't give triangleToObstacleMap's obstacle";
                }
                ctx.note("obstacle", std::format("on {:#x}", obstacleTriangle));
            } else {
                ctx.note("obstacle", "the navmesh has none");
            }
            ctx.note("triangle", std::format("{:#x} of {}, exit edge {}", triangle, navmesh->triangles.size(), edge));
            return "";
        }
    }

    REBENCH_PROBE("R4", "extra-list-setters", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ExtraDataList's setters on a list of the probe's own: each extra by type and class, read back through its getter or CL's layout, removed; "
                           "RemoveAllDefault empties it",
        },
        [](Context& ctx) -> Step {
            auto* list = new RE::ExtraDataList();
            const auto wrong = setOnFreshList(ctx, *list);
            {
                const RE::BSAutoWriteLock lock{ list->extraRWLock };
                list->extraData.RemoveAllDefault(true);
            }
            delete list;
            return wrong.empty() ? Step::pass("each setter leaves its extra holding what was set; the getters give nothing without one") : Step::fail(wrong);
        });

    REBENCH_PROBE("R4", "extra-cell-getters", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "On the player and the cell's references: each getter agrees with the extra GetByType finds (activate list, package index, sequence, enable parent, "
                           "teleport name, room, light, input layer, dropped weapon)",
        },
        [](Context& ctx) -> Step {
            const auto wrong = getOnCell(ctx);
            return wrong.empty() ? Step::pass("the getters agree with the extras") : Step::fail(wrong);
        });

    REBENCH_PROBE("R4", "extra-inventory-stacks", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "The player's items: MakeDeepCopy gives new stacks with the counts, flags and lists of the originals; GetInstanceDataStack finds the stack of an "
                           "instance data, and -1 for a foreign one",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkStacks(ctx);
            return wrong.empty() ? Step::pass("the copies and the search agree with the stacks") : Step::fail(wrong);
        });

    REBENCH_PROBE("R4", "extra-navmesh", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 10,
            .description = "The navmesh under the player: ResolveNavMeshLocation's z on the triangle's plane, FindExitEdge's crossing on its edge, the closest open edge without a "
                           "neighbour, cover and obstacle lookups against the maps",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkNavmesh(ctx);
            return wrong.empty() ? Step::pass("the queries agree with the navmesh's own arrays") : Step::fail(wrong);
        });

    REBENCH_PROBE("R4", "extra-predict-damage", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "HitData::PredictBaseDamage of the 10mm pistol equals the healthDamage of a HitData set up the same way through the tested bindings",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            if (!pistol) {
                return Step::fail("no 10mm pistol");
            }
            const RE::BGSObjectInstanceT<RE::TESObjectWEAP> weapon{ pistol, nullptr };
            auto* ammo = pistol->weaponData.ammo;
            const float predicted = RE::HitData::PredictBaseDamage(player, player, weapon, ammo);
            RE::ScopedHitData hit;
            hit->flags.set(RE::HitData::Flag::kPredictBaseDamage);
            hit->ammo = ammo; // PredictBaseDamage sets it first: with the flag, InitializeHitData doesn't look the ammo up
            hit->InitializeHitData(player, player, weapon, RE::BGSEquipIndex{ 0 }, false);
            const float expected = hit->healthDamage;
            ctx.note("damage", std::format("predicted {}, HitData {}", predicted, expected));
            if (!(predicted > 0.0f) || std::abs(predicted - expected) > (std::max)(0.5f, expected * 0.01f)) {
                return Step::fail(std::format("PredictBaseDamage {} against the HitData's {}", predicted, expected));
            }
            return Step::pass();
        });

    REBENCH_PROBE("R4", "extra-actor-mediator", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ActorMediator's singleton by RTTI; the player's look action: DoAction only goes through when DoActionGetEvent finds an event for the same action",
        },
        [](Context& ctx) -> Step {
            auto* mediator = RE::ActorMediator::GetSingleton();
            if (className(mediator) != "ActorMediator") {
                return Step::fail(std::format("the singleton is a {}", className(mediator)));
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* action = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject<RE::BGSAction>(RE::DEFAULT_OBJECT::kActionLook);
            if (!action) {
                return Step::fail("there is no look action");
            }
            RE::ScopedActionData asked(RE::ActionInput::ACTIONPRIORITY::kTry, player, action);
            const bool hasEvent = mediator->DoActionGetEvent(*asked.get());
            RE::ScopedActionData done(RE::ActionInput::ACTIONPRIORITY::kTry, player, action);
            const bool isDone = mediator->DoAction(*done.get());
            ctx.note("look", std::format("event {}, done {}, callback {}", hasEvent, isDone, mediator->unk10 != nullptr));
            if (isDone && !hasEvent) {
                return Step::fail("DoAction goes through where DoActionGetEvent finds no event");
            }
            if (hasEvent) {
                RE::ScopedActionData run(RE::ActionInput::ACTIONPRIORITY::kTry, player, action);
                if (mediator->DoActionGetEvent(*run.get())) {
                    ctx.note("run", std::format("{}", mediator->DoActionRunEvent(*run.get())));
                }
            }
            return Step::pass();
        });
}

// ---- area havok
namespace re_bench::probe::r4_havok
{
    namespace
    {
        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        /**
         * A position motor of the probe's own (static storage, the game's vtable, not counted) cloned by the engine:
         * the copy must be a new counted hkpPositionConstraintMotor with every field the declaration names.
         */
        Step checkMotorClone(Context& ctx)
        {
            alignas(16) static std::byte storage[sizeof(RE::hkpPositionConstraintMotor)];
            std::memset(storage, 0, sizeof(storage));
            *reinterpret_cast<std::uintptr_t*>(storage) = RE::VTABLE::hkpPositionConstraintMotor[0].address();
            auto* motor = reinterpret_cast<RE::hkpPositionConstraintMotor*>(storage);
            motor->type = RE::hkpConstraintMotor::MotorType::kPosition;
            motor->minForce = -3.5f;
            motor->maxForce = 7.25f;
            motor->tau = 0.8f;
            motor->damping = 0.6f;
            motor->proportionalRecoveryVelocity = 2.5f;
            motor->constantRecoveryVelocity = 1.5f;
            ctx.note("motor class", className(motor));

            auto* copy = static_cast<RE::hkpPositionConstraintMotor*>(motor->Clone());
            if (!copy || copy == motor) {
                return Step::fail("Clone gave no new motor");
            }
            const auto copyClass = className(copy);
            ctx.note("clone",
                std::format("{} refs {} type {} force {:.2f}..{:.2f} tau {:.2f} damping {:.2f} recovery {:.2f} {:.2f}",
                    copyClass,
                    copy->GetReferenceCount(),
                    static_cast<int>(copy->type.get()),
                    copy->minForce,
                    copy->maxForce,
                    copy->tau,
                    copy->damping,
                    copy->proportionalRecoveryVelocity,
                    copy->constantRecoveryVelocity));
            const bool same = copy->type == RE::hkpConstraintMotor::MotorType::kPosition && common::fEqual(copy->minForce, -3.5f) && common::fEqual(copy->maxForce, 7.25f) &&
                              common::fEqual(copy->tau, 0.8f) && common::fEqual(copy->damping, 0.6f) && common::fEqual(copy->proportionalRecoveryVelocity, 2.5f) &&
                              common::fEqual(copy->constantRecoveryVelocity, 1.5f);
            const bool counted = copy->GetReferenceCount() == 1;
            copy->RemoveReference();
            if (copyClass != "hkpPositionConstraintMotor") {
                return Step::fail("the clone is a " + copyClass);
            }
            if (!counted) {
                return Step::fail("the clone isn't counted once");
            }
            return same ? Step::pass() : Step::fail("the clone's fields differ from the motor's");
        }

        /**
         * The player's world's task queue (its inline EmptyTask sits right after the critical section) and the clip
         * loader singleton, which the player's animation graph made.
         */
        Step checkWorldObjects(Context& ctx)
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!world) {
                return Step::fail("the player's cell has no world");
            }
            auto* queue = world->taskQueue.get();
            const auto queueClass = className(queue);
            const auto taskClass = queue ? className(reinterpret_cast<const std::byte*>(queue) + offsetof(RE::hkTaskQueue, emptyTask)) : "null";
            ctx.note("task queue", std::format("{} with {} at +B0", queueClass, taskClass));

            auto* loader = RE::AnimationFileManagerSingleton::GetSingleton();
            const auto loaderClass = className(loader);
            ctx.note("clip loader", loaderClass);

            if (queueClass != "hkTaskQueue") {
                return Step::fail("bhkWorld::taskQueue is a " + queueClass);
            }
            if (taskClass != "hkTaskQueue::EmptyTask") {
                return Step::fail("the task queue's +B0 is a " + taskClass);
            }
            if (loaderClass != "AnimationFileManagerSingleton") {
                return Step::fail("the clip loader singleton is a " + loaderClass);
            }
            return Step::pass();
        }
    }

    // The engine's clone of a position motor copies every field the declaration names
    REBENCH_PROBE("R4", "havok-motor-clone", Safety::Safe,
        {
            .kind = Kind::Call,
            .description =
                "hkpPositionConstraintMotor::Clone of a motor with the game's vtable gives a counted copy with its type, force limits, tau, damping and recovery velocities",
        },
        [](Context& ctx) -> Step {
            return checkMotorClone(ctx);
        });

    // The world's task queue and the clip loader singleton are what their declarations say
    REBENCH_PROBE("R4", "havok-world-objects", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .description = "bhkWorld::taskQueue is an hkTaskQueue with its EmptyTask at +B0; AnimationFileManagerSingleton::GetSingleton is the game's clip loader",
        },
        [](Context& ctx) -> Step {
            return checkWorldObjects(ctx);
        });
}

// ---- area misc
namespace re_bench::probe::r4_misc
{
    namespace
    {
        std::string classOf(const void* a_object)
        {
            const auto rtti = re::rttiName(a_object);
            return rtti ? rtti->name : "unknown";
        }

        /**
         * Entry::Create makes the entry its type asks for (RTTI, the virtual GetType, the palette's defaults), with the
         * template id; null for a type past kTexture.
         */
        std::optional<std::string> checkCreate(Context& ctx, RE::BGSCharacterTint::Entry*& a_mask, RE::BGSCharacterTint::Entry*& a_palette)
        {
            using namespace RE::BGSCharacterTint;
            a_mask = Entry::Create(kMask, 5);
            a_palette = Entry::Create(kPalette, 6);
            auto* none = Entry::Create(kUnknown, 7);
            ctx.note("created", std::format("{}, {}", classOf(a_mask), classOf(a_palette)));
            if (none) {
                return "Create made an entry for an unknown type";
            }
            if (!a_mask || classOf(a_mask) != "BGSCharacterTint::MaskEntry" || a_mask->GetType() != kMask || a_mask->idLink != 5) {
                return "the mask entry isn't a MaskEntry of template 5";
            }
            if (!a_palette || classOf(a_palette) != "BGSCharacterTint::PaletteEntry" || a_palette->GetType() != kPalette || a_palette->idLink != 6) {
                return "the palette entry isn't a PaletteEntry of template 6";
            }
            const auto* palette = static_cast<const PaletteEntry*>(a_palette);
            if (palette->tintingColor != 0xFFFFFFFF || palette->swatchID != 0xFFFF) {
                return std::format("the palette entry's defaults are {:X} / {:X}", palette->tintingColor, palette->swatchID);
            }
            return std::nullopt;
        }

        /**
         * CopyFrom gives a list of new entries of the same classes and templates; Clear empties a list.
         */
        std::optional<std::string> checkCopyClear(RE::BGSCharacterTint::Entry* a_mask, RE::BGSCharacterTint::Entry* a_palette)
        {
            RE::BGSCharacterTint::Entries source;
            source.entriesA.push_back(a_mask);
            source.entriesA.push_back(a_palette);
            RE::BGSCharacterTint::Entries copy;
            copy.CopyFrom(source);
            std::optional<std::string> error;
            if (copy.entriesA.size() != 2) {
                error = std::format("the copy has {} entries", copy.entriesA.size());
            } else {
                for (std::uint32_t i = 0; i < 2 && !error; ++i) {
                    const auto* original = source.entriesA[i];
                    const auto* copied = copy.entriesA[i];
                    if (!copied || copied == original || classOf(copied) != classOf(original) || copied->idLink != original->idLink) {
                        error = std::format("copy entry {} isn't a new entry like the original", i);
                    }
                }
            }
            copy.Clear();
            if (!error && !copy.entriesA.empty()) {
                error = "Clear left entries in the copy";
            }
            source.Clear();
            if (!error && !source.entriesA.empty()) {
                error = "Clear left entries in the source";
            }
            return error;
        }

        /**
         * QUsingGamepad against IsGamepadConnected (VR: with unk46 both ways); OtherEventEnabled against the cached and forced flags.
         */
        std::optional<std::string> checkInput(Context& ctx)
        {
            auto* devices = RE::BSInputDeviceManager::GetSingleton();
            if (!devices) {
                return std::string("no input device manager");
            }
            const bool usingGamepad = devices->QUsingGamepad();
            ctx.note("QUsingGamepad", usingGamepad ? "true" : "false");
            if (usingGamepad != devices->IsGamepadConnected()) {
                return std::string("QUsingGamepad disagrees with IsGamepadConnected");
            }
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
            // both again with the other value of the byte that switches the gamepad off
            const bool saved = devices->unk46;
            devices->unk46 = !saved;
            const bool usingOther = devices->QUsingGamepad();
            const bool own = devices->IsGamepadConnected();
            devices->unk46 = saved;
            ctx.note("with unk46 the other way", std::format("unk46 {} -> {}: {} / {}", saved, !saved, usingOther, own));
            if (usingOther != own) {
                return std::string("QUsingGamepad disagrees with IsGamepadConnected once unk46 is the other way");
            }
#endif
            auto* enable = RE::BSInputEnableManager::GetSingleton();
            if (!enable) {
                return std::string("no input enable manager");
            }
            std::string flags;
            for (std::uint32_t bit = 0; bit <= 10; ++bit) {
                const auto flag = static_cast<RE::OEFlag>(1u << bit);
                const bool engine = enable->OtherEventEnabled(flag);
                const auto cached = enable->cachedOtherInputEventsFlags.underlying();
                const auto forced = enable->forceOtherInputEventsFlags.underlying();
                const bool members = (forced & (1u << bit)) != 0 || (cached & (1u << bit)) != 0;
                flags += engine ? '1' : '0';
                if (engine != members) {
                    ctx.note("flags", flags);
                    return std::string(std::format("OtherEventEnabled(bit {}) disagrees with the cached / forced flags", bit));
                }
            }
            ctx.note("flags", flags);
            return std::nullopt;
        }

        /**
         * One other-event bit, cleared in the cached flags under CL's cacheLock: the engine's OtherEventEnabled turns false,
         * true once CL's ForceOtherEventEnabled forces it, false again when it unforces; the cached flags are restored.
         */
        std::optional<std::string> checkInputForce(Context& ctx)
        {
            auto* enable = RE::BSInputEnableManager::GetSingleton();
            if (!enable) {
                return std::string("no input enable manager");
            }
            constexpr auto flag = static_cast<RE::OEFlag>(1u << 1);
            std::uint32_t saved = 0;
            {
                RE::BSAutoLock locker(enable->cacheLock);
                saved = enable->cachedOtherInputEventsFlags.underlying();
                enable->cachedOtherInputEventsFlags.reset(flag);
            }
            const bool cleared = enable->OtherEventEnabled(flag);
            enable->ForceOtherEventEnabled(flag, true);
            const bool forced = enable->OtherEventEnabled(flag);
            enable->ForceOtherEventEnabled(flag, false);
            const bool unforced = enable->OtherEventEnabled(flag);
            {
                RE::BSAutoLock locker(enable->cacheLock);
                enable->cachedOtherInputEventsFlags = static_cast<RE::OEFlag>(saved);
            }
            ctx.note("bit 1", std::format("cleared {}, forced {}, unforced {}; cached {:08X}", cleared, forced, unforced, saved));
            if (cleared || !forced || unforced) {
                return std::string("OtherEventEnabled doesn't follow CL's cached and forced flags");
            }
            return std::nullopt;
        }

        /**
         * With the LooksMenu open: the current chargen editor's target actor and NPC by RTTI.
         */
        Step checkChargen(Context& a_ctx)
        {
            const auto* editor = RE::BGSChargenUtils::GetCurrent();
            if (!editor) {
                return Step::fail("no current editor with a LooksMenu open");
            }
            const auto actor = classOf(editor->targetActor);
            const auto npc = classOf(editor->targetNPC);
            a_ctx.note("target", std::format("{} / {}", actor, npc));
            if (actor != "PlayerCharacter" && actor != "Actor") {
                return Step::fail("targetActor isn't an actor");
            }
            if (npc != "TESNPC") {
                return Step::fail("targetNPC isn't a TESNPC");
            }
            return Step::pass("the current editor edits an actor and its NPC");
        }

        /**
         * The ViewCasterUpdateEvent source (and VR's primary pick source) by RTTI; the value's size by where the caster's
         * has-value flag is, through GetViewCasterDataRef.
         */
        std::optional<std::string> checkCasterEvents(Context& ctx)
        {
            const auto* source = RE::ViewCasterUpdateEvent::GetEventSource();
            const auto name = classOf(source);
            ctx.note("ViewCasterUpdateEvent source", name);
            if (name.starts_with("RE::") || name.find("EventSource") == std::string::npos || name.find("ViewCasterUpdateEvent") == std::string::npos ||
                name.find("BSTValueRequestEvent") != std::string::npos) {
                return std::string("the source isn't BSTGlobalEvent::EventSource<ViewCasterUpdateEvent>");
            }
            auto* caster = RE::ViewCaster::GetSingleton();
            if (!caster) {
                return std::string("no view caster");
            }
            const auto* valueSource = reinterpret_cast<const std::byte*>(caster->updateEventSource);
            const auto& optional = *reinterpret_cast<const RE::BSTOptional<RE::ViewCasterUpdateData>*>(valueSource + 8);
            const auto* ref = std::addressof(caster->GetViewCasterDataRef());
            const bool inside = reinterpret_cast<const std::byte*>(ref) >= valueSource && reinterpret_cast<const std::byte*>(ref) < valueSource + sizeof(caster->updateEventSource);
            ctx.note("value", optional.has_value() ? "set" : "none");
            if (optional.has_value() ? ref != std::addressof(optional.value().data) : inside) {
                return std::string("GetViewCasterDataRef disagrees with the has-value flag ViewCasterUpdateData's size points at");
            }
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
            const auto* pick = RE::PrimaryPlayerActivatePickRefEvent::GetEventSource();
            const auto pickName = classOf(pick);
            ctx.note("PrimaryPlayerActivatePickRefEvent source", pickName);
            if (pickName.starts_with("RE::") || pickName.find("EventSource") == std::string::npos || pickName.find("PrimaryPlayerActivatePickRefEvent") == std::string::npos ||
                pickName.find("BSTValueRequestEvent") != std::string::npos) {
                return std::string("the source isn't BSTGlobalEvent::EventSource<PrimaryPlayerActivatePickRefEvent>");
            }
#endif
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R4", "misc-tints", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BGSCharacterTint::Entry::Create makes the entry of its type and template; Entries::CopyFrom copies into new entries, Clear empties",
        },
        [](Context& ctx) -> Step {
            RE::BGSCharacterTint::Entry* mask = nullptr;
            RE::BGSCharacterTint::Entry* palette = nullptr;
            if (const auto error = checkCreate(ctx, mask, palette)) {
                return Step::fail(*error);
            }
            if (const auto error = checkCopyClear(mask, palette)) {
                return Step::fail(*error);
            }
            return Step::pass("Create, CopyFrom and Clear do what they say");
        });

    // Opens the character editor on the player (slm player), where the current chargen editor edits an actor and its
    // NPC (RTTI), and closes it again
    REBENCH_PROBE("R4", "misc-chargen", Safety::Mutating,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 10,
            .description = "BGSChargenUtils::GetCurrent() with a LooksMenu open on the player: its targetActor is an actor and targetNPC a TESNPC (RTTI)",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = "LooksMenu",
                    .open = [](Context&) -> std::optional<std::string> {
                        RE::Console::ExecuteCommand("slm player");
                        return std::nullopt;
                    },
                    .check = checkChargen });
        });

    // The player camera's first person state is a FirstPersonState (RTTI) of its camera, with its id
    REBENCH_PROBE("R4", "misc-firstperson", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "PlayerCamera::GetState<FirstPersonState>() is a FirstPersonState (RTTI) of the player camera, id kFirstPerson",
        },
        [](Context& ctx) -> Step {
            auto* camera = RE::PlayerCamera::GetSingleton();
            const auto state = camera ? camera->GetState<RE::FirstPersonState>() : nullptr;
            if (!state) {
                return Step::fail("no first person state");
            }
            ctx.note("class", classOf(state.get()));
            if (classOf(state.get()) != "FirstPersonState") {
                return Step::fail("the state isn't a FirstPersonState");
            }
            if (state->id != RE::CameraStates::kFirstPerson || state->camera != camera) {
                return Step::fail("its id or camera is another");
            }
            return Step::pass("the first person state is a FirstPersonState of the player camera");
        });

    // QUsingGamepad agrees with the device list (and, on VR, unk46); OtherEventEnabled with the cached and forced flags
    REBENCH_PROBE("R4", "misc-input", Safety::Mutating,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description =
                "BSInputDeviceManager::QUsingGamepad agrees with IsGamepadConnected (VR: with unk46 both ways); BSInputEnableManager::OtherEventEnabled with the cached and forced "
                "flags, flag by flag",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkInput(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("both agree with the members they read");
        });

    // BSInputEnableManager's cached and forced other-event flags where the engine reads them, through CL's setter
    REBENCH_PROBE("R4", "misc-input-force", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BSInputEnableManager: a cached other-event bit cleared under cacheLock turns OtherEventEnabled false; ForceOtherEventEnabled turns it "
                           "true and back; the cached flags restored",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkInputForce(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("the engine reads CL's cached (0x11C) and forced (0x124) flags");
        });

    // The global ViewCasterUpdateEvent source is the engine's (RTTI); the look caster's value source keeps its
    // has-value flag where ViewCasterUpdateData's size puts it: GetViewCasterDataRef gives the value when it is set,
    // the engine's default otherwise. On VR, the primary wand's pick event source is the engine's too.
    REBENCH_PROBE("R4", "misc-caster-events", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ViewCasterUpdateEvent::GetEventSource() is the engine's (RTTI); its value's size matches where the caster keeps the has-value flag; VR: "
                           "PrimaryPlayerActivatePickRefEvent's source too",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkCasterEvents(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("the event sources are the engine's; the value's size fits the caster");
        });
}
