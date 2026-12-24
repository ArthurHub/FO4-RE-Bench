// r16a events: the global event sources of Events.h and Actor.h (25, 27 on VR), judged through the engine's own sends: a
// watch from plugin load on each event's BSTEventSource<T>::Notify keeps the sources the engine notifies, and each
// GetEventSource() must be one of them, noted engine-made (vtable in the game) or made by a DLL. See port/r16a/events/notes.md.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r16a_events
{
    namespace
    {
        using namespace d_common;

        // every Notify of these events has the same first instructions: og and VR `mov [rsp+10h], rdx`, 1.10.984 and
        // 1.11.240 `mov rax, rsp; push rdi; push r12`
        constexpr std::string_view OG_VR = "4889542410";
        constexpr std::string_view NG_AE = "488BC4574154";

        /**
         * One global event: the watch on its BSTEventSource<T>::Notify, and its source as CL's GetEventSource gives it
         * (the EventSource object, and its BSTEventSource<T> part, which the engine passes to Notify as `this`).
         */
        struct EventRow
        {
            std::string_view name;
            re::WatchSpec spec;
            std::pair<const void*, const void*> (*source)();
        };

        template <class Event>
        EventRow row(std::string_view a_name, std::string_view a_notify, REL::VariantID a_id, std::array<std::string_view, 4> a_prologues = { OG_VR, NG_AE, NG_AE, OG_VR })
        {
            const REL::Relocation<std::uintptr_t> at{ a_id };
            return { a_name, { .binding = a_notify, .function = at.address(), .prologues = a_prologues }, [] {
                        auto* source = Event::GetEventSource();
                        return std::pair<const void*, const void*>{ source, static_cast<const RE::BSTEventSource<Event>*>(source) };
                    } };
        }

        /**
         * The events and their Notify (og ID, NG ID, VR address: the VR CSV lacks 11 of them; 1.11.240 resolves the NG
         * ID). Each Notify was found as the callee of `lea rcx, [source + 10h]` after a load of the event's source global.
         */
        const std::vector<EventRow>& rows()
        {
            static const std::vector<EventRow> all{
                row<RE::PlayerSetWeaponStateEvent>("PlayerSetWeaponStateEvent", "BSTEventSource<PlayerSetWeaponStateEvent>::Notify", REL::VariantID(398617, 2222512, 0xAFF3C0)),
                row<RE::AnimationDataCleanupEvent>("AnimationDataCleanupEvent", "BSTEventSource<AnimationDataCleanupEvent>::Notify", REL::VariantID(119351, 2192460, 0x130A00)),
                row<RE::AnimationDataSetupEvent>("AnimationDataSetupEvent", "BSTEventSource<AnimationDataSetupEvent>::Notify", REL::VariantID(610272, 2192461, 0x130D00)),
                row<RE::BinkMovieStoppedPlayingEvent>("BinkMovieStoppedPlayingEvent",
                    "BSTEventSource<BinkMovieStoppedPlayingEvent>::Notify",
                    REL::VariantID(1303996, 2300582, 0x250ED80)),
                row<RE::ClearHUDMessagesEvent>("ClearHUDMessagesEvent", "BSTEventSource<ClearHUDMessagesEvent>::Notify", REL::VariantID(1109561, 2222507, 0xAFE4C0)),
                row<RE::ClearQuickContainerEvent>("ClearQuickContainerEvent", "BSTEventSource<ClearQuickContainerEvent>::Notify", REL::VariantID(1547902, 2198762, 0x3294A0)),
                row<RE::EndLoadGameEvent>("EndLoadGameEvent", "BSTEventSource<EndLoadGameEvent>::Notify", REL::VariantID(825654, 2228169, 0xD44D50)),
                row<RE::MeleeAttackJustReleasedEvent>("MeleeAttackJustReleasedEvent",
                    "BSTEventSource<MeleeAttackJustReleasedEvent>::Notify",
                    REL::VariantID(296993, 2234899, 0xFCC130)),
                row<RE::QueueSurvivalBumpDownMessage>("QueueSurvivalBumpDownMessage",
                    "BSTEventSource<QueueSurvivalBumpDownMessage>::Notify",
                    REL::VariantID(107013, 2233698, 0xF66B00)),
                row<RE::RevertPlayerCharacterEvent>("RevertPlayerCharacterEvent", "BSTEventSource<RevertPlayerCharacterEvent>::Notify", REL::VariantID(597911, 2233699, 0xF66E00)),
                row<RE::HUDEnemyHealthDisplayEvent>("HUDEnemyHealthDisplayEvent", "BSTEventSource<HUDEnemyHealthDisplayEvent>::Notify", REL::VariantID(1060854, 2221057, 0xA62710)),
                row<RE::HUDObjectiveDisplayEvent>("HUDObjectiveDisplayEvent", "BSTEventSource<HUDObjectiveDisplayEvent>::Notify", REL::VariantID(777873, 2221271, 0xA756D0)),
                row<RE::HUDNotificationDisplayEvent>("HUDNotificationDisplayEvent",
                    "BSTEventSource<HUDNotificationDisplayEvent>::Notify",
                    REL::VariantID(286752, 2221270, 0xA753D0)),
                row<RE::SaveLoadMessageStringEvent>("SaveLoadMessageStringEvent", "BSTEventSource<SaveLoadMessageStringEvent>::Notify", REL::VariantID(1551791, 2221058, 0xA62A10)),
                row<RE::ShowHUDMessageEvent>("ShowHUDMessageEvent", "BSTEventSource<ShowHUDMessageEvent>::Notify", REL::VariantID(999295, 2222510, 0xAFEDC0)),
                row<RE::HUDMessageDisplayDataEvent>("HUDMessageDisplayDataEvent", "BSTEventSource<HUDMessageDisplayDataEvent>::Notify", REL::VariantID(1500621, 2220790, 0xA4FF50)),
                row<RE::ExperienceMeterDisplayEvent>("ExperienceMeterDisplayEvent",
                    "BSTEventSource<ExperienceMeterDisplayEvent>::Notify",
                    REL::VariantID(1378174, 2221269, 0xA750D0)),
                row<RE::FaderMenuDisplayState>("FaderMenuDisplayState", "BSTEventSource<FaderMenuDisplayState>::Notify", REL::VariantID(1334844, 2248730, 0x12F05C0)),
                row<RE::AutoLoadDoorRolloverEvent>("AutoLoadDoorRolloverEvent", "BSTEventSource<AutoLoadDoorRolloverEvent>::Notify", REL::VariantID(1056937, 2198761, 0x3291A0)),
                row<RE::ConditionBoyEvent>("ConditionBoyEvent", "BSTEventSource<ConditionBoyEvent>::Notify", REL::VariantID(570352, 2221056, 0xA62410)),
                row<RE::DirectionalHitIndicatorResultEvent>("DirectionalHitIndicatorResultEvent",
                    "BSTEventSource<DirectionalHitIndicatorResultEvent>::Notify",
                    REL::VariantID(153204, 2220340, 0xA2DF10)),
                row<RE::ExplosiveIndicatorResultEvent>("ExplosiveIndicatorResultEvent",
                    "BSTEventSource<ExplosiveIndicatorResultEvent>::Notify",
                    REL::VariantID(517387, 2220440, 0xA37530)),
                row<RE::PlayerActiveEffectIconsEvent>("PlayerActiveEffectIconsEvent",
                    "BSTEventSource<PlayerActiveEffectIconsEvent>::Notify",
                    REL::VariantID(1504684, 2220000, 0xA0BDF0)),
                row<RE::VATSCommandTargetEvent>("VATSCommandTargetEvent", "BSTEventSource<VATSCommandTargetEvent>::Notify", REL::VariantID(1068663, 2224886, 0xBF72C0)),
                row<RE::VATSForcedEnemyHealthPercentEvent>("VATSForcedEnemyHealthPercentEvent",
                    "BSTEventSource<VATSForcedEnemyHealthPercentEvent>::Notify",
                    REL::VariantID(1559691, 2224887, 0xBF75C0)),
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
                row<RE::PausedPlayerUpdateEvent>("PausedPlayerUpdateEvent",
                    "BSTEventSource<PausedPlayerUpdateEvent>::Notify",
                    REL::VariantID(0, 0, 0xBA7BE0),
                    { "", "", "", OG_VR }),
                row<RE::UIHUDOpacityUpdateEvent>("UIHUDOpacityUpdateEvent",
                    "BSTEventSource<UIHUDOpacityUpdateEvent>::Notify",
                    REL::VariantID(0, 0, 0x1303C10),
                    { "", "", "", OG_VR }),
#endif
            };
            return all;
        }

        constexpr std::size_t MAX_ROWS = 32;
        constexpr std::size_t MAX_SOURCES = 8;

        /**
         * The distinct `this` values one Notify was called on (at most MAX_SOURCES), kept on the sending thread.
         */
        struct Notified
        {
            std::mutex lock;
            std::vector<std::uint64_t> sources;
        };

        std::array<Notified, MAX_ROWS>& notified()
        {
            static std::array<Notified, MAX_ROWS> all;
            return all;
        }

        std::vector<std::uint64_t> notifiedOf(const std::size_t a_row)
        {
            auto& kept = notified()[a_row];
            const std::scoped_lock lock(kept.lock);
            return kept.sources;
        }

        /**
         * Writes each event's Notify watch (at plugin load with a_atLoad) and has it keep the sources it is called on.
         * Once a session: a later call only returns.
         */
        void arm(const bool a_atLoad)
        {
            static std::mutex lock;
            static bool armed = false;
            const std::scoped_lock guard(lock);
            if (armed) {
                return;
            }
            armed = true;
            const auto& all = rows();
            for (std::size_t i = 0; i < all.size() && i < MAX_ROWS; ++i) {
                auto& watch = re::installWatch(all[i].spec, a_atLoad);
                if (!watch.written()) {
                    logger::warn("REBench R16a events watch {}: {}", all[i].spec.binding, watch.failure());
                    continue;
                }
                watch.setAfter([i](const re::WatchCall& a_call) {
                    auto& kept = notified()[i];
                    const std::scoped_lock keep(kept.lock);
                    if (kept.sources.size() < MAX_SOURCES && std::ranges::find(kept.sources, a_call.args[0]) == kept.sources.end()) {
                        kept.sources.push_back(a_call.args[0]);
                    }
                });
            }
        }

        /**
         * Each watch's call count now, in rows() order.
         */
        std::vector<std::uint32_t> callCounts()
        {
            std::vector<std::uint32_t> counts;
            for (const auto& row : rows()) {
                counts.push_back(re::installWatch(row.spec).calls());
            }
            return counts;
        }

        struct Judged
        {
            std::size_t sent = 0;
            std::size_t engineMade = 0;
            std::vector<std::string> dllMade;
            std::optional<std::string> failure;
        };

        /**
         * Judges each event the engine notified (with a_since, only those notified again since those counts): CL's
         * GetEventSource must be a source the engine notified, and is noted engine-made or made by a DLL. An event never
         * notified is noted and its GetEventSource not called, so the probe makes no source the engine didn't.
         */
        Judged judgeSent(Context& ctx, const std::vector<std::uint32_t>* a_since)
        {
            Judged out;
            const auto& all = rows();
            for (std::size_t i = 0; i < all.size() && i < MAX_ROWS; ++i) {
                const auto& row = all[i];
                const std::string key(row.name);
                const auto& watch = re::installWatch(row.spec);
                if (!watch.written()) {
                    ctx.note(key, "no hook on its Notify: " + watch.failure());
                    continue;
                }
                const auto calls = watch.calls();
                const auto before = a_since ? (*a_since)[i] : 0;
                if (calls <= before) {
                    ctx.note(key, a_since ? std::format("not sent in the probe's window ({} calls before)", calls) : "not sent this session");
                    continue;
                }
                const auto sources = notifiedOf(i);
                const auto [object, base] = row.source();
                const auto module = moduleOf(*static_cast<const void* const*>(object));
                std::string seen;
                for (const auto source : sources) {
                    seen += std::format(" {:#x}", source);
                }
                ctx.note(key,
                    std::format("{} calls{}; notified{}; GetEventSource's BSTEventSource {:p} (object {:p}, {}), vtable in {}",
                        calls - before,
                        a_since ? " in the window" : "",
                        seen,
                        base,
                        object,
                        className(object),
                        module));
                ++out.sent;
                if (std::ranges::find(sources, reinterpret_cast<std::uint64_t>(base)) == sources.end()) {
                    if (!out.failure) {
                        out.failure = std::format("{}: the engine notified{}, but GetEventSource's BSTEventSource is {:p}", key, seen, base);
                    }
                    continue;
                }
                if (module == "game") {
                    ++out.engineMade;
                } else {
                    out.dllMade.push_back(std::format("{} ({})", key, module));
                }
            }
            return out;
        }

        std::string joined(const std::vector<std::string>& a_parts)
        {
            std::string text;
            for (const auto& part : a_parts) {
                text += (text.empty() ? "" : ", ") + part;
            }
            return text.empty() ? "none" : text;
        }

        std::optional<std::size_t> rowOf(std::string_view a_name)
        {
            const auto& all = rows();
            for (std::size_t i = 0; i < all.size(); ++i) {
                if (all[i].name == a_name) {
                    return i;
                }
            }
            return std::nullopt;
        }

        /**
         * Whether a_name's Notify was called since a_since (the counts when the probe started).
         */
        bool sentSince(const std::vector<std::uint32_t>& a_since, std::string_view a_name)
        {
            const auto index = rowOf(a_name);
            return index && re::installWatch(rows()[*index].spec).calls() > a_since[*index];
        }

        /**
         * Whether a_name's Notify watch is written (a mod's patch there leaves it out, noted by judgeSent).
         */
        bool isWatched(std::string_view a_name)
        {
            const auto index = rowOf(a_name);
            return index && re::installWatch(rows()[*index].spec).written();
        }

        bool isSettled(const RE::PlayerCharacter& a_player)
        {
            const auto state = static_cast<std::uint32_t>(a_player.GetWeaponState());
            return state == 0 || state == 3;
        }

        // ---- events-sent: what the session sent since plugin load, with the probe's own sends added

        constexpr const char* HUD_TEXT = "RE Bench R16a events";

        enum class Phase : std::uint8_t
        {
            WeaponSettle,
            WeaponOut,
            WeaponBack,
            Settle,
        };

        struct SentState
        {
            bool started = false;
            Phase phase = Phase::WeaponSettle;
            std::uint32_t since = 0;
            std::vector<std::uint32_t> before;
            bool toggled = false;
            bool wasDrawn = false;
            std::uint32_t weaponBefore = 0;
            std::uint32_t weaponOut = 0;
            float experience = 0.0F;
            std::int16_t level = 0;
            std::uint32_t start = 0;
            bool fadedIn = false;
        };

        /**
         * The probe's own sends: a HUD message (ShowHUDMessageEvent, then HUDMessageDisplayDataEvent), one experience
         * point (ExperienceMeterDisplayEvent), 10 points off the left leg's condition (ConditionBoyEvent) and a fade out
         * (FaderMenuDisplayState). The console commands run on the next frame.
         */
        void sendOwn(SentState& a_state, RE::PlayerCharacter& a_player)
        {
            auto* values = RE::ActorValue::GetSingleton();
            a_state.experience = a_player.GetActorValue(*values->experience);
            a_state.level = a_player.GetLevel();
            RE::SendHUDMessage::ShowHUDMessage(HUD_TEXT, "", false, false);
            RE::Console::ExecuteCommand("player.modav experience 1");
            RE::Console::ExecuteCommand("player.damageav LeftMobilityCondition 10");
            RE::Console::ExecuteCommand("cgf \"Game.FadeOutGame\" true true 0.0 0.3 true");
        }

        /**
         * Puts back what sendOwn changed: the experience point and the leg's condition (the fade is undone 40 frames in).
         */
        void restoreOwn(Context& ctx, const SentState& a_state, RE::PlayerCharacter& a_player)
        {
            RE::Console::ExecuteCommand("player.modav experience -1");
            RE::Console::ExecuteCommand("player.restoreav LeftMobilityCondition 10");
            auto* values = RE::ActorValue::GetSingleton();
            ctx.note("experience / level before, after the point",
                std::format("{} / {}, {} / {}", a_state.experience, a_state.level, a_player.GetActorValue(*values->experience), a_player.GetLevel()));
        }

        Step sentStep(Context& ctx)
        {
            auto& state = ctx.state<SentState>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return Step::skip("no player");
            }
            if (!state.started) {
                arm(false);
                state.started = true;
                state.before = callCounts();
                state.since = ctx.frame();
                state.start = ctx.frame();
                sendOwn(state, *player);
                return Step::next();
            }
            if (!state.fadedIn && ctx.frame() - state.start >= 40) {
                RE::Console::ExecuteCommand("cgf \"Game.FadeOutGame\" false true 0.0 0.3");
                state.fadedIn = true;
            }
            const auto frames = ctx.frame() - state.since;
            switch (state.phase) {
            case Phase::WeaponSettle:
                // a draw or sheathe still running (an earlier probe's) would swallow this one
                if (!isSettled(*player) && frames < 300) {
                    return Step::next();
                }
                state.phase = Phase::Settle;
                state.since = ctx.frame();
                if (isSettled(*player)) {
                    state.toggled = true;
                    state.wasDrawn = player->GetWeaponMagicDrawn();
                    state.weaponBefore = static_cast<std::uint32_t>(player->GetWeaponState());
                    player->DrawWeaponMagicHands(!state.wasDrawn);
                    state.phase = Phase::WeaponOut;
                } else {
                    ctx.note("weapon", std::format("state stayed {} for 300 frames: not drawn or sheathed", static_cast<std::uint32_t>(player->GetWeaponState())));
                }
                return Step::next();
            case Phase::WeaponOut:
                if ((frames < 120 || !isSettled(*player)) && frames < 400) {
                    return Step::next();
                }
                state.weaponOut = static_cast<std::uint32_t>(player->GetWeaponState());
                player->DrawWeaponMagicHands(state.wasDrawn);
                state.phase = Phase::WeaponBack;
                state.since = ctx.frame();
                return Step::next();
            case Phase::WeaponBack:
                if ((frames < 60 || !isSettled(*player)) && frames < 400) {
                    return Step::next();
                }
                ctx.note("weapon state before / toggled / back",
                    std::format("{} / {} / {}", state.weaponBefore, state.weaponOut, static_cast<std::uint32_t>(player->GetWeaponState())));
                state.phase = Phase::Settle;
                state.since = ctx.frame();
                return Step::next();
            case Phase::Settle:
                if (frames < 60) {
                    return Step::next();
                }
                break;
            }
            restoreOwn(ctx, state, *player);

            // the probe's own sends, in its window
            const std::array<std::pair<std::string_view, const char*>, 6> own{ {
                { "ShowHUDMessageEvent", "SendHUDMessage::ShowHUDMessage" },
                { "HUDMessageDisplayDataEvent", "the HUD showing the message" },
                { "PlayerSetWeaponStateEvent", "the draw / sheathe" },
                { "ExperienceMeterDisplayEvent", "player.modav experience 1" },
                { "ConditionBoyEvent", "player.damageav LeftMobilityCondition 10" },
                { "FaderMenuDisplayState", "Game.FadeOutGame" },
            } };
            std::string window;
            for (const auto& [event, action] : own) {
                window += std::format("{}{} by {}: {}", window.empty() ? "" : "; ", event, action, sentSince(state.before, event) ? "sent" : "not sent");
            }
            ctx.note("the probe's own sends", window);

            const auto judged = judgeSent(ctx, nullptr);
            if (judged.failure) {
                return Step::fail(*judged.failure);
            }
            // ShowHUDMessage is the engine's sender (a tested binding): its Notify must have been called
            if (isWatched("ShowHUDMessageEvent") && !sentSince(state.before, "ShowHUDMessageEvent")) {
                return Step::fail("SendHUDMessage::ShowHUDMessage made no call of BSTEventSource<ShowHUDMessageEvent>::Notify (watched)");
            }
            if (state.toggled && state.weaponOut != state.weaponBefore && isWatched("PlayerSetWeaponStateEvent") && !sentSince(state.before, "PlayerSetWeaponStateEvent")) {
                return Step::fail("the player's weapon state changed, but BSTEventSource<PlayerSetWeaponStateEvent>::Notify wasn't called (watched)");
            }
            ctx.note("made by a DLL (CL or a mod called GetEventSource before the engine)", joined(judged.dllMade));
            return Step::pass(std::format("{} of {} events sent this session: each GetEventSource is the BSTEventSource the engine notified; {} engine-made, {} made by a DLL",
                judged.sent,
                rows().size(),
                judged.engineMade,
                judged.dllMade.size()));
        }

        // ---- events-sent-save-load: a save of the probe's own and its load, then the events they sent

        struct SaveLoadState
        {
            int phase = 0;
            std::string name;
            std::uint32_t since = 0;
            int settled = 0;
            bool loading = false;
            std::vector<std::uint32_t> before;
            std::vector<std::uint32_t> saved;
        };

        bool isInWorld()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetParentCell() && !RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
        }

        /**
         * The events whose Notify was called between two count snapshots, by name.
         */
        std::string sentBetween(const std::vector<std::uint32_t>& a_from, const std::vector<std::uint32_t>& a_to)
        {
            std::vector<std::string> names;
            for (std::size_t i = 0; i < a_from.size() && i < a_to.size(); ++i) {
                if (a_to[i] > a_from[i]) {
                    names.push_back(std::format("{} x{}", rows()[i].name, a_to[i] - a_from[i]));
                }
            }
            return joined(names);
        }

        Step saveLoadStep(Context& ctx)
        {
            constexpr int SETTLING_FRAMES = 60;
            constexpr std::uint32_t SAVING_FRAMES = 1800;
            constexpr std::uint32_t LOAD_FRAMES = 9000;
            auto& state = ctx.state<SaveLoadState>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (state.phase == 0) {
                if (!manager || manager->simulatedMode) {
                    return Step::fail("no save manager, or it only measures");
                }
                arm(false);
                state.before = callCounts();
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            if (state.phase == 1) {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
                if (state.settled < SETTLING_FRAMES) {
                    if (ctx.frame() - state.since < SAVING_FRAMES) {
                        return Step::next();
                    }
                    ctx.destroySave(state.name, [&] {
                        manager->DeleteSaveFile(state.name.c_str());
                    });
                    return Step::fail(std::format("the save wasn't written, the last is {}", recent ? recent : "none"));
                }
                state.saved = callCounts();
                ctx.note("sent by the save", sentBetween(state.before, state.saved));
                RE::Console::ExecuteCommand(std::format("load \"{}\"", state.name).c_str());
                state.phase = 2;
                state.settled = 0;
                state.since = ctx.frame();
                return Step::next();
            }
            // the load: LoadingMenu (or EndLoadGame's Notify) first, then the world back for SETTLING_FRAMES
            state.loading = state.loading || RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu") || sentSince(state.saved, "EndLoadGameEvent");
            state.settled = state.loading && isInWorld() ? state.settled + 1 : 0;
            if (state.settled < SETTLING_FRAMES) {
                if (ctx.frame() - state.since < LOAD_FRAMES) {
                    return Step::next();
                }
                ctx.destroySave(state.name, [&] {
                    manager->DeleteSaveFile(state.name.c_str());
                });
                return Step::fail("the load never finished");
            }
            ctx.destroySave(state.name, [&] {
                manager->DeleteSaveFile(state.name.c_str());
            });
            ctx.note("sent by the load", sentBetween(state.saved, callCounts()));
            const auto judged = judgeSent(ctx, &state.before);
            if (judged.failure) {
                return Step::fail(*judged.failure);
            }
            if (judged.sent == 0) {
                return Step::skip("the save and the load sent none of the events (their Notify watched)");
            }
            ctx.note("made by a DLL (CL or a mod called GetEventSource before the engine)", joined(judged.dllMade));
            return Step::pass(std::format("{} events sent by the save and the load: each GetEventSource is the BSTEventSource the engine notified", judged.sent));
        }
    }

    REBENCH_PROBE("R16a", "events-sent", Safety::Mutating,
        {
            .kind = Kind::Load,
            .needs = { "world" },
            .frameBudget = 1600,
            .description = "LOAD: a watch from plugin load on each global event's BSTEventSource<T>::Notify (25, VR 27) keeps the sources the engine notifies; "
                           "after the probe's own sends (ShowHUDMessage, a draw / sheathe and back, 1 XP and back, 10 off the left leg and back, a fade), each "
                           "event sent this session: GetEventSource()'s BSTEventSource is one the engine notified, its vtable in the game (else the DLL is "
                           "noted); events never sent are noted, their GetEventSource not called",
            .atLoad =
                [] {
                    arm(true);
                },
        },
        sentStep);

    REBENCH_PROBE("R16a", "events-sent-save-load", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "SAVES AND LOADS: a save of the probe's own and its load, with events-sent's Notify watches: each event they sent (EndLoadGame, "
                           "RevertPlayerCharacter, SaveLoadMessageString, ClearQuickContainer, ...) has GetEventSource()'s BSTEventSource among the sources "
                           "the engine notified; the save deleted",
        },
        saveLoadStep);
}
