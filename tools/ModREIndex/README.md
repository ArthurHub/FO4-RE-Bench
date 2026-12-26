# ModREIndex

Every Fallout 4 VR address and struct layout the analysed VR mods hard-code, with the file and line it is from, what
the engine and FO4-CommonLib call it, and the slice of the work that takes it. A slice reads its
part before it starts: an entry is evidence for a libxse item, or something FO4-CommonLib should have.

```bash
python tools/ModREIndex/mod_re_index.py build                  # scan the mods, rewrite index.jsonl, say what changed
python tools/ModREIndex/mod_re_index.py report                 # the counts per mod and per slice
python tools/ModREIndex/mod_re_index.py report --slice S3      # one slice's entries, what is left first
grep 0x1DF7120 tools/ModREIndex/index.jsonl                    # one address: upper-case hex, no leading zeros
```

`build` takes about 15 seconds. It reads the mods' clones and analysis docs from `[mod_library]` in `inputs/sources.toml`, the
VR exe and the newest VR CSV from `inputs/`, and FO4-CommonLib's working tree. Run it again after a mod's clone is
refreshed or a slice lands. Python 3.11+ and git; no packages.

The analysis docs are the notes of whoever reads the mods, not part of the mods, and aren't in this repo. An entry whose only place is
`Analysis/...` rests on such a note alone. `build` leaves a doc that isn't there out and says so: without the notes the index is
smaller, so don't commit one built that way over the full one.

**An entry is a claim.** A mod's address or offset goes through the same checks as everything else before it gets a
`// VR:` marker. Take the facts, not the mod's code: its license doesn't cover FO4-CommonLib's exceptions.

## The index

`index.jsonl` has one JSON object per line: the addresses in order, then the layout fields by type and offset. It is
generated, so don't edit it: decisions go in LibxseSync's ledger.

| Field | Content |
| --- | --- |
| `kind` | `function`, `hook-site` (an address inside a function), `vtable`, `vtable-slot`, `global`, `layout` (one field of a struct) |
| `rva` | The VR address, from the exe's base |
| `type`, `offset` | For a layout, the struct and the field's offset. An empty `type` is an offset the mod doesn't tie to a struct by name |
| `name` | The engine's name, from the address-library database or the exe's RTTI; a hook site is its function plus an offset. For a layout, the mod's name; `sizeof` is the struct's size |
| `id`, `status` | The Address Library ID in the VR CSV, and how sure the database is of its mapping (4 identical code to 0 unknown) |
| `calls` | What the call or jump at a hook site goes to |
| `cl` | The FO4-CommonLib members that resolve to it. A layout field is linked when a member has both its name and its offset |
| `libxse` | IDs of the open or decided libxse ledger rows of the same name: candidates, not matches |
| `area` | The slice that takes it, from `areas.toml`. `Ragdoll` is the fourth Havok slice; `Phase 5` takes what fits no area |
| `sources` | Per mod, its strongest place in the code and its place in the analysis doc: the mod's `name` for it, `where` (from the mod's `path`, or `Analysis/`), and `form`: `code`, `comment` or `doc` |

`commits.json` has the commit each mod was scanned at.

An entry is settled when FO4-CommonLib has it or a decided ledger row covers it: a row with the entry's `vr` address
or `og` ID, or for a layout a `layout` row named after the type.

## What counts as an address

Mods are full of form IDs, flags, and the flat game's addresses, so a number is checked against the exe:

- **Written as an address** (`REL::Offset(…)`, `RelocAddr`, `base + …`, a `uintptr_t` constant, `0x14…`, `FUN_14…`):
  taken when it is inside the image.
- **Any other number** is taken when the Address Library has it, when it is a function's start or a call, when the
  bytes the mod expects there are the exe's, or when it is in the data sections, past every form ID.
- **A flat address** is left out by the nearest runtime label: `_OG`, `NG`, `1.10.163`, a table's column. In a mod
  marked `mixed`, an address needs a VR label.

What it misses: addresses the mod computes, offsets written straight into a pointer expression (`player + 0x12A1`),
and a hook site written as a bare number with nothing around it that says so.

## Files

| File | What |
| --- | --- |
| `mod_re_index.py` | The command line |
| `mods.toml` | The mods, their clones and docs, and what to leave out of each. Add a mod here |
| `areas.toml` | Which slice takes an entry, by the engine's names, the mods' names and the file |
| `image.py` | The exe: sections, functions (with the pieces of split ones), RTTI |
| `engine.py` | FO4-CommonLib's members by VR address, the CSV, the database, and the game's types |
| `scan.py`, `layouts.py` | Finds the addresses and the layouts in source and docs |
| `index.py`, `report.py` | Builds the index; reports it |

`tests/test_baseline.py` reproduces an earlier count by hand of ROCK's and True Scopes' address files (147 and 46, with 44
and 3 in FO4-CommonLib) at the commits they were measured at, and checks that the scanner finds every one. The tool
finds 47 of ROCK's in FO4-CommonLib: the count by hand skipped the IDs kept as named constants.
