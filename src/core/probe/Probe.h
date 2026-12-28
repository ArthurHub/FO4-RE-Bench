#pragma once

// Plain std: the probe model, with no game, PCH, F4SE or CommonLibF4, so it is unit tested by itself.

#include <any>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace re_bench::probe
{
    /**
     * How much a probe can break: Safe reads only; Mutating changes game state, destructive calls included, on what the
     * probe made itself; Crashy may crash if the binding is wrong, so it runs alone and only when named.
     */
    enum class Safety : std::uint8_t
    {
        Safe,
        Mutating,
        Crashy,
    };

    /**
     * What a probe does: reads fields, calls a ported function, counts a hook, counts an event, or reads a
     * live object field by field.
     */
    enum class Kind : std::uint8_t
    {
        Read,
        Call,
        Hook,
        Event,
        Layout,
        // records while the game starts or loads its data (Options::atLoad), judged in a later run
        Load,
    };

    std::string_view toString(Safety safety);
    std::string_view toString(Kind kind);
    bool parseSafety(std::string_view text, Safety& safety);

    /**
     * What one step of a probe answers: go on with the next step on the next frame, or end with a pass, a failure, or a
     * skip (the probe ran but found nothing it can judge in this session, such as a binding the engine never reached).
     */
    struct Step
    {
        enum class Outcome : std::uint8_t
        {
            Next,
            Pass,
            Fail,
            Skip,
        };

        Outcome outcome = Outcome::Next;
        std::string message;

        static Step next()
        {
            return { Outcome::Next, {} };
        }

        static Step pass(std::string message = {})
        {
            return { Outcome::Pass, std::move(message) };
        }

        static Step fail(std::string message)
        {
            return { Outcome::Fail, std::move(message) };
        }

        static Step skip(std::string message)
        {
            return { Outcome::Skip, std::move(message) };
        }
    };

    /**
     * One probe's run: which step it is at, the facts it reports, its state across steps, and what it made, which is
     * all it may destroy.
     */
    class Context
    {
    public:
        Context(std::uint32_t runId, std::string slice, std::string name)
            : _runId(runId),
              _slice(std::move(slice)),
              _name(std::move(name))
        {}

        // the step this call runs, from 0; it moves on each time a step answers Step::next()
        [[nodiscard]] std::uint32_t step() const
        {
            return _step;
        }

        // the frames since the probe's first step, 0 in that step
        [[nodiscard]] std::uint32_t frame() const
        {
            return _frame;
        }

        void note(std::string key, std::string value);

        [[nodiscard]] const std::vector<std::pair<std::string, std::string>>& notes() const
        {
            return _notes;
        }

        /**
         * The probe's own state across its steps, made by T's default constructor on the first call. Every call of a
         * probe names the same T.
         */
        template <class T>
        T& state()
        {
            if (!_state.has_value()) {
                _state.emplace<T>();
            }
            return std::any_cast<T&>(_state);
        }

        std::string makeSaveName();
        void ownRef(std::uint32_t formId);
        [[nodiscard]] bool ownsSave(std::string_view name) const;
        [[nodiscard]] bool ownsRef(std::uint32_t formId) const;
        void destroySave(std::string_view name, const std::function<void()>& destroy) const;
        void destroyRef(std::uint32_t formId, const std::function<void()>& destroy) const;

    private:
        friend class Runner;

        std::uint32_t _runId;
        std::string _slice;
        std::string _name;
        std::uint32_t _step = 0;
        std::uint32_t _frame = 0;
        std::vector<std::pair<std::string, std::string>> _notes;
        std::any _state;
        std::set<std::string> _ownedSaves;
        std::set<std::uint32_t> _ownedRefs;
    };

    using StepFunction = std::function<Step(Context&)>;

    /**
     * What a probe declares beside its slice, name and safety.
     */
    struct Options
    {
        Kind kind = Kind::Read;
        // what must hold before the first step ("world"); a need that doesn't hold skips the probe
        std::vector<std::string> needs;
        // the frames the probe may take, past which it fails with a timeout
        std::uint32_t frameBudget = 300;
        // left out of a run that doesn't name it: for a probe that leaves the cell or loads a save
        bool byName = false;
        // a step of a plan that sets the scene up (a place, an item, a menu) and proves nothing: only a plan or its own name
        // runs it, results/ doesn't keep it, and when it doesn't pass, the rest of its section is skipped
        bool setUp = false;
        // one line on what it proves, for the list action
        std::string description;
        // run once at plugin load, before the game's data loads: writes the probe's recording hooks (Kind::Load)
        std::function<void()> atLoad;
        // atLoad runs only in a session whose config lists the probe (aLoadTimeProbes): heavy or crashy load-time work
        bool atLoadOptIn = false;
    };

    /**
     * A registered probe: its slice (the ledger's, "s3-audio"), its name in the slice, and the function each of its
     * steps calls, one step a frame on the game thread.
     */
    struct Probe
    {
        std::string slice;
        std::string name;
        Safety safety = Safety::Safe;
        Options options;
        StepFunction run;

        [[nodiscard]] std::string id() const
        {
            return slice + "/" + name;
        }
    };

    /**
     * Registers a probe at DLL load; REBENCH_PROBE makes one.
     */
    struct Registrar
    {
        Registrar(std::string slice, std::string name, Safety safety, Options options, StepFunction run);
    };
}

#define REBENCH_PROBE_CONCAT_INNER(a, b) a##b
#define REBENCH_PROBE_CONCAT(a, b) REBENCH_PROBE_CONCAT_INNER(a, b)

/**
 * Registers a probe: REBENCH_PROBE("slice", "name", Safety::Safe, { .needs = { "world" } }, [](probe::Context& ctx) {...});
 * The options and the step function come through __VA_ARGS__, so the commas inside their braces stay theirs.
 */
#define REBENCH_PROBE(slice, name, safety, ...)                                                \
    static const ::re_bench::probe::Registrar REBENCH_PROBE_CONCAT(rebenchProbe_, __COUNTER__) \
    {                                                                                          \
        slice, name, ::re_bench::probe::safety, __VA_ARGS__                                    \
    }
