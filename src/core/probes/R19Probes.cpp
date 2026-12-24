// Round 19: the actor bindings Cheats and Tools FO4 asked for (kill, ghost, ownership, the essential and protected
// overrides), and none of it on anything but settlers and an item of the probe's own.

#include <array>
#include <limits>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>

#include "core/game/Placing.h"
#include "core/probe/Probe.h"

namespace re_bench::probe
{
    namespace
    {
        using EssentialFlag = RE::Actor::BOOL_FLAGS;
        using BaseFlag = RE::ACTOR_BASE_DATA::Flag;

        // WorkshopNPC, the game's settler
        constexpr std::uint32_t SETTLER = 0x20593;
        constexpr std::uint32_t PISTOL = 0x4822;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t FRAME_BUDGET = 2400;

        /**
         * What the game's own condition function answers for a_subject, by its name in the script function table; NaN
         * without one. a_parameter is its first parameter.
         */
        float askCondition(const std::string_view a_name, RE::TESObjectREFR* a_subject, void* a_parameter = nullptr)
        {
            for (const auto& function : RE::SCRIPT_FUNCTION::GetScriptFunctions()) {
                if (function.functionName && a_name == function.functionName && function.conditionFunction) {
                    RE::ConditionCheckParams params;
                    params.actionRef = a_subject;
                    float answer = std::numeric_limits<float>::quiet_NaN();
                    function.conditionFunction(params, a_parameter, nullptr, answer);
                    return answer;
                }
            }
            return std::numeric_limits<float>::quiet_NaN();
        }

        /**
         * Whether a condition function's answer is a_wanted. One the runtime lacks (NaN) is wrong too.
         */
        bool isAnswer(const float a_answer, const bool a_wanted)
        {
            return a_wanted ? a_answer > 0.5f : a_answer < 0.5f;
        }

        /**
         * What a probe placed: its references, deleted at its end.
         */
        struct Placed
        {
            std::vector<RE::ObjectRefHandle> handles;
            std::uint32_t waited = 0;

            [[nodiscard]] RE::NiPointer<RE::TESObjectREFR> get(const std::size_t a_index) const
            {
                return a_index < handles.size() && handles[a_index] ? handles[a_index].get() : RE::NiPointer<RE::TESObjectREFR>();
            }

            [[nodiscard]] RE::Actor* actor(const std::size_t a_index) const
            {
                const auto reference = get(a_index);
                return reference ? reference->As<RE::Actor>() : nullptr;
            }
        };

        /**
         * Places a_form in front of the player, a_side to the right. False when the game gave no reference.
         */
        bool place(Context& ctx, Placed& a_placed, const std::uint32_t a_form, const float a_side)
        {
            constexpr float DISTANCE = 300.0f;
            auto* base = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_form);
            if (!base) {
                return false;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * DISTANCE + std::cos(heading) * a_side;
            position.y += std::cos(heading) * DISTANCE - std::sin(heading) * a_side;
            a_placed.handles.push_back(game::placeInWorld(*base, position, heading + std::numbers::pi_v<float>));
            const auto reference = a_placed.get(a_placed.handles.size() - 1);
            if (!reference) {
                return false;
            }
            ctx.ownRef(reference->GetFormID());
            return true;
        }

        /**
         * Whether every settler placed has its AI and 3D: nothing while it waits, an error text, or an empty one.
         */
        std::optional<std::string> areReady(Placed& a_placed)
        {
            const bool ready = std::ranges::all_of(a_placed.handles, [](const RE::ObjectRefHandle& a_handle) {
                const auto reference = a_handle.get();
                const auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
                return reference && reference->Get3D() && (!actor || (actor->currentProcess && actor->currentProcess->high && actor->currentProcess->middleHigh));
            });
            if (ready) {
                return "";
            }
            return ++a_placed.waited > PLACING_FRAMES ? std::optional<std::string>("what the probe placed has no AI or 3D") : std::nullopt;
        }

        /**
         * Deletes what the probe placed and answers with a_outcome.
         */
        Step finish(Context& ctx, Placed& a_placed, Step a_outcome)
        {
            for (std::size_t i = 0; i < a_placed.handles.size(); ++i) {
                if (const auto reference = a_placed.get(i)) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        game::deleteReference(*reference);
                    });
                }
            }
            a_placed = {};
            return a_outcome;
        }

        Step outcome(const std::string& a_error)
        {
            return a_error.empty() ? Step::pass() : Step::fail(a_error);
        }

        // ---------------------------------------------------------------------------------------------------------
        // R19/actor-kill

        /**
         * The game's death events while it lives, from any thread.
         */
        class DeathEvents final : public RE::BSTEventSink<RE::TESDeathEvent>
        {
        public:
            struct Seen
            {
                std::uint32_t dying = 0;
                std::uint32_t killer = 0;
                bool dead = false;
            };

            DeathEvents()
            {
                RE::TESDeathEvent::GetEventSource()->RegisterSink(this);
            }

            DeathEvents(const DeathEvents&) = delete;
            DeathEvents& operator=(const DeathEvents&) = delete;

            ~DeathEvents() override
            {
                RE::TESDeathEvent::GetEventSource()->UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent& a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
            {
                const std::scoped_lock lock(_mutex);
                _seen.push_back({ a_event.actorDying ? a_event.actorDying->GetFormID() : 0, a_event.actorKiller ? a_event.actorKiller->GetFormID() : 0, a_event.dead });
                return RE::BSEventNotifyControl::kContinue;
            }

            [[nodiscard]] std::vector<Seen> of(const std::uint32_t a_dying) const
            {
                const std::scoped_lock lock(_mutex);
                std::vector<Seen> found;
                std::ranges::copy_if(_seen, std::back_inserter(found), [&](const Seen& a_seen) {
                    return a_seen.dying == a_dying;
                });
                return found;
            }

        private:
            mutable std::mutex _mutex;
            std::vector<Seen> _seen;
        };

        // the settlers of the probe, by their place in Placed
        enum : std::size_t
        {
            BY_NONE,
            BY_ACTOR,
            QUIET,
            ESSENTIAL,
            KILLER,
            KILL_COUNT,
        };

        struct KillState
        {
            Placed placed;
            std::shared_ptr<DeathEvents> events;
            std::array<std::uint32_t, KILL_COUNT> after{}; // the frames after the call each was dead or down
            std::uint32_t since = 0;
            bool called = false;
        };

        bool isDown(const RE::Actor& a_actor)
        {
            const auto state = static_cast<RE::ACTOR_LIFE_STATE>(a_actor.lifeState);
            return state == RE::ACTOR_LIFE_STATE::kEssentialDown || state == RE::ACTOR_LIFE_STATE::kBleedout;
        }

        std::string describe(const RE::Actor& a_actor, const std::vector<DeathEvents::Seen>& a_events, const std::uint32_t a_after)
        {
            std::string text = std::format("life state {}, IsDead {}, GetDead {}, after {} frame(s), {} death event(s)",
                static_cast<std::uint32_t>(a_actor.lifeState),
                a_actor.IsDead(true),
                askCondition("GetDead", const_cast<RE::Actor*>(&a_actor)),
                a_after,
                a_events.size());
            for (const auto& seen : a_events) {
                text += std::format(" [killer {:08X}, dead {}]", seen.killer, seen.dead);
            }
            return text;
        }

        /**
         * Kill on four settlers, as a script calls it by none, by a fifth settler, without the event, and on one made
         * essential. Judged by what the game says of them frames later: IsDead (true: one that is only down isn't), the
         * condition function GetDead, the life state and the death events with their killer. The essential one goes down.
         */
        Step killStep(Context& ctx)
        {
            auto& state = ctx.state<KillState>();
            if (ctx.step() == 0) {
                for (std::size_t i = 0; i < KILL_COUNT; ++i) {
                    if (!place(ctx, state.placed, SETTLER, (static_cast<float>(i) - 2.0f) * 120.0f)) {
                        return finish(ctx, state.placed, Step::fail("a settler wasn't placed"));
                    }
                }
                return Step::next();
            }
            if (!state.called) {
                const auto ready = areReady(state.placed);
                if (!ready) {
                    return Step::next();
                }
                if (!ready->empty()) {
                    return finish(ctx, state.placed, Step::fail(*ready));
                }
                for (std::size_t i = 0; i < KILL_COUNT; ++i) {
                    auto* actor = state.placed.actor(i);
                    if (!actor || actor->IsDead(true) || !isAnswer(askCondition("GetDead", actor), false)) {
                        return finish(ctx, state.placed, Step::fail("a fresh settler is dead"));
                    }
                }
                auto* essential = state.placed.actor(ESSENTIAL);
                for (std::size_t i = 0; i < KILLER; ++i) {
                    // the settler's record is protected, and a protected actor goes down too, but for the player
                    auto& actor = *state.placed.actor(i);
                    actor.extraList->SetEssentialOverridden(i == ESSENTIAL);
                    actor.extraList->SetProtectedOverridden(false);
                    actor.CalculateEssentialProtected();
                }
                state.events = std::make_shared<DeathEvents>();
                state.placed.actor(BY_NONE)->Kill(nullptr, 0.0f, true, false);
                state.placed.actor(BY_ACTOR)->Kill(state.placed.actor(KILLER), 0.0f, true, false);
                state.placed.actor(QUIET)->Kill(nullptr, 0.0f, false, false);
                essential->Kill(nullptr, 0.0f, true, false);
                state.called = true;
                ctx.note("dead in the call's frame", std::format("{}", state.placed.actor(BY_NONE)->IsDead(true)));
                return Step::next();
            }
            constexpr std::uint32_t WAIT = 300;
            // a while longer than the last death, for its events
            constexpr std::uint32_t SETTLE = 60;
            ++state.since;
            bool all = true;
            for (std::size_t i = 0; i < KILLER; ++i) {
                const auto* actor = state.placed.actor(i);
                if (!actor) {
                    return finish(ctx, state.placed, Step::fail("a settler is gone"));
                }
                if (state.after[i] == 0 && (i == ESSENTIAL ? isDown(*actor) : actor->IsDead(true))) {
                    state.after[i] = state.since;
                }
                all = all && state.after[i] != 0;
            }
            if (state.since < WAIT && !(all && state.since >= *std::ranges::max_element(state.after) + SETTLE)) {
                return Step::next();
            }
            std::string error;
            constexpr std::array NAMES{ "by none", "by an actor", "without the event", "essential", "the killer" };
            const auto killer = state.placed.actor(KILLER)->GetFormID();
            for (std::size_t i = 0; i < KILL_COUNT; ++i) {
                const auto& actor = *state.placed.actor(i);
                const auto seen = state.events->of(actor.GetFormID());
                ctx.note(NAMES[i], describe(actor, seen, state.after[i]));
                const bool dies = i < ESSENTIAL;
                if (actor.IsDead(true) != dies || !isAnswer(askCondition("GetDead", state.placed.actor(i)), dies)) {
                    error += std::format("{}: {}; ", NAMES[i], dies ? "not dead" : "dead");
                }
                if (i == ESSENTIAL && !isDown(actor)) {
                    error += "the essential one isn't down; ";
                }
                const auto wanted = i == BY_ACTOR ? killer : 0;
                if ((i == BY_NONE || i == BY_ACTOR) && (seen.empty() || std::ranges::any_of(seen, [&](const DeathEvents::Seen& a_seen) {
                        return a_seen.killer != wanted;
                    }))) {
                    error += std::format("{}: no death event, or one with another killer; ", NAMES[i]);
                }
            }
            state.events.reset();
            return finish(ctx, state.placed, outcome(error));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R19/actor-ghost

        struct GhostState
        {
            Placed placed;
        };

        /**
         * SetGhost on a settler, with its record's ghost flag off and on: the state GetGhost and the condition function
         * GetIsGhost answer is the one set, also where it goes against the record. The record gets its flag back.
         */
        Step ghostStep(Context& ctx)
        {
            auto& state = ctx.state<GhostState>();
            if (ctx.step() == 0) {
                return place(ctx, state.placed, SETTLER, 0.0f) ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto ready = areReady(state.placed);
            if (!ready) {
                return Step::next();
            }
            if (!ready->empty()) {
                return finish(ctx, state.placed, Step::fail(*ready));
            }
            auto& actor = *state.placed.actor(0);
            auto& flags = actor.GetNPC()->actorData.actorBaseFlags;
            const bool wasFlagged = flags.any(BaseFlag::kIsGhost);
            std::string error;
            for (const bool flagged : { false, true }) {
                flagged ? flags.set(BaseFlag::kIsGhost) : flags.reset(BaseFlag::kIsGhost);
                for (const bool ghost : { true, false, true, false }) {
                    actor.SetGhost(ghost);
                    const float answer = askCondition("GetIsGhost", &actor);
                    const bool isGhost = actor.GetGhost();
                    ctx.note(std::format("record {}, SetGhost({})", flagged, ghost),
                        std::format("GetGhost {}, GetIsGhost {}, ExtraGhost {}", isGhost, answer, actor.extraList->HasType(RE::EXTRA_DATA_TYPE::kGhost)));
                    if (isGhost != ghost || !isAnswer(answer, ghost)) {
                        error += std::format("SetGhost({}) with the record's flag {} isn't what the game answers; ", ghost, flagged);
                    }
                }
            }
            wasFlagged ? flags.set(BaseFlag::kIsGhost) : flags.reset(BaseFlag::kIsGhost);
            return finish(ctx, state.placed, outcome(error));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R19/essential-protected-overrides

        /**
         * SetEssentialOverridden and SetProtectedOverridden on a settler, each value over a record with and without the
         * flag: the override's getter answers it, and after CalculateEssentialProtected so do the actor's own flag,
         * GetEssential and the condition functions IsEssential and IsProtected. Neither touches the other's override.
         */
        Step overridesStep(Context& ctx)
        {
            auto& state = ctx.state<GhostState>();
            if (ctx.step() == 0) {
                return place(ctx, state.placed, SETTLER, 0.0f) ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto ready = areReady(state.placed);
            if (!ready) {
                return Step::next();
            }
            if (!ready->empty()) {
                return finish(ctx, state.placed, Step::fail(*ready));
            }
            auto& actor = *state.placed.actor(0);
            auto& list = *actor.extraList;
            auto& flags = actor.GetNPC()->actorData.actorBaseFlags;
            const bool wasEssential = flags.any(BaseFlag::kEssential);
            const bool wasProtected = flags.any(BaseFlag::kProtected);
            std::string error;
            bool value = false;
            if (list.GetEssentialOverridden(value) || list.GetProtectedOverridden(value)) {
                error += "a fresh settler has an override; ";
            }
            for (const bool flagged : { false, true }) {
                flagged ? flags.set(BaseFlag::kEssential, BaseFlag::kProtected) : flags.reset(BaseFlag::kEssential, BaseFlag::kProtected);
                for (const auto& [essential, isProtected] : std::array<std::pair<bool, bool>, 4>{ { { false, true }, { true, true }, { true, false }, { false, false } } }) {
                    list.SetEssentialOverridden(essential);
                    if (!flagged && essential != isProtected && !essential && list.GetProtectedOverridden(value)) {
                        error += "SetEssentialOverridden overrides protected too; ";
                    }
                    list.SetProtectedOverridden(isProtected);
                    bool essentialSeen = !essential;
                    bool protectedSeen = !isProtected;
                    const bool overridden = list.GetEssentialOverridden(essentialSeen) && list.GetProtectedOverridden(protectedSeen);
                    actor.CalculateEssentialProtected();
                    const bool essentialFlag = actor.boolFlags.any(EssentialFlag::kEssential);
                    const bool protectedFlag = actor.boolFlags.any(EssentialFlag::kProtected);
                    const float isEssential = askCondition("IsEssential", &actor);
                    const float answeredProtected = askCondition("IsProtected", &actor);
                    ctx.note(std::format("record {}, essential {}, protected {}", flagged, essential, isProtected),
                        std::format("overridden {} ({}, {}), actor {} {}, GetEssential {}, IsEssential {}, IsProtected {}",
                            overridden,
                            essentialSeen,
                            protectedSeen,
                            essentialFlag,
                            protectedFlag,
                            actor.GetEssential(false),
                            isEssential,
                            answeredProtected));
                    if (!overridden || essentialSeen != essential || protectedSeen != isProtected) {
                        error += "an override's getter doesn't answer what was set; ";
                    }
                    if (essentialFlag != essential || protectedFlag != isProtected || actor.GetEssential(false) != essential) {
                        error += "the actor's flags aren't what was set; ";
                    }
                    if (!isAnswer(isEssential, essential) || !isAnswer(answeredProtected, isProtected)) {
                        error += "IsEssential or IsProtected isn't what was set; ";
                    }
                }
                list.RemoveExtra(RE::EXTRA_DATA_TYPE::kEssentialProtected);
            }
            wasEssential ? flags.set(BaseFlag::kEssential) : flags.reset(BaseFlag::kEssential);
            wasProtected ? flags.set(BaseFlag::kProtected) : flags.reset(BaseFlag::kProtected);
            return finish(ctx, state.placed, outcome(error));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R19/extra-ownership

        /**
         * The first faction of the load order's data, for an owner that is no NPC.
         */
        RE::TESFaction* anyFaction()
        {
            for (auto* faction : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()) {
                if (faction) {
                    return faction;
                }
            }
            return nullptr;
        }

        /**
         * SetOwnership on a pistol of the probe's own: an NPC, a faction, an actor reference (a settler of the probe's,
         * made in the game, which only a reference may be), and none. The owner is read back through the
         * reference's and the list's getters, the no-crime mark through its own. A faction with the form ID of one made in the
         * game is refused: the owner stays.
         */
        Step ownershipStep(Context& ctx)
        {
            auto& state = ctx.state<GhostState>();
            if (ctx.step() == 0) {
                return place(ctx, state.placed, SETTLER, 0.0f) && place(ctx, state.placed, PISTOL, 100.0f)
                           ? Step::next()
                           : finish(ctx, state.placed, Step::fail("the settler or the pistol wasn't placed"));
            }
            const auto ready = areReady(state.placed);
            if (!ready) {
                return Step::next();
            }
            if (!ready->empty()) {
                return finish(ctx, state.placed, Step::fail(*ready));
            }
            auto& settler = *state.placed.actor(0);
            const auto pistol = state.placed.get(1);
            auto& list = *pistol->extraList;
            auto* npc = RE::TESForm::GetFormByID(SETTLER);
            auto* faction = anyFaction();
            std::string error;
            if (list.GetOwner()) {
                error += "a fresh pistol is owned; ";
            }
            const auto judge = [&](const char* a_what, RE::TESForm* a_owner, RE::Actor* a_reference, const bool a_noCrime) {
                const auto* extra = list.GetByType<RE::ExtraOwnership>();
                auto* listOwner = list.GetOwner();
                auto* referenceOwner = pistol->GetOwner();
                const bool noCrime = list.GetOwnedNoCrime();
                auto* asReference = list.GetOwnerAsRef();
                ctx.note(a_what,
                    std::format("GetOwner {:08X} / {:08X}, as a reference {:08X}, no crime {}, ExtraOwnership {}",
                        listOwner ? listOwner->GetFormID() : 0,
                        referenceOwner ? referenceOwner->GetFormID() : 0,
                        asReference ? asReference->GetFormID() : 0,
                        noCrime,
                        extra ? std::format("{:08X} {:08X}", extra->owner ? extra->owner->GetFormID() : 0, extra->ownerRefID) : std::string("none")));
                if (listOwner != a_owner || referenceOwner != a_owner || asReference != a_reference || noCrime != a_noCrime) {
                    error += std::format("{}: the owner isn't the one set; ", a_what);
                }
            };
            list.SetOwnership(npc, false);
            judge("an NPC", npc, nullptr, false);
            list.SetOwnership(faction, true);
            judge("a faction, no crime", faction, nullptr, true);
            // the factory's form is in no form map; it stays for the session, its ID set back
            auto* factory = RE::ConcreteFormFactory<RE::TESFaction>::GetFormFactory();
            static auto* made = factory ? factory->Create() : nullptr;
            if (made) {
                constexpr std::uint32_t GAME_MADE = 0xFF7FFFF0;
                const auto id = made->formID;
                made->formID = GAME_MADE;
                list.SetOwnership(made, false);
                judge("after a faction made in the game", faction, nullptr, true);
                if (list.GetOwner() == made) {
                    list.SetOwnership(nullptr, false);
                }
                made->formID = id;
            } else {
                error += "no faction made to be refused; ";
            }
            list.SetOwnership(&settler, false);
            judge("an actor reference", settler.GetOwner() ? settler.GetOwner() : list.GetOwner(), &settler, false);
            list.SetOwnership(nullptr, false);
            judge("none", nullptr, nullptr, false);
            return finish(ctx, state.placed, outcome(error));
        }
    }

    REBENCH_PROBE("R19", "actor-kill", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "Actor::Kill on the probe's own settlers: by none, by an actor, without the event and on an essential one; IsDead, GetDead, life state, death events" },
        killStep);

    REBENCH_PROBE("R19", "actor-ghost", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "Actor::SetGhost with the record's flag off and on, by GetGhost and the condition function GetIsGhost" },
        ghostStep);

    REBENCH_PROBE("R19", "essential-protected-overrides", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description =
                "ExtraDataList::SetEssentialOverridden and SetProtectedOverridden by their getters, the actor's flags and the condition functions IsEssential and IsProtected" },
        overridesStep);

    REBENCH_PROBE("R19", "extra-ownership", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "ExtraDataList::SetOwnership on a pistol of the probe's own: an NPC, a faction, an actor reference, a form made in the game, none" },
        ownershipStep);
}
