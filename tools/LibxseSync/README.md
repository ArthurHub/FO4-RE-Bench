# LibxseSync

Finds what [libxse/commonlibf4](https://github.com/libxse/commonlibf4) has that FO4-CommonLib lacks or declares
differently. It reads both libraries' source, never a binary, so it says what differs, not who is right.

```bash
python tools/LibxseSync/libxse_sync.py report                                             # the working trees
python tools/LibxseSync/libxse_sync.py report --out report.md                             # the whole report to a file, its summary here
python tools/LibxseSync/libxse_sync.py report --libxse 5bf0ee91 --commonlib ed2c2f6       # each at a commit
python -m unittest                                                                        # every tool's tests
```

The libraries are the `libxse_commonlibf4` and `fo4_commonlib` paths in `inputs/sources.toml`. A commit is read from
the repo's objects, so nothing is checked out. Python 3.11+ and git; no packages.

## What it compares

| Comparison | How |
| --- | --- |
| Types | By qualified name. A type FO4-CommonLib has in another scope is *moved* when the two are the only unmatched ones of that name |
| Function IDs | An `IDs.h` entry is missing when its number is nowhere in FO4-CommonLib's sources |
| IDs in conflict | A function of one name in both, bound to IDs with none in common |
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

## Files

A Python package, so its modules are imported as `tools.LibxseSync.<module>`.

| File | What |
| --- | --- |
| `libxse_sync.py` | The command line |
| `trees.py` | Reads a library's files, from the working tree or a commit |
| `cpp.py` | The scope scanner: types, members, virtuals, functions, enumerators. Not a C++ parser: it relies on both libraries being clang-formatted, and reads both branches of an `#if` |
| `compare.py` | The comparisons |
| `history.py` | libxse's fix-like commits since the fork point |
| `report.py` | The Markdown report |
