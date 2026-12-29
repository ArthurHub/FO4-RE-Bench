// What functions of the physics do to the body of an object of the bench's own, and to a body that is only a stand-in.

#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <utility>

#include "RE/Bethesda/BSHavok.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/Projectiles.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/bhkCharacterController.h"
#include "RE/Havok/hkMatrix3.h"
#include "RE/Havok/hkbRagdollDriver.h"
#include "RE/Havok/hknpBSWorld.h"

#include "core/game/Placing.h"
#include "core/probes/R44_common.h"

namespace re_bench::probe::r44
{
    namespace
    {
        // ---- a body that is moved to a place by its velocity

        /**
         * A physics interface with one body: it says where the body and its center of mass are, and keeps the velocities it is given.
         */
        class FakePhysics : public Fake<0x100, 0x20>
        {
        public:
            FakePhysics()
            {
                answer(0x60 / 8, &tellCenter);
                answer(0x70 / 8, &tellPlace);
                answer(0x88 / 8, &keepLinear);
                answer(0x98 / 8, &keepAngular);
            }

            // the body's place, its rotation and its scale, one after the other as in hkQsTransformf
            RE::hkVector4f& place(const std::size_t a_part = 0)
            {
                return member<RE::hkVector4f>(PLACE + a_part * sizeof(RE::hkVector4f));
            }

            RE::hkVector4f& center()
            {
                return member<RE::hkVector4f>(CENTER);
            }

            RE::hkVector4f& linear()
            {
                return member<RE::hkVector4f>(LINEAR);
            }

            RE::hkVector4f& angular()
            {
                return member<RE::hkVector4f>(ANGULAR);
            }

            const void*& body()
            {
                return member<const void*>(BODY);
            }

        private:
            static constexpr std::size_t PLACE = 0x10;
            static constexpr std::size_t CENTER = 0x40;
            static constexpr std::size_t LINEAR = 0x50;
            static constexpr std::size_t ANGULAR = 0x60;
            static constexpr std::size_t BODY = 0x70;

            static void tellPlace(const void* a_physics, const void* a_body, RE::hkVector4f* a_to)
            {
                at<const void*>(a_physics, BODY) = a_body;
                for (std::size_t i = 0; i < 3; ++i) {
                    a_to[i] = at<RE::hkVector4f>(a_physics, PLACE + i * sizeof(RE::hkVector4f));
                }
            }

            static void tellCenter(const void* a_physics, const void*, RE::hkVector4f* a_to)
            {
                *a_to = at<RE::hkVector4f>(a_physics, CENTER);
            }

            static void keepLinear(const void* a_physics, const void*, const RE::hkVector4f* a_velocity)
            {
                at<RE::hkVector4f>(a_physics, LINEAR) = *a_velocity;
            }

            static void keepAngular(const void* a_physics, const void*, const RE::hkVector4f* a_velocity)
            {
                at<RE::hkVector4f>(a_physics, ANGULAR) = *a_velocity;
            }
        };

        /**
         * A body with its center of mass off its origin, turned about z: its center goes to where the new place has it, and it turns by the
         * difference, both within the time given.
         */
        void judgeKeyFrame(Checks& a_tally)
        {
            const auto turn = [](const float a_angle) {
                return RE::hkVector4f{ 0.0F, 0.0F, std::sin(a_angle / 2.0F), std::cos(a_angle / 2.0F) };
            };
            constexpr float INVERSE = 60.0F;
            constexpr float FROM = 0.3F;
            const RE::hkVector4f before{ 1.0F, 2.0F, 3.0F, 0.0F };
            const RE::hkVector4f after{ 1.5F, 1.75F, 3.25F, 0.0F };
            const RE::hkVector4f center{ 0.2F, 0.1F, 0.4F, 0.0F };
            for (const float to : { 0.8F, -0.1F, FROM }) {
                FakePhysics physics;
                physics.place() = before;
                physics.place(1) = turn(FROM);
                physics.place(2) = RE::hkVector4f{ 1.0F, 1.0F, 1.0F, 1.0F };
                physics.center() = center;
                physics.linear() = RE::hkVector4f{ -7.0F, -7.0F, -7.0F, 0.0F };
                physics.angular() = physics.linear();
                RE::hkQuaternionf rotation;
                rotation.vec = turn(to);
                std::uint64_t body = 0;
                RE::hkbPhysicsUtils::ApplyHardKeyFrame(physics.as<RE::hkbPhysicsInterface>(), after, rotation, INVERSE, reinterpret_cast<RE::hkReferencedObject*>(&body));
                const auto turned = [&](const float a_angle) {
                    return std::pair{ center.x * std::cos(a_angle) - center.y * std::sin(a_angle), center.x * std::sin(a_angle) + center.y * std::cos(a_angle) };
                };
                const auto [oldX, oldY] = turned(FROM);
                const auto [newX, newY] = turned(to);
                const std::array wanted{ (after.x + newX - before.x - oldX) * INVERSE,
                    (after.y + newY - before.y - oldY) * INVERSE,
                    (after.z - before.z) * INVERSE,
                    0.0F,
                    0.0F,
                    (to - FROM) * INVERSE };
                const std::array seen{ physics.linear().x, physics.linear().y, physics.linear().z, physics.angular().x, physics.angular().y, physics.angular().z };
                bool holds = physics.body() == &body;
                for (std::size_t i = 0; i < seen.size(); ++i) {
                    holds = holds && isNear(seen[i], wanted[i], 0.05F);
                }
                a_tally.check("hkbPhysicsUtils::ApplyHardKeyFrame", holds, [&] {
                    return std::format("the velocities are ({}), not ({})", numbers(seen), numbers(wanted));
                });
            }
        }

        // ---- a placed object's body

        constexpr std::uint32_t DYNAMIC = 1U << 1;
        constexpr std::uint32_t ACTIVE = std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive);
        constexpr std::uint32_t NO_CACHES = 1U << 10;

        /**
         * The placed object's body, read anew each frame.
         */
        struct Body
        {
            RE::NiPointer<RE::TESObjectREFR> reference;
            RE::NiAVObject* root = nullptr;
            RE::bhkNPCollisionObject* collision = nullptr;
            RE::bhkWorld* world = nullptr;
            RE::hknpBSWorld* havok = nullptr;
            RE::hknpBodyId id{ 0x7FFFFFFF };

            [[nodiscard]] bool isThere() const
            {
                return havok && id.value != 0x7FFFFFFF && world->IsBodyAdded(id);
            }

            [[nodiscard]] RE::hknpBody data() const
            {
                const RE::hknpBSWorld::ReadLock lock{ *havok };
                return havok->GetBody(id);
            }

            [[nodiscard]] bool isAwake() const
            {
                return (data().flags & ACTIVE) != 0;
            }
        };

        Body bodyOf(const RE::ObjectRefHandle& a_handle)
        {
            Body body;
            body.reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            body.world = cell ? cell->GetbhkWorld() : nullptr;
            body.havok = body.world ? RE::hknpBSWorld::FromBhkWorld(body.world) : nullptr;
            body.root = body.reference ? body.reference->Get3D() : nullptr;
            body.collision = body.root ? RE::bhkUtilFunctions::FindFirstCollisionObject(body.root) : nullptr;
            body.id = body.collision ? body.collision->GetBodyId() : RE::hknpBodyId{ 0x7FFFFFFF };
            return body;
        }

        /**
         * A body with a velocity of its own is pushed from two sides: the velocity it gets on top points away from the source and is as large
         * as the strength, however far the source is.
         */
        void judgeImpulse(Checks& a_tally, const Body& a_body)
        {
            const RE::hknpBSWorld::WriteLock lock{ *a_body.havok };
            const RE::hkVector4f before{ 0.25F, -0.5F, 0.125F, 0.0F };
            const RE::hkVector4f none{ 0.0F, 0.0F, 0.0F, 0.0F };
            const auto place = a_body.havok->GetBodyPosition(a_body.id);

            struct Push
            {
                RE::NiPoint3 way;
                float distance;
                float strength;
            };

            for (const auto& [way, distance, strength] : { Push{ { 0.6F, 0.0F, 0.8F }, 2.0F, 0.5F }, Push{ { 0.0F, -0.8F, 0.6F }, 5.0F, 1.5F } }) {
                a_body.havok->SetBodyVelocity(a_body.id, before, none);
                const RE::hkVector4f source{ place.x - way.x * distance, place.y - way.y * distance, place.z - way.z * distance, 0.0F };
                RE::TESHavokUtilities::AddExplosionImpulse(a_body.root, source, strength, nullptr);
                RE::hkVector4f linear;
                RE::hkVector4f angular;
                a_body.havok->GetBodyVelocity(a_body.id, linear, angular);
                const RE::NiPoint3 added{ linear.x - before.x, linear.y - before.y, linear.z - before.z };
                a_tally.check("TESHavokUtilities::AddExplosionImpulse", isNear(added, way * strength, 0.01F), [&] {
                    return std::format("a push of {} towards {} adds {}", strength, text(way), text(added));
                });
            }
            a_body.havok->SetBodyVelocity(a_body.id, none, none);
        }

        /**
         * The body has nothing attached, so the mass of the whole is its own: the one its file has, which the function adds up, and the one
         * its motion moves with, which the function doesn't read and which is packed into sixteen bits.
         */
        void judgeMass(Checks& a_tally, const Body& a_body)
        {
            constexpr auto BINDING = "bhkUtilFunctions::ComputeAttachedBodySystemMass";
            if (a_body.data().nextAttachedBodyId != a_body.id.value) {
                return a_tally.leave({ BINDING }, "the body has others attached");
            }
            const float wanted = a_body.collision->GetMass();
            if (!isNear(a_body.collision->GetMassFromSystemData(), wanted, 0.02F * wanted)) {
                return a_tally.leave({ BINDING }, "the body moves with another mass than its file has");
            }
            const float mass = RE::bhkUtilFunctions::ComputeAttachedBodySystemMass(*a_body.havok, a_body.id);
            a_tally.check(BINDING, wanted > 0.0F && isNear(mass, wanted, 0.02F * wanted), [&] {
                return std::format("gives {}, and the body's own mass is {}", mass, wanted);
            });
        }

        /**
         * A stand-in for a projectile is asked with the stimpak's collision object, whose body is in the world, and with one that has no
         * body. Without a cell or a collision object the answer is no.
         */
        void judgeDetached(Checks& a_tally, const Body& a_body, RE::TESObjectCELL* a_cell)
        {
            constexpr auto BINDING = "Projectile::HavokDetached";
            Blank<RE::bhkNPCollisionObject> bodiless;
            const auto ask = [&](const void* a_collision, RE::TESObjectCELL* a_in) {
                Fake<0x200> projectile;
                auto* fields = projectile.as<RE::Projectile>();
                at<const void*>(&fields->collisionObject, 0) = a_collision;
                fields->parentCell = a_in;
                return fields->HavokDetached();
            };
            a_tally.answer(BINDING, ask(a_body.collision, a_cell), false);
            a_tally.answer(BINDING, ask(&*bodiless, a_cell), true);
            a_tally.answer(BINDING, ask(nullptr, a_cell), false);
            a_tally.answer(BINDING, ask(&*bodiless, nullptr), false);
        }

        /**
         * The caches of a sleeping body are marked as useless, and the box they were made for is emptied; a body that is awake isn't changed.
         */
        void judgeCaches(Checks& a_tally, const Body& a_body, const bool a_sleeps)
        {
            constexpr auto BINDING = "hknpWorld::InvalidateInactiveCachesForBodies";
            constexpr std::size_t FORMER_BOXES = 0x38;
            const RE::hknpBSWorld::WriteLock lock{ *a_body.havok };
            const auto& body = a_body.havok->GetBody(a_body.id);
            const auto& former = at<std::array<std::uint16_t, 8>*>(a_body.havok, FORMER_BOXES)[a_body.id.value];
            constexpr std::array<std::uint16_t, 8> EMPTY{ 0xFFFF, 0xFFFF, 0xFFFF, 0, 0, 0, 0, 0 };
            const bool isMarked = (body.flags & NO_CACHES) != 0;
            const auto before = former;
            if ((body.flags & DYNAMIC) == 0 || isMarked || (a_sleeps && before == EMPTY)) {
                return a_tally.leave({ BINDING }, "the body has no caches to lose");
            }
            RE::hknpBodyId id = a_body.id;
            RE::hkArray<RE::hknpBodyId> bodies;
            // the array only looks at the bench's own memory, and says so
            at<RE::hknpBodyId*>(&bodies, 0x0) = &id;
            at<std::int32_t>(&bodies, 0x8) = 1;
            at<std::uint32_t>(&bodies, 0xC) = 0x80000001;
            a_body.havok->InvalidateInactiveCachesForBodies(bodies);
            const bool marked = (body.flags & NO_CACHES) != 0;
            a_tally.answer(BINDING, marked, a_sleeps);
            a_tally.check(BINDING, former == (a_sleeps ? EMPTY : before), [&] {
                return std::format("the body sleeps: {}; its caches are marked: {}, and its box starts with {:#x}, {:#x} before", a_sleeps, marked, former[0], before[0]);
            });
            at<RE::hknpBodyId*>(&bodies, 0x0) = nullptr;
            at<std::int32_t>(&bodies, 0x8) = 0;
            at<std::uint32_t>(&bodies, 0xC) = 0x80000000;
        }

        /**
         * Wakes what is in the body's box, as something with a filter info would.
         */
        void wake(const Body& a_body, const std::uint32_t a_filter)
        {
            const RE::hknpBSWorld::WriteLock lock{ *a_body.havok };
            const auto box = a_body.havok->GetBody(a_body.id).aabb;
            a_body.havok->ActivateFilteredBodiesInAabb16(box, a_filter, 0);
        }

        enum : std::uint32_t
        {
            kPlace,
            kLoad,
            kFall,
            kSleep,
            kLeftAlone,
            kWoken
        };

        struct State
        {
            Phase phase;
            RE::ObjectRefHandle object;
            Checks tally;
        };

        Step finish(Context& a_ctx, State& a_state, Step a_step)
        {
            if (const auto reference = a_state.object ? a_state.object.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                a_ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_state.object.reset();
            return a_step;
        }

        /**
         * A stimpak in front of the player: pushed once its body is there, and asked to wake once it has fallen asleep.
         */
        Step judgeBody(Context& a_ctx)
        {
            constexpr std::uint32_t LOADS_MOST = 300;
            constexpr std::uint32_t SETTLED = 40;
            constexpr std::uint32_t ASLEEP_MOST = 2000;
            constexpr std::uint32_t WAKES_MOST = 10;
            constexpr RE::TESFormID STIMPAK = 0x23736;
            constexpr float DISTANCE = 120.0F;
            constexpr float HEIGHT = 40.0F;
            // the filter's rules: an info with this bit collides with nothing, one without a group with everything
            constexpr std::uint32_t NEVER = 1U << 14;
            constexpr std::uint32_t ALWAYS = 0;
            constexpr auto WAKE = "hknpWorld::ActivateFilteredBodiesInAabb16";
            auto& state = a_ctx.state<State>();
            if (state.phase.at == kPlace) {
                judgeKeyFrame(state.tally);
                auto* item = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * DISTANCE;
                position.y += std::cos(player.data.angle.z) * DISTANCE;
                position.z += HEIGHT;
                state.object = item ? f4cf::game::placeInWorld(*item, position, 0.0F) : RE::ObjectRefHandle{};
                const auto reference = state.object ? state.object.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the stimpak wasn't placed");
                }
                a_ctx.ownRef(reference->GetFormID());
                return state.phase.to(a_ctx, kLoad);
            }
            const auto body = bodyOf(state.object);
            const auto waited = state.phase.waited(a_ctx);
            if (!body.isThere()) {
                if (state.phase.at == kLoad && waited <= LOADS_MOST) {
                    return Step::next();
                }
                state.tally.leave({ "TESHavokUtilities::AddExplosionImpulse", WAKE }, "the stimpak has no body");
                return finish(a_ctx, state, state.tally.result(a_ctx));
            }
            switch (state.phase.at) {
            case kLoad:
                return state.phase.to(a_ctx, kFall);
            case kFall:
                if (waited < SETTLED) {
                    return Step::next();
                }
                judgeImpulse(state.tally, body);
                judgeMass(state.tally, body);
                judgeDetached(state.tally, body, RE::PlayerCharacter::GetSingleton()->parentCell);
                if (body.isAwake()) {
                    judgeCaches(state.tally, body, false);
                }
                return state.phase.to(a_ctx, kSleep);
            case kSleep:
                if (body.isAwake()) {
                    if (waited <= ASLEEP_MOST) {
                        return Step::next();
                    }
                    state.tally.leave({ WAKE }, "the stimpak doesn't fall asleep");
                    return finish(a_ctx, state, state.tally.result(a_ctx));
                }
                judgeCaches(state.tally, body, true);
                wake(body, NEVER);
                return state.phase.to(a_ctx, kLeftAlone);
            case kLeftAlone:
                if (waited < WAKES_MOST) {
                    return Step::next();
                }
                state.tally.answer(WAKE, body.isAwake(), false);
                wake(body, ALWAYS);
                return state.phase.to(a_ctx, kWoken);
            default:
                if (!body.isAwake() && waited < WAKES_MOST) {
                    return Step::next();
                }
                state.tally.answer(WAKE, body.isAwake(), true);
                return finish(a_ctx, state, state.tally.result(a_ctx));
            }
        }

        REBENCH_PROBE("R44", "own-body", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 2700,
                .description = "a stimpak's body: the push of an explosion, its mass, whether a projectile with it has lost its body, its caches while it sleeps and waking by a "
                               "box and a filter; and a stand-in for a "
                               "body that is moved to a place" },
            judgeBody);
    }
}
