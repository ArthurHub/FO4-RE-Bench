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
