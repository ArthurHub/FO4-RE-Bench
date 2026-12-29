# Open work

What isn't done, and where to begin with each. Counts are of 2026-12-28; the ledger and [results/](../results/README.md) have
today's.

| Work | Needs |
| --- | --- |
| [Run the probes on 1.10.163 and 1.10.984](#never-run-on-110163-and-110984) | Two more test installs |
| [See what rounds 31 and 32 didn't meet](#what-the-runs-of-rounds-31-and-32-left) | A game, in scenes nobody made yet |
| [See what rounds 33 and 34 left](#what-the-run-of-rounds-33-and-34-left) | A game, mostly for new probes |
| [Try the game actions](game-actions-headset-checklist.md) | A person in the headset |
| [Prove what is still only `checked`](#bindings-that-are-still-checked) | A game |
| [Read more bindings blind](#bindings-that-nobody-read-blind) | Only the exes, and two readers |
| [Finish the renderer's study](#the-renderer) | The exes, then a VR game |
| [Settle the probes that fail or skip](#probes-that-fail-or-skip) | A game, some with a mod's setting changed |
| [Take a group of pending rows](#pending-rows) | Only the exes |
| [Answer an open question](#open-questions) | Mostly only the exes |
| [Judge with a person](#what-needs-a-person) | Someone in the headset or in MO2 |
| [Better physics, better graphics](IDEAS.md) | A project of its own |

## Never run on 1.10.163 and 1.10.984

Only the first seven probes ever ran there, on 2026-12-18 and 19. Every ID of those two versions is only checked, by the static
tools. They catch an ID that leads nowhere, and most that lead to the wrong function, but not all: on VR and 1.11.240 the probes
still found errors the static checks had passed.

**To begin:** set up the install as [running the games](running-games.md) says, run the Safe probes first, then a full run, and
fix what fails before running it on the second version. Expect 1.10.984 to agree with 1.11.240 on most IDs, and 1.10.163 with VR.
Probes that skip or have a limit for one version may have it wrong for these two: nobody has seen them there.

`R15/types-alloc-trace` on 1.10.163 also gives the sizes that no code there states ([below](#pending-rows)).

## What the runs of rounds 31 and 32 left

Both rounds and the [proof audit](method.md#kinds-of-proof) ran on VR and on 1.11.240 on 2026-12-27. What they didn't see waits for the next batch:

| What | How many | What would show it |
| --- | --- | --- |
| Functions of `R31/watch-functions` the engine didn't call on VR, still `checked` | About half of its 597 in one session; nobody has counted them over the sessions | Scenes nobody made: sleeping, a companion's commands, a warning for stealing, a combat group that splits. The plan `scenes` made the menus, the crimes, the fights and the lost limbs |
| Functions it only counts, since no argument has a type to check | 121 on VR | A check of what the function changes, in the probe |
| What `TESWaterSystem::IsWaterObjectVisible` answers | 1 | `R22/own-water` at a water with a bound of its own; so far only the engine's calls of it are checked |
| Rows of round 32 whose class no session had an object of | 148 with a probe, and 468 without one | Magic effects and packages of other kinds, a mount, a scope. A class that lives for less than a frame needs a hook |
| Members of round 32 seen, but not judged | In 123 classes; each row says which | Mostly plain numbers with nothing to compare them with |
| Sizes of `CachedRaycastData` and `TextureImage` | 2 types | `R31/types-sizes` saw them only inside larger blocks |

## What the run of rounds 33 and 34 left

The rest of round 32, round 33 and the [game actions](engine/game-actions.md) of round 34 ran on VR and 1.11.240 on 2026-12-27, and the scenes and owed probes of `R35b` and `R36` on 2026-12-28. The runs showed no wrong address,
but a run can't tell a neighbour of the right one: that takes [NeighbourCheck](../tools/NeighbourCheck/README.md). What waits:

| What | How many | What would show it |
| --- | --- | --- |
| Functions and globals nothing called, or a probe only ran | 24, still `checked` | A scene: a mount, a grenade aimed, grass, a cube map. The ledger's notes say which |
| `setup/vats` on VR | One set-up step | It opens V.A.T.S. with the settler's parts in two tries of four; else the menu lists none, with the hand posed the same. Then `R33c/vats-menu` skips: run both again. Not known: what the ray of the weapon hand hits when it fails |
| Layouts of round 32 not judged whole | 869 rows of 1,060 | [As above](#what-the-runs-of-rounds-31-and-32-left) |
| Game actions no probe tries | Teleport, swimming; quicksave, quickload and the screenshot, which write the user's own files | The prototype starts neither of the first two: a probe for their block |
| `VATSMenu::UpdatePartInfos` | One function, `checked` | The parts are the right ones once V.A.T.S. is open (`R33c/vats-menu`, both games). A probe that calls it on an emptied list would show that it fills them |
| `Renderer::SetPerFrameConstants` | One function, `partial` | Only the camera's matrices are judged, not the rest of its buffer |

`R33b/handle-list` fails with a mod that changes the format of handles. `R33b/hook-sites` names the mod where one has patched a site: Addictol does at many.

## Bindings that nothing calls on 1.10.984 and later

About 130 of the library's functions have a copy on 1.10.984 and later that [nothing calls](static-analysis.md#finding-a-function-on-another-version). A mod that calls one gets what it asks for;
one that hooks it gets nothing, and has to go to the caller that has the code inlined. `HookSites` gives that place for the ones a known mod patches, or 0 where there is none.

## Bindings that are still `checked`

2,012 lines of FO4-CommonLib's headers carry `// VR: checked`: read in the exe, and nobody has seen on VR what they do. About 1,440 of them
were `tested` until 2026-12-28, when [the rule for `tested`](method.md#kinds-of-proof) became stricter. Most of those run in the game already, and
need a probe that looks at what they do. The ones a mod is likely to call come first.

| What the ledger's `proof` says | Rows | What earns `tested` |
| --- | --- | --- |
| `watched`: a hook saw the game call it as declared | 812 | A probe that looks at what the function changes or answers |
| `ran`: a probe called it and looked at nothing | 133 | A check, often in the probe that calls it already |
| `result`: its answer is plausible | 75 | A comparison with something the function didn't make; `gap` says what is missing |
| `site` without a `place` | 76 | NeighbourCheck on the function, reading the code, a mod's live write, or a hook there that does its work |
| Nothing: about 295 lines whose test nobody wrote down | None for 221 of the lines | A row, and the probe to name in it. Many are called by passing probes: `hknpWorld`, `bhkNPCollisionObject`, the hook IDs of `BGSSaveLoad.h`. FO4-CommonLib's commit `ed07617a` is the list |

The other rows with that marker are 1,306 layouts (112 of them only read in the exes), 544 types and 103 vtables, which have no line to mark in a header, and functions the engine
didn't call in a session of probes. This lists the rows of one kind:

```sh
grep '"marker":"checked"' tools/LibxseSync/ledger.jsonl | grep '"kind":"watched"'
```

Among them are `DrawWorld::SetUpdateWaterFunc`, which `audit/draw-callbacks` judges only where the draw updates water, and the VR draw functions of
`R35a/watch-states`, each called as declared. `VATS::SetMode` too: `R21/ui-vats` gives it the mode it has already. A probe that enters the
playback (`kPlayback` on flat, `kPlaybackVR` on VR) and leaves it again would show what it does.

The probes of `R38` and `R39` took up 287 of the rows that lost `tested`. [What they left](#what-the-probes-of-r38-and-r39-left) is its own list.
The rest is ranked: first what the owner's mods use, then what other mods hard-code, then what changes something in the game.

A row's note says what was tried. Look first whether a newer probe already shows what the function does: then only the marker is late
([closing a round](method.md#closing-a-round)).

## What the probes of R38 and R39 left

They ran twice on each game on 2026-12-28. These wait for the next batch; none of the bindings is known to be wrong:

| What | Why it is open |
| --- | --- |
| `R39/render-effects` on VR | Every row of it was right but one, so none counts on VR: in 6 of 400 calls Direct3D's viewport wasn't the one `SetDirtyStates` was to set. Most likely the game drew with a deferred context there and the probe asked the main one. It asks the state's own context now. One run gives `tested` to `WaitBufferUntilReady`, `SetCameraState`, `FindCameraStateData`, `SetupDynamicTriShape`, `SetupDataLightingShader`, the constructors of `SceneRenderState` and `BSShaderAccumulator`, and five more |
| `R38/texture-files`, both games | It wrote two files by one name, and the second never appeared. Each has its own name now |
| `R38/settler-answers`, `R38/answers-reference` on 1.11.240 | The probes were wrong about four answers there. Corrected, they passed on VR, and haven't run on 1.11.240 since |
| `Actor::PollItemEquip`, `BipedAnim::LoadAndAttachAddOn` | The engine calls both for the probe's settler, and no call did anything: another weapon, or an actor without 3D yet |
| `TESWorldSpace::FindClosestPerch` | `R38/refs-cells` ran in an interior: run it outdoors |
| `TESObjectREFR::RemoveQuestAlias` | The probe's static never was in the alias's list |
| `Workshop::RecipeBuildCount::Count` | The player needs at least four caps |
| `TESPackage::QualifyAsCurrentPackage`, `MagicUtilities::UsesResourceWhileCharging`, `TESObjectCELL::GetDetachTime`, `GetLowestProcessMiddleLow`, `CombatInventory::AddCompositeItem` | Only one of the two answers came: a settler with two packages, a spell that uses magicka while it charges, a cell that was left, an actor in it, a weapon refused |
| `DrawWorld::AddVisibleDecal`, `RenderDeferredDecals`, `BSLight::CreateConeGeometry`, `BSShaderManager::SetLoadedRange`, `BSGeometry::AttachProperty` and `QShaderProperty`, `BSLightingShaderProperty::ApplyMaterial`, `BSLightingShaderMaterialBase::LoadTextureSet`, `BSShaderAccumulator::ClearRenderPasses` and `MakeSortedGroupBatch`, `VirtualMachine::AttemptStackThaw`; on VR `Renderer::GetOcclusionQueryResults` too | The engine didn't call them, or no call had anything to do: a fight with decals, a spotlight, a walk through a worldspace |
| `TESRace::GetMovementTypeDataForMovementType` | No race of the test install has speeds of its own, so only the answer without them was judged |

## Bindings that nobody read blind

246 lines carry `// VR: verified`, after two sets of [blind readings](method.md#blind-readings) on 2026-12-28: about 300 functions, of which
14 had a wrong description and 53 an incomplete one. The other 4,556 `tested` lines work, but one in twenty may have a wrong word in its
comment. These come first:

- The 14 that were wrong, since their new words are only their author's: the ledger's rows whose `reading` is `wrong`.
- Five that agree but for one part nobody checked: `BGSOpenCloseForm::SetOpenState` (does its third argument skip the animation?),
  `GridCellArray::Get` (which index is x?), `MagicCaster::Cast` (its two bools), `Actor::UnequipObject` (another slot, with a stack named) and
  `BSAudioManager::GetSoundHandleByFile` (the engine's fifth argument, which isn't declared).
- What a mod is likely to call.

## The renderer

- A study of how a frame is drawn on VR, 1.10.163 and 1.11.240 is drafted: a page of its own, and about 80 bindings to add as `checked`.
- What share of VR's draw calls its [second thread](engine/rendering.md) makes isn't measured. It finished 65 jobs a frame outdoors and used 22 % of a core,
  against 57 % for the main thread. A count of the draw calls by thread would say.
- `BSDFCompositeShader` and seven more classes derived from `BSShader` lack `GetMember`. Their own members lie 0x78 further on from 1.10.984 on, so
  a mod reads the wrong place there.

## Probes that fail or skip

The outcomes in `results/`. Anything else that fails is new.

### Failures

| Probe | Game | Why |
| --- | --- | --- |
| `Sweep/actors-update-vrui` | VR | `XDI.dll` hooks `UpdateVRUI` first. Passes only without that mod |
| `R31/cell-by-name` | VR | It fails late in a session as it should: [a mod](running-games.md#mods-that-change-what-a-probe-sees) leaves freed cells in the map |
| `D/physics-world` | Both | Old outcome. The probe waits for the engine to call a function that it doesn't call in a normal session |
| `D/ext-cell`, `D/target-reset` | 1.11.240 | The same |
| `R39/render-effects`; `R38/settler-answers`, `R38/answers-reference`; `R38/texture-files` | VR; 1.11.240; both | The probe was wrong and is corrected, but hasn't run since ([what is left](#what-the-probes-of-r38-and-r39-left)) |

The first fails in every full run on VR. The three `D/` probes [run by name](probes.md#probes-that-run-by-name), so a full run leaves them out, and
their outcomes are of 2026-12-23. They need another scene or another way to look; the bindings aren't known to be wrong.

These depend on what ran before them, and pass when they are run again alone:

| Probe | What disturbs it |
| --- | --- |
| `R13/ui-pa-pipboy`, `R35b/start-exit-power-armor` | Each other, on 1.11.240: whichever comes second in a session can't take the player out of the armor ("the game took no input for the player"), in both orders. `R34/start-vats` after either finds the controls switched off. The plan `full` runs both, so the second always fails there. On VR both pass in one session. Not known: what leaves the controls off |
| `R26/world-level-up` | A hurt player: some of the lost health is back when it compares |
| `R34/start-vats`, `R34/start-wait`, `R34/start-auto-move`, `S5/controller-contacts` | Not known. Each failed in one or two of the full runs of 2026-12-28 |
| `R26/items-gun`, `S4/restore-and-toggle` | Another probe that used the weapon |
| `S3/equip-sound-sites` | `R16a` first |
| `S25/substeps`, `R24/watch-calls` | Failed once each: the length of a frame, one sound without a place |
| `R23/calls-yield` | Failed once, on 1.11.240: the game loaded something in the middle of its fight, most likely because the player died, and the settler was gone |
| `audit/settler`, `audit/actor-answers` | Enemies nearby: the settler goes back to the fight |

### Skips

| Why | Probes | To settle it |
| --- | --- | --- |
| A mod replaces the game's memory manager | `R28/havok-heap`, `R13/render-clean-pools`, `R14/misc-mem-scrap-heap`, `R16a/load-mem-layout`, `D/scrap-heap`; `R28/havok-memory-system`, `R14/misc-mem-heap-pages` (VR); `R16a/types-alloc-tour` (1.11.240) | The plan `types`, with [that patch off](running-games.md#mods-that-change-what-a-probe-sees). All but `R16a/types-alloc-tour` and VR's two of `R28` passed that way on 2026-12-27; a full run after it puts the skip in their place |
| A mod changes what it judges | `physics/sites`, `physics/step-each-frame` (1.11.240) | A session without High FPS Physics Fix |
| Not in this version of the game | `R14/files-qempty-string`, `R14/files-res-id-converters` (VR); `R14/misc-ui-sfx-pause`, `R15/mods-force-activate`, `R34/input-gate` (1.11.240) | Nothing to do |
| Not on VR | `R21/ui-camera-states`, `R21/ui-hud-widget`, `R32/layouts-hud`, `R34/block-auto-move` | Nothing to do |
| The scene has nothing to judge | `R22/render-tiled-lights` (lamps), `R17b/sinks-workshop-pickref` (a listener for the event), `R17a/events-bink` (a video), `R24/menus-container` (an item to show), `R13/hooks-equip-spell` (a one-handed item to come back) | Run it in such a scene |
| The engine didn't get there | `D/menu-code-object`, `D/physics-system`, `R15a/ngvr-contains-character` (1.11.240) | Another way to cause the call |
| Needs a new session, or two | `R14/save-vm-linker`, `R14/save-form-record-load`, `R13/nav-cells-kill-statics` | [Its rules](probes.md#probes-that-run-by-name) |
| Its hook has to be written while the game loads | `R16a/papyrus-gc-save` (1.11.240) | Name it in `aLoadTimeProbes` |

## Pending rows

Eight rows are `pending`: seven types and a hook site. Each has a note that says what is missing.

| What is missing | Rows | How one could go on |
| --- | --- | --- |
| **Events nothing sends** (`BSSysMonFrameCaptured`, `ChargenCharacterUpdateEvent`, `VRDeviceConnectionChanged`, `VRModelSkinSettingsChanged`, `VROverlayChanged`) | 5 types | Their size can't be known from the exes: no code makes one, and a sink reads a bool at most |
| **Something that uses it** | `BGSDialogueBranch::Flag`, `BSJobs::BSJobFunction` | No code that tests the flag's bits, and none that makes a job function, was found |
| **What the mod meant** | Fusion Tools' contour key | Its IDs lead to a function that has nothing to do with contours: ask its author |

The classes of the Bethesda.net library, 156 rows, are [left out on purpose](decisions.md#left-out-on-purpose).
`CalcContainerWeight` and `BSSteamSystemUtility::BSDAUUpdateThread` stay out for good. The first is made on the stack only and the second
inside a static object, so no trace of allocations can prove their size. Their rows are `wont-port` and say what is known.

To list one slice's:

```sh
python -c "
import json
for line in open('tools/LibxseSync/ledger.jsonl', encoding='utf-8'):
    row = json.loads(line)
    if row['status'] == 'pending' and row['slice'] == 'S17':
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
| Why does a session of probes end in the main menu some seconds after `R35b`'s throw, bash and point of view? | On 2026-12-28 five sessions lost the world, with no crash: four on 1.11.240, one on VR, which has no probe of the bash. Three on 1.11.240 and the one on VR lost it during `R7` to `R9` or 5 seconds after, 4 to 57 seconds after `R35b`'s last probe. The other lost it in a fight of `R32`, before `R35b`. Most likely the player dies, but nobody saw it. `R4` and `R7` before `R35b` didn't do it, nor did the throw, the bash and the point of view alone, and one session went through all of them. Until it is known, go on in a new session with `run plan=full after=<the last probe before the loss>` |
| Why does a game crash now and then on `coc qasmoke` from Sanctuary? | Once on 1.11.240 on 2026-12-27, right after `R34/start-workshop`, and once on VR on 2026-12-28, both in a job of the engine's story manager: `TESQuest::FindLocForAlias` (`VR 0x5C7248`) read the location of an alias that has none (`GetAliasedLoc` gave null). It looks like the engine's own race with a change of location. The same steps didn't crash in the other sessions |
| What was the bad sound descriptor that crashed `R24/own-sound-cache` once on 1.11.240? | On 2026-12-27, in a full run: the first descriptor the probe had taken from the map of editor IDs had no vtable any more. A freed form in that map would explain it, but the crash log doesn't name the entry, and the next full run found no such one. The probe takes its descriptors from the data handler now, writes each to the log before the call, and notes the map's entries that read as a descriptor and aren't one |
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

A change that would break a mod's code or change what it means waits for the [owner](glossary.md)'s yes:

| Change on VR | Why | What breaks |
| --- | --- | --- |
| `ImageSpaceEffect::Render` gets a third argument, the `BSShaderUtil::SceneRenderState*` | The game passes one: `R35a/watch-effect-render` saw it with 23 effects | Every override and direct call |
| `BSShaderAccumulator::RenderGroup`'s `void* a_state` becomes a `SceneRenderState*` | That is what the code takes | Callers with a `void*` |
| The state of `BSShader`'s VR virtuals 02 and 03 becomes a `GroupBatchState*` | The same | Overrides |

## Other things owed

- **216 VR addresses that [NeighbourCheck](../tools/NeighbourCheck/README.md) can't decide.** For 180 of them only VR has the function; the other 36 have
  nothing that refers to them on both games. Reading the code around them is what is left.
- **A second batch for the VR Address Library's database:** the VR addresses proven since release 1.15.0
  ([giving back](sources.md#giving-back)). They are the rows of the ledger with a VR address and no row in the release's CSV. ID 374413 is wrong
  in the release: it has to be `0x20CEF40`.
- **FO4-CommonLib's version.** Its work is on `Libxse-commonlib-sync`, still 2.0.0, with more than 100 breaking changes in it. A
  merge into the main branch needs a new major version and a changelog that a mod's author can follow.
- **Scripts worth having in [tools/](../tools/):** launch a game and wait until the bench's tool answers; follow a run and list what
  didn't pass; compare the saves before and after a session; set, hash and restore a mod's setting; a lock for several people on one
  test install; find a circle in the allocator's free list from outside the game; and a check of the type IDs in `RTTI_IDs.h` and
  `VTABLE_IDs.h` against the exes, with the generator of their probes.
