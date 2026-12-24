#include "core/probe/ProbeTool.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <ranges>

#include "BenchBuild.h"
#include "Config.h"
#include "core/devbench/DevBench.h"
#include "core/game/PlayerNodes.h"
#include "core/probe/Registry.h"
#include "core/re/Watch.h"

namespace
{
    using namespace re_bench::probe;

    /**
     * The runtime the results are filed under: "vr-1.2.72", or "flat-" and the flat game's version.
     */
    std::string runtimeLabel()
    {
        const auto version = REL::Module::get().version();
#ifdef ENABLE_FALLOUT_VR
        return std::format("vr-{}.{}.{}", version[0], version[1], version[2]);
#else
        return std::format("flat-{}.{}.{}", version[0], version[1], version[2]);
#endif
    }

    /**
     * Whether a probe's need holds in the game now: nullopt when it does, else why not. Known needs:
     * - "world": a world is loaded (a save or coc), no load in progress, the player in a cell.
     * - "exterior": the player is in an exterior cell.
     * - "menu:A|B": one of the named menus is open, for a menu the probe can't open itself.
     * - "plugin:<file>": the load order has that plugin.
     */
    std::optional<std::string> unmetNeed(const std::string_view need)
    {
        if (need == "world") {
            if (const auto ui = RE::UI::GetSingleton(); ui && ui->GetMenuOpen("LoadingMenu")) {
                return "a load is in progress";
            }
            if (!f4cf::game::isPlayerLoaded()) {
                return "no world loaded: coc qasmoke, or load a save";
            }
            const auto player = f4cf::game::getPlayer();
            if (!player || !player->GetParentCell()) {
                return "the player is in no cell";
            }
            return std::nullopt;
        }
        if (need == "exterior") {
            const auto player = f4cf::game::getPlayer();
            const auto cell = player ? player->GetParentCell() : nullptr;
            if (!cell || cell->IsInterior()) {
                return "the player is in no exterior cell: coc SanctuaryExt";
            }
            return std::nullopt;
        }
        if (constexpr std::string_view MENU = "menu:"; need.starts_with(MENU)) {
            const auto* ui = RE::UI::GetSingleton();
            for (const auto name : std::views::split(need.substr(MENU.size()), '|')) {
                if (ui && ui->GetMenuOpen(RE::BSFixedString(std::string(name.begin(), name.end()).c_str()))) {
                    return std::nullopt;
                }
            }
            return std::format("open one of these first: {}", need.substr(MENU.size()));
        }
        if (constexpr std::string_view PLUGIN = "plugin:"; need.starts_with(PLUGIN)) {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (handler && handler->LookupModByName(need.substr(PLUGIN.size()))) {
                return std::nullopt;
            }
            return std::format("load {} first", need.substr(PLUGIN.size()));
        }
        return std::format("unknown need '{}'", need);
    }

    nlohmann::json notesJson(const std::vector<std::pair<std::string, std::string>>& notes)
    {
        auto json = nlohmann::json::object();
        for (const auto& [key, value] : notes) {
            json[key] = value;
        }
        return json;
    }

    nlohmann::json resultJson(const ProbeResult& result)
    {
        return {
            { "slice", result.slice },
            { "name", result.name },
            { "safety", toString(result.safety) },
            { "status", toString(result.status) },
            { "message", result.message },
            { "steps", result.steps },
            { "frames", result.frames },
            { "notes", notesJson(result.notes) },
        };
    }

    nlohmann::json runJson(const Run& run)
    {
        auto probes = nlohmann::json::array();
        for (const auto& result : run.probes) {
            probes.push_back(resultJson(result));
        }
        return { { "runId", run.id }, { "done", run.done }, { "setUpAgain", run.setUpAgain }, { "probes", std::move(probes) } };
    }

    std::string utcNow()
    {
        return std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
    }
}

namespace re_bench::probe
{
    ProbeTool::ProbeTool()
        : _runner({
              .unmetNeed = unmetNeed,
              // logged at info, which the framework's logger flushes at once, so the line is on disk before the step
              .trail =
                  [](const std::string& line) {
                      logger::info("{}", line);
                  },
              .finished =
                  [this](const Run& run) {
                      onRunFinished(run);
                  },
          })
    {}

    /**
     * The probe actions of the bench's devbench tool. run returns at once; the probes then step one a frame, and results
     * reads them. Each action runs on the game thread.
     */
    void ProbeTool::addActions()
    {
        devbench::addAction({
            .name = "list",
            .description = "the registered probes: slice, name, safety (safe, mutating, crashy), kind, needs, frame budget; and any probe refused at registration",
            .arguments = { { "slice", devbench::argument("string", "list/run: only the probes of this slice") } },
            .handler = [](const nlohmann::json& args) -> nlohmann::json {
                const auto slice = devbench::argString(args, "slice");
                auto probes = nlohmann::json::array();
                for (const auto& probe : Registry::get().all()) {
                    if (!slice.empty() && probe.slice != slice) {
                        continue;
                    }
                    probes.push_back({
                        { "slice", probe.slice },
                        { "name", probe.name },
                        { "safety", toString(probe.safety) },
                        { "kind", toString(probe.options.kind) },
                        { "needs", probe.options.needs },
                        { "byName", probe.options.byName },
                        { "frameBudget", probe.options.frameBudget },
                        { "description", probe.options.description },
                    });
                }
                return { { "probes", std::move(probes) }, { "errors", Registry::get().errors() } };
            },
        });

        devbench::addAction({
            .name = "run",
            .description = "start a run of the probes matching slice and name (empty: all), up to the safety given; returns its runId at once, "
                           "then the probes step one a frame: read them with results. A probe whose needs don't hold is skipped. "
                           "One run at a time; a run that timed out may still have started, so read results before starting a mutating one again",
            .arguments = {
                { "name", devbench::argument("string", "run: the probe's name in its slice") },
                { "safety", devbench::argument("string", "run: the most dangerous class to include: safe (default), mutating, or crashy, "
                                                         "which runs one probe alone, named by slice and name, after its slice's static gate passed") },
            },
            .handler = [this](const nlohmann::json& args) -> nlohmann::json {
                auto safety = Safety::Safe;
                if (const auto text = devbench::argString(args, "safety"); !text.empty() && !parseSafety(text, safety)) {
                    throw std::invalid_argument(std::format("safety '{}' is not safe, mutating or crashy", text));
                }
                const auto selected = select(Registry::get().all(), devbench::argString(args, "slice"), devbench::argString(args, "name"), safety);
                if (!selected) {
                    throw std::invalid_argument(selected.error());
                }
                const auto runId = _runner.start(*selected);
                if (!runId) {
                    throw std::runtime_error(runId.error());
                }
                auto ids = nlohmann::json::array();
                for (const auto* probe : *selected) {
                    ids.push_back(probe->id());
                }
                return { { "runId", *runId }, { "probes", std::move(ids) } };
            },
        });

        devbench::addAction({
            .name = "results",
            .description = "a run's results: each probe's status (pending, running, passed, failed, skipped, timeout), message, steps, frames and notes; "
                           "done; setUpAgain (a mutating probe ran: set the scene up again); and once done, the results/ file it was merged into",
            .arguments = { { "runId", devbench::argument("integer", "results: the run's id; default the latest") } },
            .handler = [this](const nlohmann::json& args) -> nlohmann::json {
                const auto id = args.contains("runId") && args["runId"].is_number_integer() ? args["runId"].get<std::uint32_t>() : 0u;
                const auto* run = id ? _runner.find(id) : _runner.latest();
                if (!run) {
                    throw std::invalid_argument(id ? std::format("no run {} (the last {} are kept)", id, Runner::KEPT_RUNS) : "no run yet");
                }
                auto json = runJson(*run);
                json["runtime"] = runtimeLabel();
                json["commonlib"] = build::COMMONLIB_COMMIT;
                if (run->done && run == _runner.latest()) {
                    json["resultsFile"] = _resultsFile.empty() ? nlohmann::json() : nlohmann::json(_resultsFile);
                    if (!_resultsError.empty()) {
                        json["resultsError"] = _resultsError;
                    }
                }
                return json;
            },
        });
    }

    /**
     * Plugin load: each Load probe the config's aLoadTimeProbes takes writes its recording hooks now, before the game's
     * data and renderer exist (an empty list: every one that isn't opt-in).
     */
    void ProbeTool::installAtLoad()
    {
        const auto& listed = g_config.loadTimeProbes();
        if (!listed.empty()) {
            logger::info("Load-time probes this session: {}", listed | std::views::join_with(std::string_view(", ")) | std::ranges::to<std::string>());
        }
        for (const auto& error : runAtLoad(Registry::get().all(), listed)) {
            logger::error("Load probe {}", error);
        }
    }

    void ProbeTool::onFrameUpdate()
    {
        re::countFrame();
        _runner.update();
    }

    /**
     * Merges the run into results/<runtime>.json, the latest outcome of each probe on this runtime, with the run, the
     * time, the bench version and the FO4-CommonLib commit. A probe a need skipped is left out: it didn't run, and the
     * outcome it would replace is still the latest one. A probe that ran and skipped itself is recorded as skipped.
     */
    void ProbeTool::onRunFinished(const Run& run)
    {
        _resultsFile.clear();
        _resultsError.clear();
        // a need's skip takes no step
        const auto notRun = [](const ProbeResult& result) {
            return result.status == Status::Skipped && result.steps == 0;
        };
        if (std::ranges::all_of(run.probes, notRun)) {
            _resultsError = "every probe was skipped: nothing to record";
            return;
        }
        try {
            const std::filesystem::path dir = build::RESULTS_DIR;
            if (!std::filesystem::is_directory(dir)) {
                _resultsError = std::format("no results folder at '{}': the DLL writes to the repo it was built from", dir.string());
                logger::warn("probe run {}: {}", run.id, _resultsError);
                return;
            }
            const auto label = runtimeLabel();
            const auto file = (dir / (label + ".json")).make_preferred();

            auto json = nlohmann::json::object();
            if (std::ifstream in(file); in) {
                json = nlohmann::json::parse(in, nullptr, false);
                if (json.is_discarded() || !json.is_object()) {
                    json = nlohmann::json::object();
                }
            }
            json["runtime"] = label;
            json["gameVersion"] = REL::Module::get().version().string();
            auto& probes = json["probes"];
            if (!probes.is_object()) {
                probes = nlohmann::json::object();
            }
            const auto at = utcNow();
            for (const auto& result : run.probes) {
                if (notRun(result)) {
                    continue;
                }
                auto entry = resultJson(result);
                entry.erase("slice");
                entry.erase("name");
                entry["runId"] = run.id;
                entry["at"] = at;
                entry["benchVersion"] = std::string(Version::NAME);
                entry["commonlib"] = build::COMMONLIB_COMMIT;
                probes[result.slice + "/" + result.name] = std::move(entry);
            }

            const auto tmp = std::filesystem::path(file).concat(".tmp");
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                out << json.dump(2) << "\n";
                if (!out) {
                    throw std::runtime_error(std::format("can't write '{}'", tmp.string()));
                }
            }
            std::filesystem::rename(tmp, file);
            _resultsFile = file.string();
            logger::info("probe run {} done: merged into '{}'", run.id, _resultsFile);
        } catch (const std::exception& e) {
            _resultsError = e.what();
            logger::warn("probe run {}: results not written: {}", run.id, _resultsError);
        }
    }
}
