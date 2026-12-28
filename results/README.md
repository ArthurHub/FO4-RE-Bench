# results/

The latest probe outcomes per runtime, one file each: `vr-1.2.72.json`, `flat-1.10.163.json`, `flat-1.10.984.json`,
`flat-1.11.240.json`. The bench DLL writes them itself during a run (its `run` / `results` devbench actions): as each
probe ends, it merges the outcome into its runtime's file under `<slice>/<name>` (a temp file renamed over the old one, so a
crash later in the run keeps it), with the run, the time, the bench version (`benchVersion`)
and the FO4-CommonLib commit it was built from (`+dirty` when that tree had changes). A probe that a
need kept from running leaves its last outcome in place; one that skips itself is recorded as skipped.

A regression run overwrites the outcomes it ran, and the ledger stays as it is. The files are committed with the probes
they prove. The DLL finds this folder by the path it was built with, so a DLL built from another checkout
writes there instead.
