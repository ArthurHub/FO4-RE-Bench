"""Objects that are never allocated: the ones a function builds on its stack, and the ones that are globals.

A visitor or a collector is built by its callers in their frame, a singleton in the data section. What the class's own code
touches is the least it can be; the next place that is used for something else is the most.
"""

import bisect
from dataclasses import dataclass, field

from tools.VRLayoutCheck.binary import Binary
from tools.VRLayoutCheck.flow import Tracker, Value

REGISTERS = ("rcx", "rdx", "r8", "r9")


@dataclass
class Frame:
    """
    The stack of one function, by offset from the return address. `used` has each access as (offset, width, "r" or "w",
    instruction); `handed` each address given to a call as (offset, callee, argument, instruction); `taken` each address
    computed, whatever is done with it; `stored` each vtable written as (offset, vtable). `globals` are the vtables written to
    the data section, as (address, vtable). `asked` is the constant arguments of each call that is made through a vtable or
    a pointer, by its instruction, and `placed` each vtable written to what a call returned, as (instruction, vtable):
    together the allocations from a heap of the class's own. `given` is the same for a function called on it: (instruction,
    callee).
    """

    used: list[tuple[int, int, str, int]] = field(default_factory=list)
    handed: list[tuple[int, int, int, int]] = field(default_factory=list)
    taken: set[int] = field(default_factory=set)
    stored: list[tuple[int, int]] = field(default_factory=list)
    globals: list[tuple[int, int]] = field(default_factory=list)
    asked: dict[int, set[int]] = field(default_factory=dict)
    placed: list[tuple[int, int]] = field(default_factory=list)
    given: list[tuple[int, int]] = field(default_factory=list)


class StackTracker(Tracker):
    """
    The pass over one function that also keeps what it does with its own frame.
    """

    def __init__(self, start: int):
        super().__init__(start)
        self.frame = Frame()

    def touch(self, at: Value | None, width: int, kind: str, index: int) -> None:
        if at is not None and at[0] == "s" and at[1] == 0:
            self.frame.used.append((at[2], width, kind, index))
        super().touch(at, width, kind, index)

    def store(self, at: Value | None, value: Value | None, width: int) -> None:
        if at is not None and value and value[0] == "v":
            if at[0] == "s" and at[1] == 0:
                self.frame.stored.append((at[2], value[2]))
            elif at[0] == "v":
                self.frame.globals.append((at[2], value[2]))
            elif at[0] == "r" and at[2] == 0:
                self.frame.placed.append((at[1], value[2]))
        super().store(at, value, width)

    def assign(self, mnemonic, target, source, rest) -> None:
        if mnemonic == "lea" and source and source[0] == "s" and source[1] == 0:
            self.frame.taken.add(source[2])
        super().assign(mnemonic, target, source, rest)

    def branch(self, index: int, following: int, mnemonic: str, operands: str) -> str:
        if mnemonic == "call":
            direct = int(operands, 16) if operands.startswith("0x") else 0
            if not direct:
                self.frame.asked[index] = {value[2] for name in REGISTERS if (value := self.registers.get(name)) and value[0] == "i"}
            elif (made := self.registers.get("rcx")) and made[0] == "r" and made[2] == 0:
                self.frame.given.append((made[1], direct))
            for position, register in enumerate(REGISTERS):
                value = self.registers.get(register)
                if value and value[0] == "s" and value[1] == 0:
                    self.frame.handed.append((value[2], direct, position, index))
        return super().branch(index, following, mnemonic, operands)


def read_frame(binary: Binary, function: int) -> Frame:
    """
    Follows one function for its frame.
    """
    image = binary.image
    pieces = [(low, high) for low, high, root in zip(image.starts, image.ends, image.roots) if root == function]
    if not pieces:
        return Frame()
    pieces.sort(key=lambda piece: piece[0] != function)
    tracker = StackTracker(function)
    tracker.run(image, pieces)
    return tracker.frame


def sites(binary: Binary, name: str, limit: int = 60) -> list[tuple[int, int, Frame]]:
    """
    The functions that build an object of the class on their stack, each with where the object starts.
    """
    found = binary.classes.get(name)
    if not found or 0 not in found.tables:
        return []
    table = found.tables[0][0]
    asked = dict.fromkeys(binary.exe.readers.get(table, []))
    for maker in found.makers:
        asked.update(dict.fromkeys(binary.exe.callers.get(maker, [])))
    out = []
    for function in list(asked)[:limit]:
        frame = read_frame(binary, function)
        starts = {offset for offset, stored in frame.stored if stored == table}
        starts |= {offset for offset, callee, position, _ in frame.handed if position == 0 and callee in found.makers}
        out += [(function, start, frame) for start in sorted(starts)]
    return out


def heaped(binary: Binary, name: str, least: int, limit: int = 60) -> dict[int, int]:
    """
    The sizes the class is allocated with through a heap's vtable, each with a function that does: the constant argument
    of the call whose result its vtable is written to, when only one of them can hold the class.
    """
    found, out = binary.classes.get(name), {}
    if not found or 0 not in found.tables:
        return out
    table = found.tables[0][0]
    asked = dict.fromkeys(binary.exe.readers.get(table, []))
    for maker in found.makers:
        asked.update(dict.fromkeys(binary.exe.callers.get(maker, [])))
    for function in list(asked)[:limit]:
        frame = read_frame(binary, function)
        calls = {index for index, stored in frame.placed if stored == table} | {index for index, callee in frame.given if callee in found.makers}
        for index in calls:
            fits = {size for size in frame.asked.get(index, ()) if least <= size < 0x100000 and size % 8 == 0}
            if len(fits) == 1:
                out[fits.pop()] = function
    return out


def behind(frame: Frame, start: int, least: int) -> tuple[int, str] | None:
    """
    How far behind an object's start the function keeps something else, and what tells it apart from a member: it is read
    or its address is taken there. `least` is what the object's own code reaches; a place that is only written may be a
    member nobody reads.
    """
    places = {}
    for offset, _, kind, _ in frame.used:
        if offset >= start + least:
            places.setdefault(offset, set()).add(kind)
    for offset in frame.taken:
        if offset >= start + least:
            places.setdefault(offset, set()).add("address")
    if start < 0:
        places.setdefault(0, set()).add("return address")
    if not places:
        return None
    offset = min(places)
    return offset - start, "/".join(sorted(places[offset]))


def filled(frame: Frame, start: int, size: int) -> tuple[tuple[int, int], ...]:
    """
    The places of an object of a known size that its function writes: offset and width.
    """
    return tuple(sorted({(offset - start, width) for offset, width, kind, _ in frame.used if kind == "w" and start <= offset < start + size}))


class Globals:
    """
    The data section of one exe: the addresses its code names.
    """

    def __init__(self, binary: Binary):
        self.binary = binary
        self.named = sorted(address for address in binary.exe.readers if binary.image.section(address) == ".data")

    def made(self, name: str) -> dict[int, int]:
        """
        The global objects of a class, each with the function that makes it, 0 for one the image has ready.
        """
        found = self.binary.classes.get(name)
        if not found or 0 not in found.tables:
            return {}
        table, out = found.tables[0][0], {}
        for function in self.binary.exe.readers.get(table, [])[:60]:
            out.update({address: function for address, stored in read_frame(self.binary, function).globals if stored == table})
        for maker in found.makers:
            for caller in self.binary.exe.callers.get(maker, []):
                for callee, _, known in self.binary.flows[caller].calls:
                    if callee == maker and known.get("rcx", ("",))[0] == "v":
                        out[known["rcx"][2]] = caller
        return out

    def behind(self, address: int, least: int) -> tuple[int, bool] | None:
        """
        How far behind an object the code names the next address past its first `least` bytes, and whether that is something
        else: no function that names it names the object too.
        """
        readers, low = self.binary.exe.readers, bisect.bisect_left(self.named, address)
        at = bisect.bisect_left(self.named, address + least)
        if at == len(self.named):
            return None
        object_users = {function for place in self.named[low:at] for function in readers[place]}
        return self.named[at] - address, not object_users & set(readers[self.named[at]])
