#pragma once

// What the R44 probes share: the R43 probes' helpers, and stand-ins for objects of the engine that nothing but the called function sees.

#include <array>
#include <cstddef>
#include <cstdint>

#include "RE/NetImmerse/NiObject.h"

#include "core/probes/R43_common.h"

namespace re_bench::probe::r44
{
    using namespace r43;

    /**
     * An object of zeros with a vtable of the bench's own, for a function that asks an object something and reads its members. A slot that
     * isn't set is null, so a call the bench didn't foresee stops at once and can't go astray.
     */
    template <std::size_t SIZE, std::size_t SLOTS = 0x50>
    class Fake
    {
    public:
        Fake()
        {
            at<const void*>(_bytes.data(), 0) = _table.data();
        }

        Fake(const Fake&) = delete;
        Fake& operator=(const Fake&) = delete;

        template <class Function>
        void answer(const std::size_t a_slot, Function* a_function)
        {
            _table.at(a_slot) = reinterpret_cast<std::uintptr_t>(a_function);
        }

        template <class T>
        T* as()
        {
            return reinterpret_cast<T*>(_bytes.data());
        }

        template <class T>
        T& member(const std::size_t a_offset)
        {
            return at<T>(_bytes.data(), a_offset);
        }

    private:
        alignas(16) std::array<std::byte, SIZE> _bytes{};
        std::array<std::uintptr_t, SLOTS> _table{};
    };

    inline void* itself(void* a_object)
    {
        return a_object;
    }

    inline void* nothing(void*)
    {
        return nullptr;
    }

    /**
     * Where a member of a node or a shape is on this runtime: FO4VR has 0x40 bytes more in the class both come from.
     */
    inline std::size_t onNode(const std::size_t a_flat)
    {
        return a_flat + (REL::Module::IsVR() ? 0x40 : 0);
    }

    // the slots of a NiObject that say what it is, and a node's radius, without which some walks leave it out
    inline constexpr std::size_t AS_NODE = 4;
    inline constexpr std::size_t AS_GEOMETRY = 8;
    inline constexpr std::size_t WORLD_RADIUS = 0xBC;

    /**
     * A shader property without a shader: it keeps the alpha it is given and counts how often its passes are cleared. Its virtuals have the
     * numbers of this runtime. It says that it is a lighting property.
     */
    class FakeProperty : public Fake<0x200>
    {
    public:
        explicit FakeProperty(const float a_alpha = 1.0F, void* a_material = nullptr)
        {
            const bool isVR = REL::Module::IsVR();
            answer(2, &classOf);
            answer(isVR ? 0x34 : 0x33, &alphaOf);
            answer(isVR ? 0x33 : 0x32, &setAlpha);
            answer(isVR ? 0x40 : 0x3F, &countClear);
            alpha() = a_alpha;
            // a material of its own has references, so that no copy is made of it
            _material.fill(1000);
            member<void*>(0x58) = a_material ? a_material : _material.data();
        }

        float& alpha()
        {
            return member<float>(0x28);
        }

        std::int32_t& state()
        {
            return member<std::int32_t>(0x2C);
        }

        std::uint32_t& clears()
        {
            return member<std::uint32_t>(CLEARS);
        }

    private:
        static constexpr std::size_t CLEARS = 0x1F0;

        static const void* classOf(const void*)
        {
            return reinterpret_cast<const void*>(RE::Ni_RTTI::BSLightingShaderProperty.address());
        }

        static float alphaOf(const void* a_property)
        {
            return at<float>(a_property, 0x28);
        }

        static void setAlpha(void* a_property, const float a_alpha)
        {
            at<float>(a_property, 0x28) = a_alpha;
        }

        static void countClear(void* a_property)
        {
            ++at<std::uint32_t>(a_property, CLEARS);
        }

        std::array<std::uint32_t, 0x20> _material{};
    };

    /**
     * A shape without vertices, for the walks over the shapes of an object: it says that it is a geometry, and has a shader property.
     */
    class FakeGeometry : public Fake<0x300>
    {
    public:
        explicit FakeGeometry(void* a_property = nullptr)
        {
            answer(AS_NODE, &nothing);
            answer(AS_GEOMETRY, &itself);
            member<std::uint32_t>(8) = 1000;
            member<float>(WORLD_RADIUS) = 1.0F;
            member<void*>(onNode(0x138)) = a_property;
        }
    };

    /**
     * A node whose children are other stand-ins.
     */
    template <std::size_t CHILDREN>
    class FakeNode : public Fake<0x300>
    {
    public:
        explicit FakeNode(const std::array<void*, CHILDREN>& a_children)
            : _children(a_children)
        {
            answer(AS_NODE, &itself);
            answer(AS_GEOMETRY, &nothing);
            member<std::uint32_t>(8) = 1000;
            member<float>(WORLD_RADIUS) = 1.0F;
            member<void**>(onNode(0x128)) = _children.data();
            member<std::uint16_t>(onNode(0x130)) = static_cast<std::uint16_t>(CHILDREN);
            member<std::uint16_t>(onNode(0x132)) = static_cast<std::uint16_t>(CHILDREN);
        }

    private:
        std::array<void*, CHILDREN> _children;
    };
}
