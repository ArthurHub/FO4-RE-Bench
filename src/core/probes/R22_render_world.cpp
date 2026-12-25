// Round 22 (r22), rendering: the distant land, the water, the sky, the sun and the rain, read through the new bindings
// at the player's place and compared with the cell, the lists and the setters. What a probe changes it puts back in the
// same step, before a frame is drawn.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r22_render_world
{
    namespace
    {
        using d_common::className;
        using Terrain = RE::BGSTerrainManager;

        /**
         * Collects what is wrong; a probe fails with all of it.
         */
        struct Findings
        {
            std::string wrong;

            void check(const bool a_holds, const std::string_view a_what)
            {
                if (!a_holds && wrong.size() < 2000) {
                    wrong += std::format("{}{}", wrong.empty() ? "" : "; ", a_what);
                }
            }

            [[nodiscard]] Step answer(std::string a_pass) const
            {
                return wrong.empty() ? Step::pass(std::move(a_pass)) : Step::fail(wrong);
            }
        };

        bool isNear(const float a_left, const float a_right, const float a_tolerance = 0.001F)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        /**
         * The manager whose distant land the player's worldspace shows: its own, or a parent's.
         */
        Terrain* terrainHere()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            for (const auto* world = cell ? cell->worldSpace : nullptr; world; world = world->parentWorld) {
                if (world->terrainManager && world->terrainManager->rootNode) {
                    return world->terrainManager;
                }
            }
            return nullptr;
        }

        /**
         * The square of one level at a place: as wide as the level, around the place's cell, and its scene nodes.
         */
        void square(Context& ctx, Findings& a_findings, Terrain& a_manager, const RE::NiPoint3& a_place, const std::uint32_t a_level)
        {
            const auto* found = a_manager.rootNode->GetNodeForPoint(a_place, a_level);
            if (!found) {
                ctx.note(std::format("square {}", a_level), "none");
                return;
            }
            const auto x = static_cast<std::int32_t>(std::floor(a_place.x / 4096.0F));
            const auto y = static_cast<std::int32_t>(std::floor(a_place.y / 4096.0F));
            const auto width = static_cast<std::int32_t>(found->GetLevel());
            ctx.note(std::format("square {}", a_level), std::format("{} cells from {} {}", width, found->cellX, found->cellY));
            a_findings.check(found->manager == &a_manager, "a square names another manager");
            a_findings.check(x >= found->cellX && x < found->cellX + width && y >= found->cellY && y < found->cellY + width,
                std::format("cell {} {} isn't in its square of level {}", x, y, a_level));
            const auto* land = Terrain::GetLODLandRootForLevel(a_level);
            const auto* objects = Terrain::GetLODObjectRootForLevel(a_level);
            a_findings.check(land != nullptr, std::format("level {} has no land node", a_level));
            a_findings.check(!land || land->parent == Terrain::GetLandNode(), "a level's land isn't under the land's node");
            a_findings.check(!objects || objects->parent == Terrain::GetObjectsNode(), "a level's objects aren't under the objects' node");
        }

        /**
         * Hide culls the nodes of the land and the objects, and Show gives each what the active cull state says.
         */
        void hide(Context& ctx, Findings& a_findings, const Terrain& a_manager)
        {
            const std::array nodes{ Terrain::GetLandNode(), Terrain::GetObjectsNode(), Terrain::GetTreesNode(), Terrain::GetWaterNode() };
            std::string names;
            for (std::size_t i = 0; i < nodes.size(); ++i) {
                const auto name = className(nodes[i]);
                names += name + " ";
                a_findings.check(name.ends_with("Node"), std::format("scene node {} of the distant land is a {}", i, name));
            }
            ctx.note("scene nodes: land, objects, trees, water", names);
            if (!a_findings.wrong.empty()) {
                return;
            }
            Terrain::Hide();
            const bool hidden = nodes[0]->GetAppCulled() && nodes[1]->GetAppCulled();
            Terrain::Show();
            const auto& state = a_manager.activeCullState;
            ctx.note("the active cull state: root land trees objects instanced",
                std::format("{} {} {} {} {}", state.cullRoot, state.cullLand, state.cullTrees, state.cullObjects, state.cullInstanced));
            a_findings.check(hidden, "Hide left the distant land or the distant objects shown");
            a_findings.check(nodes[0]->GetAppCulled() == (state.cullRoot || state.cullLand) && nodes[1]->GetAppCulled() == (state.cullRoot || state.cullObjects),
                "Show didn't give the land and the objects what the cull state says");
        }

        Step terrain(Context& ctx)
        {
            auto* manager = terrainHere();
            if (!manager) {
                return Step::skip("this worldspace has no distant land");
            }
            Findings findings;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player->GetParentCell();
            const auto place = player->data.location;
            auto* root = manager->rootNode;
            ctx.note("root: level / cell / the manager's level", std::format("{} / {} {} / {}", root->GetLevel(), root->cellX, root->cellY, manager->rootLevel));
            findings.check(root->manager == manager, "the root names another manager");
            findings.check(isNear(root->GetRangeSq(place), 0.0F), "the player isn't in the root's square");
            findings.check(root->GetRangeSq({ place.x + 1.0e7F, place.y, place.z }) > 1.0e10F, "a place far away is in the root's square");
            for (const std::uint32_t level : { 4U, 8U, 16U, 32U }) {
                square(ctx, findings, *manager, place, level);
            }
            findings.check(!Terrain::GetLODLandRootForLevel(5) && !Terrain::GetLODObjectRootForLevel(5), "level 5 has a scene node");

            auto* block = manager->GetChunkForPoint(place, true);
            findings.check(block == root->GetChunkForPoint(place, true), "the manager's block isn't its root's");
            if (block) {
                const auto texture = className(block->GetTexture(0));
                ctx.note("block: loaded / attached / texture", std::format("{} / {} / {}", block->loaded, block->attached, texture));
                findings.check(block->loaded && block->node && block->node->manager == manager, "the block isn't a loaded one of this land");
                findings.check(texture == "no object" || texture.ends_with("Texture"), "the land's texture is a " + texture);
            } else {
                ctx.note("block", "none loaded at the player's place");
            }
            const auto* world = Terrain::GetLODWorld(cell);
            ctx.note("the cell's distant land", world ? std::format("{:08X}", world->GetFormID()) : "none");
            findings.check(world && className(world) == "TESWorldSpace", "the cell's distant land has no worldspace");
            hide(ctx, findings, *manager);
            return findings.answer("the player's squares and blocks are the land's own");
        }

        /**
         * A list of the water system by the class of its first entries; one without RTTI can't be named.
         */
        template <class List>
        void waterList(Context& ctx, Findings& a_findings, const List& a_list, const std::string& a_class)
        {
            const auto count = a_list.size();
            const auto name = count ? className(a_list[0].get()) : "empty";
            ctx.note(a_class, std::format("{}, the first {}", count, name));
            a_findings.check(count < 100000, a_class + "s: no list");
            a_findings.check(name == "empty" || name == "?" || name == a_class, std::format("a {} is a {}", a_class, name));
        }

        void water(Context& ctx, Findings& a_findings)
        {
            auto& system = *RE::TESWaterSystem::GetSingleton();
            waterList(ctx, a_findings, system.waterObjects, "TESWaterObject");
            waterList(ctx, a_findings, system.waterReflections, "TESWaterReflections");
            waterList(ctx, a_findings, system.waterNormals, "TESWaterNormals");
            waterList(ctx, a_findings, system.waterDisplacements, "TESWaterDisplacement");
            const auto root = className(system.root.get());
            const auto height = system.underwaterHeight;
            const auto under = system.underwater;
            ctx.note("water: on / underwater / height / most reflections",
                std::format("{} / {} / {} / {} {}", system.enabled, under, height, system.maxExteriorReflections, system.maxInteriorReflections));
            a_findings.check(root == "no object" || root.ends_with("Node"), "the water's root is a " + root);
            a_findings.check(system.maxExteriorReflections < 64 && system.maxInteriorReflections < 64, "the most reflections aren't small numbers");
            system.SetUnderwaterVariables(!under, 1234.0F);
            const bool set = system.underwater != under && isNear(system.underwaterHeight, 1234.0F);
            system.SetUnderwaterVariables(under, height);
            system.underwaterHeight = height;
            a_findings.check(set && system.underwater == under, "SetUnderwaterVariables doesn't set underwater and underwaterHeight");
        }

        void sky(Context& ctx, Findings& a_findings)
        {
            auto& here = *RE::Sky::GetSingleton();
            if (here.currentWeather) {
                const auto lasts = here.GetCurrentWeatherDuration();
                const auto over = here.GetCurrentWeatherTimeElapsed();
                ctx.note("weather: lasts / over, in hours", std::format("{} / {}", lasts, over));
                a_findings.check(std::isfinite(lasts) && lasts >= 0.0F && std::isfinite(over), "the weather's length is no time");
            }
            const auto found = className(here.FindWeatherOfType(1));
            ctx.note("a pleasant weather", found);
            a_findings.check(found == "no object" || found == "TESWeather", "FindWeatherOfType gives a " + found);
            const auto sun = RE::Sun::GetPosition();
            const auto disc = RE::Sun::GetDiscColor();
            ctx.note("sun: place / colour", std::format("{:.1f} {:.1f} {:.1f} / {:.2f} {:.2f} {:.2f} {:.2f}", sun.x, sun.y, sun.z, disc.r, disc.g, disc.b, disc.a));
            a_findings.check(std::isfinite(sun.x) && std::isfinite(sun.y) && std::isfinite(sun.z), "the sun's place is no place");
            a_findings.check(disc.r >= 0.0F && disc.r <= 16.0F && disc.a >= 0.0F && disc.a <= 1.01F, "the sun's colour is no colour");
        }

        void rain(Context& ctx, Findings& a_findings)
        {
            auto& enabled = RE::Precipitation::GetOcclusionEnabled();
            const bool was = enabled;
            RE::Precipitation::ToggleRainOcclusion();
            const bool flipped = enabled != was;
            RE::Precipitation::ToggleRainOcclusion();
            const auto direction = RE::Precipitation::GetOcclusionDirection();
            ctx.note("rain: map on / box / direction",
                std::format("{} / {} / {:.2f} {:.2f} {:.2f}", was, RE::Precipitation::GetOcclusionBoxSize(), direction.x, direction.y, direction.z));
            a_findings.check(flipped && enabled == was, "ToggleRainOcclusion doesn't flip GetOcclusionEnabled and back");
            a_findings.check(RE::Precipitation::GetOcclusionBoxSize() > 0.0F, "the rain's box has no size");
        }

        Step waterAndSky(Context& ctx)
        {
            Findings findings;
            water(ctx, findings);
            sky(ctx, findings);
            rain(ctx, findings);
            return findings.answer("the water's lists, the sky's times, the sun and the rain's switch hold");
        }

        /**
         * GetNoiseTextureName of every water type: the path the record itself has for 0, 1 and 2.
         */
        Step waterForms(Context& ctx)
        {
            Findings findings;
            std::uint32_t read = 0;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESWaterForm>()) {
                if (!form || read >= 200) {
                    continue;
                }
                ++read;
                const std::array textures{ form->noiseTexture0.textureName.c_str(), form->noiseTexture1.textureName.c_str(), form->noiseTexture2.textureName.c_str() };
                for (std::uint32_t i = 0; i < textures.size(); ++i) {
                    const auto* name = form->GetNoiseTextureName(i);
                    const std::string_view given = name ? name : "";
                    const std::string_view own = textures[i] ? textures[i] : "";
                    findings.check(given == own, std::format("{:08X}'s noise {} is '{}', not '{}'", form->GetFormID(), i, given, own));
                    if (read == 1) {
                        ctx.note(std::format("noise {}", i), std::string(given));
                    }
                }
            }
            return read ? findings.answer(std::format("{} water types name their noise textures", read)) : Step::fail("the data has no water type");
        }
    }

    REBENCH_PROBE("R22", "render-terrain", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .description = "the distant land's squares and blocks at the player's place, its scene nodes by level, Hide (put back in the same step)",
        },
        terrain);

    REBENCH_PROBE("R22", "render-water-sky", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "the water system's lists and underwater state, the weather's times, the sun's globals and the rain's switch, each put back",
        },
        waterAndSky);

    REBENCH_PROBE("R22", "render-water-forms", Safety::Safe,
        {
            .kind = Kind::Call,
            .description = "TESWaterForm::GetNoiseTextureName of every water type against the record's own three textures",
        },
        waterForms);
}
