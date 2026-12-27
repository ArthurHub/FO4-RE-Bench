#pragma once

#include <array>
#include <atomic>
#include <mutex>
#include <string>

#include "core/physics/NearBodies.h"
#include "core/physics/PhysicsMeter.h"
#include "core/physics/PhysicsSettings.h"
#include "core/physics/SleepClock.h"

namespace re_bench::physics
{
    /**
     * What a comparison scene shows after an update: read on the thread that ran it, with the world locked.
     */
    struct SceneReading
    {
        float jointGap = 0.0F; // millimeters
        float pileSpeed = 0.0F; // millimeters a second
        std::uint32_t pileAwake = 0; // of its bodies
    };

    using SceneReader = SceneReading (*)(RE::hknpBSWorld&);

    /**
     * The physics prototype: other steps, a stronger solver, calmer clutter near the player, or smoother drawing of the
     * game's own steps, each switched by itself while the game runs. Nothing is hooked before a switch needs it, and with
     * all of them off the game's own numbers stay.
     *
     * The game sets its physics clock and runs the update on a thread of its own: settings go there under a lock, and
     * bodies are changed only there, in a step listener.
     */
    class PhysicsTuning
    {
    public:
        PhysicsTuning();

        // game thread
        void apply(const Settings& settings);
        void onFrame();
        [[nodiscard]] Settings settings() const;
        [[nodiscard]] std::string whyNot(StepMode mode) const;
        [[nodiscard]] std::string whyNoSolver() const;
        [[nodiscard]] std::size_t changedBodies() const;
        [[nodiscard]] std::string hooks() const;

        PhysicsMeter meter;
        std::atomic<SceneReader> sceneReader = nullptr;

        // for the hooks and the listener
        void afterSetDeltaTime(float frame);
        [[nodiscard]] float shownTime(const RE::hknpWorld& world, std::uint32_t body, float time) const;

    private:
        /**
         * What the engine takes for a bhkIWorldStepListener, with what the prototype keeps for the world it is listed in.
         * The engine empties a world's list with each update, so the listener is listed anew in each frame.
         */
        struct Listener
        {
            const std::uintptr_t* table = nullptr;
            void* deferredReleaseColObjs = nullptr; // the engine writes it before each call
            std::atomic<RE::hknpBSWorld*> world = nullptr;
            std::int64_t startedAt = 0;
            std::uint32_t steps = 0;
            std::uint32_t updates = 0;
            SleepClock sleep;
            NearBodies bodies;
            std::atomic<std::size_t> changed = 0; // bodies.size(), for the game thread
        };

        static Listener& listenerOf(void* self);
        static void nothing(void* self);
        static void beforeUpdate(void* self);
        static void beforeSolve(void* self);
        static void afterStep(void* self);
        static void afterUpdate(void* self);

        Listener& listenerFor(RE::hknpBSWorld& world);
        void setSolver(RE::hknpBSWorld& world);
        bool hookStepTime();
        bool hookShownPlace();
        void giveUp(StepMode mode, const std::string& owner);

        mutable std::mutex _lock;
        Settings _settings;
        RE::hkVector4f _player{}; // Havok's units
        std::string _stepOwner; // who else changes the steps, once that is known
        std::string _shownOwner;
        std::string _solverOwner;
        std::string _toldOfSteps; // the owner the log has named
        std::string _toldOfShown;

        std::atomic<StepMode> _mode = StepMode::Game; // what is in effect
        std::atomic<bool> _solver = false;
        std::atomic<bool> _timedSleep = false;
        std::atomic<float> _multiplier = 1.0F; // of the game's time, when the prototype last set the steps
        std::atomic<std::uint32_t> _lastCount = 0;
        std::atomic<std::uint32_t> _strangeFrames = 0;
        std::atomic<std::uint32_t> _strangeUpdates = 0;
        bool _stepHooked = false;
        bool _shownHooked = false;

        std::array<std::uintptr_t, 11> _table{};
        std::array<Listener, 4> _listeners;
        std::size_t _nextListener = 0;
    };

    // the prototype's one instance: the game's calls come back to it
    inline PhysicsTuning g_physicsTuning;
}
