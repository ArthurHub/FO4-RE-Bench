// r15c events: the global events r15c declares (their sources and payloads, judged through the engine's own sends), and
// the load-time watch that reaches Scaleform's Event::Wait / WaitCondition::Wait through the engine's own movie loads
// instead of a movie of the probe's (R13/render-scaleform-waits crashed releasing its movie). See port/r15c/events/notes.md.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DSites.h"
#include "core/probes/DWatches.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r15_events
{
    namespace
    {
        using namespace d_common;

        /**
         * A sink of the probe's on an engine source: keeps a copy of each event it gets, and what a_read took from the
         * game when it came (on the sending thread). Unregisters when destroyed.
         */
        template <class Event>
        class Listener final : public RE::BSTEventSink<Event>
        {
        public:
            explicit Listener(RE::BSTEventSource<Event>* a_source, std::function<std::uint32_t()> a_read = nullptr)
                : _source(a_source),
                  _read(std::move(a_read))
            {
                if (_source) {
                    _source->RegisterSink(this);
                }
            }

            Listener(const Listener&) = delete;
            Listener& operator=(const Listener&) = delete;

            ~Listener() override
            {
                if (_source) {
                    _source->UnregisterSink(this);
                }
            }

            RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
            {
                const std::scoped_lock lock(_lock);
                _events.push_back(a_event);
                _reads.push_back(_read ? _read() : 0);
                return RE::BSEventNotifyControl::kContinue;
            }

            [[nodiscard]] std::vector<Event> events() const
            {
                const std::scoped_lock lock(_lock);
                return _events;
            }

            [[nodiscard]] std::vector<std::uint32_t> reads() const
            {
                const std::scoped_lock lock(_lock);
                return _reads;
            }

        private:
            RE::BSTEventSource<Event>* _source;
            std::function<std::uint32_t()> _read;
            mutable std::mutex _lock;
            std::vector<Event> _events;
            std::vector<std::uint32_t> _reads;
        };

        /**
         * Whether a_source is the engine's BSTGlobalEvent::EventSource of a_event (RTTI): the source global's ID is right.
         */
        std::optional<std::string> isSourceOf(Context& ctx, const void* a_source, const std::string& a_event)
        {
            const auto name = className(a_source);
            ctx.note(a_event, name);
            if (name.find("EventSource") == std::string::npos || name.find(a_event) == std::string::npos || name.find("BSTValueRequestEvent") != std::string::npos) {
                return std::format("{}'s source is {}, not BSTGlobalEvent::EventSource<{}>", a_event, name, a_event);
            }
            return std::nullopt;
        }

        Step sourcesStep(Context& ctx)
        {
            const std::vector<std::optional<std::string>> checks{
                isSourceOf(ctx, RE::AnimationDataCleanupEvent::GetEventSource(), "AnimationDataCleanupEvent"),
                isSourceOf(ctx, RE::AnimationDataSetupEvent::GetEventSource(), "AnimationDataSetupEvent"),
                isSourceOf(ctx, RE::BinkMovieStoppedPlayingEvent::GetEventSource(), "BinkMovieStoppedPlayingEvent"),
                isSourceOf(ctx, RE::ClearHUDMessagesEvent::GetEventSource(), "ClearHUDMessagesEvent"),
                isSourceOf(ctx, RE::ClearQuickContainerEvent::GetEventSource(), "ClearQuickContainerEvent"),
                isSourceOf(ctx, RE::EndLoadGameEvent::GetEventSource(), "EndLoadGameEvent"),
                isSourceOf(ctx, RE::MeleeAttackJustReleasedEvent::GetEventSource(), "MeleeAttackJustReleasedEvent"),
                isSourceOf(ctx, RE::QueueSurvivalBumpDownMessage::GetEventSource(), "QueueSurvivalBumpDownMessage"),
                isSourceOf(ctx, RE::RevertPlayerCharacterEvent::GetEventSource(), "RevertPlayerCharacterEvent"),
                isSourceOf(ctx, RE::HUDEnemyHealthDisplayEvent::GetEventSource(), "HUDEnemyHealthDisplayEvent"),
                isSourceOf(ctx, RE::HUDObjectiveDisplayEvent::GetEventSource(), "HUDObjectiveDisplayEvent"),
                isSourceOf(ctx, RE::HUDNotificationDisplayEvent::GetEventSource(), "HUDNotificationDisplayEvent"),
                isSourceOf(ctx, RE::SaveLoadMessageStringEvent::GetEventSource(), "SaveLoadMessageStringEvent"),
                isSourceOf(ctx, RE::ShowHUDMessageEvent::GetEventSource(), "ShowHUDMessageEvent"),
                isSourceOf(ctx, RE::HUDMessageDisplayDataEvent::GetEventSource(), "HUDMessageDisplayDataEvent"),
                isSourceOf(ctx, RE::ExperienceMeterDisplayEvent::GetEventSource(), "ExperienceMeterDisplayEvent"),
                isSourceOf(ctx, RE::FaderMenuDisplayState::GetEventSource(), "FaderMenuDisplayState"),
                isSourceOf(ctx, RE::AutoLoadDoorRolloverEvent::GetEventSource(), "AutoLoadDoorRolloverEvent"),
                isSourceOf(ctx, RE::ConditionBoyEvent::GetEventSource(), "ConditionBoyEvent"),
                isSourceOf(ctx, RE::DirectionalHitIndicatorResultEvent::GetEventSource(), "DirectionalHitIndicatorResultEvent"),
                isSourceOf(ctx, RE::ExplosiveIndicatorResultEvent::GetEventSource(), "ExplosiveIndicatorResultEvent"),
                isSourceOf(ctx, RE::PlayerActiveEffectIconsEvent::GetEventSource(), "PlayerActiveEffectIconsEvent"),
                isSourceOf(ctx, RE::VATSCommandTargetEvent::GetEventSource(), "VATSCommandTargetEvent"),
                isSourceOf(ctx, RE::VATSForcedEnemyHealthPercentEvent::GetEventSource(), "VATSForcedEnemyHealthPercentEvent"),
                isSourceOf(ctx, RE::PlayerSetWeaponStateEvent::GetEventSource(), "PlayerSetWeaponStateEvent"),
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
                isSourceOf(ctx, RE::PausedPlayerUpdateEvent::GetEventSource(), "PausedPlayerUpdateEvent"),
                isSourceOf(ctx, RE::UIHUDOpacityUpdateEvent::GetEventSource(), "UIHUDOpacityUpdateEvent"),
#endif
            };
            if (const auto failure = firstOf(checks)) {
                return Step::fail(*failure);
            }
            return Step::pass("every declared source is the engine's EventSource of its event (RTTI)");
        }

        // ---- events-hud-message: SendHUDMessage::ShowHUDMessage's ShowHUDMessageEvent, then the HUD model's value

        constexpr const char* HUD_TEXT = "RE Bench R15 HUD message";

        struct HudState
        {
            std::shared_ptr<Listener<RE::ShowHUDMessageEvent>> shown;
            std::shared_ptr<Listener<RE::HUDMessageDisplayDataEvent>> displayed;
            std::uint32_t waited = 0;
        };

        Step hudMessageStep(Context& ctx)
        {
            auto& state = ctx.state<HudState>();
            if (ctx.step() == 0) {
                state.shown = std::make_shared<Listener<RE::ShowHUDMessageEvent>>(RE::ShowHUDMessageEvent::GetEventSource());
                state.displayed = std::make_shared<Listener<RE::HUDMessageDisplayDataEvent>>(RE::HUDMessageDisplayDataEvent::GetEventSource());
                RE::SendHUDMessage::ShowHUDMessage(HUD_TEXT, "", false, true);
                return Step::next();
            }
            const auto shown = state.shown->events();
            const auto ours = std::find_if(shown.begin(), shown.end(), [](const auto& a_event) {
                return a_event.message == HUD_TEXT;
            });
            if (ours == shown.end()) {
                state.shown.reset();
                state.displayed.reset();
                return Step::fail(std::format("ShowHUDMessage sent {} ShowHUDMessageEvent(s), none with the probe's text in message (+00)", shown.size()));
            }
            if (ours->throttle || !ours->warning || ours->unk12 || !ours->sound.empty()) {
                state.shown.reset();
                state.displayed.reset();
                return Step::fail(
                    std::format("the event's flags are throttle {} warning {} unk12 {} (sent false, true; the engine adds false)", ours->throttle, ours->warning, ours->unk12));
            }
            const auto displayed = state.displayed->events();
            const auto shownOnHud = std::find_if(displayed.begin(), displayed.end(), [](const auto& a_event) {
                return a_event.optionalValue.has_value() && a_event.optionalValue.value().message == HUD_TEXT;
            });
            if (shownOnHud == displayed.end() && ++state.waited < 240) {
                return Step::next();
            }
            ctx.note("HUDMessageDisplayDataEvent",
                shownOnHud == displayed.end() ? std::format("{} events, none with the text in 240 frames", displayed.size())
                                              : "the HUD showed it: value's message and has-value flag (+18) read right");
            state.shown.reset();
            state.displayed.reset();
            return Step::pass("ShowHUDMessageEvent carries the message at +00 and the flags at +10 / +11 as ShowHUDMessage sent them");
        }

        // ---- events-weapon-state: PlayerSetWeaponStateEvent's value against the player's weapon state when it comes

        struct WeaponState
        {
            std::shared_ptr<Listener<RE::PlayerSetWeaponStateEvent>> listener;
            bool wasDrawn = false;
            std::uint32_t stateBefore = 0;
            std::uint32_t waited = 0;
            bool started = false;
        };

        Step weaponStateStep(Context& ctx)
        {
            auto& state = ctx.state<WeaponState>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return Step::skip("no player");
            }
            if (!state.started) {
                // a draw or sheathe still running (an earlier probe's) would swallow this one: wait for sheathed (0) or drawn (3)
                const auto now = static_cast<std::uint32_t>(player->GetWeaponState());
                if (now != 0 && now != 3) {
                    return ctx.step() < 300 ? Step::next() : Step::skip(std::format("the weapon state stayed {} for 300 frames", now));
                }
                state.started = true;
                state.wasDrawn = player->GetWeaponMagicDrawn();
                state.stateBefore = static_cast<std::uint32_t>(player->GetWeaponState());
                state.listener = std::make_shared<Listener<RE::PlayerSetWeaponStateEvent>>(RE::PlayerSetWeaponStateEvent::GetEventSource(), [] {
                    return static_cast<std::uint32_t>(RE::PlayerCharacter::GetSingleton()->GetWeaponState());
                });
                player->DrawWeaponMagicHands(!state.wasDrawn);
                return Step::next();
            }
            if (++state.waited < 180) {
                return Step::next();
            }
            const auto events = state.listener->events();
            const auto reads = state.listener->reads();
            state.listener.reset();
            const auto stateAfter = static_cast<std::uint32_t>(player->GetWeaponState());
            player->DrawWeaponMagicHands(state.wasDrawn);
            ctx.note("weapon state before / after", std::format("{} / {}", state.stateBefore, stateAfter));
            std::string seen;
            std::size_t valued = 0;
            for (std::size_t i = 0; i < events.size(); ++i) {
                const auto& value = events[i].optionalValue;
                seen += value.has_value() ? std::format(" {}/{}", static_cast<std::uint32_t>(value.value()), reads[i]) : " none";
                if (value.has_value()) {
                    ++valued;
                    if (static_cast<std::uint32_t>(value.value()) != reads[i]) {
                        ctx.note("events (value/state)", seen);
                        return Step::fail(
                            std::format("event {} carries weapon state {}, the player's actor state says {}", i, static_cast<std::uint32_t>(value.value()), reads[i]));
                    }
                }
            }
            ctx.note("events (value/state)", seen);
            if (valued == 0 && events.empty() && stateAfter == state.stateBefore) {
                return Step::skip(std::format("{} the weapon left the weapon state at {}: no change to send", state.wasDrawn ? "sheathing" : "drawing", stateAfter));
            }
            if (valued == 0) {
                return Step::fail(
                    std::format("{} the weapon in 180 frames: {} PlayerSetWeaponStateEvent(s), none with a value", state.wasDrawn ? "sheathing" : "drawing", events.size()));
            }
            return Step::pass(std::format("{} event values, each the player's WEAPON_STATE as it came", valued));
        }

        // ---- events-scaleform-waits: the engine's own Event::Wait and WaitCondition::Wait calls, from plugin load

        re::WatchSpec eventWait()
        {
            return d_watch::Scaleform__Event__Wait();
        }

        re::WatchSpec waitConditionEverywhere()
        {
            return d_watch::Scaleform__WaitCondition__Wait_everywhere();
        }

        std::atomic<bool> g_timedWaitDone{ false };
        std::atomic<bool> g_timedWaitTimedOut{ false };
        std::atomic<long long> g_timedWaitMicros{ 0 };

        /**
         * Once, after the first Event::Wait the engine makes that returned true (the event set): with the event's own
         * mutex locked, its condition waited on for 20 ms. Nothing signals a set event, so it must time out.
         */
        void timedWaitOnce(const re::WatchCall& a_call)
        {
            if (a_call.result == 0 || g_timedWaitDone.exchange(true)) {
                return;
            }
            auto* event = reinterpret_cast<RE::Scaleform::Event*>(a_call.args[0]);
            event->stateMutex.DoLock();
            const auto start = std::chrono::steady_clock::now();
            const bool signalled = event->stateWaitCondition.Wait(&event->stateMutex, 20);
            const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
            event->stateMutex.Unlock();
            g_timedWaitTimedOut = !signalled;
            g_timedWaitMicros = micros;
        }

        Step scaleformWaitsStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ eventWait(), waitConditionEverywhere() };
            const auto watches = installAll(ctx, specs);
            // the game's own movie and font loads don't wait on these in a session (0 calls on VR and 1.11.240)
            if (watches[0]->written() && watches[1]->written() && watches[0]->calls() == 0 && watches[1]->calls() == 0) {
                ctx.note("calls since plugin load", "none of either");
                return Step::skip("the engine made no Event::Wait or WaitCondition::Wait call since plugin load");
            }
            const std::vector<std::optional<std::string>> checks{
                judge(ctx,
                    specs[0],
                    *watches[0],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        // Wait(uint timeout): an infinite wait comes back only once the event is set
                        if (static_cast<std::uint32_t>(a_call.args[1]) == 0xFFFFFFFF && (a_call.result & 0xFF) == 0) {
                            return "an infinite Event::Wait returned false";
                        }
                        return std::nullopt;
                    }),
                judgeSeen(ctx,
                    specs[1],
                    *watches[1],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        // Wait(Mutex*, uint): the condition's impl and a mutex; an infinite wait returns true
                        if (a_call.args[0] == 0 || a_call.args[1] == 0) {
                            return "called with a null condition or mutex";
                        }
                        if (static_cast<std::uint32_t>(a_call.args[2]) == 0xFFFFFFFF && (a_call.result & 0xFF) == 0) {
                            return "an infinite WaitCondition::Wait returned false";
                        }
                        return std::nullopt;
                    }),
            };
            if (const auto failure = firstOf(checks)) {
                return Step::fail(*failure);
            }
            ctx.note("WaitCondition::Wait(20 ms) on a set event",
                g_timedWaitDone ? std::format("timed out {}, {} us", g_timedWaitTimedOut.load(), g_timedWaitMicros.load()) : "no Event::Wait came back true");
            if (g_timedWaitDone && (!g_timedWaitTimedOut || g_timedWaitMicros < 15000)) {
                return Step::fail(
                    std::format("WaitCondition::Wait(20 ms) on a set event's condition returned {} after {} us, not a time-out", !g_timedWaitTimedOut, g_timedWaitMicros.load()));
            }
            return Step::pass("the engine's Event::Wait / WaitCondition::Wait calls since plugin load hold (infinite waits came back true)");
        }
    }

    REBENCH_PROBE("R15", "events-sources", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "each global event r15c declares: GetEventSource() is the engine's BSTGlobalEvent::EventSource of that event (RTTI)",
        },
        sourcesStep);

    REBENCH_PROBE("R15", "events-hud-message", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "SendHUDMessage::ShowHUDMessage(text, \"\", false, true): a sink of the probe's gets ShowHUDMessageEvent with message +00 = the text, "
                           "throttle +10 false, warning +11 true; then HUDMessageDisplayDataEvent's value carries the same message (noted)",
        },
        hudMessageStep);

    REBENCH_PROBE("R15", "events-weapon-state", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "the player's weapon drawn (or sheathed) and back: each PlayerSetWeaponStateEvent value equals ActorState::GetWeaponState as it comes",
        },
        weaponStateStep);

    REBENCH_PROBE("R15", "events-scaleform-waits", Safety::Safe,
        {
            .kind = Kind::Load,
            .frameBudget = 10,
            .description = "LOAD: watches since plugin load on Scaleform::Event::Wait and every WaitCondition::Wait call: the engine's own movie and font loads "
                           "(BindHandle::WaitForResolve, LoadTaskData) wait on them; infinite waits come back true; a 20 ms WaitCondition::Wait on the first "
                           "set event times out. Replaces R13/render-scaleform-waits' own movie, whose release crashed VR",
            .atLoad =
                [] {
                    const std::vector<re::WatchSpec> specs{ eventWait(), waitConditionEverywhere() };
                    installAtLoad(specs);
                    re::installWatch(specs[0], true).setAfter(timedWaitOnce);
                },
        },
        scaleformWaitsStep);
}
