"""Pairs the functions of two exes, spreading from what both name alike along calls, shared data and neighbours.

It starts from strings, vtables and the Address Library IDs both exes have, never from FO4-CommonLib's pairs: what it
finds is evidence about them.
"""

from collections import Counter, defaultdict, deque
from dataclasses import dataclass, field

from tools.IDMatch.exes import Exe

# a list of more than this many on one side is not aligned: too many ways, and too little meaning
MAX_GAP = 12
# data that more functions read, or a callee that more functions call, says little about which of them is which
MAX_READERS = 4
MAX_CALLERS = 6
# a function of fewer instructions is too like others to be told by its code
SMALL = 20


def common(a: str, b: str) -> int:
    """
    The length of the longest common subsequence of two functions' mnemonics, 64 columns at a time (Hyyrö's
    bit-parallel method, on Python's long integers).
    """
    if len(a) < len(b):
        a, b = b, a
    places: dict[str, int] = {}
    for i, char in enumerate(b):
        places[char] = places.get(char, 0) | 1 << i
    full = rows = (1 << len(b)) - 1
    for char in a:
        if place := places.get(char):
            hit = rows & place
            rows = (rows + hit | rows - hit) & full
    return len(b) - rows.bit_count()


@dataclass
class Evidence:
    """
    Why two functions are taken for the same: how alike their code is, and each thing that points from one to the
    other, by kind: caller, callee, data, place, vtable.
    """

    similarity: float
    votes: dict[str, set] = field(default_factory=lambda: defaultdict(set))

    def count(self) -> int:
        return sum(len(some) for some in self.votes.values())


class Matcher:
    """
    Pairs of functions and of data between exe `a` and exe `b`. `pairs` goes from a to b, `back` from b to a.
    """

    def __init__(self, a: Exe, b: Exe):
        self.a, self.b = a, b
        self.pairs: dict[int, int] = {}
        self.back: dict[int, int] = {}
        self.data: dict[int, int] = {}
        self.data_back: dict[int, int] = {}
        self.seeds: set[int] = set()
        self.proposals: dict[tuple[int, int], Evidence] = {}
        self.rivals_a: dict[int, set[int]] = defaultdict(set)
        self.rivals_b: dict[int, set[int]] = defaultdict(set)
        self.queue: deque[int] = deque()
        self.alike: dict[tuple[int, int], float] = {}
        # the gaps between neighbours already looked at
        self.gaps: set[tuple[int, int, int, int]] = set()
        self.data_votes: dict[int, dict[int, set[int]]] = defaultdict(lambda: defaultdict(set))

    def similarity(self, a: int, b: int) -> float:
        """
        How alike two functions' code is: 1 for the same mnemonics in the same order, 0 for nothing in common.
        """
        key = (a, b)
        if key not in self.alike:
            first, second = self.a.functions[a].code, self.b.functions[b].code
            if first == second:
                value = 1.0
            elif 2 * min(len(first), len(second)) < 0.5 * (len(first) + len(second)):
                value = 0.0
            else:
                value = 2 * common(first, second) / (len(first) + len(second))
            self.alike[key] = value
        return self.alike[key]

    def seed(self, a: int, b: int) -> None:
        """
        Takes a known pair as it is, of functions or of data.
        """
        if a in self.a.functions and b in self.b.functions:
            if a not in self.pairs and b not in self.back:
                self.seeds.add(a)
                self.accept(a, b)
        elif a not in self.data and b not in self.data_back:
            self.data[a], self.data_back[b] = b, a

    def seed_names(self) -> None:
        """
        Pairs the data both exes have under one name, and the slots of the vtables of equal length.
        """
        named = {name: rva for rva, name in self.b.names.items()}
        counts = Counter(self.a.names.values()), Counter(self.b.names.values())
        for rva, name in self.a.names.items():
            if name in named and counts[0][name] == counts[1][name] == 1:
                self.seed(rva, named[name])

    def accept(self, a: int, b: int) -> None:
        self.pairs[a], self.back[b] = b, a
        self.queue.append(a)

    def vote(self, a: int, b: int, kind: str, why: object) -> None:
        """
        Notes one more thing that pairs two functions, and takes the pair when that is enough.
        """
        if a in self.pairs or b in self.back or a not in self.a.functions or b not in self.b.functions:
            return
        found = self.proposals.get((a, b))
        if found is None:
            found = self.proposals[a, b] = Evidence(self.similarity(a, b))
            self.rivals_a[a].add(b)
            self.rivals_b[b].add(a)
        found.votes[kind].add(why)
        if self.enough(a, b, found):
            self.accept(a, b)

    def enough(self, a: int, b: int, found: Evidence) -> bool:
        """
        Whether a pair is safe to spread from: alike, pointed at often enough for its size, and ahead of its rivals.
        """
        length = min(len(self.a.functions[a].code), len(self.b.functions[b].code))
        count, alike = found.count(), found.similarity
        if length < 8:
            good = alike == 1 and count >= 3
        elif length < 20:
            good = alike >= 0.95 and count >= 2 or alike >= 0.75 and count >= 4
        else:
            good = alike >= 0.95 or alike >= 0.7 and count >= 2 or alike >= 0.5 and count >= 4
        if not good:
            return False
        others = [self.proposals[a, other] for other in self.rivals_a[a] if other != b and other not in self.back]
        others += [self.proposals[other, b] for other in self.rivals_b[b] if other != a and other not in self.pairs]
        return all(other.count() < count or other.similarity < alike - 0.1 for other in others)

    def align(self, first: list[int], second: list[int], known: dict[int, int]) -> list[tuple[int, int]]:
        """
        Pairs two ordered lists: the known pairs in both are fixed points, and what stands between two of them is
        paired in order, the most alike first where the counts differ.
        """
        places = defaultdict(list)
        for i, item in enumerate(second):
            places[item].append(i)
        fixed, last = [(-1, -1)], -1
        for i, item in enumerate(first):
            if item in known and (there := next((j for j in places.get(known[item], ()) if j > last), None)) is not None:
                fixed.append((i, there))
                last = there
        fixed.append((len(first), len(second)))
        found = []
        for (i, j), (k, l) in zip(fixed, fixed[1:]):
            left = [item for item in first[i + 1 : k]]
            right = [item for item in second[j + 1 : l]]
            if not left or not right or len(left) > MAX_GAP or len(right) > MAX_GAP:
                continue
            found += list(zip(left, right)) if len(left) == len(right) else self.best_order(left, right)
        return found

    def best_order(self, left: list[int], right: list[int]) -> list[tuple[int, int]]:
        """
        The pairing of two short lists that keeps their order and makes the pairs most alike in all.
        """
        score = [[0.0] * (len(right) + 1) for _ in range(len(left) + 1)]
        for i in range(len(left) - 1, -1, -1):
            for j in range(len(right) - 1, -1, -1):
                alike = self.similarity(left[i], right[j]) if left[i] in self.a.functions and right[j] in self.b.functions else 0
                score[i][j] = max(score[i + 1][j], score[i][j + 1], score[i + 1][j + 1] + (alike if alike >= 0.6 else 0))
        i = j = 0
        found = []
        while i < len(left) and j < len(right):
            if score[i][j] == score[i + 1][j]:
                i += 1
            elif score[i][j] == score[i][j + 1]:
                j += 1
            else:
                found.append((left[i], right[j]))
                i, j = i + 1, j + 1
        return found

    def spread(self) -> None:
        """
        Follows every pair to its callees, data and callers, then fills the gaps between neighbours, until nothing new.
        """
        self.shared_data()
        self.slots()
        while True:
            before = len(self.pairs)
            while self.queue:
                self.follow(self.queue.popleft())
            self.neighbours()
            if len(self.pairs) == before:
                self.settle()
            if len(self.pairs) == before:
                return

    def settle(self) -> None:
        """
        Takes the proposals the pairs around them agree on, though their code is too different to spread from alone.
        """
        good = defaultdict(list)
        for a, b in self.proposals:
            if a not in self.pairs and b not in self.back and self.passes(a, b):
                good[b].append(a)
        taken = Counter(some[0] for some in good.values() if len(some) == 1)
        for b, some in good.items():
            if len(some) == 1 and taken[some[0]] == 1:
                self.accept(some[0], b)

    def follow(self, a: int) -> None:
        """
        What one pair says about others.
        """
        b = self.pairs[a]
        one, two = self.a.functions[a], self.b.functions[b]
        for x, y in self.align(list(one.calls[1::2]), list(two.calls[1::2]), self.pairs):
            self.vote(x, y, "caller", a)
        for x, y in self.align(list(one.reads[1::2]), list(two.reads[1::2]), self.data):
            if x not in self.data and y not in self.data_back and self.a.image.section(x) == self.b.image.section(y):
                self.data_votes[x][y].add(a)
                if self.data_enough(x, y, a, b):
                    self.data[x], self.data_back[y] = y, x
                    self.read_by(x, y)
        callers = self.a.callers.get(a, ()), self.b.callers.get(b, ())
        if len(callers[0]) <= MAX_CALLERS and len(callers[1]) <= MAX_CALLERS:
            self.cross(callers[0], callers[1], "callee", a)

    def data_enough(self, x: int, y: int, a: int, b: int) -> bool:
        """
        Whether two addresses are the same data: read at the same place by two functions that are almost identical,
        or by two pairs of functions, with no pair that reads something else there.
        """
        if len(self.data_votes[x]) > 1:
            return False
        one, two = self.a.functions[a], self.b.functions[b]
        return len(one.reads) == len(two.reads) and self.similarity(a, b) >= 0.95 or len(self.data_votes[x][y]) >= 2

    def cross(self, first: list[int], second: list[int], kind: str, why: object) -> None:
        """
        Votes for every pair of two short lists that is alike at all, and for the one pair of two single ones.
        """
        only = len(first) == len(second) == 1
        for x in first:
            for y in second:
                if x not in self.pairs and y not in self.back and (only or self.similarity(x, y) >= 0.5):
                    self.vote(x, y, kind, why)

    def read_by(self, x: int, y: int) -> None:
        """
        What a pair of data says about the functions that read it.
        """
        readers = self.a.readers.get(x, ()), self.b.readers.get(y, ())
        if 0 < len(readers[0]) <= MAX_READERS and 0 < len(readers[1]) <= MAX_READERS:
            self.cross(readers[0], readers[1], "data", x)

    def shared_data(self) -> None:
        for x, y in list(self.data.items()):
            self.read_by(x, y)

    def slots(self) -> None:
        """
        Pairs the functions in the same slot of the same class's vtable, when both vtables have as many slots.
        """
        for label, (x, count) in self.a.vtables.items():
            y, other = self.b.vtables.get(label, (0, 0))
            if count == other:
                for slot in range(count):
                    self.vote(self.a.image.pointer(x + slot * 8), self.b.image.pointer(y + slot * 8), "vtable", f"{label} {slot:#x}")

    def neighbours(self) -> None:
        """
        Pairs the functions between two neighbouring pairs that stand in the same order in both exes.
        """
        order_a, order_b = self.a.order, self.b.order
        last = None
        for i, a in enumerate(order_a):
            if a not in self.pairs:
                continue
            j = self.b.index(self.pairs[a])
            if last is not None:
                k, l = last
                if 1 < i - k <= MAX_GAP and 1 < j - l <= MAX_GAP and (k, i, l, j) not in self.gaps:
                    self.gaps.add((k, i, l, j))
                    left, right = order_a[k + 1 : i], order_b[l + 1 : j]
                    for x, y in list(zip(left, right)) if len(left) == len(right) else self.best_order(left, right):
                        self.vote(x, y, "place", order_a[k])
            last = (i, j)

    def support(self, a: int, b: int) -> dict[str, tuple[int, int]]:
        """
        How the finished pairs around two functions fit their being the same one, by kind: how many agree, of how
        many that could. `callee` and `caller` are paired functions, `data` paired data, `place` the nearest paired
        neighbours at the same distance on each side, `vtable` the shared vtable slots.
        """
        one, two = self.a.functions[a], self.b.functions[b]
        found = {}
        for kind, mine, theirs, back in (
            ("callee", set(one.calls[1::2]), set(two.calls[1::2]), self.back),
            ("caller", set(self.a.callers.get(a, ())), set(self.b.callers.get(b, ())), self.back),
            ("data", set(one.reads[1::2]), set(two.reads[1::2]), self.data_back),
        ):
            paired = [back[item] for item in theirs if item in back and back[item] != a]
            found[kind] = (sum(item in mine for item in paired), len(paired))
        places = self.places(b)
        found["place"] = (places.count(a), len(places))
        proposal = self.proposals.get((a, b))
        slots = len(proposal.votes["vtable"]) if proposal and "vtable" in proposal.votes else 0
        found["vtable"] = (slots, slots)
        return found

    def places(self, b: int) -> list[int]:
        """
        The functions of exe a that stand where b does, counted from the nearest paired neighbour on each side.
        """
        j, found = self.b.index(b), []
        for step in (-1, 1):
            for k in range(1, MAX_GAP):
                if not 0 <= j + step * k < len(self.b.order):
                    break
                if (near := self.back.get(self.b.order[j + step * k])) is not None:
                    i = self.a.index(near) - step * k
                    found.append(self.a.order[i] if 0 <= i < len(self.a.order) else -1)
                    break
        return found

    def swallowed(self, a: int, b: int) -> bool:
        """
        Whether b may be a wrapper of exe a that one compiler put its callee `a` into: then b looks like the callee,
        but stands where a function that calls it does.
        """
        places = self.places(b)
        wrapper = places[0] if len(places) == 2 and places[0] == places[1] else None
        return wrapper not in (None, a, -1) and a in self.a.functions[wrapper].calls[1::2]

    def passes(self, a: int, b: int) -> bool:
        """
        The acceptance gate. The kinds of support that agree must outnumber what the code leaves open: one kind when
        the code is alike, two when it is similar, three when it isn't, and no kind may mostly disagree. A function
        of less than SMALL instructions looks like many others, so its callers or its vtable slot must agree.
        """
        found = self.support(a, b)
        counted = [found[kind] for kind in ("callee", "caller", "data")]
        if any(total >= 3 and agreed / total < 0.5 or total == 2 and not agreed for agreed, total in counted) or self.swallowed(a, b):
            return False
        if found["caller"][1] and not found["caller"][0] and not found["place"][0] and not found["vtable"][0]:
            # what it does fits and where it is doesn't: another instance of one template
            return False
        kinds = {kind for kind in ("callee", "caller", "data") if found[kind][1] and found[kind][0] / found[kind][1] >= 0.6}
        kinds |= {"place"} if found["place"][0] == 2 else set()
        kinds |= {"vtable"} if found["vtable"][0] else set()
        if min(len(self.a.functions[a].code), len(self.b.functions[b].code)) < SMALL and not kinds & {"caller", "vtable"}:
            return False
        alike = self.similarity(a, b)
        return len(kinds) >= (1 if alike >= 0.9 else 2 if alike >= 0.6 else 3)

    def candidates(self, b: int) -> list[int]:
        """
        The functions of exe a that may be b's: its pair first, then the others something points to, best supported
        first.
        """
        others = [a for a in self.rivals_b.get(b, ()) if a != self.back.get(b)]
        others.sort(key=lambda a: (-sum(agreed for agreed, _ in self.support(a, b).values()), -self.similarity(a, b), a))
        return ([self.back[b]] if b in self.back else []) + others

    def twin(self, b: int) -> int | None:
        """
        The one thing of exe a that is exe b's `b` by the gate: a function, or data. None when it takes a person.
        """
        if b not in self.b.functions:
            return self.data_back.get(b)
        good = [a for a in self.candidates(b) if self.passes(a, b)]
        return good[0] if len(good) == 1 or good and good[0] == self.back.get(b) else None

    def judge(self, a: int, b: int) -> str:
        """
        Whether two addresses are the same thing: "same", "different" when b's twin is another or what is around them
        mostly disagrees, "open" when nothing proves either.
        """
        if (self.a.image.section(a) == ".text") != (self.b.image.section(b) == ".text"):
            return "different"
        if (a in self.a.functions) != (b in self.b.functions):
            return "open"
        names = self.a.labels.get(a), self.b.labels.get(b)
        if None not in names and names[0].partition("+")[0] != names[1].partition("+")[0]:
            return "different"
        if None not in names and names[0] == names[1]:
            return "same"
        twin = self.twin(b)
        if twin is not None:
            return "same" if twin == a else "different"
        if a not in self.a.functions:
            return "different" if a in self.data else "open"
        if self.passes(a, b):
            return "same"
        # inlining changes what a function calls and reads, not who calls it, its slot or its place
        found = self.support(a, b)
        (callers, asked), elsewhere = found["caller"], not found["place"][0] and not found["vtable"][0]
        agreed, total = (sum(column) for column in zip(*(found[kind] for kind in ("callee", "caller", "data"))))
        apart = asked >= 3 and not callers or total >= 4 and agreed / total < 0.25 and callers * 5 <= asked
        return "different" if elsewhere and apart else "open"


def matched(a: Exe, b: Exe, hold_out: set[int] = frozenset()) -> Matcher:
    """
    A finished matcher of two exes. The IDs both libraries have are seeds, but for the held out ones: up to NG the
    libraries keep an ID only for the same thing, and the VR library is made of OG's IDs.
    """
    matcher = Matcher(a, b)
    for number in sorted(a.ids.keys() & b.ids.keys() - hold_out):
        matcher.seed(a.ids[number], b.ids[number])
    matcher.seed_names()
    matcher.spread()
    return matcher
