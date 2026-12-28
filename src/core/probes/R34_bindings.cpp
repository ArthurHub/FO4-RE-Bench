// Round 34 (R34): the round's functions that no action's probe judges, and the activation of a thing the probe puts there.

#include <format>

#include "core/actions/ActionStarter.h"
#include "core/game/Placing.h"
#include "core/probes/R26_common.h"
#include "core/probes/R34_common.h"
#include "core/re/RayTarget.h"

namespace re_bench::probe::r34
{
    namespace
    {
        using actions::Action;

        struct Ray
        {
            RE::NiPoint3 from;
            RE::NiPoint3 along;
            float length = 0.0F;
        };

        /**
         * The ray that picks what to activate: the camera's on flat, on VR the primary wand's, as S19/wand-pick has it.
         */
        std::optional<Ray> pickRay()
        {
#ifdef ENABLE_FALLOUT_VR
            const auto* nodes = RE::PlayerCharacter::GetSingleton()->GetVRNodes();
            if (!nodes || !nodes->primaryWandNode) {
                return std::nullopt;
            }
            const auto* aim = nodes->primaryWeaponOffsetNode ? nodes->primaryWeaponOffsetNode : nodes->primaryWandNode;
            const auto& row = aim->world.rotate.entry[1];
            return Ray{ .from = nodes->primaryWandNode->world.translate, .along = { row[0], row[1], row[2] }, .length = 60.0F };
#else
            const auto* camera = RE::Main::WorldRootCamera();
            if (!camera) {
                return std::nullopt;
            }
            const auto& row = camera->world.rotate.entry[0];
            return Ray{ .from = camera->world.translate, .along = { row[0], row[1], row[2] }, .length = 110.0F };
#endif
        }

        RE::ObjectRefHandle picked()
        {
#ifdef ENABLE_FALLOUT_VR
            return RE::ViewCasterPrimaryWand::GetSingleton()->QActivatePickRef();
#else
            return RE::ViewCaster::GetSingleton()->QActivatePickRef();
#endif
        }

        struct ActivateRun
        {
            // the game's own word for an activation: a container needn't open its menu for one
            std::shared_ptr<r26_common::Listener<RE::TESActivateEvent>> activated;
            RE::ObjectRefHandle container;
            std::uint32_t formId = 0;
            std::uint32_t since = 0;
            std::optional<Step> outcome;
        };

        /**
         * A container of the probe's own on the ray: once the game picks it, Activate has the player activate it.
         */
        Step activate(Context& ctx)
        {
            auto& run = ctx.state<ActivateRun>();
            const bool isOpen = RE::UI::GetSingleton()->GetMenuOpen<RE::ContainerMenu>();
            if (ctx.step() == 0) {
                const auto ray = pickRay();
                if (isOpen || !ray) {
                    return Step::skip(isOpen ? "a container is open already" : "nothing picks what to activate");
                }
                run.container = re::placeContainerAt(ray->from + ray->along * ray->length);
                const auto reference = run.container.get();
                if (!reference) {
                    return Step::skip("the cell has no container to copy");
                }
                run.formId = reference->GetFormID();
                ctx.ownRef(run.formId);
                return Step::next();
            }
            if (run.outcome) {
                if (isOpen && ctx.frame() - run.since < 240) {
                    return Step::next();
                }
                run.activated.reset();
                if (const auto reference = run.container.get()) {
                    ctx.destroyRef(run.formId, [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                return *run.outcome;
            }
            const auto end = [&](Step outcome) {
                if (isOpen) {
                    RE::UIMessageQueue::GetSingleton()->AddMessage(RE::ContainerMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                }
                run.since = ctx.frame();
                run.outcome = std::move(outcome);
                return Step::next();
            };
            if (run.since == 0) {
                if (picked() == run.container) {
                    run.since = ctx.frame();
                    run.activated = std::make_shared<r26_common::Listener<RE::TESActivateEvent>>(RE::TESActivateEvent::GetEventSource(),
                        [container = run.container.get(), player = RE::PlayerCharacter::GetSingleton()](const RE::TESActivateEvent& event) {
                            return event.objectActivated == container && event.actionRef.get() == player;
                        });
                    const auto why = actions::g_actionStarter.start(Action::Activate, {});
                    return why.empty() ? Step::next() : end(Step::fail(why));
                }
                return ctx.frame() < 240 ? Step::next() : end(Step::skip("the game never picked the container: stand freer, and on VR point the primary wand level ahead"));
            }
            // the menu, if it comes, comes after the lid
            if (!isOpen && ctx.frame() - run.since < 300) {
                return Step::next();
            }
            const bool isActivated = run.activated->seen() > 0;
            ctx.note("menu", isOpen ? "opened" : "didn't open");
            return end(isActivated ? Step::pass("the player activated the container") : Step::fail("nobody activated the container. " + actions::g_actionStarter.lastProblem()));
        }

        REBENCH_PROBE("R34", "start-activate", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = 900,
                .description = "Activate started without input has the player activate a container of the probe's own; on VR through ActivatePickRefOfHand" },
            [](Context& ctx) -> Step {
                return activate(ctx);
            });

        /**
         * A user of the probe's own, which counts what it is asked and given.
         */
        struct Listener : RE::BSInputEventUser
        {
            bool ShouldHandleEvent(const RE::InputEvent*) override
            {
                ++asked;
                return isTaking;
            }

            void OnButtonEvent(const RE::ButtonEvent* a_event) override
            {
                ++given;
                last = a_event;
            }

            bool isTaking = true;
            int asked = 0;
            int given = 0;
            const RE::ButtonEvent* last = nullptr;
        };

        REBENCH_PROBE("R34", "handle-input-event", Safety::Mutating,
            { .kind = Kind::Call, .frameBudget = 5, .description = "HandleInputEvent asks a user, then gives it the event: not a stopped one, and nothing to a user that is off" },
            [](Context&) -> Step {
                Listener user;
                RE::ButtonEvent event;
                event.eventType = RE::INPUT_EVENT_TYPE::kButton;
                event.value = 1.0F;
                RE::stl::emplace_vtable(&event);
                user.HandleInputEvent(&event);
                if (user.asked != 1 || user.given != 1 || user.last != &event) {
                    return Step::fail(std::format("asked {} times, given {} times", user.asked, user.given));
                }
                user.isTaking = false;
                user.HandleInputEvent(&event);
                if (user.asked != 2 || user.given != 1) {
                    return Step::fail("an event the user refused was given to it");
                }
                user.isTaking = true;
                event.handled = RE::InputEvent::HANDLED_RESULT::kStop;
                user.HandleInputEvent(&event);
                event.handled = RE::InputEvent::HANDLED_RESULT::kUnhandled;
                user.inputEventHandlingEnabled = false;
                user.HandleInputEvent(&event);
                return user.given == 1 ? Step::pass() : Step::fail("a stopped event, or one for a user that is off, was given");
            });

        REBENCH_PROBE("R34", "input-gate", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "ShouldProcessPlayerInput: yes in the world, no while blockPlayerInput is set. Inlined on 1.10.984 and later" },
            [](Context& ctx) -> Step {
                // true on 1.11.x too
                if (REL::Module::IsNG()) {
                    return Step::skip("1.10.984 and later have no such function");
                }
                auto* controls = RE::PlayerControls::GetSingleton();
                if (controls->blockPlayerInput || RE::UI::GetSingleton()->menuMode != 0) {
                    return Step::skip("the player's input is stopped already");
                }
                const bool isOn = controls->ShouldProcessPlayerInput();
                controls->blockPlayerInput = true;
                const bool isOnBlocked = controls->ShouldProcessPlayerInput();
                controls->blockPlayerInput = false;
                ctx.note("answers", std::format("{} then {}", isOn, isOnBlocked));
                return isOn && !isOnBlocked ? Step::pass() : Step::fail("not yes, then no");
            });

        REBENCH_PROBE("R34", "force-release", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 900,
                .description = "an attack held without input ends in the handler by SetupHeldStatesForForceRelease and ForceReleaseHeldStateHandlers" },
            [](Context& ctx) -> Step {
                struct State
                {
                    GunScene gun;
                    std::uint32_t since = 0;
                };
                auto& state = ctx.state<State>();
                auto* controls = RE::PlayerControls::GetSingleton();
                auto* handler = controls->attackHandler;
                if (state.since == 0) {
                    bool isReady = false;
                    if (const auto why = readyGun(ctx, state.gun, true, isReady)) {
                        return Step::skip(*why);
                    }
                    if (isReady) {
                        state.since = ctx.frame();
                        if (const auto why = actions::g_actionStarter.hold(Action::Attack, {}); !why.empty()) {
                            return Step::fail(why);
                        }
                    }
                    return Step::next();
                }
                if (!handler->heldStateActive) {
                    if (ctx.frame() - state.since < 120) {
                        return Step::next();
                    }
                    actions::g_actionStarter.release(Action::Attack);
                    putGunBack(state.gun);
                    return Step::fail("the handler never took the held attack");
                }
                controls->SetupHeldStatesForForceRelease();
                const bool isSetUp = handler->triggerReleaseEvent;
                controls->ForceReleaseHeldStateHandlers();
                const bool isHeld = handler->heldStateActive;
                const bool isStillSetUp = handler->triggerReleaseEvent;
                actions::g_actionStarter.release(Action::Attack);
                putGunBack(state.gun);
                ctx.note("handler", std::format("set up {}, after it held {}, set up {}", isSetUp, isHeld, isStillSetUp));
                return isSetUp && !isHeld && !isStillSetUp ? Step::pass() : Step::fail("the attack wasn't let go of");
            });
    }
}
