# FO4-RE-Bench documentation

What was done with this bench, how it is done, what was learned about the engine, and how to go on. To understand it you need only
this repo and its submodules; to run the tools, also the files and public repos that [inputs/](../inputs/README.md) names.

**In one paragraph:** Fallout 4 VR and flat Fallout 4 ship without symbols. FO4-CommonLib declares the game's functions
and classes in C++, so that a mod can use them. The bench finds what FO4-CommonLib lacks or has wrong, checks each item
in the game's exes with static tools, then tests what it can in the running game with small test programs called probes. A
ledger records every item, its state and its evidence.

## Which page to read

| Page | Read it to |
| --- | --- |
| [Overview and history](overview.md) | Know the goal, what exists now, and what each round of work added and corrected |
| [Method](method.md) | Know what counts as proof, run a round, run the gates and read a failure |
| [Static analysis](static-analysis.md) | Find a function on another game version, read a signature, a layout, a vtable or a hook site |
| [Writing into FO4-CommonLib](writing-bindings.md) | Add or change a binding: forms, markers, layouts, breaking changes |
| [Probes](probes.md) | Write a probe, or find out why one fails |
| [Running the games](running-games.md) | Launch, drive and stop a game, read a crash, and know what never to send |
| [Engine facts](engine/README.md) | Look up how the engine behaves, by area |
| [Havok](havok.md) | Work with the physics: worlds, stepping, tuning, constraints, reflection data |
| [The physics prototype](physics-prototype.md) | Try other physics steps and a stronger solver in the running game, and see what they bring and cost. [A checklist](physics-headset-checklist.md) for judging it in the headset |
| [Game actions](engine/game-actions.md) and [their design](game-actions-design.md) | Block or start what a button does (a jump, VATS, the pause menu) without touching the input. The framework's [`core/actions/`](../external/FO4-CommonFramework/src/core/actions/README.md) does it, and there is [a checklist](game-actions-headset-checklist.md) for the headset |
| [Decisions](decisions.md) | Know what was decided and what that rules out, before proposing the opposite |
| [Sources](sources.md) | Know where facts came from, what to distrust, and what may not be copied |
| [Open work](open-work.md) | Pick something to do |
| [Ideas](IDEAS.md) | Bigger pieces of work that aren't planned |
| [Glossary](glossary.md) | Look up a word used here |

The tools have their own pages: [LibxseSync](../tools/LibxseSync/README.md) (the comparison and the ledger),
[IDMatch](../tools/IDMatch/README.md) (the same function in two exes),
[VRLayoutCheck](../tools/VRLayoutCheck/README.md) (layouts, vtables, signatures),
[ModREIndex](../tools/ModREIndex/README.md) (what the VR mods hard-code), [Disasm](../tools/Disasm/README.md) (the exes' code),
[DecompIndex](../tools/DecompIndex/README.md) (names, layouts and callers from a decompilation of 1.10.163),
[ClassSizes](../tools/ClassSizes/README.md) (how large a class is on each exe, and what proves it),
[HavokReflection](../tools/HavokReflection/README.md) (Havok's own description of its classes),
[SiteCheck](../tools/SiteCheck/README.md) (every hook and patch site against the exes),
[NeighbourCheck](../tools/NeighbourCheck/README.md) (VR addresses that are one place beside the right one),
[ReturnCheck](../tools/ReturnCheck/README.md) (results and arguments the code doesn't have),
[Gates](../tools/Gates/README.md) (all checks in one command), [ProbePlan](../tools/ProbePlan/README.md) (the probes a change needs), [RoundClose](../tools/RoundClose/README.md) (markers and ledger rows at a
round's end), [LibraryStats](../tools/LibraryStats/README.md) (the numbers of FO4-CommonLib's README) and [CopyCheck](../tools/CopyCheck/README.md) (text shared with a source that must not be copied). [CLAUDE.md](../CLAUDE.md) has the rules in
short form; an AI agent reads it first.

**By reader:**

- *Coming back after months:* [overview](overview.md), then [open work](open-work.md).
- *Adding one binding to FO4-CommonLib:* [static analysis](static-analysis.md), [writing](writing-bindings.md),
  [probes](probes.md).
- *Continuing a round:* [method](method.md), then the ledger rows of its slice.
- *Writing a mod, only looking for facts:* [engine facts](engine/README.md) and [Havok](havok.md).

## The first hour

The path ends with a function read in all four exes and one binding found from its header to its proof. No game has to
run.

1. **Set up** as the [README](../README.md#setup) says, until this prints `PASSED`:

   ```sh
   py -3 tools/setup_inputs.py
   ```

   The game exes and the Address Library files aren't in git: the script says where each one comes from. You need your
   own copies of the games.

2. **Read** the [glossary](glossary.md) and [what counts as proof](method.md#levels-of-proof). Ten minutes.

3. **See the state of the work.** The last line is `PASSED`, the table above it has every slice:

   ```sh
   python tools/LibxseSync/libxse_sync.py check
   ```

4. **Find a function on another version.** The first run disassembles the exes, about 8 seconds each:

   ```sh
   py -3.13 tools/IDMatch/id_match.py match --from og --to vr 384073
   ```

   `384073` is `BSSoundHandle::Play`'s ID on 1.10.163. The answer has its VR address and what supports the pair.

5. **Read a class** field by field, flat beside VR (needs Visual Studio and one configured build):

   ```sh
   py -3.13 tools/VRLayoutCheck/layout_check.py show PlayerCamera
   ```

6. **Follow one item from end to end.** Search the ledger for `BSSoundHandle::Play`
   (`grep '"name":"BSSoundHandle::Play"' tools/LibxseSync/ledger.jsonl`): the row names the header, the IDs, the marker
   and the probes. Open the probe it names in [src/core/probes/](../src/core/probes/), and its outcome in
   [results/](../results/README.md).

7. **Pick something** from [open work](open-work.md).

With a game installed, the next step is a run of the bench's own probe: [running the games](running-games.md) says how.
