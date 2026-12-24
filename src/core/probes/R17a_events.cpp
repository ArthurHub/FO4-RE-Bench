// r17a events: the seven global events R16a/events-sent never saw the engine send (VR, 1.11.240), sent here and judged as
// events-sent judges them: CL's GetEventSource() must be the BSTEventSource the engine's Notify was called on. The engine's
// own path first (the door trigger's callback, the difficulty check a load runs, the melee and VATS buttons through the
// input queue, a Bink played to its end); where it sends nothing, the engine's standalone sender of the event (it makes the
// source through its own global if there is none, then calls Notify) with a payload of the probe's. See
// port/r17a/events/notes.md.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/MenuScene.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r17a_events
{
    namespace
    {
        using namespace d_common;

        // every Notify of these events starts the same: og and VR `mov [rsp+10h], rdx`, 1.10.984 and 1.11.240
        // `mov rax, rsp; push rdi; push r12` (as R16a/events-sent's watches, which these share by binding name)
        constexpr std::string_view OG_VR = "4889542410";
        constexpr std::string_view NG_AE = "488BC4574154";

        enum class Event : std::uint8_t
        {
            Door,
            Bink,
            Melee,
            Survival,
            VatsTarget,
            VatsHealth,
            Paused,
        };

        /**
         * One event: the watch on its BSTEventSource<T>::Notify (the same slot as R16a/events-sent's), its source as CL's
         * GetEventSource gives it (the EventSource, and its BSTEventSource<T> part, the `this` Notify gets), and the
         * engine's standalone sender `void(const T&)` (0 where the runtime has none).
         */
        struct EventRow
        {
            Event event;
            std::string_view name;
            re::WatchSpec spec;
            std::pair<const void*, const void*> (*source)();
            std::uintptr_t sender;
        };

        template <class T>
        EventRow row(Event a_event, std::string_view a_name, std::string_view a_notify, REL::VariantID a_notifyId, REL::VariantID a_senderId,
            std::array<std::string_view, 4> a_prologues = { OG_VR, NG_AE, NG_AE, OG_VR })
        {
            return { a_event,
                a_name,
                { .binding = a_notify, .function = a_notifyId.address(), .prologues = a_prologues },
                [] {
                    auto* source = T::GetEventSource();
                    return std::pair<const void*, const void*>{ source, static_cast<const RE::BSTEventSource<T>*>(source) };
                },
                a_senderId.address() };
        }

        /**
         * The seven events. Notify: og ID, NG ID, VR address, as events-sent has them. Sender: the function that loads the
         * event's global, makes the source when it is null and tail-calls Notify with its one argument (og and VR have one
         * for each event, the VR ones called by nothing; 1.10.984+ keep it for the door and the two VATS events only, the
         * one caller of their Notify; 1.11.240 resolves the NG ID).
         */
        const std::vector<EventRow>& rows()
        {
            static const std::vector<EventRow> all{
                row<RE::AutoLoadDoorRolloverEvent>(Event::Door,
                    "AutoLoadDoorRolloverEvent",
                    "BSTEventSource<AutoLoadDoorRolloverEvent>::Notify",
                    REL::VariantID(1056937, 2198761, 0x3291A0),
                    REL::VariantID(230027, 2198720, 0x3277D0)),
                row<RE::BinkMovieStoppedPlayingEvent>(Event::Bink,
                    "BinkMovieStoppedPlayingEvent",
                    "BSTEventSource<BinkMovieStoppedPlayingEvent>::Notify",
                    REL::VariantID(1303996, 2300582, 0x250ED80),
                    REL::VariantID(627089, 0, 0x250EB60)),
                row<RE::MeleeAttackJustReleasedEvent>(Event::Melee,
                    "MeleeAttackJustReleasedEvent",
                    "BSTEventSource<MeleeAttackJustReleasedEvent>::Notify",
                    REL::VariantID(296993, 2234899, 0xFCC130),
                    REL::VariantID(58366, 0, 0xFC5CC0)),
                row<RE::QueueSurvivalBumpDownMessage>(Event::Survival,
                    "QueueSurvivalBumpDownMessage",
                    "BSTEventSource<QueueSurvivalBumpDownMessage>::Notify",
                    REL::VariantID(107013, 2233698, 0xF66B00),
                    REL::VariantID(1038008, 0, 0xF49720)),
                row<RE::VATSCommandTargetEvent>(Event::VatsTarget,
                    "VATSCommandTargetEvent",
                    "BSTEventSource<VATSCommandTargetEvent>::Notify",
                    REL::VariantID(1068663, 2224886, 0xBF72C0),
                    REL::VariantID(473720, 2224792, 0xBF3740)),
                row<RE::VATSForcedEnemyHealthPercentEvent>(Event::VatsHealth,
                    "VATSForcedEnemyHealthPercentEvent",
                    "BSTEventSource<VATSForcedEnemyHealthPercentEvent>::Notify",
                    REL::VariantID(1559691, 2224887, 0xBF75C0),
                    REL::VariantID(1085268, 2224793, 0xBF3790)),
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
                row<RE::PausedPlayerUpdateEvent>(Event::Paused,
                    "PausedPlayerUpdateEvent",
                    "BSTEventSource<PausedPlayerUpdateEvent>::Notify",
                    REL::VariantID(0, 0, 0xBA7BE0),
                    REL::VariantID(0, 0, 0xBA6A60),
                    { "", "", "", OG_VR }),
#endif
            };
            return all;
        }

        const EventRow* find(const Event a_event)
        {
            for (const auto& each : rows()) {
                if (each.event == a_event) {
                    return &each;
                }
            }
            return nullptr;
        }

        /**
         * A probe's events (those this runtime has) and their Notify call counts when it started. The watches are written
         * here where events-sent's load-time hooks aren't.
         */
        struct Watched
        {
            std::vector<Event> events;
            std::vector<std::uint32_t> before;
            // the events the probe sent through the engine's standalone sender
            std::vector<Event> forced;
        };

        Watched arm(const std::initializer_list<Event> a_events)
        {
            Watched out;
            for (const auto event : a_events) {
                if (const auto* each = find(event)) {
                    out.events.push_back(event);
                    out.before.push_back(re::installWatch(each->spec).calls());
                }
            }
            return out;
        }

        /**
         * Whether a_event's Notify was called since the probe started (false for an event the runtime lacks).
         */
        bool sentSince(const Watched& a_watched, const Event a_event)
        {
            for (std::size_t i = 0; i < a_watched.events.size(); ++i) {
                if (a_watched.events[i] == a_event) {
                    return re::installWatch(find(a_event)->spec).calls() > a_watched.before[i];
                }
            }
            return false;
        }

        /**
         * Sends a_event through the engine's standalone sender with a payload of zeros (an empty event, or a value event
         * with no value: what the engine's own clears send), and notes it. False where the runtime has no such sender.
         */
        bool sendThroughEngine(Context& ctx, Watched& a_watched, const Event a_event)
        {
            const auto* each = find(a_event);
            if (!each || !each->sender) {
                return false;
            }
            alignas(16) std::array<std::byte, 0x20> payload{};
            reinterpret_cast<void (*)(const void*)>(each->sender)(payload.data());
            a_watched.forced.push_back(a_event);
            ctx.note(std::format("{} sender", each->name),
                std::format("the engine's standalone sender ({:#x}) called with an empty payload", each->sender - REL::Module::get().base()));
            return true;
        }

        /**
         * Sends each of a_events the probe's own route left unsent through the engine's standalone sender.
         */
        void sendUnsent(Context& ctx, Watched& a_watched, const std::initializer_list<Event> a_events)
        {
            for (const auto event : a_events) {
                if (find(event) && !sentSince(a_watched, event) && !sendThroughEngine(ctx, a_watched, event)) {
                    ctx.note(std::format("{} sender", find(event)->name), "not sent by the probe's route, and this runtime has no standalone sender");
                }
            }
        }

        /**
         * Judges each event sent since the probe started: CL's GetEventSource must be among the `this` values the Notify
         * watch kept, its vtable's module noted. One the engine's sender was called for and that still made no Notify call
         * fails; an unsent one is noted. a_what names the routes for the pass message.
         */
        Step judge(Context& ctx, const Watched& a_watched, std::string_view a_what)
        {
            std::size_t sent = 0;
            std::vector<std::string> unsent;
            for (std::size_t i = 0; i < a_watched.events.size(); ++i) {
                const auto& each = *find(a_watched.events[i]);
                const std::string key(each.name);
                const auto& watch = re::installWatch(each.spec);
                if (!watch.written()) {
                    ctx.note(key, "no hook on its Notify: " + watch.failure());
                    unsent.push_back(key);
                    continue;
                }
                const auto calls = watch.calls();
                if (calls <= a_watched.before[i]) {
                    if (std::ranges::find(a_watched.forced, each.event) != a_watched.forced.end()) {
                        return Step::fail(std::format("{}: the engine's standalone sender ran, but its Notify (watched) wasn't called", key));
                    }
                    ctx.note(key, "not sent in the probe's window");
                    unsent.push_back(key);
                    continue;
                }
                std::vector<std::uint64_t> sources;
                for (const auto& call : watch.recent()) {
                    if (std::ranges::find(sources, call.args[0]) == sources.end()) {
                        sources.push_back(call.args[0]);
                    }
                }
                std::string seen;
                for (const auto source : sources) {
                    seen += std::format(" {:#x}", source);
                }
                const auto [object, base] = each.source();
                if (!object) {
                    return Step::fail(std::format("{}: the engine notified{}, but GetEventSource gave null", key, seen));
                }
                const auto module = moduleOf(*static_cast<const void* const*>(object));
                ctx.note(key,
                    std::format("{} calls in the window; notified{}; GetEventSource's BSTEventSource {:p} (object {:p}, {}), vtable in {}",
                        calls - a_watched.before[i],
                        seen,
                        base,
                        object,
                        className(object),
                        module));
                if (std::ranges::find(sources, reinterpret_cast<std::uint64_t>(base)) == sources.end()) {
                    return Step::fail(std::format("{}: the engine notified{}, but GetEventSource's BSTEventSource is {:p}", key, seen, base));
                }
                ++sent;
            }
            if (!unsent.empty()) {
                std::string names;
                for (const auto& name : unsent) {
                    names += (names.empty() ? "" : ", ") + name;
                }
                ctx.note("not judged", names);
            }
            if (sent == 0) {
                return Step::skip(std::format("none of the events was sent by {}", a_what));
            }
            return Step::pass(std::format("{} of {} events sent by {}: each GetEventSource is the BSTEventSource the engine notified", sent, a_watched.events.size(), a_what));
        }

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        bool isSettled()
        {
            const auto state = player().GetWeaponState();
            return state == RE::WEAPON_STATE::kSheathed || state == RE::WEAPON_STATE::kDrawn;
        }

        /**
         * The first device whose main gameplay map binds a_name, and its key (kNone when none does).
         */
        std::pair<RE::INPUT_DEVICE, std::uint32_t> mappedButton(Context& ctx, std::string_view a_name)
        {
            using D = RE::INPUT_DEVICE;
            std::vector<D> devices{ D::kKeyboard, D::kMouse, D::kGamepad };
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
            devices.insert(devices.end(), { D::kVive, D::kOculus, D::kWindowsMR });
#endif
            for (const auto device : devices) {
                const auto key = RE::ControlMap::GetSingleton()->GetMappedKey(a_name, device);
                if (key != RE::ControlMap::kInvalid) {
                    ctx.note(std::format("{} mapped", a_name), std::format("device {} key {:X}", std::to_underlying(device), key));
                    return { device, key };
                }
            }
            ctx.note(std::format("{} mapped", a_name), "on no device");
            return { D::kNone, RE::ControlMap::kInvalid };
        }

        void queueButton(const std::pair<RE::INPUT_DEVICE, std::uint32_t>& a_button, const bool a_down)
        {
            RE::BSInputEventQueue::GetSingleton()->AddButtonEvent(a_button.first, 0, static_cast<std::int32_t>(a_button.second), a_down ? 1.0F : 0.0F, a_down ? 0.0F : 0.15F);
        }

        bool menuOpen(std::string_view a_menu)
        {
            return RE::UI::GetSingleton()->GetMenuOpen(RE::BSFixedString(a_menu));
        }

        void hideMenu(std::string_view a_menu)
        {
            RE::UIMessageQueue::GetSingleton()->AddMessage(RE::BSFixedString(a_menu), RE::UI_MESSAGE_TYPE::kHide);
        }

        // ---- events-unsent: the door's trigger callback, the difficulty check at load, and VR's PausedPlayerUpdateEvent

        /**
         * TESObjectDOOR::AutoDoorCallback(3D, 0, false) on a door of the player's cell: with the flag false the callback
         * clears the rollover (AutoLoadDoorRolloverEvent with no value), as when the player leaves an auto door's trigger.
         */
        std::string doorRoute()
        {
            using func_t = void (*)(RE::NiAVObject*, std::uint32_t, bool);
            static REL::Relocation<func_t> autoDoorCallback{ REL::RelocationID(797145, 2198702) };
            const auto door = re::findInPlayerCell([](RE::TESObjectREFR& a_reference) {
                const auto* base = a_reference.GetObjectReference();
                return base && base->GetFormType() == RE::ENUM_FORM_ID::kDOOR && a_reference.Get3D() && !a_reference.IsDisabled() && !a_reference.IsDeleted();
            });
            if (!door) {
                return "no door with 3D in the player's cell";
            }
            autoDoorCallback(door->Get3D(), 0, false);
            return std::format("TESObjectDOOR::AutoDoorCallback(3D of door {:08X}, 0, false)", door->GetFormID());
        }

        /**
         * PlayerCharacter::LoadGameDifficultyLevel with the game at Survival (iDifficulty 6, bStroud) and the misc stat
         * "Game Difficulty" at 0: the engine bumps the difficulty down to Very Hard (4), sends QueueSurvivalBumpDownMessage
         * and records 5 in the stat. All three put back after the call.
         */
        std::string survivalRoute()
        {
            using func_t = void (*)();
            static REL::Relocation<func_t> loadGameDifficultyLevel{ REL::RelocationID(629780, 2233062) };
            auto* difficulty = RE::GetINISetting("iDifficulty:GamePlay");
            auto* survival = RE::GetINISetting("bStroud:Gameplay");
            if (!difficulty || difficulty->GetType() != RE::Setting::SETTING_TYPE::kInt || !survival || survival->GetType() != RE::Setting::SETTING_TYPE::kBinary) {
                return "iDifficulty:GamePlay (int) or bStroud:Gameplay (bool) not found";
            }
            const RE::BSFixedString stat("Game Difficulty");
            std::int32_t recorded = 0;
            if (!RE::MiscStatManager::QueryStat(stat, recorded)) {
                return "no misc stat \"Game Difficulty\"";
            }
            const auto level = difficulty->GetInt();
            const auto wasSurvival = survival->GetBinary();
            difficulty->SetInt(6);
            survival->SetBinary(true);
            if (recorded != 0) {
                RE::MiscStatManager::ModVal(stat, -recorded, true);
            }
            loadGameDifficultyLevel();
            const auto after = difficulty->GetInt();
            std::int32_t recordedAfter = recorded;
            const bool readAfter = RE::MiscStatManager::QueryStat(stat, recordedAfter);
            difficulty->SetInt(level);
            survival->SetBinary(wasSurvival);
            if (recordedAfter != recorded) {
                RE::MiscStatManager::ModVal(stat, recorded - recordedAfter, true);
            }
            std::int32_t restored = 0;
            const bool readRestored = RE::MiscStatManager::QueryStat(stat, restored);
            return std::format(
                "PlayerCharacter::LoadGameDifficultyLevel at Survival with the stat at 0: difficulty left at {} (4 = bumped down), stat {}{}; "
                "put back: difficulty {}, bStroud {}, stat {}{} (was {})",
                after,
                recordedAfter,
                readAfter ? "" : " (unread)",
                level,
                wasSurvival,
                restored,
                readRestored ? "" : " (unread)",
                recorded);
        }

        struct UnsentState
        {
            int phase = 0;
            std::uint32_t since = 0;
            Watched watched;
        };

        Step unsentStep(Context& ctx)
        {
            auto& state = ctx.state<UnsentState>();
            const auto elapsed = ctx.frame() - state.since;
            const auto enter = [&](const int a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
                return Step::next();
            };
            switch (state.phase) {
            case 0:
                state.watched = arm({ Event::Door, Event::Survival, Event::Paused });
                ctx.note("AutoLoadDoorRolloverEvent route", doorRoute());
                ctx.note("QueueSurvivalBumpDownMessage route", survivalRoute());
                // VR's PipboyMenu::AdvanceMovie sends it only on the map page of a projected Pip-Boy: its sender
                sendThroughEngine(ctx, state.watched, Event::Paused);
                return enter(1);
            case 1:
                sendUnsent(ctx, state.watched, { Event::Door, Event::Survival });
                // GameUIModel counts iSurvivalBumpDownMessageDelayCount updates, then shows an OK box
                return sentSince(state.watched, Event::Survival) ? enter(2) : enter(4);
            case 2:
                if (menuOpen(RE::MessageBoxMenu::MENU_NAME)) {
                    hideMenu(RE::MessageBoxMenu::MENU_NAME);
                    ctx.note("the bump-down box", std::format("shown {} frames after the send, closed", elapsed));
                    return enter(3);
                }
                if (elapsed < 600) {
                    return Step::next();
                }
                ctx.note("the bump-down box", "not shown in 600 frames (GameUIModel may still show it)");
                return enter(4);
            case 3:
                if (menuOpen(RE::MessageBoxMenu::MENU_NAME) && elapsed < 300) {
                    if (elapsed % 60 == 59) {
                        hideMenu(RE::MessageBoxMenu::MENU_NAME);
                    }
                    return Step::next();
                }
                if (menuOpen(RE::MessageBoxMenu::MENU_NAME)) {
                    return Step::fail("the bump-down box didn't close");
                }
                return enter(4);
            default:
                return judge(ctx, state.watched, "the door's trigger callback, LoadGameDifficultyLevel and the engine's senders");
            }
        }

        // ---- events-melee: the melee button pressed and released through the game's input queue

        struct MeleeState
        {
            int phase = 0;
            std::uint32_t since = 0;
            Watched watched;
            std::pair<RE::INPUT_DEVICE, std::uint32_t> button{ RE::INPUT_DEVICE::kNone, RE::ControlMap::kInvalid };
            bool wasDrawn = false;
        };

        Step meleeStep(Context& ctx)
        {
            auto& state = ctx.state<MeleeState>();
            const auto elapsed = ctx.frame() - state.since;
            const auto enter = [&](const int a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
                return Step::next();
            };
            switch (state.phase) {
            case 0:
                state.watched = arm({ Event::Melee });
                state.button = mappedButton(ctx, "Melee");
                return enter(1);
            case 1:
                // a draw or sheathe still running would take the button
                if (!isSettled() && elapsed < 300) {
                    return Step::next();
                }
                state.wasDrawn = player().GetWeaponMagicDrawn();
                if (state.button.first == RE::INPUT_DEVICE::kNone || !isSettled()) {
                    ctx.note("melee button", isSettled() ? "not mapped" : "the weapon never settled: not pressed");
                    return enter(4);
                }
                // MeleeThrowHandler: the press arms it, the release (held less than the throw's threshold) bashes, or
                // draws a sheathed weapon, then sends the event
                queueButton(state.button, true);
                return enter(2);
            case 2:
                if (elapsed < 10) {
                    return Step::next();
                }
                queueButton(state.button, false);
                return enter(3);
            case 3:
                if ((elapsed < 30 || !isSettled()) && elapsed < 400) {
                    return Step::next();
                }
                ctx.note("MeleeAttackJustReleasedEvent route",
                    sentSince(state.watched, Event::Melee) ? "the melee button through BSInputEventQueue" : "the melee button sent nothing");
                return enter(4);
            case 4:
                if (!isSettled() && elapsed < 300) {
                    return Step::next();
                }
                if (isSettled() && player().GetWeaponMagicDrawn() != state.wasDrawn) {
                    player().DrawWeaponMagicHands(state.wasDrawn);
                }
                sendUnsent(ctx, state.watched, { Event::Melee });
                return enter(5);
            default:
                if (elapsed < 60) {
                    return Step::next();
                }
                ctx.note("weapon drawn at the end", std::format("{} (was {})", player().GetWeaponMagicDrawn(), state.wasDrawn));
                return judge(ctx, state.watched, "the melee button or the engine's sender");
            }
        }

        // ---- events-bink: a Bink the probe plays through Papyrus' Game.PlayBink, to its end

        constexpr std::string_view BINK = "LUCK.bk2";

        struct BinkState
        {
            int phase = 0;
            std::uint32_t since = 0;
            Watched watched;
            bool opened = false;
        };

        Step binkStep(Context& ctx)
        {
            constexpr std::uint32_t PLAY_FRAMES = 4000;
            auto& state = ctx.state<BinkState>();
            const auto elapsed = ctx.frame() - state.since;
            const auto enter = [&](const int a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
                return Step::next();
            };
            switch (state.phase) {
            case 0:
                state.watched = arm({ Event::Bink });
                // PlayBinkMenu plays it on the engine's Movie; Main::Swap's update sends the event when it ends, and the
                // menu closes on it
                RE::Console::ExecuteCommand(std::format("cgf \"Game.PlayBink\" \"{}\" true true true true false", BINK).c_str());
                return enter(1);
            case 1:
                if (menuOpen(RE::PlayBinkMenu::MENU_NAME)) {
                    state.opened = true;
                    return enter(2);
                }
                if (elapsed < 180) {
                    return Step::next();
                }
                ctx.note("PlayBinkMenu", std::format("not opened in 180 frames by Game.PlayBink(\"{}\")", BINK));
                return enter(4);
            case 2:
                if (menuOpen(RE::PlayBinkMenu::MENU_NAME) && !sentSince(state.watched, Event::Bink) && elapsed < PLAY_FRAMES) {
                    return Step::next();
                }
                ctx.note("PlayBinkMenu", std::format("{} after {} frames", sentSince(state.watched, Event::Bink) ? "the movie ended" : "no end", elapsed));
                return enter(3);
            case 3:
                if (menuOpen(RE::PlayBinkMenu::MENU_NAME)) {
                    if (elapsed % 60 == 0) {
                        hideMenu(RE::PlayBinkMenu::MENU_NAME);
                    }
                    return elapsed < 600 ? Step::next() : Step::fail("PlayBinkMenu didn't close");
                }
                return enter(4);
            case 4:
                ctx.note("BinkMovieStoppedPlayingEvent route",
                    sentSince(state.watched, Event::Bink) ? std::format("Game.PlayBink(\"{}\") played to its end", BINK) : std::string("the movie sent nothing"));
                sendUnsent(ctx, state.watched, { Event::Bink });
                return enter(5);
            default:
                return judge(ctx, state.watched, "a Bink's end or the engine's sender");
            }
        }

        // ---- events-vats: VATS entered and left through the VATS button, a settler of the probe's own as its target

        struct VatsState
        {
            int phase = 0;
            std::uint32_t since = 0;
            Watched watched;
            RE::ObjectRefHandle settler;
            std::pair<RE::INPUT_DEVICE, std::uint32_t> button{ RE::INPUT_DEVICE::kNone, RE::ControlMap::kInvalid };
            bool wasDrawn = false;
            bool opened = false;
        };

        bool settlerReady(const VatsState& a_state)
        {
            const auto reference = a_state.settler ? a_state.settler.get() : RE::NiPointer<RE::TESObjectREFR>();
            return reference && reference->Get3D();
        }

        Step vatsStep(Context& ctx)
        {
            auto& state = ctx.state<VatsState>();
            const auto elapsed = ctx.frame() - state.since;
            const auto enter = [&](const int a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
                return Step::next();
            };
            switch (state.phase) {
            case 0:
                state.watched = arm({ Event::VatsTarget, Event::VatsHealth });
                state.button = mappedButton(ctx, "VATS");
                state.settler = placeSettler(ctx);
                return enter(1);
            case 1:
                if (!isSettled() && elapsed < 300) {
                    return Step::next();
                }
                state.wasDrawn = player().GetWeaponMagicDrawn();
                if (isSettled() && !state.wasDrawn) {
                    player().DrawWeaponMagicHands(true);
                }
                return enter(2);
            case 2:
                // VATSMenu starts only with the weapon out; the settler is its target
                if ((player().GetWeaponState() != RE::WEAPON_STATE::kDrawn || !settlerReady(state)) && elapsed < 300) {
                    return Step::next();
                }
                if (state.button.first == RE::INPUT_DEVICE::kNone) {
                    return enter(7);
                }
                queueButton(state.button, true);
                return enter(3);
            case 3:
                if (elapsed < 5) {
                    return Step::next();
                }
                queueButton(state.button, false);
                return enter(4);
            case 4:
                if (menuOpen(RE::VATSMenu::MENU_NAME)) {
                    state.opened = true;
                    ctx.note("VATSMenu", std::format("opened {} frames after the button", elapsed));
                    return enter(5);
                }
                if (elapsed < 180) {
                    return Step::next();
                }
                ctx.note("VATSMenu", "not opened in 180 frames");
                return enter(7);
            case 5:
                // leave the way the player does: the button again
                if (elapsed < 90) {
                    return Step::next();
                }
                queueButton(state.button, true);
                return enter(51);
            case 51:
                if (elapsed < 5) {
                    return Step::next();
                }
                queueButton(state.button, false);
                return enter(6);
            case 6:
                if (menuOpen(RE::VATSMenu::MENU_NAME)) {
                    if (elapsed >= 300 && elapsed % 60 == 0) {
                        hideMenu(RE::VATSMenu::MENU_NAME);
                    }
                    return elapsed < 900 ? Step::next() : Step::fail("VATSMenu didn't close");
                }
                ctx.note("VATSMenu closed", std::format("{} frames after the second press{}", elapsed, elapsed > 300 ? " (hidden by the probe)" : ""));
                return enter(7);
            case 7:
                if (elapsed < 30) {
                    return Step::next();
                }
                for (const auto event : { Event::VatsTarget, Event::VatsHealth }) {
                    ctx.note(std::format("{} route", find(event)->name), sentSince(state.watched, event) ? "VATS through its button" : "VATS sent nothing");
                }
                sendUnsent(ctx, state.watched, { Event::VatsTarget, Event::VatsHealth });
                removeSettler(ctx, state.settler);
                return enter(8);
            case 8:
                if (!isSettled() && elapsed < 300) {
                    return Step::next();
                }
                if (isSettled() && player().GetWeaponMagicDrawn() != state.wasDrawn) {
                    player().DrawWeaponMagicHands(state.wasDrawn);
                }
                return enter(9);
            default:
                if (elapsed < 60) {
                    return Step::next();
                }
                ctx.note("weapon drawn at the end", std::format("{} (was {})", player().GetWeaponMagicDrawn(), state.wasDrawn));
                return judge(ctx, state.watched, state.opened ? "VATS or the engine's senders" : "the engine's senders");
            }
        }
    }

    REBENCH_PROBE("R17a", "events-unsent", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 1200,
            .description = "AutoLoadDoorRolloverEvent by TESObjectDOOR::AutoDoorCallback on a door of the cell, QueueSurvivalBumpDownMessage by "
                           "LoadGameDifficultyLevel at Survival (difficulty, bStroud and the stat put back, the box closed), VR's PausedPlayerUpdateEvent "
                           "by its sender; the engine's sender where a route sent nothing: GetEventSource()'s BSTEventSource is the one Notify got",
        },
        unsentStep);

    REBENCH_PROBE("R17a", "events-melee", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 1200,
            .description = "MeleeAttackJustReleasedEvent by the melee button pressed and released through BSInputEventQueue (MeleeThrowHandler), the "
                           "engine's sender where it sent nothing: GetEventSource()'s BSTEventSource is the one Notify got; the weapon state put back",
        },
        meleeStep);

    REBENCH_PROBE("R17a", "events-bink", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 5400,
            .description = "BinkMovieStoppedPlayingEvent by a Bink played to its end with Game.PlayBink (LUCK.bk2; the menu closed if it stays), the "
                           "engine's sender where it sent nothing: GetEventSource()'s BSTEventSource is the one Notify got",
        },
        binkStep);

    REBENCH_PROBE("R17a", "events-vats", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 2400,
            .description = "VATSCommandTargetEvent and VATSForcedEnemyHealthPercentEvent by VATS entered and left with its button (a settler of the "
                           "probe's own as the target, the weapon drawn and put back), the engine's senders where it sent nothing: GetEventSource()'s "
                           "BSTEventSource is the one Notify got",
        },
        vatsStep);
}
