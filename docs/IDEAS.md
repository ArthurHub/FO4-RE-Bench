# Ideas to explore later

Bigger pieces of work that aren't planned yet. Each says what is known, what isn't, and the first step.

## Better graphics on Fallout 4 and Fallout 4 VR

**Idea:** study the renderer through the mods that already improve it, then build what VR lacks.

What exists (from the projects' READMEs, December 2026; none was run or read in depth):

| Project | Game | What it does |
| --- | --- | --- |
| [Fallout 4 Community Shaders](https://github.com/northaxosky/fallout4-community-shaders) | Flat only | About 30 features: indirect lighting, skylighting, terrain and cloud shadows, water, PBR, DLSS and FSR |
| [CSAH VR](https://github.com/brunocatani/CSAH-VR) | VR | Community shaders for VR, with DLSS; lists cloud shadows and godrays as not working |
| [BlurAway VR](https://github.com/rollingrock/Fo4VR-Upscaler) (repo `Fo4VR-Upscaler`) | VR | DLSS and DLAA, with an experimental foveated DLAA |
| [Open Shaders](https://github.com/alandtse/open-shaders) | Skyrim, VR too | The Skyrim fork of Community Shaders |

**First steps:**

1. Map the renderer on VR and flat: each pass, its shaders, targets and buffers, and how VR draws the two eyes. Proven
   facts go into FO4-CommonLib; its rendering bindings are the groundwork.
2. Compare the flat features with VR one by one: present, broken or missing in CSAH VR, and the likely frame time.
3. Pick one or two to build. Candidates by the READMEs: terrain shadows, grass collision, cloud shadows that work.

**Watch out for:**

- The first three projects are GPL-3.0: code taken from them makes the mod GPL too. Facts about the game don't.
- Two shader mods probably conflict: adding features to CSAH VR may be better than a mod of our own.
- Look and frame time in VR need someone in the headset.

## The nearest lights on glass, water and decals in VR

**Idea:** a VR fix for a bug of the engine: a small object that more lights reach than its surface can take keeps the farthest
ones and loses the nearest.

What is known, read in the exes and not yet seen in a game:

- For an object with a bound under 150 units the engine sorts the lights that reach it by their distance as a share of the light's
  radius, the farthest first. A larger object isn't sorted this way.
  `BSShaderPropertyLightData::CreateActiveLightList` (VR 0x28F2150) then takes them from the front until its list is full.
- All four versions do it. How many lights fit beside the sun depends on the surface: glass and other effect surfaces 4, water 6,
  decals 7, and 8 where the direction of the light on a decal is asked for. A surface lit forward keeps 15, but only the first 6 are drawn.
- Solid objects lit in the deferred pass were not seen to use this list. That isn't proven.
- [FO4LightingFixes](https://github.com/doodlum/FO4LightingFixes) (doodlum) fixes it on flat and has no VR addresses. It also fixes a
  second bug, which wasn't checked here: with previs on, an object's light list is thrown away right after it is built.

**First steps:**

1. See it in VR: a glass surface with more than four lights in reach, and which of them its list holds.
2. Choose the lights with the greatest effect where the list is filled, and leave the engine's own list as it is.
3. Check in VR whether previs loses the light lists too.

**Watch out for:** FO4LightingFixes is GPL-3.0, so the code has to be our own. Which lights win can change from frame to frame as the
player moves: look for flicker in the headset.

## Better physics on Fallout 4 and Fallout 4 VR

**Idea:** study how the game steps its physics, then tune the engine that is there. The aim is steadier contacts and
stacks, better ragdolls, and in VR a better feel for held objects.

What is known:

- Both games have Havok 2014.1.0 compiled into the exe, mainly its newer physics engine, `hknp`.
- The exe carries Havok's own type descriptions, with class and member names (`hknpWorldCinfo`, `solverIterations`,
  `solverTau`). FO4-CommonLib has the main `hknp` structures and `hknpWorldCinfo::SetSolverType`, with presets of 2, 4 or
  8 iterations, each soft, medium or hard.
- [Havok](havok.md) has the rest: how the game steps its physics, which settings act while it runs, and the constraints and motors
  a mod can make. The world's solver type, for one, has no effect: the game overwrites it in the first step.
- **[What tuning brings](havok.md#what-tuning-brings) is measured**, in small scenes of the bench's own: a step in every frame takes the
  jitter out of a held object, more iterations steady stacks and joints, and a tau kept at 0.6 stops the engine from undoing a
  shorter step. Fast things don't go through walls in the first place, and a body lying on the ground is calmest as the game has it.

**First steps:**

1. Done: the bench has [a prototype](physics-prototype.md) that takes one step a frame, makes the solver stronger, calms clutter near the
   player, and measures itself. One step a frame costs less than 0.1 ms.
2. Judge it in the headset, by [the checklist](physics-headset-checklist.md). If the gain is real, make a mod of it or give it to ROCK, which
   takes one step a frame already and lacks the solver's part.
3. On flat, High FPS Physics Fix takes one step a frame already. What a mod could add there is the stronger solver.
4. Then softer contacts for what the hands hold.

**Hands that hold and handle things in VR** (not started). What it would take:

- a body for the hand that stops at walls
- a joint of limited strength from the hand to the thing, so that heavy things lag and a blocked one doesn't push through
- the thing grabbed where the hand touches it, with the fingers closed on its surface
- the hand's real speed given to the thing at release

To be tried in the bench with one hand, once the steadier step has been judged in the headset: the joint and the contacts depend on it.

**Later option:** a second, open-source engine such as Jolt beside Havok, for what a mod adds (cloth, hair, hands,
debris), colliding with the game's world.

**Ruled out:**

- Replacing Havok or moving to a newer version. Bethesda's code reads its structures directly, animation, ragdolls,
  character movement and cloth are built on the same version, and the collision data in every mesh is in its format.
