# RoundClose

The steps that end a round of work on FO4-CommonLib: from the probes' outcomes in `results/` to the headers' `// VR:`
markers and the ledger's rows. A round's rows are drafted in a JSON file while the work goes on, and written in one go.

```bash
py -3.13 tools/RoundClose/round_close.py outcomes vr --slice R28              # what didn't pass
py -3.13 tools/RoundClose/round_close.py credit rows.json --probes "R28_*"    # which probe judges which row
py -3.13 tools/RoundClose/round_close.py mark rows.json                       # `// VR: checked` to `tested` or `verified`
py -3.13 tools/RoundClose/round_close.py close rows.json                      # the rows into the ledger
```

**`credit`, `mark` and `close` write nothing without `--write`**, and never while they have a problem to show. The exit
code is 0, 1 when something is wrong (a failed probe, a function without a probe, a problem), or 2 when an input can't be
read.

A round's end, in this order:

1. The probes have run on each game: `outcomes vr`, `outcomes ae`. `--since 2026-12-26T06:45` (UTC) leaves out old runs.
2. `credit`, then with `--write`. It puts into each draft the probes that call its function, by exe. For each one it asks for a word:
   `proof?`. Read the probe and write `"proof": "effect"`, `partial` with its `gap`, `result` or `ran` into the draft
   ([kinds of proof](../../docs/method.md#kinds-of-proof)). `partial` and `result` say in `gap` what wasn't checked. What only a watch saw
   gets `watched` by itself. A class or a layout needs no word, but its probe has to have met it on each game it is credited on.
3. `mark --write`, then commit FO4-CommonLib.
4. `py -3.13 tools/Gates/gates.py static --since <commit> --skip ledger` passes.
5. `close --layout-checked --write`. Then `tools/LibxseSync/libxse_sync.py update` and `check`.

```text
$ py -3.13 tools/RoundClose/round_close.py outcomes ae --slice R28
skipped R28/havok-heap 2026-12-26T15:45:16Z | skipped: a mod's allocator is in place of the heap
20 probes on ae: 19 passed, 1 skipped

$ py -3.13 tools/RoundClose/round_close.py credit rows.json --probes "R28_*"
21 probes in 4 files
NONE fn hkUFloat8::GetEncodedFloat: nothing calls it
claim fn hkUFloat8::GetEncodedFloat: nothing shows that r28/havok-bits-floats calls it
1 rows without a probe

$ py -3.13 tools/RoundClose/round_close.py close rows.json
  ...
PROBLEM: type bhkThreadMemorySource: ported, but none of its probes passed
549 changes, 6 notes, 1 problems; NOT written: solve the problems first
```

## The drafts

A list of rows, with a ledger row's fields and these:

| Field | What |
| --- | --- |
| `name`, `kind`, `status` | Needed. They find the ledger's row; `libxse_id` or `source` tells rows of one name apart |
| `new` | `true` for a row the ledger doesn't have yet; it needs `source` and `slice` |
| `exe` | What the exes show, in a sentence: becomes the row's evidence |
| `probes` | The probes that judge it, as `"R28/havok-heap"` |
| `by` | The same by exe, from `credit`: `{"vr": [...], "ae": [...]}`. A flat exe it lacks takes `ae`'s |
| `proof` | How well the probe proves it: a word, or `{"kind": "partial", "by": "R28/havok-heap", "gap": "the second answer"}`. `by` is filled in when it's left out |
| `reopen` | `true` to set a ported row back |

The marker comes from the header and each probe's outcome from `results/`, not from the draft.

## Traps

- **A probe that was skipped proves nothing.** A mod of the test install can keep one from judging (a memory manager in
  place of the game's). Run it in a session without the mod, keep that results file, and give it with
  `--results vr=<file>`: what passed there counts too.
- **A watching probe passes without having seen every function it watches.** Its notes say `0 calls` for those, and `credit --write`
  then takes the draft's claim away: the marker stays `checked`. Don't skip that step.
- **A probe that passed on a game says nothing of what that game doesn't have.** `credit` leaves a game out when the row's `ids` give
  the function or global nothing there (1.11.240 takes 1.10.984's ID), and `close` writes no evidence for it. A game that the `ids`
  don't name isn't left out: write `"vr": null`, not nothing.
- **A class counts only where the run met it.** For a `type` or `layout` row `credit` reads the notes of each game's run: `Class: 0x18 x4`
  or `Class::member: 3 ok` met it, `0 ok`, `not judged` or a class noted on the other game alone didn't. A probe whose notes name no
  class counts when its code names it. When neither does, it is `NONE`: give the probe in `by`, for the games where you know it.
- **A probe has what its own body leads to**: the functions, classes and tables of its file and of what it includes that it names, and what those
  name in turn. What a neighbor in the same file calls isn't its. A local variable with a helper's name hides the helper.
- **What a run's message lists as "not judged" isn't judged**, whatever its notes count: a probe can make some checks of a function and then find
  that the scene lacks the rest. `credit` takes the message's word.
- A probe that counts its checks by function (`TES::CanAttach3D: 379 ok`) didn't judge a function it calls but doesn't count, nor one with
  `0 ok`. A count judges what a draft claims even where the code calls it by another name, as a functor's `operator()`.
- **`credit` reads code, not intent.** A method called on an object (`world->Step()`) can be another class's method of
  that name. It counts for a probe the draft claims; else it is printed as a lead. Add the probe to `probes` when it is right.
- **`mark` goes by VR only.** A pass on flat never makes a marker `tested`, and `broken` stays as it is.
- **`--layout-checked` is your word** that the static gates passed at `--commit` (default HEAD); nothing checks it.
- **A function whose effect nobody saw isn't tested.** `mark` leaves one with the word `watched`, `result`, `ran` or `none` at `checked`, and
  stops at one without a word. A hook site needs `"proof": {"kind": "site", "place": "aligned"}`, `read` or `mod`: without a place it stays
  `checked`. `close` refuses them when the header says `tested` anyway. A row that has a word keeps it unless the draft gives a better one. When
  a new probe proves more, give the new word.
- **A draft's `reading`** (`result`, `date`, `by`, `read`, `compared`) goes into the row with a hash of the declaration as the header has it, so
  correct the header first. With `agrees` or `corrected`, `mark` turns `tested` into `verified`; what is `checked` needs its proof first.
- `close` twice adds nothing twice.

## Files

| File | What |
| --- | --- |
| `round_close.py` | The command line |
| `rows.py` | Reads the drafts and the results |
| `credit.py` | Which probe calls, or saw called, which function |
| `close.py` | The markers and the rows, as a plan that the command line prints or writes |
