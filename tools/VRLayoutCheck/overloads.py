"""Overloaded virtual functions: the slot MSVC gives each, against the function the game has in that slot.

MSVC groups a class's new virtual functions of one name at the first declaration of that name and lays them out in the
reverse of their declared order. A class that declares overloads in the game's slot order calls another function for
each, and the layout dump, which names a slot by its function's name only, can't show it. Each overload's slot is read
off the code MSVC makes for a pointer to it; the game's function in that slot must read the arguments it declares.
"""

import hashlib
import itertools
import pickle
import re
import shutil
import subprocess
from collections import Counter, defaultdict
from collections.abc import Iterable
from dataclasses import dataclass, field
from functools import lru_cache
from pathlib import Path

from tools.IDMatch.functions import CACHE
from tools.LibxseSync import cpp
from tools.LibxseSync.compare import Side
from tools.LibxseSync.trees import ROOT, SourceError, source_path
from tools.VRLayoutCheck import accepted
from tools.VRLayoutCheck.binary import Binary
from tools.VRLayoutCheck.check import NAMES
from tools.VRLayoutCheck.flow import Flow
from tools.VRLayoutCheck.headers import CONFIGURATIONS, DEFINES, environment

VERSION = 1
FLAGS = ("/nologo", "/c", "/O1", "/FAs", "/std:c++latest", "/EHsc", "/MT", "/utf-8", "/permissive-", "/Zc:preprocessor", "/W0", "/external:W0")
INTEGERS = ("rcx", "rdx", "r8", "r9")
FLOATS = ("xmm0", "xmm1", "xmm2", "xmm3")
FIRST_ON_STACK = 0x28
# a function in more slots than this is a stub many classes share (_purecall, `ret`, `xor al, al`): it has no say
SHARED = 64
# how far an argument is followed into the functions it is handed to
DEPTH = 2
# a set of up to this many overloads is tried in every order; a larger one (14! orders) is searched
ENUMERATED = 8
THUNK = re.compile(r"\?\?_9(__ovl_(\d+))@[\w@]*?@@\$B(\d|[A-P]+@)A")
GETTER = re.compile(r"^\?__ovl_get_(\d+)@@\S* PROC")
WIDTHS = {"bool": 1, "float": 4, "double": 8, "size_t": 8, **{f"{sign}int{bits}_t": bits // 8 for sign in ("", "u") for bits in (8, 16, 32, 64)}}
ERROR = re.compile(r"overloads\.cpp\((\d+)\)\s*:\s*(?:fatal )?error C\d+")


@dataclass
class Overload:
    """
    One declaration of an overloaded virtual function: its class, name and parameters, where it is, the text that
    declares it again in a class derived from the owner, and the slot its comment gives.
    """

    owner: str
    name: str
    params: list[str]
    returns: str
    namespace: str
    where: str
    text: str
    comment: int | None

    def label(self) -> str:
        return f"{self.name}({', '.join(strip_names(self.params))})"


@dataclass
class Fit:
    """
    How one game function fits one declaration: higher is better. `why` says what counted.
    """

    score: float
    why: list[str] = field(default_factory=list)


@dataclass
class Finding:
    """
    One overload set of one class on one runtime: each declaration's compiled slot, the game's function there, and the
    declarations that fit those functions better. `wrong` is empty when the declared order is the best one; `reason` is
    accepted.toml's reason for leaving it as it is.
    """

    owner: str
    name: str
    runtime: str
    slots: list[tuple[Overload, int, int | None]]
    wrong: list[tuple[Overload, Overload]] = field(default_factory=list)
    tied: bool = False
    note: str = ""
    reason: str = ""

    def contradiction(self) -> accepted.Finding:
        """
        What the game contradicts, as accepted.toml's kind "overloads" has it: the function and every declaration whose slot
        another fits better, with that other.
        """
        better = [[overload.label(), other.label()] for overload, other in self.wrong]
        return accepted.Finding(NAMES[self.runtime], "overloads", f"{self.name} in another order", name=self.name, better=better)


def strip_names(params: list[str]) -> list[str]:
    """
    A parameter list's types: no attributes, names or defaults.
    """
    found = []
    for param in params:
        text = re.sub(r"\[\[[^\]]*\]\]", "", param.split("=", 1)[0]).strip()
        if text == "...":
            found.append(text)
            continue
        text = re.sub(r"(?<=[\w*&>\s])\s*\b(?:a_)?[a-z_]\w*\s*(?:\[[^\]]*\])?$", "", text) if re.search(r"[\w>*&]\s+[*&]*\w+$", text) else text
        found.append(" ".join(text.split()))
    return found


def declaration(text: str, line: int) -> str:
    """
    A virtual function's declaration as it can be declared again as an override: from its line to its `;` or body, without
    comments, `virtual`, `override`, `final` and `= 0`.
    """
    lines = text.split("\n")[line - 1 :]
    code = re.sub(r"//[^\n]*", "", "\n".join(lines[:40]))
    code = re.sub(r"/\*.*?\*/", "", code, flags=re.S)
    depth, end = 0, len(code)
    for i, char in enumerate(code):
        depth += {"(": 1, ")": -1}.get(char, 0)
        if depth == 0 and char in ";{":
            end = i
            break
    head = " ".join(code[:end].split())
    head = re.sub(r"^(?:public|protected|private)\s*:\s*", "", head)
    head = re.sub(r"\bvirtual\s+", "", head)
    head = re.sub(r"\s*=\s*0\s*$", "", head)
    head = re.sub(r"\s*\b(?:override|final)\b", "", head)
    return head.strip()


def candidates(side: Side) -> list[Overload]:
    """
    Every virtual function a class of the library declares more than once under one name, with other parameters.
    """
    groups: dict[tuple[str, str], list[cpp.Function]] = defaultdict(list)
    for function in side.library.functions:
        if function.virtual and function.owner and function.file.endswith(".h") and not function.name.startswith("~"):
            groups[(function.owner, function.name)].append(function)
    found = []
    for (owner, name), functions in sorted(groups.items()):
        if len({tuple(strip_names(function.params)) for function in functions}) < 2 or "<" in owner:
            continue
        for function in functions:
            text = declaration(side.tree.files[function.file], function.line)
            found.append(Overload(owner, name, function.params, function.returns, function.namespace, f"{function.file}:{function.line}", text, function.slot))
    return found


def number(text: str) -> int:
    """
    A number as MSVC's name decoration writes it: one digit for 1 to 10, else hexadecimal in A to P ended by `@`.
    """
    if text.isdigit():
        return int(text) + 1
    return int("".join("0123456789ABCDEF"["ABCDEFGHIJKLMNOP".index(char)] for char in text.rstrip("@")), 16)


def source(overloads: list[Overload], skip: set[int]) -> tuple[str, dict[int, int]]:
    """
    One file that declares each overload again in a class of its own derived from the owner, and takes a pointer to it:
    MSVC's thunk for that pointer names the vtable offset. Also the line each overload's code starts on.
    """
    lines = ['#include "F4SE/F4SE.h"', '#include "RE/Fallout.h"', "#include <cstring>"]
    starts = {}
    for i, overload in enumerate(overloads):
        if i in skip:
            continue
        starts[len(lines) + 1] = i
        space = f"RE::{overload.namespace}" if overload.namespace else "RE"
        lines.append(f"namespace {space} {{ struct __ovl_{i} : ::RE::{overload.owner} {{ {overload.text} override; }}; }}")
        lines.append(f"void* __ovl_get_{i}() {{ auto p = &::{space}::__ovl_{i}::{overload.name}; void* r; std::memcpy(&r, &p, sizeof r); return r; }}")
    return "\n".join(lines) + "\n", starts


def owner_of(line: int, starts: dict[int, int]) -> int | None:
    """
    The overload whose lines a line of the generated file is in.
    """
    before = [start for start in starts if start <= line]
    return starts[max(before)] if before else None


def compile_slots(configuration: str, overloads: list[Overload], include: Path, packages: Path, work: Path) -> tuple[dict[int, int], set[int]]:
    """
    Each overload's vtable slot in one configuration, by its index, and the overloads that don't compile there (a
    declaration only the other runtime has, or one this file can't declare again).
    """
    compiler = shutil.which("cl", path=environment().get("Path") or environment().get("PATH"))
    defines = [f"/D{name}" for name in (*DEFINES, *(f"{name}=1" for name in CONFIGURATIONS[configuration]))]
    skip: set[int] = set()
    for _ in range(8):
        text, starts = source(overloads, skip)
        (work / "overloads.cpp").write_text(text, encoding="utf-8")
        done = subprocess.run([compiler, *FLAGS, f"/I{include}", "/external:I", str(packages), *defines, "overloads.cpp"], cwd=work, env=environment(), capture_output=True)
        output = done.stdout.decode("utf-8", "replace")
        if not done.returncode:
            break
        bad = {owner_of(int(match.group(1)), starts) for match in ERROR.finditer(output)} - {None}
        if not bad:
            raise SourceError(f"the overloads don't compile for {configuration}:\n" + "\n".join(line for line in output.splitlines() if "error" in line)[:2000])
        skip |= bad
    else:
        raise SourceError(f"the overloads don't compile for {configuration}")
    slots, current = {}, None
    for line in (work / "overloads.asm").read_text(encoding="utf-8", errors="replace").splitlines():
        if getter := GETTER.match(line):
            current = int(getter.group(1))
        elif current is not None and (thunk := THUNK.search(line)) and int(thunk.group(2)) == current:
            slots[current] = number(thunk.group(3)) // 8
            current = None
    return slots, skip


def read_slots(side: Side, overloads: list[Overload], include: Path | None = None, kept_as: str = "overloads") -> dict[str, dict[int, int]]:
    """
    Each overload's slot in every configuration, from the cache while the headers are the same.
    """
    include = include or source_path("fo4_commonlib") / "CommonLibF4" / "include"
    packages = next((ROOT / name / "vcpkg_installed/x64-windows-static/include" for name in ("build", "build-flat") if (ROOT / name / "vcpkg_installed").is_dir()), None)
    if packages is None:
        raise SourceError("the bench isn't configured: run `cmake --preset custom`, which installs the libraries the headers include")
    digest = hashlib.blake2b(Path(__file__).read_bytes())
    for path in sorted(include.rglob("*.h")):
        digest.update(path.relative_to(include).as_posix().encode() + path.read_bytes())
    key = (VERSION, digest.hexdigest())
    kept = CACHE / f"{kept_as}.pickle"
    if kept.is_file():
        with kept.open("rb") as file:
            if pickle.load(file) == key:
                return pickle.load(file)
    found = {}
    for configuration in ("vr", "flat"):
        work = CACHE / f"{kept_as}-{configuration}"
        work.mkdir(parents=True, exist_ok=True)
        found[configuration] = compile_slots(configuration, overloads, include, packages, work)[0]
    CACHE.mkdir(exist_ok=True)
    with kept.open("wb") as file:
        pickle.dump(key, file)
        pickle.dump(found, file, protocol=5)
    return found


def kind(param: str, layouts: dict) -> tuple[str, int]:
    """
    What a parameter is, for telling the game's functions apart: "float", "string", an "out" reference to a scalar of
    some width, a pointer or reference to an "object" with a vtable, or "other".
    """
    text = strip_names([param])[0]
    if re.fullmatch(r"(?:const\s+)?(?:float|double)", text):
        return "float", 0
    if re.fullmatch(r"(?:const\s+)?(?:char|wchar_t)(?:\s+const)?\s*\*", text):
        return "string", 0
    out = re.fullmatch(r"(?:std::)?(\w+)\s*(\*?)\s*&", text)
    if out and not text.startswith("const"):
        width = 8 if out.group(2) else WIDTHS.get(out.group(1))
        if width:
            return "out", width
    target = re.fullmatch(r"(?:const\s+)?([\w:]+)\s*(?:const\s*)?[*&]", text)
    if target:
        name = target.group(1).removeprefix("RE::")
        declared = layouts.get(name) or next((found for key, found in layouts.items() if key.endswith("::" + name)), None)
        if declared is not None and declared.tables:
            return "object", 0
    return "other", 0


def accesses(binary: Binary, function: int, argument: int, depth: int = DEPTH) -> list[tuple[int, int, str]]:
    """
    What a function, and those it hands the argument to, read and write through one argument: offset, width, kind.
    """
    found, todo, seen = [], [(function, 0, argument, depth)], set()
    while todo:
        at, base, which, left = todo.pop()
        flow = binary.flows.get(at)
        if flow is None or (at, base, which) in seen:
            continue
        seen.add((at, base, which))
        found += [(base + where, width, how) for who, where, width, how, _ in flow.accesses if who == which]
        if left:
            for callee, _, known in flow.calls:
                for position, register in enumerate(INTEGERS):
                    value = known.get(register)
                    if value and value[0] == "p" and value[1] == which:
                        todo.append((callee, base + value[2], position, left - 1))
    return found


def through(binary: Binary, function: int) -> tuple[Flow | None, set[str]]:
    """
    A function's flow, past jumps to another function, with the argument registers a jump sets itself: the function
    jumped to reads those, not the caller's arguments.
    """
    flow, hops, set_here = binary.flows.get(function), 0, set()
    while flow and flow.tail and not flow.uses and len(flow.calls) == 1 and flow.calls[0][0] in binary.flows and hops < 3:
        known = flow.calls[0][2]
        set_here |= {register for k, register in enumerate(INTEGERS) if known.get(register, ("p", k, 0)) != ("p", k, 0)}
        flow, hops = binary.flows[flow.calls[0][0]], hops + 1
    return flow, set_here


def reads(binary: Binary, flow: Flow, set_here: set[str], depth: int = DEPTH) -> set[int]:
    """
    The integer arguments a function reads, by position: itself, or the functions it hands them to unchanged.
    """
    found = {k for k, register in enumerate(INTEGERS) if register in flow.uses and register not in set_here}
    if depth:
        for callee, _, known in flow.calls:
            passed = {j: value[1] for j, register in enumerate(INTEGERS) if (value := known.get(register)) and value[0] == "p" and value[2] == 0 and register not in set_here}
            if passed and passed.keys() - found and callee in binary.flows:
                inner, inner_set = through(binary, callee)
                found |= {passed[j] for j in reads(binary, inner, inner_set, depth - 1) if j in passed}
    return found


def fit(overload: Overload, binary: Binary, function: int, layouts: dict) -> Fit:
    """
    How well a game function fits a declaration: arguments it reads that aren't declared count most, then float against
    integer registers, then what it does through each argument (a string read by bytes, an object's vtable, an out
    reference written at its width).
    """
    flow, set_here = through(binary, function)
    if flow is None:
        return Fit(0, ["no function"])
    function = flow.start
    uses = {register: width for register, width in flow.uses.items() if register not in set_here}
    params = [param for param in overload.params if param.strip() != "void"]
    varargs = any(strip_names([param])[0] == "..." for param in params)
    params = [param for param in params if strip_names([param])[0] != "..."]
    returned = re.sub(r"^(?:const\s+)?(?:RE::)?", "", overload.returns)
    # a member function returns every class through a place the caller passes after `this`
    hidden = 1 if returned in layouts or returned.startswith(("BSTSmartPointer<", "NiPointer<")) else 0
    kinds = [("this", 0)] + [("other", 0)] * hidden + [kind(param, layouts) for param in params]
    score, why = 0.0, []
    integers = reads(binary, flow, set_here)
    read = [k for k in range(4) if k in integers or FLOATS[k] in uses] + [4 + (offset - FIRST_ON_STACK) // 8 for offset in flow.stack]
    if not varargs:
        extra = sorted(k for k in set(read) if k >= len(kinds))
        if extra:
            score -= 2 * len(extra)
            why.append(f"reads argument {', '.join(str(k + 1) for k in extra)} of {len(kinds)}")
    for k, (what, width) in enumerate(kinds[1:], 1):
        if k < 4:
            integer, number = k in integers, FLOATS[k] in uses
            if what == "float" and integer and not number or what != "float" and number and not integer:
                score -= 1
                why.append(f"argument {k + 1} in {'xmm' if number else 'an integer register'}")
            place = FLOATS[k] if what == "float" else INTEGERS[k]
            if not integer and not number and place not in flow.hands:
                score -= 0.5
                why.append(f"argument {k + 1} unread")
            elif what != "float" and re.search(r"[*&]", strip_names([params[k - 1 - hidden]])[0] if k > hidden else "") and uses.get(INTEGERS[k], 8) < 8:
                score -= 0.5
                why.append(f"argument {k + 1}, a pointer, read {uses[INTEGERS[k]]} bytes wide")
            if what in ("this", "other", "float"):
                continue
            seen = accesses(binary, function, k)
            if what == "string":
                if any(offset == 0 and size == 8 and how == "r" for offset, size, how in seen):
                    score -= 1
                    why.append(f"argument {k + 1} read as a pointer at 0")
                elif any(size == 1 for _, size, _ in seen):
                    score += 0.5
            elif what == "object":
                if any(offset == 0 and size == 8 and how == "r" for offset, size, how in seen):
                    score += 0.5
                elif seen and all(size == 1 for _, size, _ in seen):
                    score -= 0.5
                    why.append(f"argument {k + 1} read by bytes")
            elif what == "out":
                writes = {size for offset, size, how in seen if offset == 0 and how == "w"}
                if width in writes:
                    score += 1
                elif writes:
                    score -= 1
                    why.append(f"argument {k + 1} written {'/'.join(str(size) for size in sorted(writes))} bytes wide, declared {width}")
    return Fit(score, why)


def shared(binary: Binary) -> set[int]:
    """
    The functions in more vtable slots of an exe than any one class's own function is.
    """
    counts = Counter()
    for found in binary.classes.values():
        for part, (_, count) in found.tables.items():
            counts.update(binary.slot(found.name, part, slot) for slot in range(count))
    return {function for function, times in counts.items() if times > SHARED}


def part_of(declared, overload: Overload, slot: int) -> int | None:
    """
    The vtable, by the offset of its part of the object, whose slot holds the overload's name.
    """
    parts = [part for part, table in declared.tables.items() if table.get(slot, "").rpartition("::")[2] == overload.name] if declared else []
    return parts[0] if len(parts) == 1 else None


def targets(binary: Binary, stubs: set[int], owner: str, part: int, slot: int, derived: dict[str, list[tuple[str, int]]]) -> list[int]:
    """
    The game's functions in one slot: the class's own, else those of the classes derived from it, stubs left out.
    """
    found = [binary.slot(owner, part, slot)] if owner in binary.classes and part in binary.classes[owner].tables else []
    found += [binary.slot(name, offset + part, slot) for name, offset in derived.get(owner, ()) if offset + part in binary.classes[name].tables]
    found = list(dict.fromkeys(function for function in found if function and function not in stubs))
    return ([function for function in found if telling(binary, function)] or found)[:16]


def telling(binary: Binary, function: int) -> bool:
    """
    Whether a function does anything with its arguments: a stub that reads none of them (`xor al, al`) has no say.
    """
    flow = through(binary, function)[0]
    return bool(flow and (flow.uses or flow.calls or flow.accesses or flow.hands))


def best_order(score: list[list[float]], barred: int | None = None) -> tuple[int, ...]:
    """
    The order (member i takes slot column order[i]) with the highest total score, by dynamic programming over the sets of
    used columns. `barred` is a member kept off its own column, the slot it is declared in.
    """
    count = len(score)

    @lru_cache(maxsize=None)
    def rest(i: int, used: int) -> tuple[float, tuple[int, ...]]:
        if i == count:
            return 0.0, ()
        best = (float("-inf"), ())
        for column in range(count):
            if used >> column & 1 or i == barred == column:
                continue
            total, after = rest(i + 1, used | 1 << column)
            if score[i][column] + total > best[0]:
                best = (score[i][column] + total, (column, *after))
        return best

    return rest(0, 0)[1]


def search_orders(score: list[list[float]]) -> list[tuple[int, ...]]:
    """
    The few orders the verdict can depend on: the declared one, the best one, and the best that moves each member off its
    declared slot. Every order but the declared one moves some member, so the best of those is among them.
    """
    return [tuple(range(len(score))), best_order(score), *(best_order(score, member) for member in range(len(score)))]


def verdict(score: list[list[float]], orders: Iterable[tuple[int, ...]] | None = None) -> tuple[tuple[int, ...] | None, bool]:
    """
    Whether another order of an overload set fits the game's functions better than the declared one, and which (score[i][j]:
    declaration i against the function in declaration j's slot), and else whether another fits as well as it.
    """
    declared = tuple(range(len(score)))
    if orders is None:
        orders = itertools.permutations(declared) if len(score) <= ENUMERATED else search_orders(score)
    totals = {order: sum(score[i][column] for i, column in enumerate(order)) for order in orders}
    best = max(totals, key=totals.get)
    if totals[best] > totals[declared] + 0.75:
        return best, False
    return None, sum(1 for total in totals.values() if total >= totals[declared] - 0.25) > 1


def evaluate(overloads: list[Overload], slots: dict[str, dict[int, int]], layouts: dict, binaries: dict[str, Binary], wanted=None) -> list[Finding]:
    """
    Each overload set of each class on each runtime: the declared order against the order the game's functions fit best.
    """
    findings = []
    for runtime, binary in binaries.items():
        configuration = "vr" if runtime == "vr" else "flat"
        stubs = shared(binary)
        derived: dict[str, list[tuple[str, int]]] = defaultdict(list)
        for found in binary.classes.values():
            for base, offset in dict.fromkeys(found.bases):
                derived[base].append((found.name, offset))
        sets: dict[tuple[str, str, int], list[tuple[Overload, int]]] = defaultdict(list)
        for i, overload in enumerate(overloads):
            slot = slots[configuration].get(i)
            if slot is None or wanted and overload.owner not in wanted:
                continue
            part = part_of(layouts[configuration].get(overload.owner), overload, slot)
            if part is not None:
                sets[(overload.owner, overload.name, part)].append((overload, slot))
        for (owner, name, part), members in sorted(sets.items(), key=lambda item: item[0][:2]):
            members = list({slot: (overload, slot) for overload, slot in members}.values())
            if len(members) < 2:
                continue
            there = {slot: targets(binary, stubs, owner, part, slot, derived) for _, slot in members}
            finding = Finding(owner, name, runtime, [(overload, slot, there[slot][0] if there[slot] else None) for overload, slot in members])
            if not all(there.values()):
                finding.note = "no game function in a slot"
                findings.append(finding)
                continue
            score = []
            for overload, _ in members:
                fits = [[fit(overload, binary, function, layouts[configuration]).score for function in there[slot]] for _, slot in members]
                score.append([sum(some) / len(some) for some in fits])
            better, finding.tied = verdict(score)
            if better:
                fitting = {column: overload for (overload, _), column in zip(members, better)}
                finding.wrong = [(overload, fitting[i]) for i, (overload, _) in enumerate(members) if fitting[i] is not overload]
            findings.append(finding)
    return findings


def accept(findings: list[Finding], entries: list[dict]) -> list[str]:
    """
    Gives each finding that accepted.toml has its reason, and returns the entries that match nothing.
    """
    used = set()
    for finding in findings:
        for i, entry in enumerate(entries):
            if finding.wrong and accepted.matches(entry, finding.owner, finding.contradiction()):
                finding.reason = entry["reason"]
                used.add((i, NAMES[finding.runtime]))
    return [f"{runtime}: {entry['class']}::{entry.get('name')}: {entry['reason']}" for i, entry in enumerate(entries) for runtime in entry["runtimes"] if (i, runtime) not in used]


def report(findings: list[Finding], binaries: dict[str, Binary], layouts: dict, everything: bool, stale: list[str]) -> str:
    """
    The overload sets as Markdown: the ones the game contradicts, the accepted ones with their reason, then those it can't
    tell apart, then the rest when asked. The entries of accepted.toml that match nothing any more are listed last.
    """
    wrong = [finding for finding in findings if finding.wrong and not finding.reason]
    passed = [finding for finding in findings if finding.reason]
    tied = [finding for finding in findings if finding.tied or finding.note]
    lines = ["# Overloaded virtual functions", "", f"{len(findings)} sets by runtime: {len(wrong)} in another order than the game's, {len(passed)} accepted, {len(tied)} that the code doesn't tell apart", ""]
    rest = [finding for finding in findings if not finding.wrong and not finding.tied and not finding.note] if everything else []
    for title, some in (("In another order than the game's", wrong), ("Accepted", passed), ("Not told apart", tied), ("In the game's order", rest)):
        if not some:
            continue
        lines += [f"## {title} ({len(some)})", ""]
        for finding in some:
            binary, configuration = binaries[finding.runtime], "vr" if finding.runtime == "vr" else "flat"
            lines.append(f"- {NAMES[finding.runtime]} `{finding.owner}::{finding.name}`{': ' + finding.note if finding.note else ''}")
            for overload, slot, function in finding.slots:
                shown = f"0x{function:X}" if function else "none"
                why = fit(overload, binary, function, layouts[configuration]) if function else Fit(0)
                lines.append(f"  - slot {slot:#x} {overload.label()} ({overload.where.rpartition('/')[2]}): the game's {shown}, fit {why.score:+.1f}{'; ' + ', '.join(why.why) if why.why else ''}")
            for overload, better in finding.wrong:
                lines.append(f"  - {overload.label()} calls the function that {better.label()} fits")
            if finding.reason:
                lines.append(f"  - accepted: {finding.reason}")
        lines.append("")
    if stale:
        lines += [f"## Entries of accepted.toml that match nothing ({len(stale)})", "", *(f"- {text}" for text in stale), ""]
    return "\n".join(lines).rstrip() + "\n"
