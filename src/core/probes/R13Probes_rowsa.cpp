// Round 13 (R13), area rowsa: the classes r12 left with a table or layout question. One Safe probe reads every
// VTABLE, RTTI and Ni_RTTI entry the area declares or fixes through the running game's own RTTI. The tables below
// are generated from the 1.10.163 exe.

#include <cstdint>
#include <format>
#include <optional>
#include <regex>
#include <string>
#include <string_view>

#include "REL/Guarded.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::r13_rowsa
{
    namespace
    {
        // MSVC's TypeDescriptor: the type_info vtable pointer, a spare pointer, then the decorated name
        constexpr std::uintptr_t TYPE_DESCRIPTOR_NAME_OFFSET = 0x10;

        /**
         * A decorated name without the hash of an anonymous namespace, which differs per build.
         */
        std::string withoutAnonymousHash(const std::string_view a_decorated)
        {
            static const std::regex hash{ R"(\?A0x[0-9a-fA-F]+@)" };
            return std::regex_replace(std::string{ a_decorated }, hash, "?A0x@");
        }

        /**
         * The offset of the base class a vtable is for, from the vtable's complete object locator.
         */
        std::optional<std::uint32_t> baseOffset(const std::uintptr_t a_vtable)
        {
            const auto locator = REL::guarded_read<std::uintptr_t>(a_vtable - sizeof(std::uintptr_t));
            const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
            return col ? std::optional{ col->offset } : std::nullopt;
        }

        /**
         * Up to 511 characters of a C string in the game's memory, read guarded; nullopt when unreadable.
         */
        std::optional<std::string> readText(std::uintptr_t a_address)
        {
            std::string text;
            for (std::size_t i = 0; i < 511; ++i) {
                const auto c = REL::guarded_read<char>(a_address + i);
                if (!c) {
                    return std::nullopt;
                }
                if (*c == '\0') {
                    return text;
                }
                text.push_back(*c);
            }
            return text;
        }

        /**
         * Counts the entries that are their class's by the game's RTTI, the IDs this runtime lacks, and keeps the first
         * problem. An ID of 0 (no Address Library ID on this runtime, as VR for the classes it lacks) is counted, not read.
         */
        struct Checked
        {
            int vtables = 0;
            int rttis = 0;
            int niRttis = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * Each ID of one VTABLE entry is a vtable of the class `a_decorated` names, the first for the part at 0, the
             * others in order.
             */
            template <class T, std::size_t N>
            void entry(const std::string_view a_decorated, const std::array<T, N>& a_ids)
            {
                std::int64_t last = -1;
                for (std::size_t i = 0; i < N && problem.empty(); ++i) {
                    if (a_ids[i].id() == 0) {
                        ++withoutId;
                        continue;
                    }
                    const std::uintptr_t vtable = a_ids[i].address();
                    const auto name = re::rttiName(&vtable);
                    const auto offset = baseOffset(vtable);
                    if (!name || !offset) {
                        problem = std::format("{}[{}]: ID {} is at no vtable", a_decorated, i, a_ids[i].id());
                    } else if (withoutAnonymousHash(name->decorated) != withoutAnonymousHash(a_decorated)) {
                        problem = std::format("{}[{}]: ID {} is the vtable of {}", a_decorated, i, a_ids[i].id(), name->decorated);
                    } else if (*offset <= last || (i == 0 && *offset != 0)) {
                        problem = std::format("{}[{}]: ID {} is for the base at {:#x}, after {:#x}", a_decorated, i, a_ids[i].id(), *offset, last);
                    } else {
                        last = *offset;
                        ++vtables;
                    }
                }
            }

            /**
             * An RTTI entry is the type descriptor of `a_decorated`.
             */
            void rtti(const std::string_view a_decorated, const REL::RelocationID& a_id)
            {
                if (!problem.empty()) {
                    return;
                }
                if (a_id.id() == 0) {
                    ++withoutId;
                    return;
                }
                const auto name = readText(a_id.address() + TYPE_DESCRIPTOR_NAME_OFFSET);
                if (!name || *name != a_decorated) {
                    problem = std::format("RTTI {}: ID {} holds {}", a_decorated, a_id.id(), name ? *name : "nothing readable");
                } else {
                    ++rttis;
                }
            }

            /**
             * A Ni_RTTI entry is what the class's own GetRTTI (vtable slot 2, `lea rax, [rip+x]; ret`) returns, and its
             * name is the class's.
             */
            template <class T, std::size_t N>
            void niRtti(const std::string_view a_name, const REL::RelocationID& a_id, const std::array<T, N>& a_vtable)
            {
                if (!problem.empty()) {
                    return;
                }
                if (a_id.id() == 0 || a_vtable[0].id() == 0) {
                    ++withoutId;
                    return;
                }
                const auto slot = REL::guarded_read<std::uintptr_t>(a_vtable[0].address() + 2 * sizeof(std::uintptr_t));
                const auto head = slot ? REL::guarded_read<std::uint32_t>(*slot) : std::nullopt;
                const auto disp = slot ? REL::guarded_read<std::int32_t>(*slot + 3) : std::nullopt;
                const auto ret = slot ? REL::guarded_read<std::uint8_t>(*slot + 7) : std::nullopt;
                if (!head || !disp || !ret || (*head & 0xFFFFFF) != 0x058D48 || *ret != 0xC3) {
                    problem = std::format("Ni_RTTI {}: the vtable's slot 2 is not lea rax, [rip+x]; ret", a_name);
                    return;
                }
                const std::uintptr_t own = *slot + 7 + *disp;
                const auto namePtr = REL::guarded_read<std::uintptr_t>(own);
                const auto name = namePtr ? readText(*namePtr) : std::nullopt;
                if (own != a_id.address()) {
                    problem = std::format("Ni_RTTI {}: ID {} is {:#x}, GetRTTI returns {:#x}", a_name, a_id.id(), a_id.address(), own);
                } else if (!name || *name != a_name) {
                    problem = std::format("Ni_RTTI {}: its name is {}", a_name, name ? *name : "unreadable");
                } else {
                    ++niRttis;
                }
            }
        };

        Step checkTables(Context& ctx)
        {
            Checked checked;
            checked.entry(".?AVBSImagespaceShaderRainSplash@@", RE::VTABLE::BSImagespaceShaderRainSplash);
            checked.entry(".?AVBSImagespaceShaderRainSplashDraw@@", RE::VTABLE::BSImagespaceShaderRainSplashDraw);
            checked.entry(".?AVBSImagespaceShaderRainSplashUpdate@@", RE::VTABLE::BSImagespaceShaderRainSplashUpdate);
            checked.entry(".?AVImageSpaceEffectRainSplash@@", RE::VTABLE::ImageSpaceEffectRainSplash);
            checked.entry(".?AVDebrisInstanceData@NVFlex@@", RE::VTABLE::NVFlex__DebrisInstanceData);
            checked.entry(".?AVDebrisInstanceDataOwner@NVFlex@@", RE::VTABLE::NVFlex__DebrisInstanceDataOwner);
            checked.entry(".?AVDebrisInstanceGroup@NVFlex@@", RE::VTABLE::NVFlex__DebrisInstanceGroup);
            checked.entry(".?AVDebrisInstanceGroupPass@NVFlex@@", RE::VTABLE::NVFlex__DebrisInstanceGroupPass);
            checked.entry(".?AVDebrisInstanceManager@NVFlex@@", RE::VTABLE::NVFlex__DebrisInstanceManager);
            checked.entry(".?AVDebrisInstanceNode@NVFlex@@", RE::VTABLE::NVFlex__DebrisInstanceNode);
            checked.entry(".?AVDebrisNode@NVFlex@@", RE::VTABLE::NVFlex__DebrisNode);
            checked.entry(".?AVDebrisRenderer@NVFlex@@", RE::VTABLE::NVFlex__DebrisRenderer);
            checked.entry(".?AVFlexThread@NVFlex@@", RE::VTABLE::NVFlex__FlexThread);
            checked.entry(".?AVFXPartInfo@VatsMenuObj@VATSMenuPrivate@@", RE::VTABLE::VATSMenuPrivate__VatsMenuObj__FXPartInfo);
            checked.entry(".?AVWorkshopMenuPromptRequest@nsWorkshopMenu@@", RE::VTABLE::nsWorkshopMenu__WorkshopMenuPromptRequest);
            checked.entry(".?AVBSEffectShader@@", RE::VTABLE::BSEffectShader);
            checked.entry(".?AVBSWaterShader@@", RE::VTABLE::BSWaterShader);
            checked.entry(".?AVBSImagespaceShaderCopyShadowMapToArray@@", RE::VTABLE::BSImagespaceShaderCopyShadowMapToArray);
            checked.entry(".?AVBSImagespaceShaderModMenuEffect@@", RE::VTABLE::BSImagespaceShaderModMenuEffect);
            checked.entry(".?AVBSImagespaceShaderSunbeams@@", RE::VTABLE::BSImagespaceShaderSunbeams);
            checked.entry(".?AVBGSQueuedObjectInitialLoad@@", RE::VTABLE::BGSQueuedObjectInitialLoad);
            checked.entry(".?AVBGSQueuedObjectUpgrade@@", RE::VTABLE::BGSQueuedObjectUpgrade);
            checked.entry(".?AVBGSQueuedTerrainInitialLoad@@", RE::VTABLE::BGSQueuedTerrainInitialLoad);
            checked.entry(".?AVBSMultiBoundSphere@@", RE::VTABLE::BSMultiBoundSphere);
            checked.entry(".?AVBSMultiBoundCapsule@@", RE::VTABLE::BSMultiBoundCapsule);
            checked.entry(".?AVFutBinaryFileC@@", RE::VTABLE::FutBinaryFileC);
            checked.entry(".?AVBSResourceFaceGenBinaryFile@@", RE::VTABLE::BSResourceFaceGenBinaryFile);
            checked.entry(".?AVBSSystemFileStorage@@", RE::VTABLE::BSSystemFileStorage);
            checked.entry(".?AVCombatMagicItemData@@", RE::VTABLE::CombatMagicItemData);
            checked.entry(".?AVCombatMagicItemSkillChecker@@", RE::VTABLE::CombatMagicItemSkillChecker);
            checked.entry(".?AVGetCostliestEffectFunctor@@", RE::VTABLE::GetCostliestEffectFunctor);
            checked.entry(".?AVGetMagicItemDescriptionFunctor@@", RE::VTABLE::GetMagicItemDescriptionFunctor);
            checked.entry(".?AVHealthDamageFunctor@@", RE::VTABLE::HealthDamageFunctor);
            checked.entry(".?AVLargestAreaFunctor@@", RE::VTABLE::LargestAreaFunctor);
            checked.entry(".?AVLongestDurationFunctor@@", RE::VTABLE::LongestDurationFunctor);
            checked.entry(".?AVMagicItemDataCollector@@", RE::VTABLE::MagicItemDataCollector);
            checked.entry(".?AVHighActorCuller@@", RE::VTABLE::HighActorCuller);
            checked.entry(".?AVLoadGameMagicCasterVisitor@@", RE::VTABLE::LoadGameMagicCasterVisitor);
            checked.entry(".?AVSaveGameMagicCasterVisitor@@", RE::VTABLE::SaveGameMagicCasterVisitor);
            checked.entry(".?AVAudioLoadTask@?A0xc58fb183@@", RE::VTABLE::__AudioLoadTask);
            checked.entry(".?AVAudioLoadForPlaybackTask@@", RE::VTABLE::AudioLoadForPlaybackTask);
            checked.entry(".?AVAudioLoadToCacheTask@@", RE::VTABLE::AudioLoadToCacheTask);
            checked.entry(".?AVCombatDisableActionController@@", RE::VTABLE::CombatDisableActionController);
            checked.entry(".?AVhkDefaultImage@@", RE::VTABLE::hkDefaultImage);
            checked.entry(".?AVDefaultState@LocalMapCamera@@", RE::VTABLE::LocalMapCamera__DefaultState);
            checked.entry(".?AVLocalMapCamera@@", RE::VTABLE::LocalMapCamera);
            checked.entry(".?AVIMemoryManagerFileFactory@@", RE::VTABLE::IMemoryManagerFileFactory);
            checked.entry(".?AVIMovementAvoidanceManager@@", RE::VTABLE::IMovementAvoidanceManager);
            checked.entry(".?AVIMovementFormIDManager@@", RE::VTABLE::IMovementFormIDManager);
            checked.entry(".?AVIStaticAvoidNodeManager@@", RE::VTABLE::IStaticAvoidNodeManager);
            checked.entry(".?AVbhkCharacterCollisionHandler@@", RE::VTABLE::bhkCharacterCollisionHandler);
            checked.entry(".?AVMovementControllerNullDataTracker@@", RE::VTABLE::MovementControllerNullDataTracker);
            checked.entry(".?AVNullPathBuilderTracker@@", RE::VTABLE::NullPathBuilderTracker);
            checked.entry(".?AVProcessListMovementInterface@@", RE::VTABLE::ProcessListMovementInterface);
            checked.entry(".?AVCharacterCollisionHandler@@", RE::VTABLE::CharacterCollisionHandler);
            checked.entry(".?AVMovementAvoidanceManager@@", RE::VTABLE::MovementAvoidanceManager);
            checked.rtti(".?AVBSImagespaceShaderRainSplash@@", RE::RTTI::BSImagespaceShaderRainSplash);
            checked.rtti(".?AVBSImagespaceShaderRainSplashDraw@@", RE::RTTI::BSImagespaceShaderRainSplashDraw);
            checked.rtti(".?AVBSImagespaceShaderRainSplashUpdate@@", RE::RTTI::BSImagespaceShaderRainSplashUpdate);
            checked.rtti(".?AVImageSpaceEffectRainSplash@@", RE::RTTI::ImageSpaceEffectRainSplash);
            checked.rtti(".?AVDebrisInstanceData@NVFlex@@", RE::RTTI::NVFlex__DebrisInstanceData);
            checked.rtti(".?AVDebrisInstanceDataOwner@NVFlex@@", RE::RTTI::NVFlex__DebrisInstanceDataOwner);
            checked.rtti(".?AVDebrisInstanceGroup@NVFlex@@", RE::RTTI::NVFlex__DebrisInstanceGroup);
            checked.rtti(".?AVDebrisInstanceGroupPass@NVFlex@@", RE::RTTI::NVFlex__DebrisInstanceGroupPass);
            checked.rtti(".?AVDebrisInstanceManager@NVFlex@@", RE::RTTI::NVFlex__DebrisInstanceManager);
            checked.rtti(".?AVDebrisInstanceNode@NVFlex@@", RE::RTTI::NVFlex__DebrisInstanceNode);
            checked.rtti(".?AVDebrisNode@NVFlex@@", RE::RTTI::NVFlex__DebrisNode);
            checked.rtti(".?AVDebrisRenderer@NVFlex@@", RE::RTTI::NVFlex__DebrisRenderer);
            checked.rtti(".?AVFlexThread@NVFlex@@", RE::RTTI::NVFlex__FlexThread);
            checked.rtti(".?AVFXPartInfo@VatsMenuObj@VATSMenuPrivate@@", RE::RTTI::VATSMenuPrivate__VatsMenuObj__FXPartInfo);
            checked.rtti(".?AVWorkshopMenuPromptRequest@nsWorkshopMenu@@", RE::RTTI::nsWorkshopMenu__WorkshopMenuPromptRequest);
            checked.niRtti("DebrisInstanceDataOwner", RE::Ni_RTTI::DebrisInstanceDataOwner, RE::VTABLE::NVFlex__DebrisInstanceDataOwner);
            checked.niRtti("DebrisInstanceGroup", RE::Ni_RTTI::DebrisInstanceGroup, RE::VTABLE::NVFlex__DebrisInstanceGroup);
            checked.niRtti("DebrisInstanceNode", RE::Ni_RTTI::DebrisInstanceNode, RE::VTABLE::NVFlex__DebrisInstanceNode);
            checked.niRtti("DebrisNode", RE::Ni_RTTI::DebrisNode, RE::VTABLE::NVFlex__DebrisNode);
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("rtti", std::to_string(checked.rttis));
            ctx.note("ni_rtti", std::to_string(checked.niRttis));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables, {} type descriptors and {} NiRTTIs are their class's; {} IDs this runtime lacks",
                checked.vtables,
                checked.rttis,
                checked.niRttis,
                checked.withoutId));
        }
    }

    // every table entry the area writes, through the running game's RTTI
    REBENCH_PROBE("R13", "rowsa-table-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "The VTABLE, RTTI and Ni_RTTI entries r13's rowsa declares or fixes: each is its class's by the game's RTTI (VR 0 for the 15 classes VR lacks)",
        },
        [](Context& ctx) -> Step {
            return checkTables(ctx);
        });
}
