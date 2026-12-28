// The set-up steps of the plans (plans/): each brings the scene into a state the probes after it need, and proves nothing.

#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <string>

#include "core/game/Equipping.h"
#include "core/game/PlayerNodes.h"
#include "core/probe/Probe.h"
#include "core/probe/ProbeTool.h"
#include "core/probe/Registry.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::set_up
{
    namespace
    {
        using namespace f4cf;

        // a load takes no frames while the game thread is busy with it, so these are an upper limit and not a wait
        constexpr std::uint32_t TRAVEL_FRAMES = 60000;
        constexpr std::uint32_t MENU_FRAMES = 1200;
        constexpr std::uint32_t EQUIP_FRAMES = 1200;
        constexpr std::uint32_t WANDS_FRAMES = 30000;

        // the menus a set-up step opens by their name alone, for the probes that look at whatever is open
        constexpr std::array MENUS{ "LevelUpMenu", "SleepWaitMenu", "FavoritesMenu", "CreditsMenu", "VignetteMenu" };

        bool isMenuOpen(const char* a_menu)
        {
            const auto* ui = RE::UI::GetSingleton();
            return ui && ui->GetMenuOpen(a_menu);
        }

        void queueMenu(const char* a_menu, const RE::UI_MESSAGE_TYPE a_type)
        {
            RE::UIMessageQueue::GetSingleton()->AddMessage(a_menu, a_type);
        }

        /**
         * Answers an open message box with its first button, or hides it when it has no message. While one is open the console
         * drops a `coc` without a word, and the physics and the AI stand still.
         */
        void answerMessageBox()
        {
            const auto box = RE::UI::GetSingleton()->GetMenu<RE::MessageBoxMenu>();
            if (auto* menu = static_cast<RE::MessageBoxMenu*>(box.get()); menu && menu->GetCurrentMessage()) {
                menu->OnButtonPress(0);
            } else {
                queueMenu(RE::MessageBoxMenu::MENU_NAME.data(), RE::UI_MESSAGE_TYPE::kHide);
            }
        }

        /**
         * Asks every menu of MENUS that is open to close, but `a_keep`, and a message box; false while one was open.
         */
        bool areMenusClosed(const std::string_view a_keep = {})
        {
            bool closed = true;
            for (const auto* menu : MENUS) {
                if (menu != a_keep && isMenuOpen(menu)) {
                    queueMenu(menu, RE::UI_MESSAGE_TYPE::kHide);
                    closed = false;
                }
            }
            if (isMenuOpen("MessageBoxMenu")) {
                answerMessageBox();
                closed = false;
            }
            return closed;
        }

        // ------------------------------------------------------------------------------------------------------------- places

        bool isInQasmoke()
        {
            constexpr RE::TESFormID QASMOKE = 0x1F7A9;
            const auto* player = game::getLoadedPlayer();
            const auto* cell = player ? player->GetParentCell() : nullptr;
            return cell && cell->GetFormID() == QASMOKE;
        }

        /**
         * Whether the player is in the cell of SanctuaryExt (-20, 21) or one beside it.
         */
        bool isInSanctuary()
        {
            constexpr RE::TESFormID COMMONWEALTH = 0x3C;
            constexpr float CELL = 4096.0F;
            const auto* player = game::getLoadedPlayer();
            const auto* cell = player ? player->GetParentCell() : nullptr;
            if (!cell || cell->IsInterior() || !cell->worldSpace || cell->worldSpace->GetFormID() != COMMONWEALTH) {
                return false;
            }
            const auto& location = player->data.location;
            return std::abs(location.x / CELL + 19.5F) < 1.5F && std::abs(location.y / CELL - 21.5F) < 1.5F;
        }

        /**
         * The command to SanctuaryExt. With a mod that puts exterior cells into the map of editor IDs, that map can hold the
         * cell after the engine freed it, and `coc` would load it: then the way is by the cell's coordinates.
         */
        std::string toSanctuary()
        {
            const auto* form = RE::TESForm::GetFormByEditorID("SanctuaryExt");
            const auto rtti = form ? re::rttiName(form) : std::nullopt;
            return form && (!rtti || rtti->name != "TESObjectCELL") ? "cow Commonwealth -20 21" : "coc SanctuaryExt";
        }

        struct Travel
        {
            int asked = 0;
            std::uint32_t askedAt = 0;
            std::chrono::steady_clock::time_point askedWhen;
            std::uint32_t settled = 0;
            int boxes = 0;
        };

        /**
         * Brings the player to a place, from the main menu too, and waits until nothing loads and no box is open any more. The
         * game sometimes ignores a command given right after the main menu appeared, so it is given again when no load began.
         */
        Step travel(Context& ctx, bool (*a_isThere)(), const std::function<std::string()>& a_command)
        {
            constexpr int ASKS = 4;
            constexpr std::uint32_t ASK_FRAMES = 600;
            constexpr auto ASK_TIME = std::chrono::seconds(20);
            // a mod's box that greets a new game comes some seconds after the load
            constexpr std::uint32_t AFTER_LOAD_FRAMES = 600;
            constexpr std::uint32_t THERE_FRAMES = 60;
            constexpr std::uint32_t MENU_INTERVAL = 30;

            auto& run = ctx.state<Travel>();
            const auto wait = [&] {
                run.settled = 0;
                return Step::next();
            };
            if (isMenuOpen("LoadingMenu")) {
                run.askedAt = ctx.frame();
                run.askedWhen = std::chrono::steady_clock::now();
                return wait();
            }
            if (ctx.frame() % MENU_INTERVAL == 0 && !areMenusClosed()) {
                ctx.note("menus or boxes closed", std::to_string(++run.boxes));
                return wait();
            }
            if (a_isThere()) {
                return ++run.settled < (run.asked > 0 ? AFTER_LOAD_FRAMES : THERE_FRAMES) ? Step::next() : Step::pass(std::format("there after {} commands", run.asked));
            }
            const bool canAsk = game::isPlayerLoaded() || isMenuOpen("MainMenu");
            const bool isIgnored = ctx.frame() - run.askedAt >= ASK_FRAMES && std::chrono::steady_clock::now() - run.askedWhen >= ASK_TIME;
            if (!canAsk || isMenuOpen("MessageBoxMenu") || (run.asked > 0 && !isIgnored)) {
                return wait();
            }
            if (run.asked == ASKS) {
                return Step::fail(std::format("not there after {} commands", ASKS));
            }
            const auto command = a_command();
            RE::Console::ExecuteCommand(command.c_str());
            ctx.note(std::format("command {}", ++run.asked), command);
            run.askedAt = ctx.frame();
            run.askedWhen = std::chrono::steady_clock::now();
            return wait();
        }

        // ------------------------------------------------------------------------------------------------ the player's hands

        constexpr RE::TESFormID PISTOL = 0x4822;

        RE::TESFormID heldWeapon()
        {
            const auto held = game::getHeldWeapon(*game::getPlayer());
            return held ? held->weapon->GetFormID() : 0;
        }

        /**
         * Puts the 10mm pistol in the player's hand, one of his own if he has it.
         */
        Step takeGun(Context& ctx)
        {
            constexpr std::uint32_t ASK_FRAMES = 120;
            if (heldWeapon() == PISTOL) {
                return Step::pass();
            }
            if (ctx.frame() % ASK_FRAMES == 0) {
                if (ctx.frame() == ASK_FRAMES) {
                    RE::Console::ExecuteCommand(std::format("player.additem {:X} 1", PISTOL).c_str());
                }
                RE::Console::ExecuteCommand(std::format("player.equipitem {:X}", PISTOL).c_str());
            }
            return Step::next();
        }

        /**
         * Takes the weapon out of the player's hand; it stays in the inventory.
         */
        Step emptyHands(Context& ctx)
        {
            constexpr std::uint32_t ASK_FRAMES = 120;
            const auto held = heldWeapon();
            if (held == 0) {
                return Step::pass();
            }
            if (ctx.frame() % ASK_FRAMES == 0) {
                RE::Console::ExecuteCommand(std::format("player.unequipitem {:X}", held).c_str());
            }
            return Step::next();
        }

        // ------------------------------------------------------------------------------------------------------------- menus

        /**
         * Makes the console's menu, shown and hidden once: until then the game keeps what the console prints in a buffer, and
         * the probes of its output find none.
         */
        Step makeConsole(Context& ctx)
        {
            const auto* name = RE::Console::MENU_NAME.data();
            auto& isShown = ctx.state<bool>();
            if (!isShown) {
                if (RE::UI::GetSingleton()->GetMenu(name)) {
                    return Step::pass();
                }
                queueMenu(name, RE::UI_MESSAGE_TYPE::kShow);
                isShown = true;
                return Step::next();
            }
            if (!RE::UI::GetSingleton()->GetMenu(name)) {
                return Step::next();
            }
            if (isMenuOpen(name)) {
                queueMenu(name, RE::UI_MESSAGE_TYPE::kHide);
                return Step::next();
            }
            return Step::pass("made");
        }

        struct Opening
        {
            bool isAsked = false;
            std::uint32_t open = 0;
        };

        /**
         * Opens one menu of MENUS, the others closed first, and leaves it open for the probes after this step.
         */
        Step openMenu(Context& ctx, const char* a_menu)
        {
            constexpr std::uint32_t SETTLING_FRAMES = 90;
            auto& run = ctx.state<Opening>();
            if (!run.isAsked) {
                if (areMenusClosed(a_menu)) {
                    re::showMenu(a_menu);
                    run.isAsked = true;
                }
                return Step::next();
            }
            run.open = isMenuOpen(a_menu) ? run.open + 1 : 0;
            return run.open < SETTLING_FRAMES ? Step::next() : Step::pass();
        }

        /**
         * Registers a step for each menu, "menu-LevelUpMenu".
         */
        const bool s_menuSteps = [] {
            for (const auto* menu : MENUS) {
                Registry::get().add({
                    .slice = "setup",
                    .name = std::format("menu-{}", menu),
                    .safety = Safety::Mutating,
                    .options = { .needs = { "world" }, .frameBudget = MENU_FRAMES, .setUp = true, .description = std::format("opens {} and leaves it open", menu) },
                    .run =
                        [menu](Context& ctx) {
                            return openMenu(ctx, menu);
                        },
                });
            }
            return true;
        }();
    }

    REBENCH_PROBE("setup", "qasmoke", Safety::Mutating,
        {
            .frameBudget = TRAVEL_FRAMES,
            .setUp = true,
            .description = "the player in the test cell qasmoke, from the main menu too, with no menu or message box open",
        },
        [](Context& ctx) -> Step {
            return travel(ctx, isInQasmoke, [] {
                return std::string("coc qasmoke");
            });
        });

    REBENCH_PROBE("setup", "sanctuary", Safety::Mutating,
        {
            .frameBudget = TRAVEL_FRAMES,
            .setUp = true,
            .description = "the player outside, in Sanctuary, with no menu or message box open",
        },
        [](Context& ctx) -> Step {
            return travel(ctx, isInSanctuary, toSanctuary);
        });

    REBENCH_PROBE("setup", "wands", Safety::Mutating,
        {
            .frameBudget = WANDS_FRAMES,
            .setUp = true,
            .description = "waits until both wands are on, held by someone or posed through devbench's input; passes at once on flat. A load ends a pose",
        },
        [](Context&) -> Step {
            return unmetNeed("wands") ? Step::next() : Step::pass();
        });

    REBENCH_PROBE("setup", "gun", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = EQUIP_FRAMES,
            .setUp = true,
            .description = "a 10mm pistol in the player's hand",
        },
        takeGun);

    REBENCH_PROBE("setup", "bare-hands", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = EQUIP_FRAMES,
            .setUp = true,
            .description = "no weapon in the player's hand, as before a load: with a mod that counts rounds, a gun in the hand crashes it",
        },
        emptyHands);

    REBENCH_PROBE("setup", "console", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = MENU_FRAMES,
            .setUp = true,
            .description = "the console's menu made, which the probes of its output need",
        },
        makeConsole);
}
