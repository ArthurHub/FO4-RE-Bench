"""Reads a library's sources, from its working tree or from one commit of its repo without checking it out."""

import io
import subprocess
import tarfile
import tomllib
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SOURCES = ROOT / "inputs" / "sources.toml"
EXTENSIONS = (".h", ".hpp", ".inl", ".cpp")


class SourceError(Exception):
    """
    A source tree, commit or input file that can't be read. The message says what to fix.
    """


@dataclass
class Tree:
    """
    One library's files as text, keyed by path relative to the library's root, with the commit they are at.
    `dirty` is true for a working tree with uncommitted changes.
    """

    name: str
    commit: str
    date: str
    dirty: bool
    files: dict[str, str]

    def label(self) -> str:
        """
        The tree's name and commit for a report's heading.
        """
        return f"{self.name} {self.commit[:7]}{' + uncommitted changes' if self.dirty else ''} ({self.date})"


def git(repo: Path, *args: str) -> bytes:
    """
    The output of a git command in the repo. Raises SourceError with git's message when it fails.
    """
    done = subprocess.run(["git", "-C", str(repo), *args], capture_output=True)
    if done.returncode != 0:
        raise SourceError(f"git {' '.join(args)} in {repo}: {done.stderr.decode('utf-8', 'replace').strip()}")
    return done.stdout


def source_path(name: str) -> Path:
    """
    The folder of a source named in inputs/sources.toml, resolved through `under`.
    """
    if not SOURCES.is_file():
        raise SourceError(f"{SOURCES} does not exist: run tools/setup_inputs.py")
    sources = tomllib.loads(SOURCES.read_text(encoding="utf-8"))
    if name not in sources:
        raise SourceError(f"[{name}] is not in {SOURCES}: copy it from inputs/sources.example.toml")
    entry = sources[name]
    base = source_path(entry["under"]) if "under" in entry else ROOT
    path = (base / entry["path"]).resolve()
    if not path.exists():
        raise SourceError(f"[{name}] {path} does not exist: run tools/setup_inputs.py")
    return path


def read_tree(name: str, repo: Path, folders: tuple[str, ...], commit: str | None = None) -> Tree:
    """
    The library's source files under the given folders: at `commit` when one is given, else from the working tree.
    """
    resolved = git(repo, "rev-parse", f"{commit or 'HEAD'}^{{commit}}").decode().strip()
    date = git(repo, "show", "-s", "--format=%cs", resolved).decode().strip()
    files = {}
    if commit:
        archive = tarfile.open(fileobj=io.BytesIO(git(repo, "archive", "--format=tar", resolved, *folders)))
        for entry in archive:
            if entry.isfile() and entry.name.endswith(EXTENSIONS):
                files[entry.name] = archive.extractfile(entry).read().decode("utf-8", "replace")
        dirty = False
    else:
        for folder in folders:
            for path in sorted((repo / folder).rglob("*")):
                if path.is_file() and path.suffix in EXTENSIONS:
                    files[path.relative_to(repo).as_posix()] = path.read_text(encoding="utf-8", errors="replace")
        dirty = bool(git(repo, "status", "--porcelain", "--", *folders).strip())
    files = {path: text.replace("\r\n", "\n").removeprefix("\ufeff") for path, text in sorted(files.items())}
    return Tree(name, resolved, date, dirty, files)


def read_libxse(commit: str | None = None) -> Tree:
    """
    libxse/commonlibf4's sources, without its commonlib-shared submodule, which the port leaves out.
    """
    return read_tree("libxse", source_path("libxse_commonlibf4"), ("include", "src"), commit)


def read_commonlib(commit: str | None = None) -> Tree:
    """
    FO4-CommonLib's sources, from the copy being ported into.
    """
    return read_tree("FO4-CommonLib", source_path("fo4_commonlib"), ("CommonLibF4/include", "CommonLibF4/src"), commit)
