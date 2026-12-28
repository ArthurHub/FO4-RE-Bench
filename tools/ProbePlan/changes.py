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
# a parameter with a name: what stands before it, the name, an array's size or a default
PARAMETER = re.compile(r"(?P<type>.*[\s&*>])(?P<name>[A-Za-z_]\w*)(?P<rest>\s*(?:\[[^\]]*\])?\s*(?:=.*)?)", re.S)
# the exes that are tested
GAMES = ("vr", "ae")
# what has a value for each version: og, ng, then VR's and 1.11.240's
BY_GAME = re.compile(r"REL::(?P<form>RelocationID|VariantID|VariantOffset|VariantBytes)\((?P<values>[^()]*,[^()]*)\)")
# code that is new and does nothing by itself (code_of's texts): an enum, a number, a function declared and not made here
INERT = re.compile(r"enum\b|(?!.*REL::)(?:inline|static)\s[^(]*$|.* (?:True|False) False None \(.*\) ;$", re.S)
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
    or in `many` the probes that name it, where they are too many to say which one judges it. `games` are the exes it changed on.
    """

    name: str
    games: set[str] = field(default_factory=lambda: set(GAMES))
    rows: list[ledger.Row] = field(default_factory=list)
    probes: dict[str, str] = field(default_factory=dict)
    many: list[str] = field(default_factory=list)

    def on(self, exe: str) -> bool:
        """
        Whether it changed on a game that has it: not when each of its rows gives that game no ID.
        """
        return exe in self.games and (not self.rows or not all(ledger.lacks(row, exe) for row in self.rows))


def unnamed(params: tuple[str, ...] | list[str], body: str) -> str:
    """
    A function's parameters and body as code, with its parameters numbered: what each is called changes nothing.
    """
    heads = []
    for number, param in enumerate(params):
        if match := PARAMETER.fullmatch(param):
            heads.append(f"{match['type'].strip()} ${number}{match['rest']}")
            body = re.sub(rf"(?<![\w.>]){match['name']}\b", f"${number}", body)
        else:
            heads.append(param)
    return f"({', '.join(heads)}) {cpp.normalize(body)}"


def on_game(code: str, exe: str) -> str:
    """
    The code with each address and each site's bytes as that game reads them: another game's ID can change without a word here.
    """

    def own(match: re.Match) -> str:
        og, ng, *more = [value.strip() for value in match["values"].split(",")]
        if match["form"] == "RelocationID":
            # the third is VR's address, where it isn't 1.10.163's ID
            value = (more[0] if more else og) if exe == "vr" else ng
        else:
            value = (more[0] if more else "") if exe == "vr" else (more[1] if len(more) > 1 else ng)
        return f"{match['form']}({value})"

    return BY_GAME.sub(own, code)


def code_of(side: Side) -> dict[str, dict[str, set[str]]]:
    """
    A library's code by file and then by the qualified name of the function, variable or class it belongs to. A class is its
    bases, its members' types and offsets, its constants and values, without its functions and what its members are called.
    """
    found = defaultdict(lambda: defaultdict(set))
    for function in side.library.functions:
        head = f"{function.returns} {function.static} {function.virtual} {function.slot}"
        found[function.file][function.qualified()].add(f"{head} {unnamed(function.params, function.body or ';')}")
    split = {path: text.splitlines() for path, text in side.tree.files.items()}
    for variable in side.library.variables:
        # the generated tables of IDs have thousands, and no row or probe goes by one
        if not variable.file.endswith(tuple(ours for _, ours in TABLES.values())):
            found[variable.file][variable.name].add(cpp.normalize("\n".join(split[variable.file][variable.line - 1 : variable.end])))
    for some in side.library.types:
        # an enum or a class inside is a type of its own
        members = [(member.type, member.offset) for member in some.members if not member.type.startswith(("enum", "class", "struct", "union", "inline", "static"))]
        found[some.file][some.name].add(f"{some.kind} {some.bases} {members} {some.constants} {some.enumerators}")
    return found


def changed_names(before: Side, after: Side) -> tuple[dict[str, tuple[str, set[str]]], list[str]]:
    """
    The names whose code is new or not what it was, wherever they moved to, with the code they have now and the exes it changed
    on; and the files with a change that no name's code holds, such as a macro. What can't alter a call or a read is left out: what a
    parameter or a member is called, a comment, a new enum or number, a declaration without a body that isn't a virtual.
    """
    old, new = code_of(before), code_of(after)

    def by_name(files: dict[str, dict[str, set[str]]]) -> dict[str, set[str]]:
        found = defaultdict(set)
        for names in files.values():
            for name, code in names.items():
                found[name] |= code
        return found

    was, now = by_name(old), by_name(new)
    names = {}
    for name, code in now.items():
        had = was.get(name, set())
        if fresh := {item for item in code - had if had or not INERT.match(item)}:
            games = {exe for exe in GAMES if {on_game(item, exe) for item in fresh} - {on_game(item, exe) for item in had}}
            names[name] = "\n".join(sorted(fresh)), games
    elsewhere = []
    for path, text in after.tree.files.items():
        if not same(text, before.tree.files.get(path, "")) and old.get(path, {}) == new.get(path, {}):
            if as_written(before, path) == as_written(after, path):
                elsewhere.append(path)
    return names, elsewhere


def as_written(side: Side, path: str) -> list[str]:
    """
    A file's functions and members with the names of their parameters and their own: where only these changed, nothing else did.
    """
    found = [f"{function.params} {cpp.normalize(function.body or '')}" for function in side.library.functions if function.file == path]
    return found + [f"{some.name} {[(member.type, member.name) for member in some.members]}" for some in side.library.types if some.file == path]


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


def bindings(names: dict[str, tuple[str, set[str]]], rows: list[ledger.Row], code: dict[str, str], own: dict[str, str]) -> list[Binding]:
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
    for name, (text, games) in names.items():
        numbers = {int(number.replace("'", ""), 0) for number in NUMBER.findall(text)}
        some = known.get(name, [])
        some = [row for row in some if ledger.wanted_numbers(row) & numbers] or some
        binding = Binding(name, games, [*some, *members.get(name, [])])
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


def reach(files: dict[str, str]) -> dict[str, tuple[str, list[credit.Helper]]]:
    """
    What each probe runs (credit.reach), through every file its own includes at any depth.
    """
    depth = included(files)
    probed = {path for path, text in files.items() if "REBENCH_PROBE(" in text}
    direct = {path: {name.rpartition("/")[2] for name in INCLUDE.findall(files[path])} for path in probed}
    # credit follows one step: the rest goes behind a file as includes of it
    whole = dict(files)
    for path in probed:
        further = {other.rpartition("/")[2] for other in depth[path]} - direct[path]
        whole[path] += "".join(f'\n#include "{name}"' for name in sorted(further))
    return credit.reach(whole)


def as_text(run: tuple[str, list[credit.Helper]]) -> str:
    """
    What a probe runs as one text.
    """
    return "\n".join([run[0], *(helper.body for helper in run[1])])


def pieces(files: dict[str, str], runs: dict[str, tuple[str, list[credit.Helper]]]) -> dict[tuple[str, str], set[str]]:
    """
    The code of the helpers that the probes run and of every class of the sources, by file and name. A class is its members,
    constants and values: its functions are helpers.
    """
    found = defaultdict(set)
    for helper in {id(helper): helper for _, some in runs.values() for helper in some}.values():
        found[helper.file, qualified(helper)].add(unnamed(helper.params, helper.body))
    for path, text in files.items():
        for some in cpp.scan_library({path: text}).types:
            members = [(member.type, member.name) for member in some.members]
            found[path, some.name.rpartition("::")[2]].add(f"{some.kind} {some.bases} {members} {some.constants} {some.enumerators}")
    return found


def qualified(helper: credit.Helper) -> str:
    """
    A helper's name with its class.
    """
    return f"{helper.owner}::{helper.name}" if helper.owner else helper.name


@dataclass
class Changed:
    """
    What changed on the bench's side: the probes whose own code did, each with why; the shared code that did, by "<file>: <names>",
    with the probes that run it; and the changed files that say neither.
    """

    probes: dict[str, str]
    shared: dict[str, list[str]]
    unseen: list[str]


def changed_probes(before: dict[str, str], after: dict[str, str], old: dict[str, Probe], new: dict[str, Probe]) -> Changed:
    """
    The probes whose registration changed, or a function, class or constant of their own file that they run. One that runs changed code
    of another file changed too where few do; else that code is shared, and how much of it to run is a person's choice. A new
    helper is nobody's change by itself: what calls it changed as well.
    """
    was, now = reach(before), reach(after)
    had, have = pieces(before, was), pieces(after, now)
    found = Changed({name: "new" for name in new if name not in old}, {}, [])
    found.probes |= {name: "changed" for name, probe in new.items() if name in old and old[name].text != probe.text}
    changed = {key for key, code in have.items() if code != had.get(key, code)}
    users, depth = defaultdict(list), included(after)
    for name, probe in new.items():
        run = now[name]
        named = {(helper.file, qualified(helper)) for helper in run[1]}
        # a class has no code of its own to run: naming it is enough
        text = None
        for path, piece in changed - named:
            if path == probe.file or path in depth[probe.file]:
                text = text or as_text(run)
                named |= {(path, piece)} if re.search(rf"\b{re.escape(piece)}\b", text) else set()
        for path, piece in changed & named:
            if path == probe.file:
                found.probes.setdefault(name, f"changed: {piece}")
            else:
                users[path, piece].append(name)
        # the helpers of its own file that it didn't run before
        fresh = {key for key in named if key[0] == probe.file and key not in had}
        if fresh:
            found.probes.setdefault(name, f"changed: {min(fresh)[1]}")
    shared = defaultdict(dict)
    for (path, piece), names in sorted(users.items()):
        if len(names) <= LEADS:
            for name in names:
                found.probes.setdefault(name, f"runs {piece}, which changed")
        else:
            shared[path][piece] = names
    for path, some in shared.items():
        if left := {name for names in some.values() for name in names} - set(found.probes):
            found.shared[f"{path}: {', '.join(some)}"] = sorted(left)
    told = {path for path, _ in users} | {path for name in found.probes for path in (new[name].file, *depth[new[name].file])}
    found.unseen = [path for path, text in after.items() if path not in told and not same(text, before.get(path, ""))]
    return found
