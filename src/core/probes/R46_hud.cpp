// What the HUD shows and how it goes on from frame to frame: models, a menu and a queue of subtitles of the bench's own, and the game's own
// message queue with a message of the bench's.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "RE/Bethesda/BSTimer.h"
#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/HUDComponents.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/SubtitleManager.h"
#include "RE/Bethesda/UI.h"
#include "RE/Bethesda/VATS.h"

#include "core/probes/R46_common.h"

namespace re_bench::probe::r46
{
    namespace
    {
        using Notifications = Blank<RE::HUDNotificationsModel>;
        using Info = Blank<RE::nsHUDTypes::NotificationInfo>;

        constexpr RE::XPChangeData CHANGE{ .playerLevel = 12, .initialExperiencePoints = 300.0F, .experiencePointsAdded = 25.0F, .syncedXP = true };

        /**
         * Tells the HUD that a value is gone, so that it takes down what a model of the bench's own has put up.
         */
        template <class Event>
        void takeDown()
        {
            const Event none{};
            Event::GetEventSource()->Notify(none);
        }

        /**
         * One notification in a model of the bench's own.
         */
        void hold(Notifications& a_model, Info& a_info)
        {
            constexpr std::size_t DATA_AT = 0;
            constexpr std::size_t SIZE_AT = 0x10;
            at<void*>(&a_model->notifications, DATA_AT) = &*a_info;
            at<std::uint32_t>(&a_model->notifications, SIZE_AT) = 1;
        }

        /**
         * A change of experience waits in a model, as its queue has it; null for none.
         */
        void queueChange(Notifications& a_model, RE::ExperienceModelData* a_change)
        {
            constexpr std::size_t FIRST_AT = 0x28;
            constexpr std::size_t SIZE_AT = 0x30;
            auto* updates = &a_model->experienceUpdates;
            at<RE::ExperienceModelData*>(updates, FIRST_AT) = a_change;
            at<std::uint32_t>(updates, SIZE_AT) = a_change ? 1 : 0;
        }

        /**
         * Whether a model shows the notification: its small line is the title, and its large one the description.
         */
        bool shows(Notifications& a_model, Info& a_info)
        {
            const auto& shown = a_model->currentNotification.optionalValue;
            return shown.has_value() && shown->title == a_info->prefix && shown->description == a_info->title;
        }

        /**
         * A place's name goes up once the change of experience it waits for is next, and the timer runs on the next call.
         */
        void judgePlace(Checks& a_tally)
        {
            constexpr auto BINDING = "HUDNotificationsModel::UpdateLocationVignette";
            Notifications model;
            Info info;
            Blank<RE::ExperienceModelData> change;
            info->title = "RE Bench place";
            info->prefix = "RE Bench found";
            info->soundName = "UIMenuOK";
            info->xpChange = CHANGE;
            change->change = CHANGE;
            hold(model, info);
            model->UpdateLocationVignette();
            a_tally.answer(BINDING, model->currentNotification.optionalValue.has_value(), false);
            queueChange(model, &*change);
            model->UpdateLocationVignette();
            a_tally.answer(BINDING, model->currentNotification.optionalValue.has_value(), true);
            a_tally.check(BINDING,
                shows(model, info) && model->currentSyncedXP.has_value() && !model->displayTimer.isActive,
                "the texts aren't the place's, or its experience isn't tied to it");
            model->UpdateLocationVignette();
            a_tally.check(BINDING, model->displayTimer.isActive && model->displayTimer.duration > 0.0F, "its time doesn't start on the next call");
            model->currentNotification.optionalValue.reset();
            takeDown<RE::HUDNotificationDisplayEvent>();
        }

        /**
         * A finished quest: its last objective first, then a wait, and the quest itself after it.
         */
        void judgeQuest(Checks& a_tally)
        {
            constexpr auto BINDING = "HUDNotificationsModel::UpdateQuestVignette_QuestCompleted";
            // a quest without an animated Vault Boy, so that the HUD has none to load
            auto* quest = findForm<RE::TESQuest>([](const RE::TESQuest& a_quest) {
                return a_quest.swfFile.empty();
            });
            if (!quest) {
                return a_tally.leave({ BINDING }, "every quest has a Vault Boy");
            }
            Notifications model;
            Info info;
            Blank<RE::ExperienceModelData> change;
            info->title = "RE Bench quest";
            info->prefix = "RE Bench done";
            info->soundName = "UIMenuOK";
            info->quest = quest;
            info->xpChange = CHANGE;
            change->change = CHANGE;
            RE::nsHUDTypes::ObjectiveData objective{};
            objective.objectiveName = "RE Bench objective";
            info->objectives.push_back(objective);
            hold(model, info);
            auto& wait = model->syncedEventTimer;
            const auto& shownObjective = model->currentObjective.optionalValue;
            const auto isUp = [&] {
                return model->currentNotification.optionalValue.has_value();
            };

            model->UpdateQuestVignette_QuestCompleted();
            a_tally.check(BINDING, !shownObjective.has_value() && info->objectives.size() == 1, "an objective goes up while another one is there");
            model->canShowNextObjective.eventDataStruct.optionalValue = true;
            model->UpdateQuestVignette_QuestCompleted();
            a_tally.check(BINDING,
                shownObjective.has_value() && shownObjective->objectiveName == objective.objectiveName && info->objectives.empty() && wait.isActive && !isUp(),
                "the objective doesn't go up, or not alone");
            queueChange(model, &*change);
            wait.timeRemaining = 1000.0F;
            model->UpdateQuestVignette_QuestCompleted();
            a_tally.answer(BINDING, isUp(), false);
            wait.timeRemaining = 0.0F;
            model->UpdateQuestVignette_QuestCompleted();
            a_tally.answer(BINDING, isUp(), true);
            a_tally.check(BINDING, shows(model, info) && model->currentQuestVaultBoy.optionalValue.has_value(), "the texts aren't the quest's, or the Vault Boy isn't asked for");

            model->currentNotification.optionalValue.reset();
            model->currentObjective.optionalValue.reset();
            model->currentQuestVaultBoy.optionalValue.reset();
            std::destroy_at(&info->objectives);
            takeDown<RE::HUDNotificationDisplayEvent>();
            takeDown<RE::HUDObjectiveDisplayEvent>();
            takeDown<RE::HUDQuestVaultBoySwfName>();
        }

        /**
         * The meter starts where the change does and moves on by one step a call, with the points it stands for.
         */
        void judgeMeter(Checks& a_tally)
        {
            constexpr auto BINDING = "HUDNotificationsModel::UpdateExperienceMeter";
            constexpr float START = 0.2F;
            // so far that the change isn't over in this probe: its end would take it out of the queue
            constexpr float END = 50.0F;
            constexpr float RANGE = 10000.0F;
            constexpr float LEVEL = 5000.0F;
            Notifications model;
            Blank<RE::ExperienceModelData> change;
            change->change = CHANGE;
            change->change.syncedXP = false;
            change->change.initialExperiencePoints = LEVEL + START * RANGE;
            change->levelExperience = LEVEL;
            change->levelRange = RANGE;
            change->startProgress = START;
            change->endProgress = END;
            queueChange(model, &*change);
            const auto& meter = model->experienceMeter.optionalValue;
            model->UpdateExperienceMeter();
            a_tally.answer(BINDING, meter.has_value(), false);
            model->experienceMeterModes.canBeVisible = true;
            model->UpdateExperienceMeter();
            a_tally.answer(BINDING, meter.has_value(), true);
            if (!meter.has_value()) {
                return;
            }
            a_tally.check(BINDING, isNear(meter->progressPercent, START) && meter->xpAmount == 0 && !meter->showLevelUp, [&] {
                return std::format("it starts at {} with {}", meter->progressPercent, meter->xpAmount);
            });
            float before = meter->progressPercent;
            float step = 0.0F;
            for (int i = 0; i < 3; ++i) {
                model->UpdateExperienceMeter();
                const float now = meter->progressPercent;
                const float points = (now - START) * RANGE;
                const bool isSameStep = i == 0 || isNear(now - before, step, 1e-4F);
                a_tally.check(BINDING, now > before && now < END && isSameStep && std::abs(static_cast<float>(meter->xpAmount) - points) <= 1.0F, [&] {
                    return std::format("it goes from {} to {}, with {} points and not {}", before, now, meter->xpAmount, points);
                });
                step = now - before;
                before = now;
            }
            model->experienceMeter.optionalValue.reset();
            takeDown<RE::ExperienceMeterDisplayEvent>();
        }

        /**
         * The next message of the game's queue goes up. False while the HUD has others, or can't show one.
         */
        bool judgeMessage(Checks& a_tally)
        {
            constexpr auto BINDING = "HUDMessagesModel::UpdateHUDModel";
            auto* model = RE::HUDDataModel::GetSingleton()->GetMessagesModel();
            const auto& canShow = model->canShowNextMessage.eventDataStruct.optionalValue;
            const RE::BSFixedString text("RE Bench: a message of its own");
            const auto isUp = [&] {
                const auto& next = model->nextMessage.optionalValue;
                return next.has_value() && next->message == text;
            };
            constexpr std::size_t SIZE_AT = 0x30;
            const auto& queued = at<std::uint32_t>(&model->queuedMessages, SIZE_AT);
            const auto& featured = model->showingFeaturedItemVaultBoy.eventDataStruct.optionalValue;
            // a Vault Boy and the console hold the messages back
            const bool isHeldBack =
                model->questVaultBoySwfName.eventDataStruct.optionalValue.has_value() || (featured.has_value() && *featured) || RE::UI::GetSingleton()->GetMenuOpen<RE::Console>();
            if (!canShow.has_value() || !*canShow || queued != 0 || !model->validHUDModes.canBeVisible || isHeldBack) {
                return false;
            }
            RE::ShowHUDMessageEvent message{};
            message.message = text;
            auto* sink = static_cast<RE::BSTEventSink<RE::ShowHUDMessageEvent>*>(model);
            sink->ProcessEvent(message, nullptr);
            const bool isWaiting = queued == 1;
            const bool wasUp = isUp();
            model->UpdateHUDModel();
            if (!isWaiting) {
                a_tally.leave({ BINDING }, "the message didn't go into the queue");
            } else {
                a_tally.answer(BINDING, wasUp, false);
                a_tally.answer(BINDING, isUp(), true);
                a_tally.check(BINDING, queued == 0, "it is still in the queue");
            }
            return true;
        }

        /**
         * The list of explosives is there while the HUD's mode has it, and gone when it hasn't.
         */
        void judgeExplosives(Checks& a_tally)
        {
            constexpr auto BINDING = "HUDExplosivesDataModel::UpdateHUDModel";
            auto* model = RE::HUDDataModel::GetSingleton()->GetExplosivesModel();
            const auto& list = model->currentIndicators.optionalValue;
            for (const bool isVisible : { true, false, true }) {
                const Swapped visible(model->validHUDModes.canBeVisible, isVisible);
                model->UpdateHUDModel();
                a_tally.answer(BINDING, list.has_value(), isVisible);
            }
        }

        /**
         * A part of a HUD that counts how often it is updated, and keeps the modes it is told.
         */
        struct Part
        {
            const std::uintptr_t* slots;
            std::uint32_t updates;
            std::uint32_t changes;
            const void* modes;
        };

        void countUpdate(Part* a_part)
        {
            ++a_part->updates;
        }

        void keepModes(Part* a_part, const void* a_modes)
        {
            ++a_part->changes;
            a_part->modes = a_modes;
        }

        /**
         * A HUD of the bench's own with three parts and the game's modes: each part is updated once by the one function, and told the modes
         * once by the other, which also tells the game that the modes and what the player points at have changed.
         */
        void judgeMenu(Checks& a_tally)
        {
            constexpr auto UPDATE = "HUDMenu::UpdateHUD";
            constexpr auto MODES = "HUDMenu::OnHUDModeChanged";
            constexpr std::uint32_t INLINE = 0x80000000;
            constexpr std::size_t PARTS_AT = 8;
            constexpr std::size_t SIZE_AT = 0x108;
            const auto menu = RE::UI::GetSingleton()->GetMenu<RE::HUDMenu>();
            if (!menu) {
                return a_tally.leave({ UPDATE, MODES }, "there is no HUD");
            }
            std::array<std::uintptr_t, 16> slots{};
            slots[4] = reinterpret_cast<std::uintptr_t>(&countUpdate);
            slots[5] = reinterpret_cast<std::uintptr_t>(&keepModes);
            std::array<Part, 3> parts{};
            auto own = std::make_unique<Blank<RE::HUDMenu>>();
            auto& hud = *own;
            // whoever hears of the own HUD's modes finds the ones the game has now
            for (const auto& mode : menu->hudModes) {
                hud->hudModes.push_back(mode);
            }
            auto* list = &hud->hudObjects;
            at<std::uint32_t>(list, 0) = INLINE | 32;
            for (std::size_t i = 0; i < parts.size(); ++i) {
                parts[i].slots = slots.data();
                at<Part*>(list, PARTS_AT + i * sizeof(void*)) = &parts[i];
            }
            const auto count = [&](const std::uint32_t a_parts) {
                at<std::uint32_t>(list, SIZE_AT) = a_parts;
            };
            const auto have = [&](std::uint32_t Part::* a_member, const std::array<std::uint32_t, 3>& a_wanted) {
                return std::ranges::equal(parts, a_wanted, {}, a_member);
            };
            count(2);
            hud->UpdateHUD();
            count(3);
            hud->UpdateHUD();
            a_tally.check(UPDATE, have(&Part::updates, { 2, 2, 1 }) && have(&Part::changes, { 0, 0, 0 }), [&] {
                return std::format("the parts are updated {}, {} and {} times", parts[0].updates, parts[1].updates, parts[2].updates);
            });

            std::vector<const void*> modes;
            std::vector<bool> picks;
            {
                const r38::Sink<RE::HUDModeEvent, const void*> modeSink(RE::HUDModeEvent::GetEventSource(), [](const RE::HUDModeEvent& a_event) {
                    return static_cast<const void*>(a_event.currentHUDModes);
                });
                const r38::Sink<RE::PickRefStateChangedEvent, bool> pickSink(RE::PickRefStateChangedEvent::GetEventSource(), [](const RE::PickRefStateChangedEvent& a_event) {
                    return a_event.optionalValue.has_value() && *a_event.optionalValue;
                });
                hud->OnHUDModeChanged();
                modes = modeSink.events();
                picks = pickSink.events();
            }
            const bool isTold = have(&Part::changes, { 1, 1, 1 }) && have(&Part::updates, { 2, 2, 1 }) && std::ranges::all_of(parts, [&](const Part& a_part) {
                return a_part.modes == &hud->hudModes;
            });
            a_tally.check(MODES, isTold, "the parts aren't told the menu's modes once each");
            a_tally.check(MODES, modes.size() == 1 && modes[0] == &hud->hudModes && picks.size() == 1 && picks[0], [&] {
                return std::format("{} events of the modes and {} of what is pointed at", modes.size(), picks.size());
            });
            // the last to have told its modes is the game's own HUD, whose list stays
            const RE::HUDModeEvent real{ &menu->hudModes };
            RE::HUDModeEvent::GetEventSource()->Notify(real);
            std::destroy_at(&hud->hudModes);
        }

        /**
         * A queue of the bench's own: a line too far off isn't shown, one near is, and one that is forced whatever its distance.
         */
        void judgeSubtitles(Checks& a_tally)
        {
            constexpr auto BINDING = "SubtitleManager::DisplayNextSubtitle";
            const d_common::SubtitlesOn on;
            const auto speaker = RE::PlayerCharacter::GetSingleton()->GetHandle();
            Blank<RE::SubtitleManager> queue;
            a_tally.answer(BINDING, queue->DisplayNextSubtitle(), true);

            struct Case
            {
                const char* text;
                RE::SUBTITLE_PRIORITY priority;
                float distance;
                bool isShown;
            };

            constexpr float FAR_OFF = 1e14F;
            const Case cases[]{
                { "RE Bench far", RE::SUBTITLE_PRIORITY::kNormal, FAR_OFF, false },
                { "RE Bench near", RE::SUBTITLE_PRIORITY::kNormal, 1.0F, true },
                { "RE Bench forced", RE::SUBTITLE_PRIORITY::kForce, FAR_OFF, true },
            };
            auto& shown = queue->subtitleDisplayData.optionalValue;
            for (const auto& one : cases) {
                RE::SubtitleInfo info{};
                info.speaker = speaker;
                info.subtitleText = one.text;
                info.priority = one.priority;
                info.distFromPlayer = one.distance;
                queue->subtitlePriorityArray.clear();
                queue->subtitlePriorityArray.push_back(info);
                queue->currentSpeaker = {};
                shown.reset();
                const bool answer = queue->DisplayNextSubtitle();
                a_tally.answer(BINDING, answer, one.isShown);
                a_tally.check(BINDING,
                    shown.has_value() == one.isShown && (queue->currentSpeaker == speaker) == one.isShown && (!one.isShown || shown->subtitleText == info.subtitleText),
                    [&] {
                        return std::format("'{}' shows '{}'", one.text, shown.has_value() ? shown->subtitleText.c_str() : "nothing");
                    });
            }
            shown.reset();
            std::destroy_at(&queue->subtitlePriorityArray);
            takeDown<RE::HUDSubtitleDisplayEvent>();
        }

        /**
         * The lock is the one the subtitles are shown under: while it is held here, another thread doesn't come through.
         */
        void judgeLock(Checks& a_tally)
        {
            constexpr auto BINDING = "SubtitleManager::GetRWLock";
            using namespace std::chrono_literals;
            auto queue = std::make_shared<Blank<RE::SubtitleManager>>();
            const auto isThrough = std::make_shared<std::atomic<bool>>(false);
            const auto isBegun = std::make_shared<std::atomic<bool>>(false);
            const auto show = [queue, isThrough, isBegun] {
                *isBegun = true;
                (*queue)->DisplayNextSubtitle();
                *isThrough = true;
            };
            auto& lock = RE::SubtitleManager::GetRWLock();
            std::thread other;
            {
                const RE::BSAutoWriteLock held(lock);
                other = std::thread(show);
                while (!*isBegun) {
                    std::this_thread::yield();
                }
                std::this_thread::sleep_for(30ms);
                a_tally.answer(BINDING, *isThrough, false);
            }
            other.join();
            a_tally.answer(BINDING, *isThrough, true);
        }

        /**
         * The player's time in V.A.T.S. goes with the world's, and with the share of a slowdown he has of his own.
         */
        void judgeTime(Checks& a_tally)
        {
            constexpr auto BINDING = "VATS::GetPlayerUpdateMult";
            auto own = std::make_unique<Blank<RE::VATS>>();
            auto& vats = *own;
            const float world = RE::BSTimer::QGlobalTimeMultiplier();
            if (world <= 0.0F) {
                return a_tally.leave({ BINDING }, "the world stands still");
            }
            const float wanted = RE::BSTimer::QGlobalTimeMultiplierTarget() / world;
            for (const auto& [slowdown, players] : { std::pair(0.0F, 5.0F), std::pair(0.5F, 0.25F), std::pair(0.25F, 1.0F) }) {
                vats->magicTimeSlowdown = slowdown;
                vats->playerMagicTimeSlowdown = players;
                const float share = slowdown > 0.0F ? players / slowdown : 1.0F;
                const float got = vats->GetPlayerUpdateMult();
                a_tally.check(BINDING, isNear(got, wanted * share), [&] {
                    return std::format("{} with a slowdown of {} and {}, not {}", got, slowdown, players, wanted * share);
                });
            }
        }

        struct State
        {
            Checks tally;
            bool isBegun = false;
        };

        REBENCH_PROBE("R46", "own-hud", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 900,
                .description =
                    "The HUD's notifications, experience, subtitles and parts in models of the probe's own, a message of its own in the game's queue, the explosives' list "
                    "and the player's time in V.A.T.S.",
            },
            [](Context& ctx) -> Step {
                constexpr std::uint32_t WAITING = 800;
                auto& state = ctx.state<State>();
                auto& tally = state.tally;
                if (!state.isBegun) {
                    state.isBegun = true;
                    judgeExplosives(tally);
                    judgeMenu(tally);
                    judgeSubtitles(tally);
                    judgeLock(tally);
                    judgeTime(tally);
                }
                // the HUD may still have a message, and shows its own things first
                if (!judgeMessage(tally)) {
                    if (ctx.step() < WAITING) {
                        return Step::next();
                    }
                    tally.leave({ "HUDMessagesModel::UpdateHUDModel" }, "the HUD never had room for a message");
                }
                judgePlace(tally);
                judgeQuest(tally);
                judgeMeter(tally);
                return tally.result(ctx);
            });
    }
}
