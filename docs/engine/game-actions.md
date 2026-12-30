# Game actions: from the button to what it does

How a button reaches an action in the game, where a mod can stop it without touching the input, and what to call to start it with no
input at all. "Game action" is anything a button starts: a jump, but also the pause menu.

[Notation](README.md#notation). Every fact here is *read* in the exes (VR 1.2.72, 1.10.163, 1.10.984, 1.11.240) unless it says
**proven** (a probe or a mod showed it in the running game) or **assumed** (it fits, but nobody checked). [What the probes showed](#what-the-probes-showed)
on VR and 1.11.240 is below. [The design](../game-actions-design.md) says how a mod could use this,
and how to try it with the bench. The framework's [`core/actions/`](../../external/FO4-CommonFramework/src/core/actions/README.md) does it.

## The short version

- There is no one gate for all actions. There is one *kind* of place: every handler is asked `ShouldHandleEvent(event)`, slot 1 of its
  vtable on every version, before it gets an event. Answer false there and that action doesn't happen; the controller, other mods and the
  game's other uses of the same button go on.
- A few handlers serve several actions. There the one call that starts the action is hooked instead: pause, console, workshop, reload, VATS.
- To start an action, call what the handler calls, inside the game's own input pass. No event is needed for most.
- The game's own switches (quests, scenes, menus) are checked by the handlers, not by the functions behind them. Whoever starts an
  action has to ask them: `BSInputEnableManager::UserEventEnabled` and `OtherEventEnabled`.

## The path of a button

| Step | Where | What is decided |
| --- | --- | --- |
| 1. The device's state becomes events: button, stick, touchpad, motion | `BSInputDeviceManager`; on VR each wand is a device, and the event's `deviceID` is its OpenVR index | Pressed, held for so many seconds, let go of |
| 2. The event gets a name | `BSInputEventQueue::PushOntoInputQueue` (`ID 1011775`) calls `ControlMap::MapToUserEvent` (`ID 647956`, `VR 0x1BB4370`), its only caller | (device, button) to a user event such as `Jump`, by the topmost input context that has it. If the enable layers forbid that name the event is marked `disabled` |
| 3a. The player's pass | `PlayerControls::PerformInputProcessing` (`OG 663896`, `NG 2234814`, `VR 0xFC1FD0`), main thread | `ShouldProcessPlayerInput`, then each handler |
| 3b. The menus' pass, in a job | `MenuControls` (`OG 1280156`, `NG 2249386`, `VR 0x1323610`), then the cursor, then `UI` (`OG 1274823`, `NG 2284776`, `VR 0x20CD730`), then `PipboyManager` | Which buttons open menus; what the open menus get |
| 4. A handler | `ShouldHandleEvent`, then the virtual of the event's type (`OnButtonEvent`, `OnThumbstickEvent`, ...) | Whether, which hand, tap or hold |
| 5. The action | `PlayerControls::DoAction`, an actor's function, or a message to a menu | |

**On VR step 2 does nothing useful for the wands.** The control map gives their buttons only generic names: `WandTrigger`, `WandGrip`, and on Oculus `WandAccept`,
`WandBack`, `WandThumbClick`. What a wand button means is written into each handler: it compares the generic name, asks which hand
the event's device is (`VROpenVR::GetHandForTrackedDevice`), compares that with the player's `primaryWandHand` and `secondaryWandHand`, and looks at
the kind of controller (`VRWorldData::GetControllerKind`: 0 Lighthouse, 1 Oculus, 2 Windows Mixed Reality) and the player's state.

**Holds and combinations** are decided in the handlers too, from the event's `heldDownSecs` and a setting:

| Setting | What it parts |
| --- | --- |
| `fEnterWorkshopDelay` (1.5 s) | VR: pause menu or workshop |
| `fVANSButtonHeldThreshold` | VATS or the way to the quest (V.A.N.S.) |
| `fThrowDelay` (0.3 s) | flat: bash or grenade; VR: when the grenade is in the hand |
| `fReloadReadyDelay` | flat: reload or holster |
| `fAlternateFurnitureExitDelay` (0.4 s) | jump, or leaving furniture |

A wand's stick comes as a gamepad's `ThumbstickEvent`, the left or the right one by the hand, with the wand's device in it. A press on a Vive's pad is an event of its own type.

**VR's handlers still have the flat game's code, but most of it is dead.** They ask `VR 0xF0A130` whether the player uses wands, and it always answers yes. So on VR only these flat
names do anything, from a key or from a control map that gives them to a wand's button: `Jump`, `ReadyWeapon`, `ToggleAlwaysRun`, `Console`, `Quicksave`, `Quickload`.
`Pause`, the wands' own menu button, does something only when it comes from a wand. `Sneak`, `Sprint`,
`Activate`, `Melee`, `PrimaryAttack`, `Forward`, `AutoMove`, `Quickkeys` and `TogglePOV` reach their handler and are refused.

**Changing the control map at run time** works: `ControlMap::RemapButton` (`ID 11351`), and the maps are plain data. On flat that is what the game's own menu does. On VR it is a
weak tool: it helps only with the names above, and a map entry knows the button, not the hand, the hold or the situation. The generic name is lost for everything else that used it. `ControlMap` has 177 references in the VR exe:
the button hints of the menus, the HUD's quick container and rollover texts read the same map (`GetButtonNameFromUserEvent`), so
flat hints follow a remapping. VR's hints for the wands' hard-coded uses don't.

## Is there one gate?

Not for everything. Four things look like one:

| Gate | Stops | Doesn't stop |
| --- | --- | --- |
| `PlayerControls::blockPlayerInput`, inside `ShouldProcessPlayerInput` (`OG 463069`, `VR 0xFC21D0`, inlined later) | every player handler, looking and moving included | menus, the Pip-Boy, pause, console, saving, VATS' button |
| Input enable layers (`BSInputEnableManager`, flags below) | the actions whose handler asks. This is what quests use | what a mod starts itself; VR's wand jump, whose handler doesn't ask for `kJumping` |
| `BSInputEventUser::inputEventHandlingEnabled` of one handler | that handler whole | nothing else, but the game writes it too: the pass for seats toggles one |
| `PlayerControls::DoAction` (`OG 818081`, `NG 2234796`, `VR 0xFC07E0`) | nothing as a gate: jump, sprint, drawing, activating and all menus don't come through it | |

So a mod that blocks one action needs one place for each. Because its hook only ever says "no" and else asks the original, a quest that
switched the action off still has it off.

What each action asks of the layers (user event flag, other event flag):

| Actions | User event | Other event |
| --- | --- | --- |
| Move, sprint, run toggle, auto-move | 0x1 movement | |
| Look and turn | 0x2 | |
| Activate, grab, leaving power armor | 0x4 | 0x2; grabbing 0x80 too |
| Pause, favorites, wait | 0x8 menus | favorites 0x20 |
| Console, screenshot | 0x10 | |
| Point of view | 0x20 | |
| Attack, aim, throw, bash, reload, draw | 0x40 fighting | |
| Sneak | 0x80 | |
| Pip-Boy | 0x100, flat also 0x8 | |
| Jump | 0x401 | |
| VATS | 0x840 | 0x10 |
| Pip-Boy light | | 0x40 |

## What the player does

`Block` names the handler whose slot 1 says no. `Start` is what to call, on the game's main thread in the player's input pass (see
[when](#when-and-where-to-start)). The VR buttons are the ones the handlers have written in, by
kind of controller: L Lighthouse, O Oculus, W Windows Mixed Reality. "Primary" is the wand with the weapon.

| Action | VR's button | Block, and what else stops | Start | It skips | End |
| --- | --- | --- | --- | --- | --- |
| Jump | L secondary trigger; O, W primary stick up | `JumpHandler` | `Actor::Jump(-FLT_MAX)` (`OG 1394576`, `NG 2229650`, `VR 0xDC4050`) | the handler's check for ground, mount and swimming | by itself |
| Sneak | L secondary grip; O, W primary stick down | `SneakHandler`. VR: also swimming down and taking a holotape | `DoAction(kActionSneak, kTry)` toggles | VR's check for busy menus | again, or `Actor::StopSneaking` |
| Sprint | secondary wand: L pad pressed, O stick pressed, W grip. Only once he walks: the handler looks at the frame before | `SprintHandler` | `StopSneaking`, then `PlayerCharacter::ToggleControllerSprint` (`OG 1266044`, `NG 2233198`) if `GetWantSprinting` or not `GetMobilityCrippled`. While he stands the game drops the wish at once | nothing else | toggle again, or stop walking |
| Always run | none; the key works | `ToggleRunHandler` | flip `PlayerControlsData::running` | | flip |
| Auto-move | none, and its handler refuses the key | `AutoMoveHandler`, flat only | flip `PlayerControlsData::autoMove` | | flip |
| Move | secondary pad or stick | `MovementHandler` | write `data.moveInputVec` each frame, after the game's handlers | | stop writing: the pass begins with zero |
| Turn | primary pad or stick, by `iRotationType:VR`: 1 snap, 2 at once, 3 smooth | `LookHandler`. Turning the head isn't input and goes on | flat: `data.lookInputVec`. VR: `VRWorldData::SetYaw` (**proven**) each frame, or once by the snap's angle | the fade of the game's snap turn | stop writing |
| Teleport | VR only: pad, by its setting | `TeleportHandler` | **no**: no call found that does it without the handler's own aiming | | |
| Swim | VR only: wand strokes and buttons | the swim handler | **no**: only the handler's own events do it | | |
| Activate | the hand that points: L, W pad pressed, O `WandAccept` | `ActivateHandler`. **Also grab, leaving power armor and the long "hold to use"** | flat: `ActivatePickRef`. VR: `PlayerCharacter::ActivatePickRefOfHand(hand)` (`VR 0xEF8B00`), which answers whether there was something | the layers | by itself |
| Grab | hold the same | with Activate only | flat `StartGrabObject` (`OG 582188`, `NG 2233044`); VR `StartGrabObjectVR(hand)` | the delay | `DestroyMouseSprings`; VR `DestroyHandMouseSprings(hand)` |
| Leave power armor | hold the same | with Activate only | `PowerArmor::SwitchFromPowerArmorStart(player)` | the delay and the handler's checks | by itself |
| Attack | primary trigger | `AttackBlockHandler`, events that aren't `SecondaryAttack` | hand the handler an event `PrimaryAttack` (below): one press shoots, holding is automatic fire or, with a melee weapon, the power attack | the wand's hand | the event's release, always |
| Aim, block | flat only. VR aims with the wand; a scope is looked through | the same, `SecondaryAttack` | the same with `SecondaryAttack` | | the release |
| Hold the breath | VR: primary grip while scoped; flat not read | VR: `ReadyWeaponHandler`; no place of its own | not made: a bit of the player (`+0x12A1`, 0x8) and a sound | | |
| Grenade, mine | VR: primary grip held; flat: hold the bash key | `MeleeThrowHandler`. Flat: also bash | an event `Melee` to the handler, held past `fThrowDelay`, then let go of | | the release throws |
| Bash | flat: tap. **VR has no button for it**, only the swing | with the throw | flat: `DoAction` 0x3E, else 0x70 | | by itself |
| Draw, holster | VR: primary trigger or grip while sheathed; flat: hold reload | `ReadyWeaponHandler`: also reload, on VR the breath and playing a holotape one looks at | virtual `DrawWeaponMagicHands(bool)` | | the other bool |
| Reload | VR: primary grip; flat: tap | the call of `DoAction` in the handler (`HookSites::ReloadButtonAction`): reload alone | `DoAction(kActionReload, kTry)` | | by itself |
| Point of view | flat only. VR's handler refuses everything | slot 1 of the camera's first and third person states, for `TogglePOV` alone: they take the zoom too. `TogglePOVHandler` only says that the button may change it, and starts the workshop | an event `TogglePOV`, pressed and let go of, to `TogglePOVHandler` and to the state the camera is in: that one changes it (**proven**) | | again |
| Pip-Boy light | VR: secondary wand held, L grip, O, W trigger; flat: hold Tab | VR: `PipboyLightHandler`. Flat: only with the Pip-Boy's | `TaskQueueInterface::QueueTogglePipboyLight` (**proven**; the framework uses it) | | again |
| Weapon switch | the favorites | with the favorites | `FavoritesManager::UseQuickkeyItem` | the menu | |

Power attack and critical hit are no buttons of their own: the first is a held attack, the second is in VATS.

## What opens a menu, and the system's actions

| Action | VR's button | Block | Start | A message by name instead |
| --- | --- | --- | --- | --- |
| Pause menu | menu button of the secondary wand | the call in `MenuOpenHandler` (`HookSites::PauseButtonToggle`) | `PauseMenu::TogglePauseMenu()` (`OG 466621`, `NG 2223963`, `VR 0xB8A7A0`) | opens it, but skips: not while a control is remapped, not while a menu forbids it, not at a loading door, favorites closed first |
| Pip-Boy | secondary wand: L a zone of the pad, O, W the trigger let go of; and touching the wrist | `PipboyHandler`. Flat: also the light. Leave events through while it is open, or it can't be closed | flat `PlayPipboyOpenAnim(name)`; VR `PipboyManager::OpenPipboyVR(name)` (`VR 0xC32840`) | flat: no animation, no manager. VR: a menu that the manager knows nothing of (**proven**) |
| Pip-Boy on a page | | | set `PipboyMenu::GetCurrentPage()` first: 0 STAT, 1 INV, 2 DATA, 3 MAP, 4 RADIO | |
| Favorites | primary wand: L, W pad pressed, O stick pressed | `FavoritesManager`'s handler, its second base | a message with a number: `SendUIUIntMessage("FavoritesMenu", kShow, 12)`; 12 is "none picked" | `AddMessage` has no number, and VR then has no entries (**proven**). VR's handler also refuses while swimming |
| VATS | menu button of the primary wand | the call of `VATSMenu::HandleMenuButton` (`HookSites::VATSDecision`): also V.A.N.S. | the same function with an event that is let go of | skips whether VATS can be entered, the choice of a target, the slow motion. On flat the function itself opens nothing when there is nobody to aim at; VR's does |
| Wait | sit, then accept | with activating the seat | `SleepWaitMenu::ToggleSleepWaitMenu({}, false)` opens it **without a seat** (**proven** on VR); `true` is sleep | skips `CanPassTime`: enemies near, falling, trespass |
| Workshop | hold the pause button; flat: hold the point of view | the call (`HookSites::WorkshopButtonStart`). Flat: also the one of the HUD's prompt (`HookSites::WorkshopPromptStart`), which the held button reaches first (**proven**) | `Workshop::StartNearbyWorkshop(status)` (**proven**). `status` says why not: it gives the workshop back even when it can't be entered | does nothing useful: the mode is more than the menu (**assumed**) |
| Console | none; the key works | the call (`HookSites::ConsoleKeyToggle`) | `Console::ToggleOpenConsole()` (`OG 1484235`, `NG 2248542`, `VR 0x12DCD00`) | the same; the checks for survival and `bEnableConsole` are the key's |
| Quicksave, quickload | none; the keys work | `QuickSaveLoadHandler`, by the event's name | `IsSavingAllowed` and not survival, then `QueueSaveLoadTask(kQuickSave)` and `kRefreshScreenshot`; `IsLoadingAllowed`, then `kQuickLoad` | |
| Screenshot | none | `ScreenshotHandler` | `MenuControls::QueueScreenshot` | |
| Fast travel | none: the map's click | inside the Pip-Boy, by the movie | not made | |
| Level up, looks menu | none: the Pip-Boy, a script | | not made. The first is the Pip-Boy's own call, the second a script's | |
| Recentering | none | **the game has no such action**: no user event, only the setting `bAutoRecenterWhenHUDIsVisible:VRUI`. Holding the system button is SteamVR's (**assumed**) | | |

**What ends them.** Pip-Boy: flat `PlayPipboyCloseAnim`, VR `ClosePipboyVR`; flat ignores a hide message (**proven**). Workshop: `RequestExitWorkshop(true)`. The console
and the pause menu: the same toggle. All others: a message `kHide`.

**Pausing and the wands.** Whether a menu pauses the game, frees the cursor or takes the wands is in the menu's own flags. `UI` works them out when it
handles the message, whoever sent it (**assumed** for the wands). So a message by name does pause; it skips only what the opener checks and adds, as in the last column.

## Inside an open menu

`UI`'s pass goes over the open menus from the top, twice: first those above depth 0x10, then those with a flag of their own. The first that takes the event ends it. A button
event ends in `IMenu::HandleEvent` (`OG 1414130`, `VR 0x21995E0`), which calls the movie's `ProcessUserEvent(name, isDown)`. **The name is all the movie
gets.** So `Accept`, `Cancel`, `LShoulder`, `RShoulder`, `XButton`, `YButton`, `Up`, `Down`, `Left`, `Right` can be given to whatever is open, with no controller: make a
`ButtonEvent` with that name and no device, and pass it to `UI::PerformInputProcessing` on the menus' thread, once with value 1 and once with 0.
The [framework](../../external/FO4-CommonFramework/src/core/actions/README.md) does it from a hook of that virtual (slot 0 of `UI`'s first base).

**On VR the event needs a wand's device**, or some menus refuse it: `PauseMenu`'s `ShouldHandleEvent` (`VR 0xB8A970`) asks which hand the event's `deviceID` is, and takes
only one that points at the menu. With no device `Cancel` did nothing, with the primary wand's it closed the menu in the next frame (**proven**).

To block such an action in one menu: slot 1 of the `BSInputEventUser` in that menu, by the menu's class. To block it everywhere: the same hook of
`UI`'s pass, leaving the event out. Neither is in the framework.

Some menus read wands' buttons themselves on VR. These don't go by `Accept` and `Cancel` alone:

| Where | What | Function |
| --- | --- | --- |
| VATS: next target or part | user events `Look`, `ChangePart`, or the stick | `VatsMenuObj` (`VR 0xBEF520`, `0xBEF630`) |
| VATS: accept | `WandTrigger` | queues the shot (`VR 0xBEF2A0`) |
| VATS: critical hit | `WandAccept` | `VatsMenuObj::ExecuteCritical` (`OG 811362`, `NG 2224752`, `VR 0xBEEDF0`) checks the meter itself |
| VATS: back | | flat: `VatsMenuObj::CancelTargetSelect` (`OG 1502578`, `NG 2224753`) takes the last shot back or closes. VR's (`0xBEEE50`) behaves otherwise. No binding |
| Dialogue: an answer | stick or pad in a direction | `MenuTopicManager::OnMenuButtonPress(type)` (`OG 932296`, `VR 0xCEA480`), 0 to 3. No binding |
| Dialogue: skip a line | | `MenuTopicManager::TryToInterruptDialogueLine` (`OG 708094`). No binding |
| Wait: accept, close | `WandTrigger`, `WandGrip` | the menu makes an `Accept` of its own, or hides itself |
| Quick container: take, open, perk | each hand its own | `VR 0xA94BD0`, `0xA94DA0`, `0xB831F0`; needs `HUDQuickContainerDataModel` to have something |
| Container: take all | | `ContainerMenu::TakeAllItems` (`OG 1323703`, `NG 2248619`) |
| Workshop: place, scrap, store | by user events, and the wand's own trigger | `WSWorkshopPrimary` (`VR 0xC7DCD0`), `WorkshopMenu` (`VR 0xBFEF50`) |

**What passes no handler at all.** A click of the cursor or the wand's laser in a movie is Scaleform's own mouse event, and the movie calls the game back by name: map markers, fast
travel, perks, most of the Pip-Boy. Animation events do the rest: a reload's end, a throw's release, the steps of leaving power armor. Sitting down, scripts' `ForceThirdPerson` and quests'
idles don't come through input either. A block here stops the *button*, never the engine's own use of the action. To stop those too,
the function at the end has to be hooked, and then quests lose it as well.

## When and where to start

- **The player's actions** belong in the player's pass: `PerformInputProcessing` clears the move and look values, gives the events out, then
  calls `PerFrameUpdate` of each handler, then uses what they left. A mod's own `PlayerInputHandler`, given to `PlayerControls::RegisterHandler`, gets
  that call after the game's handlers, on the main thread, and only while the game takes input for the player. That is the whole timing problem solved without a hook.
- **Menus and system actions** can be started in any frame from the main loop: they send messages or queue tasks.
- `DoAction` answers false when the behavior graph or the actor's state refuses. That is the game's own answer to "can he now".

## Held things

- A handler that holds something (`HeldStateHandler`: attack, throw, activate) keeps `heldStateActive`, and gets
  `UpdateHeldStateActive(event)` after each event. Whoever feeds it has to do both, each frame, with a growing `heldDownSecs`, and always send the end: value 0
  with the time it was held. An attack that never ends keeps firing.
- Such an event has no device (`INPUT_DEVICE::kNone`). The game does the same for its own: `AttackBlockHandler` makes a `PrimaryAttack` for a queued attack, and
  `PlayerControls::ForceReleaseHeldStateHandlers` (`OG 389891`, `NG 2234798`) a `ForceRelease`. **A block must let events of no device through**, or an attack the game wants to end goes on.
- `SetupHeldStatesForForceRelease` and then `ForceReleaseHeldStateHandlers` end everything that is held, a mod's hold included. The game does it when a menu opens.
- **A press is blocked whole or not at all.** If the block starts between press and release, the handler has to get the release; if it ends between them, the handler
  must not get a release without a press: `SneakHandler` and `ReadyWeaponHandler` act on the release alone.
- Sticks have no end: what isn't written in a frame is zero.

## Differences between the versions

| | 1.10.163 | 1.10.984 and later | VR |
| --- | --- | --- | --- |
| `ShouldHandleEvent` | slot 1 | slot 1 | slot 1 |
| `OnButtonEvent` | slot 8 | slot 8 | slot 11 |
| `PerFrameUpdate` | slot 9 | slot 9 | slot 12 |
| `BSInputEventUser::HandleInputEvent` | all passes call it | only the camera's does; else inlined | all passes call it |
| `ShouldProcessPlayerInput` | a function | inlined | a function |
| `TogglePauseMenu` | no argument | `(bool ignoreBlocks)`, 1.11 a name too | no argument |
| Point of view, aim, button bash | yes | yes | no |
| Teleport, swim, light of its own | no | no | yes |

A trap: `HandleInputEvent` looks like the one gate, and is on 1.10.163 and VR. It is called through once per event and handler, for menus too, and on 1.10.984 and later a hook there sees only the camera.

## What the probes showed

`R34` and `R35b` on VR 1.2.72 and 1.11.240, with the button's own event on the game's queue: it works, does nothing while it is blocked, works again after. And the start without any input, while the button is blocked.

| | Blocked | Started |
| --- | --- | --- |
| Both games | Jump, sneak, sprint, run toggle, move, draw, attack, reload, pause, Pip-Boy, console, VATS, favorites, throw, workshop | The same but the run toggle, and auto-move, turn, activate, grab, leaving power armor, the light, wait |
| VR alone | The wand's own jump and its reload | |
| 1.11.240 alone | Auto-move, whose key VR's handler refuses; aim, bash, point of view | Aim, bash, point of view |

- The Pip-Boy opens on the page asked for, and `Cancel` closes the pause menu, with no controller.
- Not tried by a probe: turning blocked, teleport, swimming, the saves and the screenshot.
- The first time in workshop mode the game explains it in a message box, once for each entry. It holds the player's input until it is answered; hidden, it comes back.
- The weapon's state says drawn up to two seconds before the arms are ready. An attack or a reload before that is refused, by the button and by a call.
- On flat an open console switches its own action off in the input layers. Whoever closes it by the same call must not ask the layers first.

## Other mods at these places

| Mod | What it changes |
| --- | --- |
| ROCK | The same slots: `ShouldHandleEvent` of attack and jump; `OnButtonEvent` of reload, activate, throw, light, Pip-Boy and `MenuOpenHandler`; both of the favorites. Also calls in `DoRightAttack` and for VATS |
| Heisenberg | `AttackBlockHandler::IsPlayerThrowingWeapon` |
| Virtual Holsters | `Actor::DrawWeaponMagicHands` as a function |
| F4VRControlsConfig | `IVRSystem`'s controller state, a control map file that gives wand buttons the flat names, and one patch inside `ReadyWeaponHandler` |
| FRIK | nothing at these places in the index of analysed mods |
| FO4 Common Framework | `IVRSystem`'s controller state, by owner (`VRControllersSuppressor`); starts the Pip-Boy light by the queued task. A mod that uses its [game actions](../../external/FO4-CommonFramework/src/core/actions/README.md): slot 1 of the handlers, the calls of pause, console, workshop, reload and VATS, and slot 0 of `UI`'s first base, each written at the first use |

Hooks of a vtable slot chain: each keeps the pointer it found and calls it. With a block, "no" from anyone is no, so the order doesn't matter. Two things to know:

- A mod that hides a button from `IVRSystem` hides it from everything, before step 1. A block here then has nothing to do, and a start here still works.
- A mod that hooks `OnButtonEvent` comes after `ShouldHandleEvent`: it doesn't see a press that is blocked here at that handler either.
