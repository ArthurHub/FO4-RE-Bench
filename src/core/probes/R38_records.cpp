// What the game answers about its records, against the records themselves, read from Fallout4.esm without the engine.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BGSMod.h"
#include "RE/Bethesda/BSResourceNiBinaryStream.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESRace.h"

#include "core/probe/Probe.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_records
{
    namespace
    {
        using namespace r38;

        std::string named(const RE::TESForm& a_form)
        {
            return std::format("{:08X}", a_form.GetFormID());
        }

        template <class T>
        T* formOf(const std::uint32_t a_id)
        {
            return a_id == 0 ? nullptr : RE::TESForm::GetFormByID<T>(a_id);
        }

        // ------------------------------------------------------------------------------------- recipes, mods, leveled lists

        /**
         * The three getters look their answer up in a map beside the forms; the record says what the loader put there. They fail when the
         * address is a neighbour's: each neighbour reads another map, whose forms are of another type and belong to other records.
         */
        Step sparseMaps(Context& ctx)
        {
            Tally tally;
            const auto recipes = forEachRecord<RE::BGSConstructibleObject>("COBJ", [&](RE::BGSConstructibleObject& a_recipe, const Record& a_record) {
                // fails for any art but the record's own ANAM, and for an art where the record has none
                tally.pointer("BGSConstructibleObject::GetMenuArt", a_recipe.GetMenuArt(), formOf<RE::BGSArtObject>(a_record.number("ANAM")), [&] {
                    return named(a_recipe);
                });
            });
            const auto mods = forEachRecord<RE::BGSMod::Attachment::Mod>("OMOD", [&](RE::BGSMod::Attachment::Mod& a_mod, const Record& a_record) {
                // fails for another mod's loose item, the only wrong answer that has the right class
                tally.pointer("BGSMod::Attachment::Mod::GetLooseMod", a_mod.GetLooseMod(), formOf<RE::TESObjectMISC>(a_record.number("LNAM")), [&] {
                    return named(a_mod);
                });

                // fails when it gives the filter keywords (FNAM) or the attach parents in place of the associations (MNAM), or another mod's
                const auto* wanted = a_record.field("MNAM");
                const auto count = wanted ? wanted->size() / sizeof(std::uint32_t) : 0;
                const auto* given = a_mod.GetModAssociationArray();
                tally.answer("BGSMod::Attachment::Mod::GetModAssociationArray", given && given->size > 0, count > 0, [&] {
                    return named(a_mod);
                });
                if (!given || given->size != count) {
                    tally.check("BGSMod::Attachment::Mod::GetModAssociationArray", !given && count == 0, [&] {
                        return std::format("{} has {} keywords, the record {}", named(a_mod), given ? given->size : 0, count);
                    });
                    return;
                }
                for (std::uint32_t i = 0; i < count; ++i) {
                    const auto* keyword = RE::BGSKeyword::GetTypedKeywordByIndex(RE::KeywordType::kModAssociation, given->array[i].keywordIndex);
                    tally.check("BGSMod::Attachment::Mod::GetModAssociationArray", keyword && keyword->GetFormID() == a_record.number("MNAM", i), [&] {
                        return std::format("{}: keyword {} is {:08X}, not {:08X}", named(a_mod), i, keyword ? keyword->GetFormID() : 0, a_record.number("MNAM", i));
                    });
                }
            });
            const auto lists = forEachRecord<RE::TESLevItem>("LVLI", [&](RE::TESLevItem& a_list, const Record& a_record) {
                // fails when it gives the global of chanceNone (LVLG, the member chanceGlobal), which is a TESGlobal too
                tally.pointer("TESLeveledList::GetSpecialGlobal", a_list.GetSpecialGlobal(), formOf<RE::TESGlobal>(a_record.number("LVSG")), [&] {
                    return named(a_list);
                });
            });
            ctx.note("records read", std::format("{} recipes, {} mods, {} leveled items", recipes, mods, lists));
            return tally.result(ctx);
        }

        REBENCH_PROBE("R38", "records-maps", Safety::Safe,
            {
                .kind = Kind::Call,
                .description = "a recipe's menu art, a mod's loose item and keywords and a leveled list's special global, against Fallout4.esm's own records",
            },
            [](Context& ctx) -> Step {
                return sparseMaps(ctx);
            });

        // -------------------------------------------------------------------------------------------- slots, keywords, armor

        /**
         * The equip slot a_index names among the parents of a slot, as the records link them: a slot without parents is index 0 itself.
         */
        void baseSlots(const std::unordered_map<std::uint32_t, Record>& a_records, const std::uint32_t a_id, std::vector<std::uint32_t>& a_found, const std::uint32_t a_depth = 0)
        {
            const auto found = a_records.find(a_id);
            const auto* parents = found == a_records.end() ? nullptr : found->second.field("PNAM");
            const auto count = parents ? parents->size() / sizeof(std::uint32_t) : 0;
            if (count == 0 || a_depth > 8) {
                a_found.push_back(a_id);
                return;
            }
            for (std::size_t i = 0; i < count; ++i) {
                baseSlots(a_records, found->second.number("PNAM", i), a_found, a_depth + 1);
            }
        }

        /**
         * GetBaseSlot over every slot and index: the bases it gives are the record's, each once, and there is none past the last.
         */
        void equipSlots(Tally& a_tally)
        {
            const auto records = readMainPlugin("EQUP");
            for (const auto& [id, record] : records) {
                auto* slot = formOf<RE::BGSEquipSlot>(id);
                if (!slot || !isMainPluginOnly(*slot)) {
                    continue;
                }
                std::vector<std::uint32_t> wanted;
                baseSlots(records, id, wanted);
                std::ranges::sort(wanted);
                wanted.erase(std::ranges::unique(wanted).begin(), wanted.end());
                std::vector<std::uint32_t> given;
                constexpr std::uint32_t MOST = 8;
                for (std::uint32_t i = 0; i < MOST; ++i) {
                    if (const auto* base = slot->GetBaseSlot(i)) {
                        given.push_back(base->GetFormID());
                    }
                }
                std::ranges::sort(given);
                given.erase(std::ranges::unique(given).begin(), given.end());
                // fails when it gives a parent that has parents itself, the slot itself, or ignores the index
                a_tally.check("BGSEquipSlot::GetBaseSlot", given == wanted, [&] {
                    return std::format("{} gives {} bases, the records {}", named(*slot), given.size(), wanted.size());
                });
                // an index no slot has: fails when the index is taken for something else
                a_tally.pointer("BGSEquipSlot::GetBaseSlot", slot->GetBaseSlot(1000), static_cast<const RE::BGSEquipSlot*>(nullptr));
                if (wanted.size() == 1 && wanted.front() == id) {
                    a_tally.pointer("BGSEquipSlot::GetBaseSlot", slot->GetBaseSlot(0), slot);
                }
            }
        }

        /**
         * A keyword's index is its place among those of the type its record has (TNAM); under any other type it has none.
         */
        void typedKeywords(Tally& a_tally)
        {
            constexpr std::uint16_t NONE = 0xFFFF;
            const auto lists = RE::BGSKeyword::GetTypedKeywords();
            if (!lists) {
                return;
            }
            forEachRecord<RE::BGSKeyword>("KYWD", [&](RE::BGSKeyword& a_keyword, const Record& a_record) {
                const auto type = a_record.number("TNAM");
                if (type == 0 || type >= static_cast<std::uint32_t>(RE::KeywordType::kTotal)) {
                    return;
                }
                const auto index = RE::BGSKeyword::GetIndexForTypedKeyword(&a_keyword, static_cast<RE::KeywordType>(type));
                const auto& list = (*lists)[type];
                // fails when the two arguments were exchanged, the type ignored, or the index is of another list
                a_tally.answer("BGSKeyword::GetIndexForTypedKeyword", index != NONE, true, [&] {
                    return named(a_keyword);
                });
                a_tally.check("BGSKeyword::GetIndexForTypedKeyword", index < list.size() && list[index] == &a_keyword, [&] {
                    return std::format("{} has index {} of {} in type {}", named(a_keyword), index, list.size(), type);
                });
                const auto other = type == 1 ? 2 : 1;
                a_tally.answer("BGSKeyword::GetIndexForTypedKeyword", RE::BGSKeyword::GetIndexForTypedKeyword(&a_keyword, static_cast<RE::KeywordType>(other)) != NONE, false, [&] {
                    return std::format("{} in type {}", named(a_keyword), other);
                });
            });
        }

#ifdef ENABLE_FALLOUT_VR
        /**
         * Whether an armor addon's record is for a race: its RNAM, one of its MODL form IDs, or those of the race whose armor the race wears.
         */
        bool isFor(const Record& a_addon, const RE::TESRace* a_race)
        {
            for (std::uint32_t depth = 0; a_race && depth < 8; ++depth, a_race = a_race->armorParentRace) {
                const auto id = a_race->GetFormID();
                const bool isListed = std::ranges::any_of(a_addon.fields, [&](const auto& field) {
                    std::uint32_t value = 0;
                    if ((field.first != "RNAM" && field.first != "MODL") || field.second.size() != sizeof(value)) {
                        return false;
                    }
                    std::memcpy(&value, field.second.data(), sizeof(value));
                    return value == id;
                });
                if (isListed) {
                    return true;
                }
            }
            return false;
        }

        /**
         * UseModel of every addon for a human, a ghoul, a super mutant and a dog: fails when it only compares the addon's own race, forgets
         * the additional ones or doesn't go on to the armor race.
         */
        void addonRaces(Tally& a_tally)
        {
            constexpr std::array<std::uint32_t, 5> RACES{ 0x13746, 0xEAFB6, 0x1A009, 0x1D698, 0x118 };
            forEachRecord<RE::TESObjectARMA>("ARMA", [&](RE::TESObjectARMA& a_addon, const Record& a_record) {
                for (const auto id : RACES) {
                    if (auto* race = formOf<RE::TESRace>(id)) {
                        a_tally.answer("TESObjectARMA::UseModel", a_addon.UseModel(race), isFor(a_record, race), [&] {
                            return std::format("{} for race {:08X}", named(a_addon), id);
                        });
                    }
                }
                a_tally.answer("TESObjectARMA::UseModel", a_addon.UseModel(nullptr), false);
            });
        }
#endif

        Step links(Context& ctx)
        {
            Tally tally;
            equipSlots(tally);
            typedKeywords(tally);
#ifdef ENABLE_FALLOUT_VR
            addonRaces(tally);
#endif
            return tally.result(ctx);
        }

        REBENCH_PROBE("R38", "records-links", Safety::Safe,
            {
                .kind = Kind::Call,
                .description = "an equip slot's base slots, a typed keyword's index and, on VR, the races an armor addon is for, against Fallout4.esm's own records",
            },
            [](Context& ctx) -> Step {
                return links(ctx);
            });

        // ----------------------------------------------------------------------------------------------------- descriptions

        /**
         * A table of the game's long texts (.DLSTRINGS) by their IDs: a count, the size of the texts, pairs of an ID and a place, then the
         * texts, each behind its length.
         */
        std::unordered_map<std::uint32_t, std::string> readLongTexts()
        {
            std::unordered_map<std::uint32_t, std::string> texts;
            auto* language = RE::GetINISetting("sLanguage:General");
            const std::string suffix(language ? language->GetString() : "en");
            RE::BSResourceNiBinaryStream file{ "Strings\\Fallout4_" + suffix + ".DLSTRINGS" };
            if (!file.good()) {
                return texts;
            }
            const auto read = [&](void* a_to, const std::size_t a_size) {
                return file.DoRead(a_to, a_size) == a_size;
            };
            std::array<std::uint32_t, 2> head{};
            constexpr std::uint32_t MOST = 1'000'000;
            if (!read(head.data(), sizeof(head)) || head[0] > MOST) {
                return texts;
            }
            std::vector<std::array<std::uint32_t, 2>> places(head[0]);
            Bytes data(head[1]);
            if (!read(places.data(), places.size() * sizeof(places[0])) || !read(data.data(), data.size())) {
                return texts;
            }
            for (const auto& [id, at] : places) {
                const auto length = detail::read<std::uint32_t>(data, at);
                if (at + sizeof(length) + length <= data.size()) {
                    std::string text(reinterpret_cast<const char*>(data.data()) + at + sizeof(length), length);
                    texts.emplace(id, text.c_str());
                }
            }
            return texts;
        }

        /**
         * GetDescription of every perk of the main plugin gives the text its DESC names in the game's own table. Fails for another perk's
         * text, for the name in place of the description, and for a `this` that isn't the description part of the form.
         */
        Step descriptions(Context& ctx)
        {
            constexpr const char* BINDING = "TESDescription::GetDescription";
            constexpr std::size_t MOST = 200;
            const auto texts = readLongTexts();
            ctx.note("texts in the table", std::format("{}", texts.size()));
            Tally tally;
            std::size_t asked = 0;
            forEachRecord<RE::BGSPerk>("PERK", [&](RE::BGSPerk& a_perk, const Record& a_record) {
                const auto found = texts.find(a_record.number("DESC"));
                const std::string wanted = found == texts.end() ? "" : found->second;
                if (asked >= MOST && !wanted.empty()) {
                    return;
                }
                asked += wanted.empty() ? 0 : 1;
                RE::BSStringT<char> text;
                a_perk.GetDescription(text, &a_perk);
                const std::string given(text.c_str() ? text.c_str() : "");
                tally.answer(BINDING, !given.empty(), !wanted.empty(), [&] {
                    return named(a_perk);
                });
                tally.check(BINDING, given == wanted, [&] {
                    return std::format("{} gives '{}', the table '{}'", named(a_perk), given.substr(0, 60), wanted.substr(0, 60));
                });
            });
            return texts.empty() ? Step::skip("the game's table of long texts can't be read") : tally.result(ctx);
        }

        REBENCH_PROBE("R38", "records-descriptions", Safety::Safe,
            {
                .kind = Kind::Call,
                .description = "TESDescription::GetDescription of the main plugin's perks, against the string ID in the record and the game's own .DLSTRINGS",
            },
            [](Context& ctx) -> Step {
                return descriptions(ctx);
            });
    }
}
