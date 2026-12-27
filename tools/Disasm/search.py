"""Finds code by what it does: who calls a function and with what, what refers to an address, which instructions match,
which functions store a class's vtable, and the functions in a vtable's slots."""

import bisect
import re
import struct
from collections.abc import Iterator

from tools.Disasm import reader
from tools.Disasm.reader import Code, Instruction
from tools.IDMatch.exes import Exe
from tools.LibxseSync.trees import SourceError
from tools.ModREIndex.image import IMAGE_BASE
from tools.VRLayoutCheck.flow import ARGUMENTS, READ_ONLY, REGISTERS, Flow

# how many instructions in front of a call an argument is looked for in
WINDOW = 45
# longer than any vtable of the game
MAX_SLOTS = 600
# a function without a frame, a caller and an ID is shorter than this
UNLISTED = 0x1000


def owner_line(code: Code, rva: int) -> str:
    """
    An address with the function it is in, by address and name, and the offset into it.
    """
    owner = code.owner(rva)
    return f"{rva:#x} in {owner:#x}+{rva - owner:x} {code.name(owner)}".rstrip() if owner is not None else f"{rva:#x} in no function"


def cut(lines: list[str], most: int) -> list[str]:
    """
    The first lines, with a last one that says how many more there are.
    """
    return lines[:most] + ([f"  ... and {len(lines) - most} more: --max shows them"] if len(lines) > most else [])


def setter(everything: list[Instruction], index: int, register: str) -> str:
    """
    The last instruction before a call that sets an argument register, in any width; a question mark when the window
    has none, or another call comes first.
    """
    wide = REGISTERS.get(register, (register, 8))[0]
    names = {name for name, (full, _) in REGISTERS.items() if full == wide} | {register}
    for found in reversed(everything[max(0, index - WINDOW) : index]):
        if found.mnemonic not in READ_ONLY and found.operands.partition(",")[0] in names:
            return found.text()
        if found.mnemonic == "call":
            break
    return f"{register} ?"


def callers(code: Code, target: str, arguments: list[str], most: int) -> str:
    """
    Every direct call and jump to a function, with the function it is in and, when asked for, what sets the arguments;
    then the vtable slots and other pointers that hold it.
    """
    start = code.resolve(target)
    lines, calling = [], sorted(code.exe.callers.get(start, []))
    for function in calling:
        everything = list(code.function(function))
        for index, found in enumerate(everything):
            if found.branch == start:
                setters = " | ".join(setter(everything, index, name) for name in arguments)
                lines.append(f"  {found.mnemonic} {owner_line(code, found.address)}" + (f" | {setters}" if setters else ""))
    for found in code.raw_references(start, start + 1, branches=True):
        if code.owner(found.address) not in code.exe.functions:
            everything = list(code.between(before_padding(code, found.address), found.address + found.size))
            setters = " | ".join(setter(everything, len(everything) - 1, name) for name in arguments)
            lines.append(f"  {found.mnemonic} {unlisted(code, found.address)}" + (f" | {setters}" if setters else ""))
    tables = pointer_lines(code, start)
    heading = f"--- {code.exe.name} {target} {start:#x} {code.name(start)}: {len(lines)} calls, {len(tables)} pointers to it"
    return "\n".join([heading, *cut(lines, most), *cut(tables, most)])


def before_padding(code: Code, rva: int) -> int:
    """
    The start of the code an address is in, behind the padding or the function in front of it.
    """
    before = code.exe.order[code.exe.index(rva)] if code.exe.order and code.exe.order[0] <= rva else rva
    low = before + code.exe.functions[before].size if before in code.exe.functions else before
    padding = code.bytes_at(low, rva - low).rfind(b"\xcc") if rva - low < UNLISTED else -1
    return low + padding + 1 if rva - low < UNLISTED else rva


def unlisted(code: Code, rva: int) -> str:
    """
    An address in code no function list has: where that code starts, and the vtable slot that holds it.
    """
    start = before_padding(code, rva)
    held = next((table_of(code, place) for place in pointers(code, start)), "")
    return f"{rva:#x} in {start:#x}+{rva - start:x} (no ID, no caller{', ' + held if held else ''})"


def pointers(code: Code, target: int) -> Iterator[int]:
    """
    The places in the exe's data that hold a pointer to an address.
    """
    data, wanted = code.image.data, struct.pack("<Q", target + IMAGE_BASE)
    for name, rva, _, raw, size in code.image.sections:
        if name not in (".rdata", ".data"):
            continue
        at = data.find(wanted, raw, raw + size)
        while at >= 0:
            if (at - raw) % 8 == 0:
                yield rva + at - raw
            at = data.find(wanted, at + 1, raw + size)


def pointer_lines(code: Code, target: int) -> list[str]:
    """
    A line for each pointer to an address, with the vtable slot it is.
    """
    return [f"  pointer {place:#x} {table_of(code, place)}".rstrip() for place in pointers(code, target)]


def table_of(code: Code, place: int) -> str:
    """
    The vtable slot a pointer is, when it is in a vtable the exe names; else the pointer's own name.
    """
    for slot in range(MAX_SLOTS):
        if (label := code.exe.labels.get(place - slot * 8, "")).startswith("vtable "):
            return f"{label} slot {slot:#x}"
        target = code.image.pointer(place - slot * 8)
        if target is None or code.image.section(target) != ".text":
            break
    return code.name(place)


def references(code: Code, low: int, high: int, most: int) -> str:
    """
    Every instruction whose rip-relative operand names an address of a range, and the pointers to the range's start.
    """
    reading = sorted({function for address, some in code.exe.readers.items() if low <= address < high for function in some})
    found = [item for function in reading for item in code.function(function) if item.data is not None and low <= item.data < high]
    lines = [f"  {owner_line(code, item.address)} | {behind(item, low, high)}" for item in found]
    for item in code.raw_references(low, high, branches=False):
        if item.data is not None and code.owner(item.address) not in code.exe.functions:
            lines.append(f"  {unlisted(code, item.address)} | {behind(item, low, high)}")
    tables = pointer_lines(code, low)
    heading = f"--- {code.exe.name} {low:#x} {code.name(low)}: {len(lines)} references, {len(tables)} pointers to it"
    if calls := len(code.exe.callers.get(low, [])):
        heading += f" ({calls} functions call it: see callers)"
    return "\n".join([heading, *cut(lines, most), *cut(tables, most)])


def behind(found: Instruction, low: int, high: int) -> str:
    """
    An instruction with how far behind the start of the range the address it names is.
    """
    return found.text() + (f" (+{found.data - low:x})" if high - low > 1 else "")


def strings(code: Code, text: str) -> list[int]:
    """
    The addresses of the C strings of the exe that hold a text.
    """
    found, wanted = [], text.encode()
    for name, rva, _, raw, size in code.image.sections:
        if name not in (".rdata", ".data"):
            continue
        at = code.image.data.find(wanted, raw, raw + size)
        while at >= 0:
            start = max(code.image.data.rfind(b"\0", raw, at) + 1, raw)
            found.append(rva + start - raw)
            at = code.image.data.find(wanted, code.image.data.index(b"\0", at), raw + size)
    return found


def between(code: Code, low: int, high: int) -> list[int]:
    """
    The starts of a range's functions.
    """
    order = code.exe.order
    some = order[bisect.bisect_left(order, low) : bisect.bisect_left(order, high)]
    if not some:
        raise SourceError(f"{code.exe.name} has no function from {low:#x} to {high:#x}")
    return some


def uses(code: Code, low: int, high: int, pattern: str, most: int) -> str:
    """
    The instructions of a range's functions whose text matches, each with its function.
    """
    wanted, some = re.compile(pattern), between(code, low, high)
    lines = [f"  {owner_line(code, found.address)} | {found.text()}" for start in some for found in code.function(start) if wanted.search(found.text())]
    return "\n".join([f"--- {code.exe.name} {low:#x} to {high:#x}: {len(lines)} instructions match in {len(some)} functions", *cut(lines, most)])


def functions(code: Code, low: int, high: int, most: int) -> str:
    """
    The functions of a range with their size and how many functions call them.
    """
    some = between(code, low, high)
    lines = [f"  {start:#x} size {code.exe.functions[start].size:#x}, {len(code.exe.callers.get(start, []))} callers {code.name(start)}".rstrip() for start in some]
    return "\n".join([f"--- {code.exe.name} {low:#x} to {high:#x}: {len(some)} functions", *cut(lines, most)])


def fields(code: Code, flows: dict[int, Flow], target: str, argument: int) -> str:
    """
    What a function reads and writes behind one of its arguments, by offset, and the calls it hands the argument to.
    """
    start = code.resolve(target)
    if start not in flows:
        raise SourceError(f"{target} is no function's start on {code.exe.name}")
    flow, seen = flows[start], {}
    for which, offset, width, kind, _ in flow.accesses:
        if which == argument:
            seen.setdefault((offset, width), set()).add(kind)
    lines = [f"  {offset:x} {'/'.join(sorted(kinds))} {width}" for (offset, width), kinds in sorted(seen.items())]
    for callee, _, known in flow.calls:
        held = {name: known[name] for name in ARGUMENTS if name in known}
        handed = [f"{name} = +{offset:x}" for name, (kind, which, offset) in held.items() if kind == "p" and which == argument]
        if handed:
            lines.append(f"  handed to {callee:#x} {code.name(callee, 70)}: {', '.join(handed)}")
    return "\n".join([f"--- {code.exe.name} {target} {start:#x} {code.name(start)}, argument {argument}", *(lines or ["  nothing"])])


def vtables(exe: Exe, name: str) -> dict[str, int]:
    """
    The vtables of a class by the offset of the part they are for, as the exe's labels write it.
    """
    wanted = f"vtable {name.removeprefix('RE::')}+"
    return {label.removeprefix(wanted): rva for rva, label in sorted(exe.labels.items()) if label.startswith(wanted)}


def makes(code: Code, flow: Flow | None, table: int) -> str:
    """
    What a function that reads a vtable's address does with it. For an object it just got the memory of, the constants
    of that call: one of them is the class's size.
    """
    for (kind, which, offset), stored, _ in flow.tables if flow else []:
        if stored == table and kind == "p":
            return f"stores it at argument {which} +{offset:x}: a constructor or destructor"
        if stored == table and kind == "r":
            call = next((item for item in flow.calls if item[1] == which), None)
            if call is None:
                return "makes one"
            constants = ", ".join(f"{name} = {call[2][name][2]:#x}" for name in ARGUMENTS if name in call[2] and call[2][name][0] == "i")
            return f"makes one at +{offset:x} of what {code.name(call[0], 40) or hex(call[0])}({constants}) returned"
    return "uses its address"


def makers(code: Code, flows: dict[int, Flow], name: str) -> str:
    """
    The functions that use each vtable of a class: its constructors and destructor, and the places that make one with
    the constructor inlined.
    """
    tables = vtables(code.exe, name)
    if not tables:
        raise SourceError(f"{code.exe.name} has no vtable of {name}: only a class with RTTI has a named one")
    lines = []
    for part, table in tables.items():
        lines.append(f"  vtable for +{part}: {table:#x} {code.name(table)}")
        for function in code.exe.readers.get(table, []):
            who = f"{function:#x} {code.name(function)}".rstrip()
            lines.append(f"    {who}, {len(code.exe.callers.get(function, []))} callers: {makes(code, flows.get(function), table)}")
    return "\n".join([f"--- {code.exe.name} {name}", *lines])


def slots(code: Code, target: str, part: str, first: int, count: int, body: int) -> str:
    """
    The functions in a vtable's slots; the vtable by its class and the part it is for, or by ID or address.
    """
    lines = []
    if target[0].isdigit():
        table = code.resolve(target)
    else:
        tables = vtables(code.exe, target)
        if part not in tables:
            some = f"; it has {', '.join(tables)}" if tables else ""
            raise SourceError(f"{code.exe.name} has no vtable of {target} for the part at {part}{some}")
        table = tables[part]
        lines = [f"  also for the part at +{other}: {rva:#x}" for other, rva in tables.items() if other != part]
    slot = 0
    while slot < MAX_SLOTS:
        function = code.image.pointer(table + slot * 8)
        if function is None or code.image.section(function) != ".text" or slot and code.exe.labels.get(table + slot * 8, "").startswith("vtable "):
            break
        if first <= slot < first + count:
            lines.append(f"  {slot:02X} {function:#x} {code.name(function)}".rstrip() + (f" | {short_body(code, function, body)}" if body else ""))
        slot += 1
    if not slot:
        raise SourceError(f"{target} is no vtable on {code.exe.name}")
    return "\n".join([f"--- {code.exe.name} {target} {table:#x} {code.name(table)}: {slot} slots", *lines])


def short_body(code: Code, function: int, most: int) -> str:
    """
    A function's first instructions on one line, up to its return.
    """
    found = []
    for item in code.function(function):
        found.append(item.text())
        if item.mnemonic in ("ret", "jmp") or len(found) == most:
            break
    return "; ".join(found)


def prologue(code: Code, rva: int, least: int = 5) -> str:
    """
    The whole instructions at a function's start that a jump of `least` bytes covers, as hex bytes, with a warning for
    one that can't be moved elsewhere: a branch, or one with a rip-relative operand.
    """
    size, warnings = 0, []
    for found in code.function(rva):
        size += found.size
        if found.branch is not None or found.data is not None or found.mnemonic in ("ret", "jmp", "call"):
            warnings.append(found.text())
        if size >= least:
            break
    return code.bytes_at(rva, size).hex(" ").upper() + (f"  ! can't be moved: {'; '.join(warnings)}" if warnings else "")


def place(code: Code, target: str) -> str:
    """
    What an address is: its section and name, and the function or vtable it is in.
    """
    rva = code.resolve(target)
    found = code.image.place(rva)
    said = f"{target} {rva:#x} {code.image.section(rva)} {code.name(rva)}".rstrip()
    if found is None:
        return f"{said}: no place in the code or data"
    if found.type:
        return f"{said}: {'the vtable' if found.kind == 'vtable' else f'slot {found.slot:#x} of the vtable'} of {found.type}"
    owner = code.owner(rva) if found.kind != "global" else None
    if owner is None:
        return f"{said}: {found.kind if found.kind == 'global' else 'between functions'}"
    parts = ", ".join(f"{low:#x}..{high:#x}" for low, high in code.pieces(owner))
    who = f"{owner:#x}+{rva - owner:x} {code.name(owner)}".rstrip()
    return f"{said}: in {who} ({parts}), {len(code.exe.callers.get(owner, []))} callers"


def named(pattern: str) -> list[tuple[int, str, str]]:
    """
    The IDs whose name in the database or the PDB matches: the ID, which libraries it is of, and the name.
    """
    wanted = re.compile(pattern)
    found = []
    for library, names in (("1.10.163, VR", reader.database()), ("1.10.984, 1.11.x", reader.public_names())):
        found += sorted((number, library, name) for number, name in names.items() if wanted.search(name))
    return found


def hinted(code: Code, wanted: str) -> list[str]:
    """
    What the 1.11.240 hint list calls an ID or an address, or which of its names match a regular expression: a line for
    each, with what the 1.11.221 PDB says of the same ID.
    """
    hints = reader.hint_names()
    if wanted.isdigit() or wanted.lower().startswith("0x"):
        rva = code.resolve(wanted)
        places = [place for place in (rva, code.owner(rva)) if place in hints][:1]
    else:
        pattern = re.compile(wanted)
        places = sorted(place for place, name in hints.items() if pattern.search(name))
    lines = []
    for place in places:
        number = code.exe.by_address.get(place)
        known = code.name_of_id(number) if number else ""
        # many of the hint list's long names are cut off
        said = "has the same" if known == hints[place] else f"has {known}" if known else "has no name"
        lines.append(f"hint {number or '(no ID)'} {place:#x} {hints[place]} | the 1.11.221 list {said}")
    return lines
