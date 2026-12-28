"""NeighbourCheck: finds the VR addresses FO4-CommonLib states that are a neighbour of the right one.

    py -3.13 tools/NeighbourCheck/neighbour_check.py check                    every stated VR address; exit 1 on a wrong address or site
    py -3.13 tools/NeighbourCheck/neighbour_check.py check DrawWorld.h        only the ones in these headers
    py -3.13 tools/NeighbourCheck/neighbour_check.py pair 304631 0x284F070    one pair: a 1.10.163 ID and a VR address
    py -3.13 tools/NeighbourCheck/neighbour_check.py power                    how many made-up neighbours it finds

Tiny setters and getters and the globals beside each other look alike, so an address that is one too far passes the
address, signature and layout checks. This one compares the code around the address: a caller that 1.10.163 or 1.11.240
and VR both have must refer to it at the same place. It writes only what --out names.
"""

import argparse
import json
import sys
import tomllib
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
# run as a script, only this folder is on the path; the packages are found from the bench's root
sys.path.insert(0, str(HERE.parent.parent))

from tools.Disasm.reader import Code  # noqa: E402
from tools.IDMatch.exes import EXES, Exe, load  # noqa: E402
from tools.LibxseSync import ledger, trees  # noqa: E402
from tools.NeighbourCheck import align, bindings, names  # noqa: E402
from tools.NeighbourCheck.bindings import Binding  # noqa: E402
from tools.NeighbourCheck.judge import NEAR, Judge, whole  # noqa: E402

# the flat exes compared with VR: 1.10.163 is almost the same code, 1.11.240 has what 1.10.163 lacks
FLAT = ("og", "ae")
# a function of up to this many instructions is told from its neighbours by its callers only
TINY = 12
# what reading the code settled, each with its reason and evidence
ACCEPTED = HERE / "accepted.toml"
# proofs of the ledger that didn't see what the function does
WEAK = ("watched", "ran")


def read_accepted(path: Path = ACCEPTED) -> dict[tuple[str, str], dict]:
    """
    The verdicts a person gave, by name and VR address. One without its reason and evidence is an error.
    """
    entries = tomllib.loads(path.read_text(encoding="utf-8")).get("accepted", []) if path.is_file() else []
    for entry in entries:
        if lacking := [name for name in ("name", "vr", "reason", "evidence") if not entry.get(name)]:
            raise trees.SourceError(f"{path.name}: {entry.get('name', '?')} lacks {', '.join(lacking)}")
    return {(entry["name"], entry["vr"].lower()): entry for entry in entries}


def scopes(vr: Exe, found: list[Binding], rows: list[dict]) -> list[set[str]]:
    """
    Why each binding could be a neighbour of the right one: it is a global, tiny, has a near-identical neighbour, or
    the ledger's proof for it has a gap.
    """
    weak = [row for row in rows if (proof := row.get("proof")) and ("gap" in proof or proof["kind"] in WEAK)]
    by_name = {row.get("cl_name", "").removeprefix("RE::") for row in weak} - {""}
    by_address = {int(at, 16) for row in weak if str(at := (row.get("ids") or {}).get("vr")).startswith("0x")}
    like = {}

    def alike(start: int) -> bool:
        at = vr.index(start)
        code = vr.functions[start].code
        return any(vr.functions[other].code == code for other in vr.order[max(0, at - NEAR) : at + NEAR + 1] if other != start)

    listed = []
    for item in found:
        some = set()
        if item.vr not in vr.functions:
            some.add("code" if vr.image.section(item.vr) == ".text" else "global")
        else:
            if len(vr.functions[item.vr].code) <= TINY:
                some.add("tiny")
            if like.setdefault(item.vr, alike(item.vr)):
                some.add("neighbour")
        if item.role == "relocation" and (item.vr in by_address or item.name in by_name):
            some.add("ledger")
        listed.append(some)
    return listed


def pairs_of(flat: Exe, found: list[Binding]) -> list[tuple[int | None, int] | None]:
    """
    Each binding's address in a flat exe and on VR: None without an ID there, a None inside for an ID the exe lacks.
    """
    return [(flat.at(item.ids[flat.name]), item.vr) if flat.name in item.ids else None for item in found]


def judged(name: str, found: list[Binding], stated: list[Binding], power: bool) -> list[dict | None]:
    """
    Compares one flat exe with VR and judges every binding of `found` that has an ID there; no `stated` one counts as
    evidence. With `power`, also the address after each confirmed one, which must not be confirmed.
    """
    flat, vr = whole(load(name)), whole(load("vr"))
    pairs = pairs_of(flat, found)
    judge = Judge(flat, vr, [pair for pair in pairs_of(flat, stated) if pair and pair[0] is not None])
    cache: dict[tuple[int, int], dict] = {}
    results = []
    for item, pair in zip(found, pairs):
        if not pair or pair[0] is None:
            results.append({"verdict": "missing"} if pair else None)
            continue
        if pair not in cache:
            cache[pair] = report(judge, *pair, power)
        entry = dict(cache[pair])
        if item.offset.get(name) and pair[0] in flat.functions and pair[1] in vr.functions:
            entry["site"] = site(judge, *pair, item.offset[name], item.offset["vr"])
        results.append(entry)
    return results


def report(judge: Judge, a: int, b: int, power: bool = False) -> dict:
    """
    One pair's verdict with what it rests on.
    """
    votes = judge.judge(a, b)
    entry = {
        "verdict": votes.verdict(), "flat": f"0x{a:X}", "agree": dict(votes.agree), "other": dict(votes.other),
        "sources": votes.sources, "unsure": votes.unsure, "twins": {f"0x{at:X}": n for at, n in votes.twins.most_common(3)}, "notes": votes.notes[:6],
    }
    if a in judge.flat.functions and b in judge.vr.functions:
        one, two = judge.body(0, a), judge.body(1, b)
        entry["alike"] = round(judge.matcher.similarity(a, b), 2)
        if max(len(one.plain), len(two.plain)) <= 40:
            entry["differs"] = align.differences(one, two, align.align(one, two, judge.anchors, judge.back))
    number = judge.vr.by_address.get(b)
    if number is not None and (there := judge.flat.at(number)) is not None and there != a:
        entry["library"] = f"the VR library has ID {number} there, which is {there:#x} here"
    if power and entry["verdict"] == "confirmed":
        entry["next"] = judge.judge(a, following(judge.vr, judge, b)).verdict()
    return entry


def following(vr: Exe, judge: Judge, address: int) -> int:
    """
    The next function, or the next global that code refers to.
    """
    if address in vr.functions:
        return vr.order[min(vr.index(address) + 1, len(vr.order) - 1)]
    return next((at for at in judge.targets[1] if at > address and at not in vr.functions), address + 8)


def site(judge: Judge, a: int, b: int, here: int, there: int) -> str:
    """
    Whether a hook site is at the same instruction of both builds: "same", or where the flat one's is on VR.
    """
    found, one, two = judge.alignment(a, b), judge.body(0, a), judge.body(1, b)
    index = next((i for i, at in reversed(list(enumerate(one.addresses))) if at <= a + here), None)
    if found is None or index is None or index not in found.pairs:
        return "open"
    at = two.addresses[found.pairs[index]] + (a + here - one.addresses[index]) - b
    if at == there:
        return "same"
    doubt = "" if index in found.sure or index not in one.references else ", not sure"
    return f"{at:#x}, not {there:#x}{doubt}"


def called(code: Code, found: list[Binding]) -> None:
    """
    Marks the targets their own hook site calls: the call is the proof.
    """
    for one, two in zip(found, found[1:]):
        if two.role == "target" and one.role == "site" and one.name == two.name and one.offset:
            there = next(code.between(one.vr + one.offset["vr"], one.vr + one.offset["vr"] + 16), None)
            two.called = there is not None and there.branch == two.vr


def combine(item: Binding, results: list[dict | None], vr: Exe, og: Exe, code: Code) -> dict:
    """
    One binding's verdict from the exes, 1.10.163's first, or by what the exe names there. "site" is a hook site whose
    function is right and whose offset is another instruction's.
    """
    entry = {"where": item.where(), "name": item.name, "role": item.role, "vr": f"0x{item.vr:X}", "ids": item.ids, "marker": item.marker, "type": item.type}
    entry.update({name: found for name, found in zip(FLAT, results) if found})
    said = [found["verdict"] for found in results if found]
    if item.role == "table":
        entry["verdict"], entry["why"] = names.of_table(item.name, vr, item.vr, og, og.at(item.ids["og"]) if "og" in item.ids else None)
        if entry["verdict"] != "open":
            return entry
    if item.role == "setting":
        entry["verdict"], entry["why"] = names.of_setting(item.type, vr, item.vr)
        return entry
    places = [found["site"] for found in results if found and found.get("site", "open") != "open"]
    if places and places[0] != "same" and not places[0].endswith("not sure"):
        entry["verdict"], entry["why"] = "site", f"the instruction is at {places[0]}"
    elif "wrong" in said or "mixed" in said:
        entry["verdict"] = "disputed" if "confirmed" in said else "wrong" if "wrong" in said else "mixed"
    elif "confirmed" in said:
        entry["verdict"] = "confirmed"
    elif item.role == "target" and item.called:
        entry["verdict"] = "confirmed"
        entry["why"] = "the site calls it"
    elif not item.ids:
        entry["verdict"], entry["why"] = names.of_singleton(item.name, item.type, vr, code, item.vr)
    else:
        entry["verdict"] = "open"
    return entry


def read_commonlib(folder: Path | None) -> trees.Tree:
    """
    FO4-CommonLib's sources: the bench's copy, or the ones of a folder.
    """
    return trees.read_tree("FO4-CommonLib", folder, ("CommonLibF4/include", "CommonLibF4/src")) if folder else trees.read_commonlib()


def run_check(args: argparse.Namespace) -> int:
    """
    Judges the bindings, prints the counts and everything that isn't confirmed, and exits 1 on a wrong address.
    """
    tree = read_commonlib(args.commonlib)
    print(tree.label())
    stated = bindings.read(tree)
    found = [item for item in stated if not args.header or item.file.endswith(tuple(args.header))]
    if not found:
        raise trees.SourceError("no stated VR address there")
    with ProcessPoolExecutor(len(FLAT)) as pool:
        runs = list(pool.map(judged, FLAT, [found] * len(FLAT), [stated] * len(FLAT), [args.command == "power"] * len(FLAT)))
    vr, og = whole(load("vr")), load("og")
    code = Code(vr)
    called(code, found)
    entries = [combine(item, list(results), vr, og, code) for item, *results in zip(found, *runs)]
    accepted = read_accepted()
    for entry in entries:
        if entry["verdict"] != "confirmed" and (known := accepted.get((entry["name"], entry["vr"].lower()))):
            entry["verdict"], entry["why"] = "by hand", f"{known['reason']}: {known['evidence']}"
    for entry, some in zip(entries, scopes(vr, found, ledger.load())):
        entry["scope"] = sorted(some)
    if args.out:
        args.out.write_text("".join(json.dumps(entry) + "\n" for entry in entries), encoding="utf-8", newline="\n")
    if args.command == "power":
        print_power(entries)
        return 0
    print_report(entries)
    bad = sum(entry["verdict"] in ("wrong", "site") for entry in entries)
    print(f"FAILED: {bad} wrong" if bad else "PASSED")
    return 1 if bad else 0


def print_report(entries: list[dict]) -> None:
    """
    The counts by scope, then each address the exes don't confirm.
    """
    places = {(entry["vr"], tuple(entry["ids"].items())): entry for entry in entries}
    print(f"{len(entries)} stated VR addresses, {len(places)} different ones")
    for scope in ("global", "tiny", "neighbour", "ledger", "code", ""):
        some = [entry for entry in entries if (scope in entry["scope"] if scope else not entry["scope"])]
        print(f"  {scope or 'none of these'}: {len(some)}: " + ", ".join(f"{n} {verdict}" for verdict, n in Counter(e["verdict"] for e in some).most_common()))
    for entry in sorted(entries, key=lambda e: (e["verdict"], e["where"])):
        sites = [entry[name]["site"] for name in FLAT if entry.get(name, {}).get("site", "same") not in ("same", "open")]
        if entry["verdict"] == "by hand" or entry["verdict"] == "confirmed" and not sites:
            continue
        print(f"{entry['verdict']}: {entry['where']} {entry['name']} {entry['vr']} {','.join(entry['scope'])} {entry.get('why', '')}" + "".join(f" site {s}" for s in sites if entry["verdict"] != "site"))
        for name in FLAT:
            if known := entry.get(name):
                print(f"    {name} {known['verdict']} agree {known.get('agree')} other {known.get('other')} twins {known.get('twins')} {'; '.join(known.get('notes', [])[:2])}")


def print_power(entries: list[dict]) -> None:
    """
    How the address after each confirmed one was judged.
    """
    for name in FLAT:
        for scope in ("global", "tiny", "neighbour"):
            told = Counter(entry[name]["next"] for entry in entries if "next" in entry.get(name, {}) and scope in entry["scope"])
            print(f"{EXES[name]}, {scope}: the next address is " + ", ".join(f"{n} {verdict}" for verdict, n in told.most_common()))


def run_pair(args: argparse.Namespace) -> int:
    """
    Judges one pair and prints everything found; exit 1 unless it is confirmed.
    """
    flat, vr = whole(load(args.flat)), whole(load("vr"))
    a = Code(flat).resolve(args.target)
    b = Code(vr).resolve(args.address)
    stated = [pair for pair in pairs_of(flat, bindings.read(read_commonlib(None))) if pair and pair[0] is not None]
    entry = report(Judge(flat, vr, [*stated, (a, b)]), a, b)
    print(json.dumps(entry, indent=1))
    return 0 if entry["verdict"] == "confirmed" else 1


def main() -> int:
    """
    Parses the command line and runs the command. Exit 2 when an input can't be read.
    """
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    for name, text in (("check", "judge the stated VR addresses"), ("power", "judge the address after each confirmed one")):
        command = commands.add_parser(name, help=text)
        command.add_argument("header", nargs="*", help="only the ones in these headers")
        command.add_argument("--commonlib", type=Path, metavar="FOLDER", help="another copy of FO4-CommonLib")
        command.add_argument("--out", type=Path, metavar="FILE", help="write one JSON line per address here")
        command.set_defaults(run=run_check)
    command = commands.add_parser("pair", help="judge one pair of addresses")
    command.add_argument("--flat", choices=FLAT, default="og", help="the exe of the first address (og)")
    command.add_argument("target", help="an ID of the flat exe, or an address as 0x...")
    command.add_argument("address", help="the VR address as 0x..., or an ID")
    command.set_defaults(run=run_pair)
    args = parser.parse_args()
    try:
        return args.run(args)
    except trees.SourceError as error:
        print(f"error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
