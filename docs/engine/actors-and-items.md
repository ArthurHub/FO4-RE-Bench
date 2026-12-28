# Actors and items

[Notation](README.md#notation). Calls that only queue their effect are listed together in
[memory and threads](memory-and-threads.md#calls-that-take-effect-later).

## Combat and hits

| Fact | Known from |
| --- | --- |
| `Actor::CombatHit` (`OG 401356`) queues the hit. Health drops some frames later | `S12/combat-hit`, `R15a/ngvr-hit-me` |
| An NPC hides from an armed target that looks at it. The engine's test (`OG 438519`, `VR 0x1110210`) is true while the actor hides already; false when its reach covers both actors' extents; else true when it was attacked less than `fCombatHideAttackedTimeThreshold` (1 s) ago, or when the target's weapon reaches over `fCombatRangedDistance` (1024) and the actor is in the target's view cone and near | `R23/combat-fight` |
| So a radroach shorter than about 25 units never attacks a player with a pistol drawn, once the player's own extents have grown a little | the same |
| `Actor::StartCombat` returns whether combat began, and the engine's callers use it | *read*, r21 |
| `CombatThreat::threatID` is 0 once the threat is over; the reference's handle stays | `R36/layouts-fighters`, *read* |
| `CombatProjectileAimController::projectileSpeed` is the largest float for a gun whose shot hits at once | `R36/layouts-fighters` |
| `CombatUtilities::CalculateProjectileLOS` returns the 3D it hit. With a projectile of radius 5 or more it casts a sphere, which needs a collector in `bhkPickData`; null crashes | `R20/combat-projectile-los` |
| `Actor::CalculateGuard` (`OG 308444`), looks for the guard faction and needs a crime faction | `R26/calls-combat-maths` |
| `Projectile::Move` kills a missile aimed outside the loaded area | `R4` probes |
| A critical charge is 100 points | `R26/calls-criticals` |
| `ApplyDamageToBatteryItem` (`OG 1043966`) sets a health, and writes to the *first* ammunition in the inventory | *read*, r21 |

## Crime

| Fact | Known from |
| --- | --- |
| `Actor::AttackAlarm` (`OG 756976`) charges only once the victim has detected the attacker | `S12/attack-alarm` |
| `GetCrimeTrackingFaction` gives only a faction the actor is a member of | `S12/attack-alarm` |
| After an assault the player stays an enemy of that faction for the session, with or without a bounty | `R23/calls-yield` |
| `PlayerCharacter::AttemptYield` (`OG 1311362`) returns at once unless a crime was charged in the last 10 seconds, or an escape or a sentence is open. A yield that worked blocks the next for 600 seconds | `R23/calls-yield` |

## Life and death

| Fact | Known from |
| --- | --- |
| The usual test settler's record is protected: killed by anyone but the player it goes down (life state 7). `IsDead(false)` is true for it, `IsDead(true)` isn't | `R19/actor-kill` |
| `Actor::Kill` sends `TESDeathEvent` even with its event argument false | `R19/actor-kill` |
| `SetGhost` with the value the record already has removes the extra data instead of adding it | `R19/actor-ghost` |
| `SetLimbRemoved` does nothing without `ExtraDismemberedLimbs`, which the player and a toolbox don't have | `S26` probes |

## Movement and behaviour

| Fact | Known from |
| --- | --- |
| `Actor::StopMoving` (`OG 940952`) makes a request to stop the current one at once. `IsPathing` stays true, and a settler's package may start another path before the next frame | `Sweep` probes |
| `Actor::BuildRequest` (`OG 820290`) fills a request the caller made. Null crashes | `S19` probes |
| `Actor::RequestRotate` (`OG 291076`) takes a point to face and an angle tolerance. A settler asked for a quarter turn ended somewhere else; why isn't known | `S23` probes |
| `StartFlight` (`OG 265212`) and `QueueActorSetFlyState` (`OG 1502499`) on an actor without a flying movement set end the process: the engine's own error message overflows its buffer | FO4-CommonLib commit 4eede87c, both games |
| `Actor::SetSneaking(true)` on a settler doesn't last: its package decides | `S23` probes |
| `UseScreenSpaceMovement` is true for a standing NPC | `S23` probes |
| `GetControllingActor` gives the actor itself when nothing controls it | `S23` probes |
| An NPC doesn't sit down when it activates a chair; the player does | `S12/furniture` |
| `SetLookAtTarget` turns the head, up to about 1.4 radians against the body | `S19` probes |
| `SwitchToPowerArmor` (`OG 1187476`) returns false even when the actor is then in the frame. Ask `ActorInPowerArmor`, which is true at once | `ogonly/power-armor` |
| `StopSprinting` acts only while the graph's `iSyncSprintState` is above 0 | `R13/actors-stop-sprinting` |

## Animation

| Fact | Known from |
| --- | --- |
| The current idle, the next one and the one that is loading are three members of `MiddleHighProcessData`. `PlayIdle` fills none of them on VR | *read*, r23 |
| `AIProcess::StopCurrentIdle(actor, false, true)` (`OG 434460`) ends an idle at once | a shipping mod, both games |
| An animation graph's setter answers true for any variable name | `S12/weapon` |
| The skeletons in the animation-to-ragdoll mappers have no bone names. `hkaSkeletonUtils::FindBoneWithName` crashes on them | `S26` probes |
| `GetBoneByName` gives a node, with index -1, for a bone that has one, and the tree and an index only for a bone without | `S23` probes |
| Idles with a random condition answer at random: choose one without | `S12/action` |
| `NiControllerSequence`'s first update after it is activated sets its offset to minus the time | `R12` probes |
| The player has no default set of animations: `IsDefaultSubGraphLoaded` is false for him, `AreInitialSubGraphsLoaded` true | *read*; `R30/calls-player-answers` |
| Closed eyes stay closed only for the sleeping and the dead: `Actor::Update` opens the others' again | *read*; `R30/calls-face` |
| How far the upper lids follow the eyes is stored times the game setting `fLidsFollowingEyesScale` (-2.5 in the exe, -3 in the game) | *read*; `R30/calls-face` |

## Inventory and equipping

| Fact | Known from |
| --- | --- |
| An equipped weapon's slot is the slot of *its copy*, which mods on it may change. `UnequipObject` (`OG 1363509`) with the record's slot does nothing | `S4` probes |
| So the 10mm pistol equips in slot form 0x13F42, not in its record's 0x4334D | `R9` probes |
| `CanUnequipObject` matches the stack by its instance data: pass the stack's own. A null slot answers true for everything | `S19` probes |
| `ActorEquipManager::EquipObject` (`OG 837942`) with the force argument locks the slot. Each later equip into it does nothing until an unequip | FO4-CommonLib commit 9aac51f3 |
| `ProcessShouldEquipItems` (`OG 1118634`) gives the place of the flagged stack, not always 0 | `R9` probes |
| `SetItemOwnership` splits one item off a stack | `R4` probes |
| A quick-slot favourite can outlive its removed stack | `S24/inventory-stacks` |
| `ExtraDataList::GetHealth` is the item's whole-number health, with its instance data, times `ExtraHealth` | `R15` probes |
| `SetHealth` stores a fraction of the base health, and does nothing for a base whose health is 0, as the 10mm pistol's is | `R7` probes |
| A recipe can create a form list instead of an item | `R17a` probes |
| `ContainerMenu::TakeAllItems` moves the items over the next frames. A magazine among them opens the examine menu, which pauses the game | `small/take-all-items` |
| An over-encumbered player's `FastTravel` returns at once | `R22/fix-fast-travel` |

## Magic and perks

| Fact | Known from |
| --- | --- |
| A spell's effect lands one frame after the cast | `ogonly/og-vr-only` |
| `Actor::RemovePerk` lands one frame later | `audit/player-state` |
| A spell with the flag "no auto calc" costs its override, whatever its effects cost | `R15` probes |
| `TESActiveEffectApplyRemoveEvent` comes only for effects whose record has flag 22 | `R25/names-effect-event` |
| `BGSPerkEntry::EvaluateConditions` takes the caller's condition parameters as a third argument, and an entry's extra forms fill them, five at most | `R22/fix-perk-entries` |
| A finished cast clears the caster's target, on VR | `R16a` probes |

## Character editor

| Fact | Known from |
| --- | --- |
| `TESNPC::AddHeadPart` (`OG 735660`) puts the new part *first*. Dropping the last one takes the record's own | `R22/fix-actor-calls` |
| The console's `slm player` opens the editor for a probe | `R13/actors-looks-bones` |
| `LooksMenu::MoveHead` doesn't exist on VR | *read* |
| Head-part arrays in the editor's data can hold null | `S18b` probes |
