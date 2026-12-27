"""The f4_decomp clone, read from its git objects at one fixed commit. Nothing of it is ever run."""

import json
import subprocess
import tarfile
from collections.abc import Iterator

from tools.LibxseSync.trees import SourceError, git, source_path

SOURCE = "f4_decomp"
# the index, the tests and what docs/sources.md says of the source are about this commit
COMMIT = "8f4beea96b932e60143ea596521e9a35e0d64dfc"
FOLDERS = ("src", "include", "build/units")
SOURCES = (".cpp", ".c", ".h", ".inl")


def read_file(path: str) -> str:
    """
    One file at the fixed commit.
    """
    return git(source_path(SOURCE), "show", f"{COMMIT}:{path}").decode("utf-8", "replace").replace("\r\n", "\n")


def read_all() -> Iterator[tuple[str, str]]:
    """
    Every source file and unit list at the fixed commit, each with its path, one at a time: together they are 550 MB.
    """
    repo = source_path(SOURCE)
    git(repo, "rev-parse", f"{COMMIT}^{{tree}}")
    command = ["git", "-C", str(repo), "-c", "core.autocrlf=false", "archive", "--format=tar", COMMIT, *FOLDERS]
    with subprocess.Popen(command, stdout=subprocess.PIPE) as running:
        archive = tarfile.open(fileobj=running.stdout, mode="r|")
        for entry in archive:
            if entry.isfile() and entry.name.endswith((*SOURCES, ".json")):
                yield entry.name, tar_text(archive, entry)
    if running.returncode:
        raise SourceError(f"git archive of {repo} failed")


def tar_text(archive: tarfile.TarFile, entry: tarfile.TarInfo) -> str:
    """
    One entry's text.
    """
    return archive.extractfile(entry).read().decode("utf-8", "replace").replace("\r\n", "\n")


def units(text: str) -> list[dict]:
    """
    The units of one file of build/units: each names a source file, its functions and the address of every symbol it
    refers to.
    """
    return json.loads(text)["units"]
