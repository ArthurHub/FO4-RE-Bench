"""Reads the decrypted Fallout4VR.exe: what an address is, and which class a vtable belongs to."""

import bisect
import re
import struct
from dataclasses import dataclass
from pathlib import Path

from tools.LibxseSync.trees import ROOT, SourceError

EXE = ROOT / "inputs" / "exe" / "Fallout4VR-1.2.72.exe"
IMAGE_BASE = 0x140000000
# how far back a vtable slot may be from the vtable's start: the longest vtable of the game has a few hundred slots
MAX_SLOTS = 600


@dataclass
class Place:
    """
    What an address is. `kind` is function, hook-site (inside a function), vtable, vtable-slot or global. `function`
    is the start of the function it is in, `type` the class of the vtable and `slot` the slot in it.
    """

    kind: str
    function: int | None = None
    type: str = ""
    slot: int = 0


def demangle(name: str) -> str:
    """
    A class name from its RTTI form: `.?AVhknpWorld@@` is `hknpWorld`. A template keeps its mangled arguments.
    """
    text = re.sub(r"^\.\?A[VUTW]4?", "", name).removesuffix("@@")
    if "?$" in text:
        return text
    return "::".join(reversed([part for part in text.split("@") if part]))


class Image:
    """
    The exe's sections, its function table (.pdata) and its RTTI.
    """

    def __init__(self, path: Path = EXE):
        if not path.is_file():
            raise SourceError(f"{path} does not exist: run tools/setup_inputs.py")
        data = self.data = path.read_bytes()
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        count, optional = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
        self.sections = []
        for i in range(count):
            at = pe + 24 + optional + i * 40
            virtual_size, rva, raw_size, raw = struct.unpack_from("<IIII", data, at + 8)
            self.sections.append((data[at : at + 8].rstrip(b"\0").decode(), rva, virtual_size, raw, raw_size))
        table, size = struct.unpack_from("<II", data, pe + 24 + 112 + 3 * 8)
        entries = struct.iter_unpack("<III", data[self.file_offset(table) :][: size // 12 * 12])
        # a function the compiler split has an entry per piece; `roots` is the start of the whole function
        pieces = sorted((start, end, self.root(start, unwind)) for start, end, unwind in entries if start)
        self.starts, self.ends, self.roots = (list(column) for column in zip(*pieces))

    def section(self, rva: int) -> str:
        """
        The name of the section an address is in, empty outside all of them.
        """
        return next((name for name, start, size, _, _ in self.sections if start <= rva < start + size), "")

    def file_offset(self, rva: int) -> int | None:
        """
        Where an address is in the file, None when it isn't: outside the image, or zero-filled at load.
        """
        for _, start, _, raw, raw_size in self.sections:
            if start <= rva < start + raw_size:
                return raw + rva - start
        return None

    def root(self, start: int, unwind: int) -> int:
        """
        The start of the function a .pdata entry belongs to, through the chained unwind records of its pieces.
        """
        at = self.file_offset(unwind)
        while at is not None and self.data[at] >> 3 & 4:
            start, _, unwind = struct.unpack_from("<III", self.data, at + 4 + (self.data[at + 2] + 1 & ~1) * 2)
            at = self.file_offset(unwind)
        return start

    def pointer(self, rva: int) -> int | None:
        """
        The address a pointer in the file holds, as an RVA; None when it isn't a pointer into the image.
        """
        at = self.file_offset(rva)
        if at is None or at + 8 > len(self.data):
            return None
        value = struct.unpack_from("<Q", self.data, at)[0] - IMAGE_BASE
        return value if 0 < value and self.section(value) else None

    def function_at(self, rva: int) -> int | None:
        """
        The start of the function an address is in, None between functions. A frameless function has no .pdata entry:
        one is taken to start right after padding or a `ret`.
        """
        i = bisect.bisect_right(self.starts, rva) - 1
        if i >= 0 and rva < self.ends[i]:
            return self.roots[i]
        at = self.file_offset(rva)
        if at is not None and self.data[at - 1] in (0xCC, 0xC3) and self.data[at] != 0xCC:
            return rva
        return None

    def call_target(self, rva: int) -> int | None:
        """
        Where the 5-byte call or jump at an address goes, None when there is none or it goes to no function.
        """
        at = self.file_offset(rva)
        if at is None or self.section(rva) != ".text" or self.data[at] not in (0xE8, 0xE9):
            return None
        target = rva + 5 + struct.unpack_from("<i", self.data, at + 1)[0]
        return target if self.section(target) == ".text" and self.function_at(target) == target else None

    def vtable_type(self, rva: int) -> str:
        """
        The class whose vtable starts at an address, from the RTTI locator in front of it; empty when none does.
        """
        locator = self.pointer(rva - 8)
        at = self.file_offset(locator) if locator else None
        if at is None or at + 24 > len(self.data):
            return ""
        signature, _, _, descriptor, _, itself = struct.unpack_from("<IIIIII", self.data, at)
        name = self.file_offset(descriptor + 16) if signature == 1 and itself == locator else None
        if name is None:
            return ""
        return demangle(self.data[name : self.data.index(b"\0", name)].decode("latin1"))

    def place(self, rva: int) -> Place | None:
        """
        What an address is, None for one that can't be an address of the game's code or data.
        """
        section = self.section(rva)
        if section == ".text":
            function = self.function_at(rva)
            return Place("function" if function == rva else "hook-site", function)
        if section == ".rdata" and rva % 8 == 0:
            if found := self.vtable_type(rva):
                return Place("vtable", type=found)
            for slot in range(MAX_SLOTS):
                target = self.pointer(rva - slot * 8)
                if target is None or self.section(target) != ".text":
                    break
                if found := self.vtable_type(rva - slot * 8):
                    return Place("vtable-slot", type=found, slot=slot)
        return Place("global") if section in (".rdata", ".data") else None
