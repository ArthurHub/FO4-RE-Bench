"""What changed since a commit: FO4-CommonLib's bindings and classes, and the bench's probes, with formatting and comments
left out; and the probes that judge a changed binding."""

import re
from collections import defaultdict
from dataclasses import dataclass, field

from tools.LibxseSync import cpp, ledger
from tools.LibxseSync.compare import TABLES, Side
from tools.ProbePlan.probes import Probe
from tools.RoundClose import credit

NUMBER = re.compile(r"(?<![\w.])(?:0[xX][0-9A-Fa-f']+|[1-9][\d']*)(?![\w.])")
INCLUDE = re.compile(r'^#include "([^"]+)"', re.M)
# a name that more probes than this spell out is no lead to the one that judges it
LEADS = 8
METHOD = "calls a method of that name"


def same(left: str, right: str) -> bool:
    """
    Whether two texts are the same code.
    """
    return left == right or cpp.normalize(left) == cpp.normalize(right)


@dataclass
class Binding:
    """
    A changed function, variable or class of FO4-CommonLib: its ledger rows, and the probes that reach it, each with why;
    or in `many` the probes that name it, where they are too many to say which one judges it.
    """

    name: str
    rows: list[ledger.Row] = field(default_factory=list)
    probes: dict[str, str] = field(default_factory=dict)
    many: list[str] = field(default_factory=list)

    def on(self, exe: str) -> bool:
        """
        Whether a game has it: not when each of its rows gives that game no ID.
        """
        return not self.rows or not all(ledger.lacks(row, exe) for row in self.rows)


def code_of(side: Side) -> dict[str, dict[str, set[str]]]:
    """
    A library's code by file and then by the qualified name of the function, variable or class it belongs to. A class is its
    bases, members, constants, values and size, without its functions.
    """
    found = defaultdict(lambda: defaultdict(set))
    for function in side.library.functions:
        head = f"{function.returns} ({', '.join(function.params)}) {function.static} {function.virtual} {function.slot}"
        found[function.file][function.qualified()].add(f"{head} {cpp.normalize(function.body or ';')}")
    split = {path: text.splitlines() for path, text in side.tree.files.items()}
    for variable in side.library.variables:
        # the generated tables of IDs have thousands, and no row or probe goes by one
        if not variable.file.endswith(tuple(ours for _, ours in TABLES.values())):
            found[variable.file][variable.name].add(cpp.normalize("\n".join(split[variable.file][variable.line - 1 : variable.end])))
    for some in side.library.types:
        members = [(member.type, member.name, member.offset) for member in some.members]
        found[some.file][some.name].add(f"{some.kind} {some.bases} {members} {some.constants} {some.enumerators}")
    for name, size, path, _ in side.library.sizes:
        found[path][name].add(f"size {size}")
    return found


def changed_names(before: Side, after: Side) -> tuple[dict[str, str], list[str]]:
    """
    The names whose code is new or not what it was, with the code they have now, wherever they moved to; and the files with a
    change that none of these names holds, such as a macro.
    """
    old, new = code_of(before), code_of(after)

    def by_name(files: dict[str, dict[str, set[str]]]) -> dict[str, set[str]]:
        found = defaultdict(set)
        for names in files.values():
            for name, code in names.items():
                found[name] |= code
        return found

    was, now = by_name(old), by_name(new)
    names = {name: "\n".join(sorted(code - was.get(name, set()))) for name, code in now.items() if code - was.get(name, set())}
    elsewhere = []
    for path, text in after.tree.files.items():
        if not same(text, before.tree.files.get(path, "")) and old.get(path, {}) == new.get(path, {}):
            elsewhere.append(path)
    return names, elsewhere


def rows_by_name(rows: list[ledger.Row]) -> dict[str, list[ledger.Row]]:
    """
    The ledger's rows by the name they have in FO4-CommonLib, without its parameters.
    """
    found = defaultdict(list)
    for row in rows:
        found[re.sub(r" ?\(.*$", "", str(row.get("cl_name") or "")).removeprefix("RE::")].append(row)
    return found


def leads(name: str, code: dict[str, str]) -> dict[str, str]:
    """
    The probes whose code names a function with its class, or a class; without one, those that call a method of that name on
    some object, which can be another class's.
    """
    owner, _, own = name.rpartition("::")
    short = f"{owner.rpartition('::')[2]}::{own}" if owner else own
    for why, pattern in (("names it", rf"(?:\b|__){re.escape(short)}\b"), (METHOD, rf"(?:->|\.){re.escape(own)}(?:<[^<>]*>)?\s*\(")):
        spells = re.compile(pattern)
        if found := [probe for probe, body in code.items() if own in body and spells.search(body)]:
            return dict.fromkeys(found, why)
    return {}


def bindings(names: dict[str, str], rows: list[ledger.Row], code: dict[str, str], own: dict[str, str]) -> list[Binding]:
    """
    The changed names with the probes that judge them: those the evidence of their ledger rows names, and where that is none
    of the probes there are, its leads, of many those whose own file names it (`own` is each probe's file). Of a name with
    several rows, the ones whose IDs are in the changed code count; a class has the rows of its members too.
    """
    known, spelled = rows_by_name(rows), {name.lower(): name for name in code}
    members = defaultdict(list)
    for name, some in known.items():
        members[name.rpartition("::")[0]] += [row for row in some if row["kind"] == "layout"]
    found = []
    for name, text in names.items():
        numbers = {int(number.replace("'", ""), 0) for number in NUMBER.findall(text)}
        some = known.get(name, [])
        some = [row for row in some if ledger.wanted_numbers(row) & numbers] or some
        binding = Binding(name, [*some, *members.get(name, [])])
        for row in binding.rows:
            for item in row.get("evidence") or []:
                probe = spelled.get(str(item.get("by", "")).removeprefix("probe ").lower())
                if probe and str(item["by"]).startswith("probe "):
                    binding.probes[probe] = "evidence"
        if not binding.probes:
            some = leads(name, code)
            if len(some) > LEADS and (near := {probe: why for probe, why in some.items() if name.rpartition("::")[2] in own[probe]}):
                some = near
            binding.probes, binding.many = (some, []) if len(some) <= LEADS else ({}, list(some))
        found.append(binding)
    return found


def joined(files: dict[str, str]) -> dict[str, str]:
    """
    The sources with each .cpp that has no probe behind its header's text, so that what a probe includes leads to its code.
    """
    found = dict(files)
    for path, text in files.items():
        header = f"{path.removesuffix('.cpp')}.h"
        if path.endswith(".cpp") and header in files and "REBENCH_PROBE(" not in text:
            found[header] += f"\n{found.pop(path)}"
    return found


def included(files: dict[str, str]) -> dict[str, set[str]]:
    """
    Each source with the files of its own that it includes, at any depth, by path.
    """
    by_name = defaultdict(list)
    for path in files:
        by_name[path.rpartition("/")[2]].append(path)
    direct = {path: {other for name in INCLUDE.findall(text) for other in by_name[name.rpartition("/")[2]]} for path, text in files.items()}
    found = {}
    for path in files:
        seen, todo = set(), [path]
        while todo:
            fresh = direct[todo.pop()] - seen
            seen |= fresh
            todo += fresh
        found[path] = seen - {path}
    return found


def probe_code(files: dict[str, str]) -> dict[str, str]:
    """
    The code each probe leads to, through every file its own includes at any depth.
    """
    depth = included(files)
    probed = {path for path, text in files.items() if "REBENCH_PROBE(" in text}
    direct = {path: {name.rpartition("/")[2] for name in INCLUDE.findall(files[path])} for path in probed}
    # credit follows one step: the rest goes behind a file as includes of it
    whole = dict(files)
    for path in probed:
        further = {other.rpartition("/")[2] for other in depth[path]} - direct[path]
        whole[path] += "".join(f'\n#include "{name}"' for name in sorted(further))
    return credit.probe_code(whole)


def changed_probes(before: dict[str, str], after: dict[str, str], old: dict[str, Probe], new: dict[str, Probe]) -> tuple[set[str], list[str]]:
    """
    The probes of the bench's sources whose registration, or whose code in the functions it leads to, is new or not what it
    was, or that name a changed class or constant of their file or of one it includes; and the changed files that none of
    these probes comes from or includes.
    """
    was, now, depth = probe_code(before), probe_code(after), included(after)
    names = {name for name, probe in new.items() if name not in old or old[name].text != probe.text or not same(was.get(name, ""), now[name])}
    unseen = []
    for path, text in after.items():
        if same(text, before.get(path, "")):
            continue
        library, past = cpp.scan_library({path: text}), cpp.scan_library({path: before.get(path, "")})
        had = {some.name: cpp.normalize(some.text) for some in past.types} | {f"{item.name} =": lines(before[path], item) for item in past.variables}
        have = {some.name: cpp.normalize(some.text) for some in library.types} | {f"{item.name} =": lines(text, item) for item in library.variables}
        words = {name.removesuffix(" =").rpartition("::")[2] for name, code in have.items() if had.get(name) != code} - {""}
        users = [name for name, probe in new.items() if path == probe.file or path in depth[probe.file]]
        if words:
            spells = re.compile(rf"\b(?:{'|'.join(map(re.escape, sorted(words)))})\b")
            names |= {name for name in users if spells.search(now[name]) or spells.search(new[name].text)}
        if not names & set(users):
            unseen.append(path)
    return names, unseen


def lines(text: str, variable: cpp.Variable) -> str:
    """
    A variable's declaration without comments.
    """
    return cpp.normalize("\n".join(text.splitlines()[variable.line - 1 : variable.end]))
