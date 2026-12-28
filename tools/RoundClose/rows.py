"""What a round's close reads: the drafts of ledger rows and the probes' results."""

import json
from dataclasses import dataclass
from pathlib import Path

from tools.LibxseSync import ledger
from tools.LibxseSync.trees import ROOT, SourceError

RESULTS = ROOT / "results"
# the results file of each exe
FILES = {"vr": "vr-1.2.72", "og": "flat-1.10.163", "ng": "flat-1.10.984", "ae": "flat-1.11.240"}
# what a draft may have besides a ledger row's own fields: the exes' evidence as text, the probes that judge it (all of
# them, or by exe), whether the row is new, and whether a closed row may be changed again
DRAFT_FIELDS = (*ledger.FIELDS, "exe", "probes", "by", "new", "reopen")
CLOSED = ("ported", "exists")

Draft = dict[str, object]


@dataclass
class Outcome:
    """
    One probe's latest outcome on one exe.
    """

    status: str
    at: str
    message: str
    notes: dict[str, str]


Results = dict[str, dict[str, Outcome]]


def runtime(exe: str) -> str:
    """
    How the ledger's evidence names an exe: `vr`, or a flat version's number.
    """
    return "vr" if exe == "vr" else FILES[exe].removeprefix("flat-")


def read_outcomes(path: Path) -> dict[str, Outcome]:
    """
    A results file's outcomes by probe.
    """
    try:
        probes = json.loads(path.read_text(encoding="utf-8"))["probes"]
    except (OSError, ValueError, KeyError, TypeError) as error:
        raise SourceError(f"{path} is no results file: {error}") from error
    return {
        probe: Outcome(item["status"], item["at"], item.get("message") or "", {key: str(value) for key, value in (item.get("notes") or {}).items()})
        for probe, item in probes.items()
    }


def read_results(since: str = "", folder: Path = RESULTS, others: list[str] | None = None) -> Results:
    """
    The outcomes by exe and probe, only those from a UTC time on when one is given. An exe without a file has none.
    `others` are results files of further sessions, as `<exe>=<file>`: a probe that passed there passed, for the ones a
    mod of the last session kept from judging.
    """
    found: Results = {exe: read_outcomes(path) if (path := folder / f"{name}.json").is_file() else {} for exe, name in FILES.items()}
    for other in others or []:
        exe, _, path = other.partition("=")
        if exe not in FILES or not path:
            raise SourceError(f"{other}: give <{'|'.join(FILES)}>=<results file>")
        for probe, outcome in read_outcomes(Path(path)).items():
            if outcome.status == "passed" and (probe not in found[exe] or found[exe][probe].status != "passed"):
                found[exe][probe] = outcome
    return {exe: {probe: outcome for probe, outcome in probes.items() if outcome.at >= since} for exe, probes in found.items()}


def read_drafts(path: Path) -> list[Draft]:
    """
    A file of row drafts, checked for what a typing error does to them.
    """
    try:
        drafts = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise SourceError(f"{path}: {error}") from error
    if not isinstance(drafts, list) or not all(isinstance(item, dict) for item in drafts):
        raise SourceError(f"{path} has to be a list of rows")
    wrong = []
    for item in drafts:
        missing = [name for name in ("name", "kind", "status") if not item.get(name)]
        unknown = [name for name in item if name not in DRAFT_FIELDS]
        if missing or unknown:
            wrong.append(f"{item.get('kind')} {item.get('name')}: " + "; ".join([f"no {name}" for name in missing] + [f"unknown field {name}" for name in unknown]))
    if wrong:
        raise SourceError(f"{path}:\n  " + "\n  ".join(wrong))
    return drafts


def write_drafts(path: Path, drafts: list[Draft]) -> None:
    """
    Writes the drafts back as they were read.
    """
    path.write_text(json.dumps(drafts, indent=1, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")


def label(row: Draft) -> str:
    """
    A row by its kind and name.
    """
    return f"{row['kind']} {row['name']}"


def judges(draft: Draft, exe: str) -> list[str]:
    """
    The probes a draft says judge it on an exe. `by` says it by exe, with `ae` for every flat version it doesn't name;
    without it, `probes` counts for all. None on an exe that doesn't have the function or global.
    """
    if ledger.lacks(draft, exe):
        return []
    if by := draft.get("by"):
        return list(by.get(exe, by.get("ae", []) if exe != "vr" else []))
    return list(draft.get("probes") or [])


def passed(draft: Draft, exe: str, results: Results) -> list[tuple[str, Outcome]]:
    """
    Those of a draft's probes on an exe that passed there.
    """
    return [(name, outcome) for name in judges(draft, exe) if (outcome := results[exe].get(name)) and outcome.status == "passed"]
