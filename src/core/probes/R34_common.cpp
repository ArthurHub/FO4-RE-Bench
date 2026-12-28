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
        // what the player or a menu needs at most to be as before
        constexpr std::uint32_t REST = 900;
        // an undo that came while the game was still busy with the action is asked for again
        constexpr std::uint32_t UNDO_AGAIN = 120;
        // what a button says it has been held for, in a frame
        constexpr float FRAME_SECONDS = 1.0F / 60.0F;

        enum class Phase : std::uint8_t
        {
            Prepare,
            Lead,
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
            std::uint32_t undone = 0;
            // the measure at the start of the first try, and of the present one
            float home = 0.0F;
            RE::NiPoint3 place;
            float before = 0.0F;
            float furthest = 0.0F;
            // the frames of the press so far; the last one lets go of it
            std::uint32_t pressed = 0;
            std::optional<Step> outcome;
            GunScene gun;
        };

#ifdef ENABLE_FALLOUT_VR
        std::optional<std::int32_t> deviceOf(const Wand wand)
        {
            const auto& hands = RE::PlayerCharacter::GetSingleton()->vrState;
            return actions::deviceOfHand(static_cast<std::uint32_t>(wand == Wand::Primary ? hands.primaryWandHand : hands.secondaryWandHand));
        }
#endif

        void enter(Context& ctx, Run& run, const ActionCase& action, const Phase phase)
        {
            run.phase = phase;
            if (action.isWalk) {
                RE::PlayerCharacter::GetSingleton()->SetPosition(run.place, true);
            }
            // the lead of a start is its try's beginning
            if (action.renew && phase != Phase::RestAfterFree && phase != Phase::RestAtEnd && phase != Phase::Started) {
                action.renew();
            }
            run.since = run.quietSince = ctx.frame();
            run.before = action.measure();
            if (phase == Phase::Free || phase == Phase::Started) {
                run.home = run.before;
            }
            run.furthest = 0.0F;
            run.pressed = 0;
        }

        bool send(Context& ctx, const ActionCase& action, const std::uint32_t frame, const bool isDown)
        {
            return action.trigger ? action.trigger(ctx, frame, isDown) : pressKey(ctx, action.key, frame, isDown);
        }

        /**
         * One frame of the game's own trigger in this phase: after the case's lead the button is down for its frames, then let go of. False when
         * there is none.
         */
        bool trigger(Context& ctx, Run& run, const ActionCase& action)
        {
            if (ctx.frame() - run.since < action.lead) {
                return true;
            }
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
            run.place = RE::PlayerCharacter::GetSingleton()->data.location;
            return std::nullopt;
        }

        bool hasHappened(Run& run, const ActionCase& action)
        {
            run.furthest = (std::max)(run.furthest, std::abs(action.measure() - run.before));
            return run.furthest >= action.least;
        }

        bool isWaiting(Context& ctx, const Run& run, const ActionCase& action)
        {
            return ctx.frame() - run.since < action.wait + action.lead;
        }

        bool isAway(const Run& run, const ActionCase& action)
        {
            return std::abs(action.measure() - run.home) > action.least / 2.0F;
        }

        void undo(Context& ctx, Run& run, const ActionCase& action)
        {
            run.undone = ctx.frame();
            if (action.undo) {
                action.undo();
            }
        }

        bool isOverdue(Context& ctx, const Run& run)
        {
            return ctx.frame() - run.since >= REST;
        }

        /**
         * Whether the measure has been still for a while: a state where it was before the first try, which the undo is repeated for; a place
         * wherever it is.
         */
        bool isAtRest(Context& ctx, Run& run, const ActionCase& action)
        {
            if (action.isState) {
                if (isAway(run, action)) {
                    run.quietSince = ctx.frame();
                    if (ctx.frame() - run.undone >= UNDO_AGAIN) {
                        undo(ctx, run, action);
                    }
                }
            } else if (const auto now = action.measure(); std::abs(now - run.before) > action.least / 4.0F) {
                run.before = now;
                run.quietSince = ctx.frame();
            }
            return ctx.frame() - run.quietSince >= action.quiet;
        }

        /**
         * The outcome once the player is still, with his gun as it was.
         */
        Step finish(Context& ctx, Run& run, const ActionCase& action)
        {
            if (!isAtRest(ctx, run, action) && !isOverdue(ctx, run)) {
                return Step::next();
            }
            if (action.isState && isAway(run, action)) {
                ctx.note("left", "the undo didn't put it back");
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
            if (action.meanwhile) {
                action.meanwhile(true);
            }
            enter(ctx, run, action, Phase::RestAtEnd);
            if (action.isState ? isAway(run, action) : isDone) {
                undo(ctx, run, action);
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
        constexpr std::uint32_t LIMIT = 900;
        constexpr std::uint32_t ASK_AGAIN = 180;
        auto& player = *RE::PlayerCharacter::GetSingleton();
        const RE::BGSEquipIndex hand{ 0 };
        const auto state = player.GetWeaponState();
        // the probe before may have asked for a change that hasn't begun
        constexpr std::uint32_t SETTLED = 30;
        // the state says drawn well before the arms are ready to shoot or reload
        constexpr std::uint32_t READY = 200;
        if (scene.stateSince == 0 || state != scene.state) {
            scene.state = state;
            scene.stateSince = ctx.frame() + 1;
        }
        const auto settled = ctx.frame() + 1 - scene.stateSince;
        if (!scene.isBegun && settled < SETTLED) {
            return std::nullopt;
        }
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
            if (settled < (isDrawn ? READY : SETTLED)) {
                return std::nullopt;
            }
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
     * A reload: the gun's state says so, or it has more rounds than the few each try leaves in it. An undo ends no reload, so the tries are
     * further apart than one takes.
     */
    ActionCase reload(const std::string_view key)
    {
        constexpr std::uint32_t LEFT = 3;
        const auto empty = [] {
            RE::PlayerCharacter::GetSingleton()->SetCurrentAmmoCount(RE::BGSEquipIndex{ 0 }, LEFT);
        };
        return { .action = actions::Action::Reload,
            .key = key,
            .measure =
                [] {
                    auto& player = *RE::PlayerCharacter::GetSingleton();
                    return player.gunState == RE::GUN_STATE::kReloading || player.GetCurrentAmmoCount(RE::BGSEquipIndex{ 0 }) > LEFT ? 1.0F : 0.0F;
                },
            .undo = empty,
            .renew = empty,
            .gun = Gun::Drawn,
            .lead = 30,
            .wait = 500,
            .quiet = 300 };
    }

    /**
     * The game's own trigger works, does nothing while the action is blocked, and works again after. Without the first there is nothing to
     * judge, and the probe skips.
     */
    Step blockAction(Context& ctx, const ActionCase& action)
    {
        auto& run = ctx.state<Run>();
        if (action.meanwhile && run.phase != Phase::Prepare && run.phase != Phase::RestAtEnd) {
            action.meanwhile(false);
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
                undo(ctx, run, action);
                return Step::next();
            }
            return isWaiting(ctx, run, action) ? Step::next() : end(ctx, run, action, Step::skip("the game's own trigger did nothing here: " + measured(run, action)));
        case Phase::RestAfterFree:
            if (!isAtRest(ctx, run, action)) {
                if (!isOverdue(ctx, run)) {
                    return Step::next();
                }
                if (action.isState) {
                    return end(ctx, run, action, Step::fail("it works, and can't be undone for the next try"));
                }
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
            if (isWaiting(ctx, run, action)) {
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
            return isWaiting(ctx, run, action) ? Step::next() : end(ctx, run, action, Step::fail("it doesn't come back once it is allowed: " + measured(run, action)));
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
            action.meanwhile(false);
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
            enter(ctx, run, action, Phase::Lead);
            return Step::next();
        }
        if (run.phase == Phase::Lead) {
            if (ctx.frame() - run.since < action.lead) {
                return Step::next();
            }
            // a walk that has begun goes on
            const auto place = std::exchange(run.place, RE::PlayerCharacter::GetSingleton()->data.location);
            enter(ctx, run, action, Phase::Started);
            run.place = place;
            const auto why = action.isHeld ? actions::g_actionStarter.hold(action.action, action.arguments) : actions::g_actionStarter.start(action.action, action.arguments);
            return why.empty() ? Step::next() : end(ctx, run, action, Step::fail(why));
        }
        if (hasHappened(run, action)) {
            return end(ctx, run, action, Step::pass(measured(run, action)));
        }
        if (isWaiting(ctx, run, action)) {
            return Step::next();
        }
        return end(ctx, run, action, Step::fail(std::format("it didn't happen: {}. {}", measured(run, action), actions::g_actionStarter.lastProblem())));
    }
}
