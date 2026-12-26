// Round 13 (r13), part tpl: the pending RTTI classes declared by their identity. tpl-vtable-ids checks every vtable ID the
// part writes through the running game's own RTTI. Generated from the exes.

#include <format>
#include <string>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r13_tpl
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
            checked.entry(".?AVActorTargetCheck@@", RE::VTABLE::ActorTargetCheck);
            checked.entry(".?AVQueuedReferenceAnimationTask@AnimationSystemUtils@@", RE::VTABLE::AnimationSystemUtils__QueuedReferenceAnimationTask);
            checked.entry(".?AVTESQueuedHandles@TESModelDB@@", RE::VTABLE::TESModelDB__TESQueuedHandles);
            checked.entry(".?AVTESModelAndAnimationHandles@AnimationSystemUtils@@", RE::VTABLE::AnimationSystemUtils__TESModelAndAnimationHandles);
            checked.entry(".?AUArrayArrayImplementation@@", RE::VTABLE::ArrayArrayImplementation);
            checked.entry(".?AVBGSArtObjectCloneTask@@", RE::VTABLE::BGSArtObjectCloneTask);
            checked.entry(".?AVQueuedHandles@ModelDB@BGSCombinedCellGeometryDB@@", RE::VTABLE::BGSCombinedCellGeometryDB__ModelDB__QueuedHandles);
            checked.entry(".?AVConveyorBelt@BGSConveyorBelt@@", RE::VTABLE::BGSConveyorBelt__ConveyorBelt);
            checked.entry(".?AVBGSFootstepManager@@", RE::VTABLE::BGSFootstepManager);
            checked.entry(".?AVGameWarningsSink@BGSGameWarningsHandler@@", RE::VTABLE::BGSGameWarningsHandler__GameWarningsSink);
            checked.entry(".?AVFanMotor@BGSMotorAction@@", RE::VTABLE::BGSMotorAction__FanMotor);
            checked.entry(".?AVAttachPolicy@BGSMultiTechniqueAttach@@", RE::VTABLE::BGSMultiTechniqueAttach__AttachPolicy);
            checked.entry(".?AVDetachPolicy@BGSMultiTechniqueAttach@@", RE::VTABLE::BGSMultiTechniqueAttach__DetachPolicy);
            checked.entry(".?AVBGSPackageDataBool@@", RE::VTABLE::BGSPackageDataBool);
            checked.entry(".?AVBGSPackageDataFloat@@", RE::VTABLE::BGSPackageDataFloat);
            checked.entry(".?AVBGSPackageDataInt@@", RE::VTABLE::BGSPackageDataInt);
            checked.entry(".?AVBGSPackageDataLocation@@", RE::VTABLE::BGSPackageDataLocation);
            checked.entry(".?AVBGSPackageDataObjectList@@", RE::VTABLE::BGSPackageDataObjectList);
            checked.entry(".?AVBGSPackageDataRef@@", RE::VTABLE::BGSPackageDataRef);
            checked.entry(".?AVBGSPackageDataRefOLD@@", RE::VTABLE::BGSPackageDataRefOLD);
            checked.entry(".?AVBGSPackageDataTargetSelector@@", RE::VTABLE::BGSPackageDataTargetSelector);
            checked.entry(".?AVBGSPackageDataTopic@@", RE::VTABLE::BGSPackageDataTopic);
            checked.entry(".?AVBGSProcedureActivateExecState@@", RE::VTABLE::BGSProcedureActivateExecState);
            checked.entry(".?AVBGSProcedureTreeConditionalItem@@", RE::VTABLE::BGSProcedureTreeConditionalItem);
            checked.entry(".?AVBGSProcedureTreeBranch@@", RE::VTABLE::BGSProcedureTreeBranch);
            checked.entry(".?AVBGSProcedureTreeRandom@@", RE::VTABLE::BGSProcedureTreeRandom);
            checked.entry(".?AVBGSProcedureTreeSequence@@", RE::VTABLE::BGSProcedureTreeSequence);
            checked.entry(".?AVBGSProcedureTreeStacked@@", RE::VTABLE::BGSProcedureTreeStacked);
            checked.entry(".?AVBGSQueuedGrassModelHandles@@", RE::VTABLE::BGSQueuedGrassModelHandles);
            checked.entry(".?AVBShkbVisitor@BSAnimGraphVisit@@", RE::VTABLE::BSAnimGraphVisit__BShkbVisitor);
            checked.entry(".?AVQueuedHandles@TRI@BSFaceGenDB@@", RE::VTABLE::BSFaceGenDB__TRI__QueuedHandles);
            checked.entry(".?AVJobThread@BSJobs@@", RE::VTABLE::BSJobs__JobThread);
            checked.entry(".?AVQueuedHandles@BSMaterialDB@@", RE::VTABLE::BSMaterialDB__QueuedHandles);
            checked.entry(".?AVQueuedHandles@BSModelDB@@", RE::VTABLE::BSModelDB__QueuedHandles);
            checked.entry(".?AVBSNavmeshInfoSearch@@", RE::VTABLE::BSNavmeshInfoSearch);
            checked.entry(".?AVBSNavmeshSearch@@", RE::VTABLE::BSNavmeshSearch);
            checked.entry(".?AVBSPathSmootherPOVSearch@@", RE::VTABLE::BSPathSmootherPOVSearch);
            checked.entry(".?AVBSProceduralLightningController@@", RE::VTABLE::BSProceduralLightningController);
            checked.entry(".?AVThreadCursor@SDirectory2@BSResource@@", RE::VTABLE::BSResource__SDirectory2__ThreadCursor);
            checked.entry(".?AVCsgStream@BSStaticTriShapeDB@@", RE::VTABLE::BSStaticTriShapeDB__CsgStream);
            checked.entry(".?AVQueuedHandles@BSStaticTriShapeDB@@", RE::VTABLE::BSStaticTriShapeDB__QueuedHandles);
            checked.entry(".?AVQueuedHandles@BSTextureDB@@", RE::VTABLE::BSTextureDB__QueuedHandles);
            checked.entry(".?AVQueuedHandlesWithCallback@BSTextureDB@@", RE::VTABLE::BSTextureDB__QueuedHandlesWithCallback);
            checked.entry(".?AVBSXAudio2DataSrc@@", RE::VTABLE::BSXAudio2DataSrc);
            checked.entry(".?AVQueuedHandles@BShkbHkxDB@@", RE::VTABLE::BShkbHkxDB__QueuedHandles);
            checked.entry(".?AUByteArrayImplementation@@", RE::VTABLE::ByteArrayImplementation);
            checked.entry(".?AVbhkCharacterCollisionHandler@@", RE::VTABLE::bhkCharacterCollisionHandler);
            checked.entry(".?AVCharacterCollisionHandler@@", RE::VTABLE::CharacterCollisionHandler);
            checked.entry(".?AVCombatNavmeshSearch@@", RE::VTABLE::CombatNavmeshSearch);
            checked.entry(".?AUCstringArrayImplementation@@", RE::VTABLE::CstringArrayImplementation);
            checked.entry(".?AVMainStatusHandler@EffectArchetypes@@", RE::VTABLE::EffectArchetypes__MainStatusHandler);
            checked.entry(".?AVHUDActionPointMeter@@", RE::VTABLE::HUDActionPointMeter);
            checked.entry(".?AVHUDMeterBase@@", RE::VTABLE::HUDMeterBase);
            checked.entry(".?AVHUDMeter@@", RE::VTABLE::HUDMeter);
            checked.entry(".?AVHUDActorValueMeterBase@@", RE::VTABLE::HUDActorValueMeterBase);
            checked.entry(".?AVHUDCriticalMeter@@", RE::VTABLE::HUDCriticalMeter);
            checked.entry(".?AVHUDEnemyHealthMeter@@", RE::VTABLE::HUDEnemyHealthMeter);
            checked.entry(".?AVHUDPlayerHealthMeter@@", RE::VTABLE::HUDPlayerHealthMeter);
            checked.entry(".?AVhkWin32FileSystem@@", RE::VTABLE::hkWin32FileSystem);
            checked.entry(".?AVHavokStreambufFactory@@", RE::VTABLE::HavokStreambufFactory);
            checked.entry(".?AVIAnimationGraphManagerLoadingTask@@", RE::VTABLE::IAnimationGraphManagerLoadingTask);
            checked.entry(".?AUIConvexOverlapImpl@@", RE::VTABLE::IConvexOverlapImpl);
            checked.entry(".?AVIMovementPathManagerDataTracker@@", RE::VTABLE::IMovementPathManagerDataTracker);
            checked.entry(".?AUhkNativeResource@LOCALNAMESPACE@@", RE::VTABLE::LOCALNAMESPACE__hkNativeResource);
            checked.entry(".?AVLipAudioInterface@LipSynchAnimDB@@", RE::VTABLE::LipSynchAnimDB__LipAudioInterface);
            checked.entry(".?AVMovementArbitrationAverageFloat@@", RE::VTABLE::MovementArbitrationAverageFloat);
            checked.entry(".?AVMovementArbitrationMaxWeightParameters@@", RE::VTABLE::MovementArbitrationMaxWeightParameters);
            checked.entry(".?AVMovementArbitrationMaxWeightPoint@@", RE::VTABLE::MovementArbitrationMaxWeightPoint);
            checked.entry(".?AVMovementArbitrationVectorAdd@@", RE::VTABLE::MovementArbitrationVectorAdd);
            checked.entry(".?AVIMovementAvoidanceManager@@", RE::VTABLE::IMovementAvoidanceManager);
            checked.entry(".?AVMovementAvoidanceManager@@", RE::VTABLE::MovementAvoidanceManager);
            checked.entry(".?AVNavMeshSearchFitSphere@@", RE::VTABLE::NavMeshSearchFitSphere);
            checked.entry(".?AVNavMeshSearchFlee@@", RE::VTABLE::NavMeshSearchFlee);
            checked.entry(".?AVNavMeshSearchLOS@@", RE::VTABLE::NavMeshSearchLOS);
            checked.entry(".?AUNullMovementState@@", RE::VTABLE::NullMovementState);
            checked.entry(".?AUSwitchToUnloadedSetControllerFunctor@PlayerSleepWaitMovementControllerAdapter@@",
                RE::VTABLE::PlayerSleepWaitMovementControllerAdapter__SwitchToUnloadedSetControllerFunctor);
            checked.entry(".?AUPointerArrayImplementation@@", RE::VTABLE::PointerArrayImplementation);
            checked.entry(".?AVIMovementFormIDManager@@", RE::VTABLE::IMovementFormIDManager);
            checked.entry(".?AVProcessListMovementInterface@@", RE::VTABLE::ProcessListMovementInterface);
            checked.entry(".?AURealArrayImplementation@@", RE::VTABLE::RealArrayImplementation);
            checked.entry(".?AVSimpleAnimationGraphManagerLoadingTask@@", RE::VTABLE::SimpleAnimationGraphManagerLoadingTask);
            checked.entry(".?AVREFRSyncController@TESObjectREFRSync@@", RE::VTABLE::TESObjectREFRSync__REFRSyncController);
            checked.entry(".?AVTargetEntry@@", RE::VTABLE::TargetEntry);
            checked.entry(".?AVTeleportDoorSearch@@", RE::VTABLE::TeleportDoorSearch);
            checked.entry(".?AVTrapEntry@@", RE::VTABLE::TrapEntry);
            checked.entry(".?AVTrapTargetEntry@@", RE::VTABLE::TrapTargetEntry);
            checked.entry(".?AUBuildOpenEdgeListsVisitor@Utilities@VelocityObstacle@@", RE::VTABLE::VelocityObstacle__Utilities__BuildOpenEdgeListsVisitor);
            checked.entry(".?AVMainStatusHandler@Workshop@@", RE::VTABLE::Workshop__MainStatusHandler);
            checked.entry(".?AVWorkshopReferenceEventSink@Workshop@@", RE::VTABLE::Workshop__WorkshopReferenceEventSink);
            checked.entry(".?AVZoneEntry@@", RE::VTABLE::ZoneEntry);
            checked.entry(".?AVhclAction@@", RE::VTABLE::hclAction);
            checked.entry(".?AVhclSimpleWindAction@@", RE::VTABLE::hclSimpleWindAction);
            checked.entry(".?AVhclBSClothParameterizedWindAction@@", RE::VTABLE::hclBSClothParameterizedWindAction);
            checked.entry(".?AVhkBuiltinTypeRegistry@@", RE::VTABLE::hkBuiltinTypeRegistry);
            checked.entry(".?AVhkCrc32StreamWriter@@", RE::VTABLE::hkCrc32StreamWriter);
            checked.entry(".?AVhkDebugDisplay@@", RE::VTABLE::hkDebugDisplay);
            checked.entry(".?AVhkDummySingleton@@", RE::VTABLE::hkDummySingleton);
            checked.entry(".?AVhkFileSystem@@", RE::VTABLE::hkFileSystem);
            checked.entry(".?AVhkReferencedObjectLock@@", RE::VTABLE::hkReferencedObjectLock);
            checked.entry(".?AVhkTypeInfoRegistry@@", RE::VTABLE::hkTypeInfoRegistry);
            checked.entry(".?AVhkUuidPseudoRandomGenerator@@", RE::VTABLE::hkUuidPseudoRandomGenerator);
            checked.entry(".?AVhkVersionPatchManager@@", RE::VTABLE::hkVersionPatchManager);
            checked.entry(".?AVhkcdConvexCellsTree2D@@", RE::VTABLE::hkcdConvexCellsTree2D);
            checked.entry(".?AVhkcdConvexCellsTree3D@@", RE::VTABLE::hkcdConvexCellsTree3D);
            checked.entry(".?AUArrayMgr@hkcdPlanarSolid@@", RE::VTABLE::hkcdPlanarSolid__ArrayMgr);
            checked.entry(".?AVVPolygonCollectionBase@hkcdVertexGeometry@@", RE::VTABLE::hkcdVertexGeometry__VPolygonCollectionBase);
            checked.entry(".?AVhkgpIndexedMesh@@", RE::VTABLE::hkgpIndexedMesh);
            checked.entry(".?AVhkgpMesh@@", RE::VTABLE::hkgpMesh);
            checked.entry(".?AVIConvexOverlap@hkgpMesh@@", RE::VTABLE::hkgpMesh__IConvexOverlap);
            checked.entry(".?AVIConvexShape@IConvexOverlap@hkgpMesh@@", RE::VTABLE::hkgpMesh__IConvexOverlap__IConvexShape);
            checked.entry(".?AVhknpGlobals@@", RE::VTABLE::hknpGlobals);
            checked.entry(".?AVhknpGroupCollisionFilter@@", RE::VTABLE::hknpGroupCollisionFilter);
            checked.entry(".?AVNewInventoryMenuItemLoadTask@nsInventory3DManager@@", RE::VTABLE::nsInventory3DManager__NewInventoryMenuItemLoadTask);
            checked.entry(".?AVNewInventoryMenuItemMaterialSwapMaterialLoadTask@nsInventory3DManager@@",
                RE::VTABLE::nsInventory3DManager__NewInventoryMenuItemMaterialSwapMaterialLoadTask);
            checked.entry(".?AVNewInventoryMenuItemMaterialSwapTextureLoadTask@nsInventory3DManager@@",
                RE::VTABLE::nsInventory3DManager__NewInventoryMenuItemMaterialSwapTextureLoadTask);
            checked.entry(".?AVActionPolicy@BGSMultiTechniqueAttach@@", RE::VTABLE::BGSMultiTechniqueAttach__ActionPolicy);
            checked.entry(".?AVTask@BSTaskJobber@@", RE::VTABLE::BSTaskJobber__Task);
            checked.entry(".?AVSingleDirectionalHitIndicator@FlashDirectionalHitIndicators@@", RE::VTABLE::FlashDirectionalHitIndicators__SingleDirectionalHitIndicator);
            checked.entry(".?AVSingleExplosiveIndicator@FlashExplosiveIndicators@@", RE::VTABLE::FlashExplosiveIndicators__SingleExplosiveIndicator);
            checked.entry(".?AVAddObjectListener@hkPackfileWriter@@", RE::VTABLE::hkPackfileWriter__AddObjectListener);
            checked.entry(".?AVCache@hkPlatformObjectWriter@@", RE::VTABLE::hkPlatformObjectWriter__Cache);
            checked.entry(".?AVClassWrapper@hkVersionPatchManager@@", RE::VTABLE::hkVersionPatchManager__ClassWrapper);
            checked.entry(".?AUNode@hkXmlParser@@", RE::VTABLE::hkXmlParser__Node);
            checked.entry(".?AUCharacters@hkXmlParser@@", RE::VTABLE::hkXmlParser__Characters);
            checked.entry(".?AUEndElement@hkXmlParser@@", RE::VTABLE::hkXmlParser__EndElement);
            checked.entry(".?AUStartElement@hkXmlParser@@", RE::VTABLE::hkXmlParser__StartElement);
            checked.entry(".?AVMagicItemFindKeywordFunctor@@", RE::VTABLE::MagicItemFindKeywordFunctor);
            checked.entry(".?AVBSProceduralLightningTasklet@@", RE::VTABLE::BSProceduralLightningTasklet);
            checked.entry(".?AVObstacleTaskData@@", RE::VTABLE::ObstacleTaskData);
            checked.entry(".?AVBGSMultiTechniqueAttach@@", RE::VTABLE::BGSMultiTechniqueAttach);
            checked.entry(".?AVBSTaskJobber@@", RE::VTABLE::BSTaskJobber);
            checked.entry(".?AVFlashDirectionalHitIndicators@@", RE::VTABLE::FlashDirectionalHitIndicators);
            checked.entry(".?AVFlashExplosiveIndicators@@", RE::VTABLE::FlashExplosiveIndicators);
            checked.entry(".?AVhkPackfileWriter@@", RE::VTABLE::hkPackfileWriter);
            checked.entry(".?AVhkPlatformObjectWriter@@", RE::VTABLE::hkPlatformObjectWriter);
            checked.entry(".?AVhkXmlParser@@", RE::VTABLE::hkXmlParser);
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables are their class's, {} have no ID here", checked.vtables, checked.withoutId));
        }

    }

    // every vtable entry this round writes, through the running game's RTTI
    REBENCH_PROBE("R13", "tpl-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::VTABLE entry of the classes r13's part tpl declares: each ID is its class's vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });
}
