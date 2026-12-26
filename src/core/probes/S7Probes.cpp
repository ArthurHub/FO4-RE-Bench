// Slice S7: Havok's keyframed bodies, signals and events, physics systems, streams and the visual debugger. The probes that need
// a body place a stimpak of their own and delete it again, and every function they subscribe is unsubscribed.

#include <array>
#include <atomic>
#include <thread>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr std::uint32_t STIMPAK = 0x23736;
        constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;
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
            return std::format("{:.3f} {:.3f} {:.3f}", v.x, v.y, v.z);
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

            RE::bhkNPCollisionObject* collision = nullptr;
            RE::bhkWorld* world = nullptr;
            RE::hknpBSWorld* havok = nullptr;
            RE::hknpBodyId id{ NO_BODY };
        };

        /**
         * Places the stimpak in front of the player on the first call, then waits for its body. Nothing while it waits; an
         * error text, or an empty one once the body is there. The pointers are read anew each frame.
         */
        std::optional<std::string> findBody(Context& ctx, PlacedBody& placed)
        {
            if (ctx.step() == 0) {
                constexpr float DISTANCE = 120.0f;
                constexpr float HEIGHT = 110.0f;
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
            const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* root = reference ? reference->Get3D() : nullptr;
            placed.world = playerWorld();
            placed.havok = RE::hknpBSWorld::FromBhkWorld(placed.world);
            placed.collision = root ? RE::bhkUtilFunctions::FindFirstCollisionObject(root) : nullptr;
            placed.id = placed.collision ? placed.collision->GetBodyId() : RE::hknpBodyId{ NO_BODY };
            if (placed.havok && placed.id.value != NO_BODY && placed.world->IsBodyAdded(placed.id)) {
                ++placed.since;
                return "";
            }
            if (++placed.waited > PLACING_FRAMES) {
                return std::format("no body after {} frames: 3D {}, collision object {}, body ID {:X}",
                    PLACING_FRAMES,
                    className(root),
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
            return outcome;
        }

        /**
         * What the keyframing probe has measured so far.
         */
        struct Keyframed : PlacedBody
        {
            RE::hkVector4f held;
            float released = 0.0f;
        };

        /**
         * A falling body is keyframed and stays where it is, then gets a mass again and falls on.
         */
        Step holdInTheAir(Context& ctx, Keyframed& placed)
        {
            constexpr std::uint32_t HELD_FRAMES = 45;
            constexpr std::uint32_t FALLING_FRAMES = 12;
            auto& havok = *placed.havok;
            if (placed.since == 1) {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                havok.SetBodyKeyframed(placed.id);
                havok.SetBodyVelocity(placed.id, {}, {});
                const auto& body = havok.bodyManager.bodies[static_cast<std::int32_t>(placed.id.value)];
                const auto& motion = *havok.GetBodyMotion(placed.id);
                placed.held = motion.position;
                ctx.note("held at", text(placed.held));
                ctx.note("flags", std::format("{:08X}", body.flags));
                if (!RE::IsBodyKeyframed(body) || motion.packedInverseInertia[3] != 0) {
                    return Step::fail("the body isn't keyframed, or its mass isn't infinite");
                }
                return Step::next();
            }
            if (placed.since <= HELD_FRAMES) {
                const RE::hknpBSWorld::ReadLock lock{ havok };
                const auto& now = havok.GetBodyMotion(placed.id)->position;
                if (!isClose(now.x, placed.held.x, 0.002f) || !isClose(now.y, placed.held.y, 0.002f) || !isClose(now.z, placed.held.z, 0.002f)) {
                    return Step::fail(std::format("after {} frames the keyframed body is at {}", placed.since - 1, text(now)));
                }
                return Step::next();
            }
            if (placed.since == HELD_FRAMES + 1) {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                havok.SetBodyMass(placed.id, 1.0f);
                havok.ActivateBody(placed.id);
                const auto& body = havok.bodyManager.bodies[static_cast<std::int32_t>(placed.id.value)];
                return RE::IsBodyKeyframed(body) ? Step::fail("the body is still keyframed with a mass of 1") : Step::next();
            }
            if (placed.since < HELD_FRAMES + FALLING_FRAMES) {
                return Step::next();
            }
            const RE::hknpBSWorld::ReadLock lock{ havok };
            const float fallen = placed.held.z - havok.GetBodyMotion(placed.id)->position.z;
            ctx.note("fell after its release", std::format("{:.3f}", fallen));
            return fallen > 0.01f ? Step::pass(std::format("held for {} frames", HELD_FRAMES)) : Step::fail("the released body doesn't fall");
        }

        // What the subscribed functions saw. They run on the physics' threads, so they only count.
        std::atomic<std::uint32_t> _watchedBody = NO_BODY;
        std::atomic<RE::hknpWorld*> _watchedWorld = nullptr;
        std::atomic<std::uint32_t> _contactsStarted = 0;
        std::atomic<std::uint32_t> _contactsOther = 0;
        std::atomic<std::uint32_t> _contactsWrong = 0;
        std::atomic<std::uint32_t> _memberContacts = 0;
        std::atomic<std::uint32_t> _manifolds = 0;
        std::atomic<float> _strongestImpulse = 0.0f;
        std::atomic<std::uint32_t> _bodyChanges = 0;
        std::atomic<std::uint32_t> _steps = 0;

        void resetCounters()
        {
            for (auto* counter : { &_contactsStarted, &_contactsOther, &_contactsWrong, &_memberContacts, &_manifolds, &_bodyChanges, &_steps }) {
                counter->store(0);
            }
            _strongestImpulse = 0.0f;
        }

        void onContact(const RE::hknpEventHandlerInput& input, const RE::hknpEvent& event)
        {
            const auto& contact = static_cast<const RE::hknpContactImpulseEvent&>(event);
            const std::uint32_t watched = _watchedBody.load();
            if (input.world != _watchedWorld.load() || event.size != sizeof(contact) || event.eventType != RE::hknpEventType::kContactImpulse || input.bodyIndex > 1 ||
                contact.bodyIds[input.bodyIndex].value != watched || contact.bodyIds[1 - input.bodyIndex].value == watched) {
                ++_contactsWrong;
                return;
            }
            if (contact.status == RE::hknpContactImpulseEvent::Status::kStarted) {
                ++_contactsStarted;
            } else {
                ++_contactsOther;
            }
            for (const float impulse : contact.contactImpulses) {
                if (std::isfinite(impulse) && impulse > _strongestImpulse.load()) {
                    _strongestImpulse = impulse;
                }
            }
        }

        struct ContactListener
        {
            void onContact(const RE::hknpEventHandlerInput&, const RE::hknpEvent&)
            {
                ++_memberContacts;
            }
        };

        ContactListener _listener;

        void onManifold(const RE::hknpEventHandlerInput& input, const RE::hknpEvent& event)
        {
            const auto& manifold = static_cast<const RE::hknpManifoldStatusEvent&>(event);
            if (event.size == sizeof(manifold) && event.eventType == RE::hknpEventType::kManifoldStatus && input.bodyIndex <= 1 &&
                manifold.bodyIds[input.bodyIndex].value == _watchedBody.load() && manifold.status == RE::hknpManifoldStatusEvent::Status::kCreated) {
                ++_manifolds;
            }
        }

        struct Dropped : PlacedBody
        {
            std::uint32_t subscribedAt = 0;
            std::uint32_t unsubscribedAt = 0;
            std::uint32_t contactsThen = 0;
        };

        /**
         * Subscribes to the contacts of the falling stimpak, sees it hit the floor, unsubscribes, and drops it again unheard.
         */
        Step hearContacts(Context& ctx, Dropped& placed)
        {
            constexpr std::uint32_t LANDING_FRAMES = 400;
            constexpr std::uint32_t QUIET_FRAMES = 150;
            constexpr auto RAISE =
                std::to_underlying(RE::hknpCollisionFlagsEnum::kRaiseContactImpulseEvents) | std::to_underlying(RE::hknpCollisionFlagsEnum::kRaiseManifoldStatusEvents);
            auto& havok = *placed.havok;
            if (placed.subscribedAt == 0) {
                resetCounters();
                _watchedBody = placed.id.value;
                _watchedWorld = &havok;
                placed.subscribedAt = placed.since;
                const RE::hknpBSWorld::WriteLock lock{ havok };
                ctx.note("flags before", std::format("{:08X}", havok.bodyManager.bodies[static_cast<std::int32_t>(placed.id.value)].flags));
                havok.EnableBodyFlags(placed.id, RAISE, std::to_underlying(RE::hknpWorld::RebuildCachesMode::kRebuild));
                // each call may move the signals, so none is kept
                havok.GetEventSignalForBody(RE::hknpEventType::kContactImpulse, placed.id)->Subscribe(&onContact);
                havok.GetEventSignalForBody(RE::hknpEventType::kContactImpulse, placed.id)->Subscribe(&_listener, &ContactListener::onContact);
                havok.GetEventSignalForBody(RE::hknpEventType::kManifoldStatus, placed.id)->Subscribe(&onManifold);
                return Step::next();
            }
            if (placed.unsubscribedAt == 0) {
                const bool landed = _contactsStarted > 0 && _memberContacts > 0 && _manifolds > 0 && placed.since > placed.subscribedAt + 60;
                if (!landed && placed.since < placed.subscribedAt + LANDING_FRAMES) {
                    return Step::next();
                }
                placed.unsubscribedAt = placed.since;
                const RE::hknpBSWorld::WriteLock lock{ havok };
                const bool function = havok.GetEventSignalForBody(RE::hknpEventType::kContactImpulse, placed.id)->Unsubscribe(&onContact);
                const bool member = havok.GetEventSignalForBody(RE::hknpEventType::kContactImpulse, placed.id)->Unsubscribe(&_listener, &ContactListener::onContact);
                const bool manifold = havok.GetEventSignalForBody(RE::hknpEventType::kManifoldStatus, placed.id)->Unsubscribe(&onManifold);
                const bool again = havok.GetEventSignalForBody(RE::hknpEventType::kContactImpulse, placed.id)->Unsubscribe(&onContact);
                placed.contactsThen = _contactsStarted + _contactsOther + _memberContacts + _manifolds;
                ctx.note("contacts",
                    std::format("{} started, {} other, {} by the member function, {} manifolds, {} wrong",
                        _contactsStarted.load(),
                        _contactsOther.load(),
                        _memberContacts.load(),
                        _manifolds.load(),
                        _contactsWrong.load()));
                ctx.note("strongest impulse", std::format("{:.4f}", _strongestImpulse.load()));
                if (!function || !member || !manifold || again) {
                    return Step::fail(std::format("Unsubscribe answers {}, {}, {}, and {} the second time", function, member, manifold, again));
                }
                if (!landed) {
                    return Step::fail("the stimpak fell without a contact event");
                }
                if (_contactsWrong > 0 || _memberContacts != _contactsStarted + _contactsOther || _strongestImpulse <= 0.0f) {
                    return Step::fail("a contact event doesn't read right");
                }
                // up again, for the contacts nobody hears
                havok.ActivateBody(placed.id);
                havok.SetBodyVelocity(placed.id, { 0.0f, 0.0f, 3.0f }, {});
                return Step::next();
            }
            if (placed.since < placed.unsubscribedAt + QUIET_FRAMES) {
                return Step::next();
            }
            return _contactsStarted + _contactsOther + _memberContacts + _manifolds == placed.contactsThen ? Step::pass() : Step::fail("an unsubscribed function was called");
        }

        /**
         * Runs a check on a placed stimpak each frame from the one its body is there, until it has an answer.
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
            Step answer = check(ctx, placed);
            return answer.outcome == Step::Outcome::Next ? answer : finish(ctx, placed, std::move(answer));
        }

        void onBodyChanged(RE::hknpWorld* world, const RE::hknpBodyId id)
        {
            if (world == _watchedWorld.load() && id.value == _watchedBody.load()) {
                ++_bodyChanges;
            }
        }

        void onPreCollide(RE::hknpWorld* world, const RE::hknpStepInput&)
        {
            if (world == _watchedWorld.load()) {
                ++_steps;
            }
        }

        struct Watched : PlacedBody
        {
            bool subscribed = false;
        };

        /**
         * The world's own signals: one a setter fires at once, one each physics step fires, one fired by the probe.
         */
        Step hearWorld(Context& ctx, Watched& placed)
        {
            auto& havok = *placed.havok;
            if (!placed.subscribed) {
                placed.subscribed = true;
                resetCounters();
                _watchedBody = placed.id.value;
                _watchedWorld = &havok;
                const RE::hknpBSWorld::WriteLock lock{ havok };
                havok.signals.bodyChanged.Subscribe(&onBodyChanged);
                havok.signals.preCollide.Subscribe(&onPreCollide);
                havok.SetBodyLinearVelocity(placed.id, { 0.0f, 0.0f, 0.5f });
                ctx.note("changes after one setter", std::to_string(_bodyChanges.load()));
                return Step::next();
            }
            if (placed.since < 30) {
                return Step::next();
            }
            const RE::hknpBSWorld::WriteLock lock{ havok };
            const std::uint32_t changes = _bodyChanges;
            havok.signals.bodyChanged.Fire(&havok, placed.id);
            const std::uint32_t fired = _bodyChanges - changes;
            const bool body = havok.signals.bodyChanged.Unsubscribe(&onBodyChanged);
            const bool step = havok.signals.preCollide.Unsubscribe(&onPreCollide);
            havok.signals.bodyChanged.Fire(&havok, placed.id);
            ctx.note("steps in 30 frames", std::to_string(_steps.load()));
            if (!body || !step) {
                return Step::fail("a function wasn't there to unsubscribe");
            }
            if (changes == 0 || _steps == 0) {
                return Step::fail(std::format("{} body changes and {} steps heard", changes, _steps.load()));
            }
            return fired == 1 && _bodyChanges == changes + 1 ? Step::pass() : Step::fail("Fire didn't call the function exactly once");
        }

        /**
         * What the physics system probe has done so far.
         */
        struct Moved : PlacedBody
        {
            std::uint32_t times = 0; // the body left the world
        };

        Step checkSystem(Context& ctx, const PlacedBody& placed);

        /**
         * Takes the stimpak's bodies out of the world and puts them back, by each of the three ways. findBody waits until
         * they are back, which may take until the next physics step.
         */
        Step moveSystem(Context& ctx, Moved& placed)
        {
            auto* system = placed.collision->GetPhysicsSystem();
            if (placed.times == 0) {
                if (auto checked = checkSystem(ctx, placed); checked.outcome != Step::Outcome::Pass) {
                    return checked;
                }
            } else if (placed.times == 3) {
                return Step::pass();
            }
            auto& instance = *system->GetInstance();
            const std::uint32_t way = placed.times++;
            constexpr std::array<std::string_view, 3> WAYS{ "bhkPhysicsSystem", "bhkWorld", "hknpPhysicsSystem" };
            if (way == 0) {
                if (!system->RemoveFromWorld()) {
                    return Step::fail("RemoveFromWorld says that there is no instance");
                }
            } else if (way == 1) {
                placed.world->RemovePhysicsSystem(instance);
            } else {
                const RE::hknpBSWorld::WriteLock lock{ *placed.havok };
                instance.RemoveFromWorld();
            }
            if (placed.world->IsBodyAdded(placed.id)) {
                return Step::fail(std::format("the body is still in the world, by {}", WAYS[way]));
            }
            if (way == 0) {
                if (!system->AddToWorld()) {
                    return Step::fail("AddToWorld says that there is no instance");
                }
            } else if (way == 1) {
                placed.world->AddPhysicsSystem(instance, true);
            } else {
                const RE::hknpBSWorld::WriteLock lock{ *placed.havok };
                instance.AddToWorld(RE::hknpWorld::AdditionMode::kAddBodyNow, false);
            }
            ctx.note(std::format("back at once by {}", WAYS[way]), placed.world->IsBodyAdded(placed.id) ? "yes" : "no");
            return Step::next();
        }

        /**
         * The stimpak's physics system, its instance and its data describe the same bodies, and a system can be made on the data.
         */
        Step checkSystem(Context& ctx, const PlacedBody& placed)
        {
            auto* system = placed.collision->GetPhysicsSystem();
            auto* instance = system ? system->GetInstance() : nullptr;
            ctx.note("classes", std::format("{}, {}, {}", className(system), className(instance), system ? className(system->data) : ""));
            if (className(system) != "bhkPhysicsSystem" || className(instance) != "hknpPhysicsSystem" || className(system->data) != "hknpPhysicsSystemData") {
                return Step::fail("an object is of another class");
            }
            const auto& data = *system->data;
            ctx.note("data",
                std::format("{} materials, {} motion properties, {} motions, {} bodies, {} constraints, {} objects, name {}",
                    data.materials.size(),
                    data.motionProperties.size(),
                    data.motionCinfos.size(),
                    data.bodyCinfos.size(),
                    data.constraintCinfos.size(),
                    data.referencedObjects.size(),
                    data.name.c_str() ? data.name.c_str() : "-"));
            RE::hknpBodyId first{ NO_BODY };
            system->GetBodyId(&first, 0);
            if (static_cast<const void*>(instance->world.get()) != placed.havok || static_cast<const void*>(instance->data.get()) != system->data ||
                !system->HasInstanceInWorld(*placed.world)) {
                return Step::fail("the instance has another world or other data");
            }
            if (system->GetNumBodies() != static_cast<std::uint32_t>(data.bodyCinfos.size()) || instance->bodyIds.size() != data.bodyCinfos.size() || instance->bodyIds.empty() ||
                first.value != placed.id.value || instance->bodyIds[0].value != placed.id.value) {
                return Step::fail("the bodies of the instance, the data and the collision object differ");
            }
            if (!system->ContainsBodyId(placed.id) || system->ContainsBodyId({ NO_BODY - 1 })) {
                return Step::fail("ContainsBodyId is wrong");
            }
            if (!className(data.bodyCinfos[0].shape).starts_with("hknp")) {
                return Step::fail("the first body's creation info has no shape");
            }
            if (!data.materials.empty() && system->GetMaterialCinfo(0) != data.materials.data()) {
                return Step::fail("GetMaterialCinfo isn't the data's first material");
            }
            RE::hknpMotionCinfo motion;
            motion.InitializeAsKeyFramed(&data.bodyCinfos[0], 1);
            ctx.note("center of mass", text(motion.centerOfMassWorld));
            if (motion.inverseMass > 0.0f || motion.motionPropertiesId.value != std::to_underlying(RE::hknpMotionPropertiesId::Preset::KEYFRAMED) ||
                lengthOf(motion.inverseInertiaLocal) > 0.0f || lengthOf(motion.centerOfMassWorld - data.bodyCinfos[0].position) > 1.0f) {
                return Step::fail("InitializeAsKeyFramed doesn't make a keyframed motion at the body");
            }

            // a system of the probe's own on the same data, never put into a world
            const auto* counted = reinterpret_cast<const RE::hkReferencedObject*>(system->data);
            const auto before = counted->GetReferenceCount();
            const int one = counted->GetMemorySize() != 0 ? 1 : 0; // data that was loaded in one piece isn't counted
            ctx.note("data's count", std::format("{}, memory size {:X}", before, counted->GetMemorySize()));
            {
                const RE::NiPointer<RE::bhkPhysicsSystem> own(new RE::bhkPhysicsSystem(*system->data));
                if (className(own.get()) != "bhkPhysicsSystem" || own->data != system->data || own->instance || own->GetNumBodies() != system->GetNumBodies() ||
                    own->RemoveFromWorld() || counted->GetReferenceCount() != before + one) {
                    return Step::fail("a system made by the probe is wrong");
                }
            }
            if (counted->GetReferenceCount() != before) {
                return Step::fail("the probe's own system kept its reference on the data");
            }
            auto* empty = RE::hknpPhysicsSystemData::Create();
            if (className(empty) != "hknpPhysicsSystemData" || !empty->bodyCinfos.empty() || !empty->constraintCinfos.empty() || !empty->name.empty()) {
                return Step::fail("Create doesn't make empty data");
            }
            {
                // an unscaled clone shares the data, and lets go of what it had
                const RE::NiPointer<RE::bhkPhysicsSystem> clone(new RE::bhkPhysicsSystem(*empty));
                reinterpret_cast<const RE::hkReferencedObject*>(empty)->RemoveReference();
                RE::NiCloningProcess cloning;
                system->CopyMembers(clone.get(), cloning);
                if (clone->data != system->data || clone->instance || counted->GetReferenceCount() != before + one) {
                    return Step::fail("CopyMembers doesn't share the data");
                }
            }
            {
                RE::BSScrapArray<std::uint32_t> indices;
                indices.push_back(0);
                const RE::NiPointer<RE::bhkPhysicsSystem> unique(system->CreateUniqueSystem(indices));
                if (className(unique.get()) != "bhkPhysicsSystem" || unique->data == system->data || unique->GetNumBodies() != 1 ||
                    unique->data->bodyCinfos[0].shape != data.bodyCinfos[0].shape) {
                    return Step::fail("CreateUniqueSystem doesn't make a system of the first body");
                }
            }
            return Step::pass();
        }

        /**
         * Collects what is written to it.
         */
        struct CollectingWriter final : RE::hkStreamWriter
        {
            explicit CollectingWriter(bool& deleted)
                : _deleted(deleted)
            {}

            CollectingWriter(const CollectingWriter&) = delete;
            CollectingWriter& operator=(const CollectingWriter&) = delete;

            ~CollectingWriter() override
            {
                _deleted = true;
            }

            RE::hkBool IsOk() const override
            {
                return true;
            }

            std::int32_t Write(const void* buffer, const std::int32_t numBytes) override
            {
                const auto* from = static_cast<const std::uint8_t*>(buffer);
                bytes.insert(bytes.end(), from, from + numBytes);
                return numBytes;
            }

            std::vector<std::uint8_t> bytes;

        private:
            bool& _deleted;
        };

        /**
         * The engine's archives count a writer of the probe's own and ask its virtual functions.
         */
        Step checkArchives(Context& ctx)
        {
            bool deleted = false;
            auto* writer = new CollectingWriter(deleted);
            {
                const RE::hkOArchive archive(writer, true);
                ctx.note("archive", std::format("{}, {} references", className(&archive), writer->GetReferenceCount()));
                if (className(&archive) != "hkOArchive" || archive.writer.get() != writer || !archive.byteSwap || writer->GetReferenceCount() != 2 || !archive.IsOk()) {
                    return Step::fail("hkOArchive's constructor and its fields don't agree");
                }
            }
            {
                // this writer says that it has no buffer, so the stream puts the engine's own in front of it
                const RE::hkDisplaySerializeOStream stream(writer);
                ctx.note("display stream", std::format("{} on a {}", className(&stream), className(stream.writer.get())));
                if (className(&stream) != "hkDisplaySerializeOStream" || className(stream.writer.get()) != "hkBufferedStreamWriter" || !stream.writer->IsBuffered() ||
                    !stream.IsOk()) {
                    return Step::fail("the display stream has another writer");
                }
                constexpr std::array<std::uint8_t, 5> SENT{ 1, 2, 3, 4, 5 };
                const auto written = stream.writer->Write(SENT.data(), 5);
                const std::size_t early = writer->bytes.size();
                stream.writer->Flush();
                ctx.note("written", std::format("{} bytes, {} of them before Flush and {} after", written, early, writer->bytes.size()));
                if (written != 5 || early != 0 || !std::ranges::equal(writer->bytes, SENT)) {
                    return Step::fail("the bytes don't come through the buffer");
                }
            }
            const auto references = writer->GetReferenceCount();
            writer->RemoveReference();
            return references == 1 && deleted ? Step::pass() : Step::fail(std::format("the archives left {} references", references));
        }

        /**
         * A context of the probe's own, which counts the calls.
         */
        struct ProbeContext final : RE::hkProcessContext
        {
            const char* GetType() override
            {
                return "REBench";
            }

            void SetOwner(RE::hkVisualDebugger* newOwner) override
            {
                ++owners;
                hkProcessContext::SetOwner(newOwner);
            }

            std::uint32_t owners = 0;
        };

        /**
         * Makes a visual debugger and a process and deletes them again. It never opens a port.
         */
        Step checkVisualDebugger(Context& ctx)
        {
            auto* registry = RE::hkVtableClassRegistry::GetSingleton();
            auto* factory = RE::hkProcessFactory::GetSingleton();
            ctx.note("singletons", std::format("{}, {}", className(registry), className(factory)));
            if (className(registry) != "hkVtableClassRegistry" || className(factory) != "hkProcessFactory") {
                return Step::fail("a singleton is another object");
            }
            ProbeContext first;
            ProbeContext second;
            RE::hkArray<RE::hkProcessContext*> contexts;
            contexts.push_back(&first);
            const auto references = registry->GetReferenceCount();
            auto* debugger = RE::hkVisualDebugger::Create(contexts, registry);
            contexts.clear_and_deallocate();
            if (className(debugger) != "hkVisualDebugger") {
                return Step::fail("Create doesn't make a hkVisualDebugger");
            }
            const std::int32_t defaults = debugger->defaultProcesses.size();
            debugger->AddContext(&second);
            debugger->AddDefaultProcess("REBench");
            const auto& last = debugger->defaultProcesses.back();
            ctx.note("default processes", std::format("{} and {}", defaults, last.c_str() ? last.c_str() : "-"));
            const bool right = debugger->contexts.size() == 2 && debugger->contexts[0] == &first && debugger->contexts[1] == &second && first.owners == 1 && second.owners == 1 &&
                               second.owner == debugger && debugger->defaultProcesses.size() == defaults + 1 && std::string_view(last.c_str()) == "REBench" && !debugger->server &&
                               debugger->clients.empty() && debugger->classRegistry == registry && debugger->overrideFrameTimeIfZero;
            debugger->Shutdown(); // with no port open and no client it has nothing to do
            debugger->RemoveReference();
            if (!right) {
                return Step::fail("the visual debugger's fields aren't what it was given");
            }
            if (registry->GetReferenceCount() != references) {
                return Step::fail("the visual debugger didn't give the registry back");
            }

            // making a visual debugger registers the engine's processes
            std::string names;
            for (const auto& entry : factory->entries) {
                names += std::format("{}{} {}", names.empty() ? "" : ", ", entry.name.c_str() ? entry.name.c_str() : "-", entry.tag);
            }
            ctx.note("processes", names);
            if (factory->entries.empty() || !factory->entries[0].function) {
                return Step::fail("no process is registered");
            }
            RE::hkArray<RE::hkProcessContext*> none;
            if (factory->Create("REBench: no such process", none)) {
                return Step::fail("Create makes a process for an unknown name");
            }
            return Step::pass();
        }

        /**
         * The small ones: the motion's creation info, the processor and the thread's timers.
         */
        Step checkHelpers(Context& ctx)
        {
            RE::hknpMotionCinfo motion;
            if (motion.motionPropertiesId.value != 0xFFFF || !motion.enableDeactivation || !isClose(motion.inverseMass, 1.0f, 1e-6f) || !isClose(motion.massFactor, 1.0f, 1e-6f) ||
                !isClose(motion.orientation.vec.w, 1.0f, 1e-6f)) {
                return Step::fail("a new motion's creation info isn't the dynamic default");
            }

            const std::int32_t cores = RE::hkHardwareInfo::CalcNumHardwareThreads();
            const auto threads = static_cast<std::int32_t>(std::thread::hardware_concurrency());
            ctx.note("processor", std::format("{} by Havok, {} threads", cores, threads));
            if (cores < 1 || cores > threads) {
                return Step::fail("CalcNumHardwareThreads isn't a number of cores");
            }

            auto* timers = RE::hkMonitorStream::GetInstancePtr();
            ctx.note("timers",
                timers ? std::format("{} bytes, on the heap {}", timers->capacity.val() - timers->start.val(), timers->isBufferAllocatedOnTheHeap.b) : "none on this thread");
            if (!timers) {
                return Step::fail("the game thread has no hkMonitorStream");
            }
            if (*timers->start) {
                return Step::pass("the timers have a buffer already, which is left alone");
            }
            constexpr std::int32_t SIZE = 0x1000;
            timers->Resize(SIZE);
            const bool sized = *timers->start && *timers->end == *timers->start && *timers->capacity - *timers->start >= SIZE &&
                               *timers->capacity - *timers->capacityMinus32 == 32 && timers->isBufferAllocatedOnTheHeap;
            timers->Clear();
            return sized && !*timers->start && !timers->isBufferAllocatedOnTheHeap ? Step::pass() : Step::fail("Resize and Clear don't give and take the buffer");
        }
    }

    // SetBodyKeyframed, by what a body does without it: fall
    REBENCH_PROBE("S7", "keyframed-body", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "a placed stimpak is keyframed in the air and holds its place, then falls again once it has a mass",
        },
        [](Context& ctx) -> Step {
            return withBody(ctx, ctx.state<Keyframed>(), &holdInTheAir);
        });

    // The contact impulse event of one body, by the floor it falls on
    REBENCH_PROBE("S7", "contact-signal", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "a function and a member function hear the contacts of a placed stimpak that falls, and nothing more once unsubscribed",
        },
        [](Context& ctx) -> Step {
            return withBody(ctx, ctx.state<Dropped>(), &hearContacts);
        });

    REBENCH_PROBE("S7", "world-signals", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "hknpWorldSignals' bodyChanged hears a setter and Fire, preCollide the physics steps, and neither anything once unsubscribed",
        },
        [](Context& ctx) -> Step {
            return withBody(ctx, ctx.state<Watched>(), &hearWorld);
        });

    REBENCH_PROBE("S7", "physics-system", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "a placed stimpak's physics system, its instance and its data describe the same body, and take it out of the simulation and back",
        },
        [](Context& ctx) -> Step {
            return withBody(ctx, ctx.state<Moved>(), &moveSystem);
        });

    REBENCH_PROBE("S7", "archives", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "hkOArchive and hkDisplaySerializeOStream take a writer of the probe's own, pass bytes on to it and release it",
        },
        [](Context& ctx) -> Step {
            return checkArchives(ctx);
        });

    REBENCH_PROBE("S7", "visual-debugger", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "a hkVisualDebugger is made with the probe's contexts and deleted again, without a port; the process factory and the class registry are there",
        },
        [](Context& ctx) -> Step {
            return checkVisualDebugger(ctx);
        });

    REBENCH_PROBE("S7", "havok-helpers", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "hknpMotionCinfo's defaults, the processor's cores, and the thread's hkMonitorStream with a buffer and without",
        },
        [](Context& ctx) -> Step {
            return checkHelpers(ctx);
        });
}
