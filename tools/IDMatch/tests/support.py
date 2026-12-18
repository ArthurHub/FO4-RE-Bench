"""Made-up exes for the matcher's tests: a few functions with their code, calls and data, and no file behind them."""

from array import array

from tools.IDMatch.exes import Exe
from tools.IDMatch.functions import Function

TEXT, DATA = 0x1000, 0x100000


class FakeImage:
    """
    Code below DATA, data from there on.
    """

    def section(self, rva: int) -> str:
        return ".text" if rva < DATA else ".data"

    def pointer(self, rva: int) -> int | None:
        return None


def exe(functions: dict[int, tuple[str, list[int], list[int]]], names: dict[int, str] | None = None, ids: dict[int, int] | None = None) -> Exe:
    """
    An exe of the given functions by start: the code with a letter per instruction, the callees, the data it reads.
    """
    made = {}
    for start, (code, calls, reads) in functions.items():
        pairs = (array("I", [value for i, item in enumerate(some) for value in (i, item)]) for some in (calls, reads))
        made[start] = Function(start, len(code) * 4, code, *pairs)
    found = Exe("test", FakeImage(), ids or {}, made, dict(names or {}))
    found.labels = dict(names or {})
    return found
