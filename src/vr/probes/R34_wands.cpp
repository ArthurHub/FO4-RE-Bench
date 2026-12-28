// Round 34 (R34), VR: two actions of the player's blocked for the wands' own buttons, which a key starts in the same handler too.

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

        REBENCH_PROBE("R34", "block-wand-jump", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = ACTION_FRAMES,
                .description = "the wand's own jump, a trigger or the stick by its kind, lifts the player, not while Jump is blocked, and again after" },
            [](Context& ctx) -> Step {
                return blockAction(ctx,
                    { .action = Action::Jump,
                        .measure =
                            [] {
                                return player().data.location.z;
                            },
                        .least = 12.0F,
                        .trigger =
                            [](Context&, const std::uint32_t frame, const bool isDown) {
                                return wandKind() == WandKind::Lighthouse ? pressWand(Wand::Secondary, TRIGGER, frame, isDown)
                                                                          : pushStick(Wand::Primary, RE::DIRECTION_VAL::kUp, frame, isDown);
                            } });
            });
        REBENCH_PROBE("R34", "block-wand-reload", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = ACTION_FRAMES,
                .description = "the primary wand's grip reloads, not while Reload is blocked, and again after" },
            [](Context& ctx) -> Step {
                return blockAction(ctx,
                    { .action = Action::Reload,
                        .measure =
                            [] {
                                return player().gunState == RE::GUN_STATE::kReloading ? 1.0F : 0.0F;
                            },
                        .trigger =
                            [](Context&, const std::uint32_t frame, const bool isDown) {
                                return pressWand(Wand::Primary, GRIP, frame, isDown);
                            },
                        .renew =
                            [] {
                                player().SetCurrentAmmoCount(RE::BGSEquipIndex{ 0 }, 3);
                            },
                        .gun = Gun::Drawn });
            });
    }
}
