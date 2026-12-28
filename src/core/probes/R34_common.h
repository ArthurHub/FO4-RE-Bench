#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "core/actions/ActionStarter.h"
#include "core/actions/ActionTable.h"
#include "core/probe/Probe.h"

// Round 34 (R34): the game's actions blocked and started below the controller's input. What the probes of an action share.
namespace re_bench::probe::r34
{
    /**
     * How the player's gun has to be for an action: any way, drawn, or put away.
     */
    enum class Gun : std::uint8_t
    {
        Any,
        Drawn,
        Holstered,
    };

    /**
     * What readyGun changed of the player, for putGunBack.
     */
    struct GunScene
    {
        RE::BGSObjectInstance before{ nullptr, nullptr };
        bool isBegun = false;
        bool isGiven = false;
        bool wasDrawn = false;
        std::uint32_t since = 0;
        std::uint32_t asked = 0;
        // the weapon's state, and since when
        RE::WEAPON_STATE state = RE::WEAPON_STATE::kSheathed;
        std::uint32_t stateSince = 0;
    };

    /**
     * A button's event for one frame, put on the game's input queue: down for the frame it is in since the press, or let go of after so many.
     * False when the button isn't there.
     */
    using Trigger = std::function<bool(Context& ctx, std::uint32_t frame, bool isDown)>;

    /**
     * An action a probe tries. `measure` is a number of the game's own that the action changes by `least` or more: the player's height, whether
     * a menu is open. `trigger` is the button that starts the action in the
     * game, held for `pressFrames`; without one it is the keyboard's key of the user event `key`. `undo` puts the player or the menu back. `prepare` runs once before
     * anything else and answers why the action can't be judged now, if it can't. `meanwhile` runs in each frame the action is waited for: what
     * it needs beside it, such as a walk for a sprint; its last call says that it is over. `renew` runs before each try: what a try uses up. The
     * gun is made ready as `gun` says before the first one, and put back after the last.
     * `isState`: the measure is a state, which has to be as it was before the next try; else a place, which only has to be still. `lead`: the frames
     * of `meanwhile` before the button goes down, or the start. `isWalk`: each try begins where the first did, as the cell's walls are near. `wait`: the action shows within this, or it didn't come. `quiet`: so long the measure is still between the tries.
     */
    struct ActionCase
    {
        actions::Action action = actions::Action::Count;
        std::string_view key;
        std::function<float()> measure;
        float least = 1.0F;
        std::function<void()> undo;
        std::function<std::optional<std::string>()> prepare;
        Trigger trigger;
        std::uint32_t pressFrames = 6;
        actions::StartArguments arguments;
        bool isHeld = false;
        std::function<void(bool isOver)> meanwhile;
        std::function<void()> renew;
        Gun gun = Gun::Any;
        bool isState = true;
        bool isWalk = false;
        std::uint32_t lead = 0;
        std::uint32_t wait = 300;
        std::uint32_t quiet = 45;
    };

    // the frames either probe takes at most
    inline constexpr std::uint32_t ACTION_FRAMES = 4000;

    ActionCase reload(std::string_view key);
    Step blockAction(Context& ctx, const ActionCase& action);
    Step startAction(Context& ctx, const ActionCase& action);
    std::optional<std::string> readyGun(Context& ctx, GunScene& scene, bool isDrawn, bool& isReady);
    void putGunBack(const GunScene& scene);
    bool pressKey(Context& ctx, std::string_view userEvent, std::uint32_t frame, bool isDown);

#ifdef ENABLE_FALLOUT_VR
    enum class Wand : std::uint8_t
    {
        Primary,
        Secondary,
    };

    // the buttons' numbers in OpenVR, the same for every kind of wand
    inline constexpr std::int32_t MENU_BUTTON = 0x01;
    inline constexpr std::int32_t GRIP = 0x02;
    inline constexpr std::int32_t STICK_CLICK = 0x20;
    inline constexpr std::int32_t TRIGGER = 0x21;

    /**
     * The kind of the wands, as VRWorldData::GetControllerKind numbers them.
     */
    enum class WandKind : std::uint32_t
    {
        Lighthouse = 0,
        Oculus = 1,
        WindowsMR = 2,
    };

    WandKind wandKind();
    bool pressWand(Wand wand, std::int32_t button, std::uint32_t frame, bool isDown);
    bool pushStick(Wand wand, RE::DIRECTION_VAL direction, std::uint32_t frame, bool isDown);
#endif
}
