// Probes on the audio manager: what a call does to a playing sound, seen in the engine's own object of it and on the clock.

#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "RE/Bethesda/BSAudioManager.h"
#include "RE/Bethesda/BSGameSound.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/TESAudio.h"
#include "RE/Bethesda/TESCamera.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_sound
{
    namespace
    {
        using namespace r38;
        using Clock = std::chrono::steady_clock;

        /**
         * A sound of the probe's own, stopped and released with its last owner.
         */
        std::shared_ptr<RE::BSSoundHandle> newSound()
        {
            return { new RE::BSSoundHandle(), [](RE::BSSoundHandle* a_handle) {
                        a_handle->Stop();
                        a_handle->Release();
                        delete a_handle;
                    } };
        }

        /**
         * The engine's object of a sound, from the manager's map; null once the sound is gone.
         */
        const RE::BSGameSound* gameSound(const RE::BSSoundHandle& a_handle)
        {
            auto* manager = RE::BSAudioManager::GetSingleton();
            const auto found = manager->soundMap.find(a_handle.soundID);
            return found == manager->soundMap.end() ? nullptr : found->second;
        }

        /**
         * A sound category of the data other than a_not.
         */
        RE::BSISoundCategory* anotherCategory(const RE::BSISoundCategory* a_not)
        {
            RE::BSISoundCategory* other = nullptr;
            r32_common::forEachForm<RE::BGSSoundCategory>([&](RE::BGSSoundCategory& a_form) {
                auto* category = static_cast<RE::BSISoundCategory*>(&a_form);
                if (!other && category != a_not) {
                    other = category;
                }
                return other == nullptr;
            });
            return other;
        }

        // ------------------------------------------------------------------------------------ messages of a playing sound

        /**
         * Lets the audio thread run again, whichever way the probe ends: a thread left suspended keeps the game silent.
         */
        struct Suspension
        {
            bool isOn = false;

            ~Suspension()
            {
                if (isOn) {
                    RE::BSAudioManager::GetSingleton()->ResumeAudioThread();
                }
            }
        };

        struct MessageRun
        {
            Phase phase;
            Tally tally;
            std::shared_ptr<RE::BSSoundHandle> sound = newSound();
            std::shared_ptr<RE::BSSoundHandle> bystander = newSound();
            std::shared_ptr<Suspension> suspension = std::make_shared<Suspension>();
            RE::BSISoundCategory* wanted = nullptr;
            std::uint8_t bystanderPriority = 0;
            std::uint16_t bystanderFade = 0;
            const RE::BSISoundCategory* bystanderCategory = nullptr;
        };

        constexpr std::uint16_t FADE = 1234;
        constexpr std::uint16_t SECOND_FADE = 321;
        constexpr std::uint8_t PRIORITY = 93;

        /**
         * Two looping sounds; everything is asked for the first and has to leave the second alone, so an ID that isn't read shows.
         */
        Step messages(Context& ctx)
        {
            auto& run = ctx.state<MessageRun>();
            auto& tally = run.tally;
            auto* manager = RE::BSAudioManager::GetSingleton();
            const auto waited = run.phase.waited(ctx);
            const auto* object = run.phase.at > 0 ? gameSound(*run.sound) : nullptr;
            const auto* other = run.phase.at > 0 ? gameSound(*run.bystander) : nullptr;
            if (run.phase.at > 1 && (!object || !other)) {
                return Step::fail("a looping sound left the manager's map");
            }
            switch (run.phase.at) {
            case 0: {
                RE::BSSoundHandle none;
                // a handle that names no sound: fails if the address answers "ready" whatever it is given
                tally.answer("BSSoundHandle::IsReady", none.IsReady(), false);
                const auto* descriptor = RE::BGSAudio::GetSoundDescriptor("UIPipBoyHumLP");
                for (const auto& sound : { run.sound, run.bystander }) {
                    if (!manager->GetSoundHandle(*sound, descriptor, 0.0F, 0x10) || !sound->Play()) {
                        return Step::fail("the looping sound doesn't play");
                    }
                    sound->SetVolume(0.05F);
                }
                return run.phase.to(ctx, 1);
            }
            case 1: {
                if (!object || !other || !run.sound->IsPlaying() || !run.bystander->IsPlaying() || waited < 30) {
                    return waited < 300 ? Step::next() : Step::skip("the sounds never played: the game has no audio device");
                }
                // a sound that plays has its file open
                tally.answer("BSSoundHandle::IsReady", run.sound->IsReady(), true);
                run.bystanderPriority = other->priority;
                run.bystanderFade = other->systemAttenuation;
                run.bystanderCategory = other->category;
                run.wanted = anotherCategory(object->category);
                // BSAudioManager::FadeTo(ID, attenuation, milliseconds, 0): attenuation and time swapped would fade to 100, not to 1234
                manager->FadeTo(run.sound->soundID, FADE, 100, 0);
                // the message SetPriority sends, composed by hand: data and ID swapped would reach no sound
                manager->ComposeMessage(RE::BSAudioManager::SOUND_MSG::kSetPriority, run.sound->soundID, PRIORITY, nullptr, nullptr, RE::NiPoint3{});
                if (run.wanted) {
                    run.sound->SetSoundCategory(run.wanted, 0);
                }
                return run.phase.to(ctx, 2);
            }
            case 2: {
                const bool isDone = object->systemAttenuation == FADE && object->priority == PRIORITY && (!run.wanted || object->category == run.wanted);
                if (!isDone && waited < 120) {
                    return Step::next();
                }
                // each is read in the engine's object of the sound, which another sound's call or another message would leave as it was
                tally.check("BSAudioManager::FadeTo", object->systemAttenuation == FADE && other->systemAttenuation == run.bystanderFade, [&] {
                    return std::format("the attenuation is {}, not {}; the other sound's went from {} to {}",
                        object->systemAttenuation,
                        FADE,
                        run.bystanderFade,
                        other->systemAttenuation);
                });
                tally.check("BSAudioManager::ComposeMessage", object->priority == PRIORITY && other->priority == run.bystanderPriority, [&] {
                    return std::format("the priority is {}, not {}; the other sound's went from {} to {}", object->priority, PRIORITY, run.bystanderPriority, other->priority);
                });
                if (run.wanted) {
                    tally.check("BSSoundHandle::SetSoundCategory", object->category == run.wanted && other->category == run.bystanderCategory, [&] {
                        return std::format("the sound's category is {:p}, not {:p}", static_cast<const void*>(object->category), static_cast<const void*>(run.wanted));
                    });
                }
                // with the thread stopped a message has to wait: fails if the address stops nothing
                run.suspension->isOn = true;
                manager->SuspendAudioThread();
                manager->FadeTo(run.sound->soundID, SECOND_FADE, 0, 0);
                return run.phase.to(ctx, 3);
            }
            case 3: {
                if (object->systemAttenuation == SECOND_FADE) {
                    tally.check("BSAudioManager::SuspendAudioThread", false, [&] {
                        return std::format("a message was handled {} frames after it", waited);
                    });
                    return tally.result(ctx);
                }
                if (waited < 20) {
                    return Step::next();
                }
                manager->ResumeAudioThread();
                run.suspension->isOn = false;
                return run.phase.to(ctx, 4);
            }
            default: {
                if (object->systemAttenuation != SECOND_FADE && waited < 120) {
                    return Step::next();
                }
                // the message that waited arrives now: fails if Resume does nothing, or if the wait above had another reason
                const bool isHandled = object->systemAttenuation == SECOND_FADE;
                tally.check("BSAudioManager::SuspendAudioThread", isHandled, [] {
                    return std::string("the message never arrived, so its waiting proves nothing");
                });
                tally.check("BSAudioManager::ResumeAudioThread", isHandled, [&] {
                    return std::format("the message still waits after {} frames", waited);
                });
                return tally.result(ctx);
            }
            }
        }

        REBENCH_PROBE("R38", "sound-messages", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 700,
                .description = "two looping sounds of the probe's own: a fade, a priority message and a category sent to one, read in the engine's object of it, "
                               "with the other unchanged; a message that waits while the audio thread is suspended and arrives when it runs again",
            },
            [](Context& ctx) -> Step {
                return messages(ctx);
            });

        // ------------------------------------------------------------------------------------ the length of a sound, by the clock

        struct LengthRun
        {
            Phase phase;
            Tally tally;
            std::vector<RE::BGSSoundDescriptorForm*> candidates;
            std::size_t next = 0;
            std::shared_ptr<RE::BSSoundHandle> sound;
            std::uint64_t duration = 0;
            Clock::time_point started;
            bool isPlaying = false;
            bool isSeeking = false;
            std::uint32_t again = 0;
        };

        /**
         * Finds a one-shot sound of 3 to 8 seconds, lets it play to its end, then again from two seconds before its end: the clock has to
         * agree with GetDuration both times, and Seek with the difference.
         */
        Step length(Context& ctx)
        {
            auto& run = ctx.state<LengthRun>();
            auto* manager = RE::BSAudioManager::GetSingleton();
            const auto waited = run.phase.waited(ctx);
            const auto elapsed = [&] {
                return std::chrono::duration<float, std::milli>(Clock::now() - run.started).count();
            };
            const auto start = [&](RE::BGSSoundDescriptorForm* a_form) {
                run.sound = newSound();
                run.isPlaying = false;
                if (!manager->GetSoundHandle(*run.sound, a_form->impl, 0.0F, 0x10)) {
                    return false;
                }
                run.sound->SetVolume(0.02F);
                return run.sound->Play();
            };
            switch (run.phase.at) {
            case 0:
                r32_common::forEachForm<RE::BGSSoundDescriptorForm>([&](RE::BGSSoundDescriptorForm& a_form) {
                    if (a_form.impl && (a_form.GetFormID() >> 24) == 0) {
                        run.candidates.push_back(&a_form);
                    }
                    return true;
                });
                return run.phase.to(ctx, 1);
            case 1: {
                while (run.next < run.candidates.size() && !start(run.candidates[run.next++])) {
                }
                if (run.next >= run.candidates.size() || run.next > 400) {
                    return Step::skip("no one-shot sound of 3 to 8 seconds among the first descriptors");
                }
                return run.phase.to(ctx, 2);
            }
            case 2: {
                // the engine knows the length only once the sound plays
                if (!run.isPlaying && run.sound->IsPlaying()) {
                    run.isPlaying = true;
                    run.started = Clock::now();
                }
                const std::uint64_t duration = run.isPlaying ? run.sound->GetDuration() : 0;
                if (duration == 0 && waited < 12) {
                    return Step::next();
                }
                const std::uint64_t least = run.isSeeking ? 2600 : 3000;
                const bool isFit = duration >= least && duration <= 8000 && run.sound->GetLoopType() == RE::BSSoundHandle::LOOP_TYPE::kNone;
                if (!isFit && !run.isSeeking) {
                    return run.phase.to(ctx, 1);
                }
                if (!isFit) {
                    // the descriptor may pick another of its files the second time: it is asked again for one of a fit length
                    return ++run.again < 10 && start(run.candidates[run.next - 1]) ? run.phase.to(ctx, 2) : run.tally.result(ctx);
                }
                run.duration = duration;
                if (run.isSeeking) {
                    run.sound->Seek(run.duration - 2000);
                    run.started = Clock::now();
                }
                return run.phase.to(ctx, 3);
            }
            default: {
                const float limit = static_cast<float>(run.duration) + 3000.0F;
                if (run.sound->IsPlaying() && elapsed() < limit) {
                    return Step::next();
                }
                const float took = elapsed();
                if (!run.isSeeking) {
                    // half a second covers the start and the frame that sees the end; seconds, samples or another sound's length don't fit
                    run.tally.check("BSSoundHandle::GetDuration", std::abs(took - static_cast<float>(run.duration)) < 500.0F, [&] {
                        return std::format("{} ms, but the sound played for {:.0f}", run.duration, took);
                    });
                    run.isSeeking = true;
                    if (!start(run.candidates[run.next - 1])) {
                        return Step::fail("the sound that played before gives no handle");
                    }
                    return run.phase.to(ctx, 2);
                }
                // two seconds are left: fails if the place isn't in milliseconds from the start, or nothing moved
                run.tally.check("BSSoundHandle::Seek", std::abs(took - 2000.0F) < 500.0F, [&] {
                    return std::format("moved to 2 s before the end of {} ms, the sound still played for {:.0f}", run.duration, took);
                });
                return run.tally.result(ctx);
            }
            }
        }

        REBENCH_PROBE("R38", "sound-length", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 6000,
                .description = "a one-shot sound played to its end twice, the second time from two seconds before it: the clock against GetDuration and Seek",
            },
            [](Context& ctx) -> Step {
                return length(ctx);
            });

        // ------------------------------------------------------------------------------------ where the listener faces

        struct ListenerRun
        {
            Phase phase;
            Tally tally;
            std::uint32_t turns = 0;
            float yaw = 0.0F;
            RE::NiPoint3 before;
        };

        /**
         * Turns the player a quarter and asks for the listener's front before and after: it has to turn by the same quarter, in the same
         * sense, and stay level. A direction that never moves, the up vector or a position fails.
         */
        Step listener(Context& ctx)
        {
            auto& run = ctx.state<ListenerRun>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* manager = RE::BSAudioManager::GetSingleton();
            const auto heading = [](const RE::NiPoint3& a_front) {
                return std::atan2(a_front.x, a_front.y);
            };
            constexpr float QUARTER = 1.5707963F;
            const auto apart = [](const float a_from, const float a_to) {
                return std::remainder(a_to - a_from, 4.0F * QUARTER);
            };
            if (run.phase.at == 0) {
                run.before = manager->GetListenerFront();
                run.yaw = player.data.angle.z;
                player.SetAngleOnReference(RE::NiPoint3{ player.data.angle.x, player.data.angle.y, run.yaw + QUARTER });
                return run.phase.to(ctx, 1);
            }
            if (run.phase.waited(ctx) < 60) {
                return Step::next();
            }
            if (run.phase.at == 1) {
                const auto now = manager->GetListenerFront();
                const float turned = apart(heading(run.before), heading(now));
                const float wanted = apart(run.yaw, player.data.angle.z);
                ctx.note("listener", std::format("front {:.3f} {:.3f} {:.3f}, then {:.3f} {:.3f} {:.3f}", run.before.x, run.before.y, run.before.z, now.x, now.y, now.z));
                if (std::abs(wanted) < 0.5F) {
                    // the headset turns the player in VR: there the front is held against the camera's own
                    const auto* camera = RE::PlayerCamera::GetSingleton();
                    const auto* root = camera ? camera->cameraRoot.get() : nullptr;
                    if (!root) {
                        return Step::skip("the player didn't turn");
                    }
                    const auto& along = root->world.rotate.entry[1];
                    const RE::NiPoint3 front(along[0], along[1], along[2]);
                    ctx.note("camera", std::format("{:.3f} {:.3f} {:.3f}", front.x, front.y, front.z));
                    const float off = std::remainder(heading(now) - heading(front), 4.0F * QUARTER);
                    run.tally.check("BSAudioManager::GetListenerFront", std::abs(off) < 0.1F && std::abs(now.Length() - 1.0F) < 0.01F, [&] {
                        return std::format("{:.2f} off the camera's front", off);
                    });
                    return run.phase.to(ctx, 2);
                }
                run.tally.check("BSAudioManager::GetListenerFront", std::abs(turned - wanted) < 0.2F, [&] {
                    return std::format("turned by {:.2f}, the player by {:.2f}", turned, wanted);
                });
                player.SetAngleOnReference(RE::NiPoint3{ player.data.angle.x, player.data.angle.y, run.yaw });
                return run.phase.to(ctx, 2);
            }
            return run.tally.result(ctx);
        }

        REBENCH_PROBE("R38", "sound-listener", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 200,
                .description = "the listener's front before and after the player turns by a quarter; the player is turned back",
            },
            [](Context& ctx) -> Step {
                return listener(ctx);
            });
    }
}
