// The VR: checked sweep, area actors (references, task queue, camera): the task queue's jobs observed where they land (a
// node off its parent, a body's collision filter, a settler's health, the player's model flag, an inventory event, the
// task dispatcher's own calls), a dismembered settler's limb records, quest aliases, the camera's override and pitch.
// Every probe places what it changes and deletes it again; the camera and the player's model are set back.

#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <limits>
#include <numbers>

#include "core/common/CallSiteHook.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_actors
{
    namespace
    {
        constexpr std::uint32_t STIMPAK = 0x23736;
        constexpr std::uint32_t SETTLER = 0x20593; // WorkshopNPC
        constexpr std::uint32_t PISTOL = 0x4822; // 10mm pistol
        constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t SETTLING_FRAMES = 30;
        // a queued task runs at once on the main thread, else on the next pump: a few frames are plenty
        constexpr std::uint32_t TASK_FRAMES = 10;

        std::string refs_className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no RTTI" : "null";
        }

        bool refs_isClose(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right)
        {
            return std::abs(a_left.x - a_right.x) < 0.01f && std::abs(a_left.y - a_right.y) < 0.01f && std::abs(a_left.z - a_right.z) < 0.01f;
        }

        RE::NiPoint3 refs_inFront(const float a_distance, const float a_height)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            auto position = player.data.location;
            position.x += std::sin(player.data.angle.z) * a_distance;
            position.y += std::cos(player.data.angle.z) * a_distance;
            position.z += a_height;
            return position;
        }

        /**
         * What the game's own condition function answers for a_subject with one integer parameter; NaN without it.
         */
        float refs_askCondition(const std::string_view a_name, RE::TESObjectREFR* a_subject, const std::uintptr_t a_param)
        {
            for (const auto& function : RE::SCRIPT_FUNCTION::GetScriptFunctions()) {
                if (function.functionName && a_name == function.functionName && function.conditionFunction) {
                    RE::ConditionCheckParams params;
                    params.actionRef = a_subject;
                    float answer = std::numeric_limits<float>::quiet_NaN();
                    function.conditionFunction(params, reinterpret_cast<void*>(a_param), reinterpret_cast<void*>(a_param), answer);
                    return answer;
                }
            }
            return std::numeric_limits<float>::quiet_NaN();
        }

        // ---- a placed stimpak with its Havok body (as the round-1 havok draft places it) ----

        /**
         * The stimpak a probe placed, with what Havok has of it once its 3D is loaded.
         */
        struct PlacedBody
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0;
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
        std::optional<std::string> refs_findBody(Context& ctx, PlacedBody& placed)
        {
            if (ctx.step() == 0) {
                auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                if (!object) {
                    return "there is no stimpak";
                }
                placed.handle = f4cf::game::placeInWorld(*object, refs_inFront(120.0f, 60.0f), 0.0f);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the stimpak wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            placed.reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            placed.world = cell ? cell->GetbhkWorld() : nullptr;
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
                return std::format("no body after {} frames: 3D {}, collision object {}", PLACING_FRAMES, refs_className(placed.root), refs_className(placed.collision));
            }
            return std::nullopt;
        }

        /**
         * Deletes the placed stimpak and answers with the probe's outcome.
         */
        Step refs_finishBody(Context& ctx, PlacedBody& placed, Step outcome)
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
         * A probe on a placed stimpak: check runs each frame from the one its body is there, and answers when it is done.
         */
        template <class Check>
        Step refs_withBody(Context& ctx, PlacedBody& placed, Check check)
        {
            const auto found = refs_findBody(ctx, placed);
            if (!found) {
                return Step::next();
            }
            if (!found->empty()) {
                return refs_finishBody(ctx, placed, Step::fail(*found));
            }
            Step answer = check();
            return answer.outcome == Step::Outcome::Next ? answer : refs_finishBody(ctx, placed, std::move(answer));
        }

        // ---- a placed settler (as S23 places it) ----

        /**
         * The settler a probe placed, once its AI and 3D are there.
         */
        struct PlacedActor
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            RE::Actor* actor = nullptr;
        };

        /**
         * Places the settler on the first call, then waits for its 3D, biped and process. Null while it waits; "" once
         * ready; else an error.
         */
        std::optional<std::string> refs_findActor(Context& ctx, PlacedActor& placed)
        {
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                if (!base) {
                    return "there is no settler";
                }
                const auto heading = RE::PlayerCharacter::GetSingleton()->data.angle.z + std::numbers::pi_v<float>;
                placed.handle = f4cf::game::placeInWorld(*base, refs_inFront(250.0f, 0.0f), heading);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the settler wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            placed.actor = reference ? reference->As<RE::Actor>() : nullptr;
            const auto* process = placed.actor ? placed.actor->currentProcess : nullptr;
            if (process && process->high && process->middleHigh && placed.actor->Get3D() && placed.actor->biped) {
                return "";
            }
            if (++placed.waited > PLACING_FRAMES) {
                return "the settler's AI never ran";
            }
            return std::nullopt;
        }

        /**
         * Deletes the settler and answers with the probe's outcome.
         */
        Step refs_finishActor(Context& ctx, PlacedActor& placed, Step outcome)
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
         * A probe on a placed settler: check runs each frame from the one it is ready, and answers when it is done.
         */
        template <class Check>
        Step refs_withActor(Context& ctx, PlacedActor& placed, Check check)
        {
            const auto found = refs_findActor(ctx, placed);
            if (!found) {
                return Step::next();
            }
            if (!found->empty()) {
                return refs_finishActor(ctx, placed, Step::fail(*found));
            }
            Step answer = check();
            return answer.outcome == Step::Outcome::Next ? answer : refs_finishActor(ctx, placed, std::move(answer));
        }

        // ---- call hooks on the engine's own calls, which forward to the original and record what they were given ----

        /**
         * Writes a hook on a_site's call (once per site and session) and gives the original callee, 0 when the runtime
         * has no such call or something else is in the way (the framework's log says what).
         */
        template <class Fn>
        Fn* refs_hookCall(const RE::HookSites::CallSite& a_site, Fn* a_hook, const std::string_view a_name)
        {
            return reinterpret_cast<Fn*>(f4cf::common::writeCallHook(a_site.address(), a_site.callee(), reinterpret_cast<std::uintptr_t>(a_hook), a_name));
        }

        // TaskQueueInterface::TaskUnpackFunc's calls of BGSWaterCollisionManager::PlaySplashEffects (task 0x24) and
        // TESWaterSystem::AddRipple (task 0x25), found by their E8 on each runtime (VR 0xDB211F, 0xDB2163)
        constexpr RE::HookSites::CallSite SPLASH_SITE{ REL::VariantID(1546751, 2229323, 0xDB0E00),
            REL::VariantOffset(0x12A4, 0x125F, 0x131F),
            REL::VariantID(954961, 2213848, 0x7C4CD0) };
        constexpr RE::HookSites::CallSite RIPPLE_SITE{ REL::VariantID(1546751, 2229323, 0xDB0E00),
            REL::VariantOffset(0x12E8, 0x12A3, 0x1363),
            REL::VariantID(1143423, 2213953, 0x7CEA00) };
        // Actor::RestoreDismembermentData's call of BGSDismembermentManager::QueueDismemberment(data), VR 0xDEE662;
        // 1.10.984+ by the call's place (NG 2196643 is called there, IDMatch leaves the pair manual)
        constexpr RE::HookSites::CallSite RESTORE_QUEUE_SITE{ REL::VariantID(1294595, 2230057, 0xDEE180),
            REL::VariantOffset(0x4E2, 0x4D3, 0x4E2),
            REL::VariantID(102565, 2196643, 0x293EB0) };

        struct WaterSeen
        {
            std::atomic<std::uint32_t> splashes{ 0 };
            std::atomic<std::uint32_t> ripples{ 0 };
            float splashScale = 0.0f;
            RE::NiPoint3 splashAt;
            float rippleValue = 0.0f;
            RE::NiPoint3 rippleAt;
        };

        WaterSeen g_water;

        using SplashFn = void(float, RE::NiPoint3&);
        using RippleFn = void(void*, RE::NiPoint3&, float);
        SplashFn* g_splash = nullptr;
        RippleFn* g_ripple = nullptr;

        /**
         * PlaySplashEffects(scale, position) as the task dispatcher calls it (VR 0xDB211A: xmm0 the task's +8, rdx its
         * position copy).
         */
        void refs_onSplash(const float a_scale, RE::NiPoint3& a_at)
        {
            g_water.splashScale = a_scale;
            g_water.splashAt = a_at;
            ++g_water.splashes;
            g_splash(a_scale, a_at);
        }

        /**
         * AddRipple(water system, position, value) as the task dispatcher calls it (VR 0xDB2154: rcx the water system,
         * rdx the position copy, xmm2 the task's +8).
         */
        void refs_onRipple(void* a_system, RE::NiPoint3& a_at, const float a_value)
        {
            g_water.rippleValue = a_value;
            g_water.rippleAt = a_at;
            ++g_water.ripples;
            g_ripple(a_system, a_at, a_value);
        }

        using QueueDismembermentFn = void(void*, void*);
        QueueDismembermentFn* g_queueDismemberment = nullptr;
        std::atomic<bool> g_restoreArmed{ false };
        std::atomic<std::uint32_t> g_restoreQueued{ 0 };

        /**
         * Counts RestoreDismembermentData's queued dismemberments while a probe's own call runs.
         */
        void refs_onRestoreQueue(void* a_manager, void* a_data)
        {
            if (g_restoreArmed) {
                ++g_restoreQueued;
            }
            g_queueDismemberment(a_manager, a_data);
        }

        // ---- the probes' bodies ----

        struct DetachState
        {
            PlacedBody placed;
            RE::NiPointer<RE::NiNode> node;
            std::uint32_t waited = 0;
        };

        /**
         * Hangs a node of the probe's own under the stimpak's root, queues its biped detach, and waits until the task
         * took it off: BipedAnim::RunBiped3DDetach (VR 0x1C5E90, task 0x2E) calls the parent's DetachChild.
         */
        Step refs_bipedDetach(Context& ctx, DetachState& state)
        {
            auto* root = state.placed.root ? state.placed.root->IsNode() : nullptr;
            if (!root) {
                return Step::fail(std::format("the stimpak's root is a {}, no node", refs_className(state.placed.root)));
            }
            if (!state.node) {
                state.node.reset(new RE::NiNode(0));
                root->AttachChild(state.node.get(), true);
                if (state.node->parent != root) {
                    return Step::fail("AttachChild didn't put the node under the stimpak's root");
                }
                RE::TaskQueueInterface::GetSingleton()->QueueBiped3DDetach(state.placed.reference->GetHandle(), state.node.get(), false);
            }
            bool child = false;
            for (auto& each : root->GetRuntimeData().children) {
                child = child || each.get() == state.node.get();
            }
            if (!state.node->parent && !child) {
                ctx.note("detached after frames", std::to_string(state.waited));
                return Step::pass();
            }
            if (++state.waited > TASK_FRAMES) {
                return Step::fail(std::format("the node is still under the root after {} frames (parent {}, child {})", TASK_FRAMES, state.node->parent != nullptr, child));
            }
            return Step::next();
        }

        struct LayerState
        {
            PlacedBody placed;
            std::uint32_t before = 0;
            std::uint32_t expected = 0;
            std::uint32_t waited = 0;
            bool sent = false;
        };

        std::uint32_t refs_filterOf(const PlacedBody& a_placed)
        {
            const RE::hknpBSWorld::ReadLock lock{ *a_placed.havok };
            return a_placed.havok->GetBody(a_placed.id).collisionFilterInfo;
        }

        /**
         * Queues another layer and group for the stimpak's collision and waits for its body's filter info to carry
         * them: bhkUtilFunctions::SetLayerAndGroup (VR 0x1E161A0, task 0x22) puts a non-zero layer in bits 0-6 and a
         * non-zero group in bits 16-31 (VR 0x1E17FB0).
         */
        Step refs_collisionLayer(Context& ctx, LayerState& state)
        {
            if (!state.sent) {
                state.before = refs_filterOf(state.placed);
                const std::uint32_t layer =
                    (state.before & 0x7F) == std::to_underlying(RE::COL_LAYER::kProps) ? std::to_underlying(RE::COL_LAYER::kClutter) : std::to_underlying(RE::COL_LAYER::kProps);
                std::uint32_t group = ((state.before >> 16) + 1) & 0xFFFF;
                group = group ? group : 1;
                state.expected = (group << 16) | (state.before & 0xFF80) | layer;
                RE::TaskQueueInterface::GetSingleton()->QueueHavokCollisionLayerGroupChange(state.placed.root, static_cast<RE::COL_LAYER>(layer), group);
                state.sent = true;
            }
            const auto now = refs_filterOf(state.placed);
            if (now == state.expected) {
                ctx.note("filter info", std::format("{:08X} -> {:08X} after {} frames", state.before, now, state.waited));
                return Step::pass();
            }
            if (++state.waited > TASK_FRAMES) {
                return Step::fail(std::format("the body's filter info is {:08X}, from {:08X}; the task asked for {:08X}", now, state.before, state.expected));
            }
            return Step::next();
        }

        struct CameraGroupState
        {
            PlacedBody placed;
            std::uint32_t before = 0;
            std::uint32_t old = 0;
            std::uint32_t cameraGroup = 0;
            std::uint32_t waited = 0;
            int phase = 0;
        };

        /**
         * PlayerCamera's two collision-group statics on the stimpak's body: SetReferenceCollisionGroupToCamera returns the
         * group the body had (filter info bits 16-31) and queues the camera caster's group, keeping the layer (bits 0-6);
         * RestoreReferenceCollisionGroup queues the old group back.
         */
        Step refs_cameraGroup(Context& ctx, CameraGroupState& state)
        {
            const auto now = refs_filterOf(state.placed);
            const auto layerKept = (now & 0x7F) == (state.before & 0x7F);
            switch (state.phase) {
            case 0:
                state.before = now;
                state.old = RE::PlayerCamera::SetReferenceCollisionGroupToCamera(*state.placed.reference);
                ctx.note("filter before", std::format("{:08X}, returned group {:X}", state.before, state.old));
                if (state.old != state.before >> 16) {
                    return Step::fail(std::format("SetReferenceCollisionGroupToCamera returned {:X}, the body's group is {:X}", state.old, state.before >> 16));
                }
                state.phase = 1;
                return Step::next();
            case 1:
                if ((now >> 16) != (state.before >> 16)) {
                    if (!layerKept) {
                        return Step::fail(std::format("the camera group came with another layer: {:08X} from {:08X}", now, state.before));
                    }
                    state.cameraGroup = now >> 16;
                    ctx.note("camera group", std::format("{:X} after {} frames", state.cameraGroup, state.waited));
                    RE::PlayerCamera::RestoreReferenceCollisionGroup(*state.placed.reference, state.old);
                    state.phase = 2;
                    state.waited = 0;
                    return Step::next();
                }
                break;
            default:
                if ((now >> 16) == state.old && layerKept) {
                    ctx.note("restored after frames", std::to_string(state.waited));
                    return Step::pass();
                }
                break;
            }
            if (++state.waited > TASK_FRAMES * 3) {
                return Step::fail(std::format("phase {}: the body's filter info is {:08X} (before {:08X}, old group {:X})", state.phase, now, state.before, state.old));
            }
            return Step::next();
        }

        struct WaterState
        {
            std::uint32_t splashes = 0;
            std::uint32_t ripples = 0;
            RE::NiPoint3 at;
            std::uint32_t waited = 0;
            bool sent = false;
        };

        /**
         * Queues a splash and a ripple at a point in front of the player and waits for the task dispatcher's calls of
         * PlaySplashEffects and AddRipple to carry the scale, size and point.
         */
        Step refs_waterEffects(Context& ctx, WaterState& state)
        {
            constexpr float SCALE = 0.75f;
            constexpr float SIZE = 0.5f;
            if (!state.sent) {
                if (!g_splash) {
                    g_splash = refs_hookCall<SplashFn>(SPLASH_SITE, &refs_onSplash, "Sweep: TaskUnpackFunc's PlaySplashEffects call");
                }
                if (!g_ripple) {
                    g_ripple = refs_hookCall<RippleFn>(RIPPLE_SITE, &refs_onRipple, "Sweep: TaskUnpackFunc's AddRipple call");
                }
                if (!g_splash || !g_ripple) {
                    return Step::fail(std::format("the dispatcher's calls couldn't be hooked (splash {}, ripple {}): see the log", g_splash != nullptr, g_ripple != nullptr));
                }
                state.splashes = g_water.splashes;
                state.ripples = g_water.ripples;
                state.at = refs_inFront(150.0f, 0.0f);
                auto* tasks = RE::TaskQueueInterface::GetSingleton();
                tasks->QueueWaterSplashEffects(SCALE, state.at);
                tasks->QueueAddRipple(SIZE, state.at);
                state.sent = true;
            }
            const bool splashed = g_water.splashes != state.splashes;
            const bool rippled = g_water.ripples != state.ripples;
            if (splashed && rippled) {
                ctx.note("splash, ripple",
                    std::format("{} at {} {} {}, {} at {} {} {}",
                        g_water.splashScale,
                        g_water.splashAt.x,
                        g_water.splashAt.y,
                        g_water.splashAt.z,
                        g_water.rippleValue,
                        g_water.rippleAt.x,
                        g_water.rippleAt.y,
                        g_water.rippleAt.z));
                if (std::abs(g_water.splashScale - SCALE) > 0.0001f || !refs_isClose(g_water.splashAt, state.at)) {
                    return Step::fail("PlaySplashEffects ran with another scale or point than QueueWaterSplashEffects was given");
                }
                if (std::abs(g_water.rippleValue - SIZE) > 0.0001f || !refs_isClose(g_water.rippleAt, state.at)) {
                    return Step::fail("AddRipple ran with another size or point than QueueAddRipple was given");
                }
                return Step::pass();
            }
            if (++state.waited > TASK_FRAMES) {
                return Step::fail(std::format("in {} frames the dispatcher splashed {} and rippled {}", TASK_FRAMES, splashed, rippled));
            }
            return Step::next();
        }

        /**
         * Counts BGSInventoryItemEvent events for one owner.
         */
        class StackListener : public RE::BSTEventSink<RE::BGSInventoryItemEvent::Event>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::BGSInventoryItemEvent::Event& a_event, RE::BSTEventSource<RE::BGSInventoryItemEvent::Event>*) override
            {
                if (a_event.owner == owner) {
                    ++seen;
                    item = a_event.item.id;
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::ObjectRefHandle owner;
            std::uint32_t seen = 0;
            std::uint32_t item = 0;
        };

        struct StackState
        {
            StackListener listener;
            RE::BSTEventSource<RE::BGSInventoryItemEvent::Event>* source = nullptr;
            std::uint32_t waited = 0;
        };

        /**
         * Queues a stack update of the player's stimpaks and waits for the BGSInventoryItemEvent the task sends with
         * the player as the owner (task 0x89, VR 0xDB3E23 -> 0x1B0AC0 -> the event source's Notify).
         */
        Step refs_stackUpdated(Context& ctx, StackState& state)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!state.source) {
                auto* stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                state.source = RE::BGSInventoryItemEvent::GetEventSource();
                if (!stimpak || !state.source) {
                    return Step::fail("no stimpak or no BGSInventoryItemEvent source");
                }
                state.listener.owner = player->GetHandle();
                state.source->RegisterSink(&state.listener);
                RE::TaskQueueInterface::GetSingleton()->QueueInventoryItemStackUpdated(state.listener.owner, stimpak);
            }
            if (state.listener.seen) {
                state.source->UnregisterSink(&state.listener);
                ctx.note("events, item handle", std::format("{}, {}", state.listener.seen, state.listener.item));
                return Step::pass();
            }
            if (++state.waited > TASK_FRAMES) {
                state.source->UnregisterSink(&state.listener);
                return Step::fail(std::format("no BGSInventoryItemEvent of the player in {} frames", TASK_FRAMES));
            }
            return Step::next();
        }

        struct ModelState
        {
            bool before = false;
            int phase = 0;
            std::uint32_t waited = 0;
        };

        /**
         * Flips the player's model with QueueShow1stPerson and back: PlayerCharacter::DoShow1stPerson (VR 0xF299D0, task
         * 0x45) sets is3rdPersonModelShown (VR +0x129E bit 4, flat +0xDFE) to the opposite of its argument.
         */
        Step refs_showFirstPerson(Context& ctx, ModelState& state)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* tasks = RE::TaskQueueInterface::GetSingleton();
            if (state.phase == 0) {
                if (!player->Get3D(true) || !player->Get3D(false)) {
                    return Step::fail("the player lacks a first- or third-person 3D, which DoShow1stPerson needs");
                }
                state.before = player->is3rdPersonModelShown;
                tasks->QueueShow1stPerson(state.before);
                state.phase = 1;
            }
            const bool want = state.phase == 1 ? !state.before : state.before;
            if (static_cast<bool>(player->is3rdPersonModelShown) == want) {
                if (state.phase == 2) {
                    ctx.note("third-person model shown", std::format("{} at the start", state.before));
                    return Step::pass();
                }
                tasks->QueueShow1stPerson(!state.before);
                state.phase = 2;
                state.waited = 0;
                return Step::next();
            }
            if (++state.waited > TASK_FRAMES) {
                if (state.phase == 1) {
                    tasks->QueueShow1stPerson(!state.before);
                }
                return Step::fail(std::format("is3rdPersonModelShown stayed {} in phase {}", !want, state.phase));
            }
            return Step::next();
        }

        struct DamageState
        {
            PlacedActor placed;
            float before = 0.0f;
            std::uint32_t waited = 0;
            bool sent = false;
        };

        /**
         * Queues a destructible-object update of 10 on the settler: for an actor the task (VR 0xDB1416, task 7) runs
         * Actor::DoDamage(damage, null), so its health falls by 10.
         */
        Step refs_destructibleDamage(Context& ctx, DamageState& state)
        {
            constexpr float DAMAGE = 10.0f;
            auto& actor = *state.placed.actor;
            const auto* health = RE::ActorValue::GetSingleton()->health;
            if (!health) {
                return Step::fail("no Health actor value");
            }
            if (!state.sent) {
                state.before = actor.GetActorValue(*health);
                RE::TaskQueueInterface::GetSingleton()->QueueUpdateDestructibleObject(&actor, DAMAGE, nullptr, false);
                state.sent = true;
            }
            const float now = actor.GetActorValue(*health);
            if (std::abs(state.before - DAMAGE - now) < 0.5f) {
                ctx.note("health", std::format("{} -> {} after {} frames", state.before, now, state.waited));
                return Step::pass();
            }
            if (++state.waited > 3 * TASK_FRAMES) {
                return Step::fail(std::format("the settler's health went from {} to {}, not down by {}", state.before, now, DAMAGE));
            }
            return Step::next();
        }

        struct DismemberState
        {
            PlacedActor placed;
            int phase = 0;
            std::uint32_t waited = 0;
            bool hooked = false;
            bool applied = false;
            std::uint32_t queued = 0;
            std::uint32_t tries = 0;
        };

        /**
         * The dead settler's ExtraDismemberedLimbs, laid out as its users read it: GetDismembered the cut-limb bits at
         * +0x18 (VR 0x3F1CE0), GetDismembermentAppliedTo3D the applied bits at +0x1A (VR 0x3F1D70), RemoveLimb the
         * BSTArray<DismemberedLimb*> at +0x20 (size +0x30) with each limb's LIMB_ENUM at +0x24 and its flag at +0x27
         * (VR 0xB8290); the same on 1.10.163 and 1.11.240.
         */
        std::byte* refs_dismemberedLimbs(RE::Actor& a_actor)
        {
            auto* extra = a_actor.extraList ? a_actor.extraList->GetByType(RE::EXTRA_DATA_TYPE::kDismemberedLimbs) : nullptr;
            return refs_className(extra) == "ExtraDismemberedLimbs" ? reinterpret_cast<std::byte*>(extra) : nullptr;
        }

        std::byte* refs_limbEntry(std::byte* a_extra, const RE::BGSBodyPartDefs::LIMB_ENUM a_limb)
        {
            std::byte** entries = nullptr;
            std::uint32_t count = 0;
            std::memcpy(&entries, a_extra + 0x20, sizeof(entries));
            std::memcpy(&count, a_extra + 0x30, sizeof(count));
            for (std::uint32_t i = 0; entries && i < count; ++i) {
                if (entries[i] && static_cast<std::int8_t>(entries[i][0x24]) == std::to_underlying(a_limb)) {
                    return entries[i];
                }
            }
            return nullptr;
        }

        /**
         * GetDismembered against the game's IsLimbGone condition and SetLimbRemoved by the limb record's flag it writes;
         * then writes the hook on RestoreDismembermentData's QueueDismemberment call. Empty when all held.
         */
        std::string refs_checkLimbs(Context& ctx, DismemberState& state)
        {
            using Limb = RE::BGSBodyPartDefs::LIMB_ENUM;
            auto& actor = *state.placed.actor;
            const float headGone = refs_askCondition("IsLimbGone", &actor, std::to_underlying(Limb::kHead1));
            const float armGone = refs_askCondition("IsLimbGone", &actor, std::to_underlying(Limb::kLeftArm1));
            const bool head = actor.GetDismembered(Limb::kHead1);
            const bool arm = actor.GetDismembered(Limb::kLeftArm1);
            ctx.note("GetDismembered head, left arm (IsLimbGone)", std::format("{} ({}), {} ({})", head, headGone, arm, armGone));
            if (head != (headGone > 0.5f) || arm != (armGone > 0.5f) || !head) {
                return "GetDismembered and the IsLimbGone condition disagree, or the head isn't gone";
            }

            auto* extra = refs_dismemberedLimbs(actor);
            auto* entry = extra ? refs_limbEntry(extra, Limb::kHead1) : nullptr;
            if (!entry) {
                return std::format("no head record in the settler's dismembered limbs ({})", extra != nullptr);
            }
            const auto flag = std::to_integer<std::uint8_t>(entry[0x27]);
            actor.SetLimbRemoved(Limb::kHead1, flag == 0);
            const auto flipped = std::to_integer<std::uint8_t>(entry[0x27]);
            actor.SetLimbRemoved(Limb::kHead1, flag != 0);
            const auto back = std::to_integer<std::uint8_t>(entry[0x27]);
            ctx.note("head record flag", std::format("{} -> {} -> {}", flag, flipped, back));
            if ((flipped != 0) != (flag == 0) || (back != 0) != (flag != 0)) {
                return "SetLimbRemoved didn't write the head record's flag";
            }

            state.applied = actor.GetDismembermentAppliedTo3D(Limb::kHead1);
            if (!g_queueDismemberment) {
                g_queueDismemberment = refs_hookCall<QueueDismembermentFn>(RESTORE_QUEUE_SITE, &refs_onRestoreQueue, "Sweep: RestoreDismembermentData's QueueDismemberment call");
            }
            state.hooked = g_queueDismemberment != nullptr;
            return {};
        }

        /**
         * Clears the head's applied-to-3D bit (+0x1A) and calls RestoreDismembermentData, counting its queued
         * dismemberments. Restore skips a limb still in BGSDismembermentManager's queue for the actor (VR 0xDEE36D,
         * 0xDEE404), and the head's own entry stays there until the manager pops it, some frames after IsLimbGone,
         * so the caller tries again each frame. Empty when the bit cleared.
         */
        std::string refs_tryRestore(DismemberState& state)
        {
            using Limb = RE::BGSBodyPartDefs::LIMB_ENUM;
            auto& actor = *state.placed.actor;
            auto* extra = refs_dismemberedLimbs(actor);
            if (!extra) {
                return "the settler's dismembered limbs went";
            }
            std::uint16_t bits = 0;
            std::memcpy(&bits, extra + 0x1A, sizeof(bits));
            bits = static_cast<std::uint16_t>(bits & ~(1u << std::to_underlying(Limb::kHead1)));
            std::memcpy(extra + 0x1A, &bits, sizeof(bits));
            if (actor.GetDismembermentAppliedTo3D(Limb::kHead1)) {
                return "the head's applied bit isn't at +0x1A";
            }
            const auto before = g_restoreQueued.load();
            g_restoreArmed = true;
            actor.RestoreDismembermentData();
            g_restoreArmed = false;
            state.queued = g_restoreQueued - before;
            ++state.tries;
            return {};
        }

        /**
         * Kills the settler with a fatal hit and takes its head (as S17a/dismember), waits until IsLimbGone says so,
         * checks the limbs, calls RestoreDismembermentData until it queues the head again, then waits for the restored
         * head's applied bit.
         */
        Step refs_dismembered(Context& ctx, DismemberState& state)
        {
            using Limb = RE::BGSBodyPartDefs::LIMB_ENUM;
            constexpr std::uint32_t RESTORE_FRAMES = 600;
            auto& actor = *state.placed.actor;
            if (state.phase == 0) {
                auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                auto* player = RE::PlayerCharacter::GetSingleton();
                RE::ScopedHitData fatal;
                fatal->InitializeHitData(player, &actor, { gun, nullptr }, RE::BGSEquipIndex{ 0 }, false);
                fatal->healthDamage = 1.0e6f;
                actor.DoHitMe(*fatal);
                RE::ScopedHitData hit;
                hit->InitializeHitData(player, &actor, { gun, nullptr }, RE::BGSEquipIndex{ 0 }, false);
                hit->damageLimb = Limb::kHead1;
                hit->flags.set(RE::HitData::Flag::kFatal);
                actor.DismemberLimbs(*hit, RE::BGSObjectInstance(gun, nullptr), RE::BGSBodyPartDefs::CAUSE_OF_DEATH::kCauseOfDeathGun, false, true, false);
                state.phase = 1;
                return Step::next();
            }
            if (state.phase == 1) {
                if (refs_askCondition("IsLimbGone", &actor, std::to_underlying(Limb::kHead1)) < 0.5f) {
                    return ++state.waited < 300 ? Step::next() : Step::fail("the settler's head never went");
                }
                const auto error = refs_checkLimbs(ctx, state);
                if (!error.empty()) {
                    return Step::fail(error);
                }
                state.phase = 2;
                state.waited = 0;
                return Step::next();
            }
            if (state.phase == 2) {
                if (const auto error = refs_tryRestore(state); !error.empty()) {
                    return Step::fail(error);
                }
                if (state.hooked && state.queued == 0) {
                    if (state.tries < RESTORE_FRAMES) {
                        return Step::next();
                    }
                    ctx.note("applied before, Restore calls (hooked)", std::format("{}, {} ({})", state.applied, state.tries, state.hooked));
                    return Step::fail("RestoreDismembermentData queued no dismemberment for the head whose applied bit was cleared, in 600 frames");
                }
                ctx.note("applied before, queued by Restore on call (hooked)", std::format("{}, {} on {} ({})", state.applied, state.queued, state.tries, state.hooked));
                state.phase = 3;
                state.waited = 0;
                return Step::next();
            }
            // the manager's HandleLimbReplacement (VR 0x296490) sets the applied bit when it takes the queued head
            if (actor.GetDismembermentAppliedTo3D(Limb::kHead1)) {
                ctx.note("applied bit back after frames", std::to_string(state.waited));
                return Step::pass();
            }
            if (++state.waited > 120) {
                ctx.note("applied bit back", "not in 120 frames");
                return state.hooked ? Step::pass("RestoreDismembermentData queued the head; the applied bit stayed clear")
                                    : Step::fail("no hook on this runtime and the head's applied bit never came back");
            }
            return Step::next();
        }

        /**
         * Counts the reference aliases ForEachAlias visits and whether one is a_wanted.
         */
        class AliasFinder : public RE::TESObjectREFRDef::IAliasFunctor
        {
        public:
            std::uint32_t Visit(RE::BGSRefAlias* a_alias) override
            {
                ++visited;
                found = found || a_alias == wanted;
                return 1;
            }

            RE::BGSRefAlias* wanted = nullptr;
            std::uint32_t visited = 0;
            bool found = false;
        };

        /**
         * The first quest with a reference alias (RTTI BGSRefAlias).
         */
        std::pair<RE::TESQuest*, RE::BGSRefAlias*> refs_someRefAlias()
        {
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest) {
                    continue;
                }
                for (auto* alias : quest->aliases) {
                    if (alias && refs_className(alias) == "BGSRefAlias") {
                        return { quest, static_cast<RE::BGSRefAlias*>(alias) };
                    }
                }
            }
            return { nullptr, nullptr };
        }

        /**
         * AddQuestAlias records a quest's reference alias on a stimpak of the probe's own: ForEachAlias then visits that
         * alias and HasAlias is true. The alias itself isn't filled.
         */
        Step refs_questAlias(Context& ctx, PlacedBody& placed)
        {
            auto& reference = *placed.reference;
            const auto [quest, alias] = refs_someRefAlias();
            if (!alias) {
                return Step::fail("no quest has a reference alias");
            }
            AliasFinder before;
            reference.ForEachAlias(before);
            if (before.visited || reference.HasAlias()) {
                return Step::fail("a stimpak the probe placed already has an alias");
            }
            reference.AddQuestAlias(quest, alias, nullptr);
            AliasFinder after;
            after.wanted = alias;
            reference.ForEachAlias(after);
            ctx.note("quest, aliases visited", std::format("{:08X}, {}", quest->GetFormID(), after.visited));
            if (!after.found || !reference.HasAlias()) {
                return Step::fail("ForEachAlias doesn't visit the alias AddQuestAlias recorded");
            }
            return Step::pass();
        }

        /**
         * SetCameraOverride writes the first-person state's flag at +0x80 (VR 0x12CED50 through cameraStates[0], flat
         * the same); UpdateTargetLooking with zeroOutPitch set moves timeInPitchZero on and sets the target's looking to
         * originalPitchToZero scaled by the remaining blend (VR 0x12CEC29 on), or to 0 once the time is up.
         */
        Step refs_cameraOverride(Context& ctx)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* first = camera->cameraStates[RE::CameraStates::kFirstPerson].get();
            if (refs_className(first) != "FirstPersonState") {
                return Step::fail(std::format("cameraStates[kFirstPerson] is a {}", refs_className(first)));
            }
            auto& state = *static_cast<RE::FirstPersonState*>(first);
            const bool before = state.cameraOverride;
            camera->SetCameraOverride(!before);
            const bool flipped = state.cameraOverride == !before;
            camera->SetCameraOverride(before);
            const bool back = state.cameraOverride == before;
            if (!flipped || !back) {
                return Step::fail(std::format("SetCameraOverride doesn't write the first-person state's flag (flipped {}, back {})", flipped, back));
            }

            const auto target = camera->cameraTarget.get();
            if (!target) {
                return Step::fail("the camera has no target");
            }
            // the first-person override path (current state first person and the flag set) is taken out of the way
            if (before) {
                camera->SetCameraOverride(false);
            }
            const float looking = target->GetLooking();
            const bool zero = camera->zeroOutPitch;
            const float time = camera->timeInPitchZero;
            const float pitch = camera->originalPitchToZero;
            constexpr float START = 0.3f;
            constexpr float ORIGINAL = 0.5f;
            target->SetLooking(START);
            camera->zeroOutPitch = true;
            camera->timeInPitchZero = 0.0f;
            camera->originalPitchToZero = ORIGINAL;
            camera->UpdateTargetLooking();
            const float after = target->GetLooking();
            const float timeAfter = camera->timeInPitchZero;
            const bool stillZeroing = camera->zeroOutPitch;
            camera->zeroOutPitch = zero;
            camera->timeInPitchZero = time;
            camera->originalPitchToZero = pitch;
            target->SetLooking(looking);
            if (before) {
                camera->SetCameraOverride(true);
            }
            ctx.note("looking after, time, still zeroing", std::format("{}, {}, {}", after, timeAfter, stillZeroing));
            const bool fits = stillZeroing ? after > 0.0f && after <= ORIGINAL + 0.001f && std::abs(after - START) > 0.001f : std::abs(after) < 0.001f;
            if (!fits || timeAfter < 0.0f) {
                return Step::fail("UpdateTargetLooking didn't set the target's looking from originalPitchToZero");
            }
            return Step::pass();
        }

        struct PrimitiveState
        {
            RE::NiPointer<RE::TESObjectREFR> reference;
            RE::NiAVObject* root = nullptr;
            RE::NiCollisionObject* old = nullptr;
            std::uint32_t waited = 0;
        };

        /**
         * A reference of the player's cell with a primitive (ExtraPrimitive: trigger boxes and the like) and its 3D.
         */
        RE::NiPointer<RE::TESObjectREFR> refs_findPrimitive()
        {
            auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            RE::NiPointer<RE::TESObjectREFR> found;
            if (!cell) {
                return found;
            }
            cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                if (a_ref && a_ref->Get3D() && a_ref->extraList && a_ref->extraList->HasType(RE::EXTRA_DATA_TYPE::kPrimitive)) {
                    found.reset(a_ref);
                    return RE::BSContainer::ForEachResult::kStop;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return found;
        }

        /**
         * InitHavokForCollisionObject on a reference with a primitive makes a new bhkNPCollisionObject from it
         * (VR 0x3EF352), links it to the 3D (slot 0x150) and adds it to the cell's world (slot 0x180): the 3D's
         * collision object is then another one, whose body the world has.
         */
        Step refs_initHavok(Context& ctx, PrimitiveState& state)
        {
            if (!state.reference) {
                state.reference = refs_findPrimitive();
                if (!state.reference) {
                    return Step::fail("no reference with a primitive and 3D in the player's cell (try an exterior: coc SanctuaryExt)");
                }
                state.root = state.reference->Get3D();
                state.old = state.root->collisionObject.get();
                ctx.note("reference, old collision object",
                    std::format("{:08X} {}, {}", state.reference->GetFormID(), refs_className(state.reference.get()), refs_className(state.old)));
                state.reference->InitHavokForCollisionObject();
            }
            auto* now = state.root->collisionObject.get();
            auto* collision = refs_className(now) == "bhkNPCollisionObject" ? static_cast<RE::bhkNPCollisionObject*>(now) : nullptr;
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (collision && now != state.old && world && collision->GetBodyId().value != NO_BODY && world->IsBodyAdded(collision->GetBodyId())) {
                ctx.note("new body after frames", std::to_string(state.waited));
                return Step::pass();
            }
            if (++state.waited > TASK_FRAMES) {
                return Step::fail(std::format("the 3D's collision object is a {} ({} the old one)", refs_className(now), now == state.old ? "still" : "not"));
            }
            return Step::next();
        }
    }

    REBENCH_PROBE("Sweep", "actors-biped-detach", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "TaskQueueInterface::QueueBiped3DDetach takes a node of the probe's own off its placed stimpak's root (parent and children)",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<DetachState>();
            return refs_withBody(ctx, state.placed, [&] {
                return refs_bipedDetach(ctx, state);
            });
        });

    REBENCH_PROBE("Sweep", "actors-collision-layer", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "TaskQueueInterface::QueueHavokCollisionLayerGroupChange gives a placed stimpak's body the layer and group asked for (its filter info)",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<LayerState>();
            return refs_withBody(ctx, state.placed, [&] {
                return refs_collisionLayer(ctx, state);
            });
        });

    REBENCH_PROBE("Sweep", "actors-camera-collision-group", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "PlayerCamera::SetReferenceCollisionGroupToCamera moves a placed stimpak's body into the camera's group and returns its old one; "
                           "RestoreReferenceCollisionGroup gives it back (filter info, the layer kept)",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<CameraGroupState>();
            return refs_withBody(ctx, state.placed, [&] {
                return refs_cameraGroup(ctx, state);
            });
        });

    REBENCH_PROBE("Sweep", "actors-water-effects", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "QueueWaterSplashEffects and QueueAddRipple: the task dispatcher calls PlaySplashEffects and AddRipple with their scale, size and point (call hooks)",
        },
        [](Context& ctx) -> Step {
            return refs_waterEffects(ctx, ctx.state<WaterState>());
        });

    REBENCH_PROBE("Sweep", "actors-stack-updated", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "TaskQueueInterface::QueueInventoryItemStackUpdated sends a BGSInventoryItemEvent with the player as its owner",
        },
        [](Context& ctx) -> Step {
            return refs_stackUpdated(ctx, ctx.state<StackState>());
        });

    REBENCH_PROBE("Sweep", "actors-show-first-person", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 40,
            .description = "TaskQueueInterface::QueueShow1stPerson flips the player's is3rdPersonModelShown and back",
        },
        [](Context& ctx) -> Step {
            return refs_showFirstPerson(ctx, ctx.state<ModelState>());
        });

    REBENCH_PROBE("Sweep", "actors-destructible-damage", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1200,
            .description = "TaskQueueInterface::QueueUpdateDestructibleObject of 10 on a placed settler takes 10 of its health (the task's DoDamage)",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<DamageState>();
            return refs_withActor(ctx, state.placed, [&] {
                return refs_destructibleDamage(ctx, state);
            });
        });

    REBENCH_PROBE("Sweep", "actors-dismembered", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1800,
            .description = "on a beheaded settler: GetDismembered agrees with IsLimbGone, SetLimbRemoved writes the head record's flag, "
                           "RestoreDismembermentData queues the head again once its applied bit is cleared",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<DismemberState>();
            return refs_withActor(ctx, state.placed, [&] {
                return refs_dismembered(ctx, state);
            });
        });

    REBENCH_PROBE("Sweep", "actors-quest-alias", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "TESObjectREFR::AddQuestAlias records a quest's reference alias on a placed stimpak: ForEachAlias visits it, HasAlias is true",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedBody>();
            return refs_withBody(ctx, placed, [&] {
                return refs_questAlias(ctx, placed);
            });
        });

    REBENCH_PROBE("Sweep", "actors-camera-override", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "PlayerCamera::SetCameraOverride writes the first-person state's flag; UpdateTargetLooking zeroes the target's pitch from originalPitchToZero",
        },
        [](Context& ctx) -> Step {
            return refs_cameraOverride(ctx);
        });

    REBENCH_PROBE("Sweep", "actors-init-havok-primitive", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 30,
            .description = "TESObjectREFR::InitHavokForCollisionObject gives a reference with a primitive a new collision object whose body the world has",
        },
        [](Context& ctx) -> Step {
            return refs_initHavok(ctx, ctx.state<PrimitiveState>());
        });
}
