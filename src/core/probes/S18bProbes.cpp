// Slice S18b: the character editor, the magic casters, and the save list.

#include <cstring>
#include <filesystem>
#include "core/game/ActorValues.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr std::uint32_t STIMPAK = 0x00023736;
        constexpr auto INSTANT = static_cast<RE::MagicSystem::CastingSource>(3);

        bool isClass(const void* object, std::string_view name)
        {
            const auto found = re::rttiName(object);
            return found && found->name == name;
        }

        std::string classOf(const void* object)
        {
            const auto found = re::rttiName(object);
            return found ? found->name : std::string("no RTTI");
        }

        void runConsole(const std::string& command)
        {
            RE::Console::ExecuteCommand(command.c_str());
        }

        float health(RE::Actor& actor)
        {
            return actor.GetActorValue(*RE::ActorValue::GetSingleton()->health);
        }

        /**
         * The player's caster for instant spells: an ActorMagicCaster by RTTI whose fields and getters name the player
         * and the source it was asked for.
         */
        std::optional<std::string> wrongActorCaster(Context& ctx, RE::PlayerCharacter& player, RE::MagicCaster* caster)
        {
            if (!caster) {
                return "the player has no instant caster";
            }
            if (!isClass(caster, "ActorMagicCaster")) {
                return std::format("the player's caster is a {}", classOf(caster));
            }
            auto* actorCaster = static_cast<RE::ActorMagicCaster*>(caster);
            ctx.note("player caster",
                std::format("source {}, flags {:#x}, magic node {}",
                    std::to_underlying(actorCaster->castingSource),
                    actorCaster->flags,
                    static_cast<const void*>(actorCaster->magicNode)));
            if (actorCaster->actor != &player || caster->GetCasterAsActor() != &player || caster->GetCasterStatsObject() != &player) {
                return "the caster's actor isn't the player";
            }
            if (actorCaster->castingSource != INSTANT || caster->GetCastingSource() != INSTANT) {
                return std::format("source {} for the instant caster", std::to_underlying(caster->GetCastingSource()));
            }
            if (caster->GetIsDualCasting() != ((actorCaster->flags & 1) != 0)) {
                return "dual casting isn't bit 0 of flags";
            }
            if (static_cast<void*>(caster->GetMagicNode()) != static_cast<void*>(actorCaster->magicNode)) {
                return "GetMagicNode isn't magicNode";
            }
            if (!isClass(static_cast<RE::SimpleAnimationGraphManagerHolder*>(actorCaster), "ActorMagicCaster") ||
                !isClass(static_cast<RE::BSTEventSink<RE::BSAnimationGraphEvent>*>(actorCaster), "ActorMagicCaster")) {
                return "a base of ActorMagicCaster isn't at its offset";
            }
            if (!isClass(&actorCaster->castingArtData, "RefAttachTechniqueInput")) {
                return std::format("castingArtData is a {}", classOf(&actorCaster->castingArtData));
            }
            return std::nullopt;
        }

        /**
         * A reference that isn't an actor gets a NonActorMagicCaster, kept in its extra data, whose ref is that reference.
         */
        std::optional<std::string> wrongNonActorCaster(Context& ctx)
        {
            const auto ref = re::findInPlayerCell([](RE::TESObjectREFR& candidate) {
                return !candidate.IsActor() && candidate.Get3D() && candidate.GetObjectReference();
            });
            if (!ref) {
                return "no reference in the player's cell";
            }
            auto* caster = ref->GetMagicCaster(INSTANT);
            if (!caster) {
                return "the reference gives no caster";
            }
            ctx.note("reference caster", std::format("{:08X}: {}", ref->GetFormID(), classOf(caster)));
            if (!isClass(caster, "NonActorMagicCaster")) {
                return std::format("the reference's caster is a {}", classOf(caster));
            }
            auto* nonActor = static_cast<RE::NonActorMagicCaster*>(caster);
            if (nonActor->ref != ref.get() || caster->GetCasterStatsObject() != ref.get()) {
                return "the caster's ref isn't the reference";
            }
            if (caster->GetCasterAsActor() != nonActor->blameActor.get().get()) {
                return "GetCasterAsActor isn't the blamed actor";
            }
            auto* extra = static_cast<RE::BSExtraData*>(nonActor);
            if (!isClass(extra, "NonActorMagicCaster") || extra->GetExtraType() != RE::ExtraMagicCaster::TYPE) {
                return std::format("the extra data part is a {} of type {}", classOf(extra), std::to_underlying(extra->GetExtraType()));
            }
            return std::nullopt;
        }

        /**
         * The game's own constants for its magic item classes, against MagicSystem's enums.
         */
        template <class T>
        std::optional<std::string> wrongTypes(Context& ctx, std::string_view name, RE::MagicSystem::SpellType type, RE::MagicSystem::CastingType casting)
        {
            const auto& forms = RE::TESDataHandler::GetSingleton()->GetFormArray<T>();
            ctx.note(std::string(name), std::format("{} forms", forms.size()));
            for (auto* form : forms) {
                if (form->GetSpellType() != type || form->GetCastingType() != casting) {
                    return std::format("{} {:08X}: type {}, casting {}",
                        name,
                        form->GetFormID(),
                        std::to_underlying(form->GetSpellType()),
                        std::to_underlying(form->GetCastingType()));
                }
            }
            return std::nullopt;
        }
    }

    // The player's instant caster and a reference's caster, by RTTI and by what their getters give
    REBENCH_PROBE("S18b", "magic-casters", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the player's instant caster is an ActorMagicCaster naming the player; a reference's is a NonActorMagicCaster in its extra data naming it",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (const auto wrong = wrongActorCaster(ctx, *player, player->GetMagicCaster(INSTANT))) {
                return Step::fail(*wrong);
            }
            if (const auto wrong = wrongNonActorCaster(ctx)) {
                return Step::fail(*wrong);
            }
            return Step::pass("both casters read right");
        });

    // A Stimpak cast on the damaged player through MagicCaster::CastSpellImmediate heals them
    REBENCH_PROBE("S18b", "cast-spell", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "CastSpellImmediate of a Stimpak on the damaged player raises their health",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                float damaged = 0.0f;
            };
            auto& state = ctx.state<State>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto& value = *RE::ActorValue::GetSingleton()->health;
            if (ctx.step() == 0) {
                f4cf::game::setCurrentActorValue(*player, value, f4cf::game::getMaxActorValue(*player, value) * 0.5f);
                return Step::next();
            }
            if (ctx.step() == 1) {
                state.damaged = health(*player);
                auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
                if (!stimpak) {
                    return Step::fail("no Stimpak form");
                }
                player->GetMagicCaster(INSTANT)->CastSpellImmediate(stimpak, true, player, 1.0f, false, 0.0f, player);
                return Step::next();
            }
            const float now = health(*player);
            if (now > state.damaged + 1.0f) {
                ctx.note("health", std::format("{} to {}", state.damaged, now));
                return Step::pass("the Stimpak heals");
            }
            return ctx.frame() < 290 ? Step::next() : Step::fail(std::format("health stays {} after the cast", now));
        });

    // MagicCaster::Cast (the engine's FindTargets) delivers a Stimpak set as the instant caster's current spell to the player
    REBENCH_PROBE("S18b", "cast-find-targets", Safety::Crashy,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "MagicCaster::Cast of the instant caster with a Stimpak as its spell hits one target and heals the damaged player",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                float damaged = 0.0f;
            };
            auto& state = ctx.state<State>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto& value = *RE::ActorValue::GetSingleton()->health;
            if (ctx.step() == 0) {
                f4cf::game::setCurrentActorValue(*player, value, f4cf::game::getMaxActorValue(*player, value) * 0.5f);
                return Step::next();
            }
            if (ctx.step() == 1) {
                state.damaged = health(*player);
                auto* caster = player->GetMagicCaster(INSTANT);
                auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
                auto* previous = caster->currentSpell;
                caster->currentSpell = stimpak;
                std::uint32_t targets = 0;
                const bool cast = caster->Cast(1.0f, &targets, nullptr, true, false);
                caster->currentSpell = previous;
                ctx.note("cast", std::format("{}, {} targets", cast, targets));
                if (targets == 0) {
                    return Step::fail("no target");
                }
                return Step::next();
            }
            const float now = health(*player);
            if (now > state.damaged + 1.0f) {
                return Step::pass("the Stimpak reached the player");
            }
            return ctx.frame() < 290 ? Step::next() : Step::fail(std::format("health stays {}", now));
        });

    // MagicSystem's enums against the constants the game's magic item classes return
    REBENCH_PROBE("S18b", "spell-types", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "every potion, ingredient and scroll gives the SpellType and CastingType its class returns; spells' types are in the enum",
        },
        [](Context& ctx) -> Step {
            using namespace RE::MagicSystem;
            if (auto wrong = wrongTypes<RE::AlchemyItem>(ctx, "potions", SpellType::kPotion, CastingType::kFireAndForget)) {
                return Step::fail(*wrong);
            }
            if (auto wrong = wrongTypes<RE::IngredientItem>(ctx, "ingredients", SpellType::kIngredient, CastingType::kFireAndForget)) {
                return Step::fail(*wrong);
            }
            for (auto* potion : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::AlchemyItem>()) {
                if (potion->GetDelivery() != Delivery::kSelf) {
                    return Step::fail(std::format("potion {:08X} delivery {}", potion->GetFormID(), std::to_underlying(potion->GetDelivery())));
                }
            }
            // the records may give an ability any casting type (Fallout4.esm has fire-and-forget ones): most are constant
            std::map<int, int> types;
            int abilities = 0, constantAbilities = 0;
            for (auto* spell : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::SpellItem>()) {
                const auto type = spell->GetSpellType();
                ++types[std::to_underlying(type)];
                if (std::to_underlying(type) > std::to_underlying(SpellType::kScroll)) {
                    return Step::fail(std::format("spell {:08X} of type {}", spell->GetFormID(), std::to_underlying(type)));
                }
                if (std::to_underlying(spell->GetCastingType()) > std::to_underlying(CastingType::kConcentration)) {
                    return Step::fail(std::format("spell {:08X} cast {}", spell->GetFormID(), std::to_underlying(spell->GetCastingType())));
                }
                if (type == SpellType::kAbility) {
                    ++abilities;
                    constantAbilities += spell->GetCastingType() == CastingType::kConstantEffect;
                }
            }
            ctx.note("abilities", std::format("{} of {} constant effect", constantAbilities, abilities));
            if (constantAbilities * 2 < abilities) {
                return Step::fail("most abilities aren't kConstantEffect");
            }
            std::string counts;
            for (const auto& [type, count] : types) {
                counts += std::format("{}:{} ", type, count);
            }
            ctx.note("spell types", counts);
            if (!types.contains(std::to_underlying(SpellType::kAbility)) || !types.contains(std::to_underlying(SpellType::kSpell))) {
                return Step::fail("no abilities or no spells");
            }
            return Step::pass("the enums fit the game's constants");
        });

    // TESNPC::SetHairColor on the player's base: its head data then holds that colour
    REBENCH_PROBE("S18b", "hair-color", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "SetHairColor puts a colour form in the player's head data, and the first one back again",
        },
        [](Context& ctx) -> Step {
            auto* npc = RE::PlayerCharacter::GetSingleton()->GetNPC();
            const auto& colors = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSColorForm>();
            auto* first = npc->headRelatedData ? npc->headRelatedData->hairColor : nullptr;
            auto* other = colors.empty() ? nullptr : colors[0] != first ? colors[0] : colors[colors.size() - 1];
            if (!other || other == first) {
                return Step::fail("no other colour form");
            }
            npc->SetHairColor(other);
            const bool set = npc->headRelatedData && npc->headRelatedData->hairColor == other;
            ctx.note("colour", std::format("{:08X} to {:08X}", first ? first->GetFormID() : 0, other->GetFormID()));
            if (first) {
                npc->SetHairColor(first);
            }
            return set ? Step::pass("the head data holds the colour") : Step::fail("the head data doesn't hold the colour");
        });

    namespace
    {
        // the two editors LooksMenu makes, one per edit mode; their globals aren't bound in FO4-CommonLib
        RE::BGSChargenUtils* chargenUtils()
        {
            static REL::Relocation<RE::BGSChargenUtils**> first{ REL::RelocationID(933771, 2696603, 933771, 4803944) };
            static REL::Relocation<RE::BGSChargenUtils**> second{ REL::RelocationID(1153132, 2696604, 1153132, 4803945) };
            return *first ? *first : *second;
        }

        Step checkLooksMenu(Context& ctx)
        {
            const auto menu = RE::UI::GetSingleton()->GetMenu<RE::LooksMenu>();
            if (!menu) {
                return Step::fail("no LooksMenu");
            }
            if (!isClass(menu.get(), "LooksMenu")) {
                return Step::fail(std::format("the menu is a {}", classOf(menu.get())));
            }
            if (!isClass(&menu->inputRepeatHandler, "LooksInputRepeatHandler")) {
                return Step::fail(std::format("inputRepeatHandler is a {}", classOf(&menu->inputRepeatHandler)));
            }
            if (menu->bracketExtents && !isClass(menu->bracketExtents, "BSGFxShaderFXTarget")) {
                return Step::fail(std::format("bracketExtents is a {}", classOf(menu->bracketExtents)));
            }
            ctx.note("regions", std::format("current {:#x}, last {:#x}", menu->currentRegionID, menu->lastRegionID));
            auto* utils = chargenUtils();
            if (!utils) {
                return Step::fail("no BGSChargenUtils");
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            ctx.note("editor",
                std::format("presets {}, hair colours {}, morph groups {}, preset {}",
                    utils->characterPresets ? utils->characterPresets->size() : 0,
                    utils->hairColors.size(),
                    utils->morphGroups.size(),
                    utils->lastCharacterPreset));
            if (utils->targetActor != player || utils->targetNPC != player->GetNPC()) {
                return Step::fail("the editor's target isn't the player");
            }
            if (!utils->cacheNPC || !isClass(utils->cacheNPC, "TESNPC")) {
                return Step::fail("cacheNPC isn't a TESNPC");
            }
            for (auto* color : utils->hairColors) {
                if (!isClass(color, "BGSColorForm")) {
                    return Step::fail(std::format("a hair colour is a {}", classOf(color)));
                }
            }
            std::string sizes;
            int nulls = 0;
            for (std::size_t i = 0; i < std::size(utils->headParts); ++i) {
                const auto& parts = utils->headParts[i];
                sizes += std::format("{} ", parts.size());
                for (std::uint32_t j = 0; j < parts.size(); ++j) {
                    auto* part = parts[j];
                    if (!part) {
                        ++nulls;
                    } else if (!isClass(part, "BGSHeadPart")) {
                        ctx.note("head parts", sizes);
                        return Step::fail(std::format("head part {} of array {} ({}) is a {}", j, i, static_cast<const void*>(part), classOf(part)));
                    }
                }
            }
            ctx.note("head parts", std::format("{}, {} null", sizes, nulls));
            if (utils->customizationData && utils->customizationData->layerCount > 128) {
                return Step::fail(std::format("FaceGenData has {} layers", utils->customizationData->layerCount));
            }
            return Step::pass("the menu and its editor read right");
        }
    }

    // Opens the character editor on the player and closes it again
    REBENCH_PROBE("S18b", "looks-menu", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 10,
            .description = "LooksMenu on the player: its members are of their classes by RTTI, and BGSChargenUtils edits the player",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = "LooksMenu",
                    .open = [](Context&) -> std::optional<std::string> {
                        runConsole("slm player");
                        return std::nullopt;
                    },
                    .check = checkLooksMenu });
        });

    // Saves under a name of its own, builds the save list, reads that save's entry, and deletes the save
    REBENCH_PROBE("S18b", "save-list", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2400,
            .byName = true,
            .description = "SAVES: the save list has the probe's save; its entry reads the player's level, the file is in the save folder; its DeleteGame deletes it",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                std::string name;
                int settled = 0;
            };
            auto& state = ctx.state<State>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (ctx.step() == 0) {
                state.name = ctx.makeSaveName();
                runConsole(std::format("save \"{}\"", state.name));
                return Step::next();
            }
            const auto* recent = manager->mostRecentSaveGame;
            state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
            if (state.settled < 60) {
                return ctx.frame() < 1800 ? Step::next() : Step::fail("the save wasn't written");
            }
            RE::BGSSaveLoadFileEntry* entry = nullptr;
            std::filesystem::path file;
            const auto result = [&]() -> Step {
                manager->BuildSaveGameList(manager->currentPlayerID);
                ctx.note("list", std::format("{} saves, built {}", manager->saveGameList.size(), manager->isSaveListBuilt));
                for (auto* candidate : manager->saveGameList) {
                    if (candidate && std::string_view(candidate->fileName).contains(state.name)) {
                        entry = candidate;
                    }
                }
                if (!entry) {
                    return Step::fail("the list hasn't the probe's save");
                }
                char folder[260]{};
                manager->GetSaveDirectoryPath(folder);
                file = std::filesystem::path(folder) / entry->fileName;
                if (file.extension() != ".fos") {
                    file += ".fos";
                }
                ctx.note("file", file.string());
                entry->LoadData();
                const auto level = RE::PlayerCharacter::GetSingleton()->GetLevel();
                ctx.note("entry",
                    std::format("{}: player {}, level {}, number {}, version {}, screenshot {}x{}, loaded {}, corrupt {}",
                        entry->fileName,
                        entry->playerName ? entry->playerName : "-",
                        entry->playerLevel,
                        entry->saveGameNumber,
                        entry->version,
                        entry->screenshotWidth,
                        entry->screenshotHeight,
                        entry->loaded,
                        entry->corrupt));
                if (!entry->loaded || entry->corrupt) {
                    return Step::fail("the entry's header isn't read");
                }
                if (entry->playerLevel != static_cast<std::uint32_t>(level)) {
                    return Step::fail(std::format("level {} in the entry, {} in the game", entry->playerLevel, level));
                }
                const auto text = [](const char* a_text) {
                    return a_text ? std::string(a_text) : std::string("(null)");
                };
                const char* playerName = RE::PlayerCharacter::GetSingleton()->GetDisplayFullName();
                ctx.note("strings",
                    std::format("player '{}' (game '{}'), title '{}', location '{}', play time '{}', race '{}'",
                        text(entry->playerName),
                        text(playerName),
                        text(entry->playerTitle),
                        text(entry->location),
                        text(entry->playTime),
                        text(entry->raceName)));
                // a save made by name has that name as its location; deviceID is whatever the list was built with
                ctx.note("deviceID", std::to_string(entry->deviceID));
                if (!entry->location || !std::string_view(entry->location).contains(state.name) || !entry->playTime) {
                    return Step::fail("the entry's location or play time are wrong");
                }
                if (playerName && playerName[0] && (!entry->playerName || std::strcmp(entry->playerName, playerName) != 0)) {
                    return Step::fail("the entry's player name isn't the player's");
                }
                if (!std::filesystem::exists(file)) {
                    return Step::fail("the save isn't in the save folder");
                }
                RE::SavefileMetadata metadata{};
                for (auto* other : manager->saveGameList) {
                    if (other && std::string_view(other->fileName).starts_with("Save")) {
                        metadata.FillDataFromFileName(other->fileName);
                        other->LoadData();
                        ctx.note("metadata",
                            std::format("{}: valid {}, number {} (entry {}), level {}",
                                other->fileName,
                                metadata.isValid,
                                metadata.saveGameNumber,
                                other->saveGameNumber,
                                metadata.playerLevel));
                        if (metadata.isValid && metadata.saveGameNumber != other->saveGameNumber) {
                            return Step::fail("the name's save number isn't the header's");
                        }
                        break;
                    }
                }
                return Step::pass("the entry reads its save");
            }();
            // the probe's own save goes through its entry's DeleteGame, as the Load menu's Delete does
            bool deletedByEntry = false;
            ctx.destroySave(state.name, [&] {
                if (entry && !file.empty()) {
                    const auto listed = manager->saveGameList.size();
                    entry->DeleteGame();
                    deletedByEntry = !std::filesystem::exists(file);
                    ctx.note("DeleteGame", std::format("file gone {}, list {} to {}", deletedByEntry, listed, manager->saveGameList.size()));
                }
                if (!deletedByEntry) {
                    manager->DeleteSaveFile(state.name.c_str());
                }
            });
            if (result.outcome == Step::Outcome::Pass && !deletedByEntry) {
                return Step::fail("DeleteGame left the save's file");
            }
            return result;
        });
}
