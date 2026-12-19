# VRLayoutCheck

Checks what FO4-CommonLib declares of the game's classes against the game's exes: sizes, member offsets, virtual
function slots, and the arguments of the functions it binds. It reads the decrypted exes, so the game isn't running.

```bash
py -3.13 tools/VRLayoutCheck/layout_check.py check --since e7f6d8e     # the classes declared otherwise since a commit
py -3.13 tools/VRLayoutCheck/layout_check.py check PlayerCamera        # one class, or a header; without any, all
py -3.13 tools/VRLayoutCheck/layout_check.py show PlayerCamera         # field by field and slot by slot, flat and VR
py -3.13 tools/VRLayoutCheck/layout_check.py signature Actor.h         # what the VR code reads and returns
```

`check` exits 1 when an exe contradicts a class. FO4-CommonLib itself doesn't pass yet, so a slice checks its own
classes with `--since`. `--quick` checks the flat layouts on 1.10.163 only, instead of on all three flat versions.

A run takes about 30 seconds. It needs Visual Studio's C++ tools, a configured bench build (for the libraries the
headers include), and `capstone` for the first run, which follows every function of the four exes and keeps the result
in `tools/IDMatch/cache/`.

## Where the evidence is from

- **The headers** are compiled with MSVC's `/d1reportAllClassLayout`, for VR, for flat and for both at once. Those are
  the offsets a mod really uses.
- **RTTI** gives each class's bases with their offsets, and its vtables with their lengths.
- **Allocations** give sizes: the constant passed to the allocator, where the class's constructor gets the result.
- **The code** gives offsets. Every function's arguments are followed through its registers and stack, so each read
  and write behind `this` is known.
- **Flat against VR** is the strongest check. IDMatch pairs the functions of 1.10.163 and VR, whose code is the same but
  for the offsets that moved. So each pair says where a flat field or virtual function is on VR.

## What it reports

| Finding | When |
| --- | --- |
| size | The game allocates another size, or the constructor writes past the declared end |
| base | RTTI has a base class at another offset |
| padding | Two or more of the class's functions use bytes the compiler only put in as padding: a field is missing |
| field declared at | The functions that use the field on flat use another offset on VR. Neighbours that moved as far are one finding |
| slots | A virtual function is declared in another slot than VR has it, in the class or in a `RelocateVirtual` wrapper |

A field is *confirmed* when the VR offset the game uses is the declared one. Two thirds of the functions that use it
must agree. A field no shared function uses stays unproven, and so does a class without RTTI.

**Notes** don't fail the check. They are weaker: functions that differ between flat and VR are aligned block by block,
which can be one field off in a long run of equal stores, so against a declaration they count only next to a field that
is known to have moved as far. For a class others derive from, a larger size may be a derived class's.

**`signature`** lists the argument registers a VR function reads before it writes them, with the width; the ones it only
hands on; the stack arguments; and what is in the result register. It compares them with the declaration, or with the
`func_t` a wrapper spells out. It narrows the manual read of plan §5.4 and doesn't replace it.

## The plan's known cases

`tests/test_baseline.py` checks them on the real exes, in about 15 seconds; it is skipped until the cache has them.

| Case | What the exes show |
| --- | --- |
| `PlayerCharacter` | Allocated with `0xE10` bytes on flat and `0x12B0` on VR; `0x470` more in front of `firstPerson3D` |
| `NiNode::children` | `0x120` on flat, `0x160` on VR |
| `MessageBoxMenu::currentMessage` | VR's constructor writes at `0xE8`, `0xF0` and `0xF8`, past the declared end; flat's only at `0xE8` |
| Vtable shifts | `NiObject` +2, `NiAVObject` +3, `BSInputEventUser` +3 |
| BethesdaGhidraScripts' claim of one more virtual in `PlayerCharacter` | There are three, at `0xD1`, `0x10F` and `0x123`, and they are `Actor`'s |

## Files

| File | What |
| --- | --- |
| `layout_check.py` | The command line |
| `headers.py` | Compiles the headers and reads the layout dump |
| `flow.py` | Follows a function's arguments through its code |
| `binary.py` | An exe's classes: RTTI, vtables, sizes, constructors, and the offsets their functions use |
| `shift.py` | Where the fields and slots of a class went from one exe to another |
| `check.py` | Compares the declared classes with all of that |
| `signature.py` | Compares the bound functions' declarations with their code |
