"""Where a register's value at an instruction comes from: the flow of a function's code read backwards.

From a return the code is walked back over every way that reaches it, up to the instructions that put something into the
result register. A copy is followed to its source and a call into the function it calls, so what is found is the value's
origin: a load of so many bytes, a flag, an address, a constant, or nothing at all.
"""

import re
from collections import OrderedDict
from collections.abc import Callable, Iterable
from dataclasses import dataclass, replace

from tools.Disasm.reader import Code, Instruction
from tools.LibxseSync.trees import SourceError
from tools.VRLayoutCheck.flow import CLOBBERED, MEMORY, READ_ONLY, REGISTERS, SIZES

# calls are followed this deep, and copies through this many registers
DEEP = 6
HOPS = 5
KEPT = 4000
STRINGS = {f"{name}{unit}" for name in ("movs", "stos", "lods", "scas", "cmps") for unit in "bwdq"}
FLOAT = re.compile(r"^xmm\d+$")
NUMBER = re.compile(r"^-?(?:0x[0-9a-f]+|\d+)$")
# the check of the stack cookie keeps every register a result is in: `cmp rcx, [cookie]; jne; rol rcx, 0x10`
COOKIE = re.compile(rb"\x48\x3b\x0d....\x75.\x48\xc1\xc1\x10", re.S)
# a switch's load of its case's offset: `mov ecx, dword ptr [rdx + rax*4 + table]`
TABLE = re.compile(r"dword ptr \[\w+ \+ \w+\*4 \+ (0x[0-9a-f]+)\]")
MOST_CASES = 600
DOUBLES = ("movsd", "addsd", "subsd", "mulsd", "divsd", "sqrtsd", "cvtss2sd", "cvtsi2sd", "minsd", "maxsd")
SINGLES = ("movss", "addss", "subss", "mulss", "divss", "sqrtss", "cvtsd2ss", "cvtsi2ss", "minss", "maxss", "rcpss", "rsqrtss")
MOVES = ("movaps", "movups", "movapd", "movupd", "movdqa", "movdqu", "movq")


@dataclass(frozen=True)
class Source:
    """
    One origin of a value. `kind` is flag (0 or 1), const, load, address, value (worked out), call (of a function that
    isn't known), argument, none (the register still holds what it held at the function's entry), stale (what a lock or a
    function without a result left behind) or stored (a zero or an address that was made to be written somewhere). `width` is the bytes that say
    something, `written` the bytes of the register that were set, `text` the instruction and `at` its address.
    """

    kind: str
    width: int = 0
    written: int = 8
    number: int | None = None
    text: str = ""
    at: int = 0


# stands for what a register held before an instruction that may leave it alone
THROUGH = Source("through")


class Body:
    """
    A function's instructions with the ways between them.
    """

    def __init__(self, code: Code, start: int):
        self.start = start
        self.code = list(code.function(start))
        self.place = {found.address: i for i, found in enumerate(self.code)}
        self.before: list[list[int]] = [[] for _ in self.code]
        self.exits: list[tuple[int, int | None]] = []
        reached, open_ = {0}, [0] if self.code else []
        while open_:
            i = open_.pop()
            for following in self.after(code, i):
                self.before[following].append(i)
                if following not in reached:
                    reached.add(following)
                    open_.append(following)

    def after(self, code: Code, i: int) -> list[int]:
        """
        The instructions that can come after one. What leaves the function is noted among its exits: a return as None, a jump
        to another function as its address, one that only the running game knows as 0.
        """
        found, goes, some = self.code[i], self.kind(self.code[i]), []
        if goes == "return":
            self.exits.append((i, None))
        elif found.branch is not None and found.mnemonic[0] == "j":
            if found.branch in self.place:
                some.append(self.place[found.branch])
            else:
                self.exits.append((i, found.branch))
        elif goes == "jump":
            cases = self.cases(code, i)
            some += cases
            if not cases:
                self.exits.append((i, 0))
        if goes in ("next", "branch") and i + 1 < len(self.code) and self.code[i + 1].address == found.address + found.size:
            some.append(i + 1)
        return some

    def cases(self, code: Code, i: int) -> list[int]:
        """
        The targets of a switch: a jump through a register whose offset was loaded from a table in the code.
        """
        if self.code[i].operands not in REGISTERS:
            return []
        for found in reversed(self.code[max(0, i - 12) : i]):
            if (match := TABLE.search(found.operands)) and found.mnemonic == "mov":
                table, some = int(match.group(1), 16), []
                for at in range(table, table + 4 * MOST_CASES, 4):
                    target = int.from_bytes(code.bytes_at(at, 4), "little")
                    if target not in self.place:
                        break
                    some.append(self.place[target])
                return list(dict.fromkeys(some))
        return []

    @staticmethod
    def kind(found: Instruction) -> str:
        """
        What an instruction does to the way through the code.
        """
        plain = found.mnemonic.rpartition(" ")[2]
        if plain == "ret":
            return "return"
        if plain in ("int3", "ud2"):
            return "end"
        if plain == "jmp":
            return "jump"
        return "branch" if found.mnemonic[0] == "j" else "next"


class Reader:
    """
    The origins of the values in one exe, with what was worked out about each function. `silent` says which functions are
    known to have no result, so that what one leaves in the result register means nothing.
    """

    def __init__(self, code: Code, silent: Callable[[int], bool] = lambda start: False):
        self.code = code
        self.silent = silent
        self.bodies: OrderedDict[int, Body | None] = OrderedDict()
        self.known: dict[tuple[int, str], list[frozenset[Source]]] = {}
        self.cookies: dict[int, bool] = {}

    def body(self, start: int) -> Body | None:
        """
        A function read, None when its bytes can't be.
        """
        if start in self.bodies:
            self.bodies.move_to_end(start)
            return self.bodies[start]
        try:
            found = Body(self.code, start) if self.code.image.section(start) == ".text" else None
        except SourceError:
            found = None
        self.bodies[start] = found if found and found.code else None
        if len(self.bodies) > KEPT:
            self.bodies.popitem(last=False)
        return self.bodies[start]

    def is_cookie(self, start: int) -> bool:
        """
        Whether a function is the stack cookie's check, which leaves the result alone.
        """
        if start not in self.cookies:
            self.cookies[start] = bool(COOKIE.match(self.code.bytes_at(start, 16)))
        return self.cookies[start]

    def results(self, start: int, register: str = "rax", deep: int = 0) -> list[frozenset[Source]]:
        """
        What each way out of a function leaves in a result register, one set for each return and each jump to another
        function. Empty for a function that is asked for while it is being read, and for one that never returns.
        """
        key = (start, register)
        if key in self.known:
            return self.known[key]
        body = self.body(start)
        if body is None or deep > DEEP:
            return [frozenset({Source("call", 8, text="a function that wasn't followed")})]
        self.known[key] = []
        found = []
        for i, away in body.exits:
            if away is None:
                found.append(self.at(body, i, register, deep))
            else:
                some = self.called(body, i, away, register, deep)
                found.append(some - {THROUGH} | self.at(body, i, register, deep) if THROUGH in some else some)
        if deep:
            # what a function left out because it calls itself is known only when the outermost call is done
            del self.known[key]
            if not any(source.kind == "call" for some in found for source in some):
                self.known[key] = found
        else:
            self.known[key] = found
        return found

    def called(self, body: Body, i: int, target: int, register: str, deep: int) -> frozenset[Source]:
        """
        What a call or a jump to another function leaves in a result register.
        """
        found = body.code[i]
        if not target:
            return frozenset({Source("call", 8, text=found.text(), at=found.address)})
        if self.silent(target):
            return frozenset({Source("stale", text=f"{found.mnemonic} {self.code.own_name(target) or hex(target)}, which gives nothing", at=found.address)})
        sources = set()
        for some in self.results(target, register, deep + 1):
            for source in some:
                if source.kind == "none":
                    sources.add(THROUGH)
                elif source.kind == "argument":
                    sources.add(Source("value", source.width, source.written, text=source.text, at=source.at))
                else:
                    sources.add(source)
        return frozenset(sources)

    def at(self, body: Body, i: int, register: str, deep: int = 0, hops: int = 0) -> frozenset[Source]:
        """
        What a register holds just before an instruction, over every way that leads there.
        """
        sources: set[Source] = set()
        seen, open_ = set(), [(i, False)]
        while open_:
            here, inside = open_.pop()
            if inside:
                if (made := self.made(body, here, register, deep, hops)) is not None:
                    # a call that may leave the register alone, and a conditional move, keep what was there before as well
                    sources |= made - {THROUGH}
                    if THROUGH not in made:
                        continue
            if here == 0:
                sources.add(entry(register))
            for before in body.before[here]:
                if before not in seen:
                    seen.add(before)
                    open_.append((before, True))
        return frozenset(sources)

    def made(self, body: Body, i: int, register: str, deep: int, hops: int) -> frozenset[Source] | None:
        """
        What an instruction puts into a register, None when it leaves the register alone.
        """
        found = body.code[i]
        plain = found.mnemonic.rpartition(" ")[2]
        if plain == "call":
            if found.branch is not None and self.is_cookie(found.branch):
                return None
            if register in ("rax", "xmm0"):
                return self.called(body, i, found.branch or 0, register, deep)
            clobbered = register in CLOBBERED or register in ("xmm1", "xmm2", "xmm3", "xmm4", "xmm5")
            return frozenset({Source("call", 8, text=found.text(), at=found.address)}) if clobbered else None
        first, _, rest = found.operands.partition(", ")
        if FLOAT.match(register):
            return self.made_float(body, i, register, plain, first, rest, deep, hops)
        if register in implicit(plain, found.operands):
            kind = "stale" if plain == "cmpxchg" else "value"
            width = 4 if re.search(r"dword|^(?:e|r\d+d)", found.operands) else 8
            return frozenset({Source(kind, width, text=found.text(), at=found.address)})
        if plain == "xadd" and REGISTERS.get(rest, ("", 0))[0] == register:
            return frozenset({Source("count", REGISTERS[rest][1], text=found.text(), at=found.address)})
        if plain == "xchg" and REGISTERS.get(rest, ("", 0))[0] == register:
            return frozenset({Source("load", REGISTERS[rest][1], text=found.text(), at=found.address)})
        wide, size = REGISTERS.get(first, ("", 0))
        if wide != register or plain in READ_ONLY or plain == "nop":
            return None
        return self.worked(body, i, register, size, plain, rest, deep, hops)

    def worked(self, body: Body, i: int, register: str, size: int, plain: str, rest: str, deep: int, hops: int) -> frozenset[Source]:
        """
        What an instruction whose first operand is an integer register makes of it.
        """
        found = body.code[i]
        same = {"text": found.text(), "at": found.address}
        # a write of 4 bytes clears the upper half; one of 1 or 2 leaves the rest as it was
        written = 8 if size >= 4 else size
        if size < 4 and (upper := self.at(body, i, register, deep, hops + 1) if hops < HOPS else frozenset()):
            if all(source.written >= 4 and (source.kind == "const" and not (source.number or 0) >> 8 * size or source.width <= size and source.kind in ("flag", "load")) for source in upper):
                written = 8
        memory = MEMORY.search(rest)
        if plain.startswith("set"):
            return frozenset({Source("flag", 1, written, **same)})
        if plain.startswith("cmov"):
            return self.operand(body, i, rest, size, deep, hops, same) | {THROUGH}
        if plain in ("xor", "sub") and REGISTERS.get(rest) == REGISTERS.get(found.operands.partition(", ")[0]):
            return frozenset({Source("stored" if size >= 4 and self.is_stored(body, i, register) else "const", size, written, 0, **same)})
        if plain in ("mov", "movabs", "movzx", "movsx", "movsxd"):
            some = self.operand(body, i, rest, size, deep, hops, same)
            if memory and plain in ("mov", "movabs"):
                some = frozenset(replace(source, kind="stale") if self.is_lock(body, found) else source for source in some)
            return frozenset(replace(source, written=max(written, 8) if plain != "mov" else written) for source in some)
        if plain == "lea":
            kind = "address" if size == 8 else "value"
            return frozenset({Source("stored" if kind == "address" and self.is_stored(body, i, register) else kind, size, written, **same)})
        if plain == "and" and NUMBER.match(rest) and int(rest, 0) == 1:
            return frozenset({Source("flag", 1, written, **same)})
        if plain in ("and", "or", "xor") and size == 1 and hops < HOPS:
            # flags joined stay a flag
            both = self.at(body, i, register, deep, hops + 1) | (self.operand(body, i, rest, size, deep, hops, same) if rest in REGISTERS else frozenset({Source("const", 1)}))
            if all(source.kind == "flag" or source.kind == "const" and source.number in (0, 1, None) for source in both):
                return frozenset({Source("flag", 1, written, **same)})
        # a float is made an unsigned number of 4 bytes through all 8
        return frozenset({Source("value", 4 if plain.startswith("cvtt") else size, written, **same)})

    def operand(self, body: Body, i: int, text: str, size: int, deep: int, hops: int, same: dict) -> frozenset[Source]:
        """
        What the second operand of a move is: a number, memory, or another register, whose origin is looked for.
        """
        if NUMBER.match(text):
            return frozenset({Source("const", size, number=int(text, 0), **same)})
        if memory := MEMORY.search(text):
            return frozenset({Source("load", SIZES.get(memory.group(1) or "", size), **same)})
        if text not in REGISTERS or hops >= HOPS:
            return frozenset({Source("value", size, **same)})
        wide, width = REGISTERS[text]
        found = set()
        for source in self.at(body, i, wide, deep, hops + 1):
            if source.kind in ("none", "stored"):
                source = Source("value", width, **same) if source.kind == "none" else replace(source, kind="const" if source.number == 0 else "address")
            found.add(replace(source, width=min(source.width or width, width), written=8))
        return frozenset(found) or frozenset({Source("value", width, **same)})

    def made_float(self, body: Body, i: int, register: str, plain: str, first: str, rest: str, deep: int, hops: int) -> frozenset[Source] | None:
        """
        What an instruction puts into a float register, None when it leaves the register alone.
        """
        found = body.code[i]
        if first != register or plain in READ_ONLY:
            return None
        same = {"text": found.text(), "at": found.address}
        if plain in ("xorps", "xorpd", "pxor") and rest == first:
            return frozenset({Source("const", 0, number=0, **same)})
        if (plain in MOVES or plain in ("movss", "movsd")) and FLOAT.match(rest) and hops < HOPS:
            return frozenset(source if source.kind != "none" else Source("value", 0, **same) for source in self.at(body, i, rest, deep, hops + 1))
        width = 8 if plain in DOUBLES else 4 if plain in SINGLES else 0
        return frozenset({Source("load" if "[" in rest and plain.startswith("mov") else "value", width, **same)})

    def is_lock(self, body: Body, load: Instruction) -> bool:
        """
        Whether a load is of a counter that the function then changes with a locked instruction: the release of a spin lock,
        which leaves the count it read behind.
        """
        if load.data is not None:
            return any(found.mnemonic.startswith("lock ") and found.data == load.data for found in body.code)
        at = body.place[load.address]
        register, _, counter = load.operands.partition(", ")
        following = body.code[at + 1 : at + 16]
        # behind a pointer, what tells it is that the count less one is what the locked instruction may store
        less = any(found.mnemonic == "lea" and found.operands.endswith(f"[{REGISTERS.get(register, (register, 0))[0]} - 1]") for found in following[:8])
        return less and any(found.mnemonic.startswith("lock ") and counter in found.operands for found in following)

    @staticmethod
    def is_stored(body: Body, i: int, register: str) -> bool:
        """
        Whether what an instruction made is written to memory before the register is overwritten, reading straight on.
        """
        for found in body.code[i + 1 : i + 40]:
            first, _, rest = found.operands.partition(", ")
            if found.mnemonic.startswith("mov") and "[" in first and REGISTERS.get(rest, ("", 0))[0] == register:
                return True
            if found.mnemonic == "call" or Body.kind(found) in ("return", "end", "jump") or REGISTERS.get(first, ("", 0))[0] == register and found.mnemonic not in READ_ONLY:
                return False
        return False


def entry(register: str) -> Source:
    """
    What a register holds when the function starts.
    """
    return Source("argument", 8, text=register) if register in ("rcx", "rdx", "r8", "r9", "xmm1", "xmm2", "xmm3") else Source("none", 0, 0, text="never set")


def implicit(plain: str, operands: str) -> Iterable[str]:
    """
    The registers an instruction writes without naming them first.
    """
    if plain == "cmpxchg":
        return ("rax",)
    if plain in ("mul", "div", "idiv") or plain == "imul" and "," not in operands:
        return ("rax", "rdx")
    if plain in ("cdq", "cqo", "cwd"):
        return ("rdx",)
    if plain in ("cdqe", "cwde", "xgetbv"):
        return ("rax",)
    if plain in ("cpuid", "rdtsc", "rdtscp"):
        return ("rax", "rbx", "rcx", "rdx")
    if plain in STRINGS and "xmm" not in operands:
        return ("rdi", "rsi", "rcx") + (("rax",) if plain.startswith("lods") else ())
    return ()


def everything(ways: list[frozenset[Source]], keep: Callable[[Source], bool] = lambda source: True) -> set[Source]:
    """
    The origins over all the ways out of a function.
    """
    return {source for some in ways for source in some if keep(source)}
