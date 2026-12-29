"""What a declaration says of a result or an argument: nothing, a flag, a number of so many bytes, a pointer or a float."""

import re
from dataclasses import dataclass

from tools.LibxseSync.compare import Side
from tools.VRLayoutCheck import signature
from tools.VRLayoutCheck.headers import Declared

NUMBERS = {
    "char": 1, "signed char": 1, "unsigned char": 1, "int8_t": 1, "uint8_t": 1, "byte": 1, "short": 2, "unsigned short": 2, "int16_t": 2, "uint16_t": 2, "wchar_t": 2, "char16_t": 2,
    "int": 4, "unsigned": 4, "unsigned int": 4, "signed": 4, "long": 4, "unsigned long": 4, "int32_t": 4, "uint32_t": 4, "BOOL": 4, "DWORD": 4, "HRESULT": 4, "UINT": 4,
    "long long": 8, "unsigned long long": 8, "int64_t": 8, "uint64_t": 8, "size_t": 8, "intptr_t": 8, "uintptr_t": 8, "ptrdiff_t": 8,
}
UNDERLYING = re.compile(r"\benum\s+(?:class\s+|struct\s+)?(\w+)\s*(?::\s*(?!:)([\w:\s]+?))?\s*(?:\{|;|$)")


@dataclass(frozen=True)
class Shape:
    """
    How the compiler passes or returns a type: `kind` is void, bool, number, enum, pointer, float, class or unknown, and
    `width` its bytes. `target` is the class a pointer points at, or the class itself, by its name without RE.
    """

    kind: str
    width: int = 0
    target: str = ""

    @property
    def is_whole(self) -> bool:
        """
        Whether it is a plain value in an integer register.
        """
        return self.kind in ("bool", "number", "enum", "pointer")


class Types:
    """
    A library's types as its declarations name them, for one runtime's layouts.
    """

    def __init__(self, side: Side, layouts: dict[str, Declared]):
        self.layouts = layouts
        self.passing = signature.read_passing(side, layouts)
        self.enums: dict[str, int] = {}
        for text in side.tree.files.values():
            for line in text.splitlines():
                if "enum" in line and (match := UNDERLYING.search(line.partition("//")[0])):
                    width = self.number(match.group(2) or "int")
                    # two enums of one name and different widths are not told apart
                    self.enums[match.group(1)] = width if self.enums.get(match.group(1), width) == width else 0

    @staticmethod
    def number(text: str) -> int:
        """
        The bytes of a plain number's type, 0 for another type.
        """
        return NUMBERS.get(re.sub(r"\bstd::|\bREX::W32::", "", " ".join(text.split())), 0)

    def shape(self, text: str, scope: str = "") -> Shape:
        """
        What a declared type is, aliases followed. `scope` is the class or namespace it is named in.
        """
        text = re.sub(r"\[\[[^\]]*\]\]|\b(?:inline|constexpr|volatile|class|struct|enum|typename|static|virtual|extern)\b", " ", text)
        text = " ".join(text.split())
        for _ in range(5):
            if text.endswith(("*", "&", "* const")) or "(*" in text or text.endswith("]"):
                inner = re.sub(r"^const\s+|\s*(?:const)?\s*[*&]+\s*(?:const)?$|\s+const$", "", text).strip()
                return Shape("pointer", 8, "" if re.search(r"[*&(\[]", inner) else self.name(inner, scope))
            text = re.sub(r"^const\s+|\s+const$", "", text)
            if text in ("void", ""):
                return Shape("void")
            if text == "bool":
                return Shape("bool", 1)
            if text in ("float", "double"):
                return Shape("float", 4 if text == "float" else 8)
            if width := self.number(text):
                return Shape("number", width)
            if re.search(r"(?:_t|Func\w*|Callback\w*|Fn)$", text) and text.rpartition("::")[2] not in self.passing.aliases:
                return Shape("unknown")
            if text in ("HWND", "HANDLE", "HMODULE", "HINSTANCE"):
                return Shape("pointer", 8)
            bare = signature.bare(text)
            if match := re.match(r"^(?:REX::)?(?:T?EnumSet|TEnum)<\s*([\w:]+)\s*(?:,\s*([\w:]+))?\s*>$", text):
                width = self.number(match.group(2) or "") or self.enums.get(match.group(1).rpartition("::")[2], 0)
                return Shape("class", width)
            name = self.name(text, scope)
            if name in self.layouts:
                return Shape("class", self.layouts[name].size, name)
            if bare in self.enums:
                return Shape("enum", self.enums[bare]) if self.enums[bare] else Shape("unknown")
            if bare not in self.passing.aliases:
                sizes = self.passing.sizes.get(bare, set())
                return Shape("class", next(iter(sizes))) if len(sizes) == 1 else Shape("unknown")
            text = self.passing.aliases[bare]
        return Shape("unknown")

    def name(self, text: str, scope: str = "") -> str:
        """
        A class's name as the layouts have it, looked for from the innermost scope outward.
        """
        bare = re.sub(r"\bRE::", "", re.sub(r"^const\s+|\s+const$", "", text)).strip()
        while scope:
            if f"{scope}::{bare}" in self.layouts:
                return f"{scope}::{bare}"
            scope = scope.rpartition("::")[0]
        return bare

    def is_plain(self, name: str) -> bool:
        """
        Whether a class has a known size and nothing virtual, in it or in a base: with a virtual function, an argument is
        often of a derived class.
        """
        layout = self.layouts.get(name)
        return bool(layout) and layout.size > 1 and not layout.tables and all(base not in self.layouts or not self.layouts[base].tables for base, _ in layout.bases)

    def parameter(self, text: str, scope: str = "") -> Shape:
        """
        What a parameter is, given with its name and default value.
        """
        text = text.split("=", 1)[0].strip()
        if "(*" in text:
            return Shape("pointer", 8)
        text = re.sub(r"(?<=[\w>*&\s])\b[A-Za-z_]\w*\s*(\[[^\]]*\])?$", r"\1", text).strip() if re.search(r"[\s*&]\w+\s*(?:\[[^\]]*\])?$", text) else text
        return self.shape(text, scope)
