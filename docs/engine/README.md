# Engine facts

How the engine of Fallout 4 and Fallout 4 VR behaves where its function names, or common sense, suggest something else. Each fact
says how it is known. FO4-CommonLib's header comments hold the same facts at the binding, and more: these pages are for the
ones that reach across several functions, or that cost a wrong turn.

| Page | Covers |
| --- | --- |
| [Actors and items](actors-and-items.md) | AI, combat, crime, movement, animation, inventory, equipping, magic, character editor |
| [World and references](world-and-references.md) | Handles, references, cells, worldspaces, workshop, power, quests, navigation, plugin data |
| [How a frame is drawn](frame.md) | The passes in their order, the callbacks, the two eyes, the thread that draws on VR |
| [Rendering](rendering.md) | Lights, shadows, targets, textures, meshes, materials, precombines |
| [Menus and input](ui-and-input.md) | Menus, HUD, Pip-Boy, Scaleform, input, sound |
| [Game actions](game-actions.md) | What each button starts, where a mod can stop it, and what to call to start it |
| [Saves, scripts and files](saves-scripts-files.md) | Saves, Papyrus, archives, plugin files, NIF streams |
| [Memory and threads](memory-and-threads.md) | Heaps, containers, handles, and which calls take effect later |
| [VR](vr.md) | What only VR has: headset, wands, world-space UI, differences in the code |
| [Havok](../havok.md) | Physics |

## Notation

| Written | Means |
| --- | --- |
| `OG 401356` | Address Library ID of flat 1.10.163, and of VR unless the text says otherwise |
| `NG 2231181` | ID of 1.10.984, and of 1.11 unless an `AE` ID is given |
| `AE 4484191` | ID that only 1.11 has |
| `ID 12890` | An ID that is the same on 1.10.163 and VR |
| `VR 0x1B70860` | Address in the VR exe, from its base |
| `S12/attack-alarm` | The probe that shows it. Its notes are in [results/](../../results/README.md) |
| *read* | Read from the code only. Nobody has seen it in a running game |
| noted in `R12` probes | A comment in the probe's source says it. The probe's result doesn't show it |

"Both games" is VR 1.2.72 and flat 1.11.240, the two that probes run on.
