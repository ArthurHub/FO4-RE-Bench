#pragma once

// What the R25 and R26 probes share: a list of checks that all run before the probe says which failed, and a sink that keeps
// what it hears.

#include <atomic>
#include <cmath>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/probe/Probe.h"

namespace re_bench::probe::r26_common
{
    inline bool isNear(const float a_left, const float a_right, const float a_within)
    {
        return std::abs(a_left - a_right) <= a_within;
    }

    /**
     * The one fly state besides 0 that isn't in the air. A walker can't be given another: when its movement is motion-driven,
     * MovementControllerAI::ActivateSet finds no flying set and its message ends the game.
     */
    inline constexpr std::uint32_t LANDED = 5;

    /**
     * True on the thread that calls a watched binding for a probe, on an object only the probe knows how to read: the
     * watches neither judge nor count such a call as the engine's.
     */
    inline thread_local bool isOwnCall = false;

    /**
     * The keyword of the player's stimpak rule, lent to an actor's base: only a target with it can be healed by one.
     * Taken back when destroyed, unless the base had it.
     */
    class LentStimpakKeyword
    {
    public:
        explicit LentStimpakKeyword(RE::TESNPC& a_npc)
            : _npc(a_npc)
        {
            _keyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(0xAD52A); // playerCanStimpak
            _isLent = _keyword && !_npc.HasKeyword(_keyword);
            if (_isLent) {
                _npc.AddKeyword(_keyword);
            }
        }

        LentStimpakKeyword(const LentStimpakKeyword&) = delete;
        LentStimpakKeyword& operator=(const LentStimpakKeyword&) = delete;

        ~LentStimpakKeyword()
        {
            if (_isLent) {
                _npc.RemoveKeyword(_keyword);
            }
        }

        [[nodiscard]] bool isThere() const
        {
            return _keyword != nullptr;
        }

        [[nodiscard]] bool isLent() const
        {
            return _isLent;
        }

    private:
        RE::TESNPC& _npc;
        RE::BGSKeyword* _keyword = nullptr;
        bool _isLent = false;
    };

    /**
     * The checks of a probe that covers many bindings: each is noted under its binding's name with what was seen, and the
     * probe fails with every one that didn't hold, not only the first.
     */
    class Checks
    {
    public:
        void that(const bool a_holds, const std::string_view a_binding, const std::string_view a_seen)
        {
            _notes.emplace_back(std::string(a_binding), std::string(a_holds ? "ok: " : "WRONG: ") + std::string(a_seen));
            if (!a_holds) {
                _wrong += (_wrong.empty() ? "" : "; ") + std::string(a_binding) + ": " + std::string(a_seen);
            } else {
                ++_held;
            }
        }

        void note(const std::string_view a_name, const std::string_view a_text)
        {
            _notes.emplace_back(std::string(a_name), std::string(a_text));
        }

        void report(Context& ctx)
        {
            for (auto& [name, text] : _notes) {
                ctx.note(std::move(name), std::move(text));
            }
            _notes.clear();
        }

        [[nodiscard]] Step result() const
        {
            return _wrong.empty() ? Step::pass(std::to_string(_held) + " checks") : Step::fail(_wrong);
        }

    private:
        std::vector<std::pair<std::string, std::string>> _notes;
        std::string _wrong;
        int _held = 0;
    };

    /**
     * Listens to a_source's events while it lives and keeps each one; the engine may send them from any thread.
     */
    template <class Event>
    class Heard final : public RE::BSTEventSink<Event>
    {
    public:
        explicit Heard(RE::BSTEventSource<Event>* a_source)
            : _source(a_source)
        {
            if (_source) {
                _source->RegisterSink(this);
            }
        }

        Heard(const Heard&) = delete;
        Heard& operator=(const Heard&) = delete;

        ~Heard() override
        {
            if (_source) {
                _source->UnregisterSink(this);
            }
        }

        RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
        {
            const std::scoped_lock lock(_lock);
            _events.push_back(a_event);
            return RE::BSEventNotifyControl::kContinue;
        }

        [[nodiscard]] std::vector<Event> events() const
        {
            const std::scoped_lock lock(_lock);
            return _events;
        }

    private:
        RE::BSTEventSource<Event>* _source;
        mutable std::mutex _lock;
        std::vector<Event> _events;
    };

    /**
     * A sink of the probe's that counts the events a_isOurs knows, asked while each is sent. Unregisters when destroyed.
     */
    template <class Event>
    class Listener final : public RE::BSTEventSink<Event>
    {
    public:
        Listener(RE::BSTEventSource<Event>* a_source, std::function<bool(const Event&)> a_isOurs)
            : _source(a_source),
              _isOurs(std::move(a_isOurs))
        {
            _source->RegisterSink(this);
        }

        Listener(const Listener&) = delete;
        Listener& operator=(const Listener&) = delete;

        ~Listener() override
        {
            _source->UnregisterSink(this);
        }

        RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
        {
            if (_isOurs(a_event)) {
                ++_seen;
            }
            return RE::BSEventNotifyControl::kContinue;
        }

        [[nodiscard]] std::uint32_t seen() const
        {
            return _seen.load();
        }

    private:
        RE::BSTEventSource<Event>* _source;
        std::function<bool(const Event&)> _isOurs;
        std::atomic<std::uint32_t> _seen{ 0 };
    };
}
