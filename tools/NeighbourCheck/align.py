"""Two builds of one function, instruction by instruction: which of its calls and data accesses are the same one."""

import re
from bisect import bisect_right
from collections import Counter
from dataclasses import dataclass, field
from difflib import SequenceMatcher

from tools.Disasm.reader import Code, Instruction

REGISTER = re.compile(r"\b(?:r(?:[a-d]x|[sd]i|bp|\d+)|e(?:[a-d]x|[sd]i|bp)|r\d+d)\b")
SMALL_REGISTER = re.compile(r"\b(?:[a-d][lhx]|[sd]il?|bpl?|r\d+[bw])\b")
WIDE_REGISTER = re.compile(r"\bxmm\d+\b")
STACK = re.compile(r"\[rsp(?: [+-] \w+)?\]|\[rbp(?: [+-] \w+)?\]")
RIP = re.compile(r"\[rip [+-] \w+\]")
# a longer function is left to the ones that refer to the same thing in less code
LONGEST = 6000
# an instruction counts as aligned in a run of at least this many
RUN = 3


@dataclass(slots=True)
class Reference:
    """
    One instruction that names an address: a call, a jump out of the function or a rip-relative operand. `shape` is
    the instruction without the address.
    """

    index: int
    address: int
    target: int
    shape: str


@dataclass
class Body:
    """
    A function's instructions in the forms they are compared in: `plain` without addresses, `loose` without registers,
    stack offsets and constants too.
    """

    addresses: list[int]
    plain: list[str]
    loose: list[str]
    references: dict[int, Reference] = field(default_factory=dict)


def read(code: Code, start: int) -> Body:
    """
    Reads a function for comparing.
    """
    body = Body([], [], [])
    parts = code.pieces(start)
    for index, found in enumerate(code.function(start)):
        body.addresses.append(found.address)
        target = outside(found, parts)
        text = found.text()
        if found.branch is not None:
            text = f"{found.mnemonic} {'out' if target is not None else 'in'}"
        text = RIP.sub("[data]", STACK.sub("[stack]", text))
        body.plain.append(WIDE_REGISTER.sub("X", SMALL_REGISTER.sub("B", REGISTER.sub("R", text))))
        body.loose.append(re.sub(r"\b(?:0x[0-9a-f]+|\d+)\b", "#", body.plain[-1]))
        if target is not None:
            body.references[index] = Reference(index, found.address, target, body.plain[-1])
    return body


def outside(found: Instruction, parts: list[tuple[int, int]]) -> int | None:
    """
    The address an instruction names, None for one that names none or only a place in its own function.
    """
    target = found.branch if found.branch is not None else found.data
    if target is None or any(low <= target < high for low, high in parts):
        return None
    return target


@dataclass
class Alignment:
    """
    Which instruction of one build is which of the other. `sure` are the references of the first that no other
    reference of the second can stand for: between the nearest anchors around them both builds have the same
    references in the same order.
    """

    pairs: dict[int, int]
    sure: set[int]
    alike: float


def align(one: Body, two: Body, anchors: dict[int, int], back: dict[int, int]) -> Alignment:
    """
    Aligns two builds of a function: on instructions that are alike and name anchored things that are the same, then
    on their form alone in what is left. An anchor is a pair of addresses known to be the same thing.
    """

    def tokens(body: Body, mine: bool) -> list[str]:
        found = list(body.plain)
        for index, reference in body.references.items():
            known = anchors.get(reference.target) if mine else reference.target if reference.target in back else None
            found[index] += f" ={known:x}" if known is not None else " ?"
        return found

    left, right = tokens(one, True), tokens(two, False)
    pairs: dict[int, int] = {}
    blocks = SequenceMatcher(None, left, right, False).get_matching_blocks()
    same = sum(block.size for block in blocks)
    i = j = 0
    for block in blocks:
        for near in SequenceMatcher(None, one.loose[i : block.a], two.loose[j : block.b], False).get_matching_blocks():
            pairs.update((i + near.a + k, j + near.b + k) for k in range(near.size))
        pairs.update((block.a + k, block.b + k) for k in range(block.size))
        i, j = block.a + block.size, block.b + block.size
    fixed = [(-1, -1)]
    for a, b in sorted(pairs.items()):
        if (first := one.references.get(a)) and (second := two.references.get(b)) and anchors.get(first.target) == second.target:
            fixed.append((a, b))
    fixed.append((len(left), len(right)))
    starts = [a for a, _ in fixed]
    sure = set()
    short = min(len(left), len(right)) < 2 * RUN
    for a, b in pairs.items():
        if a not in one.references or b not in two.references:
            continue
        # one instruction that fits between others that don't is a coincidence
        before = next(k for k in range(RUN) if pairs.get(a - k - 1) != b - k - 1 or k == RUN - 1)
        after = next(k for k in range(RUN) if pairs.get(a + k + 1) != b + k + 1 or k == RUN - 1)
        if not short and before + after + 1 < RUN:
            continue
        at = bisect_right(starts, a) - 1
        if fixed[at][0] == a:
            sure.add(a)
            continue
        (low, under), (high, over) = fixed[at], fixed[at + 1]
        # an instruction between the same two anchors could be swapped only for one of the same shape
        shape = one.references[a].shape
        mine = [k for k, r in one.references.items() if low < k < high and r.shape == shape]
        theirs = [k for k, r in two.references.items() if under < k < over and r.shape == shape]
        if len(mine) == len(theirs) and mine.index(a) == (theirs.index(b) if b in theirs else -1):
            sure.add(a)
    return Alignment(pairs, sure, 2 * same / max(1, len(left) + len(right)))


def differences(one: Body, two: Body, found: Alignment) -> list[str]:
    """
    What two short functions do differently, their references left out: each side's instruction, "-" for none.
    """
    listed = [(one.plain[a], two.plain[b]) for a, b in sorted(found.pairs.items()) if one.plain[a] != two.plain[b]]
    listed += [(one.plain[a], "-") for a in range(len(one.plain)) if a not in found.pairs]
    taken = set(found.pairs.values())
    listed += [("-", two.plain[b]) for b in range(len(two.plain)) if b not in taken]
    return [f"{a} | {b}" for (a, b), _ in Counter(listed).items()]
