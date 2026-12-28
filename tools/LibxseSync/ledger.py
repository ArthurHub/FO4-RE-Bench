"""The ledger: one JSON line per item to port, with its slice, status and evidence. README.md describes the fields."""

import hashlib
import json
import re
import tomllib
from collections import Counter, defaultdict
from dataclasses import dataclass, field
from pathlib import Path

from tools.LibxseSync import compare, cpp
from tools.LibxseSync.compare import Marked, Side
from tools.LibxseSync.history import Commit

HERE = Path(__file__).resolve().parent
LEDGER = HERE / "ledger.jsonl"
SYNC = HERE / "sync.json"
SLICES = HERE / "slices.toml"

FIELDS = ("source", "kind", "name", "libxse_id", "header", "slice", "status", "cl_name", "ids", "marker", "proof", "reading", "evidence", "src_hash", "note")
REQUIRED = ("source", "kind", "name", "slice", "status")
KINDS = ("type", "fn", "helper", "enum", "fix", "commit", "rtti", "vtable")
MOD_KINDS = ("global", "hook-site", "layout")
STATUSES = ("pending", "in-progress", "ported", "exists", "cl-correct", "wont-port", "ae-only", "vr-missing", "libxse-placeholder")
OPEN = ("pending", "in-progress")
# a decision that says nothing was ported, or not fully, has to say why
NEEDS_NOTE = ("cl-correct", "wont-port", "ae-only", "vr-missing")
MARKERS = ("verified", "tested", "checked", "broken")
# the markers that say that it was seen to work in the game; `verified` says that its description was checked too
SEEN = ("verified", "tested")
# how well the best probe proves a binding, the best first (docs/method.md): it saw the effect; it left something out; it only
# saw the engine's own calls; any plausible answer would do; it only ran; a mod ships it; a site's bytes; nothing reached it
PROOFS = ("effect", "partial", "watched", "result", "ran", "mod", "site", "none")
PROOF_FIELDS = ("kind", "by", "gap", "place")
# the proofs that are enough for `tested`: somebody saw what the binding does
STRONG = ("effect", "partial", "mod")
# the proofs that aren't: `tested` needs a better one
WEAK = ("watched", "result", "ran", "none")
# what shows that a site's bytes are the right ones and not a neighbour's with the same bytes: NeighbourCheck finds the
# instruction at the same place of a flat exe; a person read the code around it; a shipped mod's own write was seen there
PLACES = ("aligned", "read", "mod")
# a blind reading: somebody read the code without the header, and the two were compared. They agreed; they agreed but the
# comment left something out, which was added since; they didn't, and what the header says now nobody has read against the code
READINGS = ("agrees", "corrected", "wrong")
# `read`: the versions the blind reader read the code of; `compared`: those the comparison read it of; `declared`: the hash
# of what the header said when the reading counted (compare.declared), so that a change of it shows
READING_FIELDS = ("result", "date", "by", "read", "compared", "declared")
AGREEING = ("agrees", "corrected")
# the kinds of row whose `tested` needs a proof: what a line of the header binds
PROVEN = ("fn", "helper", "global", "hook-site")
ID_FIELDS = ("og", "ng", "ae", "vr")
# the kinds of row whose `ids` are the thing itself, so that a game without one doesn't have it
BINDINGS = ("fn", "global")
# the exe a probe's evidence means by its runtime
RUNTIMES = {"vr": "vr", "1.10.163": "og", "1.10.984": "ng", "1.11.240": "ae"}
# the kinds whose row closes by itself when the item is in FO4-CommonLib; a fix or a commit is closed by a person
DETECTED = ("type", "fn", "helper", "enum", "rtti", "vtable")

Row = dict[str, object]


def key(row: Row) -> tuple:
    """
    What identifies a row and sorts the file: an ID can have two names and a name two IDs, so a function has both.
    """
    return (row["source"], row["kind"], row.get("libxse_id", 0), row["name"])


def load(path: Path = LEDGER) -> list[Row]:
    """
    The ledger's rows, or none when there is no file yet.
    """
    if not path.is_file():
        return []
    return [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines() if line.strip()]


def save(rows: list[Row], path: Path = LEDGER) -> None:
    """
    Writes the rows sorted by key with their fields in one order, so a change to one row changes one line.
    """
    lines = []
    for row in sorted(rows, key=key):
        ordered = {name: row[name] for name in FIELDS if name in row}
        ordered |= {name: value for name, value in row.items() if name not in FIELDS}
        lines.append(json.dumps(ordered, ensure_ascii=False, separators=(",", ":")))
    path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


def lacks(row: Row, exe: str) -> bool:
    """
    Whether a row says that a game has no such function or global: its `ids` name the game, or 1.10.984 for 1.11.240, and
    give nothing there. A row that doesn't name the game says nothing about it, and neither does a class's or a layout's:
    its ID is that of its vtable, or of a function that shows the layout.
    """
    ids = row.get("ids") or {}
    if row.get("kind") not in BINDINGS or row.get("status") != "ported" or not any(ids.values()):
        return False
    # 1.11.240 reads 1.10.984's ID where a binding gives none of its own
    asked = [name for name in ((exe, "ng") if exe == "ae" else (exe,)) if name in ids]
    return bool(asked) and not any(ids[name] for name in asked)


def is_slice(name: object) -> bool:
    """
    Whether a slice is a number (S1 to S18: libxse's areas; S19 to S31: what came after them), or a named one such as
    a round's. There is no S16.
    """
    if not isinstance(name, str) or not name:
        return False
    return name in {f"S{n}" for n in range(1, 32) if n != 16} or not re.fullmatch(r"S\d*", name)


def problems(row: Row) -> list[str]:
    """
    What is wrong with one row's fields.
    """
    found = [f"no {name}" for name in REQUIRED if not row.get(name)]
    found += [f"unknown field {name}" for name in row if name not in FIELDS]
    if found:
        return found
    source, kind, status = row["source"], row["kind"], row["status"]
    mod = str(source).startswith("mod:")
    # "re": a finding of the bench's own reverse engineering (an audit of FO4-CommonLib), which libxse has no ID for
    own = source == "re"
    # "decomp:<repository>": found in a decompilation of the game and checked against the exe
    decomp = str(source).startswith("decomp:")
    if source != "libxse" and not mod and not own and not decomp:
        found.append(f"source {source}")
    if kind not in KINDS and not ((mod or own or decomp) and kind in MOD_KINDS):
        found.append(f"kind {kind}")
    if status not in STATUSES:
        found.append(f"status {status}")
    if not is_slice(row["slice"]):
        found.append(f"slice {row['slice']}")
    if row.get("marker", "checked") not in MARKERS:
        found.append(f"marker {row['marker']}")
    if kind in ("fn", "rtti", "vtable") and not mod and not own and not decomp and not isinstance(row.get("libxse_id"), int):
        found.append("no libxse_id")
    if set(row.get("ids", {})) - set(ID_FIELDS):
        found.append(f"ids {sorted(set(row['ids']) - set(ID_FIELDS))}")
    if status == "ported":
        wanted = ("cl_name", "evidence", "ids", "marker") if kind == "fn" else ("cl_name", "evidence")
        found += [f"ported without {name}" for name in wanted if not row.get(name)]
    if status in NEEDS_NOTE and not row.get("note"):
        found.append(f"{status} without a note")
    for proof in row.get("evidence", []):
        probe = str(proof.get("by", "")).startswith("probe ")
        wanted = ["by", "result"] + (["runtime", "date", "commit"] if probe else [])
        found += [f"evidence without {name}" for name in wanted if not proof.get(name)]
        if probe and proof.get("result") == "pass" and lacks(row, RUNTIMES.get(proof.get("runtime"), "")):
            found.append(f"{proof['by']} passed on {proof['runtime']}, where the row has no ID")
    return found + proof_problems(row) + reading_problems(row)


def proof_problems(row: Row) -> list[str]:
    """
    What is wrong with a row's `proof`: a binding marked as tested or verified says how well its best probe proves it, by which probe,
    and what a proof that isn't whole leaves out. A probe that didn't see what the binding does isn't enough.
    """
    if "proof" not in row:
        return [f"{row['marker']} without proof"] if row.get("marker") in SEEN and row["kind"] in PROVEN else []
    proof = row["proof"]
    if not isinstance(proof, dict) or proof.get("kind") not in PROOFS:
        return [f"proof {proof}"]
    found = [f"proof has an unknown field {name}" for name in proof if name not in PROOF_FIELDS]
    if proof["kind"] not in ("mod", "none") and not proof.get("by"):
        found.append(f"proof {proof['kind']} names no probe")
    if proof["kind"] in ("partial", "result") and not proof.get("gap"):
        found.append(f"proof {proof['kind']} doesn't say what is left out")
    if "place" in proof and (proof["kind"] != "site" or proof["place"] not in PLACES):
        found.append(f"proof {proof['kind']} with place {proof['place']}")
    if proof["kind"] == "mod" and row.get("marker") == "checked":
        found.append("checked with proof mod: what a mod proved stays `tested`, unless its IDs or its declaration changed, which take the proof with them")
    if row.get("marker") in SEEN and not enough(proof):
        until = "its place is proven too" if proof["kind"] == "site" else "a probe sees what it does"
        found.append(f"{row['marker']} with proof {proof['kind']}: it stays `checked` until {until}")
    return found


def reading_problems(row: Row) -> list[str]:
    """
    What is wrong with a row's `reading`: `verified` needs one that agrees with what the header says.
    """
    reading = row.get("reading")
    if reading is None:
        return ["verified without a reading"] if row.get("marker") == "verified" else []
    if not isinstance(reading, dict) or reading.get("result") not in READINGS:
        return [f"reading {reading}"]
    found = [f"reading has an unknown field {name}" for name in reading if name not in READING_FIELDS]
    found += [f"reading without {name}" for name in ("date", "by", "read") if not reading.get(name)]
    for name in ("read", "compared"):
        if wrong := [version for version in reading.get(name, []) if version not in ID_FIELDS]:
            found.append(f"reading {name} on {wrong}")
    if agrees(reading) and not reading.get("declared"):
        found.append("reading without the hash of the declaration it read")
    if row.get("marker") == "verified" and not agrees(reading):
        found.append(f"verified with a reading that says {reading['result']}")
    return found


def agrees(reading: object) -> bool:
    """
    Whether a blind reading agrees with what the header says, or with what it said once its comment was completed.
    """
    return isinstance(reading, dict) and reading.get("result") in AGREEING


def enough(proof: dict[str, str]) -> bool:
    """
    Whether a proof lets a binding be marked as tested: what it does was seen, or a site's bytes and its place are proven.
    """
    return proof.get("kind") in STRONG or proof.get("kind") == "site" and proof.get("place") in PLACES


class SliceRules:
    """
    Places an item in a slice by its qualified name, from slices.toml.
    """

    def __init__(self, path: Path = SLICES):
        config = tomllib.loads(path.read_text(encoding="utf-8"))
        self.default = config["default"]
        self.rules = [(rule["slice"], [re.compile(pattern) for pattern in rule["match"]]) for rule in config["rule"]]

    def place(self, name: str) -> str:
        """
        The slice of the first rule that matches the name, or the default.
        """
        return next((slice_ for slice_, patterns in self.rules if any(pattern.match(name) for pattern in patterns)), self.default)


@dataclass
class Findings:
    """
    The items a comparison finds, as ledger rows, and what is needed to check the rows already ported.
    """

    rows: dict[tuple, Row] = field(default_factory=dict)
    hashes: dict[tuple, str] = field(default_factory=dict)
    relocations: dict[str, list[compare.Relocation]] = field(default_factory=dict)
    marked: list[compare.Marked] = field(default_factory=list)


def digest(text: str) -> str:
    """
    A short hash of a declaration that formatting and comments don't change.
    """
    return hashlib.sha256(cpp.normalize(text).encode()).hexdigest()[:16]


def spelling_only(enum: dict) -> bool:
    """
    Whether an enum has nothing to port: every value libxse names has a FO4-CommonLib name, and no shared name moved.
    """
    ours = {value for value in enum["cl_only"].values() if isinstance(value, int)}
    return not enum["values"] and all(value in ours for value in enum["libxse_only"].values())


def collect(libxse: Side, commonlib: Side, commits: list[Commit], names: dict[int, str]) -> Findings:
    """
    Runs the comparisons and makes a row of every item: pending in the slice its name belongs to, except where the
    source itself already decides (a placeholder, a type in another scope, an enum spelled differently).
    """
    found = Findings()
    place = SliceRules().place

    def add(kind: str, name: str, header: str = "", slice_: str = "", status: str = "pending", **more: object) -> None:
        row: Row = {"source": "libxse", "kind": kind, "name": name, "slice": slice_ or place(name), "status": status}
        row |= {"header": header.removeprefix("include/")} if header else {}
        row |= {name: value for name, value in more.items() if value not in ("", None)}
        if named := names.get(row.get("libxse_id", 0)):
            row["evidence"] = [{"by": "PDB 1.11.221", "result": named}]
        found.rows[key(row)] = row

    entries = compare.read_ids(libxse.tree)
    bound = compare.numbers(commonlib.tree)
    users = compare.id_users(libxse, entries)
    relocations = compare.relocations(commonlib)
    same, moved, missing = compare.match_types(libxse, commonlib)
    pairs = {**same, **moved}

    for name in missing:
        add("type", name, libxse.types[name].file)
    for name, other in moved.items():
        add("type", name, libxse.types[name].file, status="exists", cl_name=f"RE::{other}" if not other.startswith("F4SE::") else other, note="same type in another scope")
    conflicts = {entry.line: hits for entry, hits in compare.id_conflicts(entries, users, relocations, bound)}
    for entry in entries:
        if entry.id and entry.id in bound:
            continue
        header = users[entry.name][0].file if entry.name in users else "RE/IDs.h"
        notes = [entry.comment] if entry.comment else []
        notes += [] if entry.name in users else ["libxse has only the ID, no function"]
        if hits := conflicts.get(entry.line):
            notes.append("FO4-CommonLib binds " + ", ".join(dict.fromkeys(f"{hit.form}({', '.join(map(str, hit.values))})" for hit in hits)))
        status = "pending" if entry.id else "libxse-placeholder"
        add("fn", entry.name, header, "S17" if hits else "", status, libxse_id=entry.id, note="; ".join(notes))
    for function in [*compare.helper_differences(libxse, commonlib, pairs, entries), *compare.free_function_differences(libxse, commonlib, entries)]:
        add("helper", function.qualified(), function.file)

    for enum in compare.enum_differences(libxse, commonlib, pairs)[1]:
        notes = [f"libxse only: {', '.join(list(enum['libxse_only'])[:12])}"] if enum["libxse_only"] else []
        notes += [f"FO4-CommonLib only: {', '.join(list(enum['cl_only'])[:12])}"] if enum["cl_only"] else []
        notes += [f"values: {', '.join(f'{n} {left} / {right}' for n, (left, right) in list(enum['values'].items())[:6])}"] if enum["values"] else []
        add("enum", enum["name"], libxse.types[enum["name"]].file, status="exists" if spelling_only(enum) else "pending", note="; ".join(notes))

    fixes, places, fix_ids = defaultdict(list), {}, {}
    for name, left, right in compare.size_differences(libxse, commonlib)[1]:
        fixes[name].append(f"size {'/'.join(f'0x{n:X}' for n in left)}, FO4-CommonLib {'/'.join(f'0x{n:X}' for n in right)}")
    offsets, slots, unnamed = compare.layout_differences(libxse, commonlib, pairs)
    for name, moves in offsets:
        # a size goes by the bare name, and one class is one row
        target = fixes.pop(compare.bare(name), [])
        shown = ", ".join(f"{member} 0x{left:X} / 0x{right:X}" for member, left, right in moves[:6]) + (f" and {len(moves) - 6} more" if len(moves) > 6 else "")
        fixes[name] += [*target, f"offsets {shown}"]
    for name, virtuals in slots:
        fixes[name].append("slots " + ", ".join(f"{method} {left} / {right}" for method, left, right in virtuals))
    for name in fixes:
        places[name] = "S17"
    for name, ours, offset, theirs, kind in unnamed:
        fixes[name].append(f"0x{offset:X} {ours} is {kind} {theirs}")
    for value, theirs, ours in compare.signature_differences(libxse, commonlib, entries, relocations)[1]:
        fixes[theirs.qualified()].append(f"ID {value}: ({', '.join(theirs.params)}), FO4-CommonLib {ours.qualified()}({', '.join(ours.params)})")
        places[theirs.qualified()], fix_ids[theirs.qualified()] = "S17", value
    for entry, hits in compare.swapped_ids(entries, users, relocations):
        fixes[entry.name].append(f"ID {entry.id} is FO4-CommonLib's {', '.join(hit.function.qualified() for hit in hits)}")
        places[entry.name], fix_ids[entry.name] = "S17", entry.id
    for name, notes in fixes.items():
        known = libxse.types.get(name) or next((found_ for full, found_ in libxse.types.items() if compare.bare(full) == name), None)
        add("fix", name, known.file if known else "", places.get(name, ""), libxse_id=fix_ids.get(name), note="; ".join(notes))

    for kind, table in compare.table_differences(libxse.tree, commonlib.tree).items():
        for name, ids in table["missing"].items():
            extra = f"and {', '.join(map(str, ids[1:]))}" if len(ids) > 1 else ""
            add(kind.lower(), name, slice_="S18", libxse_id=ids[0], note=extra)
    for commit in commits:
        score = "" if commit.score is None else f"; {commit.score:.0%} of its lines and IDs are in FO4-CommonLib"
        add("commit", commit.hash, slice_="S17", note=f"{commit.date} {commit.subject}{score}")

    for name, defined in libxse.types.items():
        kind = "enum" if defined.kind.startswith("enum") else "type"
        for row_kind in {kind, "type"}:
            found.hashes[("libxse", row_kind, 0, name)] = digest(defined.text)
    for entry in entries:
        found.hashes[("libxse", "fn", entry.id, entry.name)] = digest(str(entry.id) + "".join(source_text(user) for user in users.get(entry.name, [])[:1]))
    for function in libxse.library.functions:
        found.hashes.setdefault(("libxse", "helper", 0, function.qualified()), digest(source_text(function)))
    by_function = defaultdict(list)
    for relocation in relocations:
        if relocation.function:
            by_function[relocation.function.qualified()].append(relocation)
    found.relocations = dict(by_function)
    found.marked = compare.marked_lines(commonlib)
    return found


def source_text(function: cpp.Function) -> str:
    """
    A function's declaration and body as one text.
    """
    return f"{function.returns} {function.name}({', '.join(function.params)}) {function.body or ''}"


def merge(rows: list[Row], found: Findings) -> list[Row]:
    """
    Adds a row for each item that has none, and the source's hash to each ported row without one. A row that exists
    is a decision: nothing else in it changes. Returns the added rows.
    """
    known = {key(row) for row in rows}
    added = [row for row_key, row in found.rows.items() if row_key not in known]
    rows += added
    for row in rows:
        if row["status"] == "ported" and "src_hash" not in row and key(row) in found.hashes:
            row["src_hash"] = found.hashes[key(row)]
    return added


def check(rows: list[Row], found: Findings) -> list[str]:
    """
    Every problem in the ledger: a bad or repeated row, an item without a row, an open row whose item FO4-CommonLib
    now has, and a ported row that no longer matches FO4-CommonLib's header or libxse's declaration.
    """
    wrong = []
    for row in rows:
        wrong += [f"{row.get('kind')} {row.get('name')}: {problem}" for problem in problems(row)]
    if wrong:
        return wrong
    counted = Counter(key(row) for row in rows)
    wrong += [f"{row_key[1]} {row_key[3]}: {count} rows" for row_key, count in counted.items() if count > 1]
    wrong += [f"{row_key[1]} {row_key[3]}: no row, run update" for row_key in found.rows if row_key not in counted]
    for row in rows:
        label = f"{row['kind']} {row['name']}"
        if row.get("marker") and not (row["kind"] == "fn" and row["status"] == "ported"):
            wrong += [f"{label}: {problem}" for problem in check_marker(row, found)]
        if row["source"] == "libxse" and row["kind"] in DETECTED and row["status"] in OPEN and key(row) not in found.rows:
            wrong.append(f"{label}: {row['status']}, but FO4-CommonLib has it or libxse dropped it")
        if row["status"] != "ported":
            continue
        if row.get("src_hash") and found.hashes.get(key(row), row["src_hash"]) != row["src_hash"]:
            wrong.append(f"{label}: libxse changed it after it was ported")
        if row["kind"] == "fn":
            wrong += [f"{label}: {problem}" for problem in check_relocation(row, found)]
    return wrong + stale(rows, found.marked) + unproven(rows, found.marked)


def by_name(marked: list[Marked]) -> dict[str, list[Marked]]:
    """
    The headers' markers by the function or variable they stand by.
    """
    found: dict[str, list[Marked]] = defaultdict(list)
    for item in marked:
        found[item.name].append(item)
    return dict(found)


def lines_of(row: Row, known: dict[str, list[Marked]]) -> list[Marked]:
    """
    The markers of what a row names: by its name in FO4-CommonLib and its IDs. For a type, those of the functions inside
    it, or next to it in its namespace, that hold the row's IDs. A hook site has one for its function and one for its callee.
    """
    name = re.sub(r" ?\(.*$", "", str(row.get("cl_name") or "")).removeprefix("RE::")
    wanted = wanted_numbers({"ids": row.get("ids") or {}})
    here = known.get(name, [])
    if name.startswith("HookSites::"):
        return here
    # a line that binds VR by its ID doesn't hold the address a row can give
    flat = wanted_numbers({"ids": {**(row.get("ids") or {}), "vr": None}})
    for numbers in (wanted, flat):
        if holding := [item for item in here if numbers and numbers <= item.values]:
            return holding
    if wanted and name:
        for scope in (name, name.rpartition("::")[0]):
            if inside := [item for other, some in known.items() if scope and other.startswith(f"{scope}::") for item in some if wanted <= item.values]:
                return inside
    # a name can have overloads, each with IDs of its own
    return here if not wanted else []


def stale(rows: list[Row], marked: list[Marked]) -> list[str]:
    """
    The rows whose reading agreed with something the header doesn't say any more: its name, arguments, result or comment
    changed since. It has to be read again, or the reading's hash renewed by whoever saw that the meaning is the same.
    """
    known = by_name(marked)
    found = []
    for row in rows:
        if not agrees(row.get("reading")):
            continue
        lines = lines_of(row, known)
        if lines and row["reading"].get("declared") not in {line.declared for line in lines}:
            found.append(f"{row['kind']} {row['name']}: the declaration changed after its reading of {row['reading'].get('date')}: read it again")
    return found


def unproven(rows: list[Row], marked: list[Marked]) -> list[str]:
    """
    The lines of the headers marked as tested or verified that no row proves, and those marked as verified without a row
    whose reading agrees. A line nobody wrote a row for is one nobody can check.
    """
    known = by_name(marked)
    proven = {(line.file, line.line) for row in rows if enough(row.get("proof") or {}) for line in lines_of(row, known)}
    read = {(line.file, line.line) for row in rows if agrees(row.get("reading")) for line in lines_of(row, known)}
    found = []
    for line in marked:
        where, place = f"{line.name} ({line.file.rpartition('/')[2]}:{line.line})", (line.file, line.line)
        if line.marker in SEEN and place not in proven:
            found.append(f"{where}: {line.marker}, and no row proves it")
        if line.marker == "verified" and place not in read:
            found.append(f"{where}: verified, and no row has a reading that agrees")
    return found


def wanted_numbers(row: Row) -> set[int]:
    """
    The numbers a row's binding holds: its Address Library IDs, and its VR address where the row gives one.
    """
    ids = row.get("ids", {})
    wanted = {value for which, value in ids.items() if which != "vr" and isinstance(value, int) and value}
    vr = ids.get("vr")
    return wanted | ({int(vr, 16)} if isinstance(vr, str) and vr.startswith("0x") else set())


def check_marker(row: Row, found: Findings) -> list[str]:
    """
    Whether a row that isn't a ported function has the marker of the line it names: of its global, hook site or
    function, by name and then by the row's IDs; of a type, a line inside it that holds the row's IDs. A row that names
    no marked line passes: its marker says how a type or a layout was proven, which no line of the header repeats. So does
    a layout that is `checked`: what a function's argument means can be less proven than that the function works.
    """
    if row["kind"] == "layout" and row["marker"] == "checked":
        return []
    name = re.sub(r"\(.*$", "", str(row.get("cl_name", ""))).removeprefix("RE::")
    wanted = wanted_numbers(row)
    here = [marked for marked in found.marked if name and marked.name == name]
    holding = [marked for marked in here if wanted and wanted <= marked.values] or here
    if not holding and name and wanted:
        holding = [marked for marked in found.marked if marked.name.startswith(f"{name}::") and wanted <= marked.values]
    if holding and row["marker"] not in {marked.marker for marked in holding}:
        return [f"the marker is {holding[0].marker}, the ledger says {row['marker']}"]
    return []


def check_relocation(row: Row, found: Findings) -> list[str]:
    """
    Whether the function a ported row names binds the row's IDs, with the row's marker.
    """
    name = str(row["cl_name"]).removeprefix("RE::")
    here = found.relocations.get(name, [])
    if not here:
        return [f"no relocation in {name}"]
    wanted = {value for which, value in row["ids"].items() if which != "vr" and isinstance(value, int)}
    vr = row["ids"].get("vr")
    if isinstance(vr, str) and vr.startswith("0x"):
        wanted.add(int(vr, 16))
    holding = [relocation for relocation in here if wanted <= set(relocation.values)]
    if not holding:
        return [f"{name} doesn't bind {sorted(wanted)}"]
    if row["marker"] not in {relocation.marker for relocation in holding}:
        return [f"the marker is {holding[0].marker or 'missing'}, the ledger says {row['marker']}"]
    return []


def proofs(rows: list[Row]) -> str:
    """
    How many tested bindings have which proof, and how many of them are verified, in one line.
    """
    seen = [row for row in rows if row.get("marker") in SEEN and row["kind"] in PROVEN and "proof" in row]
    counts = Counter(row["proof"]["kind"] for row in seen)
    verified = sum(row["marker"] == "verified" for row in seen)
    return "Proof of the tested bindings: " + ", ".join(f"{name} {counts[name]}" for name in PROOFS if counts[name]) + f"; {verified} of them verified"


def coverage(rows: list[Row]) -> str:
    """
    A table of the rows per slice and status, the numbered slices first.
    """
    statuses = [status for status in STATUSES if any(row["status"] == status for row in rows)]
    counts = defaultdict(Counter)
    for row in rows:
        counts[row["slice"]][row["status"]] += 1
    ordered = sorted(counts, key=lambda name: (0, int(name[1:])) if re.fullmatch(r"S\d+", name) else (1, 0))
    lines = ["| Slice | " + " | ".join(statuses) + " | Total |", "|---|" + "---:|" * (len(statuses) + 1)]
    for name in ordered:
        lines.append(f"| {name} | " + " | ".join(str(counts[name][status] or "") for status in statuses) + f" | {sum(counts[name].values())} |")
    totals = Counter(row["status"] for row in rows)
    lines.append("| **All** | " + " | ".join(str(totals[status]) for status in statuses) + f" | {len(rows)} |")
    return "\n".join(lines)
