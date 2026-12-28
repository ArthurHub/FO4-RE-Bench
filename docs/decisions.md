# Decisions

What was decided, why, and what it rules out. A new proposal that goes against one of these needs a new reason, and the
[owner](glossary.md)'s yes.

## About the library

| Decision | Why | Rules out |
| --- | --- | --- |
| FO4-CommonLib serves four versions from one source: VR 1.2.72, flat 1.10.163, 1.10.984, 1.11.240 | Its mods run on all of them | A binding for one version without a comment that says which ones lack it |
| Everything of libxse is ported, whether a mod asks for it today or not | An area nobody asks for is one nobody can use | Skipping an item as "not needed", but for what is [left out on purpose](#left-out-on-purpose) |
| VR players need VR Address Library 1.14.0 or newer, checked once at the start | Otherwise the game stops in the middle, at the first missing ID | Covering old releases with VR offsets |
| Facts are taken from mods, never code | Their licences don't cover FO4-CommonLib's exceptions | Copying a mod's function, comment or struct text |
| Every hook and patch site is one declaration for all versions, in `HookSites`, with the bytes the unpatched game has there per version, checked when compiling | Separate lists for VR and flat repeat each other | New entries in `VRHookSites.h` or `FlatHookSites.h` |
| REL returns every class result of a member function through the hidden pointer | That is what the compiler does. libxse's rule differs | Going back to libxse's rule |
| FO4-CommonLib's handle type gets no copy constructor. Functions that take one by value are declared with `const&` | The constructor would change how each mod's own functions are called | "Fixing" the type |
| `ForEachResult::kContinue` is 1 | The script engine's value | |
| The typed extra data calls refuse to compile for a class without a `TYPE` of its own | They silently looked for the wrong type | |
| `EffectItem` has `Create` and `Destroy`, and no engine constructor | A constructor would break every `EffectItem{}` in mods | |
| `VRShadowSystem` stays as an alias of `VRRenderSettings` | A mod uses the old name | |
| Virtual functions get the names of the [1.11.221 list](sources.md#the-name-list-for-111221) where the slot is the class's own or no override disagrees | A real name is better than `Unk_0D` | Names guessed from behaviour |
| A placeholder name (`unkNN`, `padNN`, `field_NN`, `Unk_NN`, `kUnkN`) may give way to a proven one without asking, with the arguments of such a virtual, as long as offset, size and slot stay. The commit is still a breaking one that lists the names | The owner wants better names everywhere, and such a rename is one edit in a mod | Guessed names. And without the owner's yes: a new name or type for something that has a real name, a moved offset, a removed member, a changed meaning |

## About proof

| Decision | Why | Rules out |
| --- | --- | --- |
| A `VR: tested` from before the bench (FO4-CommonLib at `e7f6d8ed`, where this branch starts) means that a mod proved it. It is never lowered for want of a probe | A shipped mod is the better test | Cleaning up "unproven" markers |
| `tested` needs a proof of kind `effect` or `partial`, or a mod; a hook site its bytes and its place ([the rule](method.md#kinds-of-proof)). About 1,700 lines went back to `checked` | Four wrong VR addresses were `tested`, since a hook saw the game call them with the right kind of arguments | A marker for what was only watched, only ran, or gave a plausible answer |
| Three marks: `checked` was read in the exe and never seen to work, `tested` was seen to work, `verified` was also [read blind](method.md#blind-readings) and agrees word by word | One mark had to say two things. A mod's author wants to know whether it works, and whether he can trust the comment | Lowering `tested` over a word in a comment; `verified` without a second reader |
| What the three marks mean is settled (2026-12-28). Changing it, or marking many lines anew, needs the owner's yes | The rule moved twice in a day and lowered marks that were right | A new reading of `tested`; a sweep over the marks that nobody asked for |
| What the owner's released mods (FRIK, ImmersiveFlashlight, Cheats-Tools, the framework) call or hook is `tested`, whatever a probe saw | Players use it every day | Asking for a probe first |
| "It can't be probed" is no end state. The binding stays `checked`, with the reason | Most of those once given up on got a probe later | Closing such a row as `wont-port` |
| Lasting effects in a test session are fine | It is thrown away and never saved | Skipping a probe over a bounty |
| A mod's patch on a site counts as proof when the mod's known write is seen live and the game's own bytes were proven in the exe | The site is in use, and a mod that ships has the right place | The same for a function a mod *replaces*: `ScrapHeap` needed a session with that mod's patch off |
| VR and 1.11.240 are tested in every round, 1.10.163 and 1.10.984 later | The first two cover the players and nearly all IDs | |
| Test installs' settings may be changed for a proof, with a backup and a hash check after | Some code only runs without a mod | |
| Commits keep their history, one subject each | A reader finds why a line changed | Squashing the branch |

## Game actions

| Decision | Why | Rules out |
| --- | --- | --- |
| A mod blocks an action at the game's handler and starts it by the engine's own call ([design](game-actions-design.md)) | Input stays as it is, so other mods and the button's other uses go on | Hiding or faking the controller's input for it |
| A start asks the game's input layers first | A quest or a scene that takes the controls away must keep them | Starting an action the game has switched off |
| The framework gets it after the probes on both games and a headset test | A wrong moment or a stuck press shows only there | Framework code before that |

## Left out on purpose

| What | Why |
| --- | --- |
| jsoncpp's and nlohmann's JSON classes inside the exe | Third-party libraries. A mod links its own |
| Five of Havok's viewer classes | Not in the game: no version's exe has them |
| libxse's `F4SE::deprecated` | The framework calls what it deprecates |
| `SpellItem::Cast` on 1.10.984 and later | The compiler put it into its callers. Writing it anew would be our code, not the engine's |
| `hkpConstraintData::GetConstraintInfoUtils` on 1.10.984 and later | It exists there but has no ID, and an ID plus an offset isn't a safe binding |
| Class sizes known only from a stack or a neighbour in memory | Too weak to state |
| The classes of the Bethesda.net library (`bnet`), and the four built on it | No use to a mod: they are the log-in, the store and the uploads. Most are only in 1.10.163 and VR |

## Physics and graphics

| Decision | Why |
| --- | --- |
| Havok isn't replaced or upgraded | Bethesda's code reads its structures directly, and every mesh's collision is in its format. Tuning the engine that is there comes first |
| A second engine beside Havok for what a mod adds is a later option | [Ideas](IDEAS.md) |
| No text or code is copied from mods, middleware (Havok, Scaleform) or articles into this repo or the library | [Sources](sources.md#what-may-be-copied) |
| Graphics starts with a study of the renderer, not with a new shader mod | A shader mod for VR exists already |
