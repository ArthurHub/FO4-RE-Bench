# Writing into FO4-CommonLib

FO4-CommonLib's own [CLAUDE.md](../external/FO4-CommonFramework/external/FO4-CommonLib/CLAUDE.md) has the library's rules.
This page adds what this work settled: which form to use when, what a change does to mods, and the traps.

Write in the copy inside this repo, `external/FO4-CommonFramework/external/FO4-CommonLib`. The bench builds and tests that copy.

## Relocation forms

| Form | Use it for |
| --- | --- |
| `REL::RelocationID(og, ng)` | The usual case. VR reads the 1.10.163 ID through its library, 1.11 the 1.10.984 one |
| `REL::RelocationID(og, ng, og, ae)` | 1.11 moved it: the fourth argument is the 1.11 ID. The third is VR's **ID**, the 1.10.163 one again. It is never an address |
| `REL::VariantID(og, ng, 0x...)` | The VR library lacks the ID or maps it wrongly. The third argument is VR's address |
| `REL::VariantID(0, 0, 0x...)` | A function only VR has. Not `VariantOffset`: the ledger's check and IDMatch don't read that one |
| `REL::RelocationID(og, 0)` | A function 1.10.984 and later don't have. A call there stops the game with the missing-ID box: say so in the comment |
| `REL::ID(x)` alone | Avoid. It resolves on 1.10.163 and VR only |
| `REL::RelocateVirtual<Fn>(flatSlot, vrSlot, this, ...)` | A NetImmerse or Havok virtual, called through its own vtable |

A call to an ID a game doesn't have stops the game with a message box that names the binding. The ID has to be in the VR
Address Library release that `IDDB::MINIMUM_VR_ADDRESS_LIBRARY` names, 1.14.0. `F4SE::Init` checks the player's copy at the start
and says which version to install, so no player meets a missing ID in the middle of a game.

A typical binding:

```cpp
bool Play()
{
	using func_t = decltype(&BSSoundHandle::Play);
	static REL::Relocation<func_t> func{ REL::RelocationID(384073, 2267042) };  // VR: tested
	return func(this);
}
```

## Markers

The marker stands at the end of the relocation's line.

| Marker | Means |
| --- | --- |
| `// VR: verified` | Tested, and a blind reading of the code agreed with the name, the arguments, the result and the comment |
| `// VR: tested` | A probe saw it work in the game on VR, or a mod proved it. That says nothing about every word of the description |
| `// VR: checked` | Address and arguments were read in the VR exe, and nobody has seen it work. The description may be wrong. A probe that only called it, only saw the game call it, or got a plausible answer doesn't change that |
| `// VR: broken (why)` | It can't work on VR: VR has no such function, or its signature differs |
| none | Nobody has looked |

- **`tested` needs a proof that is strong enough**: `effect`, `partial` or `mod` ([kinds of proof](method.md#kinds-of-proof)). The ledger's `proof`
  says which, and what a `partial` one leaves out. The headers don't repeat it. The ledger's `check` refuses a `tested` line without such a row.
- **`verified` needs that proof and a [blind reading](method.md#blind-readings) that found nothing wrong** (`agrees` or `corrected`), in the row's `reading`. It counts as `tested` wherever
  that counts. Changing the name, the arguments, the result or the comment makes it `tested` again: `check` reports the reading as stale.
- **What the owner's released mods call or hook is `tested`**, with proof `mod` and the mod named in the evidence. Search them
  [before a mark is lowered](method.md#kinds-of-proof).
- **A `tested` from before this bench means that a mod proved it.** Its proof is `mod`. Keep it, whether a probe covers it or not. The one
  exception: when the ID or the address changes, it goes back to `checked` until its probe passes.
- **A hook or patch site** needs more than its bytes, which can occur twice: its place is shown by NeighbourCheck, by reading, or by a mod's
  write. Else it stays `checked`.
- **A hook or patch site a mod has rewritten** is `tested` when a probe reads that mod's known write live *and* the exe's own
  bytes were proven statically.
- A type has no marker. Its ledger row says what is proven, and the header comment says what isn't.

## Layouts

- **A member at another offset on VR** goes through an accessor that switches at runtime: `REL::RelocateMember<T>(this,
  flat, vr)`, or the class's `GetRuntimeData()`. A plain member under `#ifdef ENABLE_FALLOUT_VR` is right only in a build for
  VR alone.
- **A member that moved in 1.11** uses `RelocateMemberIfNewer(version, this, older, newer)`, or an accessor that asks
  `REL::Module::IsNG()` or `IsAE()`.
- **A VR-only member that would break the cross build** goes under
  `#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)`.
- **Unknown bytes** keep the name `unk` plus the offset. Don't guess a name: write what is known in the comment.
- **Size asserts** state the size with its evidence. Keep them: they catch a wrong base.
- Use `class` or `struct` as the first declaration has it, or MSVC warns (C4099).
- A handle by value, a class result, overloaded virtuals and padding each have a trap: see
  [static analysis](static-analysis.md#classes-by-value).

## Which heap a new class is on

A class without an `operator new` is on the mod's own heap. For a class of the game's that is wrong as soon as a mod frees what the game made, or the game
frees what a mod made. Before a class goes in, ask who makes it and who frees it:

| The class | Put into it |
| --- | --- |
| Has a reference count and no virtual destructor (`BSIntrusiveRefCounted`), or goes to or comes from the game by pointer | `F4_HEAP_REDEFINE_NEW(Class)`, or `F4_HEAP_REDEFINE_ALIGNED_NEW(Class)` when the game asks for an alignment. Read that at its allocation |
| Has a constructor here that sets the game's vtable | The operators of the heap that the game's destructor frees to. For Havok's classes `HK_HEAP_REDEFINE_NEW()`: in that class, not in a base a mod derives from |
| Lives on the stack, inside another class, or is made and freed by the game alone | Nothing |

A destructor of the game's that does more than let the members go has to be called: bind it as a private `dtor()`, zero the object after it, and delete the copy
constructor, or two copies let the same thing go twice (`BSScript::Stack`). `R45/last-references` is the probe to add the class to.

## Hook sites and patch sites

They live in `RE/Bethesda/HookSites.h`, one declaration per site for every game version:

- `CallSite`: the function, the offset of the call in it, and the function it calls. `Verify()` is true while it is still
  the game's own call.
- `PatchSite`: the function, the offset of the first byte a mod writes, and the bytes the unpatched game has there, per
  version, as hex text that is checked when compiling. `Verify()` is true while they are untouched. A function's start can
  also say where the int3 bytes a hot patch needs are: `PaddingAddress()`, `HasPadding()`.

A version without the site has function ID 0, and `address()` is 0 there. The comment says what the site does and which mod
writes it. `VRHookSites.h` and `FlatHookSites.h` only keep the names some sites had there, for mods written with them: nothing
new goes in.

A mod must call `Verify()` before it writes, and leave the game alone when it is false: another mod is there, or it is another
build.

## Comments

- Say what the engine *does*, above all where the name misleads. Many probes failed because a name was believed:
  `BGSTerminal::Show`'s object is the terminal, not the reference; `MainRunMessageLoop` is only the message pump.
- State units, who owns a result, on which thread it may be called, and what a null argument does.
- A name of ours, for a function whose real name nobody knows, is marked as ours in the comment.
- Present tense, no history. A changed declaration is the one exception: a `RENAMED:`, `RETYPED:` or `CHANGED:` line at the
  member tells a mod's author what the old name was.
- An argument's name is a claim too. Two bools or two floats in a row need the exe's word for which is which, and `a_unk` is better than a guess.
- Write it in your own words. No text or code is copied from a mod, from middleware (Havok, Scaleform), from an article, or
  from libxse beyond its licence
  ([sources](sources.md#what-may-be-copied)).

## New and removed files

Run `python CommonLibF4/scripts/glob_files.py` in the library, which writes the umbrella headers and the source lists. Build the
library before the bench: a checker that only reads headers never compiles `src/`.

A class with an inline constructor and without `__declspec(novtable)` puts its own vtable into the mod, and then every
virtual needs a body. The mod fails to link otherwise (`LNK2001`).

## Breaking changes

A change breaks mods when their code stops compiling, or compiles and now means something else. The second is worse.

| Change | Breaking? |
| --- | --- |
| A new binding, class, member name for unknown filler bytes | No |
| Another ID or offset, so that the binding does what it says | No, it is a fix |
| Overloads put in the game's order | No, it is a fix: the calls reached the wrong function |
| A result where there was `void` | No. Callers that drop it compile as before |
| A new overload of an existing function | Barely: `&Class::Function` becomes ambiguous |
| A public member or function renamed, removed or retyped | **Yes** |
| A virtual's name, arguments or place changed | **Yes**, for everybody who overrides it |
| A placeholder name (`unkNN`, `Unk_NN`) replaced by a proven one | **Yes**, for a mod that used it, but it needs [no question](decisions.md#about-the-library) |
| `struct` or `namespace` to `class` | **Yes**, for forward declarations |
| A default or an enum value changed | **Yes**, silently: say it loudly |

**A breaking change needs the owner's yes before it goes in**, but for a placeholder's proven name. Bring the evidence from the exes, the choices, and which known
mods use it. Then:

1. Make it a commit of its own with `!` after the type: `fix!: Actor::StartCombat returns bool`. The body gives the old name and
   the new one, and what a mod has to do.
2. Put a `RENAMED:` line at the member. Keep the old name as an alias where that works; it doesn't for a forward declaration.
3. Add it to the library's own `CHANGELOG.md` in the same commit, with what to change. The framework's `docs/CHANGELOG.md` only names
   the few things that most mods meet, and links to it.
4. Look for uses in the framework itself: its `src/core/game/GameEvents.cpp` reads event members and has needed an edit twice.

## Commits, versions, branches

- Work goes straight to FO4-CommonLib's `master` and the framework's `dev`. **Never push either without asking,**
  and only once the [gates](method.md#the-static-gates) pass. A big piece of work asks first whether it gets a branch of its own.
- Conventional Commits with a body that says what and why. A change that only turns markers to `tested` is
  `chore: <what> tested on VR`.
- One subject per commit. When several drafts were tested together, commit them one by one from a separate `git worktree`, then
  move the branch with `git reset <hash>` in the main tree: no file is touched, so nothing rebuilds.
- The version is in three places that move together. It is 3.0.0. The next breaking change raises it to 4.0.0.
- The bench's pointer to the framework is committed once the commit it points at is pushed. Until then
  ` M external/FO4-CommonFramework` in `git status` is normal.
