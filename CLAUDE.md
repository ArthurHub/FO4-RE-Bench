# CLAUDE.md

FO4-RE-Bench is a C++23 F4SE plugin built on the [FO4 Common Framework](external/FO4-CommonFramework/README.md) that hosts
reverse-engineering tools and runtime probes for FO4-CommonLib, on Fallout 4 VR and flat Fallout 4. It is never shipped.
The plan it serves, and its spec, is `C:\Stuff\GitHub\Mine\Modding-Reference\F4VR\knowledge-base\fo4_commonlib_libxse_gap_closing.md`
(§3 inputs and layout, §6 the bench and its probe model, §9 branches).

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
- **Tool tests:** `python -m unittest` from the repo's root (or `pytest`, or VS Code's Testing view) runs every tool's.
  `tools/`, each tool in it and each `tools/<Tool>/tests/` are packages (an `__init__.py` in each): modules are imported
  as `tools.<Tool>.<module>`, because VS Code always discovers from the repo's root. Each tool's `test_baseline.py`
  reproduces the plan's numbers for it; IDMatch's and VRLayoutCheck's take 20 seconds each
  and need `tools/IDMatch/cache/`, which the tools fill on their first run.
- After editing, `pre-commit run --files <changed files>` formats and runs the repo's checks.

## Submodules and branches

`external/FO4-CommonFramework` holds `external/FO4-CommonLib` as its own submodule. Both are on the local branch
`Libxse-commonlib-sync` (§9): the framework's from `origin/dev`, FO4-CommonLib's at the commit `dev` pins. The port is
written in that FO4-CommonLib copy, so what is ported is what the bench builds and tests. There is no
`COMMON_LIB_F4VR_PATH` or `F4VR_COMMON_FRAMEWORK_PATH` override. Don't push either branch without asking.

## Layout

| Path | What |
| --- | --- |
| [src/REBench.h](src/REBench.h) / [.cpp](src/REBench.cpp) | The mod class (`g_reBench`), the F4SE entry points, the devbench tool's actions |
| [src/Config.h](src/Config.h) / [.cpp](src/Config.cpp) | The config through `ConfigBase` (`g_config`); [data/config/REBenchFO4.toml](data/config/REBenchFO4.toml), one file for both games, main section `[Main]` |
| `src/core/`, `src/vr/`, `src/flat/` | Code for both games, VR-only and flat-only; `CMakeLists.txt` leaves the other game's folder out of a build |
| [src/core/probe/](src/core/probe/) | The probe model (plan §6.3). Plain std, unit tested: `Probe.h` (safety, kind, `Step`, `Context`, `REBENCH_PROBE`), `Registry` (and `select`), `Runner` (one step a frame, needs, frame budget, crash trail), `AtomicFile` (a temp file renamed over the old one). Game side: `ProbeTool` (the devbench actions `list`, `run`, `results`; the needs; the trail in the log; the results file, merged after each probe) |
| `src/core/probes/`, `src/vr/probes/`, `src/flat/probes/` | The probes, one file per batch: `S<n>Probes.cpp` for the libxse slices, `R<n>Probes[_<area>].cpp` and `R<n>[<letter>]_<group>.cpp` for the rounds past libxse (discovery, hook and patch sites; `R17c_held.cpp` for the items that were held for the user), `SweepProbes_<area>.cpp` for bindings that were only `checked`, `SmallProbes.cpp`, `AuditProbes.cpp`, `OgOnlyProbes.cpp`; `BenchProbes.cpp` holds the bench's own |
| [src/core/re/](src/core/re/) | RE helpers: `rttiName` reads an object's class from its vtable's RTTI with guarded reads; `MenuScene` opens a menu for a probe's check and closes it again; `RayTarget` places a probe's object on the engine's own pick ray; `Watch` hooks a bound function (or one call of it) and records each call the engine makes; `DrawPass` runs a probe's job inside the frame's own draw through the framework's draw host |
| [results/](results/README.md) | The latest outcome of each probe per runtime (`vr-1.2.72.json`, `flat-<version>.json`), merged by the DLL after each probe (a crash keeps every outcome before it), committed with the probes |
| [inputs/](inputs/README.md) | The decrypted exes (`exe/`), every flat Address Library `.bin` (`addresslib/`) and the VR CSVs (`vr-csv/<release>/`), all gitignored and listed with size and SHA-256 in [inputs/manifest.toml](inputs/manifest.toml); `sources.toml` (gitignored, from [sources.example.toml](inputs/sources.example.toml)) names the source trees by path |
| [tools/setup_inputs.py](tools/setup_inputs.py) | Checks `inputs/` against the manifest and each source tree, says where to get what is missing; `--hash <file>` prints a manifest entry. A tool reads its inputs from `inputs/` and `sources.toml`, nowhere else |
| [tools/LibxseSync/](tools/LibxseSync/README.md) | What libxse has that FO4-CommonLib lacks or declares differently (plan §7, §8.2 T1, §10): `report` compares the two libraries, each from its working tree or at a commit. `ledger.jsonl` has one row per item to port, with its slice, status and evidence; its `source` says where the item came from: `libxse`, `re` (found in the exes) or `mod:<names>` (a mod hard-codes it). `update` adds rows for new libxse items, `check` must exit 0 before a slice or round is done, and compares the marker of every kind of row with the header's. Change a row when its item is decided, ported or proven |
| [tools/ModREIndex/](tools/ModREIndex/README.md) | Every VR address and layout the analysed VR mods hard-code (plan §5.2b), checked against the VR exe, with its source line, FO4-CommonLib member and slice. `report --slice <S>` lists a slice's entries: read it when a slice starts. `index.jsonl` is generated by `build`; run it after a mod's clone is refreshed or a slice lands. Decisions go in the ledger |
| [tools/IDMatch/](tools/IDMatch/README.md) | Finds the same function in two exes (plan §5.2); run it with `py -3.13`. `backlog.jsonl` has the OG ID and VR address of every open libxse function: a slice takes its IDs from there. `check --since <commit>` is the flat address check of a slice's new relocations. `match --from vr --to og 0x…` gives a VR address its flat IDs |
| [tools/VRLayoutCheck/](tools/VRLayoutCheck/README.md) | FO4-CommonLib's struct layouts, vtables and signatures against the exes (plan §5.4, §5.5); run it with `py -3.13`. `check --since <commit>` gates the classes a slice declares, `show <class>` gives a class field by field, flat and VR, `signature [<function>] [--runtime <rt>]` compares the arguments the code reads with the declared ones, on VR or a flat version, and fails on a contradiction, `overloads` the slot MSVC gives each overloaded virtual (in the reverse of the declared order) against the game's function there. It compiles the headers with Visual Studio, so the bench must be configured. `accepted.toml` lists the findings that were looked at and accepted, with the reason |

## Probes

- **A probe** is `REBENCH_PROBE("<slice>", "<name>", Safety::..., { .kind, .needs, .frameBudget, .description }, step)`
  in a `.cpp` under `probes/`. `step(ctx)` runs once a frame on the game thread and returns `Step::next()`,
  `Step::pass(msg)`, `Step::fail(msg)` or `Step::skip(msg)`; `ctx.step()` says which step, `ctx.state<T>()` keeps state
  across steps, `ctx.note(k, v)` adds a fact to the result. `skip` is for a probe that ran but has nothing to judge in
  this session (the engine never reached the binding, a mod replaced it); a wrong call still fails.
- **Independent observation** (§6.4): a probe checks a binding through something else (RTTI, devbench, an engine
  invariant, a `tested` binding), never through the same code path.
- **Safety:** `Safe` reads only. `Mutating` may destroy, but only what it made: `ctx.makeSaveName()` / `ctx.ownRef()`,
  then `ctx.destroySave()` / `ctx.destroyRef()`, which refuse anything else. `Crashy` runs only alone, named by slice and
  name with `safety=crashy`, after the slice's static gate passed.
- **Needs** are checked before the first step; one that doesn't hold skips the probe. Known: `world`, `exterior` (the
  player in an exterior cell), `menu:<A>|<B>` for a menu the probe can't open itself, `plugin:<file>` for a plugin
  the load order must have (`plugin:DLCRobot.esm`), and `wands` (VR: both controllers connected; a pose held through
  devbench counts). A new need goes in `unmetNeed` in `ProbeTool.cpp`.
- **byName:** a probe that leaves the cell or loads a save sets `.byName = true`, and runs only when `run` names it.
- **Hooks:** a probe may install a recording hook (`re::Watch`) to see the engine call a binding on its own thread (draw,
  load, save paths). The hooks stay for the session, so the mod asks for a 128 KB trampoline in `REBench.h`; a full run
  writes more than 512 watches of the 1024 slots `Watch.cpp` serves. A hook site a mod has already patched gets a note
  naming the mod, not a failure. Every `WatchShape` passes twelve arguments on: a callee owns its argument slots and may
  write to them, so one that takes more than its hook passed writes into the hook's locals.
- **VR-only bindings** are written `REL::VariantID(0, 0, 0x...)`: the ledger's `check` and IDMatch don't read
  `REL::VariantOffset`.
- **Load time:** a probe of `Kind::Load` writes its hooks in `.atLoad`, which the bench runs at plugin load, before the
  renderer starts and the data loads (F4SE loads plugins before WinMain). It is judged in a later run of the same session.
  Heavy or crashy load-time work sets `.atLoadOptIn = true` and runs only in a session whose config lists the probe in
  `[Main] aLoadTimeProbes`; a non-empty list runs exactly the probes it names (`"*"`: every one not opt-in).
- **Draw:** there is no separate render thread during play (VR draws on the game thread); a probe that must call a
  render function does it inside the frame's pass with `re::runInDrawPass`.
- **Files:** a probe that writes a file (a texture, a stream, a save) deletes it before it ends.
- **Markers:** a binding in FO4-CommonLib carries `// VR: checked` (proven statically), `// VR: tested` (a probe passed
  on VR) or `// VR: broken (why)`. A probe that passes on VR turns `checked` into `tested`; a `tested` marker from before
  the bench means a mod proved it and is never downgraded. A hook or patch site a mod rewrites is `tested` when the probe
  sees that mod's known write live and the exe's bytes were proven statically. "Can't be probed" is not an end state:
  such a binding stays `checked`, its ledger row stays `pending` with the reason, never `wont-port`.
- **The test installs' mods** change what some probes see: XDI hooks `UpdateVRUI` on VR; Buffout 4 (VR) and Addictol
  (1.11.240) replace `ScrapHeap`; on 1.11.240 FusionFramework fast-fails `BSFile::SetPageCache` and Addictol keeps
  data-file IDs outside `Archive2::Index`. VR's wands switch off during an unattended run: pose a controller through
  devbench before a probe that needs one.
- **Running:** `run` (slice, name, safety) returns a `runId` at once; `results` (runId) reads it. A `name` ending in
  `*` takes every probe whose name starts with the rest (`hooks-*`), byName probes left out. A full run takes the Safe
  probes first, then the Mutating ones in source-file order. A probe that changes the player's equipment, cell or
  menus puts them back: a later probe depends on the hand as the run started. A probe a need skipped
  keeps its last outcome in `results/`; one that skipped itself is recorded as skipped. Each probe's outcome is merged
  into `results/` as it ends, so after a crash the file has the run up to the probe that crashed, and the bench's log
  ends with `probe <slice>/<name> step <n>`: read it with devbench `log` after the restart.
- A devbench client caches a tool's schema from the game's first registration; when a new action is missing from it,
  call it by name anyway, or restart the session.

## Code style

- camelCase variables and functions, PascalCase types; all project code in `namespace re_bench`.
- VR-only lines in `src/core/` are guarded with `#ifdef ENABLE_FALLOUT_VR`.
- Log with the framework's `logger::trace/debug/info/warn/error`.

## Game and devbench

- MO2 launches the games, but no tool or script looks a file up in an MO2 or game folder.
- Drive the game through the devbench MCP servers `devbench-fo4vr` (port 8931) and `devbench-fo4` (port 8930), one
  call at a time. Never send the console `help` or `tfc` command to Fallout 4 VR (`tfc 0` crashes it, a null write in
  `PlayerCamera::ToggleFreeCameraMode`). After a load, wait until `inspect kind=ui` shows no `LoadingMenu`. A timed-out
  call may still run: check before retrying.
- Test installs: VR `C:\Stuff\Fallout4VR\MO2 - Testing - VR`; flat 1.11.240 `C:\Stuff\Fallout4\MO2 - TMR`; flat 1.10.163
  and 1.10.984 `MO2 - OG` and `MO2 - NG`.

## Framework

Before using a framework subsystem, read the framework's [CLAUDE.md](external/FO4-CommonFramework/CLAUDE.md), then that
subsystem's README. `vcpkg.json`'s `builtin-baseline` is the framework's: keep it.
