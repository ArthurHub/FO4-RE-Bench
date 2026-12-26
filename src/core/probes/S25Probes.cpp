// Slice S25: the rest of Havok: collision objects, physics systems, the world's helpers, Havok's memory and math. The
// probes on a body place a stimpak of their own and delete it again; what they make on Havok's heap they release.

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr std::uint32_t STIMPAK = 0x23736;
        // Havok keeps a position and a node's transform a step apart while a body falls
        constexpr float MAX_OFF = 30.0f;
        constexpr std::uint32_t PLACING_FRAMES = 240;
        constexpr std::uint32_t FALLS_ASLEEP = 2000;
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
            return std::format("{:.3f} {:.3f} {:.3f} {:.3f}", v.x, v.y, v.z, v.w);
        }

        RE::bhkWorld* playerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            return cell ? cell->GetbhkWorld() : nullptr;
        }

        /**
         * The object a probe placed, with what Havok has of it once its 3D is loaded.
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
            RE::hknpBodyId id{ 0x7FFFFFFF };
        };

        /**
         * Places the stimpak in front of the player on the first call, then waits for its body. Nothing while it waits; an
         * error text, or an empty one once everything in `placed` is there. Its pointers are read anew each frame.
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
                placed.handle = game::placeInWorld(*object, position, 0.0f);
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
            placed.id = placed.collision ? placed.collision->GetBodyId() : RE::hknpBodyId{ 0x7FFFFFFF };
            if (placed.havok && placed.id.value != 0x7FFFFFFF && placed.world->IsBodyAdded(placed.id)) {
                // a placed body waits to be added at a later step, and has no island and no broad-phase entry until then
                bool inBroadPhase = false;
                {
                    const RE::hknpBSWorld::ReadLock lock{ *placed.havok };
                    inBroadPhase = placed.havok->GetBody(placed.id).broadPhaseId != 0xFFFFFFFF;
                }
                if (!inBroadPhase && !placed.woken) {
                    // on 1.11.240 a placed body can wait to be added until something wakes it
                    placed.woken = RE::bhkWorld::Activate(placed.root, true, true, true);
                    ctx.note("woken while waiting to be added", std::format("at frame {}", placed.waited));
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
         * Deletes the placed object and answers with the probe's outcome.
         */
        Step finish(Context& ctx, PlacedBody& placed, Step outcome)
        {
            if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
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

        RE::hkVector4f bodyPosition(const RE::hknpBody& body)
        {
            return { body.translation[0], body.translation[1], body.translation[2], 0.0f };
        }

        /**
         * The collision object's getters against the body, its motion, its world and its system's data.
         */
        Step checkGetters(Context& ctx, const PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            auto* collision = placed.collision;
            auto* system = collision->GetPhysicsSystem();
            ctx.note("classes", std::format("{}, {}", className(collision), className(system)));
            if (RE::bhkNPCollisionObject::GetbhkNPCollisionObject(collision->sceneObject) != collision) {
                return Step::fail("GetbhkNPCollisionObject of the owner node gives another object");
            }
            if (collision->GetWorld() != &havok || system->GetWorld() != &havok || system->GetBhkWorld() != placed.world) {
                return Step::fail("GetWorld or GetBhkWorld gives another world");
            }
            if (!collision->HasInstance() || collision->IsAddedToWorld() != placed.world->IsBodyAdded(placed.id)) {
                return Step::fail(std::format("instance {}, added {}", collision->HasInstance(), collision->IsAddedToWorld()));
            }
            const float mass = collision->GetMass();
            const float templateMass = collision->GetMassFromSystemData();
            ctx.note("mass, template's", std::format("{:.3f}, {:.3f}", mass, templateMass));
            if (!(mass > 0.0f) || !isClose(mass, templateMass, mass * 0.01f)) {
                return Step::fail("the mass isn't the template's");
            }
            const auto index = collision->systemBodyIdx;
            if (system->GetBodyCinfo(index) != &system->data->bodyCinfos[static_cast<std::int32_t>(index)] || system->GetMotionCinfo(0) != &system->data->motionCinfos[0]) {
                return Step::fail("GetBodyCinfo or GetMotionCinfo isn't the data's");
            }
            if (system->GetNumConstraintCinfo() > 0 && system->GetConstraintCinfo(0) != system->data->constraintCinfos.data()) {
                return Step::fail("GetConstraintCinfo isn't the data's");
            }
            if (collision->IsBodyConstrained() || collision->IsBodyConstrainedToWorld()) {
                return Step::fail("a stimpak is constrained");
            }
            RE::hkVector4f linear, angular, angularAlone;
            RE::hkAabb aabb;
            bool trigger = false;
            bool compound = false;
            {
                const RE::hknpBSWorld::ReadLock lock{ havok };
                const auto& body = havok.GetBody(placed.id);
                const auto& motion = *havok.GetBodyMotion(placed.id);
                if (RE::bhkNPCollisionObject::Getbhk(body) != collision) {
                    return Step::fail("Getbhk of the body gives another object");
                }
                if (&havok.GetBodyLinearVelocity(placed.id) != &motion.linearVelocity) {
                    return Step::fail("GetBodyLinearVelocity isn't the motion's");
                }
                // a compound body is one of several bodies on one motion, whatever its shape
                compound = body.nextAttachedBodyId != body.bodyId.value && body.nextAttachedBodyId != 0x7FFFFFFF;
                const auto* material = havok.GetMaterial(body.materialId.value);
                trigger = material && material->triggerType.underlying() != 0;
                const bool first = motion.firstBodyId == placed.id.value;
                if (collision->IsBodyFirstAttachedToMotion() != first) {
                    return Step::fail("IsBodyFirstAttachedToMotion isn't the motion's first body");
                }
                const auto flags = body.flags;
                // the game's flag of a body it adds from its pending list: it stays once the body is in the world
                constexpr std::uint32_t PENDING_ADD = 0x40000;
                ctx.note("pending-add flag", std::format("{}", collision->IsPendingAddToWorld()));
                if (collision->IsPendingAddToWorld() != ((flags & PENDING_ADD) != 0)) {
                    return Step::fail(std::format("IsPendingAddToWorld isn't the body's flag {:X}", PENDING_ADD));
                }
                using F = RE::hknpCollisionFlagsEnum;
                if (collision->IsBodyStatic() != ((flags & std::to_underlying(F::kIsStatic)) != 0) ||
                    collision->IsBodyKeyframed() != ((flags & std::to_underlying(F::kIsKeyframed)) != 0) ||
                    collision->IsBodyStaticOrKeyframed() != ((flags & (std::to_underlying(F::kIsStatic) | std::to_underlying(F::kIsKeyframed))) != 0) ||
                    collision->IsActive() != ((flags & std::to_underlying(F::kIsActive)) != 0)) {
                    return Step::fail(std::format("the body's flags {:08X} read otherwise", flags));
                }
                if (!collision->GetVelocity(linear, angular) || !collision->GetAngularVelocity(angularAlone)) {
                    return Step::fail("GetVelocity or GetAngularVelocity finds no body");
                }
                if (!isClose(linear, motion.linearVelocity, 1e-4f) || !isClose(angularAlone, angular, 1e-4f)) {
                    return Step::fail(std::format("velocities {} / {}, the motion's {}", text(linear), text(angular), text(motion.linearVelocity)));
                }
                if (!collision->GetAabb(aabb)) {
                    return Step::fail("GetAabb finds no body");
                }
                const auto position = bodyPosition(body);
                if (position.x < aabb.min.x || position.y < aabb.min.y || position.z < aabb.min.z || position.x > aabb.max.x || position.y > aabb.max.y ||
                    position.z > aabb.max.z) {
                    return Step::fail(std::format("the body at {} is outside its box {} - {}", text(position), text(aabb.min), text(aabb.max)));
                }
            }
            RE::hkVector4f angularWorld;
            havok.GetBodyAngularVelocity(placed.id, angularWorld);
            if (!isClose(angularWorld, angular, 1e-3f)) {
                return Step::fail("GetAngularVelocity isn't the world's");
            }
            if (collision->IsTrigger() != trigger || collision->IsCompoundBody() != compound) {
                return Step::fail(
                    std::format("trigger {} (material {}), compound {} (attached bodies {})", collision->IsTrigger(), trigger, collision->IsCompoundBody(), compound));
            }
            return Step::pass();
        }

        /**
         * Impulses through the collision object and the world change the velocity by impulse over mass.
         */
        Step checkImpulses(Context& ctx, const PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            auto* collision = placed.collision;
            const float mass = collision->GetMass();
            constexpr float IMPULSE = 0.5f;
            RE::hkVector4f before, after, angularBefore, angularAfter;
            const RE::hknpBSWorld::WriteLock lock{ havok };
            auto& world = havok; // hknpBSWorld's own impulses, which also wake a body waiting to be added
            collision->GetVelocity(before, angularBefore);
            RE::hkVector4f up{ 0.0f, 0.0f, IMPULSE * mass, 0.0f };
            world.ApplyBodyLinearImpulse(placed.id, up);
            collision->GetVelocity(after, angularAfter);
            ctx.note("linear impulse", std::format("{} -> {}", text(before), text(after)));
            if (!isClose(after.z - before.z, IMPULSE, 0.01f)) {
                return Step::fail("ApplyBodyLinearImpulse didn't add impulse over mass");
            }
            auto center = bodyPosition(havok.GetBody(placed.id));
            world.ApplyBodyImpulseAt(placed.id, up, center);
            RE::hkVector4f atCenter, unused;
            collision->GetVelocity(atCenter, unused);
            if (!isClose(atCenter.z - after.z, IMPULSE, 0.01f)) {
                return Step::fail("ApplyBodyImpulseAt at the body's position didn't add impulse over mass");
            }
            RE::hkVector4f spin{ 0.0f, 0.0f, 0.01f, 0.0f };
            collision->GetAngularVelocity(angularBefore);
            world.ApplyBodyAngularImpulse(placed.id, spin);
            collision->GetAngularVelocity(angularAfter);
            RE::hkVector4f angularLast;
            collision->ApplyAngularImpulse(spin);
            collision->GetAngularVelocity(angularLast);
            ctx.note("angular", std::format("{} -> {} -> {}", text(angularBefore), text(angularAfter), text(angularLast)));
            if (isClose(angularAfter, angularBefore, 1e-6f) || isClose(angularLast, angularAfter, 1e-6f)) {
                return Step::fail("an angular impulse left the angular velocity as it was");
            }
            return Step::pass();
        }

        /**
         * The scene-graph writer, ResetSim and ForceNoSync, by the node and the body. ResetSim only sets kResetPos on each
         * collision object: the body goes back to its node at a later update, so the probe waits for it.
         */
        Step checkSceneGraph(Context& ctx, PlacedBody& placed)
        {
            using Flag = RE::bhkNPCollisionObjectBase::Flag;
            auto& havok = *placed.havok;
            auto* collision = placed.collision;
            auto* node = collision->sceneObject;
            const auto bodyToNode = [&] {
                const RE::hknpBSWorld::ReadLock lock{ havok };
                return RE::HK_TO_NI<RE::NiPoint3>(bodyPosition(havok.GetBody(placed.id))).GetDistance(node->world.translate);
            };
            if (placed.mark == 0) {
                auto target = node->world;
                target.translate.z += 10.0f;
                const bool local = (collision->flags.flags & std::to_underlying(Flag::kSetLocalPos)) != 0;
                collision->SetSceneGraphTransformAndNotify(target);
                const auto& moved = local ? node->local.translate : node->world.translate;
                ctx.note("scene graph", std::format("local {}, asked z {:.2f} (game units), node z {:.2f}", local, target.translate.z, moved.z));
                if (!isClose(moved.z, target.translate.z, 0.01f)) {
                    return Step::fail("SetSceneGraphTransformAndNotify didn't move the node");
                }
                {
                    const RE::hknpBSWorld::WriteLock lock{ havok };
                    RE::hkTransformf away;
                    collision->GetTransform(away);
                    away.translation.z += 100.0f * RE::BS_TO_HK_SCALE;
                    havok.SetBodyTransform(placed.id, away);
                }
                const auto before = bodyToNode();
                RE::bhkNPCollisionObject::ResetSim(placed.root);
                const bool reset = (collision->flags.flags & std::to_underlying(Flag::kResetPos)) != 0;
                ctx.note("ResetSim", std::format("body {:.1f} from its node, kResetPos {}", before, reset));
                if (before < MAX_OFF || !reset) {
                    return Step::fail("the body wasn't moved away, or ResetSim didn't set kResetPos");
                }
                placed.mark = placed.since;
                return Step::next();
            }
            const auto off = bodyToNode();
            if (off > MAX_OFF) {
                return placed.since < placed.mark + 60 ? Step::next() : Step::fail(std::format("the body stayed {:.1f} from its node 60 frames after ResetSim", off));
            }
            ctx.note("back after", std::format("{} frames, {:.1f} from its node", placed.since - placed.mark, off));
            collision->ForceNoSync();
            const auto flags = collision->flags.flags;
            const bool limb = (flags & std::to_underlying(Flag::kDismemberedLimb)) != 0;
            if ((flags & std::to_underlying(Flag::kResetPos)) != 0 || ((flags & std::to_underlying(Flag::kSyncOnUpdate)) != 0) != limb) {
                return Step::fail(std::format("ForceNoSync left flags {:04X}", flags));
            }
            return Step::pass();
        }

        /**
         * New collision objects of the placed object's system, the unlinked kind and a proxy: their class, their system or
         * target and the references they take.
         */
        Step checkNewObjects(Context& ctx, const PlacedBody& placed)
        {
            // A system of the same data without an instance: the destructors below then leave the placed body alone
            const RE::NiPointer<RE::bhkPhysicsSystem> owner{ new RE::bhkPhysicsSystem(*placed.collision->GetPhysicsSystem()->data) };
            auto* system = owner.get();
            const auto systemCount = system->refCount;
            {
                const RE::NiPointer<RE::bhkNPCollisionObject> made{ RE::bhkNPCollisionObject::Create(placed.collision->systemBodyIdx, system) };
                const RE::NiPointer<RE::bhkNPCollisionObjectUnlinked> unlinked{ RE::bhkNPCollisionObjectUnlinked::Create(0, system) };
                ctx.note("made", std::format("{}, {}", className(made.get()), className(unlinked.get())));
                if (className(made.get()) != "bhkNPCollisionObject" || className(unlinked.get()) != "bhkNPCollisionObjectUnlinked") {
                    return Step::fail("Create made another class");
                }
                if (made->GetPhysicsSystem() != system || made->systemBodyIdx != placed.collision->systemBodyIdx || system->refCount != systemCount + 2 || made->HasInstance()) {
                    return Step::fail(
                        std::format("system {}, index {}, references {} -> {}", made->GetPhysicsSystem() == system, made->systemBodyIdx, systemCount, system->refCount));
                }
                const auto targetCount = made->refCount;
                RE::NiTransform transform;
                transform.translate = { 1.0f, 2.0f, 3.0f };
                const RE::NiPointer<RE::bhkNPCollisionProxyObject> proxy{ RE::bhkNPCollisionProxyObject::Create(*made, transform) };
                if (className(proxy.get()) != "bhkNPCollisionProxyObject" || proxy->target.get() != made.get() || made->refCount != targetCount + 1) {
                    return Step::fail(std::format("proxy {}, target {}", className(proxy.get()), proxy->target.get() == made.get()));
                }
                if (proxy->unk30.translate.GetDistance(transform.translate) > 0.001f) {
                    return Step::fail("the proxy's transform isn't the one it got");
                }
            }
            return system->refCount == systemCount ? Step::pass() : Step::fail("the new objects kept a reference on the system");
        }

        /**
         * A second instance of the placed object's system data: its bodies are the data's, and it goes again.
         */
        Step checkSystemCreate(Context& ctx, const PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            const auto* data = placed.collision->GetPhysicsSystem()->data;
            RE::hkTransformf transform;
            placed.collision->GetTransform(transform);
            transform.translation.z += 200.0f * RE::BS_TO_HK_SCALE;
            RE::hknpPhysicsSystem* made = nullptr;
            {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                made = RE::hknpPhysicsSystem::Create(data, &havok, transform, RE::hknpWorld::AdditionMode::kAddBodyNow);
            }
            if (!made) {
                return Step::fail("Create made nothing");
            }
            ctx.note("bodies", std::format("{} of {}", made->bodyIds.size(), data->bodyCinfos.size()));
            Step outcome = Step::pass();
            if (className(made) != "hknpPhysicsSystem" || made->bodyIds.size() != data->bodyCinfos.size() || made->world.get() != &havok) {
                outcome = Step::fail("the system isn't the data's");
            } else {
                const RE::hknpBSWorld::ReadLock lock{ havok };
                for (std::int32_t i = 0; i < made->bodyIds.size(); ++i) {
                    const auto id = made->bodyIds[i];
                    if (id.value == 0x7FFFFFFF || havok.GetBody(id).shape != data->bodyCinfos[i].shape) {
                        outcome = Step::fail(std::format("body {} isn't its template's", i));
                        break;
                    }
                }
            }
            {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                made->RemoveFromWorld();
                made->RemoveReference();
            }
            return outcome;
        }

        /**
         * Creation info filled by the engine: a motion of a given mass for the placed object's body, and a body.
         */
        Step checkCinfos(Context& ctx, const PlacedBody& placed)
        {
            const auto& bodyCinfo = placed.collision->GetPhysicsSystem()->data->bodyCinfos[static_cast<std::int32_t>(placed.collision->systemBodyIdx)];
            RE::hknpMotionCinfo motion;
            motion.InitializeWithMass(&bodyCinfo, 1, 4.0f);
            ctx.note("inverse mass", std::format("{:.4f}", motion.inverseMass));
            if (!isClose(motion.inverseMass, 0.25f, 1e-4f)) {
                return Step::fail("InitializeWithMass of 4 doesn't give 1/4");
            }
            alignas(16) std::array<std::byte, sizeof(RE::hknpBody)> storage{};
            auto& body = *reinterpret_cast<RE::hknpBody*>(storage.data());
            body.Initialize(RE::hknpBodyId{ 0x1234 }, bodyCinfo);
            ctx.note("initialized", std::format("id {:X}, shape {}, material {}", body.bodyId.value, body.shape == bodyCinfo.shape, body.materialId.value));
            if (body.bodyId.value != 0x1234 || body.shape != bodyCinfo.shape || body.materialId.value != bodyCinfo.materialId.value || body.userData != bodyCinfo.userData) {
                return Step::fail("Initialize didn't take the creation info");
            }
            return Step::pass();
        }

        /**
         * The world's own solver info, made again with SetStepInfo from its step's values, has the same times.
         */
        Step checkSolverInfo(Context& ctx, const PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            const auto& world = havok.solverInfo;
            RE::hknpSolverInfo info = world;
            info.deltaTime.real = _mm_setzero_ps();
            info.invDeltaTime.real = _mm_setzero_ps();
            info.subStepDeltaTime.real = _mm_setzero_ps();
            const float deltaTime = _mm_cvtss_f32(world.deltaTime.real);
            info.SetStepInfo(havok.gravity, _mm_cvtss_f32(world.collisionTolerance.real), deltaTime, world.numSteps, world.numMicroSteps);
            ctx.note("step", std::format("dt {:.5f} in {} of {}", deltaTime, world.numSteps, world.numMicroSteps));
            if (!isClose(_mm_cvtss_f32(info.deltaTime.real), deltaTime, 1e-6f) || !isClose(_mm_cvtss_f32(info.invDeltaTime.real), _mm_cvtss_f32(world.invDeltaTime.real), 1e-2f) ||
                !isClose(_mm_cvtss_f32(info.subStepDeltaTime.real), _mm_cvtss_f32(world.subStepDeltaTime.real), 1e-6f) || info.numSteps != world.numSteps ||
                info.numMicroSteps != world.numMicroSteps) {
                return Step::fail("SetStepInfo gives other times than the world's");
            }
            return Step::pass();
        }

        /**
         * The deactivation manager's world, Havok's thread check, and DeferPhysicsCommands' flag as AreCommandsDeferred
         * reads it.
         */
        Step checkDeferred(Context& ctx, const PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            if (!havok.deactivationManager || havok.deactivationManager->world != &havok) {
                return Step::fail("the deactivation manager has another world");
            }
            // Havok reports a clash of threads as an error: count only under the game's write lock, which the others take
            auto& check = havok.threadSafetyCheck;
            std::uint32_t readers = 0;
            std::uint32_t during = 0;
            std::uint32_t writers = 0;
            {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                readers = check.state.numReaders;
                check.AcquireReadAccess();
                during = check.state.numReaders;
                check.ReleaseReadAccess();
                check.AcquireWriteAccess();
                writers = check.state.numWriters;
                check.ReleaseWriteAccess();
            }
            ctx.note("thread check",
                std::format("enabled {}, readers {} -> {} -> {}, writers {}",
                    static_cast<bool>(check.enabled),
                    readers,
                    during,
                    static_cast<std::uint32_t>(check.state.numReaders),
                    writers));
            if (check.enabled && (during != readers + 1 || check.state.numReaders != readers || writers == 0)) {
                return Step::fail("the thread check didn't count");
            }
            // Only a thread with a deferred-command slot (the physics' threads) may queue: a setter called on the main
            // thread while it is set writes outside the queues and crashes, so the flag is set and cleared alone here
            RE::hknpBSWorld::DeferPhysicsCommands(true);
            const bool deferred = RE::hknpBSWorld::AreCommandsDeferred();
            RE::hknpBSWorld::DeferPhysicsCommands(false);
            const bool after = RE::hknpBSWorld::AreCommandsDeferred();
            ctx.note("deferred", std::format("{} then {}", deferred, after));
            if (!deferred || after) {
                return Step::fail(std::format("AreCommandsDeferred says {} and {}", deferred, after));
            }
            return Step::pass();
        }

        /**
         * A body at rest wakes after MarkBodyForActivation: IsActive and the body's flag agree all the way.
         */
        Step checkActivation(Context& ctx, PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            bool flag = false;
            {
                const RE::hknpBSWorld::ReadLock lock{ havok };
                flag = (havok.GetBody(placed.id).flags & std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive)) != 0;
            }
            const bool active = placed.collision->IsActive();
            if (active != flag) {
                return Step::fail(std::format("IsActive says {}, the body's flag {}", active, flag));
            }
            if (placed.mark == 0) {
                if (active) {
                    return placed.since < FALLS_ASLEEP ? Step::next() : Step::fail("the stimpak never comes to rest");
                }
                placed.mark = placed.since;
                ctx.note("asleep after", std::to_string(placed.since));
                const RE::hknpBSWorld::WriteLock lock{ havok };
                havok.deactivationManager->MarkBodyForActivation(placed.id);
                return Step::next();
            }
            if (active) {
                return Step::pass();
            }
            return placed.since < placed.mark + 30 ? Step::next() : Step::fail("the body sleeps on after MarkBodyForActivation");
        }

        /**
         * ReleaseSystemInstance takes the body away: the collision object has no instance after it.
         */
        Step checkRelease(Context& ctx, const PlacedBody& placed)
        {
            placed.collision->ReleaseSystemInstance();
            ctx.note("instance after", std::to_string(placed.collision->HasInstance()));
            return placed.collision->HasInstance() ? Step::fail("the instance is still there") : Step::pass();
        }

        struct Clock
        {
            std::uint32_t frames = 0;
            double raw = 0.0;
            double stepped = 0.0;
            std::uint32_t maxSubsteps = 0;
            float maxAccumulated = 0.0f;
            float maxRaw = 0.0f;
        };

        /**
         * Over 120 frames the substeps the clock ran add up to the time it was given, and what it holds back stays under a
         * substep and a frame.
         */
        Step checkClock(Context& ctx)
        {
            auto& clock = ctx.state<Clock>();
            const auto count = RE::bhkWorld::GetSubstepCount();
            const float substep = RE::bhkWorld::GetSubstepDeltaTime();
            clock.raw += RE::bhkWorld::GetRawDeltaTime();
            clock.maxRaw = (std::max)(clock.maxRaw, RE::bhkWorld::GetRawDeltaTime());
            clock.stepped += static_cast<double>(count) * substep;
            clock.maxSubsteps = (std::max)(clock.maxSubsteps, count);
            clock.maxAccumulated = (std::max)(clock.maxAccumulated, RE::bhkWorld::GetAccumulatedDeltaTime());
            if (++clock.frames < 120) {
                return Step::next();
            }
            ctx.note("clock",
                std::format("raw {:.3f} s, stepped {:.3f} s, substep {:.4f}, most substeps {}, most held back {:.4f}, longest frame {:.4f}",
                    clock.raw,
                    clock.stepped,
                    substep,
                    clock.maxSubsteps,
                    clock.maxAccumulated,
                    clock.maxRaw));
            if (clock.maxSubsteps == 0 || clock.maxSubsteps > 10 || std::abs(clock.raw - clock.stepped) > 2.0 * substep) {
                return Step::fail("the substeps don't add up to the clock's time");
            }
            // read between the frame's adding its time and the step's taking it, the clock may hold a frame's time on top of
            // what is left under a substep
            return clock.maxAccumulated <= (substep + clock.maxRaw) * 1.01f ? Step::pass() : Step::fail("the clock held back more than a substep and a frame");
        }

        /**
         * Havok's allocation helpers and the growth of an array, on this thread's heap.
         */
        Step checkMemory(Context& ctx)
        {
            auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (!router || !router->heap) {
                return Step::fail("the main thread has no hkMemoryRouter");
            }
            auto* block = static_cast<std::uint8_t*>(RE::hkMemoryRouter::EasyAlloc(*router->heap, 100));
            if (!block) {
                return Step::fail("EasyAlloc gave nothing");
            }
            std::memset(block, 0xAB, 100);
            RE::hkMemoryRouter::EasyFree(*router->heap, block);
            auto* aligned = RE::hkMemoryRouter::AlignedAlloc(*router->heap, 100, 64);
            const auto address = reinterpret_cast<std::uintptr_t>(aligned);
            RE::hkMemoryRouter::AlignedFree(*router->heap, aligned);
            ctx.note("aligned", std::format("{:X}", address));
            if (!aligned || address % 64 != 0) {
                return Step::fail("AlignedAlloc's block isn't aligned to 64");
            }
            // ReserveMore grows by the size, not the capacity: the array is filled to its capacity before the second call
            RE::hkArray<std::int32_t> numbers;
            RE::hkArrayUtil::ReserveMore(*RE::hkContainerHeapAllocator::GetSingleton(), &numbers, sizeof(std::int32_t));
            const auto first = numbers.capacity();
            while (numbers.size() < numbers.capacity()) {
                numbers.push_back(static_cast<std::int32_t>(numbers.size()));
            }
            const auto filled = numbers.size();
            RE::hkArrayUtil::ReserveMore(*RE::hkContainerHeapAllocator::GetSingleton(), &numbers, sizeof(std::int32_t));
            const auto second = numbers.capacity();
            ctx.note("capacities", std::format("{}, then {} with {} in it", first, second, filled));
            const bool kept = numbers.size() == filled && (filled == 0 || numbers[filled - 1] == static_cast<std::int32_t>(filled - 1));
            const bool grew = numbers.data() && first >= 1 && second >= filled * 2 && kept;
            numbers.clear_and_deallocate();
            RE::bhkWorld::GarbageCollectHavokMemory();
            return grew ? Step::pass() : Step::fail("ReserveMore didn't grow the array");
        }

        /**
         * The engine's turns and moves of a vector against the same done by hand, and its quaternion of a rotation.
         */
        Step checkMath(Context& ctx)
        {
            const float angle = 0.5f;
            const float c = std::cos(angle);
            const float s = std::sin(angle);
            RE::hkRotationf rotation;
            rotation.col[0] = { c, s, 0.0f, 0.0f };
            rotation.col[1] = { -s, c, 0.0f, 0.0f };
            rotation.col[2] = { 0.0f, 0.0f, 1.0f, 0.0f };
            const RE::hkVector4f v{ 1.0f, 2.0f, 3.0f, 0.0f };
            const RE::hkVector4f turned{ c * v.x - s * v.y, s * v.x + c * v.y, v.z, 0.0f };
            const RE::hkVector4f back{ c * v.x + s * v.y, -s * v.x + c * v.y, v.z, 0.0f };
            RE::hkVector4f out;
            out.SetRotatedDir(rotation, v);
            if (!isClose(out, turned, 1e-5f)) {
                return Step::fail("SetRotatedDir(matrix) " + text(out));
            }
            out.SetRotatedInverseDir(rotation, v);
            if (!isClose(out, back, 1e-5f)) {
                return Step::fail("SetRotatedInverseDir(matrix) " + text(out));
            }
            RE::hkQuaternionf quaternion;
            quaternion.Set(rotation);
            ctx.note("quaternion", text(quaternion.vec));
            if (!isClose(quaternion.vec.z * quaternion.vec.z + quaternion.vec.w * quaternion.vec.w, 1.0f, 1e-5f) ||
                !isClose(std::abs(quaternion.vec.z), std::sin(angle / 2), 1e-5f)) {
                return Step::fail("Set(rotation) isn't the turn about z");
            }
            out.SetRotatedDir(quaternion, v);
            if (!isClose(out, turned, 1e-5f)) {
                return Step::fail("SetRotatedDir(quaternion) " + text(out));
            }
            out.SetRotatedInverseDir(quaternion, v);
            if (!isClose(out, back, 1e-5f)) {
                return Step::fail("SetRotatedInverseDir(quaternion) " + text(out));
            }
            RE::hkTransformf transform;
            for (std::size_t i = 0; i < 3; ++i) {
                transform.rotation.entry[i] = { rotation.col[i].x, rotation.col[i].y, rotation.col[i].z, 0.0f };
            }
            transform.translation = { 10.0f, 20.0f, 30.0f, 0.0f };
            const RE::hkVector4f moved{ turned.x + 10.0f, turned.y + 20.0f, turned.z + 30.0f, 0.0f };
            out.SetTransformedPos(transform, v);
            RE::hkVector4f round;
            round.SetTransformedInversePos(transform, out);
            if (!isClose(out, moved, 1e-4f) || !isClose(round, v, 1e-4f)) {
                return Step::fail(std::format("SetTransformedPos {} and back {}", text(out), text(round)));
            }
            RE::hkQsTransformf qs;
            qs.translation = { 10.0f, 20.0f, 30.0f, 0.0f };
            qs.rotation = quaternion;
            qs.scale = { 2.0f, 2.0f, 2.0f, 0.0f };
            const RE::hkVector4f scaled{ 2.0f * turned.x + 10.0f, 2.0f * turned.y + 20.0f, 2.0f * turned.z + 30.0f, 0.0f };
            out.SetTransformedPos(qs, v);
            round.SetTransformedInversePos(qs, out);
            if (!isClose(out, scaled, 1e-4f) || !isClose(round, v, 1e-4f)) {
                return Step::fail(std::format("SetTransformedPos(qs) {} and back {}", text(out), text(round)));
            }
            RE::hkSimdFloat32 epsilon{ _mm_set1_ps(1e-3f) };
            auto close = rotation;
            close.col[0].x += 5e-4f;
            auto distant = rotation;
            distant.col[1].y += 0.1f;
            if (!rotation.IsApproximatelyEqual(close, epsilon) || rotation.IsApproximatelyEqual(distant, epsilon)) {
                return Step::fail("IsApproximatelyEqual misjudges");
            }
            auto skewed = rotation;
            skewed.col[0].x *= 1.05f;
            skewed.col[1].x += 0.03f;
            skewed.Renormalize();
            const auto& a = skewed.col[0];
            const auto& b = skewed.col[1];
            const float lengthA = std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
            const float dot = a.x * b.x + a.y * b.y + a.z * b.z;
            ctx.note("renormalized", std::format("|col0| {:.5f}, col0.col1 {:.5f}", lengthA, dot));
            return isClose(lengthA, 1.0f, 1e-4f) && isClose(dot, 0.0f, 1e-4f) ? Step::pass() : Step::fail("Renormalize left it skewed");
        }
    }

    // A stimpak's collision object asked every way it has, against its body, motion, world and system data
    REBENCH_PROBE("S25", "collision-getters", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description =
                "a placed stimpak's collision object reads its world, mass, velocities, box, flags, material and its system's templates as the body, motion and data have them",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkGetters(ctx, placed);
            });
        });

    // Impulses on a stimpak through hknpBSWorld's own functions and the collision object
    REBENCH_PROBE("S25", "impulses", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "the world's linear and point impulses add impulse over mass to a stimpak's velocity, and the angular ones, the collision object's too, turn it",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkImpulses(ctx, placed);
            });
        });

    // The scene-graph writer, ResetSim and ForceNoSync on a stimpak
    REBENCH_PROBE("S25", "scene-graph", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "SetSceneGraphTransformAndNotify moves a stimpak's node (game units), ResetSim sets kResetPos and the moved body comes back to the node, and "
                           "ForceNoSync sets the flags it should",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkSceneGraph(ctx, placed);
            });
        });

    // New collision objects of a stimpak's physics system
    REBENCH_PROBE("S25", "new-collision-objects", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description =
                "bhkNPCollisionObject, its unlinked kind and a proxy made by their constructors have their class by RTTI, the system or target they were given and its references",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkNewObjects(ctx, placed);
            });
        });

    // A second hknpPhysicsSystem of a stimpak's data
    REBENCH_PROBE("S25", "system-create", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpPhysicsSystem::Create of a stimpak's data makes a body per template, with its shape, in the world, then goes again",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkSystemCreate(ctx, placed);
            });
        });

    // hknpMotionCinfo and hknpBody filled from a stimpak's template
    REBENCH_PROBE("S25", "cinfos", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "InitializeWithMass gives a motion the inverse of its mass, and hknpBody::Initialize takes a template's shape, material and user data",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkCinfos(ctx, placed);
            });
        });

    // hknpSolverInfo::SetStepInfo against the world's own
    REBENCH_PROBE("S25", "solver-info", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "a copy of the world's solver info made again by SetStepInfo from the world's step has the world's times",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkSolverInfo(ctx, placed);
            });
        });

    // DeferPhysicsCommands, the thread check and the deactivation manager's world
    REBENCH_PROBE("S25", "deferred-commands", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "DeferPhysicsCommands sets and clears the flag AreCommandsDeferred reads; the thread check counts; the deactivation manager's world is the world",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkDeferred(ctx, placed);
            });
        });

    // A resting stimpak woken by the deactivation manager
    REBENCH_PROBE("S25", "mark-activation", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2500,
            .description = "a placed stimpak comes to rest, and MarkBodyForActivation wakes it, as IsActive and the body's own flag say",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkActivation(ctx, placed);
            });
        });

    // ReleaseSystemInstance on a stimpak
    REBENCH_PROBE("S25", "release-instance", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "ReleaseSystemInstance leaves a stimpak's collision object without an instance",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkRelease(ctx, placed);
            });
        });

    // The physics clock's substeps
    REBENCH_PROBE("S25", "substeps", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "over 120 frames the substep count times the substep adds up to the clock's time, and the accumulated time stays under a substep and a frame",
        },
        [](Context& ctx) -> Step {
            return checkClock(ctx);
        });

    // Havok's memory helpers
    REBENCH_PROBE("S25", "havok-memory", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "EasyAlloc and AlignedAlloc give blocks of the heap of this thread (aligned as asked), and ReserveMore grows an array twice",
        },
        [](Context& ctx) -> Step {
            return checkMemory(ctx);
        });

    // Havok's math
    REBENCH_PROBE("S25", "havok-math", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "the engine's turns, moves and quaternion of a turn about z match the same done by hand, and Renormalize and IsApproximatelyEqual do what they say",
        },
        [](Context& ctx) -> Step {
            return checkMath(ctx);
        });
}
