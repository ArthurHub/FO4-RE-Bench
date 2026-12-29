"""What a function does with its arguments, against their declared types: the width it reads each at, whether it uses one as
an address, and how far behind `this` and behind a reference it reaches.

It reads the code with VRLayoutCheck's Tracker, which knows which register or stack slot still holds an argument. What
`signature` already compares is left to it: how many arguments there are, float against whole registers, and a class
passed by value that the code uses as an address.
"""

import re
from collections import defaultdict
from dataclasses import dataclass, field

from tools.LibxseSync import cpp
from tools.ReturnCheck.declared import Shape, Types
from tools.ReturnCheck.judge import LOOK, WRONG, Finding
from tools.ReturnCheck.sources import DOUBLES, SINGLES
from tools.VRLayoutCheck import signature
from tools.VRLayoutCheck.flow import FLOATS, MEMORY, REGISTERS, Tracker

# an argument is followed into the functions it is handed to this deep
DEEP = 3
# a read this far past the declared end is another object: an array's later element, or a base class's derived one
FAR = 0x4000


@dataclass
class Uses:
    """
    What a function does with each argument, by its number. `values` has the widths it is read at as a number, each with one
    of the instructions, `reach` the ends of the accesses behind it with theirs, `scalars` the widths of float instructions.
    `writes` has the instructions that store something behind it, by where. `handed` is the functions it is given to unchanged, with its number there. `other` marks a use that says nothing about
    the width: a copy into memory or into a register that is written narrower.
    """

    values: dict[int, dict[int, str]] = field(default_factory=lambda: defaultdict(dict))
    reach: dict[int, dict[int, str]] = field(default_factory=lambda: defaultdict(dict))
    scalars: dict[int, dict[int, str]] = field(default_factory=lambda: defaultdict(dict))
    writes: dict[int, dict[int, str]] = field(default_factory=lambda: defaultdict(dict))
    handed: dict[int, set[tuple[int, int]]] = field(default_factory=lambda: defaultdict(set))
    other: set[int] = field(default_factory=set)


class Reader(Tracker):
    """
    The pass over one function that keeps what is done with the arguments.
    """

    def __init__(self, start: int):
        super().__init__(start)
        self.found = Uses()
        self.text = ""
        self.mnemonic = ""
        self.copies = False

    def step(self, index: int, address: int, length: int, mnemonic: str, operands: str) -> str:
        self.text, self.mnemonic = f"{address:#x} {mnemonic} {operands}", mnemonic
        first, _, rest = operands.partition(", ")
        # moving an argument to another register or to the stack says nothing of its width
        self.copies = mnemonic == "push" or mnemonic == "mov" and rest in REGISTERS and (first in REGISTERS or self.is_stack(first))
        for name in (first, rest):
            if name in FLOATS and name in self.fresh and (mnemonic in DOUBLES or mnemonic in SINGLES or mnemonic in ("comiss", "comisd", "ucomiss", "ucomisd")):
                if name == rest or mnemonic not in ("movss", "movsd", "cvtss2sd", "cvtsd2ss", "cvtsi2ss", "cvtsi2sd", "sqrtss", "sqrtsd"):
                    wide = mnemonic.endswith("sd") and mnemonic != "cvtss2sd" or mnemonic == "cvtsd2ss"
                    self.found.scalars[FLOATS[name]].setdefault(8 if wide else 4, self.text)
        return super().step(index, address, length, mnemonic, operands)

    def is_stack(self, operand: str) -> bool:
        """
        Whether a memory operand is on the function's stack.
        """
        memory = MEMORY.search(operand)
        base = re.match(r"\w+", memory.group(3)) if memory else None
        return bool(base) and self.registers.get(REGISTERS.get(base.group(), ("", 0))[0], ("",))[0] == "s"

    def read(self, text: str) -> None:
        for name in text.split(", "):
            if name in REGISTERS:
                wide, size = REGISTERS[name]
                value = self.registers.get(wide)
                if value and value[0] == "p" and value[2] == 0:
                    if self.copies:
                        self.found.other.add(value[1])
                    else:
                        self.found.values[value[1]].setdefault(size, self.text)
        super().read(text)

    def touch(self, at, width: int, kind: str, index: int) -> None:
        if at and at[0] == "p" and -0x2000 < at[2] < FAR and width:
            self.found.reach[at[1]].setdefault(at[2] + width, self.text)
            if kind == "w":
                self.found.writes[at[1]].setdefault(at[2], self.text)
        super().touch(at, width, kind, index)

    def branch(self, index: int, following: int, mnemonic: str, operands: str) -> str:
        direct = int(operands, 16) if operands.startswith("0x") else None
        away = mnemonic == "call" or direct is None or not any(low <= direct < high for low, high in self.pieces)
        if away:
            for register, number in (("rcx", 0), ("rdx", 1), ("r8", 2), ("r9", 3)):
                value = self.registers.get(register)
                if value and value[0] == "p" and value[2] == 0:
                    self.found.handed[value[1]].add((direct or 0, number))
        return super().branch(index, following, mnemonic, operands)


class Arguments:
    """
    The uses of the arguments of an exe's functions, worked out as they are asked for.
    """

    def __init__(self, code):
        self.code = code
        self.known: dict[int, Uses] = {}

    def uses(self, start: int) -> Uses:
        """
        What one function does with its arguments itself.
        """
        if start not in self.known:
            reader = Reader(start)
            if self.code.image.section(start) == ".text":
                reader.run(self.code.image, self.code.pieces(start))
            self.known[start] = reader.found
        return self.known[start]

    def reach(self, start: int, number: int, deep: int = 0, seen: frozenset = frozenset()) -> dict[int, str]:
        """
        The ends of every access behind an argument, in the function and in those it hands the argument to.
        """
        found = dict(self.uses(start).reach.get(number, {}))
        if deep < DEEP:
            for callee, there in self.uses(start).handed.get(number, ()):
                if callee and (callee, there) not in seen:
                    for end, text in self.reach(callee, there, deep + 1, seen | {(start, number)}).items():
                        found.setdefault(end, text)
        return found


def hidden_buffer(function: cpp.Function, result: Shape, returned: set[int]) -> bool | None:
    """
    Whether the result is written through a hidden argument behind `this`; None when neither the type nor the code tells.
    `returned` has the arguments whose address the function returns.
    """
    member = signature.is_member(function)
    if result.kind not in ("class", "unknown"):
        return False
    if result.kind == "class" and (member or result.width not in (0, 1, 2, 4, 8)) or int(member) in returned:
        return True
    # a small class goes there only when it isn't trivial
    return None


def judge_arguments(function: cpp.Function, start: int, arguments: Arguments, types: Types, buffer: bool | None) -> list[Finding]:
    """
    Compares each argument's declared type with what the function does with it. `buffer` says that the result is written
    through a hidden argument behind `this`; when it isn't known, neither are the numbers of the arguments after `this`.
    """
    uses, findings = arguments.uses(start), []
    member = signature.is_member(function)
    if member:
        owner = types.layouts.get(function.owner)
        # a class of one byte is one without a layout
        if owner and owner.size > 1 and (found := judge_reach(owner.size, arguments.reach(start, 0), "this")):
            findings.append(found)
    if buffer is None:
        return findings
    for i, param in enumerate(function.params):
        number = i + member + buffer
        if number > 3:
            break
        shape = types.parameter(param, function.owner)
        findings += judge_argument(param, shape, number, uses)
        # a class too large for a register goes as the address of a copy, and what is written there is lost
        copied = shape.kind == "class" and shape.width not in (1, 2, 4, 8)
        if (copied or re.match(r"const\b[^*]*&", " ".join(param.split()))) and (written := uses.writes.get(number)):
            text = " ".join(param.split("=")[0].split())
            findings.append(Finding(LOOK, "writes", f"writes to `{text}`" + (", which is a copy: the caller never sees it" if copied else ""), tuple(written.values())[:3], text))
        # a pointer may be to an array, a reference isn't
        if "&" in param and types.is_plain(shape.target) and (found := judge_reach(types.layouts[shape.target].size, arguments.reach(start, number), " ".join(param.split()))):
            findings.append(found)
    return findings


def judge_reach(size: int, reach: dict[int, str], what: str) -> Finding | None:
    """
    An access past the end of the class that `what` points at.
    """
    beyond = sorted(end for end in reach if end > size)
    if not beyond:
        return None
    return Finding(WRONG, "reach", f"`{what}` is {size:#x} bytes, and the code uses it up to {beyond[-1]:#x}", tuple(reach[end] for end in beyond[:4]), f"{what} {size:#x}")


def judge_argument(param: str, shape: Shape, number: int, uses: Uses) -> list[Finding]:
    """
    One argument against its declared type.
    """
    text = " ".join(param.split("=")[0].split())
    values, reach, handed = uses.values.get(number, {}), uses.reach.get(number, {}), uses.handed.get(number)
    if shape.kind == "float":
        widths = set(uses.scalars.get(number, {}))
        if widths and shape.width not in widths:
            return [Finding(WRONG, "float", f"reads `{text}` as {widths.pop()} bytes of float", tuple(uses.scalars[number].values()), text)]
        return []
    if shape.kind == "pointer":
        if values and max(values) < 8 and not reach and not handed and number not in uses.other:
            return [Finding(WRONG, "pointer", f"reads only {max(values)} bytes of the pointer `{text}`", tuple(values.values())[:3], text)]
        return []
    if shape.kind not in ("bool", "number", "enum") or not shape.width:
        return []
    if reach and shape.width < 8:
        return [Finding(WRONG, "address", f"uses `{text}` as an address", tuple(reach.values())[:3], text)]
    if shape.width < 8 and 8 in values and not re.search(r"\bmovsxd\b", values[8]):
        return [Finding(WRONG, "wide", f"reads 8 bytes of `{text}`, which has {shape.width}", (values[8],), text)]
    if shape.width < 4 and 4 in values:
        # a caller may leave anything in the bytes above the type's
        return [Finding(WRONG, "wide", f"reads 4 bytes of `{text}`, which has {shape.width}", (values[4],), text)]
    return []
