"""Compares the source tree with FO4-CommonLib and with the ledger's open rows."""

import functools
import re
from collections import Counter, defaultdict
from dataclasses import dataclass

from tools.DecompIndex import index, layouts, names
from tools.DecompIndex.lookup import merged, statements, title
from tools.DecompIndex.resolve import library, resolve
from tools.IDMatch import check
from tools.LibxseSync import compare, ledger, trees
from tools.LibxseSync.trees import SourceError
from tools.VRLayoutCheck import headers

# the letters before a member's name that only tell its type
PREFIX = re.compile(r"^(?:p|k|ui|us|uc|ull|ul|sh|i|f|b|sp|c|s|h|e|ar|ap|pk|kp|d|sz|a|u|n|str|r|q|l|w|by|v|rp|psz|x)(?=[A-Z])")
SPECIAL = re.compile(r"^(?:ctor|dtor|\{ctor\}|\{dtor\}|constructor|destructor)$", re.I)
VERDICTS = ("same", "same function, class spelled otherwise", "alike", "other")


@dataclass
class NameRow:
    """
    One binding of FO4-CommonLib with what the source tree calls the function there.
    """

    ours: str
    where: str
    number: int
    address: int
    theirs: str
    how: str
    kind: str
    verdict: str


@dataclass
class LayoutRow:
    """
    One size or offset of a class that differs, with how many places of the source say so, and how many agree with
    FO4-CommonLib. `apart` marks a bare name that several classes have, `old` a value FO4-CommonLib has for VR: the
    flat build has the layout of 1.10.984 and later, and 1.10.163 is sometimes like VR instead.
    """

    name: str
    text: str
    count: int
    apart: bool
    agree: int = 0
    old: bool = False


def words(name: str) -> set[str]:
    """
    A name's words in lower case.
    """
    return {word.lower() for word in re.findall(r"[A-Z]?[a-z]{2,}|[A-Z]{2,}(?![a-z])", name)}


def verdict(ours: str, theirs: str) -> str:
    """
    How two names of one function compare, one of VERDICTS. A constructor or destructor under another spelling is the
    same.
    """
    one, two = names.split(re.sub(r"\(.*$", "", ours)), names.split(theirs)
    last = names.bare(theirs)
    if SPECIAL.match(one[-1]) or one[-1].startswith("~"):
        made = len(two) > 1 and two[-2].partition("<")[0] == last or last.startswith(("~", "`"))
        return "same" if made else "alike"
    if one[-1].partition("<")[0].lower() != last.lower():
        return "alike" if words(one[-1]) & words(last) else "other"
    around = [[part.partition("<")[0].lower() for part in parts[:-1]] for parts in (one, two)]
    return "same" if around[0] == around[1] else "same function, class spelled otherwise"


def name_rows() -> list[NameRow]:
    """
    Every bound function and global of FO4-CommonLib with a name in the source tree, with the best of the names there.
    """
    found = []
    for binding in check.read_bindings(compare.load(trees.read_commonlib()), False):
        address = library("og").get(binding.ids.get("og", 0))
        theirs = index.names_of(address) if address else []
        if not theirs or binding.name == "?":
            continue
        rated = [verdict(binding.name, row[0]) for row in theirs]
        # any name that agrees is an agreement; without one, the first name stands for the source
        which = next((i for wanted in VERDICTS[:2] for i, one in enumerate(rated) if one == wanted), 0)
        name, how, kind, _ = theirs[which]
        found.append(NameRow(binding.name, f"{binding.file.rpartition('/')[2]}:{binding.line}", binding.ids["og"], address, name, how, kind or "none", rated[which]))
    return found


def names_text(kinds: list[str], most: int) -> str:
    """
    The bindings whose name differs from the source tree's, those marked as from debug symbols first.
    """
    rows, counts = name_rows(), defaultdict(Counter)
    for row in rows:
        counts[row.kind if row.how == "own" else f"{row.kind} ({row.how})"][row.verdict] += 1
    lines = [f"--- names: {len(rows)} of FO4-CommonLib's bound functions and globals have a name there"]
    lines += [f"  {kind}: " + ", ".join(f"{found[one]} {one}" for one in VERDICTS if found[one]) for kind, found in sorted(counts.items())]
    order = list(names.KINDS)
    for wanted, heading in (("other", "no word in common"), ("alike", "some words in common")):
        some = [row for row in rows if row.verdict == wanted and (not kinds or row.kind in kinds)]
        some.sort(key=lambda row: (row.how != "own", order.index(row.kind), row.ours))
        lines.append(f"--- {heading}: {len(some)}")
        lines += [f"  {row.ours} ({row.where}, ID {row.number} {row.address:#x}): {row.theirs[:140]} [{row.kind}, {row.how}]" for row in some[:most]]
        if len(some) > most:
            lines.append(f"  ... {len(some) - most} more: --max shows them")
    return "\n".join(lines)


def plain(member: str) -> str:
    """
    A member's name without the letters that tell its type, in lower case.
    """
    return PREFIX.sub("", member.removeprefix("m_")).replace("_", "").lower()


def own_members(declared: headers.Declared) -> list[headers.Member]:
    """
    The members a class declares itself. Its bases' are compared where they are declared: a name such as `flags` is in
    many of them.
    """
    return [member for member in declared.members if member.name and member.owner == declared.name]


def classes(declared: dict[str, headers.Declared]) -> dict[str, list[str]]:
    """
    FO4-CommonLib's classes that are no templates, by bare name.
    """
    found = defaultdict(list)
    for name in declared:
        if "<" not in name and "`" not in name:
            found[names.bare(name)].append(name)
    return dict(found)


def class_pairs(ours: dict[str, list[str]]) -> list[tuple[str, str, bool]]:
    """
    FO4-CommonLib's classes with the source tree's of the same class, by full name. Where no full name of a bare name
    agrees, the classes of that bare name are paired and marked: they can be different ones.
    """
    found = []
    for bare, mine in ours.items():
        theirs = index.by_class(bare)
        same = [name for name in mine if name in theirs]
        found += [(name, name, len(mine) > 1 and "::" not in name) for name in same]
        if not same:
            found += [(name, other, True) for name in mine for other in theirs]
    return found


@functools.cache
def our_layouts() -> dict[str, dict[str, headers.Declared]]:
    """
    FO4-CommonLib's classes as its flat and its VR build lay them out.
    """
    return headers.read_layouts()


def on_vr(name: str, member: str = "") -> set[int]:
    """
    What FO4-CommonLib's VR build has: a class's size, or the offsets of its members of one plain name.
    """
    declared = our_layouts()["vr"].get(name)
    if declared is None:
        return set()
    return {own.offset for own in own_members(declared) if plain(own.name) == member} if member else {declared.size}


def stated_rows(declared: dict[str, headers.Declared], ours: dict[str, list[str]], counts: Counter) -> list[LayoutRow]:
    """
    The sizes and offsets the source states that differ from ours.
    """
    found = []
    for full in sorted({row[0] for row in index.connect().execute("select distinct class from statement")}):
        mine = [full] if full in declared else ours.get(names.bare(full), [])
        sizes, offsets = statements(full)
        for name in mine:
            apart = full != name or len(ours.get(names.bare(full), [])) > 1 and "::" not in full
            suffix = " by bare name" if apart else ""
            if sizes:
                same = declared[name].size in sizes
                counts[f"stated size{suffix}", same] += 1
                if not same:
                    found.append(LayoutRow(name, f"size {declared[name].size:#x}, stated {counted(sizes)}", sum(sizes.values()), apart, old=bool(on_vr(name) & sizes.keys())))
            members = {plain(member.name): member for member in reversed(own_members(declared[name]))}
            for member, values in offsets.items():
                own = members.get(plain(member))
                if not own or layouts.FILLER.match(member):
                    continue
                same = own.offset in values
                counts[f"stated offset{suffix}", same] += 1
                if not same:
                    found.append(LayoutRow(name, f"{own.name} at {own.offset:#x}, stated {counted(values)}", sum(values.values()), apart, old=bool(on_vr(name, plain(member)) & values.keys())))
    return found


def counted(values: Counter) -> str:
    """
    Offsets or sizes with how often each is given.
    """
    return ", ".join(f"{value:#x} ({count})" for value, count in values.most_common(3))


def copied_rows(declared: dict[str, headers.Declared], ours: dict[str, list[str]], counts: Counter) -> list[LayoutRow]:
    """
    The members of one name that most copies have at another offset than ours.
    """
    found = []
    for name, other, apart in class_pairs(ours):
        own = defaultdict(set)
        for member in own_members(declared[name]):
            own[plain(member.name)].add(member.offset)
        theirs = defaultdict(Counter)
        for offset, members in merged(index.by_class(names.bare(other))[other]).items():
            for (_, member, _), count in members.items():
                theirs[plain(member)][offset] += count
        for member, places in theirs.items():
            if member not in own or len(member) < 3:
                continue
            best, count = places.most_common(1)[0]
            counts["copied offset by bare name" if apart else "copied offset", best in own[member]] += 1
            if best not in own[member]:
                here = ", ".join(f"{offset:#x}" for offset in sorted(own[member]))
                found.append(LayoutRow(name, f"{member} at {here}, copies{f' of {other}' if other != name else ''} have {counted(places)}", count, apart, sum(places[offset] for offset in own[member]), best in on_vr(name, member)))
    return found


def layout_rows() -> tuple[list[LayoutRow], Counter]:
    """
    The sizes and member offsets that differ from FO4-CommonLib's flat build, and how many were compared.
    """
    declared, counts = our_layouts()["flat"], Counter()
    ours = classes(declared)
    return stated_rows(declared, ours, counts) + copied_rows(declared, ours, counts), counts


def layouts_text(most: int) -> str:
    """
    The sizes and offsets that differ, those most places agree on first; those the copies disagree on, and those of a
    name that several classes have, are listed apart.
    """
    found, counts = layout_rows()
    lines = ["--- layouts: FO4-CommonLib's flat build against the source tree"]
    lines += [f"  {what}: {counts[what, True]} the same, {counts[what, False]} differ" for what in sorted({key for key, _ in counts})]
    known = [row for row in found if row.old and not row.apart]
    found = [row for row in found if row.apart or not row.old]
    groups = (
        ("the same class, and no copy agrees with FO4-CommonLib", [row for row in found if not row.apart and not row.agree]),
        ("the same class, and the copies disagree", [row for row in found if not row.apart and row.agree]),
        ("the same class, and FO4-CommonLib has it for VR: 1.10.163 is like VR here", known),
        ("by bare name only, so maybe another class", [row for row in found if row.apart]),
    )
    for heading, some in groups:
        some.sort(key=lambda row: (-row.count, row.name))
        lines.append(f"--- {heading}: {len(some)} differ")
        lines += [f"  {row.name}: {row.text}" for row in some[:most]]
        if len(some) > most:
            lines.append(f"  ... {len(some) - most} more: --max shows them")
    return "\n".join(lines)


def open_place(row: ledger.Row) -> int | None:
    """
    The 1.10.163 address of a ledger row, by its IDs; None when it has none.
    """
    ids = row.get("ids") or {}
    for runtime, number in (("og", ids.get("og")), ("ng", ids.get("ng")), ("ae", ids.get("ae") or row.get("libxse_id"))):
        if number:
            try:
                return resolve(str(number), runtime, match=False).rva
            except SourceError:
                continue
    return None


def pending_text() -> str:
    """
    The ledger's open rows the source tree knows something about: a name or a source at the row's address, or a
    declaration of the row's class.
    """
    rows = [row for row in ledger.load() if row["status"] in ledger.OPEN]
    lines, counts = [], Counter()
    for row in rows:
        what, text = open_row(row)
        counts[row["kind"], what] += 1
        lines += [f"  {text}"] if text else []
    head = [f"--- {len(rows)} open rows"]
    for kind in sorted({kind for kind, _ in counts}):
        head.append(f"  {kind}: " + ", ".join(f"{count} {what}" for (own, what), count in sorted(counts.items()) if own == kind))
    return "\n".join([*head, *lines])


def open_row(row: ledger.Row) -> tuple[str, str]:
    """
    What the source tree has for one open row, `name`, `source`, `layout` or `nothing`, and the line that says it.
    """
    kind, name = str(row["kind"]), str(row["name"])
    if kind in ("type", "enum", "fix", "layout"):
        bare = names.bare(re.sub(r"<.*", "", name))
        copies, (sizes, offsets) = index.by_class(bare), statements(bare)
        if copies or sizes or offsets:
            size = f", size {', '.join(f'{value:#x}' for value in sizes)}" if sizes else ""
            return "layout", f"{kind} {name}: {sum(map(len, copies.values()))} copies as {', '.join(sorted(copies)[:4]) or 'none'}{size}, {len(offsets)} stated offsets"
    address = open_place(row)
    if address is None:
        return "nothing", ""
    found = index.names_of(address)
    size = index.connect().execute("select size from function where address = ?", (address,)).fetchone()
    if not found and not size:
        return "nothing", ""
    said = f"{found[0][0][:120]} [{found[0][2] or found[0][1]}]" if found else "a source, no name"
    return "name" if found else "source", f"{kind} {name[:100]} ({row['slice']}): {title(address, 0)} {said}" + (f", {size[0]} bytes" if size else "")
