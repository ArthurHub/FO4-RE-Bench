// R14 files: the files area's probes in three parts, each in its own namespace with its own includes: core (BSFile,
// BSSystemFile and its streamer, NiFile, NiStream, TESFile), res (BSResource entry databases, Archive2, SDirectory2),
// misc (the data load's steps, localized strings, form factories, TESFileArray, TESModel, ...).

// R14 files (core share): BSFile, BSSystemFile and its I/O streamer, NiFile, NiStream and TESFile. Each probe works on
// files it writes under Data\REBenchProbe_files (deleted again) and checks what the engine did through the file on disk,
// the OS or a value the engine must give; the load-path functions are watched from plugin load.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r14_files_core
{
    namespace
    {
        using namespace d_common;

        constexpr std::string_view FOLDER = "REBenchProbe_files";

        /**
         * The probe file a_name in Data\REBenchProbe_files, its folder made.
         */
        std::filesystem::path probeFile(const std::string_view a_name)
        {
            const auto folder = std::filesystem::current_path() / "Data" / std::string(FOLDER);
            std::error_code ignored;
            std::filesystem::create_directories(folder, ignored);
            return folder / std::string(a_name);
        }

        void writeBytes(const std::filesystem::path& a_path, const std::string& a_bytes)
        {
            std::ofstream out{ a_path, std::ios::binary | std::ios::trunc };
            out.write(a_bytes.data(), static_cast<std::streamsize>(a_bytes.size()));
        }

        std::string readBytes(const std::filesystem::path& a_path)
        {
            std::ifstream in{ a_path, std::ios::binary };
            return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
        }

        std::uint32_t dwordAt(const std::string& a_bytes, const std::size_t a_at)
        {
            std::uint32_t value = 0;
            if (a_at + 4 <= a_bytes.size()) {
                std::memcpy(&value, a_bytes.data() + a_at, 4);
            }
            return value;
        }

        /**
         * A BSFile the engine's constructor makes in storage of the probe's own (BSFile(path, mode, bufferSize, bool),
         * OG 10739 / NG 2268933, as OverloadProbes' OwnBSFile): mode 0 opens to read, 1 creates the file to write. The
         * destructor is the engine's (vtable slot 0, without freeing).
         */
        class OwnBSFile
        {
        public:
            OwnBSFile(const std::filesystem::path& a_path, const std::int32_t a_mode, const std::uint64_t a_bufferSize = 0x800)
            {
                using ctor_t = RE::BSFile* (*)(void*, const char*, std::int32_t, std::uint64_t, bool);
                static REL::Relocation<ctor_t> ctor{ REL::RelocationID(10739, 2268933) };
                const auto text = a_path.string();
                _file = ctor(_storage->bytes.data(), text.c_str(), a_mode, a_bufferSize, false);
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
         * A zeroed TESFile in storage of the probe's own: the writer and reader functions need only its BSFile (SetFile)
         * and their own fields. Nothing of the engine's destroys it.
         */
        struct OwnTESFile
        {
            struct alignas(16) Storage
            {
                std::array<std::byte, sizeof(RE::TESFile)> bytes{};
            };

            std::unique_ptr<Storage> storage{ std::make_unique<Storage>() };

            [[nodiscard]] RE::TESFile* get() const noexcept
            {
                return reinterpret_cast<RE::TESFile*>(storage->bytes.data());
            }
        };

        bool streamerEnabled();

        // ---------------------------------------------------------------- files-core-bsfile

        /**
         * WriteString(BSFixedStringCS) and (BSFixedStringWCS) on a file the engine's BSFile writes ("abc\0" then
         * L"xyz\0" on disk); then on that file opened to read: CheckIsGood sets good, AllocateBuffer sizes the buffer,
         * ReadUsingExtraFeatures reads the disk's bytes, EnableReadThroughStreamer(false) sets only the priority.
         */
        Step bsFileStep(Context& ctx)
        {
            const auto path = probeFile("bsfile.bin");
            const RemoveOnExit remove{ path };
            const std::string want{ "abc\0x\0y\0z\0\0\0", 12 };
            std::uint64_t narrow = 0, wide = 0;
            {
                OwnBSFile own(path, 1);
                auto* file = own.get();
                if (!file || className(file) != "BSFile") {
                    return Step::fail(std::format("the engine's constructor made a {}", file ? className(file) : "null"));
                }
                const RE::BSFixedStringCS text{ "abc" };
                const RE::BSFixedStringWCS wideText{ L"xyz" };
                narrow = file->WriteString(text, true);
                wide = file->WriteString(wideText, true);
                file->Close();
            }
            const auto bytes = readBytes(path);
            ctx.note("WriteString", std::format("CS {} bytes, WCS {} characters; the file {} bytes, as written {}", narrow, wide, bytes.size(), bytes == want));
            if (bytes != want || narrow != 4 || wide != 4) {
                return Step::fail("WriteString didn't put \"abc\\0\" then L\"xyz\\0\" on disk, or didn't answer 4 bytes and 4 characters");
            }

            // a BSFile made to read isn't open until its first read (DoRead calls Open): open it, as DoRead would
            OwnBSFile own(path, 0);
            auto* file = own.get();
            if (!file || !file->Open(false, false) || !file->good) {
                return Step::fail("the engine's BSFile didn't open the written file to read");
            }
            file->good = false;
            file->CheckIsGood();
            const bool good = file->good;
            file->AllocateBuffer(0x40);
            const auto size = file->bufferAllocSize;
            const bool buffer = file->buffer != nullptr;
            file->pos = 0;
            file->bufferReadSize = 0;
            // with the streamer on, ReadUsingExtraFeatures reads through it, as only a file read through it may:
            // files-core-streamer reads that way
            const bool plain = !streamerEnabled();
            std::array<char, 12> got{};
            std::memcpy(got.data(), want.data(), got.size());
            const auto read = plain ? file->ReadUsingExtraFeatures(got.data(), got.size()) : got.size();
            file->EnableReadThroughStreamer(false, 7);
            ctx.note("read side",
                std::format("CheckIsGood good {}, AllocateBuffer size {:#x} buffer {}, ReadUsingExtraFeatures {} bytes as on disk {}{}, "
                            "streamerPriority {} readThroughStreamer {}",
                    good,
                    size,
                    buffer,
                    read,
                    std::string_view(got.data(), got.size()) == want,
                    plain ? "" : " (not called: the streamer is on)",
                    file->streamerPriority,
                    file->readThroughStreamer));
            file->Close();
            if (!good) {
                return Step::fail("CheckIsGood left good false on a file opened to read without an error");
            }
            if (size != 0x40 || !buffer) {
                return Step::fail("AllocateBuffer(0x40) didn't give a 0x40-byte buffer");
            }
            if (read != got.size() || std::string_view(got.data(), got.size()) != want) {
                return Step::fail("ReadUsingExtraFeatures didn't read the file's 12 bytes");
            }
            if (file->streamerPriority != 7 || file->readThroughStreamer) {
                return Step::fail("EnableReadThroughStreamer(false, 7) didn't set only the priority");
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------- files-core-streamer

        /**
         * The streamer's on switch, read by the engine's BSSystemFileStreamer::IsEnabled (OG 573254 / NG 2268795: the
         * singleton's +0x275 on all four).
         */
        bool streamerEnabled()
        {
            using func_t = bool (*)();
            static REL::Relocation<func_t> func{ REL::RelocationID(573254, 2268795) };
            return func();
        }

        std::uintptr_t at(const REL::VariantID a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        std::uintptr_t at(const REL::RelocationID a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        re::WatchSpec requestSpec()
        {
            return { .binding = "BSSystemFileStreamer::Streamer::Request(11)",
                .function = at(REL::RelocationID(1472527, 2268842)),
                .prologues = { "488BC44C894018", "488BC44C894820", "488BC44C894820", "488BC44C894018" } };
        }

        re::WatchSpec requestBlockSpec()
        {
            return { .binding = "BSSystemFileStreamer::Streamer::Request(10)",
                .function = at(REL::RelocationID(646993, 2268843)),
                .prologues = { "48896C2418", "48896C2410", "48896C2410", "48896C2418" } };
        }

        re::WatchSpec requestAtSpec()
        {
            // 1.10.984 and 1.11.x have no Streamer::RequestAt of their own
            if (const auto runtime = re::runtimeIndex(); runtime == 1 || runtime == 2) {
                return { .binding = "BSSystemFileStreamer::Streamer::RequestAt" };
            }
            return { .binding = "BSSystemFileStreamer::Streamer::RequestAt", .function = at(REL::RelocationID(366945, 0)), .prologues = { "48896C2420", "", "", "48896C2420" } };
        }

        re::WatchSpec waitSpec()
        {
            return { .binding = "BSSystemFileStreamer::Streamer::WaitOnSignalCount",
                .function = at(REL::RelocationID(316643, 2268849)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec registerPathSpec()
        {
            return { .binding = "BSSystemFileStreamer::Streamer::RegisterPath",
                .function = at(REL::RelocationID(238598, 2268837)),
                .prologues = { "405556574883EC30", "405556574883EC30", "405556574883EC30", "405556574883EC30" } };
        }

        re::WatchSpec enableSpec()
        {
            return { .binding = "BSSystemFileStreamer::Streamer::Enable",
                .function = at(REL::RelocationID(1577815, 2268829)),
                .prologues = { "40574883EC20", "8854241057", "8854241057", "40574883EC20" } };
        }

        // the probe's own BSSystemFile and ID while it reads: the after-checks count the calls that name them
        std::atomic<std::uintptr_t> g_streamFile{ 0 };
        std::atomic<std::uintptr_t> g_streamID{ 0 };
        std::atomic<std::uint32_t> g_ownRequests{ 0 };
        std::atomic<std::uint32_t> g_ownBlocks{ 0 };
        std::atomic<std::uint32_t> g_ownPrefetches{ 0 };
        std::atomic<std::uint32_t> g_ownRegisters{ 0 };

        /**
         * Counts in a_count the calls whose arguments 1 and 2 are the probe's own system file and ID (a_idAt 2), or whose
         * argument 1 is its ID (a_idAt 1, RegisterPath).
         */
        void countOwn(re::Watch& a_watch, std::atomic<std::uint32_t>& a_count, const std::size_t a_idAt)
        {
            a_watch.setAfter([&a_count, a_idAt](const re::WatchCall& a_call) {
                const auto file = g_streamFile.load();
                const auto id = g_streamID.load();
                if (!id) {
                    return;
                }
                if (a_idAt == 1 ? a_call.args[1] == id : (a_call.args[1] == file && a_call.args[2] == id)) {
                    a_count.fetch_add(1);
                }
            });
        }

        void installStreamerWatches()
        {
            installAtLoad({ requestSpec(), requestBlockSpec(), waitSpec(), registerPathSpec(), enableSpec() });
            countOwn(re::installWatch(requestSpec(), true), g_ownRequests, 2);
            countOwn(re::installWatch(requestBlockSpec(), true), g_ownBlocks, 2);
            countOwn(re::installWatch(registerPathSpec(), true), g_ownRegisters, 1);
            if (const auto spec = requestAtSpec(); spec.function) {
                installAtLoad({ spec });
                countOwn(re::installWatch(spec, true), g_ownPrefetches, 2);
            }
        }

        /**
         * A file of 0x3000 bytes the probe writes, read through the streamer by its own BSFile: EnableReadThroughStreamer
         * registers its path (RegisterPath, called by the engine on the file's pathID, gives the same ID again when
         * called), ReadUsingExtraFeatures reads it by Request (both overloads on og and VR; 1.10.984 and 1.11.x split the
         * read inside Request(11)) and WaitOnSignalCount, Prefetch reaches RequestAt (og and VR). The bytes must be the
         * disk's. Main's startup called Enable on the singleton.
         */
        Step streamerStep(Context& ctx)
        {
            if (!streamerEnabled()) {
                return Step::skip("the I/O streamer is off in this session");
            }
            const std::vector<re::WatchSpec> specs{ requestSpec(), requestBlockSpec(), waitSpec(), registerPathSpec(), enableSpec() };
            const auto watches = installAll(ctx, specs, true);
            for (std::size_t i = 0; i < specs.size(); ++i) {
                if (!watches[i]->written()) {
                    return Step::fail(std::string(specs[i].binding) + ": no hook (" + watches[i]->failure() + ")");
                }
            }
            auto* streamer = RE::BSSystemFileStreamer::Streamer::GetSingleton();
            const auto enables = watches[4]->recent();
            ctx.note("Enable", std::format("{} calls at load", watches[4]->calls()));
            for (const auto& call : enables) {
                if (call.args[0] != reinterpret_cast<std::uint64_t>(streamer)) {
                    return Step::fail("Enable was called on another object than GetSingleton's");
                }
            }
            streamer->Enable(true);
            if (!streamerEnabled()) {
                return Step::fail("Enable(true) on the enabled streamer turned it off");
            }

            const auto path = probeFile("streamer.bin");
            const RemoveOnExit remove{ path };
            std::string want(0x3000, '\0');
            for (std::size_t i = 0; i < want.size(); ++i) {
                want[i] = static_cast<char>((i * 7 + i / 251) & 0xFF);
            }
            writeBytes(path, want);

            // open before reading: the streamer reads through the system file's handle, which a BSFile made to read
            // gets only from Open (DoRead calls it on the first read)
            OwnBSFile own(path, 0);
            auto* file = own.get();
            if (!file || !file->Open(false, false) || !file->good) {
                return Step::fail("the engine's BSFile didn't open the probe's file to read");
            }
            g_ownRequests = 0;
            g_ownBlocks = 0;
            g_ownPrefetches = 0;
            g_ownRegisters = 0;
            g_streamFile = reinterpret_cast<std::uintptr_t>(&file->systemFile);
            g_streamID = reinterpret_cast<std::uintptr_t>(&file->pathID);
            const auto waitsBefore = watches[2]->calls();
            file->EnableReadThroughStreamer(true, 0);
            const bool through = file->readThroughStreamer;
            RE::BSSystemFileStreamer::ID again{ 0xFFFFFFFF };
            const RE::BSFixedString name{ file->fileName };
            streamer->RegisterPath(again, name);
            std::string got(want.size(), '\0');
            const auto read = file->ReadUsingExtraFeatures(got.data(), got.size());
            const bool prefetched = file->Prefetch(0, 0x1000, 0);
            file->EnableReadThroughStreamer(false, 0);
            g_streamID = 0;
            const bool off = !file->readThroughStreamer;
            file->Close();
            ctx.note("streamer read",
                std::format("readThroughStreamer {}, pathID {} (RegisterPath again {}), {} bytes as on disk {}, Prefetch {}",
                    through,
                    file->pathID.id,
                    again.id,
                    read,
                    got == want,
                    prefetched));
            ctx.note("own calls",
                std::format("RegisterPath {}, Request(11) {}, Request(10) {}, RequestAt {}, WaitOnSignalCount {}",
                    g_ownRegisters.load(),
                    g_ownRequests.load(),
                    g_ownBlocks.load(),
                    g_ownPrefetches.load(),
                    watches[2]->calls() - waitsBefore));
            if (!through || !off) {
                return Step::fail("EnableReadThroughStreamer didn't turn readThroughStreamer on and off again");
            }
            if (g_ownRegisters.load() == 0 || again.id != file->pathID.id) {
                return Step::fail("RegisterPath wasn't called on the file's pathID, or didn't give the path's ID again");
            }
            if (read != want.size() || got != want) {
                return Step::fail("the read through the streamer didn't give the file's bytes");
            }
            // og and VR queue each block of a split read through Request(10); 1.10.984 and 1.11.x queue the blocks inside
            // Request(11) and call Request(10) only for a read that isn't split, and BSFile's read is split
            const bool blocksInline = re::runtimeIndex() == 1 || re::runtimeIndex() == 2;
            if (blocksInline) {
                ctx.note("Request(10)", std::format("{} calls on the probe's file; not judged: 1.10.984 / 1.11.x split BSFile's read inside Request(11)", g_ownBlocks.load()));
            }
            if (g_ownRequests.load() == 0 || (!blocksInline && g_ownBlocks.load() == 0) || watches[2]->calls() == waitsBefore) {
                return Step::fail("the streamer read didn't reach Request(11), Request(10) (og, VR) and WaitOnSignalCount on the probe's file");
            }
            if (requestAtSpec().function && prefetched && g_ownPrefetches.load() == 0) {
                return Step::fail("Prefetch didn't reach Streamer::RequestAt on the probe's file");
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------- files-core-system-file

        using ErrorCallback = bool (*)(const char*, std::uint32_t, std::int32_t);

        /**
         * The file-error callback InvokeErrorCallback calls (OG 639494 / NG and AE 2703285: VR 0x1BC68D0 reads it there).
         */
        ErrorCallback& errorCallback()
        {
            static REL::Relocation<ErrorCallback*> callback{ REL::RelocationID(639494, 2703285) };
            return *callback;
        }

        struct ErrorSeen
        {
            std::string path;
            std::uint32_t operation = 0;
            std::int32_t error = 0;
            std::uint32_t calls = 0;
        };

        ErrorSeen g_errorSeen;

        bool recordError(const char* a_path, const std::uint32_t a_operation, const std::int32_t a_error)
        {
            g_errorSeen.path = a_path ? a_path : "null";
            g_errorSeen.operation = a_operation;
            g_errorSeen.error = a_error;
            ++g_errorSeen.calls;
            return false;
        }

        /**
         * CopyFileA copies the probe's file (the copy's bytes are the file's; a second copy with a_failIfExists fails
         * with 6); DoClose closes the handle DoOpen made (the OS no longer knows it); InvokeErrorCallback hands its
         * arguments to a callback of the probe's own and gives its answer, the game's callback put back after.
         */
        Step systemFileStep(Context& ctx)
        {
            const auto from = probeFile("system-a.bin");
            const auto to = probeFile("system-b.bin");
            const RemoveOnExit removeTo{ to };
            const RemoveOnExit removeFrom{ from };
            const std::string want{ "REBench system file" };
            writeBytes(from, want);
            std::error_code ignored;
            std::filesystem::remove(to, ignored);
            const auto first = RE::BSSystemFile::CopyFileA(from.string().c_str(), to.string().c_str(), true);
            const auto copied = readBytes(to);
            const auto second = RE::BSSystemFile::CopyFileA(from.string().c_str(), to.string().c_str(), true);
            const auto third = RE::BSSystemFile::CopyFileA(from.string().c_str(), to.string().c_str(), false);
            ctx.note("CopyFileA", std::format("{} (copy as the file {}), again failing if it exists {}, again overwriting {}", first, copied == want, second, third));
            if (first != 0 || copied != want || second != 6 || third != 0) {
                return Step::fail("CopyFileA didn't copy the file, or didn't fail with 6 on an existing copy");
            }

            RE::BSSystemFile system{};
            if (system.DoOpen(from.string().c_str(), 0, 0, 0) != 0 || !system.file) {
                return Step::fail("DoOpen didn't open the probe's file");
            }
            auto* const handle = system.file;
            DWORD flags = 0;
            const bool knownBefore = GetHandleInformation(handle, &flags) != FALSE;
            const bool closed = system.DoClose();
            const bool knownAfter = GetHandleInformation(handle, &flags) != FALSE;
            const bool left = system.file == handle;
            system.Invalidate();
            ctx.note("DoClose", std::format("answered {}, the OS knew the handle before {} and after {}, file left {}", closed, knownBefore, knownAfter, left));
            if (!closed || !knownBefore || knownAfter || !left) {
                return Step::fail("DoClose didn't close the handle (or cleared file)");
            }

            auto& callback = errorCallback();
            const auto game = callback;
            g_errorSeen = {};
            callback = &recordError;
            const auto answer = RE::BSSystemFile::InvokeErrorCallback(from.string().c_str(), 3, 7);
            callback = nullptr;
            const auto none = RE::BSSystemFile::InvokeErrorCallback(from.string().c_str(), 3, 7);
            callback = game;
            ctx.note("InvokeErrorCallback",
                std::format("own callback: {} call(s) with ({}, {}, {}), answer {}; no callback: {}; the game's was {}",
                    g_errorSeen.calls,
                    g_errorSeen.path == from.string() ? "the path" : g_errorSeen.path,
                    g_errorSeen.operation,
                    g_errorSeen.error,
                    answer,
                    none,
                    game ? "set" : "null"));
            if (g_errorSeen.calls != 1 || g_errorSeen.path != from.string() || g_errorSeen.operation != 3 || g_errorSeen.error != 7 || answer || !none) {
                return Step::fail("InvokeErrorCallback didn't hand its arguments to the callback and give its answer (true without one)");
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------- files-core-nifile

        using CreateFunc = RE::NiFile* (*)(const char*, RE::NiFile::OpenMode, std::uint32_t);
        using AccessFunc = bool (*)(const char*, RE::NiFile::OpenMode);

        /**
         * The globals SetFileCreateFunc and SetFileAccessFunc write (their own stores: OG 457894 / 677927, NG and AE
         * 2666379 / 2666380, VR 0x38821A0 / 0x38821A8). The game never reads the access one.
         */
        CreateFunc& createFunc()
        {
            static REL::Relocation<CreateFunc*> global{ REL::VariantID(457894, 2666379, 0x38821A0) };
            return *global;
        }

        AccessFunc& accessFunc()
        {
            static REL::Relocation<AccessFunc*> global{ REL::VariantID(677927, 2666380, 0x38821A8) };
            return *global;
        }

        struct CreateSeen
        {
            std::string path;
            std::int32_t mode = -1;
            std::uint32_t size = 0;
            std::uint32_t calls = 0;
        };

        CreateSeen g_createSeen;

        RE::NiFile* recordCreate(const char* a_path, const RE::NiFile::OpenMode a_mode, const std::uint32_t a_size)
        {
            g_createSeen.path = a_path ? a_path : "null";
            g_createSeen.mode = static_cast<std::int32_t>(a_mode);
            g_createSeen.size = a_size;
            ++g_createSeen.calls;
            return RE::NiFile::DefaultFileCreateFunc(a_path, a_mode, a_size);
        }

        bool refuseAccess(const char*, RE::NiFile::OpenMode)
        {
            return false;
        }

        /**
         * NiFile's default functions against the file system: a directory made (std::filesystem sees it), seen and gone,
         * a file that opens and one that doesn't; DefaultFileCreateFunc's NiFile reads the file's bytes and
         * GetActualFilePosition is past them. The setters write their globals, null puts the defaults back (their
         * addresses by ID), and GetFile goes through the create function set. The game's functions are put back.
         */
        Step niFileStep(Context& ctx)
        {
            const auto file = probeFile("nifile.bin");
            const auto missing = probeFile("nifile-missing.bin");
            const auto folder = probeFile("nifile-folder");
            const RemoveOnExit remove{ file };
            const std::string want{ "REBench NiFile" };
            writeBytes(file, want);
            std::error_code ignored;
            std::filesystem::remove(missing, ignored);
            std::filesystem::remove(folder, ignored);

            const bool made = RE::NiFile::DefaultCreateDirectoryFunc(folder.string().c_str());
            const bool isFolder = std::filesystem::is_directory(folder);
            const bool exists = RE::NiFile::DefaultDirectoryExistsFunc(folder.string().c_str());
            std::filesystem::remove(folder, ignored);
            const bool gone = !RE::NiFile::DefaultDirectoryExistsFunc(folder.string().c_str()) && !std::filesystem::exists(folder);
            ctx.note("directories", std::format("made {} (a directory {}), exists {}, removed and not found {}", made, isFolder, exists, gone));
            if (!made || !isFolder || !exists || !gone) {
                return Step::fail("DefaultCreateDirectoryFunc / DefaultDirectoryExistsFunc don't agree with the file system");
            }

            const bool opens = RE::NiFile::DefaultFileAccessFunc(file.string().c_str(), RE::NiFile::OpenMode::kReadOnly);
            const bool missingOpens = RE::NiFile::DefaultFileAccessFunc(missing.string().c_str(), RE::NiFile::OpenMode::kReadOnly);
            ctx.note("DefaultFileAccessFunc", std::format("the probe's file {}, a missing one {}", opens, missingOpens));
            if (!opens || missingOpens) {
                return Step::fail("DefaultFileAccessFunc doesn't tell an existing file from a missing one");
            }

            {
                auto* created = RE::NiFile::DefaultFileCreateFunc(file.string().c_str(), RE::NiFile::OpenMode::kReadOnly, 0x100);
                if (!created || className(created) != "NiFile" || !created->good) {
                    delete created;
                    return Step::fail(std::format("DefaultFileCreateFunc created {}, not a good NiFile", created ? className(created) : "nothing"));
                }
                std::array<char, 7> got{};
                const auto read = created->DiskRead(got.data(), got.size());
                const auto position = created->GetActualFilePosition();
                const auto buffer = created->bufferAllocSize;
                delete created;
                ctx.note("DefaultFileCreateFunc",
                    std::format("buffer {:#x}, DiskRead {} bytes as on disk {}, GetActualFilePosition {}",
                        buffer,
                        read,
                        std::string_view(got.data(), got.size()) == std::string_view(want).substr(0, 7),
                        position));
                if (buffer != 0x100 || read != 7 || std::string_view(got.data(), got.size()) != std::string_view(want).substr(0, 7) || position != 7) {
                    return Step::fail("DefaultFileCreateFunc's NiFile doesn't read the file, or GetActualFilePosition isn't past what it read");
                }
            }

            auto& create = createFunc();
            auto& access = accessFunc();
            const auto gameCreate = create;
            const auto gameAccess = access;
            const auto defaultCreate = at(REL::RelocationID(808322, 2268637));
            const auto defaultAccess = at(REL::VariantID(9587, 2268638, 0x1BA5D50));
            ctx.note("the game's",
                std::format("create function the default {}, access function the default {}",
                    reinterpret_cast<std::uintptr_t>(gameCreate) == defaultCreate,
                    reinterpret_cast<std::uintptr_t>(gameAccess) == defaultAccess));
            g_createSeen = {};
            RE::NiFile::SetFileCreateFunc(&recordCreate);
            const bool createSet = create == &recordCreate;
            auto* got = RE::NiFile::GetFile(file.string().c_str(), RE::NiFile::OpenMode::kReadOnly, 0x80);
            const bool gotGood = got && got->good;
            delete got;
            RE::NiFile::SetFileCreateFunc(nullptr);
            const bool createDefault = reinterpret_cast<std::uintptr_t>(create) == defaultCreate;
            RE::NiFile::SetFileAccessFunc(&refuseAccess);
            const bool accessSet = access == &refuseAccess;
            RE::NiFile::SetFileAccessFunc(nullptr);
            const bool accessDefault = reinterpret_cast<std::uintptr_t>(access) == defaultAccess;
            create = gameCreate;
            access = gameAccess;
            ctx.note("setters",
                std::format("create set {}, GetFile reached it {} time(s) with mode {} size {:#x} (file good {}), null gives the default {}; "
                            "access set {}, null gives the default {}",
                    createSet,
                    g_createSeen.calls,
                    g_createSeen.mode,
                    g_createSeen.size,
                    gotGood,
                    createDefault,
                    accessSet,
                    accessDefault));
            if (!createSet || g_createSeen.calls != 1 || g_createSeen.path != file.string() || g_createSeen.mode != 0 || g_createSeen.size != 0x80 || !gotGood || !createDefault) {
                return Step::fail("SetFileCreateFunc didn't set the function GetFile makes files with, or null didn't put DefaultFileCreateFunc back");
            }
            if (!accessSet || !accessDefault) {
                return Step::fail("SetFileAccessFunc didn't set the access check, or null didn't put DefaultFileAccessFunc back");
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------- files-core-nistream

        /**
         * On a stream of the probe's own: SetFilePath fills filePath (null clears it), GetNextSearchPath gives it once
         * at most, GetGroupFromID reads the groups array the probe seeds (inline storage, the engine's layout), and
         * RemoveObject takes out a node InsertObject (tested) put in topObjects, dropping its reference.
         */
        Step niStreamStep(Context& ctx)
        {
            auto* stream = RE::NiStream::Create();
            if (!stream) {
                return Step::fail("NiStream::Create made nothing");
            }
            const auto destroy = [&](Step a_answer) {
                stream->Destroy();
                return a_answer;
            };
            constexpr std::string_view PATH = "meshes\\REBenchProbe\\probe.nif";
            stream->SetFilePath(nullptr);
            const bool cleared = stream->filePath[0] == '\0';
            stream->SetFilePath(std::string(PATH).c_str());
            const std::string kept{ stream->filePath };
            ctx.note("SetFilePath", std::format("null clears it {}; then '{}'", cleared, kept));
            if (!cleared || _stricmp(kept.c_str(), std::string(PATH).c_str()) != 0) {
                return destroy(Step::fail("SetFilePath didn't clear filePath for null, or didn't copy the path"));
            }

            std::array<char, 260> first{};
            std::array<char, 260> second{};
            const bool gave = stream->GetNextSearchPath(first.data(), static_cast<std::uint32_t>(first.size()));
            const bool again = stream->GetNextSearchPath(second.data(), static_cast<std::uint32_t>(second.size()));
            ctx.note("GetNextSearchPath", std::format("first {} ('{}'), second {}", gave, first.data(), again));
            if (again || (gave && kept != first.data())) {
                return destroy(Step::fail("GetNextSearchPath gave a path twice, or not filePath"));
            }

            auto* groups = reinterpret_cast<std::byte*>(&stream->groups);
            std::array<std::byte, 0x30> saved{};
            std::memcpy(saved.data(), groups, saved.size());
            const std::uint32_t local = 0x80000004;
            std::memcpy(groups, &local, sizeof(local));
            const std::array<std::uintptr_t, 4> seeds{ 0x1111, 0x2222, 0x3333, 0x4444 };
            std::memcpy(groups + 8, seeds.data(), sizeof(seeds));
            bool groupsRead = true;
            for (std::uint32_t i = 0; i < seeds.size(); ++i) {
                groupsRead &= reinterpret_cast<std::uintptr_t>(stream->GetGroupFromID(i)) == seeds[i];
            }
            std::memcpy(groups, saved.data(), saved.size());
            ctx.note("GetGroupFromID", std::format("the seeded groups 0..3 read back {}", groupsRead));
            if (!groupsRead) {
                return destroy(Step::fail("GetGroupFromID doesn't read groups[id]"));
            }

            RE::NiPointer<RE::NiNode> node{ RE::NiNode::Create(0) };
            const auto references = node->refCount;
            stream->InsertObject(node.get());
            const auto inserted = stream->topObjects.size();
            const auto held = node->refCount;
            stream->RemoveObject(node.get());
            const auto removed = stream->topObjects.size();
            const auto used = stream->topObjects.used_size();
            const auto after = node->refCount;
            ctx.note("RemoveObject", std::format("topObjects {} -> {} (slots used {}), references {} -> {} -> {}", inserted, removed, used, references, held, after));
            if (inserted != 1 || removed != 0 || used != 0 || after != references) {
                return destroy(Step::fail("RemoveObject didn't take the node out of topObjects and drop its reference"));
            }
            return destroy(Step::pass());
        }

        // ---------------------------------------------------------------- files-core-tesfile-own

        constexpr std::uint32_t EDID = 0x44494445;
        constexpr std::uint32_t GRUP = 0x50555247;
        constexpr std::uint32_t MISC = 0x4353494D;
        constexpr std::string_view PLUGIN = "REBenchProbe_files.esp";
        constexpr char EDITOR_ID[] = "REBenchProbe";

        /**
         * TESFile's plugin writer on a zeroed TESFile of the probe's own with its own BSFile (SetFile): StartForm on Caps
         * (MISC 0xF) writes its group (StartAndEndGroupsForForm) and header, AddChunk an EDID, CloseForm the size,
         * OpenGroup puts a header first in groups (CloseGroup takes it out), EndGroup (tested) ends the MISC group. The
         * disk's bytes must be that group and record. Then the reader on the file: SetFile's size is the disk's,
         * GetFormAtOffset gives MISC (Caps' type), CopyCurrentFormToBuffer the record's bytes (at fileoffset, set to the
         * record's), GetTESFormNoRet the header and its EDID chunk, ChangeBufferSize(-2) 64 KB (the BSFile's own buffer
         * capped at the file's size), SetFilename the name, ClearMasterLists empties a list
         * the probe built on the engine's heap, and DeleteTES deletes the file.
         */
        Step tesFileStep(Context& ctx)
        {
            auto* caps = RE::TESForm::GetFormByID(0xF);
            if (!caps || caps->GetFormType() != RE::ENUM_FORM_ID::kMISC) {
                return Step::fail("no MISC form 0xF (Caps)");
            }
            const auto path = probeFile(PLUGIN);
            const RemoveOnExit remove{ path };
            std::error_code ignored;
            std::filesystem::remove(path, ignored);

            OwnTESFile writer;
            auto* tes = writer.get();
            std::string writeNote;
            {
                OwnBSFile own(path, 1);
                auto* file = own.get();
                if (!file) {
                    return Step::fail("the engine's BSFile constructor made nothing");
                }
                tes->SetFile(file);
                if (tes->file != file || tes->filesize != 0) {
                    return Step::fail("SetFile didn't make the new BSFile the file's, with size 0");
                }
                const auto started = tes->StartForm(caps);
                const auto chunk = tes->AddChunk(static_cast<RE::CHUNK_ID>(EDID), EDITOR_ID, sizeof(EDITOR_ID));
                const auto closed = tes->CloseForm();
                RE::FORM header{ .form = GRUP, .length = 0, .flags = 0x52454245, .formID = 0x7, .versionControl = 0, .formVersion = 0, .vcVersion = 0 };
                tes->OpenGroup(&header);
                const auto* top = tes->groups.empty() ? nullptr : reinterpret_cast<const RE::FORM*>(tes->groups.front());
                const bool opened = top && std::memcmp(top, &header, sizeof(header)) == 0;
                tes->CloseGroup();
                tes->EndGroup();
                writeNote = std::format("StartForm {}, AddChunk {}, CloseForm {}, OpenGroup's header first in groups {}",
                    static_cast<std::int32_t>(started),
                    static_cast<std::int32_t>(chunk),
                    static_cast<std::int32_t>(closed),
                    opened);
                tes->file = nullptr;
                file->Close();
                if (started != RE::TES_RETURN_CODE::kNone || chunk != RE::TES_RETURN_CODE::kNone || closed != RE::TES_RETURN_CODE::kNone || !opened) {
                    ctx.note("writer", writeNote);
                    return Step::fail("the writer answered an error, or OpenGroup didn't put the header first in groups");
                }
            }
            ctx.note("writer", writeNote);
            const auto bytes = readBytes(path);
            const auto size = static_cast<std::uint32_t>(bytes.size());
            const bool group = size == 67 && dwordAt(bytes, 0) == GRUP && dwordAt(bytes, 4) == 67 && dwordAt(bytes, 8) == MISC && dwordAt(bytes, 12) == 0;
            const bool record = dwordAt(bytes, 24) == MISC && dwordAt(bytes, 28) == sizeof(EDITOR_ID) + 6 && dwordAt(bytes, 36) == 0xF;
            const bool editorID = dwordAt(bytes, 48) == EDID && bytes.size() >= 54 + sizeof(EDITOR_ID) && std::memcmp(bytes.data() + 52, "\x0D\x00", 2) == 0 &&
                                  std::memcmp(bytes.data() + 54, EDITOR_ID, sizeof(EDITOR_ID)) == 0;
            ctx.note("on disk", std::format("{} bytes: GRUP MISC of 67 {}, MISC 0xF of 19 bytes {}, EDID '{}' {}", size, group, record, EDITOR_ID, editorID));
            if (!group || !record || !editorID) {
                return Step::fail("the file isn't a MISC group holding Caps' record with the EDID chunk");
            }

            OwnTESFile reader;
            auto* in = reader.get();
            std::array<char, 0x100> copy{};
            std::uint32_t copied = 0;
            RE::ENUM_FORM_ID type{};
            bool header = false, buffered = false;
            {
                OwnBSFile own(path, 0);
                auto* file = own.get();
                if (!file || !file->good) {
                    return Step::fail("the engine's constructor didn't open the written plugin to read");
                }
                in->SetFile(file);
                const bool sized = in->filesize == std::filesystem::file_size(path, ignored);
                type = in->GetFormAtOffset(0x18);
                // CopyCurrentFormToBuffer reads the data at fileoffset + 0x18: the record seekers set it, GetFormAtOffset doesn't
                in->fileoffset = 0x18;
                copied = in->CopyCurrentFormToBuffer(copy.data(), static_cast<std::uint32_t>(copy.size()));
                file->Seek(0x18, 0);
                in->currentform.form = 0;
                in->GetTESFormNoRet();
                header = in->currentform.form == MISC && in->currentform.formID == 0xF && in->currentchunkID.underlying() == static_cast<std::int32_t>(EDID) &&
                         in->actualChunkSize == sizeof(EDITOR_ID);
                // the BSFile caps its own buffer at the file's size, at least 0x2800 bytes (BSFile::ChangeBufferSize)
                const auto fileBuffer = std::min<std::uint64_t>(0x10000, std::max<std::uint64_t>(size, 0x2800));
                buffered = in->ChangeBufferSize(-2) && in->bufferAllocSize == 0x10000 && file->bufferAllocSize == fileBuffer;
                ctx.note("reader",
                    std::format("SetFile's size the disk's {}, GetFormAtOffset {} (Caps' {}), CopyCurrentFormToBuffer {} bytes as on disk {}, "
                                "GetTESFormNoRet MISC 0xF EDID {}, ChangeBufferSize(-2) 64 KB {}",
                        sized,
                        static_cast<std::int32_t>(type),
                        static_cast<std::int32_t>(caps->GetFormType()),
                        copied,
                        copied == 43 && dwordAt(std::string(copy.data(), 0x18), 0) == MISC && std::memcmp(copy.data() + 0x18, bytes.data() + 48, 19) == 0,
                        header,
                        buffered));
                in->file = nullptr;
                file->Close();
                if (!sized) {
                    return Step::fail("SetFile didn't take the file's size");
                }
            }
            if (type != caps->GetFormType() || copied != 43 || dwordAt(std::string(copy.data(), 0x18), 0) != MISC || dwordAt(std::string(copy.data(), 0x18), 4) != 19 ||
                std::memcmp(copy.data() + 0x18, bytes.data() + 48, 19) != 0) {
                return Step::fail("GetFormAtOffset didn't give MISC, or CopyCurrentFormToBuffer didn't copy the record as the file has it");
            }
            if (!header || !buffered) {
                return Step::fail("GetTESFormNoRet didn't read the header and the EDID chunk, or ChangeBufferSize(-2) didn't set 64 KB (the BSFile's capped at the file)");
            }

            const std::string tooLong(300, 'x');
            const bool named = in->SetFilename(std::string(PLUGIN).c_str()) && in->GetFilename() == PLUGIN;
            const bool refused = !in->SetFilename(tooLong.c_str()) && in->GetFilename() == PLUGIN;
            const auto engineText = [](const char* a_text) {
                auto* text = static_cast<char*>(RE::malloc(std::strlen(a_text) + 1));
                std::memcpy(text, a_text, std::strlen(a_text) + 1);
                return text;
            };
            in->masters.push_front(engineText("REBenchMasterB.esm"));
            in->masters.push_front(engineText("REBenchMasterA.esm"));
            in->ClearMasterLists();
            const bool cleared = in->masters.empty() && in->mastersData.empty();
            const auto folder = std::format("Data\\{}\\", FOLDER);
            std::memcpy(in->path, folder.c_str(), folder.size() + 1);
            const bool existed = std::filesystem::exists(path);
            const bool deleted = in->DeleteTES();
            const bool gone = !std::filesystem::exists(path);
            ctx.note("names",
                std::format("SetFilename {}, a 300-character name refused {}, ClearMasterLists emptied two masters {}, DeleteTES {} (file gone {})",
                    named,
                    refused,
                    cleared,
                    deleted,
                    existed && gone));
            if (!named || !refused || !cleared) {
                return Step::fail("SetFilename or ClearMasterLists didn't do their work");
            }
            if (!deleted || !gone) {
                return Step::fail("DeleteTES didn't delete the plugin file");
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------- files-core-tesfile-loaded

        bool sameMinute(const SYSTEMTIME& a_left, const SYSTEMTIME& a_right)
        {
            return a_left.wYear == a_right.wYear && a_left.wMonth == a_right.wMonth && a_left.wDay == a_right.wDay && a_left.wHour == a_right.wHour &&
                   a_left.wMinute == a_right.wMinute && a_left.wSecond == a_right.wSecond;
        }

        bool localTime(const FILETIME& a_time, SYSTEMTIME& a_out)
        {
            FILETIME local{};
            return FileTimeToLocalFileTime(&a_time, &local) && FileTimeToSystemTime(&local, &a_out);
        }

        /**
         * Fallout4.esm's TESFile: GetCreateTime and GetLastWriteTime give the times the OS has for Data\Fallout4.esm
         * (GetFileAttributesEx, as local time). MastersChecked on a byte copy (masterPtrs cleared: GenIndexTable frees
         * it) of the first loaded file with masters: true, and its masterPtrs are the files its masters name.
         */
        Step tesFileLoadedStep(Context& ctx)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            const auto* base = handler->LookupModByName("Fallout4.esm");
            if (!base) {
                return Step::fail("no Fallout4.esm in the handler's files");
            }
            auto* esm = const_cast<RE::TESFile*>(base);
            SYSTEMTIME created{}, written{}, wantCreated{}, wantWritten{};
            const bool gotCreated = esm->GetCreateTime(&created);
            const bool gotWritten = esm->GetLastWriteTime(&written);
            WIN32_FILE_ATTRIBUTE_DATA data{};
            const bool os = GetFileAttributesExA("Data\\Fallout4.esm", GetFileExInfoStandard, &data) && localTime(data.ftCreationTime, wantCreated) &&
                            localTime(data.ftLastWriteTime, wantWritten);
            ctx.note("times",
                std::format("GetCreateTime {} {:04}-{:02}-{:02} {:02}:{:02} (the OS's {}), GetLastWriteTime {} {:04}-{:02}-{:02} {:02}:{:02} (the OS's {})",
                    gotCreated,
                    created.wYear,
                    created.wMonth,
                    created.wDay,
                    created.wHour,
                    created.wMinute,
                    os && sameMinute(created, wantCreated),
                    gotWritten,
                    written.wYear,
                    written.wMonth,
                    written.wDay,
                    written.wHour,
                    written.wMinute,
                    os && sameMinute(written, wantWritten)));
            if (!os) {
                return Step::fail("GetFileAttributesEx can't read Data\\Fallout4.esm");
            }
            if (!gotCreated || !gotWritten || !sameMinute(created, wantCreated) || !sameMinute(written, wantWritten)) {
                return Step::fail("GetCreateTime / GetLastWriteTime don't give the file's times");
            }

            RE::TESFile* withMasters = nullptr;
            for (auto* file : handler->files) {
                if (file && file->masterCount > 0 && !file->masters.empty()) {
                    withMasters = file;
                    break;
                }
            }
            if (!withMasters) {
                return Step::skip("no loaded file has masters");
            }
            alignas(16) std::array<std::byte, sizeof(RE::TESFile)> bytes{};
            std::memcpy(bytes.data(), withMasters, bytes.size());
            auto* copy = reinterpret_cast<RE::TESFile*>(bytes.data());
            copy->masterPtrs = nullptr;
            const bool checked = copy->MastersChecked(&handler->files);
            std::string mismatch;
            std::uint32_t index = 0;
            for (const auto* name : copy->masters) {
                const auto* master = copy->masterPtrs && index < copy->masterCount ? copy->masterPtrs[index] : nullptr;
                if (!name || !master || _stricmp(name, std::string(master->GetFilename()).c_str()) != 0) {
                    mismatch = std::format("master {} '{}' is {}", index, name ? name : "null", master ? std::string(master->GetFilename()) : "missing");
                    break;
                }
                ++index;
            }
            ctx.note("MastersChecked",
                std::format("{} on a copy of {}: {} masters, {}", checked, withMasters->GetFilename(), copy->masterCount, mismatch.empty() ? "each the file it names" : mismatch));
            if (!checked || !mismatch.empty() || index != copy->masterCount) {
                return Step::fail("MastersChecked isn't true on a loaded file, or masterPtrs aren't its masters");
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------- files-core-load

        re::WatchSpec loadFormSpec()
        {
            return { .binding = "TESFile::LoadForm",
                .function = at(REL::VariantID(1183915, 2192544, 0x138950)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec decompressSpec()
        {
            return { .binding = "TESFile::DecompressCurrentForm",
                .function = at(REL::RelocationID(116758, 2192561)),
                .prologues = { "4053564156", "4053564156", "4053564156", "4053564156" } };
        }

        re::WatchSpec clearMastersSpec()
        {
            return { .binding = "TESFile::ClearMasterLists",
                .function = at(REL::VariantID(1471546, 2192564, 0x139570)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec linkIDsSpec()
        {
            return { .binding = "NiStream::SetNumberOfLinkIDs",
                .function = at(REL::VariantID(134524, 2270595, 0x1C3A980)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        constexpr std::uint32_t COMPRESSED = 0x40000;

        /**
         * The checks the load watches keep while each call runs: "ok" or what is wrong.
         */
        void installLoadWatches()
        {
            installAtLoad({ loadFormSpec(), decompressSpec(), clearMastersSpec(), linkIDsSpec() });
            keepText(re::installWatch(loadFormSpec(), true), [](const re::WatchCall& a_call) {
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[0]);
                const auto* form = reinterpret_cast<const RE::TESForm*>(a_call.args[1]);
                if (!file || !form) {
                    return std::string("a null file or form");
                }
                return form->GetFormID() == file->currentform.formID ? std::string("ok")
                                                                     : std::format("form {:08X} for record {:08X}", form->GetFormID(), file->currentform.formID);
            });
            keepText(re::installWatch(decompressSpec(), true), [](const re::WatchCall& a_call) {
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[0]);
                if (!file) {
                    return std::string("a null file");
                }
                if (!(file->currentform.flags & COMPRESSED) || file->currentform.form == GRUP) {
                    return std::string("ok (not compressed)");
                }
                return file->decompressedFormBuffer ? std::string("ok") : std::format("record {:08X} compressed, no decompressed buffer", file->currentform.formID);
            });
            keepText(re::installWatch(clearMastersSpec(), true), [](const re::WatchCall& a_call) {
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[0]);
                if (!file) {
                    return std::string("a null file");
                }
                return file->masters.empty() && file->mastersData.empty() ? std::string("ok") : std::format("{} keeps master names", file->GetFilename());
            });
        }

        /**
         * Judges a load watch by what its after-check kept: every recent call "ok...". A watch that saw no call is noted.
         */
        std::optional<std::string> judgeKept(Context& ctx, const re::WatchSpec& a_spec)
        {
            auto& watch = re::installWatch(a_spec, true);
            return judgeSeen(ctx, a_spec, watch, [](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto text = keptText(a_call);
                if (text.starts_with("ok") || text == "(not kept)") {
                    return std::nullopt;
                }
                return text;
            });
        }

        /**
         * The load path's TESFile and NiStream functions as the engine ran them from plugin load: LoadForm gives the form
         * the record's form ID, DecompressCurrentForm leaves a compressed record's data decompressed, ClearMasterLists
         * empties the lists; SetNumberOfLinkIDs is counted with the count it got.
         */
        Step loadStep(Context& ctx)
        {
            if (const auto failure = firstOf({ judgeKept(ctx, loadFormSpec()), judgeKept(ctx, decompressSpec()), judgeKept(ctx, clearMastersSpec()) })) {
                return Step::fail(*failure);
            }
            auto& links = re::installWatch(linkIDsSpec(), true);
            const auto recent = links.recent();
            ctx.note("NiStream::SetNumberOfLinkIDs",
                std::format("{} calls, the last count {}", links.calls(), recent.empty() ? 0 : static_cast<std::uint32_t>(recent.back().args[1])));
            if (re::installWatch(loadFormSpec(), true).calls() == 0) {
                return Step::fail("TESFile::LoadForm saw no call while the data loaded");
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("R14", "files-core-bsfile", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSFile WriteString(BSFixedStringCS/WCS) on the probe's file (checked on disk), CheckIsGood, AllocateBuffer, ReadUsingExtraFeatures "
                           "(the disk's bytes) and EnableReadThroughStreamer(false) on it opened to read" },
        bsFileStep);

    REBENCH_PROBE("R14", "files-core-streamer", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSSystemFileStreamer::Streamer: the probe's file read through the streamer by its own BSFile reaches RegisterPath, Request(11), "
                           "(og, VR) Request(10), WaitOnSignalCount and (og, VR) RequestAt on that file, and gives the disk's bytes; Enable at startup on "
                           "GetSingleton's object",
            .atLoad = installStreamerWatches },
        streamerStep);

    REBENCH_PROBE("R14", "files-core-system-file", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSSystemFile CopyFileA (the copy on disk, 6 on an existing copy), DoClose (the OS forgets the handle), InvokeErrorCallback (a callback "
                           "of the probe's own gets its arguments; the game's is put back)" },
        systemFileStep);

    REBENCH_PROBE("R14", "files-core-nifile", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "NiFile's default directory, access and create functions against the file system, GetActualFilePosition, and SetFileCreateFunc / "
                           "SetFileAccessFunc (GetFile reaches the function set; null puts the defaults back; the game's are put back)" },
        niFileStep);

    REBENCH_PROBE("R14", "files-core-nistream", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "NiStream SetFilePath, GetNextSearchPath, GetGroupFromID (seeded groups) and RemoveObject (after InsertObject) on a stream of the "
                           "probe's own" },
        niStreamStep);

    REBENCH_PROBE("R14", "files-core-tesfile-own", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESFile's plugin writer (SetFile, StartForm, StartAndEndGroupsForForm, AddChunk, CloseForm, OpenGroup) writes a MISC group and record "
                           "checked on disk; the reader (GetFormAtOffset, CopyCurrentFormToBuffer, GetTESFormNoRet, ChangeBufferSize) reads it back; SetFilename, "
                           "ClearMasterLists, DeleteTES (the file is gone)" },
        tesFileStep);

    REBENCH_PROBE("R14", "files-core-tesfile-loaded", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Fallout4.esm's GetCreateTime / GetLastWriteTime against the OS's times, MastersChecked on a byte copy of a loaded file with masters" },
        tesFileLoadedStep);

    REBENCH_PROBE("R14", "files-core-load", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "TESFile::LoadForm, DecompressCurrentForm, ClearMasterLists and NiStream::SetNumberOfLinkIDs recorded from plugin load, each checked "
                           "while it ran (the form's ID, the decompressed buffer, the emptied master lists)",
            .atLoad = installLoadWatches },
        loadStep);
}

// R14 files/res: BSResource's entry databases (EntryDBBaseUtil's state steps on entries of the probe's own, IEntryDB's
// load and merge steps on a database of the probe's own whose vtable records, its global callback and primary thread),
// the streams GetOrCreateEntryStream / GetOrCreateStream make (an archived mesh, a loose file the probe writes), the
// Archive2 reader stream's contexts on an archived mesh, the Archive2 DataReader on a file of the probe's own,
// SDirectory2's cursor release on a cursor and lock of the probe's own, and load-time watches on the archive index's
// registration and on EntryDB's member steps.

#include <array>
#include <atomic>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r14_files_res
{
    namespace
    {
        using namespace d_common;
        using RE::BSResource::EntryBase;
        using RE::BSResource::EntryDBBaseUtil;
        using RE::BSResource::ErrorCode;
        using RE::BSResource::IEntryDB;

        // archived meshes every runtime has (Fallout4 - Meshes.ba2, zlib-compressed): the first IEntryDB::ExistsIn finds
        constexpr std::array<const char*, 3> MESHES{ "Meshes\\SetDressing\\Park\\ChainHanging01.nif", "Meshes\\SetDressing\\Park\\ChainHanging02.nif", "Meshes\\Marker_Error.nif" };
        constexpr std::string_view NIF_MAGIC = "Gamebryo File Format";

        std::uint32_t& ctrlOf(void* a_entry)
        {
            return *reinterpret_cast<std::uint32_t*>(static_cast<std::byte*>(a_entry) + 0xC);
        }

        /**
         * The first of MESHES the archives' index has (IEntryDB::ExistsIn, tested), or null.
         */
        const char* findMesh()
        {
            for (const auto* path : MESHES) {
                RE::BSResource::ID id{};
                id.GenerateFromPath(path);
                if (IEntryDB::ExistsIn(id)) {
                    return path;
                }
            }
            return nullptr;
        }

        std::filesystem::path probeFile(const char* a_name)
        {
            return std::filesystem::current_path() / "Data" / "REBenchProbe" / a_name;
        }

        /**
         * Writes a_bytes to Data\REBenchProbe\a_name; false when it can't.
         */
        bool writeProbeFile(const char* a_name, const std::string& a_bytes)
        {
            std::error_code error;
            std::filesystem::create_directories(probeFile(a_name).parent_path(), error);
            std::ofstream out{ probeFile(a_name), std::ios::binary | std::ios::trunc };
            out.write(a_bytes.data(), static_cast<std::streamsize>(a_bytes.size()));
            return out.good();
        }

        /**
         * The file's bytes as std::ifstream reads them from disk.
         */
        std::string diskBytes(const std::filesystem::path& a_file)
        {
            std::ifstream in{ a_file, std::ios::binary };
            return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
        }

        // ---- files-res-entry-states: the static state steps on entries of the probe's own (ctrl at +0C)

        struct Transition
        {
            const char* what;
            std::uint32_t before;
            std::uint32_t result;
            std::uint32_t after;
        };

        Step entryStatesStep(Context& ctx)
        {
            std::vector<std::string> wrong;
            const auto check = [&](const Transition& a_want, const std::uint32_t a_result, const std::uint32_t a_after) {
                ctx.note(a_want.what, std::format("{:#010x} -> {:#010x}, result {}", a_want.before, a_after, a_result));
                if (a_result != a_want.result || a_after != a_want.after) {
                    wrong.push_back(
                        std::format("{}: {:#010x} gave {} and {:#010x}, not {} and {:#010x}", a_want.what, a_want.before, a_result, a_after, a_want.result, a_want.after));
                }
            };
            const auto run = [&](const Transition& a_want, auto&& a_call) {
                alignas(8) std::array<std::byte, sizeof(EntryBase)> entry{};
                ctrlOf(entry.data()) = a_want.before;
                const auto result = static_cast<std::uint32_t>(a_call(reinterpret_cast<EntryBase*>(entry.data())));
                check(a_want, result, ctrlOf(entry.data()));
            };
            // a database the steps below never reach (their paths flush only a requested or loading entry)
            alignas(16) std::array<std::byte, sizeof(IEntryDB)> unusedDb{};
            auto& db = *reinterpret_cast<IEntryDB*>(unusedDb.data());

            run({ "PostDemandEntryAction", 0x50000002, 0, 0x30000002 }, [](EntryBase* e) {
                EntryDBBaseUtil::PostDemandEntryAction(e);
                return 0;
            });
            run({ "PostLoadEntryFromQueueAction(count 3)", 0x20000003, 0, 0x30000002 }, &EntryDBBaseUtil::PostLoadEntryFromQueueAction);
            run({ "PostLoadEntryFromQueueAction(count 1)", 0x20000001, 1, 0x40000000 }, &EntryDBBaseUtil::PostLoadEntryFromQueueAction);
            run({ "RequestUserCreateAction(free)", 0x00000002, 1, 0x20000002 }, &EntryDBBaseUtil::RequestUserCreateAction);
            run({ "RequestUserCreateAction(loaded)", 0x40000000, 0, 0x40000000 }, &EntryDBBaseUtil::RequestUserCreateAction);
            run({ "RequestUserCreateAction(requested)", 0x10000000, 6, 0x10000000 }, &EntryDBBaseUtil::RequestUserCreateAction);
            run({ "DemandUserCreateAction(requested)", 0x10000004, 1, 0xA0000004 }, &EntryDBBaseUtil::DemandUserCreateAction);
            run({ "DemandUserCreateAction(demanded)", 0x30000000, 0, 0x30000000 }, &EntryDBBaseUtil::DemandUserCreateAction);
            run({ "TryFailEntryAction(demanded)", 0x30000000, 1, 0x40000000 }, &EntryDBBaseUtil::TryFailEntryAction);
            run({ "TryFailEntryAction(requested)", 0x10000005, 0, 0x50000005 }, &EntryDBBaseUtil::TryFailEntryAction);
            run({ "ForceWaitAction(demanded)", 0x30000000, 1, 0x40000000 }, [&](EntryBase* e) {
                return EntryDBBaseUtil::ForceWaitAction(e, db);
            });
            run({ "ForceWaitAction(free)", 0x00000003, 0, 0x50000003 }, [&](EntryBase* e) {
                return EntryDBBaseUtil::ForceWaitAction(e, db);
            });
            run({ "WaitForEntry(loaded)", 0x40000000, 1, 0x40000000 }, [&](EntryBase* e) {
                return EntryDBBaseUtil::WaitForEntry(e, false, 0, db);
            });
            run({ "WaitForEntry(free)", 0x00000000, 1, 0x00000000 }, [&](EntryBase* e) {
                return EntryDBBaseUtil::WaitForEntry(e, false, 0, db);
            });

            // PostFlushNotify's state at +08: 0 -> 1 once, then Aborted sets 2
            alignas(8) std::array<std::byte, sizeof(IEntryDB::PostFlushNotify)> raw{};
            auto* notify = reinterpret_cast<IEntryDB::PostFlushNotify*>(raw.data());
            const bool first = notify->TryAbort();
            const auto afterFirst = notify->state;
            const bool second = notify->TryAbort();
            notify->Aborted();
            ctx.note("PostFlushNotify", std::format("TryAbort {} (state {}), again {}, Aborted -> state {}", first, afterFirst, second, notify->state));
            if (!first || afterFirst != 1 || second || notify->state != 2) {
                wrong.push_back("PostFlushNotify: TryAbort / Aborted didn't move state 0 -> 1 once, then to 2");
            }
            return wrong.empty() ? Step::pass() : Step::fail(wrong.front());
        }

        // ---- files-res-entrydb-fake: LoadIfSameOrBetter and MergePrioritiesFromTo on a database of the probe's own whose
        //      slots 3 (DoLoadIfSameOrBetter) and 4 (DoMergeLoadsFromTo) record

        struct FakeDbCalls
        {
            void* loadThis = nullptr;
            std::uint32_t loadPriority = 0xFFFFFFFF;
            bool loadAnswer = false;
            void* mergeThis = nullptr;
            std::uint32_t mergeFrom = 0xFFFFFFFF;
            std::uint32_t mergeTo = 0xFFFFFFFF;
        };

        FakeDbCalls g_fake;

        bool fakeDoLoad(void* a_this, const std::uint32_t a_priority)
        {
            g_fake.loadThis = a_this;
            g_fake.loadPriority = a_priority;
            return g_fake.loadAnswer;
        }

        void fakeDoMerge(void* a_this, const std::uint32_t a_from, const std::uint32_t a_to)
        {
            g_fake.mergeThis = a_this;
            g_fake.mergeFrom = a_from;
            g_fake.mergeTo = a_to;
        }

        // one of IEntryDB's eight post-flush queues (EntryBucketQueue at +08, 0x18 each): lock, head, tail
        struct Bucket
        {
            std::uint32_t lock;
            std::uint32_t pad;
            void* head;
            void** tail;
        };

        static_assert(sizeof(Bucket) == 0x18);

        Step entryDbFakeStep(Context& ctx)
        {
            static std::array<void*, 6> vtable{};
            vtable[3] = reinterpret_cast<void*>(&fakeDoLoad);
            vtable[4] = reinterpret_cast<void*>(&fakeDoMerge);
            alignas(16) std::array<std::byte, sizeof(IEntryDB)> raw{};
            *reinterpret_cast<void**>(raw.data()) = vtable.data();
            auto* buckets = reinterpret_cast<Bucket*>(raw.data() + 8);
            for (int i = 0; i < 8; ++i) {
                buckets[i].tail = &buckets[i].head;
            }
            auto* db = reinterpret_cast<IEntryDB*>(raw.data());

            g_fake = {};
            g_fake.loadAnswer = true;
            const bool yes = db->LoadIfSameOrBetter(5, false);
            const auto yesSeen = g_fake;
            g_fake = {};
            const bool no = db->LoadIfSameOrBetter(6, false);
            const auto noSeen = g_fake;
            ctx.note("LoadIfSameOrBetter", std::format("slot 3 true -> {} (priority {}), slot 3 false -> {} (priority {})", yes, yesSeen.loadPriority, no, noSeen.loadPriority));
            if (!yes || yesSeen.loadThis != db || yesSeen.loadPriority != 5 || no || noSeen.loadPriority != 6) {
                return Step::fail("LoadIfSameOrBetter didn't call DoLoadIfSameOrBetter(priority) and return its answer");
            }

            // a notification of the probe's own in priority 2's queue: merging 2 into 0 moves it to 0's
            alignas(8) std::array<std::byte, sizeof(IEntryDB::PostFlushNotify)> notifyRaw{};
            auto* notify = reinterpret_cast<IEntryDB::PostFlushNotify*>(notifyRaw.data());
            buckets[2].head = notify;
            buckets[2].tail = reinterpret_cast<void**>(&notify->next);
            g_fake = {};
            db->MergePrioritiesFromTo(2, 0);
            ctx.note("MergePrioritiesFromTo(2, 0)",
                std::format("slot 4 ({}, {}), queue 0 head {}, queue 2 head {}",
                    g_fake.mergeFrom,
                    g_fake.mergeTo,
                    buckets[0].head == notify ? "the notify" : "other",
                    buckets[2].head ? "set" : "empty"));
            if (g_fake.mergeThis != db || g_fake.mergeFrom != 2 || g_fake.mergeTo != 0) {
                return Step::fail("MergePrioritiesFromTo didn't call DoMergeLoadsFromTo(2, 0)");
            }
            if (buckets[0].head != notify || buckets[2].head || buckets[2].tail != &buckets[2].head) {
                return Step::fail("MergePrioritiesFromTo(2, 0) didn't move priority 2's notification into priority 0's queue");
            }
            return Step::pass();
        }

        // ---- files-res-entrydb-globals: the request-queued callback slot and the primary loading thread

        std::atomic<std::uint32_t> g_callbackCalls{ 0 };

        void probeCallback()
        {
            g_callbackCalls.fetch_add(1);
        }

        Step entryDbGlobalsStep(Context& ctx)
        {
            const auto before = IEntryDB::GetRequestQueuedCB();
            const auto old = IEntryDB::SetRequestQueuedCB(&probeCallback);
            const auto during = IEntryDB::GetRequestQueuedCB();
            const auto back = IEntryDB::SetRequestQueuedCB(old);
            const auto after = IEntryDB::GetRequestQueuedCB();
            ctx.note("request-queued callback",
                std::format("{:p}, Set gave {:p} back, {:p} while set", reinterpret_cast<void*>(before), reinterpret_cast<void*>(old), reinterpret_cast<void*>(during)));
            if (!before || old != before || during != &probeCallback || back != &probeCallback || after != before) {
                return Step::fail("GetRequestQueuedCB and SetRequestQueuedCB don't agree on the callback slot");
            }

            // QIsPrimaryLoadingThread and QCanRequestWait (tested) read the thread ID SetPrimaryLoadingThreadID writes
            const auto self = REX::W32::GetCurrentThreadId();
            if (!IEntryDB::QIsPrimaryLoadingThread()) {
                ctx.note("primary loading thread", "not the game thread: SetPrimaryLoadingThreadID left alone");
                return Step::pass();
            }
            IEntryDB::SetPrimaryLoadingThreadID(self ^ 0x40000000);
            const bool primaryOther = IEntryDB::QIsPrimaryLoadingThread();
            const bool waitOther = IEntryDB::QCanRequestWait();
            IEntryDB::SetPrimaryLoadingThreadID(self);
            const bool primaryBack = IEntryDB::QIsPrimaryLoadingThread();
            ctx.note("primary loading thread", std::format("another ID: primary {}, can wait {}; back: primary {}", primaryOther, waitOther, primaryBack));
            if (primaryOther || !waitOther || !primaryBack) {
                return Step::fail("SetPrimaryLoadingThreadID didn't change the thread QIsPrimaryLoadingThread compares with");
            }
            return Step::pass();
        }

        // ---- files-res-entry-stream: the streams of an archived mesh and of a loose file of the probe's own

        constexpr const char* LOOSE = "REBenchProbe\\files_res_loose.txt";

        Step entryStreamStep(Context& ctx)
        {
            const auto* mesh = findMesh();
            if (!mesh) {
                return Step::skip("none of the probe's meshes is in the archives' index");
            }
            auto* location = RE::BSResource::GlobalLocations::GetSingleton();
            if (!location) {
                return Step::fail("no GlobalLocations");
            }
            {
                EntryBase entry{};
                entry.name.GenerateFromPath(mesh);
                RE::BSTSmartPointer<RE::BSResource::Stream> stream;
                const auto error = EntryDBBaseUtil::GetOrCreateEntryStream(&entry, mesh, location, stream);
                const auto name = stream ? className(stream.get()) : std::string("none");
                ctx.note("GetOrCreateEntryStream",
                    std::format("{}: error {}, {}, entry's stream {}", mesh, std::to_underlying(error), name, entry.stream.get() == stream.get() ? "the same" : "another"));
                if (error != ErrorCode::kNone || name != "BSResource::Archive2::ReaderStream" || entry.stream.get() != stream.get()) {
                    return Step::fail("GetOrCreateEntryStream didn't give the archived mesh's reader stream to the entry and the result");
                }
            }
            {
                RE::BSTSmartPointer<RE::BSResource::Stream> stream;
                const auto error = IEntryDB::GetOrCreateStream(mesh, *location, stream);
                const auto name = stream ? className(stream.get()) : std::string("none");
                ctx.note("GetOrCreateStream(archived)", std::format("error {}, {}", std::to_underlying(error), name));
                if (error != ErrorCode::kNone || name != "BSResource::Archive2::ReaderStream") {
                    return Step::fail("GetOrCreateStream didn't give the archived mesh's reader stream");
                }
            }
            // a loose file the index doesn't have: the first call makes it through the location into the result and adds
            // it to the index, the second finds it there. The location is GlobalPaths, which puts each of its search paths
            // (Data's among them) before the name, as the engine's own BSResource::GetOrCreateStream does
            const RemoveOnExit cleanup{ probeFile("files_res_loose.txt") };
            const std::string text = "REBenchProbe files/res loose file\n";
            if (!writeProbeFile("files_res_loose.txt", text)) {
                return Step::fail("couldn't write Data\\REBenchProbe\\files_res_loose.txt");
            }
            auto* paths = RE::BSResource::GlobalPaths::GetSingleton();
            if (!paths) {
                return Step::fail("no GlobalPaths");
            }
            const auto readAll = [&](const RE::BSTSmartPointer<RE::BSResource::Stream>& a_stream) {
                std::string bytes(text.size() + 8, '\0');
                std::uint64_t got = 0;
                if (a_stream && a_stream->DoOpen() == ErrorCode::kNone) {
                    a_stream->DoRead(bytes.data(), bytes.size(), got);
                    a_stream->DoClose();
                }
                bytes.resize(static_cast<std::size_t>(got));
                return bytes;
            };
            RE::BSTSmartPointer<RE::BSResource::Stream> first;
            const auto firstError = IEntryDB::GetOrCreateStream(LOOSE, *paths, first);
            const auto firstRead = readAll(first);
            RE::BSTSmartPointer<RE::BSResource::Stream> second;
            const auto secondError = IEntryDB::GetOrCreateStream(LOOSE, *paths, second);
            const auto secondRead = readAll(second);
            const auto disk = diskBytes(probeFile("files_res_loose.txt"));
            ctx.note("GetOrCreateStream(loose)",
                std::format("first: error {}, {}, {} bytes read; second: error {}, {}, {} bytes read; on disk {} bytes",
                    std::to_underlying(firstError),
                    first ? className(first.get()) : "none",
                    firstRead.size(),
                    std::to_underlying(secondError),
                    second ? className(second.get()) : "none",
                    secondRead.size(),
                    disk.size()));
            if (firstError != ErrorCode::kNone || !first || firstRead != disk) {
                return Step::fail("the loose file's first GetOrCreateStream didn't give a stream with the file's bytes on disk");
            }
            if (secondError != ErrorCode::kNone || !second || secondRead != disk) {
                return Step::fail("the loose file's second GetOrCreateStream (from the index) didn't give a stream with the file's bytes on disk");
            }
            return Step::pass();
        }

        // ---- files-res-reader-stream: an archived mesh's ReaderStream (zlib), opened by BSResourceNiBinaryStream

        using RE::BSResource::Archive2::ReaderStream;

        Step readerStreamStep(Context& ctx)
        {
            const auto* mesh = findMesh();
            if (!mesh) {
                return Step::skip("none of the probe's meshes is in the archives' index");
            }
            RE::BSResourceNiBinaryStream first{ mesh };
            RE::BSResourceNiBinaryStream second{ mesh };
            RE::BSResourceNiBinaryStream third{ mesh };
            if (!first.good() || !second.good() || !third.good() || className(first.stream.get()) != "BSResource::Archive2::ReaderStream") {
                return Step::skip(std::format("{} didn't open as an archive's reader stream", mesh));
            }
            auto* a = static_cast<ReaderStream*>(first.stream.get());
            auto* b = static_cast<ReaderStream*>(second.stream.get());
            auto* c = static_cast<ReaderStream*>(third.stream.get());
            if (!a->IsCompressedStandard()) {
                return Step::skip(std::format("{} isn't zlib-compressed in its archive", mesh));
            }
            std::array<char, 64> whole{};
            std::uint64_t wholeRead = 0;
            const auto wholeError = b->StandardRead(whole.data(), whole.size(), wholeRead);
            std::array<char, 20> start{};
            std::uint64_t startRead = 0;
            const auto startError = a->StandardRead(start.data(), start.size(), startRead);
            std::uint64_t pos = 0;
            const auto seekError = a->StandardSeek(10, pos);
            std::array<char, 16> later{};
            std::uint64_t laterRead = 0;
            a->StandardRead(later.data(), later.size(), laterRead);
            ctx.note("StandardRead",
                std::format("'{}' ({} bytes, error {}), 64 bytes: error {}",
                    std::string_view(start.data(), startRead),
                    startRead,
                    std::to_underlying(startError),
                    std::to_underlying(wholeError)));
            const bool laterSame = laterRead == later.size() && std::memcmp(later.data(), whole.data() + 30, later.size()) == 0;
            ctx.note("StandardSeek(10)", std::format("error {}, position {}, the next 16 bytes the file's from byte 30 {}", std::to_underlying(seekError), pos, laterSame));
            if (startError != ErrorCode::kNone || std::string_view(start.data(), startRead) != NIF_MAGIC || wholeRead != whole.size()) {
                return Step::fail("StandardRead didn't give the NIF's first bytes ('Gamebryo File Format')");
            }
            // a_pos is the context's count of the bytes seeks skipped (+0xAC): StandardRead's 20 bytes aren't in it
            if (seekError != ErrorCode::kNone || pos != 10 || !laterSame) {
                return Step::fail("StandardSeek(10) after 20 bytes read didn't skip to byte 30, or didn't give 10 bytes skipped");
            }

            const auto flags = a->GetMember(&ReaderStream::flags);
            const auto* context = a->GetMember(&ReaderStream::standardCtx);
            const auto platform = a->CreatePlatformContext();
            a->DestroyPlatformContext();
            ctx.note("platform context", std::format("CreatePlatformContext error {}", std::to_underlying(platform)));
            if (platform != ErrorCode::kUnsupported || a->GetMember(&ReaderStream::flags) != flags || a->GetMember(&ReaderStream::standardCtx) != context) {
                return Step::fail("CreatePlatformContext / DestroyPlatformContext weren't PC's no-ops (kUnsupported, nothing changed)");
            }

            c->DestroyStandardContext();
            const auto* destroyed = c->GetMember(&ReaderStream::standardCtx);
            const auto created = c->CreateStandardContext();
            const auto* made = c->GetMember(&ReaderStream::standardCtx);
            ctx.note("standard context",
                std::format("destroyed -> {}, CreateStandardContext error {} -> {}", destroyed ? "kept" : "null", std::to_underlying(created), made ? "set" : "null"));
            if (destroyed || created != ErrorCode::kNone || !made) {
                return Step::fail("DestroyStandardContext didn't clear standardCtx, or CreateStandardContext didn't make one");
            }
            return Step::pass();
        }

        // ---- files-res-data-reader: Archive2's DataReader over a file of the probe's own (two names, then data at 100)

        using RE::BSResource::Archive2::DataReader;

        Step dataReaderStep(Context& ctx)
        {
            const RemoveOnExit cleanup{ probeFile("files_res_reader.bin") };
            std::string bytes;
            bytes += std::string("\x05\x00hello", 7) + std::string(
                                                           "\x03\x00"
                                                           "abc",
                                                           5);
            bytes.resize(100, 'x');
            for (int i = 0; i < 128; ++i) {
                bytes.push_back(static_cast<char>(i * 7 + 3));
            }
            if (!writeProbeFile("files_res_reader.bin", bytes)) {
                return Step::fail("couldn't write Data\\REBenchProbe\\files_res_reader.bin");
            }
            const auto disk = diskBytes(probeFile("files_res_reader.bin"));
            RE::BSResourceNiBinaryStream file{ "REBenchProbe\\files_res_reader.bin" };
            if (!file.good() || disk.size() != bytes.size()) {
                return Step::fail("the probe's file didn't open as a loose file");
            }

            // the loaders in storage of the probe's own (never destroyed: their buffer is the probe's, not a scrap buffer)
            std::vector<char> dataBuffer(0x100000), stringBuffer(0x100000);
            alignas(8) std::array<std::byte, sizeof(DataReader::DataLoader)> dataRaw{};
            alignas(8) std::array<std::byte, sizeof(DataReader::StringLoader)> stringRaw{};
            auto* data = reinterpret_cast<DataReader::DataLoader*>(dataRaw.data());
            auto* strings = reinterpret_cast<DataReader::StringLoader*>(stringRaw.data());
            *reinterpret_cast<void**>(&data->buffer) = dataBuffer.data();
            data->initialPosition = data->position = 100;
            *reinterpret_cast<void**>(&strings->buffer) = stringBuffer.data();
            strings->totalStrings = 2;

            DataReader reader{};
            reader.stream = file.stream;
            reader.dataLoader = data;
            reader.stringLoader = strings;

            const auto current = [&] {
                return std::string(reader.QCurrentString() ? reader.QCurrentString() : "", reader.QCurrentStringLength());
            };
            const auto reset = reader.Reset();
            const auto firstName = current();
            const bool inLoader = reader.QCurrentString() == strings->currentString;
            const auto next = reader.NextString();
            const auto secondName = current();
            const auto past = reader.NextString();
            ctx.note("names",
                std::format("Reset {} '{}' (in the loader {}), NextString {} '{}', past the end {}",
                    std::to_underlying(reset),
                    firstName,
                    inLoader,
                    std::to_underlying(next),
                    secondName,
                    std::to_underlying(past)));
            if (reset != ErrorCode::kNone || firstName != "hello" || !inLoader || next != ErrorCode::kNone || secondName != "abc") {
                return Step::fail("Reset / NextString / QCurrentString / QCurrentStringLength didn't give the file's two names");
            }

            std::array<char, 32> got{};
            const auto getError = reader.GetData(got.data(), got.size());
            std::array<char, 16> more{};
            const auto loaderError = data->GetData(reader.stream, more.data(), more.size());
            reader.Reset();
            std::array<char, 8> again{};
            reader.GetData(again.data(), again.size());
            ctx.note("data", std::format("GetData {}, DataLoader::GetData {}", std::to_underlying(getError), std::to_underlying(loaderError)));
            if (getError != ErrorCode::kNone || std::memcmp(got.data(), disk.data() + 100, got.size()) != 0) {
                return Step::fail("DataReader::GetData didn't give the file's bytes at 100");
            }
            if (loaderError != ErrorCode::kNone || std::memcmp(more.data(), disk.data() + 132, more.size()) != 0) {
                return Step::fail("DataLoader::GetData didn't go on with the file's bytes at 132");
            }
            if (std::memcmp(again.data(), disk.data() + 100, again.size()) != 0) {
                return Step::fail("Reset didn't put the data loader back at its initial position");
            }

            // StringLoader::NextString straight, from its start again
            strings->nextStringIndex = 0;
            strings->position = 0;
            strings->ioBufferPos = strings->ioBufferEnd = 0;
            const auto direct = strings->NextString(reader.stream);
            const std::string directName(strings->currentString, strings->currentStringLength);
            DataReader empty{};
            const auto* none = empty.QCurrentString();
            const auto noneLength = empty.QCurrentStringLength();
            const auto noneNext = empty.NextString();
            ctx.note("without a string loader", std::format("QCurrentString {}, length {}, NextString {}", none ? "set" : "null", noneLength, std::to_underlying(noneNext)));
            if (direct != ErrorCode::kNone || directName != "hello") {
                return Step::fail("StringLoader::NextString didn't read the first name");
            }
            if (none || noneLength != 0 || noneNext != ErrorCode::kUnsupported) {
                return Step::fail("a reader without a string loader didn't answer null, 0 and kUnsupported");
            }
            return Step::pass();
        }

        // ---- files-res-sdirectory-release: a cursor and an index lock of the probe's own (1.11.x: index at 178, lock at 7058)

        Step releaseStep(Context& ctx)
        {
            using RE::BSResource::SDirectory2::HandlePolicy;
            const std::size_t indexAt = REL::Module::IsAE() ? 0x178 : 0x170;
            const std::size_t lockAt = REL::Module::IsAE() ? 0x7058 : 0x1C58;
            std::vector<std::byte> index(0x7100);
            auto* lock = reinterpret_cast<RE::BSReadWriteLock*>(index.data() + lockAt);
            const auto cursorWith = [&](std::array<std::byte, 0x200>& a_cursor) {
                a_cursor.fill(std::byte{ 0 });
                *reinterpret_cast<void**>(a_cursor.data() + indexAt) = index.data();
                *reinterpret_cast<std::uint32_t*>(a_cursor.data() + 0x140) = 2;
                for (int i = 0; i < 2; ++i) {
                    *reinterpret_cast<std::uint64_t*>(a_cursor.data() + 8 + 16 * i) = 0x1234 + i;
                    *reinterpret_cast<std::uint32_t*>(a_cursor.data() + 0x100 + 4 * i) = 7 + i;
                }
                return reinterpret_cast<RE::BSResource::SDirectory2::Cursor*>(a_cursor.data());
            };
            const auto pathCleared = [](const std::array<std::byte, 0x200>& a_cursor) {
                return *reinterpret_cast<const std::uint32_t*>(a_cursor.data() + 0x140) == 0 && *reinterpret_cast<const std::uint64_t*>(a_cursor.data() + 8) == 0 &&
                       *reinterpret_cast<const std::uint32_t*>(a_cursor.data() + 0x104) == 0;
            };
            HandlePolicy::ReleaseReader(nullptr);
            HandlePolicy::ReleaseWriter(nullptr);

            std::array<std::byte, 0x200> reading{};
            auto* cursor = cursorWith(reading);
            lock->lock_read();
            const bool heldRead = !lock->try_lock_write();
            HandlePolicy::ReleaseReader(cursor);
            const bool freeAfterRead = lock->try_lock_write();
            if (freeAfterRead) {
                lock->unlock_write();
            }
            ctx.note("ReleaseReader", std::format("read lock held {}, a write lock after {}, path cleared {}", heldRead, freeAfterRead, pathCleared(reading)));
            if (!heldRead || !freeAfterRead || !pathCleared(reading)) {
                return Step::fail("ReleaseReader didn't release the cursor's read lock and clear its path");
            }

            std::array<std::byte, 0x200> writing{};
            cursor = cursorWith(writing);
            lock->lock_write();
            const bool heldWrite = lock->IsWritingThread();
            HandlePolicy::ReleaseWriter(cursor);
            const bool freeAfterWrite = !lock->IsWritingThread() && lock->try_lock_read();
            if (freeAfterWrite) {
                lock->unlock_read();
            }
            ctx.note("ReleaseWriter", std::format("write lock held {}, free after {}, path cleared {}", heldWrite, freeAfterWrite, pathCleared(writing)));
            if (!heldWrite || !freeAfterWrite || !pathCleared(writing)) {
                return Step::fail("ReleaseWriter didn't release the cursor's write lock and clear its path");
            }
            return Step::pass();
        }

        // ---- files-res-id-converters (1.11.x only): the static ArchiveIDConverter (1.11.240 ID 4782963)

        Step idConvertersStep(Context& ctx)
        {
            if (!REL::Module::IsAE()) {
                return Step::skip("the ID converters are 1.11.x's only");
            }
            const auto* mesh = findMesh();
            if (!mesh) {
                return Step::skip("none of the probe's meshes is in the archives' index");
            }
            const REL::Relocation<RE::BSResource::ArchiveIDConverter*> instance{ REL::RelocationID(0, 0, 0, 4782963) };
            auto* converter = instance.get();
            const auto type = className(converter);
            const auto previous = converter->previous ? className(converter->previous) : std::string("none");
            ctx.note("instance", std::format("{}, previous {}", type, previous));
            if (type != "BSResource::ArchiveIDConverter" || *reinterpret_cast<std::uintptr_t*>(converter) != RE::VTABLE::BSResource__ArchiveIDConverter[0].address()) {
                return Step::fail("1.11.240's ID 4782963 isn't an ArchiveIDConverter with its vtable");
            }
            // the name goes into a 260-character static string: its buffer at 0, a pointer at 108, the capacity at 112
            alignas(8) std::array<char, 0x120> name{};
            RE::BSResource::ID id{};
            id.GenerateFromPath(mesh);
            const bool found = converter->Unk_01(id, name.data());
            const std::string got(name.data());
            ctx.note("Unk_01", std::format("{} -> {} '{}'", mesh, found, got));
            const auto lower = [](std::string a_text) {
                for (auto& c : a_text) {
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    c = c == '/' ? '\\' : c;
                }
                return a_text;
            };
            const auto want = lower(mesh);
            const auto file = want.substr(want.rfind('\\') + 1);
            if (!found || lower(got).find(file) == std::string::npos) {
                return Step::fail("ArchiveIDConverter's slot 1 didn't name the archived mesh by its ID");
            }
            return Step::pass();
        }

        // ---- load-time watches: the archive index's registration and EntryDB's member steps

        std::uintptr_t at(const REL::RelocationID a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        re::WatchSpec addDataFileSpec()
        {
            return { .binding = "BSResource::Archive2::Index::AddDataFile",
                .function = at(REL::RelocationID(270048, 2269366)),
                .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        re::WatchSpec addDataFromReaderSpec()
        {
            return { .binding = "BSResource::Archive2::Index::AddDataFromReader",
                .function = at(REL::RelocationID(960903, 2269367)),
                .prologues = { "488BC444894018", "48895C2408", "48895C2408", "488BC444894018" } };
        }

        re::WatchSpec requestEntrySpec()
        {
            return { .binding = "BSResource::EntryDBBaseUtil::RequestEntryAction",
                .function = at(REL::RelocationID(807736, 2269457)),
                .prologues = { "44894C2420", "44894C2420", "44894C2420", "44894C2420" } };
        }

        re::WatchSpec demandEntrySpec()
        {
            return { .binding = "BSResource::EntryDBBaseUtil::DemandEntryAction",
                .function = at(REL::RelocationID(1125456, 2269458)),
                .prologues = { "4889542410", "4889542410", "4889542410", "4889542410" } };
        }

        re::WatchSpec loadFromQueueSpec()
        {
            return { .binding = "BSResource::EntryDBBaseUtil::LoadEntryFromQueueAction",
                .function = at(REL::RelocationID(990737, 2269461)),
                .prologues = { "4889542410", "4889542410", "4889542410", "4889542410" } };
        }

        using RE::BSResource::Archive2::Index;

        /**
         * Kept for each AddDataFile call while it runs: the index's class, whether dataFiles[a_index] is the call's
         * stream after it, and whether dataFileNameIDs[a_index] is the call's name.
         */
        void keepAddDataFile(re::Watch& a_watch)
        {
            keepText(a_watch, [](const re::WatchCall& a_call) {
                auto* index = reinterpret_cast<Index*>(a_call.args[0]);
                const auto* stream = reinterpret_cast<const RE::BSTSmartPointer<RE::BSResource::Stream>*>(a_call.args[1]);
                const auto* name = reinterpret_cast<const RE::BSResource::ID*>(a_call.args[2]);
                const auto slot = static_cast<std::uint32_t>(a_call.args[3]);
                const auto type = className(index);
                if (type != "BSResource::Archive2::Index" || slot >= 256 || !stream || !name) {
                    return std::format("{} slot {}", type, slot);
                }
                const bool same = index->GetMember(&Index::dataFiles)[slot].get() == stream->get();
                const bool named = index->GetMember(&Index::dataFileNameIDs)[slot] == *name;
                return std::format("index slot {} stream {} name {}", slot, same ? "kept" : "other", named ? "kept" : "other");
            });
        }

        void keepIndexClass(re::Watch& a_watch)
        {
            keepText(a_watch, [](const re::WatchCall& a_call) {
                return className(reinterpret_cast<const void*>(a_call.args[0]));
            });
        }

        /**
         * Kept for each EntryDB member step while it runs: the class of the database the step's `this` is in (EntryDB's
         * EntryDBBaseUtil is at 0x100, past IEntryDB and the cache's alignment).
         */
        void keepDatabaseClass(re::Watch& a_watch)
        {
            keepText(a_watch, [](const re::WatchCall& a_call) {
                return className(reinterpret_cast<const void*>(a_call.args[0] - 0x100));
            });
        }

        /**
         * Whether a mod keeps the archives' data files outside the Index AddDataFile was called on: the Index has files
         * (dataFileCount) but none of its own name IDs is set. Addictol's Archive Limits (1.11.240) does that.
         */
        bool dataFilesKeptElsewhere(const re::Watch& a_files)
        {
            const auto calls = a_files.recent();
            if (calls.empty()) {
                return false;
            }
            auto* index = reinterpret_cast<Index*>(calls.back().args[0]);
            if (className(index) != "BSResource::Archive2::Index") {
                return false;
            }
            const auto count = index->GetMember(&Index::dataFileCount);
            const auto& ids = index->GetMember(&Index::dataFileNameIDs);
            const auto known = std::min<std::uint32_t>(count, static_cast<std::uint32_t>(std::size(ids)));
            for (std::uint32_t i = 0; i < known; ++i) {
                if (ids[i] != RE::BSResource::ID{}) {
                    return false;
                }
            }
            return known > 0;
        }

        Step archiveRegisterStep(Context& ctx)
        {
            auto& files = re::installWatch(addDataFileSpec(), true);
            auto& readers = re::installWatch(addDataFromReaderSpec(), true);
            if (files.written() && readers.written() && files.calls() == 0 && readers.calls() == 0) {
                return Step::skip("no archive registered after the bench loaded (the startup archives come before it)");
            }
            // AddDataFromReader's caller calls AddDataFile next with the same index and reader in the same frame: each
            // call's text comes from its own watch
            // where a mod keeps the data files in arrays of its own (Addictol's Archive Limits), dataFiles[index] isn't
            // where AddDataFile puts them: noted, not judged
            std::optional<std::string> whyFiles;
            if (dataFilesKeptElsewhere(files)) {
                ctx.note(std::string(addDataFileSpec().binding),
                    std::format("{} calls; not judged: the Index's own data-file IDs are all empty, a mod (Addictol's Archive Limits) keeps the files "
                                "in arrays of its own",
                        files.calls()));
            } else {
                whyFiles = judgeSeen(ctx, addDataFileSpec(), files, [&files](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto text = keptText(files, a_call);
                    if (!text.starts_with("index ") || text.find("stream kept") == std::string::npos) {
                        return "the call's stream isn't in dataFiles[index] after it: " + text;
                    }
                    return std::nullopt;
                });
            }
            const auto whyReaders = judgeSeen(ctx, addDataFromReaderSpec(), readers, [&readers](const re::WatchCall& a_call) -> std::optional<std::string> {
                if (const auto text = keptText(readers, a_call); text != "BSResource::Archive2::Index") {
                    return "called on a " + text;
                }
                if (static_cast<std::uint32_t>(a_call.result) != 0) {
                    return std::format("returned error {}", static_cast<std::uint32_t>(a_call.result));
                }
                return std::nullopt;
            });
            if (const auto why = firstOf({ whyFiles, whyReaders })) {
                return Step::fail(*why);
            }
            return Step::pass();
        }

        Step entryDbMembersStep(Context& ctx)
        {
            const std::array specs{ requestEntrySpec(), demandEntrySpec(), loadFromQueueSpec() };
            std::vector<std::optional<std::string>> whys;
            std::uint32_t seen = 0;
            for (const auto& spec : specs) {
                auto& watch = re::installWatch(spec, true);
                seen += watch.calls();
                const bool isDemand = spec.binding == demandEntrySpec().binding;
                whys.push_back(judgeSeen(ctx, spec, watch, [&watch, isDemand](const re::WatchCall& a_call) -> std::optional<std::string> {
                    // the demangler leaves a template's name decorated: EntryDB<...> may come as .?AV?$EntryDB@...
                    if (const auto text = keptText(watch, a_call); !text.starts_with("BSResource::EntryDB<") && !text.starts_with(".?AV?$EntryDB@")) {
                        return "this - 0x100 isn't an EntryDB: " + text;
                    }
                    const auto error = static_cast<ErrorCode>(static_cast<std::uint32_t>(a_call.result));
                    if (isDemand && error != ErrorCode::kNone && error != ErrorCode::kNotExist) {
                        return std::format("the demand step gave error {}, neither kNone nor kNotExist", std::to_underlying(error));
                    }
                    return std::nullopt;
                }));
            }
            if (seen == 0) {
                return Step::skip("no EntryDB step ran since the bench loaded");
            }
            if (const auto why = firstOf(whys)) {
                return Step::fail(*why);
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("R14", "files-res-entry-states", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "EntryDBBaseUtil's static state steps (PostDemand, PostLoadFromQueue, RequestUserCreate, DemandUserCreate, TryFail, ForceWait, "
                           "WaitForEntry) on entries of the probe's own: each moves ctrl as the exes' code does; PostFlushNotify TryAbort / Aborted" },
        entryStatesStep);

    REBENCH_PROBE("R14", "files-res-entrydb-fake", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "IEntryDB::LoadIfSameOrBetter and MergePrioritiesFromTo on a database of the probe's own whose slots 3 and 4 record: the "
                           "slot calls, the answer handed back, a notification moved from priority 2's queue to 0's" },
        entryDbFakeStep);

    REBENCH_PROBE("R14", "files-res-entrydb-globals", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "IEntryDB's request-queued callback (GetRequestQueuedCB against SetRequestQueuedCB's answer, put back) and "
                           "SetPrimaryLoadingThreadID against QIsPrimaryLoadingThread / QCanRequestWait (tested), put back" },
        entryDbGlobalsStep);

    REBENCH_PROBE("R14", "files-res-entry-stream", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "EntryDBBaseUtil::GetOrCreateEntryStream and IEntryDB::GetOrCreateStream for an archived mesh (a ReaderStream, the entry's "
                           "too); GetOrCreateStream through GlobalPaths for Data\\REBenchProbe\\files_res_loose.txt (written, deleted): both calls' streams read "
                           "the disk bytes" },
        entryStreamStep);

    REBENCH_PROBE("R14", "files-res-reader-stream", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Archive2::ReaderStream on an archived zlib mesh: StandardRead gives 'Gamebryo File Format', StandardSeek moves past bytes "
                           "another stream reads, the platform context calls are PC's no-ops, Destroy/CreateStandardContext clear and make standardCtx" },
        readerStreamStep);

    REBENCH_PROBE("R14", "files-res-data-reader", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Archive2::DataReader over Data\\REBenchProbe\\files_res_reader.bin (written, deleted): Reset / NextString / QCurrentString(Length) "
                           "give its two names, GetData and DataLoader::GetData its bytes at 100 (std::ifstream), StringLoader::NextString straight" },
        dataReaderStep);

    REBENCH_PROBE("R14", "files-res-sdirectory-release", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "SDirectory2::HandlePolicy ReleaseReader / ReleaseWriter on a cursor and index lock of the probe's own: the lock taken by "
                           "BSReadWriteLock (tested) is free after (try_lock_write / IsWritingThread), the cursor's path is cleared, null is a no-op" },
        releaseStep);

    REBENCH_PROBE("R14", "files-res-id-converters", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "1.11.x only: the static ArchiveIDConverter (ID 4782963) by RTTI and vtable, its slot 1 names an archived mesh by the ID "
                           "IEntryDB::ExistsIn (tested) found" },
        idConvertersStep);

    REBENCH_PROBE("R14", "files-res-archive-register", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "Archive2::Index AddDataFile / AddDataFromReader while archives register after the bench loads (start watches at load): "
                           "the index's class, the stream in dataFiles[index] after the call, kNone",
            .atLoad =
                [] {
                    keepAddDataFile(re::installWatch(addDataFileSpec(), true));
                    keepIndexClass(re::installWatch(addDataFromReaderSpec(), true));
                } },
        archiveRegisterStep);

    REBENCH_PROBE("R14", "files-res-entrydb-members", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "EntryDBBaseUtil's member steps RequestEntryAction, DemandEntryAction and LoadEntryFromQueueAction as the loaders run them (start "
                           "watches at load): each call's this is an EntryDB's base at +0x100 by RTTI, and the demand step gives kNone or kNotExist",
            .atLoad =
                [] {
                    keepDatabaseClass(re::installWatch(requestEntrySpec(), true));
                    keepDatabaseClass(re::installWatch(demandEntrySpec(), true));
                    keepDatabaseClass(re::installWatch(loadFromQueueSpec(), true));
                } },
        entryDbMembersStep);
}

// R14 files (misc share): the data load's steps and record parsers (watched from plugin load), localized text,
// TESFileArray's shared lists, the string pool's and the form factories' visitors, BSFixedString::QEmptyString,
// BSModelDB::HandleListHead::Clear, BSFaceGenDB::FG's traits and NiExtraData's stream factory.

#include <array>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "REL/Guarded.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DSites.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r14_files_misc
{
    namespace
    {
        using namespace d_common;

        /**
         * What a load-time watch saw, gathered while each call runs (its arguments point at live data only then):
         * the calls, the first one that broke a rule, and up to 2048 short records of the calls.
         */
        struct Tally
        {
            std::mutex lock;
            std::uint64_t calls = 0;
            std::uint64_t matched = 0;
            std::string firstBad;
            std::vector<std::string> seen;

            void bad(std::string a_why)
            {
                if (firstBad.empty()) {
                    firstBad = std::move(a_why);
                }
            }

            void keep(std::string a_text)
            {
                if (seen.size() < 2048) {
                    seen.push_back(std::move(a_text));
                }
            }
        };

        enum Tallied : std::size_t
        {
            kConstructObjectList,
            kRegisterArchives,
            kPrecache,
            kILLoadChunk,
            kItemsLoad,
            kLoadFlags,
            kIntoArrays,
            kTallies
        };

        Tally& tally(const Tallied a_which)
        {
            static std::array<Tally, kTallies> tallies;
            return tallies[a_which];
        }

        std::string fileName(const std::uint64_t a_file)
        {
            const auto* file = reinterpret_cast<const RE::TESFile*>(a_file);
            return file ? std::string(file->GetFilename()) : std::string("null");
        }

        bool sameName(const std::string& a_lhs, const std::string_view a_rhs)
        {
            return a_lhs.size() == a_rhs.size() && _strnicmp(a_lhs.c_str(), a_rhs.data(), a_rhs.size()) == 0;
        }

        /**
         * Whether a_object is a TESModel by its vtable's RTTI: the complete object's class hierarchy has TESModel at the
         * locator's offset. A form's TESModel base (a STAT's, a WEAP's) names the form's class, not a model's, so the class
         * name alone can't tell. Every read is guarded.
         */
        bool isModel(const void* a_object)
        {
            // MSVC's TypeDescriptor: the type_info vtable pointer, a spare pointer, then the decorated name
            constexpr std::uintptr_t NAME_AT = 0x10;
            constexpr std::string_view MODEL = ".?AVTESModel@@";
            const auto vtable = a_object ? REL::guarded_read<std::uintptr_t>(a_object) : std::nullopt;
            const auto colAddress = vtable && *vtable > sizeof(std::uintptr_t) ? REL::guarded_read<std::uintptr_t>(*vtable - sizeof(std::uintptr_t)) : std::nullopt;
            const auto col = colAddress ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*colAddress) : std::nullopt;
            if (!col) {
                return false;
            }
            const auto image = REL::Module::get().base();
            const auto hierarchy = REL::guarded_read<RE::RTTI::ClassHierarchyDescriptor>(image + col->classDescriptor.offset());
            if (!hierarchy) {
                return false;
            }
            for (std::uint32_t i = 0; i < std::min<std::uint32_t>(hierarchy->numBaseClasses, 256); ++i) {
                const auto descriptorRva = REL::guarded_read<std::uint32_t>(image + hierarchy->baseClassArray.offset() + i * sizeof(std::uint32_t));
                const auto base = descriptorRva ? REL::guarded_read<RE::RTTI::BaseClassDescriptor>(image + *descriptorRva) : std::nullopt;
                if (!base) {
                    return false;
                }
                if (base->pmd.mDisp != static_cast<std::int32_t>(col->offset)) {
                    continue;
                }
                const auto name = image + base->typeDescriptor.offset() + NAME_AT;
                std::size_t c = 0;
                for (; c < MODEL.size(); ++c) {
                    const auto ch = REL::guarded_read<char>(name + c);
                    if (!ch || *ch != MODEL[c]) {
                        break;
                    }
                }
                const auto end = c == MODEL.size() ? REL::guarded_read<char>(name + c) : std::nullopt;
                if (end && *end == '\0') {
                    return true;
                }
            }
            return false;
        }

        std::vector<RE::TESFile*> compiledFiles()
        {
            std::vector<RE::TESFile*> files;
            auto* handler = RE::TESDataHandler::GetSingleton();
            for (std::int32_t i = 0; i < 0xFE; ++i) {
                auto* file = handler->GetCompiledFile(i);
                if (!file) {
                    break;
                }
                files.push_back(file);
            }
            return files;
        }

        /**
         * Whether the code at a_site is a call (E8 rel32) of a_function.
         */
        bool callsAt(const std::uintptr_t a_site, const std::uintptr_t a_function)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_site);
            std::int32_t offset = 0;
            std::memcpy(&offset, code + 1, sizeof(offset));
            return code[0] == 0xE8 && static_cast<std::uintptr_t>(static_cast<std::intptr_t>(a_site) + 5 + offset) == a_function;
        }

        // ---- the watches (start hooks need whole instructions without a relative operand: og, ng, ae, vr)

        re::WatchSpec constructObjectListSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1043280, 2192326) };
            return { .binding = "TESDataHandler::ConstructObjectList", .function = at.address(), .prologues = { "48895C2418", "48895C2410", "48895C2410", "48895C2418" } };
        }

        // its start is `test edx, edx; je rel32`: a watch on each of CompileFiles' calls (Daytripper4 replaces VR's one)
        re::WatchSpec registerArchivesSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(280736, 2192348) };
            static const std::array<std::vector<std::uintptr_t>, 4> SITES{ { { 0x116E9A, 0x116F47 }, { 0x29429A, 0x2942DC }, { 0x2E81AA, 0x2E81EC }, { 0x11EC30 } } };
            return { .binding = "TESDataHandler::RegisterAdditionalArchivesForFile", .function = at.address(), .sites = d_sites::absolute(SITES) };
        }

        re::WatchSpec precacheSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(441693, 2194246) };
            return { .binding = "BGSLocalizedStrings::Precache", .function = at.address(), .prologues = { "4055534156", "405553574156", "405553574156", "4055534156" } };
        }

        re::WatchSpec ilLoadChunkSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(604066, 2194240, 0x1BB800) };
            return { .binding = "BGSLocalizedStringIL::LoadChunk", .function = at.address(), .prologues = { "48895C2410", "4053555657", "4053555657", "48895C2410" } };
        }

        re::WatchSpec itemsLoadSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1159322, 2189241) };
            return { .binding = "BGSMod::Template::Items::Load", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec loadFlagsSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1201840, 2193296, 0x166C20) };
            return { .binding = "TESModel::LoadFlags", .function = at.address(), .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
        }

        re::WatchSpec intoArraysSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(908241, 2193302) };
            return { .binding = "TESModel::LoadModelChildDataChunkIntoArrays", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        /**
         * Installs a_spec's watch at plugin load with a_after as its check, run on the loading thread after each call.
         */
        void watchAtLoad(const re::WatchSpec& a_spec, std::function<void(const re::WatchCall&)> a_after)
        {
            auto& watch = re::installWatch(a_spec, true);
            if (!watch.written()) {
                logger::warn("REBench load watch {}: {}", a_spec.binding, watch.failure());
                return;
            }
            watch.setAfter(std::move(a_after));
        }

        void installDataWatches()
        {
            watchAtLoad(constructObjectListSpec(), [](const re::WatchCall& a_call) {
                auto& t = tally(kConstructObjectList);
                const std::scoped_lock lock(t.lock);
                ++t.calls;
                if (a_call.args[0] != reinterpret_cast<std::uint64_t>(RE::TESDataHandler::GetSingleton())) {
                    t.bad("called on another object than TESDataHandler");
                }
                t.keep(std::format("{}|{}|{}", fileName(a_call.args[1]), a_call.args[2] & 0xFF, a_call.result & 0xFF));
            });
            watchAtLoad(registerArchivesSpec(), [](const re::WatchCall& a_call) {
                auto& t = tally(kRegisterArchives);
                const std::scoped_lock lock(t.lock);
                ++t.calls;
                const auto* name = reinterpret_cast<const char*>(a_call.args[0]);
                t.keep(std::format("{}|{}", name ? name : "null", a_call.args[1] & 0xFFFFFFFF));
            });
            watchAtLoad(precacheSpec(), [](const re::WatchCall& a_call) {
                auto& t = tally(kPrecache);
                const std::scoped_lock lock(t.lock);
                ++t.calls;
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[0]);
                if (!file) {
                    t.bad("no file");
                    return;
                }
                if (!file->IsDelocalized()) {
                    t.bad(std::format("{}: its header's localized flag (0x80) is off", file->GetFilename()));
                }
                t.keep(std::string(file->GetFilename()));
            });
        }

        void installRecordWatches()
        {
            watchAtLoad(ilLoadChunkSpec(), [](const re::WatchCall& a_call) {
                auto& t = tally(kILLoadChunk);
                const std::scoped_lock lock(t.lock);
                ++t.calls;
                const auto* text = reinterpret_cast<const RE::BSFixedStringCS*>(a_call.args[0]);
                if (!text || !a_call.args[1]) {
                    t.bad("no string or no file");
                    return;
                }
                t.matched += text->empty() ? 0 : 1;
                if (t.seen.size() < 8 && !text->empty()) {
                    t.keep(std::format("{}: {}", fileName(a_call.args[1]), std::string_view(*text).substr(0, 40)));
                }
            });
            watchAtLoad(itemsLoadSpec(), [](const re::WatchCall& a_call) {
                auto& t = tally(kItemsLoad);
                const std::scoped_lock lock(t.lock);
                ++t.calls;
                const auto* items = reinterpret_cast<const RE::BGSMod::Template::Items*>(a_call.args[0]);
                const auto name = items ? re::rttiName(items) : std::nullopt;
                if (!name || name->decorated != ".?AVItems@Template@BGSMod@@") {
                    t.bad("this isn't a BGSMod::Template::Items by RTTI: " + (name ? name->decorated : std::string("?")));
                    return;
                }
                if (!a_call.args[1]) {
                    t.bad("no file");
                }
                t.matched += items->items.empty() ? 0 : 1;
            });
            watchAtLoad(loadFlagsSpec(), [](const re::WatchCall& a_call) {
                auto& t = tally(kLoadFlags);
                const std::scoped_lock lock(t.lock);
                ++t.calls;
                if (!isModel(reinterpret_cast<const void*>(a_call.args[0]))) {
                    t.bad("the model argument isn't a TESModel by RTTI");
                }
                if (!a_call.args[1]) {
                    t.bad("no file");
                }
            });
            watchAtLoad(intoArraysSpec(), [](const re::WatchCall& a_call) {
                auto& t = tally(kIntoArrays);
                const std::scoped_lock lock(t.lock);
                ++t.calls;
                // LoadModelChildDataChunk passes &model->textures (+0x10) first
                const auto model = a_call.args[0] - 0x10;
                if (!a_call.args[0] || !isModel(reinterpret_cast<const void*>(model))) {
                    t.bad("the first argument isn't a TESModel's textures by RTTI");
                    return;
                }
                const auto count = [&](const std::size_t a_index) {
                    return *reinterpret_cast<const std::int8_t*>(a_call.args[a_index]);
                };
                const auto array = [&](const std::size_t a_index) {
                    return *reinterpret_cast<void* const*>(a_call.args[a_index]);
                };
                if ((count(1) > 0 && !array(0)) || (count(4) > 0 && !array(3)) || (count(6) > 0 && !array(5))) {
                    t.bad(std::format("a count without its array: textures {}, addons {}, materials {}", count(1), count(4), count(6)));
                }
                t.matched += (count(1) > 0 || count(4) > 0 || count(6) > 0) ? 1 : 0;
                if (!a_call.args[7]) {
                    t.bad("no file");
                }
            });
        }

        /**
         * Notes a tally and answers its failure: a watch that couldn't be written, one with no call (a_needCalls), a
         * broken rule.
         */
        std::optional<std::string> judgeTally(Context& ctx, const re::WatchSpec& a_spec, const Tallied a_which, const bool a_needCalls)
        {
            const auto binding = std::string(a_spec.binding);
            auto& watch = re::installWatch(a_spec, true);
            auto& t = tally(a_which);
            const std::scoped_lock lock(t.lock);
            ctx.note(binding, std::format("{} calls, {} with data", t.calls, t.matched));
            if (!watch.written()) {
                return binding + ": no hook (" + watch.failure() + ")";
            }
            if (!t.firstBad.empty()) {
                return binding + ": " + t.firstBad;
            }
            if (a_needCalls && t.calls == 0) {
                return binding + ": the load never called it";
            }
            return std::nullopt;
        }

        // ---- R14/files-load-data

        Step loadDataStep(Context& ctx)
        {
            if (auto why = firstOf({ judgeTally(ctx, constructObjectListSpec(), kConstructObjectList, true), judgeTally(ctx, precacheSpec(), kPrecache, true) })) {
                return Step::fail(*why);
            }
            const auto files = compiledFiles();
            {
                auto& t = tally(kConstructObjectList);
                const std::scoped_lock lock(t.lock);
                std::vector<std::string> names;
                for (std::size_t i = 0; i < t.seen.size(); ++i) {
                    const auto& record = t.seen[i];
                    const auto bar = record.find('|');
                    const auto name = record.substr(0, bar);
                    const bool first = record[bar + 1] == '1';
                    const bool result = record.back() == '1';
                    if (i == 0 && (!first || !sameName(name, "Fallout4.esm"))) {
                        return Step::fail("ConstructObjectList's first call: " + record + " (want Fallout4.esm with a_firstFile)");
                    }
                    if (i > 0 && first) {
                        return Step::fail("ConstructObjectList: a_firstFile on a later call: " + record);
                    }
                    if (!result) {
                        return Step::fail("ConstructObjectList answered false: " + record);
                    }
                    names.push_back(name);
                }
                for (const auto* file : files) {
                    const auto wanted = std::string(file->GetFilename());
                    if (std::ranges::none_of(names, [&](const std::string& a_name) {
                            return sameName(a_name, wanted);
                        })) {
                        return Step::fail("ConstructObjectList never ran on the compiled file " + wanted);
                    }
                }
            }
            {
                auto& t = tally(kPrecache);
                const std::scoped_lock lock(t.lock);
                if (std::ranges::none_of(t.seen, [](const std::string& a_name) {
                        return sameName(a_name, "Fallout4.esm");
                    })) {
                    return Step::fail("Precache never ran on Fallout4.esm (localized)");
                }
            }
            // RegisterAdditionalArchivesForFile: on VR, Daytripper4 rewrites CompileFiles +0x346..+0x355 to call it from its
            // DLL, so VR's one call site is gone and no watch can sit there: noted, not judged
            if (const auto archives = registerArchivesSpec();
                re::runtimeIndex() == 3 && !re::installWatch(archives, true).written() && std::ranges::none_of(archives.sites, [&](const std::uintptr_t a_site) {
                    return callsAt(a_site, archives.function);
                })) {
                ctx.note(std::string(archives.binding),
                    "not judged: VR's call in CompileFiles (0x11EC30) isn't there (Daytripper4 rewrites CompileFiles +0x346..+0x355 to call it from its DLL)");
                return Step::pass();
            }
            if (auto why = judgeTally(ctx, registerArchivesSpec(), kRegisterArchives, false)) {
                return Step::fail(*why);
            }
            auto& t = tally(kRegisterArchives);
            const std::scoped_lock lock(t.lock);
            for (const auto& record : t.seen) {
                const auto bar = record.find('|');
                const auto name = record.substr(0, bar);
                const auto index = std::stoul(record.substr(bar + 1));
                if (index >= 0xFE) {
                    continue;
                }
                if (index >= files.size() || !sameName(name, files[index]->GetFilename())) {
                    return Step::fail("RegisterAdditionalArchivesForFile: " + record + " isn't the compiled file of that index");
                }
            }
            return Step::pass();
        }

        // ---- R14/files-load-records

        Step loadRecordsStep(Context& ctx)
        {
            const auto why = firstOf({ judgeTally(ctx, ilLoadChunkSpec(), kILLoadChunk, true),
                judgeTally(ctx, itemsLoadSpec(), kItemsLoad, true),
                judgeTally(ctx, loadFlagsSpec(), kLoadFlags, false),
                judgeTally(ctx, intoArraysSpec(), kIntoArrays, true) });
            if (why) {
                return Step::fail(*why);
            }
            if (tally(kILLoadChunk).matched == 0) {
                return Step::fail("BGSLocalizedStringIL::LoadChunk never left a text");
            }
            if (tally(kItemsLoad).matched == 0 || tally(kIntoArrays).matched == 0) {
                return Step::fail("no Items::Load read a template, or no IntoArrays call filled an array");
            }
            for (const auto& text : tally(kILLoadChunk).seen) {
                ctx.note("IL text", text);
            }
            return Step::pass();
        }

        // ---- R14/files-localized-description: ResolveID against TESDescription::GetDescription (tested)

        Step localizedStep(Context& ctx)
        {
            std::uint32_t equal = 0;
            for (auto* armor : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectARMO>()) {
                auto* description = armor ? static_cast<RE::TESDescription*>(armor) : nullptr;
                auto* file = armor ? armor->GetDescriptionOwnerFile() : nullptr;
                if (!description || !file || description->descriptionText.id == 0 || !file->IsDelocalized()) {
                    continue;
                }
                RE::BSStringT<char> shown;
                description->GetDescription(shown, armor);
                if (!shown.c_str() || !*shown.c_str()) {
                    continue;
                }
                const auto resolved = description->descriptionText.ResolveID(*file);
                const std::string text = resolved.GetString() ? resolved.GetString() : "";
                if (text.empty() || std::string_view(shown.c_str()).find(text) == std::string_view::npos) {
                    return Step::fail(std::format("{:08X} in {}: ResolveID gave '{}', GetDescription '{}'",
                        armor->GetFormID(),
                        file->GetFilename(),
                        text.substr(0, 60),
                        std::string_view(shown.c_str()).substr(0, 60)));
                }
                if (++equal == 1) {
                    ctx.note("first", std::format("{:08X}: {}", armor->GetFormID(), text.substr(0, 60)));
                }
                if (equal >= 20) {
                    break;
                }
            }
            if (equal == 0) {
                return Step::skip("no armor with a localized description");
            }
            RE::BGSLocalizedStringDL none;
            auto* master = RE::TESDataHandler::GetSingleton()->GetCompiledFile(0);
            const auto empty = none.ResolveID(*master);
            if (empty.GetString() && *empty.GetString()) {
                return Step::fail("ResolveID of ID 0 isn't empty");
            }
            ctx.note("matched", std::to_string(equal));
            return Step::pass();
        }

        // ---- R14/files-file-arrays: the shared lists against GetOrCreate (tested) and TESFile::IsMaster

        Step fileArraysStep(Context& ctx)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            RE::TESFile* first = handler->GetCompiledFile(0);
            RE::TESFile* second = handler->GetCompiledFile(1);
            if (!first || !second) {
                return Step::skip("needs two compiled files");
            }
            RE::TESFile* both[2]{ first, second };
            const auto* one = RE::TESFileArray::GetOrCreate(&first, 1);
            const auto* other = RE::TESFileArray::GetOrCreate(&second, 1);
            const auto* two = RE::TESFileArray::GetOrCreate(both, 2);
            ctx.note("files", std::format("{} (master {}), {} (master {})", first->GetFilename(), first->IsMaster(), second->GetFilename(), second->IsMaster()));
            const auto expect = [](bool a_holds, const char* a_what) {
                return a_holds ? std::nullopt : std::optional<std::string>(a_what);
            };
            const auto why = firstOf({ expect(RE::TESFileArray::AddNew(first) == one, "AddNew(first) isn't GetOrCreate's list of first"),
                expect(one->Add(second) == two, "[first].Add(second) isn't GetOrCreate's [first, second]"),
                expect(two->Add(second) == two, "[first, second].Add(second) isn't the same list"),
                expect(two->WouldEqual(*one, second), "[first, second].WouldEqual([first], second) is false"),
                expect(!two->WouldEqual(*one, first), "[first, second].WouldEqual([first], first) is true"),
                expect(!one->WouldEqual(*one, second), "[first].WouldEqual([first], second) is true"),
                expect(two->Remove(second) == one, "[first, second].Remove(second) isn't [first]"),
                expect(two->Remove(first) == other, "[first, second].Remove(first) isn't [second]"),
                expect(
                    [&] {
                        const auto* empty = one->Remove(first);
                        return empty && empty->size() == 0 && other->Remove(second) == empty;
                    }(),
                    "[first].Remove(first) isn't the shared empty list ([second].Remove(second)'s)"),
                expect(one->Remove(second) == one, "[first].Remove(second) isn't the same list"),
                expect(two->RemoveNonMasters() == (second->IsMaster() ? two : one), "[first, second].RemoveNonMasters() isn't its masters' list"),
                expect(other->RemoveNonMasters() == (second->IsMaster() ? other : nullptr), "[second].RemoveNonMasters() isn't its masters' list") });
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R14/files-string-pool-iterate

        constexpr const char* POOL_TEXT = "REBenchProbe_PoolIterate_7c41";
        constexpr const wchar_t* POOL_WIDE = L"REBenchProbe_PoolIterateWide_7c41";

        /**
         * Counts the strings Iterate hands over and finds the probe's own two by their pointers. It makes no
         * BSFixedString: Iterate holds the bucket's lock.
         */
        class PoolCounter : public RE::BSStringPool::IterationCallback
        {
        public:
            void VisitWide(std::uint16_t, const wchar_t* a_string) override
            {
                ++wide;
                wideHits += a_string == wantWide ? 1 : 0;
                narrowAsWide += a_string == reinterpret_cast<const wchar_t*>(want) ? 1 : 0;
            }

            void Visit(std::uint16_t, const char* a_string) override
            {
                ++narrow;
                hits += a_string == want ? 1 : 0;
                wideAsNarrow += a_string == reinterpret_cast<const char*>(wantWide) ? 1 : 0;
            }

            const char* want = nullptr;
            const wchar_t* wantWide = nullptr;
            std::uint64_t narrow = 0;
            std::uint64_t wide = 0;
            std::uint32_t hits = 0;
            std::uint32_t wideHits = 0;
            std::uint32_t narrowAsWide = 0;
            std::uint32_t wideAsNarrow = 0;
        };

        Step stringPoolStep(Context& ctx)
        {
            const RE::BSFixedString text(POOL_TEXT);
            const RE::BSFixedStringW wide(POOL_WIDE);
            PoolCounter counter;
            counter.want = text.c_str();
            counter.wantWide = wide.c_str();
            RE::BSStringPool::Iterate(counter);
            ctx.note("strings", std::format("{} narrow, {} wide", counter.narrow, counter.wide));
            if (counter.hits != 1 || counter.wideHits != 1) {
                return Step::fail(std::format("the probe's strings were visited {} (narrow) and {} (wide) times, not once each", counter.hits, counter.wideHits));
            }
            if (counter.narrowAsWide || counter.wideAsNarrow) {
                return Step::fail("a string came through the other width's slot");
            }
            return counter.narrow > 1000 ? Step::pass() : Step::fail("fewer than 1000 strings in the pool");
        }

        // ---- R14/files-qempty-string (1.10.984 and later)

        Step emptyStringStep(Context& ctx)
        {
            if (!REL::Module::IsNG()) {
                return Step::skip("1.10.163 and VR have no QEmptyString");
            }
            const auto& empty = RE::BSFixedString::QEmptyString();
            const auto& again = RE::BSFixedString::QEmptyString();
            const RE::BSFixedString made("");
            ctx.note("entry", std::format("{}", static_cast<const void*>(empty.entry())));
            if (&empty != &again) {
                return Step::fail("two calls gave two strings");
            }
            if (!empty.empty() || empty.entry() != made.entry()) {
                return Step::fail("it isn't the pool's empty string (BSFixedString(\"\")'s entry)");
            }
            return Step::pass();
        }

        // ---- R14/files-form-factory-visitors

        /**
         * A visitor with IFormFactory::IFactoryVisitor's two slots (00 the destructor, 01 VisitFactory), not derived from
         * CL's declaration, whose slot 01 is a placeholder.
         */
        class FactoryRecorder
        {
        public:
            virtual ~FactoryRecorder() = default;

            virtual RE::BSContainer::ForEachResult VisitFactory(RE::IFormFactory& a_factory)
            {
                seen.push_back(&a_factory);
                return stopAfter && seen.size() >= stopAfter ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
            }

            RE::IFormFactory::IFactoryVisitor& visitor()
            {
                return *reinterpret_cast<RE::IFormFactory::IFactoryVisitor*>(this);
            }

            std::vector<RE::IFormFactory*> seen;
            std::size_t stopAfter = 0;
        };

        Step factoriesStep(Context& ctx)
        {
            std::vector<RE::IFormFactory*> all;
            std::vector<RE::IFormFactory*> objects;
            for (auto* factory : RE::IFormFactory::GetFormFactories()) {
                if (factory) {
                    all.push_back(factory);
                    if (std::to_underlying(factory->GetObjectType()) != 0x7E) {
                        objects.push_back(factory);
                    }
                }
            }
            FactoryRecorder forms;
            RE::IFormFactory::VisitFormFactories(forms.visitor());
            FactoryRecorder objectsSeen;
            RE::IFormFactory::VisitObjectFactories(objectsSeen.visitor());
            FactoryRecorder stopped;
            stopped.stopAfter = 1;
            RE::IFormFactory::VisitFormFactories(stopped.visitor());
            ctx.note("factories", std::format("{} in the table, {} of an object type; visited {} and {}", all.size(), objects.size(), forms.seen.size(), objectsSeen.seen.size()));
            if (all.empty()) {
                return Step::fail("the factory table is empty");
            }
            if (forms.seen != all) {
                return Step::fail("VisitFormFactories didn't visit the table's factories in order");
            }
            if (objectsSeen.seen != objects) {
                return Step::fail("VisitObjectFactories didn't visit the factories whose GetObjectType isn't 0x7E, in order");
            }
            if (stopped.seen.size() != 1 || stopped.seen[0] != all[0]) {
                return Step::fail("kStop didn't end VisitFormFactories after the first factory");
            }
            return Step::pass();
        }

        // ---- R14/files-model-handle-clear

        Step handleClearStep(Context& ctx)
        {
            using Head = RE::BSModelDB::HandleListHead;
            Head empty{ nullptr };
            empty.Clear();
            auto* last = RE::calloc<Head::HandleList>(1);
            auto* node = RE::calloc<Head::HandleList>(1);
            if (!last || !node) {
                return Step::fail("no memory for the nodes");
            }
            node->next = last;
            Head list{ node };
            list.Clear();
            ctx.note("nodes", "2 without a handle");
            if (empty.head || list.head) {
                return Step::fail("head isn't null after Clear");
            }
            return Step::pass();
        }

        // ---- R14/files-facegen-traits: Destroy on a CoordData stand-in of the probe's own, IsReleasable

        Step faceGenStep(Context& ctx)
        {
            using Data = RE::BSResource::ID;
            using Pointer = RE::BSTSmartPointer<RE::BSFaceGenDB::FG::CoordData>;
            // a CoordData's reference count is the dword at +0; 2 references, so Destroy's drop doesn't free it
            alignas(16) std::uint32_t standIn[8]{ 2 };
            std::uintptr_t slot = reinterpret_cast<std::uintptr_t>(standIn);
            std::uintptr_t none = 0;
            alignas(8) std::uint32_t id[2]{ 0x12345678, 0x9ABCDEF0 };
            const bool releasable = RE::BSFaceGenDB::FG::DBTraits::IsReleasable(*reinterpret_cast<Data*>(id), *reinterpret_cast<Pointer*>(&slot));
            RE::BSFaceGenDB::FG::DBTraits::Destroy(*reinterpret_cast<Pointer*>(&none));
            RE::BSFaceGenDB::FG::DBTraits::Destroy(*reinterpret_cast<Pointer*>(&slot));
            ctx.note("after", std::format("pointer {:#x}, references {}", slot, standIn[0]));
            if (!releasable) {
                return Step::fail("IsReleasable answered false");
            }
            if (none != 0) {
                return Step::fail("Destroy of an empty pointer wrote it");
            }
            if (slot != 0 || standIn[0] != 1) {
                return Step::fail("Destroy didn't empty the pointer and drop one reference");
            }
            return Step::pass();
        }

        // ---- R14/files-extra-data-create

        Step extraDataStep(Context& ctx)
        {
            auto* data = RE::NiExtraData::CreateObject();
            if (!data) {
                return Step::fail("CreateObject gave null");
            }
            const auto name = re::rttiName(data);
            const auto refs = data->refCount;
            const bool unnamed = data->GetName().empty();
            ctx.note("made", std::format("{}, {} references", name ? name->decorated : std::string("?"), refs));
            RE::NiPointer<RE::NiExtraData> hold(data);
            hold.reset();
            if (!name || name->decorated != ".?AVNiExtraData@@") {
                return Step::fail("the object isn't an NiExtraData by RTTI");
            }
            if (refs != 0 || !unnamed) {
                return Step::fail("the new object has references or a name");
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("R14", "files-load-data", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "TESDataHandler::ConstructObjectList (Fallout4.esm first with a_firstFile, every compiled file, true), BGSLocalizedStrings::Precache "
                           "(only localized files, Fallout4.esm among them) and RegisterAdditionalArchivesForFile (the compiled file of the index), recorded from plugin load",
            .atLoad =
                [] {
                    installDataWatches();
                } },
        loadDataStep);

    REBENCH_PROBE("R14", "files-load-records", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "Record parsers recorded from plugin load: BGSLocalizedStringIL::LoadChunk leaves texts, BGSMod::Template::Items::Load runs on Items by RTTI, "
                           "TESModel::LoadFlags and LoadModelChildDataChunkIntoArrays on TESModels by RTTI with each count's array",
            .atLoad =
                [] {
                    installRecordWatches();
                } },
        loadRecordsStep);

    REBENCH_PROBE("R14", "files-localized-description", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BGSLocalizedStringDL::ResolveID on armors' descriptions in their localized file: the text TESDescription::GetDescription shows; ID 0 is empty" },
        localizedStep);

    REBENCH_PROBE("R14", "files-file-arrays", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESFileArray's Add, AddNew, Remove, RemoveNonMasters and WouldEqual on shared lists of the first two compiled files: each gives "
                           "GetOrCreate's list of the files it should (TESFile::IsMaster for the masters)" },
        fileArraysStep);

    REBENCH_PROBE("R14", "files-string-pool-iterate", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSStringPool::Iterate with a callback of the probe's own: its narrow and wide strings each come once, by pointer, through Visit and VisitWide" },
        stringPoolStep);

    REBENCH_PROBE("R14", "files-qempty-string", Safety::Safe,
        { .kind = Kind::Call, .frameBudget = 5, .description = "BSFixedString::QEmptyString (1.10.984+): one string, empty, with BSFixedString(\"\")'s pool entry" },
        emptyStringStep);

    REBENCH_PROBE("R14", "files-form-factory-visitors", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "IFormFactory::VisitFormFactories and VisitObjectFactories visit the factory table's factories (those of an object type) in order; kStop ends a visit" },
        factoriesStep);

    REBENCH_PROBE("R14", "files-model-handle-clear", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSModelDB::HandleListHead::Clear on an empty list and on two nodes of the probe's own (game heap, no handle): head ends null" },
        handleClearStep);

    REBENCH_PROBE("R14", "files-facegen-traits", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSFaceGenDB::FG::DBTraits: IsReleasable answers true; Destroy leaves an empty pointer alone and drops one of two references of a stand-in" },
        faceGenStep);

    REBENCH_PROBE("R14", "files-extra-data-create", Safety::Mutating,
        { .kind = Kind::Call, .frameBudget = 5, .description = "NiExtraData::CreateObject: an NiExtraData by RTTI with no name and no reference, deleted again" }, extraDataStep);
}
