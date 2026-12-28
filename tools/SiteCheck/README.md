# SiteCheck

Holds every hook and patch site FO4-CommonLib declares against the bytes of the four exes in `inputs/`, with no game running.
A mod calls the site's `Verify()` before it writes, so a site with a wrong offset, callee or byte is one the mod quietly
leaves alone; this finds it before a mod does.

```bash
py -3.13 tools/SiteCheck/site_check.py                     # every site on every version
py -3.13 tools/SiteCheck/site_check.py --runtime vr        # one version; may be repeated
py -3.13 tools/SiteCheck/site_check.py --list DoHitMe      # also each site whose name matches, with its address
py -3.13 tools/SiteCheck/site_check.py --commonlib <folder>    # another copy of FO4-CommonLib
```

It takes about 5 seconds and needs no package. Exit 0: every declaration was read and holds. Exit 1: one doesn't, or can't be
read. Exit 2: an input is missing, or the library declares no site. [Gates](../Gates/README.md) runs it as `sites`.

## What it checks

It reads the sites of the whole library: `HookSites.h`, and any other header or source that declares one.

| Site | On each version it has a function for |
| --- | --- |
| `CallSite` | The bytes at function + offset are a `call rel32` to the callee. A jump to it fails: `Verify()` takes only a call |
| `PatchSite` | The stated bytes are there, and the int3 bytes of its padding, where it has some |
| Both | The version's Address Library has the IDs. VR's values are addresses already |

- **Absent** is a version whose function is 0, or one a site of a single game says nothing about (`CallSite X{ 0x10, 0x20 }`
  is VR's alone).
  It fails when an offset or bytes are stated for it all the same: one of the two is wrong. A callee may be stated.
- 1.11.240 takes the fourth value, or the second when there is none, as `REL` does.
- **No declaration is passed over.** Every mention of `CallSite` or `PatchSite` in code has to be in the type's definition, a
  declaration it read, or another name for the type or for a site it read (`VRHookSites.h`, `FlatHookSites.h`), and every constant of a header that defines them a site or an array of bytes. Anything else, such as a
  new way to write a site, is a failure with its line, until `sites.py` knows it.

```text
FO4-CommonLib <commit> (<date>): 474 declarations read, 0 not
  ...
1.10.163: 224 of 224 call sites hold, 75 absent; 129 of 129 patch sites hold, 46 absent
```

## What it doesn't

- That the site is the right one: a call of the same function a few lines on passes too. The comment and the probe are for that.
- That a function's IDs are the same function on each version: IDMatch's `check` does that.
- That a version marked as without the site has none.

## Why it is here

FO4-CommonLib's own scripts take one or two exes from their user and need nothing else. This one needs all four exes and three
Address Libraries, which `inputs/` has, and uses the readers there are: ModREIndex's for an exe, LibxseSync's for the Address
Library, the sources and C++ text. VRAddressCheck still checks the call sites on VR, for those who have only the library;
no other tool reads a patch site's bytes.

## Files

| File | What |
| --- | --- |
| `site_check.py` | The command line |
| `sites.py` | Reads the declarations |
| `check.py` | Judges a site on an exe |

`tests/test_baseline.py` has the counts of a fixed commit on the real exes; it is skipped without them.
