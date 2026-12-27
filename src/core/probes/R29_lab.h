#pragma once

// A small physics laboratory for round 29: a world of the probe's own, scenes built from a few bodies, and what each scene
// shows with a set of solver settings. Nothing of the game's world is touched, so there is nothing to put back.

#include "R28_common.h"

#include <chrono>
#include <limits>

#include "core/physics/SleepClock.h"

namespace re_bench::probe::r29
{
    using namespace r28;

    /**
     * What a run is stepped with. The game's own: iterations and tau of its substep's length, quality 0xFF.
     */
    struct Setting
    {
        std::string_view name;
        float substep = STEP;
        std::int32_t iterations = 4;
        float tau = 0.6F;
        std::uint8_t quality = 0xFF;
        std::int32_t microSteps = 1;
        bool stabilized = false; // the solver slows down what hardly moves, as it does for debris
        bool sleeps = false; // bodies may fall asleep
        bool timedSleep = false; // only as many steps count towards sleep as there are at 60 a second
    };

    /**
     * The iterations and tau bhkWorld::ScaleSolverInfo gives a substep of this length.
     */
    inline Setting asTheGame(const std::string_view a_name, const float a_substep)
    {
        const float ratio = STEP / a_substep;
        const auto iterations = (std::max)(4, static_cast<std::int32_t>(4.0F / ratio + 0.999F));
        return { .name = a_name, .substep = a_substep, .iterations = iterations, .tau = 0.6F / (static_cast<float>(iterations) * ratio / 4.0F) };
    }

    /**
     * The shapes of a world's bodies, one reference each: a body holds none, so they have to go after the world.
     */
    struct Shapes : std::vector<RE::hknpShape*>
    {
        ~Shapes()
        {
            for (auto* shape : *this) {
                shape->RemoveReference();
            }
        }
    };

    /**
     * A world with one setting, and the time its steps took.
     */
    class Lab
    {
    public:
        explicit Lab(const Setting& a_setting)
            : _setting(a_setting)
        {}

        Lab(const Lab&) = delete;
        Lab& operator=(const Lab&) = delete;

        [[nodiscard]] bool ready() const
        {
            return _own.ready() && !_failed;
        }

        [[nodiscard]] RE::hknpWorld& world() const
        {
            return _own.world();
        }

        /**
         * A box: fixed when a_mass is 0. The solver never puts it to sleep.
         */
        RE::hknpBodyId addBox(const RE::hkVector4f& a_position, const RE::hkVector4f& a_halfExtent, const float a_mass)
        {
            auto* shape = RE::hknpConvexShape::CreateFromHalfExtents(a_halfExtent, 0.01F);
            if (!shape) {
                _failed = true;
                return RE::hknpBodyId{ NO_BODY };
            }
            _shapes.push_back(shape);
            return add(shape, a_position, a_mass, false);
        }

        RE::hknpBodyId addBall(const RE::hkVector4f& a_position, const float a_radius, const float a_mass, const bool a_keyframed = false)
        {
            auto* shape = RE::hknpSphereShape::CreateSphereShape({ 0.0F, 0.0F, 0.0F, 0.0F }, a_radius);
            if (!shape) {
                _failed = true;
                return RE::hknpBodyId{ NO_BODY };
            }
            _shapes.push_back(shape);
            return add(shape, a_position, a_mass, a_keyframed);
        }

        /**
         * A fixed body at the origin with a shape of the caller's, whose reference the lab takes over.
         */
        RE::hknpBodyId addFixed(RE::hknpShape* a_shape)
        {
            _shapes.push_back(a_shape);
            return add(a_shape, { 0.0F, 0.0F, 0.0F }, 0.0F, false);
        }

        /**
         * Joins two bodies at a point of the world, by a ball and socket, which breaks at a_threshold when that is above 0.
         */
        bool join(const RE::hknpBodyId a_bodyA, const RE::hknpBodyId a_bodyB, const RE::hkVector4f& a_pivot, const float a_threshold = 0.0F)
        {
            auto* data = RE::hkpBallAndSocketConstraintData::Create();
            if (!data) {
                return false;
            }
            data->SetInWorldSpace(transformOf(world().GetBody(a_bodyA)), transformOf(world().GetBody(a_bodyB)), a_pivot);
            if (a_threshold > 0.0F) {
                auto* breakable = RE::hknpBreakableConstraintData::Create(data, a_threshold);
                data->RemoveReference();
                return breakable && add(breakable, a_bodyA, a_bodyB);
            }
            return add(data, a_bodyA, a_bodyB);
        }

        /**
         * The same with a ragdoll's limits: a cone of a_cone radians around the axis from A to B.
         */
        bool joinAsRagdoll(const RE::hknpBodyId a_bodyA, const RE::hknpBodyId a_bodyB, const RE::hkVector4f& a_pivot, const RE::hkVector4f& a_axis, const RE::hkVector4f& a_plane,
            const float a_cone)
        {
            auto* data = RE::hkpRagdollConstraintData::Create();
            if (!data) {
                return false;
            }
            data->SetInWorldSpace(transformOf(world().GetBody(a_bodyA)), transformOf(world().GetBody(a_bodyB)), a_pivot, a_axis, a_plane);
            data->coneMaxAngle = a_cone;
            return add(data, a_bodyA, a_bodyB);
        }

        /**
         * One step of the setting's length on this thread.
         */
        void step()
        {
            auto& info = world().solverInfo;
            info.SetTauAndDamping(_setting.tau, 1.0F);
            info.numSteps = _setting.iterations;
            info.numMicroSteps = _setting.microSteps;
            RE::hknpStepInput input{};
            input.deltaTime = _setting.substep;
            input.stepLocalStreamAllocator = OwnWorld::stepAllocator();
            input.numThreads = 1;
            const auto start = std::chrono::steady_clock::now();
            void* collided = nullptr;
            world().StepCollide(input, nullptr, collided);
            if (_setting.timedSleep) {
                _sleep.beforeSolve(world(), _setting.substep, 1.0F);
            }
            if (auto* solverData = static_cast<RE::hknpSolverData*>(collided)) {
                world().StepSolve(solverData, nullptr);
            }
            _sleep.afterStep(world());
            _spent += std::chrono::steady_clock::now() - start;
            ++_steps;
        }

        [[nodiscard]] std::int32_t stepsIn(const float a_seconds) const
        {
            return static_cast<std::int32_t>(a_seconds / _setting.substep + 0.5F);
        }

        [[nodiscard]] RE::hkVector4f at(const RE::hknpBodyId a_body) const
        {
            const auto& body = world().GetBody(a_body);
            return { body.translation[0], body.translation[1], body.translation[2] };
        }

        [[nodiscard]] bool isAwake(const RE::hknpBodyId a_body) const
        {
            return (world().GetBody(a_body).flags & std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive)) != 0;
        }

        [[nodiscard]] float speedOf(const RE::hknpBodyId a_body) const
        {
            return lengthOf(world().GetBodyMotion(a_body)->linearVelocity);
        }

        [[nodiscard]] float microsecondsPerStep() const
        {
            return _steps == 0 ? 0.0F : std::chrono::duration<float, std::micro>(_spent).count() / static_cast<float>(_steps);
        }

        [[nodiscard]] const Setting& setting() const
        {
            return _setting;
        }

    private:
        RE::hknpBodyId add(RE::hknpShape* a_shape, const RE::hkVector4f& a_position, const float a_mass, const bool a_keyframed)
        {
            RE::hknpBodyCinfo info;
            info.shape = a_shape;
            info.userData = 0;
            info.position = a_position;
            info.motionId = RE::hknpMotionId{ 0 };
            info.qualityId = a_mass > 0.0F ? _setting.quality : std::uint8_t{ 0xFF };
            if (a_mass > 0.0F || a_keyframed) {
                RE::hknpMotionCinfo motion;
                if (a_keyframed) {
                    motion.InitializeAsKeyFramed(&info, 1);
                } else {
                    motion.InitializeWithMass(&info, 1, a_mass);
                }
                motion.enableDeactivation = _setting.sleeps;
                if (_setting.stabilized && !a_keyframed) {
                    motion.motionPropertiesId = stabilizedProperties();
                }
                info.motionId = world().CreateMotion(motion);
            }
            const auto id = world().CreateBody(info, std::to_underlying(RE::hknpWorld::AdditionMode::kAddBodyNow));
            _failed = _failed || id.value == NO_BODY;
            return id;
        }

        /**
         * The world's own entry for a dynamic body with the solver's stabilization at its third of four strengths.
         */
        [[nodiscard]] RE::hknpMotionPropertiesId_Handle stabilizedProperties() const
        {
            RE::hknpMotionProperties properties{};
            properties.SetPreset(RE::hknpMotionPropertiesId::Preset::DYNAMIC, GRAVITY, 1.0F);
            properties.SetSolverStabilization(RE::hknpMotionProperties::SolverStabilizationType::kHigh, GRAVITY);
            return world().motionPropertiesLibrary->AddEntry(properties);
        }

        bool add(RE::hkpConstraintData* a_data, const RE::hknpBodyId a_bodyA, const RE::hknpBodyId a_bodyB)
        {
            RE::hknpConstraintCinfo info{};
            info.constraintData = a_data;
            info.bodyIdA = a_bodyA.value;
            info.bodyIdB = a_bodyB.value;
            std::uint32_t id = NO_CONSTRAINT;
            world().CreateConstraint(&id, info);
            a_data->RemoveReference();
            return id != NO_CONSTRAINT;
        }

        Setting _setting;
        Shapes _shapes; // before _own, so that they go after it
        OwnWorld _own;
        bool _failed = false;
        std::uint32_t _steps = 0;
        physics::SleepClock _sleep;
        std::chrono::steady_clock::duration _spent{};
    };
}
