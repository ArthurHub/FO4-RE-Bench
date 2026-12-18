"""Check FO4-RE-Bench's inputs: the files in inputs/ and the source trees named in inputs/sources.toml.

- inputs/exe/, inputs/addresslib/ and inputs/vr-csv/ are checked against inputs/manifest.toml (name, size, SHA-256).
  For each missing, different or unexpected file it prints what to do, and for a missing one where to get it.
- inputs/sources.toml is made from inputs/sources.example.toml when it does not exist, then each source's path and
  its check file are checked.

Exit 0 when everything required is in place, 1 otherwise. `--hash <file>...` prints a manifest entry for each file
instead, to add a new input to inputs/manifest.toml by hand. Needs Python 3.11+ (tomllib) and nothing else.
"""

import argparse
import hashlib
import shutil
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
INPUTS = ROOT / "inputs"
MANIFEST = INPUTS / "manifest.toml"
SOURCES = INPUTS / "sources.toml"
SOURCES_EXAMPLE = INPUTS / "sources.example.toml"
# the gitignored folders whose every file the manifest lists
INPUT_FOLDERS = ("exe", "addresslib", "vr-csv")


def sha256(path: Path) -> str:
    """
    The file's SHA-256 as lowercase hex, read in 1 MiB blocks.
    """
    digest = hashlib.sha256()
    with path.open("rb") as file:
        while block := file.read(1 << 20):
            digest.update(block)
    return digest.hexdigest()


def indent(text: str, prefix: str = "      ") -> str:
    """
    Every line of the text, stripped and prefixed, for a how-to under its file's line.
    """
    return "\n".join(prefix + line.strip() for line in text.strip().splitlines())


def check_files(manifest: dict) -> int:
    """
    Checks the input folders against the manifest and prints one line per file. Returns the number of problems: a
    file missing, of another size or hash, or in the folders without a manifest entry.
    """
    sources = manifest.get("sources", {})
    listed = {entry["path"]: entry for entry in manifest.get("files", [])}
    problems = 0
    # the sources of the files missing or different, in the manifest's order, to say once where to get them
    to_get = []

    print("inputs/ against inputs/manifest.toml:")
    for rel, entry in listed.items():
        path = INPUTS / rel
        label = f"{rel}" + (f" ({entry['note']})" if "note" in entry else "")
        problem = None
        if not path.is_file():
            problem = f"  MISSING    {label}"
        elif (size := path.stat().st_size) != entry["size"]:
            problem = f"  DIFFERENT  {label}: {size} bytes, the manifest lists {entry['size']}"
        elif (digest := sha256(path)) != entry["sha256"]:
            problem = f"  DIFFERENT  {label}: SHA-256 {digest}, the manifest lists {entry['sha256']}"
        if problem is None:
            print(f"  ok         {rel}")
            continue
        problems += 1
        print(problem)
        if entry.get("source", "") not in to_get:
            to_get.append(entry.get("source", ""))

    for folder in INPUT_FOLDERS:
        base = INPUTS / folder
        if not base.is_dir():
            continue
        for path in sorted(p for p in base.rglob("*") if p.is_file()):
            rel = path.relative_to(INPUTS).as_posix()
            if rel not in listed:
                problems += 1
                print(f"  UNEXPECTED {rel}: not in inputs/manifest.toml")
                print(f"      Remove it, or list it: py -3 tools/setup_inputs.py --hash inputs/{rel}")

    for name in to_get:
        source = sources.get(name, {})
        print(f"\n  Where to get {source.get('what', name or 'a file with no source')}:")
        print(indent(source.get("how", "see inputs/manifest.toml"), "    "))
    return problems


def make_sources() -> None:
    """
    Makes inputs/sources.toml from the example when it does not exist yet, with the example's paths.
    """
    if SOURCES.exists():
        return
    shutil.copyfile(SOURCES_EXAMPLE, SOURCES)
    print("Made inputs/sources.toml from inputs/sources.example.toml: edit its paths where this machine differs.\n")


def source_path(name: str, sources: dict, seen: tuple = ()) -> Path:
    """
    A source's folder: its path, joined to the folder of the source it is `under`, or to the repo root when relative.
    """
    if name in seen:
        raise ValueError(f"[{name}] is under itself: {' -> '.join(seen + (name,))}")
    source = sources[name]
    path = Path(source["path"])
    if path.is_absolute():
        return path
    under = source.get("under")
    if under is None:
        return ROOT / path
    if under not in sources:
        raise ValueError(f"[{name}] is under [{under}], which inputs/sources.toml lacks")
    return source_path(under, sources, seen + (name,)) / path


def check_sources() -> int:
    """
    Checks each source of inputs/sources.toml: its folder and its check file exist. Returns the number of problems; a
    missing optional source is a warning only. A source the example has and sources.toml lacks is a problem too.
    """
    example = tomllib.loads(SOURCES_EXAMPLE.read_text(encoding="utf-8"))
    sources = tomllib.loads(SOURCES.read_text(encoding="utf-8"))
    problems = 0

    print("Source trees in inputs/sources.toml:")
    for name in example:
        if name not in sources:
            problems += 1
            print(f"  MISSING    [{name}]: not in inputs/sources.toml; copy its table from inputs/sources.example.toml")
    for name, source in sources.items():
        optional = source.get("optional", False)
        try:
            folder = source_path(name, sources)
        except (ValueError, KeyError) as error:
            problems += 1
            print(f"  BROKEN     [{name}]: {error}")
            continue
        check = folder / source.get("check", "")
        if folder.is_dir() and check.exists():
            print(f"  ok         [{name}] {folder}")
            continue
        what = "no folder" if not folder.is_dir() else f"no {source.get('check')} in it"
        if optional:
            print(f"  warning    [{name}] {folder}: {what} (optional)")
        else:
            problems += 1
            print(f"  NOT FOUND  [{name}] {folder}: {what}")
        print(f"      {source.get('what', '')}")
        if "fix" in source:
            print(f"      Fix: {source['fix']}")
        elif not optional:
            print("      Fix its path in inputs/sources.toml.")
        if name not in example:
            print("      (not in inputs/sources.example.toml)")
    return problems


def print_entries(files: list) -> int:
    """
    Prints a manifest [[files]] entry for each file, with its path relative to inputs/. Returns 1 when one is not a file
    inside inputs/.
    """
    status = 0
    for name in files:
        path = Path(name).resolve()
        try:
            rel = path.relative_to(INPUTS).as_posix()
        except ValueError:
            print(f"# {name}: not inside inputs/", file=sys.stderr)
            status = 1
            continue
        if not path.is_file():
            print(f"# {name}: not a file", file=sys.stderr)
            status = 1
            continue
        print(f'[[files]]\npath = "{rel}"\nsize = {path.stat().st_size}\nsha256 = "{sha256(path)}"\nsource = ""\n')
    return status


def main() -> int:
    parser = argparse.ArgumentParser(description="Check FO4-RE-Bench's inputs/ folder and source trees.")
    parser.add_argument("--hash", nargs="+", metavar="FILE", help="print a manifest entry for each file and exit")
    args = parser.parse_args()
    if args.hash:
        return print_entries(args.hash)

    for folder in INPUT_FOLDERS:
        (INPUTS / folder).mkdir(parents=True, exist_ok=True)
    make_sources()

    problems = check_files(tomllib.loads(MANIFEST.read_text(encoding="utf-8")))
    print()
    problems += check_sources()
    print()
    if problems:
        print(f"FAILED: {problems} problem(s) above.")
        return 1
    print("PASSED: inputs/ and every required source tree are in place.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
