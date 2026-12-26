// Round 5 (r5): the classes this round declares by their identity: RTTI, vtables, sizes. The probes check every vtable
// ID through the running game's own RTTI, each declared extra data TYPE against the extras the engine keeps, and the
// scene graph's objects of the new classes against their vtables and NiRTTI. Generated from the exes.

#include <array>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r5
{
    namespace
    {
        constexpr std::size_t MAX_OBJECTS = 50000;

        /**
         * The offset of the base class a vtable is for, from the vtable's complete object locator.
         */
        std::optional<std::uint32_t> baseOffset(const std::uintptr_t vtable)
        {
            const auto locator = REL::guarded_read<std::uintptr_t>(vtable - sizeof(std::uintptr_t));
            const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
            return col ? std::optional{ col->offset } : std::nullopt;
        }

        /**
         * Counts the table's vtables that are their class's by RTTI, and keeps the first that isn't.
         */
        struct Checked
        {
            int vtables = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * Each ID of one entry is a vtable of the class `decorated` names, the first for the part at 0, the
             * others in order. An ID of 0 (no Address Library ID on this runtime) is counted, not resolved.
             */
            template <class T, std::size_t N>
            void entry(const std::string_view decorated, const std::array<T, N>& ids)
            {
                std::int64_t last = -1;
                for (std::size_t i = 0; i < N && problem.empty(); ++i) {
                    if (ids[i].id() == 0) {
                        ++withoutId;
                        continue;
                    }
                    const std::uintptr_t vtable = ids[i].address();
                    const auto name = re::rttiName(&vtable);
                    const auto offset = baseOffset(vtable);
                    if (!name || !offset) {
                        problem = std::format("{}[{}]: ID {} is at no vtable", decorated, i, ids[i].id());
                    } else if (name->decorated != decorated) {
                        problem = std::format("{}[{}]: ID {} is the vtable of {}", decorated, i, ids[i].id(), name->decorated);
                    } else if (*offset <= last || (i == 0 && *offset != 0)) {
                        problem = std::format("{}[{}]: ID {} is for the base at {:#x}, after {:#x}", decorated, i, ids[i].id(), *offset, last);
                    } else {
                        last = *offset;
                        ++vtables;
                    }
                }
            }
        };

        Step checkVtableIds(Context& ctx)
        {
            Checked checked;
            checked.entry(".?AVBSMultiStreamInstanceTriShape@@", RE::VTABLE::BSMultiStreamInstanceTriShape);
            checked.entry(".?AVBSCombinedTriShape@@", RE::VTABLE::BSCombinedTriShape);
            checked.entry(".?AVBSDynamicLines@@", RE::VTABLE::BSDynamicLines);
            checked.entry(".?AVBSLines@@", RE::VTABLE::BSLines);
            checked.entry(".?AVBSMergeInstancedTriShape@@", RE::VTABLE::BSMergeInstancedTriShape);
            checked.entry(".?AVBSMeshLODTriShape@@", RE::VTABLE::BSMeshLODTriShape);
            checked.entry(".?AVBSMultiIndexTriShape@@", RE::VTABLE::BSMultiIndexTriShape);
            checked.entry(".?AVNiColorInterpolator@@", RE::VTABLE::NiColorInterpolator);
            checked.entry(".?AVBSSegmentedTriShape@@", RE::VTABLE::BSSegmentedTriShape);
            checked.entry(".?AVBSEffectShaderPropertyColorController@@", RE::VTABLE::BSEffectShaderPropertyColorController);
            checked.entry(".?AVBSEffectShaderPropertyFloatController@@", RE::VTABLE::BSEffectShaderPropertyFloatController);
            checked.entry(".?AVBSLightingShaderPropertyColorController@@", RE::VTABLE::BSLightingShaderPropertyColorController);
            checked.entry(".?AVBSLightingShaderPropertyFloatController@@", RE::VTABLE::BSLightingShaderPropertyFloatController);
            checked.entry(".?AVBSLightingShaderPropertyUShortController@@", RE::VTABLE::BSLightingShaderPropertyUShortController);
            checked.entry(".?AVNiDirectionalLight@@", RE::VTABLE::NiDirectionalLight);
            checked.entry(".?AVNiSpotLight@@", RE::VTABLE::NiSpotLight);
            checked.entry(".?AVBSClothExtraData@@", RE::VTABLE::BSClothExtraData);
            checked.entry(".?AVBSFaceGenAnimationData@@", RE::VTABLE::BSFaceGenAnimationData);
            checked.entry(".?AVNiTextKeyExtraData@@", RE::VTABLE::NiTextKeyExtraData);
            checked.entry(".?AVBSInstanceTriShape@@", RE::VTABLE::BSInstanceTriShape);
            checked.entry(".?AVNiFogProperty@@", RE::VTABLE::NiFogProperty);
            checked.entry(".?AVBSAnimNote@@", RE::VTABLE::BSAnimNote);
            checked.entry(".?AVBSLeafAnimNode@@", RE::VTABLE::BSLeafAnimNode);
            checked.entry(".?AVBSTreeNode@@", RE::VTABLE::BSTreeNode);
            checked.entry(".?AVBSGeometrySegmentData@@", RE::VTABLE::BSGeometrySegmentData);
            checked.entry(".?AVNiStringPalette@@", RE::VTABLE::NiStringPalette);
            checked.entry(".?AVBSBlastNode@@", RE::VTABLE::BSBlastNode);
            checked.entry(".?AVBSDamageStage@@", RE::VTABLE::BSDamageStage);
            checked.entry(".?AVBSDebrisNode@@", RE::VTABLE::BSDebrisNode);
            checked.entry(".?AVBSRangeNode@@", RE::VTABLE::BSRangeNode);
            checked.entry(".?AVNiBSplineColorInterpolator@@", RE::VTABLE::NiBSplineColorInterpolator);
            checked.entry(".?AVNiBSplineCompColorInterpolator@@", RE::VTABLE::NiBSplineCompColorInterpolator);
            checked.entry(".?AVNiBSplineCompFloatInterpolator@@", RE::VTABLE::NiBSplineCompFloatInterpolator);
            checked.entry(".?AVNiBSplineCompPoint3Interpolator@@", RE::VTABLE::NiBSplineCompPoint3Interpolator);
            checked.entry(".?AVNiBSplineCompTransformInterpolator@@", RE::VTABLE::NiBSplineCompTransformInterpolator);
            checked.entry(".?AVNiBSplineFloatInterpolator@@", RE::VTABLE::NiBSplineFloatInterpolator);
            checked.entry(".?AVNiBSplineInterpolator@@", RE::VTABLE::NiBSplineInterpolator);
            checked.entry(".?AVNiBSplinePoint3Interpolator@@", RE::VTABLE::NiBSplinePoint3Interpolator);
            checked.entry(".?AVNiBSplineTransformInterpolator@@", RE::VTABLE::NiBSplineTransformInterpolator);
            checked.entry(".?AVNiMeshParticleSystem@@", RE::VTABLE::NiMeshParticleSystem);
            checked.entry(".?AVBSClearZNode@@", RE::VTABLE::BSClearZNode);
            checked.entry(".?AVBSCombinedNode@@", RE::VTABLE::BSCombinedNode);
            checked.entry(".?AVBSParticleSystemManager@@", RE::VTABLE::BSParticleSystemManager);
            checked.entry(".?AVNiBSPNode@@", RE::VTABLE::NiBSPNode);
            checked.entry(".?AVBSInstanceGroup@@", RE::VTABLE::BSInstanceGroup);
            checked.entry(".?AVBSLODMultiIndexTriShape@@", RE::VTABLE::BSLODMultiIndexTriShape);
            checked.entry(".?AVBSRotAccumTransfInterpolator@@", RE::VTABLE::BSRotAccumTransfInterpolator);
            checked.entry(".?AVBSTreadTransfInterpolator@@", RE::VTABLE::BSTreadTransfInterpolator);
            checked.entry(".?AVNiBoolInterpolator@@", RE::VTABLE::NiBoolInterpolator);
            checked.entry(".?AVNiBoolTimelineInterpolator@@", RE::VTABLE::NiBoolTimelineInterpolator);
            checked.entry(".?AVNiKeyBasedInterpolator@@", RE::VTABLE::NiKeyBasedInterpolator);
            checked.entry(".?AVNiPSysAirFieldAirFrictionCtlr@@", RE::VTABLE::NiPSysAirFieldAirFrictionCtlr);
            checked.entry(".?AVNiPSysAirFieldInheritVelocityCtlr@@", RE::VTABLE::NiPSysAirFieldInheritVelocityCtlr);
            checked.entry(".?AVNiPSysAirFieldSpreadCtlr@@", RE::VTABLE::NiPSysAirFieldSpreadCtlr);
            checked.entry(".?AVNiPSysEmitterDeclinationCtlr@@", RE::VTABLE::NiPSysEmitterDeclinationCtlr);
            checked.entry(".?AVNiPSysEmitterDeclinationVarCtlr@@", RE::VTABLE::NiPSysEmitterDeclinationVarCtlr);
            checked.entry(".?AVNiPSysEmitterInitialRadiusCtlr@@", RE::VTABLE::NiPSysEmitterInitialRadiusCtlr);
            checked.entry(".?AVNiPSysEmitterLifeSpanCtlr@@", RE::VTABLE::NiPSysEmitterLifeSpanCtlr);
            checked.entry(".?AVNiPSysEmitterPlanarAngleCtlr@@", RE::VTABLE::NiPSysEmitterPlanarAngleCtlr);
            checked.entry(".?AVNiPSysEmitterPlanarAngleVarCtlr@@", RE::VTABLE::NiPSysEmitterPlanarAngleVarCtlr);
            checked.entry(".?AVNiPSysEmitterSpeedCtlr@@", RE::VTABLE::NiPSysEmitterSpeedCtlr);
            checked.entry(".?AVNiPSysFieldAttenuationCtlr@@", RE::VTABLE::NiPSysFieldAttenuationCtlr);
            checked.entry(".?AVNiPSysFieldMagnitudeCtlr@@", RE::VTABLE::NiPSysFieldMagnitudeCtlr);
            checked.entry(".?AVNiPSysFieldMaxDistanceCtlr@@", RE::VTABLE::NiPSysFieldMaxDistanceCtlr);
            checked.entry(".?AVNiPSysGravityStrengthCtlr@@", RE::VTABLE::NiPSysGravityStrengthCtlr);
            checked.entry(".?AVNiPSysInitialRotAngleCtlr@@", RE::VTABLE::NiPSysInitialRotAngleCtlr);
            checked.entry(".?AVNiPSysInitialRotAngleVarCtlr@@", RE::VTABLE::NiPSysInitialRotAngleVarCtlr);
            checked.entry(".?AVNiPSysInitialRotSpeedCtlr@@", RE::VTABLE::NiPSysInitialRotSpeedCtlr);
            checked.entry(".?AVNiPSysInitialRotSpeedVarCtlr@@", RE::VTABLE::NiPSysInitialRotSpeedVarCtlr);
            checked.entry(".?AVNiPSysModifierActiveCtlr@@", RE::VTABLE::NiPSysModifierActiveCtlr);
            checked.entry(".?AVNiPSysModifierBoolCtlr@@", RE::VTABLE::NiPSysModifierBoolCtlr);
            checked.entry(".?AVNiPSysModifierFloatCtlr@@", RE::VTABLE::NiPSysModifierFloatCtlr);
            checked.entry(".?AVNiParticleMeshes@@", RE::VTABLE::NiParticleMeshes);
            checked.entry(".?AVNiPathInterpolator@@", RE::VTABLE::NiPathInterpolator);
            checked.entry(".?AVNiPoint3Interpolator@@", RE::VTABLE::NiPoint3Interpolator);
            checked.entry(".?AVNiQuaternionInterpolator@@", RE::VTABLE::NiQuaternionInterpolator);
            checked.entry(".?AVNiTransformInterpolator@@", RE::VTABLE::NiTransformInterpolator);
            checked.entry(".?AVBSLODTriShape@@", RE::VTABLE::BSLODTriShape);
            checked.entry(".?AVBSPSysMultiTargetEmitterCtlr@@", RE::VTABLE::BSPSysMultiTargetEmitterCtlr);
            checked.entry(".?AVNiPSysEmitterCtlr@@", RE::VTABLE::NiPSysEmitterCtlr);
            checked.entry(".?AVBSFrustumFOVController@@", RE::VTABLE::BSFrustumFOVController);
            checked.entry(".?AVNiBlendAccumTransformInterpolator@@", RE::VTABLE::NiBlendAccumTransformInterpolator);
            checked.entry(".?AVNiBoolInterpController@@", RE::VTABLE::NiBoolInterpController);
            checked.entry(".?AVNiFloatInterpController@@", RE::VTABLE::NiFloatInterpController);
            checked.entry(".?AVNiLightColorController@@", RE::VTABLE::NiLightColorController);
            checked.entry(".?AVNiLightDimmerController@@", RE::VTABLE::NiLightDimmerController);
            checked.entry(".?AVNiLightRadiusController@@", RE::VTABLE::NiLightRadiusController);
            checked.entry(".?AVNiPSysModifierCtlr@@", RE::VTABLE::NiPSysModifierCtlr);
            checked.entry(".?AVNiPoint3InterpController@@", RE::VTABLE::NiPoint3InterpController);
            checked.entry(".?AVNiVisController@@", RE::VTABLE::NiVisController);
            checked.entry(".?AVBSBlendTreadTransfInterpolator@@", RE::VTABLE::BSBlendTreadTransfInterpolator);
            checked.entry(".?AVNiBlendBoolInterpolator@@", RE::VTABLE::NiBlendBoolInterpolator);
            checked.entry(".?AVNiBlendColorInterpolator@@", RE::VTABLE::NiBlendColorInterpolator);
            checked.entry(".?AVNiBlendFloatInterpolator@@", RE::VTABLE::NiBlendFloatInterpolator);
            checked.entry(".?AVNiBlendInterpolator@@", RE::VTABLE::NiBlendInterpolator);
            checked.entry(".?AVNiBlendPoint3Interpolator@@", RE::VTABLE::NiBlendPoint3Interpolator);
            checked.entry(".?AVNiBlendQuaternionInterpolator@@", RE::VTABLE::NiBlendQuaternionInterpolator);
            checked.entry(".?AVNiBlendTransformInterpolator@@", RE::VTABLE::NiBlendTransformInterpolator);
            checked.entry(".?AVNiColorExtraDataController@@", RE::VTABLE::NiColorExtraDataController);
            checked.entry(".?AVNiExtraDataController@@", RE::VTABLE::NiExtraDataController);
            checked.entry(".?AVNiFloatExtraDataController@@", RE::VTABLE::NiFloatExtraDataController);
            checked.entry(".?AVNiFloatsExtraDataController@@", RE::VTABLE::NiFloatsExtraDataController);
            checked.entry(".?AVNiFloatsExtraDataPoint3Controller@@", RE::VTABLE::NiFloatsExtraDataPoint3Controller);
            checked.entry(".?AVNiSingleInterpController@@", RE::VTABLE::NiSingleInterpController);
            checked.entry(".?AVNiTransformController@@", RE::VTABLE::NiTransformController);
            checked.entry(".?AVBSBloodSplatterShaderProperty@@", RE::VTABLE::BSBloodSplatterShaderProperty);
            checked.entry(".?AVBSDistantTreeShaderProperty@@", RE::VTABLE::BSDistantTreeShaderProperty);
            checked.entry(".?AVBSMultiTargetTreadTransfController@@", RE::VTABLE::BSMultiTargetTreadTransfController);
            checked.entry(".?AVNiInterpController@@", RE::VTABLE::NiInterpController);
            checked.entry(".?AVNiMultiTargetTransformController@@", RE::VTABLE::NiMultiTargetTransformController);
            checked.entry(".?AVNiInterpolator@@", RE::VTABLE::NiInterpolator);
            checked.entry(".?AVNiLookAtInterpolator@@", RE::VTABLE::NiLookAtInterpolator);
            checked.entry(".?AVNiAmbientLight@@", RE::VTABLE::NiAmbientLight);
            checked.entry(".?AVBSLagBoneController@@", RE::VTABLE::BSLagBoneController);
            checked.entry(".?AVBSPlayerDistanceCheckController@@", RE::VTABLE::BSPlayerDistanceCheckController);
            checked.entry(".?AVBSSimpleScaleController@@", RE::VTABLE::BSSimpleScaleController);
            checked.entry(".?AVNiFloatController@@", RE::VTABLE::NiFloatController);
            checked.entry(".?AVNiKeyframeManager@@", RE::VTABLE::NiKeyframeManager);
            checked.entry(".?AVNiLookAtController@@", RE::VTABLE::NiLookAtController);
            checked.entry(".?AVNiPSysResetOnLoopCtlr@@", RE::VTABLE::NiPSysResetOnLoopCtlr);
            checked.entry(".?AVNiPSysUpdateCtlr@@", RE::VTABLE::NiPSysUpdateCtlr);
            checked.entry(".?AVNiPathController@@", RE::VTABLE::NiPathController);
            checked.entry(".?AVNiRollController@@", RE::VTABLE::NiRollController);
            checked.entry(".?AVNiPSysData@@", RE::VTABLE::NiPSysData);
            checked.entry(".?AVBSStripPSysData@@", RE::VTABLE::BSStripPSysData);
            checked.entry(".?AVNiMeshPSysData@@", RE::VTABLE::NiMeshPSysData);
            checked.entry(".?AVNiPSysSpawnModifier@@", RE::VTABLE::NiPSysSpawnModifier);
            checked.entry(".?AVBSPSysInheritVelocityModifier@@", RE::VTABLE::BSPSysInheritVelocityModifier);
            checked.entry(".?AVBSPSysLODModifier@@", RE::VTABLE::BSPSysLODModifier);
            checked.entry(".?AVBSPSysRecycleBoundModifier@@", RE::VTABLE::BSPSysRecycleBoundModifier);
            checked.entry(".?AVBSPSysScaleModifier@@", RE::VTABLE::BSPSysScaleModifier);
            checked.entry(".?AVBSPSysSimpleColorModifier@@", RE::VTABLE::BSPSysSimpleColorModifier);
            checked.entry(".?AVBSPSysStripUpdateModifier@@", RE::VTABLE::BSPSysStripUpdateModifier);
            checked.entry(".?AVBSPSysSubTexModifier@@", RE::VTABLE::BSPSysSubTexModifier);
            checked.entry(".?AVBSParentVelocityModifier@@", RE::VTABLE::BSParentVelocityModifier);
            checked.entry(".?AVBSWindModifier@@", RE::VTABLE::BSWindModifier);
            checked.entry(".?AVNiCollisionData@@", RE::VTABLE::NiCollisionData);
            checked.entry(".?AVNiPSysAgeDeathModifier@@", RE::VTABLE::NiPSysAgeDeathModifier);
            checked.entry(".?AVNiPSysAirFieldModifier@@", RE::VTABLE::NiPSysAirFieldModifier);
            checked.entry(".?AVNiPSysBombModifier@@", RE::VTABLE::NiPSysBombModifier);
            checked.entry(".?AVNiPSysBoundUpdateModifier@@", RE::VTABLE::NiPSysBoundUpdateModifier);
            checked.entry(".?AVNiPSysColliderManager@@", RE::VTABLE::NiPSysColliderManager);
            checked.entry(".?AVNiPSysColorModifier@@", RE::VTABLE::NiPSysColorModifier);
            checked.entry(".?AVNiPSysDragFieldModifier@@", RE::VTABLE::NiPSysDragFieldModifier);
            checked.entry(".?AVNiPSysDragModifier@@", RE::VTABLE::NiPSysDragModifier);
            checked.entry(".?AVNiPSysFieldModifier@@", RE::VTABLE::NiPSysFieldModifier);
            checked.entry(".?AVNiPSysGravityFieldModifier@@", RE::VTABLE::NiPSysGravityFieldModifier);
            checked.entry(".?AVNiPSysGravityModifier@@", RE::VTABLE::NiPSysGravityModifier);
            checked.entry(".?AVNiPSysGrowFadeModifier@@", RE::VTABLE::NiPSysGrowFadeModifier);
            checked.entry(".?AVNiPSysMeshUpdateModifier@@", RE::VTABLE::NiPSysMeshUpdateModifier);
            checked.entry(".?AVNiPSysModifier@@", RE::VTABLE::NiPSysModifier);
            checked.entry(".?AVNiPSysPositionModifier@@", RE::VTABLE::NiPSysPositionModifier);
            checked.entry(".?AVNiPSysRadialFieldModifier@@", RE::VTABLE::NiPSysRadialFieldModifier);
            checked.entry(".?AVNiPSysRotationModifier@@", RE::VTABLE::NiPSysRotationModifier);
            checked.entry(".?AVNiPSysTurbulenceFieldModifier@@", RE::VTABLE::NiPSysTurbulenceFieldModifier);
            checked.entry(".?AVNiPSysVortexFieldModifier@@", RE::VTABLE::NiPSysVortexFieldModifier);
            checked.entry(".?AVBSBoneLODExtraData@@", RE::VTABLE::BSBoneLODExtraData);
            checked.entry(".?AVBSBoneMap@@", RE::VTABLE::BSBoneMap);
            checked.entry(".?AVBSDismembermentExtraData@@", RE::VTABLE::BSDismembermentExtraData);
            checked.entry(".?AVBSDismembermentLimbExtraData@@", RE::VTABLE::BSDismembermentLimbExtraData);
            checked.entry(".?AVBSDynPosData@@", RE::VTABLE::BSDynPosData);
            checked.entry(".?AVBSEyeCenterExtraData@@", RE::VTABLE::BSEyeCenterExtraData);
            checked.entry(".?AVBSFaceGenBaseMorphExtraData@@", RE::VTABLE::BSFaceGenBaseMorphExtraData);
            checked.entry(".?AVBSFaceGenModelExtraData@@", RE::VTABLE::BSFaceGenModelExtraData);
            checked.entry(".?AVBSFurnitureMarkerNode@@", RE::VTABLE::BSFurnitureMarkerNode);
            checked.entry(".?AVBSInvMarker@@", RE::VTABLE::BSInvMarker);
            checked.entry(".?AVBSNonUniformScaleExtraData@@", RE::VTABLE::BSNonUniformScaleExtraData);
            checked.entry(".?AVBSPackedCombinedGeomDataExtra@@", RE::VTABLE::BSPackedCombinedGeomDataExtra);
            checked.entry(".?AVBSPackedCombinedSharedGeomDataExtra@@", RE::VTABLE::BSPackedCombinedSharedGeomDataExtra);
            checked.entry(".?AVBSPistonController@@", RE::VTABLE::BSPistonController);
            checked.entry(".?AVBSPositionData@@", RE::VTABLE::BSPositionData);
            checked.entry(".?AVBSSegmentDataStorage@@", RE::VTABLE::BSSegmentDataStorage);
            checked.entry(".?AVBSShaderMaterialExtraData@@", RE::VTABLE::BSShaderMaterialExtraData);
            checked.entry(".?AVBSSplatterExtraData@@", RE::VTABLE::BSSplatterExtraData);
            checked.entry(".?AVBSTransformExtra@@", RE::VTABLE::BSTransformExtra);
            checked.entry(".?AVBSWArray@@", RE::VTABLE::BSWArray);
            checked.entry(".?AVIDebugText@@", RE::VTABLE::IDebugText);
            checked.entry(".?AVNiFloatsExtraData@@", RE::VTABLE::NiFloatsExtraData);
            checked.entry(".?AVNiIntegersExtraData@@", RE::VTABLE::NiIntegersExtraData);
            checked.entry(".?AVNiParticleMeshesData@@", RE::VTABLE::NiParticleMeshesData);
            checked.entry(".?AVNiParticlesData@@", RE::VTABLE::NiParticlesData);
            checked.entry(".?AVNiStringsExtraData@@", RE::VTABLE::NiStringsExtraData);
            checked.entry(".?AVNiSwitchStringExtraData@@", RE::VTABLE::NiSwitchStringExtraData);
            checked.entry(".?AVNiVectorExtraData@@", RE::VTABLE::NiVectorExtraData);
            checked.entry(".?AVPArrayPoint@@", RE::VTABLE::PArrayPoint);
            checked.entry(".?AUGrabRotationHandler@@", RE::VTABLE::GrabRotationHandler);
            checked.entry(".?AVNiPSysCollider@@", RE::VTABLE::NiPSysCollider);
            checked.entry(".?AVNiPSysPlanarCollider@@", RE::VTABLE::NiPSysPlanarCollider);
            checked.entry(".?AVNiPSysSphericalCollider@@", RE::VTABLE::NiPSysSphericalCollider);
            checked.entry(".?AURunHandler@@", RE::VTABLE::RunHandler);
            checked.entry(".?AUSprintHandler@@", RE::VTABLE::SprintHandler);
            checked.entry(".?AUTogglePOVHandler@@", RE::VTABLE::TogglePOVHandler);
            checked.entry(".?AVBSFogProperty@@", RE::VTABLE::BSFogProperty);
            checked.entry(".?AVBSGrabIKNote@@", RE::VTABLE::BSGrabIKNote);
            checked.entry(".?AVBSLookIKNote@@", RE::VTABLE::BSLookIKNote);
            checked.entry(".?AUMovementHandler@@", RE::VTABLE::MovementHandler);
            checked.entry(".?AUToggleRunHandler@@", RE::VTABLE::ToggleRunHandler);
            checked.entry(".?AVBSAnimNotes@@", RE::VTABLE::BSAnimNotes);
            checked.entry(".?AVBSNodeReferences@@", RE::VTABLE::BSNodeReferences);
            checked.entry(".?AVBSReference@@", RE::VTABLE::BSReference);
            checked.entry(".?AUGFxConvertHandler@@", RE::VTABLE::GFxConvertHandler);
            checked.entry(".?AVNiAdditionalGeometryData@@", RE::VTABLE::NiAdditionalGeometryData);
            checked.entry(".?AVNiBSplineBasisData@@", RE::VTABLE::NiBSplineBasisData);
            checked.entry(".?AVNiBSplineData@@", RE::VTABLE::NiBSplineData);
            checked.entry(".?AVNiBoolData@@", RE::VTABLE::NiBoolData);
            checked.entry(".?AVNiColorData@@", RE::VTABLE::NiColorData);
            checked.entry(".?AVNiFloatData@@", RE::VTABLE::NiFloatData);
            checked.entry(".?AVNiMorphData@@", RE::VTABLE::NiMorphData);
            checked.entry(".?AVNiPSysEmitterCtlrData@@", RE::VTABLE::NiPSysEmitterCtlrData);
            checked.entry(".?AVNiPosData@@", RE::VTABLE::NiPosData);
            checked.entry(".?AVNiRotData@@", RE::VTABLE::NiRotData);
            checked.entry(".?AVNiSequenceStreamHelper@@", RE::VTABLE::NiSequenceStreamHelper);
            checked.entry(".?AVNiSkinData@@", RE::VTABLE::NiSkinData);
            checked.entry(".?AVNiSkinPartition@@", RE::VTABLE::NiSkinPartition);
            checked.entry(".?AVNiTransformData@@", RE::VTABLE::NiTransformData);
            checked.entry(".?AVNiUVData@@", RE::VTABLE::NiUVData);
            checked.entry(".?AUQuickSaveLoadHandler@@", RE::VTABLE::QuickSaveLoadHandler);
            checked.entry(".?AVhkBlockStreamAllocator@@", RE::VTABLE::hkBlockStreamAllocator);
            checked.entry(".?AVQueuedPromoteLocationReferencesTask@@", RE::VTABLE::QueuedPromoteLocationReferencesTask);
            checked.entry(".?AVQueuedPromoteQuestTask@@", RE::VTABLE::QueuedPromoteQuestTask);
            checked.entry(".?AVQueuedPromoteReferencesTask@@", RE::VTABLE::QueuedPromoteReferencesTask);
            checked.entry(".?AVhkProcessHandler@@", RE::VTABLE::hkProcessHandler);
            checked.entry(".?AVMovementMessageActorCollision@@", RE::VTABLE::MovementMessageActorCollision);
            checked.entry(".?AVMovementMessageNewPath@@", RE::VTABLE::MovementMessageNewPath);
            checked.entry(".?AVhknpBroadPhaseConfig@@", RE::VTABLE::hknpBroadPhaseConfig);
            checked.entry(".?AVTESPackageData@@", RE::VTABLE::TESPackageData);
            checked.entry(".?AUMovementStateTransformOverride@@", RE::VTABLE::MovementStateTransformOverride);
            checked.entry(".?AVOwnedCameraEffectController@@", RE::VTABLE::OwnedCameraEffectController);
            checked.entry(".?AVOwnedController@@", RE::VTABLE::OwnedController);
            checked.entry(".?AVhknpSurfaceVelocity@@", RE::VTABLE::hknpSurfaceVelocity);
            checked.entry(".?AVBSParabolicCullingProcess@@", RE::VTABLE::BSParabolicCullingProcess);
            checked.entry(".?AVIAIWorldLocationHandle@@", RE::VTABLE::IAIWorldLocationHandle);
            checked.entry(".?AVPackageLocation@@", RE::VTABLE::PackageLocation);
            checked.entry(".?AVActorKnowledge@@", RE::VTABLE::ActorKnowledge);
            checked.entry(".?AVBSNavmeshObstacleData@@", RE::VTABLE::BSNavmeshObstacleData);
            checked.entry(".?AUbhkIAddToWorld@@", RE::VTABLE::bhkIAddToWorld);
            checked.entry(".?AVIMovementQueryPathFollowing@@", RE::VTABLE::IMovementQueryPathFollowing);
            checked.entry(".?AVAnimationObject@@", RE::VTABLE::AnimationObject);
            checked.entry(".?AVBleedoutCameraState@@", RE::VTABLE::BleedoutCameraState);
            checked.entry(".?AVFurnitureCameraState@@", RE::VTABLE::FurnitureCameraState);
            checked.entry(".?AVHorseCameraState@@", RE::VTABLE::HorseCameraState);
            checked.entry(".?AVAutoPropGetFunction@Internal@BSScript@@", RE::VTABLE::BSScript__Internal__AutoPropGetFunction);
            checked.entry(".?AVAutoPropSetFunction@Internal@BSScript@@", RE::VTABLE::BSScript__Internal__AutoPropSetFunction);
            checked.entry(".?AVNativeFunctionStub@Internal@BSScript@@", RE::VTABLE::BSScript__Internal__NativeFunctionStub);
            checked.entry(".?AVAutoVanityState@@", RE::VTABLE::AutoVanityState);
            checked.entry(".?AVIronSightsState@@", RE::VTABLE::IronSightsState);
            checked.entry(".?AVPlayerCameraTransitionState@@", RE::VTABLE::PlayerCameraTransitionState);
            checked.entry(".?AVTweenMenuCameraState@@", RE::VTABLE::TweenMenuCameraState);
            checked.entry(".?AVVATSCameraState@@", RE::VTABLE::VATSCameraState);
            checked.entry(".?AVPathingDoor@@", RE::VTABLE::PathingDoor);
            checked.entry(".?AVArchiveFile@@", RE::VTABLE::ArchiveFile);
            checked.entry(".?AVBSImagespaceComputeShader@@", RE::VTABLE::BSImagespaceComputeShader);
            checked.entry(".?AVBSImagespaceShader@@", RE::VTABLE::BSImagespaceShader);
            checked.entry(".?AVBSImagespaceShaderAlphaBlend@@", RE::VTABLE::BSImagespaceShaderAlphaBlend);
            checked.entry(".?AVBSImagespaceShaderAmbientOcclusion@@", RE::VTABLE::BSImagespaceShaderAmbientOcclusion);
            checked.entry(".?AVBSImagespaceShaderAmbientOcclusionBlur@@", RE::VTABLE::BSImagespaceShaderAmbientOcclusionBlur);
            checked.entry(".?AVBSImagespaceShaderBlur11@@", RE::VTABLE::BSImagespaceShaderBlur11);
            checked.entry(".?AVBSImagespaceShaderBlur13@@", RE::VTABLE::BSImagespaceShaderBlur13);
            checked.entry(".?AVBSImagespaceShaderBlur15@@", RE::VTABLE::BSImagespaceShaderBlur15);
            checked.entry(".?AVBSImagespaceShaderBlur3@@", RE::VTABLE::BSImagespaceShaderBlur3);
            checked.entry(".?AVBSImagespaceShaderBlur5@@", RE::VTABLE::BSImagespaceShaderBlur5);
            checked.entry(".?AVBSImagespaceShaderBlur7@@", RE::VTABLE::BSImagespaceShaderBlur7);
            checked.entry(".?AVBSImagespaceShaderBlur9@@", RE::VTABLE::BSImagespaceShaderBlur9);
            checked.entry(".?AVBSImagespaceShaderBlurX11_480CS@@", RE::VTABLE::BSImagespaceShaderBlurX11_480CS);
            checked.entry(".?AVBSImagespaceShaderBlurX13_480CS@@", RE::VTABLE::BSImagespaceShaderBlurX13_480CS);
            checked.entry(".?AVBSImagespaceShaderBlurX15_480CS@@", RE::VTABLE::BSImagespaceShaderBlurX15_480CS);
            checked.entry(".?AVBSImagespaceShaderBlurX3_480CS@@", RE::VTABLE::BSImagespaceShaderBlurX3_480CS);
            checked.entry(".?AVBSImagespaceShaderBlurX5_480CS@@", RE::VTABLE::BSImagespaceShaderBlurX5_480CS);
            checked.entry(".?AVBSImagespaceShaderBlurX7_480CS@@", RE::VTABLE::BSImagespaceShaderBlurX7_480CS);
            checked.entry(".?AVBSImagespaceShaderBlurX9_480CS@@", RE::VTABLE::BSImagespaceShaderBlurX9_480CS);
            checked.entry(".?AVBSImagespaceShaderBlurY11_270CS@@", RE::VTABLE::BSImagespaceShaderBlurY11_270CS);
            checked.entry(".?AVBSImagespaceShaderBlurY13_270CS@@", RE::VTABLE::BSImagespaceShaderBlurY13_270CS);
            checked.entry(".?AVBSImagespaceShaderBlurY15_270CS@@", RE::VTABLE::BSImagespaceShaderBlurY15_270CS);
            checked.entry(".?AVBSImagespaceShaderBlurY3_270CS@@", RE::VTABLE::BSImagespaceShaderBlurY3_270CS);
            checked.entry(".?AVBSImagespaceShaderBlurY5_270CS@@", RE::VTABLE::BSImagespaceShaderBlurY5_270CS);
            checked.entry(".?AVBSImagespaceShaderBlurY7_270CS@@", RE::VTABLE::BSImagespaceShaderBlurY7_270CS);
            checked.entry(".?AVBSImagespaceShaderBlurY9_270CS@@", RE::VTABLE::BSImagespaceShaderBlurY9_270CS);
            checked.entry(".?AVBSImagespaceShaderBokehDepthOfFieldPass1@@", RE::VTABLE::BSImagespaceShaderBokehDepthOfFieldPass1);
            checked.entry(".?AVBSImagespaceShaderBokehDepthOfFieldPass2@@", RE::VTABLE::BSImagespaceShaderBokehDepthOfFieldPass2);
            checked.entry(".?AVBSImagespaceShaderBokehDepthOfFieldPass3@@", RE::VTABLE::BSImagespaceShaderBokehDepthOfFieldPass3);
            checked.entry(".?AVBSImagespaceShaderBokehDepthOfFieldPass4@@", RE::VTABLE::BSImagespaceShaderBokehDepthOfFieldPass4);
            checked.entry(".?AVBSImagespaceShaderBokehDepthOfFieldPass4Fogged@@", RE::VTABLE::BSImagespaceShaderBokehDepthOfFieldPass4Fogged);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlur11@@", RE::VTABLE::BSImagespaceShaderBrightPassBlur11);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlur13@@", RE::VTABLE::BSImagespaceShaderBrightPassBlur13);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlur15@@", RE::VTABLE::BSImagespaceShaderBrightPassBlur15);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlur3@@", RE::VTABLE::BSImagespaceShaderBrightPassBlur3);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlur5@@", RE::VTABLE::BSImagespaceShaderBrightPassBlur5);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlur7@@", RE::VTABLE::BSImagespaceShaderBrightPassBlur7);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlur9@@", RE::VTABLE::BSImagespaceShaderBrightPassBlur9);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlurY11_270CS@@", RE::VTABLE::BSImagespaceShaderBrightPassBlurY11_270CS);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlurY13_270CS@@", RE::VTABLE::BSImagespaceShaderBrightPassBlurY13_270CS);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlurY15_270CS@@", RE::VTABLE::BSImagespaceShaderBrightPassBlurY15_270CS);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlurY3_270CS@@", RE::VTABLE::BSImagespaceShaderBrightPassBlurY3_270CS);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlurY5_270CS@@", RE::VTABLE::BSImagespaceShaderBrightPassBlurY5_270CS);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlurY7_270CS@@", RE::VTABLE::BSImagespaceShaderBrightPassBlurY7_270CS);
            checked.entry(".?AVBSImagespaceShaderBrightPassBlurY9_270CS@@", RE::VTABLE::BSImagespaceShaderBrightPassBlurY9_270CS);
            checked.entry(".?AVBSImagespaceShaderBrightPassHDRBlurY15_1024CS@@", RE::VTABLE::BSImagespaceShaderBrightPassHDRBlurY15_1024CS);
            checked.entry(".?AVBSImagespaceShaderBrightPassHDRBlurY15_180CS@@", RE::VTABLE::BSImagespaceShaderBrightPassHDRBlurY15_180CS);
            checked.entry(".?AVBSImagespaceShaderBrightPassHDRBlurY15_270CS@@", RE::VTABLE::BSImagespaceShaderBrightPassHDRBlurY15_270CS);
            checked.entry(".?AVBSImagespaceShaderCopy@@", RE::VTABLE::BSImagespaceShaderCopy);
            checked.entry(".?AVBSImagespaceShaderCopyScaleBias@@", RE::VTABLE::BSImagespaceShaderCopyScaleBias);
            checked.entry(".?AVBSImagespaceShaderCopyStencil@@", RE::VTABLE::BSImagespaceShaderCopyStencil);
            checked.entry(".?AVBSImagespaceShaderCopyVisAlpha@@", RE::VTABLE::BSImagespaceShaderCopyVisAlpha);
            checked.entry(".?AVBSImagespaceShaderCopyWaterMask@@", RE::VTABLE::BSImagespaceShaderCopyWaterMask);
            checked.entry(".?AVBSImagespaceShaderDepthOfField@@", RE::VTABLE::BSImagespaceShaderDepthOfField);
            checked.entry(".?AVBSImagespaceShaderDepthOfFieldFogged@@", RE::VTABLE::BSImagespaceShaderDepthOfFieldFogged);
            checked.entry(".?AVBSImagespaceShaderDepthOfFieldSplitScreen@@", RE::VTABLE::BSImagespaceShaderDepthOfFieldSplitScreen);
            checked.entry(".?AVBSImagespaceShaderDistantBlur@@", RE::VTABLE::BSImagespaceShaderDistantBlur);
            checked.entry(".?AVBSImagespaceShaderDistantBlurFogged@@", RE::VTABLE::BSImagespaceShaderDistantBlurFogged);
            checked.entry(".?AVBSImagespaceShaderDoubleVision@@", RE::VTABLE::BSImagespaceShaderDoubleVision);
            checked.entry(".?AVBSImagespaceShaderDownsampleDepth@@", RE::VTABLE::BSImagespaceShaderDownsampleDepth);
            checked.entry(".?AVBSImagespaceShaderFXAA@@", RE::VTABLE::BSImagespaceShaderFXAA);
            checked.entry(".?AVBSImagespaceShaderFullScreenColor@@", RE::VTABLE::BSImagespaceShaderFullScreenColor);
            checked.entry(".?AVBSImagespaceShaderGammaCorrect@@", RE::VTABLE::BSImagespaceShaderGammaCorrect);
            checked.entry(".?AVBSImagespaceShaderGammaCorrectLUT@@", RE::VTABLE::BSImagespaceShaderGammaCorrectLUT);
            checked.entry(".?AVBSImagespaceShaderGammaCorrectResize@@", RE::VTABLE::BSImagespaceShaderGammaCorrectResize);
            checked.entry(".?AVBSImagespaceShaderGammaLinearize@@", RE::VTABLE::BSImagespaceShaderGammaLinearize);
            checked.entry(".?AVBSImagespaceShaderGreyScale@@", RE::VTABLE::BSImagespaceShaderGreyScale);
            checked.entry(".?AVBSImagespaceShaderHDRBlurX15_1024CS@@", RE::VTABLE::BSImagespaceShaderHDRBlurX15_1024CS);
            checked.entry(".?AVBSImagespaceShaderHDRBlurX15_320CS@@", RE::VTABLE::BSImagespaceShaderHDRBlurX15_320CS);
            checked.entry(".?AVBSImagespaceShaderHDRBlurX15_480CS@@", RE::VTABLE::BSImagespaceShaderHDRBlurX15_480CS);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample16@@", RE::VTABLE::BSImagespaceShaderHDRDownSample16);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample16LightAdapt@@", RE::VTABLE::BSImagespaceShaderHDRDownSample16LightAdapt);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample16Lum@@", RE::VTABLE::BSImagespaceShaderHDRDownSample16Lum);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample16LumCS@@", RE::VTABLE::BSImagespaceShaderHDRDownSample16LumCS);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample16LumClamp@@", RE::VTABLE::BSImagespaceShaderHDRDownSample16LumClamp);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample2LightAdaptCS@@", RE::VTABLE::BSImagespaceShaderHDRDownSample2LightAdaptCS);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample4@@", RE::VTABLE::BSImagespaceShaderHDRDownSample4);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample4CS@@", RE::VTABLE::BSImagespaceShaderHDRDownSample4CS);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample4LightAdapt@@", RE::VTABLE::BSImagespaceShaderHDRDownSample4LightAdapt);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample4LumCS@@", RE::VTABLE::BSImagespaceShaderHDRDownSample4LumCS);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample4LumClamp@@", RE::VTABLE::BSImagespaceShaderHDRDownSample4LumClamp);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample4RGB2Lum@@", RE::VTABLE::BSImagespaceShaderHDRDownSample4RGB2Lum);
            checked.entry(".?AVBSImagespaceShaderHDRDownSample64RGB2LumCS@@", RE::VTABLE::BSImagespaceShaderHDRDownSample64RGB2LumCS);
            checked.entry(".?AVBSImagespaceShaderHDRTonemapBlendCinematic@@", RE::VTABLE::BSImagespaceShaderHDRTonemapBlendCinematic);
            checked.entry(".?AVBSImagespaceShaderHDRTonemapBlendCinematicFade@@", RE::VTABLE::BSImagespaceShaderHDRTonemapBlendCinematicFade);
            checked.entry(".?AVBSImagespaceShaderHUDGlass@@", RE::VTABLE::BSImagespaceShaderHUDGlass);
            checked.entry(".?AVBSImagespaceShaderHUDGlassBlurX@@", RE::VTABLE::BSImagespaceShaderHUDGlassBlurX);
            checked.entry(".?AVBSImagespaceShaderHUDGlassBlurY@@", RE::VTABLE::BSImagespaceShaderHUDGlassBlurY);
            checked.entry(".?AVBSImagespaceShaderHUDGlassClear@@", RE::VTABLE::BSImagespaceShaderHUDGlassClear);
            checked.entry(".?AVBSImagespaceShaderHUDGlassCopy@@", RE::VTABLE::BSImagespaceShaderHUDGlassCopy);
            checked.entry(".?AVBSImagespaceShaderHUDGlassDropShadow@@", RE::VTABLE::BSImagespaceShaderHUDGlassDropShadow);
            checked.entry(".?AVBSImagespaceShaderHUDGlassMarkers@@", RE::VTABLE::BSImagespaceShaderHUDGlassMarkers);
            checked.entry(".?AVBSImagespaceShaderLensFlare@@", RE::VTABLE::BSImagespaceShaderLensFlare);
            checked.entry(".?AVBSImagespaceShaderLensFlareVisibility@@", RE::VTABLE::BSImagespaceShaderLensFlareVisibility);
            checked.entry(".?AVBSImagespaceShaderLocalMap@@", RE::VTABLE::BSImagespaceShaderLocalMap);
            checked.entry(".?AVBSImagespaceShaderLocalMapCompanion@@", RE::VTABLE::BSImagespaceShaderLocalMapCompanion);
            checked.entry(".?AVBSImagespaceShaderMap@@", RE::VTABLE::BSImagespaceShaderMap);
            checked.entry(".?AVBSImagespaceShaderModMenuGlowComposite@@", RE::VTABLE::BSImagespaceShaderModMenuGlowComposite);
            checked.entry(".?AVBSImagespaceShaderMotionBlur@@", RE::VTABLE::BSImagespaceShaderMotionBlur);
            checked.entry(".?AVBSImagespaceShaderNoiseNormalmap@@", RE::VTABLE::BSImagespaceShaderNoiseNormalmap);
            checked.entry(".?AVBSImagespaceShaderNoiseScrollAndBlend@@", RE::VTABLE::BSImagespaceShaderNoiseScrollAndBlend);
            checked.entry(".?AVBSImagespaceShaderNonHDRBlur11@@", RE::VTABLE::BSImagespaceShaderNonHDRBlur11);
            checked.entry(".?AVBSImagespaceShaderNonHDRBlur13@@", RE::VTABLE::BSImagespaceShaderNonHDRBlur13);
            checked.entry(".?AVBSImagespaceShaderNonHDRBlur15@@", RE::VTABLE::BSImagespaceShaderNonHDRBlur15);
            checked.entry(".?AVBSImagespaceShaderNonHDRBlur3@@", RE::VTABLE::BSImagespaceShaderNonHDRBlur3);
            checked.entry(".?AVBSImagespaceShaderNonHDRBlur5@@", RE::VTABLE::BSImagespaceShaderNonHDRBlur5);
            checked.entry(".?AVBSImagespaceShaderNonHDRBlur7@@", RE::VTABLE::BSImagespaceShaderNonHDRBlur7);
            checked.entry(".?AVBSImagespaceShaderNonHDRBlur9@@", RE::VTABLE::BSImagespaceShaderNonHDRBlur9);
            checked.entry(".?AVBSImagespaceShaderPipboyScreen@@", RE::VTABLE::BSImagespaceShaderPipboyScreen);
            checked.entry(".?AVBSImagespaceShaderRadialBlur@@", RE::VTABLE::BSImagespaceShaderRadialBlur);
            checked.entry(".?AVBSImagespaceShaderRadialBlurHigh@@", RE::VTABLE::BSImagespaceShaderRadialBlurHigh);
            checked.entry(".?AVBSImagespaceShaderRadialBlurMedium@@", RE::VTABLE::BSImagespaceShaderRadialBlurMedium);
            checked.entry(".?AVBSImagespaceShaderRefraction@@", RE::VTABLE::BSImagespaceShaderRefraction);
            checked.entry(".?AVBSImagespaceShaderSAOBlurH@@", RE::VTABLE::BSImagespaceShaderSAOBlurH);
            checked.entry(".?AVBSImagespaceShaderSAOBlurHCS@@", RE::VTABLE::BSImagespaceShaderSAOBlurHCS);
            checked.entry(".?AVBSImagespaceShaderSAOBlurV@@", RE::VTABLE::BSImagespaceShaderSAOBlurV);
            checked.entry(".?AVBSImagespaceShaderSAOBlurVCS@@", RE::VTABLE::BSImagespaceShaderSAOBlurVCS);
            checked.entry(".?AVBSImagespaceShaderSAOCameraAndMipsZCS@@", RE::VTABLE::BSImagespaceShaderSAOCameraAndMipsZCS);
            checked.entry(".?AVBSImagespaceShaderSAOCameraZ@@", RE::VTABLE::BSImagespaceShaderSAOCameraZ);
            checked.entry(".?AVBSImagespaceShaderSAOCameraZCS@@", RE::VTABLE::BSImagespaceShaderSAOCameraZCS);
            checked.entry(".?AVBSImagespaceShaderSAOMinify@@", RE::VTABLE::BSImagespaceShaderSAOMinify);
            checked.entry(".?AVBSImagespaceShaderSAOMinifyCS@@", RE::VTABLE::BSImagespaceShaderSAOMinifyCS);
            checked.entry(".?AVBSImagespaceShaderSAOMipsZCS@@", RE::VTABLE::BSImagespaceShaderSAOMipsZCS);
            checked.entry(".?AVBSImagespaceShaderSAORawAO@@", RE::VTABLE::BSImagespaceShaderSAORawAO);
            checked.entry(".?AVBSImagespaceShaderSAORawAOCS@@", RE::VTABLE::BSImagespaceShaderSAORawAOCS);
            checked.entry(".?AVBSImagespaceShaderSAORawAOEditor@@", RE::VTABLE::BSImagespaceShaderSAORawAOEditor);
            checked.entry(".?AVBSImagespaceShaderSSLRBlurH@@", RE::VTABLE::BSImagespaceShaderSSLRBlurH);
            checked.entry(".?AVBSImagespaceShaderSSLRBlurV@@", RE::VTABLE::BSImagespaceShaderSSLRBlurV);
            checked.entry(".?AVBSImagespaceShaderSSLRPrepass@@", RE::VTABLE::BSImagespaceShaderSSLRPrepass);
            checked.entry(".?AVBSImagespaceShaderSSLRRaytracing@@", RE::VTABLE::BSImagespaceShaderSSLRRaytracing);
            checked.entry(".?AVBSImagespaceShaderTemporalAA@@", RE::VTABLE::BSImagespaceShaderTemporalAA);
            checked.entry(".?AVBSImagespaceShaderTemporalAAPipboy@@", RE::VTABLE::BSImagespaceShaderTemporalAAPipboy);
            checked.entry(".?AVBSImagespaceShaderTemporalAAPowerArmorPipboy@@", RE::VTABLE::BSImagespaceShaderTemporalAAPowerArmorPipboy);
            checked.entry(".?AVBSImagespaceShaderTextureMask@@", RE::VTABLE::BSImagespaceShaderTextureMask);
            checked.entry(".?AVBSImagespaceShaderUpsampleDynamicResolution@@", RE::VTABLE::BSImagespaceShaderUpsampleDynamicResolution);
            checked.entry(".?AVBSImagespaceShaderVLSApplication@@", RE::VTABLE::BSImagespaceShaderVLSApplication);
            checked.entry(".?AVBSImagespaceShaderVLSComposite@@", RE::VTABLE::BSImagespaceShaderVLSComposite);
            checked.entry(".?AVBSImagespaceShaderVLSScatterAccum@@", RE::VTABLE::BSImagespaceShaderVLSScatterAccum);
            checked.entry(".?AVBSImagespaceShaderVLSSliceCoord@@", RE::VTABLE::BSImagespaceShaderVLSSliceCoord);
            checked.entry(".?AVBSImagespaceShaderVLSSliceInterp@@", RE::VTABLE::BSImagespaceShaderVLSSliceInterp);
            checked.entry(".?AVBSImagespaceShaderVLSSliceScatterInterp@@", RE::VTABLE::BSImagespaceShaderVLSSliceScatterInterp);
            checked.entry(".?AVBSImagespaceShaderVLSSliceScatterRay@@", RE::VTABLE::BSImagespaceShaderVLSSliceScatterRay);
            checked.entry(".?AVBSImagespaceShaderVLSSliceStencil@@", RE::VTABLE::BSImagespaceShaderVLSSliceStencil);
            checked.entry(".?AVBSImagespaceShaderVLSSpotLight@@", RE::VTABLE::BSImagespaceShaderVLSSpotLight);
            checked.entry(".?AVBSImagespaceShaderVatsTarget@@", RE::VTABLE::BSImagespaceShaderVatsTarget);
            checked.entry(".?AVBSImagespaceShaderVatsTargetDebug@@", RE::VTABLE::BSImagespaceShaderVatsTargetDebug);
            checked.entry(".?AVBSImagespaceShaderWaterBlendHeightmaps@@", RE::VTABLE::BSImagespaceShaderWaterBlendHeightmaps);
            checked.entry(".?AVBSImagespaceShaderWaterDisplacementClearSimulation@@", RE::VTABLE::BSImagespaceShaderWaterDisplacementClearSimulation);
            checked.entry(".?AVBSImagespaceShaderWaterDisplacementNormals@@", RE::VTABLE::BSImagespaceShaderWaterDisplacementNormals);
            checked.entry(".?AVBSImagespaceShaderWaterDisplacementRainRipple@@", RE::VTABLE::BSImagespaceShaderWaterDisplacementRainRipple);
            checked.entry(".?AVBSImagespaceShaderWaterDisplacementTexOffset@@", RE::VTABLE::BSImagespaceShaderWaterDisplacementTexOffset);
            checked.entry(".?AVBSImagespaceShaderWaterDisplacementWadingRipple@@", RE::VTABLE::BSImagespaceShaderWaterDisplacementWadingRipple);
            checked.entry(".?AVBSImagespaceShaderWaterRainHeightmap@@", RE::VTABLE::BSImagespaceShaderWaterRainHeightmap);
            checked.entry(".?AVBSImagespaceShaderWaterSmoothHeightmap@@", RE::VTABLE::BSImagespaceShaderWaterSmoothHeightmap);
            checked.entry(".?AVBSImagespaceShaderWaterWadingHeightmap@@", RE::VTABLE::BSImagespaceShaderWaterWadingHeightmap);
            checked.entry(".?AVBSLightingShaderMaterialDismemberment@@", RE::VTABLE::BSLightingShaderMaterialDismemberment);
            checked.entry(".?AVBSLightingShaderMaterialEye@@", RE::VTABLE::BSLightingShaderMaterialEye);
            checked.entry(".?AVBSLightingShaderMaterialHairTint@@", RE::VTABLE::BSLightingShaderMaterialHairTint);
            checked.entry(".?AVBSLightingShaderMaterialLODLandscape@@", RE::VTABLE::BSLightingShaderMaterialLODLandscape);
            checked.entry(".?AVBSLightingShaderMaterialLandscape@@", RE::VTABLE::BSLightingShaderMaterialLandscape);
            checked.entry(".?AVBSLightingShaderMaterialMultiLayerParallax@@", RE::VTABLE::BSLightingShaderMaterialMultiLayerParallax);
            checked.entry(".?AVBSLightingShaderMaterialParallax@@", RE::VTABLE::BSLightingShaderMaterialParallax);
            checked.entry(".?AVBSLightingShaderMaterialParallaxOcc@@", RE::VTABLE::BSLightingShaderMaterialParallaxOcc);
            checked.entry(".?AVBSLightingShaderMaterialSnow@@", RE::VTABLE::BSLightingShaderMaterialSnow);
            checked.entry(".?AVCompressedArchiveFile@@", RE::VTABLE::CompressedArchiveFile);
            checked.entry(".?AVMovementArbiter@@", RE::VTABLE::MovementArbiter);
            checked.entry(".?AVMovementHandlerArbiter@@", RE::VTABLE::MovementHandlerArbiter);
            checked.entry(".?AVMovementPathManagerArbiter@@", RE::VTABLE::MovementPathManagerArbiter);
            checked.entry(".?AVMovementPostUpdateArbiter@@", RE::VTABLE::MovementPostUpdateArbiter);
            checked.entry(".?AVMovementTweenerArbiter@@", RE::VTABLE::MovementTweenerArbiter);
            checked.entry(".?AVImageSpaceEffectBlurCS@@", RE::VTABLE::ImageSpaceEffectBlurCS);
            checked.entry(".?AVImageSpaceEffectBlur@@", RE::VTABLE::ImageSpaceEffectBlur);
            checked.entry(".?AVZeroOverheadHeap@@", RE::VTABLE::ZeroOverheadHeap);
            checked.entry(".?AVBSGamepadDevice@@", RE::VTABLE::BSGamepadDevice);
            checked.entry(".?AVBSPCGamepadDevice@@", RE::VTABLE::BSPCGamepadDevice);
            checked.entry(".?AVBSPCGamepadDeviceDelegate@@", RE::VTABLE::BSPCGamepadDeviceDelegate);
            checked.entry(".?AVIMovementQueryPathingState@@", RE::VTABLE::IMovementQueryPathingState);
            checked.entry(".?AVMovementAgent@@", RE::VTABLE::MovementAgent);
            checked.entry(".?AUIPipelineStageInterface@@", RE::VTABLE::IPipelineStageInterface);
            checked.entry(".?AUIMovementPlannerAgent@@", RE::VTABLE::IMovementPlannerAgent);
            checked.entry(".?AUIMovementPathManagerAgent@@", RE::VTABLE::IMovementPathManagerAgent);
            checked.entry(".?AUIMovementHandlerAgent@@", RE::VTABLE::IMovementHandlerAgent);
            checked.entry(".?AVIMovementPlayIdleResult@@", RE::VTABLE::IMovementPlayIdleResult);
            checked.entry(".?AUIMovementTweenerAgent@@", RE::VTABLE::IMovementTweenerAgent);
            checked.entry(".?AVMovementHandlerAgent@@", RE::VTABLE::MovementHandlerAgent);
            checked.entry(".?AVMovementHandlerAgentAngleGain@@", RE::VTABLE::MovementHandlerAgentAngleGain);
            checked.entry(".?AVMovementHandlerAgentAnglePassThrough@@", RE::VTABLE::MovementHandlerAgentAnglePassThrough);
            checked.entry(".?AVMovementHandlerAgentAnimationDriven@@", RE::VTABLE::MovementHandlerAgentAnimationDriven);
            checked.entry(".?AVMovementHandlerAgentDirectionPassThrough@@", RE::VTABLE::MovementHandlerAgentDirectionPassThrough);
            checked.entry(".?AVMovementHandlerAgentGraphDrivenAnimationDriven@@", RE::VTABLE::MovementHandlerAgentGraphDrivenAnimationDriven);
            checked.entry(".?AVMovementHandlerAgentPlayerControls@@", RE::VTABLE::MovementHandlerAgentPlayerControls);
            checked.entry(".?AVMovementHandlerAgentPlayerControlsActionTrigger@@", RE::VTABLE::MovementHandlerAgentPlayerControlsActionTrigger);
            checked.entry(".?AVMovementHandlerAgentSpeedPassThrough@@", RE::VTABLE::MovementHandlerAgentSpeedPassThrough);
            checked.entry(".?AVMovementHandlerAgentSprintActionTrigger@@", RE::VTABLE::MovementHandlerAgentSprintActionTrigger);
            checked.entry(".?AVMovementHandlerAgentStairsHelper@@", RE::VTABLE::MovementHandlerAgentStairsHelper);
            checked.entry(".?AVMovementHandlerAgentStandard@@", RE::VTABLE::MovementHandlerAgentStandard);
            checked.entry(".?AVMovementHandlerAgentStrafing@@", RE::VTABLE::MovementHandlerAgentStrafing);
            checked.entry(".?AVMovementPathManagerAgent@@", RE::VTABLE::MovementPathManagerAgent);
            checked.entry(".?AVMovementPathManagerAgentAvoidBox@@", RE::VTABLE::MovementPathManagerAgentAvoidBox);
            checked.entry(".?AVMovementPathManagerAgentLoadedAreaMonitor@@", RE::VTABLE::MovementPathManagerAgentLoadedAreaMonitor);
            checked.entry(".?AVMovementPathManagerAgentStaticAvoider@@", RE::VTABLE::MovementPathManagerAgentStaticAvoider);
            checked.entry(".?AVMovementPlannerAgent@@", RE::VTABLE::MovementPlannerAgent);
            checked.entry(".?AVMovementPlannerAgentDirectControl@@", RE::VTABLE::MovementPlannerAgentDirectControl);
            checked.entry(".?AVMovementPlannerAgentNavmeshBounds@@", RE::VTABLE::MovementPlannerAgentNavmeshBounds);
            checked.entry(".?AVMovementPlannerAgentWarp@@", RE::VTABLE::MovementPlannerAgentWarp);
            checked.entry(".?AVMovementStateFollowPath@@", RE::VTABLE::MovementStateFollowPath);
            checked.entry(".?AVMovementStateTweener@@", RE::VTABLE::MovementStateTweener);
            checked.entry(".?AVMovementTweenerAgent@@", RE::VTABLE::MovementTweenerAgent);
            checked.entry(".?AVMovementTweenerAgentFixedDelta@@", RE::VTABLE::MovementTweenerAgentFixedDelta);
            checked.entry(".?AVMovementTweenerAgentNodeFollower@@", RE::VTABLE::MovementTweenerAgentNodeFollower);
            checked.entry(".?AVMovementTweenerAgentTargetPosAndVel@@", RE::VTABLE::MovementTweenerAgentTargetPosAndVel);
            checked.entry(".?AVBSBloodSplatterShader@@", RE::VTABLE::BSBloodSplatterShader);
            checked.entry(".?AVBSDFCompositeShader@@", RE::VTABLE::BSDFCompositeShader);
            checked.entry(".?AVBSDFPrePassShader@@", RE::VTABLE::BSDFPrePassShader);
            checked.entry(".?AVBSDistantTreeShader@@", RE::VTABLE::BSDistantTreeShader);
            checked.entry(".?AVBSFaceCustomizationShader@@", RE::VTABLE::BSFaceCustomizationShader);
            checked.entry(".?AVBSParticleShader@@", RE::VTABLE::BSParticleShader);
            checked.entry(".?AVIStore@BSScript@@", RE::VTABLE::BSScript__IStore);
            checked.entry(".?AVImageSpaceEffectAmbientOcclusion@@", RE::VTABLE::ImageSpaceEffectAmbientOcclusion);
            checked.entry(".?AVImageSpaceEffectDepthOfFieldSplitScreen@@", RE::VTABLE::ImageSpaceEffectDepthOfFieldSplitScreen);
            checked.entry(".?AVImageSpaceEffectFullScreenColor@@", RE::VTABLE::ImageSpaceEffectFullScreenColor);
            checked.entry(".?AVImageSpaceEffectHDRCS@@", RE::VTABLE::ImageSpaceEffectHDRCS);
            checked.entry(".?AVImageSpaceEffectHUDGlass@@", RE::VTABLE::ImageSpaceEffectHUDGlass);
            checked.entry(".?AVImageSpaceEffectMap@@", RE::VTABLE::ImageSpaceEffectMap);
            checked.entry(".?AVImageSpaceEffectNoise@@", RE::VTABLE::ImageSpaceEffectNoise);
            checked.entry(".?AVImageSpaceEffectRefraction@@", RE::VTABLE::ImageSpaceEffectRefraction);
            checked.entry(".?AVImageSpaceEffectScalableAmbientObscurance@@", RE::VTABLE::ImageSpaceEffectScalableAmbientObscurance);
            checked.entry(".?AVImageSpaceEffectScalableAmbientObscuranceCS@@", RE::VTABLE::ImageSpaceEffectScalableAmbientObscuranceCS);
            checked.entry(".?AVImageSpaceEffectSunbeams@@", RE::VTABLE::ImageSpaceEffectSunbeams);
            checked.entry(".?AVImageSpaceEffectUpsampleDynamicResolution@@", RE::VTABLE::ImageSpaceEffectUpsampleDynamicResolution);
            checked.entry(".?AVImageSpaceEffectVLS@@", RE::VTABLE::ImageSpaceEffectVLS);
            checked.entry(".?AVImageSpaceEffectVLSLight@@", RE::VTABLE::ImageSpaceEffectVLSLight);
            checked.entry(".?AVImageSpaceEffectVatsTarget@@", RE::VTABLE::ImageSpaceEffectVatsTarget);
            checked.entry(".?AVImageSpaceEffectWaterDisplacement@@", RE::VTABLE::ImageSpaceEffectWaterDisplacement);
            checked.entry(".?AVPathingCell@@", RE::VTABLE::PathingCell);
            checked.entry(".?AVTESRegionDataLandscape@@", RE::VTABLE::TESRegionDataLandscape);
            checked.entry(".?AVTESRegionDataGrass@@", RE::VTABLE::TESRegionDataGrass);
            checked.entry(".?AVUseWeaponActorPackageData@@", RE::VTABLE::UseWeaponActorPackageData);
            checked.entry(".?AVCustomActorPackageData@@", RE::VTABLE::CustomActorPackageData);
            checked.entry(".?AVEscortActorPackageData@@", RE::VTABLE::EscortActorPackageData);
            checked.entry(".?AVFlashStealth@@", RE::VTABLE::FlashStealth);
            checked.entry(".?AVFlashVaultBoyCondition@@", RE::VTABLE::FlashVaultBoyCondition);
            checked.entry(".?AVGuardActorPackageData@@", RE::VTABLE::GuardActorPackageData);
            checked.entry(".?AVHUDActiveEffectsDisplay@@", RE::VTABLE::HUDActiveEffectsDisplay);
            checked.entry(".?AVHUDCompass@@", RE::VTABLE::HUDCompass);
            checked.entry(".?AVHUDCompassBase@@", RE::VTABLE::HUDCompassBase);
            checked.entry(".?AVHUDCrosshair@@", RE::VTABLE::HUDCrosshair);
            checked.entry(".?AVHUDExperienceMeter@@", RE::VTABLE::HUDExperienceMeter);
            checked.entry(".?AVHUDExplosiveAmmoCounter@@", RE::VTABLE::HUDExplosiveAmmoCounter);
            checked.entry(".?AVHUDFatigueWarning@@", RE::VTABLE::HUDFatigueWarning);
            checked.entry(".?AVHUDMessages@@", RE::VTABLE::HUDMessages);
            checked.entry(".?AVHUDObjectiveUpdates@@", RE::VTABLE::HUDObjectiveUpdates);
            checked.entry(".?AVHUDPowerArmorLowBatterWarningText@@", RE::VTABLE::HUDPowerArmorLowBatterWarningText);
            checked.entry(".?AVHUDQuestUpdates@@", RE::VTABLE::HUDQuestUpdates);
            checked.entry(".?AVHUDQuestVaultBoy@@", RE::VTABLE::HUDQuestVaultBoy);
            checked.entry(".?AVHUDRadiationMeter@@", RE::VTABLE::HUDRadiationMeter);
            checked.entry(".?AVHUDStealthMeter@@", RE::VTABLE::HUDStealthMeter);
            checked.entry(".?AVHUDSubtitleText@@", RE::VTABLE::HUDSubtitleText);
            checked.entry(".?AVHUDTutorialText@@", RE::VTABLE::HUDTutorialText);
            checked.entry(".?AVPatrolActorPackageData@@", RE::VTABLE::PatrolActorPackageData);
            checked.entry(".?AVPowerArmorHUDCompass@@", RE::VTABLE::PowerArmorHUDCompass);
            checked.entry(".?AVTESRegionDataSound@@", RE::VTABLE::TESRegionDataSound);
            checked.entry(".?AVTESRegionDataWeather@@", RE::VTABLE::TESRegionDataWeather);
            checked.entry(".?AVPathingLockData@@", RE::VTABLE::PathingLockData);
            checked.entry(".?AVPathingRequestClosestGoal@@", RE::VTABLE::PathingRequestClosestGoal);
            checked.entry(".?AVPathingRequestLOS@@", RE::VTABLE::PathingRequestLOS);
            checked.entry(".?AVQuestPathingRequest@@", RE::VTABLE::QuestPathingRequest);
            checked.entry(".?AVTESRegionDataMap@@", RE::VTABLE::TESRegionDataMap);
            checked.entry(".?AVBGSPrimitivePlane@@", RE::VTABLE::BGSPrimitivePlane);
            checked.entry(".?AVIMovementPlannerSetArbitration@@", RE::VTABLE::IMovementPlannerSetArbitration);
            checked.entry(".?AVIMovementQueryTweener@@", RE::VTABLE::IMovementQueryTweener);
            checked.entry(".?AVIMovementSetGoal@@", RE::VTABLE::IMovementSetGoal);
            checked.entry(".?AUIMovementSetWarp@@", RE::VTABLE::IMovementSetWarp);
            checked.entry(".?AVMovementMessageApproachingDoor@@", RE::VTABLE::MovementMessageApproachingDoor);
            checked.entry(".?AVMovementMessageBlocked@@", RE::VTABLE::MovementMessageBlocked);
            checked.entry(".?AVMovementMessageDoor@@", RE::VTABLE::MovementMessageDoor);
            checked.entry(".?AVMovementMessageFreezeDirection@@", RE::VTABLE::MovementMessageFreezeDirection);
            checked.entry(".?AVMovementMessagePathCleared@@", RE::VTABLE::MovementMessagePathCleared);
            checked.entry(".?AVMovementMessagePathComplete@@", RE::VTABLE::MovementMessagePathComplete);
            checked.entry(".?AVMovementMessagePathEvent@@", RE::VTABLE::MovementMessagePathEvent);
            checked.entry(".?AVMovementMessagePathFailed@@", RE::VTABLE::MovementMessagePathFailed);
            checked.entry(".?AVMovementMessagePlayIdle@@", RE::VTABLE::MovementMessagePlayIdle);
            checked.entry(".?AVMovementMessageSetStaticPath@@", RE::VTABLE::MovementMessageSetStaticPath);
            checked.entry(".?AVMovementMessageWarpToLocation@@", RE::VTABLE::MovementMessageWarpToLocation);
            checked.entry(".?AVMovementMessageWarpToMultiple@@", RE::VTABLE::MovementMessageWarpToMultiple);
            checked.entry(".?AVAnimationSpeedContour@@", RE::VTABLE::AnimationSpeedContour);
            checked.entry(".?AVBGSPrimitiveBox@@", RE::VTABLE::BGSPrimitiveBox);
            checked.entry(".?AVBGSPrimitiveLine@@", RE::VTABLE::BGSPrimitiveLine);
            checked.entry(".?AVCollectionAnimationSpeedContour@@", RE::VTABLE::CollectionAnimationSpeedContour);
            checked.entry(".?AVHUDCompassDirectionMarker@@", RE::VTABLE::HUDCompassDirectionMarker);
            checked.entry(".?AVHUDCompassMarker@@", RE::VTABLE::HUDCompassMarker);
            checked.entry(".?AVIndividualClipAnimationSpeedContour@@", RE::VTABLE::IndividualClipAnimationSpeedContour);
            checked.entry(".?AVSpeedSampledAnimationSpeedContour@@", RE::VTABLE::SpeedSampledAnimationSpeedContour);
            checked.entry(".?AVBGSPrimitiveEllipsoid@@", RE::VTABLE::BGSPrimitiveEllipsoid);
            checked.entry(".?AVBGSPrimitiveSphere@@", RE::VTABLE::BGSPrimitiveSphere);
            checked.entry(".?AVIMovementQueryDeltas@@", RE::VTABLE::IMovementQueryDeltas);
            checked.entry(".?AVIMovementSetSprinting@@", RE::VTABLE::IMovementSetSprinting);
            checked.entry(".?AVIMovementQueryDesiredDeltas@@", RE::VTABLE::IMovementQueryDesiredDeltas);
            checked.entry(".?AVIMovementQueryStaticAvoider@@", RE::VTABLE::IMovementQueryStaticAvoider);
            checked.entry(".?AVIMovementSetTweener@@", RE::VTABLE::IMovementSetTweener);
            checked.entry(".?AVIMultiActivateUser@@", RE::VTABLE::IMultiActivateUser);
            checked.entry(".?AVPathingSpace@@", RE::VTABLE::PathingSpace);
            checked.entry(".?AVBSComputeShader@@", RE::VTABLE::BSComputeShader);
            checked.entry(".?AVConsoleData@@", RE::VTABLE::ConsoleData);
            checked.entry(".?AVExtraAcousticParent@@", RE::VTABLE::ExtraAcousticParent);
            checked.entry(".?AVExtraActivateLoopSound@@", RE::VTABLE::ExtraActivateLoopSound);
            checked.entry(".?AVExtraActivateRef@@", RE::VTABLE::ExtraActivateRef);
            checked.entry(".?AVExtraActivateRefChildren@@", RE::VTABLE::ExtraActivateRefChildren);
            checked.entry(".?AVExtraActivateText@@", RE::VTABLE::ExtraActivateText);
            checked.entry(".?AVExtraActorCause@@", RE::VTABLE::ExtraActorCause);
            checked.entry(".?AVExtraActorValueStorage@@", RE::VTABLE::ExtraActorValueStorage);
            checked.entry(".?AVExtraAlphaCutoff@@", RE::VTABLE::ExtraAlphaCutoff);
            checked.entry(".?AVExtraAnimGraphManager@@", RE::VTABLE::ExtraAnimGraphManager);
            checked.entry(".?AVExtraAnimSounds@@", RE::VTABLE::ExtraAnimSounds);
            checked.entry(".?AVExtraAttachedArrows3D@@", RE::VTABLE::ExtraAttachedArrows3D);
            checked.entry(".?AVExtraBiped@@", RE::VTABLE::ExtraBiped);
            checked.entry(".?AVExtraBoneScaleMap@@", RE::VTABLE::ExtraBoneScaleMap);
            checked.entry(".?AVExtraCachedScale@@", RE::VTABLE::ExtraCachedScale);
            checked.entry(".?AVExtraCanTalkToPlayer@@", RE::VTABLE::ExtraCanTalkToPlayer);
            checked.entry(".?AVExtraCannotWear@@", RE::VTABLE::ExtraCannotWear);
            checked.entry(".?AVExtraCell3D@@", RE::VTABLE::ExtraCell3D);
            checked.entry(".?AVExtraCellAcousticSpace@@", RE::VTABLE::ExtraCellAcousticSpace);
            checked.entry(".?AVExtraCellGodRays@@", RE::VTABLE::ExtraCellGodRays);
            checked.entry(".?AVExtraCellGrassData@@", RE::VTABLE::ExtraCellGrassData);
            checked.entry(".?AVExtraCellImageSpace@@", RE::VTABLE::ExtraCellImageSpace);
            checked.entry(".?AVExtraCellMusicType@@", RE::VTABLE::ExtraCellMusicType);
            checked.entry(".?AVExtraCollisionData@@", RE::VTABLE::ExtraCollisionData);
            checked.entry(".?AVExtraCombatStyle@@", RE::VTABLE::ExtraCombatStyle);
            checked.entry(".?AVExtraCombinedRefs@@", RE::VTABLE::ExtraCombinedRefs);
            checked.entry(".?AVExtraCreatureMovementSound@@", RE::VTABLE::ExtraCreatureMovementSound);
            checked.entry(".?AVExtraCulledBone@@", RE::VTABLE::ExtraCulledBone);
            checked.entry(".?AVExtraDirectAtTarget@@", RE::VTABLE::ExtraDirectAtTarget);
            checked.entry(".?AVExtraDismemberedLimbs@@", RE::VTABLE::ExtraDismemberedLimbs);
            checked.entry(".?AVExtraDistantData@@", RE::VTABLE::ExtraDistantData);
            checked.entry(".?AVExtraEmittanceSource@@", RE::VTABLE::ExtraEmittanceSource);
            checked.entry(".?AVExtraEnableStateChildren@@", RE::VTABLE::ExtraEnableStateChildren);
            checked.entry(".?AVExtraEnableStateParent@@", RE::VTABLE::ExtraEnableStateParent);
            checked.entry(".?AVExtraEnchantment@@", RE::VTABLE::ExtraEnchantment);
            checked.entry(".?AVExtraEssentialProtected@@", RE::VTABLE::ExtraEssentialProtected);
            checked.entry(".?AVExtraFXPickNodes@@", RE::VTABLE::ExtraFXPickNodes);
            checked.entry(".?AVExtraFavorCost@@", RE::VTABLE::ExtraFavorCost);
            checked.entry(".?AVExtraFlags@@", RE::VTABLE::ExtraFlags);
            checked.entry(".?AVExtraFollowerSwimBreadcrumbs@@", RE::VTABLE::ExtraFollowerSwimBreadcrumbs);
            checked.entry(".?AVExtraForcedLandingMarker@@", RE::VTABLE::ExtraForcedLandingMarker);
            checked.entry(".?AVExtraForcedTarget@@", RE::VTABLE::ExtraForcedTarget);
            checked.entry(".?AVExtraFriendHits@@", RE::VTABLE::ExtraFriendHits);
            checked.entry(".?AVExtraFromAlias@@", RE::VTABLE::ExtraFromAlias);
            checked.entry(".?AVExtraGlobal@@", RE::VTABLE::ExtraGlobal);
            checked.entry(".?AVExtraGroupConstraint@@", RE::VTABLE::ExtraGroupConstraint);
            checked.entry(".?AVExtraGuardedRefData@@", RE::VTABLE::ExtraGuardedRefData);
            checked.entry(".?AVExtraHasNoRumors@@", RE::VTABLE::ExtraHasNoRumors);
            checked.entry(".?AVExtraHeadTrackingWeight@@", RE::VTABLE::ExtraHeadTrackingWeight);
            checked.entry(".?AVExtraHorse@@", RE::VTABLE::ExtraHorse);
            checked.entry(".?AVExtraIgnoredAttractKeywords@@", RE::VTABLE::ExtraIgnoredAttractKeywords);
            checked.entry(".?AVExtraIgnoredBySandbox@@", RE::VTABLE::ExtraIgnoredBySandbox);
            checked.entry(".?AVExtraInitActions@@", RE::VTABLE::ExtraInitActions);
            checked.entry(".?AVExtraInputEnableLayer@@", RE::VTABLE::ExtraInputEnableLayer);
            checked.entry(".?AVExtraInteraction@@", RE::VTABLE::ExtraInteraction);
            checked.entry(".?AVExtraInteriorLODWorldspace@@", RE::VTABLE::ExtraInteriorLODWorldspace);
            checked.entry(".?AVExtraInvestedGold@@", RE::VTABLE::ExtraInvestedGold);
            checked.entry(".?AVExtraLargeRefOwnerCells@@", RE::VTABLE::ExtraLargeRefOwnerCells);
            checked.entry(".?AVExtraLastFinishedSequence@@", RE::VTABLE::ExtraLastFinishedSequence);
            checked.entry(".?AVExtraLeveledItemBase@@", RE::VTABLE::ExtraLeveledItemBase);
            checked.entry(".?AVExtraLitWaterRefs@@", RE::VTABLE::ExtraLitWaterRefs);
            checked.entry(".?AVExtraLocationRefType@@", RE::VTABLE::ExtraLocationRefType);
            checked.entry(".?AVExtraLockList@@", RE::VTABLE::ExtraLockList);
            checked.entry(".?AVExtraMissingRefIDs@@", RE::VTABLE::ExtraMissingRefIDs);
            checked.entry(".?AVExtraModelSwap@@", RE::VTABLE::ExtraModelSwap);
            checked.entry(".?AVExtraMultiBound@@", RE::VTABLE::ExtraMultiBound);
            checked.entry(".?AVExtraMultiBoundData@@", RE::VTABLE::ExtraMultiBoundData);
            checked.entry(".?AVExtraNavMeshPortal@@", RE::VTABLE::ExtraNavMeshPortal);
            checked.entry(".?AVExtraNorthRotation@@", RE::VTABLE::ExtraNorthRotation);
            checked.entry(".?AVExtraObjectBreakable@@", RE::VTABLE::ExtraObjectBreakable);
            checked.entry(".?AVExtraObjectSavedDynamicIdles@@", RE::VTABLE::ExtraObjectSavedDynamicIdles);
            checked.entry(".?AVExtraObjectSavedUnrecoverableSubgraphs@@", RE::VTABLE::ExtraObjectSavedUnrecoverableSubgraphs);
            checked.entry(".?AVExtraOcclusionPlaneRefData@@", RE::VTABLE::ExtraOcclusionPlaneRefData);
            checked.entry(".?AVExtraOcclusionShape@@", RE::VTABLE::ExtraOcclusionShape);
            checked.entry(".?AVExtraOpenCloseActivateRef@@", RE::VTABLE::ExtraOpenCloseActivateRef);
            checked.entry(".?AVExtraOriginalReference@@", RE::VTABLE::ExtraOriginalReference);
            checked.entry(".?AVExtraPackageData@@", RE::VTABLE::ExtraPackageData);
            checked.entry(".?AVExtraPackageStartLocation@@", RE::VTABLE::ExtraPackageStartLocation);
            checked.entry(".?AVExtraPatrolRefData@@", RE::VTABLE::ExtraPatrolRefData);
            checked.entry(".?AVExtraPatrolRefInUseData@@", RE::VTABLE::ExtraPatrolRefInUseData);
            checked.entry(".?AVExtraPortal@@", RE::VTABLE::ExtraPortal);
            checked.entry(".?AVExtraPortalRefData@@", RE::VTABLE::ExtraPortalRefData);
            checked.entry(".?AVExtraPowerArmorPreload@@", RE::VTABLE::ExtraPowerArmorPreload);
            checked.entry(".?AVExtraPrimitive@@", RE::VTABLE::ExtraPrimitive);
            checked.entry(".?AVExtraProcessMiddleLow@@", RE::VTABLE::ExtraProcessMiddleLow);
            checked.entry(".?AVExtraProjectedDecalData@@", RE::VTABLE::ExtraProjectedDecalData);
            checked.entry(".?AVExtraPromotedRef@@", RE::VTABLE::ExtraPromotedRef);
            checked.entry(".?AVExtraRaceData@@", RE::VTABLE::ExtraRaceData);
            checked.entry(".?AVExtraRandomTeleportMarker@@", RE::VTABLE::ExtraRandomTeleportMarker);
            checked.entry(".?AVExtraRangedDistOverride@@", RE::VTABLE::ExtraRangedDistOverride);
            checked.entry(".?AVExtraRank@@", RE::VTABLE::ExtraRank);
            checked.entry(".?AVExtraReflectedRefs@@", RE::VTABLE::ExtraReflectedRefs);
            checked.entry(".?AVExtraReflectorRefs@@", RE::VTABLE::ExtraReflectorRefs);
            checked.entry(".?AVExtraRefrPath@@", RE::VTABLE::ExtraRefrPath);
            checked.entry(".?AVExtraRefractionProperty@@", RE::VTABLE::ExtraRefractionProperty);
            checked.entry(".?AVExtraRegionList@@", RE::VTABLE::ExtraRegionList);
            checked.entry(".?AVExtraReservedMarkers@@", RE::VTABLE::ExtraReservedMarkers);
            checked.entry(".?AVExtraRoom@@", RE::VTABLE::ExtraRoom);
            checked.entry(".?AVExtraRunOncePacks@@", RE::VTABLE::ExtraRunOncePacks);
            checked.entry(".?AVExtraSavedAnimation@@", RE::VTABLE::ExtraSavedAnimation);
            checked.entry(".?AVExtraSayToTopicInfo@@", RE::VTABLE::ExtraSayToTopicInfo);
            checked.entry(".?AVExtraSayTopicInfoOnceADay@@", RE::VTABLE::ExtraSayTopicInfoOnceADay);
            checked.entry(".?AVExtraScale@@", RE::VTABLE::ExtraScale);
            checked.entry(".?AVExtraSceneData@@", RE::VTABLE::ExtraSceneData);
            checked.entry(".?AVExtraScriptedAnimDependence@@", RE::VTABLE::ExtraScriptedAnimDependence);
            checked.entry(".?AVExtraSeed@@", RE::VTABLE::ExtraSeed);
            checked.entry(".?AVExtraSeenData@@", RE::VTABLE::ExtraSeenData);
            checked.entry(".?AVExtraShouldWear@@", RE::VTABLE::ExtraShouldWear);
            checked.entry(".?AVExtraSoul@@", RE::VTABLE::ExtraSoul);
            checked.entry(".?AVExtraSoundOutputOverride@@", RE::VTABLE::ExtraSoundOutputOverride);
            checked.entry(".?AVExtraSpawnContainer@@", RE::VTABLE::ExtraSpawnContainer);
            checked.entry(".?AVExtraTeleportName@@", RE::VTABLE::ExtraTeleportName);
            checked.entry(".?AVExtraTransitionCellCount@@", RE::VTABLE::ExtraTransitionCellCount);
            checked.entry(".?AVExtraUsedMarkers@@", RE::VTABLE::ExtraUsedMarkers);
            checked.entry(".?AVExtraVoiceType@@", RE::VTABLE::ExtraVoiceType);
            checked.entry(".?AVExtraWaterCurrentZoneData@@", RE::VTABLE::ExtraWaterCurrentZoneData);
            checked.entry(".?AVExtraWaterData@@", RE::VTABLE::ExtraWaterData);
            checked.entry(".?AVExtraWaterLightRefs@@", RE::VTABLE::ExtraWaterLightRefs);
            checked.entry(".?AUFaderData@@", RE::VTABLE::FaderData);
            checked.entry(".?AVHUDActionPointData@@", RE::VTABLE::HUDActionPointData);
            checked.entry(".?AVHUDData@@", RE::VTABLE::HUDData);
            checked.entry(".?AVHUDDataBase@@", RE::VTABLE::HUDDataBase);
            checked.entry(".?AVIMovementQueryActorAvoidance@@", RE::VTABLE::IMovementQueryActorAvoidance);
            checked.entry(".?AVIMovementQueryState@@", RE::VTABLE::IMovementQueryState);
            checked.entry(".?AUIMovementQueryTweenerState@@", RE::VTABLE::IMovementQueryTweenerState);
            checked.entry(".?AVIMovementSetState@@", RE::VTABLE::IMovementSetState);
            checked.entry(".?AVIMovementSetStaticAvoider@@", RE::VTABLE::IMovementSetStaticAvoider);
            checked.entry(".?AVIPromptMenuRequest@@", RE::VTABLE::IPromptMenuRequest);
            checked.entry(".?AVOpenBarterMenuMessage@@", RE::VTABLE::OpenBarterMenuMessage);
            checked.entry(".?AVOpenContainerMenuMessage@@", RE::VTABLE::OpenContainerMenuMessage);
            checked.entry(".?AVPromptMenuData@@", RE::VTABLE::PromptMenuData);
            checked.entry(".?AVRefHandleUIData@@", RE::VTABLE::RefHandleUIData);
            checked.entry(".?AVTESFormUIData@@", RE::VTABLE::TESFormUIData);
            checked.entry(".?AVAttackStateChangeHandler0@@", RE::VTABLE::AttackStateChangeHandler0);
            checked.entry(".?AVAttackStateChangeHandler1@@", RE::VTABLE::AttackStateChangeHandler1);
            checked.entry(".?AVAttackStateChangeHandler2@@", RE::VTABLE::AttackStateChangeHandler2);
            checked.entry(".?AVAttackStateChangeHandler3@@", RE::VTABLE::AttackStateChangeHandler3);
            checked.entry(".?AVAttackStateChangeHandler4@@", RE::VTABLE::AttackStateChangeHandler4);
            checked.entry(".?AVBSDirectoryMonitorThread@@", RE::VTABLE::BSDirectoryMonitorThread);
            checked.entry(".?AVFastTravelCommandResult@@", RE::VTABLE::FastTravelCommandResult);
            checked.entry(".?AVIMovementDeltaStore@@", RE::VTABLE::IMovementDeltaStore);
            checked.entry(".?AUIMovementSetCorrectionData@@", RE::VTABLE::IMovementSetCorrectionData);
            checked.entry(".?AVIMovementSetPathFollowing@@", RE::VTABLE::IMovementSetPathFollowing);
            checked.entry(".?AUIMovementSetPlayerControls@@", RE::VTABLE::IMovementSetPlayerControls);
            checked.entry(".?AVITweenerNodeFollowerSetup@@", RE::VTABLE::ITweenerNodeFollowerSetup);
            checked.entry(".?AVIFadeDoneCallback@@", RE::VTABLE::IFadeDoneCallback);
            checked.entry(".?AVRequestRepairCallback@Workshop@@", RE::VTABLE::Workshop__RequestRepairCallback);
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables are their class's, {} have no ID here", checked.vtables, checked.withoutId));
        }

        /**
         * An extra data class this round declares, with the type it says the engine gives it.
         */
        struct ExtraClass
        {
            std::string_view name;
            RE::EXTRA_DATA_TYPE type;
            const REL::RelocationID* vtable;
        };

        const std::vector<ExtraClass>& extraClasses()
        {
            static const std::vector<ExtraClass> classes{
                { "ExtraAcousticParent", RE::EXTRA_DATA_TYPE::kAcousticParent, RE::ExtraAcousticParent::VTABLE.data() },
                { "ExtraActivateLoopSound", RE::EXTRA_DATA_TYPE::kActivateLoopSound, RE::ExtraActivateLoopSound::VTABLE.data() },
                { "ExtraActivateRef", RE::EXTRA_DATA_TYPE::kActivateRef, RE::ExtraActivateRef::VTABLE.data() },
                { "ExtraActivateRefChildren", RE::EXTRA_DATA_TYPE::kActivateRefChildren, RE::ExtraActivateRefChildren::VTABLE.data() },
                { "ExtraActorValueStorage", RE::EXTRA_DATA_TYPE::kActorValueStorage, RE::ExtraActorValueStorage::VTABLE.data() },
                { "ExtraAlphaCutoff", RE::EXTRA_DATA_TYPE::kAlphaCutoff, RE::ExtraAlphaCutoff::VTABLE.data() },
                { "ExtraAnimGraphManager", RE::EXTRA_DATA_TYPE::kHavokAnim, RE::ExtraAnimGraphManager::VTABLE.data() },
                { "ExtraBiped", RE::EXTRA_DATA_TYPE::kBiped, RE::ExtraBiped::VTABLE.data() },
                { "ExtraBoneScaleMap", RE::EXTRA_DATA_TYPE::kActorBoneScaleMap, RE::ExtraBoneScaleMap::VTABLE.data() },
                { "ExtraCanTalkToPlayer", RE::EXTRA_DATA_TYPE::kTalkToPlayer, RE::ExtraCanTalkToPlayer::VTABLE.data() },
                { "ExtraCannotWear", RE::EXTRA_DATA_TYPE::kCannotWear, RE::ExtraCannotWear::VTABLE.data() },
                { "ExtraCell3D", RE::EXTRA_DATA_TYPE::kCell3D, RE::ExtraCell3D::VTABLE.data() },
                { "ExtraCellAcousticSpace", RE::EXTRA_DATA_TYPE::kCellAcousticSpace, RE::ExtraCellAcousticSpace::VTABLE.data() },
                { "ExtraCellGodRays", RE::EXTRA_DATA_TYPE::kGodRays, RE::ExtraCellGodRays::VTABLE.data() },
                { "ExtraCellGrassData", RE::EXTRA_DATA_TYPE::kCellGrassData, RE::ExtraCellGrassData::VTABLE.data() },
                { "ExtraCellImageSpace", RE::EXTRA_DATA_TYPE::kImageSpace, RE::ExtraCellImageSpace::VTABLE.data() },
                { "ExtraCellMusicType", RE::EXTRA_DATA_TYPE::kCellMusicType, RE::ExtraCellMusicType::VTABLE.data() },
                { "ExtraCollisionData", RE::EXTRA_DATA_TYPE::kCollisionData, RE::ExtraCollisionData::VTABLE.data() },
                { "ExtraCreatureMovementSound", RE::EXTRA_DATA_TYPE::kCreatureMovementSound, RE::ExtraCreatureMovementSound::VTABLE.data() },
                { "ExtraCulledBone", RE::EXTRA_DATA_TYPE::kCulledBone, RE::ExtraCulledBone::VTABLE.data() },
                { "ExtraDirectAtTarget", RE::EXTRA_DATA_TYPE::kDirectAtTarget, RE::ExtraDirectAtTarget::VTABLE.data() },
                { "ExtraDismemberedLimbs", RE::EXTRA_DATA_TYPE::kDismemberedLimbs, RE::ExtraDismemberedLimbs::VTABLE.data() },
                { "ExtraDistantData", RE::EXTRA_DATA_TYPE::kDistantData, RE::ExtraDistantData::VTABLE.data() },
                { "ExtraEmittanceSource", RE::EXTRA_DATA_TYPE::kEmittanceSource, RE::ExtraEmittanceSource::VTABLE.data() },
                { "ExtraEnableStateChildren", RE::EXTRA_DATA_TYPE::kEnableStateChildren, RE::ExtraEnableStateChildren::VTABLE.data() },
                { "ExtraEnableStateParent", RE::EXTRA_DATA_TYPE::kEnableStateParent, RE::ExtraEnableStateParent::VTABLE.data() },
                { "ExtraFXPickNodes", RE::EXTRA_DATA_TYPE::kActorFXPickNodes, RE::ExtraFXPickNodes::VTABLE.data() },
                { "ExtraFavorCost", RE::EXTRA_DATA_TYPE::kFavorCost, RE::ExtraFavorCost::VTABLE.data() },
                { "ExtraFollowerSwimBreadcrumbs", RE::EXTRA_DATA_TYPE::kFollowerSwimBreadcrumbs, RE::ExtraFollowerSwimBreadcrumbs::VTABLE.data() },
                { "ExtraFriendHits", RE::EXTRA_DATA_TYPE::kFriendHits, RE::ExtraFriendHits::VTABLE.data() },
                { "ExtraGroupConstraint", RE::EXTRA_DATA_TYPE::kGroupConstraint, RE::ExtraGroupConstraint::VTABLE.data() },
                { "ExtraGuardedRefData", RE::EXTRA_DATA_TYPE::kGuardedRefData, RE::ExtraGuardedRefData::VTABLE.data() },
                { "ExtraHeadTrackingWeight", RE::EXTRA_DATA_TYPE::kHeadTrackingWeight, RE::ExtraHeadTrackingWeight::VTABLE.data() },
                { "ExtraHorse", RE::EXTRA_DATA_TYPE::kHorse, RE::ExtraHorse::VTABLE.data() },
                { "ExtraIgnoredAttractKeywords", RE::EXTRA_DATA_TYPE::kIgnoredAttractKeywords, RE::ExtraIgnoredAttractKeywords::VTABLE.data() },
                { "ExtraIgnoredBySandbox", RE::EXTRA_DATA_TYPE::kIgnoredBySandbox, RE::ExtraIgnoredBySandbox::VTABLE.data() },
                { "ExtraInputEnableLayer", RE::EXTRA_DATA_TYPE::kInputEnableLayer, RE::ExtraInputEnableLayer::VTABLE.data() },
                { "ExtraInteraction", RE::EXTRA_DATA_TYPE::kActorInteraction, RE::ExtraInteraction::VTABLE.data() },
                { "ExtraLargeRefOwnerCells", RE::EXTRA_DATA_TYPE::kLargeRefOwnerCells, RE::ExtraLargeRefOwnerCells::VTABLE.data() },
                { "ExtraLastFinishedSequence", RE::EXTRA_DATA_TYPE::kLastFinishedSequence, RE::ExtraLastFinishedSequence::VTABLE.data() },
                { "ExtraLeveledItemBase", RE::EXTRA_DATA_TYPE::kLeveledItemBase, RE::ExtraLeveledItemBase::VTABLE.data() },
                { "ExtraLocationRefType", RE::EXTRA_DATA_TYPE::kLocationRefType, RE::ExtraLocationRefType::VTABLE.data() },
                { "ExtraLockList", RE::EXTRA_DATA_TYPE::kLockList, RE::ExtraLockList::VTABLE.data() },
                { "ExtraMissingRefIDs", RE::EXTRA_DATA_TYPE::kMissingRefIDs, RE::ExtraMissingRefIDs::VTABLE.data() },
                { "ExtraMultiBound", RE::EXTRA_DATA_TYPE::kMultibound, RE::ExtraMultiBound::VTABLE.data() },
                { "ExtraMultiBoundData", RE::EXTRA_DATA_TYPE::kMultiboundData, RE::ExtraMultiBoundData::VTABLE.data() },
                { "ExtraNorthRotation", RE::EXTRA_DATA_TYPE::kNorthRotation, RE::ExtraNorthRotation::VTABLE.data() },
                { "ExtraObjectSavedDynamicIdles", RE::EXTRA_DATA_TYPE::kSavedDynamicIdles, RE::ExtraObjectSavedDynamicIdles::VTABLE.data() },
                { "ExtraObjectSavedUnrecoverableSubgraphs", RE::EXTRA_DATA_TYPE::kSavedUnrecoverableSubgraphs, RE::ExtraObjectSavedUnrecoverableSubgraphs::VTABLE.data() },
                { "ExtraOcclusionPlaneRefData", RE::EXTRA_DATA_TYPE::kOcclusionPlaneRefData, RE::ExtraOcclusionPlaneRefData::VTABLE.data() },
                { "ExtraOcclusionShape", RE::EXTRA_DATA_TYPE::kOcclusionShape, RE::ExtraOcclusionShape::VTABLE.data() },
                { "ExtraPackageStartLocation", RE::EXTRA_DATA_TYPE::kPackagesStartLoc, RE::ExtraPackageStartLocation::VTABLE.data() },
                { "ExtraPatrolRefData", RE::EXTRA_DATA_TYPE::kPatrolRefData, RE::ExtraPatrolRefData::VTABLE.data() },
                { "ExtraPatrolRefInUseData", RE::EXTRA_DATA_TYPE::kPatrolRefInUseData, RE::ExtraPatrolRefInUseData::VTABLE.data() },
                { "ExtraPortal", RE::EXTRA_DATA_TYPE::kPortal, RE::ExtraPortal::VTABLE.data() },
                { "ExtraPowerArmorPreload", RE::EXTRA_DATA_TYPE::kPowerArmorPreload, RE::ExtraPowerArmorPreload::VTABLE.data() },
                { "ExtraProcessMiddleLow", RE::EXTRA_DATA_TYPE::kCellMidLowProcess, RE::ExtraProcessMiddleLow::VTABLE.data() },
                { "ExtraPromotedRef", RE::EXTRA_DATA_TYPE::kPromotedRef, RE::ExtraPromotedRef::VTABLE.data() },
                { "ExtraRaceData", RE::EXTRA_DATA_TYPE::kRaceData, RE::ExtraRaceData::VTABLE.data() },
                { "ExtraRandomTeleportMarker", RE::EXTRA_DATA_TYPE::kTeleportMarker, RE::ExtraRandomTeleportMarker::VTABLE.data() },
                { "ExtraReflectedRefs", RE::EXTRA_DATA_TYPE::kReflectedRefs, RE::ExtraReflectedRefs::VTABLE.data() },
                { "ExtraReflectorRefs", RE::EXTRA_DATA_TYPE::kReflectorRefs, RE::ExtraReflectorRefs::VTABLE.data() },
                { "ExtraRefrPath", RE::EXTRA_DATA_TYPE::kRefrPath, RE::ExtraRefrPath::VTABLE.data() },
                { "ExtraRefractionProperty", RE::EXTRA_DATA_TYPE::kRefractionProperty, RE::ExtraRefractionProperty::VTABLE.data() },
                { "ExtraRegionList", RE::EXTRA_DATA_TYPE::kRegionList, RE::ExtraRegionList::VTABLE.data() },
                { "ExtraReservedMarkers", RE::EXTRA_DATA_TYPE::kReservedMarkers, RE::ExtraReservedMarkers::VTABLE.data() },
                { "ExtraRoom", RE::EXTRA_DATA_TYPE::kRoom, RE::ExtraRoom::VTABLE.data() },
                { "ExtraRunOncePacks", RE::EXTRA_DATA_TYPE::kRunOncePackages, RE::ExtraRunOncePacks::VTABLE.data() },
                { "ExtraSavedAnimation", RE::EXTRA_DATA_TYPE::kSavedAnimation, RE::ExtraSavedAnimation::VTABLE.data() },
                { "ExtraSayToTopicInfo", RE::EXTRA_DATA_TYPE::kSayToTopicInfo, RE::ExtraSayToTopicInfo::VTABLE.data() },
                { "ExtraSayTopicInfoOnceADay", RE::EXTRA_DATA_TYPE::kSayOnceADayTopicInfo, RE::ExtraSayTopicInfoOnceADay::VTABLE.data() },
                { "ExtraScriptedAnimDependence", RE::EXTRA_DATA_TYPE::kScriptedAnimDependence, RE::ExtraScriptedAnimDependence::VTABLE.data() },
                { "ExtraSeed", RE::EXTRA_DATA_TYPE::kSeed, RE::ExtraSeed::VTABLE.data() },
                { "ExtraSeenData", RE::EXTRA_DATA_TYPE::kSeenData, RE::ExtraSeenData::VTABLE.data() },
                { "ExtraShouldWear", RE::EXTRA_DATA_TYPE::kShouldWear, RE::ExtraShouldWear::VTABLE.data() },
                { "ExtraSoul", RE::EXTRA_DATA_TYPE::kSoul, RE::ExtraSoul::VTABLE.data() },
                { "ExtraSoundOutputOverride", RE::EXTRA_DATA_TYPE::kSoundOutput, RE::ExtraSoundOutputOverride::VTABLE.data() },
                { "ExtraSpawnContainer", RE::EXTRA_DATA_TYPE::kSpawnCount, RE::ExtraSpawnContainer::VTABLE.data() },
                { "ExtraTeleportName", RE::EXTRA_DATA_TYPE::kTeleportName, RE::ExtraTeleportName::VTABLE.data() },
                { "ExtraTransitionCellCount", RE::EXTRA_DATA_TYPE::kCellTransCount, RE::ExtraTransitionCellCount::VTABLE.data() },
                { "ExtraUsedMarkers", RE::EXTRA_DATA_TYPE::kUsedMarkers, RE::ExtraUsedMarkers::VTABLE.data() },
                { "ExtraWaterCurrentZoneData", RE::EXTRA_DATA_TYPE::kWaterCurrentZoneData, RE::ExtraWaterCurrentZoneData::VTABLE.data() },
                { "ExtraWaterData", RE::EXTRA_DATA_TYPE::kWaterData, RE::ExtraWaterData::VTABLE.data() },
            };
            return classes;
        }

        /**
         * On the player and every reference of the player's cell: the extra of each declared TYPE, which the engine
         * finds by the type it stored, is of that class by RTTI and has the class's vtable.
         */
        Step checkExtraTypes(Context& ctx)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* cell = player.GetParentCell();
            if (!cell) {
                return Step::fail("the player has no cell");
            }
            std::vector<RE::TESObjectREFR*> references{ &player };
            for (const auto& reference : cell->references) {
                if (reference) {
                    references.push_back(reference.get());
                }
            }
            std::map<std::string_view, int> seen;
            for (auto* reference : references) {
                auto* list = reference->extraList.get();
                if (!list) {
                    continue;
                }
                for (const auto& entry : extraClasses()) {
                    const auto* extra = list->GetByType(entry.type);
                    if (!extra) {
                        continue;
                    }
                    const auto name = re::rttiName(extra);
                    if (!name || name->name != entry.name) {
                        return Step::fail(std::format("{:08X}: the extra of type {:#x} is a {}, not {}",
                            reference->GetFormID(),
                            std::to_underlying(entry.type),
                            name ? name->name : "no class",
                            entry.name));
                    }
                    const auto vtable = *reinterpret_cast<const std::uintptr_t*>(extra);
                    if (entry.vtable->id() != 0 && vtable != entry.vtable->address()) {
                        return Step::fail(
                            std::format("{:08X}: {}'s vtable is {:#x}, its VTABLE ID gives {:#x}", reference->GetFormID(), entry.name, vtable, entry.vtable->address()));
                    }
                    ++seen[entry.name];
                }
            }
            for (const auto& [name, count] : seen) {
                ctx.note(std::string(name), std::to_string(count));
            }
            ctx.note("references", std::to_string(references.size()));
            return Step::pass(std::format("{} of the {} declared extra classes seen on {} references, each of its type, class and vtable",
                seen.size(),
                extraClasses().size(),
                references.size()));
        }

        /**
         * A scene graph class this round declares: its vtable entry and, where it has one, its NiRTTI entry.
         */
        struct SceneClass
        {
            std::string_view name;
            const REL::RelocationID* vtable;
            const REL::RelocationID* niRtti;
        };

        const std::vector<SceneClass>& sceneClasses()
        {
            static const std::vector<SceneClass> classes{
                { "BSMultiStreamInstanceTriShape", RE::VTABLE::BSMultiStreamInstanceTriShape.data(), nullptr },
                { "BSCombinedTriShape", RE::VTABLE::BSCombinedTriShape.data(), nullptr },
                { "BSDynamicLines", RE::VTABLE::BSDynamicLines.data(), nullptr },
                { "BSLines", RE::VTABLE::BSLines.data(), nullptr },
                { "BSMergeInstancedTriShape", RE::VTABLE::BSMergeInstancedTriShape.data(), nullptr },
                { "BSMeshLODTriShape", RE::VTABLE::BSMeshLODTriShape.data(), &RE::BSMeshLODTriShape::Ni_RTTI },
                { "BSMultiIndexTriShape", RE::VTABLE::BSMultiIndexTriShape.data(), &RE::BSMultiIndexTriShape::Ni_RTTI },
                { "NiColorInterpolator", RE::VTABLE::NiColorInterpolator.data(), &RE::NiColorInterpolator::Ni_RTTI },
                { "BSSegmentedTriShape", RE::VTABLE::BSSegmentedTriShape.data(), nullptr },
                { "BSEffectShaderPropertyColorController", RE::VTABLE::BSEffectShaderPropertyColorController.data(), nullptr },
                { "BSEffectShaderPropertyFloatController", RE::VTABLE::BSEffectShaderPropertyFloatController.data(), nullptr },
                { "BSLightingShaderPropertyColorController", RE::VTABLE::BSLightingShaderPropertyColorController.data(), nullptr },
                { "BSLightingShaderPropertyFloatController", RE::VTABLE::BSLightingShaderPropertyFloatController.data(), nullptr },
                { "BSLightingShaderPropertyUShortController", RE::VTABLE::BSLightingShaderPropertyUShortController.data(), nullptr },
                { "NiDirectionalLight", RE::VTABLE::NiDirectionalLight.data(), &RE::NiDirectionalLight::Ni_RTTI },
                { "NiSpotLight", RE::VTABLE::NiSpotLight.data(), nullptr },
                { "BSClothExtraData", RE::VTABLE::BSClothExtraData.data(), nullptr },
                { "BSFaceGenAnimationData", RE::VTABLE::BSFaceGenAnimationData.data(), nullptr },
                { "NiTextKeyExtraData", RE::VTABLE::NiTextKeyExtraData.data(), &RE::NiTextKeyExtraData::Ni_RTTI },
                { "BSInstanceTriShape", RE::VTABLE::BSInstanceTriShape.data(), nullptr },
                { "NiFogProperty", RE::VTABLE::NiFogProperty.data(), nullptr },
                { "BSAnimNote", RE::VTABLE::BSAnimNote.data(), nullptr },
                { "BSLeafAnimNode", RE::VTABLE::BSLeafAnimNode.data(), &RE::BSLeafAnimNode::Ni_RTTI },
                { "BSTreeNode", RE::VTABLE::BSTreeNode.data(), &RE::BSTreeNode::Ni_RTTI },
                { "BSGeometrySegmentData", RE::VTABLE::BSGeometrySegmentData.data(), nullptr },
                { "NiStringPalette", RE::VTABLE::NiStringPalette.data(), nullptr },
                { "BSBlastNode", RE::VTABLE::BSBlastNode.data(), &RE::BSBlastNode::Ni_RTTI },
                { "BSDamageStage", RE::VTABLE::BSDamageStage.data(), &RE::BSDamageStage::Ni_RTTI },
                { "BSDebrisNode", RE::VTABLE::BSDebrisNode.data(), &RE::BSDebrisNode::Ni_RTTI },
                { "BSRangeNode", RE::VTABLE::BSRangeNode.data(), nullptr },
                { "NiBSplineColorInterpolator", RE::VTABLE::NiBSplineColorInterpolator.data(), nullptr },
                { "NiBSplineCompColorInterpolator", RE::VTABLE::NiBSplineCompColorInterpolator.data(), nullptr },
                { "NiBSplineCompFloatInterpolator", RE::VTABLE::NiBSplineCompFloatInterpolator.data(), nullptr },
                { "NiBSplineCompPoint3Interpolator", RE::VTABLE::NiBSplineCompPoint3Interpolator.data(), nullptr },
                { "NiBSplineCompTransformInterpolator", RE::VTABLE::NiBSplineCompTransformInterpolator.data(), nullptr },
                { "NiBSplineFloatInterpolator", RE::VTABLE::NiBSplineFloatInterpolator.data(), nullptr },
                { "NiBSplineInterpolator", RE::VTABLE::NiBSplineInterpolator.data(), nullptr },
                { "NiBSplinePoint3Interpolator", RE::VTABLE::NiBSplinePoint3Interpolator.data(), nullptr },
                { "NiBSplineTransformInterpolator", RE::VTABLE::NiBSplineTransformInterpolator.data(), nullptr },
                { "NiMeshParticleSystem", RE::VTABLE::NiMeshParticleSystem.data(), &RE::NiMeshParticleSystem::Ni_RTTI },
                { "BSClearZNode", RE::VTABLE::BSClearZNode.data(), nullptr },
                { "BSCombinedNode", RE::VTABLE::BSCombinedNode.data(), nullptr },
                { "BSParticleSystemManager", RE::VTABLE::BSParticleSystemManager.data(), nullptr },
                { "NiBSPNode", RE::VTABLE::NiBSPNode.data(), nullptr },
                { "BSInstanceGroup", RE::VTABLE::BSInstanceGroup.data(), nullptr },
                { "BSLODMultiIndexTriShape", RE::VTABLE::BSLODMultiIndexTriShape.data(), &RE::BSLODMultiIndexTriShape::Ni_RTTI },
                { "BSRotAccumTransfInterpolator", RE::VTABLE::BSRotAccumTransfInterpolator.data(), nullptr },
                { "BSTreadTransfInterpolator", RE::VTABLE::BSTreadTransfInterpolator.data(), nullptr },
                { "NiBoolInterpolator", RE::VTABLE::NiBoolInterpolator.data(), &RE::NiBoolInterpolator::Ni_RTTI },
                { "NiBoolTimelineInterpolator", RE::VTABLE::NiBoolTimelineInterpolator.data(), &RE::NiBoolTimelineInterpolator::Ni_RTTI },
                { "NiKeyBasedInterpolator", RE::VTABLE::NiKeyBasedInterpolator.data(), nullptr },
                { "NiPSysAirFieldAirFrictionCtlr", RE::VTABLE::NiPSysAirFieldAirFrictionCtlr.data(), nullptr },
                { "NiPSysAirFieldInheritVelocityCtlr", RE::VTABLE::NiPSysAirFieldInheritVelocityCtlr.data(), nullptr },
                { "NiPSysAirFieldSpreadCtlr", RE::VTABLE::NiPSysAirFieldSpreadCtlr.data(), nullptr },
                { "NiPSysEmitterDeclinationCtlr", RE::VTABLE::NiPSysEmitterDeclinationCtlr.data(), nullptr },
                { "NiPSysEmitterDeclinationVarCtlr", RE::VTABLE::NiPSysEmitterDeclinationVarCtlr.data(), nullptr },
                { "NiPSysEmitterInitialRadiusCtlr", RE::VTABLE::NiPSysEmitterInitialRadiusCtlr.data(), nullptr },
                { "NiPSysEmitterLifeSpanCtlr", RE::VTABLE::NiPSysEmitterLifeSpanCtlr.data(), nullptr },
                { "NiPSysEmitterPlanarAngleCtlr", RE::VTABLE::NiPSysEmitterPlanarAngleCtlr.data(), nullptr },
                { "NiPSysEmitterPlanarAngleVarCtlr", RE::VTABLE::NiPSysEmitterPlanarAngleVarCtlr.data(), nullptr },
                { "NiPSysEmitterSpeedCtlr", RE::VTABLE::NiPSysEmitterSpeedCtlr.data(), nullptr },
                { "NiPSysFieldAttenuationCtlr", RE::VTABLE::NiPSysFieldAttenuationCtlr.data(), nullptr },
                { "NiPSysFieldMagnitudeCtlr", RE::VTABLE::NiPSysFieldMagnitudeCtlr.data(), nullptr },
                { "NiPSysFieldMaxDistanceCtlr", RE::VTABLE::NiPSysFieldMaxDistanceCtlr.data(), nullptr },
                { "NiPSysGravityStrengthCtlr", RE::VTABLE::NiPSysGravityStrengthCtlr.data(), nullptr },
                { "NiPSysInitialRotAngleCtlr", RE::VTABLE::NiPSysInitialRotAngleCtlr.data(), nullptr },
                { "NiPSysInitialRotAngleVarCtlr", RE::VTABLE::NiPSysInitialRotAngleVarCtlr.data(), nullptr },
                { "NiPSysInitialRotSpeedCtlr", RE::VTABLE::NiPSysInitialRotSpeedCtlr.data(), nullptr },
                { "NiPSysInitialRotSpeedVarCtlr", RE::VTABLE::NiPSysInitialRotSpeedVarCtlr.data(), nullptr },
                { "NiPSysModifierActiveCtlr", RE::VTABLE::NiPSysModifierActiveCtlr.data(), nullptr },
                { "NiPSysModifierBoolCtlr", RE::VTABLE::NiPSysModifierBoolCtlr.data(), nullptr },
                { "NiPSysModifierFloatCtlr", RE::VTABLE::NiPSysModifierFloatCtlr.data(), nullptr },
                { "NiParticleMeshes", RE::VTABLE::NiParticleMeshes.data(), nullptr },
                { "NiPathInterpolator", RE::VTABLE::NiPathInterpolator.data(), &RE::NiPathInterpolator::Ni_RTTI },
                { "NiPoint3Interpolator", RE::VTABLE::NiPoint3Interpolator.data(), &RE::NiPoint3Interpolator::Ni_RTTI },
                { "NiQuaternionInterpolator", RE::VTABLE::NiQuaternionInterpolator.data(), nullptr },
                { "NiTransformInterpolator", RE::VTABLE::NiTransformInterpolator.data(), &RE::NiTransformInterpolator::Ni_RTTI },
                { "BSLODTriShape", RE::VTABLE::BSLODTriShape.data(), nullptr },
                { "BSPSysMultiTargetEmitterCtlr", RE::VTABLE::BSPSysMultiTargetEmitterCtlr.data(), &RE::BSPSysMultiTargetEmitterCtlr::Ni_RTTI },
                { "NiPSysEmitterCtlr", RE::VTABLE::NiPSysEmitterCtlr.data(), &RE::NiPSysEmitterCtlr::Ni_RTTI },
                { "BSFrustumFOVController", RE::VTABLE::BSFrustumFOVController.data(), nullptr },
                { "NiBlendAccumTransformInterpolator", RE::VTABLE::NiBlendAccumTransformInterpolator.data(), &RE::NiBlendAccumTransformInterpolator::Ni_RTTI },
                { "NiBoolInterpController", RE::VTABLE::NiBoolInterpController.data(), nullptr },
                { "NiFloatInterpController", RE::VTABLE::NiFloatInterpController.data(), nullptr },
                { "NiLightColorController", RE::VTABLE::NiLightColorController.data(), nullptr },
                { "NiLightDimmerController", RE::VTABLE::NiLightDimmerController.data(), nullptr },
                { "NiLightRadiusController", RE::VTABLE::NiLightRadiusController.data(), nullptr },
                { "NiPSysModifierCtlr", RE::VTABLE::NiPSysModifierCtlr.data(), &RE::NiPSysModifierCtlr::Ni_RTTI },
                { "NiPoint3InterpController", RE::VTABLE::NiPoint3InterpController.data(), nullptr },
                { "NiVisController", RE::VTABLE::NiVisController.data(), &RE::NiVisController::Ni_RTTI },
                { "BSBlendTreadTransfInterpolator", RE::VTABLE::BSBlendTreadTransfInterpolator.data(), nullptr },
                { "NiBlendBoolInterpolator", RE::VTABLE::NiBlendBoolInterpolator.data(), &RE::NiBlendBoolInterpolator::Ni_RTTI },
                { "NiBlendColorInterpolator", RE::VTABLE::NiBlendColorInterpolator.data(), nullptr },
                { "NiBlendFloatInterpolator", RE::VTABLE::NiBlendFloatInterpolator.data(), &RE::NiBlendFloatInterpolator::Ni_RTTI },
                { "NiBlendInterpolator", RE::VTABLE::NiBlendInterpolator.data(), &RE::NiBlendInterpolator::Ni_RTTI },
                { "NiBlendPoint3Interpolator", RE::VTABLE::NiBlendPoint3Interpolator.data(), nullptr },
                { "NiBlendQuaternionInterpolator", RE::VTABLE::NiBlendQuaternionInterpolator.data(), nullptr },
                { "NiBlendTransformInterpolator", RE::VTABLE::NiBlendTransformInterpolator.data(), nullptr },
                { "NiColorExtraDataController", RE::VTABLE::NiColorExtraDataController.data(), nullptr },
                { "NiExtraDataController", RE::VTABLE::NiExtraDataController.data(), nullptr },
                { "NiFloatExtraDataController", RE::VTABLE::NiFloatExtraDataController.data(), &RE::NiFloatExtraDataController::Ni_RTTI },
                { "NiFloatsExtraDataController", RE::VTABLE::NiFloatsExtraDataController.data(), nullptr },
                { "NiFloatsExtraDataPoint3Controller", RE::VTABLE::NiFloatsExtraDataPoint3Controller.data(), nullptr },
                { "NiSingleInterpController", RE::VTABLE::NiSingleInterpController.data(), &RE::NiSingleInterpController::Ni_RTTI },
                { "NiTransformController", RE::VTABLE::NiTransformController.data(), &RE::NiTransformController::Ni_RTTI },
                { "BSBloodSplatterShaderProperty", RE::VTABLE::BSBloodSplatterShaderProperty.data(), &RE::BSBloodSplatterShaderProperty::Ni_RTTI },
                { "BSDistantTreeShaderProperty", RE::VTABLE::BSDistantTreeShaderProperty.data(), nullptr },
                { "BSMultiTargetTreadTransfController", RE::VTABLE::BSMultiTargetTreadTransfController.data(), &RE::BSMultiTargetTreadTransfController::Ni_RTTI },
                { "NiInterpController", RE::VTABLE::NiInterpController.data(), &RE::NiInterpController::Ni_RTTI },
                { "NiMultiTargetTransformController", RE::VTABLE::NiMultiTargetTransformController.data(), &RE::NiMultiTargetTransformController::Ni_RTTI },
                { "NiInterpolator", RE::VTABLE::NiInterpolator.data(), nullptr },
                { "NiLookAtInterpolator", RE::VTABLE::NiLookAtInterpolator.data(), &RE::NiLookAtInterpolator::Ni_RTTI },
                { "NiAmbientLight", RE::VTABLE::NiAmbientLight.data(), &RE::NiAmbientLight::Ni_RTTI },
                { "BSLagBoneController", RE::VTABLE::BSLagBoneController.data(), nullptr },
                { "BSPlayerDistanceCheckController", RE::VTABLE::BSPlayerDistanceCheckController.data(), &RE::BSPlayerDistanceCheckController::Ni_RTTI },
                { "BSSimpleScaleController", RE::VTABLE::BSSimpleScaleController.data(), &RE::BSSimpleScaleController::Ni_RTTI },
                { "NiFloatController", RE::VTABLE::NiFloatController.data(), nullptr },
                { "NiKeyframeManager", RE::VTABLE::NiKeyframeManager.data(), nullptr },
                { "NiLookAtController", RE::VTABLE::NiLookAtController.data(), &RE::NiLookAtController::Ni_RTTI },
                { "NiPSysResetOnLoopCtlr", RE::VTABLE::NiPSysResetOnLoopCtlr.data(), nullptr },
                { "NiPSysUpdateCtlr", RE::VTABLE::NiPSysUpdateCtlr.data(), &RE::NiPSysUpdateCtlr::Ni_RTTI },
                { "NiPathController", RE::VTABLE::NiPathController.data(), &RE::NiPathController::Ni_RTTI },
                { "NiRollController", RE::VTABLE::NiRollController.data(), &RE::NiRollController::Ni_RTTI },
                { "NiPSysData", RE::VTABLE::NiPSysData.data(), nullptr },
                { "BSStripPSysData", RE::VTABLE::BSStripPSysData.data(), nullptr },
                { "NiMeshPSysData", RE::VTABLE::NiMeshPSysData.data(), &RE::NiMeshPSysData::Ni_RTTI },
                { "NiPSysSpawnModifier", RE::VTABLE::NiPSysSpawnModifier.data(), nullptr },
                { "BSPSysInheritVelocityModifier", RE::VTABLE::BSPSysInheritVelocityModifier.data(), &RE::BSPSysInheritVelocityModifier::Ni_RTTI },
                { "BSPSysLODModifier", RE::VTABLE::BSPSysLODModifier.data(), nullptr },
                { "BSPSysRecycleBoundModifier", RE::VTABLE::BSPSysRecycleBoundModifier.data(), nullptr },
                { "BSPSysScaleModifier", RE::VTABLE::BSPSysScaleModifier.data(), nullptr },
                { "BSPSysSimpleColorModifier", RE::VTABLE::BSPSysSimpleColorModifier.data(), nullptr },
                { "BSPSysStripUpdateModifier", RE::VTABLE::BSPSysStripUpdateModifier.data(), nullptr },
                { "BSPSysSubTexModifier", RE::VTABLE::BSPSysSubTexModifier.data(), nullptr },
                { "BSParentVelocityModifier", RE::VTABLE::BSParentVelocityModifier.data(), nullptr },
                { "BSWindModifier", RE::VTABLE::BSWindModifier.data(), nullptr },
                { "NiCollisionData", RE::VTABLE::NiCollisionData.data(), &RE::NiCollisionData::Ni_RTTI },
                { "NiPSysAgeDeathModifier", RE::VTABLE::NiPSysAgeDeathModifier.data(), nullptr },
                { "NiPSysAirFieldModifier", RE::VTABLE::NiPSysAirFieldModifier.data(), nullptr },
                { "NiPSysBombModifier", RE::VTABLE::NiPSysBombModifier.data(), nullptr },
                { "NiPSysBoundUpdateModifier", RE::VTABLE::NiPSysBoundUpdateModifier.data(), nullptr },
                { "NiPSysColliderManager", RE::VTABLE::NiPSysColliderManager.data(), nullptr },
                { "NiPSysColorModifier", RE::VTABLE::NiPSysColorModifier.data(), nullptr },
                { "NiPSysDragFieldModifier", RE::VTABLE::NiPSysDragFieldModifier.data(), nullptr },
                { "NiPSysDragModifier", RE::VTABLE::NiPSysDragModifier.data(), nullptr },
                { "NiPSysFieldModifier", RE::VTABLE::NiPSysFieldModifier.data(), nullptr },
                { "NiPSysGravityFieldModifier", RE::VTABLE::NiPSysGravityFieldModifier.data(), nullptr },
                { "NiPSysGravityModifier", RE::VTABLE::NiPSysGravityModifier.data(), &RE::NiPSysGravityModifier::Ni_RTTI },
                { "NiPSysGrowFadeModifier", RE::VTABLE::NiPSysGrowFadeModifier.data(), nullptr },
                { "NiPSysMeshUpdateModifier", RE::VTABLE::NiPSysMeshUpdateModifier.data(), &RE::NiPSysMeshUpdateModifier::Ni_RTTI },
                { "NiPSysModifier", RE::VTABLE::NiPSysModifier.data(), nullptr },
                { "NiPSysPositionModifier", RE::VTABLE::NiPSysPositionModifier.data(), nullptr },
                { "NiPSysRadialFieldModifier", RE::VTABLE::NiPSysRadialFieldModifier.data(), nullptr },
                { "NiPSysRotationModifier", RE::VTABLE::NiPSysRotationModifier.data(), nullptr },
                { "NiPSysTurbulenceFieldModifier", RE::VTABLE::NiPSysTurbulenceFieldModifier.data(), nullptr },
                { "NiPSysVortexFieldModifier", RE::VTABLE::NiPSysVortexFieldModifier.data(), nullptr },
                { "BSBoneLODExtraData", RE::VTABLE::BSBoneLODExtraData.data(), nullptr },
                { "BSBoneMap", RE::VTABLE::BSBoneMap.data(), nullptr },
                { "BSDismembermentExtraData", RE::VTABLE::BSDismembermentExtraData.data(), nullptr },
                { "BSDismembermentLimbExtraData", RE::VTABLE::BSDismembermentLimbExtraData.data(), nullptr },
                { "BSDynPosData", RE::VTABLE::BSDynPosData.data(), nullptr },
                { "BSEyeCenterExtraData", RE::VTABLE::BSEyeCenterExtraData.data(), nullptr },
                { "BSFaceGenBaseMorphExtraData", RE::VTABLE::BSFaceGenBaseMorphExtraData.data(), nullptr },
                { "BSFaceGenModelExtraData", RE::VTABLE::BSFaceGenModelExtraData.data(), nullptr },
                { "BSFurnitureMarkerNode", RE::VTABLE::BSFurnitureMarkerNode.data(), nullptr },
                { "BSInvMarker", RE::VTABLE::BSInvMarker.data(), nullptr },
                { "BSNonUniformScaleExtraData", RE::VTABLE::BSNonUniformScaleExtraData.data(), &RE::BSNonUniformScaleExtraData::Ni_RTTI },
                { "BSPackedCombinedGeomDataExtra", RE::VTABLE::BSPackedCombinedGeomDataExtra.data(), nullptr },
                { "BSPackedCombinedSharedGeomDataExtra", RE::VTABLE::BSPackedCombinedSharedGeomDataExtra.data(), nullptr },
                { "BSPistonController", RE::VTABLE::BSPistonController.data(), nullptr },
                { "BSPositionData", RE::VTABLE::BSPositionData.data(), nullptr },
                { "BSSegmentDataStorage", RE::VTABLE::BSSegmentDataStorage.data(), nullptr },
                { "BSShaderMaterialExtraData", RE::VTABLE::BSShaderMaterialExtraData.data(), nullptr },
                { "BSSplatterExtraData", RE::VTABLE::BSSplatterExtraData.data(), nullptr },
                { "BSTransformExtra", RE::VTABLE::BSTransformExtra.data(), nullptr },
                { "BSWArray", RE::VTABLE::BSWArray.data(), nullptr },
                { "NiFloatsExtraData", RE::VTABLE::NiFloatsExtraData.data(), nullptr },
                { "NiIntegersExtraData", RE::VTABLE::NiIntegersExtraData.data(), nullptr },
                { "NiParticleMeshesData", RE::VTABLE::NiParticleMeshesData.data(), nullptr },
                { "NiParticlesData", RE::VTABLE::NiParticlesData.data(), nullptr },
                { "NiStringsExtraData", RE::VTABLE::NiStringsExtraData.data(), nullptr },
                { "NiSwitchStringExtraData", RE::VTABLE::NiSwitchStringExtraData.data(), nullptr },
                { "NiVectorExtraData", RE::VTABLE::NiVectorExtraData.data(), nullptr },
                { "PArrayPoint", RE::VTABLE::PArrayPoint.data(), nullptr },
                { "NiPSysCollider", RE::VTABLE::NiPSysCollider.data(), nullptr },
                { "NiPSysPlanarCollider", RE::VTABLE::NiPSysPlanarCollider.data(), nullptr },
                { "NiPSysSphericalCollider", RE::VTABLE::NiPSysSphericalCollider.data(), nullptr },
                { "BSFogProperty", RE::VTABLE::BSFogProperty.data(), nullptr },
                { "BSGrabIKNote", RE::VTABLE::BSGrabIKNote.data(), nullptr },
                { "BSLookIKNote", RE::VTABLE::BSLookIKNote.data(), nullptr },
                { "BSAnimNotes", RE::VTABLE::BSAnimNotes.data(), nullptr },
                { "BSNodeReferences", RE::VTABLE::BSNodeReferences.data(), nullptr },
                { "BSReference", RE::VTABLE::BSReference.data(), nullptr },
                { "NiAdditionalGeometryData", RE::VTABLE::NiAdditionalGeometryData.data(), nullptr },
                { "NiBSplineBasisData", RE::VTABLE::NiBSplineBasisData.data(), nullptr },
                { "NiBSplineData", RE::VTABLE::NiBSplineData.data(), nullptr },
                { "NiBoolData", RE::VTABLE::NiBoolData.data(), nullptr },
                { "NiColorData", RE::VTABLE::NiColorData.data(), nullptr },
                { "NiFloatData", RE::VTABLE::NiFloatData.data(), nullptr },
                { "NiMorphData", RE::VTABLE::NiMorphData.data(), nullptr },
                { "NiPSysEmitterCtlrData", RE::VTABLE::NiPSysEmitterCtlrData.data(), nullptr },
                { "NiPosData", RE::VTABLE::NiPosData.data(), nullptr },
                { "NiRotData", RE::VTABLE::NiRotData.data(), nullptr },
                { "NiSequenceStreamHelper", RE::VTABLE::NiSequenceStreamHelper.data(), nullptr },
                { "NiSkinData", RE::VTABLE::NiSkinData.data(), nullptr },
                { "NiSkinPartition", RE::VTABLE::NiSkinPartition.data(), nullptr },
                { "NiTransformData", RE::VTABLE::NiTransformData.data(), nullptr },
                { "NiUVData", RE::VTABLE::NiUVData.data(), nullptr },
                { "BSParabolicCullingProcess", RE::VTABLE::BSParabolicCullingProcess.data(), nullptr },
                { "BSNavmeshObstacleData", RE::VTABLE::BSNavmeshObstacleData.data(), nullptr },
                { "BSScript::Internal::AutoPropGetFunction", RE::VTABLE::BSScript__Internal__AutoPropGetFunction.data(), nullptr },
                { "BSScript::Internal::AutoPropSetFunction", RE::VTABLE::BSScript__Internal__AutoPropSetFunction.data(), nullptr },
                { "BSScript::Internal::NativeFunctionStub", RE::VTABLE::BSScript__Internal__NativeFunctionStub.data(), nullptr },
                { "BSImagespaceComputeShader", RE::VTABLE::BSImagespaceComputeShader.data(), nullptr },
                { "BSImagespaceShader", RE::VTABLE::BSImagespaceShader.data(), nullptr },
                { "BSImagespaceShaderAlphaBlend", RE::VTABLE::BSImagespaceShaderAlphaBlend.data(), nullptr },
                { "BSImagespaceShaderAmbientOcclusion", RE::VTABLE::BSImagespaceShaderAmbientOcclusion.data(), nullptr },
                { "BSImagespaceShaderAmbientOcclusionBlur", RE::VTABLE::BSImagespaceShaderAmbientOcclusionBlur.data(), nullptr },
                { "BSImagespaceShaderBlur11", RE::VTABLE::BSImagespaceShaderBlur11.data(), nullptr },
                { "BSImagespaceShaderBlur13", RE::VTABLE::BSImagespaceShaderBlur13.data(), nullptr },
                { "BSImagespaceShaderBlur15", RE::VTABLE::BSImagespaceShaderBlur15.data(), nullptr },
                { "BSImagespaceShaderBlur3", RE::VTABLE::BSImagespaceShaderBlur3.data(), nullptr },
                { "BSImagespaceShaderBlur5", RE::VTABLE::BSImagespaceShaderBlur5.data(), nullptr },
                { "BSImagespaceShaderBlur7", RE::VTABLE::BSImagespaceShaderBlur7.data(), nullptr },
                { "BSImagespaceShaderBlur9", RE::VTABLE::BSImagespaceShaderBlur9.data(), nullptr },
                { "BSImagespaceShaderBlurX11_480CS", RE::VTABLE::BSImagespaceShaderBlurX11_480CS.data(), nullptr },
                { "BSImagespaceShaderBlurX13_480CS", RE::VTABLE::BSImagespaceShaderBlurX13_480CS.data(), nullptr },
                { "BSImagespaceShaderBlurX15_480CS", RE::VTABLE::BSImagespaceShaderBlurX15_480CS.data(), nullptr },
                { "BSImagespaceShaderBlurX3_480CS", RE::VTABLE::BSImagespaceShaderBlurX3_480CS.data(), nullptr },
                { "BSImagespaceShaderBlurX5_480CS", RE::VTABLE::BSImagespaceShaderBlurX5_480CS.data(), nullptr },
                { "BSImagespaceShaderBlurX7_480CS", RE::VTABLE::BSImagespaceShaderBlurX7_480CS.data(), nullptr },
                { "BSImagespaceShaderBlurX9_480CS", RE::VTABLE::BSImagespaceShaderBlurX9_480CS.data(), nullptr },
                { "BSImagespaceShaderBlurY11_270CS", RE::VTABLE::BSImagespaceShaderBlurY11_270CS.data(), nullptr },
                { "BSImagespaceShaderBlurY13_270CS", RE::VTABLE::BSImagespaceShaderBlurY13_270CS.data(), nullptr },
                { "BSImagespaceShaderBlurY15_270CS", RE::VTABLE::BSImagespaceShaderBlurY15_270CS.data(), nullptr },
                { "BSImagespaceShaderBlurY3_270CS", RE::VTABLE::BSImagespaceShaderBlurY3_270CS.data(), nullptr },
                { "BSImagespaceShaderBlurY5_270CS", RE::VTABLE::BSImagespaceShaderBlurY5_270CS.data(), nullptr },
                { "BSImagespaceShaderBlurY7_270CS", RE::VTABLE::BSImagespaceShaderBlurY7_270CS.data(), nullptr },
                { "BSImagespaceShaderBlurY9_270CS", RE::VTABLE::BSImagespaceShaderBlurY9_270CS.data(), nullptr },
                { "BSImagespaceShaderBokehDepthOfFieldPass1", RE::VTABLE::BSImagespaceShaderBokehDepthOfFieldPass1.data(), nullptr },
                { "BSImagespaceShaderBokehDepthOfFieldPass2", RE::VTABLE::BSImagespaceShaderBokehDepthOfFieldPass2.data(), nullptr },
                { "BSImagespaceShaderBokehDepthOfFieldPass3", RE::VTABLE::BSImagespaceShaderBokehDepthOfFieldPass3.data(), nullptr },
                { "BSImagespaceShaderBokehDepthOfFieldPass4", RE::VTABLE::BSImagespaceShaderBokehDepthOfFieldPass4.data(), nullptr },
                { "BSImagespaceShaderBokehDepthOfFieldPass4Fogged", RE::VTABLE::BSImagespaceShaderBokehDepthOfFieldPass4Fogged.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlur11", RE::VTABLE::BSImagespaceShaderBrightPassBlur11.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlur13", RE::VTABLE::BSImagespaceShaderBrightPassBlur13.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlur15", RE::VTABLE::BSImagespaceShaderBrightPassBlur15.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlur3", RE::VTABLE::BSImagespaceShaderBrightPassBlur3.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlur5", RE::VTABLE::BSImagespaceShaderBrightPassBlur5.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlur7", RE::VTABLE::BSImagespaceShaderBrightPassBlur7.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlur9", RE::VTABLE::BSImagespaceShaderBrightPassBlur9.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlurY11_270CS", RE::VTABLE::BSImagespaceShaderBrightPassBlurY11_270CS.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlurY13_270CS", RE::VTABLE::BSImagespaceShaderBrightPassBlurY13_270CS.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlurY15_270CS", RE::VTABLE::BSImagespaceShaderBrightPassBlurY15_270CS.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlurY3_270CS", RE::VTABLE::BSImagespaceShaderBrightPassBlurY3_270CS.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlurY5_270CS", RE::VTABLE::BSImagespaceShaderBrightPassBlurY5_270CS.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlurY7_270CS", RE::VTABLE::BSImagespaceShaderBrightPassBlurY7_270CS.data(), nullptr },
                { "BSImagespaceShaderBrightPassBlurY9_270CS", RE::VTABLE::BSImagespaceShaderBrightPassBlurY9_270CS.data(), nullptr },
                { "BSImagespaceShaderBrightPassHDRBlurY15_1024CS", RE::VTABLE::BSImagespaceShaderBrightPassHDRBlurY15_1024CS.data(), nullptr },
                { "BSImagespaceShaderBrightPassHDRBlurY15_180CS", RE::VTABLE::BSImagespaceShaderBrightPassHDRBlurY15_180CS.data(), nullptr },
                { "BSImagespaceShaderBrightPassHDRBlurY15_270CS", RE::VTABLE::BSImagespaceShaderBrightPassHDRBlurY15_270CS.data(), nullptr },
                { "BSImagespaceShaderCopy", RE::VTABLE::BSImagespaceShaderCopy.data(), nullptr },
                { "BSImagespaceShaderCopyScaleBias", RE::VTABLE::BSImagespaceShaderCopyScaleBias.data(), nullptr },
                { "BSImagespaceShaderCopyStencil", RE::VTABLE::BSImagespaceShaderCopyStencil.data(), nullptr },
                { "BSImagespaceShaderCopyVisAlpha", RE::VTABLE::BSImagespaceShaderCopyVisAlpha.data(), nullptr },
                { "BSImagespaceShaderCopyWaterMask", RE::VTABLE::BSImagespaceShaderCopyWaterMask.data(), nullptr },
                { "BSImagespaceShaderDepthOfField", RE::VTABLE::BSImagespaceShaderDepthOfField.data(), nullptr },
                { "BSImagespaceShaderDepthOfFieldFogged", RE::VTABLE::BSImagespaceShaderDepthOfFieldFogged.data(), nullptr },
                { "BSImagespaceShaderDepthOfFieldSplitScreen", RE::VTABLE::BSImagespaceShaderDepthOfFieldSplitScreen.data(), nullptr },
                { "BSImagespaceShaderDistantBlur", RE::VTABLE::BSImagespaceShaderDistantBlur.data(), nullptr },
                { "BSImagespaceShaderDistantBlurFogged", RE::VTABLE::BSImagespaceShaderDistantBlurFogged.data(), nullptr },
                { "BSImagespaceShaderDoubleVision", RE::VTABLE::BSImagespaceShaderDoubleVision.data(), nullptr },
                { "BSImagespaceShaderDownsampleDepth", RE::VTABLE::BSImagespaceShaderDownsampleDepth.data(), nullptr },
                { "BSImagespaceShaderFXAA", RE::VTABLE::BSImagespaceShaderFXAA.data(), nullptr },
                { "BSImagespaceShaderFullScreenColor", RE::VTABLE::BSImagespaceShaderFullScreenColor.data(), nullptr },
                { "BSImagespaceShaderGammaCorrect", RE::VTABLE::BSImagespaceShaderGammaCorrect.data(), nullptr },
                { "BSImagespaceShaderGammaCorrectLUT", RE::VTABLE::BSImagespaceShaderGammaCorrectLUT.data(), nullptr },
                { "BSImagespaceShaderGammaCorrectResize", RE::VTABLE::BSImagespaceShaderGammaCorrectResize.data(), nullptr },
                { "BSImagespaceShaderGammaLinearize", RE::VTABLE::BSImagespaceShaderGammaLinearize.data(), nullptr },
                { "BSImagespaceShaderGreyScale", RE::VTABLE::BSImagespaceShaderGreyScale.data(), nullptr },
                { "BSImagespaceShaderHDRBlurX15_1024CS", RE::VTABLE::BSImagespaceShaderHDRBlurX15_1024CS.data(), nullptr },
                { "BSImagespaceShaderHDRBlurX15_320CS", RE::VTABLE::BSImagespaceShaderHDRBlurX15_320CS.data(), nullptr },
                { "BSImagespaceShaderHDRBlurX15_480CS", RE::VTABLE::BSImagespaceShaderHDRBlurX15_480CS.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample16", RE::VTABLE::BSImagespaceShaderHDRDownSample16.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample16LightAdapt", RE::VTABLE::BSImagespaceShaderHDRDownSample16LightAdapt.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample16Lum", RE::VTABLE::BSImagespaceShaderHDRDownSample16Lum.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample16LumCS", RE::VTABLE::BSImagespaceShaderHDRDownSample16LumCS.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample16LumClamp", RE::VTABLE::BSImagespaceShaderHDRDownSample16LumClamp.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample2LightAdaptCS", RE::VTABLE::BSImagespaceShaderHDRDownSample2LightAdaptCS.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample4", RE::VTABLE::BSImagespaceShaderHDRDownSample4.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample4CS", RE::VTABLE::BSImagespaceShaderHDRDownSample4CS.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample4LightAdapt", RE::VTABLE::BSImagespaceShaderHDRDownSample4LightAdapt.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample4LumCS", RE::VTABLE::BSImagespaceShaderHDRDownSample4LumCS.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample4LumClamp", RE::VTABLE::BSImagespaceShaderHDRDownSample4LumClamp.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample4RGB2Lum", RE::VTABLE::BSImagespaceShaderHDRDownSample4RGB2Lum.data(), nullptr },
                { "BSImagespaceShaderHDRDownSample64RGB2LumCS", RE::VTABLE::BSImagespaceShaderHDRDownSample64RGB2LumCS.data(), nullptr },
                { "BSImagespaceShaderHDRTonemapBlendCinematic", RE::VTABLE::BSImagespaceShaderHDRTonemapBlendCinematic.data(), nullptr },
                { "BSImagespaceShaderHDRTonemapBlendCinematicFade", RE::VTABLE::BSImagespaceShaderHDRTonemapBlendCinematicFade.data(), nullptr },
                { "BSImagespaceShaderHUDGlass", RE::VTABLE::BSImagespaceShaderHUDGlass.data(), nullptr },
                { "BSImagespaceShaderHUDGlassBlurX", RE::VTABLE::BSImagespaceShaderHUDGlassBlurX.data(), nullptr },
                { "BSImagespaceShaderHUDGlassBlurY", RE::VTABLE::BSImagespaceShaderHUDGlassBlurY.data(), nullptr },
                { "BSImagespaceShaderHUDGlassClear", RE::VTABLE::BSImagespaceShaderHUDGlassClear.data(), nullptr },
                { "BSImagespaceShaderHUDGlassCopy", RE::VTABLE::BSImagespaceShaderHUDGlassCopy.data(), nullptr },
                { "BSImagespaceShaderHUDGlassDropShadow", RE::VTABLE::BSImagespaceShaderHUDGlassDropShadow.data(), nullptr },
                { "BSImagespaceShaderHUDGlassMarkers", RE::VTABLE::BSImagespaceShaderHUDGlassMarkers.data(), nullptr },
                { "BSImagespaceShaderLensFlare", RE::VTABLE::BSImagespaceShaderLensFlare.data(), nullptr },
                { "BSImagespaceShaderLensFlareVisibility", RE::VTABLE::BSImagespaceShaderLensFlareVisibility.data(), nullptr },
                { "BSImagespaceShaderLocalMap", RE::VTABLE::BSImagespaceShaderLocalMap.data(), nullptr },
                { "BSImagespaceShaderLocalMapCompanion", RE::VTABLE::BSImagespaceShaderLocalMapCompanion.data(), nullptr },
                { "BSImagespaceShaderMap", RE::VTABLE::BSImagespaceShaderMap.data(), nullptr },
                { "BSImagespaceShaderModMenuGlowComposite", RE::VTABLE::BSImagespaceShaderModMenuGlowComposite.data(), nullptr },
                { "BSImagespaceShaderMotionBlur", RE::VTABLE::BSImagespaceShaderMotionBlur.data(), nullptr },
                { "BSImagespaceShaderNoiseNormalmap", RE::VTABLE::BSImagespaceShaderNoiseNormalmap.data(), nullptr },
                { "BSImagespaceShaderNoiseScrollAndBlend", RE::VTABLE::BSImagespaceShaderNoiseScrollAndBlend.data(), nullptr },
                { "BSImagespaceShaderNonHDRBlur11", RE::VTABLE::BSImagespaceShaderNonHDRBlur11.data(), nullptr },
                { "BSImagespaceShaderNonHDRBlur13", RE::VTABLE::BSImagespaceShaderNonHDRBlur13.data(), nullptr },
                { "BSImagespaceShaderNonHDRBlur15", RE::VTABLE::BSImagespaceShaderNonHDRBlur15.data(), nullptr },
                { "BSImagespaceShaderNonHDRBlur3", RE::VTABLE::BSImagespaceShaderNonHDRBlur3.data(), nullptr },
                { "BSImagespaceShaderNonHDRBlur5", RE::VTABLE::BSImagespaceShaderNonHDRBlur5.data(), nullptr },
                { "BSImagespaceShaderNonHDRBlur7", RE::VTABLE::BSImagespaceShaderNonHDRBlur7.data(), nullptr },
                { "BSImagespaceShaderNonHDRBlur9", RE::VTABLE::BSImagespaceShaderNonHDRBlur9.data(), nullptr },
                { "BSImagespaceShaderPipboyScreen", RE::VTABLE::BSImagespaceShaderPipboyScreen.data(), nullptr },
                { "BSImagespaceShaderRadialBlur", RE::VTABLE::BSImagespaceShaderRadialBlur.data(), nullptr },
                { "BSImagespaceShaderRadialBlurHigh", RE::VTABLE::BSImagespaceShaderRadialBlurHigh.data(), nullptr },
                { "BSImagespaceShaderRadialBlurMedium", RE::VTABLE::BSImagespaceShaderRadialBlurMedium.data(), nullptr },
                { "BSImagespaceShaderRefraction", RE::VTABLE::BSImagespaceShaderRefraction.data(), nullptr },
                { "BSImagespaceShaderSAOBlurH", RE::VTABLE::BSImagespaceShaderSAOBlurH.data(), nullptr },
                { "BSImagespaceShaderSAOBlurHCS", RE::VTABLE::BSImagespaceShaderSAOBlurHCS.data(), nullptr },
                { "BSImagespaceShaderSAOBlurV", RE::VTABLE::BSImagespaceShaderSAOBlurV.data(), nullptr },
                { "BSImagespaceShaderSAOBlurVCS", RE::VTABLE::BSImagespaceShaderSAOBlurVCS.data(), nullptr },
                { "BSImagespaceShaderSAOCameraAndMipsZCS", RE::VTABLE::BSImagespaceShaderSAOCameraAndMipsZCS.data(), nullptr },
                { "BSImagespaceShaderSAOCameraZ", RE::VTABLE::BSImagespaceShaderSAOCameraZ.data(), nullptr },
                { "BSImagespaceShaderSAOCameraZCS", RE::VTABLE::BSImagespaceShaderSAOCameraZCS.data(), nullptr },
                { "BSImagespaceShaderSAOMinify", RE::VTABLE::BSImagespaceShaderSAOMinify.data(), nullptr },
                { "BSImagespaceShaderSAOMinifyCS", RE::VTABLE::BSImagespaceShaderSAOMinifyCS.data(), nullptr },
                { "BSImagespaceShaderSAOMipsZCS", RE::VTABLE::BSImagespaceShaderSAOMipsZCS.data(), nullptr },
                { "BSImagespaceShaderSAORawAO", RE::VTABLE::BSImagespaceShaderSAORawAO.data(), nullptr },
                { "BSImagespaceShaderSAORawAOCS", RE::VTABLE::BSImagespaceShaderSAORawAOCS.data(), nullptr },
                { "BSImagespaceShaderSAORawAOEditor", RE::VTABLE::BSImagespaceShaderSAORawAOEditor.data(), nullptr },
                { "BSImagespaceShaderSSLRBlurH", RE::VTABLE::BSImagespaceShaderSSLRBlurH.data(), nullptr },
                { "BSImagespaceShaderSSLRBlurV", RE::VTABLE::BSImagespaceShaderSSLRBlurV.data(), nullptr },
                { "BSImagespaceShaderSSLRPrepass", RE::VTABLE::BSImagespaceShaderSSLRPrepass.data(), nullptr },
                { "BSImagespaceShaderSSLRRaytracing", RE::VTABLE::BSImagespaceShaderSSLRRaytracing.data(), nullptr },
                { "BSImagespaceShaderTemporalAA", RE::VTABLE::BSImagespaceShaderTemporalAA.data(), nullptr },
                { "BSImagespaceShaderTemporalAAPipboy", RE::VTABLE::BSImagespaceShaderTemporalAAPipboy.data(), nullptr },
                { "BSImagespaceShaderTemporalAAPowerArmorPipboy", RE::VTABLE::BSImagespaceShaderTemporalAAPowerArmorPipboy.data(), nullptr },
                { "BSImagespaceShaderTextureMask", RE::VTABLE::BSImagespaceShaderTextureMask.data(), nullptr },
                { "BSImagespaceShaderUpsampleDynamicResolution", RE::VTABLE::BSImagespaceShaderUpsampleDynamicResolution.data(), nullptr },
                { "BSImagespaceShaderVLSApplication", RE::VTABLE::BSImagespaceShaderVLSApplication.data(), nullptr },
                { "BSImagespaceShaderVLSComposite", RE::VTABLE::BSImagespaceShaderVLSComposite.data(), nullptr },
                { "BSImagespaceShaderVLSScatterAccum", RE::VTABLE::BSImagespaceShaderVLSScatterAccum.data(), nullptr },
                { "BSImagespaceShaderVLSSliceCoord", RE::VTABLE::BSImagespaceShaderVLSSliceCoord.data(), nullptr },
                { "BSImagespaceShaderVLSSliceInterp", RE::VTABLE::BSImagespaceShaderVLSSliceInterp.data(), nullptr },
                { "BSImagespaceShaderVLSSliceScatterInterp", RE::VTABLE::BSImagespaceShaderVLSSliceScatterInterp.data(), nullptr },
                { "BSImagespaceShaderVLSSliceScatterRay", RE::VTABLE::BSImagespaceShaderVLSSliceScatterRay.data(), nullptr },
                { "BSImagespaceShaderVLSSliceStencil", RE::VTABLE::BSImagespaceShaderVLSSliceStencil.data(), nullptr },
                { "BSImagespaceShaderVLSSpotLight", RE::VTABLE::BSImagespaceShaderVLSSpotLight.data(), nullptr },
                { "BSImagespaceShaderVatsTarget", RE::VTABLE::BSImagespaceShaderVatsTarget.data(), nullptr },
                { "BSImagespaceShaderVatsTargetDebug", RE::VTABLE::BSImagespaceShaderVatsTargetDebug.data(), nullptr },
                { "BSImagespaceShaderWaterBlendHeightmaps", RE::VTABLE::BSImagespaceShaderWaterBlendHeightmaps.data(), nullptr },
                { "BSImagespaceShaderWaterDisplacementClearSimulation", RE::VTABLE::BSImagespaceShaderWaterDisplacementClearSimulation.data(), nullptr },
                { "BSImagespaceShaderWaterDisplacementNormals", RE::VTABLE::BSImagespaceShaderWaterDisplacementNormals.data(), nullptr },
                { "BSImagespaceShaderWaterDisplacementRainRipple", RE::VTABLE::BSImagespaceShaderWaterDisplacementRainRipple.data(), nullptr },
                { "BSImagespaceShaderWaterDisplacementTexOffset", RE::VTABLE::BSImagespaceShaderWaterDisplacementTexOffset.data(), nullptr },
                { "BSImagespaceShaderWaterDisplacementWadingRipple", RE::VTABLE::BSImagespaceShaderWaterDisplacementWadingRipple.data(), nullptr },
                { "BSImagespaceShaderWaterRainHeightmap", RE::VTABLE::BSImagespaceShaderWaterRainHeightmap.data(), nullptr },
                { "BSImagespaceShaderWaterSmoothHeightmap", RE::VTABLE::BSImagespaceShaderWaterSmoothHeightmap.data(), nullptr },
                { "BSImagespaceShaderWaterWadingHeightmap", RE::VTABLE::BSImagespaceShaderWaterWadingHeightmap.data(), nullptr },
                { "BSLightingShaderMaterialDismemberment", RE::VTABLE::BSLightingShaderMaterialDismemberment.data(), nullptr },
                { "BSLightingShaderMaterialEye", RE::VTABLE::BSLightingShaderMaterialEye.data(), nullptr },
                { "BSLightingShaderMaterialHairTint", RE::VTABLE::BSLightingShaderMaterialHairTint.data(), nullptr },
                { "BSLightingShaderMaterialLODLandscape", RE::VTABLE::BSLightingShaderMaterialLODLandscape.data(), nullptr },
                { "BSLightingShaderMaterialLandscape", RE::VTABLE::BSLightingShaderMaterialLandscape.data(), nullptr },
                { "BSLightingShaderMaterialMultiLayerParallax", RE::VTABLE::BSLightingShaderMaterialMultiLayerParallax.data(), nullptr },
                { "BSLightingShaderMaterialParallax", RE::VTABLE::BSLightingShaderMaterialParallax.data(), nullptr },
                { "BSLightingShaderMaterialParallaxOcc", RE::VTABLE::BSLightingShaderMaterialParallaxOcc.data(), nullptr },
                { "BSLightingShaderMaterialSnow", RE::VTABLE::BSLightingShaderMaterialSnow.data(), nullptr },
                { "BSGamepadDevice", RE::VTABLE::BSGamepadDevice.data(), nullptr },
                { "BSPCGamepadDevice", RE::VTABLE::BSPCGamepadDevice.data(), nullptr },
                { "BSPCGamepadDeviceDelegate", RE::VTABLE::BSPCGamepadDeviceDelegate.data(), nullptr },
                { "BSBloodSplatterShader", RE::VTABLE::BSBloodSplatterShader.data(), nullptr },
                { "BSDFCompositeShader", RE::VTABLE::BSDFCompositeShader.data(), nullptr },
                { "BSDFPrePassShader", RE::VTABLE::BSDFPrePassShader.data(), nullptr },
                { "BSDistantTreeShader", RE::VTABLE::BSDistantTreeShader.data(), nullptr },
                { "BSFaceCustomizationShader", RE::VTABLE::BSFaceCustomizationShader.data(), nullptr },
                { "BSParticleShader", RE::VTABLE::BSParticleShader.data(), nullptr },
                { "BSScript::IStore", RE::VTABLE::BSScript__IStore.data(), nullptr },
                { "BSComputeShader", RE::VTABLE::BSComputeShader.data(), nullptr },
                { "BSDirectoryMonitorThread", RE::VTABLE::BSDirectoryMonitorThread.data(), nullptr },
            };
            return classes;
        }

        /**
         * The world's scene and the player's 3D, breadth first, with each object's controllers and extra data: every
         * object whose vtable is a declared class's is that class by RTTI, and GetRTTI() (the engine's own virtual)
         * gives the class's Ni_RTTI entry.
         */
        Step checkSceneClasses(Context& ctx)
        {
            std::unordered_map<std::uintptr_t, const SceneClass*> byVtable;
            for (const auto& entry : sceneClasses()) {
                if (entry.vtable->id() != 0) {
                    byVtable.emplace(entry.vtable->address(), &entry);
                }
            }
            std::map<std::string_view, int> seen;
            std::string problem;
            const auto check = [&](const RE::NiObject* a_object) {
                if (!a_object || !problem.empty()) {
                    return;
                }
                const auto vtable = *reinterpret_cast<const std::uintptr_t*>(a_object);
                const auto found = byVtable.find(vtable);
                if (found == byVtable.end()) {
                    return;
                }
                const auto& entry = *found->second;
                const auto name = re::rttiName(a_object);
                if (!name || name->name != entry.name) {
                    problem = std::format("an object with {}'s vtable is a {}", entry.name, name ? name->name : "no class");
                    return;
                }
                if (entry.niRtti && entry.niRtti->id() != 0 && reinterpret_cast<std::uintptr_t>(a_object->GetRTTI()) != entry.niRtti->address()) {
                    problem = std::format("{}::GetRTTI() is {:#x}, its Ni_RTTI ID gives {:#x}",
                        entry.name,
                        reinterpret_cast<std::uintptr_t>(a_object->GetRTTI()),
                        entry.niRtti->address());
                    return;
                }
                ++seen[entry.name];
            };
            const auto visitNet = [&](RE::NiObjectNET& a_object) {
                check(&a_object);
                int controllers = 0;
                for (auto* controller = a_object.controllers.get(); controller && controllers < 64; controller = controller->next.get(), ++controllers) {
                    check(controller);
                }
                if (a_object.extra) {
                    for (auto* extra : *a_object.extra) {
                        check(extra);
                    }
                }
            };
            std::vector<RE::NiAVObject*> queue;
            auto* state = RE::BSShaderManager::State::GetSingleton();
            if (auto* scene = state ? state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld) : nullptr) {
                queue.push_back(scene);
            }
            queue.push_back(RE::PlayerCharacter::GetSingleton()->Get3D());
            std::size_t objects = 0;
            for (std::size_t i = 0; i < queue.size() && i < MAX_OBJECTS; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                ++objects;
                visitNet(*object);
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        if (child) {
                            queue.push_back(child.get());
                        }
                    }
                }
            }
            if (!problem.empty()) {
                return Step::fail(problem);
            }
            for (const auto& [name, count] : seen) {
                ctx.note(std::string(name), std::to_string(count));
            }
            ctx.note("objects", std::to_string(objects));
            return Step::pass(std::format("{} of the {} declared scene classes seen among {} objects, each of its class and NiRTTI", seen.size(), sceneClasses().size(), objects));
        }
    }

    // every vtable entry this round writes, through the running game's RTTI
    REBENCH_PROBE("R5", "vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::VTABLE entry of the classes r5 declares: each ID is its class's vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });

    // the extras the engine made, found by the type it stored
    REBENCH_PROBE("R5", "extra-types", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "On the player and the cell's references: each declared extra class's TYPE finds an extra of that class and vtable",
        },
        [](Context& ctx) -> Step {
            return checkExtraTypes(ctx);
        });

    // the scene graph's objects of the new classes
    REBENCH_PROBE("R5", "scene-classes", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "The world's scene and the player's 3D, with controllers and extra data: objects of the new classes by vtable, RTTI and GetRTTI()",
        },
        [](Context& ctx) -> Step {
            return checkSceneClasses(ctx);
        });
}

// ---- R5/ni-rtti
namespace re_bench::probe::r5
{
    namespace
    {
        /**
         * One Ni_RTTI entry and its class's vtable. runtimes: the bits (og 1, ng 2, ae 4, vr 8) where the entry has an address;
         * vtableRuntimes: where the class's vtable entry has one too.
         */
        struct NiRttiEntry
        {
            std::string_view name;
            unsigned runtimes;
            unsigned vtableRuntimes;
            std::uintptr_t (*vtable)();
            std::uintptr_t (*rtti)();
        };

        const std::vector<NiRttiEntry>& niRttiEntries()
        {
            static const std::vector<NiRttiEntry> entries{
                { "BGSAddonNodeSoundHandleExtra",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BGSAddonNodeSoundHandleExtra[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BGSAddonNodeSoundHandleExtra }.address();
                    } },
                { "BGSDecalNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BGSDecalNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BGSDecalNode }.address();
                    } },
                { "BGSStaticCollection__RootFacade",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BGSStaticCollection__RootFacade[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BGSStaticCollection__RootFacade }.address();
                    } },
                { "BSAnimNote",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSAnimNote[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSAnimNote }.address();
                    } },
                { "BSAnimNotes",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSAnimNotes[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSAnimNotes }.address();
                    } },
                { "BSAttachRefController",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSAttachRefController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSAttachRefController }.address();
                    } },
                { "BSAutoCloseController",
                    7,
                    0,
                    nullptr,
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSAutoCloseController }.address();
                    } },
                { "BSBehaviorGraphExtraData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSBehaviorGraphExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSBehaviorGraphExtraData }.address();
                    } },
                { "BSBlastNode",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSBlastNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSBlastNode }.address();
                    } },
                { "BSBlendTreadTransfInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSBlendTreadTransfInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSBlendTreadTransfInterpolator }.address();
                    } },
                { "BSBloodSplatterShaderProperty",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSBloodSplatterShaderProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSBloodSplatterShaderProperty }.address();
                    } },
                { "BSBoneLODExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSBoneLODExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSBoneLODExtraData }.address();
                    } },
                { "BSBoneMap",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSBoneMap[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSBoneMap }.address();
                    } },
                { "BSBound",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSBound[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSBound }.address();
                    } },
                { "BSClearZNode",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSClearZNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSClearZNode }.address();
                    } },
                { "BSClothExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSClothExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSClothExtraData }.address();
                    } },
                { "BSCombinedTriShape",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSCombinedTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSCombinedTriShape }.address();
                    } },
                { "BSConnectPoint__ChildOrigin",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSConnectPoint__ChildOrigin[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSConnectPoint__ChildOrigin }.address();
                    } },
                { "BSConnectPoint__Children",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSConnectPoint__Children[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSConnectPoint__Children }.address();
                    } },
                { "BSConnectPoint__Parents",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSConnectPoint__Parents[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSConnectPoint__Parents }.address();
                    } },
                { "BSCubeMapCamera",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSCubeMapCamera[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSCubeMapCamera }.address();
                    } },
                { "BSCullingProcess",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSCullingProcess[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSCullingProcess }.address();
                    } },
                { "BSDamageStage",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDamageStage[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSDamageStage }.address();
                    } },
                { "BSDebrisNode",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDebrisNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSDebrisNode }.address();
                    } },
                { "BSDismembermentExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDismembermentExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSDismembermentExtraData }.address();
                    } },
                { "BSDismembermentLimbExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDismembermentLimbExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSDismembermentLimbExtraData }.address();
                    } },
                { "BSDistantObjectInstanceDataBlock",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDistantObjectInstanceDataBlock[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSDistantObjectInstanceDataBlock }.address();
                    } },
                { "BSDistantTreeShaderProperty",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDistantTreeShaderProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSDistantTreeShaderProperty }.address();
                    } },
                { "BSDoorHavokController",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDoorHavokController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSDoorHavokController }.address();
                    } },
                { "BSDynPosData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDynPosData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSDynPosData }.address();
                    } },
                { "BSDynamicLines",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDynamicLines[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSDynamicLines }.address();
                    } },
                { "BSDynamicTriShape",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSDynamicTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSDynamicTriShape }.address();
                    } },
                { "BSEffectShaderProperty",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSEffectShaderProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSEffectShaderProperty }.address();
                    } },
                { "BSEffectShaderPropertyColorController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSEffectShaderPropertyColorController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSEffectShaderPropertyColorController }.address();
                    } },
                { "BSEffectShaderPropertyFloatController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSEffectShaderPropertyFloatController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSEffectShaderPropertyFloatController }.address();
                    } },
                { "BSEyeCenterExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSEyeCenterExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSEyeCenterExtraData }.address();
                    } },
                { "BSFaceGenAnimationData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFaceGenAnimationData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFaceGenAnimationData }.address();
                    } },
                { "BSFaceGenBaseMorphExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFaceGenBaseMorphExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFaceGenBaseMorphExtraData }.address();
                    } },
                { "BSFaceGenModelExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFaceGenModelExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFaceGenModelExtraData }.address();
                    } },
                { "BSFaceGenMorphData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFaceGenMorphData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFaceGenMorphData }.address();
                    } },
                { "BSFaceGenMorphDataHair",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFaceGenMorphDataHair[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFaceGenMorphDataHair }.address();
                    } },
                { "BSFaceGenMorphDataHead",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFaceGenMorphDataHead[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFaceGenMorphDataHead }.address();
                    } },
                { "BSFaceGenNiNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFaceGenNiNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFaceGenNiNode }.address();
                    } },
                { "BSFadeNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFadeNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFadeNode }.address();
                    } },
                { "BSFadeNodeCuller",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFadeNodeCuller[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFadeNodeCuller }.address();
                    } },
                { "BSFlattenedBoneTree",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFlattenedBoneTree[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFlattenedBoneTree }.address();
                    } },
                { "BSFogProperty",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFogProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFogProperty }.address();
                    } },
                { "BSFrustumFOVController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFrustumFOVController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFrustumFOVController }.address();
                    } },
                { "BSFurnitureMarkerNode",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSFurnitureMarkerNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSFurnitureMarkerNode }.address();
                    } },
                { "BSGeometry",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSGeometry[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSGeometry }.address();
                    } },
                { "BSGeometryListCullingProcess",
                    7,
                    1,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSGeometryListCullingProcess[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSGeometryListCullingProcess }.address();
                    } },
                { "BSGeometrySegmentData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSGeometrySegmentData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSGeometrySegmentData }.address();
                    } },
                { "BSGrabIKNote",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSGrabIKNote[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSGrabIKNote }.address();
                    } },
                { "BSGrassShaderProperty",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSGrassShaderProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSGrassShaderProperty }.address();
                    } },
                { "BSInstanceGroup",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSInstanceGroup[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSInstanceGroup }.address();
                    } },
                { "BSInstanceTriShape",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSInstanceTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSInstanceTriShape }.address();
                    } },
                { "BSInvMarker",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSInvMarker[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSInvMarker }.address();
                    } },
                { "BSLODMultiIndexTriShape",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSLODMultiIndexTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSLODMultiIndexTriShape }.address();
                    } },
                { "BSLODTriShape",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSLODTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSLODTriShape }.address();
                    } },
                { "BSLagBoneController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSLagBoneController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSLagBoneController }.address();
                    } },
                { "BSLeafAnimNode",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSLeafAnimNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSLeafAnimNode }.address();
                    } },
                { "BSLightingShaderProperty",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSLightingShaderProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSLightingShaderProperty }.address();
                    } },
                { "BSLightingShaderPropertyColorController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSLightingShaderPropertyColorController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSLightingShaderPropertyColorController }.address();
                    } },
                { "BSLightingShaderPropertyFloatController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSLightingShaderPropertyFloatController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSLightingShaderPropertyFloatController }.address();
                    } },
                { "BSLightingShaderPropertyUShortController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSLightingShaderPropertyUShortController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSLightingShaderPropertyUShortController }.address();
                    } },
                { "BSLines",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSLines[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSLines }.address();
                    } },
                { "BSLookIKNote",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSLookIKNote[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSLookIKNote }.address();
                    } },
                { "BSMasterParticleSystem",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMasterParticleSystem[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMasterParticleSystem }.address();
                    } },
                { "BSMergeInstancedTriShape",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMergeInstancedTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMergeInstancedTriShape }.address();
                    } },
                { "BSMeshLODTriShape",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMeshLODTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMeshLODTriShape }.address();
                    } },
                { "BSMultiBound",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiBound[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiBound }.address();
                    } },
                { "BSMultiBoundAABB",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiBoundAABB[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiBoundAABB }.address();
                    } },
                { "BSMultiBoundCapsule",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiBoundCapsule[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiBoundCapsule }.address();
                    } },
                { "BSMultiBoundNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiBoundNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiBoundNode }.address();
                    } },
                { "BSMultiBoundOBB",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiBoundOBB[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiBoundOBB }.address();
                    } },
                { "BSMultiBoundRoom",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiBoundRoom[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiBoundRoom }.address();
                    } },
                { "BSMultiBoundShape",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiBoundShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiBoundShape }.address();
                    } },
                { "BSMultiBoundSphere",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiBoundSphere[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiBoundSphere }.address();
                    } },
                { "BSMultiIndexTriShape",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiIndexTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiIndexTriShape }.address();
                    } },
                { "BSMultiStreamInstanceTriShape",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiStreamInstanceTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiStreamInstanceTriShape }.address();
                    } },
                { "BSMultiTargetTreadTransfController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSMultiTargetTreadTransfController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSMultiTargetTreadTransfController }.address();
                    } },
                { "BSNiAlphaPropertyTestRefController",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSNiAlphaPropertyTestRefController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSNiAlphaPropertyTestRefController }.address();
                    } },
                { "BSNiNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSNiNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSNiNode }.address();
                    } },
                { "BSNodeReferences",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSNodeReferences[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSNodeReferences }.address();
                    } },
                { "BSNonUniformScaleExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSNonUniformScaleExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSNonUniformScaleExtraData }.address();
                    } },
                { "BSOcclusionBox",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSOcclusionBox[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSOcclusionBox }.address();
                    } },
                { "BSOcclusionPlane",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSOcclusionPlane[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSOcclusionPlane }.address();
                    } },
                { "BSOcclusionShape",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSOcclusionShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSOcclusionShape }.address();
                    } },
                { "BSOrderedNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSOrderedNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSOrderedNode }.address();
                    } },
                { "BSPSysArrayEmitter",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPSysArrayEmitter[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPSysArrayEmitter }.address();
                    } },
                { "BSPSysHavokUpdateModifier",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPSysHavokUpdateModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPSysHavokUpdateModifier }.address();
                    } },
                { "BSPSysInheritVelocityModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPSysInheritVelocityModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPSysInheritVelocityModifier }.address();
                    } },
                { "BSPSysLODModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPSysLODModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPSysLODModifier }.address();
                    } },
                { "BSPSysMultiTargetEmitterCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPSysMultiTargetEmitterCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPSysMultiTargetEmitterCtlr }.address();
                    } },
                { "BSPSysRecycleBoundModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPSysRecycleBoundModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPSysRecycleBoundModifier }.address();
                    } },
                { "BSPSysScaleModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPSysScaleModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPSysScaleModifier }.address();
                    } },
                { "BSPSysSimpleColorModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPSysSimpleColorModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPSysSimpleColorModifier }.address();
                    } },
                { "BSPSysStripUpdateModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPSysStripUpdateModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPSysStripUpdateModifier }.address();
                    } },
                { "BSPSysSubTexModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPSysSubTexModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPSysSubTexModifier }.address();
                    } },
                { "BSPackedCombinedGeomDataExtra",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPackedCombinedGeomDataExtra[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPackedCombinedGeomDataExtra }.address();
                    } },
                { "BSPackedCombinedSharedGeomDataExtra",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPackedCombinedSharedGeomDataExtra[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPackedCombinedSharedGeomDataExtra }.address();
                    } },
                { "BSParabolicCullingProcess",
                    7,
                    7,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSParabolicCullingProcess[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSParabolicCullingProcess }.address();
                    } },
                { "BSParentVelocityModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSParentVelocityModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSParentVelocityModifier }.address();
                    } },
                { "BSParticleSystemManager",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSParticleSystemManager[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSParticleSystemManager }.address();
                    } },
                { "BSPistonController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPistonController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPistonController }.address();
                    } },
                { "BSPlayerDistanceCheckController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPlayerDistanceCheckController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPlayerDistanceCheckController }.address();
                    } },
                { "BSPortal",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPortal[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPortal }.address();
                    } },
                { "BSPortalSharedNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPortalSharedNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPortalSharedNode }.address();
                    } },
                { "BSPositionData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSPositionData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSPositionData }.address();
                    } },
                { "BSProceduralLightningController",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSProceduralLightningController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSProceduralLightningController }.address();
                    } },
                { "BSRangeNode",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSRangeNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSRangeNode }.address();
                    } },
                { "BSReference",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSReference[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSReference }.address();
                    } },
                { "BSRotAccumTransfInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSRotAccumTransfInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSRotAccumTransfInterpolator }.address();
                    } },
                { "BSSceneGraph",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSSceneGraph[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSSceneGraph }.address();
                    } },
                { "BSSegmentDataStorage",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSSegmentDataStorage[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSSegmentDataStorage }.address();
                    } },
                { "BSSegmentedTriShape",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSSegmentedTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSSegmentedTriShape }.address();
                    } },
                { "BSShaderAccumulator",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSShaderAccumulator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSShaderAccumulator }.address();
                    } },
                { "BSShaderDismembermentExtraData",
                    7,
                    0,
                    nullptr,
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSShaderDismembermentExtraData }.address();
                    } },
                { "BSShaderMaterialExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSShaderMaterialExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSShaderMaterialExtraData }.address();
                    } },
                { "BSShaderProperty",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSShaderProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSShaderProperty }.address();
                    } },
                { "BSShaderTextureSet",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSShaderTextureSet[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSShaderTextureSet }.address();
                    } },
                { "BSSimpleScaleController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSSimpleScaleController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSSimpleScaleController }.address();
                    } },
                { "BSSkin__BoneData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSSkin__BoneData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSSkin__BoneData }.address();
                    } },
                { "BSSkin__Instance",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSSkin__Instance[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSSkin__Instance }.address();
                    } },
                { "BSSkyShaderProperty",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSSkyShaderProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSSkyShaderProperty }.address();
                    } },
                { "BSSplatterExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSSplatterExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSSplatterExtraData }.address();
                    } },
                { "BSStripPSysData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSStripPSysData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSStripPSysData }.address();
                    } },
                { "BSStripParticleSystem",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSStripParticleSystem[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSStripParticleSystem }.address();
                    } },
                { "BSSubIndexTriShape",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSSubIndexTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSSubIndexTriShape }.address();
                    } },
                { "BSTempEffect",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTempEffect[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTempEffect }.address();
                    } },
                { "BSTempEffectDebris",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTempEffectDebris[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTempEffectDebris }.address();
                    } },
                { "BSTempEffectGeometryDecal",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTempEffectGeometryDecal[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTempEffectGeometryDecal }.address();
                    } },
                { "BSTempEffectParticle",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTempEffectParticle[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTempEffectParticle }.address();
                    } },
                { "BSTempEffectSPG",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTempEffectSPG[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTempEffectSPG }.address();
                    } },
                { "BSTempEffectScreenSpaceDecal",
                    15,
                    0,
                    nullptr,
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTempEffectScreenSpaceDecal }.address();
                    } },
                { "BSTextureSet",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTextureSet[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTextureSet }.address();
                    } },
                { "BSTransformExtra",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTransformExtra[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTransformExtra }.address();
                    } },
                { "BSTreadTransfInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTreadTransfInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTreadTransfInterpolator }.address();
                    } },
                { "BSTreeNode",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTreeNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTreeNode }.address();
                    } },
                { "BSTriShape",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSTriShape }.address();
                    } },
                { "BSValueNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSValueNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSValueNode }.address();
                    } },
                { "BSWArray",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSWArray[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSWArray }.address();
                    } },
                { "BSWaterShaderProperty",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSWaterShaderProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSWaterShaderProperty }.address();
                    } },
                { "BSWindModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSWindModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSWindModifier }.address();
                    } },
                { "BSXFlags",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSXFlags[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::BSXFlags }.address();
                    } },
                { "DebrisInstanceDataOwner",
                    7,
                    0,
                    nullptr,
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::DebrisInstanceDataOwner }.address();
                    } },
                { "DebrisInstanceGroup",
                    7,
                    0,
                    nullptr,
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::DebrisInstanceGroup }.address();
                    } },
                { "DebrisInstanceNode",
                    7,
                    0,
                    nullptr,
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::DebrisInstanceNode }.address();
                    } },
                { "DebrisNode",
                    7,
                    0,
                    nullptr,
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::DebrisNode }.address();
                    } },
                { "DebugTextExtraData",
                    7,
                    0,
                    nullptr,
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::DebugTextExtraData }.address();
                    } },
                { "ModelReferenceEffect",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::ModelReferenceEffect[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::ModelReferenceEffect }.address();
                    } },
                { "NiAVObject",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiAVObject[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiAVObject }.address();
                    } },
                { "NiAVObjectPalette",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiAVObjectPalette[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiAVObjectPalette }.address();
                    } },
                { "NiAccumulator",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiAccumulator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiAccumulator }.address();
                    } },
                { "NiAdditionalGeometryData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiAdditionalGeometryData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiAdditionalGeometryData }.address();
                    } },
                { "NiAlphaAccumulator",
                    7,
                    1,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiAlphaAccumulator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiAlphaAccumulator }.address();
                    } },
                { "NiAlphaProperty",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiAlphaProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiAlphaProperty }.address();
                    } },
                { "NiAmbientLight",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiAmbientLight[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiAmbientLight }.address();
                    } },
                { "NiBSPNode",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSPNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSPNode }.address();
                    } },
                { "NiBSplineBasisData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplineBasisData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplineBasisData }.address();
                    } },
                { "NiBSplineColorInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplineColorInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplineColorInterpolator }.address();
                    } },
                { "NiBSplineCompColorInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplineCompColorInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplineCompColorInterpolator }.address();
                    } },
                { "NiBSplineCompFloatInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplineCompFloatInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplineCompFloatInterpolator }.address();
                    } },
                { "NiBSplineCompPoint3Interpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplineCompPoint3Interpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplineCompPoint3Interpolator }.address();
                    } },
                { "NiBSplineCompTransformInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplineCompTransformInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplineCompTransformInterpolator }.address();
                    } },
                { "NiBSplineData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplineData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplineData }.address();
                    } },
                { "NiBSplineFloatInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplineFloatInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplineFloatInterpolator }.address();
                    } },
                { "NiBSplineInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplineInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplineInterpolator }.address();
                    } },
                { "NiBSplinePoint3Interpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplinePoint3Interpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplinePoint3Interpolator }.address();
                    } },
                { "NiBSplineTransformInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBSplineTransformInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBSplineTransformInterpolator }.address();
                    } },
                { "NiBackToFrontAccumulator",
                    7,
                    1,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBackToFrontAccumulator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBackToFrontAccumulator }.address();
                    } },
                { "NiBillboardNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBillboardNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBillboardNode }.address();
                    } },
                { "NiBinaryExtraData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBinaryExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBinaryExtraData }.address();
                    } },
                { "NiBlendAccumTransformInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBlendAccumTransformInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBlendAccumTransformInterpolator }.address();
                    } },
                { "NiBlendBoolInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBlendBoolInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBlendBoolInterpolator }.address();
                    } },
                { "NiBlendColorInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBlendColorInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBlendColorInterpolator }.address();
                    } },
                { "NiBlendFloatInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBlendFloatInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBlendFloatInterpolator }.address();
                    } },
                { "NiBlendInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBlendInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBlendInterpolator }.address();
                    } },
                { "NiBlendPoint3Interpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBlendPoint3Interpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBlendPoint3Interpolator }.address();
                    } },
                { "NiBlendQuaternionInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBlendQuaternionInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBlendQuaternionInterpolator }.address();
                    } },
                { "NiBlendTransformInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBlendTransformInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBlendTransformInterpolator }.address();
                    } },
                { "NiBoolData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBoolData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBoolData }.address();
                    } },
                { "NiBoolInterpController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBoolInterpController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBoolInterpController }.address();
                    } },
                { "NiBoolInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBoolInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBoolInterpolator }.address();
                    } },
                { "NiBoolTimelineInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBoolTimelineInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBoolTimelineInterpolator }.address();
                    } },
                { "NiBooleanExtraData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiBooleanExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiBooleanExtraData }.address();
                    } },
                { "NiCamera",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiCamera[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiCamera }.address();
                    } },
                { "NiCollisionData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiCollisionData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiCollisionData }.address();
                    } },
                { "NiCollisionObject",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiCollisionObject[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiCollisionObject }.address();
                    } },
                { "NiColorData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiColorData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiColorData }.address();
                    } },
                { "NiColorExtraData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiColorExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiColorExtraData }.address();
                    } },
                { "NiColorExtraDataController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiColorExtraDataController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiColorExtraDataController }.address();
                    } },
                { "NiColorInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiColorInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiColorInterpolator }.address();
                    } },
                { "NiControllerManager",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiControllerManager[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiControllerManager }.address();
                    } },
                { "NiControllerSequence",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiControllerSequence[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiControllerSequence }.address();
                    } },
                { "NiCullingProcess",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiCullingProcess[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiCullingProcess }.address();
                    } },
                { "NiDefaultAVObjectPalette",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiDefaultAVObjectPalette[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiDefaultAVObjectPalette }.address();
                    } },
                { "NiDirectionalLight",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiDirectionalLight[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiDirectionalLight }.address();
                    } },
                { "NiExtraData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiExtraData }.address();
                    } },
                { "NiExtraDataController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiExtraDataController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiExtraDataController }.address();
                    } },
                { "NiFloatController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiFloatController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiFloatController }.address();
                    } },
                { "NiFloatData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiFloatData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiFloatData }.address();
                    } },
                { "NiFloatExtraData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiFloatExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiFloatExtraData }.address();
                    } },
                { "NiFloatExtraDataController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiFloatExtraDataController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiFloatExtraDataController }.address();
                    } },
                { "NiFloatInterpController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiFloatInterpController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiFloatInterpController }.address();
                    } },
                { "NiFloatInterpolator",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiFloatInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiFloatInterpolator }.address();
                    } },
                { "NiFloatsExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiFloatsExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiFloatsExtraData }.address();
                    } },
                { "NiFloatsExtraDataController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiFloatsExtraDataController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiFloatsExtraDataController }.address();
                    } },
                { "NiFloatsExtraDataPoint3Controller",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiFloatsExtraDataPoint3Controller[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiFloatsExtraDataPoint3Controller }.address();
                    } },
                { "NiFogProperty",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiFogProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiFogProperty }.address();
                    } },
                { "NiGeometry",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiGeometry[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiGeometry }.address();
                    } },
                { "NiGeometryData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiGeometryData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiGeometryData }.address();
                    } },
                { "NiIntegerExtraData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiIntegerExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiIntegerExtraData }.address();
                    } },
                { "NiIntegersExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiIntegersExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiIntegersExtraData }.address();
                    } },
                { "NiInterpController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiInterpController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiInterpController }.address();
                    } },
                { "NiInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiInterpolator }.address();
                    } },
                { "NiKeyBasedInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiKeyBasedInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiKeyBasedInterpolator }.address();
                    } },
                { "NiKeyframeManager",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiKeyframeManager[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiKeyframeManager }.address();
                    } },
                { "NiLight",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiLight[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiLight }.address();
                    } },
                { "NiLightColorController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiLightColorController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiLightColorController }.address();
                    } },
                { "NiLightDimmerController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiLightDimmerController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiLightDimmerController }.address();
                    } },
                { "NiLightRadiusController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiLightRadiusController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiLightRadiusController }.address();
                    } },
                { "NiLookAtController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiLookAtController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiLookAtController }.address();
                    } },
                { "NiLookAtInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiLookAtInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiLookAtInterpolator }.address();
                    } },
                { "NiMeshPSysData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiMeshPSysData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiMeshPSysData }.address();
                    } },
                { "NiMeshParticleSystem",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiMeshParticleSystem[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiMeshParticleSystem }.address();
                    } },
                { "NiMorphData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiMorphData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiMorphData }.address();
                    } },
                { "NiMultiTargetTransformController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiMultiTargetTransformController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiMultiTargetTransformController }.address();
                    } },
                { "NiNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiNode }.address();
                    } },
                { "NiObject",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiObject[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiObject }.address();
                    } },
                { "NiObjectNET",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiObjectNET[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiObjectNET }.address();
                    } },
                { "NiPSysAgeDeathModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysAgeDeathModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysAgeDeathModifier }.address();
                    } },
                { "NiPSysAirFieldAirFrictionCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysAirFieldAirFrictionCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysAirFieldAirFrictionCtlr }.address();
                    } },
                { "NiPSysAirFieldInheritVelocityCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysAirFieldInheritVelocityCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysAirFieldInheritVelocityCtlr }.address();
                    } },
                { "NiPSysAirFieldModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysAirFieldModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysAirFieldModifier }.address();
                    } },
                { "NiPSysAirFieldSpreadCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysAirFieldSpreadCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysAirFieldSpreadCtlr }.address();
                    } },
                { "NiPSysBombModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysBombModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysBombModifier }.address();
                    } },
                { "NiPSysBoundUpdateModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysBoundUpdateModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysBoundUpdateModifier }.address();
                    } },
                { "NiPSysBoxEmitter",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysBoxEmitter[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysBoxEmitter }.address();
                    } },
                { "NiPSysCollider",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysCollider[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysCollider }.address();
                    } },
                { "NiPSysColliderManager",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysColliderManager[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysColliderManager }.address();
                    } },
                { "NiPSysColorModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysColorModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysColorModifier }.address();
                    } },
                { "NiPSysCylinderEmitter",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysCylinderEmitter[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysCylinderEmitter }.address();
                    } },
                { "NiPSysData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysData }.address();
                    } },
                { "NiPSysDragFieldModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysDragFieldModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysDragFieldModifier }.address();
                    } },
                { "NiPSysDragModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysDragModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysDragModifier }.address();
                    } },
                { "NiPSysEmitter",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysEmitter[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysEmitter }.address();
                    } },
                { "NiPSysEmitterCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysEmitterCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysEmitterCtlr }.address();
                    } },
                { "NiPSysEmitterCtlrData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysEmitterCtlrData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysEmitterCtlrData }.address();
                    } },
                { "NiPSysEmitterDeclinationCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysEmitterDeclinationCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysEmitterDeclinationCtlr }.address();
                    } },
                { "NiPSysEmitterDeclinationVarCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysEmitterDeclinationVarCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysEmitterDeclinationVarCtlr }.address();
                    } },
                { "NiPSysEmitterInitialRadiusCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysEmitterInitialRadiusCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysEmitterInitialRadiusCtlr }.address();
                    } },
                { "NiPSysEmitterLifeSpanCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysEmitterLifeSpanCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysEmitterLifeSpanCtlr }.address();
                    } },
                { "NiPSysEmitterPlanarAngleCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysEmitterPlanarAngleCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysEmitterPlanarAngleCtlr }.address();
                    } },
                { "NiPSysEmitterPlanarAngleVarCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysEmitterPlanarAngleVarCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysEmitterPlanarAngleVarCtlr }.address();
                    } },
                { "NiPSysEmitterSpeedCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysEmitterSpeedCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysEmitterSpeedCtlr }.address();
                    } },
                { "NiPSysFieldAttenuationCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysFieldAttenuationCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysFieldAttenuationCtlr }.address();
                    } },
                { "NiPSysFieldMagnitudeCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysFieldMagnitudeCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysFieldMagnitudeCtlr }.address();
                    } },
                { "NiPSysFieldMaxDistanceCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysFieldMaxDistanceCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysFieldMaxDistanceCtlr }.address();
                    } },
                { "NiPSysFieldModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysFieldModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysFieldModifier }.address();
                    } },
                { "NiPSysGravityFieldModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysGravityFieldModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysGravityFieldModifier }.address();
                    } },
                { "NiPSysGravityModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysGravityModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysGravityModifier }.address();
                    } },
                { "NiPSysGravityStrengthCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysGravityStrengthCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysGravityStrengthCtlr }.address();
                    } },
                { "NiPSysGrowFadeModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysGrowFadeModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysGrowFadeModifier }.address();
                    } },
                { "NiPSysInitialRotAngleCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysInitialRotAngleCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysInitialRotAngleCtlr }.address();
                    } },
                { "NiPSysInitialRotAngleVarCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysInitialRotAngleVarCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysInitialRotAngleVarCtlr }.address();
                    } },
                { "NiPSysInitialRotSpeedCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysInitialRotSpeedCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysInitialRotSpeedCtlr }.address();
                    } },
                { "NiPSysInitialRotSpeedVarCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysInitialRotSpeedVarCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysInitialRotSpeedVarCtlr }.address();
                    } },
                { "NiPSysMeshEmitter",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysMeshEmitter[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysMeshEmitter }.address();
                    } },
                { "NiPSysMeshUpdateModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysMeshUpdateModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysMeshUpdateModifier }.address();
                    } },
                { "NiPSysModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysModifier }.address();
                    } },
                { "NiPSysModifierActiveCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysModifierActiveCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysModifierActiveCtlr }.address();
                    } },
                { "NiPSysModifierBoolCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysModifierBoolCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysModifierBoolCtlr }.address();
                    } },
                { "NiPSysModifierCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysModifierCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysModifierCtlr }.address();
                    } },
                { "NiPSysModifierFloatCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysModifierFloatCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysModifierFloatCtlr }.address();
                    } },
                { "NiPSysPlanarCollider",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysPlanarCollider[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysPlanarCollider }.address();
                    } },
                { "NiPSysPositionModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysPositionModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysPositionModifier }.address();
                    } },
                { "NiPSysRadialFieldModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysRadialFieldModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysRadialFieldModifier }.address();
                    } },
                { "NiPSysResetOnLoopCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysResetOnLoopCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysResetOnLoopCtlr }.address();
                    } },
                { "NiPSysRotationModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysRotationModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysRotationModifier }.address();
                    } },
                { "NiPSysSpawnModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysSpawnModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysSpawnModifier }.address();
                    } },
                { "NiPSysSphereEmitter",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysSphereEmitter[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysSphereEmitter }.address();
                    } },
                { "NiPSysSphericalCollider",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysSphericalCollider[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysSphericalCollider }.address();
                    } },
                { "NiPSysTurbulenceFieldModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysTurbulenceFieldModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysTurbulenceFieldModifier }.address();
                    } },
                { "NiPSysUpdateCtlr",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysUpdateCtlr[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysUpdateCtlr }.address();
                    } },
                { "NiPSysVolumeEmitter",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysVolumeEmitter[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysVolumeEmitter }.address();
                    } },
                { "NiPSysVortexFieldModifier",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPSysVortexFieldModifier[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPSysVortexFieldModifier }.address();
                    } },
                { "NiParticleMeshes",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiParticleMeshes[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiParticleMeshes }.address();
                    } },
                { "NiParticleMeshesData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiParticleMeshesData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiParticleMeshesData }.address();
                    } },
                { "NiParticleSystem",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiParticleSystem[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiParticleSystem }.address();
                    } },
                { "NiParticles",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiParticles[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiParticles }.address();
                    } },
                { "NiParticlesData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiParticlesData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiParticlesData }.address();
                    } },
                { "NiPathController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPathController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPathController }.address();
                    } },
                { "NiPathInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPathInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPathInterpolator }.address();
                    } },
                { "NiPoint3InterpController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPoint3InterpController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPoint3InterpController }.address();
                    } },
                { "NiPoint3Interpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPoint3Interpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPoint3Interpolator }.address();
                    } },
                { "NiPointLight",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPointLight[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPointLight }.address();
                    } },
                { "NiPosData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiPosData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiPosData }.address();
                    } },
                { "NiProperty",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiProperty }.address();
                    } },
                { "NiQuaternionInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiQuaternionInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiQuaternionInterpolator }.address();
                    } },
                { "NiRollController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiRollController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiRollController }.address();
                    } },
                { "NiRotData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiRotData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiRotData }.address();
                    } },
                { "NiSequence",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiSequence[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiSequence }.address();
                    } },
                { "NiSequenceStreamHelper",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiSequenceStreamHelper[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiSequenceStreamHelper }.address();
                    } },
                { "NiShadeProperty",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiShadeProperty[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiShadeProperty }.address();
                    } },
                { "NiSingleInterpController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiSingleInterpController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiSingleInterpController }.address();
                    } },
                { "NiSkinData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiSkinData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiSkinData }.address();
                    } },
                { "NiSkinInstance",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiSkinInstance[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiSkinInstance }.address();
                    } },
                { "NiSkinPartition",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiSkinPartition[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiSkinPartition }.address();
                    } },
                { "NiSpotLight",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiSpotLight[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiSpotLight }.address();
                    } },
                { "NiStringExtraData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiStringExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiStringExtraData }.address();
                    } },
                { "NiStringPalette",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiStringPalette[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiStringPalette }.address();
                    } },
                { "NiStringsExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiStringsExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiStringsExtraData }.address();
                    } },
                { "NiSwitchNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiSwitchNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiSwitchNode }.address();
                    } },
                { "NiSwitchStringExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiSwitchStringExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiSwitchStringExtraData }.address();
                    } },
                { "NiTextKeyExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTextKeyExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTextKeyExtraData }.address();
                    } },
                { "NiTexture",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTexture[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTexture }.address();
                    } },
                { "NiTimeController",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTimeController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTimeController }.address();
                    } },
                { "NiTransformController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTransformController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTransformController }.address();
                    } },
                { "NiTransformData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTransformData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTransformData }.address();
                    } },
                { "NiTransformInterpolator",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTransformInterpolator[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTransformInterpolator }.address();
                    } },
                { "NiTriBasedGeom",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTriBasedGeom[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTriBasedGeom }.address();
                    } },
                { "NiTriBasedGeomData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTriBasedGeomData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTriBasedGeomData }.address();
                    } },
                { "NiTriShape",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTriShape[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTriShape }.address();
                    } },
                { "NiTriShapeData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTriShapeData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTriShapeData }.address();
                    } },
                { "NiTriStrips",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTriStrips[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTriStrips }.address();
                    } },
                { "NiTriStripsData",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiTriStripsData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiTriStripsData }.address();
                    } },
                { "NiUVData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiUVData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiUVData }.address();
                    } },
                { "NiVectorExtraData",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiVectorExtraData[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiVectorExtraData }.address();
                    } },
                { "NiVisController",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::NiVisController[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::NiVisController }.address();
                    } },
                { "PArrayPoint",
                    15,
                    15,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::PArrayPoint[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::PArrayPoint }.address();
                    } },
                { "REFRSyncController",
                    7,
                    0,
                    nullptr,
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::REFRSyncController }.address();
                    } },
                { "ReferenceEffect",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::ReferenceEffect[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::ReferenceEffect }.address();
                    } },
                { "SceneGraph",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::SceneGraph[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::SceneGraph }.address();
                    } },
                { "ShaderReferenceEffect",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::ShaderReferenceEffect[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::ShaderReferenceEffect }.address();
                    } },
                { "ShadowSceneNode",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::ShadowSceneNode[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::ShadowSceneNode }.address();
                    } },
                { "SummonPlacementEffect",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::SummonPlacementEffect[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::SummonPlacementEffect }.address();
                    } },
                { "bhkCharacterProxy",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::bhkCharacterProxy[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::bhkCharacterProxy }.address();
                    } },
                { "bhkCharacterRigidBody",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::bhkCharacterRigidBody[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::bhkCharacterRigidBody }.address();
                    } },
                { "bhkNPCollisionObject",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::bhkNPCollisionObject[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::bhkNPCollisionObject }.address();
                    } },
                { "bhkNPCollisionObjectBase",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::bhkNPCollisionObjectBase[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::bhkNPCollisionObjectBase }.address();
                    } },
                { "bhkNPCollisionObjectUnlinked",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::bhkNPCollisionObjectUnlinked[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::bhkNPCollisionObjectUnlinked }.address();
                    } },
                { "bhkNPCollisionProxyObject",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::bhkNPCollisionProxyObject[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::bhkNPCollisionProxyObject }.address();
                    } },
                { "bhkPhysicsSystem",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::bhkPhysicsSystem[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::bhkPhysicsSystem }.address();
                    } },
                { "bhkRagdollSystem",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::bhkRagdollSystem[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::bhkRagdollSystem }.address();
                    } },
                { "bhkWorld",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::bhkWorld[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::bhkWorld }.address();
                    } },
                { "bhkWorldM",
                    15,
                    9,
                    [] {
                        return REL::Relocation<std::uintptr_t>{ RE::VTABLE::bhkWorldM[0] }.address();
                    },
                    [] {
                        return REL::Relocation<const RE::NiRTTI*>{ RE::Ni_RTTI::bhkWorldM }.address();
                    } },
            };
            return entries;
        }

        /**
         * The class name an entry stands for: its "__" is "::".
         */
        std::string className(std::string_view a_entry)
        {
            std::string name{ a_entry };
            for (std::size_t at; (at = name.find("__")) != std::string::npos;) {
                name.replace(at, 2, "::");
            }
            return name;
        }

        /**
         * Calls each class's own GetRTTI (vtable slot 2, `lea rax, [rip + x]; ret` on every runtime, so this isn't read) and
         * compares what it returns with the Ni_RTTI entry; the returned NiRTTI's name is compared with the class's. An entry
         * without a vtable is compared with the NiRTTI of its name on the base chains of all those GetRTTI returned.
         */
        Step checkNiRtti(Context& ctx)
        {
            const unsigned runtime = REL::Module::IsVR() ? 8 : REL::Module::IsAE() ? 4 : REL::Module::IsNG() ? 2 : 1;
            int checked = 0, notPlain = 0, otherName = 0, byChain = 0, notFound = 0;
            std::vector<std::string> wrong;
            std::string noOwn;
            std::map<std::string, std::uintptr_t, std::less<>> chain;
            for (const auto& e : niRttiEntries()) {
                if (!(e.vtableRuntimes & runtime)) {
                    continue;
                }
                const auto slot = REL::guarded_read<std::uintptr_t>(e.vtable() + 2 * sizeof(std::uintptr_t));
                const auto code = slot ? REL::guarded_read<std::array<std::uint8_t, 8>>(*slot) : std::nullopt;
                if (!code || (*code)[0] != 0x48 || (*code)[1] != 0x8D || (*code)[2] != 0x05 || (*code)[7] != 0xC3) {
                    ++notPlain;
                    continue;
                }
                const auto getRTTI = reinterpret_cast<const RE::NiRTTI* (*)(const void*)>(*slot);
                const auto* got = getRTTI(nullptr);
                ++checked;
                for (auto at = reinterpret_cast<std::uintptr_t>(got); at;) {
                    const auto name = REL::guarded_read<std::uintptr_t>(at);
                    const auto base = REL::guarded_read<std::uintptr_t>(at + sizeof(std::uintptr_t));
                    if (!name || !*name || !base) {
                        break;
                    }
                    chain.emplace(reinterpret_cast<const char*>(*name), at);
                    at = *base;
                }
                const auto name = REL::guarded_read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(got));
                const auto expected = className(e.name);
                const auto* text = name ? reinterpret_cast<const char*>(*name) : nullptr;
                const bool ownName = text && (expected == text || expected.ends_with(std::string("::") + text));
                if (reinterpret_cast<std::uintptr_t>(got) != e.rtti() && !ownName) {
                    // the class has no NiRTTI of its own here: its GetRTTI is an ancestor's (VR's NiAccumulator gives NiObject's)
                    noOwn += (noOwn.empty() ? "" : ", ") + std::format("{} ({})", e.name, text ? text : "null");
                    continue;
                }
                if (reinterpret_cast<std::uintptr_t>(got) != e.rtti()) {
                    wrong.push_back(std::format("{} (GetRTTI +{:X}, entry +{:X})",
                        e.name,
                        reinterpret_cast<std::uintptr_t>(got) - REL::Module::get().base(),
                        e.rtti() - REL::Module::get().base()));
                    continue;
                }
                if (!ownName) {
                    if (otherName++ < 5) {
                        ctx.note(std::format("name of {}", e.name), text ? text : "null");
                    }
                }
            }
            for (const auto& e : niRttiEntries()) {
                if (!(e.runtimes & runtime) || (e.vtableRuntimes & runtime)) {
                    continue;
                }
                const auto name = className(e.name);
                auto found = chain.find(name);
                if (found == chain.end() && name.rfind("::") != std::string::npos) {
                    found = chain.find(name.substr(name.rfind("::") + 2));
                }
                if (found == chain.end()) {
                    ++notFound;
                    continue;
                }
                ++byChain;
                if (found->second != e.rtti()) {
                    wrong.push_back(std::format("{} (base chain +{:X}, entry +{:X})", e.name, found->second - REL::Module::get().base(), e.rtti() - REL::Module::get().base()));
                }
            }
            ctx.note("checked", std::to_string(checked));
            ctx.note("checked on a base chain", std::to_string(byChain));
            ctx.note("not reached", std::to_string(notFound));
            ctx.note("slot 2 not a plain GetRTTI", std::to_string(notPlain));
            ctx.note("names not the class's", std::to_string(otherName));
            ctx.note("wrong", std::to_string(wrong.size()));
            if (!noOwn.empty()) {
                ctx.note("no NiRTTI of their own (GetRTTI gives an ancestor's)", noOwn);
            }
            std::string list;
            for (const auto& w : wrong) {
                list += (list.empty() ? "" : "; ") + w;
            }
            if (!wrong.empty()) {
                ctx.note("wrong entries", list);
                return Step::fail(std::format("{} of {} Ni_RTTI entries aren't what their class's GetRTTI returns", wrong.size(), checked + byChain));
            }
            return Step::pass(std::format("{} Ni_RTTI entries are what their class's GetRTTI returns", checked + byChain));
        }
    }

    // every Ni_RTTI entry against its class's own GetRTTI, called through the class's vtable
    REBENCH_PROBE("R5", "ni-rtti", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Each RE::Ni_RTTI entry whose class has a vtable entry is what the class's own GetRTTI (vtable slot 2) returns",
        },
        [](Context& ctx) -> Step {
            return checkNiRtti(ctx);
        });
}
