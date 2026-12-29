"""The types of FO4-CommonLib's members against those the source tree's copies of a class give them."""

import re
from collections import Counter, defaultdict
from dataclasses import dataclass

from tools.DecompIndex import against, index, layouts, names
from tools.DecompIndex.lookup import merged
from tools.DecompIndex.signatures import Judge, key, their_shape
from tools.LibxseSync import compare, trees
from tools.ReturnCheck.declared import Shape, Types

# types that only say how many bytes there are
OPAQUE = re.compile(r"^(?:undefined\d*|BYTE|(?:unsigned )?char|u?int8_t|std::byte|void|code)\b", re.I)
NUMBERS = {"u8": 1, "u16": 2, "u32": 4, "s32": 4, "u64": 8, "ubyte": 1, "word": 2, "sint": 4, "upint": 8, "spint": 8}
FLOATS = ("hkreal", "hkfloat32", "nireal")
# a note that says the class's name alone is from debug symbols, not its members
NAME_ONLY = re.compile(r"class name|bound name|name", re.I)
# templates that hold one pointer, or one plain value: a copy often writes what is inside
POINTERS = re.compile(r"^(?:nipointer|bstsmartpointer|bstautopointer|hkrefptr|hkrefvariant|bstsmartpointerhandle|gptr|ptr)$")
VALUES = re.compile(r"^(?:enumset|tenumset|bstatomicvalue|bstflags|hkflags|hkenum|hkhandle|stl::enumeration|enumeration|bsuntypedpointerhandle|bspointerhandle|atomic_ref|atomic)$")
RULES = {
    "kind": "another kind",
    "class": "a pointer to, or an object of, another class that FO4-CommonLib has too",
    "other": "a class where FO4-CommonLib has a number or `void*`, or one it doesn't have",
}


@dataclass
class TypeRow:
    """
    One member whose type differs, with how many copies say so, how many of those are marked as from debug symbols, and
    how many have FO4-CommonLib's kind.
    """

    name: str
    member: str
    offset: int
    ours: str
    theirs: str
    rule: str
    count: int
    marked: int
    agree: int


def is_marked(note: str) -> bool:
    """
    Whether a copy's note says that its members are from debug symbols.
    """
    return names.origin_kind(note) in names.FROM_SYMBOLS and not NAME_ONLY.search(note.replace("(members)", "").replace("and members", "").partition("PDB")[2])


def member_shape(text: str) -> Shape:
    """
    What a member's type in the source tree is; `unknown` for one that only fills its bytes.
    """
    text = re.sub(r"\bstd::", "", text.strip())
    if "[" in text:
        text = text.partition("[")[0].strip()
        if OPAQUE.match(text):
            return Shape("unknown")
    text, _, bits = text.partition(":") if re.search(r"(?<!:):\d+$", text) else (text, "", "")
    if bits or OPAQUE.match(text) and not text.endswith("*"):
        return Shape("unknown")
    if text.endswith(("*", "&")):
        inner = re.sub(r"\bconst\b|\b(?:class|struct|enum) ", "", text[:-1]).strip()
        return Shape("pointer", 8, "" if inner.endswith("*") or OPAQUE.match(inner) or inner == "code" else inner)
    if text.lower() in FLOATS:
        return Shape("float", 4)
    if width := NUMBERS.get(text.lower()):
        return Shape("number", width)
    shape = their_shape(re.sub(r"^U?Int(\d+)$", lambda match: f"uint{match[1]}_t", text))
    if shape.kind == "class" and (match := re.match(r"u?int(\d+)_t$", shape.target)):
        return Shape("number", int(match[1]) // 8)
    return shape


def differs(judge: Judge, ours: Shape, our_text: str, theirs: Shape, scope: str) -> str:
    """
    The rule two members' types break, empty for none.
    """
    if "unknown" in (ours.kind, theirs.kind):
        return ""
    # a smart pointer, or a wrapped number, is what it holds
    wrapped = key(re.sub(r"^(?:REX::|stl::)", "", our_text))
    other = key(theirs.target)
    if ours.kind == "class" and POINTERS.match(wrapped):
        ours = Shape("pointer", 8, inner(our_text))
    if theirs.kind == "class" and POINTERS.match(other):
        theirs = Shape("pointer", 8, inner(theirs.target))
    if ours.kind == "class" and VALUES.match(wrapped) or ours.kind == "enum":
        ours = Shape("number", 0)
    if theirs.kind == "class" and VALUES.match(other) or theirs.kind == "enum":
        theirs = Shape("number", 0)
    kinds = {ours.kind, theirs.kind}
    if kinds == {"pointer"}:
        rule = judge.classes(ours.target, theirs.target, scope)
        return {"class": "class", "untyped": "other", "spelled": "other"}.get(rule, "")
    if len(kinds) == 1:
        if kinds == {"class"}:
            rule = judge.types_differ(our_text, ours, theirs, scope)
            return {"class": "class", "spelled": ""}.get(rule, "")
        return ""
    if kinds <= {"number", "bool"}:
        # a flag kept in a number, or a byte that a copy didn't look into
        return ""
    if "class" in kinds:
        whole = ours if ours.kind == "class" else theirs
        if whole is theirs and key(whole.target) not in judge.known:
            return ""
        size = whole.width or next(iter(judge.types.passing.sizes.get(whole.target.rpartition("::")[2], {0})))
        # an object of the size of one value is that value to a copy that didn't know the class
        return "other" if whole is theirs and size in (4, 8) else ""
    if kinds == {"number", "pointer"}:
        number = ours if ours.kind == "number" else theirs
        return ("other" if number is ours else "") if number.width == 8 else "kind"
    return "kind"


def inner(text: str) -> str:
    """
    The first argument of a template, without what only qualifies it.
    """
    match = re.search(r"<(.*)>", text)
    first = layouts.arguments(match[1])[0] if match else ""
    return re.sub(r"\bconst\b|\b(?:class|struct|enum) ", "", first).strip()


def type_rows() -> tuple[list[TypeRow], Counter]:
    """
    The members of the classes both have by full name whose types differ, matched by the member's name and offset, and how many
    were compared.
    """
    side = compare.load(trees.read_commonlib())
    declared, counts, found = against.our_layouts()["flat"], Counter(), []
    judge = Judge(Types(side, declared))
    for name, other, apart in against.class_pairs(against.classes(declared)):
        source = side.types.get(name) or side.types.get(f"RE::{name}")
        if apart or source is None or name != other:
            continue
        copies = index.by_class(names.bare(name))[name]
        everyone, marked = defaultdict(Counter), defaultdict(Counter)
        for group, into in ((copies, everyone), ([copy for copy in copies if is_marked(copy[5])], marked)):
            for offset, members in merged(group).items():
                for (size, member, kind), count in members.items():
                    into[against.plain(member)][kind, size, offset] += count
        own = {member.name: member for member in against.own_members(declared[name])}
        for member in source.members:
            plain = against.plain(member.name)
            if member.name not in own or plain not in everyone or len(plain) < 3:
                continue
            text = re.sub(r"(?:\s*\[[^\]]*\])+$", "", member.type.split("//")[0]).strip()
            ours = judge.types.shape(text, name)
            said: dict[str, Counter] = defaultdict(Counter)
            places = {own[member.name].offset} | against.on_vr(name, plain)
            for (kind, size, offset), count in everyone[plain].items():
                if size and size != own[member.name].size or offset not in places:
                    # another member of the name, such as a count beside its array; `compare layouts` has the moved ones
                    continue
                shape = member_shape(kind)
                rule = "unknown" if shape.kind == "unknown" else differs(judge, ours, text, shape, name)
                said[rule][kind] += count
            compared = {rule: kinds for rule, kinds in said.items() if rule != "unknown"}
            if not compared:
                continue
            counts["compared"] += 1
            for rule in RULES:
                if kinds := compared.get(rule):
                    best = kinds.most_common(1)[0][0]
                    marks = sum(count for (kind, *_), count in marked[plain].items() if kind in kinds)
                    found.append(TypeRow(name, member.name, own[member.name].offset, text, best, rule, sum(kinds.values()), marks, sum(compared.get("", Counter()).values())))
                    break
            else:
                counts["same"] += 1
    return found, counts


def types_text(most: int) -> str:
    """
    The members whose type differs, those most copies that are marked as from debug symbols agree on first.
    """
    found, counts = type_rows()
    lines = [f"--- member types: {counts['compared']} members compared by name and offset, {counts['same']} of the same kind and class"]
    for rule, heading in RULES.items():
        some = sorted((row for row in found if row.rule == rule), key=lambda row: (row.agree > row.count, not row.marked, -row.marked, -row.count, row.name))
        lines.append(f"--- {rule}, {heading}: {len(some)}")
        for row in some[:most]:
            said = f"{row.count} copies" + (f", {row.marked} from debug symbols" if row.marked else "") + (f"; {row.agree} agree with ours" if row.agree else "")
            lines.append(f"  {row.name}::{row.member} (+{row.offset:#x}): `{row.ours}`, there `{row.theirs}` ({said})")
        if len(some) > most:
            lines.append(f"  ... {len(some) - most} more: --max shows them")
    return "\n".join(lines)
