# CLAUDE.md

FO4-RE-Bench is a C++23 F4SE plugin built on the [FO4 Common Framework](external/FO4-CommonFramework/README.md) that hosts
reverse-engineering tools and runtime probes for FO4-CommonLib, on Fallout 4 VR and flat Fallout 4. The repo is public; the mod
isn't released: no package, not for players.

**Read first:** [docs/README.md](docs/README.md) is the index. [Method](docs/method.md) has the rounds, the gates and what counts
as proof; [decisions](docs/decisions.md) what is settled; [open work](docs/open-work.md) what isn't done. Before proposing an engine
fact look in [docs/engine/](docs/engine/README.md) and [Havok](docs/havok.md). When a task changes what a page says, change the
page with it.

**Public repo:** nothing private goes into a file, a ledger row, a result or a commit message: no user name, e-mail, home folder or
other path of one machine. No text or code is copied from mods, middleware (Havok, Scaleform) or articles ([sources](docs/sources.md#what-may-be-copied)).

## Build and test

```bash
cmake --preset custom                                     # VR (REBenchFO4VR) into build/, copies the DLL to the game
cmake --build --preset custom-debug                       # or custom-release / custom-tracy
cmake --preset custom-flat                                # flat (REBenchFO4: 1.10.163, 1.10.984, 1.11.240) into build-flat/
cmake --build --preset custom-flat-debug
ctest --test-dir build -C Debug --output-on-failure       # the unit tests
```

- **Names per runtime**, set in `CMakeLists.txt` from `F4CF_RUNTIME`: VR `REBenchFO4VR` / "RE Bench FO4 VR", devbench
  tool `rebenchfo4vr`; flat `REBenchFO4` / "RE Bench FO4", tool `rebenchfo4`. Neither build defines `FALLOUT_CROSS_VR`.
- **Copy to the game:** `CMakeUserPresets.json` (git-ignored, from `CMakeUserPresets.json.template`) defines `custom`
  and `custom-flat`; each build copies the DLL and PDB to `<path>/F4SE/Plugins/` of every `COPY_PLUGIN_BASE_PATH`.
  The bench has no game data and no release package.
- **Unit tests:** Catch2, listed in [tests/CMakeLists.txt](tests/CMakeLists.txt) ([guide](external/FO4-CommonFramework/docs/mod-tests.md)).
  `tests/<area>/` is plain std; `tests/linked/<area>/` links the framework but has no game.
- **Tool tests:** `py -3.13 -m unittest` from the repo's root (or `pytest`, or VS Code's Testing view) runs every tool's.
  `tools/`, each tool in it and each `tools/<Tool>/tests/` are packages (an `__init__.py` in each): modules are imported
  as `tools.<Tool>.<module>`, because VS Code always discovers from the repo's root. Each tool's `test_baseline.py`
  reproduces known findings and counts at fixed commits; IDMatch's and VRLayoutCheck's take the longest and need
  `tools/IDMatch/cache/`, which the tools fill on their first run.
- **Before a change is done:** [tools/Gates/](tools/Gates/README.md) runs the checks it has to pass ([which ones](docs/method.md#the-static-gates)).
- After editing, `pre-commit run --files <changed files>` formats and runs the repo's checks.
- **Flow:** commit once the static gates pass, marked `checked`; test in batches, only the new and touched probes; a full run only
  before a push. Fix a batch's failures together, and after two passes put the rest in open work
  ([keeping it moving](docs/method.md#keeping-it-moving)).

## Submodules and branches

`external/FO4-CommonFramework` holds `external/FO4-CommonLib` as its own submodule. The framework is on its branch `dev`, the
library on `master`, and work goes straight there. The work is written in that FO4-CommonLib copy, so what is written is what the bench builds and tests.
Leave `F4VR_COMMON_FRAMEWORK_PATH` empty in the presets, so that the bench builds this copy. Don't push either branch without asking. A breaking
change to FO4-CommonLib needs the owner's yes first, and goes into the library's `CHANGELOG.md`
([breaking changes](docs/writing-bindings.md#breaking-changes)). For a big piece of work ask first whether it gets a branch of its own.

## Layout

| Path | What |
| --- | --- |
| [docs/](docs/README.md) | The documentation: history, method, engine facts, decisions, open work |
| [src/REBench.h](src/REBench.h) / [.cpp](src/REBench.cpp) | The mod class (`g_reBench`), the F4SE entry points, the devbench tool's actions |
| [src/Config.h](src/Config.h) / [.cpp](src/Config.cpp) | The config through `ConfigBase` (`g_config`); [data/config/REBenchFO4.toml](data/config/REBenchFO4.toml), one file for both games, main section `[Main]` |
| `src/core/`, `src/vr/`, `src/flat/` | Code for both games, VR-only and flat-only; `CMakeLists.txt` leaves the other game's folder out of a build |
| [src/core/probe/](src/core/probe/) | The probe model. Plain std, unit tested: `Probe.h` (safety, kind, `Step`, `Context`, `REBENCH_PROBE`), `Registry` (and `select`), `Plan` (reads a plan's text), `Runner` (one step a frame, needs, set-up steps, frame budget, crash trail), `AtomicFile` (a temp file renamed over the old one), `UserText` (takes the Windows user out of a text), `EffectTally` (what a watched function's calls changed). Game side: `ProbeTool` (the devbench actions `list`, `run`, `results`; the needs; the trail in the log; the results file, merged after each probe) |
| `src/core/probes/`, `src/vr/probes/` | The probes, one file per batch: `S<n>Probes.cpp` for the libxse slices, `R<n>Probes[_<area>].cpp` and `R<n>[<letter>]_<group>.cpp` for the rounds past libxse, `SweepProbes_<area>.cpp` for bindings that were only `checked`, `SmallProbes.cpp`, `AuditProbes.cpp`, `Audit2_<area>.cpp`, `Audit3_<area>.cpp`, `OgOnlyProbes.cpp`; `BenchProbes.cpp` holds the bench's own |
| [plans/](docs/probes.md#plans) | Ordered lists of set-up steps and probes, read at each run: `full`, `own`, `scenes`, `travel`, `types`. The steps are in [SetUpSteps.cpp](src/core/probes/SetUpSteps.cpp) |
| [src/core/re/](src/core/re/) | Helpers for probes: `rttiName`, `MenuScene`, `RayTarget`, `Watch`, `EffectWatch`, `DrawPass` ([what each is for](docs/probes.md#helpers-in-srccorere)) |
| [src/core/physics/](src/core/physics/) | The physics prototype ([how to use it](docs/physics-prototype.md)): `PhysicsTool` (the devbench action `physics`), `PhysicsTuning` (hooks, step listener), `PhysicsSites` (who else changed the places), `PhysicsScene`, `PhysicsMeter`, `NearBodies`, `SleepClock`. Plain std, unit tested: `StepPlan`, `Measures`. Switches in the config's `[Physics]`, all off by default |
| [src/core/actions/](src/core/actions/) | The game actions prototype ([how to use it](docs/game-actions-design.md#the-prototype)): `ActionsTool` (the devbench action `actions`), `ActionHooks` (blocks at the game's handlers), `ActionStarter` (starts without input). Plain std, unit tested: `ActionTable`, `BlockList`, `PressGate`, `HeldPress`. Hooks nothing before the first call |
| [results/](results/README.md) | The latest outcome of each probe per runtime (`vr-1.2.72.json`, `flat-<version>.json`), merged by the DLL after each probe, committed with the probes |
| [inputs/](inputs/README.md) | The decrypted exes (`exe/`), every flat Address Library `.bin` (`addresslib/`) and the VR CSVs (`vr-csv/<release>/`), all git-ignored and listed with size and SHA-256 in [inputs/manifest.toml](inputs/manifest.toml); `sources.toml` (git-ignored, from [sources.example.toml](inputs/sources.example.toml)) names the source trees by path |
| [tools/setup_inputs.py](tools/setup_inputs.py) | Checks `inputs/` against the manifest and each source tree, says where to get what is missing; `--hash <file>` prints a manifest entry. A tool reads its inputs from `inputs/` and `sources.toml`, nowhere else |
| [tools/LibxseSync/](tools/LibxseSync/README.md) | Compares FO4-CommonLib with libxse (`report`), and keeps the ledger. `ledger.jsonl` has one row per item, with its slice, status, evidence and, when tested, its `proof` ([kinds](docs/method.md#kinds-of-proof)); its `source` says where the item came from: `libxse`, `re` (found in the exes), `mod:<names>` (a mod hard-codes it) or `decomp:f4_decomp` (found with DecompIndex, checked in the exe). `update` adds rows for new libxse items, `check` must exit 0 before a slice or round is done. Change a row when its item is decided, ported or proven |
| [tools/ModREIndex/](tools/ModREIndex/README.md) | Every VR address and layout the analysed VR mods hard-code, checked against the VR exe. `report --slice <S>` lists a slice's entries: read it when a slice starts. `index.jsonl` is generated by `build`; run it after a mod's clone is refreshed or a slice lands. Decisions go in the ledger |
| [tools/IDMatch/](tools/IDMatch/README.md) | Finds the same function in two exes; run it with `py -3.13`. `check --since <commit>` is the flat address check of new relocations. `match --from vr --to og 0x…` gives a VR address its flat IDs. `backlog.jsonl` has the IDs of every open libxse function |
| [tools/VRLayoutCheck/](tools/VRLayoutCheck/README.md) | FO4-CommonLib's struct layouts, vtables and signatures against the exes; run it with `py -3.13`. `check --since <commit>`, `show <class>`, `signature [<function>] [--runtime <rt>]`, `overloads`. It compiles the headers with Visual Studio, so the bench must be configured. `accepted.toml` lists the findings that were looked at and accepted, with the reason |
| [tools/ClassSizes/](tools/ClassSizes/README.md) | How large a class is on each exe and what proves it; run it with `py -3.13`. `size <class ...>` or `size --pending`, `check` (the sizes FO4-CommonLib has). It compiles the headers, as VRLayoutCheck does. A size that only a `stack` or `global` rule gives is a lead, not a proof |
| [tools/Disasm/](tools/Disasm/README.md) | Reads the exes' code, call targets and data named; run it with `py -3.13`. `show`, `diff` (two builds of a function), `callers`, `refs`, `uses`, `fields`, `makers` and `slots` (a class's vtables), `start` (a hook's bytes), `where`, `names`, `hint` (a name from the 1.11.240 list, never evidence). A target is an ID or `0x...`. Use it in place of a one-off capstone script |
| [tools/DecompIndex/](tools/DecompIndex/README.md) | Looks functions, names, callers and class layouts up in f4_decomp, a decompilation of flat 1.10.163; run it with `py -3.13`. `show <ID or 0x...> [--runtime <rt>]`, `name <regex>`, `callers`, `callees`, `class`, `compare [names\|layouts\|types\|signatures]`, `pending` (what it knows of the ledger's open rows). A claim until Disasm shows it in the exe; take the fact in your own words, never its code ([sources](docs/sources.md#f4_decomp)) |
| [tools/SiteCheck/](tools/SiteCheck/README.md) | Holds every `CallSite` and `PatchSite` FO4-CommonLib declares against the four exes, and fails on a declaration it can't read; run it with `py -3.13`. `site_check.py [--runtime <rt>] [--list <regex>]` |
| [tools/NeighbourCheck/](tools/NeighbourCheck/README.md) | Finds a VR address or hook site that is a neighbour of the right one, by comparing the code that refers to it with 1.10.163's and 1.11.240's; run it with `py -3.13`. `check [<header>]`, `pair <1.10.163 ID> <VR address>`. `accepted.toml` has the ones read by hand, with the evidence. `open` means nothing decides it: not a proof |
| [tools/ReturnCheck/](tools/ReturnCheck/README.md) | Finds a function declared with a result or an argument the code doesn't have; run it with `py -3.13`. `check [<header>] [--looks]`, `show <name>`. `accepted.toml` has the findings read by hand, with the evidence |
| [tools/Gates/](tools/Gates/README.md) | Runs the checks a change has to pass, each judged by its own exit code: `static --since <commit>`, `builds`, `tests`, `compile`, `syntax <file>`, `commits --since <commit>`. Exit 0 only when every gate ran and passed. None of them copies a file to a game |
| [tools/HavokReflection/](tools/HavokReflection/README.md) | Havok's own description of its classes, read from the exes: `dump <exe> <class>` gives size, members, enums and defaults, `compare` two exes, and `check` compares FO4-CommonLib's classes with it. Look here before reading a Havok class from code |
| [tools/RoundClose/](tools/RoundClose/README.md) | The steps that end a round: `outcomes` (what didn't pass), `credit` (which probe judges which function), `mark` (`checked` to `tested`, and to `verified` with a reading, in the headers), `close` (the drafted rows into the ledger). Writes only with `--write`, and never with a problem open |
| [tools/ProbePlan/](tools/ProbePlan/README.md) | Which probes a change needs, as the `probes=` of one run for each game: `probe_plan.py --since <FO4-CommonLib commit> [--bench-since <commit>]`. Names the changed bindings no probe reaches |
| [tools/LibraryStats/](tools/LibraryStats/README.md) | Counts what FO4-CommonLib has (functions by game and mark, events, classes, sites) and prints the table of its README. Run it with `py -3.13` when the library gets a new version |
| [tools/CopyCheck/](tools/CopyCheck/README.md) | Finds text and code a change shares with a source it must not copy (middleware, a mod): `copy_check.py <folder> --since <commit>`, before a commit written with such a source at hand |

## Probes

The full guide is [docs/probes.md](docs/probes.md): read it before writing one. The rules that are broken most easily:

- **A probe** is `REBENCH_PROBE("<slice>", "<name>", Safety::..., { .kind, .needs, .frameBudget, .description }, step)`
  in a `.cpp` under `probes/`. `step(ctx)` runs once a frame on the game thread and returns `Step::next()`, `pass(msg)`,
  `fail(msg)` or `skip(msg)`. `skip` is for a probe that ran but has nothing to judge in this session; a wrong call still fails.
- **Independent observation:** a probe checks a binding through something else (RTTI, devbench, an engine invariant, a `tested`
  binding), never through the same code path.
- **Safety:** `Safe` reads only. `Mutating` may destroy, but only what it made: `ctx.makeSaveName()` / `ctx.ownRef()`,
  then `ctx.destroySave()` / `ctx.destroyRef()`, which refuse anything else. `Crashy` runs only alone, named by slice and
  name with `safety=crashy`, after the slice's static gate passed.
- **Needs:** `world`, `exterior`, `menu:<A>|<B>` for a menu the probe can't open itself, `plugin:<file>`, and `wands` (VR: both
  controllers connected or posed). One that doesn't hold skips the probe. A new need goes in `unmetNeed` in `ProbeTool.cpp`.
- **It puts back what it changed** (the player's equipment, cell, menus) and deletes the files it wrote: later probes depend on it.
  One that leaves the cell or loads a save sets `.byName = true`, and runs only when `run` names it.
- **Hooks** (`re::Watch`) stay for the session; one on a site a mod has already patched gets a note naming the mod, not a failure.
- **Load time:** `.atLoad` runs at plugin load, before the renderer and the data. Heavy or crashy work there sets
  `.atLoadOptIn = true` and needs its name in `[Main] aLoadTimeProbes`.
- **Draw:** a probe that must call a render function does it inside the frame's pass with `re::runInDrawPass`.
- **VR-only bindings** are written `REL::VariantID(0, 0, 0x...)`: the ledger's `check` and IDMatch don't read
  `REL::VariantOffset`.
- **Markers:** `// VR: checked` (read in the exe, never seen to work), `// VR: tested` (a probe saw its effect in the game, or a mod known to work
  proves it, the owner's mods included), `// VR: verified` (tested, and a [blind reading](docs/method.md#blind-readings) agrees with every word of
  its declaration; optional, and its absence takes nothing away) or `// VR: broken (why)`. `tested` needs a [proof](docs/method.md#kinds-of-proof) of kind `effect`, `partial` or `mod`, a hook site its bytes and its
  place; what was only watched, only ran or gave a plausible answer stays `checked`. Before lowering a mark, [search the owner's mods](docs/method.md#kinds-of-proof) for a use: one
  means that it stays. What was `tested` before the bench was proven by a mod: never downgrade it, unless its ID or address changes or it is found wrong. The marks' meaning is
  [settled](docs/decisions.md#about-proof): changing it, or marking in bulk, needs the owner's yes. "Can't be probed" is not an end state: such a binding stays
  `checked` and its ledger row says why, never `wont-port`. More in
  [writing bindings](docs/writing-bindings.md#markers).
- **Running:** `run` (slice, name, safety) returns a `runId` at once; `results` (runId) reads it. A `name` ending in `*` takes
  every probe whose name starts with the rest, byName probes left out. After a crash `results/` has the run up to the probe that
  crashed, and the bench's log ends with `probe <slice>/<name> step <n>`.
- **A whole test** is a [plan](docs/probes.md#plans): `run plan=full safety=mutating` sets the scenes up itself. After a change run only the
  touched probes (`probes="..."`), the plan before a push ([what to run when](docs/method.md#what-to-run-when)). A new by-name probe goes into
  a plan. Read a long run with `results brief=true`.

## Code style

- camelCase variables and functions, PascalCase types; all project code in `namespace re_bench`.
- VR-only lines in `src/core/` are guarded with `#ifdef ENABLE_FALLOUT_VR`.
- Log with the framework's `logger::trace/debug/info/warn/error`.

## Game and devbench

The full guide is [docs/running-games.md](docs/running-games.md).

- MO2 launches the games, but no tool or script looks a file up in an MO2 or game folder.
- Drive the game through the devbench MCP servers `devbench-fo4vr` (port 8931) and `devbench-fo4` (port 8930), one
  call at a time. Never send the console `help` or `tfc` command to Fallout 4 VR: both crash it. After a load, wait until
  `inspect kind=ui` shows no `LoadingMenu`. A timed-out call may still run: check before retrying.
- One game loads at a time, and SteamVR runs before Fallout 4 VR is launched.
- The test installs are one MO2 instance for VR and one for each flat version. Where they are is each machine's own: the paths in
  its `CMakeUserPresets.json`. The mods in them [change what some probes see](docs/running-games.md#mods-that-change-what-a-probe-sees).

## Framework

Before using a framework subsystem, read the framework's [CLAUDE.md](external/FO4-CommonFramework/CLAUDE.md), then that
subsystem's README. `vcpkg.json`'s `builtin-baseline` is the framework's: keep it.
