// Probes of answers that hang on one or two things: a base object, a counter, a camera state, a switch of the save manager. Each is
// set, asked for and put back in one frame.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/BGSSaveLoad.h"
#include "RE/Bethesda/PipboyInventoryUtils.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/Settings.h"
#include "RE/Bethesda/Sky.h"
#include "RE/Bethesda/TESAudio.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/TESWaterForm.h"

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_alias.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_answers2
{
    namespace
    {
        using namespace r38;
        using common::fEqual;

        /**
         * The first form of a class a_isWanted takes, by the data handler's own order; null for none.
         */
        template <class T, class F>
        T* firstForm(F&& a_isWanted)
        {
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<T>()) {
                if (form && a_isWanted(*form)) {
                    return form;
                }
            }
            return nullptr;
        }

        // ------------------------------------------------------------------------------------ what follows from a reference's base

        /**
         * One reference of the probe's own, with one base object after another. The answers follow from the base alone, so a neighbour that asks
         * for something else of the reference keeps its answer.
         */
        void judgeBases(Tally& a_tally, RE::TESObjectREFR& a_reference)
        {
            const auto with = [&](RE::TESBoundObject* a_base, const auto& a_ask) {
                if (a_base) {
                    const Swapped base(a_reference.data.objectReference, a_base);
                    a_ask();
                }
            };

            // animated though unseen: an automatic door, or whatever is marked to be updated always
            constexpr std::int8_t AUTOMATIC = 1 << 1;
            constexpr std::uint32_t MUST_UPDATE = 1U << 8;
            const auto mandatory = [&](const bool a_wanted) {
                a_tally.answer("TESObjectREFR::GetHasMandatoryAnimUpdate", a_reference.GetHasMandatoryAnimUpdate(), a_wanted);
            };
            // the mark counts on the base, not on the reference
            auto& marks = a_reference.data.objectReference->formFlags;
            const Swapped flags(marks, marks & ~MUST_UPDATE);
            const Swapped ownFlags(a_reference.formFlags, a_reference.formFlags & ~MUST_UPDATE);
            for (const bool isAutomatic : { true, false }) {
                auto* door = firstForm<RE::TESObjectDOOR>([](const RE::TESObjectDOOR&) {
                    return true;
                });
                if (door) {
                    const Swapped automatic(door->flags, static_cast<std::int8_t>(isAutomatic ? door->flags | AUTOMATIC : door->flags & ~AUTOMATIC));
                    with(door, [&] {
                        mandatory(isAutomatic);
                    });
                }
            }
            {
                mandatory(false);
                const Swapped marked(marks, marks | MUST_UPDATE);
                mandatory(true);
            }

            // kept in every cell's persistent part: the engine's markers, whose form IDs are fixed, and not a plain static
            const auto persists = [&](const bool a_wanted, const RE::TESFormID a_base) {
                a_tally.answer("TESObjectREFR::MustRefPersist", a_reference.MustRefPersist(), a_wanted, [&] {
                    return std::format("with base {:08X}", a_base);
                });
            };
            const auto own = a_reference.data.objectReference->GetFormID();
            persists(false, own);
            constexpr std::array<RE::TESFormID, 9> MARKERS = { 0x4, 0x5, 0x6, 0x10, 0x12, 0x15, 0x1F, 0x34, 0x3B };
            for (const auto id : MARKERS) {
                auto* form = RE::TESForm::GetFormByID(id);
                with(form ? form->As<RE::TESBoundObject>() : nullptr, [&] {
                    persists(true, id);
                });
            }
        }

        /**
         * A quest's alias is taken off the reference that holds it: its entry is there before and gone after, the other aliases' stay. Null and
         * an alias the reference isn't in change nothing.
         */
        void judgeRemoveAlias(Tally& a_tally, const AliasSwap& a_swap, RE::TESObjectREFR& a_reference)
        {
            const std::string binding = "TESObjectREFR::RemoveQuestAlias";
            auto* alias = static_cast<RE::BGSRefAlias*>(&a_swap.record());
            const auto holds = [&] {
                const auto* list = a_reference.extraList.get();
                const auto* held = list ? list->GetByType<RE::ExtraAliasInstanceArray>() : nullptr;
                return held && std::ranges::any_of(held->aliasArray, [&](const RE::BGSRefAliasInstanceData& a_entry) {
                    return a_entry.alias == alias && a_entry.quest == a_swap.quest();
                });
            };
            if (!holds()) {
                return;
            }
            a_reference.RemoveQuestAlias(nullptr);
            for (auto* other : a_swap.quest()->aliases) {
                if (other && other != alias && d_common::className(other) == "BGSRefAlias") {
                    a_reference.RemoveQuestAlias(static_cast<RE::BGSRefAlias*>(other));
                    break;
                }
            }
            a_tally.answer(binding, holds(), true);
            a_reference.RemoveQuestAlias(alias);
            a_tally.answer(binding, holds(), false);
        }

        // ------------------------------------------------------------------------------------ what follows from a record

        /**
         * The Pip-Boy's tabs, by the kind of thing: one form of each kind, on an inventory item of the probe's own without a stack, so neither a
         * favorite nor a quest's. Junk and mods are both misc items and are told apart.
         */
        void judgeTabs(Tally& a_tally)
        {
            constexpr std::uint32_t LOOSE_MOD = 0x80;
            const auto ask = [&](RE::TESBoundObject* a_object, const std::uint32_t a_wanted) {
                if (!a_object) {
                    return;
                }
                Blank<RE::BGSInventoryItem> item;
                item->object = a_object;
                const auto tabs = RE::PipboyInventoryUtils::GetFilterFlag(&*item, nullptr);
                a_tally.check("PipboyInventoryUtils::GetFilterFlag", tabs == a_wanted, [&] {
                    return std::format("{:X} for {:08X}, not {:X}", tabs, a_object->GetFormID(), a_wanted);
                });
            };
            const auto any = [](const auto&) {
                return true;
            };
            ask(firstForm<RE::TESObjectWEAP>(any), 0x2);
            ask(firstForm<RE::TESObjectARMO>(any), 0x4);
            ask(firstForm<RE::AlchemyItem>(any), 0x8);
            ask(firstForm<RE::TESObjectBOOK>(any), 0x280);
            ask(firstForm<RE::TESKey>(any), 0x200);
            ask(firstForm<RE::BGSNote>(any), 0x2200);
            ask(firstForm<RE::TESAmmo>(any), 0x1000);
            const auto isMod = [](const RE::TESObjectMISC& a_misc) {
                return (a_misc.formFlags & LOOSE_MOD) != 0;
            };
            ask(firstForm<RE::TESObjectMISC>(isMod), 0x800);
            ask(firstForm<RE::TESObjectMISC>([&](const RE::TESObjectMISC& a_misc) {
                return !isMod(a_misc) && a_misc.componentData && !a_misc.componentData->empty();
            }),
                0x400);
            ask(firstForm<RE::TESObjectMISC>([&](const RE::TESObjectMISC& a_misc) {
                return !isMod(a_misc) && (!a_misc.componentData || a_misc.componentData->empty());
            }),
                0x200);
        }

        /**
         * The activator a water form stands for: a temporary one of that very water, made once and kept in the form. Two waters have two.
         */
        void judgeProceduralWater(Tally& a_tally)
        {
            const std::string binding = "TESWaterForm::GetProceduralWater";
            constexpr std::uint32_t TEMPORARY = 1U << 14;
            const RE::TESObjectACTI* other = nullptr;
            std::uint32_t asked = 0;
            for (auto* water : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESWaterForm>()) {
                if (!water || asked == 3) {
                    continue;
                }
                ++asked;
                const auto* made = water->GetProceduralWater();
                const bool isItsOwn = made && made->GetFormType() == RE::ENUM_FORM_ID::kACTI && made->waterForm == water && (made->formFlags & TEMPORARY) != 0;
                a_tally.check(binding, isItsOwn && made == water->placeableAutoWater && made == water->GetProceduralWater() && made != other, [&] {
                    return std::format("{:p} for water {:08X}", static_cast<const void*>(made), water->GetFormID());
                });
                other = made;
            }
        }

        // ------------------------------------------------------------------------------------ what follows from a member or a counter

        /**
         * Each with values no neighbour has, both sides of a limit and the turn of a day.
         */
        void judgeMembers(Tally& a_tally)
        {
            {
                Blank<RE::BGSAIOperationsMeter> meter;
                meter->operations = 9;
                meter->operationLimit = 9;
                for (const auto& [done, most] : { std::pair{ 3U, 4U }, std::pair{ 4U, 4U }, std::pair{ 5U, 4U }, std::pair{ 0U, 1U } }) {
                    meter->detectionUpdates = done;
                    meter->detectionUpdateLimit = most;
                    a_tally.answer("BGSAIOperationsMeter::CheckPermissionForUpdateDetection", meter->CheckPermissionForUpdateDetection(), done < most, [&] {
                        return std::format("{} of {}", done, most);
                    });
                }
            }
            {
                // the hours since the weather last changed, over midnight too
                auto& sky = *RE::Sky::GetSingleton();
                for (const auto& [now, then, wanted] : { std::array{ 15.5F, 12.0F, 3.5F }, std::array{ 1.0F, 22.0F, 3.0F } }) {
                    const Swapped hour(sky.currentGameHour, now);
                    const Swapped change(sky.lastWeatherUpdate, then);
                    const float elapsed = sky.GetCurrentWeatherTimeElapsed();
                    a_tally.check("Sky::GetCurrentWeatherTimeElapsed", fEqual(elapsed, wanted), [&] {
                        return std::format("{} hours from {} to {}", elapsed, then, now);
                    });
                }
            }
            {
                // the radio's sounds are paused while anything holds them so; the count is the one the engine's question reads, not the menus'
                auto& count = RE::TESAudio::GetRadioPauseCount();
                for (const std::uint32_t holders : { 0U, 1U, 2U }) {
                    const Swapped held(count, holders);
                    a_tally.answer("TESAudio::QRadioCategoryPaused", RE::TESAudio::QRadioCategoryPaused(), holders != 0);
                    a_tally.answer("TESAudio::GetRadioPauseCount", RE::TESAudio::QRadioCategoryPaused(), holders != 0);
                }
            }
        }

        /**
         * The field of view a camera state starts from: one setting in first person, the other in every other state. Both settings are given
         * values of the probe's.
         */
        void judgeFieldOfView(Tally& a_tally)
        {
            auto* first = RE::GetINISetting("fDefault1stPersonFOV:Display");
            auto* world = RE::GetINISetting("fDefaultWorldFOV:Display");
            auto* camera = RE::PlayerCamera::GetSingleton();
            if (!first || !world || !camera) {
                return;
            }
            const float firstBefore = first->GetFloat();
            const float worldBefore = world->GetFloat();
            first->SetFloat(71.25F);
            world->SetFloat(83.5F);
            for (const auto state : { RE::CameraStates::kFirstPerson, RE::CameraStates::k3rdPerson, RE::CameraStates::kFree }) {
                if (camera->cameraStates[state]) {
                    const Swapped current(camera->currentState, camera->cameraStates[state]);
                    const float view = camera->GetDefaultFOV();
                    a_tally.check("PlayerCamera::GetDefaultFOV", fEqual(view, state == RE::CameraStates::kFirstPerson ? 71.25F : 83.5F), [&] {
                        return std::format("{} in state {}", view, static_cast<std::uint32_t>(state));
                    });
                }
            }
            first->SetFloat(firstBefore);
            world->SetFloat(worldBefore);
        }

        /**
         * Whether a game can be saved or loaded, where it can be now: saving is off by the manager's own switch, loading while it counts down to
         * an operation. Each is asked with the other's reason too, which must not turn it off.
         */
        void judgeSaving(Tally& a_tally)
        {
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            const std::string saving = "BGSSaveLoadManager::IsSavingAllowed";
            const std::string loading = "BGSSaveLoadManager::IsLoadingAllowed";
            if (manager->IsSavingAllowed()) {
                a_tally.answer(saving, true, true);
                const Swapped allowed(manager->savingAllowed, false);
                a_tally.answer(saving, manager->IsSavingAllowed(), false);
            }
            if (manager->IsLoadingAllowed()) {
                {
                    const Swapped allowed(manager->savingAllowed, false);
                    a_tally.answer(loading, manager->IsLoadingAllowed(), true);
                }
                const Swapped delay(manager->saveOperationDelayCounter, 2U);
                a_tally.answer(loading, manager->IsLoadingAllowed(), false);
            }
        }

        REBENCH_PROBE("R38", "answers-members", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "answers that hang on one record, counter, setting or switch: each is set to both sides, asked for and put back in one frame",
            },
            [](Context& ctx) -> Step {
                Tally tally;
                judgeTabs(tally);
                judgeProceduralWater(tally);
                judgeMembers(tally);
                judgeFieldOfView(tally);
                judgeSaving(tally);
                return tally.result(ctx);
            });

        REBENCH_PROBE("R38", "answers-reference", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "a static of the probe's own: what follows from its base object, with one base after another, and a quest's alias taken off it",
            },
            [](Context& ctx) -> Step {
                Tally tally;
                auto* base = firstForm<RE::TESObjectSTAT>([](const RE::TESObjectSTAT& a_static) {
                    return a_static.GetFormID() > 0x800 && a_static.GetModel() && *a_static.GetModel();
                });
                auto spot = RE::PlayerCharacter::GetSingleton()->data.location;
                spot.z += 400.0F;
                const auto handle = base ? f4cf::game::placeInWorld(*base, spot, 0.0F) : RE::ObjectRefHandle();
                const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("no static was placed");
                }
                ctx.ownRef(reference->GetFormID());
                judgeBases(tally, *reference);
                {
                    const AliasSwap swap(handle);
                    if (swap.quest()) {
                        judgeRemoveAlias(tally, swap, *reference);
                    }
                }
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
                return tally.result(ctx);
            });
    }
}
