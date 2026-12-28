# Open work

What isn't done, and where to begin with each. Counts are of 2026-12-27; the ledger and [results/](../results/README.md) have
today's.

| Work | Needs |
| --- | --- |
| [Run the probes on 1.10.163 and 1.10.984](#never-run-on-110163-and-110984) | Two more test installs |
| [See what rounds 31 and 32 didn't meet](#what-the-runs-of-rounds-31-and-32-left) | A game, in scenes nobody made yet |
| [Run round 33's probes](#round-33-hasnt-run), on both games | A game |
| [Run round 34's probes](#round-34-hasnt-run), on both games, then its [headset test](game-actions-headset-checklist.md) | A game, then a person |
| [Prove what is still only `checked`](#bindings-that-are-still-checked) | A game |
| [Settle the probes that fail or skip](#probes-that-fail-or-skip) | A game, some with a mod's setting changed |
| [Take a group of pending rows](#pending-rows) | Only the exes |
| [Answer an open question](#open-questions) | Mostly only the exes |
| [Judge with a person](#what-needs-a-person) | Someone in the headset or in MO2 |
| [Better physics, better graphics](IDEAS.md) | A project of its own |

## Never run on 1.10.163 and 1.10.984

Only the first seven probes ever ran there, on 2026-12-18 and 19. Every ID of those two versions is proven by the static checks
alone. They catch an ID that leads nowhere, and most that lead to the wrong function, but not all: on VR and 1.11.240 the probes
still found errors the static checks had passed.

**To begin:** set up the install as [running the games](running-games.md) says, run the Safe probes first, then a full run, and
fix what fails before running it on the second version. Expect 1.10.984 to agree with 1.11.240 on most IDs, and 1.10.163 with VR.
Probes that skip or have a limit for one version may have it wrong for these two: nobody has seen them there.

`R15/types-alloc-trace` on 1.10.163 also gives the sizes that no code there states ([below](#pending-rows)).

## What the runs of rounds 31 and 32 left

Both rounds and the [proof audit](method.md#kinds-of-proof) ran on VR and on 1.11.240 on 2026-12-27. What they didn't see waits for the next batch:

| What | How many | What would show it |
| --- | --- | --- |
| Functions of `R31/watch-functions` the engine didn't call on VR | 120 of 569 | Scenes nobody made: cooking, the robot workbench, a book, a scope, a companion's commands, crimes, sleeping |
| Functions it only counts, since no argument has a type to check | 127 on VR | A check of what the function changes, in the probe |
| What `TESWaterSystem::IsWaterObjectVisible` answers | 1 | `R22/own-water` at a water with a bound of its own; so far only the engine's calls of it are checked |
| `VATSMenu::UpdatePartInfos` on VR | 1 | VATS on a target, up to the list of its body parts. The binding was wrong and is corrected; 1.11.240 shows the new one |
| Rows of round 32 whose class no session had an object of | 160 with a probe, and 507 without one | `R32/layouts-open-menus` in the menus for cooking, robots, books, prompts and scopes, magic effects and packages of other kinds. A class that lives for less than a frame needs a hook |
| Members of round 32 seen, but not judged | In 123 classes; each row says which | Mostly plain numbers with nothing to compare them with |
| Sizes of `CachedRaycastData` and `TextureImage` | 2 types | `R31/types-sizes` saw them only inside larger blocks |

A `kept` in a row's `proof` says that a probe only ran it, or none looked, and that it keeps the marker from before the rule: 217 rows.

## Round 33 hasn't run

What public flat mods rely on, and the last part of round 32: proven in the exes alone, and its probes only compile. On VR and on 1.11.240:

1. The plan [full](../plans/full.txt) has them all but two. A run of only the new ones, with the gun, in this order: `R33c/shadow-state`, which changes the renderer's
   state inside a frame's draw and puts it back; in `qasmoke` the slices `R33a`, `R33b` and `R33c` and the new ones of `R32` (`actor-functions`, `combat-inventory`,
   `form-functions`, `place-functions`, `enum-references`, `hooks-*`, `layouts-singletons`, `io-manager`, `system-utility`, `pass-time`, `layouts-crime`); in Sanctuary
   `R33a/calls` and `R33c/read-layouts` again, for a sky, a weather and a cell with combined geometry.
2. The watches last, after a fight, a walk among lamps, a save, a load and a paired animation: `R33a/watch-calls`, `R33b/watch-calls`, `R33c/watch-calls`, and `R31/watch-functions` again.
   What wasn't called stays `checked`.
3. By hand: `R33c/vats-menu` with V.A.T.S. open on someone, and `R32/io-tasks`, which is Crashy, in a session of its own.
4. On 1.11.240, for six hook sites that moved to the caller that runs them: `R3/hook-sites`, `R15a/vrmods-sites`, `R21/engine-sites`, `R23/hooks-live` and `R31/hook-sites`.

`R33b/handle-list` fails with a mod that changes the format of handles. `R33b/hook-sites` names the mod where one has patched a site: Addictol does at many.

Without a probe: the lockless queues on VR (`BSTLocklessQueue`, whose counters are 0x40 bytes apart there, and `BSResource::Streamer` behind two of them). One that reads a queue
in use, such as the script machine's suspended stacks, is owed.

## Round 34 hasn't run

[Game actions](engine/game-actions.md): 12 functions, four call sites, and [the prototype](game-actions-design.md#the-prototype) that blocks and starts what a button does. Proven in the exes alone, the plain parts by unit tests.
Its 39 probes fit in one session on each game, about ten minutes.

**What the probes set up themselves:** a gun with rounds in the hand, drawn or put away, some rounds out of it for a reload; the container to activate; the walk a sprint needs; every menu, which they close again.
**What the one who runs them does:** the place, the wands' pose, and the order below.

| | VR | 1.11.240 |
| --- | --- | --- |
| 1 | A fresh session in `qasmoke`, god mode off. Both wands posed level and ahead (devbench `input action=pose`), for longer than the session | The same place, first person |
| 2 | `S19/wand-pick`, which tells whether the pose is good, then `R34/start-activate` by its name, before the player has moved | `R34/start-activate` by its name |
| 3 | `run` with the slice `R34` | The same |
| 4 | `R31/hook-sites` | The same |
| 5 | `coc SanctuaryExt`, `R13/ui-ws-mode`, which also closes the workshop's first tutorial box, then `R34/start-workshop` | The same |

Skips to expect:

| Probe | Where |
| --- | --- |
| `block-auto-move` | VR: its handler refuses the key |
| `input-gate` | 1.11.240: the function is inlined |
| `start-workshop` | In step 3, `qasmoke` has no workshop |
| `block-sprint`, `block-move`, `block-pipboy`, `block-favorites` | VR with a Vive's wands, whose pad has events of its own. `block-favorites` with Windows Mixed Reality's too |
| `block-move`, `block-wand-jump` | VR with the walking by stick off in the game's settings |
| `block-pipboy` | VR, when the pose isn't one that the game opens the Pip-Boy in |

Where a mod answers a button first, such as one that has a Pip-Boy or an attack of its own, the first try does nothing and the probe skips. A `start-` probe doesn't depend on the button.

No probe: the quicksave, the quickload and the screenshot (they write the user's own files), the throw, grabbing, leaving power armor, teleport and swimming, and on flat aiming, bashing and the point of view. The prototype does all but
teleport and swimming, so they can be tried by hand.

## Bindings that nothing calls on 1.10.984 and later

About 130 of the library's functions have a copy on 1.10.984 and later that [nothing calls](static-analysis.md#finding-a-function-on-another-version). A mod that calls one gets what it asks for;
one that hooks it gets nothing, and has to go to the caller that has the code inlined. `HookSites` gives that place for the ones a known mod patches, or 0 where there is none.

## Bindings that are still `checked`

513 lines of FO4-CommonLib's headers carry `// VR: checked`: proven in the exes, not seen to work on VR. The ledger has 2,174 rows with that marker:
1,031 layouts, 536 types, 380 functions, 103 vtables, 66 globals, 39 hook sites and 19 fixes, helpers and enums. A type, a layout or a vtable has
no line to mark in a header.

Many are watched by `R30/watch-calls` and `R31/watch-functions`: the engine didn't call them in a session of probes, so what is
missing is a session that does what they are for. For some of `R30/watch-calls`'s only the marker is late: it saw 101 of 139 on 2026-12-27. This lists the rows:

```sh
grep '"marker":"checked"' tools/LibxseSync/ledger.jsonl
```

A row's note says what was tried. Look first whether a newer probe already calls the function: then only the marker is late
([closing a round](method.md#closing-a-round)).

## Probes that fail or skip

The outcomes in `results/`. Anything else that fails is new.

### Failures

| Probe | Game | Why |
| --- | --- | --- |
| `Sweep/actors-update-vrui` | VR | `XDI.dll` hooks `UpdateVRUI` first. Passes only without that mod |
| `R31/cell-by-name` | VR | It fails late in a session as it should: [a mod](running-games.md#mods-that-change-what-a-probe-sees) leaves freed cells in the map |
| `D/physics-world` | Both | Old outcome. The probe waits for the engine to call a function that it doesn't call in a normal session |
| `D/ext-cell`, `D/target-reset` | 1.11.240 | The same |

The first fails in every full run on VR. The three `D/` probes [run by name](probes.md#probes-that-run-by-name), so a full run leaves them out, and
their outcomes are of 2026-12-23. They need another scene or another way to look; the bindings aren't known to be wrong.

These depend on what ran before them, and pass when they are run again alone:

| Probe | What disturbs it |
| --- | --- |
| `R26/items-gun`, `S4/restore-and-toggle` | Another probe that used the weapon |
| `S3/equip-sound-sites` | `R16a` first |
| `S25/substeps`, `R24/watch-calls`, `R14/misc-actor-death` | Failed once each: the length of a frame, one sound without a place, an actor read as none |
| `audit/settler`, `audit/actor-answers` | Enemies nearby: the settler goes back to the fight |

### Skips

| Why | Probes | To settle it |
| --- | --- | --- |
| A mod replaces the game's memory manager | `R28/havok-heap`, `R28/havok-memory-system` (VR); `R16a/types-alloc-tour` (1.11.240) | A session with [that patch off](running-games.md#mods-that-change-what-a-probe-sees). The two of `R28` passed that way on 1.11.240 |
| A mod changes what it judges | `physics/sites`, `physics/step-each-frame` (1.11.240) | A session without High FPS Physics Fix |
| Not in this version of the game | `R14/files-qempty-string`, `R14/files-res-id-converters` (VR); `R14/misc-ui-sfx-pause`, `R15/mods-force-activate` (1.11.240) | Nothing to do |
| Not on VR | `R21/ui-camera-states`, `R21/ui-hud-widget`, `R32/layouts-hud` | Nothing to do |
| The scene has nothing to judge | `R22/render-tiled-lights` (lamps), `R17b/sinks-workshop-pickref` (a listener for the event), `R17a/events-bink` (a video), `R24/menus-container` (an item to show), `R13/hooks-equip-spell` (a one-handed item to come back) | Run it in such a scene |
| The engine didn't get there | `D/menu-code-object`, `D/physics-system`, `R15a/ngvr-contains-character` (1.11.240) | Another way to cause the call |
| Needs a new session, or two | `R14/save-vm-linker`, `R14/save-form-record-load`, `R13/nav-cells-kill-statics` | [Its rules](probes.md#probes-that-run-by-name) |
| Its hook has to be written while the game loads | `R16a/papyrus-gc-save` (1.11.240) | Name it in `aLoadTimeProbes` |

## Pending rows

176 rows are `pending`: 163 types, 12 layouts and a hook site. Each has a note that says what is missing.

| What is missing | Rows | How one could go on |
| --- | --- | --- |
| **The Bethesda.net library's** classes, only in 1.10.163 and VR | 152 types, in S17 and r16b | About 100 have a proven size on one version, but their bases are templates over request types that nothing names. Nothing a mod makes: last |
| **Members of classes the library has** | 12 layouts: the container's quick view, `MoviePlayer` and `Movie`, two Havok queries, three maps and shapes | Read the offset on each version. The best ones to take next: mods use them |
| **Events nothing sends** (`BSSysMonFrameCaptured`, `ChargenCharacterUpdateEvent`, `VRDeviceConnectionChanged`, `VRModelSkinSettingsChanged`, `VROverlayChanged`) | 5 types | Their size can't be known from the exes: no code makes one, and a sink reads a bool at most |
| **Types built on the Bethesda.net library** | 4 types | With that library |
| **Something that uses it** | `BGSDialogueBranch::Flag`, `BSJobs::BSJobFunction` | No code that tests the flag's bits, and none that makes a job function, was found |
| **What the mod meant** | Fusion Tools' contour key | Its IDs lead to a function that has nothing to do with contours: ask its author |

`CalcContainerWeight` and `BSSteamSystemUtility::BSDAUUpdateThread` stay out for good. The first is made on the stack only and the second
inside a static object, so no trace of allocations can prove their size. Their rows are `wont-port` and say what is known.

To list one slice's:

```sh
python -c "
import json
for line in open('tools/LibxseSync/ledger.jsonl', encoding='utf-8'):
    row = json.loads(line)
    if row['status'] == 'pending' and row['slice'] == 'r25':
        print(row['kind'], row['name'], '|', row['note'][:150])"
```

Leads that have no row yet, because nobody could name them: about 620 places from r21's survey of public mods, and about 200
classes with 642 members from r25b's. They come again when the survey is repeated ([sources](sources.md#mods)).

## Open questions

| Question | What is known |
| --- | --- |
| Why did VR hang at the next change of cell after `R13/nav-cells-overlap`? | Five sessions did, on 2026-12-23. On 2026-12-26 two didn't, one of them fresh with that probe alone, and nothing in the probe or in the engine's function frees a block twice. A load can take almost 4 minutes on VR, so the five may have been ended too soon. It still runs last |
| Where does an actor end up after `Actor::RequestRotate`? | It takes a point and a tolerance. A settler asked for a quarter turn ended somewhere else (`S23` probes) |
| Where is `BSShadowDirectionalLight::unk260` on VR? | One function hints at 0x25C rather than 0x250. The member has no name yet |
| What size has a class on 1.10.163 where only 1.10.984 has a sized delete? | A trace of allocations would say |

These answers aren't verified; each is a place to begin.

## What needs a person

| What | Why |
| --- | --- |
| `R13/load-full-reset` on VR | Its crash comes from `po3_SpellPerkItemDistributorF4.dll`, and switching that mod off needs a hand in MO2 |
| A session with ROCK, a physics mod for VR | Whether its hooks and the bindings of the same places get along, and the prototype's solver beside its steps. Its profile has to be chosen in MO2 |
| Every change of how the game looks or feels | A probe measures; it doesn't judge |
| [The game actions](game-actions-design.md) in the headset, by [their checklist](game-actions-headset-checklist.md), once the probes have passed | A probe sees that a jump comes, not whether it feels like one |
| [The physics prototype](physics-prototype.md) in the headset, by [its checklist](physics-headset-checklist.md) | The numbers are in; whether hands and piles feel better isn't. Stairs, elevators, grenades and a real sign that breaks were not measured at all |

## Held for the owner

A change that would break a mod's code or change what it means waits for the [owner](glossary.md)'s yes. None does now.

VR functions left out because VR's version takes other arguments and nobody has settled them. Not a decision, but work a mod may ask for:

| Function | On VR |
| --- | --- |
| `UpdatePickRef` | 0x9D13C0 |
| `DoQuery` | 0x277D010 |
| `TestDynamicObject`, `TestFadeNodeGeometry` | 0x277FAC0, 0x2780080 |
| `LoadAndAttach3D` | 0x3C8B0 |
| `SetupDecalGeometry`, `SetupPointLightGeometry` | 0x291A4F0, 0x29214E0 |
| `BSDistantObjectInstanceRenderer::Render` | 0x28273E0 |
| `RenderLensFlare` | 0x27FA4D0 |
| `BSShaderAccumulator::RenderBatches`, `RenderAlphaGeometry` | 0x281E400, 0x281E640 |
| `CreateCommandBuffer` | 0x28F4500 |
| `GetAllButtonsForUserEvent` | 0x13457E0 |

## Other things owed

- **A second batch for the VR Address Library's database:** the VR addresses proven since release 1.15.0
  ([giving back](sources.md#giving-back)). They are the rows of the ledger with a VR address and no row in the release's CSV.
- **FO4-CommonLib's version.** Its work is on `Libxse-commonlib-sync`, still 2.0.0, with more than 100 breaking changes in it. A
  merge into the main branch needs a new major version and a changelog that a mod's author can follow.
- **Scripts worth having in [tools/](../tools/):** launch a game and wait until the bench's tool answers; follow a run and list what
  didn't pass; compare the saves before and after a session; set, hash and restore a mod's setting; a lock for several people on one
  test install; find a circle in the allocator's free list from outside the game; and a check of the type IDs in `RTTI_IDs.h` and
  `VTABLE_IDs.h` against the exes, with the generator of their probes.
