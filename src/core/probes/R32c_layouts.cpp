// Round 32 (R32), third batch, layouts: members of objects the engine has one of, read against each other and against what they
// have to hold: forms, classes by RTTI, unit vectors, counts that fit their arrays.

#include "RE/Bethesda/BGSBodyPartDefs.h"
#include "RE/Bethesda/BSAudioManager.h"
#include "RE/Bethesda/BSPathing.h"
#include "RE/Bethesda/BSPreCulledObjects.h"
#include "RE/Bethesda/BSPrecomputedVisibility.h"
#include "RE/Bethesda/BSShaderMaterial.h"
#include "RE/Bethesda/BSSystemFile.h"
#include "RE/Bethesda/Calendar.h"
#include "RE/Bethesda/DrawWorld.h"
#include "RE/Bethesda/GameScript.h"
#include "RE/Bethesda/ModelLoader.h"
#include "RE/Bethesda/NavMesh.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/TES.h"
#include "RE/Bethesda/TESIdleManager.h"
#include "RE/Bethesda/TESWaterForm.h"
#include "RE/Bethesda/Utilities.h"
#include "RE/Bethesda/bhkCharacterController.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32c_layouts
{
    namespace
    {
        using namespace r32_common;

        // more of anything the session keeps than this is a wrong place
        constexpr std::uint32_t MANY = 1000000;

        bool isUnit(const RE::NiPoint3& a_vector)
        {
            return std::abs(a_vector.Length() - 1.0F) < 0.01F;
        }

        /**
         * That a hash map's counts fit each other: a power of two of places, with no more in use than there are. The members CL keeps
         * as raw words are read through a map of the same size.
         */
        void isMap(Tally& a_tally, const void* a_map, const std::string_view a_member)
        {
            const auto* words = static_cast<const std::uint32_t*>(a_map);
            const std::uint32_t capacity = words[3];
            const std::uint32_t free = words[4];
            const bool fits = std::popcount(capacity) <= 1 && capacity < MANY && free <= capacity;
            a_tally.that(fits, a_member, [&] {
                return std::format("{} free of {}", free, capacity);
            });
        }

        void water(Tally& a_tally, const RE::BGSAutoWater& a_water)
        {
            a_tally.that(a_water.multiBounds.size() < MANY, "BGSAutoWater::multiBounds");
            if (a_water.multiBounds.size() < MANY) {
                for (const auto& bound : a_water.multiBounds) {
                    a_tally.isA(bound.get(), { "BSMultiBoundAABB" }, "BGSAutoWater::multiBounds");
                }
            }
            for (const auto* object : { a_water.defaultCellWaterObject.get(), a_water.defaultCellWaterRipplesObject.get() }) {
                a_tally.isA(object, { "NiNode", "BSFadeNode", "BSMultiBoundNode", "BSTriShape", "BSGeometry" }, "BGSAutoWater::defaultCellWaterObject");
            }
        }

        void dismemberment(Tally& a_tally, const RE::BGSDismembermentManager& a_manager)
        {
            isMap(a_tally, a_manager.finalizeDismembermentMap, "BGSDismembermentManager::finalizeDismembermentMap");
            const RE::NiPoint3 across(a_manager.refPoseBinormal.x, a_manager.refPoseBinormal.y, a_manager.refPoseBinormal.z);
            const RE::NiPoint3 along(a_manager.refPoseTangent.x, a_manager.refPoseTangent.y, a_manager.refPoseTangent.z);
            // the first cut of the session writes them
            if (across.Length() > 0.0F || along.Length() > 0.0F) {
                a_tally.that(isUnit(across) && isUnit(along) && std::abs(across.Dot(along)) < 0.01F, "BGSDismembermentManager::refPoseBinormal", [&] {
                    return std::format("({}, {}, {}) and ({}, {}, {})", across.x, across.y, across.z, along.x, along.y, along.z);
                });
            }
            a_tally.that(std::isfinite(a_manager.finalCutOffset) && std::abs(a_manager.finalCutOffset) < 1000.0F, "BGSDismembermentManager::finalCutOffset", [&] {
                return std::to_string(a_manager.finalCutOffset);
            });
        }

        /**
         * Each race's index leads to an entry, whose owners are races too. The subgraphs of a role are sorted by how many keywords they ask of the
         * actor, most first, and each start index is the first with that many or fewer.
         */
        void animations(Tally& a_tally, RE::BGSAnimationSubGraphDataSingleton& a_data)
        {
            const RE::BSAutoReadLock lock(a_data.dataLock);
            for (const auto& [race, index] : a_data.raceToSubGraphDataIndex) {
                const auto* form = RE::TESForm::GetFormByID(race);
                a_tally.that(form && form->Is(RE::ENUM_FORM_ID::kRACE), "BGSAnimationSubGraphDataSingleton::raceToSubGraphDataIndex", [&] {
                    return std::format("{:08X} is no race", race);
                });
                if (index >= a_data.raceSubGraphData.size()) {
                    a_tally.that(false, "BGSAnimationSubGraphDataSingleton::raceSubGraphData", [&] {
                        return std::format("index {} of {}", index, a_data.raceSubGraphData.size());
                    });
                    continue;
                }
                const auto& entry = a_data.raceSubGraphData[index];
                for (std::uint32_t i = 0; i < entry.ownedRaces.size(); ++i) {
                    const auto* owner = RE::TESForm::GetFormByID(entry.ownedRaces[i]);
                    a_tally.that(owner && owner->Is(RE::ENUM_FORM_ID::kRACE), "BGSAnimationSubGraphDataSingleton::RaceSubGraphData::ownedRaces", [&] {
                        return std::format("{:08X} is no race", entry.ownedRaces[i]);
                    });
                }
                for (const auto& role : entry.subGraphs) {
                    // FO4-CommonLib has no members of a subgraph; how many keywords it asks of the actor is where the game reads it
                    constexpr std::size_t SUBGRAPH = 0x70;
                    constexpr std::size_t KEYWORD_COUNT = 0x18;
                    const auto* subGraphs = reinterpret_cast<const std::byte*>(role.subGraphs.data());
                    const auto& starts = role.actorKeywordCountStartIndices;
                    for (std::uint32_t count = 0; count < starts.size(); ++count) {
                        std::uint32_t want = 0;
                        while (want < role.subGraphs.size() && *reinterpret_cast<const std::uint32_t*>(subGraphs + want * SUBGRAPH + KEYWORD_COUNT) > count) {
                            ++want;
                        }
                        want = want < role.subGraphs.size() ? want : UINT32_MAX;
                        a_tally.that(starts[count] == want, "BGSAnimationSubGraphDataSingleton::RaceSubGraphData::SubGraphDataArray::actorKeywordCountStartIndices", [&] {
                            return std::format("{} for {} keywords, not {}, of {} subgraphs", starts[count], count, want, role.subGraphs.size());
                        });
                    }
                }
            }
        }

        void paths(Tally& a_tally)
        {
            const auto* manager = RE::BSPathManager::QInstance();
            a_tally.isFlag(manager->forceImmediate, "BSPathManager::forceImmediate");
            const auto* server = manager->impl;
            if (!server) {
                return;
            }
            a_tally.that(server->taskTail && (server->taskHead || server->taskTail == &server->taskHead), "PathManagerImpl::taskTail", [&] {
                return std::format("{} with an empty queue", static_cast<const void*>(server->taskTail));
            });
            a_tally.isFlag(server->paused, "PathManagerImpl::paused");
            a_tally.that(!server->stopping, "PathManagerImpl::stopping");
            a_tally.isFlag(server->cancelPaths, "PathManagerImpl::cancelPaths");
            a_tally.that(server->currentTaskCount < 10000 && server->taskletsComplete.size() < 10000 && server->requestPauseCount < 100, "PathManagerImpl::currentTaskCount", [&] {
                return std::format("{} tasks, {} done, {} pauses", server->currentTaskCount, server->taskletsComplete.size(), server->requestPauseCount);
            });
        }

        void visibility(Tally& a_tally, Context& ctx)
        {
            const auto* data = RE::BSPrecomputedVisibility::MultiCellVisibilityData::GetSingleton();
            if (!data) {
                return;
            }
            a_tally.isFlag(data->isPaused, "BSPrecomputedVisibility::MultiCellVisibilityData::isPaused");
            a_tally.isFlag(data->cellsChanged, "BSPrecomputedVisibility::MultiCellVisibilityData::cellsChanged");
            a_tally.that(data->activeCells.size() < 10000 && data->pendingDynamicObjectUpdates.size() < MANY && data->queryMode < 16,
                "BSPrecomputedVisibility::MultiCellVisibilityData::activeCells",
                [&] {
                    return std::format("{} cells, {} updates, mode {}", data->activeCells.size(), data->pendingDynamicObjectUpdates.size(), data->queryMode);
                });
            a_tally.isA(data->tomeCollectionBuildTask.get(), { "TomeCollectionBuildTask" }, "BSPrecomputedVisibility::MultiCellVisibilityData::tomeCollectionBuildTask");
            ctx.note("precombined cells", std::format("{}, mode {}", data->activeCells.size(), data->queryMode));
        }

        void navmesh(Tally& a_tally)
        {
            const auto* data = RE::DynamicNavmesh::GetSingleton();
            if (!data) {
                return;
            }
            a_tally.isA(data->buildThread, { "BuildThread" }, "DynamicNavmesh::buildThread");
            a_tally.isFlag(data->needsBuild, "DynamicNavmesh::needsBuild");
            a_tally.isFlag(data->waitingForPathManager, "DynamicNavmesh::waitingForPathManager");
            a_tally.that(std::isfinite(data->lastModificationTime), "DynamicNavmesh::lastModificationTime");
            isMap(a_tally, data->activePrecutIDs, "DynamicNavmesh::activePrecutIDs");
            a_tally.that(data->operations.size() < 10000 && data->precutToggles.size() < 10000 && data->newNavmeshesToPrecut.size() < 10000, "DynamicNavmesh::operations");
            for (const auto id : data->newNavmeshesToPrecut) {
                a_tally.isA(RE::TESForm::GetFormByID(id), { "BSNavmesh", "NavMesh" }, "DynamicNavmesh::newNavmeshesToPrecut", false);
            }
        }

        void loaders(Tally& a_tally)
        {
            const auto* models = RE::ModelLoader::GetSingleton();
            isMap(a_tally, models->queuedReferences, "ModelLoader::queuedReferences");
            isMap(a_tally, models->delayedQueue, "ModelLoader::delayedQueue");
            if (auto* cells = RE::ExteriorCellLoader::GetSingleton()) {
                const RE::BSAutoReadLock lock(cells->mapLock);
                a_tally.that(cells->queuedCells.size() < 10000, "ExteriorCellLoader::queuedCells");
                for (const auto& [place, task] : cells->queuedCells) {
                    a_tally.isA(task.get(), { "CellLoaderTask" }, "ExteriorCellLoader::queuedCells");
                }
            }
            const auto* idles = RE::TESIdleManager::GetSingleton();
            // the map's places are its second value, the entries its fourth
            const auto* roots = reinterpret_cast<const std::uint32_t*>(idles->idleAnimRoots);
            a_tally.that(roots[2] > 0 && roots[2] < MANY && roots[6] > 0 && roots[6] < MANY, "TESIdleManager::idleAnimRoots", [&] {
                return std::format("{} graphs in {} places", roots[6], roots[2]);
            });
            a_tally.that(idles->loadedIdles.size() < MANY, "TESIdleManager::loadedIdles");
            for (const auto* idle : idles->loadedIdles) {
                a_tally.that(idle && idle->Is(RE::ENUM_FORM_ID::kIDLE), "TESIdleManager::loadedIdles", [&] {
                    return idle ? std::format("{:08X} isn't one", idle->GetFormID()) : std::string("null");
                });
            }
        }

        void materials(Tally& a_tally)
        {
            const auto* manager = RE::BSMaterialManager::GetSingleton();
            a_tally.that(std::has_single_bit(manager->tableSize) && manager->active > 0 && manager->active <= manager->maxActive && manager->maxActive <= manager->tableSize * 4ULL,
                "BSMaterialManager::active",
                [&] {
                    return std::format("{} of {}, a table of {}", manager->active, manager->maxActive, manager->tableSize);
                });
            // a place whose material was taken out holds a mark, one for all of them; a material is in one place only
            std::map<const RE::BSShaderMaterial*, std::uint32_t> places;
            for (std::uint32_t i = 0; i < manager->tableSize && manager->tableSize < MANY; ++i) {
                if (manager->table[i]) {
                    ++places[manager->table[i]];
                }
            }
            const auto used = std::ranges::count_if(places, [](const auto& place) {
                return place.second == 1;
            });
            a_tally.that(places.size() - used <= 1, "BSMaterialManager::table", [&] {
                return std::format("{} materials have several places", places.size() - used);
            });
            a_tally.that(used > 0 && used <= manager->active, "BSMaterialManager::table", [&] {
                return std::format("{} places in use for {} materials", used, manager->active);
            });
        }

        void sounds(Tally& a_tally)
        {
            for (const auto& [id, sound] : RE::BSAudioManager::GetSingleton()->multisoundMap) {
                if (sound) {
                    a_tally.that(sound->components.size() > 0 && sound->components.size() < 1000, "BSMultisound::components");
                    a_tally.that(sound->masterIndex < sound->components.size() || sound->masterIndex == UINT32_MAX, "BSMultisound::masterIndex", [&] {
                        return std::format("{} of {}", sound->masterIndex, sound->components.size());
                    });
                }
            }
        }

        void scripts(Tally& a_tally)
        {
            auto& fragments = RE::GameVM::GetSingleton()->fragmentSystem;
            const RE::BSAutoLock lock(fragments.kBindInfoSpinLock);
            for (const auto& [form, script] : fragments.boundScripts) {
                if (script) {
                    a_tally.that(script->refCount > 0 && script->refCount < MANY, "BSScript::BoundScript::refCount", [&] {
                        return std::to_string(script->refCount);
                    });
                    a_tally.that(!script->type.empty(), "BSScript::BoundScript::type", [&] {
                        return std::format("the script of {:08X} has no name", form);
                    });
                    a_tally.that(script->diffTypeAndPropertyCount >> 3 < 10000, "BSScript::BoundScript::diffTypeAndPropertyCount", [&] {
                        return std::format("{} has {} properties", script->type.c_str(), script->diffTypeAndPropertyCount >> 3);
                    });
                }
            }
        }

        void shapes(Tally& a_tally)
        {
            auto* manager = RE::bhkCharacterControllerShapeManager::GetSingleton();
            if (!manager) {
                return;
            }
            const RE::BSAutoReadLock lock(manager->lock);
            a_tally.that(manager->currentConvexSlot <= std::size(manager->convexShapes) && manager->currentCapsuleSlot <= std::size(manager->capsuleShapes),
                "bhkCharacterControllerShapeManager::currentConvexSlot",
                [&] {
                    return std::format("{} and {}", manager->currentConvexSlot, manager->currentCapsuleSlot);
                });
            for (std::size_t i = 0; i < std::size(manager->convexShapes); ++i) {
                if (const auto* shape = manager->convexShapes[i].get()) {
                    const auto& key = manager->convexKeys[i];
                    a_tally.isA(shape, { "hknpConvex" }, "bhkCharacterControllerShapeManager::convexShapes");
                    a_tally.that(key.radius >= 0.0F && key.radius < 100.0F && key.top.z > key.bottom.z, "bhkCharacterControllerShapeManager::ConvexKey::radius", [&] {
                        return std::format("radius {}, from {} to {}", key.radius, key.bottom.z, key.top.z);
                    });
                    a_tally.isFlag(key.shrinkConvex, "bhkCharacterControllerShapeManager::ConvexKey::shrinkConvex");
                }
            }
            for (std::size_t i = 0; i < std::size(manager->capsuleShapes); ++i) {
                if (const auto* shape = manager->capsuleShapes[i].get()) {
                    const auto& key = manager->capsuleKeys[i];
                    a_tally.isA(shape, { "hknpCapsuleShape", "hknpSphereShape", "hknpConvex" }, "bhkCharacterControllerShapeManager::capsuleShapes");
                    a_tally.that(key.radius > 0.0F && key.radius < 100.0F && std::isfinite(key.from.z) && std::isfinite(key.to.z),
                        "bhkCharacterControllerShapeManager::CapsuleKey::radius",
                        [&] {
                            return std::format("radius {}", key.radius);
                        });
                }
            }
        }

        void files(Tally& a_tally, Context& ctx)
        {
            const auto* streamer = RE::BSSystemFileStreamer::Streamer::GetSingleton();
            a_tally.that(streamer->run, "BSSystemFileStreamer::Streamer::run");
            a_tally.isFlag(streamer->enabled, "BSSystemFileStreamer::Streamer::enabled");
            const auto* first = static_cast<const char*>(streamer->pageMemory);
            a_tally.that(streamer->pageMemoryNext >= first && streamer->pageMemoryNext <= streamer->pageMemoryEnd, "BSSystemFileStreamer::Streamer::pageMemory");
            a_tally.that(streamer->registeredPaths.size() > 0 && streamer->registeredPaths.size() <= streamer->currentID + 1ULL,
                "BSSystemFileStreamer::Streamer::registeredPaths",
                [&] {
                    return std::format("{} paths, the last ID is {}", streamer->registeredPaths.size(), streamer->currentID);
                });
            for (const auto& [path, id] : streamer->registeredPaths) {
                a_tally.that(!path.empty() && id <= streamer->currentID, "BSSystemFileStreamer::Streamer::registeredPaths", [&] {
                    return std::format("'{}' has ID {} of {}", path.c_str(), id, streamer->currentID);
                });
            }
            ctx.note("streamed reads",
                std::format("{} from the cache, {} missed, {} and {} pinned", streamer->servicedFromCache, streamer->misses, streamer->pinHits, streamer->pinMisses));
        }

        void drawing(Tally& a_tally)
        {
            const auto* distant = RE::BSDistantObjectInstanceRenderer::QInstance();
            a_tally.isFlag(distant->enabled, "BSDistantObjectInstanceRenderer::enabled");
            for (const auto& row : distant->worldRotate.entry) {
                const RE::NiPoint3 direction(row.x, row.y, row.z);
                a_tally.that(isUnit(direction), "BSDistantObjectInstanceRenderer::worldRotate", [&] {
                    return std::format("a row of ({}, {}, {})", row.x, row.y, row.z);
                });
            }
            a_tally.isA(distant->material, { "Material" }, "BSDistantObjectInstanceRenderer::material");
            a_tally.that(distant->objectTypes.size() < 10000 && distant->geometryCount < MANY, "BSDistantObjectInstanceRenderer::objectTypes");
            const auto& hands = RE::DrawWorld::GetFirstPersonCullingGroup();
            a_tally.isFlag(hands.useExistingVisibility, "BSCullingGroup::useExistingVisibility");
            a_tally.isFlag(hands.callFadeNodeOnVisible, "BSCullingGroup::callFadeNodeOnVisible");
            a_tally.isFlag(hands.ignorePreCull, "BSCullingGroup::ignorePreCull");
        }

        Step singletons(Context& ctx)
        {
            Tally tally;
            if (const auto* autoWater = RE::BGSAutoWater::GetSingleton()) {
                water(tally, *autoWater);
            }
            if (const auto* manager = RE::BGSDismembermentManager::GetSingleton()) {
                dismemberment(tally, *manager);
            }
            if (auto* data = RE::BGSAnimationSubGraphDataSingleton::GetSingleton()) {
                animations(tally, *data);
            }
            paths(tally);
            visibility(tally, ctx);
            navmesh(tally);
            loaders(tally);
            materials(tally);
            sounds(tally);
            scripts(tally);
            shapes(tally);
            files(tally, ctx);
            drawing(tally);
            return tally.result(ctx);
        }

        struct Theft
        {
            RE::ObjectRefHandle pin;
        };

        /**
         * The player takes three pins of Codsworth's, a unique NPC: the crime that stands in the game's list for it says so, member by member.
         */
        Step crime(Context& ctx)
        {
            constexpr std::uint32_t BOBBY_PIN = 0xA;
            constexpr std::uint32_t CODSWORTH = 0x179FF;
            constexpr std::int32_t PINS = 3;
            auto& run = ctx.state<Theft>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* lists = RE::ProcessLists::GetSingleton();
            auto* pin = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
            auto* owner = RE::TESForm::GetFormByID<RE::TESNPC>(CODSWORTH);
            if (ctx.step() == 0) {
                auto place = player->data.location;
                place.z += 20.0F;
                run.pin = f4cf::game::placeInWorld(*pin, place, 0.0F);
                if (const auto reference = run.pin ? run.pin.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.ownRef(reference->GetFormID());
                    return Step::next();
                }
                return Step::fail("the pin wasn't placed");
            }
            Tally tally;
            const RE::Crime* found = nullptr;
            if (const auto reference = run.pin.get()) {
                RE::BGSObjectInstance instance{ pin, nullptr };
                player->StealAlarm(reference.get(), &instance, PINS, 0, owner, false);
            }
            if (const auto* thefts = lists->globalCrimes[std::to_underlying(RE::PackageNS::CRIME_TYPE::kSteal)]) {
                for (const auto* theft : *thefts) {
                    if (theft && theft->victim == run.pin) {
                        found = theft;
                    }
                }
            }
            tally.that(found != nullptr, "Crime::victim", [] {
                return std::string("no theft in the list has the pin");
            });
            if (found) {
                const auto* calendar = RE::Calendar::GetSingleton();
                tally.that(found->type == RE::PackageNS::CRIME_TYPE::kSteal, "Crime::type");
                tally.that(found->criminal == player->GetActorHandle(), "Crime::criminal");
                tally.that(found->stolenObject == pin && found->stolenCount == PINS, "Crime::stolenObject", [&] {
                    return std::format("{} of {:p}", found->stolenCount, static_cast<const void*>(found->stolenObject));
                });
                tally.that(found->owner == owner, "Crime::owner");
                tally.that(found->crimeNumber + 1 == static_cast<std::uint32_t>(lists->crimeNumber), "Crime::crimeNumber", [&] {
                    return std::format("{}, the next is {}", found->crimeNumber, lists->crimeNumber);
                });
                tally.that(found->crimeDay == calendar->GetDaysPassed() && (found->crimeStamp & 0x1FF) == calendar->GetDay(), "Crime::crimeDay", [&] {
                    return std::format("day {} of {}, stamp {:#x}", found->crimeDay, calendar->GetDaysPassed(), found->crimeStamp);
                });
                const auto value = RE::TESValueForm::GetFormValue(pin, nullptr) * PINS;
                const auto weight = RE::TESWeightForm::GetFormWeight(pin, nullptr) * PINS;
                tally.that(found->value == static_cast<std::uint32_t>(value) && common::fEqual(found->weight, weight), "Crime::value", [&] {
                    return std::format("{} caps and {}, not {} and {}", found->value, found->weight, value, weight);
                });
                tally.isFlag(found->reported, "Crime::reported");
                tally.isFlag(found->guardsResponding, "Crime::guardsResponding");
                tally.isFlag(found->cannotRemove, "Crime::cannotRemove");
                tally.isFlag(found->processed, "Crime::processed");
                tally.isA(found->crimeFaction, { "TESFaction" }, "Crime::crimeFaction");
                tally.that(found->refCount < 100 && found->witnesses.size() < 1000, "Crime::witnesses");
                ctx.note("crime",
                    std::format("number {}, bounty {}, {} witnesses, {} comments", found->crimeNumber, found->crimeGoldAdded, found->witnesses.size(), found->commentCount));
            }
            d_common::removeSettler(ctx, run.pin);
            return tally.result(ctx);
        }
    }

    REBENCH_PROBE("R32", "layouts-singletons", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .description = "objects the engine has one of (water, dismemberment, animation subgraphs, paths, visibility, loaders, materials, sounds, scripts, shapes, the file "
                           "streamer, drawing): their third-batch members against each other and what they have to hold",
        },
        singletons);

    REBENCH_PROBE("R32", "layouts-crime", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .byName = true,
            .description = "a theft of three pins of Codsworth's: the crime in the game's list has the pin, its worth, its owner, the thief and the day. By name, for the "
                           "crime stays",
        },
        crime);
}
