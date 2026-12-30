// Round 32 (R32), second batch, systems and forms: the script functions against their own getters, the heaps, the singletons of
// water, grass, faces, films and paths, and the members of sounds, music, regions, procedure trees and perk entries.

#include "RE/Bethesda/BGSGrassManager.h"
#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/BGSTypedItem.h"
#include "RE/Bethesda/BSFaceGenManager.h"
#include "RE/Bethesda/BSPathing.h"
#include "RE/Bethesda/BSScript/IFunction.h"
#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"
#include "RE/Bethesda/BSScript/ObjectTypeInfo.h"
#include "RE/Bethesda/BSSystemUtility.h"
#include "RE/Bethesda/CombatGroup.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/IProcedure.h"
#include "RE/Bethesda/IProcedureTreeItem.h"
#include "RE/Bethesda/MemoryManager.h"
#include "RE/Bethesda/MoviePlayer.h"
#include "RE/Bethesda/TESPackageData.h"
#include "RE/Bethesda/TESPackages.h"
#include "RE/Bethesda/TESRegionObjectBase.h"
#include "RE/Bethesda/TESWaterForm.h"
#include "RE/Bethesda/ViewCaster.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32b_systems
{
    namespace
    {
        using namespace r32_common;

        bool isAmount(const float a_value)
        {
            return std::isfinite(a_value) && a_value >= 0.0F;
        }

        /**
         * A function's text member against the getter that returns it.
         */
        void sameText(Tally& a_tally, const RE::BSFixedString& a_member, const RE::BSFixedString& a_answer, const std::string_view a_name)
        {
            a_tally.that(a_member == a_answer, a_name, [&] {
                return std::format("{}, the function answers {}", a_member.c_str(), a_answer.c_str());
            });
        }

        void function(Tally& a_tally, const RE::BSScript::IFunction* a_function)
        {
            if (className(a_function) != "BSScript::Internal::NativeFunctionStub") {
                return;
            }
            const auto& own = *static_cast<const RE::BSScript::Internal::NativeFunctionStub*>(a_function);
            sameText(a_tally, own.name, own.GetName(), "NativeFunctionStub::name");
            sameText(a_tally, own.objectName, own.GetObjectTypeName(), "NativeFunctionStub::objectName");
            sameText(a_tally, own.stateName, own.GetStateName(), "NativeFunctionStub::stateName");
            sameText(a_tally, own.docString, own.GetDocString(), "NativeFunctionStub::docString");
            a_tally.that(own.returnType.GetRawType() == own.GetReturnType().GetRawType(), "NativeFunctionStub::returnType");
            a_tally.that(own.isStatic == own.GetIsStatic(), "NativeFunctionStub::isStatic");
            a_tally.that(own.isCallableFromTasklets == own.CanBeCalledFromTasklets(), "NativeFunctionStub::isCallableFromTasklets");
            a_tally.that(own.userFlags == own.GetUserFlags(), "NativeFunctionStub::userFlags", [&] {
                return std::format("{:#x}, the function answers {:#x}", own.userFlags, own.GetUserFlags());
            });
        }

        /**
         * An auto property's two functions: they are the property's, by its names and the variable it is kept in.
         */
        template <class T>
        void propertyFunction(Tally& a_tally, const RE::BSScript::IFunction* a_function, const RE::BSScript::PropertyTypeInfo& a_property, const std::string& a_class)
        {
            if (className(a_function) != "BSScript::Internal::" + a_class) {
                return;
            }
            const auto& own = *static_cast<const T*>(a_function);
            a_tally.that(own.varIndex == a_property.autoVarIndex, a_class + "::varIndex", [&] {
                return std::format("{}, the property's is {}", own.varIndex, a_property.autoVarIndex);
            });
            sameText(a_tally, own.propertyName, a_property.propertyName, a_class + "::propertyName");
            sameText(a_tally, own.objectName, own.GetObjectTypeName(), a_class + "::objectName");
            if constexpr (std::is_same_v<T, RE::BSScript::Internal::AutoPropGetFunction>) {
                a_tally.that(own.returnType.GetRawType() == a_property.type.GetRawType(), a_class + "::returnType");
            } else {
                a_tally.that(own.paramType.GetRawType() == a_property.type.GetRawType(), a_class + "::paramType");
            }
        }

        /**
         * Every function of every script type the game has linked.
         */
        Step scriptFunctions(Context& ctx)
        {
            const auto game = RE::GameVM::GetSingleton();
            const auto vm = game ? game->GetVM() : nullptr;
            if (!vm) {
                return Step::fail("no virtual machine");
            }
            Tally tally;
            const auto& internal = static_cast<const RE::BSScript::Internal::VirtualMachine&>(*vm);
            const RE::BSAutoLock lock{ internal.typeInfoLock };
            std::uint32_t types = 0;
            for (const auto& [name, pointer] : internal.objectTypeMap) {
                const auto* type = pointer.get();
                if (!type || !type->Valid()) {
                    continue;
                }
                ++types;
                const auto* globals = type->GetGlobalFuncIter();
                for (std::uint32_t i = 0; i < type->GetNumGlobalFuncs(); ++i) {
                    function(tally, globals[i].func.get());
                }
                const auto* members = type->GetMemberFuncIter();
                for (std::uint32_t i = 0; i < type->GetNumMemberFuncs(); ++i) {
                    function(tally, members[i].func.get());
                }
                const auto* properties = type->GetPropertyIter();
                for (std::uint32_t i = 0; i < type->GetNumProperties(); ++i) {
                    const auto& info = properties[i].info;
                    propertyFunction<RE::BSScript::Internal::AutoPropGetFunction>(tally, info.getFunction.get(), info, "AutoPropGetFunction");
                    propertyFunction<RE::BSScript::Internal::AutoPropSetFunction>(tally, info.setFunction.get(), info, "AutoPropSetFunction");
                }
            }
            ctx.note("types", std::to_string(types));
            return tally.result(ctx);
        }

        /**
         * A heap: what its getters answer, and sums that can't be over each other.
         */
        void heap(Tally& a_tally, const RE::IMemoryHeap* a_heap)
        {
            const auto name = className(a_heap);
            if (name != "MemoryHeap" && name != "AbstractHeap") {
                return;
            }
            const auto& own = *static_cast<const RE::AbstractHeap*>(a_heap);
            const std::string_view answer = own.GetName() ? own.GetName() : "";
            a_tally.that(own.name && own.name == answer, "AbstractHeap::name", [&] {
                return std::format("{}, the heap answers {}", own.name ? own.name : "null", answer);
            });
            a_tally.that(own.pageSize == own.GetPageSize(), "AbstractHeap::pageSize", [&] {
                return std::format("{}, the heap answers {}", own.pageSize, own.GetPageSize());
            });
            a_tally.that(own.currentSize <= own.memHeapSize && own.initialSize <= own.memHeapSize, "AbstractHeap::memHeapSize", [&] {
                return std::format("{}, now {}, at first {}", own.memHeapSize, own.currentSize, own.initialSize);
            });
            a_tally.that(own.memAllocated <= own.memAllocatedHigh, "AbstractHeap::memAllocatedHigh", [&] {
                return std::format("{}, now {}", own.memAllocatedHigh, own.memAllocated);
            });
            a_tally.that(own.memHeap && own.PointerInHeap(own.memHeap + own.currentSize / 2), "AbstractHeap::memHeap");
            a_tally.isFlag(own.allowDecommits, "AbstractHeap::allowDecommits");
            a_tally.isFlag(own.supportsSwapping, "AbstractHeap::supportsSwapping");
        }

        /**
         * The singletons of the world: water, grass, faces, films, paths, combat, the look caster and the system's utility.
         */
        void singletons(Tally& a_tally)
        {
            if (const auto* water = RE::TESWaterSystem::GetSingleton()) {
                a_tally.isA(water->currentWaterType, { "TESWaterForm" }, "TESWaterSystem::currentWaterType");
                a_tally.isA(water->customWorldSpace, { "TESWorldSpace" }, "TESWaterSystem::customWorldSpace");
                a_tally.isFlag(water->forceUpdate, "TESWaterSystem::forceUpdate");
                a_tally.that(isAmount(water->blendTimer), "TESWaterSystem::blendTimer");
            }
            if (const auto* grass = RE::BGSGrassManager::GetSingleton()) {
                a_tally.isFlag(grass->savingData, "BGSGrassManager::savingData");
                a_tally.that(isAmount(grass->grassRadius), "BGSGrassManager::grassRadius");
                a_tally.that(grass->grassEvaluationSizeSquared == grass->grassEvaluationSize * grass->grassEvaluationSize, "BGSGrassManager::grassEvaluationSizeSquared", [&] {
                    return std::format("{}, the size is {}", grass->grassEvaluationSizeSquared, grass->grassEvaluationSize);
                });
                a_tally.that(grass->grassEvaluationRadius == static_cast<std::uint32_t>(grass->grassEvaluationSize * 128), "BGSGrassManager::grassEvaluationRadius", [&] {
                    return std::format("{}, the size is {}", grass->grassEvaluationRadius, grass->grassEvaluationSize);
                });
                for (const auto* shape : grass->attachQueue) {
                    a_tally.isA(shape, { "TriShape" }, "BGSGrassManager::attachQueue");
                }
            }
            if (const auto* faces = RE::BSFaceGenManager::GetSingleton()) {
                a_tally.isFlag(faces->emotions, "BSFaceGenManager::emotions");
                a_tally.isFlag(faces->proceduralEyeBlinking, "BSFaceGenManager::proceduralEyeBlinking");
                a_tally.isFlag(faces->playerIsGeneratingTextures, "BSFaceGenManager::playerIsGeneratingTextures");
            }
            if (const auto* films = RE::MoviePlayer::GetSingleton()) {
                a_tally.that(films->threadPriority >= 0 && films->threadPriority <= 5, "MoviePlayer::threadPriority", [&] {
                    return std::to_string(films->threadPriority);
                });
                a_tally.isFlag(films->useThreadLoadedMovie, "MoviePlayer::useThreadLoadedMovie");
                a_tally.isFlag(films->waitingForSequenceToEnd, "MoviePlayer::waitingForSequenceToEnd");
                a_tally.isFlag(films->stopSequence, "MoviePlayer::stopSequence");
                a_tally.isFlag(films->letterBoxed, "MoviePlayer::letterBoxed");
                a_tally.isFlag(films->loop, "MoviePlayer::loop");
                a_tally.isFlag(films->openSignaled, "MoviePlayer::openSignaled");
            }
            if (auto* pathing = RE::BSPathing::GetSingleton(); className(pathing) == "Pathing") {
                const auto& own = *static_cast<const RE::Pathing*>(pathing);
                a_tally.that(own.recentCells.size() < 10000 && own.recentCells.size() <= own.recentCells.capacity(), "Pathing::recentCells");
                a_tally.that(own.expiredNavmeshes.size() < 10000, "BSPathing::expiredNavmeshes");
                for (const auto& entry : own.recentCells) {
                    a_tally.isA(entry.second.get(), { "PathingCell" }, "Pathing::recentCells, their cells");
                }
            }
            if (const auto* caster = RE::ViewCaster::GetSingleton()) {
                a_tally.isFlag(caster->hasPickContactPoint, "ViewCasterBase::hasPickContactPoint");
                a_tally.isA(caster->sphereShape.get(), { "hknpSphereShape" }, "ViewCaster::sphereShape");
            }
            if (const auto* combat = RE::CombatManager::GetSingleton()) {
                std::uint32_t members = 0;
                for (const auto* group : combat->groups) {
                    members += group ? group->members.size() : 0;
                }
                // a member whose actor was deleted first is never counted down: until the next load the count can only be too high
                if (combat->memberCount <= members) {
                    a_tally.that(combat->memberCount == members, "CombatManager::memberCount", [&] {
                        return std::format("{}, the groups have {}", combat->memberCount, members);
                    });
                }
            }
            if (const auto* system = RE::BSSystemUtility::QInstance()) {
                const std::string_view title(system->titleName, strnlen(system->titleName, sizeof(system->titleName)));
                a_tally.that(title.empty() && !system->titleNetworkID && !system->titleNetworkSignature, "BSSystemUtility::titleName", [&] {
                    return std::string(title);
                });
            }
        }

        Step systems(Context& ctx)
        {
            Tally tally;
            const auto& memory = RE::MemoryManager::GetSingleton();
            for (std::uint16_t i = 0; memory.heaps && i < memory.numHeaps; ++i) {
                heap(tally, memory.heaps[i]);
            }
            heap(tally, memory.defaultHeap);
            singletons(tally);
            return tally.result(ctx);
        }

        /**
         * A package's procedure tree, from an item down.
         */
        void procedureTree(Tally& a_tally, const RE::IProcedureTreeItem* a_item, const int a_depth = 0)
        {
            const auto name = className(a_item);
            if (!a_item || a_depth > 8) {
                return;
            }
            if (name == "BGSProcedureTreeProcedure") {
                const auto* procedure = static_cast<const RE::BGSProcedureTreeProcedure*>(a_item)->procedure;
                a_tally.isA(procedure, { "BGSProcedure" }, "BGSProcedureTreeProcedure::procedure", false);
                return;
            }
            if (!name.starts_with("BGSProcedureTree")) {
                return;
            }
            for (const auto* child : static_cast<const RE::BGSProcedureTreeBranch*>(a_item)->children) {
                a_tally.isA(child, { "BGSProcedureTree" }, "BGSProcedureTreeBranch::children", false);
                procedureTree(a_tally, child, a_depth + 1);
            }
            if (name == "BGSProcedureTreeSimultaneous") {
                a_tally.isFlag(static_cast<const RE::BGSProcedureTreeSimultaneous*>(a_item)->requireAllChildrenToComplete,
                    "BGSProcedureTreeSimultaneous::requireAllChildrenToComplete");
            }
        }

        Step packages(Context& ctx)
        {
            Tally tally;
            const auto place = [&](const RE::PackageLocation* a_place, const std::string_view a_member) {
                tally.isA(a_place, { "PackageLocation" }, a_member);
            };
            forEachForm<RE::TESPackage>([&](RE::TESPackage& a_package) {
                const auto* data = a_package.packData;
                const auto name = className(data);
                if (name == "TESCustomPackageData") {
                    procedureTree(tally, static_cast<const RE::TESCustomPackageData*>(data)->procedureTree);
                } else if (name == "TESAmbushPackageData") {
                    place(static_cast<const RE::TESAmbushPackageData*>(data)->ambushLocation, "TESAmbushPackageData::ambushLocation");
                } else if (name == "TESEatPackageData") {
                    place(static_cast<const RE::TESEatPackageData*>(data)->searchLocation, "TESEatPackageData::searchLocation");
                } else if (name == "TESUseItemPackageData") {
                    place(static_cast<const RE::TESUseItemPackageData*>(data)->searchLocation, "TESUseItemPackageData::searchLocation");
                } else if (name == "TESEscortPackageData") {
                    place(static_cast<const RE::TESEscortPackageData*>(data)->searchLocation, "TESEscortPackageData::searchLocation");
                } else if (name == "TESUseWeaponPackageData") {
                    const auto& own = *static_cast<const RE::TESUseWeaponPackageData*>(data);
                    tally.that(own.volleyShotsMin <= own.volleyShotsMax && own.volleyWaitMin <= own.volleyWaitMax, "TESUseWeaponPackageData::volleyShotsMin", [&] {
                        return std::format("{} to {}, wait {} to {}", own.volleyShotsMin, own.volleyShotsMax, own.volleyWaitMin, own.volleyWaitMax);
                    });
                } else if (name == "TESDialoguePackageData") {
                    const auto type = static_cast<const RE::TESDialoguePackageData*>(data)->triggerType;
                    tally.that(type < 16, "TESDialoguePackageData::triggerType", [&] {
                        return std::to_string(type);
                    });
                }
            });
            return tally.result(ctx);
        }

        void sound(Tally& a_tally, const RE::BGSSoundDescriptor* a_descriptor)
        {
            const auto name = className(a_descriptor);
            if (!a_descriptor) {
                return;
            }
            a_tally.isA(a_descriptor->category, { "BGSSoundCategory" }, "BGSSoundDescriptor::category");
            if (name == "BGSStandardSoundDef") {
                const auto& own = *static_cast<const RE::BGSStandardSoundDef*>(a_descriptor);
                a_tally.isA(own.outputModel, { "BGSSoundOutput" }, "BGSStandardSoundDef::outputModel");
                a_tally.that(own.lastResolvedTo == 0xFFFFFFFF || own.lastResolvedTo < 1000, "BGSStandardSoundDef::lastResolvedTo", [&] {
                    return std::to_string(own.lastResolvedTo);
                });
            } else if (name == "BGSAutoWeaponSoundDef") {
                a_tally.isA(static_cast<const RE::BGSAutoWeaponSoundDef*>(a_descriptor)->baseDescriptor, { "BGSSoundDescriptorForm" }, "BGSAutoWeaponSoundDef::baseDescriptor");
            }
        }

        void music(Tally& a_tally, const RE::BGSMusicTrack* a_track)
        {
            const auto name = className(a_track);
            if (name == "BGSMusicSingleTrack") {
                const auto& own = *static_cast<const RE::BGSMusicSingleTrack*>(a_track);
                a_tally.that(own.nextCuePoint < 1000, "BGSMusicSingleTrack::nextCuePoint", [&] {
                    return std::to_string(own.nextCuePoint);
                });
            } else if (name == "BGSMusicPaletteTrack") {
                const auto& own = *static_cast<const RE::BGSMusicPaletteTrack*>(a_track);
                a_tally.that(isAmount(own.trackDuration) && own.trackDuration < 7200.0F && isAmount(own.fadeOut) && own.fadeOut < 600.0F,
                    "BGSMusicPaletteTrack::trackDuration",
                    [&] {
                        return std::format("{} s, fades out in {} s", own.trackDuration, own.fadeOut);
                    });
                for (const auto index : own.trackIndices) {
                    a_tally.that(index >= -1 && index < 1000, "BGSMusicPaletteTrack::trackIndices", [&] {
                        return std::to_string(index);
                    });
                }
            }
        }

        /**
         * Sounds, music, the grass of regions, and the one value of perk entries.
         */
        Step forms(Context& ctx)
        {
            Tally tally;
            forEachForm<RE::BGSSoundDescriptorForm>([&](RE::BGSSoundDescriptorForm& a_form) {
                sound(tally, a_form.impl);
            });
            forEachForm<RE::BGSMusicTrackFormWrapper>([&](RE::BGSMusicTrackFormWrapper& a_form) {
                music(tally, a_form.trackImpl);
            });
            forEachForm<RE::TESRegion>([&](RE::TESRegion& a_region) {
                if (!a_region.dataList) {
                    return;
                }
                for (const auto* data : a_region.dataList->data) {
                    const auto name = className(data);
                    if (name == "TESRegionDataGrass") {
                        const auto* list = static_cast<const RE::TESRegionDataGrass*>(data)->objects;
                        std::uint32_t count = 0;
                        if (!list) {
                            continue;
                        }
                        for (const auto* object : *list) {
                            if (object) {
                                ++count;
                                tally.isA(object->grass, { "TESGrass" }, "TESRegionGrassObject::grass");
                                tally.isA(object->parent, { "TESLandTexture" }, "TESRegionGrassObject::parent");
                            }
                        }
                        tally.that(list->count == count, "TESRegionGrassObjectList::count", [&] {
                            return std::format("{}, the list has {}", list->count, count);
                        });
                    } else if (name == "TESRegionDataLandscape") {
                        tally.isA(static_cast<const RE::TESRegionDataLandscape*>(data)->icon, { "TESTexture", "TESIcon" }, "TESRegionDataLandscape::icon");
                    }
                }
            });
            forEachForm<RE::BGSPerk>([&](RE::BGSPerk& a_perk) {
                for (const auto* entry : a_perk.perkEntries) {
                    if (className(entry) != "BGSEntryPointPerkEntry") {
                        continue;
                    }
                    const auto* data = static_cast<const RE::BGSEntryPointPerkEntry*>(entry)->functionData;
                    if (className(data) == "BGSEntryPointFunctionDataOneValue") {
                        const float value = static_cast<const RE::BGSEntryPointFunctionDataOneValue*>(data)->value;
                        tally.that(std::isfinite(value) && std::abs(value) < 1.0e6F, "BGSEntryPointFunctionDataOneValue::value", [&] {
                            return std::to_string(value);
                        });
                    }
                }
            });
            return tally.result(ctx);
        }
    }

    REBENCH_PROBE("R32", "layouts-script-functions", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the functions of every linked script type: the engine's native stubs against their own getters, an auto property's two functions against the property",
        },
        scriptFunctions);

    REBENCH_PROBE("R32", "layouts-systems", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the heaps against their getters, and the singletons of water, grass, faces, films, paths, combat and the look caster",
        },
        systems);

    REBENCH_PROBE("R32", "layouts-procedure-trees", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = {},
            .frameBudget = 5,
            .description = "the procedure tree of every custom package down to its procedures, and the places in the data of the older kinds of package",
        },
        packages);

    REBENCH_PROBE("R32", "layouts-sounds-regions", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = {},
            .frameBudget = 5,
            .description = "sound descriptors and music tracks by class, the grass of regions with its counts, the value of perk entries",
        },
        forms);
}
