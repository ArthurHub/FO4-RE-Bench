"""LibraryStats: what FO4-CommonLib binds, on which game, and how far it is proven, as the table of its README,
with the outcomes of the bench's probes.

    py -3.13 tools/LibraryStats/library_stats.py                      the working tree, beside the release v2.0.0
    py -3.13 tools/LibraryStats/library_stats.py --since <commit>     beside another commit
    py -3.13 tools/LibraryStats/library_stats.py --commit <commit>    a commit instead of the working tree

Prints Markdown. Exits 0, or 2 when an input is missing. It takes about 15 seconds. See README.md.
"""

import argparse
import json
import re
import sys
from collections import Counter
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.IDMatch.exes import LIBRARIES  # noqa: E402
from tools.LibraryStats.count import GAMES, MARKS, Counts, count  # noqa: E402
from tools.LibxseSync import trees  # noqa: E402
from tools.LibxseSync.pdb import read_address_library  # noqa: E402
from tools.ModREIndex.engine import read_vr_ids  # noqa: E402

LAST_RELEASE = "v2.0.0"
VERSION = re.compile(r"^\s*VERSION\s+(\d+\.\d+\.\d+)\s*$", re.M)
NAMES = {"vr": "VR 1.2.72", "og": "1.10.163", "ng": "1.10.984", "ae": "1.11.240"}
RESULTS = {"vr": "vr-1.2.72.json", "og": "flat-1.10.163.json", "ng": "flat-1.10.984.json", "ae": "flat-1.11.240.json"}


def read_ids() -> dict[str, dict[int, int]]:
    """
    Each game's Address Library, from inputs/.
    """
    folder = trees.ROOT / "inputs" / "addresslib"
    if missing := [name for name in LIBRARIES.values() if not (folder / name).is_file()]:
        raise trees.SourceError(f"{folder} lacks {', '.join(missing)}: run tools/setup_inputs.py")
    return {game: read_address_library(folder / name) for game, name in LIBRARIES.items()} | {"vr": read_vr_ids()}


def version(tree: trees.Tree, commit: str | None) -> str:
    """
    The library's version, which its CMakeLists states.
    """
    path = "CommonLibF4/CMakeLists.txt"
    folder = trees.source_path("fo4_commonlib")
    text = trees.git(folder, "show", f"{tree.commit}:{path}").decode() if commit else (folder / path).read_text(encoding="utf-8")
    match = VERSION.search(text)
    return match.group(1) if match else tree.commit[:8]


def library_table(now: Counts, before: Counts, names: tuple[str, str]) -> str:
    """
    What the library declares, in this version and the one before. The marks speak of VR alone, and their rows add up to
    all functions.
    """
    rows = [("Engine functions you can call", lambda side: side.functions["total"])]
    rows += [(f"- with an address on {NAMES[game]}", lambda side, game=game: side.functions[game]) for game in GAMES]
    rows += [(f"- marked `{mark}` for VR", lambda side, mark=mark: side.marks[mark]) for mark in MARKS]
    rows += [
        ("- without a mark for VR", lambda side: side.marks[""]),
        ("Engine globals, settings and singletons", lambda side: side.data["total"]),
        ("Game events you can listen to", lambda side: side.events),
        ("Classes and structs", lambda side: side.classes),
        ("- with an assert of their size", lambda side: side.sized),
        ("Hook and patch sites", lambda side: side.sites),
    ]
    head = [f"|  | {names[0]} | {names[1]} |", "| --- | ---: | ---: |"]
    return "\n".join([*head, *(f"| {label} | {value(now):,} | {value(before):,} |" for label, value in rows)])


def probe_lines() -> str:
    """
    The latest outcome of each of the bench's probes on each game, from results/, as a list.
    """
    lines = []
    for game in GAMES:
        probes = json.loads((trees.ROOT / "results" / RESULTS[game]).read_text(encoding="utf-8"))["probes"]
        outcomes = Counter(probe["status"] for probe in probes.values())
        lines.append(f"- {NAMES[game]}: " + ", ".join(f"{outcomes[status]:,} {status}" for status in ("passed", "skipped", "failed")))
    return "\n".join(lines)


def main() -> int:
    """
    Parses the command line, counts both versions and prints the tables.
    """
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--commit", help="count this commit of FO4-CommonLib (default: the working tree)")
    parser.add_argument("--since", default=LAST_RELEASE, help=f"the commit or tag to compare with (default: {LAST_RELEASE})")
    args = parser.parse_args()
    try:
        ids = read_ids()
        now, before = trees.read_commonlib(args.commit), trees.read_commonlib(args.since)
        names = (version(now, args.commit), version(before, args.since))
    except (trees.SourceError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    counts = count(now, ids), count(before, ids)
    print(f"{now.label()}, beside {before.label()}\n", file=sys.stderr)
    for side in counts:
        print(f"not counted, no address of its own: {', '.join(side.unread) or 'none'}", file=sys.stderr)
    print(f"{library_table(*counts, names)}\n\n{probe_lines()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
