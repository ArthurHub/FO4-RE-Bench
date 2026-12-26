// Round 13 (r13), part size: the pending RTTI classes declared by their identity. size-vtable-ids checks every vtable ID the
// part writes through the running game's own RTTI. Generated from the exes.

#include <format>
#include <string>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r13_size
{
    namespace
    {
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
            checked.entry(".?AUArrayOfTuplesImplementation@@", RE::VTABLE::ArrayOfTuplesImplementation);
            checked.entry(".?AVBGSAddonNodeSoundHandleExtra@@", RE::VTABLE::BGSAddonNodeSoundHandleExtra);
            checked.entry(".?AVBGSMusicSingleTrack@@", RE::VTABLE::BGSMusicSingleTrack);
            checked.entry(".?AVBGSObjectVisibilityManager@@", RE::VTABLE::BGSObjectVisibilityManager);
            checked.entry(".?AVBGSProcedureGuardExecState@@", RE::VTABLE::BGSProcedureGuardExecState);
            checked.entry(".?AVBGSProcedureLockUnlockExecState@@", RE::VTABLE::BGSProcedureLockUnlockExecState);
            checked.entry(".?AVBGSProcedureUseIdleMarkerExecState@@", RE::VTABLE::BGSProcedureUseIdleMarkerExecState);
            checked.entry(".?AVBGSProcedureUseMagicExecState@@", RE::VTABLE::BGSProcedureUseMagicExecState);
            checked.entry(".?AVBGSSaveFormBuffer@@", RE::VTABLE::BGSSaveFormBuffer);
            checked.entry(".?AVBGSStoryManager@@", RE::VTABLE::BGSStoryManager);
            checked.entry(".?AVAutoWater@BGSWaterCollisionManager@@", RE::VTABLE::BGSWaterCollisionManager__AutoWater);
            checked.entry(".?AVbhkPlaceableWater@BGSWaterCollisionManager@@", RE::VTABLE::BGSWaterCollisionManager__bhkPlaceableWater);
            checked.entry(".?AVbhkWaterfall@BGSWaterCollisionManager@@", RE::VTABLE::BGSWaterCollisionManager__bhkWaterfall);
            checked.entry(".?AVBSByteBuffer@@", RE::VTABLE::BSByteBuffer);
            checked.entry(".?AVBSInstantiationUtil@BSClothUtils@@", RE::VTABLE::BSClothUtils__BSInstantiationUtil);
            checked.entry(".?AVBSTransformSet@BSClothUtils@@", RE::VTABLE::BSClothUtils__BSTransformSet);
            checked.entry(".?AVBSCompanionThread@@", RE::VTABLE::BSCompanionThread);
            checked.entry(".?AVBSGameStreamUtility@@", RE::VTABLE::BSGameStreamUtility);
            checked.entry(".?AVBSIStateManagerStateListener@BSIStateManagerModifier@@", RE::VTABLE::BSIStateManagerModifier__BSIStateManagerStateListener);
            checked.entry(".?AVBSKeyboardDevice@@", RE::VTABLE::BSKeyboardDevice);
            checked.entry(".?AVBSPCKeyboardDevice@@", RE::VTABLE::BSPCKeyboardDevice);
            checked.entry(".?AVBSPCVirtualKeyboardDevice@@", RE::VTABLE::BSPCVirtualKeyboardDevice);
            checked.entry(".?AVBSShadowDirectionalLight@@", RE::VTABLE::BSShadowDirectionalLight);
            checked.entry(".?AVBSShadowParabolicLight@@", RE::VTABLE::BSShadowParabolicLight);
            checked.entry(".?AVBSSmallBlockAllocator@@", RE::VTABLE::BSSmallBlockAllocator);
            checked.entry(".?AVUserPoolBase@BSSmallBlockAllocatorUtil@@", RE::VTABLE::BSSmallBlockAllocatorUtil__UserPoolBase);
            checked.entry(".?AVBSSphereConstructor@@", RE::VTABLE::BSSphereConstructor);
            checked.entry(".?AVBuilder@BSStaticTriShapeDB@@", RE::VTABLE::BSStaticTriShapeDB__Builder);
            checked.entry(".?AVBSTaskJobber@@", RE::VTABLE::BSTaskJobber);
            checked.entry(".?AUTextureModifyBatch@BSTextureStreamer@@", RE::VTABLE::BSTextureStreamer__TextureModifyBatch);
            checked.entry(".?AUTextureModifyBatchNoLimit@BSTextureStreamer@@", RE::VTABLE::BSTextureStreamer__TextureModifyBatchNoLimit);
            checked.entry(".?AVBSVirtualKeyboardDevice@@", RE::VTABLE::BSVirtualKeyboardDevice);
            checked.entry(".?AVStreamAdaptor@BShkbHkxDB@@", RE::VTABLE::BShkbHkxDB__StreamAdaptor);
            checked.entry(".?AVCheckFastTravelCommand@@", RE::VTABLE::CheckFastTravelCommand);
            checked.entry(".?AVClearIdleCommand@@", RE::VTABLE::ClearIdleCommand);
            checked.entry(".?AVCombatBehaviorTree@@", RE::VTABLE::CombatBehaviorTree);
            checked.entry(".?AVCombatBehaviorTreeAction@@", RE::VTABLE::CombatBehaviorTreeAction);
            checked.entry(".?AVCombatBehaviorTreeAvoidThreat@@", RE::VTABLE::CombatBehaviorTreeAvoidThreat);
            checked.entry(".?AVCombatBehaviorTreeChargingMovement@@", RE::VTABLE::CombatBehaviorTreeChargingMovement);
            checked.entry(".?AVCombatBehaviorTreeCheckUnreachableTarget@@", RE::VTABLE::CombatBehaviorTreeCheckUnreachableTarget);
            checked.entry(".?AVCombatBehaviorTreeFindValidLocation@@", RE::VTABLE::CombatBehaviorTreeFindValidLocation);
            checked.entry(".?AVCombatBehaviorTreeFlee@@", RE::VTABLE::CombatBehaviorTreeFlee);
            checked.entry(".?AVCombatBehaviorTreeRangedMovement@@", RE::VTABLE::CombatBehaviorTreeRangedMovement);
            checked.entry(".?AVCombatBehaviorTreeReturnToCombatArea@@", RE::VTABLE::CombatBehaviorTreeReturnToCombatArea);
            checked.entry(".?AVCombatBehaviorTreeSearch@@", RE::VTABLE::CombatBehaviorTreeSearch);
            checked.entry(".?AVCombatBehaviorTreeUseCover@@", RE::VTABLE::CombatBehaviorTreeUseCover);
            checked.entry(".?AVCombatBehaviorTreeWrapperNode@@", RE::VTABLE::CombatBehaviorTreeWrapperNode);
            checked.entry(".?AVErrorCommandDispatcher@@", RE::VTABLE::ErrorCommandDispatcher);
            checked.entry(".?AVExtraAnimationSequencer@@", RE::VTABLE::ExtraAnimationSequencer);
            checked.entry(".?AVExtraEditorRefMoveData@@", RE::VTABLE::ExtraEditorRefMoveData);
            checked.entry(".?AVExtraRefWeaponSounds@@", RE::VTABLE::ExtraRefWeaponSounds);
            checked.entry(".?AVFOCollisionListener@@", RE::VTABLE::FOCollisionListener);
            checked.entry(".?AVFindEqualsFunctor@@", RE::VTABLE::FindEqualsFunctor);
            checked.entry(".?AVFindNonExcludedDeliveryFunctor@@", RE::VTABLE::FindNonExcludedDeliveryFunctor);
            checked.entry(".?AVFlashHitIndicator@@", RE::VTABLE::FlashHitIndicator);
            checked.entry(".?AVCustomEventHandler@GameScript@@", RE::VTABLE::GameScript__CustomEventHandler);
            checked.entry(".?AVPathingCallbackMgr@GameScript@@", RE::VTABLE::GameScript__PathingCallbackMgr);
            checked.entry(".?AVQuestCallbackMgr@GameScript@@", RE::VTABLE::GameScript__QuestCallbackMgr);
            checked.entry(".?AVSleepEventHandler@GameScript@@", RE::VTABLE::GameScript__SleepEventHandler);
            checked.entry(".?AVSoundCallbackMgr@GameScript@@", RE::VTABLE::GameScript__SoundCallbackMgr);
            checked.entry(".?AVTrackedStatsEventHandler@GameScript@@", RE::VTABLE::GameScript__TrackedStatsEventHandler);
            checked.entry(".?AVWaitEventHandler@GameScript@@", RE::VTABLE::GameScript__WaitEventHandler);
            checked.entry(".?AUGroundPathRayValidator@@", RE::VTABLE::GroundPathRayValidator);
            checked.entry(".?AVHUDMeter@@", RE::VTABLE::HUDMeter);
            checked.entry(".?AVHUDMeterBase@@", RE::VTABLE::HUDMeterBase);
            checked.entry(".?AVHUDScreenModel@@", RE::VTABLE::HUDScreenModel);
            checked.entry(".?AVHavokFileStreambufReader@@", RE::VTABLE::HavokFileStreambufReader);
            checked.entry(".?AVIOSystemTask@@", RE::VTABLE::IOSystemTask);
            checked.entry(".?AVLocalMapCamera@@", RE::VTABLE::LocalMapCamera);
            checked.entry(".?AVLocalMapSnapshotCommand@@", RE::VTABLE::LocalMapSnapshotCommand);
            checked.entry(".?AVChangePresetConfirmCallback@LooksMenuUtils@@", RE::VTABLE::LooksMenuUtils__ChangePresetConfirmCallback);
            checked.entry(".?AVMovementHandlerAgentDirectControl@@", RE::VTABLE::MovementHandlerAgentDirectControl);
            checked.entry(".?AVMovementPlannerArbiter@@", RE::VTABLE::MovementPlannerArbiter);
            checked.entry(".?AUSelectClosestIdleToPath@MovementSelectIdleUtils@@", RE::VTABLE::MovementSelectIdleUtils__SelectClosestIdleToPath);
            checked.entry(".?AVNavMeshObstacleCoverManager@@", RE::VTABLE::NavMeshObstacleCoverManager);
            checked.entry(".?AVNiBoxCapsuleIntersector@@", RE::VTABLE::NiBoxCapsuleIntersector);
            checked.entry(".?AVNiSequence@@", RE::VTABLE::NiSequence);
            checked.entry(".?AVPathFollowerStateTurnToAngle@@", RE::VTABLE::PathFollowerStateTurnToAngle);
            checked.entry(".?AUPathSmootherRayCastUsePreferredTris@@", RE::VTABLE::PathSmootherRayCastUsePreferredTris);
            checked.entry(".?AURealArrayView@@", RE::VTABLE::RealArrayView);
            checked.entry(".?AVRemoveCustomMapMarkerCommand@@", RE::VTABLE::RemoveCustomMapMarkerCommand);
            checked.entry(".?AVRefCountVImpl@Scaleform@@", RE::VTABLE::Scaleform__RefCountVImpl);
            checked.entry(".?AUStructArrayImplementation@@", RE::VTABLE::StructArrayImplementation);
            checked.entry(".?AVTESWaterNormals@@", RE::VTABLE::TESWaterNormals);
            checked.entry(".?AUTrianglePathWaterAndLedgeSplitter@@", RE::VTABLE::TrianglePathWaterAndLedgeSplitter);
            checked.entry(".?AUVariableIntArrayImplementation@@", RE::VTABLE::VariableIntArrayImplementation);
            checked.entry(".?AUVecArrayImplementation@@", RE::VTABLE::VecArrayImplementation);
            checked.entry(".?AUWaterPathPathingNodeGenerator@@", RE::VTABLE::WaterPathPathingNodeGenerator);
            checked.entry(".?AVbhkCharRigidBodyController@@", RE::VTABLE::bhkCharRigidBodyController);
            checked.entry(".?AVbhkCharacterProxy@@", RE::VTABLE::bhkCharacterProxy);
            checked.entry(".?AUbhkCharacterRigidBodyCinfo@@", RE::VTABLE::bhkCharacterRigidBodyCinfo);
            checked.entry(".?AVhclAction@@", RE::VTABLE::hclAction);
            checked.entry(".?AVhclAntiPinchConstraintSet@@", RE::VTABLE::hclAntiPinchConstraintSet);
            checked.entry(".?AVhclBSWorld@@", RE::VTABLE::hclBSWorld);
            checked.entry(".?AVhclBendLinkConstraintSet@@", RE::VTABLE::hclBendLinkConstraintSet);
            checked.entry(".?AVhclBendLinkConstraintSetMx@@", RE::VTABLE::hclBendLinkConstraintSetMx);
            checked.entry(".?AVhclBendStiffnessConstraintSet@@", RE::VTABLE::hclBendStiffnessConstraintSet);
            checked.entry(".?AVhclBendStiffnessConstraintSetMx@@", RE::VTABLE::hclBendStiffnessConstraintSetMx);
            checked.entry(".?AVhclBlendSomeVerticesOperator@@", RE::VTABLE::hclBlendSomeVerticesOperator);
            checked.entry(".?AVhclBonePlanesConstraintSet@@", RE::VTABLE::hclBonePlanesConstraintSet);
            checked.entry(".?AVhclBoneSpaceMeshMeshDeformOperator@@", RE::VTABLE::hclBoneSpaceMeshMeshDeformOperator);
            checked.entry(".?AVhclBoneSpaceMeshMeshDeformPNOperator@@", RE::VTABLE::hclBoneSpaceMeshMeshDeformPNOperator);
            checked.entry(".?AVhclBoneSpaceMeshMeshDeformPNTBOperator@@", RE::VTABLE::hclBoneSpaceMeshMeshDeformPNTBOperator);
            checked.entry(".?AVhclBoneSpaceMeshMeshDeformPNTOperator@@", RE::VTABLE::hclBoneSpaceMeshMeshDeformPNTOperator);
            checked.entry(".?AVhclBoneSpaceMeshMeshDeformPOperator@@", RE::VTABLE::hclBoneSpaceMeshMeshDeformPOperator);
            checked.entry(".?AVhclBoneSpaceSkinOperator@@", RE::VTABLE::hclBoneSpaceSkinOperator);
            checked.entry(".?AVhclBoneSpaceSkinPNOperator@@", RE::VTABLE::hclBoneSpaceSkinPNOperator);
            checked.entry(".?AVhclBoneSpaceSkinPNTBOperator@@", RE::VTABLE::hclBoneSpaceSkinPNTBOperator);
            checked.entry(".?AVhclBoneSpaceSkinPNTOperator@@", RE::VTABLE::hclBoneSpaceSkinPNTOperator);
            checked.entry(".?AVhclBoneSpaceSkinPOperator@@", RE::VTABLE::hclBoneSpaceSkinPOperator);
            checked.entry(".?AVhclCompressibleLinkConstraintSet@@", RE::VTABLE::hclCompressibleLinkConstraintSet);
            checked.entry(".?AVhclCompressibleLinkConstraintSetMx@@", RE::VTABLE::hclCompressibleLinkConstraintSetMx);
            checked.entry(".?AVhclConstraintSet@@", RE::VTABLE::hclConstraintSet);
            checked.entry(".?AVhclCopyVerticesOperator@@", RE::VTABLE::hclCopyVerticesOperator);
            checked.entry(".?AVhclGatherAllVerticesOperator@@", RE::VTABLE::hclGatherAllVerticesOperator);
            checked.entry(".?AVhclGatherSomeVerticesOperator@@", RE::VTABLE::hclGatherSomeVerticesOperator);
            checked.entry(".?AVhclInputConvertOperator@@", RE::VTABLE::hclInputConvertOperator);
            checked.entry(".?AVhclInstantiationUtil@@", RE::VTABLE::hclInstantiationUtil);
            checked.entry(".?AVhclLocalRangeConstraintSet@@", RE::VTABLE::hclLocalRangeConstraintSet);
            checked.entry(".?AVhclMeshBoneDeformOperator@@", RE::VTABLE::hclMeshBoneDeformOperator);
            checked.entry(".?AVhclMeshMeshDeformOperator@@", RE::VTABLE::hclMeshMeshDeformOperator);
            checked.entry(".?AVhclMoveParticlesOperator@@", RE::VTABLE::hclMoveParticlesOperator);
            checked.entry(".?AVhclObjectSpaceMeshMeshDeformOperator@@", RE::VTABLE::hclObjectSpaceMeshMeshDeformOperator);
            checked.entry(".?AVhclObjectSpaceMeshMeshDeformPNOperator@@", RE::VTABLE::hclObjectSpaceMeshMeshDeformPNOperator);
            checked.entry(".?AVhclObjectSpaceMeshMeshDeformPNTBOperator@@", RE::VTABLE::hclObjectSpaceMeshMeshDeformPNTBOperator);
            checked.entry(".?AVhclObjectSpaceMeshMeshDeformPNTOperator@@", RE::VTABLE::hclObjectSpaceMeshMeshDeformPNTOperator);
            checked.entry(".?AVhclObjectSpaceMeshMeshDeformPOperator@@", RE::VTABLE::hclObjectSpaceMeshMeshDeformPOperator);
            checked.entry(".?AVhclObjectSpaceSkinOperator@@", RE::VTABLE::hclObjectSpaceSkinOperator);
            checked.entry(".?AVhclObjectSpaceSkinPNOperator@@", RE::VTABLE::hclObjectSpaceSkinPNOperator);
            checked.entry(".?AVhclObjectSpaceSkinPNTBOperator@@", RE::VTABLE::hclObjectSpaceSkinPNTBOperator);
            checked.entry(".?AVhclObjectSpaceSkinPNTOperator@@", RE::VTABLE::hclObjectSpaceSkinPNTOperator);
            checked.entry(".?AVhclObjectSpaceSkinPOperator@@", RE::VTABLE::hclObjectSpaceSkinPOperator);
            checked.entry(".?AVhclOperator@@", RE::VTABLE::hclOperator);
            checked.entry(".?AVhclOutputConvertOperator@@", RE::VTABLE::hclOutputConvertOperator);
            checked.entry(".?AVhclSimpleMeshBoneDeformOperator@@", RE::VTABLE::hclSimpleMeshBoneDeformOperator);
            checked.entry(".?AVhclSimpleWindAction@@", RE::VTABLE::hclSimpleWindAction);
            checked.entry(".?AVhclSimulateOperator@@", RE::VTABLE::hclSimulateOperator);
            checked.entry(".?AVhclSkinOperator@@", RE::VTABLE::hclSkinOperator);
            checked.entry(".?AVhclStandardLinkConstraintSet@@", RE::VTABLE::hclStandardLinkConstraintSet);
            checked.entry(".?AVhclStandardLinkConstraintSetMx@@", RE::VTABLE::hclStandardLinkConstraintSetMx);
            checked.entry(".?AVhclStretchLinkConstraintSet@@", RE::VTABLE::hclStretchLinkConstraintSet);
            checked.entry(".?AVhclStretchLinkConstraintSetMx@@", RE::VTABLE::hclStretchLinkConstraintSetMx);
            checked.entry(".?AVhclTransformSet@@", RE::VTABLE::hclTransformSet);
            checked.entry(".?AVhclTransitionConstraintSet@@", RE::VTABLE::hclTransitionConstraintSet);
            checked.entry(".?AVhclUpdateAllVertexFramesOperator@@", RE::VTABLE::hclUpdateAllVertexFramesOperator);
            checked.entry(".?AVhclUpdateSomeVertexFramesOperator@@", RE::VTABLE::hclUpdateSomeVertexFramesOperator);
            checked.entry(".?AVhclVolumeConstraint@@", RE::VTABLE::hclVolumeConstraint);
            checked.entry(".?AVhclVolumeConstraintMx@@", RE::VTABLE::hclVolumeConstraintMx);
            checked.entry(".?AVhclWorld@@", RE::VTABLE::hclWorld);
            checked.entry(".?AVhkArrayStreamWriter@@", RE::VTABLE::hkArrayStreamWriter);
            checked.entry(".?AVhkBinaryPackfileWriter@@", RE::VTABLE::hkBinaryPackfileWriter);
            checked.entry(".?AVhkBinaryTagfileReader@@", RE::VTABLE::hkBinaryTagfileReader);
            checked.entry(".?AVhkBinaryTagfileWriter@@", RE::VTABLE::hkBinaryTagfileWriter);
            checked.entry(".?AVhkCommandRouter@@", RE::VTABLE::hkCommandRouter);
            checked.entry(".?AVhkContainerResourceMap@@", RE::VTABLE::hkContainerResourceMap);
            checked.entry(".?AVhkDataArrayImpl@@", RE::VTABLE::hkDataArrayImpl);
            checked.entry(".?AVhkDataArrayNative@@", RE::VTABLE::hkDataArrayNative);
            checked.entry(".?AVhkDataClassDict@@", RE::VTABLE::hkDataClassDict);
            checked.entry(".?AVhkDataClassImpl@@", RE::VTABLE::hkDataClassImpl);
            checked.entry(".?AVhkDataClassNative@@", RE::VTABLE::hkDataClassNative);
            checked.entry(".?AVhkDataObjectDict@@", RE::VTABLE::hkDataObjectDict);
            checked.entry(".?AVhkDataObjectImpl@@", RE::VTABLE::hkDataObjectImpl);
            checked.entry(".?AVhkDataObjectNative@@", RE::VTABLE::hkDataObjectNative);
            checked.entry(".?AVhkDataRefCounted@@", RE::VTABLE::hkDataRefCounted);
            checked.entry(".?AVhkDataWorld@@", RE::VTABLE::hkDataWorld);
            checked.entry(".?AVhkDataWorldDict@@", RE::VTABLE::hkDataWorldDict);
            checked.entry(".?AVhkDataWorldNative@@", RE::VTABLE::hkDataWorldNative);
            checked.entry(".?AVhkDisplayAABB@@", RE::VTABLE::hkDisplayAABB);
            checked.entry(".?AVhkDisplayBox@@", RE::VTABLE::hkDisplayBox);
            checked.entry(".?AVhkDisplayCapsule@@", RE::VTABLE::hkDisplayCapsule);
            checked.entry(".?AVhkDisplayCone@@", RE::VTABLE::hkDisplayCone);
            checked.entry(".?AVhkDisplayConvex@@", RE::VTABLE::hkDisplayConvex);
            checked.entry(".?AVhkDisplayCylinder@@", RE::VTABLE::hkDisplayCylinder);
            checked.entry(".?AVhkDisplayGeometry@@", RE::VTABLE::hkDisplayGeometry);
            checked.entry(".?AVhkDisplayMesh@@", RE::VTABLE::hkDisplayMesh);
            checked.entry(".?AVhkDisplayPlane@@", RE::VTABLE::hkDisplayPlane);
            checked.entry(".?AVhkDisplaySemiCircle@@", RE::VTABLE::hkDisplaySemiCircle);
            checked.entry(".?AVhkDisplaySphere@@", RE::VTABLE::hkDisplaySphere);
            checked.entry(".?AVhkDisplayTaperedCapsule@@", RE::VTABLE::hkDisplayTaperedCapsule);
            checked.entry(".?AVhkDisplayWireframe@@", RE::VTABLE::hkDisplayWireframe);
            checked.entry(".?AVhkDynamicClassNameRegistry@@", RE::VTABLE::hkDynamicClassNameRegistry);
            checked.entry(".?AVhkErrStream@@", RE::VTABLE::hkErrStream);
            checked.entry(".?AVhkFixedBlockStreamAllocator@@", RE::VTABLE::hkFixedBlockStreamAllocator);
            checked.entry(".?AUIVertices@hkGeometryUtils@@", RE::VTABLE::hkGeometryUtils__IVertices);
            checked.entry(".?AVhkIstream@@", RE::VTABLE::hkIstream);
            checked.entry(".?AVhkMemoryMeshBody@@", RE::VTABLE::hkMemoryMeshBody);
            checked.entry(".?AVhkMemoryMeshMaterial@@", RE::VTABLE::hkMemoryMeshMaterial);
            checked.entry(".?AVhkMemoryResourceContainer@@", RE::VTABLE::hkMemoryResourceContainer);
            checked.entry(".?AVhkMemoryStreamReader@@", RE::VTABLE::hkMemoryStreamReader);
            checked.entry(".?AVhkMeshBody@@", RE::VTABLE::hkMeshBody);
            checked.entry(".?AVhkMeshMaterial@@", RE::VTABLE::hkMeshMaterial);
            checked.entry(".?AVhkOffsetOnlyStreamWriter@@", RE::VTABLE::hkOffsetOnlyStreamWriter);
            checked.entry(".?AVhkPackfileWriter@@", RE::VTABLE::hkPackfileWriter);
            checked.entry(".?AVhkParserBuffer@@", RE::VTABLE::hkParserBuffer);
            checked.entry(".?AVhkPlatformObjectWriter@@", RE::VTABLE::hkPlatformObjectWriter);
            checked.entry(".?AVhkResourceContainer@@", RE::VTABLE::hkResourceContainer);
            checked.entry(".?AVhkResourceMap@@", RE::VTABLE::hkResourceMap);
            checked.entry(".?AVhkSkinnedMeshShape@@", RE::VTABLE::hkSkinnedMeshShape);
            checked.entry(".?AVReaderAdapter@hkSocket@@", RE::VTABLE::hkSocket__ReaderAdapter);
            checked.entry(".?AVWriterAdapter@hkSocket@@", RE::VTABLE::hkSocket__WriterAdapter);
            checked.entry(".?AVhkStackTracer@@", RE::VTABLE::hkStackTracer);
            checked.entry(".?AVhkStaticClassNameRegistry@@", RE::VTABLE::hkStaticClassNameRegistry);
            checked.entry(".?AVhkStorageSkinnedMeshShape@@", RE::VTABLE::hkStorageSkinnedMeshShape);
            checked.entry(".?AVhkSubStreamWriter@@", RE::VTABLE::hkSubStreamWriter);
            checked.entry(".?AVEmptyTask@hkTaskQueue@@", RE::VTABLE::hkTaskQueue__EmptyTask);
            checked.entry(".?AVhkTypeManager@@", RE::VTABLE::hkTypeManager);
            checked.entry(".?AVhkVdbCommandWriter@@", RE::VTABLE::hkVdbCommandWriter);
            checked.entry(".?AVhkXmlLexAnalyzer@@", RE::VTABLE::hkXmlLexAnalyzer);
            checked.entry(".?AVhkXmlParser@@", RE::VTABLE::hkXmlParser);
            checked.entry(".?AUNode@hkXmlParser@@", RE::VTABLE::hkXmlParser__Node);
            checked.entry(".?AVhkXmlStreamParser@@", RE::VTABLE::hkXmlStreamParser);
            checked.entry(".?AVhkXmlTagfileReader@@", RE::VTABLE::hkXmlTagfileReader);
            checked.entry(".?AVhkXmlTagfileWriter@@", RE::VTABLE::hkXmlTagfileWriter);
            checked.entry(".?AVhkbAssetLoader@@", RE::VTABLE::hkbAssetLoader);
            checked.entry(".?AVhkbBehaviorClient@@", RE::VTABLE::hkbBehaviorClient);
            checked.entry(".?AVCacheBindablesCollector@hkbBindable@@", RE::VTABLE::hkbBindable__CacheBindablesCollector);
            checked.entry(".?AVhkbBindableCollector@@", RE::VTABLE::hkbBindableCollector);
            checked.entry(".?AVhkbCharacterController@@", RE::VTABLE::hkbCharacterController);
            checked.entry(".?AVhkbClosestLocalFrameCollector@@", RE::VTABLE::hkbClosestLocalFrameCollector);
            checked.entry(".?AVhkbCondition@@", RE::VTABLE::hkbCondition);
            checked.entry(".?AVhkbExpressionCondition@@", RE::VTABLE::hkbExpressionCondition);
            checked.entry(".?AVBoundVariablesCollector@hkbNode@@", RE::VTABLE::hkbNode__BoundVariablesCollector);
            checked.entry(".?AVStoredPose@hkbPoseStoringGeneratorOutputListener@@", RE::VTABLE::hkbPoseStoringGeneratorOutputListener__StoredPose);
            checked.entry(".?AVhkbProjectAssetManager@@", RE::VTABLE::hkbProjectAssetManager);
            checked.entry(".?AVhkbScriptCondition@@", RE::VTABLE::hkbScriptCondition);
            checked.entry(".?AVEventPropertyArray@hkbStateMachine@@", RE::VTABLE::hkbStateMachine__EventPropertyArray);
            checked.entry(".?AVTransitionInfoArray@hkbStateMachine@@", RE::VTABLE::hkbStateMachine__TransitionInfoArray);
            checked.entry(".?AVhkbStringCondition@@", RE::VTABLE::hkbStringCondition);
            checked.entry(".?AVhkbWorld@@", RE::VTABLE::hkbWorld);
            checked.entry(".?AVhkbnpCharacterController@@", RE::VTABLE::hkbnpCharacterController);
            checked.entry(".?AVhkbnpCharacterProxyController@@", RE::VTABLE::hkbnpCharacterProxyController);
            checked.entry(".?AVhkbnpCharacterRigidBodyController@@", RE::VTABLE::hkbnpCharacterRigidBodyController);
            checked.entry(".?AVhkgpTriangulatorBase@@", RE::VTABLE::hkgpTriangulatorBase);
            checked.entry(".?AVhknpBSCharacterRigidBody@@", RE::VTABLE::hknpBSCharacterRigidBody);
            checked.entry(".?AVhknpBSCustomCollisionFilter@@", RE::VTABLE::hknpBSCustomCollisionFilter);
            checked.entry(".?AVhknpBSMoveLimitModifier@@", RE::VTABLE::hknpBSMoveLimitModifier);
            checked.entry(".?AVhknpBackfaceCollisionModifier@@", RE::VTABLE::hknpBackfaceCollisionModifier);
            checked.entry(".?AVhknpBreakableConstraintData@@", RE::VTABLE::hknpBreakableConstraintData);
            checked.entry(".?AVhknpBroadPhase@@", RE::VTABLE::hknpBroadPhase);
            checked.entry(".?AVhknpCharacterRigidBody@@", RE::VTABLE::hknpCharacterRigidBody);
            checked.entry(".?AVhknpCharacterRigidBodyListener@@", RE::VTABLE::hknpCharacterRigidBodyListener);
            checked.entry(".?AVhknpCharacterStateManager@@", RE::VTABLE::hknpCharacterStateManager);
            checked.entry(".?AVhknpCompressedMeshShapeCinfo@@", RE::VTABLE::hknpCompressedMeshShapeCinfo);
            checked.entry(".?AVhknpConstraintForceEventCreator@@", RE::VTABLE::hknpConstraintForceEventCreator);
            checked.entry(".?AVhknpConstraintForceExceededEventCreator@@", RE::VTABLE::hknpConstraintForceExceededEventCreator);
            checked.entry(".?AVhknpContactImpulseClippedEventCreator@@", RE::VTABLE::hknpContactImpulseClippedEventCreator);
            checked.entry(".?AVhknpContactImpulseEventCreator@@", RE::VTABLE::hknpContactImpulseEventCreator);
            checked.entry(".?AVhknpDefaultCompressedMeshShapeCinfo@@", RE::VTABLE::hknpDefaultCompressedMeshShapeCinfo);
            checked.entry(".?AVhknpDynamicSpaceSplitter@@", RE::VTABLE::hknpDynamicSpaceSplitter);
            checked.entry(".?AVhknpFixedClosestHitCollector@@", RE::VTABLE::hknpFixedClosestHitCollector);
            checked.entry(".?AVhknpFlippedGetClosestPointsQueryCollector@@", RE::VTABLE::hknpFlippedGetClosestPointsQueryCollector);
            checked.entry(".?AVhknpFlippedShapeCastQueryCollector@@", RE::VTABLE::hknpFlippedShapeCastQueryCollector);
            checked.entry(".?AVhknpGridSpaceSplitter@@", RE::VTABLE::hknpGridSpaceSplitter);
            checked.entry(".?AVhknpGunProjectile@@", RE::VTABLE::hknpGunProjectile);
            checked.entry(".?AVhknpHBPTreeVsTreeTask@@", RE::VTABLE::hknpHBPTreeVsTreeTask);
            checked.entry(".?AVhknpHBPUpdateTreeTask@@", RE::VTABLE::hknpHBPUpdateTreeTask);
            checked.entry(".?AVhknpHybridBroadPhase@@", RE::VTABLE::hknpHybridBroadPhase);
            checked.entry(".?AVhknpMalleableConstraintData@@", RE::VTABLE::hknpMalleableConstraintData);
            checked.entry(".?AVhknpManifoldEventCreator@@", RE::VTABLE::hknpManifoldEventCreator);
            checked.entry(".?AUMaskWrapper@hknpMaskedShape@@", RE::VTABLE::hknpMaskedShape__MaskWrapper);
            checked.entry(".?AVhknpMassChangerModifier@@", RE::VTABLE::hknpMassChangerModifier);
            checked.entry(".?AVhknpModifier@@", RE::VTABLE::hknpModifier);
            checked.entry(".?AVhknpMotionWeldingModifier@@", RE::VTABLE::hknpMotionWeldingModifier);
            checked.entry(".?AVhknpMultithreadedSimulation@@", RE::VTABLE::hknpMultithreadedSimulation);
            checked.entry(".?AVhknpNeighborWeldingModifier@@", RE::VTABLE::hknpNeighborWeldingModifier);
            checked.entry(".?AVhknpRestitutionModifier@@", RE::VTABLE::hknpRestitutionModifier);
            checked.entry(".?AVhknpSimulation@@", RE::VTABLE::hknpSimulation);
            checked.entry(".?AVhknpSingleCellSpaceSplitter@@", RE::VTABLE::hknpSingleCellSpaceSplitter);
            checked.entry(".?AVhknpSingleThreadedSimulation@@", RE::VTABLE::hknpSingleThreadedSimulation);
            checked.entry(".?AVhknpSoftContactModifier@@", RE::VTABLE::hknpSoftContactModifier);
            checked.entry(".?AUhknpSolverSchedulerTask@@", RE::VTABLE::hknpSolverSchedulerTask);
            checked.entry(".?AVhknpSpaceSplitter@@", RE::VTABLE::hknpSpaceSplitter);
            checked.entry(".?AVhknpSurfaceVelocityModifier@@", RE::VTABLE::hknpSurfaceVelocityModifier);
            checked.entry(".?AVhknpTriangleWeldingModifier@@", RE::VTABLE::hknpTriangleWeldingModifier);
            checked.entry(".?AVhknpTriggerModifier@@", RE::VTABLE::hknpTriggerModifier);
            checked.entry(".?AVhknpVehicleLinearCastWheelCollide@@", RE::VTABLE::hknpVehicleLinearCastWheelCollide);
            checked.entry(".?AVhknpVehicleRayCastWheelCollide@@", RE::VTABLE::hknpVehicleRayCastWheelCollide);
            checked.entry(".?AVhknpVehicleWheelCollide@@", RE::VTABLE::hknpVehicleWheelCollide);
            checked.entry(".?AVhknpWeldingModifier@@", RE::VTABLE::hknpWeldingModifier);
            checked.entry(".?AVhkpWrappedConstraintData@@", RE::VTABLE::hkpWrappedConstraintData);
            checked.entry(".?AVUserChannelInfo@hkxMesh@@", RE::VTABLE::hkxMesh__UserChannelInfo);
            checked.entry(".?AVCanPickPocketAliasChecker@nsContainerMenu@@", RE::VTABLE::nsContainerMenu__CanPickPocketAliasChecker);
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables are their class's, {} have no ID here", checked.vtables, checked.withoutId));
        }

    }

    // every vtable entry this round writes, through the running game's RTTI
    REBENCH_PROBE("R13", "size-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::VTABLE entry of the classes r13's part size declares: each ID is its class's vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });
}
