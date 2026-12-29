// Probes on actors of the probe's own: attack states, process levels, and the equip code,
// watched with the actor's state before and after each call.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/TESBoundObjects.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_common.h"
#include "core/probes/R38_people.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r38_actors
{
    namespace
    {
        using namespace r38;
        using d_common::placeSettler;
        using d_common::RAIDER;
        using d_common::removeSettler;

        constexpr auto ANY_STACK = static_cast<std::uint32_t>(-1);

        // ------------------------------------------------------------------------------------ the attack state and the process level

        struct StateRun
        {
            Phase phase;
            Tally tally;
            RE::ObjectRefHandle handle;
            RE::TESObjectWEAP* gun = nullptr;
        };

        /**
         * Puts a state in the equipped weapon's data and another in the actor's melee bits: GetAttackState has to give the first for the
         * weapon's slot and the second for a slot without a weapon. A getter of one of the two, or one that ignores the slot, fails.
         */
        void judgeAttackState(Tally& a_tally, RE::Actor& a_actor, RE::EquippedItem& a_item)
        {
            auto* data = static_cast<RE::EquippedWeaponData*>(a_item.data.get());
            auto& bits = static_cast<RE::ActorState&>(a_actor);
            const auto weaponBefore = data->attackState;
            const auto meleeBefore = bits.meleeAttackState;
            RE::BGSEquipIndex empty;
            empty.index = 7;
            for (const auto& [weapon, melee] : { std::pair{ 9, 3 }, std::pair{ 12, 5 }, std::pair{ 0, 1 } }) {
                data->attackState = static_cast<RE::ATTACK_STATE_ENUM>(weapon);
                bits.meleeAttackState = static_cast<std::uint32_t>(melee);
                const auto armed = std::to_underlying(a_actor.GetAttackState(a_item.equipIndex));
                const auto unarmed = std::to_underlying(a_actor.GetAttackState(empty));
                a_tally.check("Actor::GetAttackState", armed == weapon && unarmed == melee, [&] {
                    return std::format("{} for the weapon in state {}, {} for an empty slot in melee state {}", armed, weapon, unarmed, melee);
                });
            }
            data->attackState = weaponBefore;
            bits.meleeAttackState = meleeBefore;
        }

        /**
         * Moves the actor down a level and back: after each, the process has to say so and the lists of the levels have to have moved his
         * handle from the one to the other. A setter of the byte alone, or a level that isn't ChangeProcessLevel's argument, fails.
         */
        void judgeProcessLevel(Tally& a_tally, RE::Actor& a_actor)
        {
            auto* lists = RE::ProcessLists::GetSingleton();
            const auto handle = a_actor.GetActorHandle();
            const auto isIn = [&](const std::int32_t a_level) {
                const auto* list = lists->allProcesss[a_level];
                return list && std::ranges::find(*list, handle) != list->end();
            };
            const std::int32_t before = a_actor.currentProcess->processLevel;
            if (before != 0 || !isIn(0)) {
                return;
            }
            for (const std::int32_t level : { 1, 0 }) {
                a_actor.ChangeProcessLevel(level);
                const std::int32_t now = a_actor.currentProcess ? a_actor.currentProcess->processLevel : -1;
                const bool isMoved = isIn(level) && !isIn(1 - level);
                a_tally.check("Actor::ChangeProcessLevel", now == level && isMoved, [&] {
                    return std::format("asked for level {}: the process is at {}, his handle is {} that level's list", level, now, isIn(level) ? "in" : "not in");
                });
            }
        }

        Step states(Context& ctx)
        {
            auto& run = ctx.state<StateRun>();
            if (run.phase.at == 0) {
                run.gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x4822);
                run.handle = placeSettler(ctx);
                return run.gun && run.handle ? run.phase.to(ctx, 1) : Step::fail("no settler or no 10mm pistol");
            }
            const auto actor = loadedActor(run.handle);
            const auto end = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            if (!actor) {
                return run.phase.waited(ctx) < 400 ? Step::next() : end(Step::fail("the settler never loaded"));
            }
            if (run.phase.at == 1) {
                if (run.phase.waited(ctx) < 30) {
                    return Step::next();
                }
                give(*actor, *run.gun);
                const RE::BGSObjectInstance instance{ run.gun, nullptr };
                RE::ActorEquipManager::GetSingleton()->EquipObject(actor.get(), instance, ANY_STACK, 1, nullptr, false, false, false, true, false);
                return run.phase.to(ctx, 2);
            }
            auto* item = equippedItem(*actor, run.gun);
            if (!item || !item->data) {
                return run.phase.waited(ctx) < 400 ? Step::next() : end(Step::fail("the settler never held the pistol"));
            }
            judgeAttackState(run.tally, *actor, *item);
            judgeProcessLevel(run.tally, *actor);
            return end(run.tally.result(ctx));
        }

        REBENCH_PROBE("R38", "actors-states", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1000,
                .description = "a settler of the probe's own: attack states put in his weapon's data and in his melee bits, read back by slot; his process level "
                               "changed and back, seen in the process lists",
            },
            [](Context& ctx) -> Step {
                return states(ctx);
            });

        // ------------------------------------------------------------------------------------ the equip code, before and after

        /**
         * What one watch saw of the probe's actor: the calls whose effect came between the call's start and its return, and the first that
         * was wrong. Written by whatever thread the engine calls on.
         */
        struct Effect
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uint32_t> effects{ 0 };
            std::mutex lock;
            std::string wrong;

            void fail(std::string a_why)
            {
                const std::scoped_lock guard(lock);
                if (wrong.empty()) {
                    wrong = std::move(a_why);
                }
            }
        };

        /**
         * What the watches are looking at. They stay for the session, so this does as well; the actor is null while no probe runs.
         */
        struct EquipScene
        {
            std::atomic<RE::Actor*> actor{ nullptr };
            std::atomic<const RE::TESObjectWEAP*> enchanted{ nullptr };
            std::atomic<const RE::TESObjectWEAP*> queued{ nullptr };
            Effect equip;
            Effect enchantment;
            Effect poll;
            Effect addOn;
        };

        EquipScene& scene()
        {
            static EquipScene state;
            return state;
        }

        // what the calls running on this thread found before the original ran
        thread_local const RE::TESForm* equipObject = nullptr;
        thread_local bool wasWorn = false;
        thread_local bool hadSpell = false;
        thread_local bool wasQueuedWorn = false;

        bool hasSelected(const RE::Actor& a_actor, const RE::MagicItem* a_spell)
        {
            return std::ranges::find(a_actor.selectedSpell, a_spell) != std::end(a_actor.selectedSpell);
        }

        /**
         * ActorEquipManager::Equip(manager, actor, object by value, params): the object is freed by the call, so it is read before it. The
         * stack it equips has to go from not worn to worn while it runs, and the answer has to say whether it is.
         */
        void watchEquip(re::Watch& a_watch)
        {
            a_watch.setBefore([](const re::WatchCall& a_call) {
                const auto* object = reinterpret_cast<const RE::BGSObjectInstance*>(a_call.args[2]);
                equipObject = object ? object->object : nullptr;
                const auto* actor = scene().actor.load();
                wasWorn = actor && isWorn(*actor, equipObject);
            });
            a_watch.setAfter([](const re::WatchCall& a_call) {
                auto* actor = scene().actor.load();
                if (!actor || a_call.args[1] != reinterpret_cast<std::uint64_t>(actor) || !equipObject || equipObject->GetFormType() != RE::ENUM_FORM_ID::kWEAP) {
                    return;
                }
                auto& effect = scene().equip;
                ++effect.calls;
                const bool answer = (a_call.result & 0xFF) != 0;
                const bool worn = isWorn(*actor, equipObject);
                if (answer != worn) {
                    effect.fail(std::format("answers {} for {:08X}, which is {} after it", answer, equipObject->GetFormID(), worn ? "worn" : "not worn"));
                } else if (worn && !wasWorn) {
                    ++effect.effects;
                }
            });
        }

        /**
         * Actor::SetupWeaponEnchantment(actor, instance, slot index): the weapon's own enchantment is none of the actor's selected spells
         * before it and one after it.
         */
        void watchEnchantment(re::Watch& a_watch)
        {
            a_watch.setBefore([](const re::WatchCall&) {
                const auto* actor = scene().actor.load();
                const auto* weapon = scene().enchanted.load();
                hadSpell = actor && weapon && hasSelected(*actor, weapon->formEnchanting);
            });
            a_watch.setAfter([](const re::WatchCall& a_call) {
                auto* actor = scene().actor.load();
                const auto* weapon = scene().enchanted.load();
                const auto* instance = reinterpret_cast<const RE::BGSObjectInstance*>(a_call.args[1]);
                if (!actor || !weapon || a_call.args[0] != reinterpret_cast<std::uint64_t>(actor) || !instance || instance->object != weapon) {
                    return;
                }
                auto& effect = scene().enchantment;
                ++effect.calls;
                if (!hasSelected(*actor, weapon->formEnchanting)) {
                    effect.fail("the weapon's enchantment isn't among the actor's selected spells after it");
                } else if (!hadSpell) {
                    ++effect.effects;
                }
            });
        }

        /**
         * Actor::PollItemEquip(actor, force): the call that turns the queued weapon from not worn to worn did it.
         */
        void watchPoll(re::Watch& a_watch)
        {
            a_watch.setBefore([](const re::WatchCall&) {
                const auto* actor = scene().actor.load();
                const auto* weapon = scene().queued.load();
                wasQueuedWorn = !actor || !weapon || isWorn(*actor, weapon);
            });
            a_watch.setAfter([](const re::WatchCall& a_call) {
                auto* actor = scene().actor.load();
                const auto* weapon = scene().queued.load();
                if (!actor || !weapon || a_call.args[0] != reinterpret_cast<std::uint64_t>(actor)) {
                    return;
                }
                auto& effect = scene().poll;
                ++effect.calls;
                if (!wasQueuedWorn && isWorn(*actor, weapon)) {
                    ++effect.effects;
                }
            });
        }

        /**
         * BipedAnim::LoadAndAttachAddOn(model, slot, reference, biped, parent): the node it gives hangs under the parent it was given.
         */
        void watchAddOn(re::Watch& a_watch)
        {
            a_watch.setAfter([](const re::WatchCall& a_call) {
                const auto* node = reinterpret_cast<const RE::NiAVObject*>(a_call.result);
                const auto* parent = reinterpret_cast<const RE::NiAVObject*>(a_call.args[4]);
                auto& effect = scene().addOn;
                ++effect.calls;
                if (!a_call.args[0] || !a_call.args[2]) {
                    if (node) {
                        effect.fail("a node without a model or a reference");
                    }
                    return;
                }
                if (!node || !parent) {
                    return;
                }
                const auto* above = static_cast<const RE::NiAVObject*>(node->parent);
                for (int i = 0; above && above != parent && i < 64; ++i) {
                    above = above->parent;
                }
                if (above == parent) {
                    ++effect.effects;
                } else {
                    effect.fail("the node it gives isn't under the parent it was given");
                }
            });
        }

        /**
         * Installs the four watches; the bytes are each function's first ones on 1.10.163, 1.10.984, 1.11.x and VR.
         */
        void watchEquipCode(Context& ctx)
        {
            const REL::Relocation<std::uintptr_t> equip{ REL::RelocationID(1474878, 2231415) };
            const REL::Relocation<std::uintptr_t> enchantment{ REL::VariantID(703865, 2231286, 0xE66960) };
            const REL::Relocation<std::uintptr_t> poll{ REL::RelocationID(612104, 2230558) };
            const REL::Relocation<std::uintptr_t> addOn{ REL::RelocationID(243985, 2194371) };
            const std::vector<re::WatchSpec> specs{
                { .binding = "ActorEquipManager::Equip", .function = equip.address(), .prologues = { "4C894C2420", "488BC44C894018", "488BC44C894018", "4C894C2420" } },
                { .binding = "Actor::SetupWeaponEnchantment", .function = enchantment.address(), .prologues = { "4489442418", "4053554156", "4053554156", "4489442418" } },
                { .binding = "Actor::PollItemEquip",
                    .function = poll.address(),
                    .prologues = { "40555357488D6C24B9", "40555357488D6C24B9", "40555357488D6C24B9", "40555357488D6C24B9" } },
                { .binding = "BipedAnim::LoadAndAttachAddOn", .function = addOn.address(), .prologues = { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" } },
            };
            const auto watches = d_common::installAll(ctx, specs);
            watchEquip(*watches[0]);
            watchEnchantment(*watches[1]);
            watchPoll(*watches[2]);
            watchAddOn(*watches[3]);
        }

        struct EquipRun
        {
            Phase phase;
            Tally tally;
            RE::ObjectRefHandle handle;
            RE::TESObjectWEAP* enchanted = nullptr;
            RE::TESObjectWEAP* plain = nullptr;
        };

        /**
         * Counts a watch's effects as checks. Calls without any effect prove nothing, so they are left out and the binding isn't judged.
         */
        void judgeEffect(Tally& a_tally, Context& ctx, const std::string& a_binding, Effect& a_effect)
        {
            const std::scoped_lock guard(a_effect.lock);
            ctx.note(a_binding + " calls", std::format("{} on the probe's actor, {} with the effect", a_effect.calls.load(), a_effect.effects.load()));
            if (!a_effect.wrong.empty()) {
                a_tally.check(a_binding, false, [&] {
                    return a_effect.wrong;
                });
            } else if (a_effect.effects > 0) {
                a_tally.check(a_binding, true);
            } else {
                ctx.note(a_binding, "0 ok, not judged: no call changed anything");
            }
        }

        Step equipping(Context& ctx)
        {
            auto& run = ctx.state<EquipRun>();
            if (run.phase.at == 0) {
                r32_common::forEachForm<RE::TESObjectWEAP>([&](RE::TESObjectWEAP& a_weapon) {
                    // the smallest form ID, so every run takes the same one
                    if (a_weapon.formEnchanting && (a_weapon.GetFormID() >> 24) == 0 && a_weapon.GetPlayable(nullptr) &&
                        (!run.enchanted || a_weapon.GetFormID() < run.enchanted->GetFormID())) {
                        run.enchanted = &a_weapon;
                    }
                });
                run.plain = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x24F55);
                if (!run.enchanted || !run.plain) {
                    return Step::skip("no enchanted weapon in the main plugin");
                }
                ctx.note("weapons", std::format("enchanted {:08X}, queued {:08X}", run.enchanted->GetFormID(), run.plain->GetFormID()));
                watchEquipCode(ctx);
                run.handle = placeSettler(ctx);
                return run.handle ? run.phase.to(ctx, 1) : Step::fail("no settler was placed");
            }
            const auto end = [&](Step a_step) {
                scene().actor = nullptr;
                removeSettler(ctx, run.handle);
                return a_step;
            };
            const auto actor = loadedActor(run.handle);
            if (!actor) {
                return run.phase.waited(ctx) < 400 ? Step::next() : end(Step::fail("the settler never loaded"));
            }
            switch (run.phase.at) {
            case 1: {
                if (run.phase.waited(ctx) < 60) {
                    return Step::next();
                }
                for (auto* effect : { &scene().equip, &scene().enchantment, &scene().poll, &scene().addOn }) {
                    const std::scoped_lock guard(effect->lock);
                    effect->calls = 0;
                    effect->effects = 0;
                    effect->wrong.clear();
                }
                give(*actor, *run.enchanted);
                give(*actor, *run.plain);
                scene().enchanted = run.enchanted;
                scene().queued = nullptr;
                scene().actor = actor.get();
                const RE::BGSObjectInstance instance{ run.enchanted, nullptr };
                RE::ActorEquipManager::GetSingleton()->EquipObject(actor.get(), instance, ANY_STACK, 1, nullptr, false, false, false, true, false);
                return run.phase.to(ctx, 2);
            }
            case 2: {
                if (!isWorn(*actor, run.enchanted) || run.phase.waited(ctx) < 60) {
                    return run.phase.waited(ctx) < 300 ? Step::next() : end(Step::fail("the settler never wore the enchanted weapon"));
                }
                // now one the process holds until its files are in: PollItemEquip has to do that equip
                scene().queued = run.plain;
                RE::ObjectEquipParams params;
                params.queueEquip = true;
                params.playEquipSounds = false;
                actor->QueueEquipObject(run.plain, params);
                return run.phase.to(ctx, 3);
            }
            default: {
                if (scene().poll.effects == 0 && run.phase.waited(ctx) < 600) {
                    return Step::next();
                }
                judgeEffect(run.tally, ctx, "ActorEquipManager::Equip", scene().equip);
                judgeEffect(run.tally, ctx, "Actor::SetupWeaponEnchantment", scene().enchantment);
                judgeEffect(run.tally, ctx, "Actor::PollItemEquip", scene().poll);
                judgeEffect(run.tally, ctx, "BipedAnim::LoadAndAttachAddOn", scene().addOn);
                return end(run.tally.result(ctx));
            }
            }
        }

        REBENCH_PROBE("R38", "actors-equip", Safety::Mutating,
            {
                .kind = Kind::Hook,
                .needs = { "world" },
                .frameBudget = 1500,
                .description = "a settler of the probe's own equips an enchanted weapon and then a queued one: what each step of the equip code changed while it ran",
            },
            [](Context& ctx) -> Step {
                return equipping(ctx);
            });
    }
}
