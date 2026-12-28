# Glossary

One word for one thing, as these docs, the ledger and the commit messages use it.

| Word | Meaning |
| --- | --- |
| **og, ng, ae, vr** | The four exes, as the tools name them: flat 1.10.163 ("old gen"), flat 1.10.984 ("next gen"), flat 1.11.240 (the current Steam version), and Fallout 4 VR 1.2.72 |
| **Flat** | Fallout 4 without VR, in any version |
| **Runtime** | One of the four game versions, when a mod is loaded in it |
| **Address Library, ID** | A file per game version that maps a number, the ID, to an address in that exe. A mod names the ID, so one DLL works on several versions. VR's file is a CSV and uses the 1.10.163 IDs |
| **RVA** | An address counted from the start of the exe in memory. The tools write it `0x1E60CC0`; on disk the exes are based at `0x140000000` |
| **CL** | FO4-CommonLib, the library the work goes into. Its copy here is `external/FO4-CommonFramework/external/FO4-CommonLib` |
| **The framework** | FO4-CommonFramework, the base the bench and the mods are built on. It carries FO4-CommonLib as a submodule |
| **libxse** | [libxse/commonlibf4](https://github.com/libxse/commonlibf4), the flat-only library the first part of the work ported from |
| **Binding** | A declaration in FO4-CommonLib that reaches something in the exe: a function, a global, a hook site |
| **Marker** | The comment on a binding's line that says how far it is known to work on VR: `// VR: checked`, `// VR: tested`, `// VR: verified` or `// VR: broken (why)` |
| **Checked** | Address and arguments read in the exe, never seen to work in the game. The description may be wrong |
| **Tested** | Seen to work in the running VR game, by a probe that looked at its effect or by a mod. It says nothing about every word of the description. A hook site: its bytes and its place are both proven |
| **Verified** | Tested, and a blind reading agreed with the name, the arguments, the result and the comment |
| **Blind reading** | Somebody reads a function's code without having seen its declaration, and somebody else compares the two |
| **Probe** | A small test in the bench's DLL that runs inside the game and passes, fails or skips |
| **Watch** | A hook a probe writes to record the calls the engine itself makes of a function |
| **By name** | Said of a probe that a full run leaves out, because it leaves the cell, loads a save or can't be undone. It runs only when the run names it (`byName` in the code) |
| **Full run** | Every probe that isn't by name, in one session |
| **devbench** | The mod that lets a tool outside the game drive it, over MCP or HTTP. The bench registers its own tool with it |
| **Slice** | A group of ledger rows done together, by area: `S3` is audio. Probes carry their slice in their ID, `S3/play-then-stop` |
| **Round** | A later batch of work, past the port: `r2` to `r36`. A round is also a slice in the ledger |
| **Draft** | The first half of a round: research and code that hasn't been applied to the trees |
| **Integrate** | The second half: apply the draft, pass the gates, run the probes, commit |
| **Gate** | A check that must exit 0 before a round is committed |
| **Ledger** | [ledger.jsonl](../tools/LibxseSync/ledger.jsonl), one line per item, with its status and evidence |
| **Row** | One line of the ledger |
| **Held** | Said of a change that waits for the owner's decision, because it breaks mods' code or changes what it means |
| **Owner** | The person who owns the bench and FO4-CommonLib and decides on held changes |
| **Sized delete** | The `operator delete(p, size)` a class's destructor calls. Its constant is the class's size |
| **Handle** | The game's 32-bit reference to a placed object, `ObjectRefHandle` |
| **`qasmoke`** | A small test cell of the game with one of everything, the usual place for a run |
| **PDB** | In this repo the community-made file of public symbols for flat 1.11.221, author unknown, whose [list of names](sources.md#the-name-list-for-111221) is used. Not Bethesda's, though the names most likely are |
