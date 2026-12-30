# Method

An item is found, read in the four exes, declared in FO4-CommonLib, checked by the gates, proven by a probe in the running
game, and recorded in the ledger. This page says what each step proves, how the steps fit into a round, and how to run them.

## Levels of proof

| Level | Proves | How | What it misses |
| --- | --- | --- | --- |
| **Builds** | The declaration compiles for VR, for flat and for both at once | FO4-CommonLib's three builds | Everything about the game |
| **Address** | The ID leads to the start of a function, or to data, in each exe | VRAddressCheck (VR), IDMatch's `check` (flat) | Whether it is the *right* function: a wrong ID also leads to a real function |
| **Signature** | The arguments the code reads and the result its callers use | VRLayoutCheck's `signature`, and reading | Meaning: units, ownership, which of two handles |
| **Layout** | Size, member offsets, slots | VRLayoutCheck's `check` and `overloads` | A member no constructor or function touches; most structs without type information |
| **Runtime** | The function does what the comment says | A probe that observes it another way | Every path the probe didn't take |
| **Consumer** | A mod that ships it works | A mod's author moves to the binding | |

A function is **checked** when its address and arguments were read in the exe, and nobody saw it work. It is **tested** when a probe saw it
work in the game, or a mod proved it. That it ran, that the game was seen to call it, or that its answer is plausible isn't enough. It is
**verified** when it is tested and a [blind reading](#blind-readings) found nothing wrong in its declaration, comment included. The marker on its line says
which ([markers](writing-bindings.md#markers)).

**A second opinion on a signature** comes from [f4_decomp](sources.md#f4_decomp). Where it has another result or argument than FO4-CommonLib,
the function is a suspect: read it in the exes, which decide. It knows only 1.10.163, and is wrong itself on some.

### Kinds of proof

A probe that passes proves only what it looked at. The ledger's `proof` says what that was, and it decides whether the binding may be
marked as `tested`. Ask in this order and stop at the first answer:

1. **Does a passing probe reach the function?** It calls it, itself or through an inline function that only hands on, or its
   notes count a call of the engine's. A call its notes say was left out doesn't count. If none does: `mod` when a mod ships it, else `none`.
2. **Did only a hook see it?** `watched`, when the hook judged an argument or the answer. If it judged nothing: 3.
3. **Would the probe fail if the function did something else?** That takes a check against something the function didn't make: what the
   probe put in, a member read directly, another function of the engine, the class in the type information, Direct3D, a file. Without one it is
   `result` when a check looks at the answer but any plausible one passes (not null, above 0, "true"), and `ran` when no check looks at it.
4. **Is anything left out?** An answer that is dropped, an output argument nobody reads, an argument that was always null, 0 or false, a
   yes-or-no question of which one answer was seen. Then `partial`, else `effect`.

A hook or patch site has `site`: its bytes, or a mod's write there, were read in the running game. The best probe decides. A getter's effect is its answer. A
setter read back only through its own getter is `result`. A note in the results is no check: nobody fails on it.

| Proof | Marker |
| --- | --- |
| `effect`, `partial`, `mod` | `tested`, or `verified` with a blind reading that found nothing wrong |
| `site` | The same when its place is proven too, as `place` says; else `checked` |
| `watched`, `result`, `ran`, `none` | `checked`, until a probe sees what it does |

The ledger's `check` and RoundClose refuse `tested` with a weaker proof, and `check` refuses a `tested` line in a header that no row proves.
Four VR addresses showed why. Each was a neighbour of the right one, with the same arguments. A hook saw the game call them as declared, or a
site had the bytes it should, so they were marked as `tested`, and they were wrong. A swapped pair of answers or a name that says the wrong
thing passes the same way.

**A site's bytes don't say that it is the right place**: the same bytes often occur again a few lines on. Its `place` says what does:

| `place` | Shown by |
| --- | --- |
| `aligned` | [NeighbourCheck](../tools/NeighbourCheck/README.md): the code around it is the code around the site of 1.10.163 or 1.11.240 |
| `read` | A person who read the code; `accepted.toml` has the reason |
| `mod` | The write of a mod that ships, seen there in the running game |

A probe that sees what a hook at the site does gives `effect`.

`mod` is a mod that ships and works, and really calls or hooks the binding: open the place in its source, since other classes have functions
of the same name. The owner's released mods (FRIK, ImmersiveFlashlight, Cheats-Tools and the framework they run on) count whatever a probe
saw.

**Before a mark is lowered**, search those mods' sources for a real use of the binding: by class and name, by address and by ID. One use, and it
stays `tested`. A mark goes down only when the binding is wrong or was changed, or when nothing proves it. The ledger's `check` refuses a
`checked` row whose proof is `mod`: take the proof out only when the IDs or the declaration it was for changed.

A layout or a type is `tested` when a probe or a mod read its members in the game; read in the exe alone it is `checked`.

Aim for `effect` where a mod will call the function. `partial` is enough when the gap is an argument nobody uses. The weak ones are
[leads for a later round](open-work.md#bindings-that-are-still-checked).

### Blind readings

A probe checks what its author thought of, and he read the declaration first. So a wrong word in it can pass every probe: of the first 147
functions read again, all marked as tested, eight had a wrong argument name or comment and 27 a comment that left something out. A blind
reading finds these:

1. Somebody gets the address alone, without name, declaration or probe, and writes down what the code does: what it is, each argument, the
   result, what it changes.
2. Somebody else compares that with the declaration, word by word, and settles each difference in the exes.

The ledger row's `reading` has the outcome. `verified` needs one whose result is `agrees` or `corrected`, and the proof `tested` needs:

| `result` | Means |
| --- | --- |
| `agrees` | Nothing in the declaration is wrong or missing |
| `corrected` | Nothing was wrong, and what the comment left out was added since |
| `wrong` | An argument, the result, the name or the comment said something else than the code. The declaration is corrected, and a probe gets the case that the old words would have failed. `verified` needs a new reading. `tested` stays when the address was right and the effect was seen |

The reading keeps a hash of the declaration. When its name, arguments, result or comment changes, the ledger's `check` says that the reading is
stale: the marker goes back to `tested` until somebody reads the code again.

"It can't be probed" is not an end state. Such a binding stays `checked`, its row says why, and a later round looks for a way:
a hook on the engine's own calls that looks at what they do, a probe at load time, a call inside the draw. Most of the 174 bindings once
given up on got a probe that way; the ledger says which of them are `tested`.

## Which game proves which ID

A binding has up to four IDs, and each game reads one of them. A pass proves only the one it reads.

| Game | Reads | A probe that passes there proves |
| --- | --- | --- |
| VR 1.2.72 | The 1.10.163 ID through the VR library's CSV, or a VR offset | That the CSV maps it to the right function; the VR signature and layout |
| Flat 1.10.163 | The 1.10.163 ID | That ID, and the old flat layout |
| Flat 1.10.984 | The 1.10.984 ID | That ID |
| Flat 1.11.240 | The 1.10.984 ID, or the 1.11 one where there is one | That ID, on the version players have |

Rounds are run on **VR and 1.11.240**: together they cover every ID the work finds, except that VR stands in for 1.10.163
(same IDs, nearly the same code) and 1.11.240 for 1.10.984. Both older versions still go through the static gates, and had their
[first whole tests](open-work.md#what-the-first-runs-of-the-older-flat-versions-left) on 2026-12-29.

Two rules of thumb for a failure:

- It fails on 1.11.240 and passes on VR: suspect the 1.10.984 or 1.11 ID first, then a member that moved in 1.11.
- It fails on VR and passes on flat: suspect the VR address, an extra VR argument, or VR's layout.

## A round

1. **Pick the items.** From [open work](open-work.md), from the ledger's `pending` rows, or from a survey of mods.
   `python tools/ModREIndex/mod_re_index.py report --slice <S>` lists what mods know about an area.
2. **Draft.** Read each item in all four exes ([static analysis](static-analysis.md)). Write the declaration, the probe and the
   ledger row, each with its evidence. A draft doesn't touch the tree: keep it apart so that it can be reviewed.
3. **Hold what breaks mods.** A renamed or removed member, a changed signature, or a change of meaning is
   [the owner's decision](writing-bindings.md#breaking-changes). Set it aside with the evidence and the choices, and go on.
4. **Integrate.** Apply the draft, build FO4-CommonLib first and then the bench, and run the gates below.
5. **Commit** once the gates pass, one change at a time: first in FO4-CommonLib, then the bench's probes, then the ledger rows. The
   markers say `checked`. This doesn't wait for a game.
6. **Test in a batch.** Run the new and touched probes on one game, fix what fails, then on the other
   ([running the games](running-games.md)). One batch can serve several rounds.
7. **Close.** Markers to `tested`, ledger rows with their evidence, results. The ledger check must pass. Commit.
8. **Full run** on both games before a push: every probe that isn't by name. It finds probes that disturb each other.

### Keeping it moving

A full run takes 8 to 9 minutes. One afternoon of testing round 32 on two games took over four hours and 850 tool calls, and finished
work waited behind it. The time went on setting probes up by hand, waiting, and rebuilding for one fix at a time.

- **Game time is the scarce part, so nothing waits for it that doesn't need it.** Drafting, reviewing, gates and commits go on while
  a game runs or is in use by someone else.
- **Run what changed.** After a change only the new and touched probes run. A full run is for a push.
- **Collect failures, then fix them together.** Finish the batch, read all its failures, fix them, rebuild and relaunch once. Look for a
  shared cause first: one open message box pauses the game and fails dozens of probes.
- **Two passes over a failure, then it waits.** What still fails after the second goes to [open work](open-work.md) with what is known,
  and the batch ends. A crash, or a binding that is wrong, doesn't wait: fix it or take the binding out before the push.
- **Set-up belongs in the bench.** When a probe needs the same place, item, menu or save by hand a second time, write that set-up into
  the bench.
- **Wait for a state, not for a time.** Poll the log or `inspect` for what has to happen, with a limit, in place of a fixed sleep.
- **Free the game as soon as the last run ends.** Results, markers and rows need no game.

Several people or agents can draft at the same time, each in a copy of its own. Only one integrates at a time, because the tree, the
builds and the games are shared. The next batch is prepared as a series of patches on a copy meanwhile, so that it goes in as soon as
the tree is free. Nobody else commits in a tree while an integrator has changes in it: `pre-commit` stashes them.

### Reviewing a draft

Look for these; each was a real mistake more than once:

- An address given where `RelocationID` wants an ID.
- A probe that proves a binding by calling the same binding, or that checks an offset with the same offset.
- A struct made in the probe with zeros where the engine's constructor sets defaults.
- A probe that changes the player's own things and doesn't put them back.
- An ID pair "settled by hand" that is really the caller, with the function inlined into it.
- A comment that says what the function's name suggests, not what its code does.
- Two arguments or answers of one type in a row, named in the wrong order. A probe finds it only when it gives them different values
  and looks at each: `CheckLimbExplodeOrDismember` had its two answers swapped, and its watch passed.

## The static gates

The gates read the exes and the sources, never the game. Run them after every change to a declaration. `<commit>` is
FO4-CommonLib's commit before the round.

| Gate | Command | Takes |
| --- | --- | --- |
| Layouts | `py -3.13 tools/VRLayoutCheck/layout_check.py check --since <commit>` | 1 minute |
| Overload order | `py -3.13 tools/VRLayoutCheck/layout_check.py overloads` | 1 minute |
| Signatures, four times | `py -3.13 tools/VRLayoutCheck/layout_check.py signature --runtime vr` (then `og`, `ng`, `ae`) | 20 s each |
| Flat IDs | `py -3.13 tools/IDMatch/id_match.py check --since <commit>` | 15 to 40 s |
| VR addresses | VRAddressCheck, below | seconds |
| Hook and patch sites | `py -3.13 tools/SiteCheck/site_check.py` | 5 s |
| Neighbours of the right VR address | `py -3.13 tools/NeighbourCheck/neighbour_check.py check` | 1 minute |
| Results and arguments | `py -3.13 tools/ReturnCheck/return_check.py check` | 1 minute |
| Ledger | `python tools/LibxseSync/libxse_sync.py check` | 10 s |
| Tool tests | `py -3.13 -m unittest` | 3 minutes |
| Library builds with their tests | below | 3 minutes each |
| Bench tests | `ctest --test-dir build -C Debug --output-on-failure`, and `build-flat` | 1 minute |
| Formatting | `pre-commit run --files <changed files>`, in the repo the files are in | seconds |

[Gates](../tools/Gates/README.md) runs them for you, each judged by its own exit code. Exit 0 means that every one ran and passed:

```sh
py -3.13 tools/Gates/gates.py static --since <commit>   # layouts, flat IDs, overloads, VR addresses, sites, neighbours, results, signatures, ledger
py -3.13 tools/Gates/gates.py builds                    # FO4-CommonLib for vr, flat and all, with its tests, and by GitHub's compiler
py -3.13 tools/Gates/gates.py tests                     # the tools' tests and the bench's
```

`static` also checks the ledger, which fails until the round's rows are in it: `--skip ledger` until then. What follows is each
check by hand.

```sh
CL=external/FO4-CommonFramework/external/FO4-CommonLib
py -3.13 $CL/VRAddressCheck/vr_address_check.py --exe inputs/exe/Fallout4VR-1.2.72.exe \
  --csv inputs/vr-csv/1.14.0/version-1-2-72-0.csv --db <fallout_vr_address_library>/fo4_database.csv --out address.md
```

It lists one known problem and exits 0: `RE/msvc/typeinfo.h:17`, a binding that has no VR address by design.
`<fallout_vr_address_library>` is the folder `[address_library_db]` names in `inputs/sources.toml`.

FO4-CommonLib's builds, one after another in its own folder, for `vr`, `flat` and `all`:

```sh
cmake --preset build-debug-msvc-vcpkg-vr && cmake --build --preset debug-msvc-vcpkg-vr && ctest --preset vr
```

`all` is the cross build: one library for VR and flat. It catches a VR-only member used where it can't exist.

### Reading a failure

| Gate says | Likely cause | Do |
| --- | --- | --- |
| `check`: size | The class has members nobody declared, or a derived class's allocation was taken for it | Read the constructor and the sized delete ([sizes](static-analysis.md#how-big-a-class-is)) |
| `check`: padding | A field is missing, or a byte block after a one-byte base landed too early | `show <class>`; give the block `alignas(8)` |
| `check`: field declared at | VR moved it | Read both offsets, then use a [runtime switch](writing-bindings.md#layouts) |
| `overloads` | Overloads declared in slot order | Declare them in reverse ([overload order](static-analysis.md#overloaded-virtuals-sit-in-reverse-order)) |
| `signature`: the code says otherwise | A missing argument, a dropped result, a value the game reads as an address | Read the function and two callers |
| `signature`: for a look | Weak evidence | Read it, then fix it or add an entry to `accepted.toml` with the reason |
| `returns` | A result nothing sets, a flag for a pointer, a reference to another class | Read each exe's function to its `ret`. Correct the declaration, or `accepted.toml` with the evidence |
| `ids`: different | The two IDs are different functions | Disassemble both. If the tool is wrong, `accepted.toml` with the evidence |
| `ids`: nothing proves the pair | Too small or too changed to match | Read both; add `{"by": "manual", "result": "<how>"}` to the evidence of the row with these IDs |
| VR addresses: ID missing in VR CSV | The VR library has no such ID | `REL::VariantID(og, ng, 0x...)` with the VR offset |
| VR addresses: exit 1 on a `broken` line | The binding resolves after all | Try it again: its marker is out of date |
| Ledger: doesn't bind | The row's IDs aren't the header's; or the row's kind is wrong | A virtual is `exists`, a C++ body is `helper`, a binding through an ID constant is `global` |
| Tool tests: IDMatch's baseline | A pair it pins as wrong was fixed | Drop it from the pinned set |

### Traps in running the gates

- **Look at each gate's own exit code.** Piping into `tail` or chaining with `;` hides it, and a commit chained behind such
  a line went in once with a gate failing.
- **Run the library's three builds one after another.** Side by side they corrupt each other's `CommonLibF4.lib` (`LNK1235`,
  or "corrupt COFF symbol table"). Cure: delete that file and build again.
- **Run `signature` after the other VRLayoutCheck commands**, not beside them: they compile in the same cache folder.
- **Don't write the ledger while the tool tests run.** One test compares the file with its own copy.
- **Use `py -3.13`** for the tools that disassemble: `capstone` is installed there. Without it some tests are skipped or
  fail.
- **Don't build while a time-based probe runs.** Load slows the game, and waits in real time fail.
- **After changing VRLayoutCheck's `flow.py`, run all gates.** It feeds three of them.

## What to run when

| After | Run |
| --- | --- |
| A new or changed probe | That probe, on one game, then on the other: `run probes="<slice/name>, ..."`, with a set-up step before what needs a place or a gun. [ProbePlan](../tools/ProbePlan/README.md) `--bench-since <commit>` prints the call |
| A changed binding | The probes that its ledger row names in its evidence, and those that call it: ProbePlan `--since <commit>` prints the call for each game, and which bindings no probe reaches |
| A changed layout, base class or helper of many probes (`Watch`, `DCommon.h`) | The slices that use it |
| The end of a round, before a push | The [plan](probes.md#plans) `full` on both games, once, with the build that is pushed |
| A change of the cell loader's bindings or of a watch on them | The plan `travel` |
| A new class whose size `types-sizes` judges, or a memory binding | The plan `types` |

- Collect what a run finds and fix it all before the next build: a change of a header FO4-CommonLib's users all include rebuilds everything, 5 to
  6 minutes for each game.
- After a fix run what failed, not everything. A second full run is for a fix that every probe could feel.

## Full runs

A full run is one `run` action without a slice, on a fresh session in `qasmoke`, or the section `full` of the plan `full`. It takes 8 to 9 minutes. Prepare it
as [running the games](running-games.md#before-a-full-run) says. Judge it so:

- The known failures and skips are listed in [open work](open-work.md#probes-that-fail-or-skip). Anything else is new.
- A probe that passes alone and fails in the full run was disturbed by an earlier one. Find it with a *canary*: a tiny
  read-only probe that reports the state in question, registered from files whose names sort between the probe files, since
  a run keeps file order. An equipping canary once hid the bug it looked for; read, don't fix.
- A probe that fails only sometimes has a cause. Add notes that tell the possible causes apart and run it until it fails
  again. Every probe once written off as flaky and then looked into turned out to have a reason.

By-name probes run after the full run, in the order [probes](probes.md#probes-that-run-by-name) gives; the plan `full` has it.

## Closing a round

1. **Markers.** Turn `// VR: checked` into `// VR: tested` where a probe passed on VR *and saw what that binding does*. A probe can
   pass while it notes "not judged" for one of several bindings: read the notes. Say for each binding what
   [kind of proof](#kinds-of-proof) it has: the ledger's check refuses a tested one without, and one whose proof is too weak. A tested one
   whose [reading](#blind-readings) is `agrees` or `corrected` becomes `verified`.
2. **Ledger rows.** One per item: status, IDs, marker, and evidence that names the tool, the runtime, the date and
   FO4-CommonLib's commit. Close rows that stay `pending` first, then the ported ones, so that a stale draft row can't
   overwrite a decided one.
3. `python tools/LibxseSync/libxse_sync.py update`, which adds rows where the library now differs from libxse. Decide each.
   Then `check` until it prints `PASSED`. It stops early on malformed rows and shows more problems once those are fixed.
4. `python tools/ModREIndex/mod_re_index.py build`, and commit the rebuilt index by itself.

[RoundClose](../tools/RoundClose/README.md) does the mechanical part of steps 1 and 2, from rows drafted in a JSON file. `credit`,
`mark` and `close` write only with `--write`, and never with a problem open:

```sh
py -3.13 tools/RoundClose/round_close.py outcomes vr --slice R28             # what didn't pass; then the same for ae
py -3.13 tools/RoundClose/round_close.py credit rows.json --probes "R28_*"   # which probe judges which function
py -3.13 tools/RoundClose/round_close.py mark rows.json                      # `checked` to `tested` or `verified` in the headers
py -3.13 tools/RoundClose/round_close.py close rows.json                     # the rows into the ledger
```

What each `kind` and `status` in the ledger means is in [LibxseSync's README](../tools/LibxseSync/README.md#the-ledger).

## Keeping up with libxse

libxse follows the newest flat version and keeps adding. When its clone is refreshed:

1. `python tools/LibxseSync/libxse_sync.py update` adds a `pending` row for each new type, ID and helper, and for each commit
   that reads like a fix.
2. `check` also lists ported items whose libxse declaration changed since: libxse corrected something we took over.
3. Port *into* FO4-CommonLib's form. Pasting libxse's declaration over ours would drop the VR layout and the markers.

The last comparison was at libxse commit `5bf0ee91` (2026-11-17), as [sync.json](../tools/LibxseSync/sync.json) says.

A new patch of flat Fallout 4 moves every address of the 1.11 line. It needs its own `.bin` and exe in `inputs/`, a run of
FO4-CommonLib's `AEAddressMatch`, and a full run. VR 1.2.72 is the last version, so VR proofs don't expire.
