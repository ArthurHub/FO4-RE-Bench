"""Reads Havok's reflection out of a game's exe: its classes with their sizes, members, enums and defaults.

Havok describes its serialized classes with hkClass objects. Each is made at startup by a small initializer that calls one
constructor with constant arguments, and points at tables that are in the exe's data. So the initializers are followed
with their constants, and the tables are read. How the tables are laid out is what hkClass, hkClassMember and hkClassEnum
say of themselves, and the names of the member types are the exe's own.
"""

import struct
from collections.abc import Iterator
from dataclasses import asdict, dataclass, field

from tools.Disasm.reader import Code, Instruction
from tools.IDMatch.exes import Exe
from tools.LibxseSync.trees import SourceError
from tools.ModREIndex.image import IMAGE_BASE
from tools.VRLayoutCheck.flow import CLOBBERED, MEMORY, READ_ONLY, REGISTERS, TERMS

# hkClass's constructor by Address Library ID
CONSTRUCTOR = {"og": 602376, "vr": 602376, "ng": 2256048, "ae": 2256048}
ARGUMENTS = ("this", "name", "parent", "size", "interfaces", "interface_count", "enums", "enum_count", "members", "member_count", "defaults", "attributes", "flags", "version")
# the sizes of a member's entry, an enum's and an enumerator's in the tables
MEMBER, ENUM, ITEM = 0x28, 0x28, 0x10
# how many bytes a value of each type takes, and how a default of it is read; a struct takes its class's size
SIZES = {"void": 0, "bool": 1, "char": 1, "int8": 1, "uint8": 1, "int16": 2, "uint16": 2, "half": 2, "relarray": 4, "homogeneousarray": 24}
SIZES |= dict.fromkeys(("int32", "uint32", "real"), 4) | dict.fromkeys(("int64", "uint64", "ulong", "pointer", "functionpointer", "cstring", "stringptr"), 8)
SIZES |= dict.fromkeys(("vector4", "quaternion", "array", "simplearray", "variant"), 16)
SIZES |= dict.fromkeys(("matrix3", "rotation", "qstransform"), 48) | dict.fromkeys(("matrix4", "transform"), 64)
FORMATS = {"bool": "?", "char": "b", "int8": "b", "uint8": "B", "int16": "h", "uint16": "H", "int32": "i", "uint32": "I", "real": "f", "int64": "q", "uint64": "Q"}
FORMATS |= {"ulong": "Q", "half": "H", "vector4": "4f", "quaternion": "4f"}
# hkClassMember's flag for a member that isn't written to a file
NOT_SERIALIZED = 0x400

Constant = int | tuple[str, int]


@dataclass
class Enum:
    """
    An enum a class declares, with its values in the declared order.
    """

    name: str
    items: list[tuple[str, int]] = field(default_factory=list)


@dataclass
class Member:
    """
    One member. `of` is what a pointer, array, enum or flags is of: a type, or a class by its name; `count` is the
    length of a C array, 0 for a single one. `default` is None when the exe has none.
    """

    name: str
    offset: int
    size: int
    type: str
    of: str = ""
    count: int = 0
    serialized: bool = True
    default: object = None


@dataclass
class Class:
    """
    One reflected class, as one of the exe's hkClass objects describes it. Its members are its own, without its parent's.
    """

    name: str
    parent: str
    size: int
    version: int
    flags: int
    address: int
    enums: list[Enum] = field(default_factory=list)
    members: list[Member] = field(default_factory=list)

    def shape(self) -> dict:
        """
        Everything but the address, which every exe has another of.
        """
        return {name: value for name, value in asdict(self).items() if name != "address"}


class Constants:
    """
    Follows a function with the constants it moves around, in registers, on the stack and in the exe's data. A value that
    isn't known is None; an address on the stack is ("stack", offset from the entry).
    """

    def __init__(self):
        self.registers: dict[str, Constant] = {"rsp": ("stack", 0)}
        self.memory: dict[Constant, Constant | None] = {}

    def address(self, item: Instruction) -> Constant | None:
        """
        What the instruction's memory operand points at.
        """
        if item.data is not None:
            return item.data + IMAGE_BASE
        total: Constant = 0
        for sign, name, scale in TERMS.findall(MEMORY.search(item.operands).group(3)):
            value = self.registers.get(REGISTERS[name][0]) if name in REGISTERS else int(name, 0) * (-1 if sign == "-" else 1)
            if value is None or scale:
                return None
            total = plus(total, value)
        return total

    def value(self, item: Instruction, operand: str) -> Constant | None:
        """
        An operand's value: a register's, a constant, or what is known to be in memory.
        """
        if operand in REGISTERS:
            return cut(self.registers.get(REGISTERS[operand][0]), REGISTERS[operand][1])
        if "[" in operand:
            return self.memory.get(self.address(item))
        try:
            return int(operand, 0)
        except ValueError:
            return None

    def step(self, item: Instruction) -> None:
        """
        One instruction's effect.
        """
        first, _, second = (part.strip() for part in item.operands.partition(","))
        if item.mnemonic in ("push", "pop"):
            self.registers["rsp"] = plus(self.registers["rsp"], -8 if item.mnemonic == "push" else 8)
            if item.mnemonic == "pop":
                self.set(first, None)
        elif item.mnemonic in ("add", "sub") and first == "rsp":
            self.registers["rsp"] = plus(self.registers["rsp"], int(second, 0) * (1 if item.mnemonic == "add" else -1))
        elif item.mnemonic == "lea":
            self.set(first, self.address(item))
        elif item.mnemonic in ("mov", "movabs"):
            value = self.value(item, second)
            if first in REGISTERS:
                self.set(first, value)
            elif (at := self.address(item)) is not None:
                self.memory[at] = cut(value, 4) if first.startswith("dword") else value
        elif item.mnemonic == "xor" and first == second:
            self.set(first, 0)
        elif item.mnemonic == "call":
            for name in CLOBBERED:
                self.registers.pop(name, None)
        elif item.mnemonic not in READ_ONLY and first in REGISTERS:
            self.set(first, None)

    def set(self, register: str, value: Constant | None) -> None:
        """
        A register's new value. Writing its low 4 bytes clears the rest.
        """
        wide, width = REGISTERS.get(register, ("", 0))
        if value is None or width < 4:
            self.registers.pop(wide, None)
        else:
            self.registers[wide] = cut(value, width)

    def argument(self, index: int, jump: bool) -> Constant | None:
        """
        An argument of the call the pass is at. A jump leaves the return address of its own caller on the stack.
        """
        if index < 4:
            return self.registers.get(("rcx", "rdx", "r8", "r9")[index])
        return self.memory.get(plus(self.registers["rsp"], index * 8 + (8 if jump else 0)))


def plus(value: Constant, number: Constant) -> Constant | None:
    """
    The sum of two constants, None when both are places on the stack.
    """
    if isinstance(value, tuple) and isinstance(number, tuple):
        return None
    if isinstance(number, tuple):
        value, number = number, value
    return ("stack", value[1] + number) if isinstance(value, tuple) else value + number


def cut(value: Constant | None, width: int) -> Constant | None:
    """
    A constant's low bytes.
    """
    return value & (1 << width * 8) - 1 if isinstance(value, int) and width < 8 else value


class Reader:
    """
    The reflection of one exe.
    """

    def __init__(self, exe: Exe):
        self.exe, self.code = exe, Code(exe)
        self.constructor = exe.at(CONSTRUCTOR[exe.name])
        self.names: dict[int, str] = {}
        self.types: dict[int, str] = {}

    def objects(self) -> Iterator[dict[str, int]]:
        """
        The arguments of every call of the constructor that makes one of the exe's own objects, by name. The ones made at
        an address only the caller knows are copies.
        """
        for start in self.exe.callers[self.constructor]:
            state = Constants()
            for item in self.code.function(start):
                if item.branch == self.constructor:
                    found = {name: state.argument(i, item.mnemonic == "jmp") for i, name in enumerate(ARGUMENTS)}
                    if not isinstance(found["this"], int):
                        continue
                    # the version is the last one, and not always set
                    if any(not isinstance(value, int) for name, value in found.items() if name != "version"):
                        lost = ", ".join(name for name, value in found.items() if not isinstance(value, int))
                        raise SourceError(f"the hkClass made at {item.address:#x} has arguments that couldn't be followed: {lost}")
                    yield found
                state.step(item)

    def data(self, address: int, count: int) -> bytes:
        """
        Bytes of the exe's data at a full address.
        """
        return self.code.bytes_at(address - IMAGE_BASE, count)

    def text(self, address: int) -> str:
        """
        The C string at a full address, empty for null.
        """
        at = self.code.image.file_offset(address - IMAGE_BASE) if address else None
        return self.code.image.data[at : self.code.image.data.index(b"\0", at)].decode("latin1") if at is not None else ""

    def enum(self, address: int) -> Enum:
        """
        An enum's table entry with its items.
        """
        name, items, count = struct.unpack("<QQi", self.data(address, 20))
        entries = [struct.unpack("<qQ", self.data(items + i * ITEM, ITEM)) for i in range(count)]
        # the value is 4 bytes, and what is behind it is padding
        return Enum(self.text(name), [(self.text(label), struct.unpack("<i", struct.pack("<q", value)[:4])[0]) for value, label in entries])

    def read_types(self, made: list[dict[str, int]]) -> None:
        """
        The names of the member types by number, from hkClassMember's own enum. An old description of the class has fewer.
        """
        for found in made:
            if self.names[found["this"]] != "hkClassMember":
                continue
            for i in range(found["enum_count"]):
                items = self.enum(found["enums"] + i * ENUM).items
                if len(items) > len(self.types) and all(label.startswith("TYPE_") for label, _ in items):
                    self.types = {value: label.removeprefix("TYPE_").lower() for label, value in items}
        if not self.types:
            raise SourceError(f"{self.exe.name} has no hkClassMember with the names of the types")

    def read(self) -> list[Class]:
        """
        Every class, by name. A name may be there more than once: older descriptions of a class are kept for its files.
        """
        made = list(self.objects())
        self.names = {found["this"]: self.text(found["name"]) for found in made}
        self.read_types(made)
        sizes: dict[str, int] = {}
        for found in made:
            sizes[self.names[found["this"]]] = max(found["size"], sizes.get(self.names[found["this"]], 0))
        classes = []
        for found in {found["this"]: found for found in made}.values():
            item = Class(self.names[found["this"]], self.names.get(found["parent"], ""), found["size"], found["version"] or 0, found["flags"], found["this"] - IMAGE_BASE)
            item.enums = [self.enum(found["enums"] + i * ENUM) for i in range(found["enum_count"])] if found["enums"] else []
            item.members = self.members(found, item, sizes) if found["members"] else []
            classes.append(item)
        return sorted(classes, key=lambda item: (item.name, item.size, len(item.members), item.version))

    def members(self, found: dict[str, int], owner: Class, sizes: dict[str, int]) -> list[Member]:
        """
        A class's members from its table, with their defaults from another one.
        """
        members = []
        for i in range(found["member_count"]):
            entry = struct.unpack("<QQQBBHHHQ", self.data(found["members"] + i * MEMBER, MEMBER))
            name, class_, enum, type_, subtype, count, flags, offset, _ = entry
            kind, inner = self.types[type_], self.types[subtype]
            stored = inner if kind in ("enum", "flags") else kind
            of_class = self.names.get(class_, "") if class_ else ""
            size = (sizes.get(of_class, 0) if stored == "struct" else SIZES[stored]) * max(1, count)
            of = of_class or (inner if inner != "void" else "")
            if kind in ("enum", "flags"):
                named = self.enum(enum).name if enum else enum_of(self.text(name), owner.enums)
                of = f"{named}:{inner}" if named else inner
            default = self.default(found["defaults"], found["member_count"], i, stored) if found["defaults"] else None
            members.append(Member(self.text(name), offset, size, kind, of, count, not flags & NOT_SERIALIZED, default))
        return members

    def default(self, table: int, count: int, index: int, stored: str) -> object:
        """
        A member's default: a table of offsets into itself, where -1 is none and -2 is zero.
        """
        (offset,) = struct.unpack("<i", self.data(table + index * 4, 4))
        if offset < 0:
            return 0 if offset == -2 else None
        form = "<" + FORMATS.get(stored, "")
        values = struct.unpack(form, self.data(table + offset, struct.calcsize(form)))
        return "a value of its own" if not values else values[0] if len(values) == 1 else list(values)


def enum_of(member: str, enums: list[Enum]) -> str:
    """
    The enum of a member whose entry doesn't say it, by its name: `type` is of `Type`, `m_bodyFlags` of `Flags`. Empty when
    no name or more than one fits.
    """
    low = member.lower()
    exact = [enum.name for enum in enums if enum.name.lower() == low]
    near = [enum.name for enum in enums if low.endswith(enum.name.lower()) or enum.name.lower().endswith(low)]
    found = exact or near
    return found[0] if len(found) == 1 else ""


def latest(classes: list[Class]) -> dict[str, Class]:
    """
    The current description of each class: of several, the largest and newest.
    """
    return {item.name: item for item in classes}


def text(item: Class) -> str:
    """
    A class for reading: a line for each enum and member.
    """
    lines = [f"{item.name}{f' : {item.parent}' if item.parent else ''}  size {item.size:#x}, version {item.version}"]
    lines += [f"    enum {enum.name}: {', '.join(f'{name} = {value}' for name, value in enum.items)}" for enum in item.enums]
    for member in item.members:
        kind = f"{member.type}<{member.of}>" if member.of else member.type
        count = f"[{member.count}]" if member.count else ""
        default = f" = {member.default}" if member.default is not None else ""
        lines.append(f"  {member.offset:03X} {kind} {member.name}{count}{default}{'' if member.serialized else '  (not serialized)'}")
    return "\n".join(lines)
