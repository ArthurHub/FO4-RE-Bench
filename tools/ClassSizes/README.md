# ClassSizes

Says how large a class of the game is on each of the four exes, and what proves it. The declaration of a class needs its
size, and nothing in the exe states it for all of them; this puts together the places where it shows.

```bash
py -3.13 tools/ClassSizes/class_sizes.py size BGSPerk::AddPerkVisitor   # one class or some, as FO4-CommonLib names them
py -3.13 tools/ClassSizes/class_sizes.py size --pending                 # every pending type row of the ledger
py -3.13 tools/ClassSizes/class_sizes.py check [class ...]              # the sizes FO4-CommonLib has, worked out anew
```

The exes are `og` (1.10.163), `ng` (1.10.984), `ae` (1.11.240) and `vr`. It reads them from `inputs/` through IDMatch's
`cache/` and compiles the headers as VRLayoutCheck does, so the bench must be configured. Give a run a few minutes: it holds
the code of all four exes.

`size` exits 1 when a class isn't proven on every exe that has it, `check` when a strong rule gives a size other than the
declared one. Exit 2 is a header or an exe that can't be read.

## The rules, strongest first

| Rule | What it is |
| --- | --- |
| `delete` | The class's deleting destructor frees this many bytes. 1.10.984 and 1.11.240 only: the older compiler calls a delete without a size |
| `allocation` | The game allocates this much and makes one there, everywhere it does |
| `empty` | What comes behind the class in one built on it is at the same place: it holds nothing |
| `gap` | In a class with several bases, the next base starts here. The class may be up to 7 bytes less when its code reaches less far; the text says so |
| `heap` | The same as `allocation`, through a heap's own vtable, as Scaleform's classes and the Bethesda.net library's are made. Wrong for two of Scaleform's, whose maker asks for more than the class: compare with `delete` or the code's reach |
| `reach` | Another exe proves the size, and here the class's code reaches its last 8 bytes |
| `same` | Another exe proves the size, and here the code touches the same places and no others |
| `stack`, `global`, `heirs`, `bound` | **Too weak alone.** Something else starts right behind an object on the stack or in the data section, or the classes built on it use that place for members of their own |

A size from a weak rule is a hint for where to look: FO4-CommonLib doesn't state one that nothing else proves
([docs/decisions.md](../../docs/decisions.md)). Without a size the tool prints how far the code reaches: the class is at least
that large.

`check` over the whole of FO4-CommonLib: 9,972 sizes agree and 591 don't. 404 of those are sized deletes on 1.10.984 and
1.11.240: the delete is right, and FO4-CommonLib states 1.10.163's size, most of all for shader classes, which are 0x78 larger
there. The rest is for reading one by one.

What the rules are worth, measured on the classes whose size was known:

| Rule | Right |
| --- | --- |
| `reach`, og and vr | 1,542 of 1,546 |
| `same`, ng and ae | 574 of 575; og and vr 50 of 50; across the two compilers 7 of 7 |
| `stack` | about 320 of 323 |
| `global` | 42 of 42 |
| the end of the code's reach alone | 2,458 of 2,819, so it is no rule |

## Traps

- **A template's instances share code**, and a common base's functions run for all its heirs. The tool leaves out a function
  that unrelated classes hold in their vtables, since the linker puts equal code in one place.
- **A size can differ between versions**, and between the compilers: a class with an `std::` or 16-byte aligned member most of
  all. That is why `reach` and `same` ask this exe's code too.
- **A class without a vtable** shows only in the classes built on it, or where it is allocated.
- **A gap can hold padding** in front of a base that is aligned to 16.
- **A maker that several classes share** makes `allocation` see several sizes; the rule then says nothing.

## Files

| File | What |
| --- | --- |
| `class_sizes.py` | The command line |
| `hierarchy.py` | Every class in the exe's type information, with its bases and their offsets |
| `evidence.py` | What one exe shows of a class: what is freed and allocated, what lies behind it, how far its code reaches |
| `stack.py` | Objects on the stack and in the data section, and allocations through a heap's vtable |
| `solve.py` | The rules, over all four exes |

`tests/test_solve.py` runs the rules on made-up exes. `tests/test_baseline.py` reads two real ones in about a minute, and is
skipped until the cache has them.
