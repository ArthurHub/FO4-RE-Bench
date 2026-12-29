// A probe of what a hand holds in VR: a thing of the probe's own grabbed by one hand and then by the other, read in the player's record of
// each hand.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>

#include "RE/Bethesda/PlayerCharacter.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_hands
{
    namespace
    {
        using namespace r38;

        /**
         * What the player keeps of one hand's grab: *read* in CreateHandMouseSpring (VR 0xF19250), which writes the handle at +0, the grab's
         * type at +8 and the distance at +0xC, for the primary hand at player+0x9E0 and for the other at +0xA30.
         */
        struct HandGrab
        {
            RE::ObjectRefHandle held;
            std::int32_t type = 0;
            float distance = 0.0F;
        };

        HandGrab grabOf(const RE::PlayerCharacter& a_player, const std::uint32_t a_hand)
        {
            constexpr std::size_t OTHER_HAND = 0x50;
            const auto* bytes = &a_player.vrPlayerStateMid[a_hand == a_player.vrState.primaryWandHand ? 0 : OTHER_HAND];
            HandGrab grab;
            std::memcpy(&grab.held, bytes, sizeof(grab.held));
            std::memcpy(&grab.type, bytes + 0x8, sizeof(grab.type));
            std::memcpy(&grab.distance, bytes + 0xC, sizeof(grab.distance));
            return grab;
        }

        /**
         * A light misc item with a model, as the form IDs come; its collision shows only once it is placed.
         */
        RE::TESFormID lightThing(std::uint32_t a_skip)
        {
            for (const auto* misc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                if (!misc || !misc->componentData || misc->componentData->empty() || std::strlen(misc->GetModel()) == 0) {
                    continue;
                }
                const auto& bounds = misc->boundData;
                const auto sides = { bounds.boundMax.x - bounds.boundMin.x, bounds.boundMax.y - bounds.boundMin.y, bounds.boundMax.z - bounds.boundMin.z };
                const bool isSmall = std::ranges::all_of(sides, [](const auto side) {
                    return side >= 8 && side <= 40;
                });
                if (isSmall && a_skip-- == 0) {
                    return misc->GetFormID();
                }
            }
            return 0;
        }

        struct HandsRun
        {
            Phase phase;
            Tally tally;
            RE::ObjectRefHandle thing;
            std::uint32_t tries = 0;
        };

        Step hands(Context& ctx)
        {
            constexpr std::uint32_t MOST_TRIES = 5;
            constexpr auto CREATE = "PlayerCharacter::CreateHandMouseSpring";
            auto& run = ctx.state<HandsRun>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (run.phase.at == 0) {
                for (const std::uint32_t hand : { 0U, 1U }) {
                    if (grabOf(player, hand).held) {
                        return Step::skip("a hand already holds something");
                    }
                }
                run.thing = d_common::placeSettler(ctx, lightThing(run.tries));
                return run.thing ? run.phase.to(ctx, 1) : Step::fail("no light thing was placed");
            }
            const auto thing = run.thing.get();
            auto* root = thing ? thing->Get3D() : nullptr;
            if (!root || !root->collisionObject || run.phase.waited(ctx) < 20) {
                if (run.phase.waited(ctx) < 120) {
                    return Step::next();
                }
                // one without collision can't be held: the next one
                d_common::removeSettler(ctx, run.thing);
                return ++run.tries < MOST_TRIES ? run.phase.to(ctx, 0) : Step::skip("none of the placed things got collision");
            }
            // both hands in turn, each with another type. Hand and reference swapped, the hand unread, or the type in the wrong register leave the
            // hand's record without what was asked for, or change the other hand's. The distance it is given counts only without a node: with
            // one it is measured, for a normal grab from the hand to the point, so a point far away has to show.
            const std::array asked{ std::tuple{ 0U, RE::PlayerCharacter::GrabbingType::kNormal, 5.0F }, std::tuple{ 1U, RE::PlayerCharacter::GrabbingType::kTelekinesis, 93.0F } };
            const auto point = player.data.location + RE::NiPoint3(1000.0F, 0.0F, 0.0F);
            for (const auto& [hand, type, distance] : asked) {
                const bool answer = player.CreateHandMouseSpring(hand, thing.get(), type, distance, root, point);
                const auto own = grabOf(player, hand);
                const auto other = grabOf(player, 1 - hand);
                player.DestroyHandMouseSprings(hand);
                const bool isReleased = !grabOf(player, hand).held;
                const bool holds = answer && own.held == run.thing && own.type == static_cast<std::int32_t>(type) &&
                                   (type != RE::PlayerCharacter::GrabbingType::kNormal || std::abs(own.distance - 1000.0F) < 200.0F);
                run.tally.check(CREATE, holds && !other.held && isReleased, [&] {
                    return std::format("hand {}: answers {}, holds the thing {} by type {} at {:.1f} (asked {}), the other hand holds something {}, let go after {}",
                        hand,
                        answer,
                        own.held == run.thing,
                        own.type,
                        own.distance,
                        static_cast<std::int32_t>(type),
                        static_cast<bool>(other.held),
                        isReleased);
                });
            }
            // no reference, nothing to hold: the "no" of the answer
            run.tally.check(CREATE, !player.CreateHandMouseSpring(0, nullptr, RE::PlayerCharacter::GrabbingType::kNormal, 71.0F, nullptr, thing->data.location), [] {
                return std::string("answers true without a reference");
            });
            d_common::removeSettler(ctx, run.thing);
            return run.tally.result(ctx);
        }

        REBENCH_PROBE("R38", "hands-grab", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 800,
                .description = "a light thing of the probe's own held by each hand in turn: the handle, the type and a measured distance in the player's record of that hand, and "
                               "the other hand's left alone",
            },
            [](Context& ctx) -> Step {
                return hands(ctx);
            });
    }
}
