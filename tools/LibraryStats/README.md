# LibraryStats

Counts what FO4-CommonLib has, and prints the table of its README ("Numbers"), beside an older version counted the same way.
Refresh that table with it when the library gets a new version.

```bash
py -3.13 tools/LibraryStats/library_stats.py                      # the work tree beside the tag v2.0.0
py -3.13 tools/LibraryStats/library_stats.py --since v3.0.0       # beside another tag or commit
py -3.13 tools/LibraryStats/library_stats.py --commit <commit>    # a commit in place of the work tree
```

It takes about 12 seconds and needs no package. It writes no file: the table goes to the output, and what it read and left out to the
error output. Exit 2: an input is missing, or git doesn't know the commit.

## How it counts

| Row | Counted |
| --- | --- |
| Engine functions | Relocations of a function type in the headers and sources. Lines with the same address are one function, and so are the lines of one C++ name that give the addresses of different games |
| With an address on a game | The value isn't 0, and the ID is in that game's Address Library in `inputs/` (VR: the newest release) |
| Marks | The strongest `// VR:` mark among a function's lines. The five rows add up to all functions |
| Globals | Relocations of data, without the event sources |
| Events | Types with a `GetEventSource` that has an address |
| Classes and structs | Definitions in `RE/`, nested ones too. Templates aren't counted |
| With an assert of their size | Those with a `static_assert(sizeof(X) == N)` |
| Hook and patch sites | What [SiteCheck](../SiteCheck/README.md) reads |
| The list below the table | The outcomes in [results/](../../results/README.md), per game |

## What it doesn't

- Count virtual functions or the tables of type and vtable IDs. Most of those were there before 2.0.0.
- Say how far a function is proven on flat: the marks are for VR alone.
- Agree with VRAddressCheck or the ledger. These count lines or rows, with globals, events and sites among them.

## Files

| File | What |
| --- | --- |
| `library_stats.py` | The command line and the table |
| `count.py` | Counts one tree of the library |
| `tests/` | `test_count.py` on made-up headers, `test_baseline.py` on the library at a fixed commit |
