"""LibxseSync: what libxse/commonlibf4 has that FO4-CommonLib lacks or declares differently.

    python tools/LibxseSync/libxse_sync.py report [--libxse <commit>] [--commonlib <commit>] [--out <file>]

Both libraries are read from the paths in inputs/sources.toml: the working tree, or a commit read from the repo
without checking it out. Needs Python 3.11+, git, and nothing else. See README.md.
"""

import argparse
import sys
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.LibxseSync import compare, history, report, trees  # noqa: E402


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


def main() -> int:
    """
    Parses the command line and runs the command. Exit 2 when a source can't be read.
    """
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    command = commands.add_parser("report", help="compare the two libraries and report every difference")
    command.add_argument("--libxse", metavar="COMMIT", help="libxse at this commit (default: its working tree)")
    command.add_argument("--commonlib", metavar="COMMIT", help="FO4-CommonLib at this commit (default: its working tree)")
    command.add_argument("--out", type=Path, metavar="FILE", help="write the report here and print only its summary")
    command.set_defaults(run=run_report)
    args = parser.parse_args()
    try:
        return args.run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
