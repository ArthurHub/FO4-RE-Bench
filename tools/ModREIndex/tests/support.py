"""A made-up exe, so the scanner's tests need no game file."""

from tools.ModREIndex import scan
from tools.ModREIndex.image import Place

FUNCTION = 0x1DF7120
CALL = 0xD84BD0
DATA = 0x5B043F0


class FakeImage:
    """
    An image with one function, one call site to it, and data from 0x2C4C000 on. Its file offsets are its RVAs.
    """

    data = bytes(CALL) + bytes([0xE8, 0x4B, 0x25, 0x07, 0x01]) + bytes(32)

    def section(self, rva: int) -> str:
        return ".text" if 0x1000 <= rva < 0x2C40000 else ".data" if 0x2C4C000 <= rva < 0x6900000 else ""

    def function_at(self, rva: int) -> int | None:
        return FUNCTION if FUNCTION <= rva < FUNCTION + 0x100 else 0xD83AC0

    def call_target(self, rva: int) -> int | None:
        return FUNCTION if rva == CALL else None

    def file_offset(self, rva: int) -> int | None:
        return rva if rva < len(self.data) else None

    def place(self, rva: int) -> Place:
        return Place("function" if rva == FUNCTION else "hook-site", self.function_at(rva))


def evidence(known: set[int] = frozenset()) -> scan.Evidence:
    """
    The made-up exe with the given Address Library addresses.
    """
    return scan.Evidence(FakeImage(), known)


def found(text: str, known: set[int] = frozenset(), **options: bool) -> list[tuple[int, str, str]]:
    """
    What the scanner finds in a source text: address, form and name.
    """
    return [(item.rva, item.form, item.name) for item in scan.scan_source(evidence(known), "a.cpp", text, **options)]


def found_in_doc(text: str, mixed: bool = False) -> list[tuple[int, str]]:
    """
    What the scanner finds in a doc: address and name.
    """
    return [(item.rva, item.name) for item in scan.scan_doc(evidence(), "a.md", text, mixed)]
