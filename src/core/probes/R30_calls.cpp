// Round 30 (R30), called and read: Papyrus's timers and registrations, script fragments, conveyor belts, VATS's highlight, textures,
// faces, precipitation, aliases, changed forms, gamepads, and the globals and small answers of the round.

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSBaseAliases.h"
#include "RE/Bethesda/BGSObjectVisibilityManager.h"
#include "RE/Bethesda/BGSSaveLoad.h"
#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSInputDeviceManager.h"
#include "RE/Bethesda/BSModelDB.h"
#include "RE/Bethesda/BSParticleShaderEmitter.h"
#include "RE/Bethesda/BSTextureDB.h"
#include "RE/Bethesda/DrawWorld.h"
#include "RE/Bethesda/GamePlayFormulas.h"
#include "RE/Bethesda/GameScript.h"
#include "RE/Bethesda/ImageSpaceModifier.h"
#include "RE/Bethesda/InitActionI.h"
#include "RE/Bethesda/PlayerRegionState.h"
#include "RE/Bethesda/Projectiles.h"
#include "RE/Bethesda/RadioManager.h"
#include "RE/Bethesda/VATS.h"
#include "RE/Bethesda/Workshop.h"
#include "RE/NetImmerse/NiExtraData.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r30_calls
{
    namespace
    {
        using namespace d_common;

        constexpr std::uint32_t BOBBY_PIN = 0xA;

        bool isNear(const float a_left, const float a_right, const float a_within)
        {
            return std::abs(a_left - a_right) <= a_within;
        }

        /**
         * Fails when a_name's INI setting exists and isn't a_value.
         */
        std::string isSetting(const char* a_name, const float a_value)
        {
            const auto* setting = RE::GetINISetting(a_name);
            return !setting || common::fEqual(setting->GetFloat(), a_value) ? "" : std::format("{} is {}, the global {}", a_name, setting->GetFloat(), a_value);
        }

        Step globals(Context& ctx)
        {
            using MULT = RE::ENUM_LOD_MULT;
            const std::array fades{ std::pair{ "fLODFadeOutMultObjects:LOD", MULT::kObjects },
                std::pair{ "fLODFadeOutMultItems:LOD", MULT::kItems },
                std::pair{ "fLODFadeOutMultActors:LOD", MULT::kActors } };
            std::string wrong;
            for (const auto& [name, type] : fades) {
                const float value = RE::BSFadeNode::GetFadeOutMultiplier(type);
                ctx.note(name, std::to_string(value));
                if (value < 0.0F || value > 1000.0F) {
                    wrong = std::format("{} is no fade multiplier", value);
                }
                if (const auto differs = isSetting(name, value); !differs.empty()) {
                    ctx.note("differs", differs);
                }
            }
            const float distance = RE::BSFadeNode::GetFadeDistanceMultiplier();
            ctx.note("fade distance",
                std::format("{}, fading {}, image space modifiers {}", distance, RE::BSFadeNode::GetFadeEnabled(), RE::ImageSpaceModifierInstance::GetEnabled()));
            if (wrong.empty()) {
                wrong = isSetting("fDistanceMultiplier:LOD", distance);
            }
            if (wrong.empty() && !RE::BSFadeNode::GetFadeEnabled()) {
                wrong = "fading is off";
            }
            if (wrong.empty() && RE::TES::IsLoadingMenuOpen()) {
                wrong = "the loading menu counts as open";
            }

            const auto camera = className(RE::DrawWorld::GetUICamera());
            ctx.note("menus' camera", camera);
            if (wrong.empty() && camera != "NiCamera") {
                wrong = "the menus' camera is a " + camera;
            }

            const auto status = *RE::Workshop::CurrentPlacementStatus;
            ctx.note("placement", std::to_string(std::to_underlying(status)));
            if (wrong.empty() && (std::to_underlying(status) < 0 || std::to_underlying(status) > 20)) {
                wrong = "the placement's status is no such value";
            }
            for (const auto* handle : { RE::Workshop::PlacementSupport.get(), RE::Workshop::CurrentPowerConnection.get(), RE::Workshop::FirstPowerConnection.get() }) {
                const auto reference = std::addressof(*handle)->get();
                if (wrong.empty() && reference && !reference->Is(RE::ENUM_FORM_ID::kREFR) && !reference->Is(RE::ENUM_FORM_ID::kACHR)) {
                    wrong = "a workshop handle leads to no reference";
                }
            }
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }

        REBENCH_PROBE("R30", "read-globals", Safety::Safe,
            {
                .kind = Kind::Read,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the fade multipliers against their INI settings, the switches of fading and image space modifiers, the menus' camera by its class and the "
                               "workshop's placement",
            },
            [](Context& ctx) -> Step {
                return globals(ctx);
            });

        Step managers(Context& ctx)
        {
            auto* regions = RE::PlayerRegionState::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (className(regions) != "PlayerRegionState") {
                return Step::fail("the region state is a " + className(regions));
            }
            const auto weather = className(regions->weatherRegion);
            const auto music = className(regions->regionMusic);
            const bool atBorder = regions->CurrentBorderRegionPointTest(player->data.location);
            ctx.note("regions",
                std::format("{} sounds, {} borders, weather {}, music {}, accuracy {}, distance {}, at a border {}",
                    regions->regionSounds.size(),
                    regions->borderRegions.size(),
                    weather,
                    music,
                    regions->occlusionAccuracy,
                    regions->lodDistanceModifier,
                    atBorder));
            if ((regions->weatherRegion && weather != "TESRegion") || (regions->regionMusic && music != "BGSMusicType") || regions->regionSounds.size() > 1000) {
                return Step::fail("a member of the region state holds another class");
            }
            if (atBorder != regions->inBorderRegion || (regions->borderRegions.empty() && atBorder)) {
                return Step::fail("the border test doesn't agree with what it keeps");
            }

            auto* manager = RE::Projectile::Manager::GetSingleton();
            if (!manager) {
                return Step::fail("no projectile manager");
            }
            std::size_t count = 0;
            {
                const RE::BSAutoLock lock{ manager->lock };
                for (const auto* list : { &manager->unlimited, &manager->limited, &manager->pending }) {
                    for (const auto& projectile : *list) {
                        ++count;
                        if (const auto name = className(projectile.get()); !name.ends_with("Projectile")) {
                            return Step::fail("the manager lists a " + name);
                        }
                    }
                }
            }
            ctx.note("projectiles", std::to_string(count));

            auto* sight = RE::BGSObjectVisibilityManager::GetSingleton();
            std::size_t boxes = 0;
            for (const auto& [handle, box] : sight->referenceBoxes) {
                const auto& half = box.halfExtent;
                if (++boxes > 2000) {
                    break;
                }
                if (!isNear(box.radius, std::sqrt(half.x * half.x + half.y * half.y + half.z * half.z), (std::max)(1.0F, box.radius * 0.05F))) {
                    return Step::fail(std::format("a box of {} {} {} has the radius {}", half.x, half.y, half.z, box.radius));
                }
            }
            for (const auto& [formID, box] : sight->objectVisibility) {
                if (!RE::TESForm::GetFormByID(formID) || box.minPoint.x > box.maxPoint.x || box.minPoint.z > box.maxPoint.z) {
                    return Step::fail(std::format("the box of {:08X} is none", formID));
                }
            }
            ctx.note("what hides", std::format("{} bases, {} references", sight->objectVisibility.size(), sight->referenceBoxes.size()));
            return Step::pass();
        }

        REBENCH_PROBE("R30", "read-managers", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description =
                    "the player's region state by its members' classes and the border test against its own answer, the projectile manager's lists, and the boxes that block sight",
            },
            [](Context& ctx) -> Step {
                return managers(ctx);
            });

        Step answers(Context& ctx)
        {
            std::array<char, 260> buffer{};
            RE::TESNPC::GetChargenModelName(buffer.data(), static_cast<std::uint32_t>(buffer.size()), "Actors\\Test.nif", false);
            const std::string male(buffer.data());
            RE::TESNPC::GetChargenModelName(buffer.data(), static_cast<std::uint32_t>(buffer.size()), "Actors\\Test.nif", true);
            const std::string female(buffer.data());
            ctx.note("face bones", male + " and " + female);
            if (!male.starts_with("Actors\\Test") || !male.ends_with("_faceBones.nif") || !female.contains("_female") || !female.ends_with("_faceBones.nif")) {
                return Step::fail("GetChargenModelName gives another name");
            }

            if (!RE::BGSAttackDataUtils::IsCombatEvent("meleeStart") || !RE::BGSAttackDataUtils::IsCombatEvent("syncAttackA") ||
                RE::BGSAttackDataUtils::IsCombatEvent("weaponFire")) {
                return Step::fail("IsCombatEvent doesn't go by the event's name");
            }

            const float drown = RE::GamePlayFormulas::CalculateDrowningDamage(1000);
            const float drownMore = RE::GamePlayFormulas::CalculateDrowningDamage(2000);
            ctx.note("drowning", std::format("{} of 1000, {} of 2000", drown, drownMore));
            if (drown <= 0.0F || !isNear(drownMore, drown * 2.0F, 2.0F)) {
                return Step::fail("the drowning damage is no share of the health");
            }

            for (std::uint32_t i = 0; i <= 6; ++i) {
                float chance = -1.0F;
                float wait = -1.0F;
                RE::GamePlayFormulas::GetDifficultyLegendaryMultipliers(static_cast<RE::DIFFICULTY_LEVEL>(i), chance, wait);
                ctx.note(std::format("legendary {}", i), std::format("{} and {}", chance, wait));
                if (chance < 0.0F || chance > 100.0F || wait < 0.0F || wait > 100.0F) {
                    return Step::fail("a difficulty's factors for legendary enemies are none");
                }
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player->GetParentCell();
            cell->GetVisibilityFileName(buffer.data(), static_cast<std::uint32_t>(buffer.size()));
            const std::string file(buffer.data());
            const auto* water = cell->GetWaterType();
            ctx.note("cell", std::format("visibility '{}', water {}", file, className(water)));
            if ((!file.empty() && (!file.contains("Vis\\") || !file.ends_with(".uvd"))) || className(water) != "TESWaterForm") {
                return Step::fail("the cell's visibility file or water is something else");
            }

            const bool texture = RE::BSTextureDB::TextureExists("Textures\\Shared\\Black01_d.dds") || RE::BSTextureDB::TextureExists("Shared\\FlatFlat_n.dds");
            const bool nonsense = RE::BSTextureDB::TextureExists("Textures\\REBench\\NoSuchTexture.dds");
            ctx.note("textures", std::format("{} {}", texture, nonsense));
            if (nonsense) {
                return Step::fail("a texture nobody has exists");
            }

            const auto extra = player->extraList;
            float multiplier = -1.0F;
            std::uint32_t force = 77;
            if (extra) {
                extra->GetLevCreaMultiplier(multiplier, force);
                if (!common::fEqual(multiplier, 1.0F) || force != 0) {
                    return Step::fail(std::format("the player's level multiplier is {} and {}", multiplier, force));
                }
                if (extra->GetOpenCloseActivateRef()) {
                    return Step::fail("somebody opens the player");
                }
            }
            const auto self = player->GetHandle();
            const auto inside = RE::ActiveTriggers::GetNumRefsInTrigger(self);
            if (inside != 0 || RE::ActiveTriggers::IsRefInTrigger(self, self) || RE::RadioManager::HasActiveReceiver(*player)) {
                return Step::fail("the player is a trigger or a transmitter");
            }
            const float budget = RE::Workshop::GetBudgetFraction();
            ctx.note("budget", std::to_string(budget));
            return budget >= 0.0F && budget < 100.0F ? Step::pass() : Step::fail("the build budget is no share");
        }

        REBENCH_PROBE("R30", "calls-answers", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "answers with a known right value: names of files, attack events, drowning and legendary factors, a texture nobody has, and what the player is not",
            },
            [](Context& ctx) -> Step {
                return answers(ctx);
            });

        Step playerAnswers(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* process = player->currentProcess;
            const auto* camera = RE::PlayerCamera::GetSingleton();
            if (!process || !process->middleHigh) {
                return Step::skip("the player has no process");
            }
            const bool isLoaded = process->IsDefaultSubGraphLoaded(player);
            const bool isInitial = process->AreInitialSubGraphsLoaded(*player, RE::IO_TASK_PRIORITY{});
            const bool isSprinting = player->GetGraphSprinting();
            const bool isSitting = camera->IsInFurnitureMode();
            ctx.note("player", std::format("default {}, initial {}, sprinting {}, in furniture {}", isLoaded, isInitial, isSprinting, isSitting));
            const auto state = className(camera->currentState.get());
            if (isSitting && !state.contains("Furniture")) {
                return Step::skip("the camera goes back to furniture: " + state);
            }
            return isInitial && !isSprinting ? Step::pass() : Step::fail("the player has no animations, or sprints while he stands");
        }

        REBENCH_PROBE("R30", "calls-player-answers", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the player's animations are loaded, he doesn't sprint and his camera isn't in furniture",
            },
            [](Context& ctx) -> Step {
                return playerAnswers(ctx);
            });

        Step forms(Context& ctx)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            std::size_t arts = 0;
            for (auto* recipe : data->GetFormArray<RE::BGSConstructibleObject>()) {
                const auto* art = recipe->GetMenuArt();
                arts += art ? 1 : 0;
                if (art && className(art) != "BGSArtObject") {
                    return Step::fail(std::format("the menu's art of {:08X} is a {}", recipe->GetFormID(), className(art)));
                }
            }
            std::size_t fixedSize = 0;
            for (auto* effect : data->GetFormArray<RE::EffectSetting>()) {
                fixedSize += effect->IsHitEffectArtScaleOverridden() ? 1 : 0;
            }
            std::size_t containers = 0;
            for (auto* furniture : data->GetFormArray<RE::TESFurniture>()) {
                auto* before = furniture->GetContainer();
                if (before) {
                    ++containers;
                    if (furniture->GetOrAddContainer() != before) {
                        return Step::fail(std::format("{:08X} gets another container than its own", furniture->GetFormID()));
                    }
                }
            }
            ctx.note("forms", std::format("{} recipes with art, {} effects of a fixed size, {} furnitures with a container", arts, fixedSize, containers));

            std::size_t sprites = 0;
            for (auto* flare : data->GetFormArray<RE::BGSLensFlare>()) {
                for (const auto& sprite : flare->sprites) {
                    ++sprites;
                    if (className(sprite.get()) != "BGSLensFlareSprite") {
                        return Step::fail("a lens flare's sprite is a " + className(sprite.get()));
                    }
                    const auto* own = static_cast<const RE::BGSLensFlareSprite*>(sprite.get());
                    const std::string name = own->spriteTexture.textureName.c_str() ? own->spriteTexture.textureName.c_str() : "";
                    if (sprites == 1) {
                        ctx.note("first sprite", name);
                    }
                    if (!name.empty() && !name.contains(".dds") && !name.contains(".DDS")) {
                        return Step::fail("a sprite's texture is " + name);
                    }
                }
            }
            ctx.note("sprites", std::to_string(sprites));
            return Step::pass();
        }

        REBENCH_PROBE("R30", "calls-forms", Safety::Safe,
            {
                .kind = Kind::Call,
                .frameBudget = 5,
                .description = "every recipe's menu art by its class, each furniture's own container, and the sprites of the lens flares by class and texture",
            },
            [](Context& ctx) -> Step {
                return forms(ctx);
            });

        /**
         * Why an alias's fill data isn't what its fill type says, or nothing.
         */
        std::string wrongFill(const RE::TESQuest& a_quest, const RE::BGSRefAlias& a_alias, std::array<std::size_t, 8>& a_seen)
        {
            using TYPE = RE::BGSRefAlias::FILL_TYPE;
            const auto type = static_cast<TYPE>(a_alias.fillType);
            if (a_alias.fillType >= a_seen.size()) {
                return std::format("the fill type is {}", a_alias.fillType);
            }
            ++a_seen[a_alias.fillType];
            const auto& fill = a_alias.fillData;
            const auto isOwn = [&](const std::uint32_t a_id) {
                return std::ranges::any_of(a_quest.aliases, [&](const RE::BGSBaseAlias* a_each) {
                    return a_each && a_each->aliasID == a_id;
                });
            };
            switch (type) {
            case TYPE::kUniqueActor:
                return fill.uniqueActor.uniqueActor && className(fill.uniqueActor.uniqueActor) != "TESNPC" ? "the unique actor is a " + className(fill.uniqueActor.uniqueActor)
                                                                                                           : "";
            case TYPE::kFromExternal:
                return fill.fromExternal.externalQuest && className(fill.fromExternal.externalQuest) != "TESQuest"
                           ? "the other quest is a " + className(fill.fromExternal.externalQuest)
                           : "";
            case TYPE::kFromAlias: {
                const auto* refType = fill.fromAlias.forcedRefType;
                if (refType && className(refType) != "BGSLocationRefType") {
                    return "the reference type is a " + className(refType);
                }
                return isOwn(fill.fromAlias.forcedFromAlias) ? "" : std::format("alias {} isn't the quest's", fill.fromAlias.forcedFromAlias);
            }
            case TYPE::kNearAlias:
                return isOwn(fill.nearAlias.nearAlias) ? "" : std::format("alias {} isn't the quest's", fill.nearAlias.nearAlias);
            case TYPE::kCreated:
                if (fill.created.object && !re::rttiName(fill.created.object)) {
                    return "what is created is no form";
                }
                return (fill.created.alias & 0x7FFFFFFF) == a_alias.QCreateAtAlias() || a_alias.QCreateAtAlias() == 0xFFFFFFFF ? "" : "QCreateAtAlias gives another alias";
            default:
                return "";
            }
        }

        Step aliases(Context& ctx)
        {
            std::array<std::size_t, 8> seen{};
            std::size_t odd = 0;
            for (const auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                for (const auto* alias : quest->aliases) {
                    if (className(alias) != "BGSRefAlias") {
                        continue;
                    }
                    if (const auto wrong = wrongFill(*quest, *static_cast<const RE::BGSRefAlias*>(alias), seen); !wrong.empty()) {
                        // a few quests of the game's name an alias that was taken out
                        if (wrong.contains("isn't the quest's") && ++odd < 20) {
                            continue;
                        }
                        return Step::fail(std::format("alias {} of {:08X}: {}", alias->aliasID, quest->GetFormID(), wrong));
                    }
                }
            }
            ctx.note("aliases by fill type",
                std::format("{} {} {} {} {} {} {} {}, {} with an alias that is gone", seen[0], seen[1], seen[2], seen[3], seen[4], seen[5], seen[6], seen[7], odd));
            return seen[6] > 0 && seen[4] > 0 ? Step::pass() : Step::skip("no alias with a unique actor or a created reference");
        }

        REBENCH_PROBE("R30", "layout-alias-fill", Safety::Safe,
            {
                .kind = Kind::Layout,
                .frameBudget = 5,
                .description = "every reference alias's fill data by its fill type: a unique actor is a TESNPC, another quest a TESQuest, another alias one of the quest's",
            },
            [](Context& ctx) -> Step {
                return aliases(ctx);
            });

        Step changes(Context& ctx)
        {
            auto* game = RE::BGSSaveLoadGame::GetSingleton();
            if (!game || !game->changesMap) {
                return Step::skip("no map of changed forms");
            }
            std::size_t compared = 0;
            std::size_t flagged = 0;
            {
                const RE::BSAutoReadLock lock{ game->changesMap->lock };
                for (const auto& [formID, change] : *game->changesMap) {
                    flagged += change.changeFlags ? 1 : 0;
                    if (++compared >= 200000) {
                        break;
                    }
                }
            }
            std::vector<std::pair<std::uint32_t, std::uint32_t>> some;
            {
                const RE::BSAutoReadLock lock{ game->changesMap->lock };
                for (const auto& [formID, change] : *game->changesMap) {
                    if (some.size() < 500 && RE::TESForm::GetFormByID(formID)) {
                        some.emplace_back(formID, change.changeFlags);
                    }
                }
            }
            std::size_t agree = 0;
            for (const auto& [formID, flags] : some) {
                const auto* form = RE::TESForm::GetFormByID(formID);
                agree += form && game->GetChangeFlags(form) == flags ? 1 : 0;
            }
            ctx.note("changes", std::format("{} forms, {} with flags; {} of {} asked agree", compared, flagged, agree, some.size()));
            if (some.empty()) {
                return Step::skip("no changed form is loaded");
            }
            return agree == some.size() ? Step::pass() : Step::fail("GetChangeFlags doesn't give the map's flags");
        }

        REBENCH_PROBE("R30", "calls-change-flags", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "GetChangeFlags of up to 500 changed forms against the flags in the save's own map of them",
            },
            [](Context& ctx) -> Step {
                return changes(ctx);
            });

        Step gamepad(Context& ctx)
        {
            auto* input = RE::BSInputDeviceManager::GetSingleton();
            const auto* pad = input ? static_cast<const RE::BSGamepadDevice*>(input->GetGamepad()) : nullptr;
            if (!pad) {
                return Step::skip("no gamepad handler");
            }
            for (const auto* handler : { &pad->leftDirectionHandler, &pad->rightDirectionHandler }) {
                const auto& stick = *handler;
                ctx.note(handler == &pad->leftDirectionHandler ? "left" : "right",
                    std::format("long {}, short {}, repeats {}, held {}", stick.longRepeatRate, stick.shortRepeatRate, stick.numRepeats, stick.heldTime));
                if (stick.longRepeatRate <= 0.0F || stick.longRepeatRate > 10.0F || stick.shortRepeatRate <= 0.0F || stick.shortRepeatRate > stick.longRepeatRate) {
                    return Step::fail("a stick's repeat rates aren't in order");
                }
            }
            const auto* handler = className(pad) == "BSPCGamepadDeviceHandler" ? static_cast<const RE::BSPCGamepadDeviceHandler*>(pad) : nullptr;
            if (!handler || !handler->device || !handler->device->connected) {
                return Step::pass("the rates only: no gamepad is connected");
            }
            const auto& now = handler->device->currentState;
            ctx.note("sticks", std::format("{} {} and {} {}", now.leftStickX, now.leftStickY, now.rightStickX, now.rightStickY));
            const bool isUnit = std::abs(now.leftStickX) <= 1.0F && std::abs(now.leftStickY) <= 1.0F && std::abs(now.rightStickX) <= 1.0F && std::abs(now.rightStickY) <= 1.0F;
            return isUnit ? Step::pass() : Step::fail("a stick is past 1");
        }

        REBENCH_PROBE("R30", "layout-gamepad", Safety::Safe,
            {
                .kind = Kind::Layout,
                .frameBudget = 5,
                .description = "the two sticks' direction handlers by their repeat rates, and a connected gamepad's state within its range",
            },
            [](Context& ctx) -> Step {
                return gamepad(ctx);
            });

        /**
         * How many of a_list are a_object's timer a_id; its target time in a_target.
         */
        std::size_t countTimers(const RE::BSTArray<RE::BSTSmartPointer<RE::GameScript::Internal::ScriptTimer>>& a_list, const RE::BSScript::Object* a_object,
            const std::int32_t a_id, std::uint32_t& a_target)
        {
            std::size_t count = 0;
            for (const auto& timer : a_list) {
                if (timer && timer->object.get() == a_object && timer->timerID == a_id) {
                    ++count;
                    a_target = timer->targetTime;
                }
            }
            return count;
        }

        Step timers(Context& ctx)
        {
            auto* game = RE::GameVM::GetSingleton();
            const auto vm = game ? game->GetVM() : nullptr;
            auto* handler = RE::GameScript::TimerEventHandler::GetSingleton();
            auto* sight = RE::GameScript::LOSEventHandler::GetSingleton();
            auto* distance = RE::GameScript::DistanceEventHandler::GetSingleton();
            if (!vm || className(handler) != "GameScript::TimerEventHandler" || className(sight) != "GameScript::LOSEventHandler" ||
                className(distance) != "GameScript::DistanceEventHandler") {
                return Step::fail(std::format("the handlers are a {}, a {} and a {}", className(handler), className(sight), className(distance)));
            }
            RE::BSTSmartPointer<RE::BSScript::Object> object;
            if (!vm->CreateObject("ScriptObject", object) || !object) {
                return Step::skip("the VM made no script object");
            }

            constexpr std::int32_t ID = 0x5EBE;
            std::uint32_t target = 0;
            const auto listed = [&] {
                const RE::BSAutoLock lock{ handler->timerLock };
                return countTimers(handler->timers, object.get(), ID, target);
            };
            const auto listedGameTime = [&] {
                const RE::BSAutoLock lock{ handler->timerLock };
                return countTimers(handler->gameTimeTimers, object.get(), ID, target);
            };
            const auto now = game->GetCurrentVMTime();
            handler->StartTimer(1000.0F, ID, object);
            const auto started = listed();
            const auto until = target;
            handler->StartTimer(2000.0F, ID, object);
            const auto again = listed();
            const auto later = target;
            handler->CancelTimer(ID, object);
            const auto cancelled = listed();
            handler->StartTimer(1000.0F, ID, object);
            handler->CancelAllTimers(object);
            const auto allCancelled = listed();
            ctx.note("timer",
                std::format("{} listed, {} ms from now, set again {} and {} ms, cancelled {} and {}", started, until - now, again, later - now, cancelled, allCancelled));
            if (started != 1 || until - now < 999000 || until - now > 1001000 || again != 1 || later - now < 1999000 || cancelled != 0 || allCancelled != 0) {
                return Step::fail("a timer isn't listed as it was started, or stays after its cancel");
            }

            handler->StartTimerGameTime(100.0F, ID, object);
            const auto hours = listedGameTime();
            handler->CancelTimerGameTime(ID, object);
            const auto hoursLeft = listedGameTime();
            handler->StartTimerGameTime(100.0F, ID, object);
            handler->CancelAllGameTimeTimers(object);
            const auto allHoursLeft = listedGameTime();
            ctx.note("game time timer", std::format("{} listed, cancelled {} and {}", hours, hoursLeft, allHoursLeft));
            if (hours != 1 || hoursLeft != 0 || allHoursLeft != 0) {
                return Step::fail("a game time timer isn't listed as it was started, or stays after its cancel");
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto handle = vm->GetObjectHandlePolicy().GetHandleForObject(static_cast<std::uint32_t>(RE::BSScript::ENUM_TYPE_ID::kActor), player);
            using Sight = RE::GameScript::Internal::LOSEventData::EventType;
            Sight waitsFor{};
            const auto sights = [&](const bool a_direct) {
                const RE::BSAutoLock lock{ sight->losLock };
                return std::ranges::count_if(sight->losEvents, [&](const auto& a_event) {
                    const bool isOurs = a_event && a_event->object.get() == object.get() && a_event->viewer == handle && a_event->target == handle &&
                                        className(a_event.get()).contains("Direct") == a_direct;
                    waitsFor = isOurs ? a_event->eventType : waitsFor;
                    return isOurs;
                });
            };
            sight->RegisterForDetectionLOSGain(object, handle, handle);
            const bool detectsGain = sights(false) == 1 && waitsFor == Sight::kGain;
            sight->RegisterForDetectionLOSLost(object, handle, handle);
            const bool detectsLost = sights(false) == 1 && waitsFor == Sight::kLost;
            sight->UnregisterForLOSEvents(object, handle, handle);
            const auto detectionLeft = sights(false);
            const RE::BSFixedString head("Head");
            sight->RegisterForDirectLOSGain(object, handle, head, handle, head);
            const bool directGain = sights(true) == 1 && waitsFor == Sight::kGain;
            sight->RegisterForDirectLOSLost(object, handle, head, handle, head);
            const bool directLost = sights(true) == 1 && waitsFor == Sight::kLost;
            sight->UnregisterForAllLOSEvents(object);
            const auto directLeft = sights(true);
            ctx.note("lines of sight", std::format("detection {} {} then {}, direct {} {} then {}", detectsGain, detectsLost, detectionLeft, directGain, directLost, directLeft));
            if (!detectsGain || !detectsLost || detectionLeft != 0 || !directGain || !directLost || directLeft != 0) {
                return Step::fail("a registration for a line of sight isn't listed, or stays after its end");
            }

            float squared = 0.0F;
            const auto distances = [&] {
                const RE::BSAutoLock lock{ distance->distanceLock };
                return std::ranges::count_if(distance->distanceEvents, [&](const auto& a_event) {
                    const bool isOurs = a_event && a_event->object.get() == object.get();
                    squared = isOurs ? a_event->distanceSquared : squared;
                    return isOurs;
                });
            };
            distance->RegisterForDistanceGreaterThanEvent(object, handle, handle, 5000.0F);
            distance->RegisterForDistanceLessThanEvent(object, handle, handle, 5000.0F);
            const auto registered = distances();
            distance->UnregisterForDistanceEvents(object, handle, handle);
            const auto registeredLeft = distances();
            distance->RegisterForDistanceGreaterThanEvent(object, handle, handle, 5000.0F);
            distance->UnregisterForAllDistanceEvents(object);
            const auto allLeft = distances();
            ctx.note("distances", std::format("{} registered at {} squared, then {} and {}", registered, squared, registeredLeft, allLeft));
            return registered == 2 && isNear(squared, 25.0e6F, 100.0F) && registeredLeft == 0 && allLeft == 0
                       ? Step::pass()
                       : Step::fail("a registration for a distance isn't listed, or stays after its end");
        }

        REBENCH_PROBE("R30", "calls-script-events", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "timers, line of sight and distance registrations of a script object of its own, each read in its handler's list and ended in the same frame",
            },
            [](Context& ctx) -> Step {
                return timers(ctx);
            });

        Step fragments(Context& ctx)
        {
            auto* vm = RE::GameVM::GetSingleton();
            if (!vm) {
                return Step::skip("no script VM");
            }
            auto* system = std::addressof(vm->fragmentSystem);
            std::size_t found = 0;
            std::string odd;
            for (const auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                for (const auto* stage : quest->stages) {
                    RE::BSFixedString script;
                    RE::BSFixedString function;
                    if (stage && system->GetQuestFragment(quest->GetFormID(), stage->data.index, 0, script, function)) {
                        ++found;
                        if (!std::string_view(function.c_str()).starts_with("Fragment_") && odd.empty()) {
                            odd = function.c_str();
                        }
                        if (found == 1) {
                            ctx.note("first", std::format("{}.{} of {:08X}", script.c_str(), function.c_str(), quest->GetFormID()));
                        }
                    }
                }
            }
            ctx.note("fragments", std::format("{}, an odd one {}", found, odd));

            constexpr std::uint32_t QUEST = 0xFFFFFE;
            system->SetQuestFragment(QUEST, 10, 0, "REBenchScript", "REBenchFunction");
            RE::BSFixedString script;
            RE::BSFixedString function;
            const bool own = system->GetQuestFragment(QUEST, 10, 0, script, function);
            RE::BSFixedString otherScript;
            RE::BSFixedString otherFunction;
            const bool other = system->GetQuestFragment(QUEST, 20, 0, otherScript, otherFunction);
            ctx.note("own", std::format("{} {}.{}, another stage {}", own, script.c_str(), function.c_str(), other));
            if (!own || other || std::string_view(script.c_str()) != "REBenchScript" || std::string_view(function.c_str()) != "REBenchFunction") {
                return Step::fail("a fragment that was set isn't given back");
            }
            system->SetTopicInfoBeginFragment(QUEST, "REBenchScript", "REBenchBegin");
            system->SetTopicInfoEndFragment(QUEST, "REBenchScript", "REBenchEnd");
            return found > 0 ? Step::pass() : Step::fail("no quest has a fragment");
        }

        REBENCH_PROBE("R30", "calls-fragments", Safety::Mutating,
            {
                .kind = Kind::Call,
                .frameBudget = 5,
                .description = "the script fragments of every quest's stages, and one set for a form ID nothing has and read back; it stays until the game ends",
            },
            [](Context& ctx) -> Step {
                return fragments(ctx);
            });

        struct Placed
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
        };

        /**
         * A belt made on a_reference, driven and taken away: why it is wrong, or nothing.
         */
        std::string checkBelt(Context& ctx, RE::TESObjectREFR& a_reference, RE::NiAVObject& a_root)
        {
            namespace belt = RE::BGSConveyorBelt;
            if (belt::Has(a_reference) || belt::IsOn(a_reference) || belt::ContainsConveyorBelt(a_root)) {
                return "a bobby pin is a conveyor belt";
            }
            const auto none = belt::Remove(a_reference);
            const RE::hkVector4f speed{ 1.0F, 2.0F, 0.0F, 0.0F };
            const auto made = belt::Add(a_reference, a_root.name, speed, true, false);
            const bool has = belt::Has(a_reference);
            const bool on = belt::IsOn(a_reference);
            RE::hkVector4f kept{};
            const bool known = belt::GetVelocity(a_reference, kept);
            const bool stopped = belt::SetOn(a_reference, false) && !belt::IsOn(a_reference);
            const bool turned = belt::SetReversed(a_reference, true);
            const bool slower = belt::SetLinVelLocalSpace(a_reference, RE::hkVector4f{ 0.5F, 0.0F, 0.0F, 0.0F });
            const auto again = belt::Add(a_reference, a_root.name, speed, true, false);
            const auto removed = belt::Remove(a_reference);
            ctx.note("belt",
                std::format("nothing to remove {}, made {}, has {}, on {}, velocity {} {} {}, stopped {}, turned {}, slower {}, again {}, removed {}",
                    none,
                    made,
                    has,
                    on,
                    known,
                    kept.x,
                    kept.y,
                    stopped,
                    turned,
                    slower,
                    again,
                    removed));
            if (none == 0 || made != 0 || !has || !on || !known || !isNear(kept.x, 1.0F, 0.001F) || !isNear(kept.y, 2.0F, 0.001F) || !stopped || !turned || again == 0) {
                return "the belt isn't what it was made";
            }
            return belt::Has(a_reference) ? "the belt stays after Remove" : "";
        }

        Step conveyor(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            if (!placed.handle) {
                auto& player = *RE::PlayerCharacter::GetSingleton();
                auto* pin = RE::TESForm::GetFormByID<RE::TESObject>(BOBBY_PIN);
                if (!pin) {
                    return Step::skip("no bobby pin form");
                }
                auto position = player.data.location;
                position.z += 50.0F;
                RE::NiPoint3 angle{};
                placed.handle = RE::ScriptUtil::PlaceAtMeFunctionBase(&player, pin, 1, position, angle, 1.0F, false, false);
                const auto made = placed.handle.get();
                if (!made) {
                    return Step::fail("nothing was placed");
                }
                ctx.ownRef(made->GetFormID());
                return Step::next();
            }
            const auto made = placed.handle.get();
            auto* root = made ? made->Get3D() : nullptr;
            if (made && !root && ++placed.waited < 200) {
                return Step::next();
            }
            const auto wrong = root ? checkBelt(ctx, *made, *root) : std::string("the bobby pin got no 3D");
            if (made) {
                ctx.destroyRef(made->GetFormID(), [&] {
                    made->SetWantsDelete(true);
                });
            }
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }

        REBENCH_PROBE("R30", "calls-conveyor-belt", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 250,
                .description = "a bobby pin of its own made a conveyor belt: its velocity read back, stopped, turned, made again and taken away",
            },
            [](Context& ctx) -> Step {
                return conveyor(ctx);
            });

        Step highlight(Context& ctx)
        {
            const auto* ui = RE::UI::GetSingleton();
            if (ui->GetMenuOpen("VATSMenu") || ui->GetMenuOpen("ExamineMenu") || ui->GetMenuOpen("WorkshopMenu")) {
                return Step::skip("a menu that highlights is open");
            }
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D();
            if (!root) {
                return Step::skip("the player has no 3D");
            }
            const auto target = RE::VatsEffectTarget::Create(root);
            if (!target) {
                return Step::fail("no target was made");
            }
            const auto objects = target->objects.size();
            target->AddTargetObject(RE::NiPointer<RE::NiAVObject>(root));
            const auto more = target->objects.size();
            const auto before = target->QRefCount();
            RE::VatsEffectControl::AddTarget(target);
            const auto listed = target->QRefCount();
            RE::VatsEffectControl::Enable(true, false);
            RE::VatsEffectControl::Disable(false);
            RE::VatsEffectControl::RemoveTarget(target);
            const auto removed = target->QRefCount();
            RE::VatsEffectControl::AddTarget(target);
            RE::VatsEffectControl::ClearTargets();
            const auto cleared = target->QRefCount();
            ctx.note("target", std::format("{} objects then {}, held {} times, {} listed, {} removed, {} cleared", objects, more, before, listed, removed, cleared));
            ctx.note("members", std::format("part only {}, results {} {}", target->partOnly, target->occlusionResults[0], target->occlusionResults[1]));
            if (objects != 1 || more != 2 || target->objects[0].get() != root || target->partOnly) {
                return Step::fail("the target doesn't hold its objects");
            }
            return listed == before + 1 && removed == before && cleared == before ? Step::pass() : Step::fail("the highlight doesn't hold and release the target");
        }

        REBENCH_PROBE("R30", "calls-highlight", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "a highlight's target of the player's own 3D, listed, taken off and cleared in one frame, by who holds it",
            },
            [](Context& ctx) -> Step {
                return highlight(ctx);
            });

        Step emptyTexture(Context& ctx)
        {
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            const auto* texture = renderer->CreateEmptyTexture(64, 32);
            if (!texture || !texture->texture || !texture->srv) {
                return Step::fail("no texture was made");
            }
            ctx.note("texture", std::format("{} by {}, {} mips, {} references", texture->header.width, texture->header.height, texture->header.mipCount, texture->refCount));
            return texture->header.width == 64 && texture->header.height == 32 && texture->refCount == 1 ? Step::pass() : Step::fail("the texture has another size");
        }

        REBENCH_PROBE("R30", "calls-empty-texture", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "an empty texture of 64 by 32, its header and its two D3D objects; its 8 KB stay with the game",
            },
            [](Context& ctx) -> Step {
                return emptyTexture(ctx);
            });

        /**
         * The rain or snow emitter of a geometry's effect shader; null without one.
         */
        const RE::BSParticleShaderCubeEmitter* emitterOf(const RE::BSGeometry& a_geometry)
        {
            for (const auto& property : a_geometry.GetRuntimeData().properties) {
                if (className(property.get()) == "BSEffectShaderProperty") {
                    return static_cast<const RE::BSEffectShaderProperty*>(property.get())->envCubeEmitter;
                }
            }
            return nullptr;
        }

        Step precipitation(Context& ctx)
        {
            using ID = RE::BGSShaderParticleGeometryData::DATA_ID;
            auto* camera = RE::Main::WorldRootCamera();
            std::size_t judged = 0;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSShaderParticleGeometryData>()) {
                if (form->data.size() <= std::to_underlying(ID::kParticleDensity)) {
                    continue;
                }
                RE::NiPointer<RE::BSGeometry> geometry;
                form->CreateShaderGeometry(2.0F, 0.0F, geometry);
                if (!geometry) {
                    return Step::fail(std::format("{:08X} gives no geometry", form->GetFormID()));
                }
                const auto* emitter = emitterOf(*geometry);
                const auto name = className(emitter);
                const auto type = form->data[std::to_underlying(ID::kType)].u;
                if (name != (type ? "BSParticleShaderSnowEmitter" : "BSParticleShaderRainEmitter")) {
                    return Step::fail(std::format("{:08X} of type {} has a {}", form->GetFormID(), type, name));
                }
                const auto offset = emitter->offset;
                if (camera) {
                    RE::BGSShaderParticleGeometryData::UpdateShaderGeometry(geometry.get(), camera, 0.1F, emitter->envCubeSize, 3.0F, FLT_MAX, FLT_MAX);
                }
                const bool moved = !isNear(offset.x, emitter->offset.x, 0.0001F) || !isNear(offset.y, emitter->offset.y, 0.0001F) || !isNear(offset.z, emitter->offset.z, 0.0001F);
                if (judged++ < 4) {
                    ctx.note(std::format("{:08X}", form->GetFormID()),
                        std::format("{}, box {}, density {}, gravity {} {} {}, moved {}",
                            name,
                            emitter->envCubeSize,
                            emitter->density,
                            emitter->gravityVelocity.x,
                            emitter->gravityVelocity.y,
                            emitter->gravityVelocity.z,
                            moved));
                }
                if (camera && (!isNear(emitter->density, 3.0F, 0.01F) || !moved)) {
                    return Step::fail(
                        std::format("an update of {:08X} leaves a box of {} with the density {}, moved {}", form->GetFormID(), emitter->envCubeSize, emitter->density, moved));
                }
                if (std::abs(emitter->gravityVelocity.x) > std::abs(emitter->gravityVelocity.z)) {
                    return Step::fail("the particles don't fall down");
                }
            }
            return judged ? Step::pass(std::format("{} kinds of rain and snow", judged)) : Step::skip("the load order has no rain or snow");
        }

        REBENCH_PROBE("R30", "calls-precipitation", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "a geometry of each rain and snow, its emitter's class by the form's type, and one step of it by box, density and movement; nothing is attached",
            },
            [](Context& ctx) -> Step {
                return precipitation(ctx);
            });

        struct Face
        {
            RE::BSFixedString archetype;
            float lids = 0.0F;
            bool isHappyTaken = false;
            std::uint32_t phase = 0;
            std::uint32_t waited = 0;
        };

        Step face(Context& ctx)
        {
            auto& actor = *RE::PlayerCharacter::GetSingleton();
            auto* process = actor.currentProcess;
            auto* animation = process && process->middleHigh ? process->middleHigh->faceAnimationData : nullptr;
            if (!animation) {
                return Step::skip("the player has no face data");
            }
            if (className(animation) != "BSFaceGenAnimationData") {
                return Step::fail("the player's face data is a " + className(animation));
            }
            auto& state = ctx.state<Face>();
            if (state.phase == 0) {
                state.archetype = animation->archetype;
                state.lids = animation->lidsFollowEyes;
                const auto inRange = [](const float a_weight) {
                    return a_weight >= -1.0F && a_weight <= 2.0F;
                };
                ctx.note("face",
                    std::format("archetype {}, blink {} in {}, speech {}, sex {}, dead {}",
                        animation->archetype.c_str(),
                        std::to_underlying(animation->blinkState.get()),
                        animation->blinkTimer,
                        animation->speechTime,
                        animation->sex,
                        animation->isDead));
                if (!std::ranges::all_of(animation->currentMorphs, inRange) || !std::ranges::all_of(animation->emotionMorphs, inRange) || animation->sex > 1 || animation->isDead ||
                    std::to_underlying(animation->blinkState.get()) > 5) {
                    return Step::fail("the player's face data holds no weights, no sex or no blink");
                }
                const auto* scale = RE::GameSettingCollection::GetSingleton()->GetSetting("fLidsFollowingEyesScale");
                animation->SetLidsFollowEyes(0.25F);
                const float quarter = animation->lidsFollowEyes;
                animation->SetLidsFollowEyes(0.5F);
                const float half = animation->lidsFollowEyes;
                animation->lidsFollowEyes = state.lids;
                ctx.note("lids", std::format("{}, then {} and {}, scale {}", state.lids, quarter, half, scale ? scale->GetFloat() : 0.0F));
                if (quarter >= 0.0F || !common::fEqual(half, 2.0F * quarter)) {
                    return Step::fail(std::format("SetLidsFollowEyes left {} and {}", quarter, half));
                }
                if (std::to_underlying(animation->lipSynchState.get()) == 3) {
                    animation->ResetCurrentMorphs(0.0F);
                    if (std::ranges::any_of(animation->speechMorphs, [](const float a_weight) {
                            return std::abs(a_weight) > 0.0001F;
                        })) {
                        return Step::fail("ResetCurrentMorphs left a morph of the speech");
                    }
                }
                const RE::BSFixedString happy("AnimFaceArchetypeHappy");
                state.isHappyTaken = process->TransitionToExpression(actor, happy);
                ctx.note("happy", std::format("{}, {} at once", state.isHappyTaken, animation->archetype.c_str()));
                process->CloseEyesInstantly(actor);
                const auto closed = animation->blinkState.get();
                const bool isHeld = animation->isDead;
                std::ignore = animation->Update(1.0F, true);
                const auto kept = animation->blinkState.get();
                process->OpenEyes(actor);
                const auto opened = animation->blinkState.get();
                const bool isFree = !animation->isDead;
                process->CloseEyes(actor);
                const bool isHeldAgain = animation->isDead;
                process->OpenEyes(actor);
                ctx.note("eyes",
                    std::format("closed {} {}, after a second {}, opened {} {}", std::to_underlying(closed), isHeld, std::to_underlying(kept), std::to_underlying(opened), isFree));
                using Blink = RE::BSFaceGenAnimationData::BLINK_STATE;
                if (closed != Blink::kDying || !isHeld || kept != Blink::kDead || opened != Blink::kWaiting || !isFree || !isHeldAgain) {
                    return Step::fail("the eyes don't close, or don't open again");
                }
                state.phase = 1;
                return Step::next();
            }
            if (state.phase == 1 && ++state.waited < 30) {
                return Step::next();
            }
            if (state.phase == 1) {
                ctx.note("half a second later", std::format("archetype {}, blink {}", animation->archetype.c_str(), std::to_underlying(animation->blinkState.get())));
                const bool isHappy = std::string_view(animation->archetype.c_str()) == "AnimFaceArchetypeHappy";
                process->TransitionToExpression(actor, state.archetype);
                if (state.isHappyTaken && !isHappy) {
                    return Step::fail("the face didn't take the happy archetype");
                }
            }
            return Step::pass();
        }

        REBENCH_PROBE("R30", "calls-face", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 60,
                .description = "the player's face: his weights, blink and sex by their ranges, the lids' value scaled as it is set, the speech's morphs emptied, eyes closed and "
                               "opened, and a happy face for half a second",
            },
            [](Context& ctx) -> Step {
                return face(ctx);
            });

        /**
         * What the two functions answer for the player at a door.
         */
        struct Passage
        {
            bool ignores = false;
            bool unlocks = false;
            bool byPicking = false;
        };

        Passage passageOf(RE::TESObjectREFR& a_door)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            Passage result;
            result.ignores = RE::TESObjectDOOR::CanActorIgnoreLock(&a_door, player, false, false);
            result.unlocks = RE::TESObjectDOOR::CanActorUnlock(&a_door, player, result.byPicking);
            return result;
        }

        /**
         * A door of the probe's own, locked for a key the player hasn't got, then with a bobby pin, then with the key in his pockets.
         */
        std::string checkDoor(Context& ctx, RE::TESObjectREFR& a_door)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::TESKey* key = nullptr;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESKey>()) {
                if (form && player->GetInventoryObjectCount(form) == 0) {
                    key = form;
                    break;
                }
            }
            auto* lock = a_door.AddLock();
            if (!key || !lock) {
                return "no key, or a door that takes no lock";
            }
            lock->baseLevel = 50;
            lock->key = key;
            lock->SetLocked(true);
            auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
            const auto with = [&](RE::TESBoundObject* a_item) {
                player->AddObjectToContainer(a_item, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                const auto result = passageOf(a_door);
                RE::TESObjectREFR::RemoveItemData taken(a_item, 1);
                player->RemoveItem(taken);
                return result;
            };
            const bool hadPins = player->GetInventoryObjectCount(pin) != 0;
            const auto locked = passageOf(a_door);
            const auto withPin = with(pin);
            const auto withKey = with(key);
            const auto text = [](const Passage& a_passage) {
                return std::format("ignores {}, unlocks {}, by picking {}", a_passage.ignores, a_passage.unlocks, a_passage.byPicking);
            };
            ctx.note("locked", text(locked));
            ctx.note("with its key", text(withKey));
            ctx.note("with a bobby pin", text(withPin));
            if (locked.ignores || (!hadPins && locked.unlocks) || locked.byPicking != hadPins) {
                return "the player gets through a lock with nothing";
            }
            if (!withPin.unlocks || !withPin.byPicking) {
                return "a bobby pin doesn't open the lock";
            }
            return withKey.unlocks && !withKey.byPicking ? "" : "the key doesn't open its lock";
        }

        Step doors(Context& ctx)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            RE::TESObjectDOOR* base = nullptr;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectDOOR>()) {
                if (form && (form->flags & 2) == 0 && form->GetFormID() < 0x01000000 && !std::string_view(form->GetFullName() ? form->GetFullName() : "").empty()) {
                    base = form;
                    break;
                }
            }
            if (!base) {
                return Step::skip("no door form");
            }
            auto position = player.data.location;
            position.z -= 500.0F;
            RE::NiPoint3 angle{};
            const auto handle = RE::ScriptUtil::PlaceAtMeFunctionBase(&player, base, 1, position, angle, 1.0F, false, false);
            const auto made = handle.get();
            if (!made) {
                return Step::fail("no door was placed");
            }
            ctx.ownRef(made->GetFormID());
            const auto wrong = checkDoor(ctx, *made);
            ctx.destroyRef(made->GetFormID(), [&] {
                made->SetWantsDelete(true);
            });
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }

        REBENCH_PROBE("R30", "calls-doors", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "a door of its own, locked for a key: the player doesn't get through with nothing, and does with a bobby pin or the key",
            },
            [](Context& ctx) -> Step {
                return doors(ctx);
            });

        /**
         * The classes that listen to a source of what the player points at; an empty text for a sink without a class.
         */
        template <class Event>
        std::string sinksOf(RE::BSTEventSource<Event>* a_source)
        {
            if (!a_source) {
                return "none";
            }
            // its two members are private: the lock, then the list
            const RE::BSAutoLock lock{ *reinterpret_cast<RE::BSSpinLock*>(a_source) };
            const auto& sinks = *reinterpret_cast<const RE::BSTArray<const void*>*>(reinterpret_cast<std::uintptr_t>(a_source) + 0x8);
            if (sinks.size() > 64) {
                return "";
            }
            std::string all = "sinks:";
            for (const auto* sink : sinks) {
                const auto name = className(sink);
                if (name == "?" || name == "no object") {
                    return "";
                }
                all += " " + name;
            }
            return all;
        }

        Step picks(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto crosshair = sinksOf(player->GetPickRefEventSource());
            const auto primary = sinksOf(player->GetPrimaryPickRefEventSource());
            const auto secondary = sinksOf(player->GetSecondaryPickRefEventSource());
            ctx.note("crosshair", crosshair);
            ctx.note("primary wand", primary);
            ctx.note("secondary wand", secondary);
            if (crosshair.empty() || primary.empty() || secondary.empty()) {
                return Step::fail("a source lists something that is no sink");
            }
            if (REL::Module::IsVR() ? primary == "none" : primary != "none") {
                return Step::fail("the wands' sources are on the wrong runtime");
            }
            return crosshair == "sinks:" && primary == "sinks:" ? Step::skip("nothing listens to any of them") : Step::pass();
        }

        REBENCH_PROBE("R30", "read-pick-events", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the sources of what the crosshair and VR's two wands point at, by the classes that listen to them",
            },
            [](Context& ctx) -> Step {
                return picks(ctx);
            });

        Step save(Context& ctx)
        {
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            const auto name = ctx.makeSaveName();
            const bool saved = manager->SaveGame(name.c_str());
            const std::string recent = manager->mostRecentSaveGame ? manager->mostRecentSaveGame : "";
            ctx.note("save", std::format("{}, the most recent is {}", saved, recent));
            const bool isOurs = recent.contains(name);
            if (saved || isOurs) {
                ctx.destroySave(name, [&] {
                    manager->DeleteSaveFile(name.c_str());
                });
            }
            return saved && isOurs ? Step::pass() : Step::fail("SaveGame made no save before it returned");
        }

        REBENCH_PROBE("R30", "calls-save-now", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .byName = true,
                .description = "a save of its own made on the spot, seen as the most recent one, and deleted",
            },
            [](Context& ctx) -> Step {
                return save(ctx);
            });
    }
}
