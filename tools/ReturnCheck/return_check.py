"""ReturnCheck: finds the functions FO4-CommonLib declares with a result or an argument the code doesn't have.

    py -3.13 tools/ReturnCheck/return_check.py check                       every bound function on the four exes; exit 1 on a new finding
    py -3.13 tools/ReturnCheck/return_check.py check PowerArmor.h          only the ones in these headers
    py -3.13 tools/ReturnCheck/return_check.py check --runtime vr ae       only these exes
    py -3.13 tools/ReturnCheck/return_check.py check --looks               also what is only worth a look
    py -3.13 tools/ReturnCheck/return_check.py show "GetInteraction"       what the functions with such a name leave in the result registers

`signature` of VRLayoutCheck compares how many arguments a function reads and which are floats. This one follows the
result to where it was made, on every way out of the function, and the arguments to what is done with them. It writes only
what --out names.
"""

import argparse
import json
import re
import sys
import tomllib
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path

HERE = Path(__file__).resolve().parent
# run as a script, only this folder is on the path; the packages are found from the bench's root
sys.path.insert(0, str(HERE.parent.parent))

from tools.IDMatch.exes import EXES, load  # noqa: E402
from tools.LibxseSync import compare, trees  # noqa: E402
from tools.ReturnCheck.arguments import Arguments, hidden_buffer, judge_arguments  # noqa: E402
from tools.ReturnCheck.declared import Types  # noqa: E402
from tools.ReturnCheck.judge import LOOK, WRONG, Finding, judge_result, lines  # noqa: E402
from tools.ReturnCheck.sources import Code, Reader  # noqa: E402
from tools.VRLayoutCheck import callers, headers, signature  # noqa: E402
from tools.VRLayoutCheck.flow import read_flows  # noqa: E402

RUNTIMES = ("vr", "og", "ng", "ae")
# what reading the code settled, each with its reason and evidence
ACCEPTED = HERE / "accepted.toml"
# functions that leave the result register as they found it, or something nobody asked for: destructors and unlocks
QUIET = re.compile(r"::~|^MemoryManager::Deallocate|^BSReadWriteLock::|^BSSpinLock::Un")
# the exes whose classes the headers' layouts are of; a class can have grown in the others
LAID_OUT = ("vr", "og")


@dataclass
class Entry:
    """
    One finding of one declaration, with the instructions behind it on each exe that has it.
    """

    name: str
    where: str
    declared: str
    marker: str
    rule: str
    about: str
    level: str
    text: str
    code: dict[str, tuple[str, ...]] = field(default_factory=dict)
    address: dict[str, str] = field(default_factory=dict)
    accepted: str = ""

    def key(self) -> tuple[str, str, str]:
        """
        What an accepted entry is found by: an entry holds for one rule and one type, so a changed declaration is judged anew.
        """
        return self.name, self.rule, self.about


def read_accepted(path: Path = ACCEPTED) -> dict[tuple[str, str, str], dict]:
    """
    The findings a person looked at, by name, rule and type. One without its reason and evidence is an error.
    """
    entries = tomllib.loads(path.read_text(encoding="utf-8")).get("accepted", []) if path.is_file() else []
    for entry in entries:
        if lacking := [name for name in ("name", "rule", "about", "reason", "evidence") if not entry.get(name)]:
            raise trees.SourceError(f"{path.name}: {entry.get('name', '?')} lacks {', '.join(lacking)}")
    return {(entry["name"], entry["rule"], entry["about"]): entry for entry in entries}


def read_library(folder: Path | None) -> compare.Side:
    """
    FO4-CommonLib's declarations: the bench's copy, or the ones of a folder.
    """
    return compare.load(trees.read_tree("FO4-CommonLib", folder, ("CommonLibF4/include", "CommonLibF4/src")) if folder else trees.read_commonlib())


class Checked:
    """
    One exe with what the library binds in it.
    """

    def __init__(self, side: compare.Side, runtime: str):
        exe = load(runtime)
        self.types = Types(side, headers.read_layouts()["vr" if runtime == "vr" else "flat"])
        self.bound = signature.bound(side, exe.ids, runtime)
        self.code = Code(exe)
        self.flows = read_flows(exe)
        self.calls = callers.read_calls(exe, {rva for _, rva in self.bound})
        self.arguments = Arguments(self.code)
        results: dict[int, set[str]] = {}
        for item, rva in self.bound:
            results.setdefault(rva, set()).add(signature.called_as(item.function).returns)
        # a function every declaration gives no result, so what it leaves behind is none of its caller's either
        self.silent = {rva for rva, returns in results.items() if returns == {"void"}}
        self.reader = Reader(self.code, self.is_silent)

    def is_silent(self, start: int) -> bool:
        """
        Whether a function gives its caller nothing.
        """
        return start in self.silent or bool(QUIET.search(self.code.own_name(start)))

    def judge(self, item: compare.Relocation, rva: int) -> list[Finding]:
        """
        Everything the code of one binding says against its declaration.
        """
        function = signature.called_as(item.function)
        scope = function.owner or function.namespace
        result = self.types.shape(function.returns, scope)
        body = self.reader.body(rva)
        ways = self.reader.results(rva)
        floats = self.reader.results(rva, "xmm0") if result.kind == "float" else []
        found = judge_result(result, ways, floats, self.calls.get(rva), lambda at: bool(body) and at in body.place)
        flow = self.flows.get(rva)
        buffer = hidden_buffer(function, result, signature.given(flow, self.flows) if flow else set())
        return found + judge_arguments(function, rva, self.arguments, self.types, buffer)


def check_exe(side: compare.Side, runtime: str, only: tuple[str, ...]) -> tuple[str, int, list[Entry]]:
    """
    The findings of one exe, and how many bindings were read.
    """
    checked, found, count = Checked(side, runtime), [], 0
    for item, rva in checked.bound:
        if only and not item.file.endswith(only):
            continue
        count += 1
        for finding in checked.judge(item, rva):
            returns = signature.called_as(item.function).returns
            entry = Entry(item.function.qualified(), f"{item.file}:{item.line}", returns, item.marker or "", finding.rule, returns if finding.about == "result" else finding.about, finding.level, finding.text)
            entry.code[runtime], entry.address[runtime] = finding.code, f"0x{rva:X}"
            found.append(entry)
    return runtime, count, found


def combine(found: list[list[Entry]]) -> list[Entry]:
    """
    One entry for what several exes say of the same declaration. A class that only the newer exes use past its end has
    grown there: the game makes its objects, so that is for a look, while an argument is the caller's to make.
    """
    entries: dict[tuple, Entry] = {}
    for entry in (entry for some in found for entry in some):
        known = entries.setdefault((*entry.key(), entry.where, entry.level), entry)
        known.code |= entry.code
        known.address |= entry.address
    for entry in entries.values():
        if entry.rule == "reach" and entry.about.startswith("this ") and not set(entry.code) & set(LAID_OUT):
            entry.level, entry.rule = LOOK, "grown"
    return sorted(entries.values(), key=lambda entry: (entry.level != WRONG, entry.level, entry.rule, entry.name))


def run_check(args: argparse.Namespace) -> int:
    """
    Judges the bindings, prints what is found, and exits 1 when a declaration is contradicted that nobody accepted.
    """
    side, only = read_library(args.commonlib), tuple(args.header)
    accepted = read_accepted()
    print(side.tree.label())
    headers.read_layouts()  # fills its cache once, or each process would compile the headers into the same folder
    with ProcessPoolExecutor(len(args.runtime)) as pool:
        runs = list(pool.map(check_exe, [side] * len(args.runtime), args.runtime, [only] * len(args.runtime)))
    if not any(count for _, count, _ in runs):
        raise trees.SourceError("no bound function there")
    print("bound functions read: " + ", ".join(f"{EXES[name]} {count}" for name, count, _ in runs))
    entries = combine([found for _, _, found in runs])
    for entry in entries:
        if known := accepted.get(entry.key()):
            entry.accepted = f"{known['reason']}: {known['evidence']}"
    if args.out:
        args.out.write_text("".join(json.dumps(vars(entry)) + "\n" for entry in entries), encoding="utf-8", newline="\n")
    open_ones = [entry for entry in entries if entry.level != LOOK and not entry.accepted]
    looks = [entry for entry in entries if entry.level == LOOK and not entry.accepted]
    for entry in open_ones + (looks if args.looks else []):
        print_entry(entry)
    print(f"{len(open_ones)} open, {sum(bool(entry.accepted) for entry in entries)} accepted, {len(looks)} looks" + (f" ({', '.join(f'{n} {rule}' for rule, n in Counter(e.rule for e in looks).most_common())})" if looks else ""))
    if not only and set(args.runtime) == set(RUNTIMES) and (unused := set(accepted) - {entry.key() for entry in entries}):
        print("no longer found, remove from accepted.toml: " + "; ".join(sorted(f"{name} ({rule})" for name, rule, _ in unused)))
    print(f"FAILED: {len(open_ones)} open" if open_ones else "PASSED")
    return 1 if open_ones else 0


def print_entry(entry: Entry) -> None:
    """
    One finding, with its instructions on each exe.
    """
    print(f"{entry.level}/{entry.rule}: {entry.where} {entry.declared} {entry.name}: {entry.text}")
    for name, code in entry.code.items():
        print(f"    {name} {entry.address[name]}: " + "; ".join(code))


def run_show(args: argparse.Namespace) -> int:
    """
    Prints, per way out, what the functions with such a name leave in rax or xmm0, and what is found against them.
    """
    side, pattern, any_found = read_library(args.commonlib), re.compile(args.name), False
    for runtime in args.runtime:
        checked = Checked(side, runtime)
        for item, rva in checked.bound:
            if not pattern.search(item.function.qualified()):
                continue
            any_found = True
            function = signature.called_as(item.function)
            shape = checked.types.shape(function.returns, function.owner or function.namespace)
            print(f"--- {runtime} 0x{rva:X} {function.returns} {item.function.qualified()} ({item.file}:{item.line})")
            for i, way in enumerate(checked.reader.results(rva, "xmm0" if shape.kind == "float" else "rax")):
                print(f"  way out {i + 1}: " + "; ".join(f"{source.kind} {source.width or ''} {text}" for source in sorted(way, key=lambda s: (s.at, s.text)) for text in lines({source})))
            for finding in checked.judge(item, rva):
                print(f"  {finding.level}/{finding.rule}: {finding.text} | " + "; ".join(finding.code))
    if not any_found:
        raise trees.SourceError("no bound function with such a name")
    return 0


def main() -> int:
    """
    Parses the command line and runs the command. Exit 2 when an input can't be read.
    """
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    command = commands.add_parser("check", help="judge the bound functions")
    command.add_argument("header", nargs="*", help="only the ones in these headers")
    command.add_argument("--looks", action="store_true", help="also print what is only worth a look")
    command.add_argument("--out", type=Path, metavar="FILE", help="write one JSON line per finding here")
    command.set_defaults(run=run_check)
    command = commands.add_parser("show", help="print what functions leave in the result registers")
    command.add_argument("name", help="a regular expression for the qualified name")
    command.set_defaults(run=run_show)
    for command in commands.choices.values():
        command.add_argument("--runtime", nargs="+", choices=RUNTIMES, default=RUNTIMES, help="only these exes")
        command.add_argument("--commonlib", type=Path, metavar="FOLDER", help="another copy of FO4-CommonLib")
    args = parser.parse_args()
    try:
        return args.run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
