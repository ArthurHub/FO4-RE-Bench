// Calls that file something of the bench's own where it belongs, or work out values from it: lights, a decal, a landscape's textures, a wire,
// an animation's event, a graph's visitor and a script's task.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "RE/Bethesda/BGSDecalManager.h"
#include "RE/Bethesda/BGSTextureSet.h"
#include "RE/Bethesda/BSAnimGraphVisit.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSProceduralGeometry.h"
#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"
#include "RE/Bethesda/BSShaderMaterial.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BShkbAnimationGraph.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/Utilities.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
        // ---- what a scene files

        bool sayYes(void*)
        {
            return true;
        }

        bool sayNo(void*)
        {
            return false;
        }

        /**
         * Lights of three kinds and one more around the same light as the first: each goes to its kind's list, and the last to none.
         */
        void judgeQueuedLights(Checks& a_tally)
        {
            constexpr std::size_t HAS_SHADOW = 3;
            constexpr std::size_t SPECIAL = 0x171;
            constexpr std::size_t ENGINE_LIGHT = 0xB8;
            constexpr std::size_t NODE_FLAGS = 0x108;
            std::array<std::uintptr_t, 0x20> with{};
            std::array<std::uintptr_t, 0x20> without{};
            with[HAS_SHADOW] = reinterpret_cast<std::uintptr_t>(&sayYes);
            without[HAS_SHADOW] = reinterpret_cast<std::uintptr_t>(&sayNo);
            // hidden lights, which light nothing: the scene doesn't look for the objects near them
            std::array<std::array<std::uintptr_t, 0x40>, 3> engineLights{};
            std::array<Blank<RE::BSShadowLight>, 4> own;
            for (std::size_t i = 0; i < own.size(); ++i) {
                auto& engineLight = engineLights[i % engineLights.size()];
                at<std::uint64_t>(engineLight.data(), NODE_FLAGS) = 1;
                at<const void*>(&*own[i], 0) = i == 1 ? with.data() : without.data();
                at<void*>(&*own[i], ENGINE_LIGHT) = engineLight.data();
                own[i]->refCount = 1;
            }
            at<bool>(&*own[2], SPECIAL) = true;
            Blank<RE::ShadowSceneNode> scene;
            for (auto& light : own) {
                scene->AddQueuedLight(&*light);
            }
            const std::array lists{ &scene->nonShadowLights, &scene->shadowLights, &scene->specialLights };
            for (std::size_t i = 0; i < lists.size(); ++i) {
                a_tally.check("ShadowSceneNode::AddQueuedLight", lists[i]->size() == 1 && (*lists[i])[0].get() == &*own[i] && own[i]->refCount == 2, [&] {
                    return std::format("list {} has {} lights, the light {} references", i, lists[i]->size(), own[i]->refCount);
                });
            }
            a_tally.check("ShadowSceneNode::AddQueuedLight", own[3]->refCount == 1, "a second one around the same light is held");
            for (auto* list : lists) {
                list->clear();
                list->shrink_to_fit();
            }
        }

        /**
         * Two decals and none: the scene lists the two in their order and holds each.
         */
        void judgeDecals(Checks& a_tally)
        {
            using Decal = RE::BSDeferredDecal::BSDFDecal;
            std::array<Blank<Decal>, 2> own;
            for (auto& decal : own) {
                decal->refCount = 1;
            }
            Blank<RE::ShadowSceneNode> scene;
            scene->AddDecal(&*own[0]);
            scene->AddDecal(nullptr);
            scene->AddDecal(&*own[1]);
            const auto& decals = scene->decals;
            const bool holds = decals.size() == own.size() && decals[0].get() == &*own[0] && decals[1].get() == &*own[1] && own[0]->refCount == 2 && own[1]->refCount == 2;
            a_tally.check("ShadowSceneNode::AddDecal", holds && at<std::uint32_t>(&scene->decalLock, 0) == 0, [&] {
                return std::format("{} decals, {} and {} references", decals.size(), own[0]->refCount, own[1]->refCount);
            });
            scene->decals.clear();
            scene->decals.shrink_to_fit();
        }

        // ---- the textures of a landscape

        struct Asked
        {
            std::uint32_t index;
            bool colors;
        };

        std::vector<Asked> t_asked;
        std::array<RE::NiPointer<RE::NiObject>, 3> t_given;

        /**
         * A texture set that gives its three textures: the colors at 0, the normals at 1 and the smoothness at 7.
         */
        void giveTexture(void*, const std::uint32_t a_index, RE::NiPointer<RE::NiObject>* a_to, const bool a_colors)
        {
            t_asked.push_back({ a_index, a_colors });
            *a_to = t_given[a_index == 0 ? 0 : a_index == 1 ? 1 : 2];
        }

        /**
         * Layers 1 to 3 of an own landscape: each gets the set's textures and the data's values, of which a -1 leaves what is there. The
         * number of layers goes up with them, and down to those before a layer that loses its textures.
         */
        void judgeLandscape(Checks& a_tally)
        {
            constexpr auto BINDING = "BSLightingShaderProperty::SetLandscapeTextureSet";
            constexpr std::size_t SET_TEXTURE = 0x158 / 8 + (REL::Module::IsVR() ? 2 : 0);
            constexpr float KEPT = 9.0F;
            std::array<std::uintptr_t, 0x40> table{};
            table[SET_TEXTURE] = reinterpret_cast<std::uintptr_t>(&giveTexture);
            std::array<std::uintptr_t, 0x20> set{ reinterpret_cast<std::uintptr_t>(table.data()) };
            for (auto& texture : t_given) {
                texture.reset(new RE::NiNode(0));
            }
            Blank<RE::BSLightingShaderMaterialLandscape> material;
            Blank<RE::BSLightingShaderProperty> property;
            Blank<RE::BSShaderData> data;
            at<void*>(&*property, 0x58) = &*material;
            material->wetnessMetalness[1] = KEPT;
            for (const std::uint32_t layer : { 1U, 2U, 3U }) {
                const auto base = static_cast<float>(layer) * 10.0F;
                data->wetnessControl_SpecScale_ShaderDataEntry = base + 1.0F;
                data->wetnessControl_SpecPowerScale_ShaderDataEntry = base + 2.0F;
                data->wetnessControl_SpecMin_ShaderDataEntry = base + 3.0F;
                data->wetnessControl_EnvMapScale_ShaderDataEntry = base + 4.0F;
                data->wetnessControl_FresnelPower_ShaderDataEntry = base + 5.0F;
                data->wetnessControl_Metalness_ShaderDataEntry = layer == 2 ? -1.0F : base + 6.0F;
                t_asked.clear();
                property->SetLandscapeTextureSet(layer, reinterpret_cast<RE::BSTextureSet*>(set.data()), *data);
                const auto i = layer - 1;
                const bool textures = static_cast<const void*>(material->landscapeDiffuseTextures[i].get()) == t_given[0].get() &&
                                      static_cast<const void*>(material->landscapeNormalTextures[i].get()) == t_given[1].get() &&
                                      static_cast<const void*>(material->landscapeSmoothSpecTextures[i].get()) == t_given[2].get();
                const bool asked =
                    t_asked.size() == 3 && t_asked[0].index == 0 && t_asked[0].colors && t_asked[1].index == 1 && !t_asked[1].colors && t_asked[2].index == 7 && !t_asked[2].colors;
                const std::array values{ material->wetnessSpecScale[i],
                    material->wetnessSpecPowerScale[i],
                    material->wetnessSpecMin[i],
                    material->wetnessEnvMapScale[i],
                    material->wetnessFresnelPower[i],
                    material->wetnessMetalness[i] };
                const std::array wanted{ base + 1.0F, base + 2.0F, base + 3.0F, base + 4.0F, base + 5.0F, layer == 2 ? KEPT : base + 6.0F };
                a_tally.check(BINDING, textures && asked && sameNumbers(values, wanted) && material->landscapeTextureCount == layer, [&] {
                    return std::format("layer {}: the textures {}, asked as they should be {}, the values {}, not {}, {} layers",
                        layer,
                        textures,
                        asked,
                        numbers(values),
                        numbers(wanted),
                        material->landscapeTextureCount);
                });
            }
            property->SetLandscapeTextureSet(4, reinterpret_cast<RE::BSTextureSet*>(set.data()), *data);
            a_tally.check(BINDING, t_asked.size() == 3 && material->landscapeTextureCount == 3, "a layer that isn't there takes textures");
            property->SetLandscapeTextureSet(2, nullptr, *data);
            a_tally.check(BINDING, !material->landscapeDiffuseTextures[1] && !material->landscapeNormalTextures[1] && material->landscapeTextureCount == 1, [&] {
                return std::format("without a set, layer 2 keeps its textures or {} layers count", material->landscapeTextureCount);
            });
            for (auto* textures : { &material->landscapeDiffuseTextures, &material->landscapeNormalTextures, &material->landscapeSmoothSpecTextures }) {
                for (auto& texture : *textures) {
                    texture.reset();
                }
            }
            t_given = {};
            t_asked = {};
        }

        // ---- a wire

        /**
         * An own wire: its base's values, and the reference's own ends, thickness, slack and loose end. When the base stretches its texture by
         * length, a wire without slack repeats it twice for each unit of its length. Another base leaves everything.
         */
        void judgeWire(Checks& a_tally)
        {
            constexpr auto BINDING = "TESObjectREFR::GetSplineGenerationParams";
            constexpr float UNTOUCHED = -77.0F;
            constexpr float LENGTH = 100.0F;
            Blank<RE::BGSBendableSpline> base;
            base->formType = RE::ENUM_FORM_ID::kBNDS;
            base->data.numTiles = 3.0F;
            base->data.numSlices = 7;
            base->data.color = RE::NiColor(0.25F, 0.5F, 0.75F);
            base->data.windSensibility = 11.0F;
            base->data.flexibility = 13.0F;
            auto* extra = r38::makeExtra<RE::ExtraBendableSplineParams>();
            extra->data.slack = 0.125F;
            extra->data.thickness = 5.0F;
            extra->data.halfExtents = RE::NiPoint3(30.0F, 40.0F, 0.0F);
            extra->data.endDetached = true;
            auto* list = new RE::ExtraDataList;
            list->AddExtra(extra);
            Blank<RE::TESObjectREFR> wire;
            wire->data.objectReference = &*base;
            at<RE::ExtraDataList*>(&*wire, 0x100) = list;
            const auto ask = [&] {
                RE::BSProceduralGeometry::BendableSpline::GenerationParams params;
                params.thickness = params.slack = params.numTiles = UNTOUCHED;
                wire->GetSplineGenerationParams(params);
                return params;
            };

            const auto plain = ask();
            const std::array values{ plain.start.x,
                plain.start.y,
                plain.start.z,
                plain.end.x,
                plain.end.y,
                plain.end.z,
                plain.thickness,
                plain.slack,
                plain.flexibility,
                plain.windSensibility,
                plain.numTiles,
                plain.color.r,
                plain.color.g,
                plain.color.b };
            const std::array wanted{ -30.0F, -40.0F, 0.0F, 30.0F, 40.0F, 0.0F, 5.0F, 0.125F, 13.0F, 11.0F, 3.0F, 0.25F, 0.5F, 0.75F };
            a_tally.check(BINDING, sameNumbers(values, wanted) && plain.slices == 7 && plain.endDetached, [&] {
                return std::format("the values are {}, not {}; {} slices, loose {}", numbers(values), numbers(wanted), plain.slices, plain.endDetached);
            });
            base->data.flags = 1;
            extra->data.slack = 0.0F;
            const auto tiles = ask().numTiles;
            const auto wantedTiles = 3.0F * 2.0F * LENGTH;
            a_tally.check(BINDING, isNear(tiles, wantedTiles, 0.01F * wantedTiles), [&] {
                return std::format("{} units of length repeat the texture {} times, not {}", LENGTH, tiles, wantedTiles);
            });
            base->formType = RE::ENUM_FORM_ID::kMISC;
            const auto other = ask();
            a_tally.check(BINDING,
                isNear(other.thickness, UNTOUCHED) && isNear(other.slack, UNTOUCHED) && isNear(other.numTiles, UNTOUCHED),
                "a reference to something else is taken for a wire");
            at<RE::ExtraDataList*>(&*wire, 0x100) = nullptr;
            r38::destroyList(list);
        }

        // ---- an event of the clips that play

        /**
         * An event of an animation, by its name's text and its time.
         */
        struct OwnEvent
        {
            RE::BSFixedString name;
            float time = 0.0F;
            bool beforeEnd = false;
        };

        static_assert(sizeof(OwnEvent) == 0x10);

        struct OwnClip
        {
            std::array<std::uint32_t, 3> start{};
            float startTime = 0.0F;
            std::uint8_t events = 0;
            OwnEvent event;
        };

        static_assert(offsetof(OwnClip, startTime) == 0xC && offsetof(OwnClip, event) == 0x18);

        struct OwnAnimation
        {
            std::array<std::uint64_t, 6> start{};
            float duration = 0.0F;
            std::uint8_t events = 0;
            OwnEvent event;
        };

        static_assert(offsetof(OwnAnimation, duration) == 0x30 && offsetof(OwnAnimation, event) == 0x38);

        struct OwnPlayback
        {
            const OwnClip* clip = nullptr;
            const OwnAnimation* animation = nullptr;
            float speed = 1.0F;
            float weight = 0.0F;
            float now = 0.0F;
            float rest = 0.0F;
        };

        static_assert(sizeof(OwnPlayback) == 0x20);

        /**
         * One clip with an event of its own and one of its animation, at several speeds, and two clips: the earliest counts. The times are
         * those of the clip as it plays, and one that plays backwards starts at its end.
         */
        void judgeEventTimes(Checks& a_tally)
        {
            constexpr auto BINDING = "AnimationSystemUtils::GetTimesForClipDataFromEvent";
            constexpr float NONE = -77.0F;
            const RE::BSFixedString step("REBenchStep");
            const RE::BSFixedString other("REBenchOther");
            OwnClip clip{ .startTime = 1.0F, .events = 1, .event = { step, 3.0F, true } };
            const OwnClip empty{ .startTime = 1.0F };
            const OwnAnimation animation{ .duration = 10.0F, .events = 1, .event = { step, 6.0F } };
            const OwnAnimation silent{ .duration = 10.0F };

            struct Case
            {
                std::vector<OwnPlayback> clips;
                const RE::BSFixedString& event;
                bool fromNow;
                bool found;
                float time;
                float now;
            };

            // the clip's event is 3 seconds before the end of 10: at 7
            for (const auto& one : {
                     Case{ { { &clip, &silent, 1.0F, 0.0F, 2.0F } }, step, false, true, 7.0F, 2.0F },
                     Case{ { { &clip, &silent, 1.0F, 0.0F, 2.0F } }, step, true, true, 5.0F, 2.0F },
                     Case{ { { &clip, &animation, 1.0F, 0.0F, 2.0F } }, step, false, true, 6.0F, 2.0F },
                     Case{ { { &empty, &animation, 2.0F, 0.0F, 1.0F } }, step, false, true, 3.0F, 1.0F },
                     Case{ { { &empty, &animation, -2.0F, 0.0F, 1.0F } }, step, false, true, 1.5F, 1.0F },
                     Case{ { { &clip, &silent, 1.0F, 0.0F, 2.0F }, { &empty, &animation, 3.0F, 0.0F, 0.5F } }, step, false, true, 2.0F, 0.5F },
                     Case{ { { &clip, &animation, 1.0F, 0.0F, 2.0F } }, other, false, false, NONE, NONE },
                     Case{ { { nullptr, &animation, 1.0F, 0.0F, 2.0F } }, step, false, false, NONE, NONE },
                 }) {
                RE::BSScrapArray<OwnPlayback> clips;
                for (const auto& playback : one.clips) {
                    clips.push_back(playback);
                }
                float time = NONE;
                float now = NONE;
                const bool found = RE::AnimationSystemUtils::GetTimesForClipDataFromEvent(reinterpret_cast<RE::BSScrapArray<RE::AnimationSystemUtils::UtilsClipData>&>(clips),
                    one.event,
                    time,
                    now,
                    one.fromNow);
                a_tally.check(BINDING, found == one.found && isNear(time, one.time) && isNear(now, one.now), [&] {
                    return std::format("{} clips at speed {}, from now {}: found {}, at {}, not {}, now {}, not {}",
                        one.clips.size(),
                        one.clips[0].speed,
                        one.fromNow,
                        found,
                        time,
                        one.time,
                        now,
                        one.now);
                });
            }
        }

        // ---- a graph's visitor and a script's task

        struct OwnVisitor
        {
            const std::uintptr_t* vtable = nullptr;
            const void* character = nullptr;
            const void* visited = nullptr;
            std::uint32_t visits = 0;
        };

        void visit(OwnVisitor* a_visitor, const void* a_node)
        {
            a_visitor->visited = a_node;
            ++a_visitor->visits;
        }

        /**
         * An own graph hands a visitor its character and the root of its nodes: the walk from there is the visitor's.
         */
        void judgeVisit(Checks& a_tally)
        {
            constexpr std::size_t TRAVERSE = 1;
            std::array<std::uintptr_t, 8> table{};
            table[TRAVERSE] = reinterpret_cast<std::uintptr_t>(&visit);
            OwnVisitor visitor{ .vtable = table.data() };
            std::array<std::uintptr_t, 4> root{};
            Blank<RE::BShkbAnimationGraph> graph;
            at<const void*>(&*graph, 0x378) = root.data();
            graph->VisitGraph(reinterpret_cast<RE::BSAnimGraphVisit::BShkbVisitor&>(visitor));
            a_tally.check("BShkbAnimationGraph::VisitGraph", visitor.visits == 1 && visitor.visited == root.data() && visitor.character == &at<std::byte>(&*graph, 0x1C8), [&] {
                return std::format("{} visits, of the root {}, for the graph's character {}",
                    visitor.visits,
                    visitor.visited == root.data(),
                    visitor.character == &at<std::byte>(&*graph, 0x1C8));
            });
        }

        /**
         * Two tasks on an own script machine: they are on its list in their order, and its lock is free again.
         */
        void judgeTasks(Checks& a_tally)
        {
            using Machine = RE::BSScript::Internal::VirtualMachine;
            using Tasklet = RE::BSScript::Internal::CodeTasklet;
            const auto memory = std::make_unique<std::array<std::uint64_t, sizeof(Machine) / sizeof(std::uint64_t) + 1>>();
            auto& machine = *reinterpret_cast<Machine*>(memory->data());
            std::array<std::uint64_t, 2> tasks{};
            auto* first = reinterpret_cast<Tasklet*>(&tasks[0]);
            auto* second = reinterpret_cast<Tasklet*>(&tasks[1]);
            machine.PushTask(first);
            machine.PushTask(second);
            const auto& list = machine.vmTasks;
            a_tally.check("BSScript::Internal::VirtualMachine::PushTask",
                list.size() == 2 && list[0] == first && list[1] == second && at<std::uint64_t>(&machine.funcQueueLock, 0) == 0,
                [&] {
                    return std::format("{} tasks are on the list", list.size());
                });
            machine.vmTasks.clear();
            machine.vmTasks.shrink_to_fit();
        }

        Step ownParts(Context& ctx)
        {
            Checks tally;
            judgeQueuedLights(tally);
            judgeDecals(tally);
            judgeLandscape(tally);
            judgeWire(tally);
            judgeEventTimes(tally);
            judgeVisit(tally);
            judgeTasks(tally);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "own-parts", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "an own scene's lights and decals, a landscape's textures, a wire, an event's time, a graph's visitor and a script's tasks",
            },
            ownParts);
    }
}
