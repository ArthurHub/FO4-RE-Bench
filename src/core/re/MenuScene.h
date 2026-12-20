#pragma once

#include <functional>
#include <optional>
#include <string>

#include "core/probe/Probe.h"

// Game side: a probe that needs a menu opens it, checks it, and closes it again.
namespace re_bench::re
{
    /**
     * A menu a probe opens for its check. `open` asks the game for it once and answers what keeps it from that, if
     * anything; `check` runs once, some frames after the menu is open; `cleanup` runs once the menu is gone, or when
     * it never opened.
     */
    struct MenuScene
    {
        std::string menu;
        std::function<std::optional<std::string>(probe::Context&)> open;
        probe::StepFunction check;
        std::function<void(probe::Context&)> cleanup;
    };

    // the frames runMenuScene() takes at most: the frameBudget of a probe that uses it must be more
    inline constexpr std::uint32_t MENU_SCENE_FRAMES = 1200;

    probe::Step runMenuScene(probe::Context& ctx, const MenuScene& scene);
    bool isMenuSceneOwn(probe::Context& ctx);

    std::optional<std::string> showMenu(const std::string& menu);
    RE::NiPointer<RE::TESObjectREFR> findInPlayerCell(const std::function<bool(RE::TESObjectREFR&)>& matches);
}
