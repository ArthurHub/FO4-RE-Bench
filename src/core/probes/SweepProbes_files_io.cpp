// The VR: checked sweep, area files (file and IO group): BSSystemFile, BSFile and NiFile on temporary files of the probe's
// own, TESFile's writer on a shell of the probe's own, the thread-safe plugin copies, NiStream's loader map, an entry
// database of the probe's own, Archive2's index, sink and reader stream, and the IO manager's pause. Every file a probe
// writes is in the system's temporary folder and deleted again.

#include <Windows.h>

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_files
{
    namespace
    {
        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        /**
         * A temporary file of the probe's own with a_bytes in it; an empty path when it couldn't be written.
         */
        std::filesystem::path writeTemp(const char* a_name, const std::string& a_bytes)
        {
            const auto path = std::filesystem::temp_directory_path() / a_name;
            {
                std::ofstream out{ path, std::ios::binary | std::ios::trunc };
                out.write(a_bytes.data(), static_cast<std::streamsize>(a_bytes.size()));
            }
            return std::filesystem::exists(path) ? path : std::filesystem::path();
        }

        std::string readAll(const std::filesystem::path& a_path)
        {
            std::ifstream in{ a_path, std::ios::binary };
            return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
        }

        /**
         * Whether no handle has a_path open: an exclusive open (no sharing) succeeds only then.
         */
        bool openNowhere(const std::filesystem::path& a_path)
        {
            const auto handle = ::CreateFileW(a_path.wstring().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (handle == INVALID_HANDLE_VALUE) {
                return false;
            }
            ::CloseHandle(handle);
            return true;
        }

        void removeTemp(const std::filesystem::path& a_path)
        {
            std::error_code ignored;
            std::filesystem::remove(a_path, ignored);
        }

        /**
         * A BSFile the engine's constructor makes in storage of the probe's own (BSFile(path, mode, bufferSize, bool),
         * OG 10739 / NG 2268933, VR 0x1BD45B0): mode 3 (read-write) opens an existing file at once, mode 1 (write) creates
         * it. The destructor is the engine's (vtable slot 0, without freeing).
         */
        class OwnBSFile
        {
        public:
            OwnBSFile(const std::filesystem::path& a_path, std::int32_t a_mode, std::uint64_t a_bufferSize)
            {
                using ctor_t = RE::BSFile* (*)(void*, const char*, std::int32_t, std::uint64_t, bool);
                static REL::Relocation<ctor_t> ctor{ REL::RelocationID(10739, 2268933) };
                const auto text = a_path.string();
                _file = ctor(_storage->data(), text.c_str(), a_mode, a_bufferSize, false);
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

                std::byte* data() noexcept
                {
                    return bytes.data();
                }
            };

            std::unique_ptr<Storage> _storage{ std::make_unique<Storage>() };
            RE::BSFile* _file = nullptr;
        };

        // ---- BSSystemFile

        /**
         * DoOpen (VR 0x1BC6F80: access 0 read, 1 read-write, 2 write; open 0/1 existing, 2 create always; a_unk4 unread),
         * the handle checked by Windows; DoFlush (FlushFileBuffers: 0, or 6 on a read-only handle); Invalidate (flags 1,
         * handle -1, and the OS handle is left open: VR 0x1BC6980 jumps to a store of -1, no CloseHandle).
         */
        Step systemFileStep(Context& ctx)
        {
            const std::string text = "REBench sweep system file";
            const auto path = writeTemp("REBench-sweep-systemfile.tmp", "");
            if (path.empty()) {
                return Step::fail("the temporary file couldn't be written");
            }
            const auto name = path.string();
            std::string failure;
            RE::BSSystemFile file{};
            const auto opened = file.DoOpen(name.c_str(), 2, 2, 0);
            const auto handle = static_cast<HANDLE>(file.file);
            ctx.note("DoOpen(write, create)", std::format("{}, handle type {}", opened, opened == 0 ? ::GetFileType(handle) : 0));
            if (opened != 0 || handle == INVALID_HANDLE_VALUE || ::GetFileType(handle) != FILE_TYPE_DISK) {
                removeTemp(path);
                return Step::fail(std::format("DoOpen for writing gave {} and no disk file handle", opened));
            }
            DWORD written = 0;
            ::WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
            std::uint64_t size = 0;
            const auto sized = file.DoGetSize(size);
            const auto flushed = file.DoFlush();
            ctx.note("written, DoGetSize, DoFlush", std::format("{}, {} ({}), {}", written, size, sized, flushed));
            if (flushed != 0 || size != text.size()) {
                failure = std::format("DoFlush on a write handle gave {}; the size is {}", flushed, size);
            }
            file.Invalidate();
            const bool reset = file.flags == 1 && file.file == INVALID_HANDLE_VALUE;
            DWORD handleFlags = 0;
            const bool stillOpen = ::GetHandleInformation(handle, &handleFlags) != 0;
            ctx.note("Invalidate", std::format("flags {}, handle reset {}, OS handle still open {}", file.flags, file.file == INVALID_HANDLE_VALUE, stillOpen));
            if (stillOpen) {
                ::CloseHandle(handle);
            }
            if (failure.empty() && !reset) {
                failure = "Invalidate didn't set flags 1 and the handle -1";
            }

            if (failure.empty()) {
                RE::BSSystemFile reader{};
                const auto readOpened = reader.DoOpen(name.c_str(), 0, 0, 0);
                const auto readHandle = static_cast<HANDLE>(reader.file);
                char bytes[64]{};
                DWORD read = 0;
                if (readOpened == 0) {
                    ::ReadFile(readHandle, bytes, sizeof(bytes), &read, nullptr);
                }
                const auto readFlush = readOpened == 0 ? reader.DoFlush() : 0;
                ctx.note("DoOpen(read, existing), DoFlush", std::format("{}, {}", readOpened, readFlush));
                if (readOpened == 0) {
                    reader.Invalidate();
                    ::CloseHandle(readHandle);
                }
                if (readOpened != 0 || std::string(bytes, read) != text) {
                    failure = "DoOpen for reading didn't give the written bytes back";
                } else if (readFlush == 0) {
                    failure = "DoFlush on a read-only handle succeeded";
                }
            }
            RE::BSSystemFile missing{};
            const auto missingOpened = missing.DoOpen((name + ".none").c_str(), 0, 0, 0);
            if (failure.empty() && missingOpened == 0) {
                failure = "DoOpen of a missing file for reading succeeded";
            }
            removeTemp(path);
            return failure.empty() ? Step::pass("open, flush and invalidate checked through Windows") : Step::fail(failure);
        }

        // ---- BSFile and NiFile

        /**
         * On a 64-byte file of the probe's own opened read-write by the engine's BSFile constructor: NiFile::DiskRead
         * (the file's first bytes, currentFilePos moved on), ChangeBufferSize (VR 0x1BD4960: the buffer is clamped to
         * the larger of the file's size and 0x2800), Prefetch (false: no streamer), SetPageCache (the game's plugin page
         * cache, OG 245093, and an index), Close (good false, buffer freed, no handle left: an exclusive open succeeds).
         * Prefetch again on Fallout4.esm's open file, which plugins read through the streamer.
         */
        Step bsFileStep(Context& ctx)
        {
            std::string content;
            for (int i = 0; i < 64; ++i) {
                content.push_back(static_cast<char>('A' + i % 26));
            }
            const auto path = writeTemp("REBench-sweep-bsfile.tmp", content);
            if (path.empty()) {
                return Step::fail("the temporary file couldn't be written");
            }
            std::string failure;
            {
                OwnBSFile own(path, 3, 0x800);
                auto* file = own.get();
                if (!file || className(file) != "BSFile" || !file->good) {
                    removeTemp(path);
                    return Step::fail(std::format("the engine's constructor made a {} (good {})", className(file), file && file->good));
                }
                char bytes[16]{};
                const auto before = file->currentFilePos;
                const auto read = file->DiskRead(bytes, 10);
                ctx.note("DiskRead", std::format("{} bytes '{}', position {} -> {}", read, std::string(bytes, read), before, file->currentFilePos));
                if (read != 10 || std::string(bytes, read) != content.substr(0, 10) || file->currentFilePos != before + 10) {
                    failure = "DiskRead didn't read the file's first 10 bytes and move on";
                }

                const bool changedSmall = file->ChangeBufferSize(0x1000);
                const auto clamped = file->bufferAllocSize;
                const bool changedLarge = file->ChangeBufferSize(0x100000);
                const auto capped = file->bufferAllocSize;
                ctx.note("ChangeBufferSize", std::format("0x1000 -> {:X} ({}), 0x100000 -> {:X} ({})", clamped, changedSmall, capped, changedLarge));
                if (failure.empty() && (!changedSmall || !changedLarge || clamped != 0x1000 || capped != 0x2800)) {
                    failure = std::format("ChangeBufferSize gave buffers {:X} and {:X}, not 1000 and 2800 (the clamp at 0x2800 for a 64-byte file)", clamped, capped);
                }

                const bool prefetched = file->Prefetch(0, 64, 1);
                ctx.note("Prefetch (own file)", std::format("{}, read through the streamer {}", prefetched, file->readThroughStreamer));
                if (failure.empty() && (prefetched || file->readThroughStreamer)) {
                    failure = "Prefetch on a file not read through the streamer gave true";
                }

                // FusionFramework's prefetch (on the 1.11.240 test install) hooks the cache release SetPageCache makes and
                // fast-fails the game for a file outside its cache: the check is skipped where that DLL is loaded
                if (REX::W32::GetModuleHandleW(L"FusionFramework.dll")) {
                    ctx.note("SetPageCache", "not called: FusionFramework.dll hooks the page cache's release");
                } else {
                    static REL::Relocation<RE::BSTSmartPointer<RE::BSFile::PageCache>*> pluginCache{ REL::RelocationID(245093, 2689140, 245093, 4796427) };
                    auto& cache = *pluginCache;
                    file->SetPageCache(cache, 7);
                    const bool set = file->pageCache.get() == cache.get() && file->basePageOffset == 7;
                    std::array<std::byte, sizeof(RE::BSTSmartPointer<RE::BSFile::PageCache>)> none{};
                    file->SetPageCache(*reinterpret_cast<RE::BSTSmartPointer<RE::BSFile::PageCache>*>(none.data()), 0);
                    const bool cleared = !file->pageCache && file->basePageOffset == 0;
                    ctx.note("SetPageCache", std::format("plugin cache {}, set {}, cleared {}", static_cast<const void*>(cache.get()), set, cleared));
                    if (failure.empty() && (!set || !cleared)) {
                        failure = "SetPageCache didn't set the cache and index, or didn't clear them";
                    }
                }

                file->Close();
                const bool closed = !file->good && !file->buffer;
                const bool released = openNowhere(path);
                ctx.note("Close", std::format("good {}, buffer {}, no handle left {}", file->good, static_cast<const void*>(file->buffer), released));
                if (failure.empty() && (!closed || !released)) {
                    failure = "Close left the file good, its buffer or its handle";
                }
            }
            removeTemp(path);
            if (!failure.empty()) {
                return Step::fail(failure);
            }

            auto* esm = const_cast<RE::TESFile*>(RE::TESDataHandler::GetSingleton()->LookupModByName("Fallout4.esm"));
            if (esm && esm->GetThreadSafeFile(0x10000) == esm && esm->file) {
                const bool streamed = esm->file->readThroughStreamer;
                const bool prefetched = esm->file->Prefetch(0, 0x1000, 1);
                ctx.note("Prefetch (Fallout4.esm)", std::format("{}, read through the streamer {}", prefetched, streamed));
                if (prefetched != streamed) {
                    return Step::fail(std::format("Prefetch on Fallout4.esm gave {}, the file is read through the streamer: {}", prefetched, streamed));
                }
            } else {
                ctx.note("Prefetch (Fallout4.esm)", "the plugin's file isn't open: not tried");
            }
            return Step::pass("DiskRead, ChangeBufferSize, Prefetch, SetPageCache and Close on the probe's own file");
        }

        // ---- TESFile's writer

        constexpr std::uint32_t GRUP = 0x50555247; // 'GRUP'

        /**
         * A FORM_GROUP as EndGroup reads it (VR 0x1373C0): the 0x18-byte group record (its size at 04), then the file
         * offset it starts at (a qword at 18). CloseGroup frees it with the game's heap.
         */
        void* makeGroup(std::uint32_t a_label, std::uint64_t a_offset)
        {
            auto* group = static_cast<std::byte*>(RE::malloc(0x20));
            std::memset(group, 0, 0x20);
            std::memcpy(group, &GRUP, 4);
            std::memcpy(group + 8, &a_label, 4);
            std::memcpy(group + 0x18, &a_offset, 8);
            return group;
        }

        /**
         * The writer side of TESFile on a zeroed TESFile of the probe's own whose file (50) is the engine's BSFile opened
         * for writing: EasyWrite (DoWrite, lastError reset), CloseGroup (drops the group, writes nothing), EndGroup (the
         * group's size into its record at its offset). The file is then read back from disk.
         */
        Step pluginWriterStep(Context& ctx)
        {
            const auto path = writeTemp("REBench-sweep-writer.tmp", "");
            if (path.empty()) {
                return Step::fail("the temporary file couldn't be written");
            }
            std::string failure;
            constexpr std::uint32_t LABEL = 0x12345678;
            const std::string payload = "0123456789";
            {
                OwnBSFile own(path, 1, 0x1000);
                auto* file = own.get();
                if (!file || !file->good) {
                    removeTemp(path);
                    return Step::fail("the engine's constructor opened no file for writing");
                }

                struct alignas(16) Shell
                {
                    std::array<std::byte, sizeof(RE::TESFile)> bytes{};
                };

                auto shell = std::make_unique<Shell>();
                auto* plugin = reinterpret_cast<RE::TESFile*>(shell->bytes.data());
                plugin->file = file;
                plugin->lastError = RE::TES_RETURN_CODE::kBadFile;
                auto** groups = reinterpret_cast<void**>(&plugin->groups);

                const auto first = plugin->EasyWrite("ABCD", 4);
                ctx.note("EasyWrite", std::format("{}, lastError {}", std::to_underlying(first), plugin->lastError.underlying()));
                if (first != RE::TES_RETURN_CODE::kNone || plugin->lastError.underlying() != 0) {
                    failure = "EasyWrite didn't answer kNone and reset lastError";
                }

                groups[0] = makeGroup(0xDEAD, 4);
                groups[1] = nullptr;
                plugin->CloseGroup();
                if (failure.empty() && groups[0]) {
                    failure = "CloseGroup left the group";
                }

                auto* group = static_cast<std::byte*>(makeGroup(LABEL, 4));
                groups[0] = group;
                groups[1] = nullptr;
                (void)plugin->EasyWrite(group, 0x18);
                (void)plugin->EasyWrite(payload.data(), static_cast<std::uint32_t>(payload.size()));
                plugin->EndGroup();
                if (failure.empty() && groups[0]) {
                    failure = "EndGroup left the group open";
                }
                file->Close();
            }
            const auto bytes = readAll(path);
            removeTemp(path);
            if (!failure.empty()) {
                return Step::fail(failure);
            }
            std::uint32_t type = 0;
            std::uint32_t size = 0;
            std::uint32_t label = 0;
            if (bytes.size() >= 16) {
                std::memcpy(&type, bytes.data() + 4, 4);
                std::memcpy(&size, bytes.data() + 8, 4);
                std::memcpy(&label, bytes.data() + 12, 4);
            }
            const auto expectedSize = static_cast<std::uint32_t>(0x18 + payload.size());
            ctx.note("file", std::format("{} bytes, group {:08X} size {} label {:X}", bytes.size(), type, size, label));
            if (bytes.size() != 4 + expectedSize || bytes.substr(0, 4) != "ABCD" || type != GRUP || label != LABEL || bytes.substr(4 + 0x18) != payload) {
                return Step::fail("the file doesn't hold ABCD, the group record and the payload");
            }
            if (size != expectedSize) {
                return Step::fail(std::format("EndGroup wrote the group's size {}, not {}", size, expectedSize));
            }
            return Step::pass("EasyWrite, CloseGroup and EndGroup wrote the expected bytes");
        }

        // ---- TESFile::ClearThreadSafeFiles

        // A thread ID no thread has: a copy made for it is read by nobody.
        constexpr std::uint32_t NO_THREAD = 0xFFFFFFF0;
        constexpr std::uint32_t COPY_FRAMES = 10;

        struct ThreadSafeState
        {
            RE::TESFile* file = nullptr;
            RE::TESFile* copy = nullptr;
            std::uint32_t frame = 0;
        };

        /**
         * A plugin other than Fallout4.esm no loader thread has a copy of (qasmoke's loaders read Fallout4.esm): the last
         * one in the load order.
         */
        RE::TESFile* quietPlugin()
        {
            RE::TESFile* found = nullptr;
            for (auto* file : RE::TESDataHandler::GetSingleton()->files) {
                if (file && file->GetFilename() != "Fallout4.esm" && file->threadSafeFileMap.size() == 0) {
                    found = file;
                }
            }
            return found;
        }

        /**
         * GetThreadSafeFileForThread (tested) makes a copy for a thread that doesn't exist; ten frames on,
         * ClearThreadSafeFiles empties the file's map; a second copy is made again and cleared again.
         */
        Step threadSafeFilesStep(Context& ctx)
        {
            auto& state = ctx.state<ThreadSafeState>();
            if (ctx.step() == 0) {
                state.file = quietPlugin();
                if (!state.file) {
                    return Step::fail("no plugin besides Fallout4.esm without thread-safe copies");
                }
                state.copy = state.file->GetThreadSafeFileForThread(NO_THREAD, 0x10000);
                ctx.note("plugin", std::string(state.file->GetFilename()));
                if (!state.copy || state.copy == state.file || state.copy->threadSafeParent != state.file || state.file->threadSafeFileMap.size() != 1) {
                    return Step::fail("GetThreadSafeFileForThread made no copy of the plugin");
                }
                return Step::next();
            }
            if (++state.frame < COPY_FRAMES) {
                return Step::next();
            }
            auto* file = state.file;
            if (file->threadSafeFileMap.size() != 1) {
                return Step::fail(std::format("{} copies of {}: a loader took one, nothing cleared", file->threadSafeFileMap.size(), file->GetFilename()));
            }
            file->ClearThreadSafeFiles();
            const auto afterFirst = file->threadSafeFileMap.size();
            auto* again = file->GetThreadSafeFileForThread(NO_THREAD, 0x10000);
            const auto remade = file->threadSafeFileMap.size();
            file->ClearThreadSafeFiles();
            const auto afterSecond = file->threadSafeFileMap.size();
            ctx.note("copies", std::format("1 -> {}; remade {} ({}) -> {}", afterFirst, remade, again != nullptr, afterSecond));
            if (afterFirst != 0 || remade != 1 || !again || afterSecond != 0) {
                return Step::fail("ClearThreadSafeFiles didn't empty the plugin's copies");
            }
            return Step::pass("the copies cleared twice");
        }

        // ---- NiStream

        constexpr const char* LOADER_NAME = "REBenchSweepLoader";

        RE::NiObject* createNothing()
        {
            return nullptr;
        }

        /**
         * The loader map's entry for a_name: the map (OG 1053925 / NG 2703535) is a NiTStringPointerMap whose buckets
         * are at 10 (capacity at 08, its hash divides by it), its count at 18, an entry {next, key, value} (VR 0x1C3FAA0).
         */
        struct LoaderMap
        {
            std::uint32_t count = 0;
            const void* value = nullptr;
            bool found = false;
        };

        LoaderMap readLoaderMap(const char* a_name)
        {
            static REL::Relocation<std::byte**> global{ REL::RelocationID(1053925, 2703535) };
            LoaderMap out;
            const auto* map = *global;
            if (!map) {
                return out;
            }
            const auto capacity = *reinterpret_cast<const std::uint32_t*>(map + 8);
            const auto* const* buckets = *reinterpret_cast<const std::byte* const* const*>(map + 0x10);
            out.count = *reinterpret_cast<const std::uint32_t*>(map + 0x18);
            for (std::uint32_t i = 0; buckets && i < capacity; ++i) {
                for (const auto* entry = buckets[i]; entry; entry = *reinterpret_cast<const std::byte* const*>(entry)) {
                    const auto* key = *reinterpret_cast<const char* const*>(entry + 8);
                    if (key && std::strcmp(key, a_name) == 0) {
                        out.found = true;
                        out.value = *reinterpret_cast<const void* const*>(entry + 0x10);
                    }
                }
            }
            return out;
        }

        /**
         * RegisterLoader puts the probe's name and function in the loader map, UnregisterLoader takes it out (the map
         * walked by hand). RemoveAllObjects empties topObjects on a stream of the probe's own: the inserted node's
         * reference is given back (VR 0x1C39C00 clears 358, 378 and the sizes).
         */
        Step niStreamStep(Context& ctx)
        {
            const auto before = readLoaderMap(LOADER_NAME);
            RE::NiStream::RegisterLoader(LOADER_NAME, createNothing);
            const auto registered = readLoaderMap(LOADER_NAME);
            RE::NiStream::UnregisterLoader(LOADER_NAME);
            const auto unregistered = readLoaderMap(LOADER_NAME);
            ctx.note("loader map",
                std::format("{} entries; registered {} ({}), unregistered {} ({})", before.count, registered.found, registered.count, unregistered.found, unregistered.count));
            if (before.found || !registered.found || registered.value != reinterpret_cast<const void*>(&createNothing) || registered.count != before.count + 1) {
                return Step::fail("RegisterLoader didn't add the name with its function");
            }
            if (unregistered.found || unregistered.count != before.count) {
                return Step::fail("UnregisterLoader left the name");
            }

            RE::NiPointer<RE::NiNode> node{ new RE::NiNode(0) };
            const auto references = node->refCount;
            auto* stream = RE::NiStream::Create();
            if (!stream) {
                return Step::fail("NiStream::Create made no stream");
            }
            const auto topCount = [&] {
                return *reinterpret_cast<const std::uint32_t*>(reinterpret_cast<const std::byte*>(&stream->topObjects) + 0x18);
            };
            stream->InsertObject(node.get());
            const auto held = node->refCount;
            const auto inserted = topCount();
            stream->RemoveAllObjects();
            const auto released = node->refCount;
            const auto removed = topCount();
            stream->Destroy();
            ctx.note("RemoveAllObjects", std::format("references {} -> {} -> {}, top objects {} -> {}", references, held, released, inserted, removed));
            if (held != references + 1 || inserted != 1 || released != references || removed != 0) {
                return Step::fail("RemoveAllObjects didn't empty topObjects and give the node's reference back");
            }
            return Step::pass("the loader added and removed; the stream's objects removed");
        }

        // ---- IEntryDB

        /**
         * An entry database of the probe's own laid out as IEntryDB (CL: vtable, eight EntryQueues {lock, head, tail} from
         * 08, step at C8), with a vtable whose UserFlush and DoLoadIfSameOrBetter record their calls. FlushLoads (VR
         * 0x1BEC820) calls UserFlush, then DoLoadIfSameOrBetter until false with the notify after each, then every
         * bucket's post-flush notifies; it returns UserFlush's count plus the loads.
         */
        struct FakeEntryDB
        {
            struct Queue
            {
                std::uint32_t lock = 0;
                std::uint32_t pad = 0;
                void* head = nullptr;
                void** tail = nullptr;
            };

            const void* const* vtable = nullptr;
            std::array<Queue, 8> queues{};
            std::uint32_t step = 0;
            std::uint32_t pad = 0;

            // what the vtable's functions saw
            void* userFlushNotify = nullptr;
            std::uint32_t userFlushPriority = 0;
            std::uint32_t loadsLeft = 2;
            std::uint32_t loadCalls = 0;
        };

        static_assert(offsetof(FakeEntryDB, queues) == 0x08 && offsetof(FakeEntryDB, step) == 0xC8);

        void fakeNothing(void*)
        {}

        void* fakeDtor(void* a_self, std::uint32_t)
        {
            return a_self;
        }

        bool fakeDoLoad(FakeEntryDB* a_self, std::uint32_t)
        {
            ++a_self->loadCalls;
            if (a_self->loadsLeft == 0) {
                return false;
            }
            --a_self->loadsLeft;
            return true;
        }

        void fakeMerge(FakeEntryDB*, std::uint32_t, std::uint32_t)
        {}

        std::uint32_t fakeUserFlush(FakeEntryDB* a_self, void* a_notify, std::uint32_t a_priority)
        {
            a_self->userFlushNotify = a_notify;
            a_self->userFlushPriority = a_priority;
            return 5;
        }

        const std::array<const void*, 6> FAKE_DB_VTABLE{
            reinterpret_cast<const void*>(&fakeDtor),
            reinterpret_cast<const void*>(&fakeNothing),
            reinterpret_cast<const void*>(&fakeNothing),
            reinterpret_cast<const void*>(&fakeDoLoad),
            reinterpret_cast<const void*>(&fakeMerge),
            reinterpret_cast<const void*>(&fakeUserFlush),
        };

        /**
         * A PostFlushNotify of the probe's own (vtable, state at 08, next at 10): DoOnNotify answers true (keep me) on its
         * first call only, so the second flush finalizes it (VR 0x1BEDBC0: false calls DoOnFinalize).
         */
        struct FakeNotify
        {
            const void* const* vtable = nullptr;
            std::uint32_t state = 0;
            FakeNotify* next = nullptr;
            std::uint32_t notified = 0;
            std::uint32_t finalized = 0;
        };

        static_assert(offsetof(FakeNotify, state) == 0x08 && offsetof(FakeNotify, next) == 0x10);

        bool fakeOnNotify(FakeNotify* a_self)
        {
            return ++a_self->notified < 2;
        }

        void fakeOnFinalize(FakeNotify* a_self)
        {
            ++a_self->finalized;
        }

        const std::array<const void*, 3> FAKE_NOTIFY_VTABLE{
            reinterpret_cast<const void*>(&fakeDtor),
            reinterpret_cast<const void*>(&fakeOnNotify),
            reinterpret_cast<const void*>(&fakeOnFinalize),
        };

        // A NotifyLoadDone of the probe's own: vtable, then the count of its calls.
        struct FakeLoadDone
        {
            const void* const* vtable = nullptr;
            std::uint32_t calls = 0;
        };

        void fakeLoadDone(FakeLoadDone* a_self)
        {
            ++a_self->calls;
        }

        const std::array<const void*, 2> FAKE_LOAD_DONE_VTABLE{
            reinterpret_cast<const void*>(&fakeDtor),
            reinterpret_cast<const void*>(&fakeLoadDone),
        };

        /**
         * RegisterPostFlushNotify queues a notify in its bucket (state reset); FlushPostFlushNotify runs that bucket only
         * and keeps a notify that asks to stay; FlushLoads runs UserFlush, the loads, then every bucket. The objects are
         * heap-held for the session in case a failed step leaves one queued.
         */
        Step entryDBStep(Context& ctx)
        {
            auto* db = new FakeEntryDB();
            db->vtable = FAKE_DB_VTABLE.data();
            for (auto& queue : db->queues) {
                queue.tail = &queue.head;
            }
            auto* first = new FakeNotify{ FAKE_NOTIFY_VTABLE.data(), 3 };
            auto* second = new FakeNotify{ FAKE_NOTIFY_VTABLE.data(), 3 };
            auto* entryDB = reinterpret_cast<RE::BSResource::IEntryDB*>(db);
            using Notify = RE::BSResource::IEntryDB::PostFlushNotify;

            entryDB->RegisterPostFlushNotify(reinterpret_cast<Notify*>(first), 2);
            entryDB->RegisterPostFlushNotify(reinterpret_cast<Notify*>(second), 7);
            const bool queued = db->queues[2].head == first && db->queues[7].head == second && first->state == 0 && second->state == 0;
            ctx.note("registered", std::format("bucket 2 {}, bucket 7 {}, states {} {}", db->queues[2].head == first, db->queues[7].head == second, first->state, second->state));
            if (!queued) {
                return Step::fail("RegisterPostFlushNotify didn't queue the notifies in their buckets with state 0");
            }
            entryDB->FlushPostFlushNotify(2);
            ctx.note("FlushPostFlushNotify(2)", std::format("first notified {} finalized {}, second notified {}", first->notified, first->finalized, second->notified));
            if (first->notified != 1 || first->finalized != 0 || second->notified != 0 || db->queues[2].head != first) {
                return Step::fail("FlushPostFlushNotify(2) didn't run bucket 2 alone and keep the notify that stays");
            }
            FakeLoadDone loadDone{ FAKE_LOAD_DONE_VTABLE.data() };
            const auto flushed = entryDB->FlushLoads(reinterpret_cast<RE::BSResource::IEntryDB::NotifyLoadDone*>(&loadDone), 3);
            ctx.note("FlushLoads",
                std::format("{}; UserFlush({}, {}), {} load calls, {} load-done calls; first {} / {}, second {} / {}",
                    flushed,
                    db->userFlushNotify == &loadDone,
                    db->userFlushPriority,
                    db->loadCalls,
                    loadDone.calls,
                    first->notified,
                    first->finalized,
                    second->notified,
                    second->finalized));
            if (flushed != 7 || db->userFlushNotify != &loadDone || db->userFlushPriority != 3 || db->loadCalls != 3 || loadDone.calls != 2) {
                return Step::fail("FlushLoads didn't run UserFlush and the loads as the engine's order has them");
            }
            if (first->notified != 2 || first->finalized != 1 || second->notified != 1 || second->finalized != 0) {
                return Step::fail("FlushLoads didn't run the post-flush notifies of every bucket");
            }
            return Step::pass("the notifies queued, flushed by bucket and by FlushLoads");
        }

        // ---- Archive2

        /**
         * Takes the stream-opened events a probe sends through the source itself.
         */
        class OpenedSink final : public RE::BSTEventSink<RE::BSResource::Archive2::StreamOpenedEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::BSResource::Archive2::StreamOpenedEvent&, RE::BSTEventSource<RE::BSResource::Archive2::StreamOpenedEvent>*) override
            {
                ++events;
                return RE::BSEventNotifyControl::kContinue;
            }

            std::uint32_t events = 0;
        };

        /**
         * Archive2's manager (OG 455726 / NG 2703380): the Index at 08 (VR 0x1BF3D10 builds it there; NG/AE KillSDM
         * unregisters rbp+8), the stream-opened event source at 1D18 (1.11.x 7118, the functions' own `add`).
         */
        std::byte* archiveManager()
        {
            static REL::Relocation<std::byte**> global{ REL::RelocationID(455726, 2703380) };
            return *global;
        }

        /**
         * The Index's ClearRegistryEvent sink (its vtable at 08) has ProcessClearRegistryEventID in slot 1; the sink
         * registered through the binding gets an event the source sends and none after it is unregistered;
         * GetDataFileIndex of each data file's name ID is its place, of an unknown ID the count; a ReaderStream's
         * DoPrefetchAll answers as its source's DoPrefetchAt with the reader's size and offset (VR 0x1BEFD10).
         */
        Step archiveStep(Context& ctx)
        {
            auto* manager = archiveManager();
            if (!manager) {
                return Step::fail("Archive2's manager isn't made");
            }
            using Index = RE::BSResource::Archive2::Index;
            auto* index = reinterpret_cast<Index*>(manager + 8);
            if (!className(index).contains("Archive2::Index")) {
                return Step::fail("the manager's Index is a " + className(index));
            }
            REL::Relocation<std::uintptr_t> hook{ Index::ProcessClearRegistryEventID };
            const auto* sinkVtable = *reinterpret_cast<const std::uintptr_t* const*>(manager + 0x10);
            ctx.note("ClearRegistryEvent sink slot 1", std::format("{:X}, the ID {:X}", sinkVtable[1] - REL::Module::get().base(), hook.address() - REL::Module::get().base()));
            if (sinkVtable[1] != hook.address()) {
                return Step::fail("the Index's ClearRegistryEvent ProcessEvent isn't ProcessClearRegistryEventID");
            }

            using OpenedEvent = RE::BSResource::Archive2::StreamOpenedEvent;
            auto* source = reinterpret_cast<RE::BSTEventSource<OpenedEvent>*>(manager + (REL::Module::IsAE() ? 0x7118 : 0x1D18));
            OpenedSink sink;
            const OpenedEvent event{};
            RE::BSResource::RegisterArchiveStreamOpenedEventSink(&sink);
            source->Notify(event);
            const auto whileRegistered = sink.events;
            RE::BSResource::UnregisterArchiveStreamOpenedEventSink(&sink);
            source->Notify(event);
            ctx.note("stream-opened sink", std::format("{} event(s) registered, {} after", whileRegistered, sink.events));
            if (whileRegistered != 1 || sink.events != 1) {
                return Step::fail("the sink didn't get the source's event while registered only");
            }

            const auto count = index->GetMember(&Index::dataFileCount);
            const auto& ids = index->GetMember(&Index::dataFileNameIDs);
            const auto known = std::min<std::uint32_t>(count, static_cast<std::uint32_t>(std::size(ids)));
            // A mod can take the data files over: Addictol's Archive Limits replaces Index::AddDataFile (1.11.240 2269366) with one
            // that keeps the files and their IDs in its own arrays and fills only the name table and the count, so the Index's
            // own IDs stay empty and none of them is found
            bool ownIds = false;
            for (std::uint32_t i = 0; i < known && !ownIds; ++i) {
                ownIds = ids[i] != RE::BSResource::ID{};
            }
            std::uint32_t wrong = 0;
            for (std::uint32_t i = 0; ownIds && i < known; ++i) {
                if (index->GetDataFileIndex(ids[i]) != i) {
                    ++wrong;
                }
            }
            RE::BSResource::ID unknown{};
            unknown.GenerateFromPath("REBench\\sweep-no-such-archive.ba2");
            const auto missing = index->GetDataFileIndex(unknown);
            ctx.note("GetDataFileIndex",
                ownIds ? std::format("{} data files, {} wrong, an unknown ID gives {}", count, wrong, missing)
                       : std::format("{} data files, their IDs not in the Index (a mod keeps them), an unknown ID gives {}", count, missing));
            if (count == 0 || wrong != 0 || missing != count) {
                return Step::fail("GetDataFileIndex doesn't give each data file's place, or the count for an unknown ID");
            }

            std::unique_ptr<const RE::BSResourceNiBinaryStream> file;
            for (const char* path : { "Interface\\HUDMenu.swf", "Interface\\CreditsMenu.swf", "Interface\\SleepWaitMenu.swf", "Meshes\\Marker_Error.nif" }) {
                file = std::make_unique<const RE::BSResourceNiBinaryStream>(path);
                if (className(file->stream.get()) == "BSResource::Archive2::ReaderStream") {
                    break;
                }
                file.reset();
            }
            if (!file) {
                return Step::fail("none of the files is read from an archive: loose files override them");
            }
            using Reader = RE::BSResource::Archive2::ReaderStream;
            const auto* reader = static_cast<const Reader*>(file->stream.get());
            const auto* readerSource = reader->GetMember(&Reader::source).get();
            const std::uint64_t size = reader->IsCompressed() ? reader->GetMember(&Reader::compressedSize) : reader->GetMember(&Reader::uncompressedSize);
            const auto offset = reader->GetMember(&Reader::startOffset);
            const auto result = reader->Reader::DoPrefetchAll(1);
            const auto expected = (readerSource->GetFlags() & 1) ? static_cast<RE::BSResource::ErrorCode>(8) : readerSource->DoPrefetchAt(size, offset, 1);
            ctx.note("DoPrefetchAll", std::format("{} ({} bytes at {}), the source's DoPrefetchAt {}", std::to_underlying(result), size, offset, std::to_underlying(expected)));
            if (result != expected) {
                return Step::fail("DoPrefetchAll doesn't answer as its source's DoPrefetchAt over the reader's bytes");
            }
            return Step::pass("the hook ID's slot, the sink, the data file indices and the prefetch");
        }

        // ---- IOManager

        /**
         * The IO manager's task thread (VR 1280, 1.10.163 13C0, 1.10.984+ 1440) and paused flag (VR 12F8, 1438, 14B8),
         * from Pause/Resume on each runtime. BSTaskThread::Pause adds 1 to the low dword at 80, Resume to the high one
         * (VR 0x1D22110 / 0x1D22210).
         */
        struct IOOffsets
        {
            std::ptrdiff_t thread;
            std::ptrdiff_t paused;
        };

        IOOffsets ioOffsets()
        {
            if (REL::Module::IsVR()) {
                return { 0x1280, 0x12F8 };
            }
            return REL::Module::IsF4() ? IOOffsets{ 0x13C0, 0x1438 } : IOOffsets{ 0x1440, 0x14B8 };
        }

        /**
         * Pause and Resume on the IO manager, one after the other in a step: the task thread's pause and resume counts
         * each go up by one, and the paused flag is set between them (when nothing had paused it before) and cleared after.
         */
        Step ioPauseStep(Context& ctx)
        {
            auto* manager = RE::IOManager::GetSingleton();
            if (!manager || !className(manager).contains("IOManager")) {
                return Step::fail("the IO manager is a " + className(manager));
            }
            const auto offsets = ioOffsets();
            auto* base = reinterpret_cast<std::byte*>(manager);
            auto* thread = *reinterpret_cast<std::byte**>(base + offsets.thread);
            if (!thread) {
                return Step::fail("the IO manager has no task thread");
            }
            const auto counts = [&] {
                return *reinterpret_cast<volatile std::uint64_t*>(thread + 0x80);
            };
            const auto paused = [&] {
                return *reinterpret_cast<volatile std::uint8_t*>(base + offsets.paused);
            };
            const auto before = counts();
            const auto flagBefore = paused();
            manager->Pause();
            const auto during = counts();
            const auto flagDuring = paused();
            manager->Resume();
            const auto after = counts();
            const auto flagAfter = paused();
            const auto pauses = [](std::uint64_t a_value) {
                return static_cast<std::uint32_t>(a_value);
            };
            const auto resumes = [](std::uint64_t a_value) {
                return static_cast<std::uint32_t>(a_value >> 32);
            };
            ctx.note("task thread",
                std::format("{}, pauses {} -> {} -> {}, resumes {} -> {} -> {}; flag {} {} {}",
                    className(thread),
                    pauses(before),
                    pauses(during),
                    pauses(after),
                    resumes(before),
                    resumes(during),
                    resumes(after),
                    flagBefore,
                    flagDuring,
                    flagAfter));
            if (pauses(during) != pauses(before) + 1 || resumes(during) != resumes(before) || resumes(after) != resumes(before) + 1 || pauses(after) != pauses(during)) {
                return Step::fail("Pause and Resume didn't count on the IO manager's task thread");
            }
            const bool wasRunning = pauses(before) == resumes(before);
            if (wasRunning && (flagDuring != 1 || flagAfter != 0)) {
                return Step::fail("the IO manager's paused flag didn't follow Pause and Resume");
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("Sweep", "files-system-file", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSSystemFile::DoOpen/DoFlush/Invalidate on the probe's own temporary file, checked through Windows",
        },
        systemFileStep);

    REBENCH_PROBE("Sweep", "files-bsfile", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "NiFile::DiskRead, BSFile::ChangeBufferSize/Prefetch/SetPageCache/Close on an engine-made BSFile of the probe's own file; "
                           "Prefetch on Fallout4.esm's file",
        },
        bsFileStep);

    REBENCH_PROBE("Sweep", "files-plugin-writer", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESFile::EasyWrite/CloseGroup/EndGroup on a TESFile of the probe's own writing a temporary file, read back from disk",
        },
        pluginWriterStep);

    REBENCH_PROBE("Sweep", "files-thread-safe-files", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "TESFile::ClearThreadSafeFiles empties a plugin's copies (one made for a thread that doesn't exist)",
        },
        threadSafeFilesStep);

    REBENCH_PROBE("Sweep", "files-ni-stream", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "NiStream::RegisterLoader/UnregisterLoader against the loader map; RemoveAllObjects on a stream of the probe's own",
        },
        niStreamStep);

    REBENCH_PROBE("Sweep", "files-entry-db", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "IEntryDB::RegisterPostFlushNotify/FlushPostFlushNotify/FlushLoads on an entry database and notifies of the probe's own",
        },
        entryDBStep);

    REBENCH_PROBE("Sweep", "files-archive", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Archive2::Index::ProcessClearRegistryEventID (the sink's slot 1), Register/UnregisterArchiveStreamOpenedEventSink, "
                           "Index::GetDataFileIndex, ReaderStream::DoPrefetchAll",
        },
        archiveStep);

    REBENCH_PROBE("Sweep", "files-io-pause", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "IOManager::Pause/Resume count on the IO manager's task thread and set its paused flag",
        },
        ioPauseStep);
}
