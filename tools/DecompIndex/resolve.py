"""Takes an ID or address of any runtime to 1.10.163, the version of the source tree, and says how sure that is."""

import functools
import json
import re
from dataclasses import dataclass

from tools.DecompIndex import index
from tools.IDMatch.exes import EXES, LIBRARIES
from tools.IDMatch.functions import CACHE, read_functions
from tools.IDMatch.match import common
from tools.LibxseSync import compare, pdb
from tools.LibxseSync.trees import ROOT, SourceError, source_path
from tools.ModREIndex.engine import read_vr_ids
from tools.ModREIndex.image import IMAGE_BASE, Image

BACKLOG = ROOT / "tools" / "IDMatch" / "backlog.jsonl"
# up to here the libraries of 1.10.984 and later keep 1.10.163's IDs
FIRST_NG_ID = 2000000


@dataclass
class Place:
    """
    A target on 1.10.163, with how it was found. `alike` is how alike the code is in both exes, from 0 to 1, None for
    a target of 1.10.163 itself and for data.
    """

    rva: int
    how: str
    alike: float | None = None

    def text(self) -> str:
        """
        The match in words.
        """
        if self.alike is None:
            return self.how
        sure = "sure" if self.alike >= 0.95 else "likely" if self.alike >= 0.7 else "check it with tools/Disasm's diff"
        return f"{self.how}; the code of the two is {self.alike:.2f} alike: {sure}"


@functools.cache
def library(runtime: str) -> dict[int, int]:
    """
    A runtime's IDs with their addresses.
    """
    if runtime == "vr":
        return read_vr_ids()
    return pdb.read_address_library(ROOT / "inputs" / "addresslib" / LIBRARIES[runtime])


@functools.cache
def numbers(runtime: str) -> dict[int, int]:
    """
    A runtime's addresses with their lowest ID.
    """
    found: dict[int, int] = {}
    for number, rva in library(runtime).items():
        found[rva] = min(number, found.get(rva, number))
    return found


@functools.cache
def bound() -> tuple[dict[int, int], dict[int, int]]:
    """
    FO4-CommonLib's pairs: the 1.10.163 ID by the 1.10.984 or 1.11 ID, and by the VR address.
    """
    by_id, by_address = {}, {}
    for path in sorted((source_path("fo4_commonlib") / "CommonLibF4").rglob("*.h")):
        for form, inside in compare.RELOCATION.findall(path.read_text(encoding="utf-8", errors="replace")):
            values = [int(value, 0) for value in re.split(r"[,\s]+", inside.replace("'", "")) if value]
            if form not in ("RelocationID", "VariantID") or len(values) < 2 or not values[0]:
                continue
            by_id.update((value, values[0]) for value in (values[1], *values[3:]) if value)
            if form == "VariantID" and len(values) > 2 and values[2]:
                by_address[values[2]] = values[0]
    return by_id, by_address


@functools.cache
def matched_before() -> dict[int, int]:
    """
    IDMatch's kept matches: the 1.10.163 ID by the 1.10.984 one.
    """
    found = {}
    for line in BACKLOG.read_text(encoding="utf-8").splitlines():
        row = json.loads(line)
        if row["og"]["verdict"] == "match" and row["og"].get("id"):
            found.update((number, row["og"]["id"]) for number in (row["ids"].get("ng"), row["ids"].get("ae")) if number)
    return found


@functools.cache
def functions(runtime: str) -> dict:
    """
    A runtime's functions as IDMatch keeps them; none when its cache was never filled.
    """
    path = ROOT / "inputs" / "exe" / EXES[runtime]
    if not (CACHE / f"{path.stem}.pickle").is_file():
        return {}
    return read_functions(path, Image(path), set(library(runtime).values()))


def alike(runtime: str, there: int, og: int) -> float | None:
    """
    How alike the code of an address and of its 1.10.163 twin is, None when either is no function.
    """
    one, two = functions(runtime).get(there), functions("og").get(og)
    if not one or not two:
        return None
    return 2 * common(one.code, two.code) / (len(one.code) + len(two.code)) if one.code and two.code else 0.0


def by_matcher(runtime: str, rva: int) -> Place:
    """
    The twin IDMatch finds, which takes half a minute.
    """
    from tools.IDMatch import runs

    found = runs.run(runs.Job(runtime, "og", [rva], []))[0][rva]
    if found["verdict"] == "match":
        return Place(int(str(found["rva"]), 16), "IDMatch pairs them", found.get("similarity"))
    others = ", ".join(f"{item['rva']} (ID {item['id']}, {item.get('similarity', 0)} alike)" for item in found.get("candidates", []))
    raise SourceError(f"IDMatch finds no sure twin of {runtime} {rva:#x} on 1.10.163" + (f". It may be {others}" if others else ""))


def resolve(target: str, runtime: str = "og", match: bool = True) -> Place:
    """
    The 1.10.163 address of a target of any runtime: an Address Library ID, or an address as 0x..., with or without
    the image base. `match` allows the matcher where nothing else knows the pair.
    """
    if runtime not in EXES:
        raise SourceError(f"no runtime {runtime}: one of {', '.join(EXES)}")
    try:
        given = int(target, 16) if target.lower().startswith("0x") else None
        number = int(target) if given is None else None
    except ValueError:
        raise SourceError(f"{target} is neither an Address Library ID nor an address as 0x...") from None
    if given is not None:
        given -= IMAGE_BASE if given >= IMAGE_BASE else 0
        if runtime == "og":
            return Place(given, "as given")
        number = numbers(runtime).get(given)
    elif (given := library(runtime).get(number)) is None:
        raise SourceError(f"{EXES[runtime]} has no ID {target}")
    if runtime == "og":
        return Place(given, f"ID {number}")
    by_id, by_address = bound()
    if number is not None and (runtime == "vr" or number < FIRST_NG_ID) and number in library("og"):
        og, how = number, f"both libraries have ID {number}"
    elif number in by_id:
        og, how = by_id[number], f"FO4-CommonLib pairs ID {number} with {by_id[number]}"
    elif runtime == "vr" and given in by_address:
        og, how = by_address[given], f"FO4-CommonLib pairs VR {given:#x} with ID {by_address[given]}"
    elif number in matched_before():
        og, how = matched_before()[number], f"IDMatch's backlog pairs ID {number} with {matched_before()[number]}"
    elif match:
        return by_matcher(runtime, given)
    else:
        raise SourceError(f"nothing pairs {runtime} {target} with 1.10.163")
    if og not in library("og"):
        raise SourceError(f"{how}, which 1.10.163's library doesn't have")
    rva = library("og")[og]
    return Place(rva, how, alike(runtime, given, rva) if match else None)


def owner(rva: int) -> int | None:
    """
    The start of the source tree's function an address is in, None when none has it.
    """
    row = index.connect().execute("select address, size from function where address <= ? order by address desc limit 1", (rva,)).fetchone()
    return row[0] if row and rva < row[0] + max(row[1], 1) else None
