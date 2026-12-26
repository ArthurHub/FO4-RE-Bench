"""The index: one JSON line per VR address and per struct field the mods found. README.md describes the fields."""

import json
import re
import tomllib
from collections import defaultdict
from dataclasses import dataclass, field
from pathlib import Path

from tools.LibxseSync import compare, ledger, trees
from tools.ModREIndex import engine, layouts, scan
from tools.ModREIndex.image import Image, Place, demangle

HERE = Path(__file__).resolve().parent
INDEX = HERE / "index.jsonl"
COMMITS = HERE / "commits.json"
MODS = HERE / "mods.toml"
AREAS = HERE / "areas.toml"

EXTENSIONS = (".h", ".hpp", ".inl", ".cpp", ".cc", ".c", ".ixx")
# other people's code inside a mod: libraries, f4sevr's and CommonLib's copies, and the mod's tests
NOT_THE_MOD = re.compile(
    r"(^|/)(extern|external|libs?|deps|third[-_]?party|vcpkg[^/]*|build|common|f4se|f4sevr|f4se_common|CommonLibF4[^/]*|minhook|xbyak|imgui|tests?|\.git)/|(^|/)(json|SimpleIni|rapidcsv)\.hp?p?$",
    re.I,
)
ORDER = {"function": 0, "hook-site": 1, "vtable": 2, "vtable-slot": 3, "global": 4, "layout": 5}
Entry = dict[str, object]


@dataclass
class Mod:
    """
    One mod of mods.toml. `path` starts from the mod library, `doc` from its Analysis folder.
    """

    name: str
    path: str
    doc: str = ""
    author: str = ""
    mixed: bool = False
    comments: bool = True
    layouts: bool = True
    skip: str = ""

    def files(self, library: Path) -> dict[str, str]:
        """
        The mod's own sources as text, by path from `path`.
        """
        root = library / self.path
        if not root.is_dir():
            raise trees.SourceError(f"{self.name}: {root} does not exist")
        found = {}
        for path in sorted(root.rglob("*")):
            name = path.relative_to(root).as_posix()
            if path.suffix.lower() in EXTENSIONS and not NOT_THE_MOD.search(name) and not (self.skip and re.search(self.skip, name)):
                found[name] = path.read_text(encoding="utf-8-sig", errors="replace").replace("\r\n", "\n")
        return found

    def commit(self, library: Path) -> str:
        """
        The commit and date the sources are at. A mod with no repo of its own is in the library's, so there it is the
        last commit that changed its folder.
        """
        root = library / self.path
        own = Path(trees.git(root, "rev-parse", "--show-toplevel").decode().strip()) != library.parent
        return trees.git(root, "log", "-1", "--format=%h %cs", *([] if own else ["--", "."])).decode().strip()


@dataclass
class Known:
    """
    Everything the entries are linked to.
    """

    image: Image
    ids: dict[int, int]
    names: dict[int, tuple[str, int]]
    members: dict[int, list[str]]
    types: engine.Types
    libxse: dict[str, list[int]]
    by_address: dict[int, int] = field(default_factory=dict)

    def __post_init__(self):
        for number, rva in sorted(self.ids.items(), reverse=True):
            self.by_address[rva] = number


def read_mods(path: Path = MODS) -> list[Mod]:
    """
    The mods of mods.toml, in its order.
    """
    return [Mod(**entry) for entry in tomllib.loads(path.read_text(encoding="utf-8"))["mod"]]


def read_known(commonlib: trees.Tree, libxse: trees.Tree) -> Known:
    """
    Reads the exe, the address libraries, both CommonLibs and the ledger.
    """
    image, ids = Image(), engine.read_vr_ids()
    ours, theirs = compare.load(commonlib), compare.load(libxse)
    rtti = {demangle(name.decode("latin1")) for name in re.findall(rb"\.\?A[UV]\w[\w@]*@@", image.data)}
    functions = defaultdict(list)
    for row in ledger.load():
        if row["source"] == "libxse" and row["kind"] == "fn":
            functions[str(row["name"]).lower()].append(row["libxse_id"])
    return Known(image, ids, engine.read_database(), engine.commonlib_members(ours, ids), engine.Types([ours, theirs], rtti), functions)


class Areas:
    """
    Names the slice that takes an entry, from areas.toml and LibxseSync's slices.toml.
    """

    def __init__(self, path: Path = AREAS):
        config = tomllib.loads(path.read_text(encoding="utf-8"))
        self.default = config["default"]
        self.first, self.rules = (
            [(rule["slice"], re.compile("|".join(rule["match"]), re.I)) for rule in config[key]] for key in ("first", "rule")
        )
        self.libxse = ledger.SliceRules()
        self.libxse.default = ""

    def place(self, engine_names: list[str], mod_names: list[str], files: list[str]) -> str:
        """
        The slice by the engine's names for an entry, then the mods' names, then the files it is in.
        """
        everything = [*engine_names, *mod_names]
        if found := self.match(self.first, everything):
            return found
        for name in engine_names:
            if found := self.libxse.place(name.removeprefix("RE::")):
                return found
        stems = [re.sub(r"\.\w+:\d+$", "", file.rpartition("/")[2]) for file in files]
        return self.match(self.rules, everything) or self.match([*self.first, *self.rules], stems) or self.default

    @staticmethod
    def match(rules: list[tuple[str, re.Pattern]], names: list[str]) -> str:
        """
        The slice of the first name any rule matches, trying the rules in order on each name.
        """
        return next((slice_ for name in names for slice_, pattern in rules if name and pattern.search(name)), "")


def bare_function(name: str) -> str:
    """
    A database name without its return type, arguments and quotes: `bool A::B(C*)` is `A::B`.
    """
    head = name.replace("`anonymous_namespace'::", "").partition("(")[0].strip()
    return head.split()[-1].lstrip("*&") if head else ""


def sources(sightings: list) -> list[dict[str, str]]:
    """
    Where one mod has an entry: its strongest place in the source, and its place in the analysis doc. Of two equal
    places the one with a name wins, then the first.
    """
    found = []
    for forms in (("code", "comment"), ("doc",)):
        there = [item for item in sightings if item.form in forms]
        if there:
            best = min(there, key=lambda item: (forms.index(item.form), not item.name))
            found.append({"name": best.name, "where": f"{best.file}:{best.line}", "form": best.form})
    return found


def describe(known: Known, rva: int, place: Place) -> tuple[str, list[str]]:
    """
    The engine's name for an address, and every name that says what area it is in. A hook site is named by the
    function it is in, and what it calls also says its area; a vtable and its slots are named by their class.
    """
    members = known.members.get(rva, [])
    name, around = known.names.get(rva, ("", 0))[0], []
    if place.kind.startswith("vtable"):
        name = f"{place.type} vtable" + (f" slot {place.slot:#x}" if place.kind == "vtable-slot" else "")
        around = [place.type]
        target = known.image.pointer(rva) if place.kind == "vtable-slot" else None
        around += [bare_function(known.names[target][0])] if target in known.names else []
    elif place.kind == "hook-site" and place.function:
        inside = known.names.get(place.function, ("", 0))[0] or next(iter(known.members.get(place.function, [])), "")
        name = f"{bare_function(inside) or f'{place.function:#x}'}+{rva - place.function:#x}" if not members else ""
        around = [bare_function(inside)]
        if target := known.image.call_target(rva):
            around.append(bare_function(known.names.get(target, ("", 0))[0]) or next(iter(known.members.get(target, [])), ""))
    named = [bare_function(name)] if not place.kind.startswith("vtable") else []
    return name, [item for item in [*named, *(member.partition(" ")[0] for member in members), *around] if item]


def build(mods: list[Mod], library: Path, known: Known) -> list[Entry]:
    """
    Scans every mod and makes the index: one entry per address and per struct field, with every mod that has it.
    """
    evidence = scan.Evidence(known.image, set(known.ids.values()))
    addresses: dict[int, dict[str, list]] = defaultdict(lambda: defaultdict(list))
    fields: dict[tuple, dict[str, list]] = defaultdict(lambda: defaultdict(list))
    for mod in mods:
        doc = library / "Analysis" / mod.doc if mod.doc else None
        if doc and not doc.is_file():
            print(f"  left out: {mod.name}'s analysis doc, {doc} does not exist")
            doc = None
        doc_text = doc.read_text(encoding="utf-8") if doc else ""
        doc_name = f"Analysis/{mod.doc}"
        for path, text in mod.files(library).items():
            for found in scan.scan_source(evidence, path, text, mod.mixed, mod.comments):
                addresses[found.rva][mod.name].append(found)
            if mod.layouts:
                for found in layouts.scan_source(known.types, path, text):
                    fields[found.type, found.offset, found.type or found.name][mod.name].append(found)
        for found in scan.scan_doc(evidence, doc_name, doc_text, mod.mixed):
            addresses[found.rva][mod.name].append(found)
        for found in layouts.scan_doc(known.types, doc_name, doc_text) if mod.layouts else ():
            fields[found.type, found.offset, found.type][mod.name].append(found)

    areas, entries = Areas(), []
    for rva, by_mod in addresses.items():
        place = known.image.place(rva)
        if place is None:
            continue
        seen = [{"mod": mod, **source} for mod, found in by_mod.items() for source in sources(found)]
        name, engine_names = describe(known, rva, place)
        entry: Entry = {"kind": place.kind, "rva": f"0x{rva:X}", "name": name, "id": known.by_address.get(rva, 0)}
        entry["status"] = known.names[rva][1] if rva in known.names else None
        target = known.image.call_target(rva) if place.kind == "hook-site" else None
        entry["calls"] = f"0x{target:X}" if target else ""
        entry["cl"] = known.members.get(rva, [])
        entry["libxse"] = known.libxse.get(bare_function(name).lower(), []) if place.kind == "function" and name else []
        entry["area"] = areas.place(engine_names, [source["name"] for source in seen], [source["where"] for source in seen if source["form"] != "doc"])
        entry["sources"] = seen
        entries.append(entry)
    for (type_name, offset, _), by_mod in fields.items():
        seen = [{"mod": mod, **source} for mod, found in by_mod.items() for source in sources(found)]
        names = [source["name"] for source in seen]
        entry = {"kind": "layout", "type": type_name, "offset": f"0x{offset:X}", "name": names[0]}
        entry["cl"] = next((found for name in names if (found := known.types.member(type_name, offset, name))), [])
        entry["area"] = areas.place([type_name] if type_name else [], names, [source["where"] for source in seen])
        entry["sources"] = seen
        entries.append(entry)
    return sorted(entries, key=sort_key)


def sort_key(entry: Entry) -> tuple:
    """
    Addresses in order, whatever their kind, then the layouts by type and offset.
    """
    if entry["kind"] == "layout":
        return (1, str(entry["type"]), int(str(entry["offset"]), 16), str(entry["name"]))
    return (0, "", int(str(entry["rva"]), 16), "")


def save(entries: list[Entry], path: Path = INDEX) -> None:
    """
    Writes the index, one line per entry. A field that doesn't apply is left out.
    """
    lines = [json.dumps({k: v for k, v in e.items() if v or k == "type" and v == ""}, ensure_ascii=False, separators=(",", ":")) for e in entries]
    path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


def load(path: Path = INDEX) -> list[Entry]:
    """
    The index's entries, or none when there is no file yet.
    """
    return [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines() if line] if path.is_file() else []


def authors(entry: Entry, mods: dict[str, Mod]) -> set[str]:
    """
    Who found an entry, counting mods of one author once.
    """
    names = {source["mod"] for source in entry["sources"]}
    return {mods[name].author or name if name in mods else name for name in names}
