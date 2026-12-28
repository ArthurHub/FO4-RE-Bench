"""Whether two addresses of two exes are the same thing, by what refers to them: the evidence is the code around the
address, never what a header, a probe or the ledger says of it."""

import struct
from bisect import bisect_right
from collections import Counter, defaultdict
from dataclasses import dataclass, field

from tools.Disasm.reader import Code
from tools.IDMatch.exes import Exe
from tools.IDMatch.functions import LEAF_LIMIT, LIMIT, disassemble
from tools.IDMatch.match import SMALL, Matcher
from tools.ModREIndex.image import IMAGE_BASE
from tools.NeighbourCheck import align

# the functions that refer to something are compared with their twins until this many places decide, at most MOST_SOURCES
ENOUGH = 12
MOST_SOURCES = 60
# a pair of functions shorter than this may itself be a neighbour of the right one, so it needs evidence of its own
SHORT_SOURCE = 12
# something that more functions refer to says nothing about which of them this is
COMMON = 12
# this many functions on each side are the neighbours an address could be mistaken for
NEAR = 4
# how far into a global a member's access may be, when nothing names its start
SPAN = 0x200


@dataclass
class Votes:
    """
    What the exes say of one pair: `agree` and `other` count the places that lead to the stated VR address and to
    another one, by kind (reference, vtable, body, code). `twins` are the VR addresses the places lead to.
    """

    agree: Counter = field(default_factory=Counter)
    other: Counter = field(default_factory=Counter)
    twins: Counter = field(default_factory=Counter)
    notes: list[str] = field(default_factory=list)
    unsure: int = 0
    sources: int = 0

    def add(self, kind: str, same: bool, note: str = "") -> None:
        """
        Counts one place.
        """
        (self.agree if same else self.other)[kind] += 1
        if note and not same:
            self.notes.append(note)

    def verdict(self) -> str:
        """
        "confirmed", "wrong", "mixed" when places disagree, "open" when no place decides.
        """
        yes = self.agree["reference"] + self.agree["vtable"]
        no = self.other["reference"] + self.other["vtable"]
        if yes and no * 4 <= yes:
            return "mixed" if self.other["body"] > self.agree["body"] else "confirmed"
        if no and not yes:
            return "wrong"
        if yes or no:
            return "mixed"
        if self.agree["body"] and self.other["body"] * 4 <= self.agree["body"] or self.agree["code"] and not self.other["body"]:
            return "confirmed"
        return "wrong" if self.other["body"] and not self.agree["body"] else "mixed" if self.other["body"] else "open"


def whole(exe: Exe) -> Exe:
    """
    The exe with the functions only a pointer leads to, which its list leaves out: frameless ones in a vtable, and the
    initializers of globals.
    """
    more = set()
    for name, start, _, raw, size in exe.image.sections:
        if name in (".rdata", ".data"):
            data = exe.image.data[raw : raw + size // 8 * 8]
            more |= {value - IMAGE_BASE for (value,) in struct.iter_unpack("<Q", data) if 0 < value - IMAGE_BASE < LIMIT}
    more = {at for at in more if at not in exe.functions and exe.image.section(at) == ".text" and exe.image.function_at(at) in (None, at)}
    starts = sorted(more)
    ends = sorted(more | exe.functions.keys())
    for start in starts:
        after = bisect_right(ends, start)
        end = min(start + LEAF_LIMIT, ends[after] if after < len(ends) else start + LEAF_LIMIT)
        found = disassemble(exe.image, [(start, end)], True)
        if found.code:
            exe.functions[start] = found
    return Exe(exe.name, exe.image, exe.ids, exe.functions, exe.names, exe.labels, exe.vtables)


class Judge:
    """
    Compares addresses of a flat exe with VR's. `stated` are the addresses under audit, which are never evidence
    themselves: a row of neighbours that is wrong as a whole must not support itself.
    """

    def __init__(self, flat: Exe, vr: Exe, stated: list[tuple[int, int]]):
        self.flat, self.vr = flat, vr
        self.code = Code(flat), Code(vr)
        self.matcher = Matcher(flat, vr)
        for number in sorted(flat.ids.keys() & vr.ids.keys()):
            self.matcher.seed(flat.ids[number], vr.ids[number])
        self.matcher.seed_names()
        known = dict(self.matcher.data)
        self.matcher.spread()
        for a, b in self.matcher.pairs.items():
            if a in self.matcher.seeds or min(len(flat.functions[a].code), len(vr.functions[b].code)) >= SMALL:
                known[a] = b
        ours, theirs = {a for a, _ in stated}, {b for _, b in stated}
        self.anchors = {a: b for a, b in known.items() if a not in ours and b not in theirs}
        self.back = {b: a for a, b in self.anchors.items()}
        self.targets = self.reach(flat), self.reach(vr)
        self.places = self.slots(flat), self.slots(vr)
        self.bodies: dict[tuple[int, int], align.Body] = {}
        self.aligned: dict[tuple[int, int], align.Alignment | None] = {}
        self.short: dict[tuple[int, int], bool] = {}
        self.inner: dict[tuple[int, int], str] = {}

    @staticmethod
    def reach(exe: Exe) -> list[int]:
        """
        Every address some code refers to, in order.
        """
        return sorted(exe.readers.keys() | exe.callers.keys())

    @staticmethod
    def slots(exe: Exe) -> dict[int, list[tuple[str, int]]]:
        """
        The vtable slots each function is in, by the vtable's name.
        """
        found = defaultdict(list)
        for label, (rva, count) in exe.vtables.items():
            for slot in range(count):
                found[exe.image.pointer(rva + slot * 8)].append((label, slot))
        return found

    def body(self, side: int, start: int) -> align.Body:
        """
        A function's instructions, read once.
        """
        if (side, start) not in self.bodies:
            self.bodies[side, start] = align.read(self.code[side], start)
        return self.bodies[side, start]

    def alignment(self, a: int, b: int) -> align.Alignment | None:
        """
        How two functions align, None when they are too long or have too little in common.
        """
        if (a, b) not in self.aligned:
            found = None
            if max(len(self.flat.functions[a].code), len(self.vr.functions[b].code)) <= align.LONGEST:
                found = align.align(self.body(0, a), self.body(1, b), self.anchors, self.back)
                if found.alike < 0.25:
                    found = None
            self.aligned[a, b] = found
        return self.aligned[a, b]

    def sources(self, exe: Exe, targets: set[int]) -> list[int]:
        """
        The functions that refer to one of some addresses.
        """
        return list(dict.fromkeys(start for target in targets for start in (*exe.callers.get(target, ()), *exe.readers.get(target, ()))))

    def inside(self, side: int, start: int, end: int) -> set[int]:
        """
        The addresses in a range that code refers to.
        """
        found = self.targets[side]
        return set(found[bisect_right(found, start - 1) : bisect_right(found, end - 1)])

    def ends(self, exe: Exe, start: int) -> int:
        """
        Where a global ends at the latest: at the next address that has an ID.
        """
        if not hasattr(self, "starts"):
            self.starts = {}
        if exe.name not in self.starts:
            self.starts[exe.name] = sorted(exe.by_address)
        known = self.starts[exe.name]
        at = bisect_right(known, start)
        return min(start + SPAN, known[at] if at < len(known) else start + SPAN)

    def references(self, a: int, b: int, votes: Votes) -> None:
        """
        Follows what refers to either address in functions that both exes have: the same place of the other build must
        refer to the other address.
        """
        ranges = {a}, {b}
        if a not in self.flat.functions and not (self.sources(self.flat, {a}) and self.sources(self.vr, {b})):
            span = min(self.ends(self.flat, a) - a, self.ends(self.vr, b) - b)
            ranges = self.inside(0, a, a + span) | {a}, self.inside(1, b, b + span) | {b}
        pairs = []
        for first in self.sources(self.flat, ranges[0]):
            if (second := self.matcher.pairs.get(first)) is not None:
                pairs.append((first, second))
        for second in self.sources(self.vr, ranges[1]):
            if (first := self.matcher.back.get(second)) is not None and (first, second) not in pairs:
                pairs.append((first, second))
        good = [(f, s) for f, s in pairs if f != a and s != b and self.told(f, s)]
        good.sort(key=lambda pair: (self.matcher.similarity(*pair) < 0.9, len(self.flat.functions[pair[0]].code)))
        votes.sources = len(good)
        for first, second in good[:MOST_SOURCES]:
            if votes.agree["reference"] + votes.other["reference"] >= ENOUGH:
                break
            if (found := self.alignment(first, second)) is None:
                continue
            one, two = self.body(0, first), self.body(1, second)
            for i, j in found.pairs.items():
                x, y = one.references.get(i), two.references.get(j)
                if not x or not y or (x.target not in ranges[0] and y.target not in ranges[1]):
                    continue
                if i not in found.sure:
                    votes.unsure += 1
                    continue
                same = x.target - a == y.target - b
                if x.target in ranges[0] and a not in self.flat.functions or x.target == a:
                    votes.twins[y.target - (x.target - a)] += 1
                votes.add("reference", same, f"{x.address:#x} {x.shape} -> {x.target:#x} is {y.address:#x} -> {y.target:#x}")

    def told(self, a: int, b: int) -> bool:
        """
        Whether a pair of functions is the same one for sure: long enough to be told by its code, or a short one that names
        something of its own or whose own callers agree.
        """
        if a in self.matcher.seeds or min(len(self.flat.functions[a].code), len(self.vr.functions[b].code)) >= SHORT_SOURCE:
            return True
        if (a, b) not in self.short:
            self.short[a, b] = False
            one, two = self.flat.functions[a], self.vr.functions[b]
            own = {self.anchors.get(x) for x in (*one.calls[1::2], *one.reads[1::2]) if len(self.sources(self.flat, {x})) <= COMMON} - {None}
            votes = Votes()
            if not own & {*two.calls[1::2], *two.reads[1::2]}:
                self.references(a, b, votes)
                self.vtables(a, b, votes)
            self.short[a, b] = not votes.agree and not votes.other and bool(own & {*two.calls[1::2], *two.reads[1::2]}) or votes.verdict() == "confirmed"
        return self.short[a, b]

    def vtables(self, a: int, b: int, votes: Votes) -> None:
        """
        Compares the vtable slots of two functions, in the classes whose vtable is as long in both exes.
        """
        for label, slot in self.places[0].get(a, ())[:ENOUGH]:
            (_, count), (rva, other) = self.flat.vtables[label], self.vr.vtables.get(label, (0, 0))
            if count == other:
                there = self.vr.image.pointer(rva + slot * 8)
                votes.twins[there] += 1
                votes.add("vtable", there == b, f"slot {slot:#x} of {label} is {there:#x}")

    def bodies_agree(self, a: int, b: int, votes: Votes, deep: bool) -> None:
        """
        Compares what two functions refer to themselves. What many functions refer to doesn't tell neighbours apart.
        """
        one, two = self.body(0, a), self.body(1, b)
        if len(one.plain) > align.LONGEST or len(two.plain) > align.LONGEST:
            return
        found = align.align(one, two, self.anchors, self.back)
        at = self.vr.index(b)
        near = [start for start in self.vr.order[max(0, at - NEAR) : at + NEAR + 1] if start != b]
        shared = {target for start in near for some in (self.vr.functions[start].calls, self.vr.functions[start].reads) for target in some[1::2]}
        for i in sorted(found.sure):
            x, y = one.references[i], two.references[found.pairs[i]]
            if y.target in shared or self.crowded(x.target, y.target):
                continue
            if x.target in self.anchors or y.target in self.back:
                same = self.anchors.get(x.target) == y.target
            elif deep:
                if (x.target, y.target) not in self.inner:
                    self.inner[x.target, y.target] = self.judge(x.target, y.target, False).verdict()
                verdict = self.inner[x.target, y.target]
                if verdict not in ("confirmed", "wrong"):
                    continue
                same = verdict == "confirmed"
            else:
                continue
            votes.add("body", same, f"its {x.shape} -> {x.target:#x} is {y.target:#x}")
        # without a caller or a global of its own: the same constants and offsets, which no neighbour has, in the same place
        if one.plain == two.plain and self.matcher.places(b).count(a) == 2 and all(self.body(1, start).plain != two.plain for start in near):
            votes.add("code", True)

    def crowded(self, x: int, y: int) -> bool:
        """
        Whether many functions refer to a pair of addresses.
        """
        return len(self.sources(self.flat, {x})) > COMMON or len(self.sources(self.vr, {y})) > COMMON

    def judge(self, a: int, b: int, deep: bool = True) -> Votes:
        """
        Every place that says whether VR's `b` is the flat exe's `a`.
        """
        votes = Votes()
        self.references(a, b, votes)
        if a in self.flat.functions and b in self.vr.functions:
            self.vtables(a, b, votes)
            self.bodies_agree(a, b, votes, deep)
        return votes
