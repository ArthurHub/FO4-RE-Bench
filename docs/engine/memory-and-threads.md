# Memory and threads

[Notation](README.md#notation).

## Calls that take effect later

The most common surprise. These return at once and do their work on a later frame or another thread, also when the main thread
calls them:

| Call | When it lands |
| --- | --- |
| `Actor::CombatHit`, `Actor::HitMe` | By the next frame, through the task queue |
| `TESObjectREFR::Disable` on an actor | The next frame. On other references at once |
| `Actor::RemovePerk`, a cast spell's effect | The next frame |
| `Console::ExecuteCommand` | A later frame |
| `MenuControls::ForcePauseGame` | A few frames, through a button press |
| Every `TaskQueueInterface::Queue...` | When the queue is unpacked |
| `ContainerMenu::TakeAllItems`, `Workshop::DeleteWorkshopItem` | The next frames |
| `bhkWorld::UpdatePosition` | At the next `Update` of each body's node |
| Waking a Havok body | Some frames later |
| Velocity and position setters of `hknpBSWorld` inside a step | At the next commit ([Havok](../havok.md#changing-bodies)) |
| Texture uploads | On the resource thread |

A probe waits for the effect with a frame limit. Checking at once is wrong in either direction.

## Threads

| Fact | Known from |
| --- | --- |
| During play the game thread also draws, and on VR a second one beside it ([Rendering](rendering.md)). Skinned 3D is attached on other threads | `D`, `R15a` probes |
| `UI::ProcessMessages` and the HUD's level-up callback run on another thread than the bench's frame, on both games | `R16a/ui-process-messages`, `R16a/ui-level-up` |
| Havok's callbacks run on the physics' threads. Don't change bodies in them | [Havok](../havok.md#changing-bodies) |
| A thread that touches Havok needs `hkMemorySystem::ThreadInit` first and `ThreadQuit` at the end | *read*, r28 |
| `BSThread::CallThreadProc` ends its thread's records: only call it on a thread of its own | `R14/misc-mem-thread` |
| A thread created at plugin load starts only after the loader is done. Waiting for it there is a deadlock | `R16a` load probes |
| On the 1.11.240 install a thread that is set to below-normal priority ends up at normal. On VR it stays below. Most likely Addictol raises it | `R4/core-threads` |
| `CheckForNewPackage` can be called with a null actor | `R15a/vrmods-watch` |

## Heaps

| Fact | Known from |
| --- | --- |
| The game's own allocator is `MemoryManager`, with small-block pools and heaps, and `ScrapHeap` per thread. Buffout 4 on VR and Addictol on 1.11.240 replace them, and Havok's too | `D/scrap-heap`, `S29/random-memory-locks` |
| `BSTScrapSet` is a tree on the thread's scrap heap: 0x20 bytes, with nodes of six keys and seven nodes below. Its keys are compared as unsigned numbers of 8 bytes, and the insert takes the key by reference | *read*, `VR 0x68110`, `AE 2195522`; `R46/own-workshop` |
| The game's global `new` and `delete` are the memory manager's plain heap, that of `RE::malloc` and `RE::free`. What it makes with an alignment it frees with the same flag; the flag matters only for a block in none of its heaps | *read*, `VR 0x26C5F3C` and the classes below; `R45/last-references` |
| Script structs, stacks and their pages, event relays, timers, distance events, the fragments of quests, scenes and packages, `VATSCommand`, `BipedAnim`, `FaceGenData` and `BSConnectPoint::Parent` are counted and have no virtual destructor: whoever lets the last reference go frees them, a mod too. They are on that heap | *read*, `VR 1466234`, `VR 1143919`, `VR 77619`, `VR 1494601`; `R45/last-references` |
| A script stack that ends pops the frames it has left, a `BipedAnim` takes its parts off the 3D, a `FaceGenData` lets the entry of its hair texture go | *read*, `VR 1325300`, `VR 1494601`, `VR 481807`; the stack: `R45/last-references` |
| A `VATSCommand` can hold a reference to itself, in its hit's data. The game's release sees that: when the self reference and the caller's are the last two, it takes both. FO4-CommonLib's doesn't ([open](../open-work.md#other-things-owed)) | *read*, `VR 77619`, `AE 2236874` |
| Havok's classes with a virtual destructor are freed to Havok's heap, through the thread's `hkMemoryRouter` | *read*; `R45/last-references` |
| Never ask `MemoryManager::Size` about a block of theirs: it corrupts the heap | seen in r21 |
| `MemoryHeap::DecommitPages` on 1.10.163 and VR masks the address in 32 bits, so above 4 GB it gives nothing back. Fixed by Bethesda in 1.10.984 | *read*, r15 |
| An engine array's storage has its element count in the 8 bytes before it (`NiTObjectArray`) | `S22/node-children` |
| An empty `BSTSmallArray` starts inline: the top bit of its first dword is set. Zeroed, the engine reads through null when it grows | noted in `S17a` probes |
| Render data for `AppendShaderFXInfos` needs 16-byte aligned arrays | *read*, r7 |
| `hkArray` grows by `ReserveMore` with the size, not with the capacity | *read*, S25 |
| An empty hash map's sentinel is `0xDEADBEEF` | `audit` probes |
| `NiTArray::size()` is how many places are filled, not where they end: `CombatManager::groups` has empty ones between them. Walk to `capacity()` | noted in `R23/watch-calls` |
| `ExtraFXPickNodes::nodes` aren't counted and can outlive the actor's 3D. Look one up in the 3D before using it | noted in `R32/layouts-extra-rest` |

### A free list that runs in a circle

A block freed twice puts the allocator's free list in a circle. Nothing happens until the list is walked: then the game hangs with
one thread busy, minutes later and far from the cause. One hang on VR was that ([the emittance colour](rendering.md#meshes-materials-nodes)). After adding a probe that hands engine memory
back, look at a longer session on VR.

## Handles and references

| Fact | Known from |
| --- | --- |
| The engine's handle class has a copy constructor, so it is passed by address: declare `const ObjectRefHandle&` | [static analysis](../static-analysis.md#classes-by-value) |
| 1.10.984 and later reach the handle table through a pointer (`NG 2688744`, `AE 4796008`), 1.10.163 and VR hold the table itself | `S28/player-reference` |
| Any use of a binding for something the running game lacks (a call, `get()`, `*`, `->`, a write) stops the game with a box that names the binding. `address()` is 0 without a box | FO4-CommonLib's unit tests |
