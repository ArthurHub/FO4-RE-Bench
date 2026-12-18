"""IDMatch: finds the same function or data in two of the game's exes, and checks FO4-CommonLib's flat IDs.

    py -3.13 tools/IDMatch/id_match.py match --from ng --to og 2267042 0xF42DC0   the twins of IDs or addresses
    py -3.13 tools/IDMatch/id_match.py backlog                                    OG and VR for every open libxse ID
    py -3.13 tools/IDMatch/id_match.py check [--since <commit>] [header ...]      exit 1 when an ID is wrong
    py -3.13 tools/IDMatch/id_match.py holdout                                    how good the matcher is

The exes are og (1.10.163), ng (1.10.984), ae (1.11.240) and vr, from inputs/. The first run disassembles them into
cache/, which needs capstone; after that any Python 3.11+ will do. See README.md.
"""

import argparse
import json
import sys
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.IDMatch import backlog, check, holdout, runs  # noqa: E402
from tools.IDMatch.exes import EXES, LIBRARIES  # noqa: E402
from tools.LibxseSync import compare, ledger, pdb, trees  # noqa: E402
from tools.ModREIndex.engine import read_vr_ids  # noqa: E402


def run_match(args: argparse.Namespace) -> int:
    """
    Prints one JSON line per target: its twin, or the candidates when no one passes the gate.
    """
    source = getattr(args, "from")
    ids = pdb.read_address_library(trees.ROOT / "inputs" / "addresslib" / LIBRARIES[source]) if source in LIBRARIES else read_vr_ids()
    places = {}
    for target in args.target:
        rva = int(target, 16) % 0x140000000 if target.lower().startswith("0x") else ids.get(int(target))
        if rva is None:
            raise trees.SourceError(f"{EXES[source]} has no ID {target}")
        places[target] = rva
    found, _ = runs.run(runs.Job(source, args.to, sorted(set(places.values())), []))
    for target, rva in places.items():
        print(json.dumps({"target": target, "rva": f"0x{rva:X}", args.to: found[rva]}, ensure_ascii=False))
    return 0


def run_backlog(_: argparse.Namespace) -> int:
    """
    Rewrites backlog.jsonl and prints its counts.
    """
    found = backlog.build()
    backlog.save(found)
    print(f"{len(found)} open libxse functions, OG: " + ", ".join(f"{n} {verdict}" for verdict, n in Counter(item["og"]["verdict"] for item in found).most_common()))
    vr = [item["vr"] for item in found if "vr" in item]
    for title, some in (("in the VR library", [v for v in vr if v["in_library"]]), ("not in it", [v for v in vr if not v["in_library"]])):
        print(f"{len(some)} OG IDs {title}: " + ", ".join(f"{n} {verdict}" for verdict, n in Counter(v["verdict"] for v in some).most_common()))
    print(backlog.BACKLOG)
    return 0


def run_check(args: argparse.Namespace) -> int:
    """
    Checks the relocations of the given headers, or the whole library, and exits 1 on a problem.
    """
    tree = trees.read_commonlib()
    tables = args.tables or any(header.endswith("_IDs.h") for header in args.header)
    bindings = check.read_bindings(compare.load(tree), tables)
    if args.since:
        bindings = check.changed(bindings, check.read_bindings(compare.load(trees.read_commonlib(args.since)), tables))
    bindings = check.in_headers(bindings, args.header)
    if args.header and not bindings and not args.since:
        raise trees.SourceError(f"no relocation with a flat ID in {', '.join(args.header)}")
    if bindings:
        check.check(bindings, ledger.load())
    write(check.report(bindings, tree), args.out)
    failed = any(item.problems for item in bindings)
    print("FAILED" if failed else "PASSED")
    return 1 if failed else 0


def run_holdout(args: argparse.Namespace) -> int:
    """
    Measures the matcher on every pair of exes at once.
    """
    with ProcessPoolExecutor(runs.WORKERS) as pool:
        write(holdout.report(list(pool.map(holdout.measure, holdout.RUNS))), args.out)
    return 0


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
    command = commands.add_parser("match", help="find the twins of IDs or addresses")
    command.add_argument("--from", choices=EXES, required=True, help="the exe the targets are in")
    command.add_argument("--to", choices=EXES, required=True, help="the exe to find them in")
    command.add_argument("target", nargs="+", help="an Address Library ID, or an address as 0x...")
    command.set_defaults(run=run_match)
    commands.add_parser("backlog", help="find OG and VR for every open libxse function").set_defaults(run=run_backlog)
    command = commands.add_parser("check", help="check FO4-CommonLib's flat IDs; exit 1 on a problem")
    command.add_argument("header", nargs="*", help="only the relocations in these headers")
    command.add_argument("--since", metavar="COMMIT", help="only the relocations that FO4-CommonLib didn't have at this commit")
    command.add_argument("--tables", action="store_true", help="also the RTTI, vtable and NiRTTI tables")
    command.add_argument("--out", type=Path, metavar="FILE", help="write the report here")
    command.set_defaults(run=run_check)
    command = commands.add_parser("holdout", help="measure the matcher on known pairs it is not given")
    command.add_argument("--out", type=Path, metavar="FILE", help="write the report here")
    command.set_defaults(run=run_holdout)
    args = parser.parse_args()
    try:
        return args.run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
