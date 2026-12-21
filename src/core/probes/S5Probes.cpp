// Slice S5: Havok's bodies, the world and the collision objects. The probes place a stimpak of their own and delete it again.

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

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        bool isClose(const float left, const float right, const float tolerance)
        {
            return std::abs(left - right) <= tolerance;
        }

        float lengthOf(const RE::hkVector4f& v)
        {
            return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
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
                ++placed.since;
                return "";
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

        /**
         * The ways from the collision object to its body and back all name the same one, and the one in the world's array.
         */
        Step checkLookups(Context& ctx, const PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            auto* collision = placed.collision;
            ctx.note("body", std::format("{} of {}", placed.id.value, havok.bodyManager.bodies.size()));
            ctx.note("classes", std::format("{}, {}, {}", className(&havok), className(collision), className(collision->GetPhysicsSystem())));
            if (className(&havok) != "hknpBSWorld" || className(collision) != "bhkNPCollisionObject" || className(collision->GetPhysicsSystem()) != "bhkPhysicsSystem") {
                return Step::fail("an object is of another class");
            }
            if (placed.world->worldNP.get() != &havok || collision->AccessWorld() != &havok) {
                return Step::fail("the collision object is in another world");
            }
            RE::hkVector4f velocity;
            bool gotVelocity = false;
            {
                // the functions named Access count as writers for Havok's own check of the threads
                const RE::hknpBSWorld::WriteLock lock{ havok };
                if (placed.id.value >= static_cast<std::uint32_t>(havok.bodyManager.bodies.size())) {
                    return Step::fail("the body ID is past the world's bodies");
                }
                const auto* body = &havok.bodyManager.bodies[static_cast<std::int32_t>(placed.id.value)];
                if (body != collision->GetBody() || body != collision->AccessBody() || body->bodyId.value != placed.id.value) {
                    return Step::fail("GetBody isn't the world's body of that ID");
                }
                ctx.note("shape", className(body->shape));
                if (!className(body->shape).starts_with("hknp") || body->shape != collision->GetShape()) {
                    return Step::fail("the body's shape isn't the collision object's");
                }
                if (body->collisionFilterInfo != collision->GetCollisionFilterInfo()) {
                    return Step::fail(std::format("filter word {:08X}, the body has {:08X}", collision->GetCollisionFilterInfo(), body->collisionFilterInfo));
                }
                if (havok.AccessMotion({ body->motionIndex }) != &havok.motionManager.motions[static_cast<std::int32_t>(body->motionIndex)]) {
                    return Step::fail("AccessMotion isn't the world's motion of that index");
                }
                gotVelocity = collision->GetLinearVelocity(velocity);
                if (!gotVelocity || velocity != havok.GetBodyMotion(placed.id)->linearVelocity) {
                    return Step::fail("GetLinearVelocity isn't the motion's");
                }
            }
            auto id = placed.id;
            if (RE::bhkNPCollisionObject::Getbhk(placed.world, id) != collision || RE::bhkNPCollisionObject::Getbhk(&havok, id) != collision) {
                return Step::fail("Getbhk gives another collision object");
            }
            if (RE::bhkUtilFunctions::GetAVObjectFromBodyID(&havok, id) != collision->sceneObject || !collision->sceneObject) {
                return Step::fail("GetAVObjectFromBodyID gives another node");
            }
            if (RE::TESHavokUtilities::FindBodyIdRef(havok, id) != placed.reference.get()) {
                return Step::fail("FindBodyIdRef gives another reference");
            }
            bool traversed = false;
            RE::BSVisit::TraverseScenegraphCollision(placed.root, [&](RE::bhkNPCollisionObject* object) {
                traversed = object == collision;
                return RE::BSVisit::BSVisitControl::kStop;
            });
            return traversed ? Step::pass() : Step::fail("TraverseScenegraphCollision starts with another collision object");
        }

        /**
         * The body's and its motion's own fields agree with each other, with the reference and with the node.
         */
        Step checkLayout(Context& ctx, const PlacedBody& placed)
        {
            auto& havok = *placed.havok;
            const auto origin = RE::HK_TO_NI<RE::NiPoint3>(placed.world->origin);
            const RE::hknpBSWorld::ReadLock lock{ havok };
            const auto& body = *placed.collision->GetBody();
            const auto& motion = *havok.GetBodyMotion(placed.id);
            const RE::hkVector4f position{ body.translation[0], body.translation[1], body.translation[2] };
            const auto inGame = RE::HK_TO_NI<RE::NiPoint3>(position);
            const auto& node = placed.collision->sceneObject->world.translate;
            const auto& reference = placed.reference->data.location;
            ctx.note("origin", std::format("{:.1f} {:.1f} {:.1f}", origin.x, origin.y, origin.z));
            ctx.note("body, node, reference",
                std::format("{:.1f} {:.1f} {:.1f}, {:.1f} {:.1f} {:.1f}, {:.1f} {:.1f} {:.1f}",
                    inGame.x,
                    inGame.y,
                    inGame.z,
                    node.x,
                    node.y,
                    node.z,
                    reference.x,
                    reference.y,
                    reference.z));
            ctx.note("flags", std::format("{:08X}", body.flags));

            if (inGame.GetDistance(node) > MAX_OFF || inGame.GetDistance(reference) > MAX_OFF) {
                return Step::fail("the body isn't where the object is");
            }
            const auto& q = motion.orientation;
            ctx.note("rotation", text(q));
            if (!isClose(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w, 1.0f, 0.01f)) {
                return Step::fail("the motion's rotation is no unit quaternion");
            }
            for (const auto* column : { body.transformCol0, body.transformCol1, body.transformCol2 }) {
                if (!isClose(column[0] * column[0] + column[1] * column[1] + column[2] * column[2], 1.0f, 0.01f)) {
                    return Step::fail("the body's axes are no unit vectors");
                }
            }
            if (!RE::IsBodyDynamic(body) || RE::IsBodyStatic(body) || RE::IsBodyKeyframed(body)) {
                return Step::fail("the body doesn't read as dynamic");
            }
            // an object may have motion properties of its own, past the presets: the library's array is at 0x28
            const auto* library = havok.motionPropertiesLibrary;
            if (className(library) != "hknpMotionPropertiesLibrary") {
                return Step::fail("the world's motion properties are a " + className(library));
            }
            const auto& properties = *reinterpret_cast<const RE::hkArray<std::byte>*>(reinterpret_cast<std::uintptr_t>(library) + 0x28);
            ctx.note("motion properties", std::format("{} of {}", motion.motionPropertiesId, properties.size()));
            using Preset = RE::hknpMotionPropertiesId::Preset;
            const auto preset = static_cast<Preset>(motion.motionPropertiesId);
            if (motion.motionPropertiesId >= properties.size() || preset == Preset::STATIC || preset == Preset::KEYFRAMED || preset == Preset::FROZEN) {
                return Step::fail("the motion properties aren't a moving body's");
            }

            RE::hkAabb box;
            havok.GetBodyAabb(placed.id, &box);
            ctx.note("box", std::format("{} to {}", text(box.min), text(box.max)));
            // the box by the body's own 16-bit one and the world's grid, as the engine works it out
            const auto& grid = havok.intSpaceUtil;
            for (std::size_t axis = 0; axis < 3; ++axis) {
                const float low = static_cast<float>(body.aabb.min[axis]) * grid.bitScaleInv[axis] - grid.bitOffsetLow[axis];
                const float high = static_cast<float>(body.aabb.max[axis]) * grid.bitScaleInv[axis] - grid.bitOffsetLow[axis];
                if (!isClose(low, box.min[axis], 0.01f) || !isClose(high, box.max[axis], 0.01f)) {
                    return Step::fail("the 16-bit box and the world's grid don't give GetBodyAabb's");
                }
                if (motion.position[axis] < box.min[axis] || motion.position[axis] > box.max[axis]) {
                    return Step::fail("the box doesn't hold the center of mass");
                }
            }
            const float radius = body.radiusOfComCenteredBoundingSphere.ToFloat();
            ctx.note("radius", std::format("{:.4f}", radius));
            const RE::hkVector4f size = box.max - box.min;
            const float longest = (std::max)({ size[0], size[1], size[2] });
            if (!(radius > 0.0f && radius * 2.0f <= longest * 4.0f + 0.1f)) {
                return Step::fail("the bounding sphere has no radius that fits the box");
            }
            return Step::pass();
        }

        /**
         * What the velocity probe has done so far.
         */
        struct Thrown : PlacedBody
        {
            float heightBefore = 0.0f;
        };

        /**
         * Sets the body's velocity in each way there is, reads it back at once, and sees the body rise.
         */
        Step throwBody(Context& ctx, Thrown& placed)
        {
            constexpr std::uint32_t SETTLED = 30;
            constexpr std::uint32_t RISEN = 12;
            auto& havok = *placed.havok;
            if (placed.since < SETTLED) {
                return Step::next();
            }
            if (placed.since == SETTLED) {
                const RE::hkVector4f up{ 0.25f, 0.0f, 3.0f };
                const RE::hkVector4f spin{ 0.0f, 0.0f, 1.0f };
                const RE::hkVector4f slower{ 0.0f, 0.0f, 2.5f };
                {
                    const RE::hknpBSWorld::WriteLock lock{ havok };
                    const auto* motion = havok.GetBodyMotion(placed.id);
                    placed.heightBefore = motion->position.z;
                    havok.ActivateBody(placed.id);
                    havok.SetBodyVelocity(placed.id, up, spin);
                    ctx.note("set together", std::format("{}, {}", text(motion->linearVelocity), text(motion->angularVelocity)));
                    if (!isClose(motion->linearVelocity.x, up.x, 0.01f) || !isClose(motion->linearVelocity.z, up.z, 0.01f) ||
                        !isClose(lengthOf(motion->angularVelocity), 1.0f, 0.1f)) {
                        return Step::fail("SetBodyVelocity doesn't read back");
                    }
                    havok.SetBodyAngularVelocity(placed.id, {});
                    if (!isClose(lengthOf(motion->angularVelocity), 0.0f, 0.01f)) {
                        return Step::fail("SetBodyAngularVelocity doesn't read back");
                    }
                    havok.SetBodyLinearVelocity(placed.id, slower);
                    if (!isClose(motion->linearVelocity.x, 0.0f, 0.01f) || !isClose(motion->linearVelocity.z, slower.z, 0.01f)) {
                        return Step::fail("SetBodyLinearVelocity doesn't read back");
                    }
                }
                // these take the world's lock themselves
                RE::bhkUtilFunctions::AddVelocity(placed.root, { 0.0f, 0.0f, 0.5f * RE::HK_TO_BS_SCALE }, false);
                RE::hkVector4f now;
                if (!placed.collision->GetLinearVelocity(now) || !isClose(now.z, 3.0f, 0.05f)) {
                    return Step::fail(std::format("after AddVelocity it is {}", text(now)));
                }
                return Step::next();
            }
            if (placed.since < SETTLED + RISEN) {
                return Step::next();
            }
            const bool active = RE::bhkWorld::IsActive(placed.root, true, true);
            float height = 0.0f;
            {
                const RE::hknpBSWorld::ReadLock lock{ havok };
                height = havok.GetBodyMotion(placed.id)->position.z;
            }
            ctx.note("rise", std::format("{:.3f} in {} frames", height - placed.heightBefore, RISEN));
            if (!active) {
                return Step::fail("IsActive says that the flying body sleeps");
            }
            return height > placed.heightBefore + 0.03f ? Step::pass() : Step::fail("the body didn't rise");
        }

        constexpr float STEP = 0.1f;
        constexpr std::uint32_t QUALITY_OFFSET = 0x72;

        /**
         * hknpWorld's and hknpBSWorld's setters, each read back from the body or its motion. Gives what is wrong, nothing
         * when all is right. The body ends where it was, turned upright, with its own filter, quality and mass.
         */
        std::string setInWorld(Context& ctx, RE::hknpBSWorld& havok, const RE::hknpBodyId id, const RE::hknpBody& body)
        {
            RE::hknpWorld& base = havok;
            const RE::hknpBSWorld::WriteLock lock{ havok };
            const auto& motion = *havok.GetBodyMotion(id);

            const RE::hkVector4f raised{ body.translation[0], body.translation[1], body.translation[2] + STEP };
            havok.SetBodyPosition(id, raised);
            if (!isClose(body.translation[0], raised.x, 0.001f) || !isClose(body.translation[2], raised.z, 0.001f)) {
                return "SetBodyPosition doesn't read back";
            }
            RE::hkTransformf upright;
            upright.SetIdentity();
            upright.translation = { raised.x + STEP, raised.y, raised.z, 0.0f };
            havok.SetBodyTransform(id, upright);
            if (!isClose(body.translation[0], raised.x + STEP, 0.001f) || !isClose(body.transformCol0[0], 1.0f, 0.001f) || !isClose(body.transformCol1[1], 1.0f, 0.001f)) {
                return "SetBodyTransform doesn't read back";
            }

            const auto filter = body.collisionFilterInfo;
            RE::CFilter changed{ filter };
            changed.SetNoCollision(!changed.QNoCollision());
            havok.SetBodyCollisionFilterInfo(id, changed.filter);
            const bool isChanged = body.collisionFilterInfo == changed.filter;
            base.SetBodyCollisionFilterInfo(id, filter, 0);
            if (!isChanged || body.collisionFilterInfo != filter) {
                return "SetBodyCollisionFilterInfo doesn't read back";
            }

            const auto quality = [&] {
                return reinterpret_cast<const std::uint8_t*>(&body)[QUALITY_OFFSET];
            };
            const auto ownQuality = quality();
            const auto otherQuality = static_cast<std::uint8_t>(ownQuality == 1 ? 2 : 1);
            havok.SetBodyQuality(id, otherQuality);
            const bool isOther = quality() == otherQuality;
            havok.SetBodyQuality(id, ownQuality);
            ctx.note("quality", std::to_string(ownQuality));
            if (!isOther || quality() != ownQuality) {
                return "SetBodyQuality doesn't read back";
            }

            // 0 has the distance worked out from the velocity, and leaves the body's own number as it was
            const float lookAhead = body.translation[3];
            havok.SetBodyCollisionLookAheadDistance(id, 0.5f, motion.linearVelocity);
            const float half = body.translation[3];
            havok.SetBodyCollisionLookAheadDistance(id, 0.25f, motion.linearVelocity);
            const float quarter = body.translation[3];
            havok.SetBodyCollisionLookAheadDistance(id, 0.0f, motion.linearVelocity);
            ctx.note("look-ahead distance", std::format("{}, {}, {}, {} after 0", lookAhead, half, quarter, body.translation[3]));
            if (!isClose(half, 0.5f, 0.001f) || !isClose(quarter, 0.25f, 0.001f)) {
                return "SetBodyCollisionLookAheadDistance doesn't read back";
            }

            // the last of the four packed numbers is the inverse mass
            const auto ownMass = motion.packedInverseInertia[3];
            havok.SetBodyMass(id, 0.0f);
            if (!RE::IsBodyKeyframed(body) || RE::IsBodyDynamic(body)) {
                return "an infinite mass doesn't make the body keyframed";
            }
            havok.SetBodyMass(id, 50.0f);
            const auto heavy = havok.GetBodyMotion(id)->packedInverseInertia[3];
            if (!RE::IsBodyDynamic(body) || heavy == ownMass) {
                return "a mass of 50 doesn't make the body dynamic again";
            }
            // the mass is the shapes' by the motion's factor; a stimpak's own motion properties say never to work it out again,
            // so it has the stock ones of a moving body meanwhile
            auto& factor = havok.AccessMotion({ body.motionIndex })->position.w;
            const float ownFactor = factor;
            const RE::hknpMotionPropertiesId_Handle ownProperties{ havok.GetBodyMotion(id)->motionPropertiesId };
            havok.SetBodyMotionProperties(id, { static_cast<std::uint16_t>(RE::hknpMotionPropertiesId::Preset::DYNAMIC) });
            factor = ownFactor * 4.0f;
            havok.RebuildMotionMassProperties({ body.motionIndex }, 0);
            const auto heavier = havok.GetBodyMotion(id)->packedInverseInertia[3];
            factor = ownFactor;
            havok.RebuildMotionMassProperties({ body.motionIndex }, 0);
            const auto rebuilt = havok.GetBodyMotion(id)->packedInverseInertia[3];
            havok.SetBodyMotionProperties(id, ownProperties);
            ctx.note("packed inverse mass", std::format("{}, {} with 50, {} with 4 times the factor, {} rebuilt", ownMass, heavy, heavier, rebuilt));
            if (heavier >= heavy || std::abs(rebuilt - heavy) > 1) {
                return "RebuildMotionMassProperties doesn't follow the motion's mass factor";
            }

            const RE::hkVector4f target{ body.translation[0], body.translation[1], body.translation[2] + STEP };
            const RE::hkQuaternionf noTurn{ { 0.0f, 0.0f, 0.0f, 1.0f } };
            havok.ApplyHardKeyFrame(id, target, noTurn, STEP);
            const auto& velocity = havok.GetBodyMotion(id)->linearVelocity;
            ctx.note("velocity for 0.1 in 0.1 s", text(velocity));
            return isClose(velocity.z, 1.0f, 0.05f) && isClose(velocity.x, 0.0f, 0.05f) ? "" : "ApplyHardKeyFrame gives another velocity";
        }

        /**
         * The functions of the collision object and the scene graph, which take the world's lock themselves.
         */
        std::string setOnObject(const PlacedBody& placed)
        {
            auto* collision = placed.collision;
            const auto& motion = *placed.havok->GetBodyMotion(placed.id);
            RE::hkTransformf pose;
            pose.SetIdentity();
            {
                const RE::hknpBSWorld::ReadLock lock{ *placed.havok };
                const auto* at = collision->GetBody()->translation;
                pose.translation = { at[0], at[1], at[2] + STEP * 2.0f, 0.0f };
            }
            if (!collision->ApplyHardKeyframe(pose, STEP) || !isClose(motion.linearVelocity.z, 2.0f, 0.1f)) {
                return std::format("ApplyHardKeyframe of 0.2 in 0.1 s gives {}", text(motion.linearVelocity));
            }
            RE::bhkUtilFunctions::AddAngularVelocity(placed.root, { 0.0f, 0.0f, 0.5f * RE::HK_TO_BS_SCALE }, true);
            if (!isClose(lengthOf(motion.angularVelocity), 0.5f, 0.05f)) {
                return std::format("AddAngularVelocity of 0.5 gives {}", text(motion.angularVelocity));
            }

            const RE::CFilter filter{ collision->GetCollisionFilterInfo() };
            const auto group = filter.GetSystemGroup() == 0x1234 ? 0x1235u : 0x1234u;
            RE::bhkWorld::SetCollisionGroup(placed.root, group, true, true);
            const auto groupSet = RE::CFilter{ collision->GetCollisionFilterInfo() }.GetSystemGroup();
            RE::bhkWorld::SetCollisionGroup(placed.root, filter.GetSystemGroup(), true, true);
            if (groupSet != group || collision->GetCollisionFilterInfo() != filter.filter) {
                return std::format("SetCollisionGroup of {:X} gives {:X}", group, groupSet);
            }

            constexpr auto LIMB = std::to_underlying(RE::bhkNPCollisionObjectBase::Flag::kDismemberedLimb);
            RE::bhkWorld::SetDismemberedLimb(placed.root, true, true);
            const bool isLimb = (collision->flags.flags & LIMB) != 0;
            RE::bhkWorld::SetDismemberedLimb(placed.root, false, true);
            if (!isLimb || (collision->flags.flags & LIMB) != 0) {
                return "SetDismemberedLimb doesn't set and clear the flag";
            }
            if (collision->IsBodyConstrainedChild()) {
                return "a stimpak is constrained to another body";
            }

            // a dynamic body hurts a character by its mass, which is 50 here
            const bool heavyHurts = RE::bhkCharacterController::IsHurtfulBody(*collision->GetBody(), motion);
            {
                const RE::hknpBSWorld::WriteLock lock{ *placed.havok };
                placed.havok->SetBodyMass(placed.id, 0.5f);
            }
            const bool lightHurts = RE::bhkCharacterController::IsHurtfulBody(*collision->GetBody(), motion);
            return heavyHurts && !lightHurts ? "" : std::format("IsHurtfulBody is {} with a mass of 50 and {} with 0.5", heavyHurts, lightHurts);
        }

        /**
         * All the setters on a body that has settled; SetBodyStatic last, since the body is deleted afterwards.
         */
        Step useSetters(Context& ctx, const PlacedBody& placed)
        {
            if (placed.since < 30) {
                return Step::next();
            }
            const auto& body = *placed.collision->GetBody();
            if (auto wrong = setInWorld(ctx, *placed.havok, placed.id, body); !wrong.empty()) {
                return Step::fail(wrong);
            }
            if (auto wrong = setOnObject(placed); !wrong.empty()) {
                return Step::fail(wrong);
            }
            const float light = RE::TESHavokUtilities::GetDamageForImpact(1.0f, 10.0f);
            const float heavy = RE::TESHavokUtilities::GetDamageForImpact(500.0f, 2000.0f);
            ctx.note("damage", std::format("{}, {}", light, heavy));
            if (!(light >= 0.0f && heavy > light)) {
                return Step::fail("a heavy fast object does no more damage than a light slow one");
            }
            const RE::hknpBSWorld::WriteLock lock{ *placed.havok };
            placed.havok->SetBodyStatic(placed.id);
            return RE::IsBodyStatic(body) && body.motionIndex == 0 ? Step::pass() : Step::fail("SetBodyStatic leaves the body its motion");
        }
    }

    // The ways to a body: by the collision object, by the world's array, by the reference and by the node
    REBENCH_PROBE("S5", "body-lookup", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "a placed stimpak's body ID, body, motion, shape and filter are the world's own, and Getbhk, GetAVObjectFromBodyID and FindBodyIdRef lead back to it",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return checkLookups(ctx, placed);
            });
        });

    // The layouts of hknpBody, hknpMotion and hkIntSpaceUtil, by what a resting object must have
    REBENCH_PROBE("S5", "body-layout", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 500,
            .description = "a placed stimpak's body is where the reference is, turned by a unit quaternion, in a box that holds it, and reads as dynamic",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                // until it lies still, the reference is a few frames behind
                return placed.since < 120 ? Step::next() : checkLayout(ctx, placed);
            });
        });

    // hknpBSWorld's velocity setters, and bhkWorld's and bhkUtilFunctions' functions for a whole object
    REBENCH_PROBE("S5", "body-velocity", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "a velocity set on a placed stimpak reads back from its motion in each way there is, and the stimpak rises",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<Thrown>();
            return withBody(ctx, placed, [&] {
                return throwBody(ctx, placed);
            });
        });

    // The setters of a body's position, filter, quality, mass and kind, and the functions for the object that has it
    REBENCH_PROBE("S5", "body-setters", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "what is set on a placed stimpak's body reads back from the body, its motion or its collision object; a keyframe's velocity is the way over the time",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&] {
                return useSetters(ctx, placed);
            });
        });

    // A body that fell asleep by itself is woken up through bhkWorld's functions for a scene graph
    REBENCH_PROBE("S5", "body-activation", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2500,
            .description = "a placed stimpak comes to rest, and bhkWorld::Activate wakes it up, as IsActive and the body's own flag say",
        },
        [](Context& ctx) -> Step {
            struct Sleeper : PlacedBody
            {
                std::uint32_t asleepAt = 0;
            };
            auto& placed = ctx.state<Sleeper>();
            return withBody(ctx, placed, [&]() -> Step {
                constexpr std::uint32_t FALLS_ASLEEP = 2000;
                // a body just placed is asleep too, until it starts to fall
                if (placed.since < 120) {
                    return Step::next();
                }
                const bool active = RE::bhkWorld::IsActive(placed.root, true, true);
                bool flag = false;
                {
                    const RE::hknpBSWorld::ReadLock lock{ *placed.havok };
                    flag = (placed.collision->GetBody()->flags & std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive)) != 0;
                }
                if (active != flag) {
                    return Step::fail(std::format("IsActive says {}, the body's flag {}", active, flag));
                }
                if (placed.asleepAt == 0) {
                    if (active) {
                        return placed.since < FALLS_ASLEEP ? Step::next() : Step::fail("the stimpak never comes to rest");
                    }
                    placed.asleepAt = placed.since;
                    ctx.note("asleep after", std::format("{} frames", placed.since));
                    return RE::bhkWorld::Activate(placed.root, true, true, true) ? Step::next() : Step::fail("Activate did nothing");
                }
                if (active) {
                    ctx.note("awake after", std::format("{} frames", placed.since - placed.asleepAt));
                    return Step::pass();
                }
                return placed.since < placed.asleepAt + 30 ? Step::next() : Step::fail("the body sleeps on after Activate");
            });
        });

    // The members of the world itself, down to the last ones
    REBENCH_PROBE("S5", "world-layout", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 130,
            .description = "bhkWorld's and hknpBSWorld's members read right: the managers by RTTI, the gravity, the counts of bodies and motions, the solver's times",
        },
        [](Context& ctx) -> Step {
            auto* world = playerWorld();
            auto* havok = RE::hknpBSWorld::FromBhkWorld(world);
            if (!havok) {
                return Step::fail("the cell has no Havok world");
            }
            ctx.note("classes", std::format("{}, {}", className(world), className(havok)));
            if (className(havok) != "hknpBSWorld" || className(&world->charProxyManager) != "bhkCharProxyManager" ||
                className(&world->charRigidBodyManager) != "bhkCharRigidBodyManager") {
                return Step::fail("the managers aren't where they are declared");
            }
            const auto* process = RE::PlayerCharacter::GetSingleton()->currentProcess;
            const auto* controller = process && process->middleHigh ? process->middleHigh->charController.get() : nullptr;
            // the managers' pointers are to a class that has the controller as a base, some bytes in
            const auto isPlayers = [&](const void* object) {
                return reinterpret_cast<std::uintptr_t>(controller) - reinterpret_cast<std::uintptr_t>(object) <= 0x40;
            };
            const bool listed =
                std::ranges::any_of(world->charProxyManager.proxyControllersA, isPlayers) || std::ranges::any_of(world->charRigidBodyManager.rigidBodyControllersA, isPlayers);
            ctx.note("characters",
                std::format("{} proxies, {} rigid bodies, the player {} at frame {}",
                    world->charProxyManager.proxyControllersA.size(),
                    world->charRigidBodyManager.rigidBodyControllersA.size(),
                    listed ? "among them" : "not",
                    ctx.step()));
            // after a hitch (a save just before) the managers were seen empty for a moment: give them some frames
            if (!controller || !listed) {
                return ctx.step() < 120 ? Step::next() : Step::fail("neither manager has the player's controller");
            }

            const auto& gravity = world->GetGravity();
            ctx.note("gravity", text(gravity));
            if (&gravity != &havok->gravity || !isClose(gravity.x, 0.0f, 0.01f) || !isClose(gravity.y, 0.0f, 0.01f) || !(gravity.z < -1.0f && gravity.z > -40.0f)) {
                return Step::fail("the gravity isn't the world's, or doesn't point down");
            }

            const RE::hknpBSWorld::ReadLock lock{ *havok };
            const auto& bodies = havok->bodyManager;
            const auto& motions = havok->motionManager;
            ctx.note("bodies", std::format("{} of {}, the last {}", bodies.numAllocatedBodies, bodies.bodies.size(), bodies.peakBodyIndex));
            ctx.note("motions", std::format("{} of {}, the last {}", motions.numAllocatedMotions, motions.motions.size(), motions.peakMotionIndex));
            if (bodies.world != havok || bodies.motionManager != &motions || motions.bodyManager != &bodies) {
                return Step::fail("the managers don't point at each other");
            }
            std::uint32_t used = 0;
            std::uint32_t wrongId = 0;
            for (std::uint32_t i = 0; i <= bodies.peakBodyIndex && i < static_cast<std::uint32_t>(bodies.bodies.size()); ++i) {
                const auto& body = bodies.bodies[static_cast<std::int32_t>(i)];
                if ((body.flags & 3) != 0) {
                    ++used;
                    wrongId += body.bodyId.value != i ? 1 : 0;
                }
            }
            ctx.note("bodies in use", std::to_string(used));
            if (used == 0 || used > bodies.numAllocatedBodies || wrongId > 0) {
                return Step::fail(std::format("{} bodies in use, {} with another ID than their place", used, wrongId));
            }

            ctx.note("stage, type", std::format("{:X}, {}", std::to_underlying(havok->simulationStage.get()), std::to_underlying(havok->simulationType.get())));
            ctx.note("solver", std::format("step {:.5f}, {} steps", havok->solverInfo.deltaTime.real.m128_f32[0], havok->solverInfo.numSteps));
            if (!std::has_single_bit(std::to_underlying(havok->simulationStage.get())) || havok->solverInfo.numSteps < 1 || havok->solverInfo.numSteps > 64) {
                return Step::fail("the stage or the solver's steps don't read right");
            }
            if (havok->threadSafetyCheck.state.numReaders > 16 || *reinterpret_cast<const std::uint8_t*>(&havok->threadSafetyCheck.enabled) > 1) {
                return Step::fail("the thread check doesn't read right");
            }
            return Step::pass();
        });

    // The physics clock against the bench's own
    REBENCH_PROBE("S5", "physics-clock", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 100,
            .description = "bhkWorld's raw frame time adds up to the time that passes, and the time left after the steps stays below it",
        },
        [](Context& ctx) -> Step {
            // the clock starts two frames in: the raw delta read on the first frames can still be the one of a frame before
            // the probe, which after a hitch (a save just before) is a second or more
            constexpr std::uint32_t START = 2;
            struct Clock
            {
                std::chrono::steady_clock::time_point start;
                float sum = 0.0f;
                float longestRest = 0.0f;
                float longestDelta = 0.0f;
                float skipped = 0.0f;
            };
            auto& clock = ctx.state<Clock>();
            if (ctx.step() <= START) {
                clock.skipped = (std::max)(clock.skipped, RE::bhkWorld::GetRawDeltaTime());
                clock.start = std::chrono::steady_clock::now();
                return Step::next();
            }
            const float delta = RE::bhkWorld::GetRawDeltaTime();
            clock.sum += delta;
            clock.longestDelta = (std::max)(clock.longestDelta, delta);
            clock.longestRest = (std::max)(clock.longestRest, RE::bhkWorld::GetRemainderDeltaTime());
            if (ctx.step() < START + 60) {
                return Step::next();
            }
            const float passed = std::chrono::duration<float>(std::chrono::steady_clock::now() - clock.start).count();
            const float substep = RE::bhkWorld::GetSubstepDeltaTime();
            ctx.note("seconds", std::format("{:.3f} passed, {:.3f} by the physics", passed, clock.sum));
            ctx.note("longest delta", std::format("{:.3f}, {:.3f} in the frames before the clock", clock.longestDelta, clock.skipped));
            ctx.note("substep, longest rest", std::format("{:.5f}, {:.5f}", substep, clock.longestRest));
            if (!(clock.sum > passed * 0.5f && clock.sum < passed * 1.5f)) {
                return Step::fail("the physics has another time (paused, or a time scale?)");
            }
            return substep > 0.0f && substep < 0.1f && clock.longestRest >= 0.0f && clock.longestRest < 0.2f ? Step::pass() : Step::fail("the substep or the rest isn't a frame's");
        });

    // Havok's containers on the game's own heap
    REBENCH_PROBE("S5", "havok-containers", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description =
                "hkArray grows on the container heap and gives its memory back, hkStringPtr copies, hkCriticalSection locks, hkMatrix3f multiplies in the engine's order",
        },
        [](Context& ctx) -> Step {
            auto* allocator = RE::hkContainerHeapAllocator::GetSingleton();
            ctx.note("allocator", className(allocator));
            if (!className(allocator).contains("hkContainerHeapAllocator")) {
                return Step::fail("the container allocator is another object");
            }

            RE::hkArray<std::uint32_t> numbers;
            for (std::uint32_t i = 0; i < 1000; ++i) {
                numbers.push_back(i * 3);
            }
            const auto* kept = numbers.data();
            numbers.reserve(10);
            bool right = numbers.size() == 1000 && numbers.capacity() >= 1000 && numbers.data() == kept && numbers.back() == 2997;
            for (std::int32_t i = 0; i < numbers.size(); ++i) {
                right = right && numbers[i] == static_cast<std::uint32_t>(i) * 3;
            }
            ctx.note("capacity for 1000", std::to_string(numbers.capacity()));
            numbers.clear_and_deallocate();
            if (!right || !numbers.empty() || numbers.capacity() != 0) {
                return Step::fail("the array doesn't hold what went into it");
            }

            constexpr auto WORDS = "a string of the bench's";
            const RE::hkStringPtr copy{ WORDS };
            if (copy.c_str() == WORDS || std::string_view(copy.c_str()) != WORDS || copy.size() != static_cast<std::int32_t>(std::string_view(WORDS).size())) {
                return Step::fail("hkStringPtr has no copy of the string");
            }

            RE::hkCriticalSection section{ 100 };
            {
                const RE::hkCriticalSectionLock lock{ &section };
                if (section.section.recursionCount != 1) {
                    return Step::fail("the critical section isn't held");
                }
            }

            // a quarter turn about z, then one about x: x goes to y, then to z
            const RE::hkMatrix3f aboutZ{ { 0.0f, 1.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
            const RE::hkMatrix3f aboutX{ { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f } };
            const auto both = aboutX * aboutZ;
            if (both[0] != RE::hkVector4f(0.0f, 0.0f, 1.0f)) {
                return Step::fail("the matrix product is in the other order");
            }
            // 1.10.984 and later have it inlined everywhere
            if (REL::Module::IsVR() || REL::Module::get().version() <= REL::Version{ 1, 10, 163, 0 }) {
                using func_t = void (*)(RE::hkMatrix3f*, const RE::hkMatrix3f&, const RE::hkMatrix3f&);
                static REL::Relocation<func_t> setMul{ REL::ID(1296037) };
                RE::hkMatrix3f engine;
                setMul(&engine, aboutX, aboutZ);
                if (engine != both) {
                    return Step::fail("the engine's setMul gives another product");
                }
            }
            return Step::pass();
        });

    // A pick's query as hknpRayCastQuery has it: the engine fills it from game units
    REBENCH_PROBE("S5", "ray-cast-query", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "bhkPickData::SetStartEnd fills hknpRayCastQuery's origin, direction and inverse direction, and the pick takes the world's filter",
        },
        [](Context& ctx) -> Step {
            const RE::NiPoint3 start = RE::PlayerCharacter::GetSingleton()->data.location + RE::NiPoint3(0.0f, 0.0f, 100.0f);
            const RE::NiPoint3 end = start + RE::NiPoint3(50.0f, -70.0f, -300.0f);
            RE::bhkPickData pick;
            pick.SetStartEnd(start, end);
            const auto& query = reinterpret_cast<const RE::hknpRayCastQuery&>(pick);
            const auto from = RE::NI_TO_HK<RE::hkVector4f>(start);
            const auto way = RE::NI_TO_HK<RE::hkVector4f>(end - start);
            const auto& ray = query.ray;
            ctx.note("origin, direction", std::format("{}; {}", text(ray.origin), text(ray.direction)));
            ctx.note("inverse", text(ray.invDirection));
            ctx.note("filter word, material", std::format("{:08X}, {:X}", *query.filterData.collisionFilterInfo, query.filterData.materialId.value));
            for (std::size_t axis = 0; axis < 3; ++axis) {
                if (!isClose(ray.origin[axis], from[axis], 0.05f) || !isClose(ray.direction[axis], way[axis], 0.01f)) {
                    return Step::fail("the ray isn't the one that was set");
                }
                if (!isClose(ray.invDirection[axis] * ray.direction[axis], 1.0f, 0.01f)) {
                    return Step::fail("the inverse direction isn't the direction's");
                }
            }
            return Step::pass();
        });

    // A collision object made and let go again, and the reference its physics system gets
    REBENCH_PROBE("S5", "collision-object", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "CreateObject makes an empty bhkNPCollisionObject; SetPhysicsSystem adds one reference on a placed stimpak's system and gives it back",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&]() -> Step {
                auto* system = placed.collision->GetPhysicsSystem();
                const auto references = [&] {
                    return reinterpret_cast<const RE::NiRefObject*>(system)->refCount;
                };
                const std::uint32_t before = references();
                std::uint32_t during = 0;
                {
                    const RE::NiPointer<RE::bhkNPCollisionObject> made{ RE::bhkNPCollisionObject::CreateObject() };
                    ctx.note("made", std::format("{}, flags {:X}, body index {:X}", className(made.get()), made ? made->flags.flags : 0, made ? made->systemBodyIdx : 0));
                    if (className(made.get()) != "bhkNPCollisionObject" || made->flags.flags != 0 || made->GetPhysicsSystem() || made->systemBodyIdx != 0xFFFFFFFF ||
                        made->GetBodyId().value != 0x7FFFFFFF) {
                        return Step::fail("the new collision object isn't empty");
                    }
                    made->SetPhysicsSystem(system);
                    during = references();
                    made->SetPhysicsSystem(nullptr);
                }
                ctx.note("references", std::format("{}, {}, {}", before, during, references()));
                return before > 0 && during == before + 1 && references() == before ? Step::pass() : Step::fail("SetPhysicsSystem counts wrong");
            });
        });

    // Jump only asks for the state and the height; the probe takes both back before the next physics step
    REBENCH_PROBE("S5", "character-jump", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "bhkCharacterController::Jump asks the player's controller for the jumping state and the height in Havok's units, which is taken back at once",
        },
        [](Context& ctx) -> Step {
            const auto* process = RE::PlayerCharacter::GetSingleton()->currentProcess;
            auto* controller = process && process->middleHigh ? process->middleHigh->charController.get() : nullptr;
            if (!controller) {
                return Step::fail("the player has no character controller");
            }
            const auto state = controller->wantState;
            const float height = controller->jumpHeight;
            controller->Jump(140.0f);
            const auto wanted = controller->wantState.get();
            const float asked = controller->jumpHeight;
            controller->wantState = state;
            controller->jumpHeight = height;
            const auto* shape = controller->GetShape();
            ctx.note("state, height", std::format("{}, {:.4f}", std::to_underlying(wanted), asked));
            ctx.note("shape", className(shape));
            if (wanted != RE::hknpCharacterState::hknpCharacterStateType::kJumping || !isClose(asked, 140.0f * RE::BS_TO_HK_SCALE, 0.01f)) {
                return Step::fail("Jump asks for something else");
            }
            return shape == controller->shapes[0].get() || shape == controller->shapes[1].get() ? Step::pass() : Step::fail("GetShape gives none of the controller's shapes");
        });
}
