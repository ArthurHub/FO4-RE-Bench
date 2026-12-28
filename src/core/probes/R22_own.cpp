// Round 22 (r22), rendering: what the engine calls only in the character editor, for a Stealth Boy or on a jump of the
// player, called on objects of the probe's own (a settler, a light), or on the water and the distant land and put back.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r22_own
{
    namespace
    {
        using d_common::className;
        using d_common::placeSettler;
        using d_common::removeSettler;
        using Why = std::optional<std::string>;
        using Terrain = RE::BGSTerrainManager;

        bool isNear(const float a_left, const float a_right)
        {
            return std::fabs(a_left - a_right) < 0.001F;
        }

        std::vector<RE::BSGeometry*> shapesOf(RE::NiAVObject* a_root)
        {
            std::vector<RE::BSGeometry*> found;
            if (a_root) {
                RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_shape) {
                    found.push_back(a_shape);
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
            return found;
        }

        std::vector<RE::BSLightingShaderProperty*> lightingOf(RE::NiAVObject* a_root)
        {
            std::vector<RE::BSLightingShaderProperty*> found;
            for (auto* shape : shapesOf(a_root)) {
                if (auto* property = shape->GetRuntimeData().properties[1].get(); className(property) == "BSLightingShaderProperty") {
                    found.push_back(static_cast<RE::BSLightingShaderProperty*>(property));
                }
            }
            return found;
        }

        // =========================================================================================================
        // own-looks: a settler's shaders and head

        Why darkness(Context& ctx, RE::NiAVObject& a_root)
        {
            const auto lit = lightingOf(&a_root);
            if (lit.empty()) {
                return "the settler has no lighting shader";
            }
            const float before = lit.front()->forcedDarkness;
            RE::BSShaderManager::RecursiveSetForcedDarkness(&a_root, 0.25F);
            const auto set = std::ranges::count_if(lit, [](const auto* a_property) {
                return isNear(a_property->forcedDarkness, 0.25F);
            });
            RE::BSShaderManager::RecursiveSetForcedDarkness(&a_root, before);
            ctx.note("RecursiveSetForcedDarkness", std::format("{} of {} shaders, {} before", set, lit.size(), before));
            return set == std::ssize(lit) && isNear(lit.front()->forcedDarkness, before) ? std::nullopt : Why("RecursiveSetForcedDarkness didn't reach every lighting shader");
        }

        Why refraction(Context& ctx, RE::NiAVObject& a_root)
        {
            const auto lit = lightingOf(&a_root);
            const auto count = [&](const float a_power) {
                return std::ranges::count_if(lit, [&](const auto* a_property) {
                    const auto* material = static_cast<const RE::BSLightingShaderMaterialBase*>(a_property->material);
                    return material && isNear(material->refractionPower, a_power);
                });
            };
            const auto before = count(0.375F);
            RE::BSLightingShaderProperty::SetRefractionRecurse(&a_root, true, 0.375F, false);
            const auto set = count(0.375F);
            RE::BSLightingShaderProperty::SetRefractionRecurse(&a_root, false, 0.0F, false);
            ctx.note("SetRefractionRecurse", std::format("{} -> {} of {} shaders have the strength", before, set, lit.size()));
            return before == 0 && set > 0 ? std::nullopt : Why("SetRefractionRecurse gave no shader its strength");
        }

        /**
         * HighlightHair marks the hair's and beard's shapes with a list of segments, which RemoveHairHighlight takes away.
         */
        Why highlight(Context& ctx, RE::Actor& a_actor, RE::NiAVObject& a_face)
        {
            const auto marks = [&] {
                std::uint32_t count = 0;
                for (const auto* shape : shapesOf(&a_face)) {
                    count += shape->GetExtraDataSize();
                }
                return count;
            };
            const auto before = marks();
            RE::BSFaceGenUtils::HighlightHair(&a_actor);
            const auto lit = marks();
            RE::BSFaceGenUtils::RemoveHairHighlight(&a_actor);
            const auto after = marks();
            ctx.note("extra data on the face: before / highlighted / after", std::format("{} / {} / {}", before, lit, after));
            return lit > before && after == before ? std::nullopt : Why("HighlightHair and RemoveHairHighlight don't mark and unmark the hair");
        }

        RE::BGSHeadPart* hairOf(const RE::TESNPC& a_npc)
        {
            for (auto* part : a_npc.GetHeadParts()) {
                if (part && part->type == RE::BGSHeadPart::HeadPartType::kHair) {
                    return part;
                }
            }
            return nullptr;
        }

        /**
         * Another hair of the same flags as a_hair, so that it fits the same head.
         */
        RE::BGSHeadPart* otherHair(const RE::BGSHeadPart& a_hair)
        {
            for (auto* part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                if (part && part != &a_hair && part->type == a_hair.type && part->flags == a_hair.flags && !std::string_view(part->model.c_str()).empty()) {
                    return part;
                }
            }
            return nullptr;
        }

        struct LooksRun
        {
            RE::ObjectRefHandle handle;
            RE::BGSHeadPart* hair = nullptr;
            RE::BGSHeadPart* other = nullptr;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
        };

        Step looks(Context& ctx)
        {
            auto& run = ctx.state<LooksRun>();
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor || !actor->GetNPC()) {
                return finish(Step::fail("the settler is gone"));
            }
            auto* root = actor->Get3D();
            auto* face = actor->GetFaceNodeSkinned();
            const auto isOnFace = [&](const RE::BGSHeadPart* a_part) {
                return face && face->GetObjectByName(a_part->formEditorID) != nullptr;
            };
            if (run.phase == 0) {
                run.hair = hairOf(*actor->GetNPC());
                if (!root || !face || (run.hair && !isOnFace(run.hair))) {
                    return ctx.step() < 300 ? Step::next() : finish(Step::fail("the settler's face didn't load"));
                }
                if (const auto why = d_common::firstOf({ darkness(ctx, *root), refraction(ctx, *root) })) {
                    return finish(Step::fail(*why));
                }
                run.other = run.hair ? otherHair(*run.hair) : nullptr;
                if (!run.other) {
                    return finish(Step::skip("the settler is bald, or no other hair fits it"));
                }
                if (const auto why = highlight(ctx, *actor, *face)) {
                    return finish(Step::fail(*why));
                }
                RE::BSFaceGenUtils::RemoveHeadPartOnActor(actor, run.hair);
                const bool off = !isOnFace(run.hair);
                RE::BSFaceGenUtils::AddHeadPartOnActor(actor, run.hair);
                const bool on = isOnFace(run.hair);
                ctx.note("the hair after RemoveHeadPartOnActor / AddHeadPartOnActor", std::format("{} / {}", off ? "off" : "on", on ? "on" : "off"));
                if (!off || !on) {
                    return finish(Step::fail("the hair doesn't leave the face and come back"));
                }
                RE::TaskQueueInterface::GetSingleton()->QueueReplaceHeadPart(actor->GetActorHandle(), run.hair, run.other);
                run.phase = 1;
                run.since = ctx.frame();
                return Step::next();
            }
            const auto waited = ctx.frame() - run.since;
            if (isOnFace(run.hair) || !isOnFace(run.other)) {
                return waited < 120 ? Step::next() : finish(Step::fail("QueueReplaceHeadPart didn't put the new hair in the old one's place"));
            }
            ctx.note("QueueReplaceHeadPart", std::format("{} for {} after {} frames", run.other->formEditorID.c_str(), run.hair->formEditorID.c_str(), waited));
            return finish(Step::pass("the settler's shaders and hair follow the calls"));
        }

        // =========================================================================================================
        // own-light: a flickering light of the probe's own

        struct LightRun
        {
            RE::ObjectRefHandle handle;
            RE::TESObjectLIGH* form = nullptr;
        };

        /**
         * Update moves a flickering light around its place by at most the record's amplitude, and dims it by the record's fade.
         */
        Step light(Context& ctx)
        {
            auto& run = ctx.state<LightRun>();
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            if (ctx.step() == 0) {
                for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectLIGH>()) {
                    const auto flags = form ? form->data.flags.underlying() : 0;
                    // flickers (8), can't be carried (2) and doesn't start off (0x20)
                    if ((flags & 0x2A) == 8 && form->data.flickerMovementAmplitude > 0.5F && form->data.radius >= 128) {
                        run.form = form;
                        break;
                    }
                }
                if (!run.form) {
                    return Step::skip("no light record flickers and moves");
                }
                auto place = RE::PlayerCharacter::GetSingleton()->data.location;
                place.z += 100.0F;
                run.handle = f4cf::game::placeInWorld(*run.form, place, 0.0F);
                if (!run.handle) {
                    return Step::fail("the light wasn't placed");
                }
                ctx.ownRef(run.handle.get()->GetFormID());
                return Step::next();
            }
            const auto reference = run.handle.get();
            auto* extra = reference && reference->extraList ? reference->extraList->GetByType<RE::ExtraLight>() : nullptr;
            if (!extra || !extra->lightData.light) {
                return ctx.step() < 240 ? Step::next() : finish(Step::skip("the placed light never lit"));
            }
            auto& own = extra->lightData.light;
            // a new light leaves its flicker phases unset: far off, they give no movement at all
            auto& phases = static_cast<RE::NiPointLight*>(own.get())->flickerPhases;
            ctx.note("the flicker phases it had", std::format("{} {} {}", phases[0], phases[1], phases[2]));
            std::ranges::fill(phases, 0.0F);
            run.form->Update(own, reference.get(), 0.01F);
            const std::array step{ phases[0], phases[1], phases[2] };
            ctx.note("the phases after one update", std::format("{} {} {}", step[0], step[1], step[2]));
            const bool advances = std::ranges::all_of(step, [](const float a_phase) {
                return a_phase > 0.0F && a_phase < 2.0F * std::numbers::pi_v<float>;
            });
            const auto before = own->local.translate;
            std::uint32_t moved = 0;
            float farthest = 0.0F;
            for (int i = 0; i < 20; ++i) {
                const auto was = own->local.translate;
                run.form->Update(own, reference.get(), 0.1F);
                const auto now = own->local.translate;
                moved += (now - was).Length() > 0.001F;
                farthest = std::max<float>(farthest, now.Length());
            }
            const float amplitude = run.form->data.flickerMovementAmplitude;
            ctx.note("20 updates: moved / farthest / the record's amplitude", std::format("{} / {} / {}", moved, farthest, amplitude));
            ctx.note("dimmer / the record's fade", std::format("{} / {}", own->dimmer, run.form->fade));
            own->local.translate = before;
            const bool isKept = std::ranges::all_of(phases, [](const float a_phase) {
                return a_phase >= 0.0F && a_phase <= 2.0F * std::numbers::pi_v<float>;
            });
            if (!advances || !isKept) {
                return finish(Step::fail("Update doesn't step the three flicker phases within 2 pi"));
            }
            const bool dims = own->dimmer >= 0.0F && own->dimmer <= run.form->fade * 1.01F + 0.001F;
            // each axis goes up to half the amplitude, by a wave of its own
            return finish(moved > 10 && farthest <= amplitude * 0.9F && dims ? Step::pass("the light flickers as its record says")
                                                                             : Step::fail("Update doesn't move and dim the light as its record says"));
        }

        // =========================================================================================================
        // own-water: the water system's switch, and what it says of each water in the scene

        Step water(Context& ctx)
        {
            auto* system = RE::TESWaterSystem::GetSingleton();
            const bool was = system->enabled;
            system->DisableWaterSystem(false, false);
            const bool off = !system->enabled;
            const bool wasOff = system->EnableWaterSystem();
            const bool on = system->enabled;
            const bool again = system->EnableWaterSystem();
            if (!was) {
                system->DisableWaterSystem(false, false);
            }
            ctx.note("enabled / after Disable / Enable says / after it / Enable again says", std::format("{} / {} / {} / {} / {}", was, !off, wasOff, on, again));
            if (!off || !wasOff || !on || again) {
                return Step::fail("DisableWaterSystem and EnableWaterSystem don't switch the system");
            }
            std::uint32_t judged = 0;
            std::uint32_t visible = 0;
            for (auto* shape : shapesOf(RE::Main::GetWorldRootNode())) {
                const auto* property = shape->GetRuntimeData().properties[1].get();
                if (!property || className(property) != "BSWaterShaderProperty" || className(shape->parent) != "BSMultiBoundNode") {
                    continue;
                }
                const auto* bound = static_cast<RE::BSMultiBoundNode*>(shape->parent)->multiBound.get();
                if (!bound || !bound->shape) {
                    continue;
                }
                const bool says = system->IsWaterObjectVisible(shape);
                ++judged;
                visible += says;
                if (says != (bound->shape->cullResult == RE::BSMultiBoundShape::BSMBCullResult::kVisible)) {
                    return Step::fail(std::format("IsWaterObjectVisible says {} of a water whose bound was culled as {}", says, std::to_underlying(bound->shape->cullResult)));
                }
            }
            ctx.note("waters / visible ones", std::format("{} / {}", judged, visible));
            if (!judged) {
                ctx.note("IsWaterObjectVisible", "not judged: no water with a bound of its own here");
            }
            return Step::pass("the switch works, and each water is as visible as its bound");
        }

        // =========================================================================================================
        // own-land: the distant land's blocks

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

        Why cullState(Context& ctx, Terrain& a_manager)
        {
            const auto active = a_manager.activeCullState;
            const auto saved = a_manager.savedCullState;
            a_manager.savedCullState = { true, false, true, false, true };
            a_manager.RestoreCullState();
            const auto& now = a_manager.activeCullState;
            const bool holds = now.cullRoot && !now.cullLand && now.cullTrees && !now.cullObjects && now.cullInstanced;
            const bool culled = Terrain::GetLandNode()->GetAppCulled();
            a_manager.savedCullState = active;
            a_manager.RestoreCullState();
            a_manager.savedCullState = saved;
            ctx.note("RestoreCullState: the state / the land's node culled", std::format("{} / {}", holds, culled));
            return holds && culled && Terrain::GetLandNode()->GetAppCulled() == (active.cullRoot || active.cullLand)
                       ? std::nullopt
                       : Why("RestoreCullState didn't put the saved state on the scene");
        }

        /**
         * Whether the block is its square's own: while that one isn't loaded, the manager answers with the one shown in its place,
         * which the square's Show leaves alone.
         */
        bool isOwnBlock(const RE::BGSTerrainChunk& a_block)
        {
            const auto* entry = a_block.node ? a_block.node->landEntry : nullptr;
            return entry && REL::RelocateMember<const RE::BGSTerrainChunk*>(entry, 0x20) == &a_block;
        }

        Why blocks(Context& ctx, RE::BGSTerrainChunk& a_block)
        {
            auto* land = a_block.land.get();
            if (!land || !a_block.node) {
                return "the block has no land or square";
            }
            const bool was = land->GetAppCulled();
            const auto pair = [&](const auto& a_hide, const auto& a_show) {
                a_hide();
                const bool hidden = land->GetAppCulled();
                a_show();
                return hidden && !land->GetAppCulled();
            };
            const bool own = pair(
                [&] {
                    a_block.Hide();
                },
                [&] {
                    a_block.Show();
                });
            const bool square = pair(
                [&] {
                    a_block.node->Show(false);
                },
                [&] {
                    a_block.node->Show(true);
                });
            if (was) {
                a_block.Hide();
            }
            const bool isOwn = isOwnBlock(a_block);
            ctx.note("hidden and shown again by the block / by its square",
                std::format("{} / {}, it was {}",
                    own,
                    isOwn ? (square ? "true" : "false") : "not judged: the square shows another block in its own one's place",
                    was ? "hidden" : "shown"));
            return own && (square || !isOwn) ? std::nullopt : Why("Hide and Show of a block or its square don't cull its land and show it");
        }

        struct LandRun
        {
            std::uint32_t since = 0;
            bool isSquareJudged = false;
        };

        Step land(Context& ctx)
        {
            auto& run = ctx.state<LandRun>();
            auto* manager = terrainHere();
            if (!manager) {
                return Step::skip("this worldspace has no distant land");
            }
            const auto place = RE::PlayerCharacter::GetSingleton()->data.location;
            auto* block = manager->GetChunkForPoint(place, true);
            if (ctx.step() == 0) {
                if (!block) {
                    return Step::skip("no block of distant land is loaded here");
                }
                if (const auto why = d_common::firstOf({ cullState(ctx, *manager), blocks(ctx, *block) })) {
                    return Step::fail(*why);
                }
                run.isSquareJudged = isOwnBlock(*block);
                manager->UnloadAll(true, false);
                const bool gone = !manager->GetChunkForPoint(place, true);
                ctx.note("UnloadAll", gone ? "no block is loaded" : "a block is loaded still");
                if (!gone) {
                    return Step::fail("UnloadAll left the block here loaded");
                }
                // what the manager was told when the player came here: load all around it at once
                manager->Update(place, 2U, false);
                run.since = ctx.frame();
                return Step::next();
            }
            const auto waited = ctx.frame() - run.since;
            if (!block) {
                return waited < 600 ? Step::next() : Step::fail("the distant land didn't come back after UnloadAll");
            }
            if (!run.isSquareJudged) {
                if (!isOwnBlock(*block)) {
                    return waited < 600 ? Step::next() : Step::skip("the square's own block didn't load: its Show isn't judged");
                }
                run.isSquareJudged = true;
                if (const auto why = blocks(ctx, *block)) {
                    return Step::fail(*why);
                }
            }
            ctx.note("the block came back after", std::format("{} frames", waited));
            return Step::pass("the blocks hide, show, unload and load again");
        }
    }

    REBENCH_PROBE("R22", "own-looks", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 450,
            .description = "a settler of the probe's own: RecursiveSetForcedDarkness, SetRefractionRecurse, HighlightHair and RemoveHairHighlight, RemoveHeadPartOnActor and "
                           "AddHeadPartOnActor, QueueReplaceHeadPart, each seen on its shapes",
        },
        looks);

    REBENCH_PROBE("R22", "own-light", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 260,
            .description = "TESObjectLIGH::Update on a flickering light of the probe's own: it moves within the record's amplitude",
        },
        light);

    REBENCH_PROBE("R22", "own-water", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "DisableWaterSystem and EnableWaterSystem in one step; IsWaterObjectVisible against each water's bound",
        },
        water);

    REBENCH_PROBE("R22", "own-land", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 700,
            .description = "BGSTerrainManager::RestoreCullState and UnloadAll, BGSTerrainChunk::Hide and Show, BGSTerrainNode::Show, on the land's nodes; the land loads again",
        },
        land);
}
