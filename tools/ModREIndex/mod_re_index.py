"""ModREIndex: every VR address and struct layout the analysed VR mods hard-code, and where each one is from.

    python tools/ModREIndex/mod_re_index.py build                      scan the mods and rewrite index.jsonl
    python tools/ModREIndex/mod_re_index.py report [--out <file>]      the counts per mod and per slice
    python tools/ModREIndex/mod_re_index.py report --slice S3          one slice's entries, what is left first

The mods are read from the Modding-Reference library (inputs/sources.toml), checked against the VR exe and the
Address Library in inputs/. Needs Python 3.11+, git, and nothing else. See README.md.
"""

import argparse
import json
import sys
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.LibxseSync import ledger, trees  # noqa: E402
from tools.ModREIndex import index, report  # noqa: E402


def at(entry: index.Entry) -> str:
    """
    What identifies an entry between two builds: its address, or its type, offset and, without a type, its name.
    """
    return str(entry.get("rva") or f"{entry['type'] or entry['name']}+{entry['offset']}")


def run_build(_: argparse.Namespace) -> int:
    """
    Rebuilds the index and prints what changed since the last build.
    """
    library = trees.source_path("modding_reference") / "F4VR"
    mods = index.read_mods()
    commonlib = trees.read_commonlib()
    entries = index.build(mods, library, index.read_known(commonlib, trees.read_libxse()))
    before = {at(entry): entry for entry in index.load()}
    now = {at(entry): entry for entry in entries}
    index.save(entries)
    commits = {mod.name: {"path": mod.path, "commit": mod.commit(library)} for mod in mods}
    commits["FO4-CommonLib"] = {"path": "", "commit": f"{commonlib.commit[:8]} {commonlib.date}"}
    index.COMMITS.write_text(json.dumps(commits, indent=2) + "\n", encoding="utf-8", newline="\n")
    if before:
        for title, some in (("new", now.keys() - before.keys()), ("gone", before.keys() - now.keys())):
            for name in sorted(some)[:40]:
                entry = now.get(name) or before[name]
                print(f"  {title} {entry['area']:8} {name} {entry.get('name', '')} ({entry['sources'][0]['mod']})")
            print(f"{len(some)} {title}")
    print(f"{len(entries)} entries from {len(mods)} mods")
    return 0


def run_report(args: argparse.Namespace) -> int:
    """
    Prints the counts or one slice's entries, or writes them to --out.
    """
    entries, rows = index.load(), report.Rows(ledger.load())
    if not entries:
        raise trees.SourceError(f"{index.INDEX} does not exist: run build")
    if args.slice and not any(entry["area"] == args.slice for entry in entries):
        raise trees.SourceError(f"no entry is in slice {args.slice}; there are {', '.join(sorted({e['area'] for e in entries}, key=report.slice_order))}")
    text = report.one_slice(entries, args.slice, rows) if args.slice else report.summary(entries, index.read_mods(), rows)
    if args.out:
        args.out.write_text(text, encoding="utf-8", newline="\n")
        print(f"{args.out}")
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
    commands.add_parser("build", help="scan the mods and rewrite the index").set_defaults(run=run_build)
    command = commands.add_parser("report", help="the counts, or one slice's entries")
    command.add_argument("--slice", help="list the entries of this slice, such as S3 or 'Phase 5'")
    command.add_argument("--out", type=Path, metavar="FILE", help="write the report here")
    command.set_defaults(run=run_report)
    args = parser.parse_args()
    try:
        return args.run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
