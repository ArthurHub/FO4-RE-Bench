"""Every function of one exe, disassembled: its instructions' mnemonics, what it calls and what data it reads.

Disassembling an exe takes a minute, so the result is kept in cache/ and made again when the exe or this file's
VERSION changes. Only making it needs capstone.
"""

import bisect
import functools
import hashlib
import os
import pickle
import struct
from array import array
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path

from tools.LibxseSync.trees import SourceError
from tools.ModREIndex.image import IMAGE_BASE, Image

HERE = Path(__file__).resolve().parent
CACHE = HERE / "cache"
# raise it when what is kept for a function changes
VERSION = 1
# a frameless function has no .pdata entry that says where it ends; this many bytes are more than any has
LEAF_LIMIT = 0x400
# past the end of every exe
LIMIT = 0x10000000


@dataclass(slots=True)
class Function:
    """
    One function. `code` has one character per instruction, the same one for the same mnemonic in every exe. `calls`
    and `reads` are (instruction, address) pairs, flat: the functions it calls or jumps to, and the data its
    rip-relative operands name. `shape` is a hash of the instructions without those addresses.
    """

    start: int
    size: int
    code: str
    calls: array = field(repr=False)
    reads: array = field(repr=False)
    shape: int = 0

    def callees(self) -> list[int]:
        """
        The functions it calls, in order.
        """
        return list(self.calls[1::2])


@functools.cache
def token(mnemonic: str) -> str:
    """
    A mnemonic as one character that is the same in every process: a hash of it, past the surrogates.
    """
    return chr(0x10000 + int.from_bytes(hashlib.blake2b(mnemonic.encode(), digest_size=4).digest()) % 0xF0000)


@functools.cache
def disassembler():
    """
    Capstone for x64 without instruction details, which its fast interface doesn't give.
    """
    import capstone

    return capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)


@functools.cache
def opened(path: str) -> Image:
    """
    An exe, read once per process.
    """
    return Image(Path(path))


def disassemble(image: Image, pieces: list[tuple[int, int]], leaf: bool) -> Function:
    """
    Disassembles a function from its pieces, the first at its start. A leaf function ends at the first return or
    jump that padding follows.
    """
    start, code, calls, reads, shape, size = pieces[0][0], [], array("I"), array("I"), [], 0
    for low, high in pieces:
        at = image.file_offset(low)
        data = image.data[at : at + high - low]
        size += high - low
        for address, length, mnemonic, operands in disassembler().disasm_lite(data, low):
            index = len(code)
            code.append(token(mnemonic))
            if mnemonic[0] == "j" or mnemonic == "call":
                if operands.startswith("0x"):
                    target = int(operands, 16)
                    operands = ""
                    # data between the code, such as a jump table, disassembles to jumps out of the image
                    if 0 < target < LIMIT and not any(a <= target < b for a, b in pieces):
                        calls.extend((index, target))
            if "[rip " in operands:
                sign, _, number = operands.partition("[rip ")[2].partition("]")[0].partition(" ")
                target = address + length + int(number, 16) * (-1 if sign == "-" else 1)
                if 0 < target < LIMIT:
                    reads.extend((index, target))
                operands = operands.partition("[rip ")[0]
            shape.append(f"{mnemonic} {operands}")
            if leaf and mnemonic in ("ret", "jmp") and data[address + length - low : address + length - low + 1] in (b"\xcc", b""):
                size = address + length - low
                break
    digest = hashlib.blake2b("\n".join(shape).encode(), digest_size=8).digest()
    return Function(start, size, "".join(code), calls, reads, int.from_bytes(digest))


def run(path: str, jobs: list[tuple[list[tuple[int, int]], bool]]) -> list[Function]:
    """
    A worker's share of the functions.
    """
    return [disassemble(opened(path), pieces, leaf) for pieces, leaf in jobs]


def in_parallel(path: Path, jobs: list) -> list[Function]:
    """
    Disassembles many functions over half the machine's cores.
    """
    if len(jobs) < 2000:
        return run(str(path), jobs)
    shares = [jobs[i : i + 2000] for i in range(0, len(jobs), 2000)]
    with ProcessPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        return [function for share in pool.map(run, [str(path)] * len(shares), shares) for function in share]


def read_functions(path: Path, image: Image, more: set[int]) -> dict[int, Function]:
    """
    Every function of an exe by its start: the .pdata ones, and the frameless ones that something calls or that
    `more` names, such as the addresses the Address Library has IDs for.
    """
    key = (VERSION, path.stat().st_size, hashlib.blake2b(image.data[:0x1000] + struct.pack("<I", len(more))).hexdigest())
    kept = CACHE / f"{path.stem}.pickle"
    if kept.is_file():
        with kept.open("rb") as file:
            if pickle.load(file) == key:
                return pickle.load(file)
    try:
        import capstone  # noqa: F401
    except ImportError as error:
        raise SourceError("capstone is missing: run with `py -3.13`, or `pip install capstone`") from error
    pieces: dict[int, list[tuple[int, int]]] = {}
    for low, high, root in zip(image.starts, image.ends, image.roots):
        pieces.setdefault(root, []).append((low, high))
    found = {f.start: f for f in in_parallel(path, [(sorted(p, key=lambda piece: piece[0] != root), False) for root, p in pieces.items()])}
    asked = {target for f in found.values() for target in f.calls[1::2]} | more
    starts = sorted(found)
    while leaves := sorted(a for a in asked - found.keys() if image.section(a) == ".text" and image.function_at(a) == a):
        jobs = []
        for i, start in enumerate(leaves):
            after = bisect.bisect_right(starts, start)
            nexts = leaves[i + 1 : i + 2] + starts[after : after + 1]
            jobs.append(([(start, min([start + LEAF_LIMIT, *nexts]))], True))
        new = in_parallel(path, jobs)
        found.update((f.start, f) for f in new)
        asked = {target for f in new for target in f.calls[1::2]}
    CACHE.mkdir(exist_ok=True)
    with kept.open("wb") as file:
        pickle.dump(key, file)
        pickle.dump(found, file, protocol=5)
    return found
