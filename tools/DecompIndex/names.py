"""Symbols and names: what a decorated symbol says, which names are placeholders, and what a name's origin note means."""

import ctypes
import functools
import re

PLACEHOLDER = re.compile(r"(?:FUN|DAT|PTR|LAB|SUB|sub|thunk|f4g|s)_1?[0-9a-fA-F]{8,}|_?14[0-9a-f]{7}\b|(?<![A-Za-z])Unk[0-9A-F]{5,}")
# the namespace f4_decomp puts each function in, and what the compiler calls an unnamed one
WRAPPER = re.compile(r"f4m_[0-9a-f]+::|`anonymous namespace'::|A0x[0-9a-f]+::")
KEYWORDS = re.compile(r"\b(?:class|struct|union|enum) | __ptr64|\b__cdecl ")
UNDNAME_COMPLETE, UNDNAME_NAME_ONLY = 0x0000, 0x1000

# an origin note's kind is that of the first of these it mentions
ORIGINS = (
    ("pdb", re.compile(r"PC_PDB_2019|symbol map|public symbol", re.I)),
    ("pdb155", re.compile(r"PDB 1\.10\.155|1\.10\.155", re.I)),
    ("community", re.compile(r"community|Buffout|CommonLib|F4SE", re.I)),
    ("rtti", re.compile(r"\bRTTI\b|\.\?A[VU]")),
    ("reasoned", re.compile(r"reasoned|name unknown|not known|invented|descriptive", re.I)),
)
KINDS = {
    "pdb": "marked as from debug symbols",
    "pdb155": "marked as from debug symbols of 1.10.155",
    "community": "marked as the modding community's",
    "rtti": "marked as from RTTI",
    "reasoned": "marked as made up from what the code does",
    "other": "with a note of another kind",
    "none": "without a note",
}
FROM_SYMBOLS = ("pdb", "pdb155")


@functools.cache
def dbghelp() -> object:
    """
    Windows' own reader of decorated names.
    """
    return ctypes.WinDLL("dbghelp")


def undecorate(symbol: str, flags: int = UNDNAME_NAME_ONLY) -> str:
    """
    A decorated symbol as C++ writes it, without the namespaces f4_decomp adds; one that isn't decorated as it is.
    """
    if not symbol.startswith("?"):
        return symbol
    buffer = ctypes.create_string_buffer(8192)
    size = dbghelp().UnDecorateSymbolName(symbol.encode(), buffer, len(buffer), flags)
    return WRAPPER.sub("", buffer.value.decode("latin1")) if size else symbol


def signature(symbol: str) -> str:
    """
    A decorated symbol with its result and parameters.
    """
    return re.sub(r"\s+", " ", KEYWORDS.sub("", undecorate(symbol, UNDNAME_COMPLETE))).strip()


def is_name(name: str) -> bool:
    """
    Whether a name says something: it is no placeholder made from an address.
    """
    return bool(re.search(r"[A-Za-z]{2}", name)) and not PLACEHOLDER.search(name)


def origin_kind(note: str) -> str:
    """
    The kind of an origin note, a key of KINDS.
    """
    found = [(match.start(), kind) for kind, pattern in ORIGINS if (match := pattern.search(note))]
    return min(found)[1] if found else "other" if note else "none"


def split(name: str) -> list[str]:
    """
    A qualified name's parts. A `::` inside template arguments or a parameter list doesn't separate.
    """
    parts, depth, start, i = [], 0, 0, 0
    while i < len(name):
        char = name[i]
        depth += (char in "<(") - (char in ">)" and depth > 0)
        if depth == 0 and name.startswith("::", i):
            parts.append(name[start:i])
            i += 1
            start = i + 1
        i += 1
    return [*parts, name[start:]]


def bare(name: str) -> str:
    """
    A qualified name's last part without its template arguments.
    """
    last = split(name)[-1]
    return last if last.startswith("operator") else last.partition("<")[0]
