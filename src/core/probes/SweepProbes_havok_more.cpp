// The VR: checked sweep, round 2, area havok: the world's constraints, shapes, motions, queries and events, bhkWorld's
// clock, motion and step listeners, the action manager, body properties, a physics system's instance and the LIFO
// allocator's slow paths. Each is read back through something else: the body's or the motion's own fields, the world's
// signals, the engine's own callers, the tested getters.

#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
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

        RE::bhkWorld* playerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            return cell ? cell->GetbhkWorld() : nullptr;
        }

        bool hasHavokHeap()
        {
            const auto* router = RE::hkMemoryRouter::GetInstancePtr();
            return router && router->heap;
        }

        /**
         * A sphere of the probe's own, kept for the session: a body or a cache may still point at it after the probe.
         */
        RE::hknpSphereShape* ownSphere(const float a_radius)
        {
            static std::vector<RE::hkRefPtr<RE::hknpSphereShape>> kept;
            auto* shape = RE::hknpSphereShape::CreateSphereShape({ 0.0f, 0.0f, 0.0f, 0.0f }, a_radius);
            if (!shape) {
                return nullptr;
            }
            kept.emplace_back(shape);
            shape->RemoveReference();
            return shape;
        }

        /**
         * The stimpak a probe placed, with what Havok has of it once its 3D is loaded.
         */
        struct PlacedBody
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0; // the frames since its body was found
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
        template <class State, class Check>
        Step withBody(Context& ctx, State& placed, Check check)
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
         * A check on a placed body that answers at once: what is wrong, or nothing.
         */
        template <class Check>
        Step onceWithBody(Context& ctx, Check check)
        {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&]() -> Step {
                const auto wrong = check(placed);
                return wrong.empty() ? Step::pass() : Step::fail(wrong);
            });
        }

        RE::hknpMotion motionOf(const PlacedBody& placed)
        {
            const RE::hknpBSWorld::ReadLock lock{ *placed.havok };
            return *placed.havok->GetBodyMotion(placed.id);
        }

        /**
         * GetCenterOfMassInWorld's answer where FO4-CommonLib declares it bool (all four exes return al = 1 with a world,
         * 0 without one), nothing while it is still declared void.
         */
        template <class Object>
        std::optional<bool> centerOfMass(Object& a_object, RE::hkVector4f& a_center)
        {
            if constexpr (std::is_same_v<decltype(a_object.GetCenterOfMassInWorld(a_center)), bool>) {
                return a_object.GetCenterOfMassInWorld(a_center);
            } else {
                a_object.GetCenterOfMassInWorld(a_center);
                return std::nullopt;
            }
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

        // ---------------------------------------------------------------------------------------------------------
        // hknpWorld::GetCinfo

        /**
         * GetCinfo against the world's own members: gravity, libraries, filter, allocator, body buffer; the references
         * it takes on the libraries go again with the creation info.
         */
        Step checkCinfo(Context& ctx)
        {
            auto* havok = RE::hknpBSWorld::FromBhkWorld(playerWorld());
            if (!havok || !havok->materialLibrary) {
                return Step::fail("the cell has no Havok world");
            }
            RE::hknpWorld& base = *havok;
            const auto* library = reinterpret_cast<const RE::hkReferencedObject*>(havok->materialLibrary);
            const auto countBefore = library->GetReferenceCount();
            std::uint16_t countWith = 0;
            std::string wrong;
            {
                RE::hknpWorldCinfo cinfo{};
                base.GetCinfo(cinfo);
                countWith = library->GetReferenceCount();
                ctx.note("gravity", std::format("{} from the creation info, {} the world's", text(cinfo.gravity), text(havok->gravity)));
                ctx.note("filled",
                    std::format("body capacity {} (the world's {}), solver {} iterations, tau {:.3f}, filter {}",
                        cinfo.bodyBufferCapacity,
                        havok->bodyManager.bodies.capacity(),
                        cinfo.solverIterations,
                        cinfo.solverTau,
                        className(cinfo.collisionFilter.get())));
                if (!isClose(cinfo.gravity, havok->gravity, 1e-6f) || !(cinfo.gravity.z < -5.0f)) {
                    wrong = "the creation info's gravity isn't the world's";
                } else if (cinfo.materialLibrary.get() != havok->materialLibrary || cinfo.motionPropertiesLibrary.get() != havok->motionPropertiesLibrary ||
                           cinfo.qualityLibrary.get() != havok->qualityLibrary) {
                    wrong = "the creation info's libraries aren't the world's";
                } else if (cinfo.collisionFilter.get() != base.GetCollisionFilter() || cinfo.persistentStreamAllocator != havok->persistentStreamAllocator) {
                    wrong = "the creation info's filter or stream allocator isn't the world's";
                } else if (cinfo.bodyBufferCapacity != havok->bodyManager.bodies.capacity()) {
                    wrong = "the creation info's body capacity isn't the world's";
                }
            }
            const auto countAfter = library->GetReferenceCount();
            ctx.note("material library references", std::format("{} -> {} -> {}", countBefore, countWith, countAfter));
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return countWith == countBefore + 1 && countAfter == countBefore ? Step::pass() : Step::fail("GetCinfo's reference on the library doesn't count right");
        }

        // ---------------------------------------------------------------------------------------------------------
        // hknpWorld::SetBodyShape, AreBodyShapesReferenceCounted

        /**
         * A sphere of the probe's own on the stimpak's body and the stimpak's shape back: the body's shape follows, and
         * each shape gains and loses a reference exactly when the engine's flag says shapes are counted.
         */
        std::string checkBodyShape(Context& ctx, PlacedBody& placed)
        {
            if (!hasHavokHeap()) {
                return "the thread has no Havok heap";
            }
            auto* sphere = ownSphere(0.05f);
            if (!sphere) {
                return "no sphere";
            }
            auto& havok = *placed.havok;
            RE::hknpWorld& base = havok;
            const RE::hknpBSWorld::WriteLock lock{ havok };
            const auto& body = havok.GetBody(placed.id);
            const auto* own = body.shape;
            if (!own) {
                return "the stimpak's body has no shape";
            }
            own->AddReference(); // it outlives the probe's own changes whatever the engine counts
            const bool counted = RE::hknpWorld::AreBodyShapesReferenceCounted();
            const auto sphereBefore = sphere->GetReferenceCount();
            const auto ownBefore = own->GetReferenceCount();

            base.SetBodyShape(placed.id, sphere);
            const bool isSphere = body.shape == sphere;
            const auto sphereWith = sphere->GetReferenceCount();
            const auto ownWithout = own->GetReferenceCount();
            base.SetBodyShape(placed.id, own);
            const bool isOwn = body.shape == own;
            const auto sphereAfter = sphere->GetReferenceCount();
            const auto ownAfter = own->GetReferenceCount();
            own->RemoveReference();

            ctx.note("counted", counted ? "yes" : "no");
            ctx.note("sphere references", std::format("{} -> {} -> {}", sphereBefore, sphereWith, sphereAfter));
            ctx.note("own shape references", std::format("{} -> {} -> {}", ownBefore, ownWithout, ownAfter));
            if (!isSphere || !isOwn) {
                return "SetBodyShape doesn't give the body the shape";
            }
            const int step = counted ? 1 : 0;
            if (sphereWith != sphereBefore + step || ownWithout != ownBefore - step || sphereAfter != sphereBefore || ownAfter != ownBefore) {
                return "the shapes' references don't follow AreBodyShapesReferenceCounted";
            }
            return {};
        }

        // ---------------------------------------------------------------------------------------------------------
        // hknpWorld::SetBodyMotion

        std::atomic<std::uint32_t> g_motionDestroyed{ 0 };
        std::atomic<std::uint32_t> g_motionDestroyedId{ NO_BODY };

        void onMotionDestroyed(RE::hknpWorld*, const RE::hknpMotionId a_id)
        {
            g_motionDestroyedId = a_id.value;
            ++g_motionDestroyed;
        }

        /**
         * The stimpak's body onto a motion of the probe's own: the body's motion index and the motion's first body follow,
         * and the motion it leaves, which no other body has, is destroyed (the world's signal). The body stays on the new
         * motion: the old one is gone.
         */
        std::string checkBodyMotion(Context& ctx, PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            RE::hknpWorld& base = havok;
            const RE::hknpBSWorld::WriteLock lock{ havok };
            const auto& body = havok.bodyManager.bodies[static_cast<std::int32_t>(placed.id.value)];
            const auto own = body.motionIndex;
            const auto& motion = havok.motionManager.motions[static_cast<std::int32_t>(own)];
            if (motion.firstBodyId != placed.id.value) {
                ctx.note("motion", std::format("{}, first body {:X}", own, motion.firstBodyId));
                return "the stimpak's body isn't the first on its motion";
            }
            RE::hknpMotionCinfo info;
            info.inverseMass =
                motion.packedInverseInertia[3] != 0 ? std::bit_cast<float>(static_cast<std::uint32_t>(static_cast<std::uint16_t>(motion.packedInverseInertia[3])) << 16) : 1.0f;
            info.centerOfMassWorld = motion.position;
            const auto made = base.CreateMotion(info);
            if (made.value == 0 || made.value >= static_cast<std::uint32_t>(havok.motionManager.motions.size())) {
                return std::format("CreateMotion gives {}", made.value);
            }
            g_motionDestroyed = 0;
            g_motionDestroyedId = NO_BODY;
            havok.signals.motionDestroyed.Subscribe(&onMotionDestroyed);
            base.SetBodyMotion(placed.id, made.value);
            const bool unsubscribed = havok.signals.motionDestroyed.Unsubscribe(&onMotionDestroyed);
            const auto& onMade = havok.motionManager.motions[static_cast<std::int32_t>(made.value)];
            ctx.note("motion", std::format("{} -> {} (made {}), its first body {:X}", own, body.motionIndex, made.value, onMade.firstBodyId));
            ctx.note("destroyed", std::format("{} signal(s), motion {}", g_motionDestroyed.load(), g_motionDestroyedId.load()));
            if (!unsubscribed) {
                return "the motion signal wasn't there to unsubscribe";
            }
            if (body.motionIndex != made.value || onMade.firstBodyId != placed.id.value) {
                return "SetBodyMotion didn't move the body onto the motion";
            }
            return g_motionDestroyed == 1 && g_motionDestroyedId == own ? "" : "the motion the body left isn't destroyed";
        }

        // ---------------------------------------------------------------------------------------------------------
        // hknpWorld::PredictBodyTransform, bhkNPCollisionObject::GetCenterOfMassInWorld

        /**
         * A body moving at a known velocity, without a turn: the predicted transform for 0.5 s and 0.25 s keeps the
         * body's rotation and moves by the velocity times the time. The center of mass is the motion's, and an object of
         * a system without an instance has none.
         */
        std::string checkPrediction(Context& ctx, PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            RE::hknpWorld& base = havok;
            RE::hkVector4f velocity{ 0.3f, -0.2f, 0.5f, 0.0f };
            RE::hkVector4f still{ 0.0f, 0.0f, 0.0f, 0.0f };
            alignas(16) float later[16]{};
            alignas(16) float sooner[16]{};
            alignas(16) float now[16]{};
            RE::hkVector4f set;
            {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                base.ActivateBody(placed.id);
                base.SetBodyVelocity(placed.id, velocity, still);
                set = havok.GetBodyMotion(placed.id)->linearVelocity;
                std::memcpy(now, &havok.GetBody(placed.id), sizeof(now));
                // above 0 s the current velocities are used (VR 0x154523E against 0.0)
                base.PredictBodyTransform(placed.id, 0.5f, later);
                base.PredictBodyTransform(placed.id, 0.25f, sooner);
            }
            const RE::hkVector4f atLater{ later[12], later[13], later[14], 0.0f };
            const RE::hkVector4f atSooner{ sooner[12], sooner[13], sooner[14], 0.0f };
            const RE::hkVector4f atNow{ now[12], now[13], now[14], 0.0f };
            ctx.note("velocity", text(set));
            ctx.note("translation", std::format("{} now, {} in 0.25 s, {} in 0.5 s", text(atNow), text(atSooner), text(atLater)));
            if (!isClose(set, velocity, 0.001f)) {
                return "the body doesn't move at the velocity it was given";
            }
            const RE::hkVector4f quarter{ atLater.x - atSooner.x, atLater.y - atSooner.y, atLater.z - atSooner.z, 0.0f };
            const RE::hkVector4f half{ atLater.x - atNow.x, atLater.y - atNow.y, atLater.z - atNow.z, 0.0f };
            if (!isClose(quarter, { velocity.x * 0.25f, velocity.y * 0.25f, velocity.z * 0.25f, 0.0f }, 0.002f) ||
                !isClose(half, { velocity.x * 0.5f, velocity.y * 0.5f, velocity.z * 0.5f, 0.0f }, 0.01f)) {
                return "PredictBodyTransform doesn't move the body by its velocity times the time";
            }
            for (int column = 0; column < 3; ++column) {
                for (int row = 0; row < 3; ++row) {
                    if (!isClose(later[column * 4 + row], now[column * 4 + row], 0.01f)) {
                        return "PredictBodyTransform turns a body that doesn't turn";
                    }
                }
            }

            RE::hkVector4f center{ -1.0f, -1.0f, -1.0f, 0.0f };
            const auto answered = centerOfMass(*placed.collision, center);
            const auto position = motionOf(placed).position;
            ctx.note("center of mass", std::format("{} (answer {}), the motion at {}", text(center), answered ? (*answered ? "true" : "false") : "none, void", text(position)));
            if (!isClose(center, position, 1e-4f) || (answered && !*answered)) {
                return "GetCenterOfMassInWorld isn't the motion's position with true";
            }
            // a system of the same data without an instance has no world
            const RE::NiPointer<RE::bhkPhysicsSystem> system{ new RE::bhkPhysicsSystem(*placed.collision->GetPhysicsSystem()->data) };
            const RE::NiPointer<RE::bhkNPCollisionObject> loose{ RE::bhkNPCollisionObject::Create(placed.collision->systemBodyIdx, system.get()) };
            RE::hkVector4f none{ 7.0f, 7.0f, 7.0f, 0.0f };
            const auto without = loose ? centerOfMass(*loose, none) : std::optional<bool>{};
            ctx.note("without a world", without ? (*without ? "true" : "false") : "none");
            if (without && *without) {
                return "GetCenterOfMassInWorld answers true without a world";
            }
            return {};
        }

        // ---------------------------------------------------------------------------------------------------------
        // hknpWorld::RebuildBodyCollisionCaches

        bool isInvalid(const RE::hkAabb16& a_box)
        {
            return a_box.min[0] == 0xFFFF && a_box.min[1] == 0xFFFF && a_box.min[2] == 0xFFFF && a_box.max[0] == 0 && a_box.max[1] == 0 && a_box.max[2] == 0;
        }

        /**
         * RebuildBodyCollisionCaches marks the body's previous box invalid (VR 0x153C694), so that the next step makes
         * its caches from scratch; the step fills the box again.
         */
        Step checkRebuildCaches(Context& ctx, PlacedBody& placed, std::uint32_t& a_rebuiltAt)
        {
            auto& havok = *placed.havok;
            RE::hknpWorld& base = havok;
            const auto index = static_cast<std::int32_t>(placed.id.value);
            if (a_rebuiltAt == 0) {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                const auto& boxes = havok.bodyManager.previousAabbs;
                if (index >= boxes.size()) {
                    return Step::fail("the body has no previous box");
                }
                const bool before = isInvalid(boxes[index]);
                base.RebuildBodyCollisionCaches(placed.id);
                const bool after = isInvalid(boxes[index]);
                ctx.note("previous box invalid", std::format("{} before, {} after", before, after));
                if (before || !after) {
                    return Step::fail("RebuildBodyCollisionCaches leaves the body's previous box as it was");
                }
                base.ActivateBody(placed.id);
                a_rebuiltAt = placed.since;
                return Step::next();
            }
            bool refilled = false;
            {
                const RE::hknpBSWorld::ReadLock lock{ havok };
                refilled = !isInvalid(havok.bodyManager.previousAabbs[index]);
            }
            if (refilled) {
                ctx.note("refilled after", std::format("{} frames", placed.since - a_rebuiltAt));
                return Step::pass();
            }
            return placed.since < a_rebuiltAt + 60 ? Step::next() : Step::fail("the steps don't fill the box again");
        }

        // ---------------------------------------------------------------------------------------------------------
        // hknpWorld constraints

        /**
         * Two stimpaks the probe placed in front of the player, and their bodies once their 3D is in.
         */
        struct Pair
        {
            RE::ObjectRefHandle handles[2];
            RE::hknpBodyId ids[2]{ { NO_BODY }, { NO_BODY } };
            RE::hknpBSWorld* havok = nullptr;
            std::uint32_t waited = 0;
        };

        /**
         * Places both stimpaks on the first call, then waits for their bodies: nothing while it waits, an error text, or
         * an empty one once both are in the world.
         */
        std::optional<std::string> placePair(Context& ctx, Pair& a_pair)
        {
            if (ctx.step() == 0) {
                auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                if (!object) {
                    return "there is no stimpak";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                for (int i = 0; i < 2; ++i) {
                    const float distance = 110.0f + 30.0f * static_cast<float>(i);
                    auto position = player.data.location;
                    position.x += std::sin(player.data.angle.z) * distance;
                    position.y += std::cos(player.data.angle.z) * distance;
                    position.z += 100.0f;
                    a_pair.handles[i] = f4cf::game::placeInWorld(*object, position, 0.0f);
                    const auto reference = a_pair.handles[i] ? a_pair.handles[i].get() : RE::NiPointer<RE::TESObjectREFR>();
                    if (!reference) {
                        return "a stimpak wasn't placed";
                    }
                    ctx.ownRef(reference->GetFormID());
                }
                return std::nullopt;
            }
            a_pair.havok = RE::hknpBSWorld::FromBhkWorld(playerWorld());
            bool ready = a_pair.havok != nullptr;
            for (int i = 0; i < 2; ++i) {
                const auto reference = a_pair.handles[i] ? a_pair.handles[i].get() : RE::NiPointer<RE::TESObjectREFR>();
                auto* root = reference ? reference->Get3D() : nullptr;
                auto* collision = root ? RE::bhkUtilFunctions::FindFirstCollisionObject(root) : nullptr;
                a_pair.ids[i] = collision ? collision->GetBodyId() : RE::hknpBodyId{ NO_BODY };
                ready = ready && a_pair.ids[i].value != NO_BODY;
            }
            if (ready) {
                return "";
            }
            return ++a_pair.waited > PLACING_FRAMES ? std::optional<std::string>("no bodies after the placing frames") : std::nullopt;
        }

        Step finishPair(Context& ctx, Pair& a_pair, Step a_outcome)
        {
            for (auto& handle : a_pair.handles) {
                if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
            }
            return a_outcome;
        }

        RE::hkTransformf identityAt(const RE::hkVector4f& a_translation)
        {
            RE::hkTransformf transform;
            transform.SetIdentity();
            transform.translation = RE::NiPoint4(RE::NiPoint3(a_translation.x, a_translation.y, a_translation.z));
            return transform;
        }

        /**
         * The hinge the probe joins its bodies with, in static storage with a count of 1 that the world never brings to 0.
         */
        RE::hkpLimitedHingeConstraintData& ownHinge()
        {
            alignas(16) static std::byte storage[sizeof(RE::hkpLimitedHingeConstraintData)];
            static auto* hinge = [] {
                auto* made = new (storage) RE::hkpLimitedHingeConstraintData();
                made->memSizeAndRefCount = 1;
                return made;
            }();
            return *hinge;
        }

        struct ConstraintSignals
        {
            std::uint32_t created = 0;
            std::uint32_t destroyed = 0;
            std::uint32_t enabled = 0;
            std::uint32_t disabled = 0;
            std::uint32_t lastId = NO_BODY;
            const void* lastCinfo = nullptr;
        };

        // the world's signals fire on the thread that calls the world, here the game's
        ConstraintSignals g_constraintSignals;

        void onConstraintCreated(RE::hknpWorld*, const RE::hknpConstraintCinfo* a_cinfo, const RE::hknpConstraintId a_id)
        {
            ++g_constraintSignals.created;
            g_constraintSignals.lastId = a_id.value;
            g_constraintSignals.lastCinfo = a_cinfo;
        }

        void onConstraintDestroyed(RE::hknpWorld*, const RE::hknpConstraintId a_id)
        {
            ++g_constraintSignals.destroyed;
            g_constraintSignals.lastId = a_id.value;
        }

        void onConstraintEnabled(RE::hknpWorld*, const RE::hknpConstraintId a_id)
        {
            ++g_constraintSignals.enabled;
            g_constraintSignals.lastId = a_id.value;
        }

        void onConstraintDisabled(RE::hknpWorld*, const RE::hknpConstraintId a_id)
        {
            ++g_constraintSignals.disabled;
            g_constraintSignals.lastId = a_id.value;
        }

        // A constraint slot of the world's buffer: 0x38 bytes, bodies at 00 and 04, flags at 16 with 04 for disabled (VR
        // 0x1546C60 and 0x17E3A5A; the same on 1.10.163, 1.10.984 and 1.11.240).
        constexpr std::size_t CONSTRAINT_SIZE = 0x38;
        constexpr std::size_t CONSTRAINT_FLAGS = 0x16;
        constexpr std::uint8_t CONSTRAINT_DISABLED = 0x04;

        const std::byte* constraintSlot(const RE::hknpWorld& a_world, const std::uint32_t a_id)
        {
            return reinterpret_cast<const std::byte*>(a_world.constraintManager.constraintBuffer) + a_id * CONSTRAINT_SIZE;
        }

        std::uint32_t slotBody(const std::byte* a_slot, const std::size_t a_which)
        {
            std::uint32_t body = 0;
            std::memcpy(&body, a_slot + a_which * sizeof(std::uint32_t), sizeof(body));
            return body;
        }

        /**
         * A hinge between the two placed bodies, made, disabled, enabled and destroyed: the world's count and buffer
         * slot, and its signals, follow each call.
         */
        std::string checkConstraints(Context& ctx, Pair& a_pair)
        {
            auto& havok = *a_pair.havok;
            RE::hknpWorld& base = havok;
            const auto a = a_pair.ids[0], b = a_pair.ids[1];
            const RE::hknpBSWorld::WriteLock lock{ havok };
            auto& hinge = ownHinge();
            hinge.SetInWorldSpace(identityAt({}), identityAt({}), havok.GetBodyPosition(a), { 0.0f, 0.0f, 1.0f, 0.0f });
            RE::hknpConstraintCinfo cinfo{};
            cinfo.constraintData = &hinge;
            cinfo.bodyIdA = a.value;
            cinfo.bodyIdB = b.value;

            g_constraintSignals = {};
            auto& signals = havok.signals;
            signals.constraintCreated.Subscribe(&onConstraintCreated);
            signals.constraintDestroyed.Subscribe(&onConstraintDestroyed);
            signals.constraintEnabled.Subscribe(&onConstraintEnabled);
            signals.constraintDisabled.Subscribe(&onConstraintDisabled);
            const auto unsubscribe = [&] {
                return signals.constraintCreated.Unsubscribe(&onConstraintCreated) & signals.constraintDestroyed.Unsubscribe(&onConstraintDestroyed) &
                       signals.constraintEnabled.Unsubscribe(&onConstraintEnabled) & signals.constraintDisabled.Unsubscribe(&onConstraintDisabled);
            };

            const auto countBefore = havok.constraintManager.numAllocatedConstraints;
            std::uint32_t id = NO_BODY;
            base.CreateConstraint(&id, cinfo);
            const auto made = g_constraintSignals;
            const auto countWith = havok.constraintManager.numAllocatedConstraints;
            ctx.note("made", std::format("constraint {:X}, {} -> {} constraints, created signal {} for {:X}", id, countBefore, countWith, made.created, made.lastId));
            if (id == NO_BODY || id >= havok.constraintManager.capacity) {
                unsubscribe();
                return "CreateConstraint gives no constraint";
            }
            const auto* slot = constraintSlot(havok, id);
            if (countWith != countBefore + 1 || made.created != 1 || made.lastId != id || made.lastCinfo != &cinfo || slotBody(slot, 0) != a.value ||
                slotBody(slot, 1) != b.value) {
                unsubscribe();
                havok.DestroyConstraints(&id, 1);
                return "the world's count, slot or signal doesn't show the constraint made";
            }

            const auto flags = [&] {
                return std::to_integer<std::uint8_t>(slot[CONSTRAINT_FLAGS]);
            };
            const auto disabledBefore = g_constraintSignals.disabled;
            base.DisableConstraint(id);
            const bool isDisabled = (flags() & CONSTRAINT_DISABLED) != 0;
            const auto disabledSignals = g_constraintSignals.disabled - disabledBefore;
            const auto enabledBefore = g_constraintSignals.enabled;
            base.EnableConstraint(id);
            const bool isEnabled = (flags() & CONSTRAINT_DISABLED) == 0;
            const auto enabledSignals = g_constraintSignals.enabled - enabledBefore;
            ctx.note("disabled, enabled", std::format("flag {} with {} signal(s), cleared {} with {}", isDisabled, disabledSignals, isEnabled, enabledSignals));

            base.DestroyConstraints(&id, 1);
            const auto countAfter = havok.constraintManager.numAllocatedConstraints;
            const auto destroyed = g_constraintSignals;
            const bool unsubscribed = unsubscribe();
            ctx.note("destroyed",
                std::format("{} constraints, slot's first body {:X}, destroyed signal {} for {:X}", countAfter, slotBody(slot, 0), destroyed.destroyed, destroyed.lastId));
            if (!isDisabled || disabledSignals != 1 || !isEnabled || enabledSignals != 1) {
                return "DisableConstraint / EnableConstraint don't switch the constraint's flag and signal";
            }
            if (countAfter != countBefore || slotBody(slot, 0) != NO_BODY || destroyed.destroyed != 1 || destroyed.lastId != id) {
                return "DestroyConstraints doesn't free the slot and signal it";
            }
            return unsubscribed ? "" : "a constraint signal wasn't there to unsubscribe";
        }

        // ---------------------------------------------------------------------------------------------------------
        // hknpWorld::AttachBodies

        struct Attached
        {
            std::uint32_t calls = 0;
            std::uint32_t child = NO_BODY;
            std::uint32_t parent = NO_BODY;
        };

        Attached g_attached;

        void onBodyAttached(RE::hknpWorld*, const RE::hknpBodyId a_child, const RE::hknpBodyId a_parent)
        {
            ++g_attached.calls;
            g_attached.child = a_child.value;
            g_attached.parent = a_parent.value;
        }

        /**
         * The second stimpak attached to the first: it moves onto the first's motion, the world's signal names both
         * (VR 0x15455B4), and the motion it leaves is destroyed.
         */
        std::string checkAttach(Context& ctx, Pair& a_pair)
        {
            auto& havok = *a_pair.havok;
            RE::hknpWorld& base = havok;
            const auto parent = a_pair.ids[0];
            const auto child = a_pair.ids[1];
            const RE::hknpBSWorld::WriteLock lock{ havok };
            const auto& parentBody = havok.bodyManager.bodies[static_cast<std::int32_t>(parent.value)];
            const auto& childBody = havok.bodyManager.bodies[static_cast<std::int32_t>(child.value)];
            const auto childMotion = childBody.motionIndex;
            if (childMotion == parentBody.motionIndex) {
                return "the stimpaks share a motion already";
            }
            g_attached = {};
            g_motionDestroyed = 0;
            g_motionDestroyedId = NO_BODY;
            havok.signals.bodyAttached.Subscribe(&onBodyAttached);
            havok.signals.motionDestroyed.Subscribe(&onMotionDestroyed);
            base.AttachBodies(parent, &child, 1, 2);
            const bool unsubscribed = havok.signals.bodyAttached.Unsubscribe(&onBodyAttached) && havok.signals.motionDestroyed.Unsubscribe(&onMotionDestroyed);
            ctx.note("motions", std::format("child {} -> {}, the parent's {}", childMotion, childBody.motionIndex, parentBody.motionIndex));
            ctx.note("signals",
                std::format("attached {} (child {:X}, parent {:X}), motion destroyed {} ({})",
                    g_attached.calls,
                    g_attached.child,
                    g_attached.parent,
                    g_motionDestroyed.load(),
                    g_motionDestroyedId.load()));
            if (!unsubscribed) {
                return "a signal wasn't there to unsubscribe";
            }
            if (childBody.motionIndex != parentBody.motionIndex) {
                return "AttachBodies doesn't put the child on the parent's motion";
            }
            if (g_attached.calls != 1 || g_attached.child != child.value || g_attached.parent != parent.value) {
                return "the world's attached signal doesn't name the two bodies";
            }
            return g_motionDestroyed == 1 && g_motionDestroyedId == childMotion ? "" : "the motion the child left isn't destroyed";
        }

        // ---------------------------------------------------------------------------------------------------------
        // hknpWorld::GetEventSignal

        std::atomic<std::uint32_t> g_watchedBody{ NO_BODY };
        std::atomic<std::uint32_t> g_worldContacts{ 0 };
        std::atomic<std::uint32_t> g_worldContactsOthers{ 0 };
        std::atomic<std::uint32_t> g_worldContactsWrong{ 0 };
        std::atomic<std::uint32_t> g_bodyContacts{ 0 };

        void onWorldContact(const RE::hknpEventHandlerInput&, const RE::hknpEvent& a_event)
        {
            if (a_event.eventType != RE::hknpEventType::kContactImpulse || a_event.size != sizeof(RE::hknpContactImpulseEvent)) {
                ++g_worldContactsWrong;
                return;
            }
            const auto& contact = static_cast<const RE::hknpContactImpulseEvent&>(a_event);
            const auto watched = g_watchedBody.load();
            if (contact.bodyIds[0].value == watched || contact.bodyIds[1].value == watched) {
                ++g_worldContacts;
            } else {
                ++g_worldContactsOthers;
            }
        }

        void onBodyContact(const RE::hknpEventHandlerInput&, const RE::hknpEvent&)
        {
            ++g_bodyContacts;
        }

        struct Dropped : PlacedBody
        {
            std::uint32_t subscribedAt = 0;
        };

        /**
         * The world-wide contact signal hears the stimpak land, as its own body's signal (tested) does, and only contact
         * impulse events.
         */
        Step hearWorldContacts(Context& ctx, Dropped& placed)
        {
            constexpr std::uint32_t LANDING_FRAMES = 400;
            constexpr auto RAISE = std::to_underlying(RE::hknpCollisionFlagsEnum::kRaiseContactImpulseEvents);
            auto& havok = *placed.havok;
            RE::hknpWorld& base = havok;
            if (placed.subscribedAt == 0) {
                g_watchedBody = placed.id.value;
                g_worldContacts = 0;
                g_worldContactsOthers = 0;
                g_worldContactsWrong = 0;
                g_bodyContacts = 0;
                placed.subscribedAt = placed.since;
                const RE::hknpBSWorld::WriteLock lock{ havok };
                base.EnableBodyFlags(placed.id, RAISE, std::to_underlying(RE::hknpWorld::RebuildCachesMode::kRebuild));
                // each call may move the signals, so none is kept
                base.GetEventSignal(RE::hknpEventType::kContactImpulse)->Subscribe(&onWorldContact);
                base.GetEventSignalForBody(RE::hknpEventType::kContactImpulse, placed.id)->Subscribe(&onBodyContact);
                // up, to land again
                RE::hkVector4f up{ 0.0f, 0.0f, 3.0f, 0.0f };
                RE::hkVector4f still{};
                base.ActivateBody(placed.id);
                base.SetBodyVelocity(placed.id, up, still);
                return Step::next();
            }
            const bool heard = g_worldContacts > 0 && g_bodyContacts > 0 && placed.since > placed.subscribedAt + 60;
            if (!heard && placed.since < placed.subscribedAt + LANDING_FRAMES) {
                return Step::next();
            }
            bool world = false;
            bool body = false;
            {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                world = base.GetEventSignal(RE::hknpEventType::kContactImpulse)->Unsubscribe(&onWorldContact);
                body = base.GetEventSignalForBody(RE::hknpEventType::kContactImpulse, placed.id)->Unsubscribe(&onBodyContact);
            }
            ctx.note("contacts",
                std::format("{} of the stimpak and {} of other bodies by the world's signal ({} not contact impulses), {} by the body's",
                    g_worldContacts.load(),
                    g_worldContactsOthers.load(),
                    g_worldContactsWrong.load(),
                    g_bodyContacts.load()));
            if (!world || !body) {
                return Step::fail(std::format("Unsubscribe answers {} for the world's signal, {} for the body's", world, body));
            }
            if (g_worldContactsWrong > 0) {
                return Step::fail("the world's contact impulse signal gets other events");
            }
            return heard ? Step::pass() : Step::fail("the world's contact signal didn't hear the stimpak land");
        }

        // ---------------------------------------------------------------------------------------------------------
        // hknpWorld::CastShape, GetClosestPoints

        // hknpShapeCastQuery: the ray cast's query with a shape (S6/dispatcher-cast; the game's DecalCaster::ShapeCast, VR
        // 0x1E2E170, fills the same places for hknpWorld::CastShape).
        struct alignas(16) ShapeCastQuery
        {
            RE::hknpCollisionQuery base; // 00
            const RE::hknpShape* shape = nullptr; // 20
            std::uint64_t pad28 = 0; // 28
            RE::hkcdRay ray; // 30
            float accuracy = 0.001f; // 60
            std::uint32_t unk64 = 0; // 64
            std::uint32_t unk68 = 0; // 68
            std::uint32_t pad6C = 0; // 6C
            void* unk70 = nullptr; // 70
            void* pad78 = nullptr; // 78
        };

        static_assert(offsetof(ShapeCastQuery, ray) == 0x30 && sizeof(ShapeCastQuery) == 0x80);

        // hknpClosestPointsQuery, as DecalCaster::GetPenetrations (VR 0x1E2E430, 1.11.240 the same) fills it for
        // hknpWorld::GetClosestPoints: the query, the shape, the greatest distance looked at.
        struct alignas(16) ClosestPointsQuery
        {
            RE::hknpCollisionQuery base; // 00
            const RE::hknpShape* shape = nullptr; // 20
            float maxDistance = 0.0f; // 28
            std::uint32_t pad2C = 0; // 2C
            std::uint64_t unk30 = 0; // 30
            std::uint64_t pad38 = 0; // 38
        };

        static_assert(offsetof(ClosestPointsQuery, maxDistance) == 0x28 && sizeof(ClosestPointsQuery) == 0x40);

        /**
         * A small sphere cast down through the stimpak's box hits its body, and one 2 m beside it doesn't; the sphere at
         * the box's middle has the body among its closest points, and 3 m beside it with 0.5 m to look not.
         */
        std::string checkShapeQueries(Context& ctx, PlacedBody& placed)
        {
            if (!hasHavokHeap()) {
                return "the thread has no Havok heap";
            }
            auto* sphere = ownSphere(0.05f);
            auto& havok = *placed.havok;
            RE::hknpWorld& base = havok;
            RE::hkAabb box;
            std::uint32_t filter = 0;
            {
                const RE::hknpBSWorld::ReadLock lock{ havok };
                havok.GetBodyAabb(placed.id, &box);
                // the body's layer without its system group, so that the body itself isn't left out
                filter = havok.GetBody(placed.id).collisionFilterInfo & 0x0000FFFF;
            }
            auto* worldFilter = base.GetCollisionFilter();
            if (!sphere || !worldFilter) {
                return "no sphere, or the world has no collision filter";
            }
            const auto fill = [&](RE::hknpCollisionQuery& a_query) {
                a_query.filter = worldFilter;
                a_query.filterData.materialId.value = 0xFFFF;
                a_query.filterData.collisionFilterInfo = filter;
            };
            const RE::hkVector4f middle{ (box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f, (box.min.z + box.max.z) * 0.5f, 0.0f };

            // the query shape's orientation: the second argument is a hkRotationf (VR 0x15A6C9F passes it to the broad phase)
            alignas(16) float rotation[12]{ 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
            const auto cast = [&](const float a_sideways, BodyHits& a_hits) {
                const RE::hkVector4f top{ middle.x + a_sideways, middle.y, box.max.z + 1.0f, 0.0f };
                const RE::hkVector4f bottom{ top.x, top.y, box.min.z - 1.0f, 0.0f };
                RE::bhkPickData pick;
                pick.SetStartEnd(RE::HK_TO_NI<RE::NiPoint3>(top), RE::HK_TO_NI<RE::NiPoint3>(bottom));
                ShapeCastQuery query{};
                fill(query.base);
                query.shape = sphere;
                // the engine's own code fills the ray and its inverse
                query.ray = reinterpret_cast<const RE::hknpRayCastQuery&>(pick).ray;
                base.CastShape(&query, rotation, &a_hits, nullptr);
            };
            BodyHits down;
            cast(0.0f, down);
            BodyHits beside;
            cast(2.0f, beside);
            ctx.note("shape cast", std::format("{} hits down, {} 2 m beside", down.hits.size(), beside.hits.size()));
            if (!down.find(placed.id)) {
                return "a sphere cast down through the stimpak's box doesn't hit its body";
            }
            if (beside.find(placed.id)) {
                return "a sphere cast 2 m beside the stimpak hits it";
            }

            const auto closest = [&](const float a_sideways, BodyHits& a_hits) {
                ClosestPointsQuery query{};
                fill(query.base);
                query.shape = sphere;
                query.maxDistance = 0.5f;
                auto transform = identityAt({ middle.x + a_sideways, middle.y, middle.z, 0.0f });
                base.GetClosestPoints(&query, transform, &a_hits);
            };
            BodyHits inside;
            closest(0.0f, inside);
            BodyHits away;
            closest(3.0f, away);
            const auto* hit = inside.find(placed.id);
            ctx.note("closest points", std::format("{} at the middle, {} 3 m beside", inside.hits.size(), away.hits.size()));
            if (!hit) {
                return "the sphere in the stimpak's box doesn't have its body among the closest points";
            }
            ctx.note("closest", std::format("at {}, fraction {:.4f}", text(hit->position), *hit->fraction));
            return away.find(placed.id) ? "a sphere 3 m away finds the stimpak within 0.5 m" : "";
        }

        // ---------------------------------------------------------------------------------------------------------
        // bhkWorld::SetDeltaTime

        /**
         * SetDeltaTime's clock (VR 0x1DF7120; its bools are unused on VR, 1.10.163 and 1.11.240): the raw time is the one
         * given, the accumulated time the remainder plus it, the remainder 0, the substeps as many as fit, up to 6.
         */
        Step checkDeltaTime(Context& ctx)
        {
            constexpr float GIVEN = 0.004f;
            const float remainder = RE::bhkWorld::GetRemainderDeltaTime();
            RE::bhkWorld::SetDeltaTime(GIVEN, false, false);
            const float raw = RE::bhkWorld::GetRawDeltaTime();
            const float accumulated = RE::bhkWorld::GetAccumulatedDeltaTime();
            const float substep = RE::bhkWorld::GetSubstepDeltaTime();
            const auto substeps = RE::bhkWorld::GetSubstepCount();
            const float left = RE::bhkWorld::GetRemainderDeltaTime();
            ctx.note("clock",
                std::format("remainder {:.5f} -> {:.5f}, raw {:.5f}, accumulated {:.5f}, substep {:.5f}, {} substeps", remainder, left, raw, accumulated, substep, substeps));
            if (!isClose(raw, GIVEN, 1e-7f) || !isClose(accumulated, remainder + GIVEN, 1e-6f) || !isClose(left, 0.0f, 1e-9f)) {
                return Step::fail("SetDeltaTime doesn't set the raw and accumulated time and clear the remainder");
            }
            if (!(substep > 0.0f)) {
                return Step::fail("there is no substep");
            }
            const auto fit = (std::min)(6u, static_cast<std::uint32_t>(accumulated / substep));
            return substeps == fit ? Step::pass() : Step::fail(std::format("{} substeps for {} that fit", substeps, fit));
        }

        // ---------------------------------------------------------------------------------------------------------
        // bhkWorld::SetMotion

        /**
         * bhkWorld::SetMotion keyframes the stimpak and makes it dynamic again, through its collision objects'
         * SetMotionType: the body's own flags follow.
         */
        std::string checkSetMotion(Context& ctx, PlacedBody& placed)
        {
            using Preset = RE::hknpMotionPropertiesId::Preset;
            const auto state = [&] {
                const RE::hknpBSWorld::ReadLock lock{ *placed.havok };
                const auto& body = placed.havok->GetBody(placed.id);
                return std::make_tuple(RE::IsBodyKeyframed(body), RE::IsBodyDynamic(body), placed.havok->GetBodyMotion(placed.id)->motionPropertiesId);
            };
            const auto [keyframedBefore, dynamicBefore, propertiesBefore] = state();
            const bool toKeyframed = RE::bhkWorld::SetMotion(placed.root, Preset::KEYFRAMED, true, true, false);
            const auto [keyframed, dynamicWhile, propertiesWhile] = state();
            const bool toDynamic = RE::bhkWorld::SetMotion(placed.root, Preset::DYNAMIC, true, true, false);
            const auto [keyframedAfter, dynamic, propertiesAfter] = state();
            ctx.note("keyframed, dynamic, motion properties",
                std::format("{} {} {} -> {} {} {} -> {} {} {}",
                    keyframedBefore,
                    dynamicBefore,
                    propertiesBefore,
                    keyframed,
                    dynamicWhile,
                    propertiesWhile,
                    keyframedAfter,
                    dynamic,
                    propertiesAfter));
            if (!toKeyframed || !toDynamic) {
                return "SetMotion answers false";
            }
            if (keyframedBefore || !dynamicBefore) {
                return "the stimpak wasn't dynamic to start with";
            }
            if (!keyframed || dynamicWhile) {
                return "SetMotion KEYFRAMED doesn't keyframe the body";
            }
            return dynamic && !keyframedAfter ? "" : "SetMotion DYNAMIC doesn't make the body dynamic again";
        }

        // ---------------------------------------------------------------------------------------------------------
        // bhkWorld::AddPhysicsStepListener

        constexpr std::size_t LISTENER_SLOTS = 11;
        std::array<std::atomic<std::uint32_t>, LISTENER_SLOTS> g_listenerCalls{};

        /**
         * Slot N of the probe's listener: counts the call. The engine passes more arguments to some slots; none returns
         * anything (bhkWorld::Update, VR 0x1DF7729 and on, uses no answer).
         */
        template <std::size_t N>
        void listenerSlot(void*)
        {
            ++g_listenerCalls[N];
        }

        template <std::size_t... N>
        std::array<std::uintptr_t, LISTENER_SLOTS> makeListenerTable(std::index_sequence<N...>)
        {
            return { reinterpret_cast<std::uintptr_t>(&listenerSlot<N>)... };
        }

        /**
         * A bhkIWorldStepListener of the probe's own: a table of eleven counting functions, and the place the engine
         * writes its deferred-release arrays into before each call (VR 0x1DF7725).
         */
        struct OwnListener
        {
            const std::uintptr_t* table = nullptr;
            void* deferredReleaseColObjs = nullptr;
        };

        static_assert(sizeof(OwnListener) == sizeof(RE::bhkIWorldStepListener));

        OwnListener& ownListener()
        {
            static const auto table = makeListenerTable(std::make_index_sequence<LISTENER_SLOTS>{});
            static OwnListener listener{ table.data(), nullptr };
            return listener;
        }

        std::size_t listed(RE::bhkWorld& a_world, const RE::bhkIWorldStepListener* a_listener)
        {
            return static_cast<std::size_t>(std::ranges::count_if(a_world.stepListenerA, [&](const RE::bhkIWorldStepListener* a_entry) {
                return a_entry == a_listener;
            }));
        }

        struct Listening
        {
            RE::bhkWorld* world = nullptr;
            std::uint32_t addedAt = 0;
        };

        /**
         * The probe's listener added twice is in the world's list once, the physics steps call it, and it is taken out of
         * the list again by hand.
         */
        Step checkStepListener(Context& ctx, Listening& a_state)
        {
            auto& listener = ownListener();
            auto* asListener = reinterpret_cast<RE::bhkIWorldStepListener*>(&listener);
            if (!a_state.world) {
                a_state.world = playerWorld();
                if (!a_state.world) {
                    return Step::fail("the cell has no physics world");
                }
                for (auto& calls : g_listenerCalls) {
                    calls = 0;
                }
                listener.deferredReleaseColObjs = nullptr;
                const auto before = a_state.world->stepListenerA.size();
                a_state.world->AddPhysicsStepListener(*asListener);
                const auto once = listed(*a_state.world, asListener);
                a_state.world->AddPhysicsStepListener(*asListener);
                const auto twice = listed(*a_state.world, asListener);
                ctx.note("listeners", std::format("{} -> {}, the probe's listed {} then {}", before, a_state.world->stepListenerA.size(), once, twice));
                if (once != 1 || twice != 1 || a_state.world->stepListenerA.size() != before + 1) {
                    return Step::fail("AddPhysicsStepListener doesn't list the listener once");
                }
                a_state.addedAt = ctx.step();
                return Step::next();
            }
            std::uint32_t total = 0;
            for (const auto& calls : g_listenerCalls) {
                total += calls.load();
            }
            const bool called = total > 0 && listener.deferredReleaseColObjs != nullptr;
            if (!called && ctx.step() < a_state.addedAt + 60) {
                return Step::next();
            }
            if (a_state.world != playerWorld()) {
                return Step::fail("the world changed while the probe listened");
            }
            {
                auto& lock = a_state.world->stepListenerALock;
                lock.lock_write();
                auto& list = a_state.world->stepListenerA;
                if (const auto found = std::ranges::find(list, asListener); found != list.end()) {
                    list.erase(found);
                }
                lock.unlock_write();
            }
            std::string calls;
            for (std::size_t i = 0; i < LISTENER_SLOTS; ++i) {
                calls += std::format("{}{}", i == 0 ? "" : " ", g_listenerCalls[i].load());
            }
            ctx.note("calls by slot", calls);
            if (listed(*a_state.world, asListener) != 0) {
                return Step::fail("the listener couldn't be taken out again");
            }
            return called ? Step::pass() : Step::fail("the physics steps don't call the listener");
        }

        // ---------------------------------------------------------------------------------------------------------
        // bhkUtilFunctions::MoveFirstCollisionObjectToRoot

        /**
         * The stimpak's collision object moved onto a node of the probe's own and back (VR 0x1E17050): the nodes' and the
         * object's links follow; the node it leaves gets an identity transform, which is put back.
         */
        std::string checkMoveCollision(Context& ctx, PlacedBody& placed)
        {
            auto* collision = placed.collision;
            auto* owner = collision->GetSceneGraphObject();
            if (!owner || owner->collisionObject.get() != collision || !owner->IsNode()) {
                return "the collision object's node isn't a node that has it";
            }
            const RE::NiPointer<RE::NiNode> mine{ new RE::NiNode(0) };
            const auto local = owner->local;
            const auto flags = owner->flags.flags;

            const RE::hknpBSWorld::WriteLock lock{ *placed.havok };
            RE::bhkUtilFunctions::MoveFirstCollisionObjectToRoot(*mine, owner);
            const bool moved = mine->collisionObject.get() == collision && collision->GetSceneGraphObject() == mine.get() && !owner->collisionObject;
            const bool reset = isClose(owner->local.translate.x, 0.0f, 1e-6f) && isClose(owner->local.translate.y, 0.0f, 1e-6f) && isClose(owner->local.translate.z, 0.0f, 1e-6f) &&
                               isClose(owner->local.scale, 1.0f, 1e-6f);
            RE::bhkUtilFunctions::MoveFirstCollisionObjectToRoot(*owner, mine.get());
            const bool back = owner->collisionObject.get() == collision && collision->GetSceneGraphObject() == owner && !mine->collisionObject;
            owner->local = local;
            owner->flags.flags = flags;
            ctx.note("moved", std::format("onto the probe's node {}, the old node reset {}, back {}", moved, reset, back));
            if (!moved) {
                return "MoveFirstCollisionObjectToRoot doesn't move the collision object onto the root";
            }
            return back ? "" : "MoveFirstCollisionObjectToRoot doesn't move it back";
        }

        // ---------------------------------------------------------------------------------------------------------
        // hknpActionManager::AddAction, RemoveAction

        // The manager's actions: an hkArray of action pointers at 18 (VR 0x155B716, 1.11.240 the same).
        constexpr std::size_t ACTIONS = 0x18;

        std::int32_t timesListed(const RE::hknpActionManager& a_manager, const void* a_action)
        {
            const auto& actions = *reinterpret_cast<const RE::hkArray<void*>*>(reinterpret_cast<const std::byte*>(&a_manager) + ACTIONS);
            return static_cast<std::int32_t>(std::ranges::count_if(actions, [&](const void* a_entry) {
                return a_entry == a_action;
            }));
        }

        /**
         * The player's grab spring on the stimpak is in the world's action manager; removed it is not, and a second remove
         * fails; added again it is, once, and a second add fails.
         */
        std::string checkActions(Context& ctx, PlacedBody& placed)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto& reference = *placed.reference;
            if (!player.CreateMouseSpring(&reference, RE::PlayerCharacter::GrabbingType::kNormal, 80.0f, placed.root, reference.data.location) || player.grabSprings.empty()) {
                player.DestroyMouseSprings();
                return "CreateMouseSpring made no spring";
            }
            void* action = player.grabSprings[0].get();
            std::string wrong;
            {
                auto& havok = *placed.havok;
                const RE::hknpBSWorld::WriteLock lock{ havok };
                auto* manager = havok.GetActionManager();
                const auto made = timesListed(*manager, action);
                const auto removed = manager->RemoveAction(action);
                const auto gone = timesListed(*manager, action);
                const auto removedAgain = manager->RemoveAction(action);
                const auto added = manager->AddAction(action);
                const auto back = timesListed(*manager, action);
                const auto addedAgain = manager->AddAction(action);
                const auto once = timesListed(*manager, action);
                ctx.note("listed",
                    std::format("{} made, remove {} -> {}, again {}, add {} -> {}, again {} -> {}",
                        made,
                        removed == RE::hkResultEnum::kSuccess,
                        gone,
                        removedAgain == RE::hkResultEnum::kSuccess,
                        added == RE::hkResultEnum::kSuccess,
                        back,
                        addedAgain == RE::hkResultEnum::kSuccess,
                        once));
                if (made != 1) {
                    wrong = "the grab spring isn't in the world's action manager";
                } else if (!(removed == RE::hkResultEnum::kSuccess) || gone != 0 || !(removedAgain == RE::hkResultEnum::kFailure)) {
                    wrong = "RemoveAction doesn't take the action out once";
                } else if (!(added == RE::hkResultEnum::kSuccess) || back != 1 || !(addedAgain == RE::hkResultEnum::kFailure) || once != 1) {
                    wrong = "AddAction doesn't put the action in once";
                }
            }
            player.DestroyMouseSprings();
            return wrong;
        }

        // ---------------------------------------------------------------------------------------------------------
        // bhkNPCollisionObject::RemoveProperty, hknpBSWorld::ClearBodyProperty

        // TESHavokUtilities' telekinesis property (VR 0x626B74)
        constexpr std::uint16_t TELEKINESIS = 0xCB2F;

        RE::hknpBodyManager::PropertyBuffer* propertyBuffer(RE::hknpBSWorld& a_havok, const std::uint16_t a_key)
        {
            const auto& map = a_havok.bodyManager.propertyMap;
            if (!map.elem || map.hashMod < 0) {
                return nullptr;
            }
            for (std::int32_t i = 0; i <= map.hashMod; ++i) {
                if (map.elem[i].key == a_key) {
                    return map.elem[i].value;
                }
            }
            return nullptr;
        }

        // The body's bit of the property's occupancy (VR 0x1765236: the bit field's words at 08, its bits at 18).
        std::uint32_t* occupancyWord(RE::hknpBodyManager::PropertyBuffer& a_buffer, const RE::hknpBodyId a_id)
        {
            auto& bits = a_buffer.occupancy.storage;
            if (a_id.value >= static_cast<std::uint32_t>(bits.numBits)) {
                return nullptr;
            }
            return &bits.words[static_cast<std::int32_t>(a_id.value >> 5)];
        }

        bool hasProperty(RE::hknpBodyManager::PropertyBuffer& a_buffer, const RE::hknpBodyId a_id)
        {
            const auto* word = occupancyWord(a_buffer, a_id);
            return word && ((*word >> (a_id.value & 31)) & 1) != 0;
        }

        /**
         * The telekinesis property TESHavokUtilities sets: RemoveProperty and ClearBodyProperty each take the body's
         * occupancy bit away. Between them the bit is set back by hand, and ClearTelekinesisObject ends it as the game does.
         */
        std::string checkProperties(Context& ctx, PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            RE::TESHavokUtilities::SetTelekinesisObject(placed.collision, 2.5f);
            auto* buffer = propertyBuffer(havok, TELEKINESIS);
            if (!buffer || !hasProperty(*buffer, placed.id)) {
                RE::TESHavokUtilities::ClearTelekinesisObject(placed.collision);
                return "SetTelekinesisObject left no property on the body";
            }
            const auto setBack = [&] {
                *occupancyWord(*buffer, placed.id) |= 1u << (placed.id.value & 31);
            };
            bool removed = false;
            bool afterRemove = true;
            bool afterClear = true;
            {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                removed = placed.collision->RemoveProperty(TELEKINESIS);
                afterRemove = hasProperty(*buffer, placed.id);
                setBack();
                havok.ClearBodyProperty(placed.id, TELEKINESIS);
                afterClear = hasProperty(*buffer, placed.id);
                setBack();
            }
            RE::TESHavokUtilities::ClearTelekinesisObject(placed.collision);
            const bool afterGame = hasProperty(*buffer, placed.id);
            ctx.note("property", std::format("RemoveProperty {} -> {}, ClearBodyProperty -> {}, ClearTelekinesisObject -> {}", removed, afterRemove, afterClear, afterGame));
            if (!removed || afterRemove) {
                return "RemoveProperty doesn't take the body's property away";
            }
            if (afterClear) {
                return "ClearBodyProperty doesn't take the body's property away";
            }
            return afterGame ? "the property set back by hand isn't the one the game clears" : "";
        }

        // ---------------------------------------------------------------------------------------------------------
        // hknpMaterial's copy constructor

        /**
         * A copy of a material of the world's library, one with a name and a friction other than Havok's default: the
         * copy constructor (VR 0x1536DA0) assigns the name and copies the 0x48 bytes after it.
         */
        Step checkMaterialCopy(Context& ctx)
        {
            auto* havok = RE::hknpBSWorld::FromBhkWorld(playerWorld());
            if (!havok || !havok->materialLibrary) {
                return Step::fail("the cell has no Havok world");
            }
            const RE::hknpBSWorld::ReadLock lock{ *havok };
            const auto& entries = havok->materialLibrary->entries.elements;
            // the best a material can show: a name, and a friction other than a new material's
            const RE::hknpMaterial* source = nullptr;
            int best = -1;
            for (const auto& entry : entries) {
                const auto& material = entry.pod;
                const int score = (material.name.empty() ? 0 : 2) + (isClose(material.dynamicFriction.ToFloat(), 0.5f, 1e-3f) ? 0 : 1);
                if (score > best) {
                    best = score;
                    source = &material;
                }
            }
            if (!source) {
                return Step::fail("the world's material library is empty");
            }
            const RE::hknpMaterial copy{ *source };
            const bool named = !source->name.empty();
            ctx.note("material",
                std::format("{}: friction {:.3f}, restitution {:.3f}, flags {:X}; the copy {}: {:.3f}, {:.3f}, {:X}",
                    named ? source->name.c_str() : "no name",
                    source->dynamicFriction.ToFloat(),
                    source->restitution.ToFloat(),
                    source->flags,
                    copy.name.empty() ? "no name" : copy.name.c_str(),
                    copy.dynamicFriction.ToFloat(),
                    copy.restitution.ToFloat(),
                    copy.flags));
            if (named && (copy.name.empty() || std::string_view{ copy.name.c_str() } != source->name.c_str())) {
                return Step::fail("the copy's name hasn't the material's text");
            }
            constexpr std::size_t AFTER_NAME = 0x08;
            const bool same = std::memcmp(reinterpret_cast<const std::byte*>(&copy) + AFTER_NAME,
                                  reinterpret_cast<const std::byte*>(source) + AFTER_NAME,
                                  sizeof(RE::hknpMaterial) - AFTER_NAME) == 0;
            return same ? Step::pass() : Step::fail("the copy's fields aren't the material's");
        }

        // ---------------------------------------------------------------------------------------------------------
        // bhkPhysicsSystem::CreateInstance

        /**
         * A new system of the stimpak's data makes an instance in the world, 200 units above: its bodies are the data's,
         * in this world. Removed and released again under the world's lock.
         */
        std::string checkCreateInstance(Context& ctx, PlacedBody& placed)
        {
            auto* data = placed.collision->GetPhysicsSystem()->data;
            RE::NiPointer<RE::bhkPhysicsSystem> system{ new RE::bhkPhysicsSystem(*data) };
            RE::hkTransformf transform;
            placed.collision->GetTransform(transform);
            transform.translation.z += 200.0f * RE::BS_TO_HK_SCALE;
            const bool made = system->CreateInstance(*placed.world, transform);
            auto* instance = system->GetInstance();
            std::string wrong;
            ctx.note("instance", std::format("{} ({}), {} bodies of {}", made, className(instance), instance ? instance->bodyIds.size() : 0, data->bodyCinfos.size()));
            if (!made || !instance || className(instance) != "hknpPhysicsSystem") {
                wrong = "CreateInstance made no instance";
            } else if (instance->world.get() != placed.havok || instance->bodyIds.size() != data->bodyCinfos.size()) {
                wrong = "the instance isn't in the world with the data's bodies";
            } else {
                const RE::hknpBSWorld::ReadLock lock{ *placed.havok };
                for (std::int32_t i = 0; i < instance->bodyIds.size(); ++i) {
                    const auto id = instance->bodyIds[i];
                    if (id.value == NO_BODY || placed.havok->GetBody(id).shape != data->bodyCinfos[i].shape) {
                        wrong = std::format("body {} isn't its template's", i);
                        break;
                    }
                }
            }
            {
                const RE::hknpBSWorld::WriteLock lock{ *placed.havok };
                if (instance) {
                    system->RemoveFromWorld();
                }
                system.reset();
            }
            return wrong;
        }

        // ---------------------------------------------------------------------------------------------------------
        // hkLifoAllocator::AllocateFromNewSlab, SlowBlockFree

        /**
         * A slab of the probe's own allocator: AllocateFromNewSlab gives its start and leaves the allocator in it; a block
         * freed out of order by SlowBlockFree stays until the block above it goes, and then both go (BlockFree, tested).
         */
        Step checkLifo(Context& ctx)
        {
            if (!hasHavokHeap()) {
                return Step::fail("the thread has no Havok heap");
            }
            auto* heap = RE::hkMemoryRouter::GetInstancePtr()->heap;
            RE::hkLifoAllocator lifo;
            lifo.Init(heap, heap, heap);
            constexpr std::int32_t SIZE = 64;
            auto* slab = static_cast<std::byte*>(lifo.AllocateFromNewSlab(SIZE));
            const bool inSlab = slab && lifo.cur == slab + SIZE && lifo.end == slab + lifo.slabSize;
            auto* first = static_cast<std::byte*>(lifo.BlockAlloc(SIZE));
            auto* second = static_cast<std::byte*>(lifo.BlockAlloc(SIZE));
            const bool stacked = first == slab + SIZE && second == first + SIZE;
            lifo.SlowBlockFree(first, SIZE);
            const bool kept = lifo.cur == second + SIZE && lifo.firstNonLifoEnd == second;
            lifo.BlockFree(second, SIZE);
            const bool bothGone = lifo.cur == first;
            lifo.BlockFree(slab, SIZE);
            RE::hkMemoryAllocator* back[3]{};
            lifo.Quit(back);
            ctx.note("lifo", std::format("new slab {}, stacked on it {}, out of order kept {}, both gone with the top {}", inSlab, stacked, kept, bothGone));
            if (!inSlab) {
                return Step::fail("AllocateFromNewSlab doesn't start a slab with the block");
            }
            if (!stacked) {
                return Step::fail("the blocks after it aren't in the new slab");
            }
            return kept && bothGone ? Step::pass() : Step::fail("SlowBlockFree doesn't keep a block freed out of order until the one above it goes");
        }
    }

    // The world's creation info, filled by the world itself
    REBENCH_PROBE("Sweep", "havok-world-cinfo", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "hknpWorld::GetCinfo fills the world's gravity, libraries, filter, stream allocator and body capacity, with references that go again",
        },
        [](Context& ctx) -> Step {
            return checkCinfo(ctx);
        });

    // A sphere on a stimpak's body and its own shape back
    REBENCH_PROBE("Sweep", "havok-body-shape", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpWorld::SetBodyShape gives the body the shape; the shapes' references follow hknpWorld::AreBodyShapesReferenceCounted",
        },
        [](Context& ctx) -> Step {
            return onceWithBody(ctx, [&](PlacedBody& placed) {
                return checkBodyShape(ctx, placed);
            });
        });

    // A stimpak's body onto a motion of the probe's own
    REBENCH_PROBE("Sweep", "havok-body-motion", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpWorld::SetBodyMotion moves the body onto a motion the probe made: the body's index and the motion's first body follow, the motion left "
                           "behind is destroyed",
        },
        [](Context& ctx) -> Step {
            return onceWithBody(ctx, [&](PlacedBody& placed) {
                return checkBodyMotion(ctx, placed);
            });
        });

    // Where a stimpak at a known velocity will be, and its center of mass
    REBENCH_PROBE("Sweep", "havok-predict", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpWorld::PredictBodyTransform moves the body by its velocity times the time, without a turn; bhkNPCollisionObject::GetCenterOfMassInWorld "
                           "gives the motion's position (true), and false for an object without a world",
        },
        [](Context& ctx) -> Step {
            return onceWithBody(ctx, [&](PlacedBody& placed) {
                return checkPrediction(ctx, placed);
            });
        });

    // A stimpak's caches made again
    REBENCH_PROBE("Sweep", "havok-rebuild-caches", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 500,
            .description = "hknpWorld::RebuildBodyCollisionCaches marks the body's previous box invalid; the next steps fill it again",
        },
        [](Context& ctx) -> Step {
            struct Rebuilt : PlacedBody
            {
                std::uint32_t rebuiltAt = 0;
            };
            auto& placed = ctx.state<Rebuilt>();
            return withBody(ctx, placed, [&]() -> Step {
                return checkRebuildCaches(ctx, placed, placed.rebuiltAt);
            });
        });

    // A hinge between two stimpaks, through its life
    REBENCH_PROBE("Sweep", "havok-constraints", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpWorld::CreateConstraint, DisableConstraint, EnableConstraint and DestroyConstraints on a hinge between two stimpaks: the world's count, "
                           "the constraint's slot and flag, and the world's constraint signals follow",
        },
        [](Context& ctx) -> Step {
            auto& pair = ctx.state<Pair>();
            const auto placed = placePair(ctx, pair);
            if (!placed) {
                return Step::next();
            }
            if (!placed->empty()) {
                return finishPair(ctx, pair, Step::fail(*placed));
            }
            const auto wrong = checkConstraints(ctx, pair);
            return finishPair(ctx, pair, wrong.empty() ? Step::pass() : Step::fail(wrong));
        });

    // One stimpak attached to another
    REBENCH_PROBE("Sweep", "havok-attach-bodies", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpWorld::AttachBodies puts a stimpak on another's motion: the body's motion index and the world's attached and motion-destroyed "
                           "signals follow",
        },
        [](Context& ctx) -> Step {
            auto& pair = ctx.state<Pair>();
            const auto placed = placePair(ctx, pair);
            if (!placed) {
                return Step::next();
            }
            if (!placed->empty()) {
                return finishPair(ctx, pair, Step::fail(*placed));
            }
            const auto wrong = checkAttach(ctx, pair);
            return finishPair(ctx, pair, wrong.empty() ? Step::pass() : Step::fail(wrong));
        });

    // The world-wide contact signal hears a stimpak land
    REBENCH_PROBE("Sweep", "havok-event-signal", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "hknpWorld::GetEventSignal(kContactImpulse) hears the stimpak land, as its body's own signal does, and gets only contact impulse events",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<Dropped>();
            return withBody(ctx, placed, [&]() -> Step {
                return hearWorldContacts(ctx, placed);
            });
        });

    // A sphere swept and set against a stimpak
    REBENCH_PROBE("Sweep", "havok-shape-queries", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpWorld::CastShape hits a stimpak with a sphere cast down through it and misses it 2 m aside; hknpWorld::GetClosestPoints finds it from its "
                           "middle and not from 3 m away",
        },
        [](Context& ctx) -> Step {
            return onceWithBody(ctx, [&](PlacedBody& placed) {
                return checkShapeQueries(ctx, placed);
            });
        });

    // The physics clock set from outside
    REBENCH_PROBE("Sweep", "havok-delta-time", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "bhkWorld::SetDeltaTime sets the raw time, adds it to the remainder as the accumulated time and clears the remainder; the substeps are as "
                           "many as fit, up to 6 (the tested getters)",
        },
        [](Context& ctx) -> Step {
            return checkDeltaTime(ctx);
        });

    // A stimpak keyframed and made dynamic again by its 3D
    REBENCH_PROBE("Sweep", "havok-set-motion", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "bhkWorld::SetMotion KEYFRAMED keyframes the stimpak's body, DYNAMIC makes it dynamic again, as the body's flags say",
        },
        [](Context& ctx) -> Step {
            return onceWithBody(ctx, [&](PlacedBody& placed) {
                return checkSetMotion(ctx, placed);
            });
        });

    // A step listener of the probe's own
    REBENCH_PROBE("Sweep", "havok-step-listener", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 70,
            .description = "bhkWorld::AddPhysicsStepListener lists the probe's listener once, however often it is added; the physics steps call it; it is taken out again",
        },
        [](Context& ctx) -> Step {
            return checkStepListener(ctx, ctx.state<Listening>());
        });

    // A stimpak's collision object onto another node and back
    REBENCH_PROBE("Sweep", "havok-move-collision", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "bhkUtilFunctions::MoveFirstCollisionObjectToRoot moves a stimpak's collision object onto a node of the probe's own and back: the nodes and the "
                           "object link to each other",
        },
        [](Context& ctx) -> Step {
            return onceWithBody(ctx, [&](PlacedBody& placed) {
                return checkMoveCollision(ctx, placed);
            });
        });

    // The player's grab spring in and out of the world's action manager
    REBENCH_PROBE("Sweep", "havok-action-manager", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpActionManager::RemoveAction takes the player's grab spring out of the manager's list once, AddAction puts it back once; a second call fails",
        },
        [](Context& ctx) -> Step {
            return onceWithBody(ctx, [&](PlacedBody& placed) {
                return checkActions(ctx, placed);
            });
        });

    // A stimpak's telekinesis property taken away
    REBENCH_PROBE("Sweep", "havok-body-properties", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "bhkNPCollisionObject::RemoveProperty and hknpBSWorld::ClearBodyProperty each take the telekinesis property SetTelekinesisObject set off the "
                           "body (its occupancy bit)",
        },
        [](Context& ctx) -> Step {
            return onceWithBody(ctx, [&](PlacedBody& placed) {
                return checkProperties(ctx, placed);
            });
        });

    // A material of the world's library, copied
    REBENCH_PROBE("Sweep", "havok-material-copy", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "hknpMaterial's copy constructor copies a material of the world's library: the same name, the same fields",
        },
        [](Context& ctx) -> Step {
            return checkMaterialCopy(ctx);
        });

    // A second instance of a stimpak's physics system
    REBENCH_PROBE("Sweep", "havok-system-instance", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "bhkPhysicsSystem::CreateInstance on a new system of a stimpak's data makes an hknpPhysicsSystem in the world with the data's bodies",
        },
        [](Context& ctx) -> Step {
            return onceWithBody(ctx, [&](PlacedBody& placed) {
                return checkCreateInstance(ctx, placed);
            });
        });

    // The LIFO allocator's slow paths on an allocator of the probe's own
    REBENCH_PROBE("Sweep", "havok-lifo-slabs", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "hkLifoAllocator::AllocateFromNewSlab starts a slab with the block; SlowBlockFree keeps a block freed out of order until the one above it goes",
        },
        [](Context& ctx) -> Step {
            return checkLifo(ctx);
        });
}
