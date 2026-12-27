"""Disasm: reads the code of the game's exes, one function, address or class at a time.

    py -3.13 tools/Disasm/disasm.py show vr 1340948 0x835500           a function, its call targets and data named
    py -3.13 tools/Disasm/disasm.py show vr 1340948 --grep "^call"     only the instructions that match
    py -3.13 tools/Disasm/disasm.py range og 0x1000 0x1040             a range, whatever is there
    py -3.13 tools/Disasm/disasm.py diff og:1340948 vr:1340948         what differs between two builds of a function
    py -3.13 tools/Disasm/disasm.py callers vr 1340948 --args rdx,r8   who calls it, and what sets the arguments
    py -3.13 tools/Disasm/disasm.py refs vr 303410 --span 0x20         what refers to a global, or a --string
    py -3.13 tools/Disasm/disasm.py uses vr 0xF00000 0xF10000 "0x9c8"  the instructions of a range that match
    py -3.13 tools/Disasm/disasm.py functions vr 0xF00000 0xF01000     the functions of a range
    py -3.13 tools/Disasm/disasm.py fields vr 1340948                  what a function uses behind an argument
    py -3.13 tools/Disasm/disasm.py makers og,vr PlayerCamera          the functions that store a class's vtable
    py -3.13 tools/Disasm/disasm.py slots vr PlayerCamera              the functions in a vtable's slots
    py -3.13 tools/Disasm/disasm.py start 1340948:2267045              the bytes a hook at the start replaces
    py -3.13 tools/Disasm/disasm.py where vr 0x835510                  what an address is
    py -3.13 tools/Disasm/disasm.py names "^PlayerCamera::"            IDs by name
    py -3.13 tools/Disasm/disasm.py hint 2222410 "^PlayerCamera::"     names of an unproven list for 1.11.240: hints only

The exes are og (1.10.163), ng (1.10.984), ae (1.11.240) and vr. A target is an ID of that exe's Address Library or an
address as 0x..., with or without the image base. See README.md.
"""

import argparse
import re
import sys
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.Disasm import listing, search  # noqa: E402
from tools.Disasm.reader import Code  # noqa: E402
from tools.IDMatch.exes import EXES, load  # noqa: E402
from tools.LibxseSync.trees import SourceError  # noqa: E402
from tools.ModREIndex.image import IMAGE_BASE  # noqa: E402
from tools.VRLayoutCheck.flow import read_flows  # noqa: E402


def open_exe(name: str) -> Code:
    """
    One of the exes by its short name.
    """
    if name not in EXES:
        raise SourceError(f"no exe {name}: one of {', '.join(EXES)}")
    return Code(load(name))


def address(text: str) -> int:
    """
    An address as the command line writes it, in hex, with or without the image base.
    """
    value = int(text, 16)
    return value - IMAGE_BASE if value >= IMAGE_BASE else value


def run_show(args: argparse.Namespace) -> int:
    """
    Prints the listing of each target.
    """
    code = open_exe(args.exe)
    for target in args.target:
        print(listing.show(code, target, args.max, args.grep, args.context, args.compact))
    return 0


def run_range(args: argparse.Namespace) -> int:
    """
    Prints the instructions of a range, with a heading at each function's start.
    """
    code = open_exe(args.exe)
    for found in code.between(args.low, args.high):
        if found.address in code.exe.functions:
            print(f"--- {found.address:#x} {code.name(found.address)}".rstrip())
        print(listing.line(code, found))
    return 0


def run_diff(args: argparse.Namespace) -> int:
    """
    Prints what differs between two builds of a function, and exits 1 when anything does.
    """
    sides = []
    for text in (args.one, args.other):
        exe, separator, target = text.partition(":")
        if not separator:
            raise SourceError(f"{text}: write <exe>:<ID or 0x address>")
        sides += [open_exe(exe), target]
    text, differ = listing.compare(*sides, args.max)
    print(text)
    return 1 if differ else 0


def run_callers(args: argparse.Namespace) -> int:
    """
    Prints the calls of each target.
    """
    code = open_exe(args.exe)
    for target in args.target:
        print(search.callers(code, target, args.args.split(",") if args.args else [], args.max))
    return 0


def run_refs(args: argparse.Namespace) -> int:
    """
    Prints what refers to each target, or to each string that holds the text.
    """
    if bool(args.string) == bool(args.target):
        raise SourceError("name targets, or give --string")
    code = open_exe(args.exe)
    places = search.strings(code, args.string) if args.string else [code.resolve(target) for target in args.target]
    if not places:
        raise SourceError(f"{EXES[args.exe]} has no string with {args.string!r}")
    for place in places:
        print(search.references(code, place, place + args.span, args.max))
    return 0


def run_uses(args: argparse.Namespace) -> int:
    """
    Prints the instructions of a range that match.
    """
    print(search.uses(open_exe(args.exe), args.low, args.high, args.pattern, args.max))
    return 0


def run_functions(args: argparse.Namespace) -> int:
    """
    Prints the functions of a range.
    """
    print(search.functions(open_exe(args.exe), args.low, args.high, args.max))
    return 0


def run_fields(args: argparse.Namespace) -> int:
    """
    Prints what each function uses behind an argument.
    """
    code = open_exe(args.exe)
    flows = read_flows(code.exe)
    for target in args.target:
        print(search.fields(code, flows, target, args.argument))
    return 0


def run_makers(args: argparse.Namespace) -> int:
    """
    Prints the functions that use each class's vtables, on each exe.
    """
    for exe in args.exe.split(","):
        code = open_exe(exe)
        flows = read_flows(code.exe)
        for name in args.type:
            print(search.makers(code, flows, name))
    return 0


def run_slots(args: argparse.Namespace) -> int:
    """
    Prints a vtable's slots, on each exe.
    """
    for exe in args.exe.split(","):
        print(search.slots(open_exe(exe), args.target, args.part, int(args.first, 16), args.count, args.body))
    return 0


def run_start(args: argparse.Namespace) -> int:
    """
    Prints the first bytes of each function on the four exes.
    """
    codes = {name: open_exe(name) for name in EXES}
    for text in args.target:
        og, ng, vr, ae, *more = [*text.split(":"), "", "", ""]
        if not og or not ng or any(more):
            raise SourceError(f"{text}: write <og>:<ng>[:<vr>[:<ae>]]")
        print(f"--- {text}")
        for name, target in {"og": og, "ng": ng, "ae": ae or ng, "vr": vr or og}.items():
            rva = codes[name].resolve(target)
            print(f"  {name} {rva:#x} {search.prologue(codes[name], rva)}  ; {codes[name].name(rva, 60)}")
    return 0


def run_where(args: argparse.Namespace) -> int:
    """
    Prints what each address is.
    """
    code = open_exe(args.exe)
    for target in args.target:
        print(search.place(code, target))
    return 0


def run_names(args: argparse.Namespace) -> int:
    """
    Prints the IDs whose name matches, and exits 1 when none does.
    """
    found = search.named(args.pattern)
    for number, library, name in found[: args.max]:
        print(f"{number} ({library}) {name}")
    print(f"{len(found)} names match" + (f", {args.max} shown: --max shows more" if len(found) > args.max else ""))
    return 0 if found else 1


def run_hint(args: argparse.Namespace) -> int:
    """
    Prints what the 1.11.240 hint list has for each target, and exits 1 when it has nothing for one.
    """
    code = open_exe("ae")
    missing = 0
    for wanted in args.target:
        found = search.hinted(code, wanted)
        print("\n".join(found[: args.max] or [f"no hint for {wanted}"]))
        if len(found) > args.max:
            print(f"{len(found)} names match, {args.max} shown: --max shows more")
        missing += not found
    print("A hint proves nothing: read the function in the exe before you use its name.")
    return 1 if missing else 0


def main() -> int:
    """
    Parses the command line and runs the command. Exit 2 when an input can't be read or a target doesn't exist.
    """
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    target = "an Address Library ID of that exe, or an address as 0x..."

    def add(name: str, run: object, what: str, exe: str = "og, ng, ae or vr", most: int = 0) -> argparse.ArgumentParser:
        command = commands.add_parser(name, help=what, description=what)
        command.set_defaults(run=run)
        if exe:
            command.add_argument("exe", help=exe)
        if most:
            command.add_argument("--max", type=int, default=most, metavar="N", help=f"at most N lines (default {most})")
        return command

    def add_range(command: argparse.ArgumentParser) -> None:
        command.add_argument("low", type=address, help="the first address, 0x...")
        command.add_argument("high", type=address, help="the address behind the last")

    several = "og, ng, ae or vr, or several with commas"
    command = add("show", run_show, "print a function's instructions, call targets and data named", most=400)
    command.add_argument("target", nargs="+", help=target)
    command.add_argument("--grep", metavar="REGEX", help="only the instructions whose text or remark matches")
    command.add_argument("--context", type=int, default=0, metavar="N", help="with --grep: N instructions around each match")
    command.add_argument("--compact", action="store_true", help="many instructions a line, without those of the stack frame")
    add_range(add("range", run_range, "print the instructions of a range"))
    command = add("diff", run_diff, "print what differs between two builds of a function; exit 1 when anything does", exe="", most=60)
    command.add_argument("one", help="<exe>:<ID or 0x address>")
    command.add_argument("other", help="<exe>:<ID or 0x address>")
    command = add("callers", run_callers, "print every direct call of a function, and the vtables that hold it", most=100)
    command.add_argument("target", nargs="+", help=target)
    command.add_argument("--args", metavar="REGISTERS", help="also what sets these registers before each call, such as rcx,edx,xmm1")
    command = add("refs", run_refs, "print the instructions and pointers that refer to an address or a string", most=100)
    command.add_argument("target", nargs="*", help=target)
    command.add_argument("--string", metavar="TEXT", help="every string that holds this text")
    command.add_argument("--span", type=lambda text: int(text, 0), default=1, metavar="BYTES", help="also what is up to this far behind the address, such as an object's members")
    command = add("uses", run_uses, "print the instructions of a range's functions that match", most=200)
    add_range(command)
    command.add_argument("pattern", help="a regular expression on the instruction's text, such as '\\+ 0x9c8\\]'")
    add_range(add("functions", run_functions, "print the functions of a range with their size and callers", most=200))
    command = add("fields", run_fields, "print the offsets a function reads and writes behind one of its arguments")
    command.add_argument("target", nargs="+", help=target)
    command.add_argument("--argument", type=int, default=0, choices=range(4), help="which argument (default 0: this)")
    command = add("makers", run_makers, "print the functions that store a class's vtables, with the size they allocate", exe=several)
    command.add_argument("type", nargs="+", help="a class with RTTI, as the exe names it")
    command = add("slots", run_slots, "print the functions in a vtable's slots", exe=several)
    command.add_argument("target", help="a class with RTTI, or the vtable's ID or address")
    command.add_argument("--part", default="0x0", metavar="OFFSET", help="the vtable for the base at this offset (default 0x0)")
    command.add_argument("--first", default="0", metavar="SLOT", help="the first slot to print, in hex")
    command.add_argument("--count", type=int, default=search.MAX_SLOTS, metavar="N", help="how many slots to print")
    command.add_argument("--body", type=int, default=0, metavar="N", help="also each function's first N instructions")
    command = add("start", run_start, "print the instructions' bytes that a 5-byte hook at a function's start replaces, on every exe", exe="")
    command.add_argument("target", nargs="+", help="<og>:<ng>[:<vr>[:<ae>]], each an ID or an address; vr is og's ID and ae ng's when left out")
    command = add("where", run_where, "print what an address is: in a function, a vtable, a global")
    command.add_argument("target", nargs="+", help=target)
    command = add("names", run_names, "find IDs by name in the address-library database and the 1.11.221 PDB; exit 1 when none matches", exe="", most=100)
    command.add_argument("pattern", help="a regular expression on the name")
    command = add("hint", run_hint, "print what an unproven name list for 1.11.240 calls a function; exit 1 when it has nothing", exe="", most=100)
    command.add_argument("target", nargs="+", help="an ID or address of 1.11.240, or a regular expression on the name")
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
