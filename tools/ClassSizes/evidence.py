"""What one exe shows of a class's size: what its deleting destructor frees, what is allocated for it, what lies behind it
in the classes built on it, and how far the code that gets the object reaches into it."""

import re
from collections import Counter, defaultdict
from dataclasses import dataclass, field

from tools.ClassSizes.hierarchy import Node, read_classes
from tools.VRLayoutCheck.binary import Binary, Class

# the deletes with a size, which only the newer compiler calls: the engine's, and the empty one that classes with a delete of
# their own have
SIZED_DELETE = {"ng": (2320482, 2287570), "ae": (4506708, 2287570)}
# how far a pointer is followed into the functions it is handed to
DEPTH = 6
# more functions than this hand their object to it: a utility, and what it reads says nothing about one class
SHARED = 400
REGISTERS = ("rcx", "rdx", "r8", "r9")

# what a function does behind one argument: offset -> width
Spans = dict[int, int]


@dataclass
class Found:
    """
    One exe's evidence about one class. `deleted` is the size its own deleting destructor frees; `allocated` the sizes
    of its allocations by how often; `gaps` the distances to the base that follows it, in the classes where one does;
    `spans` what the code that gets an object touches, offset by offset, a base or member of a known size included;
    `room` the least bytes a class that ends with it leaves it, with that class.
    """

    deleted: int | None = None
    allocated: Counter = field(default_factory=Counter)
    gaps: dict[int, list[str]] = field(default_factory=dict)
    spans: Spans = field(default_factory=dict)
    room: tuple[int, str] | None = None

    @property
    def reach(self) -> int:
        """
        The end of the last byte the code touches.
        """
        return max((offset + width for offset, width in self.spans.items()), default=0)


class Exe:
    """
    One exe's classes. `sizes` are the sizes known already, by class: a base or a member of such a class counts whole.
    """

    def __init__(self, binary: Binary, sizes: dict[str, int], members: dict[str, list[int]] | None = None):
        self.binary, self.sizes, self.members = binary, sizes, members or {}
        self.nodes: dict[str, Node] = read_classes(binary.image)
        self.made_by = {maker: found.name for found in binary.classes.values() for maker in found.makers}
        self.fields = self.read_fields()
        self.above: dict[str, set[str]] = {}
        self.holders = self.read_holders()
        self.known: dict[tuple[int, int], Spans] = {}
        self.free = {binary.exe.at(number) for number in SIZED_DELETE.get(binary.exe.name, ())}

    def read_fields(self) -> dict[int, list[tuple[int, int, str]]]:
        """
        The objects each function makes inside one of its arguments: (argument, offset, class), by the constructor or
        destructor it calls there and by the vtable it stores there.
        """
        found = defaultdict(list)
        for flow in self.binary.flows.values():
            for callee, _, known in flow.calls:
                value = known.get("rcx")
                if value and value[0] == "p" and value[2] >= 0 and callee in self.made_by:
                    found[flow.start].append((value[1], value[2], self.made_by[callee]))
            for (kind, which, offset), table, _ in flow.tables:
                if kind == "p" and table in self.binary.vtables:
                    name, part = self.binary.vtables[table]
                    if offset >= part:
                        found[flow.start].append((which, offset - part, name))
        return found

    def follow(self, function: int, argument: int, depth: int = DEPTH, trail: frozenset = frozenset()) -> Spans:
        """
        What a function and the ones it hands the pointer to touch behind one argument.
        """
        key = (function, argument)
        if key in self.known:
            return self.known[key]
        flow = self.binary.flows.get(function)
        if flow is None or key in trail:
            return {}
        spans: Spans = {}

        def add(offset: int, width: int) -> None:
            if offset >= 0:
                spans[offset] = max(width, spans.get(offset, 0))

        for which, offset, width, _, _ in flow.accesses:
            if which == argument:
                add(offset, width)
        for which, offset, name in self.fields.get(function, ()):
            if which == argument and name in self.sizes:
                add(offset, self.sizes[name])
        if depth:
            for callee, _, known in flow.calls:
                for position, register in enumerate(REGISTERS):
                    value = known.get(register)
                    if value and value[0] == "p" and value[1] == argument and value[2] >= 0 and self.binary.receivers[callee] <= SHARED:
                        for offset, width in self.follow(callee, position, depth - 1, trail | {key}).items():
                            add(value[2] + offset, width)
        if depth == DEPTH or not trail:
            self.known[key] = spans
        return spans

    def read_holders(self) -> dict[int, set[str]]:
        """
        The classes whose vtables each function is in.
        """
        found = defaultdict(set)
        for name, some in self.binary.classes.items():
            for part, (_, count) in some.tables.items():
                for slot in range(count):
                    if function := self.binary.slot(name, part, slot):
                        found[function].add(name)
        return found

    def related(self, name: str) -> set[str]:
        """
        A class and every base of it.
        """
        if name not in self.above:
            node = self.nodes.get(name)
            self.above[name] = {name}.union(*(self.related(base) for base, _ in node.bases)) if node else {name}
        return self.above[name]

    def owned(self, function: int, name: str) -> bool:
        """
        Whether a function in the class's vtable is the class's or a base's. The linker puts equal functions of unrelated
        classes in one place, and what such a one is handed says nothing: a common base must hold it for all who have it.
        """
        holders = self.holders.get(function, set())
        if len(holders) < 2:
            return True
        shared = set.intersection(*(self.related(holder) for holder in holders))
        return bool(shared & self.related(name))

    def own_spans(self, name: str) -> Spans:
        """
        What the class's virtual functions, constructors and destructor touch, its bases of known size, and the member
        functions `members` names.
        """
        spans: Spans = {}
        node, found = self.nodes.get(name), self.binary.classes.get(name)
        for base, offset in node.bases if node else ():
            if base in self.sizes and self.sizes[base] > 1:
                spans[offset] = self.sizes[base]
        roots = [(function, part) for function, part in self.binary.roots(name) if self.owned(function, name)] if found else []
        for function, part in roots + [(member, 0) for member in self.members.get(name, ())]:
            for offset, width in self.follow(function, 0).items():
                spans[part + offset] = max(width, spans.get(part + offset, 0))
        return spans

    def deleted(self, name: str) -> int | None:
        """
        The size the class's deleting destructor frees `this` with.
        """
        found: Class | None = self.binary.classes.get(name)
        if not found or 0 not in found.tables:
            return None
        sizes = set()
        for slot in range(found.tables[0][1]):
            flow = self.binary.flows.get(self.binary.slot(name, 0, slot))
            for callee, _, known in flow.calls if flow else ():
                size = known.get("rdx")
                if callee in self.free and known.get("rcx") == ("p", 0, 0) and size and size[0] == "i":
                    sizes.add(size[2])
        return sizes.pop() if len(sizes) == 1 else None

    def read(self, name: str) -> Found:
        """
        Everything the exe shows of one class.
        """
        node, found = self.nodes.get(name), Found(self.deleted(name))
        if name in self.binary.classes:
            found.allocated = self.binary.classes[name].sizes
        for whole, _, distance in node.followed if node else ():
            found.gaps.setdefault(distance, []).append(whole)
        found.spans = self.own_spans(name)
        return found


def member_names(names: dict[int, str], exe) -> dict[str, list[int]]:
    """
    The member functions a symbol names, by class. A name doesn't say whether a function is static, so a class whose
    reach comes from one of these is worth a look.
    """
    found = defaultdict(list)
    for number, name in names.items():
        plain = re.sub(r"\(.*", "", name)
        rva = exe.at(number)
        if rva in exe.functions and "<" not in plain and "::" in plain:
            found[plain.rpartition("::")[0]].append(rva)
    return found
