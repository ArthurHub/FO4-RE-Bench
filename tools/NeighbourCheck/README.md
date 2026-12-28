# NeighbourCheck

Finds the VR addresses FO4-CommonLib states that are a neighbour of the right one. Tiny setters, getters and globals beside
each other look alike, so an address that is one place too far passes the address, signature and layout checks, and a probe
that only watches or runs it.

```bash
py -3.13 tools/NeighbourCheck/neighbour_check.py check                    # every stated VR address
py -3.13 tools/NeighbourCheck/neighbour_check.py check DrawWorld.h        # only the ones in these headers
py -3.13 tools/NeighbourCheck/neighbour_check.py pair 304631 0x284F070    # one pair: a 1.10.163 ID and a VR address
py -3.13 tools/NeighbourCheck/neighbour_check.py power                    # how many made-up neighbours it finds
```

`check` takes about a minute. `--out FILE` writes one JSON line per address, `--commonlib FOLDER` reads another copy of
FO4-CommonLib. It reads the exes through IDMatch's `cache/` and writes nothing else. It ends with `PASSED` or `FAILED`: exit 1
is a wrong address or hook site, exit 2 an input that can't be read. [Gates](../Gates/README.md) runs it as `neighbours`.

## How it decides

It compares 1.10.163 with VR, and 1.11.240 with VR. The stated addresses are never evidence themselves, so a row that is one
place too far as a whole doesn't support itself.

| Evidence | What it is |
| --- | --- |
| `reference` | A function both exes have refers to the address at the same instruction of both |
| `vtable` | Both functions are in the same slot of the same class |
| `body` | What the function calls and reads itself, without what its neighbours use too |
| `code` | The same instructions and constants as no neighbour has |

| Verdict | What it means |
| --- | --- |
| `confirmed` | The evidence of an exe agrees and the other's doesn't contradict |
| `wrong` | The same places lead to another address: `twins` names it when a place refers to the flat one |
| `site` | The function is right, but the hook site's offset is another instruction's |
| `disputed`, `mixed` | The exes, or the places of one, say different things: read the code |
| `open` | No evidence: nothing both exes have refers to it, or only VR has it |
| `by hand` | [accepted.toml](accepted.toml) says what reading the code showed. An entry holds for one name at one address |

Vtables, RTTI and settings are judged by the name the exe has for them.

## What it is worth

`power` judges the address after each confirmed one, which is wrong by construction. It never confirmed one
of these; of the larger functions without such a neighbour it confirmed a few (DeferredLightsImpl's), so it is no proof there:

| Compared with | Globals | Tiny functions | Functions with a near-identical neighbour |
| --- | --- | --- | --- |
| 1.10.163 | 204 wrong, 1 mixed | 146 wrong, 5 open | 233 wrong, 9 open |
| 1.11.240 | 91 wrong, 1 open | 113 wrong, 12 open | 168 wrong, 17 open |

## Traps

- **1.10.163 is almost VR's code, 1.11.240 is not.** When they disagree, 1.10.163 was right in every case read so far.
- **A function that VR splits or folds** gives `wrong` or `disputed` for a right address.
- **A global reached through a getter and an offset** has no reference of its own.
- **A right address says nothing about its use:** VR may keep a global that its code no longer reads.

## Files

| File | What |
| --- | --- |
| `neighbour_check.py` | The command line, the scopes and the verdict over both exes |
| `bindings.py` | Reads the stated VR addresses and hook sites from the headers |
| `align.py` | Aligns two builds of a function, and says which references are sure |
| `judge.py` | The evidence for one pair of addresses |
| `names.py` | Vtables, RTTI, settings and singletons by name |
| `accepted.toml` | The verdicts read by hand, with reason and evidence |

`tests/test_baseline.py` reproduces four addresses that were one place too far, and is skipped until the cache has the exes.
