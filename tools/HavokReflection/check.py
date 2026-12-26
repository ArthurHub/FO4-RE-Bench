"""Compares FO4-CommonLib's Havok classes with Havok's own description of them: sizes, members and enums."""

import re
from collections import defaultdict
from dataclasses import dataclass, field

from tools.HavokReflection.reflection import Class, Enum
from tools.LibxseSync.compare import Side
from tools.VRLayoutCheck.headers import Declared
from tools.VRLayoutCheck.headers import Member as Declaration

FILLER = re.compile(r"^(?:unk|pad)\w*$", re.I)


@dataclass
class Result:
    """
    What the comparison of one class found. `wrong` contradicts the exe; `look` can be another way to declare the same
    bytes; `unnamed` has a name in the exe and none here.
    """

    name: str
    declared: str
    agreed: int = 0
    wrong: list[str] = field(default_factory=list)
    look: list[str] = field(default_factory=list)
    unnamed: list[str] = field(default_factory=list)


def plain(name: str) -> str:
    """
    A class's name without what only C++ writes, as the reflection spells a nested class or a template.
    """
    return re.sub(r"RE::|::|[<>,_ ]", "", name)


def letters(name: str) -> str:
    """
    A member's or enumerator's name for comparing: lower case, without underscores.
    """
    return re.sub(r"[^a-z0-9]", "", name.lower())


def pairs(classes: dict[str, Class], layouts: dict[str, Declared]) -> dict[str, str]:
    """
    The library's class for each reflected one that it declares.
    """
    known: dict[str, str] = {}
    for name in layouts:
        known.setdefault(plain(name), name)
    return {name: known[plain(name)] for name in classes if plain(name) in known}


def check_class(reflected: Class, declared: Declared) -> Result:
    """
    Compares one class's size and own members.
    """
    result = Result(reflected.name, declared.name)
    if reflected.size != declared.size:
        result.wrong.append(f"size {declared.size:#x}, the exe says {reflected.size:#x}")
    own = [item for item in declared.members if item.name and item.name != "{vfptr}" and item.owner == declared.name]
    every = [item for item in declared.members if item.name and item.name != "{vfptr}"]
    for member in reflected.members:
        here = [item for item in own if item.offset == member.offset]
        around = here or [item for item in own if item.offset <= member.offset < item.offset + max(item.size, 1)]
        what = f"{member.offset:X} {member.name} ({member.type}{f' of {member.of}' if member.of else ''}, {member.size:#x} bytes)"
        named = [item for item in own if letters(item.name) == letters(member.name)]
        if here and any(letters(item.name) == letters(member.name) and fits(item, member.size) for item in here):
            result.agreed += 1
        elif named and all(item.offset != member.offset for item in named):
            result.wrong.append(f"{what}: {named[0].name} is declared at {named[0].offset:X}")
        elif here and (same := next((item for item in here if letters(item.name) == letters(member.name)), None)):
            rest = [item.name for item in own if same.offset + same.size <= item.offset < member.offset + member.size]
            # such as an array and its count, which the exe describes as one member
            (result.look if rest else result.wrong).append(f"{what}: declared with {same.size:#x} bytes{f', then {chr(32).join(rest)}' if rest else ''}")
        elif not around:
            inherited = next((item for item in every if item.offset <= member.offset < item.offset + max(item.size, 1)), None)
            where = f"it is in {inherited.owner}::{inherited.name}" if inherited else "nothing is declared there"
            result.look.append(f"{what}: {where}")
        elif FILLER.match(around[0].name):
            result.unnamed.append(f"{what}: {around[0].name}")
        else:
            result.look.append(f"{what}: declared as {around[0].name} at {around[0].offset:X}, {around[0].size:#x} bytes{f', {around[0].type}' if around[0].type else ''}")
    return result


def fits(declared: Declaration, size: int) -> bool:
    """
    Whether a declared member has a size, or is the last of several bit fields or union members, whose size the layout
    dump doesn't say. A class whose own size the exe doesn't say has none to compare.
    """
    return not size or declared.size == size or declared.bits


def check_enum(reflected: Enum, enumerators: dict[str, int | str]) -> list[str]:
    """
    The enumerators whose value isn't the exe's, and the exe's values the library has no enumerator for. Names are
    compared by their ends: the exe's have a prefix, the library's may have a `k`.
    """
    found = []
    values = {name: value & 0xFFFFFFFF for name, value in reflected.items}
    for name, value in enumerators.items():
        end = letters(name[1:] if re.match(r"k[A-Z0-9]", name) else name)
        same = {theirs: at for theirs, at in values.items() if letters(theirs).endswith(end)}
        if isinstance(value, int) and same and value & 0xFFFFFFFF not in same.values():
            found.append(f"{name} is {value}, the exe says {', '.join(f'{theirs} = {at}' for theirs, at in same.items())}")
    ours = {value & 0xFFFFFFFF for value in enumerators.values() if isinstance(value, int)}
    if missing := [f"{name} = {value}" for name, value in values.items() if value not in ours]:
        found.append(f"no enumerator for {', '.join(missing[:8])}{f' and {len(missing) - 8} more' if len(missing) > 8 else ''}")
    return found


def enums(classes: dict[str, Class], named: dict[str, str], side: Side) -> dict[str, list[str]]:
    """
    What differs in each enum the library declares inside, or next to, the class that declares it in the exe.
    """
    known = defaultdict(list)
    for name, item in side.types.items():
        if item.kind.startswith("enum"):
            known[plain(name)].append((name, item.enumerators))
    found = {}
    for item in classes.values():
        for enum in item.enums:
            for name, enumerators in known.get(plain(named.get(item.name, item.name)) + plain(enum.name), []):
                found[name] = check_enum(enum, enumerators)
    return found


def report(results: list[Result], enums_: dict[str, list[str]], lacking: list[str], asked: bool) -> str:
    """
    The findings as text: the contradictions first, then what is for a look, and the counts.
    """
    lines = []
    for title, pick in (("The exe says otherwise", "wrong"), ("For a look: other names, or the bytes declared in another way", "look"), ("Named in the exe, not here", "unnamed")):
        some = [(result, getattr(result, pick)) for result in results if getattr(result, pick)]
        if some:
            lines.append(f"\n## {title}\n")
            lines += [f"- {result.declared}: {finding}" for result, findings in some for finding in findings]
    if differing := {name: findings for name, findings in enums_.items() if findings}:
        lines += ["\n## Enums for a look\n", *(f"- {name}: {finding}" for name, findings in differing.items() for finding in findings)]
    if asked and lacking:
        lines += ["\n## Not in FO4-CommonLib\n", *(f"- {name}" for name in lacking)]
    counts = {pick: sum(len(getattr(result, pick)) for result in results) for pick in ("wrong", "look", "unnamed")}
    lines.append(
        f"\n{len(results)} classes compared, {len(lacking)} not declared; {sum(result.agreed for result in results)} members agree, {counts['wrong']} contradict the exe, "
        f"{counts['look']} are for a look, {counts['unnamed']} have no name here; {len(enums_)} enums, {len(differing)} for a look"
    )
    return "\n".join(lines).strip()
