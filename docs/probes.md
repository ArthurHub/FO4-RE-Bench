# Probes

A probe is a small test inside the bench's DLL. It runs in the game, one step a frame, on the game thread, and passes,
fails or skips. A devbench tool of the bench starts it, and its outcome goes to [results/](../results/README.md).

## Writing one

Put it in a `.cpp` under [src/core/probes/](../src/core/probes/), or `src/vr/probes/` for VR only. `src/flat/probes/` for
flat only. No registration elsewhere is needed.

```cpp
REBENCH_PROBE("r31", "actors-sneak", Safety::Mutating,
    {
        .kind = Kind::Call,
        .needs = { "world" },
        .frameBudget = 300,
        .description = "SetSneaking on a settler of the probe's own shows in IsSneaking",
    },
    [](Context& ctx) -> Step {
        // ... one frame's work
        return Step::next();
    });
```

| Piece | Meaning |
| --- | --- |
| Slice and name | The probe's ID, `r31/actors-sneak`. The slice is the ledger's |
| `Safety::Safe` | Reads only |
| `Safety::Mutating` | Changes the game. It may destroy only what it made |
| `Safety::Crashy` | May crash. Runs only alone, named by slice and name with `safety=crashy`, after the static gates passed |
| `.needs` | What must hold before the first step: `world`, `exterior`, `menu:A\|B`, `plugin:<file>`, `wands`. A need that doesn't hold skips the probe and keeps its last outcome. A new need goes into `unmetNeed` in `ProbeTool.cpp` |
| `.frameBudget` | Frames until it counts as timed out, 300 when not given |
| `.byName` | Runs only when a run names it ([below](#probes-that-run-by-name)) |
| `.atLoad` | Code that runs at plugin load ([below](#load-time-probes)) |
| `Step::next()` | Go on in the next frame |
| `Step::pass(msg)`, `fail(msg)`, `skip(msg)` | End. `skip` is for a probe that ran and found nothing to judge in this session. A wrong call still fails |
| `ctx.state<T>()` | The probe's memory across frames |
| `ctx.note(key, value)` | A fact for the results. Write many: a failure is read from them |
| `ctx.makeSaveName()`, `ownRef()`, `destroySave()`, `destroyRef()` | The only way to delete a save or a reference: the calls refuse what the probe didn't make |

### Observe it another way

A probe that calls a function and reads the answer through the same binding proves little. Check through something else: the
class name in the object's type information, an engine rule that must hold, a binding that is already `tested`, a second
function of the engine, devbench.

| Binding | Weak | Strong |
| --- | --- | --- |
| A singleton | It isn't null | Its type information names the class, and it is the object another global holds (`bench/player-singleton-rtti`) |
| A member | Its value looks sensible | An engine function that reads the member gives the same |
| A setter | The getter of the same class agrees | The change shows in the world: a body moves, an event comes |
| An event source | It isn't null | An event arrives after the thing happened |
| An overload | It returns | A call on an object with a vtable of 256 recorders lands in the right slot (`OVL/...` probes) |

What the check sees decides the [kind of proof](method.md#kinds-of-proof) the binding gets, so plan it when writing the probe. A probe that
only calls a function, or only sees the game call it, leaves it at `checked`:

- Give arguments values that can be told apart: 64 x 32 with 3 mip levels and 5 slices, not four times the same number. Then swapped answers show.
- Give each argument a value that means something at least once. One that is always null, 0 or false stays unproven.
- Look at every answer: the result, and each output argument.
- For a yes-or-no question, make a case for each answer.
- A note is no check. When the scene lacks what a call needs, note that it was not called, by the function's name: RoundClose reads that.

### Helpers in `src/core/re/`

| Helper | For |
| --- | --- |
| `rttiName(object)` | The class of an object, read with guards. A bad pointer gives nothing instead of a crash |
| `Watch` | Recording the engine's own calls of a function ([below](#watches)) |
| `EffectWatches` | Judging what the engine's own calls change, from before each call to its return ([below](#watches)) |
| `runMenuScene` | Opening a menu, checking it, closing it again. It keeps its own data in `ctx.state`, so a probe that uses it keeps its own in a static |
| `placeContainerAt` | A target on the engine's pick ray |
| `runInDrawPass` | A job inside the frame's draw ([below](#drawing)) |
| `startDrawCount` | The draws and dispatches of each thread ([below](#drawing)) |
| `SlotSwap` | Putting a function in one slot of a table, and taking it back |

## Traps

Each of these cost at least one run.

**Phases and time**

- `ctx.step()` moves on with every `next()`. A probe that waits must count its phases in `ctx.state`, not in
  `ctx.step()`: a `switch` on the step with a wait inside runs into the next case.
- Many engine calls only queue: the effect comes one or several frames later. See
  [threads and queues](engine/memory-and-threads.md#calls-that-take-effect-later). Wait for the effect with a limit instead
  of checking at once.
- Waits in real time fail under load. Count frames, or physics steps.
- Load finishes on other threads. A model, an upload or a reference another thread still holds can make a probe fail once in
  ten runs: wait until it is there.

**Data that is gone**

- An argument that a watch recorded points at live data only during the call. Read names and events in `setAfter`, by value.
- The class of an actor a watch recorded is read during the call too (`keepText`): another probe may delete him before the calls are judged.
- The map of editor IDs [keeps the names of freed forms](engine/world-and-references.md). Take forms from the data handler's arrays, or
  follow a pointer from the map only when the form map has it under its form ID.
- An allocation judged one frame later can be another object at the same address.
- A probe that keeps a pointer to an object of the engine's across frames holds a reference to it.

**What a probe leaves behind**

- It gives the player back what it took: the weapon in the hand, items, their weight, perks, level, camera, cell. Later
  probes depend on them. Two probes once left the player unarmed, and four others failed for it; one left 16,000 units of
  weight, and fast travel refused to start.
- An NPC a probe placed is deleted by it. Two leftover settlers once ended a VR session. After each probe the bench's log names the actors
  that are new.
- A hurt player is healed between two probes, and the log says who fights him: radroaches can kill him over the next probes, and
  the session with him. A probe that needs him hurt does it itself.
- An assault leaves the player an enemy of that faction for the session.
- Something the engine owns isn't put back by hand: a probe that restored a color which the engine had freed made the heap's
  free list go round in circles, and the game hung minutes later.
- A file a probe writes is deleted before it ends.

**The build**

- The bench is built in Debug. A failed `assert` in FO4-CommonLib opens a box that stops the game without a crash log. For
  example, `Setting::GetUInt` on a setting of another type.
- `#if` can't stand inside `REBENCH_PROBE`: put such code in a function before it.
- `near`, `far`, `min` and `max` are macros of Windows: rename, or write `(std::max)`.

**The scene**

- `qasmoke` is an interior. `TES` keeps the last exterior's worldspace after the player has entered a cell, so "is there a
  worldspace" isn't "are we outside": use the need `exterior`.
- The first time in a session, some menus raise a tutorial box, which pauses the game: lockpicking 0.6 to 10 seconds after
  the menu closed, the workshop, the examine menu when a magazine or book is picked up. Every physics probe after it fails. Wait
  for it and close it.
- A radroach that looks at an armed player hides instead of attacking. A fight needs the player's weapon put away.
- The game has no editor names of sounds and of most other forms. A mod that keeps them hides it: take such a form by its form ID.
- Some objects lack what a probe expects: a 10mm pistol's bounds can be 0, the usual test settler has no head parts of his own.
  Look before choosing.

## Watches

A watch hooks a function's start, or one call of it, and records each call: thread, frame, arguments, result. It is for a
binding that a probe can't call itself: it shows that the engine calls the function, with arguments of the kind the declaration says.
That alone leaves the binding `checked`. To earn `tested`, the watch compares what the call changes or answers with something else.

- It stays for the session. 4,096 watches fit, in a 192 KB trampoline; a full run writes 1,984 on VR
  and 1,916 on 1.11.240. The log's line after each run says how many are used. Both sizes are in
  [WatchRoom.h](../src/core/re/WatchRoom.h): a thousand slots more make the debug DLL 8 MB larger.
- It keeps the last 32 calls. Count in `setAfter` when more matter.
- An object with a null vtable proves nothing: another probe may have made it of zeroed memory for a call of its own, but a wrong argument
  that leads to zeros looks the same. `R24` and `R31` count such a call as neither right nor wrong (`BLANK` in
  [DCommon.h](../src/core/probes/DCommon.h)), and the note says how many there were.
- **It passes twelve arguments on**, whether the function has them or not, and records the first eight. Fewer would be
  dangerous: a function owns the stack places of its arguments and may write to them.
- A function that takes or returns floats needs a shape that says where they are: see `WatchShape` in
  [Watch.h](../src/core/re/Watch.h).
- A start hook needs whole instructions of at least five bytes and no address relative to the instruction pointer. Without
  padding before the function it can only be written while the game loads.
- A single call site may never run. Watch every call of the function (`WatchSpec::sites`).
- A site a mod has already patched gets a note with the mod's name, not a failure.
- A probe that calls a watched function on a made-up object marks its own call, or the watch judges it as the engine's.
- `EffectWatches` ([EffectWatch.h](../src/core/re/EffectWatch.h)) does that for a list of functions: a row's `start` reads, before the call, what the function is about to
  change, and gives a judge that compares it after the return. `Needs::Change` and `Needs::BothAnswers` leave a function unjudged until a call changed
  something, or both answers were seen. `R39` has examples.
- A watch that saw no call proves nothing: the probe skips with "not reached", or an earlier action has to cause the call.

## Load-time probes

A probe of `Kind::Load` writes its hooks in `.atLoad`, which the bench runs at plugin load, before the renderer starts and before
the data loads. It is judged when it is run later in the same session.

- Heavy or risky load-time code sets `.atLoadOptIn = true`. It runs only when `[Main] aLoadTimeProbes` in the bench's config names
  the probe. A list runs exactly the probes in it; `"*"` stands for all that aren't opt-in; `["none"]` runs none.
- The config is read once, at plugin load: `Documents/My Games/<game>/Mods_Config/<bench>/`.
- No second thread in `.atLoad`: it wouldn't start before the loader is done.
- A hook written then can sit in front of a mod's. `R15/types-alloc-trace` and Addictol or Buffout 4 want the same place.

## Drawing

On VR a second thread draws what the later stages of `DrawWorld::RenderPreUI` queue ([Rendering](engine/rendering.md)). The set-up
stages before them, the UI and the menus draw on the game thread, and so does flat. A probe that has to call a render function
does it inside a pass of the game thread with `re::runInDrawPass(ctx, job)`.

- The job runs a frame later: it must not hold a reference to a local of the step.
- `SetCurrentViewportDefault` sets only the viewport. The targets reach Direct3D at the next draw: draw something before reading them.
- Leave the engine's own state as it was. The framework saves only Direct3D's.
- Direct3D's context has its table of methods inside itself, and Direct3D writes other methods into it while it draws. To count or watch its calls, give
  the context a table of the bench's own that jumps to the slot of the old one: `re::startDrawCount` does.
- `LostDevice` in the middle of a frame, and `NiTexture::Create` by path, crash the running game.

## Running them

The bench registers a devbench tool, `rebenchfo4vr` or `rebenchfo4`, with three actions beside the `state` every
framework mod has:

| Action | Arguments | What it does |
| --- | --- | --- |
| `list` | `slice` | The probes with safety, kind, needs, budget, description |
| `run` | `slice`, `name`, `safety` | Starts and answers with a `runId`. A `name` that ends in `*` takes all that begin so |
| `run` | `plan` or `probes`, `from`, `after`, `safety=mutating` | Starts [a plan](#plans) |
| `results` | `runId`, `brief` | The outcomes. The last 16 runs are kept. `brief=true` gives the counts, what didn't pass, why the rest didn't run, and the probe running now: use it for a long run |

- `safety=mutating` allows the Safe and the Mutating probes. Without it only the Safe ones run.
- A run takes the Safe probes first, then the Mutating ones, in the order of the source files.
- Each outcome is written to `results/` as the probe ends. A crash keeps all before it, and the last line of the bench's log
  says `probe <slice>/<name> step <n>`.
- Text in `results/` never names the Windows user: the bench replaces the home folder and the user name before it writes.
- A devbench client reads the tool's actions once, when the game first registers it. When a new action is missing there, call it by
  name anyway, or restart the client.
- Run numbers start again in each session. A run is over when the log says `probe run <id> done`.

## Plans

A plan is an ordered list of set-up steps and probes that one `run` takes: the bench goes to a place, gives the player a gun, opens a
menu, and runs the probes that need it, all under one `runId`. The plans are the files of [plans/](../plans/), read at each run, so a
change needs no build:

| Plan | For | Session |
| --- | --- | --- |
| [full](../plans/full.txt) | The full run, the menus, outside, the by-name probes, the saves | From the main menu; thrown away after |
| [travel](../plans/travel.txt) | The probes that go from cell to cell | One of its own |
| [types](../plans/types.txt) | The sizes the engine allocates, and the game's own memory manager | One with [other settings](running-games.md#a-whole-test) |
| [own](../plans/own.txt) | `R44`, `R46` and `R43`: the engine's functions called on objects of the bench's own, which the watches of older probes would judge as the game's | One of its own, thrown away after |
| [scenes](../plans/scenes.txt) | Scenes that have the engine do what nothing else has it do: a fight, a town, crimes, Papyrus calls, lost limbs, four more menus. Then the watches | One of its own, thrown away after. No wands |

`run plan=full safety=mutating` starts one. `run probes="setup/sanctuary, R32/*, @exterior" safety=mutating` takes a plan in the call.

| Line | Takes |
| --- | --- |
| `[name]` | Starts a section. When a set-up step doesn't pass, the rest of its section is skipped and the next one runs |
| `R31/calls` | That probe, by-name or not, each time it stands there |
| `*`, `R32/*`, `R13/ui-ws*` | What a run with that slice and name takes, less what the section has already |
| `@exterior` | The same, of all probes with that need |
| `!R30/calls-fragments` | Nothing: the groups of its section leave that probe out |

- An entry this build has no probe for, as one of the other game, comes back as `missing` and stops nothing. A crashy probe refuses the plan.
- A probe that fails doesn't stop the plan. After a crash start the game again and `run` the same plan with `after=<the slice/name the log
  ends with>`: that section is set up again and goes on behind the probe. `from=<section>` starts at a section.
- A probe that a plan runs twice has one outcome in `results/`: the later one, but "nothing to judge" replaces no verdict, and two passes
  keep the notes of both.
- **A set-up step** is a probe of the slice `setup` with `.setUp = true`, in [SetUpSteps.cpp](../src/core/probes/SetUpSteps.cpp). It proves
  nothing and isn't in `results/`:

| Step | Leaves |
| --- | --- |
| `qasmoke`, `sanctuary` | The player there, nothing loading, no menu or message box open. From the main menu too. `sanctuary` goes by coordinates when `coc` would load a freed cell |
| `wands` | Both wands on. It waits for someone to hold or pose them, as the bench can't. A load ends a pose |
| `gun`, `bare-hands` | A 10mm pistol in the hand, or nothing |
| `console` | The console's menu made |
| `vats` | V.A.T.S. open on a settler placed ahead, his body parts listed. On VR he stands on the primary wand's ray, as [only its hit gives parts](engine/ui-and-input.md#menus) |
| `vats-off` | V.A.T.S. closed and that settler deleted. Always after `vats` |
| `menu-<name>` | That menu open: `LevelUpMenu`, `SleepWaitMenu`, `FavoritesMenu`, `CreditsMenu`, `VignetteMenu` |
| `scene-cooking`, `scene-robot`, `scene-book`, `scene-fader` | `CookingMenu`, `RobotModMenu`, `BookMenu` or `FaderMenu` open, on a bench or a book of its own |
| `scene-papyrus`, `scene-crime`, `scene-pickpocket` | A settler on whom Papyrus natives were called, who saw a theft, or whose pocket is being picked |
| `scene-fight`, `scene-gore` | Three raiders against three settlers, still fighting; or two corpses without arms and legs |
| `diamond-city`, `load-door` | The player in Diamond City; or behind the nearest unlocked door that leads elsewhere |
| `clear` | The last scene taken down: its menus, actors, objects and god mode. Each scene begins with it, and a run stopped in the middle needs it |

- **A new by-name probe goes into a plan**, or into the list of `full.txt` that says why it is in none. A unit test checks both, and that
  every name in a plan exists.

## Probes that run by name

A full run leaves out the probes that change cells, load a save, or can't be undone. `grep -rn "byName = true" src` finds all
73. The [plans](#plans) run most of them, in an order that follows these rules:

| Probe | How to run it |
| --- | --- |
| `S10/cell-change`, `S10/load-game`, `S20/cell-events`, `S18b/save-list` | After the full run. They end in `qasmoke` |
| `R13/load-change-world` | It goes through several places, so after it `coc` to an exterior cell can crash VR: see `R31/cell-by-name` |
| `R31/cell-by-name` | On VR before a `coc` to an exterior cell, late in a session. It fails when the [map of editor IDs](engine/world-and-references.md#cells-and-worldspaces) has `SanctuaryExt` as a freed cell, which that `coc` would load. Go there with `cow Commonwealth -20 21` instead, or load a save first. With the [patch that causes it](running-games.md#mods-that-change-what-a-probe-sees) off it passes |
| `R13/load-hot-plugin` | It leaves its test plugin in MO2's `overwrite` folder and in the profile's load order: put both back after the session |
| `Sweep/worldload-*` | One after another, in a session of their own. Each goes through Sanctuary, Diamond City and back |
| `R14/save-*`, `R16a/events-sent-save-load`, `audit/save-buffers` | After the full run. They make and delete saves of their own |
| `R26/scene-scrap-all`, `R26/world-steal-alarm`, `R26/world-level-up` | Each in a session that is thrown away |
| `R32/pass-time`, `R32/layouts-crime` | After the full run: two hours go by, and a theft stays in the game's list |
| `R23/calls-yield` | Last: the player can end up dead |
| `R13/nav-cells-overlap` | Last on VR: some sessions hung at the next change of cell ([open](open-work.md#open-questions)) |
| `R13/nav-cells-kill-statics` | Arms itself, then quit the game in the normal way, then run it in the next session |
| `R13/load-full-reset`, `R16a/load-full-reset-run` | At the main menu, alone, restart after. Needs some mods off ([running the games](running-games.md#mods-that-change-what-a-probe-sees)) |
| `R31/types-sizes` | Last, in a session that saw a load, a workshop, combat with a companion, VATS, the Pip-Boy, a terminal, a holotape and a save. Needs `aLoadTimeProbes` and the mods' memory patches off |
| `R15/types-alloc-trace`, `R16a/types-alloc-tour`, `R16a/papyrus-gc-save`, `R16a/own-scaleform-waits` | Need `aLoadTimeProbes`; the first two also the mods' memory patches off |
| `S19/wand-pick`, `S19/view-caster-pick`, `R10/pick-trace` | A fresh session, on VR with the wands posed. `pick-trace` needs first person on flat |
| `R13/actors-camera-pov` | A fresh session on VR, before the wands are posed |
| `R13/ui-pa-pipboy`, `R35b/start-exit-power-armor` | Early: after `R23/calls-yield` they can leave the player in power armor |
| `R29/engine-calls-later` | After the full run, in the same session: it judges what the engine called since `R29/engine-calls` |
| `R30/calls-save-now` | Before `R30/calls-fragments` or in another session. It makes and deletes saves of its own |
| `physics/pile-rests` | Any time in `qasmoke`. It takes two minutes, and its numbers are for the reader |
| Crashy ones | One per session, on purpose |

And some that a full run includes but that do better in some order:

- `R26/watch-calls` sees most after combat: run it again last. So do `R30/watch-calls`, `R31/watch-functions` and the `watch-calls` of `R33a`, `R33b` and `R33c`.
- `R34/start-activate` opens a container of its own in front of the player: a fresh session, before he has moved, with VR's wands posed level and ahead.
- `R33c/vats-menu` needs V.A.T.S. open on someone: `setup/vats, R33c/vats-menu, setup/vats-off`, as the plan `full` has it. On VR it lists
  only what the weapon hand's ray hits, and that ray points 59 degrees below the controller: pose the primary hand with `pitch` 59 in `qasmoke`.
  The ready pose fails at once.
- `R30/calls-fragments` registers a script fragment for a form that doesn't exist, until the game ends. Don't save the game after it.
- `physics/step-each-frame` judges only where no mod sets the steps ([High FPS Physics Fix](running-games.md#mods-that-change-what-a-probe-sees)
  does), and `physics/sites` skips there.
- The `R29/lab-*` probes step worlds of their own and time them. The numbers are only good when nothing else loads the CPU.
- `R22/render-watch-hot` sees `BSShaderAccumulator::RegisterObject_OcclusionMap` only while it rains outside: `coc SanctuaryExt`, then
  `fw 1CA7E4`.
- A watching probe's outcome holds one session: the next run replaces it, and a function the engine called then may show `0 calls` now.
  The history of `results/` has the earlier ones. `0 calls` also doesn't count the probes' own calls.
- The `R43`, `R44` and `R46` probes call functions that older probes watch, on half-empty objects of their own. In one session with those, before or after, their judges may call that wrong, as `R22/render-watch` does: use the plan `own`.
- `R31/older-movie` plays the game's smallest video to its end: the game stands still for 11 seconds.
- `R25/names-events` registers its sinks in the first run and judges in the second.
- `R15a/ngvr-contains-character` passes in a fresh session only.
- Outside, `R21/ui-workshop-power` needs `R13/ui-ws-mode` before it, and `R25/layouts-decals` is sure of a decal.
  `R21/rest-weather` and `R24/engine-workshop-containers` judge only there.
- Probes that need `exterior`: the plan `full` runs them in Sanctuary (`@exterior`).

## Tests of the bench itself

The probe model is plain C++ without the game and has unit tests in [tests/](../tests/CMakeLists.txt):
`ctest --test-dir build -C Debug --output-on-failure`.
