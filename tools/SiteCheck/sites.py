"""Reads every hook and patch site FO4-CommonLib declares, and names each declaration it can't read."""

import re
from dataclasses import dataclass, field

from tools.LibxseSync import cpp

# the values of a VariantID, VariantOffset, VariantBytes or RelocationID in the order they are written
WRITTEN = ("og", "ng", "vr", "ae")
FLAT = ("og", "ng", "ae")
KINDS = {"CallSite": "call", "PatchSite": "patch"}

KIND = re.compile(rf"\b(?:{'|'.join(KINDS)})\b")
DEFINITION = re.compile(rf"\bstruct\s+(?:{'|'.join(KINDS)})\s*\{{")
# what code may say about the types beside declaring a site: a name for the type, and a helper from one site to another
OTHER_USE = re.compile(rf"\busing\s+[\w:]*::(?:{'|'.join(KINDS)})\s*;|\bconsteval\s+(\w+)\s+\w+\(\1\s+\w+\)")
# another name for a site: `inline constexpr CallSite Tick = detail::OnFlat(HookSites::Main);`
ALIAS = re.compile(rf"\b({'|'.join(KINDS)})\s+(\w+)\s*=\s*(?:[\w:]+\((HookSites::\w+)\)|(\w+))\s*;")
CONSTANT = re.compile(r"\bconstexpr\s+(?:const\s+)?([\w:]+)\s+(\w+)\s*(\[\s*\]\s*)?(?==|\{)")
BYTES = re.compile(r"\bconstexpr\s+(?:const\s+)?(?:std::)?uint8_t\s+(\w+)\s*\[\s*\d*\s*\]\s*(?:=\s*)?\{([^{}]*)\}", re.S)
NAMESPACE = re.compile(r"\bnamespace\s+([\w:]+)")
VALUES = re.compile(r"REL::(VariantID|RelocationID|VariantOffset|VariantBytes)\s*[({](.*)[)}]", re.S)
NUMBER = re.compile(r"0[xX][0-9A-Fa-f]+|[1-9]\d*|0")
TEXT = re.compile(r'(?:"[^"\\\n]*"\s*)+')
HEX = re.compile(r"(?:[0-9A-Fa-f]{2}(?: [0-9A-Fa-f]{2})*)?")
LETTER = re.compile(r"'(?:\\(.)|([^\\']))'")
ESCAPES = {"0": 0, "n": 10, "r": 13, "t": 9, "\\": 92, "'": 39, '"': 34}


class Unreadable(Exception):
    """
    A declaration that isn't written in a way this file knows. The message says what about it.
    """


@dataclass
class Site:
    """
    One declaration. Each table is by runtime and has the runtimes the declaration names, also one it says has no site
    (`function` 0). `function` and `target` are Address Library IDs, on VR addresses. `target` is a call site's,
    `expected` a patch site's. `back` is how far before the site `padding` bytes of int3 start.
    """

    name: str
    kind: str
    file: str
    line: int
    function: dict[str, int]
    offset: dict[str, int]
    target: dict[str, int] = field(default_factory=dict)
    expected: dict[str, bytes] = field(default_factory=dict)
    padding: int = 0
    back: dict[str, int] = field(default_factory=dict)


@dataclass
class Found:
    """
    What the headers declare: the sites, the other names some have, and each place that mentions one and can't be read,
    with the reason.
    """

    sites: list[Site] = field(default_factory=list)
    aliases: list[tuple[str, int, str, str, str]] = field(default_factory=list)
    unread: list[tuple[str, int, str]] = field(default_factory=list)


def without_comments(text: str) -> str:
    """
    The text with its comments blanked and its strings kept, so positions hold.
    """
    return cpp.TOKENS.sub(lambda match: cpp.blank(match.group(0)) if match.group(0).startswith("/") else match.group(0), text)


def number(text: str) -> int:
    """
    A whole number as the headers write one.
    """
    if not NUMBER.fullmatch(text):
        raise Unreadable(f"`{text}` is not a number")
    return int(text, 0)


def hex_text(text: str) -> bytes:
    """
    The bytes of a VariantBytes argument, one string literal or several in a row.
    """
    if not TEXT.fullmatch(text):
        raise Unreadable(f"`{text}` is not a string")
    joined = "".join(re.findall(r'"([^"]*)"', text))
    if not HEX.fullmatch(joined):
        raise Unreadable(f'"{joined}" is not bytes')
    return bytes.fromhex(joined)


def by_runtime(text: str, *types: str) -> dict:
    """
    What a `REL::Variant...(...)` of one of the given types says for each runtime. A missing fourth value is the
    second, as in REL. A RelocationID says nothing about VR: only FlatHookSites has them, whose sites are 0 there.
    """
    match = VALUES.fullmatch(text)
    if not match or match.group(1) not in types:
        raise Unreadable(f"`{text}` is not a REL::{' or REL::'.join(types)}")
    form, parts = match.group(1), cpp.split_top(match.group(2), angles=False)
    if len(parts) not in ((2, 3, 4) if form == "RelocationID" else (3, 4)):
        raise Unreadable(f"`{text}` has {len(parts)} values")
    values = [hex_text(part) if form == "VariantBytes" else number(part) for part in parts]
    found = dict(zip(WRITTEN, values)) | {"ae": values[3] if len(values) > 3 else values[1]}
    if form == "RelocationID":
        found.pop("vr", None)
    return found


def byte_arrays(text: str) -> dict[str, bytes]:
    """
    The std::uint8_t arrays of a header by name: what VRHookSites' and FlatHookSites' patch sites expect.
    """
    found = {}
    for name, body in BYTES.findall(text):
        values = []
        for part in cpp.split_top(body, angles=False):
            letter = LETTER.fullmatch(part)
            if letter and (letter.group(2) or letter.group(1) in ESCAPES):
                values.append(ord(letter.group(2)) if letter.group(2) else ESCAPES[letter.group(1)])
            elif NUMBER.fullmatch(part) and int(part, 0) < 0x100:
                values.append(int(part, 0))
            else:
                break
        else:
            found[name] = bytes(values)
    return found


def read_site(kind: str, arguments: list[str], arrays: dict[str, bytes]) -> dict:
    """
    A site's fields from its initializer. Its three shapes differ in what the first value is: a VariantID in
    HookSites, a RelocationID in FlatHookSites, and VR's address alone in VRHookSites.
    """
    if not arguments:
        raise Unreadable("it has no values")
    on_vr = not arguments[0].startswith("REL::")
    rest = arguments[1:]
    if on_vr:
        fields = {"function": {"vr": number(arguments[0])}, "offset": {"vr": 0}}
    else:
        fields = {"function": by_runtime(arguments[0], "VariantID", "RelocationID")}
        if not rest:
            raise Unreadable("it has no offset")
        offsets = by_runtime(rest.pop(0), "VariantOffset")
        fields["offset"] = {name: offsets[name] for name in fields["function"]}
    if not rest:
        raise Unreadable("it doesn't say what is there")
    there = rest.pop(0)
    if kind == "CallSite":
        fields["target"] = {"vr": number(there)} if on_vr else by_runtime(there, "VariantID", "RelocationID")
        if set(fields["target"]) != set(fields["function"]):
            raise Unreadable("its function and its callee name different games")
    elif there.startswith("REL::"):
        fields["expected"] = by_runtime(there, "VariantBytes")
    else:
        name = there.rpartition("::")[2]
        if name not in arrays:
            raise Unreadable(f"`{there}` is no array of bytes in this header")
        fields["expected"] = dict.fromkeys(fields["function"], arrays[name])
    if kind == "PatchSite" and rest:
        fields["padding"] = number(rest.pop(0))
        fields["back"] = {"vr": fields["padding"]} if on_vr else by_runtime(rest.pop(0), "VariantOffset") if rest else {}
    if rest:
        raise Unreadable(f"nothing is known about `{rest[0]}`")
    return fields


def closing(code: str, start: int) -> int:
    """
    Where the brace that closes the one at `start` is, the end of the text without one.
    """
    depth = 0
    for i in range(start, len(code)):
        depth += (code[i] == "{") - (code[i] == "}")
        if depth == 0:
            return i
    return len(code)


def initializer(code: str, text: str, start: int) -> str | None:
    """
    The text between the brace at `start` and the one that closes it, when that ends the declaration. The braces are
    counted in `code`, which is the same text without its strings.
    """
    end = closing(code, start)
    return text[start + 1 : end] if re.match(r"\s*;", code[end + 1 : end + 100]) else None


def read(files: dict[str, str]) -> Found:
    """
    The sites of all files. Every mention of a site's type in code has to be in its definition, one of OTHER_USE, or a
    declaration that is read here, and in a header that defines one every constant has to be a site or an array of
    bytes: anything else is `unread`, so a site written another way, or of a new kind, is reported and never passed over.
    """
    found = Found()
    for file, source in files.items():
        text = without_comments(source)
        code = cpp.strip_code(source)[0]
        if not KIND.search(code):
            continue
        arrays = byte_arrays(text)
        definitions = [(match.start(), closing(code, match.end() - 1)) for match in DEFINITION.finditer(code)]
        known = definitions + [match.span() for match in OTHER_USE.finditer(code)]
        for mention in KIND.finditer(code):
            line = code.count("\n", 0, mention.start()) + 1
            if any(low <= mention.start() < high for low, high in known):
                continue
            if alias := ALIAS.match(code, mention.start()):
                kind, name, converted, same = alias.groups()
                found.aliases.append((file, line, kind, name, converted or f"HookSites::{same}"))
                continue
            declared = re.match(r"\w+\s+(\w+)\s*(?=\{)", code[mention.start() :])
            body = initializer(code, text, mention.start() + declared.end()) if declared else None
            if body is None:
                found.unread.append((file, line, f"`{source.splitlines()[line - 1].strip()}` is no declaration this tool knows"))
                continue
            scopes = NAMESPACE.findall(code, 0, mention.start())
            scope = next((name for name in reversed(scopes) if name.endswith("HookSites")), scopes[-1] if scopes else "")
            name = f"{scope.removeprefix('RE::')}::{declared.group(1)}"
            try:
                fields = read_site(mention.group(0), cpp.split_top(body, angles=False), arrays)
                found.sites.append(Site(name, KINDS[mention.group(0)], file, line, **fields))
            except Unreadable as problem:
                found.unread.append((file, line, f"{name}: {problem}"))
        for constant in CONSTANT.finditer(code) if definitions else ():
            if constant.group(1).rpartition("::")[2] not in KINDS and constant.group(2) not in arrays:
                line = code.count("\n", 0, constant.start()) + 1
                found.unread.append((file, line, f"{constant.group(2)}: a {constant.group(1)} is neither a site nor bytes this tool can read"))
    declared = {(site.name, site.kind) for site in found.sites}
    for file, line, kind, name, of in found.aliases:
        if (of, KINDS[kind]) not in declared:
            found.unread.append((file, line, f"{name}: {of} is no {kind} that was read"))
    return found
