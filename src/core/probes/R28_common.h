#pragma once

// What round 28's probes share: a physics world of a probe's own, and reading Havok's counted objects.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::r28
{
    constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;
    constexpr std::uint32_t NO_CONSTRAINT = 0x7FFFFFFF;
    constexpr float STEP = 1.0F / 60.0F;
    constexpr float GRAVITY = 9.81F;

    inline bool isNear(const float a_left, const float a_right, const float a_epsilon = 0.001F)
    {
        return common::fEqual(a_left, a_right, a_epsilon);
    }

    inline std::string className(const void* a_object)
    {
        const auto name = a_object ? re::rttiName(a_object) : std::nullopt;
        return name ? name->decorated : std::string("no RTTI");
    }

    /**
     * Calls a virtual function by its slot, for one that FO4-CommonLib declares without its arguments.
     */
    template <class Result, class... Args>
    Result callSlot(const void* a_object, const std::size_t a_slot, Args... a_args)
    {
        using Function = Result (*)(const void*, Args...);
        return (*static_cast<const Function* const*>(a_object))[a_slot](a_object, a_args...);
    }

    /**
     * The references a counted Havok object has now. a_object begins with its hkReferencedObject.
     */
    inline std::uint32_t referencesOf(const void* a_object)
    {
        return static_cast<const RE::hkReferencedObject*>(a_object)->memSizeAndRefCount & 0xFFFF;
    }

    /**
     * Whether High FPS Physics Fix is loaded: it takes the physics substep's base length over from the game.
     */
    inline bool hasFrameRateMod()
    {
        return GetModuleHandleW(L"HighFPSPhysicsFix.dll") != nullptr;
    }

    inline bool hasHavokHeap()
    {
        const auto* router = RE::hkMemoryRouter::GetInstancePtr();
        return router && router->heap;
    }

    inline RE::hkVector4f minus(const RE::hkVector4f& a_left, const RE::hkVector4f& a_right)
    {
        return { a_left.x - a_right.x, a_left.y - a_right.y, a_left.z - a_right.z };
    }

    inline float lengthOf(const RE::hkVector4f& a_vector)
    {
        return std::sqrt(a_vector.x * a_vector.x + a_vector.y * a_vector.y + a_vector.z * a_vector.z);
    }

    /**
     * A point of a body's own space in the world.
     */
    inline RE::hkVector4f toWorld(const RE::hknpBody& a_body, const RE::hkVector4f& a_point)
    {
        const auto along = [&](const int a_axis) {
            return a_body.transformCol0[a_axis] * a_point.x + a_body.transformCol1[a_axis] * a_point.y + a_body.transformCol2[a_axis] * a_point.z + a_body.translation[a_axis];
        };
        return { along(0), along(1), along(2) };
    }

    inline const RE::hkTransformf& transformOf(const RE::hknpBody& a_body)
    {
        return reinterpret_cast<const RE::hkTransformf&>(a_body.transformCol0);
    }

    /**
     * A single-threaded world of a probe's own, freed with all in it when it goes out of scope.
     */
    class OwnWorld
    {
    public:
        OwnWorld()
        {
            using CinfoCtor = void (*)(RE::hknpWorldCinfo*);
            static const REL::Relocation<CinfoCtor> cinfoCtor{ REL::RelocationID(957170, 2257390) };
            if (!hasHavokHeap() || !persistentAllocator() || !stepAllocator()) {
                return;
            }
            _cinfo = reinterpret_cast<RE::hknpWorldCinfo*>(_cinfoMemory.data());
            cinfoCtor(_cinfo);
            _cinfo->bodyBufferCapacity = 256;
            _cinfo->motionBufferCapacity = 256;
            _cinfo->constraintBufferCapacity = 64;
            _cinfo->persistentStreamAllocator = persistentAllocator();
            _cinfo->simulationType = RE::hknpWorldCinfo::SimulationType::kSingleThreaded;
            _cinfo->gravity = { 0.0F, 0.0F, -GRAVITY, 0.0F };
            _cinfo->broadPhaseAabb.min = { -100.0F, -100.0F, -100.0F, 0.0F };
            _cinfo->broadPhaseAabb.max = { 100.0F, 100.0F, 100.0F, 0.0F };
            _cinfo->applyUnitScaleToStaticConstants = false;
            _memory = RE::hkMemoryRouter::GetInstance().heap->BlockAlloc(MEMORY);
            if (_memory) {
                std::memset(_memory, 0, MEMORY);
                _world = ::new (_memory) RE::hknpWorld(*_cinfo);
                _sphere = RE::hknpSphereShape::CreateSphereShape({ 0.0F, 0.0F, 0.0F, 0.0F }, 0.5F);
            }
        }

        ~OwnWorld()
        {
            if (_world) {
                _world->RE::hknpWorld::~hknpWorld();
            }
            if (_memory) {
                RE::hkMemoryRouter::GetInstance().heap->BlockFree(_memory, MEMORY);
            }
            if (_sphere) {
                _sphere->RemoveReference();
            }
            if (_cinfo) {
                std::destroy_at(_cinfo);
            }
        }

        OwnWorld(const OwnWorld&) = delete;
        OwnWorld& operator=(const OwnWorld&) = delete;

        [[nodiscard]] bool ready() const
        {
            return _world && _sphere;
        }

        [[nodiscard]] RE::hknpWorld& world() const
        {
            return *_world;
        }

        /**
         * A sphere of radius 0.5: static, or dynamic with a mass of 1 and a sphere's inertia, never put to sleep.
         */
        RE::hknpBodyId addSphere(const RE::hkVector4f& a_position, const bool a_dynamic)
        {
            RE::hknpBodyCinfo info;
            info.shape = _sphere;
            info.userData = 0;
            info.position = a_position;
            info.motionId = RE::hknpMotionId{ 0 };
            if (a_dynamic) {
                RE::hknpMotionCinfo motion;
                motion.InitializeWithMass(&info, 1, 1.0F);
                motion.enableDeactivation = false;
                info.motionId = _world->CreateMotion(motion);
            }
            return _world->CreateBody(info, std::to_underlying(RE::hknpWorld::AdditionMode::kAddBodyNow));
        }

        /**
         * One step of 1/60 s on this thread.
         */
        void step()
        {
            RE::hknpStepInput input{};
            input.deltaTime = STEP;
            input.stepLocalStreamAllocator = stepAllocator();
            input.numThreads = 1;
            void* collided = nullptr;
            _world->StepCollide(input, nullptr, collided);
            if (auto* solverData = static_cast<RE::hknpSolverData*>(collided)) {
                _world->StepSolve(solverData, nullptr);
            }
        }

        /**
         * The game's allocator of the blocks that outlive a physics step.
         */
        static RE::hkBlockStreamAllocator* persistentAllocator()
        {
            static const REL::Relocation<RE::hkBlockStreamAllocator**> at{ REL::RelocationID(309444, 2704745) };
            return *at.get();
        }

        /**
         * And of the ones that don't.
         */
        static RE::hkBlockStreamAllocator* stepAllocator()
        {
            static const REL::Relocation<RE::hkBlockStreamAllocator**> at{ REL::RelocationID(90125, 2704744) };
            return *at.get();
        }

    private:
        static constexpr std::int32_t MEMORY = 0x800;

        alignas(16) std::array<std::byte, sizeof(RE::hknpWorldCinfo)> _cinfoMemory{};
        RE::hknpWorldCinfo* _cinfo = nullptr;
        void* _memory = nullptr;
        RE::hknpWorld* _world = nullptr;
        RE::hknpSphereShape* _sphere = nullptr;
    };
}
