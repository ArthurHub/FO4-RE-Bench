"""Finds the struct layouts a mod measured: offset constants, offset and size asserts, commented structs, doc tables.

Only what names a game type or is declared as an offset counts. An offset written straight into a pointer expression
(`player + 0x12A1`) names neither, so it is left out.
"""

import re
from collections.abc import Iterator
from dataclasses import dataclass

from tools.LibxseSync import cpp
from tools.ModREIndex.engine import Types

# a constant under this is an offset into a struct, not an address
MAX_OFFSET = 0x10000

CONSTANT = re.compile(
    r"\b(?:const|constexpr)\s+(?:std::)?(u?intptr_t|ptrdiff_t|size_t|u?int\d*(?:_t)?|auto)\s+((?:\w+\s*=\s*(?:0x[0-9A-Fa-f]+|\d+)\s*,\s*)*\w+\s*=\s*(?:0x[0-9A-Fa-f]+|\d+))\s*;"
)
ASSIGNED = re.compile(r"(\w+)\s*=\s*(0x[0-9A-Fa-f]+)")
OFFSET_ASSERT = re.compile(r"offsetof\(\s*([\w:]+)\s*,\s*([\w.]+)\s*\)\s*==\s*(0x[0-9A-Fa-f]+|\d+)")
SIZE_ASSERT = re.compile(r"sizeof\(\s*([\w:]+)\s*\)\s*==\s*(0x[0-9A-Fa-f]+|\d+)")
ROW = re.compile(r"^\|\s*`?\+?\s*(0x[0-9A-Fa-f]{1,4})`?\s*\|(.*)\|\s*$")
HEADING = re.compile(r"^#{2,6}\s+(.*)$")
# the first word of a constant that says it is no field: an address, an index, a render target
NOT_A_FIELD = re.compile(r"^(?:Func|Data|Vtable|VtableEntry|Return|Fault|HookSite|Callsite|CallSite|PatchSite|Global|Tls|TlsSlot|RT|Addr|Max|Min|Default|Version|Mask|Flag|Flags|Num|Count)$")


@dataclass
class Field:
    """
    One measured field: the type as the mod calls it, the offset, and the field's name. A size has the field `sizeof`.
    """

    type: str
    offset: int
    name: str
    form: str
    file: str
    line: int


def split_constant(name: str) -> tuple[str, str]:
    """
    An offset constant's type and field: `kHknpWorld_BodyArrayPtr` is HknpWorld and BodyArrayPtr, `kAabbOffset` has
    no type.
    """
    bare = re.sub(r"^(?:k_?(?=[A-Z])|OFFSET_|offset_)", "", name)
    owner, _, field = bare.partition("_")
    if field and not field.isdigit():
        return owner, field
    return "", bare


def scan_source(types: Types, path: str, text: str) -> Iterator[Field]:
    """
    The measured fields in a source file. A type must be one the game has; a constant may name none, when it is
    called an offset.
    """
    code = cpp.TOKENS.sub(lambda m: cpp.blank(m.group(0)), text)

    def line(at: int) -> int:
        return code.count("\n", 0, at) + 1

    for match in CONSTANT.finditer(code):
        for found in ASSIGNED.finditer(match.group(2)):
            name, offset = found.group(1), int(found.group(2), 16)
            owner, field = split_constant(name)
            known = types.find(owner, guess=True) if owner else ""
            if offset >= MAX_OFFSET or NOT_A_FIELD.match(owner) or not known and not re.search(r"Offset|_OFFSET", name):
                continue
            yield Field(known or owner, offset, field, "code", path, line(match.start(2) + found.start()))
    for match in OFFSET_ASSERT.finditer(code):
        if known := types.find(match.group(1)):
            yield Field(known, int(match.group(3), 0), match.group(2), "code", path, line(match.start()))
    for match in SIZE_ASSERT.finditer(code):
        if known := types.find(match.group(1)):
            yield Field(known, int(match.group(2), 0), "sizeof", "code", path, line(match.start()))
    library = cpp.Library()
    cpp.Scanner(library, path, text).scan()
    for found in library.types:
        offsets = [member.offset for member in found.members if member.offset is not None]
        # a lone or unordered number behind a member is a remark, not its offset
        if len(offsets) > 1 and offsets == sorted(offsets) and (known := types.find(found.name)):
            for member in found.members:
                if member.offset is not None:
                    yield Field(known, member.offset, member.name, "code", path, member.line)


def scan_doc(types: Types, path: str, text: str) -> Iterator[Field]:
    """
    The rows of an analysis doc's layout tables, `| +0x58 | … |`, under a heading that names a game type.
    """
    owner, header = "", ""
    for number, line in enumerate(text.splitlines(), 1):
        if not line.startswith("|"):
            header = ""
        elif not header:
            header = line.strip("| ").split("|")[0]
        if match := HEADING.match(line):
            named = re.findall(r"[A-Za-z_][\w:]*", match.group(1))
            owner = next((known for name in named if re.search(r"[a-z][A-Z]|::", name) and (known := types.find(name))), "")
        elif owner and re.search(r"[Oo]ffset|\+", header) and (match := ROW.match(line)):
            name = re.search(r"`([A-Za-z_][\w:.\[\]]*)`", match.group(2))
            first = match.group(2).split("|")[0].strip(" `*")
            yield Field(owner, int(match.group(1), 16), name.group(1) if name else first[:60], "doc", path, number)
