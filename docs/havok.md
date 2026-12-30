# Havok

The physics of both games is Havok 2014.1.0 r1, compiled into the exe. Its rigid bodies use Havok's newer engine, whose classes
are called `hknp`. Bethesda's own layer around it is called `bhk` and `hknpBS`. Constraints and motors are shared with the older
engine and are called `hkp`; animation is `hka`, behaviour graphs `hkb`, cloth `hcl`.

How things are marked here, besides the [usual notation](engine/README.md#notation):

- **measured**: seen in a running game, by the probe named.
- **read**: in the code of the VR exe, and compared with the others as said.
- **guide**: general advice for tuning Havok of this age, not tried in the game. Try it before relying on it.

## Units and scale

Havok counts in metres, kilograms and seconds. One Havok unit is 69.99125 game units, not 70 (`HK_TO_BS_SCALE` in
FO4-CommonLib's `BSHavok.h`). Gravity is (0, 0, -9.81).

## The reflection data

Havok ships a description of most of its classes with itself, and both games kept it: about 950 classes, with the name, type and
offset of each member, the defaults, and the enums.

- It is made at the start: the constructor of `hkClass` (`ID 602376`, 0x1177EB0 on 1.10.984, 0x1292520 on 1.11.240, `VR 0x1586220`) is called once per
  class with pointers to its tables.
- The tables are the same in all four exes.
- [HavokReflection](../tools/HavokReflection/README.md) reads them. Look there before reading a Havok class from code:

  ```sh
  py -3.13 tools/HavokReflection/havok_reflection.py dump vr hknpMotionCinfo   # size, members, enums, defaults
  py -3.13 tools/HavokReflection/havok_reflection.py compare og vr             # what two exes describe otherwise
  py -3.13 tools/HavokReflection/havok_reflection.py check                     # FO4-CommonLib's classes against the exe
  ```

- `R27/havok-reflection` compares it live: 827 classes and 3,744 members of FO4-CommonLib agree with what the game registers.

It covers what Havok saves to files. The runtime state isn't in it: contexts, managers, caches, `hknpBody`'s neighbours. Those were
read from the code.

## The world

A cell's `bhkWorld` holds an `hknpBSWorld`, which adds a read and write lock to Havok's `hknpWorld`.

| Fact | Known from |
| --- | --- |
| `bhkWorld::Init` (`ID 1273234`) makes the world with room for 0x5000 bodies. Of a caller's settings it takes only the box of the broad phase and what happens to a body that leaves it | read |
| All worlds share one body quality library and one collision filter | read; `R27/havok-game-world` |
| Libraries for materials, motion properties and qualities belong to the world. Add an entry of your own; IDs 0 to 4 of the motion properties are shared by all bodies of a kind | read; `R27/havok-own-libraries` |
| A mod can make a world of its own, single-threaded, step it with `StepCollide` and `StepSolve`, and look into it. Nothing in the game changes. This is the best place for an experiment | measured, `R27/havok-own-contact` and its neighbours |
| `TESObjectCELL::CreateWorld` and `MoveExteriorWorld` move a world by whole steps of its broad phase's grid (`hkIntSpaceUtil::bitScaleInv`), so the middle is up to a step, some game units, off the point given | read; `R41/cell-effects` |
| `bhkWorld::SaveSnapshot(path)` writes the whole world to a file, for Havok's own tools | measured, `R27/havok-snapshot` |

### Locks and threads

- Take `hknpBSWorld::WriteLock` to change bodies, `ReadLock` to read them from outside the physics step. Havok's own thread check
  makes nobody wait.
- `bhkWorld::PickObject` takes the read lock itself. The queries of `hknpWorld` (`CastRay`, `CastShape`, `QueryAabb`, `GetClosestPoints`) only run Havok's
  thread check, which reports an error while another thread writes and makes nobody wait: hold `ReadLock` (*read*, `VR 0x15A6B10`, `VR 0x15388F0`).
- During a step each physics thread *queues* changes and they are applied at the next commit. The switch is per thread
  (`bhkWorld::DeferPhysicsCommands`, thread-local byte 0x1538 on flat, 0x1528 on VR). A setter called on the main thread while the
  switch is on there crashes: the main thread has no queue.
- Contact callbacks run on the physics threads.

## The step

`bhkWorld::SetDeltaTime` (`ID 12890`, `NG 2277709`) divides a frame's time into equal substeps. `bhkWorld::ScaleSolverInfo`
(`ID 1250504`) then sets the solver for that length.

| What | Value | A change works |
| --- | --- | --- |
| Substep length | A global (`ID 1406151`), between 1/60 and 1/30 s | At once, but `SetDeltaTime` writes it each frame while its adapt flag (`ID 286044`) is set. Clearing the flag once doesn't stop it: `Update` can set it again |
| How it adapts | 1.05 times longer when the frame was slow or more than a substep is left over, else 0.5 % shorter | |
| Substeps in a frame | Gathered time / substep, rounded down, 6 at most. The rest waits for the next frame | At once |
| Solver steps per substep, `n` | `max(4, trunc(4 / r + 0.999))` with `r = (1/60) / substep`: 4 at 1/60 s, 8 at 1/30 s | Until the next `Update` |
| tau | `0.6 / (n * r / 4)`, with damping 1 and friction tau of half of it (`ID 1401775`) | Until the next `Update` |
| Micro steps | 1 | At once. Nobody writes it again |
| Gravity | `hknpWorld::gravity`, read in each substep | At once |
| Collision tolerance | 0.05 Havok units | At once |

`SetDeltaTime` was read in all four exes, the rest in VR and 1.10.163. All of it was measured by `R27/tuning-substeps` and
`R27/tuning-live-settings`. **What was measured:**

- VR at 90 frames a second: 0.66 substeps a frame, a third of the frames with none, tau between 0.48 and 0.60, 4 or 5 solver
  steps. Slowed to 31 frames a second: 1.9 substeps a frame and no frame without one.
- On the 1.11.240 test install High FPS Physics Fix makes the substep the frame's time: one per frame, 0.002 to 0.166 s, with up to
  16 solver steps.
- The substep length is 0 while a message box stops the time.
- **The player jumps lower when some frames have no step**: 0.77 m at 100 frames a second on 1.11.240 instead of 1.18 at 60. With one
  step a frame it is 1.22 ([the physics prototype](physics-prototype.md)).
- The contact callback after the solver comes once per substep, whatever the number of solver steps.
- Gravity changed between two steps acts in the next one: half of it gives half the speed gained.
- A hanging chain's widest gap was 0.0155 units with 2 solver steps, 0.0070 with 4 and 0.0031 with 8. **More solver steps make joints
  stiffer**, about in proportion.

**The order of a frame** (read; the threads by `R29/frame-physics`):

1. The main thread takes the frame's time and calls `SetDeltaTime`.
2. While the main thread draws, the job threads run the actors' updates and then `bhkWorld::Update` (`ID 1395106`, `NG 2277710`) for the
   player's world. It holds the world's write lock from start to end.
3. For each step: `GenerateCollideTasks` finds the contacts and sets up the solver, `GenerateSolveTasks` solves and moves the
   bodies. Each is called again and again until it adds no more work: three times a step.
4. The scene's nodes are moved to where the bodies are. What a frame computes is drawn in the next one.

**Step listeners** (`bhkIWorldStepListener`) are called before the update, before each step, between the contacts and the solver, after
each step and after the update. Each comes as a pair: one that may add tasks, and one after those ran. The world's lock is held, so a
listener may change bodies and must not take the lock. The list is emptied after each update: call `AddPhysicsStepListener` in every
frame.

**Between two steps** the engine shows a moving body where its speed takes it in the time left over
(`hknpWorld::PredictBodyTransform`, `ID 823517`, `NG 2255685`). That is right in free flight, and wrong at a contact or on a joint, where the
body overshoots and snaps back. For a time of 0 or less the same function uses the *last* step's speeds: asked for the time left over
minus the length of a step, it gives the true place between the last two steps (`R29/predict-back`). A mod can show bodies
smoothly that way, up to one step late.

**What follows:**

- Above 60 frames a second some frames have no physics step. An object that has to move in *every* frame, such as one in the hand in
  VR, can't be moved by the solver alone.
- To make the solver stronger, write its steps *after* `ScaleSolverInfo`: in a `bhkIWorldStepListener`, from the world's
  `preCollide` signal, or with a hook on the end of that function. A value written between frames is lost.
- The world's solver type (soft, medium, hard; 2, 4 or 8 steps) has no effect in the game: the first `Update` overwrites it.

## Contacts and friction

| Fact | Known from |
| --- | --- |
| Friction and restitution are combined when a contact is **made**, and kept with it. Writing a material's fields changes nothing for bodies that touch already. `hknpMaterialLibrary::UpdateEntry` (`ID 790838`) or `RebuildBodyCollisionCaches` does | measured, `R27/tuning-friction`: 0.5 stayed 0.5 after the write, 0.125 after the rebuild, 0.75 after `UpdateEntry` |
| Combining: policy 0 is the square root of the product, 1 the smaller, 2 the greater. Of two different policies the higher number wins. Static friction always takes the greater | read |
| A contact's flags are both bodies', both materials' and both motion properties' flags or-ed, plus the world's own at `hknpModifierManager` +5F0 | read; `R27/havok-own-contact` |
| A `hknpModifier` of a mod's own can change contacts. Its slot 01 says which callbacks it wants. **A world keeps 8 modifiers per callback and drops the ninth silently**: look at the count before adding | read; `R27/havok-own-contact` |
| In the process callback `hknpManifold` has a factor per body (+E0, +F0) for the inverse mass in this contact. The engine changes a held object's weight in contacts this way | read |
| In the solver callback, 0x1C isn't a step number. It says whether an impulse was cut off at its maximum, and is any number for a contact without one | read, FO4-CommonLib commit 79577630 |
| `hknpContactSignalData`'s numbers are impulses, not speeds | read, `ID 554301` |

### Changing one contact

A modifier's `PostContactJacobianSetup` and `PostContactJacobianReused` get the solver's data of one contact: a row for each point,
and rows for the friction (`hknpStreamContactJacobian`). `hknpContactJacobianUtil` reads and changes it. A class derived from
`hknpModifier` is enough, with no hook. All of this was measured by `R29/contact-jacobian`:

| Change | Effect on a box that slides over a floor |
| --- | --- |
| `DisableContacts` | It falls through |
| `ScaleEffectiveMass(0.02)` | It sinks in by 4 cm in half a second |
| `ScalePenetrations(0)` | A box that starts 3 cm deep in the floor stays there and isn't pushed out |
| `SetSurfaceVelocity` | The floor carries it like a belt |
| `Friction::maxImpulse = 0` | It slides on without slowing |
| `ScaleFriction` | **Next to nothing.** The function scales a copy of the masses that this solver doesn't read. Only the part against twisting and the speeds change |

The friction rows aren't there yet in the step a contact is made.

## Bodies and motions

A **body** has the shape, filter and material; its **motion** has the speeds and the mass. A static body has none.

| Fact | Known from |
| --- | --- |
| The W components of a body's rotation columns are its centre of mass in its own space. Copying a transform with cleared W's breaks the body | read, all four exes |
| `hknpWorld::SetBodyKeyframed` makes a body follow what it is told. `bhkNPCollisionObject::SetMotionType` crashes for that kind on a body of a mod's own | a mod's finding; `S7/keyframed-body` for the first |
| Move a keyframed body by speed: `ComputeHardKeyFrame` gives the velocity that brings it there in one step. Setting the transform updates the broad phase each time and can put the body inside another | read; `S5/body-setters` |
| Keyframed bodies get contact events only while their quality asks for them, `hknpBodyQuality`'s contact flags | a mod's finding, not checked here |
| A sleeping body lies in an island. Waking it takes some frames to show | `S5/body-activation`, `R18` probes |
| **Sleep counts steps, not time.** A body at rest sleeps after 18 steps, one that drifts below about 23 mm/s too. Shorter steps make it sleep sooner; how close a motion is to sleep is in `hknpDeactivationManager::motionStates` | `physics/lab-sleep` |
| To keep a body awake call `SetBodyDeactivationEnabled(id, false)` (`ID 1558449`) once, not `ActivateBody` in every frame | `R27/havok-own-bodies` |
| `MarkBodyForActivation` is unsafe for a body that isn't in the world yet: it uses the body's motion index unchecked | *read*, `ID 1139629` |
| A motion's angular velocity is in the body's axes | `R18` probes |
| Speed limits: 200 Havok units a second times the world's scale for dynamic and keyframed bodies, 100 for debris; 100 rad/s, 10 for debris | read |
| Solver stabilization steadies piles by slowing bodies below 0.1 to 0.4 units a second. Only debris has it on. The threshold is a plain speed; the amount taken off is a part of gravity | read; FO4-CommonLib commit bd37631b |
| `SetBodyLinearVelocity` does nothing at all, and wakes nothing, when the new speed is the old one to within 1.2e-7 | read, `ID 1082668` |

### Changing bodies

Make a body the way the engine does and leave its memory to the engine:

1. Get memory for Havok objects from Havok's heap, through FO4-CommonLib's `Create` functions. Memory from `malloc` works until the
   engine frees it, and then the game crashes.
2. Shape first, then a motion for anything that isn't static, then the body, then add it. In `hknpBodyCinfo`, 0x7FFFFFFF means "none"
   for the body's ID. A static body's motion ID must be **0**: with 0x7FFFFFFF the world crashes when it makes the body.
3. Once a physics system owns the data, drop your own pointer.
4. Take it out of the world before you give up the last reference.
5. `bhkWorld::UpdatePosition` only marks the bodies under a node (flag 0x40 of the collision object). A node's next `Update` puts its
   body where the node is: `R41/own-item`.
6. Never change bodies, motions or constraints in an event or a modifier during a step. Note it down and do it after.

`S5/own-body`, `S25/system-create`, `S25/new-collision-objects` and `S7/keyframed-body` are complete examples of the ways to do it.

## Collision layers

| Fact | Known from |
| --- | --- |
| Layers collide by `bhkCollisionFilter`'s table (+1A0). `SetLayerCollision` (`ID 717051`) and `SetMultiLayerCollision` (`ID 1062079`) work at once for new pairs. The second mirrors only layers 0 to 46 | `R27/havok-collision-layers` |
| The filter info: bits 0 to 6 the layer, 8 to 12 the body part, 14 no collision, 15 linked, 16 to 31 the system group | read, `VR 0x1E115B0` |
| **System group 0 on either body collides with everything**, whatever the layers say | read; `R27/havok-collision-filter` |
| Within one group the parts of an actor collide by the part table, and neighbours don't | read |
| The filter's names per layer are the editor's (`L_STATIC`) | `S17a/collision-filter` |

## Constraints and motors

A mod can make, tune and remove constraints of every kind the engine has, with the classes of `RE/Havok/hkp*ConstraintData.h` and the
motors' factories. Each is measured on both games by a `R28/joint-*` probe.

| Kind | Probe | What it did, the same on both games |
| --- | --- | --- |
| Ball and socket | `R28/joint-ball-socket` | Gap at most 0.0003 |
| Hinge | `R28/joint-hinge` | Gap at most 0.004 |
| Limited hinge | `R28/joint-limited-hinge` | A limit of 0.5 rad stops it at 0.547 at most |
| Hinge motors: position, velocity, spring | `R28/joint-hinge-motors` | Told 0.6 rad, it holds 0.598; told 1.5 rad/s, it turns with 1.493 |
| Slider (prismatic) | `R28/joint-prismatic` | A limit of 1.0 and a motor to 0.5 are kept exactly |
| Ragdoll joint, with motors that hold a pose | `R28/joint-ragdoll` | A cone of 0.4 rad opens to 0.442 at most |
| Fixed, rod, rope | `R28/joint-fixed-spring` | Fixed: gap at most 0.0093. The rod keeps its length, the rope passes its greatest length by 0.001 at most |
| Breakable | `R28/joint-breakable`, `physics/lab-break` | Breaks at a threshold of 0.001, holds at 1000 |
| Malleable, a wrapper around another | `R28/joint-malleable` | At a strength of 0.05 the gap grows from 0.0003 to 0.0148 |

Setting one up:

| Fact | Known from |
| --- | --- |
| Setting a joint in world space takes both bodies' transforms: place the bodies first, and pass where they are then | read |
| Ask `IsValid` after each change. The engine doesn't | read |
| `SetSolvingMethod(kStabilized)` solves the joint's axes together and works the mass out in each step: stiffer and somewhat dearer. For ball and socket, hinge, limited hinge, ragdoll, fixed | read; `R28` probes |
| A maximum impulse (`SetMaximumLinearImpulse`) works only with that method | read, `VR 0x1A5AD20` |
| `ID 441087` adds the constraint. A full table is made larger, and its rows move: never keep a pointer into it | `R28/constraint-table` |
| One data object may serve several constraints. The runtime buffer belongs to one | read |
| A breakable joint raises an event above its threshold in *every* step (30 events in 30 steps) and stays. Removing it is up to the listener | measured, `R28/joint-breakable` |
| The threshold is compared with the impulse of one step, not with a force: at 1/90 s the same joint holds 1.4 times the pull it holds at 1/60 (1.5 with 8 iterations and tau 0.6). A blow breaks it about as before | measured, `physics/lab-break` |
| The threshold is compared with all the joint's impulses together, their squares summed | read, `VR 0x180BD20` |
| `CloneIfCanHaveMotors` copies the motors too | `R28/constraint-helpers` |
| A limited hinge starts with limits of pi either way. Friction is off while its motor is on, as on slider and ragdoll | read; `R28` probes |
| On 1.10.984 and later `SetInBodySpace` of the limited hinge and the slider has no ID, and the IDs beside it are `SetInWorldSpace`'s. FO4-CommonLib has it written out | read |

Tuning one:

| Fact | Known from |
| --- | --- |
| A motor pushes with at most `maxForce`, in newtons, or newton metres on an angle | read; the spring motor's torque measured 9.53 against 9.57 expected |
| A position motor depends on the number of solver steps. It gets stiffer with more | read; guide |
| Two joined bodies should be within 10 to 1 in mass. Within one body the smallest inertia should be at least a tenth of the largest | guide |
| A long arm from the centre of mass to the pivot makes the joint less stable | guide |
| Hinges in a chain are less stable than ragdoll joints with a narrow cone | guide |
| Spread the force of a hit over the neighbouring bones, not on one | guide |
| A motor that was blocked snaps when it comes free: raise its force over some frames | guide |

**A powered ragdoll's motors aren't yours.** `hkbnpRagdollPoweredConstraintController::updateJointMotors` (`ID 372677`) writes
force, tau, damping and recovery speeds into each of them whenever the ragdoll is powered. Change the
`hkbPoweredRagdollControlData` it reads instead.

## Settings that do something, and ones that don't

| Setting | Default | Read |
| --- | --- | --- |
| `fExplosionMaxImpulse` (a game setting), `fMaxLinearSpeedAfterExplosion:Explosion` | 8000, 2000 | At each explosion |
| `fPhysicsDamage1Mass` to `3Mass`, `fPhysicsDamage1Damage` to `3Damage`, `fPhysicsDamageSpeedBase`, `Mult`, `Min` | 10, 50, 100; 1, 5, 10; 1, 0.0001, 500 | At each impact |
| `fZKeySpringDamping`, `fZKeySpringElasticity`, `fZKeyObjectDamping`, `fZKeyMaxForce` | 0.5, 0.2, 0.75, 250 | When something is grabbed |
| `fPlayerGrabThrowImpulseBase`, `StrengthMult`, `ImpulseMax:Gameplay` | 250, 500, 1000 | At once |
| `fWaterGravityFactor:Havok` | 0.1 | At once |
| `fHavokWindMultiplier:HAVOK` | 1500 | At once |
| `fInAirFallingCharGravityMult:Havok` | 1.85 | At once |
| `bDriveRagdollWithGraph:Animation` | 1 | When an animation graph is made |
| `fMoveLimitMass:HAVOK` | 95 | When the game starts |
| `bEnableContactCaching:HAVOK` | 1 | When a world is made |

**No code reads these**, in any of the four versions: `fZKeyMaxForceScaleHigh`, `ScaleLow`, `fZKeyMaxForceWeightHigh`, `WeightLow`,
`fZKeyComplexHelper...`, `fTrapHitEventDelayMS`, `bUseWorldLock`, `bDebugMultithreaded`, `bFindContactPointsOnAdd`. `fHavokTauRatio`
is copied into a global that nothing reads on VR. A tuning guide that lists them measured nothing.

## Containers and memory

| Fact | Known from |
| --- | --- |
| Havok's memory goes through a router per thread: a stack for one function, a temporary heap for one step, the heap, a debug heap | read; `R28/havok-memory-system` |
| Blocks of up to 640 bytes, or 8 KB in batches, come from the thread's own cache | read |
| The game's memory system is a static object (`ID 1220103`, `NG 2704784`). Buffout 4 and Addictol put their own in its place | `R28/havok-memory-system` |
| `hkArray`'s allocator is part of its type: use the array's own functions and it finds it | `R28/havok-arrays` |
| Havok's hidden results: a function that returns `hkBool` or `hkResult` returns it through a pointer | read |
| `hkUFloat8` picks from a table of 256 values, 0 and 0.01 to 999,936, and rounds up | `R28/havok-bits-floats` |

## What is proven, and what is only read

| Area | State |
| --- | --- |
| Bodies, shapes, materials, contacts, signals, the step, layers, constraints, motors | Probes on both games |
| Layouts that the reflection data has | Checked live, class by class |
| Runtime classes: contexts, caches, tasks, the solver's data, broad phase | Read on VR; the constructors compared on all four; the main ones read live |
| The solver's settings: iterations, tau, step length, stabilization | [Measured](#what-tuning-brings) in small scenes, and [in the game's own world](physics-prototype.md) |
| Powered ragdolls and `hkb` | Layouts and a few functions |
| Cloth (`hcl`) | Layouts from the reflection data |
| Settings' defaults | Read in the exes of VR and 1.11.240; not tried one by one |
| The effect of a change on how the game feels | Nobody has judged it in a headset |

## What tuning brings

The five `R29/lab-*` probes build the same small scenes in a world of the bench's own and run them with 17 settings of the solver.
The results are the same on VR and 1.11.240, to the last digit, since nothing of the game is in them. Lengths are in millimetres
(a thousandth of a Havok unit). "The game's" step takes the iterations and tau `ScaleSolverInfo` would set for its length.

| Setting | Stack of 8 boxes: the top sinks / drifts | Chain with a heavy end: widest gap in a joint, average | Time of a second of physics, against the first line |
| --- | --- | --- | --- |
| The game's, 1/60 s | 7.5 / 19.6, never still | 46.3, 9.3 | 1 |
| The game's, 1/90 s | 4.9 / 10.1, never still | 36.0, 7.4 | 1.5 |
| The game's, 1/180 s | 2.2 / 4.6, still after 3.6 s | 25.3, 4.3 | 3 |
| 1/90 s, tau kept at 0.6 | 3.3 / 4.9, never still | 24.7, 4.2 | 1.5 |
| 1/60 s, 8 iterations | 2.0 / 5.9, never still | 16.2, 2.5 | 1.1 |
| 1/90 s, 8 iterations, tau 0.6 | 0.9 / 1.6, still after 0.3 s | 8.4, 1.2 | 1.6 |
| The same with body quality 7 | 0.9 / 0.2, still after 0.1 s | 8.4, 1.2 | 1.6 |
| 1/180 s, tau 0.6 | 0.8 / 1.8, still after 0.1 s | 10.2, 1.1 | 3 |
| 1/60 s, 16 iterations | 0.5 / 0.2, still at once | 6.4, 0.7 | 1.2 |
| 1/60 s, tau 0.9 | 4.4 / 24.1, never still | 25.1, 5.1 | 1 |
| 1/60 s, tau 0.3 | falls over | 79.8, 20.2 | 1 |
| 1/60 s, 2 micro steps | 3.8 / 15.6, never still | 22.2, 4.5 | 1.1 |
| 1/60 s, with stabilization | 7.7 / 5.8, still after 0.2 s | 46.1, 9.3 | 1 |

What this says:

- **More iterations are the best buy for stacks and joints.** 16 iterations at 1/60 s beat every shorter step at a lower
  price.
- **A shorter step alone brings little**, because the engine lowers tau with it. Keep tau at 0.6 and it helps; add iterations
  and it helps a lot.
- **A step in every frame is what makes moving things look right.** A ball held by a joint and drawn at 90 frames a second jumps
  by 22 mm around its smooth path with steps of 1/60 s, and by nothing with one step a frame. Iterations don't change that: with 16
  it still jumps by 19 mm.
- **A higher tau doesn't help a stack**, and it drifts more. Nor do micro steps do anything that iterations don't do better.
- **None of it calms a limp body on the ground.** The game's own 1/60 s step already leaves it nearly still (0.8 mm/s), and most
  other settings make it move more, up to 78 mm/s. Only stabilization is better (0.4 mm/s).
- **None of it is needed to stop fast things.** Boxes of 10 cm thrown at a wall of 4 cm, at 5 to 190 m/s, never went through nor
  into it with any setting.
- A step of such a scene takes 18 to 32 microseconds on both games in the last run, and up to 45 in a slower one. The last column is
  the average of several runs: a difference of 0.1 means nothing. What a step costs in the game's own world is
  [measured by the prototype](physics-prototype.md#what-it-brings-measured).

This is about a dozen bodies in an empty world. In the game's own world, [the prototype](physics-prototype.md) measured it. Whether a player feels the difference is
[for a person to judge](open-work.md#what-needs-a-person).

### Where to change it

| What | Where | Mind |
| --- | --- | --- |
| Steps in a frame and their length | After `bhkWorld::SetDeltaTime` (`ID 12890`, `NG 2277709`), before the update | High FPS Physics Fix and ROCK change the same place |
| Iterations, tau | A step listener's `BeforePhysicsStep_GenerateGraphImpl`, or after `ScaleSolverInfo` | The engine writes them again in every update |
| Stabilization, damping | An entry of your own in the world's motion properties | It also slows what should move slowly |
| Quality of a body | `hknpWorld::SetBodyQuality` (`ID 130358`, `NG 2255628`); 7 is the higher quality solving | |
| Grip, softness, push of one contact | A `hknpModifier` and `hknpContactJacobianUtil` ([above](#changing-one-contact)) | Runs on the physics' threads |
