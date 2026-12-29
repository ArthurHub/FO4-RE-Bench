# DecompIndex

Looks functions, names and class layouts up in [f4_decomp](https://github.com/momusdigital/f4_decomp), a decompilation of flat
1.10.163 into C++, one function at a time. It is a source like the others: **what it says is a claim until the exe agrees**
([sources](../../docs/sources.md#f4_decomp)). Facts may be taken in your own words. Its code may not be copied.

| Command | What it answers |
| --- | --- |
| `show 1340948 [--types]` | The function's source, its name, and where the name is from. `--types` also prints the classes it declares for itself |
| `show 2267045 --runtime ae` | The same from an ID or a `0x` address of another version (`ng`, `ae`, `vr`) |
| `name "^PlayerCamera::" [--kind pdb]` | Which functions and data have such a name? Exit 1 when none has |
| `callers 1340948`, `callees 1340948` | Who refers to it, and what does it refer to? |
| `class BSSoundHandle [--copies]` | What sizes, offsets and members does the source give the class, and where do its copies disagree? |
| `compare [names\|layouts\|types\|signatures] [--kind pdb]` | What differs from FO4-CommonLib: names, offsets, the members' types, the functions' results and arguments? |
| `pending` | Which open rows of the ledger does it have a name, a source or a layout for? |

```text
$ py -3.13 tools/DecompIndex/decomp_index.py show 1340948
--- 1340948: 1.10.163 0x1ac8110 ID 1340948 BSSoundHandle::Stop, 48 bytes
    ID 1340948
    the source has no name for it
    named BSSoundHandle::Stop (in 6 comments, pdb)
    src/f4staging/f4blk_141ac0000_8_o2.cpp:84 at 8f4beea9, with f4_common.h, BSTArray.h, NiPoint3.h
  ... and the function

$ py -3.13 tools/DecompIndex/decomp_index.py name "^PlayerCamera::Set" --max 3
0x1248ee0 ID 610027 PlayerCamera::SetCameraRoot [pdb, 1959 bytes]
0x1249b50 ID 897393 PlayerCamera::SetEnabled [pdb, 305 bytes]
0x124a340 ID 1240026 PlayerCamera::SetSittingRotation [reference by 1]
10 names match, 3 shown: --max shows more
```

It needs the clone as `[f4_decomp]` in `inputs/sources.toml` ([the entry](../../inputs/sources.example.toml)), at the commit
`source.py` names; a shallow clone will do. It reads git's objects, never the working tree, and runs nothing of the clone. The first
command builds the index in `cache/`: about four minutes, 135 MB. After that a command takes a second or two. A target of another
version than 1.10.163 takes longer, since IDMatch may have to find the function. `compare` and `pending` read
FO4-CommonLib's layouts through VRLayoutCheck, so the bench must be configured. `compare signatures` takes about a minute: it also
reads the exe through [ReturnCheck](../ReturnCheck/README.md) and prints what the code says to each difference. Exit 2 is a target or an input that doesn't exist.

## How far to trust it

Measured at commit 8f4beea9, against the exe and against FO4-CommonLib:

| What | How often right |
| --- | --- |
| A name of kind `pdb`, a virtual function | Its class is one whose vtable has the function: 4,451 of 4,500 (98.9%). Most of the rest are base classes without a vtable |
| A name of kind `pdb`, any function | Of 16 taken at random and read in the exe, none was contradicted, and 10 were shown right by a string, a setting, a vtable or a callee. 2,047 of the 2,144 that FO4-CommonLib binds have the same name there, though many of its names have the same origin |
| A name of kind `reasoned` | It says what the function does, seldom what it is called: 8 of 47 have FO4-CommonLib's name |
| A Havok member's offset | 2,647 of 2,683 (98.7%) are where the exe's own class descriptions say |
| Any member's offset, class known by its full name | 11,966 of 12,165 (98.4%) are FO4-CommonLib's; of the rest that were judged, two were its mistakes and most were the source tree's |
| Anything found by a class's bare name only | A coin's toss: often another class |

## Comparing signatures and member types

`compare signatures` holds each declaration of a bound function against the signature in the source's decorated symbol. `result`, `count`,
`kind`, `owned` and `class` change what a caller passes or gets; the rest is marked as a look. These say the same and aren't
listed: `this` spelled out, a constructor, a result through a hidden buffer, a handle by value there and by `const` reference here,
and a `va_list` as a `char*`.

- **A difference is a question, not an error.** The 75 for kind `pdb` that change what a caller passes or gets were read in the exes:
  two were FO4-CommonLib's errors, and four more came from the looks. In about 30 others the exe gives a result that `void` drops.
- **An argument nobody reads** is a look: it can be passed or left out. Read the callers on every version, since some arguments exist
  on one version only.
- **A made-up signature** (a function without a name there) is weak on results: a small function that only jumps on is written
  `void` though it passes a result. Those are listed apart, and only where ReturnCheck reads the same in the exe.

`compare types` compares members with the same name at the same offset, and says how many copies of the class give the other type and
how many of those are marked as from debug symbols. A class in place of a `void*` is a name to check, not an error.

## Kinds of names

`show` and `name` print a kind with each name, made from the note beside it in the source:

| Kind | The source marks the name as |
| --- | --- |
| `pdb`, `pdb155` | From debug symbols, `pdb155` from those of 1.10.155 |
| `community` | From the modding community |
| `rtti` | From RTTI: good for a class, not for a function's own name |
| `reasoned` | Made up from what the code does |
| `other`, `none` | With another note, or none |

`reference` means that the function's own source has no name, but others call it by one. `comment` is a name that only comments give.

## Traps

- **Everything is about 1.10.163.** The function can differ on 1.10.984, 1.11 and VR: read it there with
  [Disasm](../Disasm/README.md).
- **There is no one declaration of a class.** Each function has a copy of its own, with what it needs: it ends early, leaves gaps, or
  starts at a base. `class` puts the copies together and says where they disagree. The number behind a member is how many say so.
- **The largest copy's size is not the class's size**, unless a `static_assert` states it.
- **An offset that is off by a small amount** often comes from a base class the copy left out or counted twice.
- **`callers` is what the source's symbols say**: calls and addresses taken, not vtable slots. Disasm's `callers` reads the exe.
- **`compare` lists what differs, not who is right.** FO4-CommonLib's flat layouts are those of 1.10.984 and later: a class that changed after
  1.10.163 differs rightly. Those that have FO4-CommonLib's VR layout are listed apart.
- **Two names for one function aren't always a contradiction**: the linker folds identical functions into one address.

## Files

| File | What |
| --- | --- |
| `decomp_index.py` | The command line |
| `source.py` | Reads the clone at the fixed commit |
| `blocks.py` | Cuts a file into its functions, and finds the note about a name |
| `names.py` | Decorated names, placeholders, and the kinds |
| `layouts.py` | Reads the class declarations and measures them as the compiler would |
| `index.py` | Builds and reads the index |
| `resolve.py` | From a target of any version to the 1.10.163 address |
| `lookup.py` | `show`, `name`, `callers`, `callees` and `class` |
| `against.py` | `compare names`, `compare layouts` and `pending` |
| `signatures.py` | `compare signatures` |
| `members.py` | `compare types` |

For a newer commit of the source: change `COMMIT` in `source.py`, delete the old file in `cache/`, run the tests, and measure again
before the numbers above are carried over. `tests/test_baseline.py` checks known facts of the real index in about 5 seconds; it is
skipped until the index is built.
