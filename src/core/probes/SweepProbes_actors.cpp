// The VR: checked sweep, area actors (settlers): what Actor, AIProcess and MovementControllerNPC calls change on a settler
// of the probe's own, read back through the process's fields, a tested getter, the mover's request by RTTI, a hook on
// Actor::PerformAction, and the settler's speech (a hook on SayTopic's call of ProcessGreet, TESTopicInfoEvent).
// Every probe deletes its settler again; the hooks forward to the game's code and stay for the session.

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <memory>
#include <numbers>
#include <optional>
#include <tuple>

#include "core/common/CallSiteHook.h"
#include "core/common/FunctionStartHook.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_actors
{
    namespace
    {
        // WorkshopNPC, the game's settler: no faction of it fights the player
        constexpr std::uint32_t SETTLER = 0x20593;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t FRAME_BUDGET = 1500;
        constexpr std::uint32_t SETTLING_FRAMES = 30;
        // Actor::PerformAction's default objects: StopSneaking's and StopSprinting's actions (VR 0xDC2E10, 0xDC2E40)
        constexpr std::uint32_t SNEAK_ACTION = 0x30;
        constexpr std::uint32_t SPRINT_ACTION = 0x37;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no object" : "null";
        }

        std::string yesNo(const bool value)
        {
            return value ? "true" : "false";
        }

        Step outcome(const std::string& error)
        {
            return error.empty() ? Step::pass() : Step::fail(error);
        }

        float distance(const RE::NiPoint3& a, const RE::NiPoint3& b)
        {
            const float x = a.x - b.x;
            const float y = a.y - b.y;
            const float z = a.z - b.z;
            return std::sqrt(x * x + y * y + z * z);
        }

        /**
         * The settler a probe placed, once its AI runs in full.
         */
        struct PlacedActor
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0; // the frames since its AI runs
            RE::NiPointer<RE::TESObjectREFR> reference;
            RE::Actor* actor = nullptr;
        };

        /**
         * Places the settler 250 units in front of the player on the first call, then waits for its 3D, biped, high
         * process data and movement controller. Nothing while it waits; an error text, or an empty one once it is ready.
         */
        std::optional<std::string> findActor(Context& ctx, PlacedActor& placed)
        {
            if (ctx.step() == 0) {
                constexpr float DISTANCE = 250.0f;
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                if (!base) {
                    return "there is no settler";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * DISTANCE;
                position.y += std::cos(player.data.angle.z) * DISTANCE;
                placed.handle = game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the settler wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            placed.reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            placed.actor = placed.reference ? placed.reference->As<RE::Actor>() : nullptr;
            const auto* process = placed.actor ? placed.actor->currentProcess : nullptr;
            if (process && process->high && process->middleHigh && placed.actor->Get3D() && placed.actor->biped && placed.actor->movementController) {
                ++placed.since;
                return "";
            }
            if (++placed.waited > PLACING_FRAMES) {
                return std::format("no AI after {} frames: actor {}, process {}", PLACING_FRAMES, placed.actor != nullptr, process != nullptr);
            }
            return std::nullopt;
        }

        /**
         * Deletes the settler and answers with the probe's outcome.
         */
        Step finish(Context& ctx, PlacedActor& placed, Step answer)
        {
            if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            placed = {};
            return answer;
        }

        /**
         * A probe on a placed settler: check runs each frame from the one its AI runs, and answers when it is done.
         */
        template <class Check>
        Step withActor(Context& ctx, PlacedActor& placed, Check check)
        {
            const auto found = findActor(ctx, placed);
            if (!found) {
                return Step::next();
            }
            if (!found->empty()) {
                return finish(ctx, placed, Step::fail(*found));
            }
            Step answer = check();
            return answer.outcome == Step::Outcome::Next ? answer : finish(ctx, placed, std::move(answer));
        }

        /**
         * Registers a handler with an event source for as long as the listener lives.
         */
        template <class Event>
        class Listener final : public RE::BSTEventSink<Event>
        {
        public:
            Listener(RE::BSTEventSource<Event>& a_source, std::function<void(const Event&)> a_handler)
                : _source(a_source),
                  _handler(std::move(a_handler))
            {
                _source.RegisterSink(this);
            }

            Listener(const Listener&) = delete;
            Listener& operator=(const Listener&) = delete;

            ~Listener() override
            {
                _source.UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
            {
                _handler(a_event);
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            RE::BSTEventSource<Event>& _source;
            std::function<void(const Event&)> _handler;
        };

        // ---- Actor::PerformAction, hooked at its start: what StopSneaking and StopSprinting perform ----

        // its first instruction on every runtime, `mov [rsp+8], rbx` (OG 0xE04F60, NG 0xC50C50, AE 0xCD6C20, VR 0xE56040,
        // each after 8 int3)
        constexpr std::uint8_t PERFORM_ACTION_START[] = { 0x48, 0x89, 0x5C, 0x24, 0x08 };

        struct ActionsSeen
        {
            std::uintptr_t original = 0;
            bool tried = false;
            bool written = false;
            std::string failure;
            std::atomic<RE::Actor*> watched{ nullptr };
            std::atomic<std::uint32_t> sneak{ 0 };
            std::atomic<std::uint32_t> sprint{ 0 };
            std::atomic<std::uint32_t> other{ 0 };
        };

        ActionsSeen& actionsSeen()
        {
            static ActionsSeen seen;
            return seen;
        }

        /**
         * Actor::PerformAction(actor, default object index, target) (VR 0xE56040: it looks the BGSAction up and jumps to
         * the BGSAction overload, whose result it hands back), counted for the watched actor.
         */
        std::uint64_t hookedPerformAction(RE::Actor* a_actor, const std::uint32_t a_action, RE::TESObjectREFR* a_target)
        {
            auto& seen = actionsSeen();
            if (a_actor && a_actor == seen.watched.load()) {
                if (a_action == SNEAK_ACTION) {
                    seen.sneak.fetch_add(1);
                } else if (a_action == SPRINT_ACTION) {
                    seen.sprint.fetch_add(1);
                } else {
                    seen.other.fetch_add(1);
                }
            }
            return reinterpret_cast<std::uint64_t (*)(RE::Actor*, std::uint32_t, RE::TESObjectREFR*)>(seen.original)(a_actor, a_action, a_target);
        }

        /**
         * Writes the hook on PerformAction once a session; empty when it is in place, else why not.
         */
        std::string hookPerformAction()
        {
            auto& seen = actionsSeen();
            if (!seen.tried) {
                seen.tried = true;
                const REL::Relocation<std::uintptr_t> function{ REL::VariantID(445541, 2231176, 0xE56040) };
                const auto hook = f4cf::common::writeFunctionStartHook(function.address(),
                    PERFORM_ACTION_START,
                    reinterpret_cast<std::uintptr_t>(&hookedPerformAction),
                    seen.original,
                    "Actor::PerformAction probe hook",
                    f4cf::common::HookMoment::WhileRunning);
                seen.written = hook.written() && seen.original;
                seen.failure = hook.failure();
            }
            return seen.written ? "" : "the hook on Actor::PerformAction wasn't written: " + seen.failure;
        }

        // ---- the settler's own calls, one frame ----

        /**
         * ClearTarget_MiddleHigh empties the process's target (VR 0xEC4650 writes the null handle at +0xBC and in the
         * running package's target) after the probe set it to the player.
         */
        std::string checkClearTarget(Context& ctx, RE::AIProcess& process)
        {
            process.target = RE::ObjectRefHandle(RE::PlayerCharacter::GetPlayerHandle().native_handle());
            if (!process.target) {
                return "the player's handle didn't go into the process's target";
            }
            process.ClearTarget_MiddleHigh();
            ctx.note("target, package target after ClearTarget_MiddleHigh",
                std::format("{:X}, {:X}", process.target.native_handle(), process.currentPackage.target.native_handle()));
            return process.target ? "ClearTarget_MiddleHigh left the process's target set" : "";
        }

        /**
         * SetProcedureIndexRunning against the tested GetProcedureIndexRunning: 0 gives 0, and 1000 is cut down to the
         * package's last procedure (VR 0xE7EA40 compares with Procedure::GetProcedureCount); the index is set back after.
         */
        std::string checkProcedureIndex(Context& ctx, RE::AIProcess& process)
        {
            const bool hasPackage = process.currentPackage.package || process.middleHigh->runOncePackage.package;
            const auto before = process.GetProcedureIndexRunning();
            process.SetProcedureIndexRunning(0);
            const auto zero = process.GetProcedureIndexRunning();
            process.SetProcedureIndexRunning(1000);
            const auto large = process.GetProcedureIndexRunning();
            process.SetProcedureIndexRunning(before < 0 ? 0 : before);
            ctx.note("procedure index before, after 0, after 1000, has a package", std::format("{}, {}, {}, {}", before, zero, large, yesNo(hasPackage)));
            if (zero != 0 && zero != -1) {
                return std::format("SetProcedureIndexRunning(0) gives index {}", zero);
            }
            if (hasPackage ? (large >= 1000 || large < -1) : large != 1000) {
                return std::format("SetProcedureIndexRunning(1000) gives index {} (a package: {})", large, yesNo(hasPackage));
            }
            return "";
        }

        /**
         * InitLightingPropertyPtr on the settler's 3D puts a BSLightingShaderProperty of it in the process's
         * lightingProperty (VR 0xDC1190 -> AIProcess::SetLightingShaderProperty, middleHigh +0x220), emptied first.
         */
        std::string checkLighting(Context& ctx, RE::Actor& actor)
        {
            auto& lighting = actor.currentProcess->middleHigh->lightingProperty;
            lighting = nullptr;
            actor.InitLightingPropertyPtr(actor.Get3D());
            ctx.note("lighting property after InitLightingPropertyPtr", className(lighting.get()));
            return className(lighting.get()) == "BSLightingShaderProperty" ? "" : "InitLightingPropertyPtr put no BSLightingShaderProperty in the process";
        }

        /**
         * ForceUpdateCachedMovementType fills high->currentMovementType from the race's data for the actor's movement type
         * (VR 0xE08A80 -> 0xE9C880 copies to high +0x1A0): its name and a speed, spoiled first, come back.
         */
        std::string checkMovementType(Context& ctx, RE::Actor& actor)
        {
            constexpr float SPOILED = -1234.0f;
            auto& type = actor.currentProcess->high->currentMovementType;
            type.typeName = "";
            type.defaultData.speeds[0][0] = SPOILED;
            actor.ForceUpdateCachedMovementType();
            const char* name = type.typeName.c_str();
            ctx.note("movement type after ForceUpdateCachedMovementType", std::format("{}, speed[0][0] {}", name ? name : "", type.defaultData.speeds[0][0]));
            if (!name || !*name) {
                return "ForceUpdateCachedMovementType left the cached movement type without a name";
            }
            return std::abs(type.defaultData.speeds[0][0] - SPOILED) < 1.0f ? "ForceUpdateCachedMovementType left the cached speeds as they were" : "";
        }

        /**
         * UseScreenSpaceMovement is true for a settler with its weapon away and false with it drawn (VR 0xE00F30: weapon
         * state 2 to 5 rules it out unless flag bit 1 of +0x43C is set); the weapon state is set back at once.
         */
        std::string checkScreenSpace(Context& ctx, RE::Actor& actor)
        {
            auto& state = static_cast<RE::ActorState&>(actor);
            const auto saved = state.weaponState;
            state.weaponState = RE::WEAPON_STATE::kSheathed;
            const bool sheathed = actor.UseScreenSpaceMovement();
            state.weaponState = RE::WEAPON_STATE::kDrawn;
            const bool drawn = actor.UseScreenSpaceMovement();
            state.weaponState = saved;
            std::uint32_t flags = 0;
            std::memcpy(&flags, reinterpret_cast<const std::byte*>(&actor) + 0x43C, sizeof(flags));
            ctx.note("screen-space movement sheathed, drawn (flags +0x43C)", std::format("{}, {} ({:X})", yesNo(sheathed), yesNo(drawn), flags));
            if (!sheathed) {
                return "UseScreenSpaceMovement is false for a settler with its weapon away";
            }
            return drawn && !(flags & 2) ? "UseScreenSpaceMovement is true for a settler with its weapon drawn" : "";
        }

        /**
         * StartFlight with any state but take-off sets the fly state (VR 0xDFD460 -> Actor::SetFlyState, +0x130 bits 15-17,
         * flat 14-16), then sets it back.
         */
        std::string checkFlight(Context& ctx, RE::Actor& actor)
        {
            auto& state = static_cast<RE::ActorState&>(actor);
            const std::uint32_t before = state.flyState;
            actor.StartFlight(2);
            const std::uint32_t cruising = state.flyState;
            actor.StartFlight(before == 1 ? 0 : before);
            const std::uint32_t after = state.flyState;
            ctx.note("fly state before, after StartFlight(2), after StartFlight back", std::format("{}, {}, {}", before, cruising, after));
            if (cruising != 2) {
                return std::format("StartFlight(2) left fly state {}", cruising);
            }
            return after == (before == 1 ? 0 : before) ? "" : std::format("StartFlight({}) left fly state {}", before, after);
        }

        /**
         * StopSneaking on a sneaking settler performs default object 0x30's action on it (the hook on PerformAction sees
         * it); StopSprinting on a settler that doesn't sprint is only noted.
         */
        std::string checkStopSneaking(Context& ctx, RE::Actor& actor)
        {
            if (auto error = hookPerformAction(); !error.empty()) {
                return error;
            }
            auto& seen = actionsSeen();
            seen.watched = &actor;
            actor.SetSneaking(true);
            const bool sneaking = actor.IsSneaking();
            const std::uint32_t stance = static_cast<RE::ActorState&>(actor).stance;
            const auto sneakBefore = seen.sneak.load();
            actor.StopSneaking();
            const auto sneakCalls = seen.sneak.load() - sneakBefore;
            const auto sprintBefore = seen.sprint.load();
            actor.StopSprinting();
            const auto sprintCalls = seen.sprint.load() - sprintBefore;
            seen.watched = nullptr;
            actor.SetSneaking(false);
            ctx.note("sneaking, stance; sneak actions by StopSneaking, sprint actions by StopSprinting (not sprinting)",
                std::format("{}, {}; {}, {}", yesNo(sneaking), stance, sneakCalls, sprintCalls));
            if (!sneaking) {
                return "SetSneaking(true) didn't make the settler sneak";
            }
            return sneakCalls == 1 ? "" : std::format("StopSneaking performed the sneak action {} times on a sneaking settler", sneakCalls);
        }

        /**
         * DoSetPlannerDirectControl activates the planner's set and records it with 8 in unk198, DoSetAnimationDriven
         * another set and 0 there (VR 0xFA7FA0, 0xFA7CA0; the same +0x198 on every runtime).
         */
        std::string checkControllerSets(Context& ctx, RE::Actor& actor)
        {
            auto* controller = actor.movementController.get();
            if (className(controller) != "MovementControllerNPC") {
                return std::format("the movement controller is a {}", className(controller));
            }
            const auto before = controller->unk198;
            controller->DoSetPlannerDirectControl();
            const auto planner = controller->unk198;
            controller->DoSetAnimationDriven();
            const auto driven = controller->unk198;
            ctx.note("controller unk198 before, after DoSetPlannerDirectControl, after DoSetAnimationDriven", std::format("{}, {}, {}", before, planner, driven));
            if (planner != 8) {
                return std::format("DoSetPlannerDirectControl left {} in unk198", planner);
            }
            return driven == 0 ? "" : std::format("DoSetAnimationDriven left {} in unk198", driven);
        }

        /**
         * The settler's own calls, each checked through what it writes, in one frame once its AI has run a while.
         */
        Step settlerCalls(Context& ctx, PlacedActor& placed)
        {
            if (placed.since < SETTLING_FRAMES) {
                return Step::next();
            }
            auto& actor = *placed.actor;
            auto& process = *actor.currentProcess;
            for (const auto& check : std::initializer_list<std::function<std::string()>>{
                     [&] {
                         return checkClearTarget(ctx, process);
                     },
                     [&] {
                         return checkProcedureIndex(ctx, process);
                     },
                     [&] {
                         return checkLighting(ctx, actor);
                     },
                     [&] {
                         return checkMovementType(ctx, actor);
                     },
                     [&] {
                         return checkScreenSpace(ctx, actor);
                     },
                     [&] {
                         return checkFlight(ctx, actor);
                     },
                     [&] {
                         return checkStopSneaking(ctx, actor);
                     },
                     [&] {
                         return checkControllerSets(ctx, actor);
                     },
                 }) {
                if (auto error = check(); !error.empty()) {
                    return Step::fail(error);
                }
            }
            return Step::pass();
        }

        // ---- the mover: a path, its stop and a turn ----

        struct MoverState
        {
            PlacedActor placed;
            std::uint32_t phase = 0;
            std::uint32_t frames = 0;
        };

        std::string requestClass(RE::Actor& actor)
        {
            RE::BSTSmartPointer<RE::BSPathingRequest> request;
            actor.GetCurrentPathingRequest(request);
            return className(request.get());
        }

        /**
         * The settler paths to the player (SetPathfindingGoal, tested): IsPathValid is true while it does, the cached
         * pathing location is where it stands, StopMoving gives the mover a PathingRequestStopMoving and RequestRotate a
         * PathingRequestRotate (ActorMover::RequestRotate VR 0xF9D5E0 makes one), each seen through
         * GetCurrentPathingRequest by RTTI.
         */
        Step mover(Context& ctx, MoverState& state)
        {
            constexpr std::uint32_t MOST_FRAMES = 200;
            constexpr std::uint32_t REQUEST_FRAMES = 30;
            auto& actor = *state.placed.actor;
            ++state.frames;
            switch (state.phase) {
            case 0:
                if (state.placed.since < 2 * SETTLING_FRAMES) {
                    return Step::next();
                }
                ctx.note("path valid, request before the goal", std::format("{}, {}", yesNo(actor.IsPathValid()), requestClass(actor)));
                actor.SetPathfindingGoal(RE::PlayerCharacter::GetSingleton()->data.location, actor.parentCell, nullptr, 50.0f, nullptr);
                break;
            case 1: {
                if (!actor.IsPathing()) {
                    return state.frames > MOST_FRAMES ? Step::fail("SetPathfindingGoal starts no path") : Step::next();
                }
                const bool valid = actor.IsPathValid();
                RE::BSPathingLocation location;
                actor.GetCachedPathingLocation(location);
                const float off = distance(location.location, actor.data.location);
                ctx.note("pathing: path valid, cached location off by, request", std::format("{}, {:.1f}, {}", yesNo(valid), off, requestClass(actor)));
                if (!valid) {
                    // the new request's path is searched over some frames: invalid until it is found
                    if (state.frames <= MOST_FRAMES) {
                        return Step::next();
                    }
                    return Step::fail("IsPathValid is false while the settler paths");
                }
                if (off > 150.0f) {
                    return Step::fail(std::format("the cached pathing location is {:.1f} units from the settler", off));
                }
                actor.StopMoving(0.0f);
                // ActorMover::StopMoving makes its PathingRequestStopMoving the arbiter's current request at once (RequestPath,
                // 1.11.240 0x1E531C0); the settler's package may path again before the next frame, so it is read here
                if (const auto name = requestClass(actor); name == "PathingRequestStopMoving") {
                    ctx.note("frames to the stop request", "0 (on return)");
                    ++state.phase; // seen: phase 2's wait is skipped
                } else {
                    ctx.note("request on return from StopMoving", name);
                }
                break;
            }
            case 2:
                if (const auto name = requestClass(actor); name != "PathingRequestStopMoving") {
                    // the stop is queued (a PathingRequestStopMoving); 1.11.240 takes longer than VR to hand it to the mover
                    return state.frames > 4 * REQUEST_FRAMES ? Step::fail("after StopMoving the mover's request is a " + name) : Step::next();
                }
                ctx.note("frames to the stop request", std::to_string(state.frames));
                break;
            case 3: {
                if (state.frames < SETTLING_FRAMES) {
                    return Step::next();
                }
                actor.ClearPath();
                // a point 2 m off, a quarter turn to the right; the tolerance is under the quarter turn
                const float heading = actor.data.angle.z + std::numbers::pi_v<float> / 2.0f;
                auto point = actor.data.location;
                point.x += std::sin(heading) * 200.0f;
                point.y += std::cos(heading) * 200.0f;
                if (!actor.RequestRotate(point, 0.1f)) {
                    return Step::fail("RequestRotate made no request for a quarter turn");
                }
                // as with the stop: the request is current on return, and the package may path again before the next frame
                if (const auto name = requestClass(actor); name == "PathingRequestRotate") {
                    ctx.note("frames to the rotate request", "0 (on return)");
                    return Step::pass();
                }
                break;
            }
            case 4:
                if (const auto name = requestClass(actor); name != "PathingRequestRotate") {
                    return state.frames > REQUEST_FRAMES ? Step::fail("after RequestRotate the mover's request is a " + name) : Step::next();
                }
                ctx.note("frames to the rotate request", std::to_string(state.frames));
                return Step::pass();
            default:
                return Step::fail("no such phase");
            }
            ++state.phase;
            state.frames = 0;
            return Step::next();
        }

        // ---- speech: SayTopic's call of ProcessGreet, hooked, and TESTopicInfoEvent ----

        // GameScript's SayTopic calls AIProcess::ProcessGreet for a high-process speaker (VR 0x14932BB; OG +0x1BB, NG and
        // AE +0x1BE, read off each exe)
        constexpr RE::HookSites::CallSite SAY_GREET_SITE{ REL::VariantID(500225, 2254291, 0x1493100),
            REL::VariantOffset(0x1BB, 0x1BE, 0x1BB),
            REL::VariantID(1157296, 2231595, 0xE7ED70) };

        using GreetFn = bool(RE::AIProcess*, RE::Actor*, RE::TESTopic*, RE::TESTopicInfo*, bool, bool, bool, bool);

        struct GreetSeen
        {
            GreetFn* original = nullptr;
            bool tried = false;
            std::uint32_t calls = 0;
            RE::AIProcess* process = nullptr;
            RE::Actor* actor = nullptr;
            RE::TESTopic* topic = nullptr;
            RE::TESTopicInfo* info = nullptr;
            bool flags[4] = {};
            bool result = false;
        };

        GreetSeen& greetSeen()
        {
            static GreetSeen seen;
            return seen;
        }

        /**
         * ProcessGreet as SayTopic calls it (VR 0x149329E..0x14932BB: speaker's process, speaker, topic, info, then the
         * bools 0, 0, 1, 1), recorded and forwarded.
         */
        bool hookedGreet(RE::AIProcess* a_process, RE::Actor* a_actor, RE::TESTopic* a_topic, RE::TESTopicInfo* a_info, const bool a_forceSub, const bool a_stop,
            const bool a_queue, const bool a_sayCallback)
        {
            auto& seen = greetSeen();
            ++seen.calls;
            seen.process = a_process;
            seen.actor = a_actor;
            seen.topic = a_topic;
            seen.info = a_info;
            seen.flags[0] = a_forceSub;
            seen.flags[1] = a_stop;
            seen.flags[2] = a_queue;
            seen.flags[3] = a_sayCallback;
            seen.result = seen.original(a_process, a_actor, a_topic, a_info, a_forceSub, a_stop, a_queue, a_sayCallback);
            return seen.result;
        }

        /**
         * Writes the hook on SayTopic's call once a session; empty when it is in place, else why not.
         */
        std::string hookGreet()
        {
            auto& seen = greetSeen();
            if (!seen.tried) {
                seen.tried = true;
                seen.original = reinterpret_cast<GreetFn*>(f4cf::common::writeCallHook(SAY_GREET_SITE.address(),
                    SAY_GREET_SITE.callee(),
                    reinterpret_cast<std::uintptr_t>(&hookedGreet),
                    "SayTopic's ProcessGreet probe hook"));
            }
            return seen.original ? "" : "the hook on SayTopic's call of ProcessGreet wasn't written (the framework's log says why)";
        }

        /**
         * A topic and one of its infos the settler can say to the player: InitDialogueItem (tested) builds an item from
         * them. Null when none of the first 200 infos without a fixed speaker does.
         */
        std::pair<RE::TESTopic*, RE::TESTopicInfo*> sayableInfo(RE::Actor& settler)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::size_t tried = 0;
            for (auto* topic : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESTopic>()) {
                if (!topic || !topic->ownerQuest || !topic->topicInfos) {
                    continue;
                }
                for (std::uint32_t i = 0; i < topic->numTopicInfos && tried < 200; ++i) {
                    auto* info = topic->topicInfos[i];
                    if (!info || info->GetSpeaker() || !info->responses.head) {
                        continue;
                    }
                    ++tried;
                    RE::DialogueItem item;
                    if (topic->InitDialogueItem(item, &settler, player, info, nullptr)) {
                        return { topic, info };
                    }
                }
            }
            return { nullptr, nullptr };
        }

        struct SpeechCount
        {
            std::atomic<RE::TESObjectREFR*> speaker{ nullptr };
            std::atomic<std::uint32_t> events{ 0 };
            std::atomic<std::uint32_t> lastInfo{ 0 }; // the event's unk10, noted
            std::uint32_t infoID = 0; // set before the listener is registered
            std::atomic<std::int64_t> startKind{ -1 }; // unk14 of the settler's first event, a line's start
            std::atomic<std::uint32_t> starts{ 0 }; // events of that kind for infoID
        };

        struct SpeechState
        {
            PlacedActor placed;
            std::uint32_t phase = 0;
            std::uint32_t frames = 0;
            RE::TESTopic* topic = nullptr;
            RE::TESTopicInfo* info = nullptr;
            std::shared_ptr<SpeechCount> count;
            std::shared_ptr<void> listener;
            std::uint32_t greetCalls = 0;
            std::uint32_t startsBefore = 0;
            std::uint32_t bindingCalls = 0;
        };

        /**
         * Picks a topic, listens to TESTopicInfoEvent for the settler's lines and writes the greet hook. Empty when ready.
         */
        std::string startSpeech(Context& ctx, SpeechState& state)
        {
            auto& actor = *state.placed.actor;
            std::tie(state.topic, state.info) = sayableInfo(actor);
            if (!state.topic) {
                return "no info the settler can say was found";
            }
            ctx.note("topic, info", std::format("{:08X}, {:08X}", state.topic->GetFormID(), state.info->GetFormID()));
            auto* source = RE::TESTopicInfoEvent::GetEventSource();
            if (!source) {
                return "there is no TESTopicInfoEvent source";
            }
            state.count = std::make_shared<SpeechCount>();
            state.count->speaker = &actor;
            state.count->infoID = state.info->GetFormID();
            state.listener = std::make_shared<Listener<RE::TESTopicInfoEvent>>(*source, [count = state.count](const RE::TESTopicInfoEvent& a_event) {
                if (a_event.ref.get() != count->speaker.load()) {
                    return;
                }
                count->lastInfo = a_event.unk10;
                std::int64_t none = -1;
                count->startKind.compare_exchange_strong(none, a_event.unk14);
                if (a_event.unk14 == count->startKind.load() && a_event.unk10 == count->infoID) {
                    count->starts.fetch_add(1);
                }
                count->events.fetch_add(1);
            });
            return hookGreet();
        }

        /**
         * SayTopic(settler, topic, info, no one to speak as, the player, not in the player's head) reaches ProcessGreet
         * with the settler's process, the settler, the topic and the info (the hook on its call); for a speaker without a
         * high process it builds the item itself, and a TESTopicInfoEvent for the settler is the proof then.
         */
        Step sayTopic(Context& ctx, SpeechState& state)
        {
            constexpr std::uint32_t EVENT_FRAMES = 300;
            auto& actor = *state.placed.actor;
            auto& seen = greetSeen();
            if (state.phase == 0) {
                if (state.placed.since < SETTLING_FRAMES) {
                    return Step::next();
                }
                if (auto error = startSpeech(ctx, state); !error.empty()) {
                    return Step::fail(error);
                }
                state.greetCalls = seen.calls;
                RE::GameScript::SayTopic(&actor, state.topic, state.info, nullptr, RE::PlayerCharacter::GetSingleton(), false);
                state.phase = 1;
                if (seen.calls == state.greetCalls) {
                    ctx.note("ProcessGreet call", "none (the settler's process level isn't high): waiting for its line");
                    return Step::next();
                }
                ctx.note("ProcessGreet's arguments: own process, settler, topic, info; bools; result",
                    std::format("{}, {}, {}, {}; {} {} {} {}; {}",
                        yesNo(seen.process == actor.currentProcess),
                        yesNo(seen.actor == &actor),
                        yesNo(seen.topic == state.topic),
                        yesNo(seen.info == state.info),
                        seen.flags[0],
                        seen.flags[1],
                        seen.flags[2],
                        seen.flags[3],
                        yesNo(seen.result)));
                if (seen.process != actor.currentProcess || seen.actor != &actor || seen.topic != state.topic || seen.info != state.info) {
                    return Step::fail("SayTopic called ProcessGreet with other than the settler's process, the settler, the topic and the info");
                }
                return Step::pass();
            }
            if (state.count->events.load() > 0) {
                ctx.note("frames to the settler's line", std::to_string(ctx.frame()));
                return Step::pass();
            }
            return ++state.frames > EVENT_FRAMES ? Step::fail("SayTopic made the settler say nothing (no ProcessGreet call, no TESTopicInfoEvent)") : Step::next();
        }

        /**
         * The game's own ProcessGreet call (SayTopic's, through the hook) makes the settler start a line
         * (TESTopicInfoEvent); the binding called with the very arguments the game passed must start the line again.
         * ProcessGreet drops a line and answers true while the speaker's voice handle (HighProcessData::soundHandle[0],
         * VR 0xEA6080) is alive, and when that ends isn't seen, so the binding is called every RETRY_FRAMES until a
         * new start of the info comes.
         */
        Step processGreet(Context& ctx, SpeechState& state)
        {
            constexpr std::uint32_t EVENT_FRAMES = 600;
            constexpr std::uint32_t RETRY_FRAMES = 90;
            constexpr std::uint32_t MOST_RETRY_FRAMES = 2400;
            auto& actor = *state.placed.actor;
            auto& seen = greetSeen();
            ++state.frames;
            const auto events = state.count ? state.count->events.load() : 0;
            switch (state.phase) {
            case 0:
                if (state.placed.since < SETTLING_FRAMES) {
                    return Step::next();
                }
                if (auto error = startSpeech(ctx, state); !error.empty()) {
                    return Step::fail(error);
                }
                state.greetCalls = seen.calls;
                RE::GameScript::SayTopic(&actor, state.topic, state.info, nullptr, RE::PlayerCharacter::GetSingleton(), false);
                if (seen.calls == state.greetCalls || seen.actor != &actor) {
                    return Step::fail("SayTopic made no ProcessGreet call for the settler: nothing to compare the binding with");
                }
                ctx.note("the game's ProcessGreet: bools, result", std::format("{} {} {} {}, {}", seen.flags[0], seen.flags[1], seen.flags[2], seen.flags[3], yesNo(seen.result)));
                break;
            case 1:
                if (events == 0) {
                    return state.frames > EVENT_FRAMES ? Step::fail("the game's own ProcessGreet made no TESTopicInfoEvent for the settler: nothing to compare with")
                                                       : Step::next();
                }
                ctx.note("frames to the game's line, its event's unk10, unk14",
                    std::format("{}, {:08X}, {}", state.frames, state.count->lastInfo.load(), state.count->startKind.load()));
                if (state.count->starts.load() == 0) {
                    return Step::fail("the settler's first event after the game's call isn't for the info");
                }
                state.startsBefore = state.count->starts.load();
                break;
            case 2:
                if (state.count->starts.load() > state.startsBefore) {
                    ctx.note("the settler's events, binding calls, frames to the binding's line", std::format("{}, {}, {}", events, state.bindingCalls, state.frames));
                    return Step::pass();
                }
                if (state.frames > MOST_RETRY_FRAMES) {
                    return Step::fail(std::format("the binding's ProcessGreet made no new start of the info for the settler in {} calls, the game's call did", state.bindingCalls));
                }
                if (state.frames % RETRY_FRAMES == 1) {
                    auto* high = actor.currentProcess ? actor.currentProcess->high : nullptr;
                    const bool voice = high && high->soundHandle[0].IsValid();
                    const bool result = actor.currentProcess->ProcessGreetTopic(&actor, state.topic, state.info, seen.flags[0], seen.flags[1], seen.flags[2], seen.flags[3]);
                    ++state.bindingCalls;
                    ctx.note("the binding's last call: result, voice handle valid before it", std::format("{}, {}", yesNo(result), voice));
                }
                return Step::next();
            default:
                return Step::fail("no such phase");
            }
            ++state.phase;
            state.frames = 0;
            return Step::next();
        }
    }

    // AIProcess's ClearTarget_MiddleHigh, SetProcedureIndexRunning; Actor's InitLightingPropertyPtr,
    // ForceUpdateCachedMovementType, UseScreenSpaceMovement, StartFlight, StopSneaking (StopSprinting noted);
    // MovementControllerNPC's DoSetPlannerDirectControl, DoSetAnimationDriven
    REBENCH_PROBE("Sweep", "actors-settler-calls", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "on a settler of the probe's own: the target cleared, the procedure index (tested getter), the lighting property (RTTI), the cached movement "
                           "type, screen-space movement by weapon state, the fly state, StopSneaking's sneak action (a hook on PerformAction), the controller's sets",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                return settlerCalls(ctx, placed);
            });
        });

    // Actor's IsPathValid, GetCachedPathingLocation, StopMoving, RequestRotate
    REBENCH_PROBE("Sweep", "actors-mover", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET + 600,
            .description = "a settler pathing to the player: IsPathValid true, its cached pathing location where it stands, StopMoving and RequestRotate give "
                           "the mover a PathingRequestStopMoving and a PathingRequestRotate (RTTI)",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<MoverState>();
            return withActor(ctx, state.placed, [&] {
                return mover(ctx, state);
            });
        });

    // GameScript::SayTopic
    REBENCH_PROBE("Sweep", "actors-say-topic", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "SayTopic of a settler calls ProcessGreet with its process, itself, the topic and the info (a hook on that call), or else the settler "
                           "says a line (TESTopicInfoEvent)",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<SpeechState>();
            return withActor(ctx, state.placed, [&] {
                return sayTopic(ctx, state);
            });
        });

    // AIProcess::ProcessGreet (the topic overload)
    REBENCH_PROBE("Sweep", "actors-process-greet", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 3600,
            .description = "the binding's ProcessGreet with the arguments the game's own call passed makes the settler say a line (TESTopicInfoEvent), as the game's "
                           "call did",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<SpeechState>();
            return withActor(ctx, state.placed, [&] {
                return processGreet(ctx, state);
            });
        });
}
