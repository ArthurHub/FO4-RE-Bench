// Slice S3, the rest: a sound handle's settings, read back from the engine's own sound object, the delayed start, the
// XAudio 2 graph and an actor's voice timer. The sound is a quiet vanilla UI loop of the probe's own.

#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr auto LOOP_SOUND = "UIPipBoyHumLP";
        // hundredths of a decibel: 60 dB down, which nobody hears
        constexpr std::uint16_t QUIET = 6000;

        using Sound = std::shared_ptr<RE::BSSoundHandle>;

        /**
         * A sound handle that stops and gives back its sound when the probe ends, however it ends.
         */
        Sound makeSound()
        {
            return Sound(new RE::BSSoundHandle(), [](RE::BSSoundHandle* handle) {
                handle->Stop();
                handle->Release();
                delete handle;
            });
        }

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        bool isNear(const float left, const float right, const float tolerance)
        {
            return std::abs(left - right) <= tolerance;
        }

        /**
         * The value of a key in one of BSAudioManager's maps from a sound's ID to a pointer, 0 without one. Only the
         * audio thread uses these maps, without a lock, so this reads their memory guarded instead of through the map.
         */
        template <class Map>
        std::uintptr_t findBySound(const Map& map, const std::uint32_t soundID)
        {
            static_assert(sizeof(Map) == 0x30);

            struct Entry
            {
                std::uint32_t key;
                std::uintptr_t value;
                std::uintptr_t next;
            };

            static_assert(sizeof(Entry) == 0x18);
            const auto base = reinterpret_cast<std::uintptr_t>(&map);
            const auto capacity = REL::guarded_read<std::uint32_t>(base + 0x0C).value_or(0);
            const auto entries = REL::guarded_read<std::uintptr_t>(base + 0x28).value_or(0);
            if (!entries || capacity > 0x10000) {
                return 0;
            }
            for (std::uint32_t i = 0; i < capacity; ++i) {
                const auto entry = REL::guarded_read<Entry>(entries + i * sizeof(Entry));
                if (entry && entry->next && entry->key == soundID) {
                    return entry->value;
                }
            }
            return 0;
        }

        /**
         * What the engine's BSGameSound keeps of a handle's settings. FO4-CommonLib doesn't declare it: the places are
         * those the audio thread's message code writes, the same on all four exes.
         */
        struct GameSound
        {
            std::uintptr_t outputModel = 0; // 78
            float volume = 0.0f; // A4
            std::uint16_t staticAttenuation = 0; // B4
            std::uint16_t fadeAttenuation = 0; // B6
            std::uint8_t frequency = 0; // BC
            std::uint8_t frequencyVariance = 0; // BD
        };

        std::optional<GameSound> readGameSound(const RE::BSSoundHandle& handle)
        {
            const auto sound = findBySound(RE::BSAudioManager::GetSingleton()->soundMap, handle.soundID);
            if (!sound) {
                return std::nullopt;
            }
            const auto model = REL::guarded_read<std::uintptr_t>(sound + 0x78);
            const auto volume = REL::guarded_read<float>(sound + 0xA4);
            const auto attenuation = REL::guarded_read<std::uint16_t>(sound + 0xB4);
            const auto fade = REL::guarded_read<std::uint16_t>(sound + 0xB6);
            const auto frequency = REL::guarded_read<std::uint8_t>(sound + 0xBC);
            const auto variance = REL::guarded_read<std::uint8_t>(sound + 0xBD);
            if (!model || !volume || !attenuation || !fade || !frequency || !variance) {
                return std::nullopt;
            }
            return GameSound{ *model, *volume, *attenuation, *fade, *frequency, *variance };
        }

        /**
         * The settings the probe makes one after the other, and what it read before them.
         */
        struct Settings
        {
            enum class Phase : std::uint8_t
            {
                Start,
                Playing,
                Attenuated,
                Varied,
                FullFrequency,
                HalfFrequency,
                OtherModel,
                OwnModel,
                Faded,
                Volume,
            };

            Phase phase = Phase::Start;
            Sound sound = makeSound();
            std::uintptr_t ownModel = 0;
            const RE::BSISoundOutputModel* otherModel = nullptr;
            std::uint8_t fullFrequency = 0;
            std::chrono::steady_clock::time_point fadeStart;
            bool sawBetween = false;
        };

        constexpr std::uint16_t FADE_MS = 400;
        constexpr std::uint16_t FADE_TO = 3000;

        /**
         * One setting at a time: the call, then the frames until the engine's sound has it, then the next call.
         */
        Step changeSettings(Context& ctx)
        {
            using Phase = Settings::Phase;
            auto& state = ctx.state<Settings>();
            auto& handle = *state.sound;
            if (state.phase == Phase::Start) {
                RE::BSSoundHandle empty;
                if (empty.SetStaticAttenuation(1) || empty.SetFrequency(1.0f) || empty.SetFrequencyVariance(1) || empty.FadeTo(1, 1) || empty.FadeVolume(1.0f, 0, 0, 0)) {
                    return Step::fail("a setter accepts an empty handle");
                }
                if (!RE::BSAudioManager::GetSingleton()->GetSoundHandle(handle, RE::BGSAudio::GetSoundDescriptor(LOOP_SOUND), 0.0f, 0x10) || !handle.SetStaticAttenuation(QUIET) ||
                    !handle.Play()) {
                    return Step::fail("no sound to play");
                }
                state.phase = Phase::Playing;
                return Step::next();
            }
            const auto sound = readGameSound(handle);
            if (!sound || !handle.IsPlaying()) {
                return Step::next();
            }

            switch (state.phase) {
            case Phase::Playing:
                // set before Play, and held by the playing sound
                if (sound->staticAttenuation != QUIET) {
                    return Step::next();
                }
                handle.SetStaticAttenuation(QUIET + 123);
                state.phase = Phase::Attenuated;
                return Step::next();
            case Phase::Attenuated:
                if (sound->staticAttenuation != QUIET + 123) {
                    return Step::next();
                }
                ctx.note("static attenuation", std::to_string(sound->staticAttenuation));
                handle.SetFrequencyVariance(37);
                state.phase = Phase::Varied;
                return Step::next();
            case Phase::Varied:
                if (sound->frequencyVariance != 37) {
                    return Step::next();
                }
                handle.SetFrequency(1.0f);
                state.phase = Phase::FullFrequency;
                state.fullFrequency = sound->frequency;
                return Step::next();
            case Phase::FullFrequency:
                // the sound may have had 1.0 all along, so the half is asked for a frame after it, in the same queue
                handle.SetFrequency(0.5f);
                state.phase = Phase::HalfFrequency;
                return Step::next();
            case Phase::HalfFrequency: {
                if (sound->frequency > state.fullFrequency) {
                    state.fullFrequency = sound->frequency;
                }
                if (std::abs(sound->frequency * 2 - state.fullFrequency) > 2 || state.fullFrequency < 20) {
                    return Step::next();
                }
                ctx.note("frequency byte", std::format("{} for 1.0, {} for 0.5", state.fullFrequency, sound->frequency));
                handle.SetFrequency(1.0f);
                state.ownModel = sound->outputModel;
                for (const auto* output : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSSoundOutput>()) {
                    const RE::BSISoundOutputModel* model = output;
                    if (model && reinterpret_cast<std::uintptr_t>(model) != state.ownModel) {
                        state.otherModel = model;
                        ctx.note("other output model", std::format("{:08X}", output->GetFormID()));
                        break;
                    }
                }
                if (!state.otherModel || !state.ownModel) {
                    return Step::fail("no two output models");
                }
                handle.SetOutputModel(state.otherModel);
                state.phase = Phase::OtherModel;
                return Step::next();
            }
            case Phase::OtherModel:
                if (sound->outputModel != reinterpret_cast<std::uintptr_t>(state.otherModel)) {
                    return Step::next();
                }
                handle.SetOutputModel(reinterpret_cast<const RE::BSISoundOutputModel*>(state.ownModel));
                state.phase = Phase::OwnModel;
                return Step::next();
            case Phase::OwnModel:
                if (sound->outputModel != state.ownModel) {
                    return Step::next();
                }
                ctx.note("output model", className(reinterpret_cast<const void*>(state.ownModel)));
                handle.FadeTo(FADE_TO, FADE_MS);
                state.fadeStart = std::chrono::steady_clock::now();
                state.phase = Phase::Faded;
                return Step::next();
            case Phase::Faded: {
                state.sawBetween = state.sawBetween || (sound->fadeAttenuation > 0 && sound->fadeAttenuation < FADE_TO);
                if (sound->fadeAttenuation != FADE_TO) {
                    return Step::next();
                }
                const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - state.fadeStart).count();
                ctx.note("fade", std::format("{} ms of {}, {} on the way", took, FADE_MS, state.sawBetween ? "seen" : "not seen"));
                if (took < FADE_MS / 2) {
                    return Step::fail("FadeTo doesn't take its time");
                }
                if (!isNear(sound->volume, 1.0f, 0.01f)) {
                    return Step::fail(std::format("the sound's volume is {} before FadeVolume", sound->volume));
                }
                handle.FadeVolume(0.25f, 0, 0, 0);
                state.phase = Phase::Volume;
                return Step::next();
            }
            case Phase::Volume:
                if (!isNear(sound->volume, 0.25f, 0.01f)) {
                    return Step::next();
                }
                ctx.note("volume", std::format("{:.3f}", sound->volume));
                return Step::pass(std::format("{} frames", ctx.frame()));
            case Phase::Start:
                break;
            }
            return Step::fail("no such phase");
        }
    }

    // Every setter of a handle that has no getter, read back from the engine's own sound
    REBENCH_PROBE("S3", "handle-settings", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 1500,
            .description =
                "static attenuation, frequency and its variance, output model, a timed fade and the volume set on a quiet UI sound are what the engine's sound object then holds",
        },
        changeSettings);

    // The loop kind is in the sound's record, and the engine's sound has it from there. No sound plays
    REBENCH_PROBE("S3", "envelope-loop", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 120,
            .description = "IsEnvelopeLoop is true for a vanilla sound whose record says envelope, fast or slow, and false for one that loops as a whole and for an empty handle",
        },
        [](Context& ctx) -> Step {
            struct Expected
            {
                RE::TESFormID form;
                bool isEnvelope;
            };
            // WPNCryolatorIdleLPM, AMBSirenLPM; LNAM's loop byte is 0x10 and 0x20
            constexpr Expected SOUNDS[]{ { 0x2498AB, true }, { 0xD7D89, true }, { 0, false } };
            struct State
            {
                Sound handles[3]{ makeSound(), makeSound(), makeSound() };
            };
            auto& state = ctx.state<State>();
            if (RE::BSSoundHandle().IsEnvelopeLoop()) {
                return Step::fail("an empty handle has an envelope loop");
            }
            if (ctx.step() == 0) {
                for (std::size_t i = 0; i < std::size(SOUNDS); ++i) {
                    const auto* descriptor =
                        SOUNDS[i].form != 0 ? RE::TESForm::GetFormByID<RE::BGSSoundDescriptorForm>(SOUNDS[i].form) : RE::BGSAudio::GetSoundDescriptor(LOOP_SOUND);
                    if (!descriptor || !RE::BSAudioManager::GetSingleton()->GetSoundHandle(*state.handles[i], descriptor, 0.0f, 0x10)) {
                        return Step::fail(std::format("no handle of sound {:08X}", SOUNDS[i].form));
                    }
                }
                return Step::next();
            }
            for (std::size_t i = 0; i < std::size(SOUNDS); ++i) {
                if (state.handles[i]->IsEnvelopeLoop() != SOUNDS[i].isEnvelope) {
                    return ctx.step() < 60 ? Step::next() : Step::fail(std::format("sound {:08X}: not what its record says", SOUNDS[i].form));
                }
            }
            return Step::pass();
        });

    // PlayAfter counts milliseconds on the audio thread: neither at once nor never
    REBENCH_PROBE("S3", "play-after", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 1500,
            .description = "PlayAfter(700) on a quiet UI sound starts it between half a second and three seconds later, by the bench's clock",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint64_t DELAY_MS = 700;
            struct State
            {
                Sound sound = makeSound();
                std::chrono::steady_clock::time_point start;
            };
            auto& state = ctx.state<State>();
            auto& handle = *state.sound;
            if (ctx.step() == 0) {
                if (RE::BSSoundHandle().PlayAfter(1)) {
                    return Step::fail("it accepts an empty handle");
                }
                if (!RE::BSAudioManager::GetSingleton()->GetSoundHandle(handle, RE::BGSAudio::GetSoundDescriptor(LOOP_SOUND), 0.0f, 0x10)) {
                    return Step::fail("no handle of the sound");
                }
                handle.SetStaticAttenuation(QUIET);
                state.start = std::chrono::steady_clock::now();
                return handle.PlayAfter(DELAY_MS) ? Step::next() : Step::fail("PlayAfter is refused");
            }
            const auto passed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - state.start).count();
            if (!handle.IsPlaying()) {
                return passed < 3000 ? Step::next() : Step::fail("it hasn't started after three seconds");
            }
            ctx.note("starts after", std::format("{} ms", passed));
            return passed >= 500 ? Step::pass() : Step::fail("it starts before its time");
        });

    namespace
    {
        // what the stub below was called with last
        struct EffectCall
        {
            int count = 0;
            float roomFilterMain = 0.0f;
        };

        EffectCall effectCall;

        /**
         * Stands for every method of an XAudio 2 submix voice. The graph calls SetEffectParameters alone, whose third
         * argument is the native reverb settings: RoomFilterMain, in decibels, is at 18.
         */
        std::uint32_t voiceStub(void*, std::uint32_t, const void* parameters, std::uint32_t, std::uint32_t)
        {
            ++effectCall.count;
            effectCall.roomFilterMain = *reinterpret_cast<const float*>(static_cast<const std::byte*>(parameters) + 0x18);
            return 0;
        }

        /**
         * Lets go of what the graph's constructor made: XAudio 2 has the engine stopped before its voices go.
         */
        void destroyGraph(RE::BSXAudio2Graph& graph)
        {
            if (graph.instance) {
                graph.instance->UnregisterForCallbacks(&graph);
                graph.instance->StopEngine();
            }
            for (auto& send : graph.reverbSends) {
                if (send.reverbVoice) {
                    send.reverbVoice->DestroyVoice();
                }
                if (send.effectAPO) {
                    send.effectAPO->Release();
                }
            }
            if (graph.masteringVoice) {
                graph.masteringVoice->DestroyVoice();
            }
            if (graph.instance) {
                graph.instance->Release();
            }
        }
    }

    // A second graph, as the game has two. It is the probe's own, and plays nothing
    REBENCH_PROBE("S3", "audio-graph", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description =
                "BSXAudio2Graph's constructor makes a graph of the class by RTTI with an engine and voices of its own, for the same channels as the game's; the probe destroys it",
        },
        [](Context& ctx) -> Step {
            const auto* game = RE::BSXAudio2Graph::GetSingleton();
            if (!game || !game->valid) {
                return Step::fail("the game has no graph");
            }
            alignas(16) std::byte memory[sizeof(RE::BSXAudio2Graph)];
            std::memset(memory, 0xCC, sizeof(memory));
            auto& graph = *reinterpret_cast<RE::BSXAudio2Graph*>(memory);
            const bool isItself = graph.ctor(true) == &graph;
            const auto name = className(&graph);
            ctx.note("graph", std::format("{}, valid {}, {} channels, the game's {}", name, graph.valid, graph.outputChannels, game->outputChannels));
            const bool hasOwn = graph.instance && graph.masteringVoice && graph.instance != game->instance && graph.masteringVoice != game->masteringVoice;
            const auto& send = graph.reverbSends[0];
            const auto& target = send.targetParams;
            ctx.note("reverb", std::format("mix {}, room {}, reference {}", target.wetDryMix, target.room, target.hfReference));
            const bool isIdle = send.transitionStart == 0 && send.transitionEnd == 0 && std::memcmp(&send.currentParams, &target, sizeof(target)) == 0;
            const bool isReferenceRight = isNear(target.hfReference, 5000.0f, 1.0f);
            const bool isValid = graph.valid;
            const bool canMonitor = graph.canMonitor;
            const auto channels = graph.outputChannels;
            destroyGraph(graph);
            if (!isItself || !name.contains("BSXAudio2Graph")) {
                return Step::fail("it is a " + name);
            }
            if (!isIdle || !isReferenceRight || canMonitor) {
                return Step::fail("the reverb's settings or canMonitor aren't a new graph's");
            }
            return isValid && hasOwn && channels == game->outputChannels ? Step::pass() : Step::fail("the graph has no engine of its own, or other channels");
        });

    // The end of an audio pass on a graph that is only memory, with a voice of the probe's own: the engine's thread never sees it
    REBENCH_PROBE("S3", "reverb-transition", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description =
                "OnProcessingPassEnd on a graph and a voice of the probe's own: nothing without a transition, the settings halfway through one, and the target's once it is over",
        },
        [](Context& ctx) -> Step {
            constexpr std::int32_t FROM = -1000;
            constexpr std::int32_t TO = -3000;
            alignas(16) std::byte memory[sizeof(RE::BSXAudio2Graph)]{};
            auto& graph = *reinterpret_cast<RE::BSXAudio2Graph*>(memory);
            std::array<void*, 32> methods;
            methods.fill(reinterpret_cast<void*>(&voiceStub));
            const void* voice = methods.data();

            auto& send = graph.reverbSends[0];
            send.reverbVoice = reinterpret_cast<REX::W32::IXAudio27SubmixVoice*>(&voice);
            send.currentParams = { 100.0f, FROM, FROM, 0.0f, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f, 100.0f, 100.0f, 5000.0f };
            send.targetParams = send.currentParams;
            send.targetParams.room = TO;
            send.targetParams.roomHF = TO;
            effectCall = {};

            // the qualified name keeps the call from going through the vtable, which this memory hasn't
            graph.BSXAudio2Graph::OnProcessingPassEnd();
            if (effectCall.count != 0 || send.currentParams.room != FROM) {
                return Step::fail("it does something without a transition");
            }
            const auto now = ::GetTickCount64();
            constexpr std::uint64_t HALF = 1'000'000;
            send.transitionStart = now - HALF;
            send.transitionEnd = now + HALF;
            graph.BSXAudio2Graph::OnProcessingPassEnd();
            ctx.note("halfway", std::format("{} calls, {:.2f} dB", effectCall.count, effectCall.roomFilterMain));
            if (effectCall.count != 1 || !isNear(effectCall.roomFilterMain, (FROM + TO) / 2 * 0.01f, 0.1f) || send.currentParams.room != FROM || send.transitionEnd == 0) {
                return Step::fail("halfway it doesn't set the settings halfway");
            }
            send.transitionEnd = now - 1;
            graph.BSXAudio2Graph::OnProcessingPassEnd();
            ctx.note("at the end", std::format("{} calls, {:.2f} dB", effectCall.count, effectCall.roomFilterMain));
            return effectCall.count == 2 && isNear(effectCall.roomFilterMain, TO * 0.01f, 0.01f) && send.currentParams.room == TO && send.transitionStart == 0 &&
                           send.transitionEnd == 0
                       ? Step::pass()
                       : Step::fail("at the end it doesn't take over the target's settings");
        });

    namespace
    {
        struct Speaker
        {
            RE::ObjectRefHandle handle;
        };

        /**
         * Deletes the NPC and answers with the probe's outcome.
         */
        Step finishSpeaker(Context& ctx, Speaker& speaker, Step outcome)
        {
            if (const auto reference = speaker.handle ? speaker.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            speaker = {};
            return outcome;
        }
    }

    // The voice timer of an NPC of the probe's own that says nothing. The game's own update comes between frames, so each
    // step sets the timer, calls and reads it
    REBENCH_PROBE("S3", "voice-timer", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "UpdateVoiceTimer takes one frame off a placed NPC's voice timer, and forced ends the speech: the timer is 0",
        },
        [](Context& ctx) -> Step {
            // PresetMale13: a face preset without scripts, packages or gear
            constexpr RE::TESFormID NPC = 0x1E73F4;
            constexpr std::uint32_t LOADING_FRAMES = 400;
            auto& speaker = ctx.state<Speaker>();
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESBoundObject>(NPC);
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                if (!base) {
                    return Step::fail("the NPC's record isn't there");
                }
                const auto behind = player.data.location - RE::NiPoint3(std::sin(player.data.angle.z) * 150.0f, std::cos(player.data.angle.z) * 150.0f, 0.0f);
                speaker.handle = game::placeInWorld(*base, behind, player.data.angle.z);
                const auto placed = speaker.handle ? speaker.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("the NPC wasn't placed");
                }
                ctx.ownRef(placed->GetFormID());
                return Step::next();
            }
            const auto reference = speaker.handle ? speaker.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor || !actor->currentProcess || !actor->currentProcess->middleHigh || !actor->Get3D()) {
                return ctx.step() < LOADING_FRAMES ? Step::next() : finishSpeaker(ctx, speaker, Step::fail("the NPC doesn't load"));
            }
            actor->voiceTimer = 5.0f;
            actor->UpdateVoiceTimer(false);
            const float after = actor->voiceTimer;
            actor->UpdateVoiceTimer(true);
            const float forced = actor->voiceTimer;
            ctx.note("timer", std::format("5, then {:.4f}, forced {:.4f}", after, forced));
            const bool isRight = after < 5.0f && after > 4.0f && isNear(forced, 0.0f, 0.0001f);
            return finishSpeaker(ctx, speaker, isRight ? Step::pass() : Step::fail("the timer doesn't follow"));
        });
}
