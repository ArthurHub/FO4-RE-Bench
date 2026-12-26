"""HavokReflection: what the game's exes say of Havok's serialized classes, and whether FO4-CommonLib declares them so.

    py -3.13 tools/HavokReflection/havok_reflection.py dump vr hknpWorldCinfo      one class: size, members, enums, defaults
    py -3.13 tools/HavokReflection/havok_reflection.py dump vr --json <file>       every class, for a script
    py -3.13 tools/HavokReflection/havok_reflection.py compare og vr               what differs between two exes; exit 1
    py -3.13 tools/HavokReflection/havok_reflection.py check [class ...]           FO4-CommonLib against the exe; exit 1

The exes are og (1.10.163), ng (1.10.984), ae (1.11.240) and vr. See README.md.
"""

import argparse
import json
import re
import sys
from dataclasses import asdict
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.HavokReflection import check  # noqa: E402
from tools.HavokReflection.reflection import Class, Reader, latest, text  # noqa: E402
from tools.IDMatch.exes import EXES, load  # noqa: E402
from tools.LibxseSync import compare, trees  # noqa: E402
from tools.VRLayoutCheck import headers  # noqa: E402


def chosen(classes: list[Class], names: list[str]) -> list[Class]:
    """
    The classes with one of the names, which may end in `*`; all of them without names.
    """
    patterns = [re.compile(re.escape(name.removeprefix("RE::")).replace(r"\*", ".*") + "$") for name in names]
    unknown = [name for name, pattern in zip(names, patterns) if not any(pattern.match(item.name) for item in classes)]
    if unknown:
        raise trees.SourceError(f"the reflection has no class {', '.join(unknown)}")
    return [item for item in classes if not patterns or any(pattern.match(item.name) for pattern in patterns)]


def run_dump(args: argparse.Namespace) -> int:
    """
    Prints the classes for reading, or writes them as JSON.
    """
    found = chosen(Reader(load(args.exe)).read(), args.type)
    if args.json:
        args.json.write_text(json.dumps([asdict(item) for item in found], indent=1) + "\n", encoding="utf-8", newline="\n")
        print(args.json)
    else:
        print("\n\n".join(map(text, found)))
    print(f"{len(found)} classes, {sum(len(item.members) for item in found)} members")
    return 0


def run_compare(args: argparse.Namespace) -> int:
    """
    Prints the classes two exes describe otherwise, and exits 1 when there are any.
    """
    one, other = (chosen(Reader(load(name)).read(), args.type) for name in (args.one, args.other))
    shapes = [{(item.name, i): item for i, item in enumerate(side)} for side in (one, other)]
    names = [{}, {}]
    for side, kept in zip(shapes, names):
        for (name, _), item in side.items():
            kept.setdefault(name, []).append(item)
    differ = 0
    for name in sorted(names[0].keys() | names[1].keys()):
        left, right = (kept.get(name, []) for kept in names)
        if [item.shape() for item in left] == [item.shape() for item in right]:
            continue
        differ += 1
        lines = [set("\n".join(map(text, some)).splitlines()) for some in (left, right)]
        print(f"{name}: {len(left)} in {args.one}, {len(right)} in {args.other}")
        for sign, exe, some, others in (("-", args.one, *lines), ("+", args.other, *reversed(lines))):
            print("\n".join(f"  {sign} {exe} {line.strip()}" for line in sorted(some - others)))
    print(f"{len(one)} classes in {args.one}, {len(other)} in {args.other}, {differ} differ")
    return 1 if differ else 0


def run_check(args: argparse.Namespace) -> int:
    """
    Compares FO4-CommonLib's classes with the exe's, and exits 1 when one contradicts it.
    """
    classes = latest(chosen(Reader(load(args.exe)).read(), args.type))
    layouts = headers.read_layouts(args.include)["vr" if args.exe == "vr" else "flat"]
    named = check.pairs(classes, layouts)
    results = [check.check_class(classes[name], layouts[declared]) for name, declared in named.items()]
    enums = check.enums(classes, named, compare.load(trees.read_commonlib()))
    print(check.report(results, enums, sorted(classes.keys() - named.keys()), bool(args.type)))
    failed = any(result.wrong for result in results)
    print("FAILED" if failed else "PASSED")
    return 1 if failed else 0


def main() -> int:
    """
    Parses the command line and runs the command. Exit 2 when an input can't be read.
    """
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    names = "only these classes; a name may have a *, as in 'hknp*Cinfo'"
    command = commands.add_parser("dump", help="print the reflected classes of an exe")
    command.add_argument("exe", choices=EXES)
    command.add_argument("type", nargs="*", metavar="class", help=names)
    command.add_argument("--json", type=Path, metavar="FILE", help="write them here as JSON")
    command.set_defaults(run=run_dump)
    command = commands.add_parser("compare", help="print what two exes describe otherwise; exit 1 when anything")
    command.add_argument("one", choices=EXES)
    command.add_argument("other", choices=EXES)
    command.add_argument("type", nargs="*", metavar="class", help=names)
    command.set_defaults(run=run_compare)
    command = commands.add_parser("check", help="check FO4-CommonLib's classes; exit 1 on a contradiction")
    command.add_argument("type", nargs="*", metavar="class", help=names)
    command.add_argument("--exe", choices=EXES, default="vr", help="the exe to check against (default vr)")
    command.add_argument("--include", type=Path, metavar="FOLDER", help="another copy of FO4-CommonLib's include folder (its enums aren't read)")
    command.set_defaults(run=run_check)
    args = parser.parse_args()
    try:
        return args.run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
