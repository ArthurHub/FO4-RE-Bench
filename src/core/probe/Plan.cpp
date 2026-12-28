// Plain std: see Plan.h.

#include "core/probe/Plan.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <utility>

#include "core/probe/Registry.h"

namespace re_bench::probe
{
    namespace
    {
        std::string_view trimmed(std::string_view text)
        {
            constexpr std::string_view SPACE = " \t\r";
            const auto first = text.find_first_not_of(SPACE);
            return first == std::string_view::npos ? std::string_view{} : text.substr(first, text.find_last_not_of(SPACE) - first + 1);
        }

        /**
         * Whether an entry names one probe and not a group.
         */
        bool isOneProbe(const std::string_view entry)
        {
            return !entry.starts_with('@') && !entry.ends_with('*');
        }

        /**
         * The probes an entry stands for, none when this build has no such probe: `slice/name`, or of the probes a full run
         * takes those of `*` (all), `slice/*`, `slice/start*` and `@need`. A group has its Safe ones first, as select() gives
         * them. Fails for an entry of another form and for a Crashy probe, which never runs with others.
         */
        std::expected<std::vector<const Probe*>, std::string> probesOf(const std::string_view entry, const std::vector<Probe>& probes)
        {
            const auto slash = entry.find('/');
            const bool isNeed = entry.size() > 1 && entry.starts_with('@');
            const bool hasBoth = slash != std::string_view::npos && slash > 0 && slash + 1 < entry.size();
            if ((entry != "*" && !isNeed && !hasBoth) || entry.substr(0, entry.size() - 1).contains('*')) {
                return std::unexpected(std::format("'{}' is none of slice/name, slice/start*, @need and *", entry));
            }
            const auto slice = hasBoth && !isNeed ? entry.substr(0, slash) : std::string_view{};
            const auto name = hasBoth && !isNeed ? entry.substr(slash + 1) : std::string_view{};
            auto selected = select(probes, slice, name, Safety::Mutating).value_or(std::vector<const Probe*>{});
            if (isNeed) {
                std::erase_if(selected, [&](const Probe* probe) {
                    return !std::ranges::contains(probe->options.needs, entry.substr(1));
                });
            }
            if (selected.empty() && isOneProbe(entry) && std::ranges::contains(probes, entry, &Probe::id)) {
                return std::unexpected(std::format("{} is crashy: it runs alone, never in a plan", entry));
            }
            return selected;
        }

        struct Section
        {
            std::string name;
            std::vector<std::string_view> entries;
            std::vector<std::string_view> leftOut;
        };

        /**
         * Splits the text into its sections. A section's name is unique, as `from` and a failed set-up step go by it.
         */
        std::expected<std::vector<Section>, std::string> sectionsOf(std::string_view text)
        {
            std::vector<Section> sections{ {} };
            while (!text.empty()) {
                const auto end = text.find('\n');
                auto line = text.substr(0, end);
                text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
                line = line.substr(0, line.find('#'));
                while (!line.empty()) {
                    const auto comma = line.find(',');
                    const auto entry = trimmed(line.substr(0, comma));
                    line.remove_prefix(comma == std::string_view::npos ? line.size() : comma + 1);
                    if (entry.empty()) {
                        continue;
                    }
                    if (entry.starts_with('[') && entry.ends_with(']')) {
                        const auto name = trimmed(entry.substr(1, entry.size() - 2));
                        if (name.empty() || std::ranges::contains(sections, name, &Section::name)) {
                            return std::unexpected(std::format("the section '{}' has no name of its own", entry));
                        }
                        sections.push_back({ .name = std::string(name) });
                    } else if (entry.starts_with('!')) {
                        sections.back().leftOut.push_back(trimmed(entry.substr(1)));
                    } else {
                        sections.back().entries.push_back(entry);
                    }
                }
            }
            return sections;
        }
    }

    /**
     * Reads a plan: one entry a line or between commas, run in that order; `#` starts a comment, `[name]` a section. An
     * entry is a probe or a group (probesOf). A group leaves out what its section has already and what a line with `!`
     * names there; a probe named by itself runs each time it is named. An entry this build has no probe for goes to
     * `missing`, so both games share a plan. Fails for an entry of another form or a Crashy probe, before anything runs.
     */
    std::expected<Plan, std::string> readPlan(const std::string_view text, const std::vector<Probe>& probes)
    {
        const auto sections = sectionsOf(text);
        if (!sections) {
            return std::unexpected(sections.error());
        }
        Plan plan;
        for (const auto& section : *sections) {
            std::vector<const Probe*> taken;
            for (const auto entry : section.leftOut) {
                const auto found = probesOf(entry, probes);
                if (!found) {
                    return std::unexpected(found.error());
                }
                if (found->empty()) {
                    plan.missing.emplace_back(entry);
                }
                taken.append_range(*found);
            }
            for (const auto entry : section.entries) {
                const auto found = probesOf(entry, probes);
                if (!found) {
                    return std::unexpected(found.error());
                }
                if (found->empty()) {
                    plan.missing.emplace_back(entry);
                }
                for (const auto* probe : *found) {
                    if (isOneProbe(entry) || !std::ranges::contains(taken, probe)) {
                        plan.steps.push_back({ .probe = probe, .section = section.name });
                        taken.push_back(probe);
                    }
                }
            }
        }
        if (plan.steps.empty()) {
            return std::unexpected("the plan names no probe of this build");
        }
        return plan;
    }

    /**
     * What is left of a plan after a stop: `from` starts at that section; `after` drops the steps up to the first of that
     * probe (`slice/name`, the one a crash ended in) but the set-up steps of its section, as a new session has nothing set
     * up. Empty for neither.
     */
    std::expected<Plan, std::string> resumePlan(Plan plan, const std::string_view from, const std::string_view after)
    {
        auto& steps = plan.steps;
        if (!from.empty()) {
            const auto start = std::ranges::find(steps, from, &PlanStep::section);
            if (start == steps.end()) {
                return std::unexpected(std::format("the plan has no section '{}'", from));
            }
            steps.erase(steps.begin(), start);
        }
        if (!after.empty()) {
            const auto last = std::ranges::find(steps, after, [](const PlanStep& step) {
                return step.probe->id();
            });
            if (last == steps.end()) {
                return std::unexpected(std::format("the plan has no probe '{}' there", after));
            }
            std::vector<PlanStep> left;
            std::copy_if(steps.begin(), last, std::back_inserter(left), [&](const PlanStep& step) {
                return step.section == last->section && step.probe->options.setUp;
            });
            left.insert(left.end(), last + 1, steps.end());
            steps = std::move(left);
        }
        const bool isShorter = !from.empty() || !after.empty();
        if (isShorter && std::ranges::all_of(steps, [](const PlanStep& step) {
                return step.probe->options.setUp;
            })) {
            return std::unexpected("nothing is left of the plan");
        }
        return plan;
    }
}
