# Rendering

[Notation](README.md#notation). The order of the passes and who draws them is in [How a frame is drawn](frame.md). VR's own rendering is in [VR](vr.md).

## The frame

| Fact | Known from |
| --- | --- |
| On VR a second thread draws most of the world: a hook around a later stage of `DrawWorld::RenderPreUI` runs when its work is queued, not when it is drawn. On flat the stages draw where they are called ([who draws](frame.md#who-draws-on-vr)) | *read*; on VR the thread was seen at work, 65 jobs a frame outdoors |
| `SetCurrentViewportDefault` sets only the viewport. The targets reach Direct3D at the next draw | `D/draw-targets` |
| `UI::BeginRender`, `Renderer::Begin`, `End` and `ResetZPrePass` each run about once a frame, on their singleton | `D/watch-frame`, `D/watch-ui`; the last `R13/render-interface3d-passes` |
| `Interface3D`'s renderers each have a scene of their own, and the engine processes that scene's queued lights and depth pass too | `R13/render-interface3d-passes` |
| `BSScaleformRenderer::DisplayMovie` takes a display handle, not a movie | *read*; `D/watch-scaleform` |
| A lost device in the middle of a frame, or `NiTexture::Create` by path outside the loader, crashes the game | the Crashy probes `D/scaleform-lost-device`, `D/texture-create-path`, which leave no result; both games |

## Lights and shadows

| Fact | Known from |
| --- | --- |
| The scene drops a queued light whose `NiLight` nobody else holds, and a second light around the same `NiLight`. A mod keeps its own reference | `R22/own-light`, `R21/rest-placed-light` |
| `ShadowSceneNode::SetSunLight` (`OG 803964`) deletes the light the frame draws with. Only watch it | *read*, r21 |
| A `NiPointLight`'s constructor doesn't set its three flicker phases. A light a mod makes must set them, or it can hold garbage and never flicker | *read*; `R25/names-animated` |
| `BSLight` types 5 and 6 test a point against the light's volume: `GetLuminanceAtPoint` is 0 outside | noted in `ogonly/light`, whose result has a light of type 2 |
| `GetSilhouetteRenderPass` returns the debug pass list, not one pass | *read* on the exes; `R12/r9-render-objects` |
| `RenderPassArray::Add` appends at the end. On VR it takes a pass group byte after the technique (`VR 0x278E4F0`) | `R12/r9-render-objects`; *read* |
| `BSShaderAccumulator::RenderBatchesInOrder` takes the accumulator, a pass list and the alpha flag, nothing more. Flat only: VR has no such function | *read* |
| A render pass in a list can have no shader | FO4-CommonLib commit ab53bcbe |
| The lights of a surface that is drawn forward, and what each kind has room for, are in [How a frame is drawn](frame.md#the-lights-of-glass-water-and-decals): the farthest come first, so where there is room for fewer the nearest are lost ([an idea](../IDEAS.md#the-nearest-lights-on-glass-water-and-decals-in-vr)) | *read*, r33: `OG 1311210`, `OG 426179`, `VR 0x27EEAF0`, `VR 0x27A8280`, `VR 0x28F2150` |
| `DrawWorld::GetWorldLightDirForDecal` looks at lights with a shadow only. Every other light leaves the parallax shadows of a decal alone, and without one in reach the answer is a zero vector | *read*, r37: `VR 0x28459A0` `+1E9`, `AE 2318398` `+1E9`; `R37/light-list-calls`; `BSLight::IsShadowLight` is slot 3 |
| `UpdateQueuedObjectLighting` leaves out lights with a shadow: such a light goes out of the object's list. A directional light always goes in, without the test of its distance | *read*, r37: `VR 0x27F14B0` `+2A6`, `+2C5`; `AE 2317509` `+2E6`, `+303` |
| `CreateActiveLightList` puts one light first that isn't of the object's: the scene's `sunLight`, or `directionalShadowLight` when its last argument is true | *read*, r33; `R4/scene-world` |
| Flat's `BSDFTiledLighting::AddLight` isn't VR's: VR has its own, with other arguments (`VR 0x2889940`) | *read*, r22 |
| The sun can give a few objects a shadow map of their own. `DrawWorld::SetSunShadowFocusTarget` hands one out, up to `iMaxFocusShadows:Display`, or `iMaxFocusShadowsDialogue:Display` when its flag is true, at most 4 each. Nothing takes a single one back: `ClearSunShadowFocusTargets` ends them all. VR refuses while `bVrAllowFocusShadows:VRDisplay` is off | *read*, `VR 0x284F130`, `VR 0x284F210`, AE 2318368, 2318369; `R42/sun-focus` |

## The shadow state

The renderer keeps what Direct3D is to have in `RendererShadowState`, one for each context. Setting a member and its bit in the dirty flags is
enough: the next draw hands on what is marked and clears the marks. A member set without its bit isn't handed on. A mod that calls Direct3D
itself has to put back what it changed or mark it: the engine's functions, such as `SetCurrentDepthStencilTarget`, compare with this copy and mark
nothing when it has the value already (*read*, r33; `R33c/shadow-state` shows it for five members).

`SetDirtyStates` for the output only hands on what is marked and leaves the marks (`R39/render-effects`). On 1.11.240 `RendererData::shadowState` isn't a pointer to use:
the exe fills it before there is a context, so it holds 0x1B70. `GetCurrentContext()` has the state on every version.

FO4VR hands on nothing when the state is the same as the one it handed on last, a copy it keeps at +0x2610 of the context (*read*, `VR 0x1D9B5D0` `+B7`,
`VR 0x1DA68E0`): a Direct3D call of a mod's own stays in force until something in the state changes. Now and then the game asks for a viewport with
depths of 0.1 to 50,000, a camera's near and far distance, and Direct3D keeps 0 to 0 (`R39/render-effects`).

## Textures and targets

| Fact | Known from |
| --- | --- |
| Byte 0x3E of a texture is a mip level | *read*, r14 |
| `Create3DTextureFrom2D` keeps only the view | `Sweep` file probes |
| Releasing a cube target frees the view and leaves the pointer | `Sweep`, `R13/render-cubemap` |
| Archives of textures don't open as resource streams. A probe writes a `.dds` of its own | `D/texture-stream` |
| Both games keep every render target of a fixed size acquired: a mod finds no free one | `S21/render-targets` |
| `CopyRenderTargetToClipboard` frees its own copy: read the clipboard's newer format | `R13/render-clipboard` |
| The free `CreateStreamingDDSTexture` makes a texture without its pixels and says which chunks of the file to read. Where degrading is allowed, a flat texture from 512 pixels on starts at a later chunk: the largest mips stay out | *read*, AE 2277293; `R42/looks-effects` |
| Most vertex buffers are a part of one large buffer that many share (`heapAllocated`). Releasing one gives its part back, and the Direct3D object stays | *read*; `R43/resource-release` |

## Meshes, materials, nodes

| Fact | Known from |
| --- | --- |
| The descriptor of a vertex format holds the size in dwords in its second hexadecimal digit: a dynamic shape's buffer is `((desc >> 2) & 0x3C) * vertices` bytes | `R12/r9-render-objects` |
| `SetExternalEmittanceRecurse` (`OG 591313`) frees a colour the shader owned. Putting the old pointer back frees it twice | `R21/rest-shaders` |
| `BSSkin::Instance` has two arrays, bones and world transforms. What looked like a bone count is the array's capacity | *read*; `R21/render-skin` |
| In a skin a null bone means the bone lives in the flattened tree. A clone gets the tree's node or the skeleton | `R26` probes |
| `DrawParticleShaderTriShape` reads the current vertex shader, which is null outside a particle draw | *read*; `R13/render-particle-draw` |
| `BSTempEffectParticle::Spawn` (`OG 1201446`) gives null for a path without a file. Its flag 4 takes the lifetime from the model | `R21/rest-particle` |
| `BSFadeNode` loaded by a plain `NiStream` comes out as a `NiNode`. Cloning keeps the class | noted in `R4` probes |
| `ToggleMotionBlurRecurse` does nothing in the shipped game | `R9` probes |
| `ModelLoader::LoadAddons` only fills the cache | *read*, r21 |
| `NiNode(n)` with n above 0 needs its children's storage from the game's heap, with the element count in the 8 bytes before it | `S22/node-children` |
| `BSCuller` tests four objects at once and keeps their bounds that way: the x of all four, their y, their z, then the radii. It tests a group again unless the pass before decided each of the four | *read*, `VR 0x1D4BBD8`, AE `0x17DF2B6`; `R43/own-values` |

## Sky, trees and cameras

| Fact | Known from |
| --- | --- |
| Fallout 4's sky has one moon only, `secunda` | `S14/screen-and-sky` |
| A weather's precipitation fade scale can be over 1: 20 for rain | noted in `R25/names-animated` |
| Trees placed as statics aren't trees: `Fallout4.esm` has one tree record, and `SetTreesEnabled` doesn't change the rest | a mod's test on VR |
| `NiCamera::ViewPointToRay` takes view-plane coordinates with the middle at (0, 0) | `S14/frustum-and-screen` |
| A camera placed by hand needs `UpdateWorldData` after `SetViewFrustum`, before `WorldPtToScreenPt3` | `S14/frustum-and-screen` |
| `NiCamera::WorldPtToScreenPt3` answers true for a point behind the camera too, and gives the place it would have as far ahead. Check the side first, by the sign of `GetWorldToCam()[3]` times the point | `S14/frustum-and-screen`, both games |
| Camera pointers the renderer keeps hold no reference and can be stale | *read*, r22 |
| `TestParabolicCulling` gives 0, 1 or 3 | `R26/calls-render-maths` |
| Rain and snow are one geometry with a `BSEffectShaderProperty`. Its emitter keeps a box of particles that is drawn several times around the camera: 1000 to 1200 units wide, 40 times at most | `R30/calls-precipitation` |
