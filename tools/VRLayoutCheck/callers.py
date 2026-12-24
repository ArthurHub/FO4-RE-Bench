"""What the game's own calls say of a function's signature: the argument registers a caller fills in, and where and how
wide it reads the result."""

from collections import Counter, defaultdict
from dataclasses import dataclass, field

from tools.IDMatch.exes import Exe
from tools.IDMatch.functions import disassembler
from tools.VRLayoutCheck.flow import ARGUMENTS, FLOATS, Tracker, Value

# enough callers to tell; a function called from everywhere has thousands
MOST = 40


@dataclass
class Calls:
    """
    The calls of one function that were looked at: how many, in how many of them each argument register was filled in since
    the caller's last call or still held an argument of the caller's own, and how often the result was read, by register
    and width.
    """

    count: int = 0
    filled: Counter = field(default_factory=Counter)
    taken: Counter = field(default_factory=Counter)

    def fills(self, register: str) -> bool:
        """
        Whether the callers pass something in a register, by majority.
        """
        return self.count > 0 and self.filled[register] * 2 > self.count

    def reads(self) -> tuple[str, int] | None:
        """
        The register the callers read the result from, and the widest read; None when they don't agree, or when so few
        read it that what they read is something else.
        """
        registers = {register for register, _ in self.taken}
        if len(registers) != 1 or sum(self.taken.values()) * 4 < self.count:
            return None
        return registers.pop(), max(width for _, width in self.taken)


class Watcher(Tracker):
    """
    The pass over a caller, with an eye on its calls of some functions.
    """

    def __init__(self, start: int, watched: dict[int, Calls]):
        super().__init__(start)
        self.watched = watched
        self.ready: set[str] = set()
        self.waiting: tuple[Calls, set[str]] | None = None

    def set(self, name: str, value: Value | None) -> None:
        super().set(name, value)
        self.overwrite(name)

    def written(self, name: str) -> None:
        super().written(name)
        self.overwrite(name)

    def overwrite(self, name: str) -> None:
        """
        A register gets a value: an argument is filled in, or a result that wasn't read is lost.
        """
        if name in ARGUMENTS or name in FLOATS:
            self.ready.add(name)
        if self.waiting:
            self.waiting[1].discard(name)

    def use(self, name: str, width: int) -> None:
        super().use(name, width)
        self.ready.discard(name)
        if self.waiting and name in self.waiting[1]:
            self.waiting[0].taken[name, width] += 1
            self.waiting = None

    def branch(self, index: int, following: int, mnemonic: str, operands: str) -> str:
        target = int(operands, 16) if operands.startswith("0x") else None
        away = mnemonic == "call" or not any(low <= (target or 0) < high for low, high in self.pieces)
        seen = self.watched.get(target) if away else None
        if seen:
            seen.count += 1
            seen.filled.update(self.ready)
        end = super().branch(index, following, mnemonic, operands)
        if mnemonic == "call":
            self.ready = set()
            self.waiting = (seen, {"rax", "xmm0"}) if seen else None
        elif end:
            self.waiting = None
        return end


def read_calls(exe: Exe, wanted: set[int]) -> dict[int, Calls]:
    """
    The calls of some functions, each in the first MOST functions that call it.
    """
    found = {start: Calls() for start in wanted}
    callers: dict[int, dict[int, Calls]] = defaultdict(dict)
    for start in wanted:
        for caller in exe.callers.get(start, [])[:MOST]:
            callers[caller][start] = found[start]
    pieces: dict[int, list[tuple[int, int]]] = defaultdict(list)
    for low, high, root in zip(exe.image.starts, exe.image.ends, exe.image.roots):
        if root in callers:
            pieces[root].append((low, high))
    for caller, watched in callers.items():
        some = pieces.get(caller) or [(caller, caller + exe.functions[caller].size)]
        Watcher(caller, watched).run(exe.image, sorted(some, key=lambda piece: piece[0] != caller))
    return found
