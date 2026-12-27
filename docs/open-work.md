# Open work

What isn't done, and where to begin with each. Counts are of 2026-12-27; the ledger and [results/](../results/README.md) have
today's.

| Work | Needs |
| --- | --- |
| [Run the probes on 1.10.163 and 1.10.984](#never-run-on-110163-and-110984) | Two more test installs |
| [Run round 31's and 32's probes](#rounds-31-and-32-havent-run), on both games | A game |
| [Run the proof audit's probes](#the-proof-audits-probes-havent-run), on both games | A game |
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

## Rounds 31 and 32 haven't run

Their bindings, and the names round 32 gave to members, are proven in the exes alone. Their probes compile for both games, and none has run.
On VR and on 1.11.240, in this order:

1. `R27/havok-own-contact`, which judges [two members more](#changed-since-they-ran).
2. `R31/read-globals`, `R31/hook-sites`, `R31/calls`.
3. The [proof audit's](#the-proof-audits-probes-havent-run) eleven.
4. The slice `R32` in `qasmoke`: `run` with that slice takes all 23. The walks over every form take a long frame each, and
   `layouts-effect-models` loads up to 2,250 models. `layouts-hud` skips on VR, whose HUD has no widgets.
5. After `coc SanctuaryExt`: `R32/layouts-scene`, `layouts-scene-objects`, `layouts-sounds-regions` and `layouts-extra-*` again, which see more outside.
6. `R32/layouts-open-menus` by its name once in each of these menus: Pip-Boy, workshop, container, barter, terminal, book, dialogue, SPECIAL, looks.
7. A full run, since the rounds changed the size of two base classes, and named 181 virtuals with their arguments and results.
8. `R31/watch-functions`, after menus, a workshop, combat, VATS and a save in that session. It watches 620 functions, and for 166 of them
   it only counts the calls: no argument has a type to check. Its notes say "not judged" there, and such a function stays `checked`.
9. `R31/types-sizes`, in [a session of its own](probes.md#probes-that-run-by-name).

A probe of round 32 passes on the members it saw. One that no object of the session had isn't in its notes: read them before a row turns
`tested`. 522 of the round's 873 rows of members have no probe: their classes live for less than a frame, or no session was found that makes
one. A hook could see most of the first kind.

Then [close the round](method.md#closing-a-round) for what they judged. A failure is as likely an error of the binding as of the probe.

## The proof audit's probes haven't run

The audit read what the probe of each `tested` binding compares ([kinds of proof](method.md#kinds-of-proof)). 252 rows
have a `kept` in their `proof`: a probe only ran them, or none looked at them, and they keep the marker from before the rule. Twelve
probes of the slice `audit` judge what the audit found weak or wrong. None has run. On VR and on 1.11.240, all in `qasmoke`:

1. `audit/default-objects`, `world-records`, `magic-records`, `reference-members`, `own-objects`, `actor-answers`, `head-tracking`,
   `process-values`, `gun-rounds`, `clip-generators`, `knock-down`: `run` with the slice `audit` takes all eleven.
2. `audit/save-buffers`, by its name, after the full run: it makes and deletes saves of its own.

Nine functions are `tested` in the headers with no probe that judged them, and no mod proved them. Each keeps the marker only until its
probe has run. If it fails, or there is none, the marker goes back to `checked`:

| Function | Its probe |
| --- | --- |
| `BGSLoadGameBuffer::Load`, `BGSSaveGameBuffer::Save` | `audit/save-buffers` |
| `Actor::SetCurrentAmmoCount` | `audit/gun-rounds` |
| `Actor::SetRelationshipRank` | `audit/actor-answers` |
| `BSStringT::Set`, `TESQuestTarget::REF_DATA::GetReference` | `audit/own-objects` |
| `TESWaterSystem::IsWaterObjectVisible` | `R22/own-water`, at a water that has bounds of its own |
| `ControlMap::DoLoadControlMapFile`, `TaskQueueInterface::QueueWorkshopItemRepair` | None yet |

## Bindings that are still `checked`

840 lines of FO4-CommonLib's headers carry `// VR: checked`: proven in the exes, not seen to work on VR. Most are of round 31, whose probes
[haven't run](#rounds-31-and-32-havent-run). The ledger has 2,626 rows with that marker: 1,088 layouts, 726 functions, 537 types, 114 globals,
103 vtables, 39 hook sites and 19 fixes, helpers and enums. A type, a layout or a vtable has no line to mark in a header.

Of the ones from before, 45 functions are watched by `R30/watch-calls`: the engine didn't call them in a session of probes, so what is
missing is a session that does what they are for (loading a save, building in the workshop, aiming, VATS). This lists the rows:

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

The first fails in every full run on VR. In the last ones (2026-12-26) `R26/items-gun` failed on VR and `S4/restore-and-toggle` on
1.11.240 as well, after others had used the weapon; both pass when they are run again. So did `R14/misc-actor-death` on 1.11.240 on 2026-12-27: it had read an
actor of the engine's as no actor, once. The three `D/` probes
[run by name](probes.md#probes-that-run-by-name), so a full run leaves them out, and their outcomes are of 2026-12-23. They need another
scene or another way to look; the bindings aren't known to be wrong.

### Changed since they ran

`R27/havok-own-contact` judges two more members, `hknpCsContactJacRange::numTempBytes` and `maxManifoldPoints`, since 2026-12-27. Its outcomes are
from before that: run it on both games, then mark the ledger row that names it.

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
| [The physics prototype](physics-prototype.md) in the headset, by [its checklist](physics-headset-checklist.md) | The numbers are in; whether hands and piles feel better isn't. Stairs, elevators, grenades and a real sign that breaks were not measured at all |

## Held for the owner

A change that would break a mod's code or change what it means waits for the [owner](glossary.md)'s yes:

- **Four base classes are larger than the 8 bytes they are declared with**, on every version: `CombatBlackboardMemberBase`,
  `MagicItemTraversalFunctor` and `BSTaskletGroupData` are 0x10, `SaveLoadMagicCasterVisitor` is 0x18. The right size moves the members of a
  mod's class derived from one. Until then each one's comment warns. The evidence is in the ledger's row
  `MagicItemTraversalFunctor and four 8-byte bases`. `MobIterOperator` and `AimModel::Component` had the same error and are corrected.

- **`BSMemStorage` is 0x38 bytes**, and FO4-CommonLib has 0x30: the game's own allocations say so. One more member at 0x30, whose name nobody knows.
- **`BSWaterShaderProperty::waterFogPasses` isn't a list of passes.** 0x98 to 0xC0 is one `BSShaderPropertyLightData`, built, copied and freed
  as one, and `waterFogPasses` is the inside of it. The right member is `lightData` at 0x98; a mod that uses the old name has to follow.
- **`IOManager`, `BSSystemUtility` and `BSGameDataSystemUtility`** have another layout on each version, `IOManager` even another size of its base.
  Their members need getters with an offset for each version, or stay unnamed.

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
