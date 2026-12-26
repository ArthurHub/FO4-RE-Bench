// Round 24 (R24), VR only: the headset's rotation in the world, against the node and the two eyes the engine turns by it.

#include <cmath>
#include <cstdint>
#include <format>
#include <string>

#include "RE/Bethesda/VRWorldData.h"
#include "RE/NetImmerse/NiCamera.h"

#include "core/probe/Probe.h"

namespace re_bench::probe::r24_headset
{
    namespace
    {
        /**
         * The largest difference between two rotations' entries.
         */
        float difference(const RE::NiMatrix3& a_one, const RE::NiMatrix3& a_other)
        {
            float most = 0.0F;
            for (int row = 0; row < 3; ++row) {
                for (int column = 0; column < 3; ++column) {
                    most = (std::max)(most, std::abs(a_one.entry[row][column] - a_other.entry[row][column]));
                }
            }
            return most;
        }

        /**
         * How far the line from the left eye to the right one, as the world's camera has the two, lies along a rotation's
         * first row (the right of what it turns): 1 for the same direction, 0 across it. Below -1 with no two eyes.
         */
        float eyesAlong(const RE::NiMatrix3& a_rotation, float& a_apart)
        {
            const auto* camera = RE::Main::WorldRootCamera();
            a_apart = 0.0F;
            if (!camera || camera->numViews < 2 || camera->viewPositions.size() < 2) {
                return -2.0F;
            }
            const auto between = camera->viewPositions[1] - camera->viewPositions[0];
            a_apart = std::sqrt(between.x * between.x + between.y * between.y + between.z * between.z);
            if (a_apart < 0.01F) {
                return -2.0F;
            }
            return (between.x * a_rotation.entry[0][0] + between.y * a_rotation.entry[0][1] + between.z * a_rotation.entry[0][2]) / a_apart;
        }

        struct Run
        {
            std::uint32_t phase = 0;
            std::uint64_t since = 0;
            float yaw = 0.0F;
            RE::NiMatrix3 worldNode;
            RE::NiMatrix3 before;
        };

        constexpr float TURN = 0.5F;

        /**
         * One look at the rotation: what is wrong with it, or nothing.
         */
        std::string look(Context& ctx, const std::string& a_when)
        {
            const auto rotation = RE::VRWorldData::GetSingleton()->GetHmdRotation();
            const auto& nodes = RE::PlayerCharacter::GetSingleton()->vrNodes;
            const float fromNode = difference(rotation, nodes.hmdNode->local.rotate);
            float apart = 0.0F;
            const float along = eyesAlong(rotation, apart);
            float none = 0.0F;
            const float alongWorldNode = eyesAlong(nodes.playerWorldNode->world.rotate, none);
            ctx.note(a_when,
                std::format("HMDNode differs by {:.4f}; the eyes, {:.3f} apart, lie along it {:.4f}, along PlayerWorldNode {:.4f}", fromNode, apart, along, alongWorldNode));
            if (fromNode > 0.05F) {
                return "HMDNode isn't turned by the headset's rotation";
            }
            return along < -1.0F ? "the world's camera has no two eyes" : along < 0.99F ? "the eyes aren't set apart along the headset's rotation" : "";
        }

        Step headset(Context& ctx)
        {
            auto& run = ctx.state<Run>();
            auto* world = RE::VRWorldData::GetSingleton();
            const auto& nodes = RE::PlayerCharacter::GetSingleton()->vrNodes;
            if (!world || !nodes.hmdNode || !nodes.playerWorldNode) {
                return Step::skip("the VR world data or the player's nodes aren't there");
            }
            const auto waited = ctx.frame() - run.since;
            if (run.phase == 0) {
                if (const auto wrong = look(ctx, "as it is"); !wrong.empty()) {
                    return Step::fail(wrong);
                }
                run.yaw = world->GetYaw();
                run.worldNode = nodes.playerWorldNode->world.rotate;
                run.before = world->GetHmdRotation();
                world->SetYaw(run.yaw + TURN);
                run.phase = 1;
                run.since = ctx.frame();
                return Step::next();
            }
            if (waited < 5) {
                return Step::next();
            }
            if (run.phase == 1) {
                const auto wrong = look(ctx, "the room turned");
                const auto rotation = world->GetHmdRotation();
                const float turned = difference(rotation, run.before);
                ctx.note("turn",
                    std::format("the rotation differs by {:.3f}, PlayerWorldNode's by {:.3f}", turned, difference(nodes.playerWorldNode->world.rotate, run.worldNode)));
                world->SetYaw(run.yaw);
                run.phase = 2;
                run.since = ctx.frame();
                if (!wrong.empty()) {
                    return Step::fail(wrong);
                }
                // half a radian moves an entry of a level rotation by at least 0.12
                return turned > 0.1F ? Step::next() : Step::fail("the headset's rotation doesn't turn with the room");
            }
            const auto wrong = look(ctx, "turned back");
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }
    }

    REBENCH_PROBE("R24", "headset-rotation", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "the headset's rotation against HMDNode's and the line between the eyes, before and after the room is turned by half a radian and back",
        },
        [](Context& ctx) -> Step {
            return headset(ctx);
        });
}
