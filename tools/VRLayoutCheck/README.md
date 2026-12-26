# VRLayoutCheck

Checks what FO4-CommonLib declares of the game's classes against the game's exes: sizes, member offsets, virtual
function slots, and the arguments of the functions it binds. It reads the decrypted exes, so the game isn't running.

```bash
py -3.13 tools/VRLayoutCheck/layout_check.py check --since e7f6d8e     # the classes declared otherwise since a commit
py -3.13 tools/VRLayoutCheck/layout_check.py check PlayerCamera        # one class, or a header; without any, all
py -3.13 tools/VRLayoutCheck/layout_check.py show PlayerCamera         # field by field and slot by slot, flat and VR
py -3.13 tools/VRLayoutCheck/layout_check.py signature Actor.h         # what the code reads and returns; --runtime ae for flat
py -3.13 tools/VRLayoutCheck/layout_check.py overloads                  # overloaded virtuals against the game's slots
```

`check` exits 1 when an exe contradicts a class and the finding isn't [accepted](#accepted-findings). A slice checks
its own classes with `--since`. `signature` exits 1 the same way when a function's code contradicts its declaration, on the
runtime `--runtime` names: the static gate runs it for all four. `--quick` checks the flat layouts on 1.10.163 only, instead of on all three flat versions.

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

A slot's new place comes from the functions IDMatch pairs, in the class and in every class derived from it, by majority.
A slot without one is placed between its neighbours when both vtables have as many there. A vtable without a pair has
no say.

A field is *confirmed* when the VR offset the game uses is the declared one. Two thirds of the functions that use it
must agree. A field no shared function uses stays unproven, and so does a class without RTTI.

**Notes** don't fail the check. They are weaker: functions that differ between flat and VR are aligned block by block,
which can be one field off in a long run of equal stores, so against a declaration they count only next to a field that
is known to have moved as far. For a class others derive from, a larger size may be a derived class's.

## Accepted findings

[accepted.toml](accepted.toml) has the findings that were looked at and are right to leave, such as a size only 1.11.x
has. `check` lists them with their reason and doesn't fail for them. An entry gives the `class`, the `runtimes`, the
`kind`, the `reason` with its evidence, and the facts of the finding, all of them:

| Kind | Facts |
| --- | --- |
| `allocation` | `declared`, `game`: the sizes allocated |
| `end` | `declared`, `writes`: each `[offset, width]` past the end |
| `base` | `base`, `declared`, `game` |
| `vtable` | `part`, `declared`, `game`: the numbers of functions |
| `padding` | `at`, `width` |
| `field` | `fields`: all of them, then the first one's `declared`, `game` and `flat` |
| `slots` | `part`, `slots`: the functions as the report has them |
| `wrapper` | `function`, `flat`, `declared`, `game`: the slots |
| `overloads` | `name`, `better`: each declaration in another's slot, with the one that fits there (the `overloads` check) |
| `signature` | `says`: what the report says of the function, which is the entry's `class` |

A finding that changes in any of them fails again. A check of all classes, or of all overloads, reports the entries that match nothing any
more as stale.

## Signatures

**`signature`** lists the argument registers a function reads before it writes them, with the width; the ones it only
hands on; the stack arguments; and what is in the result register. It compares them with the declaration, or with the
`func_t` a wrapper spells out. It reads VR, or the version `--runtime` names: a function can take more on one version
than on another. It narrows [the manual read](../../docs/static-analysis.md) and doesn't replace it.

It also reads up to 40 of the function's callers in the game:

- An argument the function ignores is fine when most callers fill its register in, and for a look when they don't.
- The result is where the callers read it, as wide as they read it: a `bool` they read all of `rax` of is a pointer.

An argument the compiler passes as a value in its register must not be used as an address, in the function or in one it hands
the argument to. A class with a copy constructor of its own is passed as the address of a copy, another one of 1, 2, 4 or 8
bytes in the register: when the game's class has the constructor and the library's hasn't, the game reads the value as an
address. Declare `const T&`. Virtual functions aren't bound, so `signature` doesn't see theirs.

A class returned by value goes through a buffer whose address the function gets in `rdx` (`rcx` for a static function)
and returns. A static function that returns one of 1, 2, 4 or 8 bytes that way is for a look: only the compiler knows
whether the class is trivial, and a trivial one would be in `rax`.

A finding that was judged and is right to leave has an entry in [accepted.toml](accepted.toml), and is listed only when
its function is asked for. The command exits 1 when a contradiction ("The code says otherwise") has no entry there; a
finding for a look never fails it.

## Overloaded virtual functions

MSVC groups a class's new virtual functions of one name at the first declaration of that name and lays them out in the
reverse of their declared order. The layout dump names a slot by its function's name only, so `check` can't see a class
that declares overloads in the game's slot order: each call reaches another overload's function.

**`overloads`** declares each overload again in a class derived from its owner, takes a pointer to it, and reads the slot
from the thunk MSVC makes for that pointer (`??_9…$B<offset>A`), for VR and for flat. It then scores the game's function
in each slot against each declaration of the set: arguments read past the declared ones count most, then float against
integer registers, then what the function does through an argument (a string read by bytes, an object's vtable read, an
out reference written at its width, a pointer read narrower than 8 bytes), followed into the functions it hands it to.
A class's own stub that reads nothing gives way to the overrides of the classes derived from it. It exits 1 when another
order of the set fits the game's functions clearly better than the declared one; a set whose functions the code can't
tell apart (identical bodies, no vtable without RTTI, as Scaleform's) is listed, not failed. `--all` lists every set. A set of up to eight
overloads is tried in every order; a larger one goes through a search that gives the same verdicts.

## The known cases

`tests/test_baseline.py` checks them on the real exes, in about 15 seconds; it is skipped until the cache has them.

| Case | What the exes show |
| --- | --- |
| `PlayerCharacter` | Allocated with `0xE10` bytes on flat and `0x12B0` on VR; `0x470` more in front of `firstPerson3D` |
| `NiNode::children` | `0x120` on flat, `0x160` on VR |
| `MessageBoxMenu::currentMessage` | At `0xF8` on VR and at `0xE8` on flat |
| Vtable shifts | `NiObject` +2, `NiAVObject` +3, `BSInputEventUser` +3 |
| BethesdaGhidraScripts' claim of one more virtual in `PlayerCharacter` | There are three, at `0xD1`, `0x10F` and `0x123`, and they are `Actor`'s |

## Files

| File | What |
| --- | --- |
| `layout_check.py` | The command line |
| `accepted.py`, `accepted.toml` | The accepted findings, and matching them |
| `headers.py` | Compiles the headers and reads the layout dump |
| `flow.py` | Follows a function's arguments through its code |
| `binary.py` | An exe's classes: RTTI, vtables, sizes, constructors, and the offsets their functions use |
| `shift.py` | Where the fields and slots of a class went from one exe to another |
| `check.py` | Compares the declared classes with all of that |
| `signature.py` | Compares the bound functions' declarations with their code |
| `callers.py` | What the game's calls of a function pass it and read of its result |
| `overloads.py` | The slots MSVC gives overloaded virtual functions, against the game's functions in them |
