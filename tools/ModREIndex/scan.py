"""Finds the VR addresses in a mod's source and in its analysis doc.

A hex number is taken for an address when how it is written says so (`REL::Offset(0x…)`, a `uintptr_t` constant), or
when the exe does: it is a function's start or a call instruction. Mods are full of form IDs, flags and the
addresses of the flat game, so a bare number with neither is left out.
"""

import re
from collections.abc import Iterator
from dataclasses import dataclass

from tools.LibxseSync import cpp
from tools.ModREIndex.image import IMAGE_BASE, Image

# how an address is written, the strongest first: `code` in code that uses it, `comment`, `doc` in the analysis doc
FORMS = ("code", "comment", "doc")
# past the 24 bits of a form ID, so no form of a plugin at load index 0 is that high
FORM_ID_LIMIT = 0x1000000
# half a million lines of tables and shaders would only cost time
MAX_LINE = 2000

HEX = re.compile(r"(?<![\w.])(?:0x|(?:FUN|DAT|LAB|PTR|sub|loc|qword|dword|off|unk|byte)_(?=14))([0-9A-Fa-f]{5,16})(?=[uUlL]{0,3}(?!\w))")
# what stands right before a number that is added to the game's base, or that a relocation type takes
ADDRESS_BEFORE = re.compile(
    r"(?:\bOffset(?:\s+\w+)?\s*[({]\s*|\bReloc(?:Addr|Ptr)\s*<.*>\s*\w*\s*[({]\s*|\bRVA\s*<[^<>]*>\s*\w*\s*[({]\s*"
    r"|\b(?:\w*[bB]ase\w*(?:\(\))?|GetModuleHandle\w*\([^()]*\))\s*\+\s*|Fallout4VR(?:\.exe)?\s*\+\s*"
    r"|\bVariant(?:ID|Offset)\s*[({][^,(){}]*,[^,(){}]*,\s*|\bPatch\s*<\s*|\bRVA\s*(?:of|=|:)?\s*)$"
)
# the statement declares an address-sized number, or a row of call sites and expected bytes
ADDRESS_TYPE = re.compile(r"\b(?:u?intptr_t|ptrdiff_t|UInt64|DWORD64|CallSite|\w*Site\w*|Expected|BytePatch)\b[^;]*$")
# in prose: `JZ at 0x2889b62`, `VR offset: 0x40b760`
PROSE_BEFORE = re.compile(r"(?:\b(?:at|@|[Oo]ffset:?|RVA:?|CALL|call|callsite|JN?Z|JMP|MOV)\s+`?|@\s*)$")
# the bytes a mod expects at an address: `{ 0xEFF50A, { 0x4C, 0x8B, 0x35 } }`, `expect(0x1c24d45, std::array<…>{ 0x48, … })`
EXPECTED_BYTES = re.compile(r"\s*,[^;{}]{0,80}\{+\s*((?:0x[0-9A-Fa-f]{1,2}\s*,\s*){1,}0x[0-9A-Fa-f]{1,2})\b")
# `Patch<0x2020ab + 0x0C>`: the address is the sum
ADDED = re.compile(r"\s*\+\s*0x([0-9A-Fa-f]{1,4})\b")
FORM_MARK = re.compile(r"\.es[mpl]\b|[fF]orm_?I[dD]|FormI[dD]|LookupForm|localId|\bcase\s+0x|\bform\s*[=(]|\bcolou?r\b")
MASK = re.compile(r"[&|]=?\s*~?$")

FLAT_LABEL = re.compile(
    r"(?:(?<![A-Za-z0-9])|(?<=[a-z]))(?:OG|NG|AE|SE|GOG)(?![A-Za-z])|\b[Ff]lat\b|(?<!\d)1[._]1[01][._]\d+|\bSkyrim|Fallout4\.exe|(?<!\d)(?:163|980|984|191|221|240)\s*(?:=|:)"
)
VR_LABEL = re.compile(r"VR(?![a-z])|(?<!\d)1[._]2[._]72")

IDENTIFIER = re.compile(r"[A-Za-z_~]\w*(?:::~?\w+)*")
QUALIFIED = re.compile(r"[A-Za-z_]\w*(?:<[\w:, *]*>)?(?:::~?\w+)+")
# names that say nothing about the address: the name of what is around is better
GENERIC = re.compile(
    r"^(?:install\w*|matches|prefix|read|Expected|noexcept|first|last|sample|call|write\w*|RelocationID|VariantID|VariantOffset|ID|RelocPtr|RelocAddr|GetTrampoline|patchAddress\d?|main|Patch|BytePatch|CallSite|Site"
    r"|func|fn|target|targets|addr|address|offset|offsets|site|base|rva|hook|value|ptr|singleton|data|start|end|original|callSite|call_site|entry|id|loc"
    r"|if|return|sizeof|std|const|constexpr|auto|static|inline|Offset|REL|reinterpret_cast|static_cast|write_call|write_branch|safe_write|memcmp|originals?|calls?|kCalls|__try|bytesMatch|expect|expected)$",
    re.I,
)
TYPE_WORDS = re.compile(r"^(?:REL::\w+|F4SE::\w+|std::\w+|void|bool|float|double|char|NiNode|NiAVObject|u32|[A-Z]{2,5}|Main|int\w*|u?int\w*_t|UInt\d+|SInt\d+|size_t|uintptr_t|struct|class|nullptr|true|false|call|jmp|mov|lea)$")


@dataclass
class Sighting:
    """
    One address in one place: how it is written (a FORMS entry), and the name the mod gives it, if any.
    """

    rva: int
    form: str
    name: str
    file: str
    line: int


def to_rva(digits: str) -> int:
    """
    A hex number as an RVA: an absolute address loses the exe's image base.
    """
    value = int(digits, 16)
    return value - IMAGE_BASE if value >= IMAGE_BASE else value


def label_of(before: str, after: str = "") -> str:
    """
    The runtime a number belongs to by the nearest label in front of it, or one in brackets right behind it:
    "vr", "flat", or "" without one.
    """
    behind = re.match(r"\S*?\s*\(([^()]*)\)", after)
    if behind and FLAT_LABEL.search(behind.group(1)) and not VR_LABEL.search(behind.group(1)):
        return "flat"
    last = {"flat": -1, "vr": -1}
    for label, pattern in (("flat", FLAT_LABEL), ("vr", VR_LABEL)):
        for match in pattern.finditer(before):
            last[label] = match.end()
    if max(last.values()) < 0:
        return ""
    return "vr" if last["vr"] >= last["flat"] else "flat"


def is_form_id(digits: str, line: str) -> bool:
    """
    Whether a number reads like a form ID, a color or flags: what the line says, or a form ID's zero padding.
    """
    value = int(digits, 16)
    padded = len(digits) == 8 and digits.startswith("00") or len(digits) == 6 and digits.startswith("0")
    return bool(FORM_MARK.search(line)) or padded or value & 0xFFFF == 0 or value & 0xFFFF == 0xFFFF


def written_as_address(code: str, at: int) -> bool:
    """
    Whether the code in front of a number makes it an address: a relocation, the game's base, or a typed constant.
    """
    before = code[max(0, at - 400) : at]
    if ADDRESS_BEFORE.search(before[-120:]):
        return True
    statement = re.split(r"[;}]", before)[-1]
    return bool(ADDRESS_TYPE.search(statement)) and not MASK.search(before.rstrip())


def in_prose(line: str, at: int, token: str) -> bool:
    """
    Whether a comment or a doc writes a number as an address: `FUN_14…`, `base+0x…`, or `at 0x…` with the digits of
    six digits and more that don't read like a form ID.
    """
    if not token.startswith("0x") or ADDRESS_BEFORE.search(line[:at]):
        return True
    return bool(PROSE_BEFORE.search(line[:at])) and len(token) >= 8 and not is_form_id(token[2:], line)


def says_something(name: str) -> bool:
    """
    Whether a name says what an address is: not a type, a keyword, or a word such as `target`.
    """
    return not GENERIC.match(name) and not TYPE_WORDS.match(name)


def declared_name(code: str, text: str, at: int) -> str:
    """
    The name a number is declared under: its constant, its relocation, or the list, function or type around it.
    `code` is the source with comments and strings blanked, `text` the source itself.
    """
    before = code[max(0, at - 3000) : at]
    statement = re.split(r"[;}]", before)[-1]
    direct = re.search(r"([A-Za-z_]\w*)\s*(?:\[[^\[\]]*\]\s*)?(?:=\s*|[({]\s*)+(?:[\w:<>]*\s*[({]\s*|\w*[bB]ase\w*(?:\(\))?\s*\+\s*)*$", statement)
    names = [direct.group(1)] if direct else []
    names += [match.group(1) for match in re.finditer(r"([A-Za-z_]\w*)\s*(?:\[[^\[\]]*\]\s*)?(?:=\s*)?\{", statement)][::-1]
    for name in names:
        if says_something(name):
            return name
    # what the row it is in calls it: `{ 0x14047B63C, 2, "FindInFileFast" }`
    low, high = text.rfind("\n", 0, at) + 1, text.find("\n", at)
    if quoted := re.search(r'"([A-Za-z][\w:. ]{2,60})"', text[low:high]):
        return quoted.group(1)
    # the innermost named brace around it
    depth = 0
    for match in reversed(list(re.finditer(r"[{}]", before))):
        depth += 1 if match.group(0) == "}" else -1
        if depth < 0:
            depth = 0
            head = re.split(r"[;{}]", before[: match.start()])[-1]
            scope = re.search(r"\b(?:struct|class|namespace)\s+([A-Za-z_][\w:]*)|([A-Za-z_~][\w:~]*)\s*\([^{}]*\)[\s\w]*(?:->[\s\w:*&<>]*)?$", head)
            name = (scope.group(1) or scope.group(2)) if scope else ""
            if name and says_something(name) and name not in ("for", "while", "switch", "catch"):
                return name
    return ""


def name_near(text: str, start: int, end: int) -> str:
    """
    The function a comment or a doc line names beside an address: the nearest qualified name behind it, then in
    front of it, with no other address in between. A doc's table row and code line can also name it in a plain word.
    """
    left = max((m.end() for m in HEX.finditer(text, 0, start)), default=0)
    right = next((m.start() for m in HEX.finditer(text, end)), len(text))
    in_table = text.lstrip().startswith("|")
    reach = len(text) if in_table else 90
    after, before = text[end : min(right, end + reach)], text[max(left, start - reach) : start]
    ticked = r"`([A-Za-z_][\w:]{2,})(?:\([^`]*\))?`"
    for pattern in (QUALIFIED, re.compile(ticked)):
        for part, pick in ((after, 0), (before, -1)):
            if found := [name for name in pattern.findall(part) if says_something(name) and "0x" not in name]:
                return found[pick]
    if in_table:
        # the row's first cell, when it is one word
        first = text.strip().strip("|").split("|")[0].strip(" `*~")
        return first if re.fullmatch(r"[A-Za-z_]\w{3,}", first) and says_something(first) else ""
    declared = re.match(r"\W*([A-Za-z_]\w{3,})\s*(?:=|\{)", text)
    return declared.group(1) if declared and declared.end() <= start and says_something(declared.group(1)) else ""


class Evidence:
    """
    What tells an address from any other number: the exe, and the addresses the Address Library has an ID for.
    """

    def __init__(self, image: Image, known: set[int] = frozenset()):
        self.image = image
        self.known = known

    def in_image(self, rva: int) -> bool:
        """
        Whether a number is inside the game's code or data at all.
        """
        return rva >= 0x1000 and self.image.section(rva) in (".text", ".rdata", ".data")

    def holds(self, rva: int, text: str, end: int) -> bool:
        """
        Whether the bytes a mod lists right behind a number are the ones the exe has there.
        """
        listed = EXPECTED_BYTES.match(text, end)
        at = self.image.file_offset(rva)
        if not listed or at is None:
            return False
        expected = bytes(int(value, 16) for value in re.findall(r"0x([0-9A-Fa-f]+)", listed.group(1)))
        return self.image.data[at : at + len(expected)] == expected

    def accepts(self, rva: int, digits: str, line: str, stated: bool) -> bool:
        """
        Whether a number is an address of the game. One written as an address is, unless it is round. Any other has
        to be a known address, a function's start, a call, or data past every form ID, and not read like a form ID.
        """
        if not self.in_image(rva):
            return False
        if int(digits, 16) >= IMAGE_BASE:
            return True
        if rva & 0xFFFF == 0 and self.image.function_at(rva) != rva:
            return False
        if stated:
            return True
        if rva < 0x10000 or is_form_id(digits, line):
            return False
        if rva in self.known or rva >= FORM_ID_LIMIT and self.image.section(rva) != ".text":
            return True
        return self.image.section(rva) == ".text" and (self.image.function_at(rva) == rva or self.image.call_target(rva) is not None)


def scan_source(evidence: Evidence, path: str, text: str, mixed: bool = False, comments: bool = True) -> Iterator[Sighting]:
    """
    The VR addresses in a source file. `mixed` is a mod that also holds another runtime's addresses: there an
    address counts only under a VR label, on its line or on a block around it.
    """
    spans = [(m.start(), m.end()) for m in cpp.TOKENS.finditer(text)]
    code = cpp.TOKENS.sub(lambda m: cpp.blank(m.group(0)), text)
    span = 0
    for match in HEX.finditer(text):
        at = match.start()
        while span < len(spans) and spans[span][1] <= at:
            span += 1
        in_comment = span < len(spans) and spans[span][0] <= at
        low, high = text.rfind("\n", 0, at) + 1, text.find("\n", at)
        high = len(text) if high < 0 else high
        if in_comment and not comments or high - low > MAX_LINE:
            continue
        line, rva = text[low:high], to_rva(match.group(1))
        if re.search(r"\b[Rr][Ii][Pp]\s*[+-]\s*$", line[: at - low]):
            # a displacement in a disassembled operand
            continue
        if in_comment:
            stated = in_prose(line, at - low, match.group(0))
        else:
            stated = written_as_address(code, at) or evidence.holds(rva, text, match.end())
        if not evidence.accepts(rva, match.group(1), line, stated):
            continue
        if stated and (added := ADDED.match(text, match.end())):
            rva += int(added.group(1), 16)
        # a comment behind code is about another number than the code's, so only its own text can label it
        own = text[max(low, spans[span][0]) : at] if in_comment else code[low:at]
        label = label_of(own, text[match.end() : high]) or (enclosing_label(code, at) if not in_comment else "")
        if label == "flat" or mixed and (label != "vr" or behind_another(own)):
            continue
        name = name_near(line, at - low, match.end() - low) if in_comment else declared_name(code, text, at)
        yield Sighting(rva, "comment" if in_comment else "code", name, path, text.count("\n", 0, at) + 1)


def behind_another(before: str) -> bool:
    """
    Whether a number only follows another in a list, such as `VR / 1.10.163: 0x1 / 0x2`, so a label is not its own.
    """
    return bool(re.search(r"0x[0-9A-Fa-f]{5,}[`\s]*[/,|][`\s]*$", before))


def enclosing_label(code: str, at: int) -> str:
    """
    The runtime label on the nearest block around a number, such as `kOffsetsVR{`; empty without one.
    """
    before, depth = code[max(0, at - 3000) : at], 0
    for match in reversed(list(re.finditer(r"[{}]", before))):
        depth += 1 if match.group(0) == "}" else -1
        if depth < 0:
            depth = 0
            head = re.split(r"[;{}]", before[: match.start()])[-1].strip()
            if label := label_of(head.rpartition("\n")[2]):
                return label
    return ""


def scan_doc(evidence: Evidence, path: str, text: str, mixed: bool = False) -> Iterator[Sighting]:
    """
    The VR addresses in an analysis doc. A table column whose header names another runtime or form IDs is left out.
    """
    header: list[str] = []
    for number, line in enumerate(text.splitlines(), 1):
        in_table = line.lstrip().startswith("|")
        if not in_table:
            header = []
        elif not header:
            header = line.strip().strip("|").split("|")
            continue
        for match in HEX.finditer(line):
            at, rva = match.start(), to_rva(match.group(1))
            cell_start = line.rfind("|", 0, at) + 1 if in_table else 0
            column = line.count("|", line.index("|") + 1, at) if in_table else 0
            title = header[column] if column < len(header) else ""
            stated = in_prose(line, at, match.group(0)) or bool(re.search(r"\bRVA|\bAddress|\bSite\b|VR offset", title))
            if re.search(r"[Ff]orm ?ID", title) or not evidence.accepts(rva, match.group(1), line, stated):
                continue
            label = label_of(line[cell_start:at], line[match.end() :]) or label_of(title)
            # a row about another runtime says so in its first cell
            row = label_of(line.strip().strip("|").split("|")[0]) if in_table else ""
            if "flat" in (label, "" if label else row) or mixed and (label != "vr" or behind_another(line[cell_start:at])):
                continue
            if re.search(r"\b[Rr][Ii][Pp]\s*[+-]\s*$", line[:at]):
                continue
            if added := ADDED.match(line, match.end()):
                rva += int(added.group(1), 16)
            yield Sighting(rva, "doc", name_near(line, at, match.end()), path, number)
