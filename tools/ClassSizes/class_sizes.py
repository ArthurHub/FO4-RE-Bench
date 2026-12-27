"""ClassSizes: how large the game's classes are on each exe, and what proves it.

    py -3.13 tools/ClassSizes/class_sizes.py size <class> [...]     the sizes of these classes, with the proof
    py -3.13 tools/ClassSizes/class_sizes.py size --pending         of every type row still pending in the ledger
    py -3.13 tools/ClassSizes/class_sizes.py check [class ...]      forgets FO4-CommonLib's sizes, works them out and compares

The exes are og (1.10.163), ng (1.10.984), ae (1.11.240) and vr. See README.md.
"""

import argparse
import json
import sys
from collections import Counter
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.ClassSizes.evidence import Exe  # noqa: E402
from tools.ClassSizes.solve import WEAK, Solver, end, plain  # noqa: E402
from tools.IDMatch.exes import EXES, load  # noqa: E402
from tools.LibxseSync import trees  # noqa: E402
from tools.VRLayoutCheck import headers  # noqa: E402
from tools.VRLayoutCheck.binary import Binary  # noqa: E402
from tools.VRLayoutCheck.flow import read_flows  # noqa: E402

LEDGER = Path(__file__).resolve().parent.parent / "LibxseSync/ledger.jsonl"


def pending() -> list[str]:
    """
    The classes of the ledger's type rows that are still pending.
    """
    rows = (json.loads(line) for line in LEDGER.read_text(encoding="utf-8").splitlines() if line)
    return [row["name"] for row in rows if row["kind"] == "type" and row["status"] == "pending"]


def solver(names: list[str], include: Path | None = None) -> Solver:
    """
    The four exes, with every size FO4-CommonLib declares but those of `names`.
    """
    layouts, left_out = headers.read_layouts(include), set(names)
    exes = {}
    for name in EXES:
        exe = load(name)
        declared = layouts["vr" if name == "vr" else "flat"]
        exes[name] = Exe(Binary(exe, read_flows(exe)), {key: item.size for key, item in declared.items() if key not in left_out})
    return Solver(exes)


def report(found: Solver, name: str) -> list[str]:
    """
    A class's lines: one for each exe that names it, its size with the proof, or how far its code reaches.
    """
    lines = []
    for exe, side in found.exes.items():
        if name not in side.nodes:
            continue
        size = found.found[exe].get(name)
        reach = end(found.touched(exe, name))
        weak = " - too weak alone" if size and size.rule in WEAK else ""
        lines.append(f"  {exe:3} {size.size:#x} by {size.rule}{weak}: {size.why}" if size else f"  {exe:3} at least {reach:#x}: nothing says where it ends")
    return [plain(name), *lines] if lines else [f"{plain(name)}: no exe has type information for it"]


def run_size(args: argparse.Namespace) -> int:
    """
    Prints the sizes, and exits 1 when a class has none on some exe.
    """
    names = [name.removeprefix("RE::") for name in args.type] + (pending() if args.pending else [])
    if not names:
        raise trees.SourceError("no class named; give some or --pending")
    found = solver(names, args.include)
    found.solve(names)
    print("\n".join("\n".join(report(found, name)) for name in names))
    counts = Counter()
    for name in names:
        here = [exe for exe, side in found.exes.items() if name in side.nodes]
        sized = [found.found[exe][name].rule not in WEAK for exe in here if name in found.found[exe]]
        counts["no type information" if not here else "proven" if len(sized) == len(here) and all(sized) else "not wholly proven" if sized else "open"] += 1
    print(", ".join(f"{count} {kind}" for kind, count in sorted(counts.items())))
    return 0 if set(counts) == {"proven"} else 1


def run_check(args: argparse.Namespace) -> int:
    """
    Works out sizes that FO4-CommonLib declares already without looking at them, and exits 1 when a strong rule gives another.
    Each class is one of its own: what is built on it or holds it keeps its declared size.
    """
    layouts = headers.read_layouts(args.include)
    names = [name.removeprefix("RE::") for name in args.type]
    found = solver([], args.include)
    wrong, right = [], {rule: Counter() for rule in EXES}
    for exe, side in found.exes.items():
        declared = {name: item.size for name, item in layouts["vr" if exe == "vr" else "flat"].items()}
        for name in names or sorted(side.binary.classes.keys() & declared.keys()):
            if name not in side.nodes or name not in declared or declared[name] <= 1:
                continue
            kept = side.sizes.pop(name)
            side.known.clear() if args.type else None
            for rule in found.rules:
                size = rule(exe, name)
                if size:
                    right[exe][size.rule] += size.size == kept
                    if size.size != kept:
                        wrong.append((exe, name, size, kept))
                    break
            side.sizes[name] = kept
    for exe, counts in right.items():
        print(f"{exe}: " + ", ".join(f"{count} by {rule}" for rule, count in counts.most_common()))
    print("\n".join(f"{exe} {plain(name)}: declared {kept:#x}, {size.size:#x} by {size.rule}: {size.why}" for exe, name, size, kept in wrong))
    failed = any(size.rule not in WEAK for _, _, size, _ in wrong)
    print(f"{sum(map(Counter.total, right.values()))} agree, {len(wrong)} don't")
    print("FAILED" if failed else "PASSED")
    return 1 if failed else 0


def main() -> int:
    """
    Parses the command line and runs the command. Exit 2 when an input can't be read.
    """
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    for name, text, run in (("size", "print classes' sizes and their proof; exit 1 when one isn't proven", run_size), ("check", "compare with the sizes declared already; exit 1 when they differ", run_check)):
        command = commands.add_parser(name, help=text)
        command.add_argument("type", nargs="*", metavar="class", help="as FO4-CommonLib names it, without RE::")
        command.add_argument("--include", type=Path, metavar="FOLDER", help="another copy of FO4-CommonLib's include folder")
        command.set_defaults(run=run)
    commands.choices["size"].add_argument("--pending", action="store_true", help="the ledger's pending type rows")
    args = parser.parse_args()
    try:
        return args.run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
