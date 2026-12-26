"""CopyCheck: the runs of words and code that a change shares with sources it must not copy, such as middleware or a mod.

    py -3.13 tools/CopyCheck/copy_check.py <folder> --since <commit>            what FO4-CommonLib added since a commit
    py -3.13 tools/CopyCheck/copy_check.py <folder> --bench-since <commit>      what the bench added
    py -3.13 tools/CopyCheck/copy_check.py <folder> --file <draft>              a whole file

The folder is the source's. The runs are for a person to read: exits 1 when there are any, 0 when there are none, and
2 when an input is missing. See README.md.
"""

import argparse
import re
import sys
from collections import defaultdict
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path

# run as a script, only this folder is on the path; the package is found from the repo's root
sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent))

from tools.LibxseSync.trees import ROOT, SourceError, git, source_path  # noqa: E402

CODE = (".h", ".hpp", ".hxx", ".hh", ".inl", ".inc", ".c", ".cc", ".cpp", ".cxx")
PROSE = (".txt", ".md")
# a line of a block comment can be there without the comment's start
COMMENT = re.compile(r"//[^\n]*|/\*[\s\S]*?\*/|^[ \t]*\*[ \t][^\n]*", re.M)
WORD = re.compile(r"[a-z0-9']+")
TOKEN = re.compile(r"[A-Za-z_]\w*|\d[\w.]*|[^\s\w]")

Parts = dict[str, list[str]]


@dataclass
class Run:
    """
    A run that a file shares with a source: its length in words or code tokens, and what it says.
    """

    kind: str
    length: int
    file: str
    source: str
    text: str


def parts(name: str, text: str) -> Parts:
    """
    A file's words, of its comments only when it is C++, and its code's tokens.
    """
    if not name.lower().endswith(CODE):
        return {"words": WORD.findall(text.lower()), "code": []}
    return {"words": WORD.findall("\n".join(COMMENT.findall(text)).lower()), "code": TOKEN.findall(COMMENT.sub(" ", text))}


def added(repo: Path, since: str, *folders: str) -> dict[str, str]:
    """
    The lines that each file of a repo gained since a commit, with the uncommitted ones and the files git doesn't know.
    """
    found = defaultdict(list)
    name = ""
    for line in git(repo, "diff", "-U0", "--no-ext-diff", "--no-color", f"{since}^{{commit}}", "--", *folders).decode("utf-8", "replace").splitlines():
        if line.startswith("+++ "):
            name = line[6:] if line.startswith("+++ b/") else ""
        elif line.startswith("+") and name:
            found[name].append(line[1:])
    texts = {name: "\n".join(lines) for name, lines in found.items()}
    for name in git(repo, "ls-files", "--others", "--exclude-standard", "-z", "--", *folders).decode("utf-8").split("\0"):
        if name:
            texts[name] = (repo / name).read_text(encoding="utf-8", errors="replace")
    return texts


def sources(folder: Path) -> Iterator[tuple[str, str]]:
    """
    A source's files as text, by path. Text a guide was turned into counts as prose.
    """
    paths = sorted(path for path in folder.rglob("*") if path.suffix.lower() in CODE + PROSE and path.is_file())
    if not paths:
        raise SourceError(f"{folder} has no {', '.join(CODE + PROSE)} file")
    for path in paths:
        yield path.relative_to(folder).as_posix(), path.read_text(encoding="utf-8", errors="replace")


def shared(texts: dict[str, str], against: Iterator[tuple[str, str]], least: dict[str, int]) -> list[Run]:
    """
    The runs of at least so many words or tokens that the texts share with the sources, the longest first. A run ends
    where the one source file it is longest in differs, and the next one starts behind it.
    """
    mine = {name: parts(name, text) for name, text in texts.items()}
    starts = {kind: defaultdict(list) for kind in least}
    for name, found in mine.items():
        for kind, length in least.items():
            for i in range(len(found[kind]) - length + 1):
                starts[kind][tuple(found[kind][i : i + length])].append((name, i))
    longest: dict[tuple[str, str, int], tuple[int, str]] = {}
    for source, text in against:
        for kind, theirs in parts(source, text).items():
            length = least[kind]
            for j in range(len(theirs) - length + 1):
                for name, i in starts[kind].get(tuple(theirs[j : j + length]), ()):
                    ours, end = mine[name][kind], length
                    while i + end < len(ours) and j + end < len(theirs) and ours[i + end] == theirs[j + end]:
                        end += 1
                    if end > longest.get((kind, name, i), (0, ""))[0]:
                        longest[kind, name, i] = end, source
    runs = []
    for name, found in mine.items():
        for kind in least:
            i = 0
            while i < len(found[kind]):
                end, source = longest.get((kind, name, i), (1, ""))
                # members' offsets in comments count up alike everywhere
                if source and any(re.search("[A-Za-z]", part) for part in found[kind][i : i + end]):
                    runs.append(Run(kind, end, name, source, " ".join(found[kind][i : i + end])))
                i += end
    return sorted(runs, key=lambda run: (run.kind, -run.length, run.file))


def main() -> int:
    """
    Parses the command line and prints the runs.
    """
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path, nargs="+", help="a folder of the source that must not be copied: its code, and its guides as .txt or .md")
    parser.add_argument("--since", metavar="COMMIT", help="check what FO4-CommonLib added since this commit")
    parser.add_argument("--bench-since", metavar="COMMIT", help="check what the bench added since this commit")
    parser.add_argument("--file", type=Path, action="append", default=[], help="check a whole file; may be repeated")
    parser.add_argument("--words", type=int, default=6, help="the shortest run of a comment's words (default 6)")
    parser.add_argument("--tokens", type=int, default=14, help="the shortest run of code tokens (default 14)")
    parser.add_argument("--top", type=int, default=60, help="print so many runs of each kind (default 60)")
    args = parser.parse_args()
    if not (args.since or args.bench_since or args.file):
        parser.error("say what to check: --since, --bench-since or --file")
    if min(args.words, args.tokens) < 1:
        parser.error("--words and --tokens have to be at least 1")
    try:
        texts = {}
        if args.since:
            texts |= added(source_path("fo4_commonlib"), args.since, "CommonLibF4/include", "CommonLibF4/src")
        if args.bench_since:
            texts |= added(ROOT, args.bench_since, "src", "tests", "tools", "docs", "*.md")
        texts |= {str(path): path.read_text(encoding="utf-8", errors="replace") for path in args.file}
        if not texts:
            raise SourceError("nothing was added since then")
        runs = shared(texts, (item for folder in args.source for item in sources(folder)), {"words": args.words, "code": args.tokens})
    except (SourceError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    for kind, what in (("words", f"{args.words} words of a comment"), ("code", f"{args.tokens} tokens of code")):
        some = [run for run in runs if run.kind == kind]
        print(f"{len(some)} shared runs of at least {what}")
        for run in some[: args.top]:
            print(f"  {run.length} | {run.file} | {run.source} | {run.text[:300]}")
        if len(some) > args.top:
            print(f"  ... and {len(some) - args.top} shorter ones: --top shows more")
    print(f"{len(texts)} files checked: {'nothing shared' if not runs else 'read each run'}")
    return 1 if runs else 0


if __name__ == "__main__":
    sys.exit(main())
