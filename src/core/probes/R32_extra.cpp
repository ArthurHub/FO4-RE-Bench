// Round 32 (R32), extra data: the members its classes got, over every reference and cell the game has in memory, against
// ExtraDataList's own getters.

#include "RE/Bethesda/BSExtraData.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32_extra
{
    namespace
    {
        using namespace r32_common;

        std::string shown(const void* a_member, const void* a_answer)
        {
            return std::format("{:p}, the engine answers {:p}", a_member, a_answer);
        }

        std::string shownNumbers(const float a_member, const float a_answer)
        {
            return std::format("{}, the engine answers {}", a_member, a_answer);
        }

        void sameFloat(Tally& a_tally, const float a_member, const float a_answer, const std::string_view a_name)
        {
            a_tally.that(common::fEqual(a_member, a_answer), a_name, [&] {
                return shownNumbers(a_member, a_answer);
            });
        }

        void samePointer(Tally& a_tally, const void* a_member, const void* a_answer, const std::string_view a_name)
        {
            a_tally.that(a_member == a_answer, a_name, [&] {
                return shown(a_member, a_answer);
            });
        }

        void sameHandle(Tally& a_tally, const RE::ObjectRefHandle& a_member, const RE::ObjectRefHandle& a_answer, const std::string_view a_name)
        {
            a_tally.that(a_member == a_answer, a_name, [&] {
                return shown(a_member.get().get(), a_answer.get().get());
            });
        }

        /**
         * The members ExtraDataList has a getter for. The getter of a type reads the first extra of that type, as GetByType does.
         */
        void compareWithGetters(Tally& a_tally, RE::ExtraDataList& a_list)
        {
            if (const auto* extra = a_list.GetByType<RE::ExtraAcousticParent>()) {
                sameHandle(a_tally, extra->acousticParent, a_list.GetAcousticParent(), "ExtraAcousticParent::acousticParent");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraEnableStateParent>()) {
                sameHandle(a_tally, extra->parent, a_list.GetEnableStateParent(), "ExtraEnableStateParent::parent");
                a_tally.that(((extra->parentFlags & 1) != 0) == a_list.IsEnableStateInverse(), "ExtraEnableStateParent::parentFlags", [&] {
                    return std::format("flags {:#x}, the opposite state {}", extra->parentFlags, a_list.IsEnableStateInverse());
                });
            }
            if (auto* extra = a_list.GetByType<RE::ExtraEnableStateChildren>()) {
                samePointer(a_tally, &extra->children, a_list.GetEnableStateChildren(), "ExtraEnableStateChildren::children");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraAnimGraphManager>()) {
                RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
                std::ignore = a_list.GetAnimationGraphManager(manager);
                samePointer(a_tally, extra->graphManager.get(), manager.get(), "ExtraAnimGraphManager::graphManager");
            }
            if (auto* extra = a_list.GetByType<RE::ExtraBiped>()) {
                samePointer(a_tally, extra->biped.get(), a_list.GetBiped().get(), "ExtraBiped::biped");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraCachedScale>()) {
                sameFloat(a_tally, extra->scale3D, a_list.GetCached3DScale(), "ExtraCachedScale::scale3D");
                sameFloat(a_tally, extra->refScale, a_list.GetCachedRefScale(), "ExtraCachedScale::refScale");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraEmittanceSource>()) {
                samePointer(a_tally, extra->source, a_list.GetEmittanceSource(), "ExtraEmittanceSource::source");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraGlobal>()) {
                samePointer(a_tally, extra->global, a_list.GetGlobal(), "ExtraGlobal::global");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraInvestedGold>()) {
                a_tally.that(static_cast<std::uint32_t>(extra->gold) == a_list.GetExtraInvestedGold(), "ExtraInvestedGold::gold");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraLastFinishedSequence>()) {
                const auto* sequence = a_list.GetLastFinishedSequence();
                a_tally.that(sequence && extra->sequenceName == sequence, "ExtraLastFinishedSequence::sequenceName", [&] {
                    return std::format("{}, the engine answers {}", extra->sequenceName.c_str(), sequence ? sequence : "null");
                });
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraLeveledItemBase>()) {
                samePointer(a_tally, extra->leveledItem, a_list.GetLeveledItemBase(), "ExtraLeveledItemBase::leveledItem");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraMultiBound>()) {
                samePointer(a_tally, extra->multiBound.get(), a_list.GetMultiBound(), "ExtraMultiBound::multiBound");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraOcclusionShape>()) {
                samePointer(a_tally, extra->occlusionShape.get(), a_list.GetOcclusionShape(), "ExtraOcclusionShape::occlusionShape");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraPortal>()) {
                samePointer(a_tally, extra->portal.get(), a_list.GetPortal(), "ExtraPortal::portal");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraRoom>()) {
                samePointer(a_tally, extra->room.get(), a_list.GetRoom(), "ExtraRoom::room");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraOriginalReference>()) {
                sameHandle(a_tally, extra->originalReference, a_list.GetOriginalReference(), "ExtraOriginalReference::originalReference");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraPackage>()) {
                a_tally.that(extra->actionComplete == a_list.GetPackageExtraComplete(), "ExtraPackage::actionComplete");
                a_tally.that(extra->activated == a_list.GetPackageExtraActivate(), "ExtraPackage::activated");
                a_tally.that(extra->doneOnce == a_list.GetPackageExtraDoneOnce(), "ExtraPackage::doneOnce");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraSceneData>()) {
                samePointer(a_tally, extra->scene, a_list.GetSceneExtra(), "ExtraSceneData::scene");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraTeleportName>()) {
                samePointer(a_tally, extra->message, a_list.GetTeleportNameMessage(), "ExtraTeleportName::message");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraDistantData>()) {
                const auto normal = a_list.GetDistantDataNormal();
                a_tally.that(common::fEqual(extra->normal.x, normal.x) && common::fEqual(extra->normal.y, normal.y) && common::fEqual(extra->normal.z, normal.z),
                    "ExtraDistantData::normal");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraEssentialProtected>()) {
                bool essential = false;
                bool isProtected = false;
                const bool hasEssential = a_list.GetEssentialOverridden(essential);
                const bool hasProtected = a_list.GetProtectedOverridden(isProtected);
                a_tally.that(hasEssential == (extra->essential != 0) && (!hasEssential || essential == (extra->essential == 1)), "ExtraEssentialProtected::essential", [&] {
                    return std::format("{}, the engine answers {} {}", extra->essential, hasEssential, essential);
                });
                a_tally.that(hasProtected == (extra->protectedState != 0) && (!hasProtected || isProtected == (extra->protectedState == 1)),
                    "ExtraEssentialProtected::protectedState",
                    [&] {
                        return std::format("{}, the engine answers {} {}", extra->protectedState, hasProtected, isProtected);
                    });
            }
        }

        /**
         * The members without a getter: what they point at, by its class.
         */
        void compareClasses(Tally& a_tally, const RE::ExtraDataList& a_list)
        {
            if (const auto* extra = a_list.GetByType<RE::ExtraFromAlias>()) {
                a_tally.isA(extra->quest, { "TESQuest" }, "ExtraFromAlias::quest", false);
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraVoiceType>()) {
                a_tally.isA(extra->voiceType, { "BGSVoiceType" }, "ExtraVoiceType::voiceType");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraCombatStyle>()) {
                a_tally.isA(extra->combatStyle, { "TESCombatStyle" }, "ExtraCombatStyle::combatStyle");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraActivateText>()) {
                a_tally.isA(extra->activateText, { "BGSMessage" }, "ExtraActivateText::activateText");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraSoundOutputOverride>()) {
                a_tally.isA(extra->soundOutput, { "BGSSoundOutput" }, "ExtraSoundOutputOverride::soundOutput");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraInteriorLODWorldspace>()) {
                a_tally.isA(extra->lodWorldspace, { "TESWorldSpace" }, "ExtraInteriorLODWorldspace::lodWorldspace");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraRefWeaponSounds>()) {
                a_tally.isA(extra->soundMapping, { "BGSSoundKeywordMapping" }, "ExtraRefWeaponSounds::soundMapping");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraLargeRefOwnerCells>()) {
                for (const auto* cell : extra->cells) {
                    a_tally.isA(cell, { "TESObjectCELL" }, "ExtraLargeRefOwnerCells::cells", false);
                }
            }
        }

        /**
         * Both ends of what links two references: each reflector or enable parent must know the other.
         */
        void compareBothEnds(Tally& a_tally, RE::TESObjectREFR& a_ref, RE::ExtraDataList& a_list)
        {
            if (const auto* extra = a_list.GetByType<RE::ExtraReflectedRefs>()) {
                for (const auto& handle : extra->refs) {
                    const auto other = handle.get();
                    const auto* back = other && other->extraList ? other->extraList->GetByType<RE::ExtraReflectorRefs>() : nullptr;
                    if (back) {
                        a_tally.that(std::ranges::any_of(back->refs,
                                         [&](const auto& a_back) {
                                             return a_back.get().get() == &a_ref;
                                         }),
                            "ExtraReflectedRefs::refs / ExtraReflectorRefs::refs");
                    }
                }
            }
        }

        Step references(Context& ctx)
        {
            Tally tally;
            std::uint32_t count = 0;
            const auto read = [&](RE::TESObjectREFR& a_ref) {
                if (a_ref.extraList) {
                    ++count;
                    compareWithGetters(tally, *a_ref.extraList);
                    compareClasses(tally, *a_ref.extraList);
                    compareBothEnds(tally, a_ref, *a_ref.extraList);
                }
            };
            forEachForm<RE::TESObjectREFR>(read);
            forEachForm<RE::Actor>(read);
            ctx.note("references", std::to_string(count));
            return tally.result(ctx);
        }

        /**
         * What a cell keeps in its extra data, against the cell's own functions.
         */
        Step cells(Context& ctx)
        {
            Tally tally;
            forEachForm<RE::TESObjectCELL>([&](RE::TESObjectCELL& a_cell) {
                if (!a_cell.extraList || !a_cell.IsInterior()) {
                    return;
                }
                if (const auto* extra = a_cell.extraList->GetByType<RE::ExtraNorthRotation>()) {
                    sameFloat(tally, extra->northRotation, a_cell.GetNorthRotation(), "ExtraNorthRotation::northRotation");
                }
                if (const auto* extra = a_cell.extraList->GetByType<RE::ExtraHavok>()) {
                    samePointer(tally, extra->world.get(), a_cell.GetbhkWorld(), "ExtraHavok::world");
                }
            });
            return tally.result(ctx);
        }
    }

    REBENCH_PROBE("R32", "layouts-extra-references", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the extra data of every reference in memory: its members against ExtraDataList's getters, the classes of what they point at, and both ends of links",
        },
        references);

    REBENCH_PROBE("R32", "layouts-extra-cells", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "ExtraNorthRotation and ExtraHavok of the interior cells in memory against TESObjectCELL's functions",
        },
        cells);
}
