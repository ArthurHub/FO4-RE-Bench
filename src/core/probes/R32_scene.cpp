// Round 32 (R32), the scene and the screen: the world's scene node, the sky, particle systems and special nodes around the
// player, the camera's states, the input handlers and the HUD's widgets.

#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSNiNode.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/BSVisit.h"
#include "RE/Bethesda/HUDComponents.h"
#include "RE/Bethesda/PlayerControls.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/Bethesda/Sky.h"
#include "RE/Bethesda/SkyObject.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/NetImmerse/NiParticleSystem.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32_scene
{
    namespace
    {
        using namespace r32_common;

        /**
         * A node of the scene, by its class.
         */
        void node(Tally& a_tally, RE::NiAVObject& a_object)
        {
            const auto name = className(&a_object);
            if (name == "NiParticleSystem" || name == "NiMeshParticleSystem" || name == "BSStripParticleSystem") {
                auto& system = static_cast<RE::NiParticleSystem&>(a_object);
                a_tally.that(&system.modifiers == &system.GetModifiers(), "NiParticleSystem::modifiers");
                std::uint32_t count = 0;
                for (const auto* item = system.modifiers.head; item && count < 1000; item = item->next) {
                    a_tally.isA(item->element, { "PSys", "Modifier" }, "NiParticleSystem::modifiers", false);
                    ++count;
                }
                a_tally.that(system.modifiers.allocator.size == count, "NiParticleSystem::modifiers, their count", [&] {
                    return std::format("{}, the list has {}", system.modifiers.allocator.size, count);
                });
                a_tally.that(common::fEqual(system.lastTime, system.GetLastUpdateTime()), "NiParticleSystem::lastTime");
                a_tally.that(system.worldSpace == system.IsWorldSpace(), "NiParticleSystem::worldSpace");
                a_tally.isFlag(system.resetSystem, "NiParticleSystem::resetSystem");
                a_tally.isFlag(system.dynamicBounds, "NiParticleSystem::dynamicBounds");
                a_tally.that(system.emitScale >= 0.0F && system.lodEmitScale >= 0.0F && system.lodSizeScale >= 0.0F, "NiParticleSystem::emitScale", [&] {
                    return std::format("{} {} {}", system.emitScale, system.lodEmitScale, system.lodSizeScale);
                });
            } else if (name == "BSLeafAnimNode") {
                const auto& leaf = static_cast<const RE::BSLeafAnimNode&>(a_object);
                a_tally.that(std::isfinite(leaf.leafAmplitude) && std::isfinite(leaf.leafFrequency) && leaf.squaredDistanceToCamera >= 0.0F, "BSLeafAnimNode::leafAmplitude", [&] {
                    return std::format("{} {} {}", leaf.leafAmplitude, leaf.leafFrequency, leaf.squaredDistanceToCamera);
                });
            } else if (name == "BSOrderedNode") {
                a_tally.isFlag(static_cast<const RE::BSOrderedNode&>(a_object).hasStaticBound, "BSOrderedNode::hasStaticBound");
            }
        }

        Step scene(Context& ctx)
        {
            Tally tally;
            const auto* state = RE::BSShaderManager::State::GetSingleton();
            auto* world = state ? state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld) : nullptr;
            if (!world) {
                return Step::fail("no world scene");
            }
            tally.isA(world->cloudSunLight, { "BSLight" }, "ShadowSceneNode::cloudSunLight");
            tally.isA(world->localSunLight, { "BSLight" }, "ShadowSceneNode::localSunLight");
            tally.isA(world->fog.get(), { "BSFogProperty" }, "ShadowSceneNode::fog");
            tally.isFlag(world->alwaysUpdateLights, "ShadowSceneNode::alwaysUpdateLights");
            tally.that(world->visibleNonShadowLights <= world->nonShadowLights.size() + world->specialLights.size(), "ShadowSceneNode::visibleNonShadowLights", [&] {
                return std::format("{} of {} and {}", world->visibleNonShadowLights, world->nonShadowLights.size(), world->specialLights.size());
            });
            tally.that(world->visibleShadowLights <= world->shadowLights.size() + 1, "ShadowSceneNode::visibleShadowLights", [&] {
                return std::format("{} of {}", world->visibleShadowLights, world->shadowLights.size());
            });
            for (const auto* light : world->shadowLightAccumulator) {
                tally.isA(light, { "Shadow" }, "ShadowSceneNode::shadowLightAccumulator");
            }
            RE::BSVisit::TraverseScenegraphObjects(world, [&](RE::NiAVObject* a_object) {
                if (a_object) {
                    node(tally, *a_object);
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            if (const auto* sky = RE::Sky::GetSingleton()) {
                if (const auto* air = sky->atmosphere) {
                    tally.isA(air->atmosphere.get(), { "TriShape" }, "Atmosphere::atmosphere");
                    tally.isA(air->fog.get(), { "BSFogProperty" }, "Atmosphere::fog");
                    tally.isA(air->skyQuadNode.get(), { "Node" }, "Atmosphere::skyQuadNode");
                    tally.isA(air->skyQuad.get(), { "TriShape" }, "Atmosphere::skyQuad");
                    tally.isFlag(air->updateFogDistance, "Atmosphere::updateFogDistance");
                }
                if (const auto* clouds = sky->clouds) {
                    tally.isFlag(clouds->forceUpdate, "Clouds::forceUpdate");
                }
            }
            return tally.result(ctx);
        }

        /**
         * The camera's states by class, and the handlers of the player's controls.
         */
        Step cameraAndControls(Context& ctx)
        {
            Tally tally;
            const auto* camera = RE::PlayerCamera::GetSingleton();
            const auto* controls = RE::PlayerControls::GetSingleton();
            if (!camera || !controls) {
                return Step::fail("no camera or no controls");
            }
            const auto isState = [&](const RE::TESCameraState* a_state) {
                return !a_state || std::ranges::any_of(camera->cameraStates, [&](const auto& a_own) {
                    return a_own.get() == a_state;
                });
            };
            for (const auto& pointer : camera->cameraStates) {
                const auto* state = pointer.get();
                const auto name = className(state);
                if (name == "PlayerCameraTransitionState") {
                    const auto& own = *static_cast<const RE::PlayerCameraTransitionState*>(state);
                    tally.that(isState(own.startState.get()), "PlayerCameraTransitionState::startState");
                    tally.that(isState(own.endState.get()), "PlayerCameraTransitionState::endState");
                    tally.isFlag(own.updateStartState, "PlayerCameraTransitionState::updateStartState");
                    tally.isFlag(own.updateEndState, "PlayerCameraTransitionState::updateEndState");
                } else if (name == "TweenMenuCameraState") {
                    tally.isFlag(static_cast<const RE::TweenMenuCameraState*>(state)->endingState, "TweenMenuCameraState::endingState");
                } else if (name == "FurnitureCameraState") {
                    const auto& own = *static_cast<const RE::FurnitureCameraState*>(state);
                    tally.isFlag(own.useCurrentHeading, "FurnitureCameraState::useCurrentHeading");
                    tally.isFlag(own.previousAllowAutoVanity, "FurnitureCameraState::previousAllowAutoVanity");
                } else if (name == "DialogueCameraState") {
                    const auto& own = *static_cast<const RE::DialogueCameraState*>(state);
                    tally.isA(own.dialogueMidLookAt.get(), { "Node" }, "DialogueCameraState::dialogueMidLookAt");
                    tally.isA(own.dialogueMidGround.get(), { "Node" }, "DialogueCameraState::dialogueMidGround");
                } else if (name == "AutoVanityState") {
                    tally.that(std::isfinite(static_cast<const RE::AutoVanityState*>(state)->autoVanityRotation), "AutoVanityState::autoVanityRotation");
                }
            }
            if (const auto* handler = controls->togglePOVHandler) {
                tally.isFlag(handler->pressRegistered, "TogglePOVHandler::pressRegistered");
                tally.isFlag(handler->nearbyWorkshop, "TogglePOVHandler::nearbyWorkshop");
            }
            if (const auto* handler = controls->runHandler) {
                tally.isFlag(handler->buttonPressed, "RunHandler::buttonPressed");
            }
            return tally.result(ctx);
        }

        /**
         * The widgets of the HUD's menu: what each meter shows, and the compass against the player.
         */
        Step widgets(Context& ctx)
        {
            Tally tally;
            auto* ui = RE::UI::GetSingleton();
            const auto hud = ui && ui->GetMenuOpen<RE::HUDMenu>() ? ui->GetMenu<RE::HUDMenu>() : nullptr;
            if (!hud) {
                return Step::fail("HUDMenu isn't open");
            }
            auto& self = *RE::PlayerCharacter::GetSingleton();
            const auto* values = RE::ActorValue::GetSingleton();
            const auto isTarget = [&](const RE::BSGFxShaderFXTarget& a_target, const std::string_view a_member) {
                tally.isA(&a_target, { "BSGFxShaderFXTarget" }, a_member, false);
            };
            const auto meter = [&](const RE::HUDActorValueMeterBase& a_meter, const RE::ActorValueInfo* a_value, const RE::HUDMeterType a_type, const std::string& a_name) {
                tally.that(a_meter.actorValue == a_value, "HUDActorValueMeterBase::actorValue, " + a_name);
                isTarget(a_meter.meterBarInternal, "HUDActorValueMeterBase::meterBarInternal");
                isTarget(a_meter.meterBar, "HUDMeterBase::meterBar");
                tally.isFlag(a_meter.meterBarFlashing, "HUDActorValueMeterBase::meterBarFlashing");
                tally.that(a_meter.meterType == a_type, "HUDMeter::meterType, " + a_name, [&] {
                    return std::format("{}, expected {}", std::to_underlying(a_meter.meterType), std::to_underlying(a_type));
                });
                tally.isFlag(a_meter.forceSetPercent, "HUDMeter::forceSetPercent");
                tally.that(std::isfinite(a_meter.percent) && a_meter.displayMilliseconds < 600000, "HUDMeter::percent, " + a_name, [&] {
                    return std::format("{} %, shown for {} ms", a_meter.percent, a_meter.displayMilliseconds);
                });
                ctx.note(a_name, std::format("the bar shows {} %, the player has {}", a_meter.percent, self.GetActorValue(*a_value)));
            };
            for (const auto& object : hud->hudObjects) {
                const auto* widget = object.get();
                const auto name = className(widget);
                if (name == "HUDPlayerHealthMeter") {
                    const auto& own = *static_cast<const RE::HUDPlayerHealthMeter*>(widget);
                    meter(own, values->health, RE::HUDMeterType::kHealth, "health");
                    isTarget(own.radsBar, "HUDPlayerHealthMeter::radsBar");
                } else if (name == "HUDActionPointMeter") {
                    const auto& own = *static_cast<const RE::HUDActionPointMeter*>(widget);
                    meter(own, values->actionPoints, RE::HUDMeterType::kActionPoints, "action points");
                    isTarget(own.actionPointSegments, "HUDActionPointMeter::actionPointSegments");
                    tally.isFlag(own.suppressLowAPSoundEffect, "HUDActionPointMeter::suppressLowAPSoundEffect");
                } else if (name == "HUDCompass") {
                    const auto& own = *static_cast<const RE::HUDCompass*>(widget);
                    isTarget(own.compassBar, "HUDCompassBase::compassBar");
                    isTarget(own.compassBackground, "HUDCompassBase::compassBackground");
                    isTarget(own.questMask, "HUDCompassBase::questMask");
                    isTarget(own.questMarkerHolder, "HUDCompassBase::questMarkerHolder");
                    isTarget(own.otherMask, "HUDCompassBase::otherMask");
                    isTarget(own.otherMarkerHolder, "HUDCompassBase::otherMarkerHolder");
                    tally.that(own.compassRadius > 0.0F && own.compassRadius < 2000.0F, "HUDCompassBase::compassRadius", [&] {
                        return std::to_string(own.compassRadius);
                    });
                    ctx.note("compass", std::format("direction {}, the player's heading {}", own.compassDirection, self.data.angle.z));
                } else if (name == "HUDExperienceMeter") {
                    const auto& own = *static_cast<const RE::HUDExperienceMeter*>(widget);
                    isTarget(own.xpBar, "HUDExperienceMeter::xpBar");
                    isTarget(own.levelUpText, "HUDExperienceMeter::levelUpText");
                    tally.isFlag(own.showingSyncedXP, "HUDExperienceMeter::showingSyncedXP");
                } else if (name == "HUDAmmoCounter") {
                    const auto& own = *static_cast<const RE::HUDAmmoCounter*>(widget);
                    if (own.currentClipCount.has_value() && self.GetWeaponMagicDrawn()) {
                        const auto loaded = self.GetCurrentAmmoCount(RE::BGSEquipIndex{ 0 });
                        tally.that(own.currentClipCount.value() == loaded, "HUDAmmoCounter::currentClipCount", [&] {
                            return std::format("{}, the weapon has {}", own.currentClipCount.value(), loaded);
                        });
                    }
                } else if (name == "HUDCrosshair") {
                    const auto& own = *static_cast<const RE::HUDCrosshair*>(widget);
                    tally.that(own.screenWidth >= 0.0F && own.minRadius <= own.maxRadius, "HUDCrosshair::screenWidth", [&] {
                        return std::format("{}, radius {} to {}", own.screenWidth, own.minRadius, own.maxRadius);
                    });
                }
            }
            return tally.result(ctx);
        }
    }

    REBENCH_PROBE("R32", "layouts-scene", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the world's scene node: its suns, fog and light counts, the particle systems and leaf nodes below it, the sky's atmosphere",
        },
        scene);

    REBENCH_PROBE("R32", "layouts-camera-controls", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the camera's states: a transition's two ends are states of the camera, the flags are flags; the point-of-view and run handlers",
        },
        cameraAndControls);

    REBENCH_PROBE("R32", "layouts-hud", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "HUDMenu's widgets (VR's menu has none, there it skips): the meters' actor values, the compass, the ammo counter against the weapon",
        },
        widgets);
}
