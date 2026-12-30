#include "core/probe/ProbeTool.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <ranges>

#ifdef ENABLE_FALLOUT_VR
#include "../../../external/FO4-CommonFramework/external/openvr/openvr.h"
#endif
#include "BenchBuild.h"
#include "Config.h"
#include "core/devbench/DevBench.h"
#include "core/game/PlayerNodes.h"
#include "core/probe/AtomicFile.h"
#include "core/probe/Plan.h"
#include "core/probe/Registry.h"
#include "core/probe/UserText.h"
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
     * An actor's reference, base and race.
     */
    std::string describe(const RE::Actor& actor)
    {
        const auto* base = actor.GetObjectReference();
        return std::format("{:08X} of {:08X} ({})", actor.GetFormID(), base ? base->GetFormID() : 0, actor.race ? actor.race->formEditorID.c_str() : "no race");
    }

    /**
     * The loaded actors that fight the player.
     */
    std::string attackers(RE::PlayerCharacter& player)
    {
        std::string text;
        for (const auto& handle : RE::ProcessLists::GetSingleton()->highActorHandles) {
            const auto actor = handle.get();
            if (!actor || actor.get() == &player || actor->IsDead(true) || !actor->IsInCombatWithActor(&player)) {
                continue;
            }
            text += (text.empty() ? "" : ", ") + describe(*actor);
        }
        return text.empty() ? "nobody fights him" : "fought by " + text;
    }

    /**
     * What the last hit on the player was: its damage, who dealt it, with which weapon and by which reference, such as a grenade.
     */
    std::string lastHit(const RE::PlayerCharacter& player)
    {
        const auto* process = player.currentProcess;
        const auto* hit = process && process->middleHigh ? process->middleHigh->lastHitData : nullptr;
        if (!hit) {
            return "no hit is kept";
        }
        const auto aggressor = hit->aggressor.get();
        const auto source = hit->sourceRef.get();
        const auto* sourceBase = source ? source->GetObjectReference() : nullptr;
        return std::format("the last hit took {:.0f}, by {:08X} with {:08X}, source {:08X} of {:08X}",
            hit->healthDamage,
            aggressor ? aggressor->GetFormID() : 0,
            hit->weapon.object ? hit->weapon.object->GetFormID() : 0,
            source ? source->GetFormID() : 0,
            sourceBase ? sourceBase->GetFormID() : 0);
    }
}

namespace re_bench::probe
{
    /**
     * Whether a probe's need holds in the game now: nullopt when it does, else why not. Known needs:
     * - "world": a world is loaded (a save or coc), no load in progress, the player in a cell.
     * - "exterior": the player is in an exterior cell.
     * - "menu:A|B": one of the named menus is open, for a menu the probe can't open itself.
     * - "plugin:<file>": the load order has that plugin.
     * - "wands": on VR, OpenVR has both controllers connected (posed through devbench counts); always holds on flat.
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
        if (need == "wands") {
#ifdef ENABLE_FALLOUT_VR
            auto* system = vr::VRSystem();
            for (const auto role : { vr::TrackedControllerRole_LeftHand, vr::TrackedControllerRole_RightHand }) {
                const auto index = system ? system->GetTrackedDeviceIndexForControllerRole(role) : vr::k_unTrackedDeviceIndexInvalid;
                if (index == vr::k_unTrackedDeviceIndexInvalid || !system->IsTrackedDeviceConnected(index)) {
                    return "a wand is off: pose both through devbench's input, or switch them on";
                }
            }
#endif
            return std::nullopt;
        }
        return std::format("unknown need '{}'", need);
    }
}

namespace
{
    nlohmann::json notesJson(const std::vector<std::pair<std::string, std::string>>& notes)
    {
        auto json = nlohmann::json::object();
        for (const auto& [key, value] : notes) {
            json[key] = value;
        }
        return json;
    }

    /**
     * A probe's outcome as JSON. Text a probe read from the game may not be UTF-8, which the JSON writer refuses: the
     * round trip replaces such bytes, or one note would stop every later write of the results file.
     */
    nlohmann::json resultJson(const ProbeResult& result)
    {
        const nlohmann::json json = {
            { "slice", result.slice },
            { "name", result.name },
            { "section", result.section },
            { "safety", toString(result.safety) },
            { "status", toString(result.status) },
            { "message", result.message },
            { "steps", result.steps },
            { "frames", result.frames },
            { "notes", notesJson(result.notes) },
        };
        return nlohmann::json::parse(json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    }

    /**
     * A run in short, for a reader that pays for every line: how many probes ended how, what ran and didn't pass (a
     * failure with its notes), why the others didn't run, and the probe running now. At most ten probes are named for a reason not to run.
     */
    nlohmann::json summaryJson(const Run& run)
    {
        constexpr std::size_t NAMED = 10;
        const auto summary = summarize(run);
        auto counts = nlohmann::json::object();
        for (const auto& [status, count] : summary.counts) {
            counts[std::string(toString(status))] = count;
        }
        auto notPassed = nlohmann::json::array();
        for (const auto& result : summary.notPassed) {
            auto json = resultJson(result);
            if (result.status == Status::Skipped) {
                json.erase("notes");
            }
            notPassed.push_back(std::move(json));
        }
        auto notRun = nlohmann::json::array();
        for (const auto& [reason, probes] : summary.notRun) {
            notRun.push_back({ { "reason", reason }, { "count", probes.size() }, { "probes", probes | std::views::take(NAMED) | std::ranges::to<std::vector>() } });
        }
        return {
            { "runId", run.id },
            { "done", run.done },
            { "counts", std::move(counts) },
            { "now", summary.current ? resultJson(*summary.current) : nlohmann::json() },
            { "notPassed", std::move(notPassed) },
            { "notRun", std::move(notRun) },
        };
    }

    /**
     * The text of a plan of the repo's plans/ folder, which stands beside the results/ the DLL writes to. It is read at each
     * run, so a changed plan needs no build and no new session.
     */
    std::string planText(const std::string& name)
    {
        const bool isName = !name.empty() && std::ranges::all_of(name, [](const unsigned char c) {
            return std::isalnum(c) || c == '-';
        });
        const auto file = std::filesystem::path(re_bench::build::RESULTS_DIR).parent_path() / "plans" / (name + ".txt");
        std::ifstream in(file);
        if (!isName || !in) {
            throw std::invalid_argument(std::format("no plan '{}': it is a file of the repo's plans/ folder, named without .txt", name));
        }
        return { std::istreambuf_iterator(in), {} };
    }

    nlohmann::json runJson(const Run& run)
    {
        auto probes = nlohmann::json::array();
        for (const auto& result : run.probes) {
            probes.push_back(resultJson(result));
        }
        return { { "runId", run.id }, { "done", run.done }, { "setUpAgain", run.setUpAgain }, { "probes", std::move(probes) } };
    }

    /**
     * A Windows environment variable, empty when it isn't set.
     */
    std::string environmentVariable(const char* name)
    {
        std::array<char, 0x200> value{};
        const auto length = GetEnvironmentVariableA(name, value.data(), static_cast<DWORD>(value.size()));
        return length < value.size() ? std::string(value.data(), length) : std::string();
    }

    /**
     * The outcome as results/ keeps it: the repo is public, so no text of a probe names the Windows user or their folders.
     */
    ProbeResult forResults(ProbeResult result)
    {
        static const auto profile = environmentVariable("USERPROFILE");
        static const auto user = environmentVariable("USERNAME");
        result.message = withoutUser(result.message, profile, user);
        for (auto& [key, value] : result.notes) {
            key = withoutUser(key, profile, user);
            value = withoutUser(value, profile, user);
        }
        return result;
    }

    std::string utcNow()
    {
        return std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
    }

    /**
     * A probe a need skipped: it took no step, so it didn't run and isn't recorded.
     */
    bool notRun(const ProbeResult& result)
    {
        return result.status == Status::Skipped && result.steps == 0;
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
              .probeFinished =
                  [this](const Run& run, const ProbeResult& result) {
                      onProbeFinished(run, result);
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
                        { "setUp", probe.options.setUp },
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
                           "One run at a time; a run that timed out may still have started, so read results before starting a mutating one again. "
                           "With plan or probes instead of slice and name it runs an ordered list, whose set-up steps (slice setup) bring the player to "
                           "a place, give him a gun or open a menu; both need safety=mutating",
            .arguments = {
                { "plan", devbench::argument("string", "run: a plan of the repo's plans/ folder, such as full") },
                { "probes", devbench::argument("string", "run: a plan given here: slice/name, slice/start*, @need, between commas, in the order to run") },
                { "from", devbench::argument("string", "run: the plan's section to start at") },
                { "after", devbench::argument("string", "run: the slice/name of a plan's probe to go on after, as after a crash in it; its section is set up again") },
                { "name", devbench::argument("string", "run: the probe's name in its slice") },
                { "safety", devbench::argument("string", "run: the most dangerous class to include: safe (default), mutating, or crashy, "
                                                         "which runs one probe alone, named by slice and name, after its slice's static gate passed") },
            },
            .handler = [this](const nlohmann::json& args) -> nlohmann::json {
                if (!devbench::argString(args, "plan").empty() || !devbench::argString(args, "probes").empty()) {
                    return startPlan(args);
                }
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
                           "done; setUpAgain (a mutating probe ran: set the scene up again); and for the latest run, the results/ file each probe is "
                           "merged into as it ends, and how many are in it (recorded)",
            .arguments = {
                { "runId", devbench::argument("integer", "results: the run's id; default the latest") },
                { "brief", devbench::argument("boolean", "results: only the counts, what didn't pass or run, and the probe running now: for a long run") },
            },
            .handler = [this](const nlohmann::json& args) -> nlohmann::json {
                const auto id = args.contains("runId") && args["runId"].is_number_integer() ? args["runId"].get<std::uint32_t>() : 0u;
                const auto* run = id ? _runner.find(id) : _runner.latest();
                if (!run) {
                    throw std::invalid_argument(id ? std::format("no run {} (the last {} are kept)", id, Runner::KEPT_RUNS) : "no run yet");
                }
                auto json = devbench::argBool(args, "brief") ? summaryJson(*run) : runJson(*run);
                json["runtime"] = runtimeLabel();
                json["commonlib"] = build::COMMONLIB_COMMIT;
                if (run == _runner.latest()) {
                    json["resultsFile"] = _resultsFile.empty() ? nlohmann::json() : nlohmann::json(_resultsFile);
                    json["recorded"] = run->id == _recordedRun ? _recorded : 0u;
                    if (!_resultsError.empty()) {
                        json["resultsError"] = _resultsError;
                    }
                }
                return json;
            },
        });
    }

    /**
     * The run action with a plan, from its file or given in the call: starts it and answers with the runId, how many steps
     * each section has, and the plan's entries that this build has no probe for.
     */
    nlohmann::json ProbeTool::startPlan(const nlohmann::json& args)
    {
        const auto name = devbench::argString(args, "plan");
        if (devbench::argString(args, "safety") != toString(Safety::Mutating)) {
            throw std::invalid_argument("a plan needs safety=mutating: its set-up steps change the game");
        }
        auto plan = readPlan(name.empty() ? devbench::argString(args, "probes") : planText(name), Registry::get().all());
        if (plan) {
            plan = resumePlan(std::move(*plan), devbench::argString(args, "from"), devbench::argString(args, "after"));
        }
        if (!plan) {
            throw std::invalid_argument(plan.error());
        }
        auto sections = nlohmann::json::array();
        for (const auto& section : plan->steps | std::views::chunk_by([](const PlanStep& one, const PlanStep& next) {
                 return one.section == next.section;
             })) {
            sections.push_back({ { "section", section.front().section }, { "steps", std::ranges::distance(section) } });
        }
        const auto runId = _runner.startPlan(std::move(plan->steps));
        if (!runId) {
            throw std::runtime_error(runId.error());
        }
        return { { "runId", *runId }, { "sections", std::move(sections) }, { "missing", plan->missing } };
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
        logDeath();
        _runner.update();
    }

    /**
     * Logs the player's death and who killed him, once: the game goes back to the main menu some seconds later, and the probes from
     * there on skip for want of a world.
     */
    void ProbeTool::logDeath()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        const bool isDead = player && player->GetParentCell() && player->IsDead(true);
        if (isDead && !_isDead) {
            const auto killer = player->myKiller ? player->myKiller.get() : RE::NiPointer<RE::Actor>();
            logger::warn("the player died, killed by {}; {}; {}",
                !killer                  ? "nobody"
                : killer.get() == player ? "himself"
                                         : std::format("{:08X}", killer->GetFormID()),
                lastHit(*player),
                attackers(*player));
        }
        _isDead = isDead;
    }

    /**
     * Logs what the player carries when it changed since the last probe ended: a probe that leaves items behind can weigh the player
     * down, and an over-encumbered player neither runs nor fast travels in a later probe. Heals a hurt player and logs who fights
     * him: someone a probe left behind can kill him over the next ones, which ends the session.
     */
    void ProbeTool::logPlayer(const ProbeResult& result)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->inventoryList) {
            return;
        }
        const float weight = player->GetWeightInContainer();
        if (std::abs(weight - _carriedWeight) > 0.05F) {
            logger::info("the player carries {:.1f} after {}/{}, {:.1f} before; over-encumbered {}", weight, result.slice, result.name, _carriedWeight, player->IsOverEncumbered());
            _carriedWeight = weight;
        }
        const auto& kind = *RE::ActorValue::GetSingleton()->health;
        const float health = player->GetActorValue(kind);
        const float whole = player->GetPermanentActorValue(kind);
        if (!player->IsDead(true) && health < whole - 5.0F) {
            logger::info("the player has {:.0f} of {:.0f} health after {}/{} and is healed; {}", health, whole, result.slice, result.name, attackers(*player));
            static_cast<RE::ActorValueOwner*>(player)->RestoreActorValue(kind, whole - health);
        }
    }

    /**
     * Logs the living actors made at run time that weren't there when the last probe ended: whom a probe leaves behind fights in later
     * ones.
     */
    void ProbeTool::logLeftActors(const ProbeResult& result)
    {
        constexpr std::uint32_t MADE_IDS = 0xFF000000;
        std::set<std::uint32_t> made;
        std::string text;
        for (const auto& handle : RE::ProcessLists::GetSingleton()->highActorHandles) {
            const auto actor = handle.get();
            if (!actor || actor->GetFormID() < MADE_IDS || actor->IsDead(true) || actor->IsDeleted()) {
                continue;
            }
            made.insert(actor->GetFormID());
            if (!_madeActors.contains(actor->GetFormID())) {
                text += (text.empty() ? "" : ", ") + describe(*actor);
            }
        }
        _madeActors = std::move(made);
        if (!text.empty()) {
            logger::info("new since the last probe, and there after {}/{}: {}", result.slice, result.name, text);
        }
    }

    /**
     * Merges one probe's outcome into results/<runtime>.json, the latest outcome of each probe on this runtime, with the
     * run, the time, the bench version and the FO4-CommonLib commit, as soon as the probe ends: a crash later in the run
     * keeps it. The file is read once a run and rewritten whole through a temp file each time. A probe a need skipped
     * is left out: the outcome it would replace is still the latest one. A probe that skipped itself is recorded. So is
     * the one outcome of a probe the run took twice (outcomeInRun), unless the second time had nothing to judge. A set-up
     * step proves nothing and is left out.
     */
    void ProbeTool::onProbeFinished(const Run& run, const ProbeResult& result)
    {
        if (result.setUp || notRun(result)) {
            return;
        }
        logPlayer(result);
        logLeftActors(result);
        const auto outcome = outcomeInRun(run, result);
        if (outcome.status != result.status) {
            return;
        }
        if (run.id != _recordedRun) {
            _recordedRun = run.id;
            _merged = nlohmann::json();
            _recorded = 0;
            _resultsFile.clear();
            _resultsError.clear();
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

            if (!_merged.is_object()) {
                if (std::ifstream in(file); in) {
                    _merged = nlohmann::json::parse(in, nullptr, false);
                }
                if (_merged.is_discarded() || !_merged.is_object()) {
                    _merged = nlohmann::json::object();
                }
                _merged["runtime"] = label;
                _merged["gameVersion"] = REL::Module::get().version().string();
                if (!_merged["probes"].is_object()) {
                    _merged["probes"] = nlohmann::json::object();
                }
            }
            auto entry = resultJson(forResults(outcome));
            entry.erase("slice");
            entry.erase("name");
            entry.erase("section");
            entry["runId"] = run.id;
            entry["at"] = utcNow();
            entry["benchVersion"] = std::string(Version::NAME);
            entry["commonlib"] = build::COMMONLIB_COMMIT;
            _merged["probes"][result.slice + "/" + result.name] = std::move(entry);

            if (const auto written = writeFileAtomically(file, _merged.dump(2) + "\n"); !written) {
                throw std::runtime_error(written.error());
            }
            ++_recorded;
            _resultsFile = file.string();
            _resultsError.clear();
        } catch (const std::exception& e) {
            _resultsError = e.what();
            logger::warn("probe run {}: {}/{} not written to the results: {}", run.id, result.slice, result.name, _resultsError);
        }
    }

    /**
     * The end of a run: its probes are in the results file already (onProbeFinished); this logs where, or why not.
     */
    void ProbeTool::onRunFinished(const Run& run)
    {
        if (run.id != _recordedRun) {
            _recordedRun = run.id;
            _recorded = 0;
            _merged = nlohmann::json();
            _resultsFile.clear();
            _resultsError = "nothing to record: each probe was skipped, or is a set-up step";
            logger::info("probe run {} done: {}", run.id, _resultsError);
            return;
        }
        _merged = nlohmann::json();
        logger::info("probe run {}: {}", run.id, re::watchRoom());
        if (_resultsError.empty()) {
            logger::info("probe run {} done: {} probes merged into '{}'", run.id, _recorded, _resultsFile);
        } else {
            logger::warn("probe run {} done: {} probes merged into '{}'; the last write failed: {}", run.id, _recorded, _resultsFile, _resultsError);
        }
    }
}
