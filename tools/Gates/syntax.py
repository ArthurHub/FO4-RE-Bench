"""Compiles source files with the options they are built with, and writes no object: a syntax check in seconds. For the
bench's files with the project's own options, and for FO4-CommonLib's headers as they were at each commit."""

import io
import re
import shutil
import tarfile
from html import unescape
from pathlib import Path

from tools.Gates.plans import BENCHES, CACHE, library
from tools.Gates.runner import Gate, Step
from tools.LibxseSync.trees import ROOT, SourceError, git
from tools.VRLayoutCheck import headers

LIBRARY_INCLUDE = re.compile(r"FO4-CommonLib[\\/]+CommonLibF4[\\/]+include[\\/]*$", re.I)
UMBRELLA = '#include "F4SE/F4SE.h"\n#include "RE/Fallout.h"\n'


def compiler() -> str:
    """
    Visual Studio's C++ compiler.
    """
    found = shutil.which("cl", path=headers.environment().get("Path") or headers.environment().get("PATH"))
    if not found:
        raise SourceError("Visual Studio has no C++ compiler for x64")
    return found


def project_options(project: str, include: Path | None = None) -> list[str]:
    """
    The compiler options of a CMake-made Visual Studio project in Debug: its defines, include folders, language and
    warnings. `include` takes the place of FO4-CommonLib's include folder.
    """
    group = re.search(r"<ItemDefinitionGroup[^>]*Debug\|x64.*?</ItemDefinitionGroup>", project, re.S)
    if not group:
        raise SourceError("the project has no Debug|x64 configuration")

    def value(name: str) -> str:
        found = re.search(rf"<ClCompile>(?:(?!</ClCompile>).)*?<{name}>(.*?)</{name}>", group[0], re.S)
        return re.sub(r"%\(\w+\)", "", unescape(found[1])) if found else ""

    def values(name: str) -> list[str]:
        return [item.strip() for item in value(name).split(";") if item.strip()]

    replaced = 0

    def swap(folder: str) -> str:
        nonlocal replaced
        if include is None or not LIBRARY_INCLUDE.search(folder):
            return folder
        replaced += 1
        return str(include)

    options = []
    for item in re.findall(r'"[^"]*"|\S+', value("AdditionalOptions")):
        options.append(swap(item.strip('"')) if options and options[-1] == "/external:I" else item)
    options += [f"/I{swap(folder)}" for folder in values("AdditionalIncludeDirectories")]
    options += [f"/D{define}" for define in values("PreprocessorDefinitions")]
    if include is not None and not replaced:
        raise SourceError("the project's include folders don't have FO4-CommonLib's")
    return options


def files(names: list[str], which: list[str], include: Path | None) -> list[list[Gate]]:
    """
    A gate for each game that compiles the given files against its precompiled header's text.
    """
    paths = [Path(name).resolve() for name in names]
    if missing := [str(path) for path in paths if not path.is_file()]:
        raise SourceError(f"no file {', '.join(missing)}")
    if include is not None:
        include = include.resolve()
        include = next((folder for folder in (include, include / "include", include / "CommonLibF4/include") if (folder / "RE/Fallout.h").is_file()), None)
        if include is None:
            raise SourceError("--commonlib names no folder with RE/Fallout.h, include/RE/Fallout.h or CommonLibF4/include/RE/Fallout.h")
    found = []
    for name in which:
        preset, folder, project = BENCHES[name]
        file, header = ROOT / folder / f"{project}.vcxproj", ROOT / folder / f"CMakeFiles/{project}.dir/Debug/cmake_pch.hxx"
        if not file.is_file() or not header.is_file():
            raise SourceError(f"{ROOT / folder} isn't configured: run `cmake --preset {preset}`")
        options = project_options(file.read_text(encoding="utf-8-sig"), include)
        fixed = ["/nologo", "/Zs", "/std:c++latest", "/EHsc", "/permissive-", "/bigobj", "/MTd", "/W4", "/external:W0", "/MP4"]
        work = CACHE / "syntax"
        work.mkdir(parents=True, exist_ok=True)
        response = work / f"{name}.rsp"
        lines = [*fixed, *options, f"/FI{header}", *map(str, paths)]
        # on one line: an option and its argument may not be on two
        response.write_text(" ".join('"' + line.replace('"', '\\"') + '"' for line in lines), encoding="utf-8-sig", newline="\n")
        found.append(Gate(f"syntax-{name}", [Step([compiler(), f"@{response}"], work, headers.environment())]))
    return [found]


def commits(since: str, which: list[str]) -> list[list[Gate]]:
    """
    A gate for each commit of FO4-CommonLib after `since`, oldest first, that compiles its headers as they were then.
    The headers are written out by git, so no working tree is touched.
    """
    repo = library()
    some = git(repo, "log", "--reverse", "--format=%h", f"{since}..HEAD").decode().split()
    if not some:
        raise SourceError(f"FO4-CommonLib has no commit after {since}")
    packages = next((ROOT / name / "vcpkg_installed/x64-windows-static/include" for name in ("build", "build-flat") if (ROOT / name / "vcpkg_installed").is_dir()), None)
    if packages is None:
        raise SourceError("the bench isn't configured: run `cmake --preset custom`, which installs the libraries the headers include")
    flags = [flag for flag in headers.FLAGS if not flag.startswith("/d1")]
    found = []
    for commit in some:
        folder = CACHE / "commits" / commit

        def write(commit: str = commit, folder: Path = folder) -> None:
            shutil.rmtree(folder, ignore_errors=True)
            folder.mkdir(parents=True)
            with tarfile.open(fileobj=io.BytesIO(git(repo, "archive", "--format=tar", commit, "CommonLibF4/include"))) as archive:
                archive.extractall(folder, filter="data")
            (folder / "headers.cpp").write_text(UMBRELLA, encoding="utf-8")

        steps = []
        for name in which:
            defines = [f"/D{define}" for define in (*headers.DEFINES, *(f"{define}=1" for define in headers.CONFIGURATIONS[name]))]
            command = [compiler(), *flags, "/ICommonLibF4/include", "/external:I", str(packages), *defines, "headers.cpp"]
            steps.append(Step(command, folder, headers.environment()))
        found.append(Gate(f"commit-{commit}", steps, write))
    return [found]
