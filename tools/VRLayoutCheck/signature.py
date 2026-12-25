"""What a function's code, and the game's own calls of it, say of its signature: the arguments it reads, and what it
returns. It narrows the manual read of plan §5.4; it doesn't replace it."""

import re
from dataclasses import dataclass, field, replace

from tools.IDMatch.exes import Exe
from tools.LibxseSync import cpp
from tools.LibxseSync.compare import Relocation, Side, relocations
from tools.VRLayoutCheck import accepted
from tools.VRLayoutCheck.callers import Calls
from tools.VRLayoutCheck.flow import Flow, follow
from tools.VRLayoutCheck.headers import Declared

INTEGERS = ("rcx", "rdx", "r8", "r9")
FLOATS = ("xmm0", "xmm1", "xmm2", "xmm3")
# a leaf function neither the unwind data nor the Address Library lists is followed this far at most
LEAF = 0x1000
# where the fifth argument is on the stack at entry
FIRST_ON_STACK = 0x28
RELOCATED = re.compile(r"Relocation<\s*(\w+)\s*\*?\s*>\s+(\w+)\s*[{(]")
# a parameter's type without its name
PARAMETER = re.compile(r"^(?:const\s+)?((?:[\w:]|<.*>)+)(?:\s+const)?(?:\s+\w+)?$")
ALIAS = re.compile(r"\busing\s+(\w+)\s*=\s*([\w:]+(?:<[^;]*>)?)\s*;")
# a plain value as wide as a pointer may be one
WIDE = re.compile(r"64|ptr|size_t")
SCALAR = re.compile(r"^(?:const\s+)?(?:std::)?(?:void|bool|char|float|double|u?int(?:8|16|32|64|ptr)?(?:_t)?|size_t|long|short|unsigned|signed)\b(?!\s*\w*::)")


@dataclass
class Signature:
    """
    One relocation's declaration beside the code at its address. `taken` is where the function's callers read the result.
    """

    name: str
    where: str
    rva: int
    declared: list[str]
    read: dict[str, int] = field(default_factory=dict)
    handed: set[str] = field(default_factory=set)
    stack: list[int] = field(default_factory=list)
    returns: str = ""
    result: str = ""
    taken: tuple[str, int] | None = None
    problems: list[str] = field(default_factory=list)
    looks: list[str] = field(default_factory=list)
    reason: str = ""


def is_member(function: cpp.Function) -> bool:
    """
    Whether a function takes `this`.
    """
    return bool(function.owner) and not function.static


def places(function: cpp.Function, buffer: bool) -> list[str]:
    """
    Where the calling convention puts a declaration's arguments, `this` first: a register, or `stack+0x28` on. With a
    buffer, the address the result is written to is among them, behind `this`.
    """
    kinds = ["pointer"] * (is_member(function) + buffer)
    kinds += ["float" if re.match(r"^(?:const\s+)?(?:float|double)\b(?!.*[*&])", param) else "other" for param in function.params]
    return [(FLOATS[i] if kind == "float" else INTEGERS[i]) if i < 4 else f"stack+{FIRST_ON_STACK + (i - 4) * 8:#x}" for i, kind in enumerate(kinds)]


def called_as(function: cpp.Function, alias: str = "func_t") -> cpp.Function:
    """
    The declaration the address is called with: the `func_t` (or another alias) a function's body spells out, `this`
    among its parameters, or the function's own.
    """
    spelled = re.search(rf"using\s+{alias}\s*=\s*([^;]+);", function.body or "")
    if not spelled or "decltype" in spelled.group(1):
        return function
    shape = re.match(r"^(.*?)\s*(?:\(\s*([\w:]*)\s*\*\s*\)\s*)?\((.*)\)\s*(?:const)?$", " ".join(spelled.group(1).split()))
    if not shape:
        return function
    member = bool(shape.group(2))
    params = [param for param in cpp.split_top(shape.group(3)) if param != "void"]
    return replace(function, params=params, returns=shape.group(1), static=not member)


def by_value(returns: str, types: dict[str, Declared], enums: set[str]) -> int | None:
    """
    The size of a class a function returns by value, 0 for a type that isn't known, such as an alias, and None when it
    returns a plain value, an enum or a pointer. `enums` has the names of the library's enums without their scope.
    """
    text = returns.replace("[[nodiscard]]", "").strip()
    if not text or text.endswith(("*", "&")) or SCALAR.match(text):
        return None
    name = re.sub(r"^(?:const\s+)?(?:RE::)?", "", text)
    if name in types:
        return types[name].size
    return None if name.rpartition("::")[2] in enums else 0


@dataclass
class Passing:
    """
    How the compiler passes a library's classes by value: `copied` has the ones with a copy constructor of their own, whose
    copy's address is passed. Any other class of 1, 2, 4 or 8 bytes is in the register itself, whatever its destructor does.
    """

    copied: set[str]
    aliases: dict[str, str]
    sizes: dict[str, set[int]]

    def in_register(self, param: str) -> bool:
        """
        Whether a parameter is passed as a value in its register, which then can't be an address. A plain value of 8 bytes,
        which may be a pointer's, isn't, nor is a type that isn't known.
        """
        text = re.sub(r"\[\[[^\]]*\]\]", "", param.split("=", 1)[0]).strip()
        for _ in range(4):
            shape = PARAMETER.match(text)
            if not shape or re.search(r"[*&]", text):
                return False
            if SCALAR.match(text):
                return not WIDE.search(shape.group(1))
            name = bare(shape.group(1))
            if name not in self.aliases:
                sizes = self.sizes.get(name, set())
                return bool(sizes) and sizes <= {1, 2, 4, 8} and name not in self.copied
            text = self.aliases[name]
        return False


def bare(name: str) -> str:
    """
    A type's name without its scope and template arguments.
    """
    return re.sub(r"<.*", "", name).rpartition("::")[2]


def read_passing(side: Side, types: dict[str, Declared]) -> Passing:
    """
    Which of a library's classes have a copy constructor that isn't defaulted, themselves or through a base or a member.
    """
    copied, holds = set(), {}
    for function in side.library.functions:
        name = bare(function.owner)
        if name and function.name == name and len(function.params) == 1 and re.match(rf"^const\s+(?:volatile\s+)?{name}(?:<[^>]*>)?\s*&", function.params[0]):
            if function.body is not None:
                copied.add(name)
    for name, found in side.types.items():
        inside = [re.sub(r"^\s*(?:(?:public|protected|private|virtual)\s+)*", "", base) for base in cpp.split_top(found.bases or "")]
        inside += [member.type for member in found.members if not member.type.endswith(("*", "&"))]
        holds[bare(name)] = {bare(text.removeprefix("const ").strip()) for text in inside if text}
    while more := {name for name, inside in holds.items() if name not in copied and inside & copied}:
        copied |= more
    sizes: dict[str, set[int]] = {}
    for name, declared in types.items():
        sizes.setdefault(bare(name), set()).add(declared.size)
    aliases = {name: target for text in side.tree.files.values() for name, target in ALIAS.findall(text)}
    # a class that shares its name with an alias is the class
    return Passing(copied, {name: target for name, target in aliases.items() if name not in sizes and name != bare(target)}, sizes)


def follows(flows: dict[int, Flow], flow: Flow, argument: int, hops: int = 0) -> bool:
    """
    Whether a function uses an argument as an address, itself or in a function it hands the argument to.
    """
    if any(access[0] == argument for access in flow.accesses):
        return True
    if hops > 3:
        return False
    handed = {(callee, INTEGERS.index(register)) for callee, _, known in flow.calls for register, value in known.items() if value == ("p", argument, 0)}
    return any(callee in flows and follows(flows, flows[callee], number, hops + 1) for callee, number in handed)


def given(flow: Flow, flows: dict[int, Flow], hops: int = 0) -> set[int]:
    """
    The arguments whose address a function returns, itself or through a function whose result it hands back.
    """
    found = set(flow.gives)
    for callee, index, known in flow.calls:
        if index in flow.passes and callee in flows and hops < 3:
            held = (known.get(INTEGERS[number]) for number in given(flows[callee], flows, hops + 1))
            found |= {value[1] for value in held if value and value[0] == "p" and value[2] == 0}
    return found


def read_signature(function: cpp.Function, where: str, rva: int, flows: dict[int, Flow], types: dict[str, Declared], enums: set[str], calls: Calls | None = None, passing: Passing | None = None) -> Signature:
    """
    Compares one declaration with the code, and with the game's calls of it when they are given. A function that only
    jumps to another is read there. `passing` says which arguments are values, which the code can't use as an address.
    """
    function = called_as(function)
    found = Signature(function.qualified(), where, rva, places(function, False), result=function.returns)
    flow, hops = flows.get(rva), 0
    while flow and flow.tail and not flow.uses and len(flow.calls) == 1 and flow.calls[0][0] in flows and hops < 3:
        # of what the target reads, an argument it was given an own value for on the way isn't the function's
        target, passed = flows[flow.calls[0][0]], flow.hands
        flow, hops = replace(target, uses={name: width for name, width in target.uses.items() if name in passed}, hands=target.hands & passed), hops + 1
    if flow is None:
        found.looks.append("no function there")
        return found
    found.read, found.handed, found.stack, found.returns = flow.uses, flow.hands, flow.stack, flow.returns
    found.taken = calls.reads() if calls else None
    size = by_value(function.returns, types, enums)
    # a member function returns every class through a buffer, another one only a class of an odd size or not trivial
    member, hidden = is_member(function), "rdx" if is_member(function) else "rcx"
    through = False
    filled = size is not None and INTEGERS.index(hidden) in given(flow, flows)
    if filled and not member and size in (0, 1, 2, 4, 8):
        found.looks.append(f"returns its value through a hidden buffer in {hidden}: right if the class isn't trivial")
    elif through := bool(size) and (member or size not in (1, 2, 4, 8)) and not filled:
        found.looks.append(f"declared to return a {size}-byte class, and doesn't return the hidden buffer in {hidden}")
    found.declared = places(function, filled or through)
    # a type that isn't known may still take a buffer the code wasn't seen to return
    loose = size is not None and not filled and not through
    count = len(found.declared)
    # a function with `...` or a parameter pack takes any number of arguments
    variadic = any("..." in param for param in function.params)
    for i, (integer, number) in enumerate(zip(INTEGERS, FLOATS)):
        if i >= count + loose and not variadic and (integer in flow.uses or number in flow.uses):
            found.problems.append(f"reads {integer if integer in flow.uses else number}, argument {i + 1}, and {count} are declared")
        elif i < count and not loose:
            wanted, other = (number, integer) if found.declared[i] == number else (integer, number)
            if other in flow.uses and wanted not in flow.uses:
                found.problems.append(f"reads argument {i + 1} from {other}, and {wanted} is declared")
    beyond = [offset for offset in flow.stack if offset >= FIRST_ON_STACK + max(0, count + loose - 4) * 8]
    if beyond and not variadic:
        found.problems.append(f"reads the stack at {', '.join(hex(offset) for offset in sorted(beyond))}, and {count} arguments are declared")
    # a class with a copy constructor in the game and none here: the game passes the address of a copy, this the value
    for param, at in zip(function.params, found.declared[len(found.declared) - len(function.params) :]) if passing and not loose else ():
        if at in INTEGERS and passing.in_register(param) and follows(flows, flow, INTEGERS.index(at)):
            found.problems.append(f"uses {at} as an address, and `{param}` is passed by value")
    # an argument the game's own callers pass is one the function has and ignores
    unread = [place for place in found.declared if not place.startswith("stack") and place not in flow.uses and place not in flow.hands]
    if unread := [place for place in unread if not (calls and calls.fills(place))]:
        found.looks.append(f"doesn't read {', '.join(unread)}" + ("" if calls is None or not calls.count else ", and its callers don't fill it in"))
    found.looks += results_of(function, flow, size, found)
    return found


def results_of(function: cpp.Function, flow: Flow, size: int | None, found: Signature) -> list[str]:
    """
    What the result registers, and what the callers read of them, have against the declared type of the result.
    """
    left = {name: {kind for register, kind in flow.results if register == name} for name in ("rax", "xmm0")}
    register, width = found.taken or ("", 0)
    if re.match(r"^(?:const\s+)?(?:float|double)$", function.returns):
        if register == "rax":
            return ["declared to return a float, and its callers read rax"]
        if left["xmm0"] == {"none"} and "xmm0" not in found.declared:
            return ["declared to return a float, and leaves xmm0 as it was"]
    elif size is None and function.returns != "void":
        if register == "xmm0":
            return ["its callers read xmm0"]
        if not register and flow.returns == "xmm0" and "al" not in left["rax"] and not flow.gives and not flow.passes:
            return ["returns in xmm0"]
        if left["rax"] == {"none"}:
            return ["declared to return a value, and leaves rax as it was"]
        if function.returns == "bool" and width == 8:
            return ["declared bool, and its callers read all of rax"]
    return []


def declared_at(side: Side) -> set[tuple[str, str]]:
    """
    Each bound function of a library with the text of its body, to tell what changed between two states.
    """
    return {(item.function.qualified(), cpp.normalize(item.function.body or "")) for item in relocations(side) if item.function}


def address(item: Relocation, ids: dict[int, int], runtime: str = "vr") -> int | None:
    """
    Where a relocation points in an exe, given that exe's Address Library; None when it has nothing for the runtime.
    """
    values = item.values
    if item.form == "Offset":
        return values[-1] if runtime == "vr" else None
    if runtime == "vr" and item.form == "VariantID" and len(values) > 2:
        return values[2]
    number = {"vr": len(values) > 2 and values[2] or values[0], "og": values[0], "ng": values[min(1, len(values) - 1)], "ae": item.flat_id()}[runtime]
    # 0 stands for no ID, and 1.10.163's library has something at 0
    return ids.get(number) if number else None


def bound(side: Side, ids: dict[int, int], runtime: str = "vr") -> list[tuple[Relocation, int]]:
    """
    Every relocation in a function of the library that the function calls, with its own arguments or with the type its body
    spells out, and the address. A definition outside its class is a static function when its declaration there says so.
    """
    static = {(function.qualified(), len(function.params)) for function in side.library.functions if function.static}
    found = []
    for item in relocations(side):
        function = item.function
        if not function or not item.values or runtime == "vr" and item.marker.startswith("broken"):
            continue
        written = RELOCATED.search(side.tree.files[item.file].splitlines()[item.line - 1])
        alias, name = written.groups() if written else ("func_t", "func")
        if f"{name}(" not in (function.body or "") or not (rva := address(item, ids, runtime)):
            continue
        if item.file.endswith(".cpp") and (function.qualified(), len(function.params)) in static:
            function = replace(function, static=True)
        if alias != "func_t":
            # a function that calls several, each through a type of its own
            if not re.search(rf"using\s+{alias}\s*=", function.body):
                continue
            function = replace(called_as(function, alias), body="")
        found.append((replace(item, function=function), rva))
    return found


def add_leaves(exe: Exe, flows: dict[int, Flow], wanted: set[int]) -> dict[int, Flow]:
    """
    The flows with those of the wanted addresses that are no known function: a leaf, which needs no unwind data.
    """
    missing = [rva for rva in wanted if rva not in flows and exe.image.file_offset(rva)]
    return flows | {rva: follow(exe.image, [(rva, min([rva + LEAF, *exe.order[exe.index(rva) + 1 :][:1]]))]) for rva in missing}


def read_signatures(side: Side, ids: dict[int, int], flows: dict[int, Flow], types: dict[str, Declared], runtime: str = "vr", calls: dict[int, Calls] | None = None) -> list[Signature]:
    """
    The signature of each of the library's bound functions on a runtime.
    """
    enums = {name.rpartition("::")[2] for name, found in side.types.items() if found.kind.startswith("enum")}
    passing = read_passing(side, types)
    return [read_signature(item.function, f"{item.file}:{item.line}", rva, flows, types, enums, (calls or {}).get(rva), passing) for item, rva in bound(side, ids, runtime)]


def accept(found: list[Signature], entries: list[dict], runtime: str) -> list[str]:
    """
    Gives each finding that accepted.toml has its reason, and returns the entries that match nothing on the runtime. An
    entry's `class` is the function, its `says` what the finding says.
    """
    used = set()
    for item in found:
        finding = accepted.Finding(runtime, "signature", item.name, says=[*item.problems, *item.looks])
        for i, entry in enumerate(entries):
            if finding.facts["says"] and accepted.matches(entry, item.name, finding):
                item.reason = entry["reason"]
                used.add(i)
    return [f"{runtime}: {entry['class']}: {entry['reason']}" for i, entry in enumerate(entries) if runtime in entry["runtimes"] and i not in used]


def contradicted(found: list[Signature]) -> list[Signature]:
    """
    The signatures the code reads other arguments than declared for, without a reason in accepted.toml.
    """
    return [item for item in found if item.problems and not item.reason]


def report(found: list[Signature], runtime: str, everything: bool, stale: list[str]) -> str:
    """
    The signatures as Markdown: the ones the code contradicts, then the ones for a look, then the accepted ones with their
    reason and the rest when asked. The entries of accepted.toml that match nothing any more are listed last.
    """
    judged = [item for item in found if item.reason]
    bad = contradicted(found)
    looks = [item for item in found if item.looks and not item.problems and not item.reason]
    lines = [f"# Signatures on {runtime}", "", f"{len(found)} functions: the code reads more or other arguments in {len(bad)}; {len(looks)} for a look; {len(judged)} accepted", ""]
    rest = [item for item in found if not item.problems and not item.looks]
    for title, some in (("The code says otherwise", bad), ("For a look", looks), ("Accepted", judged if everything else []), ("Nothing against them", rest if everything else [])):
        if some:
            lines += [f"## {title} ({len(some)})", ""]
            for item in some:
                reads = ", ".join(f"{name} ({width})" for name, width in item.read.items()) or "nothing"
                handed = sorted(item.handed & set(item.declared) - item.read.keys())
                extra = f"; hands on {', '.join(handed)}" if handed else ""
                taken = f"; its callers read {item.taken[0]} ({item.taken[1]})" if item.taken else ""
                lines.append(f"- `{item.where}` {item.name} (0x{item.rva:X}): {'; '.join([*item.problems, *item.looks]) or 'fits'}. Reads {reads}{extra}; returns {item.returns or '?'}, declared {item.result or 'nothing'}{taken}")
                if item.reason:
                    lines.append(f"  - accepted: {item.reason}")
            lines.append("")
    if stale:
        lines += [f"## Entries of accepted.toml that match nothing ({len(stale)})", "", *(f"- {text}" for text in stale), ""]
    return "\n".join(lines).rstrip() + "\n"
