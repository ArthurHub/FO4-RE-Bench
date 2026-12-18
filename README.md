# FO4-RE-Bench

A mod on the [FO4 Common Framework](external/FO4-CommonFramework/README.md) that hosts reverse-engineering tools and
runtime probes for FO4-CommonLib, on Fallout 4 VR and flat Fallout 4. It is never shipped.

One source builds two DLLs:

| Build | Code name | Display name | devbench tool |
| --- | --- | --- | --- |
| Fallout 4 VR 1.2.72 | `REBenchFO4VR` | RE Bench FO4 VR | `rebenchfo4vr` |
| Flat Fallout 4 1.10.163, 1.10.984, 1.11.240 | `REBenchFO4` | RE Bench FO4 | `rebenchfo4` |

## Setup

Needs Visual Studio 2022 or 2026 (x64), CMake 4.2+, `VCPKG_ROOT` set to a vcpkg checkout, Python 3.11+ and Git.

1. **Submodules.** `git submodule update --init --recursive`. The framework (`external/FO4-CommonFramework`) and its
   FO4-CommonLib (`external/FO4-CommonFramework/external/FO4-CommonLib`) are the copies the port is written in.
2. **Inputs.** Run `py -3 tools/setup_inputs.py`. It checks `inputs/` against [inputs/manifest.toml](inputs/manifest.toml)
   and, for each file missing, different or unexpected, prints what it is and where to get it:
   - `inputs/exe/`: the four game exes, decrypted with [Steamless](https://github.com/atom0s/Steamless).
   - `inputs/addresslib/`: every flat Address Library `.bin`, 1.10.130 to 1.11.240, from
     [Address Library for F4SE Plugins](https://www.nexusmods.com/fallout4/mods/47327) (the All in One file).
   - `inputs/vr-csv/<release>/version-1-2-72-0.csv`: the VR Address Library CSV of each release in use, from
     [VR Address Library for F4SEVR Plugins](https://www.nexusmods.com/fallout4/mods/64879).

   On its first run it also makes `inputs/sources.toml` from [inputs/sources.example.toml](inputs/sources.example.toml):
   the paths of the source trees the tools read (the Modding-Reference library, libxse, the address-library database,
   f4sevr). Edit the paths there where your machine differs. Fill what it lists and run it again until it prints
   `PASSED`.
3. **Presets.** Copy `CMakeUserPresets.json.template` to `CMakeUserPresets.json`, delete its comment block, and set each
   `COPY_PLUGIN_BASE_PATH` to the test installs' MO2 mod folders: the VR one for `custom`, the flat ones for
   `custom-flat`.
4. **Build and deploy.** Each build copies the DLL and PDB to `<path>/F4SE/Plugins/`:

   ```sh
   cmake --preset custom && cmake --build --preset custom-debug             # VR
   cmake --preset custom-flat && cmake --build --preset custom-flat-debug   # flat
   ```

5. **Test installs.** Each has devbench, its game's Address Library and the MO2 launch plugin
   (`devbench_launch.py` in the instance's `plugins\` folder), with the bench's mod folder enabled. MO2 only launches
   the games: no tool reads a file from an MO2 or game folder.

## License

[GPL-3.0-or-later](LICENSE) WITH [Modding Exception AND GPL-3.0 Linking Exception (with Corresponding Source)](EXCEPTIONS.md),
the framework's terms.
