# FO4-RE-Bench

A mod on the [FO4 Common Framework](external/FO4-CommonFramework/README.md) that hosts reverse-engineering tools and
runtime probes for FO4-CommonLib, on Fallout 4 VR and flat Fallout 4. It is never shipped.

One source builds two DLLs:

| Build | Code name | Display name | devbench tool |
| --- | --- | --- | --- |
| Fallout 4 VR 1.2.72 | `REBenchFO4VR` | RE Bench FO4 VR | `rebenchfo4vr` |
| Flat Fallout 4 1.10.163, 1.10.984, 1.11.240 | `REBenchFO4` | RE Bench FO4 | `rebenchfo4` |

## Setup

Needs Visual Studio 2022 or 2026 (x64), CMake 4.2+, and `VCPKG_ROOT` set to a vcpkg checkout.

```sh
git submodule update --init --recursive
cp CMakeUserPresets.json.template CMakeUserPresets.json   # then set each COPY_PLUGIN_BASE_PATH, and delete its comment block
cmake --preset custom && cmake --build --preset custom-debug             # VR
cmake --preset custom-flat && cmake --build --preset custom-flat-debug   # flat
```

## License

[GPL-3.0-or-later](LICENSE) WITH [Modding Exception AND GPL-3.0 Linking Exception (with Corresponding Source)](EXCEPTIONS.md),
the framework's terms.
