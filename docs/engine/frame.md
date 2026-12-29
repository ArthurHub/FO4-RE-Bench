# How a frame is drawn

[Notation](README.md#notation). Single facts about lights, targets and materials are in [Rendering](rendering.md). What each function takes is in
FO4-CommonLib: `DrawWorld.h`, `BSGraphics.h`, `BSShaderAccumulator.h`, and `BSThread.h` for the thread that draws on VR.

- One function draws the world on every version: `DrawWorld::RenderPreUI`. `DrawWorld::RenderUI` then runs the image space effects and the 3D interface.
- The game is a deferred renderer with a forward part after it.
- VR draws both eyes in one pass, into one target with the eyes side by side.
- VR draws most of the world on a second thread. The stages of `DrawWorld` only queue the work there.

*Read twice* means that two readings of the code, the second without the first at hand, agree. *Read* is one reading. A step without a mark in the
tables is *read*.

## From Main::Swap to the screen

| Step | VR | OG | AE |
| --- | --- | --- | --- |
| `Main::Swap` | `ID 1075087` | `ID 1075087` | 2228913 |
| `Main::DrawWorld_PreRender` sets the callbacks below | 0xD88F90 | 378257 | 2228974 |
| `Main::DrawWorld_And_UI` | `ID 408683` | `ID 408683` | 2228969 |
| `DrawWorld::Begin` | 0x2841530 | 502840 | 2318286 |
| `DrawWorld::RenderPreUI` | 0x284E9E0 | 984743 | 2318321 |
| `DrawWorld::RenderUI` | 0x284ED20, a jump to 0x284E370 | 1130087, then 587723 | 2318322 |
| `Renderer::End` | 0x1D8DAB0 | 700869 | 2276834 |

| Fact, VR only | Known from |
| --- | --- |
| With `Renderer::GetScoped` on, `Main::Swap` runs `DrawWorld_PreRender` and `DrawWorld_And_UI` twice: first for the scope's picture, without stereo, then for the headset. `GetScopePass` is on during the first | *read twice*, `VR 0xD831F0` `+3C9` to `+47E` |
| `Renderer::End` hands render target 4 to the headset: each eye is one `Submit` with its half of the texture | *read twice*, `VR 0x1BABE90`, `VR 0x1BAC170` |

## The passes

In the order of `RenderPreUI`. Numbers of targets are logical ones of `RenderTargetManager`. `a\|b` on VR is `a`, and `b` for the scope's picture.

| Pass | VR | OG | AE | Writes |
| --- | --- | --- | --- | --- |
| `DoUmbraQuery`: what the precomputed visibility shows | 0x2842E60 | 1264353 | in `RenderPreUI` | |
| `LightUpdate` | 0x2841A30 | 102390 | 2318287 | |
| `MainAccumulate`: culling, passes sorted into groups | 0x28430A0 | 718911 | 2318292 | |
| `MainRenderSetup`: binds and clears the G-buffer | 0x2844180 | 339369 | 2318298 | |
| `DeferredPrePass`: depth, then the G-buffer | 0x2844B60 | 56596 | 2318301 | VR 28, 29, 32 to 35; AE 26, 27, 29, 30, 32 |
| Motion vectors | 0x2845110 | 1051891 | in `RenderPreUI` | VR 35\|105; AE 32 |
| `DeferredDecals` | 0x28467F0 | 631771 | 2318311 | the G-buffer |
| Ambient occlusion | 0x2845320 | 39691, HBAO 253972 | 2318306, HBAO 2318304 | VR 40; AE 37 |
| `DeferredLightsImpl` | 0x2846D60 | 1108521 | 2318312 | VR 36\|106, 37\|107; AE 33, 34 |
| `DeferredComposite`: light and albedo become the scene | 0x284BD00 | 728427 | 2318313 | VR 1\|97; AE 2, then 1 |
| `Forward`: sky, effects, water, blended surfaces | 0x284D680 | 656535 | 2318315 | VR 1\|97, 35\|105; AE 1, 32 |
| `Refraction` | 0x284E060 | 1572250 | in `RenderPreUI` | VR 16\|111, then the scene; AE 14 |
| VATS' masks, a callback | `[0x6885CF0]` | `[693228]` | `[2712899]` | |

| Fact | Known from |
| --- | --- |
| The ambient occlusion is two image space effects, 0x46 and 0x47. VR runs them as two jobs, `VR 0x28455A0` and `VR 0x28456E0` | *read twice* |
| `Refraction` draws the first of its two groups only when the frame has drawn into the refraction normals before | *read*, `VR 0x28BD1D0` `+145`; `OG 346618` `+B7`; `AE 2317883` `+7A` |
| The last part of `Forward` draws the pass groups 0x19 (water, when it has any), 0xF, 0x10 and 9, then the blended passes, then group 0x17 | *read*, `VR 0x28BCAD0` |
| A shadow map is no pass of its own: `DeferredLightsImpl` makes each just before the light that needs it | *read* |
| `RenderUI` runs the first image space effects, the local map's callback, the 3D interface's first one, the other effects, then the interface's second one | *read twice*, `VR 0x284E370` `+D0` to `+16A`; OG 587723; AE 2318322 |
| The first person has the depth range 0 to 0.01 and the world 0.01 to 1, so the first person is always in front. With `b1stPersonInWorld` on, both have 0 to 1. The game takes that flag each frame from the variable `bRenderFirstPersonInWorld` of the player's animation graph (standing in power armor leaves it off): a mod that only sets the global loses it at the next frame | *read*, AE 2228974 `0xC38E8A`, `VR 0xD88F90`; `R42/first-person-depth` |

## The callbacks

`DrawWorld_PreRender` sets each again every frame, so a mod wraps the pointer in the frame or hooks the setter.

| Callback | Called | The game puts there |
| --- | --- | --- |
| `SetLandscapeCullFunc` | in `MainAccumulate`, after the scene is sorted into culling groups | an empty function |
| `SetVATSEffectRenderFunc` | last in `RenderPreUI`, with the world's camera | the masks of VATS |
| `SetInterface3DRenderFunc` | between the two ranges of image space effects, with target 1\|97 | the 3D interface |
| `SetInterface3DPostRenderFunc` | after the last effects, with `GetFinalRenderTarget` | the 3D interface's second part |
| `SetAdditional1stPersonFunc` | while the first person's objects are gathered, with their list | the first person's temporary effects |
| `SetLensFlareRenderFunc` | in `Forward`; on VR never | the lens flares |
| `SetFrameStartFuncVR` | first in VR's `Begin`, unless it is null (`VR 0x2841537`) | the headset's pose |

All *read twice* on OG, AE and VR. On NG the setters and their globals were read, not what is put there.

## Two eyes

| Fact | Known from |
| --- | --- |
| Scene targets are twice an eye's width: `BSShaderRenderTargets::Create` doubles it when a byte is set, which is 1 in the file and which nothing changes | *read twice*, `VR 0x28A4A60` `+30`, `VR 0x3926680` |
| A draw is for both eyes when `SetStereoAllowed` and `SetStereo` are both on | *read twice*, `VR 0x1D94780` |
| It is then one instanced draw with two instances, under one viewport | *read*, `VR 0x1D8E7C0` `+11D`, `VR 0x1D9B5D0` |
| How the vertex shader moves an instance to its half | not known: no shader was read |
| Shadow maps and the scope's picture are drawn once, without stereo | *read* |

## Who draws on VR

| Fact | Known from |
| --- | --- |
| `RenderPreUI` unlocks the renderer, its stages push jobs to `RenderSubmissionThread`, and it takes the renderer back after waiting for the last one | *read twice*, `VR 0x284E9E0` `+24B`, `+2AF`, `+2DE`; seen in the running game: 65 jobs a frame outdoors, 22 % of a core |
| It makes nearly all draw calls: 92 % of 1,018 a frame in an empty test cell, 97 % of 4,013 to 4,176 in Sanctuary with a fight going on. Two thirds of its draws are instanced, for both eyes at once. The game thread's 80 to 120 are the interface and the image space effects | `R37/draws-by-thread` |
| The thread locks the renderer, runs jobs until the queue is empty, and unlocks it | *read twice*, `VR 0x28C97F0` |
| `DeferredPrePass` to `Refraction` draw there. `MainRenderSetup`, `RenderUI`, the menus and `Renderer::End` draw on the game thread | *read* |
| Each push takes the thread, not its queue, and has a copy of the code of its own. None takes any function | *read twice* |
| The game's two debug markers for the queue have no caller, and what they push is empty | *read twice*, `VR 0x28BBAD0`, `VR 0x28BBC10` |

So a hook around a stage runs when the work is queued. To draw there, push a job, or hook the start of one that runs there (`HookSites`, the names
ending in `JobStart`). On flat a stage draws where it is called.

`QueueInverseCameraMatrices` inverts each eye's projection for the first person. In the test install that projection has numbers that aren't finite
when its job reads it, in 200 of 200 looks indoors and outdoors, so `inv1stPersonProjMat` is no matrix to use (`R37/submission-jobs`). Given a sound
projection the job gives its inverse. Not known: whether that is so with every headset.

`R37/stage-jobs` never saw the jobs of the ambient occlusion, the ambient lights and the motion vectors run in the test install. The tiled lights' ran in
Diamond City only.

## Stages that can't be hooked on 1.10.984 and later

The compiler put `Refraction` (2318316), `DoUmbraQuery` (2318291), `PrepareSunShadow` (2318297) and `ForwardAlphaImpl` (2318314) into their callers. The
function that is left has no caller (*read*). On 1.10.163 each has its caller.

## The lights of glass, water and decals

| Fact | Known from |
| --- | --- |
| `CreateActiveLightList` puts the sun first and copies the object's lights from the front until its array is full. Effect surfaces, lit forward surfaces, water and decals call it, on every version | *read*; its calls *read twice* on VR |
| Room: 5 for effects, 16 for lit forward surfaces, 7 for water, 8 for a decal | *read*; the decal's *read twice* |
| The parallax shadows of a decal go by the nearest light **with a shadow** that reaches it, out of those 8, or a fixed direction. On an object the distance is from the object's place, not the decal's. A decal of the world takes the scene's first 8 lights with a shadow | *read*, `VR 0x28459A0` `+129`, `+165`, `+1E9`; `AE 2318398` the same |
| Only a node with a radius under 150 units has its lights sorted, the farthest first. A larger one has them in its room's, its portal's or the scene's order | *read*, `VR 0x27A8280` `+2EE`; the order *read twice*, `OG 426179` |
| A list is filled anew between `FenceAllLights` and `RemoveFencedLights`: a light that isn't attached again in between is dropped | *read twice*, `VR 0x28F2060`, `VR 0x28F2070` |
| While the visibility queries run as jobs, each thread notes its changes of light lists. Afterwards all additions are made, then all removals | *read twice*, `OG 1548960`, `AE 2318569`, `VR 0x288ACD0` |
| 1.10.984 and later have the filling from a sorted list inside `UpdateQueuedObjectLightingStart`. The function that is left takes other arguments and has no caller | *read twice*, `AE 2317476` |
| What throws light lists away with previs on | not known |
