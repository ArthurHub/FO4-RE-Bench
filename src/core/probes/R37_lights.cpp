// Round 37: which lights an object is lit by. The engine's own calls that fill an object's list, the changes the visibility's job threads
// note and one thread makes, and a lit object of the world whose list the probe empties, fills and gives back.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BGSDecalManager.h"
#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSPrecomputedVisibility.h"
#include "RE/Bethesda/DrawWorld.h"
#include "RE/Bethesda/HookSites.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/NetImmerse/NiLight.h"

#include "R37_common.h"

namespace re_bench::probe::r37
{
    namespace
    {
        using Data = RE::BSShaderPropertyLightData;
        using Queries = RE::BSDynamicObjectQueryManager;
        using Scene = RE::ShadowSceneNode;
        using Lights = std::vector<RE::BSLight*>;

        constexpr std::uint32_t NO_FENCE = 0xFFFFFFFF;

        Lights copyOf(const Data& a_data)
        {
            return { a_data.lightList.begin(), a_data.lightList.end() };
        }

        Data& dataOf(RE::BSFadeNode* a_node)
        {
            return a_node->GetFadeNodeRuntimeData().lightData;
        }

        bool isCulled(const RE::BSLight& a_light)
        {
            return (at<const std::uint64_t>(a_light.light.get(), 0x108) & 1) != 0;
        }

        // =====================================================================================================
        // The engine's own calls

        Judge judgeFence(const Call& a_call)
        {
            const auto* data = arg<Data>(a_call, 0);
            return [data, before = data->lightListFence, lights = copyOf(*data)](const Call&, EffectTally& a_tally) {
                a_tally.became("the fence", before, data->lightListFence, 0U);
                a_tally.check(copyOf(*data) == lights, "the list itself is another one after it");
            };
        }

        /**
         * What is in front of the fence stays, in its order; without a fence all of it does.
         */
        Judge judgeRemoveFenced(const Call& a_call)
        {
            const auto* data = arg<Data>(a_call, 0);
            auto kept = copyOf(*data);
            const auto size = kept.size();
            if (data->lightListFence < size) {
                kept.resize(data->lightListFence);
            }
            return [data, kept, size](const Call&, EffectTally& a_tally) {
                a_tally.check(data->lightListFence == NO_FENCE, "a fence is left after it");
                const bool holds = copyOf(*data) == kept;
                a_tally.check(holds, [&] {
                    return std::format("{} of {} lights are left, not the {} in front of the fence", data->lightList.size(), size, kept.size());
                });
                if (holds && kept.size() < size) {
                    a_tally.changed();
                }
            };
        }

        /**
         * After it the node has the lights it was given, in their order. While the queries run, the change is only noted, and there is
         * nothing to see yet.
         */
        Judge judgeSortedList(const Call& a_call)
        {
            auto* node = arg<RE::BSFadeNode>(a_call, 0);
            const auto* entries = arg<const Scene::LightListEntry>(a_call, 1);
            if (!node || !entries || Queries::QActive()) {
                return {};
            }
            Lights wanted;
            for (; entries->light && wanted.size() < 1024; ++entries) {
                wanted.push_back(entries->light);
            }
            return [node, wanted, before = copyOf(dataOf(node))](const Call& a_done, EffectTally& a_tally) {
                const auto after = copyOf(dataOf(node));
                a_tally.check((a_done.result & 0xFF) == 1, "it doesn't answer true");
                a_tally.check(after == wanted, [&] {
                    return std::format("the node has {} lights and was given {}, or in another order", after.size(), wanted.size());
                });
                if (after == wanted && before != wanted) {
                    a_tally.changed();
                }
            };
        }

        /**
         * The sun the caller asks for comes first, then the node's lights that aren't culled, in their order, until the room is full.
         */
        Judge judgeActiveList(const Call& a_call)
        {
            const auto* data = arg<Data>(a_call, 0);
            const auto* scene = arg<const Scene>(a_call, 3);
            const auto room = static_cast<std::uint32_t>(a_call.args[2]);
            if (!scene || room == 0) {
                return {};
            }
            Lights wanted{ (a_call.args[4] & 0xFF) != 0 ? reinterpret_cast<RE::BSLight*>(scene->directionalShadowLight) : scene->sunLight };
            for (auto* light : data->lightList) {
                if (wanted.size() < room && light && light->light && !isCulled(*light)) {
                    wanted.push_back(light);
                }
            }
            return [wanted](const Call& a_done, EffectTally& a_tally) {
                const auto count = static_cast<std::uint32_t>(a_done.result);
                auto* const* lights = arg<RE::BSLight*>(a_done, 1);
                const bool holds = count == wanted.size() && std::equal(wanted.begin(), wanted.end(), lights);
                a_tally.check(holds, [&] {
                    return std::format("it gives {} lights, not the {} of the sun and the object's own", count, wanted.size());
                });
                if (holds && count > 1) {
                    a_tally.changed();
                }
            };
        }

        /**
         * The nearest of the lights with a shadow that reach a place, as a unit vector from the light; nothing where none does.
         */
        std::optional<RE::NiPoint3> fromNearest(const Lights& a_lights, const RE::NiPoint3& a_place)
        {
            std::optional<RE::NiPoint3> found;
            float nearest = 0.0F;
            for (const auto* light : a_lights) {
                if (!light->IsShadowLight() || !light->light) {
                    continue;
                }
                const auto away = a_place - light->light->world.translate;
                const float distance = away.Length();
                if (distance < light->light->radius.x * light->light->world.scale && distance > 1e-3F && (!found || distance < nearest)) {
                    nearest = distance;
                    found = away / distance;
                }
            }
            return found;
        }

        bool isSame(const RE::NiPoint3& a_one, const RE::NiPoint3& a_other)
        {
            return isNear(a_one.x, a_other.x, 2e-3F) && isNear(a_one.y, a_other.y, 2e-3F) && isNear(a_one.z, a_other.z, 2e-3F);
        }

        /**
         * The function looks only at lights with a shadow. A decal of the world measures from its own place and takes the scene's first
         * eight; one that moves with an object measures from the object's place and takes the first eight of the object's list, the sun
         * among them. Without such a light the answer is zero. A setting of the renderer's makes it the sun's direction everywhere.
         */
        Judge judgeDecalLight(const Call& a_call)
        {
            constexpr std::size_t MOST = 8;
            const auto* decal = arg<const RE::BSDeferredDecal::BSDFDecal>(a_call, 1);
            const auto* scene = RE::DrawWorld::GetShadowSceneNode();
            if (!decal || !scene) {
                return {};
            }
            RE::NiPoint3 place{ decal->origin.x, decal->origin.y, decal->origin.z };
            Lights lights;
            if (auto* object = decal->dynamicObject.get()) {
                auto* node = object->IsFadeNode();
                if (!node || object->IsGeometry()) {
                    return {};
                }
                place = object->world.translate;
                lights.push_back(scene->sunLight);
                for (auto* light : dataOf(node).lightList) {
                    if (lights.size() < MOST && !isCulled(*light)) {
                        lights.push_back(light);
                    }
                }
            } else {
                for (const auto& light : scene->shadowLights) {
                    if (lights.size() < MOST && !isCulled(*light)) {
                        lights.push_back(light.get());
                    }
                }
            }
            const auto* sun = scene->sunLight ? static_cast<const RE::NiDirectionalLight*>(scene->sunLight->light.get()) : nullptr;
            return [wanted = fromNearest(lights, place), sun](const Call& a_done, EffectTally& a_tally) {
                const auto seen = *arg<const RE::NiPoint3>(a_done, 0);
                if (sun && isSame(seen, sun->direction)) {
                    return;
                }
                if (!wanted) {
                    a_tally.check(isSame(seen, RE::NiPoint3::ZERO), [&] {
                        return std::format("no light with a shadow reaches the place, and the direction is ({}, {}, {})", seen.x, seen.y, seen.z);
                    });
                } else {
                    const bool holds = isSame(seen, *wanted);
                    a_tally.check(holds, [&] {
                        return std::format("the direction is ({}, {}, {}), and ({}, {}, {}) from the nearest light with a shadow",
                            seen.x,
                            seen.y,
                            seen.z,
                            wanted->x,
                            wanted->y,
                            wanted->z);
                    });
                    if (holds) {
                        a_tally.changed();
                    }
                }
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all({
                { .binding = "BSShaderPropertyLightData::FenceAllLights",
                    .function =
                        [] {
                            return REL::VariantID(1060633, 2319065, 0x28F2060).address();
                        },
                    .prologues = { "C70100000000", "C70100000000", "C70100000000", "C70100000000" },
                    .needs = Needs::Change,
                    .start = judgeFence },
                { .binding = "BSShaderPropertyLightData::RemoveFencedLights",
                    .function =
                        [] {
                            return REL::RelocationID(1499863, 2319066).address();
                        },
                    .prologues = { "48895C2418", "48895C2410", "48895C2410", "48895C2418" },
                    .needs = Needs::Change,
                    .start = judgeRemoveFenced },
                { .binding = "ShadowSceneNode::UpdateQueuedObjectLightingListLocked",
                    .function =
                        [] {
                            return REL::RelocationID(932395, 0).address();
                        },
                    .prologues = { "48895C2408", "", "", "48895C2408" },
                    .needs = Needs::Change,
                    .start = judgeSortedList },
                { .binding = "ShadowSceneNode::UpdateQueuedObjectLightingList",
                    .function =
                        [] {
                            return REL::RelocationID(1450808, 0).address();
                        },
                    .prologues = { "48895C2408", "", "", "48895C2408" },
                    .needs = Needs::Change,
                    .start = judgeSortedList },
                { .binding = "HookSites::CreateActiveLightListStart",
                    .function =
                        [] {
                            return RE::HookSites::CreateActiveLightListStart.address();
                        },
                    .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    .needs = Needs::Change,
                    .start = judgeActiveList },
                { .binding = "DrawWorld::GetWorldLightDirForDecal",
                    .function =
                        [] {
                            return REL::VariantID(437113, 2318398, 0x28459A0).address();
                        },
                    .prologues = { "48895C2420", "48895C2420", "48895C2420", "48895C2420" },
                    .needs = Needs::Change,
                    .start = judgeDecalLight },
            });
            return all;
        }

        // =====================================================================================================
        // What the job threads note while the visibility's queries run

        struct Noted
        {
            Lights lights;
            bool isEnded = false;
        };

        struct Deferred
        {
            std::mutex lock;
            // recording begins once a batch is done, so that no batch is seen from its middle
            bool isWanted = false;
            bool isRecording = false;
            std::map<RE::BSFadeNode*, Noted> nodes;
            // the batch that is being made, on the one thread that makes it
            std::map<RE::BSFadeNode*, Noted> batch;
            EffectTally add{ Needs::Change };
            EffectTally remove{ Needs::Change };
            EffectTally finish{ Needs::Change };
            EffectTally enabled{ Needs::BothAnswers };
            EffectTally active{ Needs::BothAnswers };
            re::Watch* addWatch = nullptr;
            re::Watch* removeWatch = nullptr;
            re::Watch* finishWatch = nullptr;
        };

        Deferred& deferred()
        {
            static Deferred own;
            return own;
        }

        void noteLight(const Call& a_call)
        {
            auto& own = deferred();
            const std::scoped_lock lock(own.lock);
            if (own.isRecording) {
                own.active.answered(Queries::QActive(), true, "while a job thread notes a light");
                own.enabled.answered(Queries::QEnabled(), true, "while a job thread notes a light");
                own.nodes[arg<RE::BSFadeNode>(a_call, 1)].lights.push_back(arg<RE::BSLight>(a_call, 0));
            }
        }

        void noteEnd(const Call& a_call)
        {
            auto& own = deferred();
            const std::scoped_lock lock(own.lock);
            if (own.isRecording) {
                own.nodes[arg<RE::BSFadeNode>(a_call, 0)].isEnded = true;
            }
        }

        void takeBatch(const Call&)
        {
            auto& own = deferred();
            const std::scoped_lock lock(own.lock);
            own.batch = std::exchange(own.nodes, {});
            // until now nothing may have come of what was noted: each node that is to be filled anew still has its fence
            for (const auto& [node, noted] : own.batch) {
                if (noted.isEnded) {
                    own.remove.check(dataOf(node).lightListFence != NO_FENCE, "the node's list was ended at once, and not only noted");
                }
            }
        }

        /**
         * A node whose list was ended now has the lights that were noted for it and no others, and no fence.
         */
        void judgeBatch(const Call&)
        {
            auto& own = deferred();
            const std::scoped_lock lock(own.lock);
            for (const auto& [node, noted] : own.batch) {
                if (!noted.isEnded) {
                    continue;
                }
                const auto& data = dataOf(node);
                auto seen = copyOf(data);
                auto wanted = noted.lights;
                std::ranges::sort(seen);
                std::ranges::sort(wanted);
                wanted.erase(std::ranges::unique(wanted).begin(), wanted.end());
                const bool ended = data.lightListFence == NO_FENCE;
                const bool holds = seen == wanted;
                own.remove.check(ended, "the node's list still has its fence after the noted changes were made");
                for (auto* tally : { &own.add, &own.finish }) {
                    tally->check(holds, [&] {
                        return std::format("the node has {} lights, and {} were noted for it", seen.size(), wanted.size());
                    });
                    if (holds && ended && !wanted.empty()) {
                        tally->changed();
                    }
                }
                if (ended) {
                    own.remove.changed();
                }
            }
            own.batch.clear();
            own.isRecording = own.isWanted;
        }

        void watchDeferred()
        {
            auto& own = deferred();
            const auto install = [](const std::string_view a_binding, const REL::VariantID a_id) {
                return &re::installWatch({ .binding = a_binding, .function = a_id.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } }, true);
            };
            own.addWatch = install("BSDynamicObjectQueryManager::AddFadeNodeToLight (noted)", REL::VariantID(1524569, 2318562, 0x288A630));
            own.addWatch->setBefore(noteLight);
            own.removeWatch = install("BSDynamicObjectQueryManager::RemoveFencedLights (noted)", REL::VariantID(553844, 2318563, 0x288A690));
            own.removeWatch->setBefore(noteEnd);
            own.finishWatch = install("the noted light changes", REL::VariantID(1548960, 2318569, 0x288ACD0));
            own.finishWatch->setAfter(judgeBatch);
            own.finishWatch->setBefore(takeBatch);
        }

        void atLoad()
        {
            watches().install(true);
            watchDeferred();
        }

        /**
         * The switch the answer comes from, turned over for a moment while no query runs: the answer follows it.
         */
        void judgeEnabled(EffectTally& a_tally)
        {
            static const REL::Relocation<bool*> enabled{ REL::VariantID(837648, 2713022, 0x689A820) };
            if (Queries::QActive()) {
                return;
            }
            const bool was = *enabled;
            for (const bool wanted : { !was, was }) {
                *enabled = wanted;
                a_tally.answered(Queries::QEnabled(), wanted, wanted ? "with the switch on" : "with the switch off");
            }
        }

        /**
         * Records for 120 frames what the job threads note, and at each batch's end holds the nodes' lists against it.
         */
        Step watchNotes(Context& ctx)
        {
            constexpr std::uint32_t FRAMES = 120;
            auto& own = deferred();
            for (const auto* watch : { own.addWatch, own.removeWatch, own.finishWatch }) {
                if (!watch || !watch->written()) {
                    return Step::fail("not watched: " + (watch ? watch->failure() : std::string("not tried")));
                }
            }
            {
                const std::scoped_lock lock(own.lock);
                if (ctx.step() < FRAMES) {
                    own.isWanted = true;
                    if (own.isRecording && own.nodes.empty()) {
                        own.active.answered(Queries::QActive(), false, "between two frames");
                    }
                    return Step::next();
                }
                own.isWanted = false;
                own.isRecording = false;
                own.nodes.clear();
                judgeEnabled(own.enabled);
            }
            Verdict verdict(ctx);
            verdict.add("BSDynamicObjectQueryManager::AddFadeNodeToLight", own.add);
            verdict.add("BSDynamicObjectQueryManager::RemoveFencedLights", own.remove);
            verdict.add(REL::Module::IsVR() ? "BSDynamicObjectQueryManager::FinishQueriesVR" : "BSDynamicObjectQueryManager::ProcessDeferredTasks", own.finish);
            verdict.add("BSDynamicObjectQueryManager::QActive", own.active);
            verdict.add("BSDynamicObjectQueryManager::QEnabled", own.enabled);
            return verdict.step();
        }

        // =====================================================================================================
        // A lit object whose list the probe changes

        /**
         * One node of the list a light keeps of what it lights (BSLight::associationHead), a NiTPointerList.
         */
        struct Lit
        {
            Lit* next;
            Lit* previous;
            RE::BSFadeNode* node;
        };

        bool lights(const RE::BSLight* a_light, const RE::BSFadeNode* a_node)
        {
            for (const auto* entry = static_cast<const Lit*>(a_light->associationHead); entry; entry = entry->next) {
                if (entry->node == a_node) {
                    return true;
                }
            }
            return false;
        }

        /**
         * An object of the world with two lights or more, none of them twice.
         */
        RE::BSFadeNode* findLit(const Scene& a_scene)
        {
            for (const auto& light : a_scene.nonShadowLights) {
                for (const auto* entry = light ? static_cast<const Lit*>(light->associationHead) : nullptr; entry; entry = entry->next) {
                    if (!entry->node || !isA(entry->node, "BSFadeNode")) {
                        continue;
                    }
                    const auto& data = dataOf(entry->node);
                    auto sorted = copyOf(data);
                    std::ranges::sort(sorted);
                    if (data.lightListFence == NO_FENCE && sorted.size() >= 2 && std::ranges::adjacent_find(sorted) == sorted.end() &&
                        std::ranges::all_of(sorted, [&](const RE::BSLight* a_one) {
                            return a_one && lights(a_one, entry->node);
                        })) {
                        return entry->node;
                    }
                }
            }
            return nullptr;
        }

        /**
         * The scene's lights without a shadow that reach the node, in the scene's order. A directional one reaches everything.
         */
        Lights reaching(const Scene& a_scene, const RE::BSFadeNode& a_node)
        {
            Lights found;
            for (const auto& light : a_scene.nonShadowLights) {
                const bool isJudged = light && light->light && !light->IsShadowLight();
                if (isJudged && (isA(light->light.get(), "NiDirectionalLight") || light->BoundWithinLightRadius(a_node.worldBound, nullptr, 1.0F))) {
                    found.push_back(light.get());
                }
            }
            return found;
        }

        std::vector<Scene::LightListEntry> entriesOf(const Lights& a_lights)
        {
            std::vector<Scene::LightListEntry> entries;
            for (auto* light : a_lights) {
                entries.push_back({ light, 0.0F });
            }
            entries.push_back({ nullptr, 0.0F });
            return entries;
        }

        void fill(RE::BSFadeNode* a_node, const Lights& a_lights)
        {
            auto& data = dataOf(a_node);
            data.FenceAllLights();
            for (auto* light : a_lights) {
                light->AddFadeNodeLocked(a_node);
            }
            data.RemoveFencedLights(a_node);
        }

        /**
         * Three entries of the probe's own, sorted by the game's order: the larger value first, and 0 for equals.
         */
        void judgeOrder(EffectTally& a_tally)
        {
            Scene::LightListEntry low{ nullptr, -2.5F };
            Scene::LightListEntry middle{ nullptr, 0.25F };
            Scene::LightListEntry high{ nullptr, 40.0F };
            a_tally.check(Scene::CompareLightListEntries(&high, &low) < 0, "the larger value doesn't come first");
            a_tally.check(Scene::CompareLightListEntries(&low, &high) > 0, "the smaller value doesn't come last");
            a_tally.check(Scene::CompareLightListEntries(&middle, &middle) == 0, "two equal values aren't equal");
            std::array list{ middle, low, high };
            std::qsort(list.data(), list.size(), sizeof(list[0]), [](const void* a_left, const void* a_right) {
                return Scene::CompareLightListEntries(a_left, a_right);
            });
            a_tally.check(list[0].luminance > list[1].luminance && list[1].luminance > list[2].luminance, "a sorted list doesn't go from the largest value to the smallest");
        }

        /**
         * All in one step, on the game's thread between two frames, with no queries running. The node and its lights are held meanwhile, and
         * the list goes back as it was.
         */
        Step changeList(Context& ctx)
        {
            Verdict verdict(ctx);
            EffectTally order(Needs::Check);
            judgeOrder(order);
            verdict.add("ShadowSceneNode::CompareLightListEntries", order);

            auto* scene = RE::DrawWorld::GetShadowSceneNode();
            const RE::NiPointer<RE::BSFadeNode> held(scene && !Queries::QActive() ? findLit(*scene) : nullptr);
            auto* node = held.get();
            if (!node) {
                return ctx.step() < 60 ? Step::next() : Step::skip("no object with two lights or more in the scene");
            }
            auto& data = dataOf(node);
            const auto original = copyOf(data);
            const std::vector<RE::NiPointer<RE::BSLight>> heldLights(original.begin(), original.end());
            const auto flags = at<const std::uint64_t>(node, 0x108);
            const auto list = [&] {
                return copyOf(data);
            };
            const auto isUnlit = [&](const std::size_t a_from) {
                return std::none_of(original.begin() + a_from, original.end(), [&](const RE::BSLight* a_light) {
                    return lights(a_light, node);
                });
            };

            EffectTally fence(Needs::Change);
            data.FenceAllLights();
            fence.became("the fence", NO_FENCE, data.lightListFence, 0U);
            fence.check(list() == original, "the list itself is another one after it");

            EffectTally removeFenced(Needs::Change);
            original[0]->AddFadeNodeLocked(node);
            data.RemoveFencedLights(node);
            removeFenced.became("the lights that are left", original.size(), list().size(), std::size_t{ 1 });
            removeFenced.check(!list().empty() && list()[0] == original[0] && lights(original[0], node), "the light that was attached again isn't the one that is left");
            removeFenced.check(isUnlit(1), "a light that was dropped still lights the node");
            data.RemoveFencedLights(node);
            removeFenced.check(list().size() == 1 && data.lightListFence == NO_FENCE, "a second call without a fence does something");

            EffectTally removeAll(Needs::Change);
            fill(node, original);
            data.RemoveFromLights(nullptr);
            removeAll.check(list() == original, "it does something for no node");
            data.RemoveFromLights(node);
            removeAll.became("the lights that are left", original.size(), list().size(), std::size_t{ 0 });
            removeAll.check(isUnlit(0), "a light of the list still lights the node");

            verdict.add("BSShaderPropertyLightData::FenceAllLights", fence);
            verdict.add("BSShaderPropertyLightData::RemoveFencedLights", removeFenced);
            verdict.add("BSShaderPropertyLightData::RemoveFromLights", removeAll);

            const auto judgeFill = [&](const std::string_view a_binding, const Lights& a_wanted, const auto& a_function) {
                EffectTally tally(Needs::Change);
                data.RemoveFromLights(node);
                const bool answer = a_function();
                tally.check(answer, "it doesn't answer true");
                tally.became("the count of the node's lights", std::size_t{ 0 }, list().size(), a_wanted.size());
                tally.check(list() == a_wanted, "the node has other lights, or in another order");
                verdict.add(a_binding, tally);
            };
            // 1.10.984 and later have no function for a sorted list
            if (REL::Module::IsVR() || REL::Module::get().version() < REL::Version(1, 10, 980)) {
                const Lights turned(original.rbegin(), original.rend());
                auto entries = entriesOf(turned);
                judgeFill("ShadowSceneNode::UpdateQueuedObjectLightingListLocked", turned, [&] {
                    return Scene::UpdateQueuedObjectLightingListLocked(node, entries.data());
                });
                judgeFill("ShadowSceneNode::UpdateQueuedObjectLightingList", turned, [&] {
                    return Scene::UpdateQueuedObjectLightingList(node, entries.data());
                });
            }
            const auto wanted = reaching(*scene, *node);
            judgeFill("ShadowSceneNode::UpdateQueuedObjectLightingLocked", wanted, [&] {
                return Scene::UpdateQueuedObjectLightingLocked(node, scene, nullptr, nullptr);
            });
            judgeFill("ShadowSceneNode::UpdateQueuedObjectLighting", wanted, [&] {
                return Scene::UpdateQueuedObjectLighting(node, scene, nullptr, nullptr);
            });

            fill(node, original);
            at<std::uint64_t>(node, 0x108) = flags;
            ctx.note("the object", std::format("{} lights, {} of the scene's reach it", original.size(), wanted.size()));
            if (list() != original) {
                return Step::fail("the object's list isn't what it was");
            }
            return verdict.step();
        }
    }

    REBENCH_PROBE("R37", "light-list-calls", Safety::Safe,
        {
            .kind = Kind::Load,
            .description = "the engine's own calls that fence, end and fill an object's light list, pick the lights of a surface, and find the light on a decal",
            .atLoad = atLoad,
        },
        [](Context& ctx) -> Step {
            return watches().judge(ctx);
        });

    REBENCH_PROBE("R37", "light-list-queries", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "what the visibility's job threads note about light lists over 120 frames, held against the lists once the noted changes are made",
        },
        watchNotes);

    REBENCH_PROBE("R37", "light-list-change", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "a lit object's list fenced, emptied, filled from a list and from the scene's lights, and given back; the order of two entries",
        },
        changeList);
}
