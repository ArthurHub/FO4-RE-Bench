// What the engine's readers make of one record of the main plugin, against the record's bytes and the form the game made of it.

#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <thread>

#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESFile.h"
#include "RE/Bethesda/TESForms.h"

#include "core/probes/R40_common.h"

namespace re_bench::probe::r40
{
    namespace
    {
        /**
         * The object the probe reads again, with what its record in the main plugin has: a name, a model with textures, a value and a weight.
         */
        struct Chosen
        {
            RE::TESObjectMISC* form = nullptr;
            std::string path;
            std::int32_t value = 0;
            float weight = 0.0F;
        };

        /**
         * The first object only the main plugin has, or else the first one a mod left the model, the value and the weight of: such a mod
         * most often puts a tag before the name.
         */
        Chosen choose(std::size_t& a_seen)
        {
            Chosen chosen;
            for (const auto& [id, record] : r38::readMainPlugin("MISC")) {
                auto* form = RE::TESForm::GetFormByID<RE::TESObjectMISC>(id);
                const auto* path = record.field("MODL");
                const auto* data = record.field("DATA");
                a_seen += form ? 1 : 0;
                if (!form || !path || path->size() < 2 || !data || data->size() < 8 || !record.field("MODT") || !record.field("FULL") || form->numTextures <= 0 ||
                    form->fullName.empty()) {
                    continue;
                }
                float weight = 0.0F;
                std::memcpy(&weight, data->data() + 4, sizeof(weight));
                const Chosen one{ .form = form,
                    .path = std::string(reinterpret_cast<const char*>(path->data()), path->size() - 1),
                    .value = static_cast<std::int32_t>(record.number("DATA")),
                    .weight = weight };
                if (one.value == 0 || weight <= 0.0F || one.path != form->model.c_str() || one.value != form->value || !isNear(weight, form->weight)) {
                    continue;
                }
                if (r38::isMainPluginOnly(*form)) {
                    return one;
                }
                if (!chosen.form) {
                    chosen = one;
                }
            }
            return chosen;
        }

        /**
         * A model of zeroed memory with the engine's functions, as a form has one before its record is read. Its lists stay on the game's heap.
         */
        void makeModel(r38::Blank<RE::TESModel>& a_model)
        {
            at<std::uintptr_t>(&*a_model, 0) = REL::Relocation<std::uintptr_t>{ RE::VTABLE::TESModel[0] }.address();
        }

        bool sameTextures(const RE::TESModel& a_one, const RE::TESModel& a_other)
        {
            return a_one.numTextures == a_other.numTextures && a_one.numTexturesSRGB == a_other.numTexturesSRGB && a_one.numAddons == a_other.numAddons &&
                   a_one.numMaterials == a_other.numMaterials && a_one.textures && a_other.textures &&
                   std::memcmp(a_one.textures, a_other.textures, sizeof(*a_one.textures) * static_cast<std::size_t>(a_one.numTextures)) == 0;
        }

        std::string counts(const RE::TESModel& a_model)
        {
            return std::format("{} textures ({} sRGB), {} materials, {} addons", a_model.numTextures, a_model.numTexturesSRGB, a_model.numMaterials, a_model.numAddons);
        }

        bool goTo(RE::TESFile& a_file, const std::string_view a_chunk)
        {
            do {
                const auto id = static_cast<std::uint32_t>(a_file.currentchunkID.underlying());
                if (std::string_view(reinterpret_cast<const char*>(&id), sizeof(id)) == a_chunk) {
                    return true;
                }
            } while (a_file.NextChunk());
            return false;
        }

        /**
         * Goes over the record's chunks in this thread's own copy of the plugin and gives each to the reader for it.
         */
        void readAgain(Tally& a_tally, RE::TESFile& a_plugin, const Chosen& a_chosen)
        {
            constexpr std::uint32_t BUFFER = 0x10000;
            constexpr std::string_view NAME = "TESFullName::LoadFullNameChunk";
            constexpr std::string_view MODEL = "TESModel::LoadModelChunk";
            constexpr std::string_view LISTS = "TESModel::LoadModelChildDataChunk";
            constexpr std::string_view DATA = "TESForm::LoadData";
            auto* file = a_plugin.GetThreadSafeFile(BUFFER);
            if (!file || file == &a_plugin || !file->FindForm(a_chosen.form)) {
                return;
            }
            r38::Blank<RE::TESFullName> name;
            r38::Blank<RE::TESModel> model;
            r38::Blank<RE::TESModel> lists;
            makeModel(model);
            makeModel(lists);
            do {
                const auto id = static_cast<std::uint32_t>(file->currentchunkID.underlying());
                const std::string_view chunk(reinterpret_cast<const char*>(&id), sizeof(id));
                if (chunk == "EDID") {
                    RE::TESFullName::LoadFullNameChunk(&*name, file);
                    a_tally.check(NAME, name->fullName.empty(), [] {
                        return std::string("the chunk of the editor ID gave a name");
                    });
                    RE::TESModel::LoadModelChunk(&*model, file);
                    a_tally.check(MODEL, model->model.empty() && !model->textures, [] {
                        return std::string("the chunk of the editor ID gave a model");
                    });
                } else if (chunk == "FULL") {
                    RE::TESFullName::LoadFullNameChunk(&*name, file);
                    const std::string wanted = a_chosen.form->fullName.QString();
                    const std::string read = name->fullName.QString();
                    a_tally.check(NAME, !read.empty() && wanted.ends_with(read), [&] {
                        return std::format("'{}' was read and the form is called '{}'", name->fullName.QString(), wanted);
                    });
                } else if (chunk == "MODL") {
                    RE::TESModel::LoadModelChunk(&*model, file);
                    a_tally.check(MODEL, a_chosen.path == model->model.c_str(), [&] {
                        return std::format("'{}' was read, the file has '{}'", model->model.c_str(), a_chosen.path);
                    });
                    // it takes whatever chunk the file is at as a texture's name
                    if (file->TESRewindChunk() && goTo(*file, "MODL")) {
                        r38::Blank<RE::BGSMessageIcon> icon;
                        RE::BGSMessageIcon::LoadMessageIcon(&*icon, file);
                        a_tally.check("BGSMessageIcon::LoadMessageIcon", a_chosen.path == icon->icon.textureName.c_str(), [&] {
                            return std::format("'{}' was read, the file has '{}'", icon->icon.textureName.c_str(), a_chosen.path);
                        });
                    }
                } else if (chunk == "MODT") {
                    RE::TESModel::LoadModelChunk(&*model, file);
                    a_tally.check(MODEL, sameTextures(*model, *a_chosen.form), [&] {
                        return std::format("{} were read, the form has {}", counts(*model), counts(*a_chosen.form));
                    });
                    if (file->TESRewindChunk() && goTo(*file, "MODT")) {
                        RE::TESModel::LoadModelChildDataChunk(&*lists, file);
                        a_tally.check(LISTS, sameTextures(*lists, *a_chosen.form) && lists->model.empty(), [&] {
                            return std::format("{} were read, the form has {}", counts(*lists), counts(*a_chosen.form));
                        });
                    }
                } else if (chunk == "DATA") {
                    // the reader fills the form's own value and weight: the same ones again
                    auto& form = *a_chosen.form;
                    const auto value = std::exchange(form.value, a_chosen.value + 1);
                    const auto weight = std::exchange(form.weight, a_chosen.weight + 1.0F);
                    form.LoadData(file, nullptr, 0);
                    a_tally.check(DATA, form.value == a_chosen.value && isNear(form.weight, a_chosen.weight), [&] {
                        return std::format("value {} and weight {} were read, the file has {} and {}", form.value, form.weight, a_chosen.value, a_chosen.weight);
                    });
                    form.value = value;
                    form.weight = weight;
                }
            } while (file->NextChunk());
        }

        REBENCH_PROBE("R40", "record-readers", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 60,
                .description = "a misc object's record of the main plugin read again: its name, model, textures, value and weight",
            },
            [](Context& a_ctx) -> Step {
                std::size_t seen = 0;
                const auto chosen = choose(seen);
                auto* plugin = chosen.form ? chosen.form->GetFile(0) : nullptr;
                if (!plugin) {
                    return Step::skip(std::format("none of the {} misc objects of the main plugin comes with all of the chunks, unchanged by a mod", seen));
                }
                Tally tally;
                std::thread reader([&] {
                    readAgain(tally, *plugin, chosen);
                });
                reader.join();
                a_ctx.note("record", std::format("{:08X} {}", chosen.form->GetFormID(), chosen.path));
                return tally.result(a_ctx);
            });
    }
}
