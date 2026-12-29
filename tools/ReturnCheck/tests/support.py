"""Made-up functions as lines of assembly, in place of an exe's bytes."""

from types import SimpleNamespace

from tools.Disasm.reader import Instruction
from tools.ReturnCheck.arguments import Arguments
from tools.ReturnCheck.arguments import Reader as ArgumentReader
from tools.ReturnCheck.sources import Reader

STEP = 4


class Written:
    """
    Stands for Disasm's Code: `functions` has each function's lines by its address, one instruction every 4 bytes. A jump
    names its target as an address, and `[rip + x]` the data at x.
    """

    def __init__(self, functions: dict[int, str]):
        self.functions = {start: [line.strip() for line in text.strip().splitlines()] for start, text in functions.items()}
        self.image = SimpleNamespace(section=lambda rva: ".text")

    def function(self, start: int):
        for i, line in enumerate(self.functions[start]):
            mnemonic, _, operands = line.partition(" ")
            if mnemonic == "lock":
                following, _, operands = operands.partition(" ")
                mnemonic = f"lock {following}"
            branch = int(operands, 16) if operands.startswith("0x") else None
            data = int(operands.partition("[rip + ")[2].partition("]")[0], 16) if "[rip + " in operands else None
            yield Instruction(start + i * STEP, STEP, mnemonic, operands, branch, data)

    def bytes_at(self, at: int, count: int) -> bytes:
        return bytes(count)

    def own_name(self, start: int) -> str:
        return ""


def results(functions: dict[int, str], silent: tuple[int, ...] = (), register: str = "rax"):
    """
    What each way out of the function at 0x1000 leaves in a result register.
    """
    return Reader(Written(functions), lambda start: start in silent).results(0x1000, register)


def arguments(functions: dict[int, str]) -> Arguments:
    """
    The uses of the made-up functions' arguments.
    """
    code = Written(functions)
    found = Arguments(code)
    for start in functions:
        reader = ArgumentReader(start)
        reader.pieces = [(start, start + STEP * len(code.functions[start]))]
        for i, line in enumerate(code.function(start)):
            reader.step(i, line.address, STEP, line.mnemonic, line.operands)
        found.known[start] = reader.found
    return found
