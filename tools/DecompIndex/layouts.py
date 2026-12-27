"""The classes a source text declares, with the offset of each member as far as the text says it."""

import re
from collections.abc import Callable, Iterator
from dataclasses import dataclass, field

TOKEN = re.compile(
    r"//[^\n]*|/\*.*?\*/|\"(?:\\.|[^\"\\\n])*\"|'(?:\\.|[^'\\\n])*'"
    r"|\b(?P<space>namespace)\b(?:\s+(?P<inner>\w+))?\s*\{"
    r"|\b(?P<kind>class|struct|union)\s+(?:__declspec\s*\([^)]*\)*\s*|alignas\s*\([^)]*\)\s*)*(?P<name>\w[\w:]*)?(?:\s*<[^{};]*?>)?\s*(?:final\s*|sealed\s*)?(?P<bases>:(?!:)[^{};()]*)?\{"
    r"|[{}]",
    re.S,
)
SCALARS = {
    1: "char|signed char|unsigned char|bool|__int8|signed __int8|unsigned __int8|int8_t|uint8_t|byte|UInt8|SInt8|hkUint8|hkInt8|hkBool|UByte|u8|BYTE|undefined|undefined1",
    2: "short|unsigned short|short int|unsigned short int|__int16|unsigned __int16|int16_t|uint16_t|wchar_t|UInt16|SInt16|hkUint16|hkInt16|hkHalf|UINT16|u16|WORD|undefined2",
    4: "int|unsigned|unsigned int|signed int|long|unsigned long|__int32|unsigned __int32|int32_t|uint32_t|float|UInt32|SInt32|hkUint32|hkInt32|hkReal|hkFloat32|UINT|UINT32|INT32|SInt|UInt|u32|s32|DWORD|undefined4|BOOL",
    8: "long long|unsigned long long|__int64|signed __int64|unsigned __int64|int64_t|uint64_t|double|size_t|ptrdiff_t|uintptr_t|intptr_t|UInt64|SInt64|hkUint64|hkInt64|hkUlong|UPInt|SPInt|UINT64|u64|hkStringPtr|HANDLE|undefined8",
}
SIZES = {name: size for size, names in SCALARS.items() for name in names.split("|")} | {"__m128": 16}
# size and alignment of a few templates and types whose arguments don't matter
KNOWN = {"NiPointer": (8, 8), "BSTSmartPointer": (8, 8), "hkRefPtr": (8, 8), "BSTArray": (24, 8), "hkArray": (16, 8), "BSFixedString": (8, 8), "BSPointerHandle": (4, 4), "NiPoint3": (12, 4), "hkVector4": (16, 16), "hkVector4f": (16, 16)}
LEAD = re.compile(r"\s*(?:(?:public|private|protected)\s*:(?!:)|#[^\n]*\n|//[^\n]*(?:\n|$)|/\*.*?\*/)", re.S)
STATEMENT = re.compile(r"([^;]*);[ \t]*((?://[^\n]*)?)", re.S)
MEMBER = re.compile(r"(?P<type>[\w:]+(?:[\s\w:]*?)(?:<.*>)?(?:::\w+)*)(?P<point>(?:\s*(?:\*|&|\bconst\b))*)\s*(?P<name>\b\w+)\s*(?P<more>(?:\[[^\]]*\]\s*)*)(?::\s*(?P<bits>\d+))?$", re.S)
# an inner class that is a member too: named, or without a name of its own or of the member
ALIGNED = re.compile(r"\balign(?:as)?\s*\(\s*(\d+)\s*\)")
UNNAMED = "unnamed_"
INNER = re.compile(r"(?:class|struct|union)\b\s*([\w:]*)[^{]*\{\s*\}\s*(?:(\*?)\s*(\w+)\s*((?:\[[^\]]*\]\s*)*))?$", re.S)
REMARK = re.compile(r"//+[!/<]*\s*(?:at\s+|offset\s+|@\s*)?(?:(\+?)0x([0-9a-fA-F]+)\b|\+([0-9a-fA-F]{1,4})\b|([0-9a-fA-F]{2,4})\s*$)")
NAMED = re.compile(r"(?:pad|unk|gap|field|fUnk|uiUnk|iUnk|pUnk|usUnk|ucUnk|ullUnk|m_unk|off)_?(?:0x)?([0-9a-fA-F]{2,4})$", re.I)
FILLER = re.compile(r"(?:m_)?(?:_?pad(?:ding)?|gap|field|undefined|dummy|reserved|m|(?:f|ui|i|p|us|uc|ull|b|k|c|_)?unk(?:nown)?|(?:ui|c)Pad)_?(?:0x)?[0-9a-fA-F]*$", re.I)


@dataclass(slots=True)
class Member:
    """
    One member. `offset` is None where the text doesn't tell it; `size` is 0 when unknown. `said` marks an offset that
    a comment gives, not only the members in front of it.
    """

    offset: int | None
    size: int
    type: str
    name: str
    said: bool = False


@dataclass
class Copy:
    """
    One declaration of a class: its full name in the text, its bases, its members, and where its text starts and ends.
    """

    name: str
    bases: list[str]
    start: int
    end: int
    body: tuple[int, int]
    virtuals: bool = False
    members: list[Member] = field(default_factory=list)
    size: int = 0
    align: int = 1


def number(text: str) -> int | None:
    """
    An array's length: a number, or two joined by one sign.
    """
    match = re.fullmatch(r"\s*\(?\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*\s*(?:([-+*])\s*(0x[0-9a-fA-F]+|\d+)[uUlL]*)?\s*\)?\s*", text)
    if not match:
        return None
    left, right = int(match[1], 0) if match[1].startswith("0x") else int(match[1]), int(match[3], 0) if match[3] and match[3].startswith("0x") else int(match[3] or 0)
    return {"-": left - right, "+": left + right, "*": left * right, None: left}[match[2]]


def scan(text: str) -> Iterator[Copy]:
    """
    The classes a text declares, inner ones first, named with the namespaces and classes around them. One without a
    name gets one from its place in the text.
    """
    scopes: list[Copy | str | None] = []
    for token in TOKEN.finditer(text):
        first = token[0][0]
        if token["space"]:
            scopes.append(token["inner"] or "")
        elif token["kind"]:
            around = [scope.name if isinstance(scope, Copy) else scope for scope in scopes if scope]
            last = next((i for i in range(len(scopes) - 1, -1, -1) if isinstance(scopes[i], Copy)), -1)
            if last >= 0:
                around = [scopes[last].name, *(scope for scope in scopes[last + 1 :] if isinstance(scope, str) and scope)]
            around = [name for name in around if not name.startswith("f4m_")]
            bases = [re.sub(r"\b(?:public|private|protected|virtual)\b", "", base).strip() for base in arguments((token["bases"] or ":")[1:])]
            scopes.append(Copy("::".join([*around, token["name"] or f"{UNNAMED}{token.start()}"]), [base for base in bases if base], token.start(), 0, (token.end(), 0)))
        elif first == "{":
            scopes.append(None)
        elif first == "}" and scopes:
            closed = scopes.pop()
            if isinstance(closed, Copy):
                closed.body, closed.end = (closed.body[0], token.start()), token.end()
                yield closed


def arguments(text: str) -> list[str]:
    """
    A list at its commas, those inside brackets left alone.
    """
    parts, depth, start = [], 0, 0
    for i, char in enumerate(text):
        depth += (char in "<([") - (char in ">)]")
        if char == "," and depth == 0:
            parts.append(text[start:i])
            start = i + 1
    return [*parts, text[start:]]


def flat(text: str, start: int, end: int) -> str:
    """
    A class body without what is in inner braces. A function's body ends its declaration, as a semicolon would, and an
    inner class without a name gets the one `scan` gives it.
    """
    body = text[start:end]
    out, depth, last = [], 0, 0
    for token in TOKEN.finditer(body):
        if token[0][-1] == "{" and token[0][0] not in "/\"'":
            if depth == 0:
                head = body[last : token.start()] + token[0]
                kept = bool(token["kind"]) or re.search(r"\benum\b[^;(]*$|=\s*\{$", head)
                given = f" {UNNAMED}{start + token.start()} " if token["kind"] and not token["name"] else ""
                out += [body[last : token.end() - 1], given, "{}" if kept else "{};"]
            depth += 1
        elif token[0] == "}":
            depth -= 1
            if depth <= 0:
                depth, last = 0, token.end()
    return "".join([*out, body[last:]]) if depth == 0 else ""


def type_size(name: str, look: Callable[[str], tuple[int, int] | None]) -> tuple[int, int] | None:
    """
    The size and alignment of a type by its name, None when neither the language nor `look` knows it.
    """
    name = re.sub(r"\s+", " ", re.sub(r"\b(?:const|volatile|mutable|class|struct|union|std::)\s*", "", name)).strip()
    if size := SIZES.get(name):
        return size, size
    return KNOWN.get(name.partition("<")[0].rpartition("::")[2]) or look(name)


def measure(copy: Copy, text: str, look: Callable[[str], tuple[int, int] | None], has_table: Callable[[str], bool]) -> None:
    """
    Fills in a class's members with their offsets, its size and its alignment. An offset comes from the members in
    front of it as long as each one's size is known, and starts anew at a comment or a name that gives one.
    `has_table` tells whether a base has a vtable: the first class with virtual functions puts its pointer in front of
    its bases.
    """
    body = flat(text, *copy.body)
    union = text.startswith("union", copy.start)
    copy.virtuals = bool(re.search(r"\bvirtual\b", body))
    at: int | None = 0
    if copy.virtuals and not any(has_table(base) for base in copy.bases):
        at, copy.align = 8, 8
    for base in copy.bases:
        found = type_size(base, look)
        if found == (1, 1):
            # a base without members takes no room
            continue
        if at is not None and found:
            at = -(-at // found[1]) * found[1] + found[0]
            copy.align = max(copy.align, found[1])
        else:
            at = None
    if stated := ALIGNED.search(text, copy.start, copy.body[0]):
        copy.align = max(copy.align, int(stated[1]))
    # the size of the last bit field's unit, and how many bits of it are taken
    whole, unit, taken = at is not None, 0, 0
    for match in STATEMENT.finditer(body):
        statement = match[1]
        while lead := LEAD.match(statement):
            statement = statement[lead.end() :]
        statement = re.sub(r"//[^\n]*|/\*.*?\*/", "", statement, flags=re.S).strip()
        if not statement or statement.endswith("}") and not INNER.match(statement) or re.match(r"(?:using|typedef|friend|static|enum|template|extern|static_assert|inline|virtual|explicit|operator|~)\b", statement):
            continue
        for member in members(statement):
            kind, name, count, width = member
            if kind is None:
                continue
            size = (8, 8) if kind.endswith(("*", "&")) else type_size(kind, look)
            said = REMARK.match(match[2])
            told = int(next(group for group in said.groups()[1:] if group), 16) if said else None
            if told is None and (hint := NAMED.search(name)):
                told = int(hint[1], 16) if at is None else None
            same_unit = bool(width and size and size[0] == unit and taken + width <= unit * 8)
            if size and at is not None and not same_unit:
                at = -(-at // size[1]) * size[1]
            if told is not None and (at is None or told >= at):
                whole = whole and told == at
                at = told
            if size is None and at is not None and at % 8:
                # what a type of unknown alignment starts at isn't known
                at, whole = None, False
            total = size[0] * count if size and count is not None else 0
            if width and size:
                # the compiler starts a new unit when the last one is full or of another size
                here = None if at is None else at - unit if same_unit else at
                copy.members.append(Member(here, size[0], f"{kind}:{width}", name, said is not None))
                at = at + size[0] if at is not None and not same_unit else at
                unit, taken = size[0], taken + width if same_unit else width
            else:
                unit = 0
                copy.members.append(Member(at, total, kind + (f"[{count}]" if count not in (1, None) else ""), name, said is not None))
                if union:
                    copy.size = max(copy.size, total)
                else:
                    at = at + total if at is not None and total else None
            if size:
                copy.align = max(copy.align, size[1])
            else:
                whole = False
    if whole and at is not None:
        end = copy.size if union else at
        copy.size = -(-end // copy.align) * copy.align or 1
    else:
        copy.size = 0


def members(statement: str) -> Iterator[tuple[str | None, str, int | None, int]]:
    """
    What a statement of a class body declares: each member's type, name, count, and width in bits.
    """
    if inner := INNER.match(statement):
        kind, star, name, more = inner.groups()
        # a named class without a member of its own is only declared; one without either is laid out in place
        if name or kind.startswith(UNNAMED):
            lengths = [number(length) for length in re.findall(r"\[([^\]]*)\]", more or "")]
            yield (f"{kind}{' *' if star else ''}", name or "unnamed", lengths[0] if lengths else 1, 0)
        return
    statement = re.sub(r"\b(?:mutable|volatile)\b|__declspec\s*\([^)]*\)*|alignas\s*\([^)]*\)", "", statement).strip()
    if pointer := re.search(r"\(\s*(?:__\w+\s*)?(?:\w+::)?\*\s*(\w+)\s*((?:\[[^\]]*\])*)\s*\)\s*\(", statement):
        lengths = [number(length) for length in re.findall(r"\[([^\]]*)\]", pointer[2])]
        yield "code *", pointer[1], lengths[0] if lengths else 1, 0
        return
    if "(" in re.sub(r"\[[^\]]*\]", "", statement) or statement.startswith(("class ", "struct ", "union ")) and len(statement.split()) < 3:
        return
    first, *others = arguments(statement)
    match = MEMBER.match(first.strip())
    if not match:
        return
    kind = re.sub(r"\s+", " ", match["type"]).strip()
    parts = [(match["point"], match["name"], match["more"], match["bits"])]
    for other in others:
        if more := re.match(r"\s*([*&\s]*)(\w+)\s*((?:\[[^\]]*\]\s*)*)(?::\s*(\d+))?$", other):
            parts.append(more.groups())
    for point, name, more, bits in parts:
        count: int | None = 1
        for length in re.findall(r"\[([^\]]*)\]", more or ""):
            value = number(length)
            count = None if value is None or count is None else count * value
        yield kind + (" *" if "*" in (point or "") else " &" if "&" in (point or "") else ""), name, count, int(bits or 0)


def read(text: str, outside: Callable[[str], tuple[int, int] | None]) -> list[Copy]:
    """
    Every named class of a text with its members measured; `outside` knows the types the text doesn't declare.
    """
    found = list(scan(text))
    by_name = {}
    for copy in found:
        by_name.setdefault(copy.name.rpartition("::")[2], copy)
    done: dict[int, tuple[int, int] | None] = {}

    def named(name: str) -> Copy | None:
        return by_name.get(name.partition("<")[0].rpartition("::")[2])

    def finished(copy: Copy) -> tuple[int, int] | None:
        if id(copy) not in done:
            # a class that holds itself by value is none; the mark ends the loop
            done[id(copy)] = None
            measure(copy, text, look, has_table)
            done[id(copy)] = (copy.size, copy.align) if copy.size else outside(copy.name)
        return done[id(copy)]

    def look(name: str) -> tuple[int, int] | None:
        copy = named(name)
        if copy is None or "<" in name and copy.bases:
            # a template's bases often depend on its arguments
            return outside(name)
        return finished(copy)

    def has_table(name: str) -> bool:
        copy = named(name)
        if copy is None:
            return True
        if id(copy) in asked:
            return False
        asked.add(id(copy))
        found_ = bool(re.search(r"\bvirtual\b", flat(text, *copy.body))) or any(has_table(base) for base in copy.bases)
        asked.discard(id(copy))
        return found_

    asked: set[int] = set()
    for copy in found:
        finished(copy)
    return [copy for copy in found if UNNAMED not in copy.name]
