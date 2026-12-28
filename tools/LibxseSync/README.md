# LibxseSync

Finds what [libxse/commonlibf4](https://github.com/libxse/commonlibf4) has that FO4-CommonLib lacks or declares
differently, and keeps the ledger: one row per item, with its slice, status and evidence. It reads both libraries'
source, never a binary, so it says what differs, not who is right.

```bash
python tools/LibxseSync/libxse_sync.py report                                             # the working trees
python tools/LibxseSync/libxse_sync.py report --out report.md                             # the whole report to a file, its summary here
python tools/LibxseSync/libxse_sync.py report --libxse 5bf0ee91 --commonlib ed2c2f6       # each at a commit
python tools/LibxseSync/libxse_sync.py update                                             # add a ledger row for each new item
python tools/LibxseSync/libxse_sync.py check                                              # check the ledger; exit 1 on a problem
python -m unittest                                                                        # every tool's tests
```

The libraries are the `libxse_commonlibf4` and `fo4_commonlib` paths in `inputs/sources.toml`. A commit is read from
the repo's objects, so nothing is checked out. `update` also reads the 1.11.221 Address Library file and the PDB names
of `bethesda_ghidra_scripts`. Python 3.11+ and git; no packages.

## What it compares

| Comparison | How |
| --- | --- |
| Types | By qualified name. A type FO4-CommonLib has in another scope is *moved* when the two are the only unmatched ones of that name |
| Function IDs | An `IDs.h` entry is missing when its number is nowhere in FO4-CommonLib's sources |
| IDs in conflict | A function of one name in both, bound to IDs with none in common |
| Swapped IDs | One ID bound to different functions, although FO4-CommonLib has libxse's function too |
| Signatures | Functions behind one NG or 1.11.x ID: parameter count, and pointer / reference / value per parameter |
| Sizes | `static_assert(sizeof(T) == N)` per type; FO4-CommonLib may assert one per runtime |
| Offsets, slots, unnamed fields | The comments behind members and virtuals (`// 1C`), for classes in both |
| Enums | Enumerator names, and the values of the shared ones |
| Functions without an ID | Member functions a shared class lacks, and free functions |
| RTTI, vtable and NiRTTI names | Entries of the generated tables |
| Fix-like commits | libxse commits since the fork point whose message reads like a fix, with the share of their added lines and IDs FO4-CommonLib already has |

`tests/test_baseline.py` reproduces the counts of the gap analysis this tool replaces (676 types, 383 IDs) with its
patterns, at its two commits. The tool counts more there, 749 and 384: those patterns matched bare names, which hid a
type like `ActorKill::Event` behind any other `Event`, and skipped two `IDs.h` entries.

## The ledger

`ledger.jsonl` has one JSON object per line, sorted by source, kind, ID and name, with the fields in one order, so a
decision changes one line. `sync.json` is the libxse commit it was last updated to.

| Field | Content |
| --- | --- |
| `source` | `libxse`, `mod:<name>` for an item from a mod, or `re` for a finding of the bench's own RE (an audit of FO4-CommonLib), which needs no `libxse_id`; `decomp:f4_decomp` for an item found through [DecompIndex](../DecompIndex/README.md) and checked in the exe, which needs none either |
| `kind` | `type`, `fn` (has an ID), `helper` (a function without one), `enum` (an enum both have, with differences), `fix` (a correction to what FO4-CommonLib has), `commit` (a libxse commit to look at), `rtti` / `vtable` (a table entry). From another source than libxse also `global`, `hook-site`, `layout` |
| `name`, `libxse_id`, `header` | The item in libxse. A function is keyed by ID and name, since libxse has IDs with two names |
| `slice` | `S1` to `S18` without `S16`, or a named slice. `slices.toml` places a new row by its name; an existing row is moved by editing it |
| `status` | Open: `pending`, `in-progress`. Decided: `ported`, `exists` (FO4-CommonLib has it, or there is nothing to do), `cl-correct` (libxse is wrong), `wont-port`, `ae-only`, `vr-missing`, `libxse-placeholder` |
| `cl_name`, `ids`, `marker` | Where it is in FO4-CommonLib, its `og` / `ng` / `ae` / `vr` IDs (`vr` is `"id"` or a `"0x…"` offset), and its `// VR:` marker |
| `proof` | How well the best probe proves a tested binding: `{ kind, by, gap, place }`, below |
| `reading` | A [blind reading](../../docs/method.md#blind-readings) of the code: `{ result, date, by, read, compared, declared }`, below |
| `evidence` | A list of `{ by, result }`; a probe's also has `runtime`, `date` and `commit`. A new row starts with the name the 1.11.221 list has for its ID, if any |
| `src_hash` | libxse's declaration when the row was ported; `update` fills it in |
| `note` | Why, and what the comparison saw |

`proof.kind` is one of the [kinds of proof](../../docs/method.md#kinds-of-proof): `effect`, `partial`, `watched`, `result`, `ran`, `mod`, `site` or
`none`. `by` is the probe that shows it, and `gap` what it leaves out, which a `partial` and a `result` one have to say. A function, a helper,
a global and a hook site need it as soon as their marker is `tested`. A type, a layout and a fix don't, but a type whose function no other row
has can carry that function's.

Only `effect`, `partial` and `mod` are enough for `tested`, and `site` with a `place` (`aligned`, `read` or `mod`) that says what shows the
site to be the right one. With another proof the binding stays `checked`, and the row keeps the proof as a lead for a better probe.

`reading.result` is `agrees`, `corrected` (the comment left something out, which it has now) or `wrong`. `read` lists the versions whose code the
blind reader read, and `compared` those the comparison read, as `og`, `ng`, `ae`, `vr`. `declared` is a hash of the declaration, its comment
included, that RoundClose fills in. `verified` needs the proof of `tested` and a reading that isn't `wrong`.

- **`update`** never changes a decision: it adds rows for items that have none, as `pending`, and moves `sync.json`.
- **`check`** fails on a malformed or repeated row, a tested binding without `proof` or with one that is too weak, a verified one without
  a reading that is `agrees` or `corrected`, a reading whose declaration changed since, a `checked` row that a mod proved, a `tested` or `verified` line of the headers that no row proves, a probe's pass on a
  game where the row's `ids` give the ported function or global nothing, an item without a row, an open row whose item FO4-CommonLib now has,
  a ported function whose header doesn't hold the row's IDs and marker, a row of any other kind (a global, a hook site,
  a fix) whose marker isn't the one on the line it names, and a ported item libxse has changed since. It also lists
  libxse's commits since `sync.json`. Only commits that read like a fix get a row; other changes show up as new items.
- `fix` and `commit` rows are closed by hand: no comparison can tell that they are done.

## Files

A Python package, so its modules are imported as `tools.LibxseSync.<module>`.

| File | What |
| --- | --- |
| `libxse_sync.py` | The command line |
| `trees.py` | Reads a library's files, from the working tree or a commit |
| `cpp.py` | The scope scanner: types, members, virtuals, functions, enumerators. Not a C++ parser: it relies on both libraries being clang-formatted, and reads both branches of an `#if` |
| `compare.py` | The comparisons |
| `history.py` | libxse's fix-like commits since the fork point, and the ID pairs its history gives, which IDMatch is measured with |
| `ledger.py`, `slices.toml` | The rows, their schema and checks, and the rules that place a new row in a slice |
| `pdb.py` | The 1.11.221 PDB's names by Address Library ID, and the hint list for 1.11.240 by address, which only Disasm's `hint` reads |
| `report.py` | The Markdown report |
