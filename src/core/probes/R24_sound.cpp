// Round 24 (R24), part sound: a sound's own setters, a category's fades and pauses, the audio manager's overrides, the
// game's audio helpers and the subtitle queue. Setters reach the audio thread a moment later, so each is judged some
// frames on, through the BSGameSound, the category or the manager's map it must have changed.

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>

#include "RE/Bethesda/BSGameSound.h"
#include "RE/Bethesda/SubtitleManager.h"
#include "RE/Bethesda/TESAudio.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r24_sound
{
    namespace
    {
        using namespace d_common;

        std::shared_ptr<RE::BSSoundHandle> newSound()
        {
            return { new RE::BSSoundHandle(), [](RE::BSSoundHandle* a_handle) {
                        a_handle->Stop();
                        a_handle->Release();
                        delete a_handle;
                    } };
        }

        /**
         * The engine's object of a playing sound, from the manager's map; null once the sound is gone.
         */
        RE::BSGameSound* gameSound(const RE::BSSoundHandle& a_handle)
        {
            auto* manager = RE::BSAudioManager::GetSingleton();
            const auto found = manager->soundMap.find(a_handle.soundID);
            return found == manager->soundMap.end() ? nullptr : found->second;
        }

        /**
         * What the completion callback was given; alive for the session, as the callback may come after the probe.
         */
        struct Completion
        {
            std::atomic<std::uint32_t> calls{ 0 };
        };

        Completion& completion()
        {
            static Completion state;
            return state;
        }

        struct SoundRun
        {
            std::uint32_t phase = 0;
            std::uint64_t since = 0;
            std::shared_ptr<RE::BSSoundHandle> sound = newSound();
            std::uint32_t callsBefore = 0;
        };

        Step handle(Context& ctx)
        {
            auto& run = ctx.state<SoundRun>();
            const auto waited = ctx.frame() - run.since;
            const auto to = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            const RE::NiPoint3 end{ 11.0F, 22.0F, 33.0F };
            switch (run.phase) {
            case 0: {
                if (!RE::BSAudioManager::QInitialized()) {
                    return Step::fail("QInitialized is false in a world");
                }
                auto* manager = RE::BSAudioManager::GetSingleton();
                if (!manager->GetSoundHandle(*run.sound, RE::BGSAudio::GetSoundDescriptor("UIPipBoyHumLP"), 0.0F, 0x10) || !run.sound->Play()) {
                    return Step::fail("the looping sound doesn't play");
                }
                return to(1);
            }
            case 1:
                if (!run.sound->IsPlaying() || waited < 30) {
                    return waited < 300 ? Step::next() : Step::skip("the sound never played: the game has no audio device");
                }
                ctx.note("ready", std::format("{}, loop type {}, volume {}", run.sound->IsReady(), std::to_underlying(run.sound->GetLoopType()), run.sound->GetVolume()));
                if (run.sound->GetLoopType() == RE::BSSoundHandle::LOOP_TYPE::kNone) {
                    return Step::fail("GetLoopType says the looping sound doesn't loop");
                }
                run.sound->SetVolume(0.25F);
                run.sound->SetPriority(77);
                run.sound->SetBeamEnd(end);
                run.callsBefore = completion().calls.load();
                run.sound->SetCompletionCallback(
                    [](void* a_context, bool) {
                        static_cast<Completion*>(a_context)->calls.fetch_add(1);
                    },
                    &completion());
                return to(2);
            case 2: {
                if (waited < 30) {
                    return Step::next();
                }
                const auto* object = gameSound(*run.sound);
                if (!object) {
                    return Step::fail("the playing sound isn't in the manager's map");
                }
                const auto priority = object->priority;
                const auto volume = object->volume;
                const auto line = object->lineEnd;
                const float got = run.sound->GetVolume();
                ctx.note("object", std::format("priority {}, volume {} (GetVolume {}), beam end {} {} {}", priority, volume, got, line.x, line.y, line.z));
                if (priority != 77 || !common::fEqual(volume, 0.25F) || !common::fEqual(got, 0.25F)) {
                    return Step::fail("the priority or the volume didn't arrive in the sound");
                }
                if (!common::fEqual(line.x, end.x) || !common::fEqual(line.y, end.y) || !common::fEqual(line.z, end.z)) {
                    return Step::fail("the beam's end didn't arrive in the sound");
                }
                run.sound->FadeVolume(1.0F, 100, 0, 0);
                return to(3);
            }
            case 3: {
                if (waited < 40) {
                    return Step::next();
                }
                const float got = run.sound->GetVolume();
                ctx.note("faded", std::format("volume {}", got));
                if (std::abs(got - 1.0F) > 0.01F) {
                    return waited < 200 ? Step::next() : Step::fail("the volume isn't 1 after a fade of 100 ms with no hold time");
                }
                run.sound->Stop();
                return to(4);
            }
            default: {
                const auto calls = completion().calls.load() - run.callsBefore;
                if (calls == 0) {
                    return waited < 200 ? Step::next() : Step::fail("the completion callback never came after Stop");
                }
                ctx.note("completion", std::format("{} calls", calls));
                return calls == 1 ? Step::pass() : Step::fail("the completion callback came more than once");
            }
            }
        }

        REBENCH_PROBE("R24", "sound-handle", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1100,
                .description = "a looping sound's priority, volume, beam end and fade, read in the engine's object; its callback when it stops",
            },
            [](Context& ctx) -> Step {
                return handle(ctx);
            });

        struct CategoryRun
        {
            std::uint32_t phase = 0;
            std::uint64_t since = 0;
            // undoes what a probe that stops half way left on the category
            std::shared_ptr<std::uint32_t> undo{ new std::uint32_t(0), [](std::uint32_t* a_open) {
                                                    RE::BSISoundCategory* category = RE::BGSAudio::GetWeatherSoundCategory();
                                                    RE::BSSoundCategoryHandle handle{ category };
                                                    if (*a_open == 1) {
                                                        handle.Unpause(true, 0);
                                                    } else if (*a_open == 2) {
                                                        handle.Unmute(true, 0);
                                                    } else if (*a_open == 3) {
                                                        handle.FadeTo(true, 0, 0);
                                                    }
                                                    delete a_open;
                                                } };
        };

        Step category(Context& ctx)
        {
            auto& run = ctx.state<CategoryRun>();
            RE::BSISoundCategory* category = RE::BGSAudio::GetWeatherSoundCategory();
            if (!category) {
                return Step::skip("the sound categories aren't loaded");
            }
            RE::BSSoundCategoryHandle handle{ category };
            const auto waited = ctx.frame() - run.since;
            const auto to = [&](const std::uint32_t a_phase, const std::uint32_t a_open) {
                run.phase = a_phase;
                *run.undo = a_open;
                run.since = ctx.frame();
                return Step::next();
            };
            const auto fade = static_cast<RE::BSISoundCategoryUtils::FadeType>(0);
            switch (run.phase) {
            case 0:
                if (category->CategoryPaused() || category->CategoryMute() || category->GetCategoryAttenuation(fade) != 0) {
                    return Step::skip("something holds the weather's category paused, mute or faded");
                }
                handle.Pause(true, 0);
                return to(1, 1);
            case 1:
                if (!category->CategoryPaused()) {
                    return waited < 60 ? Step::next() : Step::fail("the category isn't paused after Pause");
                }
                handle.Unpause(true, 0);
                return to(2, 1);
            case 2:
                if (category->CategoryPaused()) {
                    return waited < 60 ? Step::next() : Step::fail("the category stays paused after Unpause");
                }
                handle.Mute(true, 0);
                return to(3, 2);
            case 3:
                if (!category->CategoryMute()) {
                    return waited < 60 ? Step::next() : Step::fail("the category isn't mute after Mute");
                }
                handle.Unmute(true, 0);
                return to(4, 2);
            case 4:
                if (category->CategoryMute()) {
                    return waited < 60 ? Step::next() : Step::fail("the category stays mute after Unmute");
                }
                handle.FadeTo(true, 300, 0);
                return to(5, 3);
            case 5:
                if (category->GetCategoryAttenuation(fade) != 300) {
                    return waited < 60 ? Step::next() : Step::fail(std::format("the category's attenuation is {} after FadeTo(300)", category->GetCategoryAttenuation(fade)));
                }
                handle.FadeTo(true, 0, 0);
                return to(6, 3);
            default:
                if (category->GetCategoryAttenuation(fade) != 0) {
                    return waited < 60 ? Step::next() : Step::fail("the category stays faded after FadeTo(0)");
                }
                *run.undo = 0;
                return Step::pass();
            }
        }

        REBENCH_PROBE("R24", "sound-category", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 400,
                .description = "the weather's category paused, muted and faded, and each undone, read through the category's own virtuals",
            },
            [](Context& ctx) -> Step {
                return category(ctx);
            });

        struct OverrideRun
        {
            std::uint32_t phase = 0;
            std::uint64_t since = 0;
        };

        Step overrides(Context& ctx)
        {
            auto& run = ctx.state<OverrideRun>();
            auto* manager = RE::BSAudioManager::GetSingleton();
            const RE::BSISoundOutputModel* model = RE::BGSAudio::GetUIOutputModel();
            if (!model) {
                return Step::skip("the UI's output model isn't loaded");
            }
            float frequency = 0.0F;
            if (run.phase == 0) {
                const auto front = manager->GetListenerFront();
                const float length = std::sqrt(front.x * front.x + front.y * front.y + front.z * front.z);
                const auto* camera = RE::PlayerCamera::GetSingleton();
                const auto& turn = camera->cameraRoot->world.rotate;
                const float along = front.x * turn.entry[0][1] + front.y * turn.entry[1][1] + front.z * turn.entry[2][1];
                ctx.note("listener", std::format("front {} {} {}, length {}, along the camera {}", front.x, front.y, front.z, length, along));
                if (std::abs(length - 1.0F) > 0.01F) {
                    return Step::fail("the listener's front isn't a direction");
                }
                if (manager->GetOPMFrequencyOverride(model, frequency) && !common::fEqual(frequency, 1.0F)) {
                    return Step::skip("something overrides the UI model's frequency");
                }
                manager->SetOPMFrequencyOverride(model, 0.5F);
                run.phase = 1;
                run.since = ctx.frame();
                return Step::next();
            }
            const bool isSet = manager->GetOPMFrequencyOverride(model, frequency);
            if (run.phase == 1) {
                // the audio thread takes it, and until then an override of 1 from an earlier run may still answer
                if (!isSet || !common::fEqual(frequency, 0.5F)) {
                    return ctx.frame() - run.since < 60 ? Step::next() : Step::fail(std::format("the override is {} after SetOPMFrequencyOverride(0.5), set {}", frequency, isSet));
                }
                manager->SetOPMFrequencyOverride(model, 1.0F);
                run.phase = 2;
                run.since = ctx.frame();
                ctx.note("override", std::format("{}", frequency));
                return Step::next();
            }
            if (isSet && !common::fEqual(frequency, 1.0F)) {
                return ctx.frame() - run.since < 60 ? Step::next() : Step::fail("the frequency override stays after it was set back to 1");
            }
            return Step::pass();
        }

        REBENCH_PROBE("R24", "sound-overrides", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 150,
                .description = "the listener's front; the UI output model's frequency overridden and set back, read through the manager's getter",
            },
            [](Context& ctx) -> Step {
                return overrides(ctx);
            });

        struct OneShotRun
        {
            std::uint32_t phase = 0;
            std::uint64_t since = 0;
            std::shared_ptr<RE::BSSoundHandle> sound = newSound();
        };

        Step helpers(Context& ctx)
        {
            auto& run = ctx.state<OneShotRun>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (run.phase == 0) {
                const bool isExterior = RE::TESAudio::QCurrentSpaceIsExterior();
                const auto reverb = RE::TESAudio::QCurrentReverbClass();
                ctx.note("space", std::format("exterior {}, reverb class {}, radio paused {}", isExterior, reverb, RE::TESAudio::QRadioCategoryPaused()));
                if (reverb > 10) {
                    return Step::fail("the reverb class isn't one of the record's");
                }
                // UIMenuOK, by its form ID: without a mod that keeps them the game has no editor names of sounds
                auto* descriptor = RE::TESForm::GetFormByID<RE::BGSSoundDescriptorForm>(0x3C751);
                if (!descriptor) {
                    return Step::skip("the menu's sound isn't in the data");
                }
                const bool here = RE::TESAudio::SoundDistanceTest(*descriptor, *player, nullptr);
                ctx.note("distance", std::format("the player's own sound {}", here));
                if (!here) {
                    return Step::fail("SoundDistanceTest refuses the player's own sound");
                }
                if (!RE::BGSAudio::PlayOneShot(*run.sound, descriptor, player->data.location, player->Get3D(), true) || !run.sound->IsValid()) {
                    return Step::fail("PlayOneShot gives no sound");
                }
                run.phase = 1;
                run.since = ctx.frame();
                return Step::next();
            }
            if (run.sound->IsPlaying()) {
                return Step::pass();
            }
            return ctx.frame() - run.since < 60 ? Step::next() : Step::skip("the one-shot sound never reported itself playing: no audio device, or it was over at once");
        }

        REBENCH_PROBE("R24", "sound-helpers", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 80,
                .description = "the acoustic space's answers, the distance test for the player, and a one-shot sound at the player",
            },
            [](Context& ctx) -> Step {
                return helpers(ctx);
            });

        struct PauseRun
        {
            std::uint32_t phase = 0;
            std::uint64_t since = 0;
            // takes the pause back when the probe ends early
            std::shared_ptr<bool> isPaused{ new bool(false), [](bool* a_paused) {
                                               if (*a_paused) {
                                                   RE::TESAudio::PauseUnpauseAllAudio(false, 0);
                                               }
                                               delete a_paused;
                                           } };
        };

        Step pauseAll(Context& ctx)
        {
            auto& run = ctx.state<PauseRun>();
            RE::BSISoundCategory* category = RE::BGSAudio::GetWeatherSoundCategory();
            if (!category) {
                return Step::skip("the sound categories aren't loaded");
            }
            const auto waited = ctx.frame() - run.since;
            if (run.phase == 0) {
                if (category->CategoryPaused()) {
                    return Step::skip("the audio is paused: the game's window isn't in front");
                }
                RE::TESAudio::PauseUnpauseAllAudio(true, 0);
                *run.isPaused = true;
                run.phase = 1;
                run.since = ctx.frame();
                return Step::next();
            }
            if (run.phase == 1) {
                if (!category->CategoryPaused()) {
                    return waited < 60 ? Step::next() : Step::fail("a category under the master isn't paused after PauseUnpauseAllAudio");
                }
                RE::TESAudio::PauseUnpauseAllAudio(false, 0);
                *run.isPaused = false;
                run.phase = 2;
                run.since = ctx.frame();
                return Step::next();
            }
            if (category->CategoryPaused()) {
                return waited < 60 ? Step::next() : Step::fail("the audio stays paused after the unpause");
            }
            return Step::pass();
        }

        REBENCH_PROBE("R24", "sound-pause-all", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 150,
                .description = "all audio paused and resumed, read through a category under the master",
            },
            [](Context& ctx) -> Step {
                return pauseAll(ctx);
            });

        struct SubtitleRun
        {
            std::uint32_t phase = 0;
            std::uint64_t since = 0;
        };

        /**
         * A line of the player's: UpdateSubtitles works out its distance, which is 0 from the player to the player.
         */
        Step subtitles(Context& ctx)
        {
            auto* manager = RE::SubtitleManager::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const SubtitlesOn shown;
            manager->ShowSubtitle(player, RE::BSFixedStringCS("RE Bench R24"), nullptr, true);
            manager->UpdateSubtitles();
            bool isFound = false;
            float distance = -1.0F;
            {
                RE::BSAutoReadLock lock{ RE::SubtitleManager::GetRWLock() };
                for (const auto& line : manager->subtitlePriorityArray) {
                    if (line.subtitleText == "RE Bench R24") {
                        isFound = true;
                        distance = line.distFromPlayer;
                    }
                }
            }
            manager->HideSubtitle(player);
            ctx.note("line", std::format("queued {}, squared distance {}", isFound, distance));
            if (!isFound) {
                return Step::skip("the queue took no line");
            }
            return distance >= 0.0F && distance < 1.0e6F ? Step::pass() : Step::fail("the line's distance to the player isn't near 0");
        }

        REBENCH_PROBE("R24", "sound-subtitles", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "a subtitle of the player's queued, one update of the queue by hand, its distance read, and the line taken away",
            },
            [](Context& ctx) -> Step {
                return subtitles(ctx);
            });

        struct FollowRun
        {
            std::uint32_t phase = 0;
            std::uint64_t since = 0;
            RE::NiPointer<RE::NiNode> first{ new RE::NiNode(0) };
            RE::NiPointer<RE::NiNode> second{ new RE::NiNode(0) };
            std::shared_ptr<RE::BSSoundHandle> sound = newSound();
            std::shared_ptr<RE::BSSoundHandle> synced = newSound();
        };

        /**
         * The object the manager's map says a sound follows; null for none.
         */
        const RE::NiAVObject* followed(const RE::BSSoundHandle& a_handle)
        {
            auto* manager = RE::BSAudioManager::GetSingleton();
            const auto found = manager->movingRefrMap.find(a_handle.soundID);
            return found == manager->movingRefrMap.end() ? nullptr : found->second.get();
        }

        /**
         * Two nodes of the probe's own, so that no sound of the game's follows either.
         */
        Step follow(Context& ctx)
        {
            auto& run = ctx.state<FollowRun>();
            auto* manager = RE::BSAudioManager::GetSingleton();
            const auto waited = ctx.frame() - run.since;
            const auto to = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            const auto orFail = [&](const char* a_message) {
                return waited < 120 ? Step::next() : Step::fail(a_message);
            };
            const RE::NiPoint3A place{ 1.0F, 2.0F, 3.0F };
            const auto override = manager->locationOverrideMap.find(run.second.get());
            const bool isOverridden = override != manager->locationOverrideMap.end();
            switch (run.phase) {
            case 0: {
                const auto* model = RE::BGSAudio::GetUIOutputModel();
                manager->RegisterObjectOutputOverride(run.second.get(), model);
                const auto output = manager->outputOverrideMap.find(run.second.get());
                const bool isSet = output != manager->outputOverrideMap.end() && output->second == model;
                manager->UnRegisterObjectOutputOverride(run.second.get());
                const bool isLeft = manager->outputOverrideMap.contains(run.second.get());
                if (!isSet || isLeft) {
                    return Step::fail(isSet ? "the output override stays after UnRegisterObjectOutputOverride" : "the output override isn't in the manager's map");
                }
                if (!manager->GetSoundHandle(*run.sound, RE::BGSAudio::GetSoundDescriptor("UIPipBoyHumLP"), 0.0F, 0x10)) {
                    return Step::fail("the looping sound can't be made");
                }
                run.sound->SetVolume(0.1F);
                run.sound->SetObjectToFollow(run.first.get());
                return run.sound->Play() ? to(1) : Step::fail("the looping sound doesn't play");
            }
            case 1:
                if (!run.sound->IsPlaying() || !gameSound(*run.sound)) {
                    return waited < 300 ? Step::next() : Step::skip("the sound never played: the game has no audio device");
                }
                if (followed(*run.sound) != run.first.get()) {
                    return orFail("the sound doesn't follow the node SetObjectToFollow gave it");
                }
                manager->FollowedObjectSwap(run.first.get(), run.second.get());
                return to(2);
            case 2:
                if (followed(*run.sound) != run.second.get()) {
                    return orFail("the sound doesn't follow the second node after FollowedObjectSwap");
                }
                manager->SetLocationOverride(run.second.get(), place);
                return to(3);
            case 3:
                if (!isOverridden) {
                    return orFail("the location override isn't in the manager's map");
                }
                if (!common::fEqual(override->second.x, place.x) || !common::fEqual(override->second.y, place.y) || !common::fEqual(override->second.z, place.z)) {
                    return Step::fail("the location override isn't the point it was given");
                }
                manager->ClearLocationOverride(run.second.get());
                return to(4);
            case 4:
                if (isOverridden) {
                    return orFail("the location override stays after ClearLocationOverride");
                }
                run.sound->SetFollowsListener(true);
                return to(5);
            case 5: {
                const auto* object = gameSound(*run.sound);
                if (!object) {
                    return Step::fail("the playing sound left the manager's map");
                }
                if ((object->outputFlags & 0x400) == 0) {
                    return orFail("the sound's flag for the listener isn't set after SetFollowsListener");
                }
                run.sound->SetFollowsListener(false);
                return to(6);
            }
            case 6: {
                const auto* object = gameSound(*run.sound);
                if (!object || (object->outputFlags & 0x400) != 0) {
                    return orFail("the sound's flag for the listener stays after SetFollowsListener(false)");
                }
                manager->GetSyncedPlaybackSoundHandle(*run.synced, *run.sound, 0x10);
                return run.synced->IsValid() ? to(7) : Step::fail("GetSyncedPlaybackSoundHandle gives an empty handle");
            }
            case 7:
                if (!gameSound(*run.synced)) {
                    return orFail("the synced sound isn't in the manager's map");
                }
                ctx.note("synced", std::format("{} families", manager->syncManager.syncFamilies.size()));
                if (manager->syncManager.syncFamilies.empty()) {
                    return orFail("the manager has no family of synced sounds");
                }
                run.synced->Stop();
                return to(8);
            case 8:
                if (waited < 10) {
                    return Step::next();
                }
                manager->StopMovingSounds(run.second.get(), 0.0F, 0);
                return to(9);
            default:
                return gameSound(*run.sound) ? orFail("the sound plays on after StopMovingSounds") : Step::pass();
            }
        }

        REBENCH_PROBE("R24", "sound-follow", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1200,
                .description = "a quiet looping sound moved from one node of the probe's own to another, its place overridden, a second sound synced to it, and both ended",
            },
            [](Context& ctx) -> Step {
                return follow(ctx);
            });

        struct MixOpen
        {
            std::uint32_t what = 0;
            const RE::BGSSoundCategorySnapshot* snapshot = nullptr;
        };

        struct MixRun
        {
            std::uint32_t phase = 0;
            std::uint64_t since = 0;
            const RE::BGSSoundCategorySnapshot* snapshot = nullptr;
            const RE::BGSSoundCategory* category = nullptr;
            float before = 0.0F;
            float wanted = 0.0F;
            float last = -1.0F;
            bool isPrimed = false;
            bool isRetried = false;
            std::uint32_t reverbBefore = 0;
            std::uint32_t attenuation = 0;
            // undoes what a probe that stops half way left: 1 the snapshot, 2 the ducking, 3 the reverb
            std::shared_ptr<MixOpen> undo{ new MixOpen(), [](MixOpen* a_open) {
                                              if (a_open->what == 1) {
                                                  RE::TESAudio::RemoveCategorySnapshot(a_open->snapshot);
                                              } else if (a_open->what == 2) {
                                                  // the reason the game itself never adds or takes back by the clock, as it does kHolotapeScene
                                                  RE::TESAudio::AddRemoveCategoryDucking(RE::TESAudio::CategoryDuckingType::kHolotapeProgram, false);
                                              } else if (a_open->what == 3) {
                                                  RE::TESAudio::ClearReverbOverride();
                                              }
                                              delete a_open;
                                          } };
        };

        /**
         * The attenuation of every sound category added up; a ducking raises it.
         */
        std::uint32_t attenuationSum()
        {
            std::uint32_t sum = 0;
            for (const auto* category : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSSoundCategory>()) {
                for (const auto part : category->attenuation) {
                    sum += part;
                }
            }
            return sum;
        }

        Step mix(Context& ctx)
        {
            auto& run = ctx.state<MixRun>();
            auto* data = RE::TESDataHandler::GetSingleton();
            const auto waited = ctx.frame() - run.since;
            const auto to = [&](const std::uint32_t a_phase, const std::uint32_t a_open) {
                run.phase = a_phase;
                run.undo->what = a_open;
                run.since = ctx.frame();
                return Step::next();
            };
            switch (run.phase) {
            case 0: {
                // the highest priority wins, so only that snapshot is sure to take effect
                for (const auto* snapshot : data->GetFormArray<RE::BGSSoundCategorySnapshot>()) {
                    if (run.snapshot && snapshot->priority <= run.snapshot->priority) {
                        continue;
                    }
                    for (const auto& [category, factor] : snapshot->categoryMult) {
                        if (category && std::abs(factor - category->snapshotMult) > 0.05F) {
                            run.snapshot = snapshot;
                            run.category = category;
                            run.before = category->snapshotMult;
                            run.wanted = factor;
                        }
                    }
                }
                if (!run.snapshot) {
                    return Step::skip("no snapshot in the data would change a category");
                }
                ctx.note("snapshot", std::format("{:08X}: category {:08X} from {} to {}", run.snapshot->GetFormID(), run.category->GetFormID(), run.before, run.wanted));
                run.undo->snapshot = run.snapshot;
                RE::TESAudio::PushCategorySnapshot(run.snapshot, 0.0F);
                return to(1, 1);
            }
            case 1:
                if (std::abs(run.category->snapshotMult - run.wanted) > 0.01F) {
                    return waited < 900 ? Step::next() : Step::fail("the category never got the snapshot's volume");
                }
                RE::TESAudio::RemoveCategorySnapshot(run.snapshot);
                return to(run.isPrimed ? 2 : 5, 0);
            case 5: {
                // the first removal of a session brings the data's default snapshot in, whose volumes no category had yet
                const float now = run.category->snapshotMult;
                if (!common::fEqual(now, run.last)) {
                    run.last = now;
                    run.since = ctx.frame();
                }
                if (waited < 200) {
                    return Step::next();
                }
                ctx.note("without a snapshot", std::format("{} at first, {} after the first removal", run.before, now));
                run.before = now;
                run.isPrimed = true;
                if (std::abs(now - run.wanted) < 0.05F) {
                    // the default has this category as the snapshot does: choose again among what differs from it
                    if (run.isRetried) {
                        return Step::skip("no snapshot differs from the default one");
                    }
                    run.isRetried = true;
                    run.isPrimed = false;
                    run.snapshot = nullptr;
                    return to(0, 0);
                }
                RE::TESAudio::PushCategorySnapshot(run.snapshot, 0.0F);
                return to(1, 1);
            }
            case 2:
                if (std::abs(run.category->snapshotMult - run.before) > 0.01F) {
                    return waited < 900 ? Step::next() : Step::fail("the category keeps the snapshot's volume after RemoveCategorySnapshot");
                }
                run.attenuation = attenuationSum();
                RE::TESAudio::AddRemoveCategoryDucking(RE::TESAudio::CategoryDuckingType::kHolotapeProgram, true);
                return to(3, 2);
            case 3:
                if (attenuationSum() <= run.attenuation) {
                    return waited < 300 ? Step::next() : Step::fail("no category is turned down after AddRemoveCategoryDucking");
                }
                RE::TESAudio::AddRemoveCategoryDucking(RE::TESAudio::CategoryDuckingType::kHolotapeProgram, false);
                return to(4, 0);
            case 4: {
                if (attenuationSum() > run.attenuation) {
                    return waited < 900 ? Step::next() : Step::fail("the categories stay turned down after the ducking's reason was removed");
                }
                run.reverbBefore = RE::TESAudio::QCurrentReverbClass();
                for (auto* reverb : data->GetFormArray<RE::BGSReverbParameters>()) {
                    if (reverb->reverbClass != run.reverbBefore) {
                        RE::TESAudio::SetReverbOverride(reverb);
                        run.undo->what = 3;
                        const auto got = RE::TESAudio::QCurrentReverbClass();
                        RE::TESAudio::ClearReverbOverride();
                        run.undo->what = 0;
                        const auto after = RE::TESAudio::QCurrentReverbClass();
                        ctx.note("reverb", std::format("class {}, override's {} (got {}), after {}", run.reverbBefore, reverb->reverbClass, got, after));
                        return got == reverb->reverbClass && after == run.reverbBefore ? Step::pass()
                                                                                       : Step::fail("the reverb class isn't the override's, or not the first one's afterwards");
                    }
                }
                return Step::fail("every reverb in the data has the class in effect");
            }
            default:
                return Step::fail("no such phase");
            }
        }

        REBENCH_PROBE("R24", "sound-mix", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5000,
                .description =
                    "a category snapshot pushed and removed, a ducking reason added and removed, and the reverb overridden and given back; each read in the data's own records",
            },
            [](Context& ctx) -> Step {
                return mix(ctx);
            });
    }
}
