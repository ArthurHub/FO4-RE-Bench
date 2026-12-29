// What the engine writes into the vertices of a shape that keeps them on the CPU: on a shape of the bench's own that nothing draws.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>

#include "RE/Bethesda/BSFaceGenManager.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiObjectNET.h"

#include "core/probes/R44_common.h"

namespace re_bench::probe::r44
{
    namespace
    {
        constexpr std::size_t VERTICES = 8;
        // sixteen bytes a vertex: the place as three half floats, two bytes of nothing, a float the bench doesn't use, and the eye value
        constexpr std::size_t STRIDE = 16;
        constexpr std::size_t EYE_AT = 12;
        // the size of a vertex on the CPU is the layout's second four bits: the first four are that of one on the graphics card
        constexpr std::uint64_t PLAIN = (std::uint64_t{ STRIDE / 4 } << 4) | (std::uint64_t{ EYE_AT / 4 } << 36);
        constexpr std::uint64_t WITH_EYES = PLAIN | (std::uint64_t{ 1 } << 62);
        constexpr float UNTOUCHED = 77.0F;

        using Places = std::array<RE::NiPoint3, VERTICES>;

        /**
         * The corners of a box. Every coordinate is a number a half float keeps as it is.
         */
        Places boxAround(const RE::NiPoint3& a_middle, const RE::NiPoint3& a_half)
        {
            Places corners;
            for (std::size_t i = 0; i < VERTICES; ++i) {
                corners[i] = { a_middle.x + ((i & 1) != 0 ? a_half.x : -a_half.x),
                    a_middle.y + ((i & 2) != 0 ? a_half.y : -a_half.y),
                    a_middle.z + ((i & 4) != 0 ? a_half.z : -a_half.z) };
            }
            return corners;
        }

        /**
         * What a half float says, by its definition: a sign, five bits of exponent and ten of mantissa.
         */
        float ofHalf(const std::uint16_t a_half)
        {
            const int exponent = (a_half >> 10) & 0x1F;
            const auto mantissa = static_cast<float>(a_half & 0x3FF);
            const float size = exponent == 0 ? std::ldexp(mantissa, -24) : std::ldexp(1024.0F + mantissa, exponent - 25);
            return (a_half & 0x8000) != 0 ? -size : size;
        }

        /**
         * A shape with vertices on the CPU: it says that it is a dynamic one, and has a layout, a count, its vertices and maybe extras.
         */
        class FakeDynamicShape : public Fake<0x300>
        {
        public:
            explicit FakeDynamicShape(const std::uint64_t a_layout, RE::NiExtraDataContainer* a_extras = nullptr)
            {
                answer(AS_DYNAMIC, &itself);
                member<std::uint32_t>(8) = 1000;
                member<RE::NiExtraDataContainer*>(0x20) = a_extras;
                member<std::uint64_t>(onNode(0x150)) = a_layout;
                member<std::uint16_t>(onNode(0x164)) = static_cast<std::uint16_t>(VERTICES);
                member<void*>(onNode(0x180)) = _vertices.data();
                for (std::size_t i = 0; i < VERTICES; ++i) {
                    eye(i) = UNTOUCHED;
                }
                bound() = { UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED };
            }

            RE::NiPoint3 place(const std::size_t a_index) const
            {
                std::array<std::uint16_t, 3> halves{};
                std::memcpy(halves.data(), _vertices.data() + a_index * STRIDE, sizeof(halves));
                return { ofHalf(halves[0]), ofHalf(halves[1]), ofHalf(halves[2]) };
            }

            float& eye(const std::size_t a_index)
            {
                return at<float>(_vertices.data(), a_index * STRIDE + EYE_AT);
            }

            std::array<float, 4>& bound()
            {
                return member<std::array<float, 4>>(onNode(0x120));
            }

            /**
             * The number of the first vertex that isn't where it is wanted, VERTICES for none.
             */
            std::size_t firstWrong(const Places& a_wanted) const
            {
                std::size_t i = 0;
                while (i < VERTICES && isNear(place(i), a_wanted[i], 1e-3F)) {
                    ++i;
                }
                return i;
            }

        private:
            static constexpr std::size_t AS_DYNAMIC = 11;

            alignas(16) std::array<std::byte, (VERTICES + 1) * STRIDE> _vertices{};
        };

        void judgePlaces(Checks& a_tally, const std::string_view a_binding, const FakeDynamicShape& a_shape, const Places& a_wanted)
        {
            const auto wrong = a_shape.firstWrong(a_wanted);
            a_tally.check(a_binding, wrong == VERTICES, [&] {
                return std::format("vertex {} is at {}, not {}", wrong, text(a_shape.place(wrong)), text(a_wanted[wrong]));
            });
        }

        /**
         * A face's vertices go back to those its extra keeps, and its eye values to 0. Without the extra nothing changes.
         */
        void judgeBaseMorph(Checks& a_tally)
        {
            constexpr auto BINDING = "BSFaceGenManager::RefreshMeshFromBaseMorphExtraData";
            static const REL::Relocation<const RE::BSFixedString*> extraName{ REL::RelocationID(1348390, 2692705, 1348390, 4799997) };
            auto base = boxAround({ 0.5F, 1.5F, -4.0F }, { 0.25F, 0.5F, 2.0F });
            Fake<sizeof(RE::BSFaceGenBaseMorphExtraData)> kept;
            auto* extra = kept.as<RE::BSFaceGenBaseMorphExtraData>();
            kept.member<std::uint32_t>(8) = 1000;
            extra->name = *extraName;
            extra->vertexData = base.data();
            extra->modelVertexCount = static_cast<std::uint32_t>(VERTICES);
            extra->vertexCount = static_cast<std::uint32_t>(VERTICES);
            RE::NiExtraDataContainer extras;
            extras.push_back(extra);

            const Places zeros{};
            for (const auto layout : { PLAIN, WITH_EYES }) {
                FakeDynamicShape shape(layout, &extras);
                RE::BSFaceGenManager::RefreshMeshFromBaseMorphExtraData(nullptr, shape.as<RE::BSTriShape>());
                judgePlaces(a_tally, BINDING, shape, base);
                const float eye = layout == PLAIN ? UNTOUCHED : 0.0F;
                a_tally.check(BINDING, isNear(shape.eye(0), eye) && isNear(shape.eye(VERTICES - 1), eye) && isNear(shape.bound()[3], UNTOUCHED), [&] {
                    return std::format("the eye values are {} and {}, not {}, and the radius is {}", shape.eye(0), shape.eye(VERTICES - 1), eye, shape.bound()[3]);
                });
            }
            FakeDynamicShape without(PLAIN);
            RE::BSFaceGenManager::RefreshMeshFromBaseMorphExtraData(nullptr, without.as<RE::BSTriShape>());
            judgePlaces(a_tally, BINDING, without, zeros);
            extra->name = RE::BSFixedString();
        }

        Step judgeVertices(Context& a_ctx)
        {
            Checks tally;
            judgeBaseMorph(tally);
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R44", "own-vertices", Safety::Mutating,
            { .kind = Kind::Call, .description = "an own call on a stand-in for a face with vertices on the CPU: they go back to those of its base" }, judgeVertices);
    }
}
