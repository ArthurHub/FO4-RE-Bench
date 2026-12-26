"""Prints code: a function's listing, whole, filtered or packed, and what differs between two builds of a function."""

import difflib
import re

from tools.Disasm.reader import Code, Instruction

WIDTH = 170
REGISTER = re.compile(r"\b(?:[re]?[abcd]x|[abcd]l|[re]?[sd]i|[sd]il|[re]?bp|r(?:8|9|1[0-5])[dwb]?|[xy]mm\d+)\b")
SHORT = {"byte": "b", "word": "w", "dword": "d", "qword": "q", "xmmword": "x"}
# saving and restoring registers, and moving the stack pointer: the frame, which says nothing about what is done
FRAME = re.compile(r"^(?:push|pop|nop)\b|^(?:sub|add) rsp|^mov\w* (?:xmmword ptr )?\[rsp[^\]]*\], xmm(?:[6-9]|1\d)$|^movaps .*xmmword ptr \[(?:rsp|r11)")


def line(code: Code, found: Instruction, inside: list[tuple[int, int]] | None = None) -> str:
    """
    One line of a listing.
    """
    note = code.remark(found, inside)
    return f"{found.address:#x} {found.text()}" + (f"  ; {note}" if note else "")


def packed(code: Code, found: Instruction, start: int, inside: list[tuple[int, int]]) -> str:
    """
    An instruction for a packed listing: its offset from the function's start, short operand sizes, and a name in
    place of the address it stands for.
    """
    operands = re.sub(r"(\w+) ptr ", lambda match: SHORT.get(match[1], match[1]) + ":", found.operands)
    if found.branch is not None:
        near = any(low <= found.branch < high for low, high in inside) and found.mnemonic != "call"
        operands = f">{found.branch - start:x}" if near else f"<{code.name(found.branch, 70) or hex(found.branch)}>"
    elif found.data is not None:
        value = code.constant(found)
        note = code.name(found.data, 50) + (f" = {value}" if value else "")
        operands = re.sub(r"\[rip [^\]]*\]", f"[{found.data:#x}{' ' + note if note else ''}]", operands)
    return f"{found.address - start:x} {found.mnemonic} {operands}".rstrip()


def show(code: Code, target: str, most: int, pattern: str | None = None, context: int = 0, compact: bool = False) -> str:
    """
    A function's listing with a heading: up to `most` instructions; with a pattern only those whose text or remark
    matches, with `context` lines around each.
    """
    start = code.resolve(target)
    inside, owner = code.pieces(start), code.owner(start)
    everything = list(code.function(start))
    heading = f"--- {code.exe.name} {target} {start:#x} {code.name(start)}".rstrip()
    if owner not in (None, start):
        heading += f" (inside {owner:#x} {code.name(owner)}".rstrip() + ")"
    heading += f", {len(everything)} instructions" + (f" in {len(inside)} parts" if len(inside) > 1 else "")
    if pattern:
        wanted = re.compile(pattern)
        hits = [i for i, item in enumerate(everything) if wanted.search(f"{item.text()}  ; {code.remark(item, inside)}")]
        kept = sorted({j for i in hits for j in range(max(0, i - context), min(len(everything), i + context + 1))})
        heading += f", {len(hits)} match"
    else:
        kept = range(len(everything))
    cut, kept = len(kept) > most, list(kept)[:most]
    if compact:
        items = [(i, packed(code, everything[i], start, inside)) for i in kept if pattern or not FRAME.search(everything[i].text())]
        lines, text = [], ""
        for i, item in items:
            if len(text) + len(item) > WIDTH:
                lines.append(text)
                text = ""
            text += item + " ; "
        lines += [text] if text else []
    else:
        lines, last = [], None
        for i in kept:
            if last is not None and (i != last + 1 or everything[i].address != everything[last].address + everything[last].size):
                lines.append("  ...")
            lines.append(line(code, everything[i], inside))
            last = i
    return "\n".join([heading, *lines, *([f"  ... cut at {most}: --max shows more"] if cut else [])])


def normal(code: Code, found: Instruction, shared: bool) -> str:
    """
    An instruction without what a rebuild changes: its registers, stack offsets and addresses. `shared` says that the
    two exes number their functions alike, so an ID can stand for a place.
    """
    text = REGISTER.sub("r", found.operands)
    if found.branch is not None:
        there = code.exe.by_address.get(found.branch)
        text = f"ID {there}" if there and shared else "function" if there or found.mnemonic == "call" else "near"
    elif found.data is not None:
        there = code.exe.by_address.get(found.data) if shared else None
        own = code.exe.labels.get(found.data) or code.exe.names.get(found.data) or (f"ID {there}" if there else "data")
        text = re.sub(r"\[rip [^\]]*\]", lambda _: f"[{own}]", text)
    elif re.search(r"\b(?:rsp|rbp)\b", found.operands):
        text = re.sub(r"0x[0-9a-f]+", "stack", text)
    return f"{found.mnemonic} {text}".rstrip()


def share_ids(one: str, other: str) -> bool:
    """
    Whether two exes' libraries have the same number for the same function: 1.10.163 and VR, 1.10.984 and 1.11.x.
    """
    return one == other or {one, other} in ({"og", "vr"}, {"ng", "ae"})


def compare(one: Code, first: str, other: Code, second: str, most: int) -> tuple[str, bool]:
    """
    The lines that differ between two builds of a function, and whether there are any.
    """
    shared = share_ids(one.exe.name, other.exe.name)
    sides = []
    for code, target in ((one, first), (other, second)):
        everything = [item for item in code.function(code.resolve(target)) if item.mnemonic not in ("nop", "int3")]
        sides.append([(normal(code, item, shared), item) for item in everything])
    matcher = difflib.SequenceMatcher(None, *([text for text, _ in side] for side in sides), autojunk=False)
    lines = []
    for kind, a, b, c, d in matcher.get_opcodes():
        if kind == "equal":
            continue
        lines += [f"- {line(one, item)}" for _, item in sides[0][a:b]] + [f"+ {line(other, item)}" for _, item in sides[1][c:d]]
    counts = f"{one.exe.name} {first}: {len(sides[0])} instructions, {other.exe.name} {second}: {len(sides[1])}, {matcher.ratio():.2f} alike"
    cut = [f"  ... {len(lines) - most} more lines: --max shows them"] if len(lines) > most else []
    return "\n".join([counts, *lines[:most], *cut]), bool(lines)
