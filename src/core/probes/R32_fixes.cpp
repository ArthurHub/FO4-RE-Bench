// Round 32 (R32), the layouts that were wrong before it: the storage over a block of memory, the functors that go over a magic
// item's effects, and the lights of a water's shader property.

#include <array>
#include <cstring>

#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSMemStorage.h"
#include "RE/Bethesda/BSResource/BSResourceEnums.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BSVisit.h"
#include "RE/Bethesda/MagicItemTraversalFunctor.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32_fixes
{
    namespace
    {
        using namespace r32_common;

        /**
         * Zeroed memory with a class's vtable in it: the engine's constructors of these classes do no more, and are inlined.
         */
        template <class T>
        class Raw
        {
        public:
            explicit Raw(const std::uintptr_t a_vtable)
            {
                std::memcpy(_bytes.data(), &a_vtable, sizeof(a_vtable));
            }

            T* get()
            {
                return reinterpret_cast<T*>(_bytes.data());
            }

            /**
             * That nothing behind the object was written.
             */
            bool intact() const
            {
                return std::all_of(_bytes.begin() + sizeof(T), _bytes.end(), [](const auto a_byte) {
                    return a_byte == std::byte{};
                });
            }

        private:
            alignas(16) std::array<std::byte, sizeof(T) + 0x20> _bytes{};
        };

        /**
         * The engine's functions read, write and seek in a block of the probe's own through size, position and buffer.
         */
        Step storage(Context&)
        {
            constexpr std::size_t SIZE = 16;
            std::array<std::byte, SIZE> block{};
            for (std::size_t i = 0; i < SIZE; ++i) {
                block[i] = static_cast<std::byte>(i + 1);
            }
            Raw<RE::BSMemStorage> raw(REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMemStorage[0] }.address());
            auto* made = raw.get();
            made->size = SIZE;
            made->position = 2;
            made->buffer = block.data();
            RE::BSStorage* use = made;

            if (use->GetSize() != SIZE || use->GetPosition() != 2) {
                return Step::fail(std::format("GetSize says {}, GetPosition {}; the members are {} and 2", use->GetSize(), use->GetPosition(), SIZE));
            }
            std::array<std::byte, 4> read{};
            if (std::to_underlying(use->Read(read.size(), read.data())) != 0 || read[0] != block[2] || read[3] != block[5] || made->position != 6) {
                return Step::fail(std::format("Read got {:#x}..{:#x} and left position at {}", std::to_underlying(read[0]), std::to_underlying(read[3]), made->position));
            }
            const std::array<std::byte, 2> write{ std::byte{ 0xAA }, std::byte{ 0xBB } };
            if (std::to_underlying(use->Write(write.size(), write.data())) != 0 || block[6] != write[0] || block[7] != write[1] || made->position != 8) {
                return Step::fail(std::format("Write put {:#x} {:#x} there and left position at {}", std::to_underlying(block[6]), std::to_underlying(block[7]), made->position));
            }
            if (std::to_underlying(use->Seek(1, static_cast<RE::BSStorageDefs::SeekMode>(0))) != 0 || made->position != 1) {
                return Step::fail(std::format("Seek to 1 left position at {}", made->position));
            }
            if (std::to_underlying(use->Read(SIZE, block.data())) == 0 || made->position != 1) {
                return Step::fail("Read past the end wasn't refused");
            }
            return raw.intact() ? Step::pass("size, position and buffer are where the engine's functions use them") : Step::fail("something behind the object was written");
        }

        std::int32_t areaOf(const RE::EffectItem& a_effect)
        {
            return a_effect.effectSetting->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kNoArea) ? 0 : a_effect.data.area;
        }

        /**
         * The engine's functor over the areas keeps the largest in the base's member, for the items with more than one effect.
         */
        Step functors(Context& ctx)
        {
            Tally tally;
            const auto judge = [&](RE::MagicItem& a_item) {
                if (a_item.listOfEffects.size() < 2) {
                    return;
                }
                for (const auto* effect : a_item.listOfEffects) {
                    if (!effect || !effect->effectSetting) {
                        return;
                    }
                }
                std::int32_t largest = 0;
                Raw<RE::LargestAreaFunctor> raw(REL::Relocation<std::uintptr_t>{ RE::VTABLE::LargestAreaFunctor[0] }.address());
                RE::MagicItemTraversalFunctor* visit = raw.get();
                for (auto* effect : a_item.listOfEffects) {
                    largest = (std::max)(largest, areaOf(*effect));
                    (*visit)(effect);
                }
                tally.that(raw.get()->largestArea == static_cast<std::uint32_t>(largest), largest ? "largestArea" : "largestArea, items without one", [&] {
                    return std::format("{} of {:08X}, whose largest is {}", raw.get()->largestArea, a_item.GetFormID(), largest);
                });
                tally.that(raw.intact(), "the bytes behind the functor");
            };
            forEachForm<RE::AlchemyItem>(judge);
            forEachForm<RE::SpellItem>(judge);
            forEachForm<RE::EnchantmentItem>(judge);
            return tally.result(ctx);
        }

        /**
         * What a water's light data lists are lights, as many as it says.
         */
        Step water(Context& ctx)
        {
            Tally tally;
            auto* root = RE::Main::GetWorldRootNode();
            if (!root) {
                return Step::fail("no world scene");
            }
            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_shape) {
                const auto* property = a_shape ? a_shape->GetRuntimeData().properties[1].get() : nullptr;
                if (property && className(property) == "BSWaterShaderProperty") {
                    const auto& lights = static_cast<const RE::BSWaterShaderProperty*>(property)->lightData.lightList;
                    tally.that(lights.size() <= lights.capacity() && lights.capacity() < 0x1000, "lightData.lightList", [&] {
                        return std::format("{} of {}", lights.size(), lights.capacity());
                    });
                    for (const auto* light : lights) {
                        tally.isA(light, { "BSLight", "BSShadow" }, "a light of lightData.lightList", false);
                    }
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return tally.result(ctx);
        }
    }

    REBENCH_PROBE("R32", "fixed-mem-storage", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = {},
            .frameBudget = 5,
            .description = "BSMemStorage's functions read, write and seek in a block of the probe's own through size, position and buffer",
        },
        storage);

    REBENCH_PROBE("R32", "fixed-magic-functors", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = {},
            .frameBudget = 5,
            .description = "LargestAreaFunctor keeps the largest area of an item's effects in the member of its base, and writes nothing behind itself",
        },
        functors);

    REBENCH_PROBE("R32", "fixed-water-lights", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "each water's lightData lists lights; needs a water in sight, so an exterior",
        },
        water);
}
