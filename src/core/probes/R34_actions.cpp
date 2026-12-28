// Round 34 (R34): what the player does, blocked and started below the controller's input. Each action has a probe for either, and both judge
// by the player himself: where he is, what his state and his weapon's say. The key probes press the keyboard's keys, which both games map.

#include <cmath>
#include <optional>
#include <string>

#include "core/actions/ActionStarter.h"
#include "core/probes/R34_common.h"

namespace re_bench::probe::r34
{
    namespace
    {
        using actions::Action;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        RE::PlayerControlsData& controlsData()
        {
            return RE::PlayerControls::GetSingleton()->data;
        }

        ActionCase jump()
        {
            return { .action = Action::Jump,
                .key = "Jump",
                .measure =
                    [] {
                        return player().data.location.z;
                    },
                .least = 12.0F };
        }

        ActionCase sneak()
        {
            ActionCase action{ .action = Action::Sneak,
                .key = "Sneak",
                .measure =
                    [] {
                        return player().IsSneaking() ? 1.0F : 0.0F;
                    },
                .undo =
                    [] {
                        player().StopSneaking();
                    } };
#ifdef ENABLE_FALLOUT_VR
            action.trigger = [](Context&, const std::uint32_t frame, const bool isDown) {
                return wandKind() == WandKind::Lighthouse ? pressWand(Wand::Secondary, GRIP, frame, isDown) : pushStick(Wand::Primary, RE::DIRECTION_VAL::kDown, frame, isDown);
            };
#endif
            return action;
        }

        /**
         * The graph's word for a sprint, which comes only while the player walks: the case has him walk by the stick's own values. Two of the
         * graph's variables, so each checks the other.
         */
        ActionCase sprint()
        {
            ActionCase action{ .action = Action::Sprint,
                .key = "Sprint",
                .measure =
                    [] {
                        return player().GetGraphSprinting() && player().GetWantSprinting() ? 1.0F : 0.0F;
                    },
                .undo =
                    [] {
                        actions::g_actionStarter.release(Action::Move);
                        if (player().GetWantSprinting()) {
                            player().ToggleControllerSprint();
                        }
                    },
                .prepare = []() -> std::optional<std::string> {
                    if (player().GetWantSprinting()) {
                        return "the player is asked to sprint already";
                    }
                    return std::nullopt;
                },
                .meanwhile =
                    [] {
                        actions::g_actionStarter.hold(Action::Move, { .x = 0.0F, .y = 1.0F });
                    } };
#ifdef ENABLE_FALLOUT_VR
            action.trigger = [](Context&, const std::uint32_t frame, const bool isDown) {
                switch (wandKind()) {
                case WandKind::Oculus:
                    return pressWand(Wand::Secondary, STICK_CLICK, frame, isDown);
                case WandKind::WindowsMR:
                    return pressWand(Wand::Secondary, GRIP, frame, isDown);
                default:
                    // a Vive's wand sends a press of its pad as an event of its own
                    return false;
                }
            };
#endif
            return action;
        }

        ActionCase runToggle()
        {
            return { .action = Action::RunToggle,
                .key = "ToggleAlwaysRun",
                .measure =
                    [] {
                        return controlsData().running ? 1.0F : 0.0F;
                    },
                .undo =
                    [] {
                        controlsData().running = !controlsData().running;
                    } };
        }

        /**
         * The player's place along one line across the cell, which a walk in any direction but one changes.
         */
        float walked()
        {
            const auto& at = player().data.location;
            return at.x * 0.8F + at.y * 0.6F;
        }

        ActionCase autoMove()
        {
            return { .action = Action::AutoMove, .key = "AutoMove", .measure = walked, .least = 40.0F, .undo = [] {
                        controlsData().autoMove = false;
                    } };
        }

        ActionCase move()
        {
            ActionCase action{ .action = Action::Move, .key = "Forward", .measure = walked, .least = 5.0F, .arguments = { .x = 0.7F, .y = 0.7F }, .isHeld = true };
            action.pressFrames = 45;
#ifdef ENABLE_FALLOUT_VR
            action.trigger = [](Context&, const std::uint32_t frame, const bool isDown) {
                return pushStick(Wand::Secondary, RE::DIRECTION_VAL::kUp, frame, isDown);
            };
#endif
            return action;
        }

        ActionCase turn()
        {
            return { .action = Action::Turn,
                .measure =
                    [] {
                        return std::sin(player().data.angle.z);
                    },
                .least = 0.1F,
                .arguments = { .x = 1.0F },
                .isHeld = true };
        }

        ActionCase weapon()
        {
            return { .action = Action::Weapon,
                .key = "ReadyWeapon",
                .measure =
                    [] {
                        return player().GetWeaponMagicDrawn() ? 1.0F : 0.0F;
                    },
                .undo =
                    [] {
                        player().DrawWeaponMagicHands(false);
                    },
                .gun = Gun::Holstered };
        }

        ActionCase attack()
        {
            ActionCase action{ .action = Action::Attack,
                .key = "PrimaryAttack",
                .measure =
                    [] {
                        return player().GetAttackState(RE::BGSEquipIndex{ 0 }) != RE::ATTACK_STATE_ENUM::kNone ? 1.0F : 0.0F;
                    },
                .renew =
                    [] {
                        player().SetCurrentAmmoCount(RE::BGSEquipIndex{ 0 }, 6);
                    },
                .gun = Gun::Drawn };
#ifdef ENABLE_FALLOUT_VR
            action.trigger = [](Context&, const std::uint32_t frame, const bool isDown) {
                return pressWand(Wand::Primary, TRIGGER, frame, isDown);
            };
#endif
            return action;
        }

        /**
         * Judged by the gun's state: the rounds in the gun and in the bag stay the same number until the reload is done. Each try takes
         * rounds out of the gun, which has to have room for some.
         */
        ActionCase reload()
        {
            return { .action = Action::Reload,
                .key = "ReadyWeapon",
                .measure =
                    [] {
                        return player().gunState == RE::GUN_STATE::kReloading ? 1.0F : 0.0F;
                    },
                .renew =
                    [] {
                        player().SetCurrentAmmoCount(RE::BGSEquipIndex{ 0 }, 3);
                    },
                .gun = Gun::Drawn };
        }

        ActionCase light()
        {
            return { .action = Action::PipboyLight,
                .measure =
                    [] {
                        return player().IsPipboyLightOn() ? 1.0F : 0.0F;
                    },
                .undo =
                    [] {
                        actions::g_actionStarter.start(Action::PipboyLight, {});
                    } };
        }

        REBENCH_PROBE("R34", "block-jump", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "the jump key lifts the player, not while Jump is blocked, and again after" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, jump());
            });
        REBENCH_PROBE("R34", "start-jump", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = ACTION_FRAMES,
                .description = "Jump started without input lifts the player, with the game's own trigger blocked" },
            [](Context& ctx) -> Step {
                return startAction(ctx, jump());
            });
        REBENCH_PROBE("R34", "block-sneak", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = ACTION_FRAMES,
                .description = "the sneak key has the player sneak, not while Sneak is blocked, and again after" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, sneak());
            });
        REBENCH_PROBE("R34", "start-sneak", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "Sneak started without input has the player sneak" },
            [](Context& ctx) -> Step {
                return startAction(ctx, sneak());
            });
        REBENCH_PROBE("R34", "block-sprint", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = ACTION_FRAMES,
                .description = "the sprint key has a walking player's graph sprint, not while Sprint is blocked" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, sprint());
            });
        REBENCH_PROBE("R34", "start-sprint", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = ACTION_FRAMES,
                .description = "ToggleControllerSprint has a walking player's graph sprint, and ends it where GetWantSprinting says he is asked to" },
            [](Context& ctx) -> Step {
                return startAction(ctx, sprint());
            });
        REBENCH_PROBE("R34", "block-run-toggle", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = ACTION_FRAMES,
                .description = "the key for always running turns the controls' switch, not while it is blocked" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, runToggle());
            });
        REBENCH_PROBE("R34", "block-auto-move", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "the auto-move key has the player walk by himself, not while it is blocked" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, autoMove());
            });
        REBENCH_PROBE("R34", "start-auto-move", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "AutoMove started without input has the player walk" },
            [](Context& ctx) -> Step {
                return startAction(ctx, autoMove());
            });
        REBENCH_PROBE("R34", "block-move", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = ACTION_FRAMES,
                .description = "the forward key walks the player some steps, not while Move is blocked" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, move());
            });
        REBENCH_PROBE("R34", "start-move", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "the stick's values written after the game's handlers walk the player" },
            [](Context& ctx) -> Step {
                return startAction(ctx, move());
            });
        REBENCH_PROBE("R34", "start-turn", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "Turn held without input turns the player, on VR with his room" },
            [](Context& ctx) -> Step {
                return startAction(ctx, turn());
            });
        REBENCH_PROBE("R34", "block-weapon", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "the ready key draws the weapon, not while Weapon is blocked" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, weapon());
            });
        REBENCH_PROBE("R34", "start-weapon", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "Weapon started without input draws it" }, [](Context& ctx) -> Step {
                return startAction(ctx, weapon());
            });
        REBENCH_PROBE("R34", "block-attack", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = ACTION_FRAMES,
                .description = "the attack button puts the player in an attack state, not while Attack is blocked" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, attack());
            });
        REBENCH_PROBE("R34", "start-attack", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "Attack started without input puts the player in an attack state" },
            [](Context& ctx) -> Step {
                return startAction(ctx, attack());
            });
        REBENCH_PROBE("R34", "block-reload", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "the reload button reloads, not while Reload is blocked" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, reload());
            });
        REBENCH_PROBE("R34", "start-reload", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "Reload started without input reloads" }, [](Context& ctx) -> Step {
                return startAction(ctx, reload());
            });
        REBENCH_PROBE("R34", "start-light", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "PipboyLight started without input turns the light, and turns it back" },
            [](Context& ctx) -> Step {
                return startAction(ctx, light());
            });
    }
}
