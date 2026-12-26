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

1. A small mod that takes one step a frame of the frame's length (two when a frame is longer than 1/60 s), with 8 iterations and tau
   0.6, and stays off where High FPS Physics Fix or ROCK change the same place.
2. Measure what a step costs in the game's own world, full of clutter, on both games.
3. Judge it in the headset: a pile of clutter, a mug held against a wall, a body on stairs. If the gain is real, release it or give it
   to ROCK.
4. Then stabilization for clutter near the player, and softer contacts for what the hands hold.

**Later option:** a second, open-source engine such as Jolt beside Havok, for what a mod adds (cloth, hair, hands,
debris), colliding with the game's world.

**Ruled out:**

- Replacing Havok or moving to a newer version. Bethesda's code reads its structures directly, animation, ragdolls,
  character movement and cloth are built on the same version, and the collision data in every mesh is in its format.
