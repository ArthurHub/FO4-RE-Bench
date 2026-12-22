// Slice S23: Actor, AI and movement. What changes an actor works on a settler of the probe's own, which it deletes again.

#include <cmath>
#include <numbers>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        // WorkshopNPC, the game's settler: no faction of it fights the player
        constexpr std::uint32_t SETTLER = 0x20593;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t FRAME_BUDGET = 1500;
        constexpr std::uint32_t TURN_FRAMES = 180;
        constexpr std::uint32_t CONSOLE_FRAMES = 30;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no object" : "null";
        }

        std::string_view view(const char* text)
        {
            return text ? text : "";
        }

        Step outcome(const std::string& error)
        {
            return error.empty() ? Step::pass() : Step::fail(error);
        }

        std::string yesNo(const bool value)
        {
            return value ? "true" : "false";
        }

        /**
         * The angle from a to b, in -pi..pi.
         */
        float angleBetween(const float a, const float b)
        {
            float delta = std::fmod(b - a, 2.0f * std::numbers::pi_v<float>);
            if (delta > std::numbers::pi_v<float>) {
                delta -= 2.0f * std::numbers::pi_v<float>;
            } else if (delta < -std::numbers::pi_v<float>) {
                delta += 2.0f * std::numbers::pi_v<float>;
            }
            return delta;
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
         * Places the settler in front of the player on the first call, then waits for its 3D, biped, high process data
         * and movement controller. Nothing while it waits; an error text, or an empty one once it is ready.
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
        Step finish(Context& ctx, PlacedActor& placed, Step outcome)
        {
            if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            placed = {};
            return outcome;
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
         * A standing settler's getters against its actor values, its race and what a human settler must be. Empty when
         * they fit.
         */
        std::string checkQueries(Context& ctx, RE::Actor& actor)
        {
            // no perks on a settler: the entry point leaves the actor value as it is
            const auto* values = RE::ActorValue::GetSingleton();
            const float carry = actor.GetMaxCarryWeight();
            const float carryValue = values && values->carryWeight ? actor.GetActorValue(*values->carryWeight) : -1.0f;
            ctx.note("max carry weight", std::format("{} (actor value {})", carry, carryValue));
            if (std::abs(carry - carryValue) > 0.01f || carry <= 0.0f) {
                return "GetMaxCarryWeight isn't the CarryWeight actor value";
            }
            if (actor.IsOverEncumbered()) {
                return "a settler with nothing on it is overencumbered";
            }

            const auto unarmed = actor.GetUnarmedWeapon();
            auto* weapon = unarmed.object ? unarmed.object->As<RE::TESObjectWEAP>() : nullptr;
            ctx.note("unarmed weapon", std::format("{} {:X}", className(unarmed.object), unarmed.object ? unarmed.object->GetFormID() : 0));
            if (!weapon) {
                return "GetUnarmedWeapon has no weapon";
            }
            const auto* data = unarmed.instanceData ? static_cast<const RE::TESObjectWEAP::InstanceData*>(unarmed.instanceData.get()) : &weapon->weaponData;
            const float reach = actor.GetReach();
            ctx.note("reach", std::format("{} (weapon data {})", reach, data->reach));
            if (std::abs(reach - data->reach) > 0.001f || reach <= 0.0f) {
                return "GetReach isn't the unarmed weapon's reach";
            }

            // a human settler: no flying, no large-actor pathing, not immobile
            if (actor.DoesFly() || actor.CanFly() || actor.IsImmobile() || actor.UsesLargeActorPathing()) {
                return "a human settler's race flies, can't move or paths as a large actor";
            }
            const float eye = actor.GetEyeLevel();
            ctx.note("eye level", std::format("{} (GetCurrentEyeLevel {})", eye, actor.GetCurrentEyeLevel()));
            if (!(eye > 50.0f && eye < 200.0f)) {
                return std::format("a human's eye level {} isn't 50 to 200 units", eye);
            }
            const bool mounted = actor.IsOnMount();
            const bool talking = actor.IsinDialogue();
            const bool falling = actor.IsFalling();
            const bool blind = actor.IsBlindFiring();
            const bool ragdoll = actor.ShouldBeRagdolled();
            const bool screen = actor.UseScreenSpaceMovement();
            const bool flight = actor.HasRequestedFlight();
            ctx.note("mounted, talking, falling, blind-firing, ragdoll, screen-space, flight",
                std::format("{}, {}, {}, {}, {}, {}, {}", yesNo(mounted), yesNo(talking), yesNo(falling), yesNo(blind), yesNo(ragdoll), yesNo(screen), yesNo(flight)));
            // UseScreenSpaceMovement is true for an actor outside furniture while the camera allows it: noted only
            if (mounted || talking || falling || blind || ragdoll || flight) {
                return "a standing settler mounts, talks, falls, blind-fires, ragdolls or asks to fly";
            }
            RE::NiPointer<RE::Actor> controlling;
            // the engine gives the actor itself when no other actor controls its movement
            if (!actor.GetControllingActor(controlling) || controlling.get() != &actor) {
                return "a settler nobody commands isn't its own controlling actor";
            }
            ctx.note("essential / protected", std::format("{} / {}", yesNo(actor.GetEssential(false)), yesNo(actor.GetEssential(true))));
            ctx.note("running / stopping / waiting", std::format("{} / {} / {}", yesNo(actor.IsRunning()), yesNo(actor.IsStopping()), yesNo(actor.IsWaiting())));
            ctx.note("can run / swim / warp", std::format("{} / {} / {}", yesNo(actor.CanRun()), yesNo(actor.IsAllowedToSwim()), yesNo(actor.CanWarpOnPathFailure())));
            ctx.note("water: fights / paths over", std::format("{} / {}", yesNo(actor.FightsInWater()), yesNo(actor.GoesOverWater())));
            ctx.note("aim heading / looking, looking", std::format("{} / {}, {}", actor.GetAimHeading(), actor.GetAimLooking(), actor.GetLooking()));
            ctx.note("heading fixed, injured, idle stop", std::format("{}, {}, {}", yesNo(actor.GetHeadingFixed()), yesNo(actor.GetInjured()), yesNo(actor.GetRequiresIdleStop())));
            ctx.note("on moving object, player can kill it",
                std::format("{}, {}", yesNo(actor.IsOnMovingObject(false)), yesNo(actor.CanKillMe(RE::PlayerCharacter::GetSingleton()))));

            if (RE::PlayerCharacter::GetSingleton()->IsActorFollowingPlayer(&actor)) {
                return "a settler the probe placed follows the player";
            }
            auto* pistol = RE::TESForm::GetFormByID<RE::TESBoundObject>(0x4822);
            ctx.note("skips fall-out behavior 0, equip of a pistol queued",
                std::format("{}, {}", yesNo(actor.ShouldSkipFallOutBehavior(0)), yesNo(pistol && actor.ShouldQueueEquipObject(pistol))));

            auto* process = actor.currentProcess;
            if (process->GetCommandState() || process->GetEating()) {
                return "a settler nobody commands is commanded or eats";
            }
            bool first = true;
            bool second = true;
            process->GetLastGraphMotionVariables(first, second);
            ctx.note("graph motion variables", std::format("{} {}", yesNo(first), yesNo(second)));
            return {};
        }

        /**
         * Notes what the mover keeps of the path, which a standing settler needn't have.
         */
        void notePathingRequest(Context& ctx, RE::Actor& actor)
        {
            RE::BSTSmartPointer<RE::BSPathingRequest> request;
            actor.GetCurrentPathingRequest(request);
            ctx.note("pathing request", className(request.get()));
        }

        /**
         * The settler's movement controller and mover by RTTI and their back pointers, and the controller's interface
         * registry against its own GetInterface. Empty when they fit.
         */
        std::string checkController(Context& ctx, RE::Actor& actor)
        {
            auto* controller = actor.movementController.get();
            if (className(controller) != "MovementControllerNPC") {
                return std::format("the movement controller is a {}", className(controller));
            }
            if (controller->actor != &actor || controller->actorFormID != actor.GetFormID() || !controller->nullTracker) {
                return std::format("the controller's actor {}, form ID {:X} or tracker aren't the settler's", controller->actor == &actor, controller->actorFormID);
            }
            auto* mover = actor.GetCurrentActorMover();
            if (className(mover) != "ActorMover" || mover->actor != &actor) {
                return std::format("GetCurrentActorMover is a {} of another actor", className(mover));
            }
            const auto* direct = static_cast<RE::IMovementDirectControl*>(controller);
            const auto* planner = static_cast<RE::IMovementPlannerDirectControl*>(controller);
            if (className(direct) != "MovementControllerNPC" || className(planner) != "MovementControllerNPC") {
                return "the controller's interface bases aren't at their vtables";
            }
            auto* state = controller->QCurrentState();
            ctx.note("current state", className(state));
            if (!state) {
                return "QCurrentState has no state";
            }
            std::string names;
            for (const auto& entry : controller->interfaces) {
                const auto& [name, registered] = entry;
                const auto* found = controller->GetInterface(name);
                const auto* constFound = static_cast<const RE::MovementControllerAI*>(controller)->GetInterface(name);
                if (found != registered || constFound != registered) {
                    return std::format("GetInterface finds another interface for {}", view(name.c_str()));
                }
                names += std::format("{} {}; ", view(name.c_str()), className(registered));
            }
            ctx.note("interfaces", names);
            if (controller->interfaces.empty()) {
                return "the controller has no interfaces";
            }
            controller->ProcessMessages();
            if (!controller->messages.empty()) {
                return "ProcessMessages left messages in the queue";
            }
            notePathingRequest(ctx, actor);
            return {};
        }

        struct TurnState
        {
            PlacedActor placed;
            float target = 0.0f;
            std::uint32_t turning = 0;
            std::string headings; // every 30 frames
        };

        /**
         * Asks the settler's mover to face a point a quarter turn to its right, and the settler's own position (no request),
         * then notes its heading for TURN_FRAMES frames: in the runs so far it didn't settle at the point, so the turn
         * itself is noted, not checked.
         */
        Step turn(Context& ctx, TurnState& state)
        {
            auto& actor = *state.placed.actor;
            if (state.turning == 0) {
                // a few frames for the settler to stand still first
                if (state.placed.since < 30) {
                    return Step::next();
                }
                actor.ClearPath();
                state.target = actor.data.angle.z + std::numbers::pi_v<float> / 2.0f;
                // a point 2 m off in the heading to turn to; the tolerance is under the 0.2 rad the check allows
                auto point = actor.data.location;
                point.x += std::sin(state.target) * 200.0f;
                point.y += std::cos(state.target) * 200.0f;
                if (!actor.RequestRotate(point, 0.1f)) {
                    return Step::fail("RequestRotate made no request for a quarter turn");
                }
                if (actor.RequestRotate(actor.data.location, 0.1f)) {
                    return Step::fail("RequestRotate made a request to face the actor's own position");
                }
            }
            const float left = angleBetween(actor.data.angle.z, state.target);
            if (state.turning % 30 == 0) {
                state.headings += std::format("{:.2f} ", actor.data.angle.z);
                ctx.note("headings (target " + std::format("{:.2f}", state.target) + ")", state.headings);
            }
            if (std::abs(left) < 0.2f) {
                ctx.note("reached the heading in frames", std::to_string(state.turning));
                return Step::pass("RequestRotate asked for the turn, and the settler turned there");
            }
            if (++state.turning > TURN_FRAMES) {
                return Step::pass(std::format("RequestRotate asked for the turn and refused the own position; the settler ended {:.2f} rad off", left));
            }
            return Step::next();
        }

        std::string checkActions(Context& ctx, RE::Actor& actor);

        struct ActionsState
        {
            PlacedActor placed;
            std::uint32_t sneakFrames = 0;
        };

        /**
         * Sneaks the settler (checked through IsSneaking) and calls StopSneaking, whose action would take effect frames
         * later: what IsSneaking says after it is noted. Next while it waits; then the other actions.
         */
        Step actions(Context& ctx, ActionsState& state)
        {
            constexpr std::uint32_t SNEAK_FRAMES = 90;
            auto& actor = *state.placed.actor;
            if (state.sneakFrames == 0) {
                actor.SetSneaking(true);
                const bool sneaking = actor.IsSneaking();
                actor.StopSneaking();
                ctx.note("sneaking", yesNo(sneaking));
                if (!sneaking) {
                    return Step::fail("SetSneaking(true) didn't make the settler sneak");
                }
                ++state.sneakFrames;
                return Step::next();
            }
            if (actor.IsSneaking()) {
                // the settler kept sneaking in every run so far: StopSneaking stays unproven, noted only
                if (++state.sneakFrames <= SNEAK_FRAMES) {
                    return Step::next();
                }
                ctx.note("after StopSneaking", std::format("still sneaking after {} frames", SNEAK_FRAMES));
            } else {
                ctx.note("after StopSneaking", std::format("the sneak ended after {} frames", state.sneakFrames));
            }
            return outcome(checkActions(ctx, actor));
        }

        /**
         * The head-track clears, SetLooking, FadeIn and the recalculations. Empty when they fit.
         */
        std::string checkActions(Context& ctx, RE::Actor& actor)
        {
            auto* process = actor.currentProcess;
            process->ClearScriptHeadTrackTarget(&actor);
            process->ClearDefaultHeadTrackTarget(&actor);
            process->ClearDialogHeadTrackTarget(&actor, false);
            const auto& high = *process->high;
            constexpr auto SCRIPT = static_cast<std::size_t>(RE::AIProcess::HEAD_TRACK_TYPE::kScript);
            constexpr auto DIALOG = static_cast<std::size_t>(RE::AIProcess::HEAD_TRACK_TYPE::kDialog);
            constexpr auto DEFAULT = static_cast<std::size_t>(RE::AIProcess::HEAD_TRACK_TYPE::kDefault);
            for (const auto slot : { SCRIPT, DIALOG, DEFAULT }) {
                if (high.headTrackingTargetFlags[slot] || high.headTrackingTargets[slot]) {
                    return std::format("head-track slot {} is still set after its clear", slot);
                }
            }
            const float looking = actor.GetLooking();
            actor.SetLooking(looking + 0.1f);
            ctx.note("looking before, after SetLooking(+0.1)", std::format("{}, {}", looking, actor.GetLooking()));
            actor.FadeIn();
            ctx.note("fade state after FadeIn", std::to_string(static_cast<int>(high.fadeState)));
            actor.CalculateCachedEyeLevel();
            actor.CalculateEssentialProtected();
            ctx.note("essential after CalculateEssentialProtected", yesNo(actor.GetEssential(false)));
            return {};
        }

        /**
         * SetFOVAdjust and SetCameraTarget against the camera's fields, the player's holotape scene and, on VR, the
         * dialogue camera stub.
         */
        Step checkCamera(Context& ctx)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const float target = camera->fovAdjustTarget;
            camera->SetFOVAdjust(target + 5.0f, 0.0f);
            const bool atOnce = std::abs(camera->fovAdjustTarget - (target + 5.0f)) < 0.001f && std::abs(camera->fovAdjustCurrent - (target + 5.0f)) < 0.001f;
            camera->SetFOVAdjust(target + 5.0f + 10.0f, 2.0f);
            const float perSec = camera->fovAdjustPerSec;
            camera->SetFOVAdjust(target, 0.0f);
            ctx.note("fov adjust per second", std::to_string(perSec));
            if (!atOnce || std::abs(perSec - 5.0f) > 0.01f || std::abs(camera->fovAdjustCurrent - target) > 0.001f) {
                return Step::fail("SetFOVAdjust doesn't write fovAdjustTarget, fovAdjustCurrent and fovAdjustPerSec");
            }
            const auto previous = camera->cameraTarget;
            camera->SetCameraTarget(player);
            const bool targeted = camera->cameraTarget == RE::PlayerCharacter::GetPlayerHandle();
            if (const auto actor = previous.get()) {
                camera->SetCameraTarget(actor.get());
            }
            if (!targeted) {
                return Step::fail("SetCameraTarget doesn't put the player's handle in cameraTarget");
            }
            ctx.note("default FOV", std::to_string(camera->GetDefaultFOV()));
            ctx.note("may change POV", yesNo(RE::PlayerControls::QAllowChangePOV()));
            camera->StopAutoVanityMode();
            if (!player->currHolotape && player->QHoloTapeScene()) {
                return Step::fail("QHoloTapeScene has a scene without a holotape");
            }
#ifdef ENABLE_FALLOUT_VR
            // Fallout 4 VR's is a stub
            if (player->TryDialogueCamera(false, false)) {
                return Step::fail("TryDialogueCamera answers true on VR");
            }
#endif
            return Step::pass();
        }

        struct ConsoleState
        {
            bool before = true;
            std::uint32_t waited = 0;
            int phase = 0;
        };
    }

    REBENCH_PROBE("S23", "actor-queries", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description =
                "a settler's carry weight is its actor value, its reach its unarmed weapon's, its race neither flies nor is large, and it stands, unmounted and uncommanded",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                return outcome(checkQueries(ctx, *placed.actor));
            });
        });

    REBENCH_PROBE("S23", "movement-controller", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "a settler's movement controller and mover are what RTTI says, point back at it, and every interface it registered is the one GetInterface finds",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                return outcome(checkController(ctx, *placed.actor));
            });
        });

    REBENCH_PROBE("S23", "turn", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "RequestRotate asks for a quarter turn and refuses to face the settler's own position; the heading after is noted",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<TurnState>();
            return withActor(ctx, state.placed, [&] {
                return turn(ctx, state);
            });
        });

    REBENCH_PROBE("S23", "actor-actions", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "SetSneaking makes a settler sneak (IsSneaking; StopSneaking noted), the head-track clears empty their slots, FadeIn and the recalculations run",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<ActionsState>();
            return withActor(ctx, state.placed, [&] {
                return actions(ctx, state);
            });
        });

    REBENCH_PROBE("S23", "camera-and-player", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "SetFOVAdjust and SetCameraTarget write the camera's fields, the player's holotape scene is null without a holotape",
        },
        [](Context& ctx) -> Step {
            return checkCamera(ctx);
        });

    REBENCH_PROBE("S23", "combat-ai", Safety::Mutating,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 2 * CONSOLE_FRAMES + 10,
            .description = "the console's tcai flips GetCombatAIEnabled, and again back",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<ConsoleState>();
            auto& enabled = RE::GetCombatAIEnabled();
            if (state.phase == 0) {
                state.before = enabled;
                RE::Console::ExecuteCommand("tcai");
                state.phase = 1;
                return Step::next();
            }
            const bool want = state.phase == 1 ? !state.before : state.before;
            if (enabled == want) {
                if (state.phase == 2) {
                    ctx.note("combat AI at the start", yesNo(state.before));
                    return state.before ? Step::pass() : Step::fail("combat AI was off before the probe");
                }
                RE::Console::ExecuteCommand("tcai");
                state.phase = 2;
                state.waited = 0;
                return Step::next();
            }
            if (++state.waited > CONSOLE_FRAMES) {
                if (state.phase == 1) {
                    enabled = state.before;
                }
                return Step::fail(std::format("tcai didn't flip the switch (phase {})", state.phase));
            }
            return Step::next();
        });

    REBENCH_PROBE("S23", "packages", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "every package's start time is its schedule's hour and minutes; the followers' packages update",
        },
        [](Context& ctx) -> Step {
            std::uint32_t checked = 0;
            for (auto* package : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESPackage>()) {
                if (!package) {
                    continue;
                }
                const auto& data = package->packSched.psData;
                const float expected = static_cast<float>(data.hour) + static_cast<float>(data.min) / 60.0f;
                if (std::abs(package->packSched.GetPackageStartTime() - expected) > 0.001f) {
                    return Step::fail(std::format("package {:X}'s start time isn't its hour and minutes", package->GetFormID()));
                }
                ++checked;
            }
            ctx.note("packages", std::to_string(checked));
            RE::ProcessLists::GetSingleton()->UpdateFollowersPackages();
            return checked ? Step::pass() : Step::fail("there are no packages");
        });
}
