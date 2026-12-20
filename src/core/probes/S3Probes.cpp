// Slice S3: audio. The sounds are vanilla UI sounds, named by editor ID, which the exes of every runtime name too.

#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr auto LOOP_SOUND = "UIPipBoyHumLP";
        constexpr auto SHORT_SOUND = "UIMenuOK";
        constexpr auto LONG_SOUND = "UIQuestNew";

        /**
         * A sound handle that stops and gives back its sound when the probe ends, however it ends.
         */
        using Sound = std::shared_ptr<RE::BSSoundHandle>;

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

        // what the engine's BSGameSound keeps, proven in its code on all four exes: not declared in FO4-CommonLib
        constexpr std::ptrdiff_t GAME_SOUND_POSITION = 0x3C;
        constexpr std::ptrdiff_t GAME_SOUND_FILE = 0x48;

        bool isNear(const RE::NiPoint3& a, const RE::NiPoint3& b)
        {
            return f4cf::common::fEqual(a.x, b.x, 0.01f) && f4cf::common::fEqual(a.y, b.y, 0.01f) && f4cf::common::fEqual(a.z, b.z, 0.01f);
        }

        std::string toText(const RE::NiPoint3& point)
        {
            return std::format("{:.1f}, {:.1f}, {:.1f}", point.x, point.y, point.z);
        }
    }

    // The audio manager (a class without a vtable), its platform, its listener and its mixing graph are the engine's
    // objects: each pointer they hold names its class by RTTI, and what two of them keep of the same thing agrees
    REBENCH_PROBE("S3", "audio-objects", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 60,
            .description = "BSAudioManager's thread, platform, listener, voice loader and XAudio 2 graph are of their classes by RTTI, and agree with each other",
        },
        [](Context& ctx) -> Step {
            const auto* manager = RE::BSAudioManager::GetSingleton();
            if (!manager) {
                return Step::fail("no audio manager");
            }
            const auto* platform = RE::BSAudioManager::GetPlatformSingleton();
            const auto* audio = RE::BSXAudio2Audio::GetSingleton();
            const auto* graph = RE::BSXAudio2Graph::GetSingleton();
            const std::tuple<std::string_view, const void*, std::string_view> objects[]{
                { "update thread", manager->updateThread, "BSAudioManagerThread" },
                { "voice loader", manager->initSettings.extIOInterface, "LipAudioInterface" },
                { "platform", platform, "BSXAudio2Audio" },
                { "graph", graph, "BSXAudio2Graph" },
            };
            for (const auto& [what, object, expected] : objects) {
                const auto name = className(object);
                ctx.note(std::string(what), name);
                if (!name.contains(expected)) {
                    return Step::fail(std::format("the {} is a {}", what, name));
                }
            }
            if (platform != audio) {
                return Step::fail("BSXAudio2Audio::GetSingleton() is not the manager's platform");
            }
            if (const auto name = className(audio->listener); name != "BSXAudio2AudioListener") {
                return Step::fail(std::format("the listener is a {}", name));
            }
            using State = RE::BSAudioManager::State;
            ctx.note("state", std::format("{:#x}", manager->stateFlags.underlying()));
            if (!manager->stateFlags.all(State::kManagerInitialized, State::kPlatformInitialized) || manager->stateFlags.any(State::kPlatformInitFailed)) {
                return Step::fail("the manager's state flags say it didn't start");
            }
            ctx.note("channels", std::to_string(graph->outputChannels));
            if (!audio->initialized || !graph->valid || !graph->reverbInitialized || graph->outputChannels == 0 || graph->outputChannels > 64 ||
                audio->outputChannels != graph->outputChannels) {
                return Step::fail("the platform and the graph don't agree that they run");
            }
            for (const auto& send : graph->reverbSends) {
                if (!send.reverbVoice || !send.effectAPO || send.currentParams.wetDryMix < 0.0f || send.currentParams.wetDryMix > 100.0f) {
                    return Step::fail("a reverb send doesn't read right");
                }
            }
            // X3DAudio's axes: y is up and z is ahead. The listener may move between the two reads, so some frames may not agree.
            const auto* listener = static_cast<const RE::BSXAudio2AudioListener*>(audio->listener);
            const auto& position = listener->x3DListener.position;
            const auto& front = listener->x3DListener.orientFront;
            if (!isNear(listener->position, { position.x, position.z, position.y }) || !isNear(listener->frontOrientation, { front.x, front.z, front.y }) ||
                std::abs(listener->frontOrientation.Length() - 1.0f) > 0.01f) {
                return Step::next();
            }
            ctx.note("listener", toText(listener->position));
            return Step::pass();
        });

    // BGSAudio's lookups: a vanilla sound by editor ID, its loop flag, and the default objects of audio, by RTTI. An
    // item's pickup and putdown sounds are those its own component holds.
    REBENCH_PROBE("S3", "descriptors", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BGSAudio finds vanilla sounds by editor ID, GetIsLoop tells the looping one, GetItemSound gives an item's own pickup and putdown sounds",
        },
        [](Context& ctx) -> Step {
            const auto* loop = RE::BGSAudio::GetSoundDescriptor(LOOP_SOUND);
            const auto* once = RE::BGSAudio::GetSoundDescriptor(SHORT_SOUND);
            for (const auto* sound : { loop, once }) {
                if (className(sound) != "BGSSoundDescriptorForm" || RE::TESForm::GetFormByID(sound->GetFormID()) != sound) {
                    return Step::fail("a vanilla sound's editor ID gives no sound descriptor");
                }
                ctx.note(sound == loop ? LOOP_SOUND : SHORT_SOUND, std::format("{:08X}", sound->GetFormID()));
            }
            if (RE::BGSAudio::GetSoundDescriptor("REBenchNoSuchSound")) {
                return Step::fail("a name that no sound has gives a sound");
            }
            if (!loop->GetIsLoop() || once->GetIsLoop()) {
                return Step::fail("GetIsLoop() doesn't tell a looping sound from one that plays once");
            }
            if (const auto name = className(RE::BGSAudio::GetUIOutputModel()); name != "BGSSoundOutput") {
                return Step::fail(std::format("the UI output model is a {}", name));
            }
            if (const auto name = className(RE::BGSAudio::GetPlayerVoiceSoundCategory()); name != "BGSSoundCategory") {
                return Step::fail(std::format("the player voice category is a {}", name));
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            int checked = 0;
            for (auto* item : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                if (!item || !item->pickupSound || !item->putdownSound || item->pickupSound == item->putdownSound) {
                    continue;
                }
                if (player->GetItemSound(item, true, false) != item->pickupSound || player->GetItemSound(item, false, false) != item->putdownSound) {
                    return Step::fail(std::format("item {:08X}: another sound than its own", item->GetFormID()));
                }
                if (++checked == 20) {
                    break;
                }
            }
            ctx.note("items", std::to_string(checked));
            return checked > 0 ? Step::pass() : Step::fail("no item has two sounds of its own");
        });

    // A looping UI sound through its whole life. Every change reaches the sound on the audio thread, some frames later.
    REBENCH_PROBE("S3", "play-then-stop", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 600,
            .description = "a vanilla UI sound: not playing before Play, then playing, paused, playing again, stopped, and gone after Release",
        },
        [](Context& ctx) -> Step {
            enum class Phase : std::uint8_t
            {
                Start,
                Playing,
                Paused,
                Again,
                Stopped,
                Gone,
            };
            struct State
            {
                Phase phase = Phase::Start;
                Sound sound = makeSound();
                RE::BSSoundHandle copy;
            };
            auto& state = ctx.state<State>();
            auto& handle = *state.sound;

            switch (state.phase) {
            case Phase::Start: {
                auto* manager = RE::BSAudioManager::GetSingleton();
                if (handle.Play() || handle.IsValid() || handle.IsPlaying()) {
                    return Step::fail("an empty handle says it has a sound");
                }
                if (!manager->GetSoundHandle(handle, RE::BGSAudio::GetSoundDescriptor(LOOP_SOUND), 0.0f, 0x10) || !handle.IsValid()) {
                    return Step::fail("no handle of the sound");
                }
                ctx.note("sound ID", std::to_string(handle.soundID));
                if (handle.IsPlaying() || handle.IsPaused()) {
                    return Step::fail("it plays before Play()");
                }
                if (!handle.Play() || handle.state != std::to_underlying(RE::BSSoundHandle::ASSUMED_STATE::kPlaying)) {
                    return Step::fail("Play() is refused");
                }
                state.phase = Phase::Playing;
                return Step::next();
            }
            case Phase::Playing: {
                if (!handle.IsPlaying()) {
                    return Step::next();
                }
                ctx.note("plays after", std::format("{} frames", ctx.frame()));
                const auto name = className(reinterpret_cast<const void*>(findBySound(RE::BSAudioManager::GetSingleton()->soundMap, handle.soundID)));
                ctx.note("sound", name);
                if (name != "BSXAudio2GameSound") {
                    return Step::fail(std::format("the manager's sound map has a {} for it", name));
                }
                ctx.note("duration", std::to_string(handle.GetDuration()));
                if (handle.GetDuration() == 0 || handle.IsPaused()) {
                    return Step::fail("a playing sound has no duration, or is paused");
                }
                handle.Pause();
                state.phase = Phase::Paused;
                return Step::next();
            }
            case Phase::Paused:
                if (!handle.IsPaused() || handle.IsPlaying()) {
                    return Step::next();
                }
                handle.Play();
                state.phase = Phase::Again;
                return Step::next();
            case Phase::Again:
                if (!handle.IsPlaying() || handle.IsPaused()) {
                    return Step::next();
                }
                handle.Stop();
                state.phase = Phase::Stopped;
                return Step::next();
            case Phase::Stopped:
                if (handle.IsPlaying()) {
                    return Step::next();
                }
                state.copy = handle;
                handle.Release();
                if (handle.soundID != static_cast<std::uint32_t>(-1)) {
                    return Step::fail("Release() leaves the sound's ID in the handle");
                }
                state.phase = Phase::Gone;
                return Step::next();
            case Phase::Gone:
                if (state.copy.IsValid()) {
                    return Step::next();
                }
                return Step::pass(std::format("{} frames", ctx.frame()));
            }
            return Step::fail("no such phase");
        });

    // SetPosition, SetObjectToFollow and ClearFollowedObject have no getter: the probe reads what the engine's own sound
    // and its map of moving sounds hold. The file the sound plays then gives a second handle by file.
    REBENCH_PROBE("S3", "position-and-follow", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "a playing sound takes a position, follows the player's 3D, lets go of it again, and GetSoundHandleByFile plays the same file",
        },
        [](Context& ctx) -> Step {
            enum class Phase : std::uint8_t
            {
                Start,
                Playing,
                Placed,
                Follows,
                LetGo,
                ByFile,
            };
            struct State
            {
                Phase phase = Phase::Start;
                Sound sound = makeSound();
                Sound byFile = makeSound();
                RE::NiPoint3 position;
                const RE::NiAVObject* node = nullptr;
                RE::BSResource::ID file;
            };
            auto& state = ctx.state<State>();
            auto& handle = *state.sound;
            auto* manager = RE::BSAudioManager::GetSingleton();
            const auto* player = RE::PlayerCharacter::GetSingleton();

            const auto gameSound = findBySound(manager->soundMap, handle.soundID);
            if (state.phase > Phase::Playing && state.phase < Phase::ByFile && !gameSound) {
                return Step::next();
            }

            switch (state.phase) {
            case Phase::Start:
                if (!manager->GetSoundHandle(handle, RE::BGSAudio::GetSoundDescriptor(LOOP_SOUND), 0.0f, 0x10) || !handle.Play()) {
                    return Step::fail("no sound to play");
                }
                state.phase = Phase::Playing;
                return Step::next();
            case Phase::Playing:
                if (!handle.IsPlaying()) {
                    return Step::next();
                }
                state.position = player->data.location + RE::NiPoint3(123.0f, -45.0f, 67.0f);
                if (!handle.SetPosition(state.position)) {
                    return Step::fail("SetPosition() is refused");
                }
                state.phase = Phase::Placed;
                return Step::next();
            case Phase::Placed: {
                const auto position = REL::guarded_read<RE::NiPoint3>(gameSound + GAME_SOUND_POSITION);
                if (!position || !isNear(*position, state.position)) {
                    return Step::next();
                }
                ctx.note("position", toText(*position));
                state.node = player->Get3D();
                if (!state.node) {
                    return Step::fail("the player has no 3D");
                }
                handle.SetObjectToFollow(state.node);
                state.phase = Phase::Follows;
                return Step::next();
            }
            case Phase::Follows:
                if (findBySound(manager->movingRefrMap, handle.soundID) != reinterpret_cast<std::uintptr_t>(state.node)) {
                    return Step::next();
                }
                ctx.note("follows", className(state.node));
                handle.ClearFollowedObject();
                state.phase = Phase::LetGo;
                return Step::next();
            case Phase::LetGo: {
                if (findBySound(manager->movingRefrMap, handle.soundID) != 0) {
                    return Step::next();
                }
                const auto file = REL::guarded_read<RE::BSResource::ID>(gameSound + GAME_SOUND_FILE);
                if (!file || file->file == 0) {
                    return Step::fail("the sound has no file");
                }
                state.file = *file;
                ctx.note("file", std::format("{:08X} in {:08X}", file->file, file->dir));
                manager->GetSoundHandleByFile(*state.byFile, state.file, 0x12, 0x80);
                if (!state.byFile->IsValid() || !state.byFile->Play()) {
                    return Step::fail("no handle by file");
                }
                state.phase = Phase::ByFile;
                return Step::next();
            }
            case Phase::ByFile: {
                const auto other = findBySound(manager->soundMap, state.byFile->soundID);
                if (!other || !state.byFile->IsPlaying()) {
                    return Step::next();
                }
                const auto file = REL::guarded_read<RE::BSResource::ID>(other + GAME_SOUND_FILE);
                return file && *file == state.file ? Step::pass(std::format("{} frames", ctx.frame())) : Step::fail("the sound by file plays another file");
            }
            }
            return Step::fail("no such phase");
        });

    // The calls that play a sound and keep it to themselves. Sounds are numbered as they are made, so the probe's own
    // handles before and after a call bound the number of its sound, and the manager's maps say where that one plays.
    REBENCH_PROBE("S3", "one-shots", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description =
                "PlaySoundDescriptor, PlaySoundOnReference, PlaySoundAtReference and Actor::PlaySoundByEditorName each make a sound, on the player's 3D where they follow it",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                std::size_t call = 0;
                bool isWaiting = false;
                std::uint32_t first = 0;
                std::uint32_t last = 0;
                Sound sound = makeSound();
            };
            auto& state = ctx.state<State>();
            auto* manager = RE::BSAudioManager::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* node = player->Get3D();
            auto* descriptor = RE::BGSAudio::GetSoundDescriptor(LONG_SOUND);
            if (!node || !descriptor) {
                return Step::fail("no sound, or the player has no 3D");
            }

            constexpr std::pair<std::string_view, bool> calls[]{
                { "PlaySoundDescriptor", true },
                { "PlaySoundOnReference", true },
                { "PlaySoundAtReference", false },
                { "PlaySoundByEditorName", true },
                { "PlaySoundDescriptorWithHandle", true },
            };
            if (state.call == std::size(calls)) {
                return Step::pass(std::format("{} calls", std::size(calls)));
            }
            const auto& [name, follows] = calls[state.call];
            const auto nextID = [&] {
                const auto marker = makeSound();
                return manager->GetSoundHandle(*marker, descriptor, 0.0f, 0x10) ? marker->soundID : 0;
            };
            if (!state.isWaiting) {
                state.first = nextID();
                switch (state.call) {
                case 0:
                    RE::BGSAudio::PlaySoundDescriptor(descriptor, 0, &player->data.location, node);
                    break;
                case 1:
                    RE::BGSAudio::PlaySoundOnReference(*descriptor, *player);
                    break;
                case 2:
                    RE::BGSAudio::PlaySoundAtReference(player, descriptor);
                    break;
                case 3:
                    if (&player->PlaySoundByEditorName(*state.sound, LONG_SOUND, false, 0x10) != state.sound.get() || !state.sound->IsValid()) {
                        return Step::fail("PlaySoundByEditorName() gives no handle");
                    }
                    break;
                default:
                    state.sound = makeSound();
                    if (!RE::BGSAudio::PlaySoundDescriptorWithHandle(*state.sound, descriptor, 0, &player->data.location, node)) {
                        return Step::fail("PlaySoundDescriptorWithHandle() is refused");
                    }
                    break;
                }
                state.last = nextID();
                state.isWaiting = true;
                return Step::next();
            }

            // the game makes sounds of its own meanwhile: one of those in between has to be this call's
            for (auto id = state.first + 1; id < state.last; ++id) {
                RE::BSSoundHandle handle;
                handle.soundID = id;
                if (!handle.IsPlaying() || !findBySound(manager->soundMap, id)) {
                    continue;
                }
                if (follows) {
                    auto object = findBySound(manager->movingRefrMap, id);
                    for (int depth = 0; object && object != reinterpret_cast<std::uintptr_t>(node) && depth < 64; ++depth) {
                        object = REL::guarded_read<std::uintptr_t>(object + offsetof(RE::NiAVObject, parent)).value_or(0);
                    }
                    if (object != reinterpret_cast<std::uintptr_t>(node)) {
                        continue;
                    }
                }
                ctx.note(std::string(name), std::format("sound {}{}", id, follows ? ", on the player's 3D" : ""));
                handle.Stop();
                state.isWaiting = false;
                ++state.call;
                return Step::next();
            }
            if (state.last <= state.first + 1) {
                return Step::fail(std::format("{} makes no sound", name));
            }
            return Step::next();
        });

    // ScriptedMusicState by RTTI, and its Remove(): the probe puts in a music type that isn't there, and Remove takes out that one
    REBENCH_PROBE("S3", "scripted-music", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "TESAudio::ScriptedMusicState is the engine's object, and Remove() takes out the music type the probe added, no other",
        },
        [](Context& ctx) -> Step {
            auto* music = RE::TESAudio::ScriptedMusicState::GetSingleton();
            if (const auto name = className(music); !name.contains("ScriptedMusicState")) {
                return Step::fail(std::format("it is a {}", name));
            }
            auto& types = music->currentTypes;
            const auto before = types.size();
            ctx.note("types", std::to_string(before));
            if (before > 64) {
                return Step::fail("the music types don't read right");
            }
            for (auto* type : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSMusicType>()) {
                if (!type || type->typeStatus != RE::BSIMusicTrack::MUSIC_STATUS::kInactive || std::ranges::find(types, type) != types.end()) {
                    continue;
                }
                ctx.note("added", std::format("{:08X}", type->GetFormID()));
                types.push_back(type);
                music->Remove(type);
                return types.size() == before && std::ranges::find(types, type) == types.end() ? Step::pass() : Step::fail("Remove() leaves it in");
            }
            return Step::fail("no idle music type to add");
        });

#ifdef ENABLE_FALLOUT_VR
    // The call sites of the equip and item sounds still call what VRHookSites says: false for one a mod has redirected
    REBENCH_PROBE("S3", "equip-sound-sites", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "VRHookSites' equip, unequip and item sound calls are the game's own (one that another mod redirected fails)",
        },
        [](Context& ctx) -> Step {
            using namespace RE::VRHookSites;
            const std::pair<std::string_view, CallSite> sites[]{
                { "EquipSound1", EquipSound1 },
                { "EquipSound2", EquipSound2 },
                { "UnequipSound1", UnequipSound1 },
                { "UnequipSound2", UnequipSound2 },
                { "FastEquipSound", FastEquipSound },
                { "PlayerItemSound", PlayerItemSound },
            };
            std::string wrong;
            for (const auto& [name, site] : sites) {
                if (!site.Verify()) {
                    wrong += std::format("{} ", name);
                }
            }
            ctx.note("sites", std::to_string(std::size(sites)));
            return wrong.empty() ? Step::pass() : Step::fail("not the game's own call: " + wrong);
        });
#endif
}
