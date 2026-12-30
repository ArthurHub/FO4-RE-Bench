# Open work

What isn't done, and where to begin with each. Counts are of 2026-12-29; the ledger and [results/](../results/README.md) have
today's.

| Work | Needs |
| --- | --- |
| [Run what the first runs of 1.10.163 and 1.10.984 left](#what-the-first-runs-of-the-older-flat-versions-left) | Both test installs |
| [See what rounds 31 and 32 didn't meet](#what-the-runs-of-rounds-31-and-32-left) | A game, in scenes nobody made yet |
| [See what rounds 33 and 34 left](#what-the-run-of-rounds-33-and-34-left) | A game, mostly for new probes |
| [Move the game actions to the framework](game-actions-design.md#steps) | The framework, then one mod |
| [Prove what is still only `checked`](#bindings-that-are-still-checked) | A game |
| [Read more bindings blind](#bindings-that-nobody-read-blind) | Only the exes, and two readers |
| [Finish the renderer's study](#the-renderer) | The exes, then a VR game |
| [Settle the probes that fail or skip](#probes-that-fail-or-skip) | A game, some with a mod's setting changed |
| [Take a group of pending rows](#pending-rows) | Only the exes |
| [Answer an open question](#open-questions) | Mostly only the exes |
| [Judge with a person](#what-needs-a-person) | Someone in the headset or in MO2 |
| [Better physics, better graphics](IDEAS.md) | A project of its own |

## What the first runs of the older flat versions left

1.10.163 and 1.10.984 had their first whole tests on 2026-12-29, about 1,600 probes each. Neither found a wrong ID or a wrong layout, so the
static checks had left none that the probes can see. What failed were the probes: about ten on 1.10.163 and fourteen on 1.10.984
assumed another version, a mod or a scene. Look for these first when a probe that is right on one version fails on another:

- A member read at a fixed offset, or at 1.11.x's on 1.10.984. `GameVM`'s last members moved in 1.11, not in 1.10.984.
- `REL::Module::IsAE()` where the change came with 1.10.984, as for a function that both newer versions inline; or `IsNG()` taken for "not VR".
- A skip that says "not on this version" or "isn't known": it hides that nobody looked. The ID or the offset was in the exe each time.
- A state that the engine leaves behind in a long session: an empty place in a list, a count nobody lowers, an actor in a fight.
- A sound looked up by its editor name, which only a mod keeps, and a settler taken for a human: he can be a ghoul.

| Owed | Where | Why |
| --- | --- | --- |
| `R24/watch-calls` and `R31/watch-functions` once more | 1.10.163 | Their last run there still took a call on a blank object for a right one; since then it counts as neither ([watches](probes.md#watches)). On the other versions no judged call was on one |
| `R14/save-form-record-load`, `R26/world-level-up`, `R32/actor-functions`, `R32/combat-inventory`, `R32/layouts-systems`, `R33c/read-layouts`, `R37/light-list-calls`, `R38/quests-aliases`, `R40/globals-tables`, `R46/own-limbs` | 1.10.163 | Their judges changed on 2026-12-29 and have run on the other three versions since |
| `R32/actor-functions` in Diamond City (`setup/diamond-city`) | 1.10.984, 1.11.240 | Its judge of `Actor::GetHeight` changed on 2026-12-30 and ran on 1.11.240 and VR. That of `TESObjectREFR::HasQuestObject` changed after, and ran only on VR: the old one never saw a quest's item. Load a save whose player carries one |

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

1,173 lines of FO4-CommonLib's headers carry `// VR: checked` (`grep -rho "// VR: checked" CommonLibF4/include | wc -l`): read in the exe, and nobody has seen on VR what they do. Most of them
were `tested` until 2026-12-28, when [the rule for `tested`](method.md#kinds-of-proof) became stricter. Most of those run in the game already, and
need a probe that looks at what they do. The ones a mod is likely to call come first.

| What the ledger's `proof` says | Rows | What earns `tested` |
| --- | --- | --- |
| `watched`: a hook saw the game call it as declared | 327 | A probe that looks at what the function changes or answers |
| `ran`: a probe called it and looked at nothing | 71 | A check, often in the probe that calls it already |
| `result`: its answer is plausible | 29 | A comparison with something the function didn't make; `gap` says what is missing |
| `site` without a `place` | 76 | NeighbourCheck on the function, reading the code, a mod's live write, or a hook there that does its work |
| Nothing: about 290 lines whose test nobody wrote down | None for 221 of the lines | A row, and the probe to name in it. Many are called by passing probes: `hknpWorld`, `bhkNPCollisionObject`, the hook IDs of `BGSSaveLoad.h`. FO4-CommonLib's commit `ed07617a` is the list |

The other rows with that marker are 1,301 layouts (112 of them only read in the exes), 544 types and 103 vtables, which have no line to mark in a header, and functions the engine
didn't call in a session of probes. This lists the rows of one kind:

```sh
grep '"marker":"checked"' tools/LibxseSync/ledger.jsonl | grep '"kind":"watched"'
```

Among them are the VR draw functions of `R35a/watch-states`, each called as declared. `VATS::SetMode` too: `R21/ui-vats` gives it the mode it has already. A probe that enters the
playback (`kPlayback` on flat, `kPlaybackVR` on VR) and leaves it again would show what it does.

The probes of `R38` and `R39` took up 287 of the rows that lost `tested`, `R41`'s 145 rows more, `R42`'s 121, `R43`'s 90, `R44`'s 48, and `R46`'s 61. What [the first](#what-the-probes-of-r38-and-r39-left), [the second](#what-the-probes-of-r41-left), [the third](#what-the-probes-of-r42-left), [the fourth](#what-the-probes-of-r43-left),
[the fifth](#what-the-probes-of-r44-and-r45-left) and [the last](#what-the-probes-of-r46-left) left has lists of its own.
The rest is ranked: first what the owner's mods use, then what other mods hard-code, then what changes something in the game.

351 functions have the reason in their row's note, after `Stays checked:`. What each kind needs:

| Why it stays `checked` | Functions | What it needs |
| --- | --- | --- |
| Not looked at | 180 | Somebody to look |
| Needs a scene | 91 | A fight with known sides, a real menu read through its movie, a ragdoll, a hand that aims or grabs: a set-up step, then a probe |
| Nothing independent to compare with | 21 | A second place to read the answer, or a watch: for sounds on the audio manager's calls |
| Another thread is in the way | 18 | A watch that looks before and after the call on that thread, or the script machine held still |
| Could be done and isn't | 13 | The probe |
| Runs only at the start | 12 | A watch put in at plugin load |
| Runs each frame on whole objects | 9 | One effect picked from its code |
| Changes what isn't the bench's | 4 | A session that is thrown away, and the way back |
| Read in part | 2 | Reading to the end |
| Does nothing on VR | 1 | 1.11.240, where the effect is; the marker is VR's |

A row's note says what was tried. Look first whether a newer probe already shows what the function does: then only the marker is late
([closing a round](method.md#closing-a-round)).

## What the probes of R38 and R39 left

All of them pass on both games since 2026-12-28. These bindings are left; none is known to be wrong:

| What | Why it is open |
| --- | --- |
| `Actor::PollItemEquip`, `BipedAnim::LoadAndAttachAddOn` | The engine calls both for the probe's settler, and no call did anything: another weapon, or an actor without 3D yet |
| `TESWorldSpace::FindClosestPerch` | No perch was near in Sanctuary or in Diamond City: run `R38/refs-cells` at a place with birds |
| `TESObjectREFR::RemoveQuestAlias` | The probe's static never was in the alias's list |
| `Workshop::RecipeBuildCount::Count` | The player needs at least four caps |
| `TESPackage::QualifyAsCurrentPackage`, `MagicUtilities::UsesResourceWhileCharging`, `CombatInventory::AddCompositeItem` | Only one of the two answers came: a settler with two packages, a spell that uses magicka while it charges, a weapon refused |
| `BSLight::CreateConeGeometry`, `BSGeometry::QShaderProperty`, `BSLightingShaderProperty::ApplyMaterial`, `BSLightingShaderMaterialBase::LoadTextureSet`, `VirtualMachine::AttemptStackThaw`; on VR `Renderer::GetOcclusionQueryResults` too | The engine didn't call them, or no call had anything to do: a spotlight, a change of an object's material |
| `TESRace::GetMovementTypeDataForMovementType` | No race of the test install has speeds of its own, so only the answer without them was judged |

## What the probes of R37 and R40 left

They ran on both games on 2026-12-28 and pass. What no session showed:

| What | The scene it needs |
| --- | --- |
| `DrawWorld::GetWorldLightDirForDecal` | A light with a shadow beside a decal with parallax: `R37/light-list-calls`. `setup/scene-gore` in the test cell on 1.11.240 brought no call |
| `BSShader::GetMember` of the distant trees', the particles', the blood's and the face's shader | Blood on the screen, the face editor, particles and far trees in the picture on 1.11.240: `R37/shader-techniques`. Rain, a fight and Sanctuary didn't bring them |
| `HookSites::MotionVectorsJobStart`, `AmbientOcclusionJobStart`, `AmbientLightsJobStart` | VR with these stages on: `R37/stage-jobs`. `bSAOEnable` set in the running game changed nothing |
| `SubmitEye` for eye 1 | Nothing: the game has it inlined |
| `SetLensFlareRenderFunc` and `GetLensFlareRenderFunc` on VR | Nothing: VR never calls the callback, so they stay `checked` |
| `Actor::Request360LOS` | A pair of actors whose check is new: `R40/people-pair` has only the answer no |
| `AIProcess::IsDefaultSubGraphLoaded` | An actor with a default set of animations: the settler has none |
| `Inventory3DManager::LoadInventoryItem` | An item chosen in the Pip-Boy by hand, then `R40/engine-effects`. `Display` was seen on VR only |
| `FavoritesManager::ClearCurrentAmmoCount` | A favorited gun in the hands: `R40/world-calls` |
| `MagicItem::LoadEffectItemList`, `MuzzleFlash::AttachLight` and `UpdateLight` on 1.11.240 | Nothing: no code calls them there |
| `GetArchivesLock` | It is taken and given back; that it keeps another thread out isn't shown |

Two questions for the [owner](glossary.md): what to call `Renderer::unk05`, whose readers and writers are known and whose meaning isn't, and whether
`BaseExtraList::RemoveAll` should be public. It is private, so the probe calls it by its ID.

## What the probes of R41 left

They ran on both games on 2026-12-28 and pass. The seven `...-effects` probes judge what the engine called since the game started, so one of these needs only its
scene and then the probe that has it. In `results/` each has the session that judged the most; the ledger counts all of that day's. God mode has to be off:
with it no value falls, and `ModifyActorValue` has nothing to judge. None of these is known to be wrong:

| What | The scene it needs |
| --- | --- |
| `Actor::CreateDismemberedLimbs` | An actor with limbs gone who gets his 3D anew: `setup/scene-gore`, away from the cell and back |
| `PlayerCamera::Revert` on VR | A load while the camera's switches aren't those of the start |
| `ProcessLists::NullOutActorInCrimeList` | A thief or a witness of a crime who is deleted while the crime is in the list. `S12/attack-alarm` and `setup/scene-crime` keep theirs |
| `Projectile::MoveForTime` | A shot that moves by itself, such as a missile. A thrown grenade never called it |
| `Explosion::CreateLight` on 1.11.240 | An explosion with a light: VR's fight had one, the mine `R35b/start-throw` threw until 2026-12-29 has none. It throws a grenade now: look again |
| `BGSDestructibleObjectForm::DamageObject`, `TESObjectREFR::DamageObject` on 1.11.240 | Something that breaks beside a grenade. VR showed both after `R35b/start-throw` |
| `BGSGrassManager::AddCellGrass`, `TESWorldSpace::AttachMultiBoundNodes` | Called often and nothing changed: a cell whose grass isn't there yet, a worldspace whose multibounds hang on nothing |
| `TES::DetachGridCells`, `GridCellArray::PerformQueuedCellAttachDetach` | A walk or a fast travel far enough that the grid's cells are swapped. `coc`, `cow` and a load do it another way |
| `TESObjectCELL::LoadAndAttachVisibilityData` and `UpdateAllRefsLoaded` on 1.11.240 | A cell with precombined visibility that the walk loads. VR showed both |
| `hknpEaseConstraintsAction::LoosenConstraints` | A ragdoll loosened while its limits are still on their way back |
| `TESObjectREFR::InitAnimation` | A reference without an animation graph that gets one inside the call. 7,000 calls had it before or not at all |
| `MagicCaster::ReleaseCast` | A spell held and let go. A Stimpak casts at once |
| `VATS::SetMode` on 1.11.240 | The playback of a queued shot |
| `CombatGroup::CheckSplitGroupForTarget`, and the answer no of `FindTargetNearLocation`, on 1.11.240 | A group that loses one of two targets out of sight. VR's fight showed both |
| `ActorValueInfo::ctor` on 1.11.240 | It runs before the bench's hooks are in |
| `Interface3D::Renderer::UpdateLights` on VR, `SetSettleOnTransitionToSim` | The first wasn't called; the second only repeated what was set |

`R41/combat-effects` failed once, on 1.11.240: of 25 calls of `CombatController::ctor` 8 left a controller with another actor or group than it was given, after a
session with several fights and a load. The code stores both arguments as they are (NG 2216378), and six sessions since, on both games, had no such call. The probe now says which of the two it was.

The game locks 34 places where FO4-CommonLib had bytes without a name. 16 are declared now. The other 18 were seen on one game only, and nobody has read them (hex
offsets): `BSCompanionConnection` (18, 28),
`BSPathingLOSGridMap` (78), `BSStaticTriShapeDB::CsgStream` (10 on VR, 18 on flat) and `Manager` (30), `DynamicIdleDataSingletonHelper` (48),
`GameScript::MenuEventHandler` (60, 80), `PathingCallbackMgr` (C), `QuestCallbackMgr` (1C, 90), `IOManager` (1258), `NiParticleSystem` (1B0), `PowerArmor::EventHandler` (18),
`ZeroOverheadHeap` (2C), `hclBSWorld` (A0), `hkReferencedObjectLock` (28).

The resource databases without a binding have sizes of their own too. By the code: materials 8,192 requests and 32 release queues, face textures 512 and 32.
By the decompilation only: `BShkbHkxDB` 1,024, `StaticTriShape` 16,384, combined cells 4,096 and 2, TRI 512, lip files 64, `.bto` 512, `.btt` 1,024, `.btr` 512,
terrain visibility 64, Scaleform 2, `BSVis` 64.

## What the probes of R42 left

They ran on both games on 2026-12-28 and 29 and pass. The eight `...-effects` probes judge what the engine called since the game started, as `R41`'s do, and in
`results/` each has the session that judged the most. None of these is known to be wrong:

| What | The scene it needs |
| --- | --- |
| `Renderer::DrawHiddenAreaMesh` | VR with a headset whose driver gives a hidden area mesh, and `bUseHiddenAreaMesh` on: the test install's virtual headset gives none, so no call drew |
| `Actor::UpdateLowMovement` | People without 3D who walk: a fast travel, or a wait. 100,000 calls on VR had nothing to judge |
| `TESObjectREFR::SetSequencePosition` | A sequence that is set to another time. All calls repeated the time it had |
| `BSFaceGenNiNode::UpdateAllChildrenMorphData` | A face whose morphs are marked as changed when it is called. The looks menu on 1.11.240 didn't mark one |
| `BSShaderData::SetupEffectShaderProperty` | A property that isn't set up like its material file yet |
| `Actor::GetAttackArray`, `EyeTrackingService::TrackTargetFor` on VR | A melee fight and a talk. 1.11.240 showed both |
| `BGSCharacterTint::Entries::SetEntryData` on VR | 1.11.240 showed it in the looks menu, which [crashes VR](running-games.md#when-something-goes-wrong) when the console opens it. A probe could call it on entries of its own |
| `Precipitation::CreatePrecip`, `BGSRefAliasInstanceData::LoadGame` on 1.11.240 | It rained and a save was loaded, and neither was called. VR showed both |
| `BSD3DResourceCreator::CreateSRVRequested` on 1.11.240 | Nothing: no code calls it there |

## What the probes of R43 left

They call the engine's functions on objects of the bench's own, on both games on 2026-12-29, and pass. `own-interface` puts
the favorites' kinds back: without that it fails the second time in a session. Two
bindings are left, and neither is known to be wrong:

| What | What it needs |
| --- | --- |
| `TESDataHandler::AddCompiledFile` on VR | A session without FalloutVRESL, which has its own code in the function. 1.11.240 showed it |
| `PipboyMenu::GetCurrentPage` on VR | Another function that reads the page: VR's `RefreshCursor` hides the cursor without looking at it. 1.11.240 showed it |

Judged on VR alone, because 1.11.240 has no address for them: `ControlMap::MapToUserEvent`, `HUDQuickContainerDataModel::ShouldOpenForRef` and VR's
form of `BSDFTiledLighting::AddLight`.

## What the probes of R44 and R45 left

They call the engine's functions on stand-ins and things of the bench's own, on both games on 2026-12-29, and pass: `R44` proves all of its 48 functions, `R45`
that objects of 44 kinds go back to the heap they came from and that a script stack pops its frames, also with Buffout 4's and Addictol's memory managers. Not judged:

| What | What it needs |
| --- | --- |
| `BipedAnim::RemoveAllParts` | An own actor whose biped a probe holds the last reference to: do the parts come off the 3D? |
| `BSFaceGenUtils::FaceGenData`'s `dtor` | Data with a hair texture: the count of its entry in the texture database before and after |
| `BGSAIWorldLocationRefRadius`: its heap | One made by its constructor, for a reference of the bench's own |
| The alignment flag of `NiAlphaProperty`, `BSCullingProcess`, `BSLight` and `BSDFDecal` | Nothing in the game's heaps shows it. It matters for a block that is in none of them, or with a replaced memory manager |

## What the probes of R46 left

They call the workshop, the HUD, the menus' checks, navmeshes, scenes and a settler's limbs on things of the bench's own, on both games on 2026-12-29, and show 61
bindings and the engine's scrap set. All seven pass on both.

| What | What it needs |
| --- | --- |
| `PauseMenu::CheckIfSaveLoadPossible` in survival, on 1.11.240 | A session without the mod that takes [that check](running-games.md#mods-that-change-what-a-probe-sees) out. VR showed it |
| `BSTScrapSet`'s constructor and destructor | The probe makes and destroys sets, and notes neither |

## Bindings that nobody read blind

246 lines carry `// VR: verified`, after two sets of [blind readings](method.md#blind-readings) on 2026-12-28: about 300 functions, of which
14 had a wrong description and 53 an incomplete one. The other 4,730 `tested` lines work, but one in twenty may have a wrong word in its
comment. These come first:

- The 14 that were wrong, since their new words are only their author's: the ledger's rows whose `reading` is `wrong`.
- Five that agree but for one part nobody checked: `BGSOpenCloseForm::SetOpenState` (does its third argument skip the animation?),
  `GridCellArray::Get` (which index is x?), `MagicCaster::Cast` (its two bools), `Actor::UnequipObject` (another slot, with a stack named) and
  `BSAudioManager::GetSoundHandleByFile` (the engine's fifth argument, which isn't declared).
- What a mod is likely to call.

## The renderer

- Not known of the [frame](engine/frame.md): how VR's vertex shaders put an instance into its half of the target, and what throws the light lists away
  when precombines have previs.

## Probes that fail or skip

The outcomes in `results/`. Anything else that fails is new.

### Failures

| Probe | Game | Why |
| --- | --- | --- |
| `Sweep/actors-update-vrui` | VR | `XDI.dll` hooks `UpdateVRUI` first. Passes only without that mod |
| `R31/cell-by-name` | VR | It fails late in a session as it should: [a mod](running-games.md#mods-that-change-what-a-probe-sees) leaves freed cells in the map |
| `D/physics-world` | Both | Old outcome. The probe waits for the engine to call a function that it doesn't call in a normal session |
| `D/ext-cell`, `D/target-reset` | 1.11.240; the second on 1.10.163 and 1.10.984 too | The same |
| `R40/script-machine` | VR | [A mod](running-games.md#mods-that-change-what-a-probe-sees) replaces the clean-ups it judges. Passes with that part of the mod off, as on 2026-12-28 |

The first fails in every full run on VR. The three `D/` probes [run by name](probes.md#probes-that-run-by-name), so a full run leaves them out, and
their outcomes are of 2026-12-23. They need another scene or another way to look; the bindings aren't known to be wrong.

These depend on what ran before them, and pass when they are run again alone:

| Probe | What disturbs it |
| --- | --- |
| `R13/ui-pa-pipboy`, `R35b/start-exit-power-armor` | Each other, on every flat version: whichever comes second in a session can't take the player out of the armor ("the game took no input for the player"), in both orders. `R34/start-vats` after either finds the controls switched off. The plan `full` runs both, so the second always fails there. On VR both pass in one session. Not known: what leaves the controls off |
| `R34/start-vats`, `R34/start-wait`, `R34/start-auto-move`, `S5/controller-contacts` | Not known. Each failed in one or two of the full runs of 2026-12-28 |
| `R22/render-watch` | `R43` in the same session, before or after: its hooks go in at load, and it takes the bench's half-made objects for the game's. Failed so on 1.11.240 on 2026-12-29; `results/` keeps its last outcome without them |
| `S12/furniture`, `small/exit-furniture`, `R34/block-move`, `R34/start-wait` | Radroaches that come after a kill in `qasmoke` and stay: with an enemy near the player can't sit or wait, and they push him. Failed so in both full runs on 1.10.984. The first also fails right after `R35b/start-exit-power-armor` |
| `R26/items-gun`, `S4/restore-and-toggle` | Another probe that used the weapon |
| `S3/equip-sound-sites` | `R16a` first |
| `S25/substeps`, `R24/watch-calls` | Failed once each: the length of a frame, one sound without a place |
| `R40/engine-effects` | Failed once, on 1.10.163: after one of 202 calls of `ActorEquipManager::Unequip` the thing was still worn. Not known; the probe counts by form, so an unequip of another stack of it would look like that |
| `R23/calls-yield` | Failed once, on 1.11.240: the game loaded something in the middle of its fight, most likely because the player died, and the settler was gone |
| `audit/settler`, `audit/actor-answers` | Enemies nearby: the settler goes back to the fight |

### Skips

| Why | Probes | To settle it |
| --- | --- | --- |
| A mod replaces the game's memory manager | `R28/havok-heap`, `R13/render-clean-pools`, `R14/misc-mem-scrap-heap`, `R16a/load-mem-layout`, `D/scrap-heap`; `R28/havok-memory-system`, `R14/misc-mem-heap-pages` (VR); `R16a/types-alloc-tour` (1.11.240) | The plan `types`, with [that patch off](running-games.md#mods-that-change-what-a-probe-sees). All but `R16a/types-alloc-tour` and VR's two of `R28` passed that way on 2026-12-27; a full run after it puts the skip in their place |
| A mod changes what it judges | `physics/sites`, `physics/step-each-frame` (flat). Both passed on 1.10.163 and 1.10.984 with two of its settings off | A session without High FPS Physics Fix |
| Not in this version of the game | `R14/files-qempty-string` (VR, 1.10.163), `R14/files-res-id-converters` (all but 1.11.240); `R14/misc-ui-sfx-pause`, `R15/mods-force-activate`, `R34/input-gate` (1.10.984, 1.11.240) | Nothing to do |
| Not on VR | `R21/ui-camera-states`, `R21/ui-hud-widget`, `R32/layouts-hud`, `R34/block-auto-move` | Nothing to do |
| The scene has nothing to judge | `R22/render-tiled-lights` (lamps), `R17b/sinks-workshop-pickref` (a listener for the event), `R17a/events-bink` (a video), `R24/menus-container` (an item to show), `R13/hooks-equip-spell` (a one-handed item to come back) | Run it in such a scene |
| The engine didn't get there | `D/menu-code-object`, `D/physics-system`, `R15a/ngvr-contains-character` (1.10.984, 1.11.240) | Another way to cause the call |
| Needs a new session, or two | `R14/save-vm-linker`, `R13/nav-cells-kill-statics` | [Its rules](probes.md#probes-that-run-by-name). The last recorded nothing at the quit on 1.10.163, with Buffout 4's `SafeExit` off too |
| Its hook has to be written while the game loads | `R16a/papyrus-gc-save` (1.10.984, 1.11.240) | Name it in `aLoadTimeProbes` |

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
| Why does a game crash now and then on `coc qasmoke` from Sanctuary? | Once on 1.11.240 on 2026-12-27, right after `R34/start-workshop`, and once on VR on 2026-12-28, both in a job of the engine's story manager: `TESQuest::FindLocForAlias` (`VR 0x5C7248`) read the location of an alias that has none (`GetAliasedLoc` gave null). It looks like the engine's own race with a change of location. The same steps didn't crash in the other sessions |
| What had freed the texture that crashed 1.10.984 once? | On 2026-12-29, at the first change of cell to Sanctuary in a whole `full` run: `BSGraphics::SetDirtyStates` (`NG 2277017`) handed Direct3D a pixel shader texture that was gone, for a bloatfly's mesh. The code is the same as 1.11.240's, and the engine alone made the call; the bench only watched it. A second whole run passed that point without it. It could be a texture that a probe let go of while the renderer still had it, but no probe is known to |
| What was the bad sound descriptor that crashed `R24/own-sound-cache` once on 1.11.240? | On 2026-12-27, in a full run: the first descriptor the probe had taken from the map of editor IDs had no vtable any more. A freed form in that map would explain it, but the crash log doesn't name the entry, and the next full run found no such one. The probe takes its descriptors from the data handler now, writes each to the log before the call, and notes the map's entries that read as a descriptor and aren't one |
| Why did sessions end in the main menu some seconds after `R35b`'s throw, on 1.11.240 and VR on 2026-12-28? | Probably the player died of his own mine. `R35b` threw fragmentation mines for grenades until 2026-12-29, and on 1.10.163 one went off beside him later, by the bench's log. With grenades `R35b`'s throws and `workshop-items` ran at least twice on each of the three on 2026-12-29 without a death. It stays probable: nobody saw a mine go off on the other two, and a whole `full` run there would tell more |
| What size has a class on 1.10.163 where only 1.10.984 has a sized delete? | `R15/types-alloc-trace` and `R16a/types-alloc-tour` saw 28 of the pending classes there on 2026-12-29 with the size they are declared with, and `CachedRaycastData` and `QueuedReference` only in blocks of other sizes. The others weren't allocated in those sessions |

These answers aren't verified; each is a place to begin.

## What needs a person

| What | Why |
| --- | --- |
| `R13/load-full-reset` on VR | Its crash comes from `po3_SpellPerkItemDistributorF4.dll`, and switching that mod off needs a hand in MO2 |
| A session with ROCK, a physics mod for VR | Whether its hooks and the bindings of the same places get along, and the prototype's solver beside its steps. Its profile has to be chosen in MO2 |
| Every change of how the game looks or feels | A probe measures; it doesn't judge |
| [The physics prototype](physics-prototype.md) in the headset, by [its checklist](physics-headset-checklist.md), at a steady 90 frames a second. Put off on 2026-12-30: in Sanctuary the game made 85, with frames of 55 ms | The numbers are in; whether hands and piles feel better isn't. Stairs, elevators, grenades and a real sign that breaks were not measured at all |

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
- **`VATSCommand` leaks in two cases.** A command that holds itself (its hit's data points back at it) is never freed when a mod lets the last other reference go:
  the game's release takes that self reference back ([heaps](engine/memory-and-threads.md#heaps)), FO4-CommonLib's `DecRef` doesn't. It can't yet, because
  `BSTSmartPointer::TryDetach` releases first and sets its pointer to null after: resetting the self reference by hand would then free a command that somebody
  still holds. First let `TryDetach` null its pointer before it releases, which touches every release in the library. And `hitData.damageTypes` isn't freed with the command:
  the game's destructor does that, and ours has none.
- **A second batch for the VR Address Library's database:** the VR addresses proven since release 1.15.0
  ([giving back](sources.md#giving-back)). They are the rows of the ledger with a VR address and no row in the release's CSV. ID 374413 is wrong
  in the release: it has to be `0x20CEF40`.
- **FO4-CommonLib's version.** Its work is on `Libxse-commonlib-sync`, still 2.0.0, with more than 100 breaking changes in it. A
  merge into the main branch needs a new major version and a changelog that a mod's author can follow.
- **Scripts worth having in [tools/](../tools/):** launch a game and wait until the bench's tool answers; follow a run and list what
  didn't pass; compare the saves before and after a session; set, hash and restore a mod's setting; a lock for several people on one
  test install; find a circle in the allocator's free list from outside the game; and a check of the type IDs in `RTTI_IDs.h` and
  `VTABLE_IDs.h` against the exes, with the generator of their probes.
