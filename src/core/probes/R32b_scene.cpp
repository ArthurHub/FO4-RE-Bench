// Round 32 (R32), second batch, the scene graph: particle modifiers and their data, controllers and interpolators with their
// keys, extra data, bounds and the special shapes and nodes, in the loaded world and in the models of the game's own effects.

#include <set>

#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSModelDB.h"
#include "RE/Bethesda/BSMultiBound.h"
#include "RE/Bethesda/BSNiNode.h"
#include "RE/Bethesda/BSProceduralLightningController.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BSSkin.h"
#include "RE/Bethesda/BSVisit.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/NetImmerse/NiBSplineData.h"
#include "RE/NetImmerse/NiBoolData.h"
#include "RE/NetImmerse/NiController.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiInterpolator.h"
#include "RE/NetImmerse/NiPSysCollider.h"
#include "RE/NetImmerse/NiPSysModifier.h"
#include "RE/NetImmerse/NiParticleSystem.h"
#include "RE/NetImmerse/NiParticlesData.h"
#include "RE/NetImmerse/NiPosData.h"
#include "RE/NetImmerse/NiRotData.h"
#include "RE/NetImmerse/NiTimeController.h"
#include "RE/NetImmerse/NiTransformData.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32b_scene
{
    namespace
    {
        using namespace r32_common;

        // the kinds of key there are: linear, quadratic, TCB, Euler and step, 0 for none
        constexpr std::uint32_t LAST_KEY_TYPE = 5;

        bool isAmount(const float a_value)
        {
            return std::isfinite(a_value) && a_value >= 0.0F;
        }

        bool isPoint(const RE::NiPoint3& a_point)
        {
            return std::isfinite(a_point.x) && std::isfinite(a_point.y) && std::isfinite(a_point.z);
        }

        /**
         * A list of keys: there is one exactly when their number isn't 0, and then a type and a size.
         */
        void keys(Tally& a_tally, const std::uint32_t a_count, const void* a_keys, const std::uint32_t a_type, const std::uint8_t a_size, const std::string_view a_member)
        {
            a_tally.that((a_count != 0) == (a_keys != nullptr) && a_count < 0x10000 && (a_count == 0 || (a_type <= LAST_KEY_TYPE && a_size >= 4 && a_size <= 0x80)), a_member, [&] {
                return std::format("{} keys at {:p}, type {}, {} bytes each", a_count, a_keys, a_type, a_size);
            });
        }

        template <class T>
        void simpleKeys(Tally& a_tally, const RE::NiObject* a_data, const std::string& a_class)
        {
            a_tally.isA(a_data, { a_class }, a_class + ", by its owner");
            if (a_data && className(a_data) == a_class) {
                const auto& data = *static_cast<const T*>(a_data);
                keys(a_tally, data.numKeys, data.keys, data.keyType, data.keySize, a_class + "::keys");
            }
        }

        void interpolator(Tally& a_tally, const RE::NiInterpolator* a_interpolator, int a_depth = 0);

        void blendInterpolator(Tally& a_tally, const RE::NiBlendInterpolator& a_blend, const int a_depth)
        {
            a_tally.that(a_blend.interpCount <= a_blend.arraySize || a_blend.arraySize == 0, "NiBlendInterpolator::interpCount", [&] {
                return std::format("{} of {}", a_blend.interpCount, a_blend.arraySize);
            });
            a_tally.that(a_blend.singleIdx == 0xFF || a_blend.arraySize == 0 || a_blend.singleIdx < a_blend.arraySize, "NiBlendInterpolator::singleIdx", [&] {
                return std::format("{} of {}", a_blend.singleIdx, a_blend.arraySize);
            });
            a_tally.isA(a_blend.singleInterpolator, { "Interpolator" }, "NiBlendInterpolator::singleInterpolator");
            a_tally.that(isAmount(a_blend.weightThreshold), "NiBlendInterpolator::weightThreshold");
            interpolator(a_tally, a_blend.singleInterpolator, a_depth + 1);
        }

        void splineInterpolator(Tally& a_tally, const RE::NiBSplineInterpolator& a_spline)
        {
            a_tally.that(a_spline.startTime <= a_spline.endTime, "NiBSplineInterpolator::startTime", [&] {
                return std::format("{} to {}", a_spline.startTime, a_spline.endTime);
            });
            a_tally.isA(a_spline.splineData.get(), { "NiBSplineData" }, "NiBSplineInterpolator::splineData");
            a_tally.isA(a_spline.basisData.get(), { "NiBSplineBasisData" }, "NiBSplineInterpolator::basisData");
            if (const auto* data = a_spline.splineData.get()) {
                a_tally.that((data->numControlPoints != 0) == (data->controlPoints != nullptr), "NiBSplineData::controlPoints");
                a_tally.that((data->numCompactControlPoints != 0) == (data->compactControlPoints != nullptr), "NiBSplineData::compactControlPoints");
            }
        }

        void transformInterpolator(Tally& a_tally, const RE::NiTransformInterpolator& a_transform)
        {
            a_tally.isFlag(a_transform.pose, "NiTransformInterpolator::pose");
            a_tally.isA(a_transform.data.get(), { "NiTransformData" }, "NiTransformInterpolator::data");
            const auto* data = a_transform.data.get();
            if (!data) {
                return;
            }
            a_tally.that(data->numRotationKeys == 0 || a_transform.lastRotIdx < data->numRotationKeys, "NiTransformInterpolator::lastRotIdx");
            a_tally.that(data->numTranslationKeys == 0 || a_transform.lastTransIdx < data->numTranslationKeys, "NiTransformInterpolator::lastTransIdx");
            a_tally.that(data->numScaleKeys == 0 || a_transform.lastScaleIdx < data->numScaleKeys, "NiTransformInterpolator::lastScaleIdx");
            keys(a_tally, data->numRotationKeys, data->rotationKeys, data->rotationKeyType, data->rotationKeySize, "NiTransformData::rotationKeys");
            keys(a_tally, data->numTranslationKeys, data->translationKeys, data->translationKeyType, data->translationKeySize, "NiTransformData::translationKeys");
            keys(a_tally, data->numScaleKeys, data->scaleKeys, data->scaleKeyType, data->scaleKeySize, "NiTransformData::scaleKeys");
        }

        /**
         * An interpolator by its class: the data it reads and what its last update left.
         */
        void interpolator(Tally& a_tally, const RE::NiInterpolator* a_interpolator, const int a_depth)
        {
            const auto name = className(a_interpolator);
            if (!a_interpolator || a_depth > 4) {
                return;
            }
            if (name == "NiTransformInterpolator" || name == "BSRotAccumTransfInterpolator") {
                transformInterpolator(a_tally, *static_cast<const RE::NiTransformInterpolator*>(a_interpolator));
            } else if (name == "NiPoint3Interpolator") {
                simpleKeys<RE::NiPosData>(a_tally, static_cast<const RE::NiPoint3Interpolator*>(a_interpolator)->point3Data.get(), "NiPosData");
            } else if (name == "NiQuaternionInterpolator") {
                simpleKeys<RE::NiRotData>(a_tally, static_cast<const RE::NiQuaternionInterpolator*>(a_interpolator)->quaternionData.get(), "NiRotData");
            } else if (name == "NiBoolInterpolator" || name == "NiBoolTimelineInterpolator") {
                const auto& own = *static_cast<const RE::NiBoolInterpolator*>(a_interpolator);
                a_tally.that(own.boolValue <= 2, "NiBoolInterpolator::boolValue", [&] {
                    return std::to_string(own.boolValue);
                });
                simpleKeys<RE::NiBoolData>(a_tally, own.boolData.get(), "NiBoolData");
                if (name == "NiBoolTimelineInterpolator") {
                    a_tally.isFlag(static_cast<const RE::NiBoolTimelineInterpolator*>(a_interpolator)->previousValue, "NiBoolTimelineInterpolator::previousValue");
                }
            } else if (name == "NiPathInterpolator") {
                const auto& own = *static_cast<const RE::NiPathInterpolator*>(a_interpolator);
                simpleKeys<RE::NiPosData>(a_tally, own.pathData.get(), "NiPosData");
                a_tally.isA(own.pctData.get(), { "NiFloatData" }, "NiPathInterpolator::pctData");
                a_tally.that(isAmount(own.totalLength), "NiPathInterpolator::totalLength");
            } else if (name == "NiLookAtInterpolator") {
                const auto& own = *static_cast<const RE::NiLookAtInterpolator*>(a_interpolator);
                a_tally.that(!own.lookAt || own.lookAtName.empty() || own.lookAt->name == own.lookAtName, "NiLookAtInterpolator::lookAt", [&] {
                    return std::format("{}, its name {}", own.lookAt->name.c_str(), own.lookAtName.c_str());
                });
                for (const auto& part : own.interpolators) {
                    a_tally.isA(part.get(), { "Interpolator" }, "NiLookAtInterpolator::interpolators");
                }
            } else if (name == "BSTreadTransfInterpolator") {
                const auto& own = *static_cast<const RE::BSTreadTransfInterpolator*>(a_interpolator);
                a_tally.that((own.numLinks != 0) == (own.links != nullptr), "BSTreadTransfInterpolator::links");
                a_tally.isA(own.lerpData.get(), { "NiFloatData" }, "BSTreadTransfInterpolator::lerpData");
            } else if (name.starts_with("NiBSpline")) {
                splineInterpolator(a_tally, *static_cast<const RE::NiBSplineInterpolator*>(a_interpolator));
            } else if (name.starts_with("NiBlend") || name.starts_with("BSBlend")) {
                blendInterpolator(a_tally, *static_cast<const RE::NiBlendInterpolator*>(a_interpolator), a_depth);
            }
        }

        // the controllers of a particle modifier's one value, beside the emitters' two
        bool isParticleController(const std::string& a_class)
        {
            static const std::set<std::string, std::less<>> NAMES = {
                "NiPSysAirFieldAirFrictionCtlr",
                "NiPSysAirFieldInheritVelocityCtlr",
                "NiPSysAirFieldSpreadCtlr",
                "NiPSysEmitterCtlr",
                "NiPSysEmitterDeclinationCtlr",
                "NiPSysEmitterDeclinationVarCtlr",
                "NiPSysEmitterInitialRadiusCtlr",
                "NiPSysEmitterLifeSpanCtlr",
                "NiPSysEmitterPlanarAngleCtlr",
                "NiPSysEmitterPlanarAngleVarCtlr",
                "NiPSysEmitterSpeedCtlr",
                "NiPSysFieldAttenuationCtlr",
                "NiPSysFieldMagnitudeCtlr",
                "NiPSysFieldMaxDistanceCtlr",
                "NiPSysGravityStrengthCtlr",
                "NiPSysInitialRotAngleCtlr",
                "NiPSysInitialRotAngleVarCtlr",
                "NiPSysInitialRotSpeedCtlr",
                "NiPSysInitialRotSpeedVarCtlr",
                "NiPSysModifierActiveCtlr",
                "BSPSysMultiTargetEmitterCtlr",
            };
            return NAMES.contains(a_class);
        }

        // the other classes with NiSingleInterpController's one interpolator
        bool isOtherSingleController(const std::string& a_class)
        {
            static const std::set<std::string, std::less<>> NAMES = {
                "BSEffectShaderPropertyColorController",
                "BSEffectShaderPropertyFloatController",
                "BSLightingShaderPropertyColorController",
                "BSLightingShaderPropertyFloatController",
                "BSLightingShaderPropertyUShortController",
                "NiFloatExtraDataController",
                "NiFloatsExtraDataController",
                "NiFloatsExtraDataPoint3Controller",
                "NiLightColorController",
                "NiLightDimmerController",
                "NiLightRadiusController",
                "NiTransformController",
                "NiVisController",
            };
            return NAMES.contains(a_class);
        }

        template <class T>
        void shaderController(Tally& a_tally, const RE::NiTimeController& a_controller, const std::string& a_class)
        {
            const auto variable = static_cast<const T&>(a_controller).controlledVariable;
            a_tally.that(variable < 64, a_class + "::controlledVariable", [&] {
                return std::to_string(variable);
            });
        }

        /**
         * A particle modifier's controller: the modifier has the name it was looked up by, and belongs to the system the
         * controller is on.
         */
        void particleController(Tally& a_tally, const RE::NiTimeController& a_controller, const RE::NiObjectNET& a_target, const std::string& a_class)
        {
            const auto& own = static_cast<const RE::NiPSysModifierCtlr&>(a_controller);
            a_tally.isA(own.modifier, { "PSys", "Modifier" }, "NiPSysModifierCtlr::modifier");
            if (own.modifier) {
                a_tally.that(own.modifier->name == own.modifierName, "NiPSysModifierCtlr::modifierName", [&] {
                    return std::format("{}, its modifier is {}", own.modifierName.c_str(), own.modifier->name.c_str());
                });
                a_tally.that(static_cast<const RE::NiObjectNET*>(own.modifier->target) == &a_target, "NiPSysModifierCtlr::modifier, its system");
            }
            if (a_class == "NiPSysEmitterCtlr" || a_class == "BSPSysMultiTargetEmitterCtlr") {
                const auto& emitter = static_cast<const RE::NiPSysEmitterCtlr&>(a_controller);
                a_tally.isA(emitter.emitterActiveInterpolator.get(), { "Interpolator" }, "NiPSysEmitterCtlr::emitterActiveInterpolator");
                interpolator(a_tally, emitter.emitterActiveInterpolator.get());
                a_tally.isFlag(emitter.lastActive, "NiPSysEmitterCtlr::lastActive");
                a_tally.that(std::isfinite(emitter.fracParticle), "NiPSysEmitterCtlr::fracParticle");
            }
            if (a_class == "BSPSysMultiTargetEmitterCtlr") {
                a_tally.isA(static_cast<const RE::BSPSysMultiTargetEmitterCtlr&>(a_controller).masterParticleSystem,
                    { "BSMasterParticleSystem" },
                    "BSPSysMultiTargetEmitterCtlr::masterParticleSystem");
            }
        }

        /**
         * A controller manager's sequences: each item's interpolator, and its place in the blend interpolator.
         */
        void sequences(Tally& a_tally, const RE::NiControllerManager& a_manager)
        {
            for (std::uint16_t i = 0; i < a_manager.sequenceArray.size(); ++i) {
                const auto* sequence = a_manager.sequenceArray[i].get();
                if (!sequence || !sequence->interpArray) {
                    continue;
                }
                for (std::uint32_t item = 0; item < sequence->arraySize; ++item) {
                    const auto& entry = sequence->interpArray[item];
                    interpolator(a_tally, entry.interpolator.get());
                    if (const auto* blend = entry.blendInterp) {
                        a_tally.that(entry.blendIdx == 0xFF || entry.blendIdx < blend->arraySize, "NiControllerSequence::InterpArrayItem::blendIdx", [&] {
                            return std::format("{} of {}", entry.blendIdx, blend->arraySize);
                        });
                        interpolator(a_tally, blend);
                    }
                }
            }
        }

        /**
         * The controllers with members of their own that aren't a particle modifier's.
         */
        void otherController(Tally& a_tally, const RE::NiTimeController& a_controller, const std::string& a_class)
        {
            if (a_class == "BSEffectShaderPropertyColorController") {
                shaderController<RE::BSEffectShaderPropertyColorController>(a_tally, a_controller, a_class);
            } else if (a_class == "BSEffectShaderPropertyFloatController") {
                shaderController<RE::BSEffectShaderPropertyFloatController>(a_tally, a_controller, a_class);
            } else if (a_class == "BSLightingShaderPropertyColorController") {
                shaderController<RE::BSLightingShaderPropertyColorController>(a_tally, a_controller, a_class);
            } else if (a_class == "BSLightingShaderPropertyFloatController") {
                shaderController<RE::BSLightingShaderPropertyFloatController>(a_tally, a_controller, a_class);
            } else if (a_class == "BSLightingShaderPropertyUShortController") {
                shaderController<RE::BSLightingShaderPropertyUShortController>(a_tally, a_controller, a_class);
            } else if (a_class == "NiFloatExtraDataController" || a_class == "NiFloatsExtraDataController" || a_class == "NiFloatsExtraDataPoint3Controller") {
                const auto& own = static_cast<const RE::NiExtraDataController&>(a_controller);
                a_tally.isA(own.extraData.get(), { "ExtraData" }, "NiExtraDataController::extraData");
                a_tally.that(!own.extraData || own.extraData->name == own.extraDataName, "NiExtraDataController::extraDataName");
            } else if (a_class == "NiMultiTargetTransformController") {
                const auto& own = static_cast<const RE::NiMultiTargetTransformController&>(a_controller);
                for (std::uint16_t i = 0; own.targets && own.blendInterps && i < own.numInterps; ++i) {
                    a_tally.isA(own.targets[i], { "Ni", "BS" }, "NiMultiTargetTransformController::targets");
                    a_tally.isA(&own.blendInterps[i], { "NiBlend" }, "NiMultiTargetTransformController::blendInterps");
                    interpolator(a_tally, &own.blendInterps[i]);
                }
            } else if (a_class == "BSMultiTargetTreadTransfController") {
                const auto& own = static_cast<const RE::BSMultiTargetTreadTransfController&>(a_controller);
                a_tally.that((own.numInterps != 0) == (own.blendInterps != nullptr), "BSMultiTargetTreadTransfController::numInterps");
                for (std::uint16_t i = 0; own.blendInterps && i < own.numInterps; ++i) {
                    a_tally.isA(&own.blendInterps[i], { "BSBlendTreadTransfInterpolator" }, "BSMultiTargetTreadTransfController::blendInterps");
                }
            } else if (a_class == "NiLookAtController") {
                a_tally.isA(static_cast<const RE::NiLookAtController&>(a_controller).lookAt, { "Ni", "BS" }, "NiLookAtController::lookAt");
            } else if (a_class == "NiPSysResetOnLoopCtlr") {
                a_tally.that(std::isfinite(static_cast<const RE::NiPSysResetOnLoopCtlr&>(a_controller).lastScaledTime), "NiPSysResetOnLoopCtlr::lastScaledTime");
            } else if (a_class == "BSLagBoneController") {
                const auto& own = static_cast<const RE::BSLagBoneController&>(a_controller);
                a_tally.that(isPoint(own.localPosition) && std::isfinite(own.linVelocity) && std::isfinite(own.rotVelocity) && isAmount(own.maxDistance),
                    "BSLagBoneController::maxDistance",
                    [&] {
                        return std::format("{}, velocities {} {}", own.maxDistance, own.linVelocity, own.rotVelocity);
                    });
            } else if (a_class == "BSProceduralLightningController") {
                const auto& own = static_cast<const RE::BSProceduralLightningController&>(a_controller);
                a_tally.isA(own.shape, { "BSDynamicTriShape" }, "BSProceduralLightningController::shape");
                a_tally.isA(own.shaderProperty, { "ShaderProperty" }, "BSProceduralLightningController::shaderProperty");
                for (const auto* one : own.interpolators) {
                    a_tally.isA(one, { "Interpolator" }, "BSProceduralLightningController::interpolators");
                    interpolator(a_tally, one);
                }
            } else if (a_class == "NiControllerManager") {
                sequences(a_tally, static_cast<const RE::NiControllerManager&>(a_controller));
            }
        }

        /**
         * The controllers on an object, from the first on.
         */
        void controllers(Tally& a_tally, const RE::NiObjectNET& a_object)
        {
            std::uint32_t count = 0;
            for (const auto* controller = a_object.controllers.get(); controller && count < 100; controller = controller->next.get(), ++count) {
                const auto name = className(controller);
                const bool isParticles = isParticleController(name);
                if (isParticles || isOtherSingleController(name)) {
                    const auto* own = static_cast<const RE::NiSingleInterpController*>(controller);
                    a_tally.isA(own->interpolator.get(), { "Interpolator" }, "NiSingleInterpController::interpolator");
                    interpolator(a_tally, own->interpolator.get());
                }
                if (isParticles) {
                    particleController(a_tally, *controller, a_object, name);
                } else {
                    otherController(a_tally, *controller, name);
                }
            }
        }

        /**
         * A scene object something works from: it is one by its class.
         */
        void sceneObject(Tally& a_tally, const RE::NiAVObject* a_object, const std::string_view a_member)
        {
            a_tally.isA(a_object, { "Ni", "BS", "ShadowSceneNode" }, a_member);
        }

        void collider(Tally& a_tally, const RE::NiPSysColliderManager& a_manager)
        {
            std::uint32_t count = 0;
            for (const auto* one = a_manager.collider.get(); one && count < 50; one = one->next.get(), ++count) {
                const auto name = className(one);
                a_tally.isA(one, { "NiPSysPlanarCollider", "NiPSysSphericalCollider" }, "NiPSysColliderManager::collider");
                a_tally.that(one->manager == &a_manager, "NiPSysCollider::manager");
                a_tally.isFlag(one->spawnOnCollide, "NiPSysCollider::spawnOnCollide");
                a_tally.isFlag(one->dieOnCollide, "NiPSysCollider::dieOnCollide");
                a_tally.that(std::isfinite(one->bounce), "NiPSysCollider::bounce");
                a_tally.isA(one->spawnModifier, { "NiPSysSpawnModifier" }, "NiPSysCollider::spawnModifier");
                if (name == "NiPSysPlanarCollider") {
                    const auto& own = *static_cast<const RE::NiPSysPlanarCollider*>(one);
                    sceneObject(a_tally, own.colliderObject, "NiPSysPlanarCollider::colliderObject");
                    a_tally.that(isAmount(own.width) && isAmount(own.height), "NiPSysPlanarCollider::width");
                } else if (name == "NiPSysSphericalCollider") {
                    const auto& own = *static_cast<const RE::NiPSysSphericalCollider*>(one);
                    sceneObject(a_tally, own.colliderObject, "NiPSysSphericalCollider::colliderObject");
                    a_tally.that(isAmount(own.radius), "NiPSysSphericalCollider::radius");
                }
            }
        }

        void emitter(Tally& a_tally, const RE::NiPSysEmitter& a_emitter, const std::string& a_class)
        {
            a_tally.that(isAmount(a_emitter.lifeSpan) && std::isfinite(a_emitter.initialRadius) && std::isfinite(a_emitter.speed), "NiPSysEmitter::lifeSpan", [&] {
                return std::format("{}, radius {}, speed {}", a_emitter.lifeSpan, a_emitter.initialRadius, a_emitter.speed);
            });
            a_tally.that(isAmount(a_emitter.initialColor.a), "NiPSysEmitter::initialColor");
            if (a_class == "NiPSysMeshEmitter") {
                const auto& own = static_cast<const RE::NiPSysMeshEmitter&>(a_emitter);
                for (std::uint16_t i = 0; i < own.geomEmitters.size(); ++i) {
                    a_tally.isA(own.geomEmitters[i].get(), { "TriShape" }, "NiPSysMeshEmitter::geomEmitters");
                }
                // the constructor leaves it unset; adding a mesh and cloning set it
                if (const auto changed = *reinterpret_cast<const std::uint8_t*>(&own.geomListChanged); changed <= 1) {
                    a_tally.isFlag(own.geomListChanged, "NiPSysMeshEmitter::geomListChanged");
                }
                a_tally.isFlag(own.useEmitterSizeAdjustments, "NiPSysMeshEmitter::useEmitterSizeAdjustments");
                return;
            }
            sceneObject(a_tally, static_cast<const RE::NiPSysVolumeEmitter&>(a_emitter).emitterObject, "NiPSysVolumeEmitter::emitterObject");
            if (a_class == "NiPSysBoxEmitter") {
                const auto& own = static_cast<const RE::NiPSysBoxEmitter&>(a_emitter);
                a_tally.that(isAmount(own.emitterWidth) && isAmount(own.emitterHeight) && isAmount(own.emitterDepth), "NiPSysBoxEmitter::emitterWidth", [&] {
                    return std::format("{} {} {}", own.emitterWidth, own.emitterHeight, own.emitterDepth);
                });
            } else if (a_class == "NiPSysCylinderEmitter") {
                const auto& own = static_cast<const RE::NiPSysCylinderEmitter&>(a_emitter);
                a_tally.that(isAmount(own.emitterRadius) && isAmount(own.emitterHeight), "NiPSysCylinderEmitter::emitterRadius");
            } else if (a_class == "NiPSysSphereEmitter") {
                a_tally.that(isAmount(static_cast<const RE::NiPSysSphereEmitter&>(a_emitter).emitterRadius), "NiPSysSphereEmitter::emitterRadius");
            } else if (a_class == "BSPSysArrayEmitter") {
                const auto& own = static_cast<const RE::BSPSysArrayEmitter&>(a_emitter);
                for (std::uint16_t i = 0; i < own.objects.size(); ++i) {
                    sceneObject(a_tally, own.objects[i].get(), "BSPSysArrayEmitter::objects");
                }
            }
        }

        void fieldModifier(Tally& a_tally, const RE::NiPSysFieldModifier& a_field, const std::string& a_class)
        {
            sceneObject(a_tally, a_field.fieldObject, "NiPSysFieldModifier::fieldObject");
            a_tally.isFlag(a_field.useMaxDistance, "NiPSysFieldModifier::useMaxDistance");
            const float square = a_field.maxDistance * a_field.maxDistance;
            a_tally.that(std::abs(a_field.maxDistanceSqr - square) <= square * 0.001F, "NiPSysFieldModifier::maxDistanceSqr", [&] {
                return std::format("{}, the distance is {}", a_field.maxDistanceSqr, a_field.maxDistance);
            });
            if (a_class == "NiPSysAirFieldModifier") {
                const auto& own = static_cast<const RE::NiPSysAirFieldModifier&>(a_field);
                a_tally.isFlag(own.inheritRotation, "NiPSysAirFieldModifier::inheritRotation");
                a_tally.isFlag(own.componentOnly, "NiPSysAirFieldModifier::componentOnly");
                a_tally.isFlag(own.enableSpread, "NiPSysAirFieldModifier::enableSpread");
                a_tally.that(isPoint(own.direction), "NiPSysAirFieldModifier::direction");
            } else if (a_class == "NiPSysDragFieldModifier") {
                a_tally.isFlag(static_cast<const RE::NiPSysDragFieldModifier&>(a_field).useDirection, "NiPSysDragFieldModifier::useDirection");
            } else if (a_class == "NiPSysTurbulenceFieldModifier") {
                a_tally.that(std::isfinite(static_cast<const RE::NiPSysTurbulenceFieldModifier&>(a_field).frequency), "NiPSysTurbulenceFieldModifier::frequency");
            }
        }

        /**
         * The modifiers that push, turn or scale the particles.
         */
        void forceModifier(Tally& a_tally, const RE::NiPSysModifier& a_modifier, const std::string& a_class)
        {
            if (a_class == "NiPSysGravityModifier") {
                const auto& own = static_cast<const RE::NiPSysGravityModifier&>(a_modifier);
                sceneObject(a_tally, own.gravityObject, "NiPSysGravityModifier::gravityObject");
                a_tally.that(own.forceType <= 1, "NiPSysGravityModifier::forceType", [&] {
                    return std::to_string(own.forceType);
                });
                a_tally.isFlag(own.worldAligned, "NiPSysGravityModifier::worldAligned");
                a_tally.that(isPoint(own.gravityAxis) && std::isfinite(own.strength), "NiPSysGravityModifier::gravityAxis");
            } else if (a_class == "NiPSysDragModifier") {
                const auto& own = static_cast<const RE::NiPSysDragModifier&>(a_modifier);
                sceneObject(a_tally, own.dragObject, "NiPSysDragModifier::dragObject");
                a_tally.that(isPoint(own.dragAxis) && isAmount(own.range), "NiPSysDragModifier::range");
            } else if (a_class == "NiPSysBombModifier") {
                const auto& own = static_cast<const RE::NiPSysBombModifier&>(a_modifier);
                sceneObject(a_tally, own.bombObject, "NiPSysBombModifier::bombObject");
                a_tally.that(own.decayType <= 2 && own.symmetryType <= 2, "NiPSysBombModifier::decayType", [&] {
                    return std::format("{}, symmetry {}", own.decayType, own.symmetryType);
                });
            } else if (a_class == "NiPSysRotationModifier") {
                const auto& own = static_cast<const RE::NiPSysRotationModifier&>(a_modifier);
                a_tally.isFlag(own.randomInitialAxis, "NiPSysRotationModifier::randomInitialAxis");
                a_tally.isFlag(own.randomRotSpeedSign, "NiPSysRotationModifier::randomRotSpeedSign");
                a_tally.that(isPoint(own.initialAxis) && std::isfinite(own.initialRotSpeed), "NiPSysRotationModifier::initialAxis");
            } else if (a_class == "NiPSysGrowFadeModifier") {
                const auto& own = static_cast<const RE::NiPSysGrowFadeModifier&>(a_modifier);
                a_tally.that(isAmount(own.growTime) && isAmount(own.fadeTime) && isAmount(own.baseScale), "NiPSysGrowFadeModifier::growTime");
            } else if (a_class == "BSWindModifier") {
                a_tally.that(std::isfinite(static_cast<const RE::BSWindModifier&>(a_modifier).strength), "BSWindModifier::strength");
            } else if (a_class == "BSParentVelocityModifier") {
                a_tally.that(isAmount(static_cast<const RE::BSParentVelocityModifier&>(a_modifier).damping), "BSParentVelocityModifier::damping");
            } else if (a_class == "BSPSysInheritVelocityModifier") {
                const auto& own = static_cast<const RE::BSPSysInheritVelocityModifier&>(a_modifier);
                sceneObject(a_tally, own.emitter, "BSPSysInheritVelocityModifier::emitter");
                a_tally.that(own.chanceToInherit >= 0.0F && own.chanceToInherit <= 100.0F, "BSPSysInheritVelocityModifier::chanceToInherit", [&] {
                    return std::to_string(own.chanceToInherit);
                });
            }
        }

        /**
         * The modifiers that color, spawn, show or bound the particles.
         */
        void lookModifier(Tally& a_tally, const RE::NiPSysModifier& a_modifier, const RE::NiParticleSystem& a_system, const std::string& a_class)
        {
            if (a_class == "NiPSysAgeDeathModifier") {
                const auto& own = static_cast<const RE::NiPSysAgeDeathModifier&>(a_modifier);
                a_tally.isFlag(own.spawnOnDeath, "NiPSysAgeDeathModifier::spawnOnDeath");
                a_tally.isA(own.spawnModifier, { "NiPSysSpawnModifier" }, "NiPSysAgeDeathModifier::spawnModifier");
                a_tally.that(!own.spawnModifier || own.spawnModifier->target == &a_system, "NiPSysAgeDeathModifier::spawnModifier, its system");
            } else if (a_class == "NiPSysSpawnModifier") {
                const auto& own = static_cast<const RE::NiPSysSpawnModifier&>(a_modifier);
                a_tally.that(own.minNumToSpawn <= own.maxNumToSpawn && isAmount(own.percentageSpawned) && isAmount(own.lifeSpan), "NiPSysSpawnModifier::minNumToSpawn", [&] {
                    return std::format("{} to {}, {}, life {}", own.minNumToSpawn, own.maxNumToSpawn, own.percentageSpawned, own.lifeSpan);
                });
            } else if (a_class == "NiPSysColorModifier") {
                const auto& own = static_cast<const RE::NiPSysColorModifier&>(a_modifier);
                a_tally.isA(own.colorData.get(), { "NiColorData" }, "NiPSysColorModifier::colorData");
                a_tally.that(own.loKeyTime <= own.hiKeyTime || !own.colorData, "NiPSysColorModifier::loKeyTime", [&] {
                    return std::format("{} to {}", own.loKeyTime, own.hiKeyTime);
                });
            } else if (a_class == "BSPSysSimpleColorModifier") {
                const auto& own = static_cast<const RE::BSPSysSimpleColorModifier&>(a_modifier);
                for (const auto& [value, member] : { std::pair{ own.fadeInPercent, "BSPSysSimpleColorModifier::fadeInPercent" },
                         { own.fadeOutPercent, "BSPSysSimpleColorModifier::fadeOutPercent" },
                         { own.color1EndPercent, "BSPSysSimpleColorModifier::color1EndPercent" },
                         { own.color1StartPercent, "BSPSysSimpleColorModifier::color1StartPercent" },
                         { own.color2EndPercent, "BSPSysSimpleColorModifier::color2EndPercent" },
                         { own.color2StartPercent, "BSPSysSimpleColorModifier::color2StartPercent" } }) {
                    a_tally.that(value >= -0.001F && value <= 1.001F, member, [&] {
                        return std::to_string(value);
                    });
                }
            } else if (a_class == "NiPSysMeshUpdateModifier" || a_class == "BSPSysHavokUpdateModifier") {
                const auto& own = static_cast<const RE::NiPSysMeshUpdateModifier&>(a_modifier);
                for (std::uint16_t i = 0; i < own.meshes.size(); ++i) {
                    sceneObject(a_tally, own.meshes[i].get(), "NiPSysMeshUpdateModifier::meshes");
                }
                if (a_class == "BSPSysHavokUpdateModifier") {
                    a_tally.isA(static_cast<const RE::BSPSysHavokUpdateModifier&>(a_modifier).rotationModifier.get(),
                        { "NiPSysRotationModifier" },
                        "BSPSysHavokUpdateModifier::rotationModifier");
                }
            } else if (a_class == "BSPSysLODModifier") {
                const auto& own = static_cast<const RE::BSPSysLODModifier&>(a_modifier);
                a_tally.that(isAmount(own.beginDistance) && isAmount(own.endDistance) && isAmount(own.endEmitScale) && isAmount(own.endSize),
                    "BSPSysLODModifier::beginDistance",
                    [&] {
                        return std::format("{} to {}, scales {} {}", own.beginDistance, own.endDistance, own.endEmitScale, own.endSize);
                    });
            } else if (a_class == "BSPSysRecycleBoundModifier") {
                sceneObject(a_tally, static_cast<const RE::BSPSysRecycleBoundModifier&>(a_modifier).bound, "BSPSysRecycleBoundModifier::bound");
            } else if (a_class == "BSPSysStripUpdateModifier") {
                a_tally.that(isAmount(static_cast<const RE::BSPSysStripUpdateModifier&>(a_modifier).updateDeltaTime), "BSPSysStripUpdateModifier::updateDeltaTime");
            } else if (a_class == "BSPSysSubTexModifier") {
                const auto& own = static_cast<const RE::BSPSysSubTexModifier&>(a_modifier);
                a_tally.that(isAmount(own.startFrame) && isAmount(own.endFrame) && isAmount(own.frameCount), "BSPSysSubTexModifier::startFrame", [&] {
                    return std::format("{} to {}, {} frames", own.startFrame, own.endFrame, own.frameCount);
                });
            } else if (a_class == "NiPSysBoundUpdateModifier") {
                a_tally.that(static_cast<const RE::NiPSysBoundUpdateModifier&>(a_modifier).updateSkip >= 0, "NiPSysBoundUpdateModifier::updateSkip");
            }
        }

        /**
         * One modifier of a particle system: its system, and by its class what it reads.
         */
        void modifier(Tally& a_tally, const RE::NiPSysModifier& a_modifier, const RE::NiParticleSystem& a_system)
        {
            const auto name = className(&a_modifier);
            a_tally.that(a_modifier.target == &a_system, "NiPSysModifier::target", [&] {
                return std::format("{} has another system", name);
            });
            a_tally.isFlag(a_modifier.active, "NiPSysModifier::active");
            if (name.ends_with("Emitter")) {
                emitter(a_tally, static_cast<const RE::NiPSysEmitter&>(a_modifier), name);
            } else if (name.ends_with("FieldModifier")) {
                fieldModifier(a_tally, static_cast<const RE::NiPSysFieldModifier&>(a_modifier), name);
            } else if (name == "NiPSysColliderManager") {
                collider(a_tally, static_cast<const RE::NiPSysColliderManager&>(a_modifier));
            } else {
                forceModifier(a_tally, a_modifier, name);
                lookModifier(a_tally, a_modifier, a_system, name);
            }
        }

        /**
         * A particle system: its data by class and its modifiers.
         */
        void particles(Tally& a_tally, const RE::NiParticleSystem& a_system)
        {
            const auto* data = a_system.modelData.get();
            const auto name = className(data);
            a_tally.isA(data, { "NiPSysData", "NiMeshPSysData", "BSStripPSysData" }, "NiParticles::modelData");
            if (data) {
                a_tally.isFlag(data->isOldRotatingParticlesObject, "NiParticlesData::isOldRotatingParticlesObject");
                a_tally.that((data->subTextureOffsetCount != 0) == (data->subTextureOffsets != nullptr), "NiParticlesData::subTextureOffsets", [&] {
                    return std::format("{} at {:p}", data->subTextureOffsetCount, static_cast<const void*>(data->subTextureOffsets));
                });
                a_tally.that(std::isfinite(data->aspectRatio), "NiParticlesData::aspectRatio");
                const auto& own = static_cast<const RE::NiPSysData&>(*data);
                a_tally.that(data->vertexCount == 0 || own.particleInfo, "NiPSysData::particleInfo");
                a_tally.that(own.numAddedParticles <= data->vertexCount, "NiPSysData::numAddedParticles", [&] {
                    return std::format("{} of {}", own.numAddedParticles, data->vertexCount);
                });
            }
            if (name == "NiMeshPSysData") {
                const auto& own = static_cast<const RE::NiMeshPSysData&>(*data);
                a_tally.isA(own.particleMeshes.get(), { "Node" }, "NiMeshPSysData::particleMeshes");
                a_tally.isFlag(own.fillPoolsOnLoad, "NiMeshPSysData::fillPoolsOnLoad");
            } else if (name == "BSStripPSysData") {
                const auto& own = static_cast<const RE::BSStripPSysData&>(*data);
                a_tally.isFlag(own.doZPrepass, "BSStripPSysData::doZPrepass");
                a_tally.that(isAmount(own.startCapSize) && isAmount(own.endCapSize), "BSStripPSysData::startCapSize");
            }
            if (className(&a_system) == "NiMeshParticleSystem") {
                a_tally.isFlag(static_cast<const RE::NiMeshParticleSystem&>(a_system).lastUpdateControllers, "NiMeshParticleSystem::lastUpdateControllers");
            }
            std::uint32_t count = 0;
            for (const auto* item = a_system.modifiers.head; item && count < 1000; item = item->next, ++count) {
                if (item->element) {
                    modifier(a_tally, *item->element, a_system);
                }
            }
        }

        /**
         * One extra data, by its class.
         */
        void extraData(Tally& a_tally, const RE::NiExtraData* a_extra)
        {
            const auto name = className(a_extra);
            if (name == "BSInvMarker") {
                const auto& own = *static_cast<const RE::BSInvMarker*>(a_extra);
                a_tally.that(isAmount(own.zoom) && own.rotationX <= 6300 && own.rotationY <= 6300 && own.rotationZ <= 6300, "BSInvMarker::rotationX", [&] {
                    return std::format("{} {} {}, zoom {}", own.rotationX, own.rotationY, own.rotationZ, own.zoom);
                });
            } else if (name == "BSBehaviorGraphExtraData") {
                const auto& own = *static_cast<const RE::BSBehaviorGraphExtraData*>(a_extra);
                a_tally.that(std::string_view(own.behaviorGraphFile).contains('.'), "BSBehaviorGraphExtraData::behaviorGraphFile", [&] {
                    return std::string(own.behaviorGraphFile.c_str());
                });
                a_tally.isFlag(own.controlsBaseSkeleton, "BSBehaviorGraphExtraData::controlsBaseSkeleton");
            } else if (name == "BSBoneLODExtraData") {
                a_tally.that(static_cast<const RE::BSBoneLODExtraData*>(a_extra)->bones.size() < 1000, "BSBoneLODExtraData::bones");
            } else if (name == "BSFurnitureMarkerNode") {
                a_tally.that(static_cast<const RE::BSFurnitureMarkerNode*>(a_extra)->markers.size() < 100, "BSFurnitureMarkerNode::markers");
            } else if (name == "BSFaceGenModelExtraData") {
                a_tally.isA(static_cast<const RE::BSFaceGenModelExtraData*>(a_extra)->model.get(), { "BSFaceGenModel" }, "BSFaceGenModelExtraData::model");
            } else if (name == "BSNonUniformScaleExtraData") {
                a_tally.that(isPoint(static_cast<const RE::BSNonUniformScaleExtraData*>(a_extra)->scale), "BSNonUniformScaleExtraData::scale");
            } else if (name == "BSTransformExtra") {
                a_tally.that(isPoint(static_cast<const RE::BSTransformExtra*>(a_extra)->transform.translate), "BSTransformExtra::transform");
            } else if (name == "BSShaderMaterialExtraData") {
                a_tally.isA(static_cast<const RE::BSShaderMaterialExtraData*>(a_extra)->material, { "Material" }, "BSShaderMaterialExtraData::material");
            } else if (name == "NiSwitchStringExtraData") {
                const auto& own = *static_cast<const RE::NiSwitchStringExtraData*>(a_extra);
                a_tally.that((own.stringCount != 0) == (own.strings != nullptr) && own.index < static_cast<std::int32_t>(own.stringCount), "NiSwitchStringExtraData::strings");
            } else if (name == "BSConnectPoint::Children") {
                const auto& own = *static_cast<const RE::BSConnectPoint::Children*>(a_extra);
                a_tally.isFlag(own.skinned, "BSConnectPoint::Children::skinned");
                for (const auto& child : own.childNames) {
                    a_tally.that(!child.empty(), "BSConnectPoint::Children::childNames");
                }
            } else if (name == "BSConnectPoint::ChildOrigin") {
                a_tally.isA(static_cast<const RE::BSConnectPoint::ChildOrigin*>(a_extra)->origin, { "Node" }, "BSConnectPoint::ChildOrigin::origin");
            } else if (name == "BSPackedCombinedGeomDataExtra") {
                const auto& own = *static_cast<const RE::BSPackedCombinedGeomDataExtra*>(a_extra);
                a_tally.isFlag(own.ownShapeData, "BSPackedCombinedGeomDataExtra::ownShapeData");
                a_tally.that(own.totalVerts > 0 && own.totalPrims > 0, "BSPackedCombinedGeomDataExtra::totalVerts", [&] {
                    return std::format("{} vertices, {} triangles", own.totalVerts, own.totalPrims);
                });
            }
        }

        /**
         * A shape: its skin, its properties' controllers and what its class adds.
         */
        void shape(Tally& a_tally, RE::BSGeometry& a_shape, const std::string& a_class)
        {
            auto& data = a_shape.GetRuntimeData();
            for (const auto& property : data.properties) {
                if (property) {
                    controllers(a_tally, *property);
                }
            }
            // the first draw makes them
            if (auto* skin = data.skinInstance.get(); skin && className(skin) == "BSSkin::Instance" && skin->numMatrices) {
                a_tally.that(skin->numMatrices >= skin->GetBones().size() && skin->numMatrices < 1000, "BSSkin::Instance::numMatrices", [&] {
                    return std::format("{}, {} bones", skin->numMatrices, skin->GetBones().size());
                });
            }
            if (a_class == "BSMeshLODTriShape") {
                const auto& own = static_cast<const RE::BSMeshLODTriShape&>(a_shape);
                a_tally.that(own.numPrimitives[0] + own.numPrimitives[1] + own.numPrimitives[2] < 0x100000, "BSMeshLODTriShape::numPrimitives", [&] {
                    return std::format("{} {} {}", own.numPrimitives[0], own.numPrimitives[1], own.numPrimitives[2]);
                });
            } else if (a_class == "BSMultiStreamInstanceTriShape") {
                const auto& own = static_cast<const RE::BSMultiStreamInstanceTriShape&>(a_shape);
                a_tally.that(own.activeGroupCount <= own.groups.size() && isAmount(own.maxFar), "BSMultiStreamInstanceTriShape::activeGroupCount", [&] {
                    return std::format("{} of {}, {} away", own.activeGroupCount, own.groups.size(), own.maxFar);
                });
            } else if (a_class == "BSCombinedTriShape") {
                const auto& own = static_cast<const RE::BSCombinedTriShape&>(a_shape);
                for (const auto& texture : own.textureArrays) {
                    a_tally.isA(texture.get(), { "Texture" }, "BSCombinedTriShape::textureArrays");
                }
                a_tally.that(own.objectCount > 0 && own.objectCount < 0x100000, "BSCombinedTriShape::objectCount", [&] {
                    return std::format("{}, {} places", own.objectCount, own.worldData.size());
                });
            } else if (a_class == "BSInstanceGroup") {
                const auto& own = static_cast<const RE::BSInstanceGroup&>(a_shape);
                a_tally.isFlag(own.landscape, "BSInstanceGroup::landscape");
                for (const auto* member : own.geometries) {
                    a_tally.isA(member, { "TriShape" }, "BSInstanceGroup::geometries");
                }
            } else if (a_class == "BSLines" || a_class == "BSDynamicLines") {
                const auto& own = static_cast<const RE::BSLines&>(a_shape);
                a_tally.that(own.vertexCount <= own.lineCount * 2, "BSLines::vertexCount", [&] {
                    return std::format("{} vertices, {} lines", own.vertexCount, own.lineCount);
                });
            }
        }

        /**
         * A node's bound: the turned box's first row has length 1, a capsule's ends are places.
         */
        void bound(Tally& a_tally, const RE::BSMultiBoundNode& a_node)
        {
            const auto* whole = a_node.multiBound.get();
            const auto* form = whole ? whole->shape.get() : nullptr;
            const auto name = className(form);
            if (name == "BSMultiBoundOBB") {
                const auto& row = static_cast<const RE::BSMultiBoundOBB*>(form)->rotation.entry[0];
                const float length = row.x * row.x + row.y * row.y + row.z * row.z;
                a_tally.that(std::abs(length - 1.0F) < 0.01F, "BSMultiBoundOBB::rotation", [&] {
                    return std::format("the first row's length is {}", std::sqrt(length));
                });
            } else if (name == "BSMultiBoundCapsule") {
                const auto& own = *static_cast<const RE::BSMultiBoundCapsule*>(form);
                a_tally.that(isPoint(own.pointA) && isPoint(own.pointB), "BSMultiBoundCapsule::pointA");
            }
        }

        /**
         * A node: what its class adds.
         */
        void node(Tally& a_tally, const RE::NiAVObject& a_object, const std::string& a_class)
        {
            if (a_class == "BSMasterParticleSystem") {
                const auto& own = static_cast<const RE::BSMasterParticleSystem&>(a_object);
                for (const auto& one : own.emitterObjects) {
                    sceneObject(a_tally, one.get(), "BSMasterParticleSystem::emitterObjects");
                }
                for (const auto* one : own.childParticles) {
                    a_tally.isA(one, { "Particle" }, "BSMasterParticleSystem::childParticles");
                }
                a_tally.isFlag(own.destroyWhenNotInUse, "BSMasterParticleSystem::destroyWhenNotInUse");
                a_tally.that(own.maxEmitterCount == 0 || own.activeEmitterCount <= own.maxEmitterCount, "BSMasterParticleSystem::activeEmitterCount", [&] {
                    return std::format("{} of {}", own.activeEmitterCount, own.maxEmitterCount);
                });
            } else if (a_class == "BSTreeNode") {
                const auto& own = static_cast<const RE::BSTreeNode&>(a_object);
                for (const auto* bone : own.trunkBones) {
                    sceneObject(a_tally, bone, "BSTreeNode::trunkBones");
                }
                for (const auto* bone : own.branchBones) {
                    sceneObject(a_tally, bone, "BSTreeNode::branchBones");
                }
            } else if (a_class == "BSRangeNode" || a_class == "BSDamageStage" || a_class == "BSBlastNode") {
                const auto& own = static_cast<const RE::BSRangeNode&>(a_object);
                a_tally.that(own.minValue <= own.maxValue, "BSRangeNode::minValue", [&] {
                    return std::format("{} to {}", own.minValue, own.maxValue);
                });
            } else if (a_class == "BSMultiBoundNode" || a_class == "BSMultiBoundRoom") {
                bound(a_tally, static_cast<const RE::BSMultiBoundNode&>(a_object));
            }
        }

        /**
         * Everything below a root.
         */
        void tree(Tally& a_tally, RE::NiAVObject& a_root)
        {
            RE::BSVisit::TraverseScenegraphObjects(&a_root, [&](RE::NiAVObject* a_object) {
                if (!a_object) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                const auto name = className(a_object);
                controllers(a_tally, *a_object);
                if (a_object->extra) {
                    const RE::BSAutoReadLock guard(a_object->extra->lock);
                    for (const auto* extra : *a_object->extra) {
                        extraData(a_tally, extra);
                    }
                }
                if (const auto* collision = a_object->collisionObject.get(); collision && className(collision) == "BSPistonController") {
                    const auto& own = *static_cast<const RE::BSPistonController*>(collision);
                    sceneObject(a_tally, own.upperMountTarget, "BSPistonController::upperMountTarget");
                    a_tally.isFlag(own.enabled, "BSPistonController::enabled");
                    a_tally.that(isAmount(own.shaftLength) && isAmount(own.pistonLength), "BSPistonController::shaftLength");
                }
                if (name == "NiParticleSystem" || name == "NiMeshParticleSystem" || name == "BSStripParticleSystem") {
                    particles(a_tally, static_cast<const RE::NiParticleSystem&>(*a_object));
                }
                if (auto* geometry = a_object->IsGeometry()) {
                    shape(a_tally, *geometry, name);
                } else {
                    node(a_tally, *a_object, name);
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
        }

        Step world(Context& ctx)
        {
            const auto* state = RE::BSShaderManager::State::GetSingleton();
            auto* root = state ? state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld) : nullptr;
            if (!root) {
                return Step::fail("no world scene");
            }
            Tally tally;
            tree(tally, *root);
            return tally.result(ctx);
        }

        struct Models
        {
            std::vector<std::string> paths;
            std::size_t next = 0;
            std::uint32_t loaded = 0;
            Tally tally;
        };

        /**
         * The models of the first few hundred forms of a kind.
         */
        template <class T>
        void addModels(std::set<std::string>& a_paths)
        {
            constexpr std::size_t MOST_OF_A_KIND = 250;
            std::size_t count = 0;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<T>()) {
                const RE::TESModel* model = form;
                if (const auto* path = model ? model->model.c_str() : nullptr; path && *path && ++count <= MOST_OF_A_KIND) {
                    a_paths.insert(path);
                }
            }
        }

        /**
         * Loads the models of the game's effects, some each frame, and reads what is in them: they hold the modifiers and
         * controllers no cell has standing in it. The model database keeps no more of them than of any model it loads.
         */
        Step models(Context& ctx)
        {
            constexpr std::size_t EACH_FRAME = 4;
            auto& run = ctx.state<Models>();
            if (ctx.step() == 0) {
                std::set<std::string> paths;
                addModels<RE::BGSArtObject>(paths);
                addModels<RE::BGSExplosion>(paths);
                addModels<RE::BGSHazard>(paths);
                addModels<RE::BGSImpactData>(paths);
                addModels<RE::BGSProjectile>(paths);
                addModels<RE::BGSAddonNode>(paths);
                addModels<RE::BGSMovableStatic>(paths);
                addModels<RE::TESObjectDOOR>(paths);
                addModels<RE::TESObjectACTI>(paths);
                run.paths.assign(paths.begin(), paths.end());
                return Step::next();
            }
            for (std::size_t i = 0; i < EACH_FRAME && run.next < run.paths.size(); ++i, ++run.next) {
                RE::BSModelDB::DBTraits::ArgsType args{};
                args.performProcess = true;
                args.createFadeNode = true;
                RE::NiPointer<RE::NiNode> model;
                if (RE::BSModelDB::Demand(run.paths[run.next].c_str(), std::addressof(model), args) == RE::BSResource::ErrorCode::kNone && model) {
                    ++run.loaded;
                    tree(run.tally, *model);
                }
            }
            if (run.next < run.paths.size()) {
                return Step::next();
            }
            ctx.note("models", std::format("{} of {} loaded", run.loaded, run.paths.size()));
            return run.loaded ? run.tally.result(ctx) : Step::fail("no model was loaded");
        }
    }

    REBENCH_PROBE("R32", "layouts-scene-objects", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "everything in the loaded world: modifiers know their system, controllers their modifier and interpolator, keys come with a count, a type and a size; "
                           "extra data, bounds, special shapes",
        },
        world);

    REBENCH_PROBE("R32", "layouts-effect-models", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 1200,
            .description = "the same in the models of the game's art objects, explosions, hazards, impacts, projectiles, addon nodes, doors and activators, loaded a few a frame",
        },
        models);
}
