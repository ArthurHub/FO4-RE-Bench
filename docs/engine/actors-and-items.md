# Actors and items

[Notation](README.md#notation). Calls that only queue their effect are listed together in
[memory and threads](memory-and-threads.md#calls-that-take-effect-later).

## Combat and hits

| Fact | Known from |
| --- | --- |
| When the player kills a radroach in the test cell, five more (`EncRadRoach`) come within 5 seconds, which no probe placed. Not known: what sends them | `S10/actor-kill` run alone on 1.10.163, with the bench's log of new actors |
| The game goes back to the main menu some seconds after the player died | the same log |
| `Actor::CombatHit` (`OG 401356`) queues the hit: health is unchanged when it returns, and has dropped by the next frame | `S12/combat-hit`, `R15a/ngvr-hit-me` |
| An NPC hides from an armed target that looks at it. The engine's test (`OG 438519`, `VR 0x1110210`) is true while the actor hides already; false when its reach covers both actors' extents; else true when it was attacked less than `fCombatHideAttackedTimeThreshold` (1 s) ago, or when the target's weapon reaches over `fCombatRangedDistance` (1024) and the actor is in the target's view cone and near | `R23/combat-fight` |
| So a radroach shorter than about 25 units never attacks a player with a pistol drawn, once the player's own extents have grown a little | the same |
| `Actor::StartCombat` returns whether combat began, and the engine's callers use it | *read*, r21 |
| `CombatManager::memberCount` can be too high: a member whose actor is deleted before he leaves his group isn't counted down. A load of a save counts anew | *read*, `NG 2238219` `+4D`, `NG 2238102` `+DC`, `NG 2240025`; `R32/layouts-systems` |
| For the item the actor already holds, `CombatInventory::CanEquip` answers with his animation graph's `bEquipOk` and looks at nothing else | *read*, `NG 2238327` `+163`, `NG 2231136`; `R32/combat-inventory` |
| `Actor::IsFleeing` asks the combat controller first. Only without one do his flags and his package count | *read*, `NG 2230011` |
| `CombatThreat::threatID` is 0 once the threat is over; the reference's handle stays | `R36/layouts-fighters`, *read* |
| `CombatProjectileAimController::projectileSpeed` is the largest float for a gun whose shot hits at once | noted in `R36/layouts-fighters` |
| `CombatUtilities::CalculateProjectileLOS` returns the 3D it hit. With a projectile of radius 5 or more it casts a sphere, which needs a collector in `bhkPickData`; null crashes | `R20/combat-projectile-los` |
| `Actor::CalculateGuard` (`OG 308444`), looks for the guard faction and needs a crime faction | `R26/calls-combat-maths` |
| `Projectile::Move` kills a missile aimed outside the loaded area | `R4` probes |
| A critical charge is 100 points | noted in `R26/calls-criticals` |
| Several who fight the player hold back: each one's will to attack is multiplied by his combat style's `groupOffensiveMult` once for every other of them. One the player aims at is spared that | *read*, `VR 0x12BD690`; `R40/data-calls` |
| A combat group that gets a target asks each member whether he can attack it. Those who can't go into a group of their own (`CheckSplitGroupForTarget`, `ID 693266`) | *read*, `VR 0x10A7EB0`; `R41/combat-effects` |
| A `DetectionListener` is told of each update of what an actor knows of a target. It answers a `DETECTION_PRIORITY`, and 0 takes it off the list | *read*, `VR 0xFDFE60`; `R40/people-pair` |
| `ApplyDamageToBatteryItem` (`OG 1043966`) sets a health, and writes it to the first stack of the first item with the battery keyword, whichever is in use | *read* |

## Crime

| Fact | Known from |
| --- | --- |
| `Actor::AttackAlarm` (`OG 756976`) asks how well the victim detects the attacker before it charges: let him see the attack | *read*; `S12/attack-alarm` |
| A crime is tracked by the faction it has, else by the victim's, else by the owner's. Only the player's crimes get a bounty | *read*, `ID 893081`; `R41/call-site-effects` |
| `GetCrimeTrackingFaction` gives only a faction the actor is a member of | `S12/attack-alarm` |
| After an assault the faction keeps the player as an enemy while the bounty is open. Whether it does without one wasn't seen | `R23/calls-yield` |
| `PlayerCharacter::AttemptYield` (`OG 1311362`) does nothing while the player escapes, has a sentence open or yielded in the last 600 seconds, and nothing when no crime was charged in the last 10 seconds | *read*; `R23/calls-yield` |

## Life and death

| Fact | Known from |
| --- | --- |
| The usual test settler's record is protected: take that off before a probe kills him. An essential one goes down instead of dying (life state 7), and `IsDead(true)` is false for him | `R19/actor-kill` |
| `Actor::Kill` sends `TESDeathEvent` even with its event argument false | `R19/actor-kill` |
| `SetGhost` with the value the record already has removes the extra data instead of adding it | `R19/actor-ghost` |
| `SetLimbRemoved` does nothing without `ExtraDismemberedLimbs`, which the player and a toolbox don't have | `S26` probes |

## Movement and behaviour

| Fact | Known from |
| --- | --- |
| `Actor::GetHeight` works the height out once for an actor in high process and keeps it in `HighProcessData::cachedActorHeight`: it doesn't follow a later change of his scale or bound. A ragdoll's comes from its own bound each time | *read*, `ID 61215`, `NG 2229853`; `R32/actor-functions` |
| `Actor::StopMoving` (`OG 940952`) makes a request to stop the current one at once. `IsPathing` stays true, and a settler's package may start another path before the next frame | `Sweep` probes |
| `Actor::BuildRequest` (`OG 820290`) fills a request the caller made: never pass null | `S19` probes |
| `Actor::RequestRotate` (`OG 291076`) takes a point to face and an angle tolerance. A settler asked for a quarter turn ended somewhere else; why isn't known | `S23` probes |
| `StartFlight` (`OG 265212`) and `QueueActorSetFlyState` (`OG 1502499`) with a state in the air, on an actor whose animation moves him and who has no flying movement set, end the process: the engine's own error message overflows its buffer | FO4-CommonLib commit 4eede87c, both games |
| `Actor::SetSneaking(true)` makes a settler sneak, and he still sneaks 90 frames after `StopSneaking` | `S23/actor-actions` |
| `UseScreenSpaceMovement` is true for a standing NPC with his weapon put away, and false with it drawn | `Sweep/actors-settler-calls` |
| `GetControllingActor` gives the actor itself when nothing controls it | `S23` probes |
| An NPC doesn't sit down when it activates a chair; the player does | noted in `S12/furniture` |
| `SetLookAtTarget` turns the head and in part the body: asked for 1.0 radian, the head stood 1.2 (VR) and 1.7 (1.11.240) radians against the body | `S17a/look-at` |
| `SwitchToPowerArmor` (`OG 1187476`) gives no result. Ask `ActorInPowerArmor`, which is true at once | `ogonly/power-armor` |
| `StopSprinting` acts only while the graph's `iSyncSprintState` is above 0 | `R13/actors-stop-sprinting` |
| `Actor::GetMoving` and `Actor::IsRunning` ask the movement controller for the speed it wants (`IMovementQueryDeltas`), not whether the actor changes place: 5 units a second to move, and a blend of his walk and run by `fJogInterpolationBetweenWalkAndRun` to run. A settler that stands can answer true | `R38/settler-answers` |
| `Actor::GetHeadingFixed` takes both: a flag or a knock on the actor, and a controller (`IMovementMotionDrivenControl`) that holds him to it | `R38/settler-answers` |
| Nothing sets the keyword `Actor::CanWarpOnPathFailure` asks for (`VR 0x5A62658`), so it asks for null | *read*; `R38/settler-answers` |

## Animation

| Fact | Known from |
| --- | --- |
| The current idle, the next one and the one that is loading are three members of `MiddleHighProcessData`. `PlayIdle` fills none of them on VR | *read*, r23 |
| `AIProcess::StopCurrentIdle(actor, false, true)` (`OG 434460`) ends an idle at once | a shipping mod, both games |
| An animation graph's setter answers true for any variable name | noted in `S12/weapon` |
| The skeletons in the animation-to-ragdoll mappers have no bone names. `hkaSkeletonUtils::FindBoneWithName` crashes on them | `S26` probes |
| `GetBoneByName` gives a node, with index -1, for a bone that has one, and the tree and an index only for a bone without | `S23` probes |
| Idles with a random condition answer at random: choose one without | `S12/action` |
| `NiControllerSequence`'s first update after it is activated sets its offset to minus the time | noted in `R12` probes |
| The player has no default set of animations: `IsDefaultSubGraphLoaded` is false for him, `AreInitialSubGraphsLoaded` true | *read*; `R30/calls-player-answers` |
| Closed eyes stay closed only for the sleeping and the dead: `Actor::Update` opens the others' again | *read*; `R30/calls-face` |
| How far the upper lids follow the eyes is stored times the game setting `fLidsFollowingEyesScale` (-2.5 in the exe, -3 in the game) | *read*; `R30/calls-face` |

## Inventory and equipping

| Fact | Known from |
| --- | --- |
| An equipped weapon's slot is the slot of *its copy*, which mods on it may change. `UnequipObject` (`OG 1363509`) with the record's slot does nothing | `S4` probes |
| So the 10mm pistol equips in slot form 0x13F42, not in its record's 0x4334D | `R9` probes |
| `CanUnequipObject` matches the stack by its instance data: pass the stack's own. A null slot answers true for everything | `S19` probes |
| `ActorEquipManager::EquipObject` (`OG 988029`) with the force argument locks the slot. Each later equip into it does nothing until an unequip | FO4-CommonLib commit 9aac51f3 |
| `ProcessShouldEquipItems` (`OG 1118634`) gives the place of the flagged stack, not always 0 | `R9` probes |
| `TESObjectREFR::AddInventoryItem` gives an NPC who gets a weapon the ammunition its `npcAddAmmoList` picks too, and a reference without an inventory its container's own items first | *read*, NG 2200949; `R41/thing-effects` |
| `AttackBlockHandler` has its two delays of a power attack (`fInitialPowerAttackDelay`, `fSubsequentPowerAttackDelay`) only after a press. `HandlePowerAttacks` without the hand asks for default object 0x18C, one past the last, and crashes | a crash; `R41/own-calls` |
| `SetItemOwnership` splits one item off a stack | `R4` probes |
| A quick-slot favourite can outlive its removed stack | `S24/inventory-stacks` |
| `ExtraDataList::GetHealth` is the item's whole-number health, with its instance data, times `ExtraHealth` | `R15` probes |
| `SetHealth` stores a fraction of the base health, and does nothing for a base whose health is 0, as the 10mm pistol's is | `R7` probes |
| A recipe can create a form list instead of an item | noted in `R17a` probes |
| `ContainerMenu::TakeAllItems` moves the items over the next frames. A magazine among them opens the examine menu, which pauses the game | `small/take-all-items` |
| An over-encumbered player's `FastTravel` returns at once | noted in `R22/fix-fast-travel` |

## Magic and perks

| Fact | Known from |
| --- | --- |
| A spell's effect lands one frame after the cast | `ogonly/og-vr-only` |
| `Actor::RemovePerk` lands one frame later | `audit/player-state` |
| A spell with the flag "no auto calc" costs its override, whatever its effects cost | `R15` probes |
| `TESActiveEffectApplyRemoveEvent` comes only for effects whose record has flag 22 | noted in `R25/names-effect-event` |
| `BGSPerkEntry::EvaluateConditions` takes the caller's condition parameters as a third argument, and an entry's extra forms fill them, five at most | `R22/fix-perk-entries` |
| After a cast by something that isn't an actor the caster's target is empty, on both games | `R16a/combat-cast-immediate` |

## Character editor

| Fact | Known from |
| --- | --- |
| `TESNPC::AddHeadPart` (`OG 735660`) puts the new part *first*. Dropping the last one takes the record's own | `R22/fix-actor-calls` |
| The console's `slm player` opens the editor for a probe | `R13/actors-looks-bones` |
| No VR address was found for `LooksMenu::MoveHead` | *read* |
| Head-part arrays in the editor's data can hold null | `S18b` probes |
