#include "core/re/MenuScene.h"

namespace re_bench::re
{
    using probe::Context;
    using probe::Step;

    namespace
    {
        constexpr std::uint32_t OPEN_FRAMES = 400;
        // an open menu's movie is still setting itself up in its first frames
        constexpr std::uint32_t SETTLE_FRAMES = 30;
        constexpr std::uint32_t CLOSE_FRAMES = 400;
        // a menu asked for may still come after the wait for it, so it must stay away this long
        constexpr std::uint32_t GONE_FRAMES = 60;
        constexpr std::uint32_t HIDE_INTERVAL = 60;

        enum class Phase : std::uint8_t
        {
            Start,
            Open,
            Settle,
            Close,
        };

        struct SceneState
        {
            Phase phase = Phase::Start;
            // the frame the phase started in, and the last one the menu was seen in while closing
            std::uint32_t since = 0;
            std::uint32_t lastSeen = 0;
            bool isOwn = false;
            std::optional<Step> result;
        };

        void enter(Context& ctx, SceneState& state, const Phase phase)
        {
            state.phase = phase;
            state.since = ctx.frame();
            state.lastSeen = ctx.frame();
        }

        /**
         * Asks the game to close a menu. Flat's Pip-Boy ignores a plain hide: its manager lowers it. Workshop mode is left,
         * which closes WorkshopMenu; a hide alone would leave its camera and controls behind. The workshop's first-time
         * tutorial box blocks leaving it, so an open message box is hidden first.
         */
        void hideMenu(const std::string& menu)
        {
#ifndef ENABLE_FALLOUT_VR
            if (menu == RE::PipboyMenu::MENU_NAME) {
                RE::PipboyManager::GetSingleton()->PlayPipboyCloseAnim(true);
                return;
            }
#endif
            if (menu == RE::WorkshopMenu::MENU_NAME) {
                if (RE::UI::GetSingleton()->GetMenuOpen<RE::MessageBoxMenu>()) {
                    RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                }
                RE::Workshop::RequestExitWorkshop(false);
                return;
            }
            RE::UIMessageQueue::GetSingleton()->AddMessage(menu, RE::UI_MESSAGE_TYPE::kHide);
        }

        Step finish(Context& ctx, const MenuScene& scene, Step result)
        {
            if (scene.cleanup) {
                scene.cleanup(ctx);
            }
            return result;
        }
    }

    /**
     * One step of a scene, over as many frames as it takes: opens the menu, checks it and closes it. A menu that was
     * open before is only checked, and stays. The check's outcome is the probe's, unless the menu doesn't close.
     */
    Step runMenuScene(Context& ctx, const MenuScene& scene)
    {
        auto& state = ctx.state<SceneState>();
        const bool isOpen = RE::UI::GetSingleton()->GetMenuOpen(scene.menu);
        const auto elapsed = ctx.frame() - state.since;

        switch (state.phase) {
        case Phase::Start:
            if (isOpen) {
                return scene.check(ctx);
            }
            if (const auto wrong = scene.open(ctx)) {
                return finish(ctx, scene, Step::fail(std::format("can't open {}: {}", scene.menu, *wrong)));
            }
            state.isOwn = true;
            enter(ctx, state, Phase::Open);
            return Step::next();
        case Phase::Open:
            if (isOpen) {
                enter(ctx, state, Phase::Settle);
            } else if (elapsed >= OPEN_FRAMES) {
                state.result = Step::fail(std::format("{} didn't open in {} frames", scene.menu, OPEN_FRAMES));
                enter(ctx, state, Phase::Close);
            }
            return Step::next();
        case Phase::Settle:
            if (!isOpen) {
                state.result = Step::fail(std::format("{} closed by itself", scene.menu));
                enter(ctx, state, Phase::Close);
            } else if (elapsed >= SETTLE_FRAMES) {
                state.result = scene.check(ctx);
                enter(ctx, state, Phase::Close);
            }
            return Step::next();
        case Phase::Close:
            if (isOpen) {
                if (elapsed >= CLOSE_FRAMES) {
                    return finish(ctx, scene, Step::fail(std::format("{} didn't close; the check said: {}", scene.menu, state.result->message)));
                }
                if (elapsed % HIDE_INTERVAL == 0) {
                    hideMenu(scene.menu);
                }
                state.lastSeen = ctx.frame();
                return Step::next();
            }
            return ctx.frame() - state.lastSeen < GONE_FRAMES ? Step::next() : finish(ctx, scene, *state.result);
        }
        return Step::fail("no such phase");
    }

    /**
     * Whether runMenuScene() opened the menu being checked, so it must show what the scene's `open` asked for.
     */
    bool isMenuSceneOwn(Context& ctx)
    {
        return ctx.state<SceneState>().isOwn;
    }

    /**
     * Asks the game for a menu by its name alone, for a menu that needs nothing else. Flat's Pip-Boy is raised by its
     * manager: shown any other way, the manager doesn't know of it and never closes it.
     */
    std::optional<std::string> showMenu(const std::string& menu)
    {
#ifndef ENABLE_FALLOUT_VR
        if (menu == RE::PipboyMenu::MENU_NAME) {
            RE::PipboyManager::GetSingleton()->PlayPipboyGenericOpenAnim(menu, "", true);
            return std::nullopt;
        }
#endif
        RE::UIMessageQueue::GetSingleton()->AddMessage(menu, RE::UI_MESSAGE_TYPE::kShow);
        return std::nullopt;
    }

    /**
     * The first reference of the player's cell that is enabled, has its 3D and matches; null without one.
     */
    RE::NiPointer<RE::TESObjectREFR> findInPlayerCell(const std::function<bool(RE::TESObjectREFR&)>& matches)
    {
        auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
        if (!cell) {
            return nullptr;
        }
        // copied, so that nothing of the game's is called under the cell's lock
        std::vector<RE::NiPointer<RE::TESObjectREFR>> references;
        cell->CellRefLockEnter();
        references.assign(cell->references.begin(), cell->references.end());
        cell->CellRefLockLeave();

        const auto found = std::ranges::find_if(references, [&](const auto& reference) {
            return reference && !reference->IsDisabled() && !reference->IsDeleted() && reference->GetObjectReference() && reference->Get3D() && matches(*reference);
        });
        return found != references.end() ? *found : nullptr;
    }
}
