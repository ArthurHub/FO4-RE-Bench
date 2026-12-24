"""What a VR function's code says of its signature: the arguments it reads, and what it returns. It narrows the
manual read of plan §5.4; it doesn't replace it."""

import re
from dataclasses import dataclass, field, replace

from tools.LibxseSync import cpp
from tools.LibxseSync.compare import Side, relocations
from tools.VRLayoutCheck.flow import Flow
from tools.VRLayoutCheck.headers import Declared

INTEGERS = ("rcx", "rdx", "r8", "r9")
FLOATS = ("xmm0", "xmm1", "xmm2", "xmm3")
# where the fifth argument is on the stack at entry
FIRST_ON_STACK = 0x28
SCALAR = re.compile(r"^(?:const\s+)?(?:std::)?(?:void|bool|char|float|double|u?int(?:8|16|32|64|ptr)?(?:_t)?|size_t|long|short|unsigned|signed)\b(?!\s*\w*::)")


@dataclass
class Signature:
    """
    One relocation's declaration beside the code at its VR address.
    """

    name: str
    where: str
    rva: int
    declared: list[str]
    read: dict[str, int] = field(default_factory=dict)
    handed: set[str] = field(default_factory=set)
    stack: list[int] = field(default_factory=list)
    returns: str = ""
    result: str = ""
    problems: list[str] = field(default_factory=list)
    looks: list[str] = field(default_factory=list)


def places(function: cpp.Function) -> list[str]:
    """
    Where the calling convention puts a declaration's arguments, `this` first: a register, or `stack+0x28` on.
    """
    kinds = [] if function.static or not function.owner else ["pointer"]
    kinds += ["float" if re.match(r"^(?:const\s+)?(?:float|double)\b(?!.*[*&])", param) else "other" for param in function.params]
    return [(FLOATS[i] if kind == "float" else INTEGERS[i]) if i < 4 else f"stack+{FIRST_ON_STACK + (i - 4) * 8:#x}" for i, kind in enumerate(kinds)]


def called_as(function: cpp.Function) -> cpp.Function:
    """
    The declaration the address is called with: the `func_t` a function's body spells out, `this` among its
    parameters, or the function's own.
    """
    spelled = re.search(r"using\s+func_t\s*=\s*([^;]+);", function.body or "")
    if not spelled or "decltype" in spelled.group(1):
        return function
    shape = re.match(r"^(.*?)\s*(?:\(\s*([\w:]*)\s*\*\s*\)\s*)?\((.*)\)\s*(?:const)?$", " ".join(spelled.group(1).split()))
    if not shape:
        return function
    member = bool(shape.group(2))
    params = [param for param in cpp.split_top(shape.group(3)) if param != "void"]
    return replace(function, params=params, returns=shape.group(1), static=not member)


def by_value(returns: str, types: dict[str, Declared]) -> int | None:
    """
    The size of a class a function returns by value, 0 for a type that isn't known, such as an alias or an enum, and
    None when it returns a plain value or a pointer.
    """
    text = returns.replace("[[nodiscard]]", "").strip()
    if not text or text.endswith(("*", "&")) or SCALAR.match(text):
        return None
    name = re.sub(r"^(?:const\s+)?(?:RE::)?", "", text)
    return types[name].size if name in types else 0


def read_signature(function: cpp.Function, where: str, rva: int, flows: dict[int, Flow], types: dict[str, Declared]) -> Signature:
    """
    Compares one declaration with the code. A function that only jumps to another is read there.
    """
    function = called_as(function)
    found = Signature(function.qualified(), where, rva, places(function), result=function.returns)
    flow, hops = flows.get(rva), 0
    while flow and flow.tail and not flow.uses and len(flow.calls) == 1 and flow.calls[0][0] in flows and hops < 3:
        # of what the target reads, an argument it was given an own value for on the way isn't the function's
        target, passed = flows[flow.calls[0][0]], flow.hands
        flow, hops = replace(target, uses={name: width for name, width in target.uses.items() if name in passed}, hands=target.hands & passed), hops + 1
    if flow is None:
        found.looks.append("no function there")
        return found
    found.read, found.handed, found.stack, found.returns = flow.uses, flow.hands, flow.stack, flow.returns
    size = by_value(function.returns, types)
    if size is not None:
        hidden = "rdx" if function.owner and not function.static else "rcx"
        buffer = flow.returns == f"argument {INTEGERS.index(hidden)}"
        if buffer:
            found.looks.append(f"returns its value through a hidden buffer in {hidden}")
        elif size not in (0, 1, 2, 4, 8):
            found.looks.append(f"returns a {size}-byte class: a hidden buffer in {hidden} is likely")
    shift = 1 if size is not None else 0
    count = len(found.declared)
    for i, (integer, number) in enumerate(zip(INTEGERS, FLOATS)):
        # the hidden buffer may take a register more
        if i >= count + shift and (integer in flow.uses or number in flow.uses):
            found.problems.append(f"reads {integer if integer in flow.uses else number}, argument {i + 1}, and {count} are declared")
        elif i < count and not shift:
            wanted, other = (number, integer) if found.declared[i] == number else (integer, number)
            if other in flow.uses and wanted not in flow.uses:
                found.problems.append(f"reads argument {i + 1} from {other}, and {wanted} is declared")
    beyond = [offset for offset in flow.stack if offset >= FIRST_ON_STACK + max(0, count + shift - 4) * 8]
    if beyond:
        found.problems.append(f"reads the stack at {', '.join(hex(offset) for offset in sorted(beyond))}, and {count} arguments are declared")
    unread = [place for place in found.declared if not place.startswith("stack") and place not in flow.uses and place not in flow.hands]
    if unread:
        found.looks.append(f"doesn't read {', '.join(unread)}")
    if flow.returns == "xmm0" and not re.search(r"\b(?:float|double)\b", function.returns) and size is None and function.returns != "void":
        found.looks.append("returns in xmm0")
    if re.match(r"^(?:float|double)$", function.returns) and flow.returns not in ("xmm0", "call"):
        found.looks.append(f"declared to return a float, returns {flow.returns}")
    return found


def declared_at(side: Side) -> set[tuple[str, str]]:
    """
    Each bound function of a library with the text of its body, to tell what changed between two states.
    """
    return {(item.function.qualified(), cpp.normalize(item.function.body or "")) for item in relocations(side) if item.function}


def read_signatures(side: Side, ids: dict[int, int], flows: dict[int, Flow], types: dict[str, Declared]) -> list[Signature]:
    """
    Every relocation in a function of the library that is called with the function's own arguments on VR.
    """
    found = []
    for item in relocations(side):
        if not item.function or not item.values or "func(" not in (item.function.body or ""):
            continue
        if item.form == "Offset" or item.form == "VariantID" and len(item.values) > 2:
            rva = item.values[-1] if item.form == "Offset" else item.values[2]
        else:
            rva = ids.get(item.values[2] if len(item.values) > 2 and item.values[2] else item.values[0])
        if rva:
            found.append(read_signature(item.function, f"{item.file}:{item.line}", rva, flows, types))
    return found


def report(found: list[Signature], everything: bool) -> str:
    """
    The signatures as Markdown: the ones the code contradicts, then the ones for a look, then the rest when asked.
    """
    bad, looks = [item for item in found if item.problems], [item for item in found if item.looks and not item.problems]
    lines = ["# Signatures on VR", "", f"{len(found)} functions: the code reads more or other arguments in {len(bad)}; {len(looks)} for a look", ""]
    rest = [item for item in found if not item.problems and not item.looks] if everything else []
    for title, some in (("The code says otherwise", bad), ("For a look", looks), ("Nothing against them", rest)):
        if some:
            lines += [f"## {title} ({len(some)})", ""]
            for item in some:
                reads = ", ".join(f"{name} ({width})" for name, width in item.read.items()) or "nothing"
                handed = sorted(item.handed & set(item.declared) - item.read.keys())
                extra = f"; hands on {', '.join(handed)}" if handed else ""
                lines.append(f"- `{item.where}` {item.name} (0x{item.rva:X}): {'; '.join([*item.problems, *item.looks]) or 'fits'}. Reads {reads}{extra}; returns {item.returns or '?'}, declared {item.result or 'nothing'}")
            lines.append("")
    return "\n".join(lines).rstrip() + "\n"
