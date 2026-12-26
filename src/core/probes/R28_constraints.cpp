// Round 28: each kind of constraint a mod can make, between two bodies of the probe's own. The world is the probe's, stepped
// on this thread and never shown. A fixed sphere is the anchor and a ball hangs on the joint, 1 to the side of the pivot, so
// gravity tests the joint: what holds is read from the bodies' transforms, not from the constraint.

#include "R28_common.h"

namespace re_bench::probe::r28
{
    namespace
    {
        const RE::hkVector4f ANCHOR{ 0.0F, 0.0F, 10.0F };
        // far enough under the anchor for the ball to swing all the way round
        const RE::hkVector4f PIVOT{ 0.0F, 0.0F, 8.0F };
        const RE::hkVector4f BESIDE{ 1.0F, 0.0F, 8.0F };
        const RE::hkVector4f X{ 1.0F, 0.0F, 0.0F };
        const RE::hkVector4f Y{ 0.0F, 1.0F, 0.0F };
        const RE::hkVector4f Z{ 0.0F, 0.0F, 1.0F };

        /**
         * A counted Havok object the probe holds one reference to.
         */
        template <class T>
        class Held
        {
        public:
            explicit Held(T* a_object)
                : _object(a_object)
            {}

            ~Held()
            {
                if (_object) {
                    _object->RemoveReference();
                }
            }

            Held(const Held&) = delete;
            Held& operator=(const Held&) = delete;

            T* operator->() const
            {
                return _object;
            }

            [[nodiscard]] T* get() const
            {
                return _object;
            }

            explicit operator bool() const
            {
                return _object != nullptr;
            }

        private:
            T* _object;
        };

        /**
         * How the ball moved in a run of steps.
         */
        struct Swing
        {
            float maxGap = 0.0F; // between the pivot in the anchor and the pivot in the ball
            float finalGap = 0.0F; // the same at the end
            float maxSide = 0.0F; // out of the plane the ball swings in
            float maxDrop = 0.0F; // below where it started
            float drop = 0.0F; // the angle around the y axis at the end, 0 where it started, positive down
            float maxDropAngle = 0.0F;
            float minAxisY = 1.0F; // the ball's own y axis along the world's
            float minDistance = 1.0E9F; // between the two centers
            float maxDistance = 0.0F;

            [[nodiscard]] std::string text() const
            {
                return std::format(
                    "gap at most {:.4f}, {:.4f} at the end; {:.3f} aside; {:.3f} down; angle {:.3f}, at most {:.3f}; y axis at least {:.4f}; distance {:.3f} to {:.3f}",
                    maxGap,
                    finalGap,
                    maxSide,
                    maxDrop,
                    drop,
                    maxDropAngle,
                    minAxisY,
                    minDistance,
                    maxDistance);
            }
        };

        /**
         * The anchor, the ball, and at most one joint between them.
         */
        class Bench
        {
        public:
            explicit Bench(const RE::hkVector4f& a_ball = BESIDE)
            {
                if (_own.ready()) {
                    _start = a_ball;
                    _anchor = _own.addSphere(ANCHOR, false);
                    _ball = _own.addSphere(a_ball, true);
                }
            }

            [[nodiscard]] bool ready() const
            {
                return _own.ready() && _anchor.value != NO_BODY && _ball.value != NO_BODY;
            }

            [[nodiscard]] RE::hknpWorld& world() const
            {
                return _own.world();
            }

            [[nodiscard]] const RE::hknpBody& anchor() const
            {
                return world().GetBody(_anchor);
            }

            [[nodiscard]] const RE::hknpBody& ball() const
            {
                return world().GetBody(_ball);
            }

            [[nodiscard]] const RE::hkTransformf& anchorAt() const
            {
                return transformOf(anchor());
            }

            [[nodiscard]] const RE::hkTransformf& ballAt() const
            {
                return transformOf(ball());
            }

            [[nodiscard]] std::uint32_t id() const
            {
                return _id;
            }

            [[nodiscard]] RE::hknpConstraint& constraint() const
            {
                return world().constraintManager.constraintBuffer[_id];
            }

            /**
             * Puts a_data between the two. False when the world gives no ID or keeps no reference.
             */
            bool join(RE::hkpConstraintData* a_data)
            {
                const auto references = referencesOf(a_data);
                RE::hknpConstraintCinfo info{};
                info.constraintData = a_data;
                info.bodyIdA = _anchor.value;
                info.bodyIdB = _ball.value;
                info.flags = 0;
                _id = NO_CONSTRAINT;
                world().CreateConstraint(&_id, info);
                return _id != NO_CONSTRAINT && constraint().constraintData == a_data && referencesOf(a_data) == references + 1;
            }

            void cut()
            {
                world().DestroyConstraints(&_id, 1);
                _id = NO_CONSTRAINT;
            }

            /**
             * Pushes the ball aside, out of the plane it falls in: a joint with an axis has to stand up to it.
             */
            void push()
            {
                RE::hkVector4f velocity{ 0.0F, 1.0F, 0.0F };
                world().SetBodyLinearVelocity(_ball, velocity);
            }

            Swing run(const int a_steps)
            {
                // the pivot in each body, from where the bodies are when the ball starts
                Swing swing;
                const auto inAnchor = minus(PIVOT, ANCHOR);
                const auto inBall = minus(PIVOT, _start);
                for (int i = 0; i < a_steps; ++i) {
                    _own.step();
                    const auto& body = ball();
                    const RE::hkVector4f at{ body.translation[0], body.translation[1], body.translation[2] };
                    swing.finalGap = lengthOf(minus(toWorld(anchor(), inAnchor), toWorld(body, inBall)));
                    swing.maxGap = (std::max)(swing.maxGap, swing.finalGap);
                    swing.maxSide = (std::max)(swing.maxSide, std::fabs(at.y));
                    swing.maxDrop = (std::max)(swing.maxDrop, _start.z - at.z);
                    swing.drop = std::atan2(PIVOT.z - at.z, at.x - PIVOT.x);
                    swing.maxDropAngle = (std::max)(swing.maxDropAngle, std::fabs(swing.drop));
                    swing.minAxisY = (std::min)(swing.minAxisY, body.transformCol1[1]);
                    const auto distance = lengthOf(minus(at, ANCHOR));
                    swing.minDistance = (std::min)(swing.minDistance, distance);
                    swing.maxDistance = (std::max)(swing.maxDistance, distance);
                }
                return swing;
            }

            /**
             * The ball's angle around the world's y axis, by its own x axis.
             */
            [[nodiscard]] float ballAngle() const
            {
                const auto& body = ball();
                return std::atan2(-body.transformCol0[2], body.transformCol0[0]);
            }

            /**
             * How fast the ball turns around the world's y axis.
             */
            [[nodiscard]] float turnSpeed() const
            {
                RE::hkVector4f velocity{};
                world().GetBodyAngularVelocity(_ball, velocity);
                return velocity.y;
            }

        private:
            OwnWorld _own;
            RE::hkVector4f _start;
            RE::hknpBodyId _anchor{ NO_BODY };
            RE::hknpBodyId _ball{ NO_BODY };
            std::uint32_t _id = NO_CONSTRAINT;
        };

        Step noWorld()
        {
            return Step::skip("no world of the probe's own: no Havok heap or no stream allocators on this thread");
        }

        // ---- ball and socket

        Step ballSocket(Context& ctx)
        {
            Bench bench;
            if (!bench.ready()) {
                return noWorld();
            }
            const Held data{ RE::hkpBallAndSocketConstraintData::Create() };
            data->SetInWorldSpace(bench.anchorAt(), bench.ballAt(), PIVOT);
            data->SetSolvingMethod(RE::hkpConstraintAtom::SolvingMethod::kStabilized);
            const bool factor = data->SetInertiaStabilizationFactor(0.5F) == RE::hkResultEnum::kSuccess;
            if (data->GetType() != RE::hkpConstraintData::ConstraintType::kBallAndSocket || !data->IsValid() || !factor) {
                return Step::fail("the data's type, IsValid or inertia factor is wrong");
            }
            if (!bench.join(data.get())) {
                return Step::fail("the world didn't take the data");
            }
            bench.push();
            const auto held = bench.run(120);
            ctx.note("held", held.text());
            if (held.maxGap > 0.05F || held.maxDrop < 0.7F || held.maxSide < 0.05F) {
                return Step::fail("the ball doesn't swing freely on its pivot");
            }
            // without the joint it falls away, and the world gives the data back
            bench.cut();
            const auto cut = bench.run(60);
            ctx.note("cut", cut.text());
            if (cut.finalGap < 1.0F || referencesOf(data.get()) != 1) {
                return Step::fail(std::format("after the joint is destroyed: gap {:.3f}, {} references", cut.finalGap, referencesOf(data.get())));
            }
            // a joint that may push with less than the ball's weight in a solver step gives way
            Bench weak;
            const Held limited{ RE::hkpBallAndSocketConstraintData::Create() };
            limited->SetInWorldSpace(weak.anchorAt(), weak.ballAt(), PIVOT);
            limited->SetSolvingMethod(RE::hkpConstraintAtom::SolvingMethod::kStabilized);
            const float unlimited = limited->GetMaximumLinearImpulse();
            limited->SetMaximumLinearImpulse(0.001F);
            if (unlimited < 1.0E30F || !isNear(limited->GetMaximumLinearImpulse(), 0.001F, 0.0001F) || !weak.join(limited.get())) {
                return Step::fail("the most the joint may push isn't kept");
            }
            const auto gave = weak.run(60);
            ctx.note("at most 0.001 a solver step", gave.text());
            return gave.finalGap > 0.5F ? Step::pass() : Step::fail("SetMaximumLinearImpulse doesn't limit the joint");
        }

        // ---- hinges

        Step hinge(Context& ctx)
        {
            Bench bench;
            if (!bench.ready()) {
                return noWorld();
            }
            const Held data{ RE::hkpHingeConstraintData::Create() };
            data->SetInWorldSpace(bench.anchorAt(), bench.ballAt(), PIVOT, Y);
            if (data->GetType() != RE::hkpConstraintData::ConstraintType::kHinge || !data->IsValid() || !bench.join(data.get())) {
                return Step::fail("the data isn't a valid hinge the world takes");
            }
            bench.push();
            const auto swing = bench.run(120);
            ctx.note("by world space", swing.text());
            if (swing.maxGap > 0.05F || swing.maxDrop < 0.7F || swing.maxSide > 0.1F || swing.minAxisY < 0.99F) {
                return Step::fail("the hinge doesn't keep the ball in the plane square to its axis");
            }
            // the same hinge, said in each body's own space
            Bench second;
            const Held local{ RE::hkpHingeConstraintData::Create() };
            local->SetInBodySpace(minus(PIVOT, ANCHOR), minus(PIVOT, BESIDE), Y, Y);
            if (!local->IsValid() || !second.join(local.get())) {
                return Step::fail("the hinge set in body space isn't valid");
            }
            second.push();
            const auto same = second.run(120);
            ctx.note("by body space", same.text());
            return same.maxGap < 0.05F && same.maxDrop > 0.7F && same.minAxisY > 0.99F && isNear(same.drop, swing.drop, 0.05F) ? Step::pass()
                                                                                                                               : Step::fail("SetInBodySpace makes another hinge");
        }

        Step limitedHinge(Context& ctx)
        {
            // the limits stop it
            Bench bench;
            if (!bench.ready()) {
                return noWorld();
            }
            const Held data{ RE::hkpLimitedHingeConstraintData::Create() };
            data->SetInBodySpace(minus(PIVOT, ANCHOR), minus(PIVOT, BESIDE), Y, Y, X, X);
            data->SetLimits(-0.5F, 0.5F);
            const bool valid = data->IsValid();
            data->motorEnabled = true;
            data->limitEnabled = false;
            const bool motorWithoutLimits = data->IsValid();
            data->motorEnabled = false;
            data->limitEnabled = true;
            ctx.note("valid", std::format("{}, with the motor on and the limits off {}", valid, motorWithoutLimits));
            if (data->GetType() != RE::hkpConstraintData::ConstraintType::kLimitedHinge || !valid || motorWithoutLimits || !bench.join(data.get())) {
                return Step::fail("the data isn't a valid limited hinge the world takes");
            }
            bench.push();
            const auto limited = bench.run(180);
            ctx.note("limits of 0.5", limited.text());
            if (limited.maxGap > 0.05F || limited.minAxisY < 0.99F || limited.maxDropAngle > 0.65F || !isNear(limited.drop, 0.5F, 0.06F)) {
                return Step::fail("the ball doesn't come to rest on the limit");
            }
            // friction holds it where it is: gravity's torque is 9.81
            Bench rubbing;
            const Held friction{ RE::hkpLimitedHingeConstraintData::Create() };
            friction->SetInWorldSpace(rubbing.anchorAt(), rubbing.ballAt(), PIVOT, Y);
            friction->SetMaxFrictionTorque(50.0F);
            if (!rubbing.join(friction.get())) {
                return Step::fail("the world didn't take the hinge with friction");
            }
            const auto stuck = rubbing.run(120);
            ctx.note("friction of 50", stuck.text());
            return stuck.maxGap < 0.05F && stuck.maxDropAngle < 0.1F ? Step::pass() : Step::fail("the friction doesn't hold the ball's weight");
        }

        Step hingeMotors(Context& ctx)
        {
            Bench bench;
            if (!bench.ready()) {
                return noWorld();
            }
            const Held data{ RE::hkpLimitedHingeConstraintData::Create() };
            const Held position{ RE::hkpPositionConstraintMotor::Create(200.0F) };
            data->SetInWorldSpace(bench.anchorAt(), bench.ballAt(), PIVOT, Y);
            data->SetLimits(-3.0F, 3.0F);
            data->SetMotor(position.get());
            data->motorTargetAngle = 0.6F;
            data->SetMotorEnabled(nullptr, true);
            if (referencesOf(position.get()) != 2 || !data->IsValid() || !bench.join(data.get())) {
                return Step::fail("the hinge doesn't hold its motor, or isn't valid with it");
            }
            const auto driven = bench.run(180);
            ctx.note("position motor to 0.6", driven.text());
            if (driven.maxGap > 0.05F || !isNear(std::fabs(driven.drop), 0.6F, 0.05F)) {
                return Step::fail("the position motor doesn't take the ball to its target");
            }
            // another motor, while the constraint lives: it forgets the old one's state with its runtime
            const Held speed{ RE::hkpVelocityConstraintMotor::Create(200.0F, 1.5F) };
            data->SetMotor(speed.get());
            data->SetMotorEnabled(bench.constraint().runtimeData, true);
            if (referencesOf(position.get()) != 1 || referencesOf(speed.get()) != 2 || !bench.constraint().runtimeData) {
                return Step::fail("SetMotor doesn't give the old motor back");
            }
            // the ball gets to the anchor after 1.1 rad more, 0.74 s: the speed is read before that
            const auto turned = bench.run(30);
            // by the way it went: the velocity a driven body keeps after a step is less than what the step moved it by
            const float turnSpeed = (turned.drop - driven.drop) / (30.0F * STEP);
            const float kept = bench.turnSpeed();
            bench.cut();
            const float angleBefore = bench.ballAngle();
            bench.run(10);
            const float freeSpeed = (bench.ballAngle() - angleBefore) / (10.0F * STEP);
            ctx.note("velocity motor of 1.5", std::format("{}; {:.3f} rad/s, {:.3f} kept in the body; let go it turns at {:.3f}", turned.text(), turnSpeed, kept, freeSpeed));
            if (!isNear(std::fabs(turnSpeed), 1.5F, 0.1F)) {
                return Step::fail("the velocity motor doesn't turn the ball at its speed");
            }
            if (!isNear(freeSpeed, bench.turnSpeed(), 0.05F)) {
                return Step::fail("a free ball doesn't turn at the angular velocity it has");
            }
            // a spring that the ball's weight stretches: the torque at the angle is the spring's
            Bench sprung;
            const Held spring{ RE::hkpSpringDamperConstraintMotor::Create(200.0F, 40.0F, 8.0F) };
            const Held soft{ RE::hkpLimitedHingeConstraintData::Create() };
            soft->SetInWorldSpace(sprung.anchorAt(), sprung.ballAt(), PIVOT, Y);
            soft->SetLimits(-3.0F, 3.0F);
            soft->SetMotor(spring.get());
            soft->SetMotorEnabled(nullptr, true);
            if (!sprung.join(soft.get())) {
                return Step::fail("the world didn't take the sprung hinge");
            }
            const auto hung = sprung.run(300);
            const float torque = GRAVITY * std::cos(hung.drop);
            ctx.note("spring of 40", std::format("{}; torque {:.3f}, the spring's {:.3f}", hung.text(), torque, 40.0F * hung.drop));
            return hung.drop > 0.05F && isNear(40.0F * hung.drop, torque, 1.0F) ? Step::pass() : Step::fail("the spring doesn't carry the ball by its constant");
        }

        // ---- the slider

        Step prismatic(Context& ctx)
        {
            // straight under the anchor, sliding up and down
            Bench bench{ PIVOT };
            if (!bench.ready()) {
                return noWorld();
            }
            const Held data{ RE::hkpPrismaticConstraintData::Create() };
            data->SetInBodySpace(minus(PIVOT, ANCHOR), {}, Z, Z, X, X);
            data->SetLimits(-1.0F, 1.0F);
            if (data->GetType() != RE::hkpConstraintData::ConstraintType::kPrismatic || !data->IsValid() || !bench.join(data.get())) {
                return Step::fail("the data isn't a valid slider the world takes");
            }
            bench.push();
            const auto slid = bench.run(120);
            const auto& ball = bench.ball();
            ctx.note("limits of 1", std::format("{}; at {:.3f} {:.3f} {:.3f}", slid.text(), ball.translation[0], ball.translation[1], ball.translation[2]));
            if (slid.maxSide > 0.05F || slid.minAxisY < 0.99F || !isNear(ball.translation[2], PIVOT.z - 1.0F, 0.05F) || !isNear(ball.translation[0], 0.0F, 0.05F)) {
                return Step::fail("the ball doesn't slide down its axis to the limit");
            }
            // a motor lifts it
            Bench lifted{ PIVOT };
            const Held motor{ RE::hkpPositionConstraintMotor::Create(200.0F) };
            const Held lift{ RE::hkpPrismaticConstraintData::Create() };
            lift->SetInWorldSpace(lifted.anchorAt(), lifted.ballAt(), PIVOT, Z);
            lift->SetLimits(-2.0F, 2.0F);
            lift->SetMotor(motor.get());
            lift->SetMotorEnabled(nullptr, true);
            lift->GetAtoms().motor.targetPosition = 0.5F;
            if (referencesOf(motor.get()) != 2 || !lift->IsValid() || !lifted.join(lift.get())) {
                return Step::fail("the slider doesn't hold its motor, or isn't valid with it");
            }
            lifted.run(180);
            const float moved = lifted.ball().translation[2] - PIVOT.z;
            ctx.note("motor to 0.5", std::format("{:.3f} along the axis", moved));
            return isNear(std::fabs(moved), 0.5F, 0.05F) ? Step::pass() : Step::fail("the motor doesn't take the slider to its target");
        }

        // ---- the ragdoll joint

        Step ragdoll(Context& ctx)
        {
            Bench bench;
            if (!bench.ready()) {
                return noWorld();
            }
            using Data = RE::hkpRagdollConstraintData;
            const Held data{ Data::Create() };
            data->SetInWorldSpace(bench.anchorAt(), bench.ballAt(), PIVOT, X, Y);
            data->coneMaxAngle = 0.4F;
            data->planesMinAngle = -0.05F;
            data->planesMaxAngle = 0.05F;
            data->maxFrictionTorque = 0.0F;
            if (data->GetType() != RE::hkpConstraintData::ConstraintType::kRagdoll || !data->IsValid() || !bench.join(data.get())) {
                return Step::fail("the data isn't a valid ragdoll joint the world takes");
            }
            bench.push();
            const auto limited = bench.run(180);
            ctx.note("cone of 0.4", limited.text());
            if (limited.maxGap > 0.05F || limited.maxDropAngle > 0.55F || !isNear(limited.drop, 0.4F, 0.06F) || limited.maxSide > 0.2F) {
                return Step::fail("the ball doesn't come to rest on the cone");
            }
            // motors that hold the pose it was made in
            Bench powered;
            const Held strong{ Data::Create() };
            const Held motor{ RE::hkpPositionConstraintMotor::Create(200.0F) };
            strong->SetInWorldSpace(powered.anchorAt(), powered.ballAt(), PIVOT, X, Y);
            RE::hkpConstraintDataUtils::ConvertToPowered(strong.get(), motor.get(), true);
            std::array<RE::hkpConstraintMotor*, 3> motors{};
            const auto got = RE::hkpConstraintDataUtils::GetConstraintMotors(strong.get(), motors[0], motors[1], motors[2]);
            const bool all = std::ranges::all_of(motors, [&](const auto* a_motor) {
                return a_motor == motor.get();
            });
            if (got != RE::hkResultEnum::kSuccess || !all || !strong->ragdollMotorsEnabled || referencesOf(motor.get()) != 4) {
                return Step::fail(std::format("ConvertToPowered gives not all three motors: {} references", referencesOf(motor.get())));
            }
            if (!strong->IsValid() || !powered.join(strong.get())) {
                return Step::fail("the joint with motors isn't valid");
            }
            const auto held = powered.run(120);
            ctx.note("motors of 200", held.text());
            return held.maxGap < 0.05F && std::fabs(held.drop) < 0.1F ? Step::pass() : Step::fail("the motors don't hold the pose");
        }

        // ---- the weld and the rod

        Step fixedAndSpring(Context& ctx)
        {
            Bench bench;
            if (!bench.ready()) {
                return noWorld();
            }
            const Held weld{ RE::hkpFixedConstraintData::Create() };
            RE::hkTransformf pivot;
            pivot.SetIdentity();
            pivot.translation = { PIVOT.x, PIVOT.y, PIVOT.z, 0.0F };
            weld->SetInWorldSpace(bench.anchorAt(), bench.ballAt(), pivot);
            if (weld->GetType() != RE::hkpConstraintData::ConstraintType::kFixed || !weld->IsValid() || !bench.join(weld.get())) {
                return Step::fail("the data isn't a valid weld the world takes");
            }
            bench.push();
            const auto welded = bench.run(120);
            ctx.note("welded", welded.text());
            if (welded.maxGap > 0.05F || welded.maxDrop > 0.05F || welded.maxSide > 0.05F || welded.minAxisY < 0.999F) {
                return Step::fail("the weld lets the ball move");
            }

            Bench swinging;
            const Held rod{ RE::hkpStiffSpringConstraintData::Create() };
            const bool withoutLength = rod->IsValid();
            rod->SetInWorldSpace(swinging.anchorAt(), swinging.ballAt(), ANCHOR, BESIDE);
            const float length = lengthOf(minus(ANCHOR, BESIDE));
            if (rod->GetType() != RE::hkpConstraintData::ConstraintType::kStiffSpring || withoutLength || !rod->IsValid() || !swinging.join(rod.get())) {
                return Step::fail(std::format("the data isn't a valid rod the world takes, or is one without a length: {}", withoutLength));
            }
            swinging.push();
            const auto swung = swinging.run(120);
            ctx.note("on a rod", std::format("{}; its length {:.3f}", swung.text(), length));
            if (!isNear(swung.minDistance, length, 0.05F) || !isNear(swung.maxDistance, length, 0.05F) || swung.maxSide < 0.05F) {
                return Step::fail("the rod doesn't keep its length, or doesn't swing");
            }
            // a rope: slack up to its longest
            Bench hanging{ { 0.0F, 0.0F, 8.5F } };
            const Held rope{ RE::hkpStiffSpringConstraintData::Create() };
            rope->SetInBodySpace({}, {}, 1.0F, 3.0F);
            if (!hanging.join(rope.get())) {
                return Step::fail("the world didn't take the rope");
            }
            const auto fell = hanging.run(180);
            const float hangs = ANCHOR.z - hanging.ball().translation[2];
            ctx.note("on a rope of 1 to 3", std::format("{}; {:.3f} at the end", fell.text(), hangs));
            return isNear(hangs, 3.0F, 0.05F) && fell.maxDistance < 3.2F ? Step::pass() : Step::fail("the ball doesn't fall to the rope's longest");
        }

        // ---- the wrappers

        struct Exceeded
        {
            RE::hknpWorld* world = nullptr;
            std::uint32_t count = 0;
            std::uint32_t id = NO_CONSTRAINT;
        };

        Exceeded g_exceeded;

        void onExceeded(const RE::hknpEventHandlerInput& a_input, const RE::hknpEvent& a_event)
        {
            if (a_input.world == g_exceeded.world) {
                ++g_exceeded.count;
                g_exceeded.id = static_cast<const RE::hknpConstraintForceExceededEvent&>(a_event).constraintId.value;
            }
        }

        Step breakable(Context& ctx)
        {
            Bench bench;
            if (!bench.ready()) {
                return noWorld();
            }
            const Held inner{ RE::hkpBallAndSocketConstraintData::Create() };
            inner->SetInWorldSpace(bench.anchorAt(), bench.ballAt(), PIVOT);
            // the ball's weight takes about 0.04 in each of the 4 solver steps
            const Held data{ RE::hknpBreakableConstraintData::Create(inner.get(), 1000.0F) };
            if (data->GetType() != RE::hkpConstraintData::ConstraintType::kBreakable || referencesOf(inner.get()) != 2 || !data->IsValid()) {
                return Step::fail("the breakable data doesn't hold what it wraps");
            }
            g_exceeded = { .world = &bench.world() };
            bench.world().GetEventSignal(RE::hknpEventType::kBreakableConstraintForceExceeded)->Subscribe(&onExceeded);
            if (!bench.join(data.get())) {
                return Step::fail("the world didn't take the breakable data");
            }
            const auto& row = bench.constraint();
            using Flags = RE::hknpConstraint::FlagsEnum;
            const bool raises = (row.flags & std::to_underlying(Flags::kRaiseConstraintForceExceededEvents)) != 0;
            const bool innerType = row.constraintType == std::to_underlying(RE::hkpConstraintData::ConstraintType::kBallAndSocket);
            const auto held = bench.run(60);
            ctx.note("threshold 1000", std::format("{}; flags {:#x}, {} events", held.text(), row.flags, g_exceeded.count));
            if (!raises || !innerType || held.maxGap > 0.05F || g_exceeded.count != 0) {
                return Step::fail("the joint under its threshold doesn't just hold");
            }
            // past the threshold it tells, and holds on until it is destroyed
            data->threshold = 0.001F;
            const auto id = bench.id();
            const auto over = bench.run(30);
            ctx.note("threshold 0.001", std::format("{}; {} events, constraint {} of {}", over.text(), g_exceeded.count, g_exceeded.id, id));
            if (g_exceeded.count == 0 || g_exceeded.id != id || over.maxGap > 0.05F) {
                return Step::fail("no event for the joint past its threshold, or it let go by itself");
            }
            bench.cut();
            const auto cut = bench.run(60);
            const auto heard = g_exceeded.count;
            bench.run(5);
            ctx.note("destroyed", cut.text());
            return cut.finalGap > 1.0F && g_exceeded.count == heard ? Step::pass() : Step::fail("the joint is still there after it is destroyed");
        }

        Step malleable(Context& ctx)
        {
            // the largest gap of a stiff joint, then of the same one softened
            std::array<float, 2> gaps{};
            for (std::size_t i = 0; i < gaps.size(); ++i) {
                Bench bench;
                if (!bench.ready()) {
                    return noWorld();
                }
                const Held inner{ RE::hkpBallAndSocketConstraintData::Create() };
                inner->SetInWorldSpace(bench.anchorAt(), bench.ballAt(), PIVOT);
                const Held soft{ RE::hknpMalleableConstraintData::Create(inner.get(), 0.05F) };
                if (soft->GetType() != RE::hkpConstraintData::ConstraintType::kMalleable || !isNear(soft->strength, 0.05F) || !soft->IsValid()) {
                    return Step::fail("the malleable data isn't a valid one");
                }
                auto* data = i == 0 ? static_cast<RE::hkpConstraintData*>(inner.get()) : soft.get();
                if (!bench.join(data)) {
                    return Step::fail("the world didn't take the data");
                }
                const auto swing = bench.run(120);
                gaps[i] = swing.maxGap;
                ctx.note(i == 0 ? "stiff" : "strength 0.05", swing.text());
            }
            return gaps[1] > gaps[0] * 1.5F && gaps[1] < 0.5F ? Step::pass() : Step::fail("the softened joint isn't softer, or doesn't hold");
        }

        // ---- copies and helpers

        Step helpers(Context& ctx)
        {
            if (!hasHavokHeap()) {
                return Step::skip("no Havok heap on this thread");
            }
            using Utils = RE::hkpConstraintDataUtils;
            using Type = RE::hkpConstraintData::ConstraintType;
            const Held motor{ RE::hkpPositionConstraintMotor::Create(10.0F) };
            const Held hinge{ RE::hkpLimitedHingeConstraintData::Create() };
            hinge->SetInBodySpace({}, {}, Y, Y, X, X);
            hinge->SetLimits(-0.1F, 0.2F);
            hinge->SetMotor(motor.get());
            const Held socket{ RE::hkpBallAndSocketConstraintData::Create() };
            const Held wrapper{ RE::hknpBreakableConstraintData::Create(socket.get(), 5.0F) };
            {
                const Held clone{ static_cast<RE::hkpLimitedHingeConstraintData*>(Utils::CloneIfCanHaveMotors(hinge.get())) };
                const auto* copied = clone ? static_cast<const RE::hkpPositionConstraintMotor*>(clone->motor) : nullptr;
                if (!clone || clone.get() == hinge.get() || !copied || copied == motor.get() || className(copied) != className(motor.get()) || !isNear(copied->maxForce, 10.0F) ||
                    referencesOf(copied) != 1 || referencesOf(motor.get()) != 2 || !isNear(clone->maxAngle, 0.2F) || referencesOf(clone.get()) != 1) {
                    return Step::fail("CloneIfCanHaveMotors isn't a copy with a copy of the motor");
                }
                if (Utils::CloneIfCanHaveMotors(socket.get())) {
                    return Step::fail("CloneIfCanHaveMotors copies a ball and socket");
                }
            }
            {
                const Held clone{ static_cast<RE::hknpBreakableConstraintData*>(Utils::DeepClone(wrapper.get())) };
                if (!clone || clone->GetType() != Type::kBreakable || !isNear(clone->threshold, 5.0F) || clone->constraintData.get() == socket.get() ||
                    clone->constraintData->GetType() != Type::kBallAndSocket) {
                    return Step::fail("DeepClone doesn't copy a wrapper and what it wraps");
                }
            }
            {
                const Held limits{ Utils::CreateLimited(hinge.get()) };
                if (!limits || limits->GetType() != Type::kHingeLimits || !isNear(static_cast<RE::hkpHingeLimitsData*>(limits.get())->atoms.angLimit.maxAngle, 0.2F) ||
                    Utils::CreateLimited(socket.get())) {
                    return Step::fail("CreateLimited doesn't take the hinge's limits alone");
                }
            }
            if (referencesOf(motor.get()) != 2 || referencesOf(socket.get()) != 2) {
                return Step::fail(std::format("the copies didn't give back what they held: {} and {} references", referencesOf(motor.get()), referencesOf(socket.get())));
            }
            // body B turned by 0.5 around the axis: the limits have to reach it, on whichever side it is
            RE::hkTransformf still;
            still.SetIdentity();
            alignas(16) std::array<RE::hkVector4f, 4> turned{ { { std::cos(0.5F), 0.0F, -std::sin(0.5F) }, { 0.0F, 1.0F, 0.0F }, { std::sin(0.5F), 0.0F, std::cos(0.5F) }, {} } };
            const auto& turnedAt = reinterpret_cast<const RE::hkTransformf&>(turned);
            const auto loosened = Utils::LoosenConstraintLimits(hinge.get(), still, turnedAt);
            ctx.note("limits loosened", std::format("{:.3f} to {:.3f}", hinge->minAngle, hinge->maxAngle));
            if (loosened != RE::hkResultEnum::kSuccess || (hinge->minAngle > -0.49F && hinge->maxAngle < 0.49F) || !hinge->IsValid()) {
                return Step::fail("LoosenConstraintLimits doesn't reach the bodies' angle");
            }
            const Held cone{ RE::hkpRagdollConstraintData::Create() };
            cone->SetInBodySpace({}, {}, Y, Y, X, X);
            cone->coneMaxAngle = 0.1F;
            cone->SetConeLimitStabilization(true);
            const bool stabilized = cone->coneMemOffsetToAngleOffset != 0;
            cone->SetConeLimitStabilization(false);
            const auto widened = Utils::LoosenConstraintLimits(cone.get(), still, turnedAt);
            const float cones = cone->coneMaxAngle;
            const auto before = cone->GetAtoms().transforms.transformB;
            cone->SetAsymmetricConeAngle(-0.2F, 0.6F);
            const bool turnedB = std::memcmp(&before, &cone->GetAtoms().transforms.transformB, sizeof(before)) != 0;
            ctx.note("cone", std::format("loosened to {:.3f}; {:.3f} for -0.2 to 0.6; stabilized {}", cones, cone->coneMaxAngle, stabilized));
            if (widened != RE::hkResultEnum::kSuccess || cones < 0.49F || !stabilized || cone->coneMemOffsetToAngleOffset != 0) {
                return Step::fail("the cone isn't loosened, or its stabilization isn't switched");
            }
            return isNear(cone->coneMaxAngle, 0.4F, 0.01F) && turnedB ? Step::pass() : Step::fail("SetAsymmetricConeAngle doesn't halve the cone and turn body B's frame");
        }

        // ---- the world's table

        Step table(Context& ctx)
        {
            Bench bench;
            if (!bench.ready()) {
                return noWorld();
            }
            auto& manager = bench.world().constraintManager;
            const Held data{ RE::hkpBallAndSocketConstraintData::Create() };
            data->SetInWorldSpace(bench.anchorAt(), bench.ballAt(), PIVOT);
            // three rows, the last of which holds the ball
            std::array<std::uint32_t, 2> spare{};
            for (auto& id : spare) {
                if (!bench.join(data.get())) {
                    return Step::fail("the world didn't take the data");
                }
                id = bench.id();
            }
            if (!bench.join(data.get())) {
                return Step::fail("the world didn't take the data");
            }
            bench.world().DestroyConstraints(spare.data(), static_cast<std::int32_t>(spare.size()));
            bench.run(2);
            const auto capacity = manager.capacity;
            const auto* old = manager.constraintBuffer;
            const bool tooSmall = manager.RelocateConstraintBuffer(nullptr, bench.id());
            const bool kept = manager.constraintBuffer == old && manager.capacity == capacity;
            const bool larger = manager.RelocateConstraintBuffer(nullptr, capacity * 2);
            ctx.note("capacity",
                std::format("{}, then {}; the joint is row {}; a table that ends before it: {}", capacity, manager.capacity, bench.id(), tooSmall ? "taken" : "refused"));
            if (tooSmall || !kept) {
                return Step::fail("a table too small for the joint was taken");
            }
            if (!larger || manager.capacity != capacity * 2 || manager.constraintBuffer == old || bench.constraint().constraintData != data.get()) {
                return Step::fail("the larger table doesn't have the joint");
            }
            // a row of the probe's own, filled as CreateConstraint does; disabled, so nothing solves it
            const auto allocated = manager.numAllocatedConstraints;
            const auto id = manager.AllocateConstraint();
            if (id.value >= manager.capacity || manager.numAllocatedConstraints != allocated + 1) {
                return Step::fail(std::format("AllocateConstraint gives row {} of {}", id.value, manager.capacity));
            }
            RE::hknpConstraintCinfo info{};
            info.constraintData = data.get();
            info.bodyIdA = bench.constraint().bodyIdA;
            info.bodyIdB = bench.constraint().bodyIdB;
            info.flags = std::to_underlying(RE::hknpConstraint::FlagsEnum::kIsDisabled);
            auto& row = manager.constraintBuffer[id.value];
            row.Init(info, id);
            const bool filled = row.constraintData == data.get() && row.constraintId == id.value && referencesOf(data.get()) == 3;
            auto own = id.value;
            bench.world().DestroyConstraints(&own, 1);
            const auto swing = bench.run(60);
            ctx.note("after the move", swing.text());
            if (!filled) {
                return Step::fail("the allocated row doesn't take a constraint");
            }
            // one for a single step only: neither an ID nor a buffer
            RE::hknpConstraint immediate{};
            immediate.InitImmediate(RE::hknpBodyId{ info.bodyIdA }, RE::hknpBodyId{ info.bodyIdB }, data.get());
            const bool isImmediate = (immediate.flags & std::to_underlying(RE::hknpConstraint::FlagsEnum::kIsImmediate)) != 0;
            ctx.note("immediate",
                std::format("flags {:#x}, id {:#x}, atoms {}, {} references", immediate.flags, immediate.constraintId, immediate.schemaSize, referencesOf(data.get())));
            if (referencesOf(data.get()) == 3) {
                data->RemoveReference();
            }
            if (!isImmediate || immediate.runtimeData || immediate.constraintData != data.get() || immediate.bodyIdB != info.bodyIdB) {
                return Step::fail("InitImmediate doesn't fill the constraint");
            }
            return swing.maxGap < 0.05F && swing.maxDrop > 0.5F ? Step::pass() : Step::fail("the joint doesn't hold after its table moved");
        }

        REBENCH_PROBE("R28", "joint-ball-socket", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .description = "A ball and socket: holds, is cut, gives way at its limit" }, ballSocket);
        REBENCH_PROBE("R28", "joint-hinge", Safety::Mutating, { .kind = Kind::Call, .needs = { "world" }, .description = "A hinge by world and by body space keeps its axis" },
            hinge);
        REBENCH_PROBE("R28", "joint-limited-hinge", Safety::Mutating, { .kind = Kind::Call, .needs = { "world" }, .description = "A limited hinge's limits and friction" },
            limitedHinge);
        REBENCH_PROBE("R28", "joint-hinge-motors", Safety::Mutating, { .kind = Kind::Call, .needs = { "world" }, .description = "Position, velocity and spring motors on a hinge" },
            hingeMotors);
        REBENCH_PROBE("R28", "joint-prismatic", Safety::Mutating, { .kind = Kind::Call, .needs = { "world" }, .description = "A slider's limits and motor" }, prismatic);
        REBENCH_PROBE("R28", "joint-ragdoll", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .description = "A ragdoll joint's cone, and motors that hold its pose" }, ragdoll);
        REBENCH_PROBE("R28", "joint-fixed-spring", Safety::Mutating, { .kind = Kind::Call, .needs = { "world" }, .description = "A weld, a rod and a rope" }, fixedAndSpring);
        REBENCH_PROBE("R28", "joint-breakable", Safety::Mutating, { .kind = Kind::Call, .needs = { "world" }, .description = "A breakable joint's event, and its end" }, breakable);
        REBENCH_PROBE("R28", "joint-malleable", Safety::Mutating, { .kind = Kind::Call, .needs = { "world" }, .description = "A malleable joint is softer than what it wraps" },
            malleable);
        REBENCH_PROBE("R28", "constraint-helpers", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .description = "Copies of constraint data, limits alone, limits loosened" }, helpers);
        REBENCH_PROBE("R28", "constraint-table", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .description = "A world's constraint table: moved, a row taken by hand, an immediate constraint" }, table);
    }
}
