"""Gates: runs the checks a change has to pass, and says of each whether it passed by its own exit code.

    py -3.13 tools/Gates/gates.py static --since <commit>             every static check of FO4-CommonLib
    py -3.13 tools/Gates/gates.py builds [vr] [flat] [all]            FO4-CommonLib's builds with their tests
    py -3.13 tools/Gates/gates.py tests [tools] [bench-vr] [bench-flat]    the tools' and the bench's test suites
    py -3.13 tools/Gates/gates.py compile [vr] [flat]                 the bench, compiled but not linked or copied
    py -3.13 tools/Gates/gates.py syntax <file.cpp> ...               a few files of the bench, no object written
    py -3.13 tools/Gates/gates.py commits --since <commit>            FO4-CommonLib's headers at each commit

Exits 0 only when every gate ran and passed, 1 when one failed or didn't run, 2 when an input is missing. Each gate's
output is in tools/Gates/cache/. `--dry-run` prints the commands instead. Nothing here copies a file to a game. See
README.md.
"""

import argparse
import sys
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.Gates import plans, runner, syntax  # noqa: E402
from tools.LibxseSync.trees import SourceError  # noqa: E402


def make(args: argparse.Namespace, folder: Path) -> list[list[runner.Gate]]:
    """
    The gates a command line asks for, in groups that run one after another.
    """
    if args.command == "static":
        return plans.static(args.since, folder)
    if args.command == "builds":
        return plans.builds(args.which or list(plans.LIBRARIES), args.release, args.jobs)
    if args.command == "tests":
        return plans.tests(args.which or list(plans.SUITES), args.jobs)
    if args.command == "compile":
        return plans.compiles(args.which or list(plans.BENCHES), args.jobs)
    if args.command == "syntax":
        return syntax.files(args.file, args.game or list(plans.BENCHES), args.commonlib)
    return syntax.commits(args.since, args.configuration or ["vr", "flat"])


def choose(gates: list[list[runner.Gate]], only: list[str], skip: list[str]) -> list[list[runner.Gate]]:
    """
    The gates --only and --skip leave.
    """
    return [[gate for gate in group if (not only or gate.name in only) and gate.name not in skip] for group in gates]


def main() -> int:
    """
    Parses the command line, runs the gates and reports them.
    """
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)

    def add(name: str, what: str, workers: int = 1) -> argparse.ArgumentParser:
        command = commands.add_parser(name, help=what, description=what)
        command.add_argument("--dry-run", action="store_true", help="print the commands and run nothing")
        command.set_defaults(workers=workers, only=[], skip=[])
        return command

    def add_jobs(command: argparse.ArgumentParser) -> None:
        command.add_argument("--jobs", type=int, default=4, metavar="N", help="compilers side by side (default 4)")

    command = add("static", "check the layouts, IDs, addresses, overloads, signatures and the ledger")
    command.add_argument("--since", required=True, metavar="COMMIT", help="FO4-CommonLib's commit before the change")
    command.add_argument("--only", action="append", default=[], choices=plans.STATIC, help="only this gate; may be repeated")
    command.add_argument("--skip", action="append", default=[], choices=plans.STATIC, help="not this gate; may be repeated (the ledger, before its rows are in)")
    command.add_argument("--workers", type=int, default=3, metavar="N", help="gates side by side (default 3; each takes up to 2 GB)")
    command = add("builds", "build FO4-CommonLib for each configuration and run its tests")
    command.add_argument("which", nargs="*", metavar="configuration", help=f"{', '.join(plans.LIBRARIES)} (default: each)")
    command.add_argument("--release", action="store_true", help="the release presets instead of the debug ones")
    add_jobs(command)
    command = add("tests", "run the tools' tests, and the bench's and the framework's for each game")
    command.add_argument("which", nargs="*", metavar="suite", help=f"{', '.join(plans.SUITES)} (default: each)")
    add_jobs(command)
    command = add("compile", "compile the bench for each game without linking it")
    command.add_argument("which", nargs="*", metavar="game", help=f"{', '.join(plans.BENCHES)} (default: both)")
    add_jobs(command)
    command = add("syntax", "compile files with the bench's own options and write no object", workers=2)
    command.add_argument("file", nargs="+", help="a source file, in the bench or anywhere else")
    command.add_argument("--game", action="append", choices=plans.BENCHES, help="only for this game")
    command.add_argument("--commonlib", type=Path, metavar="FOLDER", help="against another copy of FO4-CommonLib's headers")
    command = add("commits", "compile FO4-CommonLib's headers as they were at each commit", workers=2)
    command.add_argument("--since", required=True, metavar="COMMIT", help="the commit before the first to compile")
    command.add_argument("--configuration", action="append", choices=plans.LIBRARIES, help="only this configuration (default: vr and flat); may be repeated")
    args = parser.parse_args()
    known = {"builds": plans.LIBRARIES, "tests": plans.SUITES, "compile": tuple(plans.BENCHES)}.get(args.command, ())
    if wrong := [name for name in getattr(args, "which", []) if name not in known]:
        parser.error(f"no {', '.join(wrong)}: choose from {', '.join(known)}")
    folder = plans.CACHE / args.command
    try:
        gates = choose(make(args, folder), args.only, args.skip)
        wanted = sum(map(len, gates))
        if args.dry_run:
            for gate in (gate for group in gates for gate in group):
                print(gate.name)
                print("\n".join(f"  {step.text()}" for step in gate.steps))
            return 0
        if not wanted:
            raise SourceError("nothing is left to run")
        results = runner.run_all(gates, folder, args.workers)
    except SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    print(runner.report(results, wanted))
    return runner.exit_code(results, wanted)


if __name__ == "__main__":
    sys.exit(main())
