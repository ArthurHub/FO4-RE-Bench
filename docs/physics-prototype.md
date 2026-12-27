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
| `measure` with `frames`, `follow` | The next frames as things are. `follow` takes reference IDs, or `held` |
| `results` | The numbers. Each is also in the bench's log |
| `scene`, `clear` | The scene alone, to look at; and taking it away. Clear it before a load or a `coc` |

The variants of `compare`: `game`, `frame`, `between`, `solver`, `frame+solver`, `frame+sleep`, `frame+solver+sleep`, `between+solver`,
`all`. Numbers of cost count only while nothing else loads the CPU.

The probes are in the slice `physics`: `sites` (whose code is at the places), `step-each-frame`, `solver`, `near-bodies`, and
`lab-sleep` and `lab-break`, which use worlds of their own.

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

## With other mods

| Mod | What it changes | What is left for the prototype |
| --- | --- | --- |
| High FPS Physics Fix (flat) | The code inside `bhkWorld::SetDeltaTime`: the step is the frame's time. `UntieSpeedFromFPS` and `FixStuttering` each do so | **It already gives flat what `frame` does**: held ball 0.05 mm, jump 1.22 m. `frame` stays off beside it. `solver` works with it and takes the chain's gaps from 1.6 to 0.2 mm for 0.04 ms a frame; so does `bTimedSleep` |
| ROCK (VR) | The same call that `frame` hooks. Its `HavokTimingFix`, on by default, takes one step of the frame's length, or more when a frame is longer than 1/70 s | By its source, the same as `frame`. Not run together |
| Heisenberg (VR) | The same call | As ROCK, by its source |

## Known differences from the game

- **Sleep comes sooner with shorter steps**: 0.30 s for a body at rest with the game's step, 0.20 at 90 steps a second, 0.14 at
  125; and what drifts at up to 30 mm/s is stopped, not only up to 23. `bTimedSleep` gives both back exactly
  (`physics/lab-sleep`). In the scenes the pile didn't sleep noticeably sooner, and nothing froze while it leaned.
- **Breakable joints hold a heavier steady pull**: 1.5 times at 90 steps a second, 2.1 at 125, since one step's impulse is compared. A
  blow breaks them about as before, 0.9 to 1.2 times (`physics/lab-break`).
- A thing is shown up to 1/60 s late with `between`.
- High FPS Physics Fix has had flat players with one step a frame for years, with these same differences.
