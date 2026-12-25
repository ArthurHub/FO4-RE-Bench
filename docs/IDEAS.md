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
| [Open Shaders](https://github.com/alandtse/open-shaders) | Skyrim, VR too | The Skyrim fork of Community Shaders; a clone is in the Modding-Reference library |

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
  8 iterations, each soft, medium or hard. Many other Havok classes there have no named fields yet.

**First steps:**

1. Read what the game uses on VR and flat: solver preset, steps per frame, contact and friction settings.
2. Find which of them can change safely while the game runs.
3. Measure stability and frame time with a few settings: stacked objects, thrown items, ragdolls.
4. Judge the best one in the headset. If the gain is real: a small mod, or help for ROCK.

**Later option:** a second, open-source engine such as Jolt beside Havok, for what a mod adds (cloth, hair, hands,
debris), colliding with the game's world.

**Ruled out:**

- Replacing Havok or moving to a newer version. Bethesda's code reads its structures directly, animation, ragdolls,
  character movement and cloth are built on the same version, and the collision data in every mesh is in its format.
- Using the free Havok "PC XS" SDK as a source. Its physics is the older Physics 2012, not `hknp`, and its licence forbids
  disclosure, reverse engineering and derived works. Nothing from it goes into FO4-CommonLib or this repo.
