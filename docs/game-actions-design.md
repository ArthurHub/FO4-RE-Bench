# Game actions: blocking and starting what a button does

How a mod stops and starts the game's actions below the input. It began as a prototype in the bench, and since the probes on both games and the
[headset test](game-actions-headset-checklist.md#how-it-went) passed it is a part of FO4-CommonFramework:
[`core/actions/`](../external/FO4-CommonFramework/src/core/actions/README.md) has how a mod uses it. This page has why it is made so, and what comes next.
The [owner](glossary.md) agreed to the direction on 2026-12-27.

**Goal.** A mod says `actions.block(Jump)` and the game's own button no longer jumps. It says `actions.perform(Jump)` and the player jumps. No input is hidden or
faked, so other mods and the game's other uses of the button go on. The facts behind this are in [game actions](engine/game-actions.md).

## The design: ask before the handler, call what the handler calls

```cpp
auto& actions = f4cf::actions::gameActions();

auto block = actions.block(GameAction::Jump);            // a token: the block ends with it
if (input::controllers().check(g_config.jumpBinding)) {  // any button, hand, hold or combination
    actions.perform(GameAction::Jump);                   // says why not, if it can't
}
actions.hold(GameAction::Attack);                        // until release(), or the game takes the controls away
actions.sendToMenu("Accept");                            // a user event for whatever menu is open
```

| Part | How |
| --- | --- |
| Block | Slot 1 (`ShouldHandleEvent`) of the handler's vtable, the same slot on every version, says no. Where a handler serves several actions the one call is hooked: pause, console, workshop (two calls on flat), reload, VATS. The point of view is changed by the camera's states, so it is their slot 1, for that one event. Written at the first block, never before |
| Whole presses | Decided at the press and kept until its release, so a handler never gets half of one |
| Perform | The function the handler calls, run in the game's own input pass through a handler registered with `PlayerControls::RegisterHandler`: right thread, right moment, and only while the game takes input |
| Hold | An event with no device each frame, as the game makes its own, and always a release |
| Quests and scenes | A block only ever adds a "no". A start asks the game's enable layers first, and drops an order after half a second. A flag `ignoreGameLocks` can come later if a mod needs it |

**Several mods.** Each mod's DLL has its own copy of the framework, and that is enough: every copy chains to the one before, an action is blocked while anyone blocks it, and
nobody can lift another's block. Inside one mod blocks are counted by token. Two mods that both rebind Jump both work: blocked once, started by either button. What is missing is
knowing about each other; the hook's log line names the module it found there.

**The user's saved rebinding.** One config section, read by the binding parser that exists (`getInputBindingValue`), reloaded with the config:

```toml
[GameActions]
jump = { hand = "primary", type = "press", button = "a" }   # blocks the game's own trigger and jumps with this
sneak = { type = "none" }                                   # blocks it, nothing in its place
# an action that isn't here stays the game's
```

`GameActionBindings` holds the pairs, blocks what is listed and performs on `check()`. For rebinding as such one mod should own it, with a page in Mods Config; other mods use `block` and `perform` for their own needs.
A button used for a new action still does what the game has on it, so the settings page should offer to block that action too.

## What else was considered

| Way | Why not |
| --- | --- |
| Change the control map at run time | Knows only the button, not the hand, a hold or the situation; changes it for menus and hints too. On VR most handlers don't take the flat names at all. Good for flat keys, which the game's own menu already does |
| Hide and fake controller input (today) | Every mod sees it, and it can't tell two uses of one button apart |
| One hook on `HandleInputEvent` or `DoAction` | The first is inlined from 1.10.984 on; most actions don't come through the second |
| Hook the functions at the end (`Actor::Jump`, `OpenPipboyVR`) | Blocks quests and scripts as well, and there is no telling who asked |

## What can't be done, and why

- **Start teleporting or swimming** (VR): no call was found that works without the handler's own aiming and strokes. Both can be blocked.
- **Block grabbing, or leaving power armor, without activating**: one handler, told apart inside it by how long the button is held. It takes a hook inside, one per version. The same for the light on flat, which is the Pip-Boy's held key.
- **Aim, bash and point of view on VR**: VR has no button for them. Bashing is the swing.
- **Change VR's button hints** to the new binding: they are fixed in the menus' movies and the control map.
- **Stop what a movie or an animation starts**: map clicks, perks, a quest's camera. Those have to be hooked one by one.

## The prototype

It is the framework's [`src/core/actions/`](../external/FO4-CommonFramework/src/core/actions/README.md) now. The bench tries it by hand with its devbench action `actions`
(a client may not list it: call it by name), and the probes of `R34` and `R35b` judge it. Nothing in the game is touched before the first call that needs it. A hook stays
for the session once it is written, and so does the handler that is registered with the game.

| `do=` | For |
| --- | --- |
| `list` | Every action: whether it can be blocked and started on this game, what a block stops too, who blocks it, what is held, why the last start did nothing |
| `block`, `allow` with `name`, `owner` | Refusing the game's own trigger, or letting it be |
| `do` with `name`, `hand`, `page` | Starting it once |
| `hold`, `release` with `name`, `x`, `y` | Attack, aim, throw, grab, move, turn |
| `menu` with `event` | A user event for the open menus: `Accept`, `Cancel`, `LShoulder` |

A mod includes `GameActions.h` alone, and the probes do too. Behind it are `ActionTable` (what can be done in the build's game), `BlockList` (who blocks what), `PressGate` (whole presses) and
`HeldPress`, with unit tests in the framework, `ActionHooks` with the blocks, and `ActionStarter` with the starts. `ActionsTool`, the devbench action, stays in the bench's
[src/core/actions/](../src/core/actions/). It reads the inner parts for its list and its named owners.

## Steps

1. Done: the probes [pass on both games](engine/game-actions.md#what-the-probes-showed), and the [headset test](game-actions-headset-checklist.md#how-it-went) too.
2. Done: the plain parts with their tests, the hooks and the starter are in the framework's `src/core/actions/`, behind `GameActions`; each build has the table of its own game. The probes
   pass on it on both games.
3. Bindings from the config, on VR first, tried in one mod. The owner decided on 2026-12-30 that this is a project of its own, for later.
4. Then blocking single user events in open menus, if a mod asks for it.
5. Talking, proposed and not decided: activating a given person without pointing at him, choosing a dialogue answer (`MenuTopicManager::OnMenuButtonPress`, no binding yet), and a companion's
   orders, which nobody has read in the exes.
