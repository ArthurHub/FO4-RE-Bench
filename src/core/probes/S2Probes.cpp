// Slice S2: the math, filter, handle and counted pointer helpers, against the engine's own code and objects.

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        /**
         * The largest difference between two transforms, the translation's counted in hundredths of a game unit.
         */
        float difference(const RE::NiTransform& a, const RE::NiTransform& b)
        {
            float most = std::fabs(a.scale - b.scale);
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t column = 0; column < 3; ++column) {
                    most = std::max(most, std::fabs(a.rotate[row][column] - b.rotate[row][column]));
                }
                most = std::max(most, std::fabs(a.translate[row] - b.translate[row]) * 0.01f);
            }
            return most;
        }

        /**
         * The other matrix convention: what the composition would be if a row of rotate were not one of the node's axes.
         */
        RE::NiTransform composeOtherWay(const RE::NiTransform& parent, const RE::NiTransform& local)
        {
            RE::NiTransform result;
            result.rotate = parent.rotate * local.rotate;
            result.translate = parent.translate + parent.rotate * local.translate * parent.scale;
            result.scale = parent.scale * local.scale;
            return result;
        }

        struct SkeletonCount
        {
            int nodes = 0;
            // the nodes the two conventions differ for, which are the ones that prove anything
            int telling = 0;
            int ours = 0;
            int other = 0;
            int notEngine = 0;
            int notBack = 0;
            std::string firstWrong;
        };

        /**
         * Composes every node under a parent, and compares with the node's world transform and with the engine's operator.
         */
        void compareChildren(const RE::NiNode& parent, SkeletonCount& count, const int depth = 0)
        {
            constexpr float tolerance = 0.002f;
            using func_t = RE::NiTransform* (*)(const RE::NiTransform*, RE::NiTransform*, const RE::NiTransform&);
            static REL::Relocation<func_t> engineMultiply{ REL::RelocationID(739335, 2193970) };

            for (const auto& child : parent.GetRuntimeData().children) {
                if (!child || child->parent != &parent || depth > 64) {
                    continue;
                }
                const auto composed = parent.world * child->local;
                const auto otherWay = composeOtherWay(parent.world, child->local);
                ++count.nodes;
                if (difference(composed, otherWay) > 10.0f * tolerance) {
                    ++count.telling;
                    const bool right = difference(composed, child->world) < tolerance;
                    count.ours += right;
                    count.other += difference(otherWay, child->world) < tolerance;
                    if (!right && count.firstWrong.empty()) {
                        count.firstWrong = child->name.c_str();
                    }
                }
                RE::NiTransform engine;
                engineMultiply(&parent.world, &engine, child->local);
                count.notEngine += difference(composed, engine) >= tolerance;
                if (std::fabs(parent.world.scale) > 0.01f) {
                    count.notBack += difference(parent.world.Invert() * composed, child->local) >= tolerance;
                }
                if (const auto* node = child->IsNode()) {
                    compareChildren(*node, count, depth + 1);
                }
            }
        }

        /**
         * A name as the game's tables have it, for a compare: "CHARCONTROLLER" for "charController" and "CHAR CONTROLLER".
         */
        std::string plainName(const std::string_view name)
        {
            std::string result;
            for (const char c : name) {
                if (c != ' ' && c != '_') {
                    result += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                }
            }
            return result;
        }

        RE::bhkCharacterController* playerController()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* process = player ? player->currentProcess : nullptr;
            return process && process->middleHigh ? process->middleHigh->charController.get() : nullptr;
        }
    }

    // NiTransform's operators follow the engine's matrix order: parent.world * node.local is node.world over the player's
    // skeleton, where the other convention isn't, and the result is the engine's own operator's
    REBENCH_PROBE("S2", "transform-order", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "parent.world * node.local is node.world over the player's 3D, and equals the engine's NiTransform::operator*; Invert() takes it back",
        },
        [](Context& ctx) -> Step {
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D();
            const auto* node = root ? root->IsNode() : nullptr;
            if (!node) {
                return Step::fail("the player has no 3D");
            }
            SkeletonCount count;
            compareChildren(*node, count);
            ctx.note("root", node->name.c_str());
            ctx.note("nodes", std::format("{}, {} of them tell the two orders apart", count.nodes, count.telling));
            ctx.note("node.world", std::format("{} by the engine's order, {} by the other", count.ours, count.other));
            if (!count.firstWrong.empty()) {
                ctx.note("first that differs", count.firstWrong);
            }
            if (count.telling < 20) {
                return Step::fail("too few turned nodes to tell");
            }
            if (count.notEngine > 0) {
                return Step::fail(std::format("{} nodes differ from the engine's operator", count.notEngine));
            }
            if (count.notBack > 0) {
                return Step::fail(std::format("the inverse doesn't take {} nodes back", count.notBack));
            }
            // a few nodes are placed by something else than their parent: physics, the flattened bone tree, a mod
            if (count.ours * 10 < count.telling * 8 || count.other * 10 > count.telling) {
                return Step::fail("node.world is not parent.world * node.local");
            }
            return Step::pass(std::format("{} of {} nodes", count.ours, count.telling));
        });

    // The library's Havok scale is the game's own pair. Both are data the engine reads: on 1.10.163 and VR one of them
    // is worked out at startup, so only a running game has it
    REBENCH_PROBE("S2", "havok-scale", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "HK_TO_BS_SCALE and BS_TO_HK_SCALE equal the game's own pair of factors",
        },
        [](Context& ctx) -> Step {
            static REL::Relocation<const float*> toGame{ REL::RelocationID(586337, 2335378) };
            static REL::Relocation<const float*> toHavok{ REL::RelocationID(1509403, 2332645) };
            ctx.note("Havok to game", std::format("{}", *toGame));
            ctx.note("game to Havok", std::format("{}", *toHavok));
            if (!RE::NiFloatEqual(*toGame, RE::HK_TO_BS_SCALE, 0.00002f)) {
                return Step::fail("the Havok to game factor differs");
            }
            if (!RE::NiFloatEqual(*toHavok, RE::BS_TO_HK_SCALE, 0.00000001f)) {
                return Step::fail("the game to Havok factor differs");
            }
            return Step::pass();
        });

    // The player's controller stands, in Havok's units, where the player's reference is in the game's
    REBENCH_PROBE("S2", "havok-position", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the position of the player's character controller, through HK_TO_NI, is the player's position",
        },
        [](Context& ctx) -> Step {
            const auto* controller = playerController();
            if (!controller) {
                return Step::fail("the player has no character controller");
            }
            RE::hkVector4f havok;
            controller->GetPositionImpl(havok, false);
            const auto position = RE::HK_TO_NI<RE::NiPoint3>(havok);
            const auto player = RE::PlayerCharacter::GetSingleton()->GetPosition();
            const float distance = std::hypot(position.x - player.x, position.y - player.y);
            ctx.note("controller", std::format("{}", position));
            ctx.note("player", std::format("{}", player));
            // far from the origin this also tells the exact factor from a rounded 70
            ctx.note("off by", std::format("{:.2f} units, {:.2f} by a factor of 70", distance, std::hypot(havok.x * 70.0f - player.x, havok.y * 70.0f - player.y)));
            return distance < 64.0f && std::fabs(position.z - player.z) < 192.0f ? Step::pass() : Step::fail("the controller is somewhere else");
        });

    // COL_LAYER and BIPED_PART number what the game's own name tables number
    REBENCH_PROBE("S2", "collision-names", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "the names of COL_LAYER and BIPED_PART are the game's collision name tables'",
        },
        [](Context& ctx) -> Step {
            static REL::Relocation<const char* const*> layers{ REL::RelocationID(1355222, 2666840) };
            static REL::Relocation<const char* const*> parts{ REL::RelocationID(809874, 2666841) };
            constexpr auto count = std::to_underlying(RE::COL_LAYER::kNumFilterLayers);
            for (std::uint32_t i = 0; i < count; ++i) {
                const std::string_view name = layers.get()[i];
                if (plainName(name) != plainName(RE::CollisionLayers::GetName(i))) {
                    return Step::fail(std::format("layer {} is {}, not {}", i, name, RE::CollisionLayers::GetName(i)));
                }
            }
            constexpr std::pair<RE::BIPED_PART, std::string_view> expected[] = {
                { RE::BIPED_PART::kOther, "OTHER" },
                { RE::BIPED_PART::kHead, "HEAD" },
                { RE::BIPED_PART::kLHand, "LHAND" },
                { RE::BIPED_PART::kRFoot, "RFOOT" },
                { RE::BIPED_PART::kWeapon, "WEAPON" },
                { RE::BIPED_PART::kAddonArm, "ADDONARM" },
                { RE::BIPED_PART::kAddonLeg, "ADDONLEG" },
            };
            for (const auto& [part, name] : expected) {
                const std::string_view game = parts.get()[std::to_underlying(part)];
                if (game != name) {
                    return Step::fail(std::format("part {} is {}, not {}", std::to_underlying(part), game, name));
                }
            }
            ctx.note("layers", std::to_string(count));
            return Step::pass();
        });

    // The player's own body is on the character controllers' layer, in a group, and collides: read with CFilter from the
    // word the engine's getter gives
    REBENCH_PROBE("S2", "player-layer", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the filter word of the player's character controller reads as the charController layer, in a system group, colliding",
        },
        [](Context& ctx) -> Step {
            const auto* controller = playerController();
            if (!controller) {
                return Step::fail("the player has no character controller");
            }
            // the engine returns the word through a hidden pointer
            using func_t = RE::CFilter* (*)(const RE::bhkNPCollisionObject*, RE::CFilter*);
            static REL::Relocation<func_t> getFilter{ REL::RelocationID(229984, 2277949) };
            RE::CFilter filter{ 0 };
            getFilter(controller, &filter);
            const auto rtti = re::rttiName(controller);
            ctx.note("controller", rtti ? rtti->name : "no object");
            ctx.note("word", std::format("{:08X}", filter.filter));
            ctx.note("layer", RE::CollisionLayers::GetName(filter.filter));
            ctx.note("part, group", std::format("{}, {}", std::to_underlying(filter.GetBipedPart()), filter.GetSystemGroup()));
            ctx.note("linked group", filter.QLinkedGroup() ? "yes" : "no");
            if (filter.GetCollisionLayer() != RE::COL_LAYER::kCharController) {
                return Step::fail("another layer");
            }
            if (filter.GetSystemGroup() == 0) {
                return Step::fail("no system group");
            }
            return Step::pass(filter.QNoCollision() ? "the player doesn't collide now (tcl?)" : "");
        });

    // A handle gives its object through each of the ways to it, and nothing when it is empty
    REBENCH_PROBE("S2", "pointer-handle", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the player's handle gives the player through *, -> and GetSmartPointer; an empty handle gives null",
        },
        [](Context& ctx) -> Step {
            using Manager = RE::BSPointerHandleManagerInterface<RE::TESObjectREFR>;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const RE::ObjectRefHandle handle{ player };
            if (!handle) {
                return Step::fail("the player has no handle");
            }
            ctx.note("handle", std::format("{:08X}", handle.native_handle()));
            const auto pointer = Manager::GetSmartPointer(handle);
            const auto rtti = re::rttiName(pointer.get());
            if (!rtti || rtti->name != "PlayerCharacter") {
                return Step::fail("GetSmartPointer gives " + (rtti ? rtti->name : "no object"));
            }
            if (pointer.get() != player || (*handle).get() != player || handle->GetFormID() != 0x14) {
                return Step::fail("not the player");
            }
            if (Manager::GetSmartPointer(RE::ObjectRefHandle{})) {
                return Step::fail("an empty handle gives an object");
            }
            return Step::pass();
        });

    // hkRefPtr counts as the engine does: a copy of the player's shape pointer adds one reference, and takes it back
    REBENCH_PROBE("S2", "havok-pointer", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "a copy of the hkRefPtr to the player's collision shape adds one to the shape's reference count, and gives it back",
        },
        [](Context& ctx) -> Step {
            const auto* controller = playerController();
            if (!controller) {
                return Step::fail("the player has no character controller");
            }
            const auto& shape = controller->shapes[0] ? controller->shapes[0] : controller->shapes[1];
            const auto rtti = re::rttiName(shape.get());
            if (!rtti || !rtti->name.starts_with("hknp") || !rtti->name.contains("Shape")) {
                return Step::fail("the controller's shape is " + (rtti ? rtti->name : "no object"));
            }
            const auto before = shape->GetReferenceCount();
            ctx.note("shape", std::format("{}, {} references, size {}", rtti->name, before, shape->GetMemorySize()));
            if (shape->GetMemorySize() == 0) {
                return Step::fail("the shape is not counted");
            }
            std::uint16_t during = 0;
            {
                const RE::hkRefPtr<RE::hknpShape> copy{ shape };
                during = copy->GetReferenceCount();
            }
            const auto after = shape->GetReferenceCount();
            return before > 0 && during == before + 1 && after == before ? Step::pass() : Step::fail(std::format("{}, then {}, then {}", before, during, after));
        });
}
