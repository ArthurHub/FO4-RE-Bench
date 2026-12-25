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
