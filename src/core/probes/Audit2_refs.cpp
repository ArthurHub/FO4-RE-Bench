// Slice audit, references: functions of a reference, its cell and its inventory that an older probe only called, on a settler of the
// probe's own. What is written on anything else is put back in the same frame.

#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/ProcessLists.h"

#include "core/common/CommonUtils.h"
#include "core/game/Inventory.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::audit2_refs
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;
        using r26_common::isNear;

        constexpr std::uint32_t PLACING_FRAMES = 400;
        constexpr std::uint32_t KNOCK_FRAMES = 300;

        struct Run
        {
            RE::ObjectRefHandle settler;
            std::uint32_t knocked = 0;
            std::uint32_t down = 0;
            bool isCleared = false;
            Checks checks;
        };

        /**
         * The settler with 3D, a process and its middle high data, or null while they load.
         */
        RE::Actor* readySettler(const Run& a_run)
        {
            const auto reference = a_run.settler ? a_run.settler.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            const bool isReady = actor && actor->Get3D() && actor->currentProcess && actor->currentProcess->middleHigh && actor->loadedData;
            return isReady ? actor : nullptr;
        }

        Step finish(Context& ctx, Run& a_run, const char* a_wrong = nullptr)
        {
            a_run.checks.report(ctx);
            removeSettler(ctx, a_run.settler);
            return a_wrong ? Step::fail(a_wrong) : a_run.checks.result();
        }

        /**
         * How the reference persists: for good by its in-game flag 0x40, for now by the record's persistent flag without that one.
         */
        void checkPersistence(Checks& a_checks, RE::TESObjectREFR& a_reference)
        {
            constexpr std::uint32_t PERSISTENT = 1U << 10;
            constexpr std::uint16_t FOR_GOOD = 1U << 6;
            const auto flags = a_reference.formFlags;
            const auto inGame = a_reference.inGameFormFlags;
            const auto ask = [&](const bool a_persistent, const bool a_forGood) {
                a_reference.formFlags = a_persistent ? flags | PERSISTENT : flags & ~PERSISTENT;
                a_reference.inGameFormFlags = static_cast<std::uint16_t>(a_forGood ? inGame | FOR_GOOD : inGame & ~FOR_GOOD);
                return std::format("{}{}", a_reference.GetPermanentlyPersistent() ? "p" : "-", a_reference.GetTemporarilyPersistent() ? "t" : "-");
            };
            const auto seen = std::format("{} {} {}", ask(false, false), ask(true, false), ask(true, true));
            a_reference.formFlags = flags;
            a_reference.inGameFormFlags = inGame;
            a_checks.that(seen == "-- -t p-",
                "TESObjectREFR::GetPermanentlyPersistent, GetTemporarilyPersistent",
                std::format("{} for no flag, the record's, both (p: for good, t: for now)", seen));
        }

        /**
         * A made reference never respawns; one of a plugin does unless its record says no (flag 30). Container and actor bases have a flag
         * of their own, so the plugin's reference is of another type.
         */
        void checkRespawns(Checks& a_checks, RE::TESObjectREFR& a_made)
        {
            constexpr std::uint32_t NO_RESPAWN = 1U << 30;
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            RE::TESObjectREFR* placed = nullptr;
            for (const auto& each : cell->references) {
                const auto* base = each ? each->GetObjectReference() : nullptr;
                if (base && each->GetFormID() < 0xFF000000 && base->GetFormType() != RE::ENUM_FORM_ID::kCONT && base->GetFormType() != RE::ENUM_FORM_ID::kNPC_) {
                    placed = each.get();
                    break;
                }
            }
            if (!placed) {
                a_checks.note("TESObjectREFR::GetRefRespawns", "not judged: no reference of a plugin's here");
                return;
            }
            const auto flags = placed->formFlags;
            placed->formFlags = flags & ~NO_RESPAWN;
            const bool respawns = placed->GetRefRespawns();
            placed->formFlags = flags | NO_RESPAWN;
            const bool stays = placed->GetRefRespawns();
            placed->formFlags = flags;
            const bool made = a_made.GetRefRespawns();
            a_checks.that(respawns && !stays && !made,
                "TESObjectREFR::GetRefRespawns",
                std::format("{:08X}: {}, {} with the no-respawn flag; a made one {}", placed->GetFormID(), respawns, stays, made));
        }

        /**
         * The enable parent, owner, radius and activation text of the settler, each set through something else first.
         */
        void checkExtras(Checks& a_checks, RE::Actor& a_actor)
        {
            const auto player = RE::PlayerCharacter::GetSingleton()->GetHandle();
            const bool noParent = !a_actor.GetEnableStateParent();
            a_actor.extraList->SetEnableStateParent(player);
            const bool isPlayer = a_actor.GetEnableStateParent() == player;
            a_actor.extraList->SetEnableStateParent(RE::ObjectRefHandle());
            a_checks.that(noParent && isPlayer, "TESObjectREFR::GetEnableStateParent", std::format("none before {}, the player once set {}", noParent, isPlayer));

            auto* faction = RE::TESForm::GetFormByID<RE::TESFaction>(0x1C21C); // PlayerFaction
            a_actor.SetOwner(faction);
            const auto* byFaction = a_actor.GetOwnerAsFaction();
            a_actor.SetOwner(RE::PlayerCharacter::GetSingleton()->GetNPC());
            const auto* byNpc = a_actor.GetOwnerAsFaction();
            a_actor.SetOwner(nullptr);
            const auto* byNone = a_actor.GetOwnerAsFaction();
            a_checks.that(faction && byFaction == faction && !byNpc && !byNone,
                "TESObjectREFR::GetOwnerAsFaction",
                std::format("a faction's {}, an NPC's {}, without an owner {}", byFaction == faction, !byNpc ? "none" : "one", !byNone ? "none" : "one"));

            auto& cached = a_actor.loadedData->cachedRadius;
            const float before = cached;
            cached = 77.0F;
            const float read = a_actor.TESObjectREFR::GetRadius(); // Actor has a GetRadius of its own
            cached = before;
            a_checks.that(isNear(read, 77.0F, 0.001F), "TESObjectREFR::GetRadius", std::format("{:.1f} for a cached radius of 77", read));

            if (!a_actor.extraList->GetByType(RE::EXTRA_DATA_TYPE::kTextDisplayData)) {
                RE::BSStringT<char> text;
                RE::BSStringT<char> fromBase;
                a_actor.GetActivateText(text);
                a_actor.GetObjectReference()->GetActivateText(&a_actor, fromBase);
                const std::string_view got = text.data() ? text.data() : "";
                const std::string_view want = fromBase.data() ? fromBase.data() : "";
                a_checks.that(!want.empty() && got == want, "TESObjectREFR::GetActivateText", std::format("'{}', its base object's '{}'", got, want));
            }
        }

        /**
         * RemoveTemporaryInventoryItems takes the stacks flagged temporary and leaves the others.
         */
        void checkTemporaryItems(Checks& a_checks, RE::Actor& a_actor)
        {
            auto* temporary = RE::TESForm::GetFormByID<RE::TESObjectMISC>(0xF); // bottle caps
            auto* kept = RE::TESForm::GetFormByID<RE::TESBoundObject>(0x23736); // a stimpak
            if (!temporary || !kept || !a_actor.inventoryList) {
                a_checks.note("TESObjectREFR::RemoveTemporaryInventoryItems", "not judged: an item or the inventory is missing");
                return;
            }
            f4cf::game::addToInventory(a_actor, *temporary, 7);
            f4cf::game::addToInventory(a_actor, *kept, 2);
            const auto count = [&](const RE::TESBoundObject& a_object, const bool a_flag) {
                std::uint32_t found = 0;
                for (const auto& item : a_actor.inventoryList->data) {
                    if (item.object != &a_object) {
                        continue;
                    }
                    for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                        found += stack->GetCount();
                        if (a_flag) {
                            stack->flags.set(RE::BGSInventoryItem::Stack::Flag::kTemporary);
                        }
                    }
                }
                return found;
            };
            const auto had = count(*temporary, true);
            const auto keptBefore = count(*kept, false);
            a_actor.RemoveTemporaryInventoryItems();
            const auto left = count(*temporary, false);
            const auto keptAfter = count(*kept, false);
            a_checks.that(had >= 7 && left == 0 && keptBefore >= 2 && keptAfter == keptBefore,
                "TESObjectREFR::RemoveTemporaryInventoryItems",
                std::format("{} flagged temporary, {} left; {} not flagged, {} left", had, left, keptBefore, keptAfter));
        }

        /**
         * The cell's lock is this thread's between CellRefLockEnter and CellRefLockLeave, once for each call.
         */
        void checkCellLock(Checks& a_checks, RE::TESObjectCELL& a_cell)
        {
            struct Lock
            {
                std::uint32_t owner;
                std::uint32_t count;
            };

            static_assert(sizeof(Lock) == sizeof(a_cell.spinLock));
            const volatile auto& lock = reinterpret_cast<const volatile Lock&>(a_cell.spinLock);
            const auto self = REX::W32::GetCurrentThreadId();
            a_cell.CellRefLockEnter();
            const std::uint32_t first = lock.owner == self ? lock.count : 0;
            a_cell.CellRefLockEnter();
            const std::uint32_t second = lock.owner == self ? lock.count : 0;
            a_cell.CellRefLockLeave();
            const std::uint32_t third = lock.owner == self ? lock.count : 0;
            a_cell.CellRefLockLeave();
            const bool isFree = lock.owner != self || lock.count + 1 == first;
            a_checks.that(first > 0 && second == first + 1 && third == first && isFree,
                "TESObjectCELL::CellRefLockEnter, CellRefLockLeave",
                std::format("held {} times, {}, {} after one leave, given back {}", first, second, third, isFree));
        }

        /**
         * The process's target after ClearTarget, and the flag of an actor on the list of those whose process level is worked out again.
         */
        void checkProcess(Checks& a_checks, RE::Actor& a_actor)
        {
            auto& process = *a_actor.currentProcess;
            const auto target = RE::PlayerCharacter::GetSingleton()->GetHandle();
            process.SetTarget(&a_actor, target);
            const bool isSet = process.target == target;
            process.ClearTarget();
            a_checks.that(isSet && !process.target, "AIProcess::ClearTarget", std::format("the player set {}, none after it {}", isSet, !process.target));

            constexpr std::uint32_t ON_LIST = 0x200;
            const bool wasOn = (a_actor.niFlags.flags & ON_LIST) != 0;
            RE::ProcessLists::GetSingleton()->AddActorToTempChangeList(&a_actor);
            const bool isOn = (a_actor.niFlags.flags & ON_LIST) != 0;
            a_checks.that(isOn, "ProcessLists::AddActorToTempChangeList", std::format("the actor's flag 0x200 {} before, {} after", wasOn, isOn));
        }

        Step references(Context& ctx)
        {
            auto& run = ctx.state<Run>();
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            auto* actor = readySettler(run);
            if (!actor || ctx.step() < 60) {
                return ctx.step() < PLACING_FRAMES ? Step::next() : finish(ctx, run, "the settler never loaded");
            }
            checkPersistence(run.checks, *actor);
            checkRespawns(run.checks, *actor);
            checkExtras(run.checks, *actor);
            checkTemporaryItems(run.checks, *actor);
            if (auto* cell = actor->GetParentCell()) {
                checkCellLock(run.checks, *cell);
            }
            checkProcess(run.checks, *actor);
            return finish(ctx, run);
        }

        /**
         * A settler knocked down by an explosion's push lies there until ClearKnockState, which ends his knock state at once.
         */
        Step knockDown(Context& ctx)
        {
            auto& run = ctx.state<Run>();
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            auto* actor = readySettler(run);
            if (!actor || ctx.step() < 60) {
                return ctx.step() < PLACING_FRAMES ? Step::next() : finish(ctx, run, "the settler never loaded");
            }
            const RE::ActorState& state = *actor;
            if (run.knocked == 0) {
                run.checks.that(state.knockState == 0, "before", std::format("knock state {}", static_cast<std::uint32_t>(state.knockState)));
                auto origin = actor->data.location;
                origin.x += 50.0F;
                actor->currentProcess->KnockExplosion(actor, origin, 10.0F);
                run.knocked = ctx.step();
                return Step::next();
            }
            if (run.down == 0) {
                if (state.knockState != 0) {
                    run.down = ctx.step();
                }
                return ctx.step() - run.knocked < KNOCK_FRAMES ? Step::next() : finish(ctx, run, "the push never knocked the settler down");
            }
            if (ctx.step() - run.down < 20) {
                return Step::next();
            }
            const auto before = static_cast<std::uint32_t>(state.knockState);
            if (before == 0) {
                return finish(ctx, run, "the settler got up by himself before the call");
            }
            actor->currentProcess->ClearKnockState(*actor, false);
            const auto after = static_cast<std::uint32_t>(state.knockState);
            run.checks.that(after == 0, "AIProcess::ClearKnockState", std::format("knock state {} down, {} after it", before, after));
            return finish(ctx, run);
        }
    }

    REBENCH_PROBE("audit", "reference-members", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "a settler of its own: persistence and respawn flags, enable parent, owner, radius, activation text, temporary items, the cell's lock, the "
                           "process's target",
        },
        [](Context& ctx) -> Step {
            return references(ctx);
        });

    REBENCH_PROBE("audit", "knock-down", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "a settler of its own knocked down by AIProcess::KnockExplosion and put on his feet by ClearKnockState",
        },
        [](Context& ctx) -> Step {
            return knockDown(ctx);
        });
}
