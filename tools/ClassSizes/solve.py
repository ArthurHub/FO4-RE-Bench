"""Puts the four exes' evidence together: a class's size on each, and what proves it."""

from dataclasses import dataclass

from tools.ClassSizes import stack
from tools.ClassSizes.evidence import Exe, Spans

NAMES = {"og": "1.10.163", "ng": "1.10.984", "ae": "1.11.240", "vr": "VR 1.2.72"}
# whose size may stand for whose, nearest first
NEAR = {"og": ("vr", "ng", "ae"), "vr": ("og", "ng", "ae"), "ng": ("ae", "og", "vr"), "ae": ("ng", "og", "vr")}
# a frame can keep this much unused behind an object: holes for the next one's alignment, and places it no longer needs
SLACK = 0x20
# rules that lean on what lies next to an object, not on what the game says of it
WEAK = frozenset(("stack", "global", "bound", "heirs"))


@dataclass(frozen=True)
class Size:
    """
    A class's size on one exe. `rule` is what proves it, `why` the facts in words.
    """

    size: int
    rule: str
    why: str


def end(spans: Spans) -> int:
    """
    The end of the last byte touched.
    """
    return max((offset + width for offset, width in spans.items()), default=0)


def covered(spans: Spans) -> list[tuple[int, int]]:
    """
    The touched bytes as separate stretches: two compilers may read one member whole or in halves.
    """
    out: list[tuple[int, int]] = []
    for offset, width in sorted(spans.items()):
        if out and offset <= out[-1][1]:
            out[-1] = (out[-1][0], max(out[-1][1], offset + width))
        else:
            out.append((offset, offset + width))
    return out


def rounded(size: int) -> int:
    """
    A size with the padding a class that holds a pointer gets.
    """
    return size + 7 & ~7


class Solver:
    """
    The sizes of the classes asked for. What one pass finds counts for the classes built on it in the next.
    """

    def __init__(self, exes: dict[str, Exe]):
        self.exes = exes
        self.data = {name: stack.Globals(exe.binary) for name, exe in exes.items()}
        self.found: dict[str, dict[str, Size]] = {name: {} for name in exes}
        self.spans: dict[tuple[str, str], Spans] = {}
        self.kept: dict[tuple[str, str], list[tuple[int, stack.Frame]]] = {}
        self.children: dict[str, dict[str, set[tuple[str, int]]]] = {}
        # strongest first
        self.rules = (self.stated, self.heaped, self.carried, self.framed, self.static, self.heirs)
        for name, exe in exes.items():
            under = self.children[name] = {}
            for node in exe.nodes.values():
                for base, offset in node.bases:
                    under.setdefault(base, set()).add((node.name, offset))

    def touched(self, exe: str, name: str) -> Spans:
        """
        What the class's code touches on one exe, kept.
        """
        key = (exe, name)
        if key not in self.spans:
            self.spans[key] = self.exes[exe].own_spans(name)
        return self.spans[key]

    def stated(self, exe: str, name: str) -> Size | None:
        """
        A size the exe states: freed, allocated, or the distance to the next base.
        """
        found = self.exes[exe].read(name)
        if found.deleted:
            return Size(found.deleted, "delete", f"its deleting destructor frees {found.deleted:#x} bytes")
        if found.allocated and len(found.allocated) == 1:
            size, times = next(iter(found.allocated.items()))
            if end(found.spans) <= size:
                return Size(size, "allocation", f"allocated with {size:#x} bytes, {times} times")
        if self.inside(exe, name):
            return Size(1, "empty", self.inside(exe, name))
        if len(found.gaps) == 1:
            distance, wholes = next(iter(found.gaps.items()))
            if distance == 0:
                return Size(1, "empty", f"the base behind it in {len(wholes)} classes is at the same place, so it holds nothing")
            if distance - 8 < end(found.spans) <= distance or name in self.exes[exe].binary.classes:
                return Size(distance, "gap", f"the base behind it in {len(wholes)} classes starts {distance:#x} further on")
            return Size(distance, "gap", f"the base behind it in {len(wholes)} classes starts {distance:#x} further on, so at most 7 bytes less")
        return None

    def inside(self, exe: str, name: str) -> str:
        """
        Why the class is empty: a class built on it ends where it starts.
        """
        for whole, offset in sorted(self.children[exe].get(name, ())):
            size = self.found[exe].get(whole)
            if size and size.size == offset:
                return f"{plain(whole)} has its base at {offset:#x} and is {offset:#x} bytes ({size.rule}), so the base holds nothing"
        return ""

    def carried(self, exe: str, name: str) -> Size | None:
        """
        Another exe's size, where this one's code shows the same class: it reaches the last 8 bytes, or it touches the
        same places and nothing else.
        """
        here = self.touched(exe, name)
        for other in NEAR[exe]:
            size = self.found.get(other, {}).get(name)
            if not size or not here or size.rule in ("same", "reach") and {exe, other} != {"og", "vr"}:
                continue
            if size.size - 8 < end(here) <= size.size:
                return Size(size.size, "reach", f"its code reaches {end(here):#x}, and it is {size.size:#x} bytes on {NAMES[other]} ({size.rule})")
            there = self.touched(other, name)
            if covered(here) == covered(there) and end(here) <= size.size:
                child = self.child(exe, other, name, size.size)
                more = f"; {child} has its own first member at the same place on both" if child else ""
                return Size(size.size, "same", f"its code touches the same places as on {NAMES[other]}, where it is {size.size:#x} bytes ({size.rule}){more}")
            if any(self.data[exe].behind(address, end(here)) == (size.size, True) for address in self.data[exe].made(name)):
                return Size(size.size, "bound", f"a global one ends at {size.size:#x} at the latest, its size on {NAMES[other]} ({size.rule})")
        return None

    def child(self, exe: str, other: str, name: str, size: int) -> str:
        """
        A class built on it whose own members start at the same place on both exes: a base of another size moves them.
        """
        for whole, offset in sorted(self.children[exe].get(name, set()) & self.children[other].get(name, set())):
            starts = [min((at for at in self.touched(side, whole) if at >= offset + size), default=None) for side in (exe, other)]
            if starts[0] is not None and starts[0] == starts[1]:
                return plain(whole)
        return ""

    def heaped(self, exe: str, name: str) -> Size | None:
        """
        The size a class asks its own heap for, as Scaleform's and the Bethesda.net library's do.
        """
        reach = end(self.touched(exe, name))
        sizes = stack.heaped(self.exes[exe].binary, name, max(reach, 8)) if name in self.exes[exe].binary.classes else {}
        if len(sizes) != 1:
            return None
        size, function = next(iter(sizes.items()))
        return Size(size, "heap", f"{function:#x} asks a heap for {size:#x} bytes and makes one there; its code reaches {reach:#x}")

    def framed(self, exe: str, name: str) -> Size | None:
        """
        The size of a class its callers build on their stack: up to where its code reaches, when the frame keeps something
        else right behind that.
        """
        reach = end(self.touched(exe, name))
        if not reach or "?$" in name:
            return None
        frames = self.frames(exe, name)
        size, places = rounded(reach), [found for start, frame in frames if (found := stack.behind(frame, start, reach))]
        nearest = min((place for place in places if place[1] != "w"), default=None)
        if nearest and (nearest[0] == size or nearest[0] <= size + SLACK and not any(kind == "w" and at < nearest[0] for at, kind in places)):
            return Size(size, "stack", f"its code reaches {reach:#x}, and where it is built on the stack something else starts {nearest[0]:#x} behind its start ({nearest[1]})")
        for other in NEAR[exe]:
            known = self.found.get(other, {}).get(name)
            if known and known.rule == "stack" and known.size >= reach:
                filled = [{stack.filled(frame, start, known.size) for start, frame in self.frames(side, name)} for side in (exe, other)]
                if filled[0] and filled[0] & filled[1]:
                    return Size(known.size, "stack", f"where it is built on the stack the same places are filled as on {NAMES[other]}, where it is {known.size:#x} bytes")
        return None

    def frames(self, exe: str, name: str) -> list[tuple[int, stack.Frame]]:
        """
        Where the class is built on a stack, kept: the object's start and the frame.
        """
        key = (exe, name)
        if key not in self.kept:
            self.kept[key] = [(start, frame) for _, start, frame in stack.sites(self.exes[exe].binary, name)]
        return self.kept[key]

    def static(self, exe: str, name: str) -> Size | None:
        """
        The size of a class with a global object: up to where its code reaches, when another object is right behind that.
        """
        reach = end(self.touched(exe, name))
        if reach and "?$" not in name:
            for address in self.data[exe].made(name):
                if self.data[exe].behind(address, reach) == (rounded(reach), True):
                    return Size(rounded(reach), "global", f"its code reaches {reach:#x}, and right behind the global one another object starts")
        return None

    def heirs(self, exe: str, name: str) -> Size | None:
        """
        The size of a class others are built on: up to where its code reaches, when two of them use the place behind that
        for members of different widths, so it is their own.
        """
        reach = end(self.touched(exe, name))
        if not reach or "?$" in name:
            return None
        size, widths = rounded(reach), {}
        for whole, offset in sorted(self.children[exe].get(name, ())):
            if whole in self.exes[exe].binary.classes and (width := self.touched(exe, whole).get(offset + size)):
                widths.setdefault(width, whole)
        if len(widths) < 2:
            return None
        first, second = sorted(widths)[:2]
        why = f"{plain(widths[first])} and {plain(widths[second])} have members of {first} and {second} bytes at {size:#x}"
        return Size(size, "heirs", f"its code reaches {reach:#x}, and {why}")

    def solve(self, names: list[str], passes: int = 4) -> None:
        """
        Sizes for the classes, bases before what is built on them.
        """
        names = list(names)
        for name in list(names):
            # a class without a vtable shows only in the ones built on it
            bare = [exe for exe, side in self.exes.items() if name in side.nodes and name not in side.binary.classes]
            names += sorted({whole for exe in bare for whole, _ in self.children[exe].get(name, ())} - set(names))[:3]
        for _ in range(passes):
            before = {exe: len(found) for exe, found in self.found.items()}
            for rule in self.rules:
                for exe, side in self.exes.items():
                    for name in names:
                        if name in side.nodes and name not in self.found[exe] and (size := rule(exe, name)):
                            self.found[exe][name] = size
                            if name not in side.sizes:
                                side.sizes[name] = size.size
            for exe, side in self.exes.items():
                # a class whose base or member has a size now reaches further
                side.known.clear()
                for key in [key for key in self.spans if key[0] == exe and key[1] not in self.found[exe]]:
                    del self.spans[key]
            if before == {exe: len(found) for exe, found in self.found.items()}:
                return


def plain(name: str) -> str:
    """
    A class name short enough for a sentence: a template's arguments are left out.
    """
    return name[2:].partition("@")[0] + "<...>" if name.startswith("?$") else name
