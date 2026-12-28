#pragma once

// What the set-up steps of the two files share: SetUpSteps.cpp has the bodies, and SetUpScenes.cpp uses them.

#include <cstdint>
#include <functional>
#include <string>

#include "core/probe/Probe.h"

namespace re_bench::probe::set_up
{
    // a load takes no frames while the game thread is busy with it, so these are an upper limit and not a wait
    inline constexpr std::uint32_t TRAVEL_FRAMES = 60000;

    bool isMenuOpen(const char* a_menu);
    void queueMenu(const char* a_menu, RE::UI_MESSAGE_TYPE a_type);
    Step travel(Context& ctx, bool (*a_isThere)(), const std::function<std::string()>& a_command);
}
