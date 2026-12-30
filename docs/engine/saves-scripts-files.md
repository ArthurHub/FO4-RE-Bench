# Saves, scripts and files

[Notation](README.md#notation).

## Saves

| Fact | Known from |
| --- | --- |
| The game autosaves about 10 minutes into a session and drops the oldest autosave | seen once, on VR |
| A save made by name has that name as its entry's location, an empty player name when the player has none, and device -1 on PC | `S18b/save-list` |
| `BGSLoadGameBuffer::LoadFormID` answers true when the form is lost: the saved ID wasn't 0 and is 0 now | `S29` probes |
| `BGSSaveLoadManager::ConvertSaveGames` (`OG 1318566`) reads Xbox saves from `<game>\XBoxSaves`, overwrites saves of the same name, and hangs on any other file | `R16a/load-save-convert`, `R17a` |

## The full reset

The game reloads all its data when the plugin list changes at the main menu. `TESDataHandler::ClearData` (`OG 440700`) then
leaves no form, and the data loads again (`R16a/load-full-reset-run`, on 1.11.240: 504,177 forms down to 0). It is proven there
with three mods off. On VR it never ran to its end: a mod's hook crashes it
([mods](../running-games.md#mods-that-change-what-a-probe-sees)). `ClearData` therefore is still `checked`.

## Papyrus

| Fact | Known from |
| --- | --- |
| The script engine keeps a type's name as it was first written: F4SE's `MatSwap` is stored as `matswap`. Compare without case | `S9/type-ids` |
| An array's `type()` is the array's type (`Int[]`), its `elementType` that of its elements | `S9` probes |
| An alias's script type is called `Ref`, `Loc` or `RefColl` | noted in `S9` probes; an `R21` probe uses the last |
| A struct from `CreateStruct` has 2 references from the start; a new script object too, one of them for its queued `OnInit` | `R18b`, `R4` probes |
| `Variable::Cleanup` releases what the variable holds and sets its value to null. The type stays | *read*, all four exes |
| `ClearRefVariables` sets references and containers to null and keeps their type. A variable of type `var` becomes None, and numbers stay as they are | *read*, `ID 1543179`; `R4` probes |
| A child script can declare a variable of its ancestor's name. A search by name then finds one of them: the initial value is the ancestor's | `R4`, `R9` probes |
| `ObjectTypeInfo` counts a variable by its own index plus its parents' counts | `R9` probes |
| A native method called on a script object without a handle, such as `GetPositionX`, writes a line to the script log and goes on | `R16a/papyrus-format-error` |
| Converting a value to text into a short buffer ends the process: the C library refuses it | noted in `R16a` probes |
| `VirtualMachine::GetMethod` takes the function's name before the state's | *read*, r33 |
| A script object has one timer per ID: starting it again sets its new end | `R30/calls-script-events` |
| Line of sight: an object has one registration for a pair of references. Asking for the loss takes the place of asking for the gain, and the other way round. By distance it can wait for both at once | *read*; `R30/calls-script-events` |
| Timers in real time run on the script engine's clock (`GameVM::GetCurrentVMTime`), in milliseconds | `R30/calls-script-events` |
| A quest stage's log entries run their script functions through `FragmentSystem`, a table by form ID, stage and entry; about 11,000 are in it. An entry set for a form that doesn't exist stays until the game ends | `R30/calls-fragments` |

## F4SE

| Fact | Known from |
| --- | --- |
| F4SE's tasks run in its hook of `TaskQueueInterface::ProcessQueues` (`OG 882638`, `NG 2229181`). The game calls it from more than one place in a frame, so on 1.11.240 a permanent task runs twice a frame | `S9/task-permanent` |
| On 1.10.984 and later `ConsoleLog::Print` is a function of its own with a format and arguments. Handing it a `va_list` prints garbage | `audit` probes; `R15a/f4se-console-print` |
| The console's buffer drops lines past 65,534 characters until the console is opened once | `R13` UI probes |
| A console command given through `Console::ExecuteCommand` runs one or more frames later | *read*, r20 |

## Archives and files

| Fact | Known from |
| --- | --- |
| `BSResource::GetInfoAndLocation` looks in the location tree only, so a file that is only in an archive "doesn't exist". `Exists` asks the archives first | `S29` probes |
| 1.11 allows 1,024 archives and widened an index entry's file number to two bytes: each member after it moves, and an entry is 0x30 bytes. FO4-CommonLib's `Get` accessors read the running game's | *read*; `Sweep` file probes |
| An archive that the game keeps in memory (the INI's `SResourceArchiveMemoryCacheList`: Misc, Shaders, Interface and Materials) has no async stream. `SDirectory2::Retrieve` with an `AsyncStream` doesn't look, and crashes for a file of one | `R21/engine-archive`, *read* on all four |
| The list of `ArchiveRegistrationListener` has the plugins' archives, not those the INI files name, and one can be there twice: with the Data folder in front of its name and without. On 1.11.240 and VR it has the DLCs' compressed geometry (`.csg`) too | `R40/globals-tables` |
| `CreateObject` of the script machine binds the new object to the empty handle, which holds it. Only `CreateDetachedObject` and unbinding put one into `detachedScripts`, where the clean-up frees it | *read*, `VR 0x27114A0`; `R40/script-machine` |
| One call of a clean-up of the script machine ends early when it frees the object it starts at | *read*, AE 2315348 |
| `BSScript::Variable::PreSave` puts a string into the save's string table and of an object, a struct or an array of either only the name of its type. What the value holds isn't looked into | *read*, `VR 0x26BDC20`, AE 2314479; `R42/script-effects` |
| The game makes and frees a `BSScript::PropertyGroupInfo` on its own heap. A mod that lets the last reference go frees it, so the class needs the game's `operator delete` | *read*, `VR 0x26C5F3C`, `VR 0x26C5E5F`; `R42/property-groups` |
| A stream on an archive's file reads on past the file's end | `R17a` probes |
| `BSResource`'s reading cursor belongs to a thread. Ending a thread's record from another thread leaves it dangling, and the next archive read crashes | noted in `R14/misc-mem-thread` |
| Each resource database (`BSResource::EntryDB`) has a number of requests and of release queues of its own, compiled into its streamer: 4,096 and 512 for models, 1,024 and 64 for textures, 8,192 and 32 for materials, 512 and 32 for the face textures. A size taken from another database reads past the object | *read*; `R41/database-sizes` for the first two |
| On 1.10.984 and later, `BSFile` never calls the ten-argument request of the streamer. It splits reads inside the eleven-argument one | `R14/files-core-streamer` |
| `NiStream`'s header strings can hold leftovers of another file on 1.11.240 | `D/nistream-helpers` |
| A plain `NiStream` doesn't load the game's own `.nif` files | noted in `D/nistream-helpers` |
| The data load hands parts of `TESDataHandler` a copy of a `TESFile` that belongs to the reading thread: compare names, not pointers | `D` load probes |
| `PluginsFile::WriteOut` leaves out files without masters and the ones the game loads by itself | `R24/own-plugins-write` |
| BGSLocalizedString: one name of 52,523 on the VR test install carries an `<ID=...>` prefix. `c_str()` keeps it, `QString` skips it | `R4` probes |
