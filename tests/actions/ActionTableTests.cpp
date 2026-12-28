#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string>

#include "core/actions/ActionTable.h"

using namespace re_bench::actions;

TEST_CASE("every action has its row, under one name on both games")
{
    std::set<std::string> names;
    for (std::size_t i = 0; i < ACTION_COUNT; ++i) {
        const auto action = static_cast<Action>(i);
        const auto& flat = infoOf(action, Game::Flat);
        const auto& vr = infoOf(action, Game::VR);
        CHECK(flat.action == action);
        CHECK(vr.action == action);
        CHECK(flat.name == vr.name);
        CHECK(names.insert(std::string(flat.name)).second);
        CHECK(actionNamed(flat.name) == action);
    }
}

TEST_CASE("a name is found in any case, and only a whole one")
{
    CHECK(actionNamed("jump") == Action::Jump);
    CHECK(actionNamed("QUICKSAVE") == Action::QuickSave);
    CHECK_FALSE(actionNamed("Quick").has_value());
    CHECK_FALSE(actionNamed("").has_value());
}

TEST_CASE("what only one game has can be used only there")
{
    CHECK(infoOf(Action::Teleport, Game::VR).canBlock);
    CHECK_FALSE(infoOf(Action::Teleport, Game::Flat).canBlock);
    CHECK(infoOf(Action::PointOfView, Game::Flat).start == Start::Once);
    CHECK(infoOf(Action::PointOfView, Game::VR).start == Start::None);
}
