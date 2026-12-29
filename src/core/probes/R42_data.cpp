// What the engine's own calls write into a save, read from it and from the game's files, and what they change in references and actors.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSBaseAliases.h"
#include "RE/Bethesda/BGSLoadGameBuffer.h"
#include "RE/Bethesda/BGSPlayerMusicChanger.h"
#include "RE/Bethesda/BGSSaveGameBuffer.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSLock.h"
#include "RE/Bethesda/BSSystemFile.h"
#include "RE/Bethesda/TESFile.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/NetImmerse/NiController.h"
#include "RE/NetImmerse/NiStream.h"

#include "core/probes/R42_common.h"

namespace re_bench::probe::r42
{
    namespace
    {
        // ---- saves

        // a form ID takes three bytes of a save
        constexpr std::size_t FORM = 3;

        struct Count
        {
            std::uint32_t value;
            std::size_t bytes;
        };

        /**
         * A count as a save keeps it: the two low bits of its first byte say how many bytes it has.
         */
        Count countAt(const RE::BGSSaveGameBuffer* a_buffer, const std::size_t a_place)
        {
            const auto kind = readAt<std::uint8_t>(a_buffer->buffer, a_place) & 3;
            if (kind == 0) {
                return { static_cast<std::uint32_t>(readAt<std::uint8_t>(a_buffer->buffer, a_place) >> 2), 1 };
            }
            if (kind == 1) {
                return { static_cast<std::uint32_t>(readAt<std::uint16_t>(a_buffer->buffer, a_place) >> 2), 2 };
            }
            return { readAt<std::uint32_t>(a_buffer->buffer, a_place) >> 2, 4 };
        }

        /**
         * How many forms the engine lists as changed and not loaded: the room of its map less the places that are free.
         */
        std::uint32_t changedForms()
        {
            static REL::Relocation<std::uint32_t*> room{ REL::RelocationID(1406602, 2661394) };
            static REL::Relocation<std::uint32_t*> free{ REL::RelocationID(725724, 2661395) };
            return *room - *free;
        }

        Rows saveRows()
        {
            return {
                row("ExtraAliasInstanceArray::SaveGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* extra = arg<RE::ExtraAliasInstanceArray>(a_call, 0);
                        const auto* buffer = arg<RE::BGSSaveGameBuffer>(a_call, 1);
                        return [extra, buffer, from = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            const auto made = countAt(buffer, from);
                            const auto aliases = extra->aliasArray.size();
                            a_tally.check(made.value == aliases, [&] {
                                return std::format("{} aliases are written of {}", made.value, aliases);
                            });
                            // each has its quest and its alias's number
                            constexpr std::size_t EACH = FORM + 4;
                            const auto wrote = buffer->bufferPosition - from;
                            const bool whole = made.value == aliases && wrote == made.bytes + made.value * EACH;
                            a_tally.check(whole, [&] {
                                return std::format("{} bytes are written for {} aliases", wrote, made.value);
                            });
                            for (std::uint32_t i = 0; whole && i < made.value; ++i) {
                                const auto number = readAt<std::uint32_t>(buffer->buffer, from + made.bytes + i * EACH + FORM);
                                const auto* alias = extra->aliasArray[i].alias;
                                a_tally.check(number == (alias ? alias->aliasID : 0xFFFFFFFF), [&] {
                                    return std::format("the alias {} is written with the number {}", i, number);
                                });
                                a_tally.changed();
                            }
                        };
                    }),
                row("ExtraKeywords::SaveGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* extra = arg<RE::ExtraKeywords>(a_call, 0);
                        const auto* buffer = arg<RE::BGSSaveGameBuffer>(a_call, 1);
                        return [extra, buffer, from = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            std::uint32_t wanted = 0;
                            for (const auto& one : extra->keywordOverrides) {
                                wanted += one.keyword ? 1 : 0;
                            }
                            const auto made = countAt(buffer, from);
                            const auto wrote = buffer->bufferPosition - from;
                            a_tally.check(made.value == wanted, [&] {
                                return std::format("{} keywords are written of {}", made.value, wanted);
                            });
                            a_tally.check(wrote >= made.bytes + made.value * FORM, [&] {
                                return std::format("{} bytes are too few for {} keywords", wrote, made.value);
                            });
                            if (made.value > 0) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("ExtraTextDisplayData::SaveGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* extra = arg<RE::ExtraTextDisplayData>(a_call, 0);
                        const auto* buffer = arg<RE::BGSSaveGameBuffer>(a_call, 1);
                        return [extra, buffer, from = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            const auto wrote = buffer->bufferPosition - from;
                            // the message, the quest and the owner's number
                            a_tally.check(wrote >= FORM * 2 + 4, [&] {
                                return std::format("only {} bytes are written", wrote);
                            });
                            const auto owner = readAt<std::int32_t>(buffer->buffer, from + FORM * 2);
                            a_tally.check(owner == extra->ownerInstance.underlying(), [&] {
                                return std::format("the owner is written as {}, not {}", owner, extra->ownerInstance.underlying());
                            });
                            a_tally.changed();
                        };
                    }),
                row("TESForm::SaveGameUnloadedFormData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* buffer = arg<RE::BGSSaveGameBuffer>(a_call, 0);
                        return [buffer, from = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            const auto made = countAt(buffer, from);
                            const auto wrote = buffer->bufferPosition - from;
                            const auto listed = changedForms();
                            a_tally.check(wrote == made.bytes + made.value * FORM && made.value == listed, [&] {
                                return std::format("{} bytes are written for {} forms, and {} are listed", wrote, made.value, listed);
                            });
                            if (made.value > 0) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BGSRefAliasInstanceData::LoadGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* entry = arg<RE::BGSRefAliasInstanceData>(a_call, 0);
                        const auto* buffer = arg<RE::BGSLoadGameBuffer>(a_call, 1);
                        return [entry, buffer, from = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            a_tally.check(buffer->bufferPosition >= from + FORM + 4, [&] {
                                return std::format("it reads {} bytes", buffer->bufferPosition - from);
                            });
                            if (!entry->quest || !entry->alias) {
                                // the quest is of a plugin that is gone
                                return;
                            }
                            const auto saved = readAt<std::uint32_t>(buffer->buffer, from + FORM);
                            a_tally.check(entry->alias->owningQuest == entry->quest && entry->alias->aliasID == saved, [&] {
                                return std::format("it finds the alias {} for the saved number {}, or one of another quest", entry->alias->aliasID, saved);
                            });
                            a_tally.changed();
                        };
                    }),
                row("BGSPlayerMusicChanger::Revert",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(at<const void*>(arg<void>(a_call, 0), 0x18));
                        },
                        [](const void*, const void* a_after, const Call&) {
                            return a_after == nullptr;
                        },
                        "the changer keeps its track")),
            };
        }

        // ---- files

        Rows fileRows()
        {
            return {
                row("TESFile::SetDependenciesChecked",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* file = arg<RE::TESFile>(a_call, 0);
                        // the function gets the list of the masters itself when the file hasn't it yet
                        const auto checkedMasters = [file] {
                            std::uint32_t found = 0;
                            for (std::uint32_t i = 0; file->masterPtrs && i < file->masterCount; ++i) {
                                found += file->masterPtrs[i] && file->masterPtrs[i]->IsChecked() ? 1 : 0;
                            }
                            return found;
                        };
                        // a file of a version the game doesn't know is answered with true and leaves its masters as they are
                        const float version = at<float>(file, 0x328);
                        if (version > (REL::Module::IsNG() ? 1.0F : 0.95F)) {
                            return {};
                        }
                        return [file, checkedMasters, before = checkedMasters()](const Call& a_done, EffectTally& a_tally) {
                            if (!answer(a_done) || file->masterCount == 0) {
                                return;
                            }
                            const auto now = checkedMasters();
                            a_tally.check(file->masterPtrs && now == file->masterCount, [&] {
                                return std::format("true is answered with {} of {} masters checked", now, file->masterCount);
                            });
                            if (now > before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSStream::Load",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* stream = arg<RE::BSStream>(a_call, 0);
                        return [stream, before = stream->topObjects.size()](const Call& a_done, EffectTally& a_tally) {
                            if (!answer(a_done)) {
                                return;
                            }
                            const auto now = stream->topObjects.size();
                            a_tally.check(now > 0 && stream->topObjects[0], [&] {
                                return std::format("true is answered with {} objects read", now);
                            });
                            if (before != now) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSSystemFileStreamer::Streamer::WaitOnSignalCount",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* signal = arg<volatile std::uint32_t>(a_call, 1);
                        return [signal, before = std::uint32_t{ *signal }](const Call& a_done, EffectTally& a_tally) {
                            const auto wanted = number<std::uint32_t>(a_done, 2);
                            const std::uint32_t now = *signal;
                            a_tally.check(now >= wanted, [&] {
                                return std::format("it returns at {} of {}", now, wanted);
                            });
                            if (before < wanted) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ---- references and actors

        namespace eyes
        {
            // the faces that are tracked, in lists of the same order: a count, handles, how long each keeps its target, and the targets
            constexpr std::size_t HANDLES = 0x10;
            constexpr std::size_t TIMES = 0x90;
            constexpr std::size_t LOCK = 0x1C8;
            constexpr std::size_t TARGETS = 0x1D0;
            constexpr std::uint32_t MOST = 30;

            std::uintptr_t all()
            {
                static REL::Relocation<std::uintptr_t> data{ REL::VariantID(786724, 2694184, 0x5ABDFE0, 4801476) };
                return data.address();
            }

            const void* list()
            {
                return reinterpret_cast<const void*>(all());
            }

            RE::BSSpinLock& lock()
            {
                return at<RE::BSSpinLock>(list(), LOCK);
            }

            /**
             * The place of a handle in the lists. Its caller holds the lock.
             */
            std::optional<std::uint32_t> find(const std::uint32_t a_handle)
            {
                const auto count = (std::min)(at<std::uint32_t>(list(), 0), MOST);
                for (std::uint32_t i = 0; i < count; ++i) {
                    if (at<std::uint32_t>(list(), HANDLES + i * 4) == a_handle) {
                        return i;
                    }
                }
                return std::nullopt;
            }

            /**
             * A value of a handle's face, or nothing for one that isn't tracked.
             */
            template <class T>
            std::optional<T> read(const std::uint32_t a_handle, const std::size_t a_values)
            {
                const std::scoped_lock held{ lock() };
                const auto place = find(a_handle);
                return place ? std::optional(at<T>(list(), a_values + *place * sizeof(T))) : std::nullopt;
            }
        }

        Rows actorRows()
        {
            return {
                row(
                    "EyeTrackingService::TrackTargetFor",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto handle = number<std::uint32_t>(a_call, 0);
                        const auto before = eyes::read<float>(handle, eyes::TIMES);
                        if (!before) {
                            return {};
                        }
                        return [handle, before](const Call& a_done, EffectTally& a_tally) {
                            // the eyes' own update counts it down on another thread
                            const auto now = eyes::read<float>(handle, eyes::TIMES);
                            if (now && *now <= a_done.floats[0] && *now > a_done.floats[0] - 0.2F && differs(*before, *now)) {
                                a_tally.check(true, "");
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThisFloats),
                row("EyeTrackingService::ChangeEyeTarget",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto handle = number<std::uint32_t>(a_call, 0);
                        const auto before = eyes::read<const void*>(handle, eyes::TARGETS);
                        if (!before) {
                            return {};
                        }
                        return [handle, before, wanted = *arg<const void*>(a_call, 1)](const Call&, EffectTally& a_tally) {
                            // another thread may have given it the next one by now
                            const auto now = eyes::read<const void*>(handle, eyes::TARGETS);
                            if (now && *now == wanted && *before != wanted) {
                                a_tally.check(true, "");
                                a_tally.changed();
                            }
                        };
                    }),
                row(
                    "TESObjectREFR::SetSequencePosition",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* manager = arg<RE::NiControllerManager>(a_call, 1);
                        const auto* name = arg<char>(a_call, 2);
                        const RE::NiControllerSequence* sequence = nullptr;
                        for (std::uint32_t i = 0; manager && name && i < manager->sequenceArray.size(); ++i) {
                            const auto* one = manager->sequenceArray[static_cast<std::uint16_t>(i)].get();
                            if (one && !sequence && std::strcmp(one->name.c_str(), name) == 0) {
                                sequence = one;
                            }
                        }
                        const float before = sequence ? sequence->weightedLastTime : 0.0F;
                        return [sequence, before](const Call& a_done, EffectTally& a_tally) {
                            if (!answer(a_done)) {
                                // so it is without 3D too
                                return;
                            }
                            // the sequence is switched on for the one update, and off again
                            a_tally.check(sequence && sequence->state.underlying() == 0, "true is answered without such a sequence, or it goes on");
                            if (sequence && differs(before, sequence->weightedLastTime)) {
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThreeIntsFloat),
                row("Actor::GetAttackArray",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        // its size stands at the same place for any kind of element
                        const auto* attacks = arg<RE::BSScrapArray<std::byte>>(a_call, 1);
                        return [attacks, before = attacks->size()](const Call& a_done, EffectTally& a_tally) {
                            const auto now = attacks->size();
                            a_tally.check(answer(a_done) ? now > 0 : now == before, [&] {
                                return std::format("{} is answered, and {} attacks are {}", answer(a_done), before, now);
                            });
                            if (now > before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row(
                    "Actor::UpdateLowMovement",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* actor = arg<RE::Actor>(a_call, 0);
                        return [actor, before = actor->data.location](const Call& a_done, EffectTally& a_tally) {
                            const auto now = actor->data.location;
                            const float far_ = (now - before).Length();
                            // an actor whose path leads through a door is in another cell's coordinates after it
                            if (far_ > 0.01F && far_ < 2000.0F * (std::max)(a_done.floats[0], 0.05F)) {
                                a_tally.check(true, "");
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThisFloats),
                row("BGSScene::CopyInheritedPhasesAndActions",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        constexpr std::uint32_t COPIED = 0x800;
                        const auto* scene = arg<RE::BGSScene>(a_call, 0);
                        const auto* from = at<const RE::BGSScene*>(scene, 0xB0);
                        if (!from || (at<std::uint32_t>(scene, 0x28) & COPIED) != 0) {
                            return {};
                        }
                        // the template's phases that are marked to be inherited and aren't in the scene yet
                        std::uint32_t inherited = 0;
                        for (const auto* phase : from->phases) {
                            const bool marked = phase && (at<std::uint8_t>(phase, 0x10) & 5) == 5;
                            inherited += marked && std::ranges::find(scene->phases, phase) == scene->phases.end() ? 1 : 0;
                        }
                        return [scene, inherited, before = scene->phases.size()](const Call&, EffectTally& a_tally) {
                            a_tally.check((at<std::uint32_t>(scene, 0x28) & COPIED) != 0, "the scene isn't marked as filled");
                            a_tally.check(scene->phases.size() == before + inherited, [&] {
                                return std::format("{} phases and {} inherited are {}", before, inherited, scene->phases.size());
                            });
                            if (inherited > 0) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all(together(saveRows, fileRows, actorRows));
            return all;
        }

        REBENCH_PROBE("R42", "data-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls write into saves, read from files and change in actors: run it after a save, a load, a talk and a fight",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& a_ctx) -> Step {
                return watches().judge(a_ctx);
            });
    }
}
