# Sources

Where the facts came from, how far each source can be trusted, and what may be copied. The rule for all: **a source is a claim until
the exe agrees.**

## The sources, and where the exe said otherwise

| Source | Good for | Watch out for |
| --- | --- | --- |
| The four exes | The last word | |
| [libxse/commonlibf4](https://github.com/libxse/commonlibf4), read at `5bf0ee91` | Flat 1.11: declarations, IDs, enums | It knows nothing of VR. `Actor::IsPathing`'s ID and the order of the two `CreateObject` overloads differed from the exe |
| VR Address Library ([files](https://www.nexusmods.com/fallout4/mods/64879), [database](https://github.com/alandtse/fallout_vr_address_library)) | IDs to addresses on VR | Some 300 type descriptors, and many strings, map to other objects. The database's `status` says how sure a pairing is: 4 is identical code, 1 a suggestion |
| Address Library for flat ([files](https://www.nexusmods.com/fallout4/mods/47327)) | IDs to addresses on flat | Some files were replaced after release. FO4-CommonLib refuses the old ones |
| VR mods ([below](#mods)) | What a VR mod needs, with VR addresses | Written for one version, by hand |
| f4sevr 0.6.21's headers | Names | Past the first members its VR offsets are flat's, carried over |
| F4SE's headers | Names and layouts of flat | Address comments are an older version's |
| Other CommonLibF4 forks and mods' `IDs.h` files | Hints for ID pairs and layouts | Of 22 layouts that differed from ours, the exe agreed with the fork in one |
| [f4_decomp](https://github.com/momusdigital/f4_decomp), read at `8f4beea9` | 1.10.163: names, callers, member offsets | A name it marks as made up is a description, and its classes are partial copies that can disagree ([below](#f4_decomp)) |
| [1001Bits' name list for 1.11.240](https://github.com/1001Bits/BethesdaGhidraScripts), read at `5b9edf30` | Hints for what a function is called | Author unknown: a name from it proves nothing ([below](#the-name-list-for-111240)) |
| Addresses in flat mods | Hints | Each is for one version. A 1.11.191 address doesn't fit 1.11.240 |

## Mods

The mods, their repositories' commits and what is left out of each are in [mods.toml](../tools/ModREIndex/mods.toml) and
[commits.json](../tools/ModREIndex/commits.json). [ModREIndex](../tools/ModREIndex/README.md) lists every VR address and layout they
hard-code, with its file and line. Much of the work rests on what their authors found out first:

| Mods | Used for |
| --- | --- |
| [ROCK](https://github.com/brunocatani), SCISSORS, RPS UI Framework, RobCo PALM, CollisionVisualizer, RobCo Patcher VR (brunocatani) | Havok, damage, dismemberment, UI |
| [True Scopes, FRIK, Better Scopes](https://github.com/rollingrock) (rollingrock and co-authors) | Rendering, scopes, the player's body |
| [Heisenberg](https://github.com/1001Bits) (1001Bits) | Havok bodies at runtime, grabbing |
| [Virtual Holsters, Virtual Reloads](https://github.com/CylonSurfer) (CylonSurfer) | Weapons in VR |
| [devbench, FO4-Cheats-Tools, FO4-CommonFramework, Immersive Flashlight](https://github.com/ArthurHub) (ArthurHub) | Everything |
| Buffout 4 | Engine bugs and the places of their patches |
| Realistic Reflections, Faster Shadows, Dynamic Texture LOD, FO4CloudShadows, Dynamic Terrain Deformation, RuntimeBaker, FO4LightingFixes | Rendering: batches, culling, shadows, texture streaming, the renderer's state |
| b21's vehicles | Vehicles, splines, V.A.T.S.' menu |
| Addictol, Fallout4CoreFixes, Faster-Papyrus, Knockout Framework VR, SPID-F4 | The script machine, saving, menus and the places of their patches |
| Pointer-Handle-Limit-Fix, FastDecompress, Faster-File-Copy, Fast-Saving, F4LoadTimeProfiler | Handles, compressed records, saving, loading |

RuntimeBaker, Knockout Framework VR and SPID-F4 are under MIT, most of the others under GPL 3, and some have no license file. Only facts were
taken from them, each read again in the exes.

Round r21 went through 497 public repositories for IDs and addresses, r25 for struct declarations. What had no clear name is in
[open work](open-work.md).

## The name list for 1.11.221

A list of 33,633 public symbols with 1.11.221's addresses: functions with their parameter types, and data. It has no return types,
no layouts, and nothing for inlined functions. It is `scripts/commonlibf4/refs/f4_221_pdb_publics.txt` in
[BethesdaGhidraScripts](https://github.com/alandtse/BethesdaGhidraScripts). LibxseSync's `pdb.py` maps it to IDs through the 1.11.221
Address Library.

**The symbol file it comes from isn't Bethesda's**, though that repository's scripts say so. 1001Bits' fork has a later dump, with a note
on its origin: a file made by the community, with public symbols only and no type records, author and licence unknown. The two dumps
are of two revisions of one file: both have the GUID `22776620-B648-4C12-98F7-D51833DAFFC9`, the later one is larger (4,517,888 bytes
against 3,796,992), and it has each of the 33,633 symbols with the same address and the same text, beside about 8,000 more.

**The names themselves are most likely the engine's own.** They have full parameter lists, template arguments and the compiler's hashes
of lambdas, which the exe doesn't state for a plain function. What was measured points the same way: 419 of 423 names agree with
FO4-CommonLib's ([below](#the-name-list-for-111240)), and 4,451 of 4,500 virtual functions that [f4_decomp](#f4_decomp) names from debug
symbols are in a vtable of the class the name says. But nobody knows how the file's author came by them, so a single name can be
wrong: read the code before relying on it.

- A name holds for the same ID on 1.11 and 1.10.984, and through a matched pair on 1.10.163 and VR.
- The addresses are 1.11.221's. Never use them on 1.11.240.
- That repository's own names for 1.10.163 and VR are matches by similarity: claims.

## The name list for 1.11.240

A list of public symbols with 1.11.240's addresses: 42,636 IDs with a name, 9,264 of them without one in the 1.11.221 list. It is
`scripts/commonlibf4/refs/f4_240_pdb_publics.txt` in 1001Bits' fork of BethesdaGhidraScripts. The note beside it calls it a community
reconstruction whose author and licence nobody has established, so the file is not in this repo and may not be put there
([how to get it](../inputs/sources.example.toml), the table `[name_list_240]`).

**A name from it is a hint.** It is never the evidence for a ledger row, a marker or a rename. The exe, its RTTI or a probe has to agree,
and the evidence says what was read there. Disasm's `hint` looks one up, and no other command reads the list:

```sh
py -3.13 tools/Disasm/disasm.py hint 2222410 "^PlayerCamera::Set"   # an ID or address of 1.11.240, or a pattern
```

How often it agrees with what was there before (the function's name alone, by a text search near each binding):

| Compared with | Names the 1.11.221 list has too | Names it lacks |
| --- | --- | --- |
| FO4-CommonLib's bindings | 419 of 423 | 181 of 203 |
| f4_decomp | 132 of 158 | 80 of 82 |

- Many of the differences look like two names for one function.
- It may have taken names from CommonLibF4 or f4_decomp, so agreement with those is not independent proof.
- Its addresses are 1.11.240's alone. `hint` takes an ID through that version's library.
- Many of its long names are cut off after 95 characters or so.
- The note beside its copy of the 1.11.221 list says the same of that file, and there it can be checked ([above](#the-name-list-for-111221)).

## f4_decomp

A decompilation of flat 1.10.163 into C++, one function at a time: 269,826 functions, 76,795 of them with a name. A note beside most
names says where the name is from. [DecompIndex](../tools/DecompIndex/README.md) looks functions, names, callers and classes up in it, at one
fixed commit. A ledger row that came from there has the source `decomp:f4_decomp`.

How far it can be trusted was measured against the exe:

| What | Found |
| --- | --- |
| Names marked as from debug symbols | Nearly always right. Of 4,500 virtual functions, 4,451 are in a vtable of the class the name says. Of 16 functions taken at random and read, none was contradicted |
| Names marked as reasoned | A description of what the function does. 8 of the 47 that FO4-CommonLib binds have the same name |
| Offsets of members | 2,647 of the 2,683 members that Havok's own descriptions in the exe cover are right, and 98 of 100 of the others agree with FO4-CommonLib |
| Sizes of classes | Good where a `static_assert` states one. A class is otherwise declared as far as one function needs it |

Where it and FO4-CommonLib differed, FO4-CommonLib was right far more often. But `BSLightingShaderProperty::stencilRef`, once declared
as 32 bits at 0xE4, is 16 bits at 0xE2, and two members of `hknpCsContactJacRange` had the wrong meaning: a difference is worth a look at the
exe.

**Its signatures are a second opinion on ours.** For the six functions that FO4-CommonLib gave a result the game doesn't, it says `void`
each time. It is wrong on others, such as `TESFile::ChangeBufferSize` and `Actor::GetLevel`. So a difference names a suspect, and the exe
decides.

- It is about 1.10.163 only. An offset or a signature can differ on 1.10.984, 1.11 and VR.
- What may be taken is the fact, in your own words, once the exe agrees. Its code and its comments may not be copied: that a repository is
  labelled public domain gives nobody the right to what isn't its author's.

## Havok

What is written here and in FO4-CommonLib about Havok rests on [the game's own reflection data](havok.md#the-reflection-data) and on
its code: each fact is checked against the exes. What isn't, is marked so in [Havok](havok.md).

## What may be copied

| From | Into FO4-CommonLib or this repo |
| --- | --- |
| A fact: an address, an offset, a size, a name of the engine's, what a function does | Yes, once checked against the exe, in your own words |
| libxse's declarations | Yes, under its licence, in FO4-CommonLib's form. The commit body names the source |
| A mod's code | No. Most are GPL without FO4-CommonLib's linking and modding exceptions |
| Text or code of middleware (Havok, Scaleform), and of articles | No |
| A decompilation's code or comments | No, whatever licence its repository names |
| Listings of the game's code, and the game's files | No. The tools print what is needed, from your own copy |

[CopyCheck](../tools/CopyCheck/README.md) finds the text and code a change shares with a source it must not copy. Run it before a commit
that was written with such a source at hand: `py -3.13 tools/CopyCheck/copy_check.py <folder> --since <commit>`.

This repo is under [GPL-3.0-or-later](../LICENSE) with the [modding and linking exceptions](../EXCEPTIONS.md).

## Giving back

- VR addresses proven here go to the VR Address Library's database, so that later releases have them. The first batch is in release
  1.15.0. [The second](open-work.md#other-things-owed) is offered.
- Fixes to libxse can be offered there. None has been so far.
