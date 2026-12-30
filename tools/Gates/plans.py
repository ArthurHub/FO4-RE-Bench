"""The gates themselves: the static checks, FO4-CommonLib's builds, the test suites, and compiling without a build."""

import os
import re
import shutil
import sys
from pathlib import Path

from tools.IDMatch.exes import EXES
from tools.LibxseSync.trees import ROOT, SourceError, git, source_path
from tools.ModREIndex.engine import VR_CSVS
from tools.VRLayoutCheck import headers
from tools.Gates.runner import Gate, Step

HERE = Path(__file__).resolve().parent
CACHE = HERE / "cache"
LIBRARIES = ("vr", "flat", "all", "vr-github", "flat-github")
# the compiler of FO4-CommonLib's build on GitHub, which warns where the newest one doesn't
GITHUB_TOOLSET = "14.44"
# each bench build: its configure preset, its folder and its project
BENCHES = {"vr": ("custom", "build", "REBenchFO4VR"), "flat": ("custom-flat", "build-flat", "REBenchFO4")}
STATIC = ("layout", "ids", "overloads", "addresses", "sites", "neighbours", "returns", *(f"signature-{name}" for name in EXES), "ledger")
SUITES = ("tools", "bench-vr", "bench-flat")


def python(*arguments: str | Path, expect: str = "") -> Step:
    """
    A step that runs a Python tool from the repo's root with this interpreter.
    """
    environment = {**os.environ, "PYTHONIOENCODING": "utf-8"}
    return Step([sys.executable, *map(str, arguments)], ROOT, environment, expect)


def library() -> Path:
    """
    FO4-CommonLib's folder.
    """
    return source_path("fo4_commonlib")


def newest_vr_library() -> Path:
    """
    The VR Address Library of the newest release in inputs/.
    """
    found = sorted(VR_CSVS.glob("*/version-1-2-72-0.csv"), key=lambda path: [int(number) for number in re.findall(r"\d+", path.parent.name)])
    if not found:
        raise SourceError(f"{VR_CSVS} has no release: run tools/setup_inputs.py")
    return found[-1]


def static(since: str, folder: Path) -> list[list[Gate]]:
    """
    Every static check. The layout check goes first and alone: it compiles the headers into the cache the others read.
    The checks that can, judge only what changed since the commit; the others judge the whole library.
    """
    commit = git(library(), "rev-parse", "--verify", "--quiet", f"{since}^{{commit}}").decode().strip()
    layout, ids = "tools/VRLayoutCheck/layout_check.py", "tools/IDMatch/id_match.py"
    address = [library() / "VRAddressCheck/vr_address_check.py", "--exe", ROOT / "inputs/exe" / EXES["vr"], "--csv", newest_vr_library()]
    address += ["--db", source_path("address_library_db") / "fo4_database.csv", "--out", folder / "addresses.md"]
    checks = [
        Gate("ids", [python(ids, "check", "--since", commit, "--out", folder / "ids.md", expect="PASSED")]),
        Gate("overloads", [python(layout, "overloads", "--out", folder / "overloads.md", expect="PASSED")]),
        Gate("addresses", [python(*address)]),
        Gate("sites", [python("tools/SiteCheck/site_check.py", expect="PASSED")]),
        Gate("neighbours", [python("tools/NeighbourCheck/neighbour_check.py", "check", "--out", folder / "neighbours.jsonl", expect="PASSED")]),
        Gate("returns", [python("tools/ReturnCheck/return_check.py", "check", expect="PASSED")]),
        *(Gate(f"signature-{name}", [python(layout, "signature", "--runtime", name, "--out", folder / f"signature-{name}.md", expect="PASSED")]) for name in EXES),
        Gate("ledger", [python("tools/LibxseSync/libxse_sync.py", "check", expect="PASSED")]),
    ]
    return [[Gate("layout", [python(layout, "check", "--since", commit, "--out", folder / "layout.md", expect="PASSED")])], checks]


def library_environment(jobs: int, toolset: str = "") -> dict[str, str]:
    """
    The environment FO4-CommonLib's presets need: Visual Studio's compiler, and vcpkg by the name they read it by.
    Visual Studio sets VCPKG_ROOT to its own vcpkg, which has none of the packages.
    """
    vcpkg = os.environ.get("VCPKG_INSTALLATION_ROOT") or os.environ.get("VCPKG_ROOT")
    if not vcpkg:
        raise SourceError("set VCPKG_INSTALLATION_ROOT (or VCPKG_ROOT) to vcpkg's folder")
    environment = {name: value for name, value in headers.environment(toolset).items() if name.upper() != "VCPKG_ROOT"}
    return {**environment, "VCPKG_INSTALLATION_ROOT": vcpkg, "CMAKE_BUILD_PARALLEL_LEVEL": str(jobs)}


def builds(which: list[str], release: bool, jobs: int) -> list[list[Gate]]:
    """
    FO4-CommonLib's builds with their tests, one after another: side by side they break each other's library file. That
    file is deleted first, because an interrupted build leaves one the linker can't read (LNK1235). A `-github` one is
    compiled with the compiler of the library's build on GitHub, into a folder of its own and without the tests: they
    link vcpkg's Catch2, which the newest compiler here has built and the older one can't link.
    """
    environment, kind, root = library_environment(jobs), "release" if release else "debug", library()
    found = []
    for name in which:
        if name.endswith("-github"):
            preset, older = f"{kind}-msvc-vcpkg-{name.removesuffix('-github')}", library_environment(jobs, GITHUB_TOOLSET)
            folder = str(root / "build" / f"{kind}-msvc-vcpkg-{name}")
            steps = [
                Step(["cmake", "--preset", f"build-{preset}", "-B", folder, "-DBUILD_TESTS=OFF"], root, older),
                Step(["cmake", "--build", folder, "--", "-k", "0"], root, older),
            ]
            found.append([Gate(f"commonlib-{name}", steps)])
            continue
        folder = root / "build" / f"{kind}-msvc-vcpkg-{name}"

        def clean(folder: Path = folder) -> None:
            for file in folder.rglob("CommonLibF4.lib"):
                file.unlink()

        steps = [
            Step(["cmake", "--preset", f"build-{kind}-msvc-vcpkg-{name}"], root, environment),
            Step(["cmake", "--build", "--preset", f"{kind}-msvc-vcpkg-{name}"], root, environment),
            Step(["ctest", "--test-dir", str(folder), "--output-on-failure", "--no-tests=error"], root, environment, expect=r"100% tests passed"),
        ]
        found.append([Gate(f"commonlib-{name}", steps, clean)])
    return found


def tests(which: list[str], jobs: int) -> list[list[Gate]]:
    """
    The test suites: the Python tools', and the bench's with the framework's for each game. Only the test programs are
    built, so nothing is copied to a game. The framework's tests are off in the presets: they are switched on for the
    run and off again after it, whatever happened.
    """
    found = []
    environment = {**os.environ, "CMAKE_BUILD_PARALLEL_LEVEL": str(jobs)}
    for name in which:
        if name == "tools":
            found.append([Gate(name, [python("-m", "unittest", "discover", "-s", "tools", "-t", ".", expect=r"(?m)^Ran [1-9]\d* tests?")])])
            continue
        preset, folder, project = BENCHES[name.removeprefix("bench-")]
        targets = ["FO4CommonFramework_tests", "FO4CommonFramework_linked_tests", f"{project}_tests", f"{project}_linked_tests"]
        steps = [
            Step(["cmake", "--preset", preset, "-DF4CF_BUILD_TESTS=ON"], ROOT, environment),
            Step(["cmake", "--build", folder, "--config", "Debug", "--target", *targets], ROOT, environment),
            Step(["ctest", "--test-dir", folder, "-C", "Debug", "--output-on-failure", "--no-tests=error"], ROOT, environment, expect=r"100% tests passed"),
            Step(["cmake", "--preset", preset, "-DF4CF_BUILD_TESTS=OFF"], ROOT, environment, always=True),
        ]
        found.append([Gate(name, steps)])
    return found


def compiles(which: list[str], jobs: int) -> list[list[Gate]]:
    """
    Compiles the bench for each game without linking, so nothing is copied to a game that may be running.
    """
    environment = {**headers.environment(), "VCPKG_ROOT": os.environ.get("VCPKG_ROOT", "")}
    path = next((value for key, value in environment.items() if key.upper() == "PATH"), None)
    msbuild = shutil.which("MSBuild", path=path) or "MSBuild"  # Windows looks a program up in this process's PATH, not the environment's
    found = []
    for name in which:
        preset, folder, project = BENCHES[name]
        build = [msbuild, f"{folder}\\{project}.vcxproj", "-t:ClCompile", "-p:Configuration=Debug", f"-m:{jobs}", "-v:m", "-nologo"]
        found.append([Gate(f"compile-{name}", [Step(["cmake", "--preset", preset], ROOT, environment), Step(build, ROOT, environment)])])
    return found
