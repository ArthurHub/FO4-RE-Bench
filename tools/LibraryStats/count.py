"""Counts the engine's functions, data, classes and hook sites that FO4-CommonLib's headers declare."""

import re
from collections import Counter, defaultdict
from dataclasses import dataclass, field

from tools.LibxseSync import cpp
from tools.LibxseSync.compare import MARKER, TABLES
from tools.LibxseSync.trees import Tree
from tools.SiteCheck import sites

GAMES = ("vr", "og", "ng", "ae")
# from the strongest to the weakest
MARKS = ("verified", "tested", "checked", "broken")
ID_TABLES = tuple(ours for _, ours in TABLES.values())

RELOCATION = re.compile(r"\bRelocation<((?:[^<>]|<(?:[^<>]|<[^<>]*>)*>)*)>\s*\w*\s*[({=]\s*([^;]*)")
FORMS = r"RelocationID|VariantID|VariantOffset|ID|Offset"
NUMBERS = r"[({]\s*([0-9A-Fa-fxX,\s']+?)\s*[)}]"
WRITTEN = re.compile(rf"\bREL::({FORMS})\s*{NUMBERS}")
# an address kept as a constant of the header: `static constexpr REL::RelocationID MarkForWriteID{ 1017544, 2277691 };`
CONSTANT = re.compile(rf"\bREL::({FORMS})\s+(\w+)\s*{NUMBERS}")
# a number's type, and a pointer to an array: data, though they are written like a function's
NUMBER_TYPE = re.compile(r"^(?:std::)?(?:u?int\w*|size|ptrdiff)_t$|\(\*\)\s*\[")


@dataclass
class Bound:
    """
    One function or one piece of data of the engine. `names` are the C++ names it is bound under, `address` what the
    headers state for each game, `mark` its `// VR:` marker, the strongest when several lines bind it.
    """

    address: dict[str, tuple[str, int]]
    names: set[str] = field(default_factory=set)
    mark: str = ""
    type: str = ""

    def take(self, other: "Bound") -> None:
        """
        Adds what another line says of the same thing.
        """
        self.address = other.address | self.address
        self.names |= other.names
        self.mark = min(self.mark, other.mark, key=lambda mark: MARKS.index(mark) if mark else len(MARKS))


@dataclass
class Counts:
    """
    A library's counts. `functions` and `data` have the number on each game under its name, `marks` the functions by marker.
    """

    functions: Counter = field(default_factory=Counter)
    marks: Counter = field(default_factory=Counter)
    data: Counter = field(default_factory=Counter)
    events: int = 0
    classes: int = 0
    sized: int = 0
    sites: int = 0
    unread: list[str] = field(default_factory=list)


def addresses(form: str, numbers: str) -> dict[str, tuple[str, int]]:
    """
    What a relocation states for each game, as REL reads it: an ("id", ID) or an ("at", offset), nothing for a 0. A plain
    `REL::ID` is 1.10.163's, which VR's library keeps; 1.10.984 and later have another numbering.
    """
    values = [int(value, 0) for value in re.split(r"[,\s]+", numbers.replace("'", "")) if value]
    og, ng = values[0], values[1] if len(values) > 1 else 0
    last = values[3] if len(values) > 3 else ng
    if form == "Offset":
        stated = {"vr": ("at", og)}
    elif form == "ID":
        stated = {"vr": ("id", og), "og": ("id", og)}
    elif form == "VariantOffset":
        stated = {"og": ("at", og), "ng": ("at", ng), "vr": ("at", values[2]), "ae": ("at", last)}
    else:
        stated = {"og": ("id", og), "ng": ("id", ng), "ae": ("id", last)}
        stated["vr"] = ("at", values[2]) if form == "VariantID" else ("id", values[2] if len(values) > 2 else og)
    return {game: place for game, place in stated.items() if place[1]}


def is_function(type_name: str) -> bool:
    """
    Whether a relocation of this type is a function: `func_t`, not `func_t*`, `std::uintptr_t` or `Entry(*)[8]`.
    """
    return not type_name.endswith(("*", "&")) and not NUMBER_TYPE.search(type_name) and bool(re.search(r"_t$|\(", type_name))


def read_bound(tree: Tree, library: cpp.Library) -> tuple[list[Bound], list[Bound], list[str]]:
    """
    The engine's functions and data the library binds, each once, and the lines whose address can't be read. A line in a
    comment is none, the ID tables of RTTI and vtables are left out, and so is REL itself.
    """
    around = defaultdict(list)
    for function in library.functions:
        if function.body:
            around[function.file].append((function.body_line, function.body_line + function.body.count("\n"), function))
    found, unread = {True: [], False: []}, []
    for path, text in tree.files.items():
        if path.endswith(ID_TABLES) or "/REL/" in path:
            continue
        code, lines = cpp.strip_code(text)[0], text.split("\n")
        constants = {name: (form, numbers) for form, name, numbers in CONSTANT.findall(code)}
        for match in RELOCATION.finditer(code):
            line = code.count("\n", 0, match.start()) + 1
            type_name = match.group(1).strip()
            if written := WRITTEN.search(match.group(2)):
                stated = written.groups()
            else:
                stated = next((constants[name] for name in re.findall(r"\w+", match.group(2)) if name in constants), None)
            if not stated:
                # a template's address, or one handed in: where it is stated, it is counted
                unread.append(f"{path}:{line}")
                continue
            inside = [function for low, high, function in around[path] if low <= line <= high]
            marker = MARKER.search(lines[line - 1])
            name = inside[-1].qualified() if inside else f"{path}:{line}"
            found[is_function(type_name)].append(Bound(addresses(*stated), {name}, marker.group(1) if marker else "", type_name))
    return merge(found[True]), merge(found[False]), unread


def merge(lines: list[Bound]) -> list[Bound]:
    """
    Each engine function once: lines with the same address are one, as both branches of an `#if` have, and so are the
    lines of one C++ name that state addresses of different games. Two addresses of one game are two functions, such as
    overloads or a constructor beside the call it is for.
    """
    same: dict[tuple, Bound] = {}
    for line in lines:
        if line.address:
            known = same.setdefault(tuple(sorted(line.address.items())), line)
            if known is not line:
                known.take(line)
    merged: list[Bound] = []
    by_name = defaultdict(list)
    for bound in same.values():
        name = min(bound.names)
        other = next((item for item in by_name[name] if not item.address.keys() & bound.address.keys()), None)
        if other:
            other.take(bound)
        else:
            by_name[name].append(bound)
            merged.append(bound)
    return merged


def by_game(bound: list[Bound], ids: dict[str, dict[int, int]]) -> Counter:
    """
    How many there are, and how many have an address on each game: an ID counts when the game's Address Library has it.
    """
    counts = Counter(total=len(bound))
    for item in bound:
        for game, (kind, value) in item.address.items():
            counts[game] += kind == "at" or value in ids[game]
    return counts


def read_classes(library: cpp.Library) -> tuple[int, int]:
    """
    The classes, structs and unions with a body, templates left out, and how many have an assert of their size. Two
    definitions of one name, one for each game, are one class.
    """
    defined = [found for found in library.types if not found.kind.startswith("enum") and not found.template and "<" not in found.name]
    by_file = defaultdict(list)
    for found in defined:
        by_file[found.file].append(found)
    sized = set()
    for name, _, path, line in library.sizes:
        same = [found for found in by_file[path] if f"::{found.name}".endswith(f"::{name.removeprefix('RE::')}")]
        if same:
            # a nested name can occur twice in a header: the assert stands behind its own
            sized.add(max(same, key=lambda found: (found.line <= line, found.line)).name)
    return len({found.name for found in defined}), len(sized)


def read_events(library: cpp.Library) -> int:
    """
    The events with a `GetEventSource` that has an address, by which a mod listens to them.
    """
    return len({function.owner for function in library.functions if function.name == "GetEventSource" and RELOCATION.search(function.body or "")} - {""})


def count(tree: Tree, ids: dict[str, dict[int, int]]) -> Counts:
    """
    Everything of one copy of the library. `ids` is each game's Address Library.
    """
    # REL and F4SE's own classes are the library's, not the engine's
    scanned = cpp.scan_library({path: text for path, text in tree.files.items() if not path.endswith(ID_TABLES) and "/REL/" not in path})
    engine = cpp.Library(types=[found for found in scanned.types if "/RE/" in found.file], sizes=scanned.sizes)
    functions, data, unread = read_bound(tree, scanned)
    # an event's source is counted with the events
    data = [item for item in data if "EventSource" not in item.type]
    counts = Counts(by_game(functions, ids), Counter(item.mark for item in functions), by_game(data, ids), read_events(scanned), unread=unread)
    counts.classes, counts.sized = read_classes(engine)
    counts.sites = len(sites.read(tree.files).sites)
    return counts
