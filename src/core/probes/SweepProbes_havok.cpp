// The VR: checked sweep, area havok: the collision object's and the world's setters and queries that no probe proved
// yet, each read back from the body or its motion. Every probe places a stimpak of its own and deletes it again.

#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <memory>
#include <thread>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_havok
{
    namespace
    {
        constexpr std::uint32_t STIMPAK = 0x23736;
        constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;
        constexpr std::uint32_t PLACING_FRAMES = 240;
        constexpr std::uint32_t SETTLING_FRAMES = 30;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        bool isClose(const float left, const float right, const float tolerance)
        {
            return std::abs(left - right) <= tolerance;
        }

        bool isClose(const RE::hkVector4f& left, const RE::hkVector4f& right, const float tolerance)
        {
            return isClose(left.x, right.x, tolerance) && isClose(left.y, right.y, tolerance) && isClose(left.z, right.z, tolerance);
        }

        std::string text(const RE::hkVector4f& v)
        {
            return std::format("{:.3f} {:.3f} {:.3f}", v.x, v.y, v.z);
        }

        /**
         * The motion's inverse mass as the engine reads it: the packed 16 bits are the top half of a float (VR 0x1E08C7A,
         * SetMass's punpcklwd against zero).
         */
        float inverseMass(const RE::hknpMotion& motion)
        {
            return std::bit_cast<float>(static_cast<std::uint32_t>(static_cast<std::uint16_t>(motion.packedInverseInertia[3])) << 16);
        }

        RE::bhkWorld* playerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            return cell ? cell->GetbhkWorld() : nullptr;
        }

        /**
         * The stimpak a probe placed, with what Havok has of it once its 3D is loaded.
         */
        struct PlacedBody
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0; // the frames since its body was found
            std::uint32_t mark = 0; // a frame a probe waits from
            bool woken = false;

            RE::NiPointer<RE::TESObjectREFR> reference;
            RE::NiAVObject* root = nullptr;
            RE::bhkNPCollisionObject* collision = nullptr;
            RE::bhkWorld* world = nullptr;
            RE::hknpBSWorld* havok = nullptr;
            RE::hknpBodyId id{ NO_BODY };
        };

        /**
         * Places the stimpak in front of the player on the first call, then waits for its body in the broad phase.
         * Nothing while it waits; an error text, or an empty one once everything in `placed` is there.
         */
        std::optional<std::string> findBody(Context& ctx, PlacedBody& placed)
        {
            if (ctx.step() == 0) {
                constexpr float DISTANCE = 120.0f;
                constexpr float HEIGHT = 60.0f;
                auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                if (!object) {
                    return "there is no stimpak";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * DISTANCE;
                position.y += std::cos(player.data.angle.z) * DISTANCE;
                position.z += HEIGHT;
                placed.handle = f4cf::game::placeInWorld(*object, position, 0.0f);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the stimpak wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            placed.reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            placed.world = playerWorld();
            placed.havok = RE::hknpBSWorld::FromBhkWorld(placed.world);
            placed.root = placed.reference ? placed.reference->Get3D() : nullptr;
            placed.collision = placed.root ? RE::bhkUtilFunctions::FindFirstCollisionObject(placed.root) : nullptr;
            placed.id = placed.collision ? placed.collision->GetBodyId() : RE::hknpBodyId{ NO_BODY };
            if (placed.havok && placed.id.value != NO_BODY && placed.world->IsBodyAdded(placed.id)) {
                bool inBroadPhase = false;
                {
                    const RE::hknpBSWorld::ReadLock lock{ *placed.havok };
                    inBroadPhase = placed.havok->GetBody(placed.id).broadPhaseId != 0xFFFFFFFF;
                }
                if (!inBroadPhase && !placed.woken) {
                    // on 1.11.240 a placed body can wait to be added until something wakes it
                    placed.woken = RE::bhkWorld::Activate(placed.root, true, true, true);
                }
                if (inBroadPhase && ++placed.since >= SETTLING_FRAMES) {
                    return "";
                }
            }
            if (++placed.waited > PLACING_FRAMES) {
                return std::format("no body after {} frames: 3D {}, collision object {}, body ID {:X}",
                    PLACING_FRAMES,
                    className(placed.root),
                    className(placed.collision),
                    placed.id.value);
            }
            return std::nullopt;
        }

        /**
         * Deletes the placed stimpak and answers with the probe's outcome.
         */
        Step finish(Context& ctx, PlacedBody& placed, Step outcome)
        {
            if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            placed = {};
            return outcome;
        }

        /**
         * A probe on a placed body: check runs each frame from the one the body is there, and answers when it is done.
         */
        template <class Check>
        Step withBody(Context& ctx, PlacedBody& placed, Check check)
        {
            const auto found = findBody(ctx, placed);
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
         * A copy of the body's motion, read under the world's lock.
         */
        RE::hknpMotion motionOf(const PlacedBody& placed)
        {
            const RE::hknpBSWorld::ReadLock lock{ *placed.havok };
            return *placed.havok->GetBodyMotion(placed.id);
        }

        /**
         * The motion's angular velocity turned into world space: the motion keeps it in the body's own axes, the setters
         * take it in the world's.
         */
        RE::hkVector4f worldAngularVelocity(const RE::hknpMotion& motion)
        {
            const auto& q = motion.orientation;
            const auto& v = motion.angularVelocity;
            const auto cross = [](const RE::hkVector4f& a, const RE::hkVector4f& b) {
                return RE::hkVector4f{ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x, 0.0f };
            };
            const RE::hkVector4f axis{ q.x, q.y, q.z, 0.0f };
            const auto once = cross(axis, v);
            const auto twice = cross(axis, once);
            return { v.x + 2.0f * (q.w * once.x + twice.x), v.y + 2.0f * (q.w * once.y + twice.y), v.z + 2.0f * (q.w * once.z + twice.z), 0.0f };
        }

        /**
         * The collision object's own setters and getters, which take the world's lock themselves: each is read back
         * from the motion. Gives what is wrong, nothing when all is right; the mass ends as it was.
         */
        std::string checkCollisionObject(Context& ctx, PlacedBody& placed)
        {
            auto* collision = placed.collision;
            RE::bhkWorld::Activate(placed.root, true, true, true);

            RE::hkVector4f linear{ 0.2f, -0.1f, 1.5f, 0.0f };
            collision->SetLinearVelocity(linear);
            if (const auto motion = motionOf(placed); !isClose(motion.linearVelocity, linear, 0.01f)) {
                return std::format("SetLinearVelocity({}) reads back {}", text(linear), text(motion.linearVelocity));
            }
            RE::hkVector4f angular{ 0.0f, 0.0f, 0.75f, 0.0f };
            collision->SetAngularVelocity(angular);
            if (const auto motion = motionOf(placed); !isClose(worldAngularVelocity(motion), angular, 0.01f) || !isClose(motion.linearVelocity, linear, 0.01f)) {
                return std::format("SetAngularVelocity({}) reads back {}, linear {}", text(angular), text(worldAngularVelocity(motion)), text(motion.linearVelocity));
            }
            RE::hkVector4f bothLinear{ -0.3f, 0.4f, 1.0f, 0.0f };
            RE::hkVector4f bothAngular{ 0.5f, 0.0f, 0.0f, 0.0f };
            collision->SetVelocity(bothLinear, bothAngular);
            if (const auto motion = motionOf(placed); !isClose(motion.linearVelocity, bothLinear, 0.01f) || !isClose(worldAngularVelocity(motion), bothAngular, 0.01f)) {
                return std::format("SetVelocity reads back {}, {}", text(motion.linearVelocity), text(worldAngularVelocity(motion)));
            }

            const auto motion = motionOf(placed);
            RE::hkVector4f previous;
            if (!collision->GetPreviousLinearVelocity(previous)) {
                return "GetPreviousLinearVelocity is false for a body in the world";
            }
            RE::hkVector4f center;
            collision->GetCenterOfMassInWorld(center);
            ctx.note("previous step's velocity, center of mass", std::format("{}; {}", text(previous), text(center)));
            if (!isClose(previous, motion.previousStepLinearVelocity, 1e-5f)) {
                return std::format("GetPreviousLinearVelocity gives {}, the motion has {}", text(previous), text(motion.previousStepLinearVelocity));
            }
            if (!isClose(center, motion.position, 1e-5f)) {
                return std::format("GetCenterOfMassInWorld gives {}, the motion is at {}", text(center), text(motion.position));
            }

            // an impulse at the center of mass changes the linear velocity by impulse times inverse mass, and nothing else
            const float invMass = inverseMass(motion);
            ctx.note("inverse mass", std::format("{:.5f}", invMass));
            if (!(invMass > 0.0f)) {
                return "the stimpak's motion has no inverse mass";
            }
            RE::hkVector4f impulse{ 0.0f, 0.0f, 0.05f / invMass, 0.0f };
            collision->ApplyLinearImpulse(impulse);
            const auto afterLinear = motionOf(placed);
            const float linearGain = afterLinear.linearVelocity.z - motion.linearVelocity.z;
            RE::hkVector4f at = afterLinear.position;
            collision->ApplyPointImpulseAt(impulse, at);
            const auto afterPoint = motionOf(placed);
            const float pointGain = afterPoint.linearVelocity.z - afterLinear.linearVelocity.z;
            ctx.note("velocity gained", std::format("{:.4f} by ApplyLinearImpulse, {:.4f} by ApplyPointImpulseAt the center, 0.05 expected", linearGain, pointGain));
            if (!isClose(linearGain, 0.05f, 0.002f)) {
                return "ApplyLinearImpulse didn't add impulse times inverse mass";
            }
            if (!isClose(pointGain, 0.05f, 0.002f) || !isClose(afterPoint.angularVelocity, afterLinear.angularVelocity, 0.01f)) {
                return "ApplyPointImpulseAt the center of mass didn't add impulse times inverse mass alone";
            }

            // SetMass takes the mass, and the motion keeps its inverse
            const float mass = 1.0f / invMass;
            collision->SetMass(mass * 2.0f);
            const float doubled = inverseMass(motionOf(placed));
            collision->SetMass(mass);
            const float restored = inverseMass(motionOf(placed));
            ctx.note("inverse mass by SetMass", std::format("{:.5f} for twice the mass, {:.5f} again", doubled, restored));
            if (!isClose(doubled * 2.0f, invMass, invMass * 0.02f) || !isClose(restored, invMass, invMass * 0.02f)) {
                return "SetMass doesn't give the motion the inverse of the mass";
            }
            return {};
        }

        /**
         * A body of the world with another material than `a_own`, whose material is one the library has: its ID, or own.
         */
        std::uint16_t otherMaterial(const RE::hknpBSWorld& havok, const std::uint16_t a_own, const RE::hknpBodyId a_skip)
        {
            constexpr std::int32_t LOOKED_AT = 4096;
            const auto& bodies = havok.bodyManager.bodies;
            const auto count = (std::min)(static_cast<std::int32_t>(bodies.size()), LOOKED_AT);
            for (std::int32_t i = 0; i < count; ++i) {
                const auto& body = bodies[i];
                if (body.bodyId.value == static_cast<std::uint32_t>(i) && body.bodyId.value != a_skip.value && body.materialId.value != a_own && body.materialId.value != 0xFFFF) {
                    return body.materialId.value;
                }
            }
            return a_own;
        }

        /**
         * hknpWorld's setters that no probe read back: motion properties, material, and the hard key frame's velocities.
         */
        std::string checkWorldSetters(Context& ctx, PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            RE::hknpWorld& base = havok;
            {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                const auto& body = havok.GetBody(placed.id);
                const auto& motion = *havok.GetBodyMotion(placed.id);

                const auto ownProperties = motion.motionPropertiesId;
                const std::uint16_t otherProperties = ownProperties == 1 ? 2 : 1; // the DYNAMIC and KEYFRAMED presets
                base.SetBodyMotionProperties(placed.id, { otherProperties });
                const auto changed = motion.motionPropertiesId;
                base.SetBodyMotionProperties(placed.id, { ownProperties });
                ctx.note("motion properties", std::format("{} -> {} -> {}", ownProperties, changed, motion.motionPropertiesId));
                if (changed != otherProperties || motion.motionPropertiesId != ownProperties) {
                    return "SetBodyMotionProperties doesn't read back from the motion";
                }

                const auto ownMaterial = body.materialId.value;
                const auto other = otherMaterial(havok, ownMaterial, placed.id);
                if (other == ownMaterial) {
                    return "no other body with another material to borrow one from";
                }
                RE::hknpMaterialId borrowed;
                borrowed.value = other;
                RE::hknpMaterialId own;
                own.value = ownMaterial;
                base.SetBodyMaterial(placed.id, borrowed);
                const auto set = body.materialId.value;
                base.SetBodyMaterial(placed.id, own);
                ctx.note("material", std::format("{} -> {} -> {}", ownMaterial, set, body.materialId.value));
                if (set != other || body.materialId.value != ownMaterial) {
                    return "SetBodyMaterial doesn't read back from the body";
                }
            }

            // the velocities that bring the body 0.1 up in 0.1 s without a turn; ComputeHardKeyFrame takes the lock itself
            constexpr float STEP = 0.1f;
            alignas(16) float target[4]{};
            alignas(16) float rotation[4]{};
            {
                const RE::hknpBSWorld::ReadLock lock{ havok };
                const auto& body = havok.GetBody(placed.id);
                const auto& motion = *havok.GetBodyMotion(placed.id);
                target[0] = body.translation[0];
                target[1] = body.translation[1];
                target[2] = body.translation[2] + STEP;
                rotation[0] = motion.orientation.x;
                rotation[1] = motion.orientation.y;
                rotation[2] = motion.orientation.z;
                rotation[3] = motion.orientation.w;
            }
            alignas(16) float linear[4]{};
            alignas(16) float angular[4]{};
            base.ComputeHardKeyFrame(placed.id, target, rotation, STEP, linear, angular);
            ctx.note("hard key frame",
                std::format("linear {:.3f} {:.3f} {:.3f}, angular {:.3f} {:.3f} {:.3f}", linear[0], linear[1], linear[2], angular[0], angular[1], angular[2]));
            if (!isClose(linear[2], 1.0f, 0.05f) || !isClose(linear[0], 0.0f, 0.05f) || !isClose(linear[1], 0.0f, 0.05f)) {
                return "ComputeHardKeyFrame's linear velocity isn't 0.1 up in 0.1 s";
            }
            if (!isClose(angular[0], 0.0f, 0.05f) || !isClose(angular[1], 0.0f, 0.05f) || !isClose(angular[2], 0.0f, 0.05f)) {
                return "ComputeHardKeyFrame turns a body whose target is its own rotation";
            }
            return {};
        }

        bool isActive(const RE::hknpBody& body)
        {
            return (body.flags & std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive)) != 0;
        }

        /**
         * Keeps the IDs of the bodies the engine reports.
         */
        class BodyHits final : public RE::hknpCollisionQueryCollector
        {
        public:
            BodyHits()
            {
                BodyHits::Reset();
            }

            void Reset() override
            {
                hints = 0;
                // what the engine's own collectors start with: its square is still a number
                earlyOutThreshold.real = _mm_set1_ps(1.8446727e19f);
                hits.clear();
            }

            void AddHit(const RE::hknpCollisionResult& a_hit) override
            {
                hits.push_back(a_hit);
            }

            [[nodiscard]] bool HasHit() const override
            {
                return !hits.empty();
            }

            [[nodiscard]] std::int32_t GetNumHits() const override
            {
                return static_cast<std::int32_t>(hits.size());
            }

            [[nodiscard]] const RE::hknpCollisionResult* GetHits() const override
            {
                return hits.data();
            }

            [[nodiscard]] const RE::hknpCollisionResult* find(const RE::hknpBodyId a_id) const
            {
                const auto found = std::ranges::find_if(hits, [&](const RE::hknpCollisionResult& hit) {
                    return hit.hitBodyInfo.m_bodyId.value == a_id.value;
                });
                return found != hits.end() ? &*found : nullptr;
            }

            std::vector<RE::hknpCollisionResult> hits;
        };

        /**
         * The body's filter word as a query's: its layer, no system group, so that the body itself is not left out.
         */
        std::uint32_t queryFilter(const std::uint32_t a_bodyFilter)
        {
            return a_bodyFilter & 0x0000FFFF;
        }

        /**
         * Rays straight down over the stimpak's box hit it within the box, by both CastRay overloads; one 2 m beside
         * doesn't. QueryAabb's two overloads find it in a box around it and not in one 10 m above.
         */
        std::string checkQueries(Context& ctx, PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            RE::hknpWorld& base = havok;
            RE::hkAabb box;
            std::uint32_t filter = 0;
            {
                const RE::hknpBSWorld::ReadLock lock{ havok };
                havok.GetBodyAabb(placed.id, &box);
                filter = queryFilter(havok.GetBody(placed.id).collisionFilterInfo);
            }
            auto* worldFilter = base.GetCollisionFilter();
            ctx.note("box", std::format("{} to {}", text(box.min), text(box.max)));
            ctx.note("query filter", std::format("{:08X}, the world's filter a {}", filter, className(worldFilter)));
            if (!worldFilter) {
                return "the world has no collision filter";
            }

            // a ray straight down from 1 m above the box to 1 m below it, in Havok units; the engine's pick fills it from game units
            const auto ray = [&](const float a_x, const float a_y) {
                const RE::hkVector4f top{ a_x, a_y, box.max.z + 1.0f, 0.0f };
                const RE::hkVector4f bottom{ a_x, a_y, box.min.z - 1.0f, 0.0f };
                RE::bhkPickData pick;
                pick.SetStartEnd(RE::HK_TO_NI<RE::NiPoint3>(top), RE::HK_TO_NI<RE::NiPoint3>(bottom));
                RE::hknpRayCastQuery query = reinterpret_cast<const RE::hknpRayCastQuery&>(pick);
                query.filter = worldFilter;
                query.filterData.materialId.value = 0xFFFF;
                query.filterData.collisionFilterInfo = filter;
                return query;
            };
            // The box's middle can lie beside a thin body (on VR the stimpak's surface is 0.02 from it), so 21 x 21 rays
            // cover the box's footprint: some must hit the body, on top and within its box.
            constexpr int GRID = 21;
            int hitting = 0;
            int untypedHits = -1;
            RE::hkVector4f firstAt{};
            for (int i = 0; i < GRID; ++i) {
                for (int j = 0; j < GRID; ++j) {
                    const float x = box.min.x + (box.max.x - box.min.x) * static_cast<float>(i) / (GRID - 1);
                    const float y = box.min.y + (box.max.y - box.min.y) * static_cast<float>(j) / (GRID - 1);
                    const auto down = ray(x, y);
                    BodyHits typed;
                    base.CastRay(down, &typed);
                    const auto* hit = typed.find(placed.id);
                    if (!hit) {
                        continue;
                    }
                    ++hitting;
                    if (hit->position.z < box.min.z - 0.01f || hit->position.z > box.max.z + 0.01f) {
                        return std::format("a ray down at {:.3f} {:.3f} hits the stimpak outside its box, at {}", x, y, text(hit->position));
                    }
                    if (untypedHits < 0) {
                        // the void* overload on the first ray that hits
                        firstAt = hit->position;
                        BodyHits untyped;
                        base.CastRay(const_cast<void*>(static_cast<const void*>(&down)), &untyped);
                        untypedHits = untyped.find(placed.id) ? 1 : 0;
                    }
                }
            }
            const auto beside = ray((box.min.x + box.max.x) * 0.5f + 2.0f, (box.min.y + box.max.y) * 0.5f);
            BodyHits missed;
            base.CastRay(beside, &missed);
            ctx.note("ray hits",
                std::format("{} of {} rays down the box hit the body, the first at {}; {} hits 2 m beside", hitting, GRID * GRID, text(firstAt), missed.hits.size()));
            if (hitting == 0) {
                return "no ray down through the stimpak's box hits its body";
            }
            if (untypedHits != 1) {
                return "the void* CastRay overload misses the stimpak on a ray the typed one hits";
            }
            if (missed.find(placed.id)) {
                return "a ray 2 m beside the stimpak hits it";
            }

            const auto query = [&](const RE::hkAabb& a_box) {
                RE::hknpAabbQuery made{};
                made.filterRef = worldFilter;
                made.materialId = 0xFFFF;
                made.collisionFilterInfo = filter;
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    made.aabbMin[axis] = a_box.min[axis] - 0.05f;
                    made.aabbMax[axis] = a_box.max[axis] + 0.05f;
                }
                return made;
            };
            auto around = query(box);
            auto above = box;
            above.min.z += 10.0f;
            above.max.z += 10.0f;
            auto farBox = query(above);
            BodyHits collected;
            base.QueryAabb(&around, &collected);
            RE::hkArray<RE::hknpBodyId> listed;
            base.QueryAabb(&around, &listed);
            BodyHits farCollected;
            base.QueryAabb(&farBox, &farCollected);
            const bool isListed = std::ranges::any_of(listed, [&](const RE::hknpBodyId& id) {
                return id.value == placed.id.value;
            });
            ctx.note("box query", std::format("{} collected, {} listed around it, {} 10 m above", collected.hits.size(), listed.size(), farCollected.hits.size()));
            if (!collected.find(placed.id) || !isListed) {
                return "QueryAabb around the stimpak doesn't find its body (collector, list)";
            }
            if (farCollected.find(placed.id)) {
                return "QueryAabb 10 m above the stimpak finds its body";
            }
            return {};
        }

        /**
         * The physics clock's remainder as a thread of the probe's sees it through 0.4 s of frames. SetDeltaTime zeroes it
         * (VR 0x1DF72A5) before the bench's frame hook and bhkWorld::Update sets it later in the frame (VR 0x1DF74C1), so
         * the game thread at the hook only ever reads 0. Reads only.
         */
        struct RemainderSampler
        {
            std::atomic<bool> done{ false };
            float lowest = 1.0e9f;
            float highest = -1.0e9f;
            float substep = 0.0f; // the longest while it sampled: on VR a substep's length follows the frame time
            std::uint32_t samples = 0;
            std::uint32_t inside = 0; // above 0
        };

        struct RemainderState
        {
            std::shared_ptr<RemainderSampler> sampler;
            std::shared_ptr<std::jthread> thread; // joined when the state goes, whatever ends the probe
            std::uint32_t hookFrames = 0;
            std::uint32_t hookZero = 0;
        };

        /**
         * Starts the sampler, counts the frames the hook reads 0, and once the sampler is done wants some sample within
         * one substep and none below 0.
         */
        Step remainderStep(Context& ctx)
        {
            auto& state = ctx.state<RemainderState>();
            if (!(RE::bhkWorld::GetSubstepDeltaTime() > 0.0f)) {
                return Step::fail("the substep is not positive");
            }
            if (!state.thread) {
                state.sampler = std::make_shared<RemainderSampler>();
                state.thread = std::make_shared<std::jthread>([sampler = state.sampler] {
                    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(400);
                    while (std::chrono::steady_clock::now() < end) {
                        const float rest = RE::bhkWorld::GetRemainderDeltaTime();
                        sampler->substep = (std::max)(sampler->substep, RE::bhkWorld::GetSubstepDeltaTime());
                        sampler->lowest = (std::min)(sampler->lowest, rest);
                        sampler->highest = (std::max)(sampler->highest, rest);
                        ++sampler->samples;
                        if (rest > 1e-6f) {
                            ++sampler->inside;
                        }
                        std::this_thread::sleep_for(std::chrono::microseconds(200));
                    }
                    sampler->done.store(true, std::memory_order_release);
                });
            }
            ++state.hookFrames;
            if (common::fEqual(RE::bhkWorld::GetRemainderDeltaTime(), 0.0f)) {
                ++state.hookZero;
            }
            if (!state.sampler->done.load(std::memory_order_acquire)) {
                return Step::next();
            }
            state.thread->join();
            const auto& seen = *state.sampler;
            ctx.note("remainder",
                std::format("{:.5f} to {:.5f} in {} samples, {} above 0, the substep up to {:.5f}; 0 at the frame hook in {} of {} frames",
                    seen.lowest,
                    seen.highest,
                    seen.samples,
                    seen.inside,
                    seen.substep,
                    state.hookZero,
                    state.hookFrames));
            if (seen.lowest < -1e-6f) {
                return Step::fail("the remainder went below 0");
            }
            if (seen.highest > seen.substep + 1e-5f) {
                return Step::fail("the remainder went past one substep");
            }
            if (seen.inside == 0) {
                // a frame time that is a whole number of substeps (a locked 60 Hz on flat) leaves no remainder: no finding
                return Step::pass("the remainder stayed 0: the frames were whole substeps");
            }
            return Step::pass();
        }
    }

    // A placed stimpak, moved and weighed through its collision object
    REBENCH_PROBE("Sweep", "collision-object-setters", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "bhkNPCollisionObject's SetLinearVelocity, SetAngularVelocity, SetVelocity, GetPreviousLinearVelocity, GetCenterOfMassInWorld, "
                           "ApplyLinearImpulse, ApplyPointImpulseAt and SetMass, each read back from the body's motion",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&]() -> Step {
                const auto wrong = checkCollisionObject(ctx, placed);
                return wrong.empty() ? Step::pass() : Step::fail(wrong);
            });
        });

    // The world's setters on a placed stimpak, each set and set back
    REBENCH_PROBE("Sweep", "world-setters", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpWorld::SetBodyMotionProperties and SetBodyMaterial read back from the motion and the body; ComputeHardKeyFrame gives 1 m/s for 0.1 in 0.1 s",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&]() -> Step {
                const auto wrong = checkWorldSetters(ctx, placed);
                return wrong.empty() ? Step::pass() : Step::fail(wrong);
            });
        });

    // A stimpak that came to rest, woken by its ID
    REBENCH_PROBE("Sweep", "activate-body", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2500,
            .description = "hknpWorld::ActivateBody wakes a stimpak that fell asleep by itself, as the body's own kIsActive flag says",
        },
        [](Context& ctx) -> Step {
            struct Sleeper : PlacedBody
            {
                std::uint32_t asleepAt = 0;
            };
            auto& placed = ctx.state<Sleeper>();
            return withBody(ctx, placed, [&]() -> Step {
                // a body just placed is asleep too, until it starts to fall
                if (placed.since < 120) {
                    return Step::next();
                }
                auto& havok = *placed.havok;
                RE::hknpWorld& base = havok;
                const RE::hknpBSWorld::WriteLock lock{ havok };
                const auto& body = havok.GetBody(placed.id);
                if (placed.asleepAt == 0) {
                    if (isActive(body)) {
                        return placed.since < 2000 ? Step::next() : Step::fail("the stimpak never comes to rest");
                    }
                    placed.asleepAt = placed.since;
                    ctx.note("asleep after", std::format("{} frames", placed.since));
                    base.ActivateBody(placed.id);
                    return Step::next();
                }
                // the body wakes in the world's next step, which a high frame rate can leave some frames away
                const auto waited = placed.since - placed.asleepAt;
                if (!isActive(body) && waited < 30) {
                    return Step::next();
                }
                ctx.note("after ActivateBody", std::format("{}, {} frame(s) on", isActive(body) ? "active" : "asleep", waited));
                return isActive(body) ? Step::pass() : Step::fail("ActivateBody left the resting stimpak asleep");
            });
        });

    // Rays and boxes through the world around a placed stimpak
    REBENCH_PROBE("Sweep", "world-queries", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpWorld::CastRay (both overloads) hits a stimpak's body from above inside its box, and misses it 2 m aside; QueryAabb (collector "
                           "and list) finds it in a box around it and not 10 m above",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&]() -> Step {
                const auto wrong = checkQueries(ctx, placed);
                return wrong.empty() ? Step::pass() : Step::fail(wrong);
            });
        });

    // The physics clock's remainder, sampled through the frame: 0 at the frame hook, within one substep after the physics step
    REBENCH_PROBE("Sweep", "physics-remainder", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "bhkWorld::GetRemainderDeltaTime, read from a thread of the probe's for 0.4 s, takes values from 0 to one substep "
                           "(GetSubstepDeltaTime, tested) after bhkWorld::Update; at the frame hook SetDeltaTime has just zeroed it",
        },
        remainderStep);

    // A placed stimpak's physics system and layer
    REBENCH_PROBE("Sweep", "system-body-and-layer", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "bhkPhysicsSystem::GetBodyId gives the instance's body ID of the collision object's index; bhkUtilFunctions::SetLayer sets the "
                           "body's filter layer (bits 0-6), read back and set back",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&]() -> Step {
                auto* system = placed.collision->GetPhysicsSystem();
                const auto* instance = system ? system->GetInstance() : nullptr;
                const auto index = placed.collision->systemBodyIdx;
                if (!instance || index >= static_cast<std::uint32_t>(instance->bodyIds.size())) {
                    return Step::fail("the stimpak's collision object has no instance or an index outside it");
                }
                RE::hknpBodyId fromSystem{ NO_BODY };
                const auto* given = system->GetBodyId(&fromSystem, static_cast<std::int32_t>(index));
                ctx.note("body ID", std::format("{:X} by GetBodyId({}), the instance's {:X}", fromSystem.value, index, instance->bodyIds[index].value));
                if (given != &fromSystem || fromSystem.value != instance->bodyIds[index].value || fromSystem.value != placed.id.value) {
                    return Step::fail("bhkPhysicsSystem::GetBodyId isn't the instance's body of that index, or doesn't return its argument");
                }

                const auto layerOf = [&] {
                    const RE::hknpBSWorld::ReadLock lock{ *placed.havok };
                    return placed.havok->GetBody(placed.id).collisionFilterInfo & 0x7F;
                };
                const auto own = layerOf();
                const std::uint32_t other = own == 4 ? 5 : 4; // clutter, or weapon for a body that is clutter
                RE::bhkUtilFunctions::SetLayer(placed.root, static_cast<RE::COL_LAYER>(other));
                const auto set = layerOf();
                RE::bhkUtilFunctions::SetLayer(placed.root, static_cast<RE::COL_LAYER>(own));
                const auto back = layerOf();
                ctx.note("layer", std::format("{} -> {} -> {}", own, set, back));
                if (set != other || back != own) {
                    return Step::fail("SetLayer doesn't set the body's filter layer");
                }
                return Step::pass();
            });
        });
}
