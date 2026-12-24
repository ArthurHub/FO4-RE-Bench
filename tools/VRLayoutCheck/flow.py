"""Follows a function's arguments through its code: what it reads and writes behind each, and what it passes on.

One pass over the instructions in address order, with the registers' and the stack's known contents. At a jump's target
only what both ways agree on is kept. Loops are followed once, which is enough to see the offsets they use.
"""

import bisect
import functools
import hashlib
import os
import pickle
import re
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path

from tools.IDMatch.exes import EXES, Exe
from tools.IDMatch.functions import CACHE, disassembler
from tools.LibxseSync.trees import ROOT, SourceError
from tools.ModREIndex.image import Image

# raise it when what is kept for a function changes
VERSION = 3
LIMIT = 0x10000000

# a value: where it points ("p" argument, "r" a call's result, "s" the stack at entry), which one, and the offset; or
# ("v", 0, address) for an address in the image, ("i", 0, number) for a constant
Value = tuple[str, int, int]

WIDE = ["rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp", "rsp", *(f"r{n}" for n in range(8, 16))]
REGISTERS: dict[str, tuple[str, int]] = {}
for _wide in WIDE[:8]:
    _core = _wide[1:]
    _low = {"ax": "al", "bx": "bl", "cx": "cl", "dx": "dl"}.get(_core, _core + "l")
    REGISTERS.update({_wide: (_wide, 8), "e" + _core: (_wide, 4), _core: (_wide, 2), _low: (_wide, 1)})
for _wide in WIDE[8:]:
    REGISTERS.update({_wide: (_wide, 8), _wide + "d": (_wide, 4), _wide + "w": (_wide, 2), _wide + "b": (_wide, 1)})
REGISTERS.update({"ah": ("rax", 1), "bh": ("rbx", 1), "ch": ("rcx", 1), "dh": ("rdx", 1)})
ARGUMENTS = {"rcx": 0, "rdx": 1, "r8": 2, "r9": 3}
FLOATS = {f"xmm{n}": n for n in range(4)}
CLOBBERED = ("rax", "rcx", "rdx", "r8", "r9", "r10", "r11")

SIZES = {"byte": 1, "word": 2, "dword": 4, "qword": 8, "xmmword": 16, "ymmword": 32}
MEMORY = re.compile(r"(?:(\w+) ptr )?(?:(\w\w):)?\[([^\]]*)\]")
TERMS = re.compile(r"([+-]?)\s*(\w+)(?:\*(\d))?")
# instructions that only read their first operand
READ_ONLY = frozenset(("cmp", "test", "push", "comiss", "ucomiss", "comisd", "ucomisd", "bt", "jmp", "call", "ptest", "prefetchnta", "prefetcht0"))
WRITES_PAIR = frozenset(("mul", "div", "idiv", "cdq", "cqo", "cpuid", "rdtsc"))
# instructions that write their first operand without reading it. A scalar conversion or root keeps the upper lanes, which
# no float argument has anything in
STORES = frozenset(("mov", "movups", "movaps", "movss", "movsd", "movdqu", "movdqa", "movq", "movd", "movupd", "movapd", "movntdq", "movntps"))
LOADS = STORES | frozenset(("lea", "movzx", "movsx", "movsxd", "movmskps", "movmskpd", "pmovmskb", "pshufd", "pshuflw", "pshufhw", "bsf", "bsr", "popcnt", "tzcnt", "lzcnt"))
CONVERSION = re.compile(r"^(?:cvt|sqrt|rcp|rsqrt|set)")
# an instruction on one register twice that leaves a constant in it, whatever it held
CLEARS = frozenset(("xor", "sub", "xorps", "xorpd", "pxor", "pcmpeqd"))
ALL_ONES = re.compile(r"^0xf+$")


@dataclass(slots=True)
class Flow:
    """
    What one function does with its arguments. `accesses` is (argument, offset, width, "r" or "w", instruction).
    `calls` is (callee, instruction, {register: value}) with the arguments that are known. `tables` is a vtable stored
    in an object: (value of the object, vtable address, instruction). `made` is the accesses to what a call returned,
    for the objects a vtable is stored in: {instruction of the call: accesses}. `uses` is each argument register with
    the width it is first read at, `hands` the ones that still hold theirs at a call, so the callee may read them;
    `stack` the offsets of stack arguments read; `returns` what the result register last held. `results` is everything
    the returns leave in rax and in xmm0: the register's name, "call" for what a call left there, "none" when nothing was
    put there; `gives` the arguments rax points at, `passes` the calls (by instruction, as in `calls`) whose result it
    hands back, a jump to another function among them.
    """

    start: int
    accesses: list[tuple[int, int, int, str, int]] = field(default_factory=list)
    calls: list[tuple[int, int, dict[str, Value]]] = field(default_factory=list)
    tables: list[tuple[Value, int, int]] = field(default_factory=list)
    made: dict[int, list[tuple[int, int, str, int]]] = field(default_factory=dict)
    uses: dict[str, int] = field(default_factory=dict)
    hands: set[str] = field(default_factory=set)
    stack: list[int] = field(default_factory=list)
    returns: str = ""
    tail: bool = False
    results: set[tuple[str, str]] = field(default_factory=set)
    gives: set[int] = field(default_factory=set)
    passes: set[int] = field(default_factory=set)


class Tracker:
    """
    The pass over one function.
    """

    def __init__(self, start: int):
        self.flow = Flow(start)
        self.registers: dict[str, Value] = {**{name: ("p", n, 0) for name, n in ARGUMENTS.items()}, "rsp": ("s", 0, 0)}
        self.memory: dict[int, Value] = {}
        self.fresh = set(ARGUMENTS) | set(FLOATS)
        self.saved: dict[int, tuple[dict, dict, set, set]] = {}
        self.left = {("rax", "none"), ("xmm0", "none")}
        self.results: dict[int, list[tuple[int, int, str, int]]] = {}
        self.result = ""
        self.kept = None
        self.pieces: list[tuple[int, int]] = []

    def run(self, image: Image, pieces: list[tuple[int, int]]) -> None:
        """
        Steps through the function's pieces. A function whose unwind data is split (a register saved further in) has a
        piece that goes on where the one before it ended: the code runs into it. A piece elsewhere is only reached by a
        jump.
        """
        self.pieces = pieces
        index, live, ended = 0, True, pieces[0][0]
        for low, high in pieces:
            at = image.file_offset(low)
            live = live and low == ended
            ended = high
            for address, length, mnemonic, operands in disassembler().disasm_lite(image.data[at : at + high - low], low):
                if address in self.saved or not live:
                    live = self.join(address, live)
                if live and self.step(index, address, length, mnemonic, operands) == "end":
                    live = False
                index += 1

    def join(self, address: int, live: bool) -> bool:
        """
        Merges in the state of the jumps to an address. Returns whether the address is reached at all, as far as
        the pass knows.
        """
        state = self.saved.pop(address, None)
        if state is None:
            return live
        if not live:
            self.registers, self.memory, self.fresh, self.left = dict(state[0]), dict(state[1]), set(state[2]), set(state[3])
            return True
        self.registers = {name: value for name, value in self.registers.items() if state[0].get(name) == value}
        self.memory = {name: value for name, value in self.memory.items() if state[1].get(name) == value}
        self.fresh &= state[2]
        self.left |= state[3]
        return True

    def jump(self, target: int) -> None:
        """
        Keeps the state for a jump's target, or what it has in common with an earlier jump there.
        """
        if target in self.saved:
            registers, memory, fresh, left = self.saved[target]
            self.saved[target] = (
                {name: value for name, value in registers.items() if self.registers.get(name) == value},
                {name: value for name, value in memory.items() if self.memory.get(name) == value},
                fresh & self.fresh,
                left | self.left,
            )
        else:
            self.saved[target] = (dict(self.registers), dict(self.memory), set(self.fresh), set(self.left))

    def use(self, name: str, width: int) -> None:
        """
        Notes that an argument register is read while it still holds the argument.
        """
        if name in self.fresh and name not in self.flow.uses:
            self.flow.uses[name] = width

    def point(self, text: str, following: int) -> Value | None:
        """
        What a memory operand's address is, None when a register in it is unknown. An index is taken as zero.
        """
        base, offset, indexed = None, 0, False
        for sign, name, scale in TERMS.findall(text):
            if name in REGISTERS:
                wide = REGISTERS[name][0]
                self.use(wide, 8)
                if base is None and not scale:
                    base = self.registers.get(wide)
                    if base is None:
                        return None
                else:
                    indexed = True
            elif name == "rip":
                base = ("v", 0, following)
            elif name not in ("riz", "eiz"):
                # those two are how capstone writes that there is no index
                offset += int(name, 0) * (-1 if sign == "-" else 1)
        if base is None or base[0] == "i":
            return None
        return (base[0], base[1] + (1000 if indexed and base[0] == "s" else 0), base[2] + offset)

    def touch(self, at: Value | None, width: int, kind: str, index: int) -> None:
        """
        Records an access through a known pointer.
        """
        if at is None:
            return
        if at[0] == "p" and -0x2000 < at[2] < 0x100000:
            self.flow.accesses.append((at[1], at[2], width, kind, index))
        elif at[0] == "r" and 0 <= at[2] < 0x100000:
            self.results.setdefault(at[1], []).append((at[2], width, kind, index))
        elif at[0] == "s" and kind == "r" and at[1] == 0 and at[2] >= 0x28 and at[2] not in self.memory and at[2] not in self.flow.stack:
            self.flow.stack.append(at[2])

    def set(self, name: str, value: Value | None) -> None:
        self.fresh.discard(name)
        if value is None:
            self.registers.pop(name, None)
        else:
            self.registers[name] = value

    def step(self, index: int, address: int, length: int, mnemonic: str, operands: str) -> str:
        """
        One instruction. Returns "end" when the code after it isn't reached from here.
        """
        following = address + length
        if mnemonic == "movabs":
            mnemonic = "mov"
        elif (plain := mnemonic.rpartition(" ")[2]) in ("ret", "jmp", "call"):
            # `repz ret` is a return, not a block copy
            mnemonic = plain
        if mnemonic[0] == "j" or mnemonic == "call":
            return self.branch(index, following, mnemonic, operands)
        if mnemonic == "ret":
            self.finish()
            return "end"
        if mnemonic in ("int3", "ud2"):
            return "end"
        if mnemonic == "nop":
            # its operand is only there for the length
            return ""
        memory = MEMORY.search(operands)
        at = self.point(memory.group(3), following) if memory else None
        if memory and memory.group(2) in ("gs", "fs"):
            at = None
        width = SIZES.get(memory.group(1) or "", 0) if memory else 0
        first, _, rest = operands.partition(", ")
        to_memory = bool(memory) and memory.start() < len(first)
        target = REGISTERS.get(first)
        if mnemonic.startswith("rep"):
            self.repeat(mnemonic, index)
            return ""
        if mnemonic in WRITES_PAIR or mnemonic == "imul" and not rest:
            self.read(operands)
            self.set("rax", None)
            self.set("rdx", None)
            self.leave("rax", "rax")
            return ""
        if mnemonic == "push":
            self.read(operands)
            self.shift(-8)
            self.store(self.registers.get("rsp"), self.registers.get(REGISTERS.get(operands, ("", 0))[0]), 8)
            return ""
        if mnemonic == "pop":
            top = self.registers.get("rsp")
            if target:
                self.set(target[0], self.memory.get(top[2]) if top and top[0] == "s" else None)
            self.shift(8)
            return ""
        if mnemonic in READ_ONLY:
            self.read(operands)
            if memory:
                self.touch(at, width, "r", index)
            return ""
        source = self.source(mnemonic, rest, at, width, memory)
        if to_memory:
            self.read(rest)
            if mnemonic not in STORES and not mnemonic.startswith("set"):
                self.touch(at, width, "r", index)
            self.touch(at, width, "w", index)
            if mnemonic == "mov" and width == 8:
                if source and source[0] == "v" and at and at[0] in "pr":
                    self.flow.tables.append((at, source[2], index))
                self.store(at, source, width)
            else:
                self.store(at, None, width)
            return ""
        if memory and mnemonic != "lea":
            self.touch(at, width, "r", index)
        if mnemonic in CLEARS and first == rest:
            # a register cleared, not read
            if target:
                self.set(target[0], ("i", 0, 0))
                if target[0] == "rax":
                    self.leave("rax", "rax")
            else:
                self.written(first)
            return ""
        self.read(rest)
        filled = mnemonic == "or" and target and int(rest, 16) == (1 << target[1] * 8) - 1 if ALL_ONES.match(rest) else False
        if not (mnemonic in LOADS or CONVERSION.match(mnemonic) or filled or mnemonic == "imul" and "," in rest):
            self.read(first)
        if target:
            self.assign(mnemonic, target, source, rest)
        else:
            self.written(first)
        return ""

    def written(self, name: str) -> None:
        """
        A float register is overwritten.
        """
        self.fresh.discard(name)
        if name == "xmm0":
            self.leave("xmm0", "xmm0")

    def leave(self, register: str, kind: str) -> None:
        """
        Something is put in a result register: rax or xmm0.
        """
        self.result = kind
        self.left = {item for item in self.left if item[0] != register} | {(register, kind)}

    def read(self, text: str) -> None:
        """
        Notes the argument registers among an operand list's plain registers.
        """
        for name in text.split(", "):
            if name in REGISTERS:
                self.use(*REGISTERS[name])
            elif name in FLOATS:
                self.use(name, 4)

    def source(self, mnemonic: str, rest: str, at: Value | None, width: int, memory: re.Match | None) -> Value | None:
        """
        What an instruction's second operand is, for the instructions that only move it.
        """
        if mnemonic == "lea":
            return at
        if mnemonic != "mov":
            return None
        if rest in REGISTERS:
            wide, size = REGISTERS[rest]
            return self.registers.get(wide) if size == 8 else None
        if re.fullmatch(r"-?(?:0x[0-9a-f]+|\d+)", rest):
            return ("i", 0, int(rest, 0))
        if memory and width == 8 and at and at[0] == "s" and at[1] == 0:
            return self.memory.get(at[2])
        return None

    def assign(self, mnemonic: str, target: tuple[str, int], source: Value | None, rest: str) -> None:
        """
        An integer register gets a value.
        """
        wide, size = target
        if mnemonic in ("add", "sub") and size == 8 and (held := self.registers.get(wide)):
            amount = self.registers.get(REGISTERS.get(rest, ("", 0))[0]) if rest in REGISTERS else None
            number = int(rest, 0) if re.fullmatch(r"-?(?:0x[0-9a-f]+|\d+)", rest) else amount[2] if amount and amount[0] == "i" else None
            if number is None and wide == "rsp" and self.kept is not None:
                number = self.kept
            if number is not None:
                self.set(wide, (held[0], held[1], held[2] + (number if mnemonic == "add" else -number)))
                return
        if mnemonic == "and" and wide == "rsp":
            return
        if size < 4:
            # the rest of the register stays, but what it holds is no pointer any more
            source = None
        self.set(wide, source)
        if wide == "rax":
            self.leave("rax", {8: "rax", 4: "eax", 2: "ax", 1: "al"}[size])

    def store(self, at: Value | None, value: Value | None, width: int) -> None:
        """
        Something is written to the stack.
        """
        if at is None or at[0] != "s" or at[1]:
            return
        for offset in [offset for offset in self.memory if at[2] - 8 < offset < at[2] + width]:
            del self.memory[offset]
        if value is not None:
            self.memory[at[2]] = value

    def shift(self, amount: int) -> None:
        if top := self.registers.get("rsp"):
            self.registers["rsp"] = (top[0], top[1], top[2] + amount)

    def repeat(self, mnemonic: str, index: int) -> None:
        """
        A block fill or copy: from the start of what rdi points at, for rcx items when that is known.
        """
        unit = {"b": 1, "w": 2, "d": 4, "q": 8}.get(mnemonic[-1], 1)
        count = self.registers.get("rcx")
        size = count[2] * unit if count and count[0] == "i" else 0
        if size:
            self.touch(self.registers.get("rdi"), size, "w", index)
            if "movs" in mnemonic:
                self.touch(self.registers.get("rsi"), size, "r", index)
        for name in ("rdi", "rsi", "rcx"):
            self.set(name, None)

    def branch(self, index: int, following: int, mnemonic: str, operands: str) -> str:
        """
        A jump keeps the state for its target; a call leaves only the registers it has to keep.
        """
        direct = int(operands, 16) if operands.startswith("0x") else None
        memory = MEMORY.search(operands)
        if memory:
            self.touch(self.point(memory.group(3), following), 8, "r", index)
        if mnemonic == "call":
            known = {name: self.registers[name] for name in ("rcx", "rdx", "r8", "r9") if name in self.registers}
            self.flow.hands |= self.fresh
            if direct is not None and 0 < direct < LIMIT:
                self.flow.calls.append((direct, index, known))
            held = self.registers.get("rax")
            self.kept = held[2] if held and held[0] == "i" else None
            for name in CLOBBERED:
                self.registers.pop(name, None)
            self.fresh -= {*CLOBBERED, "xmm0", "xmm1", "xmm2", "xmm3"}
            self.registers["rax"] = ("r", index, 0)
            self.result = "call"
            self.left = {("rax", "call"), ("xmm0", "call")}
            return ""
        if direct is not None and not any(low <= direct < high for low, high in self.pieces):
            known = {name: self.registers[name] for name in ("rcx", "rdx", "r8", "r9") if name in self.registers}
            if 0 < direct < LIMIT:
                self.flow.calls.append((direct, index, known))
            self.flow.tail = True
            self.flow.hands |= self.fresh
            self.flow.passes.add(index)
            self.flow.results |= {("rax", "call"), ("xmm0", "call")}
            self.result = self.result if mnemonic != "jmp" else "call"
        elif direct is not None and direct >= following:
            self.jump(direct)
        if mnemonic == "jmp":
            if direct is None:
                self.flow.tail = True
                self.flow.hands |= self.fresh
                self.flow.results |= {("rax", "call"), ("xmm0", "call")}
            return "end"
        return ""

    def finish(self) -> None:
        """
        A return: what the result register holds.
        """
        value = self.registers.get("rax")
        kind = self.result or "none"
        self.flow.results |= self.left
        if value and value[0] == "p" and value[2] == 0:
            self.flow.gives.add(value[1])
        elif value and value[0] == "r" and value[2] == 0:
            self.flow.passes.add(value[1])
        if value and value[0] == "p" and value[2] == 0 and kind == "rax":
            kind = f"argument {value[1]}"
        if not self.flow.returns or self.flow.returns in ("none", "call"):
            self.flow.returns = kind


def follow(image: Image, pieces: list[tuple[int, int]]) -> Flow:
    """
    Follows one function, given as its pieces with the first at its start.
    """
    tracker = Tracker(pieces[0][0])
    tracker.run(image, pieces)
    made = {value[1] for value, _, _ in tracker.flow.tables if value[0] == "r"}
    tracker.flow.made = {call: tracker.results[call] for call in made if call in tracker.results}
    return tracker.flow


@functools.cache
def opened(path: str) -> Image:
    """
    An exe, read once per process.
    """
    return Image(Path(path))


def follow_all(path: str, jobs: list[list[tuple[int, int]]]) -> list[Flow]:
    """
    A worker's share of the functions.
    """
    return [follow(opened(path), pieces) for pieces in jobs]


def read_flows(exe: Exe) -> dict[int, Flow]:
    """
    Every function of an exe followed, from the cache or made over half the machine's cores.
    """
    path = ROOT / "inputs" / "exe" / EXES[exe.name]
    code = hashlib.blake2b(Path(__file__).read_bytes()).hexdigest()
    key = (VERSION, code, path.stat().st_size, len(exe.functions))
    kept = CACHE / f"{path.stem}.flow.pickle"
    if kept.is_file():
        with kept.open("rb") as file:
            if pickle.load(file) == key:
                return pickle.load(file)
    try:
        disassembler()
    except ImportError as error:
        raise SourceError("capstone is missing: run with `py -3.13`, or `pip install capstone`") from error
    pieces: dict[int, list[tuple[int, int]]] = {}
    for low, high, root in zip(exe.image.starts, exe.image.ends, exe.image.roots):
        pieces.setdefault(root, []).append((low, high))
    jobs = []
    for start, function in exe.functions.items():
        some = sorted(pieces.get(start, [(start, start + function.size)]), key=lambda piece: piece[0] != start)
        jobs.append(some)
    shares = [jobs[i : i + 2000] for i in range(0, len(jobs), 2000)]
    with ProcessPoolExecutor(max(1, (os.cpu_count() or 2) // 2)) as pool:
        flows = {flow.start: flow for share in pool.map(follow_all, [str(path)] * len(shares), shares) for flow in share}
    with kept.open("wb") as file:
        pickle.dump(key, file)
        pickle.dump(flows, file, protocol=5)
    return flows
