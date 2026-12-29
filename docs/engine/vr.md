# Fallout 4 VR

What only VR has, and where its code goes another way. [Notation](README.md#notation).

## Same IDs, other code

VR 1.2.72 was built from the 1.10.163 code with additions. Most functions are the same instruction for instruction. The differences
that matter:

- **Layouts.** Classes with VR additions are larger ([list](../static-analysis.md#layouts)).
- **Vtables** of NetImmerse classes, input users and actors have two or three more slots.
- **Arguments.** `RenderPassArray::Add` and `Replace` take a pass group byte and another order; tiled lighting's `AddLight` is
  another function.
- **Missing.** The workshop's free-build check, `LooksMenu::MoveHead`, and what 1.10.984 and 1.11 added. 15 rendering functions and settings of
  flat have no VR counterpart.
- **The VR Address Library** maps some IDs to the wrong object, above all type descriptors and vtables
  ([type IDs](../static-analysis.md#type-ids-on-vr)).

## Headset and room

| Fact | Known from |
| --- | --- |
| `VRWorldData` holds the room's place and rotation in the world. The eyes are drawn from its rotation, not from `PlayerWorldNode`'s | `R24/headset-rotation` |
| `VRWorldData::GetHmdRotation` (`VR 0x1BA7C60`) gives the headset's rotation in the world. The eyes lie along it with a dot product of 1.0000, along `PlayerWorldNode` with a value that depends on how the player stands in the room (0.99 and 0.82 in one run) | `R24/headset-rotation` |
| `UpdateHmdOffset` (`VR 0x1BA7A80`) runs twice a frame: from `Main::OnIdle`, and from a second update at `VR 0xD8D5B0` | `R10/hmd-offset` |
| `NiCamera` keeps a place and a rotation for each view, filled by `UpdateWorldData` | `R25/names-scene` |
| `BSShaderUtil::SetCameraFOV` doesn't use its angle for the projection on VR: each view has the headset's own, uneven one. The angle only sets the LOD factor | `S14/screen-and-sky` |
| In a VR build `BSGraphics::CameraStateData` holds two eyes | *read*; `R22/render-camera` |
| `ImageSpaceManager`'s effect numbers and members are VR's own | *read*; `R22/render-effects` |
| `PlayerCamera::PopState` gives null while the headset runs, and `TESCamera::SetState` does nothing for null: `StopAutoVanityMode` leaves the camera as it is | *read*, `VR 0x12D0180`, `0x81EFF0` |
| A load reads the save's two fields of view and puts `fDefaultWorldFOV:Display` and `fDefault1stPersonFOV:Display` over them | *read*, `VR 0x12CF4E0`; `R41/actor-effects` |
| `Set1stPerson` and the camera state's push do nothing while the headset runs | `R12`, `R13/actors-camera-pov` |
| `ToggleFreeCameraMode` (`VR 0x12CCBB0`) crashes: never send `tfc` | seen |
| The game's `IVRSystem` and one a mod asks `openvr_api` for can be two objects: compare answers, not pointers | `S19/openvr` |

## Wands and picking

| Fact | Known from |
| --- | --- |
| The wands' hands are in `VRPlayerState::primaryWandHand` and `secondaryWandHand`: 0 left, 1 right | *read*; `S19/openvr` |
| `ViewCaster` exists on both games. The two wand casters are VR's, and their `GetSingleton()` is null on flat | `S19/view-caster` |
| A caster picks the object on its ray 4 or 5 casts after it is placed. A test needs a posed wand | `R10/pick-trace`, `S19/wand-pick` |
| `UpdateVRUI`'s last argument is a bool. A call with a large yaw clamps it to the setting | `R13/actors-update-vrui` |
| A switched-off wand sends no events, and the pause button's press is dropped | `S15/pause-and-resume` |
| `QueueHapticPulse` and `QueueHapticPattern` add to a queue per hand, which the game's own haptics player empties | `R2/vr-haptics` |

## World-space UI

| Fact | Known from |
| --- | --- |
| The HUD's parts are models in the world, `WS...` classes. The three seated ones are made only in seated play | `S19/world-space-ui`, `D/vr-seated` |
| On VR `DrawWorld::RenderUI` (`VR 0x284ED20`) is only a jump to `VR 0x284E370`, where its code is | *read* |
| `Interface3D::Renderer` has a fourth camera, "UI Camera (World Space UI)" | `R8/renderer-layout` |
| `WSScopeModel` has functions of its own for the scope's housing and visibility | `R15/mods-scope-model` |
| `BSShaderUtil::RenderScene` takes an object more on VR, a `SceneRenderState` made on the stack from the camera and the accumulator (`VR 0x2812BE0`). The interface's renderer passes one through its own steps too | *read*; `R30/watch-calls` |
| The V.A.T.S. playback is mode 2 on VR (`kPlaybackVR`), 1 on flat. `VATS::SetMode` only stores a 1 on VR (`VR 0x1064F60`; the game passes 2 at `VR 0xBEEAAE`) | *read* |
| `HUDQuickContainerDataModel::SelectNext` and `SelectPrevious` take the hand whose controller ticks, 3 for none | *read* |

## Settings

VR's own render settings, its shadow splits among them, are in `VRRenderSettings` (called `VRShadowSystem` until r22). A game setting's
object holds its own name, which is how VRAddressCheck proves the ones in `VRSettings.h` (`S19/vr-settings`).
