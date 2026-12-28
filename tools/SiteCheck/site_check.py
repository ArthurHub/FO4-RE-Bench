"""SiteCheck: holds every hook and patch site FO4-CommonLib declares against the bytes of the four exes.

    py -3.13 tools/SiteCheck/site_check.py                        every site on every version
    py -3.13 tools/SiteCheck/site_check.py --runtime vr           on one version; may be repeated
    py -3.13 tools/SiteCheck/site_check.py --list "DoHitMe"       and print each site whose name matches

Exits 0 when every declaration was read and holds on every version it names, 1 when one doesn't or can't be read, 2
when an input is missing. It takes a few seconds and needs nothing but Python. See README.md.
"""

import argparse
import re
import sys
from collections import Counter
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.IDMatch.exes import EXES  # noqa: E402
from tools.LibxseSync import trees  # noqa: E402
from tools.SiteCheck import check, sites  # noqa: E402


def main() -> int:
    """
    Parses the command line, checks the sites and reports them.
    """
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--runtime", action="append", choices=EXES, help="only this version (default: each); may be repeated")
    parser.add_argument("--commonlib", type=Path, metavar="FOLDER", help="another copy of FO4-CommonLib")
    parser.add_argument("--list", metavar="REGEX", help="also print each site whose name matches, with its address")
    args = parser.parse_args()
    runtimes = args.runtime or list(EXES)
    try:
        folder = args.commonlib or trees.source_path("fo4_commonlib")
        tree = trees.read_tree("FO4-CommonLib", folder, ("CommonLibF4/include", "CommonLibF4/src"))
        found = sites.read(tree.files)
        if not found.sites and not found.unread:
            raise trees.SourceError(f"{folder} declares no hook or patch site")
        verdicts = []
        for runtime in runtimes:
            game = check.load(runtime)
            verdicts += [check.judge(site, game) for site in found.sites]
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    kinds = Counter((site.file.rpartition("/")[2], site.kind) for site in found.sites)
    print(f"{tree.label()}: {len(found.sites)} declarations read, {len(found.unread)} not")
    print("\n".join(f"  {file}: {count} {kind} sites" for (file, kind), count in kinds.items()))
    if found.aliases:
        print(f"  {len(found.aliases)} other names for some of them")
    print("\n".join(check.summary(verdicts, runtimes)))
    for item in verdicts:
        if args.list and re.search(args.list, item.site.name):
            print(f"{item.site.name} {check.VERSIONS[item.runtime]} {'-' if item.address is None else f'{item.address:#x}'} {item.state}")
    problems = [f"{file}:{line} can't be read: {why}" for file, line, why in found.unread] + check.failures(verdicts)
    print("\n".join([*problems, f"FAILED: {len(problems)} problems" if problems else "PASSED"]))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
