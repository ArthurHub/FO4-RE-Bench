"""An exe's code for reading: a function's instructions, what each one points at, and the names of those places."""

import csv
import functools
import re
import struct
from collections.abc import Iterator
from dataclasses import dataclass

from tools.IDMatch.exes import EXES, Exe
from tools.IDMatch.functions import disassembler
from tools.LibxseSync import pdb
from tools.LibxseSync.trees import SourceError, source_path
from tools.ModREIndex.image import IMAGE_BASE

# from a target that no function is known at, this many bytes are read at most
UNKNOWN = 0x4000
RIP = re.compile(r"\[rip ([+-]) (0x[0-9a-f]+|\d+)\]")
PLACEHOLDER = re.compile(r"(?:DAT|FUN|PTR|LAB|SUB|thunk_FUN)_")
# the libraries of 1.10.984 and later number everything they don't share with 1.10.163's from here on
FIRST_NG_ID = 2000000


@dataclass(slots=True)
class Instruction:
    """
    One instruction. `branch` is where it calls or jumps to, `data` the address its rip-relative operand names.
    """

    address: int
    size: int
    mnemonic: str
    operands: str
    branch: int | None = None
    data: int | None = None

    def text(self) -> str:
        """
        The instruction as capstone writes it.
        """
        return f"{self.mnemonic} {self.operands}".rstrip()


@functools.cache
def database() -> dict[int, str]:
    """
    The address-library database's names by ID: 1.10.163's IDs, which VR's library shares.
    """
    with (source_path("address_library_db") / "fo4_database.csv").open(encoding="utf-8", errors="replace") as file:
        rows = [row for row in csv.reader(file) if len(row) >= 5 and row[0].isdigit()]
    return {int(row[0]): name for row in rows if (name := row[4].strip()) and not PLACEHOLDER.match(name)}


@functools.cache
def public_names() -> dict[int, str]:
    """
    Bethesda's own names by 1.10.984 / 1.11.x ID, from the public symbols of the 1.11.221 PDB.
    """
    return pdb.names_by_id()


@functools.cache
def hint_names() -> dict[int, str]:
    """
    The names of the 1.11.240 hint list by address. Nothing but the `hint` command reads them.
    """
    return pdb.hints_by_address()


class Code:
    """
    One exe with what reading its code needs.
    """

    def __init__(self, exe: Exe):
        self.exe, self.image = exe, exe.image

    @functools.cached_property
    def parts(self) -> dict[int, list[tuple[int, int]]]:
        """
        The parts of every function with a .pdata entry, by the function's start.
        """
        found: dict[int, list[tuple[int, int]]] = {}
        for low, high, root in zip(self.image.starts, self.image.ends, self.image.roots):
            found.setdefault(root, []).append((low, high))
        return found

    def resolve(self, target: str) -> int:
        """
        The address a target names: an Address Library ID, or an address as 0x..., with or without the image base.
        """
        try:
            rva = int(target, 16) if target.lower().startswith("0x") else self.exe.at(int(target))
        except ValueError:
            raise SourceError(f"{target} is neither an Address Library ID nor an address as 0x...") from None
        if rva is None:
            raise SourceError(f"{EXES[self.exe.name]} has no ID {target}")
        rva -= IMAGE_BASE if rva >= IMAGE_BASE else 0
        if not self.image.section(rva):
            raise SourceError(f"{target} is outside {EXES[self.exe.name]}")
        return rva

    def owner(self, rva: int) -> int | None:
        """
        The start of the function an address is in, None between functions.
        """
        if rva in self.exe.functions:
            return rva
        inside = self.image.function_at(rva)
        if inside not in (None, rva):
            return inside
        # a frameless function has no .pdata entry, so function_at doesn't know where one ends
        before = self.exe.order[self.exe.index(rva)] if self.exe.order and self.exe.order[0] <= rva else None
        return before if before is not None and rva < before + self.exe.functions[before].size else inside

    def raw_references(self, low: int, high: int, branches: bool) -> Iterator[Instruction]:
        """
        The instructions anywhere in the code that call or jump to a range, or name an address of it, found by their
        bytes. This reaches the frameless functions that only a vtable points to, which no function list has.
        """
        _, start, _, raw, size = next(section for section in self.image.sections if section[0] == ".text")
        # the displacement counts from the end of the instruction, behind an immediate operand of up to 4 bytes
        behind = (0,) if branches else (0, 1, 2, 4)
        lead = rb"[\xe8\xe9]|\x0f[\x80-\x8f]" if branches else rb"[\x05\x0d\x15\x1d\x25\x2d\x35\x3d]"
        tops = {(target - start - at) >> 24 & 0xFF for target in (low, high) for at in (*range(0, size, 1 << 23), size)}
        top = b"[" + b"".join(b"\\x%02x" % value for value in sorted(tops)) + b"]"
        for match in re.finditer(b"(?s:(?:" + lead + b")(?=.{3}" + top + b"))", memoryview(self.image.data)[raw : raw + size]):
            after = start + match.end() + 4
            target = after + int.from_bytes(self.image.data[raw + match.end() : raw + match.end() + 4], "little", signed=True)
            if any(low <= target + more < high for more in behind) and (found := self.ending_with(after, low, high)):
                yield found

    def ending_with(self, after: int, low: int, high: int) -> Instruction | None:
        """
        The instruction whose displacement ends at an address and reaches the range; None for bytes that only look so.
        """
        for before in range(5, 13):
            found = next(self.between(after - before, after + 4), None)
            reached = found.branch if found and found.branch is not None else found.data if found else None
            if reached is not None and low <= reached < high and found.address + found.size >= after:
                return found
        return None

    def pieces(self, start: int) -> list[tuple[int, int]]:
        """
        The parts of a function by their bounds, the one at its start first: the compiler puts cold code elsewhere.
        From an address inside a function, the rest of the part it is in.
        """
        if some := self.parts.get(start):
            return sorted(some, key=lambda piece: (piece[0] != start, piece[0]))
        if start in self.exe.functions:
            return [(start, start + self.exe.functions[start].size)]
        if (owner := self.owner(start)) not in (None, start):
            return [(start, high) for low, high in self.pieces(owner) if low <= start < high]
        end = next(rva + size for _, rva, size, _, _ in self.image.sections if rva <= start < rva + size)
        return [(start, min(start + UNKNOWN, end))]

    def between(self, low: int, high: int) -> Iterator[Instruction]:
        """
        The instructions of a range. Bytes that are no instruction end it.
        """
        at = self.image.file_offset(low)
        if at is None:
            raise SourceError(f"{low:#x} isn't in the file of {EXES[self.exe.name]}: it is zero until the game runs")
        for address, size, mnemonic, operands in disassembler().disasm_lite(self.image.data[at : at + high - low], low):
            found = Instruction(address, size, mnemonic, operands)
            if operands.startswith("0x") and (mnemonic[0] == "j" or mnemonic.endswith(("call", "jmp"))):
                found.branch = int(operands, 16)
            elif match := RIP.search(operands):
                found.data = address + size + int(match[2], 0) * (1 if match[1] == "+" else -1)
            yield found

    def function(self, start: int) -> Iterator[Instruction]:
        """
        A function's instructions, part by part. Where no function is known, up to the first padding.
        """
        known = self.owner(start) in self.exe.functions
        for low, high in self.pieces(start):
            for found in self.between(low, high):
                if found.mnemonic == "int3" and not known:
                    return
                yield found

    def bytes_at(self, rva: int, count: int) -> bytes:
        """
        Bytes of the file at an address, fewer or none where the file has none.
        """
        at = self.image.file_offset(rva)
        return self.image.data[at : at + count] if at is not None else b""

    def name_of_id(self, number: int) -> str:
        """
        What the database or the PDB calls an ID of this exe's library, empty when neither has it.
        """
        flat_only = self.exe.name in ("ng", "ae") and number >= FIRST_NG_ID
        return (public_names() if flat_only else database()).get(number, "")

    def own_name(self, rva: int) -> str:
        """
        An address's name: the exe's own (a vtable, a string, a setting), else the database's or the PDB's.
        """
        number = self.exe.by_address.get(rva)
        return self.exe.labels.get(rva) or self.exe.names.get(rva) or (self.name_of_id(number) if number else "")

    def name(self, rva: int, most: int = 110) -> str:
        """
        An address's ID and name, each when there is one.
        """
        number = self.exe.by_address.get(rva)
        own = self.own_name(rva).replace("\n", "\\n")
        return " ".join(part for part in (str(number or ""), own[:most]) if part)

    def constant(self, found: Instruction) -> str:
        """
        The value of the floating point constant an instruction reads, empty when it reads none.
        """
        if found.data is None or "xmm" not in found.operands or self.image.section(found.data) != ".rdata":
            return ""
        wide = re.search(r"(\w+) ptr \[rip", found.operands)
        kinds = {"dword": "<f", "qword": "<d", "xmmword": "<4f"}
        if not wide or wide[1] not in kinds or not (at := self.image.file_offset(found.data)):
            return ""
        return ", ".join(f"{value:.6g}" for value in struct.unpack_from(kinds[wide[1]], self.image.data, at))

    def remark(self, found: Instruction, inside: list[tuple[int, int]] | None = None) -> str:
        """
        What to say behind an instruction: where its call goes or what its data is. A jump within the given parts
        says nothing.
        """
        if found.branch is not None:
            if any(low <= found.branch < high for low, high in inside or []) and found.mnemonic != "call":
                return ""
            return self.name(found.branch) or "no ID"
        if found.data is None:
            return ""
        value = self.constant(found)
        return " ".join(part for part in (f"{found.data:#x}", self.name(found.data), f"= {value}" if value else "") if part)
