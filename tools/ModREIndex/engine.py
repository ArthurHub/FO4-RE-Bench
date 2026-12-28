"""What is known about a VR address already: its FO4-CommonLib member, Address Library ID and database name."""

import csv
import re
from collections import defaultdict
from pathlib import Path

from tools.LibxseSync import compare
from tools.LibxseSync.trees import ROOT, SourceError, source_path
from tools.ModREIndex.image import IMAGE_BASE
from tools.SiteCheck import sites

VR_CSVS = ROOT / "inputs" / "vr-csv"
NUMBER = r"(0x[0-9A-Fa-f]+|\d+)"
VARIANT_OFFSET = re.compile(rf"REL::VariantOffset\s*[({{]\s*{NUMBER}\s*,\s*{NUMBER}\s*,\s*{NUMBER}")
# a relocation kept as a constant: `static constexpr REL::ID SetTransformID{ 1387039 };`
NAMED = re.compile(rf"REL::(ID|RelocationID|Offset)\s+(\w+)\s*[({{]\s*{NUMBER}(?:\s*,\s*\d+\s*,\s*(\d+))?")
SETTING = re.compile(r"inline Setting\*\s*(\w+)\(\)\s*\{\s*return detail::At\((0x[0-9A-Fa-f]+)\)")


def read_vr_ids(path: Path | None = None) -> dict[int, int]:
    """
    VR addresses by Address Library ID, from the newest release of the CSV in inputs/vr-csv/.
    """
    if path is None:
        releases = sorted(VR_CSVS.glob("*/version-1-2-72-0.csv"), key=lambda p: [int(n) for n in re.findall(r"\d+", p.parent.name)])
        if not releases:
            raise SourceError(f"{VR_CSVS} has no release: run tools/setup_inputs.py")
        path = releases[-1]
    with path.open(encoding="utf-8") as file:
        rows = list(csv.reader(file))[2:]
    return {int(row[0]): int(row[1], 16) for row in rows if len(row) >= 2}


def read_database() -> dict[int, tuple[str, int]]:
    """
    The address-library database's name and mapping status (4 identical code to 0 unknown) by VR address.
    """
    found = {}
    with (source_path("address_library_db") / "fo4_database.csv").open(encoding="utf-8", errors="replace") as file:
        for row in csv.reader(file):
            if len(row) < 5 or not row[2].startswith("0x"):
                continue
            status, name = int(row[3] or 0), row[4].strip()
            if re.match(r"(?:DAT|FUN|PTR|LAB|SUB|thunk_FUN)_", name):
                # Ghidra's placeholder for no name
                name = ""
            rva = int(row[2], 16) - IMAGE_BASE
            if rva not in found or (bool(name), status) > (bool(found[rva][0]), found[rva][1]):
                found[rva] = (name, status)
    return found


TABLE_PART = re.compile(r"REL::(ID|RelocationID|VariantID)\s*[({]\s*([^)}]*?)\s*[)}]")


def table_entry_rvas(declaration: str, body: str, ids: dict[int, int]) -> list[int | None]:
    """
    The VR address of each part of an ID table entry: an ID or a RelocationID's VR ID (its third value, else its
    first) through the VR library, a VariantID's VR offset as it is. An entry written as `REL::X name{ values }` is
    one part of the declared kind.
    """
    parts = TABLE_PART.findall(body)
    if not parts:
        kind = re.search(r"REL::(ID|RelocationID|VariantID)\b", declaration)
        parts = [(kind.group(1) if kind else "RelocationID", body.strip("{} "))]
    rvas = []
    for kind, text in parts:
        values = [int(value, 0) for value in re.split(r"[,\s]+", text.replace("'", "")) if value]
        if kind == "VariantID":
            rvas.append(values[2] if len(values) > 2 and values[2] else None)
        else:
            rvas.append(ids.get(values[2] if kind == "RelocationID" and len(values) > 2 and values[2] else values[0]) if values else None)
    return rvas


def commonlib_members(side: compare.Side, ids: dict[int, int]) -> dict[int, list[str]]:
    """
    FO4-CommonLib's members by the VR address they resolve to: relocations, hook sites, settings and the ID tables.
    An ID goes through the CSV, a VariantID's and VariantOffset's third value is the VR offset as is.
    """
    found: dict[int, list[str]] = defaultdict(list)

    def add(rva: int | None, name: str) -> None:
        if rva and name not in found[rva]:
            found[rva].append(name)

    for item in compare.relocations(side):
        name = f"RE::{item.function.qualified()}" if item.function else f"{Path(item.file).name}:{item.line}"
        if item.form == "Offset":
            add(item.values[0], name)
        elif item.form == "VariantID" and len(item.values) > 2:
            add(item.values[2], name)
        else:
            # a RelocationID's third value is VR's own ID, where it has one
            add(ids.get(item.values[2] if len(item.values) > 2 and item.values[2] else item.values[0]), name)
    declared = sites.read(side.tree.files).sites
    for site in declared:
        if function := site.function.get("vr"):
            add(function + site.offset["vr"], f"RE::{site.name}")
            add(site.target.get("vr"), f"RE::{site.name} callee")
    # a site's VariantOffset is a place in its function, no address
    of_sites = {site.file for site in declared}
    for path, text in side.tree.files.items():
        stem = Path(path).stem
        if path.endswith(tuple(ours for _, ours in compare.TABLES.values())):
            table = stem.removesuffix("_IDs")
            for match in compare.TABLE_ENTRY.finditer(text):
                for i, rva in enumerate(table_entry_rvas(match.group(0), match.group(2), ids)):
                    add(rva, f"RE::{table}::{match.group(1)}" + (f"[{i}]" if table == "VTABLE" else ""))
            continue
        for number, line in enumerate(text.splitlines(), 1):
            code = line.partition("//")[0]
            for match in VARIANT_OFFSET.finditer(code) if path not in of_sites else ():
                around = [f for f in side.library.functions if f.file == path and f.body and f.body_line <= number <= f.body_line + f.body.count("\n")]
                add(int(match.group(3), 0), f"RE::{around[-1].qualified()}" if around else f"{stem}.h:{number}")
            for match in NAMED.finditer(code):
                value = int(match.group(3), 0)
                # as above, a RelocationID's third value is VR's own ID
                add(value if match.group(1) == "Offset" else ids.get(int(match.group(4) or 0) or value), f"RE::{stem}::{match.group(2)}")
            for match in SETTING.finditer(code):
                add(int(match.group(2), 16), f"RE::{stem}::{match.group(1)}")
    return dict(found)


class Types:
    """
    The game types FO4-CommonLib, libxse and the exe's RTTI know, looked up by a mod's spelling of the name.
    """

    # what a mod leaves off a type's name in a constant: `kBody_...` is hknpBody, `kCollisionObject_...` bhkNPCollisionObject
    PREFIXES = ("", "hknp", "bhknp", "bhk", "hk")

    def __init__(self, sides: list[compare.Side], rtti: set[str] = frozenset()):
        every = [*(name for side in sides for name in side.types), *sorted(rtti)]
        self.names: dict[str, str] = {}
        self.qualified = {name.lower(): name for name in reversed(every)}
        owners = set(every)
        for name in every:
            scope, _, bare = name.rpartition("::")
            # a nested type's bare name (Entry, Index, Info) is also every mod's own struct
            if scope not in owners and not name.startswith("F4SE::") and re.search(r"[a-z][A-Z]|^(?:hk|bhk|Ni|BS|TES|BGS)", bare):
                self.names.setdefault(bare.lower(), name)
        self.fields: dict[tuple[str, int], list[str]] = defaultdict(list)
        self.types = sides[0].types if sides else {}
        for name, found in self.types.items():
            for member in found.members:
                if member.offset is not None and not compare.UNNAMED.match(member.name):
                    self.fields[loose(member.name), member.offset].append(f"RE::{name}::{member.name}")
        self.sizes = {(name.removeprefix("RE::"), size) for name, size, _, _ in sides[0].library.sizes} if sides else set()

    def find(self, spelled: str, guess: bool = False) -> str:
        """
        The qualified name of the type a mod means, empty when there is none. `guess` also tries Havok's prefixes.
        """
        name = spelled.removeprefix("RE::").lower()
        if "::" in name:
            return self.qualified.get(name, "")
        return next((self.names[prefix + name] for prefix in (self.PREFIXES if guess else ("",)) if prefix + name in self.names), "")

    def member(self, type_name: str, offset: int, field: str) -> list[str]:
        """
        FO4-CommonLib's members that have a mod's field name at its offset: of the type when it has one, else of any
        type, since PlayerCharacter's VR fields are in structs of their own. The offset alone proves nothing: many
        comments give flat offsets.
        """
        if field == "sizeof":
            return [f"sizeof(RE::{type_name})"] if (type_name, offset) in self.sizes else []
        found = self.fields.get((loose(field), offset), [])
        own = [name for name in found if name.startswith(f"RE::{type_name}::")]
        return own or (found if len(loose(field)) > 8 else [])


def loose(name: str) -> str:
    """
    A field's name without case, underscores and prefixes, to compare two spellings.
    """
    return re.sub(r"^m_|_", "", name.rpartition("::")[2].rpartition(".")[2]).lower()
