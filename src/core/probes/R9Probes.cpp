// Round 9 (R9) of the beyond-libxse items: the discovery items the ranking left out, by area
// (c_main, c_havok, extra, actor, control, papyrus, items, scene, files, havokfn). Each area keeps its helpers in its own namespace.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include "RE/Bethesda/MenuControls.h"
#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

// Windows.h (through CommonUtils.h) defines near and far as empty macros: NiFrustum has members of those names.
#undef near
#undef far

// ---- area c_main
namespace re_bench::probe::r9_c_main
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
            checked.entry(".?AUCameraZoomHandler@@", RE::VTABLE::CameraZoomHandler);
            checked.entry(".?AUClickHandler@@", RE::VTABLE::ClickHandler);
            checked.entry(".?AVTerminalRunResultsCallback@@", RE::VTABLE::TerminalRunResultsCallback);
            checked.entry(".?AVActivateChoiceListener@@", RE::VTABLE::ActivateChoiceListener);
            checked.entry(".?AVCompanionListener@@", RE::VTABLE::CompanionListener);
            checked.entry(".?AVDefaultMessageBoxCallback@@", RE::VTABLE::DefaultMessageBoxCallback);
            checked.entry(".?AVBSQueuedResourceCollectionBase@@", RE::VTABLE::BSQueuedResourceCollectionBase);
            checked.entry(".?AVMemoryFileStream@BSResource@@", RE::VTABLE::BSResource__MemoryFileStream);
            checked.entry(".?AVDebugText@@", RE::VTABLE::DebugText);
            checked.entry(".?AVIAnimationStreamRead@@", RE::VTABLE::IAnimationStreamRead);
            checked.entry(".?AVIAnimationStreamWrite@@", RE::VTABLE::IAnimationStreamWrite);
            checked.entry(".?AVPendingActorHeadData@AIProcess@@", RE::VTABLE::AIProcess__PendingActorHeadData);
            checked.entry(".?AVBSFaceGenPendingHeadData@@", RE::VTABLE::BSFaceGenPendingHeadData);
            checked.entry(".?AVIPackageData@@", RE::VTABLE::IPackageData);
            checked.entry(".?AVQueuedHead@@", RE::VTABLE::QueuedHead);
            checked.entry(".?AVLooseFileLocation@BSResource@@", RE::VTABLE::BSResource__LooseFileLocation);
            checked.entry(".?AVBridgeI@Property@BGSMod@@", RE::VTABLE::BGSMod__Property__BridgeI);
            checked.entry(".?AVNiBoundingVolume@@", RE::VTABLE::NiBoundingVolume);
            checked.entry(".?AVNiBoxBV@@", RE::VTABLE::NiBoxBV);
            checked.entry(".?AVNiCapsuleBV@@", RE::VTABLE::NiCapsuleBV);
            checked.entry(".?AVNiHalfSpaceBV@@", RE::VTABLE::NiHalfSpaceBV);
            checked.entry(".?AVNiSphereBV@@", RE::VTABLE::NiSphereBV);
            checked.entry(".?AVNiUnionBV@@", RE::VTABLE::NiUnionBV);
            checked.entry(".?AVDiveBombPathController@@", RE::VTABLE::DiveBombPathController);
            checked.entry(".?AVBSNiAllocator@@", RE::VTABLE::BSNiAllocator);
            checked.entry(".?AVNiAllocator@@", RE::VTABLE::NiAllocator);
            checked.entry(".?AVNiStandardAllocator@@", RE::VTABLE::NiStandardAllocator);
            checked.entry(".?AVAttachDistant3DTask@@", RE::VTABLE::AttachDistant3DTask);
            checked.entry(".?AVIGCQueue@@", RE::VTABLE::IGCQueue);
            checked.entry(".?AVDetectionCollector@@", RE::VTABLE::DetectionCollector);
            checked.entry(".?AVTESCustomPackageData@@", RE::VTABLE::TESCustomPackageData);
            checked.entry(".?AVTESDialoguePackageData@@", RE::VTABLE::TESDialoguePackageData);
            checked.entry(".?AVTESEscortPackageData@@", RE::VTABLE::TESEscortPackageData);
            checked.entry(".?AVTESFollowPackageData@@", RE::VTABLE::TESFollowPackageData);
            checked.entry(".?AVTESPatrolPackageData@@", RE::VTABLE::TESPatrolPackageData);
            checked.entry(".?AVTESUseWeaponPackageData@@", RE::VTABLE::TESUseWeaponPackageData);
            checked.entry(".?AVDetectionChecker@DisguiseEffect@@", RE::VTABLE::DisguiseEffect__DetectionChecker);
            checked.entry(".?AVNiIntersector@@", RE::VTABLE::NiIntersector);
            checked.entry(".?AVNiOBBLeaf@@", RE::VTABLE::NiOBBLeaf);
            checked.entry(".?AVNiOBBNode@@", RE::VTABLE::NiOBBNode);
            checked.entry(".?AVIBehaviorGraphSymbolSwapSingleton@@", RE::VTABLE::IBehaviorGraphSymbolSwapSingleton);
            checked.entry(".?AVIEventCallbackFactory@REFREventCallbacks@@", RE::VTABLE::REFREventCallbacks__IEventCallbackFactory);
            checked.entry(".?AVBGSPackageDataLocationWrapper@@", RE::VTABLE::BGSPackageDataLocationWrapper);
            checked.entry(".?AVIProfileCallQuery@Internal@GameScript@@", RE::VTABLE::GameScript__Internal__IProfileCallQuery);
            checked.entry(".?AVIPackageDataAIWorldLocationHandle@@", RE::VTABLE::IPackageDataAIWorldLocationHandle);
            checked.entry(".?AVNullMovementSelectIdleResult@@", RE::VTABLE::NullMovementSelectIdleResult);
            checked.entry(".?AVBSILimbIKModifierSingleton@@", RE::VTABLE::BSILimbIKModifierSingleton);
            checked.entry(".?AVBSIPassByTargetTriggerModifierSingleton@@", RE::VTABLE::BSIPassByTargetTriggerModifierSingleton);
            checked.entry(".?AVBSSocket@@", RE::VTABLE::BSSocket);
            checked.entry(".?AUICheckEndReachedFunctor@@", RE::VTABLE::ICheckEndReachedFunctor);
            checked.entry(".?AVIPathBuilderTracker@@", RE::VTABLE::IPathBuilderTracker);
            checked.entry(".?AVInstructionFunctor@PackedInstructionStream@ByteCode@BSScript@@", RE::VTABLE::BSScript__ByteCode__PackedInstructionStream__InstructionFunctor);
            checked.entry(".?AVDelayFunctorFactory@GameScript@@", RE::VTABLE::GameScript__DelayFunctorFactory);
            checked.entry(".?AVIPackageDataTypeCheck@@", RE::VTABLE::IPackageDataTypeCheck);
            checked.entry(".?AUIEnumVisitor@MovementLargeDelta@@", RE::VTABLE::MovementLargeDelta__IEnumVisitor);
            checked.entry(".?AVComponent@AimModel@@", RE::VTABLE::AimModel__Component);
            checked.entry(".?AVAnimationStanceDataSingletonDBData@@", RE::VTABLE::AnimationStanceDataSingletonDBData);
            checked.entry(".?AVBSIDirectAtModifierSingleton@@", RE::VTABLE::BSIDirectAtModifierSingleton);
            checked.entry(".?AVBSILookAtModifierSingleton@@", RE::VTABLE::BSILookAtModifierSingleton);
            checked.entry(".?AVCCallbackBase@@", RE::VTABLE::CCallbackBase);
            checked.entry(".?AVIBehaviorGraphSwapSingleton@@", RE::VTABLE::IBehaviorGraphSwapSingleton);
            checked.entry(".?AVIStateMachineCallbackSingleton@@", RE::VTABLE::IStateMachineCallbackSingleton);
            checked.entry(".?AUITrianglePathSplitter@@", RE::VTABLE::ITrianglePathSplitter);
            checked.entry(".?AVIiStateTaggingListenerSingleton@@", RE::VTABLE::IiStateTaggingListenerSingleton);
            checked.entry(".?AVIntSeenData@@", RE::VTABLE::IntSeenData);
            checked.entry(".?AVSeenData@@", RE::VTABLE::SeenData);
            checked.entry(".?AVSubgraphAndOffsetDBData@@", RE::VTABLE::SubgraphAndOffsetDBData);
            checked.entry(".?AVBSFaceGenModel@@", RE::VTABLE::BSFaceGenModel);
            checked.entry(".?AVArchiveFoundStreamCB@BSResource@@", RE::VTABLE::BSResource__ArchiveFoundStreamCB);
            checked.entry(".?AVLocationTraverser@BSResource@@", RE::VTABLE::BSResource__LocationTraverser);
            checked.entry(".?AUIFindBoundObjectFunctor@BSScript@@", RE::VTABLE::BSScript__IFindBoundObjectFunctor);
            checked.entry(".?AVITypeLinkedCallback@BSScript@@", RE::VTABLE::BSScript__ITypeLinkedCallback);
            checked.entry(".?AVBSTableCurve@@", RE::VTABLE::BSTableCurve);
            checked.entry(".?AVBSTaskletManagerCallback@@", RE::VTABLE::BSTaskletManagerCallback);
            checked.entry(".?AVDetectionState@@", RE::VTABLE::DetectionState);
            checked.entry(".?AVIFactoryVisitor@IFormFactory@@", RE::VTABLE::IFormFactory__IFactoryVisitor);
            checked.entry(".?AVIMovementControllerDataTracker@@", RE::VTABLE::IMovementControllerDataTracker);
            checked.entry(".?AUINodeVisitor@IMovementQueryPathFollowing@@", RE::VTABLE::IMovementQueryPathFollowing__INodeVisitor);
            checked.entry(".?AVIVisitProcedures@@", RE::VTABLE::IVisitProcedures);
            checked.entry(".?AVGetActorsFilter@ProcessLists@@", RE::VTABLE::ProcessLists__GetActorsFilter);
            checked.entry(".?AVBSCompanionIListener@@", RE::VTABLE::BSCompanionIListener);
            checked.entry(".?AVBSIAlignBoneModifierSingleton@@", RE::VTABLE::BSIAlignBoneModifierSingleton);
            checked.entry(".?AVIPathBuilderFactoryBase@@", RE::VTABLE::IPathBuilderFactoryBase);
            checked.entry(".?AVIStringForwarder@@", RE::VTABLE::IStringForwarder);
            checked.entry(".?AVISynchronizedAnimationSingleton@@", RE::VTABLE::ISynchronizedAnimationSingleton);
            checked.entry(".?AVITempEffectFactory@@", RE::VTABLE::ITempEffectFactory);
            checked.entry(".?AVMobIterOperator@@", RE::VTABLE::MobIterOperator);
            checked.entry(".?AUIPackageVisitor@PackageList@@", RE::VTABLE::PackageList__IPackageVisitor);
            checked.entry(".?AVBSLimbIKModifierCastInfo@@", RE::VTABLE::BSLimbIKModifierCastInfo);
            checked.entry(".?AVBSLimbIKModifierUtilityCastInfo@@", RE::VTABLE::BSLimbIKModifierUtilityCastInfo);
            checked.entry(".?AVIForEachDynamicIdleInDir@@", RE::VTABLE::IForEachDynamicIdleInDir);
            checked.entry(".?AVIRaceSubGraphDataFunctor@@", RE::VTABLE::IRaceSubGraphDataFunctor);
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables are their class's, {} have no ID here", checked.vtables, checked.withoutId));
        }

        /**
         * One of MenuControls' handlers: its vtable is the class's VTABLE entry and its RTTI names the class.
         */
        std::string checkHandler(const void* handler, const std::string_view decorated, const std::uintptr_t vtable)
        {
            if (!handler) {
                return std::format("{}: MenuControls has none", decorated);
            }
            const auto name = re::rttiName(handler);
            const auto own = REL::guarded_read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(handler));
            if (!name || name->decorated != decorated) {
                return std::format("{}: the object's RTTI names {}", decorated, name ? name->decorated : "nothing");
            }
            if (!own || *own != vtable) {
                return std::format("{}: its vtable is not VTABLE[0]", decorated);
            }
            return {};
        }

        Step checkMenuHandlers(Context& ctx)
        {
            const auto* controls = RE::MenuControls::GetSingleton();
            if (!controls) {
                return Step::fail("no MenuControls");
            }
            for (const auto& problem : { checkHandler(controls->clickHandler, ".?AUClickHandler@@", RE::VTABLE::ClickHandler[0].address()),
                     checkHandler(controls->cameraZoomHandler, ".?AUCameraZoomHandler@@", RE::VTABLE::CameraZoomHandler[0].address()) }) {
                if (!problem.empty()) {
                    return Step::fail(problem);
                }
            }
            ctx.note("handlers", "ClickHandler, CameraZoomHandler");
            return Step::pass("MenuControls' click and camera zoom handlers are ClickHandler and CameraZoomHandler by RTTI and vtable");
        }
    }

    // every vtable entry this round writes, through the running game's RTTI
    REBENCH_PROBE("R9", "c_main-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::VTABLE entry of the classes r9's c_main declares: each ID is its class's vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });

    // MenuControls' handlers are objects of the classes this round declares
    REBENCH_PROBE("R9", "c_main-menu-handlers", Safety::Safe,
        {
            .kind = Kind::Read,
            .description = "MenuControls' clickHandler and cameraZoomHandler are ClickHandler and CameraZoomHandler: RTTI names them and their vtable is the class's VTABLE entry",
        },
        [](Context& ctx) -> Step {
            return checkMenuHandlers(ctx);
        });
}

// ---- area c_havok
namespace re_bench::probe::r9_c_havok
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
            int descriptors = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * Each ID of one entry is a vtable of the class `decorated` names, the first for the part at 0, the
             * others in order. An ID of 0 (no Address Library ID on this runtime) is counted, not resolved.
             */
            /**
             * An RTTI entry's address is the type descriptor of the class `decorated` names (its name at +0x10).
             */
            void rtti(const std::string_view decorated, const std::uintptr_t a_address)
            {
                if (!problem.empty()) {
                    return;
                }
                const auto* name = a_address ? reinterpret_cast<const char*>(a_address + 0x10) : nullptr;
                if (!name || std::string_view(name) != decorated) {
                    problem = std::format("RTTI {}: the entry's type descriptor is {}", decorated, name ? name : "none");
                } else {
                    ++descriptors;
                }
            }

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
            checked.entry(".?AVBSDoorHavokController@@", RE::VTABLE::BSDoorHavokController);
            checked.entry(".?AVBSPSysHavokUpdateModifier@@", RE::VTABLE::BSPSysHavokUpdateModifier);
            checked.entry(".?AVBSBehaviorGraphExtraData@@", RE::VTABLE::BSBehaviorGraphExtraData);
            checked.entry(".?AVbhkRagdollSystem@@", RE::VTABLE::bhkRagdollSystem);
            checked.entry(".?AVhkbExtrapolatingTransitionEffect@@", RE::VTABLE::hkbExtrapolatingTransitionEffect);
            checked.entry(".?AVhkbHoldFromBlendingTransitionEffect@@", RE::VTABLE::hkbHoldFromBlendingTransitionEffect);
            checked.entry(".?AVhkbGeneratorTransitionEffect@@", RE::VTABLE::hkbGeneratorTransitionEffect);
            checked.entry(".?AVhkbManualSelectorTransitionEffect@@", RE::VTABLE::hkbManualSelectorTransitionEffect);
            checked.entry(".?AVhkbParametricMotionGenerator@@", RE::VTABLE::hkbParametricMotionGenerator);
            checked.entry(".?AVhkbProceduralBlenderGenerator@@", RE::VTABLE::hkbProceduralBlenderGenerator);
            checked.entry(".?AVhknpHeightFieldShape@@", RE::VTABLE::hknpHeightFieldShape);
            checked.entry(".?AVhknpCompressedHeightFieldShape@@", RE::VTABLE::hknpCompressedHeightFieldShape);
            checked.entry(".?AVhknpMaskedShape@@", RE::VTABLE::hknpMaskedShape);
            checked.entry(".?AVhknpStaticCompoundShapeInternals@@", RE::VTABLE::hknpStaticCompoundShapeInternals);
            checked.entry(".?AVBSBehaviorGraphSwapGenerator@@", RE::VTABLE::BSBehaviorGraphSwapGenerator);
            checked.entry(".?AVBSCyclicBlendTransitionGenerator@@", RE::VTABLE::BSCyclicBlendTransitionGenerator);
            checked.entry(".?AVBSOffsetAnimationGenerator@@", RE::VTABLE::BSOffsetAnimationGenerator);
            checked.entry(".?AVBSiStateTaggingGenerator@@", RE::VTABLE::BSiStateTaggingGenerator);
            checked.entry(".?AVhkbAnimatedSkeletonGenerator@@", RE::VTABLE::hkbAnimatedSkeletonGenerator);
            checked.entry(".?AVhkbBlenderGenerator@@", RE::VTABLE::hkbBlenderGenerator);
            checked.entry(".?AVhkbCustomTestGenerator@@", RE::VTABLE::hkbCustomTestGenerator);
            checked.entry(".?AUhkbCustomTestGeneratorAnnotatedTypes@@", RE::VTABLE::hkbCustomTestGeneratorAnnotatedTypes);
            checked.entry(".?AUhkbCustomTestGeneratorBoneTypes@@", RE::VTABLE::hkbCustomTestGeneratorBoneTypes);
            checked.entry(".?AUhkbCustomTestGeneratorComplexTypes@@", RE::VTABLE::hkbCustomTestGeneratorComplexTypes);
            checked.entry(".?AUhkbCustomTestGeneratorHiddenTypes@@", RE::VTABLE::hkbCustomTestGeneratorHiddenTypes);
            checked.entry(".?AUhkbCustomTestGeneratorNestedTypes@@", RE::VTABLE::hkbCustomTestGeneratorNestedTypes);
            checked.entry(".?AUhkbCustomTestGeneratorNestedTypesBase@@", RE::VTABLE::hkbCustomTestGeneratorNestedTypesBase);
            checked.entry(".?AUhkbCustomTestGeneratorSimpleTypes@@", RE::VTABLE::hkbCustomTestGeneratorSimpleTypes);
            checked.entry(".?AVhkbDockingGenerator@@", RE::VTABLE::hkbDockingGenerator);
            checked.entry(".?AVhkbLayerGenerator@@", RE::VTABLE::hkbLayerGenerator);
            checked.entry(".?AVhkbManualSelectorGenerator@@", RE::VTABLE::hkbManualSelectorGenerator);
            checked.entry(".?AVhkbModifierGenerator@@", RE::VTABLE::hkbModifierGenerator);
            checked.entry(".?AVhkbNullPhysicsInterface@@", RE::VTABLE::hkbNullPhysicsInterface);
            checked.entry(".?AVhkbPinBonesGenerator@@", RE::VTABLE::hkbPinBonesGenerator);
            checked.entry(".?AVhkbPoseMatchingGenerator@@", RE::VTABLE::hkbPoseMatchingGenerator);
            checked.entry(".?AVhkbRadialSelectorGenerator@@", RE::VTABLE::hkbRadialSelectorGenerator);
            checked.entry(".?AVhkbReferencePoseGenerator@@", RE::VTABLE::hkbReferencePoseGenerator);
            checked.entry(".?AVhkbScriptGenerator@@", RE::VTABLE::hkbScriptGenerator);
            checked.entry(".?AVhkbStateMachine@@", RE::VTABLE::hkbStateMachine);
            checked.entry(".?AVhknpDummyShape@@", RE::VTABLE::hknpDummyShape);
            checked.entry(".?AVhknpExternMeshShape@@", RE::VTABLE::hknpExternMeshShape);
            checked.entry(".?AVhknpLodShape@@", RE::VTABLE::hknpLodShape);
            checked.entry(".?AVhkbModifier@@", RE::VTABLE::hkbModifier);
            checked.entry(".?AVBSComputeAddBoneAnimModifier@@", RE::VTABLE::BSComputeAddBoneAnimModifier);
            checked.entry(".?AVBSDecomposeVectorModifier@@", RE::VTABLE::BSDecomposeVectorModifier);
            checked.entry(".?AVBSDirectAtModifier@@", RE::VTABLE::BSDirectAtModifier);
            checked.entry(".?AVBSDistTriggerModifier@@", RE::VTABLE::BSDistTriggerModifier);
            checked.entry(".?AVBSEventEveryNEventsModifier@@", RE::VTABLE::BSEventEveryNEventsModifier);
            checked.entry(".?AVBSEventOnDeactivateModifier@@", RE::VTABLE::BSEventOnDeactivateModifier);
            checked.entry(".?AVBSEventOnFalseToTrueModifier@@", RE::VTABLE::BSEventOnFalseToTrueModifier);
            checked.entry(".?AVBSGetTimeStepModifier@@", RE::VTABLE::BSGetTimeStepModifier);
            checked.entry(".?AVBSIStateManagerModifier@@", RE::VTABLE::BSIStateManagerModifier);
            checked.entry(".?AVBSInterpValueModifier@@", RE::VTABLE::BSInterpValueModifier);
            checked.entry(".?AVBSIsActiveModifier@@", RE::VTABLE::BSIsActiveModifier);
            checked.entry(".?AVBSLookAtModifier@@", RE::VTABLE::BSLookAtModifier);
            checked.entry(".?AVBSModifyOnceModifier@@", RE::VTABLE::BSModifyOnceModifier);
            checked.entry(".?AVBSPassByTargetTriggerModifier@@", RE::VTABLE::BSPassByTargetTriggerModifier);
            checked.entry(".?AVBSRagdollContactListenerModifier@@", RE::VTABLE::BSRagdollContactListenerModifier);
            checked.entry(".?AVBSSpeedSamplerModifier@@", RE::VTABLE::BSSpeedSamplerModifier);
            checked.entry(".?AVBSTimerModifier@@", RE::VTABLE::BSTimerModifier);
            checked.entry(".?AVBSTweenerModifier@@", RE::VTABLE::BSTweenerModifier);
            checked.entry(".?AVhkbAlignBoneModifier@@", RE::VTABLE::hkbAlignBoneModifier);
            checked.entry(".?AVhkbAttachmentModifier@@", RE::VTABLE::hkbAttachmentModifier);
            checked.entry(".?AVhkbAttributeModifier@@", RE::VTABLE::hkbAttributeModifier);
            checked.entry(".?AVhkbCharacterControllerModifier@@", RE::VTABLE::hkbCharacterControllerModifier);
            checked.entry(".?AVhkbCombineTransformsModifier@@", RE::VTABLE::hkbCombineTransformsModifier);
            checked.entry(".?AVhkbComputeDirectionModifier@@", RE::VTABLE::hkbComputeDirectionModifier);
            checked.entry(".?AVhkbComputeRotationFromAxisAngleModifier@@", RE::VTABLE::hkbComputeRotationFromAxisAngleModifier);
            checked.entry(".?AVhkbComputeRotationToTargetModifier@@", RE::VTABLE::hkbComputeRotationToTargetModifier);
            checked.entry(".?AVhkbComputeWorldFromModelModifier@@", RE::VTABLE::hkbComputeWorldFromModelModifier);
            checked.entry(".?AVhkbDampingModifier@@", RE::VTABLE::hkbDampingModifier);
            checked.entry(".?AVhkbDelayedModifier@@", RE::VTABLE::hkbDelayedModifier);
            checked.entry(".?AVhkbDetectCloseToGroundModifier@@", RE::VTABLE::hkbDetectCloseToGroundModifier);
            checked.entry(".?AVhkbEvaluateExpressionModifier@@", RE::VTABLE::hkbEvaluateExpressionModifier);
            checked.entry(".?AVhkbEvaluateHandleModifier@@", RE::VTABLE::hkbEvaluateHandleModifier);
            checked.entry(".?AVhkbEventDrivenModifier@@", RE::VTABLE::hkbEventDrivenModifier);
            checked.entry(".?AVhkbEventsFromRangeModifier@@", RE::VTABLE::hkbEventsFromRangeModifier);
            checked.entry(".?AVhkbExtractRagdollPoseModifier@@", RE::VTABLE::hkbExtractRagdollPoseModifier);
            checked.entry(".?AVhkbFootIkControlsModifier@@", RE::VTABLE::hkbFootIkControlsModifier);
            checked.entry(".?AVhkbFootIkModifier@@", RE::VTABLE::hkbFootIkModifier);
            checked.entry(".?AVhkbGetHandleOnBoneModifier@@", RE::VTABLE::hkbGetHandleOnBoneModifier);
            checked.entry(".?AVhkbGetUpModifier@@", RE::VTABLE::hkbGetUpModifier);
            checked.entry(".?AVhkbGetWorldFromModelModifier@@", RE::VTABLE::hkbGetWorldFromModelModifier);
            checked.entry(".?AVhkbGravityModifier@@", RE::VTABLE::hkbGravityModifier);
            checked.entry(".?AVhkbHandIkControlsModifier@@", RE::VTABLE::hkbHandIkControlsModifier);
            checked.entry(".?AVhkbHandIkModifier@@", RE::VTABLE::hkbHandIkModifier);
            checked.entry(".?AVhkbJigglerModifier@@", RE::VTABLE::hkbJigglerModifier);
            checked.entry(".?AVhkbKeyframeBonesModifier@@", RE::VTABLE::hkbKeyframeBonesModifier);
            checked.entry(".?AVhkbLookAtModifier@@", RE::VTABLE::hkbLookAtModifier);
            checked.entry(".?AVhkbMirrorModifier@@", RE::VTABLE::hkbMirrorModifier);
            checked.entry(".?AVhkbModifierList@@", RE::VTABLE::hkbModifierList);
            checked.entry(".?AVhkbModifierWrapper@@", RE::VTABLE::hkbModifierWrapper);
            checked.entry(".?AVhkbMoveBoneAttachmentModifier@@", RE::VTABLE::hkbMoveBoneAttachmentModifier);
            checked.entry(".?AVhkbMoveCharacterModifier@@", RE::VTABLE::hkbMoveCharacterModifier);
            checked.entry(".?AVhkbPoweredRagdollControlsModifier@@", RE::VTABLE::hkbPoweredRagdollControlsModifier);
            checked.entry(".?AVhkbRigidBodyRagdollControlsModifier@@", RE::VTABLE::hkbRigidBodyRagdollControlsModifier);
            checked.entry(".?AVhkbRotateCharacterModifier@@", RE::VTABLE::hkbRotateCharacterModifier);
            checked.entry(".?AVhkbSenseHandleModifier@@", RE::VTABLE::hkbSenseHandleModifier);
            checked.entry(".?AVhkbSequence@@", RE::VTABLE::hkbSequence);
            checked.entry(".?AVhkbSetWorldFromModelModifier@@", RE::VTABLE::hkbSetWorldFromModelModifier);
            checked.entry(".?AVhkbStateDependentModifier@@", RE::VTABLE::hkbStateDependentModifier);
            checked.entry(".?AVhkbTimerModifier@@", RE::VTABLE::hkbTimerModifier);
            checked.entry(".?AVhkbTransformVectorModifier@@", RE::VTABLE::hkbTransformVectorModifier);
            checked.entry(".?AVhkbTwistModifier@@", RE::VTABLE::hkbTwistModifier);
            checked.entry(".?AVhkpCogWheelConstraintData@@", RE::VTABLE::hkpCogWheelConstraintData);
            checked.entry(".?AVhkpDeformableFixedConstraintData@@", RE::VTABLE::hkpDeformableFixedConstraintData);
            checked.entry(".?AVhkpHingeLimitsData@@", RE::VTABLE::hkpHingeLimitsData);
            checked.entry(".?AVhkpLinearClearanceConstraintData@@", RE::VTABLE::hkpLinearClearanceConstraintData);
            checked.entry(".?AVhkpPointToPathConstraintData@@", RE::VTABLE::hkpPointToPathConstraintData);
            checked.entry(".?AVhkpPointToPlaneConstraintData@@", RE::VTABLE::hkpPointToPlaneConstraintData);
            checked.entry(".?AVhkpPulleyConstraintData@@", RE::VTABLE::hkpPulleyConstraintData);
            checked.entry(".?AVhkpRackAndPinionConstraintData@@", RE::VTABLE::hkpRackAndPinionConstraintData);
            checked.entry(".?AVhkpRagdollLimitsData@@", RE::VTABLE::hkpRagdollLimitsData);
            checked.entry(".?AVhkpRotationalConstraintData@@", RE::VTABLE::hkpRotationalConstraintData);
            checked.entry(".?AVhkpWheelConstraintData@@", RE::VTABLE::hkpWheelConstraintData);
            checked.entry(".?AVhkpWheelFrictionConstraintData@@", RE::VTABLE::hkpWheelFrictionConstraintData);
            checked.entry(".?AVhkbnpSerializedRagdollInterface@@", RE::VTABLE::hkbnpSerializedRagdollInterface);
            checked.entry(".?AVhkaLosslessCompressedAnimation@@", RE::VTABLE::hkaLosslessCompressedAnimation);
            checked.entry(".?AVhkaPredictiveCompressedAnimation@@", RE::VTABLE::hkaPredictiveCompressedAnimation);
            checked.entry(".?AVhkaReferencePoseAnimation@@", RE::VTABLE::hkaReferencePoseAnimation);
            checked.entry(".?AVhkMemoryMeshTexture@@", RE::VTABLE::hkMemoryMeshTexture);
            checked.entry(".?AVhkMeshTexture@@", RE::VTABLE::hkMeshTexture);
            checked.entry(".?AVhknpConstraintSolver@@", RE::VTABLE::hknpConstraintSolver);
            checked.entry(".?AVhknpContactConstraintSolver@@", RE::VTABLE::hknpContactConstraintSolver);
            checked.entry(".?AVhknpMxContactSolver@@", RE::VTABLE::hknpMxContactSolver);
            checked.entry(".?AVhkaAnimationControl@@", RE::VTABLE::hkaAnimationControl);
            checked.entry(".?AVhkaDefaultAnimationControl@@", RE::VTABLE::hkaDefaultAnimationControl);
            checked.entry(".?AVhkSimpleLocalFrame@@", RE::VTABLE::hkSimpleLocalFrame);
            checked.entry(".?AVhkMemoryMeshVertexBuffer@@", RE::VTABLE::hkMemoryMeshVertexBuffer);
            checked.entry(".?AVhkMemoryResourceHandle@@", RE::VTABLE::hkMemoryResourceHandle);
            checked.entry(".?AVhkMeshVertexBuffer@@", RE::VTABLE::hkMeshVertexBuffer);
            checked.entry(".?AVhkMultipleVertexBuffer@@", RE::VTABLE::hkMultipleVertexBuffer);
            checked.entry(".?AVhkResourceHandle@@", RE::VTABLE::hkResourceHandle);
            checked.entry(".?AVhkpLinearParametricCurve@@", RE::VTABLE::hkpLinearParametricCurve);
            checked.entry(".?AVhkpParametricCurve@@", RE::VTABLE::hkpParametricCurve);
            checked.entry(".?AVhkSocket@@", RE::VTABLE::hkSocket);
            checked.entry(".?AVhkBsdSocket@@", RE::VTABLE::hkBsdSocket);
            checked.entry(".?AVProjectDBData@BShkbHkxDB@@", RE::VTABLE::BShkbHkxDB__ProjectDBData);
            checked.entry(".?AVbhkThreadPool@@", RE::VTABLE::bhkThreadPool);
            checked.entry(".?AVhkThreadPool@@", RE::VTABLE::hkThreadPool);
            checked.entry(".?AVhknpProjectileGun@@", RE::VTABLE::hknpProjectileGun);
            checked.entry(".?AVhkMemoryTrackStreamWriter@@", RE::VTABLE::hkMemoryTrackStreamWriter);
            checked.entry(".?AVHavokFileStreambufWriter@@", RE::VTABLE::HavokFileStreambufWriter);
            checked.entry(".?AVhkBufferedStreamReader@@", RE::VTABLE::hkBufferedStreamReader);
            checked.entry(".?AVhkBufferedStreamWriter@@", RE::VTABLE::hkBufferedStreamWriter);
            checked.entry(".?AVhkStdioStreamReader@@", RE::VTABLE::hkStdioStreamReader);
            checked.entry(".?AVhkWin32StreamWriter@@", RE::VTABLE::hkWin32StreamWriter);
            checked.entry(".?AVbhkCharacterState@@", RE::VTABLE::bhkCharacterState);
            checked.entry(".?AVbhkCharacterStateClimbing@@", RE::VTABLE::bhkCharacterStateClimbing);
            checked.entry(".?AVbhkCharacterStateFloating@@", RE::VTABLE::bhkCharacterStateFloating);
            checked.entry(".?AVbhkCharacterStateFlying@@", RE::VTABLE::bhkCharacterStateFlying);
            checked.entry(".?AVbhkCharacterStateInAir@@", RE::VTABLE::bhkCharacterStateInAir);
            checked.entry(".?AVbhkCharacterStateJumping@@", RE::VTABLE::bhkCharacterStateJumping);
            checked.entry(".?AVbhkCharacterStateOnGround@@", RE::VTABLE::bhkCharacterStateOnGround);
            checked.entry(".?AVbhkCharacterStateSwimming@@", RE::VTABLE::bhkCharacterStateSwimming);
            checked.entry(".?AVhclBuffer@@", RE::VTABLE::hclBuffer);
            checked.entry(".?AVhclScratchBuffer@@", RE::VTABLE::hclScratchBuffer);
            checked.entry(".?AVhclShadowBuffer@@", RE::VTABLE::hclShadowBuffer);
            checked.entry(".?AVhclStaticShadowBuffer@@", RE::VTABLE::hclStaticShadowBuffer);
            checked.entry(".?AVhkResource@@", RE::VTABLE::hkResource);
            checked.entry(".?AVhkObjectResource@@", RE::VTABLE::hkObjectResource);
            checked.entry(".?AVhknpBallGun@@", RE::VTABLE::hknpBallGun);
            checked.entry(".?AVhknpFirstPersonGun@@", RE::VTABLE::hknpFirstPersonGun);
            checked.entry(".?AVhknpSafeEaseConstraintsAction@@", RE::VTABLE::hknpSafeEaseConstraintsAction);
            checked.entry(".?AVhknpVehicleDefaultTransmission@@", RE::VTABLE::hknpVehicleDefaultTransmission);
            checked.entry(".?AVhkMemoryMeshShape@@", RE::VTABLE::hkMemoryMeshShape);
            checked.entry(".?AVhkMemoryTrackStreamReader@@", RE::VTABLE::hkMemoryTrackStreamReader);
            checked.entry(".?AVhkMeshShape@@", RE::VTABLE::hkMeshShape);
            checked.entry(".?AVhkPackfileData@@", RE::VTABLE::hkPackfileData);
            checked.entry(".?AVhkReplayStreamReader@@", RE::VTABLE::hkReplayStreamReader);
            checked.entry(".?AVhkSkinBinding@@", RE::VTABLE::hkSkinBinding);
            checked.entry(".?AVhkSkinnedRefMeshShape@@", RE::VTABLE::hkSkinnedRefMeshShape);
            checked.entry(".?AVhkaAngularReferenceFrame@@", RE::VTABLE::hkaAngularReferenceFrame);
            checked.entry(".?AVhkaDirectionalReferenceFrame@@", RE::VTABLE::hkaDirectionalReferenceFrame);
            checked.entry(".?AVhkaParameterizedReferenceFrame@@", RE::VTABLE::hkaParameterizedReferenceFrame);
            checked.entry(".?AVhknpDisableCollisionFilter@@", RE::VTABLE::hknpDisableCollisionFilter);
            checked.entry(".?AVhknpVehicleDefaultAnalogDriverInput@@", RE::VTABLE::hknpVehicleDefaultAnalogDriverInput);
            checked.entry(".?AVBSiStateTaggingStateListener@@", RE::VTABLE::BSiStateTaggingStateListener);
            checked.entry(".?AVhkbStateListener@@", RE::VTABLE::hkbStateListener);
            checked.entry(".?AVhknpDefaultExternMeshShapeGeometry@@", RE::VTABLE::hknpDefaultExternMeshShapeGeometry);
            checked.entry(".?AVhknpExternMeshShapeGeometry@@", RE::VTABLE::hknpExternMeshShapeGeometry);
            checked.entry(".?AVhclCapsuleShape@@", RE::VTABLE::hclCapsuleShape);
            checked.entry(".?AVhclConvexGeometryShape@@", RE::VTABLE::hclConvexGeometryShape);
            checked.entry(".?AVhclConvexHeightFieldShape@@", RE::VTABLE::hclConvexHeightFieldShape);
            checked.entry(".?AVhclConvexPlanesShape@@", RE::VTABLE::hclConvexPlanesShape);
            checked.entry(".?AVhclPlaneShape@@", RE::VTABLE::hclPlaneShape);
            checked.entry(".?AVhclPointContactPlanesShape@@", RE::VTABLE::hclPointContactPlanesShape);
            checked.entry(".?AVhclShape@@", RE::VTABLE::hclShape);
            checked.entry(".?AVhclSphereShape@@", RE::VTABLE::hclSphereShape);
            checked.entry(".?AVhclTaperedCapsuleShape@@", RE::VTABLE::hclTaperedCapsuleShape);
            checked.entry(".?AVhkClassNameRegistry@@", RE::VTABLE::hkClassNameRegistry);
            checked.entry(".?AVhkObjectCopier@@", RE::VTABLE::hkObjectCopier);
            checked.entry(".?AVhkTask@@", RE::VTABLE::hkTask);
            checked.entry(".?AVhkaAnimatedReferenceFrame@@", RE::VTABLE::hkaAnimatedReferenceFrame);
            checked.entry(".?AVhkaDefaultAnimatedReferenceFrame@@", RE::VTABLE::hkaDefaultAnimatedReferenceFrame);
            checked.entry(".?AVhkaParameterizedAnimationReferenceFrame@@", RE::VTABLE::hkaParameterizedAnimationReferenceFrame);
            checked.entry(".?AVhkbBlenderGeneratorChild@@", RE::VTABLE::hkbBlenderGeneratorChild);
            checked.entry(".?AVhkbBoneIndexArray@@", RE::VTABLE::hkbBoneIndexArray);
            checked.entry(".?AVhkbBoneWeightArray@@", RE::VTABLE::hkbBoneWeightArray);
            checked.entry(".?AVhkbJigglerGroup@@", RE::VTABLE::hkbJigglerGroup);
            checked.entry(".?AVhkbLayer@@", RE::VTABLE::hkbLayer);
            checked.entry(".?AVStateInfo@hkbStateMachine@@", RE::VTABLE::hkbStateMachine__StateInfo);
            checked.entry(".?AVhknpBSBroadPhaseConfig@@", RE::VTABLE::hknpBSBroadPhaseConfig);
            checked.entry(".?AVhknpBuildConstraintJacobiansTask@@", RE::VTABLE::hknpBuildConstraintJacobiansTask);
            checked.entry(".?AUhknpCompoundShapeInternalsKeyMask@@", RE::VTABLE::hknpCompoundShapeInternalsKeyMask);
            checked.entry(".?AUhknpCompoundShapeKeyMask@@", RE::VTABLE::hknpCompoundShapeKeyMask);
            checked.entry(".?AVhknpDefaultBroadPhaseConfig@@", RE::VTABLE::hknpDefaultBroadPhaseConfig);
            checked.entry(".?AVhknpEventDispatcher@@", RE::VTABLE::hknpEventDispatcher);
            checked.entry(".?AVhknpEventMergeAndDispatcher@@", RE::VTABLE::hknpEventMergeAndDispatcher);
            checked.entry(".?AVhknpHBPFinishUpdateTask@@", RE::VTABLE::hknpHBPFinishUpdateTask);
            checked.entry(".?AVhknpHBPUpdateDirtyBodiesTask@@", RE::VTABLE::hknpHBPUpdateDirtyBodiesTask);
            checked.entry(".?AVhknpNarrowPhaseTask@@", RE::VTABLE::hknpNarrowPhaseTask);
            checked.entry(".?AVhknpPrepare2ndRoundNarrowPhaseTask@@", RE::VTABLE::hknpPrepare2ndRoundNarrowPhaseTask);
            checked.entry(".?AVhknpPrepareConstraintsTask@@", RE::VTABLE::hknpPrepareConstraintsTask);
            checked.entry(".?AVhknpPrepareNarrowPhaseTask@@", RE::VTABLE::hknpPrepareNarrowPhaseTask);
            checked.entry(".?AVhknpSolverTask@@", RE::VTABLE::hknpSolverTask);
            checked.entry(".?AUhknpStaticCompoundShapeKeyMask@@", RE::VTABLE::hknpStaticCompoundShapeKeyMask);
            checked.entry(".?AVhknpVehicleDefaultAerodynamics@@", RE::VTABLE::hknpVehicleDefaultAerodynamics);
            checked.entry(".?AVhclBufferDefinition@@", RE::VTABLE::hclBufferDefinition);
            checked.entry(".?AVhclScratchBufferDefinition@@", RE::VTABLE::hclScratchBufferDefinition);
            checked.entry(".?AVhclShadowBufferDefinition@@", RE::VTABLE::hclShadowBufferDefinition);
            checked.entry(".?AVhclStaticShadowBufferDefinition@@", RE::VTABLE::hclStaticShadowBufferDefinition);
            checked.entry(".?AVhkSecondaryCommandDispatcher@@", RE::VTABLE::hkSecondaryCommandDispatcher);
            checked.entry(".?AVhkBlockStreamCommandWriter@@", RE::VTABLE::hkBlockStreamCommandWriter);
            checked.entry(".?AVhkDebugCommandProcessor@@", RE::VTABLE::hkDebugCommandProcessor);
            checked.entry(".?AVhkImage@@", RE::VTABLE::hkImage);
            checked.entry(".?AVSampler@hkMemoryMeshTexture@@", RE::VTABLE::hkMemoryMeshTexture__Sampler);
            checked.entry(".?AVSampler@hkMeshTexture@@", RE::VTABLE::hkMeshTexture__Sampler);
            checked.entry(".?AVhkObjectWriter@@", RE::VTABLE::hkObjectWriter);
            checked.entry(".?AVhkResourceBase@@", RE::VTABLE::hkResourceBase);
            checked.entry(".?AVhkTrackerArrayLayoutHandler@@", RE::VTABLE::hkTrackerArrayLayoutHandler);
            checked.entry(".?AVhkTrackerEnumLayoutHandler@@", RE::VTABLE::hkTrackerEnumLayoutHandler);
            checked.entry(".?AVhkTrackerFlagsLayoutHandler@@", RE::VTABLE::hkTrackerFlagsLayoutHandler);
            checked.entry(".?AVhkTrackerJobQueueDynamicDataLayoutHandler@@", RE::VTABLE::hkTrackerJobQueueDynamicDataLayoutHandler);
            checked.entry(".?AVhkTrackerJobQueueLayoutHandler@@", RE::VTABLE::hkTrackerJobQueueLayoutHandler);
            checked.entry(".?AVhkTrackerLayoutHandler@@", RE::VTABLE::hkTrackerLayoutHandler);
            checked.entry(".?AVhkTrackerPadSpuLayoutHandler@@", RE::VTABLE::hkTrackerPadSpuLayoutHandler);
            checked.entry(".?AVhkTrackerPointerMapLayoutHandler@@", RE::VTABLE::hkTrackerPointerMapLayoutHandler);
            checked.entry(".?AVhkTrackerQueueLayoutHandler@@", RE::VTABLE::hkTrackerQueueLayoutHandler);
            checked.entry(".?AVhkTrackerRefPtrLayoutHandler@@", RE::VTABLE::hkTrackerRefPtrLayoutHandler);
            checked.entry(".?AVhkTrackerSetLayoutHandler@@", RE::VTABLE::hkTrackerSetLayoutHandler);
            checked.entry(".?AVhkTrackerStringMapLayoutHandler@@", RE::VTABLE::hkTrackerStringMapLayoutHandler);
            checked.entry(".?AVhkTrackerStringPtrLayoutHandler@@", RE::VTABLE::hkTrackerStringPtrLayoutHandler);
            checked.entry(".?AVhkbCustomIdSelector@@", RE::VTABLE::hkbCustomIdSelector);
            checked.entry(".?AVhkbScriptAssetLoader@@", RE::VTABLE::hkbScriptAssetLoader);
            checked.entry(".?AVhkbStateChooserWrapper@@", RE::VTABLE::hkbStateChooserWrapper);
            checked.entry(".?AVhkbSymbolIdMap@@", RE::VTABLE::hkbSymbolIdMap);
            checked.entry(".?AVhkbTestIdSelector@@", RE::VTABLE::hkbTestIdSelector);
            checked.entry(".?AVhknpApiCommandProcessor@@", RE::VTABLE::hknpApiCommandProcessor);
            checked.entry(".?AVhknpShapeTagCodec@@", RE::VTABLE::hknpShapeTagCodec);
            checked.entry(".?AVhknpSolverData@@", RE::VTABLE::hknpSolverData);
            checked.entry(".?AVhknpSingleThreadedSolverData@@", RE::VTABLE::hknpSingleThreadedSolverData);
            checked.entry(".?AVhknpTyremarksInfo@@", RE::VTABLE::hknpTyremarksInfo);
            checked.entry(".?AVhknpVehicleDefaultSteering@@", RE::VTABLE::hknpVehicleDefaultSteering);
            checked.entry(".?AVhclTransformSetDefinition@@", RE::VTABLE::hclTransformSetDefinition);
            checked.entry(".?AVhkLocalFrameCollector@@", RE::VTABLE::hkLocalFrameCollector);
            checked.entry(".?AVhkTagfileReader@@", RE::VTABLE::hkTagfileReader);
            checked.entry(".?AVhkTagfileWriter@@", RE::VTABLE::hkTagfileWriter);
            checked.entry(".?AVAddDataObjectListener@hkTagfileWriter@@", RE::VTABLE::hkTagfileWriter__AddDataObjectListener);
            checked.entry(".?AVhkbAttachmentFixupSceneModifier@@", RE::VTABLE::hkbAttachmentFixupSceneModifier);
            checked.entry(".?AVhkbAttachmentSceneModifier@@", RE::VTABLE::hkbAttachmentSceneModifier);
            checked.entry(".?AVhkbBoolVariableSequencedData@@", RE::VTABLE::hkbBoolVariableSequencedData);
            checked.entry(".?AVhkbCharacterControllerSceneModifier@@", RE::VTABLE::hkbCharacterControllerSceneModifier);
            checked.entry(".?AVhkbDockingSceneModifier@@", RE::VTABLE::hkbDockingSceneModifier);
            checked.entry(".?AVhkbDockingTarget@@", RE::VTABLE::hkbDockingTarget);
            checked.entry(".?AVhkbEventSequencedData@@", RE::VTABLE::hkbEventSequencedData);
            checked.entry(".?AVhkbFootIkSceneModifier@@", RE::VTABLE::hkbFootIkSceneModifier);
            checked.entry(".?AVhkbGeneratorOutputListener@@", RE::VTABLE::hkbGeneratorOutputListener);
            checked.entry(".?AVhkbHandIkFixupSceneModifier@@", RE::VTABLE::hkbHandIkFixupSceneModifier);
            checked.entry(".?AVhkbHandIkSceneModifier@@", RE::VTABLE::hkbHandIkSceneModifier);
            checked.entry(".?AVhkbIntVariableSequencedData@@", RE::VTABLE::hkbIntVariableSequencedData);
            checked.entry(".?AVhkbLineDockingTarget@@", RE::VTABLE::hkbLineDockingTarget);
            checked.entry(".?AVhkbPlaneDockingTarget@@", RE::VTABLE::hkbPlaneDockingTarget);
            checked.entry(".?AVhkbPoseStoringGeneratorOutputListener@@", RE::VTABLE::hkbPoseStoringGeneratorOutputListener);
            checked.entry(".?AVhkbRagdollSceneModifier@@", RE::VTABLE::hkbRagdollSceneModifier);
            checked.entry(".?AVhkbRealVariableSequencedData@@", RE::VTABLE::hkbRealVariableSequencedData);
            checked.entry(".?AVhkbSceneModifier@@", RE::VTABLE::hkbSceneModifier);
            checked.entry(".?AVhkbSequencedData@@", RE::VTABLE::hkbSequencedData);
            checked.entry(".?AVhkbnpRagdollRigidBodyController@@", RE::VTABLE::hkbnpRagdollRigidBodyController);
            checked.entry(".?AVhkcdPlanarEntity@@", RE::VTABLE::hkcdPlanarEntity);
            checked.entry(".?AVhkcdPlanarGeometry@@", RE::VTABLE::hkcdPlanarGeometry);
            checked.entry(".?AVhkcdPlanarSolid@@", RE::VTABLE::hkcdPlanarSolid);
            checked.entry(".?AVhkcdVertexGeometry@@", RE::VTABLE::hkcdVertexGeometry);
            checked.entry(".?AVhknpCircularSurfaceVelocity@@", RE::VTABLE::hknpCircularSurfaceVelocity);
            checked.entry(".?AVhknpLinearSurfaceVelocity@@", RE::VTABLE::hknpLinearSurfaceVelocity);
            checked.entry(".?AVhknpRagdollKeyFrameHierarchyController@@", RE::VTABLE::hknpRagdollKeyFrameHierarchyController);
            checked.entry(".?AVhknpVehicleAerodynamics@@", RE::VTABLE::hknpVehicleAerodynamics);
            checked.entry(".?AVhknpVehicleBrake@@", RE::VTABLE::hknpVehicleBrake);
            checked.entry(".?AVhknpVehicleData@@", RE::VTABLE::hknpVehicleData);
            checked.entry(".?AVhknpVehicleDefaultBrake@@", RE::VTABLE::hknpVehicleDefaultBrake);
            checked.entry(".?AVhknpVehicleDefaultEngine@@", RE::VTABLE::hknpVehicleDefaultEngine);
            checked.entry(".?AVhknpVehicleDefaultSuspension@@", RE::VTABLE::hknpVehicleDefaultSuspension);
            checked.entry(".?AVhknpVehicleDefaultVelocityDamper@@", RE::VTABLE::hknpVehicleDefaultVelocityDamper);
            checked.entry(".?AVhknpVehicleDriverInput@@", RE::VTABLE::hknpVehicleDriverInput);
            checked.entry(".?AVhknpVehicleDriverInputAnalogStatus@@", RE::VTABLE::hknpVehicleDriverInputAnalogStatus);
            checked.entry(".?AVhknpVehicleDriverInputStatus@@", RE::VTABLE::hknpVehicleDriverInputStatus);
            checked.entry(".?AVhknpVehicleEngine@@", RE::VTABLE::hknpVehicleEngine);
            checked.entry(".?AVhknpVehicleSteering@@", RE::VTABLE::hknpVehicleSteering);
            checked.entry(".?AVhknpVehicleSuspension@@", RE::VTABLE::hknpVehicleSuspension);
            checked.entry(".?AVhknpVehicleTransmission@@", RE::VTABLE::hknpVehicleTransmission);
            checked.entry(".?AVhknpVehicleVelocityDamper@@", RE::VTABLE::hknpVehicleVelocityDamper);
            checked.entry(".?AVhkpCallbackConstraintMotor@@", RE::VTABLE::hkpCallbackConstraintMotor);
            checked.entry(".?AVhkpSpringDamperConstraintMotor@@", RE::VTABLE::hkpSpringDamperConstraintMotor);
            checked.entry(".?AVhkpVelocityConstraintMotor@@", RE::VTABLE::hkpVelocityConstraintMotor);
            checked.entry(".?AVhclAntiPinchConstraintInstanceData@@", RE::VTABLE::hclAntiPinchConstraintInstanceData);
            checked.entry(".?AUhclClothContainer@@", RE::VTABLE::hclClothContainer);
            checked.entry(".?AVhclClothData@@", RE::VTABLE::hclClothData);
            checked.entry(".?AVhclClothInstance@@", RE::VTABLE::hclClothInstance);
            checked.entry(".?AVhclClothState@@", RE::VTABLE::hclClothState);
            checked.entry(".?AVhclCollidable@@", RE::VTABLE::hclCollidable);
            checked.entry(".?AVhclSimClothData@@", RE::VTABLE::hclSimClothData);
            checked.entry(".?AVhclSimClothInstance@@", RE::VTABLE::hclSimClothInstance);
            checked.entry(".?AVhclSimClothPose@@", RE::VTABLE::hclSimClothPose);
            checked.entry(".?AVhclTransitionConstraintInstanceData@@", RE::VTABLE::hclTransitionConstraintInstanceData);
            checked.entry(".?AVhclVolumeConstraintInstanceData@@", RE::VTABLE::hclVolumeConstraintInstanceData);
            checked.entry(".?AVhclVolumeConstraintMxInstanceData@@", RE::VTABLE::hclVolumeConstraintMxInstanceData);
            checked.entry(".?AVhkIndexedTransformSet@@", RE::VTABLE::hkIndexedTransformSet);
            checked.entry(".?AVhkInspectProcess@@", RE::VTABLE::hkInspectProcess);
            checked.entry(".?AVhkLocalFrameGroup@@", RE::VTABLE::hkLocalFrameGroup);
            checked.entry(".?AVhkMemorySnapshotProcess@@", RE::VTABLE::hkMemorySnapshotProcess);
            checked.entry(".?AUhkMonitorStreamColorTable@@", RE::VTABLE::hkMonitorStreamColorTable);
            checked.entry(".?AVhkRemoteObjectProcess@@", RE::VTABLE::hkRemoteObjectProcess);
            checked.entry(".?AVhkServerProcessHandler@@", RE::VTABLE::hkServerProcessHandler);
            checked.entry(".?AVhkStatisticsProcess@@", RE::VTABLE::hkStatisticsProcess);
            checked.entry(".?AVhkStringObject@@", RE::VTABLE::hkStringObject);
            checked.entry(".?AVhkTrackerLayoutCalculator@@", RE::VTABLE::hkTrackerLayoutCalculator);
            checked.entry(".?AVhkTrackerScanSnapshot@@", RE::VTABLE::hkTrackerScanSnapshot);
            checked.entry(".?AVhkTrackerTypeLayout@@", RE::VTABLE::hkTrackerTypeLayout);
            checked.entry(".?AVhkTrackerTypeTreeCache@@", RE::VTABLE::hkTrackerTypeTreeCache);
            checked.entry(".?AVhkaAnimationContainer@@", RE::VTABLE::hkaAnimationContainer);
            checked.entry(".?AVhkaAnimationPreviewColorContainer@@", RE::VTABLE::hkaAnimationPreviewColorContainer);
            checked.entry(".?AVhkaBoneAttachment@@", RE::VTABLE::hkaBoneAttachment);
            checked.entry(".?AVhkaDefaultAnimationControlMapperData@@", RE::VTABLE::hkaDefaultAnimationControlMapperData);
            checked.entry(".?AVhkaFootPlacementIkSolver@@", RE::VTABLE::hkaFootPlacementIkSolver);
            checked.entry(".?AVhkaFootstepAnalysisInfo@@", RE::VTABLE::hkaFootstepAnalysisInfo);
            checked.entry(".?AVhkaFootstepAnalysisInfoContainer@@", RE::VTABLE::hkaFootstepAnalysisInfoContainer);
            checked.entry(".?AVhkaMeshBinding@@", RE::VTABLE::hkaMeshBinding);
            checked.entry(".?AVhkaMirroredSkeleton@@", RE::VTABLE::hkaMirroredSkeleton);
            checked.entry(".?AVhkaNpRagdollPenetrationDetector@@", RE::VTABLE::hkaNpRagdollPenetrationDetector);
            checked.entry(".?AVhkbAiControlCancelPathCommand@@", RE::VTABLE::hkbAiControlCancelPathCommand);
            checked.entry(".?AVhkbAiControlPathToCommand@@", RE::VTABLE::hkbAiControlPathToCommand);
            checked.entry(".?AVhkbAnimationBindingSet@@", RE::VTABLE::hkbAnimationBindingSet);
            checked.entry(".?AVhkbAnimationBindingWithTriggers@@", RE::VTABLE::hkbAnimationBindingWithTriggers);
            checked.entry(".?AVhkbAssetBundle@@", RE::VTABLE::hkbAssetBundle);
            checked.entry(".?AVhkbAttachmentSetup@@", RE::VTABLE::hkbAttachmentSetup);
            checked.entry(".?AVhkbAuxiliaryNodeInfo@@", RE::VTABLE::hkbAuxiliaryNodeInfo);
            checked.entry(".?AVhkbBehaviorEventsInfo@@", RE::VTABLE::hkbBehaviorEventsInfo);
            checked.entry(".?AVGlobalTransitionData@hkbBehaviorGraph@@", RE::VTABLE::hkbBehaviorGraph__GlobalTransitionData);
            checked.entry(".?AVhkbBehaviorGraphData@@", RE::VTABLE::hkbBehaviorGraphData);
            checked.entry(".?AVhkbBehaviorGraphInternalState@@", RE::VTABLE::hkbBehaviorGraphInternalState);
            checked.entry(".?AVhkbBehaviorGraphInternalStateInfo@@", RE::VTABLE::hkbBehaviorGraphInternalStateInfo);
            checked.entry(".?AVhkbBehaviorGraphStringData@@", RE::VTABLE::hkbBehaviorGraphStringData);
            checked.entry(".?AVhkbBehaviorInfo@@", RE::VTABLE::hkbBehaviorInfo);
            checked.entry(".?AVhkbBlenderGeneratorInternalState@@", RE::VTABLE::hkbBlenderGeneratorInternalState);
            checked.entry(".?AVhkbBlendingTransitionEffectInternalState@@", RE::VTABLE::hkbBlendingTransitionEffectInternalState);
            checked.entry(".?AVhkbCameraShakeEventPayload@@", RE::VTABLE::hkbCameraShakeEventPayload);
            checked.entry(".?AVhkbCameraVariablesChangedCommand@@", RE::VTABLE::hkbCameraVariablesChangedCommand);
            checked.entry(".?AVhkbCharacterAddedInfo@@", RE::VTABLE::hkbCharacterAddedInfo);
            checked.entry(".?AVhkbCharacterControlCommand@@", RE::VTABLE::hkbCharacterControlCommand);
            checked.entry(".?AVhkbCharacterControllerDriver@@", RE::VTABLE::hkbCharacterControllerDriver);
            checked.entry(".?AVhkbCharacterControllerModifierInternalState@@", RE::VTABLE::hkbCharacterControllerModifierInternalState);
            checked.entry(".?AVhkbCharacterData@@", RE::VTABLE::hkbCharacterData);
            checked.entry(".?AVhkbCharacterInfo@@", RE::VTABLE::hkbCharacterInfo);
            checked.entry(".?AVhkbCharacterSelectedInfo@@", RE::VTABLE::hkbCharacterSelectedInfo);
            checked.entry(".?AVhkbCharacterSkinInfo@@", RE::VTABLE::hkbCharacterSkinInfo);
            checked.entry(".?AVhkbCharacterSteppedInfo@@", RE::VTABLE::hkbCharacterSteppedInfo);
            checked.entry(".?AVhkbCharacterStringData@@", RE::VTABLE::hkbCharacterStringData);
            checked.entry(".?AVhkbClientCharacterState@@", RE::VTABLE::hkbClientCharacterState);
            checked.entry(".?AVhkbClipGeneratorInternalState@@", RE::VTABLE::hkbClipGeneratorInternalState);
            checked.entry(".?AVhkbClipTriggerArray@@", RE::VTABLE::hkbClipTriggerArray);
            checked.entry(".?AVhkbCombineTransformsModifierInternalState@@", RE::VTABLE::hkbCombineTransformsModifierInternalState);
            checked.entry(".?AVhkbCompiledExpressionSet@@", RE::VTABLE::hkbCompiledExpressionSet);
            checked.entry(".?AVhkbComputeDirectionModifierInternalState@@", RE::VTABLE::hkbComputeDirectionModifierInternalState);
            checked.entry(".?AVhkbComputeRotationFromAxisAngleModifierInternalState@@", RE::VTABLE::hkbComputeRotationFromAxisAngleModifierInternalState);
            checked.entry(".?AVhkbComputeRotationToTargetModifierInternalState@@", RE::VTABLE::hkbComputeRotationToTargetModifierInternalState);
            checked.entry(".?AVhkbDampingModifierInternalState@@", RE::VTABLE::hkbDampingModifierInternalState);
            checked.entry(".?AVhkbDelayedModifierInternalState@@", RE::VTABLE::hkbDelayedModifierInternalState);
            checked.entry(".?AVhkbDetectCloseToGroundModifierInternalState@@", RE::VTABLE::hkbDetectCloseToGroundModifierInternalState);
            checked.entry(".?AVhkbDockingDriver@@", RE::VTABLE::hkbDockingDriver);
            checked.entry(".?AVhkbDockingGeneratorInternalState@@", RE::VTABLE::hkbDockingGeneratorInternalState);
            checked.entry(".?AVhkbEvaluateExpressionModifierInternalState@@", RE::VTABLE::hkbEvaluateExpressionModifierInternalState);
            checked.entry(".?AVhkbEventDrivenModifierInternalState@@", RE::VTABLE::hkbEventDrivenModifierInternalState);
            checked.entry(".?AVhkbEventPayload@@", RE::VTABLE::hkbEventPayload);
            checked.entry(".?AVhkbEventPayloadList@@", RE::VTABLE::hkbEventPayloadList);
            checked.entry(".?AVhkbEventRaisedInfo@@", RE::VTABLE::hkbEventRaisedInfo);
            checked.entry(".?AVhkbEventRangeDataArray@@", RE::VTABLE::hkbEventRangeDataArray);
            checked.entry(".?AVhkbEventsFromRangeModifierInternalState@@", RE::VTABLE::hkbEventsFromRangeModifierInternalState);
            checked.entry(".?AVhkbExpressionDataArray@@", RE::VTABLE::hkbExpressionDataArray);
            checked.entry(".?AVhkbExtrapolatingTransitionEffectInternalState@@", RE::VTABLE::hkbExtrapolatingTransitionEffectInternalState);
            checked.entry(".?AVhkbFootIkDriver@@", RE::VTABLE::hkbFootIkDriver);
            checked.entry(".?AVhkbFootIkDriverInfo@@", RE::VTABLE::hkbFootIkDriverInfo);
            checked.entry(".?AVhkbGeneratorTransitionEffectInternalState@@", RE::VTABLE::hkbGeneratorTransitionEffectInternalState);
            checked.entry(".?AVhkbGetUpModifierInternalState@@", RE::VTABLE::hkbGetUpModifierInternalState);
            checked.entry(".?AVhkbGetWorldFromModelModifierInternalState@@", RE::VTABLE::hkbGetWorldFromModelModifierInternalState);
            checked.entry(".?AVhkbHandIkDriver@@", RE::VTABLE::hkbHandIkDriver);
            checked.entry(".?AVhkbHandIkDriverInfo@@", RE::VTABLE::hkbHandIkDriverInfo);
            checked.entry(".?AVhkbIntEventPayload@@", RE::VTABLE::hkbIntEventPayload);
            checked.entry(".?AVhkbJigglerModifierInternalState@@", RE::VTABLE::hkbJigglerModifierInternalState);
            checked.entry(".?AVhkbLayerGeneratorInternalState@@", RE::VTABLE::hkbLayerGeneratorInternalState);
            checked.entry(".?AVhkbLinkedSymbolInfo@@", RE::VTABLE::hkbLinkedSymbolInfo);
            checked.entry(".?AVhkbLookAtModifierInternalState@@", RE::VTABLE::hkbLookAtModifierInternalState);
            checked.entry(".?AVhkbManualSelectorGeneratorInternalState@@", RE::VTABLE::hkbManualSelectorGeneratorInternalState);
            checked.entry(".?AVhkbManualSelectorTransitionEffectInternalState@@", RE::VTABLE::hkbManualSelectorTransitionEffectInternalState);
            checked.entry(".?AVhkbMirroredSkeletonInfo@@", RE::VTABLE::hkbMirroredSkeletonInfo);
            checked.entry(".?AVhkbMoveCharacterModifierInternalState@@", RE::VTABLE::hkbMoveCharacterModifierInternalState);
            checked.entry(".?AVhkbNamedEventPayload@@", RE::VTABLE::hkbNamedEventPayload);
            checked.entry(".?AVhkbNamedIntEventPayload@@", RE::VTABLE::hkbNamedIntEventPayload);
            checked.entry(".?AVhkbNamedRealEventPayload@@", RE::VTABLE::hkbNamedRealEventPayload);
            checked.entry(".?AVhkbNamedStringEventPayload@@", RE::VTABLE::hkbNamedStringEventPayload);
            checked.entry(".?AVhkbNodeInternalStateInfo@@", RE::VTABLE::hkbNodeInternalStateInfo);
            checked.entry(".?AVhkbParticleSystemEventPayload@@", RE::VTABLE::hkbParticleSystemEventPayload);
            checked.entry(".?AVhkbPoseMatchingGeneratorInternalState@@", RE::VTABLE::hkbPoseMatchingGeneratorInternalState);
            checked.entry(".?AVhkbProjectData@@", RE::VTABLE::hkbProjectData);
            checked.entry(".?AVhkbProjectStringData@@", RE::VTABLE::hkbProjectStringData);
            checked.entry(".?AVhkbRaiseEventCommand@@", RE::VTABLE::hkbRaiseEventCommand);
            checked.entry(".?AVhkbRealEventPayload@@", RE::VTABLE::hkbRealEventPayload);
            checked.entry(".?AVhkbRebuildScriptsCommand@@", RE::VTABLE::hkbRebuildScriptsCommand);
            checked.entry(".?AVhkbReferencedGeneratorSyncInfo@@", RE::VTABLE::hkbReferencedGeneratorSyncInfo);
            checked.entry(".?AVhkbRotateCharacterModifierInternalState@@", RE::VTABLE::hkbRotateCharacterModifierInternalState);
            checked.entry(".?AVhkbSequenceInternalState@@", RE::VTABLE::hkbSequenceInternalState);
            checked.entry(".?AVhkbSequenceStringData@@", RE::VTABLE::hkbSequenceStringData);
            checked.entry(".?AVhkbSetBehaviorCommand@@", RE::VTABLE::hkbSetBehaviorCommand);
            checked.entry(".?AVhkbSetLocalTimeOfClipGeneratorCommand@@", RE::VTABLE::hkbSetLocalTimeOfClipGeneratorCommand);
            checked.entry(".?AVhkbSetNodePropertyCommand@@", RE::VTABLE::hkbSetNodePropertyCommand);
            checked.entry(".?AVhkbSetSelectedCharacterCommand@@", RE::VTABLE::hkbSetSelectedCharacterCommand);
            checked.entry(".?AVhkbSetWordVariableCommand@@", RE::VTABLE::hkbSetWordVariableCommand);
            checked.entry(".?AVhkbSimulationControlCommand@@", RE::VTABLE::hkbSimulationControlCommand);
            checked.entry(".?AVhkbSimulationStateInfo@@", RE::VTABLE::hkbSimulationStateInfo);
            checked.entry(".?AVhkbStateMachineInternalState@@", RE::VTABLE::hkbStateMachineInternalState);
            checked.entry(".?AVhkbStringEventPayload@@", RE::VTABLE::hkbStringEventPayload);
            checked.entry(".?AVhkbTimerModifierInternalState@@", RE::VTABLE::hkbTimerModifierInternalState);
            checked.entry(".?AVhkbTransformVectorModifierInternalState@@", RE::VTABLE::hkbTransformVectorModifierInternalState);
            checked.entry(".?AVhkbVariableBindingSet@@", RE::VTABLE::hkbVariableBindingSet);
            checked.entry(".?AVhkbVariableValueSet@@", RE::VTABLE::hkbVariableValueSet);
            checked.entry(".?AVhkbnpRagdollScaledSkeleton@@", RE::VTABLE::hkbnpRagdollScaledSkeleton);
            checked.entry(".?AVhkbnpRagdollSkeletonRemapData@@", RE::VTABLE::hkbnpRagdollSkeletonRemapData);
            checked.entry(".?AVhkcdDynamicAabbTree@@", RE::VTABLE::hkcdDynamicAabbTree);
            checked.entry(".?AVhkcdPlanarCsgOperand@@", RE::VTABLE::hkcdPlanarCsgOperand);
            checked.entry(".?AVhkcdPlanarGeometryPlanesCollection@@", RE::VTABLE::hkcdPlanarGeometryPlanesCollection);
            checked.entry(".?AUNodeStorage@hkcdPlanarSolid@@", RE::VTABLE::hkcdPlanarSolid__NodeStorage);
            checked.entry(".?AVhkcdShape@@", RE::VTABLE::hkcdShape);
            checked.entry(".?AVhkcdStaticAabbTree@@", RE::VTABLE::hkcdStaticAabbTree);
            checked.entry(".?AVhknpBSCharacterProxy@@", RE::VTABLE::hknpBSCharacterProxy);
            checked.entry(".?AVhknpBodyReference@@", RE::VTABLE::hknpBodyReference);
            checked.entry(".?AUhknpCharacterProxyCinfo@@", RE::VTABLE::hknpCharacterProxyCinfo);
            checked.entry(".?AUhknpCharacterRigidBodyCinfo@@", RE::VTABLE::hknpCharacterRigidBodyCinfo);
            checked.entry(".?AUhknpCompressedMeshShapeData@@", RE::VTABLE::hknpCompressedMeshShapeData);
            checked.entry(".?AVhknpDefaultModifierSet@@", RE::VTABLE::hknpDefaultModifierSet);
            checked.entry(".?AVhknpDestructionShapeProperties@@", RE::VTABLE::hknpDestructionShapeProperties);
            checked.entry(".?AUhknpExternMeshShapeData@@", RE::VTABLE::hknpExternMeshShapeData);
            checked.entry(".?AVhknpMaterialPalette@@", RE::VTABLE::hknpMaterialPalette);
            checked.entry(".?AVhknpPhysicsSceneData@@", RE::VTABLE::hknpPhysicsSceneData);
            checked.entry(".?AVhknpRefMaterial@@", RE::VTABLE::hknpRefMaterial);
            checked.entry(".?AVhknpRefWorldCinfo@@", RE::VTABLE::hknpRefWorldCinfo);
            checked.entry(".?AUhknpShapeMassProperties@@", RE::VTABLE::hknpShapeMassProperties);
            checked.entry(".?AVhknpTyremarksWheel@@", RE::VTABLE::hknpTyremarksWheel);
            checked.entry(".?AVhknpWorldSnapshot@@", RE::VTABLE::hknpWorldSnapshot);
            checked.entry(".?AVhkpVehicleFrictionDescription@@", RE::VTABLE::hkpVehicleFrictionDescription);
            checked.entry(".?AVhkxAnimatedFloat@@", RE::VTABLE::hkxAnimatedFloat);
            checked.entry(".?AVhkxAnimatedMatrix@@", RE::VTABLE::hkxAnimatedMatrix);
            checked.entry(".?AVhkxAnimatedQuaternion@@", RE::VTABLE::hkxAnimatedQuaternion);
            checked.entry(".?AVhkxAnimatedVector@@", RE::VTABLE::hkxAnimatedVector);
            checked.entry(".?AVhkxAttributeHolder@@", RE::VTABLE::hkxAttributeHolder);
            checked.entry(".?AVhkxEnum@@", RE::VTABLE::hkxEnum);
            checked.entry(".?AVhkxIndexBuffer@@", RE::VTABLE::hkxIndexBuffer);
            checked.entry(".?AVhkxMaterial@@", RE::VTABLE::hkxMaterial);
            checked.entry(".?AVhkxMesh@@", RE::VTABLE::hkxMesh);
            checked.entry(".?AVhkxMeshSection@@", RE::VTABLE::hkxMeshSection);
            checked.entry(".?AVhkxSparselyAnimatedBool@@", RE::VTABLE::hkxSparselyAnimatedBool);
            checked.entry(".?AVhkxSparselyAnimatedEnum@@", RE::VTABLE::hkxSparselyAnimatedEnum);
            checked.entry(".?AVhkxSparselyAnimatedInt@@", RE::VTABLE::hkxSparselyAnimatedInt);
            checked.entry(".?AVhkxSparselyAnimatedString@@", RE::VTABLE::hkxSparselyAnimatedString);
            checked.entry(".?AVhkxVertexAnimation@@", RE::VTABLE::hkxVertexAnimation);
            checked.entry(".?AVhkxVertexBuffer@@", RE::VTABLE::hkxVertexBuffer);
            checked.entry(".?AVExtraHavok@@", RE::VTABLE::ExtraHavok);
            checked.entry(".?AVExtraSavedHavokData@@", RE::VTABLE::ExtraSavedHavokData);
            checked.entry(".?AUhkcdSimdTree@@", RE::VTABLE::hkcdSimdTree);
            checked.entry(".?AVActionActivateDoneHandler@@", RE::VTABLE::ActionActivateDoneHandler);
            checked.entry(".?AVAlertStateChangeHandler@@", RE::VTABLE::AlertStateChangeHandler);
            checked.entry(".?AVAllowRotationHandler@@", RE::VTABLE::AllowRotationHandler);
            checked.entry(".?AVAnimatedCameraDeltaStartHandler@@", RE::VTABLE::AnimatedCameraDeltaStartHandler);
            checked.entry(".?AVAnimatedCameraEndHandler@@", RE::VTABLE::AnimatedCameraEndHandler);
            checked.entry(".?AVAnimatedCameraStartHandler@@", RE::VTABLE::AnimatedCameraStartHandler);
            checked.entry(".?AVAnimationDrivenHandler@@", RE::VTABLE::AnimationDrivenHandler);
            checked.entry(".?AVAnimationObjectDrawHandler@@", RE::VTABLE::AnimationObjectDrawHandler);
            checked.entry(".?AVAnimationObjectLoadHandler@@", RE::VTABLE::AnimationObjectLoadHandler);
            checked.entry(".?AVAnticipateAttackHandler@@", RE::VTABLE::AnticipateAttackHandler);
            checked.entry(".?AVArrowAttachHandler@@", RE::VTABLE::ArrowAttachHandler);
            checked.entry(".?AVArrowDetachHandler@@", RE::VTABLE::ArrowDetachHandler);
            checked.entry(".?AVAttachReferenceHandler@@", RE::VTABLE::AttachReferenceHandler);
            checked.entry(".?AVAttackStopHandler@@", RE::VTABLE::AttackStopHandler);
            checked.entry(".?AVAttackWinEndHandler@@", RE::VTABLE::AttackWinEndHandler);
            checked.entry(".?AVAttackWinStartHandler@@", RE::VTABLE::AttackWinStartHandler);
            checked.entry(".?AVAwakeSoundFadeHandler@@", RE::VTABLE::AwakeSoundFadeHandler);
            checked.entry(".?AVAwakeSoundPauseHandler@@", RE::VTABLE::AwakeSoundPauseHandler);
            checked.entry(".?AVAwakeSoundResumeHandler@@", RE::VTABLE::AwakeSoundResumeHandler);
            checked.entry(".?AVAwakeSoundStopHandler@@", RE::VTABLE::AwakeSoundStopHandler);
            checked.entry(".?AVBedFurnitureExitHandler@@", RE::VTABLE::BedFurnitureExitHandler);
            checked.entry(".?AVBowDrawnHandler@@", RE::VTABLE::BowDrawnHandler);
            checked.entry(".?AVBowReleaseHandler@@", RE::VTABLE::BowReleaseHandler);
            checked.entry(".?AVBowZoomStartHandler@@", RE::VTABLE::BowZoomStartHandler);
            checked.entry(".?AVBowZoomStopHandler@@", RE::VTABLE::BowZoomStopHandler);
            checked.entry(".?AVCameraOverrideStartHandler@@", RE::VTABLE::CameraOverrideStartHandler);
            checked.entry(".?AVCameraOverrideStopHandler@@", RE::VTABLE::CameraOverrideStopHandler);
            checked.entry(".?AVCameraShakeHandler@@", RE::VTABLE::CameraShakeHandler);
            checked.entry(".?AVChairFurnitureExitHandler@@", RE::VTABLE::ChairFurnitureExitHandler);
            checked.entry(".?AVCullFurnitureBoneHandler@@", RE::VTABLE::CullFurnitureBoneHandler);
            checked.entry(".?AVCullWeaponsHandler@@", RE::VTABLE::CullWeaponsHandler);
            checked.entry(".?AVDeathEmoteHandler@@", RE::VTABLE::DeathEmoteHandler);
            checked.entry(".?AVDeathStopHandler@@", RE::VTABLE::DeathStopHandler);
            checked.entry(".?AVDesyncInteractionHandler@@", RE::VTABLE::DesyncInteractionHandler);
            checked.entry(".?AVDisableCharacterBumperHandler@@", RE::VTABLE::DisableCharacterBumperHandler);
            checked.entry(".?AVDisableCharacterPitchHandler@@", RE::VTABLE::DisableCharacterPitchHandler);
            checked.entry(".?AVDisableCollisionHandler@@", RE::VTABLE::DisableCollisionHandler);
            checked.entry(".?AVDoNotInterruptAnimationHandler@@", RE::VTABLE::DoNotInterruptAnimationHandler);
            checked.entry(".?AVEjectShellCasingHandler@@", RE::VTABLE::EjectShellCasingHandler);
            checked.entry(".?AVEnableCharacterBumperHandler@@", RE::VTABLE::EnableCharacterBumperHandler);
            checked.entry(".?AVEnableCharacterPitchHandler@@", RE::VTABLE::EnableCharacterPitchHandler);
            checked.entry(".?AVEnableCollisionHandler@@", RE::VTABLE::EnableCollisionHandler);
            checked.entry(".?AVEndSummonAnimationHandler@@", RE::VTABLE::EndSummonAnimationHandler);
            checked.entry(".?AVFaceEmotionalIdleHandler@@", RE::VTABLE::FaceEmotionalIdleHandler);
            checked.entry(".?AVFlightActionEndHandler@@", RE::VTABLE::FlightActionEndHandler);
            checked.entry(".?AVFlightActionEntryEndHandler@@", RE::VTABLE::FlightActionEntryEndHandler);
            checked.entry(".?AVFlightActionGrabHandler@@", RE::VTABLE::FlightActionGrabHandler);
            checked.entry(".?AVFlightActionHandler@@", RE::VTABLE::FlightActionHandler);
            checked.entry(".?AVFlightActionReleaseHandler@@", RE::VTABLE::FlightActionReleaseHandler);
            checked.entry(".?AVFlightCrashLandStartHandler@@", RE::VTABLE::FlightCrashLandStartHandler);
            checked.entry(".?AVFlightCruisingHandler@@", RE::VTABLE::FlightCruisingHandler);
            checked.entry(".?AVFlightHoveringHandler@@", RE::VTABLE::FlightHoveringHandler);
            checked.entry(".?AVFlightLandEndHandler@@", RE::VTABLE::FlightLandEndHandler);
            checked.entry(".?AVFlightLandHandler@@", RE::VTABLE::FlightLandHandler);
            checked.entry(".?AVFlightLandingHandler@@", RE::VTABLE::FlightLandingHandler);
            checked.entry(".?AVFlightPerchingHandler@@", RE::VTABLE::FlightPerchingHandler);
            checked.entry(".?AVFlightTakeOffHandler@@", RE::VTABLE::FlightTakeOffHandler);
            checked.entry(".?AVGetUpEndHandler@@", RE::VTABLE::GetUpEndHandler);
            checked.entry(".?AVGetUpStartHandler@@", RE::VTABLE::GetUpStartHandler);
            checked.entry(".?AVGunDownStateChangeHandler@@", RE::VTABLE::GunDownStateChangeHandler);
            checked.entry(".?AVHeadTrackingOffHandler@@", RE::VTABLE::HeadTrackingOffHandler);
            checked.entry(".?AVHeadTrackingOnHandler@@", RE::VTABLE::HeadTrackingOnHandler);
            checked.entry(".?AVHeadTrackingRotationOffHandler@@", RE::VTABLE::HeadTrackingRotationOffHandler);
            checked.entry(".?AVHeadTrackingRotationOnHandler@@", RE::VTABLE::HeadTrackingRotationOnHandler);
            checked.entry(".?AVHolotapeLoadedHandler@@", RE::VTABLE::HolotapeLoadedHandler);
            checked.entry(".?AVIdleDialogueEnterHandler@@", RE::VTABLE::IdleDialogueEnterHandler);
            checked.entry(".?AVIdleDialogueExitHandler@@", RE::VTABLE::IdleDialogueExitHandler);
            checked.entry(".?AVIdleFlavorHandler@@", RE::VTABLE::IdleFlavorHandler);
            checked.entry(".?AVInterruptCastHandler@@", RE::VTABLE::InterruptCastHandler);
            checked.entry(".?AVJumpAnimEventHandler@@", RE::VTABLE::JumpAnimEventHandler);
            checked.entry(".?AVKillActorHandler@@", RE::VTABLE::KillActorHandler);
            checked.entry(".?AVKillMoveEndHandler@@", RE::VTABLE::KillMoveEndHandler);
            checked.entry(".?AVKillMoveStartHandler@@", RE::VTABLE::KillMoveStartHandler);
            checked.entry(".?AVKnockdownHandler@@", RE::VTABLE::KnockdownHandler);
            checked.entry(".?AVKnockdownTargetHandler@@", RE::VTABLE::KnockdownTargetHandler);
            checked.entry(".?AVLeftHandSpellCastHandler@@", RE::VTABLE::LeftHandSpellCastHandler);
            checked.entry(".?AVLeftHandSpellFireHandler@@", RE::VTABLE::LeftHandSpellFireHandler);
            checked.entry(".?AVLoopingActivateHandler@@", RE::VTABLE::LoopingActivateHandler);
            checked.entry(".?AVMotionDrivenHandler@@", RE::VTABLE::MotionDrivenHandler);
            checked.entry(".?AVMountDismountEndHandler@@", RE::VTABLE::MountDismountEndHandler);
            checked.entry(".?AVNPCAttachHandler@@", RE::VTABLE::NPCAttachHandler);
            checked.entry(".?AVNPCDetachHandler@@", RE::VTABLE::NPCDetachHandler);
            checked.entry(".?AVPairedAttackDialogueHandler@@", RE::VTABLE::PairedAttackDialogueHandler);
            checked.entry(".?AVPairedStopHandler@@", RE::VTABLE::PairedStopHandler);
            checked.entry(".?AVPerformActivationHandler@@", RE::VTABLE::PerformActivationHandler);
            checked.entry(".?AVPickNewIdleHandler@@", RE::VTABLE::PickNewIdleHandler);
            checked.entry(".?AVPipboyBootSequenceHandler@@", RE::VTABLE::PipboyBootSequenceHandler);
            checked.entry(".?AVPitchOverrideEndHandler@@", RE::VTABLE::PitchOverrideEndHandler);
            checked.entry(".?AVPitchOverrideStartHandler@@", RE::VTABLE::PitchOverrideStartHandler);
            checked.entry(".?AVPlayerFurnitureExitHandler@@", RE::VTABLE::PlayerFurnitureExitHandler);
            checked.entry(".?AVPlayerSightedStateChangeHandler@@", RE::VTABLE::PlayerSightedStateChangeHandler);
            checked.entry(".?AVPlayerSneakStateChangeHandler@@", RE::VTABLE::PlayerSneakStateChangeHandler);
            checked.entry(".?AVPlayerTerminalEnterHandler@@", RE::VTABLE::PlayerTerminalEnterHandler);
            checked.entry(".?AVRagdollAndGetUpHandler@@", RE::VTABLE::RagdollAndGetUpHandler);
            checked.entry(".?AVReadyStateChangeHandler@@", RE::VTABLE::ReadyStateChangeHandler);
            checked.entry(".?AVRecoilStopHandler@@", RE::VTABLE::RecoilStopHandler);
            checked.entry(".?AVReevaluateGraphStateHandler@@", RE::VTABLE::ReevaluateGraphStateHandler);
            checked.entry(".?AVRelaxedStateChangeHandler@@", RE::VTABLE::RelaxedStateChangeHandler);
            checked.entry(".?AVRemoveRagdollHandler@@", RE::VTABLE::RemoveRagdollHandler);
            checked.entry(".?AVRightHandSpellCastHandler@@", RE::VTABLE::RightHandSpellCastHandler);
            checked.entry(".?AVRightHandSpellFireHandler@@", RE::VTABLE::RightHandSpellFireHandler);
            checked.entry(".?AVSandManKillHandler@@", RE::VTABLE::SandManKillHandler);
            checked.entry(".?AVSightedStateChangeHandler@@", RE::VTABLE::SightedStateChangeHandler);
            checked.entry(".?AVSneakStateChangeHandler@@", RE::VTABLE::SneakStateChangeHandler);
            checked.entry(".?AVStartFloatingHandler@@", RE::VTABLE::StartFloatingHandler);
            checked.entry(".?AVStartPCapVoiceHandler@@", RE::VTABLE::StartPCapVoiceHandler);
            checked.entry(".?AVStopFloatingHandler@@", RE::VTABLE::StopFloatingHandler);
            checked.entry(".?AVStopMountCameraHandler@@", RE::VTABLE::StopMountCameraHandler);
            checked.entry(".?AVSyncDeferDeathHandler@@", RE::VTABLE::SyncDeferDeathHandler);
            checked.entry(".?AVSyncEarlyExitHandler@@", RE::VTABLE::SyncEarlyExitHandler);
            checked.entry(".?AVUncullBoneHandler@@", RE::VTABLE::UncullBoneHandler);
            checked.entry(".?AVUncullFurnitureBoneHandler@@", RE::VTABLE::UncullFurnitureBoneHandler);
            checked.entry(".?AVUncullWeaponsHandler@@", RE::VTABLE::UncullWeaponsHandler);
            checked.entry(".?AVUpdateSightedHandler@@", RE::VTABLE::UpdateSightedHandler);
            checked.entry(".?AVUseStealthBoyHandler@@", RE::VTABLE::UseStealthBoyHandler);
            checked.entry(".?AVUseStimpakHandler@@", RE::VTABLE::UseStimpakHandler);
            checked.entry(".?AVVoiceSpellCastHandler@@", RE::VTABLE::VoiceSpellCastHandler);
            checked.entry(".?AVVoiceSpellFireHandler@@", RE::VTABLE::VoiceSpellFireHandler);
            checked.entry(".?AVWeaponAttachHandler@@", RE::VTABLE::WeaponAttachHandler);
            checked.entry(".?AVWeaponBeginDrawHandler@@", RE::VTABLE::WeaponBeginDrawHandler);
            checked.entry(".?AVWeaponBeginSheatheHandler@@", RE::VTABLE::WeaponBeginSheatheHandler);
            checked.entry(".?AVWeaponDetachHandler@@", RE::VTABLE::WeaponDetachHandler);
            checked.entry(".?AVWeaponDrawHandler@@", RE::VTABLE::WeaponDrawHandler);
            checked.entry(".?AVWeaponSheatheHandler@@", RE::VTABLE::WeaponSheatheHandler);
            checked.entry(".?AVZeroPitchHandler@@", RE::VTABLE::ZeroPitchHandler);
            checked.entry(".?AVBSIRagdollDriverSingleton@@", RE::VTABLE::BSIRagdollDriverSingleton);
            checked.entry(".?AVBSIRagdollContactListenerModifierSingleton@@", RE::VTABLE::BSIRagdollContactListenerModifierSingleton);
            checked.entry(".?AVICollisionObjectHandler@BSPSysHavokUpdateModifier@@", RE::VTABLE::BSPSysHavokUpdateModifier__ICollisionObjectHandler);
            checked.entry(".?AVBSAnimationGraphLoadScrapper@@", RE::VTABLE::BSAnimationGraphLoadScrapper);
            checked.entry(".?AVhkRemoteObjectClientSideListener@@", RE::VTABLE::hkRemoteObjectClientSideListener);
            checked.rtti(".?AVbhkMemorySystem@@", RE::RTTI::bhkMemorySystem.address());
            checked.rtti(".?AVhkbTestIdSelector@@", RE::RTTI::hkbTestIdSelector.address());
            checked.rtti(".?AVhkcdPlanarSolid@@", RE::RTTI::hkcdPlanarSolid.address());
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("RTTI entries", std::to_string(checked.descriptors));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables are their class's, {} have no ID here", checked.vtables, checked.withoutId));
        }
    }

    // every vtable entry this round writes, through the running game's RTTI
    REBENCH_PROBE("R9", "c_havok-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::VTABLE entry of the Havok classes r9 declares: each ID is its class's vtable by RTTI, its parts in order; "
                           "the RTTI entries r9 corrects name their class's type descriptor",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });

    namespace
    {
        /**
         * A declared class the graph walk can meet: its decorated RTTI name, its vtable's ID entry and its size.
         */
        struct DeclaredNode
        {
            std::string_view decorated;
            REL::RelocationID vtable;
            std::size_t size;
        };

        const std::vector<DeclaredNode>& declaredNodes()
        {
            static const std::vector<DeclaredNode> table{
                { ".?AVhkbExtrapolatingTransitionEffect@@", RE::VTABLE::hkbExtrapolatingTransitionEffect[0], sizeof(RE::hkbExtrapolatingTransitionEffect) },
                { ".?AVhkbHoldFromBlendingTransitionEffect@@", RE::VTABLE::hkbHoldFromBlendingTransitionEffect[0], sizeof(RE::hkbHoldFromBlendingTransitionEffect) },
                { ".?AVhkbGeneratorTransitionEffect@@", RE::VTABLE::hkbGeneratorTransitionEffect[0], sizeof(RE::hkbGeneratorTransitionEffect) },
                { ".?AVhkbManualSelectorTransitionEffect@@", RE::VTABLE::hkbManualSelectorTransitionEffect[0], sizeof(RE::hkbManualSelectorTransitionEffect) },
                { ".?AVhkbParametricMotionGenerator@@", RE::VTABLE::hkbParametricMotionGenerator[0], sizeof(RE::hkbParametricMotionGenerator) },
                { ".?AVhkbProceduralBlenderGenerator@@", RE::VTABLE::hkbProceduralBlenderGenerator[0], sizeof(RE::hkbProceduralBlenderGenerator) },
                { ".?AVBSBehaviorGraphSwapGenerator@@", RE::VTABLE::BSBehaviorGraphSwapGenerator[0], sizeof(RE::BSBehaviorGraphSwapGenerator) },
                { ".?AVBSCyclicBlendTransitionGenerator@@", RE::VTABLE::BSCyclicBlendTransitionGenerator[0], sizeof(RE::BSCyclicBlendTransitionGenerator) },
                { ".?AVBSOffsetAnimationGenerator@@", RE::VTABLE::BSOffsetAnimationGenerator[0], sizeof(RE::BSOffsetAnimationGenerator) },
                { ".?AVBSiStateTaggingGenerator@@", RE::VTABLE::BSiStateTaggingGenerator[0], sizeof(RE::BSiStateTaggingGenerator) },
                { ".?AVhkbAnimatedSkeletonGenerator@@", RE::VTABLE::hkbAnimatedSkeletonGenerator[0], sizeof(RE::hkbAnimatedSkeletonGenerator) },
                { ".?AVhkbBlenderGenerator@@", RE::VTABLE::hkbBlenderGenerator[0], sizeof(RE::hkbBlenderGenerator) },
                { ".?AVhkbCustomTestGenerator@@", RE::VTABLE::hkbCustomTestGenerator[0], sizeof(RE::hkbCustomTestGenerator) },
                { ".?AUhkbCustomTestGeneratorAnnotatedTypes@@", RE::VTABLE::hkbCustomTestGeneratorAnnotatedTypes[0], sizeof(RE::hkbCustomTestGeneratorAnnotatedTypes) },
                { ".?AUhkbCustomTestGeneratorBoneTypes@@", RE::VTABLE::hkbCustomTestGeneratorBoneTypes[0], sizeof(RE::hkbCustomTestGeneratorBoneTypes) },
                { ".?AUhkbCustomTestGeneratorComplexTypes@@", RE::VTABLE::hkbCustomTestGeneratorComplexTypes[0], sizeof(RE::hkbCustomTestGeneratorComplexTypes) },
                { ".?AUhkbCustomTestGeneratorHiddenTypes@@", RE::VTABLE::hkbCustomTestGeneratorHiddenTypes[0], sizeof(RE::hkbCustomTestGeneratorHiddenTypes) },
                { ".?AUhkbCustomTestGeneratorNestedTypes@@", RE::VTABLE::hkbCustomTestGeneratorNestedTypes[0], sizeof(RE::hkbCustomTestGeneratorNestedTypes) },
                { ".?AUhkbCustomTestGeneratorNestedTypesBase@@", RE::VTABLE::hkbCustomTestGeneratorNestedTypesBase[0], sizeof(RE::hkbCustomTestGeneratorNestedTypesBase) },
                { ".?AUhkbCustomTestGeneratorSimpleTypes@@", RE::VTABLE::hkbCustomTestGeneratorSimpleTypes[0], sizeof(RE::hkbCustomTestGeneratorSimpleTypes) },
                { ".?AVhkbDockingGenerator@@", RE::VTABLE::hkbDockingGenerator[0], sizeof(RE::hkbDockingGenerator) },
                { ".?AVhkbLayerGenerator@@", RE::VTABLE::hkbLayerGenerator[0], sizeof(RE::hkbLayerGenerator) },
                { ".?AVhkbManualSelectorGenerator@@", RE::VTABLE::hkbManualSelectorGenerator[0], sizeof(RE::hkbManualSelectorGenerator) },
                { ".?AVhkbModifierGenerator@@", RE::VTABLE::hkbModifierGenerator[0], sizeof(RE::hkbModifierGenerator) },
                { ".?AVhkbPinBonesGenerator@@", RE::VTABLE::hkbPinBonesGenerator[0], sizeof(RE::hkbPinBonesGenerator) },
                { ".?AVhkbPoseMatchingGenerator@@", RE::VTABLE::hkbPoseMatchingGenerator[0], sizeof(RE::hkbPoseMatchingGenerator) },
                { ".?AVhkbRadialSelectorGenerator@@", RE::VTABLE::hkbRadialSelectorGenerator[0], sizeof(RE::hkbRadialSelectorGenerator) },
                { ".?AVhkbReferencePoseGenerator@@", RE::VTABLE::hkbReferencePoseGenerator[0], sizeof(RE::hkbReferencePoseGenerator) },
                { ".?AVhkbScriptGenerator@@", RE::VTABLE::hkbScriptGenerator[0], sizeof(RE::hkbScriptGenerator) },
                { ".?AVhkbStateMachine@@", RE::VTABLE::hkbStateMachine[0], sizeof(RE::hkbStateMachine) },
                { ".?AVhkbModifier@@", RE::VTABLE::hkbModifier[0], sizeof(RE::hkbModifier) },
                { ".?AVBSComputeAddBoneAnimModifier@@", RE::VTABLE::BSComputeAddBoneAnimModifier[0], sizeof(RE::BSComputeAddBoneAnimModifier) },
                { ".?AVBSDecomposeVectorModifier@@", RE::VTABLE::BSDecomposeVectorModifier[0], sizeof(RE::BSDecomposeVectorModifier) },
                { ".?AVBSDirectAtModifier@@", RE::VTABLE::BSDirectAtModifier[0], sizeof(RE::BSDirectAtModifier) },
                { ".?AVBSDistTriggerModifier@@", RE::VTABLE::BSDistTriggerModifier[0], sizeof(RE::BSDistTriggerModifier) },
                { ".?AVBSEventEveryNEventsModifier@@", RE::VTABLE::BSEventEveryNEventsModifier[0], sizeof(RE::BSEventEveryNEventsModifier) },
                { ".?AVBSEventOnDeactivateModifier@@", RE::VTABLE::BSEventOnDeactivateModifier[0], sizeof(RE::BSEventOnDeactivateModifier) },
                { ".?AVBSEventOnFalseToTrueModifier@@", RE::VTABLE::BSEventOnFalseToTrueModifier[0], sizeof(RE::BSEventOnFalseToTrueModifier) },
                { ".?AVBSGetTimeStepModifier@@", RE::VTABLE::BSGetTimeStepModifier[0], sizeof(RE::BSGetTimeStepModifier) },
                { ".?AVBSIStateManagerModifier@@", RE::VTABLE::BSIStateManagerModifier[0], sizeof(RE::BSIStateManagerModifier) },
                { ".?AVBSInterpValueModifier@@", RE::VTABLE::BSInterpValueModifier[0], sizeof(RE::BSInterpValueModifier) },
                { ".?AVBSIsActiveModifier@@", RE::VTABLE::BSIsActiveModifier[0], sizeof(RE::BSIsActiveModifier) },
                { ".?AVBSLookAtModifier@@", RE::VTABLE::BSLookAtModifier[0], sizeof(RE::BSLookAtModifier) },
                { ".?AVBSModifyOnceModifier@@", RE::VTABLE::BSModifyOnceModifier[0], sizeof(RE::BSModifyOnceModifier) },
                { ".?AVBSPassByTargetTriggerModifier@@", RE::VTABLE::BSPassByTargetTriggerModifier[0], sizeof(RE::BSPassByTargetTriggerModifier) },
                { ".?AVBSRagdollContactListenerModifier@@", RE::VTABLE::BSRagdollContactListenerModifier[0], sizeof(RE::BSRagdollContactListenerModifier) },
                { ".?AVBSSpeedSamplerModifier@@", RE::VTABLE::BSSpeedSamplerModifier[0], sizeof(RE::BSSpeedSamplerModifier) },
                { ".?AVBSTimerModifier@@", RE::VTABLE::BSTimerModifier[0], sizeof(RE::BSTimerModifier) },
                { ".?AVBSTweenerModifier@@", RE::VTABLE::BSTweenerModifier[0], sizeof(RE::BSTweenerModifier) },
                { ".?AVhkbAlignBoneModifier@@", RE::VTABLE::hkbAlignBoneModifier[0], sizeof(RE::hkbAlignBoneModifier) },
                { ".?AVhkbAttachmentModifier@@", RE::VTABLE::hkbAttachmentModifier[0], sizeof(RE::hkbAttachmentModifier) },
                { ".?AVhkbAttributeModifier@@", RE::VTABLE::hkbAttributeModifier[0], sizeof(RE::hkbAttributeModifier) },
                { ".?AVhkbCharacterControllerModifier@@", RE::VTABLE::hkbCharacterControllerModifier[0], sizeof(RE::hkbCharacterControllerModifier) },
                { ".?AVhkbCombineTransformsModifier@@", RE::VTABLE::hkbCombineTransformsModifier[0], sizeof(RE::hkbCombineTransformsModifier) },
                { ".?AVhkbComputeDirectionModifier@@", RE::VTABLE::hkbComputeDirectionModifier[0], sizeof(RE::hkbComputeDirectionModifier) },
                { ".?AVhkbComputeRotationFromAxisAngleModifier@@", RE::VTABLE::hkbComputeRotationFromAxisAngleModifier[0], sizeof(RE::hkbComputeRotationFromAxisAngleModifier) },
                { ".?AVhkbComputeRotationToTargetModifier@@", RE::VTABLE::hkbComputeRotationToTargetModifier[0], sizeof(RE::hkbComputeRotationToTargetModifier) },
                { ".?AVhkbComputeWorldFromModelModifier@@", RE::VTABLE::hkbComputeWorldFromModelModifier[0], sizeof(RE::hkbComputeWorldFromModelModifier) },
                { ".?AVhkbDampingModifier@@", RE::VTABLE::hkbDampingModifier[0], sizeof(RE::hkbDampingModifier) },
                { ".?AVhkbDelayedModifier@@", RE::VTABLE::hkbDelayedModifier[0], sizeof(RE::hkbDelayedModifier) },
                { ".?AVhkbDetectCloseToGroundModifier@@", RE::VTABLE::hkbDetectCloseToGroundModifier[0], sizeof(RE::hkbDetectCloseToGroundModifier) },
                { ".?AVhkbEvaluateExpressionModifier@@", RE::VTABLE::hkbEvaluateExpressionModifier[0], sizeof(RE::hkbEvaluateExpressionModifier) },
                { ".?AVhkbEvaluateHandleModifier@@", RE::VTABLE::hkbEvaluateHandleModifier[0], sizeof(RE::hkbEvaluateHandleModifier) },
                { ".?AVhkbEventDrivenModifier@@", RE::VTABLE::hkbEventDrivenModifier[0], sizeof(RE::hkbEventDrivenModifier) },
                { ".?AVhkbEventsFromRangeModifier@@", RE::VTABLE::hkbEventsFromRangeModifier[0], sizeof(RE::hkbEventsFromRangeModifier) },
                { ".?AVhkbExtractRagdollPoseModifier@@", RE::VTABLE::hkbExtractRagdollPoseModifier[0], sizeof(RE::hkbExtractRagdollPoseModifier) },
                { ".?AVhkbFootIkControlsModifier@@", RE::VTABLE::hkbFootIkControlsModifier[0], sizeof(RE::hkbFootIkControlsModifier) },
                { ".?AVhkbFootIkModifier@@", RE::VTABLE::hkbFootIkModifier[0], sizeof(RE::hkbFootIkModifier) },
                { ".?AVhkbGetHandleOnBoneModifier@@", RE::VTABLE::hkbGetHandleOnBoneModifier[0], sizeof(RE::hkbGetHandleOnBoneModifier) },
                { ".?AVhkbGetUpModifier@@", RE::VTABLE::hkbGetUpModifier[0], sizeof(RE::hkbGetUpModifier) },
                { ".?AVhkbGetWorldFromModelModifier@@", RE::VTABLE::hkbGetWorldFromModelModifier[0], sizeof(RE::hkbGetWorldFromModelModifier) },
                { ".?AVhkbGravityModifier@@", RE::VTABLE::hkbGravityModifier[0], sizeof(RE::hkbGravityModifier) },
                { ".?AVhkbHandIkControlsModifier@@", RE::VTABLE::hkbHandIkControlsModifier[0], sizeof(RE::hkbHandIkControlsModifier) },
                { ".?AVhkbHandIkModifier@@", RE::VTABLE::hkbHandIkModifier[0], sizeof(RE::hkbHandIkModifier) },
                { ".?AVhkbJigglerModifier@@", RE::VTABLE::hkbJigglerModifier[0], sizeof(RE::hkbJigglerModifier) },
                { ".?AVhkbKeyframeBonesModifier@@", RE::VTABLE::hkbKeyframeBonesModifier[0], sizeof(RE::hkbKeyframeBonesModifier) },
                { ".?AVhkbLookAtModifier@@", RE::VTABLE::hkbLookAtModifier[0], sizeof(RE::hkbLookAtModifier) },
                { ".?AVhkbMirrorModifier@@", RE::VTABLE::hkbMirrorModifier[0], sizeof(RE::hkbMirrorModifier) },
                { ".?AVhkbModifierList@@", RE::VTABLE::hkbModifierList[0], sizeof(RE::hkbModifierList) },
                { ".?AVhkbModifierWrapper@@", RE::VTABLE::hkbModifierWrapper[0], sizeof(RE::hkbModifierWrapper) },
                { ".?AVhkbMoveBoneAttachmentModifier@@", RE::VTABLE::hkbMoveBoneAttachmentModifier[0], sizeof(RE::hkbMoveBoneAttachmentModifier) },
                { ".?AVhkbMoveCharacterModifier@@", RE::VTABLE::hkbMoveCharacterModifier[0], sizeof(RE::hkbMoveCharacterModifier) },
                { ".?AVhkbPoweredRagdollControlsModifier@@", RE::VTABLE::hkbPoweredRagdollControlsModifier[0], sizeof(RE::hkbPoweredRagdollControlsModifier) },
                { ".?AVhkbRigidBodyRagdollControlsModifier@@", RE::VTABLE::hkbRigidBodyRagdollControlsModifier[0], sizeof(RE::hkbRigidBodyRagdollControlsModifier) },
                { ".?AVhkbRotateCharacterModifier@@", RE::VTABLE::hkbRotateCharacterModifier[0], sizeof(RE::hkbRotateCharacterModifier) },
                { ".?AVhkbSenseHandleModifier@@", RE::VTABLE::hkbSenseHandleModifier[0], sizeof(RE::hkbSenseHandleModifier) },
                { ".?AVhkbSequence@@", RE::VTABLE::hkbSequence[0], sizeof(RE::hkbSequence) },
                { ".?AVhkbSetWorldFromModelModifier@@", RE::VTABLE::hkbSetWorldFromModelModifier[0], sizeof(RE::hkbSetWorldFromModelModifier) },
                { ".?AVhkbStateDependentModifier@@", RE::VTABLE::hkbStateDependentModifier[0], sizeof(RE::hkbStateDependentModifier) },
                { ".?AVhkbTimerModifier@@", RE::VTABLE::hkbTimerModifier[0], sizeof(RE::hkbTimerModifier) },
                { ".?AVhkbTransformVectorModifier@@", RE::VTABLE::hkbTransformVectorModifier[0], sizeof(RE::hkbTransformVectorModifier) },
                { ".?AVhkbTwistModifier@@", RE::VTABLE::hkbTwistModifier[0], sizeof(RE::hkbTwistModifier) },
            };
            return table;
        }

        /**
         * What the walk saw: the declared classes met, the sizes checked, and the first mismatch.
         */
        struct GraphWalk
        {
            std::set<std::string_view> met;
            int nodes = 0;
            int sizes = 0;
            std::string problem;
            std::set<const void*> seen;

            /**
             * One node: when RTTI names a declared class, its vtable must be the entry's address and a size Havok's
             * clone recorded (hkReferencedObject's memory size, 0 or 0xFFFF when unset) must be the class's.
             */
            void node(const RE::hkReferencedObject* a_node)
            {
                if (!a_node || !problem.empty() || !seen.insert(a_node).second) {
                    return;
                }
                ++nodes;
                const auto name = re::rttiName(a_node);
                if (!name) {
                    return;
                }
                for (const auto& d : declaredNodes()) {
                    if (d.decorated != name->decorated) {
                        continue;
                    }
                    met.insert(d.decorated);
                    const auto vtable = *reinterpret_cast<const std::uintptr_t*>(a_node);
                    if (d.vtable.id() != 0 && vtable != d.vtable.address()) {
                        problem = std::format("{} at {}: vtable {:#x}, the entry's {:#x}", d.decorated, static_cast<const void*>(a_node), vtable, d.vtable.address());
                        return;
                    }
                    const auto memory = a_node->GetMemorySize();
                    if (memory != 0 && memory != 0xFFFF) {
                        ++sizes;
                        if (memory != d.size) {
                            problem = std::format("{}: Havok allocated {:#x}, sizeof is {:#x}", d.decorated, memory, d.size);
                        }
                    }
                    return;
                }
            }

            /**
             * A graph and every template node and clone in its template-to-clone map, and the graphs those reference.
             */
            void graph(RE::hkbBehaviorGraph* a_graph, int a_depth)
            {
                if (!a_graph || a_depth > 4 || !problem.empty()) {
                    return;
                }
                node(a_graph);
                node(a_graph->rootGenerator.get());
                node(a_graph->rootGeneratorClone);
                const auto* map = a_graph->nodeTemplateToCloneMap;
                if (!map || !map->map.elem) {
                    return;
                }
                for (std::int32_t i = 0; i <= map->map.hashMod && problem.empty(); ++i) {
                    const auto& pair = map->map.elem[i];
                    if (pair.key == ~std::uint64_t{ 0 }) {
                        continue;
                    }
                    for (const auto value : { pair.key, pair.value }) {
                        auto* object = reinterpret_cast<RE::hkbNode*>(value);
                        node(object);
                        const auto name = object ? re::rttiName(object) : std::nullopt;
                        if (name && name->decorated == ".?AVhkbBehaviorReferenceGenerator@@") {
                            graph(static_cast<RE::hkbBehaviorReferenceGenerator*>(object)->behavior.get(), a_depth + 1);
                        }
                    }
                }
            }
        };
    }

    // the player's behavior graphs: every declared node class met, by RTTI, vtable and Havok's recorded size
    REBENCH_PROBE("R9", "c_havok-graph-nodes", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "The player's behavior graphs' template and clone nodes: each one RTTI names a declared Havok class has the "
                           "class's vtable, and the size Havok's clone recorded in it is the class's sizeof",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto& holder = static_cast<RE::IAnimationGraphManagerHolder&>(*player);
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!holder.HasAnimationGraphManager() || !holder.GetAnimationGraphManagerImpl(manager) || !manager || manager->graph.empty()) {
                return Step::fail("the player has no animation graph manager");
            }
            GraphWalk walk;
            for (auto& entry : manager->graph) {
                if (entry) {
                    walk.graph(entry->character.behaviorGraph.get(), 0);
                }
            }
            std::string met;
            for (const auto name : walk.met) {
                met += std::string(met.empty() ? "" : " ") + std::string(name);
            }
            ctx.note("nodes", std::to_string(walk.nodes));
            ctx.note("declared classes met", met);
            ctx.note("sizes checked", std::to_string(walk.sizes));
            if (!walk.problem.empty()) {
                return Step::fail(walk.problem);
            }
            if (walk.met.empty()) {
                return Step::fail(std::format("{} nodes, none of a declared class", walk.nodes));
            }
            return Step::pass(std::format("{} nodes, {} declared classes met, {} sizes checked", walk.nodes, walk.met.size(), walk.sizes));
        });
}

// ---- area extra
namespace re_bench::probe::r9_extra
{
    namespace
    {
        // a toolbox without items, scripts or respawn, and a 10mm pistol
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID PISTOL = 0x4822;

        template <class T>
        T* firstForm()
        {
            const auto handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return nullptr;
            }
            auto& forms = handler->GetFormArray<T>();
            return forms.empty() ? nullptr : forms[0];
        }

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, const RE::TESFormID a_base, const float a_side)
        {
            const auto base = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_base);
            if (!base) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * 150.0f + std::cos(heading) * a_side;
            position.y += std::cos(heading) * 150.0f - std::sin(heading) * a_side;
            const auto handle = game::placeInWorld(*base, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void remove(Context& ctx, RE::NiPointer<RE::TESObjectREFR>& a_reference)
        {
            if (a_reference) {
                const auto reference = a_reference;
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_reference = nullptr;
        }

        struct Placed
        {
            RE::NiPointer<RE::TESObjectREFR> box;
            RE::NiPointer<RE::TESObjectREFR> pistol;
        };

        /**
         * Places a toolbox (and a pistol when a_pistol) on step 0; the probe body runs on step 1. Every exit removes them.
         */
        template <class F>
        Step withPlaced(Context& ctx, const bool a_pistol, F&& a_check)
        {
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, placed.box);
                remove(ctx, placed.pistol);
                return a_answer;
            };
            if (ctx.step() == 0) {
                placed.box = place(ctx, TOOLBOX, -60.0f);
                if (a_pistol) {
                    placed.pistol = place(ctx, PISTOL, 60.0f);
                }
                const bool ok = placed.box && placed.box->extraList && (!a_pistol || placed.pistol);
                return ok ? Step::next() : finish(Step::fail("the references weren't placed"));
            }
            const std::optional<std::string> error = a_check(*placed.box, placed.pistol.get());
            return finish(error ? Step::fail(*error) : Step::pass("as expected"));
        }

        template <class T>
        bool has(RE::ExtraDataList& a_list)
        {
            return a_list.GetByType<T>() != nullptr;
        }

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "null";
        }

        /**
         * Typed getters against CL's tested setters or the extra's mapped field, setters against the getters CL has or
         * the extra's presence.
         */
        std::optional<std::string> checkMembers(Context& ctx, RE::TESObjectREFR& a_box)
        {
            auto& list = *a_box.extraList;

            // count: 1 without ExtraCount
            const auto countBefore = list.GetCount();
            list.SetCount(5);
            const auto countSet = list.GetCount();
            const auto countField = list.GetByType<RE::ExtraCount>() ? list.GetByType<RE::ExtraCount>()->count : -1;
            list.SetCount(1);
            ctx.note("GetCount", std::format("{} -> {} (ExtraCount {}) -> {}", countBefore, countSet, countField, list.GetCount()));
            if (countBefore != 1 || countSet != 5 || countField != 5 || list.GetCount() != 1) {
                return "GetCount doesn't follow SetCount";
            }

            // location, encounter zone (TESObjectREFR::GetEncounterZone reads the same extra first)
            const auto location = firstForm<RE::BGSLocation>();
            const auto zone = firstForm<RE::BGSEncounterZone>();
            if (!location || !zone) {
                return "no location or encounter zone form";
            }
            list.SetLocation(location);
            list.SetEncounterZone(zone);
            ctx.note("GetLocation", std::format("{} (set {})", formText(list.GetLocation()), formText(location)));
            ctx.note("GetEncounterZone", std::format("{} (set {}, the reference's {})", formText(list.GetEncounterZone()), formText(zone), formText(a_box.GetEncounterZone())));
            if (list.GetLocation() != location || list.GetEncounterZone() != zone || a_box.GetEncounterZone() != zone) {
                return "GetLocation or GetEncounterZone isn't what was set";
            }
            list.SetLocation(nullptr);
            list.SetEncounterZone(nullptr);

            // lock: TESObjectREFR::AddLock makes ExtraLock
            const auto lock = a_box.AddLock();
            ctx.note("GetLock", std::format("{} (AddLock {})", static_cast<const void*>(list.GetLock()), static_cast<const void*>(lock)));
            if (!lock || list.GetLock() != lock) {
                return "GetLock isn't the lock AddLock gave";
            }

            // detach time: CL's GetDetachTime
            list.SetDetachTime(1234);
            const auto detach = list.GetDetachTime();
            list.SetDetachTime(0);
            ctx.note("SetDetachTime", std::format("1234 -> {}, 0 -> extra {}", detach, has<RE::ExtraDetachTime>(list)));
            if (detach != 1234 || has<RE::ExtraDetachTime>(list)) {
                return "SetDetachTime didn't set ExtraDetachTime or 0 didn't remove it";
            }

            // item dropper, ash pile: the extras' handles
            const auto player = RE::PlayerCharacter::GetSingleton();
            const auto playerHandle = player->GetHandle();
            list.SetItemDropper(playerHandle);
            const auto dropper = list.GetByType<RE::ExtraItemDropper>();
            const bool dropperSet = dropper && dropper->dropper == playerHandle;
            list.SetItemDropper(RE::ObjectRefHandle{});
            list.SetAshPileRef(playerHandle);
            const auto ash = list.GetByType<RE::ExtraAshPileRef>();
            const bool ashSet = ash && ash->ashPileRef == playerHandle;
            list.SetAshPileRef(RE::ObjectRefHandle{});
            list.SetOriginalReferenceExtra(playerHandle);
            const bool original = has<RE::ExtraOriginalReference>(list);
            ctx.note("handles",
                std::format("dropper {} then {}, ash pile {} then {}, original reference {}",
                    dropperSet,
                    has<RE::ExtraItemDropper>(list),
                    ashSet,
                    has<RE::ExtraAshPileRef>(list),
                    original));
            if (!dropperSet || has<RE::ExtraItemDropper>(list) || !ashSet || has<RE::ExtraAshPileRef>(list) || !original) {
                return "SetItemDropper, SetAshPileRef or SetOriginalReferenceExtra didn't set or remove their extra";
            }
            list.RemoveExtra<RE::ExtraOriginalReference>();

            // leveled item base, lock list, scene, water, poison, time left: new getters against CL's setters
            const auto levItem = firstForm<RE::TESLevItem>();
            const auto formList = firstForm<RE::BGSListForm>();
            const auto scene = firstForm<RE::BGSScene>();
            const auto water = firstForm<RE::TESWaterForm>();
            const auto poison = firstForm<RE::AlchemyItem>();
            const auto message = firstForm<RE::BGSMessage>();
            const auto outfit = firstForm<RE::BGSOutfit>();
            if (!levItem || !formList || !scene || !water || !poison || !message || !outfit) {
                return "a form type the probe needs has none";
            }
            list.SetLeveledItemBase(levItem);
            list.SetLockList(formList);
            list.SetSceneExtra(scene);
            list.SetWaterType(water);
            list.SetPoison(poison, 3);
            list.SetTimeLeft(42.0f);
            list.SetEmittanceSource(formList);
            ctx.note("getters",
                std::format("leveled {} ({}), lock list {} ({}), scene {} ({}), water {} ({}), poison {} x{} ({}), time "
                            "left {}, emittance {}",
                    formText(list.GetLeveledItemBase()),
                    formText(levItem),
                    formText(list.GetLockList()),
                    formText(formList),
                    formText(list.GetSceneExtra()),
                    formText(scene),
                    formText(list.GetWaterType()),
                    formText(water),
                    formText(list.GetPoison()),
                    list.GetPoisonDoses(),
                    formText(poison),
                    list.GetTimeLeft(),
                    formText(list.GetEmittanceSource())));
            if (list.GetLeveledItemBase() != levItem || list.GetLockList() != formList || list.GetSceneExtra() != scene || list.GetWaterType() != water ||
                list.GetPoison() != poison || list.GetPoisonDoses() != 3 || !common::fEqual(list.GetTimeLeft(), 42.0f) || list.GetEmittanceSource() != formList) {
                return "a getter doesn't give what its setter set";
            }
            list.SetLeveledItemBase(nullptr);
            list.SetEmittanceSource(nullptr);
            if (has<RE::ExtraLeveledItemBase>(list) || has<RE::ExtraEmittanceSource>(list)) {
                return "SetLeveledItemBase(null) or SetEmittanceSource(null) kept its extra";
            }
            list.RemoveExtra<RE::ExtraTimeLeft>();
            if (!common::fEqual(list.GetTimeLeft(), -1.0f)) {
                return "GetTimeLeft without ExtraTimeLeft isn't -1";
            }

            // radius: the extra's field, 0 without one
            const auto radius = list.GetByType<RE::ExtraRadius>();
            if (!common::fEqual(list.GetRadius(), radius ? radius->radius : 0.0f)) {
                return "GetRadius isn't ExtraRadius's radius (or 0 without it)";
            }

            // messages and outfit: the extras come and go
            list.SetTeleportNameMessage(message);
            list.SetActivateText(message);
            list.SetOutfitItemExtra(outfit);
            const auto outfitExtra = list.GetByType<RE::ExtraOutfitItem>();
            const bool messagesSet = has<RE::ExtraTeleportName>(list) && has<RE::ExtraActivateText>(list);
            const bool outfitSet = outfitExtra && outfitExtra->outfit == outfit->GetFormID();
            list.SetTeleportNameMessage(nullptr);
            list.SetActivateText(nullptr);
            ctx.note("messages", std::format("set {}, outfit {}, after null {}", messagesSet, outfitSet, has<RE::ExtraTeleportName>(list) || has<RE::ExtraActivateText>(list)));
            if (!messagesSet || !outfitSet || has<RE::ExtraTeleportName>(list) || has<RE::ExtraActivateText>(list)) {
                return "SetTeleportNameMessage, SetActivateText or SetOutfitItemExtra didn't set or remove their extra";
            }
            list.RemoveExtra<RE::ExtraOutfitItem>();

            // editor location: ExtraStartingPosition's location
            list.SetEditorLocation(location);
            const auto start = list.GetByType<RE::ExtraStartingPosition>();
            ctx.note("GetEditorLocation",
                std::format("{} (ExtraStartingPosition {}, set {})", formText(list.GetEditorLocation()), formText(start ? start->location : nullptr), formText(location)));
            if (!start || start->location != location || list.GetEditorLocation() != location) {
                return "SetEditorLocation or GetEditorLocation doesn't match ExtraStartingPosition";
            }

            // activate-parent-only flag, refraction
            list.SetActivateParentOnly(true);
            const bool only = list.IsActivateParentOnly();
            list.SetActivateParentOnly(false);
            list.SetRefractionPropertyExtra(true, 0.5f);
            const bool refraction = has<RE::ExtraRefractionProperty>(list);
            list.SetRefractionPropertyExtra(false, 0.0f);
            ctx.note("flags",
                std::format("activate parent only {} then {}, refraction {} then {}", only, list.IsActivateParentOnly(), refraction, has<RE::ExtraRefractionProperty>(list)));
            if (!only || list.IsActivateParentOnly() || !refraction || has<RE::ExtraRefractionProperty>(list)) {
                return "SetActivateParentOnly / IsActivateParentOnly or SetRefractionPropertyExtra don't agree";
            }
            return std::nullopt;
        }

        /**
         * ExtraLightData's setters against its mapped fields; GetLightEndDistanceCap against the field.
         */
        std::optional<std::string> checkLight(Context& ctx, RE::TESObjectREFR& a_box)
        {
            auto& list = *a_box.extraList;
            list.SetLightFOV(77.0f);
            list.SetLightShadowDepthBias(0.25f);
            list.SetLightVolumetricIntensity(0.5f);
            const auto extra = list.GetByType<RE::ExtraLightData>();
            if (!extra) {
                return "SetLightFOV added no ExtraLightData";
            }
            ctx.note("light",
                std::format("fov {}, bias {}, volumetric {}, end cap {} (field {})",
                    extra->data.fov,
                    extra->data.shadowDepthBias,
                    extra->data.volumetricIntensity,
                    list.GetLightEndDistanceCap(),
                    extra->data.endDistanceCap));
            if (!common::fEqual(extra->data.fov, 77.0f) || !common::fEqual(extra->data.shadowDepthBias, 0.25f) || !common::fEqual(extra->data.volumetricIntensity, 0.5f) ||
                !common::fEqual(list.GetLightEndDistanceCap(), extra->data.endDistanceCap)) {
                return "a light setter didn't write its field, or GetLightEndDistanceCap isn't the field";
            }
            auto copy = extra->data;
            copy.fov = 66.0f;
            list.SetLightData(copy);
            const auto after = list.GetByType<RE::ExtraLightData>();
            if (!after || !common::fEqual(after->data.fov, 66.0f)) {
                return "SetLightData didn't copy the data";
            }
            list.RemoveExtra<RE::ExtraLightData>();
            return std::nullopt;
        }

        /**
         * GetLinkedRef against TESObjectREFR::SetLinkedRef (tested); ExtraLinkedRef::SetLinkedRef and
         * SetLinkedRefsTransient against ExtraLinkedRef's mapped links and flag.
         */
        std::optional<std::string> checkLinks(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            auto& list = *a_box.extraList;
            const auto keyword = firstForm<RE::BGSKeyword>();
            if (!keyword) {
                return "no keyword form";
            }
            a_box.SetLinkedRef(&a_pistol, keyword);
            const auto linked = list.GetLinkedRef(keyword);
            const auto unlinked = list.GetLinkedRef(nullptr);
            list.SetLinkedRefsTransient(true);
            const auto extra = list.GetByType<RE::ExtraLinkedRef>();
            const bool transient = extra && extra->transientRefs;
            list.SetLinkedRefsTransient(false);
            ctx.note("GetLinkedRef",
                std::format("{} (linked {}), without a keyword {}, transient {} then {}",
                    formText(linked),
                    formText(&a_pistol),
                    formText(unlinked),
                    transient,
                    extra && extra->transientRefs));
            if (linked != &a_pistol || unlinked || !transient || !extra || extra->transientRefs) {
                return "GetLinkedRef or SetLinkedRefsTransient don't follow the link";
            }
            extra->SetLinkedRef(keyword, nullptr, false);
            bool emptied = false;
            for (const auto& link : extra->linkedRefs) {
                emptied = emptied || (link.keyword == keyword && !link.ref);
            }
            ctx.note("ExtraLinkedRef::SetLinkedRef", std::format("null empties the keyword's entry: {}, GetLinkedRef {}", emptied, formText(list.GetLinkedRef(keyword))));
            if (!emptied || list.GetLinkedRef(keyword)) {
                return "ExtraLinkedRef::SetLinkedRef(keyword, null) didn't empty the keyword's link";
            }
            return std::nullopt;
        }

        /**
         * Keyword overrides: CL's AddKeywordOverride (tested) makes one; ExtraKeywords::GetOverride and both
         * ApplyKeywordOverrides read it back.
         */
        std::optional<std::string> checkKeywords(Context& ctx, RE::TESObjectREFR& a_box)
        {
            auto& list = *a_box.extraList;
            const auto keyword = firstForm<RE::BGSKeyword>();
            if (!keyword) {
                return "no keyword form";
            }
            list.AddKeywordOverride(*keyword, true);
            const auto extra = list.GetByType<RE::ExtraKeywords>();
            bool has = false;
            const bool overridden = extra && extra->GetOverride(*keyword, has);
            const bool applied = list.ApplyKeywordOverrides(*keyword, false);
            RE::BSScrapArray<RE::BGSKeyword*> keywords;
            list.ApplyKeywordOverrides(keywords);
            bool added = false;
            for (const auto entry : keywords) {
                added = added || entry == keyword;
            }
            list.RemoveKeywordOverride(*keyword);
            ctx.note("keywords", std::format("GetOverride {} (has {}), ApplyKeywordOverrides(false) {}, added to an empty array {}", overridden, has, applied, added));
            if (!overridden || !has || !applied || !added) {
                return "an override CL added isn't what GetOverride or ApplyKeywordOverrides give";
            }
            return std::nullopt;
        }

        bool listed(RE::BSSimpleList<RE::ObjectRefHandle>* a_list, const RE::ObjectRefHandle& a_handle)
        {
            if (a_list) {
                for (const auto& entry : *a_list) {
                    if (entry == a_handle) {
                        return true;
                    }
                }
            }
            return false;
        }

        /**
         * Enable-state children and dropped items: the lists the extras keep, through CL's tested GetDroppedItemList.
         */
        std::optional<std::string> checkLists(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            auto& list = *a_box.extraList;
            const auto pistol = a_pistol.GetHandle();
            list.AddEnableStateChild(pistol);
            const bool child = listed(list.GetEnableStateChildren(), pistol);
            list.RemoveEnableStateChild(pistol);
            const bool childAfter = listed(list.GetEnableStateChildren(), pistol);

            list.AddDroppedItem(&a_pistol);
            const bool dropped = listed(list.GetDroppedItemList(), pistol);
            RE::NiPointer<RE::TESObjectREFR> shield;
            list.GetDroppedShieldTorchStaff(shield);
            list.RemoveDroppedItem(pistol);
            ctx.note("lists", std::format("enable child {} then {}, dropped {}, shield/torch/staff {}", child, childAfter, dropped, formText(shield.get())));
            if (!child || childAfter || !dropped || shield) {
                return "the enable-state children or dropped items don't follow Add/Remove, or a pistol counts as a shield";
            }
            return std::nullopt;
        }

        /**
         * Getters returning a handle (through the hidden pointer, REL's member struct-return rule): the head-track target
         * and acoustic parent CL's setters put there; the portal and plane getters give an empty handle without their extra.
         */
        std::optional<std::string> checkHandles(Context& ctx, RE::TESObjectREFR& a_box)
        {
            auto& list = *a_box.extraList;
            const auto player = RE::PlayerCharacter::GetSingleton()->GetHandle();
            list.SetHeadTrackTargetExtra(player);
            list.SetAcousticParent(player);
            const auto target = list.GetHeadTrackTargetExtra();
            const auto acoustic = list.GetAcousticParent();
            const auto portal = list.GetPortalLinkedRoomRef(0);
            const auto plane = list.GetLinkedPlaneRef(0);
            ctx.note("handles",
                std::format("head track {:X}, acoustic {:X} (player {:X}), portal room {:X}, plane {:X}",
                    target.native_handle(),
                    acoustic.native_handle(),
                    player.native_handle(),
                    portal.native_handle(),
                    plane.native_handle()));
            if (target != player || acoustic != player || portal || plane) {
                return "a handle getter doesn't give what was set, or isn't empty without its extra";
            }
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R9", "extra-members", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "ExtraDataList's typed getters and setters on a placed toolbox's list: count, location, encounter zone, "
                           "lock, detach time, dropper, ash pile, leveled base, lock list, scene, water, poison, time left, "
                           "radius, messages, outfit, editor location, flags",
        },
        [](Context& ctx) -> Step {
            return withPlaced(ctx, false, [&](RE::TESObjectREFR& a_box, RE::TESObjectREFR*) {
                auto error = checkMembers(ctx, a_box);
                return error ? error : checkLight(ctx, a_box);
            });
        });

    REBENCH_PROBE("R9", "extra-links", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "Linked references, keyword overrides, enable-state children and dropped items on a placed toolbox "
                           "and pistol",
        },
        [](Context& ctx) -> Step {
            return withPlaced(ctx, true, [&](RE::TESObjectREFR& a_box, RE::TESObjectREFR* a_pistol) {
                auto error = checkLinks(ctx, a_box, *a_pistol);
                error = error ? error : checkKeywords(ctx, a_box);
                return error ? error : checkLists(ctx, a_box, *a_pistol);
            });
        });

    REBENCH_PROBE("R9", "extra-handles", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "ExtraDataList getters that return a handle (REL's member struct-return rule): head-track target, "
                           "acoustic parent, portal room, occlusion plane",
        },
        [](Context& ctx) -> Step {
            return withPlaced(ctx, false, [&](RE::TESObjectREFR& a_box, RE::TESObjectREFR*) {
                return checkHandles(ctx, a_box);
            });
        });
}

// ---- area actor
namespace re_bench::probe::r9_actor
{
    namespace
    {
        // WorkshopNPC, a settler every runtime has
        constexpr RE::TESFormID SETTLER = 0x20593;
        // the 10mm pistol
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t EQUIP_FRAMES = 600;

        const char* yesNo(const bool a_value)
        {
            return a_value ? "yes" : "no";
        }

        /**
         * The readers that need no state of their own, on one actor, against what they must give: IsUnique by the
         * original base's own flag, IsFightingOrAlarmed when IsInCombat, CanFlyHere without a worldspace, IsEating when
         * the process eats, GetSpeakingTopic by currentSpeakingTopicID, GetSkippingRestofGreeting without a greeting.
         * The others are noted. An error text, or nothing.
         */
        std::optional<std::string> checkReaders(Context& ctx, RE::Actor& a_actor, const std::string_view a_who)
        {
            const auto key = [&](const std::string_view a_what) {
                return std::format("{} {}", a_who, a_what);
            };
            const auto* original = a_actor.GetOriginalObjectReference();
            const auto* npc = original && original->GetFormType() == RE::ENUM_FORM_ID::kNPC_ ? static_cast<const RE::TESNPC*>(original) : nullptr;
            const bool unique = a_actor.IsUnique();
            ctx.note(key("unique"), yesNo(unique));
            if (npc && unique != npc->IsUnique()) {
                return std::format("{}: IsUnique isn't the original base's unique flag", a_who);
            }

            const bool fighting = a_actor.IsFightingOrAlarmed();
            ctx.note(key("fighting or alarmed"), std::format("{} (in combat {})", yesNo(fighting), yesNo(a_actor.IsInCombat())));
            if (a_actor.IsInCombat() && !fighting) {
                return std::format("{}: in combat but IsFightingOrAlarmed says no", a_who);
            }

            const bool canFly = a_actor.CanFlyHere();
            ctx.note(key("can fly here"), yesNo(canFly));
            if (!a_actor.GetWorldSpace() && canFly) {
                return std::format("{}: CanFlyHere without a worldspace", a_who);
            }

            auto* process = a_actor.currentProcess;
            const bool eating = a_actor.IsEating();
            ctx.note(key("eating"), yesNo(eating));
            if (process && process->GetEating() && !eating) {
                return std::format("{}: the process eats but IsEating says no", a_who);
            }

            ctx.note(key("no rumors, graph driven"), std::format("{}, {}", yesNo(a_actor.HasNoRumors()), yesNo(a_actor.IsGraphSetGraphDriven())));
            ctx.note(key("surfacing, swim at surface, may fall, double gravity"),
                std::format("{}, {}, {}, {}",
                    yesNo(a_actor.IsSurfacing()),
                    yesNo(a_actor.ShouldSwimAtSurface()),
                    yesNo(a_actor.IsAllowedToFall()),
                    yesNo(a_actor.QDoubleGravity())));

            if (process) {
                const auto* topic = process->GetSpeakingTopic();
                const auto id = process->currentSpeakingTopicID;
                ctx.note(key("speaking topic"), std::format("{:08X} -> {:08X}", id, topic ? topic->GetFormID() : 0));
                if (id == 0 ? topic != nullptr : topic && topic->GetFormID() != id) {
                    return std::format("{}: GetSpeakingTopic isn't the form of currentSpeakingTopicID", a_who);
                }
                const bool skipping = process->GetSkippingRestofGreeting();
                ctx.note(key("skipping rest of greeting"), yesNo(skipping));
                if ((!process->high || !process->high->greetTopic) && skipping) {
                    return std::format("{}: GetSkippingRestofGreeting without a greeting", a_who);
                }
            }
            return std::nullopt;
        }

        struct Settler
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0;
            int phase = 0; // 0 placing, 1 checks and equip, 2 waits for the pistol, 3 waits for it to go
        };

        /**
         * Deletes the settler and answers with a_answer.
         */
        Step finish(Context& ctx, Settler& a_settler, Step a_answer)
        {
            if (const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_settler = {};
            return a_answer;
        }

        /**
         * The settler's own checks: ModHeading by data.angle.z (a turn by the delta, or none where SetHeading declines),
         * Get3DUpdateFlag after the tested Set3DUpdateFlag, ComputeCanInitiateDialogueWithNPC's two refusals (the same
         * actor, the player as target), SetInjured and ClearTarget after the tested SetTarget. An error text, or nothing.
         */
        std::optional<std::string> checkSettler(Context& ctx, RE::Actor& a_actor)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* process = a_actor.currentProcess;

            constexpr float delta = 0.25f;
            const float before = a_actor.data.angle.z;
            a_actor.ModHeading(delta);
            const float after = a_actor.data.angle.z;
            const float turned = std::remainder(after - before, 2.0f * std::numbers::pi_v<float>);
            ctx.note("heading", std::format("{:.4f} -> {:.4f}", before, after));
            // SetHeading leaves the angle alone in some states (a movement controller that keeps it): a turn, if any,
            // is by delta
            if (std::abs(turned) > 0.001f && std::abs(turned - delta) > 0.001f) {
                return std::format("ModHeading turned by {:.4f}, not {:.2f}", turned, delta);
            }

            const bool scaleBefore = process->Get3DUpdateFlag(RE::RESET_3D_FLAGS::kScale);
            process->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kScale);
            const bool scaleAfter = process->Get3DUpdateFlag(RE::RESET_3D_FLAGS::kScale);
            ctx.note("3D update flag kScale", std::format("{} -> {}", yesNo(scaleBefore), yesNo(scaleAfter)));
            if (!scaleAfter) {
                return "Get3DUpdateFlag doesn't see the flag Set3DUpdateFlag set";
            }

            if (process->ComputeCanInitiateDialogueWithNPC(&a_actor, &player, false)) {
                return "ComputeCanInitiateDialogueWithNPC says yes with the player as target";
            }
            if (process->ComputeCanInitiateDialogueWithNPC(&a_actor, &a_actor, false)) {
                return "ComputeCanInitiateDialogueWithNPC says yes to the actor itself";
            }

            a_actor.SetInjured(true);
            a_actor.SetInjured(false);

            process->SetTarget(&a_actor, player.GetHandle());
            const auto set = process->target.native_handle();
            process->ClearTarget();
            ctx.note("target", std::format("{:08X} after SetTarget, {:08X} after ClearTarget", set, process->target.native_handle()));
            return std::nullopt;
        }

        Step settlerSteps(Context& ctx, Settler& a_settler)
        {
            if (a_settler.phase == 0) {
                if (ctx.step() == 0) {
                    auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                    if (!base) {
                        return Step::fail("there is no settler");
                    }
                    const auto& player = *RE::PlayerCharacter::GetSingleton();
                    auto position = player.data.location;
                    position.x += std::sin(player.data.angle.z) * 250.0f;
                    position.y += std::cos(player.data.angle.z) * 250.0f;
                    a_settler.handle = game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                    const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                    if (!reference) {
                        return Step::fail("the settler wasn't placed");
                    }
                    ctx.ownRef(reference->GetFormID());
                    return Step::next();
                }
                const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
                const auto* process = actor ? actor->currentProcess : nullptr;
                if (process && process->high && process->middleHigh && actor->Get3D()) {
                    a_settler.phase = 1;
                } else if (++a_settler.waited > PLACING_FRAMES) {
                    return finish(ctx, a_settler, Step::fail(std::format("no AI after {} frames", PLACING_FRAMES)));
                }
                return Step::next();
            }

            const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor || !actor->currentProcess) {
                return finish(ctx, a_settler, Step::fail("the settler is gone"));
            }
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            if (!gun) {
                return finish(ctx, a_settler, Step::fail("there is no 10mm pistol"));
            }
            RE::ObjectEquipParams params;
            params.equipSlot = RE::BGSEquipType::GetEquipSlotForForm(gun, nullptr);

            if (a_settler.phase == 1) {
                if (auto error = checkReaders(ctx, *RE::PlayerCharacter::GetSingleton(), "player")) {
                    return finish(ctx, a_settler, Step::fail(*error));
                }
                if (auto error = checkReaders(ctx, *actor, "settler")) {
                    return finish(ctx, a_settler, Step::fail(*error));
                }
                if (auto error = checkSettler(ctx, *actor)) {
                    return finish(ctx, a_settler, Step::fail(*error));
                }
                ctx.note("queues the equip", yesNo(actor->ShouldQueueEquipObject(gun)));
                actor->AddObjectToContainer(gun, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                actor->QueueEquipObject(gun, params);
                a_settler.phase = 2;
                return Step::next();
            }
            const bool holds = actor->GetCurrentWeapon(RE::BGSEquipIndex{ 0 }).object == gun;
            if (a_settler.phase == 2) {
                if (!holds) {
                    return ++a_settler.since < EQUIP_FRAMES ? Step::next() : finish(ctx, a_settler, Step::fail("QueueEquipObject: the settler doesn't take the pistol"));
                }
                ctx.note("pistol equipped after", std::format("{} frames", a_settler.since));
                actor->QueueUnequipObject(gun, params);
                a_settler.since = 0;
                a_settler.phase = 3;
                return Step::next();
            }
            if (holds) {
                return ++a_settler.since < EQUIP_FRAMES ? Step::next() : finish(ctx, a_settler, Step::fail("QueueUnequipObject: the settler keeps the pistol"));
            }
            ctx.note("pistol unequipped after", std::format("{} frames", a_settler.since));
            return finish(ctx, a_settler, Step::pass("the readers hold on the player and the settler; heading, 3D flag, target and the queued equip work"));
        }
    }

    REBENCH_PROBE("R9", "actor-settler", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2200,
            .description = "Actor's and AIProcess's r9 readers on the player and a settler of the probe's own; the settler's ModHeading, "
                           "Get3DUpdateFlag, ComputeCanInitiateDialogueWithNPC, SetInjured, ClearTarget, QueueEquipObject and QueueUnequipObject",
        },
        [](Context& ctx) {
            return settlerSteps(ctx, ctx.state<Settler>());
        });
}

// ---- area control
namespace re_bench::probe::r9_control
{
    namespace
    {
        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        bool isState(const RE::PlayerCamera& a_camera, const RE::CameraState a_state)
        {
            const auto* current = a_camera.currentState.get();
            return current && current == a_camera.cameraStates[a_state].get();
        }

        /**
         * The camera's queries against what the engine's own data says: the FOV members, the current state, the third
         * person camera node and the player's scale, the physics body's own ID; the attack handler's hold times; the
         * player's movement speed.
         */
        Step queries(Context& ctx)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* controls = RE::PlayerControls::GetSingleton();
            if (!camera || !player || !controls) {
                return Step::fail("no camera, player or controls");
            }
            if (className(camera) != "PlayerCamera") {
                return Step::fail("the camera singleton is a " + className(camera));
            }
            std::string wrong;

            // GetAdjusted1stPersonFOV: the FOV members, added as the engine does
            const float adjusted = camera->GetAdjusted1stPersonFOV();
            const float fov = camera->firstPersonFOV + (camera->adjustFOV ? camera->fovAnimatorAdjust + camera->fovAdjustCurrent : 0.0f);
            if (!f4cf::common::fEqual(adjusted, fov)) {
                wrong += std::format(" adjusted FOV {} for {}", adjusted, fov);
            }
            ctx.note("adjusted FOV", std::format("{} (adjustFOV {})", adjusted, camera->adjustFOV));

            // CanActivateObjects: enabled, and the current state one that activates
            bool activates = isState(*camera, RE::CameraStates::kFirstPerson) || isState(*camera, RE::CameraStates::kMount) ||
                             (isState(*camera, RE::CameraStates::k3rdPerson) && !player->IsOnMount());
#ifdef ENABLE_FALLOUT_VR
            activates = activates || isState(*camera, RE::CameraStates::kVR);
#endif
            activates = activates && camera->enabled;
            if (camera->CanActivateObjects() != activates) {
                wrong += std::format(" CanActivateObjects {} for {}", !activates, activates);
            }
            ctx.note("can activate", activates ? "true" : "false");

            // Get3rdPersonCameraEyeHeight: the third person camera node's local z times the player's scale
            const float eye = camera->Get3rdPersonCameraEyeHeight();
            const auto* third = static_cast<const RE::ThirdPersonState*>(camera->cameraStates[RE::CameraStates::k3rdPerson].get());
            if (third && third->thirdPersonCameraObj) {
                const float height = third->thirdPersonCameraObj->local.translate.z * player->GetScale();
                if (!f4cf::common::fEqual(eye, height)) {
                    wrong += std::format(" eye height {} for {}", eye, height);
                }
            } else if (!f4cf::common::fEqual(eye, 120.0f)) {
                wrong += std::format(" eye height {} without a camera node", eye);
            }
            ctx.note("eye height", std::format("{}", eye));

            // GetBody: the body cameraBodyID names, whose own ID is cameraBodyID
            const auto* body = camera->GetBody();
            const bool hasBody = camera->physicsWorld && camera->cameraBodyID.value != 0x7FFF'FFFF;
            if (hasBody != (body != nullptr) || (body && body->bodyId.value != camera->cameraBodyID.value)) {
                wrong += std::format(" body {} for ID {:X}", body ? body->bodyId.value : 0xFFFF'FFFFu, camera->cameraBodyID.value);
            }
            ctx.note("camera body", hasBody ? std::format("{:X}", camera->cameraBodyID.value) : "none");

            // AllowCharacterRotation: no observable to compare; it must return
            ctx.note("allow character rotation", camera->AllowCharacterRotation() ? "true" : "false");

            // PlayerControls' hold times: the attack handler's
            const auto* attack = controls->attackHandler;
            const float held = attack ? attack->rightAttackHeldSeconds : -1.0f;
            const float last = attack ? attack->rightAttackLastHeldSeconds : -1.0f;
            if (!f4cf::common::fEqual(controls->GetRightAttackHeldSeconds(), held) || !f4cf::common::fEqual(controls->GetRightAttackLastHeldSeconds(), last)) {
                wrong += std::format(" hold times {} {} for {} {}", controls->GetRightAttackHeldSeconds(), controls->GetRightAttackLastHeldSeconds(), held, last);
            }

            // IMovementState::RequestedMoving: the player's movement speed against 5
            const RE::IMovementState& movement = *player;
            const float speed = movement.DoGetMovementSpeed();
            if (movement.RequestedMoving() != (speed >= 5.0f)) {
                wrong += std::format(" RequestedMoving {} at speed {}", movement.RequestedMoving(), speed);
            }
            ctx.note("movement speed", std::format("{}", speed));

            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return Step::pass("FOV, activation, eye height, body, hold times and RequestedMoving agree with the engine's data");
        }

        /**
         * The camera's flag setters, each read back and put back as it was; UpdateCameraHeading, RestoreCollidedActorFade
         * and ProcessWeaponDrawnChange (with the player's own drawn state) are called and leave the camera sound.
         */
        Step setters(Context& ctx)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!camera || !player) {
                return Step::fail("no camera or player");
            }
            auto* first = static_cast<RE::FirstPersonState*>(camera->cameraStates[RE::CameraStates::kFirstPerson].get());
            if (!first || className(first) != "FirstPersonState") {
                return Step::fail("the first person state is a " + className(first));
            }
            std::string wrong;

            // Set1stPersonCameraPitchOverride: the first person state's flag at +0x81
            const bool pitchOverride = first->cameraPitchOverride;
            camera->Set1stPersonCameraPitchOverride(!pitchOverride);
            if (first->cameraPitchOverride != !pitchOverride) {
                wrong += " pitch override not set";
            }
            camera->Set1stPersonCameraPitchOverride(pitchOverride);
            if (first->cameraPitchOverride != pitchOverride) {
                wrong += " pitch override not restored";
            }

            // SetZeroOutPitch: zeroOutPitch both ways; setting it restarts the return to zero
            const bool zeroOut = camera->zeroOutPitch;
            camera->SetZeroOutPitch(false);
            const bool cleared = !camera->zeroOutPitch;
            camera->SetZeroOutPitch(true);
            const bool set = camera->zeroOutPitch && f4cf::common::fEqual(camera->timeInPitchZero, 0.0f);
            camera->SetZeroOutPitch(zeroOut);
            if (!cleared || !set || camera->zeroOutPitch != zeroOut) {
                wrong += std::format(" zeroOutPitch cleared {} set {} restored {}", cleared, set, camera->zeroOutPitch == zeroOut);
            }

            // UpdateCameraHeading: a finite heading
            camera->UpdateCameraHeading();
            if (!std::isfinite(camera->heading)) {
                wrong += " heading not finite";
            }
            ctx.note("heading", std::format("{}", camera->heading));

            // RestoreCollidedActorFade: without a collided actor nothing changes; with one the player is fully visible
            const bool hadCollided = camera->savedCollidedActor.get() != nullptr;
            camera->RestoreCollidedActorFade();
            if (hadCollided && (!f4cf::common::fEqual(camera->curPlayerVisible, 1.0f) || camera->savedCollidedActor.get())) {
                wrong += " collided actor not restored";
            }
            ctx.note("collided actor", hadCollided ? "yes" : "no");

            // ProcessWeaponDrawnChange: the player's own state, handed to the third person state
            camera->ProcessWeaponDrawnChange(player->GetWeaponMagicDrawn());
            if (!camera->currentState) {
                wrong += " no current state";
            }

            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return Step::pass("pitch override and zeroOutPitch set and restored; heading, fade and weapon change calls sound");
        }

        std::vector<RE::TESPackage*> order(const RE::PackageList& a_list)
        {
            std::vector<RE::TESPackage*> found;
            for (auto* package : a_list.listPackages) {
                if (package) {
                    found.push_back(package);
                }
            }
            return found;
        }

        /**
         * PackageList's edits on two lists the probe makes, read back by walking the lists; both are emptied with
         * RemovePackage, so the engine frees every node it made.
         */
        Step packages(Context& ctx)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) {
                return Step::fail("no data handler");
            }
            std::vector<RE::TESPackage*> forms;
            for (auto* package : data->GetFormArray<RE::TESPackage>()) {
                if (package && std::find(forms.begin(), forms.end(), package) == forms.end()) {
                    forms.push_back(package);
                }
                if (forms.size() == 4) {
                    break;
                }
            }
            if (forms.size() < 4) {
                return Step::fail(std::format("{} packages", forms.size()));
            }
            auto* a = forms[0];
            auto* b = forms[1];
            auto* c = forms[2];
            auto* other = forms[3];
            using List = std::vector<RE::TESPackage*>;
            const auto show = [](const List& a_list) {
                std::string text;
                for (const auto* package : a_list) {
                    text += std::format(" {:08X}", package->GetFormID());
                }
                return text;
            };
            std::string wrong;
            RE::PackageList list;
            RE::PackageList copy;
            list.AddPackage(a);
            list.AddPackage(b);
            list.AddPackage(c);
            if (order(list) != List{ a, b, c }) {
                wrong += " AddPackage:" + show(order(list));
            }
            const bool down = list.MovePackage(a, true);
            const auto afterDown = order(list);
            const bool up = list.MovePackage(a, false);
            const auto afterUp = order(list);
            if (!down || afterDown != List{ b, a, c } || !up || afterUp != List{ a, b, c }) {
                wrong += std::format(" MovePackage {} {}:{} /{}", down, up, show(afterDown), show(afterUp));
            }
            if (list.MovePackage(other, true)) {
                wrong += " MovePackage found a package the list lacks";
            }
            copy.AddPackage(other);
            copy.Copy(&list);
            if (order(copy) != List{ a, b, c }) {
                wrong += " Copy:" + show(order(copy));
            }
            list.RemovePackage(b);
            if (order(list) != List{ a, c }) {
                wrong += " RemovePackage:" + show(order(list));
            }
            for (auto* package : { a, c }) {
                list.RemovePackage(package);
            }
            for (auto* package : { a, b, c }) {
                copy.RemovePackage(package);
            }
            if (!list.listPackages.empty() || !copy.listPackages.empty()) {
                wrong += " the lists aren't empty after RemovePackage";
            }
            ctx.note("packages", show(List{ a, b, c, other }));
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return Step::pass("AddPackage, MovePackage both ways, Copy and RemovePackage give the expected orders");
        }
    }

    // The camera's queries and the controls' hold times against the engine's own data; the player's RequestedMoving.
    REBENCH_PROBE("R9", "control-queries", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "PlayerCamera GetAdjusted1stPersonFOV / CanActivateObjects / Get3rdPersonCameraEyeHeight / GetBody / AllowCharacterRotation, "
                           "PlayerControls GetRightAttack(Last)HeldSeconds, IMovementState::RequestedMoving on the player",
        },
        [](Context& ctx) -> Step {
            return queries(ctx);
        });

    // The camera's flag setters read back and restored; heading, collided-actor fade and weapon-drawn calls.
    REBENCH_PROBE("R9", "control-setters", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "PlayerCamera Set1stPersonCameraPitchOverride / SetZeroOutPitch set and restored; UpdateCameraHeading, "
                           "RestoreCollidedActorFade, ProcessWeaponDrawnChange",
        },
        [](Context& ctx) -> Step {
            return setters(ctx);
        });

    // PackageList on two lists the probe makes and empties again.
    REBENCH_PROBE("R9", "control-packages", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "PackageList AddPackage / MovePackage / Copy / RemovePackage on the probe's own lists",
        },
        [](Context& ctx) -> Step {
            return packages(ctx);
        });
}

// ---- area papyrus
namespace re_bench::probe::r9_papyrus
{
    namespace
    {
        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        RE::BSTSmartPointer<RE::BSScript::IVirtualMachine> virtualMachine()
        {
            const auto game = RE::GameVM::GetSingleton();
            return game ? game->GetVM() : nullptr;
        }

        /**
         * The object types the VM has loaded and linked valid, read from its type map under its lock.
         */
        std::vector<RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo>> linkedTypes(std::string& a_error)
        {
            std::vector<RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo>> types;
            const auto vm = virtualMachine();
            if (!vm || className(vm.get()) != "BSScript::Internal::VirtualMachine") {
                a_error = "the VM is a " + className(vm.get());
                return types;
            }
            const auto& internal = static_cast<const RE::BSScript::Internal::VirtualMachine&>(*vm);
            const RE::BSAutoLock lock{ internal.typeInfoLock };
            for (const auto& [name, type] : internal.objectTypeMap) {
                if (type && type->Valid()) {
                    types.push_back(type);
                }
            }
            return types;
        }

        bool sameValue(const RE::BSScript::Variable& a_left, const RE::BSScript::Variable& a_right)
        {
            // the value is private: its 8 bytes follow the type
            static_assert(sizeof(RE::BSScript::Variable) == 0x10);
            return a_left.GetType().GetRawType() == a_right.GetType().GetRawType() &&
                   std::memcmp(reinterpret_cast<const std::byte*>(&a_left) + 8, reinterpret_cast<const std::byte*>(&a_right) + 8, 8) == 0;
        }

        /**
         * One linked type's queries against its own lists: variables (by name, index and the name array, own and the
         * parents'), user flags on variables, properties, property groups and state functions, named states, global
         * functions, initial values; names it lacks find nothing.
         */
        // the first variable whose initial value differs from its entry by the own index [0] and the type-wide one [1]
        std::string initialMiss[2];

        void checkType(const RE::BSScript::ObjectTypeInfo& a_type, std::string& a_wrong, std::uint32_t (&a_counts)[6], bool& a_parentIndex, bool& a_ownIndex)
        {
            using RE::BSFixedString;
            const char* typeName = a_type.GetName();
            const auto own = a_type.GetNumVariables();
            const auto total = a_type.GetTotalNumVariables();
            const auto parents = total - own;

            // the user flags of the type and their masks (GetUserFlagValue, tested)
            std::vector<std::pair<BSFixedString, std::uint32_t>> flags;
            const auto* userFlags = a_type.GetUserFlagIter();
            for (std::uint32_t i = 0; i < a_type.GetNumUserFlags(); ++i) {
                const auto flag = userFlags[i].GetUserFlag();
                flags.emplace_back(flag, a_type.GetUserFlagValue(flag, true));
            }

            // the name array against GetNameForVariable (tested), and GetVariableFromIndex against the own list
            RE::BSScrapArray<BSFixedString> names;
            a_type.GetVariableNameArray(names);
            if (names.size() != total) {
                a_wrong += std::format(" {}: {} names for {} variables", typeName, names.size(), total);
                return;
            }
            const auto* info = a_type.GetVariableIter();
            for (std::uint32_t k = 0; k < total; ++k) {
                BSFixedString name;
                if (!a_type.GetNameForVariable(name, k) || name != names[k]) {
                    a_wrong += std::format(" {}: name {} is {}", typeName, k, names[k].c_str());
                    return;
                }
                const auto* found = a_type.GetVariableFromIndex(k);
                if (k >= parents ? found != std::addressof(info[k - parents]) : (!found || found->name != names[k])) {
                    a_wrong += std::format(" {}: variable {} by index", typeName, k);
                    return;
                }
            }
            ++a_counts[0];

            // own variables: found, their type, their user flags
            for (std::uint32_t i = 0; i < own; ++i) {
                const auto& variable = info[i].name;
                if (!a_type.HasVariable(variable, true) || !a_type.HasVariableRecurse(variable, true) ||
                    a_type.GetVariable(variable, true).GetRawType() != info[i].type.GetRawType()) {
                    a_wrong += std::format(" {}.{}", typeName, variable.c_str());
                    return;
                }
                const auto mask = a_type.GetVariableUserFlags(variable, true);
                for (const auto& [flag, bit] : flags) {
                    if (a_type.VariableHasUserFlag(variable, flag, true) != ((mask & bit) != 0)) {
                        a_wrong += std::format(" {}.{} flag {}", typeName, variable.c_str(), flag.c_str());
                    }
                }
                ++a_counts[1];
                // initial values: an entry for this variable by its own or its type-wide index
                RE::BSScript::Variable value;
                const bool has = a_type.GetVariableInitialValue(variable, value, true);
                const auto* initial = a_type.GetInitialValueIter();
                const RE::BSScript::ObjectTypeInfo::InitialValueInfo* byOwn = nullptr;
                const RE::BSScript::ObjectTypeInfo::InitialValueInfo* byAll = nullptr;
                for (std::uint32_t v = 0; v < a_type.GetNumInitalValues(); ++v) {
                    // the engine takes the first entry with the index (VR 0x26C1ED0)
                    byOwn = !byOwn && initial[v].variableIndex == i ? std::addressof(initial[v]) : byOwn;
                    byAll = !byAll && initial[v].variableIndex == parents + i ? std::addressof(initial[v]) : byAll;
                }
                // a name an ancestor declares too resolves to the ancestor's variable (GetVariableIndex): not this entry
                bool shadowed = false;
                for (auto* parent = a_type.GetParent(); parent && !shadowed; parent = parent->GetParent()) {
                    shadowed = parent->HasVariable(variable, true);
                }
                const bool ownOk = byOwn && !shadowed ? has && sameValue(value, byOwn->initialValue) : true;
                const bool allOk = byAll && !shadowed ? has && sameValue(value, byAll->initialValue) : true;
                const auto miss = [&](const RE::BSScript::ObjectTypeInfo::InitialValueInfo* a_entry) {
                    std::uint64_t got = 0, want = 0;
                    std::memcpy(&got, reinterpret_cast<const std::byte*>(&value) + 8, 8);
                    std::memcpy(&want, reinterpret_cast<const std::byte*>(&a_entry->initialValue) + 8, 8);
                    return std::format("{}.{} (own {} of {}, parents {}): has {}, type {:X} value {:X}; entry {} type {:X} value {:X}",
                        typeName,
                        variable.c_str(),
                        i,
                        own,
                        parents,
                        has,
                        std::to_underlying(value.GetType().GetRawType()),
                        got,
                        a_entry->variableIndex,
                        std::to_underlying(a_entry->initialValue.GetType().GetRawType()),
                        want);
                };
                if (!ownOk && initialMiss[0].empty()) {
                    initialMiss[0] = miss(byOwn);
                }
                if (!allOk && initialMiss[1].empty()) {
                    initialMiss[1] = miss(byAll);
                }
                a_ownIndex = a_ownIndex && ownOk;
                a_parentIndex = a_parentIndex && allOk;
            }
            // a parent's variable: not the type's own (unless it declares one of that name), found by the recursive search
            if (parents > 0) {
                const auto& inherited = names[0];
                bool ownName = false;
                for (std::uint32_t i = 0; i < own; ++i) {
                    ownName = ownName || info[i].name == inherited;
                }
                if (a_type.HasVariable(inherited, true) != ownName || !a_type.HasVariableRecurse(inherited, true)) {
                    a_wrong += std::format(" {}: parent variable {}", typeName, inherited.c_str());
                }
            }

            // properties and their user flags
            const auto* properties = a_type.GetPropertyIter();
            for (std::uint32_t i = 0; i < a_type.GetNumProperties(); ++i) {
                if (!a_type.HasProperty(properties[i].name, true)) {
                    a_wrong += std::format(" {} property {}", typeName, properties[i].name.c_str());
                    continue;
                }
                for (const auto& [flag, bit] : flags) {
                    if (a_type.PropertyHasUserFlag(properties[i].name, flag, true) != ((properties[i].info.userFlags & bit) != 0)) {
                        a_wrong += std::format(" {} property {} flag {}", typeName, properties[i].name.c_str(), flag.c_str());
                    }
                }
                ++a_counts[2];
            }
            // property groups and their user flags
            for (const auto& group : a_type.propertyGroups) {
                if (!group) {
                    continue;
                }
                for (const auto& [flag, bit] : flags) {
                    if (a_type.PropertyGroupHasUserFlag(group->groupName, flag, true) != ((group->userFlags & bit) != 0)) {
                        a_wrong += std::format(" {} group {} flag {}", typeName, group->groupName.c_str(), flag.c_str());
                    }
                }
                ++a_counts[3];
            }

            // named states, a function of each, and its user flags; the empty state's first function
            const auto* named = a_type.GetNamedStateIter();
            for (std::uint32_t i = 0; i < a_type.GetNumNamedStates(); ++i) {
                if (!a_type.HasState(named[i].name, true)) {
                    a_wrong += std::format(" {} state {}", typeName, named[i].name.c_str());
                    continue;
                }
                if (named[i].GetNumFuncs() > 0 && named[i].GetFuncIter()[0].func) {
                    const auto& function = *named[i].GetFuncIter()[0].func;
                    if (!a_type.HasStateFunction(named[i].name, function.GetName(), true)) {
                        a_wrong += std::format(" {} state {} function {}", typeName, named[i].name.c_str(), function.GetName().c_str());
                    }
                    for (const auto& [flag, bit] : flags) {
                        if (a_type.StateFunctionHasUserFlag(named[i].name, function.GetName(), flag, true) != ((function.GetUserFlags() & bit) != 0)) {
                            a_wrong += std::format(" {} state {} function flag {}", typeName, named[i].name.c_str(), flag.c_str());
                        }
                    }
                }
                ++a_counts[4];
            }
            // the engine's empty state is the pooled "" (a static BSFixedString("")), compared by entry; a null string is
            // looked up as a named state, and on a type with named states the game's _stricmp(nullptr) fails fast
            const BSFixedString empty{ "" };
            if (a_type.GetNumMemberFuncs() > 0 && a_type.GetMemberFuncIter()[0].func) {
                const auto& function = *a_type.GetMemberFuncIter()[0].func;
                if (!a_type.HasStateFunction(empty, function.GetName(), true)) {
                    a_wrong += std::format(" {} function {}", typeName, function.GetName().c_str());
                }
            }
            // global functions
            const auto* globals = a_type.GetGlobalFuncIter();
            for (std::uint32_t i = 0; i < a_type.GetNumGlobalFuncs(); ++i) {
                if (globals[i].func && !a_type.HasStaticFunction(globals[i].func->GetName(), true)) {
                    a_wrong += std::format(" {} global {}", typeName, globals[i].func->GetName().c_str());
                }
                ++a_counts[5];
            }

            // a name the type lacks
            const BSFixedString missing{ "RE-Bench no such name" };
            if (a_type.HasVariable(missing, true) || a_type.HasVariableRecurse(missing, true) || a_type.HasProperty(missing, true) || a_type.HasState(missing, true) ||
                a_type.HasStaticFunction(missing, true) || a_type.HasStateFunction(empty, missing, true) ||
                a_type.GetVariable(missing, true).GetRawType() != RE::BSScript::TypeInfo::RawType::kNone || a_type.GetVariableFromIndex(total) != nullptr) {
                a_wrong += std::format(" {}: a missing name is found", typeName);
            }
        }

        Step typeInfo(Context& ctx)
        {
            std::string error;
            const auto types = linkedTypes(error);
            if (types.empty()) {
                return Step::fail(error.empty() ? "no linked type" : error);
            }
            std::string wrong;
            std::uint32_t counts[6]{};
            initialMiss[0].clear();
            initialMiss[1].clear();
            bool parentIndex = true;
            bool ownIndex = true;
            for (const auto& type : types) {
                if (wrong.size() > 300) {
                    break;
                }
                checkType(*type, wrong, counts, parentIndex, ownIndex);
            }
            ctx.note("checked",
                std::format("{} types, {} variables, {} properties, {} groups, {} states, {} globals", counts[0], counts[1], counts[2], counts[3], counts[4], counts[5]));
            ctx.note("initial value index", ownIndex && parentIndex ? "either" : ownIndex ? "own" : parentIndex ? "type-wide" : "neither");
            ctx.note("first miss by own index", initialMiss[0]);
            ctx.note("first miss by type-wide index", initialMiss[1]);
            if (!ownIndex && !parentIndex) {
                wrong += " GetVariableInitialValue matches no initial value list entry";
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return Step::pass(std::format("{} linked types: every query agrees with the type's own lists", counts[0]));
        }

        /**
         * The message the error-count probe posts.
         */
        struct ProbeMessage : RE::BSScript::ICachedErrorMessage
        {
            void GetErrorMsg(RE::BSFixedString& a_message) const override
            {
                a_message = "RE-Bench R9 papyrus-errorlog: a test message";
            }
        };

        struct Counts
        {
            std::uint32_t threadFatal, threadError, threadWarning, globalFatal, globalError, globalWarning;

            bool operator==(const Counts&) const = default;
        };

        Counts read(RE::BSScript::ErrorLogger& a_logger)
        {
            return { a_logger.GetThreadFatalCount(),
                a_logger.GetThreadErrorCount(),
                a_logger.GetThreadWarningCount(),
                a_logger.GetGlobalFatalCount(),
                a_logger.GetGlobalErrorCount(),
                a_logger.GetGlobalWarningCount() };
        }

        std::string show(const Counts& a_counts)
        {
            return std::format("thread {}/{}/{} all {}/{}/{}",
                a_counts.threadFatal,
                a_counts.threadError,
                a_counts.threadWarning,
                a_counts.globalFatal,
                a_counts.globalError,
                a_counts.globalWarning);
        }

        /**
         * A warning and an error posted on the game thread (PostCachedError, tested) count once each for this thread
         * and in all; Reset drops every count.
         */
        Step errorCounts(Context& ctx)
        {
            const auto vm = virtualMachine();
            if (!vm) {
                return Step::fail("no VM");
            }
            auto& logger = vm->GetErrorLogger();
            const auto before = read(logger);
            ProbeMessage message;
            logger.PostCachedError(message, RE::BSScript::ErrorLogger::Severity::kWarning);
            const auto warned = read(logger);
            logger.PostCachedError(message, RE::BSScript::ErrorLogger::Severity::kError);
            const auto errored = read(logger);
            logger.Reset();
            const auto reset = read(logger);
            ctx.note("before", show(before));
            ctx.note("after", show(errored));
            auto expectWarned = before;
            ++expectWarned.threadWarning;
            ++expectWarned.globalWarning;
            auto expectErrored = expectWarned;
            ++expectErrored.threadError;
            ++expectErrored.globalError;
            if (warned != expectWarned || errored != expectErrored || reset != Counts{}) {
                return Step::fail(std::format("before {}, after a warning {}, after an error {}, after Reset {}", show(before), show(warned), show(errored), show(reset)));
            }
            return Step::pass("a warning and an error counted once each, per thread and in all; Reset clears them");
        }
    }

    // ObjectTypeInfo's queries on every linked type against the type's own lists.
    REBENCH_PROBE("R9", "papyrus-typeinfo", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "ObjectTypeInfo GetVariable / GetVariableFromIndex / GetVariableNameArray / GetVariableInitialValue / GetVariableUserFlags, "
                           "Has* and *HasUserFlag queries agree with every linked type's own lists",
        },
        [](Context& ctx) -> Step {
            return typeInfo(ctx);
        });

    // ErrorLogger's counts around a warning and an error the probe posts to the VM's logger, then Reset.
    REBENCH_PROBE("R9", "papyrus-errorlog", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "ErrorLogger GetThread/GetGlobal Fatal/Error/WarningCount around posted messages, and Reset",
        },
        [](Context& ctx) -> Step {
            return errorCounts(ctx);
        });
}

// ---- area items
namespace re_bench::probe::r9_items
{
    namespace
    {
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr RE::TESFormID STIMPAK = 0x23736;
        constexpr RE::TESFormID AMMO_10MM = 0x1F276;
        constexpr RE::TESFormID PLAYER_BASE = 0x7;
        constexpr std::uint32_t STIMPAKS = 10;
        constexpr std::uint16_t SHOULD_EQUIP = 1 << 4; // Stack::Flag::kInvShouldEquip
        constexpr std::uint16_t TEMPORARY = 1 << 5; // Stack::Flag::kTemporary
        constexpr std::uint32_t LOCK_BIT = 3; // Stack::Flag::kEquipStateLocked, as a bit number

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, RE::TESBoundObject* a_object)
        {
            if (!a_object) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * 150.0f;
            position.y += std::cos(heading) * 150.0f;
            const auto handle = game::placeInWorld(*a_object, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void remove(Context& ctx, const RE::NiPointer<RE::TESObjectREFR>& reference)
        {
            if (reference) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
        }

        /**
         * The list's item of a_object, null when it has none.
         */
        RE::BGSInventoryItem* itemOf(RE::BGSInventoryList& a_list, const RE::TESBoundObject* a_object)
        {
            const auto index = a_list.FindItemIndex(a_object);
            return index < a_list.data.size() ? &a_list.data[index] : nullptr;
        }

        std::uint32_t stackCount(const RE::BGSInventoryItem& a_item)
        {
            std::uint32_t count = 0;
            for (auto* stack = a_item.stackData.get(); stack; stack = stack->nextStack.get()) {
                ++count;
            }
            return count;
        }

        /**
         * The items of the stacks whose extra data names a_owner (ExtraDataList::GetOwner, tested), null for none.
         */
        std::uint32_t ownedBy(const RE::BGSInventoryItem& a_item, const RE::TESForm* a_owner)
        {
            std::uint32_t count = 0;
            for (auto* stack = a_item.stackData.get(); stack; stack = stack->nextStack.get()) {
                if (stack->extra && stack->extra->GetOwner() == a_owner) {
                    count += stack->count;
                }
            }
            return count;
        }

        struct Placed
        {
            RE::NiPointer<RE::TESObjectREFR> box;
            std::uint32_t waited = 0;
        };

        /**
         * GetDisplayFullName against the form's own name, Stack::HasKeyword against BGSKeywordForm::HasKeyword,
         * ShareWith, SetItemOwnership with GetOwnerForm and GetStealValue (against ExtraDataList::GetOwner and
         * BGSInventoryItemUtils::GetInventoryValue, tested), RemoveStack, RemoveFromStack, and
         * SetItemOriginalReference against ExtraDataList::GetOriginalReferenceHandle (tested), on ten stimpaks.
         */
        std::optional<std::string> checkStimpaks(Context& ctx, RE::TESObjectREFR& a_box, RE::BGSInventoryList& a_list, RE::TESBoundObject* a_stim, RE::TESBoundObject* a_pistol)
        {
            auto* item = itemOf(a_list, a_stim);
            if (!item || !item->stackData || !item->stackData->extra) {
                return "the stimpaks have no item or stack with extra data";
            }
            const char* display = a_list.GetDisplayFullName(a_stim, 0);
            const auto name = RE::TESFullName::GetFullName(*a_stim);
            ctx.note("GetDisplayFullName", std::format("'{}' (the form's name '{}')", display ? display : "null", name));
            if (!display || name != display) {
                return "BGSInventoryList::GetDisplayFullName isn't the stimpak's name";
            }

            auto* stimKeywords = static_cast<RE::BGSKeywordForm*>(static_cast<RE::AlchemyItem*>(a_stim));
            auto* pistolKeywords = static_cast<RE::BGSKeywordForm*>(static_cast<RE::TESObjectWEAP*>(a_pistol));
            RE::BGSKeyword* has = stimKeywords->numKeywords > 0 ? stimKeywords->keywords[0] : nullptr;
            RE::BGSKeyword* lacks = nullptr;
            for (std::uint32_t i = 0; i < pistolKeywords->numKeywords && !lacks; ++i) {
                if (pistolKeywords->keywords[i] && !stimKeywords->HasKeyword(pistolKeywords->keywords[i])) {
                    lacks = pistolKeywords->keywords[i];
                }
            }
            if (!has || !lacks) {
                return "no keyword the stimpak has, or none it lacks";
            }
            auto& stack = *item->stackData;
            const bool hasYes = stack.HasKeyword(has, stimKeywords);
            const bool hasNo = stack.HasKeyword(lacks, stimKeywords);
            const bool aliasOnly = stack.HasKeyword(has, nullptr);
            ctx.note("Stack::HasKeyword", std::format("its keyword {}, another {}, its keyword without the form {}", hasYes, hasNo, aliasOnly));
            if (!hasYes || hasNo || aliasOnly) {
                return "Stack::HasKeyword doesn't follow the stimpak's keywords (or found an alias)";
            }
            if (!stack.IsUIEqual(stack)) {
                return "Stack::IsUIEqual says a stack differs from itself";
            }

            RE::BGSInventoryItem shared{};
            item->ShareWith(shared);
            if (shared.object != item->object || shared.stackData.get() != item->stackData.get()) {
                return "ShareWith didn't give the object and the stack chain";
            }

            const auto before = item->stackData->count;
            const auto taken = item->RemoveFromStack(0, 3, false, a_box.GetHandle());
            item = itemOf(a_list, a_stim);
            const auto after = item ? item->stackData->count : 0;
            ctx.note("RemoveFromStack", std::format("stack 0 {} - 3 -> {}, took {}", before, after, taken));
            if (before < 3 || after != before - 3 || taken != 3) {
                return "RemoveFromStack didn't take three off the first stack";
            }

            auto* owner = RE::TESForm::GetFormByID(PLAYER_BASE);
            const auto total = a_list.GetCount(a_stim);
            const auto unit = RE::BGSInventoryItemUtils::GetInventoryValue(a_stim, *item->stackData->extra);
            const auto stealBefore = item->GetStealValue(owner, 0, static_cast<std::int32_t>(total), false);
            if (item->GetOwnerForm() || stealBefore != 0) {
                return "an unowned item has an owner, or a steal value from the player";
            }
            a_list.SetItemOwnership(a_stim, 0, owner);
            item = itemOf(a_list, a_stim);
            const auto owned = ownedBy(*item, owner);
            const auto unowned = ownedBy(*item, nullptr);
            const auto steal = item->GetStealValue(owner, 0, static_cast<std::int32_t>(total), false);
            const auto stealNone = item->GetStealValue(nullptr, 0, static_cast<std::int32_t>(total), false);
            const auto stealUnowned = item->GetStealValue(nullptr, 0, static_cast<std::int32_t>(total), true);
            ctx.note("ownership",
                std::format("{} stacks, {} owned, {} unowned, unit value {}; GetOwnerForm {:08X}; GetStealValue owner {}, "
                            "none {}, none counting unowned {}",
                    stackCount(*item),
                    owned,
                    unowned,
                    unit,
                    item->GetOwnerForm() ? item->GetOwnerForm()->GetFormID() : 0,
                    steal,
                    stealNone,
                    stealUnowned));
            if (owned == 0 || item->GetOwnerForm() != owner) {
                return "SetItemOwnership gave no stack the owner, or GetOwnerForm doesn't name it";
            }
            if (steal != static_cast<std::int32_t>(owned * unit) || stealNone != 0 || stealUnowned != static_cast<std::int32_t>((unowned + total) * unit)) {
                return "GetStealValue isn't the owned stacks' value (or the unowned ones' plus a_count units)";
            }

            if (stackCount(*item) > 1) {
                RE::BGSInventoryItem::Stack* last = item->stackData.get();
                while (last->nextStack) {
                    last = last->nextStack.get();
                }
                const auto stacks = stackCount(*item);
                const bool removed = item->RemoveStack(last);
                ctx.note("RemoveStack", std::format("{} stacks, removing the last {} -> {} stacks", stacks, removed, stackCount(*item)));
                if (!removed || stackCount(*item) != stacks - 1) {
                    return "RemoveStack didn't unlink the last stack";
                }
            }
            if (item->RemoveStack(nullptr)) {
                return "RemoveStack(null) isn't false";
            }
            if (stackCount(*item) == 1 && item->RemoveStack(item->stackData.get())) {
                return "RemoveStack took the only stack";
            }

            const auto boxHandle = a_box.GetHandle();
            a_list.SetItemOriginalReference(boxHandle, false, a_stim);
            // ExtraOriginalReference (type 0x20) keeps the handle at 0x18: SetOriginalReferenceExtra writes it there on both of
            // its paths (VR 0x8B7E0). GetOriginalReferenceHandle reads another extra (ExtraReferenceHandles, 0x1C).
            const auto originalOf = [](RE::BGSInventoryItem* a_item) {
                RE::ObjectRefHandle handle;
                const auto* extra = a_item && a_item->stackData && a_item->stackData->extra ? a_item->stackData->extra->GetByType<RE::ExtraOriginalReference>() : nullptr;
                if (extra) {
                    std::memcpy(std::addressof(handle), reinterpret_cast<const std::byte*>(extra) + 0x18, sizeof(handle));
                }
                return handle;
            };
            const auto stimOriginal = originalOf(item);
            auto* pistolItem = itemOf(a_list, a_pistol);
            const auto pistolOriginal = originalOf(pistolItem);
            ctx.note("SetItemOriginalReference", std::format("stimpak {}, pistol {}", stimOriginal == boxHandle, pistolOriginal == boxHandle));
            if (stimOriginal != boxHandle || pistolOriginal == boxHandle) {
                return "SetItemOriginalReference didn't set the stimpaks' original reference alone";
            }
            return std::nullopt;
        }

        /**
         * The pistol's equip flags in the toolbox (flags only, no actor): SetEquipState, GetEquippedCount, GetEquippedSlots,
         * SetEquipStateLocked (item and list) against IsEquipped / IsAnyStackFlagged / GetEquipSlotForForm (tested);
         * SetQuickkeyIndex and ToggleFavorite against GetQuickkeyIndex (tested); Enchant against HasExtra (tested) and
         * ProcessWeaponStrikeMagic; MassWriteStackData with a SetFlagFunctor.
         */
        std::optional<std::string> checkPistol(Context& ctx, RE::TESObjectREFR& a_box, RE::BGSInventoryList& a_list, RE::TESBoundObject* a_pistol)
        {
            auto* item = itemOf(a_list, a_pistol);
            if (!item || !item->stackData || !item->stackData->extra) {
                return "the pistol has no item or stack with extra data";
            }
            auto* slot = RE::BGSEquipType::GetEquipSlotForForm(a_pistol, nullptr);
            if (!slot) {
                return "the pistol has no equip slot";
            }
            if (item->GetEquippedCount() != 0 || item->IsEquipped(0)) {
                return "a pistol in a box is equipped";
            }
            item->SetEquipState(true, item->stackData->extra.get(), slot, 1, false, false);
            item = itemOf(a_list, a_pistol);
            const auto bits = std::popcount(static_cast<unsigned>(item->stackData->flags.underlying() & 7));
            RE::BSScrapArray<RE::BGSEquipSlot*> slots;
            const auto size = item->GetEquippedSlots(slots);
            // GetEquippedSlots maps each set bit to BGSEquipType::GetEquipSlot (tested) of the stack's own instance: the slot
            // the record names can be another one
            RE::BGSObjectInstance instance{ a_pistol, item->stackData->extra->GetInstanceData() };
            const auto bitIndex = static_cast<std::uint32_t>(std::countr_zero(static_cast<unsigned>(item->stackData->flags.underlying() & 7)));
            auto* const bitSlot = RE::BGSEquipType::GetEquipSlot(instance, bitIndex);
            ctx.note("SetEquipState",
                std::format("IsEquipped {}, GetEquippedCount {} (slot bits {}), GetEquippedSlots {} -> {:08X} (bit {}'s slot {:08X}, the record's {:08X})",
                    item->IsEquipped(0),
                    item->GetEquippedCount(),
                    bits,
                    size,
                    size && slots[0] ? slots[0]->GetFormID() : 0,
                    bitIndex,
                    bitSlot ? bitSlot->GetFormID() : 0,
                    slot->GetFormID()));
            if (!item->IsEquipped(0) || item->GetEquippedCount() != 1 || bits != 1) {
                return "SetEquipState(true) didn't set one slot bit, or GetEquippedCount doesn't count it";
            }
            if (size != 1 || slots.size() != 1 || !bitSlot || slots[0] != bitSlot) {
                return "GetEquippedSlots doesn't give the pistol's equip slot";
            }

            item->SetEquipStateLocked(true);
            const bool locked = itemOf(a_list, a_pistol)->IsAnyStackFlagged(LOCK_BIT);
            a_list.SetEquipStateLocked(a_pistol, false);
            const bool unlocked = !itemOf(a_list, a_pistol)->IsAnyStackFlagged(LOCK_BIT);
            ctx.note("SetEquipStateLocked", std::format("item true -> {}, list false -> {}", locked, !unlocked));
            if (!locked || !unlocked) {
                return "SetEquipStateLocked didn't set or clear the lock";
            }
            item = itemOf(a_list, a_pistol);
            item->SetEquipState(false, item->stackData->extra.get(), slot, 1, false, false);
            item = itemOf(a_list, a_pistol);
            if (item->IsEquipped(0) || item->GetEquippedCount() != 0) {
                return "SetEquipState(false) left the pistol equipped";
            }

            RE::BGSInventoryItem::CheckStackIDFunctor first(0);
            RE::BGSInventoryItem::SetFlagFunctor lock(LOCK_BIT, true);
            lock.shouldSplitStacks = false;
            item->MassWriteStackData(first, lock, false, a_box.GetHandle());
            const bool massLocked = itemOf(a_list, a_pistol)->IsAnyStackFlagged(LOCK_BIT);
            RE::BGSInventoryItem::CheckStackIDFunctor again(0);
            RE::BGSInventoryItem::SetFlagFunctor unlock(LOCK_BIT, false);
            unlock.shouldSplitStacks = false;
            itemOf(a_list, a_pistol)->MassWriteStackData(again, unlock, false, a_box.GetHandle());
            const bool massUnlocked = !itemOf(a_list, a_pistol)->IsAnyStackFlagged(LOCK_BIT);
            ctx.note("MassWriteStackData", std::format("lock {}, unlock {}", massLocked, massUnlocked));
            if (!massLocked || !massUnlocked) {
                return "MassWriteStackData didn't write the lock flag";
            }

            item = itemOf(a_list, a_pistol);
            item->SetQuickkeyIndex(0, 2);
            const auto slotted = itemOf(a_list, a_pistol)->GetQuickkeyIndex(0);
            itemOf(a_list, a_pistol)->ToggleFavorite(0);
            const auto toggledOff = itemOf(a_list, a_pistol)->GetQuickkeyIndex(0);
            itemOf(a_list, a_pistol)->ToggleFavorite(0);
            const auto toggledOn = itemOf(a_list, a_pistol)->GetQuickkeyIndex(0);
            itemOf(a_list, a_pistol)->ToggleFavorite(0);
            ctx.note("favorites", std::format("SetQuickkeyIndex(2) -> {}, ToggleFavorite -> {}, again -> {}", slotted, toggledOff, toggledOn));
            if (slotted != 2 || toggledOff != -2 || toggledOn == -2) {
                return "SetQuickkeyIndex / ToggleFavorite don't show in GetQuickkeyIndex";
            }

            RE::EnchantmentItem* strikeEnchantment = nullptr;
            RE::AlchemyItem* strikePoison = nullptr;
            a_list.ProcessWeaponStrikeMagic(a_pistol, strikeEnchantment, strikePoison);
            if (strikeEnchantment || strikePoison) {
                return "ProcessWeaponStrikeMagic gives magic for a plain pistol";
            }
            auto& enchantments = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::EnchantmentItem>();
            auto* enchantment = enchantments.empty() ? nullptr : enchantments[0];
            if (!enchantment) {
                return "no enchantment form";
            }
            itemOf(a_list, a_pistol)->Enchant(enchantment);
            const bool hasEnchantment = itemOf(a_list, a_pistol)->HasExtra(RE::EXTRA_DATA_TYPE::kEnchantment);
            a_list.ProcessWeaponStrikeMagic(a_pistol, strikeEnchantment, strikePoison);
            ctx.note("Enchant",
                std::format("{:08X}: ExtraEnchantment {}, ProcessWeaponStrikeMagic {:08X} / poison {:08X}",
                    enchantment->GetFormID(),
                    hasEnchantment,
                    strikeEnchantment ? strikeEnchantment->GetFormID() : 0,
                    strikePoison ? strikePoison->GetFormID() : 0));
            if (!hasEnchantment || strikeEnchantment != enchantment || strikePoison) {
                return "Enchant didn't add the enchantment, or ProcessWeaponStrikeMagic doesn't give it";
            }
            return std::nullopt;
        }

        /**
         * ProcessShouldEquipItems on ammo added with kInvShouldEquip, ModTorchTimer with no light, RemoveItem,
         * RemoveTemporaryItems (og and VR: no ID on 1.10.984+), RemoveDefaultLeveledItems, RemoveNonAliasItems,
         * against FindItemIndex / GetCount (tested); CountMaterials on the box's 3D.
         */
        std::optional<std::string> checkList(Context& ctx, RE::TESObjectREFR& a_box, RE::BGSInventoryList& a_list, RE::TESBoundObject* a_stim, RE::TESBoundObject* a_ammo)
        {
            a_list.AddItem(a_ammo, 5, new RE::ExtraDataList(), SHOULD_EQUIP);
            const auto ammoIndex = a_list.FindItemIndex(a_ammo);
            // the flagged stack's place in the item's stack list: the box can hold ammo of that kind already
            std::int32_t flaggedStack = -1;
            if (auto* before = itemOf(a_list, a_ammo)) {
                std::int32_t place = 0;
                for (auto* stack = before->stackData.get(); stack; stack = stack->nextStack.get(), ++place) {
                    flaggedStack = flaggedStack < 0 && (stack->flags.underlying() & SHOULD_EQUIP) ? place : flaggedStack;
                }
            }
            RE::BSScrapArray<RE::BSTTuple<std::uint32_t, std::uint32_t>> toEquip;
            a_list.ProcessShouldEquipItems(toEquip);
            auto* ammo = itemOf(a_list, a_ammo);
            const bool cleared = ammo && !(ammo->stackData->flags.underlying() & SHOULD_EQUIP);
            ctx.note("ProcessShouldEquipItems",
                std::format("{} entries, first ({}, {}), ammo at {}, its flagged stack {}, flag cleared {}",
                    toEquip.size(),
                    toEquip.empty() ? -1 : static_cast<int>(toEquip[0].first),
                    toEquip.empty() ? -1 : static_cast<int>(toEquip[0].second),
                    ammoIndex,
                    flaggedStack,
                    cleared));
            if (toEquip.size() != 1 || toEquip[0].first != ammoIndex || flaggedStack < 0 || toEquip[0].second != static_cast<std::uint32_t>(flaggedStack) || !cleared) {
                return "ProcessShouldEquipItems didn't give the ammo's stack and clear its flag";
            }

            const float torch = a_list.ModTorchTimer(1.0f);
            ctx.note("ModTorchTimer", std::format("{} with no light", torch));
            if (!common::fEqual(torch, -1.0f)) {
                return "ModTorchTimer isn't -1 with no light equipped";
            }

            a_list.RemoveItem(ammoIndex);
            if (a_list.FindItemIndex(a_ammo) != static_cast<std::uint32_t>(-1) || a_list.GetCount(a_ammo) != 0) {
                return "RemoveItem left the ammo";
            }

            const auto stims = a_list.GetCount(a_stim);
            if (!REL::Module::IsNG()) {
                a_list.AddItem(a_ammo, 4, new RE::ExtraDataList(), TEMPORARY);
                const auto added = a_list.GetCount(a_ammo);
                a_list.RemoveTemporaryItems();
                ctx.note("RemoveTemporaryItems", std::format("ammo {} -> {}, stimpaks {} -> {}", added, a_list.GetCount(a_ammo), stims, a_list.GetCount(a_stim)));
                if (added != 4 || a_list.GetCount(a_ammo) != 0 || a_list.GetCount(a_stim) != stims) {
                    return "RemoveTemporaryItems didn't take the temporary ammo alone";
                }
            }

            a_list.RemoveDefaultLeveledItems();
            if (a_list.GetCount(a_stim) != stims) {
                return "RemoveDefaultLeveledItems took stimpaks that came from no leveled list";
            }

            const auto materials = RE::BGSModelMaterialSwap::CountMaterials(a_box.Get3D());
            const auto none = RE::BGSModelMaterialSwap::CountMaterials(nullptr);
            ctx.note("CountMaterials", std::format("toolbox {}, null {}", materials, none));
            if (materials == 0 || none != 0) {
                return "CountMaterials found no material on the toolbox, or some under null";
            }

            a_list.RemoveNonAliasItems();
            ctx.note("RemoveNonAliasItems", std::format("{} items left", a_list.data.size()));
            if (a_list.GetCount(a_stim) != 0 || !a_list.data.empty()) {
                return "RemoveNonAliasItems left items no alias holds";
            }
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R9", "items-inventory", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "BGSInventoryItem, Stack and BGSInventoryList members on stimpaks, a 10mm pistol and ammo in a placed "
                           "toolbox: names, keywords, ownership, steal value, stacks, equip flags, favorites, enchantment, "
                           "removal helpers",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, placed.box);
                placed = {};
                return a_answer;
            };
            if (ctx.step() == 0) {
                placed.box = place(ctx, RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX));
                return placed.box ? Step::next() : finish(Step::fail("the toolbox wasn't placed"));
            }
            if (!placed.box->Get3D()) {
                return ++placed.waited > 200 ? finish(Step::fail("no 3D after 200 frames")) : Step::next();
            }
            auto* stim = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
            auto* pistol = RE::TESForm::GetFormByID<RE::TESBoundObject>(PISTOL);
            auto* ammo = RE::TESForm::GetFormByID<RE::TESBoundObject>(AMMO_10MM);
            if (!stim || !pistol || !ammo) {
                return finish(Step::fail("no stimpak, 10mm pistol or 10mm ammo form"));
            }
            auto& box = *placed.box;
            box.AddObjectToContainer(stim, nullptr, STIMPAKS, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            box.AddObjectToContainer(pistol, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            if (!box.inventoryList) {
                return finish(Step::fail("the toolbox has no inventory list"));
            }
            auto& list = *box.inventoryList;
            auto error = checkStimpaks(ctx, box, list, stim, pistol);
            error = error ? error : checkPistol(ctx, box, list, pistol);
            error = error ? error : checkList(ctx, box, list, stim, ammo);
            return finish(error ? Step::fail(*error) : Step::pass("the inventory members did what their engine code does"));
        });

    namespace
    {
        /**
         * HasMaterialSwap for each weapon and misc item against the form's own BGSModelMaterialSwap::swapForm: neither is
         * a biped form, so the engine falls back to that component. Adds to a_with / a_without; false on a mismatch.
         */
        template <class T>
        bool checkSwaps(Context& ctx, std::uint32_t& a_with, std::uint32_t& a_without)
        {
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<T>()) {
                if (!form) {
                    continue;
                }
                const bool expected = static_cast<RE::BGSModelMaterialSwap*>(form)->swapForm != nullptr;
                if (RE::BGSModelMaterialSwap::HasMaterialSwap(form, nullptr) != expected) {
                    ctx.note("mismatch", std::format("{:08X}: HasMaterialSwap {}, swapForm {}", form->GetFormID(), !expected, expected));
                    return false;
                }
                ++(expected ? a_with : a_without);
            }
            return true;
        }
    }

    REBENCH_PROBE("R9", "items-static", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 50,
            .description = "TESTexture::GetAsSkinFile on two paths, and BGSModelMaterialSwap::HasMaterialSwap for every weapon and "
                           "misc item against its own swap form",
        },
        [](Context& ctx) -> Step {
            char out[260]{};
            RE::TESTexture::GetAsSkinFile("Actors\\Character\\Male\\MaleBody.dds", out);
            const std::string skin = out;
            std::memset(out, 0, sizeof(out));
            RE::TESTexture::GetAsSkinFile("Actors\\NoExtension", out);
            const std::string plain = out;
            ctx.note("GetAsSkinFile", std::format("'{}', '{}'", skin, plain));
            if (skin != "Actors\\Character\\Male\\MaleBody_sk.dds" || plain != "Actors\\NoExtension") {
                return Step::fail("GetAsSkinFile didn't put _sk.dds in place of the extension");
            }

            std::uint32_t with = 0;
            std::uint32_t without = 0;
            if (!checkSwaps<RE::TESObjectWEAP>(ctx, with, without) || !checkSwaps<RE::TESObjectMISC>(ctx, with, without)) {
                return Step::fail("HasMaterialSwap differs from the form's swap form");
            }
            ctx.note("HasMaterialSwap", std::format("{} forms with a swap, {} without", with, without));
            if (with == 0 || without == 0) {
                return Step::fail("no form with a swap, or none without");
            }
            return Step::pass("GetAsSkinFile and HasMaterialSwap as the engine's code says");
        });
}

// ---- area scene
namespace re_bench::probe::r9_scene
{
    namespace
    {
        constexpr std::size_t MAX_OBJECTS = 4000;

        std::string className(const void* a_object)
        {
            const auto rtti = a_object ? re::rttiName(a_object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        bool isNear(const float a_left, const float a_right, const float a_tolerance = 1e-4f)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        /**
         * Whether two unit quaternions are the same rotation: equal, or equal with every sign flipped.
         */
        bool sameRotation(const RE::NiQuaternion& a_left, const RE::NiQuaternion& a_right)
        {
            const float dot = a_left.w * a_right.w + a_left.x * a_right.x + a_left.y * a_right.y + a_left.z * a_right.z;
            return isNear(std::abs(dot), 1.0f, 1e-3f);
        }

        std::string text(const RE::NiQuaternion& a_quat)
        {
            return std::format("{:.4f} {:.4f} {:.4f} {:.4f}", a_quat.w, a_quat.x, a_quat.y, a_quat.z);
        }

        template <class Visit>
        void walk(RE::NiAVObject* a_root, Visit a_visit)
        {
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; i < queue.size() && i < MAX_OBJECTS; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                a_visit(*object);
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        if (child) {
                            queue.push_back(child.get());
                        }
                    }
                }
            }
        }

        /**
         * Quaternions: FromAngleAxis against the half-angle formula and back through ToAngleAxis; FromEulerAnglesXYZ
         * against the engine's half-angle product; Intermediate of one quaternion three times;
         * Squad's ends. NiMatrix3::ExtractAngleAndAxis of a turn about Z.
         */
        std::optional<std::string> checkQuaternions(Context& ctx)
        {
            constexpr float ANGLE = 0.7f;
            RE::NiQuaternion about{};
            about.FromAngleAxis(ANGLE, RE::NiPoint3(0.0f, 0.0f, 1.0f));
            ctx.note("FromAngleAxis 0.7 about Z", text(about));
            if (!isNear(about.w, std::cos(ANGLE / 2)) || !isNear(about.z, std::sin(ANGLE / 2)) || !isNear(about.x, 0.0f) || !isNear(about.y, 0.0f)) {
                return "FromAngleAxis isn't (cos a/2, sin a/2 axis)";
            }
            float angle = 0.0f;
            RE::NiPoint3 axis{ 0.0f, 0.0f, 0.0f };
            about.ToAngleAxis(angle, axis);
            if (!isNear(angle, ANGLE) || !isNear(axis.z, 1.0f) || !isNear(axis.x, 0.0f) || !isNear(axis.y, 0.0f)) {
                return std::format("ToAngleAxis gives {:.4f} about ({:.3f} {:.3f} {:.3f})", angle, axis.x, axis.y, axis.z);
            }

            constexpr float X = 0.3f, Y = -0.4f, Z = 1.1f;
            RE::NiQuaternion euler{};
            euler.FromEulerAnglesXYZ(X, Y, Z);
            // The engine's convention (og 896501, VR 0x1C28A50, ae 2270245): qz(-Z) qy(Y) qx(-X), not the matrix's.
            const float cx = std::cos(X / 2), sx = std::sin(X / 2), cy = std::cos(Y / 2), sy = std::sin(Y / 2);
            const float cz = std::cos(Z / 2), sz = std::sin(Z / 2);
            RE::NiQuaternion expected{};
            expected.w = cx * cy * cz + sx * sy * sz;
            expected.x = cx * sy * sz - sx * cy * cz;
            expected.y = cx * sy * cz + sx * cy * sz;
            expected.z = sx * sy * cz - cx * cy * sz;
            RE::NiMatrix3 matrix{};
            matrix.FromEulerAnglesXYZ(X, Y, Z);
            RE::NiQuaternion fromMatrix{};
            fromMatrix.FromRotation(matrix);
            ctx.note("FromEulerAnglesXYZ, the half-angle product, the matrix's", text(euler) + " / " + text(expected) + " / " + text(fromMatrix));
            if (!sameRotation(euler, expected)) {
                return "FromEulerAnglesXYZ isn't the half-angle product qz(-z) qy(y) qx(-x)";
            }

            const auto middle = RE::NiQuaternion::Intermediate(about, about, about);
            if (!sameRotation(middle, about)) {
                return "Intermediate of one quaternion three times isn't it: " + text(middle);
            }
            const auto start = RE::NiQuaternion::Squad(0.0f, about, euler, fromMatrix, middle);
            const auto end = RE::NiQuaternion::Squad(1.0f, about, euler, fromMatrix, euler);
            if (!sameRotation(start, about) || !sameRotation(end, euler)) {
                return "Squad at 0 and 1 isn't its ends: " + text(start) + " / " + text(end);
            }

            RE::NiMatrix3 turn{};
            turn.FromEulerAnglesXYZ(0.0f, 0.0f, 0.5f);
            float turnAngle = 0.0f, ax = 0.0f, ay = 0.0f, az = 0.0f;
            turn.ExtractAngleAndAxis(turnAngle, ax, ay, az);
            ctx.note("ExtractAngleAndAxis of 0.5 about Z", std::format("{:.4f} ({:.3f} {:.3f} {:.3f})", turnAngle, ax, ay, az));
            if (!isNear(std::abs(turnAngle), 0.5f) || !isNear(std::abs(az), 1.0f) || !isNear(ax, 0.0f) || !isNear(ay, 0.0f)) {
                return "ExtractAngleAndAxis doesn't give 0.5 about Z";
            }
            return std::nullopt;
        }

        /**
         * BSShaderProperty::ProcessFadingLODFeature beyond, inside and between its distances; NiColor::Clamp.
         */
        std::optional<std::string> checkFadeAndColor()
        {
            float fade = -1.0f;
            if (RE::BSShaderProperty::ProcessFadingLODFeature(25.0f, 10.0f, 20.0f, fade) || !isNear(fade, 0.0f)) {
                return std::format("beyond the end: fade {:.3f}", fade);
            }
            fade = -1.0f;
            if (!RE::BSShaderProperty::ProcessFadingLODFeature(5.0f, 10.0f, 20.0f, fade) || !isNear(fade, 1.0f)) {
                return std::format("before the start: fade {:.3f}", fade);
            }
            fade = -1.0f;
            if (!RE::BSShaderProperty::ProcessFadingLODFeature(15.0f, 10.0f, 20.0f, fade) || !isNear(fade, 0.5f)) {
                return std::format("half way: fade {:.3f}", fade);
            }
            RE::NiColor color{ 2.0f, 0.5f, std::numeric_limits<float>::quiet_NaN() };
            color.Clamp();
            if (!isNear(color.r, 1.0f) || !isNear(color.g, 0.5f) || !isNear(color.b, 1.0f)) {
                return std::format("Clamp gives {} {} {}", color.r, color.g, color.b);
            }
            return std::nullopt;
        }

        RE::NiPointer<RE::NiIntegerExtraData> integer(const char* a_name, std::int32_t a_value)
        {
            return RE::NiPointer<RE::NiIntegerExtraData>{ new RE::NiIntegerExtraData(a_name, a_value) };
        }

        /**
         * On nodes of the probe's own: MoveExtraDataFrom into a node without extra data (it takes the container) and into
         * one with some (it keeps its own, the source's are released); NiExtraDataContainer::Remove by place, which
         * releases the entry; the controller
         * tests of a node without controllers.
         */
        std::optional<std::string> checkExtraData(Context& ctx)
        {
            RE::NiPointer<RE::NiNode> first{ new RE::NiNode(0) };
            RE::NiPointer<RE::NiNode> second{ new RE::NiNode(0) };
            RE::NiPointer<RE::NiNode> third{ new RE::NiNode(0) };
            const auto a = integer("REBenchA", 1);
            const auto b = integer("REBenchB", 2);
            const auto c = integer("REBenchC", 3);
            if (!first->AddExtraData(a.get()) || !first->AddExtraData(b.get()) || !third->AddExtraData(c.get())) {
                return "AddExtraData didn't take the probe's extra data";
            }
            auto* container = first->extra;
            second->MoveExtraDataFrom(*first);
            if (first->extra || second->extra != container || !second->HasExtraData("REBenchA") || !second->HasExtraData("REBenchB")) {
                return "MoveExtraDataFrom into a node without extra data didn't hand the container over";
            }
            // The engine's MoveExtras copies the target's entries into the source's and empties the source (og 1003786,
            // VR 0x1C15F20, ae 2269899): the target keeps only its own and the source's lose the container's reference.
            const auto moved = a->refCount;
            third->MoveExtraDataFrom(*second);
            ctx.note("extra data after the moves; REBenchA's references before and after",
                std::format("{} / {} / {}; {} / {}", first->GetExtraDataSize(), second->GetExtraDataSize(), third->GetExtraDataSize(), moved, a->refCount));
            if (second->extra || third->GetExtraDataSize() != 1 || !third->HasExtraData("REBenchC") || third->HasExtraData("REBenchA") || a->refCount + 1 != moved) {
                return "MoveExtraDataFrom into a node with extra data didn't keep only its own and release the source's";
            }
            if (!third->AddExtraData(b.get())) {
                return "AddExtraData of REBenchB after the moves failed";
            }
            const auto before = c->refCount;
            const auto index = third->extra->FindIndex("REBenchC");
            if (index < 0 || !third->extra->Remove(static_cast<std::uint32_t>(index))) {
                return "Remove of REBenchC's place failed";
            }
            ctx.note("REBenchC's references before and after Remove", std::format("{} / {}", before, c->refCount));
            if (third->HasExtraData("REBenchC") || !third->HasExtraData("REBenchB") || third->GetExtraDataSize() != 1 || c->refCount + 1 != before) {
                return "Remove kept the entry or its reference";
            }
            if (third->extra->Remove(7)) {
                return "Remove of a place past the end answered true";
            }
            if (third->ShouldMandatoryUpdate() || third->HasTransformController()) {
                return "a node without controllers has a mandatory update or a transform controller";
            }
            return std::nullopt;
        }

        /**
         * The controller tests of every object under the player's 3D against a walk of its controllers.
         */
        std::optional<std::string> checkControllers(Context& ctx, RE::NiAVObject* a_root)
        {
            std::uint32_t withControllers = 0, transform = 0, mandatory = 0;
            std::optional<std::string> wrong;
            walk(a_root, [&](RE::NiAVObject& a_object) {
                bool hasTransform = false, hasMandatory = false;
                std::uint32_t count = 0;
                for (auto* controller = a_object.controllers.get(); controller && count < 64; controller = controller->next.get(), ++count) {
                    hasTransform = hasTransform || controller->IsTransformController();
                    hasMandatory = hasMandatory || (controller->flags.flags & 0x100) != 0;
                }
                withControllers += count > 0;
                transform += hasTransform;
                mandatory += hasMandatory;
                if (!wrong && (a_object.HasTransformController() != hasTransform || a_object.ShouldMandatoryUpdate() != hasMandatory)) {
                    wrong = std::format("{} '{}': HasTransformController {}, ShouldMandatoryUpdate {}; its controllers say {}, {}",
                        className(&a_object),
                        a_object.GetName(),
                        a_object.HasTransformController(),
                        a_object.ShouldMandatoryUpdate(),
                        hasTransform,
                        hasMandatory);
                }
            });
            ctx.note("objects with controllers, transform, mandatory", std::format("{}, {}, {}", withControllers, transform, mandatory));
            return wrong;
        }

        /**
         * FindPerPixelLighting on each node under the player's 3D: null, or a lighting property of a geometry under it.
         * A material IsCopy of itself; a lighting property's base texture through the texture getters.
         */
        std::optional<std::string> checkLighting(Context& ctx, RE::NiAVObject* a_root)
        {
            std::vector<RE::BSShaderProperty*> properties;
            walk(a_root, [&](RE::NiAVObject& a_object) {
                auto* geometry = a_object.IsGeometry();
                auto* property = geometry ? geometry->GetRuntimeData().properties[1].get() : nullptr;
                if (className(property) == "BSLightingShaderProperty") {
                    properties.push_back(static_cast<RE::BSShaderProperty*>(property));
                }
            });
            if (properties.empty()) {
                return "no lighting property under the player's 3D";
            }
            std::uint32_t found = 0;
            std::optional<std::string> wrong;
            walk(a_root, [&](RE::NiAVObject& a_object) {
                auto* node = a_object.IsNode();
                if (!node || wrong) {
                    return;
                }
                auto* lighting = RE::BSLightingShaderProperty::FindPerPixelLighting(node);
                if (!lighting) {
                    return;
                }
                ++found;
                if (className(lighting) != "BSLightingShaderProperty" || std::ranges::find(properties, static_cast<RE::BSShaderProperty*>(lighting)) == properties.end()) {
                    wrong = std::format("FindPerPixelLighting of '{}' gave a {} that isn't under the player's 3D", node->GetName(), className(lighting));
                }
            });
            ctx.note("lighting properties, nodes FindPerPixelLighting answered for", std::format("{}, {}", properties.size(), found));
            if (wrong) {
                return wrong;
            }
            auto* material = properties.front()->material;
            if (!material || !material->IsCopy(material)) {
                return "a material isn't a copy of itself";
            }
            RE::NiTexture* texture = nullptr;
            for (auto* property : properties) {
                if ((texture = property->GetBaseTexture())) {
                    break;
                }
            }
            if (!texture) {
                return "no lighting property under the player's 3D has a base texture";
            }
            const char* format = texture->GetFormatString();
            ctx.note("base texture: format, memory, total, min LOD",
                std::format("{}, {}, {}, {}", format ? format : "null", texture->GetMemorySize(), texture->GetTotalSize(), texture->GetMinLOD()));
            if (!format || !*format || texture->GetMinLOD() > 16) {
                return "the base texture has no format name or a min LOD past 16";
            }
            return std::nullopt;
        }

        /**
         * ToggleMotionBlurRecurse on the player's 3D leaves every shader property's flags as they were: its retail body
         * only walks the nodes (og 253414, VR 0x278F030, ae 2316287).
         */
        std::optional<std::string> checkMotionBlur(Context& ctx, RE::NiAVObject* a_root)
        {
            std::vector<std::pair<RE::BSShaderProperty*, std::uint64_t>> before;
            walk(a_root, [&](RE::NiAVObject& a_object) {
                auto* geometry = a_object.IsGeometry();
                auto* property = geometry ? geometry->GetRuntimeData().properties[1].get() : nullptr;
                const auto name = className(property);
                if (name == "BSLightingShaderProperty" || name == "BSEffectShaderProperty") {
                    auto* shader = static_cast<RE::BSShaderProperty*>(property);
                    before.emplace_back(shader, shader->flags.underlying());
                }
            });
            RE::BSShaderProperty::ToggleMotionBlurRecurse(a_root);
            const auto changed = std::ranges::count_if(before, [](const auto& a_entry) {
                return a_entry.first->flags.underlying() != a_entry.second;
            });
            ctx.note("shader properties, changed by the toggle", std::format("{}, {}", before.size(), changed));
            if (before.empty() || changed != 0) {
                return "ToggleMotionBlurRecurse changed shader flags, or the player's 3D has no shader property";
            }
            return std::nullopt;
        }

        /**
         * SetAlpha on a lighting property of the probe's own: below 1 it takes the value and asks for new passes.
         */
        std::optional<std::string> checkAlpha(Context& ctx)
        {
            RE::NiPointer<RE::BSLightingShaderProperty> property{ RE::BSLightingShaderProperty::Create() };
            if (!property) {
                return "BSLightingShaderProperty::Create made nothing";
            }
            property->lastRenderPassState = 5;
            const float start = property->alpha;
            property->SetAlpha(0.5f);
            ctx.note("alpha before, after; pass state", std::format("{:.2f}, {:.2f}; {:X}", start, property->alpha, property->lastRenderPassState));
            if (!isNear(property->alpha, 0.5f) || (start >= 1.0f && property->lastRenderPassState != 0x7FFFFFFF)) {
                return "SetAlpha(0.5) didn't take the value or keep the pass state rule";
            }
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R9", "scene-math", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 60,
            .description = "NiQuaternion FromAngleAxis, ToAngleAxis, FromEulerAnglesXYZ, Intermediate and Squad, NiMatrix3::ExtractAngleAndAxis, "
                           "BSShaderProperty::ProcessFadingLODFeature and NiColor::Clamp on values of the probe's own",
        },
        [](Context& ctx) -> Step {
            if (auto failed = checkQuaternions(ctx)) {
                return Step::fail(*failed);
            }
            if (auto failed = checkFadeAndColor()) {
                return Step::fail(*failed);
            }
            return Step::pass();
        });

    REBENCH_PROBE("R9", "scene-extra-data", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 60,
            .description = "NiObjectNET::MoveExtraDataFrom and NiExtraDataContainer::Remove between nodes of the probe's own, and the "
                           "controller tests of a node without controllers",
        },
        [](Context& ctx) -> Step {
            if (auto failed = checkExtraData(ctx)) {
                return Step::fail(*failed);
            }
            return Step::pass();
        });

    REBENCH_PROBE("R9", "scene-player", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "On the player's 3D: HasTransformController and ShouldMandatoryUpdate against its controllers, FindPerPixelLighting, "
                           "IsCopy, the texture getters, ToggleMotionBlurRecurse (a walk that changes nothing); SetAlpha on a lighting property of its own",
        },
        [](Context& ctx) -> Step {
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D();
            if (!root) {
                return Step::fail("the player has no 3D");
            }
            for (auto* check : { +[](Context& a_ctx, RE::NiAVObject* a_root) {
                                    return checkControllers(a_ctx, a_root);
                                },
                     +[](Context& a_ctx, RE::NiAVObject* a_root) {
                         return checkLighting(a_ctx, a_root);
                     },
                     +[](Context& a_ctx, RE::NiAVObject* a_root) {
                         return checkMotionBlur(a_ctx, a_root);
                     } }) {
                if (auto failed = check(ctx, root)) {
                    return Step::fail(*failed);
                }
            }
            if (auto failed = checkAlpha(ctx)) {
                return Step::fail(*failed);
            }
            return Step::pass();
        });
}

// ---- area files
namespace re_bench::probe::r9_files
{
    namespace
    {
        constexpr std::uint32_t fourCC(const char (&a_code)[5])
        {
            return static_cast<std::uint32_t>(a_code[0]) | static_cast<std::uint32_t>(a_code[1]) << 8 | static_cast<std::uint32_t>(a_code[2]) << 16 |
                   static_cast<std::uint32_t>(a_code[3]) << 24;
        }

        constexpr std::uint32_t TES4 = fourCC("TES4");
        constexpr std::uint32_t HEDR = fourCC("HEDR");
        constexpr std::uint32_t DESC = fourCC("DESC");
        constexpr std::uint32_t GRUP = fourCC("GRUP");
        constexpr std::uint32_t COMPRESSED = 0x40000; // a record's compressed flag
        constexpr RE::TESFormID PISTOL_10MM = 0x4822;

        std::string className(const void* a_object)
        {
            const auto rtti = a_object ? re::rttiName(a_object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        std::filesystem::path tempPath(std::string_view a_name)
        {
            return std::filesystem::temp_directory_path() / std::format("REBench-r9-{}.tmp", a_name);
        }

        void writeText(const std::filesystem::path& a_path, std::string_view a_text)
        {
            std::ofstream out{ a_path, std::ios::binary | std::ios::trunc };
            out.write(a_text.data(), static_cast<std::streamsize>(a_text.size()));
        }

        std::string readText(const std::filesystem::path& a_path)
        {
            std::ifstream in{ a_path, std::ios::binary };
            return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
        }

        void removeFile(const std::filesystem::path& a_path)
        {
            std::error_code error;
            std::filesystem::remove(a_path, error);
        }

        /**
         * The BSSystemFile calls on the system file of an NiFile opened read-write on "0123456789": reads, seeks and
         * writes, checked by the bytes read and, after the file is closed, by the file's bytes on disk.
         */
        std::optional<std::string> checkSystemFile(Context& ctx, const std::filesystem::path& a_path)
        {
            writeText(a_path, "0123456789");
            const auto text = a_path.string();
            auto* file = RE::NiFile::GetFile(text.c_str(), RE::NiFile::OpenMode::kReadWrite, 0);
            if (!file) {
                return "NiFile::GetFile(read-write) made nothing";
            }
            ctx.note("GetFile made", className(file));
            if (!file->good) {
                delete file;
                return "NiFile::GetFile(read-write) didn't open the file";
            }
            auto& system = file->systemFile;
            std::string failure;
            char buffer[16]{};
            std::uint64_t count = 0;
            std::uint64_t position = 0;
            RE::BSSystemFile::Info info{};
            if (const auto error = system.DoGetInfo(info); error != 0 || info.fileSize != 10 || static_cast<std::uint64_t>(info.modifyTime) == 0) {
                failure = std::format("DoGetInfo: error {}, size {}", error, info.fileSize);
            } else if (const auto read = system.DoRead(buffer, 4, count); read != 0 || count != 4 || std::string_view(buffer, 4) != "0123") {
                failure = std::format("DoRead(4): error {}, {} bytes '{}'", read, count, std::string_view(buffer, 4));
            } else if (const auto seek = system.DoSeek(2, RE::BSSystemFile::SeekMode::kCurrent, position); seek != 0 || position != 6) {
                failure = std::format("DoSeek(+2, current): error {}, at {}", seek, position);
            } else if (const auto next = system.DoRead(buffer, 2, count); next != 0 || count != 2 || std::string_view(buffer, 2) != "67") {
                failure = std::format("DoRead after the seek: error {}, '{}'", next, std::string_view(buffer, 2));
            } else if (const auto at = system.DoReadAt(buffer, 3, 1, count); at != 0 || count != 3 || std::string_view(buffer, 3) != "123") {
                failure = std::format("DoReadAt(3 at 1): error {}, '{}'", at, std::string_view(buffer, 3));
            } else if (const auto writeAt = system.DoWriteAt("AB", 2, 8, count); writeAt != 0 || count != 2) {
                failure = std::format("DoWriteAt(2 at 8): error {}, {} bytes", writeAt, count);
            } else if (const auto end = system.DoSeek(0, RE::BSSystemFile::SeekMode::kEnd, position); end != 0 || position != 10) {
                failure = std::format("DoSeek(0, end): error {}, at {}", end, position);
            } else if (const auto write = system.DoWrite("XY", 2, count); write != 0 || count != 2) {
                failure = std::format("DoWrite(2): error {}, {} bytes", write, count);
            } else if (const auto cut = system.DoTruncate(3); cut != 0) {
                failure = std::format("DoTruncate(3): error {}", cut);
            }
            std::uint64_t size = 0;
            if (failure.empty() && (system.DoGetSize(size) != 0 || size != 9)) {
                failure = std::format("after DoTruncate(3) of 12 bytes the size is {}", size);
            }
            if (failure.empty()) {
                if (const auto begin = system.DoSeek(5, RE::BSSystemFile::SeekMode::kBegin, position); begin != 0 || position != 5) {
                    failure = std::format("DoSeek(5, begin): error {}, at {}", begin, position);
                } else if (const auto ended = system.DoSetEndOfFile(); ended != 0) {
                    failure = std::format("DoSetEndOfFile: error {}", ended);
                }
            }
            delete file;
            if (!failure.empty()) {
                return failure;
            }
            if (const auto bytes = readText(a_path); bytes != "01234") {
                return std::format("the file holds '{}' after the writes and cuts, not '01234'", bytes);
            }
            ctx.note("system file", "read, seek, read at, write at, write, truncate and end of file on 0123456789");
            return std::nullopt;
        }

        /**
         * RenameFile onto a free name, onto a taken one kept (6) and replaced; SetTime's modified time against the
         * file system's.
         */
        std::optional<std::string> checkRenameAndTime(Context& ctx, const std::filesystem::path& a_from, const std::filesystem::path& a_to)
        {
            removeFile(a_to);
            const auto from = a_from.string();
            const auto to = a_to.string();
            if (const auto moved = RE::BSSystemFile::RenameFile(from.c_str(), to.c_str(), false); moved != 0 || std::filesystem::exists(a_from) || readText(a_to) != "01234") {
                return std::format("RenameFile onto a free name gave {}", moved);
            }
            writeText(a_from, "second");
            const auto kept = RE::BSSystemFile::RenameFile(from.c_str(), to.c_str(), true);
            if (kept == 0 || readText(a_to) != "01234" || !std::filesystem::exists(a_from)) {
                return std::format("RenameFile onto a taken name, keeping it, gave {}", kept);
            }
            if (const auto replaced = RE::BSSystemFile::RenameFile(from.c_str(), to.c_str(), false);
                replaced != 0 || readText(a_to) != "second" || std::filesystem::exists(a_from)) {
                return std::format("RenameFile onto a taken name, replacing it, gave {}", replaced);
            }
            // 2020-01-02 03:04:05 UTC in FILETIME ticks; MSVC's file_clock counts the same ticks from the same epoch
            constexpr std::uint64_t TICKS = 132225422450000000;
            const REX::W32::FILETIME time{ TICKS };
            const auto set = RE::BSSystemFile::SetTime(to.c_str(), nullptr, nullptr, &time);
            const auto written = static_cast<std::uint64_t>(std::filesystem::last_write_time(a_to).time_since_epoch().count());
            ctx.note("SetTime", std::format("error {}, modified {}", set, written));
            if (set != 0 || written != TICKS) {
                return std::format("SetTime gave {}; the file's modified time is {}, not {}", set, written, TICKS);
            }
            return std::nullopt;
        }

        /**
         * An NiFile opened write-only with a buffer: PutS fills the buffer, Flush writes it, DiskWrite writes past it.
         */
        std::optional<std::string> checkFlush(Context& ctx, const std::filesystem::path& a_path)
        {
            removeFile(a_path);
            const auto text = a_path.string();
            auto* file = RE::NiFile::GetFile(text.c_str(), RE::NiFile::OpenMode::kWriteOnly, 0x100);
            if (!file || !file->good) {
                delete file;
                return "NiFile::GetFile(write-only) didn't open a new file";
            }
            std::string failure;
            const auto put = file->PutS("abc");
            const auto before = std::filesystem::file_size(a_path);
            const bool flushed = file->Flush();
            const auto after = std::filesystem::file_size(a_path);
            const auto direct = file->DiskWrite("defg", 4);
            const auto last = std::filesystem::file_size(a_path);
            if (put != 3 || before != 0 || !flushed || after != 3 || direct != 4 || last != 7) {
                failure = std::format("PutS {}, sizes {} then {} after Flush ({}), DiskWrite {} then {}", put, before, after, flushed, direct, last);
            }
            delete file;
            if (failure.empty() && readText(a_path) != "abcdefg") {
                failure = std::format("the file holds '{}', not 'abcdefg'", readText(a_path));
            }
            ctx.note("flush", failure.empty() ? "PutS buffered, Flush wrote 3 bytes, DiskWrite 4" : failure);
            return failure.empty() ? std::nullopt : std::optional{ failure };
        }

        // What the worker thread found in its copy of Fallout4.esm.
        struct PluginRead
        {
            std::string error;
            std::string notes;
            std::uint32_t descriptionID = 0; // the perk's DESC as BGSLocalizedStringDL::LoadChunk read it
        };

        /**
         * On a thread of its own, the thread's copy of Fallout4.esm: GetOffsetChunk at the header's first two chunks
         * against the engine's own GetOffsetChunk and the chunk sizes, a perk's DESC through BGSLocalizedStringDL::LoadChunk,
         * and the first compressed record's data through GetDecompressedBuffer against ReadChunkHeader.
         */
        void readPlugin(RE::TESFile* a_file, RE::TESForm* a_perk, PluginRead& a_out)
        {
            static REL::Relocation<std::uint32_t (*)(const RE::TESFile*)> engineOffsetChunk{ REL::RelocationID(775897, 2192531) };
            auto* copy = a_file->GetThreadSafeFile(0x10000);
            if (!copy || copy == a_file) {
                a_out.error = "no thread-safe copy for the worker";
                return;
            }
            copy->TESRewind(true);
            if (copy->currentform.form != TES4 || static_cast<std::uint32_t>(copy->currentchunkID.underlying()) != HEDR) {
                a_out.error = "TESRewind(true) isn't at the header's HEDR";
                return;
            }
            const auto first = copy->GetOffsetChunk();
            const auto firstSize = copy->actualChunkSize;
            if (first != engineOffsetChunk(copy) || first != copy->fileoffset + 0x18) {
                a_out.error = std::format("GetOffsetChunk at HEDR is {:X}, the engine's {:X}, the record's {:X}", first, engineOffsetChunk(copy), copy->fileoffset);
                return;
            }
            if (!copy->NextChunk()) {
                a_out.error = "the header has no second chunk";
                return;
            }
            const auto second = copy->GetOffsetChunk();
            if (second != engineOffsetChunk(copy) || second != first + 6 + firstSize) {
                a_out.error = std::format("GetOffsetChunk at the second chunk is {:X} (HEDR at {:X}, {} bytes)", second, first, firstSize);
                return;
            }
            if (!copy->SetOffsetChunk(first) || static_cast<std::uint32_t>(copy->currentchunkID.underlying()) != HEDR) {
                a_out.error = "SetOffsetChunk(GetOffsetChunk at HEDR) doesn't come back to HEDR";
                return;
            }
            a_out.notes = std::format("chunks at {:X} and {:X}", first, second);

            if (!copy->FindForm(a_perk)) {
                a_out.error = "FindForm(perk) failed";
                return;
            }
            for (std::uint32_t i = 0; i < 300 && static_cast<std::uint32_t>(copy->currentchunkID.underlying()) != DESC; ++i) {
                if (!copy->NextChunk()) {
                    break;
                }
            }
            if (static_cast<std::uint32_t>(copy->currentchunkID.underlying()) != DESC) {
                a_out.error = "the perk's record has no DESC chunk";
                return;
            }
            RE::BGSLocalizedStringDL description;
            description.LoadChunk(*copy);
            a_out.descriptionID = description.id;

            // from the header record: GetNextForm steps past the current record, so from none (TESRewind(false)) it
            // lands inside TES4; a group header's flags field is its label, so groups are skipped
            copy->TESRewind(true);
            const auto compressed = [copy] {
                return copy->currentform.form != GRUP && (copy->currentform.flags & COMPRESSED) != 0;
            };
            std::uint32_t records = 0;
            while (records < 400000 && copy->GetNextForm() && !compressed()) {
                ++records;
            }
            if (!compressed()) {
                a_out.error = std::format("no compressed record in {} records", records);
                return;
            }
            const auto* data = copy->GetDecompressedBuffer();
            if (!data || data != copy->decompressedFormBuffer) {
                a_out.error = "GetDecompressedBuffer gave no buffer for a compressed record";
                return;
            }
            std::uint32_t code = 0;
            std::uint16_t size = 0;
            std::memcpy(&code, data, 4);
            std::memcpy(&size, data + 4, 2);
            if (!copy->ReadChunkHeader() || static_cast<std::uint32_t>(copy->currentchunkID.underlying()) != code || copy->actualChunkSize != size) {
                a_out.error = std::format("the decompressed data starts with {:08X} ({} bytes); ReadChunkHeader reads {:08X} ({} bytes)",
                    code,
                    size,
                    copy->currentchunkID.underlying(),
                    copy->actualChunkSize);
                return;
            }
            a_out.notes += std::format("; compressed record {:08X} {:08X}, first chunk {:08X}", copy->currentform.form, copy->currentform.formID, code);
        }

        /**
         * A perk of Fallout4.esm whose description has a string ID.
         */
        RE::BGSPerk* findPerk(const RE::TESFile* a_file)
        {
            for (auto* perk : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSPerk>()) {
                const auto* files = perk ? perk->sourceFiles.array : nullptr;
                if (files && !files->empty() && (*files)[0] == a_file && perk->descriptionText.id != 0) {
                    return perk;
                }
            }
            return nullptr;
        }

        /**
         * GetActive against the engine's GetActive on every loaded file; GetMaster(first and last) and IndexInArray on
         * the 10mm pistol's source files against a scan of the list.
         */
        std::optional<std::string> checkFileHelpers(Context& ctx)
        {
            static REL::Relocation<bool (*)(const RE::TESFile*)> engineActive{ REL::RelocationID(344500, 2192553) };
            std::uint32_t active = 0;
            for (auto* file : RE::TESDataHandler::GetSingleton()->files) {
                if (file && file->GetActive() != engineActive(file)) {
                    return std::format("GetActive of {} differs from the engine's", file->filename);
                }
                active += file && file->GetActive() ? 1 : 0;
            }
            ctx.note("active flag", std::format("{} files", active));
            auto* pistol = RE::TESForm::GetFormByID(PISTOL_10MM);
            const auto* files = pistol ? pistol->sourceFiles.array : nullptr;
            if (!files || files->empty()) {
                return "the 10mm pistol has no source files";
            }
            RE::TESFile* firstMaster = nullptr;
            RE::TESFile* lastMaster = nullptr;
            for (std::uint32_t i = 0; i < files->size(); ++i) {
                auto* file = (*files)[i];
                if (files->IndexInArray(file) != i) {
                    return std::format("IndexInArray of file {} is {}", i, files->IndexInArray(file));
                }
                if (file && file->IsMaster()) {
                    firstMaster = firstMaster ? firstMaster : file;
                    lastMaster = file;
                }
            }
            bool listsNull = false;
            for (std::uint32_t i = 0; i < files->size(); ++i) {
                listsNull = listsNull || (*files)[i] == nullptr;
            }
            if (!listsNull && files->IndexInArray(nullptr) != files->size()) {
                return "IndexInArray of a file not in the list isn't the list's size";
            }
            const auto first = pistol->sourceFiles.GetMaster(true);
            const auto last = pistol->sourceFiles.GetMaster(false);
            ctx.note("10mm pistol's masters", std::format("{} files, first {}, last {}", files->size(), first ? first->filename : "none", last ? last->filename : "none"));
            if (first != firstMaster || last != lastMaster) {
                return "TESFileContainer::GetMaster doesn't give the first and last masters of the list";
            }
            return std::nullopt;
        }

        // An entry of a file's interior cell offset table, as SetInteriorOffsetForCell and SetTempOffsetForCell write it.
        struct OffsetEntry
        {
            std::uint32_t formID;
            std::uint32_t tempOffset;
            std::uint32_t interiorOffset;
        };

        static_assert(sizeof(OffsetEntry) == 0xC);

        /**
         * Changes a cell's interior and temporary offsets in a file's table and puts them back at once:
         * GetInteriorOffsetForCell (tested) must see the interior one and not the temporary one.
         */
        std::optional<std::string> checkCellOffsets(Context& ctx, RE::TESFile& a_file)
        {
            auto* table = reinterpret_cast<RE::BSTArray<OffsetEntry>*>(a_file.interiorCellOffsetData);
            if (!table || table->empty()) {
                return "the file has no interior cell offset table";
            }
            const auto count = table->size();
            RE::TESObjectCELL* cell = nullptr;
            std::uint32_t index = count / 2;
            for (; index < count && !cell; ++index) {
                auto* form = RE::TESForm::GetFormByID((*table)[index].formID);
                cell = form ? form->As<RE::TESObjectCELL>() : nullptr;
            }
            if (!cell) {
                return "no cell of the table's second half is loaded as a form";
            }
            const auto entry = (*table)[index - 1];
            const auto interior = a_file.GetInteriorOffsetForCell(cell);
            a_file.SetInteriorOffsetForCell(cell, interior + 0x10);
            const auto moved = a_file.GetInteriorOffsetForCell(cell);
            a_file.SetInteriorOffsetForCell(cell, interior);
            const auto back = a_file.GetInteriorOffsetForCell(cell);
            a_file.SetTempOffsetForCell(cell, entry.tempOffset + 0x10);
            const auto temp = (*table)[index - 1].tempOffset;
            const auto interiorAfterTemp = a_file.GetInteriorOffsetForCell(cell);
            a_file.SetTempOffsetForCell(cell, entry.tempOffset);
            const auto tempBack = (*table)[index - 1].tempOffset;
            ctx.note("cell offsets", std::format("{:08X}: interior {:X}, temp {:X}, {} entries", cell->GetFormID(), interior, entry.tempOffset, count));
            if (moved != interior + 0x10 || back != interior || table->size() != count) {
                return std::format("SetInteriorOffsetForCell: read back {:X} then {:X} (was {:X})", moved, back, interior);
            }
            if (temp != entry.tempOffset + 0x10 || interiorAfterTemp != interior || tempBack != entry.tempOffset || table->size() != count) {
                return std::format("SetTempOffsetForCell: entry {:X} then {:X} (was {:X}), interior {:X}", temp, tempBack, entry.tempOffset, interiorAfterTemp);
            }
            return std::nullopt;
        }
    }

    // BSSystemFile's file operations and NiFile's factory, flush and raw write on the probe's own temporary files,
    // checked by the bytes read and by the files on disk; RenameFile and SetTime against the file system.
    REBENCH_PROBE("R9", "files-system-file", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "NiFile::GetFile/Flush/DiskWrite, BSSystemFile::DoRead/DoReadAt/DoWrite/DoWriteAt/DoSeek/DoSetEndOfFile/DoTruncate/"
                           "DoGetInfo/RenameFile/SetTime on the probe's own temporary files",
        },
        [](Context& ctx) -> Step {
            const auto first = tempPath("files-a");
            const auto second = tempPath("files-b");
            const auto third = tempPath("files-c");
            auto failure = checkSystemFile(ctx, first);
            if (!failure) {
                failure = checkRenameAndTime(ctx, first, second);
            }
            if (!failure) {
                failure = checkFlush(ctx, third);
            }
            for (const auto& path : { first, second, third }) {
                removeFile(path);
            }
            return failure ? Step::fail(*failure) : Step::pass("the file operations read and wrote what the files hold");
        });

    // Fallout4.esm read through a worker's copy with the new record helpers, a perk's description ID against the loaded
    // form's, the file flags and a form's source-file list.
    REBENCH_PROBE("R9", "files-plugin-read", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESFile::GetOffsetChunk/GetDecompressedBuffer/GetActive, BGSLocalizedStringDL::LoadChunk, "
                           "TESFileContainer::GetMaster, TESFileArray::IndexInArray",
        },
        [](Context& ctx) -> Step {
            auto* file = const_cast<RE::TESFile*>(RE::TESDataHandler::GetSingleton()->LookupModByName("Fallout4.esm"));
            if (!file) {
                return Step::fail("Fallout4.esm isn't loaded");
            }
            auto* perk = findPerk(file);
            if (!perk) {
                return Step::fail("no perk of Fallout4.esm has a description ID");
            }
            PluginRead read;
            std::thread worker([&] {
                readPlugin(file, perk, read);
            });
            worker.join();
            if (!read.error.empty()) {
                return Step::fail(read.error);
            }
            ctx.note("read", read.notes);
            ctx.note("perk description", std::format("{:08X}: chunk {:08X}, loaded {:08X}", perk->GetFormID(), read.descriptionID, perk->descriptionText.id));
            if (read.descriptionID != perk->descriptionText.id) {
                return Step::fail("BGSLocalizedStringDL::LoadChunk read another string ID than the perk was loaded with");
            }
            if (const auto error = checkFileHelpers(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("the record helpers, the description ID and the source-file helpers match the engine");
        });

    // A cell's interior and temporary offsets in a file's table, changed and put back in the same frame. A table holds
    // only the interior cells its file overrides (a cell's own file keeps the offset in the cell), so Fallout4.esm's is
    // empty: the probe takes the first loaded file whose table has entries.
    REBENCH_PROBE("R9", "files-cell-offsets", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESFile::SetInteriorOffsetForCell/SetTempOffsetForCell on the table of a file that overrides interior cells, put back at once",
        },
        [](Context& ctx) -> Step {
            RE::TESFile* file = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->files) {
                const auto* table = candidate ? candidate->interiorCellOffsetData : nullptr;
                if (table && !table->empty()) {
                    file = candidate;
                    break;
                }
            }
            if (!file) {
                return Step::fail("no loaded file has interior cell offsets (none overrides an interior cell)");
            }
            ctx.note("file", std::string(file->filename));
            if (const auto error = checkCellOffsets(ctx, *file)) {
                return Step::fail(*error);
            }
            return Step::pass("the interior offset reads back, the temporary one changes only its own field");
        });

    // The static lookups: a factory by object type, an object by class name, a version string, the loading thread.
    REBENCH_PROBE("R9", "files-statics", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "IFormFactory::FindObjectTypeFactory, NiStream::CreateObjectByRTTI/GetVersionFromString, "
                           "BSResource::IEntryDB::QIsPrimaryLoadingThread",
        },
        [](Context& ctx) -> Step {
            const auto factories = RE::IFormFactory::GetFormFactories();
            auto* weapons = factories[std::to_underlying(RE::ENUM_FORM_ID::kWEAP)];
            if (!weapons) {
                return Step::fail("no weapon factory");
            }
            const auto type = weapons->GetObjectType();
            RE::IFormFactory* expected = nullptr;
            for (auto* factory : factories) {
                if (factory && factory->GetObjectType() == type) {
                    expected = factory;
                    break;
                }
            }
            auto* found = RE::IFormFactory::FindObjectTypeFactory(type);
            ctx.note("FindObjectTypeFactory", std::format("type {}: {}", std::to_underlying(type), found ? found->GetFormName() : "null"));
            if (found != expected || !found) {
                return Step::fail("FindObjectTypeFactory gave another factory than the table's first of the weapons' object type");
            }

            RE::NiPointer<RE::NiObject> node{ RE::NiStream::CreateObjectByRTTI("NiNode") };
            const auto name = className(node.get());
            auto* nothing = RE::NiStream::CreateObjectByRTTI("REBenchNoSuchClass");
            if (name != "NiNode" || nothing) {
                return Step::fail(std::format("CreateObjectByRTTI made a {} for NiNode, {} for an unknown class", name, className(nothing)));
            }
            const auto version = RE::NiStream::GetVersionFromString("20.2.0.7");
            if (version != 0x14020007) {
                return Step::fail(std::format("GetVersionFromString(20.2.0.7) is {:08X}", version));
            }

            const bool mainPrimary = RE::BSResource::IEntryDB::QIsPrimaryLoadingThread();
            const bool mainCanWait = RE::BSResource::IEntryDB::QCanRequestWait();
            bool workerPrimary = true;
            std::thread worker([&] {
                workerPrimary = RE::BSResource::IEntryDB::QIsPrimaryLoadingThread();
            });
            worker.join();
            ctx.note("primary loading thread", std::format("main {}, can wait {}, worker {}", mainPrimary, mainCanWait, workerPrimary));
            if (workerPrimary || (mainPrimary && mainCanWait)) {
                return Step::fail("QIsPrimaryLoadingThread is true on a new thread, or the main thread is primary and may still wait");
            }
            return Step::pass("the factory, the object, the version and the loading thread are as the engine's tables say");
        });
}

// ---- area havokfn
namespace re_bench::probe::r9_havokfn
{
    namespace
    {
        constexpr RE::TESFormID STIMPAK = 0x23736;
        constexpr std::uint32_t PLACING_FRAMES = 240;
        constexpr std::uint32_t SETTLING_FRAMES = 30;

        bool isClose(const float a_left, const float a_right, const float a_tolerance)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        float length(const RE::hkVector4f& a_vector)
        {
            return std::sqrt(a_vector.x * a_vector.x + a_vector.y * a_vector.y + a_vector.z * a_vector.z);
        }

        std::string text(const RE::hkVector4f& a_vector)
        {
            return std::format("{:.3f} {:.3f} {:.3f}", a_vector.x, a_vector.y, a_vector.z);
        }

        RE::hkAabb box(const RE::hkVector4f& a_min, const RE::hkVector4f& a_max)
        {
            RE::hkAabb aabb;
            aabb.min = a_min;
            aabb.max = a_max;
            return aabb;
        }

        struct Placed
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0; // the frames since its body was found
            RE::bhkNPCollisionObject* collision = nullptr;
            RE::hknpBSWorld* havok = nullptr;
            RE::hknpBodyId id{ 0x7FFFFFFF };
        };

        /**
         * Places the stimpak in front of the player on the first call, then waits until its body is in the world for a
         * few frames. Nothing while it waits; an error text, or an empty one once the body is there.
         */
        std::optional<std::string> findBody(Context& ctx, Placed& a_placed)
        {
            if (ctx.step() == 0) {
                auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                if (!object) {
                    return "there is no stimpak";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 120.0f;
                position.y += std::cos(player.data.angle.z) * 120.0f;
                position.z += 60.0f;
                a_placed.handle = game::placeInWorld(*object, position, 0.0f);
                const auto reference = a_placed.handle ? a_placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the stimpak wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            const auto reference = a_placed.handle ? a_placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            auto* root = reference ? reference->Get3D() : nullptr;
            a_placed.havok = RE::hknpBSWorld::FromBhkWorld(world);
            a_placed.collision = root ? RE::bhkUtilFunctions::FindFirstCollisionObject(root) : nullptr;
            a_placed.id = a_placed.collision ? a_placed.collision->GetBodyId() : RE::hknpBodyId{ 0x7FFFFFFF };
            if (a_placed.havok && a_placed.id.value != 0x7FFFFFFF && world->IsBodyAdded(a_placed.id) && ++a_placed.since >= SETTLING_FRAMES) {
                return "";
            }
            if (++a_placed.waited > PLACING_FRAMES) {
                return std::format("no body after {} frames", PLACING_FRAMES);
            }
            return std::nullopt;
        }

        void remove(Context& ctx, Placed& a_placed)
        {
            if (const auto reference = a_placed.handle ? a_placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_placed = {};
        }

        /**
         * SetBodyVelocity, then GetBodyVelocity: the linear velocity set and GetBodyLinearVelocity's, an angular one as
         * long as the one set and as GetBodyAngularVelocity's.
         */
        std::optional<std::string> checkVelocity(Context& ctx, Placed& a_placed)
        {
            auto& havok = *a_placed.havok;
            RE::hkVector4f linearSet{ 0.0f, 0.0f, 1.5f, 0.0f };
            RE::hkVector4f angularSet{ 0.0f, 0.0f, 2.0f, 0.0f };
            RE::hkVector4f linear, angular, linearAlone, angularAlone;
            {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                havok.SetBodyVelocity(a_placed.id, linearSet, angularSet);
                havok.GetBodyVelocity(a_placed.id, linear, angular);
                linearAlone = havok.GetBodyLinearVelocity(a_placed.id);
                havok.GetBodyAngularVelocity(a_placed.id, angularAlone);
            }
            ctx.note("linear, angular; alone", std::format("{} / {}; {} / {}", text(linear), text(angular), text(linearAlone), text(angularAlone)));
            if (!isClose(linear.z, linearSet.z, 1e-3f) || !isClose(linear.x, 0.0f, 1e-3f) || !isClose(linear.y, 0.0f, 1e-3f) || !isClose(linear.z, linearAlone.z, 1e-4f)) {
                return "GetBodyVelocity's linear velocity isn't the one set";
            }
            if (!isClose(length(angular), length(angularSet), 1e-2f) || !isClose(length(angular), length(angularAlone), 1e-3f)) {
                return "GetBodyVelocity's angular velocity isn't as long as the one set";
            }
            return std::nullopt;
        }

        /**
         * InitializeWithDensity of the body's template at two densities: a dynamic motion whose mass doubles with the
         * density.
         */
        std::optional<std::string> checkDensity(Context& ctx, Placed& a_placed)
        {
            const auto* system = a_placed.collision->GetPhysicsSystem();
            const auto& cinfo = system->data->bodyCinfos[static_cast<std::int32_t>(a_placed.collision->systemBodyIdx)];
            RE::hknpMotionCinfo light;
            RE::hknpMotionCinfo heavy;
            light.InitializeWithDensity(&cinfo, 1, 100.0f);
            heavy.InitializeWithDensity(&cinfo, 1, 200.0f);
            ctx.note("inverse mass at 100 and 200", std::format("{:.5f}, {:.5f}", light.inverseMass, heavy.inverseMass));
            if (!(light.inverseMass > 0.0f) || !isClose(heavy.inverseMass * 2.0f, light.inverseMass, light.inverseMass * 0.01f)) {
                return "InitializeWithDensity's mass doesn't double with the density";
            }
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R9", "havokfn-aabb-memory", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 60,
            .description = "hkAabb::IsValid on a box, a flat one, an inverted one and one with a NaN; hkMemoryRouter::GetEasyAllocSize "
                           "of an EasyAlloc block of this thread's heap",
        },
        [](Context& ctx) -> Step {
            const float nan = std::numeric_limits<float>::quiet_NaN();
            const bool valid = box({ 0, 0, 0, 0 }, { 1, 2, 3, 0 }).IsValid();
            const bool flat = box({ 1, 1, 1, 0 }, { 1, 1, 1, 0 }).IsValid();
            const bool inverted = box({ 0, 5, 0, 0 }, { 1, 2, 3, 0 }).IsValid();
            const bool withNaN = box({ 0, 0, nan, 0 }, { 1, 2, 3, 0 }).IsValid();
            ctx.note("valid, flat, inverted, NaN", std::format("{}, {}, {}, {}", valid, flat, inverted, withNaN));
            if (!valid || !flat || inverted || withNaN) {
                return Step::fail("IsValid doesn't take ordered boxes alone");
            }
            auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (!router || !router->heap) {
                return Step::fail("the main thread has no hkMemoryRouter");
            }
            void* block = RE::hkMemoryRouter::EasyAlloc(*router->heap, 100);
            if (!block) {
                return Step::fail("EasyAlloc gave nothing");
            }
            const auto size = RE::hkMemoryRouter::GetEasyAllocSize(*router->heap, block);
            RE::hkMemoryRouter::EasyFree(*router->heap, block);
            ctx.note("GetEasyAllocSize of a 100-byte block", std::to_string(size));
            return size == 100 ? Step::pass() : Step::fail("GetEasyAllocSize isn't the size asked for");
        });

    REBENCH_PROBE("R9", "havokfn-body", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "On a stimpak the probe places: hknpWorld::GetBodyVelocity after SetBodyVelocity, against the linear and "
                           "angular getters, and hknpMotionCinfo::InitializeWithDensity from its template at two densities",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<Placed>();
            const auto found = findBody(ctx, placed);
            if (!found) {
                return Step::next();
            }
            std::optional<std::string> failed = found->empty() ? checkVelocity(ctx, placed) : found;
            if (!failed) {
                failed = checkDensity(ctx, placed);
            }
            remove(ctx, placed);
            return failed ? Step::fail(*failed) : Step::pass();
        });
}
