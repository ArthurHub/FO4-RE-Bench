// Calls on values of the bench's own whose whole result the bench works out by itself: bounds, a mesh, a mod's rank, an effect's health.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSMod.h"
#include "RE/Bethesda/BSPreCulledObjects.h"
#include "RE/Bethesda/InventoryUserUIUtils.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/NetImmerse/NiExtraData.h"

#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
        // ---- the culler

        constexpr std::uint32_t BOUNDS = 12;

        bool isInside(const RE::BSCuller& a_culler, const std::uint32_t a_entry)
        {
            const auto& bounds = a_culler.sphereBounds[a_entry / 4];
            const auto at = a_entry % 4;
            return std::ranges::all_of(a_culler.planes, [&](const auto& a_plane) {
                return a_plane[0] * bounds[0][at] + a_plane[1] * bounds[1][at] + a_plane[2] * bounds[2][at] - a_plane[3] + bounds[3][at] >= 0.0F;
            });
        }

        /**
         * Twelve bounds against the six planes of a box: all of them from nothing, then once more with the last answers, where only a group of
         * four with a culled bound is tested again.
         */
        void judgeCuller(Checks& a_tally)
        {
            constexpr auto BINDING = "BSCuller::ProcessVectorFrustum";
            const auto memory = std::make_unique<Blank<RE::BSCuller>>();
            auto& culler = **memory;
            // the box from -10 to 10, each plane as its normal and the distance along it
            for (std::uint32_t axis = 0; axis < 3; ++axis) {
                for (std::uint32_t side = 0; side < 2; ++side) {
                    auto& plane = culler.planes[axis * 2 + side];
                    plane[axis] = side == 0 ? 1.0F : -1.0F;
                    plane[3] = -10.0F;
                }
            }
            // inside, across a side, outside by a side, and outside by the other sides
            constexpr std::array<std::array<float, 4>, BOUNDS> SPHERES{ {
                { 0, 0, 0, 1 },
                { 11, 0, 0, 2 },
                { 13, 0, 0, 2 },
                { -9, 9, -9, 1 },
                { 0, -13, 0, 2 },
                { 0, 0, 13, 2 },
                { 0, 12, 0, 3 },
                { 5, 5, -13, 1 },
                { 1, 2, 3, 1 },
                { 4, 5, 6, 1 },
                { 7, 8, 9, 1 },
                { 0, 0, 0, 50 },
            } };
            for (std::uint32_t i = 0; i < BOUNDS; ++i) {
                for (std::uint32_t part = 0; part < 4; ++part) {
                    culler.sphereBounds[i / 4][part][i % 4] = SPHERES[i][part];
                }
            }
            culler.size = BOUNDS;
            const auto look = [&](const char* a_when, const std::array<std::uint8_t, BOUNDS>& a_wanted) {
                for (std::uint32_t i = 0; i < BOUNDS; ++i) {
                    a_tally.check(BINDING, culler.flags[i][0] == a_wanted[i], [&] {
                        return std::format("{}: entry {} has the flag {:#x}, not {:#x}", a_when, i, culler.flags[i][0], a_wanted[i]);
                    });
                }
            };
            std::array<std::uint8_t, BOUNDS> wanted{};
            for (std::uint32_t i = 0; i < BOUNDS; ++i) {
                wanted[i] = isInside(culler, i) ? 0xFF : 0;
            }
            culler.ProcessVectorFrustum(false);
            look("the first pass", wanted);

            // one bound of each group moves out: the last group had none culled, so it keeps its answer
            for (const std::uint32_t i : { 0U, 6U, 8U }) {
                culler.sphereBounds[i / 4][0][i % 4] = 100.0F;
            }
            wanted[0] = wanted[6] = 0;
            culler.ProcessVectorFrustum(true);
            look("with the last answers", wanted);
            wanted[8] = 0;
            culler.ProcessVectorFrustum(false);
            look("without them", wanted);
        }

        // ---- the position data

        /**
         * The number a half float stands for; the ones here are neither infinite nor tiny.
         */
        float fromHalf(const std::uint16_t a_half)
        {
            const auto exponent = static_cast<std::int32_t>(a_half >> 10 & 0x1F);
            const auto fraction = static_cast<float>(a_half & 0x3FF) / 1024.0F;
            const float value = exponent == 0 ? std::ldexp(fraction, -14) : std::ldexp(1.0F + fraction, exponent - 15);
            return (a_half & 0x8000) != 0 ? -value : value;
        }

        void judgePositionData(Checks& a_tally)
        {
            constexpr auto BINDING = "BSPositionData::CreateFromVertexIndexData";
            constexpr std::uint32_t VERTICES = 3;
            constexpr std::uint32_t INDICES = 6;

            struct Vertex
            {
                std::array<std::uint16_t, 4> position;
                std::array<std::uint8_t, 4> normal;
                std::array<std::uint16_t, 6> skin;
            };

            struct Description
            {
                std::uint32_t stride = sizeof(Vertex);
                std::uint32_t position = offsetof(Vertex, position);
                std::uint32_t normal = offsetof(Vertex, normal);
                std::uint32_t skin = offsetof(Vertex, skin);
            };

            Description description;
            std::array<Vertex, VERTICES> vertices{};
            for (std::uint32_t i = 0; i < VERTICES; ++i) {
                const auto more = static_cast<std::uint16_t>(i);
                vertices[i] = {
                    .position = { static_cast<std::uint16_t>(0x3C00 + more), static_cast<std::uint16_t>(0x4100 + more), static_cast<std::uint16_t>(0xC200 + more), 0x7777 },
                    .normal = { static_cast<std::uint8_t>(i * 100), 255, 0, 9 },
                    .skin = { static_cast<std::uint16_t>(0x1100 + more), 2, 3, 4, 5, static_cast<std::uint16_t>(0x6600 + more) }
                };
            }
            constexpr std::array<std::uint16_t, INDICES> TRIANGLES{ 0, 1, 2, 2, 1, 0 };
            const auto make = [&](const void* a_vertices, const std::uint16_t* a_triangles, const bool a_skin) {
                return RE::NiPointer<RE::BSPositionData>(RE::BSPositionData::CreateFromVertexIndexData(a_vertices,
                    a_triangles,
                    VERTICES,
                    INDICES,
                    reinterpret_cast<RE::BSPositionData::VertexDescInfo&>(description),
                    a_skin));
            };
            a_tally.check(BINDING, !make(nullptr, TRIANGLES.data(), true) && !make(vertices.data(), nullptr, true), "it makes data of nothing");
            const auto data = make(vertices.data(), TRIANGLES.data(), true);
            a_tally.check(BINDING, data && className(data.get()) == "BSPositionData" && data->data && data->skinningData && data->dataSize >= VERTICES * 6 + INDICES, [&] {
                return std::format("{} with {} values", className(data.get()), data ? data->dataSize : 0);
            });
            if (!data || !data->data || !data->skinningData) {
                return;
            }
            const auto* values = data->data;
            bool positions = true;
            bool normals = true;
            bool skin = true;
            for (std::uint32_t i = 0; i < VERTICES; ++i) {
                for (std::uint32_t part = 0; part < 3; ++part) {
                    positions = positions && values[i * 3 + part] == vertices[i].position[part];
                    const float wanted = static_cast<float>(vertices[i].normal[part]) / 127.5F - 1.0F;
                    normals = normals && isNear(fromHalf(values[VERTICES * 3 + i * 3 + part]), wanted, 2e-3F);
                }
                skin = skin && std::memcmp(data->skinningData + i * 6, vertices[i].skin.data(), sizeof(vertices[i].skin)) == 0;
            }
            const bool indices = std::memcmp(values + VERTICES * 6, TRIANGLES.data(), sizeof(TRIANGLES)) == 0;
            a_tally.check(BINDING, positions && normals && skin && indices, [&] {
                return std::format("the positions are right {}, the normals {}, the weights {}, the triangles {}", positions, normals, skin, indices);
            });
        }

        // ---- the rank of a mod

        /**
         * The rank a mod gets at a level, for a mod's highest rank, the levels to a tier and the levels each further tier takes more.
         */
        std::uint8_t rankAt(const std::uint32_t a_level, const std::uint32_t a_highest, const std::uint32_t a_perTier, const std::uint32_t a_more)
        {
            std::uint32_t rank = 1;
            for (std::uint32_t next = 2; next <= a_highest; ++next) {
                std::uint32_t needed = (next - 1) * a_perTier;
                for (std::uint32_t tier = 3; tier <= next; ++tier) {
                    needed += (tier - 2) * a_more;
                }
                rank = needed <= a_level ? next : rank;
            }
            return static_cast<std::uint8_t>(rank);
        }

        /**
         * The rank at own levels, with the two spreads, which else draw a lower rank by chance, set to one rank for the epic and none for the
         * other.
         */
        void judgeModRank(Checks& a_tally)
        {
            constexpr auto BINDING = "BGSMod::Attachment::Mod::CalculateModRank";
            static const REL::Relocation<std::uint32_t*> spread{ REL::RelocationID(995549, 995549) };
            static const REL::Relocation<std::uint32_t*> epicSpread{ REL::RelocationID(71719, 71719) };
            using Mod = RE::BGSMod::Attachment::Mod;
            Blank<Mod> mod;
            mod->maxRank = 6;
            mod->lvlsPerTierScaledOffset = 2;
            Blank<RE::INSTANCE_FILTER> filter;
            filter->altLevelsPerTier = 5;
            const Swapped plain(*spread, 0U);
            const Swapped epic(*epicSpread, 1U);
            for (std::uint32_t level = 0; level < 60; level += 3) {
                filter->levelOverride = level;
                const auto wanted = rankAt(level, 6, 5, 2);
                const auto rank = Mod::CalculateModRank(nullptr, *mod, *filter, true);
                a_tally.check(BINDING, rank == wanted, [&] {
                    return std::format("the rank at level {} is {}, not {}", level, rank, wanted);
                });
            }
            const auto first = Mod::CalculateModRank(nullptr, *mod, *filter, false);
            a_tally.check(BINDING, first == 1, "a mod without a spread doesn't get the first rank");
            *spread = 1;
            const auto last = Mod::CalculateModRank(nullptr, *mod, *filter, false);
            a_tally.check(BINDING, last == rankAt(filter->levelOverride, 6, 5, 2), "a mod that isn't epic doesn't get its rank from the plain spread");
        }

        // ---- the health of an effect

        /**
         * The share of the player's health an effect of the game's food and drugs gives back, from its magnitude and duration for this player.
         */
        void judgeHealthShare(Checks& a_tally)
        {
            constexpr auto BINDING = "UIUtils::GetEffectHPGain";
            constexpr std::uint32_t RECOVER = 2;
            using Archetype = RE::EffectArchetypes::ArchetypeID;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* health = RE::ActorValue::GetSingleton()->health;
            const float most = player->GetActorValue(*health) - player->GetModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, *health);
            std::uint32_t shares = 0;
            std::uint32_t drugs = 0;
            std::uint32_t others = 0;
            for (auto* item : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::AlchemyItem>()) {
                for (auto* effect : item->listOfEffects) {
                    auto* base = effect ? effect->effectSetting : nullptr;
                    if (!base) {
                        continue;
                    }
                    float magnitude = 0.0F;
                    float duration = 0.0F;
                    RE::StatsMenuUtils::GetEffectDisplayInfo(item, effect, magnitude, duration);
                    const auto archetype = base->data.archetype.get();
                    const bool isDrug = archetype == Archetype::kStimpak;
                    const bool isHealth =
                        archetype == Archetype::kValueModifier && duration > 0.0F && (base->data.flags.underlying() & RECOVER) == 0 && base->data.primaryAV == health;
                    if (isDrug && duration <= 0.0F) {
                        continue;
                    }
                    const float elapsed = duration * 0.25F;
                    const float rest = magnitude * (duration - elapsed);
                    const float wanted = isDrug ? rest / duration * 0.01F : isHealth ? rest / most : 0.0F;
                    ++(isDrug ? drugs : isHealth ? shares : others);
                    const float gain = RE::UIUtils::GetEffectHPGain(item, effect, elapsed);
                    a_tally.check(BINDING, isNear(gain, wanted, 1e-4F * (std::max)(1.0F, std::abs(wanted))), [&] {
                        return std::format("{:08X} gives {}, not {}", item->GetFormID(), gain, wanted);
                    });
                }
            }
            a_tally.check(BINDING, isNear(RE::UIUtils::GetEffectHPGain(nullptr, nullptr, 0.0F), 0.0F), "no effect gives health");
            a_tally.check(BINDING, shares > 0 && drugs > 0 && others > 0, [&] {
                return std::format("the game's drugs have {} effects on health, {} stimpaks and {} others", shares, drugs, others);
            });
        }

        Step ownValues(Context& ctx)
        {
            Checks tally;
            judgeCuller(tally);
            judgePositionData(tally);
            judgeModRank(tally);
            judgeHealthShare(tally);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "own-values", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description =
                    "own bounds against an own box, an own mesh's positions, an own mod's rank by level, and the share of health the game's drugs give back are what the "
                    "bench works out",
            },
            ownValues);
    }
}
