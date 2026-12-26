# IDMatch

Finds the same function or data in two of the game's exes, from the decrypted exes and their Address Libraries. The
port uses it for the IDs libxse doesn't have: the 1.10.163 (OG) ID of an NG ID, the VR address of an OG ID
the VR library lacks, the flat IDs of a VR mod's address. Its `check` is the address check for FO4-CommonLib's flat IDs.

```bash
py -3.13 tools/IDMatch/id_match.py match --from ng --to og 2267042 0x1561C70   # the twins of IDs or addresses, as JSON
py -3.13 tools/IDMatch/id_match.py backlog                                     # OG and VR for every open libxse ID
py -3.13 tools/IDMatch/id_match.py check --since e7f6d8e                       # the relocations added since a commit
py -3.13 tools/IDMatch/id_match.py check Bethesda/Actor.h                      # one header; without any, the library
py -3.13 tools/IDMatch/id_match.py holdout                                     # how good the matcher is
```

The exes are `og` (1.10.163), `ng` (1.10.984), `ae` (1.11.240) and `vr`. A run takes 15 to 40 seconds. The first one
disassembles the exes into `cache/` (gitignored, 250 MB), about 8 seconds each, and needs `capstone`, which is in
`py -3.13` here; after that any Python 3.11+ works.

## How it matches

1. **Seeds:** what both exes name alike. Strings, vtables and types by RTTI, settings, and the IDs both Address
   Libraries have. FO4-CommonLib's own pairs are not seeds, so what it finds is independent evidence about them.
2. **Spread:** from a pair to its callees and data in call order, to its callers, to the slots of a shared vtable, and
   to the functions between two neighbouring pairs.
3. **Gate:** a pair is accepted on the pairs around it. Each kind of support counts when at least 60% of it agrees:
   `callee`, `caller`, `data`, `place` (both neighbours at the same distance), `vtable`.

| Similarity of the code | Kinds of support needed |
|---|---|
| 0.9 and more | 1 |
| 0.6 to 0.9 | 2 |
| under 0.6 | 3 |

A pair also fails when a kind mostly disagrees, when the callers and the place both say otherwise, when a function of
fewer than 20 instructions has no caller or vtable slot that agrees, or when the function stands where a caller of its
twin does (a wrapper the compiler put its callee into). What fails goes to a person, with its candidates.

Similarity alone can't decide for NG: its compiler is newer, and less than half of the known OG and NG pairs are 0.9
alike. OG and VR are almost the same code.

## How good it is

`holdout` measures it on pairs it isn't given: FO4-CommonLib's and libxse's hand-made OG and NG pairs, libxse's NG and
1.11.x pairs, and a fifth of the VR Address Library.

| Exes | Known | Found | Says otherwise | Open |
|---|---:|---:|---:|---:|
| 1.10.163 and 1.10.984 | 809 | 682 | 20 | 107 |
| 1.10.984 and 1.11.240 | 65 | 63 | 1 | 1 |
| 1.10.163 and VR, functions | 8,736 | 8,586 | 7 | 143 |
| 1.10.163 and VR, data | 10,252 | 9,919 | 145 | 188 |

"Says otherwise" is a disagreement, not an error of one side: the 17 functions among NG's 20 include NG IDs that
FO4-CommonLib or libxse bound to another function, and for each the support is on the matcher's side. Many of VR's 145 are strings, which the
library gives another string's ID.

The 20-instruction limit is from the same measurement. Without the rule, small functions with no caller or slot that
agrees were right 59 times and wrong once; larger ones 191 times, never wrong.

## Output

**`backlog.jsonl`** has one line per open libxse function of the ledger. A slice takes its IDs from here.

| Field | Content |
| --- | --- |
| `name`, `libxse_id`, `slice` | The ledger row |
| `ids` | `ng`, `ae` where 1.11.x moved it, and `og` when the match passed |
| `og` | `verdict`: `match`, `manual` (with the best `candidates`), `none`. Then the OG `id` and `rva`, the `similarity`, the `size` of both in instructions, and the `support` per kind as agreed/total |
| `vr` | `in_library`: whether the VR CSV has the OG ID. If so, whether that address is the same function (`same`, `different`, `open`); if not, the VR `rva` the matcher finds, for a `VariantID`. `database` is the address-library database's name there: another function's name asks for a look |

**`check`** exits 1 on an ID the Address Library lacks (or the VR CSV, for a `RelocationID`'s third), a function's ID that is at no function's start, two IDs of
different things, and a pair nothing proves. A pair of the last kind is settled by hand: an entry
`{"by": "manual", "result": "<how>"}` in the `evidence` of a ledger row with the same `og` and `ng` IDs. A "different" verdict that
reading the code proved wrong goes in `accepted.toml` (the relocation's name, its two IDs, the reason and the evidence): `check`
lists it apart and doesn't fail on it. It also lists the functions
Bethesda's 1.11.221 PDB names otherwise. FO4-CommonLib itself doesn't pass yet, so a slice checks its own relocations
with `--since <the commit the port's branch started at>`. The RTTI and vtable tables are only checked with `--tables`.

## Files

| File | What |
| --- | --- |
| `id_match.py` | The command line |
| `functions.py` | Disassembles an exe into its functions, and the cache |
| `exes.py` | An exe with its Address Library, its functions, and the names of its data |
| `match.py` | The matcher: spreading, the support of a pair, the gate |
| `runs.py` | Runs of the matcher, in parallel |
| `backlog.py`, `check.py`, `holdout.py` | The commands |
| `accepted.toml` | The "different" verdicts of `check` proven wrong, with their reason and evidence |

`tests/test_baseline.py` runs the matcher on the real exes, which takes about 20 seconds; it is skipped until `cache/`
has them.
