"""A made-up exe with a few bytes of code and data, laid out as the game's are, and no file behind it."""

import struct

from tools.Disasm.reader import Code
from tools.IDMatch.exes import Exe
from tools.IDMatch.functions import disassemble
from tools.ModREIndex.image import IMAGE_BASE, Image

TEXT, DATA = 0x1000, 0x2000


class MadeImage(Image):
    """
    An image of one .text and one .rdata section, whose .pdata names the given functions.
    """

    def __init__(self, text: bytes, data: bytes, framed: list[tuple[int, int]]):
        self.data = text.ljust(0x1000, b"\xcc") + data.ljust(0x1000, b"\0")
        self.sections = [(".text", TEXT, 0x1000, 0, 0x1000), (".rdata", DATA, 0x1000, 0x1000, 0x1000)]
        self.starts, self.ends, self.roots = [low for low, _ in framed], [high for _, high in framed], [low for low, _ in framed]


def call(at: int, target: int) -> bytes:
    """
    A `call rel32` at an address.
    """
    return b"\xe8" + struct.pack("<i", target - at - 5)


def load(at: int, target: int) -> bytes:
    """
    A `mov rax, [rip + x]` at an address.
    """
    return b"\x48\x8b\x05" + struct.pack("<i", target - at - 7)


# 0x1000: sets edx and calls 0x1020; loads the word at 0x2000. 0x1020: returns. 0x1030: jumps to 0x1020, and nothing but
# the vtable at 0x2010 leads to it
FIRST = b"\xba\x07\0\0\0" + call(0x1005, 0x1020) + load(0x100A, DATA) + b"\xc3"
JUMP = b"\x48\x83\xc1\x10\xe9" + struct.pack("<i", 0x1020 - 0x1039)
CODE = FIRST.ljust(0x20, b"\xcc") + b"\xc3".ljust(0x10, b"\xcc") + JUMP
WORDS = b"some text\0".ljust(0x10, b"\0") + struct.pack("<QQ", IMAGE_BASE + 0x1030, IMAGE_BASE + 0x1020)


def code(name: str = "og") -> Code:
    """
    The made-up exe: IDs 1 and 2 are its two known functions, 3 the text.
    """
    image = MadeImage(CODE, WORDS, [(0x1000, 0x1000 + len(FIRST))])
    functions = {start: disassemble(image, [(start, end)], leaf) for start, end, leaf in ((0x1000, 0x1000 + len(FIRST), False), (0x1020, 0x1021, True))}
    exe = Exe(name, image, {1: 0x1000, 2: 0x1020, 3: DATA}, functions)
    exe.labels = {DATA + 0x10: "vtable Thing+0x0"}
    exe.names = {DATA: "string some text"}
    return Code(exe)
