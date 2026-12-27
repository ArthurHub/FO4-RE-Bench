#include "core/physics/PhysicsScene.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <mutex>
#include <numbers>
#include <utility>

#include "core/game/Placing.h"
#include "core/game/PlayerNodes.h"
#include "core/physics/PhysicsTuning.h"

namespace
{
    using namespace re_bench::physics;

    constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;
    constexpr std::uint32_t NO_CONSTRAINT = 0x7FFFFFFF;
    constexpr RE::TESFormID STIMPAK = 0x23736;
    constexpr RE::TESFormID SETTLER = 0x20593;
    constexpr float MILLIMETERS = 1000.0F;

    constexpr std::size_t PILE_THINGS = 12;
    constexpr std::size_t CHAIN_THINGS = 6;
    constexpr float LINK = 22.0F; // game units from one of the chain's things to the next
    constexpr float CIRCLE = 35.0F; // game units, the radius of the way the held thing is carried
    constexpr double CIRCLE_TIME = 3.0; // seconds of game time

    /**
     * Two bodies held together at a point, in the space of each.
     */
    struct Joint
    {
        RE::hknpBodyId bodyA;
        RE::hknpBodyId bodyB;
        RE::hkVector4f pointA;
        RE::hkVector4f pointB;
    };

    /**
     * What the thread of the physics reads of the scene while it plays.
     */
    struct Watched
    {
        std::mutex lock;
        const RE::hknpBSWorld* world = nullptr;
        std::vector<RE::hknpBodyId> pile;
        std::vector<Joint> joints;
    };

    Watched g_watched;

    float lengthOf(const float x, const float y, const float z)
    {
        return std::sqrt(x * x + y * y + z * z);
    }

    RE::hkVector4f inWorld(const RE::hknpBody& body, const RE::hkVector4f& point)
    {
        const auto along = [&](const int axis) {
            return body.transformCol0[axis] * point.x + body.transformCol1[axis] * point.y + body.transformCol2[axis] * point.z + body.translation[axis];
        };
        return { along(0), along(1), along(2) };
    }

    RE::hkVector4f inBody(const RE::hknpBody& body, const RE::hkVector4f& point)
    {
        const float x = point.x - body.translation[0];
        const float y = point.y - body.translation[1];
        const float z = point.z - body.translation[2];
        const auto along = [&](const float (&column)[4]) {
            return column[0] * x + column[1] * y + column[2] * z;
        };
        return { along(body.transformCol0), along(body.transformCol1), along(body.transformCol2) };
    }

    /**
     * How far the chain's joints are open and how fast the pile still moves, on the thread that has just updated the world.
     */
    SceneReading readScene(RE::hknpBSWorld& world)
    {
        SceneReading reading;
        const std::scoped_lock lock{ g_watched.lock };
        if (g_watched.world != &world) {
            return reading;
        }
        for (const auto& joint : g_watched.joints) {
            const auto a = inWorld(world.GetBody(joint.bodyA), joint.pointA);
            const auto b = inWorld(world.GetBody(joint.bodyB), joint.pointB);
            reading.jointGap = (std::max)(reading.jointGap, lengthOf(a.x - b.x, a.y - b.y, a.z - b.z) * MILLIMETERS);
        }
        for (const auto id : g_watched.pile) {
            reading.pileAwake += (world.GetBody(id).flags & std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive)) != 0 ? 1 : 0;
            if (const auto* motion = world.GetBodyMotion(id)) {
                const auto& speed = motion->linearVelocity;
                reading.pileSpeed = (std::max)(reading.pileSpeed, lengthOf(speed.x, speed.y, speed.z) * MILLIMETERS);
            }
        }
        return reading;
    }

    void stopReading()
    {
        g_physicsTuning.sceneReader = nullptr;
        const std::scoped_lock lock{ g_watched.lock };
        g_watched.world = nullptr;
        g_watched.pile.clear();
        g_watched.joints.clear();
    }

    /**
     * A thing of the game by its English name, or the stimpak, whose form every version has.
     */
    RE::TESBoundObject* thingNamed(const std::string_view name)
    {
        if (auto* data = RE::TESDataHandler::GetSingleton()) {
            for (auto* form : data->GetFormArray<RE::TESObjectMISC>()) {
                if (form && RE::TESFullName::GetFullName(*form) == name) {
                    return form;
                }
            }
        }
        return RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
    }

    RE::NiAVObject* nodeOf(const RE::ObjectRefHandle& handle)
    {
        const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
        return reference ? reference->Get3D() : nullptr;
    }
}

namespace re_bench::physics
{
    /**
     * Places the scene's things in front of the player, after the last scene is cleared. Why not, or an empty text; the
     * bodies come within the next frames.
     */
    std::string PhysicsScene::build(const Parts& parts)
    {
        clear();
        const auto* player = f4cf::game::isPlayerLoaded() ? f4cf::game::getPlayer() : nullptr;
        const auto* cell = player ? player->GetParentCell() : nullptr;
        auto* world = cell ? cell->GetbhkWorld() : nullptr;
        if (!world || !world->worldNP) {
            return "no world with physics is loaded";
        }
        auto* clutter = thingNamed("Tin Can");
        auto* ball = thingNamed("Baseball");
        if (!clutter || !ball) {
            return "there is nothing to place";
        }
        _world.reset(world);
        _parts = parts;
        _origin = player->data.location;
        _heading = player->data.angle.z;
        bool placed = true;
        if (parts.pile) {
            // three columns that lean on each other as they fall
            for (std::size_t i = 0; i < PILE_THINGS; ++i) {
                const float column = static_cast<float>(i % 3) - 1.0F;
                const float layer = static_cast<float>(i / 3);
                placed = place(*clutter, ahead(140.0F + 5.0F * layer, -60.0F + column * 9.0F, 20.0F + 14.0F * layer), _pile) && placed;
            }
        }
        if (parts.chain) {
            for (std::size_t i = 0; i < CHAIN_THINGS; ++i) {
                placed = place(*clutter, ahead(170.0F, 30.0F + LINK * static_cast<float>(i), 150.0F), _chain) && placed;
            }
        }
        if (parts.held) {
            if (!player->grabSprings.empty()) {
                clear();
                return "the player holds something already";
            }
            placed = place(*ball, ahead(90.0F, 0.0F, 80.0F), _held) && placed;
        }
        if (parts.thrown) {
            placed = place(*ball, ahead(60.0F, -40.0F, 90.0F), _thrown) && placed;
        }
        if (parts.ragdoll) {
            if (auto* settler = RE::TESForm::GetFormByID<RE::TESBoundObject>(SETTLER)) {
                _settler = f4cf::game::placeInWorld(*settler, ahead(300.0F, 0.0F, 0.0F), _heading + std::numbers::pi_v<float>);
            }
            placed = placed && _settler;
        }
        if (!placed) {
            clear();
            return "something of the scene wasn't placed";
        }
        _state = State::Loading;
        _frames = 0;
        return {};
    }

    /**
     * Waits for the bodies while the scene loads, and carries the held thing while it plays. A scene the player walks away
     * from is cleared before the game unloads it.
     */
    void PhysicsScene::onFrame()
    {
        if (_state != State::Loading && _state != State::Playing) {
            return;
        }
        constexpr float FAR_AWAY = 1500.0F;
        const auto* player = f4cf::game::getPlayer();
        const auto* cell = player ? player->GetParentCell() : nullptr;
        if (!cell || cell->GetbhkWorld() != _world.get() || (player->data.location - _origin).Length() > FAR_AWAY) {
            clear();
            fail("the player left the scene");
            return;
        }
        ++_frames;
        if (_state == State::Playing) {
            _carried += RE::bhkWorld::GetRawDeltaTime();
            carry();
            jump();
            return;
        }
        constexpr std::uint32_t LOADING_FRAMES = 900;
        bool there = true;
        for (auto* things : { &_pile, &_chain, &_held, &_thrown }) {
            for (auto& thing : *things) {
                there = findBody(thing) && there;
            }
        }
        // an actor has its 3D some frames before its graph is ready to die
        constexpr std::uint32_t ACTOR_FRAMES = 120;
        there = there && (!_parts.ragdoll || (nodeOf(_settler) && _frames > ACTOR_FRAMES));
        if (there) {
            _state = State::Ready;
        } else if (_frames > LOADING_FRAMES) {
            clear();
            fail("the scene's bodies didn't come into the world");
        }
    }

    /**
     * Starts a scene that is ready: every thing back at its start and still, the chain joined, the ball in the player's
     * grab spring, the settler killed.
     */
    void PhysicsScene::begin()
    {
        if (_state != State::Ready) {
            return;
        }
        auto* havok = _world->worldNP.get();
        std::string problem;
        {
            const RE::hknpBSWorld::WriteLock lock{ *havok };
            for (const auto* things : { &_pile, &_chain, &_held, &_thrown }) {
                for (const auto& thing : *things) {
                    RE::NiTransform start;
                    start.translate = thing.start;
                    start.scale = 1.0F;
                    auto transform = RE::NI_TO_HK<RE::hkTransformf>(start);
                    // the columns' last numbers are the center of mass
                    const auto& body = havok->GetBody(thing.body);
                    transform.rotation.entry[0].w = body.transformCol0[3];
                    transform.rotation.entry[1].w = body.transformCol1[3];
                    transform.rotation.entry[2].w = body.transformCol2[3];
                    havok->SetBodyTransform(thing.body, transform);
                    havok->SetBodyVelocity(thing.body, RE::hkVector4f{}, RE::hkVector4f{});
                    havok->ActivateBody(thing.body);
                }
            }
            if (!_thrown.empty()) {
                // meters a second: up, and to the player's left
                RE::hkVector4f speed{ -std::cos(_heading) * 3.0F, std::sin(_heading) * 3.0F, 6.0F };
                havok->SetBodyLinearVelocity(_thrown.front().body, speed);
            }
            problem = join();
        }
        if (problem.empty() && !_held.empty()) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto reference = _held.front().handle.get();
            _springMade = player->CreateMouseSpring(reference.get(), RE::PlayerCharacter::GrabbingType::kNormal, 90.0F, reference->Get3D(), _held.front().start);
            if (!_springMade || player->grabSprings.empty()) {
                problem = "the player's grab spring wasn't made";
            }
        }
        if (!problem.empty()) {
            clear();
            fail(problem);
            return;
        }
        if (const auto settler = _settler ? _settler.get() : RE::NiPointer<RE::TESObjectREFR>()) {
            if (auto* actor = settler->As<RE::Actor>()) {
                actor->Kill(nullptr, 0.0F, false, true);
            }
        }
        {
            const std::scoped_lock lock{ g_watched.lock };
            g_watched.world = havok;
            for (const auto& thing : _pile) {
                g_watched.pile.push_back(thing.body);
            }
        }
        g_physicsTuning.sceneReader = &readScene;
        _state = State::Playing;
        _frames = 0;
        _carried = 0.0;
        _jumpsAt = 0.5;
    }

    /**
     * Whether the chain's things still have the bodies the joints were made for: a world that lost them has lost the joints,
     * and their numbers may be another's.
     */
    bool PhysicsScene::isChainWhole() const
    {
        return std::ranges::all_of(_chain, [&](const Thing& thing) {
            auto* node = nodeOf(thing.handle);
            const auto* collision = node ? RE::bhkUtilFunctions::FindFirstCollisionObject(node) : nullptr;
            return collision && collision->GetBodyId().value == thing.body.value && _world->IsBodyAdded(thing.body);
        });
    }

    /**
     * Takes the scene away: the joints first, then the spring, then the things it placed.
     */
    void PhysicsScene::clear()
    {
        stopReading();
        if (_world && !_joints.empty() && isChainWhole()) {
            auto& havok = *_world->worldNP;
            const RE::hknpBSWorld::WriteLock lock{ havok };
            havok.DestroyConstraints(_joints.data(), static_cast<std::int32_t>(_joints.size()));
        }
        _joints.clear();
        if (_springMade) {
            RE::PlayerCharacter::GetSingleton()->DestroyMouseSprings();
            _springMade = false;
        }
        for (auto* things : { &_pile, &_chain, &_held, &_thrown }) {
            for (const auto& thing : *things) {
                if (const auto reference = thing.handle ? thing.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    f4cf::game::deleteReference(*reference);
                }
            }
            things->clear();
        }
        if (const auto settler = _settler ? _settler.get() : RE::NiPointer<RE::TESObjectREFR>()) {
            f4cf::game::deleteReference(*settler);
        }
        _settler = {};
        _world.reset();
        _state = State::Empty;
        _problem.clear();
    }

    /**
     * What tells something by its way: the chain's end, the held and the thrown thing, the player and the settler's body.
     */
    std::vector<Followed> PhysicsScene::followed() const
    {
        std::vector<Followed> nodes;
        const auto add = [&](const char* name, RE::NiAVObject* node) {
            if (node) {
                nodes.push_back({ .name = name, .node = RE::NiPointer<RE::NiAVObject>(node) });
            }
        };
        if (!_chain.empty()) {
            add("chain's end", nodeOf(_chain.back().handle));
        }
        if (!_held.empty()) {
            add("held", nodeOf(_held.front().handle));
        }
        if (!_thrown.empty()) {
            add("thrown", nodeOf(_thrown.front().handle));
        }
        if (_parts.jumps) {
            nodes.push_back({ .name = "player", .node = nullptr, .actor = RE::NiPointer<RE::TESObjectREFR>(RE::PlayerCharacter::GetSingleton()) });
        }
        if (auto* settler = nodeOf(_settler)) {
            add("ragdoll", settler->GetObjectByName("COM"));
        }
        return nodes;
    }

    bool PhysicsScene::isPileAsleep() const
    {
        const RE::hknpBSWorld::ReadLock lock{ *_world->worldNP };
        return std::ranges::none_of(_pile, [&](const Thing& thing) {
            return (_world->worldNP->GetBody(thing.body).flags & std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive)) != 0;
        });
    }

    /**
     * Where the pile's bodies are, in game units.
     */
    std::vector<RE::NiPoint3> PhysicsScene::pilePlaces() const
    {
        const RE::hknpBSWorld::ReadLock lock{ *_world->worldNP };
        std::vector<RE::NiPoint3> places;
        for (const auto& thing : _pile) {
            const auto& body = _world->worldNP->GetBody(thing.body);
            places.push_back(RE::NiPoint3{ body.translation[0], body.translation[1], body.translation[2] } * RE::HK_TO_BS_SCALE);
        }
        return places;
    }

    void PhysicsScene::wakePile() const
    {
        const RE::hknpBSWorld::WriteLock lock{ *_world->worldNP };
        for (const auto& thing : _pile) {
            _world->worldNP->ActivateBody(thing.body);
        }
    }

    /**
     * Places one thing; false when the game made none.
     */
    bool PhysicsScene::place(RE::TESBoundObject& object, const RE::NiPoint3& start, std::vector<Thing>& things)
    {
        const auto handle = f4cf::game::placeInWorld(object, start, 0.0F);
        if (!handle) {
            return false;
        }
        things.push_back({ .handle = handle, .start = start });
        return true;
    }

    /**
     * Whether a thing's body is in the simulation. A placed body can wait to be added until something wakes it.
     */
    bool PhysicsScene::findBody(Thing& thing) const
    {
        auto* node = nodeOf(thing.handle);
        const auto* collision = node ? RE::bhkUtilFunctions::FindFirstCollisionObject(node) : nullptr;
        thing.body = collision ? collision->GetBodyId() : RE::hknpBodyId{ NO_BODY };
        if (thing.body.value == NO_BODY || !_world->IsBodyAdded(thing.body)) {
            return false;
        }
        {
            const RE::hknpBSWorld::ReadLock lock{ *_world->worldNP };
            if (_world->worldNP->GetBody(thing.body).broadPhaseId != 0xFFFFFFFF) {
                return true;
            }
        }
        RE::bhkWorld::Activate(node, true, true, true);
        return false;
    }

    /**
     * Hangs the chain's first thing up at its start, and joins each to the next halfway between them, by a ball and socket.
     * It hangs on the world's own fixed body, the first of each world. With the world locked.
     */
    std::string PhysicsScene::join()
    {
        auto& havok = *_world->worldNP;
        for (std::size_t i = 0; i < _chain.size(); ++i) {
            const auto before = i == 0 ? RE::hknpBodyId{ 0 } : _chain[i - 1].body;
            const auto& bodyA = havok.GetBody(before);
            const auto& bodyB = havok.GetBody(_chain[i].body);
            if (i == 0 && !RE::IsBodyStatic(bodyA)) {
                return "the world's first body isn't a fixed one";
            }
            const RE::hkVector4f pivot = RE::NI_TO_HK<RE::hkVector4f>(i == 0 ? _chain[i].start : (_chain[i - 1].start + _chain[i].start) * 0.5F);
            auto* data = RE::hkpBallAndSocketConstraintData::Create();
            if (!data) {
                return "no joint was made";
            }
            data->SetInWorldSpace(reinterpret_cast<const RE::hkTransformf&>(bodyA.transformCol0), reinterpret_cast<const RE::hkTransformf&>(bodyB.transformCol0), pivot);
            RE::hknpConstraintCinfo info{};
            info.constraintData = data;
            info.bodyIdA = before.value;
            info.bodyIdB = _chain[i].body.value;
            std::uint32_t id = NO_CONSTRAINT;
            havok.CreateConstraint(&id, info);
            data->RemoveReference();
            if (id == NO_CONSTRAINT) {
                return "a joint didn't come into the world";
            }
            _joints.push_back(id);
            const std::scoped_lock lock{ g_watched.lock };
            g_watched.joints.push_back({ .bodyA = before, .bodyB = _chain[i].body, .pointA = inBody(bodyA, pivot), .pointB = inBody(bodyB, pivot) });
        }
        return {};
    }

    /**
     * Moves the grab spring's target along an upright circle, by the game's time: a hand that carries something evenly.
     */
    void PhysicsScene::carry()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!_springMade || player->grabSprings.empty()) {
            return;
        }
        const auto angle = static_cast<float>(_carried / CIRCLE_TIME * 2.0 * std::numbers::pi);
        const RE::NiPoint3 right{ std::cos(_heading), -std::sin(_heading), 0.0F };
        auto target = _held.front().start + right * (std::sin(angle) * CIRCLE);
        target.z += (1.0F - std::cos(angle)) * CIRCLE;
        auto place = RE::NI_TO_HK<RE::hkVector4f>(target);
        player->grabSprings.front()->SetWorldPosition(place);
    }

    /**
     * Has the player jump every two seconds of game time, by the actor's own height.
     */
    void PhysicsScene::jump()
    {
        constexpr double EVERY = 2.0;
        if (_parts.jumps && _carried >= _jumpsAt) {
            _jumpsAt = _carried + EVERY;
            RE::PlayerCharacter::GetSingleton()->Jump(0.0F);
        }
    }

    void PhysicsScene::fail(std::string problem)
    {
        _state = State::Failed;
        _problem = std::move(problem);
    }

    /**
     * A place from where the player stood and looked when the scene was built, in game units.
     */
    RE::NiPoint3 PhysicsScene::ahead(const float forward, const float right, const float up) const
    {
        const float sine = std::sin(_heading);
        const float cosine = std::cos(_heading);
        return _origin + RE::NiPoint3{ sine * forward + cosine * right, cosine * forward - sine * right, up };
    }
}
