// Round 17b (r17b), part classes: the missing RTTI classes declared by their identity. classes-vtable-ids checks every
// RTTI and VTABLE entry of the classes the part declares through the running game's own RTTI. Generated from the exes.

#include <array>
#include <format>
#include <string>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r17b_classes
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
         * The decorated name a type descriptor holds at +0x10, or nothing when the address isn't readable.
         */
        std::optional<std::string> descriptorName(const std::uintptr_t descriptor)
        {
            const auto text = REL::guarded_read<std::array<char, 256>>(descriptor + 0x10);
            if (!text) {
                return std::nullopt;
            }
            return std::string(text->data(), strnlen(text->data(), text->size()));
        }

        /**
         * Counts the entries that are their class's by RTTI, and keeps the first that isn't.
         */
        struct Checked
        {
            int vtables = 0;
            int types = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * The RTTI entry is the type descriptor of the class `decorated` names. An ID of 0 (no Address Library
             * ID on this runtime) is counted, not resolved.
             */
            void type(const std::string_view decorated, const REL::RelocationID& id)
            {
                if (!problem.empty()) {
                    return;
                }
                if (id.id() == 0) {
                    ++withoutId;
                    return;
                }
                const auto name = descriptorName(id.address());
                if (!name) {
                    problem = std::format("RTTI {}: ID {} is at no type descriptor", decorated, id.id());
                } else if (*name != decorated) {
                    problem = std::format("RTTI {}: ID {} is the type descriptor of {}", decorated, id.id(), *name);
                } else {
                    ++types;
                }
            }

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

        Step checkIds(Context& ctx)
        {
            Checked checked;
            checked.type(".?AVBSCacheDriveSystemUtility@@", RE::RTTI::BSCacheDriveSystemUtility);
            checked.entry(".?AVBSCacheDriveSystemUtility@@", RE::VTABLE::BSCacheDriveSystemUtility);
            checked.type(".?AVBSCompanionAutodiscover@@", RE::RTTI::BSCompanionAutodiscover);
            checked.entry(".?AVBSCompanionAutodiscover@@", RE::VTABLE::BSCompanionAutodiscover);
            checked.type(".?AVBSDiscBootSystemUtility@@", RE::RTTI::BSDiscBootSystemUtility);
            checked.entry(".?AVBSDiscBootSystemUtility@@", RE::VTABLE::BSDiscBootSystemUtility);
            checked.type(".?AVBSMouseDevice@@", RE::RTTI::BSMouseDevice);
            checked.entry(".?AVBSMouseDevice@@", RE::VTABLE::BSMouseDevice);
            checked.type(".?AVBSMsgDialogSystemUtility@@", RE::RTTI::BSMsgDialogSystemUtility);
            checked.entry(".?AVBSMsgDialogSystemUtility@@", RE::VTABLE::BSMsgDialogSystemUtility);
            checked.type(".?AVBSPCMouseDevice@@", RE::RTTI::BSPCMouseDevice);
            checked.entry(".?AVBSPCMouseDevice@@", RE::VTABLE::BSPCMouseDevice);
            checked.type(".?AVBSPathBuilder@@", RE::RTTI::BSPathBuilder);
            checked.entry(".?AVBSPathBuilder@@", RE::VTABLE::BSPathBuilder);
            checked.type(".?AVBSPathingSearchRayCast@@", RE::RTTI::BSPathingSearchRayCast);
            checked.entry(".?AVBSPathingSearchRayCast@@", RE::VTABLE::BSPathingSearchRayCast);
            checked.type(".?AVOp@CacheDrive@BSResource@@", RE::RTTI::BSResource__CacheDrive__Op);
            checked.entry(".?AVOp@CacheDrive@BSResource@@", RE::VTABLE::BSResource__CacheDrive__Op);
            checked.type(".?AVCombatBehaviorMoveInCover@@", RE::RTTI::CombatBehaviorMoveInCover);
            checked.entry(".?AVCombatBehaviorMoveInCover@@", RE::VTABLE::CombatBehaviorMoveInCover);
            checked.type(".?AVCombatBehaviorTreeAcquireObject@@", RE::RTTI::CombatBehaviorTreeAcquireObject);
            checked.entry(".?AVCombatBehaviorTreeAcquireObject@@", RE::VTABLE::CombatBehaviorTreeAcquireObject);
            checked.type(".?AVCombatBehaviorTreeChargingCloseMovement@@", RE::RTTI::CombatBehaviorTreeChargingCloseMovement);
            checked.entry(".?AVCombatBehaviorTreeChargingCloseMovement@@", RE::VTABLE::CombatBehaviorTreeChargingCloseMovement);
            checked.type(".?AVCombatBehaviorTreeFlankingMovement@@", RE::RTTI::CombatBehaviorTreeFlankingMovement);
            checked.entry(".?AVCombatBehaviorTreeFlankingMovement@@", RE::VTABLE::CombatBehaviorTreeFlankingMovement);
            checked.type(".?AVCombatBehaviorTreeFlight@@", RE::RTTI::CombatBehaviorTreeFlight);
            checked.entry(".?AVCombatBehaviorTreeFlight@@", RE::VTABLE::CombatBehaviorTreeFlight);
            checked.type(".?AVHavokError@@", RE::RTTI::HavokError);
            checked.entry(".?AVHavokError@@", RE::VTABLE::HavokError);
            checked.type(".?AVProcessObjects@@", RE::RTTI::ProcessObjects);
            checked.entry(".?AVProcessObjects@@", RE::VTABLE::ProcessObjects);
            checked.type(".?AVProcessObjects1@@", RE::RTTI::ProcessObjects1);
            checked.entry(".?AVProcessObjects1@@", RE::VTABLE::ProcessObjects1);
            checked.type(".?AVProcessObjects2@@", RE::RTTI::ProcessObjects2);
            checked.entry(".?AVProcessObjects2@@", RE::VTABLE::ProcessObjects2);
            checked.type(".?AVProcessObjects3@@", RE::RTTI::ProcessObjects3);
            checked.entry(".?AVProcessObjects3@@", RE::VTABLE::ProcessObjects3);
            checked.type(".?AVProcessObjects4@@", RE::RTTI::ProcessObjects4);
            checked.entry(".?AVProcessObjects4@@", RE::VTABLE::ProcessObjects4);
            checked.type(".?AVProcessObjectsDecals@@", RE::RTTI::ProcessObjectsDecals);
            checked.entry(".?AVProcessObjectsDecals@@", RE::VTABLE::ProcessObjectsDecals);
            checked.type(".?AVProcessObjectsDetached@@", RE::RTTI::ProcessObjectsDetached);
            checked.entry(".?AVProcessObjectsDetached@@", RE::VTABLE::ProcessObjectsDetached);
            checked.type(".?AVProcessObjectsGrass@@", RE::RTTI::ProcessObjectsGrass);
            checked.entry(".?AVProcessObjectsGrass@@", RE::VTABLE::ProcessObjectsGrass);
            checked.type(".?AVProcessObjectsLOD@@", RE::RTTI::ProcessObjectsLOD);
            checked.entry(".?AVProcessObjectsLOD@@", RE::VTABLE::ProcessObjectsLOD);
            checked.type(".?AVQueuedActor@@", RE::RTTI::QueuedActor);
            checked.entry(".?AVQueuedActor@@", RE::VTABLE::QueuedActor);
            checked.type(".?AVQueuedAnimationObject@@", RE::RTTI::QueuedAnimationObject);
            checked.entry(".?AVQueuedAnimationObject@@", RE::VTABLE::QueuedAnimationObject);
            checked.type(".?AVQueuedCharacter@@", RE::RTTI::QueuedCharacter);
            checked.entry(".?AVQueuedCharacter@@", RE::VTABLE::QueuedCharacter);
            checked.type(".?AVQueuedModel@@", RE::RTTI::QueuedModel);
            checked.entry(".?AVQueuedModel@@", RE::VTABLE::QueuedModel);
            checked.type(".?AVQueuedPlayer@@", RE::RTTI::QueuedPlayer);
            checked.entry(".?AVQueuedPlayer@@", RE::VTABLE::QueuedPlayer);
            checked.type(".?AVQueuedReference@@", RE::RTTI::QueuedReference);
            checked.entry(".?AVQueuedReference@@", RE::VTABLE::QueuedReference);
            checked.type(".?AVQueuedTree@@", RE::RTTI::QueuedTree);
            checked.entry(".?AVQueuedTree@@", RE::VTABLE::QueuedTree);
            checked.type(".?AVStationaryCameraState@VATSCamera@@", RE::RTTI::VATSCamera__StationaryCameraState);
            checked.entry(".?AVStationaryCameraState@VATSCamera@@", RE::VTABLE::VATSCamera__StationaryCameraState);
            checked.type(".?AVMenuEventHandler@GameScript@@", RE::RTTI::GameScript__MenuEventHandler);
            checked.entry(".?AVMenuEventHandler@GameScript@@", RE::VTABLE::GameScript__MenuEventHandler);
            checked.type(".?AVhkDefaultError@@", RE::RTTI::hkDefaultError);
            checked.entry(".?AVhkDefaultError@@", RE::VTABLE::hkDefaultError);
            checked.type(".?AVhkError@@", RE::RTTI::hkError);
            checked.entry(".?AVhkError@@", RE::VTABLE::hkError);
            checked.type(".?AUhkGeometry@@", RE::RTTI::hkGeometry);
            checked.entry(".?AUhkGeometry@@", RE::VTABLE::hkGeometry);
            checked.type(".?AVhkbHandle@@", RE::RTTI::hkbHandle);
            checked.entry(".?AVhkbHandle@@", RE::VTABLE::hkbHandle);
            checked.type(".?AUArchiveRegistrationListener@TESDataHandler@@", RE::RTTI::TESDataHandler__ArchiveRegistrationListener);
            checked.entry(".?AUArchiveRegistrationListener@TESDataHandler@@", RE::VTABLE::TESDataHandler__ArchiveRegistrationListener);
            ctx.note("type descriptors", std::to_string(checked.types));
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} type descriptors and {} vtables are their class's, {} have no ID here", checked.types, checked.vtables, checked.withoutId));
        }
    }

    // every RTTI and VTABLE entry of the classes the part declares, through the running game's RTTI
    REBENCH_PROBE("R17b", "classes-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description =
                "Every RE::RTTI and RE::VTABLE entry of the classes r17b's part classes declares: each ID is its class's type descriptor or vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkIds(ctx);
        });
}
