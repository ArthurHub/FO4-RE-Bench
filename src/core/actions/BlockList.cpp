#include "core/actions/BlockList.h"

namespace
{
    std::uint64_t bitOf(const re_bench::actions::Action action)
    {
        return std::uint64_t{ 1 } << static_cast<std::uint32_t>(action);
    }
}

namespace re_bench::actions
{
    /**
     * Blocks an action for an owner. True when nobody blocked it before.
     */
    bool BlockList::block(const std::string_view owner, const Action action)
    {
        const bool wasBlocked = isBlocked(action);
        const auto found = _owners.find(owner);
        (found != _owners.end() ? found->second : _owners[std::string(owner)]) |= bitOf(action);
        publish();
        return !wasBlocked;
    }

    /**
     * Takes an owner's block of an action away. True when the action is blocked no more; another owner's block stays.
     */
    bool BlockList::allow(const std::string_view owner, const Action action)
    {
        const auto found = _owners.find(owner);
        if (found == _owners.end() || (found->second & bitOf(action)) == 0) {
            return false;
        }
        found->second &= ~bitOf(action);
        if (found->second == 0) {
            _owners.erase(found);
        }
        publish();
        return !isBlocked(action);
    }

    void BlockList::allowAll(const std::string_view owner)
    {
        if (const auto found = _owners.find(owner); found != _owners.end()) {
            _owners.erase(found);
            publish();
        }
    }

    bool BlockList::isBlocked(const Action action) const
    {
        return (_blocked.load(std::memory_order_acquire) & bitOf(action)) != 0;
    }

    std::vector<std::string> BlockList::ownersOf(const Action action) const
    {
        std::vector<std::string> owners;
        for (const auto& [owner, actions] : _owners) {
            if ((actions & bitOf(action)) != 0) {
                owners.push_back(owner);
            }
        }
        return owners;
    }

    void BlockList::publish()
    {
        std::uint64_t all = 0;
        for (const auto& actions : _owners) {
            all |= actions.second;
        }
        _blocked.store(all, std::memory_order_release);
    }
}
