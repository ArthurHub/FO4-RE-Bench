#include "core/actions/ActionsTool.h"

#include <format>
#include <stdexcept>

#include "core/actions/ActionHooks.h"
#include "core/actions/ActionStarter.h"
#include "core/actions/ActionTable.h"
#include "core/actions/GameActions.h"
#include "core/devbench/DevBench.h"

namespace
{
    using namespace f4cf::actions;

    // whose the action's blocks are when the call names nobody
    constexpr auto OWNER = "devbench";

    /**
     * Every action with what can be done with it on this game, and who blocks it now.
     */
    nlohmann::json list()
    {
        auto actions = nlohmann::json::array();
        for (std::size_t i = 0; i < ACTION_COUNT; ++i) {
            const auto action = static_cast<GameAction>(i);
            const auto& info = infoOf(action);
            nlohmann::json json = { { "name", info.name }, { "canBlock", info.canBlock }, { "start", toString(info.start) } };
            if (!info.alsoStops.empty()) {
                json["blockStopsToo"] = info.alsoStops;
            }
            if (const auto owners = ActionHooks::get().blocks().ownersOf(action); !owners.empty()) {
                json["blockedBy"] = owners;
            }
            actions.push_back(std::move(json));
        }
        return { { "actions", std::move(actions) }, { "held", ActionStarter::get().held() }, { "lastProblem", gameActions().lastProblem() } };
    }

    GameAction actionOf(const nlohmann::json& args)
    {
        const auto name = f4cf::devbench::argString(args, "name");
        const auto action = actionNamed(name);
        if (!action) {
            throw std::runtime_error("no action '" + name + "': see do=list");
        }
        return *action;
    }

    StartArguments argumentsOf(const nlohmann::json& args)
    {
        StartArguments arguments;
        arguments.x = args.value("x", arguments.x);
        arguments.y = args.value("y", arguments.y);
        arguments.hand = args.value("hand", arguments.hand);
        arguments.page = args.value("page", arguments.page);
        if (arguments.page > 4) {
            throw std::runtime_error("the Pip-Boy has the pages 0 to 4");
        }
        return arguments;
    }

    nlohmann::json answer(const std::optional<std::string>& problem)
    {
        if (problem) {
            throw std::runtime_error(*problem);
        }
        return { { "ok", true }, { "held", ActionStarter::get().held() } };
    }
}

namespace re_bench
{
    /**
     * Adds "actions" to the bench's devbench tool.
     */
    void ActionsTool::addAction()
    {
        f4cf::devbench::addAction({
            .name = "actions",
            .description = "The framework's game actions: jump, sneak, attack, VATS, the Pip-Boy, the pause menu and more, below the controller's input. do=list: every action, "
                           "whether it can be blocked and started here, who blocks it; do=block / allow (name, owner): refuse the game's own trigger, or let it be; "
                           "do=do (name): start it without input; do=hold / release (name, x, y): keep an attack, a throw, a grab or a stick's movement up; "
                           "do=menu (event): give the open menus a user event such as Accept or Cancel",
            .arguments = { { "do", f4cf::devbench::argument("string", "list, block, allow, do, hold, release or menu") },
                { "name", f4cf::devbench::argument("string", "an action from do=list") },
                { "owner", f4cf::devbench::argument("string", "for block and allow: whose block it is, devbench when not given") },
                { "x", f4cf::devbench::argument("number", "for hold Move and Turn: right, -1 to 1") },
                { "y", f4cf::devbench::argument("number", "for hold Move and, on flat, Turn: forward or up, -1 to 1") },
                { "hand", f4cf::devbench::argument("integer", "for Activate and Grab on VR: 0 left, 1 right, 2 the primary one") },
                { "page", f4cf::devbench::argument("integer", "for do Pipboy: 0 STAT, 1 INV, 2 DATA, 3 MAP, 4 RADIO; the last one when not given") },
                { "event", f4cf::devbench::argument("string", "for menu: the user event's name") } },
            .handler =
                [this](const nlohmann::json& args) {
                    return handle(args);
                },
        });
    }

    nlohmann::json ActionsTool::handle(const nlohmann::json& args)
    {
        const auto what = f4cf::devbench::argString(args, "do");
        if (what.empty() || what == "list") {
            return list();
        }
        if (what == "menu") {
            const auto event = f4cf::devbench::argString(args, "event");
            if (event.empty()) {
                throw std::runtime_error("which event?");
            }
            return answer(gameActions().sendToMenu(event));
        }
        const auto action = actionOf(args);
        auto owner = f4cf::devbench::argString(args, "owner");
        if (owner.empty()) {
            owner = OWNER;
        }
        auto& hooks = ActionHooks::get();
        if (what == "block") {
            if (!GameActions::canBlock(action)) {
                throw std::runtime_error("this game has no button for it, or no place that stops it alone: see blockStopsToo in do=list");
            }
            // on the list by the owner's name, which a mod's own ActionBlock doesn't have
            if (const auto problem = hooks.hookFor(action); !problem.empty()) {
                throw std::runtime_error(problem);
            }
            hooks.blocks().block(owner, action);
            return { { "blockedBy", hooks.blocks().ownersOf(action) } };
        }
        if (what == "allow") {
            hooks.blocks().allow(owner, action);
            return { { "blockedBy", hooks.blocks().ownersOf(action) } };
        }
        if (what == "do") {
            return answer(gameActions().perform(action, argumentsOf(args)));
        }
        if (what == "hold") {
            return answer(gameActions().hold(action, argumentsOf(args)));
        }
        if (what == "release") {
            return answer(gameActions().release(action));
        }
        throw std::runtime_error("do is list, block, allow, do, hold, release or menu");
    }
}
