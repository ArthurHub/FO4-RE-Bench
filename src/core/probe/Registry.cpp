// Plain std: see Registry.h.

#include "core/probe/Registry.h"

#include <algorithm>
#include <format>

namespace re_bench::probe
{
    Registry& Registry::get()
    {
        static Registry registry;
        return registry;
    }

    /**
     * Adds a probe. One without a slice, name or step function, or a second with the same slice and name, is refused
     * and recorded in errors(), as this runs at DLL load where nothing can catch a throw.
     */
    bool Registry::add(Probe probe)
    {
        if (probe.slice.empty() || probe.name.empty() || !probe.run) {
            _errors.push_back(std::format("probe '{}' refused: a probe needs a slice, a name and a step function", probe.id()));
            return false;
        }
        if (std::ranges::any_of(_probes, [&](const Probe& other) {
                return other.id() == probe.id();
            })) {
            _errors.push_back(std::format("probe '{}' refused: registered twice", probe.id()));
            return false;
        }
        _probes.push_back(std::move(probe));
        return true;
    }

    Registrar::Registrar(std::string slice, std::string name, Safety safety, Options options, StepFunction run)
    {
        Registry::get().add({ std::move(slice), std::move(name), safety, std::move(options), std::move(run) });
    }

    /**
     * Whether the probe's atLoad runs this session, by the config's list: an empty list takes every probe that isn't
     * opt-in; a list takes exactly the IDs named, and "*" in it every probe that isn't opt-in.
     */
    bool wantsAtLoad(const Probe& probe, const std::vector<std::string>& listed)
    {
        if (!probe.options.atLoad) {
            return false;
        }
        if (listed.empty()) {
            return !probe.options.atLoadOptIn;
        }
        const auto id = probe.id();
        return std::ranges::any_of(listed, [&](const std::string& entry) {
            return entry == id || (entry == "*" && !probe.options.atLoadOptIn);
        });
    }

    /**
     * Calls the atLoad of each probe wantsAtLoad takes, once, in registration order, at plugin load. A throw is caught
     * and answered as "<id>: <what>", and the next probe's still runs: nothing may end the game while it loads.
     */
    std::vector<std::string> runAtLoad(const std::vector<Probe>& probes, const std::vector<std::string>& listed)
    {
        std::vector<std::string> errors;
        for (const auto& probe : probes) {
            if (!wantsAtLoad(probe, listed)) {
                continue;
            }
            try {
                probe.options.atLoad();
            } catch (const std::exception& ex) {
                errors.push_back(probe.id() + ": " + ex.what());
            }
        }
        return errors;
    }

    /**
     * The probes a run takes: those of the slice and name given (empty is any), up to the safety class given, Safe ones
     * first. A probe declared byName or setUp only when the name is given. A Crashy probe runs alone, so upTo Crashy needs both the
     * slice and the name, naming one probe.
     */
    std::expected<std::vector<const Probe*>, std::string> select(const std::vector<Probe>& probes, std::string_view slice, std::string_view name, const Safety upTo)
    {
        if (upTo == Safety::Crashy && (slice.empty() || name.empty())) {
            return std::unexpected("a crashy probe runs alone: name its slice and its name");
        }
        // a name ending in '*' takes every probe whose name starts with the rest, but not the byName and setUp ones
        const bool prefix = name.ends_with('*');
        const auto stem = prefix ? name.substr(0, name.size() - 1) : name;
        if (upTo == Safety::Crashy && prefix) {
            return std::unexpected("a crashy probe runs alone: name its slice and its name");
        }
        std::vector<const Probe*> selected;
        for (const auto& probe : probes) {
            const bool named = name.empty() || prefix ? !probe.options.byName && !probe.options.setUp && probe.name.starts_with(stem) : probe.name == name;
            if ((slice.empty() || probe.slice == slice) && named && probe.safety <= upTo) {
                selected.push_back(&probe);
            }
        }
        if (selected.empty()) {
            return std::unexpected(std::format("no probe matches slice '{}', name '{}' up to {}", slice, name, toString(upTo)));
        }
        std::ranges::stable_sort(selected, {}, [](const Probe* probe) {
            return probe->safety;
        });
        return selected;
    }
}
