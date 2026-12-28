#include "core/probes/R34_common.h"

#include <cmath>
#include <format>
#include <utility>

#include "core/actions/ActionHooks.h"
#include "core/game/Inventory.h"

namespace re_bench::probe::r34
{
    namespace
    {
        constexpr auto OWNER = "R34 probe";
        // an action shows within this, or it didn't come
        constexpr std::uint32_t WAIT = 180;
        // its measure has to be still for so long before the next try, and is waited for no longer than this: a reload takes over two seconds
        constexpr std::uint32_t QUIET = 45;
        constexpr std::uint32_t REST = 400;
        // what a button says it has been held for, in a frame
        constexpr float FRAME_SECONDS = 1.0F / 60.0F;

        enum class Phase : std::uint8_t
        {
            Prepare,
            Free,
            RestAfterFree,
            Blocked,
            FreeAgain,
            Started,
            RestAtEnd,
        };

        struct Run
        {
            Phase phase = Phase::Prepare;
            std::uint32_t since = 0;
            std::uint32_t quietSince = 0;
            float before = 0.0F;
            float furthest = 0.0F;
            // the frames of the press so far; the last one lets go of it
            std::uint32_t pressed = 0;
            std::optional<Step> outcome;
            GunScene gun;
        };

#ifdef ENABLE_FALLOUT_VR
        /**
         * The OpenVR device of a wand, by the game's own answer for each device: its handlers tell the wands apart by that number.
         */
        std::optional<std::int32_t> deviceOf(const Wand wand)
        {
            const auto& hands = RE::PlayerCharacter::GetSingleton()->vrState;
            const auto hand = static_cast<std::uint32_t>(wand == Wand::Primary ? hands.primaryWandHand : hands.secondaryWandHand);
            // as many as OpenVR has at most; the first is the headset
            constexpr std::uint32_t DEVICES = 64;
            for (std::uint32_t device = 1; device < DEVICES; ++device) {
                if (RE::VROpenVR::GetHandForTrackedDevice(device) == hand) {
                    return static_cast<std::int32_t>(device);
                }
            }
            return std::nullopt;
        }
#endif

        void enter(Context& ctx, Run& run, const ActionCase& action, const Phase phase)
        {
            run.phase = phase;
            if (action.renew && phase != Phase::RestAfterFree && phase != Phase::RestAtEnd) {
                action.renew();
            }
            run.since = run.quietSince = ctx.frame();
            run.before = action.measure();
            run.furthest = 0.0F;
            run.pressed = 0;
        }

        bool send(Context& ctx, const ActionCase& action, const std::uint32_t frame, const bool isDown)
        {
            return action.trigger ? action.trigger(ctx, frame, isDown) : pressKey(ctx, action.key, frame, isDown);
        }

        /**
         * One frame of the game's own trigger in this phase: the button is down for the case's frames, then let go of. False when there is none.
         */
        bool trigger(Context& ctx, Run& run, const ActionCase& action)
        {
            if (run.pressed > action.pressFrames) {
                return true;
            }
            const auto frame = run.pressed++;
            return send(ctx, action, frame, frame < action.pressFrames);
        }

        bool isLetGo(const Run& run, const ActionCase& action)
        {
            return run.pressed > action.pressFrames;
        }

        /**
         * Runs the case's own preparation and has the gun ready. Nothing while it goes on; else the step that ends the probe, or `isReady`.
         */
        std::optional<Step> prepare(Context& ctx, Run& run, const ActionCase& action, bool& isReady)
        {
            // a probe that timed out left its own block
            actions::g_actionHooks.blocks.allowAll(OWNER);
            isReady = action.gun == Gun::Any;
            if (!isReady) {
                if (const auto why = readyGun(ctx, run.gun, action.gun == Gun::Drawn, isReady)) {
                    return Step::skip(*why);
                }
            }
            if (isReady && action.prepare) {
                if (const auto why = action.prepare()) {
                    return Step::skip(*why);
                }
            }
            return std::nullopt;
        }

        bool hasHappened(Run& run, const ActionCase& action)
        {
            run.furthest = (std::max)(run.furthest, std::abs(action.measure() - run.before));
            return run.furthest >= action.least;
        }

        /**
         * Whether the measure has been still for a while, or it is no use to wait on.
         */
        bool isAtRest(Context& ctx, Run& run, const ActionCase& action)
        {
            const auto now = action.measure();
            if (std::abs(now - run.before) > action.least / 4.0F) {
                run.before = now;
                run.quietSince = ctx.frame();
            }
            return ctx.frame() - run.quietSince >= QUIET || ctx.frame() - run.since >= REST;
        }

        /**
         * The outcome once the player is still, with his gun as it was.
         */
        Step finish(Context& ctx, Run& run, const ActionCase& action)
        {
            if (!isAtRest(ctx, run, action)) {
                return Step::next();
            }
            putGunBack(run.gun);
            return *run.outcome;
        }

        /**
         * Lets the action go, undoes it, and keeps the outcome until the player or the menu is still again.
         */
        Step end(Context& ctx, Run& run, const ActionCase& action, Step outcome)
        {
            const bool isDone = run.furthest >= action.least;
            if (run.pressed > 0 && !isLetGo(run, action)) {
                send(ctx, action, run.pressed, false);
            }
            actions::g_actionHooks.blocks.allow(OWNER, action.action);
            actions::g_actionStarter.release(action.action);
            enter(ctx, run, action, Phase::RestAtEnd);
            if (isDone && action.undo) {
                action.undo();
            }
            run.outcome = std::move(outcome);
            return Step::next();
        }

        std::string measured(const Run& run, const ActionCase& action)
        {
            return std::format("{:.2f} of {:.2f}", run.furthest, action.least);
        }
    }

    /**
     * Has a gun with rounds in the player's hand, drawn or put away: his own, or a 10mm pistol given to him. Called each frame until `isReady`;
     * answers what keeps it from that.
     */
    std::optional<std::string> readyGun(Context& ctx, GunScene& scene, const bool isDrawn, bool& isReady)
    {
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr std::uint32_t ROUNDS = 24;
        // a draw takes some seconds the first time; asked again when it was lost
        constexpr std::uint32_t LIMIT = 600;
        constexpr std::uint32_t ASK_AGAIN = 180;
        auto& player = *RE::PlayerCharacter::GetSingleton();
        const RE::BGSEquipIndex hand{ 0 };
        const auto state = player.GetWeaponState();
        auto held = player.GetCurrentWeapon(hand);
        const auto* weapon = held.object ? held.object->As<RE::TESObjectWEAP>() : nullptr;
        if (!scene.isBegun) {
            scene.isBegun = true;
            scene.since = ctx.frame();
            scene.wasDrawn = state == RE::WEAPON_STATE::kDrawn;
            if (!weapon || !weapon->weaponData.ammo) {
                auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                if (!pistol) {
                    return "no gun in the hand, and no 10mm pistol to give";
                }
                scene.before = held;
                scene.isGiven = true;
                if (player.GetInventoryObjectCount(pistol) == 0) {
                    f4cf::game::addToInventory(player, *pistol, 1);
                }
                RE::ActorEquipManager::GetSingleton()->EquipObject(&player, RE::BGSObjectInstance(pistol, nullptr), 0, 1, nullptr, false, false, false, true, false);
            }
            return std::nullopt;
        }
        if (ctx.frame() - scene.since > LIMIT) {
            return isDrawn ? "the player doesn't draw a gun here" : "the player doesn't put his gun away here";
        }
        if (!weapon || !weapon->weaponData.ammo) {
            return std::nullopt;
        }
        if (state == (isDrawn ? RE::WEAPON_STATE::kDrawn : RE::WEAPON_STATE::kSheathed)) {
            if (player.GetInventoryObjectCount(weapon->weaponData.ammo) < ROUNDS) {
                f4cf::game::addToInventory(player, *weapon->weaponData.ammo, ROUNDS);
            }
            isReady = true;
        } else if (scene.asked == 0 || ctx.frame() - scene.asked > ASK_AGAIN) {
            scene.asked = ctx.frame();
            player.DrawWeaponMagicHands(isDrawn);
        }
        return std::nullopt;
    }

    /**
     * The player's weapon as it was before readyGun, drawn or not. One who had none keeps the pistol.
     */
    void putGunBack(const GunScene& scene)
    {
        if (!scene.isBegun) {
            return;
        }
        auto& player = *RE::PlayerCharacter::GetSingleton();
        if (scene.isGiven && scene.before.object) {
            RE::ActorEquipManager::GetSingleton()->EquipObject(&player, scene.before, 0, 1, nullptr, false, false, false, true, false);
        }
        if (player.GetWeaponMagicDrawn() != scene.wasDrawn) {
            player.DrawWeaponMagicHands(scene.wasDrawn);
        }
    }

    /**
     * One frame of the keyboard's key, or the mouse's button, of a user event, on the game's own input queue. False without one.
     */
    bool pressKey(Context& ctx, const std::string_view userEvent, const std::uint32_t frame, const bool isDown)
    {
        if (userEvent.empty()) {
            return false;
        }
        for (const auto device : { RE::INPUT_DEVICE::kKeyboard, RE::INPUT_DEVICE::kMouse }) {
            // a map entry without a key of the device has 0xFF
            const auto key = RE::ControlMap::GetSingleton()->GetMappedKey(userEvent, device);
            if (key != RE::ControlMap::kInvalid) {
                if (isDown && frame == 0) {
                    ctx.note(std::format("{} is on", userEvent), std::format("device {} key {:X}", std::to_underlying(device), key));
                }
                RE::BSInputEventQueue::GetSingleton()->AddButtonEvent(device, 0, static_cast<std::int32_t>(key), isDown ? 1.0F : 0.0F, static_cast<float>(frame) * FRAME_SECONDS);
                return true;
            }
        }
        return false;
    }

#ifdef ENABLE_FALLOUT_VR
    WandKind wandKind()
    {
        return static_cast<WandKind>(RE::VRWorldData::GetSingleton()->GetControllerKind());
    }

    /**
     * One frame of a wand's button, as the wand's own device queues it.
     */
    bool pressWand(const Wand wand, const std::int32_t button, const std::uint32_t frame, const bool isDown)
    {
        const auto id = deviceOf(wand);
        if (!id) {
            return false;
        }
        // the devices of the three kinds follow each other in the order of the kinds
        const auto device = static_cast<RE::INPUT_DEVICE>(std::to_underlying(RE::INPUT_DEVICE::kVive) + static_cast<std::int32_t>(wandKind()));
        RE::BSInputEventQueue::GetSingleton()->AddButtonEvent(device, *id, button, isDown ? 1.0F : 0.0F, static_cast<float>(frame) * FRAME_SECONDS);
        return true;
    }

    /**
     * One frame of a wand's stick pushed all the way, as the wand's own device queues it: a gamepad's stick, the left or the right one by the
     * hand. False on wands without a stick.
     */
    bool pushStick(const Wand wand, const RE::DIRECTION_VAL direction, const std::uint32_t frame, const bool isDown)
    {
        const auto id = deviceOf(wand);
        if (!id || wandKind() == WandKind::Lighthouse) {
            return false;
        }
        const bool isRight = RE::VROpenVR::GetHandForTrackedDevice(static_cast<std::uint32_t>(*id)) == 1;
        const float length = isDown ? 1.0F : 0.0F;
        const float x = direction == RE::DIRECTION_VAL::kRight ? length : direction == RE::DIRECTION_VAL::kLeft ? -length : 0.0F;
        const float y = direction == RE::DIRECTION_VAL::kUp ? length : direction == RE::DIRECTION_VAL::kDown ? -length : 0.0F;
        RE::BSInputEventQueue::GetSingleton()->AddThumbstickEvent(*id,
            isRight ? RE::ThumbstickEvent::kRight : RE::ThumbstickEvent::kLeft,
            x,
            y,
            frame == 0 ? RE::DIRECTION_VAL::kNone : direction,
            isDown ? direction : RE::DIRECTION_VAL::kNone);
        return true;
    }
#endif

    /**
     * The game's own trigger works, does nothing while the action is blocked, and works again after. Without the first there is nothing to
     * judge, and the probe skips.
     */
    Step blockAction(Context& ctx, const ActionCase& action)
    {
        auto& run = ctx.state<Run>();
        const auto passed = ctx.frame() - run.since;
        if (action.meanwhile && run.phase != Phase::Prepare && run.phase != Phase::RestAtEnd) {
            action.meanwhile();
        }
        switch (run.phase) {
        case Phase::Prepare:
            if (bool isReady = false; const auto problem = prepare(ctx, run, action, isReady)) {
                return *problem;
            } else if (isReady) {
                enter(ctx, run, action, Phase::Free);
            }
            return Step::next();
        case Phase::Free:
            if (!trigger(ctx, run, action)) {
                return Step::skip("the game has no key for this action");
            }
            // the key is let go of before the undo, which may close the menu that would get the release
            if (hasHappened(run, action) && isLetGo(run, action)) {
                ctx.note("free", measured(run, action));
                enter(ctx, run, action, Phase::RestAfterFree);
                if (action.undo) {
                    action.undo();
                }
                return Step::next();
            }
            return passed < WAIT ? Step::next() : end(ctx, run, action, Step::skip("the game's own trigger did nothing here: " + measured(run, action)));
        case Phase::RestAfterFree:
            if (!isAtRest(ctx, run, action)) {
                return Step::next();
            }
            if (const auto why = actions::g_actionHooks.hookFor(action.action); !why.empty()) {
                return end(ctx, run, action, Step::fail(why));
            }
            actions::g_actionHooks.blocks.block(OWNER, action.action);
            enter(ctx, run, action, Phase::Blocked);
            return Step::next();
        case Phase::Blocked:
            trigger(ctx, run, action);
            if (hasHappened(run, action)) {
                return end(ctx, run, action, Step::fail("blocked, and it still happened: " + measured(run, action)));
            }
            if (passed < WAIT) {
                return Step::next();
            }
            ctx.note("blocked", measured(run, action));
            actions::g_actionHooks.blocks.allow(OWNER, action.action);
            enter(ctx, run, action, Phase::FreeAgain);
            return Step::next();
        case Phase::FreeAgain:
            trigger(ctx, run, action);
            if (hasHappened(run, action) && isLetGo(run, action)) {
                return end(ctx, run, action, Step::pass("works, blocked, works again"));
            }
            return passed < WAIT ? Step::next() : end(ctx, run, action, Step::fail("it doesn't come back once it is allowed: " + measured(run, action)));
        default:
            return finish(ctx, run, action);
        }
    }

    /**
     * The action comes without any input, and while the game's own trigger of it is blocked, where it can be: what a rebinding needs.
     */
    Step startAction(Context& ctx, const ActionCase& action)
    {
        auto& run = ctx.state<Run>();
        if (run.phase == Phase::RestAtEnd) {
            return finish(ctx, run, action);
        }
        if (action.meanwhile && run.phase != Phase::Prepare) {
            action.meanwhile();
        }
        if (run.phase == Phase::Prepare) {
            bool isReady = false;
            if (const auto problem = prepare(ctx, run, action, isReady)) {
                return *problem;
            }
            if (!isReady) {
                return Step::next();
            }
            if (actions::g_actionHooks.hookFor(action.action).empty()) {
                actions::g_actionHooks.blocks.block(OWNER, action.action);
                ctx.note("blocked meanwhile", "yes");
            }
            enter(ctx, run, action, Phase::Started);
            const auto why = action.isHeld ? actions::g_actionStarter.hold(action.action, action.arguments) : actions::g_actionStarter.start(action.action, action.arguments);
            return why.empty() ? Step::next() : end(ctx, run, action, Step::fail(why));
        }
        if (hasHappened(run, action)) {
            return end(ctx, run, action, Step::pass(measured(run, action)));
        }
        if (ctx.frame() - run.since < WAIT) {
            return Step::next();
        }
        return end(ctx, run, action, Step::fail(std::format("it didn't happen: {}. {}", measured(run, action), actions::g_actionStarter.lastProblem())));
    }
}
