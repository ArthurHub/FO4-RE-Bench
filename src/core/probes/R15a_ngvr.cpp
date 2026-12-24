// Round 15a (r15a), ngvr: engine functions NGVR (a flat 1.11.240 plugin) calls or hooks that FO4-CommonLib lacked.
// Main::Swap and Main::StartUp watched while the engine runs them; on a settler of the probe's: GetCurrentAttackData,
// AIProcess::UpdateKnockState, bhkCharacterController::GetPosition, TESObjectREFR::UnLock, TerminalHacked::NotifyOfTerminalHacked; ClearOverrideColor and
// ActionPoints::AdjustActionPoints against the flag and the actor value they must leave.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r15a_ngvr
{
    namespace
    {
        using namespace d_common;

        // ---------------------------------------------------------------------------------------------------------
        // Main::Swap and Main::StartUp, watched

        re::WatchSpec swapSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1075087, 2228913) };
            return { .binding = "Main::Swap", .function = at.address(), .prologues = { "48895C240857", "48895C240857", "48895C240857", "488BC448894808" } };
        }

        re::WatchSpec startUpSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(665510, 2228907) };
            return { .binding = "Main::StartUp", .function = at.address(), .prologues = { "4055574156", "4055574155", "4055574155", "4055574156" } };
        }

        /**
         * A watch that couldn't be written: a skip when the function starts with another module's jump, else a failure.
         */
        std::optional<Step> unwritten(const re::Watch& a_watch, const re::WatchSpec& a_spec)
        {
            if (a_watch.written()) {
                return std::nullopt;
            }
            const auto why = std::format("{} not watched: {}", a_spec.binding, a_watch.failure());
            return *reinterpret_cast<const std::uint8_t*>(a_spec.function) == 0xE9 ? Step::skip(why + " (another module's jump at its start)") : Step::fail(why);
        }

        /**
         * Main::Swap runs once a frame on Main's singleton: over 30 frames it is called 20 to 40 times, always on it.
         */
        Step swapStep(Context& ctx)
        {
            struct State
            {
                std::uint32_t before = 0;
            };

            // the hook's check outlives a run that times out: it counts into a static, not the run's state
            static std::atomic<std::uint32_t> wrong{ 0 };
            auto& state = ctx.state<State>();
            const auto spec = swapSpec();
            auto& watch = re::installWatch(spec);
            if (const auto bad = unwritten(watch, spec)) {
                return *bad;
            }
            if (ctx.step() == 0) {
                wrong = 0;
                watch.setAfter([](const re::WatchCall& a_call) {
                    if (a_call.args[0] != reinterpret_cast<std::uint64_t>(RE::Main::GetSingleton())) {
                        ++wrong;
                    }
                });
                state.before = watch.calls();
                return Step::next();
            }
            if (ctx.frame() < 30) {
                return Step::next();
            }
            watch.setAfter(nullptr);
            const auto calls = watch.calls() - state.before;
            ctx.note("calls", std::to_string(calls));
            if (wrong.load()) {
                return Step::fail(std::format("{} of {} calls weren't on Main's singleton", wrong.load(), calls));
            }
            return calls >= 20 && calls <= 40 ? Step::pass(std::format("{} calls in 30 frames, all on Main", calls))
                                              : Step::fail(std::format("{} calls in 30 frames, not one a frame", calls));
        }

        /**
         * Main::StartUp, recorded from plugin load: WinMain ran it once, before any probe.
         */
        Step startUpStep(Context& ctx)
        {
            const auto spec = startUpSpec();
            auto& watch = re::installWatch(spec, true);
            if (const auto bad = unwritten(watch, spec)) {
                return *bad;
            }
            ctx.note("calls", std::to_string(watch.calls()));
            return watch.calls() == 1 ? Step::pass("called once by the engine's start") : Step::fail(std::format("called {} times since plugin load", watch.calls()));
        }

        // ---------------------------------------------------------------------------------------------------------
        // A settler of the probe's

        /**
         * Registers a TerminalHacked sink for as long as it lives and keeps the handles it was sent.
         */
        class HackedSink final : public RE::BSTEventSink<RE::TerminalHacked::Event>
        {
        public:
            HackedSink()
            {
                if ((_source = RE::TerminalHacked::GetEventSource())) {
                    _source->RegisterSink(this);
                }
            }

            HackedSink(const HackedSink&) = delete;
            HackedSink& operator=(const HackedSink&) = delete;

            ~HackedSink() override
            {
                if (_source) {
                    _source->UnregisterSink(this);
                }
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TerminalHacked::Event& a_event, RE::BSTEventSource<RE::TerminalHacked::Event>*) override
            {
                seen.push_back(a_event.terminal.native_handle());
                return RE::BSEventNotifyControl::kContinue;
            }

            std::vector<std::uint32_t> seen;

        private:
            RE::BSTEventSource<RE::TerminalHacked::Event>* _source = nullptr;
        };

        /**
         * GetCurrentAttackData gives a pointer's address, null or a BGSAttackData by its RTTI.
         */
        std::optional<std::string> checkAttackData(RE::Actor& a_actor, const char* a_who)
        {
            auto& data = a_actor.GetCurrentAttackData();
            if (!&data) {
                return std::format("{}: no pointer", a_who);
            }
            if (const auto* attack = data.get()) {
                const auto name = re::rttiName(attack);
                if (!name || name->name.find("BGSAttackData") == std::string::npos) {
                    return std::format("{}: the attack data's class is {}", a_who, name ? name->name : "unknown");
                }
            }
            return std::nullopt;
        }

        /**
         * bhkCharacterController::GetPosition gives the actor's place in game units: within 64 units of its reference's.
         */
        std::optional<std::string> checkPosition(RE::Actor& a_actor)
        {
            auto* controller = a_actor.currentProcess ? a_actor.currentProcess->GetCharController() : nullptr;
            if (!controller) {
                return std::nullopt; // no controller yet: nothing to judge here
            }
            RE::NiPoint3 at;
            controller->GetPosition(at);
            const auto& ref = a_actor.data.location;
            const float dx = at.x - ref.x, dy = at.y - ref.y, dz = at.z - ref.z;
            if (!std::isfinite(dx + dy + dz) || dx * dx + dy * dy + dz * dz > 64.0F * 64.0F) {
                return std::format("GetPosition gave ({}, {}, {}), the settler is at ({}, {}, {})", at.x, at.y, at.z, ref.x, ref.y, ref.z);
            }
            return std::nullopt;
        }

        /**
         * UnLock opens a lock the probe gave the settler and locked with the tested REFR_LOCK::SetLocked.
         */
        std::optional<std::string> checkUnLock(RE::TESObjectREFR& a_ref)
        {
            auto* lock = a_ref.AddLock();
            if (!lock) {
                return "AddLock gave no lock";
            }
            lock->SetLocked(true);
            if (!(lock->flags & static_cast<std::uint8_t>(RE::REFR_LOCK::Flags::kLocked))) {
                return "SetLocked(true) didn't set kLocked";
            }
            a_ref.UnLock();
            if (lock->flags & static_cast<std::uint8_t>(RE::REFR_LOCK::Flags::kLocked)) {
                return "UnLock left kLocked set";
            }
            return std::nullopt;
        }

        /**
         * On a settler of the probe's: GetCurrentAttackData (and the player's), UpdateKnockState leaving a standing
         * actor's knock state as it is, UnLock, NotifyOfTerminalHacked's event with the settler's handle.
         */
        Step settlerStep(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle handle;
                std::shared_ptr<HackedSink> sink; // std::any keeps only copyable state
                std::optional<std::string> why;
            };

            auto& state = ctx.state<State>();
            const auto finish = [&](Step a_step) {
                state.sink.reset();
                removeSettler(ctx, state.handle);
                return a_step;
            };
            if (ctx.step() == 0) {
                state.handle = placeSettler(ctx);
                return state.handle ? Step::next() : Step::fail("no settler placed");
            }
            const auto reference = state.handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return finish(Step::fail("the settler is gone"));
            }
            if (!state.sink) {
                if (!actor->Get3D() || !actor->currentProcess) {
                    return ctx.frame() < 120 ? Step::next() : finish(Step::fail("the settler got no 3D or AI process"));
                }
                state.why = checkAttackData(*actor, "settler");
                if (!state.why) {
                    state.why = checkAttackData(*RE::PlayerCharacter::GetSingleton(), "player");
                }
                if (!state.why) {
                    const auto before = actor->knockState;
                    actor->currentProcess->UpdateKnockState(*actor);
                    if (actor->knockState != before) {
                        state.why = std::format("UpdateKnockState moved a standing actor's knock state from {} to {}", before, static_cast<std::uint32_t>(actor->knockState));
                    }
                }
                if (!state.why) {
                    state.why = checkPosition(*actor);
                }
                if (!state.why) {
                    state.why = checkUnLock(*actor);
                }
                if (state.why) {
                    return finish(Step::fail(*state.why));
                }
                state.sink = std::make_shared<HackedSink>();
                RE::TerminalHacked::NotifyOfTerminalHacked(state.handle);
                return Step::next();
            }
            // the event source may hand the event on later in the frame
            const auto& seen = state.sink->seen;
            const bool got = std::ranges::find(seen, state.handle.native_handle()) != seen.end();
            if (!got && ctx.frame() < 150) {
                return Step::next();
            }
            ctx.note("hacked events", std::to_string(seen.size()));
            return finish(got ? Step::pass("attack data, knock state, UnLock and the hacked event as expected")
                              : Step::fail("NotifyOfTerminalHacked sent no event with the settler's handle"));
        }

        // ---------------------------------------------------------------------------------------------------------
        // ClearOverrideColor and AdjustActionPoints

        /**
         * ClearOverrideColor clears the VATS target's override flag the probe set (its global, read by
         * ImageSpaceEffectVatsTarget's update); AdjustActionPoints costs nothing for nothing, leaves the player's action
         * points alone and gives a finite cost for a ranged attack.
         */
        Step vatsApStep(Context& ctx)
        {
            static REL::Relocation<std::uint8_t*> overrideOn{ REL::RelocationID(384369, 2712810) };
            const auto was = *overrideOn;
            *overrideOn = 1;
            RE::ImageSpaceEffectVatsTarget::ClearOverrideColor();
            const auto after = *overrideOn;
            *overrideOn = was;
            if (after != 0) {
                return Step::fail("ClearOverrideColor left the override flag set");
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* values = RE::ActorValue::GetSingleton();
            if (!player || !values || !values->actionPoints) {
                return Step::skip("no player or action point value");
            }
            const float ap = player->GetActorValue(*values->actionPoints);
            const float none = RE::ActionPoints::AdjustActionPoints(RE::ActionPoints::Action::kRanged, 0.0F, true, false);
            const float ranged = RE::ActionPoints::AdjustActionPoints(RE::ActionPoints::Action::kRanged, 10.0F, true, false);
            ctx.note("cost of 10 ranged", std::format("{}", ranged));
            if (!common::fEqual(player->GetActorValue(*values->actionPoints), ap)) {
                return Step::fail("AdjustActionPoints changed the player's action points");
            }
            if (!common::fEqual(none, 0.0F)) {
                return Step::fail(std::format("a cost of 0 came back as {}", none));
            }
            if (!std::isfinite(ranged) || ranged <= 0.0F) {
                return Step::fail(std::format("a ranged cost of 10 came back as {}", ranged));
            }
            return Step::pass(std::format("override flag cleared; ranged 10 costs {}", ranged));
        }
    }

    REBENCH_PROBE("R15a", "ngvr-frame-watches", Safety::Safe,
        { .kind = Kind::Hook, .needs = { "world" }, .frameBudget = 60, .description = "Main::Swap, watched for 30 frames: called once a frame, always on Main's singleton" },
        swapStep);

    REBENCH_PROBE("R15a", "ngvr-main-startup", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "Main::StartUp, recorded from plugin load: the engine's start called it once",
            .atLoad =
                [] {
                    re::installWatch(startUpSpec(), true);
                } },
        startUpStep);

    REBENCH_PROBE("R15a", "ngvr-settler-calls", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "On a settler of the probe's: GetCurrentAttackData (null or a BGSAttackData by RTTI, the player's too), the character "
                           "controller's GetPosition near the reference's, "
                           "UpdateKnockState leaves a standing actor's knock state, UnLock clears a lock locked by SetLocked, "
                           "NotifyOfTerminalHacked sends TerminalHacked's event with the settler's handle" },
        settlerStep);

    REBENCH_PROBE("R15a", "ngvr-vats-ap", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "ClearOverrideColor clears the VATS target's override flag; AdjustActionPoints: 0 for 0, a finite ranged "
                           "cost, the player's action points unchanged" },
        vatsApStep);

    // =================================================================================================================
    // Second batch: HitMe, ContainsCharacterRefr, CalcAttackActionPointsDrain, RotateLockpick, UpdateSpeaker,
    // SendFlashMeterMessage. Workshop's UpdateItemHold/PanDistance have none (see the rows' notes).

    namespace
    {
        // ---------------------------------------------------------------------------------------------------------
        // Actor::HitMe: the queued hit lands on a settler of the probe's

        /**
         * HitMe queues a 10-point hit of the player's on a settler; the settler's health drops within 120 frames.
         * The HitData lives until the probe ends, in case the queue keeps its address.
         */
        Step hitMeStep(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle handle;
                std::shared_ptr<RE::ScopedHitData> hit; // std::any keeps only copyable state
                float before = 0.0F;
                std::uint32_t sentAt = 0;
            };

            auto& state = ctx.state<State>();
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, state.handle);
                state.hit.reset();
                return a_step;
            };
            if (ctx.step() == 0) {
                state.handle = placeSettler(ctx);
                return state.handle ? Step::next() : Step::fail("no settler placed");
            }
            const auto reference = state.handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* health = RE::ActorValue::GetSingleton()->health;
            if (!actor || !health) {
                return finish(Step::fail("the settler or the health value is gone"));
            }
            if (!state.hit) {
                if (!actor->Get3D() || !actor->currentProcess) {
                    return ctx.frame() < 120 ? Step::next() : finish(Step::fail("the settler got no 3D or AI process"));
                }
                state.before = actor->GetActorValue(*health);
                state.hit = std::make_shared<RE::ScopedHitData>();
                (*state.hit)->InitializeHitData(RE::PlayerCharacter::GetSingleton(), actor, 10.0F);
                actor->HitMe(**state.hit);
                state.sentAt = ctx.frame();
                return Step::next();
            }
            const float now = actor->GetActorValue(*health);
            if (now < state.before - 1.0F) {
                return finish(Step::pass(std::format("health {} -> {} after the queued hit", state.before, now)));
            }
            return ctx.frame() - state.sentAt < 120 ? Step::next() : finish(Step::fail(std::format("health stays {} 120 frames after HitMe", now)));
        }

        // ---------------------------------------------------------------------------------------------------------
        // Watched while the engine runs them: ContainsCharacterRefr, UpdateSpeaker; the HUD sender under
        // SendFlashMeterMessage

        re::WatchSpec containsSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1291193, 2214404) };
            return { .binding = "BGSSynchronizedAnimationInstance::ContainsCharacterRefr",
                .function = at.address(),
                .prologues = { "48895C2410", "4055565741", "4055565741", "48895C2410" } };
        }

        re::WatchSpec speakerSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(386558, 2227151) };
            return { .binding = "MenuTopicManager::UpdateSpeaker", .function = at.address(), .prologues = { "4055534154", "4055534154", "4055534154", "4055534154" } };
        }

        re::WatchSpec hudSenderSpec()
        {
            // the HUD message sender SendFlashMeterMessage jumps to (rcx queue, dl 1, r8 0, r9 the value's form ID)
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(890915, 2222506, 0xAFD2B0) };
            return { .binding = "SendHUDMessage's sender (SendFlashMeterMessage's callee)",
                .function = at.address(),
                .prologues = { "48895C2410", "48896C2410", "48896C2410", "48895C2410" } };
        }

        /**
         * Watches a_spec for up to 600 frames and judges each call a_judge saw; none seen is a skip (the engine never
         * reached it in this session).
         */
        Step watchFor(Context& ctx, const re::WatchSpec& a_spec, const std::function<std::optional<std::string>(const re::WatchCall&)>& a_judge, const char* a_when)
        {
            auto& watch = re::installWatch(a_spec);
            if (const auto bad = unwritten(watch, a_spec)) {
                return *bad;
            }
            if (ctx.step() == 0) {
                watch.clear();
                return Step::next();
            }
            if (watch.calls() < 3 && ctx.frame() < 600) {
                return Step::next();
            }
            ctx.note("calls", std::to_string(watch.calls()));
            if (watch.calls() == 0) {
                return Step::skip(std::format("not reached in this session: {} ran no call in 600 frames ({})", a_spec.binding, a_when));
            }
            for (const auto& call : watch.recent()) {
                if (const auto why = a_judge(call)) {
                    return Step::fail(*why);
                }
            }
            return Step::pass(std::format("{} calls as expected", watch.calls()));
        }

        Step containsStep(Context& ctx)
        {
            return watchFor(
                ctx,
                containsSpec(),
                [](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto name = re::rttiName(reinterpret_cast<const void*>(a_call.args[0]));
                    if (!name || name->name.find("BGSSynchronizedAnimationInstance") == std::string::npos) {
                        return std::format("called on a {}", name ? name->name : "object with no RTTI");
                    }
                    return (a_call.result & 0xFF) <= 1 ? std::nullopt : std::optional<std::string>("an answer that isn't a bool");
                },
                "it runs during a synchronized (paired) animation");
        }

        Step speakerStep(Context& ctx)
        {
            return watchFor(
                ctx,
                speakerSpec(),
                [](const re::WatchCall& a_call) -> std::optional<std::string> {
                    return a_call.args[0] == reinterpret_cast<std::uint64_t>(RE::MenuTopicManager::GetSingleton())
                               ? std::nullopt
                               : std::optional<std::string>("not called on MenuTopicManager's singleton");
                },
                "it runs while a conversation does");
        }

        /**
         * SendFlashMeterMessage(action points) reaches the HUD sender with the value's form ID in r9 and dl 1.
         */
        Step flashMeterStep(Context&)
        {
            const auto spec = hudSenderSpec();
            auto& watch = re::installWatch(spec);
            if (const auto bad = unwritten(watch, spec)) {
                return *bad;
            }
            auto* ap = RE::ActorValue::GetSingleton()->actionPoints;
            if (!ap) {
                return Step::skip("no action point value");
            }
            watch.clear();
            RE::SendHUDMessage::SendFlashMeterMessage(*ap);
            for (const auto& call : watch.recent()) {
                if (static_cast<std::uint32_t>(call.args[3]) == ap->GetFormID() && (call.args[1] & 0xFF) == 1) {
                    return Step::pass("the sender got the action point value's form ID");
                }
            }
            return Step::fail(std::format("the sender saw {} calls, none with form ID {:08X}", watch.calls(), ap->GetFormID()));
        }

        // ---------------------------------------------------------------------------------------------------------
        // CombatFormulas::CalcAttackActionPointsDrain on the player's race's attacks

        /**
         * Every attack of the player's race costs a finite, non-negative amount with the 10mm and the laser gun; a
         * bash (AttackData flag 0x2) costs a setting's amount (> 0), the same with either weapon.
         */
        Step attackDrainStep(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* race = player ? player->race : nullptr;
            auto* map = race ? race->attackDataMap.get() : nullptr;
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x4822);
            auto* laser = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x9983B);
            if (!map || !pistol || !laser) {
                return Step::skip("no race attack map or no 10mm / laser gun");
            }
            RE::BGSObjectInstanceT<RE::TESObjectWEAP> first{ pistol, nullptr };
            RE::BGSObjectInstanceT<RE::TESObjectWEAP> second{ laser, nullptr };
            auto* owner = static_cast<RE::ActorValueOwner*>(player);
            std::uint32_t attacks = 0, bashes = 0;
            for (auto& entry : map->attackDataMap) {
                auto* data = entry.second.get();
                if (!data) {
                    continue;
                }
                ++attacks;
                const float a = RE::CombatFormulas::CalcAttackActionPointsDrain(owner, data, first);
                const float b = RE::CombatFormulas::CalcAttackActionPointsDrain(owner, data, second);
                if (!std::isfinite(a) || !std::isfinite(b) || a < 0.0F || b < 0.0F) {
                    return Step::fail(std::format("attack {} costs {} / {}", data->event.c_str(), a, b));
                }
                if (data->data.flags & 0x2) {
                    ++bashes;
                    if (!(a > 0.0F) || !common::fEqual(a, b)) {
                        return Step::fail(std::format("bash {} costs {} with the 10mm, {} with the laser", data->event.c_str(), a, b));
                    }
                }
            }
            ctx.note("attacks", std::format("{} ({} bashes)", attacks, bashes));
            return attacks ? Step::pass(std::format("{} attacks priced, {} bashes weapon-independent", attacks, bashes)) : Step::skip("the race has no attacks");
        }

        // ---------------------------------------------------------------------------------------------------------
        // LockpickingMenu::RotateLockpick on a lock of the probe's own

        constexpr RE::TESFormID LOCK_BOX = 0x1930B; // the toolbox R13 places
        constexpr RE::TESFormID BOBBY_PIN = 0xA;

        /**
         * A toolbox of the probe's, locked at level 0 with the tested AddLock / SetLocked, opened in LockpickingMenu;
         * RotateLockpick(10) then (-10) moves pickAngle by -10 and back (the engine clamps to its range); the menu is
         * closed and the box deleted after.
         */
        Step rotatePickStep(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle box;
                int phase = 0;
                std::uint32_t phaseAt = 0;
                std::optional<std::chrono::steady_clock::time_point> closedAt;
                std::optional<std::string> verdict;
                bool passed = false;
            };

            auto& state = ctx.state<State>();
            auto* ui = RE::UI::GetSingleton();
            const bool open = ui && ui->GetMenuOpen(RE::LockpickingMenu::MENU_NAME);
            const auto finish = [&](Step a_step) {
                if (const auto reference = state.box ? state.box.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                state.box = {};
                return a_step;
            };
            switch (state.phase) {
            case 0: {
                auto* base = RE::TESForm::GetFormByID<RE::TESObjectCONT>(LOCK_BOX);
                auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!base || !pin || !player) {
                    return Step::skip("no toolbox, bobby pin or player");
                }
                if (player->GetInventoryObjectCount(pin) == 0) {
                    f4cf::game::addToInventory(*player, *pin, 2);
                }
                auto position = player->data.location;
                position.x += std::sin(player->data.angle.z) * 120.0F;
                position.y += std::cos(player->data.angle.z) * 120.0F;
                state.box = f4cf::game::placeInWorld(*base, position, 0.0F);
                if (const auto reference = state.box ? state.box.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.ownRef(reference->GetFormID());
                    state.phase = 1;
                    return Step::next();
                }
                return Step::fail("the toolbox wasn't placed");
            }
            case 1: {
                const auto reference = state.box.get();
                if (!reference) {
                    return finish(Step::fail("the toolbox is gone"));
                }
                if (!reference->Get3D()) {
                    return ctx.frame() < 120 ? Step::next() : finish(Step::fail("the toolbox got no 3D"));
                }
                auto* lock = reference->AddLock();
                if (!lock) {
                    return finish(Step::fail("AddLock gave no lock"));
                }
                lock->baseLevel = 0;
                lock->SetLocked(true);
                RE::LockpickingMenu::OpenLockpickingMenu(reference.get());
                state.phaseAt = ctx.frame();
                state.phase = 2;
                return Step::next();
            }
            case 2: {
                RE::Scaleform::Ptr<RE::IMenu> menu;
                if (open) {
                    menu = ui->GetMenu(RE::LockpickingMenu::MENU_NAME);
                }
                auto* lockpicking = static_cast<RE::LockpickingMenu*>(menu.get());
                if (!lockpicking || !lockpicking->modelsInit || lockpicking->animating) {
                    return ctx.frame() - state.phaseAt < 600 ? Step::next() : finish(Step::fail(open ? "the menu's models never got ready" : "LockpickingMenu didn't open"));
                }
                const float before = lockpicking->pickAngle;
                lockpicking->RotateLockpick(10.0F);
                const float turned = lockpicking->pickAngle;
                lockpicking->RotateLockpick(-10.0F);
                const float back = lockpicking->pickAngle;
                ctx.note("pickAngle", std::format("{} -> {} -> {}", before, turned, back));
                if (!(turned < before) || std::abs(turned - before) > 10.0001F) {
                    state.verdict = std::format("RotateLockpick(10) moved pickAngle from {} to {}", before, turned);
                } else if (common::fEqual(turned, before - 10.0F) && !common::fEqual(back, before)) {
                    state.verdict = std::format("RotateLockpick(-10) didn't bring pickAngle back to {} ({})", before, back);
                } else {
                    state.passed = true;
                }
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::LockpickingMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                state.phaseAt = ctx.frame();
                state.phase = 3;
                return Step::next();
            }
            default:
                if (open && ctx.frame() - state.phaseAt < 300) {
                    return Step::next();
                }
                if (open) {
                    return finish(Step::fail("LockpickingMenu didn't close"));
                }
                // the first lock of a session brings the tutorial's box 1 to 10 s after the menu closes; it pauses the
                // game until answered, so wait for it and close it
                if (ui->GetMenuOpen(RE::MessageBoxMenu::MENU_NAME)) {
                    RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                    ctx.note("tutorial box", "closed");
                    return Step::next();
                }
                if (!state.closedAt) {
                    state.closedAt = std::chrono::steady_clock::now();
                }
                if (std::chrono::steady_clock::now() - *state.closedAt < std::chrono::seconds(15)) {
                    return Step::next();
                }
                return finish(state.passed ? Step::pass("pickAngle moved by -10 and back") : Step::fail(*state.verdict));
            }
        }
    }

    REBENCH_PROBE("R15a", "ngvr-hit-me", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "Actor::HitMe queues a 10-point hit of the player's on a settler of the probe's: its health drops within 120 frames" },
        hitMeStep);

    REBENCH_PROBE("R15a", "ngvr-contains-character", Safety::Safe,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "BGSSynchronizedAnimationInstance::ContainsCharacterRefr, watched: on an instance by RTTI, a bool answer; "
                           "skipped when no paired animation runs" },
        containsStep);

    REBENCH_PROBE("R15a", "ngvr-update-speaker", Safety::Safe,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "MenuTopicManager::UpdateSpeaker, watched: called on MenuTopicManager's singleton; skipped when no "
                           "conversation runs" },
        speakerStep);

    REBENCH_PROBE("R15a", "ngvr-flash-meter", Safety::Safe,
        { .kind = Kind::Call, .frameBudget = 5, .description = "SendHUDMessage::SendFlashMeterMessage(action points) reaches the HUD sender (watched) with the value's form ID" },
        flashMeterStep);

    REBENCH_PROBE("R15a", "ngvr-attack-drain", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "CombatFormulas::CalcAttackActionPointsDrain on the player's race's attacks with two guns: finite, "
                           "non-negative; a bash's cost is the same with either gun" },
        attackDrainStep);

    REBENCH_PROBE("R15a", "ngvr-rotate-lockpick", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2400,
            .description = "LockpickingMenu::RotateLockpick on a locked toolbox of the probe's: pickAngle moves by -10 and back; the "
                           "menu is closed and the box deleted after" },
        rotatePickStep);
}
