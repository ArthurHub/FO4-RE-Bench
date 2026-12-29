"""ProbePlan: the probes a change needs, as the `probes=` of one run.

    py -3.13 tools/ProbePlan/probe_plan.py --since <commit>                          what FO4-CommonLib changed since a commit
    py -3.13 tools/ProbePlan/probe_plan.py --since <commit> --bench-since <commit>   and the bench's own changed probes
    py -3.13 tools/ProbePlan/probe_plan.py --bench-since <commit> --game ae --why    one game, with why each probe is taken

Reads the working trees, uncommitted changes too. Exits 1 when a changed binding is left to you: no probe reaches it, or many name it. See README.md.
"""

import argparse
import sys
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.LibxseSync import compare, ledger, trees  # noqa: E402
from tools.ProbePlan import changes, probes  # noqa: E402

# the plans in the order they are asked, with what their session needs
PLANS = {
    "full": "",
    "travel": "in a session of its own, as the plan `travel`",
    "own": "in a session of its own, as the plan `own`",
    "types": "in a session with the settings of the plan `types`",
}
GAMES = {"vr": "vr", "ae": "flat"}
SHOWN = 40
# from here on the whole plan costs little more than its part
MOST = 250


def run_lines(wanted: set[str], known: dict[str, probes.Probe]) -> list[str]:
    """
    The runs that take the wanted probes on one game: a line for each plan that has some, one for each crashy probe, and one
    for each that no plan has, with the plan's reason.
    """
    sections = {name: probes.read_plan((trees.ROOT / "plans" / f"{name}.txt").read_text(encoding="utf-8")) for name in PLANS}
    crashy = sorted(name for name in wanted if known[name].safety == "Crashy")
    left = wanted - set(crashy)
    # a probe that has to be named in the config for the game's start has nothing to judge in another session
    early = {name for name in left if known[name].opt_in} & probes.narrowed(sections["types"], left, known)[1]
    lines = []
    for name, session in PLANS.items():
        entries, placed = probes.narrowed(sections[name], left if name == "types" else left - early, known)
        if entries:
            lines += [f"  these are {len(placed)}: `run plan={name} safety=mutating` has them all, in a call that is short"] if len(placed) >= MOST else []
            lines += [f"  {session}:"] if session else []
            lines.append(f'  run safety=mutating probes="{", ".join(entries)}"')
        left -= placed
    reasons = {entry: why for some in sections.values() for section in some for entry, why in section.left_out.items()}
    lines += [f"  in no plan: {name} ({reasons.get(name) or 'by name only'})" for name in sorted(left)]
    lines += ["  alone: run slice={0} name={2} safety=crashy".format(*name.partition("/")) for name in crashy]
    return lines


def shorten(some: list[str], every: bool) -> str:
    """
    A list for one line, cut after the first names unless all are asked for.
    """
    return ", ".join(some if every else some[:SHOWN]) + ("" if every or len(some) <= SHOWN else f" and {len(some) - SHOWN} more (--all)")


def run(args: argparse.Namespace) -> int:
    """
    Prints what changed and, for each game, the runs it needs and the changed bindings that no probe reaches.
    """
    sources = trees.read_tree("bench", trees.ROOT, ("src",)).files
    known = {name: probe for name, probe in probes.registered(sources).items() if not probe.set_up}
    joined = changes.joined(sources)
    code = {name: changes.as_text(some) for name, some in changes.reach(joined).items() if name in known}
    changed, own = [], changes.Changed({}, {}, [])
    if args.since:
        before, after = (compare.load(trees.read_commonlib(commit)) for commit in (args.since, None))
        names, elsewhere = changes.changed_names(before, after)
        changed = changes.bindings(names, ledger.load(), code, {name: sources[probe.file] for name, probe in known.items()})
        print(f"FO4-CommonLib since {before.tree.commit[:8]}: {len(changed)} functions, variables and classes changed")
        if elsewhere:
            print(f"  changed outside them, so not looked up: {shorten(elsewhere, args.all)}")
    if args.bench_since:
        before = trees.read_tree("bench", trees.ROOT, ("src",), args.bench_since)
        own = changes.changed_probes(changes.joined(before.files), joined, probes.registered(before.files), known)
        print(f"the bench since {before.commit[:8]}: {len(own.probes)} probes changed")
        for name, some in own.shared.items():
            print(f"  shared, so choose: {name}, run by {len(some)} more probes, such as {', '.join(some[:3])}")
        if own.unseen:
            print(f"  changed, but no probe's code: {shorten(own.unseen, args.all)}")
    undecided = False
    for exe in [args.game] if args.game else GAMES:
        here = {name: probe for name, probe in known.items() if probe.game in ("", GAMES[exe])}
        why = {name: reason for name, reason in sorted(own.probes.items()) if name in here}
        missed, guessed, many = [], [], []
        for binding in changed:
            if not binding.on(exe):
                continue
            some = {name: reason for name, reason in binding.probes.items() if name in here}
            for name, reason in some.items():
                why.setdefault(name, f"{reason}: {binding.name}")
            if named := [name for name in binding.many if name in here]:
                # one of them changed too, and that runs in any case
                many += [f"{binding.name} ({len(named)}, such as {named[0]})"] if not set(named) & set(own.probes) else []
            elif not some:
                missed.append(binding.name)
            elif set(some.values()) == {changes.METHOD}:
                guessed.append(binding.name)
        print(f"\n{exe}: {len(why)} probes")
        for line in run_lines(set(why), here):
            print(line)
        for name, reason in why.items() if args.why else ():
            print(f"    {name}: {reason}")
        if many:
            print(f"  named by many probes and in no evidence, so choose one: {shorten(sorted(many), args.all)}")
        if guessed:
            print(f"  only a method of that name is called, so look whether it is this one: {shorten(sorted(guessed), args.all)}")
        if missed:
            print(f"  no probe reaches {len(missed)}: {shorten(sorted(missed), args.all)}")
        undecided = undecided or bool(missed or many)
    return 1 if undecided else 0


def main() -> int:
    """
    Parses the command line. Exit 2 when an input can't be read.
    """
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--since", metavar="COMMIT", help="FO4-CommonLib's commit before the change")
    parser.add_argument("--bench-since", metavar="COMMIT", help="the bench's commit before the change of its probes")
    parser.add_argument("--game", choices=GAMES, help="only this game")
    parser.add_argument("--why", action="store_true", help="print why each probe is taken")
    parser.add_argument("--all", action="store_true", help="print the lists in full")
    args = parser.parse_args()
    if not args.since and not args.bench_since:
        parser.error("give --since, --bench-since or both")
    try:
        return run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
