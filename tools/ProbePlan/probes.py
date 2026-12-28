"""The probes as their sources register them, and the plans of plans/ cut down to some of them."""

import re
from collections import defaultdict
from dataclasses import dataclass, field

from tools.LibxseSync import cpp

REGISTRATION = re.compile(r'\bREBENCH_PROBE\(\s*"([^"]+)",\s*"([^"]+)",\s*Safety::(\w+)')
DESCRIPTION = re.compile(r'\.description = (?:"(?:[^"\\]|\\.)*"\s*)+')
NEEDS = re.compile(r"\.needs = \{([^{}]*)\}")
SETUP = "setup/"
# a slice of which a plan takes at least this many probes, and all it could, is written as a group
GROUP = 3


@dataclass
class Probe:
    """
    One registered probe. `text` is its registration without comments and description, `game` the one game a probe of
    src/vr or src/flat is built for.
    """

    name: str
    file: str
    safety: str
    by_name: bool
    opt_in: bool
    set_up: bool
    needs: tuple[str, ...]
    game: str
    text: str


@dataclass
class Section:
    """
    A plan's section: its entries in order, and those its groups leave out with the reason the plan gives.
    """

    name: str
    entries: list[str] = field(default_factory=list)
    left_out: dict[str, str] = field(default_factory=dict)


def registered(files: dict[str, str]) -> dict[str, Probe]:
    """
    Every probe of the sources by "<slice>/<name>", in the order of the files.
    """
    found = {}
    for path, text in sorted(files.items()):
        code, _ = cpp.strip_code(text)
        for match in REGISTRATION.finditer(text):
            at = text.index("(", match.start())
            depth, end = 0, at
            for end in range(at, len(code)):
                depth += {"(": 1, ")": -1}.get(code[end], 0)
                if depth == 0:
                    break
            own = DESCRIPTION.sub("", cpp.normalize(text[at : end + 1]))
            name = f"{match[1]}/{match[2]}"
            needs = NEEDS.search(own)
            folder = re.search(r"(?:^|/)(vr|flat)/", path)
            found[name] = Probe(
                name=name,
                file=path,
                safety=match[3],
                by_name=".byName = true" in own,
                opt_in=".atLoadOptIn = true" in own,
                set_up=".setUp = true" in own,
                needs=tuple(re.findall(r'"([^"]+)"', needs[1])) if needs else (),
                game=folder[1] if folder else "",
                text=own,
            )
    return found


def read_plan(text: str) -> list[Section]:
    """
    A plan's sections, as the bench reads them (src/core/probe/Plan.cpp): entries by line or comma, `[name]` for a section,
    `!` for what its groups leave out.
    """
    sections = [Section("")]
    for line in text.splitlines():
        entries, _, comment = line.partition("#")
        for entry in filter(None, map(str.strip, entries.split(","))):
            if entry.startswith("["):
                sections.append(Section(entry[1:-1].strip()))
            elif entry.startswith("!"):
                sections[-1].left_out[entry[1:].strip()] = comment.strip()
            else:
                sections[-1].entries.append(entry)
    return sections


def takes(entry: str, probe: Probe) -> bool:
    """
    Whether an entry of a plan stands for a probe: its name, or a group, which leaves out the by-name and crashy ones.
    """
    if not entry.startswith("@") and not entry.endswith("*"):
        return entry == probe.name
    if probe.by_name or probe.set_up or probe.safety == "Crashy":
        return False
    return entry[1:] in probe.needs if entry.startswith("@") else probe.name.startswith(entry[:-1])


def grouped(some: list[Probe], known: dict[str, Probe]) -> list[str]:
    """
    The entries for the probes a group gave: those of a slice as `slice/*` when that takes them and no other.
    """
    slices = defaultdict(list)
    for probe in some:
        slices[probe.name.partition("/")[0]].append(probe.name)
    entries = []
    for name, probes in slices.items():
        whole = sum(takes(f"{name}/*", probe) for probe in known.values())
        entries += [f"{name}/*"] if len(probes) >= GROUP and len(probes) == whole else probes
    return entries


def narrowed(sections: list[Section], wanted: set[str], known: dict[str, Probe]) -> tuple[list[str], set[str]]:
    """
    A plan with only the wanted probes, each in every place the plan has it, behind the set-up steps of its section; and
    the wanted probes it has. A section without one is left out, and so is the step that waits for the wands where no
    probe needs them, as the section would stop there when nobody poses them.
    """
    entries, placed = [], set()
    for section in sections:
        out = {probe.name for probe in known.values() if any(takes(entry, probe) for entry in section.left_out)}
        taken, steps, needs = set(out), [], set()
        for entry in section.entries:
            if entry.startswith(SETUP):
                steps.append(entry)
                continue
            single = entry in known
            had = [probe for probe in known.values() if takes(entry, probe) and (single or probe.name not in taken)]
            some = [probe for probe in had if probe.name in wanted]
            # a group runs its Safe probes first
            some.sort(key=lambda probe: probe.safety != "Safe")
            steps += [probe.name for probe in some] if single else grouped(some, known)
            taken |= {probe.name for probe in had}
            placed |= {probe.name for probe in some}
            needs |= {need for probe in some for need in probe.needs}
        while steps and steps[-1].startswith(SETUP):
            steps.pop()
        if steps:
            entries += [f"[{section.name}]"] if section.name else []
            entries += [step for step in steps if step != f"{SETUP}wands" or "wands" in needs]
    return entries, placed
