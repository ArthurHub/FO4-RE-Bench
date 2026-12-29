#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// Plain std: what the calls of one watched function did, held against something the function didn't make. Any thread.
namespace re_bench::probe
{
    /**
     * What has to be seen before a function counts as judged: a call that changed what is compared, both answers of a question, or a
     * check alone, for a function whose every call can tell a wrong one apart.
     */
    enum class Needs : std::uint8_t
    {
        Check,
        Change,
        BothAnswers,
    };

    enum class EffectState : std::uint8_t
    {
        NotSeen,
        NotJudged,
        Judged,
        Wrong,
    };

    /**
     * The checks of one binding. A call that left everything as it was holds, but doesn't count as a change: a function that does nothing
     * can't be judged by calls that had nothing to do.
     */
    class EffectTally
    {
    public:
        // the calls after which a binding with all it needs isn't looked at any more
        static constexpr std::uint32_t ENOUGH = 400;

        explicit EffectTally(const Needs a_needs)
            : _needs(a_needs)
        {}

        /**
         * One check. a_seen is asked for only when it doesn't hold.
         */
        void check(const bool a_holds, const std::function<std::string()>& a_seen)
        {
            const std::scoped_lock lock(_lock);
            count(a_holds, a_seen);
        }

        void check(const bool a_holds, const std::string_view a_seen)
        {
            check(a_holds, [&] {
                return std::string(a_seen);
            });
        }

        /**
         * A value the call had to turn from a_before into a_wanted. It counts as a change when the two differ.
         */
        template <class T>
        void became(const std::string_view a_what, const T& a_before, const T& a_after, const T& a_wanted)
        {
            const std::scoped_lock lock(_lock);
            const bool holds = same(a_after, a_wanted);
            count(holds, [&] {
                if constexpr (std::formattable<T, char>) {
                    return std::format("{} went from {} to {}, not to {}", a_what, a_before, a_after, a_wanted);
                } else {
                    return std::format("{} isn't what it has to be", a_what);
                }
            });
            if (holds && !same(a_before, a_wanted)) {
                ++_changes;
            }
        }

        /**
         * One answer of a yes-or-no question and what it has to be.
         */
        void answered(const bool a_answer, const bool a_wanted, const std::string_view a_about = "")
        {
            const std::scoped_lock lock(_lock);
            ++(a_wanted ? _yes : _no);
            count(a_answer == a_wanted, [&] {
                return std::format("answers {}, not {} {}", a_answer, a_wanted, a_about);
            });
        }

        /**
         * A change that a check() before it has judged.
         */
        void changed()
        {
            const std::scoped_lock lock(_lock);
            ++_changes;
        }

        [[nodiscard]] bool wantsMore() const
        {
            const std::scoped_lock lock(_lock);
            return _checks < ENOUGH || !hasAll();
        }

        [[nodiscard]] EffectState state() const
        {
            const std::scoped_lock lock(_lock);
            return _wrong > 0 ? EffectState::Wrong : _checks == 0 ? EffectState::NotSeen : hasAll() ? EffectState::Judged : EffectState::NotJudged;
        }

        /**
         * The binding's note. RoundClose credits none that starts with "0".
         */
        [[nodiscard]] std::string text() const
        {
            const auto now = state();
            const std::scoped_lock lock(_lock);
            switch (now) {
            case EffectState::Wrong:
                return std::format("WRONG {} of {}, first: {}", _wrong, _checks, _first);
            case EffectState::NotSeen:
                return "0 calls to judge";
            case EffectState::NotJudged:
                return _needs == Needs::BothAnswers ? std::format("0 ok, not judged: {} checks with {} yes and {} no", _checks, _yes, _no)
                                                    : std::format("0 ok, not judged: none of {} checks saw a change", _checks);
            default:
                return _needs == Needs::BothAnswers ? std::format("{} ok ({} yes, {} no)", _checks, _yes, _no)
                       : _needs == Needs::Change    ? std::format("{} ok, {} changes", _checks, _changes)
                                                    : std::format("{} ok", _checks);
            }
        }

    private:
        template <class T>
        static bool same(const T& a_one, const T& a_other)
        {
            if constexpr (std::floating_point<T>) {
                return std::abs(a_one - a_other) <= T(1e-4) * (std::max)({ T(1), std::abs(a_one), std::abs(a_other) });
            } else {
                return a_one == a_other;
            }
        }

        [[nodiscard]] bool hasAll() const
        {
            return _checks > 0 && (_needs == Needs::Check || (_needs == Needs::Change ? _changes > 0 : _yes > 0 && _no > 0));
        }

        template <class Seen>
        void count(const bool a_holds, const Seen& a_seen)
        {
            ++_checks;
            if (!a_holds && _wrong++ == 0) {
                _first = a_seen();
            }
        }

        const Needs _needs;
        mutable std::mutex _lock;
        std::uint32_t _checks = 0;
        std::uint32_t _wrong = 0;
        std::uint32_t _changes = 0;
        std::uint32_t _yes = 0;
        std::uint32_t _no = 0;
        std::string _first;
    };

    /**
     * What a thread's unfinished calls left at their start, until they return: calls nest, and a function can call itself. One for each
     * thread. An owner's entries come back last first; what lies above, from a call that never returned, is dropped.
     */
    template <class Kept>
    class OpenCalls
    {
    public:
        void push(const void* a_owner, Kept a_kept)
        {
            _open.emplace_back(a_owner, std::move(a_kept));
        }

        std::optional<Kept> pop(const void* a_owner)
        {
            const auto found = std::find_if(_open.rbegin(), _open.rend(), [&](const auto& a_entry) {
                return a_entry.first == a_owner;
            });
            if (found == _open.rend()) {
                return std::nullopt;
            }
            auto kept = std::move(found->second);
            _open.erase(std::next(found).base(), _open.end());
            return kept;
        }

        [[nodiscard]] std::size_t size() const
        {
            return _open.size();
        }

    private:
        std::vector<std::pair<const void*, Kept>> _open;
    };
}
