"""The commands that answer about one thing: a function's source, names, who refers to whom, and a class."""

import re
from collections import Counter, defaultdict

from tools.DecompIndex import blocks, index, layouts, names, source
from tools.DecompIndex.resolve import Place, numbers, owner
from tools.LibxseSync.trees import SourceError
from tools.ModREIndex.image import IMAGE_BASE

INCLUDE = re.compile(r'^#include "([\w/.]+)"', re.M)
# the copies of a class are listed one by one up to this many
LISTED = 12


def title(address: int, most: int = 110) -> str:
    """
    An address with its ID and name.
    """
    number = numbers("og").get(address)
    return " ".join(part for part in (f"{address:#x}", f"ID {number}" if number else "(no ID)", index.best_name(address)[:most] if most else "") if part)


def show(target: str, place: Place, types: bool, most: int) -> str:
    """
    A function's source with its names and where they are from. The classes it declares for itself are folded unless
    `types` is set.
    """
    address = owner(place.rva)
    if address is None:
        found = index.names_of(place.rva)
        if not found:
            raise SourceError(f"the source tree has no function and no name at 1.10.163 {place.rva:#x}")
        return f"--- {target}: 1.10.163 {title(place.rva)}\n    {place.text()}\n    data, or a function without a source of its own; {list_names(found)}"
    query = "select name, symbol, size, path, line, kind, note from function join file on file.id = function.file where address = ?"
    name, symbol, size, path, line, kind, note = index.connect().execute(query, (address,)).fetchone()
    text = source.read_file(path)
    block = next(block for block in blocks.split(text, address + IMAGE_BASE) if block.address == address + IMAGE_BASE)
    inside = f" + {place.rva - address:#x}" if place.rva != address else ""
    lines = [f"--- {target}: 1.10.163 {title(address)}{inside}, {size} bytes", f"    {place.text()}"]
    if names.is_name(name):
        lines += [f"    {names.signature(symbol)}", f"    the name is {names.KINDS[kind]}{f': {note}' if note else ''}"]
    else:
        lines.append("    the source has no name for it")
    if others := [row for row in index.names_of(address) if row[1] != "own"]:
        lines.append(f"    {list_names(others)}")
    lines.append(f"    {path}:{line} at {source.COMMIT[:8]}" + (f", with {', '.join(INCLUDE.findall(text))}" if INCLUDE.search(text) else ""))
    body = (block.text if types else fold(block.text, index.called(name))).strip("\n").split("\n")
    lines += body[:most]
    if len(body) > most:
        lines.append(f"  ... {len(body) - most} more lines: --max shows them")
    return "\n".join(lines)


def list_names(found: list[tuple[str, str, str, int]]) -> str:
    """
    The names of an address in one line, with who gives them.
    """
    said = {"own": "its own symbol", "reference": "by {} that use it", "comment": "in {} comments"}
    return "named " + "; ".join(f"{name[:120]} ({said[how].format(uses)}{f', {kind}' if kind else ''})" for name, how, kind, uses in found[:5])


def fold(text: str, name: str) -> str:
    """
    A block without the bodies of the classes it declares, but for the one the function itself stands in.
    """
    at = blocks.definition(text, name)
    outer: list[layouts.Copy] = []
    for copy in sorted(layouts.scan(text), key=lambda copy: copy.start):
        if outer and copy.start < outer[-1].end:
            continue
        if at is None or not copy.start <= at < copy.end:
            outer.append(copy)
    out, last = [], 0
    for copy in outer:
        count = text.count("\n", *copy.body)
        if count > 1:
            out += [text[last : copy.body[0]], f" ... {count} lines "]
            last = copy.body[1]
    return re.sub(r"\n{3,}", "\n\n", "".join([*out, text[last:]]))


def find(pattern: str, kinds: list[str], most: int) -> tuple[str, int]:
    """
    The functions and data with a name that matches, each with the kind of its origin. Returns the text and the count.
    """
    wanted = re.compile(pattern, re.I)
    database, rows = index.connect(), {}
    for address, name, kind, size in database.execute("select address, name, kind, size from function where kind != ''"):
        if wanted.search(name) and (not kinds or kind in kinds):
            rows[address, name] = f"{title(address, 0)} {name[:150]} [{kind}, {size} bytes]"
    for address, name, how, kind, uses in database.execute("select * from other_name"):
        if (address, name) not in rows and wanted.search(name) and names.is_name(name) and (not kinds or kind in kinds):
            rows[address, name] = f"{title(address, 0)} {name[:150]} [{how} by {uses}{f', {kind}' if kind else ''}]"
    lines = [rows[key] for key in sorted(rows)[:most]]
    return "\n".join([*lines, f"{len(rows)} names match" + (f", {most} shown: --max shows more" if len(rows) > most else "")]), len(rows)


def neighbours(target: str, place: Place, callers: bool, most: int) -> str:
    """
    Who refers to a function or to data, or what a function refers to, as the source has it.
    """
    address = place.rva if callers else owner(place.rva)
    if address is None:
        raise SourceError(f"the source tree has no function at 1.10.163 {place.rva:#x}")
    if callers:
        query = "select source, 1 from reference where target = ? order by source"
    else:
        query = "select target, exists(select 1 from function where address = target) from reference where source = ? order by target"
    found = index.connect().execute(query, (address,)).fetchall()
    lines = [f"--- {target}: 1.10.163 {title(address)}: {len(found)} {'refer to it' if callers else 'references'}", f"    {place.text()}"]
    lines += [f"  {title(other)}" + ("" if known else " (data, or no source)") for other, known in found[:most]]
    if len(found) > most:
        lines.append(f"  ... {len(found) - most} more: --max shows them")
    return "\n".join(lines)


def where(place: int) -> str:
    """
    Where a declaration stands: in a function's block, or in a shared header.
    """
    if place >= 0:
        return f"{place:#x}"
    return index.connect().execute("select path from file where id = ?", (-place,)).fetchone()[0]


def statements(name: str) -> tuple[Counter, dict[str, Counter]]:
    """
    The sizes the source states for a class, and the offsets of its members, each with how often.
    """
    sizes, offsets = Counter(), defaultdict(Counter)
    query = "select member, value from statement where class = ? or class like ?"
    for member, value in index.connect().execute(query, (name, f"%::{name}")):
        if member:
            offsets[member][value] += 1
        else:
            sizes[value] += 1
    return sizes, dict(offsets)


def merged(copies: list[tuple]) -> dict[int, Counter]:
    """
    What a class's copies have at each offset: the member's size, name and type, with how many copies say so.
    """
    found: dict[int, Counter] = defaultdict(Counter)
    for packed, count in Counter(copy[0] for copy in copies).items():
        for member in index.unpack(packed):
            if member.offset is not None and not layouts.FILLER.match(member.name):
                found[member.offset][member.size, member.name, member.type] += count
    return dict(sorted(found.items()))


def is_single(kind: str) -> bool:
    """
    Whether a member's type is no array and no bit field.
    """
    return "[" not in kind and ":" not in kind.replace("::", "")


def disputes(at: dict[int, Counter]) -> list[str]:
    """
    Where the copies contradict each other: members of another size at one offset, and one that reaches into the next.
    """
    lines, reach = [], (0, "", 0)
    for offset, rows in at.items():
        sizes = Counter()
        for (size, _, kind), count in rows.items():
            if size and is_single(kind):
                sizes[size] += count
        if len(sizes) > 1:
            lines.append(f"  +{offset:#x}: " + ", ".join(f"{count} say {size} bytes" for size, count in sizes.most_common()))
        if reach[0] > offset:
            lines.append(f"  +{offset:#x}: inside {reach[1]}, which {reach[2]} copies have up to +{reach[0]:#x}")
        if sizes:
            size, count = sizes.most_common(1)[0]
            name = next(name for (own, name, kind), _ in rows.most_common() if own == size and is_single(kind))
            reach = max(reach, (offset + size, name, count))
    return lines


def class_text(name: str, copies: bool) -> str:
    """
    Everything the source says of a class: stated sizes and offsets, and its members over all copies.
    """
    bare = names.bare(name)
    found = {full: rows for full, rows in index.by_class(bare).items() if "::" not in name or full == name or full.endswith(f"::{name}")}
    sizes, offsets = statements(name)
    if not found and not sizes and not offsets:
        raise SourceError(f"the source tree declares no class {name}")
    lines = []
    if sizes or offsets:
        lines.append(f"--- {name}: stated by static_assert, for any class of this name")
        lines += [f"  size {size:#x} ({count} times)" for size, count in sizes.most_common()]
        ordered = sorted(offsets.items(), key=lambda item: min(item[1]))
        lines += [f"  {member} at " + ", ".join(f"+{value:#x} ({count})" for value, count in values.most_common()) for member, values in ordered]
    for full, rows in sorted(found.items(), key=lambda item: -len(item[1])):
        lines += declarations(full, rows, copies)
    return "\n".join(lines)


def declarations(full: str, rows: list[tuple], copies: bool) -> list[str]:
    """
    One class's part of `class_text`: its copies laid over each other, and where they disagree.
    """
    notes = Counter(names.origin_kind(row[5]) for row in rows)
    different = len({row[0] for row in rows})
    lines = [f"--- {full}: {len(rows)} copies, {different} different; notes: " + ", ".join(f"{count} {kind}" for kind, count in notes.most_common())]
    if bases := Counter(row[2] for row in rows if row[2]):
        lines.append("  bases " + "; ".join(f"{base} ({count})" for base, count in bases.most_common(4)))
    if reached := max(row[1] for row in rows):
        lines.append(f"  the largest copy has {reached:#x} bytes. A copy ends where its function needs no more, so the class can be larger")
    at = merged(rows)
    for offset, members in at.items():
        shown = "; ".join(f"{member or '?'}: {kind} ({count})" for (_, member, kind), count in members.most_common(4))
        sizes = Counter()
        for (size, _, _), count in members.items():
            sizes[size] += count
        lines.append(f"  +{offset:#05x} {sizes.most_common(1)[0][0] or '?':>3} {shown}" + (f"; and {len(members) - 4} more" if len(members) > 4 else ""))
    if wrong := disputes(at):
        lines += ["  the copies disagree:", *(f"  {line}" for line in wrong)]
    if copies or len(rows) <= LISTED:
        lines += [f"  copy in {where(place)} line {line}" + (f", {size:#x} bytes" if size else "") + (f": {note}" if note else "") for _, size, _, place, line, note in rows]
    return lines
