// Round 32 (R32), forms: the members of package data, regions, music tracks and perk entries, over all forms in memory.

#include "RE/Bethesda/TESPackageData.h"
#include "RE/Bethesda/TESPackages.h"
#include "RE/Bethesda/TESRegionObjectBase.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32_forms
{
    namespace
    {
        using namespace r32_common;

        /**
         * Every package's data, told apart by its class.
         */
        Step packages(Context& ctx)
        {
            Tally tally;
            std::map<std::string, std::uint32_t> kinds;
            forEachForm<RE::TESPackage>([&](RE::TESPackage& a_package) {
                const auto name = className(a_package.packData);
                ++kinds[name];
                if (name == "TESCustomPackageData") {
                    const auto& data = *static_cast<const RE::TESCustomPackageData*>(a_package.packData);
                    // the tree is an IProcedureTreeItem: a BGSProcedure or a branch, BGSProcedureTree...
                    tally.isA(data.procedureTree, { "BGSProcedure" }, "TESCustomPackageData::procedureTree");
                    tally.isFlag(data.alwaysRecheckConditions, "TESCustomPackageData::alwaysRecheckConditions");
                } else if (name == "TESDialoguePackageData") {
                    const auto& data = *static_cast<const RE::TESDialoguePackageData*>(a_package.packData);
                    tally.isA(data.topic, { "TESTopic" }, "TESDialoguePackageData::topic");
                    tally.isFlag(data.noHeadtracking, "TESDialoguePackageData::noHeadtracking");
                    tally.isFlag(data.doNotControlTarget, "TESDialoguePackageData::doNotControlTarget");
                    tally.isFlag(data.speakerMoveTalk, "TESDialoguePackageData::speakerMoveTalk");
                } else if (name == "TESUseWeaponPackageData") {
                    const auto& data = *static_cast<const RE::TESUseWeaponPackageData*>(a_package.packData);
                    tally.isA(data.weapon, { "TESObjectWEAP" }, "TESUseWeaponPackageData::weapon");
                    tally.isFlag(data.alwaysHit, "TESUseWeaponPackageData::alwaysHit");
                    tally.isFlag(data.repeatFire, "TESUseWeaponPackageData::repeatFire");
                } else if (name == "TESPatrolPackageData") {
                    const auto& data = *static_cast<const RE::TESPatrolPackageData*>(a_package.packData);
                    tally.isFlag(data.repeatable, "TESPatrolPackageData::repeatable");
                    tally.isFlag(data.startAtNearestPoint, "TESPatrolPackageData::startAtNearestPoint");
                }
            });
            for (const auto& [name, count] : kinds) {
                ctx.note("packages with " + name, std::to_string(count));
            }
            return tally.result(ctx);
        }

        /**
         * A region object list's count against the walk of the list, and each object's form, parent and own list below it.
         */
        void walkObjects(Tally& a_tally, const RE::TESRegionObjectList* a_list, const RE::TESRegionObject* a_parent, const int a_depth = 0)
        {
            if (!a_list || a_depth > 4) {
                return;
            }
            std::uint32_t count = 0;
            for (const auto* object : *a_list) {
                if (object) {
                    ++count;
                    a_tally.that(object->parent == a_parent, "TESRegionObject::parent");
                    a_tally.that(object->form && object->form->GetFormID() != 0 && className(object->form) != "?", "TESRegionObject::form");
                    walkObjects(a_tally, object->children, object, a_depth + 1);
                }
            }
            a_tally.that(a_list->count == count, "TESRegionObjectList::count", [&] {
                return std::format("{}, the list has {}", a_list->count, count);
            });
        }

        /**
         * Every region's data by kind, found with TESRegionDataList::Find.
         */
        Step regions(Context& ctx)
        {
            Tally tally;
            forEachForm<RE::TESRegion>([&](RE::TESRegion& a_region) {
                if (!a_region.dataList) {
                    return;
                }
                for (const auto* data : a_region.dataList->data) {
                    const auto name = className(data);
                    if (name == "TESRegionDataSound") {
                        tally.isA(static_cast<const RE::TESRegionDataSound*>(data)->musicType, { "BGSMusicType" }, "TESRegionDataSound::musicType");
                    } else if (name == "TESRegionDataWeather") {
                        // the list's first node: a pointer to the weather's entry, which starts with the weather
                        const auto* const* first = *reinterpret_cast<const void* const* const*>(static_cast<const RE::TESRegionDataWeather*>(data)->weathers);
                        if (first) {
                            tally.isA(*first, { "TESWeather" }, "TESRegionDataWeather::weathers", false);
                        }
                    } else if (name == "TESRegionDataMap") {
                        const auto& map = static_cast<const RE::TESRegionDataMap*>(data)->mapName;
                        tally.that(map.size() < 0x400, "TESRegionDataMap::mapName");
                    } else if (name == "TESRegionDataObjects") {
                        walkObjects(tally, static_cast<const RE::TESRegionDataObjects*>(data)->objects, nullptr);
                    }
                }
            });
            return tally.result(ctx);
        }

        /**
         * The music tracks by class, and the function data of the perks' entries: its perk is the one whose entry it is.
         */
        Step musicAndPerks(Context& ctx)
        {
            Tally tally;
            forEachForm<RE::BGSMusicTrackFormWrapper>([&](RE::BGSMusicTrackFormWrapper& a_track) {
                const auto name = className(a_track.trackImpl);
                if (name == "BGSMusicSilenceTrack") {
                    const float seconds = static_cast<const RE::BGSMusicSilenceTrack*>(a_track.trackImpl)->duration;
                    tally.that(std::isfinite(seconds) && seconds >= 0.0F && seconds < 3600.0F, "BGSMusicSilenceTrack::duration", [&] {
                        return std::to_string(seconds);
                    });
                } else if (name == "BGSMusicSingleTrack") {
                    const auto& id = static_cast<const RE::BGSMusicSingleTrack*>(a_track.trackImpl)->trackID;
                    tally.that(id.file != 0 || id.dir != 0, "BGSMusicSingleTrack::trackID");
                }
            });
            forEachForm<RE::BGSPerk>([&](RE::BGSPerk& a_perk) {
                for (const auto* entry : a_perk.perkEntries) {
                    if (className(entry) != "BGSEntryPointPerkEntry") {
                        continue;
                    }
                    const auto* data = static_cast<const RE::BGSEntryPointPerkEntry*>(entry)->functionData;
                    if (className(data) == "BGSEntryPointFunctionDataActivateChoice") {
                        const auto& choice = *static_cast<const RE::BGSEntryPointFunctionDataActivateChoice*>(data);
                        tally.that(choice.perk == &a_perk, "BGSEntryPointFunctionData::perk");
                        tally.that(choice.activateChoiceLabel.size() < 0x400, "BGSEntryPointFunctionDataActivateChoice::activateChoiceLabel");
                    }
                }
            });
            return tally.result(ctx);
        }
    }

    REBENCH_PROBE("R32", "layouts-packages", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = {},
            .frameBudget = 5,
            .description = "the data of every package in memory by its class: trees, topics and weapons by RTTI, the flags as flags",
        },
        packages);

    REBENCH_PROBE("R32", "layouts-regions", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = {},
            .frameBudget = 5,
            .description = "every region's data by kind: music, weathers and map name, and the objects' counts against a walk of their lists",
        },
        regions);

    REBENCH_PROBE("R32", "layouts-music-perks", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = {},
            .frameBudget = 5,
            .description = "music tracks by class, and activate choices of perks: the perk behind the function data is the one that has the entry",
        },
        musicAndPerks);
}
