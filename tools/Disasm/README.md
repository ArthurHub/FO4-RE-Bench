# Disasm

Reads the code of the game's exes, one function, address or class at a time, from the decrypted exes in `inputs/`.
Call targets and data are named: by the exe's own RTTI, strings and settings, by the address-library database (1.10.163
and VR) and by the [name list for 1.11.221](../../docs/sources.md#the-name-list-for-111221) (1.10.984 and 1.11.x).

The exes are `og` (1.10.163), `ng` (1.10.984), `ae` (1.11.240) and `vr`. A target is an ID of that exe's Address
Library, or an address as `0x...`, with or without the image base.

| Command | What it answers |
| --- | --- |
| `show vr 1340948 [--grep <regex>] [--compact]` | What does this function do? |
| `range og 0x1000 0x1040` | What is in this range? |
| `diff og:1340948 vr:1340948` | What differs between two builds of a function? Exit 1 when anything does |
| `callers vr 1340948 [--args rcx,edx]` | Who calls it, from which vtable slots, and what sets the arguments? |
| `refs vr 303410 [--span 0x20]`, `refs vr --string <text>` | What reads or writes a global, or uses a string? |
| `uses vr 0xF00000 0xF10000 "\+ 0x9c8\]"` | Which instructions of a range match? |
| `functions vr 0x1b4aa00 0x1b4ab00` | Which functions are in a range, how large, with how many callers? |
| `fields vr 1340948 [--argument 1]` | Which offsets does it read and write behind an argument, and whom does it hand it to? |
| `makers og,vr PlayerCamera` | Which functions store the class's vtables: constructors, destructor, places that make one |
| `slots og,vr PlayerCamera [--part 0x38] [--body 6]` | Which functions are in the class's vtable? |
| `start 1340948:2267045` | Which bytes does a 5-byte hook at the start replace, on each exe? |
| `where vr 0x835510` | What is this address? |
| `names "^PlayerCamera::"` | Which IDs have such a name? |
| `hint 2222410`, `hint "^PlayerCamera::"` | What does the unproven [name list for 1.11.240](../../docs/sources.md#the-name-list-for-111240) call it? No other command reads that list |

```text
$ py -3.13 tools/Disasm/disasm.py show vr 1340948 --max 7
--- vr 1340948 0x1b4aa90 1340948 BSSoundHandle::Stop(void), 18 instructions
0x1b4aa90 push rbx
0x1b4aa92 sub rsp, 0x20
0x1b4aa96 mov ebx, dword ptr [rcx]
0x1b4aa98 cmp ebx, -1
0x1b4aa9b je 0x1b4aab8
0x1b4aa9d mov byte ptr [rcx + 5], 2
0x1b4aaa1 call 0x1b4c3f0  ; 679748 BSAudioManager::QInstance(void)
  ... cut at 7: --max shows more

$ py -3.13 tools/Disasm/disasm.py callers vr 1340948 --args rcx --max 200
--- vr 1340948 0x1b4aa90 1340948 BSSoundHandle::Stop(void): 102 calls, 0 pointers to it
  ...
  call 0x14d2985 in 0x14d2960+25 1083179 GameScript::... | lea rcx, [rsp + 0x20]
  jmp 0x1040b67 in 0x1040b60+7 (no ID, no caller) | add rcx, 0x140
```

A command takes 3 to 5 seconds: it loads the exe, and searches of the whole code take one more. It needs `capstone`,
which is in `py -3.13` here, and uses IDMatch's `cache/`, which the first run of any of the tools fills. Exit 2 is a target
or an input that doesn't exist.

## Traps

- **A long listing is cut** (`--max`), and says so. `--grep` and `--compact` keep a listing short: `--compact` leaves
  out the stack frame's instructions and gives offsets from the function's start.
- **`callers` is only the direct calls.** A virtual function is called through its vtable: the `pointer` lines say
  which slot it is in, and `uses` finds calls of the slot (`call qword ptr \[rax \+ 0x...\]`), of every class.
- **"no ID, no caller"** is code that only a vtable or a table of pointers leads to. No function list has it, so it is
  found by its bytes.
- **`refs` of a function** is what takes its address. Its calls are in `callers`.
- **`diff` names functions by ID** only between two exes that number them alike: `og` and `vr`, `ng` and `ae`. Between
  the two pairs a call of another function isn't shown. Registers and stack offsets are never compared.
- **`makers` needs RTTI.** A constructor inlined into its caller is listed as "makes one", with the constants of the call
  that got the memory: one of them is the size.
- **`fields` follows the argument through the function only**, not into those it hands it to; the listing says to
  whom. It reads a loop once.
- **An ID the database or the PDB names is a lead**: the name can be of another function on the same address, or
  wrong. The code decides. A name from `hint` is less than that: nobody knows who made the list, or from what.
- Not for a whole class or library: VRLayoutCheck's `show` and `check` compare the declarations, and IDMatch finds a
  function on another version.

## Files

| File | What |
| --- | --- |
| `disasm.py` | The command line |
| `reader.py` | A function's instructions, what they point at, and names |
| `listing.py` | `show` and `diff` |
| `search.py` | The other commands |

`tests/test_baseline.py` checks known places of the real exes, in about 10 seconds; it is skipped until the cache has them.
