// The VR: checked sweep, area files (the save group): the save system's change map and form ID map on a stimpak of the
// probe's own, checked through the engine's own readers, and a sound handle's volume read back from the engine's sound.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>

#include "REL/Guarded.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_files
{
    namespace
    {
        constexpr std::uint32_t STIMPAK = 0x23736;
        // CHANGE_TYPE::kFormFlags, a change every form records
        constexpr std::uint32_t FORM_FLAGS_CHANGE = 1;
        constexpr std::uint32_t ALL_CHANGES = 0xFFFFFFFF;
        // TESForm's formFlags bit 14: ShouldAddChanges (VR 0xD26740) records nothing for such a form
        constexpr std::uint32_t TEMPORARY_FLAG = 1u << 14;
        // a plugin form ID (index 01): SetNumericID gives it to the form ID map; 00 and FF IDs are coded without it
        constexpr std::uint32_t PLUGIN_FORM_ID = 0x01000F99;
        // a created form ID: AddFormID gives it back as it is (TESDataHandler::IsFormIDCreated, >= 0xFF000000)
        constexpr std::uint32_t CREATED_FORM_ID = 0xFF000F99;
        // BGSSaveLoadGame's form ID map: SetNumericID / GetNumericID add it to the singleton (OG 1527703 / 915982 +0x2B8,
        // NG and AE 2228200 / 2228199 +0x2B8, VR 0xD49AA0 / 0xD49A50 +0x488)
        constexpr std::uintptr_t FORM_ID_MAP_FLAT = 0x2B8;
        constexpr std::uintptr_t FORM_ID_MAP_VR = 0x488;
        // TESForm::AddChange, vtable slot 0x0D: `mov rax, rcx; mov rcx, [rip + BGSSaveLoadGame singleton]` on all four exes
        // (OG 132316, NG and AE 2193080, VR 0x159580)
        constexpr std::uint32_t ADD_CHANGE_SLOT = 0x0D;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no object" : "null";
        }

        /**
         * The engine's BGSSaveLoadGame::GetChange: whether the change map holds any of a_flags for the form. It reads the
         * map the game keeps (VR +0x520, flat +0x350) through CheckChangeFlags (OG 688165 / NG and AE 2227898 / VR 0xD26840).
         */
        bool hasChange(RE::BGSSaveLoadGame* a_game, RE::TESForm* a_form, std::uint32_t a_flags)
        {
            using func_t = bool (*)(RE::BGSSaveLoadGame*, RE::TESForm*, std::uint32_t);
            static REL::Relocation<func_t> func{ REL::RelocationID(688165, 2227898) };
            return func(a_game, a_form, a_flags);
        }

        /**
         * The singleton AddChange's own code loads: the global its `mov rcx, [rip + d]` at +3 names, read through a
         * reference's vtable. Null when the slot's code isn't that.
         */
        RE::BGSSaveLoadGame* singletonAddChangeUses(const RE::TESObjectREFR& a_reference)
        {
            const auto vtable = REL::guarded_read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(&a_reference));
            const auto code = vtable ? REL::guarded_read<std::uintptr_t>(*vtable + ADD_CHANGE_SLOT * sizeof(void*)) : std::nullopt;
            const auto bytes = code ? REL::guarded_read<std::array<std::uint8_t, 10>>(*code) : std::nullopt;
            constexpr std::array<std::uint8_t, 6> EXPECTED{ 0x48, 0x8B, 0xC1, 0x48, 0x8B, 0x0D };
            if (!bytes || !std::equal(EXPECTED.begin(), EXPECTED.end(), bytes->begin())) {
                return nullptr;
            }
            std::int32_t displacement = 0;
            std::memcpy(&displacement, bytes->data() + 6, sizeof(displacement));
            const auto global = *code + 10 + static_cast<std::intptr_t>(displacement);
            return REL::guarded_read<RE::BGSSaveLoadGame*>(global).value_or(nullptr);
        }

        /**
         * The three bytes of a BGSNumericIDIndex as SetNumericID stores them (VR 0xD49AEB: data1 bits 16-23, data2 bits
         * 8-15, data3 bits 0-7).
         */
        std::uint32_t indexValue(const RE::BGSNumericIDIndex& a_index)
        {
            return (static_cast<std::uint32_t>(a_index.data1) << 16) | (static_cast<std::uint32_t>(a_index.data2) << 8) | a_index.data3;
        }

        /**
         * The change map: AddChange records the form (GetChange sees it), ClearChanges(form ID) and RemoveChanges(form)
         * take it out again. RemoveChanges removes an entry only while it holds no saved data (VR 0xD269D4, NG 0xB6B55A),
         * which a change recorded this frame doesn't.
         */
        std::optional<std::string> checkChangeMap(Context& ctx, RE::BGSSaveLoadGame& a_game, RE::TESObjectREFR& a_reference)
        {
            const auto flags = a_reference.GetFormFlags();
            ctx.note("reference", std::format("{:08X}, flags {:08X}, changed when placed {}", a_reference.GetFormID(), flags, hasChange(&a_game, &a_reference, ALL_CHANGES)));
            if ((flags & TEMPORARY_FLAG) != 0) {
                return "the placed stimpak is temporary: the game records no changes for it";
            }
            if (!a_reference.AddChange(FORM_FLAGS_CHANGE) || !hasChange(&a_game, &a_reference, FORM_FLAGS_CHANGE)) {
                return "AddChange recorded no change the engine's GetChange sees";
            }
            a_game.ClearChanges(a_reference.GetFormID());
            if (hasChange(&a_game, &a_reference, ALL_CHANGES)) {
                return "ClearChanges left the form's changes";
            }
            if (!a_reference.AddChange(FORM_FLAGS_CHANGE) || !hasChange(&a_game, &a_reference, FORM_FLAGS_CHANGE)) {
                return "AddChange after ClearChanges recorded nothing";
            }
            a_game.RemoveChanges(&a_reference);
            if (hasChange(&a_game, &a_reference, ALL_CHANGES)) {
                return "RemoveChanges left the form's changes";
            }
            return std::nullopt;
        }

        /**
         * The form ID map: the index the tested SetNumericID stores for a plugin ID is what AddFormID gives for it, and
         * GetFormID gives the ID back for that index; a created ID passes AddFormID as it is.
         */
        std::optional<std::string> checkFormIdMap(Context& ctx, RE::BGSSaveLoadGame& a_game)
        {
            RE::BGSNumericIDIndex index;
            index.SetNumericID(PLUGIN_FORM_ID);
            const auto stored = indexValue(index);
            const auto back = index.GetNumericID();
            auto* map = reinterpret_cast<RE::BGSSaveLoadFormIDMap*>(reinterpret_cast<std::uintptr_t>(&a_game) + (REL::Module::IsVR() ? FORM_ID_MAP_VR : FORM_ID_MAP_FLAT));
            const auto added = map->AddFormID(PLUGIN_FORM_ID);
            const auto found = map->GetFormID(added);
            const auto created = map->AddFormID(CREATED_FORM_ID);
            ctx.note("form ID map",
                std::format("SetNumericID stored {:06X} (GetNumericID {:08X}); AddFormID {:X}, GetFormID {:08X}; created {:08X}", stored, back, added, found, created));
            if (back != PLUGIN_FORM_ID) {
                return "the tested SetNumericID / GetNumericID round trip failed: the map can't be compared";
            }
            if (added != stored || found != PLUGIN_FORM_ID) {
                return std::format("AddFormID gave {:X} where SetNumericID stored {:06X}, or GetFormID gave {:08X}", added, stored, found);
            }
            if (created != CREATED_FORM_ID) {
                return "AddFormID changed a created form ID";
            }
            return std::nullopt;
        }

        struct SaveMaps
        {
            RE::ObjectRefHandle handle;
        };

        /**
         * Places a stimpak, then on the next frame checks the singleton, the change map and the form ID map, and deletes
         * the stimpak.
         */
        Step saveMapsStep(Context& ctx)
        {
            auto& state = ctx.state<SaveMaps>();
            if (ctx.step() == 0) {
                auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                if (!object) {
                    return Step::fail("there is no stimpak");
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 100.0f;
                position.y += std::cos(player.data.angle.z) * 100.0f;
                state.handle = f4cf::game::placeInWorld(*object, position, 0.0f);
                const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the stimpak wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return Step::fail("the placed stimpak is gone");
            }
            const auto finish = [&](Step a_outcome) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
                state = {};
                return a_outcome;
            };
            auto* game = RE::BGSSaveLoadGame::GetSingleton();
            const auto rtti = className(reference.get());
            auto* used = rtti == "TESObjectREFR" ? singletonAddChangeUses(*reference) : nullptr;
            ctx.note("singleton", std::format("{:X}, AddChange's {:X} ({})", reinterpret_cast<std::uintptr_t>(game), reinterpret_cast<std::uintptr_t>(used), rtti));
            if (!game || game != used) {
                return finish(Step::fail("GetSingleton isn't the object TESForm::AddChange's code loads"));
            }
            if (auto error = checkChangeMap(ctx, *game, *reference)) {
                return finish(Step::fail(*error));
            }
            if (auto error = checkFormIdMap(ctx, *game)) {
                return finish(Step::fail(*error));
            }
            return finish(Step::pass("the singleton is AddChange's; ClearChanges and RemoveChanges empty the change map; AddFormID and GetFormID agree with SetNumericID"));
        }
    }

    REBENCH_PROBE("Sweep", "files-save-maps", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSSaveLoadGame::GetSingleton is the global TESForm::AddChange loads; ClearChanges / RemoveChanges take a placed "
                           "stimpak's recorded change out (the engine's GetChange); the form ID map's AddFormID / GetFormID match "
                           "BGSNumericIDIndex::SetNumericID's index",
        },
        saveMapsStep);

    namespace
    {
        constexpr auto LOOP_SOUND = "UIPipBoyHumLP";
        // hundredths of a decibel: 60 dB down, which nobody hears
        constexpr std::uint16_t QUIET = 6000;
        constexpr float FIRST_VOLUME = 0.37f;
        constexpr float SECOND_VOLUME = 0.81f;
        constexpr float TOLERANCE = 0.005f;
        constexpr std::uint32_t WAIT_FRAMES = 300;

        using Sound = std::shared_ptr<RE::BSSoundHandle>;

        /**
         * A sound handle that stops and gives back its sound when the probe ends, however it ends.
         */
        Sound makeSound()
        {
            return Sound(new RE::BSSoundHandle(), [](RE::BSSoundHandle* a_handle) {
                a_handle->Stop();
                a_handle->Release();
                delete a_handle;
            });
        }

        /**
         * The BSGameSound the audio manager's sound map holds for a sound ID, 0 without one. Only the audio thread uses
         * the map, without a lock, so this reads its memory guarded (as S3/handle-settings does).
         */
        std::uintptr_t gameSoundOf(const std::uint32_t a_soundID)
        {
            const auto base = reinterpret_cast<std::uintptr_t>(&RE::BSAudioManager::GetSingleton()->soundMap);

            struct Entry
            {
                std::uint32_t key;
                std::uintptr_t value;
                std::uintptr_t next;
            };

            static_assert(sizeof(Entry) == 0x18);
            const auto capacity = REL::guarded_read<std::uint32_t>(base + 0x0C).value_or(0);
            const auto entries = REL::guarded_read<std::uintptr_t>(base + 0x28).value_or(0);
            if (!entries || capacity > 0x10000) {
                return 0;
            }
            for (std::uint32_t i = 0; i < capacity; ++i) {
                const auto entry = REL::guarded_read<Entry>(entries + i * sizeof(Entry));
                if (entry && entry->next && entry->key == a_soundID) {
                    return entry->value;
                }
            }
            return 0;
        }

        /**
         * The volume the engine's sound holds: BSGameSound::SetVolume stores it clamped at +0xA4 on all four exes (OG
         * 1045154, NG and AE 2267470, VR 0x1B71EB0), as S3/handle-settings reads it after FadeVolume.
         */
        std::optional<float> gameSoundVolume(const RE::BSSoundHandle& a_handle)
        {
            const auto sound = gameSoundOf(a_handle.soundID);
            return sound ? REL::guarded_read<float>(sound + 0xA4) : std::nullopt;
        }

        struct VolumeState
        {
            enum class Phase : std::uint8_t
            {
                Start,
                Playing,
                First,
                Second,
            };

            Phase phase = Phase::Start;
            std::uint32_t since = 0;
            Sound sound = makeSound();
        };

        /**
         * SetVolume posts the audio manager's volume message (BSAudioManager::SetVolume, OG 346006: the volume times 1000);
         * the audio thread's BSGameSound::SetVolume then stores it. Two volumes, each awaited on the engine's sound.
         */
        Step volumeStep(Context& ctx)
        {
            using Phase = VolumeState::Phase;
            auto& state = ctx.state<VolumeState>();
            auto& handle = *state.sound;
            if (state.phase == Phase::Start) {
                RE::BSSoundHandle empty;
                if (empty.SetVolume(0.5f)) {
                    return Step::fail("SetVolume accepts an empty handle");
                }
                if (!RE::BSAudioManager::GetSingleton()->GetSoundHandle(handle, RE::BGSAudio::GetSoundDescriptor(LOOP_SOUND), 0.0f, 0x10) || !handle.SetStaticAttenuation(QUIET) ||
                    !handle.Play()) {
                    return Step::fail("no sound to play");
                }
                state.phase = Phase::Playing;
                return Step::next();
            }
            if (++state.since > WAIT_FRAMES) {
                return Step::fail(std::format("phase {}: the engine's sound didn't get there within {} frames", static_cast<int>(state.phase), WAIT_FRAMES));
            }
            const auto volume = gameSoundVolume(handle);
            if (!volume || !handle.IsPlaying()) {
                return Step::next();
            }
            switch (state.phase) {
            case Phase::Playing:
                ctx.note("volume before", std::format("{:.3f}", *volume));
                if (!handle.SetVolume(FIRST_VOLUME)) {
                    return Step::fail("SetVolume returned false for a playing sound");
                }
                state.phase = Phase::First;
                state.since = 0;
                return Step::next();
            case Phase::First:
                if (std::abs(*volume - FIRST_VOLUME) > TOLERANCE) {
                    return Step::next();
                }
                ctx.note("first", std::format("{:.3f} after {} frames", *volume, state.since));
                handle.SetVolume(SECOND_VOLUME);
                state.phase = Phase::Second;
                state.since = 0;
                return Step::next();
            case Phase::Second:
                if (std::abs(*volume - SECOND_VOLUME) > TOLERANCE) {
                    return Step::next();
                }
                ctx.note("second", std::format("{:.3f} after {} frames", *volume, state.since));
                return Step::pass(std::format("the engine's sound took {} and {}", FIRST_VOLUME, SECOND_VOLUME));
            case Phase::Start:
                break;
            }
            return Step::fail("no such phase");
        }
    }

    REBENCH_PROBE("Sweep", "files-sound-volume", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 1000,
            .description = "BSSoundHandle::SetVolume on a quiet UI loop of the probe's own: the engine's BSGameSound holds 0.37, then 0.81; an empty handle refuses it",
        },
        volumeStep);
}
