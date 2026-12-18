"""Measures the matcher on pairs it was not given: how many it finds, and how often it says otherwise."""

import random
from collections import Counter
from dataclasses import dataclass, field

from tools.IDMatch.check import RUNTIMES
from tools.IDMatch.exes import load
from tools.IDMatch.match import matched
from tools.LibxseSync import compare, history, trees

# instructions, for the table by size
SIZES = (8, 20, 60)
RUNS = (("og", "ng"), ("ng", "ae"), ("og", "vr"))
NAMES = {**RUNTIMES, "vr": "VR 1.2.72"}


@dataclass
class Outcome:
    """
    One run: the count of each result by size, and the pairs the matcher contradicts, the functions first.
    """

    first: str
    second: str
    counts: dict[str, Counter] = field(default_factory=dict)
    against: list[str] = field(default_factory=list)


def known_pairs(first: str, second: str) -> list[tuple[int, int, str]]:
    """
    Hand-made pairs of IDs with where they are from: libxse's history, and for OG and NG also FO4-CommonLib's.
    """
    low, high = (0, 2_000_000) if first == "og" else (2_000_000, 4_000_000)
    top = 4_000_000 if second == "ng" else 10**9
    found = {}
    for a, b in history.id_pairs(trees.source_path("libxse_commonlibf4")):
        if low < a < high <= b < top:
            found[a, b] = "libxse's history"
    if (first, second) == ("og", "ng"):
        for item in compare.relocations(compare.load(trees.read_commonlib())):
            if item.form != "Offset" and len(item.values) > 1 and low < item.values[0] < high <= item.values[1] < top:
                found[item.values[0], item.values[1]] = "FO4-CommonLib"
    return [(a, b, source) for (a, b), source in sorted(found.items())]


def measure(names: tuple[str, str]) -> Outcome:
    """
    Runs one pair of exes. For VR, whose IDs are the seeds, a fifth of them is held out, with every ID that shares
    an address with one of those.
    """
    first, second = names
    a, b = load(first), load(second)
    held: set[int] = set()
    if second == "vr":
        shared = sorted(a.ids.keys() & b.ids.keys())
        places = {b.ids[number] for number in random.Random(5).sample(shared, len(shared) // 5)}
        held = {number for number in shared if b.ids[number] in places}
        tests = [(number, number, "the VR Address Library") for number in sorted(held)]
    else:
        tests = known_pairs(first, second)
    matcher = matched(a, b, held)
    outcome = Outcome(first, second)
    tests.sort(key=lambda test: b.ids.get(test[1]) not in b.functions)
    seen = set()
    for x, y, source in tests:
        if x not in a.ids or y not in b.ids or (a.ids[x], b.ids[y]) in seen:
            continue
        seen.add((a.ids[x], b.ids[y]))
        function = b.functions.get(b.ids[y])
        size = next((f"under {limit} instructions" for limit in SIZES if function and len(function.code) < limit), f"{SIZES[-1]} and more")
        twin = matcher.twin(b.ids[y])
        result = "open" if twin is None else "found" if twin == a.ids[x] else "otherwise"
        outcome.counts.setdefault(size if function else "data", Counter())[result] += 1
        if result == "otherwise":
            outcome.against.append(f"{x} and {y} ({source}): {y} is {a.by_address.get(twin) or hex(twin)}")
    return outcome


def report(outcomes: list[Outcome]) -> str:
    """
    The measurements as Markdown.
    """
    lines = ["# IDMatch on held out pairs"]
    for outcome in outcomes:
        lines += ["", f"## {NAMES[outcome.first]} and {NAMES[outcome.second]}", "", "| Size | Found | Says otherwise | Open |", "|---|---:|---:|---:|"]
        order = [*(f"under {limit} instructions" for limit in SIZES), f"{SIZES[-1]} and more", "data"]
        for size in (size for size in order if size in outcome.counts):
            count = outcome.counts[size]
            lines.append(f"| {size} | {count['found']} | {count['otherwise']} | {count['open']} |")
        if outcome.against:
            lines += ["", *(f"- {text}" for text in outcome.against[:40])]
            lines += [f"- and {len(outcome.against) - 40} more"] if len(outcome.against) > 40 else []
    return "\n".join(lines) + "\n"
