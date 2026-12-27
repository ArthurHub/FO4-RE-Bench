"""Every class the exe's type information names, with its direct bases and their offsets.

A class without a vtable is there too: the hierarchy of a class that derives from it lists it, with the number of bases
it contains itself, so its own bases can be told from its neighbours.
"""

import struct
from dataclasses import dataclass, field

from tools.ModREIndex.image import Image, demangle


@dataclass
class Node:
    """
    One class. `bases` are its direct bases with their offsets, in declared order; `virtual` is set when one of them is
    virtual, which leaves its place to a table. `followed` is what comes right behind it where it is a direct base and not
    the last one: (the class it is a base of, the next base, how far that is). The next base starts where this one ends,
    or at the next address it can be aligned to.
    """

    name: str
    bases: list[tuple[str, int]] = field(default_factory=list)
    virtual: bool = False
    followed: set[tuple[str, str, int]] = field(default_factory=set)


def class_name(image: Image, descriptor: int) -> str:
    """
    The class of a type descriptor.
    """
    at = image.file_offset(descriptor + 16)
    return demangle(image.data[at : image.data.index(b"\0", at)].decode("latin1"))


def read_hierarchies(image: Image) -> list[list[tuple[str, int, int, bool]]]:
    """
    The base class array of each class with a vtable: name, bases contained, offset, virtual; the class itself first.
    """
    _, rva, _, raw, size = next(section for section in image.sections if section[0] == ".rdata")
    data, seen, found = image.data[raw : raw + size], set(), []
    for at in range(0, len(data) - 24, 4):
        if data[at : at + 4] != b"\1\0\0\0":
            continue
        _, _, _, descriptor, hierarchy, itself = struct.unpack_from("<IIIIII", data, at)
        if itself != rva + at or hierarchy in seen or not image.file_offset(descriptor + 16):
            continue
        seen.add(hierarchy)
        count, array = struct.unpack_from("<II", image.data, image.file_offset(hierarchy) + 8)
        rows = []
        for i in range(count):
            entry = struct.unpack_from("<I", image.data, image.file_offset(array) + i * 4)[0]
            kind, contained, offset, displaced = struct.unpack_from("<IIii", image.data, image.file_offset(entry))
            rows.append((class_name(image, kind), contained, offset, displaced != -1))
        found.append(rows)
    return found


def read_classes(image: Image) -> dict[str, Node]:
    """
    Every class of the exe's type information by name.
    """
    found: dict[str, Node] = {}
    for rows in read_hierarchies(image):
        for i, (name, contained, offset, displaced) in enumerate(rows):
            node = found.setdefault(name, Node(name))
            if not node.bases and contained:
                at = i + 1
                while at <= i + contained:
                    node.bases.append((rows[at][0], rows[at][2] - offset))
                    node.virtual |= rows[at][3]
                    at += 1 + rows[at][1]
    for node in found.values():
        if node.virtual:
            continue
        # a base with a vtable moves in front of the ones without, so they lie by offset, not as declared
        placed = sorted(node.bases, key=lambda base: base[1])
        for (name, offset), (behind, start) in zip(placed, placed[1:]):
            found[name].followed.add((node.name, behind, start - offset))
    return found
