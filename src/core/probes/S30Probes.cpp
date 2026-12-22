// Slice S30: quests beyond S18a (aliases, topics, the story teller), scenes, perk entries and their function data, the
// ActiveEffect classes, subtitles, the audio listener and sound categories, pickup sounds and enchantments.

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include "RE/Bethesda/FormUtil.h"

#include <array>
#include <cmath>
#include <map>
#include <set>

namespace re_bench::probe
{
    namespace
    {
        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        // BGSEntryPointFunctionData's classes, by ENTRY_POINT_FUNCTION_DATA
        constexpr std::array<std::string_view, 9> FUNCTION_DATA_CLASSES = { "",
            "BGSEntryPointFunctionDataOneValue",
            "BGSEntryPointFunctionDataTwoValue",
            "BGSEntryPointFunctionDataLeveledList",
            "BGSEntryPointFunctionDataActivateChoice",
            "BGSEntryPointFunctionDataSpellItem",
            "BGSEntryPointFunctionDataBooleanGraphVariable",
            "BGSEntryPointFunctionDataText",
            "BGSEntryPointFunctionDataAVAndValue" };
        constexpr std::array<std::string_view, 3> PERK_ENTRY_CLASSES = { "BGSQuestPerkEntry", "BGSAbilityPerkEntry", "BGSEntryPointPerkEntry" };

        bool isForm(const RE::TESForm* a_form, const RE::ENUM_FORM_ID a_type)
        {
            return a_form && a_form->GetFormType() == a_type;
        }

        /**
         * Checks one perk entry against the engine's own answers (its virtuals) and its class (RTTI); "" when it holds.
         */
        std::string checkPerkEntry(RE::BGSPerk* a_perk, RE::BGSPerkEntry* a_entry, std::array<std::uint32_t, 9>& a_data)
        {
            const auto type = std::to_underlying(a_entry->GetType());
            const auto rtti = className(a_entry);
            if (type > 2 || rtti != PERK_ENTRY_CLASSES[type]) {
                return std::format("type {} for a {}", type, rtti);
            }
            if (type == 0) {
                const auto* quest = static_cast<RE::BGSQuestPerkEntry*>(a_entry)->quest;
                return !quest || isForm(quest, RE::ENUM_FORM_ID::kQUST) ? "" : "a quest entry's quest isn't a quest";
            }
            if (type == 1) {
                return isForm(static_cast<RE::BGSAbilityPerkEntry*>(a_entry)->ability, RE::ENUM_FORM_ID::kSPEL) ? "" : "an ability entry's ability isn't a spell";
            }
            auto* entry = static_cast<RE::BGSEntryPointPerkEntry*>(a_entry);
            if (entry->perk != a_perk || entry->GetFunctionData() != entry->functionData || entry->GetFunction() != entry->function) {
                return "an entry point entry's perk, GetFunctionData or GetFunction don't match its fields";
            }
            if (std::to_underlying(entry->entryPoint.get()) >= std::to_underlying(RE::BGSEntryPoint::ENTRY_POINT::kTotal)) {
                return std::format("entry point {}", std::to_underlying(entry->entryPoint.get()));
            }
            auto* data = entry->functionData;
            if (!data) {
                return "";
            }
            const auto dataType = std::to_underlying(data->GetType());
            if (dataType < 1 || dataType > 8 || className(data) != FUNCTION_DATA_CLASSES[dataType] || data->perk != a_perk) {
                return std::format("function data type {} for a {}, its perk {}", dataType, className(data), data->perk == a_perk ? "right" : "wrong");
            }
            ++a_data[dataType];
            using T = RE::ENUM_FORM_ID;
            switch (dataType) {
            case 3:
                return isForm(static_cast<RE::BGSEntryPointFunctionDataLeveledList*>(data)->leveledList, T::kLVLI) ? "" : "a leveled list that isn't one";
            case 5:
                return isForm(static_cast<RE::BGSEntryPointFunctionDataSpellItem*>(data)->spell, T::kSPEL) ? "" : "a spell item that isn't a spell";
            case 4: {
                const auto* spell = static_cast<RE::BGSEntryPointFunctionDataActivateChoice*>(data)->spell;
                return !spell || isForm(spell, T::kSPEL) ? "" : "an activate choice's spell isn't a spell";
            }
            case 8:
                return isForm(static_cast<RE::BGSEntryPointFunctionDataAVAndValue*>(data)->actorValue, T::kAVIF) ? "" : "an AV and value's actor value isn't one";
            default:
                return "";
            }
        }

        /**
         * Counts the entries Actor::ForEachPerkEntry hands it, and how many aren't entry point entries of the asked point.
         */
        class CountingVisitor : public RE::PerkEntryVisitor
        {
        public:
            explicit CountingVisitor(const std::uint8_t a_entryPoint, const bool a_stop)
                : entryPoint(a_entryPoint),
                  stop(a_stop)
            {}

            std::uint32_t Visit(RE::BGSPerkEntry* a_entry) override
            {
                ++visited;
                const auto* entry = className(a_entry) == "BGSEntryPointPerkEntry" ? static_cast<RE::BGSEntryPointPerkEntry*>(a_entry) : nullptr;
                if (!entry || std::to_underlying(entry->entryPoint.get()) != entryPoint) {
                    ++wrong;
                }
                return stop ? 0 : 1;
            }

            std::uint8_t entryPoint;
            bool stop;
            std::uint32_t visited{ 0 };
            std::uint32_t wrong{ 0 };
        };

        /**
         * Whether an active effect's C++ class fields hold what the engine put there: a value modifier's actor value is
         * its effect setting's primary AV, a dual one's second is the setting's secondary AV with its weight.
         */
        std::string checkEffect(RE::ActiveEffect* a_effect, std::uint32_t& a_checked)
        {
            static const std::set<std::string> VALUE_MODIFIERS = { "ValueModifierEffect",
                "AbsorbEffect",
                "AccumulatingValueModifierEffect",
                "DamageEffect",
                "DarknessEffect",
                "ImmunityEffect",
                "InvisibilityEffect",
                "NightEyeEffect",
                "ParalysisEffect",
                "PeakValueModifierEffect",
                "JetpackEffect",
                "TargetValueModifierEffect",
                "CalmEffect",
                "DemoralizeEffect",
                "BanishEffect",
                "TurnUndeadEffect",
                "FrenzyEffect",
                "RallyEffect" };
            static const std::set<std::string> DUALS = { "DualValueModifierEffect", "EnhanceWeaponEffect", "StimpakEffect" };
            const auto name = className(a_effect);
            const auto* setting = a_effect->effect ? a_effect->effect->effectSetting : nullptr;
            if (!setting || (!VALUE_MODIFIERS.contains(name) && !DUALS.contains(name))) {
                return "";
            }
            ++a_checked;
            const auto* modifier = static_cast<RE::ValueModifierEffect*>(a_effect);
            if (modifier->actorValue != setting->data.primaryAV) {
                return std::format("a {}'s actorValue isn't its setting's primary AV", name);
            }
            if (DUALS.contains(name)) {
                const auto* dual = static_cast<RE::DualValueModifierEffect*>(a_effect);
                const float weight = setting->data.secondaryAV ? setting->data.secondaryAVWeight : 0.0f;
                if (dual->secondaryAV != setting->data.secondaryAV || !common::fEqual(dual->secondaryAVWeight, weight)) {
                    return std::format("a {}'s secondary AV or weight isn't its setting's", name);
                }
            }
            return "";
        }

        std::string checkPlayerEffects(std::uint32_t& a_checked, std::map<std::string, std::uint32_t>& a_classes)
        {
            auto* list = RE::PlayerCharacter::GetSingleton()->GetActiveEffectList();
            if (!list) {
                return "no active effect list";
            }
            for (const auto& effect : list->data) {
                if (effect) {
                    ++a_classes[className(effect.get())];
                    if (auto problem = checkEffect(effect.get(), a_checked); !problem.empty()) {
                        return problem;
                    }
                }
            }
            return "";
        }

        RE::BGSPerk* findAbilityPerk()
        {
            // a perk with an ability entry whose spell's first effect is a value modifier
            for (auto* perk : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSPerk>()) {
                for (auto* entry : perk ? perk->perkEntries : RE::BSTArray<RE::BGSPerkEntry*>{}) {
                    if (!entry || entry->GetType() != RE::PERK_ENTRY_TYPE::kAbility) {
                        continue;
                    }
                    auto* ability = static_cast<RE::BGSAbilityPerkEntry*>(entry)->ability;
                    if (ability && !ability->listOfEffects.empty() && ability->listOfEffects[0]->effectSetting &&
                        ability->listOfEffects[0]->effectSetting->data.archetype == RE::EffectArchetypes::ArchetypeID::kValueModifier) {
                        return perk;
                    }
                }
            }
            return nullptr;
        }

        struct EffectsState
        {
            RE::BGSPerk* perk{ nullptr };
            RE::SpellItem* ability{ nullptr };
        };
    }

    // Every perk's entries: GetType (slot 4) against the entry's class by RTTI, the entry point entry's GetFunction and
    // GetFunctionData (slots 1, 2) against its fields, its function data's GetType against its class, and the forms the
    // entries and their data point to by form type. Then ForEachPerkEntry on the player for each entry point with a
    // PerkEntryVisitor: what it visits are entry point entries of that point, a visit answering 0 stops it, and an
    // entry point HasPerkEntries answers true for is one it visits.
    REBENCH_PROBE("S30", "perk-entries", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSPerkEntry and its three classes, BGSEntryPointFunctionData and its eight, PerkEntryVisitor through "
                           "Actor::ForEachPerkEntry",
        },
        [](Context& ctx) -> Step {
            std::array<std::uint32_t, 9> data{};
            std::uint32_t perks = 0, entries = 0;
            for (auto* perk : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSPerk>()) {
                if (!perk) {
                    continue;
                }
                ++perks;
                for (auto* entry : perk->perkEntries) {
                    if (!entry) {
                        continue;
                    }
                    ++entries;
                    if (auto problem = checkPerkEntry(perk, entry, data); !problem.empty()) {
                        return Step::fail(std::format("{:08X}: {}", perk->GetFormID(), problem));
                    }
                }
            }
            std::string byType;
            for (std::size_t type = 1; type < data.size(); ++type) {
                byType += std::format("{}{}", type > 1 ? " " : "", data[type]);
            }
            ctx.note("entries", std::format("{} in {} perks; function data by type 1-8: {}", entries, perks, byType));
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::uint32_t points = 0, visited = 0;
            for (std::uint32_t point = 0; point < std::to_underlying(RE::BGSEntryPoint::ENTRY_POINT::kTotal); ++point) {
                CountingVisitor all{ static_cast<std::uint8_t>(point), false };
                player->ForEachPerkEntry(static_cast<std::uint8_t>(point), all);
                if (all.wrong) {
                    return Step::fail(std::format("entry point {}: {} of {} visited entries are not its own", point, all.wrong, all.visited));
                }
                if (player->HasPerkEntries(static_cast<std::uint8_t>(point)) != (all.visited > 0)) {
                    return Step::fail(std::format("entry point {}: HasPerkEntries disagrees with {} visits", point, all.visited));
                }
                if (all.visited > 1) {
                    CountingVisitor first{ static_cast<std::uint8_t>(point), true };
                    player->ForEachPerkEntry(static_cast<std::uint8_t>(point), first);
                    if (first.visited != 1) {
                        return Step::fail(std::format("entry point {}: a visit answering 0 didn't stop it ({} visits)", point, first.visited));
                    }
                }
                points += all.visited > 0;
                visited += all.visited;
            }
            ctx.note("player", std::format("{} entries at {} entry points", visited, points));
            return Step::pass(std::format("{} perk entries match their classes", entries));
        });

    // A perk with a value-modifier ability added to the player: its ability's active effect arrives, and the effect's
    // C++ class (by RTTI) holds what the engine put there; every other value modifier on the player is checked too.
    REBENCH_PROBE("S30", "active-effects", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "ValueModifierEffect and DualValueModifierEffect fields on the player's active effects, after Actor::AddPerk "
                           "of a perk with a value-modifier ability (BGSAbilityPerkEntry)",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<EffectsState>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                state.perk = findAbilityPerk();
                if (!state.perk) {
                    return Step::fail("no perk with a value-modifier ability");
                }
                for (auto* entry : state.perk->perkEntries) {
                    if (entry && entry->GetType() == RE::PERK_ENTRY_TYPE::kAbility) {
                        state.ability = static_cast<RE::BGSAbilityPerkEntry*>(entry)->ability;
                        break;
                    }
                }
                ctx.note("perk", std::format("{:08X}, ability {:08X}", state.perk->GetFormID(), state.ability->GetFormID()));
                player->AddPerk(state.perk);
                return Step::next();
            }
            auto* list = player->GetActiveEffectList();
            const bool arrived = list && std::ranges::any_of(list->data, [&](const auto& effect) {
                return effect && effect->spell == state.ability;
            });
            if (!arrived) {
                return ctx.step() < 50 ? Step::next() : Step::fail("the ability's effect never arrived");
            }
            std::uint32_t checked = 0;
            std::map<std::string, std::uint32_t> classes;
            if (auto problem = checkPlayerEffects(checked, classes); !problem.empty()) {
                return Step::fail(problem);
            }
            std::string seen;
            for (const auto& [name, count] : classes) {
                seen += std::format("{}{} {}", seen.empty() ? "" : ", ", name, count);
            }
            ctx.note("classes", seen);
            return checked ? Step::pass(std::format("{} value modifiers hold their settings' actor values", checked)) : Step::fail("no value modifier on the player");
        });

    // Each running quest's aliases: GetAliasIndex and GetAlias against the aliases array, DoGetAliasedRef and the first
    // of a collection (GetAliasCollectionRef) against GetAliasedRef (tested), IsAliasedRef for what it holds, a location
    // alias's GetAliasedLoc by form type; GetTopicArray against the quest's topics and branched dialogue maps, and
    // BGSStoryTeller::GetIsQuestStarted for every running quest. IsFormReserved is noted for the references.
    REBENCH_PROBE("S30", "quest-aliases", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESQuest::GetAliasIndex, GetAlias, DoGetAliasedRef, GetAliasCollectionRef, IsAliasedRef, GetAliasedLoc, "
                           "GetTopicArray, IsFormReserved; BGSStoryTeller::GetIsQuestStarted",
        },
        [](Context& ctx) -> Step {
            auto* teller = RE::BGSStoryTeller::GetSingleton();
            std::uint32_t quests = 0, refs = 0, collections = 0, locations = 0, reserved = 0, notStarted = 0;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest || !quest->HasFlag(RE::QuestFlag::kEnabled)) {
                    continue;
                }
                ++quests;
                notStarted += !teller->GetIsQuestStarted(quest);
                for (std::uint32_t type = 2; type < 8; ++type) {
                    if (quest->GetTopicArray(static_cast<RE::DIALOGUE_TYPE>(type), nullptr) != &quest->topics[type - 2]) {
                        return Step::fail(std::format("{:08X}: GetTopicArray {} isn't topics[{}]", quest->GetFormID(), type, type - 2));
                    }
                }
                for (std::uint32_t type = 0; type < 2; ++type) {
                    for (const auto& [branch, topics] : quest->branchedDialogues[type]) {
                        if (quest->GetTopicArray(static_cast<RE::DIALOGUE_TYPE>(type), branch) != topics) {
                            return Step::fail(std::format("{:08X}: GetTopicArray of a branch isn't its map's", quest->GetFormID()));
                        }
                    }
                }
                for (std::uint32_t index = 0; index < quest->aliases.size(); ++index) {
                    auto* alias = quest->aliases[index];
                    if (!alias) {
                        continue;
                    }
                    if (quest->GetAliasIndex(alias->aliasID) != index || quest->GetAlias(alias->aliasID) != alias) {
                        return Step::fail(std::format("{:08X}: alias {} isn't found at its index {}", quest->GetFormID(), alias->aliasID, index));
                    }
                    const std::string_view kind = alias->QType().c_str();
                    if (kind == "Loc") {
                        auto* location = quest->GetAliasedLoc(alias->aliasID);
                        if (location && location->GetFormType() != RE::ENUM_FORM_ID::kLCTN) {
                            return Step::fail(std::format("{:08X}: a location alias holds a {}", quest->GetFormID(), className(location)));
                        }
                        locations += location != nullptr;
                        continue;
                    }
                    RE::BSPointerHandle<RE::TESObjectREFR> tested, direct, first;
                    quest->GetAliasedRef(&tested, alias->aliasID);
                    quest->aliasAccessLock.lock_read();
                    quest->DoGetAliasedRef(&direct, alias->aliasID);
                    quest->GetAliasCollectionRef(&first, alias->aliasID, 0);
                    quest->aliasAccessLock.unlock_read();
                    if (direct != tested || (kind == "RefColl" && first != tested)) {
                        return Step::fail(std::format("{:08X} alias {}: DoGetAliasedRef or the collection's first isn't GetAliasedRef's", quest->GetFormID(), alias->aliasID));
                    }
                    if (tested && !quest->IsAliasedRef(alias->aliasID, tested)) {
                        return Step::fail(std::format("{:08X} alias {}: IsAliasedRef denies the reference it holds", quest->GetFormID(), alias->aliasID));
                    }
                    if (tested) {
                        ++(kind == "RefColl" ? collections : refs);
                        if (const auto reference = tested.get()) {
                            reserved += RE::TESQuest::IsFormReserved(reference->GetFormID());
                        }
                    }
                }
            }
            ctx.note("aliases", std::format("{} references, {} collections, {} locations held; {} references reserved", refs, collections, locations, reserved));
            ctx.note("story teller", std::format("{} of {} running quests not in its arrays", notStarted, quests));
            if (!refs) {
                return Step::fail("no running quest holds a reference");
            }
            return Step::pass(std::format("the aliases of {} running quests read right", quests));
        });

    // Every scene: GetActors against the template chain walked here, GetActorCount its size, QPlayerDialogueScene and
    // QAllowDialogueCamera against the flags at the chain's end, GetLastTarget the target field, and GetReferencesSceneID
    // of the player an actor alias of the scene whose quest alias holds the player (GetAliasedRef, tested).
    REBENCH_PROBE("S30", "scenes", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSScene::GetActors, GetActorCount, QPlayerDialogueScene, QAllowDialogueCamera, GetLastTarget, GetLastSpeaker, "
                           "GetReferencesSceneID",
        },
        [](Context& ctx) -> Step {
            std::uint32_t scenes = 0, playerDialogue = 0, camera = 0, playerScenes = 0;
            auto* player = RE::PlayerCharacter::GetSingleton();
            for (auto* scene : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSScene>()) {
                if (!scene) {
                    continue;
                }
                ++scenes;
                auto* end = scene;
                for (int depth = 0; end->templateScene && depth < 16; ++depth) {
                    end = end->templateScene;
                }
                const bool dialogue = (end->flags >> 5) & 1;
                const bool allow = (scene->flags >> 11) & 1;
                if (scene->GetActors() != &end->actors || scene->QPlayerDialogueScene() != dialogue || scene->QAllowDialogueCamera() != (dialogue ? !allow : allow)) {
                    return Step::fail(std::format("{:08X}: GetActors, QPlayerDialogueScene or QAllowDialogueCamera disagree with the flags", scene->GetFormID()));
                }
                if (!scene->templateScene && scene->GetActorCount() != scene->actors.size()) {
                    return Step::fail(std::format("{:08X}: GetActorCount {} for {} actors", scene->GetFormID(), scene->GetActorCount(), scene->actors.size()));
                }
                RE::BSPointerHandle<RE::TESObjectREFR> target, speaker;
                scene->GetLastTarget(&target);
                if (target != scene->targetRef) {
                    return Step::fail(std::format("{:08X}: GetLastTarget isn't targetRef", scene->GetFormID()));
                }
                if (scene->speakerID == 0xFFFFFFFE) {
                    scene->GetLastSpeaker(&speaker);
                    if (speaker != player->GetHandle()) {
                        return Step::fail(std::format("{:08X}: GetLastSpeaker of the player's ID isn't the player", scene->GetFormID()));
                    }
                }
                playerDialogue += dialogue;
                camera += scene->QAllowDialogueCamera();
                const auto sceneID = scene->parentQuest ? scene->GetReferencesSceneID(player) : 0xFFFFFFFF;
                if (sceneID != 0xFFFFFFFF) {
                    RE::BSPointerHandle<RE::TESObjectREFR> held;
                    scene->parentQuest->GetAliasedRef(&held, sceneID);
                    const auto* actors = scene->GetActors();
                    if (held != player->GetHandle() || !actors || std::ranges::find(*actors, sceneID) == actors->end()) {
                        return Step::fail(std::format("{:08X}: GetReferencesSceneID gives {}, which isn't an actor of it holding the player", scene->GetFormID(), sceneID));
                    }
                    ++playerScenes;
                }
            }
            ctx.note("scenes", std::format("{}: {} player dialogue, {} allow the dialogue camera, the player an actor of {}", scenes, playerDialogue, camera, playerScenes));
            return Step::pass(std::format("{} scenes read right", scenes));
        });

    // Edits that leave traces another read sees: SetPlayerWalkAway sets and clears kPlayerWalkedAway on a scene without
    // kNoPlayerExitDialogue, SetLastSpeakerID moves speakerID of a player dialogue scene (put back after), and the
    // dialogue state ClearData resets with the menu closed: menuOpen false, no input layer, reLookTimer -1.
    // SpeakerShutMenu with the menu closed changes nothing.
    REBENCH_PROBE("S30", "scene-edits", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSScene::SetPlayerWalkAway, SetLastSpeakerID; MenuTopicManager::ClearData, SpeakerShutMenu",
        },
        [](Context& ctx) -> Step {
            RE::BGSScene* walk = nullptr;
            RE::BGSScene* talk = nullptr;
            for (auto* scene : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSScene>()) {
                if (!scene || scene->templateScene || (scene->niFlags.flags & 0x1)) {
                    continue;
                }
                if (!walk && !((scene->flags >> 6) & 1)) {
                    walk = scene;
                }
                if (!talk && ((scene->flags >> 5) & 1)) {
                    talk = scene;
                }
            }
            if (!walk || !talk) {
                return Step::fail("no idle scene to edit");
            }
            const auto before = walk->niFlags.flags;
            walk->SetPlayerWalkAway(true);
            const bool set = walk->niFlags.flags & 0x200;
            walk->SetPlayerWalkAway(false);
            const bool cleared = !(walk->niFlags.flags & 0x200);
            walk->niFlags.flags = before;
            const auto speaker = talk->speakerID;
            talk->SetLastSpeakerID(7);
            const auto moved = talk->speakerID;
            talk->speakerID = speaker;
            ctx.note("scenes", std::format("walk {:08X}: set {}, cleared {}; talk {:08X}: speakerID {} after 7", walk->GetFormID(), set, cleared, talk->GetFormID(), moved));
            if (!set || !cleared || moved != 7) {
                return Step::fail("SetPlayerWalkAway or SetLastSpeakerID left no trace");
            }
            auto* topics = RE::MenuTopicManager::GetSingleton();
            if (topics->menuOpen) {
                return Step::fail("the dialogue menu is open");
            }
            topics->SpeakerShutMenu(nullptr, nullptr, false);
            topics->ClearData();
            ctx.note("dialogue", std::format("menuOpen {}, input layer {}, reLookTimer {}", topics->menuOpen, static_cast<bool>(topics->inputLayer), topics->reLookTimer));
            if (topics->menuOpen || static_cast<bool>(topics->inputLayer) || !common::fEqual(topics->reLookTimer, -1.0f)) {
                return Step::fail("ClearData left the dialogue state");
            }
            return Step::pass();
        });

    namespace
    {
        struct SoundState
        {
            RE::BSSoundHandle handle;
            std::uint32_t first{ 0 };
            std::uint32_t playingFrames{ 0 };
        };

        constexpr const char* SUBTITLE = "RE Bench S30";

        /**
         * Whether the subtitle queue holds a line of the player with the probe's text, read under the manager's lock.
         */
        bool queued()
        {
            auto* manager = RE::SubtitleManager::GetSingleton();
            const auto handle = RE::PlayerCharacter::GetSingleton()->GetHandle();
            RE::BSAutoReadLock lock{ RE::SubtitleManager::GetRWLock() };
            return std::ranges::any_of(manager->subtitlePriorityArray, [&](const RE::SubtitleInfo& info) {
                return info.speaker == handle && std::string_view{ info.subtitleText.c_str() } == SUBTITLE;
            });
        }
    }

    // ShowSubtitle puts the player's line in SubtitleManager's queue and HideSubtitle takes it out (the queue read
    // directly). The audio listener: GetListenerPosition is the listener's own position, GetListenerDistanceSq the
    // square of the tested GetListenerDistance. A sound played with a handle (PlaySoundDescriptorWithHandle, tested):
    // GetPlaybackPosition moves on while it plays, and is 0 for an empty handle.
    REBENCH_PROBE("S30", "subtitles-and-audio", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 90,
            .description = "SubtitleManager::ShowSubtitle, HideSubtitle; BSAudio::GetListenerPosition, BSAudioManager::GetListenerDistanceSq, "
                           "BSSoundHandle::GetPlaybackPosition",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<SoundState>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                // outside dialogue ShowSubtitle takes a line only while bGeneralSubtitles:Interface is on (VR 0x1330550)
                auto* subtitles = RE::SubtitleManager::GetSingleton();
                auto* general = RE::GetINISetting("bGeneralSubtitles:Interface");
                const bool wasOn = general && general->GetBinary();
                if (general) {
                    general->SetBinary(true);
                }
                subtitles->ShowSubtitle(player, RE::BSFixedStringCS{ SUBTITLE }, nullptr, true);
                const bool shown = queued();
                subtitles->HideSubtitle(player);
                if (general) {
                    general->SetBinary(wasOn);
                }
                ctx.note("general subtitles", general ? (wasOn ? "on" : "off, turned on for the call") : "no setting");
                const bool hidden = !queued();
                ctx.note("subtitle", std::format("queued {}, gone after HideSubtitle {}", shown, hidden));
                if (!hidden) {
                    return Step::fail("HideSubtitle left the line in the queue");
                }
                if (!shown) {
                    return Step::fail("ShowSubtitle queued nothing (the subtitle settings may be off)");
                }
                auto* audio = RE::BSXAudio2Audio::GetSingleton();
                auto* manager = RE::BSAudioManager::GetSingleton();
                if (!audio || !audio->listener || !manager) {
                    return Step::fail("no audio listener");
                }
                const auto& position = audio->GetListenerPosition();
                if (&position != &audio->listener->position) {
                    return Step::fail("GetListenerPosition isn't the listener's position");
                }
                const auto point = player->data.location;
                const float distance = manager->GetListenerDistance(point);
                const float squared = manager->GetListenerDistanceSq(point);
                ctx.note("listener", std::format("player {:.0f} from the listener, squared {:.0f}", distance, squared));
                if (std::fabs(squared - distance * distance) > 1.0f + 0.001f * squared) {
                    return Step::fail("GetListenerDistanceSq isn't GetListenerDistance squared");
                }
                RE::BSSoundHandle empty;
                if (empty.GetPlaybackPosition() != 0) {
                    return Step::fail("an empty handle has a playback position");
                }
                RE::BGSSoundDescriptorForm* sound = nullptr;
                for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSSoundDescriptorForm>()) {
                    const char* id = form ? form->GetFormEditorID() : nullptr;
                    if (id && std::string_view{ id }.starts_with("UIMenuOK") && !form->GetIsLoop()) {
                        sound = form;
                        break;
                    }
                }
                if (!sound || !RE::BGSAudio::PlaySoundDescriptorWithHandle(state.handle, sound, 0, &point, nullptr)) {
                    return Step::fail("no sound played");
                }
                return Step::next();
            }
            const auto position = state.handle.GetPlaybackPosition();
            if (ctx.step() == 1) {
                state.first = position;
                return Step::next();
            }
            // the sound starts on a later frame: wait for it to move while the engine still has it
            state.playingFrames += state.handle.IsPlaying();
            if (position <= state.first && state.handle.IsValid() && ctx.step() < 80) {
                return Step::next();
            }
            ctx.note("playback",
                std::format("{} at the first frame, {} at frame {}; playing for {} frames, valid {}",
                    state.first,
                    position,
                    ctx.step(),
                    state.playingFrames,
                    state.handle.IsValid()));
            state.handle.Stop();
            return position > state.first ? Step::pass() : Step::fail("GetPlaybackPosition didn't move while the sound played");
        });

    // Form components and categories, read against the components themselves: GetPickupSound/GetPutdownSound without
    // the default are the item's BGSPickupPutdownSounds fields, GetFormEnchanting/GetFormBaseCharge without extra data the
    // TESEnchantableForm's (when set). The BGSAudio category getters each give a sound category whose parent chain ends
    // at the master category, which has no parent.
    REBENCH_PROBE("S30", "form-sounds", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSPickupPutdownSounds::GetPickupSound, GetPutdownSound; TESEnchantableForm::GetFormEnchanting, GetFormBaseCharge; "
                           "BGSAudio's sound category getters",
        },
        [](Context& ctx) -> Step {
            auto* data = RE::TESDataHandler::GetSingleton();
            std::uint32_t sounds = 0, defaults = 0, enchanted = 0;
            for (auto* weapon : data->GetFormArray<RE::TESObjectWEAP>()) {
                auto* component = weapon ? weapon->As<RE::BGSPickupPutdownSounds>() : nullptr;
                if (!component) {
                    continue;
                }
                if (RE::BGSPickupPutdownSounds::GetPickupSound(weapon, false) != component->pickupSound ||
                    RE::BGSPickupPutdownSounds::GetPutdownSound(weapon, false) != component->putdownSound) {
                    return Step::fail(std::format("{:08X}: the pickup or putdown sound isn't the component's", weapon->GetFormID()));
                }
                sounds += component->pickupSound != nullptr;
                defaults += !component->pickupSound && RE::BGSPickupPutdownSounds::GetPickupSound(weapon, true);
            }
            for (auto* armor : data->GetFormArray<RE::TESObjectARMO>()) {
                auto* component = armor ? armor->As<RE::TESEnchantableForm>() : nullptr;
                if (!component || !component->formEnchanting) {
                    continue;
                }
                ++enchanted;
                if (RE::TESEnchantableForm::GetFormEnchanting(armor, nullptr) != component->formEnchanting ||
                    (component->amountOfEnchantment && RE::TESEnchantableForm::GetFormBaseCharge(armor, nullptr) != component->amountOfEnchantment)) {
                    return Step::fail(std::format("{:08X}: the enchantment or charge isn't the component's", armor->GetFormID()));
                }
            }
            ctx.note("components", std::format("{} weapon pickup sounds, {} from the defaults; {} enchanted armors", sounds, defaults, enchanted));
            using Getter = RE::BGSSoundCategory* (*)();
            const std::array<std::pair<const char*, Getter>, 12> getters = { {
                { "pip-boy radio", &RE::BGSAudio::GetPipboyRadioSoundCategory },
                { "world radio", &RE::BGSAudio::GetWorldRadioSoundCategory },
                { "player voice", &RE::BGSAudio::GetPlayerVoiceSoundCategory },
                { "dialogue voice", &RE::BGSAudio::GetDialogVoiceSoundCategory },
                { "other voice", &RE::BGSAudio::GetNonDialogVoiceSoundCategory },
                { "faded in dialogue", &RE::BGSAudio::GetFadeFXDuringDialogueSoundCategory },
                { "master", &RE::BGSAudio::GetMasterSoundCategory },
                { "holotape", &RE::BGSAudio::GetHolotapeSoundCategory },
                { "paused in loading", &RE::BGSAudio::GetPauseDuringLoadingMenuCategory },
                { "music", &RE::BGSAudio::GetMusicCategory },
                { "main menu", &RE::BGSAudio::GetMainMenuSoundCategory },
                { "weather", &RE::BGSAudio::GetWeatherSoundCategory },
            } };
            auto* master = RE::BGSAudio::GetMasterSoundCategory();
            if (!master || master->parentCategory) {
                return Step::fail("no master category, or it has a parent");
            }
            std::string names;
            for (const auto& [name, get] : getters) {
                auto* category = get();
                if (!category || category->GetFormType() != RE::ENUM_FORM_ID::kSNCT) {
                    return Step::fail(std::format("the {} category is a {}", name, className(category)));
                }
                auto* root = category;
                for (int depth = 0; root->parentCategory && depth < 16; ++depth) {
                    root = root->parentCategory;
                }
                if (root != master) {
                    return Step::fail(std::format("the {} category ({}) isn't under the master", name, category->GetFormEditorID()));
                }
                names += std::format("{}{} {}", names.empty() ? "" : ", ", name, category->GetFormEditorID());
            }
            ctx.note("categories", names);
            return Step::pass();
        });

    // An effect item made by EffectItem::Create (the engine's constructor on the game's heap) holds the setting,
    // magnitude, duration and area it was given in the engine's order (data.duration at 8, data.area at 4, as RobCo
    // Patcher VR passes them), no conditions, and the raw cost the engine computes from the setting's base cost (above 0
    // for a setting with one); Destroy then runs the engine's destructor and frees it. A C++ EffectItem{} stays zeroed.
    REBENCH_PROBE("S30", "effect-item", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "EffectItem::Create and Destroy (the engine's constructor and destructor)",
        },
        [](Context& ctx) -> Step {
            RE::EffectSetting* setting = nullptr;
            std::uint32_t settings = 0, withAV = 0, withCost = 0;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::EffectSetting>()) {
                if (!form) {
                    continue;
                }
                ++settings;
                withAV += form->data.primaryAV != nullptr;
                withCost += form->data.baseCost > 0.0f;
                if (form->data.baseCost > 0.0f && (!setting || (!setting->data.primaryAV && form->data.primaryAV))) {
                    setting = form;
                }
            }
            ctx.note("settings", std::format("{}: {} with an actor value, {} with a base cost", settings, withAV, withCost));
            if (!setting) {
                return Step::fail("no effect setting with a base cost");
            }
            const RE::EffectItem plain{};
            if (plain.effectSetting || plain.conditions || plain.data.duration != 0) {
                return Step::fail("EffectItem{} isn't zeroed");
            }
            auto* item = RE::EffectItem::Create(setting, 5.0f, 10, 3);
            if (!item) {
                return Step::fail("Create gave no item");
            }
            ctx.note("item",
                std::format("setting {:08X}, magnitude {}, duration {}, area {}, raw cost {}",
                    setting->GetFormID(),
                    item->data.magnitude,
                    item->data.duration,
                    item->data.area,
                    item->rawCost));
            const bool right = item->effectSetting == setting && common::fEqual(item->data.magnitude, 5.0f) && item->data.duration == 10 && item->data.area == 3 &&
                               !item->conditions && item->rawCost > 0.0f;
            RE::EffectItem::Destroy(item);
            return right ? Step::pass() : Step::fail("the constructor's fields aren't the arguments");
        });
}
