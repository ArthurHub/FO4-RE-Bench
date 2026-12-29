// The HUD's model of its notifications, zeroed memory of the probe's own that no HUD draws; the message of experience; a region's sounds.

#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/HUDComponents.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/PlayerRegionState.h"

#include "core/probes/R40_common.h"

namespace re_bench::probe::r40
{
    namespace
    {
        using Model = r38::Blank<RE::HUDNotificationsModel>;

        constexpr RE::XPChangeData SYNCED{ .playerLevel = 12, .initialExperiencePoints = 300.0F, .experiencePointsAdded = 25.0F, .syncedXP = true };
        constexpr RE::XPChangeData OTHER{ .playerLevel = 12, .initialExperiencePoints = 300.0F, .experiencePointsAdded = 26.0F, .syncedXP = true };
        constexpr RE::XPChangeData ALONE{ .playerLevel = 12, .initialExperiencePoints = 300.0F, .experiencePointsAdded = 25.0F, .syncedXP = false };

        /**
         * A change waits in the model, as its queue has it: the first member of the arena's first piece is all the functions look at.
         */
        void queueChange(Model& a_model, RE::ExperienceModelData* a_change)
        {
            constexpr std::size_t FIRST_AT = 0x28;
            constexpr std::size_t SIZE_AT = 0x30;
            auto* updates = &a_model->experienceUpdates;
            at<RE::ExperienceModelData*>(updates, FIRST_AT) = a_change;
            at<std::uint32_t>(updates, SIZE_AT) = a_change ? 1 : 0;
        }

        /**
         * A change that waits for its notification is shown only once the model has that very change; one that waits for nothing at once.
         */
        void judgeCanDisplay(Tally& a_tally)
        {
            constexpr std::string_view NAME = "HUDNotificationsModel::CanDisplayXPChange";
            Model model;
            const auto ask = [&](const RE::XPChangeData& a_change) {
                r38::Blank<RE::ExperienceModelData> data;
                data->change = a_change;
                return model->CanDisplayXPChange(*data);
            };
            a_tally.answer(NAME, ask(SYNCED), false);
            a_tally.answer(NAME, ask(ALONE), true);
            model->currentSyncedXP = SYNCED;
            a_tally.answer(NAME, ask(SYNCED), true);
            a_tally.answer(NAME, ask(OTHER), false);
        }

        /**
         * The time of the one that shows is the first argument's when it is alone and the second's when others wait; the running timer goes on
         * from there, and never over it.
         */
        void judgeDisplayTimer(Tally& a_tally)
        {
            constexpr std::string_view NAME = "HUDNotificationsModel::UpdateDisplayTimers";
            constexpr std::size_t DATA_AT = 0;
            constexpr std::size_t SIZE_AT = 0x10;
            std::array<r38::Blank<RE::nsHUDTypes::NotificationInfo>, 2> infos;
            for (const std::uint32_t waiting : { 1U, 2U }) {
                Model model;
                at<void*>(&model->notifications, DATA_AT) = infos.data();
                at<std::uint32_t>(&model->notifications, SIZE_AT) = waiting;
                model->UpdateDisplayTimers(2000, 5000);
                const auto& timer = model->displayTimer;
                const float wanted = waiting == 1 ? 2.0F : 5.0F;
                a_tally.check(NAME, timer.isActive && isNear(timer.duration, wanted) && isNear(timer.timeRemaining, wanted), [&] {
                    return std::format("with {} it shows for {} s, {} s left", waiting, timer.duration, timer.timeRemaining);
                });
                model->UpdateDisplayTimers(2000, 5000);
                a_tally.check(NAME, isNear(timer.duration, wanted) && timer.timeRemaining <= wanted && timer.timeRemaining >= 0.0F, [&] {
                    return std::format("then {} s of {} are left", timer.timeRemaining, timer.duration);
                });
            }
        }

        /**
         * The four functions of a change tied to a notification, which 1.10.984 and later have in their callers.
         */
        void judgeSyncedChange(Tally& a_tally)
        {
            if (REL::Module::IsNG()) {
                return;
            }
            Model model;
            RE::XPChangeData change = SYNCED;
            RE::XPChangeData other = OTHER;
            model->SetSyncedXPUpdate(change, 1500);
            const auto& cooldown = model->experienceDisplayCooldownTimer;
            const auto& held = model->currentSyncedXP;
            a_tally.check("HUDNotificationsModel::SetSyncedXPUpdate",
                held.has_value() && isNear(held->experiencePointsAdded, 25.0F) && held->playerLevel == 12 && held->syncedXP && cooldown.isActive && isNear(cooldown.duration, 1.5F),
                [&] {
                    return std::format("it holds {}, for {} s", held.has_value() ? "a change" : "nothing", cooldown.duration);
                });

            r38::Blank<RE::ExperienceModelData> waiting;
            waiting->change = SYNCED;
            constexpr std::string_view READY = "HUDNotificationsModel::IsExperienceMeterReadyToShowSyncedXP";
            a_tally.answer(READY, model->IsExperienceMeterReadyToShowSyncedXP(change), false);
            queueChange(model, &*waiting);
            a_tally.answer(READY, model->IsExperienceMeterReadyToShowSyncedXP(change), false);
            // the cooldown counts as showing one
            model->experienceDisplayCooldownTimer.isActive = false;
            a_tally.answer(READY, model->IsExperienceMeterReadyToShowSyncedXP(change), true);
            a_tally.answer(READY, model->IsExperienceMeterReadyToShowSyncedXP(other), false);

            constexpr std::string_view DONE = "HUDNotificationsModel::IsExperienceMeterDoneShowingSyncedXP";
            auto& shown = model->experienceDisplayTimer;
            queueChange(model, nullptr);
            a_tally.answer(DONE, model->IsExperienceMeterDoneShowingSyncedXP(change), false);
            shown.isActive = true;
            shown.timeRemaining = 1.0F;
            a_tally.answer(DONE, model->IsExperienceMeterDoneShowingSyncedXP(change), false);
            shown.timeRemaining = 0.0F;
            a_tally.answer(DONE, model->IsExperienceMeterDoneShowingSyncedXP(change), true);
            queueChange(model, &*waiting);
            a_tally.answer(DONE, model->IsExperienceMeterDoneShowingSyncedXP(change), false);
            a_tally.answer(DONE, model->IsExperienceMeterDoneShowingSyncedXP(other), true);
            queueChange(model, nullptr);

            model->experienceDisplayCooldownTimer.isActive = false;
            model->ClearSyncedXPUpdate();
            a_tally.check("HUDNotificationsModel::ClearSyncedXPUpdate", !held.has_value() && !shown.isActive && cooldown.isActive && cooldown.duration > 0.0F, [&] {
                return std::format("it holds {}, shows {}, waits {} s", held.has_value() ? "a change" : "nothing", shown.isActive, cooldown.duration);
            });
        }

        struct Experience
        {
            std::uint32_t level;
            float before;
            float added;
        };

        /**
         * The HUD's message has the level and both numbers. No experience is added, so the player stays as he is.
         */
        void judgeExperience(Tally& a_tally)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            constexpr float BEFORE = 1234.5F;
            const auto held = player->syncedXPChange;
            std::vector<Experience> events;
            {
                const r38::Sink<RE::HUDExperienceUpdateEvent, Experience> sink(RE::HUDExperienceUpdateEvent::GetEventSource(), [](const RE::HUDExperienceUpdateEvent& a_event) {
                    const auto& change = at<RE::XPChangeData>(&a_event, 0);
                    return Experience{ change.playerLevel, change.initialExperiencePoints, change.experiencePointsAdded };
                });
                player->OnExperienceModified(BEFORE, 0.0F);
                events = sink.events();
            }
            player->syncedXPChange = held;
            a_tally.check("PlayerCharacter::OnExperienceModified",
                events.size() == 1 && events[0].level == static_cast<std::uint32_t>(player->GetLevel()) && isNear(events[0].before, BEFORE) && isNear(events[0].added, 0.0F),
                [&] {
                    return events.empty() ? std::string("no message")
                                          : std::format("{} messages, level {}, {} and {}", events.size(), events[0].level, events[0].before, events[0].added);
                });
        }

        /**
         * A region state of the probe's own with two sounds, which the function only copies the addresses of.
         */
        void judgeRegionSounds(Tally& a_tally)
        {
            r38::Blank<RE::PlayerRegionState> state;
            RE::BSTArray<RE::TESRegionSound*> sounds;
            RE::BSTArray<RE::TESRegionSound*> copy;
            std::array<std::byte, 2> places{};
            auto* first = reinterpret_cast<RE::TESRegionSound*>(places.data());
            auto* second = reinterpret_cast<RE::TESRegionSound*>(places.data() + 1);
            sounds.push_back(first);
            sounds.push_back(second);
            std::memcpy(static_cast<void*>(&state->regionSounds), &sounds, sizeof(sounds));
            state->GetRegionSoundsCopy(copy);
            a_tally.check("PlayerRegionState::GetRegionSoundsCopy", copy.size() == 2 && copy[0] == first && copy[1] == second && copy.data() != sounds.data(), [&] {
                return std::format("{} sounds of 2", copy.size());
            });
        }

        REBENCH_PROBE("R40", "hud-model", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "a HUD notification model of the probe's own: its timers and the experience tied to a notification; the experience's message",
            },
            [](Context& a_ctx) -> Step {
                Tally tally;
                judgeCanDisplay(tally);
                judgeDisplayTimer(tally);
                judgeSyncedChange(tally);
                judgeExperience(tally);
                judgeRegionSounds(tally);
                return tally.result(a_ctx);
            });
    }
}
