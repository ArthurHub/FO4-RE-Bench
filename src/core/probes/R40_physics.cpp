// What functions of the physics do to the body of an object of the probe's own.

#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "RE/Bethesda/BSHavok.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/bhkCharacterController.h"
#include "RE/Havok/hkAabb.h"
#include "RE/Havok/hknpBSWorld.h"
#include "RE/Havok/hknpShape.h"

#include "core/game/Placing.h"
#include "core/probes/R40_common.h"

namespace re_bench::probe::r40
{
    namespace
    {
        constexpr std::uint32_t ACTIVE = std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive);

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

            [[nodiscard]] std::uint32_t flags() const
            {
                const RE::hknpBSWorld::ReadLock lock{ *havok };
                return static_cast<std::uint32_t>(havok->GetBody(id).flags);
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

        float lengthOf(const RE::hkVector4f& a_one, const RE::hkVector4f& a_other)
        {
            return std::sqrt((a_one.x - a_other.x) * (a_one.x - a_other.x) + (a_one.y - a_other.y) * (a_one.y - a_other.y) + (a_one.z - a_other.z) * (a_one.z - a_other.z));
        }

        /**
         * Twice the angular impulse changes the angular velocity twice as much, and none leaves the linear one other than it was.
         */
        template <class Push>
        void judgeSpin(Tally& a_tally, const std::string_view a_binding, const Body& a_body, Push&& a_push)
        {
            const RE::hknpBSWorld::WriteLock lock{ *a_body.havok };
            RE::hkVector4f zero{ 0.0F, 0.0F, 0.0F, 0.0F };
            const auto changeFor = [&](const float a_size) {
                a_body.havok->SetBodyVelocity(a_body.id, zero, zero);
                RE::hkVector4f impulse{ 0.0F, 0.0F, a_size, 0.0F };
                a_push(impulse);
                RE::hkVector4f linear;
                RE::hkVector4f angular;
                a_body.havok->GetBodyVelocity(a_body.id, linear, angular);
                return std::pair{ lengthOf(angular, zero), lengthOf(linear, zero) };
            };
            const auto [once, moved] = changeFor(0.001F);
            const auto [twice, movedToo] = changeFor(0.002F);
            a_body.havok->SetBodyVelocity(a_body.id, zero, zero);
            a_tally.check(a_binding, once > 1.0E-5F && std::abs(twice - once * 2.0F) < once * 0.05F && moved < 1.0E-4F && movedToo < 1.0E-4F, [&] {
                return std::format("it turns at {} after an impulse and at {} after twice as much, and moves at {}", once, twice, moved);
            });
        }

        /**
         * The layer is the filter's low seven bits, the group its high sixteen; 0 leaves either.
         */
        void judgeLayer(Tally& a_tally, const Body& a_body)
        {
            constexpr std::uint32_t LAYER = 0x7F;
            constexpr std::uint32_t GROUP = 0x4321;
            const auto filter = [&] {
                const RE::hknpBSWorld::ReadLock lock{ *a_body.havok };
                return a_body.havok->GetBody(a_body.id).collisionFilterInfo;
            };
            const auto before = filter();
            const auto judge = [&](const RE::COL_LAYER a_layer, const std::uint32_t a_group, const std::uint32_t a_wantedLayer, const std::uint32_t a_wantedGroup) {
                RE::bhkUtilFunctions::SetLayerAndGroup(a_body.root, a_layer, a_group);
                const auto after = filter();
                a_tally.check("bhkUtilFunctions::SetLayerAndGroup", (after & LAYER) == a_wantedLayer && after >> 16 == a_wantedGroup, [&] {
                    return std::format("layer {} and group {:X} gave the filter {:X}, {:X} before", std::to_underlying(a_layer), a_group, after, before);
                });
            };
            const auto weapon = RE::COL_LAYER::kWeapon;
            judge(weapon, 0, std::to_underlying(weapon), before >> 16);
            judge(RE::COL_LAYER::kUnidentified, GROUP, std::to_underlying(weapon), GROUP);
            judge(static_cast<RE::COL_LAYER>(before & LAYER), before >> 16, before & LAYER, before >> 16 != 0 ? before >> 16 : GROUP);
        }

        /**
         * The object counts as moving, by a flag of its collision object, until it is told otherwise; the answer is whether that is new.
         */
        void judgeMoving(Tally& a_tally, const Body& a_body)
        {
            constexpr std::string_view NAME = "TESHavokUtilities::NotifyReferenceOfDynamicMovement";
            constexpr std::size_t FLAGS_AT = 0x18;
            constexpr std::uint16_t MOVING = 1U << 2;
            const auto* direct = a_body.root->collisionObject.get();
            if (static_cast<const void*>(direct) != a_body.collision) {
                return;
            }
            const auto isMoving = [&] {
                return (at<std::uint16_t>(a_body.collision, FLAGS_AT) & MOVING) != 0;
            };
            // telling it that it moves sets a second flag, which nothing takes away again
            const Swapped<std::uint16_t> kept(at<std::uint16_t>(a_body.collision, FLAGS_AT), at<std::uint16_t>(a_body.collision, FLAGS_AT));
            const bool before = isMoving();
            for (const bool wanted : { !before, !before, before, before }) {
                const bool was = isMoving();
                a_tally.answer(NAME, RE::TESHavokUtilities::NotifyReferenceOfDynamicMovement(*a_body.reference, wanted), was != wanted);
                a_tally.check(NAME, isMoving() == wanted, [&] {
                    return std::format("told {} and it is {}", wanted, isMoving());
                });
            }
        }

        /**
         * A shape scaled by two is twice as wide as itself in each direction, as the shape's own box says.
         */
        void judgeScale(Tally& a_tally, const Body& a_body)
        {
            const RE::hknpShape* shape = nullptr;
            {
                const RE::hknpBSWorld::ReadLock lock{ *a_body.havok };
                shape = a_body.havok->GetBody(a_body.id).shape;
            }
            if (!shape) {
                return;
            }
            const auto extents = [](const RE::hknpShape& a_shape) {
                RE::hkTransformf none;
                none.SetIdentity();
                RE::hkAabb box;
                a_shape.CalcAabb(none, box);
                return std::array<float, 3>{ box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z };
            };
            const RE::hkVector4f two{ 2.0F, 2.0F, 2.0F, 2.0F };
            auto* scaled = RE::bhkUtilFunctions::ScaleShape(*shape, two);
            const auto before = extents(*shape);
            const auto after = scaled ? extents(*scaled) : std::array<float, 3>{};
            bool isTwice = scaled && scaled != shape;
            for (std::size_t i = 0; i < before.size(); ++i) {
                isTwice = isTwice && before[i] > 0.0F && std::abs(after[i] / before[i] - 2.0F) < 0.2F;
            }
            a_tally.check("bhkUtilFunctions::ScaleShape", isTwice, [&] {
                return std::format("({}, {}, {}) became ({}, {}, {})", before[0], before[1], before[2], after[0], after[1], after[2]);
            });
            if (scaled) {
                scaled->RemoveReference();
            }
        }

        struct State
        {
            Phase phase;
            RE::ObjectRefHandle object;
            Tally tally;
        };

        Step finish(Context& a_ctx, State& a_state, Step a_step)
        {
            if (const auto reference = a_state.object ? a_state.object.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                a_ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_state.object.reset();
            return a_step;
        }

        /**
         * A stimpak in front of the player: it is judged once its body is there, and woken by its own box once it has fallen asleep.
         */
        Step judgeBody(Context& a_ctx)
        {
            constexpr std::uint32_t MOST = 300;
            constexpr std::uint32_t SETTLED = 40;
            constexpr std::uint32_t ASLEEP_MOST = 2000;
            constexpr std::uint32_t WAKES_MOST = 10;
            constexpr RE::TESFormID STIMPAK = 0x23736;
            constexpr float DISTANCE = 120.0F;
            constexpr float HEIGHT = 40.0F;
            constexpr std::string_view WAKE = "hknpWorld::ActivateBodiesInAabb16";
            auto& state = a_ctx.state<State>();
            if (state.phase.at == 0) {
                auto* item = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * DISTANCE;
                position.y += std::cos(player.data.angle.z) * DISTANCE;
                position.z += HEIGHT;
                state.object = item ? game::placeInWorld(*item, position, 0.0F) : RE::ObjectRefHandle{};
                const auto reference = state.object ? state.object.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the stimpak wasn't placed");
                }
                a_ctx.ownRef(reference->GetFormID());
                return state.phase.to(a_ctx, 1);
            }
            const auto body = bodyOf(state.object);
            if (state.phase.at == 1) {
                if (!body.isThere()) {
                    if (state.phase.waited(a_ctx) == MOST / 2 && body.root) {
                        RE::bhkWorld::Activate(body.root, true, true, true);
                    }
                    return state.phase.waited(a_ctx) > MOST ? finish(a_ctx, state, Step::skip("the stimpak got no body")) : Step::next();
                }
                return state.phase.to(a_ctx, 2);
            }
            if (!body.isThere()) {
                return finish(a_ctx, state, Step::skip("the stimpak lost its body"));
            }
            if (state.phase.at == 2) {
                if (state.phase.waited(a_ctx) < SETTLED) {
                    return Step::next();
                }
                judgeSpin(state.tally, "hknpBSWorld::ApplyBodyAngularImpulse", body, [&](RE::hkVector4f& a_impulse) {
                    body.havok->ApplyBodyAngularImpulse(body.id, a_impulse);
                });
                judgeSpin(state.tally, "bhkNPCollisionObject::ApplyAngularImpulse", body, [&](RE::hkVector4f& a_impulse) {
                    body.collision->ApplyAngularImpulse(a_impulse);
                });
                judgeLayer(state.tally, body);
                judgeMoving(state.tally, body);
                judgeScale(state.tally, body);
                return state.phase.to(a_ctx, 3);
            }
            const bool isActive = (body.flags() & ACTIVE) != 0;
            if (state.phase.at == 3) {
                if (isActive) {
                    return state.phase.waited(a_ctx) > ASLEEP_MOST ? finish(a_ctx, state, state.tally.result(a_ctx)) : Step::next();
                }
                const RE::hknpBSWorld::WriteLock lock{ *body.havok };
                const auto box = body.havok->GetBody(body.id).aabb;
                body.havok->ActivateBodiesInAabb16(box);
                return state.phase.to(a_ctx, 4);
            }
            if (!isActive && state.phase.waited(a_ctx) < WAKES_MOST) {
                return Step::next();
            }
            state.tally.check(WAKE, isActive, [] {
                return std::string("the body still sleeps");
            });
            return finish(a_ctx, state, state.tally.result(a_ctx));
        }

        REBENCH_PROBE("R40", "own-body", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 2700,
                .description = "a stimpak's body: spin, collision layer and group, the moving flag, a scaled shape, and waking by its box",
            },
            judgeBody);
    }
}
