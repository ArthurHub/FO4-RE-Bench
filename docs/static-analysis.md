# Static analysis

How to read an answer out of the exes without starting a game. Each section says what to do, how to tell that it is right,
and what went wrong here before.

**Notation, on every page:** `OG 384073` is an Address Library ID of flat 1.10.163, `NG 2267042` one of 1.10.984 (and of
1.11 unless noted), `AE 4798212` one that only 1.11 has. `ID n` is valid on 1.10.163 and on VR, which share their IDs.
`VR 0x1B4A9C0` is an address in the VR exe, counted from its base.

## The inputs

| Input | What it is |
| --- | --- |
| `inputs/exe/` | The four exes with their code decrypted. A Steam copy's code section is encrypted on disk and disassembles to garbage |
| `inputs/addresslib/*.bin` | IDs to addresses, per flat version |
| `inputs/vr-csv/1.14.0/version-1-2-72-0.csv` | IDs to addresses on VR |
| `fo4_database.csv` | About every VR address with a name and how sure the pairing is. A lead, not proof |
| The 1.11.221 public symbols | Most likely the engine's own names, by ID, from a community-made file ([sources](sources.md#the-name-list-for-111221)) |
| The 1.11.240 name list | About 9,000 names the 1.11.221 list lacks, by an unknown author. A hint only ([sources](sources.md#the-name-list-for-111240)) |
| f4_decomp | A decompilation of 1.10.163, function by function. A lead, not proof ([sources](sources.md#f4_decomp)) |

ID ranges tell where an ID comes from:

| ID | Meaning |
| --- | --- |
| under 2,000,000 | From 1.10.163. 1.10.984 kept about 94,000 of them |
| 2,000,000 to 4,000,000 | New in 1.10.984. 1.11 keeps such an ID only for the same function |
| over 4,000,000 | New in 1.11 |

## Reading a function

[Disasm](../tools/Disasm/README.md) prints and compares functions of any of the exes, with calls, strings and settings named:

```sh
py -3.13 tools/Disasm/disasm.py show vr 384073                     # one function, by ID or 0x address
py -3.13 tools/Disasm/disasm.py diff og:384073 vr:384073           # the same function on two versions
py -3.13 tools/Disasm/disasm.py callers vr 384073 --args rcx,edx   # who calls it, and what they put in the registers
py -3.13 tools/Disasm/disasm.py refs vr 303410                     # what reads or writes a global
py -3.13 tools/Disasm/disasm.py fields vr 1340948                  # which offsets a function uses behind its first argument
py -3.13 tools/Disasm/disasm.py makers og,vr PlayerCamera          # constructors, destructor, places that make one
py -3.13 tools/Disasm/disasm.py slots vr PlayerCamera              # a class's vtable
py -3.13 tools/Disasm/disasm.py start 384073:2267042               # the bytes a hook at the start would replace, on each exe
```

Read it in this order: the callers first (what they pass, what they do with the result), then the function, then its
neighbours. Bethesda's compiler keeps one source file's functions together, so a neighbour's name often settles a class.

### Looking a function or a class up first

[DecompIndex](../tools/DecompIndex/README.md) answers from a decompilation of 1.10.163 what a function is called, who calls it, and
where a class's members are:

```sh
py -3.13 tools/DecompIndex/decomp_index.py show 384073 --runtime vr   # its source, its name, and where the name is from
py -3.13 tools/DecompIndex/decomp_index.py name "^BSSoundHandle::"    # functions and data by name
py -3.13 tools/DecompIndex/decomp_index.py callers 384073             # who refers to it
py -3.13 tools/DecompIndex/decomp_index.py class BSSoundHandle        # sizes, offsets and members, and where its copies disagree
py -3.13 tools/DecompIndex/decomp_index.py pending                    # the ledger's open rows it knows something about
py -3.13 tools/DecompIndex/decomp_index.py compare signatures         # where its results and arguments differ from FO4-CommonLib's
```

It saves the guessing, not the check. Read the function in the exe before a fact from there goes into FO4-CommonLib, and on 1.10.984,
1.11 and VR too, which it knows nothing of. Look at the kind it prints with a name: `pdb` is nearly always right, `reasoned` is a
description somebody made up. Take the fact, in your own words: [its code may not be copied](sources.md#what-may-be-copied).

## Finding a function on another version

```sh
py -3.13 tools/IDMatch/id_match.py match --from og --to ng 384073
```

The answer is a verdict, the ID and the support: how many callers, callees and neighbours agree.

- **From VR to flat** is the usual need after reading a mod: `--from vr --to og 0x1B4A9C0`, then `--from og --to ng`, then
  `--from ng --to ae`.
- **VR and 1.10.163** are almost the same code, so that pair is easy and strong. 1.10.984 came out of a newer compiler: less
  than half of the known pairs are 0.9 alike.
- **1.10.984 and later inline more.** A function that 1.10.163 calls may have no body of its own there. The matcher then
  tends to offer the *caller*, whose code contains the function. Compare the start of the two functions: do they take the
  same arguments?
- **An inlined function can leave a copy behind.** The copy has the function's ID, its place and its code, and nothing calls it. Calling it works;
  a hook on it never fires, and neither does a call site inside it. Before giving a hook, a watch or a call site its 1.10.984 ID, look at who
  calls the function: `disasm.py callers ng <ID>`, with no call and no pointer to it, says that the work is done in a caller. Of the
  library's functions, about 130 are like that on 1.10.984 and later.

Where it went wrong, and what caught it:

| Case | What happened | Caught by |
| --- | --- | --- |
| Seven `ForEachAnimationGraph` instances | The 1.10.984 IDs were callers that take the holder, not the manager | A crash on 1.11.240 |
| `BGSInventoryItem::Unequip` | Settled by hand as `Actor::UnequipAll` | A run on 1.11.240 |
| `BGSMod::Attachment::Mod::SetLooseMod` | Another function's ID | Reading both |
| `DrawWorld::End` | There are two copies with the same code, and the ID was the one that nothing calls | Counting the callers |
| `SetInBodySpace` of two constraint types | The IDs next to it are `SetInWorldSpace`'s; the function has no ID | Reading both |

So a new 1.10.984 or 1.11 ID needs a run on 1.11.240, whatever the gate said.

**Data** has no code to compare. Read the global off a paired function that uses it: the same instruction on the other
version names the other address. A game setting is confirmed by the name its `Setting` object points to.

**No ID on VR.** Take the VR address with `REL::VariantID(og, ng, 0x...)`. VR lacks a few whole functions, whose code went
into their callers: then the binding is [broken on VR](writing-bindings.md#markers), or the wrapper gives VR's answer itself.
An example is `Workshop::FreeBuild`: VR dropped the free-build check, so the wrapper returns false there.

## Reading a signature

`signature` compares the declared arguments with what the code and its callers do:

```sh
py -3.13 tools/VRLayoutCheck/layout_check.py signature Actor.h --runtime vr
```

By hand, check in this order:

1. **Arguments.** Integers and pointers come in `rcx`, `rdx`, `r8`, `r9`, floats in `xmm0` to `xmm3`, by position. From the
   fifth on they are on the stack, from `[rsp+0x28]` at entry. A register read before it is written is an argument.
2. **The result.** Look at the callers: what they read is what it returns. `movzx eax, al` after the call means a byte; a
   float comes in `xmm0`; nothing read after ten calls means nothing.
3. **A class result.** Every class or union that a *member* function returns goes through a hidden pointer in `rdx`, after
   `this`, whatever its size. A free or static function does that only for a class that isn't trivial or isn't 1, 2, 4 or 8
   bytes. The hidden pointer shifts every declared argument by one.
4. **Compare the four versions.** Some functions take one argument more on 1.10.984 or 1.11, or on VR.

### Classes by value

MSVC passes a class of 1, 2, 4 or 8 bytes in the register, unless it has a copy or move constructor of its own (or a base or
member with one). Then the caller passes *the address of a copy*. The engine's handle type has such a constructor and
FO4-CommonLib's has none. So:

> A function that takes a handle by value takes `const ObjectRefHandle&` in FO4-CommonLib.

Declared by value, the engine reads the handle's number as an address and crashes. `SitWaitMenu::OnEnterFurniture`,
`PlayerCharacter::QueueFastTravel` and six more had it. The `signature` gate finds this now, but not for virtual functions,
which have no binding: check those by hand.

### Class results with a destructor

REL returns a class result by moving it out of its place and destroying the place. A type with a destructor and only the
implicit copy is then freed twice. `AutoScrapBuffer` was: the game's scratch heap broke, and Scaleform crashed a frame later.
Give such a type a move constructor.

### Dropped results

Twenty-eight functions were declared `void` though the engine's callers use what they return. When a declaration says
`void`, look at three callers before believing it.

## Layouts

```sh
py -3.13 tools/VRLayoutCheck/layout_check.py show PlayerCamera
```

It prints each member with its compiled offset on flat and VR, and whether the game's code confirms it. **Trust the compiled
offset, not the comment beside a member.** `BSInputEnableManager`'s lock sat at 0x10C under a comment that said 0x110, and
four sets of flags were wrong for as long as the comment was believed.

Where VR differs from flat:

| Class | Difference |
| --- | --- |
| `PlayerCharacter` | 0xE10 bytes on flat, 0x12B0 on VR; `firstPerson3D` at 0xB78 and 0xFE8 |
| `NiNode` | `children` at 0x120 and 0x160, since `NiAVObject` in front of it is larger |
| `NiObject`'s vtable | Two more slots on VR; `NiAVObject` and `NiNode` three |
| `BSInputEventUser`'s vtable | Three more slots on VR |
| `Actor`'s vtable | Three more, at 0xD1, 0x10F and 0x123 |
| `Interface3D::Renderer` | 0x248 and 0x260: VR has a name and a fourth camera |
| Menus | Differ one by one: `MessageBoxMenu::currentMessage` at 0xE8 and 0xF8 |

1.10.984 and 1.11 moved things too: `TESDataHandler`'s runtime data by 8 bytes, the archive index's tables and entries, the
default object list (one more at 230), `BSInputEventQueue`'s pools on 1.11.

### How big a class is

[ClassSizes](../tools/ClassSizes/README.md) applies the rules below to all four exes at once and says which one gave the answer:

```sh
py -3.13 tools/ClassSizes/class_sizes.py size BGSPerk::AddPerkVisitor
```

From strongest to weakest:

1. **The sized delete.** The destructor ends with a delete that gets the size as a constant. The game's is `NG 2320482` and
   `AE 4506708`; Havok classes delete through their own allocator, on every version.
2. **The allocation.** The constant passed to the allocator right before the constructor. Beware: one allocation can hold two
   objects.
3. **The class's own code** reading or writing up to an offset, with the size of the next class behind it.
4. **A static object** and its neighbour in the data section. Only an upper bound.
5. **A stack object** in a caller. The weakest: the compiler leaves holes.

"The first member a derived class writes" is no evidence for the base's size: `CombatArea` is 0x30, not the 0x10 that rule
gave, since its own save function reads further. A class can also grow in a later version; then the smaller size is declared,
and the comment says so.

An allocation trace in the running game settles many at once: hook the allocator at load, and note the caller and the size
(`R15/types-alloc-trace`, `R16a/types-alloc-tour`). `R31/types-sizes` keeps such a trace for a whole session and compares each
size with the declared one.

A class that starts with 8 bytes of vtable isn't 8 bytes because the older compiler's delete says no size: `MobIterOperator` was
declared so and is 0x10 everywhere. Look at what the constructor and the objects on the stack do with the bytes at 8.

### Padding traps

A `std::byte` array after a one-byte base, or after a `bool`, starts at the next byte, not where its comment says. Give it
`alignas(8)`.

## Virtual functions

A slot is right when the function in it is the one the name says, on every version. Read a slot through RTTI:

1. The class's type descriptor holds its name, `.?AVPlayerCamera@@`.
2. A complete object locator points to the descriptor.
3. The vtable starts 8 bytes after the pointer to that locator.

A class whose vtable is in a virtual base has it at another place than offset 0.

### Overloaded virtuals sit in reverse order

MSVC groups a class's new virtual functions of one name at the first declaration of that name, and lays them out in the
**reverse** of their declared order. Declared in slot order, each call reaches another overload. Overrides keep the base's
slots.

```cpp
// NiStream: the game has Load(stream) in slot 01, Load(buffer) in 02, Load(path) in 03
virtual bool Load(const char* a_fileName);                      // 03: declared first
virtual bool Load(char* a_buffer, std::uint64_t a_bufferSize);  // 02
virtual bool Load(NiBinaryStream* a_istr);                      // 01: declared last
```

The `overloads` gate checks this for the whole library. It fixed `NiStream`'s `Load` and `Save`,
`TESObjectREFR::GetEditorLocation`, `GetObjectBySaveHandle`, the Havok heap's soft limit, `BSFile::ReadString` and
`WriteString`, and `GetGraphVariableImpl`, whose float and int versions had been swapped. A few pairs have identical bodies
and can't be told apart: `NavMesh::SavesBefore`, `hknpShape::QueryAabbImpl`, three of Scaleform's.

### Type IDs on VR

The VR library maps some IDs of type descriptors and vtables to another object. 216 NetImmerse type entries were wrong that
way, and 93 C++ ones. The check: the class's own `GetRTTI` returns the address, or the descriptor there holds the class's
name. `R5/ni-rtti` and `R13/rtti93-ids` check them live.

## Hook and patch sites

A **hook site** is a call inside a function that mods redirect; a **patch site** is a few bytes they rewrite. Both are
declared as function plus offset, for each version, with what is there in the unpatched game
([how to declare one](writing-bindings.md#hook-sites-and-patch-sites)).

- Prove a call site by its bytes: `E8` and a distance that leads to the declared callee, on each version.
  [SiteCheck](../tools/SiteCheck/README.md) does it for every declared site, and compares every patch site's bytes.
- A site can lack a counterpart: 1.10.984 inlined the function, or reordered the calls. Its function ID is then 0 there.
- A mod can keep the first bytes of a site and jump away further in, or place its jump in the padding before the function. The
  padding can lie a few bytes back: for `BGSEntryPoint::HandleEntryPoint` it does on 1.10.984 and later.

## Enums

Check values against data in the exe where there is some: name tables, the console's and the conditions' function tables, a
`switch` table. A wrong value doesn't crash; it answers wrong. `GFx::State::StateType` was wrong from the URL builder on
(the image creator is 14, not 11), and was settled by the numbers the constructors store. `ForEachResult`'s two values were swapped, against the script
engine, which goes on while a visitor returns 1.

## When names mislead

- A name in `fo4_database.csv` can be another function's: 0xD8D5B0 on VR is called a stealth boy handler there and is part of
  the headset update.
- Crash loggers name a frame by the nearest symbol before it. A function without a name shows as its neighbour.
- The symbols are 1.11.221's. The *names* are good for the same ID on other versions; the *addresses* are not.
- The linker folds identical functions into one address, so one ID can carry several names.
