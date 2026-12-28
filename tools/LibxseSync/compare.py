"""The comparisons of two scanned libraries."""

import hashlib
import re
from collections import defaultdict
from dataclasses import dataclass, field

from tools.LibxseSync import cpp
from tools.LibxseSync.trees import Tree

ID_ENTRY = re.compile(r"inline\s+constexpr\s+REL::ID\s+(\w+)\s*\{\s*(?:REL::ID\s*[({]\s*)?(\d*)[\s)}]*;[ \t]*(//[^\n]*)?")
TABLE_ENTRY = re.compile(r"inline\s+constexpr\s+(?:std::array<\s*REL::\w+\s*,\s*\d+\s*>|REL::\w+)\s+(\w+)\s*(\{[^;]*\})\s*;")
ID_USE = re.compile(r"(?<![\w:])(?:RE::)?ID::([\w:]+)")
RELOCATION = re.compile(r"REL::(RelocationID|VariantID|ID|Offset)\s*[({]\s*([0-9A-Fa-fxX,\s']+?)\s*[)}]")
MARKER = re.compile(r"VR:\s*(verified|tested|checked|broken)\b")
UNNAMED = re.compile(r"^(?:unk|pad|_pad|_unk)\w*$", re.I)
TABLES = {
    "RTTI": ("IDs_RTTI.h", "RTTI_IDs.h"),
    "VTABLE": ("IDs_VTABLE.h", "VTABLE_IDs.h"),
    "NiRTTI": ("IDs_NiRTTI.h", "NiRTTI_IDs.h"),
}


@dataclass
class IdEntry:
    """
    One entry of libxse's IDs.h. `id` is 0 for a placeholder; `comment` often says what happened to the function.
    """

    name: str
    id: int
    line: int
    comment: str = ""


@dataclass
class Relocation:
    """
    One relocation in FO4-CommonLib: its form, its numbers by runtime, its `// VR:` marker, and its function.
    """

    form: str
    values: list[int]
    marker: str
    file: str
    line: int
    function: cpp.Function | None

    def ids(self) -> set[int]:
        """
        The Address Library IDs among its numbers: not a VariantID's VR offset, and nothing of an Offset.
        """
        if self.form == "Offset":
            return set()
        return {value for i, value in enumerate(self.values) if value and not (self.form == "VariantID" and i == 2)}

    def flat_id(self) -> int:
        """
        The ID it uses on 1.11.x: the fourth value when there is one, else the NG ID, else the only ID.
        """
        if self.form == "ID" or len(self.values) == 1:
            return self.values[0]
        return self.values[3] if len(self.values) > 3 else self.values[1]


@dataclass
class Marked:
    """
    One `// VR:` marker in FO4-CommonLib: the function or variable it stands by, the numbers it is about, and a hash of
    what the header says there (`declared`).
    """

    name: str
    values: set[int]
    marker: str
    file: str
    line: int
    declared: str = ""


@dataclass
class Side:
    """
    One library, scanned, with the lookups the comparisons share.
    """

    tree: Tree
    library: cpp.Library
    types: dict[str, cpp.Type] = field(default_factory=dict)
    by_bare_name: dict[str, list[str]] = field(default_factory=lambda: defaultdict(list))
    methods: dict[str, list[cpp.Function]] = field(default_factory=lambda: defaultdict(list))


def bare(name: str) -> str:
    """
    A qualified name's last part.
    """
    return name.rpartition("::")[2]


def load(tree: Tree) -> Side:
    """
    Scans a library. A type defined more than once (per runtime) keeps its first definition; specializations are out.
    """
    side = Side(tree, cpp.scan_library(tree.files))
    for found in side.library.types:
        if "<" not in found.name and found.name not in side.types:
            side.types[found.name] = found
            side.by_bare_name[bare(found.name)].append(found.name)
    for function in side.library.functions:
        side.methods[function.owner].append(function)
    return side


def read_ids(tree: Tree) -> list[IdEntry]:
    """
    Every entry of libxse's IDs.h with its class: `{ n }`, `{ REL::ID(n) }`, and `{}` as a placeholder.
    """
    entries, scopes, depth = [], [], 0
    for number, line in enumerate(tree.files["include/RE/IDs.h"].splitlines(), 1):
        if match := re.match(r"\s*namespace\s+([\w:]+)", line):
            scopes.append((match.group(1), depth))
        if match := ID_ENTRY.search(line):
            parts = [part for name, _ in scopes for part in name.split("::")]
            name = "::".join([*(part for part in parts if part not in ("RE", "ID")), match.group(1)])
            entries.append(IdEntry(name, int(match.group(2) or 0), number, (match.group(3) or "").lstrip("/ ")))
        code = line.partition("//")[0]
        depth += code.count("{") - code.count("}")
        while "}" in code and scopes and depth <= scopes[-1][1]:
            scopes.pop()
    return entries


def numbers(tree: Tree) -> set[int]:
    """
    Every 4 to 8 digit decimal number in a library's sources. An ID not among them is bound nowhere, not even in a comment.
    """
    return {int(found) for text in tree.files.values() for found in re.findall(r"\b\d{4,8}\b", text)}


def match_types(libxse: Side, commonlib: Side) -> tuple[dict[str, str], dict[str, str], list[str]]:
    """
    libxse's types sorted into: the same qualified name in both, moved (a FO4-CommonLib type of the same bare name
    that no libxse type has the qualified name of, with that type), and missing.
    """
    same, moved, missing = {}, {}, []
    for name in sorted(libxse.types):
        if name in commonlib.types:
            same[name] = name
            continue
        others = [other for other in commonlib.by_bare_name.get(bare(name), []) if other not in libxse.types]
        # an enum and a class of one name are two things
        kind = libxse.types[name].kind.startswith("enum")
        others = [other for other in others if commonlib.types[other].kind.startswith("enum") == kind]
        rivals = [n for n in libxse.by_bare_name[bare(name)] if n not in commonlib.types]
        if len(others) == 1 and len(rivals) == 1:
            moved[name] = others[0]
        else:
            missing.append(name)
    return same, moved, missing


def relocations(side: Side) -> list[Relocation]:
    """
    Every relocation written in FO4-CommonLib's code, with the function it is in. The generated tables are left out.
    """
    by_file = defaultdict(list)
    for function in side.library.functions:
        if function.body:
            by_file[function.file].append((function.body_line, function.body_line + function.body.count("\n"), function))
    found = []
    for path, text in side.tree.files.items():
        if path.endswith(tuple(ours for _, ours in TABLES.values())):
            continue
        for number, line in enumerate(text.splitlines(), 1):
            for match in RELOCATION.finditer(line.partition("//")[0]):
                values = [int(value, 0) for value in re.split(r"[,\s]+", match.group(2).replace("'", "")) if value]
                if not values:
                    continue
                around = [f for low, high, f in by_file[path] if low <= number <= high and match.group(0) in f.body]
                marker = MARKER.search(line)
                found.append(
                    Relocation(match.group(1), values, marker.group(1) if marker else "", path, number, around[-1] if around else None)
                )
    return found


def declared(lines: list[str], first: int, last: int) -> str:
    """
    A hash of what a header says in the lines from `first` to `last`, counted from 1, up to a function's body: the comment
    above, the name, the result and the arguments. Where its lines break and its `// VR:` marker don't count.
    """
    start = first - 1
    while start > 0 and lines[start - 1].strip().startswith(("//", "/*", "*", "template", "requires", "[[")):
        start -= 1
    said = []
    for number in range(start, last):
        line = re.sub(r"//.*?\bVR:.*$", "", lines[number]).strip()
        code = number >= first - 1 and not line.startswith(("//", "*", "/*"))
        said.append(line.partition("{")[0] if code and line.startswith("{") else re.sub(r"^(?:///?|/\*+|\*+/?)|\*+/$", "", line))
        if code and line.startswith("{"):
            break
    return hashlib.sha256(" ".join(" ".join(said).split()).encode()).hexdigest()[:16]


def marked_lines(side: Side) -> list[Marked]:
    """
    Every `// VR:` marker with what it marks: on a line of code, the function or variable the line is in, with the
    numbers in its code; on a comment line, each variable declared below it, up to a blank line or another comment.
    """
    functions, variables, found = defaultdict(list), defaultdict(list), []
    for function in side.library.functions:
        end = max(function.line, function.body_line + (function.body or "").count("\n"))
        functions[function.file].append((function.line, end, function.qualified(), max(function.line, function.body_line)))
    for variable in side.library.variables:
        variables[variable.file].append(variable)

    def code_numbers(lines: list[str]) -> set[int]:
        code = " ".join(line.partition("//")[0] for line in lines).replace("'", "")
        return {int(number, 0) for number in re.findall(r"(?<![\w.])(?:0[xX][0-9A-Fa-f]+|[1-9]\d*)(?![\w.])", code)}

    for path, text in side.tree.files.items():
        if path.endswith(tuple(ours for _, ours in TABLES.values())):
            continue
        lines = text.splitlines()
        for number, line in enumerate(lines, 1):
            if not (marker := MARKER.search(line)):
                continue
            if line.partition("//")[0].strip():
                # the innermost function or variable is the last to start
                around = [(low, name, body) for low, high, name, body in functions[path] if low <= number <= high]
                around += [(variable.line, variable.name, variable.end) for variable in variables[path] if variable.line <= number <= variable.end]
                if around:
                    first, name, last = max(around)
                    found.append(Marked(name, code_numbers([line]), marker.group(1), path, number, declared(lines, first, last)))
                continue
            below = number + 1
            while below <= len(lines) and lines[below - 1].lstrip().startswith("//") and not MARKER.search(lines[below - 1]):
                below += 1
            while variable := next((item for item in variables[path] if item.line == below), None):
                values = code_numbers(lines[variable.line - 1 : variable.end])
                found.append(Marked(variable.name, values, marker.group(1), path, number, declared(lines, variable.line, variable.end)))
                below = variable.end + 1
    return found


def id_users(side: Side, entries: list[IdEntry]) -> dict[str, list[cpp.Function]]:
    """
    The libxse functions that use each IDs.h entry, by the entry's name. A use is looked up from the using
    function's namespace outwards: inside `Scaleform`, `ID::GFx::Value` is `Scaleform::ID::GFx::Value`.
    """
    known = {entry.name for entry in entries}
    users = defaultdict(list)
    for function in side.library.functions:
        for name in dict.fromkeys(ID_USE.findall(function.body or "")):
            scope = function.namespace.split("::") if function.namespace else []
            tried = ["::".join([*scope[:depth], name]) for depth in range(len(scope), -1, -1)]
            if resolved := next((candidate for candidate in tried if candidate in known), None):
                users[resolved].append(function)
    return users


def shape(param: str) -> str:
    """
    A parameter's passing shape, without its name, default and constness: `*`, `&`, `**`, or the value's kind.
    """
    declared = re.sub(r"\[\[[^\]]*\]\]", "", re.split(r"=(?!=)", param)[0])
    declared = re.sub(r"\bstl::not_null<(.*)>", r"\1", declared)
    declared = re.sub(r"<[^<>]*(?:<[^<>]*(?:<[^<>]*>[^<>]*)*>[^<>]*)*>", "", declared)
    marks = "".join(re.findall(r"[*&]|\[", declared)).replace("[", "*")
    return marks or "value"


def signature_differences(libxse: Side, commonlib: Side, entries: list[IdEntry], found: list[Relocation]) -> tuple[int, list[tuple]]:
    """
    The functions both bind to one 1.11.x or NG ID, compared by parameter count and passing shape.
    """
    users = id_users(libxse, entries)
    theirs = {}
    for entry in entries:
        calls = [f for f in users.get(entry.name, []) if f.body and "func_t" in f.body]
        if entry.id and calls:
            theirs.setdefault(entry.id, calls[0])
    compared, differences = set(), []
    for relocation in found:
        ours = relocation.function
        if not ours or "func_t" not in (ours.body or "") or relocation.form == "Offset":
            continue
        for value in {relocation.flat_id(), relocation.values[min(1, len(relocation.values) - 1)]}:
            other = theirs.get(value)
            if not other or value in compared:
                continue
            compared.add(value)
            if ours.name != other.name and not re.search(rf"decltype\(&[\w:]*\b{re.escape(ours.name)}\)", ours.body):
                # the engine function is called by a helper of another name and shape
                continue
            left, right = [shape(p) for p in other.params], [shape(p) for p in ours.params]
            if left != right:
                differences.append((value, other, ours))
    return len(compared), differences


def id_conflicts(entries: list[IdEntry], users: dict[str, list[cpp.Function]], found: list[Relocation], bound: set[int]) -> list[tuple]:
    """
    The functions both libraries declare under one name and bind to IDs that have none in common. An ID FO4-CommonLib
    binds that is another libxse entry's is an overload of the name, not a conflict.
    """
    known = {entry.id for entry in entries if entry.id}
    ours = defaultdict(list)
    for relocation in found:
        if relocation.function:
            ours[relocation.function.qualified()].append(relocation)
    conflicts = []
    for entry in entries:
        if not entry.id or entry.id in bound:
            continue
        names = {entry.name, *(f.qualified() for f in users.get(entry.name, []))}
        hits = [relocation for name in sorted(names) for relocation in ours.get(name, []) if not relocation.ids() & known]
        if hits:
            conflicts.append((entry, hits))
    return conflicts


def swapped_ids(entries: list[IdEntry], users: dict[str, list[cpp.Function]], found: list[Relocation]) -> list[tuple]:
    """
    The IDs FO4-CommonLib binds to another function than libxse does, although it has libxse's function too. One of
    the two is wrong, and looking only for missing IDs doesn't show it.
    """
    by_id, names = defaultdict(list), set()
    for relocation in found:
        if relocation.function:
            names.add(relocation.function.qualified().lower())
            for value in relocation.ids():
                by_id[value].append(relocation)
    swapped = []
    for entry in entries:
        theirs = {name.lower() for name in (entry.name, *(user.qualified() for user in users.get(entry.name, [])))}
        hits = by_id.get(entry.id, [])
        if hits and theirs & names and not theirs & {hit.function.qualified().lower() for hit in hits}:
            swapped.append((entry, hits))
    return swapped


def sizes(side: Side) -> dict[str, set[int]]:
    """
    The sizes asserted for each type's bare name: several when they differ by runtime or the name is used twice.
    """
    found = defaultdict(set)
    for name, size, _, _ in side.library.sizes:
        found[bare(re.sub(r"<.*", "", name))].add(size)
    return found


def size_differences(libxse: Side, commonlib: Side) -> tuple[int, list[tuple[str, list[int], list[int]]]]:
    """
    The types both libraries assert a size for, and those with no size in common.
    """
    left, right = sizes(libxse), sizes(commonlib)
    shared = sorted(set(left) & set(right))
    return len(shared), [(name, sorted(left[name]), sorted(right[name])) for name in shared if not left[name] & right[name]]


def same_value(left: int | str, right: int | str) -> bool:
    """
    Whether two enumerators hold one value: -1 and 0xFFFFFFFF are the same bits.
    """
    if isinstance(left, int) and isinstance(right, int):
        return (left - right) % (1 << 32) == 0
    return left == right


def enum_differences(libxse: Side, commonlib: Side, pairs: dict[str, str]) -> tuple[int, list[dict]]:
    """
    The enums both define, with the names only one has and the shared names whose values differ.
    """
    compared, differences = 0, []
    for name, other in pairs.items():
        left, right = libxse.types[name], commonlib.types[other]
        if not (left.kind.startswith("enum") and right.kind.startswith("enum")):
            continue
        compared += 1
        ours, theirs = right.enumerators, left.enumerators
        added = {key: value for key, value in theirs.items() if key not in ours}
        removed = {key: value for key, value in ours.items() if key not in theirs}
        changed = {key: (value, ours[key]) for key, value in theirs.items() if key in ours and not same_value(value, ours[key])}
        if added or removed or changed:
            differences.append({"name": name, "cl_name": other, "libxse_only": added, "cl_only": removed, "values": changed})
    return compared, differences


def layout_differences(libxse: Side, commonlib: Side, pairs: dict[str, str]) -> tuple[list[tuple], list[tuple], list[tuple]]:
    """
    For the classes both define: members at different offsets, virtuals in different slots, and fields named in
    libxse where FO4-CommonLib has an `unk` or `pad` at the same offset. Offsets and slots are the comments'.
    """
    offsets, slots, unnamed = [], [], []
    for name, other in pairs.items():
        left, right = libxse.types[name], commonlib.types[other]
        if left.kind.startswith("enum") or right.kind.startswith("enum"):
            continue
        theirs = {member.name: member for member in left.members if member.offset is not None}
        ours = {member.name: member for member in right.members if member.offset is not None}
        moved = [(key, theirs[key].offset, ours[key].offset) for key in theirs if key in ours and theirs[key].offset != ours[key].offset]
        if moved:
            offsets.append((name, moved))
        named = {member.offset: member for member in theirs.values() if not UNNAMED.match(member.name)}
        for member in ours.values():
            if UNNAMED.match(member.name) and member.offset in named:
                unnamed.append((name, member.name, member.offset, named[member.offset].name, named[member.offset].type))
        virtual = slot_differences(libxse.methods[name], commonlib.methods[other], name.startswith("hk"))
        if virtual:
            slots.append((name, virtual))
    return offsets, slots, unnamed


def slot_differences(theirs: list[cpp.Function], ours: list[cpp.Function], havok: bool) -> list[tuple[str, list[int], list[int]]]:
    """
    The virtuals both classes declare with no slot in common. A Havok class may count its slots in bytes.
    """

    def slots(functions: list[cpp.Function]) -> dict[str, set[int]]:
        found = defaultdict(set)
        for function in functions:
            if function.slot is not None and not function.name.startswith("~"):
                found[function.name].add(function.slot)
        return found

    left, right = slots(theirs), slots(ours)
    different = []
    for name in left:
        if name not in right or left[name] & right[name]:
            continue
        if havok and ({slot // 8 for slot in left[name]} & right[name] or left[name] & {slot // 8 for slot in right[name]}):
            continue
        different.append((name, sorted(left[name]), sorted(right[name])))
    return different


def tag_differences(libxse: Side, commonlib: Side, pairs: dict[str, str]) -> tuple[int, list[tuple[str, str, str]]]:
    """
    The classes both tag with a `FORM_ID` or an extra-data `TYPE`, and those whose tags differ.
    """
    compared, different = 0, []
    for name, other in pairs.items():
        for tag in ("FORM_ID", "TYPE"):
            left, right = libxse.types[name].constants.get(tag), commonlib.types[other].constants.get(tag)
            if left and right:
                compared += 1
                if bare(left) != bare(right):
                    different.append((name, left, right))
    return compared, different


def helper_differences(libxse: Side, commonlib: Side, pairs: dict[str, str], entries: list[IdEntry]) -> list[cpp.Function]:
    """
    libxse's member functions without an ID whose name the FO4-CommonLib class lacks: one per class and name.
    Virtuals, constructors and operators inherited by name are left to the other comparisons.
    """
    bound = {entry.name for entry in entries}
    missing = {}
    for name, other in pairs.items():
        if libxse.types[name].kind.startswith("enum"):
            continue
        ours = {function.name for function in commonlib.methods[other]}
        members = {member.name for member in commonlib.types[other].members}
        for function in libxse.methods[name]:
            if function.virtual or function.name in ours or function.name in members:
                continue
            if function.name.lstrip("~") == bare(name) or f"{name}::{function.name}" in bound:
                continue
            if function.body and ID_USE.search(function.body):
                continue
            missing.setdefault((name, function.name), function)
    return [missing[key] for key in sorted(missing)]


def free_function_differences(libxse: Side, commonlib: Side, entries: list[IdEntry]) -> list[cpp.Function]:
    """
    libxse's functions at namespace scope, without an ID, whose name FO4-CommonLib has at no namespace scope (a member of
    the same name is another function).
    """
    ours = {function.name for function in commonlib.library.functions if not function.owner}
    missing = {}
    for function in libxse.library.functions:
        if function.owner or function.name in ours or not function.file.startswith("include/"):
            continue
        if function.body and ID_USE.search(function.body):
            continue
        missing.setdefault(function.qualified(), function)
    return [missing[key] for key in sorted(missing)]


def read_table(tree: Tree, file: str) -> dict[str, list[int]]:
    """
    A generated RTTI, vtable or NiRTTI table's entries: name to IDs.
    """
    path = next(path for path in tree.files if path.endswith("/" + file))
    return {name: [int(n) for n in re.findall(r"\b\d+\b", values)] for name, values in TABLE_ENTRY.findall(tree.files[path])}


def table_differences(libxse: Tree, commonlib: Tree) -> dict[str, dict]:
    """
    Per generated table: its size in each library, and libxse's entries FO4-CommonLib has no name for.
    """
    found = {}
    for kind, (theirs, ours) in TABLES.items():
        left, right = read_table(libxse, theirs), read_table(commonlib, ours)
        found[kind] = {"libxse": len(left), "commonlib": len(right), "missing": {n: ids for n, ids in left.items() if n not in right}}
    return found
