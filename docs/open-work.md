# Open work

What isn't done, and where to begin with each. Counts are of 2026-12-26; the ledger and [results/](../results/README.md) have
today's.

| Work | Needs |
| --- | --- |
| [Run the probes on 1.10.163 and 1.10.984](#never-run-on-110163-and-110984) | Two more test installs |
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

## Bindings that are still `checked`

114 bindings in FO4-CommonLib's headers still carry `// VR: checked`: proven in the exes, not seen to work on VR. The ledger has 494 rows
with that marker. Most of them (373) are types and layouts, which have no line to mark in a header; 108 are functions, hook sites
and helpers. 45 of the functions are watched by `R30/watch-calls`: the engine didn't call them in a session of probes, so what is
missing is a session that does what they are for (loading a save, building in the workshop, aiming, VATS). This lists the rows:

```sh
grep '"marker":"checked"' tools/LibxseSync/ledger.jsonl
```

Thirteen older functions are marked `tested` on a probe whose kept notes say `0 calls` for them: five of `R22/render-watch-hot`, three
of `R16a/own-movie`, and one each of `R22/render-watch`, `R23/watch-calls`, `R13/load-graph-files`, `R16a/load-anim-graphs` and
`R13/render-scaleform-context`. The probes only watch most of them, and no committed results file has a call: unless a new run sees
one, the marker goes back to `checked`.

A row's note says what was tried. Look first whether a newer probe already calls the function: then only the marker is late
([closing a round](method.md#closing-a-round)).

## Probes that fail or skip

The outcomes in `results/`. Anything else that fails is new.

### Failures

| Probe | Game | Why |
| --- | --- | --- |
| `Sweep/actors-update-vrui` | VR | `XDI.dll` hooks `UpdateVRUI` first. Passes only without that mod |
| `D/physics-world` | Both | Old outcome. The probe waits for the engine to call a function that it doesn't call in a normal session |
| `D/ext-cell`, `D/target-reset` | 1.11.240 | The same |

The first fails in every full run on VR. In the last ones (2026-12-26) `R26/items-gun` failed on VR and `S4/restore-and-toggle` on
1.11.240 as well, after others had used the weapon; both pass when they are run again. The three `D/` probes
[run by name](probes.md#probes-that-run-by-name), so a full run leaves them out, and their outcomes are of 2026-12-23. They need another
scene or another way to look; the bindings aren't known to be wrong.

### Skips

| Why | Probes | To settle it |
| --- | --- | --- |
| A mod replaces the game's memory manager | `D/scrap-heap`, `R13/render-clean-pools`, `R14/misc-mem-scrap-heap`, `R14/misc-mem-heap-pages`, `R16a/load-mem-layout`, `R16a/types-alloc-tour`, `R28/havok-heap`, `R28/havok-memory-system` | A session with [that patch off](running-games.md#mods-that-change-what-a-probe-sees). The two of `R28` passed that way |
| Not in this version of the game | `R14/files-qempty-string`, `R14/files-res-id-converters` (VR); `R14/misc-ui-sfx-pause`, `R15/mods-force-activate` (1.11.240) | Nothing to do |
| Not on VR | `R21/ui-camera-states`, `R21/ui-hud-widget` | Nothing to do |
| The scene has nothing to judge | `R22/render-tiled-lights` (lamps), `R17b/sinks-workshop-pickref` (a listener for the event), `R17a/events-bink` (a video), `R24/menus-container` (an item to show), `R13/hooks-equip-spell` (a one-handed item to come back) | Run it in such a scene |
| The engine didn't get there | `D/menu-code-object`, `D/physics-system` | Another way to cause the call |
| Needs a new session, or two | `R14/save-vm-linker`, `R14/save-form-record-load`, `R13/nav-cells-kill-statics` | [Its rules](probes.md#probes-that-run-by-name) |
| Its hook has to be written while the game loads | `R16a/papyrus-gc-save` (1.11.240) | Name it in `aLoadTimeProbes` |

## Pending rows

1,481 rows are `pending`: 737 functions, 555 types, 126 globals, 46 hook sites and 17 layouts. Each has a note that says what
is missing. They fall into a few kinds:

| What is missing | Rows | How one could go on |
| --- | --- | --- |
| **The size of a class.** No constructor call, sized delete or static object gives it | Most types in S17 to S31 and r16b, the largest group | A recorded allocation in the game (`R15/types-alloc-trace`); on 1.10.163 it has never run |
| **The class has no vtable** of its own: the type information names it only as a base | Many types in S27, S29, S31 | Its derived classes show how far it reaches |
| **The Bethesda.net library's** HTTP classes, only in 1.10.163 and VR | About 90, most in r16b | Little use for a mod: last |
| **The name of a function.** No symbol, no string names it | S17, r15a, r16b | Read its callers. r30 did this for the 235 that the survey of mods had found; its rows say what each one does |
| **The type of an argument** isn't declared | S17, S23, S28 and others | Declare the type first |
| **A record isn't mapped:** the HUD's data, the previs and culling frames, the streamers' queues | r22, r23, r24, r26 | Map the record; most functions beside it follow |
| **A step inside the engine** that no mod would call. The public function around it is bound | Most of r23, r24, r26 | Only when someone needs a hook there |
| **A hook site proven on 1.11.240 only**, from a flat mod, without a twin on the others | r15a | Read the function on each version |

The biggest slices are S17 (389), r15a (255), r26 (197), r16b (144) and S31 (94). To list one:

```sh
python -c "
import json
for line in open('tools/LibxseSync/ledger.jsonl', encoding='utf-8'):
    row = json.loads(line)
    if row['status'] == 'pending' and row['slice'] == 'S31':
        print(row['kind'], row['name'], '|', row['note'][:150])"
```

Leads that have no row yet, because nobody could name them: about 620 places from r21's survey of public mods, and about 200
classes with 642 members from r25b's. They come again when the survey is repeated ([sources](sources.md#mods)).

## Open questions

| Question | What is known |
| --- | --- |
| Why does VR crash when `S10/cell-change` runs right after `R13/load-change-world`? | `coc SanctuaryExt` then loads a cell that was already freed. Who frees it isn't known. Run `S10/cell-change` first, or load a save between the two |
| What arguments do the virtuals of `hkDataArrayImpl`, `hkDataClassImpl`, `hkDataObjectImpl` and `hkDataWorld` take? | They have their names and are declared `()`. In 15 of them the exes read two or three arguments, so the signatures can be found |
| Why does VR hang at the next change of cell after `R13/nav-cells-overlap`? | Only on VR, and only after that probe. It runs last until this is solved |
| Where does an actor end up after `Actor::RequestRotate`? | It takes a point and a tolerance. A settler asked for a quarter turn ended somewhere else (`S23` probes) |
| Where is `BSShadowDirectionalLight::unk260` on VR? | One function hints at 0x25C rather than 0x250. The member has no name yet |
| What size has a class on 1.10.163 where only 1.10.984 has a sized delete? | A trace of allocations would say |

These answers aren't verified; each is a place to begin.

## What needs a person

| What | Why |
| --- | --- |
| `R13/load-full-reset` on VR | Its crash comes from `po3_SpellPerkItemDistributorF4.dll`, and switching that mod off needs a hand in MO2 |
| A session with ROCK, a physics mod for VR | Whether its hooks and the bindings of the same places get along |
| Every change of how the game looks or feels | A probe measures; it doesn't judge |
| [Better physics](IDEAS.md#better-physics-on-fallout-4-and-fallout-4-vr) in the headset: a step in each frame, 8 iterations | The numbers are in; whether hands and piles feel better isn't |

## Held for the owner

A change that would break a mod's code or change what it means waits for the [owner](glossary.md)'s yes. Nothing waits now:
`hknpPhysicsSystemData`'s arrays, declined once, got their element types in r29.

## Other things owed

- **A second batch for the VR Address Library's database:** the VR addresses proven since release 1.15.0
  ([giving back](sources.md#giving-back)). They are the rows of the ledger with a VR address and no row in the release's CSV.
- **FO4-CommonLib's version.** Its work is on `Libxse-commonlib-sync`, still 2.0.0, with more than 100 breaking changes in it. A
  merge into the main branch needs a new major version and a changelog that a mod's author can follow.
- **Scripts worth having in [tools/](../tools/):** launch a game and wait until the bench's tool answers; follow a run and list what
  didn't pass; compare the saves before and after a session; set, hash and restore a mod's setting; a lock for several people on one
  test install; find a circle in the allocator's free list from outside the game; and a check of the type IDs in `RTTI_IDs.h` and
  `VTABLE_IDs.h` against the exes, with the generator of their probes.
