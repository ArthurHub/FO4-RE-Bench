"""What FO4-CommonLib declares: every class's layout and vtable, as MSVC lays it out in each build configuration.

MSVC's undocumented /d1reportAllClassLayout prints them. It is the compiler the library is built with, so these are
the offsets a mod really uses.
"""

import functools
import hashlib
import os
import pickle
import re
import shutil
import subprocess
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path

from tools.IDMatch.functions import CACHE
from tools.LibxseSync.trees import ROOT, SourceError, source_path

VERSION = 1
FLAT = ("ENABLE_FALLOUT_F4", "ENABLE_FALLOUT_NG", "ENABLE_FALLOUT_AE")
CONFIGURATIONS = {"vr": ("ENABLE_FALLOUT_VR",), "flat": FLAT, "all": (*FLAT, "ENABLE_FALLOUT_VR")}
VSWHERE = Path(os.environ.get("ProgramFiles(x86)", "C:/Program Files (x86)")) / "Microsoft Visual Studio/Installer/vswhere.exe"
# the library's own flags (its CMakeLists), in a release build so the standard library's types have their real size
FLAGS = ("/nologo", "/Zs", "/std:c++latest", "/EHsc", "/MT", "/utf-8", "/permissive-", "/Zc:preprocessor", "/W0", "/external:W0", "/d1reportAllClassLayout")
DEFINES = ("NDEBUG", "WINVER=0x0601", "_WIN32_WINNT=0x0601", "F4SE_SUPPORT_XBYAK=1", 'COMMONLIB_VERSION="2.0.0"', "_CRT_SECURE_NO_WARNINGS")
DEFINES += ("SPDLOG_COMPILED_LIB", "SPDLOG_FMT_EXTERNAL", "_MBCS")

BLOCK = re.compile(r"^class (.+?)\tsize\((\d+)\):$", re.M)
ROW = re.compile(r"^\s*(\d*)(\.?)\t([| ]+)(.*?)\s*$")
BASE = re.compile(r"\+--- \((virtual )?base class (.+)\)$")
PADDING = re.compile(r"<(?:alignment member|vtordisp[^>]*)> \(size=(\d+)\)")
BITS = re.compile(r"(.*) \(bitstart=(\d+),nbits=(\d+)\)$")
TABLE = re.compile(r"^(.+)::\$vftable@(.*):$")
SLOT = re.compile(r"^\s*(\d+)\t\| (.*?)\s*$")


@dataclass(slots=True)
class Member:
    """
    One member of a class or of one of its bases, at its offset in the whole class. `type` is empty for a plain
    number or pointer, which the compiler doesn't name; `name` is empty for padding the compiler put in. `bits` marks
    a bit field, which shares its offset with others.
    """

    offset: int
    size: int
    name: str
    type: str
    owner: str
    bits: bool = False


@dataclass
class Declared:
    """
    A class as one configuration declares it. `tables` is the virtual functions by slot of each vtable, by the offset
    of the part of the object the vtable is for.
    """

    name: str
    size: int
    members: list[Member] = field(default_factory=list)
    bases: list[tuple[str, int]] = field(default_factory=list)
    tables: dict[int, dict[int, str]] = field(default_factory=dict)

    def at(self, offset: int) -> Member | None:
        """
        The member an offset is in, padding included.
        """
        return next((member for member in self.members if member.offset <= offset < member.offset + max(member.size, 1)), None)


def bare(name: str) -> str:
    """
    A class name without `class`, `struct` and the root namespace.
    """
    return re.sub(r"\b(?:class|struct|enum|union) ", "", name).replace("RE::", "")


def parse(text: str) -> dict[str, Declared]:
    """
    The classes of a layout dump, by name without the root namespace.
    """
    found: dict[str, Declared] = {}
    lines = text.replace("\r", "").split("\n")
    i = 0
    while i < len(lines):
        head = BLOCK.match(lines[i])
        i += 1
        if not head:
            continue
        declared = Declared(bare(head.group(1)), int(head.group(2)))
        owners, starts = [declared.name], []
        while i < len(lines) and not BLOCK.match(lines[i]):
            line = lines[i]
            if table := TABLE.match(line):
                i = read_table(lines, i + 1, declared, table.group(2))
                continue
            i += 1
            row = ROW.match(line)
            if not row:
                continue
            number, bits, _, what = row.groups()
            if base := BASE.search(what):
                owners.append(bare(base.group(2)))
                declared.bases.append((owners[-1], int(number or 0)))
            elif what.endswith("+---"):
                if len(owners) > 1:
                    owners.pop()
            elif padding := PADDING.search(what):
                starts.append((None, int(padding.group(1)), "", "", owners[-1], False))
            elif number:
                name = BITS.sub(r"\1", what)
                kind, _, own = name.rpartition(" ")
                starts.append((int(number), 0, own, kind, owners[-1], bool(bits)))
        place(declared, starts)
        if declared.name.startswith("RE::") or head.group(1).startswith("RE::"):
            found.setdefault(declared.name, declared)
    return found


def place(declared: Declared, rows: list[tuple]) -> None:
    """
    Gives each member its size: up to the next one, as the dump has a row for the padding in between. A row of
    padding has a size and no offset: it ends where the next member starts.
    """
    ends = declared.size
    for offset, size, name, kind, owner, bits in reversed(rows):
        if offset is None:
            ends -= size
            declared.members.append(Member(ends, size, "", "", owner))
            continue
        if ends == offset and declared.members and declared.members[-1].name:
            # bits of one byte, or a union's members of one size
            ends += declared.members[-1].size
        elif ends <= offset:
            # a union's member that another one of it follows: it can reach to what comes after the union
            ends = min((row[0] for row in rows if row[0] is not None and row[0] > offset), default=declared.size)
        declared.members.append(Member(offset, ends - offset, name, kind, owner, bits))
        ends = offset
    declared.members.reverse()


def read_table(lines: list[str], i: int, declared: Declared, which: str) -> int:
    """
    One vtable of a class: the offset of the part it is for, then its slots.
    """
    while i < len(lines) and not (match := re.match(r"^\t\|\s+(-?\d+)$", lines[i])):
        i += 1
    slots = declared.tables.setdefault(-int(match.group(1)) if i < len(lines) else 0, {})
    i += 1
    while i < len(lines) and not BLOCK.match(lines[i]) and not TABLE.match(lines[i]):
        if slot := SLOT.match(lines[i]):
            name = slot.group(2).rpartition("goto ")[2].lstrip("&")
            slots[int(slot.group(1))] = bare(name)
        elif slots and lines[i].strip():
            break
        i += 1
    return i


@functools.cache
def environment(toolset: str = "") -> dict[str, str]:
    """
    The environment of Visual Studio's x64 compiler: the newest one, or a toolset's such as 14.44.
    """
    if not VSWHERE.is_file():
        raise SourceError("Visual Studio is not installed: no vswhere.exe")
    arguments = [str(VSWHERE), "-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"]
    root = subprocess.run(arguments, capture_output=True, text=True).stdout.strip()
    script = Path(root) / "VC/Auxiliary/Build/vcvars64.bat"
    if not root or not script.is_file():
        raise SourceError("Visual Studio has no C++ tools")
    chosen = f" -vcvars_ver={toolset}" if toolset else ""
    shown = subprocess.run(f'"{script}"{chosen} >nul && set', shell=True, capture_output=True, text=True).stdout
    found = dict(line.split("=", 1) for line in shown.splitlines() if "=" in line)
    if toolset and not found.get("VCToolsVersion", "").startswith(toolset):
        raise SourceError(f"Visual Studio has no MSVC {toolset}: add it in its installer")
    return found


def compile_layouts(configuration: str, include: Path, packages: Path, work: Path) -> dict[str, Declared]:
    """
    Compiles the library's two umbrella headers for one configuration and parses the layouts the compiler prints.
    """
    source = work / "layouts.cpp"
    source.write_text('#include "F4SE/F4SE.h"\n#include "RE/Fallout.h"\n', encoding="utf-8")
    compiler = shutil.which("cl", path=environment().get("Path") or environment().get("PATH"))
    defines = [f"/D{name}" for name in (*DEFINES, *(f"{name}=1" for name in CONFIGURATIONS[configuration]))]
    done = subprocess.run([compiler, *FLAGS, f"/I{include}", "/external:I", str(packages), *defines, source.name], cwd=work, env=environment(), capture_output=True)
    text = done.stdout.decode("utf-8", "replace")
    if done.returncode:
        errors = [line for line in text.splitlines() if re.search(r"\berror C\d+", line)]
        raise SourceError(f"FO4-CommonLib's headers don't compile for {configuration}:\n" + "\n".join(errors[:5]))
    return parse(text)


def read_layouts(include: Path | None = None, kept_as: str = "layouts") -> dict[str, dict[str, Declared]]:
    """
    The layouts of every configuration, from the cache while the headers are the same. `include` is the library's
    include folder, the working tree's by default; `kept_as` names its place in the cache.
    """
    include = include or source_path("fo4_commonlib") / "CommonLibF4" / "include"
    packages = next((ROOT / name / "vcpkg_installed/x64-windows-static/include" for name in ("build", "build-flat") if (ROOT / name / "vcpkg_installed").is_dir()), None)
    if packages is None:
        raise SourceError("the bench isn't configured: run `cmake --preset custom`, which installs the libraries the headers include")
    digest = hashlib.blake2b(Path(__file__).read_bytes())
    for path in sorted(include.rglob("*.h")):
        digest.update(path.relative_to(include).as_posix().encode() + path.read_bytes())
    key = (VERSION, digest.hexdigest())
    kept = CACHE / f"{kept_as}.pickle"
    if kept.is_file():
        with kept.open("rb") as file:
            if pickle.load(file) == key:
                return pickle.load(file)
    CACHE.mkdir(exist_ok=True)
    work = [CACHE / f"{kept_as}-{name}" for name in CONFIGURATIONS]
    for folder in work:
        folder.mkdir(exist_ok=True)
    environment()
    with ThreadPoolExecutor(len(work)) as pool:
        found = dict(zip(CONFIGURATIONS, pool.map(lambda name, folder: compile_layouts(name, include, packages, folder), CONFIGURATIONS, work)))
    with kept.open("wb") as file:
        pickle.dump(key, file)
        pickle.dump(found, file, protocol=5)
    return found
