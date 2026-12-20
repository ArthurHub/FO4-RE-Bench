"""How a class of one exe became the same class of another: the new offset of each field, the new slot of each
virtual function. Both come from the functions IDMatch pairs, whose code is the same but for those numbers."""

import difflib
import hashlib
import pickle
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from pathlib import Path

from tools.IDMatch import match
from tools.IDMatch.functions import CACHE
from tools.VRLayoutCheck.binary import DEPTH, MAX_FOLLOWED, Binary


# a virtual function of fewer instructions does nothing a class could be told by
STUB = 5
# two functions that differ are read side by side where this many instructions in a row are the same
BLOCK = 6
# a pair less alike than this, or longer, isn't aligned
ALIKE, LONGEST = 0.6, 3000


@dataclass
class Shift:
    """
    One class in two exes. `fields` has for each offset the offsets it became, by how many functions say so, from
    functions whose code is the same; `loose` the same from functions that differ in places. `slots` is the new slot
    of each slot, per vtable, by the offset of the part it is for in the first exe.
    """

    name: str
    fields: dict[int, Counter] = field(default_factory=dict)
    loose: dict[int, Counter] = field(default_factory=dict)
    slots: dict[int, dict[int, int]] = field(default_factory=dict)

    def moved(self, offset: int) -> int | None:
        """
        Where a field went: what most functions say, None when none uses it or they are split.
        """
        votes = self.fields.get(offset)
        if not votes:
            return None
        best, count = votes.most_common(1)[0]
        return best if count * 3 >= sum(votes.values()) * 2 else None

    def steps(self) -> list[tuple[int, int]]:
        """
        Where the distance between the two layouts changes: the first offset known to have each new distance.
        """
        found, last = [], 0
        for offset in sorted(self.fields):
            there = self.moved(offset)
            if there is not None and there - offset != last:
                last = there - offset
                found.append((offset, last))
        return found


def fill(fixed: dict[int, int], lengths: tuple[int, int] | None) -> dict[int, int]:
    """
    The new slot of each slot of a vtable, from the ones that are known: what stands between two of them, or behind
    the last one when the vtables' lengths are given, moves along when both sides have as many.
    """
    found = dict(fixed)
    ends = [(-1, -1), *sorted(fixed.items()), *([lengths] if lengths else [])]
    for (i, j), (k, l) in zip(ends, ends[1:]):
        if k - i == l - j:
            found.update((i + n, j + n) for n in range(1, k - i))
    return found


class Pairs:
    """
    The functions of two exes that IDMatch pairs, kept in the cache, and the shifts they show.
    """

    def __init__(self, a: Binary, b: Binary):
        self.a, self.b = a, b
        self.pairs, self.back = self.read()
        self.sides: dict[tuple[int, int], dict[int, int] | None] = {}
        self.known: dict[str, dict[int, dict[int, int]]] = {}

    def read(self) -> tuple[dict[int, int], dict[int, int]]:
        """
        The pairs from the cache, or from a run of the matcher.
        """
        code = b"".join((Path(match.__file__).parent / name).read_bytes() for name in ("match.py", "exes.py", "functions.py"))
        key = (hashlib.blake2b(code).hexdigest(), len(self.a.exe.ids), len(self.b.exe.ids))
        kept = CACHE / f"pairs-{self.a.exe.name}-{self.b.exe.name}.pickle"
        if kept.is_file():
            with kept.open("rb") as file:
                if pickle.load(file) == key:
                    return pickle.load(file)
        matcher = match.matched(self.a.exe, self.b.exe)
        with kept.open("wb") as file:
            pickle.dump(key, file)
            pickle.dump((matcher.pairs, matcher.back), file, protocol=5)
        return matcher.pairs, matcher.back

    def side_by_side(self, x: int, y: int) -> dict[int, int] | None:
        """
        Which instruction of a function is which of its twin: None when all are the same in the same order, else the
        ones in blocks both have. Empty for two that are too different.
        """
        if (x, y) not in self.sides:
            one, two = self.a.exe.functions[x].code, self.b.exe.functions[y].code
            found: dict[int, int] | None = {}
            if one == two:
                found = None
            elif max(len(one), len(two)) <= LONGEST and 2 * match.common(one, two) >= ALIKE * (len(one) + len(two)):
                blocks = difflib.SequenceMatcher(None, one, two, autojunk=False).get_matching_blocks()
                found = {i + n: j + n for i, j, size in blocks if size >= BLOCK for n in range(size)}
            self.sides[x, y] = found
        return self.sides[x, y]

    def paired_slots(self, name: str) -> dict[int, dict[int, int]]:
        """
        The slots of a class's vtables whose functions are paired, with their new slots, by the offset of the part.
        None for a class one exe lacks.
        """
        if name not in self.known:
            both = name in self.a.classes and name in self.b.classes
            self.known[name] = {offset: self.fixed(name, offset, other) for offset, other in (self.parts(name) if both else ())}
        return self.known[name]

    def lengths(self, name: str) -> dict[int, tuple[int, int]]:
        """
        How many slots each vtable of a class has in either exe, by the offset of the part.
        """
        if name not in self.a.classes or name not in self.b.classes:
            return {}
        return {offset: (self.a.classes[name].tables[offset][1], self.b.classes[name].tables[other][1]) for offset, other in self.parts(name)}

    def fixed(self, name: str, offset: int, other: int) -> dict[int, int]:
        """
        The slots of one vtable whose functions are paired, in order.
        """
        first = [self.a.slot(name, offset, slot) for slot in range(self.a.classes[name].tables[offset][1])]
        second = [self.b.slot(name, other, slot) for slot in range(self.b.classes[name].tables[other][1])]
        counts = Counter(first), Counter(second)
        fixed, last = {}, -1
        for slot, function in enumerate(first):
            twin = self.pairs.get(function)
            # a stub, or a function that fills several slots, says nothing about which is which
            if twin is not None and len(self.a.exe.functions[function].code) >= STUB and counts[0][function] == counts[1][twin] == 1 and (there := second.index(twin)) > last:
                fixed[slot] = last = there
        return fixed

    def shift(self, name: str, more: dict[int, int] | None = None) -> Shift:
        """
        One class in both exes. `more` adds functions of the first exe that get an object of it as their first
        argument, such as the library's bound members.
        """
        found = Shift(name)
        votes: dict[int, Counter] = defaultdict(Counter)
        loose: dict[int, Counter] = defaultdict(Counter)
        one, two = self.a.classes.get(name), self.b.classes.get(name)
        roots = []
        if one and two:
            parts, twins, lengths = dict(self.parts(name)), {}, self.lengths(name)
            for offset, other in parts.items():
                found.slots[offset] = fill(self.paired_slots(name)[offset], lengths[offset])
                for slot, there in found.slots[offset].items():
                    # one slot of one class is one function, however little the two look alike
                    twins[self.a.slot(name, offset, slot), offset] = self.b.slot(name, other, there)
            roots = [(x, offset, parts[offset], self.pairs.get(x) or twins.get((x, offset))) for x, offset in self.a.roots(name) if offset in parts]
        roots += [(function, offset, offset, self.pairs.get(function)) for function, offset in (more or {}).items()]
        for x, offset, other, y in roots:
            if y is not None:
                self.follow(x, y, offset, other, votes, loose)
        found.fields, found.loose = dict(votes), dict(loose)
        return found

    def parts(self, name: str) -> list[tuple[int, int]]:
        """
        The parts of an object that have a vtable, in both exes: they stand in the same order.
        """
        first, second = sorted(self.a.classes[name].tables), sorted(self.b.classes[name].tables)
        if len(first) == len(second):
            return list(zip(first, second))
        named = [dict((offset, base) for base, offset in reversed(side.classes[name].bases)) for side in (self.a, self.b)]
        return [(x, y) for x in first for y in second if named[0].get(x) == named[1].get(y)]

    def follow(self, function: int, twin: int, offset: int, other: int, votes: dict[int, Counter], loose: dict[int, Counter]) -> None:
        """
        Reads a function and its twin side by side, and the ones they hand the object to at the same place.
        """
        todo, seen = [(function, twin, offset, other, 0, DEPTH)], set()
        while todo:
            x, y, base, there, which, left = todo.pop()
            if (x, base, which) in seen or x not in self.a.flows or y not in self.b.flows:
                continue
            seen.add((x, base, which))
            places = self.side_by_side(x, y)
            one, two = self.a.flows[x], self.b.flows[y]
            same = places is None
            by_place: dict[tuple, set[int]] = defaultdict(set)
            for who, at, width, kind, index in two.accesses:
                if who == which:
                    by_place[index, width, kind].add(at)
            found = set()
            for who, at, width, kind, index in one.accesses:
                if who == which and len(ats := by_place.get((index if same else places.get(index), width, kind), ())) == 1:
                    found.add((at, next(iter(ats))))
            for p, q in found:
                if base + p >= 0:
                    (votes if same else loose)[base + p][there + q] += 1
            if not left:
                continue
            calls = {index: (callee, known) for callee, index, known in two.calls}
            for callee, index, known in one.calls:
                callee_there, known_there = calls.get(index if same else places.get(index), (None, {}))
                if callee_there is None or self.pairs.get(callee) != callee_there or self.a.receivers[callee] > MAX_FOLLOWED:
                    continue
                for position, register in enumerate(("rcx", "rdx", "r8", "r9")):
                    p, q = known.get(register), known_there.get(register)
                    if p and q and p[0] == q[0] == "p" and p[1] == q[1] == which:
                        todo.append((callee, callee_there, base + p[2], there + q[2], position, left - 1))
