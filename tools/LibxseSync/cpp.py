"""A small scope scanner for the CommonLib headers: classes, enums, members, virtuals, functions and size asserts.

It is not a C++ parser. It relies on both libraries being formatted by clang-format: it follows braces and
statements, and reads the offset and slot comments behind declarations. Types are kept as text.
"""

import re
from dataclasses import dataclass, field

# the namespaces left out of qualified names: both libraries put the game's types in RE
ROOT_NAMESPACES = ("RE",)

ATTRIBUTES = r"(?:(?:__declspec|alignas)\s*\((?:[^()]|\([^()]*\))*\)\s*|\[\[[^\]]*\]\]\s*)*"
NAMESPACE = re.compile(r"^(?:inline\s+)?namespace\b\s*([\w:]*)\s*$")
ENUM = re.compile(r"^(?:typedef\s+)?enum(\s+(?:class|struct))?\s+" + ATTRIBUTES + r"([A-Za-z_]\w*)?\s*(?::\s*([\w:\s]+))?$")
CLASS = re.compile(r"^(?:typedef\s+)?(class|struct|union)\b\s*" + ATTRIBUTES + r"([A-Za-z_]\w*(?:::\w+)*)?\s*(<.*>)?\s*(?:final\s*)?(?::(?!:)\s*(.*))?$", re.S)
LABEL = re.compile(r"^\s*(?:public|private|protected)\s*:(?!:)")
TEMPLATE = re.compile(r"^template\s*<")
FUNCTION_NAME = re.compile(r"((?:[A-Za-z_]\w*(?:<[^<>()]*>)?::)*(?:operator\s*(?:\(\s*\)|\[\s*\]|[^\s\w(]+|[\w:<>*&\s]+?)|~?[A-Za-z_]\w*))\s*$")
HEX_COMMENT = re.compile(r"^//\s*(?:0x)?([0-9A-Fa-f]{1,5})\b(?!\s*\.)")
SIZE_ASSERT = re.compile(r"^static_assert\s*\(\s*sizeof\s*\(\s*([\w:]+(?:<.*>)?)\s*\)\s*==\s*(0x[0-9A-Fa-f]+|\d+)\s*(?:,.*)?\)$", re.S)


@dataclass
class Member:
    """
    A data member: its type text, name, and the offset its comment gives (None without one).
    """

    type: str
    name: str
    offset: int | None
    line: int


@dataclass
class Function:
    """
    A function declaration or definition. `owner` is the qualified class, empty for a free function. `slot` is the
    vtable slot its comment gives, for a virtual. `body` is the source text of an inline or .cpp body, which starts
    on `body_line`.
    """

    owner: str
    name: str
    params: list[str]
    returns: str
    static: bool
    virtual: bool
    slot: int | None
    body: str | None
    file: str
    line: int
    namespace: str = ""
    body_line: int = 0

    def qualified(self) -> str:
        """
        The function's name with its class, or with its namespace when it is free.
        """
        scope = self.owner or self.namespace
        return f"{scope}::{self.name}" if scope else self.name


@dataclass
class Type:
    """
    A class, struct, union or enum definition. `kind` is the keyword as written, with `enum class` as one.
    """

    name: str
    kind: str
    file: str
    line: int
    bases: str = ""
    template: bool = False
    members: list[Member] = field(default_factory=list)
    constants: dict[str, str] = field(default_factory=dict)
    enumerators: dict[str, int | str] = field(default_factory=dict)
    text: str = ""


@dataclass
class Variable:
    """
    An inline or static variable outside a function, such as a hook site's constant: its qualified name and its lines.
    """

    name: str
    file: str
    line: int
    end: int


@dataclass
class Library:
    """
    Everything scanned from one library's files.
    """

    types: list[Type] = field(default_factory=list)
    functions: list[Function] = field(default_factory=list)
    variables: list[Variable] = field(default_factory=list)
    sizes: list[tuple[str, int, str, int]] = field(default_factory=list)


def blank(text: str) -> str:
    """
    The text with every character but line breaks replaced by a space, so positions and line numbers hold.
    """
    return re.sub(r"[^\n]", " ", text)


TOKENS = re.compile(r'//[^\n]*|/\*.*?\*/|R"(\w*)\(.*?\)\1"|"(?:\\.|[^"\\\n])*"|(?<![0-9A-Fa-f])\'(?:\\.|[^\'\\\n])+\'', re.S)
DIRECTIVE = re.compile(r"^[ \t]*#[ \t]*(\w+)(?:[^\n\\]|\\\n|\\.)*", re.M)


def strip_code(text: str) -> tuple[str, dict[int, str]]:
    """
    The text with comments and string contents blanked, and the last line comment of each line (1-based).
    """
    comments = {}

    def replace(match: re.Match) -> str:
        token = match.group(0)
        if token.startswith("//"):
            comments[text.count("\n", 0, match.start()) + 1] = token
            return blank(token)
        if token.startswith("/*"):
            return blank(token)
        return token[0] + blank(token[1:-1]) + token[-1]

    return TOKENS.sub(replace, text), comments


def split_top(text: str, angles: bool = True) -> list[str]:
    """
    The text split at commas outside any brackets. `angles` counts `<>` as brackets: right for parameters and
    template arguments, wrong for expressions with shifts.
    """
    opening, closing = ("([{<", ")]}>") if angles else ("([{", ")]}")
    parts, depth, start = [], 0, 0
    for i, char in enumerate(text):
        if char in opening:
            depth += 1
        elif char in closing and not (char == ">" and text[i - 1] == "-"):
            depth -= 1
        elif char == "," and depth <= 0:
            parts.append(text[start:i])
            start = i + 1
    parts.append(text[start:])
    return [part.strip() for part in parts if part.strip()]


def parse_enumerators(body: str) -> dict[str, int | str]:
    """
    An enum body's names with their values: an int where it can be computed, the expression's text otherwise.
    """
    values: dict[str, int | str] = {}
    following: int | None = 0
    for part in split_top(body, angles=False):
        name, _, expression = part.partition("=")
        name = re.sub(r"\[\[.*?\]\]", "", name).strip()
        if not re.fullmatch(r"[A-Za-z_]\w*", name):
            continue
        if expression.strip():
            value = evaluate(expression.strip(), values)
        else:
            value = following if following is not None else "?"
        values[name] = value
        following = value + 1 if isinstance(value, int) else None
    return values


def evaluate(expression: str, names: dict[str, int | str]) -> int | str:
    """
    An enumerator expression's value: integers, shifts, sums and earlier enumerators. The text when it has more.
    """
    text = re.sub(r"static_cast<(?:[^<>]|<[^<>]*>)*>\s*(?=\()|\bstd::u?int\d+_t\b\s*(?=[({])", "", expression)
    text = re.sub(r"\bBIT64\b", "1", text).replace("{", "(").replace("}", ")")
    text = re.sub(r"\b(0[xX][0-9A-Fa-f]+|\d+)[uUlL]+\b", r"\1", text)
    text = re.sub(r"\b0+(?=\d)", "0o", text)
    text = re.sub(r"\b(?:[A-Za-z_]\w*::)*([A-Za-z_]\w*)\b", lambda m: str(names.get(m.group(1), m.group(0))), text)
    if re.fullmatch(r"(?:0[xX][0-9A-Fa-f]+|0o[0-7]+|\d+|<<|>>|[-+*|&~()\s])+", text):
        try:
            # only digits and operators are left, see the pattern above
            return int(eval(text, {"__builtins__": {}}))
        except (SyntaxError, TypeError, ValueError):
            pass
    return " ".join(expression.split())


@dataclass
class Scope:
    """
    One open brace: what it is, its name, the type it defines, and where its body starts.
    """

    kind: str
    name: str
    start: int
    type: Type | None = None


class Scanner:
    """
    Scans one file into a Library. Both branches of a preprocessor conditional are read; each starts from the
    scopes that were open at its #if, so a brace opened in both branches counts once.
    """

    def __init__(self, library: Library, path: str, text: str):
        self.library = library
        self.path = path
        self.code, self.comments = strip_code(text)
        self.source = text
        self.scopes: list[Scope] = []
        self.conditionals: list[list[Scope]] = []
        self.lines = [0]
        for match in re.finditer("\n", text):
            self.lines.append(match.end())

    def line(self, position: int) -> int:
        """
        The 1-based line of a position.
        """
        low, high = 0, len(self.lines)
        while high - low > 1:
            middle = (low + high) // 2
            if self.lines[middle] <= position:
                low = middle
            else:
                high = middle
        return low + 1

    def number(self, position: int) -> int | None:
        """
        The offset or slot in the comment on the position's line, None without one.
        """
        match = HEX_COMMENT.match(self.comments.get(self.line(position), ""))
        return int(match.group(1), 16) if match else None

    def names(self, *kinds: str) -> str:
        """
        The open scopes of the given kinds joined by `::`, without the root namespaces.
        """
        parts = [scope.name for scope in self.scopes if scope.kind in kinds and scope.name]
        joined = "::".join(parts).split("::") if parts else []
        while joined and joined[0] in ROOT_NAMESPACES:
            joined = joined[1:]
        return "::".join(joined)

    def matching(self, position: int) -> int:
        """
        The position of the brace closing the one at `position`, or the end of the file.
        """
        depth = 0
        for match in re.compile(r"[{}]").finditer(self.code, position):
            depth += 1 if match.group(0) == "{" else -1
            if depth == 0:
                return match.start()
        return len(self.code) - 1

    def scan(self) -> None:
        """
        Walks the file's statements and braces and records what they declare.
        """
        position = start = parens = 0
        code = self.code
        directives = {match.start(): match for match in DIRECTIVE.finditer(code)}
        stops = re.compile(r"[{};()]|^[ \t]*#", re.M)
        while match := stops.search(code, position):
            at, token = match.start(), match.group(0)
            position = match.end()
            if token.strip() == "#":
                directive = directives[at]
                self.conditional(directive.group(1))
                # blanked in place, so a directive inside a statement doesn't end up in its text
                code = self.code = code[:at] + blank(directive.group(0)) + code[directive.end() :]
                position = directive.end()
                continue
            if token in "()":
                parens = max(0, parens + (1 if token == "(" else -1))
                continue
            if parens and token != "}":
                if token == "{":
                    position = self.matching(at) + 1
                continue
            if token == ";":
                self.statement(start, at)
                start = position
                continue
            if token == "}":
                if self.scopes:
                    self.close(self.scopes.pop(), at)
                start, parens = position, 0
                continue
            opened = self.open(start, at)
            if opened == "value":
                # a braced initializer: the statement goes on behind it
                position = self.matching(at) + 1
            elif opened == "body":
                position = start = self.matching(at) + 1
            else:
                start = position

    def conditional(self, directive: str) -> None:
        """
        Keeps the open scopes at an #if and returns to them at its #else and #elif.
        """
        if directive in ("if", "ifdef", "ifndef"):
            self.conditionals.append(list(self.scopes))
        elif directive in ("else", "elif", "elifdef", "elifndef") and self.conditionals:
            self.scopes = list(self.conditionals[-1])
        elif directive == "endif" and self.conditionals:
            self.conditionals.pop()

    def head(self, start: int, end: int) -> tuple[str, int, bool]:
        """
        A statement's text without access labels and its template clause, where it starts, and whether it has one.
        """
        while label := LABEL.match(self.code[start:end]):
            start += label.end()
        text = self.code[start:end]
        start += len(text) - len(text.lstrip())
        text = re.sub(r"^(?:\[\[(?:[^\[\]]|\[[^\[\]]*\])*\]\]\s*)+", lambda match: blank(match.group(0)), text).strip()
        template = False
        while TEMPLATE.match(text):
            template = True
            depth = 0
            for i, char in enumerate(text):
                depth += {"<": 1, ">": -1}.get(char, 0)
                if char == ">" and depth == 0:
                    break
            rest = text[i + 1 :]
            text = re.sub(r"^\s*requires\s*(?:\((?:[^()]|\([^()]*\))*\)|[\w:]+(?:<[^<>]*(?:<[^<>]*>[^<>]*)*>)?)", "", rest).strip()
        return text, start, template

    def open(self, start: int, at: int) -> str:
        """
        Opens the scope a `{` starts, or says it is a braced initializer ("value") or a function body ("body").
        """
        text, start, template = self.head(start, at)
        line = self.line(start)
        if match := NAMESPACE.match(text):
            self.scopes.append(Scope("namespace", match.group(1), at + 1))
            return "scope"
        if text == 'extern " "' or re.match(r'^extern\s+"\s*"$', text):
            self.scopes.append(Scope("extern", "", at + 1))
            return "scope"
        if match := ENUM.match(text):
            kind = "enum class" if match.group(1) else "enum"
            self.push_type(Type(self.qualify(match.group(2) or ""), kind, self.path, line), at)
            return "scope"
        if match := CLASS.match(text):
            name = (match.group(2) or "") + (match.group(3) or "")
            bases = " ".join((match.group(4) or "").split())
            self.push_type(Type(self.qualify(name), match.group(1), self.path, line, bases, template), at)
            return "scope"
        if "(" not in text or self.in_initializer_list(text):
            return "value"
        self.function(text, start, self.matching(at), self.source[at : self.matching(at) + 1], self.line(at))
        return "body"

    @staticmethod
    def in_initializer_list(text: str) -> bool:
        """
        Whether a `{` behind this text initializes a member in a constructor's initializer list, or is a default.
        """
        listed = re.search(r"\)\s*(?:noexcept(?:\([^()]*\))?\s*)?:(?!:)", text)
        if re.search(r"=\s*(?:[\w:<>]+\s*)?$", text) and not re.search(r"operator\s*\S*=\s*$", text):
            return True
        return bool(listed and re.search(r"[\w>]$", text) and not text.endswith((" const", "noexcept", "override")))

    def qualify(self, name: str) -> str:
        """
        The name with the open namespaces and types in front.
        """
        scope = self.names("namespace", "type")
        return f"{scope}::{name}" if scope and name else name or scope

    def push_type(self, defined: Type, at: int) -> None:
        """
        Records a type whose body starts at `at`. An unnamed one adds to its outer type's members.
        """
        outer = next((scope.type for scope in reversed(self.scopes) if scope.kind == "type"), None)
        own_name = defined.name if defined.name != (outer.name if outer else self.names("namespace")) else ""
        if own_name:
            self.library.types.append(defined)
            # a nested class defined outside its class (`class Outer::Inner`) keeps the outer name
            inside = own_name.removeprefix(f"{self.names('namespace', 'type')}::") if "<" not in own_name else own_name.rpartition("::")[2]
            self.scopes.append(Scope("type", inside, at + 1, defined))
        else:
            self.scopes.append(Scope("type", "", at + 1, outer if not defined.kind.startswith("enum") else defined))

    def close(self, scope: Scope, at: int) -> None:
        """
        Finishes a scope at its `}`: an enum's values are read from its whole body.
        """
        if scope.kind == "type" and scope.type:
            if scope.type.kind.startswith("enum"):
                scope.type.enumerators.update(parse_enumerators(self.code[scope.start : at]))
            if scope.name:
                scope.type.text = self.source[scope.start : at]

    def statement(self, start: int, at: int) -> None:
        """
        Records a statement ending in `;`: a size assert, a function declaration, a constant or a data member.
        """
        text, start, _ = self.head(start, at)
        if not text or re.match(r"(?:using|typedef|friend|extern|return)\b", text):
            return
        if text.startswith("static_assert"):
            if match := SIZE_ASSERT.match(text):
                self.library.sizes.append((match.group(1), int(match.group(2), 0), self.path, self.line(start)))
            return
        if re.match(r"^(?:class|struct|enum|union)\b[^(){}]*$", text) and not re.search(r"\s\w+\s+[*&]*\w+$", text):
            return
        before = re.split(r"(?<![=!<>])=(?!=)|\{", text, maxsplit=1)[0]
        if "(" in before and not re.search(r"\(\s*\*", before) or re.search(r"\boperator\b", text):
            self.function(text, start, at, None)
            return
        if match := re.match(r"^(?:inline|static)\s.*?\b([A-Za-z_]\w*)\s*(?:\[[^\]]*\]\s*)?$", before, re.S):
            self.library.variables.append(Variable(self.qualify(match.group(1)), self.path, self.line(start), self.line(at)))
        owner = next((scope.type for scope in reversed(self.scopes) if scope.kind == "type"), None)
        if owner is None or owner.kind.startswith("enum"):
            return
        line = self.line(start)
        if match := re.match(r"^(?:inline\s+)?static\s+constexpr\s+(?:inline\s+)?.*?\b([A-Za-z_]\w*)\s*(?:\{(.*)\}|=(.*))$", text, re.S):
            span = self.source[start : at].partition(match.group(1))[2]
            owner.constants[match.group(1)] = " ".join(span.strip(" \n\t={}").split())
            return
        if re.match(r"^(?:inline\s+)?static\b", text):
            return
        declared = re.split(r"\{|=(?!=)", text, maxsplit=1)[0].strip()
        match = re.match(r"^(.*?[\s*&>])\(?\s*\**\s*([A-Za-z_]\w*)\s*(?:\)\s*\(.*\))?((?:\[[^\]]*\])*)\s*(?::\s*\d+)?$", declared, re.S)
        if match:
            owner.members.append(Member(" ".join((match.group(1) + match.group(3)).split()), match.group(2), self.number(at), line))

    def function(self, text: str, start: int, end: int, body: str | None, body_line: int = 0) -> None:
        """
        Records a function from its head: name, parameters, return type, and the slot comment for a virtual.
        """
        opening = self.parameters_at(text)
        if opening is None:
            return
        name_match = FUNCTION_NAME.search(text[:opening])
        if not name_match:
            return
        depth = 0
        for closing in range(opening, len(text)):
            depth += {"(": 1, ")": -1}.get(text[closing], 0)
            if depth == 0:
                break
        name = re.sub(r"\s+", " ", name_match.group(1)).strip()
        if re.fullmatch(r"[A-Z][A-Z0-9]*_[A-Z0-9_]+", name) and not text[: name_match.start()].strip():
            # a macro's use, such as F4_HEAP_REDEFINE_NEW
            return
        if body is None and text[closing + 1 :].lstrip().startswith("->") and not text[: name_match.start()].strip():
            # a deduction guide
            return
        returns = " ".join(re.sub(r"\[\[[^\]]*\]\]", "", text[: name_match.start()]).split())
        params = [" ".join(param.split()) for param in split_top(text[opening + 1 : closing]) if param != "void"]
        owner = self.names("namespace", "type") if any(scope.kind == "type" for scope in self.scopes) else ""
        namespace = self.names("namespace")
        if "::" in name and "operator" not in name.rpartition("::")[0]:
            scope, _, name = name.rpartition("::")
            scope = re.sub(r"^(?:RE::)+", "", scope)
            owner = owner or (f"{namespace}::{scope}" if namespace and not scope.startswith(namespace) else scope)
        virtual = bool(re.search(r"\bvirtual\b", returns)) or bool(re.search(r"\boverride\b|\bfinal\b", text[closing:]))
        static = bool(re.search(r"\bstatic\b", returns))
        returns = re.sub(r"\b(?:virtual|static|inline|constexpr|explicit|friend|extern)\b\s*", "", returns).strip()
        slot = self.number(end) if virtual else None
        line = self.line(start)
        self.library.functions.append(
            Function(owner, name, params, returns, static, virtual, slot, body, self.path, line, namespace, body_line)
        )

    @staticmethod
    def parameters_at(text: str) -> int | None:
        """
        Where the parameter list opens: the first `(` outside angle brackets behind a name, past `operator()`.
        """
        depth = 0
        call = re.search(r"\boperator\s*\(\s*\)\s*(?=\()", text)
        for i in range(call.end() if call else 0, len(text)):
            char = text[i]
            if char == "<" and not re.search(r"operator\s*<*$", text[:i]):
                depth += 1
            elif char == ">" and text[i - 1] != "-" and not re.search(r"operator\s*[<>=-]*$", text[:i]):
                depth = max(0, depth - 1)
            elif char == "(" and depth == 0:
                if re.search(r"(?:__declspec|alignas|noexcept|requires|decltype)\s*$", text[:i]):
                    continue
                return i
        return None


def scan_library(files: dict[str, str]) -> Library:
    """
    Every file of a library scanned into one Library, in path order.
    """
    library = Library()
    for path, text in sorted(files.items()):
        Scanner(library, path, text).scan()
    return library


def normalize(text: str) -> str:
    """
    A declaration's text for hashing: no comments, and single spaces, so formatting alone doesn't change it.
    """
    code = TOKENS.sub(lambda m: "" if m.group(0).startswith(("//", "/*")) else m.group(0), text)
    return " ".join(code.split())
