#include "core/physics/PhysicsTool.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>
#include <stdexcept>

#include "Config.h"
#include "core/devbench/DevBench.h"
#include "core/game/PlayerNodes.h"
#include "core/physics/PhysicsTuning.h"

namespace
{
    using namespace re_bench::physics;

    // the owner of the config values the action overrides for the session
    constexpr auto OWNER = "physics action";
    constexpr std::uint32_t FEWEST_FRAMES = 30;
    constexpr std::uint32_t MOST_FRAMES = 20000;

    /**
     * A number as JSON with three digits after the point, which is all that is worth reading.
     */
    double rounded(const double value)
    {
        return std::round(value * 1000.0) / 1000.0;
    }

    nlohmann::json toJson(const Summary& summary)
    {
        return { { "average", rounded(summary.average) }, { "p99", rounded(summary.percentile99) }, { "least", rounded(summary.least) }, { "most", rounded(summary.most) } };
    }

    nlohmann::json toJson(const Settings& settings)
    {
        return { { "steps", toString(settings.steps) },
            { "solver", settings.solver },
            { "iterations", settings.iterations },
            { "tau", rounded(settings.tau) },
            { "timedSleep", settings.timedSleep },
            { "stabilizeNear", settings.stabilizeNear },
            { "highQualityNear", settings.highQualityNear },
            { "nearRadius", settings.nearRadius } };
    }

    /**
     * A measured stretch. The units stand in the names; a way's jitter is its distance from its smooth path.
     */
    nlohmann::json toJson(const MeterReport& report)
    {
        const auto& updates = report.updates;
        auto byCount = nlohmann::json::object();
        for (const auto& [count, times] : updates.updatesByStepCount) {
            byCount[std::to_string(count)] = times;
        }
        auto ways = nlohmann::json::array();
        for (const auto& way : report.ways) {
            ways.push_back({ { "name", way.name },
                { "movedMm", rounded(way.moved) },
                { "roseMm", rounded(way.rose) },
                { "fellMm", rounded(way.fell) },
                { "acrossMm", rounded(way.across) },
                { "jitterMmByGameTime", toJson(way.byGameTime) },
                { "jitterMmByFrame", toJson(way.byFrame) } });
        }
        nlohmann::json json = { { "frames", report.frames },
            { "framesWithoutUpdate", report.framesStopped },
            { "framesPerSecond", report.seconds > 0.0 ? rounded(static_cast<double>(report.frames - 1) / report.seconds) : 0.0 },
            { "framesByStepCount", std::move(byCount) },
            { "stepMs", toJson(updates.step) },
            { "lastSolver", std::format("{} iterations, tau {:.3f}", updates.last.iterations, updates.last.tau) },
            { "updateMicroseconds", toJson(updates.cost) },
            { "activeBodies", toJson(updates.activeBodies) },
            { "fastestMetersASecond", rounded(updates.fastest) },
            { "gameTimeSeconds", rounded(updates.frameTime) },
            { "lostTimeMs", rounded(updates.lostTime * 1000.0) },
            { "ways", std::move(ways) } };
        if (updates.jointGap.most > 0.0) {
            json["jointGapMm"] = toJson(updates.jointGap);
        }
        if (updates.pileAtRestAfter >= 0.0) {
            json["pileAtRestAfterSeconds"] = rounded(updates.pileAtRestAfter);
        }
        if (updates.pileAsleepAfter >= 0.0) {
            json["pileAsleepAfterSeconds"] = rounded(updates.pileAsleepAfter);
        }
        return json;
    }

    std::uint32_t framesOf(const nlohmann::json& args, const std::uint32_t otherwise)
    {
        const auto found = args.find("frames");
        const auto wanted = found != args.end() && found->is_number() ? found->get<double>() : static_cast<double>(otherwise);
        return static_cast<std::uint32_t>(std::clamp(wanted, static_cast<double>(FEWEST_FRAMES), static_cast<double>(MOST_FRAMES)));
    }

    std::vector<std::string> listOf(const std::string& text)
    {
        std::vector<std::string> names;
        for (const auto part : std::views::split(text, ',')) {
            std::string name(part.begin(), part.end());
            std::erase(name, ' ');
            if (!name.empty()) {
                names.push_back(std::move(name));
            }
        }
        return names;
    }

    /**
     * One of the settings the comparison knows by name. The numbers are the config's.
     */
    Settings settingsNamed(const std::string& name)
    {
        auto settings = re_bench::g_config.physics();
        settings.steps = StepMode::Game;
        settings.solver = settings.timedSleep = settings.stabilizeNear = settings.highQualityNear = false;
        if (name == "game") {
            return settings;
        }
        if (name == "frame") {
            settings.steps = StepMode::EachFrame;
        } else if (name == "between") {
            settings.steps = StepMode::Between;
        } else if (name == "solver") {
            settings.solver = true;
        } else if (name == "frame+solver") {
            settings.steps = StepMode::EachFrame;
            settings.solver = true;
        } else if (name == "frame+sleep") {
            settings.steps = StepMode::EachFrame;
            settings.timedSleep = true;
        } else if (name == "frame+solver+sleep") {
            settings.steps = StepMode::EachFrame;
            settings.solver = settings.timedSleep = true;
        } else if (name == "between+solver") {
            settings.steps = StepMode::Between;
            settings.solver = true;
        } else if (name == "all") {
            settings.steps = StepMode::EachFrame;
            settings.solver = settings.timedSleep = settings.stabilizeNear = settings.highQualityNear = true;
        } else {
            throw std::runtime_error("no variant '" + name + "': game, frame, between, solver, frame+solver, frame+sleep, frame+solver+sleep, between+solver, all");
        }
        return settings;
    }

    /**
     * The nodes named by an action's `follow`: "held" for what the player's grab holds, "camera" for the player's camera, or
     * references by hex form ID.
     */
    std::vector<Followed> followedBy(const std::string& text)
    {
        std::vector<Followed> nodes;
        for (const auto& name : listOf(text)) {
            if (name == "camera") {
                nodes.push_back({ .name = name, .node = f4cf::game::getPlayerCamera()->cameraRoot });
                continue;
            }
            RE::NiPointer<RE::TESObjectREFR> reference;
            if (name == "held") {
                const auto& handle = RE::PlayerCharacter::GetSingleton()->grabbedObject;
                reference = handle ? handle.get() : nullptr;
            } else {
                auto* form = RE::TESForm::GetFormByID(static_cast<RE::TESFormID>(std::strtoul(name.c_str(), nullptr, 16)));
                reference.reset(form ? form->As<RE::TESObjectREFR>() : nullptr);
            }
            auto* root = reference ? reference->Get3D() : nullptr;
            if (!root) {
                throw std::runtime_error("nothing to follow for '" + name + "'");
            }
            if (reference->As<RE::Actor>()) {
                nodes.push_back({ .name = name, .node = nullptr, .actor = reference });
                continue;
            }
            const auto* collision = RE::bhkUtilFunctions::FindFirstCollisionObject(root);
            auto* moved = collision ? collision->GetSceneGraphObject() : nullptr;
            nodes.push_back({ .name = name, .node = RE::NiPointer<RE::NiAVObject>(moved ? moved : root) });
        }
        return nodes;
    }
}

namespace re_bench::physics
{
    /**
     * Adds "physics" to the bench's devbench tool.
     */
    void PhysicsTool::addAction()
    {
        f4cf::devbench::addAction({
            .name = "physics",
            .description = "The physics prototype. do=status: what is on, and who keeps a part off; do=set: switch parts for this session (steps, solver, iterations, tau, "
                           "timedSleep, stabilizeNear, highQualityNear, nearRadius), do=reset: back to the config file; do=measure: steps, cost, jitter over the next frames, "
                           "then do=results; do=compare: one scene of its own things played with each variant and measured, then do=results; do=scene: build and "
                           "start that scene and leave it; do=clear: stop, and delete the scene",
            .arguments = { { "do", f4cf::devbench::argument("string", "status, set, reset, measure, compare, results, scene or clear") },
                { "steps", f4cf::devbench::argument("string", "game, frame (one step a frame) or between (nodes shown between the last two steps)") },
                { "solver", f4cf::devbench::argument("boolean", "own iterations and tau") },
                { "iterations", f4cf::devbench::argument("integer", "solver iterations in a step, 1 to 32") },
                { "tau", f4cf::devbench::argument("number", "the share of an error an iteration takes out, 0.05 to 1") },
                { "timedSleep", f4cf::devbench::argument("boolean", "sleep counted in steps of 1/60 s, however short they are") },
                { "stabilizeNear", f4cf::devbench::argument("boolean", "solver stabilization for clutter near the player") },
                { "highQualityNear", f4cf::devbench::argument("boolean", "body quality 7 for clutter near the player") },
                { "nearRadius", f4cf::devbench::argument("number", "game units") },
                { "frames", f4cf::devbench::argument("integer", "frames to measure, for each variant in a comparison") },
                { "follow", f4cf::devbench::argument("string", "for measure: what to follow, 'held', 'camera' or hex reference IDs, with commas") },
                { "variants",
                    f4cf::devbench::argument("string",
                        "for compare: game, frame, between, solver, frame+solver, frame+sleep, frame+solver+sleep, between+solver, all, with commas") },
                { "parts",
                    f4cf::devbench::argument("string",
                        "for compare and scene: pile, chain, held, ragdoll (the four without this), thrown (a ball), jumps (the player's), with commas; none: what is there, with "
                        "no scene") } },
            .handler =
                [this](const nlohmann::json& args) {
                    return handle(args);
                },
        });
    }

    /**
     * Follows the config from now on. The first hooks are written here at the earliest, when every mod has written its own.
     */
    void PhysicsTool::onGameLoaded()
    {
        const auto follow = [this](const std::string&) {
            if (!_comparing) {
                g_physicsTuning.apply(g_config.physics());
            }
        };
        g_config.subscribeForConfigChangedEvent("physics", follow);
        if (const auto settings = g_config.physics(); settings.steps != StepMode::Game || settings.solver || settings.timedSleep || settings.changesBodies()) {
            g_physicsTuning.apply(settings);
        }
    }

    /**
     * Every frame: the prototype's own work, then the comparison's next move.
     */
    void PhysicsTool::onFrameUpdate()
    {
        g_physicsTuning.onFrame();
        _scene.onFrame();
        if (_comparing) {
            playVariant();
        }
    }

    nlohmann::json PhysicsTool::handle(const nlohmann::json& args)
    {
        const auto what = f4cf::devbench::argString(args, "do");
        if (what.empty() || what == "status") {
            return status();
        }
        if (what == "set") {
            return set(args);
        }
        if (what == "reset") {
            g_config.clearAllConfigOverrides(OWNER);
            g_physicsTuning.apply(g_config.physics());
            return status();
        }
        if (what == "measure") {
            return measure(args);
        }
        if (what == "compare" || what == "scene") {
            return compare(args);
        }
        if (what == "results") {
            nlohmann::json json = { { "done", !_comparing && !g_physicsTuning.meter.isRunning() }, { "variants", _results } };
            if (!_comparing && _results.empty()) {
                json["measured"] = toJson(g_physicsTuning.meter.report());
            }
            if (!_problem.empty()) {
                json["problem"] = _problem;
            }
            return json;
        }
        if (what == "clear") {
            g_physicsTuning.meter.stop();
            if (_comparing) {
                endCompare("stopped");
            }
            _scene.clear();
            return status();
        }
        throw std::runtime_error("no '" + what + "': status, set, reset, measure, compare, results, scene or clear");
    }

    nlohmann::json PhysicsTool::status() const
    {
        const auto settings = g_physicsTuning.settings();
        return { { "settings", toJson(settings) },
            { "stepsKeptOffBy", g_physicsTuning.whyNot(settings.steps) },
            { "solverKeptOffBy", g_physicsTuning.whyNoSolver() },
            { "hooksWritten", g_physicsTuning.hooks() },
            { "changedBodies", g_physicsTuning.changedBodies() },
            { "comparing", _comparing ? _variants[_variant].name : std::string() },
            { "now",
                { { "frameMs", rounded(RE::bhkWorld::GetRawDeltaTime() * 1000.0F) },
                    { "stepMs", rounded(RE::bhkWorld::GetSubstepDeltaTime() * 1000.0F) },
                    { "steps", RE::bhkWorld::GetSubstepCount() },
                    { "leftOverMs", rounded(RE::bhkWorld::GetRemainderDeltaTime() * 1000.0F) } } } };
    }

    /**
     * Overrides the config's [Physics] values the call names, for this session: do=reset gives the file's back.
     */
    nlohmann::json PhysicsTool::set(const nlohmann::json& args)
    {
        if (_comparing) {
            throw std::runtime_error("a comparison is running: do=clear stops it");
        }
        std::vector<f4cf::config::ConfigEntry> values;
        if (const auto steps = f4cf::devbench::argString(args, "steps"); !steps.empty()) {
            if (toString(stepModeOf(steps)) != steps) {
                throw std::runtime_error("no steps '" + steps + "': game, frame or between");
            }
            values.push_back({ "Physics", "sSteps", steps });
        }
        const auto addFlag = [&](const char* name, const char* key) {
            if (args.contains(name)) {
                values.push_back({ "Physics", key, f4cf::devbench::argBool(args, name) });
            }
        };
        const auto addNumber = [&](const char* name, const char* key) {
            if (const auto found = args.find(name); found != args.end() && found->is_number()) {
                values.push_back({ "Physics", key, found->get<float>() });
            }
        };
        addFlag("solver", "bSolver");
        addFlag("timedSleep", "bTimedSleep");
        addFlag("stabilizeNear", "bStabilizeNear");
        addFlag("highQualityNear", "bHighQualityNear");
        addNumber("tau", "fSolverTau");
        addNumber("nearRadius", "fNearRadius");
        if (const auto found = args.find("iterations"); found != args.end() && found->is_number()) {
            values.push_back({ "Physics", "iSolverIterations", found->get<int>() });
        }
        if (values.empty()) {
            throw std::runtime_error("name what to set: steps, solver, iterations, tau, timedSleep, stabilizeNear, highQualityNear, nearRadius");
        }
        if (const auto done = g_config.setConfigOverrides(OWNER, values); !done) {
            throw std::runtime_error(done.error());
        }
        g_physicsTuning.apply(g_config.physics());
        return status();
    }

    /**
     * Measures the frames from now on, with the settings as they are.
     */
    nlohmann::json PhysicsTool::measure(const nlohmann::json& args)
    {
        if (_comparing) {
            throw std::runtime_error("a comparison is running: do=clear stops it");
        }
        auto followed = followedBy(f4cf::devbench::argString(args, "follow"));
        if (_scene.state() == PhysicsScene::State::Playing) {
            for (auto& node : _scene.followed()) {
                followed.push_back(std::move(node));
            }
        }
        const auto frames = framesOf(args, 600);
        _results = nlohmann::json::array();
        _problem.clear();
        g_physicsTuning.meter.start(frames, std::move(followed));
        return { { "frames", frames }, { "next", "do=results" } };
    }

    /**
     * Starts the comparison, or with do=scene the scene alone, which then plays with the settings that are on.
     */
    nlohmann::json PhysicsTool::compare(const nlohmann::json& args)
    {
        if (_comparing) {
            throw std::runtime_error("a comparison is running: do=clear stops it");
        }
        const bool isSceneOnly = f4cf::devbench::argString(args, "do") == "scene";
        auto variants = f4cf::devbench::argString(args, "variants");
        if (variants.empty()) {
            variants = "game,frame,between,solver,frame+solver,all";
        }
        _variants.clear();
        if (isSceneOnly) {
            _variants.push_back({ .name = "scene", .settings = g_config.physics() });
        } else {
            for (const auto& name : listOf(variants)) {
                _variants.push_back({ .name = name, .settings = settingsNamed(name) });
            }
        }
        _parts = {};
        if (const auto parts = listOf(f4cf::devbench::argString(args, "parts")); !parts.empty()) {
            const auto has = [&](const std::string_view name) {
                return std::ranges::find(parts, name) != parts.end();
            };
            _parts = { .pile = has("pile"), .chain = has("chain"), .held = has("held"), .ragdoll = has("ragdoll"), .thrown = has("thrown"), .jumps = has("jumps") };
        }
        const bool hasParts = _parts.pile || _parts.chain || _parts.held || _parts.ragdoll || _parts.thrown || _parts.jumps;
        _isInPlace = !isSceneOnly && f4cf::devbench::argString(args, "parts") == "none";
        if (_variants.empty() || (!hasParts && !_isInPlace)) {
            throw std::runtime_error("nothing to compare: name variants, and parts of pile, chain, held, ragdoll, thrown, jumps, or none");
        }
        _frames = isSceneOnly ? 0 : framesOf(args, 600);
        _results = nlohmann::json::array();
        _problem.clear();
        _variant = 0;
        _comparing = true;
        startVariant();
        if (!_problem.empty()) {
            throw std::runtime_error(_problem);
        }
        return { { "variants", _variants.size() }, { "framesEach", _frames }, { "next", "do=results" } };
    }

    /**
     * Switches to the variant that is next and builds the scene for it.
     */
    void PhysicsTool::startVariant()
    {
        g_physicsTuning.apply(_variants[_variant].settings);
        _settled = 0;
        if (_isInPlace) {
            return;
        }
        if (const auto problem = _scene.build(_parts); !problem.empty()) {
            endCompare(problem);
        }
    }

    /**
     * Moves the comparison on: starts a scene that is ready, and keeps the numbers of one that has been measured. A variant
     * that a mod keeps off is measured as what it then is, with the mod's name beside the numbers.
     */
    void PhysicsTool::playVariant()
    {
        constexpr std::uint32_t SETTLING = 120;
        if (_isInPlace && _settled <= SETTLING) {
            if (_settled++ == SETTLING) {
                g_physicsTuning.meter.start(_frames, {});
            }
            return;
        }
        switch (_isInPlace ? PhysicsScene::State::Playing : _scene.state()) {
        case PhysicsScene::State::Failed:
        case PhysicsScene::State::Empty:
            endCompare(_scene.problem().empty() ? "the scene is gone" : _scene.problem());
            return;
        case PhysicsScene::State::Ready:
            _scene.begin();
            if (_scene.state() != PhysicsScene::State::Playing) {
                return;
            }
            if (_frames == 0) {
                // the scene alone: it stays until do=clear
                _comparing = false;
                return;
            }
            g_physicsTuning.meter.start(_frames, _scene.followed());
            return;
        case PhysicsScene::State::Playing:
            break;
        default:
            return;
        }
        if (g_physicsTuning.meter.isRunning()) {
            return;
        }
        const auto& variant = _variants[_variant];
        auto result = toJson(g_physicsTuning.meter.report());
        result["variant"] = variant.name;
        if (const auto owner = g_physicsTuning.whyNot(variant.settings.steps); !owner.empty()) {
            result["stepsKeptOffBy"] = owner;
        }
        if (const auto owner = g_physicsTuning.whyNoSolver(); variant.settings.solver && !owner.empty()) {
            result["solverKeptOffBy"] = owner;
        }
        logger::info("Physics: compared '{}': {}", variant.name, result.dump());
        _results.push_back(std::move(result));
        if (++_variant < _variants.size()) {
            startVariant();
        } else {
            endCompare({});
        }
    }

    /**
     * Ends the comparison: the scene goes, the config's settings come back.
     */
    void PhysicsTool::endCompare(const std::string& problem)
    {
        _comparing = false;
        _problem = problem;
        _scene.clear();
        g_physicsTuning.meter.stop();
        g_physicsTuning.apply(g_config.physics());
        if (!problem.empty()) {
            logger::warn("Physics: the comparison ended: {}", problem);
        }
    }
}
