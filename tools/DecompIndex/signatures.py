"""FO4-CommonLib's declarations against the signatures in the source tree's decorated symbols, on 1.10.163."""

import functools
import re
from collections import Counter
from collections.abc import Callable
from dataclasses import dataclass, field

from tools.DecompIndex import index, names
from tools.IDMatch.exes import load
from tools.LibxseSync import compare, cpp, trees
from tools.ReturnCheck.declared import NUMBERS, Shape, Types
from tools.ReturnCheck.return_check import Checked
from tools.VRLayoutCheck import signature

# what a finding is about, in the order they are printed: the first four change what a caller passes or gets
RULES = {
    "result": "a result on one side only, or of another kind",
    "count": "another number of arguments",
    "kind": "an argument of another kind",
    "owned": "an object that holds a reference by value on one side only: who is called destroys a copy, so one reference is lost or given back twice",
    "class": "an argument or a result of another class, which FO4-CommonLib has too",
    "written": "a copy or a const reference here, and a reference the function can write through there",
    "this": "a member there that the declaration here calls without `this`",
    "related": "a base on one side and a class derived from it on the other",
    "spelled": "a class FO4-CommonLib doesn't have by that name, often the same one",
    "untyped": "`void*` or a plain number here, and a class or an enum there",
    "width": "a number of another width",
}
LOOKS = ("written", "this", "related", "spelled", "untyped", "width")
QUALIFIERS = re.compile(r"\b(?:const|volatile|__restrict|__unaligned|__ptr64)\b")
SPECIFIERS = re.compile(r"^(?:(?:public|private|protected):|static|virtual|__cdecl)\s+")
# a class with a copy constructor in the game: by value, the address of a copy is passed, as for a reference
COPIED = {"bspointerhandle"}
# the function that is called destroys such an object when it is passed by value
OWNING = {"nipointer", "bstsmartpointer", "bsfixedstring", "bsfixedstringcs", "bsfixedstringw", "hkrefptr", "hkrefvariant", "bsstringt", "bstarray", "bsscraparray"}
WINDOWS = {"HWND__": "HWND", "HINSTANCE__": "HINSTANCE"}
SCALAR = {"void", "bool", "float", "double", *NUMBERS, "unsigned __int64", "__int64"}


@dataclass(frozen=True)
class Shown:
    """
    A signature of the source tree. `spelled` marks one that is no member there, so a `this` is among its parameters.
    """

    name: str
    returns: str
    params: tuple[str, ...]
    spelled: bool

    @property
    def is_constructor(self) -> bool:
        """
        Whether it makes an object of its class.
        """
        parts = names.split(self.name)
        return len(parts) > 1 and names.bare(parts[-2]) == names.bare(parts[-1])


@dataclass
class Row:
    """
    One binding whose declaration differs. `code` is what the exe's own reading says to it, `agreed` the rules it
    confirms.
    """

    name: str
    where: str
    marker: str
    number: int
    address: int
    kind: str
    ours: str
    theirs: str
    found: list[tuple[str, str]]
    code: list[str] = field(default_factory=list)
    agreed: bool = False

    @property
    def rules(self) -> set[str]:
        """
        The rules it breaks.
        """
        return {rule for rule, _ in self.found}


def last_space(text: str) -> int:
    """
    Where the last space outside brackets is, -1 without one.
    """
    depth = 0
    for i in range(len(text) - 1, -1, -1):
        depth += (text[i] in ">)") - (text[i] in "<(")
        if text[i] == " " and depth == 0:
            return i
    return -1


def read_signature(text: str) -> Shown | None:
    """
    The parts of a decorated symbol's text, None for one of data or of a kind that isn't read.
    """
    text = re.sub(r"\s+", " ", text.replace("__ptr64", "")).strip()
    is_member = bool(re.match(r"(?:public|private|protected):", text))
    static = False
    while match := SPECIFIERS.match(text):
        static |= match[0].startswith("static")
        text = text[match.end() :]
    text = re.sub(r"\s*\b(?:const|volatile)\s*$", "", text)
    if not text.endswith(")"):
        return None
    depth, start = 0, -1
    for i in range(len(text) - 1, -1, -1):
        depth += (text[i] == ")") - (text[i] == "(")
        if depth == 0:
            start = i
            break
    params = [param.strip() for param in cpp.split_top(text[start + 1 : -1])]
    head = text[:start].strip()
    if "operator" in head:
        at = last_space(head[: head.index("operator")])
    else:
        at = last_space(head)
    returns = re.sub(r"\s*\b__cdecl$", "", head[: max(at, 0)]).strip()
    return Shown(head[at + 1 :].strip(), returns, tuple(param for param in params if param not in ("void", "")), not is_member or static)


def their_shape(text: str) -> Shape:
    """
    What a type of a symbol is. An enum's width isn't in it.
    """
    text = " ".join(QUALIFIERS.sub(" ", text).split())
    if "(__cdecl*)" in text.replace(" ", "") or re.search(r"\(\s*(?:__cdecl)?\s*[*&]", text):
        return Shape("pointer", 8, "()")
    if text.endswith(("*", "&")):
        inner = re.sub(r"\b(?:class|struct|union|enum)\s+", "", text[:-1].strip())
        return Shape("pointer", 8, WINDOWS.get(inner, "" if inner.endswith(("*", "&")) else inner))
    if text.startswith("enum "):
        return Shape("enum", 0, text[5:])
    if text in ("", "void"):
        return Shape("void")
    if text == "bool":
        return Shape("bool", 1)
    if text in ("float", "double"):
        return Shape("float", 4 if text == "float" else 8)
    if width := 8 if text.endswith("__int64") else NUMBERS.get(text, 0):
        return Shape("number", width)
    return Shape("class", 0, re.sub(r"^(?:class|struct|union) ", "", text))


def key(name: str) -> str:
    """
    A class's own name for comparing: without its scope, template arguments and case. The source tree also writes a
    scope with an underscore.
    """
    return re.sub(r"<.*", "", names.bare(name.strip())).lower()


class Judge:
    """
    Holds one declaration against one signature of the source tree.
    """

    def __init__(self, types: Types):
        self.types = types
        # the names FO4-CommonLib's classes have, themselves or as an alias
        self.known = {key(name) for name in types.layouts} | {name.lower() for name in types.passing.sizes} | {name.lower() for name in types.passing.aliases}

    def follow(self, name: str, scope: str = "") -> str:
        """
        The class an alias stands for.
        """
        for _ in range(4):
            target = self.types.passing.aliases.get(signature.bare(name))
            if not target or name in self.types.layouts:
                break
            name = target
        return self.types.name(name, scope)

    def is_derived(self, one: str, other: str, hops: int = 0) -> bool:
        """
        Whether a class of FO4-CommonLib has another among its bases, by their own names.
        """
        layout = self.types.layouts.get(one)
        if not layout or hops > 12:
            return False
        return any(key(base) == key(other) or self.is_derived(base, other, hops + 1) for base, _ in layout.bases)

    def classes(self, ours: str, theirs: str, scope: str) -> str:
        """
        The rule two classes behind pointers break, empty for none.
        """
        written, ours = ours, self.follow(ours, scope) if ours else ""
        if not ours or not theirs or theirs == "()" or "(" in ours or names.PLACEHOLDER.search(theirs):
            return ""
        one, two = key(ours), key(theirs)
        if two in (one, key(written)) or two.endswith((f"_{one}", f"_{key(written)}")):
            return ""
        plain = [name.removeprefix("std::") in SCALAR for name in (ours, theirs)]
        if all(plain):
            same = "void" in (ours, theirs) or their_shape(theirs) == self.types.shape(ours) or {"char"} <= {one, two}
            return "" if same else "width" if (their_shape(theirs).kind == "float") == (self.types.shape(ours).kind == "float") else "class"
        if plain[1]:
            # the source tree knows less
            return ""
        if plain[0]:
            return "untyped"
        near = self.is_derived(ours, theirs) or any(self.is_derived(name, ours) for name in self.types.layouts if key(name) == two)
        return "related" if near else self.other(theirs)

    def other(self, theirs: str) -> str:
        """
        The rule another class breaks: one FO4-CommonLib has as well is another one, not the same under another name.
        """
        return "class" if key(theirs) in self.known else "spelled"

    def by_address(self, param: str, shape: Shape) -> bool:
        """
        Whether a class passed by value goes as the address of a copy: a caller does the same for a reference.
        """
        return shape.kind == "class" and (key(self.follow(shape.target or signature.bare(param))) in COPIED or not self.types.passing.in_register(param))

    def types_differ(self, param: str, ours: Shape, theirs: Shape, scope: str) -> str:
        """
        The rule an argument's or a result's two types break, empty for none.
        """
        kinds = {ours.kind, theirs.kind}
        if "unknown" in kinds:
            return ""
        if ours.kind == theirs.kind:
            if ours.kind == "pointer":
                return self.classes(ours.target, theirs.target, scope)
            if ours.kind in ("number", "float"):
                return "" if ours.width == theirs.width else "width"
            if ours.kind == "class":
                one, two = key(self.follow(ours.target or signature.bare(param), scope)), key(theirs.target)
                return "" if one == two or two.endswith(f"_{one}") or not ours.target else self.other(theirs.target)
            return ""
        if kinds == {"number", "enum"} or kinds == {"class", "number"} or kinds == {"class", "enum"} or kinds == {"class", "bool"}:
            # a handle or a flag set is a class of a number's size on one side
            return ""
        if kinds == {"class", "pointer"}:
            holder, pointer = (ours, theirs) if ours.kind == "class" else (theirs, ours)
            target = pointer.target if pointer is theirs else self.follow(pointer.target, scope)
            wanted = key(self.follow(holder.target or signature.bare(param), scope))
            known = self.types.passing.sizes.get(signature.bare(holder.target), set())
            wide = holder is theirs and (key(holder.target) in COPIED or not known or signature.bare(holder.target) in self.types.passing.copied or not known <= {1, 2, 4, 8})
            if key(target) == wanted and wanted in OWNING:
                return "owned"
            if key(target) in (wanted, "") and (wide or holder is ours and self.by_address(param, ours)):
                return ""
            # va_list is a char* to the compiler
            return "" if "va_list" in param else "kind"
        if kinds == {"number", "pointer"} and 8 in (ours.width if ours.kind == "number" else 0, theirs.width if theirs.kind == "number" else 0):
            return "untyped" if ours.kind == "number" else ""
        return "kind"

    def judge(self, function: cpp.Function, theirs: Shown, made_up: bool) -> list[tuple[str, str]]:
        """
        What a declaration has otherwise than a signature. A made-up signature's classes are the decompiler's, and
        aren't compared.
        """
        scope = function.owner or function.namespace
        ours_result = self.types.shape(function.returns, scope)
        their_result = their_shape(theirs.returns)
        if function.name and function.name == names.bare(function.owner or ""):
            # a constructor's declaration has no result
            ours_result = Shape("pointer", 8, function.owner)
        if theirs.is_constructor:
            their_result = Shape("pointer", 8, "::".join(names.split(theirs.name)[:-1]))
        mine = [("this", Shape("pointer", 8))] * signature.is_member(function)
        mine += [(param, self.types.parameter(param, scope)) for param in function.params]
        other = [] if theirs.spelled else [("this", Shape("pointer", 8))]
        other += [(param, their_shape(param)) for param in theirs.params]
        found = []
        if their_result.kind == "class" and ours_result.kind in ("pointer", "void") and len(mine) == len(other) + 1:
            # the result's buffer spelled out, behind `this`
            other.insert(min(int(not theirs.spelled), len(other)), ("result", Shape("pointer", 8, their_result.target)))
            their_result = ours_result
        elif ours_result.kind == "class" and their_result.kind in ("pointer", "void") and len(other) == len(mine) + 1:
            mine.insert(min(int(signature.is_member(function)), len(mine)), ("result", Shape("pointer", 8, ours_result.target)))
            their_result = ours_result
        variadic = any("..." in param for param, _ in mine + other)
        result = self.result(function.returns, ours_result, their_result, scope, made_up) if not re.search(r"destructor|::~", theirs.name) else ""
        if result:
            found.append((result, "result"))
        if len(other) == len(mine) + 1 and other[0][0] == "this" and not signature.is_member(function):
            # the code has no use for its object, or the caller has nothing to give
            found.append(("this", "`this` isn't declared"))
            del other[0]
        if len(mine) != len(other) and not variadic:
            found.append(("count", f"{len(mine)} and {len(other)}, `this` counted"))
            return found
        for i, ((param, _), (their_param, _)) in enumerate(zip(mine, other)):
            if their_param.endswith("&") and not re.search(r"\bconst\b", their_param) and "this" not in (param, their_param):
                text = param.split("=")[0].strip()
                if mine[i][1].kind == "class" or re.match(r"const\b[^*]*&", text):
                    found.append(("written", f"argument {i + 1 - (mine[0][0] == 'this')}: `{text}` and `{names.KEYWORDS.sub('', their_param)}`"))
        for i, ((param, one), (their_param, two)) in enumerate(zip(mine, other)):
            rule = self.types_differ(param, one, two, scope) if "this" not in (param, their_param) else ""
            if rule and not any(one == "written" and text.startswith(f"argument {i + 1 - (mine[0][0] == 'this')}:") for one, text in found) and not (made_up and rule not in ("kind",)):
                found.append((rule, f"argument {i + 1 - (mine[0][0] == 'this')}: `{param.split('=')[0].strip()}` and `{names.KEYWORDS.sub('', their_param)}`"))
        return found

    def result(self, text: str, ours: Shape, theirs: Shape, scope: str, made_up: bool) -> str:
        """
        The rule two results break.
        """
        if (ours.kind == "void") != (theirs.kind == "void"):
            return "result"
        rule = self.types_differ(text, ours, theirs, scope)
        return "result" if rule == "kind" else "" if made_up else rule


def read_symbols() -> dict[int, tuple[str, str, str]]:
    """
    Each function's name, decorated symbol and the kind of its name, by address.
    """
    return {address: row for address, *row in index.connect().execute("select address, name, symbol, kind from function")}


@functools.cache
def checked() -> Checked:
    """
    1.10.163 with FO4-CommonLib's bindings, as ReturnCheck reads it.
    """
    return Checked(compare.load(trees.read_commonlib()), "og")


def confirm(row: Row, item: compare.Relocation, exe: Checked, flows: Callable[[], signature.Signature]) -> None:
    """
    Puts what the exe's code says to a row: ReturnCheck's findings, and how many arguments are read.
    """
    said = [finding for finding in exe.judge(item, row.address) if finding.level != "look" or finding.rule == "flag"]
    row.code = [f"{finding.rule}: {finding.text}" for finding in said]
    result = {finding.rule for finding in said if finding.about == "result"}
    arguments = {finding.rule for finding in said if finding.about != "result"}
    seen = flows()
    problems = [text for text in seen.problems if "declared" in text]
    row.code += problems
    if {"count", "this"} & row.rules:
        calls = exe.calls.get(row.address)
        filled = [place for place in signature.INTEGERS + signature.FLOATS if calls and calls.fills(place)]
        read = sorted(seen.read, key=(signature.INTEGERS + signature.FLOATS).index) + [f"stack+{offset:#x}" for offset in sorted(seen.stack)]
        row.code.append(f"reads {', '.join(read) or 'no argument itself'}; its callers fill {', '.join(filled) or 'none'}")
    row.agreed = "result" in row.rules and bool(result) or "count" in row.rules and bool(problems) or bool({"kind", "class"} & row.rules and arguments)


def read_rows(kinds: list[str]) -> tuple[list[Row], Counter]:
    """
    Every bound function whose declaration differs from its signature in the source tree, and how many were compared. A
    function without a name there has a made-up signature, whose row says kind `made up`.
    """
    exe, symbols, counts, found = checked(), read_symbols(), Counter(), []
    judge = Judge(exe.types)
    for item, address in exe.bound:
        name, symbol, kind = symbols.get(address, ("", "", ""))
        theirs = read_signature(names.undecorate(symbol, names.UNDNAME_COMPLETE)) if symbol else None
        if theirs is None:
            counts["no signature"] += 1
            continue
        named = names.is_name(name)
        kind = kind if named else "made up"
        counts[kind, "read"] += 1
        function = signature.called_as(item.function)
        if not (differs := judge.judge(function, theirs, not named)):
            continue
        for rule in {rule for rule, _ in differs}:
            counts[kind, rule] += 1
        if kinds and kind not in kinds and kind != "made up":
            continue
        ours = f"{function.returns} {item.function.qualified()}({', '.join(function.params)})"
        row = Row(item.function.qualified(), f"{item.file.rpartition('/')[2]}:{item.line}", item.marker or "", (item.values or (0,))[0], address, kind, ours, names.signature(symbol), differs)
        confirm(row, item, exe, lambda function=item.function, at=address: signature.read_signature(function, "", at, exe.flows, exe.types.layouts, set(exe.types.enums)))
        found.append(row)
    return found, counts


def row_lines(row: Row) -> list[str]:
    """
    One row: what differs, both signatures, and what the code says.
    """
    lines = [f"  {row.name} ({row.where}, ID {row.number} {row.address:#x}) [{row.kind}{', ' if row.marker else ''}{row.marker}]: " + "; ".join(f"{rule}, {text}" if text != "result" else rule if rule == "result" else f"{rule} of the result" for rule, text in row.found)]
    lines += [f"      ours   {row.ours[:260]}", f"      theirs {row.theirs[:260]}"]
    return lines + ([f"      exe    {'; '.join(row.code)[:260]}"] if row.code else [])


def signatures_text(kinds: list[str], most: int) -> str:
    """
    The declarations that differ, by what is different; the made-up signatures apart, and only those the exe agrees with.
    """
    rows, counts = read_rows(kinds)
    lines = ["--- signatures: FO4-CommonLib's bound functions on 1.10.163 against the source tree's"]
    for kind in [*names.KINDS, "made up"]:
        if read := counts[kind, "read"]:
            lines.append(f"  {kind}: {read} compared, " + (", ".join(f"{counts[kind, rule]} {rule}" for rule in RULES if counts[kind, rule]) or "none differs"))
    lines.append(f"  {counts['no signature']} have none there")
    real = [row for row in rows if row.kind != "made up"]
    order = list(RULES)
    seen: set[int] = set()
    for rule, heading in RULES.items():
        some = [row for row in real if id(row) not in seen and rule in row.rules]
        seen |= {id(row) for row in some}
        some.sort(key=lambda row: (list(names.KINDS).index(row.kind), min(order.index(one) for one in row.rules), row.name))
        lines.append(f"--- {rule}{' (a look)' if rule in LOOKS else ''}, {heading}: {len(some)}")
        for row in some[:most]:
            lines += row_lines(row)
        if len(some) > most:
            lines.append(f"  ... {len(some) - most} more: --max shows them")
    made = [row for row in rows if row.kind == "made up" and row.agreed]
    lines.append(f"--- a made-up signature, and the exe's code agrees with it: {len(made)} of {sum(row.kind == 'made up' for row in rows)} that differ")
    for row in made[:most]:
        lines += row_lines(row)
    return "\n".join(lines)
