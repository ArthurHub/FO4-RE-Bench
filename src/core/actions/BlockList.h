#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/actions/ActionTable.h"

// Plain std: which actions are blocked, and by whom.
namespace re_bench::actions
{
    /**
     * The blocked actions. Every block has an owner, and an action is blocked while one owner blocks it, so two of them never undo
     * each other's. Blocks are changed on the game thread; isBlocked is for any thread, as the game's menus take their input on another.
     */
    class BlockList
    {
    public:
        bool block(std::string_view owner, Action action);
        bool allow(std::string_view owner, Action action);
        void allowAll(std::string_view owner);

        [[nodiscard]] bool isBlocked(Action action) const;
        [[nodiscard]] std::vector<std::string> ownersOf(Action action) const;

    private:
        void publish();

        std::map<std::string, std::uint64_t, std::less<>> _owners;
        std::atomic<std::uint64_t> _blocked{ 0 };
    };
}
