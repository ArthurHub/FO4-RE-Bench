# Gates

Runs the checks a change to FO4-CommonLib or the bench has to pass, and says of each whether it passed. The verdict is
the check's own exit code: not a line of its output, and not the exit code of a shell or a pipe around it.

```bash
py -3.13 tools/Gates/gates.py static --since <commit>        # every static check; the commit is FO4-CommonLib's
py -3.13 tools/Gates/gates.py builds                         # FO4-CommonLib for VR, flat and both, with its tests
py -3.13 tools/Gates/gates.py tests                          # the Python tools' tests, and the bench's for each game
py -3.13 tools/Gates/gates.py compile                        # the bench for each game, not linked
py -3.13 tools/Gates/gates.py syntax src/core/probes/S1Probes.cpp    # a few files, no object written
py -3.13 tools/Gates/gates.py commits --since <commit>       # FO4-CommonLib's headers as they were at each commit
```

| Exit code | When |
| --- | --- |
| 0 | Every gate ran and passed |
| 1 | A gate failed, or one did not run |
| 2 | An input is missing, or the command line is wrong: nothing ran |

One line per gate as it ends, then for each failure what failed, its first error lines and where its log is:

```text
ok     layout: exit 0, 159 s
ok     addresses: exit 0, 3 s
ok     ids: exit 0, 11 s
ok     sites: exit 0, 5 s
ok     neighbours: exit 0, 64 s
ok     returns: exit 0, 78 s
ok     signature-og: exit 0, 40 s
ok     signature-ng: exit 0, 42 s
ok     signature-ae: exit 0, 29 s
ok     signature-vr: exit 0, 24 s
FAILED ledger: exit 1, 9 s
ok     overloads: exit 0, 256 s

ledger: exit 1: .../python.exe tools/LibxseSync/libxse_sync.py check
    | **All** | 1541 | 11234 | 3225 | 336 | 709 | 3 | 17048 |
    fix ImageSpaceBaseData::DepthOfField: no row, run update
    FAILED: 1 problems
    log: .../tools/Gates/cache/static/ledger.txt

FAILED: 11 of 12 gates passed
```

The logs and the checks' reports are in `cache/<command>/` (gitignored) until the command runs again. `--dry-run` prints
the commands and runs nothing. **No command here copies a file to a game**: for that, build the bench's presets.

## The commands

**`static`** runs these; `--only` and `--skip` choose by name:

| Gate | What |
| --- | --- |
| `layout` | VRLayoutCheck's `check --since`: sizes, offsets and slots of the classes that changed |
| `ids` | IDMatch's `check --since`: the relocations that changed name the same function on each flat version |
| `overloads` | VRLayoutCheck's `overloads`, the whole library |
| `addresses` | FO4-CommonLib's own `VRAddressCheck`, the whole library |
| `sites` | SiteCheck: every hook and patch site has its call or its bytes on each version, the whole library |
| `neighbours` | NeighbourCheck: no VR address and no hook site is one place beside the right one, the whole library |
| `returns` | ReturnCheck: the code gives each result and uses each argument as declared, the whole library |
| `signature-og`, `-ng`, `-ae`, `-vr` | VRLayoutCheck's `signature` on each version, the whole library |
| `ledger` | LibxseSync's `check`. Before a round's rows are in the ledger it fails: `--skip ledger` until then |

**`builds`** builds FO4-CommonLib's `debug` presets (`--release` for the others) and runs their tests. It needs
`VCPKG_ROOT` or `VCPKG_INSTALLATION_ROOT`. `vr-github` and `flat-github` compile the library without its tests by MSVC
14.44, the compiler of its build on GitHub: a warning is an error there, and that one warns where the newest doesn't.

**`tests`** has the suites `tools`, `bench-vr` and `bench-flat`. A bench suite is the bench's tests and the framework's.

**`compile`** configures the bench and compiles every file, for a check while the game holds the DLL.

**`syntax`** compiles the files with the options of the bench's project, so the bench must be configured (`cmake
--preset custom` / `custom-flat`). A file can be anywhere, such as a draft. `--commonlib <folder>` takes another copy of
FO4-CommonLib's headers, and `--game vr` only one game.

**`commits`** finds the commit that breaks a series: each commit's headers are written out by git and compiled on their
own, so the working tree isn't touched.

## Traps

- **The builds go one after another.** Side by side they broke each other's `CommonLibF4.lib` (LNK1235). An interrupted
  build leaves such a file too, so it is deleted before each build. When LNK1235 still comes, run that build again.
- **The layout check runs before the others**: it compiles the headers into the cache they read. Don't start a second
  `static`, or a VRLayoutCheck of your own, while one runs.
- **"No tests were found" exits 0 with some tools.** A step can therefore ask for a text its output must have; without
  it the gate fails, also with exit 0.
- **The framework's tests are off in the bench's presets.** `tests` switches them on and always off again. After it was
  killed: `cmake --preset custom -DF4CF_BUILD_TESTS=OFF`, and the same for `custom-flat`.
- **Memory:** a compiler takes about 1 GB. `--jobs` sets how many run in a build, `--workers` how many static gates.
- `commits` compiles the headers only. A commit that breaks a `.cpp` shows up in `builds`.

## Files

| File | What |
| --- | --- |
| `gates.py` | The command line |
| `runner.py` | Runs a gate's commands, and judges and reports it |
| `plans.py` | The gates of `static`, `builds`, `tests` and `compile` |
| `syntax.py` | The gates of `syntax` and `commits` |

The tests put a failing command in the place of each command of every gate; they need no compiler and take a second.
