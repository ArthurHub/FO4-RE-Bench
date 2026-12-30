# Running the games

How to start, drive and stop a game for probes, and how to read what is left after a crash.

A **test install** is a [Mod Organizer 2](https://github.com/ModOrganizer2/modorganizer) (MO2) instance used only for this: one for
Fallout 4 VR, one for each flat version. Each has its game's F4SE and Address Library, devbench, MO2's launch plugin, and a mod
folder that the bench's build copies its DLL into ([setup](../README.md#setup)). The paths are your own, in `CMakeUserPresets.json`.
Where this page names a mod's effect, it means the installs the results in this repo come from; yours may have other mods.

[devbench](https://github.com/ArthurHub/devbench) is a mod that lets a program outside the game send console commands, read the
game's state and call the bench's tool: over MCP, for an AI agent, or over plain HTTP. Its port is 8931 for VR and 8930 for flat.

## Never

| Never | Because |
| --- | --- |
| Send the console `help` command to Fallout 4 VR, in any form | BakaFramework's replacement crashes the game. Look commands up elsewhere |
| Send `tfc` to Fallout 4 VR, with or without an argument | `PlayerCamera::ToggleFreeCameraMode` (`VR 0x12CCBB0`) writes through a null pointer |
| Launch a second game before the first has fully loaded | One MO2 file system starts at a time. And run probes with one game alone: some wait in real time |
| Overwrite or delete a save that isn't a probe's | Everything else in a session is thrown away; the player's saves aren't |
| Send a call again that timed out, without looking | A timeout doesn't cancel: the command may still run when the game thread is free |
| Stop SteamVR, except in [the one case below](#steamvr) | |
| Restart an MO2 that is open | Its launch plugin is how a tool starts the game |

Lasting effects inside a session are fine: a bounty, an empty inventory, a dead settler. The session is never saved, so they are
no reason to skip a probe.

## A session

1. **Deploy.** The game must be closed, or the copy fails and leaves a half-built library behind.

   ```sh
   cmake --build --preset custom-debug        # VR
   cmake --build --preset custom-flat-debug   # flat
   ```

   Look at the exit code: a failed build leaves the old DLL in the game, and the run then tests old code.
2. **SteamVR first**, for VR ([below](#steamvr)).
3. **Launch** through MO2: `python <devbench>/tools/mo2-launch/mo2_launch.py fo4vr run`, or `fo4`. `<devbench>` is a checkout of
   the devbench repo, whose README explains the plugin `devbench_launch.py`. The plugin is in the `plugins` folder of each test
   install that is launched this way, and starts the profile that MO2 has selected.
4. **Wait for the main menu:** devbench `inspect kind=ui` lists `MainMenu` and no `LoadingMenu`. The bench's log then has
   `registered the 'rebenchfo4vr' tool`. An MCP client drops the tool when the game stops: load it again.
5. **Enter the test cell:** console `coc qasmoke`. The first one takes 60 to 100 seconds. If nothing happens after 20
   seconds, send it once more: a command right after the menu appears is sometimes ignored.
6. **On flat 1.11.240** a box "SKK Fast Start New Game" follows: `menu action=accept`. It can also say that it can't start:
   accept it as well.
7. **Give the player a gun**, which several probes expect: `player.additem 4822 1`, `player.equipitem 4822`.
8. **Run** the probes ([how](probes.md#running-them)), one call at a time.
9. **Quit** with devbench `quit` (`killAfterMs` 30000), and wait until the process is gone.

Outside scenes: `coc SanctuaryExt`. On VR it can take up to 4 minutes, with the game thread busy the whole time. That is a slow
load and no hang.

### Before a full run

- A fresh session, in `qasmoke`, with the gun in the hand.
- **VR: both wands switched on, or posed** through devbench `input action=pose` with a `holdMs` longer than the run (7
  minutes). They switch off when nobody holds them, and then the pause menu gets no events.
- **Back up the saves.** The game's own timed autosave comes after about 10 minutes and drops the character's oldest autosave. The pause menu
  makes one too when it is due, so `R34/block-pause` can. Compare the saves after the session.
- **God mode off.** With `tgm` on, `R15a/ngvr-vats-ap`, `S12/sprint`, `S18b/cast-spell` and `R35b/start-throw` fail: nothing costs or hurts.
  The VR test install turned it on by itself in two sessions of 2026-12-28, some time after the outdoor scenes began: check it again after them.
- One console command that returns its output, sent before the run: without it the probes of the console's print fail.
- A quiet machine: no build, no gate.
- After it, on VR, run no by-name probe that needs a clean player without looking at [its rules](probes.md#probes-that-run-by-name).

### A whole test

Four launches for each game, one [plan](probes.md#plans) in each. Launch, wait for the main menu, start the plan, then wait for
`probe run <id> done` in the bench's log with one command in the background, and read `results` with `brief=true`.

| Session | Before the launch | While it runs |
| --- | --- | --- |
| `full` | Back up the saves | VR: when `now` says `setup/wands` (about 2 minutes in), devbench `input action=pose` with a `holdMs` of 20 minutes. It waits about 5 minutes for that |
| `travel` | | |
| `own` | | |
| `types` | The memory patch of Buffout 4 or Addictol off, and in the bench's config `aLoadTimeProbes = ["*", "R31/types-sizes", "R16a/papyrus-gc-save"]`. Put both back after | |

What the plans can't do:

- **A launch**, the settings before it, and a pose of the wands.
- **A VATS round**, which `R30/watch-calls` and `R31/watch-functions` want: a button the bench queues doesn't open VATS. Before those two an
  enemy, a drawn gun, and devbench's `input` for the VATS button, a shot and the confirming; then `run probes="R30/watch-calls, R31/watch-functions"`.
- **Crashy probes**, and the by-name ones listed at the end of `full.txt`.

## Several sessions at once

Two people or agents that use the same test installs agree on a lock file: who holds the games, since when, who is next. The rules
that worked:

- Take the lock only when it says free and no game runs. Give it back as soon as the run ends, also between two runs.
- While another holds it, don't deploy. To check that the bench compiles, run
  `py -3.13 tools/Gates/gates.py compile`, which stops before the link and the copy.
- Stop only processes you started yourself.

## SteamVR

SteamVR has to run *before* Fallout 4 VR starts. Otherwise the game starts it inside MO2's launch, it outlives the game, and MO2
stays locked on "launching".

1. Before a VR launch, see whether `vrserver.exe` runs. If not, start it through Steam: PowerShell
   `Start-Process 'steam://rungameid/250820'`, then wait about 30 seconds.
2. If MO2 stays on "launching" after the game's process is gone **and** `vrserver.exe`'s parent is that dead process: stop
   `vrmonitor`, `vrserver`, `vrcompositor`, `vrdashboard` and `vrwebhelper`, check that `mo2_launch.py fo4vr info` shows no
   launch any more, and start SteamVR as in step 1.
3. Otherwise leave SteamVR alone, and never touch it while the game runs.

## Mods that change what a probe sees

| Install | Mod | Effect |
| --- | --- | --- |
| VR | Buffout 4 | Replaces the game's memory manager, `ScrapHeap` and Havok's memory system. Probes of those skip or note it |
| VR | `XDI.dll` | Hooks `UpdateVRUI`: `Sweep/actors-update-vrui` always fails |
| VR | FRIK, Virtual Holsters, F4VR Comfort Swim, Inventory 3D Fix, VR Vanilla Fixes, Shadow Boost, Daytripper, Place in Red | Redirect hook sites or rewrite patch sites. The probes know their writes |
| VR | `po3_SpellPerkItemDistributorF4.dll` | Crashes the full data reset |
| VR | Papyrus Common Library VR | Its editor ID patch (`bEnableEditorIDCachePatch`) adds exterior cells to the game's map of editor IDs and leaves them there when the engine frees them: `coc` then loads a freed cell and crashes. Proven both ways: `coc SanctuaryExt`, `cow Commonwealth 0 0`, `coc SanctuaryExt` crashes with the patch, and without it the map stays clean |
| VR | Long Save Bug Fix (`GCBugFix.dll`) | Replaces the script machine's clean-up of objects and structs: `R40/script-machine` fails. With `ApplyFix=0` in its `.ini` the game's own runs |
| VR | M8r's item tags | Change nearly every object's record in the main plugin, the name most of all: a probe that compares a form with its record takes the parts they leave alone |
| VR | FalloutVRESL | Keeps the first bytes of `AddFileLoop` and jumps away behind them. Has its own code in `TESDataHandler::AddCompiledFile`: `R43/own-material` leaves that one unjudged |
| 1.11.240 | Addictol | Replaces the memory manager like Buffout 4; keeps data-file IDs outside `Archive2::Index`; hooks a slot of `MagicItemFindKeywordFunctor` |
| VR, 1.11.240 | Upscaling | Copies the start of `RenderLensFlare` after the bench has hooked it, and crashes in the first frame. `R31/watch-functions` hooks that one at its first run, or notes that it can't |
| 1.11.240 | Unlimited Survival Mode | Takes the question for survival out of `PauseMenu::CheckIfSaveLoadPossible`, so saving is never grey there: `R46/own-menus` leaves that case out and notes it |
| 1.11.240 | Bullet Counted Reload | After any load of a save it reads a pointer that isn't one: a gun in hand then crashes the game. Load with empty hands, and take no gun in that session. A grenade thrown after a load crashes it too |
| 1.11.240 | Addictol, again | Replaces `BSPreCulledObjects::AddToCullingGroup` as a whole: `R31/hook-sites` notes the site as not judged |
| 1.11.240 | Addictol's archive limits and precombines | `bBSPreCulledObjects` replaces `UpdateIDto3DMap` and `Get3DForID` and keeps a map of its own, so the engine's stays empty: `R42/previs-maps` can't judge them. `bArchiveLimits` keeps the archives' streams in arrays of its own: `R42/looks-effects` leaves `AddDataFile` unjudged |
| 1.10.163, 1.10.984, 1.11.240 | High FPS Physics Fix | Makes the physics' step the frame's time. Takes the choice of a curve out of `evaluateBlendCurve`, with `UntieSpeedFromFPS` and `FixStuttering` off too: it gives a straight line for all four, and `R31/calls` notes it |
| 1.10.163 | Buffout 4 | Replaces the game's memory manager, `ScrapHeap` and Havok's memory system, as on VR. `BSPreCulledObjects` replaces `UpdateIDto3DMap` with a map of its own: `R42/previs-maps` can't judge it |
| 1.10.984 | Buffout 4 | Little: it finds a newer version and installs its fixes, but no memory manager and no `BSPreCulledObjects`, whatever its `.toml` says. Its own log lists what went in. The memory probes judge the game's own code there in any session |
| 1.11.240 | Fusion framework | Hooks `BSFile::SetPageCache` and ends the process for a file it doesn't know |
| 1.11.240 | Garden of Eden Papyrus Extender | Stops a second data load with an error box |
| 1.11.240 | EmptyBarterMenuEngineBugFix | Crashes when its hook runs outside a dialogue |
| 1.11.240 | Hydra | Adds exterior cells to the map of editor IDs too. No freed one was seen there, after three loads |
| 1.10.984, 1.11.240 | SKK Fast Start | The box after `coc qasmoke` |

**Changing an install's settings to prove more is allowed.** Copy the file first, note its hash, restore it, and compare the hash
after. What worked:

- Buffout 4: `MemoryManager = false` in its `.toml`, and `HavokMemorySystem = false` for Havok's. Addictol: `bMemoryManager = false`. Then the
  memory probes judge the game's own code. `BSPreCulledObjects = false` gives `R42/previs-maps` its.
- Addictol: `bBSPreCulledObjects = false` and `bArchiveLimits = false` give `R42/previs-maps` and `AddDataFile` the game's own code.
- High FPS Physics Fix: `UntieSpeedFromFPS` and `FixStuttering` both `false` in its `.ini` give the game's own physics steps.
  `InGameFPS` holds the frame rate, for a run at 60.
- Papyrus Common Library VR: `bEnableEditorIDCachePatch = false` in its `.ini` ends the crashes after a `coc`. The mod reads the file
  only at startup.
- `[Main] aLoadTimeProbes` in the bench's config, for [load-time probes](probes.md#load-time-probes).
- The full reset on 1.11.240 passes with Addictol, the Fusion family and Garden of Eden switched off in the profile.
- An open MO2 may ignore an outside change of a profile's `modlist.txt` and write its own copy back at the next launch. The
  VR install did. Such a change needs a person in MO2.

## When something goes wrong

| Sign | Meaning | Do |
| --- | --- | --- |
| The tool's `state` shows a growing `ageMs`, and the log ends with "This version of the game has no address for something this plugin uses" | A binding without an address for this game opened a box | End the process. The message names the binding and its line: give it an ID for this version, or keep the probe off it |
| The same, without that line | An `assert` of the Debug build, or a hang | Look for a message box; then read the stacks |
| The game is gone, a new `crash-*.log` in `Documents/My Games/<game>/F4SE` | A crash | The bench's log ends with the probe and its step |
| The game is gone, no crash log | A fast-fail: the C library refuses a null string or a short buffer | Same: the bench's log |
| Physics and AI probes all fail, "1.98 s by the physics in 0.67" | A menu is open, or a tutorial box paused the game | `menu action=describe`, close it, start a fresh session |
| Dozens of probes fail with "the game is paused" or "runs no package" | A message box of a mod is open, as from a spell a probe cast | `inspect kind=ui` before the run and after a failure; answer the box, run again |
| Many probes skip with "no world loaded" in the middle | The session fell back to the main menu, most likely because the player died | The bench's log: `the player died, killed by ...`, with the last hit's weapon, and who fought him after which probe |
| The game stands still with no processor time, and threads wait inside `XAudio2_7` | A sound device was switched or unplugged: the audio thread holds `BSAudioManager`'s lock meanwhile. Windows' log `Microsoft-Windows-Audio/Operational` has "Audio device state changed" at that second | Nothing of the bench's. Close the game, start again, and leave the sound devices be |
| VR hangs minutes after a mutating probe | A freed block is in the allocator's list twice, and it runs in a circle | Suspect the last new probe that hands memory back. |
| VR crashes in `TESObjectCELL::LoadAllTempData` after a `coc` | The cell of that name was freed ([Papyrus Common Library VR](#mods-that-change-what-a-probe-sees)) | `R31/cell-by-name` tells before; go by `cow <world> <x> <y>` |
| `coc` leaves the loading screen on forever | Wait 4 minutes on VR first. Then: a menu that was open during the `coc` | |
| VR crashes in `TESObjectREFR::GetOrientation` right after the console's `showlooksmenu player 1` | The looks menu on VR, with the movement jobs reading a reference that is null | Don't open it there. 1.11.240 opens it, and its keys work through devbench |

### Reading a crash's addresses

A frame in a crash log is an address in the running process.

1. Subtract the base address that the plugin's log gives at its start. The rest is the address in the exe, as the tools write
   it (`0x...` for `VR 0x...`). For a tool that wants the exe's own base, add `0x140000000`.
2. Name the function: `py -3.13 tools/Disasm/disasm.py where vr 0x764637` gives the function an address is in, and the offset.
   By hand: `fo4_database.csv` names VR functions, `fo4_fovr_offsets.csv` has each one's start and length and so gives the
   function that *contains* an address, both in the folder of `[address_library_db]`.
3. A crash logger's own names are the nearest symbol before the address, and can be the neighbour's.

Read code only from the decrypted exe in `inputs/exe/`. The Steam copy's code is encrypted.
