# Overview and history

## The goal

FO4-CommonLib is the C++ library that Fallout 4 VR mods and flat Fallout 4 mods use to reach the game. It is a fork of
CommonLibF4. When the work started, a sister library for flat Fallout 4 only,
[libxse/commonlibf4](https://github.com/libxse/commonlibf4), had 676 types and 383 function IDs that FO4-CommonLib
lacked, and nobody could say which of FO4-CommonLib's own declarations were right on VR.

The work set out to do three things, in this order:

1. **Bring over everything libxse has**, on every runtime: Fallout 4 VR 1.2.72 and flat 1.10.163, 1.10.984 and 1.11.240.
2. **Prove it**, first in the exes, then in the running game, and correct what FO4-CommonLib already had wrong.
3. **Go past libxse:** what the VR mods reverse engineered, what other mods hard-code, what the engine's own type
   information names, and Havok's internals.

The first two are done. The third is open-ended, and is what the later rounds are.

## What exists now

Counts of 2026-12-29. The command beside each one gives today's.

| What | Count | Command |
| --- | --- | --- |
| Ledger rows | 19,394: 14,602 ported, 3,558 already there or needing no binding, 8 pending, 880 not to port, 343 where FO4-CommonLib was right and libxse wrong, 3 placeholders in libxse | `python tools/LibxseSync/libxse_sync.py check` |
| Where the rows came from | 3,468 from libxse, 3,927 from mods, 10,814 found in the exes, 1,185 led to by a decompilation and read in the exes | the `source` field of [ledger.jsonl](../tools/LibxseSync/ledger.jsonl) |
| Probes | 1,690 in 336 files, with the plans' set-up steps | `grep -r "REBENCH_PROBE(" src --include=*.cpp \| wc -l` |
| Probes with an outcome on VR | 1,655: 1,631 passed, 21 skipped, 3 failed | the command below |
| Probes with an outcome on flat 1.11.240 | 1,615: 1,583 passed, 29 skipped, 3 failed | the same |
| Probes with an outcome on flat 1.10.163 | 1,613: 1,596 passed, 16 skipped, 1 failed | the same |
| Probes with an outcome on flat 1.10.984 | 1,612: 1,596 passed, 15 skipped, 1 failed | the same |
| FO4-CommonLib commits of this work | 582, of them 186 with a breaking change | `git log --oneline e7f6d8e..` in the submodule |
| Mods in the index of hard-coded addresses | 33 | `python tools/ModREIndex/mod_re_index.py report` |

```sh
python -c "
import collections, glob, json
for f in sorted(glob.glob('results/*.json')):
    p = json.load(open(f, encoding='utf-8'))['probes']
    print(f, len(p), dict(collections.Counter(v['status'] for v in p.values())))"
```

The failures and their reasons are in [open work](open-work.md#probes-that-fail-or-skip).

**Two things to keep in mind when reading those numbers:**

- Rounds are run on VR and 1.11.240 only. 1.10.163 and 1.10.984 had their first whole tests on 2026-12-29, which found no wrong ID and
  no wrong layout; a round after that is only checked there, by the static tools.
- FO4-CommonLib's work was merged into the library's `master` and the framework's `dev` on 2026-12-30, as version 3.0.0. What it
  changes for a mod is in the library's
  [changelog](https://github.com/ArthurHub/FO4-CommonLib/blob/master/CHANGELOG.md).

## The pieces

| Piece | Where | What it does |
| --- | --- | --- |
| FO4-CommonLib | `external/FO4-CommonFramework/external/FO4-CommonLib` | The product: the declarations |
| The bench's DLL | [src/](../src/) | Runs the probes in the game. A developer's tool: it isn't released |
| The static tools | [tools/](../tools/) | Read the exes and compare them with the declarations |
| The ledger | [tools/LibxseSync/ledger.jsonl](../tools/LibxseSync/ledger.jsonl) | One row per item: where it came from, what became of it, and the evidence |
| The results | [results/](../results/README.md) | The latest outcome of each probe, per runtime |

## How it went

The work ran from 2026-12-17 to now, in slices and rounds. A slice is an area of libxse, `S1` to `S31`; a round is a later
batch, `r2` onwards. Both names are slices in the ledger, and a probe's ID starts with its slice (`S3/play-then-stop`,
`R14/misc-render-line-shapes`), so the name leads from a probe to its rows and back. The commits of both repos have a body
that says what a change is for: `git log` is the detailed history, and this page only the map.

### Tooling (2026-12-18)

The bench, its checked input folder, the probe model, and the four tools. The first run of the tools over the existing
library already found wrong IDs of another class's vtable on 1.10.984 and wrong VR layouts of the input devices, the
cameras, the menus and the renderer.

### libxse parity: S1 to S18, `ogonly`, `audit`

| Slices | Area | What was wrong in FO4-CommonLib before |
| --- | --- | --- |
| S1 | Fixes and layouts | Input event handlers in the wrong VR slots; VR layouts of input devices, projectiles, cameras, the player and the menus; the archive index's size on 1.11.x |
| S2 | Helpers for transforms, handles, collision filters | |
| S3 | Audio, the pilot of the whole pipeline | Class results of member functions weren't returned as the engine returns them |
| S4 | Inventory and equipping | |
| S5 to S7 | Havok: bodies and the world, shapes, physics systems and signals | Several body and motion fields had misleading names; Havok's own reflection data gave the right ones |
| S8, S10, S11, S12, S13 | Detection and AI, events, input handlers, actors and forms, the world | Two flat IDs missing |
| S14, S15 | Rendering and culling; menus, HUD, Pip-Boy, Scaleform | |
| S9 | Papyrus registries, the F4SE interface | `GetSaveFolderName` tested its flag the wrong way round |
| S18 | Dialogue and quests, character editor, magic, saves, formulas, console, radio, and 1,600 RTTI and vtable IDs of 1.11.x | |
| `ogonly` | Bindings that had only a 1.10.163 ID | Each stopped a 1.10.984 or 1.11.240 game with the missing-ID box |
| S17, `audit` | The questions only the exes could answer; a check of every ID in the library | `ConsoleLog::Print` on 1.10.984 and later; three wrong IDs; every default object from index 230 on was read one slot early |

### Past libxse: S19 to S31 and r2 to r13

A search of the exes listed what the library still lacked: 3,581 classes with type information and no declaration, 3,275
functions without a binding, and 1,970 places that mods hard-code. S19 to S31 took them by area (VR interaction, events,
rendering, scene graph, actors, extra data, the rest of Havok, animation, menus, the data handler, files and memory,
quests, navigation).

| Round | What it added | What it found wrong |
| --- | --- | --- |
| r2, r4 | Workers, form owners, strings, threads, files, scripts, references, Scaleform, Havok helpers | `BGSLocalizedString`'s assignment kept a trailing NUL; a constructor takes one more argument on 1.10.984 and later |
| r3, r6 | `HookSites`: the call sites and patch sites that mods write to, one declaration for every runtime | |
| r5, r7, r8, r9 | About 1,000 classes from the engine's type information, by group | 216 NetImmerse type entries named other data on VR; `Interface3D::Renderer`'s VR layout; two extra data classes with no type of their own |
| Held items | Breaking corrections that waited for approval | REL called a member function with a small class result the wrong way; `BSInputEnableManager`'s flags were 4 bytes early everywhere |
| `small`, `Sweep` | Leftovers, and 417 bindings moved from `checked` to `tested` | `TESDataHandler`'s data sits 8 bytes further on 1.10.984 and later; `RenderPassArray` called VR with flat's order; camera functions declared as members were static |
| r10, r11 | Types of 32 extra data classes; probes that record while the game loads or draws | `GetByType<T>` on those 32 always answered null |
| r12, r13 | Sizes of 245 classes from the engine's sized delete, more classes, 93 VR type entries | Seven classes with a wrong size; a function that returned a list declared as returning a pass |
| `ovl` | A scan of every overloaded virtual | Five pairs of overloads each called the other, on every runtime |

### r14 to r20: what mods bind, and names

| Round | What it added | What it found wrong |
| --- | --- | --- |
| r14 | Havok's reflection, streams, saves, and what VR mods hard-code | `AutoScrapBuffer` was freed twice when returned |
| r15 | Engine functions that F4SE, Buffout 4 and flat mods reach | |
| r16 | 83 more classes; probes for the last unproven bindings | 12 IDs that 1.11.240 lacks |
| r17, r18 | 741 and then 104 virtual functions renamed from placeholders to the names in a community list for 1.11.221 | `IAITarget`'s virtuals overrode another class's by accident |
| r19 | Five bindings a mod's author needed: kill, ghost, ownership, essential, protected | |
| r20 | The signature check became a gate | Four wrong declarations, and 28 functions that dropped the engine's result |

### r21 to r36: other people's mods, rendering, gameplay, Havok

| Round | What it added | What it found wrong |
| --- | --- | --- |
| r21 | A survey of 497 public mod repositories; 443 bindings | `BSPreCulledObjects::QEnabled` answered another question; `Actor::StartCombat` dropped its result |
| r22 | Its own fixes first: handles passed by value; then shadows, lights, precombined meshes, terrain, water, draw calls | Eight functions read a handle as an address |
| r23 | Combat, detection, movement, power armor | VR layouts of the camera state and the image space manager |
| r24 | Sounds, books, containers, plugin list, the headset's rotation | `ClampFadeTimeSeconds` gave seconds where the engine takes milliseconds |
| r25, r25b | Names for 700 members that were `unk`, from mods' own struct declarations | Members of three classes sat too low; `BSInputEnableManager`'s event sources and the depth of field's settings had wrong offsets |
| r26 | 187 functions from the survey's leftovers | |
| r27 | Havok's classes from the reflection data in the exes, a Havok world a mod can make, and [how the game steps its physics](havok.md) | Four Havok members had the wrong meaning, and the contact callbacks lacked their arguments |
| r28 | Constraints and motors a mod can build, Havok's memory and containers, names and arguments for the virtuals of 50 Havok classes | `hkpConstraintData` lacked its base class; eight virtuals declared arguments that the game's code doesn't read |
| r29 | Names and types for what was unknown in Havok's step, solver, contacts, characters and vehicles; functions that change one contact; a study of [what tuning the solver brings](havok.md#what-tuning-brings) | `hknpSimulation::Collide` and `Solve` had no arguments; two arrays of the physics system's data were bytes; an engine function that scales friction barely does |
| r30 | 235 functions the survey couldn't name, read one by one, and 36 classes: Papyrus's timers and sight events, conveyor belts, rain and snow, the workshop, trigger volumes | The gamepad's virtuals lacked their arguments; a pick's members had misleading names |
| r31 | 1,300 of the 1,481 rows that were still open, 106 of which the library had already. Bound, with 30 found on the way: 683 functions, 370 types with a [proven size](../tools/ClassSizes/README.md), 121 globals and 46 hook sites; among them the payloads of 30 events and the ray cast at what is drawn | `AimModel::Component` and `MobIterOperator` were 8 bytes instead of 16; 1.10.163's ID of the nearest depth of the first person was the far one's. Hooks on the games' own calls then showed nine of its and earlier rounds' bindings with a wrong argument, `this` or answer |
| The proof audit | How well each of 4,709 tested bindings is proven, in the ledger's `proof` ([kinds of proof](method.md#kinds-of-proof)) | 252 had only run or had nobody looking at them; six names said the wrong thing. Later four VR addresses that were `tested` proved wrong, so a [stricter rule](method.md#kinds-of-proof) sent about 1,700 lines back to `checked` |
| r32 | Names, types and comments for 3,300 members in 800 classes that were `unk`, and for 175 virtuals: menus, packages, combat, movement, particles, geometry, sounds. [What no session met](open-work.md#what-the-runs-of-rounds-31-and-32-left) | Four base classes and `BSMemStorage` were 8 to 16 bytes too small; `BSWaterShaderProperty`'s list of passes was one of lights |
| r33 | What public flat mods hard-code beyond the survey: the renderer's shadow state, the script machine's stacks and strings, sub-graphs, wires, packfiles, and 73 hook sites | Four comments said the wrong thing about what a function gives, which only the running game showed |
| r34 | [Game actions](engine/game-actions.md): how the engine starts and refuses what a button does, and [a prototype](game-actions-design.md) that blocks and starts it | On VR some menus take only an event that names a wand |
| r35a | FO4VR's own forms of functions: its draws that take the scene's render state, its visibility queries, the view caster's long ray; the members of the HUD's quick container and of a movie; the types of a shape cast | `MakeSortedGroupBatch` and `QueueGroup` took the wrong one of VR's two render states |
| r35b | Probes for what r33 and r34 left: a grenade thrown, a thing grabbed, power armor left, the script machine's lockless queue | `PlayIdleAction` has its arguments in another order from 1.10.984 on |
| r36 | [Staged scenes](probes.md#plans): a fight, a town, crimes, lost limbs, four menus, and a probe of what only those have | |

### Tools, marks and blind readings (2026-12-28)

| What | What it added | What it found wrong |
| --- | --- | --- |
| Unit tests per runtime | FO4-CommonLib's tests run as each game of the build, without a game | Six classes' `GetMember` gave flat's offsets on VR in the build for all games |
| [SiteCheck](../tools/SiteCheck/README.md) | Every hook and patch site is declared in one header, `HookSites`, and held against the four exes | Two sites of Archive2 on 1.10.984 and later, which have none |
| [NeighbourCheck](../tools/NeighbourCheck/README.md) | Compares the code around a VR address with flat's | Five VR addresses that were a neighbour's: four callbacks of `DrawWorld` and `LoadingMenuPickGate` |
| The stop at a missing address | Any use of a binding the running game lacks, or a write near address 0, stops with a message that names the binding | |
| Three marks | `checked`, `tested` and `verified`, and [what each needs](method.md#kinds-of-proof) | |
| r37 | [How a frame is drawn](engine/frame.md) on VR, 1.10.163 and 1.11.240, and 76 bindings of it: the thread that draws on VR with its queue, the stages, the callbacks, the light lists | The thread was bound as a queue of its own; two lock comments and the light lists' said the wrong thing |
| r40 | Probes for 149 bindings that other mods use, by what the function changes | `DetectionListener`'s functions took no arguments; twelve comments said the wrong thing |
| r41 | Probes for 145 bindings, by what the engine's own calls change in actors, cells, cloth and menus, and a reading of every lock. [What they left](open-work.md#what-the-probes-of-r41-left) | The texture database's streamer was four times too large, so its lock and queues were read far past the object; `TESWaterSystem`'s lock had the wrong kind; `UpdatePosition` moves no body by itself; 13 classes had a lock in unnamed bytes |
| r42 | Probes for 121 bindings, by what the engine's own calls change in scripts and saves, lights and culling, faces, shapes, streamed textures and the frame. [What they left](open-work.md#what-the-probes-of-r42-left) | `PropertyGroupInfo` wasn't on the game's heap, so a mod's last reference freed the game's memory with its own runtime; `ClearDrawnMarks` ends the sun's shadow maps for single objects, and has a name that says so; ten comments said the wrong thing |
| r43 | Probes for 90 bindings that call the engine's functions on objects of the bench's own: weather, water, lists, nodes, streams, hits, triggers, the menus' data, keys. [What they left](open-work.md#what-the-probes-of-r43-left) | `BSCuller::sphereBounds` keeps its bounds in groups of four and was one bound to an entry; `HelpMessageManager`'s messages are in the array, not pointers in it; `AddQueuedLight` dropped its result; 16 comments said the wrong thing or too little |
| r44 | Probes for 48 bindings that call the engine's functions on stand-ins and own things: the renderer's copies, shaders and states, fading nodes, bodies, heads, lists of jobs | `CopyTexture`'s source and target had each other's name; a shadow hull's points are 16 bytes each; `ForceWeaponDrawnSheathed` lacked its slot and moves no weapon; 15 comments said the wrong thing or too little |
| r45 | [Whose heap](engine/memory-and-threads.md#heaps) every class is on that a mod may free: a survey of 6,228 classes, and a probe | About 45 classes lacked the game's operators or Havok's, so a mod's last reference or `delete` freed the game's memory with its own runtime; a script stack didn't pop its frames; `hkpRagdollConstraintData` had no constructor. [What is left](open-work.md#what-the-probes-of-r44-and-r45-left) |
| r46 | Probes for 61 bindings on own things: a workshop with a power grid, the build mode, the HUD's messages, the menus' checks, navmeshes, scenes, a settler's limbs. [What they left](open-work.md#what-the-probes-of-r46-left) | The engine's `BSTScrapSet` is a tree, and FO4-CommonLib had a hash table that two power functions wrote over; `GatherPowered`'s last argument counts a switch as off, not as on; `SendLockInfoToMenu` crashes without a lock |
| [Blind readings](method.md#blind-readings) | About 300 functions read again by somebody who hadn't seen the declaration | 14 wrong descriptions, 53 incomplete ones |
| f4_decomp's signatures against ours | A [second opinion](sources.md#f4_decomp) on 2,660 functions | Six functions with a result the game doesn't give, `BindCObject`'s ID on 1.10.984 and later, and five declarations with another type than the game's |
| [ReturnCheck](../tools/ReturnCheck/README.md) | Compares every declared result and argument with what the code does | `LoadTextureSet`'s argument, a result dropped by `ProcessUnneededObjectCleanup`, a comparison that passes only one byte, and VR's `SetLoadedRange`, which takes other arguments than flat's |
| r38, r39 | Probes for 287 bindings that only had been watched or called: each reads what the function changed or answered, on things of the probe's own, or around the game's own calls. [What they left](open-work.md#what-the-probes-of-r38-and-r39-left) | `TESAudio::GetRadioPauseCount` had the next counter's IDs on 1.10.984 and later, and `GetLoadingMenuPauseCount` counted the menus that pause the player's voice. Seven comments said the wrong thing |

## What the work taught about its own method

- **Reading beats copying.** Every source was wrong somewhere: libxse, mods, address databases, the 1.11.221 symbols applied
  to another version, and FO4-CommonLib. The exe decides.
- **Two games catch more than one.** A binding that passes on VR says nothing about its 1.11.240 ID.
- **About half of the probe failures were the probe's own wrong guess, the other half real bugs.** Read the engine's code
  before changing either side.
- **A class of error found once is worth a tool.** Overload order, handles by value and dropped results each became a check
  that now runs on the whole library ([method](method.md#the-static-gates)).
