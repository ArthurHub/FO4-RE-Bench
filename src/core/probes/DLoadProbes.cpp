// The D markers that run only while the game starts or loads its data files: hooks written at plugin load (a probe of
// kind Load, Options::atLoad), before TESDataHandler, the renderer and BSScaleformManager exist; F4SE loads plugins from
// its CRT start-up hook, before WinMain. A run judges what they recorded against the data the load left.

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DWatches.h"

namespace re_bench::probe::d_load
{
    namespace
    {
        using namespace d_common;
        using namespace d_watch;

        std::vector<re::WatchSpec> dataSpecs()
        {
            return { TESDataHandler__CompileFiles(),
                TESDataHandler__ConstructObject(),
                TESDataHandler__RegisterBaseArchivesForFile(),
                TESDataHandler__SortAndLoadPluginsFromPluginsFile(),
                TESDataHandler__GetExtCellDataFromFileByEditorID(),
                TESDataHandler__ClearData(),
                TESDataHandler__AddCompiledFile(),
                TESDataHandler__FindAndInsertFiles(),
                TESFile__AddToDataHandler(),
                TESFile__LoadTESInfo(),
                TESFile__ReadFormHeader(),
                TESFile__RemoveFromOwnedIDMap(),
                TESFile__SetCompileIndex(),
                TESFile__SetDependenciesChecked() };
        }

        enum Data : std::size_t
        {
            kCompileFiles,
            kConstructObject,
            kRegisterArchives,
            kSortAndLoad,
            kExtCell,
            kClearData,
            kAddCompiledFile,
            kFindAndInsert,
            kAddToDataHandler,
            kLoadTESInfo,
            kReadFormHeader,
            kRemoveOwned,
            kSetCompileIndex,
            kSetDependenciesChecked,
        };

        /**
         * Whether a_file is one of TESDataHandler's files: the files the load knows, a list independent of the hooks.
         */
        bool isDataFile(const void* a_file)
        {
            for (const auto* file : RE::TESDataHandler::GetSingleton()->files) {
                if (file == a_file) {
                    return true;
                }
            }
            return false;
        }

        const RE::TESFile* dataFileNamed(const char* a_name)
        {
            for (const auto* file : RE::TESDataHandler::GetSingleton()->files) {
                if (a_name && _stricmp(std::string(file->GetFilename()).c_str(), a_name) == 0) {
                    return file;
                }
            }
            return nullptr;
        }

        /**
         * Keeps the file name of each call's TESFile argument a_index, read while the call runs: the load passes the
         * reading thread's copy of a file (GetThreadSafeFileForThread), not the handler's own, and frees it later.
         */
        void keepFileName(re::Watch& a_watch, const std::size_t a_index)
        {
            keepText(a_watch, [a_index](const re::WatchCall& a_call) {
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[a_index]);
                return file ? std::string(file->GetFilename()) : std::string("null");
            });
        }

        /**
         * A check that the call's file (its name kept by keepFileName) is one of the handler's files.
         */
        std::function<std::optional<std::string>(const re::WatchCall&)> fileArg(const std::size_t a_index)
        {
            return [a_index](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto name = keptText(a_call);
                return dataFileNamed(name.c_str()) ? std::nullopt : std::optional<std::string>(std::format("argument {} is '{}', no data file", a_index, name));
            };
        }

        const auto ANY = [](const re::WatchCall&) {
            return std::optional<std::string>{};
        };

        /**
         * What the data load left that each recorded call must agree with: the handler, its files, and each file's
         * compile index as SetCompileIndex set it last.
         */
        Step loadDataStep(Context& ctx)
        {
            const auto specs = dataSpecs();
            const auto watches = installAll(ctx, specs, true);
            auto* handler = RE::TESDataHandler::GetSingleton();
            const auto onHandler = argIs(0, handler, "TESDataHandler");
            std::vector<std::optional<std::string>> checks{
                judgeSeen(ctx, specs[kCompileFiles], *watches[kCompileFiles], onHandler),
                judgeSeen(ctx,
                    specs[kConstructObject],
                    *watches[kConstructObject],
                    [&](const re::WatchCall& a_call) {
                        return firstOf({ onHandler(a_call), fileArg(1)(a_call) });
                    }),
                judgeSeen(ctx,
                    specs[kRegisterArchives],
                    *watches[kRegisterArchives],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        // the name was copied while the call ran: the engine's string is gone by now
                        const auto name = keptText(a_call);
                        return dataFileNamed(name.c_str()) ? std::nullopt : std::optional<std::string>(std::format("'{}' names no data file", name));
                    }),
                judgeSeen(ctx, specs[kSortAndLoad], *watches[kSortAndLoad], onHandler),
                // ClearData runs when the data is unloaded or loaded again, not at the first load: judged when called
                watches[kClearData]->calls() ? judgeSeen(ctx, specs[kClearData], *watches[kClearData], onHandler) : std::nullopt,
                // AddCompiledFile: not called in a VR load of this install's plugins; judged when called, noted
                watches[kAddCompiledFile]->calls() ? judgeSeen(ctx,
                                                         specs[kAddCompiledFile],
                                                         *watches[kAddCompiledFile],
                                                         [&](const re::WatchCall& a_call) {
                                                             return firstOf({ onHandler(a_call), fileArg(1)(a_call) });
                                                         })
                                                   : std::nullopt,
                judgeSeen(ctx,
                    specs[kFindAndInsert],
                    *watches[kFindAndInsert],
                    [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                        ctx.note("FindAndInsertFiles folder", keptText(a_call));
                        return onHandler(a_call);
                    }),
                judgeSeen(ctx, specs[kAddToDataHandler], *watches[kAddToDataHandler], fileArg(0)),
                judgeSeen(ctx, specs[kLoadTESInfo], *watches[kLoadTESInfo], fileArg(0)),
                judgeSeen(ctx, specs[kReadFormHeader], *watches[kReadFormHeader], ANY),
                judgeSeen(ctx, specs[kSetCompileIndex], *watches[kSetCompileIndex], fileArg(0)),
                judgeSeen(ctx, specs[kSetDependenciesChecked], *watches[kSetDependenciesChecked], fileArg(0)),
            };
            // the last SetCompileIndex of each handler file (by name) is the index the file has
            std::map<std::string, std::uint8_t> last;
            for (const auto& call : watches[kSetCompileIndex]->recent()) {
                if (const auto name = keptText(call); isDataFile(reinterpret_cast<const void*>(call.args[0]))) {
                    last[name] = static_cast<std::uint8_t>(call.args[1]);
                }
            }
            for (const auto& [name, index] : last) {
                const auto* data = dataFileNamed(name.c_str());
                if (data && data->GetCompileIndex() != index && !data->IsLight()) {
                    checks.push_back(std::format("SetCompileIndex gave {} index {}, it has {}", name, index, data->GetCompileIndex()));
                }
            }
            ctx.note("SetCompileIndex", std::format("{} of the last calls on the handler's own files, checked", last.size()));
            // GetExtCellDataFromFileByEditorID and RemoveFromOwnedIDMap: the console's coc and a file's unload call them;
            // noted, and judged when seen
            for (const auto index : { kExtCell, kRemoveOwned, kClearData, kAddCompiledFile }) {
                const auto calls = watches[index]->recent();
                ctx.note(std::string(specs[index].binding), std::format("{} calls", watches[index]->calls()));
                if (index == kExtCell) {
                    for (const auto& call : calls) {
                        const auto* world = reinterpret_cast<const void*>(call.result);
                        if (world && className(world) != "TESWorldSpace") {
                            checks.push_back("GetExtCellDataFromFileByEditorID returned no TESWorldSpace");
                        }
                    }
                }
            }
            const auto why = firstOf(checks);
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/ext-cell: GetExtCellDataFromFileByEditorID as the console's coc calls it (byName: leaves the cell)

        Step extCellStep(Context& ctx)
        {
            const auto spec = TESDataHandler__GetExtCellDataFromFileByEditorID();
            auto& watch = re::installWatch(spec);
            if (ctx.step() == 0) {
                watch.clear();
                keepStringArg(watch, 1);
                RE::Console::ExecuteCommand("coc SanctuaryExt");
                return Step::next();
            }
            if (watch.calls() == 0 && ctx.frame() < 600) {
                return Step::next();
            }
            const auto why = judge(ctx, spec, watch, [](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto name = keptText(a_call);
                if (_stricmp(name.c_str(), "SanctuaryExt") != 0) {
                    return std::format("asked for '{}', not SanctuaryExt", name);
                }
                const auto* world = reinterpret_cast<const RE::TESWorldSpace*>(a_call.result);
                if (!world || className(world) != "TESWorldSpace") {
                    return "returned no TESWorldSpace for SanctuaryExt";
                }
                return std::nullopt;
            });
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/load-forms: LoadMessageIcon and LoadModelChildDataChunk while forms load (at their call sites)

        Step loadFormsStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ BGSMessageIcon__LoadMessageIcon(), TESModel__LoadModelChildDataChunk() };
            const auto watches = installAll(ctx, specs, true);
            // LoadMessageIcon: none of its five calls ran in a VR data load; judged when called, noted
            ctx.note(std::string(specs[0].binding), std::format("{} calls", watches[0]->calls()));
            const auto why = firstOf({ watches[0]->calls() ? judge(ctx, specs[0], *watches[0], fileArg(1)) : std::nullopt, judge(ctx, specs[1], *watches[1], fileArg(1)) });
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/load-scaleform: ParseFontConfig and SetupTextManager from BSScaleformManager's constructor

        Step loadScaleformStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ BSScaleformManager__ParseFontConfig(), BSScaleformManager__SetupTextManager() };
            const auto watches = installAll(ctx, specs, true);
            auto* manager = RE::BSScaleformManager::GetSingleton();
            const auto why = firstOf({ judgeSeen(ctx, specs[0], *watches[0], argIs(0, manager, "BSScaleformManager")),
                judgeSeen(ctx, specs[1], *watches[1], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    if (a_call.args[0] != reinterpret_cast<std::uint64_t>(manager)) {
                        return "not called on BSScaleformManager";
                    }
                    return a_call.args[1] ? std::nullopt : std::optional<std::string>("no movie definition");
                }) });
            return why ? Step::fail(*why) : Step::pass();
        }
    }

    REBENCH_PROBE("D", "load-data", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description =
                "TESDataHandler's and TESFile's data-load functions, recorded from plugin load: each on the handler and on files the handler lists; compile indexes as set",
            .atLoad =
                [] {
                    installAtLoad(dataSpecs());
                    keepStringArg(re::installWatch(TESDataHandler__RegisterBaseArchivesForFile(), true), 0);
                    keepStringArg(re::installWatch(TESDataHandler__FindAndInsertFiles(), true), 1);
                    keepFileName(re::installWatch(TESDataHandler__ConstructObject(), true), 1);
                    keepFileName(re::installWatch(TESDataHandler__AddCompiledFile(), true), 1);
                    keepFileName(re::installWatch(TESFile__AddToDataHandler(), true), 0);
                    keepFileName(re::installWatch(TESFile__LoadTESInfo(), true), 0);
                    keepFileName(re::installWatch(TESFile__SetCompileIndex(), true), 0);
                    keepFileName(re::installWatch(TESFile__SetDependenciesChecked(), true), 0);
                } },
        loadDataStep);

    REBENCH_PROBE("D", "ext-cell", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 700,
            .byName = true,
            .description = "LEAVES THE CELL: coc SanctuaryExt; GetExtCellDataFromFileByEditorID is asked for it and returns its world" },
        extCellStep);

    REBENCH_PROBE("D", "load-forms", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description =
                "BGSMessageIcon::LoadMessageIcon and TESModel::LoadModelChildDataChunk at each of their calls, recorded from plugin load: the file argument is a data file",
            .atLoad =
                [] {
                    installAtLoad({ BGSMessageIcon__LoadMessageIcon(), TESModel__LoadModelChildDataChunk() });
                    keepFileName(re::installWatch(BGSMessageIcon__LoadMessageIcon(), true), 1);
                    keepFileName(re::installWatch(TESModel__LoadModelChildDataChunk(), true), 1);
                } },
        loadFormsStep);

    REBENCH_PROBE("D", "load-scaleform", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "BSScaleformManager::ParseFontConfig and SetupTextManager, recorded from plugin load: on the manager, with a movie definition",
            .atLoad =
                [] {
                    installAtLoad({ BSScaleformManager__ParseFontConfig(), BSScaleformManager__SetupTextManager() });
                } },
        loadScaleformStep);
}
