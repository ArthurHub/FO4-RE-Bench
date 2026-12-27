#pragma once

// What the R32 probes share: they compare members that got their names in round 32 with what the engine answers for the
// same objects, over as many objects as the session has.

#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r32_common
{
    using d_common::className;

    /**
     * Counts the comparisons of each member and keeps the first that doesn't hold. A member no object had is noted by its
     * absence only: the probe passes on what it saw, and skips when it saw nothing.
     */
    class Tally
    {
    public:
        void that(const bool a_holds, const std::string_view a_member, const std::function<std::string()>& a_seen = {})
        {
            auto& entry = _entries[std::string(a_member)];
            ++entry.seen;
            if (!a_holds && entry.wrong++ == 0 && a_seen) {
                entry.first = a_seen();
            }
        }

        /**
         * That a_object's class is one of a_names by RTTI; null holds where a_mayBeNull.
         */
        void isA(const void* a_object, const std::initializer_list<std::string_view> a_names, const std::string_view a_member, const bool a_mayBeNull = true)
        {
            if (!a_object) {
                if (!a_mayBeNull) {
                    that(false, a_member, [] {
                        return std::string("null");
                    });
                }
                return;
            }
            const auto name = className(a_object);
            const bool holds = std::ranges::any_of(a_names, [&](const auto a_name) {
                return name.contains(a_name);
            });
            that(holds, a_member, [&] {
                return "a " + name;
            });
        }

        /**
         * That a flag's byte is 0 or 1.
         */
        void isFlag(const bool& a_flag, const std::string_view a_member)
        {
            const auto byte = *reinterpret_cast<const std::uint8_t*>(&a_flag);
            that(byte <= 1, a_member, [&] {
                return std::format("byte {:#x}", byte);
            });
        }

        Step result(Context& ctx) const
        {
            std::string wrong;
            std::uint32_t members = 0;
            std::uint32_t comparisons = 0;
            for (const auto& [member, entry] : _entries) {
                ctx.note(member, entry.wrong ? std::format("WRONG {} of {}, first: {}", entry.wrong, entry.seen, entry.first) : std::format("{} ok", entry.seen));
                comparisons += entry.seen;
                ++members;
                if (entry.wrong) {
                    wrong += (wrong.empty() ? "" : "; ") + member + ": " + entry.first;
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return members ? Step::pass(std::format("{} members, {} comparisons", members, comparisons)) : Step::skip("the session has no object of these classes");
        }

    private:
        struct Entry
        {
            std::uint32_t seen = 0;
            std::uint32_t wrong = 0;
            std::string first;
        };

        std::map<std::string, Entry> _entries;
    };

    /**
     * Calls a_visit for each of the game's forms of class T, under the form map's read lock: a_visit must not make or
     * delete a form.
     */
    template <class T, class F>
    void forEachForm(F&& a_visit)
    {
        const auto& [forms, lock] = RE::TESForm::GetAllForms();
        const RE::BSAutoReadLock guard(lock.get());
        if (!forms) {
            return;
        }
        for (const auto& [id, form] : *forms) {
            if (auto* wanted = form ? form->template As<T>() : nullptr) {
                a_visit(*wanted);
            }
        }
    }

    /**
     * The actors in high process, the player first.
     */
    inline std::vector<RE::NiPointer<RE::Actor>> highActors()
    {
        std::vector<RE::NiPointer<RE::Actor>> actors{ RE::NiPointer<RE::Actor>(RE::PlayerCharacter::GetSingleton()) };
        if (auto* lists = RE::ProcessLists::GetSingleton()) {
            for (const auto& handle : lists->highActorHandles) {
                if (auto actor = handle.get(); actor && actor->currentProcess) {
                    actors.push_back(std::move(actor));
                }
            }
        }
        return actors;
    }
}
