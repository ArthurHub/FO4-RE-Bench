# Menus, input and sound

[Notation](README.md#notation).

## Menus

| Fact | Known from |
| --- | --- |
| `MenuControls::ForcePauseGame` (`OG 1307560`) doesn't pause: it presses the pause button, and `PauseMenu` opens some frames later | `S15/pause-and-resume` |
| It takes nothing on 1.10.163 and VR, a bool on 1.10.984, and a bool and the caller's name on 1.11, which 1.11.240 never reads | *read*, all four exes |
| On VR that press is dropped when the secondary wand is off, or while the Pip-Boy is active | `S15/pause-and-resume`; `VR 0x1326760` |
| A menu shown by a message may lack what its opener does. `FavoritesMenu` on VR makes no entries that way, because the game's own message carries a number, 12 for "none picked" (*read*), and flat's scope menu stays invisible without flag 2 | `S27`, `Sweep` probes |
| `UIUtils::ShowCraftingMenu` handles workbench types 2, 5, 7, 8 and 9 only | `S27` probes |
| `WorkbenchMenuBase`'s parameters aren't all zero by default: build them with the constructor | *read*; `small/init-params` |
| `SitWaitMenu` appears only when `PlayerCharacter::CanPassTime` allows it and the seat lacks both furniture keywords. Workshop seats carry one | `small` probes |
| `DisplayPlayerSpeechChallenge` shows a scene that isn't running only when the scene looks ahead | `R26` scene probes |
| VR's V.A.T.S. menu opens with nobody to aim at, and lists the parts of nobody but the one the weapon hand's ray hits: from `primaryWeaponOffsetNode` (with a melee weapon drawn `primaryWandNode`) along its Y. He also has to be alive, no teammate, faded in and more than a tenth visible to the headset | *read*, `VatsMenuObj::UpdateTargets` (`VR 0xBEF810`) |
| `VatsMenuObj::SetMenuState(1)` waits for the player to aim down the sights and goes on to 2 at once when there is nothing to wait for | *read*; `R41/thing-effects` |
| Flat's opens only when a valid target was drawn in the last frame. Neither asks whether he is hostile | *read*, `VATSMenu::HandleMenuButton` (`OG 7767`) |
| A session's first lockpicking brings a tutorial box 0.6 to 10 s after the menu closes | noted in `S15/lockpicking` |

## HUD and Pip-Boy

| Fact | Known from |
| --- | --- |
| VR's `HUDMenu` has no widgets: its constructor makes none | `R21/ui-hud-widget` |
| `HUDMenuUtils::WorldPtToScreenPt3` does nothing until the HUD has stored a camera. Give its output a value you can recognize | `S15/hud-colors` |
| The number at 0xE8 of `HUDComponentBase` is a fade rate, not an opacity | `S15/hud-widgets` |
| Flat's Pip-Boy ignores a hide message. `PipboyManager::PlayPipboyCloseAnim(true)` closes it. On VR `OnPipboyClosed` ends it | `S27/menus2-boot-sequence` |
| With the Pip-Boy left open the game ran at 30 fps and the physics clock three times too fast | seen once; `S5/physics-clock` with it closed is right |
| On VR a menu message doesn't start the Pip-Boy's manager. `PlayPipboyGenericOpenAnim` does | `Sweep` probes |
| `PlayHolotape` (`OG 634650`) is for scene holotapes and doesn't check the kind itself. It turns the pause of the current one over | `R22/fix-pipboy-holotape` |
| `ShowSubtitle` outside dialogue needs `bGeneralSubtitles:Interface` on | `S30` probes |
| `PlayerActivatePickRefEvent` has no value while the quick container takes the rollover's place. On VR only the seated rollover sends it | FO4-CommonLib commit ab53bcbe |
| A favorite slot remembers the kind of its item, also once the item is off it: the next one of that kind that comes into the inventory gets the slot, if it's free. That ends when the slot gets another item or the kind another slot (`FavoritesManager::storedFavTypes`) | *read*, `VR 0x12F1BE0`, AE 2248742, 2248761; seen with `R43/own-interface` on VR |

## Scaleform

| Fact | Known from |
| --- | --- |
| `BSGFxDisplayObjectScopedUpdate::SetAlpha` takes 0 to 100, not Flash's 0 to 1 | `R17b/misc-scoped-update`; `OG 480147` |
| Its `AlignHorizontal` and `AlignVertical` crash on an object without a bounds member. VR's pause panel has none | `R17b/misc-scoped-update` |
| `GetBounds` needs *another* display object as its space | `R4` probes |
| A movie's heap belongs to one thread. `SetCaptureThreadID` moves it | `R13/ui-menu-code` |
| No call of Scaleform's `Event::Wait` or `WaitCondition::Wait` was seen in 152 frames with the pause menu opened and closed | `D/scaleform-tree` |
| `BSScaleformManager::LoadMovie` takes one more argument on 1.11.240: whether to keep a movie at 16:9 | `R20/ui-load-movie` |
| 1.11.x's start menu has one more virtual at slot 17: a call through the declared slots 17 and up of `StartMenuBase` hits the wrong one | *read* |

## Input

| Fact | Known from |
| --- | --- |
| `BSInputEnableManager`'s lock is at 0x110 and its flags at 0x11C to 0x127, on every version | `R4/misc-input-force` |
| `BSInputEnableManager::EnableUserEvent` and `EnableOtherEvent` give no result. Ask `UserEventEnabled` or `OtherEventEnabled` afterwards | *read* |
| An event of a mod's own pushed on `BSInputEventQueue` stays linked behind the queue's event after the queue is cleared: unlink it | `R21/ui-input-queue` |
| 1.11's queue has its cursor-move events at 0x10B8, other versions at 0xB18 | `audit` probes |
| `ControlMap::MapToUserEvent` maps only an event whose user event is the string pool's `""`, and compares the pointers. A `BSFixedString` made without a text has none, so such an event is left as it is: give it `""` | *read*, `VR 0x1BB4370`; `R43/own-interface` |
| What each button starts, and how to block or start it without one: [game actions](game-actions.md) | *read* |
| `BSInputDeviceManager`: on VR `IsGamepadConnected` is false while its byte at 0x46 is set, that is while the gamepad is switched off | *read*, r24 |

## Sound

| Fact | Known from |
| --- | --- |
| `BSAudioUtil::ClampFadeTimeSeconds` answers in milliseconds, at most 65535 (`VR 0x1B70860`) | `R24/sound-helpers`; *read* |
| A sound's static attenuation differs between sounds of one record. Its emitter can stay at (0, 0, 0): what it follows is in `BSAudioManager::movingRefrMap` | noted in `R24/sound-follow` |
| A category's override set to 1 stays in the manager's map | noted in `R24/sound-overrides` |
| `BSAudioManager::FadeTo` changes a sound's `systemAttenuation`, not its `faderAttenuation` | `R38/sound-messages` |
| `BSSoundHandle::GetDuration` is 0 until the sound plays | `R38/sound-length` |
| Three counters say how many open menus pause sounds: one for the game's sounds, one for the radio, one for the player's voice. They lie next to each other, and a loading menu takes another way | *read*; `R38/answers-members` for the radio's |
| The console and the pause menu count for all three. The menus of bartering, books, containers, examining, leveling up, locks, sleeping, SPECIAL and terminals count for the game's sounds alone. The fader, the main menu and the Pip-Boy's opening count for none | *read*, `VR 0xCD6B00`, `VR 0xCD68C0`; `R40/sound-menu-counts` |
