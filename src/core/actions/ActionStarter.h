#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/actions/ActionTable.h"
#include "core/actions/HeldPress.h"

// Game side: starts the game's actions without a controller's input.
namespace re_bench::actions
{
    /**
     * What a start may say: a stick's position (-1 to 1) for Move and Turn, the hand for Activate and Grab on VR (0 left, 1 right, 2 the
     * primary one), and the Pip-Boy's page (0 STAT to 4 RADIO, -1 the last).
     */
    struct StartArguments
    {
        float x = 0.0F;
        float y = 0.0F;
        std::uint32_t hand = 2;
        std::int32_t page = -1;
    };

    /**
     * Starts, holds and ends actions. The player's are done inside the game's own input pass, by a handler of the bench's that comes after the
     * game's, before what they wrote is used; so nothing of them happens while the game takes no input for the player. An order that finds no
     * such moment within WAIT seconds is dropped. Orders come from the game thread.
     */
    class ActionStarter
    {
    public:
        static constexpr double WAIT = 0.5;

        std::string start(Action action, const StartArguments& arguments);
        std::string hold(Action action, const StartArguments& arguments);
        std::string release(Action action);
        std::string sendToMenus(const std::string& userEvent);

        void onFrameUpdate();
        void onPlayerInput();
        void onMenuInput(RE::BSInputEventReceiver* ui, const RE::InputEvent* queueHead);

        [[nodiscard]] std::vector<std::string> held() const;

        // why the last order did nothing; empty when it was carried out
        [[nodiscard]] const std::string& lastProblem() const
        {
            return _lastProblem;
        }

    private:
        struct Order
        {
            Action action = Action::Count;
            StartArguments arguments;
            double since = 0.0;
        };

        struct Hold
        {
            HeldPress press;
            StartArguments arguments;
        };

        std::string prepare(Action action);
        void once(const Order& order);
        bool keepUp(Action action, Hold& hold, double now, float seconds);

        std::vector<Order> _orders;
        std::map<Action, Hold> _held;
        double _lastInput = 0.0;
        std::string _lastProblem;
    };

    inline ActionStarter g_actionStarter;

#ifdef ENABLE_FALLOUT_VR
    std::optional<std::int32_t> deviceOfHand(std::uint32_t hand);
#endif
}
