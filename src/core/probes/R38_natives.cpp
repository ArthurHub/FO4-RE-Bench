// Probes of the functions behind the script natives and of the script VM's look-ups: called as a script would, seen by what they leave
// in the world.

#include <algorithm>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/ActorUtils.h"
#include "RE/Bethesda/BSScript/IFunction.h"
#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"
#include "RE/Bethesda/BSScript/ObjectTypeInfo.h"
#include "RE/Bethesda/BSScript/PropertyTypeInfo.h"
#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/GameScript.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_common.h"
#include "core/probes/R38_people.h"

namespace re_bench::probe::r38_natives
{
    namespace
    {
        using namespace r38;
        using common::fEqual;
        using d_common::placeSettler;
        using d_common::removeSettler;
        using r32_common::forEachForm;

        // the stack ID of no script: the natives here only write it into an error
        constexpr std::uint32_t NO_STACK = 0;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr RE::TESFormID BOBBY_PIN = 0xA;

        RE::BSScript::IVirtualMachine* machine()
        {
            auto* game = RE::GameVM::GetSingleton();
            return game ? game->GetVM().get() : nullptr;
        }

        // ------------------------------------------------------------------------------------------------------- the VM

        /**
         * A function looked up in a type, its parents and none of them; then what it takes, held against calls with too many arguments.
         */
        void judgeMethods(Tally& a_tally, RE::BSScript::Internal::VirtualMachine& a_vm)
        {
            const std::string binding = "BSScript::Internal::VirtualMachine::GetMethod";
            RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> actor;
            if (!a_vm.GetScriptObjectType(RE::BSFixedString("Actor"), actor) || !actor) {
                return;
            }
            const RE::BSFixedString noState("");
            RE::BSTSmartPointer<RE::BSScript::IFunction> kept;

            struct Case
            {
                const char* function;
                const char* owner;
            };

            // the owner says how far up it looked; the function's own name and type come from its own virtual functions
            for (const auto& [name, owner] :
                { Case{ "IsDead", "Actor" }, Case{ "GetDistance", "ObjectReference" }, Case{ "GetFormID", "Form" }, Case{ "REBenchHasNoSuch", nullptr } }) {
                RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> found;
                RE::BSTSmartPointer<RE::BSScript::IFunction> function;
                const bool isFound = a_vm.GetMethod(actor, RE::BSFixedString(name), noState, found, function);
                const bool isRight = !owner ? !function
                                            : found && function && _stricmp(found->GetName(), owner) == 0 && _stricmp(function->GetName().c_str(), name) == 0 &&
                                                  _stricmp(function->GetObjectTypeName().c_str(), owner) == 0;
                a_tally.answer(binding, isFound, owner != nullptr, [&] {
                    return std::string(name);
                });
                a_tally.check(binding, isRight, [&] {
                    return std::format("{} is found in {}", name, found ? found->GetName() : "no type");
                });
                kept = function && !kept ? function : kept;
            }
            if (!kept) {
                return;
            }
            const std::string validate = "BSScript::Internal::ValidateSignatureAndFixupNones";
            const auto takes = kept->GetParamCount();
            for (const std::uint32_t extra : { 0U, 1U }) {
                RE::BSScrapArray<RE::BSScript::Variable> arguments(takes + extra);
                std::array<char, 200> error{};
                error[0] = 'x';
                const bool isValid = RE::BSScript::Internal::ValidateSignatureAndFixupNones(kept, arguments, error.data(), static_cast<std::uint32_t>(error.size()));
                // the count decides, and only a refusal leaves a text: a wrong order of the buffer and its size leaves the x
                a_tally.answer(validate, isValid, extra == 0, [&] {
                    return std::string(error.data());
                });
                a_tally.check(validate, extra == 0 ? error[0] == '\0' : error[0] != '\0' && error[0] != 'x', [&] {
                    return std::format("{} arguments of {}: \"{}\"", takes + extra, takes, error.data());
                });
            }
        }

        /**
         * A property of a script of the game's, against the list in its type.
         */
        void judgeProperties(Tally& a_tally, RE::BSScript::Internal::VirtualMachine& a_vm)
        {
            const std::string binding = "BSScript::Internal::VirtualMachine::GetProperty";
            RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
            if (!a_vm.GetScriptObjectType(RE::BSFixedString("WorkshopParentScript"), type) || !type || type->GetNumProperties() < 3) {
                return;
            }
            const auto* list = type->GetPropertyIter();
            for (const auto index : { 0U, type->GetNumProperties() - 1 }) {
                RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> owner;
                RE::BSScript::PropertyTypeInfo found{};
                const auto& wanted = list[index];
                const bool isFound = a_vm.GetProperty(type, wanted.name.c_str(), owner, found);
                a_tally.answer(binding, isFound, true, [&] {
                    return std::string(wanted.name.c_str());
                });
                a_tally.check(binding,
                    owner.get() == type.get() && found.propertyName == wanted.info.propertyName && found.autoVarIndex == wanted.info.autoVarIndex &&
                        found.getFunction.get() == wanted.info.getFunction.get(),
                    [&] {
                        return std::format("\"{}\" is property \"{}\", variable {}", wanted.name.c_str(), found.propertyName.c_str(), found.autoVarIndex);
                    });
            }
            RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> owner;
            RE::BSScript::PropertyTypeInfo found{};
            a_tally.answer(binding, a_vm.GetProperty(type, "REBenchHasNoSuch", owner, found), false);
        }

        // --------------------------------------------------------------------------------------------------- the natives

        /**
         * The player's perks as the native tells them, against his ranks; and one that is given and taken.
         */
        void judgePerks(Tally& a_tally, RE::BSScript::IVirtualMachine* a_vm)
        {
            const std::string binding = "GameScript::HasPerk";
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::BGSPerk* missing = nullptr;
            forEachForm<RE::BGSPerk>([&](RE::BGSPerk& a_perk) {
                if (!missing && a_perk.perkEntries.empty() && player->GetPerkRank(&a_perk) == 0) {
                    missing = &a_perk;
                }
            });
            if (!missing) {
                return;
            }
            // a perk without entries changes nothing but that he has it
            a_tally.answer(binding, RE::GameScript::HasPerk(a_vm, NO_STACK, player, missing), false);
            player->AddPerk(missing);
            a_tally.answer(binding, RE::GameScript::HasPerk(a_vm, NO_STACK, player, missing), player->GetPerkRank(missing) != 0);
            // it is taken in a later frame, so the answer goes by the rank he has now
            player->RemovePerk(missing);
            a_tally.answer(binding, RE::GameScript::HasPerk(a_vm, NO_STACK, player, missing), player->GetPerkRank(missing) != 0);
        }

        /**
         * The references of a_base in the player's cell.
         */
        std::vector<RE::NiPointer<RE::TESObjectREFR>> referencesOf(const RE::TESBoundObject& a_base)
        {
            std::vector<RE::NiPointer<RE::TESObjectREFR>> found;
            auto* cell = RE::PlayerCharacter::GetSingleton()->parentCell;
            const RE::BSAutoLock lock{ cell->spinLock };
            for (const auto& reference : cell->references) {
                if (reference && reference->GetObjectReference() == &a_base && !reference->IsDeleted()) {
                    found.push_back(reference);
                }
            }
            return found;
        }

        /**
         * Two disabled references of a static at a place of the probe's choosing. Every argument shows in them, but the level, which only a
         * leveled item has.
         */
        void judgePlacing(Context& ctx, Tally& a_tally, RE::TESObjectSTAT& a_base)
        {
            const std::string binding = "GameScript::PlaceAtMeHelper";
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const RE::NiPoint3 at(player->data.location.x + 100.0F, player->data.location.y, player->data.location.z + 500.0F);
            const RE::NiPoint3 turned(0.0F, 0.0F, 1.25F);
            const auto before = referencesOf(a_base);
            auto* last = RE::GameScript::PlaceAtMeHelper(at, turned, player->parentCell, player->parentCell->worldSpace, a_base, 2, 1, false, true, false, nullptr);
            std::uint32_t made = 0;
            bool isLast = false;
            bool isRight = true;
            for (const auto& reference : referencesOf(a_base)) {
                if (std::ranges::find(before, reference) != before.end()) {
                    continue;
                }
                ++made;
                isLast = isLast || reference.get() == last;
                const auto& data = reference->data;
                isRight = isRight && reference->IsDisabled() && fEqual(data.location.x, at.x) && fEqual(data.location.y, at.y) && fEqual(data.location.z, at.z) &&
                          fEqual(data.angle.z, turned.z) && fEqual(data.angle.x, 0.0F);
                ctx.ownRef(reference->GetFormID());
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_tally.check(binding, made == 2 && isLast && isRight, [&] {
                return std::format("{} references made, the result is one of them {}, all as asked for {}", made, isLast, isRight);
            });
        }

        /**
         * Things put into a container: one, and each of a list's.
         */
        void judgeAdding(Tally& a_tally, RE::BSScript::IVirtualMachine* a_vm, RE::TESObjectREFR& a_container)
        {
            const std::string binding = "GameScript::AddItemToContainer";
            auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
            const auto held = a_container.GetInventoryObjectCount(pin);
            // 7 is neither the stack's ID nor a flag, so a shifted argument gives another count
            RE::GameScript::AddItemToContainer(a_container, *pin, 7, true, NO_STACK, a_vm);
            const auto now = a_container.GetInventoryObjectCount(pin);
            a_tally.check(binding, now == held + 7, [&] {
                return std::format("{} pins, {} before", now, held);
            });
            const RE::BGSListForm* list = nullptr;
            forEachForm<RE::BGSListForm>([&](const RE::BGSListForm& a_list) {
                const bool isPlain = a_list.arrayOfForms.size() >= 2 && a_list.arrayOfForms.size() <= 6 && std::ranges::all_of(a_list.arrayOfForms, [&](const RE::TESForm* a_form) {
                    return a_form && a_form->GetFormType() == RE::ENUM_FORM_ID::kMISC && a_form != pin;
                });
                list = !list && isPlain ? &a_list : list;
            });
            if (list) {
                const auto countOf = [&](RE::TESForm* a_form) {
                    return a_container.GetInventoryObjectCount(a_form->As<RE::TESBoundObject>());
                };
                std::vector<std::uint32_t> before;
                for (auto* form : list->arrayOfForms) {
                    before.push_back(static_cast<std::uint32_t>(countOf(form)));
                }
                RE::GameScript::AddItemToContainer(a_container, const_cast<RE::BGSListForm&>(*list), 3, true, NO_STACK, a_vm);
                bool hasEach = true;
                for (std::uint32_t i = 0; i < before.size(); ++i) {
                    const auto times = static_cast<std::uint32_t>(std::ranges::count(list->arrayOfForms, list->arrayOfForms[i]));
                    hasEach = hasEach && static_cast<std::uint32_t>(countOf(list->arrayOfForms[i])) == before[i] + 3 * times;
                }
                a_tally.check(binding, hasEach, [&] {
                    return std::format("not three more of each of list {:08X}", list->GetFormID());
                });
            }
        }

        REBENCH_PROBE("R38", "natives-calls", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "functions and properties looked up in the script types, a perk without effects given and taken, two statics placed and a container of the "
                               "probe's own filled the way the script natives do it",
            },
            [](Context& ctx) -> Step {
                auto* vm = machine();
                if (!vm) {
                    return Step::skip("no script VM");
                }
                Tally tally;
                auto& internal = static_cast<RE::BSScript::Internal::VirtualMachine&>(*vm);
                judgeMethods(tally, internal);
                judgeProperties(tally, internal);
                judgePerks(tally, vm);
                RE::TESObjectSTAT* base = nullptr;
                RE::TESObjectCONT* box = nullptr;
                forEachForm<RE::TESObjectSTAT>([&](RE::TESObjectSTAT& a_static) {
                    base = !base && a_static.GetModel() && *a_static.GetModel() ? &a_static : base;
                });
                forEachForm<RE::TESObjectCONT>([&](RE::TESObjectCONT& a_container) {
                    box = !box && a_container.GetModel() && *a_container.GetModel() ? &a_container : box;
                });
                if (base) {
                    judgePlacing(ctx, tally, *base);
                }
                auto spot = RE::PlayerCharacter::GetSingleton()->data.location;
                spot.z += 400.0F;
                const auto handle = box ? f4cf::game::placeInWorld(*box, spot, 0.0F) : RE::ObjectRefHandle();
                if (const auto container = handle ? handle.get() : nullptr) {
                    ctx.ownRef(container->GetFormID());
                    judgeAdding(tally, vm, *container);
                    ctx.destroyRef(container->GetFormID(), [&] {
                        f4cf::game::deleteReference(*container);
                    });
                }
                return tally.result(ctx);
            });

        // ------------------------------------------------------------------------------------------------- an actor's natives

        struct Equip
        {
            const void* actor = nullptr;
            std::uint32_t object = 0;
            bool isOn = false;
        };

        using EquipSink = Sink<RE::TESEquipEvent, Equip>;

        struct ActorRun
        {
            Phase phase;
            Tally tally;
            RE::ObjectRefHandle handle;
            RE::TESObjectWEAP* gun = nullptr;
            bool hasAsked = false;
            std::shared_ptr<EquipSink> sink;
        };

        /**
         * Which things make a calm actor choose his outfit anew: weapons, ammunition and armor.
         */
        void judgeRedress(Tally& a_tally, RE::Actor& a_actor)
        {
            struct Case
            {
                RE::TESBoundObject* object;
                bool isWorth;
            };

            RE::TESObjectARMO* armor = nullptr;
            RE::TESObjectBOOK* book = nullptr;
            RE::TESAmmo* ammunition = nullptr;
            forEachForm<RE::TESObjectARMO>([&](RE::TESObjectARMO& a_armor) {
                armor = armor ? armor : &a_armor;
            });
            forEachForm<RE::TESObjectBOOK>([&](RE::TESObjectBOOK& a_book) {
                book = book ? book : &a_book;
            });
            forEachForm<RE::TESAmmo>([&](RE::TESAmmo& a_ammunition) {
                ammunition = ammunition ? ammunition : &a_ammunition;
            });
            auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
            auto* gun = RE::TESForm::GetFormByID<RE::TESBoundObject>(PISTOL);
            for (const auto& [object, isWorth] : { Case{ armor, true }, Case{ gun, true }, Case{ ammunition, true }, Case{ pin, false }, Case{ book, false } }) {
                if (object) {
                    a_tally.answer("ActorUtils::ShouldRedressForObject", RE::ActorUtils::ShouldRedressForObject(a_actor, *object), isWorth, [&] {
                        return std::format("{:08X}", object->GetFormID());
                    });
                }
            }
        }

        /**
         * A settler with a pistol: he draws it by the native that plays an action, has it put off and on again as after a change of its mods,
         * and fights the player once he is told to report an assault by him.
         */
        Step actorNatives(Context& ctx)
        {
            const std::string play = "GameScript::PlayIdleAction";
            const std::string modify = "GameScript::PostModifyInventoryItemMod";
            const std::string alarm = "GameScript::mem_Actor_SendAssaultAlarm";
            constexpr std::uint32_t PATIENCE = 400;
            auto& run = ctx.state<ActorRun>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* vm = machine();
            if (run.phase.at == 0) {
                run.gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                run.handle = placeSettler(ctx);
                return vm && run.gun && run.handle ? run.phase.to(ctx, 1) : Step::fail("no script VM, settler or pistol");
            }
            const auto actor = loadedActor(run.handle);
            const auto end = [&](Step a_step) {
                run.sink.reset();
                removeSettler(ctx, run.handle);
                return a_step;
            };
            if (!actor) {
                return run.phase.waited(ctx) < PATIENCE ? Step::next() : end(Step::fail("the settler isn't loaded"));
            }
            const auto waited = run.phase.waited(ctx);
            switch (run.phase.at) {
            case 1:
                if (waited < 40) {
                    return Step::next();
                }
                judgeRedress(run.tally, *actor);
                give(*actor, *run.gun);
                equip(*actor, *run.gun);
                return run.phase.to(ctx, 2);
            case 2: {
                if (waited < 60 || !equippedItem(*actor, run.gun)) {
                    return waited < PATIENCE ? Step::next() : end(Step::fail("the settler never held the pistol"));
                }
                if (!run.hasAsked) {
                    run.hasAsked = true;
                    // no action: an error in the script log and no
                    run.tally.answer(play, RE::GameScript::PlayIdleAction(actor.get(), nullptr, nullptr, vm, NO_STACK), false);
                }
                auto* draw = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject<RE::BGSAction>(RE::DEFAULT_OBJECT::kActionDraw);
                if (actor->GetWeaponMagicDrawn()) {
                    return end(Step::fail("the settler drew the pistol by himself"));
                }
                // the graph refuses an action while another one's animation runs: asked each frame until it takes it
                const bool isTaken = RE::GameScript::PlayIdleAction(actor.get(), draw, nullptr, vm, NO_STACK);
                if (!isTaken && waited < PATIENCE) {
                    return Step::next();
                }
                run.tally.answer(play, isTaken, true);
                return run.phase.to(ctx, 3);
            }
            case 3:
                if (!actor->GetWeaponMagicDrawn() && waited < PATIENCE) {
                    return Step::next();
                }
                run.tally.check(play, actor->GetWeaponMagicDrawn(), [&] {
                    return std::format("the pistol isn't out after {} frames", waited);
                });
                run.sink = std::make_shared<EquipSink>(RE::TESEquipEvent::GetEventSource(), [](const RE::TESEquipEvent& a_event) {
                    return Equip{ a_event.actor.get(), a_event.baseObject, a_event.equipped };
                });
                RE::GameScript::PostModifyInventoryItemMod(actor.get(), run.gun, false);
                return run.phase.to(ctx, 4);
            case 4: {
                if (waited < 60) {
                    return Step::next();
                }
                const auto events = run.sink->events();
                std::string order;
                for (const auto& event : events) {
                    if (event.actor == static_cast<RE::TESObjectREFR*>(actor.get()) && event.object == run.gun->GetFormID()) {
                        order += event.isOn ? "+" : "-";
                    }
                }
                // off, then on; and he holds it as before
                run.tally.check(modify, order == "-+" && isWorn(*actor, run.gun), [&] {
                    return std::format("equip events \"{}\", worn {}", order, isWorn(*actor, run.gun));
                });
                run.sink.reset();
                if (actor->IsInActiveCombat()) {
                    return end(Step::fail("the settler fights already"));
                }
                RE::GameScript::mem_Actor_SendAssaultAlarm(vm, NO_STACK, actor.get());
                return run.phase.to(ctx, 5);
            }
            default: {
                const bool isFighting = actor->IsInActiveCombat() && actor->currentCombatTarget.get().get() == player;
                if (!isFighting && waited < PATIENCE) {
                    return Step::next();
                }
                run.tally.check(alarm, isFighting, [&] {
                    return std::format("the settler doesn't fight the player after {} frames", waited);
                });
                actor->StopCombat();
                return end(run.tally.result(ctx));
            }
            }
        }

        REBENCH_PROBE("R38", "natives-actor", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 2400,
                .description = "a settler of the probe's own draws his pistol, has it put off and on again and reports an assault by the player, each by the function behind the "
                               "script native; the player keeps the bounty",
            },
            [](Context& ctx) -> Step {
                return actorNatives(ctx);
            });
    }
}
