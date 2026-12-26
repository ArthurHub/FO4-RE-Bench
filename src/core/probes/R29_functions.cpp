// Round 29: the functions it bound, each held against something else: the motions' against vector maths, the contact
// jacobian's against what the bodies then do, the game's against what the player and the scene are.

#include "R29_lab.h"

#include "RE/Havok/hknpContactJacobian.h"

namespace re_bench::probe::r29
{
    namespace
    {
        namespace jacobian = RE::hknpContactJacobianUtil;

        std::string text(const RE::hkVector4f& a_vector)
        {
            return std::format("{:.4f} {:.4f} {:.4f}", a_vector.x, a_vector.y, a_vector.z);
        }

        RE::hkVector4f cross(const RE::hkVector4f& a_left, const RE::hkVector4f& a_right)
        {
            return { a_left.y * a_right.z - a_left.z * a_right.y, a_left.z * a_right.x - a_left.x * a_right.z, a_left.x * a_right.y - a_left.y * a_right.x };
        }

        bool areNear(const RE::hkVector4f& a_left, const RE::hkVector4f& a_right, const float a_epsilon = 0.01F)
        {
            return lengthOf(minus(a_left, a_right)) < a_epsilon;
        }

        /**
         * A body ID's slot that has a body.
         */
        bool isInUse(const RE::hknpWorld& a_world, const RE::hknpBodyId a_body)
        {
            constexpr auto KINDS = std::to_underlying(RE::hknpCollisionFlagsEnum::kIsStatic) | std::to_underlying(RE::hknpCollisionFlagsEnum::kIsDynamic);
            return (a_world.GetBody(a_body).flags & KINDS) != 0;
        }

        struct Checks
        {
            std::string wrong;
            int count = 0;

            void operator()(const bool a_right, const std::string_view a_what)
            {
                ++count;
                if (!a_right) {
                    wrong += std::string(a_what) + "; ";
                }
            }

            [[nodiscard]] Step result() const
            {
                return wrong.empty() ? Step::pass(std::format("{} checks", count)) : Step::fail(wrong);
            }
        };

        /**
         * A turned box: velocities set and read in the world's axes, at a point, and taken back after half a step.
         */
        Step motions(Context& ctx)
        {
            Lab lab(Setting{ .name = "game 1/60" });
            const auto box = lab.addBox({ 1.0F, 2.0F, 10.0F }, { 0.1F, 0.2F, 0.4F }, 2.0F);
            if (!lab.ready()) {
                return Step::skip("no world of the probe's own");
            }
            auto& world = lab.world();
            RE::hkVector4f linear{ 0.0F, 0.0F, 0.0F };
            RE::hkVector4f angular{ 3.0F, 1.0F, 2.0F };
            world.SetBodyVelocity(box, linear, angular);
            for (int i = 0; i < 15; ++i) {
                lab.step(); // so that its axes aren't the world's
            }
            Checks check;
            auto& motion = *world.GetBodyMotion(box);

            RE::hkVector4f read{};
            const RE::hkVector4f spin{ -1.0F, 2.5F, 0.5F };
            motion.SetAngularVelocity(spin);
            motion.GetAngularVelocity(read);
            ctx.note("the angular velocity", std::format("in the world {}, the member {}", text(read), text(motion.angularVelocity)));
            check(areNear(read, spin), "GetAngularVelocity doesn't give what SetAngularVelocity set");
            check(isNear(lengthOf(motion.angularVelocity), lengthOf(spin), 0.01F), "the member isn't the same velocity in other axes");

            const RE::hkVector4f point{ motion.position.x + 0.2F, motion.position.y - 0.1F, motion.position.z + 0.3F };
            const RE::hkVector4f arm = minus(point, motion.position);
            const RE::hkVector4f wanted{ 1.0F, -2.0F, 0.5F };
            motion.SetVelocities(wanted, spin, point);
            const RE::hkVector4f turned = cross(spin, arm);
            const RE::hkVector4f atPoint{ motion.linearVelocity.x + turned.x, motion.linearVelocity.y + turned.y, motion.linearVelocity.z + turned.z };
            check(areNear(atPoint, wanted), "SetVelocities: the point moves with " + text(atPoint));

            const RE::hkVector4f other{ -0.5F, 1.0F, 2.0F };
            motion.SetPointVelocity(other, point);
            motion.GetAngularVelocity(read);
            const RE::hkVector4f after = cross(read, arm);
            const RE::hkVector4f moved{ motion.linearVelocity.x + after.x, motion.linearVelocity.y + after.y, motion.linearVelocity.z + after.z };
            ctx.note("the point's velocity", std::format("asked for {}, got {}", text(other), text(moved)));
            check(areNear(moved, other, 0.05F), "SetPointVelocity: the point moves otherwise");

            // the inverse inertia in the world's axes keeps the sum of its diagonal, and is symmetric
            RE::hkMatrix3f inverse{};
            motion.GetInverseInertiaWorld(inverse);
            float trace = 0.0F;
            for (std::size_t i = 0; i < 3; ++i) {
                const auto bits = static_cast<std::int32_t>(motion.packedInverseInertia[i]) << 16;
                trace += std::bit_cast<float>(bits);
            }
            const float found = inverse.col[0].x + inverse.col[1].y + inverse.col[2].z;
            ctx.note("the inverse inertia", std::format("its diagonal's sum {:.3f}, the members' {:.3f}", found, trace));
            check(std::abs(found - trace) < 0.02F * trace, "GetInverseInertiaWorld has another trace than the packed members");
            check(isNear(inverse.col[0].y, inverse.col[1].x, 0.01F * trace), "GetInverseInertiaWorld isn't symmetric");

            RE::hkMatrix3f mass{};
            motion.BuildEffMassMatrixAt(motion.position, mass);
            check(isNear(mass.col[0].x, 2.0F, 0.02F) && isNear(mass.col[0].y, 0.0F, 0.02F), std::format("BuildEffMassMatrixAt its centre isn't its mass: {:.3f}", mass.col[0].x));

            // half of the last step is taken back
            world.SetBodyVelocity(box, linear, angular);
            lab.step();
            const auto before = lab.at(box);
            const auto beforeSpeed = world.GetBodyMotion(box)->previousStepLinearVelocity;
            world.ReintegrateBody(box, 0.5F);
            const auto back = minus(before, lab.at(box));
            const RE::hkVector4f half{ beforeSpeed.x * STEP / 2.0F, beforeSpeed.y * STEP / 2.0F, beforeSpeed.z * STEP / 2.0F };
            ctx.note("half a step back", std::format("{}, by its speed {}", text(back), text(half)));
            check(lengthOf(half) > 0.00001F && areNear(back, half, 0.0005F), "ReintegrateBody doesn't take half of the step back");
            world.UpdateBodyCollisionCaches(box);
            lab.step();
            check(isInUse(world, box), "the body is gone after UpdateBodyCollisionCaches");
            return check.result();
        }

        /**
         * The mass of a ball, a box and a capsule against the formulas.
         */
        Step shapeMass(Context& ctx)
        {
            Checks check;
            RE::hknpShape::MassConfig config;
            config.inertiaFactor = 1.0F;
            config.massOrNegativeDensity = 5.0F;
            constexpr float PI = 3.14159265F;
            RE::hkDiagonalizedMassProperties found{};
            const RE::hkVector4f centre{ 1.0F, 2.0F, 3.0F };
            check(RE::hknpShapeUtil::BuildSphereMassProperties(config, centre, 0.5F, found) == RE::hkResultEnum::kSuccess, "the ball's failed");
            ctx.note("ball", std::format("volume {:.4f}, mass {:.3f}, inertia {}", found.volume, found.mass, text(found.inertiaTensor)));
            check(isNear(found.volume, 4.0F / 3.0F * PI * 0.125F) && isNear(found.mass, 5.0F) && isNear(found.inertiaTensor.x, 0.4F * 5.0F * 0.25F) &&
                      areNear(found.centerOfMass, centre),
                "the ball's mass");
            RE::hkAabb box{};
            box.min = { 0.0F, 0.0F, 0.0F };
            box.max = { 1.0F, 2.0F, 3.0F };
            check(RE::hknpShapeUtil::BuildAabbMassProperties(config, box, found) == RE::hkResultEnum::kSuccess, "the box's failed");
            ctx.note("box", std::format("volume {:.4f}, mass {:.3f}, inertia {}", found.volume, found.mass, text(found.inertiaTensor)));
            check(isNear(found.volume, 6.0F) && areNear(found.centerOfMass, { 0.5F, 1.0F, 1.5F }) && isNear(found.inertiaTensor.x, 5.0F / 12.0F * 13.0F, 0.02F), "the box's mass");
            check(RE::hknpShapeUtil::BuildCapsuleMassProperties(config, { 0.0F, 0.0F, -1.0F }, { 0.0F, 0.0F, 1.0F }, 0.5F, found) == RE::hkResultEnum::kSuccess,
                "the capsule's failed");
            ctx.note("capsule", std::format("volume {:.4f}, mass {:.3f}", found.volume, found.mass));
            check(isNear(found.volume, PI * 0.25F * 2.0F + 4.0F / 3.0F * PI * 0.125F, 0.01F) && isNear(found.mass, 5.0F), "the capsule's mass");
            const std::array<RE::hkVector4f, 8> corners{ { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 1, 1, 0 }, { 0, 0, 1 }, { 1, 0, 1 }, { 0, 1, 1 }, { 1, 1, 1 } } };
            check(RE::hknpShapeUtil::BuildHullMassProperties(config, corners.data(), 8, 0.0F, found) == RE::hkResultEnum::kSuccess, "the hull's failed");
            ctx.note("hull", std::format("volume {:.4f}, middle {}", found.volume, text(found.centerOfMass)));
            check(isNear(found.volume, 1.0F, 0.01F) && areNear(found.centerOfMass, { 0.5F, 0.5F, 0.5F }), "the hull's mass");
            return check.result();
        }

        // ---- the contact jacobian

        enum class Change
        {
            kNone,
            kDisable,
            kNoFriction,
            kScaled,
            kSticky,
            kNoPush,
            kSoft,
            kBelt
        };

        /**
         * What the probe's modifier does to the contacts of its world, and what it saw of them. One world at a time, on this thread.
         */
        struct Contact
        {
            Change change = Change::kNone;
            RE::hknpContactSolverType::Enum type{};
            std::uint32_t calls = 0;
            std::int32_t points = 0;
            std::array<std::uint32_t, 2> bodies{};
            float normalZ = 0.0F;
            const RE::hknpWorld* world = nullptr;
            RE::hkVector4f touch{}; // the first point
            float touchDistance = 0.0F;
            std::uint32_t scaled = 0; // how often the friction had rows
            std::string wrong;
        };

        Contact g_contact;

        /**
         * Halves the friction's masses and empties its speeds, and looks at every row; without rows there is nothing to do.
         */
        void scaleFriction(RE::hknpContactSolverType::Enum a_type, RE::hknpContactJacobian* a_jacobian, RE::hknpStreamContactJacobian::Friction& a_rows)
        {
            const auto before = a_rows;
            jacobian::ScaleFriction(a_type, a_jacobian, 0.5F, 0.0F);
            const bool isScaled = isNear(a_rows.slides[0].effectiveMassCopy, before.slides[0].effectiveMassCopy / 2.0F) &&
                                  isNear(a_rows.slides[1].effectiveMassCopy, before.slides[1].effectiveMassCopy / 2.0F) &&
                                  isNear(a_rows.twistEffectiveMass, before.twistEffectiveMass / 2.0F) && isNear(a_rows.slides[0].rhs, 0.0F) && isNear(a_rows.slides[1].rhs, 0.0F) &&
                                  isNear(a_rows.twistRhs, 0.0F);
            const bool isLeft = isNear(a_rows.slides[0].effectiveMass, before.slides[0].effectiveMass) && isNear(a_rows.maxImpulse, before.maxImpulse);
            if (!isScaled || !isLeft) {
                g_contact.wrong = "ScaleFriction changes other rows; ";
            }
            ++g_contact.scaled;
        }

        void onJacobian(const RE::hknpSolverInfo& a_solverInfo, RE::hknpContactJacobian* a_jacobian)
        {
            ++g_contact.calls;
            const auto type = g_contact.type;
            auto* stream = reinterpret_cast<RE::hknpStreamContactJacobian*>(a_jacobian);
            auto* friction = type == RE::hknpContactSolverType::Enum::kStream ? stream->GetFriction() : nullptr;
            g_contact.points = jacobian::GetNumContactPoints(type, a_jacobian);
            g_contact.bodies = { jacobian::GetBodyIdA(type, a_jacobian).value, jacobian::GetBodyIdB(type, a_jacobian).value };
            g_contact.normalZ = stream->normal.z;
            if (type == RE::hknpContactSolverType::Enum::kStream) {
                if (stream->numPoints != g_contact.points || stream->bodyIds[0].value != g_contact.bodies[0] || stream->bodyIds[1].value != g_contact.bodies[1]) {
                    g_contact.wrong = "the jacobian's members aren't what its functions read; ";
                }
                for (std::int32_t i = 0; i < g_contact.points; ++i) {
                    if (jacobian::AccessPointRhs(type, a_jacobian, i) != &stream->GetPoints()[i].rhs ||
                        jacobian::AccessPointEffectiveMass(type, a_jacobian, i) != &stream->GetPoints()[i].effectiveMass) {
                        g_contact.wrong = "a point isn't where its functions find it; ";
                    }
                }
            }
            const auto motionOf = [](const std::uint32_t a_body) -> const RE::hknpMotion& {
                return g_contact.world->GetMotionArray()[g_contact.world->GetBody(RE::hknpBodyId{ a_body }).motionIndex];
            };
            RE::hkcdManifold4 manifold{};
            jacobian::CalculateContactPointsPosition(type, a_jacobian, a_solverInfo, motionOf(g_contact.bodies[0]), motionOf(g_contact.bodies[1]), &manifold);
            g_contact.touch = manifold.positions[0];
            g_contact.touchDistance = manifold.distances[0];
            switch (g_contact.change) {
            case Change::kDisable:
                jacobian::DisableContacts(type, a_jacobian);
                break;
            case Change::kNoFriction:
                if (friction) {
                    friction->maxImpulse = 0.0F;
                }
                break;
            case Change::kScaled:
                if (friction) {
                    scaleFriction(type, a_jacobian, *friction);
                }
                break;
            case Change::kSticky:
                if (type == RE::hknpContactSolverType::Enum::kStream) {
                    constexpr std::uint8_t STICKY = RE::hknpStreamContactJacobian::kSticky;
                    jacobian::EnableStickiness(type, a_jacobian, true);
                    const bool isOn = (stream->flags & STICKY) != 0;
                    jacobian::EnableStickiness(type, a_jacobian, false);
                    g_contact.wrong = isOn && (stream->flags & STICKY) == 0 ? "" : "EnableStickiness doesn't change the flag; ";
                    ++g_contact.scaled;
                }
                break;
            case Change::kNoPush:
                jacobian::ScalePenetrations(type, a_jacobian, 0.0F);
                break;
            case Change::kSoft:
                jacobian::ScaleEffectiveMass(type, a_jacobian, 0.02F);
                break;
            case Change::kBelt:
                jacobian::SetSurfaceVelocity(type, a_jacobian, a_solverInfo, { 1.0F, 0.0F, 0.0F }, { 0.0F, 0.0F, 0.0F });
                break;
            default:
                break;
            }
        }

        /**
         * A modifier as a mod writes one: it derives from the engine's class and overrides what it asks for.
         */
        class ContactModifier final : public RE::hknpModifier
        {
        public:
            std::uint32_t GetCallbackMask() override
            {
                using Callback = RE::hknpModifierManager::Callback;
                return 1U << std::to_underlying(Callback::kPostContactJacobianSetup) | 1U << std::to_underlying(Callback::kPostContactJacobianReused);
            }

            void PostContactJacobianSetup(RE::hknpSimulationThreadContext&, const RE::hknpSolverInfo& a_solverInfo, RE::hknpCdBodyBase&, RE::hknpCdBodyBase&,
                RE::hknpManifoldCollisionCache*, RE::hknpManifold*, RE::hknpContactJacobian* a_jacobian, std::int32_t) override
            {
                onJacobian(a_solverInfo, a_jacobian);
            }

            void PostContactJacobianReused(RE::hknpSimulationThreadContext&, const RE::hknpSolverInfo& a_solverInfo, RE::hknpCdBodyBase&, RE::hknpCdBodyBase&,
                RE::hknpManifoldCollisionCache*, RE::hknpStreamContactJacobian* a_jacobian) override
            {
                onJacobian(a_solverInfo, reinterpret_cast<RE::hknpContactJacobian*>(a_jacobian));
            }
        };

        /**
         * A box that starts on a floor with a speed along x, its contacts changed by the probe's modifier: its place after half a
         * second. Its middle starts at a_height, 0.1 on the floor, with a speed of a_lift upwards.
         */
        RE::hkVector4f slide(const Change a_change, const float a_speed = 2.0F, const float a_height = 0.1F, const float a_lift = 0.0F)
        {
            g_contact = {};
            static ContactModifier modifier; // the world only points at it
            g_contact.change = a_change;
            Lab lab(Setting{ .name = "game 1/60" });
            lab.addBox({ 0.0F, 0.0F, -0.5F }, { 20.0F, 20.0F, 0.5F }, 0.0F);
            const auto box = lab.addBox({ 0.0F, 0.0F, a_height }, { 0.1F, 0.1F, 0.1F }, 1.0F);
            if (!lab.ready()) {
                g_contact.wrong = "no bodies; ";
                return {};
            }
            auto& world = lab.world();
            g_contact.type = world.contactSolverType;
            g_contact.world = &world;
            constexpr auto WATCHED = RE::hknpCollisionFlagsEnum::kUserFlag6;
            world.EnableBodyFlags(box, std::to_underlying(WATCHED), std::to_underlying(RE::hknpWorld::RebuildCachesMode::kRebuild));
            world.modifierManager->AddModifier(WATCHED, &modifier);
            RE::hkVector4f speed{ a_speed, 0.0F, a_lift };
            world.SetBodyLinearVelocity(box, speed);
            for (int i = 0; i < 30; ++i) {
                lab.step();
            }
            return lab.at(box);
        }

        Step contacts(Context& ctx)
        {
            Checks check;
            const auto plain = slide(Change::kNone);
            const auto seen = g_contact;
            ctx.note("as it is",
                std::format("{}; {} calls, solver type {}, {} points, bodies {} and {}, normal's z {:.3f}",
                    text(plain),
                    seen.calls,
                    std::to_underlying(seen.type),
                    seen.points,
                    seen.bodies[0],
                    seen.bodies[1],
                    seen.normalZ));
            check(seen.wrong.empty(), seen.wrong);
            check(seen.calls > 0 && seen.points >= 1 && seen.points <= 4, "the modifier saw no contact");
            check(seen.bodies[0] != seen.bodies[1] && (seen.bodies[0] <= 2 && seen.bodies[1] <= 2), "the contact isn't the box's and the floor's");
            check(isNear(std::abs(seen.normalZ), 1.0F, 0.02F), "the contact's normal doesn't stand on the floor");
            ctx.note("a point", std::format("{}, {:.5f} apart", text(seen.touch), seen.touchDistance));
            check(isNear(seen.touch.z, 0.0F, 0.02F) && std::abs(seen.touch.x - plain.x) < 0.15F && std::abs(seen.touchDistance) < 0.05F,
                "CalculateContactPointsPosition: the point isn't between box and floor");
            const auto off = slide(Change::kDisable);
            ctx.note("disabled", text(off));
            check(off.z < plain.z - 0.5F, "DisableContacts: the box didn't fall through");
            const auto slippery = slide(Change::kNoFriction);
            ctx.note("without friction", text(slippery));
            check(slippery.x > plain.x + 0.1F && isNear(slippery.z, plain.z, 0.02F), "a friction with no greatest impulse: the box doesn't slide farther");
            const auto scaled = slide(Change::kScaled);
            ctx.note("friction scaled", std::format("{}, {} times", text(scaled), g_contact.scaled));
            check(g_contact.wrong.empty(), g_contact.wrong);
            check(g_contact.scaled > 0, "the friction never had rows");
            const auto soft = slide(Change::kSoft);
            ctx.note("a fiftieth of the effective mass", text(soft));
            check(soft.z < plain.z - 0.001F, "ScaleEffectiveMass: the box doesn't sink in");
            const auto sticky = slide(Change::kSticky);
            ctx.note("not sticky", std::format("{}, {} times", text(sticky), g_contact.scaled));
            check(g_contact.wrong.empty() && g_contact.scaled > 0, g_contact.wrong + "EnableStickiness: no contact");
            const auto pushed = slide(Change::kNone, 0.0F, 0.07F);
            const auto left = slide(Change::kNoPush, 0.0F, 0.07F);
            ctx.note("started 0.03 in the floor", std::format("{}, without a push apart {}", text(pushed), text(left)));
            check(pushed.z > 0.09F && left.z < pushed.z - 0.01F, "ScalePenetrations(0): the overlap goes all the same");
            const auto carried = slide(Change::kBelt, 0.0F);
            ctx.note("on a belt of 1 m/s", text(carried));
            check(std::abs(carried.x) > 0.1F, "SetSurfaceVelocity: the box at rest isn't carried along");
            return check.result();
        }

        // ---- the game's own

        Step modifiers(Context& ctx)
        {
            Checks check;
            const auto* process = RE::PlayerCharacter::GetSingleton()->currentProcess;
            auto* controller = process ? process->GetCharController() : nullptr;
            if (!controller) {
                return Step::skip("no character controller");
            }
            const std::array before{ controller->rotMod, controller->rotModTime, controller->stepHeightMod, controller->stepHeightModTimer };
            controller->EnableStepHeightMod();
            controller->rotMod = 0.0F;
            controller->SetRotationModifier(-0.5F, 2.0F);
            const std::array strong{ controller->rotMod, controller->rotModTime };
            controller->SetRotationModifier(0.25F, 3.0F);
            const std::array weak{ controller->rotMod, controller->rotModTime };
            ctx.note("step height", std::format("{} for {} s", controller->stepHeightMod, controller->stepHeightModTimer));
            ctx.note("rotation", std::format("{} for {} s, after a weaker one {} for {} s", strong[0], strong[1], weak[0], weak[1]));
            check(isNear(controller->stepHeightMod, 0.5F) && isNear(controller->stepHeightModTimer, 4.0F), "EnableStepHeightMod sets something else");
            check(isNear(strong[0], -0.5F) && isNear(strong[1], 2.0F), "SetRotationModifier sets something else");
            check(isNear(weak[0], -0.5F) && isNear(weak[1], 2.0F), "SetRotationModifier: a weaker one takes the place of a stronger");
            controller->rotMod = before[0];
            controller->rotModTime = before[1];
            controller->stepHeightMod = before[2];
            controller->stepHeightModTimer = before[3];
            return check.result();
        }

        Step characters(Context& ctx)
        {
            Checks check;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player->GetParentCell();
            auto* bhk = cell ? cell->GetbhkWorld() : nullptr;
            auto* controller = player->currentProcess ? player->currentProcess->GetCharController() : nullptr;
            if (!bhk || !bhk->worldNP || !controller) {
                return Step::skip("no world or character controller");
            }
            auto* world = bhk->worldNP.get();
            const RE::hknpBSWorld::ReadLock lock{ *world };
            const auto controllerClass = className(controller);
            const bool isBody = controller->IsRBController();
            const float radius = controller->GetRadius();
            ctx.note("the player's controller", std::format("{}, rigid body {}, radius {:.4f}", controllerClass, isBody, radius));
            check(isBody == (controllerClass.find("RigidBody") != std::string::npos), "IsRBController is wrong about " + controllerClass);
            check(radius > 0.05F && radius < 2.0F, "GetRadius");

            // of all bodies in the world, those of a character controller are found by their body
            int found = 0;
            int mine = 0;
            const auto count = static_cast<std::uint32_t>(world->bodyManager.bodies.size());
            for (std::uint32_t i = 1; i < count; ++i) {
                const RE::hknpBodyId id{ i };
                if (!isInUse(*world, id)) {
                    continue;
                }
                if (const auto* owner = RE::bhkCharacterController::GetCharController(world, id)) {
                    ++found;
                    mine += owner == controller ? 1 : 0;
                    check(className(owner).find("bhkChar") != std::string::npos, "GetCharController gave a " + className(owner));
                }
            }
            ctx.note("bodies of characters", std::format("{}, the player's {}", found, mine));
            check(mine > 0, "GetCharController doesn't find the player by its body");

            RE::NiPoint3 origin{};
            bhk->GetOrigin(origin);
            ctx.note("the world's origin", std::format("{:.1f} {:.1f} {:.1f}", origin.x, origin.y, origin.z));
            check(std::isfinite(origin.x) && std::abs(origin.x) < 1.0E7F, "GetOrigin");
            return check.result();
        }

        /**
         * The helpers on scenes: triangles and masses of the bodies near the player.
         */
        Step scenes(Context& ctx)
        {
            Checks check;
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* bhk = cell ? cell->GetbhkWorld() : nullptr;
            if (!bhk || !bhk->worldNP) {
                return Step::skip("the player's cell has no physics world");
            }
            auto* world = bhk->worldNP.get();
            const RE::hknpBSWorld::ReadLock lock{ *world };
            int meshes = 0;
            int moving = 0;
            const auto count = static_cast<std::uint32_t>(world->bodyManager.bodies.size());
            for (std::uint32_t i = 1; i < count && meshes + moving < 400; ++i) {
                const RE::hknpBodyId id{ i };
                if (!isInUse(*world, id)) {
                    continue;
                }
                const auto& body = world->GetBody(id);
                if (!body.shape) {
                    continue;
                }
                const auto shapeClass = className(body.shape);
                if (shapeClass.find("CompressedMesh") != std::string::npos) {
                    ++meshes;
                    const auto* mesh = static_cast<const RE::hknpCompressedMeshShape*>(body.shape);
                    const auto triangles = RE::bhkUtilFunctions::GetTriangleCountOfShape(*mesh);
                    check(triangles > 0 && triangles == static_cast<std::int32_t>(mesh->numTriangles),
                        std::format("a mesh of {} triangles counted as {}", mesh->numTriangles, triangles));
                }
                if (body.motionIndex != 0 && (body.flags & std::to_underlying(RE::hknpCollisionFlagsEnum::kIsDynamic)) != 0 && RE::bhkNPCollisionObject::Getbhk(world, id)) {
                    ++moving;
                    const float mass = RE::bhkUtilFunctions::ComputeAttachedBodySystemMass(*world, id);
                    check(std::isfinite(mass) && mass >= 0.0F && mass < 100000.0F, std::format("a mass of {}", mass));
                }
            }
            ctx.note("looked at", std::format("{} meshes, {} moving bodies", meshes, moving));

            auto* scene = RE::PlayerCharacter::GetSingleton()->Get3D();
            if (scene) {
                const auto* first = RE::bhkUtilFunctions::FindFirstCollisionObject(scene);
                if (first && first->sceneObject) {
                    auto* highest = RE::bhkUtilFunctions::FindRootCollisionObject(first->sceneObject, scene);
                    check(highest == scene || (highest && highest->collisionObject), "FindRootCollisionObject gave a node without a collision object");
                }
            }
            return meshes + moving == 0 ? Step::skip("no mesh or moving body near") : check.result();
        }
    }

    REBENCH_PROBE("R29", "motion-functions", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .description = "hknpMotion's functions on a turned box against vector maths; ReintegrateBody takes half a step back" },
        motions);

    REBENCH_PROBE("R29", "shape-mass", Safety::Safe, { .kind = Kind::Call, .description = "hknpShapeUtil's mass of a ball, a box, a capsule and a hull against the formulas" },
        shapeMass);

    REBENCH_PROBE("R29", "contact-jacobian", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .description =
                "a modifier changes the contacts of a sliding box through hknpContactJacobianUtil: it falls through the floor, slides farther, sinks in, is carried along" },
        contacts);

    REBENCH_PROBE("R29", "character-modifiers", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .description = "the player's modifiers of step height and rotation set by their functions, read by the members and put back" },
        modifiers);

    REBENCH_PROBE("R29", "character-functions", Safety::Safe,
        { .kind = Kind::Call, .needs = { "world" }, .description = "the player's controller by its body, its kind and radius; the world's origin" }, characters);

    REBENCH_PROBE("R29", "scene-functions", Safety::Safe,
        { .kind = Kind::Call, .needs = { "world" }, .description = "triangles of the meshes and masses of the moving bodies in the player's world" }, scenes);
}
