// Slice S29: files and core systems: plugin files read through their thread-safe copies, the save buffers, BSResource
// lookups and streams, the random generator, scrap heaps, and the load-time hook targets FO4-CommonLib exposes.

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <numbers>
#include <thread>

namespace re_bench::probe
{
    namespace
    {
        constexpr RE::TESFormID PLAYER_BASE = 0x7;
        constexpr std::uint32_t TES4 = 0x34534554; // 'TES4'
        constexpr std::uint32_t NPC_ = 0x5F43504E; // 'NPC_'
        constexpr std::uint32_t EDID = 0x44494445; // 'EDID'
        constexpr std::uint32_t CELL = 0x4C4C4543; // 'CELL'
        constexpr const char* TEXT_FILE = "Interface/fontconfig.txt";

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        /**
         * Whether the code at a_function has a call or jump (E8, E9 or a 0F 8x conditional jump) to a_target within
         * a_bytes: how a hook target's ID is checked without calling it.
         */
        bool reaches(const std::uintptr_t a_function, const std::uintptr_t a_target, const std::size_t a_bytes = 0x300)
        {
            if (!a_function || !a_target) {
                return false;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_function);
            for (std::size_t i = 0; i + 6 <= a_bytes; ++i) {
                std::int32_t rel = 0;
                if (code[i] == 0xE8 || code[i] == 0xE9) {
                    std::memcpy(&rel, code + i + 1, 4);
                    if (a_function + i + 5 + rel == a_target) {
                        return true;
                    }
                } else if (code[i] == 0x0F && (code[i + 1] & 0xF0) == 0x80) {
                    std::memcpy(&rel, code + i + 2, 4);
                    if (a_function + i + 6 + rel == a_target) {
                        return true;
                    }
                }
            }
            return false;
        }

        /**
         * The module that replaced the function at a_function when it starts with a jump out of the game's code (mov rax,
         * imm64 / jmp rax; jmp rel32; jmp [rip]), as Buffout 4 does to the scrap heap; empty when it doesn't.
         */
        std::string replacedBy(const std::uintptr_t a_function)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_function);
            std::uintptr_t target = 0;
            if (code[0] == 0x48 && code[1] == 0xB8 && code[10] == 0xFF && code[11] == 0xE0) {
                std::memcpy(&target, code + 2, sizeof(target));
            } else if (code[0] == 0xE9) {
                std::int32_t rel = 0;
                std::memcpy(&rel, code + 1, sizeof(rel));
                target = a_function + 5 + rel;
            } else if (code[0] == 0xFF && code[1] == 0x25) {
                std::int32_t rel = 0;
                std::memcpy(&rel, code + 2, sizeof(rel));
                std::memcpy(&target, reinterpret_cast<const void*>(a_function + 6 + rel), sizeof(target));
            } else {
                return {};
            }
            const auto text = REL::Module::get().segment(REL::Segment::text);
            if (target >= text.address() && target < text.address() + text.size()) {
                return {};
            }
            REX::W32::MEMORY_BASIC_INFORMATION memory{};
            char name[260]{};
            if (REX::W32::VirtualQuery(reinterpret_cast<const void*>(target), &memory, sizeof(memory)) && memory.allocationBase &&
                REX::W32::GetModuleFileNameA(static_cast<REX::W32::HMODULE>(memory.allocationBase), name, sizeof(name))) {
                return std::filesystem::path{ name }.filename().string();
            }
            return std::format("{:X}", target);
        }

        // What the worker thread found in its copy of Fallout4.esm.
        struct PluginRead
        {
            RE::TESFile* copy = nullptr;
            std::uint32_t threadID = 0;
            std::string error;
            std::string notes;
        };

        /**
         * On a thread of its own (as the engine's loaders do): takes the thread's copy of a_file and reads through it
         * the header record, the player's NPC record and its editor ID, and the current interior cell's record.
         */
        void readPlugin(RE::TESFile* a_file, RE::TESObjectCELL* a_cell, PluginRead& a_out)
        {
            a_out.threadID = REX::W32::GetCurrentThreadId();
            auto* copy = a_file->GetThreadSafeFile(0x10000);
            a_out.copy = copy;
            if (!copy || copy == a_file) {
                a_out.error = "GetThreadSafeFile gave a worker thread no copy of its own";
                return;
            }
            if (copy->threadSafeParent != a_file || std::strcmp(copy->filename, a_file->filename) != 0) {
                a_out.error = std::format("the copy's parent or name differ: {}", copy->filename);
                return;
            }
            if (!copy->SetOffset(0) || copy->currentform.form != TES4) {
                a_out.error = std::format("SetOffset(0) read {:08X}, not TES4", copy->currentform.form);
                return;
            }
            if (copy->GetTESForm() != static_cast<std::uint32_t>(RE::ENUM_FORM_ID::kTES4)) {
                a_out.error = std::format("GetTESForm of the header is {}", copy->GetTESForm());
                return;
            }
            auto* player = RE::TESForm::GetFormByID(PLAYER_BASE);
            if (!copy->FindForm(player) || copy->currentform.formID != PLAYER_BASE || copy->currentform.form != NPC_) {
                a_out.error = std::format("FindForm(player) is at {:08X} {:08X}", copy->currentform.formID, copy->currentform.form);
                return;
            }
            if (copy->GetTESForm() != static_cast<std::uint32_t>(RE::ENUM_FORM_ID::kNPC_)) {
                a_out.error = std::format("GetTESForm of the player's record is {}", copy->GetTESForm());
                return;
            }
            if (!copy->ReadChunkHeader() || copy->currentchunkID.underlying() != static_cast<std::int32_t>(EDID)) {
                a_out.error = std::format("the player's first chunk is {:08X}", copy->currentchunkID.underlying());
                return;
            }
            RE::BSFixedString editorID;
            if (!copy->GetChunkString(editorID) || _stricmp(editorID.c_str(), "Player") != 0) {
                a_out.error = std::format("the player's EDID reads '{}'", editorID.c_str());
                return;
            }
            a_out.notes = "header, player NPC_ and EDID read";
            if (a_cell && a_cell->IsInterior()) {
                const auto offset = a_file->GetInteriorOffsetForCell(a_cell);
                if (offset) {
                    if (!copy->SetOffset(offset) || copy->currentform.form != CELL || copy->currentform.formID != a_cell->GetFormID()) {
                        a_out.error = std::format("the cell's offset {:X} reads {:08X} {:08X}", offset, copy->currentform.form, copy->currentform.formID);
                        return;
                    }
                    a_out.notes += std::format("; cell {:08X} at {:X}", a_cell->GetFormID(), offset);
                } else {
                    a_out.notes += "; the cell has no offset in Fallout4.esm";
                }
            }
            // the copy's own BSFile: its size three ways against the file's directory entry
            auto* file = copy->file;
            if (!file) {
                a_out.error = "the copy has no open file";
                return;
            }
            std::uint64_t systemSize = 0;
            const auto error = file->systemFile.DoGetSize(systemSize);
            const auto size = copy->fileInfo.fileSize;
            if (error != 0 || systemSize != size || file->GetFileSize() != size || file->GetSize() != size || !file->Exist()) {
                a_out.error = std::format("sizes: directory {}, DoGetSize {} (error {}), GetFileSize {}, GetSize {}, Exist {}",
                    size,
                    systemSize,
                    error,
                    file->GetFileSize(),
                    file->GetSize(),
                    file->Exist());
                return;
            }
            a_out.notes += std::format("; {} bytes", size);
        }
    }

    // Fallout4.esm read through a worker thread's copy: GetThreadSafeFile (and GetThreadSafeFileForThread under it),
    // SetOffset/FindForm/ReadChunkHeader/GetChunkString/GetTESForm against the file format (TES4 first, the player's
    // EDID "Player") and the current interior cell's offset, and the copy's BSFile sizes against the directory entry.
    REBENCH_PROBE("S29", "plugin-file-read", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESFile::GetThreadSafeFile/GetThreadSafeFileForThread/SetOffset/FindForm/GetTESForm/ReadChunkHeader/GetChunkString/"
                           "GetInteriorOffsetForCell/IsMaster, BSFile::GetSize/Exist, NiFile::GetFileSize, BSSystemFile::DoGetSize",
        },
        [](Context& ctx) -> Step {
            auto* file = const_cast<RE::TESFile*>(RE::TESDataHandler::GetSingleton()->LookupModByName("Fallout4.esm"));
            if (!file) {
                return Step::fail("Fallout4.esm isn't loaded");
            }
            if (!file->IsMaster()) {
                return Step::fail("Fallout4.esm isn't a master");
            }
            ctx.note("open before", file->IsOpen() ? "yes" : "no");
            if (file->GetThreadSafeFile(0x10000) != file) {
                return Step::fail("on the main thread GetThreadSafeFile isn't the file itself");
            }
            PluginRead read;
            auto* cell = RE::PlayerCharacter::GetSingleton()->parentCell;
            std::thread worker([&] {
                readPlugin(file, cell, read);
            });
            worker.join();
            if (!read.error.empty()) {
                return Step::fail(read.error);
            }
            if (file->GetThreadSafeFileForThread(read.threadID, 0x10000) != read.copy) {
                return Step::fail("GetThreadSafeFileForThread doesn't give the worker's copy back");
            }
            ctx.note("read", read.notes);
            return Step::pass("Fallout4.esm read through a worker's copy");
        });

    // The save buffers round trip in memory: engine-made buffers (their IDs), SaveString/SaveVariableSizedValue/SaveFormID
    // against the save format's bytes (a 2-byte length; the value << 2 | 1 for 300), then the load buffer reads them back.
    REBENCH_PROBE("S29", "save-buffers", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSSaveGameBuffer ctor/dtor/SaveString/SaveVariableSizedValue/SaveFormID (both)/ExpandBuffer, BGSLoadGameBuffer ctor/dtor/"
                           "LoadStringA (both)/LoadFormID, BGSSaveLoadManager::GetMajorVersion/GetMinorVersion/GetVersionInfo/IsSavingAllowed/"
                           "IsLoadingAllowed/HasSaveGames",
        },
        [](Context& ctx) -> Step {
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (!manager || manager->simulatedMode) {
                return Step::fail("no save manager, or it only measures (simulatedMode)");
            }
            char version[256]{};
            manager->GetVersionInfo(version, sizeof(version));
            const auto major = RE::BGSSaveLoadManager::GetMajorVersion();
            const auto minor = RE::BGSSaveLoadManager::GetMinorVersion();
            ctx.note("versions", std::format("{}.{}: '{}'", major, minor, version));
            if (!std::strstr(version, std::to_string(minor).c_str())) {
                return Step::fail("the version line has no minor version");
            }
            ctx.note("allowed", std::format("saving {}, loading {}, saves {}", manager->IsSavingAllowed(), manager->IsLoadingAllowed(), RE::BGSSaveLoadManager::HasSaveGames()));

            alignas(8) std::byte saveStorage[sizeof(RE::BGSSaveGameBuffer)]{};
            alignas(8) std::byte loadStorage[sizeof(RE::BGSLoadGameBuffer)]{};
            static REL::Relocation<void* (*)(void*)> saveCtor{ RE::BGSSaveGameBuffer::ConstructorID };
            static REL::Relocation<void (*)(void*)> saveDtor{ RE::BGSSaveGameBuffer::DestructorID };
            static REL::Relocation<void* (*)(void*)> loadCtor{ RE::BGSLoadGameBuffer::ConstructorID };
            static REL::Relocation<void (*)(void*)> loadDtor{ RE::BGSLoadGameBuffer::DestructorID };
            auto* save = static_cast<RE::BGSSaveGameBuffer*>(saveCtor(saveStorage));
            auto* load = static_cast<RE::BGSLoadGameBuffer*>(loadCtor(loadStorage));
            std::string failure;
            if (className(save) != "BGSSaveGameBuffer" || className(load) != "BGSLoadGameBuffer") {
                failure = std::format("the constructors made {} and {}", className(save), className(load));
            }
            auto* player = RE::TESForm::GetFormByID(PLAYER_BASE);
            if (failure.empty()) {
                save->ExpandBuffer(64);
                save->SaveString("S29probe");
                const auto* bytes = static_cast<const std::uint8_t*>(save->buffer);
                if (save->bufferPosition != 10 || bytes[0] != 8 || bytes[1] != 0 || std::memcmp(bytes + 2, "S29probe", 8) != 0) {
                    failure = std::format("SaveString wrote {} bytes", save->bufferPosition);
                }
            }
            if (failure.empty()) {
                save->SaveVariableSizedValue(300);
                const auto* bytes = static_cast<const std::uint8_t*>(save->buffer) + 10;
                if (save->bufferPosition != 12 || bytes[0] != 0xB1 || bytes[1] != 0x04) {
                    failure = std::format("SaveVariableSizedValue(300) wrote {:02X} {:02X}", bytes[0], bytes[1]);
                }
            }
            if (failure.empty()) {
                save->SaveFormID(player);
                save->SaveFormID(PLAYER_BASE);
                save->SaveString("Second");
                if (save->bufferPosition != 12 + 3 + 3 + 8) {
                    failure = std::format("SaveFormID and SaveString wrote to {}", save->bufferPosition);
                }
            }
            if (failure.empty()) {
                load->buffer = save->buffer;
                load->bufferSize = save->bufferPosition;
                load->bufferPosition = 0;
                char text[64]{};
                std::uint16_t value = 0;
                std::uint32_t formID = 0;
                RE::BSFixedString second;
                static_cast<void>(load->LoadStringA(text));
                load->LoadDataEndian(&value, 2, 2);
                const bool lost = load->LoadFormID(formID); // true only for an ID whose plugin is gone
                std::uint32_t formID2 = 0;
                const bool lost2 = load->LoadFormID(formID2);
                load->LoadStringA(second);
                if (std::strcmp(text, "S29probe") != 0 || value != 0x4B1 || lost || formID != PLAYER_BASE || lost2 || formID2 != PLAYER_BASE || second != "Second" ||
                    load->bufferPosition != load->bufferSize) {
                    failure =
                        std::format("read back '{}', {:X}, {:08X} ({}), '{}', at {} of {}", text, value, formID, lost, second.c_str(), load->bufferPosition, load->bufferSize);
                }
                load->buffer = nullptr; // the save buffer's: its own destructor frees it
                load->bufferSize = 0;
            }
            loadDtor(load);
            saveDtor(save);
            return failure.empty() ? Step::pass("the save buffer's bytes match the format and read back") : Step::fail(failure);
        });

    // A vanilla text file found and read two ways: BSResource::Exists/GetInfoAndLocation/GetStream (the archive index by
    // ID) and BSResourceNiBinaryStream::GetLine against the stream's raw bytes.
    REBENCH_PROBE("S29", "resource-files", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "BSResource::Exists/GetInfoAndLocation/GetStream, BSResourceNiBinaryStream::GetLine",
        },
        [](Context& ctx) -> Step {
            if (!RE::BSResource::Exists(TEXT_FILE) || RE::BSResource::Exists("Interface/s29-no-such-file.txt")) {
                return Step::fail("Exists answers wrong for fontconfig.txt or a missing file");
            }
            // GetInfoAndLocation searches the location tree only: the bench's own DLL is a loose file, its size known on disk
            const std::string loose = std::format("F4SE/Plugins/{}.dll", REL::Module::IsVR() ? "REBenchFO4VR" : "REBenchFO4");
            RE::BSResource::Info looseInfo{};
            RE::BSResource::Location* location = nullptr;
            const auto looseError = RE::BSResource::GetInfoAndLocation(loose.c_str(), looseInfo, location);
            std::error_code diskError;
            const auto diskSize = std::filesystem::file_size("Data/" + loose, diskError);
            ctx.note("loose file", std::format("{}: error {}, {} bytes, {} on disk", loose, std::to_underlying(looseError), looseInfo.fileSize, diskError ? 0 : diskSize));
            if (looseError != RE::BSResource::ErrorCode::kNone || !location || diskError || looseInfo.fileSize != diskSize || !RE::BSResource::Exists(loose.c_str())) {
                return Step::fail("GetInfoAndLocation or Exists didn't find the bench's DLL at its size on disk");
            }
            RE::BSResource::Info info{};
            const auto archivedInfo = RE::BSResource::GetInfoAndLocation(TEXT_FILE, info, location);
            ctx.note("fontconfig.txt by GetInfoAndLocation", std::format("error {}, {} bytes", std::to_underlying(archivedInfo), info.fileSize));
            RE::BSResource::ID id{};
            id.GenerateFromPath(TEXT_FILE);
            RE::BSTSmartPointer<RE::BSResource::Stream> archived;
            const auto archivedError = RE::BSResource::GetStream(id, archived);
            ctx.note("in an archive", archivedError == RE::BSResource::ErrorCode::kNone && archived ? "yes" : "no");

            // the raw bytes straight from the stream a second BSResourceNiBinaryStream opened, past its buffering
            RE::BSResourceNiBinaryStream raw(TEXT_FILE);
            if (!raw.good()) {
                return Step::fail("BSResourceNiBinaryStream opened no fontconfig.txt");
            }
            char bytes[512]{};
            std::uint64_t read = 0;
            raw.stream->DoRead(bytes, sizeof(bytes) - 1, read);
            std::string expected(bytes, static_cast<std::size_t>(read));
            expected = expected.substr(0, expected.find('\n'));
            while (!expected.empty() && expected.back() == '\r') {
                expected.pop_back();
            }

            RE::BSResourceNiBinaryStream stream(TEXT_FILE);
            char line[512]{};
            const auto length = stream.GetLine(line, sizeof(line), '\n');
            std::string got(line);
            while (!got.empty() && got.back() == '\r') {
                got.pop_back();
            }
            ctx.note("first line", std::format("'{}' ({} read, {} bytes in the file)", got, length, info.fileSize));
            if (got != expected) {
                return Step::fail(std::format("GetLine read '{}', the stream starts '{}'", got, expected));
            }
            return Step::pass("fontconfig.txt found and its first line read alike");
        });

    // The random generator's ranges over 2000 draws each, a scrap heap made by the engine's constructor (its sizes rounded,
    // its RTTI, an allocation inside it, Clean), and the read-write lock's writer test.
    REBENCH_PROBE("S29", "random-memory-locks", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BSRandom::FloatTwoPi/FloatNeg1To1/FloatNegPiToPi/UnsignedInt()/UnsignedInt(max)/Int(), ScrapHeap's constructor/Clean, BSReadWriteLock::IsWritingThread",
        },
        [](Context& ctx) -> Step {
            constexpr float pi = std::numbers::pi_v<float>;
            float lows[3]{ 10.0f, 10.0f, 10.0f };
            float highs[3]{ -10.0f, -10.0f, -10.0f };
            for (int i = 0; i < 2000; ++i) {
                const float values[3]{ RE::BSRandom::FloatTwoPi(), RE::BSRandom::FloatNeg1To1(), RE::BSRandom::FloatNegPiToPi() };
                for (int k = 0; k < 3; ++k) {
                    lows[k] = (std::min)(lows[k], values[k]);
                    highs[k] = (std::max)(highs[k], values[k]);
                }
            }
            ctx.note("ranges", std::format("[{:.3f}, {:.3f}] [{:.3f}, {:.3f}] [{:.3f}, {:.3f}]", lows[0], highs[0], lows[1], highs[1], lows[2], highs[2]));
            if (lows[0] < 0.0f || highs[0] > 2.0f * pi || highs[0] < 1.8f * pi || lows[1] < -1.0f || highs[1] > 1.0f || lows[1] > -0.9f || highs[1] < 0.9f || lows[2] < -pi ||
                highs[2] > pi || lows[2] > -0.9f * pi || highs[2] < 0.9f * pi) {
                return Step::fail("a random value outside its range, or the range not covered");
            }

            // the integer overloads: UnsignedInt(max) stays below max and covers it; UnsignedInt() and Int() vary
            std::uint32_t lowBounded = 100;
            std::uint32_t highBounded = 0;
            std::uint32_t firstUnsigned = RE::BSRandom::UnsignedInt();
            std::int32_t firstInt = RE::BSRandom::Int();
            bool unsignedVaries = false;
            bool intVaries = false;
            for (int i = 0; i < 2000; ++i) {
                const auto bounded = RE::BSRandom::UnsignedInt(10u);
                lowBounded = (std::min)(lowBounded, bounded);
                highBounded = (std::max)(highBounded, bounded);
                unsignedVaries = unsignedVaries || RE::BSRandom::UnsignedInt() != firstUnsigned;
                intVaries = intVaries || RE::BSRandom::Int() != firstInt;
            }
            ctx.note("integers", std::format("UnsignedInt(10) in [{}, {}], UnsignedInt() varies {}, Int() varies {}", lowBounded, highBounded, unsignedVaries, intVaries));
            if (lowBounded != 0 || highBounded != 9 || !unsignedVaries || !intVaries) {
                return Step::fail("an integer overload outside its range, or not random");
            }

            static REL::Relocation<std::uintptr_t> scrapHeapCtor{ REL::RelocationID(48809, 2267981) };
            if (const auto owner = replacedBy(scrapHeapCtor.address()); !owner.empty()) {
                // the scrap heap is another plugin's: its constructor leaves the engine's fields alone, Clean may be a ret
                RE::ScrapHeap heap(0x123456, 0x1000);
                void* block = heap.Allocate(0x40, 8);
                ctx.note("scrap heap", std::format("the constructor is replaced by {}: made a {}, allocated {}", owner, className(&heap), block ? "yes" : "no"));
                if (block) {
                    heap.Deallocate(block);
                }
            } else {
                RE::ScrapHeap heap(0x123456, 0x1000);
                if (className(&heap) != "ScrapHeap" || heap.reserveSize != 0x130000 || heap.minCommit != 0x10000 || !heap.baseAddress) {
                    return Step::fail(std::format("the scrap heap: {}, reserve {:X}, commit {:X}", className(&heap), heap.reserveSize, heap.minCommit));
                }
                void* block = heap.Allocate(0x40, 8);
                if (!block || !heap.ContainsBlockImpl(block) || block < heap.baseAddress || block >= heap.endAddress) {
                    return Step::fail("the scrap heap's allocation isn't inside it");
                }
                heap.Deallocate(block);
                heap.Clean();
                ctx.note("scrap heap", std::format("allocated at +{:X}, {} bytes left after Clean", static_cast<std::byte*>(block) - heap.baseAddress, heap.totalAllocated));
            }

            RE::BSReadWriteLock lock;
            lock.lock_write();
            const bool writing = lock.IsWritingThread();
            lock.unlock_write();
            if (!writing || lock.IsWritingThread()) {
                return Step::fail("IsWritingThread doesn't follow the write lock");
            }
            return Step::pass("ranges, the scrap heap and the lock behave");
        });

    // The hook targets FO4-CommonLib exposes for the load-time functions, checked without calling them: each is the
    // callee its known caller reaches, and the main loop's ID calls the Windows message pump's imports.
    REBENCH_PROBE("S29", "hook-targets", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "TESFile::GetThreadSafeFileForThreadID/LoadTESInfoID/ReadFormHeaderID/SetCompileIndexID (by their callers), "
                           "Main::RunWindowsMessageLoopID (its message pump imports), the other IDs resolved",
        },
        [](Context& ctx) -> Step {
            static REL::Relocation<std::uintptr_t> getThreadSafeFile{ REL::RelocationID(1287817, 2192556) };
            static REL::Relocation<std::uintptr_t> setDependenciesChecked{ RE::TESFile::SetDependenciesCheckedID };
            static REL::Relocation<std::uintptr_t> getTESForm{ REL::RelocationID(868686, 2192530) };
            static REL::Relocation<std::uintptr_t> setPageCache{ REL::VariantID(1228290, 2268955, 0x1BD5530) };
            struct Edge
            {
                const char* name;
                std::uintptr_t from;
                std::uintptr_t to;
            };
            const Edge edges[]{
                { "GetThreadSafeFile -> GetThreadSafeFileForThreadID", getThreadSafeFile.address(), RE::TESFile::GetThreadSafeFileForThreadID.address() },
                { "SetDependenciesChecked -> LoadTESInfoID", setDependenciesChecked.address(), RE::TESFile::LoadTESInfoID.address() },
                { "GetTESForm -> ReadFormHeaderID", getTESForm.address(), RE::TESFile::ReadFormHeaderID.address() },
                { "SetCompileIndexID -> BSFile::SetPageCache", RE::TESFile::SetCompileIndexID.address(), setPageCache.address() },
            };
            std::string missing;
            for (const auto& edge : edges) {
                if (!reaches(edge.from, edge.to)) {
                    missing += std::string(missing.empty() ? "" : ", ") + edge.name;
                }
            }

            // the message loop pumps Windows messages: its code calls TranslateMessage and DispatchMessage through the
            // exe's import table (whether it is on the probe's stack differs: VR's update runs inside it, 1.11.x's not)
            const auto loop = RE::Main::RunWindowsMessageLoopID.address();
            const auto user32 = REX::W32::GetModuleHandleA("user32.dll");
            const std::pair<const char*, std::uintptr_t> pumps[]{
                { "TranslateMessage", reinterpret_cast<std::uintptr_t>(REX::W32::GetProcAddress(user32, "TranslateMessage")) },
                { "DispatchMessageA", reinterpret_cast<std::uintptr_t>(REX::W32::GetProcAddress(user32, "DispatchMessageA")) },
                { "DispatchMessageW", reinterpret_cast<std::uintptr_t>(REX::W32::GetProcAddress(user32, "DispatchMessageW")) },
            };
            std::string imports;
            const auto* code = reinterpret_cast<const std::uint8_t*>(loop);
            for (std::size_t i = 0; loop && i + 6 <= 0x400; ++i) {
                if (code[i] != 0xFF || code[i + 1] != 0x15) {
                    continue;
                }
                std::int32_t rel = 0;
                std::memcpy(&rel, code + i + 2, sizeof(rel));
                std::uintptr_t target = 0;
                std::memcpy(&target, reinterpret_cast<const void*>(loop + i + 6 + rel), sizeof(target));
                for (const auto& [name, address] : pumps) {
                    if (address && target == address && imports.find(name) == std::string::npos) {
                        imports += std::string(imports.empty() ? "" : ", ") + name;
                    }
                }
            }
            void* frames[64]{};
            const auto count = RtlCaptureStackBackTrace(0, 64, frames, nullptr);
            const bool onStack = std::ranges::any_of(std::span(frames, count), [&](void* a_frame) {
                const auto at = reinterpret_cast<std::uintptr_t>(a_frame);
                return at > loop && at < loop + 0x600;
            });
            ctx.note("message loop", std::format("calls {}; on the probe's stack: {}", imports.empty() ? "none of the pump's imports" : imports, onStack));
            if (imports.find("TranslateMessage") == std::string::npos || imports.find("DispatchMessage") == std::string::npos) {
                missing += std::string(missing.empty() ? "" : ", ") + "the message loop's ID calls no TranslateMessage/DispatchMessage";
            }

            const std::pair<const char*, std::uintptr_t> others[]{
                { "TESFile::AddToDataHandler", RE::TESFile::AddToDataHandlerID.address() },
                { "TESFile::RemoveFromOwnedIDMap", RE::TESFile::RemoveFromOwnedIDMapID.address() },
                { "BGSSaveLoadGame ctor", RE::BGSSaveLoadGame::ConstructorID.address() },
                { "BGSSaveLoadGame dtor", RE::BGSSaveLoadGame::DestructorID.address() },
                { "BGSSaveLoadGame::SaveGame", RE::BGSSaveLoadGame::SaveGameID.address() },
                { "BGSSaveLoadGame::LoadGame", RE::BGSSaveLoadGame::LoadGameID.address() },
                { "BGSSaveLoadGame::SavePluginList", RE::BGSSaveLoadGame::SavePluginListID.address() },
                { "BGSSaveLoadGame::LoadPluginList", RE::BGSSaveLoadGame::LoadPluginListID.address() },
                { "BGSSaveLoadFormIDMap::Load", RE::BGSSaveLoadFormIDMap::LoadID.address() },
                { "BGSSaveLoadFormIDMap dtor", RE::BGSSaveLoadFormIDMap::DestructorID.address() },
                { "BGSSaveLoadStatsMap::BuildStatsMap", RE::BGSSaveLoadStatsMap::BuildStatsMapID.address() },
                { "TaskQueueInterface::ProcessQueues", RE::TaskQueueInterface::ProcessQueuesID.address() },
                { "Archive2::Index::ProcessEvent(ClearRegistryEvent)", RE::BSResource::Archive2::Index::ProcessClearRegistryEventID.address() },
            };
            const auto base = REL::Module::get().base();
            for (const auto& [name, address] : others) {
                if (!address) {
                    missing += std::string(missing.empty() ? "" : ", ") + name + " has no address";
                } else {
                    ctx.note(name, std::format("+{:X}", address - base));
                }
            }
            ctx.note("BGSSaveLoadGame", std::format("{}", static_cast<const void*>(RE::BGSSaveLoadGame::GetSingleton())));
            return missing.empty() ? Step::pass("the hook targets are where their callers and imports say") : Step::fail(missing);
        });
}
