# The physics prototype

`src/core/physics/` changes how the running game steps its physics, each part by its own switch, and measures the difference. It
is for finding out what is worth a mod. All of it ships off, and with everything off it hooks nothing and reads nothing of the
game. What stands behind it is in [Havok](havok.md#the-step).

## The switches

In the bench's config, section `[Physics]`:

| Switch | What it does | How |
| --- | --- | --- |
| `sSteps = "frame"` | One physics step a frame, as long as the frame; two in a frame longer than 1/60 s | Hooks the main loop's call of `bhkWorld::SetDeltaTime` and writes the step's length and count after it. The time gathered stays the game's |
| `sSteps = "between"` | The game's own steps, but moving things are shown between the last two of them: smooth, and up to 1/60 s late | Hooks the two calls of `hknpWorld::PredictBodyTransform` that place the scene's nodes. What is held, characters and ragdolls are left out |
| `bSolver`, `iSolverIterations`, `fSolverTau` | A stronger solver: 8 iterations at a tau of 0.6. In slow motion tau goes down with the step | A step listener writes them once an update, after `ScaleSolverInfo`. No hook |
| `bTimedSleep` | Things fall asleep after the same time as with the game's steps, however short the steps are | The same listener has the engine not count the steps that are too many |
| `bStabilizeNear`, `bHighQualityNear`, `fNearRadius` | Awake clutter and weapons near the player, and what is held, get solver stabilization and body quality 7 | The same listener. A thing gets its own values back when it is no longer near, or the switch goes off |

A hook is written when its switch is first used, so that every other mod's is there already. Before that the code is
compared with what the four known exes have. When another mod has changed it, that part stays off and the log names the mod. A hook
that was written stays for the session and passes the game's numbers on.

## Trying it

By the bench's devbench action `physics` (a client may not list it: call it by name). `do=` says what:

| `do=` | For |
| --- | --- |
| `status` | What is on, which hooks are written, who keeps a part off, how many bodies have other values |
| `set` with `steps`, `solver`, `iterations`, `tau`, `timedSleep`, `stabilizeNear`, `highQualityNear`, `nearRadius` | Switching, for this session. `reset` goes back to the config file |
| `compare` with `variants`, `parts`, `frames` | The same scene with each setting, one after another. `parts`: `pile`, `chain`, `held` (a ball on a circle), `ragdoll`, `thrown` (a ball), `jumps` (the player's own). `parts=none` measures where the player stands |
| `measure` with `frames`, `follow` | The next frames as things are. `follow` takes reference IDs, `held`, or `camera` |
| `results` | The numbers. A comparison's are also in the bench's log |
| `scene`, `clear` | The scene alone, to look at; and taking it away. Clear it before a load or a `coc` |

The variants of `compare`: `game`, `frame`, `between`, `solver`, `frame+solver`, `frame+sleep`, `frame+solver+sleep`, `between+solver`,
`all`. Numbers of cost count only while nothing else loads the CPU.

The probes are in the slice `physics`: `sites` (whose code is at the places), `step-each-frame`, `solver`, `near-bodies`, and
`lab-sleep` and `lab-break`, which use worlds of their own. `pile-rests` runs by name and takes two minutes.

## What it brings, measured

**1.11.240, 100 frames a second** (High FPS Physics Fix's `UntieSpeedFromFPS` and `FixStuttering` off, which gives the game's own steps).
Medians of three runs of 800 frames in `qasmoke`:

| | Game | `frame` | `between` | `solver` | `frame+solver` |
| --- | --- | --- | --- | --- | --- |
| Frames without a step | 40 % | none | 40 % | 40 % | none |
| Held ball, off its smooth way | 20.0 mm | 0.14 mm | 19.4 mm | 19.9 mm | 0.25 mm |
| Swinging chain's end, the same | 0.90 mm | 0.10 mm | 0.20 mm | 0.90 mm | 0.27 mm |
| Gap in the chain's joints | 2.14 mm | 1.67 mm | 2.41 mm | 0.55 mm | 0.22 mm |
| Pile asleep after | 2.9 to 5.0 s | 2.7 to 3.0 s | 2.6 to 3.3 s | 2.5 to 3.4 s | 2.7 to 3.4 s |
| The player's jump (1.18 m at 60 frames a second) | **0.77 m** | 1.22 m | 0.77 m | | 1.22 m |
| An update, on average / 99th percentile | 124 / 319 µs | 168 / 274 µs | 106 / 256 µs | 133 / 347 µs | 205 / 361 µs |

**At 60 frames a second** there is less to win: the game mostly takes one step a frame then. Its frames are 16 and 17 ms long, though, and
in one of the runs a quarter of them had no step and a quarter two: the held ball was off by 22 mm, against 0.2.

**What it costs in the game's own places**, 100 frames a second, on average / 99th percentile of an update, in microseconds:

| | Awake bodies | Game | `frame` | `frame+solver` | `all` |
| --- | --- | --- | --- | --- | --- |
| Corvega Assembly Plant, inside | 90 to 180 | 132 / 270 | 211 / 272 | 227 / 283 | 239 / 302 |
| Sanctuary | 105 to 130 | 134 / 284 | 214 / 286 | 225 / 288 | 231 / 310 |
| Outside Diamond City | 120 to 200 | 195 / 337 | 274 / 327 | 284 / 344 | 297 / 373 |

So one step a frame costs less than 0.1 ms on average, and the slowest frames are no slower: the game's own frames with a step cost
as much, and only those without one get dearer.

**VR, 90 frames a second**, in the same scenes. No mod of the profile changes the physics. Medians of three runs of 600 frames:

| | Game | `frame` | `between` | `solver` | `frame+solver` |
| --- | --- | --- | --- | --- | --- |
| Frames without a step | 33 % | none | 33 % | 33 % | none |
| Held ball, off its smooth way | 1.02 mm | 0.28 mm | 0.96 mm | 1.00 mm | 0.29 mm |
| Swinging chain's end, the same | 1.09 mm | 0.11 mm | 0.30 mm | 0.99 mm | 0.23 mm |
| Gap in the chain's joints | 2.14 mm | 1.82 mm | 2.14 mm | 0.62 mm | 0.25 mm |
| The player's jump | **0.87 m** | 1.22 m | | | 1.21 m |
| An update, on average / 99th percentile | 200 / 538 µs | 249 / 556 µs | 205 / 592 µs | 231 / 648 µs | 301 / 614 µs |

- **The held ball shakes far less on VR than on flat** with the game's own steps: 1 mm, not 20. There the grab's spring swings.
- **The jump is too low on VR as well**, by 0.35 m, and `frame` gives it back. In power armor 0.85 m against 1.21.
- **Walking looks the same.** The player's reference jumps with the game's steps (5.6 mm off a smooth way, 50 to 57 at the 99th
  percentile, against 0.5 to 0.9 and 4 to 7 with `frame`), but the camera doesn't: 0.5 mm off without `frame`, 0.7 with it. The way
  walked in three seconds is the same, 12.4 m.
- **Slow motion at 0.1 and time at 2**: no time lost, nothing flies apart. At 2 an update takes twice the steps: 496 µs with `frame`.
- **A save, a load and switching off** give everything back.

In the game's own places, the second of two rounds (the first began right after the load), average / 99th percentile in microseconds:

| | Game | `frame` | `frame+solver` | `all` |
| --- | --- | --- | --- | --- |
| Corvega Assembly Plant, inside | 186 / 616 | 240 / 472 | 279 / 523 | 285 / 531 |
| Sanctuary | 176 / 470 | 247 / 524 | 254 / 495 | 266 / 582 |

A frame on VR has 11.1 ms: all of it together adds less than one percent of that.

## With other mods

| Mod | What it changes | What is left for the prototype |
| --- | --- | --- |
| High FPS Physics Fix (flat) | The code inside `bhkWorld::SetDeltaTime`: the step is the frame's time. `UntieSpeedFromFPS` and `FixStuttering` each do so | **It already gives flat what `frame` does**: held ball 0.05 mm, jump 1.22 m. `frame` stays off beside it. `solver` works with it and takes the chain's gaps from 1.6 to 0.2 mm for 0.04 ms a frame; so does `bTimedSleep` |
| ROCK (VR) | The same call that `frame` hooks. It isn't in the VR install's profile in use, only in others. Its `HavokTimingFix`, on by default, takes one step of the frame's length, or more when a frame is longer than 1/70 s | By its source, the same as `frame`. Not run together |
| Heisenberg (VR) | The same call | As ROCK, by its source |

## Known differences from the game

- **Sleep comes sooner with shorter steps**: 0.30 s for a body at rest with the game's step, 0.20 at 90 steps a second, 0.14 at
  125; and what drifts at up to 30 mm/s is stopped, not only up to 23. `bTimedSleep` gives both back exactly
  (`physics/lab-sleep`). **A pile doesn't freeze while it leans** (VR, six piles with each setting, `physics/pile-rests`): it slept
  after 1.7 to 4.7 s with `frame` in any combination and after 2.6 to 9.7 with the game's steps, and when it was woken nothing in it
  fell: the farthest thing moved 0.2 to 31 mm. `bTimedSleep` made no difference there: shorter steps let a pile settle sooner. On
  1.11.240 beside High FPS Physics Fix eleven of twelve piles moved less than 0.4 mm, and one, with `bTimedSleep`, 47.
- **Breakable joints hold a heavier steady pull**: 1.4 times at 90 steps a second and 1.7 at 125, with 8
  iterations and tau 0.6 1.5 and 2.1, since one step's impulse is compared. A
  blow breaks them about as before, 0.9 to 1.2 times (`physics/lab-break`).
- A thing is shown up to 1/60 s late with `between`.
- High FPS Physics Fix has had flat players with one step a frame for years, with these same differences.
