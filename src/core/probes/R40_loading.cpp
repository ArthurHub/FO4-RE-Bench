// What the readers of a plugin's records leave in the forms, seen while the game loads its plugins: no scene is needed.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BGSMod.h"
#include "RE/Bethesda/BSFixedString.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/TESFile.h"
#include "RE/Bethesda/TESForms.h"

#include "core/probes/R40_common.h"
#include "core/probes/R40_table.h"

namespace re_bench::probe::r40
{
    namespace
    {
        using Rows = std::vector<re::EffectRow>;

        /**
         * A chunk's name as the file has it: its four letters in the order they are read.
         */
        constexpr std::uint32_t chunk(const char (&a_name)[5])
        {
            std::uint32_t id = 0;
            for (int i = 3; i >= 0; --i) {
                id = id << 8 | static_cast<std::uint8_t>(a_name[i]);
            }
            return id;
        }

        std::uint32_t chunkOf(const RE::TESFile& a_file)
        {
            return static_cast<std::uint32_t>(a_file.currentchunkID.underlying());
        }

        std::string string(const char* a_text)
        {
            return a_text ? a_text : "";
        }

        // ------------------------------------------------------------------------------------------------------------ texts

        /**
         * A text a chunk was read into: as long as the chunk where the file has the texts itself, and some text where the chunk is the number
         * of one in the string tables, unless that number is 0.
         */
        void judgeText(EffectTally& a_tally, const RE::TESFile& a_file, const std::uint32_t a_size, const std::string& a_before, const std::string& a_after)
        {
            if (a_file.IsDelocalized()) {
                a_tally.check(a_size == 4, [&] {
                    return std::format("a chunk of {} bytes for the number of a text", a_size);
                });
            } else if (a_size != 0) {
                a_tally.check(a_after.size() < a_size, [&] {
                    return std::format("a text of {} letters from a chunk of {} bytes", a_after.size(), a_size);
                });
            }
            if (!a_after.empty() && a_after != a_before) {
                a_tally.changed();
            }
        }

        Rows textRows()
        {
            return {
                row("BGSLocalizedStringIL::LoadChunk",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* result = arg<const RE::BSFixedStringCS>(a_call, 0);
                        const auto* file = arg<const RE::TESFile>(a_call, 1);
                        return [result, file, size = file->actualChunkSize, before = string(result->c_str())](const Call&, EffectTally& a_tally) {
                            judgeText(a_tally, *file, size, before, string(result->c_str()));
                        };
                    }),
                // the description keeps where its chunk is, from which its text is read later
                row("TESDescription::LoadDescriptionData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* description = arg<const RE::TESDescription>(a_call, 0);
                        const auto* file = arg<const RE::TESFile>(a_call, 1);
                        if (!description || !file) {
                            return {};
                        }
                        const auto before = description->fileOffset;
                        return [description, before, record = file->fileoffset, place = file->GetOffsetChunk()](const Call&, EffectTally& a_tally) {
                            a_tally.became("the record's place", before, description->fileOffset, record);
                            a_tally.check(description->chunkOffset == place, [&] {
                                return std::format("the chunk is at {:X} and {:X} was kept", place, description->chunkOffset);
                            });
                        };
                    }),
            };
        }

        // ----------------------------------------------------------------------------------------------------------- models

        Rows modelRows()
        {
            return {
                row("TESModel::LoadFlags",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* model = arg<const RE::TESModel>(a_call, 0);
                        return [model, before = model->flags, path = string(model->model.c_str())](const Call&, EffectTally& a_tally) {
                            a_tally.check(path == model->model.c_str(), "the path changed");
                            if (model->flags != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("TESModel::LoadModelChildDataChunkIntoArrays",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* textures = arg<const RE::BSResource::ID* const>(a_call, 0);
                        const auto* count = arg<const std::uint8_t>(a_call, 1);
                        const auto* srgb = arg<const std::uint8_t>(a_call, 2);
                        return [=, before = *textures](const Call&, EffectTally& a_tally) {
                            a_tally.check(*srgb <= *count && (*count == 0 || *textures), [&] {
                                return std::format("{} textures, {} of them sRGB, and the list is {}", *count, *srgb, *textures ? "there" : "missing");
                            });
                            if (*count > 0 && *textures != before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ---------------------------------------------------------------------------------------------------------- records

        /**
         * A form has its record's ID, a type, the record's flags with a few of its own, and the file as its last source.
         */
        Judge judgeForm(const RE::TESForm* a_form, const RE::TESFile* a_file)
        {
            return [a_form, a_file, before = a_form->formID](const Call&, EffectTally& a_tally) {
                constexpr std::uint32_t KEPT = 0x604008;
                const auto& record = a_file->currentform;
                a_tally.became("the form's ID", before, a_form->formID, record.formID);
                a_tally.check(std::to_underlying(a_form->GetFormType()) != 0 && ((a_form->formFlags ^ record.flags) & ~KEPT) == 0, [&] {
                    return std::format("type {}, flags {:X} of a record with {:X}", std::to_underlying(a_form->GetFormType()), a_form->formFlags, record.flags);
                });
                const auto* source = a_form->GetFile();
                a_tally.check(source && std::strcmp(source->filename, a_file->filename) == 0, "the form's last source isn't the file");
            };
        }

        /**
         * Whether memory starts as a record's data does: with a chunk's name of capital letters, digits or an underscore.
         */
        bool startsWithChunk(const char* a_data)
        {
            return a_data && std::all_of(a_data, a_data + 4, [](const char a_letter) {
                return std::isupper(static_cast<unsigned char>(a_letter)) || std::isdigit(static_cast<unsigned char>(a_letter)) || a_letter == '_';
            });
        }

        /**
         * The first bytes of a record's buffer and its size, to tell one record's from the one before in the same place.
         */
        std::string startOf(const RE::TESFile& a_file)
        {
            const auto* data = a_file.decompressedFormBuffer;
            const auto size = a_file.decompressedFormBufferSize;
            return data ? std::format("{}:{}", size, std::string_view(data, std::min<std::size_t>(size, 64))) : std::string();
        }

        /**
         * The first bytes of the current chunk, read from the plugin's file apart from the game's own reading. Empty for a compressed record.
         */
        std::string chunkFromDisk(const RE::TESFile& a_file, const std::size_t a_size)
        {
            constexpr std::uint32_t COMPRESSED = 0x40000;
            constexpr std::uint32_t RECORD_HEADER = 0x18;
            constexpr std::uint32_t CHUNK_HEADER = 6;
            if ((a_file.currentform.flags & COMPRESSED) != 0) {
                return {};
            }
            std::ifstream stream(std::string("Data\\") + a_file.filename, std::ios::binary);
            stream.seekg(static_cast<std::streamoff>(a_file.fileoffset) + a_file.formoffset + RECORD_HEADER + CHUNK_HEADER);
            std::string bytes(a_size, '\0');
            stream.read(bytes.data(), static_cast<std::streamsize>(a_size));
            return stream ? bytes : std::string();
        }

        Rows recordRows()
        {
            return {
                row("TESFile::LoadForm",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        return judgeForm(arg<const RE::TESForm>(a_call, 1), arg<const RE::TESFile>(a_call, 0));
                    }),
                row("TESForm::LoadForm",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        return judgeForm(arg<const RE::TESForm>(a_call, 0), arg<const RE::TESFile>(a_call, 1));
                    }),
                // a record that isn't compressed gets no buffer
                row("TESFile::DecompressCurrentForm",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* file = arg<const RE::TESFile>(a_call, 0);
                        constexpr std::uint32_t COMPRESSED = 0x40000;
                        const bool isCompressed = (file->currentform.flags & COMPRESSED) != 0;
                        return [file, isCompressed, before = file->decompressedFormBuffer, start = startOf(*file)](const Call&, EffectTally& a_tally) {
                            const auto* data = file->decompressedFormBuffer;
                            if (!isCompressed) {
                                a_tally.check(data == before, "a record that isn't compressed got a buffer");
                            } else if (data && file->decompressedFormBufferSize >= 6) {
                                a_tally.check(startsWithChunk(data), "the buffer doesn't start with a chunk's name");
                                if (startOf(*file) != start) {
                                    a_tally.changed();
                                }
                            }
                        };
                    }),
                // the first bytes of the chunk are what the caller asked for, read from the file once more
                row("TESForm::LoadData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* file = arg<const RE::TESFile>(a_call, 1);
                        const auto* data = arg<const char>(a_call, 2);
                        const auto size = std::min<std::size_t>(static_cast<std::uint16_t>(a_call.args[3]), file->actualChunkSize);
                        if (!data || size == 0) {
                            return {};
                        }
                        return [data, before = std::string(data, size), wanted = chunkFromDisk(*file, size)](const Call&, EffectTally& a_tally) {
                            if (wanted.size() != before.size()) {
                                return;
                            }
                            const std::string_view after(data, before.size());
                            a_tally.check(after == wanted, "the bytes aren't the chunk's in the file");
                            if (after != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                // one effect more for a chunk that names one, and none for the others
                row("MagicItem::LoadEffectItemList",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* item = arg<const RE::MagicItem>(a_call, 0);
                        const auto* file = arg<const RE::TESFile>(a_call, 1);
                        const bool isEffect = chunkOf(*file) == chunk("EFID");
                        return [item, isEffect, before = item->listOfEffects.size()](const Call&, EffectTally& a_tally) {
                            const auto after = item->listOfEffects.size();
                            a_tally.check(after == before || (isEffect && after == before + 1), [&] {
                                return std::format("{} effects before and {} after a chunk that names {}", before, after, isEffect ? "one" : "none");
                            });
                            if (after > before) {
                                const auto* effect = item->listOfEffects.back();
                                a_tally.check(effect && effect->effectSetting, "the new effect has no setting");
                                a_tally.changed();
                            }
                        };
                    }),
                row("BGSMod::Template::Items::Load",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* templates = arg<const RE::BGSMod::Template::Items>(a_call, 0);
                        return [templates, before = templates->items.size()](const Call&, EffectTally& a_tally) {
                            for (const auto* one : templates->items) {
                                a_tally.check(one && one->parentTemplate == templates, "a template of the list belongs to another");
                            }
                            if (templates->items.size() > before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all([] {
                Rows every;
                for (auto part : { textRows, modelRows, recordRows }) {
                    for (auto& one : part()) {
                        every.push_back(std::move(one));
                    }
                }
                return every;
            }());
            return all;
        }

        REBENCH_PROBE("R40", "loading-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what reading the plugins' records left in forms, models, names and effects while the game loaded",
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
