#pragma once

// Plain std: a plan, the ordered list of set-up steps and probes that one run takes.

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "core/probe/Probe.h"

namespace re_bench::probe
{
    /**
     * One step of a plan: a probe, or a probe that sets the scene up (Options::setUp), and the section it stands in.
     */
    struct PlanStep
    {
        const Probe* probe = nullptr;
        std::string section;
    };

    /**
     * A plan as read: its steps in order, and the lines that name nothing this build has, as a probe of the other game.
     */
    struct Plan
    {
        std::vector<PlanStep> steps;
        std::vector<std::string> missing;
    };

    std::expected<Plan, std::string> readPlan(std::string_view text, const std::vector<Probe>& probes);
    std::expected<Plan, std::string> resumePlan(Plan plan, std::string_view from, std::string_view after);
}
