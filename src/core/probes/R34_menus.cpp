// Round 34 (R34): the menus, blocked and started below the controller's input. The probes judge by whether UI has a menu open, and close it.

#include <cmath>
#include <format>
#include <string>

#include "core/actions/GameActions.h"
#include "core/game/Placing.h"
#include "core/probes/DCommon.h"
#include "core/probes/R34_common.h"

namespace re_bench::probe::r34
{
    namespace
    {
        using actions::GameAction;

        std::function<float()> isOpen(const std::string_view menu)
        {
            return [menu] {
                return RE::UI::GetSingleton()->GetMenuOpen(menu) ? 1.0F : 0.0F;
            };
        }

        std::function<void()> hide(const std::string_view menu)
        {
            return [menu] {
                RE::UIMessageQueue::GetSingleton()->AddMessage(menu, RE::UI_MESSAGE_TYPE::kHide);
            };
        }

        /**
         * Starts the action again, which closes what it opened.
         */
        std::function<void()> again(const GameAction action)
        {
            return [action] {
                actions::gameActions().perform(action);
            };
        }

        /**
         * What a menu's case needs before it begins: the menu closed.
         */
        std::function<std::optional<std::string>()> whileClosed(std::function<float()> measure)
        {
            return [measure = std::move(measure)]() -> std::optional<std::string> {
                return measure() > 0.0F ? std::optional<std::string>("it is open already") : std::nullopt;
            };
        }

        float isPipboyUp()
        {
            return RE::PipboyManager::GetSingleton()->QPipboyActive() ? 1.0F : 0.0F;
        }

        ActionCase pause()
        {
            ActionCase action{ .action = GameAction::Pause,
                .key = "Pause",
                .measure = isOpen("PauseMenu"),
                .undo = hide("PauseMenu"),
                .prepare = whileClosed(isOpen("PauseMenu")) };
#ifdef ENABLE_FALLOUT_VR
            action.trigger = [](Context&, const std::uint32_t frame, const bool isDown) {
                return pressWand(Wand::Secondary, MENU_BUTTON, frame, isDown);
            };
#endif
            return action;
        }

        /**
         * Whether the Pip-Boy is up is its manager's word: the one on VR's arm has no menu open.
         */
        ActionCase pipboy()
        {
            ActionCase action{ .action = GameAction::Pipboy,
                .key = "Pipboy",
                .measure = isPipboyUp,
                .undo = again(GameAction::Pipboy),
                .prepare = whileClosed(isPipboyUp),
                .wait = 500 };
#ifdef ENABLE_FALLOUT_VR
            action.trigger = [](Context&, const std::uint32_t frame, const bool isDown) {
                return wandKind() != WandKind::Lighthouse && pressWand(Wand::Secondary, TRIGGER, frame, isDown);
            };
#endif
            return action;
        }

        ActionCase console()
        {
            return { .action = GameAction::Console, .key = "Console", .measure = isOpen("Console"), .undo = again(GameAction::Console), .prepare = whileClosed(isOpen("Console")) };
        }

#ifndef ENABLE_FALLOUT_VR
        RE::ObjectRefHandle g_enemy;
        float g_health = 0.0F;

        void removeEnemy()
        {
            if (const auto enemy = g_enemy.get()) {
                f4cf::game::deleteReference(*enemy);
            }
            g_enemy = {};
        }

        /**
         * Puts a raider ahead of the player, in place of the last one, who has gone somewhere since.
         */
        void placeEnemy()
        {
            removeEnemy();
            const auto& at = RE::PlayerCharacter::GetSingleton()->data;
            const RE::NiPoint3 ahead{ at.location.x + std::sin(at.angle.z) * 400.0F, at.location.y + std::cos(at.angle.z) * 400.0F, at.location.z };
            if (auto* raider = RE::TESForm::GetFormByID<RE::TESNPC>(d_common::RAIDER)) {
                g_enemy = f4cf::game::placeInWorld(*raider, ahead, 0.0F);
            }
        }
#endif

        ActionCase vats()
        {
            ActionCase action{ .action = GameAction::Vats, .key = "VATS", .measure = isOpen("VATSMenu"), .undo = hide("VATSMenu"), .prepare = whileClosed(isOpen("VATSMenu")) };
#ifndef ENABLE_FALLOUT_VR
            // on flat the menu opens only with someone to aim at, whom the player has to stand
            action.prepare = []() -> std::optional<std::string> {
                if (RE::UI::GetSingleton()->GetMenuOpen<RE::VATSMenu>()) {
                    return "it is open already";
                }
                g_health = d_common::toughen(*RE::PlayerCharacter::GetSingleton());
                return std::nullopt;
            };
            action.renew = placeEnemy;
            action.meanwhile = [](const bool isOver) {
                if (isOver) {
                    removeEnemy();
                    RE::PlayerCharacter::GetSingleton()->SetBaseActorValue(*RE::ActorValue::GetSingleton()->health, g_health);
                }
            };
            // the raider's body and the player's eyes for him take a while
            action.lead = 150;
#endif
#ifdef ENABLE_FALLOUT_VR
            action.trigger = [](Context&, const std::uint32_t frame, const bool isDown) {
                return pressWand(Wand::Primary, MENU_BUTTON, frame, isDown);
            };
#endif
            return action;
        }

        ActionCase favorites()
        {
            ActionCase action{ .action = GameAction::Favorites,
                .key = "Quickkeys",
                .measure = isOpen("FavoritesMenu"),
                .undo = hide("FavoritesMenu"),
                .prepare = whileClosed(isOpen("FavoritesMenu")) };
#ifdef ENABLE_FALLOUT_VR
            action.trigger = [](Context&, const std::uint32_t frame, const bool isDown) {
                return wandKind() == WandKind::Oculus && pressWand(Wand::Primary, STICK_CLICK, frame, isDown);
            };
#endif
            return action;
        }

        ActionCase wait()
        {
            return { .action = GameAction::Wait, .measure = isOpen("SleepWaitMenu"), .undo = hide("SleepWaitMenu"), .prepare = whileClosed(isOpen("SleepWaitMenu")) };
        }

        // ExtraFlags: only scripts answer when the thing is activated. A settlement's workshop has it until the settlement is the player's
        constexpr std::uint32_t ACTIVATION_BLOCKED = 1;
        RE::ObjectRefHandle g_freedWorkshop;

        /**
         * Whether the player stands by a workshop. One that isn't his yet is lent to him until the probe ends.
         */
        std::optional<std::string> isByWorkshop()
        {
            auto status = RE::Workshop::StartWorkshopStatus::kOk;
            auto* workshop = RE::Workshop::FindNearbyWorkshop(status);
            if (status == RE::Workshop::StartWorkshopStatus::kActivationBlocked) {
                workshop->extraList->SetExtraFlag(ACTIVATION_BLOCKED, false);
                g_freedWorkshop = RE::ObjectRefHandle(workshop);
                workshop = RE::Workshop::FindNearbyWorkshop(status);
            }
            return workshop && status == RE::Workshop::StartWorkshopStatus::kOk ? std::nullopt : std::optional<std::string>("stand in a settlement");
        }

        void giveWorkshopBack(const bool isOver)
        {
            // VR's button is the pause menu's too, where the workshop doesn't take the hold
            if (RE::UI::GetSingleton()->GetMenuOpen<RE::PauseMenu>()) {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::PauseMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            }
            // the first time in workshop mode the game explains it in a box, which stops the game. One that is only hidden comes back
            if (const auto box = RE::UI::GetSingleton()->GetMenu<RE::MessageBoxMenu>(); box && static_cast<RE::MessageBoxMenu&>(*box).GetCurrentMessage()) {
                static_cast<RE::MessageBoxMenu&>(*box).OnButtonPress(0);
            }
            if (const auto workshop = isOver ? g_freedWorkshop.get() : nullptr) {
                workshop->extraList->SetExtraFlag(ACTIVATION_BLOCKED, true);
                g_freedWorkshop = {};
            }
        }

        /**
         * The button is held past fEnterWorkshopDelay (1.5 s): the point of view's on flat, the pause menu's on VR.
         */
        ActionCase workshop()
        {
            ActionCase action{ .action = GameAction::Workshop,
                .key = "TogglePOV",
                .measure = isOpen("WorkshopMenu"),
                .undo =
                    [] {
                        RE::Workshop::RequestExitWorkshop(true);
                    },
                .prepare = isByWorkshop,
                .pressFrames = 150,
                .meanwhile = giveWorkshopBack,
                .wait = 900 };
#ifdef ENABLE_FALLOUT_VR
            action.trigger = [](Context&, const std::uint32_t frame, const bool isDown) {
                return pressWand(Wand::Secondary, MENU_BUTTON, frame, isDown);
            };
#endif
            return action;
        }

        REBENCH_PROBE("R34", "block-pause", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = ACTION_FRAMES,
                .description = "the pause button opens PauseMenu, not while Pause is blocked, and again after" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, pause());
            });
        REBENCH_PROBE("R34", "start-pause", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "TogglePauseMenu opens PauseMenu with the button's own call blocked" },
            [](Context& ctx) -> Step {
                return startAction(ctx, pause());
            });
        REBENCH_PROBE("R34", "block-pipboy", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = ACTION_FRAMES,
                .description = "the Pip-Boy's key raises it, not while Pipboy is blocked, and again after" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, pipboy());
            });
        REBENCH_PROBE("R34", "start-pipboy", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = ACTION_FRAMES,
                .description = "the Pip-Boy raised without input and lowered again; on VR by OpenPipboyVR and ClosePipboyVR" },
            [](Context& ctx) -> Step {
                return startAction(ctx, pipboy());
            });
        REBENCH_PROBE("R34", "block-console", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "the console's key opens it, not while Console is blocked, and again after" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, console());
            });
        REBENCH_PROBE("R34", "start-console", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "ToggleOpenConsole opens the console, and closes it" },
            [](Context& ctx) -> Step {
                return startAction(ctx, console());
            });
        REBENCH_PROBE("R34", "block-vats", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = ACTION_FRAMES,
                .description = "the VATS key opens VATSMenu, not while Vats is blocked, and again after; on flat with a raider of the probe's own to aim at" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, vats());
            });
        REBENCH_PROBE("R34", "start-vats", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "HandleMenuButton, given a button that is let go of, opens VATSMenu" },
            [](Context& ctx) -> Step {
                return startAction(ctx, vats());
            });
        REBENCH_PROBE("R34", "block-favorites", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = ACTION_FRAMES,
                .description = "the favorites' key opens FavoritesMenu, not while Favorites is blocked" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, favorites());
            });
        REBENCH_PROBE("R34", "start-favorites", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "the message with the number the game's own has opens FavoritesMenu" },
            [](Context& ctx) -> Step {
                return startAction(ctx, favorites());
            });
        REBENCH_PROBE("R34", "start-wait", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "SleepWaitMenu opens for a wait without a seat" }, [](Context& ctx) -> Step {
                return startAction(ctx, wait());
            });
        REBENCH_PROBE("R34", "start-workshop", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world", "exterior" }, .frameBudget = ACTION_FRAMES, .description = "workshop mode entered and left without input, in a settlement" },
            [](Context& ctx) -> Step {
                return startAction(ctx, workshop());
            });

        REBENCH_PROBE("R35b", "block-workshop", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "exterior", "wands" },
                .frameBudget = 7000,
                .description = "the workshop's button held enters workshop mode in a settlement, not while Workshop is blocked, and again after" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, workshop());
            });

        struct PageRun
        {
            std::uint32_t before = 0;
            std::uint32_t wanted = 0;
            std::uint32_t since = 0;
            bool isUp = false;
            bool isRight = false;
        };

        /**
         * The Pip-Boy asked up on another page than its last. Its movie keeps the page it shows in the object it shares with the game.
         */
        Step pipboyPage(Context& ctx)
        {
            auto& run = ctx.state<PageRun>();
            auto* manager = RE::PipboyManager::GetSingleton();
            if (ctx.step() == 0) {
                if (manager->QPipboyActive()) {
                    return Step::skip("the Pip-Boy is up already");
                }
                run.before = RE::PipboyMenu::GetCurrentPage();
                run.wanted = run.before == 2 ? 1 : 2;
                const auto why = actions::gameActions().perform(GameAction::Pipboy, { .page = static_cast<std::int32_t>(run.wanted) });
                return !why ? Step::next() : Step::fail(*why);
            }
            if (!run.isUp) {
                if (!manager->QPipboyActive() || ctx.frame() < 90) {
                    return ctx.frame() < 400 ? Step::next() : Step::fail("the Pip-Boy never came up");
                }
                run.isUp = true;
                run.since = ctx.frame();
                const auto menu = RE::UI::GetSingleton()->GetMenu<RE::PipboyMenu>();
                RE::Scaleform::GFx::Value page;
                const bool isRead = menu && menu->dataObj.IsObject() && menu->dataObj.GetMember("CurrentPage", &page) && (page.IsNumber() || page.IsInt() || page.IsUInt());
                const auto shown = !isRead           ? -1
                                   : page.IsNumber() ? static_cast<std::int32_t>(page.GetNumber())
                                   : page.IsInt()    ? page.GetInt()
                                                     : static_cast<std::int32_t>(page.GetUInt());
                ctx.note("page", std::format("asked for {}, the movie shows {}, before {}", run.wanted, shown, run.before));
                run.isRight = shown == static_cast<std::int32_t>(run.wanted);
                actions::gameActions().perform(GameAction::Pipboy);
                return Step::next();
            }
            if (manager->QPipboyActive() && ctx.frame() - run.since < 300) {
                return Step::next();
            }
            RE::PipboyMenu::GetCurrentPage() = run.before;
            return run.isRight ? Step::pass() : Step::fail("the movie isn't on the page asked for");
        }

        REBENCH_PROBE("R34", "pipboy-page", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = 900, .description = "the Pip-Boy opened on a page that wasn't its last, by the movie's own number" },
            [](Context& ctx) -> Step {
                return pipboyPage(ctx);
            });

        /**
         * PauseMenu opened, given the user event Cancel by its name, and gone.
         */
        Step menuCancel(Context& ctx)
        {
            auto& since = ctx.state<std::uint32_t>();
            const bool isUp = RE::UI::GetSingleton()->GetMenuOpen<RE::PauseMenu>();
            if (ctx.step() == 0) {
                if (isUp) {
                    return Step::skip("PauseMenu is open already");
                }
                RE::PauseMenu::TogglePauseMenu();
                return Step::next();
            }
            if (since == 0) {
                // the movie sets itself up in its first frames
                if (!isUp || ctx.frame() < 90) {
                    return ctx.frame() < 300 ? Step::next() : Step::fail("PauseMenu never opened");
                }
                since = ctx.frame();
                const auto why = actions::gameActions().sendToMenu("Cancel");
                return !why ? Step::next() : Step::fail(*why);
            }
            if (!isUp) {
                return Step::pass(std::format("closed after {} frames", ctx.frame() - since));
            }
            if (ctx.frame() - since < 240) {
                return Step::next();
            }
            RE::UIMessageQueue::GetSingleton()->AddMessage(RE::PauseMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            return Step::fail("PauseMenu stays open");
        }

        REBENCH_PROBE("R34", "menu-cancel", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = 900, .description = "the user event Cancel, given to the open menus with no controller, closes PauseMenu" },
            [](Context& ctx) -> Step {
                return menuCancel(ctx);
            });
    }
}
