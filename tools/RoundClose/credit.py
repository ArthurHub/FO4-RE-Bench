"""Which probe judges a binding: the ones whose code calls it, and the ones whose results say how often the engine did.

A row that lists the probes of its round proves nothing for a binding none of them reached. The probes' source says what
they call, through the functions and classes of their file; the notes of a watching probe say what they saw.
"""

import re
from collections import defaultdict
from dataclasses import dataclass, field

from tools.LibxseSync import cpp
from tools.RoundClose.rows import Draft, Results

PROBE = re.compile(r'REBENCH_PROBE\(\s*"([^"]+)",\s*"([^"]+)"')
STRING = re.compile(r'"(?:[^"\\\n]|\\.)*"')
INCLUDE = re.compile(r'^#include "([^"]+)"', re.M)
# what a watching probe notes for a binding the engine called, and what one notes that judged nothing
CALLED = re.compile(r"\b([1-9]\d*) calls?\b")
UNJUDGED = re.compile(r"^(?:0 calls?\b|none\b|not (?:judged|called|reached))", re.I)


@dataclass
class Credit:
    """
    The probes for one row. `calls` name the binding with its class, or are the row's own claim; `maybe` call a method of
    the same name on some object; `sees` is by exe, from the notes; `denies` too, where the notes say it wasn't judged.
    """

    calls: list[str] = field(default_factory=list)
    maybe: list[str] = field(default_factory=list)
    sees: dict[str, list[str]] = field(default_factory=lambda: defaultdict(list))
    denies: dict[str, list[str]] = field(default_factory=lambda: defaultdict(list))


def probe_code(files: dict[str, str]) -> dict[str, str]:
    """
    The code each probe runs, by "<slice>/<name>": what its registration names, and everything of its file, and of the
    given files it includes, that this leads to.
    """
    bodies = {}
    for path, text in files.items():
        library = cpp.scan_library({path: text})
        found = defaultdict(str)
        for function in library.functions:
            found[function.name] += f"{function.body or ''}\n"
            # a probe that names a class can reach its methods
            owner = function.owner.rpartition("::")[2] if function.owner else ""
            found[owner] += f"{function.body or ''}\n" if owner else ""
        bodies[path] = dict(found)
    code = {}
    for path, text in files.items():
        known = dict(bodies[path])
        for name in INCLUDE.findall(text):
            for other, found in bodies.items():
                if other != path and other.rpartition("/")[2] == name.rpartition("/")[2]:
                    known = {**found, **known}
        probes = list(PROBE.finditer(text))
        for i, match in enumerate(probes):
            end = probes[i + 1].start() if i + 1 < len(probes) else len(text)
            whole = STRING.sub('""', text[match.end() : end])
            seen, todo = set(), re.findall(r"\b\w+\b", whole)
            while todo:
                word = todo.pop()
                if word in seen or word not in known:
                    continue
                seen.add(word)
                whole += "\n" + known[word]
                todo += re.findall(r"\b\w+\b", known[word])
            code[f"{match[1]}/{match[2]}"] = whole
    return code


def names(row: Draft) -> tuple[str, str]:
    """
    A row's binding in FO4-CommonLib: its class without the scopes around it, and the function's own name.
    """
    here, there = (re.sub(r" ?\(.*$", "", str(text or "")).removeprefix("RE::") for text in (row.get("cl_name"), row["name"]))
    # a function that is declared only as a class's virtual can have the class for its name here
    full = there if not here or there.startswith(f"{here}::") else here
    scope, _, name = full.rpartition("::")
    return scope.rpartition("::")[2], name


def claims(row: Draft) -> set[str]:
    """
    The probes a draft says judge it, in lower case: a draft may write its round's name either way.
    """
    return {probe.lower() for probe in row.get("probes") or []}


def credit(row: Draft, code: dict[str, str], results: Results) -> Credit:
    """
    The probes that judge one row.
    """
    found = Credit()
    owner, name = names(row)
    claimed = {probe for probe in (*code, *(probe for probes in results.values() for probe in probes)) if probe.lower() in claims(row)}
    qualified = re.compile(rf"\b{re.escape(owner)}::{re.escape(name)}\b") if owner else re.compile(rf"\b{re.escape(name)}\s*\(")
    method = re.compile(rf"(?:->|\.){re.escape(name)}(?:<[^<>]*>)?\s*\(")
    # what is enough for a probe the draft claims: a call of the name in any spelling, or for a constructor the class
    claim = re.compile(rf"\b{re.escape(owner)}\b" if name in ("ctor", owner) else rf"(?:->|\.|::){re.escape(name)}(?:<[^<>]*>)?\s*\(", re.I)
    for probe, text in code.items():
        if qualified.search(text) or probe in claimed and claim.search(text):
            found.calls.append(probe)
        elif owner != name and method.search(text):
            found.maybe.append(probe)
    full = f"{owner}::{name}" if owner else name
    for exe, probes in results.items():
        for probe, outcome in probes.items():
            if outcome.status != "passed" or probe not in code and probe not in claimed:
                continue
            for title, value in outcome.notes.items():
                if title != full and not title.endswith(f"::{full}") and not title.startswith((f"{full} ", f"{full}(", f"{full},")):
                    continue
                if UNJUDGED.search(value):
                    found.denies[exe].append(probe)
                elif CALLED.search(value):
                    found.sees[exe].append(probe)
    return found


def by_exe(found: Credit, results: Results) -> dict[str, list[str]]:
    """
    The probes to credit on each exe: those that passed there and call the binding or saw it called, without the ones
    whose notes there say they didn't judge it.
    """
    credited = {}
    for exe, probes in results.items():
        some = [name for name in dict.fromkeys([*found.calls, *found.sees[exe]]) if name in probes and probes[name].status == "passed"]
        credited[exe] = sorted(name for name in some if name not in found.denies[exe] or name in found.sees[exe])
    return credited
