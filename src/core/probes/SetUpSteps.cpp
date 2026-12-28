// The set-up steps of the plans (plans/): each brings the scene into a state the probes after it need, and proves nothing.

#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <functional>
#include <numbers>
#include <optional>
#include <string>

#include "RE/Bethesda/VATSMenuPrivate.h"
#include "core/actions/ActionStarter.h"
#include "core/game/Equipping.h"
#include "core/game/Placing.h"
#include "core/game/PlayerNodes.h"
#include "core/probe/Probe.h"
#include "core/probe/ProbeTool.h"
#include "core/probe/Registry.h"
#include "core/probes/SetUpSteps.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::set_up
{
    namespace
    {
        using namespace f4cf;

        constexpr std::uint32_t MENU_FRAMES = 1200;
        constexpr std::uint32_t EQUIP_FRAMES = 1200;
        constexpr std::uint32_t WANDS_FRAMES = 30000;
        constexpr std::uint32_t VATS_FRAMES = 3600;

        // the menus a set-up step opens by their name alone, for the probes that look at whatever is open
        constexpr std::array MENUS{ "LevelUpMenu", "SleepWaitMenu", "FavoritesMenu", "CreditsMenu", "VignetteMenu" };
    }

    bool isMenuOpen(const char* a_menu)
    {
        const auto* ui = RE::UI::GetSingleton();
        return ui && ui->GetMenuOpen(a_menu);
    }

    void queueMenu(const char* a_menu, const RE::UI_MESSAGE_TYPE a_type)
    {
        RE::UIMessageQueue::GetSingleton()->AddMessage(a_menu, a_type);
    }

    namespace
    {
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
    }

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

    namespace
    {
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

        // ----------------------------------------------------------------------------------------------- V.A.T.S. on someone

        // whom V.A.T.S. aims at, from the step that opens it to the one that closes it
        RE::ObjectRefHandle s_vatsTarget;

        /**
         * Deletes the settler of the V.A.T.S. steps. The step that ends with him gone need not be the one that placed him.
         */
        void removeVatsTarget(Context& ctx)
        {
            if (const auto target = s_vatsTarget ? s_vatsTarget.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(target->GetFormID());
                ctx.destroyRef(target->GetFormID(), [&] {
                    game::deleteReference(*target);
                });
            }
            s_vatsTarget = {};
        }

        /**
         * Where a target has to stand for V.A.T.S. to show his parts, on the player's floor; none when there is no such place. On
         * flat that is anywhere in view. VR shows the parts of the body the weapon hand's ray hits, and of nobody else, so it is
         * where that ray passes at the height of a chest.
         */
        std::optional<RE::NiPoint3> vatsPlace()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto& feet = player->data.location;
#ifdef ENABLE_FALLOUT_VR
            constexpr std::array DISTANCES{ 250.0F, 200.0F, 300.0F, 150.0F, 350.0F, 400.0F };
            constexpr float LOWEST = 50.0F;
            constexpr float HIGHEST = 100.0F;
            const auto* hand = player->vrNodes.primaryWeaponOffsetNode;
            if (!hand) {
                return std::nullopt;
            }
            const auto& from = hand->world.translate;
            const auto& along = hand->world.rotate.entry[1];
            const float level = std::hypot(along.x, along.y);
            for (const float distance : DISTANCES) {
                const float height = level > 0.5F ? from.z + along.z / level * distance - feet.z : 0.0F;
                if (height > LOWEST && height < HIGHEST) {
                    return RE::NiPoint3{ from.x + along.x / level * distance, from.y + along.y / level * distance, feet.z };
                }
            }
            return std::nullopt;
#else
            constexpr float DISTANCE = 300.0F;
            const float heading = player->data.angle.z;
            return RE::NiPoint3{ feet.x + std::sin(heading) * DISTANCE, feet.y + std::cos(heading) * DISTANCE, feet.z };
#endif
        }

        /**
         * The object behind the open V.A.T.S. menu; null while it is shut.
         */
        const RE::VATSMenuPrivate::VatsMenuObj* vatsObject()
        {
            const auto menu = isMenuOpen("VATSMenu") ? RE::UI::GetSingleton()->GetMenu<RE::VATSMenu>() : nullptr;
            return menu ? static_cast<const RE::VATSMenuPrivate::VatsMenuObj*>(menu->vatsMenuObject.get()) : nullptr;
        }

        struct VatsOpening
        {
            std::uint32_t visible = 0;
            bool isStill = false;
            std::uint32_t asked = 0;
            std::uint32_t askedAt = 0;
            std::uint32_t withParts = 0;
        };

        /**
         * Places a settler ahead, waits until the game has drawn him and nothing stands between, has him stand still, and opens
         * V.A.T.S. on him. It is there when the menu lists his parts; the menu and he stay for the probes after this step.
         */
        Step openVats(Context& ctx)
        {
            constexpr RE::TESFormID SETTLER = 0x20593;
            constexpr std::uint32_t VISIBLE_FRAMES = 60;
            constexpr std::uint32_t ASK_FRAMES = 180;
            constexpr std::uint32_t PARTS_FRAMES = 30;
            // the step cleans up by itself, before the frame budget ends it
            constexpr std::uint32_t LIMIT = VATS_FRAMES - 120;

            auto& run = ctx.state<VatsOpening>();
            const auto giveUp = [&](std::string why) {
                queueMenu("VATSMenu", RE::UI_MESSAGE_TYPE::kHide);
                removeVatsTarget(ctx);
                return Step::fail(std::move(why));
            };
            if (ctx.step() == 0) {
                if (isMenuOpen("VATSMenu")) {
                    return Step::fail("V.A.T.S. is open already");
                }
                removeVatsTarget(ctx);
                const auto place = vatsPlace();
                if (!place) {
                    return Step::fail("the weapon hand points at no place where someone can stand: pose the primary wand level and ahead");
                }
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                s_vatsTarget = base ? game::placeInWorld(*base, *place, RE::PlayerCharacter::GetSingleton()->data.angle.z + std::numbers::pi_v<float>) : RE::ObjectRefHandle{};
                const auto placed = s_vatsTarget ? s_vatsTarget.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("nobody was placed");
                }
                ctx.ownRef(placed->GetFormID());
                return Step::next();
            }

            const auto target = s_vatsTarget.get();
            if (!target) {
                return giveUp("the settler is gone");
            }
            if (const auto* object = vatsObject()) {
                run.withParts = object->parts.size() > 0 ? run.withParts + 1 : 0;
                if (run.withParts >= PARTS_FRAMES) {
                    return Step::pass(std::format("{} parts, asked {} times", object->parts.size(), run.asked));
                }
                return ctx.frame() < LIMIT ? Step::next() : giveUp("the menu is open and lists no part: on VR the weapon hand has to point at the settler's body");
            }
            if (ctx.frame() >= LIMIT) {
                return giveUp(run.asked == 0 ? "the player never saw the settler: look level and ahead"
                                             : std::format("the menu didn't open, asked {} times. {}", run.asked, actions::g_actionStarter.lastProblem()));
            }
            bool isPicked = false;
            const bool isSeen = RE::VATSMenuPrivate::IsValidVATSTarget(s_vatsTarget, true) && RE::PlayerCharacter::GetSingleton()->HasLOSToTarget(target.get(), isPicked);
            run.visible = isSeen ? run.visible + 1 : 0;
            if (run.visible < VISIBLE_FRAMES) {
                return Step::next();
            }
            if (!run.isStill) {
                // a settler walks off, out of the hand's ray
                target->As<RE::Actor>()->SetProcessMe(false, false);
                run.isStill = true;
                run.visible = 0;
                return Step::next();
            }
            if (run.asked == 0 || ctx.frame() - run.askedAt >= ASK_FRAMES) {
                ++run.asked;
                run.askedAt = ctx.frame();
                if (const auto why = actions::g_actionStarter.start(actions::Action::Vats, {}); !why.empty()) {
                    return giveUp(why);
                }
            }
            return Step::next();
        }

        /**
         * Closes V.A.T.S. and deletes the settler it was open on.
         */
        Step closeVats(Context& ctx)
        {
            constexpr std::uint32_t ASK_FRAMES = 60;
            if (isMenuOpen("VATSMenu")) {
                if (ctx.frame() % ASK_FRAMES == 0) {
                    queueMenu("VATSMenu", RE::UI_MESSAGE_TYPE::kHide);
                }
                return Step::next();
            }
            removeVatsTarget(ctx);
            return Step::pass();
        }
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

    REBENCH_PROBE("setup", "vats", Safety::Mutating,
        {
            .needs = { "world", "wands" },
            .frameBudget = VATS_FRAMES,
            .setUp = true,
            .description = "V.A.T.S. open on a settler placed ahead, his parts listed. VR: the primary wand level and ahead. setup/vats-off ends it",
        },
        openVats);

    REBENCH_PROBE("setup", "vats-off", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = MENU_FRAMES,
            .setUp = true,
            .description = "V.A.T.S. closed, and the settler of setup/vats deleted",
        },
        closeVats);
}
