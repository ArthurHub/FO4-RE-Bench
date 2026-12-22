// Plain std: see Probe.h.

#include "core/probe/Probe.h"

#include <format>
#include <stdexcept>

namespace re_bench::probe
{
    std::string_view toString(const Safety safety)
    {
        switch (safety) {
        case Safety::Safe:
            return "safe";
        case Safety::Mutating:
            return "mutating";
        case Safety::Crashy:
            return "crashy";
        }
        return "?";
    }

    std::string_view toString(const Kind kind)
    {
        switch (kind) {
        case Kind::Read:
            return "read";
        case Kind::Call:
            return "call";
        case Kind::Hook:
            return "hook";
        case Kind::Event:
            return "event";
        case Kind::Layout:
            return "layout";
        case Kind::Load:
            return "load";
        }
        return "?";
    }

    /**
     * Reads "safe", "mutating" or "crashy" into safety; false, and safety left alone, for any other text.
     */
    bool parseSafety(const std::string_view text, Safety& safety)
    {
        for (const auto candidate : { Safety::Safe, Safety::Mutating, Safety::Crashy }) {
            if (text == toString(candidate)) {
                safety = candidate;
                return true;
            }
        }
        return false;
    }

    /**
     * Adds a fact to the probe's result; a key noted again keeps its first place and takes the new value.
     */
    void Context::note(std::string key, std::string value)
    {
        for (auto& [existing, existingValue] : _notes) {
            if (existing == key) {
                existingValue = std::move(value);
                return;
            }
        }
        _notes.emplace_back(std::move(key), std::move(value));
    }

    /**
     * A new save name of the probe's own, "REBench-<run>-<slice>-<name>-<n>", which it may then destroy. A probe that
     * deletes a save writes this one first, so a run never touches a save someone played.
     */
    std::string Context::makeSaveName()
    {
        auto name = std::format("REBench-{}-{}-{}-{}", _runId, _slice, _name, _ownedSaves.size() + 1);
        _ownedSaves.insert(name);
        return name;
    }

    /**
     * Records a reference the probe spawned, by form ID, which it may then destroy.
     */
    void Context::ownRef(const std::uint32_t formId)
    {
        _ownedRefs.insert(formId);
    }

    bool Context::ownsSave(const std::string_view name) const
    {
        return _ownedSaves.contains(std::string(name));
    }

    bool Context::ownsRef(const std::uint32_t formId) const
    {
        return _ownedRefs.contains(formId);
    }

    /**
     * Runs destroy, the probe's deletion of a save, only when the probe made that save (makeSaveName); otherwise throws,
     * which fails the probe before anything is deleted.
     */
    void Context::destroySave(const std::string_view name, const std::function<void()>& destroy) const
    {
        if (!ownsSave(name)) {
            throw std::logic_error(std::format("refused to destroy save '{}': this probe did not make it", name));
        }
        destroy();
    }

    /**
     * Runs destroy, the probe's deletion or kill of a reference, only when the probe spawned it (ownRef); otherwise
     * throws, which fails the probe before anything is destroyed.
     */
    void Context::destroyRef(const std::uint32_t formId, const std::function<void()>& destroy) const
    {
        if (!ownsRef(formId)) {
            throw std::logic_error(std::format("refused to destroy reference {:08X}: this probe did not spawn it", formId));
        }
        destroy();
    }
}
