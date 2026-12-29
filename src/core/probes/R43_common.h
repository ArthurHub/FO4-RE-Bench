#pragma once

// What the R43 probes share: the R41 and R42 probes' helpers.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESForms.h"

#include "core/probes/R41_common.h"
#include "core/probes/R42_common.h"

namespace re_bench::probe::r43
{
    using namespace r41;
    using r38::Blank;
    using r38::OwnVtable;
    using r42::offset;
    using r42::together;

    /**
     * The tally of R38, which takes a plain text for what is wrong too.
     */
    class Checks : public Tally
    {
    public:
        using Tally::check;

        void check(const std::string_view a_binding, const bool a_holds, const char* a_wrong)
        {
            check(a_binding, a_holds, [&] {
                return std::string(a_wrong);
            });
        }

        /**
         * Bindings that can't be judged here, and why: neither right nor wrong.
         */
        void leave(const std::initializer_list<std::string_view> a_bindings, const std::string_view a_why)
        {
            for (const auto binding : a_bindings) {
                _left.emplace_back(binding, a_why);
            }
        }

        /**
         * The result of what was judged, with what was left and why.
         */
        Step result(Context& a_ctx) const
        {
            std::string left;
            for (const auto& [binding, why] : _left) {
                a_ctx.note(binding, "0 ok, not judged: " + why);
                left += "; not judged: " + binding + " (" + why + ")";
            }
            auto step = Tally::result(a_ctx);
            step.message += left;
            return step;
        }

    private:
        std::vector<std::pair<std::string, std::string>> _left;
    };

    /**
     * The first form of a type in the game's data that fits, null for none.
     */
    template <class T, class Fits>
    T* findForm(Fits a_fits)
    {
        for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<T>()) {
            if (form && a_fits(*form)) {
                return form;
            }
        }
        return nullptr;
    }

    /**
     * Whether all numbers of two lists are the same, within a share of their size.
     */
    template <class One, class Other>
    bool sameNumbers(const One& a_one, const Other& a_other)
    {
        return std::ranges::equal(a_one, a_other, [](const float a_a, const float a_b) {
            return isNear(a_a, a_b, 1e-4F * (std::max)({ 1.0F, std::abs(a_a), std::abs(a_b) }));
        });
    }

    /**
     * A list of numbers as text.
     */
    template <class List>
    std::string numbers(const List& a_list)
    {
        std::string all;
        for (const float one : a_list) {
            all += std::format("{}{:.4g}", all.empty() ? "" : ", ", one);
        }
        return all;
    }
}
