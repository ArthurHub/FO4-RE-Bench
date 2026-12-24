"""What an exe does with its classes: their hierarchy and vtables from RTTI, their sizes from where they are
allocated, and which offsets their functions use."""

import struct
from collections import Counter, defaultdict
from dataclasses import dataclass, field

from tools.IDMatch.exes import Exe
from tools.ModREIndex.image import IMAGE_BASE, demangle
from tools.VRLayoutCheck.flow import Flow, Value

# how far a pointer is followed into the functions it is handed to
DEPTH = 2
# a callee that more functions hand their object to is a utility; what it does says nothing about one class
MAX_FOLLOWED = 400


def allocated_sizes(calls: list[dict[str, Value]]) -> list[int | None]:
    """
    The size each call of one allocator asks for, None where it isn't known. An allocator takes the size first, or
    second behind its heap: where more of its calls have a constant. The other register may hold a constant too, one
    left over from the code before.
    """
    constants = [sum(known.get(name, ("",))[0] == "i" for known in calls) for name in ("rcx", "rdx")]
    first = constants[0] >= constants[1]
    held = [known.get("rcx" if first else "rdx") for known in calls]
    return [value[2] if value and value[0] == "i" else None for value in held]


@dataclass
class Class:
    """
    A class with RTTI. `bases` are its bases with their offsets, the class itself left out; `tables` its vtables by
    the offset of the part they are for: address and slot count; `sizes` the sizes it is allocated with, by how often.
    """

    name: str
    bases: list[tuple[str, int]] = field(default_factory=list)
    tables: dict[int, tuple[int, int]] = field(default_factory=dict)
    sizes: Counter = field(default_factory=Counter)
    # the functions that store its vtable into an argument: its constructors and destructor
    makers: set[int] = field(default_factory=set)


class Binary:
    """
    One exe with its functions followed.
    """

    def __init__(self, exe: Exe, flows: dict[int, Flow]):
        self.exe, self.flows, self.image = exe, flows, exe.image
        self.classes: dict[str, Class] = {}
        self.vtables: dict[int, tuple[str, int]] = {}
        self.read_rtti()
        self.receivers: Counter = Counter()
        for flow in flows.values():
            self.receivers.update({callee for callee, _, known in flow.calls if known.get("rcx", ("",))[0] == "p"})
        self.read_makers()

    def read_rtti(self) -> None:
        """
        Every vtable with RTTI: its class, the bases of that class, and the part of the object the vtable is for.
        """
        _, rva, _, raw, raw_size = next(section for section in self.image.sections if section[0] == ".rdata")
        data = self.image.data[raw : raw + raw_size]
        words = struct.unpack(f"<{len(data) // 8}Q", data[: len(data) // 8 * 8])
        low, high = next((start + IMAGE_BASE, start + IMAGE_BASE + size) for label, start, size, _, _ in self.image.sections if label == ".text")
        locators = {}
        for at in range(0, len(data) - 24, 4):
            if data[at : at + 4] == b"\1\0\0\0":
                _, offset, displacement, descriptor, hierarchy, itself = struct.unpack_from("<IIIIII", data, at)
                if itself == rva + at and not displacement and self.image.file_offset(descriptor + 16):
                    locators[IMAGE_BASE + itself] = (self.type_name(descriptor), offset, hierarchy)
        for i, word in enumerate(words):
            if word not in locators:
                continue
            name, offset, hierarchy = locators[word]
            end = i + 1
            while end < len(words) and low <= words[end] < high:
                end += 1
            if end == i + 1:
                continue
            address = rva + (i + 1) * 8
            found = self.classes.setdefault(name, Class(name))
            if offset not in found.tables:
                found.tables[offset] = (address, end - i - 1)
            self.vtables[address] = (name, offset)
            if not found.bases:
                found.bases = self.read_bases(hierarchy)

    def type_name(self, descriptor: int) -> str:
        """
        The class of an RTTI type descriptor.
        """
        at = self.image.file_offset(descriptor + 16)
        return demangle(self.image.data[at : self.image.data.index(b"\0", at)].decode("latin1"))

    def read_bases(self, hierarchy: int) -> list[tuple[str, int]]:
        """
        The bases in an RTTI class hierarchy, depth first, each with its offset in the object. Virtual ones are left out.
        """
        at = self.image.file_offset(hierarchy)
        count, array = struct.unpack_from("<II", self.image.data, at + 8)
        found = []
        for i in range(1, count):
            entry = struct.unpack_from("<I", self.image.data, self.image.file_offset(array) + i * 4)[0]
            descriptor, _, offset, virtual = struct.unpack_from("<IIii", self.image.data, self.image.file_offset(entry))
            if virtual == -1:
                found.append((self.type_name(descriptor), offset))
        return found

    def slot(self, name: str, offset: int, slot: int) -> int | None:
        """
        The function in a slot of one of a class's vtables.
        """
        address, count = self.classes[name].tables[offset]
        return self.image.pointer(address + slot * 8) if slot < count else None

    def read_makers(self) -> None:
        """
        Sorts the functions that store vtables: into an argument, a constructor or destructor of the class; into what
        a call returned, the place it is allocated, and that call's constant argument is its size.
        """
        allocated, inlined = [], set()
        for flow in self.flows.values():
            stored = defaultdict(list)
            for (kind, which, offset), table, index in flow.tables:
                if table in self.vtables and offset == self.vtables[table][1]:
                    stored[kind, which].append((index, self.vtables[table][0]))
            for (kind, which), names in stored.items():
                every = {name for _, name in names}
                # a constructor stores its bases' vtables before its own, a destructor after
                own = [name for name in every if not any(name in {base for base, _ in self.classes[other].bases} for other in every)]
                if len(own) != 1:
                    continue
                if kind == "p" and which == 0:
                    self.classes[own[0]].makers.add(flow.start)
                elif kind == "r":
                    inlined.add((flow.start, which))
                    call = next(((callee, known) for callee, index, known in flow.calls if index == which), None)
                    if call:
                        allocated.append((own[0], call[0], call[1]))
        made_by = {maker: found.name for found in self.classes.values() for maker in found.makers}
        for flow in self.flows.values():
            # the same with the constructor called instead of inlined
            before = {index: (callee, known) for callee, index, known in flow.calls}
            for callee, _, known in flow.calls:
                value = known.get("rcx", ("", 0, 0))
                # a class derived from it stores its own vtable after the call
                if callee in made_by and value[0] == "r" and not value[2] and value[1] in before and (flow.start, value[1]) not in inlined:
                    source = before[value[1]]
                    allocated.append((made_by[callee], source[0], source[1]))
        # an allocator is a function many different classes get their memory from
        used = defaultdict(list)
        for name, callee, known in allocated:
            used[callee].append((name, known))
        for calls in used.values():
            if len({name for name, _ in calls}) < 5:
                continue
            for (name, _), size in zip(calls, allocated_sizes([known for _, known in calls])):
                if size and 8 <= size < 0x100000:
                    self.classes[name].sizes[size] += 1

    def roots(self, name: str) -> list[tuple[int, int]]:
        """
        The functions that get an object of a class as their first argument, each with the offset into the object that
        argument points at: the ones in its vtables, its constructors and its destructor.
        """
        found = self.classes[name]
        some = [(function, offset) for offset, (_, count) in found.tables.items() for slot in range(count) if (function := self.slot(name, offset, slot))]
        return list(dict.fromkeys(some + [(maker, 0) for maker in sorted(found.makers)]))

    def stores(self, name: str) -> dict[int, int]:
        """
        What a class's constructors and destructor write into the object themselves: each offset with the widest write.
        """
        found: dict[int, int] = {}
        for maker in self.classes[name].makers:
            for which, at, width, kind, _ in self.flows[maker].accesses:
                if which == 0 and kind == "w" and at >= 0:
                    found[at] = max(width, found.get(at, 0))
        return dict(sorted(found.items()))

    def uses(self, function: int, offset: int = 0, argument: int = 0, depth: int = DEPTH) -> dict[int, list[tuple[int, int, str]]]:
        """
        What a function, and those it hands the pointer to, access through one argument: by function, the offset in
        the object, the width, and "r" or "w". `offset` is where in the object the argument points.
        """
        found: dict[int, list[tuple[int, int, str]]] = {}
        todo, seen = [(function, offset, argument, depth)], set()
        while todo:
            at, base, which, left = todo.pop()
            flow = self.flows.get(at)
            if flow is None or (at, base, which) in seen:
                continue
            seen.add((at, base, which))
            found.setdefault(at, []).extend((base + where, width, kind) for who, where, width, kind, _ in flow.accesses if who == which)
            if left:
                for callee, _, known in flow.calls:
                    for position, register in enumerate(("rcx", "rdx", "r8", "r9")):
                        value = known.get(register)
                        if value and value[0] == "p" and value[1] == which and self.receivers[callee] <= MAX_FOLLOWED:
                            todo.append((callee, base + value[2], position, left - 1))
        return found
