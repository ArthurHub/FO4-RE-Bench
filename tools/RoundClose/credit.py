"""Which probe judges a binding: the ones whose code calls it, and the ones whose results say how often the engine did.

A row that lists the probes of its round proves nothing for a binding none of them reached. The probes' source says what
they call, through the functions and classes of their file; the notes of a watching probe say what they saw. A class or a
layout is judged where a session met the class, which only the notes of that game's run say.
"""

import re
from bisect import bisect
from collections import defaultdict
from dataclasses import dataclass, field

from tools.LibxseSync import cpp, ledger
from tools.RoundClose.rows import Draft, Outcome, Results, judges

# the kinds of row that are about a class and not about a function or a global
CLASSES = ("type", "layout")
PROBE = re.compile(r'REBENCH_PROBE\(\s*"([^"]+)",\s*"([^"]+)"')
STRING = re.compile(r'"(?:[^"\\\n]|\\.)*"')
# a name with what stands before it: the scopes, or the object it is a member of
WORD = re.compile(r"(?P<object>(?:->|\.)\s*)?(?<![\w:])(?P<scope>(?:\w+\s*::\s*)*)(?P<name>[A-Za-z_]\w*)")
CALL = re.compile(r"\s*\(")
# what makes `name(` a declaration and not a call: a type before it
TYPE = re.compile(r"(?<!\breturn)(?<!\belse)(?<=[\w>&*])[ \t]+$")
# the scopes of what is not the bench's
FOREIGN = ("RE::", "REL::", "std::", "F4SE::", "REX::")
# a constant or a table outside functions, up to its name
CONSTANT = re.compile(r"^[ \t]*(?:(?:inline|static|constexpr|const)\s+)+[^;(){}=\n]*?\b([A-Za-z_]\w*)\s*(?:\[[^\]\n]*\]\s*)?(?==|\{)", re.M)
INCLUDE = re.compile(r'^#include "([^"]+)"', re.M)
# what a watching probe notes for a binding the engine called, and what one notes that judged nothing
CALLED = re.compile(r"\b([1-9]\d*) calls?\b")
COUNTED = re.compile(r"\d+ ok\b")
UNJUDGED = re.compile(r"^(?:0 (?:calls?|ok)\b|none\b|no hook\b|not (?:judged|called|reached|on this))", re.I)
# the list of what a run left unjudged, at the end of its message: names with commas between them, or one name with its reason
LEFT = re.compile(r"(?:^|; )not judged: ")
# the same for a probe of classes: a count of nothing at the start, or a word that says the class wasn't met or is wrong
UNMET = re.compile(r"^(?:0(?![\w.])|none\b|no\b)|\bnot (?:judged|known|met|reached|here|on this)\b|\babsent\b|\bWRONG\b", re.I)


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


def closing(plain: str, at: int) -> int:
    """
    The end of the first bracketed text from a position on, in a source without its comments and strings.
    """
    depth = 0
    for bracket in re.compile(r"[()]").finditer(plain, at):
        depth += 1 if bracket.group() == "(" else -1
        if depth == 0:
            return bracket.end()
    return len(plain)


@dataclass
class Helper:
    """
    A function of the probes' sources, or a constant or table outside functions, which has no parameters. `body` is as written;
    `plain` is without comments and strings, with the parameters and the result's type.
    """

    file: str
    name: str
    owner: str
    namespace: str
    body: str
    plain: str
    params: tuple[str, ...] = ()


def helpers(path: str, text: str, plain: str, library: cpp.Library) -> dict[str, list[Helper]]:
    """
    The functions of a source with a body, by their own name and by their class's, as what names a class can reach its methods;
    and the constants and tables outside them.
    """
    found = defaultdict(list)
    inside = [(match.start(), closing(plain, match.start())) for match in PROBE.finditer(text)]
    starts = [0, *(match.end() for match in re.finditer("\n", text))]
    for function in library.functions:
        if function.body:
            inside.append((starts[function.line - 1], starts[min(function.body_line + function.body.count("\n"), len(starts) - 1)]))
            owner = function.owner.rpartition("::")[2]
            own = cpp.strip_code(f"{function.returns} ({', '.join(function.params)}) {function.body}")[0]
            helper = Helper(path, function.name, owner, function.namespace, function.body, own, tuple(function.params))
            for name in {function.name, owner} - {""}:
                found[name].append(helper)
    inside.sort()
    for match in CONSTANT.finditer(plain):
        before = bisect(inside, (match.start(1), len(text)))
        if before and match.start(1) < inside[before - 1][1]:
            continue
        depth, end = 0, len(plain)
        for mark in re.compile(r"[;(){}]").finditer(plain, match.end()):
            depth += {"(": 1, "{": 1, ")": -1, "}": -1}.get(mark.group(), 0)
            if depth < 0 or mark.group() == ";" and depth == 0:
                end = mark.start()
                break
        line = text.count("\n", 0, match.start()) + 1
        found[match[1]].append(Helper(path, match[1], "", namespace_at(library, line), text[match.start() : end], plain[match.end() : end]))
    return found


def namespace_at(library: cpp.Library, line: int) -> str:
    """
    The namespace of the function next above a line.
    """
    return max(((function.line, function.namespace) for function in library.functions if function.line <= line), default=(0, ""))[1]


def declares(plain: str, name: str) -> bool:
    """
    Whether a piece of code has a variable or parameter of a name: behind its type, or in a structured binding.
    """
    word = re.escape(name)
    behind_type = rf"(?<!\breturn)(?<!\belse)(?<!\bcase)(?<!\bnew)(?<=[\w>])(?:\s*[&*]\s*|\s+){word}\s*(?:=(?!=)|[;,){{\[]|:(?!:))"
    return bool(re.search(rf"{behind_type}|\bauto\s*&{{0,2}}\s*\[[^\]]*\b{word}\b", plain))


def reached(plain: str, namespace: str, known: dict[str, list[Helper]]) -> list[Helper]:
    """
    The helpers a piece of code names. A word that the code declares itself, as a local variable or a parameter, is no
    helper's, nor is one of the game's; behind a dot or an arrow it can only be a method. Of helpers with one name, those of the
    code's own namespace count where there are any.
    """
    found = []
    words = defaultdict(set)
    for match in WORD.finditer(plain):
        if match["name"] in known and not match["scope"].startswith(FOREIGN):
            words[match["name"]].add("member" if match["object"] else "call" if CALL.match(plain, match.end()) and not TYPE.search(plain, max(0, match.start() - 40), match.start()) else "word")
    for name, uses in words.items():
        some = known[name]
        # a variable of a helper's name hides it, but a call in another block can still be the helper's
        if not ("call" in uses and not re.search(rf"\bauto\s+{re.escape(name)}\s*=\s*\[", plain) or "word" in uses and not declares(plain, name)):
            some = [helper for helper in some if helper.owner and helper.name == name and "member" in uses]
        near = [helper for helper in some if helper.namespace == namespace]
        found += near or some
    return found


def reach(files: dict[str, str]) -> dict[str, tuple[str, list[Helper]]]:
    """
    What each probe runs, by "<slice>/<name>": its registration without the strings, and every helper of its file, and of the
    given files it includes, that this leads to.
    """
    libraries = {path: cpp.scan_library({path: text}) for path, text in files.items()}
    plains = {path: cpp.strip_code(text)[0] for path, text in files.items()}
    known_in = {path: helpers(path, text, plains[path], libraries[path]) for path, text in files.items()}
    code = {}
    for path, text in files.items():
        probes = list(PROBE.finditer(text))
        if not probes:
            continue
        known = dict(known_in[path])
        for name in INCLUDE.findall(text):
            for other, found in known_in.items():
                if other != path and other.rpartition("/")[2] == name.rpartition("/")[2]:
                    known = {**found, **known}
        plain, onward = plains[path], {}
        for match in probes:
            # what stands behind the registration is the next probe's
            end = closing(plain, match.start())
            namespace = namespace_at(libraries[path], text.count("\n", 0, match.start()) + 1)
            whole = STRING.sub('""', text[match.end() : end])
            seen, todo = {}, reached(plain[match.end() : end], namespace, known)
            while todo:
                helper = todo.pop()
                if id(helper) not in seen:
                    seen[id(helper)] = helper
                    if id(helper) not in onward:
                        onward[id(helper)] = reached(helper.plain, helper.namespace, known)
                    todo += onward[id(helper)]
            code[f"{match[1]}/{match[2]}"] = whole, list(seen.values())
    return code


def probe_code(files: dict[str, str]) -> dict[str, str]:
    """
    The code each probe runs as one text, by "<slice>/<name>".
    """
    return {name: "\n".join([own, *(helper.body for helper in some)]) for name, (own, some) in reach(files).items()}


def left_out(outcome: Outcome) -> list[str]:
    """
    The bindings a run says at the end of its message that it didn't judge. A probe can check one of them before it finds that the
    rest can't be judged, and its note for that binding then has only the checks that held.
    """
    return [name for part in LEFT.split(outcome.message)[1:] for name in part.split(" (")[0].split(", ")]


def names(row: Draft) -> tuple[str, str]:
    """
    A row's binding in FO4-CommonLib: its class without the scopes around it, and the function's own name.
    """
    # the brackets of a call operator are part of its name
    here, there = (re.sub(r"(?<!operator) ?\(.*$", "", str(text or "")).removeprefix("RE::") for text in (row.get("cl_name"), row["name"]))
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
            if any(left == full or left.endswith(f"::{full}") for left in left_out(outcome)):
                found.denies[exe].append(probe)
                continue
            named = False
            for title, value in outcome.notes.items():
                if title != full and not title.endswith(f"::{full}") and not title.startswith((f"{full} ", f"{full}(", f"{full},")):
                    named = named or name == "GetSingleton" and title.startswith(f"{owner}::")
                    continue
                named = True
                if UNJUDGED.search(value):
                    found.denies[exe].append(probe)
                elif CALLED.search(value):
                    found.sees[exe].append(probe)
                elif probe in claimed and COUNTED.match(value) and probe not in found.calls:
                    # it judged the binding under this name, though its code has no call of it that can be read
                    found.calls.append(probe)
            # a probe that counts its checks by function left out what it had nothing to check on
            if not named and any(COUNTED.match(value) and "::" in title for title, value in outcome.notes.items()):
                found.denies[exe].append(probe)
    return found


def by_exe(row: Draft, found: Credit, results: Results) -> dict[str, list[str]]:
    """
    The probes to credit on each exe that has the binding: those that passed there and call it or saw it called, without
    the ones whose notes there say they didn't judge it.
    """
    credited = {}
    for exe, probes in results.items():
        if ledger.lacks(row, exe):
            credited[exe] = []
            continue
        some = [name for name in dict.fromkeys([*found.calls, *found.sees[exe]]) if name in probes and probes[name].status == "passed"]
        credited[exe] = sorted(name for name in some if name not in found.denies[exe] or name in found.sees[exe])
    return credited


def class_names(row: Draft) -> list[str]:
    """
    How a probe's notes can name the class a type or layout row is about: in full, by its last two scopes, by its own name.
    """
    full = re.sub(r" ?\(.*$", "", str(row.get("cl_name") or row["name"])).removeprefix("RE::")
    parts = full.split("::")
    return list(dict.fromkeys([full, "::".join(parts[-2:]), parts[-1]]))


def credit_class(row: Draft, code: dict[str, str], results: Results) -> dict[str, list[str]]:
    """
    The probes that judge a type's or a layout's row on each exe, of those the draft claims. A note that names the class,
    alone or before a member, says whether the run met it. A probe that notes the class on one exe and not on another didn't
    meet it there. One that never notes it counts when its code names the class, or where the draft's `by` gives it.
    """
    names = class_names(row)
    # the generated tables write a nested class as Outer__Inner
    own = re.compile(rf"(?:\b|__){re.escape(names[-1])}\b")
    spelled = {name.lower(): name for probes in results.values() for name in probes}

    def notes(probe: str, exe: str) -> list[str]:
        """
        What the probe's run on an exe says of the class.
        """
        if not (outcome := results[exe].get(probe)):
            return []
        starts = tuple(f"{name}{end}" for name in names for end in ("::", " ", "(", ","))
        ends = tuple(f"::{name}" for name in names)
        return [value for title, value in outcome.notes.items() if title in names or title.startswith(starts) or title.endswith(ends)]

    credited = {}
    for exe, probes in results.items():
        some, given = [], set(judges(row, exe)) if row.get("by") else set()
        for probe in dict.fromkeys(spelled.get(claimed.lower(), claimed) for claimed in (*(row.get("probes") or []), *given)):
            if probe not in probes or probes[probe].status != "passed":
                continue
            if any(left in names or left.endswith(f"::{names[0]}") for left in left_out(probes[probe])):
                met = False
            elif said := notes(probe, exe):
                met = any(not UNMET.search(value) for value in said)
            else:
                met = not any(notes(probe, other) for other in results) and (probe in given or bool(own.search(code.get(probe, ""))))
            some += [probe] if met else []
        credited[exe] = sorted(some)
    return credited
