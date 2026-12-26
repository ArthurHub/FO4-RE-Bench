// Round 26 (R26), data: what the forms answer for (tints, templates, stages, races, factions, lists, leveled items), a
// reference's extra data, a power grid, a LOD shape and the half sphere culling, each on an object of the probe's own or
// with what it changed put back.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BGSCharacterTint.h"
#include "RE/Bethesda/BSCullingProcess.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/FormFactory.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/PowerUtils.h"
#include "RE/Bethesda/TESFaction.h"
#include "RE/Bethesda/TESRace.h"
#include "RE/NetImmerse/NiBound.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::r26_data
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;
        using r26_common::isNear;

        constexpr std::uint32_t HUMAN_RACE = 0x13746;
        constexpr std::uint32_t BOBBY_PIN = 0xA;

        /**
         * A form of T's own factory, on the game's heap and in no list; null without one. It is left behind: nothing refers to it.
         */
        template <class T>
        T* make()
        {
            auto* factory = RE::ConcreteFormFactory<T>::GetFormFactory();
            return factory ? factory->Create() : nullptr;
        }

        /**
         * GetDefaultColor of every palette of the human race's tints against the color form at its default index.
         */
        void checkPalettes(Checks& a_checks, RE::TESRace& a_race)
        {
            int palettes = 0;
            int colored = 0;
            int wrong = 0;
            for (const auto* data : a_race.faceRelatedData) {
                if (!data || !data->tintingTemplate) {
                    continue;
                }
                for (const auto* group : data->tintingTemplate->groups) {
                    for (const auto* entry : group->entries) {
                        if (className(entry) != "BGSCharacterTint::Template::Palette") {
                            continue;
                        }
                        const auto& palette = *static_cast<const RE::BGSCharacterTint::Template::Palette*>(entry);
                        const auto* form = palette.defaultIndex < palette.colorValues.size() ? palette.colorValues[palette.defaultIndex].color : nullptr;
                        const auto got = palette.GetDefaultColor();
                        ++palettes;
                        if (form && (form->flags & 2) == 0) {
                            ++colored;
                            wrong += got != form->color;
                        }
                    }
                }
            }
            a_checks.that(colored > 0 && wrong == 0, "Palette::GetDefaultColor", std::format("{} palettes, {} with a color, {} wrong", palettes, colored, wrong));
        }

        /**
         * HasNameKeyword of every weapon template: true for each keyword it lists, false for one no template lists.
         */
        void checkTemplates(Checks& a_checks)
        {
            auto* unrelated = RE::TESForm::GetFormByID<RE::BGSKeyword>(0x13794); // ActorTypeNPC
            int own = 0;
            int parents = 0;
            int wrong = 0;
            for (auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                if (!weapon) {
                    continue;
                }
                for (auto* item : weapon->objectTemplate.items) {
                    if (!item) {
                        continue;
                    }
                    for (int i = 0; i < item->keywords; ++i) {
                        ++own;
                        wrong += !item->HasNameKeyword(item->nameKeywordA[i]);
                    }
                    if (item->parentTemplate && item->parent != 0xFFFF && item->parent < item->parentTemplate->items.size()) {
                        const auto* parent = item->parentTemplate->items[item->parent];
                        for (int i = 0; parent && i < parent->keywords; ++i) {
                            ++parents;
                            wrong += !item->HasNameKeyword(parent->nameKeywordA[i]);
                        }
                    }
                    wrong += item->HasNameKeyword(unrelated);
                }
            }
            a_checks.that(own > 0 && wrong == 0, "Template::Item::HasNameKeyword", std::format("{} own keywords, {} of a parent, {} wrong", own, parents, wrong));
        }

        /**
         * GetLogEntry of the first stage items with a log entry against GetJournalTextForStageItem, which reads the same entry by
         * stage and item index.
         */
        void checkLogEntries(Checks& a_checks)
        {
            int read = 0;
            int wrong = 0;
            std::string sample;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest || read >= 12) {
                    continue;
                }
                for (const auto* stage : quest->stages) {
                    for (auto* item : stage->items) {
                        if (!item || !item->hasLogEntry || read >= 12) {
                            continue;
                        }
                        const std::string entry = item->GetLogEntry(quest) ? item->GetLogEntry(quest) : "";
                        RE::BSStringT<char> journal;
                        quest->GetJournalTextForStageItem(journal, stage->data.index, item->index);
                        ++read;
                        if (entry.empty() || entry != std::string_view(journal.c_str() ? journal.c_str() : "")) {
                            ++wrong;
                            sample = std::format("{:08X} stage {}: '{}' against '{}'",
                                quest->GetFormID(),
                                stage->data.index,
                                entry.substr(0, 60),
                                journal.c_str() ? journal.c_str() : "");
                        } else if (sample.empty()) {
                            sample = entry.substr(0, 60);
                        }
                    }
                }
            }
            a_checks.that(read > 0 && wrong == 0, "TESQuestStageItem::GetLogEntry", std::format("{} entries, {} wrong, '{}'", read, wrong, sample));
        }

        void checkRace(Checks& a_checks, RE::TESRace& a_race)
        {
            int parts = 0;
            int wrong = 0;
            for (const std::uint32_t sex : { 0U, 1U }) {
                const auto* data = a_race.faceRelatedData[sex];
                if (!data || !data->headParts) {
                    continue;
                }
                for (auto* part : *data->headParts) {
                    ++parts;
                    wrong += !a_race.GetHasDefaultHeadPart(static_cast<RE::SEX>(sex), part);
                }
                for (auto* part : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                    const bool listed = std::ranges::find(*data->headParts, part) != data->headParts->end();
                    wrong += a_race.GetHasDefaultHeadPart(static_cast<RE::SEX>(sex), part) != listed;
                }
            }
            a_checks.that(parts > 0 && wrong == 0, "TESRace::GetHasDefaultHeadPart", std::format("{} of the race's, {} wrong of all head parts", parts, wrong));
        }

        /**
         * A faction of its own: its reaction to another, the resisted arrest's time against the AI's clock, and the vendor's days.
         */
        void checkFaction(Checks& a_checks)
        {
            auto* faction = make<RE::TESFaction>();
            auto* other = make<RE::TESFaction>();
            auto* third = make<RE::TESFaction>();
            if (!faction || !other || !third) {
                a_checks.that(false, "TESFaction", "none could be made");
                return;
            }
            using enum RE::FIGHT_REACTION;
            const auto none = faction->GetFightReaction(other);
            faction->SetFightReaction(other, kEnemy);
            const auto enemy = faction->GetFightReaction(other);
            faction->SetFightReaction(other, kFriend);
            const auto ally = faction->GetFightReaction(other);
            faction->SetFightReaction(other, kNeutral);
            const auto after = faction->GetFightReaction(other);
            faction->SetFightReaction(third, kNeutral);
            int entries = 0;
            bool extra = false;
            for (const auto* reaction : faction->reactionList) {
                entries += reaction && reaction->form == other ? 1 : 0;
                extra = extra || (reaction && reaction->form == third);
            }
            a_checks.that(none == kNeutral && enemy == kEnemy && ally == kFriend && after == kNeutral && entries == 1 && !extra,
                "TESReactionForm::SetFightReaction",
                std::format("{} {} {} {} in {} entry, one made for a neutral {}",
                    std::to_underlying(none),
                    std::to_underlying(enemy),
                    std::to_underlying(ally),
                    std::to_underlying(after),
                    entries,
                    extra));

            faction->resistArrestTimeStamp.timeStamp = -1.0F;
            faction->SetUpResistArrestTimeStamp();
            const float stamp = faction->resistArrestTimeStamp.timeStamp;
            const float clock = RE::AITimer::fTimer();
            a_checks.that(stamp > 0.0F && isNear(stamp, clock, 0.01F), "TESFaction::SetUpResistArrestTimeStamp", std::format("{} at {}", stamp, clock));

            const auto today = RE::Calendar::GetSingleton()->GetDaysPassed();
            faction->vendorData.lastDayReset = 0xFFFFFFFF;
            const bool never = faction->TryResetVendorContainer();
            const auto day = faction->vendorData.lastDayReset;
            const bool again = faction->TryResetVendorContainer();
            a_checks.that(never && day == today && !again,
                "TESFaction::TryResetVendorContainer",
                std::format("{} the first time, day {} of {}, {} the same day", never, day, today, again));
        }

        void checkForms(Checks& a_checks)
        {
            if (auto* list = make<RE::BGSListForm>()) {
                auto* form = RE::TESForm::GetFormByID(BOBBY_PIN);
                list->AddScriptAddedForm(form);
                const bool added = list->ContainsItem(form);
                const auto count = list->scriptAddedFormCount;
                list->RemoveAllScriptAddedForms();
                const bool left = list->ContainsItem(form);
                a_checks.that(added && !left && list->scriptAddedFormCount == 0,
                    "BGSListForm::RemoveAllScriptAddedForms",
                    std::format("held {} ({}), after {} ({})", added, count, left, list->scriptAddedFormCount));
            } else {
                a_checks.that(false, "BGSListForm::RemoveAllScriptAddedForms", "no list could be made");
            }

            if (auto* ingredient = make<RE::IngredientItem>()) {
                const auto before = ingredient->gamedata.knownEffectFlags;
                ingredient->SetIngredientEffectLearned(2);
                const auto one = ingredient->gamedata.knownEffectFlags;
                ingredient->SetIngredientEffectLearned(0);
                const auto two = ingredient->gamedata.knownEffectFlags;
                a_checks.that(before == 0 && one == 4 && two == 5, "IngredientItem::SetIngredientEffectLearned", std::format("{:X} {:X} {:X}", before, one, two));
            } else {
                a_checks.that(false, "IngredientItem::SetIngredientEffectLearned", "no ingredient could be made");
            }

            if (auto* info = make<RE::TESTopicInfo>()) {
                info->SetPrompt("R26 prompt");
                const std::string set = info->GetPrompt() ? info->GetPrompt() : "";
                info->SetPrompt("");
                const std::string empty = info->GetPrompt() ? info->GetPrompt() : "";
                a_checks.that(set == "R26 prompt" && empty.empty(), "TESTopicInfo::SetPrompt", std::format("'{}' then '{}'", set, empty));
            } else {
                a_checks.that(false, "TESTopicInfo::SetPrompt", "no info could be made");
            }

            int lists = 0;
            int special = 0;
            int wrong = 0;
            std::string sample;
            for (auto* form : RE::TESDataHandler::GetSingleton()->formArrays[std::to_underlying(RE::ENUM_FORM_ID::kLVLI)]) {
                if (!form) {
                    continue;
                }
                // TESLevItem isn't declared: its leveled list follows its TESBoundObject.
                auto* list = reinterpret_cast<RE::TESLeveledList*>(reinterpret_cast<std::uintptr_t>(form) + sizeof(RE::TESBoundObject));
                ++lists;
                if (auto* global = list->GetSpecialGlobal()) {
                    ++special;
                    wrong += className(global) != "TESGlobal";
                    sample = global->GetFormEditorID();
                }
            }
            a_checks.that(special > 0 && special < lists && wrong == 0,
                "TESLeveledList::GetSpecialGlobal",
                std::format("{} of {} lists, {} not a TESGlobal, {}", special, lists, wrong, sample));
        }

        /**
         * GetDefaultMod of every loose mod item, and one pointed at another mod and back.
         */
        void checkLooseMods(Checks& a_checks)
        {
            std::vector<RE::TESObjectMISC*> loose;
            int others = 0;
            for (auto* item : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                if (item && item->GetDefaultMod()) {
                    item->IsLooseMod() ? loose.push_back(item) : static_cast<void>(++others);
                }
            }
            if (loose.size() < 2) {
                a_checks.that(false, "TESObjectMISC::GetDefaultMod", std::format("{} loose mods", loose.size()));
                return;
            }
            const auto wrong = std::ranges::count_if(loose, [](RE::TESObjectMISC* a_item) {
                return className(a_item->GetDefaultMod()) != "BGSMod::Attachment::Mod";
            });
            auto* item = loose[0];
            auto* own = item->GetDefaultMod();
            const auto other = std::ranges::find_if(loose, [&](RE::TESObjectMISC* a_item) {
                return a_item->GetDefaultMod() != own;
            });
            auto* mod = other != loose.end() ? (*other)->GetDefaultMod() : nullptr;
            item->SetDefaultMod(mod);
            auto* set = item->GetDefaultMod();
            item->SetDefaultMod(own);
            auto* back = item->GetDefaultMod();
            a_checks.that(others == 0 && wrong == 0, "TESObjectMISC::GetDefaultMod", std::format("{} loose mods, {} other items, {} not a mod", loose.size(), others, wrong));
            a_checks.that(mod && set == mod && back == own, "TESObjectMISC::SetDefaultMod", std::format("{} set, {} put back", set == mod, back == own));
        }

        /**
         * ExtraModelSwap and ExtraPowerArmor of an extra data list of its own.
         */
        void checkExtraData(Checks& a_checks, RE::PlayerCharacter& a_player)
        {
            RE::BSTSmartPointer<RE::ExtraDataList> extra{ new RE::ExtraDataList() };
            auto* source = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
            auto* model = static_cast<RE::TESModel*>(source);
            extra->SetModelSwap(model, source);
            const auto* swap = extra->GetByType<RE::ExtraModelSwap>();
            std::array<void*, 2> kept{};
            if (swap) {
                std::memcpy(kept.data(), swap->unk18, sizeof(kept));
            }
            a_checks.that(swap && kept[0] == model && kept[1] == source,
                "ExtraDataList::SetModelSwap",
                std::format("extra {}, model {}, form {}", swap != nullptr, kept[0] == model, kept[1] == source));

            const RE::ObjectRefHandle player = a_player.GetHandle();
            const bool without = extra->SetPowerArmorHandle(player);
            extra->CreatePowerArmorExtraData();
            const auto* armor = extra->GetByType<RE::ExtraPowerArmor>();
            const bool made = armor && !armor->frame && armor->unk1C == -1 && !armor->unk20;
            const bool with = extra->SetPowerArmorHandle(player);
            const bool framed = armor && armor->frame == player;
            auto* race = RE::TESForm::GetFormByID<RE::TESRace>(HUMAN_RACE);
            extra->SetPowerArmorRace(race);
            const bool raced = armor && armor->unk20 == race;
            extra->CreatePowerArmorExtraData();
            const bool emptied = armor && extra->GetByType<RE::ExtraPowerArmor>() == armor && !armor->frame && !armor->unk20;
            a_checks.that(made && emptied, "ExtraDataList::CreatePowerArmorExtraData", std::format("made {}, emptied {}", made, emptied));
            a_checks.that(!without && with && framed, "ExtraDataList::SetPowerArmorHandle", std::format("{} without, {} with it, the frame {}", without, with, framed));
            a_checks.that(raced, "ExtraDataList::SetPowerArmorRace", raced ? "read back" : "not there");
        }

        /**
         * A power grid of its own with the player as its one node.
         */
        void checkGrid(Checks& a_checks, RE::PlayerCharacter& a_player)
        {
            RE::PowerUtils::PowerGrid grid;
            const bool empty = grid.ContainsNode(&a_player);
            grid.adjacencyMap.emplace(a_player.GetFormID(), nullptr);
            grid.adjacencyMap.emplace(0x1234U, nullptr);
            const bool in = grid.ContainsNode(&a_player);
            grid.adjacencyMap.erase(a_player.GetFormID());
            const bool out = grid.ContainsNode(&a_player);
            a_checks.that(!empty && in && !out, "PowerGrid::ContainsNode", std::format("{} in an empty one, {} in its own, {} taken out", empty, in, out));
        }

        /**
         * The LOD shape's triangle counts and the half sphere, on zeroed memory of the classes' sizes: neither function calls a
         * virtual.
         */
        void checkRender(Checks& a_checks)
        {
            alignas(16) std::array<std::byte, sizeof(RE::BSMeshLODTriShape)> shapeMemory{};
            auto& shape = *reinterpret_cast<RE::BSMeshLODTriShape*>(shapeMemory.data());
            constexpr std::array<std::uint32_t, 3> LEVELS{ 100, 30, 7 };
            std::memcpy(shape.unk170, LEVELS.data(), sizeof(LEVELS));
            const std::array got{ shape.GetNumPrimitivesAtLodMode(0),
                shape.GetNumPrimitivesAtLodMode(1),
                shape.GetNumPrimitivesAtLodMode(2),
                shape.GetNumPrimitivesAtLodMode(3),
                shape.GetNumPrimitivesAtLodMode(0x80),
                shape.GetNumPrimitivesAtLodMode(0x81),
                shape.GetNumPrimitivesAtLodMode(0x82) };
            a_checks.that(got == std::array{ 0U, 100U, 130U, 137U, 100U, 30U, 7U },
                "BSMeshLODTriShape::GetNumPrimitivesAtLodMode",
                std::format("{} {} {} {}, alone {} {} {}", got[0], got[1], got[2], got[3], got[4], got[5], got[6]));

            const RE::NiPointer<RE::NiCamera> camera{ RE::NiCamera::Create() };
            alignas(16) std::array<std::byte, sizeof(RE::BSParabolicCullingProcess)> cullingMemory{};
            auto& culling = *reinterpret_cast<RE::BSParabolicCullingProcess*>(cullingMemory.data());
            camera->world.translate = { 100.0F, 200.0F, 300.0F };
            const auto forward = camera->world.rotate.entry[0];
            RE::NiCamera* keptCamera = nullptr;
            const auto kept = [&] {
                std::memcpy(&keptCamera, culling.unk1A0 + 0x38, sizeof(keptCamera));
                return keptCamera == camera.get();
            };
            culling.SetCamera(camera.get(), 500.0F, false);
            const bool plain = kept();
            const auto references = camera->refCount;
            culling.SetCamera(camera.get(), 500.0F, true);
            const bool first = kept() && camera->refCount == references + 1;
            culling.SetCamera(camera.get(), 500.0F, true);
            const bool again = kept() && camera->refCount == references + 1;
            const auto at = [&](const float a_ahead) {
                RE::NiBound bound;
                bound.center = { 100.0F + forward.x * a_ahead, 200.0F + forward.y * a_ahead, 300.0F + forward.z * a_ahead };
                bound.fRadius = 10.0F;
                r26_common::isOwnCall = true;
                const auto answer = culling.TestParabolicCulling(bound);
                r26_common::isOwnCall = false;
                return answer;
            };
            const std::array one{ at(200.0F), at(-200.0F), at(900.0F) };
            const void* const other = &shape; // only asked whether it is there
            std::memcpy(culling.unk1A0 + 8, &other, sizeof(other));
            const std::array two{ at(200.0F), at(-200.0F), at(900.0F) };
            a_checks.that(culling.camera == camera.get() && !plain && first && again,
                "BSParabolicCullingProcess::SetCamera",
                std::format("camera {}, kept {} without the flag, {} with it, {} once only", culling.camera == camera.get(), plain, first, again));
            a_checks.that(one == std::array{ 1U, 1U, 0U } && two == std::array{ 1U, 3U, 0U },
                "BSParabolicCullingProcess::TestParabolicCulling",
                std::format("ahead {}, behind {}, beyond {}; for both halves {}, {}, {}", one[0], one[1], one[2], two[0], two[1], two[2]));
            if (first) {
                camera->DecRefCount();
            }
        }

        REBENCH_PROBE("R26", "data-forms", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "the human race's palettes and head parts, templates' name keywords, log entries, loose mods, leveled lists' global, and a faction, list, "
                               "ingredient and topic info of its own changed and read back",
            },
            [](Context& ctx) -> Step {
                auto* race = RE::TESForm::GetFormByID<RE::TESRace>(HUMAN_RACE);
                if (!race) {
                    return Step::fail("no human race");
                }
                Checks checks;
                checkPalettes(checks, *race);
                checkTemplates(checks);
                checkLogEntries(checks);
                checkRace(checks, *race);
                checkFaction(checks);
                checkForms(checks);
                checkLooseMods(checks);
                checks.report(ctx);
                return checks.result();
            });

        REBENCH_PROBE("R26", "data-objects", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "an extra data list, a power grid, a LOD shape and a half sphere culling of its own: what each keeps and answers",
            },
            [](Context& ctx) -> Step {
                auto& player = *RE::PlayerCharacter::GetSingleton();
                Checks checks;
                checkExtraData(checks, player);
                checkGrid(checks, player);
                checkRender(checks);
                checks.report(ctx);
                return checks.result();
            });
    }
}
