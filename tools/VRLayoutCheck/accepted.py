"""The findings that were looked at and accepted: accepted.toml, matched against what a check finds."""

import tomllib
from pathlib import Path

from tools.LibxseSync.trees import SourceError

ACCEPTED = Path(__file__).resolve().parent / "accepted.toml"
RUNTIMES = {"VR 1.2.72", "1.10.163", "1.10.984", "1.11.240"}


class Finding(str):
    """
    One contradiction: its text, and what it says as a kind and facts. The text also counts functions, which changes
    without the finding changing, so an accepted finding is matched by kind and facts.
    """

    runtime: str
    kind: str
    facts: dict

    def __new__(cls, runtime: str, kind: str, text: str, **facts: object) -> "Finding":
        self = super().__new__(cls, f"{runtime}: {text}")
        self.runtime, self.kind, self.facts = runtime, kind, facts
        return self


def read(path: Path = ACCEPTED) -> list[dict]:
    """
    The entries of the file. Each has to say its class, runtimes, kind and reason.
    """
    try:
        entries = tomllib.loads(path.read_text(encoding="utf-8")).get("accepted", [])
    except tomllib.TOMLDecodeError as error:
        raise SourceError(f"{path.name}: {error}") from error
    for entry in entries:
        missing = [key for key in ("class", "runtimes", "kind", "reason") if not entry.get(key)]
        if missing:
            raise SourceError(f"{path.name}: the entry of {entry.get('class', 'no class')} has no {', '.join(missing)}")
        if unknown := set(entry["runtimes"]) - RUNTIMES:
            raise SourceError(f"{path.name}: {entry['class']} is for {', '.join(sorted(unknown))}, not one of {', '.join(sorted(RUNTIMES))}")
    return entries


def apply(results: list, entries: list[dict], checked: set[str]) -> list[str]:
    """
    Moves each result's accepted findings from `contradicted` to `accepted`, and returns the entries that match
    nothing on a runtime that was checked.
    """
    used: set[tuple[int, str]] = set()
    for result in results:
        left = []
        for finding in result.contradicted:
            at = next((i for i, entry in enumerate(entries) if matches(entry, result.name, finding)), None)
            if at is None:
                left.append(finding)
            else:
                used.add((at, finding.runtime))
                result.accepted.append((finding, entries[at]["reason"]))
        result.contradicted = left
    return [f"{runtime}: {entry['class']}, {entry['kind']}: {entry['reason']}" for i, entry in enumerate(entries) for runtime in entry["runtimes"] if runtime in checked and (i, runtime) not in used]


def matches(entry: dict, name: str, finding: Finding) -> bool:
    """
    Whether an entry is for this finding: the class, the runtime, the kind and every fact.
    """
    facts = {key: value for key, value in entry.items() if key not in ("class", "runtimes", "kind", "reason")}
    return entry["class"] == name and finding.runtime in entry["runtimes"] and entry["kind"] == finding.kind and facts == finding.facts
