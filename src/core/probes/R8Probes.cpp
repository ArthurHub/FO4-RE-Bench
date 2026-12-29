// Round 8 (R8) of the beyond-libxse items: tier-4 classes and functions, by area
// (classes, actors, items, world, refs, quest, scene, misc, held). Each area keeps its helpers in its own namespace.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"
#include "core/re/RttiName.h"

// Windows.h (through CommonUtils.h) defines near and far as empty macros: NiFrustum has members of those names.
#undef near
#undef far

// ---- area classes
namespace re_bench::probe::r8_classes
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
            checked.entry(".?AVTexture@BSTextureArray@@", RE::VTABLE::BSTextureArray__Texture);
            checked.entry(".?AVMasterTexture@BSTextureArray@@", RE::VTABLE::BSTextureArray__MasterTexture);
            checked.entry(".?AVChildOrigin@BSConnectPoint@@", RE::VTABLE::BSConnectPoint__ChildOrigin);
            checked.entry(".?AVChildren@BSConnectPoint@@", RE::VTABLE::BSConnectPoint__Children);
            checked.entry(".?AVParents@BSConnectPoint@@", RE::VTABLE::BSConnectPoint__Parents);
            checked.entry(".?AVBSShaderDismembermentExtraData@BSDismember@@", RE::VTABLE::BSDismember__BSShaderDismembermentExtraData);
            checked.entry(".?AVStore@GameScript@@", RE::VTABLE::GameScript__Store);
            checked.entry(".?AVCacheDrive@BSResource@@", RE::VTABLE::BSResource__CacheDrive);
            checked.entry(".?AVTask@CacheDrive@BSResource@@", RE::VTABLE::BSResource__CacheDrive__Task);
            checked.entry(".?AVLOSDetectionEventData@Internal@GameScript@@", RE::VTABLE::GameScript__Internal__LOSDetectionEventData);
            checked.entry(".?AVLOSDirectEventData@Internal@GameScript@@", RE::VTABLE::GameScript__Internal__LOSDirectEventData);
            checked.entry(".?AVLOSEventData@Internal@GameScript@@", RE::VTABLE::GameScript__Internal__LOSEventData);
            checked.entry(".?AUInitDataMessage@nsPlayBinkMenu@@", RE::VTABLE::nsPlayBinkMenu__InitDataMessage);
            checked.entry(".?AVMessageData@nsWS_Caravan@@", RE::VTABLE::nsWS_Caravan__MessageData);
            checked.entry(".?AVImpl@CacheDrive@BSResource@@", RE::VTABLE::BSResource__CacheDrive__Impl);
            checked.entry(".?AVBuildThread@DynamicNavmesh@@", RE::VTABLE::DynamicNavmesh__BuildThread);
            checked.entry(".?AVAnimationCallbacks@Internal@GameScript@@", RE::VTABLE::GameScript__Internal__AnimationCallbacks);
            checked.entry(".?AVHolotapeSelectionCallback@TerminalMenuUtils@@", RE::VTABLE::TerminalMenuUtils__HolotapeSelectionCallback);
            checked.entry(".?AVVatsMenuObj@VATSMenuPrivate@@", RE::VTABLE::VATSMenuPrivate__VatsMenuObj);
            checked.entry(".?AVRequestStoreCallback@Workshop@@", RE::VTABLE::Workshop__RequestStoreCallback);
            checked.entry(".?AVConfirmInvestmentCallback@nsBarterMenu@@", RE::VTABLE::nsBarterMenu__ConfirmInvestmentCallback);
            checked.entry(".?AVHideMenuCallback@nsBarterMenu@@", RE::VTABLE::nsBarterMenu__HideMenuCallback);
            checked.entry(".?AVConfirmTakeAllTheThingsCallback@nsContainerMenu@@", RE::VTABLE::nsContainerMenu__ConfirmTakeAllTheThingsCallback);
            checked.entry(".?AVDeviceSelectCallback@nsMainMenu@@", RE::VTABLE::nsMainMenu__DeviceSelectCallback);
            checked.entry(".?AVNoDurangoUserSignedInCallback@nsMainMenu@@", RE::VTABLE::nsMainMenu__NoDurangoUserSignedInCallback);
            checked.entry(".?AVUserDisengagedCallback@nsPauseMenu@@", RE::VTABLE::nsPauseMenu__UserDisengagedCallback);
            checked.entry(".?AVConfirmResetPointsCallback@nsSPECIALMenu@@", RE::VTABLE::nsSPECIALMenu__ConfirmResetPointsCallback);
            checked.entry(".?AVBSDelayEffectParams@BSAudioEffects@@", RE::VTABLE::BSAudioEffects__BSDelayEffectParams);
            checked.entry(".?AVBSOverdriveParams@BSAudioEffects@@", RE::VTABLE::BSAudioEffects__BSOverdriveParams);
            checked.entry(".?AVBSStateVariableFilterParams@BSAudioEffects@@", RE::VTABLE::BSAudioEffects__BSStateVariableFilterParams);
            checked.entry(".?AVCombatCoverLocation@@", RE::VTABLE::CombatCoverLocation);
            checked.entry(".?AVBaseState@VATSCamera@@", RE::VTABLE::VATSCamera__BaseState);
            checked.entry(".?AVLookAtCameraState@VATSCamera@@", RE::VTABLE::VATSCamera__LookAtCameraState);
            checked.entry(".?AVIBatchRequestIter@BSStaticTriShapeDB@@", RE::VTABLE::BSStaticTriShapeDB__IBatchRequestIter);
            checked.entry(".?AVModifierBase@VATSCamera@@", RE::VTABLE::VATSCamera__ModifierBase);
            checked.entry(".?AVCombatAnimatedPath@@", RE::VTABLE::CombatAnimatedPath);
            checked.entry(".?AVCombatCoveredPath@@", RE::VTABLE::CombatCoveredPath);
            checked.entry(".?AVCombatPath@@", RE::VTABLE::CombatPath);
            checked.entry(".?AVCombatInventoryItemMagic@@", RE::VTABLE::CombatInventoryItemMagic);
            checked.entry(".?AVCombatInventoryItemPotion@@", RE::VTABLE::CombatInventoryItemPotion);
            checked.entry(".?AVCombatInventoryItemScroll@@", RE::VTABLE::CombatInventoryItemScroll);
            checked.entry(".?AVCombatInventoryItemStaff@@", RE::VTABLE::CombatInventoryItemStaff);
            checked.entry(".?AVCombatInventoryItem@@", RE::VTABLE::CombatInventoryItem);
            checked.entry(".?AVCombatInventoryItemComposite@@", RE::VTABLE::CombatInventoryItemComposite);
            checked.entry(".?AVCombatInventoryItemGrenade@@", RE::VTABLE::CombatInventoryItemGrenade);
            checked.entry(".?AVCombatInventoryItemMelee@@", RE::VTABLE::CombatInventoryItemMelee);
            checked.entry(".?AVCombatInventoryItemOneHandedBlock@@", RE::VTABLE::CombatInventoryItemOneHandedBlock);
            checked.entry(".?AVCombatInventoryItemRanged@@", RE::VTABLE::CombatInventoryItemRanged);
            checked.entry(".?AVCombatInventoryItemShield@@", RE::VTABLE::CombatInventoryItemShield);
            checked.entry(".?AVCombatInventoryItemThrown@@", RE::VTABLE::CombatInventoryItemThrown);
            checked.entry(".?AVCombatInventoryItemTorch@@", RE::VTABLE::CombatInventoryItemTorch);
            checked.entry(".?AVCombatPathingRequest@@", RE::VTABLE::CombatPathingRequest);
            checked.entry(".?AVCombatPathingRequestAdapter@@", RE::VTABLE::CombatPathingRequestAdapter);
            checked.entry(".?AVCombatPathingRequestCovered@@", RE::VTABLE::CombatPathingRequestCovered);
            checked.entry(".?AVCombatPathingRequestMultiGoal@@", RE::VTABLE::CombatPathingRequestMultiGoal);
            checked.entry(".?AVCombatPathingRequestStandard@@", RE::VTABLE::CombatPathingRequestStandard);
            checked.entry(".?AVCombatAimController@@", RE::VTABLE::CombatAimController);
            checked.entry(".?AVCombatDisableAimController@@", RE::VTABLE::CombatDisableAimController);
            checked.entry(".?AVCombatMatchTargetAimController@@", RE::VTABLE::CombatMatchTargetAimController);
            checked.entry(".?AVCombatMeleeAimController@@", RE::VTABLE::CombatMeleeAimController);
            checked.entry(".?AVCombatProjectileAimController@@", RE::VTABLE::CombatProjectileAimController);
            checked.entry(".?AVCombatTrackTargetAimController@@", RE::VTABLE::CombatTrackTargetAimController);
            checked.entry(".?AVCombatArea@@", RE::VTABLE::CombatArea);
            checked.entry(".?AVCombatAreaHoldPosition@@", RE::VTABLE::CombatAreaHoldPosition);
            checked.entry(".?AVCombatAreaReference@@", RE::VTABLE::CombatAreaReference);
            checked.entry(".?AVCombatAreaShape@@", RE::VTABLE::CombatAreaShape);
            checked.entry(".?AVCombatAreaStandard@@", RE::VTABLE::CombatAreaStandard);
            checked.entry(".?AVCombatMagicCaster@@", RE::VTABLE::CombatMagicCaster);
            checked.entry(".?AVCombatMagicCasterArmor@@", RE::VTABLE::CombatMagicCasterArmor);
            checked.entry(".?AVCombatMagicCasterBoundItem@@", RE::VTABLE::CombatMagicCasterBoundItem);
            checked.entry(".?AVCombatMagicCasterChameleon@@", RE::VTABLE::CombatMagicCasterChameleon);
            checked.entry(".?AVCombatMagicCasterCloak@@", RE::VTABLE::CombatMagicCasterCloak);
            checked.entry(".?AVCombatMagicCasterDisarm@@", RE::VTABLE::CombatMagicCasterDisarm);
            checked.entry(".?AVCombatMagicCasterInvisibility@@", RE::VTABLE::CombatMagicCasterInvisibility);
            checked.entry(".?AVCombatMagicCasterLight@@", RE::VTABLE::CombatMagicCasterLight);
            checked.entry(".?AVCombatMagicCasterOffensive@@", RE::VTABLE::CombatMagicCasterOffensive);
            checked.entry(".?AVCombatMagicCasterParalyze@@", RE::VTABLE::CombatMagicCasterParalyze);
            checked.entry(".?AVCombatMagicCasterReanimate@@", RE::VTABLE::CombatMagicCasterReanimate);
            checked.entry(".?AVCombatMagicCasterRestore@@", RE::VTABLE::CombatMagicCasterRestore);
            checked.entry(".?AVCombatMagicCasterScript@@", RE::VTABLE::CombatMagicCasterScript);
            checked.entry(".?AVCombatMagicCasterStagger@@", RE::VTABLE::CombatMagicCasterStagger);
            checked.entry(".?AVCombatMagicCasterSummon@@", RE::VTABLE::CombatMagicCasterSummon);
            checked.entry(".?AVCombatMagicCasterTargetEffect@@", RE::VTABLE::CombatMagicCasterTargetEffect);
            checked.entry(".?AVCombatMagicCasterWard@@", RE::VTABLE::CombatMagicCasterWard);
            checked.entry(".?AVCombatApproachTargetPathController@@", RE::VTABLE::CombatApproachTargetPathController);
            checked.entry(".?AVCombatBehaviorTreeCreateContextNodeBase@@", RE::VTABLE::CombatBehaviorTreeCreateContextNodeBase);
            checked.entry(".?AVCombatChangePositionPathController@@", RE::VTABLE::CombatChangePositionPathController);
            checked.entry(".?AVCombatEnterCoverPathController@@", RE::VTABLE::CombatEnterCoverPathController);
            checked.entry(".?AVCombatFindCoverPathSpeedController@@", RE::VTABLE::CombatFindCoverPathSpeedController);
            checked.entry(".?AVCombatFollowTargetPathController@@", RE::VTABLE::CombatFollowTargetPathController);
            checked.entry(".?AVCombatMantlePathController@@", RE::VTABLE::CombatMantlePathController);
            checked.entry(".?AVCombatPathController@@", RE::VTABLE::CombatPathController);
            checked.entry(".?AVCombatTunnelPathController@@", RE::VTABLE::CombatTunnelPathController);
            checked.entry(".?AVCombatBehaviorTreeLinkNode@@", RE::VTABLE::CombatBehaviorTreeLinkNode);
            checked.entry(".?AVCombatBehaviorTreeNode@@", RE::VTABLE::CombatBehaviorTreeNode);
            checked.entry(".?AVCombatBehaviorTreeRootNode@@", RE::VTABLE::CombatBehaviorTreeRootNode);
            checked.entry(".?AVCombatTargetSelectorPreferred@@", RE::VTABLE::CombatTargetSelectorPreferred);
            checked.entry(".?AVCombatTargetSelectorStandard@@", RE::VTABLE::CombatTargetSelectorStandard);
            checked.entry(".?AVCombatTargetSelector@@", RE::VTABLE::CombatTargetSelector);
            checked.entry(".?AVCombatTargetSelectorFixed@@", RE::VTABLE::CombatTargetSelectorFixed);
            checked.entry(".?AVCombatTargetSelectorRandom@@", RE::VTABLE::CombatTargetSelectorRandom);
            checked.entry(".?AVCombatBlackboardMemberBase@@", RE::VTABLE::CombatBlackboardMemberBase);
            checked.entry(".?AVCombatMovementRequest@@", RE::VTABLE::CombatMovementRequest);
            checked.entry(".?AVCombatMovementRequestFollowActor@@", RE::VTABLE::CombatMovementRequestFollowActor);
            checked.entry(".?AVCombatPathMovementMessage@@", RE::VTABLE::CombatPathMovementMessage);
            checked.entry(".?AVCombatSearchLockData@@", RE::VTABLE::CombatSearchLockData);
            checked.entry(".?AVCombatViewController@@", RE::VTABLE::CombatViewController);
            checked.entry(".?AVCombatViewControllerGlance@@", RE::VTABLE::CombatViewControllerGlance);
            checked.entry(".?AVCombatViewControllerPath@@", RE::VTABLE::CombatViewControllerPath);
            checked.entry(".?AVCombatViewControllerStandard@@", RE::VTABLE::CombatViewControllerStandard);
            checked.entry(".?AVCombatPathBuilder@@", RE::VTABLE::CombatPathBuilder);
            checked.entry(".?AVCombatPathBuilderCovered@@", RE::VTABLE::CombatPathBuilderCovered);
            checked.entry(".?AVCombatPathBuilderOpen@@", RE::VTABLE::CombatPathBuilderOpen);
            checked.entry(".?AVDetectionListener@@", RE::VTABLE::DetectionListener);
            checked.entry(".?AVCombatGroupDetectionListener@@", RE::VTABLE::CombatGroupDetectionListener);
            checked.entry(".?AVCombatAcquireSearchDebugData@@", RE::VTABLE::CombatAcquireSearchDebugData);
            checked.entry(".?AVCombatAimControllerBase@@", RE::VTABLE::CombatAimControllerBase);
            checked.entry(".?AVCombatChargingSearchData@@", RE::VTABLE::CombatChargingSearchData);
            checked.entry(".?AVCombatCluster@@", RE::VTABLE::CombatCluster);
            checked.entry(".?AVCombatCoverSearch@@", RE::VTABLE::CombatCoverSearch);
            checked.entry(".?AVCombatCoverSearchDebugData@@", RE::VTABLE::CombatCoverSearchDebugData);
            checked.entry(".?AVCombatCoverSearchResult@@", RE::VTABLE::CombatCoverSearchResult);
            checked.entry(".?AVCombatCoveredPathDebugData@@", RE::VTABLE::CombatCoveredPathDebugData);
            checked.entry(".?AVCombatFlankingSearchData@@", RE::VTABLE::CombatFlankingSearchData);
            checked.entry(".?AVCombatFormObject@@", RE::VTABLE::CombatFormObject);
            checked.entry(".?AVCombatMeleeDebugData@@", RE::VTABLE::CombatMeleeDebugData);
            checked.entry(".?AVCombatObject@@", RE::VTABLE::CombatObject);
            checked.entry(".?AVCombatPathingDebugData@@", RE::VTABLE::CombatPathingDebugData);
            checked.entry(".?AVCombatPathingTweener@@", RE::VTABLE::CombatPathingTweener);
            checked.entry(".?AVCombatPositionTracker@@", RE::VTABLE::CombatPositionTracker);
            checked.entry(".?AVCombatProjectileDebugData@@", RE::VTABLE::CombatProjectileDebugData);
            checked.entry(".?AVCombatSharedObject@@", RE::VTABLE::CombatSharedObject);
            checked.entry(".?AVCombatSuppressiveFireBehavior@@", RE::VTABLE::CombatSuppressiveFireBehavior);
            checked.entry(".?AVCombatTargetLocation@@", RE::VTABLE::CombatTargetLocation);
            checked.entry(".?AVCombatTargetLocationSearch@@", RE::VTABLE::CombatTargetLocationSearch);
            checked.entry(".?AVCombatTargetLocationSearchResult@@", RE::VTABLE::CombatTargetLocationSearchResult);
            checked.entry(".?AVCombatBehaviorResource@@", RE::VTABLE::CombatBehaviorResource);
            checked.entry(".?AVCombatQueuedEvent@@", RE::VTABLE::CombatQueuedEvent);
            checked.entry(".?AVIAnimationEventDataForEachFunctor@@", RE::VTABLE::IAnimationEventDataForEachFunctor);
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables are their class's, {} have no ID here", checked.vtables, checked.withoutId));
        }
    }

    // every vtable entry this round writes, through the running game's RTTI
    REBENCH_PROBE("R8", "classes-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::VTABLE entry of the classes r8 declares: each ID is its class's vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });
}

// ---- area actors
namespace re_bench::probe::r8_actors
{
    namespace
    {
        using Check = std::optional<std::string>;

        /**
         * A palette source of the same template: tinting value, color and swatch copied, and the two entries identical
         * by GetIsIdentical. A mask source: only the tinting value copied, the color left at its default.
         */
        Check checkCopy(Context& ctx, RE::BGSCharacterTint::Entries& a_made)
        {
            using namespace RE::BGSCharacterTint;
            auto* source = Entry::Create(kPalette, 6);
            auto* target = Entry::Create(kPalette, 6);
            auto* other = Entry::Create(kPalette, 6);
            auto* mask = Entry::Create(kMask, 6);
            for (auto* entry : { source, target, other, mask }) {
                if (entry) {
                    a_made.entriesA.push_back(entry);
                }
            }
            if (!source || !target || !other || !mask) {
                return std::string("Entry::Create made no entry");
            }
            auto* palette = static_cast<PaletteEntry*>(source);
            palette->tingingValue = 0x40;
            palette->tintingColor = 0x00123456;
            palette->swatchID = 7;
            if (target->GetIsIdentical(source)) {
                return std::string("a fresh palette entry is identical to the changed one before the copy");
            }
            target->CopyData(source);
            const auto* copied = static_cast<const PaletteEntry*>(target);
            ctx.note("copied", std::format("value {:X} color {:X} swatch {}", copied->tingingValue, copied->tintingColor, copied->swatchID));
            if (copied->tingingValue != 0x40 || copied->tintingColor != 0x00123456 || copied->swatchID != 7) {
                return std::string("CopyData from a palette entry didn't copy its value, color and swatch");
            }
            if (!target->GetIsIdentical(source) || !source->GetIsIdentical(target)) {
                return std::string("GetIsIdentical says the copy differs from its source");
            }

            mask->tingingValue = 0x21;
            other->CopyData(mask);
            const auto* fromMask = static_cast<const PaletteEntry*>(other);
            ctx.note("fromMask", std::format("value {:X} color {:X} swatch {:X}", fromMask->tingingValue, fromMask->tintingColor, fromMask->swatchID));
            if (fromMask->tingingValue != 0x21 || fromMask->tintingColor != 0xFFFFFFFF || fromMask->swatchID != 0xFFFF) {
                return std::string("CopyData from a mask entry didn't copy only the tinting value");
            }
            if (other->GetIsIdentical(mask)) {
                return std::string("GetIsIdentical says a palette entry and a mask entry are identical");
            }
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R8", "actors-tint-copy", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BGSCharacterTint::PaletteEntry's CopyData (slot 2, through CL's declaration) takes its source by pointer: a palette source copies value, color and "
                           "swatch (GetIsIdentical agrees), a mask source the value only; on entries made by Entry::Create, freed by Entries::Clear",
        },
        [](Context& ctx) -> Step {
            RE::BGSCharacterTint::Entries made;
            const auto error = checkCopy(ctx, made);
            made.Clear();
            if (error) {
                return Step::fail(*error);
            }
            return Step::pass("CopyData copies through a pointer to its source; GetIsIdentical agrees");
        });
}

// ---- area items
namespace re_bench::probe::r8_items
{
    namespace
    {
        constexpr RE::TESFormID PLAYER_BASE = 0x7;
        constexpr std::size_t INIT_COMPONENT_SLOT = 4;

        using Check = std::optional<std::string>;

        /**
         * The first form of T defined only in the file of compile index 0 (Fallout4.esm, which has no masters), so its
         * file-local ID is its form ID.
         */
        template <class T>
        T* firstMasterOnlyForm(RE::TESDataHandler& a_data)
        {
            for (auto* form : a_data.GetFormArray<T>()) {
                if (!form || (form->GetFormID() >> 24) != 0) {
                    continue;
                }
                const auto* first = form->GetFile(0);
                if (first && first == form->GetFile(-1) && first->GetCompileIndex() == 0) {
                    return form;
                }
            }
            return nullptr;
        }

        /**
         * One component class: slot 4 of the component's vtable in a live Owner form is the engine's override (its
         * address by ID); on a stack copy, CL's InitComponent(target) resolves the target's own ID to the target, a
         * non-Target form's ID to null, and leaves the ID alone without an owner.
         */
        template <class Owner, class Component, class Target>
        Check checkInitComponent(Context& ctx, RE::TESDataHandler& a_data, const char* a_name, REL::VariantID a_id)
        {
            Owner* owner = nullptr;
            for (auto* form : a_data.GetFormArray<Owner>()) {
                if (form) {
                    owner = form;
                    break;
                }
            }
            if (!owner) {
                return std::format("{}: no form owns the component", a_name);
            }
            const auto* vtable = *reinterpret_cast<const std::uintptr_t* const*>(static_cast<Component*>(owner));
            const auto slot = vtable[INIT_COMPONENT_SLOT];
            if (slot != a_id.address()) {
                return std::format("{}: slot 4 is {:X}, the override is {:X}", a_name, slot, a_id.address());
            }
            auto* target = firstMasterOnlyForm<Target>(a_data);
            if (!target) {
                return std::format("{}: no target form only in Fallout4.esm", a_name);
            }
            alignas(8) std::uintptr_t copy[2]{ reinterpret_cast<std::uintptr_t>(vtable), target->GetFormID() };
            auto* component = reinterpret_cast<Component*>(copy);
            component->InitComponent(target);
            if (copy[1] != reinterpret_cast<std::uintptr_t>(target)) {
                return std::format("{}: {:08X} through its own file gave {:X}, not {:X}", a_name, target->GetFormID(), copy[1], reinterpret_cast<std::uintptr_t>(target));
            }
            copy[1] = PLAYER_BASE;
            component->InitComponent(target);
            if (copy[1] != 0) {
                return std::format("{}: the player base's ID gave {:X}, not null", a_name, copy[1]);
            }
            copy[1] = target->GetFormID();
            component->InitComponent(nullptr);
            if (copy[1] != target->GetFormID()) {
                return std::format("{}: without an owner the ID became {:X}", a_name, copy[1]);
            }
            ctx.note(a_name, std::format("{:08X}", target->GetFormID()));
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R8", "items-init-component", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = {},
            .frameBudget = 30,
            .description = "BaseFormComponent slot 4 InitComponent(TESForm* owner), through CL's declaration: BGSForcedLocRefType, BGSNativeTerminalForm and "
                           "BGSFeaturedItemMessage resolve a file-local form ID through the owner's file, on stack copies",
        },
        [](Context& ctx) -> Step {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) {
                return Step::fail("no data handler");
            }
            if (auto bad = checkInitComponent<RE::TESObjectACTI, RE::BGSForcedLocRefType, RE::BGSLocationRefType>(ctx,
                    *data,
                    "BGSForcedLocRefType",
                    REL::VariantID(143718, 2189170, 0x4AA10))) {
                return Step::fail(*bad);
            }
            if (auto bad = checkInitComponent<RE::TESObjectACTI, RE::BGSNativeTerminalForm, RE::BGSTerminal>(ctx,
                    *data,
                    "BGSNativeTerminalForm",
                    REL::VariantID(647487, 2189286, 0x55150))) {
                return Step::fail(*bad);
            }
            if (auto bad = checkInitComponent<RE::TESObjectBOOK, RE::BGSFeaturedItemMessage, RE::BGSMessage>(ctx,
                    *data,
                    "BGSFeaturedItemMessage",
                    REL::VariantID(610177, 2189164, 0x4A7E0))) {
                return Step::fail(*bad);
            }
            return Step::pass("three InitComponent overrides resolve the owner's file-local IDs");
        });
}

// ---- area world
namespace re_bench::probe::r8_world
{
    namespace
    {
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        // a cell is 4096 units on a side
        constexpr float CELL_SIZE = 4096.0f;

        /**
         * GetAttached at every place of the grid against the place's cell and its state (IsAttached), then
         * TESWorldSpace::GetWaterHeight at the player and four points a cell away against the cell that holds each
         * point (GetCellFromWorldCoord, TESObjectCELL::GetWaterHeight: both tested).
         */
        Step gridWaterStep(Context& ctx)
        {
            auto* tes = RE::TES::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* world = tes ? tes->GetWorldSpace() : nullptr;
            auto* grid = tes ? tes->gridCells : nullptr;
            if (!player || !world || !grid || grid->dimension == 0) {
                return Step::fail("no world space or grid: needs an exterior");
            }
            std::uint32_t attached = 0;
            for (std::uint32_t x = 0; x < grid->dimension; ++x) {
                for (std::uint32_t y = 0; y < grid->dimension; ++y) {
                    const auto* cell = grid->GetCell(x, y);
                    const bool expected = cell && cell->IsAttached();
                    if (grid->GetAttached(x, y) != expected) {
                        return Step::fail(std::format("GetAttached({}, {}) is {}, the cell {:08X} says {}", x, y, !expected, cell ? cell->GetFormID() : 0, expected));
                    }
                    attached += expected ? 1 : 0;
                }
            }
            ctx.note("grid", std::format("{} of {} places attached", attached, grid->dimension * grid->dimension));
            if (attached == 0) {
                return Step::fail("no attached cell in the grid, not even the player's");
            }

            const auto here = player->GetPosition();
            const std::array<RE::NiPoint3, 5> points{
                here,
                RE::NiPoint3{ here.x + CELL_SIZE, here.y, here.z },
                RE::NiPoint3{ here.x - CELL_SIZE, here.y, here.z },
                RE::NiPoint3{ here.x, here.y + CELL_SIZE, here.z },
                RE::NiPoint3{ here.x, here.y - CELL_SIZE, here.z },
            };
            std::uint32_t water = 0;
            for (const auto& point : points) {
                constexpr float UNTOUCHED = 12345.0f;
                float height = UNTOUCHED;
                const bool found = world->GetWaterHeight(point, height);
                auto* cell = world->GetCellFromWorldCoord(point);
                float cellHeight = UNTOUCHED;
                const bool cellFound = cell && cell->GetWaterHeight(point, cellHeight, nullptr);
                const bool same = cell ? f4cf::common::fEqual(height, cellHeight, 0.01f) : f4cf::common::fEqual(height, UNTOUCHED);
                if (found != cellFound || !same) {
                    return Step::fail(
                        std::format("at ({:.0f}, {:.0f}): world {} {}, cell {:08X} {} {}", point.x, point.y, found, height, cell ? cell->GetFormID() : 0, cellFound, cellHeight));
                }
                water += found ? 1 : 0;
                if (&point == &points.front()) {
                    ctx.note("at the player", found ? std::format("water at {:.1f}", height) : "no water");
                }
            }
            ctx.note("water", std::format("{} of {} points have water", water, points.size()));
            return Step::pass();
        }

        struct Placed
        {
            RE::ObjectRefHandle handle;
        };

        /**
         * How often a_ref is in a_cell's reference list.
         */
        std::uint32_t listed(const RE::TESObjectCELL& a_cell, const RE::TESObjectREFR* a_ref)
        {
            std::uint32_t count = 0;
            for (const auto& reference : a_cell.references) {
                count += reference.get() == a_ref ? 1 : 0;
            }
            return count;
        }

        /**
         * Places a toolbox in front of the player, then takes it out of its cell's list (RemoveReference) and puts it back
         * with each AddReference overload in turn: each must list it once in its cell. RemoveReference clears the parent
         * cell, but not in a persistent cell, and leaves the 3D where it is. The toolbox is deleted at the end.
         */
        Step addReferenceStep(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                auto* toolbox = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
                if (!toolbox || !player) {
                    return Step::fail("no toolbox form or no player");
                }
                const float heading = player->data.angle.z;
                auto position = player->data.location;
                position.x += std::sin(heading) * 150.0f;
                position.y += std::cos(heading) * 150.0f;
                placed.handle = f4cf::game::placeInWorld(*toolbox, position, 0.0f);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the toolbox wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }

            const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return Step::fail("the placed toolbox is gone");
            }
            const auto* model = reference->Get3D();
            if (!model) {
                return ctx.frame() < 600 ? Step::next() : Step::fail("the toolbox has no 3D");
            }
            const auto* modelParent = model->parent;
            auto* cell = reference->GetParentCell();
            const bool persistent = cell && cell->worldSpace && cell->worldSpace->persistentCell == cell;
            Step answer = Step::pass();
            if (!cell || listed(*cell, reference.get()) != 1) {
                answer = Step::fail("the placed toolbox isn't listed once in its parent cell");
            } else {
                std::string why;
                for (const bool byHandle : { false, true }) {
                    cell->RemoveReference(reference.get());
                    const auto removed = listed(*cell, reference.get());
                    const auto* parentAfter = reference->GetParentCell();
                    const bool keeps3D = reference->Get3D() == model && model->parent == modelParent && modelParent;
                    if (byHandle) {
                        cell->AddReference(placed.handle, false);
                    } else {
                        cell->AddReference(reference.get(), false);
                    }
                    const auto added = listed(*cell, reference.get());
                    ctx.note(byHandle ? "by handle" : "by reference",
                        std::format("listed {} after RemoveReference, parent {:08X}, 3D left {}; {} after AddReference, parent {:08X}",
                            removed,
                            parentAfter ? parentAfter->GetFormID() : 0,
                            keeps3D,
                            added,
                            reference->GetParentCell() ? reference->GetParentCell()->GetFormID() : 0));
                    if (parentAfter != (persistent ? cell : nullptr) || !keeps3D) {
                        why = "RemoveReference left the parent cell, or took the 3D out of the scene";
                        break;
                    }
                    if (removed != 0 || added != 1 || reference->GetParentCell() != cell) {
                        why = std::format("AddReference {} doesn't list the toolbox once in its cell", byHandle ? "by handle" : "by reference");
                        break;
                    }
                }
                if (!why.empty()) {
                    answer = Step::fail(why);
                }
            }
            ctx.destroyRef(reference->GetFormID(), [&] {
                f4cf::game::deleteReference(*reference);
            });
            placed = {};
            return answer;
        }
    }

    REBENCH_PROBE("R8", "world-grid-water", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 10,
            .description = "GridCellArray::GetAttached at every place against the cell's state; TESWorldSpace::GetWaterHeight at five "
                           "points against the cell that holds each",
        },
        gridWaterStep);

    REBENCH_PROBE("R8", "world-add-reference", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "TESObjectCELL::AddReference by reference and by handle on a placed toolbox, after RemoveReference, which clears the "
                           "parent cell and leaves the 3D: listed once in its cell, its parent cell",
        },
        addReferenceStep);
}

// ---- area refs
namespace re_bench::probe::r8_refs
{
    namespace
    {
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr RE::TESFormID AMMO_10MM = 0x1F276;
        constexpr std::int32_t AMMO_COUNT = 10;

        static_assert(std::to_underlying(RE::EXTRA_DATA_TYPE::kCharge) == 0x28);

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, RE::TESBoundObject* a_object, const float a_side)
        {
            if (!a_object) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * 150.0f + std::cos(heading) * a_side;
            position.y += std::cos(heading) * 150.0f - std::sin(heading) * a_side;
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

        bool hasExtra(const RE::TESObjectREFR& a_ref, const RE::EXTRA_DATA_TYPE a_type)
        {
            return a_ref.extraList && a_ref.extraList->HasType(a_type);
        }

        struct Placed
        {
            RE::NiPointer<RE::TESObjectREFR> box; // toolbox
            RE::NiPointer<RE::TESObjectREFR> pistol; // a 10mm pistol in the world
            std::uint32_t waited = 0;
        };

        /**
         * GetInventoryValue of the empty toolbox (0) and after ten 10mm rounds go in (ten times the ammo's TESValueForm
         * value); ReplaceModel against the base's own ReplaceModel slot; UpdateParentCell against SelectCell for its place.
         */
        std::optional<std::string> checkBox(Context& ctx, RE::TESObjectREFR& a_box)
        {
            const auto empty = a_box.GetInventoryValue();
            auto* ammo = RE::TESForm::GetFormByID<RE::TESAmmo>(AMMO_10MM);
            if (!ammo) {
                return "no 10mm ammo form";
            }
            a_box.AddObjectToContainer(ammo, nullptr, AMMO_COUNT, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            const auto filled = a_box.GetInventoryValue();
            const auto expected = AMMO_COUNT * static_cast<const RE::TESValueForm*>(ammo)->GetFormValue();
            ctx.note("GetInventoryValue",
                std::format("empty {}, with {} rounds {} (value each {})", empty, AMMO_COUNT, filled, static_cast<const RE::TESValueForm*>(ammo)->GetFormValue()));
            if (empty != 0 || filled != expected) {
                return "GetInventoryValue isn't 0 for the empty toolbox or the rounds' value with them";
            }

            const bool replaced = a_box.ReplaceModel();
            const bool baseReplaced = static_cast<RE::TESObject*>(a_box.data.objectReference)->ReplaceModel();
            ctx.note("ReplaceModel", std::format("{} (the base's own: {})", replaced, baseReplaced));
            if (replaced != baseReplaced) {
                return "ReplaceModel on a container isn't its base's ReplaceModel";
            }

            // SelectCell (tested) with no worldspace takes TES's, which stays the last exterior's in an interior: there
            // the reference moves to that worldspace's cell at its coordinates. It moves the point it is given when it makes
            // the cell, so it gets a copy
            auto* cell = a_box.GetParentCell();
            RE::NiPoint3 place = a_box.data.location;
            auto* selected = RE::TESDataHandler::GetSingleton()->SelectCell(place, nullptr, nullptr);
            auto* expectedCell = selected && selected != cell ? selected : cell;
            a_box.UpdateParentCell();
            ctx.note("UpdateParentCell",
                std::format("cell {:08X} -> {:08X} (SelectCell {:08X})",
                    cell ? cell->GetFormID() : 0,
                    a_box.GetParentCell() ? a_box.GetParentCell()->GetFormID() : 0,
                    selected ? selected->GetFormID() : 0));
            if (a_box.GetParentCell() != expectedCell) {
                return "UpdateParentCell didn't put the reference in the cell SelectCell gives for its place";
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            if (a_box.IsHazard() || player->IsHazard()) {
                return "IsHazard isn't null for a toolbox or the player";
            }
            return std::nullopt;
        }

        /**
         * GetCurrentCharge / SetCurrentCharge on the placed pistol: the base's full charge without ExtraCharge
         * (GetFormBaseCharge, tested), another value through the extra (ExtraDataList::GetCurrentCharge, tested), and
         * the extra gone again once the charge is the full one.
         */
        std::optional<std::string> checkCharge(Context& ctx, RE::TESObjectREFR& a_pistol)
        {
            if (!a_pistol.extraList) {
                return "the pistol has no extra data list";
            }
            const float full = RE::TESEnchantableForm::GetFormBaseCharge(a_pistol.data.objectReference, a_pistol.extraList.get());
            const bool hadExtra = hasExtra(a_pistol, RE::EXTRA_DATA_TYPE::kCharge);
            const float before = a_pistol.GetCurrentCharge();
            const float other = full + 7.0f;
            a_pistol.SetCurrentCharge(other);
            const bool madeExtra = hasExtra(a_pistol, RE::EXTRA_DATA_TYPE::kCharge);
            const float set = a_pistol.GetCurrentCharge();
            const float extraValue = a_pistol.extraList->GetCurrentCharge();
            a_pistol.SetCurrentCharge(full);
            const bool keptExtra = hasExtra(a_pistol, RE::EXTRA_DATA_TYPE::kCharge);
            const float after = a_pistol.GetCurrentCharge();
            ctx.note("charge",
                std::format("full {}, before {} (extra {}), set {} -> {} (extra {}, its value {}), back to full {} (extra {})",
                    full,
                    before,
                    hadExtra,
                    other,
                    set,
                    madeExtra,
                    extraValue,
                    after,
                    keptExtra));
            if (hadExtra || !common::fEqual(before, full)) {
                return "GetCurrentCharge without ExtraCharge isn't the base's full charge";
            }
            if (!madeExtra || !common::fEqual(set, other) || !common::fEqual(extraValue, other)) {
                return "SetCurrentCharge didn't put another charge in ExtraCharge, or GetCurrentCharge doesn't read it";
            }
            if (keptExtra || !common::fEqual(after, full)) {
                return "SetCurrentCharge(full charge) didn't remove ExtraCharge";
            }
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R8", "refs-members", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "TESObjectREFR on a placed toolbox and pistol: GetInventoryValue, ReplaceModel, UpdateParentCell, IsHazard, "
                           "GetCurrentCharge and SetCurrentCharge",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, placed.box);
                remove(ctx, placed.pistol);
                placed = {};
                return a_answer;
            };
            if (ctx.step() == 0) {
                placed.box = place(ctx, RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX), -60.0f);
                placed.pistol = place(ctx, RE::TESForm::GetFormByID<RE::TESBoundObject>(PISTOL), 60.0f);
                return placed.box && placed.pistol ? Step::next() : finish(Step::fail("the references weren't placed"));
            }
            if (!placed.box->Get3D() || !placed.pistol->Get3D()) {
                return ++placed.waited > 200 ? finish(Step::fail("no 3D after 200 frames")) : Step::next();
            }
            auto error = checkBox(ctx, *placed.box);
            error = error ? error : checkCharge(ctx, *placed.pistol);
            return finish(error ? Step::fail(*error) : Step::pass("inventory value, model, cell, hazard and charge members as expected"));
        });

    namespace
    {
        struct HazardState
        {
            RE::NiPointer<RE::TESObjectREFR> hazard;
            std::uint32_t waited = 0;
        };
    }

    REBENCH_PROBE("R8", "refs-hazard", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "TESObjectREFR::IsHazard on a placed hazard (the game's first BGSHazard): the reference itself, a Hazard by RTTI",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<HazardState>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, state.hazard);
                state = {};
                return a_answer;
            };
            if (ctx.step() == 0) {
                auto& hazards = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHazard>();
                if (hazards.empty()) {
                    return Step::fail("no hazard base form");
                }
                ctx.note("base", std::format("{:08X}", hazards[0]->GetFormID()));
                state.hazard = place(ctx, hazards[0], 0.0f);
                return state.hazard ? Step::next() : finish(Step::fail("the hazard wasn't placed"));
            }
            if (++state.waited < 5) {
                return Step::next();
            }
            auto* hazard = state.hazard->IsHazard();
            ctx.note("IsHazard", std::format("{} (the reference is a {})", hazard == state.hazard.get() ? "itself" : "not itself", className(state.hazard.get())));
            if (hazard != state.hazard.get() || className(state.hazard.get()) != "Hazard") {
                return finish(Step::fail("IsHazard isn't the reference for a placed hazard, or it isn't a Hazard"));
            }
            return finish(Step::pass("IsHazard gives the placed hazard back"));
        });

    namespace
    {
        /**
         * The first missile base form without an explosion, else any missile; null when the game has none.
         */
        RE::BGSProjectile* missileBase()
        {
            RE::BGSProjectile* found = nullptr;
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSProjectile>()) {
                if (base && (base->data.flags & 0x7F0000) == 0x010000) {
                    if (!base->data.explosionType) {
                        return base;
                    }
                    found = found ? found : base;
                }
            }
            return found;
        }

        /**
         * A missile far above the player, flying up, as S1's projectile probe launches them.
         */
        RE::ProjectileHandle launchMissile(RE::BGSProjectile* a_base)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            RE::ProjectileLaunchData data;
            data.origin = { player->data.location.x + 1500.0f, player->data.location.y, player->data.location.z + 3000.0f };
            data.projectileBase = a_base;
            data.shooter = player;
            data.fromWeapon.object = pistol;
            data.fromAmmo = pistol->weaponData.ammo;
            data.equipIndex.index = 0;
            data.xAngle = -std::numbers::pi_v<float> / 2.0f;
            data.parentCell = player->GetParentCell();
            data.useOrigin = true;
            return RE::Projectile::Launch(data);
        }
    }

    REBENCH_PROBE("R8", "refs-projectile", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "MissileProjectile::Initialize3D on a missile in flight (no impact: it does nothing) and IsHazard on it, "
                           "launched high above the player, then killed",
        },
        [](Context& ctx) -> Step {
            struct Shot
            {
                RE::ProjectileHandle handle;
                int launches = 0;
            };
            auto& shot = ctx.state<Shot>();
            if (ctx.step() == 0) {
                auto* base = missileBase();
                if (!base || !RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL)) {
                    return Step::fail("no missile base form or no 10mm pistol");
                }
                shot.handle = launchMissile(base);
                ++shot.launches;
                return Step::next();
            }
            auto projectile = shot.handle.get();
            if (!projectile) {
                if (shot.launches >= 10) {
                    return Step::fail("the missile never lived long enough");
                }
                shot.handle = launchMissile(missileBase());
                ++shot.launches;
                return Step::next();
            }
            if (!projectile->Get3D()) {
                return ctx.step() < 300 ? Step::next() : Step::fail("the missile has no 3D after 300 frames");
            }
            if (className(projectile.get()) != "MissileProjectile") {
                return Step::fail(std::format("the projectile is a {}", className(projectile.get())));
            }
            auto& missile = static_cast<RE::MissileProjectile&>(*projectile);
            const auto result = missile.impactResult.get();
            if (result != RE::ImpactResult::kNone) {
                projectile->Kill();
                return Step::fail(std::format("the missile hit something before the call (impact result {})", std::to_underlying(result)));
            }
            missile.Initialize3D();
            const bool alive = shot.handle.get() && !missile.IsDeleted();
            ctx.note("Initialize3D", std::format("impact result {} -> {}, alive {}", std::to_underlying(result), std::to_underlying(missile.impactResult.get()), alive));
            const bool hazard = missile.IsHazard() != nullptr;
            projectile->Kill();
            if (missile.impactResult.get() != result || !alive) {
                return Step::fail("Initialize3D changed a flying missile");
            }
            return hazard ? Step::fail("IsHazard isn't null for a missile") : Step::pass("Initialize3D left the flying missile alone");
        });
}

// ---- area quest
namespace re_bench::probe::r8_quest
{
    namespace
    {
        /**
         * The quest's alias with ID a_id, found by walking aliases; null when it has none.
         */
        const RE::BGSBaseAlias* aliasByID(const RE::TESQuest& a_quest, const std::uint32_t a_id)
        {
            for (const auto* alias : a_quest.aliases) {
                if (alias && alias->aliasID == a_id) {
                    return alias;
                }
            }
            return nullptr;
        }

        /**
         * Checks a fresh instance text against what the quest holds; an empty string when it reads right.
         */
        std::string checkCreated(const RE::TESQuest& a_quest, const RE::BGSQuestInstanceText& a_text, const std::uint32_t a_id)
        {
            if (a_text.id != a_id || a_text.journalStage != 0 || a_text.journalStageItem != 0) {
                return std::format("id {} stage {} item {}", a_text.id, a_text.journalStage, a_text.journalStageItem);
            }
            for (const auto& entry : a_text.stringData) {
                const auto* alias = aliasByID(a_quest, entry.aliasID);
                if (!alias || !alias->flags.all(RE::BGSBaseAlias::FLAGS::kStoreName)) {
                    return std::format("a name stored for alias {}, which isn't a kStoreName alias", entry.aliasID);
                }
            }
            for (const auto& entry : a_text.valueData) {
                bool known = false;
                if (a_quest.textGlobal) {
                    for (const auto* global : *a_quest.textGlobal) {
                        known = known || global == entry.global;
                    }
                }
                if (!known || !entry.global || !common::fEqual(entry.value, entry.global->GetValue())) {
                    return std::format("a value {} of a global {} the quest's textGlobal has", entry.value, known ? "that" : "no");
                }
            }
            return {};
        }

        /**
         * Every quest: GetInstanceData of each instance's id gives the first instance with that id, of an unused id null;
         * CreateInstanceData for an unused id; see the probe's comment.
         */
        Step instanceData(Context& ctx)
        {
            std::uint32_t quests = 0, instances = 0, created = 0, names = 0, values = 0;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest) {
                    continue;
                }
                ++quests;
                std::uint32_t unused = 0x40000000;
                for (const auto* instance : quest->instanceData) {
                    if (!instance) {
                        continue;
                    }
                    ++instances;
                    unused = (std::max)(unused, instance->id + 1);
                    const RE::BGSQuestInstanceText* first = nullptr;
                    for (const auto* other : quest->instanceData) {
                        if (!first && other && other->id == instance->id) {
                            first = other;
                        }
                    }
                    if (quest->GetInstanceData(instance->id) != first) {
                        return Step::fail(std::format("{:08X}: GetInstanceData({}) isn't the instance with that id", quest->GetFormID(), instance->id));
                    }
                }
                if (quest->GetInstanceData(unused)) {
                    return Step::fail(std::format("{:08X}: GetInstanceData({}) found an instance no entry has", quest->GetFormID(), unused));
                }

                // CreateInstanceData makes one when the quest has a kStoreName alias, a text global or a journal entry.
                bool storesName = false, hasGlobal = false;
                for (const auto* alias : quest->aliases) {
                    storesName = storesName || (alias && alias->flags.all(RE::BGSBaseAlias::FLAGS::kStoreName));
                }
                if (quest->textGlobal) {
                    for (const auto* global : *quest->textGlobal) {
                        hasGlobal = hasGlobal || global != nullptr;
                    }
                }
                const bool expected = storesName || hasGlobal || quest->HasJournalEntry();
                auto* text = RE::BGSQuestInstanceText::CreateInstanceData(quest, unused);
                if ((text != nullptr) != expected) {
                    return Step::fail(std::format("{:08X}: CreateInstanceData gave {} for a quest with name alias {}, global {}, journal {}",
                        quest->GetFormID(),
                        text ? "an instance" : "null",
                        storesName,
                        hasGlobal,
                        quest->HasJournalEntry()));
                }
                if (!text) {
                    continue;
                }
                const auto problem = checkCreated(*quest, *text, unused);
                ++created;
                names += text->stringData.size();
                values += text->valueData.size();
                std::destroy_at(text);
                RE::free(text);
                if (!problem.empty()) {
                    return Step::fail(std::format("{:08X}: CreateInstanceData: {}", quest->GetFormID(), problem));
                }
            }
            ctx.note("instances", std::format("{} quests, {} instances found by id; {} created with {} names and {} values", quests, instances, created, names, values));
            if (instances == 0 || created == 0) {
                return Step::fail("no quest instance or no created instance text to check");
            }
            return Step::pass(std::format("instance data of {} quests reads right", quests));
        }
    }

    // Every quest: GetInstanceData of each instanceData entry's id gives the first entry with that id (walked by the
    // probe), and null for an id none has. CreateInstanceData for that unused id gives an instance exactly when the quest
    // has a kStoreName alias, a text global or a journal entry (TESQuest::HasJournalEntry, tested), with the id, no journal
    // stage, names only for kStoreName aliases and values only of the quest's text globals at their value now. The probe
    // frees what it made.
    REBENCH_PROBE("R8", "quest-instance-data", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 20,
            .description = "TESQuest::GetInstanceData; BGSQuestInstanceText::CreateInstanceData",
        },
        [](Context& ctx) {
            return instanceData(ctx);
        });
}

// ---- area scene
namespace re_bench::probe::r8_scene
{
    namespace
    {
        constexpr auto LOOP_SOUND = "UIPipBoyHumLP";
        constexpr std::uint16_t QUIET = 6000;
        constexpr std::uint16_t FADE_MS = 200;
        constexpr std::uint64_t DELAY_MS = 700;
        constexpr std::uint32_t WAIT_FRAMES = 90;
        constexpr std::uint16_t UNTOUCHED = 0xBEEF;

        /**
         * A sound handle that stops and gives back its sound when the probe ends, however it ends.
         */
        using Sound = std::shared_ptr<RE::BSSoundHandle>;

        Sound makeSound()
        {
            return Sound(new RE::BSSoundHandle(), [](RE::BSSoundHandle* a_handle) {
                a_handle->Stop();
                a_handle->Release();
                delete a_handle;
            });
        }

        /**
         * The value a BSTHashMap<std::uint32_t, pointer> of the audio manager holds for a sound ID, 0 without one. The
         * audio thread changes these maps without a lock, so this reads their memory guarded instead of through the map.
         */
        template <class Map>
        std::uintptr_t findBySound(const Map& a_map, const std::uint32_t a_soundID)
        {
            static_assert(sizeof(Map) == 0x30);

            struct Entry
            {
                std::uint32_t key;
                std::uintptr_t value;
                std::uintptr_t next;
            };

            static_assert(sizeof(Entry) == 0x18);
            const auto base = reinterpret_cast<std::uintptr_t>(&a_map);
            const auto capacity = REL::guarded_read<std::uint32_t>(base + 0x0C).value_or(0);
            const auto entries = REL::guarded_read<std::uintptr_t>(base + 0x28).value_or(0);
            if (!entries || capacity > 0x10000) {
                return 0;
            }
            for (std::uint32_t i = 0; i < capacity; ++i) {
                const auto entry = REL::guarded_read<Entry>(entries + i * sizeof(Entry));
                if (entry && entry->next && entry->key == a_soundID) {
                    return entry->value;
                }
            }
            return 0;
        }

        struct AudioState
        {
            enum class Phase
            {
                Start,
                FadedIn,
                Paused,
                Resumed,
                Follows,
                LetGo,
                Stopped,
                Delayed
            };

            Phase phase{ Phase::Start };
            std::uint32_t since{ 0 };
            Sound sound = makeSound();
            Sound later = makeSound();
            const RE::NiAVObject* node{ nullptr };
            std::chrono::steady_clock::time_point start;
        };
    }

    // FadeInPlay starts the sound (IsPlaying), Pause pauses it (IsPaused), UnPause (tested) resumes it; SetObjectToFollow
    // puts the player's 3D in the manager's map of moving sounds and ClearFollowedObject (tested) takes it out;
    // CategoryAttenOverride on the sound's BSGameSound leaves its output alone when it returns false (the value is noted);
    // PlayAfter(700) on a second handle starts it between half a second and three seconds later, by the bench's clock.
    REBENCH_PROBE("R8", "scene-audio", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "BSAudioManager::FadeInPlay, Pause, SetObjectToFollow, CategoryAttenOverride, PlayAfter by a sound ID, seen through the "
                           "handle's IsPlaying / IsPaused, the manager's movingRefrMap and the bench's clock",
        },
        [](Context& ctx) -> Step {
            using Phase = AudioState::Phase;
            auto& state = ctx.state<AudioState>();
            auto* manager = RE::BSAudioManager::GetSingleton();
            auto& handle = *state.sound;
            const auto wait = [&](const char* a_what) -> Step {
                if (++state.since > WAIT_FRAMES) {
                    return Step::fail(std::format("{} didn't happen within {} frames", a_what, WAIT_FRAMES));
                }
                return Step::next();
            };
            const auto go = [&](const Phase a_phase) -> Step {
                state.phase = a_phase;
                state.since = 0;
                return Step::next();
            };
            switch (state.phase) {
            case Phase::Start:
                if (!manager || !manager->GetSoundHandle(handle, RE::BGSAudio::GetSoundDescriptor(LOOP_SOUND), 0.0f, 0x10) || !handle.SetStaticAttenuation(QUIET)) {
                    return Step::fail("no sound handle");
                }
                if (handle.IsPlaying()) {
                    return Step::fail("the new handle plays already");
                }
                manager->FadeInPlay(handle.soundID, FADE_MS);
                return go(Phase::FadedIn);
            case Phase::FadedIn:
                if (!handle.IsPlaying()) {
                    return wait("FadeInPlay");
                }
                ctx.note("FadeInPlay", std::format("playing after {} frames", state.since));
                manager->Pause(handle.soundID);
                return go(Phase::Paused);
            case Phase::Paused:
                if (!handle.IsPaused()) {
                    return wait("Pause");
                }
                ctx.note("Pause", std::format("paused after {} frames", state.since));
                manager->UnPause(handle.soundID);
                return go(Phase::Resumed);
            case Phase::Resumed:
                if (handle.IsPaused() || !handle.IsPlaying()) {
                    return wait("UnPause");
                }
                state.node = RE::PlayerCharacter::GetSingleton()->Get3D();
                if (!state.node) {
                    return Step::fail("the player has no 3D");
                }
                manager->SetObjectToFollow(handle.soundID, state.node);
                return go(Phase::Follows);
            case Phase::Follows: {
                if (findBySound(manager->movingRefrMap, handle.soundID) != reinterpret_cast<std::uintptr_t>(state.node)) {
                    return wait("SetObjectToFollow");
                }
                ctx.note("SetObjectToFollow", std::format("in movingRefrMap after {} frames", state.since));
                const auto gameSound = findBySound(manager->soundMap, handle.soundID);
                if (!gameSound) {
                    return Step::fail("the manager's sound map has no game sound for the handle");
                }
                std::uint16_t attenuation = UNTOUCHED;
                const bool crossfade = manager->CategoryAttenOverride(*reinterpret_cast<RE::BSGameSound*>(gameSound), attenuation);
                if (!crossfade && attenuation != UNTOUCHED) {
                    return Step::fail(std::format("CategoryAttenOverride returned false and wrote {}", attenuation));
                }
                ctx.note("CategoryAttenOverride", crossfade ? std::format("crossfading at {}", attenuation) : "no crossfade");
                handle.ClearFollowedObject();
                return go(Phase::LetGo);
            }
            case Phase::LetGo:
                if (findBySound(manager->movingRefrMap, handle.soundID) != 0) {
                    return wait("ClearFollowedObject");
                }
                handle.Stop();
                return go(Phase::Stopped);
            case Phase::Stopped: {
                if (handle.IsPlaying()) {
                    return wait("the handle's Stop");
                }
                auto& later = *state.later;
                if (!manager->GetSoundHandle(later, RE::BGSAudio::GetSoundDescriptor(LOOP_SOUND), 0.0f, 0x10) || !later.SetStaticAttenuation(QUIET)) {
                    return Step::fail("no second sound handle");
                }
                state.start = std::chrono::steady_clock::now();
                manager->PlayAfter(later.soundID, DELAY_MS);
                return go(Phase::Delayed);
            }
            case Phase::Delayed: {
                const auto passed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - state.start).count();
                if (!state.later->IsPlaying()) {
                    return passed < 3000 ? Step::next() : Step::fail("PlayAfter: not playing after three seconds");
                }
                ctx.note("PlayAfter", std::format("playing after {} ms", passed));
                return passed >= 500 ? Step::pass() : Step::fail(std::format("PlayAfter: playing after {} ms, before its time", passed));
            }
            }
            return Step::fail("no phase");
        });
}

// ---- area misc
namespace re_bench::probe::r8_misc
{
    namespace
    {
        constexpr std::uint16_t NO_TRIANGLE = 0xFFFF;

        // BSPathingStreamWrite's slots the writers use (read off their bodies on og, ng, ae and VR)
        constexpr std::uint32_t SLOT_FLOAT = 0x01;
        constexpr std::uint32_t SLOT_U32 = 0x04;
        constexpr std::uint32_t SLOT_VERSION = 0x05;
        constexpr std::uint32_t SLOT_U16 = 0x06;
        constexpr std::uint32_t SLOT_U8 = 0x08;
        constexpr std::uint32_t SLOT_FORM_ID = 0x0B;
        constexpr std::uint32_t STREAM_SLOTS = 0x11;

        /**
         * One call the engine made on the recording stream: the slot, its integer argument (rdx) and, for the float
         * slot, its float argument (xmm1).
         */
        struct Record
        {
            std::uint32_t slot;
            std::uint64_t value;
            float number;
        };

        /**
         * A BSPathingStreamWrite of the probe's own: its vtable's every slot appends a Record to `log` and writes nothing.
         */
        struct Recorder
        {
            void* const* vtable;
            std::vector<Record>* log;
        };

        template <std::uint32_t S>
        void recordInt(Recorder* a_self, std::uint64_t a_value)
        {
            a_self->log->push_back({ S, a_value, 0.0F });
        }

        void recordFloat(Recorder* a_self, float a_value)
        {
            a_self->log->push_back({ SLOT_FLOAT, 0, a_value });
        }

        template <std::size_t... I>
        std::array<void*, STREAM_SLOTS> makeTable(std::index_sequence<I...>)
        {
            return { (I == SLOT_FLOAT ? reinterpret_cast<void*>(&recordFloat) : reinterpret_cast<void*>(&recordInt<static_cast<std::uint32_t>(I)>))... };
        }

        const std::array<void*, STREAM_SLOTS>& recorderTable()
        {
            static const auto table = makeTable(std::make_index_sequence<STREAM_SLOTS>{});
            return table;
        }

        /**
         * Runs a_write against a fresh recording stream and gives what it recorded.
         */
        template <class F>
        std::vector<Record> recordWrite(F&& a_write)
        {
            std::vector<Record> log;
            Recorder recorder{ recorderTable().data(), &log };
            a_write(*reinterpret_cast<RE::BSPathingStreamWrite*>(&recorder));
            return log;
        }

        Record intRecord(const std::uint32_t a_slot, const std::uint64_t a_value)
        {
            return { a_slot, a_value, 0.0F };
        }

        Record floatRecord(const float a_value)
        {
            return { SLOT_FLOAT, 0, a_value };
        }

        /**
         * Whether a_got equals a_want: the same slot, the float for the float slot, and the integer cut to the slot's
         * width otherwise (u8, u16 or u32).
         */
        bool sameRecord(const Record& a_got, const Record& a_want)
        {
            if (a_got.slot != a_want.slot) {
                return false;
            }
            switch (a_want.slot) {
            case SLOT_FLOAT:
                return common::fEqual(a_got.number, a_want.number, 0.0001F);
            case SLOT_U8:
                return (a_got.value & 0xFF) == (a_want.value & 0xFF);
            case SLOT_U16:
                return (a_got.value & 0xFFFF) == (a_want.value & 0xFFFF);
            default:
                return (a_got.value & 0xFFFFFFFF) == (a_want.value & 0xFFFFFFFF);
            }
        }

        std::string describe(const std::vector<Record>& a_records)
        {
            std::string text;
            for (const auto& record : a_records) {
                text += record.slot == SLOT_FLOAT ? std::format("[{:X}:{}]", record.slot, record.number) : std::format("[{:X}:{}]", record.slot, record.value);
            }
            return text;
        }

        /**
         * a_got against a_want record by record; an error naming a_what when they differ.
         */
        std::string compare(const char* a_what, const std::vector<Record>& a_got, const std::vector<Record>& a_want)
        {
            bool same = a_got.size() == a_want.size();
            for (std::size_t i = 0; same && i < a_got.size(); ++i) {
                same = sameRecord(a_got[i], a_want[i]);
            }
            return same ? "" : std::format("{} wrote {}, expected {}", a_what, describe(a_got), describe(a_want));
        }

        void addVertex(std::vector<Record>& a_out, const RE::BSNavmeshVertex& a_vertex)
        {
            a_out.push_back(floatRecord(a_vertex.location.x));
            a_out.push_back(floatRecord(a_vertex.location.y));
            a_out.push_back(floatRecord(a_vertex.location.z));
        }

        void addTriangle(std::vector<Record>& a_out, const RE::BSNavmeshTriangle& a_triangle)
        {
            for (const auto vertex : a_triangle.vertices) {
                a_out.push_back(intRecord(SLOT_U16, vertex));
            }
            for (const auto triangle : a_triangle.triangles) {
                a_out.push_back(intRecord(SLOT_U16, triangle));
            }
            a_out.push_back(floatRecord(a_triangle.height));
            a_out.push_back(intRecord(SLOT_U8, static_cast<std::uint8_t>(a_triangle.traversalFlags)));
            a_out.push_back(intRecord(SLOT_U32, a_triangle.triangleFlags));
        }

        void addExtraInfo(std::vector<Record>& a_out, const RE::BSNavmeshEdgeExtraInfo& a_info)
        {
            a_out.push_back(intRecord(SLOT_U32, static_cast<std::uint32_t>(a_info.type.underlying())));
            a_out.push_back(intRecord(SLOT_FORM_ID, a_info.portal.otherMeshID));
            a_out.push_back(intRecord(SLOT_U16, a_info.portal.triangle));
            a_out.push_back(intRecord(SLOT_U8, static_cast<std::uint8_t>(a_info.portal.edgeIndex)));
        }

        /**
         * The element writers on elements of the probe's own: each writes its fields in the order and through the
         * slots their bodies show.
         */
        std::string checkElementWriters()
        {
            RE::BSNavmeshVertex vertex{ RE::NiPoint3{ 1.5F, -2.25F, 300.125F } };
            std::vector<Record> want;
            addVertex(want, vertex);
            if (auto wrong = compare("BSNavmeshVertex::Write",
                    recordWrite([&](auto& a_stream) {
                        vertex.Write(a_stream);
                    }),
                    want);
                !wrong.empty()) {
                return wrong;
            }

            RE::BSNavmeshTriangle triangle{};
            triangle.vertices[0] = 3;
            triangle.vertices[1] = 9;
            triangle.vertices[2] = 27;
            triangle.triangles[0] = 4;
            triangle.triangles[1] = NO_TRIANGLE;
            triangle.triangles[2] = 81;
            triangle.height = 12.5F;
            triangle.triangleFlags = 0x00012345;
            triangle.traversalFlags = 0x21;
            want.clear();
            addTriangle(want, triangle);
            if (auto wrong = compare("BSNavmeshTriangle::Write",
                    recordWrite([&](auto& a_stream) {
                        triangle.Write(a_stream);
                    }),
                    want);
                !wrong.empty()) {
                return wrong;
            }

            RE::BSNavmeshEdgeExtraInfo info{};
            info.type = static_cast<RE::EDGE_EXTRA_INFO_TYPE>(1);
            info.portal.otherMeshID = 0x0001F00D;
            info.portal.triangle = 77;
            info.portal.edgeIndex = 2;
            want.clear();
            addExtraInfo(want, info);
            if (auto wrong = compare("BSNavmeshEdgeExtraInfo::Write",
                    recordWrite([&](auto& a_stream) {
                        info.Write(a_stream);
                    }),
                    want);
                !wrong.empty()) {
                return wrong;
            }

            RE::BSNavmeshCoverEdge cover{};
            cover.vertexArray[0] = 5;
            cover.vertexArray[1] = 6;
            cover.data = 0x0A0B0C0D;
            want = { intRecord(SLOT_U16, 5), intRecord(SLOT_U16, 6), intRecord(SLOT_U32, 0x0A0B0C0D) };
            if (auto wrong = compare("BSNavmeshCoverEdge::Write",
                    recordWrite([&](auto& a_stream) {
                        cover.Write(a_stream);
                    }),
                    want);
                !wrong.empty()) {
                return wrong;
            }

            RE::BSNavmeshWaypoint waypoint{};
            waypoint.position = RE::NiPoint3{ -7.0F, 8.5F, 0.25F };
            waypoint.triangleIndex = 314;
            waypoint.flags = 0x80000001;
            want = { floatRecord(-7.0F), floatRecord(8.5F), floatRecord(0.25F), intRecord(SLOT_U16, 314), intRecord(SLOT_U32, 0x80000001) };
            if (auto wrong = compare("BSNavmeshWaypoint::Write",
                    recordWrite([&](auto& a_stream) {
                        waypoint.Write(a_stream);
                    }),
                    want);
                !wrong.empty()) {
                return wrong;
            }

            RE::BSNavmeshTriangleDoorPortal portal{};
            portal.owningTriangleIndex = 1234;
            want = { intRecord(SLOT_U16, 1234), intRecord(SLOT_U32, 0) };
            return compare("BSNavmeshTriangleDoorPortal::Write (no door)",
                recordWrite([&](auto& a_stream) {
                    portal.Write(a_stream);
                }),
                want);
        }

        /**
         * QValid of locations of the probe's own: false with no cell and flags 0, true once flags has bit 1.
         */
        std::string checkQValidAlone()
        {
            RE::BSPathingLocation location;
            if (location.QValid()) {
                return "QValid is true for a location with no cell and no flags";
            }
            location.flags = 0x2;
            if (!location.QValid()) {
                return "QValid is false for a location whose flags have bit 1";
            }
            return "";
        }

        /**
         * The navmesh and triangle under the player through BSPathing's default filter, the location set up with the
         * player's pathing cell (BuildRequest's goal for the player's own position, as R7's navmesh probes take it).
         */
        std::string resolveAtPlayer(RE::BSPathingLocation& a_location, RE::BSNavmesh*& a_navmesh)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const RE::NiPoint3 position = player.data.location;
            auto request = RE::PathingRequest::Create();
            RE::BSTSmartPointer<RE::BSPathingRequest> asBase{ request };
            player.BuildRequest(asBase, position, player.GetParentCell(), nullptr, 50.0f, nullptr, false);
            const RE::BSTSmartPointer<RE::BSPathingCell> cell = request->goal.location.cell;
            if (!cell) {
                return "BuildRequest gave the player's own position no pathing cell";
            }
            a_location.SetLocationAndCell(position, cell);
            if (!a_location.ResolveNavMeshInfo()) {
                return "no navmesh under the player: run it in an exterior (coc SanctuaryExt)";
            }
            a_navmesh = a_location.GetNavMesh();
            if (!a_navmesh || a_location.triangle == NO_TRIANGLE || a_location.triangle >= a_navmesh->triangles.size()) {
                return "ResolveNavMeshInfo is true without a loaded navmesh and a triangle";
            }
            return "";
        }

        /**
         * Where a_want starts in a_got, or npos.
         */
        std::size_t findRun(const std::vector<Record>& a_got, const std::vector<Record>& a_want, const std::size_t a_from)
        {
            if (a_want.empty() || a_got.size() < a_want.size()) {
                return std::string::npos;
            }
            for (std::size_t start = a_from; start + a_want.size() <= a_got.size(); ++start) {
                std::size_t i = 0;
                while (i < a_want.size() && sameRecord(a_got[start + i], a_want[i])) {
                    ++i;
                }
                if (i == a_want.size()) {
                    return start;
                }
            }
            return std::string::npos;
        }

        /**
         * BSNavmesh::Write of the navmesh under the player: the version first, then (after the parent cell) its
         * vertices, triangles and extra edge infos, each array's count first, then the door portals' count.
         */
        std::string checkNavmeshWrite(Context& ctx, const RE::BSNavmesh& a_navmesh)
        {
            const auto log = recordWrite([&](auto& a_stream) {
                a_navmesh.Write(a_stream);
            });
            ctx.note("navmesh write calls", std::to_string(log.size()));
            if (log.empty() || log[0].slot != SLOT_VERSION) {
                return std::format("BSNavmesh::Write didn't start with the version slot: {}",
                    describe(std::vector<Record>(log.begin(), log.begin() + std::min<std::size_t>(log.size(), 4))));
            }
            ctx.note("version", std::to_string(log[0].value & 0xFFFFFFFF));
            std::vector<Record> want{ intRecord(SLOT_U32, a_navmesh.vertices.size()) };
            for (const auto& vertex : a_navmesh.vertices) {
                addVertex(want, vertex);
            }
            want.push_back(intRecord(SLOT_U32, a_navmesh.triangles.size()));
            for (const auto& triangle : a_navmesh.triangles) {
                addTriangle(want, triangle);
            }
            want.push_back(intRecord(SLOT_U32, a_navmesh.extraEdgeInfo.size()));
            for (const auto& info : a_navmesh.extraEdgeInfo) {
                addExtraInfo(want, info);
            }
            want.push_back(intRecord(SLOT_U32, a_navmesh.doorPortals.size()));
            const auto at = findRun(log, want, 1);
            if (at == std::string::npos) {
                return std::format("BSNavmesh::Write doesn't write the {} vertices, {} triangles and {} extra infos as their writers do",
                    a_navmesh.vertices.size(),
                    a_navmesh.triangles.size(),
                    a_navmesh.extraEdgeInfo.size());
            }
            ctx.note("arrays start at call", std::to_string(at));
            return "";
        }

        /**
         * QValid against the cell's own QValid (BSPathingCell slot 08); PrintDebugText's triangle and position.
         */
        std::string checkLocationText(Context& ctx, const RE::BSPathingLocation& a_location)
        {
            const bool cellValid = a_location.cell && a_location.cell->QValid();
            const bool expected = (a_location.flags & 0x2) != 0 || cellValid;
            if (a_location.QValid() != expected) {
                return std::format("QValid is {}, flags {:#x} and the cell's QValid {}", a_location.QValid(), a_location.flags, cellValid);
            }
            ctx.note("QValid", a_location.QValid() ? "true" : "false");

            std::array<char, 260> buffer{};
            a_location.PrintDebugText(buffer.data(), static_cast<std::int32_t>(buffer.size()));
            const std::string text = buffer.data();
            ctx.note("PrintDebugText", text);
            const auto& at = a_location.location;
            const auto tail = std::format(", Tri {}, {:.2f} {:.2f} {:.2f}", a_location.triangle, at.x, at.y, at.z);
            if (text.size() != 8 + tail.size() || !text.ends_with(tail) || text.find_first_not_of("0123456789abcdef") < 8) {
                return std::format("PrintDebugText gave \"{}\", expected 8 hex digits then \"{}\"", text, tail);
            }
            return "";
        }

        std::string checkLive(Context& ctx)
        {
            RE::BSPathingLocation location;
            RE::BSNavmesh* navmesh = nullptr;
            if (auto error = resolveAtPlayer(location, navmesh); !error.empty()) {
                return error;
            }
            if (auto wrong = checkLocationText(ctx, location); !wrong.empty()) {
                return wrong;
            }
            return checkNavmeshWrite(ctx, *navmesh);
        }

        using Value = RE::Scaleform::GFx::Value;

        /**
         * The movie of the topmost menu that has one, or null.
         */
        RE::Scaleform::GFx::Movie* anyMovie()
        {
            auto* ui = RE::UI::GetSingleton();
            for (auto i = ui->menuStack.size(); i > 0; --i) {
                if (auto* menu = ui->menuStack[i - 1].get(); menu && menu->uiMovie) {
                    return menu->uiMovie.get();
                }
            }
            return nullptr;
        }

        /**
         * GetElement on an array of the probe's own against Value::GetElement, past its end, and on a plain object
         * against the member named by the index.
         */
        std::string checkGetElement(Context& ctx)
        {
            auto* movie = anyMovie();
            if (!movie) {
                return "no open menu has a movie";
            }
            Value array;
            movie->CreateArray(&array);
            if (!array.IsArray()) {
                return "CreateArray gave no array";
            }
            array.PushBack(Value(static_cast<std::int32_t>(7)));
            array.PushBack(Value("second"));
            const RE::BSGFxObject asArray(array);
            for (std::uint32_t i = 0; i < 2; ++i) {
                Value direct;
                array.GetElement(i, &direct);
                const auto got = asArray.GetElement(i);
                if (got.GetType() != direct.GetType()) {
                    return std::format("GetElement({}) has type {}, Value::GetElement {}", i, std::to_underlying(got.GetType()), std::to_underlying(direct.GetType()));
                }
            }
            if (const auto first = asArray.GetElement(0); !first.IsInt() || first.GetInt() != 7) {
                return "GetElement(0) of [7, \"second\"] isn't the Int 7";
            }
            if (const auto second = asArray.GetElement(1); !second.IsString() || std::string_view(second.GetString()) != "second") {
                return "GetElement(1) of [7, \"second\"] isn't the string \"second\"";
            }
            if (const auto past = asArray.GetElement(5); !past.IsUndefined()) {
                return std::format("GetElement(5) of a 2-element array has type {}", std::to_underlying(past.GetType()));
            }

            Value plain;
            movie->CreateObject(&plain);
            if (!plain.IsObject()) {
                return "CreateObject gave no object";
            }
            plain.SetMember("3", Value(static_cast<std::int32_t>(42)));
            const RE::BSGFxObject asObject(plain);
            if (const auto three = asObject.GetElement(3); !three.IsInt() || three.GetInt() != 42) {
                ctx.note("object element 3 type", std::to_string(std::to_underlying(three.GetType())));
                return "GetElement(3) of an object isn't its member \"3\" (the Int 42)";
            }
            return "";
        }
    }

    REBENCH_PROBE("R8", "misc-navmesh-writers", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "The navmesh element writers (vertex, triangle, extra edge info, cover edge, waypoint, door portal without a door) on elements of "
                           "the probe's own, through a stream that records each call; QValid of locations of its own",
        },
        [](Context&) -> Step {
            if (auto wrong = checkElementWriters(); !wrong.empty()) {
                return Step::fail(wrong);
            }
            const auto wrong = checkQValidAlone();
            return wrong.empty() ? Step::pass("each writer writes its fields in order through the expected slots") : Step::fail(wrong);
        });

    REBENCH_PROBE("R8", "misc-navmesh-live", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 10,
            .description = "The navmesh under the player written to a recording stream: version first, then its vertices, triangles and extra edge "
                           "infos as their writers write them; a pathing location there: QValid against its cell's, PrintDebugText's text",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkLive(ctx);
            return wrong.empty() ? Step::pass("the navmesh's write and the location's checks agree") : Step::fail(wrong);
        });

    REBENCH_PROBE("R8", "misc-gfx-element", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BSGFxObject::GetElement on an array of the probe's own (against Value::GetElement, past the end) and on a plain object (its member named by the index)",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkGetElement(ctx);
            return wrong.empty() ? Step::pass("GetElement agrees with the values") : Step::fail(wrong);
        });
}

// ---- fixes
namespace re_bench::probe::r8_fixes
{
    namespace
    {
        /**
         * Interface3D::Renderer's layout through what its constructor names: the renderer's own name against
         * FlatScreenModel's, and each camera and scene root by its RTTI class and node name. VR has a fourth camera.
         */
        std::string checkRenderer(Context& ctx)
        {
            const auto* flatScreen = RE::FlatScreenModel::GetSingleton();
            if (!flatScreen || flatScreen->customRendererName.empty()) {
                return "FlatScreenModel names no renderer";
            }
            const auto* renderer = RE::Interface3D::Renderer::GetByName(flatScreen->customRendererName);
            if (!renderer) {
                return std::format("no renderer named {}", flatScreen->customRendererName.c_str());
            }
            ctx.note("renderer", flatScreen->customRendererName.c_str());
            if (renderer->name != flatScreen->customRendererName) {
                return std::format("Renderer::name reads '{}', not '{}'", renderer->name.c_str(), flatScreen->customRendererName.c_str());
            }
            const std::tuple<std::string_view, const RE::NiAVObject*, std::string_view, std::string_view> nodes[]{
                { "pipboyAspect", renderer->pipboyAspect.get(), "NiCamera", "UI Camera (Pipboy)" },
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
                { "worldSpaceUICamera", renderer->worldSpaceUICamera.get(), "NiCamera", "UI Camera (World Space UI)" },
#endif
                { "nativeAspect", renderer->nativeAspect.get(), "NiCamera", "UI Camera (Native)" },
                { "nativeAspectLongRange", renderer->nativeAspectLongRange.get(), "NiCamera", "UI Camera (Native/Far)" },
                { "screenSSN", renderer->screenSSN.get(), "ShadowSceneNode", "Interface3D Root" },
                { "offscreenSSN", renderer->offscreenSSN.get(), "ShadowSceneNode", "Interface3D Root Offscreen" },
            };
            for (const auto& [field, node, cls, name] : nodes) {
                const auto rtti = node ? re::rttiName(node) : std::nullopt;
                if (!rtti || rtti->name.find(cls) == std::string::npos) {
                    return std::format("Renderer::{} isn't a {} ({})", field, cls, rtti ? rtti->name : "no RTTI");
                }
                if (std::string_view(node->name.c_str()) != name) {
                    return std::format("Renderer::{} is named '{}', not '{}'", field, node->name.c_str(), name);
                }
            }
            if (const auto rtti = renderer->accum ? re::rttiName(renderer->accum.get()) : std::nullopt; !rtti || rtti->name.find("Accumulator") == std::string::npos) {
                return std::format("Renderer::accum isn't an accumulator ({})", rtti ? rtti->name : "null");
            }
            ctx.note("depth", std::to_string(std::to_underlying(renderer->depth.get())));
            return "";
        }
    }

    REBENCH_PROBE("R8", "renderer-layout", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "Interface3D::Renderer's members on each runtime: FlatScreenModel's renderer has its own name, its cameras and scene roots "
                           "are NiCamera / ShadowSceneNode with the names its constructor gives them",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkRenderer(ctx);
            return wrong.empty() ? Step::pass("the renderer's name, cameras and roots are where the layout puts them") : Step::fail(wrong);
        });

    REBENCH_PROBE("R8", "rtti-combat-disable-action", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 1,
            .description = "RTTI::CombatDisableActionController is the type descriptor of that class: its decorated name, read from the descriptor",
        },
        [](Context&) -> Step {
            // a TypeDescriptor: vftable pointer, spare, then the decorated name
            const auto* name = reinterpret_cast<const char*>(RE::RTTI::CombatDisableActionController.address() + 0x10);
            constexpr std::string_view expected = ".?AVCombatDisableActionController@@";
            return std::string_view(name, expected.size()) == expected ? Step::pass("the descriptor names CombatDisableActionController")
                                                                       : Step::fail(std::format("the descriptor names {}", std::string_view(name, expected.size())));
        });
}

// ---- area held: ExtraAttachRefChildren's list of children, hknpBSMouseSpringAction's bases
namespace re_bench::probe::r8_held
{
    namespace
    {
        // MSVC's TypeDescriptor: the type_info vtable pointer, a spare pointer, then the decorated name
        constexpr std::uintptr_t TYPE_DESCRIPTOR_NAME_OFFSET = 0x10;
        constexpr std::uint32_t BODY = 0x1234;
        constexpr std::uint32_t OTHER_BODY = 0x4321;
        constexpr std::uint32_t INVALID_BODY = 0x7FFF'FFFF;

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        /**
         * The bases an object's RTTI class hierarchy names after the class itself, as "Name@offset", read from its vtable's
         * complete object locator with guarded reads; empty when anything on the way is unreadable.
         */
        std::vector<std::string> rttiBases(const void* a_object)
        {
            std::vector<std::string> bases;
            const auto vtable = REL::guarded_read<std::uintptr_t>(a_object);
            const auto colAddress = vtable ? REL::guarded_read<std::uintptr_t>(*vtable - sizeof(std::uintptr_t)) : std::nullopt;
            const auto col = colAddress ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*colAddress) : std::nullopt;
            if (!col) {
                return bases;
            }
            const auto image = REL::Module::get().base();
            const auto hierarchy = REL::guarded_read<RE::RTTI::ClassHierarchyDescriptor>(image + col->classDescriptor.offset());
            if (!hierarchy) {
                return bases;
            }
            for (std::uint32_t i = 1; i < hierarchy->numBaseClasses; ++i) {
                const auto descriptorRva = REL::guarded_read<std::uint32_t>(image + hierarchy->baseClassArray.offset() + i * sizeof(std::uint32_t));
                const auto descriptor = descriptorRva ? REL::guarded_read<RE::RTTI::BaseClassDescriptor>(image + *descriptorRva) : std::nullopt;
                if (!descriptor) {
                    return {};
                }
                std::string decorated;
                const auto name = image + descriptor->typeDescriptor.offset() + TYPE_DESCRIPTOR_NAME_OFFSET;
                for (std::size_t c = 0; c < 256; ++c) {
                    const auto ch = REL::guarded_read<char>(name + c);
                    if (!ch || *ch == '\0') {
                        break;
                    }
                    decorated += *ch;
                }
                bases.push_back(std::format("{}@{}", re::demangleTypeName(decorated), descriptor->pmd.mDisp));
            }
            return bases;
        }

        /**
         * AddAttachRefChild of the player, another reference and the player again on a fresh list: the engine's
         * GetAttachRefChildren gives the extra's `children`, which CL's BSSimpleList walks as newest first, no duplicate.
         */
        std::string checkChildren(Context& ctx, RE::ExtraDataList& a_list)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto playerHandle = player->GetHandle();
            RE::ObjectRefHandle other;
            if (auto* cell = player->GetParentCell()) {
                for (const auto& reference : cell->references) {
                    if (reference && reference.get() != player) {
                        other = reference->GetHandle();
                        if (other) {
                            break;
                        }
                    }
                }
            }
            if (!playerHandle || !other) {
                return "no handle for the player or for another reference in the player's cell";
            }
            if (a_list.GetAttachRefChildren()) {
                return "GetAttachRefChildren isn't null without the extra";
            }
            a_list.AddAttachRefChild(playerHandle);
            a_list.AddAttachRefChild(other);
            a_list.AddAttachRefChild(playerHandle);
            auto* extra = a_list.GetByType<RE::ExtraAttachRefChildren>();
            if (className(extra) != "ExtraAttachRefChildren") {
                return "AddAttachRefChild leaves no ExtraAttachRefChildren";
            }
            auto* children = a_list.GetAttachRefChildren();
            if (children != &extra->children) {
                return std::format("GetAttachRefChildren gives {}, the extra's children are at {}", static_cast<const void*>(children), static_cast<const void*>(&extra->children));
            }
            std::vector<RE::ObjectRefHandle> seen;
            for (const auto& child : *children) {
                seen.push_back(child);
            }
            ctx.note("children",
                std::format("{} handles, first {:X}, other {:X}, player {:X}",
                    seen.size(),
                    seen.empty() ? 0 : seen[0].native_handle(),
                    other.native_handle(),
                    playerHandle.native_handle()));
            if (seen.size() != 2 || seen[0] != other || seen[1] != playerHandle) {
                return "the children aren't the other reference, then the player";
            }
            return "";
        }

        /**
         * An action of the probe's own (static storage, the game's vtable, not counted): its RTTI bases, and the
         * unary base's slots 04 and 05, the game's code, through CL's declarations on CL's bodyId.
         */
        std::string checkSpring(Context& ctx)
        {
            alignas(16) static std::byte storage[sizeof(RE::hknpBSMouseSpringAction)];
            std::memset(storage, 0, sizeof(storage));
            *reinterpret_cast<std::uintptr_t*>(storage) = RE::VTABLE::hknpBSMouseSpringAction[0].address();
            auto* spring = reinterpret_cast<RE::hknpBSMouseSpringAction*>(storage);

            const auto bases = rttiBases(spring);
            std::string joined;
            for (const auto& base : bases) {
                joined += (joined.empty() ? "" : ", ") + base;
            }
            ctx.note("bases", joined);
            if (className(spring) != "hknpBSMouseSpringAction" || joined != "hknpUnaryAction@0, hknpAction@0, hkReferencedObject@0, hkBaseObject@0") {
                return "the game's RTTI doesn't give hknpBSMouseSpringAction : hknpUnaryAction : hknpAction : hkReferencedObject at 0";
            }

            spring->bodyId.value = BODY;
            const RE::hknpAction* action = spring;
            const RE::hknpBodyId* bodies = nullptr;
            std::int32_t count = 0;
            action->GetBodies(bodies, count);
            ctx.note("GetBodies", std::format("{} at +{:X}", count, reinterpret_cast<const std::byte*>(bodies) - storage));
            if (bodies != &spring->bodyId || count != 1) {
                return "GetBodies (slot 04) doesn't give the one body at bodyId";
            }
            spring->OnBodyDestroyed(OTHER_BODY);
            if (spring->bodyId.value != BODY) {
                return "slot 05 with another body changes bodyId";
            }
            spring->OnBodyDestroyed(BODY);
            if (spring->bodyId.value != INVALID_BODY) {
                return std::format("slot 05 with its body leaves bodyId {:X}, not invalid", spring->bodyId.value);
            }
            return "";
        }
    }

    REBENCH_PROBE("R8", "held-attach-children", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ExtraAttachRefChildren::children on a list of the probe's own: AddAttachRefChild three times (one a duplicate), "
                           "GetAttachRefChildren is its address, CL's BSSimpleList walks it newest first",
        },
        [](Context& ctx) -> Step {
            auto* list = new RE::ExtraDataList();
            const auto wrong = checkChildren(ctx, *list);
            {
                const RE::BSAutoWriteLock lock{ list->extraRWLock };
                list->extraData.RemoveAllDefault(true);
            }
            delete list;
            return wrong.empty() ? Step::pass("the engine's list at +60 is CL's BSSimpleList<ObjectRefHandle> children") : Step::fail(wrong);
        });

    REBENCH_PROBE("R8", "held-spring-slots", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "hknpBSMouseSpringAction of the probe's own with the game's vtable: its RTTI bases, and hknpUnaryAction's "
                           "GetBodies (slot 04) and slot 05 on bodyId through CL's declarations",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkSpring(ctx);
            return wrong.empty() ? Step::pass("hknpUnaryAction : hknpAction at 0, its slots 04 and 05 on bodyId +18") : Step::fail(wrong);
        });
}
