# results/

The latest probe outcomes per runtime, one file each: `vr-1.2.72.json`, `flat-1.10.163.json`, `flat-1.10.984.json`,
`flat-1.11.240.json`. The bench DLL writes them itself when a run finishes (its `run` / `results` devbench actions): it
merges each probe's outcome into its runtime's file under `<slice>/<name>`, with the run, the time, the bench version (`benchVersion`)
and the FO4-CommonLib commit it was built from (`+dirty` when that tree had changes). A skipped probe leaves its last
outcome in place.

A regression run overwrites the outcomes it ran, and the ledger stays as it is. The files are committed with the probes
they prove (plan §9). The DLL finds this folder by the path it was built with, so a DLL built from another checkout
writes there instead.
