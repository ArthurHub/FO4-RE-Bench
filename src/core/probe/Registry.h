#pragma once

// Plain std: the registered probes, and which of them a run takes.

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "core/probe/Probe.h"

namespace re_bench::probe
{
    /**
     * Every probe REBENCH_PROBE registered at DLL load, in registration order.
     */
    class Registry
    {
    public:
        static Registry& get();

        bool add(Probe probe);

        [[nodiscard]] const std::vector<Probe>& all() const
        {
            return _probes;
        }

        // the probes refused at registration and why, for the list action: a throw at DLL load would end the game
        [[nodiscard]] const std::vector<std::string>& errors() const
        {
            return _errors;
        }

    private:
        Registry() = default;

        std::vector<Probe> _probes;
        std::vector<std::string> _errors;
    };

    [[nodiscard]] bool wantsAtLoad(const Probe& probe, const std::vector<std::string>& listed);

    std::vector<std::string> runAtLoad(const std::vector<Probe>& probes, const std::vector<std::string>& listed = {});

    std::expected<std::vector<const Probe*>, std::string> select(const std::vector<Probe>& probes, std::string_view slice, std::string_view name, Safety upTo);
}
