#include "core/physics/PhysicsTuning.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

#include "core/common/CallSiteHook.h"
#include "core/common/CommonUtils.h"
#include "core/game/PlayerNodes.h"
#include "core/physics/PhysicsSites.h"
#include "core/physics/StepPlan.h"

namespace
{
    using namespace re_bench::physics;

    // what bhkWorld::SetDeltaTime writes and bhkWorld::Update reads
    float& stepLength()
    {
        static const REL::Relocation<float*> value{ REL::RelocationID(505537, 2704758) };
        return *value;
    }

    std::uint32_t& stepCount()
    {
        static const REL::Relocation<std::uint32_t*> value{ REL::RelocationID(1163732, 2704764) };
        return *value;
    }

    using SetDeltaTime = void (*)(float, bool, bool);
    using PredictBodyTransform = void (*)(RE::hknpWorld*, std::uint32_t, float, float*);

    SetDeltaTime g_setDeltaTime = nullptr;
    std::array<PredictBodyTransform, 2> g_predict{};

    /**
     * In place of the main loop's call of bhkWorld::SetDeltaTime.
     */
    void onSetDeltaTime(const float frame, const bool second, const bool third)
    {
        g_setDeltaTime(frame, second, third);
        g_physicsTuning.afterSetDeltaTime(frame);
    }

    /**
     * In place of the calls that ask where a moving body's node is to be shown; on several threads at once.
     */
    template <std::size_t Site>
    void onPredict(RE::hknpWorld* world, const std::uint32_t body, const float time, float* transform)
    {
        g_predict[Site](world, body, g_physicsTuning.shownTime(*world, body, time), transform);
    }

    RE::bhkWorld* playerWorld()
    {
        const auto* player = f4cf::game::isPlayerLoaded() ? f4cf::game::getPlayer() : nullptr;
        const auto* cell = player ? player->GetParentCell() : nullptr;
        return cell ? cell->GetbhkWorld() : nullptr;
    }

    std::int64_t now()
    {
        return std::chrono::steady_clock::now().time_since_epoch().count();
    }

    float microsecondsSince(const std::int64_t start)
    {
        return std::chrono::duration<float, std::micro>(std::chrono::steady_clock::duration(now() - start)).count();
    }
}

namespace re_bench::physics
{
    /**
     * The listener's functions in the order of the engine's table: its destructor, then before the update, before a step,
     * between collision and solving, after a step and after the update, two functions each.
     */
    PhysicsTuning::PhysicsTuning()
    {
        _table.fill(reinterpret_cast<std::uintptr_t>(&PhysicsTuning::nothing));
        _table[1] = reinterpret_cast<std::uintptr_t>(&PhysicsTuning::beforeUpdate);
        _table[6] = reinterpret_cast<std::uintptr_t>(&PhysicsTuning::beforeSolve);
        _table[8] = reinterpret_cast<std::uintptr_t>(&PhysicsTuning::afterStep);
        _table[10] = reinterpret_cast<std::uintptr_t>(&PhysicsTuning::afterUpdate);
        for (auto& listener : _listeners) {
            listener.table = _table.data();
        }
    }

    /**
     * Switches to `settings`. A part whose place in the game another mod has changed stays off, and the log says once whose
     * change it is. Hooks are written the first time a mode needs them, when every mod's own have long been written, and
     * stay: with the mode off they pass the game's numbers on. A part that gave up while the game ran is tried again.
     */
    void PhysicsTuning::apply(const Settings& settings)
    {
        {
            const std::scoped_lock lock{ _lock };
            _stepOwner.clear();
            _shownOwner.clear();
            _solverOwner.clear();
        }
        auto mode = settings.steps;
        if (mode == StepMode::EachFrame && !hookStepTime()) {
            mode = StepMode::Game;
        }
        if (mode == StepMode::Between && !hookShownPlace()) {
            mode = StepMode::Game;
        }
        {
            const std::scoped_lock lock{ _lock };
            _settings = settings;
        }
        _lastCount = 0;
        _strangeFrames = 0;
        _strangeUpdates = 0;
        _mode = mode;
        _solver = settings.solver;
        _timedSleep = settings.timedSleep;
        logger::info("Physics: steps '{}'{}, solver {}, timed sleep {}, stabilization near {}, quality 7 near {}",
            toString(mode),
            mode == settings.steps ? "" : std::format(" (not '{}')", toString(settings.steps)),
            _solver ? std::format("{} iterations at tau {}", settings.iterations, settings.tau) : "the game's",
            settings.timedSleep,
            settings.stabilizeNear,
            settings.highQualityNear);
    }

    /**
     * Once a frame on the game thread: where the player is, and the listener listed for the next update while something
     * needs it. It is listed until the last changed body has its own values back; with everything off, nothing of the game
     * is read or written.
     */
    void PhysicsTuning::onFrame()
    {
        meter.onFrame();
        bool needsBodies = false;
        {
            const std::scoped_lock lock{ _lock };
            needsBodies = _settings.changesBodies();
            if (const auto* player = needsBodies ? f4cf::game::getPlayer() : nullptr) {
                _player = RE::NI_TO_HK<RE::hkVector4f>(player->data.location);
            }
        }
        if (!needsBodies && !_solver && !_timedSleep && changedBodies() == 0 && !meter.isRunning()) {
            return;
        }
        auto* world = playerWorld();
        auto* havok = world ? world->worldNP.get() : nullptr;
        if (!havok) {
            return;
        }
        world->AddPhysicsStepListener(reinterpret_cast<RE::bhkIWorldStepListener&>(listenerFor(*havok)));
    }

    Settings PhysicsTuning::settings() const
    {
        const std::scoped_lock lock{ _lock };
        return _settings;
    }

    /**
     * Who keeps a mode from working, or an empty text.
     */
    std::string PhysicsTuning::whyNot(const StepMode mode) const
    {
        const std::scoped_lock lock{ _lock };
        return mode == StepMode::EachFrame ? _stepOwner : mode == StepMode::Between ? _shownOwner : std::string();
    }

    std::string PhysicsTuning::whyNoSolver() const
    {
        const std::scoped_lock lock{ _lock };
        return _solverOwner;
    }

    /**
     * The hooks written so far, by the mode that needed them.
     */
    std::string PhysicsTuning::hooks() const
    {
        return _stepHooked ? _shownHooked ? "frame, between" : "frame" : _shownHooked ? "between" : "none";
    }

    /**
     * The bodies that have other values than the game's now, in every world the prototype still knows.
     */
    std::size_t PhysicsTuning::changedBodies() const
    {
        std::size_t changed = 0;
        for (const auto& listener : _listeners) {
            changed += listener.changed;
        }
        return changed;
    }

    /**
     * After the game split a frame's time into steps: its split is replaced by the plan's. The time gathered stays, which
     * is what keyframed bodies, ragdolls and characters move by, and what the steps don't use goes to the next frame as
     * always. While time stands still nothing is touched.
     *
     * The game's own step is 1/60 to 1/30 s before the time multiplier. Another one, for a while, is a mod's that set it
     * without changing the code.
     */
    void PhysicsTuning::afterSetDeltaTime(const float frame)
    {
        if (_mode != StepMode::EachFrame) {
            return;
        }
        const float base = RE::bhkWorld::GetBaseSubstepDeltaTime();
        const float length = stepLength();
        if (frame <= 0.0F || length <= 0.0F || base <= 0.0F) {
            _lastCount = 0;
            return;
        }
        constexpr float ROUNDING = 0.0001F;
        if (base < GAME_STEP - ROUNDING || base > LONGEST_STEP + ROUNDING) {
            if (++_strangeFrames > 10) {
                giveUp(StepMode::EachFrame, "a mod that sets the step without changing the code");
            }
            return;
        }
        _strangeFrames = 0;
        _multiplier = length / base;
        const auto plan = planSteps({ .frame = frame, .gathered = RE::bhkWorld::GetAccumulatedDeltaTime(), .multiplier = length / base, .lastCount = _lastCount });
        _lastCount = plan.count;
        if (plan.count > 0) {
            stepLength() = plan.length;
            stepCount() = plan.count;
        }
    }

    /**
     * The time to show a moving body by. What the player holds is shown as the game shows it: a step later, it would trail
     * the hand.
     */
    float PhysicsTuning::shownTime(const RE::hknpWorld& world, const std::uint32_t body, const float time) const
    {
        constexpr std::uint32_t HELD_FLAG = 0x08000000;
        const float step = stepLength();
        if (_mode != StepMode::Between || step <= 0.0F || (world.GetBody(RE::hknpBodyId{ body }).flags & HELD_FLAG) != 0) {
            return time;
        }
        return timeBetweenSteps(time, step);
    }

    PhysicsTuning::Listener& PhysicsTuning::listenerOf(void* self)
    {
        return *static_cast<Listener*>(self);
    }

    void PhysicsTuning::nothing(void*)
    {}

    /**
     * Before an update's first step, after the game set the solver for it. The world is this thread's to change. A listener
     * that is still listed in a world the player left, and was given to another since, does nothing.
     */
    void PhysicsTuning::beforeUpdate(void* self)
    {
        auto& listener = listenerOf(self);
        auto* world = listener.world.load();
        if (!world || !world->worldLock.IsWritingThread()) {
            return;
        }
        listener.startedAt = now();
        listener.steps = 0;
        auto& tuning = g_physicsTuning;
        if (tuning._solver) {
            tuning.setSolver(*world);
        }
        // ten times a second is enough for what comes near
        constexpr std::uint32_t EVERY = 9;
        if (listener.updates++ % EVERY == 0) {
            Settings settings;
            RE::hkVector4f player;
            {
                const std::scoped_lock lock{ tuning._lock };
                settings = tuning._settings;
                player = tuning._player;
            }
            listener.bodies.update(*world, player, settings);
            listener.changed = listener.bodies.size();
        }
    }

    /**
     * Between a step's collisions and its solving: sleep by time, while that is on.
     */
    void PhysicsTuning::beforeSolve(void* self)
    {
        auto& listener = listenerOf(self);
        const auto* world = listener.world.load();
        if (!g_physicsTuning._timedSleep || !world || !world->worldLock.IsWritingThread()) {
            return;
        }
        const float base = RE::bhkWorld::GetBaseSubstepDeltaTime();
        const float multiplier = g_physicsTuning._mode == StepMode::EachFrame || base <= 0.0F ? g_physicsTuning._multiplier.load() : stepLength() / base;
        listener.sleep.beforeSolve(*world, stepLength(), multiplier);
    }

    void PhysicsTuning::afterStep(void* self)
    {
        auto& listener = listenerOf(self);
        ++listener.steps;
        if (auto* world = listener.world.load(); world && world->worldLock.IsWritingThread()) {
            listener.sleep.afterStep(*world);
        }
    }

    /**
     * After an update's last step: its numbers for the meter.
     */
    void PhysicsTuning::afterUpdate(void* self)
    {
        auto& listener = listenerOf(self);
        auto* world = listener.world.load();
        if (listener.startedAt == 0 || !world || !world->worldLock.IsWritingThread()) {
            return;
        }
        UpdateRecord record{ .steps = listener.steps,
            .step = stepLength(),
            .frame = RE::bhkWorld::GetRawDeltaTime(),
            .leftOver = RE::bhkWorld::GetRemainderDeltaTime(),
            .microseconds = microsecondsSince(listener.startedAt),
            .activeBodies = static_cast<std::uint32_t>(world->bodyManager.activeBodyIds.size()),
            .iterations = world->solverInfo.numSteps,
            .tau = world->solverInfo.tau };
        listener.startedAt = 0;
        if (const auto reader = g_physicsTuning.sceneReader.load()) {
            const auto reading = reader(*world);
            record.jointGap = reading.jointGap;
            record.pileSpeed = reading.pileSpeed;
            record.pileAwake = reading.pileAwake;
        }
        if (g_physicsTuning.meter.isRunning()) {
            for (const auto id : world->bodyManager.activeBodyIds) {
                const auto* motion = RE::IsBodyDynamic(world->GetBody(id)) ? world->GetBodyMotion(id) : nullptr;
                if (motion) {
                    const auto& speed = motion->linearVelocity;
                    record.fastest = (std::max)(record.fastest, std::sqrt(speed.x * speed.x + speed.y * speed.y + speed.z * speed.z));
                }
            }
        }
        g_physicsTuning.meter.onUpdate(record);
    }

    /**
     * The listener of a physics world. Another world gets another one, so that a list the game hasn't emptied never leads to
     * a wrong world; the oldest is taken over when all are given away.
     */
    PhysicsTuning::Listener& PhysicsTuning::listenerFor(RE::hknpBSWorld& world)
    {
        auto found = std::ranges::find_if(_listeners, [&](const Listener& listener) {
            return listener.world == &world;
        });
        if (found == _listeners.end()) {
            found = _listeners.begin() + static_cast<std::ptrdiff_t>(_nextListener);
            _nextListener = (_nextListener + 1) % _listeners.size();
            found->world = nullptr;
            found->bodies.forget();
            found->startedAt = 0;
            found->updates = 0;
            found->changed = 0;
            found->world = &world;
        }
        return *found;
    }

    /**
     * Puts the wanted iterations and tau in place of what the game just worked out for this update. When the game's numbers
     * aren't by its own rule, for a while, a mod has changed them, and the solver is left to it.
     */
    void PhysicsTuning::setSolver(RE::hknpBSWorld& world)
    {
        const float step = stepLength();
        if (step <= 0.0F) {
            return;
        }
        auto& info = world.solverInfo;
        const auto game = gameSolver(step);
        if (info.numSteps != game.iterations || !f4cf::common::fEqual(info.tau, game.tau, 0.01F)) {
            if (++_strangeUpdates > 30) {
                _solver = false;
                const auto owner =
                    std::format("a mod that sets the solver: {} iterations and tau {:.3f} where the game has {} and {:.3f}", info.numSteps, info.tau, game.iterations, game.tau);
                {
                    const std::scoped_lock lock{ _lock };
                    _solverOwner = owner;
                }
                logger::warn("Physics: the solver stays as it is, changed by {}", owner);
            }
            return;
        }
        _strangeUpdates = 0;
        Settings settings;
        {
            const std::scoped_lock lock{ _lock };
            settings = _settings;
        }
        const auto wanted = solverFor(step, settings.iterations, settings.tau);
        info.SetTauAndDamping(wanted.tau, 1.0F);
        info.numSteps = wanted.iterations;
    }

    /**
     * Hooks the main loop's call that sets the physics clock. Not where another mod has changed that place.
     */
    bool PhysicsTuning::hookStepTime()
    {
        if (const auto owner = stepTimeChangedBy(); !owner.empty()) {
            giveUp(StepMode::EachFrame, owner);
            return false;
        }
        if (!_stepHooked) {
            const auto& site = RE::HookSites::UpdateTimerSetDeltaTime;
            g_setDeltaTime = reinterpret_cast<SetDeltaTime>(site.callee());
            _stepHooked = f4cf::common::writeCallHook(site.address(), site.callee(), reinterpret_cast<std::uintptr_t>(&onSetDeltaTime), "Physics: the step's time") != 0;
        }
        return _stepHooked;
    }

    /**
     * Hooks the two calls that place the nodes of moving bodies. Not where another mod has changed one of them.
     */
    bool PhysicsTuning::hookShownPlace()
    {
        if (const auto owner = shownPlaceChangedBy(); !owner.empty()) {
            giveUp(StepMode::Between, owner);
            return false;
        }
        if (!_shownHooked) {
            const auto hook = [](const RE::HookSites::CallSite& site, PredictBodyTransform& original, const PredictBodyTransform own) {
                original = reinterpret_cast<PredictBodyTransform>(site.callee());
                return f4cf::common::writeCallHook(site.address(), site.callee(), reinterpret_cast<std::uintptr_t>(own), "Physics: where a body is shown") != 0;
            };
            const bool first = hook(SHOWN_PLACE_OF_NODE, g_predict[0], &onPredict<0>);
            const bool second = hook(SHOWN_PLACE_OF_OTHER, g_predict[1], &onPredict<1>);
            _shownHooked = first && second;
        }
        return _shownHooked;
    }

    /**
     * Leaves a mode's place to who else changed it, with one line in the log for each of them.
     */
    void PhysicsTuning::giveUp(const StepMode mode, const std::string& owner)
    {
        _mode = StepMode::Game;
        {
            const std::scoped_lock lock{ _lock };
            (mode == StepMode::EachFrame ? _stepOwner : _shownOwner) = owner;
            auto& told = mode == StepMode::EachFrame ? _toldOfSteps : _toldOfShown;
            if (told == owner) {
                return;
            }
            told = owner;
        }
        logger::warn("Physics: steps '{}' stay off, the same place is changed by {}", toString(mode), owner);
    }
}
