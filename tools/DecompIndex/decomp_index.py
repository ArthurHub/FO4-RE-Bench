"""DecompIndex: looks functions, names and class layouts up in f4_decomp, a decompilation of flat 1.10.163.

    py -3.13 tools/DecompIndex/decomp_index.py show 1340948                 a function's source, name and where that is from
    py -3.13 tools/DecompIndex/decomp_index.py show 2267045 --runtime ae    the same from an ID of another version
    py -3.13 tools/DecompIndex/decomp_index.py name "^PlayerCamera::"       functions and data by name
    py -3.13 tools/DecompIndex/decomp_index.py callers 1340948              who refers to it, by the source
    py -3.13 tools/DecompIndex/decomp_index.py callees 1340948              what it refers to
    py -3.13 tools/DecompIndex/decomp_index.py class BSSoundHandle          sizes, offsets, members, where copies disagree
    py -3.13 tools/DecompIndex/decomp_index.py compare [names|layouts]      what differs from FO4-CommonLib
    py -3.13 tools/DecompIndex/decomp_index.py pending                      the ledger's open rows it knows something about

What it says is a claim until the exe agrees. Its code must not be copied: docs/sources.md. See README.md.
"""

import argparse
import re
import sys
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.DecompIndex import against, lookup, members, names, signatures  # noqa: E402
from tools.DecompIndex.resolve import resolve  # noqa: E402
from tools.IDMatch.exes import EXES  # noqa: E402
from tools.LibxseSync.trees import SourceError  # noqa: E402


def run_show(args: argparse.Namespace) -> int:
    """
    Prints the source of each target.
    """
    for target in args.target:
        print(lookup.show(target, resolve(target, args.runtime), args.types, args.max))
    return 0


def run_name(args: argparse.Namespace) -> int:
    """
    Prints the functions and data whose name matches, and exits 1 when none does.
    """
    text, count = lookup.find(args.pattern, args.kind, args.max)
    print(text)
    return 0 if count else 1


def run_neighbours(args: argparse.Namespace) -> int:
    """
    Prints what refers to each target, or what it refers to.
    """
    for target in args.target:
        print(lookup.neighbours(target, resolve(target, args.runtime), args.command == "callers", args.max))
    return 0


def run_class(args: argparse.Namespace) -> int:
    """
    Prints what the source says of each class.
    """
    for name in args.type:
        print(lookup.class_text(name.removeprefix("RE::"), args.copies))
    return 0


def run_compare(args: argparse.Namespace) -> int:
    """
    Prints what differs between FO4-CommonLib and the source tree.
    """
    if args.what in ("names", "all"):
        print(against.names_text(args.kind, args.max))
    if args.what in ("layouts", "all"):
        print(against.layouts_text(args.max))
    if args.what in ("types", "all"):
        print(members.types_text(args.max))
    if args.what in ("signatures", "all"):
        print(signatures.signatures_text(args.kind, args.max))
    return 0


def run_pending(_: argparse.Namespace) -> int:
    """
    Prints the ledger's open rows that have a name, a source or a layout in the source tree.
    """
    print(against.pending_text())
    return 0


def main() -> int:
    """
    Parses the command line and runs the command. Exit 2 when an input can't be read or a target doesn't exist.
    """
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)

    def add(name: str, run: object, what: str, most: int = 0, targets: bool = False, kinds: bool = False) -> argparse.ArgumentParser:
        command = commands.add_parser(name, help=what, description=what)
        command.set_defaults(run=run)
        if targets:
            command.add_argument("target", nargs="+", help="an Address Library ID of the runtime, or an address as 0x...")
            command.add_argument("--runtime", choices=EXES, default="og", help="the version the target is of (default og, 1.10.163)")
        if kinds:
            command.add_argument("--kind", action="append", default=[], choices=names.KINDS, help="only names of this origin; can be repeated")
        if most:
            command.add_argument("--max", type=int, default=most, metavar="N", help=f"at most N lines (default {most})")
        return command

    command = add("show", run_show, "print a function's source, its name and where the name is from", 200, targets=True)
    command.add_argument("--types", action="store_true", help="also the classes it declares for itself, in full")
    command = add("name", run_name, "find functions and data by name; exit 1 when none matches", 100, kinds=True)
    command.add_argument("pattern", help="a regular expression on the name, in any case")
    add("callers", run_neighbours, "print the functions that refer to a function or to data", 100, targets=True)
    add("callees", run_neighbours, "print what a function refers to", 100, targets=True)
    command = add("class", run_class, "print the sizes, offsets and members the source gives a class, and where its copies disagree")
    command.add_argument("type", nargs="+", help="a class, with or without its namespace")
    command.add_argument("--copies", action="store_true", help="also every copy, with its function and note")
    command = add("compare", run_compare, "print what differs from FO4-CommonLib's bindings, layouts, member types and signatures", 400, kinds=True)
    command.add_argument("what", nargs="?", choices=("names", "layouts", "types", "signatures", "all"), default="all")
    add("pending", run_pending, "print the ledger's open rows the source has a name, a source or a layout for")
    args = parser.parse_args()
    try:
        return args.run(args)
    except SourceError as error:
        print(f"error: {error}", file=sys.stderr)
    except re.error as error:
        print(f"error: {error.pattern!r} is no regular expression: {error}", file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
