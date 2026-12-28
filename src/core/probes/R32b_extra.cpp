// Round 32 (R32), second batch, the rest of the extra data: the members ExtraDataList has no getter for, over every reference, every
// item with extra data of its own and every cell the game has in memory.

#include <algorithm>
#include <set>

#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/ExtraAnimGraphPreload.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32b_extra
{
    namespace
    {
        using namespace r32_common;

        bool isAmount(const float a_value)
        {
            return std::isfinite(a_value) && a_value >= 0.0F;
        }

        bool isPoint(const RE::NiPoint3& a_point)
        {
            return std::isfinite(a_point.x) && std::isfinite(a_point.y) && std::isfinite(a_point.z);
        }

        /**
         * An ID that is one of the game's forms, or 0; one of a plugin that isn't loaded can't be told apart, so only the form it
         * finds is judged: it is a reference.
         */
        bool isReferenceOrUnknown(const std::uint32_t a_id)
        {
            const auto* form = a_id ? RE::TESForm::GetFormByID(a_id) : nullptr;
            return !form || form->As<RE::TESObjectREFR>();
        }

        /**
         * That an ID as a plugin's file has it is the same in the load order: only the game's own master, the first of every file, is.
         */
        bool isOfFirstMaster(const std::uint64_t a_id)
        {
            return a_id != 0 && a_id >> 24 == 0;
        }

        void reference(Tally& a_tally, const RE::TESObjectREFR* a_reference, const std::string_view a_member)
        {
            a_tally.that(!a_reference || a_reference->GetFormID() != 0, a_member, [&] {
                return className(a_reference);
            });
        }

        /**
         * The extras that link a reference to others.
         */
        void links(Tally& a_tally, RE::ExtraDataList& a_list)
        {
            if (const auto* extra = a_list.GetByType<RE::ExtraActivateRefChildren>()) {
                for (const auto* child : extra->children) {
                    a_tally.that(child && isAmount(child->activateDelay), "REF_ACTIVATE_DATA::activateDelay");
                }
                a_tally.that(isAmount(extra->activateChildrenTimer), "ExtraActivateRefChildren::activateChildrenTimer");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraPortalRefData>(); extra && extra->data) {
                for (const auto& room : extra->data->linkedRooms) {
                    reference(a_tally, room.get().get(), "PortalLinkedRefData::linkedRooms");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraRoomRefData>(); extra && extra->data) {
                a_tally.isFlag(extra->data->master, "RoomRefData::master");
                a_tally.isA(extra->data->lightingTemplate, { "BGSLightingTemplate" }, "RoomRefData::lightingTemplate");
                a_tally.isA(extra->data->imageSpace, { "TESImageSpace" }, "RoomRefData::imageSpace");
                for (const auto& portal : extra->data->portals) {
                    reference(a_tally, portal.get().get(), "RoomRefData::portals");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraOcclusionPlaneRefData>(); extra && extra->data) {
                for (const auto& other : extra->data->linkedRefs) {
                    reference(a_tally, other.get().get(), "OcclusionPlaneLinkedRefData::linkedRefs");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraLitWaterRefs>()) {
                for (const auto* one : extra->refs) {
                    reference(a_tally, one, "ExtraLitWaterRefs::refs");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraWaterLightRefs>()) {
                for (const auto* one : extra->refs) {
                    reference(a_tally, one, "ExtraWaterLightRefs::refs");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraMissingRefIDs>()) {
                a_tally.that(isReferenceOrUnknown(extra->enableStateParent) && isReferenceOrUnknown(extra->attachRef), "ExtraMissingRefIDs::enableStateParent", [&] {
                    return std::format("{:08X}, attached to {:08X}", extra->enableStateParent, extra->attachRef);
                });
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraAction>()) {
                reference(a_tally, extra->actionRef, "ExtraAction::actionRef");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraRandomTeleportMarker>()) {
                a_tally.isA(extra->marker, { "TESObjectREFR" }, "ExtraRandomTeleportMarker::marker");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraNavMeshPortal>()) {
                if (const auto* mesh = isOfFirstMaster(extra->navMeshID) ? RE::TESForm::GetFormByID(static_cast<std::uint32_t>(extra->navMeshID)) : nullptr) {
                    a_tally.that(className(mesh).contains("NavMesh"), "ExtraNavMeshPortal::navMeshID", [&] {
                        return std::format("{:08X}, a {}", extra->navMeshID, className(mesh));
                    });
                }
            }
        }

        /**
         * The extras with a value of their own.
         */
        void values(Tally& a_tally, const RE::TESObjectREFR& a_ref, RE::ExtraDataList& a_list)
        {
            if (const auto* extra = a_list.GetByType<RE::ExtraEnchantment>()) {
                a_tally.isA(extra->enchantment, { "EnchantmentItem" }, "ExtraEnchantment::enchantment");
                a_tally.isFlag(extra->removeOnUnequip, "ExtraEnchantment::removeOnUnequip");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraDismemberedLimbs>()) {
                a_tally.that((extra->appliedTo3D & ~extra->limbs) == 0, "ExtraDismemberedLimbs::appliedTo3D", [&] {
                    return std::format("{:#x} of {:#x}", extra->appliedTo3D, extra->limbs);
                });
                a_tally.isFlag(extra->eaten, "ExtraDismemberedLimbs::eaten");
                for (const auto* limb : extra->dismemberedLimbs) {
                    a_tally.that(limb && !limb->dismemberRoot.empty(), "ExtraDismemberedLimbs::DismemberedLimb::dismemberRoot");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraFXPickNodes>()) {
                a_tally.that(extra->nodes.size() == extra->hits.size() && extra->nodes.size() == extra->fractions.size() && extra->nodes.size() == extra->lengths.size(),
                    "ExtraFXPickNodes::nodes",
                    [&] {
                        return std::format("{} nodes, {} hits, {} fractions, {} lengths", extra->nodes.size(), extra->hits.size(), extra->fractions.size(), extra->lengths.size());
                    });
                // they aren't counted, and outlive the actor's 3D: only one found in it can be looked at
                if (auto* root = a_ref.Get3D(); root && !extra->nodes.empty()) {
                    std::set<const RE::NiAVObject*> objects;
                    RE::BSVisit::TraverseScenegraphObjects(root, [&](RE::NiAVObject* a_object) {
                        objects.insert(a_object);
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
                    for (const auto* node : extra->nodes) {
                        a_tally.that(objects.contains(node), "ExtraFXPickNodes::nodes, each", [] {
                            return std::string("not in the reference's 3D");
                        });
                    }
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraHeadTrackingWeight>()) {
                a_tally.that(isAmount(extra->weight) && extra->weight <= 100.0F, "ExtraHeadTrackingWeight::weight");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraGhost>()) {
                a_tally.isFlag(extra->ghost, "ExtraGhost::ghost");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraCanTalkToPlayer>()) {
                a_tally.isFlag(extra->canTalk, "ExtraCanTalkToPlayer::canTalk");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraHasNoRumors>()) {
                a_tally.isFlag(extra->noRumors, "ExtraHasNoRumors::noRumors");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraIgnoredAttractKeywords>()) {
                for (const auto* keyword : extra->ignoredKeywords) {
                    a_tally.isA(keyword, { "BGSKeyword" }, "ExtraIgnoredAttractKeywords::ignoredKeywords");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraProjectedDecalData>()) {
                a_tally.that(isAmount(extra->widthScale) && isAmount(extra->heightScale), "ExtraProjectedDecalData::widthScale");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraRangedDistOverride>()) {
                a_tally.that(isAmount(extra->minDistance) && extra->minDistance <= extra->maxDistance, "ExtraRangedDistOverride::minDistance", [&] {
                    return std::format("{} to {}", extra->minDistance, extra->maxDistance);
                });
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraRefractionProperty>()) {
                a_tally.that(isAmount(extra->refraction), "ExtraRefractionProperty::refraction");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraObjectBreakable>()) {
                for (const float health : extra->bodyHealth) {
                    a_tally.that(std::isfinite(health), "ExtraObjectBreakable::bodyHealth");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraSoul>()) {
                a_tally.that(extra->soul <= 5, "ExtraSoul::soul");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraCulledBone>()) {
                for (const auto& [bone, parent] : extra->culledBones) {
                    a_tally.that(!bone.empty(), "ExtraCulledBone::culledBones");
                }
            }
        }

        /**
         * What the game hangs on actors and furniture while they are in use.
         */
        void activity(Tally& a_tally, const RE::TESObjectREFR& a_ref, RE::ExtraDataList& a_list)
        {
            if (const auto* extra = a_list.GetByType<RE::ExtraPackageData>()) {
                a_tally.isA(extra->packageData, { "PackageData" }, "ExtraPackageData::packageData");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraPackageStartLocation>()) {
                a_tally.isA(extra->worldOrCell, { "TESWorldSpace", "TESObjectCELL" }, "ExtraPackageStartLocation::worldOrCell");
                a_tally.that(isPoint(extra->position) && std::isfinite(extra->rotationZ), "ExtraPackageStartLocation::position");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraSayToTopicInfo>()) {
                a_tally.isA(extra->topic, { "TESTopic" }, "ExtraSayToTopicInfo::topic");
                a_tally.isA(extra->soundOutput, { "BGSSoundOutput" }, "ExtraSayToTopicInfo::soundOutput");
                a_tally.isA(extra->soundCategory, { "BGSSoundCategory" }, "ExtraSayToTopicInfo::soundCategory");
                a_tally.isFlag(extra->voicePaused, "ExtraSayToTopicInfo::voicePaused");
                a_tally.isFlag(extra->voiceDone, "ExtraSayToTopicInfo::voiceDone");
            }
            constexpr std::uint32_t NO_MARKER = 0xFFFFFFFF;
            const auto markers = [&](const auto& a_markers, const std::string_view a_member) {
                for (const auto& marker : a_markers) {
                    const auto actor = marker.actor.get();
                    a_tally.that((marker.markerIndex < 64 || marker.markerIndex == NO_MARKER) && (!actor || actor->template As<RE::Actor>()), a_member, [&] {
                        return std::format("marker {}", marker.markerIndex);
                    });
                }
            };
            if (const auto* extra = a_list.GetByType<RE::ExtraUsedMarkers>()) {
                markers(extra->usedMarkers, "ExtraUsedMarkers::usedMarkers");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraReservedMarkers>()) {
                markers(extra->reservedMarkers, "ExtraReservedMarkers::reservedMarkers");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraGuardedRefData>()) {
                for (const auto& guard : extra->guards) {
                    a_tally.isFlag(guard.oldStyleGuardPackage, "ExtraGuardedRefData::GuardInfo::oldStyleGuardPackage");
                    a_tally.that(isReferenceOrUnknown(guard.guardFormID), "ExtraGuardedRefData::GuardInfo::guardFormID", [&] {
                        return std::format("{:08X}", guard.guardFormID);
                    });
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraInteraction>()) {
                for (const auto& interaction : extra->interactions) {
                    a_tally.isA(interaction.get(), { "Interaction" }, "ExtraInteraction::interactions");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraRunOncePacks>(); extra && extra->packages) {
                for (const auto* one : *extra->packages) {
                    a_tally.that(one != nullptr, "ExtraRunOncePacks::packages");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraAnimGraphPreload>()) {
                a_tally.isFlag(extra->initialGraphsSet, "ExtraAnimGraphPreload::initialGraphsSet");
                a_tally.isFlag(extra->furnitureGraphSet, "ExtraAnimGraphPreload::furnitureGraphSet");
                a_tally.isA(extra->race, { "TESRace" }, "ExtraAnimGraphPreload::race");
                const auto actor = extra->actor.get();
                a_tally.that(!actor || static_cast<const RE::TESObjectREFR*>(actor.get()) == &a_ref, "ExtraAnimGraphPreload::actor");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraPowerArmorPreload>()) {
                a_tally.isFlag(extra->queuedAddons, "ExtraPowerArmorPreload::queuedAddons");
            }
        }

        void everything(Tally& a_tally, const RE::TESObjectREFR& a_ref, RE::ExtraDataList& a_list)
        {
            links(a_tally, a_list);
            values(a_tally, a_ref, a_list);
            activity(a_tally, a_ref, a_list);
        }

        Step references(Context& ctx)
        {
            Tally tally;
            std::uint32_t lists = 0;
            const auto read = [&](RE::TESObjectREFR& a_ref) {
                if (a_ref.extraList) {
                    ++lists;
                    everything(tally, a_ref, *a_ref.extraList);
                }
                if (auto* inventory = a_ref.inventoryList) {
                    const RE::BSAutoReadLock guard(inventory->rwLock);
                    for (const auto& item : inventory->data) {
                        for (const auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                            if (stack->extra) {
                                ++lists;
                                everything(tally, a_ref, *stack->extra);
                            }
                        }
                    }
                }
            };
            forEachForm<RE::TESObjectREFR>(read);
            forEachForm<RE::Actor>(read);
            ctx.note("lists", std::to_string(lists));
            return tally.result(ctx);
        }

        /**
         * What the loaded cells keep: the combined meshes' references, those of the precomputed visibility, the grass and the
         * water's currents.
         */
        Step cells(Context& ctx)
        {
            constexpr std::uint32_t MOST_IDS = 2000;
            Tally tally;
            forEachForm<RE::TESObjectCELL>([&](RE::TESObjectCELL& a_cell) {
                auto* list = a_cell.extraList.get();
                if (!list) {
                    return;
                }
                if (const auto* extra = list->GetByType<RE::ExtraCombinedRefs>()) {
                    std::uint32_t count = 0;
                    for (const auto& [id, mesh] : extra->combinedRefIDs) {
                        if (++count > MOST_IDS) {
                            break;
                        }
                        tally.that(id != 0 && isReferenceOrUnknown(id), "ExtraCombinedRefs::combinedRefIDs", [&] {
                            return std::format("{:08X}", id);
                        });
                    }
                    for (const auto* one : extra->refs) {
                        reference(tally, one, "ExtraCombinedRefs::refs");
                    }
                }
                if (const auto* extra = static_cast<const RE::ExtraPreVisRefs*>(list->GetByType(RE::EXTRA_DATA_TYPE::kCellPrevisRefs))) {
                    std::uint32_t count = 0;
                    for (const auto id : extra->refs) {
                        if (++count > MOST_IDS) {
                            break;
                        }
                        if (const auto* form = isOfFirstMaster(id) ? RE::TESForm::GetFormByID(id) : nullptr) {
                            tally.that(form->As<RE::TESObjectREFR>() != nullptr, "ExtraPreVisRefs::refs", [&] {
                                return std::format("{:08X}, a {}, in {:08X}", id, className(form), a_cell.GetFormID());
                            });
                        }
                    }
                }
                if (const auto* extra = list->GetByType<RE::ExtraCellGrassData>()) {
                    tally.that(extra->grassHandles.size() < 100000, "ExtraCellGrassData::grassHandles", [&] {
                        return std::to_string(extra->grassHandles.size());
                    });
                    tally.isA(extra->addGrassTask.get(), { "AddCellGrassTask" }, "ExtraCellGrassData::addGrassTask");
                }
                if (const auto* extra = list->GetByType<RE::ExtraWaterCurrentZoneData>()) {
                    tally.that(isPoint(extra->minimum) && isPoint(extra->maximum), "ExtraWaterCurrentZoneData::minimum");
                }
                if (const auto* extra = list->GetByType<RE::ExtraTransitionCellCount>()) {
                    tally.that(extra->count < 1000, "ExtraTransitionCellCount::count");
                }
            });
            return tally.result(ctx);
        }
    }

    REBENCH_PROBE("R32", "layouts-extra-rest", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the extra data without a getter, of every reference and every item with its own: links are references, forms are of their class, sizes and flags agree",
        },
        references);

    REBENCH_PROBE("R32", "layouts-extra-loaded-cells", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the extra data of the cells in memory: the IDs of the combined and the precomputed references are references, the grass has its shapes",
        },
        cells);
}
