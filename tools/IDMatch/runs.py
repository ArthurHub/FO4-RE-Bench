"""Runs of the matcher: what each target's twin is in another exe, with the evidence, and whether given pairs hold."""

from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass

from tools.IDMatch.exes import load
from tools.IDMatch.match import Matcher, matched

# as many as run at once: a matcher of two exes holds about a gigabyte
WORKERS = 3
# how many of a target's candidates are listed
LISTED = 3

Found = dict[str, object]


@dataclass
class Job:
    """
    One pair of exes to match, with the targets to find and the pairs to judge. `target` is the exe the targets are
    in, `other` the one their twins are looked for in. Targets and pairs are addresses.
    """

    target: str
    other: str
    find: list[int]
    judge: list[tuple[int, int]]


def describe(matcher: Matcher, a: int, b: int) -> Found:
    """
    One candidate with its evidence: how alike the code is, and how many of the pairs around it agree.
    """
    found: Found = {"id": matcher.a.by_address.get(a), "rva": f"0x{a:X}"}
    if a in matcher.a.functions and b in matcher.b.functions:
        found["similarity"] = round(matcher.similarity(a, b), 2)
        found["size"] = [len(matcher.a.functions[a].code), len(matcher.b.functions[b].code)]
        found["support"] = {kind: f"{agreed}/{total}" for kind, (agreed, total) in matcher.support(a, b).items() if total}
    elif a in matcher.a.names:
        found["name"] = matcher.a.names[a]
    return found


def find(matcher: Matcher, b: int) -> Found:
    """
    A target's twin, or what a person has to choose from. The verdict is "match", "manual" or "none".
    """
    twin = matcher.twin(b)
    if twin is not None:
        return {"verdict": "match", **describe(matcher, twin, b)}
    others = [describe(matcher, a, b) for a in matcher.candidates(b)[:LISTED]] if b in matcher.b.functions else []
    return {"verdict": "manual" if others else "none", "candidates": others}


def run(job: Job) -> tuple[dict[int, Found], dict[tuple[int, int], Found]]:
    """
    One job: what was found for each target, and for each pair the verdict with the twin the matcher has instead.
    """
    matcher = matched(load(job.other), load(job.target))
    judged = {}
    for a, b in job.judge:
        verdict = matcher.judge(a, b)
        judged[a, b] = {"verdict": verdict, "is": describe(matcher, a, b)}
        if verdict != "same" and (twin := matcher.twin(b)) is not None:
            judged[a, b]["twin"] = describe(matcher, twin, b)
    return {b: find(matcher, b) for b in job.find}, judged


def run_all(jobs: list[Job]) -> list[tuple[dict[int, Found], dict[tuple[int, int], Found]]]:
    """
    Several jobs at once, each in a process of its own.
    """
    if len(jobs) == 1:
        return [run(jobs[0])]
    with ProcessPoolExecutor(min(WORKERS, len(jobs))) as pool:
        return list(pool.map(run, jobs))
