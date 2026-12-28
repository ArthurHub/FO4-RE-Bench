// Round 35 (R35b): the actions round 34 left out: a grenade thrown, a thing grabbed, power armor left, and on flat the aim, the bash and the
// point of view.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/actions/ActionStarter.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probes/R34_common.h"

namespace re_bench::probe::r35b_actions
{
    namespace
    {
        using namespace r34;
        using actions::Action;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        // --------------------------------------------------------------------------------------------------------- a grenade

        // the fragmentation grenade
        constexpr RE::TESFormID GRENADE = 0xE56C2;
        constexpr std::uint32_t GRENADES = 10;
        // the last one thrown lies there for some seconds before it goes off
        constexpr std::uint32_t FUSE_FRAMES = 900;
        constexpr std::uint32_t THROW_FRAMES = ACTION_FRAMES + FUSE_FRAMES;

        /**
         * The grenades given to the player and the explosion made harmless, until the last one has gone off. Kept outside the probe's state,
         * which the action's own run takes.
         */
        struct GrenadeScene
        {
            RE::BGSExplosion* explosion = nullptr;
            RE::BGSExplosionData strength{};
            std::uint32_t owned = 0;
            std::uint32_t overAt = 0;
            std::optional<Step> outcome;
        };

        GrenadeScene g_grenades;

        RE::TESObjectWEAP* grenade()
        {
            return RE::TESForm::GetFormByID<RE::TESObjectWEAP>(GRENADE);
        }

        std::uint32_t countGrenades()
        {
            return player().GetInventoryObjectCount(grenade());
        }

        /**
         * Takes the harm out of the grenade's explosion, and notes how many the player has of his own.
         */
        std::optional<std::string> prepareGrenades()
        {
            auto* weapon = grenade();
            const auto* projectile = weapon ? weapon->GetProjectile(nullptr, nullptr) : nullptr;
            auto* explosion = projectile ? projectile->data.explosionType : nullptr;
            if (!explosion) {
                return "the grenade has no explosion";
            }
            g_grenades = { .explosion = explosion, .strength = explosion->data, .owned = countGrenades() };
            auto& data = explosion->data;
            data.damage = data.force = data.innerRadius = data.outerRadius = data.imageSpaceRadius = 0.0F;
            return std::nullopt;
        }

        void restoreExplosion()
        {
            if (g_grenades.explosion) {
                g_grenades.explosion->data = g_grenades.strength;
                g_grenades.explosion = nullptr;
            }
        }

        /**
         * Has the player hold his number of grenades again, with one ready to throw.
         */
        void refillGrenades()
        {
            auto* weapon = grenade();
            if (const auto count = countGrenades(); count < GRENADES) {
                f4cf::game::addToInventory(player(), *weapon, GRENADES - count);
            }
            RE::ActorEquipManager::GetSingleton()->EquipObject(&player(), RE::BGSObjectInstance(weapon, nullptr), 0, 1, nullptr, false, false, false, true, false);
        }

        /**
         * A grenade thrown is one less in the inventory. It leaves the hand when the button is let go of, so the start is a press with its end
         * and no hold.
         */
        ActionCase throwGrenade()
        {
            ActionCase action{ .action = Action::Throw,
                .key = "Melee",
                .measure =
                    [] {
                        return -static_cast<float>(countGrenades());
                    },
                .prepare = prepareGrenades,
                // longer than fThrowDelay, so that it is a throw and no bash
                .pressFrames = 60,
                .renew = refillGrenades,
                .gun = Gun::Drawn,
                .isState = false,
                .lead = 90,
                .wait = 400,
                .quiet = 150 };
#ifdef ENABLE_FALLOUT_VR
            action.trigger = [](Context&, const std::uint32_t frame, const bool isDown) {
                return pressWand(Wand::Primary, GRIP, frame, isDown);
            };
#endif
            return action;
        }

        /**
         * Runs a probe of the throw. Its outcome waits until the last grenade has gone off, and only then the explosion gets its strength back
         * and the player loses what he was given.
         */
        Step throwing(Context& ctx, Step (*const run)(Context&, const ActionCase&))
        {
            if (ctx.step() == 0) {
                // a run that timed out left it without its strength
                restoreExplosion();
                g_grenades = {};
            }
            if (!g_grenades.outcome) {
                auto step = run(ctx, throwGrenade());
                if (step.outcome == Step::Outcome::Next) {
                    return step;
                }
                g_grenades.outcome = std::move(step);
                g_grenades.overAt = ctx.frame();
            }
            if (!g_grenades.explosion) {
                return *g_grenades.outcome;
            }
            if (ctx.frame() - g_grenades.overAt < FUSE_FRAMES) {
                return Step::next();
            }
            restoreExplosion();
            if (const auto count = countGrenades(); count > g_grenades.owned) {
                RE::Console::ExecuteCommand(std::format("player.removeitem {:X} {}", GRENADE, count - g_grenades.owned).c_str());
            }
            return *g_grenades.outcome;
        }

        REBENCH_PROBE("R35b", "block-throw", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = THROW_FRAMES,
                .description = "the throw's button held throws a grenade, one less in the inventory, not while Throw is blocked, and again after; the grenade does no harm" },
            [](Context& ctx) -> Step {
                return throwing(ctx, blockAction);
            });
        REBENCH_PROBE("R35b", "start-throw", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = THROW_FRAMES,
                .description = "Throw started without input throws a grenade, one less in the inventory, with the button blocked; the grenade does no harm" },
            [](Context& ctx) -> Step {
                return throwing(ctx, startAction);
            });

        // ----------------------------------------------------------------------------------------------------- a thing grabbed

        struct Ray
        {
            RE::NiPoint3 from;
            RE::NiPoint3 along;
            float length = 0.0F;
        };

        /**
         * The ray that picks what to grab: the camera's on flat, the primary wand's on VR. R34/start-activate uses the same.
         */
        std::optional<Ray> pickRay()
        {
#ifdef ENABLE_FALLOUT_VR
            const auto* nodes = player().GetVRNodes();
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

        /**
         * What the player holds: with the primary hand on VR.
         */
        RE::ObjectRefHandle grabbed()
        {
#ifdef ENABLE_FALLOUT_VR
            // *read* in StartGrabObjectVR (VR 0xF18EE0): the primary hand's grab is here, and its first member is the handle
            RE::ObjectRefHandle handle;
            static_assert(sizeof(handle) == sizeof(std::uint32_t));
            std::memcpy(&handle, &player().vrPlayerStateMid[0], sizeof(handle));
            return handle;
#else
            return player().grabbedObject;
#endif
        }

        void letGo()
        {
#ifdef ENABLE_FALLOUT_VR
            player().DestroyHandMouseSprings(player().vrState.primaryWandHand);
#else
            player().DestroyMouseSprings();
#endif
        }

        /**
         * A misc item light enough to hold and large enough to point at; null for none.
         */
        RE::TESBoundObject* lightThing()
        {
            for (auto* misc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                if (!misc || !misc->componentData || misc->componentData->empty() || std::strlen(misc->GetModel()) == 0) {
                    continue;
                }
                const auto& bounds = misc->boundData;
                const auto sides = { bounds.boundMax.x - bounds.boundMin.x, bounds.boundMax.y - bounds.boundMin.y, bounds.boundMax.z - bounds.boundMin.z };
                if (std::ranges::all_of(sides, [](const auto side) {
                        return side >= 8 && side <= 40;
                    })) {
                    return misc;
                }
            }
            return nullptr;
        }

        enum class GrabPhase : std::uint8_t
        {
            Pointing,
            Holding,
            Falling,
        };

        struct GrabRun
        {
            GrabPhase phase = GrabPhase::Pointing;
            RE::ObjectRefHandle thing;
            RE::NiPoint3 place;
            std::uint32_t formId = 0;
            std::uint32_t since = 0;
            bool isStill = false;
            float heldAt = 0.0F;
        };

        /**
         * A light thing of the probe's own, kept on the ray until the game picks it, then grabbed: it stays up, where a thing let go of falls,
         * and it does fall once the hold ends.
         */
        Step grab(Context& ctx)
        {
            constexpr std::uint32_t POINTING_FRAMES = 300;
            constexpr std::uint32_t HOLDING_FRAMES = 120;
            constexpr std::uint32_t FALLING_FRAMES = 120;
            constexpr float FALL = 15.0F;
            auto& run = ctx.state<GrabRun>();
            const auto thing = run.thing ? run.thing.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto end = [&](Step outcome) {
                actions::g_actionStarter.release(Action::Grab);
                // the release itself comes with the next input, too late for a thing that goes now
                if (thing && grabbed() == run.thing) {
                    letGo();
                }
                if (thing) {
                    ctx.destroyRef(run.formId, [&] {
                        f4cf::game::deleteReference(*thing);
                    });
                }
                return outcome;
            };
            if (ctx.step() == 0) {
                const auto ray = pickRay();
                auto* base = lightThing();
                if (!ray || !base || grabbed()) {
                    return Step::skip(!ray ? "nothing picks what to grab" : !base ? "no light thing in the game's data" : "the player holds something already");
                }
                const auto& bounds = base->boundData;
                const RE::NiPoint3 middle{ static_cast<float>(bounds.boundMin.x + bounds.boundMax.x) / 2.0F,
                    static_cast<float>(bounds.boundMin.y + bounds.boundMax.y) / 2.0F,
                    static_cast<float>(bounds.boundMin.z + bounds.boundMax.z) / 2.0F };
                run.place = ray->from + ray->along * ray->length - middle;
                run.thing = f4cf::game::placeInWorld(*base, run.place, 0.0F);
                const auto placed = run.thing ? run.thing.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("nothing was placed");
                }
                run.formId = placed->GetFormID();
                ctx.ownRef(run.formId);
                ctx.note("thing", std::format("{:08X}", base->GetFormID()));
                return Step::next();
            }
            if (!thing) {
                return end(Step::fail("the thing is gone"));
            }
            const float height = thing->Get3D() ? thing->Get3D()->world.translate.z : 0.0F;
            const auto waited = ctx.frame() - run.since;
            switch (run.phase) {
            case GrabPhase::Pointing:
                if (!thing->Get3D() || picked() != run.thing) {
                    if (ctx.frame() >= POINTING_FRAMES) {
                        return end(Step::skip("the game never picked the thing: stand freer, and on VR point the primary wand level ahead"));
                    }
                    if (thing->Get3D() && !run.isStill) {
                        // out of the ray in some frames, as long as it falls freely
                        run.isStill = RE::bhkWorld::SetMotion(thing->Get3D(), RE::hknpMotionPropertiesId::Preset::KEYFRAMED, true, true, false);
                    }
                    return Step::next();
                }
                RE::bhkWorld::SetMotion(thing->Get3D(), RE::hknpMotionPropertiesId::Preset::DYNAMIC, true, true, false);
                if (const auto why = actions::g_actionStarter.hold(Action::Grab, {}); !why.empty()) {
                    return end(Step::fail(why));
                }
                run.phase = GrabPhase::Holding;
                run.since = ctx.frame();
                return Step::next();
            case GrabPhase::Holding: {
                if (waited < HOLDING_FRAMES) {
                    return Step::next();
                }
                const bool isHeld = grabbed() == run.thing;
                run.heldAt = height;
                ctx.note("held", std::format("by the player's word {}, {:.0f} from where it was picked", isHeld, height - run.place.z));
                if (!isHeld || run.place.z - height > FALL) {
                    return end(Step::fail("the player doesn't hold the thing. " + actions::g_actionStarter.lastProblem()));
                }
                actions::g_actionStarter.release(Action::Grab);
                run.phase = GrabPhase::Falling;
                run.since = ctx.frame();
                return Step::next();
            }
            default: {
                const bool isFallen = run.heldAt - height > FALL;
                if (!isFallen && waited < FALLING_FRAMES) {
                    return Step::next();
                }
                const bool isFree = !grabbed();
                ctx.note("let go", std::format("{:.0f} lower after {} frames", run.heldAt - height, waited));
                return end(isFallen && isFree ? Step::pass() : Step::fail(isFree ? "it doesn't fall once it is let go of" : "the player still holds it"));
            }
            }
        }

        REBENCH_PROBE("R35b", "start-grab", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world", "wands" },
                .frameBudget = 700,
                .description = "Grab held without input keeps a thing of the probe's own up, which falls once it is let go of; on VR in the primary hand" },
            grab);

        // -------------------------------------------------------------------------------------------------- out of power armor

        /**
         * The power armor's frame: the furniture with the keyword FurnitureTypePowerArmor.
         */
        RE::TESFurniture* findFrame()
        {
            for (auto* furniture : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>()) {
                bool isFrame = false;
                if (furniture) {
                    furniture->ForEachKeyword([&](RE::BGSKeyword* keyword) {
                        const char* name = keyword ? keyword->GetFormEditorID() : nullptr;
                        isFrame = name && std::string_view(name) == "FurnitureTypePowerArmor";
                        return isFrame ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
                    });
                }
                if (isFrame) {
                    return furniture;
                }
            }
            return nullptr;
        }

        enum class ArmorPhase : std::uint8_t
        {
            Loading,
            Entering,
            Leaving,
            Cleaning,
        };

        struct ArmorRun
        {
            ArmorPhase phase = ArmorPhase::Loading;
            RE::ObjectRefHandle frame;
            std::uint32_t since = 0;
            std::optional<Step> outcome;
        };

        /**
         * The player put into a frame of the probe's own, and out of it by ExitPowerArmor. When that doesn't work, the script function the game
         * has for it gets him out. The Pip-Boy, which can stay up on VR after a change of armor, is lowered before the frame goes.
         */
        Step exitPowerArmor(Context& ctx)
        {
            constexpr std::uint32_t LOADING_FRAMES = 300;
            constexpr std::uint32_t ENTERING_FRAMES = 600;
            // the armor's display and the animations come after the player counts as inside
            constexpr std::uint32_t INSIDE_FRAMES = 240;
            constexpr std::uint32_t LEAVING_FRAMES = 900;
            constexpr std::uint32_t ASK_FRAMES = 300;
            constexpr std::uint32_t CLOSE_FRAMES = 60;
            auto& run = ctx.state<ArmorRun>();
            const auto frame = run.frame ? run.frame.get() : RE::NiPointer<RE::TESObjectREFR>();
            const bool isInside = RE::PowerArmor::ActorInPowerArmor(player());
            const auto waited = ctx.frame() - run.since;
            const auto enter = [&](const ArmorPhase phase) {
                run.phase = phase;
                run.since = ctx.frame();
                return Step::next();
            };
            const auto end = [&](Step outcome) {
                run.outcome = std::move(outcome);
                return enter(ArmorPhase::Cleaning);
            };
            if (ctx.step() == 0) {
                auto* base = findFrame();
                if (isInside || !base) {
                    return Step::skip(isInside ? "the player is in power armor already" : "no power armor frame in the game's data");
                }
                const auto& at = player().data;
                const RE::NiPoint3 ahead{ at.location.x + std::sin(at.angle.z) * 150.0F, at.location.y + std::cos(at.angle.z) * 150.0F, at.location.z };
                run.frame = f4cf::game::placeInWorld(*base, ahead, at.angle.z + std::numbers::pi_v<float>);
                const auto placed = run.frame ? run.frame.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("the frame wasn't placed");
                }
                ctx.ownRef(placed->GetFormID());
                return Step::next();
            }
            switch (run.phase) {
            case ArmorPhase::Loading:
                if (!frame || !frame->Get3D()) {
                    return waited < LOADING_FRAMES ? Step::next() : end(Step::fail("the frame never loaded"));
                }
                RE::PowerArmor::SwitchToPowerArmor(player(), frame.get(), false);
                return enter(ArmorPhase::Entering);
            case ArmorPhase::Entering:
                if (!isInside) {
                    return waited < ENTERING_FRAMES ? Step::next() : end(Step::skip("the player never got into the frame"));
                }
                if (waited < INSIDE_FRAMES) {
                    return Step::next();
                }
                if (const auto why = actions::g_actionStarter.start(Action::ExitPowerArmor, {}); !why.empty()) {
                    return end(Step::fail(why));
                }
                return enter(ArmorPhase::Leaving);
            case ArmorPhase::Leaving:
                if (!isInside) {
                    return end(Step::pass(std::format("out after {} frames", waited)));
                }
                return waited < LEAVING_FRAMES ? Step::next() : end(Step::fail("the player stays in power armor. " + actions::g_actionStarter.lastProblem()));
            default: {
                if (isInside && waited < LEAVING_FRAMES) {
                    if (waited % ASK_FRAMES == 0) {
                        RE::Console::ExecuteCommand(R"(player.cf "Actor.SwitchToPowerArmor" none)");
                    }
                    return Step::next();
                }
                auto* pipboy = RE::PipboyManager::GetSingleton();
                const bool isPipboyOpen = RE::UI::GetSingleton()->GetMenuOpen(RE::PipboyMenu::MENU_NAME);
                if (waited < CLOSE_FRAMES || ((isPipboyOpen || pipboy->QPipboyActive()) && waited < LEAVING_FRAMES + ASK_FRAMES)) {
                    if (waited % CLOSE_FRAMES == CLOSE_FRAMES - 1) {
#ifdef ENABLE_FALLOUT_VR
                        if (isPipboyOpen) {
                            RE::UIMessageQueue::GetSingleton()->AddMessage(RE::PipboyMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                        } else if (pipboy->QPipboyActive()) {
                            pipboy->OnPipboyClosed();
                        }
#else
                        if (isPipboyOpen) {
                            pipboy->PlayPipboyCloseAnim(true);
                        }
#endif
                    }
                    return Step::next();
                }
                if (frame && !isInside) {
                    ctx.destroyRef(frame->GetFormID(), [&] {
                        f4cf::game::deleteReference(*frame);
                    });
                }
                ctx.note("at the end", std::format("in power armor {}, Pip-Boy {}", isInside, isPipboyOpen));
                return *run.outcome;
            }
            }
        }

        REBENCH_PROBE("R35b", "start-exit-power-armor", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 3600,
                .byName = true,
                .description = "ExitPowerArmor started without input takes the player out of a frame of the probe's own" },
            exitPowerArmor);

#ifndef ENABLE_FALLOUT_VR
        // ---------------------------------------------------------------------------------------- flat: aim, bash, point of view

        /**
         * The gun's own state says whether it is at the eye.
         */
        ActionCase aim()
        {
            return { .action = Action::Aim,
                .key = "SecondaryAttack",
                .measure =
                    [] {
                        const auto state = player().gunState;
                        return state == RE::GUN_STATE::kSighted || state == RE::GUN_STATE::kFireSighted ? 1.0F : 0.0F;
                    },
                .pressFrames = 90,
                .isHeld = true,
                .gun = Gun::Drawn,
                .lead = 30 };
        }

        /**
         * A bash is a tap of the throw's key, or its own action. Nothing else attacks meanwhile, so any attack is the bash. `action` is Throw for
         * the block, as one handler serves both.
         */
        ActionCase bash(const Action action)
        {
            return { .action = action,
                .key = "Melee",
                .measure =
                    [] {
                        return player().GetAttackState(RE::BGSEquipIndex{ 0 }) != RE::ATTACK_STATE_ENUM::kNone ? 1.0F : 0.0F;
                    },
                .gun = Gun::Drawn,
                .lead = 30,
                .quiet = 90 };
        }

        /**
         * Whether the camera is in the first person's state.
         */
        ActionCase pointOfView()
        {
            return { .action = Action::PointOfView,
                .key = "TogglePOV",
                .measure =
                    [] {
                        const auto* camera = RE::PlayerCamera::GetSingleton();
                        return camera->currentState.get() == camera->cameraStates[RE::CameraStates::kFirstPerson].get() ? 1.0F : 0.0F;
                    },
                .undo =
                    [] {
                        actions::g_actionStarter.start(Action::PointOfView, {});
                    } };
        }

        REBENCH_PROBE("R35b", "block-aim", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "the aim's button raises the gun to the eye, not while Aim is blocked" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, aim());
            });
        REBENCH_PROBE("R35b", "start-aim", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "Aim held without input raises the gun to the eye until it is let go of" },
            [](Context& ctx) -> Step {
                return startAction(ctx, aim());
            });
        REBENCH_PROBE("R35b", "block-bash", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "the bash key tapped bashes, not while Throw is blocked, which stops both" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, bash(Action::Throw));
            });
        REBENCH_PROBE("R35b", "start-bash", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "Bash started without input puts the player in an attack state" },
            [](Context& ctx) -> Step {
                return startAction(ctx, bash(Action::Bash));
            });
        REBENCH_PROBE("R35b", "block-point-of-view", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = ACTION_FRAMES,
                .description = "the point of view's key changes between the first and the third person's camera, not while PointOfView is blocked" },
            [](Context& ctx) -> Step {
                return blockAction(ctx, pointOfView());
            });
        REBENCH_PROBE("R35b", "start-point-of-view", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = ACTION_FRAMES, .description = "PointOfView started without input changes the camera, and back" },
            [](Context& ctx) -> Step {
                return startAction(ctx, pointOfView());
            });
#endif
    }
}
