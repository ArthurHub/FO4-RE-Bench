// r15c events: the global events r15c declares (their sources and payloads, judged through the engine's own sends).
// Scaleform's Event::Wait / WaitCondition::Wait are R16a/own-scaleform-waits'. See port/r15c/events/notes.md.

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

        // the events whose source's vtable lies in a DLL: CL's GetEventSource made the source, no engine code had yet
        std::vector<std::string> g_dllMade;

        /**
         * Whether a_source is the engine's BSTGlobalEvent::EventSource of a_event (RTTI): the source global's ID is right.
         * Notes the module of the source's vtable; a source no engine code made yet is created by GetEventSource.
         */
        std::optional<std::string> isSourceOf(Context& ctx, const void* a_source, const std::string& a_event)
        {
            const auto name = className(a_source);
            const auto module = a_source ? moduleOf(*static_cast<const void* const*>(a_source)) : std::string("no object");
            ctx.note(a_event, name + ", vtable in " + module);
            if (module != "game") {
                g_dllMade.push_back(a_event);
            }
            if (name.find("EventSource") == std::string::npos || name.find(a_event) == std::string::npos || name.find("BSTValueRequestEvent") != std::string::npos) {
                return std::format("{}'s source is {}, not BSTGlobalEvent::EventSource<{}>", a_event, name, a_event);
            }
            return std::nullopt;
        }

        Step sourcesStep(Context& ctx)
        {
            g_dllMade.clear();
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
            std::string dll;
            for (const auto& event : g_dllMade) {
                dll += (dll.empty() ? ": " : ", ") + event;
            }
            return Step::pass(std::format("every declared source is the engine's EventSource of its event (RTTI); {} engine-made, {} made by a DLL{}",
                checks.size() - g_dllMade.size(),
                g_dllMade.size(),
                dll));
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
            if (ours->throttle || !ours->warning || ours->isRadioMessage || !ours->sound.empty()) {
                state.shown.reset();
                state.displayed.reset();
                return Step::fail(std::format("the event's flags are throttle {} warning {} isRadioMessage {} (sent false, true; the engine adds false)",
                    ours->throttle,
                    ours->warning,
                    ours->isRadioMessage));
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
    }

    REBENCH_PROBE("R15", "events-sources", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "each global event r15c declares: GetEventSource() is the engine's BSTGlobalEvent::EventSource of that event (RTTI); "
                           "notes the vtable's module: a source no engine code made yet is created by this call",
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
}
