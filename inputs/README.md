# inputs/

Everything the RE tools read is here or named by a path here. `py -3 tools/setup_inputs.py` checks it.

| Path | What | In git |
| --- | --- | --- |
| `exe/` | The four decrypted game exes: `Fallout4VR-1.2.72.exe`, `Fallout4-1.10.163.exe`, `Fallout4-1.10.984.exe`, `Fallout4-1.11.240.exe` | No |
| `addresslib/` | Every flat Address Library `.bin`, 1.10.130 to 1.11.240 | No |
| `vr-csv/<release>/` | The VR Address Library CSV, `version-1-2-72-0.csv`, of each release in use: 1.14.0, the minimum FO4-CommonLib requires, and 1.13.1, kept only to test the startup message | No |
| `name-lists/` | Where a name list by somebody else can lie, such as `[name_list_240]`'s. Optional, and not in the manifest | No |
| [manifest.toml](manifest.toml) | Name, size and SHA-256 of every file in the three folders above, and where each comes from | Yes |
| [sources.example.toml](sources.example.toml) | The source trees to name, with example paths | Yes |
| `sources.toml` | This machine's paths to those trees, made from the example by the setup script | No |

The game exes and the Address Library files are other people's to distribute, so they are never committed. A new
input is added to `manifest.toml` by hand: `py -3 tools/setup_inputs.py --hash inputs/<path>` prints its entry.
