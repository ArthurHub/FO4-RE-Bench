// Round 24 (R24), part menus: the UI's helpers, the paper doll's and the item list's rules, the Pip-Boy's rows, and the
// 3D and the lists of an open container menu.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "RE/Bethesda/HUDMenuUtils.h"
#include "RE/Bethesda/InventoryUserUIUtils.h"
#include "RE/Bethesda/PipboyDataManager.h"
#include "RE/Bethesda/PipboyInventoryUtils.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/MenuScene.h"

namespace re_bench::probe::r24_menus
{
    namespace
    {
        using namespace d_common;

        Step helpers(Context& ctx)
        {
            auto* movie = anyMovie();
            if (!movie) {
                return Step::skip("no open menu has a movie");
            }
            RE::Scaleform::GFx::Value text;
            {
                std::string own = "RE Bench R24 text";
                RE::UIUtils::CreateManagedString(*movie, &text, own.c_str());
                std::ranges::fill(own, '#');
            }
            if (!text.IsString() || std::string_view(text.GetString()) != "RE Bench R24 text") {
                return Step::fail("CreateManagedString's value isn't its text once the caller's string is overwritten");
            }

            if (!REL::Module::IsAE()) {
                RE::BSStringT<char> html;
                const bool isButton = RE::UIUtils::GetButtonHTMLFromUserEvent("Activate", html, 0);
                RE::BSStringT<char> none;
                const bool isNone = RE::UIUtils::GetButtonHTMLFromUserEvent("REBenchNoSuchEvent", none, 0);
                ctx.note("button", std::format("Activate {} '{}', an unknown event {}", isButton, html.c_str() ? html.c_str() : "", isNone));
                if (isNone || (isButton && html.size() == 0)) {
                    return Step::fail("GetButtonHTMLFromUserEvent gives a button to an event without one, or an empty one");
                }
            }

            const char* follow = RE::UIUtils::GetHUDTextForCommandOnTarget(RE::COMMAND_TYPE::kFollow, nullptr);
            const char* none = RE::UIUtils::GetHUDTextForCommandOnTarget(RE::COMMAND_TYPE::kNone, nullptr);
            const auto* setting = RE::GameSettingCollection::GetSingleton()->GetSetting("sFollow");
            ctx.note("command", std::format("follow '{}', none '{}', the setting '{}'", follow ? follow : "null", none ? none : "null", setting ? setting->GetString() : "null"));
            if (!follow || !*follow || (none && *none)) {
                return Step::fail("GetHUDTextForCommandOnTarget has no text for follow, or one for no command");
            }

            float u = -5.0F;
            float v = -5.0F;
            const bool isPick = RE::UIUtils::GetScreenPickUV(u, v);
            const bool isRefraction = RE::UIUtils::GetScreenPickRefraction(u, v);
            ctx.note("pick", std::format("{} {}, {} {}", isPick, isRefraction, u, v));
            if (isPick || isRefraction || !common::fEqual(u, 0.0F) || !common::fEqual(v, 0.0F)) {
                return Step::fail("the screen pick answers with no Pip-Boy or terminal open");
            }

            if (auto* sound = RE::TESForm::GetFormByEditorID<RE::BGSSoundDescriptorForm>("UIMenuOK")) {
                RE::UIUtils::PlayMenuSoundDescriptor(sound, true);
            }

            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* values = RE::ActorValue::GetSingleton();
            const float percent = RE::HUDMenuUtils::CalculatePercentRelativeToAdjustedMaximumValue(*values->health);
            const float current = player->GetActorValue(*values->health);
            const float maximum = player->GetPermanentActorValue(*values->health);
            const float rads = player->GetActorValue(*values->rads);
            ctx.note("health", std::format("{}%, {} of {}, {} rads", percent, current, maximum, rads));
            if (!(percent >= 0.0F && percent <= 100.01F)) {
                return Step::fail("the health isn't a percentage");
            }
            if (rads < 0.5F && maximum > 0.0F && std::abs(percent - 100.0F * current / maximum) > 1.0F) {
                return Step::fail("the health's percentage isn't its value of its maximum");
            }
            return Step::pass();
        }

        REBENCH_PROBE("R24", "menus-helpers", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "a string of an open movie's own, a button's HTML, a command's text, the screen pick with no screen open, a menu sound and the health's percentage",
            },
            [](Context& ctx) -> Step {
                return helpers(ctx);
            });

        /**
         * Runs a check on each item and stack the player has, under the list's lock; the first failure ends it.
         */
        template <class Check>
        std::optional<std::string> forEachStack(const Check& a_check, std::uint32_t& a_count)
        {
            auto* list = RE::PlayerCharacter::GetSingleton()->inventoryList;
            if (!list) {
                return std::nullopt;
            }
            const RE::BSAutoReadLock lock{ list->rwLock };
            for (const auto& item : list->data) {
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                    ++a_count;
                    if (auto wrong = a_check(item, *stack)) {
                        return wrong;
                    }
                }
            }
            return std::nullopt;
        }

        Step itemRules(Context& ctx)
        {
            using RE::PipboyInventoryUtils::GetComparisonDiff;
            const std::array marks{ GetComparisonDiff(1.0F, 1.0F),
                GetComparisonDiff(10.0F, 1.0F),
                GetComparisonDiff(0.1F, 1.0F),
                GetComparisonDiff(1.0F, 0.0F),
                GetComparisonDiff(0.0F, 0.0F) };
            ctx.note("marks", std::format("{} {} {} {} {}", marks[0], marks[1], marks[2], marks[3], marks[4]));
            if (marks != std::array{ 0, 3, -3, 3, 0 }) {
                return Step::fail("the comparison's marks aren't 0, 3, -3, 3, 0");
            }
            std::uint32_t stacks = 0;
            std::uint32_t armors = 0;
            const auto wrong = forEachStack(
                [&](const RE::BGSInventoryItem& a_item, const RE::BGSInventoryItem::Stack& a_stack) -> std::optional<std::string> {
                    const auto id = a_item.object ? a_item.object->GetFormID() : 0;
                    const auto state = RE::PipboyInventoryUtils::GetEquipState(&a_item, &a_stack);
                    const auto filter = RE::PipboyInventoryUtils::GetFilterFlag(&a_item, &a_stack);
                    if ((state != 0) != a_stack.IsEquipped()) {
                        return std::format("{:08X}: equip state {}, its stack is equipped {}", id, state, a_stack.IsEquipped());
                    }
                    const auto* weapon = a_item.object->As<RE::TESObjectWEAP>();
                    const auto* armor = a_item.object->As<RE::TESObjectARMO>();
                    if ((weapon && !(filter & 2)) || (armor && !(filter & 4)) || (filter & ~std::uint32_t{ 1 }) == 0) {
                        return std::format("{:08X}: filter {:X} for a {}", id, filter, className(a_item.object));
                    }
                    if (!RE::ContainerMenuBase::GetPlayerOwnsItem(a_item)) {
                        return std::format("{:08X}: the player has it, GetPlayerOwnsItem says no", id);
                    }
                    if (armor) {
                        ++armors;
                        const bool isUnder = (armor->bipedModelData.bipedObjectSlots & 0x7C0) != 0;
                        if (RE::PipboyInventoryUtils::IsUnderwear(armor) != isUnder) {
                            return std::format("{:08X}: slots {:X}, IsUnderwear {}", id, armor->bipedModelData.bipedObjectSlots, !isUnder);
                        }
                        (void)RE::PipboyInventoryUtils::MatchesSlot(armor, RE::PipboyInventoryUtils::PAPER_DOLL_ARMOR_SLOTS::kHelmet);
                    } else if (RE::PipboyInventoryUtils::IsUnderwear(a_item.object)) {
                        return std::format("{:08X}: a {} is underwear", id, className(a_item.object));
                    }
                    return std::nullopt;
                },
                stacks);
            ctx.note("stacks", std::format("{}, {} of armor", stacks, armors));
            if (wrong) {
                return Step::fail(*wrong);
            }
            return stacks ? Step::pass() : Step::skip("the player has no items");
        }

        REBENCH_PROBE("R24", "menus-item-rules", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "each of the player's stacks: its equip state, tab and owner, and an armor's layer, against the stack's flags and the armor's slots",
            },
            [](Context& ctx) -> Step {
                return itemRules(ctx);
            });

        /**
         * An item's rows made again: as many rows as before, and the item still has some.
         */
        Step pipboyRows(Context& ctx)
        {
            auto* manager = RE::PipboyDataManager::GetSingleton();
            auto* list = RE::PlayerCharacter::GetSingleton()->inventoryList;
            if (!manager || !list || manager->inventoryData.sortedItems.empty()) {
                return Step::skip("the Pip-Boy's item list is empty: it has not been opened yet");
            }
            auto& data = manager->inventoryData;
            const auto rows = data.sortedItems.size();
            const RE::BGSInventoryItem* chosen = nullptr;
            const RE::BSAutoReadLock lock{ list->rwLock };
            for (const auto& item : list->data) {
                if (item.object && data.itemEntries.contains(item.object->GetFormID())) {
                    chosen = &item;
                    break;
                }
            }
            if (!chosen) {
                return Step::skip("no item of the player's has a row");
            }
            data.RepopulateItem(chosen);
            const auto after = data.sortedItems.size();
            const bool isListed = data.itemEntries.contains(chosen->object->GetFormID());
            ctx.note("rows", std::format("{:08X}: {} -> {}, listed {}", chosen->object->GetFormID(), rows, after, isListed));
            return after == rows && isListed ? Step::pass() : Step::fail("RepopulateItem changed the number of rows, or lost the item");
        }

        REBENCH_PROBE("R24", "menus-pipboy-rows", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "one item's Pip-Boy rows made again: the list keeps its length and the item its rows",
            },
            [](Context& ctx) -> Step {
                return pipboyRows(ctx);
            });

        Step checkContainer(Context& ctx)
        {
            const auto ui = RE::UI::GetSingleton();
            const auto menu = ui->GetMenuOpen<RE::ContainerMenu>() ? ui->GetMenu<RE::ContainerMenu>() : nullptr;
            if (!menu) {
                return Step::skip("the container menu didn't stay open");
            }
            const auto before = menu->containerRef;
            menu->SetContainerRef(before);
            if (menu->containerRef != before) {
                return Step::fail("SetContainerRef changed the container it was given");
            }
            auto& models = menu->inv3DModelManager;
            const auto translate = models.GetModelTranslate();
            const auto rotation = models.GetModelRotation();
            const float scale = models.GetModelScale();
            const bool isAvailable = models.GetModelAvailable();
            ctx.note("model", std::format("{} loaded, available {}, at {} {} {}, scale {}", models.loadedModels.size(), isAvailable, translate.x, translate.y, translate.z, scale));
            if (models.loadedModels.empty()) {
                if (isAvailable || !common::fEqual(scale, 1.0F) || !common::fEqual(rotation.entry[0][0], 1.0F)) {
                    return Step::fail("with no model loaded the answers aren't none, 1 and the identity");
                }
                return Step::skip("the menu shows no item: only the answers without a model were checked");
            }
            const auto* model = models.loadedModels.back().model.get();
            if (!model) {
                return Step::skip("the menu's item has no 3D yet");
            }
            if (!common::fEqual(translate.x, model->world.translate.x) || !common::fEqual(translate.y, model->world.translate.y) || !common::fEqual(scale, model->local.scale) ||
                !common::fEqual(rotation.entry[1][0], model->world.rotate.entry[1][0])) {
                return Step::fail("the model's place, turn or scale isn't its object's");
            }
            const float y = model->local.translate.y;
            models.Zoom(2.0F);
            const float moved = model->local.translate.y;
            models.Zoom(-2.0F);
            ctx.note("zoom", std::format("{} -> {} -> {}", y, moved, model->local.translate.y));
            if (std::abs(moved - y - 2.0F * scale) > 0.01F || std::abs(model->local.translate.y - y) > 0.01F) {
                return Step::fail("Zoom didn't move the model by the distance times its scale, and back");
            }
            models.StoreModelXRotation();
            models.StoreModelPosition();
            return Step::pass();
        }

        REBENCH_PROBE("R24", "menus-container", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = re::MENU_SCENE_FRAMES + 10,
                .description = "the container menu on a container of the cell: its container set again, its item's 3D read, moved and put back; then it is closed",
            },
            [](Context& ctx) {
                return re::runMenuScene(ctx,
                    { .menu = "ContainerMenu",
                        .open = [](Context&) -> std::optional<std::string> {
                            const auto container = re::findInPlayerCell([](RE::TESObjectREFR& a_reference) {
                                return a_reference.GetObjectReference()->GetFormType() == RE::ENUM_FORM_ID::kCONT;
                            });
                            if (!container) {
                                return "the cell has no container";
                            }
                            RE::ContainerMenu::OpenContainerMenu(*container, static_cast<RE::ContainerMenuMode>(0), false);
                            return std::nullopt;
                        },
                        .check = checkContainer });
            });
    }
}
