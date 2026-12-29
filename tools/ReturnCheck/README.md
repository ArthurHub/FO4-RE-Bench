# ReturnCheck

Finds the functions FO4-CommonLib declares with a result or an argument the code doesn't have: a `bool` that nothing sets, a
pointer that is a flag, a reference to another class. Such a binding passes the address and signature checks, and a probe that
only calls it.

```bash
py -3.13 tools/ReturnCheck/return_check.py check                       # every bound function on the four exes
py -3.13 tools/ReturnCheck/return_check.py check PowerArmor.h          # only the ones in these headers
py -3.13 tools/ReturnCheck/return_check.py check --runtime vr ae       # only these exes
py -3.13 tools/ReturnCheck/return_check.py check --looks               # also what is only worth a look
py -3.13 tools/ReturnCheck/return_check.py show "GetInteraction"       # what each way out leaves in the result register
```

`check` takes under a minute. `--out FILE` writes one JSON line per finding, `--commonlib FOLDER` reads another copy of
FO4-CommonLib. It reads the exes through IDMatch's `cache/` and compiles the headers as VRLayoutCheck does, so the bench must be
configured. It ends with `PASSED` or `FAILED`: exit 1 is a finding that [accepted.toml](accepted.toml) doesn't have, exit 2 an
input that can't be read.

## How it decides

From each `ret`, and each jump into another function, it walks the code back to what was put into the result register: a flag, a
load of so many bytes, an address, a constant, or nothing. It follows copies, saved registers and the functions that are called.
What an unlock, a destructor or a function declared `void` leaves behind is no result. The arguments are followed forward, `this`
and references also into the functions they are handed to.

| Rule | Level | The code |
| --- | --- | --- |
| `nothing` | wrong | leaves no result at all |
| `sometimes` | wrong | leaves none on some ways out |
| `width` | wrong | gives a pointer for a `bool`, a flag for a pointer, a `double` for a `float`; other widths are a look |
| `upper` | wrong | sets fewer bytes than declared, so the rest is what was there before |
| `register` | wrong | its callers read `xmm0`, and a whole value is declared |
| `reach` | wrong | uses `this`, or a class passed by reference, past the class's end |
| `wide`, `address` | wrong | reads more bytes than the argument has, or uses a number as an address |
| `pointer`, `float` | wrong | reads only part of a pointer, or a float of the other width |
| `flag`, `callers` | dropped | gives a flag, or a value its callers read, and `void` is declared |
| `constant` | look | gives the same value each time: a probe can't see the other answer |
| `flag`, `narrow` | look | gives 0 or 1, or one byte, for a wider number |
| `writes` | look | stores through a `const` reference or into a class passed by value: the caller may want what is stored |
| `grown` | look | uses `this` past the class's end on 1.10.984 or 1.11.240 only, where the class has more members |

A wrong or dropped finding fails the check until the declaration is changed or the finding is accepted. An accepted entry holds
for one name, rule and type, so a changed declaration is judged anew; `check` names the entries nothing is found for any more.

`signature` of [VRLayoutCheck](../VRLayoutCheck/README.md) already compares how many arguments are read, which of them are floats,
and classes passed by value, so this check leaves those alone.

## Traps

- **Read each exe's own function to its `ret`.** A caller can make the flag itself from what a function without a result filled in:
  TESObjectREFR::GetInteraction does, and the ExtraDataList function of the same name gives nothing.
- **What it can't see:** a result that comes from a virtual function or an import; a name or an argument order that is wrong with
  the right types; a class passed by pointer, which may be an array or a derived class; the fifth argument and later ones.
- **A class with virtual functions** passed by reference isn't measured: the object is often of a derived class.
- **A body that calls one address with two types** (one per runtime) is judged by the type its first relocation names.
- **A small class as a result** goes through a hidden buffer when it isn't trivial. Where neither the type nor the code tells, the
  arguments behind it aren't judged.

## Files

| File | What |
| --- | --- |
| `return_check.py` | The command line, one process per exe, and one finding from the four |
| `sources.py` | Walks the code back to where a register's value comes from |
| `arguments.py` | What a function does with its arguments, and that against their types |
| `declared.py` | What a declared type is: its kind, its bytes, its class |
| `judge.py` | A result against its declared type |
| `accepted.toml` | The findings read by hand, with reason and evidence |

`tests/test_baseline.py` reproduces the declarations that were wrong, and a right one of the same name. It is skipped until the
cache has the exes.
