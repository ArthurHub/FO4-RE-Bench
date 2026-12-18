"""libxse's commits since FO4-CommonLib forked from it, and how much of each fix FO4-CommonLib already has."""

import re
from dataclasses import dataclass
from pathlib import Path

from tools.LibxseSync.trees import Tree, git

# the newest libxse commit that is also in FO4-CommonLib's history
FORK_POINT = "739a2ed87d28f4aac1d50527fae104a5eed91f69"
FIX_WORDS = re.compile(r"fix|correct|wrong|crash|bug", re.I)


@dataclass
class Commit:
    """
    One libxse commit. `score` is the share of its added code lines and IDs already in FO4-CommonLib, None when it
    adds none that can be looked up.
    """

    hash: str
    date: str
    subject: str
    score: float | None


def normalized(line: str) -> str:
    """
    A code line without its comment and spaces, to compare across the libraries' formatting.
    """
    return re.sub(r"\s+", "", line.partition("//")[0])


def fix_commits(repo: Path, commonlib: Tree, since: str = FORK_POINT, until: str = "HEAD") -> list[Commit]:
    """
    The commits in since..until that change code and whose message reads like a fix, newest first, each scored
    against FO4-CommonLib. Merges are left out: their commits are listed themselves.
    """
    ours = {normalized(line) for text in commonlib.files.values() for line in text.splitlines()}
    numbers = {number for text in commonlib.files.values() for number in re.findall(r"\b\d{4,8}\b", text)}
    log = git(repo, "log", "--no-merges", "--format=%x01%H%x02%cs%x02%s%x02%b%x03", "-p", "--unified=0", f"{since}..{until}", "--", "include", "src")
    commits = []
    for entry in log.decode("utf-8", "replace").split("\x01")[1:]:
        head, _, patch = entry.partition("\x03")
        commit, date, subject, body = head.split("\x02")
        if not FIX_WORDS.search(subject + body):
            continue
        added = [line[1:] for line in patch.splitlines() if line.startswith("+") and not line.startswith("+++")]
        lines = [code for code in map(normalized, added) if len(code) > 8]
        ids = {number for line in added for number in re.findall(r"\b\d{6,8}\b", line)}
        looked_up = len(lines) + len(ids)
        present = sum(code in ours for code in lines) + len(ids & numbers)
        commits.append(Commit(commit, date, subject, present / looked_up if looked_up else None))
    return commits


ID_LINE = re.compile(r"REL::ID(?:\s+\w+)?\s*[({]\s*(\d+)\s*[)}]")
TABLE_FILES = re.compile(r"(?:RTTI|VTABLE)")


def id_pairs(repo: Path, until: str = "HEAD") -> dict[tuple[int, int], str]:
    """
    Every change of one ID to another in libxse's history, with the commit: a removed and an added line of one hunk
    that are the same apart from the number in `REL::ID(...)`. libxse moved by hand from OG IDs to NG's and then to
    1.11.x's, so each is a pair somebody checked. The generated tables are left out.
    """
    log = git(repo, "log", "-p", "-U0", "--no-merges", "--format=commit %h", until, "--", "*.h", "*.cpp").decode("utf-8", "replace")
    found: dict[tuple[int, int], str] = {}
    commit, table = "", False
    removed: dict[str, list[int]] = {}
    for line in log.splitlines():
        if line.startswith("commit "):
            commit = line[7:]
        elif line.startswith("+++ ") or line.startswith("--- "):
            table = bool(TABLE_FILES.search(line))
        elif line.startswith("@@"):
            removed = {}
        elif not table and line[:1] in "+-" and len(numbers := ID_LINE.findall(line)) == 1:
            rest = "".join(ID_LINE.sub("ID", line[1:]).split())
            if int(numbers[0]) == 0:
                # a placeholder for an ID nobody had
                continue
            if line[0] == "-":
                removed.setdefault(rest, []).append(int(numbers[0]))
            elif removed.get(rest) and (old := removed[rest].pop(0)) != int(numbers[0]):
                found.setdefault((old, int(numbers[0])), commit)
    return found
