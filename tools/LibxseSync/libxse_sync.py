"""LibxseSync: what libxse/commonlibf4 has that FO4-CommonLib lacks or declares differently, and the ledger of it.

    python tools/LibxseSync/libxse_sync.py report [--out <file>]    every difference, as Markdown
    python tools/LibxseSync/libxse_sync.py update                   add a ledger row for each new item
    python tools/LibxseSync/libxse_sync.py check                    check the ledger; exit 1 on a problem

Each takes --libxse <commit> and --commonlib <commit>.

Both libraries are read from the paths in inputs/sources.toml: the working tree, or a commit read from the repo
without checking it out. Needs Python 3.11+, git, and nothing else. See README.md.
"""

import argparse
import json
import sys
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.LibxseSync import compare, history, ledger, pdb, report, trees  # noqa: E402


def run_report(args: argparse.Namespace) -> int:
    """
    Compares the two libraries and prints the report, or writes it to --out.
    """
    libxse = compare.load(trees.read_libxse(args.libxse))
    commonlib = compare.load(trees.read_commonlib(args.commonlib))
    commits = history.fix_commits(trees.source_path("libxse_commonlibf4"), commonlib.tree, until=libxse.tree.commit)
    text = report.build(libxse, commonlib, commits)
    if args.out:
        args.out.write_text(text, encoding="utf-8", newline="\n")
        print(text.partition("\n## ")[0].strip())
        print(f"\nThe whole report: {args.out}")
    else:
        sys.stdout.reconfigure(encoding="utf-8")
        print(text, end="")
    return 0


def collect(args: argparse.Namespace, since: str, names: dict[int, str]) -> tuple[compare.Side, compare.Side, ledger.Findings]:
    """
    Compares the two libraries and returns them with the ledger rows the comparison makes.
    """
    libxse = compare.load(trees.read_libxse(args.libxse))
    commonlib = compare.load(trees.read_commonlib(args.commonlib))
    commits = history.fix_commits(trees.source_path("libxse_commonlibf4"), commonlib.tree, since, libxse.tree.commit)
    return libxse, commonlib, ledger.collect(libxse, commonlib, commits, names)


def read_sync_point() -> str:
    """
    The libxse commit the ledger was last updated to, or the fork point when there is no ledger yet.
    """
    return json.loads(ledger.SYNC.read_text(encoding="utf-8"))["libxse"] if ledger.SYNC.is_file() else history.FORK_POINT


def run_update(args: argparse.Namespace) -> int:
    """
    Adds a row for each item that has none and moves the sync point to libxse's commit.
    """
    libxse, commonlib, found = collect(args, read_sync_point(), pdb.names_by_id())
    rows = ledger.load()
    added = ledger.merge(rows, found)
    ledger.save(rows)
    point = {"libxse": libxse.tree.commit, "libxse_date": libxse.tree.date, "commonlib": commonlib.tree.commit}
    ledger.SYNC.write_text(json.dumps(point, indent=2) + "\n", encoding="utf-8", newline="\n")
    for row in added[:40]:
        print(f"  {row['slice']:4} {row['kind']:7} {row['name']}")
    if len(added) > 40:
        print(f"  and {len(added) - 40} more")
    print(f"{len(added)} rows added, {len(rows)} in all, at {libxse.tree.label()}")
    return 0


def run_check(args: argparse.Namespace) -> int:
    """
    Checks the ledger against both libraries, and prints its coverage and libxse's commits since the sync point.
    """
    point = read_sync_point()
    libxse, commonlib, found = collect(args, point, {})
    rows = ledger.load()
    wrong = ledger.check(rows, found)
    print(f"{libxse.tree.label()}, {commonlib.tree.label()}\n")
    print(ledger.coverage(rows))
    print("\n" + ledger.proofs(rows))
    log = trees.git(trees.source_path("libxse_commonlibf4"), "log", "--no-merges", "--format=%h %cs %s", f"{point}..{libxse.tree.commit}")
    if subjects := log.decode("utf-8", "replace").splitlines():
        print(f"\n{len(subjects)} libxse commits since the sync point:")
        print("\n".join(f"  {subject}" for subject in subjects))
    print("\n" + ("\n".join(f"  {problem}" for problem in wrong) + f"\nFAILED: {len(wrong)} problems" if wrong else "PASSED"))
    return 1 if wrong else 0


def main() -> int:
    """
    Parses the command line and runs the command. Exit 2 when a source can't be read.
    """
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    for name, run, what in (
        ("report", run_report, "compare the two libraries and report every difference"),
        ("update", run_update, "add a ledger row for each item that has none"),
        ("check", run_check, "check the ledger against both libraries; exit 1 on a problem"),
    ):
        command = commands.add_parser(name, help=what)
        command.add_argument("--libxse", metavar="COMMIT", help="libxse at this commit (default: its working tree)")
        command.add_argument("--commonlib", metavar="COMMIT", help="FO4-CommonLib at this commit (default: its working tree)")
        command.set_defaults(run=run)
        if name == "report":
            command.add_argument("--out", type=Path, metavar="FILE", help="write the report here and print only its summary")
    args = parser.parse_args()
    try:
        return args.run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
