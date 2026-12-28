"""RoundClose: the steps that end a round, from the probes' results to the headers' markers and the ledger's rows.

    py -3.13 tools/RoundClose/round_close.py outcomes vr [--slice R28] [--since 2026-12-26T06:45]    what didn't pass
    py -3.13 tools/RoundClose/round_close.py credit rows.json --probes "R28_*"     which probe judges which row
    py -3.13 tools/RoundClose/round_close.py mark rows.json                        `// VR: checked` to `tested`
    py -3.13 tools/RoundClose/round_close.py close rows.json                       the rows into the ledger

`credit`, `mark` and `close` only print what they would do; `--write` does it. Exits 1 when something is wrong, and then
writes nothing. See README.md for the draft of a row.
"""

import argparse
import sys
from collections import Counter
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.LibxseSync import compare, ledger, trees  # noqa: E402
from tools.RoundClose import close, credit, rows  # noqa: E402


def run_outcomes(args: argparse.Namespace) -> int:
    """
    Prints the probes that didn't pass and the counts, and exits 1 when one failed.
    """
    found = {name: item for name, item in rows.read_results(args.since, others=args.results)[args.exe].items() if name.startswith(f"{args.slice}/" if args.slice else "")}
    if not found:
        raise trees.SourceError(f"{rows.FILES[args.exe]}.json has no such outcome")
    for name, item in found.items():
        if item.status != "passed" or args.all:
            print(f"{item.status} {name} {item.at} | {item.message}")
            for key, value in item.notes.items() if args.all or item.status != "skipped" else ():
                print(f"    {key}: {value}"[:300])
    counts = Counter(item.status for item in found.values())
    print(f"{len(found)} probes on {args.exe}: " + ", ".join(f"{count} {status}" for status, count in counts.most_common()))
    return 0 if set(counts) <= {"passed", "skipped"} else 1


def where(by: dict[str, list[str]]) -> str:
    """
    The probes credited on each exe, for a line of `credit`: each flat exe that has some, and VR in any case.
    """
    return "; ".join(f"{exe}: {', '.join(some) or 'none'}" for exe, some in by.items() if some or exe == "vr")


def run_credit(args: argparse.Namespace) -> int:
    """
    Prints the rows no probe judges, and with --write puts the probes of the others into the drafts, by exe.
    """
    drafts, results = rows.read_drafts(args.rows), rows.read_results(args.since, others=args.results)
    folder = trees.ROOT / "src"
    paths = sorted({path for pattern in args.probes for path in folder.rglob(pattern) if path.suffix in (".cpp", ".h")})
    if not paths:
        raise trees.SourceError(f"src/ has no file {', '.join(args.probes)}")
    code = credit.probe_code({path.relative_to(folder).as_posix(): path.read_text(encoding="utf-8").replace("\r\n", "\n") for path in paths})
    print(f"{len(code)} probes in {len(paths)} files")
    lacking = unrated = 0
    for draft in drafts:
        if draft["kind"] in credit.CLASSES and draft["status"] == "ported" and (claimed := credit.claims(draft)):
            draft["by"] = by = credit.credit_class(draft, code, results)
            if not any(by.values()):
                lacking += 1
                print(f"NONE {rows.label(draft)}: nothing shows that {', '.join(sorted(claimed))} met it on any game")
            elif args.all or not all(by[exe] for exe, probes in results.items() if any(name.lower() in claimed and outcome.status == "passed" for name, outcome in probes.items())):
                print(f"{rows.label(draft)}: " + where(by))
        if draft["kind"] not in ledger.BINDINGS or draft["status"] != "ported":
            continue
        found = credit.credit(draft, code, results)
        by = credit.by_exe(draft, found, results)
        if not any(by.values()):
            lacking += 1
            maybe = f"; a method of that name is called in {', '.join(found.maybe[:6])}" if found.maybe else ""
            unseen = any(found.denies.values())
            why = "its probe says it wasn't called" if unseen else "called, but none passed" if found.calls else "nothing calls it"
            print(f"NONE {rows.label(draft)}: {why}{maybe}")
        elif not by["vr"] or args.all:
            print(f"{rows.label(draft)}: " + where(by))
        shown = {name.lower() for name in (*found.calls, *(name for some in found.sees.values() for name in some))}
        if claimed := credit.claims(draft) - shown:
            print(f"claim {rows.label(draft)}: nothing shows that {', '.join(sorted(claimed))} calls it")
        if any(by.values()):
            draft["by"], draft["probes"] = by, sorted({name for some in by.values() for name in some})
            if not draft.get("proof"):
                if by["vr"] and not set(by["vr"]) & set(found.calls):
                    draft["proof"] = {"kind": "watched", "by": by["vr"][0]}
                elif by["vr"]:
                    unrated += 1
                    print(f"proof? {rows.label(draft)}: read {', '.join(by['vr'][:4])} and give it effect, partial, result or ran, which leaves it checked")
        elif any(found.denies.values()):
            # the probe passed without this binding: the draft's claim must not count for the marker
            draft["by"] = by
    print(f"{lacking} rows without a probe, {unrated} without a word for their proof")
    if args.write:
        rows.write_drafts(args.rows, drafts)
        print(f"written: {args.rows}")
    return 1 if lacking else 0


def finish(plan: close.Plan, wrote: bool, asked: bool) -> int:
    """
    Prints a plan and whether it was written. Returns the exit code.
    """
    if plan.done or plan.notes or plan.problems:
        print(plan.text())
    state = "written" if wrote else "NOT written: solve the problems first" if plan.problems else "nothing written: give --write" if not asked else "nothing to write"
    print(f"{len(plan.done)} changes, {len(plan.notes)} notes, {len(plan.problems)} problems; {state}")
    return 1 if plan.problems else 0


def run_mark(args: argparse.Namespace) -> int:
    """
    Turns the markers of the rows that a probe passed on VR for into `tested`.
    """
    drafts = [draft for path in args.rows for draft in rows.read_drafts(path)]
    files, plan = close.mark(drafts, compare.load(trees.read_commonlib()), trees.source_path("fo4_commonlib"), rows.read_results(args.since, others=args.results))
    write = args.write and not plan.problems and bool(files)
    for path, content in files.items() if write else ():
        path.write_bytes(content)
    return finish(plan, write, args.write)


def run_close(args: argparse.Namespace) -> int:
    """
    Puts the drafts' rows with their evidence into the ledger.
    """
    drafts = [draft for path in args.rows for draft in rows.read_drafts(path)]
    repo = trees.source_path("fo4_commonlib")
    commit = trees.git(repo, "rev-parse", "--short=8", "--verify", f"{args.commit}^{{commit}}").decode().strip()
    side, all_rows = compare.load(trees.read_commonlib()), ledger.load()
    plan = close.close(drafts, all_rows, side, rows.read_results(args.since, others=args.results), commit, args.layout_checked)
    if side.tree.dirty:
        plan.notes.append(f"FO4-CommonLib has uncommitted changes: the evidence names commit {commit}, which lacks them")
    write = args.write and not plan.problems and bool(plan.done)
    if write:
        ledger.save(all_rows)
        plan.notes.append("now run tools/LibxseSync/libxse_sync.py update, then check")
    return finish(plan, write, args.write)


def main() -> int:
    """
    Parses the command line and runs the command. Exit 2 when an input can't be read.
    """
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)

    def add(name: str, run: object, what: str) -> argparse.ArgumentParser:
        command = commands.add_parser(name, help=what, description=what)
        command.add_argument("--since", default="", metavar="TIME", help="only outcomes from this UTC time on, such as 2026-12-26T06:45")
        command.add_argument("--results", action="append", metavar="EXE=FILE", help="a results file of another session, such as vr=clean.json: what passed there counts too")
        command.set_defaults(run=run)
        return command

    command = add("outcomes", run_outcomes, "print the probes that didn't pass; exit 1 when one failed")
    command.add_argument("exe", choices=rows.FILES)
    command.add_argument("--slice", help="only the probes of this slice or round")
    command.add_argument("--all", action="store_true", help="also the ones that passed, with their notes")
    command = add("credit", run_credit, "find the probes that judge each ported function, global, type and layout, by game; exit 1 when one has none")
    command.add_argument("rows", type=Path, help="a file of row drafts")
    command.add_argument("--probes", action="append", required=True, metavar="PATTERN", help="the probe files under src/ to read, such as 'R28_*'; may be repeated")
    command.add_argument("--all", action="store_true", help="print every row, not only those without a probe on VR")
    command.add_argument("--write", action="store_true", help="put the probes into the drafts")
    command = add("mark", run_mark, "turn `// VR: checked` into `tested` in FO4-CommonLib for the rows a probe passed for on VR")
    command.add_argument("rows", type=Path, nargs="+", help="files of row drafts")
    command.add_argument("--write", action="store_true", help="change the headers")
    command = add("close", run_close, "put the drafts' rows with their evidence into the ledger")
    command.add_argument("rows", type=Path, nargs="+", help="files of row drafts")
    command.add_argument("--commit", default="HEAD", help="FO4-CommonLib's commit the probes ran with (default HEAD)")
    command.add_argument("--layout-checked", action="store_true", help="`gates.py static` passed at that commit: say so in each ported fix's evidence")
    command.add_argument("--write", action="store_true", help="change the ledger")
    args = parser.parse_args()
    try:
        return args.run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
