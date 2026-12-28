# ProbePlan

The probes a change needs, for each game, as the `probes=` of one [run](../../docs/probes.md#plans). Use it after a change of
FO4-CommonLib or of the bench's probes, in place of a full run ([what to run when](../../docs/method.md#what-to-run-when)).

```bash
py -3.13 tools/ProbePlan/probe_plan.py --since <commit>                         # what FO4-CommonLib changed since its commit
py -3.13 tools/ProbePlan/probe_plan.py --since <commit> --bench-since <commit>  # and the bench's own changed probes
py -3.13 tools/ProbePlan/probe_plan.py --bench-since <commit> --game ae --why   # one game, with why each probe is taken
```

Both compare with the working tree, uncommitted changes included. It takes about 15 seconds and reads no game.

```text
$ py -3.13 tools/ProbePlan/probe_plan.py --since 2c1c97e8 --game ae
FO4-CommonLib since 2c1c97e8: 50 functions, variables and classes changed
  changed outside them, so not looked up: CommonLibF4/include/RE/Bethesda/BSPointerHandle.h

ae: 20 probes
  run safety=mutating probes="[full], setup/qasmoke, setup/gun, R15a/vrmods-sites, ..., [outside], setup/sanctuary, setup/gun, R22/own-land, ..."
  named by many probes and in no evidence, so choose one: PauseMenu::TogglePauseMenu (14, such as R34/block-pause)
  no probe reaches 7: LOADED_CELL_DATA, hknpVehicleWheelCollide::CollideWheels, ...
```

Exit 0, 1 when a changed binding is left to you (no probe reaches it, or many name it), 2 when an input can't be read.

## What it takes

- **A changed binding** is a function, a variable such as a hook site, or a class whose code isn't what it was. Comments, `// VR:` markers
  and formatting don't count. Its probes are those that its ledger rows name in their evidence. Without evidence they are the ones whose code
  names it. A game whose `ids` in the row are empty needs none.
- **A changed probe** is one whose registration changed, or a function, class or constant that it leads to, in its own file or in
  one that it includes.
- **The set-up** comes from the [plans](../../plans/). The call is the plan `full` cut down to these probes, so each runs in the place, the order and
  as often as in a full run, and those that load a save come last. `setup/wands` stays only where a probe needs the wands.
- What `full` doesn't have gets a line of its own: the probes of the plans `travel` and `types`, which want another session, crashy ones, which
  run alone, and those in no plan, with the plan's reason.

## Traps

- **Evidence can be old.** A row names every probe that ever passed for it; one that no longer exists is left out.
- **A method's name is a guess.** `world->Step()` can be another class's. Those bindings are listed: look which one the probe calls.
- **A change of a macro or an ID table** belongs to no function, so its file is only named.
- A binding that was removed isn't mentioned: the build finds its users.
- `--why` says which binding or change took a probe, `--all` prints the long lists in full.

## Files

| File | What |
| --- | --- |
| `probe_plan.py` | The command line |
| `changes.py` | What changed since a commit, and the probes that judge a changed binding |
| `probes.py` | The probes as the sources register them, and the plans cut down to some of them |
