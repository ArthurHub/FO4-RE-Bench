"""The VR addresses FO4-CommonLib states itself, each with the flat IDs of the same thing."""

import re
from dataclasses import dataclass, field

from tools.LibxseSync import compare, trees

VARIANT = re.compile(r"REL::VariantID(\s+\w+)?\s*[({]\s*([0-9A-Fa-fxX,\s']+?)\s*[)}]")
OFFSET = re.compile(r"REL::VariantOffset\s*[({]\s*0\s*,\s*0\s*,\s*([^)}]*)[)}]")
SITE_OFFSET = re.compile(r"REL::VariantOffset\s*[({]\s*(\w+\s*,[0-9A-Fa-fxX,\s']+?)\s*[)}]")
SETTING = re.compile(r"Setting\*\s*(\w+)\(\)\s*\{\s*return detail::At\((0x[0-9A-Fa-f]+)\)")
MARKER = re.compile(r"VR: (verified|tested|checked|broken)")
SITE = re.compile(r"(?:CallSite|PatchSite)\s+(\w+)\s*\{")
VALUE_TYPE = re.compile(r"Relocation<\s*(.+?)\s*>\s*\w+\s*[({]")


@dataclass
class Binding:
    """
    One stated VR address. `ids` are the flat runtimes' IDs, `role` is what states it: relocation, table, site, target
    (the function a hook site calls) or setting. `offset` is a hook site's offset into its function by runtime.
    """

    file: str
    line: int
    name: str
    role: str
    vr: int
    ids: dict[str, int]
    marker: str = ""
    type: str = ""
    offset: dict[str, int] = field(default_factory=dict)
    called: bool = False

    def where(self) -> str:
        """
        The header and line, as a report writes them.
        """
        return f"{self.file.removeprefix('CommonLibF4/').removeprefix('include/')}:{self.line}"


def numbers(text: str) -> list[int]:
    """
    The numbers of a relocation's arguments.
    """
    return [int(value, 0) for value in re.split(r"[,\s]+", text.replace("'", "")) if value]


def by_runtime(values: list[int]) -> dict[str, int]:
    """
    A VariantID's or VariantOffset's flat values: 1.11.x takes 1.10.984's unless there is a fourth.
    """
    ae = values[3] if len(values) > 3 else values[1]
    return {name: value for name, value in zip(("og", "ng", "ae"), (values[0], values[1], ae)) if value}


def read(tree: trees.Tree) -> list[Binding]:
    """
    Every relocation with a VR address of its own, in the order of the headers.
    """
    side = compare.load(tree)
    around: dict[str, list] = {}
    for function in side.library.functions:
        if function.body:
            around.setdefault(function.file, []).append((function.body_line, function.body_line + function.body.count("\n"), function))
    tables = tuple(ours for _, ours in compare.TABLES.values())
    found = []
    for path, text in tree.files.items():
        site = None
        for number, line in enumerate(text.splitlines(), 1):
            code = line.partition("//")[0]
            marker = MARKER.search(line)
            marked = marker[1] if marker else ""
            if start := SITE.search(code):
                site, part = start[1], 0
            for match in VARIANT.finditer(code):
                values = numbers(match[2])
                if len(values) < 3 or not values[2]:
                    if site:
                        part += 1
                    continue
                kind = VALUE_TYPE.search(code)
                if site:
                    role, name = ("target" if part else "site"), site
                    part += 1
                elif path.endswith(tables):
                    named = re.search(r"(\w+)\s*\{", code)
                    role, name = "table", f"{path.rpartition('/')[2].removesuffix('_IDs.h')}::{named[1] if named else '?'}"
                else:
                    role = "relocation"
                    inside = [f for low, high, f in around.get(path, ()) if low <= number <= high]
                    name = inside[-1].qualified() if inside else (match[1] or "").strip() or f"{path.rpartition('/')[2]}:{number}"
                    if not inside and match[1]:
                        name = f"{path.rpartition('/')[2].removesuffix('.h')}::{name}"
                found.append(Binding(path, number, name, role, values[2], by_runtime(values), marked, kind[1] if kind else ""))
            if site and (match := SITE_OFFSET.search(code)):
                values = numbers(match[1])
                if found and found[-1].name == site and found[-1].role == "site":
                    found[-1].offset = {**by_runtime(values), "vr": values[2]}
                code = ""
            if "};" in line:
                site = None
            for match in OFFSET.finditer(code):
                for value in re.findall(r"0x[0-9A-Fa-f]+", match[1]):
                    inside = [f for low, high, f in around.get(path, ()) if low <= number <= high]
                    kind = VALUE_TYPE.search(code)
                    name = inside[-1].qualified() if inside else f"{path.rpartition('/')[2]}:{number}"
                    found.append(Binding(path, number, name, "relocation", int(value, 16), {}, marked, kind[1] if kind else ""))
            for match in SETTING.finditer(code):
                note = re.search(r"//\s*(\w+:\w+)", line)
                found.append(Binding(path, number, match[1], "setting", int(match[2], 16), {}, marked, note[1] if note else ""))
    return found
