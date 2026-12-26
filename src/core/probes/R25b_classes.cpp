// Round 25b (R25b): classes FO4-CommonLib didn't have: the story events, the HUD's models, the light factory's parameters,
// effect shader data, connect points, navmesh infos, segment data, particle systems and the movie player's state.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <string_view>

#include "RE/Bethesda/BGSStoryEventManager.h"
#include "RE/Bethesda/BSGeometrySegmentData.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/HUDComponents.h"
#include "RE/Bethesda/MoviePlayer.h"
#include "RE/Bethesda/NavMeshInfoMap.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiPSysModifier.h"
#include "RE/NetImmerse/NiParticleSystem.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r25b_classes
{
    namespace
    {
        using namespace d_common;
        using RE::BSVisit::BSVisitControl;

        bool isNear(const float a_left, const float a_right, const float a_tolerance = 0.001f)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        /**
         * Calls a_visit for every node and geometry of the player's cell, until it answers false.
         */
        void forCellObjects(const std::function<bool(RE::NiAVObject*)>& a_visit)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player ? player->parentCell : nullptr;
            if (!cell) {
                return;
            }
            bool goOn = true;
            for (const auto& reference : cell->references) {
                auto* root = goOn && reference ? reference->Get3D() : nullptr;
                if (root) {
                    RE::BSVisit::TraverseScenegraphObjects(root, [&](RE::NiAVObject* a_object) {
                        goOn = goOn && a_visit(a_object);
                        return goOn ? BSVisitControl::kContinue : BSVisitControl::kStop;
                    });
                }
            }
        }

        // ---------------------------------------------------------------------------------------------- story events

        /**
         * How many bytes an event struct needs for a_members: each value on its own alignment, in the order of the list.
         */
        std::size_t bytesOf(const RE::BSTArray<RE::BGSStoryEventMember>& a_members)
        {
            using Type = RE::BGSStoryEventMember::DATA_TYPE;
            std::size_t end = 0;
            for (const auto& member : a_members) {
                const std::size_t size = member.type == Type::kReference || member.type == Type::kValue ? 4 : 8;
                end = ((end + size - 1) & ~(size - 1)) + size;
            }
            return end;
        }

        /**
         * One event struct against what the game registered under its index: the four-letter code, and room for each value.
         */
        template <class T>
        std::string check(const RE::BGSStoryEventManager& a_manager, const std::string_view a_code, std::string& a_seen)
        {
            const auto index = T::EVENT_INDEX();
            if (index >= a_manager.registeredEventArray.size()) {
                return std::format("{}: index {} of {}", a_code, index, a_manager.registeredEventArray.size());
            }
            const auto& event = a_manager.registeredEventArray[index];
            std::string code(4, ' ');
            std::memcpy(code.data(), &event.code, 4);
            const auto bytes = event.members ? bytesOf(*event.members) : 0;
            a_seen += std::format("{} \"{}\" {} values, {} of {} bytes; ", code, event.name.c_str(), event.members ? event.members->size() : 0, bytes, sizeof(T));
            if (code != a_code) {
                return std::format("index {} is {}, not {}", index, code, a_code);
            }
            return bytes <= sizeof(T) ? "" : std::format("{} needs {} bytes, the struct has {}", a_code, bytes, sizeof(T));
        }

        Step storyEvents(Context& ctx)
        {
            const auto* manager = RE::BGSStoryEventManager::GetSingleton();
            if (!manager) {
                return Step::fail("no story event manager");
            }
            std::string seen;
            std::string wrong;
            for (const auto& event : manager->registeredEventArray) {
                if (!event.members) {
                    continue;
                }
                for (const auto& member : *event.members) {
                    if (member.type.underlying() < 0 || member.type.underlying() > 4 || member.name.empty()) {
                        wrong = std::format("a value of \"{}\" has the type {} and the name \"{}\"", event.name.c_str(), member.type.underlying(), member.name.c_str());
                    }
                }
            }
            for (const auto& result : {
                     check<RE::BGSCraftItemEvent>(*manager, "CRFT", seen),
                     check<RE::BGSHackTerminal>(*manager, "HACK", seen),
                     check<RE::BGSPickPocketEvent>(*manager, "PICK", seen),
                     check<RE::BGSPickLockEvent>(*manager, "LOCK", seen),
                     check<RE::BGSAssaultActorEvent>(*manager, "ASSU", seen),
                     check<RE::BGSKillActorEvent>(*manager, "KILL", seen),
                     check<RE::BGSTriggerMineExplosionEvent>(*manager, "TMEE", seen),
                     check<RE::BGSAddToPlayerInventoryEvent>(*manager, "AIPL", seen),
                     check<RE::BGSArrestEvent>(*manager, "ARRT", seen),
                     check<RE::BGSAttractionObject>(*manager, "AOBJ", seen),
                     check<RE::BGSBribeNPCEvent>(*manager, "BRIB", seen),
                     check<RE::BGSCastMagicEvent>(*manager, "CAST", seen),
                     check<RE::BGSChangeLocationEvent>(*manager, "CLOC", seen),
                     check<RE::BGSClearLocationEvent>(*manager, "CLRL", seen),
                     check<RE::BGSCrimeGoldEvent>(*manager, "ADCR", seen),
                     check<RE::BGSCureEvent>(*manager, "CURE", seen),
                     check<RE::BGSDialogueEvent>(*manager, "ADIA", seen),
                     check<RE::BGSDiscoverDeadBodyEvent>(*manager, "DEAD", seen),
                     check<RE::BGSEscapeJailEvent>(*manager, "ESJA", seen),
                     check<RE::BGSFavorEvent>(*manager, "AFAV", seen),
                     check<RE::BGSFlatterNPCEvent>(*manager, "FLAT", seen),
                     check<RE::BGSHelloEvent>(*manager, "AHEL", seen),
                     check<RE::BGSIncreaseLevelEvent>(*manager, "LEVL", seen),
                     check<RE::BGSInfectionEvent>(*manager, "INFC", seen),
                     check<RE::BGSIntimidateNPCEvent>(*manager, "INTM", seen),
                     check<RE::BGSIronSights>(*manager, "IRON", seen),
                     check<RE::BGSJailEvent>(*manager, "JAIL", seen),
                     check<RE::BGSLocationLoadedStoryEvent>(*manager, "LCLD", seen),
                     check<RE::BGSNewVoicePowerEvent>(*manager, "NVPE", seen),
                     check<RE::BGSOnActorAttachEvent>(*manager, "OAAT", seen),
                     check<RE::BGSPayFine>(*manager, "PFIN", seen),
                     check<RE::BGSPlayerGetsFavorEvent>(*manager, "PRFV", seen),
                     check<RE::BGSRelationshipChangeRankEvent>(*manager, "CHRR", seen),
                     check<RE::BGSRemoveFromPlayerEvent>(*manager, "REMP", seen),
                     check<RE::BGSScriptEvent>(*manager, "SCPT", seen),
                     check<RE::BGSServedTime>(*manager, "STIJ", seen),
                     check<RE::BGSStartQuestEvent>(*manager, "QSTR", seen),
                     check<RE::BGSTrespassEvent>(*manager, "TRES", seen),
                 }) {
                if (!result.empty()) {
                    wrong = result;
                }
            }
            ctx.note("events", std::format("{} registered", manager->registeredEventArray.size()));
            ctx.note("checked", seen);
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }

        REBENCH_PROBE("R25b", "classes-story-events", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the registered story events read as names, types and codes, and all 38 event structs against the codes and values the game registered",
            },
            storyEvents);

        // --------------------------------------------------------------------------------------------- the HUD models

        Step hudModels(Context& ctx)
        {
            auto* data = RE::HUDDataModel::GetSingleton();
            if (!data) {
                return Step::skip("no HUD data model yet");
            }
            std::string wrong;
            const auto isClass = [&](const void* a_object, const std::string_view a_name) {
                if (const auto name = className(a_object); name != a_name) {
                    wrong += std::format("{} is a {}; ", a_name, name);
                }
            };
            isClass(data->GetRadiationModel(), "HUDRadiationModel");
            isClass(data->GetExplosivesModel(), "HUDExplosivesDataModel");
            isClass(data->GetMessagesModel(), "HUDMessagesModel");
            isClass(data->GetPerkVaultBoyModel(), "HUDPerkVaultBoyModel");
            isClass(data->GetNotificationsModel(), "HUDNotificationsModel");
            isClass(data->GetActiveEffectsModel(), "HUDActiveEffectsModel");
            // the two without a vtable begin with a value source and a value sink
            const auto ammo = className(data->GetAmmoCountModel());
            const auto target = className(data->GetTargetHealthModel());
            if (!ammo.contains("PlayerAmmoCountEvent") || !target.contains("VATSCommandTargetEvent")) {
                wrong += std::format("the ammo model begins with {}, the target model with {}; ", ammo, target);
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            const auto& health = *data->GetTargetHealthModel();
            const auto& radiation = *data->GetRadiationModel();
            const auto& effects = *data->GetActiveEffectsModel();
            const auto& notes = *data->GetNotificationsModel();
            ctx.note("target", std::format("type {}, timer {}", health.currentTargetType, health.displayTimer.isActive));
            ctx.note("radiation",
                std::format("sound \"{}\", {} tiers, tier {}, {} + {} effects",
                    radiation.currentSoundName.c_str() ? radiation.currentSoundName.c_str() : "",
                    radiation.soundTierThresholds.size(),
                    radiation.currentSoundTier,
                    radiation.environmentalDamage.size(),
                    radiation.ingestionDamage.size()));
            ctx.note("lists", std::format("{} active effects, {} notifications", effects.activeEffects.size(), notes.notifications.size()));
            {
                RE::BSAutoLock lock{ data->GetCompassMarkersLock() };
                const auto& compass = *data->GetCompassMarkers();
                ctx.note("compass", std::format("{} location indices, at {}", compass.locationIndices.size(), compass.locationUpdateIndex));
                if (compass.locationIndices.size() > 0x10000) {
                    wrong += "the compass's indices don't read as a list; ";
                }
            }
            if (health.currentTargetType < 0 || health.currentTargetType > 3 || radiation.soundTierThresholds.size() > 26 || effects.activeEffects.size() > 4096 ||
                notes.notifications.size() > 4096) {
                wrong += "a count or the target's type is out of range; ";
            } else {
                for (std::uint32_t i = 1; i < radiation.soundTierThresholds.size(); ++i) {
                    if (radiation.soundTierThresholds[i] < radiation.soundTierThresholds[i - 1]) {
                        wrong += "the radiation tiers don't rise; ";
                        break;
                    }
                }
            }
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }

        REBENCH_PROBE("R25b", "classes-hud-models", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "HUDDataModel's getters: each model's class by RTTI, its counts in range, the radiation tiers rising, the compass's list under its lock",
            },
            hudModels);

        // ------------------------------------------------------------------------------------------- the light factory

        struct OwnLight
        {
            RE::NiPointer<RE::NiLight> copy;
            RE::NiPointer<RE::BSLight> own;
            std::uint64_t since = 0;
        };

        bool holds(const auto& a_lights, const RE::BSLight* a_light)
        {
            for (const auto& light : a_lights) {
                if (light.get() == a_light) {
                    return true;
                }
            }
            return false;
        }

        /**
         * A spot of the probe's own through AddLightWithParams: each parameter in the light's own member, the light queued, then
         * taken out again.
         */
        Step lightParams(Context& ctx)
        {
            auto& state = ctx.state<OwnLight>();
            auto* scene = RE::BSShaderManager::State::GetSingleton()->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld);
            if (!scene) {
                return Step::fail("no world scene node");
            }
            if (state.own) {
                // the scene files the queued light and its removal in the frames that follow
                if (ctx.frame() - state.since < 60) {
                    return Step::next();
                }
                return holds(scene->nonShadowLights, state.own.get()) ? Step::fail("the light is still in the scene") : Step::pass();
            }
            RE::NiPointer<RE::NiLight> light;
            for (const auto& entry : scene->nonShadowLights) {
                if (entry && entry->light && className(entry->light.get()) == "NiPointLight") {
                    light = entry->light;
                    break;
                }
            }
            if (!light) {
                return Step::skip("the scene has no point light to copy");
            }
            state.copy.reset(static_cast<RE::NiLight*>(light->Clone()));
            if (!state.copy) {
                return Step::fail("the light wasn't cloned");
            }
            state.copy->world = light->world;

            RE::ShadowSceneNode::LightParams params;
            params.portalStrict = true;
            params.affectWater = false;
            params.fieldOfView = 1.2f;
            params.falloffExponent = 2.0f;
            params.radius = 300.0f;
            params.specular = false;
            params.ignoreRim = true;
            params.shape = RE::BSLight::Shape::kSpot;
            state.own.reset(scene->AddLightWithParams(state.copy.get(), params));
            state.since = ctx.frame();
            if (!state.own || className(state.own.get()) != "BSLight" || state.own->light != state.copy) {
                return Step::fail("no BSLight around the light came back");
            }
            const auto& own = *state.own;
            const bool isQueued = holds(scene->queuedLightAdditions, state.own.get());
            ctx.note("light",
                std::format("shape {}, falloff {}, cos half angle {}, queued {}, specular {}, rim off {}, land {}, water {}, strict {}",
                    own.shape.underlying(),
                    own.spot.falloffExponent,
                    own.spot.cosHalfAngle,
                    isQueued,
                    own.specular,
                    own.ignoreRim,
                    own.affectLand,
                    own.affectWater,
                    own.portalStrict));
            const bool fits = own.shape == RE::BSLight::Shape::kSpot && isNear(own.spot.falloffExponent, 2.0f) && isNear(own.spot.cosHalfAngle, std::cos(0.6f)) && !own.specular &&
                              own.ignoreRim && !own.ignoreRoughness && own.affectLand && !own.affectWater && own.lodFade && own.portalStrict && !own.dynamicLight &&
                              !own.ambientLight && !own.attenuationOnly && !own.lensFlare && !own.goboTexture;
            scene->RemoveLight(state.own);
            if (!fits || !isQueued) {
                return Step::fail(fits ? "the light isn't in the queue" : "a member of the light isn't its parameter");
            }
            return Step::next();
        }

        REBENCH_PROBE("R25b", "classes-light-params", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 200,
                .description = "ShadowSceneNode::AddLightWithParams with a copy of a scene light: a spot whose members hold the parameters given, queued, then removed",
            },
            lightParams);

        // ------------------------------------------------------------------------------------------ effect shader data

        Step effectShaderData(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* root = player ? player->Get3D(false) : nullptr;
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!root || !handler) {
                return Step::skip("the player has no third person 3D");
            }
            std::uint32_t tried = 0;
            for (auto* form : handler->GetFormArray<RE::TESEffectShader>()) {
                if (!form || tried == 20) {
                    continue;
                }
                ++tried;
                auto* data = form->CreateEffectShaderData(root, nullptr, nullptr, nullptr);
                if (!data) {
                    return Step::fail(std::format("{:X} gave no data", form->GetFormID()));
                }
                const auto references = data->refCount;
                const bool fits = isNear(data->edgeExponent, form->data.edgeExponentValue) && isNear(data->uScale, form->data.fillTextureUScale) &&
                                  isNear(data->vScale, form->data.fillTextureVScale) && data->boundDiameter >= 0.0f;
                if (tried == 1 || references != 1 || !fits) {
                    ctx.note(std::format("effect {:X}", form->GetFormID()),
                        std::format("references {}, edge {} / {}, scale {} {} / {} {}, blend {} {}, bound {}",
                            references,
                            data->edgeExponent,
                            form->data.edgeExponentValue,
                            data->uScale,
                            data->vScale,
                            form->data.fillTextureUScale,
                            form->data.fillTextureVScale,
                            data->sourceBlend.underlying(),
                            data->destinationBlend.underlying(),
                            data->boundDiameter));
                }
                if (references != 1) {
                    return Step::fail("the data hasn't one reference");
                }
                data->shaderTexture.reset();
                data->paletteTexture.reset();
                data->blockOutTexture.reset();
                RE::free(data);
                if (!fits) {
                    return Step::fail("a value isn't the form's");
                }
            }
            ctx.note("effect shaders", std::to_string(tried));
            return tried ? Step::pass() : Step::fail("no effect shader is loaded");
        }

        REBENCH_PROBE("R25b", "classes-effect-shader-data", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 30,
                .description =
                    "TESEffectShader::CreateEffectShaderData for the player's 3D with up to 20 effect shaders: one reference, the edge exponent and the texture scale of the form",
            },
            effectShaderData);

        // --------------------------------------------------------------------------------------------- connect points

        Step connectPoints(Context& ctx)
        {
            std::uint32_t objects = 0;
            std::uint32_t points = 0;
            std::string wrong;
            std::string first;
            const auto visit = [&](RE::NiAVObject* a_object) {
                auto* parents = a_object->GetExtraData<RE::BSConnectPoint::Parents>("CPA");
                if (!parents || className(parents) != "BSConnectPoint::Parents") {
                    return true;
                }
                ++objects;
                auto& list = parents->points;
                if (list.empty() || list.size() > 1024) {
                    wrong = std::format("a list of {} points", list.size());
                    return false;
                }
                for (const auto& point : list) {
                    ++points;
                    const auto& turn = point->rotation;
                    const float length = turn.w * turn.w + turn.x * turn.x + turn.y * turn.y + turn.z * turn.z;
                    if (!isNear(length, 1.0f, 0.01f) || point->name.empty() || !(point->scale > 0.0f && point->scale < 100.0f)) {
                        wrong = std::format("\"{}\": quaternion length {}, scale {}", point->name.c_str(), length, point->scale);
                        return false;
                    }
                    if (first.empty()) {
                        first = std::format("\"{}\" on \"{}\" at ({}, {}, {})",
                            point->name.c_str(),
                            point->parent.c_str(),
                            point->translation.x,
                            point->translation.y,
                            point->translation.z);
                    }
                }
                return true;
            };
            if (auto* own = RE::PlayerCharacter::GetSingleton()->Get3D()) {
                RE::BSVisit::TraverseScenegraphObjects(own, [&](RE::NiAVObject* a_object) {
                    return visit(a_object) ? BSVisitControl::kContinue : BSVisitControl::kStop;
                });
            }
            if (wrong.empty()) {
                forCellObjects(visit);
            }
            ctx.note("connect points", std::format("{} in {} models; the first {}", points, objects, first));
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return points ? Step::pass() : Step::skip("nothing in the cell has connect points");
        }

        REBENCH_PROBE("R25b", "classes-connect-points", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 30,
                .description = "the connect points of the cell's models: each has a name, a rotation of length 1 and a scale",
            },
            connectPoints);

        // ---------------------------------------------------------------------------------------------- navmesh infos

        Step navMeshInfos(Context& ctx)
        {
            const auto* tes = RE::TES::GetSingleton();
            auto* map = tes ? tes->navMeshInfoMap : nullptr;
            if (!map) {
                return Step::fail("TES has no navmesh info map");
            }
            RE::BSAutoReadLock lock{ map->mapLock };
            std::uint32_t seen = 0;
            std::uint32_t loaded = 0;
            std::uint32_t edges = 0;
            for (const auto& [id, info] : map->infoMap) {
                if (!info) {
                    continue;
                }
                ++seen;
                loaded += info->navMesh ? 1 : 0;
                edges += info->numAdjacentMeshes;
                const auto& at = info->approxLocation;
                if (info->navMeshID != id || !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z) ||
                    !(info->preferredPart >= 0.0f && info->preferredPart <= 1.0f) || info->numPreferredMeshes > info->numAdjacentMeshes ||
                    (info->numAdjacentMeshes && !info->adjacentMeshes)) {
                    return Step::fail(std::format("{:X}: ID {:X}, at ({}, {}, {}), preferred {}, {} of {} meshes",
                        id,
                        info->navMeshID,
                        at.x,
                        at.y,
                        at.z,
                        info->preferredPart,
                        info->numPreferredMeshes,
                        info->numAdjacentMeshes));
                }
                if (seen == 20000) {
                    break;
                }
            }
            ctx.note("navmesh infos", std::format("{} of {}, {} with a loaded navmesh, {} edges to others", seen, map->infoMap.size(), loaded, edges));
            return seen ? Step::pass() : Step::fail("the map is empty");
        }

        REBENCH_PROBE("R25b", "classes-navmesh-infos", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 60,
                .description = "NavMeshInfoMap's infos: each under its own ID, a finite place, the preferred part from 0 to 1, no more preferred meshes than all",
            },
            navMeshInfos);

        // ---------------------------------------------------------------------------------------- segments' shared data

        Step segmentShared(Context& ctx)
        {
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D(false);
            if (!root) {
                return Step::skip("the player has no third person 3D");
            }
            std::uint32_t shapes = 0;
            std::string wrong;
            std::string first;
            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geometry) {
                auto* segments = a_geometry->GetSegmentData();
                const auto* shared = segments ? segments->sharedData : nullptr;
                if (!shared) {
                    return BSVisitControl::kContinue;
                }
                ++shapes;
                const std::int32_t references = shared->refCount;
                if (first.empty()) {
                    first = std::format("\"{}\", {} / {} segments, {} references", shared->fileName.c_str(), shared->numSegments, shared->totalSegments, references);
                }
                if (references <= 0 || shared->numSegments != segments->numSegments || shared->totalSegments != segments->totalSegments) {
                    wrong = std::format("\"{}\": {} / {} segments, the geometry has {} / {}",
                        a_geometry->name.c_str(),
                        shared->numSegments,
                        shared->totalSegments,
                        segments->numSegments,
                        segments->totalSegments);
                    return BSVisitControl::kStop;
                }
                for (std::uint32_t i = 0; i < shared->numSegments; ++i) {
                    if (const auto start = shared->segmentStarts[i];
                        start >= shared->totalSegments || shared->perSegment[start].userIndex != segments->GetUserIndex(i, RE::BSGeometrySegmentData::kWholeSegment)) {
                        wrong = std::format("\"{}\": segment {} starts at {}, its number isn't GetUserIndex's", a_geometry->name.c_str(), i, start);
                        return BSVisitControl::kStop;
                    }
                }
                return BSVisitControl::kContinue;
            });
            ctx.note("shapes with shared data", std::format("{}; the first {}", shapes, first));
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return shapes ? Step::pass() : Step::skip("nothing of the player's 3D has segments with shared data");
        }

        REBENCH_PROBE("R25b", "classes-segment-shared", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "the shared segment data of the player's shapes: the counts of their own segment data, and each segment's number as GetUserIndex gives it",
            },
            segmentShared);

        // ------------------------------------------------------------------------------------------- particle systems

        Step particles(Context& ctx)
        {
            std::map<std::string, std::uint32_t> kinds;
            std::uint32_t systems = 0;
            std::uint32_t inWorld = 0;
            std::string wrong;
            forCellObjects([&](RE::NiAVObject* a_object) {
                const auto name = className(a_object);
                if (name != "NiParticleSystem" && name != "BSStripParticleSystem" && name != "NiMeshParticleSystem") {
                    return true;
                }
                auto* system = static_cast<RE::NiParticleSystem*>(a_object);
                ++systems;
                inWorld += system->IsWorldSpace() ? 1 : 0;
                if (const auto data = className(system->GetParticlesData()); !data.ends_with("PSysData")) {
                    wrong = std::format("\"{}\": the particles are a {}", system->name.c_str(), data);
                    return false;
                }
                std::uint32_t count = 0;
                const auto& list = system->GetModifiers();
                for (const auto* item = list.head; item && count < 256; item = item->next) {
                    ++count;
                    const auto modifier = className(item->element);
                    ++kinds[modifier];
                    if (!modifier.contains("PSys")) {
                        wrong = std::format("\"{}\": a modifier is a {}", system->name.c_str(), modifier);
                        return false;
                    }
                }
                if (count != list.allocator.size || std::isnan(system->GetLastUpdateTime())) {
                    wrong = std::format("\"{}\": {} modifiers of {}, last update {}", system->name.c_str(), count, list.allocator.size, system->GetLastUpdateTime());
                    return false;
                }
                return true;
            });
            std::string text;
            for (const auto& [name, count] : kinds) {
                text += std::format("{} {}, ", count, name);
            }
            ctx.note("particle systems", std::format("{}, {} in world space; {}", systems, inWorld, text));
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return systems ? Step::pass() : Step::skip("no particle system in the cell");
        }

        REBENCH_PROBE("R25b", "classes-particles", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 60,
                .description = "the cell's particle systems: their data and modifiers by RTTI, the modifiers' count",
            },
            particles);

        // ------------------------------------------------------------------------------------------- the movie player

        /**
         * Plays the main menu's movie in the background for a frame, through settings the probe fills itself.
         */
        Step moviePlayer(Context& ctx)
        {
            auto* player = RE::MoviePlayer::GetSingleton();
            if (!player) {
                return Step::fail("no movie player");
            }
            if (ctx.step() == 0) {
                if (player->GetCurrentMovie() || player->IsPlayingSequence()) {
                    return Step::skip("a movie plays already");
                }
                RE::Movie::PlaybackSettings settings;
                settings.language = 1;
                settings.name = "MainMenuLoop.bk2";
                settings.flags.set(RE::Movie::PlaybackSettings::Flag::kLoop);
                if (!player->PlayBackground(settings)) {
                    return player->GetCurrentMovie() ? Step::fail("a movie that didn't open is still there") : Step::skip("MainMenuLoop.bk2 didn't open");
                }
                auto* movie = player->GetCurrentMovie();
                if (className(movie) != "Movie" || movie->GetState() != RE::Movie::State::kPlayingInBackground || player->IsStopRequested() || player->GetPausedMovie()) {
                    const auto name = className(movie);
                    player->Stop();
                    return Step::fail(std::format("the current movie is a {} in another state", name));
                }
                return Step::next();
            }
            const auto* movie = player->GetCurrentMovie();
            if (!movie) {
                return Step::fail("the movie is gone");
            }
            ctx.note("movie", std::format("state {}, frame {}", std::to_underlying(movie->GetState()), movie->GetFrame()));
            player->RequestStop();
            const bool isAsked = player->IsStopRequested();
            player->Stop();
            return isAsked && !player->GetCurrentMovie() ? Step::pass() : Step::fail("the request or the stop left no trace");
        }

        REBENCH_PROBE("R25b", "classes-movie-player", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "MoviePlayer::PlayBackground with the probe's own settings: the current movie, its state and the stop request; the movie ends in the next frame",
            },
            moviePlayer);
    }
}
