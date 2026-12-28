#include "core/actions/ActionsTool.h"

#include <format>
#include <stdexcept>

#include "core/actions/ActionHooks.h"
#include "core/actions/ActionStarter.h"
#include "core/actions/ActionTable.h"
#include "core/devbench/DevBench.h"

namespace
{
    using namespace re_bench::actions;

    constexpr auto GAME =
#ifdef ENABLE_FALLOUT_VR
        Game::VR;
#else
        Game::Flat;
#endif

    // whose the action's blocks are when the call names nobody
    constexpr auto OWNER = "devbench";

    /**
     * Every action with what can be done with it on this game, and who blocks it now.
     */
    nlohmann::json list()
    {
        auto actions = nlohmann::json::array();
        for (std::size_t i = 0; i < ACTION_COUNT; ++i) {
            const auto action = static_cast<Action>(i);
            const auto& info = infoOf(action, GAME);
            nlohmann::json json = { { "name", info.name }, { "canBlock", info.canBlock }, { "start", toString(info.start) } };
            if (!info.alsoStops.empty()) {
                json["blockStopsToo"] = info.alsoStops;
            }
            if (const auto owners = g_actionHooks.blocks.ownersOf(action); !owners.empty()) {
                json["blockedBy"] = owners;
            }
            actions.push_back(std::move(json));
        }
        return { { "actions", std::move(actions) }, { "held", g_actionStarter.held() }, { "lastProblem", g_actionStarter.lastProblem() } };
    }

    Action actionOf(const nlohmann::json& args)
    {
        const auto name = f4cf::devbench::argString(args, "action");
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

    nlohmann::json answer(const std::string& problem)
    {
        if (!problem.empty()) {
            throw std::runtime_error(problem);
        }
        return { { "ok", true }, { "held", g_actionStarter.held() } };
    }
}

namespace re_bench::actions
{
    /**
     * Adds "actions" to the bench's devbench tool.
     */
    void ActionsTool::addAction()
    {
        f4cf::devbench::addAction({
            .name = "actions",
            .description = "The game actions prototype: jump, sneak, attack, VATS, the Pip-Boy, the pause menu and more, below the controller's input. do=list: every action, "
                           "whether it can be blocked and started here, who blocks it; do=block / allow (action, owner): refuse the game's own trigger, or let it be; "
                           "do=do (action): start it without input; do=hold / release (action, x, y): keep an attack, a throw, a grab or a stick's movement up; "
                           "do=menu (event): give the open menus a user event such as Accept or Cancel",
            .arguments = { { "do", f4cf::devbench::argument("string", "list, block, allow, do, hold, release or menu") },
                { "action", f4cf::devbench::argument("string", "an action's name from do=list") },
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

    void ActionsTool::onFrameUpdate()
    {
        g_actionStarter.onFrameUpdate();
    }

    nlohmann::json ActionsTool::handle(const nlohmann::json& args)
    {
        const auto what = f4cf::devbench::argString(args, "do");
        if (what.empty() || what == "list") {
            return list();
        }
        if (what == "menu") {
            const auto event = f4cf::devbench::argString(args, "event");
            return answer(event.empty() ? "which event?" : g_actionStarter.sendToMenus(event));
        }
        const auto action = actionOf(args);
        auto owner = f4cf::devbench::argString(args, "owner");
        if (owner.empty()) {
            owner = OWNER;
        }
        if (what == "block") {
            if (!infoOf(action, GAME).canBlock) {
                return answer("this game has no button for it, or no place that stops it alone: see blockStopsToo in do=list");
            }
            if (const auto problem = g_actionHooks.hookFor(action); !problem.empty()) {
                return answer(problem);
            }
            g_actionHooks.blocks.block(owner, action);
            return { { "blockedBy", g_actionHooks.blocks.ownersOf(action) } };
        }
        if (what == "allow") {
            g_actionHooks.blocks.allow(owner, action);
            return { { "blockedBy", g_actionHooks.blocks.ownersOf(action) } };
        }
        if (what == "do") {
            return answer(g_actionStarter.start(action, argumentsOf(args)));
        }
        if (what == "hold") {
            return answer(g_actionStarter.hold(action, argumentsOf(args)));
        }
        if (what == "release") {
            return answer(g_actionStarter.release(action));
        }
        throw std::runtime_error("do is list, block, allow, do, hold, release or menu");
    }
}
