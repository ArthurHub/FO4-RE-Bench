#pragma once

#include <nlohmann/json.hpp>

namespace re_bench::actions
{
    /**
     * The devbench action "actions": blocks the game's own triggers of what the player and the menus do, and starts it without a controller's
     * input. Nothing in the game is changed before the first block or start. Game thread only.
     */
    class ActionsTool
    {
    public:
        void addAction();
        void onFrameUpdate();

    private:
        nlohmann::json handle(const nlohmann::json& args);
    };
}
