"""VRLayoutCheck: FO4-CommonLib's struct layouts, vtables and signatures against the game's exes.

    py -3.13 tools/VRLayoutCheck/layout_check.py check [--since <commit>] [class or header ...]   exit 1 on a contradiction
    py -3.13 tools/VRLayoutCheck/layout_check.py show PlayerCamera            one class, field by field and slot by slot
    py -3.13 tools/VRLayoutCheck/layout_check.py signature [--runtime vr|og|ng|ae] [function or header ...]    exit 1 on a contradiction
    py -3.13 tools/VRLayoutCheck/layout_check.py overloads [class ...]          exit 1 on overloads in another order

The headers are compiled with Visual Studio, in the configurations the bench builds; the exes come from inputs/. The
first run follows every function of the exes, which needs capstone, and keeps the result in IDMatch's cache/. See
README.md.
"""

import argparse
import io
import shutil
import sys
import tarfile
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.IDMatch.exes import load  # noqa: E402
from tools.IDMatch.functions import CACHE  # noqa: E402
from tools.LibxseSync import compare, trees  # noqa: E402
from tools.VRLayoutCheck import accepted, callers, check, headers, overloads, signature  # noqa: E402
from tools.VRLayoutCheck.binary import Binary  # noqa: E402
from tools.VRLayoutCheck.flow import read_flows  # noqa: E402
from tools.VRLayoutCheck.shift import Pairs  # noqa: E402


def read_checker(runtimes: tuple[str, ...]) -> check.Checker:
    """
    The library's working tree and the given exes, ready to compare. VR and OG are always among them.
    """
    layouts = headers.read_layouts()
    binaries = {}
    for name in runtimes:
        exe = load(name)
        binaries[name] = Binary(exe, read_flows(exe))
    return check.Checker(layouts, binaries, Pairs(binaries["og"], binaries["vr"]), compare.load(trees.read_commonlib()))


def layouts_at(commit: str) -> dict[str, dict[str, headers.Declared]]:
    """
    The layouts of the library at a commit, compiled from a copy of its headers.
    """
    repo, folder = trees.source_path("fo4_commonlib"), CACHE / "since"
    shutil.rmtree(folder, ignore_errors=True)
    tarfile.open(fileobj=io.BytesIO(trees.git(repo, "archive", "--format=tar", commit, "CommonLibF4/include"))).extractall(folder, filter="data")
    return headers.read_layouts(folder / "CommonLibF4" / "include", "since-layouts")


def wanted(name: str, file: str, asked: list[str]) -> bool:
    """
    Whether a class or function, in its file, is among the names and headers asked for; everything is without any.
    """
    ends = [Path(item).as_posix().removeprefix("RE::") for item in asked]
    return not ends or any(name == end or end.endswith(".h") and (file.endswith("/" + end) or file == end) for end in ends)


def run_check(args: argparse.Namespace) -> int:
    """
    Checks the classes asked for, or all of them, and exits 1 when an exe contradicts one and accepted.toml doesn't
    have the finding. Only a check of all classes can tell that an entry there is stale.
    """
    entries = [entry for entry in accepted.read() if entry["kind"] not in ("overloads", "signature")]
    checker = read_checker(("vr", "og") if args.quick else ("vr", "og", "ng", "ae"))
    if args.since:
        names = check.changed(checker, layouts_at(args.since), compare.load(trees.read_commonlib(args.since)))
    else:
        names = sorted({name for configuration in ("vr", "flat") for name in checker.layouts[configuration] if "<" not in name})
    files = {name: found.file for name, found in checker.side.types.items()}
    names = [name for name in names if wanted(name, files.get(name, ""), args.what)]
    if args.what and not names and not args.since:
        raise trees.SourceError(f"no class is {', '.join(args.what)} or in such a header")
    results = [checker.check(name) for name in names]
    stale = accepted.apply(results, entries, {check.NAMES[name] for name in checker.binaries})
    some = bool(args.what or args.since)
    write(check.report(results, checker.side.tree.label(), some, [] if some else stale), args.out)
    failed = any(result.contradicted for result in results)
    print("FAILED" if failed else "PASSED")
    return 1 if failed else 0


def run_show(args: argparse.Namespace) -> int:
    """
    Prints everything known about one class.
    """
    checker, name = read_checker(("vr", "og", "ng", "ae")), args.name.removeprefix("RE::")
    if not any(name in side for side in (*checker.layouts.values(), *(binary.classes for binary in checker.binaries.values()))):
        raise trees.SourceError(f"neither the library nor an exe has a class {name}")
    write(check.describe(checker, name), args.out)
    return 0


def run_signature(args: argparse.Namespace) -> int:
    """
    Checks the library's bound functions against a runtime's code of them and its calls of them, and exits 1 when the code
    contradicts a declaration and accepted.toml doesn't have the finding. One that is only for a look doesn't fail.
    """
    side, exe = compare.load(trees.read_commonlib()), load(args.runtime)
    wanted_at = {rva for _, rva in signature.bound(side, exe.ids, args.runtime)}
    flows = signature.add_leaves(exe, read_flows(exe), wanted_at)
    types = headers.read_layouts()["vr" if args.runtime == "vr" else "flat"]
    found = signature.read_signatures(side, exe.ids, flows, types, args.runtime, callers.read_calls(exe, wanted_at))
    stale = signature.accept(found, [entry for entry in accepted.read() if entry["kind"] == "signature"], check.NAMES[args.runtime])
    if args.since:
        before = {name for name, _ in signature.declared_at(side) & signature.declared_at(compare.load(trees.read_commonlib(args.since)))}
        found = [item for item in found if item.name not in before]
    found = [item for item in found if wanted(item.name, item.where.rpartition(":")[0], args.what)]
    some = bool(args.what or args.since)
    write(signature.report(found, check.NAMES[args.runtime], some, [] if some else stale), args.out)
    failed = signature.contradicted(found)
    print("FAILED" if failed else "PASSED")
    return 1 if failed else 0


def run_overloads(args: argparse.Namespace) -> int:
    """
    Checks the slot MSVC gives each overloaded virtual function against the game's function there, on all four exes,
    and exits 1 when a class declares an overload set in another order than the game's and accepted.toml doesn't have it.
    """
    side = compare.load(trees.read_commonlib())
    found = overloads.candidates(side)
    asked = {name.removeprefix("RE::") for name in args.what}
    if asked and not any(overload.owner in asked for overload in found):
        raise trees.SourceError(f"no class {', '.join(args.what)} declares overloaded virtual functions")
    slots = overloads.read_slots(side, found)
    binaries = {}
    for name in ("vr", "og", "ng", "ae"):
        exe = load(name)
        binaries[name] = Binary(exe, read_flows(exe))
    layouts = headers.read_layouts()
    results = overloads.evaluate(found, slots, layouts, binaries, asked or None)
    stale = overloads.accept(results, [entry for entry in accepted.read() if entry["kind"] == "overloads"])
    write(overloads.report(results, binaries, layouts, args.all, [] if asked else stale), args.out)
    failed = any(result.wrong and not result.reason for result in results)
    print("FAILED" if failed else "PASSED")
    return 1 if failed else 0


def write(text: str, out: Path | None) -> None:
    """
    Prints a report, or writes it to a file and says where.
    """
    if out:
        out.write_text(text, encoding="utf-8", newline="\n")
        print(out)
    else:
        sys.stdout.reconfigure(encoding="utf-8")
        print(text)


def main() -> int:
    """
    Parses the command line and runs the command. Exit 2 when an input can't be read.
    """
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    command = commands.add_parser("check", help="check the declared layouts and vtables; exit 1 on a contradiction")
    command.add_argument("what", nargs="*", help="only these classes, or the classes in these headers")
    command.add_argument("--since", metavar="COMMIT", help="only the classes FO4-CommonLib declared otherwise at this commit")
    command.add_argument("--quick", action="store_true", help="check the flat layouts on 1.10.163 only")
    command.set_defaults(run=run_check)
    command = commands.add_parser("show", help="one class, field by field and slot by slot")
    command.add_argument("name", help="the class, such as PlayerCamera")
    command.set_defaults(run=run_show)
    command = commands.add_parser("signature", help="the bound functions' signatures against their code and its callers; exit 1 on a contradiction")
    command.add_argument("what", nargs="*", help="only these functions, or the functions in these headers")
    command.add_argument("--since", metavar="COMMIT", help="only the functions whose code FO4-CommonLib didn't have at this commit")
    command.add_argument("--runtime", choices=("vr", "og", "ng", "ae"), default="vr", help="the exe to read: VR, 1.10.163, 1.10.984 or 1.11.240")
    command.set_defaults(run=run_signature)
    command = commands.add_parser("overloads", help="the overloaded virtual functions' slots against the game's; exit 1 on another order")
    command.add_argument("what", nargs="*", help="only these classes")
    command.add_argument("--all", action="store_true", help="also list the sets in the game's order")
    command.set_defaults(run=run_overloads)
    for command in commands.choices.values():
        command.add_argument("--out", type=Path, metavar="FILE", help="write the report here")
    args = parser.parse_args()
    try:
        return args.run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
