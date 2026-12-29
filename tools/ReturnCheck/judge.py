"""What the code says against a declaration: a result that isn't one, of another kind or width, or one that is dropped."""

from collections.abc import Callable
from dataclasses import dataclass, field, replace

from tools.ReturnCheck.declared import Shape
from tools.ReturnCheck.sources import Source, everything
from tools.VRLayoutCheck.callers import Calls

# origins that are no result: the register as it was, what a lock left, a zero or address that was made to be stored
LEFT = ("none", "stale", "stored")
# what a finding is worth: a declaration the code contradicts, a result that is dropped, and one for a look
WRONG, DROPPED, LOOK = "wrong", "dropped", "look"


@dataclass(frozen=True)
class Finding:
    """
    One thing the code says against a declaration. `rule` names what was compared, `text` says it, and `code` is the
    instructions it rests on, which move with each exe. `about` is the part of the declaration it is about: the result's
    type, the argument, or `this` with its class's size.
    """

    level: str
    rule: str
    text: str
    code: tuple[str, ...] = field(default=(), compare=False)
    about: str = "result"


def lines(sources: set[Source] | frozenset[Source], most: int = 4) -> tuple[str, ...]:
    """
    The instructions behind some origins, as evidence.
    """
    return tuple(f"{source.at:#x} {source.text}" if source.at else source.text for source in sorted(sources, key=lambda source: (source.at, source.text))[:most])


def judge_result(declared: Shape, ways: list[frozenset[Source]], floats: list[frozenset[Source]], calls: Calls | None, own: Callable[[int], bool] = lambda at: True) -> list[Finding]:
    """
    Compares a declared result with what each way out of the function leaves in rax and in xmm0, and with where and how
    wide the game's callers read it. `own` says whether an address is in the function itself, not in one it calls.
    """
    taken = calls.reads() if calls else None
    if not ways:
        return []
    if declared.kind == "void":
        return judge_void(ways, taken, own)
    if declared.kind == "float":
        return judge_float(declared, ways, floats)
    if not declared.is_whole:
        return []
    found = everything(ways)
    given = {source for source in found if source.kind not in LEFT}
    if any(source.kind == "call" for source in found) and not given - {source for source in found if source.kind == "call"}:
        # a virtual function's or an import's result, which only its own code tells
        return []
    if not given:
        return [Finding(WRONG, "nothing", "leaves no result", lines(found))]
    # where another way gives a result, a zero is one too, whatever else it was used for
    given |= {replace(source, kind="const") for source in found if source.kind == "stored" and source.number == 0}
    findings = []
    if empty := {source for source in found if source.kind in ("none", "stale")}:
        findings.append(Finding(WRONG, "sometimes", "leaves no result on some ways out", lines(empty)))
    numbers = {source.number for source in given if source.kind == "const"}
    if len(numbers) == 1 and all(source.kind == "const" for source in given):
        findings.append(Finding(LOOK, "constant", f"always gives {numbers.pop()}", lines(given)))
        return findings
    real = {source for source in given if source.kind not in ("const", "call")}
    if not real:
        return findings
    return findings + judge_width(declared, real, given, taken)


def judge_width(declared: Shape, real: set[Source], given: set[Source], taken: tuple[str, int] | None) -> list[Finding]:
    """
    Compares the width of a declared value with the bytes that say something: `real` has the origins that aren't constants.
    """
    wide = {source for source in real if source.width == 8 or source.kind == "address"}
    narrow = {source for source in real if source.width <= 1}
    findings = []
    if declared.kind == "bool":
        if any(source.width == 1 or source.kind == "call" for source in given):
            # a null pointer that was tested is handed back as false
            return findings
        if len(wide) == len(real):
            findings.append(Finding(WRONG, "width", "declared bool, and gives 8 bytes", lines(wide)))
        elif all(source.width >= 2 for source in real) and any(source.kind in ("load", "value") for source in real):
            findings.append(Finding(LOOK, "width", f"declared bool, and gives {max(source.width for source in real)} bytes", lines(real)))
    elif declared.kind == "pointer":
        if len(narrow) == len(real):
            findings.append(Finding(WRONG, "width", "declared a pointer, and gives 1 byte", lines(narrow)))
        elif not any(source.width == 8 or source.kind in ("address", "argument") for source in real):
            findings.append(Finding(WRONG, "width", f"declared a pointer, and gives {max(source.width for source in real)} bytes", lines(real)))
    else:
        if declared.width < 8 and len(wide) == len(real):
            level = WRONG if taken and taken[1] == 8 else LOOK
            findings.append(Finding(level, "width", f"declared {declared.width} bytes, and gives 8", lines(wide)))
        short = {source for source in given if source.written < declared.width}
        if short and declared.width > 1:
            findings.append(Finding(WRONG, "upper", f"declared {declared.width} bytes, and sets {min(source.written for source in short)}", lines(short)))
        elif declared.width > 1 and all(source.kind == "flag" for source in real):
            findings.append(Finding(LOOK, "flag", f"declared {declared.width} bytes, and gives 0 or 1", lines(real)))
        elif declared.width == 4 and all(source.kind in ("load", "flag") and source.width == 1 for source in real):
            findings.append(Finding(LOOK, "narrow", "declared 4 bytes, and gives 1", lines(real)))
    if taken and taken[0] == "xmm0":
        findings.append(Finding(WRONG, "register", "declared a whole value, and its callers read xmm0"))
    return findings


def judge_void(ways: list[frozenset[Source]], taken: tuple[str, int] | None, own: Callable[[int], bool]) -> list[Finding]:
    """
    A result that the declaration drops: a flag on every way out, or one the game's callers read. Every call leaves
    something behind, so the function itself has to put one there.
    """
    found = everything(ways)
    flags = {source for source in found if source.kind == "flag" or source.kind == "const" and source.width == 1 and source.number in (0, 1)}
    if taken and all(source.kind not in (*LEFT, "call", "argument") and own(source.at) for source in found):
        where = "xmm0" if taken[0] == "xmm0" else f"{taken[1]} bytes of rax"
        return [Finding(DROPPED, "callers", f"declared void, and its callers read {where}", lines(found))]
    if found == flags and any(own(source.at) for source in flags) and (len({source.number for source in flags}) > 1 or any(source.kind == "flag" for source in flags)):
        return [Finding(DROPPED, "flag", "declared void, and gives a bool", lines(flags))]
    return []


def judge_float(declared: Shape, ways: list[frozenset[Source]], floats: list[frozenset[Source]]) -> list[Finding]:
    """
    A declared float against xmm0.
    """
    found = everything(floats)
    if found and all(source.kind in LEFT for source in found):
        return [Finding(WRONG, "nothing", "declared a float, and leaves xmm0 as it was", lines(everything(ways)))]
    widths = {source.width for source in found if source.width in (4, 8) and source.kind in ("load", "value")}
    if widths and declared.width not in widths and not any(source.kind == "call" or source.width == 0 and source.kind == "value" for source in found):
        return [Finding(WRONG, "width", f"declared {declared.width} bytes of float, and gives {widths.pop()}", lines(found))]
    numbers = {source.text for source in found}
    if found and all(source.kind == "const" for source in found) and len(numbers) == 1:
        return [Finding(LOOK, "constant", "always gives 0", lines(found))]
    return []
