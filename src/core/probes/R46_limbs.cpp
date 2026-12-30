// A settler of the bench's own: what his armor gives a limb, and how many of the limbs he fights with are crippled. And doors and containers
// of the bench's own: whether all they can do is open and close.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/ActorUtils.h"
#include "RE/Bethesda/ActorValueInfo.h"
#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/CombatFormulas.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/NetImmerse/NiController.h"

#include "core/probes/DCommon.h"
#include "core/probes/R38_people.h"
#include "core/probes/R46_common.h"

namespace re_bench::probe::r46
{
    namespace
    {
        using Info = RE::ActorValueInfo;

        /**
         * What the armor an actor wears over a limb is rated at, added up item by item from his inventory.
         */
        float ratingOver(const RE::Actor& a_actor, const Info* a_limb)
        {
            float sum = 0.0F;
            if (!a_actor.inventoryList) {
                return sum;
            }
            for (auto& item : a_actor.inventoryList->data) {
                auto* armor = item.object ? item.object->As<RE::TESObjectARMO>() : nullptr;
                if (!armor || !item.stackData || !item.stackData->IsEquipped() || !armor->Protects(a_limb, false)) {
                    continue;
                }
                const auto* own = static_cast<const RE::TESObjectARMO::InstanceData*>(item.GetInstanceData(0));
                sum += own ? own->rating : armor->armorData.rating;
                if (own && own->damageTypes) {
                    for (const auto& type : *own->damageTypes) {
                        sum += type.first && type.first->GetFormType() == RE::ENUM_FORM_ID::kDMGT ? static_cast<float>(type.second.i) : 0.0F;
                    }
                }
            }
            return sum;
        }

        /**
         * Each limb's rating is the sum over it, and what is no limb has none.
         */
        void judgeArmor(Checks& a_tally, const RE::Actor& a_settler, const char* a_when)
        {
            constexpr auto BINDING = "ActorUtils::GetEquippedArmorDamageResistance";
            const auto* values = RE::ActorValue::GetSingleton();
            for (const auto* limb : { values->leftAttackCondition, values->rightAttackCondition, values->perceptionCondition, values->enduranceCondition }) {
                const float wanted = ratingOver(a_settler, limb);
                const float given = RE::ActorUtils::GetEquippedArmorDamageResistance(a_settler, limb);
                a_tally.answer(BINDING, given > 0.5F, wanted > 0.5F);
                a_tally.check(BINDING, isNear(given, wanted, 0.01F), [&] {
                    return std::format("{}: {} for a limb whose armor is rated {}", a_when, given, wanted);
                });
            }
            for (const Info* none : { static_cast<const Info*>(values->damageResistance), static_cast<const Info*>(values->health), static_cast<const Info*>(nullptr) }) {
                a_tally.check(BINDING, isNear(RE::ActorUtils::GetEquippedArmorDamageResistance(a_settler, none), 0.0F, 0.01F), "a value that is no limb's has a rating");
            }
        }

        /**
         * How many parts of an actor's body have a condition.
         */
        std::int32_t partsWith(const RE::Actor& a_actor, const Info* a_condition)
        {
            const auto* data = a_actor.GetBodyPartData();
            return data ? static_cast<std::int32_t>(std::ranges::count_if(data->partArray,
                              [&](const RE::BGSBodyPart* a_part) {
                                  return a_part && a_part->data.actorValue == a_condition;
                              }))
                        : 0;
        }

        /**
         * One arm crippled and then the other: only the parts he attacks with count, and a leg doesn't.
         */
        void judgeCrippled(Checks& a_tally, RE::Actor& a_settler)
        {
            constexpr auto BINDING = "CombatFormulas::GetNumCrippledAttackConditions";
            const auto* values = RE::ActorValue::GetSingleton();
            const auto ask = [&](const std::int32_t a_wanted, const char* a_when) {
                const auto given = RE::CombatFormulas::GetNumCrippledAttackConditions(a_settler);
                a_tally.answer(BINDING, given > 0, a_wanted > 0);
                a_tally.check(BINDING, given == a_wanted, [&] {
                    return std::format("{}: {}, not {}", a_when, given, a_wanted);
                });
            };

            struct Limb
            {
                Info* condition;
                float taken = 0.0F;
            };

            std::array limbs{ Limb{ values->rightMobilityCondition }, Limb{ values->leftAttackCondition }, Limb{ values->rightAttackCondition } };
            const auto left = partsWith(a_settler, limbs[1].condition);
            const auto right = partsWith(a_settler, limbs[2].condition);
            const bool isWhole = std::ranges::none_of(limbs, [&](const Limb& a_limb) {
                return a_settler.IsLimbCrippled(a_limb.condition);
            });
            if (left == 0 || right == 0 || !isWhole || a_settler.GetActorValue(*values->ignoreCrippledLimbs) > 0.0F) {
                return a_tally.leave({ BINDING }, "the settler has no whole arms, or doesn't mind them");
            }
            const std::array<std::int32_t, 3> wanted{ 0, left, left + right };
            ask(0, "whole");
            for (std::size_t i = 0; i < limbs.size(); ++i) {
                limbs[i].taken = a_settler.GetActorValue(*limbs[i].condition) + 10.0F;
                a_settler.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *limbs[i].condition, -limbs[i].taken);
                ask(wanted[i], i == 0 ? "a leg crippled" : i == 1 ? "an arm too" : "both arms");
            }
            for (const auto& limb : limbs) {
                a_settler.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *limb.condition, limb.taken);
            }
            ask(0, "healed");
        }

        /**
         * Doors and containers with sequences: one that can do something else than open and close is told apart by its sequences' names.
         */
        void judgeAnimations(Checks& a_tally, const std::vector<RE::ObjectRefHandle>& a_handles)
        {
            constexpr auto BINDING = "BGSOpenCloseForm::HasOnlyOpenCloseAnims";
            const std::array<RE::BSFixedString, 3> openings{ "Open", "Close", "OpenClose" };
            constexpr std::size_t MOST = 3;
            std::size_t yes = 0;
            std::size_t no = 0;
            std::string wrong;
            for (const auto& handle : a_handles) {
                const auto reference = handle ? handle.get() : Reference();
                const auto* body = reference ? reference->Get3D() : nullptr;
                if (!body) {
                    continue;
                }
                const auto* manager = RE::NiControllerManager::GetNiControllerManager(body);
                const bool isOpening = RE::BGSOpenCloseForm::IsOpenCloseForm(reference->GetObjectReference());
                bool may = isOpening && manager && manager->GetSequenceCount() <= MOST;
                std::string names;
                for (std::uint16_t i = 0; manager && i < manager->GetSequenceCount(); ++i) {
                    const auto& sequence = manager->sequenceArray[i];
                    may = may && sequence && std::ranges::contains(openings, sequence->name);
                    names += std::format(" {}", sequence ? sequence->name.c_str() : "none");
                }
                const bool given = RE::BGSOpenCloseForm::HasOnlyOpenCloseAnims(reference.get());
                yes += given ? 1 : 0;
                no += !given && isOpening ? 1 : 0;
                // a thing with only these sequences may still have a controller of its own beside them, and the answer is no then
                if (given && !may) {
                    wrong += std::format("{:08X} does nothing else, with the sequences{}; ", reference->GetObjectReference()->GetFormID(), names);
                }
            }
            if (wrong.empty() && (yes == 0 || no == 0)) {
                // one answer for all of them tells nothing of what it goes by
                return a_tally.leave({ BINDING }, std::format("{} doors and containers only open and close, and {} don't", yes, no));
            }
            a_tally.check(BINDING, wrong.empty(), [&] {
                return wrong;
            });
        }

        struct LimbsState
        {
            RE::ObjectRefHandle settler;
            RE::TESObjectARMO* armor = nullptr;
            Things things;
            std::vector<RE::ObjectRefHandle> handles;
            Phase phase;
        };

        /**
         * Some doors and containers, each with another model, in a row before the player, and one thing that doesn't open.
         */
        void placeThings(Context& a_ctx, LimbsState& a_state)
        {
            constexpr std::size_t OF_EACH = 6;
            constexpr float APART = 220.0F;
            std::vector<RE::TESBoundObject*> bases;
            std::vector<std::string> models;
            const auto collect = [&]<class T>(const std::size_t a_count) {
                std::size_t taken = 0;
                for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<T>()) {
                    const std::string model = form ? form->GetModel() : "";
                    if (taken < a_count && !model.empty() && !std::ranges::contains(models, model)) {
                        models.push_back(model);
                        bases.push_back(form);
                        ++taken;
                    }
                }
            };
            collect.template operator()<RE::TESObjectDOOR>(OF_EACH);
            collect.template operator()<RE::TESObjectCONT>(OF_EACH);
            collect.template operator()<RE::TESObjectMISC>(1);
            for (std::size_t i = 0; i < bases.size(); ++i) {
                a_state.handles.push_back(a_state.things.place(a_ctx, bases[i], ahead(700.0F, (static_cast<float>(i) - 6.0F) * APART)));
            }
        }

        Step limbsStep(Context& ctx)
        {
            constexpr std::uint32_t PATIENCE = 400;
            constexpr std::uint32_t SETTLE = 30;
            auto& state = ctx.state<LimbsState>();
            const auto finish = [&](const Step& a_result) {
                state.things.removeAll(ctx);
                d_common::removeSettler(ctx, state.settler);
                return a_result;
            };
            if (state.phase.at == 0) {
                state.settler = d_common::placeSettler(ctx);
                placeThings(ctx, state);
                return state.phase.to(ctx, 1);
            }
            const auto waited = state.phase.waited(ctx);
            const auto settler = r38::loadedActor(state.settler);
            if (!settler) {
                return waited < PATIENCE ? Step::next() : finish(Step::fail("the settler wasn't loaded"));
            }
            if (waited < SETTLE || (state.phase.at == 1 && !state.things.isLoaded() && waited < PATIENCE)) {
                return Step::next();
            }
            if (state.phase.at == 1) {
                const auto* arm = RE::ActorValue::GetSingleton()->leftAttackCondition;
                constexpr std::uint32_t NOT_PLAYABLE = 0x4;
                // the settler can be a ghoul, who wears the armor of the human race
                const auto* parent = settler->race->armorParentRace;
                const auto* wears = parent ? parent : settler->race;
                state.armor = findForm<RE::TESObjectARMO>([&](RE::TESObjectARMO& a_armor) {
                    return a_armor.armorData.rating > 0 && a_armor.formRace == wears && (a_armor.formFlags & NOT_PLAYABLE) == 0 && a_armor.Protects(arm, true);
                });
                if (!state.armor) {
                    return finish(Step::fail("the game has no armor for an arm"));
                }
                r38::give(*settler, *state.armor);
                return state.phase.to(ctx, 2);
            }
            if (state.phase.at == 2) {
                Checks before;
                judgeArmor(before, *settler, "before");
                if (before.isWrong()) {
                    return finish(before.result(ctx));
                }
                const RE::BGSObjectInstance instance{ state.armor, nullptr };
                RE::ActorEquipManager::GetSingleton()->EquipObject(settler.get(), instance, 0, 1, nullptr, false, false, false, true, false);
                return state.phase.to(ctx, 3);
            }
            Checks tally;
            if (r38::isWorn(*settler, state.armor)) {
                judgeArmor(tally, *settler, "with the armor on");
            } else {
                tally.leave({ "ActorUtils::GetEquippedArmorDamageResistance" }, "the settler doesn't put the armor on");
            }
            judgeCrippled(tally, *settler);
            judgeAnimations(tally, state.handles);
            return finish(tally.result(ctx));
        }

        REBENCH_PROBE("R46", "own-limbs", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 900,
                .description = "What an own settler's armor gives each limb, how many of the limbs he fights with are crippled, and which of the bench's doors and containers only "
                               "open and close" },
            limbsStep);
    }
}
