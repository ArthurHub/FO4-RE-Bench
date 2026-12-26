# HavokReflection

Reads what the game's exes say of Havok's classes. Havok describes each class it can write to a file: its size, its
parent, its enums, and every member with its offset, type and default. The exes still have those descriptions, 953 of them
on each version, Bethesda's own behaviour classes among them, so a Havok class need not be guessed from code when it has one.

```bash
py -3.13 tools/HavokReflection/havok_reflection.py dump vr hknpMotionCinfo      # one class; a name may have a *: 'hknp*Cinfo'
py -3.13 tools/HavokReflection/havok_reflection.py dump vr --json <file>        # every class, for a script
py -3.13 tools/HavokReflection/havok_reflection.py compare og vr                # what two exes describe otherwise
py -3.13 tools/HavokReflection/havok_reflection.py check [class ...]            # FO4-CommonLib's classes against the exe
```

The exes are `og` (1.10.163), `ng` (1.10.984), `ae` (1.11.240) and `vr`, the default of `check`. It reads the exes in
`inputs/` through IDMatch's `cache/`; `check` compiles the headers as VRLayoutCheck does, so the bench must be configured.
A run takes 4 seconds, and a minute or two more when the headers changed.

```text
$ py -3.13 tools/HavokReflection/havok_reflection.py dump vr hknpMotionCinfo
hknpMotionCinfo  size 0x70, version 1
  000 uint16 motionPropertiesId
  002 bool enableDeactivation = True
  004 real inverseMass = 1.0
  ...
1 classes, 11 members

$ py -3.13 tools/HavokReflection/havok_reflection.py check
  ...
862 classes compared, 84 not declared; 3862 members agree, 0 contradict the exe, 35 are for a look, 0 have no name here; 184 enums, 5 for a look
PASSED
```

`check` exits 1 when a class has another size than the exe says, or a member of the same name another offset or size. The
rest is for a look and doesn't fail: a member under another name, one declared as several, an enumerator the library
leaves out. `compare` exits 1 when anything differs; the four exes describe every class alike. Exit 2 is a class, an
exe or a header that can't be read.

## Traps

- **Only classes that Havok can write to a file are described.** `hknpWorld` and most of what works at run time are not.
- **A member marked "not serialized" has its place, and often no type** (`pointer`, `void`): Havok hides what it points at.
- **The members are the class's own.** The parent's come before them; `dump` names the parent.
- **A name can be there more than once.** Old descriptions of a class are kept to read old files. `check` takes the
  largest and newest; `dump` prints all.
- `real` is a float, `half` Havok's 16-bit float, not an integer. `ulong` is 8 bytes.
- A default "a value of its own" is a struct's, which isn't read.

## Files

| File | What |
| --- | --- |
| `havok_reflection.py` | The command line |
| `reflection.py` | Reads the descriptions out of an exe |
| `check.py` | Compares them with FO4-CommonLib's classes and enums |

`tests/test_baseline.py` reads the real VR exe in about 5 seconds; it is skipped until the cache has it.
