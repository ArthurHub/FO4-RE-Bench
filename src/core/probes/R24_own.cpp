// Round 24 (R24), what the other probes left: a sound's effect chain and reverb, the audio cache, the speed of slow
// time's sounds, a subtitle's distance, a text field, a book read and turned, an examined weapon, the Pip-Boy's rows, a
// workshop's switch, and Plugins.txt written anew.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "RE/Bethesda/BSGameSound.h"
#include "RE/Bethesda/BSSystemFile.h"
#include "RE/Bethesda/InventoryUserUIUtils.h"
#include "RE/Bethesda/PipboyDataManager.h"
#include "RE/Bethesda/SubtitleManager.h"
#include "RE/Bethesda/TESAudio.h"

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r24_own
{
    namespace
    {
        using namespace d_common;
        namespace game = f4cf::game;

        /**
         * Which part of a probe runs, and since which frame.
         */
        struct Phase
        {
            std::uint32_t at = 0;
            std::uint64_t since = 0;

            Step to(const Context& ctx, const std::uint32_t a_phase)
            {
                at = a_phase;
                since = ctx.frame();
                return Step::next();
            }
        };

        std::uintptr_t address(const REL::RelocationID& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        // ------------------------------------------------------------------------------- a sound's chain and reverb

        struct ChainRun
        {
            Phase phase;
            std::shared_ptr<RE::BSSoundHandle> sound{ new RE::BSSoundHandle(), [](RE::BSSoundHandle* a_handle) {
                                                         a_handle->Stop();
                                                         a_handle->Release();
                                                         delete a_handle;
                                                     } };
            const RE::BSIAudioEffectChain* chain = nullptr;
        };

        Step chain(Context& ctx)
        {
            auto& run = ctx.state<ChainRun>();
            auto* manager = RE::BSAudioManager::GetSingleton();
            const auto waited = ctx.frame() - run.phase.since;
            const auto found = manager->soundMap.find(run.sound->soundID);
            const auto* object = found == manager->soundMap.end() ? nullptr : found->second;
            const auto orFail = [&](const char* a_message) {
                return waited < 120 ? Step::next() : Step::fail(a_message);
            };
            switch (run.phase.at) {
            case 0: {
                for (const auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSAudioEffectChain>()) {
                    if (form->effects.size() > 0) {
                        run.chain = form;
                        break;
                    }
                }
                if (!run.chain) {
                    return Step::skip("the data has no effect chain");
                }
                if (!manager->GetSoundHandle(*run.sound, RE::BGSAudio::GetSoundDescriptor("UIPipBoyHumLP"), 0.0F, 0x10)) {
                    return Step::fail("the looping sound can't be made");
                }
                run.sound->SetVolume(0.1F);
                return run.sound->Play() ? run.phase.to(ctx, 1) : Step::fail("the looping sound doesn't play");
            }
            case 1:
                if (!run.sound->IsPlaying() || !object) {
                    return waited < 300 ? Step::next() : Step::skip("the sound never played: the game has no audio device");
                }
                ctx.note("before", std::format("chain {}, reverb {}", object->effectChain != nullptr, object->reverbIndex));
                run.sound->SetEffectChain(run.chain);
                run.sound->SetReverbIndex(1);
                return run.phase.to(ctx, 2);
            case 2:
                if (!object || object->effectChain != run.chain || object->reverbIndex != 1) {
                    return orFail("the effect chain or the reverb didn't arrive in the sound");
                }
                run.sound->SetEffectChain(nullptr);
                run.sound->SetReverbIndex(0);
                return run.phase.to(ctx, 3);
            default:
                if (!object || object->effectChain || object->reverbIndex != 0) {
                    return orFail("the effect chain or the reverb stays after it was taken back");
                }
                return Step::pass();
            }
        }

        REBENCH_PROBE("R24", "own-sound-chain", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 700,
                .description = "a quiet looping sound given an effect chain of the data and another reverb, read in the engine's object, and both taken back",
            },
            [](Context& ctx) -> Step {
                return chain(ctx);
            });

        // ----------------------------------------------------------------------------------------- a shot's sounds

        struct ShotRun
        {
            Phase phase;
            const RE::BGSSoundKeywordMapping* mapping = nullptr;
            // the shot's two handles, and one the probe makes from the same record
            std::shared_ptr<std::array<RE::BSSoundHandle, 3>> sounds{ new std::array<RE::BSSoundHandle, 3>(), [](std::array<RE::BSSoundHandle, 3>* a_sounds) {
                                                                         for (auto& sound : *a_sounds) {
                                                                             sound.Stop();
                                                                             sound.Release();
                                                                         }
                                                                         delete a_sounds;
                                                                     } };
            std::uint32_t firstID = 0;
        };

        /**
         * A shot's sounds played at the player from a mapping record: the first handle's sound has the category and output model of
         * one made from the record's descriptor, follows the player's 3D, and a second shot replaces it.
         */
        Step shot(Context& ctx)
        {
            auto& run = ctx.state<ShotRun>();
            auto& [attack, tail, own] = *run.sounds;
            auto* manager = RE::BSAudioManager::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* object = player->Get3D();
            const auto waited = ctx.frame() - run.phase.since;
            if (!object) {
                return Step::skip("the player has no 3D");
            }
            if (run.phase.at == 0) {
                for (const auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSSoundKeywordMapping>()) {
                    if (form->descriptor) {
                        run.mapping = form;
                        break;
                    }
                }
                if (!run.mapping) {
                    return Step::skip("the data has no sound mapping with a sound");
                }
                if (!manager->GetSoundHandle(own, run.mapping->descriptor, 0.0F, 0x10)) {
                    return Step::fail("the record's own sound can't be made");
                }
                RE::TESAudio::PlayWeaponFireSounds(const_cast<RE::BGSSoundKeywordMapping&>(*run.mapping), *object, attack, tail);
                run.firstID = attack.soundID;
                ctx.note("the shot", std::format("mapping {:08X}, sounds {:X} and {:X}", run.mapping->GetFormID(), attack.soundID, tail.soundID));
                return attack.IsValid() ? run.phase.to(ctx, 1) : Step::fail("the shot left its handle without a sound");
            }
            if (run.phase.at == 1) {
                const auto find = [&](const RE::BSSoundHandle& a_handle) -> const RE::BSGameSound* {
                    const auto found = manager->soundMap.find(a_handle.soundID);
                    return found == manager->soundMap.end() ? nullptr : found->second;
                };
                const auto* played = find(attack);
                const auto* made = find(own);
                if (!played || !made) {
                    return waited < 120 ? Step::next()
                                        : Step::fail(std::format("the audio thread holds the shot's sound {}, the record's own {}", played != nullptr, made != nullptr));
                }
                const auto follows = manager->movingRefrMap.find(attack.soundID);
                const auto* followed = follows == manager->movingRefrMap.end() ? nullptr : follows->second.get();
                if (followed != object && waited < 120) {
                    return Step::next();
                }
                // the attenuation varies from sound to sound of one record, and isn't compared
                ctx.note("the shot's sound",
                    std::format("follows the player's 3D {}, attenuation {} / {}", followed == object, played->staticAttenuation, made->staticAttenuation));
                if (played->category != made->category || played->outputModel != made->outputModel) {
                    return Step::fail("the shot's sound isn't the mapping's");
                }
                if (followed != object) {
                    return Step::fail("the shot's sound doesn't follow the object it was given");
                }
                RE::TESAudio::PlayWeaponFireSounds(const_cast<RE::BGSSoundKeywordMapping&>(*run.mapping), *object, attack, tail);
                return attack.IsValid() && attack.soundID != run.firstID ? Step::pass() : Step::fail("a second shot didn't replace the first one's sound");
            }
            return Step::fail("no such phase");
        }

        REBENCH_PROBE("R24", "own-shot-sounds", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 200,
                .description = "a shot's sounds from a mapping record played at the player: the first one against a sound made from the record, and a second shot in its place",
            },
            [](Context& ctx) -> Step {
                return shot(ctx);
            });

        // -------------------------------------------------------------------------------------------- the audio cache

        struct CacheRun
        {
            Phase phase;
            // by editor ID, in its order
            std::vector<std::pair<std::string, const RE::BGSSoundDescriptorForm*>> sounds;
            std::size_t next = 0;
            std::uint32_t before = 0;
            // the two ways in: by descriptor, then by editor ID
            std::uint32_t way = 0;
            // the game runs with the cache off: switched on for the probe, and off (which empties it) however it ends
            std::shared_ptr<void> cacheOff;
        };

        /**
         * Runs a_call with the I/O streamer's on switch (+275) down: while it is up, as it is from the game's start, the audio
         * manager caches nothing. Reads that begin meanwhile go around the streamer.
         */
        void withoutStreamer(const std::function<void()>& a_call)
        {
            auto& isOn = *reinterpret_cast<bool*>(reinterpret_cast<std::uintptr_t>(RE::BSSystemFileStreamer::Streamer::GetSingleton()) + 0x275);
            const bool before = isOn;
            isOn = false;
            a_call();
            isOn = before;
        }

        /**
         * The data handler's sound descriptors with their editor IDs, in the IDs' order. The names come from the editor ID
         * map, whose pointers are only compared, never followed: it keeps the key of a form made at run time after the form
         * is freed. Its entries that read as a descriptor and aren't one of the data handler's are noted.
         */
        std::vector<std::pair<std::string, const RE::BGSSoundDescriptorForm*>> namedDescriptors(Context& ctx)
        {
            std::unordered_set<const RE::TESForm*> live;
            std::uint32_t wrong = 0;
            for (const auto* sound : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSSoundDescriptorForm>()) {
                if (className(sound) == "BGSSoundDescriptorForm") {
                    live.insert(sound);
                } else {
                    ++wrong;
                }
            }
            std::vector<std::pair<std::string, const RE::BGSSoundDescriptorForm*>> sounds;
            std::uint32_t strays = 0;
            std::string firstStray = "none";
            {
                const auto& [map, lock] = RE::TESForm::GetAllFormsByEditorID();
                const RE::BSAutoReadLock held{ lock };
                for (const auto& [id, form] : *map) {
                    if (live.contains(form)) {
                        sounds.emplace_back(id.c_str(), static_cast<const RE::BGSSoundDescriptorForm*>(form));
                        continue;
                    }
                    const auto type = REL::guarded_read<std::uint8_t>(reinterpret_cast<std::uintptr_t>(form) + offsetof(RE::TESForm, formType));
                    if (type == static_cast<std::uint8_t>(RE::ENUM_FORM_ID::kSNDR) && strays++ == 0) {
                        firstStray = std::format("{}, a {}", id.c_str(), className(form));
                    }
                }
            }
            std::ranges::sort(sounds);
            ctx.note("descriptors",
                std::format("{} live, {} of another class; {} named; {} other map entries read as one, the first: {}", live.size(), wrong, sounds.size(), strays, firstStray));
            if (sounds.empty()) {
                // the game keeps no editor names of sounds: a mod does. The menus' sounds, which it plays by name
                static constexpr std::array<std::pair<const char*, std::uint32_t>, 7> MENU_SOUNDS{ { { "UIMenuOK", 0x3C751 },
                    { "UIMenuCancel", 0x3C752 },
                    { "UIMenuPrevNext", 0x3C753 },
                    { "UIMenuFocus", 0x3C759 },
                    { "UIMenuInactive", 0x57F93 },
                    { "UIMenuPopUpGeneric", 0x1926A0 },
                    { "UIMenuQuantity", 0x249BEA } } };
                for (const auto& [name, id] : MENU_SOUNDS) {
                    if (const auto* sound = RE::TESForm::GetFormByID<RE::BGSSoundDescriptorForm>(id)) {
                        sounds.emplace_back(name, sound);
                    }
                }
            }
            return sounds;
        }

        /**
         * Writes a sound to the log before the engine gets it, so that a crash in the call names it.
         */
        void announceSound(const char* a_call, const std::pair<std::string, const RE::BGSSoundDescriptorForm*>& a_sound)
        {
            logger::info("own-sound-cache: {} with {} ({:08X})", a_call, a_sound.first, a_sound.second->GetFormID());
        }

        /**
         * Sounds of the data put into the cache one after another until its size grows, first by descriptor, then by
         * editor ID; one that is cached already or too long for the cache leaves the size alone. Emptied at the end.
         */
        Step cache(Context& ctx)
        {
            auto& run = ctx.state<CacheRun>();
            auto* manager = RE::BSAudioManager::GetSingleton();
            if (ctx.step() == 0) {
                run.sounds = namedDescriptors(ctx);
                ctx.note("cache",
                    std::format("{} of {} bytes, a sound at most {}; {} descriptors",
                        manager->currentCacheSize,
                        manager->maxAudioCacheSize,
                        manager->maxSizeForCachedSound,
                        run.sounds.size()));
                return run.sounds.empty() ? Step::fail("no sound descriptor with an editor ID") : Step::next();
            }
            if (ctx.step() == 1) {
                // as the game runs: the streamer is on, and a precache leaves no trace
                announceSound("PrecacheDescriptor", run.sounds.front());
                manager->PrecacheDescriptor(*run.sounds.front().second, 0.0F, 0x10);
                run.before = manager->currentCacheSize;
                const bool isOn = manager->stateFlags.any(RE::BSAudioManager::State::kCacheEnabled);
                ctx.note("the game's cache", isOn ? "on" : "off");
                manager->SetCacheEnabled(true);
                run.cacheOff = std::shared_ptr<void>(nullptr, [isOn](void*) {
                    RE::BSAudioManager::GetSingleton()->SetCacheEnabled(isOn);
                });
                return Step::next();
            }
            if (run.phase.at == 1) {
                if (manager->currentCacheSize != run.before) {
                    ctx.note(run.way == 0 ? "PrecacheDescriptor" : "Precache",
                        std::format("{}: {} -> {} bytes after {} frames, sound {}",
                            run.sounds[run.next - 1].first,
                            run.before,
                            manager->currentCacheSize,
                            ctx.frame() - run.phase.since,
                            run.next));
                    if (++run.way == 2) {
                        manager->ClearCache();
                        ctx.note("emptied", std::format("{} bytes", manager->currentCacheSize));
                        return manager->currentCacheSize == 0 ? Step::pass() : Step::fail("ClearCache left bytes in the cache");
                    }
                } else if (ctx.frame() - run.phase.since < 15) {
                    return Step::next();
                }
            }
            if (run.next == run.sounds.size() || run.next > 150) {
                return Step::fail(run.way == 0 ? "PrecacheDescriptor left the cache's size alone" : "Precache left the cache's size alone");
            }
            announceSound(run.way == 0 ? "PrecacheDescriptor" : "Precache", run.sounds[run.next]);
            const auto& [name, form] = run.sounds[run.next++];
            run.before = manager->currentCacheSize;
            withoutStreamer([&, sound = form, id = name.c_str()] {
                if (run.way == 0) {
                    manager->PrecacheDescriptor(*sound, 0.0F, 0x10);
                } else {
                    manager->Precache(id, 0.0F, 0x10);
                }
            });
            return run.phase.to(ctx, 1);
        }

        REBENCH_PROBE("R24", "own-sound-cache", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 3000,
                .description = "sounds of the data loaded into the audio cache, by descriptor and by editor ID, until the cache's size grows for each way: each call with the I/O "
                               "streamer's switch down",
            },
            [](Context& ctx) -> Step {
                return cache(ctx);
            });

        // ----------------------------------------------------------------------------------------- slow time's sounds

        /**
         * Slow time set and ended within one frame, with the update called by hand after each: the engine's own calls once
         * a frame don't come between.
         */
        Step slowTime(Context& ctx)
        {
            const auto* master = RE::BGSAudio::GetMasterSoundCategory();
            auto* timer = RE::BSTimer::GetSingleton();
            if (!master) {
                return Step::skip("the sound categories aren't loaded");
            }
            if (!common::fEqual(RE::BSTimer::QGlobalTimeMultiplier(), 1.0F)) {
                return Step::skip("time isn't at its plain speed");
            }
            RE::TESAudio::UpdateTimeSensitiveAudio();
            const float plain = master->frequencyMult;
            timer->SetGlobalTimeMultiplier(0.5F, true);
            RE::TESAudio::UpdateTimeSensitiveAudio();
            const float slow = master->frequencyMult;
            timer->SetGlobalTimeMultiplier(1.0F, true);
            RE::TESAudio::UpdateTimeSensitiveAudio();
            const float after = master->frequencyMult;
            ctx.note("the master category's speed", std::format("{} / {} at half time / {}", plain, slow, after));
            if (slow >= plain) {
                return Step::fail("the master category doesn't slow down with time");
            }
            return common::fEqual(plain, after) ? Step::pass() : Step::fail("the master category's speed isn't back after slow time");
        }

        REBENCH_PROBE("R24", "own-slow-time", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "time slowed to half and back in one frame: the master sound category's speed follows UpdateTimeSensitiveAudio",
            },
            [](Context& ctx) -> Step {
                return slowTime(ctx);
            });

        // --------------------------------------------------------------------------------- a subtitle and a text field

        Step subtitleDistance(Context& ctx)
        {
            constexpr const char* TEXT = "RE Bench R24 distance";
            const SubtitlesOn shown;
            auto* manager = RE::SubtitleManager::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto line = [&]() -> std::optional<float> {
                const RE::BSAutoReadLock lock{ RE::SubtitleManager::GetRWLock() };
                for (const auto& each : manager->subtitlePriorityArray) {
                    if (each.subtitleText == TEXT) {
                        return each.distFromPlayer;
                    }
                }
                return std::nullopt;
            };
            manager->ShowSubtitle(player, RE::BSFixedStringCS(TEXT), nullptr, true);
            const auto before = line();
            {
                const RE::BSAutoWriteLock lock{ RE::SubtitleManager::GetRWLock() };
                for (auto& each : manager->subtitlePriorityArray) {
                    if (each.subtitleText == TEXT) {
                        each.distFromPlayer = 1.0e8F;
                    }
                }
            }
            manager->ApplyDistanceCheck();
            const auto after = line();
            manager->HideSubtitle(player);
            ctx.note("distance", std::format("{} -> 1e8 -> {}", before.value_or(-1.0F), after.value_or(-1.0F)));
            if (!before) {
                return Step::skip("the queue took no line");
            }
            return after && *after >= 0.0F && *after < 1.0e6F ? Step::pass() : Step::fail("ApplyDistanceCheck didn't work out the player's own distance");
        }

        REBENCH_PROBE("R24", "own-subtitle-distance", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "a line of the player's with a wrong distance, worked out again by ApplyDistanceCheck, then taken away",
            },
            [](Context& ctx) -> Step {
                return subtitleDistance(ctx);
            });

        /**
         * A text field of an open menu's movie, shown nowhere.
         */
        Step textField(Context& ctx)
        {
            auto* movie = anyMovie();
            if (!movie) {
                return Step::skip("no open menu has a movie");
            }
            RE::Scaleform::GFx::Value field;
            const auto makeField = [&] {
                field = RE::Scaleform::GFx::Value();
                movie->asMovieRoot->CreateObject(&field, "flash.text.TextField");
                return field.IsObject();
            };
            if (!makeField()) {
                return Step::skip("the movie makes no text field");
            }
            const auto text = [&] {
                RE::Scaleform::GFx::Value value;
                return field.GetMember("text", &value) && value.IsString() ? std::string(value.GetString()) : std::string("no text");
            };
            RE::UIUtils::SetText(field, "RE Bench r24", false, true);
            const auto capitals = text();
            RE::UIUtils::SetText(field, "<b>RE</b> Bench", true, false);
            const auto html = text();
            // a field that has shown HTML goes on reading its text as HTML
            makeField();
            RE::UIUtils::SetText(field, "<b>RE</b> Bench", false, false);
            const auto plain = text();
            ctx.note("text", std::format("'{}', as HTML '{}', plain '{}'", capitals, html, plain));
            return capitals == "RE BENCH R24" && html.starts_with("RE Bench") && plain == "<b>RE</b> Bench" ? Step::pass()
                                                                                                            : Step::fail("a text field doesn't show what SetText gave it");
        }

        REBENCH_PROBE("R24", "own-text-field", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "a text field made in an open menu's movie: its text in capitals, as HTML and plain",
            },
            [](Context& ctx) -> Step {
                return textField(ctx);
            });

        // ----------------------------------------------------------------------------------------------------- a book

        re::WatchSpec bookTextSpec()
        {
            return { .binding = "BookMenu::SetBookText",
                .function = address(REL::RelocationID(347676, 2248512)),
                .prologues = { "488BC4534156", "488BC4534156", "488BC4534156", "488BC4534156" } };
        }

        /**
         * The byte SetBookText sets once the movie has the text.
         */
        bool& hasText(RE::BookMenu& a_menu)
        {
            return REL::RelocateMember<bool>(&a_menu, 0x12C, 0x124);
        }

        re::WatchSpec notifySpec()
        {
            return { .binding = "IAnimationGraphManagerHolder::NotifyAnimationGraph",
                .function = address(REL::RelocationID(1379025, 2214561)),
                .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        /**
         * The last event sent to the book menu's own animation graph; empty for none.
         */
        std::string lastEvent(RE::BookMenu& a_menu)
        {
            const auto holder = reinterpret_cast<std::uintptr_t>(static_cast<RE::IAnimationGraphManagerHolder*>(&a_menu));
            std::string event;
            for (const auto& call : re::installWatch(notifySpec()).recent()) {
                if (call.args[0] == holder && call.args[1]) {
                    event = reinterpret_cast<const RE::BSFixedString*>(call.args[1])->c_str();
                }
            }
            return event;
        }

        struct BookRun
        {
            Phase phase;
            std::uint32_t callsBefore = 0;
        };

        /**
         * PerkMagPicketFences05: its record teaches nothing, and its model is a magazine, whose graph turns pages (a note's has none).
         */
        constexpr RE::TESFormID MAGAZINE = 0x185CEE;

        Step book(Context& ctx)
        {
            auto& run = ctx.state<BookRun>();
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui->GetMenuOpen<RE::BookMenu>() ? ui->GetMenu<RE::BookMenu>() : nullptr;
            const auto waited = ctx.frame() - run.phase.since;
            const auto& watch = re::installWatch(bookTextSpec());
            const auto finish = [&](Step a_step) {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                return a_step;
            };
            const auto isFlipping = [&] {
                bool value = false;
                return menu && static_cast<const RE::IAnimationGraphManagerHolder*>(menu.get())->GetGraphVariableImplBool("bPageFlipping", value) && value;
            };
            switch (run.phase.at) {
            case 0: {
                if (menu) {
                    return Step::skip("the book menu is open already");
                }
                auto* form = RE::TESForm::GetFormByID<RE::TESObjectBOOK>(MAGAZINE);
                if (!form || (form->data.flags & 0x15) != 0) {
                    return Step::skip("the data has no magazine that only shows its text");
                }
                run.callsBefore = watch.calls();
                if (const auto& notify = re::installWatch(notifySpec()); !notify.written()) {
                    return Step::skip("no hook: " + notify.failure());
                }
                bool isTaught = true;
                const bool isRead = RE::PipboyInventoryMenu::ReadItem(form, 0, 0, isTaught);
                ctx.note("ReadItem", std::format("{}, taught {}", isRead, isTaught));
                return isRead && !isTaught ? run.phase.to(ctx, 1) : Step::fail("ReadItem doesn't read a book that only shows its text");
            }
            case 1:
                if (!menu || waited < 90) {
                    return waited < 500 ? Step::next() : finish(Step::fail("ReadItem opened no book menu"));
                }
                ctx.note("engine's own SetBookText", watch.written() ? std::format("{} calls", watch.calls() - run.callsBefore) : "no hook: " + watch.failure());
                if (watch.written() && (watch.calls() == run.callsBefore || watch.recent().back().args[0] != reinterpret_cast<std::uintptr_t>(menu.get()))) {
                    return finish(Step::fail("the opening menu didn't call SetBookText on itself"));
                }
                hasText(*menu) = false;
                menu->SetBookText();
                if (!hasText(*menu)) {
                    return finish(Step::fail("SetBookText doesn't say the movie has the text"));
                }
                return run.phase.to(ctx, 2);
            case 2:
                if (waited < 30 || isFlipping()) {
                    return waited < 300 ? Step::next() : finish(Step::fail("a page turns by itself"));
                }
                return run.phase.to(ctx, 3);
            case 3:
            case 4: {
                // the movie turns the page, and only then its graph gets the event; none while the page still turns
                const bool isForward = run.phase.at == 3;
                if (waited % 10 == 0 && !isFlipping()) {
                    menu->AnimatePageFlip(isForward);
                    if (const auto sent = lastEvent(*menu); sent == (isForward ? "PageForward" : "PageBack")) {
                        ctx.note(isForward ? "forward" : "back", std::format("{} sent after {} frames, the graph turns the page {}", sent, waited, isFlipping()));
                        if (isForward) {
                            return run.phase.to(ctx, 4);
                        }
                        RE::UIMessageQueue::GetSingleton()->AddMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                        return run.phase.to(ctx, 5);
                    }
                }
                return waited < 400 ? Step::next() : finish(Step::fail(std::format("AnimatePageFlip({}) sends the menu's graph no event", isForward)));
            }
            default:
                if (!menu) {
                    return Step::pass();
                }
                return waited < 400 ? Step::next() : Step::fail("the book menu didn't close");
            }
        }

        REBENCH_PROBE("R24", "own-book", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 2300,
                .description = "a book read as from the Pip-Boy: its text handed to the movie, its magazine's page turned forward and back, each an event of the menu's graph, the "
                               "menu closed",
            },
            [](Context& ctx) -> Step {
                return book(ctx);
            });

        // ------------------------------------------------------------------------------------------ an examined weapon

        re::WatchSpec addTargetSpec()
        {
            return { .binding = "VatsEffectControl::AddTarget",
                .function = address(REL::RelocationID(126855, 2194806)),
                .prologues = { "40534883EC30", "41564883EC30", "41564883EC30", "40534883EC30" } };
        }

        /**
         * The Pip-Boy data's handle of a weapon of the player's; 0 for none.
         */
        std::uint32_t weaponHandle()
        {
            const auto* data = RE::PipboyDataManager::GetSingleton();
            if (!data) {
                return 0;
            }
            for (const auto* row : data->inventoryData.sortedItems) {
                const auto* handle = row ? row->GetMember<RE::PipboyPrimitiveValue<std::uint32_t>>("HandleID") : nullptr;
                const auto* type = row ? row->GetMember<RE::PipboyPrimitiveValue<std::uint32_t>>("filterFlag") : nullptr;
                if (handle && type && (type->value & 2) != 0) {
                    return handle->value;
                }
            }
            return 0;
        }

        /**
         * The getters against the model's own object, then moved, put back and stored; what is wrong, or nothing.
         */
        std::string checkModel(Context& ctx, RE::Inventory3DManager& a_models)
        {
            const auto* model = a_models.loadedModels.back().model.get();
            const auto translate = a_models.GetModelTranslate();
            const auto rotation = a_models.GetModelRotation();
            const float scale = a_models.GetModelScale();
            ctx.note("model", std::format("at {} {} {}, scale {}", translate.x, translate.y, translate.z, scale));
            if (!common::fEqual(translate.x, model->world.translate.x) || !common::fEqual(translate.y, model->world.translate.y) || !common::fEqual(scale, model->local.scale) ||
                !common::fEqual(rotation.entry[1][0], model->world.rotate.entry[1][0])) {
                return "the model's place, turn or scale isn't its object's";
            }
            const float y = model->local.translate.y;
            a_models.Zoom(2.0F);
            const float moved = model->local.translate.y;
            a_models.Zoom(-2.0F);
            ctx.note("zoom", std::format("{} -> {} -> {}", y, moved, model->local.translate.y));
            if (std::abs(moved - y - 2.0F * scale) > 0.01F || std::abs(model->local.translate.y - y) > 0.01F) {
                return "Zoom didn't move the model by the distance times its scale, and back";
            }
            a_models.StoreModelPosition();
            const auto& kept = a_models.storedPostion;
            ctx.note("stored place", std::format("{} {} {}", kept.x, kept.y, kept.z));
            if (!common::fEqual(kept.x, model->local.translate.x) || !common::fEqual(kept.y, model->local.translate.y)) {
                return "StoreModelPosition didn't keep the model's place";
            }
            a_models.storedXRotation = 100.0F;
            a_models.StoreModelXRotation();
            ctx.note("stored turn", std::format("{}", a_models.storedXRotation));
            return common::fEqual(a_models.storedXRotation, 100.0F) ? "StoreModelXRotation kept nothing" : "";
        }

        struct ExamineRun
        {
            Phase phase;
        };

        Step examine(Context& ctx)
        {
            auto& run = ctx.state<ExamineRun>();
            auto* ui = RE::UI::GetSingleton();
            const auto menu = ui->GetMenuOpen<RE::ExamineMenu>() ? ui->GetMenu<RE::ExamineMenu>() : nullptr;
            const auto waited = ctx.frame() - run.phase.since;
            const auto close = [] {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::ExamineMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            };
            const auto finish = [&](Step a_step) {
                close();
                return a_step;
            };
            const auto& watch = re::installWatch(addTargetSpec());
            switch (run.phase.at) {
            case 0: {
                if (menu || ui->GetMenuOpen<RE::PipboyMenu>()) {
                    return Step::skip("the examine menu or the Pip-Boy is open already");
                }
                RE::InventoryInterface::Handle item;
                item.id = weaponHandle();
                if (!item.id) {
                    return Step::skip("the Pip-Boy's data lists no weapon of the player's");
                }
                RE::ExamineMenu::ShowInspectMenu(RE::ObjectRefHandle(RE::PlayerCharacter::GetSingleton()), item, 0, true, true, true);
                return run.phase.to(ctx, 1);
            }
            case 1: {
                const bool isLoaded =
                    menu && !menu->inv3DModelManager.loadedModels.empty() && menu->inv3DModelManager.loadedModels.back().model && menu->inv3DModelManager.GetModelAvailable();
                if (!isLoaded || waited < 60) {
                    return waited < 500 ? Step::next() : finish(Step::fail(menu ? "the examine menu loaded no model" : "the examine menu didn't open"));
                }
                auto& models = menu->inv3DModelManager;
                if (const auto wrong = checkModel(ctx, models); !wrong.empty()) {
                    return finish(Step::fail(wrong));
                }
                const auto part = models.hightlightedPart;
                const auto calls = watch.calls();
                models.HighlightPart(3);
                const auto marked = models.hightlightedPart;
                const auto seen = watch.calls() - calls;
                models.HighlightPart(part);
                ctx.note("highlight",
                    std::format("part {:X} -> {} -> {:X}, {} targets added ({})", part, marked, models.hightlightedPart, seen, watch.written() ? "hook" : watch.failure()));
                if (marked != 3 || (watch.written() && seen != 1)) {
                    return finish(Step::fail("HighlightPart didn't keep the part, or gave V.A.T.S.' highlight no target"));
                }
                close();
                return run.phase.to(ctx, 2);
            }
            default:
                if (!menu) {
                    return Step::pass();
                }
                return waited < 400 ? Step::next() : Step::fail("the examine menu didn't close");
            }
        }

        REBENCH_PROBE("R24", "own-examine", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1000,
                .description = "a weapon of the player's examined: its model's place read, moved, put back and stored, and a part of it highlighted",
            },
            [](Context& ctx) -> Step {
                return examine(ctx);
            });

        // ----------------------------------------------------------------------------------------- the Pip-Boy's rows

        /**
         * An item's rows taken out of the Pip-Boy's list and added again stack by stack, under the inventory's lock.
         */
        Step pipboyRemove(Context& ctx)
        {
            auto* manager = RE::PipboyDataManager::GetSingleton();
            auto* list = RE::PlayerCharacter::GetSingleton()->inventoryList;
            if (!manager || !list || manager->inventoryData.sortedItems.empty()) {
                return Step::skip("the Pip-Boy's item list is empty: it has not been opened yet");
            }
            auto& data = manager->inventoryData;
            const RE::BSAutoReadLock lock{ list->rwLock };
            for (const auto& item : list->data) {
                if (!item.object || !data.itemEntries.contains(item.object->GetFormID())) {
                    continue;
                }
                const auto id = item.object->GetFormID();
                const auto rows = data.sortedItems.size();
                data.RemoveItem(&item);
                const auto without = data.sortedItems.size();
                const bool isLeft = data.itemEntries.contains(id);
                std::uint32_t stackID = 0;
                for (const auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                    data.AddItemToData(&item, stack, stackID++);
                }
                const auto after = data.sortedItems.size();
                const bool isBack = data.itemEntries.contains(id);
                data.RepopulateItem(&item);
                ctx.note("rows", std::format("{:08X}, {} stacks: {} -> {} (listed {}) -> {} (listed {})", id, stackID, rows, without, isLeft, after, isBack));
                if (isLeft || without >= rows) {
                    return Step::fail("RemoveItem left the item's rows");
                }
                return isBack && after == rows ? Step::pass() : Step::fail("AddItemToData didn't bring the rows back");
            }
            return Step::skip("no item of the player's has a row");
        }

        REBENCH_PROBE("R24", "own-pipboy-remove", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "one item's Pip-Boy rows removed and added again stack by stack: the list shrinks and is as long as before",
            },
            [](Context& ctx) -> Step {
                return pipboyRemove(ctx);
            });

        // ---------------------------------------------------------------------------------------- a workshop's switch

        re::WatchSpec referenceEventSpec()
        {
            return { .binding = "Workshop::HandleReferenceEvent",
                .function = address(REL::RelocationID(939220, 2194951)),
                .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        struct SwitchRun
        {
            Phase phase;
            RE::ObjectRefHandle handle;
            RE::NiPointer<RE::TESObjectREFR> workshop;
            std::uint32_t callsBefore = 0;
        };

        Step workshopSwitch(Context& ctx)
        {
            constexpr RE::TESFormID TOOLBOX = 0x1930B;
            auto& run = ctx.state<SwitchRun>();
            const auto item = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto waited = ctx.frame() - run.phase.since;
            const auto& watch = re::installWatch(referenceEventSpec());
            const auto finish = [&](Step a_step) {
                if (item && !item->IsDeleted()) {
                    if (run.workshop) {
                        RE::Workshop::SetIsWorkshopItem(*item, false, run.workshop.get());
                    }
                    ctx.destroyRef(item->GetFormID(), [&] {
                        game::deleteReference(*item);
                    });
                }
                return a_step;
            };
            switch (run.phase.at) {
            case 0: {
                for (const auto& each : *RE::Workshop::QAllWorkshopsArray()) {
                    run.workshop = each.get();
                    if (run.workshop) {
                        break;
                    }
                }
                if (!run.workshop) {
                    return Step::skip("no workshop resolves");
                }
                if (!watch.written()) {
                    return Step::skip("no hook: " + watch.failure());
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto* form = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
                run.handle = form ? game::placeInWorld(*form, player.data.location, 0.0F) : RE::ObjectRefHandle();
                const auto placed = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("no toolbox was placed");
                }
                ctx.ownRef(placed->GetFormID());
                return run.phase.to(ctx, 1);
            }
            case 1: {
                if (!item) {
                    return Step::fail("the toolbox is gone");
                }
                if (!item->Get3D() && waited < 240) {
                    return Step::next();
                }
                run.callsBefore = watch.calls();
                // no item of a workshop yet: the call queues nothing
                RE::TaskQueueInterface::GetSingleton()->QueueProcessWorkshopSwitchEvent(*run.workshop, *item, true);
                return run.phase.to(ctx, 2);
            }
            case 2:
                if (waited < 30) {
                    return Step::next();
                }
                if (watch.calls() != run.callsBefore) {
                    return finish(Step::fail("a toolbox that is no workshop item reached HandleReferenceEvent"));
                }
                RE::Workshop::SetIsWorkshopItem(*item, true, run.workshop.get());
                RE::TaskQueueInterface::GetSingleton()->QueueProcessWorkshopSwitchEvent(*run.workshop, *item, true);
                return run.phase.to(ctx, 3);
            default: {
                if (watch.calls() == run.callsBefore) {
                    return waited < 240 ? Step::next() : finish(Step::fail("the queued switch never reached HandleReferenceEvent"));
                }
                const auto call = watch.recent().back();
                ctx.note("queued", std::format("handled after {} frames, open {}", waited, call.args[2] & 0xFF));
                const bool isSame = call.args[0] == reinterpret_cast<std::uintptr_t>(run.workshop.get()) && call.args[1] == reinterpret_cast<std::uintptr_t>(item.get()) &&
                                    (call.args[2] & 0xFF) == 1;
                return finish(isSame ? Step::pass() : Step::fail("HandleReferenceEvent got another workshop, item or side"));
            }
            }
        }

        REBENCH_PROBE("R24", "own-workshop-switch", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description = "a toolbox of the probe's own: a switch event queued for it is dropped while it is no workshop item, and handled for its workshop once it is",
            },
            [](Context& ctx) -> Step {
                return workshopSwitch(ctx);
            });

        // ------------------------------------------------------------------------------------------------ Plugins.txt

        std::filesystem::path pluginsFile()
        {
            wchar_t* local = nullptr;
            std::size_t size = 0;
            if (_wdupenv_s(&local, &size, L"LOCALAPPDATA") != 0 || !local) {
                return {};
            }
            const std::filesystem::path path(local);
            std::free(local);
            return path / (REL::Module::IsVR() ? "Fallout4VR" : "Fallout4") / "Plugins.txt";
        }

        std::optional<std::string> readAll(const std::filesystem::path& a_file)
        {
            std::ifstream in(a_file, std::ios::binary);
            if (!in) {
                return std::nullopt;
            }
            return std::string(std::istreambuf_iterator<char>(in), {});
        }

        bool writeAll(const std::filesystem::path& a_file, const std::string& a_bytes)
        {
            std::ofstream out(a_file, std::ios::binary | std::ios::trunc);
            out.write(a_bytes.data(), static_cast<std::streamsize>(a_bytes.size()));
            out.close();
            return static_cast<bool>(out);
        }

        /**
         * Puts the user's Plugins.txt back, bytes and time, whichever way the probe ends, and keeps a copy beside the
         * bench's log until it has read the file back.
         */
        class PluginsGuard
        {
        public:
            PluginsGuard(std::filesystem::path a_file, std::string a_bytes)
                : _file(std::move(a_file)),
                  _bytes(std::move(a_bytes))
            {
                std::error_code error;
                _time = std::filesystem::last_write_time(_file, error);
                if (const auto folder = F4SE::log::log_directory()) {
                    _copy = *folder / "REBench-Plugins.backup.txt";
                    isKept = writeAll(_copy, _bytes) && readAll(_copy) == _bytes;
                }
            }

            PluginsGuard(const PluginsGuard&) = delete;
            PluginsGuard& operator=(const PluginsGuard&) = delete;

            ~PluginsGuard()
            {
                restore();
            }

            bool restore()
            {
                if (!isRestored && isKept) {
                    writeAll(_file, _bytes);
                    std::error_code error;
                    std::filesystem::last_write_time(_file, _time, error);
                    isRestored = readAll(_file) == _bytes;
                    if (isRestored) {
                        std::filesystem::remove(_copy, error);
                    }
                }
                return isRestored;
            }

            bool isKept = false;
            bool isRestored = false;

        private:
            std::filesystem::path _file;
            std::filesystem::path _copy;
            std::string _bytes;
            std::filesystem::file_time_type _time;
        };

        Step pluginsWriteOut(Context& ctx)
        {
            const auto file = pluginsFile();
            const auto bytes = file.empty() ? std::nullopt : readAll(file);
            if (!bytes || bytes->empty()) {
                return Step::skip("the game's Plugins.txt can't be read");
            }
            auto* data = RE::TESDataHandler::GetSingleton();
            RE::BSTArray<RE::BSFixedString> before;
            RE::PluginsFile::CollectFiles(before, true);
            RE::BSTArray<RE::TESFile*> files;
            for (auto* each : data->files) {
                files.push_back(each);
            }
            PluginsGuard guard(file, *bytes);
            if (!guard.isKept) {
                return Step::skip("no copy of Plugins.txt could be kept");
            }
            const bool isWritten = RE::PluginsFile::WriteOut(files);
            const auto written = readAll(file).value_or("");
            RE::BSTArray<RE::BSFixedString> after;
            RE::PluginsFile::CollectFiles(after, true);
            const bool isRestored = guard.restore();
            // the engine leaves out what it loads anyway: the DLCs, Fallout4.ccc's plugins, and a plugin without masters
            const auto isImplicit = [](const std::string_view a_name) {
                return a_name.starts_with("DLC") || a_name.starts_with("cc");
            };
            std::uint32_t missing = 0;
            std::uint32_t implicit = 0;
            std::string names;
            for (const auto& name : before) {
                const auto* loaded = data->LookupModByName(name.c_str());
                if (!loaded || loaded->masterCount == 0 || std::ranges::find(after, name) != after.end()) {
                    continue;
                }
                if (isImplicit(name.c_str())) {
                    ++implicit;
                } else {
                    ++missing;
                    names += std::format(" {}", name.c_str());
                }
            }
            const auto ownWritten = std::ranges::count_if(after, [&](const auto& a_name) {
                return isImplicit(a_name.c_str());
            });
            const auto ownLoaded = std::ranges::count_if(files, [&](const auto* a_file) {
                return isImplicit(a_file->filename);
            });
            ctx.note("the game's own", std::format("{} in the files given, {} written", ownLoaded, ownWritten));
            ctx.note("file", std::format("{} bytes -> {} -> restored {}", bytes->size(), written.size(), isRestored));
            ctx.note("active", std::format("{} -> {}: {} the game loads by itself left out, {} others{}", before.size(), after.size(), implicit, missing, names));
            if (!isRestored) {
                return Step::fail("Plugins.txt could not be put back: its copy is REBench-Plugins.backup.txt in the log's folder");
            }
            if (!isWritten || written.empty()) {
                return Step::fail("WriteOut wrote nothing");
            }
            return after.size() > 0 && missing == 0 && ownWritten == 0
                       ? Step::pass()
                       : Step::fail("the file WriteOut wrote lacks active plugins that are loaded, or names what the game loads by itself");
        }

        REBENCH_PROBE("R24", "own-plugins-write", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .byName = true,
                .description = "Plugins.txt written anew from the loaded files and read back, then the user's own file put back byte for byte",
            },
            [](Context& ctx) -> Step {
                return pluginsWriteOut(ctx);
            });
    }
}
