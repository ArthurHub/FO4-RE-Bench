// Round 17a, load: the two load-path bindings no session reaches. TESDataHandler::RegisterAdditionalArchivesForFile runs
// for each plugin in CompileFiles (VR's call is Daytripper4's), so it is called for a plugin name of the probe's own with
// an archive of its own beside it. NiStream::SetNumberOfLinkIDs has one caller, NiKeyframeManager::LoadBinary, and no
// vanilla file streams a NiKeyframeManager: the probe streams one of its own.

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DWatches.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r17a_load
{
    namespace
    {
        using namespace d_common;

        void putU16(std::string& a_bytes, const std::uint16_t a_value)
        {
            a_bytes.append(reinterpret_cast<const char*>(&a_value), sizeof(a_value));
        }

        void putU32(std::string& a_bytes, const std::uint32_t a_value)
        {
            a_bytes.append(reinterpret_cast<const char*>(&a_value), sizeof(a_value));
        }

        void putU64(std::string& a_bytes, const std::uint64_t a_value)
        {
            a_bytes.append(reinterpret_cast<const char*>(&a_value), sizeof(a_value));
        }

        std::uint32_t u32At(const std::string& a_bytes, const std::size_t a_at)
        {
            std::uint32_t value = 0;
            if (a_at + 4 <= a_bytes.size()) {
                std::memcpy(&value, a_bytes.data() + a_at, 4);
            }
            return value;
        }

        std::uint16_t u16At(const std::string& a_bytes, const std::size_t a_at)
        {
            std::uint16_t value = 0;
            if (a_at + 2 <= a_bytes.size()) {
                std::memcpy(&value, a_bytes.data() + a_at, 2);
            }
            return value;
        }

        // ================================================================ load-additional-archives

        // the probe's folder in Data: its archives stay open for the session once registered
        constexpr std::string_view ARCHIVE_FOLDER = "REBenchProbe_arch";

        std::filesystem::path archiveFolder()
        {
            return std::filesystem::current_path() / "Data" / std::string(ARCHIVE_FOLDER);
        }

        /**
         * Deletes the probe's archive folder; an archive the engine still holds open (registered earlier this session)
         * stays. Answers whether the folder is gone.
         */
        bool removeArchives()
        {
            std::error_code error;
            std::filesystem::remove_all(archiveFolder(), error);
            return !std::filesystem::exists(archiveFolder(), error);
        }

        /**
         * A GNRL BA2 (version 1) holding a_text as its one stored (uncompressed) file a_path, relative to Data: the
         * record's file, extension and folder hashes are BSResource::ID::GenerateFromPath's (tested), which the archive
         * index keys by; the name table holds the path.
         */
        std::string makeArchive(const std::string& a_path, const std::string& a_text)
        {
            RE::BSResource::ID id{};
            id.GenerateFromPath(a_path.c_str());
            constexpr std::uint64_t HEADER = 24;
            constexpr std::uint64_t RECORD = 36;
            const std::uint64_t dataAt = HEADER + RECORD;
            std::string bytes = "BTDX";
            putU32(bytes, 1);
            bytes += "GNRL";
            putU32(bytes, 1);
            putU64(bytes, dataAt + a_text.size());
            putU32(bytes, id.file);
            putU32(bytes, id.ext);
            putU32(bytes, id.dir);
            putU32(bytes, 0x00100100);
            putU64(bytes, dataAt);
            putU32(bytes, 0);
            putU32(bytes, static_cast<std::uint32_t>(a_text.size()));
            putU32(bytes, 0xBAADF00D);
            bytes += a_text;
            putU16(bytes, static_cast<std::uint16_t>(a_path.size()));
            bytes += a_path;
            return bytes;
        }

        /**
         * The file a_path (relative to Data) as BSResource reads it (BSResourceNiBinaryStream, tested), empty when none.
         */
        std::string readResource(const std::string& a_path)
        {
            RE::BSResourceNiBinaryStream stream(a_path.c_str());
            if (!stream.good() || !stream.stream) {
                return {};
            }
            std::string bytes(256, '\0');
            std::uint64_t read = 0;
            stream.stream->DoRead(bytes.data(), bytes.size(), read);
            bytes.resize(static_cast<std::size_t>(read));
            return bytes;
        }

        /**
         * The next compile index: the number of compiled files GetCompiledFile (tested) gives, as VR's caller passes its
         * loaded count. Never 0, which the function ignores.
         */
        std::uint32_t nextCompileIndex()
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            std::uint32_t count = 0;
            while (handler && count < 0xFD && handler->GetCompiledFile(static_cast<std::int32_t>(count))) {
                ++count;
            }
            return (std::max)(count, 1u);
        }

        /**
         * The voice suffix the engine appends: sLanguage:General's value (read by type), "en" without one.
         */
        std::string language()
        {
            auto* setting = RE::GetINISetting("sLanguage:General");
            if (!setting || setting->GetType() != RE::Setting::SETTING_TYPE::kString || setting->GetString().empty()) {
                return "en";
            }
            return std::string(setting->GetString());
        }

        /**
         * RegisterAdditionalArchivesForFile for "REBenchProbe_arch\Voices<n>.esp" with a GNRL archive of the probe's own
         * at "Data\REBenchProbe_arch\Voices<n> - Voices_<sLanguage>.ba2", the name the function derives (SplitExt keeps the
         * folder): with index 0 nothing changes; with the next compile index the archive's one text file reads back through
         * BSResource, where before it didn't (the archive directory, IEntryDB::ExistsIn, tested, is noted each time).
         */
        Step additionalArchivesStep(Context& ctx)
        {
            static std::atomic<std::uint32_t> runs{ 0 };
            const auto run = ++runs;
            ctx.note("earlier archives deleted", removeArchives() ? "yes (or none)" : "no: one is open from an earlier run this session");
            const auto lang = language();
            const auto base = std::format("{}\\Voices{}", ARCHIVE_FOLDER, run);
            const auto plugin = base + ".esp";
            const auto archive = std::format("{} - Voices_{}.ba2", base, lang);
            const auto inside = std::format("rebenchprobe\\arch{}.txt", run);
            const auto text = std::format("REBench r17a archive {} for {}", run, plugin);
            std::error_code error;
            std::filesystem::create_directories(archiveFolder(), error);
            const auto file = std::filesystem::current_path() / "Data" / archive;
            {
                std::ofstream out{ file, std::ios::binary | std::ios::trunc };
                const auto bytes = makeArchive(inside, text);
                out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            }
            if (!std::filesystem::exists(file, error)) {
                return Step::fail("couldn't write Data\\" + archive);
            }
            RE::BSResource::ID id{};
            id.GenerateFromPath(inside.c_str());
            const auto seen = [&] {
                return std::format("in the archive directory {}, read back '{}'", RE::BSResource::IEntryDB::ExistsIn(id), readResource(inside));
            };
            // judged by the read-back: ExistsIn is noted, so a directory that isn't refreshed can't fail the probe
            // the archive's stream can read on past the file into the archive's name table (seen on VR): the file's
            // text must start what reads back
            const auto inDirectory = [&] {
                return readResource(inside).starts_with(text);
            };
            const auto cleanup = [&](Step a_step) {
                std::error_code ignored;
                std::filesystem::remove(file, ignored);
                const bool gone = !std::filesystem::exists(file, ignored);
                if (gone) {
                    std::filesystem::remove(archiveFolder(), ignored);
                }
                ctx.note("archive file", gone ? std::string("deleted") : std::string("open in the engine: deleted at the next plugin load or run"));
                return a_step;
            };
            ctx.note("archive", std::format("Data\\{} ({} for {})", archive, inside, plugin));
            const auto before = seen();
            ctx.note("before", before);
            if (inDirectory()) {
                return cleanup(Step::fail("the archive's file was found before the call"));
            }
            RE::TESDataHandler::RegisterAdditionalArchivesForFile(plugin.c_str(), 0);
            const auto afterZero = seen();
            ctx.note("index 0", afterZero);
            if (inDirectory()) {
                return cleanup(Step::fail("index 0 registered the archive (the function returns at once for the game's master)"));
            }
            const auto index = nextCompileIndex();
            RE::TESDataHandler::RegisterAdditionalArchivesForFile(plugin.c_str(), index);
            const auto after = seen();
            ctx.note(std::format("index {}", index), after);
            if (!inDirectory()) {
                if (GetModuleHandleW(L"Addictol.dll")) {
                    return cleanup(Step::skip("the archive's file wasn't found after the call, and Addictol (which keeps data-file IDs outside Archive2::Index) is loaded"));
                }
                return cleanup(Step::fail(std::format("the archive {} wasn't registered: its file doesn't read back through BSResource", archive)));
            }
            return cleanup(Step::pass(std::format("the plugin's voice archive ({}) was registered: its file reads back through BSResource; index 0 registered nothing", archive)));
        }

        // ================================================================ load-keyframe-links: NiStream::SetNumberOfLinkIDs

        /**
         * NiKeyframeManager's stream creator (no arguments, 0x70 bytes, constructed): the factory NiStream's loader map
         * holds (VR 0x1CBB3C0, OG 75983) jumps to it; NG and AE have it as the factory itself.
         */
        RE::NiObject* makeKeyframeManager()
        {
            using func_t = RE::NiObject* (*)();
            static const REL::Relocation<func_t> make{ REL::VariantID(980722, 2272949, 0x1CBB1A0) };
            return make();
        }

        // the binding's watch, shared with R14/files-load-form's (one watch per binding name)
        re::WatchSpec linkIDsSpec()
        {
            const REL::Relocation<std::uintptr_t> at{ REL::VariantID(134524, 2270595, 0x1C3A980) };
            return { .binding = "NiStream::SetNumberOfLinkIDs", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        constexpr const char* SEQUENCE_NAME = "REBenchSeq";

        /**
         * What the watches saw of the probe's loading stream, kept on the loading thread as each call returned.
         */
        struct LinkSeen
        {
            std::atomic<std::uint64_t> loader{ 0 };
            std::mutex lock;
            std::vector<std::pair<std::uint32_t, std::uint32_t>> counts; // (count, thread)
            std::vector<std::uint32_t> numbers;
            std::vector<std::uint64_t> objects;
        };

        LinkSeen& linkSeen()
        {
            static LinkSeen seen;
            return seen;
        }

        /**
         * Finds the block-size table of a saved two-object stream (block types 0 then 1, the manager first): the string
         * table and groups after it must end where the two blocks start, and the footer must name the roots 0 and 1.
         * Answers the table's offset, npos when not exactly one place fits.
         */
        std::size_t blockSizeTable(const std::string& a_nif)
        {
            constexpr std::uint64_t FOOTER = 12;
            const std::uint64_t total = a_nif.size();
            if (total < 64 || u32At(a_nif, total - 12) != 2 || u32At(a_nif, total - 8) != 0 || u32At(a_nif, total - 4) != 1) {
                return std::string::npos;
            }
            std::size_t found = std::string::npos;
            int fits = 0;
            for (std::uint64_t p = 4; p + 16 < total; ++p) {
                if (u16At(a_nif, p - 4) != 0 || u16At(a_nif, p - 2) != 1) {
                    continue;
                }
                const std::uint64_t first = u32At(a_nif, p);
                const std::uint64_t second = u32At(a_nif, p + 4);
                if (first == 0 || second == 0 || first + second + FOOTER > total) {
                    continue;
                }
                const auto data = total - FOOTER - first - second;
                auto at = p + 8;
                if (at + 8 > data) {
                    continue;
                }
                const std::uint64_t strings = u32At(a_nif, at);
                at += 8;
                bool fit = strings < 64;
                for (std::uint64_t i = 0; fit && i < strings; ++i) {
                    fit = at + 4 <= data;
                    at += fit ? 4 + static_cast<std::uint64_t>(u32At(a_nif, at)) : 0;
                }
                if (!fit || at + 4 > data) {
                    continue;
                }
                at += 4 + 4 * static_cast<std::uint64_t>(u32At(a_nif, at));
                if (at == data) {
                    found = static_cast<std::size_t>(p);
                    ++fits;
                }
            }
            return fits == 1 ? found : std::string::npos;
        }

        /**
         * The loaded top object a_index, null past the end.
         */
        RE::NiObject* topAt(RE::NiStream& a_stream, const std::uint32_t a_index)
        {
            const auto& tops = a_stream.topObjects;
            return a_index < tops.used_size() && tops.data() ? tops[a_index].get() : nullptr;
        }

        /**
         * A NiKeyframeManager of the probe's own streamed out with a named node and back in. The manager saves as
         * NiObjectNET (it has no SaveBinary of its own), so the probe adds to its block what its LoadBinary reads after
         * that: one entry, a link (flag 0) to the node. LoadBinary then calls SetNumberOfLinkIDs (watched) with the
         * loader and 1, LinkObject reads the 1 back (GetNumberOfLinkIDs, tested) and takes the node by its link.
         */
        Step keyframeLinksStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ linkIDsSpec(), d_watch::NiStream__GetNumberOfLinkIDs(), d_watch::NiStream__GetObjectFromLinkID() };
            const auto watches = installAll(ctx, specs);
            for (std::size_t i = 0; i < watches.size(); ++i) {
                if (!watches[i]->written()) {
                    if (i == 0 && watches[i]->failure().contains("only at game load")) {
                        return Step::skip(
                            "SetNumberOfLinkIDs takes its hook only at plugin load on this runtime (R14/files-load-form's load hooks write it): " + watches[i]->failure());
                    }
                    return Step::fail(std::format("{}: no hook ({})", specs[i].binding, watches[i]->failure()));
                }
            }
            auto& seen = linkSeen();
            {
                const std::scoped_lock lock(seen.lock);
                seen.counts.clear();
                seen.numbers.clear();
                seen.objects.clear();
            }
            watches[0]->setAfter([](const re::WatchCall& a_call) {
                auto& kept = linkSeen();
                if (a_call.args[0] && a_call.args[0] == kept.loader.load()) {
                    const std::scoped_lock lock(kept.lock);
                    kept.counts.emplace_back(static_cast<std::uint32_t>(a_call.args[1]), a_call.thread);
                }
            });
            watches[1]->setAfter([](const re::WatchCall& a_call) {
                auto& kept = linkSeen();
                if (a_call.args[0] && a_call.args[0] == kept.loader.load()) {
                    const std::scoped_lock lock(kept.lock);
                    kept.numbers.push_back(static_cast<std::uint32_t>(a_call.result));
                }
            });
            watches[2]->setAfter([](const re::WatchCall& a_call) {
                auto& kept = linkSeen();
                if (a_call.args[0] && a_call.args[0] == kept.loader.load()) {
                    const std::scoped_lock lock(kept.lock);
                    kept.objects.push_back(a_call.result);
                }
            });

            RE::NiPointer<RE::NiObject> manager{ makeKeyframeManager() };
            RE::NiPointer<RE::NiNode> node{ RE::NiNode::Create(0) };
            if (className(manager.get()) != "NiKeyframeManager" || !node) {
                return Step::fail(std::format("the creator made a {}", className(manager.get())));
            }
            node->name = SEQUENCE_NAME;
            auto* saver = RE::NiStream::Create();
            if (!saver) {
                return Step::fail("NiStream::Create made no stream");
            }
            saver->InsertObject(manager.get());
            saver->InsertObject(node.get());
            char* buffer = nullptr;
            std::uint64_t bufferSize = 0;
            const bool saved = saver->Save(buffer, bufferSize) && buffer && bufferSize;
            std::string nif = saved ? std::string(buffer, static_cast<std::size_t>(bufferSize)) : std::string();
            saver->Destroy();
            if (!saved) {
                return Step::fail("NiStream::Save gave no bytes");
            }
            const auto table = blockSizeTable(nif);
            if (table == std::string::npos) {
                return Step::fail(std::format("no single block-size table fits the {} saved bytes", nif.size()));
            }
            const std::size_t managerSize = u32At(nif, table);
            const std::size_t nodeSize = u32At(nif, table + 4);
            const auto blocks = nif.size() - 12 - managerSize - nodeSize;
            ctx.note("saved",
                std::format("{} bytes; block sizes at {}: the manager {} (NiObjectNET), the node {}; blocks at {}", nif.size(), table, managerSize, nodeSize, blocks));
            // the entries LoadBinary reads past NiObjectNET: a count of 1, then flag 0 (a link) and the node's block index 1
            std::string entries;
            putU32(entries, 1);
            entries.push_back('\0');
            putU32(entries, 1);
            nif.insert(blocks + managerSize, entries);
            const auto grown = static_cast<std::uint32_t>(managerSize + entries.size());
            std::memcpy(nif.data() + table, &grown, sizeof(grown));

            auto* loader = RE::NiStream::Create();
            if (!loader) {
                return Step::fail("NiStream::Create made no loading stream");
            }
            seen.loader = reinterpret_cast<std::uint64_t>(loader);
            const bool loaded = loader->Load(nif.data(), nif.size());
            seen.loader = 0;
            auto* loadedManager = loaded ? topAt(*loader, 0) : nullptr;
            auto* loadedNode = loaded ? topAt(*loader, 1) : nullptr;
            const auto nodeName = loadedNode ? std::string(static_cast<RE::NiObjectNET*>(loadedNode)->name.c_str()) : std::string();
            const auto managerName = className(loadedManager); // read now: Destroy below releases the loaded objects
            std::vector<std::pair<std::uint32_t, std::uint32_t>> counts;
            std::vector<std::uint32_t> numbers;
            std::vector<std::uint64_t> objects;
            {
                const std::scoped_lock lock(seen.lock);
                counts = seen.counts;
                numbers = seen.numbers;
                objects = seen.objects;
            }
            std::string countText;
            for (const auto& [count, thread] : counts) {
                countText += std::format("{} (thread {}{}) ", count, thread, thread == GetCurrentThreadId() ? ", this one" : "");
            }
            std::string numberText;
            for (const auto number : numbers) {
                numberText += std::format("{} ", number);
            }
            ctx.note("loaded", std::format("{}: {} and {} '{}'", loaded, managerName, className(loadedNode), nodeName));
            ctx.note("SetNumberOfLinkIDs on the loader", countText.empty() ? std::string("none") : countText);
            ctx.note("GetNumberOfLinkIDs on the loader", numberText.empty() ? std::string("none") : numberText);
            const bool nodeLinked = loadedNode && std::ranges::find(objects, reinterpret_cast<std::uint64_t>(loadedNode)) != objects.end();
            ctx.note("GetObjectFromLinkID gave the node", nodeLinked ? "yes" : "no");
            loader->Destroy();
            if (!loaded || managerName != "NiKeyframeManager" || nodeName != SEQUENCE_NAME) {
                return Step::fail("the stream didn't load the manager and the node back");
            }
            if (counts.size() != 1 || counts[0].first != 1 || counts[0].second != GetCurrentThreadId()) {
                return Step::fail("NiKeyframeManager::LoadBinary didn't call SetNumberOfLinkIDs once with the loader and its one link, on this thread");
            }
            if (std::ranges::find(numbers, 1u) == numbers.end() || !nodeLinked) {
                return Step::fail("LinkObject didn't read the count back (GetNumberOfLinkIDs) and take the node by its link");
            }
            return Step::pass("NiKeyframeManager::LoadBinary set its one link with SetNumberOfLinkIDs(loader, 1); LinkObject read 1 back and took the node");
        }
    }

    REBENCH_PROBE("R17a", "load-additional-archives", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESDataHandler::RegisterAdditionalArchivesForFile for a plugin name of the probe's own beside a GNRL BA2 of its own named as the function "
                           "derives it (<name> - Voices_<sLanguage>.ba2): index 0 registers nothing; the next compile index registers it, its file then read "
                           "back through BSResource (ExistsIn noted). The open archive is deleted at the next plugin load or run",
            .atLoad =
                [] {
                    removeArchives();
                } },
        additionalArchivesStep);

    REBENCH_PROBE("R17a", "load-keyframe-links", Safety::Safe,
        { .kind = Kind::Hook,
            .frameBudget = 5,
            .description = "NiStream::SetNumberOfLinkIDs (watched) from NiKeyframeManager::LoadBinary, its one caller: a manager of the probe's own streamed out "
                           "with a node and back in, one link to the node added to its block: the loader and 1 on this thread; LinkObject reads the 1 back "
                           "(GetNumberOfLinkIDs, tested) and takes the node (GetObjectFromLinkID)" },
        keyframeLinksStep);
}
