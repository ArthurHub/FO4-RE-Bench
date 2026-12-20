// Slice S5, the rest: bodies made and added by hand, waking up what is in a box, telekinesis, whole objects in and out of the
// world, and the character controllers. Everything happens to a stimpak, a sphere or an NPC of the probe's own.

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr RE::TESFormID STIMPAK = 0x23736;
        // PresetMale13: a face preset without scripts, packages or gear
        constexpr RE::TESFormID NPC = 0x1E73F4;
        constexpr std::uint32_t PLACING_FRAMES = 240;
        constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        bool isClose(const float left, const float right, const float tolerance)
        {
            return std::abs(left - right) <= tolerance;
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

        bool isActive(const RE::hknpBody& body)
        {
            return (body.flags & std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive)) != 0;
        }

        /**
         * Places an object in front of the player, some units to the side, and hands it to the probe; an empty handle where
         * that fails.
         */
        RE::ObjectRefHandle place(Context& ctx, const RE::TESFormID id, const float ahead, const float side, const float height)
        {
            auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(id);
            if (!object) {
                return {};
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * ahead + std::cos(heading) * side;
            position.y += std::cos(heading) * ahead - std::sin(heading) * side;
            position.z += height;
            const auto handle = game::placeInWorld(*object, position, heading);
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        void remove(Context& ctx, const RE::ObjectRefHandle& handle)
        {
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
        }

        /**
         * The stimpak a probe placed, with what Havok has of it once its 3D is loaded.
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
            RE::hknpBodyId id{ NO_BODY };
        };

        /**
         * Reads the placed object's body anew; whether it is there and in the world.
         */
        bool readBody(PlacedBody& placed)
        {
            placed.reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            placed.world = playerWorld();
            placed.havok = RE::hknpBSWorld::FromBhkWorld(placed.world);
            placed.root = placed.reference ? placed.reference->Get3D() : nullptr;
            placed.collision = placed.root ? RE::bhkUtilFunctions::FindFirstCollisionObject(placed.root) : nullptr;
            placed.id = placed.collision ? placed.collision->GetBodyId() : RE::hknpBodyId{ NO_BODY };
            return placed.havok && placed.id.value != NO_BODY && placed.world->IsBodyAdded(placed.id);
        }

        Step finish(Context& ctx, PlacedBody& placed, Step outcome)
        {
            remove(ctx, placed.handle);
            placed.reference = nullptr;
            placed.handle = {};
            return outcome;
        }

        /**
         * A probe on a placed stimpak: check runs each frame from the one its body is there, and answers when it is done.
         */
        template <class Check>
        Step withBody(Context& ctx, PlacedBody& placed, Check check)
        {
            if (ctx.step() == 0) {
                placed.handle = place(ctx, STIMPAK, 120.0f, 0.0f, 60.0f);
                return placed.handle ? Step::next() : Step::fail("the stimpak wasn't placed");
            }
            if (!readBody(placed)) {
                return ++placed.waited <= PLACING_FRAMES ? Step::next() : finish(ctx, placed, Step::fail("the stimpak gets no body"));
            }
            ++placed.since;
            Step answer = check();
            return answer.outcome == Step::Outcome::Next ? answer : finish(ctx, placed, std::move(answer));
        }

        /**
         * What the own-body probe keeps: the shape outlives its body by some frames, as Havok frees that later.
         */
        struct OwnBody
        {
            RE::hkRefPtr<RE::hknpSphereShape> shape;
            std::string wrong;
        };

        /**
         * A motion by its creation info, a body on it that is in no list, and each way to add it. The body is gone again
         * before the next physics step, and collides with nothing. Gives what is wrong, nothing when all is right.
         */
        std::string makeBody(Context& ctx, RE::bhkWorld& world, RE::hknpBSWorld& havok, const RE::hknpShape& shape)
        {
            using Mode = RE::hknpWorld::AdditionMode;
            RE::hknpWorld& base = havok;
            const auto locked = [&](const auto& call) {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                return call();
            };
            const auto& player = RE::PlayerCharacter::GetSingleton()->data.location;
            RE::hkVector4f place = RE::NI_TO_HK<RE::hkVector4f>(player + RE::NiPoint3(0.0f, 0.0f, 400.0f));
            place.w = 0.0f;

            RE::hknpMotionCinfo motionInfo;
            motionInfo.inverseMass = 0.5f;
            motionInfo.centerOfMassWorld = place;
            motionInfo.linearVelocity = { 1.0f, 2.0f, 3.0f, 0.0f };
            const auto motionsBefore = havok.motionManager.numAllocatedMotions;
            const auto motionId = locked([&] {
                return base.CreateMotion(motionInfo);
            });
            const auto motionsWith = havok.motionManager.numAllocatedMotions;
            if (motionId.value == 0 || motionId.value >= static_cast<std::uint32_t>(havok.motionManager.motions.size())) {
                return std::format("CreateMotion gives {}", motionId.value);
            }
            const auto& motion = havok.motionManager.motions[static_cast<std::int32_t>(motionId.value)];
            ctx.note("motion",
                std::format("{}, at {}, velocity {}, {} to {} in use", motionId.value, text(motion.position), text(motion.linearVelocity), motionsBefore, motionsWith));
            const bool isMotionRight = isClose(motion.position.x, place.x, 0.001f) && isClose(motion.position.z, place.z, 0.001f) &&
                                       isClose(motion.linearVelocity.x, 1.0f, 0.001f) && isClose(motion.linearVelocity.z, 3.0f, 0.001f) &&
                                       motion.motionPropertiesId == std::to_underlying(RE::hknpMotionPropertiesId::Preset::DYNAMIC) && // the engine's for none
                                       motion.packedInverseInertia[3] != 0;

            RE::CFilter filter;
            filter.SetCollisionLayer(RE::COL_LAYER::kNonCollidable);
            filter.SetNoCollision(true);
            RE::hknpBodyCinfo bodyInfo;
            bodyInfo.shape = &shape;
            bodyInfo.motionId = motionId;
            bodyInfo.collisionFilterInfo = filter.filter;
            bodyInfo.position = place;
            bodyInfo.userData = 0;
            const auto id = locked([&] {
                return base.CreateBody(bodyInfo, std::to_underlying(Mode::kDoNotAddBody));
            });
            if (id.value == NO_BODY) {
                return "CreateBody makes none";
            }
            const auto isAdded = [&] {
                return world.IsBodyAdded(id) ? '1' : '0';
            };
            auto ids = id;

            // the body as it is after: made, added not at all, added now, taken out, added later, added later and committed
            std::string added{ isAdded() };
            locked([&] {
                base.AddBodies(&id, 1, Mode::kDoNotAddBody);
            });
            added += isAdded();
            locked([&] {
                base.AddBodies(&id, 1, Mode::kAddBodyNow);
            });
            added += isAdded();
            locked([&] {
                base.RemoveBodies(&ids, 1);
            });
            added += isAdded();
            locked([&] {
                base.AddBodies(&id, 1, Mode::kAddBodyInNextStep);
            });
            added += isAdded();
            locked([&] {
                base.CommitAddBodies();
            });
            added += isAdded();
            const bool isOnMotion = havok.bodyManager.bodies[static_cast<std::int32_t>(id.value)].motionIndex == motionId.value && motion.firstBodyId == id.value;
            locked([&] {
                base.DestroyBodies(&ids, 1);
            });
            added += isAdded();
            ctx.note("body", std::format("{}, added {}", id.value, added));
            if (!isMotionRight || motionsWith != motionsBefore + 1) {
                return "the motion isn't what was asked for";
            }
            if (!isOnMotion) {
                return "the body isn't on the motion";
            }
            // a body waiting for the next step counts as added
            return added == "0010110" ? "" : "AddBodies adds the body at another time than its mode says";
        }
    }

    // A motion, a body and its ways into the simulation, by the world's own numbers and IsBodyAdded
    REBENCH_PROBE("S5", "own-body", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "CreateMotion makes a motion with the place and the velocity asked for; AddBodies adds a body of the probe's own not at all, now or with the next "
                           "commit, by its mode; both are gone before the next step",
        },
        [](Context& ctx) -> Step {
            auto& own = ctx.state<OwnBody>();
            if (ctx.step() == 0) {
                auto* world = playerWorld();
                auto* havok = RE::hknpBSWorld::FromBhkWorld(world);
                const auto* router = RE::hkMemoryRouter::GetInstancePtr();
                if (!havok || !router || !router->heap) {
                    return Step::fail("no Havok world, or the thread has no Havok heap");
                }
                auto* shape = RE::hknpSphereShape::CreateSphereShape({ 0.0f, 0.0f, 0.0f }, 0.1f);
                if (!shape) {
                    return Step::fail("no shape");
                }
                own.shape = RE::hkRefPtr<RE::hknpSphereShape>{ shape };
                shape->RemoveReference();
                own.wrong = makeBody(ctx, *world, *havok, *shape);
                return Step::next();
            }
            if (ctx.step() < 30) {
                return Step::next();
            }
            const auto references = own.shape->GetReferenceCount();
            ctx.note("the shape's references", std::to_string(references));
            if (!own.wrong.empty()) {
                return Step::fail(own.wrong);
            }
            return references == 1 ? Step::pass() : Step::fail("the destroyed body keeps its shape");
        });

    // The world makes the manager at the first call and keeps it
    REBENCH_PROBE("S5", "action-manager", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "GetActionManager gives the manager the world then has as its member, and the same one again. Where the world had none, it keeps the new one",
        },
        [](Context& ctx) -> Step {
            auto* havok = RE::hknpBSWorld::FromBhkWorld(playerWorld());
            if (!havok) {
                return Step::fail("the cell has no Havok world");
            }
            const RE::hknpBSWorld::WriteLock lock{ *havok };
            const auto* before = havok->actionManager;
            const auto* first = havok->GetActionManager();
            const auto* second = havok->GetActionManager();
            ctx.note("before", before ? "made already" : "none");
            return first && first == second && first == havok->actionManager && (!before || before == first) ? Step::pass() : Step::fail("it isn't the world's own manager");
        });

    // A stimpak that fell asleep by itself, a box somewhere else, then the box around it
    REBENCH_PROBE("S5", "wake-in-box", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2500,
            .description = "ActivateBodiesInAabb leaves a resting stimpak asleep for a box above it and wakes it up for the box around it, as the body's own flag says",
        },
        [](Context& ctx) -> Step {
            struct Sleeper : PlacedBody
            {
                std::uint32_t asleepAt = 0;
                bool isAsked = false;
            };
            auto& placed = ctx.state<Sleeper>();
            return withBody(ctx, placed, [&]() -> Step {
                // a body just placed is asleep too, until it starts to fall
                if (placed.since < 120) {
                    return Step::next();
                }
                auto& havok = *placed.havok;
                const RE::hknpBSWorld::WriteLock lock{ havok };
                const auto& body = *placed.collision->GetBody();
                const bool active = isActive(body);
                if (placed.isAsked) {
                    if (active) {
                        return Step::pass();
                    }
                    return placed.since < placed.asleepAt + 30 ? Step::next() : Step::fail("the body sleeps on after the box around it");
                }
                if (active) {
                    if (placed.asleepAt != 0) {
                        return Step::fail("the box above it wakes it up");
                    }
                    return placed.since < 2000 ? Step::next() : Step::fail("the stimpak never comes to rest");
                }
                RE::hkAabb box;
                havok.GetBodyAabb(placed.id, &box);
                if (placed.asleepAt == 0) {
                    placed.asleepAt = placed.since;
                    ctx.note("asleep after", std::format("{} frames", placed.since));
                    // ten meters up, where nothing is that the stimpak touches
                    auto above = box;
                    above.min.z += 10.0f;
                    above.max.z += 10.0f;
                    havok.ActivateBodiesInAabb(above);
                    return Step::next();
                }
                if (placed.since < placed.asleepAt + 10) {
                    return Step::next();
                }
                placed.isAsked = true;
                placed.asleepAt = placed.since;
                havok.ActivateBodiesInAabb(box);
                return Step::next();
            });
        });

    namespace
    {
        constexpr std::uint16_t TELEKINESIS = 0xCB2F;

        /**
         * A body's value of one property, read from the world's own buffers; none where the body hasn't the property.
         */
        std::optional<float> readProperty(const RE::hknpBSWorld& havok, const RE::hknpBodyId id, const std::uint16_t key)
        {
            const auto& map = havok.bodyManager.propertyMap;
            for (std::int32_t i = 0; map.elem && i <= map.hashMod; ++i) {
                const auto& pair = map.elem[i];
                if (pair.key != key || !pair.value) {
                    continue;
                }
                const auto& buffer = *pair.value;
                const auto& bits = buffer.occupancy.storage;
                if (id.value >= static_cast<std::uint32_t>(bits.numBits) || buffer.propertySize != sizeof(float)) {
                    return std::nullopt;
                }
                const auto word = bits.words[static_cast<std::int32_t>(id.value / 32)];
                return (word >> (id.value % 32) & 1) != 0 ? std::optional(static_cast<const float*>(buffer.properties)[id.value]) : std::nullopt;
            }
            return std::nullopt;
        }
    }

    // The mark of telekinesis in the world's own property buffers
    REBENCH_PROBE("S5", "telekinesis", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "SetTelekinesisObject gives a placed stimpak's body the property with the value, once; ClearTelekinesisObject takes it away, as the world's buffers say",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&]() -> Step {
                const auto read = [&] {
                    const RE::hknpBSWorld::ReadLock lock{ *placed.havok };
                    return readProperty(*placed.havok, placed.id, TELEKINESIS);
                };
                const auto before = read();
                RE::TESHavokUtilities::SetTelekinesisObject(placed.collision, 12.5f);
                const auto first = read();
                RE::TESHavokUtilities::SetTelekinesisObject(placed.collision, 99.0f);
                const auto second = read();
                RE::TESHavokUtilities::ClearTelekinesisObject(placed.collision);
                const auto after = read();
                ctx.note("value", std::format("{}, then {}, {} after a second one", before.value_or(-1.0f), first.value_or(-1.0f), second.value_or(-1.0f)));
                if (before || after) {
                    return Step::fail(before ? "the body has the property before" : "ClearTelekinesisObject leaves the property");
                }
                return first && second && isClose(*first, 12.5f, 0.001f) && isClose(*second, 12.5f, 0.001f) ? Step::pass() : Step::fail("the body hasn't the value");
            });
        });

    namespace
    {
        /**
         * Takes the placed object out of the world and puts it back in each of the two ways. Gives what is wrong, nothing when
         * all is right.
         */
        std::string moveInAndOut(Context& ctx, PlacedBody& placed)
        {
            constexpr std::uint32_t GROUP = 0x1234;
            auto& world = *placed.world;
            auto* root = placed.root;
            if (world.AddObjects(nullptr, true, false, 0, true)) {
                return "AddObjects says it added nothing";
            }

            // it does nothing in any version of the game but answer: its callback is empty
            const auto flags = placed.collision->GetBody()->flags;
            const bool answers = RE::bhkWorld::Enable(root, false, true, true) && RE::bhkWorld::Enable(root, true, true, true) && !RE::bhkWorld::Enable(nullptr, true, true, true);
            if (!answers || !readBody(placed) || placed.collision->GetBody()->flags != flags) {
                return "Enable answers otherwise, or does something";
            }

            if (!RE::bhkWorld::RemoveObjects(root, true, true) || readBody(placed)) {
                return "RemoveObjects leaves the body in the world";
            }
            const bool isAdded = world.AddObjects(root, true, false, GROUP, true);
            const bool isBack = readBody(placed);
            const auto group = isBack ? RE::CFilter{ placed.collision->GetCollisionFilterInfo() }.GetSystemGroup() : 0;
            ctx.note("AddObjects", std::format("answers {}, body {:X}, group {:X}", isAdded, placed.id.value, group));
            if (!isAdded || !isBack || placed.collision->AccessWorld() != placed.havok) {
                return "AddObjects doesn't put the body back";
            }
            if (group != GROUP) {
                return "AddObjects doesn't set the group";
            }

            if (!RE::bhkWorld::RemoveObjects(root, true, true) || readBody(placed)) {
                return "RemoveObjects leaves the body in the world the second time";
            }
            world.AddObjectsAndMoveController(root, root);
            const bool isBackAgain = readBody(placed);
            ctx.note("AddObjectsAndMoveController", std::format("body {:X}", placed.id.value));
            return isBackAgain && placed.collision->AccessWorld() == placed.havok ? "" : "AddObjectsAndMoveController doesn't put the body back";
        }
    }

    // A whole object out of the world and in again
    REBENCH_PROBE("S5", "objects-in-and-out", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description =
                "a placed stimpak taken out of the world comes back by AddObjects, with the group it was given, and by AddObjectsAndMoveController. Enable only answers: "
                "in the game it does nothing",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return withBody(ctx, placed, [&]() -> Step {
                if (placed.since < 10) {
                    return Step::next();
                }
                auto wrong = moveInAndOut(ctx, placed);
                return wrong.empty() ? Step::pass() : Step::fail(wrong);
            });
        });

    namespace
    {
        RE::bhkCharacterController* controllerOf(const RE::ObjectRefHandle& handle)
        {
            const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            const auto* process = actor && actor->Get3D() ? actor->currentProcess : nullptr;
            auto* controller = process && process->middleHigh ? process->middleHigh->charController.get() : nullptr;
            return controller && controller->GetWorldImpl() == playerWorld() && controller->GetBodyIdImpl().value != NO_BODY ? controller : nullptr;
        }

        constexpr std::uint32_t LOADING_FRAMES = 400;

        /**
         * A push and the bumper on an NPC's controller. Gives what is wrong, nothing when all is right.
         */
        std::string checkSettings(Context& ctx, RE::bhkCharacterController& controller)
        {
            controller.velocityMod = { 0.0f, 0.0f, 0.0f, 0.0f };
            controller.velocityTime = 0.0f;
            constexpr float SECONDS = 0.5f;
            constexpr float EXPECTED = 100.0f * RE::BS_TO_HK_SCALE / SECONDS;
            controller.SetVelocityModifier({ 100.0f, 0.0f, 0.0f }, SECONDS);
            const auto pushed = controller.velocityMod;
            const float time = controller.velocityTime;
            ctx.note("push", std::format("{} for {:.2f} s", text(pushed), time));
            controller.SetVelocityModifier({ 0.0f, 10.0f, 0.0f }, 5.0f);
            const auto weaker = controller.velocityMod;
            const float weakerTime = controller.velocityTime;
            controller.velocityMod = { 0.0f, 0.0f, 0.0f, 0.0f };
            controller.velocityTime = 0.0f;
            if (!isClose(pushed.x, EXPECTED, 0.01f) || !isClose(pushed.y, 0.0f, 0.001f) || !isClose(time, SECONDS, 0.001f)) {
                return "SetVelocityModifier doesn't push by the way over the time";
            }
            if (!isClose(weaker.x, EXPECTED, 0.01f) || !isClose(weakerTime, SECONDS, 0.001f)) {
                return "a weaker push replaces the running one";
            }

            // the switch works only on a controller that says it has a bumper
            const bool has = controller.hasBumper;
            const bool uses = controller.useBumper;
            ctx.note("bumper", std::format("has {}, uses {}", has, uses));
            controller.hasBumper = false;
            controller.SetBumperEnabled(!uses);
            const bool isLeft = controller.useBumper == uses;
            controller.hasBumper = true;
            controller.SetBumperEnabled(!uses);
            const bool isSwitched = controller.useBumper != uses;
            controller.SetBumperEnabled(uses);
            const bool isBack = controller.useBumper == uses;
            controller.hasBumper = has;
            return isLeft && isSwitched && isBack ? "" : std::format("SetBumperEnabled: without a bumper {}, switched {}, back {}", isLeft, isSwitched, isBack);
        }

        struct One
        {
            RE::ObjectRefHandle npc;
        };
    }

    // A controller's settings, on an NPC of the probe's own
    REBENCH_PROBE("S5", "controller-settings", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "SetVelocityModifier gives a placed NPC's controller the way over the time, and a weaker push doesn't replace it; SetBumperEnabled switches useBumper "
                           "where there is a bumper. The bumper's shape isn't looked at",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<One>();
            if (ctx.step() == 0) {
                state.npc = place(ctx, NPC, -150.0f, 0.0f, 0.0f);
                return state.npc ? Step::next() : Step::fail("the NPC wasn't placed");
            }
            auto* controller = controllerOf(state.npc);
            if (!controller && ctx.step() < LOADING_FRAMES) {
                return Step::next();
            }
            auto wrong = controller ? checkSettings(ctx, *controller) : "the NPC gets no controller";
            remove(ctx, state.npc);
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        });

    namespace
    {
        /**
         * Where two bodies touch, as Havok's hkContactPoint has it, which FO4-CommonLib only names.
         */
        struct alignas(16) Contact
        {
            RE::hkVector4f position; // 00
            RE::hkVector4f normal; // 10 - w is the distance

            [[nodiscard]] const RE::hkContactPoint& get() const
            {
                return reinterpret_cast<const RE::hkContactPoint&>(*this);
            }
        };

        static_assert(sizeof(Contact) == 0x20);

        /**
         * One NPC runs into the other: the bumped one gets the push, the other remembers it. Gives what is wrong, nothing
         * when all is right.
         */
        std::string checkBump(Context& ctx, RE::bhkCharacterController& runner, RE::bhkCharacterController& bumped)
        {
            constexpr std::uint32_t NOT_PUSHED = 0x4000;
            auto id = bumped.GetBodyIdImpl();
            auto* expected = RE::bhkNPCollisionObject::Getbhk(RE::hknpBSWorld::FromBhkWorld(playerWorld()), id);
            const auto runnerVelocity = runner.initialVelocity;
            const auto bumpedVelocity = bumped.initialVelocity;
            const auto priority = bumped.priority;
            const auto flags = bumped.flags;
            runner.initialVelocity = { -1.0f, 0.0f, 0.0f, 0.0f };
            bumped.initialVelocity = { 0.0f, 0.0f, 0.0f, 0.0f };
            bumped.priority = runner.priority;
            bumped.flags &= ~NOT_PUSHED;
            runner.bumpedCharCollisionObject = nullptr;
            const auto before = bumped.pushDelta;
            const auto count = bumped.pushCount;

            const Contact contact{ RE::hkVector4f{ 0.0f, 0.0f, 0.0f, 0.0f }, RE::hkVector4f{ 1.0f, 0.0f, 0.0f, 0.0f } };
            runner.HandleBumpedCharacter(bumped, contact.get());

            const auto push = bumped.pushDelta;
            const auto pushes = bumped.pushCount - count;
            const auto* remembered = runner.bumpedCharCollisionObject.get();
            runner.initialVelocity = runnerVelocity;
            bumped.initialVelocity = bumpedVelocity;
            bumped.priority = priority;
            bumped.flags = flags;
            ctx.note("push", std::format("{} to {}, {} more", text(before), text(push), pushes));
            if (!expected || remembered != expected) {
                return std::format("the runner remembers a {}", className(remembered));
            }
            const bool isAlongNormal = !isClose(push.x, before.x, 0.0001f) && isClose(push.y, before.y, 0.0001f);
            return pushes == 1 && isAlongNormal ? "" : "the bumped character gets no push along the contact's normal";
        }

        /**
         * A flying stimpak hits the NPC. Gives what is wrong, nothing when the controller has the impact.
         */
        std::string checkImpact(Context& ctx, RE::bhkCharacterController& controller, const PlacedBody& placed)
        {
            const RE::hkVector4f velocity{ 2.0f, 0.0f, 0.0f };
            {
                const RE::hknpBSWorld::WriteLock lock{ *placed.havok };
                placed.havok->ActivateBody(placed.id);
                placed.havok->SetBodyVelocity(placed.id, velocity, {});
            }
            if (controller.damageImpacts.contains(placed.collision)) {
                return "the stimpak hit the NPC before";
            }
            const Contact contact{ RE::hkVector4f{ 1.0f, 2.0f, 3.0f, 0.0f }, RE::hkVector4f{ 0.0f, 0.0f, 1.0f, 0.0f } };
            controller.ProcessHurtfulBody(placed.id, contact.get());
            const auto found = controller.damageImpacts.find(placed.collision);
            if (found == controller.damageImpacts.end() || !found->second) {
                return "the controller has no impact of the stimpak";
            }
            const auto& impact = *found->second;
            ctx.note("impact",
                std::format("at {:.1f} {:.1f} {:.1f}, velocity {:.1f} {:.1f} {:.1f}",
                    impact.location.x,
                    impact.location.y,
                    impact.location.z,
                    impact.velocity.x,
                    impact.velocity.y,
                    impact.velocity.z));
            const bool isPlaceRight = isClose(impact.location.x, 1.0f * RE::HK_TO_BS_SCALE, 0.5f) && isClose(impact.location.y, 2.0f * RE::HK_TO_BS_SCALE, 0.5f) &&
                                      isClose(impact.location.z, 3.0f * RE::HK_TO_BS_SCALE, 0.5f);
            const bool isVelocityRight = isClose(impact.velocity.x, 2.0f * RE::HK_TO_BS_SCALE, 0.5f) && isClose(impact.velocity.z, 0.0f, 0.5f);
            return isPlaceRight && isVelocityRight && impact.colObj.get() == placed.collision ? "" : "the impact isn't the stimpak's, in game units";
        }

        struct Meeting : PlacedBody
        {
            RE::ObjectRefHandle runner;
            RE::ObjectRefHandle bumped;
        };
    }

    // What the physics tells a controller about its contacts, on two NPCs and a stimpak of the probe's own
    REBENCH_PROBE("S5", "controller-contacts", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description =
                "HandleBumpedCharacter pushes one placed NPC along the normal and has the other remember it; ProcessHurtfulBody gives an NPC's controller the impact of a "
                "flying stimpak, in game units",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<Meeting>();
            if (ctx.step() == 0) {
                state.runner = place(ctx, NPC, -150.0f, -100.0f, 0.0f);
                state.bumped = place(ctx, NPC, -150.0f, 100.0f, 0.0f);
                state.handle = place(ctx, STIMPAK, 150.0f, 0.0f, 60.0f);
                return Step::next();
            }
            auto* runner = controllerOf(state.runner);
            auto* bumped = controllerOf(state.bumped);
            const bool hasBody = readBody(state);
            const bool isReady = runner && bumped && hasBody;
            if (!isReady && ctx.step() < LOADING_FRAMES) {
                return Step::next();
            }
            auto wrong = isReady ? checkBump(ctx, *runner, *bumped) : std::format("not loaded: NPCs {} and {}, stimpak {}", runner != nullptr, bumped != nullptr, hasBody);
            if (wrong.empty()) {
                wrong = checkImpact(ctx, *runner, state);
            }
            remove(ctx, state.runner);
            remove(ctx, state.bumped);
            return finish(ctx, state, wrong.empty() ? Step::pass() : Step::fail(wrong));
        });
}
