"""Checks FO4-CommonLib's flat IDs: each is in its Address Library, at the right kind of thing, and a relocation's IDs
are one function on every runtime."""

import re
import tomllib
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from pathlib import Path

from tools.IDMatch import runs
from tools.IDMatch.exes import EXES, LIBRARIES
from tools.LibxseSync import compare, ledger, pdb
from tools.LibxseSync.trees import ROOT, Tree
from tools.ModREIndex import engine
from tools.ModREIndex.image import Image

RUNTIMES = {"og": "1.10.163", "ng": "1.10.984", "ae": "1.11.240"}
# a relocation of something callable, as VRAddressCheck tells them
CALLABLE = re.compile(r"Relocation<\s*(?:func_t\s*>|decltype\s*\(\s*&|[^>;{]*\(\s*\*\s*\)\s*\()")
# what fails the check, worst first; "open" fails too, unless the ledger has the pair as settled by hand
PROBLEMS = ("missing", "misplaced", "different", "open")
# an evidence entry by this name in a ledger row settles a pair no tool can prove
BY_HAND = "manual"
# "different" verdicts that reading the code proved wrong, each with its reason and evidence
ACCEPTED = Path(__file__).resolve().parent / "accepted.toml"


def read_accepted(path: Path = ACCEPTED) -> list[dict]:
    """
    The accepted "different" verdicts: each names the relocation, its pair of IDs by runtime, the reason and the
    evidence. An entry without all of them is an error, so a verdict is never accepted without its proof.
    """
    if not path.is_file():
        return []
    entries = tomllib.loads(path.read_text(encoding="utf-8")).get("accepted", [])
    for entry in entries:
        lacking = [name for name in ("name", "ids", "reason", "evidence") if not entry.get(name)]
        if lacking or len(entry.get("ids", {})) != 2 or set(entry.get("ids", {})) - set(RUNTIMES):
            raise ValueError(f"{path.name}: {entry.get('name', '?')} needs a name, two runtimes' ids, a reason and evidence")
    return entries


def is_accepted(item: "Binding", first: str, second: str, entries: list[dict]) -> bool:
    """
    Whether a "different" verdict on a relocation's pair of IDs is one accepted.toml accepts: same name, same IDs.
    """
    return any(
        entry["name"] == item.name and entry["ids"] == {first: item.ids.get(first), second: item.ids.get(second)}
        for entry in entries
    )


@dataclass
class Binding:
    """
    One relocation with the ID each flat runtime uses, and what the check says of it, by kind.
    """

    file: str
    line: int
    name: str
    callable: bool
    ids: dict[str, int]
    table: bool = False
    vr: int = 0
    problems: list[tuple[str, str]] = field(default_factory=list)
    remark: str = ""
    accepted: str = ""


def flat_ids(form: str, values: list[int]) -> dict[str, int]:
    """
    The ID each flat runtime takes from a relocation's numbers; none for one that has no ID there.
    """
    if form == "Offset" or not values:
        return {}
    if form == "ID" or len(values) == 1:
        return {name: values[0] for name in RUNTIMES if values[0]}
    ae = values[3] if len(values) > 3 else values[1]
    return {name: value for name, value in zip(RUNTIMES, (values[0], values[1], ae)) if value}


def vr_id(form: str, values: list[int]) -> int:
    """
    The ID a relocation names for VR alone, 0 for one that names none. A VariantID has an address there instead.
    """
    return values[2] if form == "RelocationID" and len(values) > 2 else 0


def read_bindings(side: compare.Side, tables: bool) -> list[Binding]:
    """
    Every relocation in FO4-CommonLib with a flat ID, with or without the generated tables' entries.
    """
    found = []
    for item in compare.relocations(side):
        line = side.tree.files[item.file].splitlines()[item.line - 1]
        named = re.search(r"Relocation<.*>\s*(\w+)\s*[{(]", line)
        name = item.function.qualified() if item.function else named.group(1) if named else "?"
        found.append(Binding(item.file, item.line, name, bool(CALLABLE.search(line)), flat_ids(item.form, item.values), vr=vr_id(item.form, item.values)))
    for path, text in side.tree.files.items() if tables else ():
        if path.endswith(tuple(ours for _, ours in compare.TABLES.values())):
            for number, line in enumerate(text.splitlines(), 1):
                for match in compare.RELOCATION.finditer(line.partition("//")[0]):
                    values = [int(value, 0) for value in re.split(r"[,\s]+", match.group(2).replace("'", "")) if value]
                    name = re.search(r"(\w+)\s*(?:\{|=)", line)
                    found.append(Binding(path, number, name.group(1) if name else "?", False, flat_ids(match.group(1), values), True))
    return [item for item in found if item.ids]


def words(name: str) -> set[str]:
    """
    A function name's words, for telling an unrelated name from another spelling.
    """
    return {word.lower() for word in re.findall(r"[A-Z]?[a-z]{2,}|[A-Z]{2,}(?![a-z])", name)}


def other_name(ours: str, theirs: str) -> bool:
    """
    Whether Bethesda's name for an ID is of another function: no shared word in the functions' own names.
    """
    bare = ours.rpartition("::")[2]
    names = [name.partition("(")[0].rpartition("::") for name in theirs.split(" / ")]
    plain = [(scope, own) for scope, _, own in names if not own.startswith(("~", "operator")) and own != scope.rpartition("::")[2]]
    return bool(plain) and words(bare) and all(not words(bare) & words(own) for _, own in plain)


def starts_function(image: Image, rva: int) -> bool:
    """
    Whether an address is a function's start, or an import's jump, which has no padding in front.
    """
    at = image.file_offset(rva)
    return image.section(rva) == ".text" and (image.function_at(rva) == rva or at is not None and image.data[at : at + 2] == b"\xff\x25")


def check(bindings: list[Binding], rows: list[ledger.Row], accepted: list[dict] | None = None) -> None:
    """
    Fills in each binding's problems and remark. A "different" verdict accepted.toml accepts is a remark, not a problem.
    """
    accepted = read_accepted() if accepted is None else accepted
    ids = {name: pdb.read_address_library(ROOT / "inputs" / "addresslib" / LIBRARIES[name]) for name in RUNTIMES}
    images = {name: Image(ROOT / "inputs" / "exe" / EXES[name]) for name in RUNTIMES}
    names = pdb.names_by_id()
    on_vr = engine.read_vr_ids()
    pairs: dict[tuple[str, str], dict[tuple[int, int], list[Binding]]] = {("og", "ng"): {}, ("ng", "ae"): {}}
    for item in bindings:
        where, lacking = {}, defaultdict(list)
        for name, number in item.ids.items():
            if (rva := ids[name].get(number)) is None:
                lacking[number].append(RUNTIMES[name])
            elif item.callable and not starts_function(images[name], rva):
                item.problems.append(("misplaced", f"{RUNTIMES[name]} ID {number} at {rva:#x} is no function's start"))
            else:
                where[name] = rva
        item.problems += [("missing", f"{' and '.join(versions)}: no ID {number}") for number, versions in lacking.items()]
        if item.vr and item.vr not in on_vr:
            item.problems.append(("missing", f"VR 1.2.72: no ID {item.vr} ({item.vr:#x}); an address goes in a VariantID"))
        for (first, second), asked in pairs.items():
            if first in where and second in where:
                asked.setdefault((where[first], where[second]), []).append(item)
        if item.callable and (theirs := names.get(item.ids.get("ng", 0)) or names.get(item.ids.get("ae", 0))) and other_name(item.name, theirs):
            item.remark = theirs
    by_hand = {
        (row.get("ids", {}).get("og"), row.get("ids", {}).get("ng"))
        for row in rows
        if any(entry["by"] == BY_HAND for entry in row.get("evidence", []))
    }
    jobs = [runs.Job(second, first, [], list(asked)) for (first, second), asked in pairs.items()]
    for ((first, second), asked), (_, judged) in zip(pairs.items(), runs.run_all(jobs)):
        for pair, result in judged.items():
            for item in asked[pair] if result["verdict"] != "same" else ():
                if result["verdict"] == "open" and (item.table or (item.ids.get("og"), item.ids.get("ng")) in by_hand):
                    continue
                if result["verdict"] == "different" and is_accepted(item, first, second, accepted):
                    item.accepted = f"{RUNTIMES[first]} ID {item.ids[first]} and {RUNTIMES[second]} ID {item.ids[second]}"
                    continue
                text = f"{RUNTIMES[first]} ID {item.ids[first]} and {RUNTIMES[second]} ID {item.ids[second]}: {evidence(result['is'])}"
                if twin := result.get("twin"):
                    text += f"; {item.ids[second]} is {RUNTIMES[first]} ID {twin['id'] or twin['rva']}: {evidence(twin)}"
                item.problems.append((result["verdict"], text))


def evidence(found: runs.Found) -> str:
    """
    A candidate's evidence in one line.
    """
    if "similarity" not in found:
        return str(found.get("name", "data"))
    return f"{found['similarity']:.2f} alike" + "".join(f", {kind} {count}" for kind, count in found["support"].items())


def changed(now: list[Binding], before: list[Binding]) -> list[Binding]:
    """
    The relocations whose name or IDs are new since another state of the library, wherever they moved to.
    """
    old = Counter((item.name, tuple(item.ids.items())) for item in before)
    return [item for item in now if not old[item.name, tuple(item.ids.items())]]


def in_headers(bindings: list[Binding], headers: list[str]) -> list[Binding]:
    """
    The relocations in the given headers, each named by its path or the end of it; all without any.
    """
    ends = [Path(header).as_posix().lstrip("./") for header in headers]
    return [item for item in bindings if not ends or any(item.file.endswith(end) or end.endswith(item.file) for end in ends)]


def report(bindings: list[Binding], tree: Tree) -> str:
    """
    The result as Markdown: what fails, worst first, then the names that differ from Bethesda's.
    """
    failing = [(kind, text, item) for item in bindings for kind, text in item.problems]
    counts = Counter(kind for kind, _, _ in failing)
    lines = [f"# IDMatch check of {tree.label()}", "", f"{len(bindings)} relocations: " + ", ".join(f"{counts[kind]} {kind}" for kind in PROBLEMS), ""]
    titles = {
        "missing": "An ID the Address Library doesn't have",
        "misplaced": "A function's ID that is at no function's start",
        "different": "IDs of different things",
        "open": "Pairs nothing proves or refutes: settle them by hand",
    }
    for kind in PROBLEMS:
        some = [(text, item) for found, text, item in failing if found == kind]
        if some:
            lines += [f"## {titles[kind]} ({len(some)})", "", *(f"- `{item.file}:{item.line}` {item.name}: {text}" for text, item in some), ""]
    if accepted := [item for item in bindings if item.accepted]:
        lines += [f"## \"Different\" verdicts accepted.toml accepts ({len(accepted)})", ""]
        lines += [f"- `{item.file}:{item.line}` {item.name}: {item.accepted}" for item in accepted] + [""]
    if remarks := [item for item in bindings if item.remark]:
        lines += [f"## Named otherwise in Bethesda's 1.11.221 PDB ({len(remarks)}), for a look", ""]
        lines += [f"- `{item.file}:{item.line}` {item.name}: {item.remark}" for item in remarks]
    return "\n".join(lines).rstrip() + "\n"
