// Slice audit, actors: functions an older probe only called, asked here with the member or flag that decides their answer set both
// ways on a settler of the probe's own. What is written is put back in the same frame.

#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "RE/Bethesda/ActorValueInfo.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/Script.h"
#include "RE/Bethesda/TESPackages.h"
#include "RE/Bethesda/TESRace.h"

#include "core/common/CommonUtils.h"
#include "core/game/Inventory.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::audit2_actors
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;
        using r26_common::isNear;

        constexpr std::uint32_t PLACING_FRAMES = 400;
        constexpr std::uint32_t GUN = 0x4822; // the 10mm pistol

        struct Run
        {
            RE::ObjectRefHandle settler;
            std::uint32_t since = 0;
            Checks checks;
        };

        /**
         * Puts a value back when the scope ends, whichever way it ends.
         */
        template <class T>
        class Restored
        {
        public:
            explicit Restored(T& a_value)
                : _value(a_value),
                  _before(a_value)
            {}

            Restored(const Restored&) = delete;
            Restored& operator=(const Restored&) = delete;

            ~Restored()
            {
                _value = _before;
            }

        private:
            T& _value;
            T _before;
        };

        template <class T>
        Restored(T&) -> Restored<T>;

        /**
         * The settler with 3D, a process and its high data, or null while they load.
         */
        RE::Actor* readySettler(const Run& a_run)
        {
            const auto reference = a_run.settler ? a_run.settler.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            const bool isReady = actor && actor->Get3D() && actor->currentProcess && actor->currentProcess->middleHigh && actor->currentProcess->high;
            return isReady ? actor : nullptr;
        }

        Step finish(Context& ctx, Run& a_run, const char* a_wrong = nullptr)
        {
            a_run.checks.report(ctx);
            removeSettler(ctx, a_run.settler);
            return a_wrong ? Step::fail(a_wrong) : a_run.checks.result();
        }

        /**
         * Runs a_check once on a settler placed for it, when it is loaded and has settled for a second.
         */
        template <class Check>
        Step onSettler(Context& ctx, Check a_check)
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
            a_check(run.checks, *actor);
            return finish(ctx, run);
        }

        /**
         * A yes or no the engine works out from one bit: asked with the bit off, then on.
         */
        template <class Flags, class Ask>
        void checkBit(Checks& a_checks, const std::string_view a_binding, Flags& a_flags, const std::uint32_t a_bit, Ask a_ask)
        {
            const Restored keep(a_flags);
            a_flags = static_cast<Flags>(static_cast<std::uint32_t>(a_flags) & ~a_bit);
            const bool off = a_ask();
            a_flags = static_cast<Flags>(static_cast<std::uint32_t>(a_flags) | a_bit);
            const bool on = a_ask();
            a_checks.that(!off && on, a_binding, std::format("{} with bit {:#x} off, {} with it on", off, a_bit, on));
        }

        /**
         * Nobody kills an essential actor, and only the player a protected one.
         */
        void checkKill(Checks& a_checks, RE::Actor& a_actor)
        {
            using Flag = RE::Actor::BOOL_FLAGS;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const Restored keep(a_actor.boolFlags);
            const auto ask = [&](const bool a_essential, const bool a_protected) {
                a_actor.boolFlags.reset(Flag::kEssential, Flag::kProtected);
                if (a_essential) {
                    a_actor.boolFlags.set(Flag::kEssential);
                }
                if (a_protected) {
                    a_actor.boolFlags.set(Flag::kProtected);
                }
                return std::pair{ a_actor.CanKillMe(player), a_actor.CanKillMe(&a_actor) };
            };
            const auto plain = ask(false, false);
            const auto guarded = ask(false, true);
            const auto essential = ask(true, false);
            a_checks.that(plain.first && plain.second && guarded.first && !guarded.second && !essential.first && !essential.second,
                "Actor::CanKillMe",
                std::format("by the player / another: {} / {}, protected {} / {}, essential {} / {}",
                    plain.first,
                    plain.second,
                    guarded.first,
                    guarded.second,
                    essential.first,
                    essential.second));
        }

        /**
         * The answers of the actor's race, by its flags.
         */
        void checkRace(Checks& a_checks, RE::Actor& a_actor)
        {
            constexpr std::uint32_t SWIMS = 0x40;
            constexpr std::uint32_t FLIES = 0x80;
            constexpr std::uint32_t NO_COMBAT_IN_WATER = 0x800;
            constexpr std::uint32_t CAN_TALK = 0x200000;
            constexpr std::uint32_t WALKS_ON_WATER = 0x4;
            auto& data = a_actor.race->data;
            {
                const Restored keep(data.flags2);
                data.flags2 &= ~WALKS_ON_WATER;
                checkBit(a_checks, "Actor::GoesOverWater (a flyer)", data.flags, FLIES, [&] {
                    return a_actor.GoesOverWater();
                });
            }
            {
                const Restored keep(data.flags);
                data.flags &= ~static_cast<std::int32_t>(FLIES);
                checkBit(a_checks, "Actor::GoesOverWater (second flags)", data.flags2, WALKS_ON_WATER, [&] {
                    return a_actor.GoesOverWater();
                });
            }
            {
                const Restored keep(data.flags);
                data.flags &= ~static_cast<std::int32_t>(NO_COMBAT_IN_WATER);
                checkBit(a_checks, "Actor::FightsInWater", data.flags, SWIMS, [&] {
                    return a_actor.FightsInWater();
                });
                data.flags |= static_cast<std::int32_t>(SWIMS | NO_COMBAT_IN_WATER);
                a_checks.that(!a_actor.FightsInWater(), "Actor::FightsInWater (no combat in water)", "false with that flag");
            }
            if (!a_actor.extraList || !a_actor.extraList->GetByType(RE::EXTRA_DATA_TYPE::kTalkToPlayer)) {
                checkBit(a_checks, "Actor::CanTalk", data.flags, CAN_TALK, [&] {
                    return a_actor.CanTalk();
                });
            } else {
                a_checks.note("Actor::CanTalk", "not judged: the settler's extra data decides");
            }
        }

        /**
         * What the actor's base, package and movement bits say.
         */
        void checkBaseAndPackage(Checks& a_checks, RE::Actor& a_actor)
        {
            constexpr std::uint32_t NO_RUMORS = 0x2000;
            constexpr std::uint32_t ALLOWED_TO_FALL = 0x80000;
            constexpr std::uint16_t DOUBLE_GRAVITY = 0x81;
            constexpr std::uint16_t GRAVITY_BITS = 0x481;
            if (!a_actor.extraList || !a_actor.extraList->GetByType(RE::EXTRA_DATA_TYPE::kNoRumors)) {
                auto& flags = *reinterpret_cast<std::uint32_t*>(&a_actor.GetNPC()->actorData.actorBaseFlags);
                checkBit(a_checks, "Actor::HasNoRumors", flags, NO_RUMORS, [&] {
                    return a_actor.HasNoRumors();
                });
            }

            RE::ActorState& state = a_actor;
            const auto mode = static_cast<std::uint16_t>(state.moveMode);
            const auto ask = [&](const std::uint16_t a_bits) {
                state.moveMode = (mode & ~GRAVITY_BITS) | a_bits;
                return a_actor.QDoubleGravity();
            };
            const bool none = ask(0);
            const bool both = ask(DOUBLE_GRAVITY);
            const bool swims = ask(GRAVITY_BITS);
            state.moveMode = mode;
            a_checks.that(!none && both && !swims, "Actor::QDoubleGravity", std::format("{} without the bits, {} with 0x81, {} with 0x481", none, both, swims));

            auto* package = a_actor.GetCurrentPackage();
            if (!package) {
                a_checks.note("Actor::IsSurfacing, IsAllowedToFall", "not judged: the settler runs no package");
                return;
            }
            {
                const Restored keep(package->data.packType);
                package->data.packType = static_cast<std::int8_t>(RE::PTYPE::kTravel);
                const bool travels = a_actor.IsSurfacing();
                package->data.packType = static_cast<std::int8_t>(RE::PTYPE::kSurface);
                const bool surfaces = a_actor.IsSurfacing();
                a_checks.that(!travels && surfaces, "Actor::IsSurfacing", std::format("{} for a travel package, {} for a surface one", travels, surfaces));
            }
            if (package->IsInterruptPackage()) {
                a_checks.note("Actor::IsAllowedToFall", "not judged: the settler runs an interrupt package, so the one in its extra data counts");
                return;
            }
            checkBit(a_checks, "Actor::IsAllowedToFall", package->data.packFlags, ALLOWED_TO_FALL, [&] {
                return a_actor.IsAllowedToFall();
            });
        }

        /**
         * What GetInjured asks of an object whose every function is the probe's own.
         */
        struct AskedGraph
        {
            static inline std::string s_variable;
            static inline bool s_answer = false;

            static bool read(const void*, const RE::BSFixedString& a_variable, bool& a_value)
            {
                s_variable = a_variable.c_str();
                a_value = s_answer;
                return true;
            }

            static bool ask(const bool a_answer)
            {
                static const auto s_functions = [] {
                    std::array<bool (*)(const void*, const RE::BSFixedString&, bool&), 0x40> functions{};
                    functions.fill(&AskedGraph::read);
                    return functions;
                }();
                // GetInjured reads the graph holder's vtable of the actor and nothing else
                alignas(16) std::array<const void*, sizeof(RE::Actor) / sizeof(void*)> actor{};
                actor[0x48 / sizeof(void*)] = s_functions.data();
                s_variable.clear();
                s_answer = a_answer;
                return reinterpret_cast<const RE::Actor*>(actor.data())->GetInjured();
            }
        };

        /**
         * SetInjured writes, and GetInjured reads, the bool "Injured" of the actor's graph. No graph of the game has that variable, so
         * both are judged by what they ask of the graph's holder.
         */
        void checkInjured(Checks& a_checks, RE::Actor& a_actor)
        {
            const auto& watch = re::installWatch({ .binding = "IAnimationGraphManagerHolder::SetGraphVariable, bool",
                .function = REL::RelocationID(1437197, 2214543).address(),
                .prologues = { "4488442418", "4488442418", "4488442418", "4488442418" } });
            if (!watch.written()) {
                a_checks.note("Actor::SetInjured", "not judged: " + watch.failure());
            } else {
                std::string seen;
                for (const bool injured : { true, false }) {
                    a_actor.SetInjured(injured);
                    for (const auto& call : watch.recent()) {
                        if (call.thread == GetCurrentThreadId() && call.args[0] == reinterpret_cast<std::uint64_t>(&a_actor) + 0x48) {
                            const auto& variable = *reinterpret_cast<const RE::BSFixedString*>(call.args[1]);
                            seen = std::format("{} {}", variable.c_str(), (call.args[2] & 0xFF) != 0);
                        }
                    }
                    a_checks.that(seen == std::format("Injured {}", injured), injured ? "Actor::SetInjured(true)" : "Actor::SetInjured(false)", "sets " + seen);
                }
            }
            const bool yes = AskedGraph::ask(true);
            const auto variable = AskedGraph::s_variable;
            const bool no = AskedGraph::ask(false);
            a_checks.that(yes && !no && variable == "Injured", "Actor::GetInjured", std::format("{} and {} for a graph whose {} is so", yes, no, variable));
        }

        /**
         * The direction he moves in, which GetDirection reads from the process.
         */
        void checkDirection(Checks& a_checks, RE::Actor& a_actor)
        {
            auto& process = *a_actor.currentProcess;
            auto& kept = process.middleHigh->rotation.z;
            const Restored keep(kept);
            kept = 1.25F;
            const float read = a_actor.GetDirection();
            process.SetDirection(-0.5F);
            a_checks.that(isNear(read, 1.25F, 0.0001F), "Actor::GetDirection", std::format("{:.3f} for 1.25 in the process", read));
            a_checks.that(isNear(kept, -0.5F, 0.0001F), "AIProcess::SetDirection", std::format("{:.3f} in the process for -0.5", kept));
        }

        /**
         * Outside a fight UpdateCombatData forgets the bit that a fight sets.
         */
        void checkCombatData(Checks& a_checks, RE::Actor& a_actor)
        {
            constexpr std::uint32_t COMBAT_BIT = 0x4000;
            if (a_actor.IsInCombat()) {
                a_checks.note("Actor::UpdateCombatData", "not judged: the settler fights");
                return;
            }
            a_actor.niFlags.flags |= COMBAT_BIT;
            a_actor.UpdateCombatData();
            const bool isLeft = (a_actor.niFlags.flags & COMBAT_BIT) != 0;
            a_actor.niFlags.flags &= ~COMBAT_BIT;
            a_checks.that(!isLeft, "Actor::UpdateCombatData", std::format("bit 0x4000 {} after it, out of combat", isLeft ? "still set" : "cleared"));
        }

        /**
         * What the game's GetRelationshipRank condition answers of a_subject toward a_target; NaN without the condition.
         */
        float relationshipRank(RE::Actor& a_subject, RE::Actor& a_target)
        {
            for (const auto& function : RE::SCRIPT_FUNCTION::GetScriptFunctions()) {
                if (function.functionName && std::string_view(function.functionName) == "GetRelationshipRank" && function.conditionFunction) {
                    RE::ConditionCheckParams params;
                    params.actionRef = &a_subject;
                    params.targetRef = &a_target;
                    float answer = std::numeric_limits<float>::quiet_NaN();
                    function.conditionFunction(params, &a_target, nullptr, answer);
                    return answer;
                }
            }
            return std::numeric_limits<float>::quiet_NaN();
        }

        /**
         * SetRelationshipRank as the game's GetRelationshipRank condition sees it, and back.
         */
        void checkRelationship(Checks& a_checks, RE::Actor& a_actor)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const float before = relationshipRank(a_actor, player);
            const std::int32_t other = isNear(before, 2.0F, 0.1F) ? 1 : 2;
            a_actor.SetRelationshipRank(&player, other);
            const float after = relationshipRank(a_actor, player);
            a_actor.SetRelationshipRank(&player, std::isnan(before) ? 0 : static_cast<std::int32_t>(before));
            const float back = relationshipRank(a_actor, player);
            a_checks.that(isNear(after, static_cast<float>(other), 0.1F) && isNear(back, before, 0.1F),
                "Actor::SetRelationshipRank",
                std::format("{} before, {} after {}, {} put back", before, after, other, back));
        }

        void checkAnswers(Checks& a_checks, RE::Actor& a_actor)
        {
            checkKill(a_checks, a_actor);
            checkRace(a_checks, a_actor);
            checkBaseAndPackage(a_checks, a_actor);
            checkInjured(a_checks, a_actor);
            checkDirection(a_checks, a_actor);
            checkCombatData(a_checks, a_actor);
            checkRelationship(a_checks, a_actor);
        }

        // ------------------------------------------------------------------------------------------- the head's targets

        using Handle = RE::ObjectRefHandle;

        /**
         * The six reasons an actor looks somewhere, written by the probe in his high process data.
         */
        class Targets
        {
        public:
            static constexpr std::size_t COUNT = 6;

            explicit Targets(RE::HighProcessData& a_high)
                : _high(a_high)
            {
                for (std::size_t i = 0; i < COUNT; ++i) {
                    _handles[i] = _high.headTrackingTargets[i];
                    _flags[i] = _high.headTrackingTargetFlags[i];
                }
            }

            Targets(const Targets&) = delete;
            Targets& operator=(const Targets&) = delete;

            ~Targets()
            {
                for (std::size_t i = 0; i < COUNT; ++i) {
                    _high.headTrackingTargets[i] = _handles[i];
                    _high.headTrackingTargetFlags[i] = _flags[i];
                }
            }

            void fill(const Handle& a_target)
            {
                for (std::size_t i = 0; i < COUNT; ++i) {
                    put(i, a_target);
                }
            }

            void put(const std::size_t a_slot, const Handle& a_target)
            {
                _high.headTrackingTargets[a_slot] = a_target;
                _high.headTrackingTargetFlags[a_slot] = static_cast<bool>(a_target);
            }

            /**
             * The slots that still have a target, as digits: "012345" when none was cleared.
             */
            [[nodiscard]] std::string left() const
            {
                std::string slots;
                for (std::size_t i = 0; i < COUNT; ++i) {
                    if (_high.headTrackingTargetFlags[i] || _high.headTrackingTargets[i]) {
                        slots += static_cast<char>('0' + i);
                    }
                }
                return slots;
            }

        private:
            RE::HighProcessData& _high;
            std::array<Handle, COUNT> _handles{};
            std::array<bool, COUNT> _flags{};
        };

        /**
         * Each function that takes a head-tracking target away empties its own slot and no other, and the current target is the one of the
         * highest slot that has one.
         */
        void checkHeadTracking(Checks& a_checks, RE::Actor& a_actor)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto& process = *a_actor.currentProcess;
            const Handle target = player->GetHandle();
            const Handle self = a_actor.GetHandle();
            Targets targets(*process.high);
            const Restored timer(process.high->headTrackTargetTimer);

            targets.fill({});
            targets.put(1, self);
            targets.put(4, target);
            const bool highest = process.GetCurrentHeadTrackTarget() == target;
            targets.put(4, {});
            const bool next = process.GetCurrentHeadTrackTarget() == self;
            a_checks.that(highest && next, "AIProcess::GetCurrentHeadTrackTarget", std::format("slot 4's before slot 1's {}, slot 1's alone {}", highest, next));

            const auto cleared = [&](const std::string_view a_binding, const std::string_view a_left, const auto& a_clear) {
                targets.fill(target);
                a_clear();
                const auto left = targets.left();
                a_checks.that(left == a_left, a_binding, std::format("slots {} left of 012345", left.empty() ? "none" : left));
            };
            cleared("AIProcess::ClearDefaultHeadTrackTarget", "12345", [&] {
                process.ClearDefaultHeadTrackTarget(&a_actor);
            });
            cleared("AIProcess::ClearDialogHeadTrackTarget", "01245", [&] {
                process.ClearDialogHeadTrackTarget(&a_actor, false);
            });
            cleared("AIProcess::ClearScriptHeadTrackTarget", "01235", [&] {
                process.ClearScriptHeadTrackTarget(&a_actor);
            });
            cleared("AIProcess::RemoveHeadTrackTarget", "", [&] {
                process.RemoveHeadTrackTarget(&a_actor, player);
            });
            targets.fill(target);
            process.RemoveHeadTrackTarget(&a_actor, &a_actor);
            a_checks.that(targets.left() == "012345", "AIProcess::RemoveHeadTrackTarget (another's)", std::format("slots {} left", targets.left()));
        }

        /**
         * The getters of single values of the process, each with the member it reads written first.
         */
        void checkProcessValues(Checks& a_checks, RE::Actor& a_actor)
        {
            auto& process = *a_actor.currentProcess;
            auto& high = *process.high;
            {
                const Restored keep(high.breathTimer);
                high.breathTimer = 7.5F;
                const float read = process.GetBreathTimer();
                a_checks.that(isNear(read, 7.5F, 0.0001F), "AIProcess::GetBreathTimer", std::format("{:.3f} for 7.5", read));
            }
            {
                const Restored keep(process.essentialDownTimer);
                process.essentialDownTimer = 3.25F;
                const float read = process.GetEssentialDownTimer();
                a_checks.that(isNear(read, 3.25F, 0.0001F), "AIProcess::GetEssentialDownTimer", std::format("{:.3f} for 3.25", read));
            }
            {
                const Restored keep(high.itemEquipQueued);
                high.itemEquipQueued = false;
                const bool off = process.IsItemEquipQueued();
                high.itemEquipQueued = true;
                const bool on = process.IsItemEquipQueued();
                a_checks.that(!off && on, "AIProcess::IsItemEquipQueued", std::format("{} / {} for false / true", off, on));
            }
            {
                const Restored keepRotation(high.lastGraphAllowRotation);
                const Restored keepDriven(high.lastGraphDriven);
                high.lastGraphAllowRotation = true;
                high.lastGraphDriven = false;
                bool first = false;
                bool second = true;
                process.GetLastGraphMotionVariables(first, second);
                a_checks.that(first && !second,
                    "AIProcess::GetLastGraphMotionVariables",
                    std::format("{}, {} for lastGraphAllowRotation true, lastGraphDriven false", first, second));
            }
            {
                const Restored keep(process.currentPackage.target);
                process.currentPackage.target = RE::PlayerCharacter::GetSingleton()->GetHandle();
                const bool isIt = a_actor.GetCurrentPackageTarget() == process.currentPackage.target;
                process.currentPackage.target = Handle();
                const bool isNone = !a_actor.GetCurrentPackageTarget();
                a_checks.that(isIt && isNone, "Actor::GetCurrentPackageTarget", std::format("the package's target {}, none without one {}", isIt, isNone));
            }
        }

        // ------------------------------------------------------------------------------------------- the gun's rounds

        struct GunRun
        {
            RE::ObjectRefHandle settler;
            std::uint32_t since = 0;
            bool given = false;
            Checks checks;
        };

        /**
         * The settler's own copy of the pistol in his hand: the equipped weapon, or null.
         */
        RE::EquippedWeaponData* gunInHand(RE::Actor& a_actor, RE::EquippedItem& a_item)
        {
            if (!a_actor.currentProcess->GetEquippedItem(RE::BGSEquipIndex{ 0 }, a_item) || !a_item.item.object || a_item.item.object->GetFormID() != GUN) {
                return nullptr;
            }
            return className(a_item.data.get()) == "EquippedWeaponData" ? static_cast<RE::EquippedWeaponData*>(a_item.data.get()) : nullptr;
        }

        /**
         * The rounds in a settler's pistol: both setters write the equipped weapon's count, the share is of the clip its instance holds,
         * and the pistol's equip index is the one it is equipped at.
         */
        void checkRounds(Checks& a_checks, RE::Actor& a_actor, const RE::EquippedItem& a_item, RE::EquippedWeaponData& a_weapon)
        {
            const RE::BGSEquipIndex hand{ 0 };
            const auto* instance = static_cast<const RE::TESObjectWEAP::InstanceData*>(a_item.item.instanceData.get());
            auto* record = a_item.item.object->As<RE::TESObjectWEAP>();
            const std::uint32_t capacity = instance ? instance->ammoCapacity : record->weaponData.ammoCapacity;
            const auto before = a_weapon.ammoCount;

            a_actor.SetCurrentAmmoCount(hand, 5);
            const auto byActor = a_weapon.ammoCount;
            a_actor.currentProcess->SetCurrentAmmoCount(hand, 3);
            const auto byProcess = a_weapon.ammoCount;
            const auto read = a_actor.GetCurrentAmmoCount(hand);
            const float share = a_actor.GetAmmoClipPercentage(hand);
            a_weapon.ammoCount = before;
            a_checks.that(byActor == 5, "Actor::SetCurrentAmmoCount", std::format("{} for 5", byActor));
            a_checks.that(byProcess == 3, "AIProcess::SetCurrentAmmoCount", std::format("{} for 3", byProcess));
            a_checks.that(read == 3, "Actor::GetCurrentAmmoCount", std::format("{} for 3", read));
            a_checks.that(capacity > 0 && isNear(share, 3.0F / static_cast<float>(capacity), 0.0001F),
                "Actor::GetAmmoClipPercentage",
                std::format("{:.4f} for 3 of {}", share, capacity));

            const RE::BGSObjectInstanceT<RE::TESObjectWEAP> gun{ record, a_item.item.instanceData.get() };
            const auto index = a_actor.GetWeaponEquipIndex(gun);
            a_checks.that(index.index == a_item.equipIndex.index, "Actor::GetWeaponEquipIndex", std::format("{}, equipped at {}", index.index, a_item.equipIndex.index));
        }

        Step rounds(Context& ctx)
        {
            auto& run = ctx.state<GunRun>();
            const auto done = [&](const char* a_wrong = nullptr) {
                run.checks.report(ctx);
                removeSettler(ctx, run.settler);
                return a_wrong ? Step::fail(a_wrong) : run.checks.result();
            };
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.settler.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(GUN);
            if (!actor || !gun) {
                return done("the settler or the pistol is gone");
            }
            if (!run.given) {
                if (!actor->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh || ctx.step() < 60) {
                    return ctx.step() < PLACING_FRAMES ? Step::next() : done("the settler never loaded");
                }
                f4cf::game::addToInventory(*actor, *gun->weaponData.ammo, 24);
                f4cf::game::addToInventory(*actor, *gun, 1);
                RE::ActorEquipManager::GetSingleton()->EquipObject(actor, RE::BGSObjectInstance(gun, nullptr), 0, 1, nullptr, false, true, false, true, false);
                run.given = true;
                run.since = ctx.step();
                return Step::next();
            }
            RE::EquippedItem item{ RE::BGSObjectInstance(nullptr, nullptr), nullptr, RE::BGSEquipIndex{ 0 }, nullptr };
            auto* weapon = gunInHand(*actor, item);
            if (!weapon) {
                return ctx.step() - run.since < PLACING_FRAMES ? Step::next() : done("the pistol never got into the settler's hand");
            }
            checkRounds(run.checks, *actor, item, *weapon);
            return done();
        }
    }

    REBENCH_PROBE("audit", "actor-answers", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "a settler of its own asked with the flag that decides each answer off and on: who may kill him, water, talk, rumors, gravity, his package; "
                           "injured, direction, combat data and the relationship rank set and read elsewhere",
        },
        [](Context& ctx) -> Step {
            return onSettler(ctx, checkAnswers);
        });

    REBENCH_PROBE("audit", "head-tracking", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "the six head-tracking slots of a settler's process: each Clear function empties its own, RemoveHeadTrackTarget all with that target, and the "
                           "current target is the highest slot's",
        },
        [](Context& ctx) -> Step {
            return onSettler(ctx, checkHeadTracking);
        });

    REBENCH_PROBE("audit", "process-values", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "the process's breath and essential-down timers, queued equip, last graph motion and package target, each read after its member is written",
        },
        [](Context& ctx) -> Step {
            return onSettler(ctx, checkProcessValues);
        });

    REBENCH_PROBE("audit", "gun-rounds", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "a settler of its own with a pistol: the rounds the actor's and the process's setters write into the equipped weapon, their share of the clip and "
                           "the pistol's equip index",
        },
        [](Context& ctx) -> Step {
            return rounds(ctx);
        });
}
