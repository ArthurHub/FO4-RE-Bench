# World and references

[Notation](README.md#notation).

## References

| Fact | Known from |
| --- | --- |
| `TESObjectREFR::Disable` works at once on anything but an actor, which is queued: `IsDisabled` is true one frame later | `R20` probes |
| `SetWantsDelete` sets bit 1 of the runtime flags, not the record's deleted flag | `audit` probes |
| `GetOrientation` is `Rz * Ry * Rx` of the reference's angles, which isn't the 3D's rotation | `S26` probes |
| `NiQuaternion::FromEulerAnglesXYZ` is `qz(-Z) qy(Y) qx(-X)`, not the same rotation as the matrix of that name | `R9` probes |
| `ObjectTypeInfo`'s empty state name is an empty pooled string, never null. On 1.11.240 a null one ends the process | `R9` probes |
| `ExtraDataList::AddFollower` (`OG 384117`) refuses the player's handle | `S24`, `R12` probes |
| `AddFriendHit` records a hit only half a second of game time after the last | `R12` probes |
| `SetDroppedItemData` (`OG 273652`) records no dropper for what the player drops | `S24` probes |
| A linked reference is held as a form ID or as a pointer: both forms are in use (100 by ID around Sanctuary) | `R18b` probes |
| `GetMultiBoundHalfExtent` falls back to (100, 100, 100), not to zero | *read*, r21 |
| `ExtraDataList::SetOwnership` refuses a form made in this session as the owner, unless it is a reference | `R19` probes |
| Any reference with a node can be made a conveyor belt (`BGSConveyorBelt::Add`), driven, turned round and stopped. `Add` answers 0 for success; on a belt already there it fails | `R30/calls-conveyor-belt` |
| `ActiveTriggers` knows which references are in which trigger volume | `R30/calls-answers` |
| `TESObjectDOOR::CanActorUnlock` answers for the way through a lock with nothing else said: the owner, the key or a bobby pin. Its last argument is set only for the pin | `R30/calls-doors` |

## Cells and worldspaces

| Fact | Known from |
| --- | --- |
| `TES` keeps the last exterior's worldspace and grid while the player is inside. Interior code that uses "the current worldspace" gets that one | `R8/refs-members` |
| `GetCellFromCellCoord` (`OG 385617`) with its create argument makes an empty cell that counts as loaded. `LoadCell` then doesn't read the real one any more | `R21/engine-load-cell` |
| `TESWorldSpace::LoadCell` (`OG 318817`) loads a cell from the plugins at once, between `CancelMasterFileLoads` and `ResumeMasterFileLoads`. Those two count: pair them | a shipping mod; `R21/engine-load-cell` |
| `TESWorldSpace::GetCellFromKey` takes x and y on 1.10.984 and later, a packed key before | `S28/exterior-cells` |
| `ClearCellMap` destroys the cells in the map, though the name suggests it only empties it | `D` probes |
| The game's map of editor IDs (`TESForm::GetFormByEditorID`) never has an exterior cell: `TESObjectCELL::SetFormEditorID` only keeps the name in the cell. A mod that adds them must take them out again: the engine frees an exterior cell once its buffer is full (`uExterior Cell Buffer`), and `coc` loads what the map gives | *read*, `VR 0x395BD0`, `VR 0xF03900`; `R31/cell-by-name` |
| Merged geometry and collision: a precombined mesh holds pieces that aren't triangles, whose last three indices are equal | `R22/precombine-parts` |
| A file's table of interior cell offsets lists only the cells it overrides. `Fallout4.esm`'s is empty | `R9` probes |
| The console's `pcb` reaches `PurgeBufferedCells` once and takes a visited city's cells from 25 to 2 | `Sweep/worldload-purge` |
| `bhkPickData::SetFilterInfo` picks as a layer would; `layerMask` also leaves out the layers whose bits aren't in it | `R30/pick-data` |
| `PickObject` has a limit of picks between two updates, but nothing in any version counts them: it never acts | *read*, all four exes; `R30/pick-data` |
| A pick ends at the first body, trigger volumes too. The collector of the characters' feet, `hknpBSFootIKCollector`, goes through those | `R30/pick-data` |

## Workshop and power

| Fact | Known from |
| --- | --- |
| `Workshop::ExtraData` exists only after the workshop was used, or came from a save | `R13` probes |
| While a mod holds an item, `CheckFreeMovePosition` refuses steps of the hold distance. They count after the release: +10, +20, -30 came out exact | `R15a` workshop probes |
| `AreDirectlyConnected` (`OG 492898`) sees wires and snapped pieces, not what a radiator powers | `R21/ui-workshop-power` |
| `DeleteWorkshopItem` (`OG 853152`) queues the deletion | `R21/more-workshop-item` |
| `GetBedsRating` (`OG 1400493`) doesn't count robots. Beds are form `0x334` | `R26/scene-workshop` |
| `Workshop::FreeBuild` isn't on VR: VR dropped the check, and the answer is always false | *read*, all four exes |
| A wire's menu node holds the recipe that makes the wire's end marker | `R18b/pending-statics` |
| A connect point is `{ count, parent +8, name +10, rotation +18, position +28, scale +34 }` | `R25b` probes |
| With Place in Red installed, `UpdateAttachedSplines` answers true for a wire of any length: the mod patches the test out | `R13/ui-ws-power` |

## Quests and aliases

| Fact | Known from |
| --- | --- |
| `BeginStartUpQuest` starts a quest with its aliases as they are. `EnsureQuestStarted` fills them first | `R18` probes |
| Loading turns a reference alias without conditions into a forced one without a reference. Filling then runs `FindRefsForAlias` for every empty alias that isn't taken from another | *read*; `R18b` probes |
| `ClearConditionalAliasStateData` runs on a save's load on 1.10.163 and VR. Later versions put its code into its callers | `R14` save probes |
| `GetReferencesSceneID` also answers for quests that don't run | `S30` probes |
| `ForEachResult`: 1 means go on, in the script engine (`ForEachBoundObject`) and in the armor rating visitor | `S26` probes, *read* |

## Navigation

| Fact | Known from |
| --- | --- |
| A `BSPathingLocation` resolves only with its pathing cell. `BuildRequest`'s goal gives one | `R4/extra-navmesh`, `R7` probes |
| `IsCloseTo` is false unless both locations have a cell, in one space | `S31` probes |
| `BSNavmesh::FixupNumericIDs` needs a parent cell, and a door on every door portal | `D` navmesh probes |

## Plugin data and default objects

| Fact | Known from |
| --- | --- |
| 1.10.984 and later have 396 default objects, one more at index 230. An index from 230 on is another object there | `S17b` probes |
| `TESDataHandler::GetNextID` (`OG 664265`) gives released IDs first, and can give one twice | `R21/engine-forms` |
| The editor-ID map keeps the names of forms that were freed, and of renamed overrides. Story manager nodes make their names up | `audit/tables` |
| `TESFile`: call `TESRewind(true)` before walking a file from its start. A group's flags field is its label | `R9` probes |
| The game's data tables hold surprises: 2 of 345 abilities are fire-and-forget, only 2 of 1,232 effect settings have a base cost, one eye form has no texture | `S18c`, `S30`, `R7` probes |
