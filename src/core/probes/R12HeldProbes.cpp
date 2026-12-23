// Round 12 (R12), held part cls_sd: the classes whose sizes rest on the sized-delete rule (FOR_INTEGRATOR 1). Goes in
// with that part only.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <format>
#include <string>

#include "REL/Guarded.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

// Windows.h (through CommonUtils.h) defines near and far as empty macros: NiFrustum has members of those names.
#undef near
#undef far

// ---- part cls_sd
namespace re_bench::probe::r12_cls_sd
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
            checked.entry(".?AVAnimationStreamLoadGame@@", RE::VTABLE::AnimationStreamLoadGame);
            checked.entry(".?AVAnimationStreamSaveGame@@", RE::VTABLE::AnimationStreamSaveGame);
            checked.entry(".?AVBGSAIWorldLocation@@", RE::VTABLE::BGSAIWorldLocation);
            checked.entry(".?AVBGSAIWorldLocationInteriorCell@@", RE::VTABLE::BGSAIWorldLocationInteriorCell);
            checked.entry(".?AVBGSAIWorldLocationPointRadius@@", RE::VTABLE::BGSAIWorldLocationPointRadius);
            checked.entry(".?AVBGSAIWorldLocationPrimitive@@", RE::VTABLE::BGSAIWorldLocationPrimitive);
            checked.entry(".?AVBGSAIWorldLocationRefRadius@@", RE::VTABLE::BGSAIWorldLocationRefRadius);
            checked.entry(".?AUAttachTechniquesFunctor@BGSAttachTechniquesUtil@@", RE::VTABLE::BGSAttachTechniquesUtil__AttachTechniquesFunctor);
            checked.entry(".?AUDetachTechniquesFunctor@BGSAttachTechniquesUtil@@", RE::VTABLE::BGSAttachTechniquesUtil__DetachTechniquesFunctor);
            checked.entry(".?AVMask@Template@BGSCharacterTint@@", RE::VTABLE::BGSCharacterTint__Template__Mask);
            checked.entry(".?AVTextureSet@Template@BGSCharacterTint@@", RE::VTABLE::BGSCharacterTint__Template__TextureSet);
            checked.entry(".?AVBGSFootIkRaycastInterfaceDB@@", RE::VTABLE::BGSFootIkRaycastInterfaceDB);
            checked.entry(".?AVBGSGamebryoSequenceGeneratorHolderSingleton@@", RE::VTABLE::BGSGamebryoSequenceGeneratorHolderSingleton);
            checked.entry(".?AVBGSHavokGeometryAttach@@", RE::VTABLE::BGSHavokGeometryAttach);
            checked.entry(".?AVActionPolicy@BGSHavokGeometryAttach@@", RE::VTABLE::BGSHavokGeometryAttach__ActionPolicy);
            checked.entry(".?AVAttachPolicy@BGSHavokGeometryAttach@@", RE::VTABLE::BGSHavokGeometryAttach__AttachPolicy);
            checked.entry(".?AVDetachPolicy@BGSHavokGeometryAttach@@", RE::VTABLE::BGSHavokGeometryAttach__DetachPolicy);
            checked.entry(".?AVBGSMusicPaletteTrack@@", RE::VTABLE::BGSMusicPaletteTrack);
            checked.entry(".?AVBGSMusicSilenceTrack@@", RE::VTABLE::BGSMusicSilenceTrack);
            checked.entry(".?AVBGSMusicTrack@@", RE::VTABLE::BGSMusicTrack);
            checked.entry(".?AVBGSNamedNodeAttach@@", RE::VTABLE::BGSNamedNodeAttach);
            checked.entry(".?AVActionPolicy@BGSNamedNodeAttach@@", RE::VTABLE::BGSNamedNodeAttach__ActionPolicy);
            checked.entry(".?AVAttachPolicy@BGSNamedNodeAttach@@", RE::VTABLE::BGSNamedNodeAttach__AttachPolicy);
            checked.entry(".?AVDetachPolicy@BGSNamedNodeAttach@@", RE::VTABLE::BGSNamedNodeAttach__DetachPolicy);
            checked.entry(".?AVBGSParticleArrayAttach@@", RE::VTABLE::BGSParticleArrayAttach);
            checked.entry(".?AVClearEmitterPolicy@BGSParticleArrayAttach@@", RE::VTABLE::BGSParticleArrayAttach__ClearEmitterPolicy);
            checked.entry(".?AVCollectEmitterPolicy@BGSParticleArrayAttach@@", RE::VTABLE::BGSParticleArrayAttach__CollectEmitterPolicy);
            checked.entry(".?AVEmitterPolicy@BGSParticleArrayAttach@@", RE::VTABLE::BGSParticleArrayAttach__EmitterPolicy);
            checked.entry(".?AVBGSPlayerMusicChanger@@", RE::VTABLE::BGSPlayerMusicChanger);
            checked.entry(".?AVBGSProcedureAcquire@@", RE::VTABLE::BGSProcedureAcquire);
            checked.entry(".?AVBGSProcedureAcquireExecState@@", RE::VTABLE::BGSProcedureAcquireExecState);
            checked.entry(".?AVBGSProcedureActivate@@", RE::VTABLE::BGSProcedureActivate);
            checked.entry(".?AVBGSProcedureBase@@", RE::VTABLE::BGSProcedureBase);
            checked.entry(".?AVBGSProcedureDialogue@@", RE::VTABLE::BGSProcedureDialogue);
            checked.entry(".?AVBGSProcedureDialogueActivate@@", RE::VTABLE::BGSProcedureDialogueActivate);
            checked.entry(".?AVBGSProcedureDialogueActivateExecState@@", RE::VTABLE::BGSProcedureDialogueActivateExecState);
            checked.entry(".?AVBGSProcedureDialogueExecState@@", RE::VTABLE::BGSProcedureDialogueExecState);
            checked.entry(".?AVBGSProcedureDone@@", RE::VTABLE::BGSProcedureDone);
            checked.entry(".?AVBGSProcedureDoneExecState@@", RE::VTABLE::BGSProcedureDoneExecState);
            checked.entry(".?AVBGSProcedureEat@@", RE::VTABLE::BGSProcedureEat);
            checked.entry(".?AVBGSProcedureEatExecState@@", RE::VTABLE::BGSProcedureEatExecState);
            checked.entry(".?AVBGSProcedureEscort@@", RE::VTABLE::BGSProcedureEscort);
            checked.entry(".?AVBGSProcedureEscortExecState@@", RE::VTABLE::BGSProcedureEscortExecState);
            checked.entry(".?AVBGSProcedureFind@@", RE::VTABLE::BGSProcedureFind);
            checked.entry(".?AVBGSProcedureFindExecState@@", RE::VTABLE::BGSProcedureFindExecState);
            checked.entry(".?AVBGSProcedureFlee@@", RE::VTABLE::BGSProcedureFlee);
            checked.entry(".?AVBGSProcedureFleeExecState@@", RE::VTABLE::BGSProcedureFleeExecState);
            checked.entry(".?AVBGSProcedureFlightGrab@@", RE::VTABLE::BGSProcedureFlightGrab);
            checked.entry(".?AVBGSProcedureFlightGrabExecState@@", RE::VTABLE::BGSProcedureFlightGrabExecState);
            checked.entry(".?AVBGSProcedureFollow@@", RE::VTABLE::BGSProcedureFollow);
            checked.entry(".?AVBGSProcedureFollowExecState@@", RE::VTABLE::BGSProcedureFollowExecState);
            checked.entry(".?AVBGSProcedureFollowTo@@", RE::VTABLE::BGSProcedureFollowTo);
            checked.entry(".?AVBGSProcedureForceGreet@@", RE::VTABLE::BGSProcedureForceGreet);
            checked.entry(".?AVBGSProcedureGuard@@", RE::VTABLE::BGSProcedureGuard);
            checked.entry(".?AVBGSProcedureGuardArea@@", RE::VTABLE::BGSProcedureGuardArea);
            checked.entry(".?AVBGSProcedureHeadtrack@@", RE::VTABLE::BGSProcedureHeadtrack);
            checked.entry(".?AVBGSProcedureHeadtrackExecState@@", RE::VTABLE::BGSProcedureHeadtrackExecState);
            checked.entry(".?AVBGSProcedureHoldPosition@@", RE::VTABLE::BGSProcedureHoldPosition);
            checked.entry(".?AVBGSProcedureHoldPositionExecState@@", RE::VTABLE::BGSProcedureHoldPositionExecState);
            checked.entry(".?AVBGSProcedureHover@@", RE::VTABLE::BGSProcedureHover);
            checked.entry(".?AVBGSProcedureHoverExecState@@", RE::VTABLE::BGSProcedureHoverExecState);
            checked.entry(".?AVBGSProcedureKeepAnEyeOn@@", RE::VTABLE::BGSProcedureKeepAnEyeOn);
            checked.entry(".?AVBGSProcedureKeepAnEyeOnExecState@@", RE::VTABLE::BGSProcedureKeepAnEyeOnExecState);
            checked.entry(".?AVBGSProcedureLock@@", RE::VTABLE::BGSProcedureLock);
            checked.entry(".?AVBGSProcedureOrbit@@", RE::VTABLE::BGSProcedureOrbit);
            checked.entry(".?AVBGSProcedureOrbitExecState@@", RE::VTABLE::BGSProcedureOrbitExecState);
            checked.entry(".?AVBGSProcedurePatrol@@", RE::VTABLE::BGSProcedurePatrol);
            checked.entry(".?AVBGSProcedurePatrolExecState@@", RE::VTABLE::BGSProcedurePatrolExecState);
            checked.entry(".?AVBGSProcedurePlayIdle@@", RE::VTABLE::BGSProcedurePlayIdle);
            checked.entry(".?AVBGSProcedurePlayIdleExecState@@", RE::VTABLE::BGSProcedurePlayIdleExecState);
            checked.entry(".?AVBGSProcedurePursue@@", RE::VTABLE::BGSProcedurePursue);
            checked.entry(".?AVBGSProcedureRange@@", RE::VTABLE::BGSProcedureRange);
            checked.entry(".?AVBGSProcedureRangeExecState@@", RE::VTABLE::BGSProcedureRangeExecState);
            checked.entry(".?AVBGSProcedureSandbox@@", RE::VTABLE::BGSProcedureSandbox);
            checked.entry(".?AVBGSProcedureSandboxExecState@@", RE::VTABLE::BGSProcedureSandboxExecState);
            checked.entry(".?AVBGSProcedureSay@@", RE::VTABLE::BGSProcedureSay);
            checked.entry(".?AVBGSProcedureSayExecState@@", RE::VTABLE::BGSProcedureSayExecState);
            checked.entry(".?AVBGSProcedureSit@@", RE::VTABLE::BGSProcedureSit);
            checked.entry(".?AVBGSProcedureSitSleepExecState@@", RE::VTABLE::BGSProcedureSitSleepExecState);
            checked.entry(".?AVBGSProcedureSleep@@", RE::VTABLE::BGSProcedureSleep);
            checked.entry(".?AVBGSProcedureStayAway@@", RE::VTABLE::BGSProcedureStayAway);
            checked.entry(".?AVBGSProcedureStayAwayExecState@@", RE::VTABLE::BGSProcedureStayAwayExecState);
            checked.entry(".?AVBGSProcedureTravel@@", RE::VTABLE::BGSProcedureTravel);
            checked.entry(".?AVBGSProcedureTravelExecState@@", RE::VTABLE::BGSProcedureTravelExecState);
            checked.entry(".?AVBGSProcedureTreeOneChildExecState@@", RE::VTABLE::BGSProcedureTreeOneChildExecState);
            checked.entry(".?AVBGSProcedureTreeRandomExecState@@", RE::VTABLE::BGSProcedureTreeRandomExecState);
            checked.entry(".?AVBGSProcedureTreeSequenceExecState@@", RE::VTABLE::BGSProcedureTreeSequenceExecState);
            checked.entry(".?AVBGSProcedureTreeSimultaneousExecState@@", RE::VTABLE::BGSProcedureTreeSimultaneousExecState);
            checked.entry(".?AVBGSProcedureTreeStackedExecState@@", RE::VTABLE::BGSProcedureTreeStackedExecState);
            checked.entry(".?AVBGSProcedureUnlock@@", RE::VTABLE::BGSProcedureUnlock);
            checked.entry(".?AVBGSProcedureUseIdleMarker@@", RE::VTABLE::BGSProcedureUseIdleMarker);
            checked.entry(".?AVBGSProcedureUseMagic@@", RE::VTABLE::BGSProcedureUseMagic);
            checked.entry(".?AVBGSProcedureUseWeapon@@", RE::VTABLE::BGSProcedureUseWeapon);
            checked.entry(".?AVBGSProcedureUseWeaponExecState@@", RE::VTABLE::BGSProcedureUseWeaponExecState);
            checked.entry(".?AVBGSProcedureWait@@", RE::VTABLE::BGSProcedureWait);
            checked.entry(".?AVBGSProcedureWaitExecState@@", RE::VTABLE::BGSProcedureWaitExecState);
            checked.entry(".?AVBGSProcedureWander@@", RE::VTABLE::BGSProcedureWander);
            checked.entry(".?AVBGSProcedureWanderExecState@@", RE::VTABLE::BGSProcedureWanderExecState);
            checked.entry(".?AVBGSVisitProceduresCheckGuardWarnTarget@@", RE::VTABLE::BGSVisitProceduresCheckGuardWarnTarget);
            checked.entry(".?AVBGSVisitProceduresInitActorAnimPose@@", RE::VTABLE::BGSVisitProceduresInitActorAnimPose);
            checked.entry(".?AVBGSVisitProceduresInitActorLocation@@", RE::VTABLE::BGSVisitProceduresInitActorLocation);
            checked.entry(".?AVBGSVisitProceduresProcess@@", RE::VTABLE::BGSVisitProceduresProcess);
            checked.entry(".?AVBGSWaterUpdateI@BGSWaterCollisionManager@@", RE::VTABLE::BGSWaterCollisionManager__BGSWaterUpdateI);
            checked.entry(".?AVBGShkMatFadeController@@", RE::VTABLE::BGShkMatFadeController);
            checked.entry(".?AVBGShkPhonemeController@@", RE::VTABLE::BGShkPhonemeController);
            checked.entry(".?AVBSAlignBoneModifierInterface@@", RE::VTABLE::BSAlignBoneModifierInterface);
            checked.entry(".?AVBSAttachRefController@@", RE::VTABLE::BSAttachRefController);
            checked.entry(".?AVBSAttachTechnique@BSAttachTechniques@@", RE::VTABLE::BSAttachTechniques__BSAttachTechnique);
            checked.entry(".?AVBSBoxConstructor@@", RE::VTABLE::BSBoxConstructor);
            checked.entry(".?AVBSCapsuleConstructor@@", RE::VTABLE::BSCapsuleConstructor);
            checked.entry(".?AVBSCircleConstructor@@", RE::VTABLE::BSCircleConstructor);
            checked.entry(".?AVBSCloneReserver@@", RE::VTABLE::BSCloneReserver);
            checked.entry(".?AVBSCounterStorage@@", RE::VTABLE::BSCounterStorage);
            checked.entry(".?AVBSCylinderConstructor@@", RE::VTABLE::BSCylinderConstructor);
            checked.entry(".?AVBSDirectAtModifierInterface@@", RE::VTABLE::BSDirectAtModifierInterface);
            checked.entry(".?AVBSDiskConstructor@@", RE::VTABLE::BSDiskConstructor);
            checked.entry(".?AVBSFlatQuadConstructor@@", RE::VTABLE::BSFlatQuadConstructor);
            checked.entry(".?AVBSLimbIKModifierUtility@@", RE::VTABLE::BSLimbIKModifierUtility);
            checked.entry(".?AVBSLookAtModifierInterface@@", RE::VTABLE::BSLookAtModifierInterface);
            checked.entry(".?AVBSNullImplAudio@@", RE::VTABLE::BSNullImplAudio);
            checked.entry(".?AVBSOrientedBoxConstructor@@", RE::VTABLE::BSOrientedBoxConstructor);
            checked.entry(".?AVBSPSysArrayEmitter@@", RE::VTABLE::BSPSysArrayEmitter);
            checked.entry(".?AVBSPassByTargetTriggerModifierInterface@@", RE::VTABLE::BSPassByTargetTriggerModifierInterface);
            checked.entry(".?AVBSPathingLOSGridCell@@", RE::VTABLE::BSPathingLOSGridCell);
            checked.entry(".?AVBSRagdollContactListenerModifierInterface@@", RE::VTABLE::BSRagdollContactListenerModifierInterface);
            checked.entry(".?AVBSRingConstructor@@", RE::VTABLE::BSRingConstructor);
            checked.entry(".?AVBSShapeConstructor@@", RE::VTABLE::BSShapeConstructor);
            checked.entry(".?AVBSStateMachineCallbackSingleton@@", RE::VTABLE::BSStateMachineCallbackSingleton);
            checked.entry(".?AVBSStream@@", RE::VTABLE::BSStream);
            checked.entry(".?AVBSSubBehaviorGraphSingletonData@@", RE::VTABLE::BSSubBehaviorGraphSingletonData);
            checked.entry(".?AVBSSubBehaviorGraphSingletonDataAddToDeferredDeleterTask@@", RE::VTABLE::BSSubBehaviorGraphSingletonDataAddToDeferredDeleterTask);
            checked.entry(".?AVBSVMLoadTask@@", RE::VTABLE::BSVMLoadTask);
            checked.entry(".?AVBShkFloatController@@", RE::VTABLE::BShkFloatController);
            checked.entry(".?AVBShkNonTransformController@@", RE::VTABLE::BShkNonTransformController);
            checked.entry(".?AVBShkVisibilityController@@", RE::VTABLE::BShkVisibilityController);
            checked.entry(".?AVGraphInspectionFunctor@BShkbUtils@@", RE::VTABLE::BShkbUtils__GraphInspectionFunctor);
            checked.entry(".?AVSearchAllStateMachineChildrenFunctor@BShkbUtils@@", RE::VTABLE::BShkbUtils__SearchAllStateMachineChildrenFunctor);
            checked.entry(".?AVBSiStateTaggingListenerSingleton@@", RE::VTABLE::BSiStateTaggingListenerSingleton);
            checked.entry(".?AVCharacterCollisionMessagePlayerAdapter@@", RE::VTABLE::CharacterCollisionMessagePlayerAdapter);
            checked.entry(".?AUCheckGoalReachedFunctor@@", RE::VTABLE::CheckGoalReachedFunctor);
            checked.entry(".?AVCheckHardcoreFastTravelCommand@@", RE::VTABLE::CheckHardcoreFastTravelCommand);
            checked.entry(".?AUCheckParameterReachedFunctor@@", RE::VTABLE::CheckParameterReachedFunctor);
            checked.entry(".?AUCheckStoppedMovingFunctor@@", RE::VTABLE::CheckStoppedMovingFunctor);
            checked.entry(".?AVCombatThreat@@", RE::VTABLE::CombatThreat);
            checked.entry(".?AVCombatThreatExplosion@@", RE::VTABLE::CombatThreatExplosion);
            checked.entry(".?AVCombatThreatLOF@@", RE::VTABLE::CombatThreatLOF);
            checked.entry(".?AVCombatThreatMelee@@", RE::VTABLE::CombatThreatMelee);
            checked.entry(".?AVCombatThreatProjectile@@", RE::VTABLE::CombatThreatProjectile);
            checked.entry(".?AVStore@CompactingStore@@", RE::VTABLE::CompactingStore__Store);
            checked.entry(".?AVDoorObstacleAdapter@@", RE::VTABLE::DoorObstacleAdapter);
            checked.entry(".?AVDropItemCommand@@", RE::VTABLE::DropItemCommand);
            checked.entry(".?AVExtraCellWaterEnvMap@@", RE::VTABLE::ExtraCellWaterEnvMap);
            checked.entry(".?AVExtraEditorRef3DData@@", RE::VTABLE::ExtraEditorRef3DData);
            checked.entry(".?AVExtraFurnitureEntryData@@", RE::VTABLE::ExtraFurnitureEntryData);
            checked.entry(".?AVExtraRoomRefData@@", RE::VTABLE::ExtraRoomRefData);
            checked.entry(".?AUGroundPathPathingNodeGenerator@@", RE::VTABLE::GroundPathPathingNodeGenerator);
            checked.entry(".?AVGuardPackageData@@", RE::VTABLE::GuardPackageData);
            checked.entry(".?AVHUDDirectionalHitIndicatorDataModel@@", RE::VTABLE::HUDDirectionalHitIndicatorDataModel);
            checked.entry(".?AVHUDFloatingQuestMarkers@@", RE::VTABLE::HUDFloatingQuestMarkers);
            checked.entry(".?AVQuestMarker@HUDFloatingQuestMarkers@@", RE::VTABLE::HUDFloatingQuestMarkers__QuestMarker);
            checked.entry(".?AVIAITarget@@", RE::VTABLE::IAITarget);
            checked.entry(".?AVIAIWorldLocation@@", RE::VTABLE::IAIWorldLocation);
            checked.entry(".?AUICheckEndReachedFunctorMapper@@", RE::VTABLE::ICheckEndReachedFunctorMapper);
            checked.entry(".?AVIMemoryManagerFile@@", RE::VTABLE::IMemoryManagerFile);
            checked.entry(".?AUIMovementControllerNPCFunctor@@", RE::VTABLE::IMovementControllerNPCFunctor);
            checked.entry(".?AVIMovementQueryFlight@@", RE::VTABLE::IMovementQueryFlight);
            checked.entry(".?AUINavmeshSearchFilterSet@@", RE::VTABLE::INavmeshSearchFilterSet);
            checked.entry(".?AUIPathFollowerAction@@", RE::VTABLE::IPathFollowerAction);
            checked.entry(".?AUIPathSmootherRayCast@@", RE::VTABLE::IPathSmootherRayCast);
            checked.entry(".?AUIPathingNodeGenerator@@", RE::VTABLE::IPathingNodeGenerator);
            checked.entry(".?AVIProcedure@@", RE::VTABLE::IProcedure);
            checked.entry(".?AVIProcedureTreeExecState@@", RE::VTABLE::IProcedureTreeExecState);
            checked.entry(".?AVIProcedureTreeItem@@", RE::VTABLE::IProcedureTreeItem);
            checked.entry(".?AUISelectIdleFilter@@", RE::VTABLE::ISelectIdleFilter);
            checked.entry(".?AVInitActionI@@", RE::VTABLE::InitActionI);
            checked.entry(".?AVInteractionCombatDataCollectFunctor@@", RE::VTABLE::InteractionCombatDataCollectFunctor);
            checked.entry(".?AVLoadStorageWrapper@@", RE::VTABLE::LoadStorageWrapper);
            checked.entry(".?AVExitConfirmCallback@LooksMenuUtils@@", RE::VTABLE::LooksMenuUtils__ExitConfirmCallback);
            checked.entry(".?AUPostCreationCallback@MagicCaster@@", RE::VTABLE::MagicCaster__PostCreationCallback);
            checked.entry(".?AVMemoryManagerFile@@", RE::VTABLE::MemoryManagerFile);
            checked.entry(".?AVMovementAgentActorAvoider@@", RE::VTABLE::MovementAgentActorAvoider);
            checked.entry(".?AVMovementAgentActorState@@", RE::VTABLE::MovementAgentActorState);
            checked.entry(".?AVMovementAgentPathFollowerFlight@@", RE::VTABLE::MovementAgentPathFollowerFlight);
            checked.entry(".?AVMovementAgentPathFollowerStandard@@", RE::VTABLE::MovementAgentPathFollowerStandard);
            checked.entry(".?AVMovementAgentPathFollowerVirtual@@", RE::VTABLE::MovementAgentPathFollowerVirtual);
            checked.entry(".?AVMovementAvoidBoxEventAdapter@@", RE::VTABLE::MovementAvoidBoxEventAdapter);
            checked.entry(".?AVMovementMessageActivateDoor@@", RE::VTABLE::MovementMessageActivateDoor);
            checked.entry(".?AVMovementMessageJump@@", RE::VTABLE::MovementMessageJump);
            checked.entry(".?AUSelectClosestIdleToMovementSelectionData@MovementSelectIdleUtils@@", RE::VTABLE::MovementSelectIdleUtils__SelectClosestIdleToMovementSelectionData);
            checked.entry(".?AVNiBoxSphereIntersector@@", RE::VTABLE::NiBoxSphereIntersector);
            checked.entry(".?AVNiCapsuleCapsuleIntersector@@", RE::VTABLE::NiCapsuleCapsuleIntersector);
            checked.entry(".?AVNiCapsuleSphereIntersector@@", RE::VTABLE::NiCapsuleSphereIntersector);
            checked.entry(".?AVNiCapsuleTriIntersector@@", RE::VTABLE::NiCapsuleTriIntersector);
            checked.entry(".?AVNiGeometryData@@", RE::VTABLE::NiGeometryData);
            checked.entry(".?AVNiPSysBoxEmitter@@", RE::VTABLE::NiPSysBoxEmitter);
            checked.entry(".?AVNiPSysCylinderEmitter@@", RE::VTABLE::NiPSysCylinderEmitter);
            checked.entry(".?AVNiPSysEmitter@@", RE::VTABLE::NiPSysEmitter);
            checked.entry(".?AVNiPSysMeshEmitter@@", RE::VTABLE::NiPSysMeshEmitter);
            checked.entry(".?AVNiPSysSphereEmitter@@", RE::VTABLE::NiPSysSphereEmitter);
            checked.entry(".?AVNiPSysVolumeEmitter@@", RE::VTABLE::NiPSysVolumeEmitter);
            checked.entry(".?AVNiSphereTriIntersector@@", RE::VTABLE::NiSphereTriIntersector);
            checked.entry(".?AVNiTextKeyMatch@@", RE::VTABLE::NiTextKeyMatch);
            checked.entry(".?AVObjectListItem@@", RE::VTABLE::ObjectListItem);
            checked.entry(".?AVPackageCreator@@", RE::VTABLE::PackageCreator);
            checked.entry(".?AVPathFollowerStateFollowPathToParameter@@", RE::VTABLE::PathFollowerStateFollowPathToParameter);
            checked.entry(".?AVPathFollowerStateKeepLastDirection@@", RE::VTABLE::PathFollowerStateKeepLastDirection);
            checked.entry(".?AVPathFollowerStatePlayIdle@@", RE::VTABLE::PathFollowerStatePlayIdle);
            checked.entry(".?AVPathFollowerStateShortcut@@", RE::VTABLE::PathFollowerStateShortcut);
            checked.entry(".?AVPathManagerPositionPlayerAdapter@@", RE::VTABLE::PathManagerPositionPlayerAdapter);
            checked.entry(".?AVPathingCoverLocation@@", RE::VTABLE::PathingCoverLocation);
            checked.entry(".?AVPathingNumericIDVisitor@@", RE::VTABLE::PathingNumericIDVisitor);
            checked.entry(".?AVPlayerRegionState@@", RE::VTABLE::PlayerRegionState);
            checked.entry(".?AVPlayerSleepWaitMovementControllerAdapter@@", RE::VTABLE::PlayerSleepWaitMovementControllerAdapter);
            checked.entry(".?AVQueuedPromoteLargeReferencesTask@@", RE::VTABLE::QueuedPromoteLargeReferencesTask);
            checked.entry(".?AVSaveStorageWrapper@@", RE::VTABLE::SaveStorageWrapper);
            checked.entry(".?AVFadeCallback@ScopeMenuUtil@@", RE::VTABLE::ScopeMenuUtil__FadeCallback);
            checked.entry(".?AVSetCustomMapMarkerCommand@@", RE::VTABLE::SetCustomMapMarkerCommand);
            checked.entry(".?AVSetQuickkeyCommand@@", RE::VTABLE::SetQuickkeyCommand);
            checked.entry(".?AVSortInventoryCommand@@", RE::VTABLE::SortInventoryCommand);
            checked.entry(".?AVSynchronizedAnimationSingleton@@", RE::VTABLE::SynchronizedAnimationSingleton);
            checked.entry(".?AVTESAmbushPackageData@@", RE::VTABLE::TESAmbushPackageData);
            checked.entry(".?AVTESAttackDamageForm@@", RE::VTABLE::TESAttackDamageForm);
            checked.entry(".?AUPSGRegistrationListener@TESDataHandler@@", RE::VTABLE::TESDataHandler__PSGRegistrationListener);
            checked.entry(".?AVTESEatPackageData@@", RE::VTABLE::TESEatPackageData);
            checked.entry(".?AUIDecalRefFunctor@TESObjectCELL@@", RE::VTABLE::TESObjectCELL__IDecalRefFunctor);
            checked.entry(".?AVTESUseItemPackageData@@", RE::VTABLE::TESUseItemPackageData);
            checked.entry(".?AVToggleComponentFavoriteCommand@@", RE::VTABLE::ToggleComponentFavoriteCommand);
            checked.entry(".?AVToggleQuestActiveStatusCommand@@", RE::VTABLE::ToggleQuestActiveStatusCommand);
            checked.entry(".?AVToggleRadioStationCommand@@", RE::VTABLE::ToggleRadioStationCommand);
            checked.entry(".?AVUseItemCommand@@", RE::VTABLE::UseItemCommand);
            checked.entry(".?AUWaterPathRayValidator@@", RE::VTABLE::WaterPathRayValidator);
            checked.entry(".?AVWeaponEnchantmentController@@", RE::VTABLE::WeaponEnchantmentController);
            checked.entry(".?AVbhkBipedOrientationController@@", RE::VTABLE::bhkBipedOrientationController);
            checked.entry(".?AVbhkCharacterRigidBody@@", RE::VTABLE::bhkCharacterRigidBody);
            checked.entry(".?AVbhkICharOrientationController@@", RE::VTABLE::bhkICharOrientationController);
            checked.entry(".?AVbhkQuadOrientationController@@", RE::VTABLE::bhkQuadOrientationController);
            checked.entry(".?AVhclWorldListener@@", RE::VTABLE::hclWorldListener);
            checked.entry(".?AVhkDebugDisplayHandler@@", RE::VTABLE::hkDebugDisplayHandler);
            checked.entry(".?AVhkDebugDisplayProcess@@", RE::VTABLE::hkDebugDisplayProcess);
            checked.entry(".?AVhkServerDebugDisplayHandler@@", RE::VTABLE::hkServerDebugDisplayHandler);
            checked.entry(".?AVCancelTradeInProgressCallback@nsBarterMenu@@", RE::VTABLE::nsBarterMenu__CancelTradeInProgressCallback);
            checked.entry(".?AVConfirmTradeCallback@nsBarterMenu@@", RE::VTABLE::nsBarterMenu__ConfirmTradeCallback);
            checked.entry(".?AVVendorCapsTooLowCallback@nsBarterMenu@@", RE::VTABLE::nsBarterMenu__VendorCapsTooLowCallback);
            checked.entry(".?AVLevelUpPromptRequest@nsLevelUpMenu@@", RE::VTABLE::nsLevelUpMenu__LevelUpPromptRequest);
            checked.entry(".?AUDLCChanged_ConfirmResetCallback@nsMainMenu@@", RE::VTABLE::nsMainMenu__DLCChanged_ConfirmResetCallback);
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables are their class's, {} have no ID here", checked.vtables, checked.withoutId));
        }

    }

    // every vtable entry the draft writes, through the running game's RTTI
    REBENCH_PROBE("R12", "cls-sd-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::VTABLE entry of the classes r12's part cls_sd declares: each ID is its class's vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });
}
