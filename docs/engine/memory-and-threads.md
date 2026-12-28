# Memory and threads

[Notation](README.md#notation).

## Calls that take effect later

The most common surprise. These return at once and do their work on a later frame or another thread, also when the main thread
calls them:

| Call | When it lands |
| --- | --- |
| `Actor::CombatHit`, `Actor::HitMe` | Some frames later, through the task queue |
| `TESObjectREFR::Disable` on an actor | The next frame. On other references at once |
| `Actor::RemovePerk`, a cast spell's effect | The next frame |
| `Console::ExecuteCommand` | A later frame |
| `MenuControls::ForcePauseGame` | A few frames, through a button press |
| Every `TaskQueueInterface::Queue...` | When the queue is unpacked |
| `ContainerMenu::TakeAllItems`, `Workshop::DeleteWorkshopItem` | The next frames |
| Waking a Havok body | Some frames later |
| Velocity and position setters of `hknpBSWorld` inside a step | At the next commit ([Havok](../havok.md#changing-bodies)) |
| Texture uploads | On the resource thread |

A probe waits for the effect with a frame limit. Checking at once is wrong in either direction.

## Threads

| Fact | Known from |
| --- | --- |
| During play the game thread also draws. Skinned 3D is attached on other threads | `D`, `R15a` probes |
| On VR, `UI::ProcessMessages` and the HUD's level-up callback run on another thread than the bench's frame | `R16a/ui-process-messages`, `R16a/ui-level-up` |
| Havok's callbacks run on the physics' threads. Don't change bodies in them | [Havok](../havok.md#changing-bodies) |
| A thread that touches Havok needs `hkMemorySystem::ThreadInit` first and `ThreadQuit` at the end | *read*, r28 |
| `BSThread::CallThreadProc` ends its thread's records: only call it on a thread of its own | `R14/misc-mem-thread` |
| A thread created at plugin load starts only after the loader is done. Waiting for it there is a deadlock | `R16a` load probes |
| Addictol raises threads of below-normal priority on the 1.11.240 install | `R4` probes |
| `CheckForNewPackage` can be called with a null actor | `R15a/vrmods-watch` |

## Heaps

| Fact | Known from |
| --- | --- |
| The game's own allocator is `MemoryManager`, with small-block pools and heaps, and `ScrapHeap` per thread. Buffout 4 on VR and Addictol on 1.11.240 replace them, and Havok's too | `D/scrap-heap`, `S29/random-memory-locks` |
| Never ask `MemoryManager::Size` about a block of theirs: it corrupts the heap | seen in r21 |
| `MemoryHeap::DecommitPages` on 1.10.163 and VR masks the address in 32 bits, so above 4 GB it gives nothing back. Fixed by Bethesda in 1.10.984 | *read*, r15 |
| An engine array's storage has its element count in the 8 bytes before it (`NiTObjectArray`) | `S22/node-children` |
| An empty `BSTSmallArray` starts inline: the top bit of its first dword is set. Zeroed, the engine reads through null when it grows | `S17a` probes |
| Render data for `AppendShaderFXInfos` needs 16-byte aligned arrays | *read*, r7 |
| `hkArray` grows by `ReserveMore` with the size, not with the capacity | *read*, S25 |
| An empty hash map's sentinel is `0xDEADBEEF` | `audit` probes |
| `NiTArray::size()` is how many places are filled, not where they end: `CombatManager::groups` has empty ones between them. Walk to `capacity()` | `R23/watch-calls` |
| `ExtraFXPickNodes::nodes` aren't counted and outlive the actor's 3D: 14 of 18 were freed memory. Look one up in the 3D before using it | `R32/layouts-extra-rest` |

### A free list that runs in a circle

A block freed twice puts the allocator's free list in a circle. Nothing happens until the list is walked: then the game hangs with
one thread busy, minutes later and far from the cause. One hang on VR was that ([the emittance colour](rendering.md#meshes-materials-nodes)). After adding a probe that hands engine memory
back, look at a longer session on VR.

## Handles and references

| Fact | Known from |
| --- | --- |
| The engine's handle class has a copy constructor, so it is passed by address: declare `const ObjectRefHandle&` | [static analysis](../static-analysis.md#classes-by-value) |
| 1.10.984 and later reach the handle table through a pointer (`NG 2688744`, `AE 4796008`), 1.10.163 and VR hold the table itself | `S28/player-reference` |
| A binding for something that lost its ID stops the game with a box when it is *called*. Its `address()` is 0 without a box | *read*; r19 |
