"""Compares what FO4-CommonLib declares of a class with what the exes show of it.

The flat layout is checked against a flat exe and the VR one against VR's. The strongest check joins them: a field's
flat offset, the offset the game's own code moved it to on VR, and the offset the VR build declares.
"""

import re
from collections import Counter, defaultdict
from dataclasses import dataclass, field

from tools.LibxseSync.compare import Side
from tools.VRLayoutCheck.accepted import Finding
from tools.VRLayoutCheck.binary import Binary, Class
from tools.VRLayoutCheck.headers import Declared
from tools.VRLayoutCheck.shift import Pairs, Shift, fill

# a base class's fields are seen through this many of the classes derived from it
DERIVED = 40
WRAPPER = re.compile(r"RelocateVirtual<decltype\(\s*&\s*([\w:]+)::(~?\w+)\s*\)>\(\s*((?:(?:0x[0-9A-Fa-f]+|\d+)\s*,\s*){2,4})")
NAMES = {"vr": "VR 1.2.72", "og": "1.10.163", "ng": "1.10.984", "ae": "1.11.240"}


@dataclass
class Result:
    """
    One class: what the exes contradict, what of that is accepted with its reason, what is only worth a look, and how
    many of its own fields are confirmed on VR, of how many.
    """

    name: str
    file: str = ""
    contradicted: list[Finding] = field(default_factory=list)
    accepted: list[tuple[Finding, str]] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)
    confirmed: int = 0
    fields: int = 0
    proofs: list[str] = field(default_factory=list)


def majority(votes: Counter) -> tuple[int, int] | None:
    """
    The offset two thirds of the functions agree on, with how many do; None without one.
    """
    if not votes:
        return None
    best, count = votes.most_common(1)[0]
    return (best, count) if count * 3 >= sum(votes.values()) * 2 else None


def where_slots_went(paired: list[tuple[dict[int, dict[int, int]], int]], lengths: dict[int, tuple[int, int]]) -> dict[int, dict[int, int]]:
    """
    The new slot of each slot of a class's vtables. `paired` is the slots known by their functions, of the class and
    of those derived from it, each with where the class is in the object; `lengths` is the class's own vtables. Most
    functions win, and the slots keep their order. Only then are the others placed between them, so a vtable that
    shows nothing has no say.
    """
    counted: dict[int, dict[int, Counter]] = defaultdict(lambda: defaultdict(Counter))
    for vtables, base in paired:
        for offset, moved in vtables.items():
            for slot, there in moved.items():
                counted[offset - base][slot][there] += 1
    maps = {}
    for part in {*counted, *lengths}:
        fixed: dict[int, int] = {}
        end = lengths.get(part)
        for (slot, there), _ in Counter({(slot, there): votes for slot, places in counted[part].items() for there, votes in places.items()}).most_common():
            inside = end is None or (slot < end[0] and there < end[1])
            if inside and slot not in fixed and all((at < slot) == (to < there) and to != there for at, to in fixed.items()):
                fixed[slot] = there
        maps[part] = fill(fixed, end)
    return maps


class Checker:
    """
    The declared classes and the exes they are checked against.
    """

    def __init__(self, layouts: dict[str, dict[str, Declared]], binaries: dict[str, Binary], pairs: Pairs, side: Side):
        self.layouts, self.binaries, self.pairs, self.side = layouts, binaries, pairs, side
        self.derived: dict[str, list[tuple[str, int]]] = defaultdict(list)
        for found in binaries["og"].classes.values():
            for base, offset in dict.fromkeys(found.bases):
                self.derived[base].append((found.name, offset))
        self.shifts: dict[str, Shift] = {}
        self.wrappers: dict[str, list[tuple[str, int, int, int, str]]] = defaultdict(list)
        for path, text in side.tree.files.items():
            for match in WRAPPER.finditer(text):
                numbers = [int(number, 0) for number in re.findall(r"0x[0-9A-Fa-f]+|\d+", match.group(3))]
                if text.rfind("#if defined(ENABLE_FALLOUT_VR)", 0, match.start()) > text.rfind("#endif", 0, match.start()):
                    # a function only VR has: its flat slot is another's
                    continue
                part, flat, vr = (numbers[0], numbers[2], numbers[3]) if len(numbers) == 4 else (0, numbers[0], numbers[1])
                where = f"{path.rpartition('/')[2]}:{text.count(chr(10), 0, match.start()) + 1}"
                self.wrappers[match.group(1).removeprefix("RE::")].append((match.group(2), part, flat, vr, where))

    def shift(self, name: str) -> Shift:
        """
        How a class moved from flat to VR, worked out once.
        """
        if name not in self.shifts:
            self.shifts[name] = self.pairs.shift(name)
        return self.shifts[name]

    def check(self, name: str) -> Result:
        """
        Everything known about one class.
        """
        defined = self.side.types.get(name)
        result = Result(name, defined.file if defined else "")
        for runtime, configuration in (("vr", "vr"), ("og", "flat"), ("ng", "flat"), ("ae", "flat")):
            declared = self.layouts[configuration].get(name)
            found = self.binaries[runtime].classes.get(name) if runtime in self.binaries else None
            if declared and found:
                self.shape(result, NAMES[runtime], declared, found)
                self.end(result, runtime, declared)
                self.padding(result, runtime, declared)
        self.fields(result)
        self.slots(result)
        return result

    def shape(self, result: Result, runtime: str, declared: Declared, found: Class) -> None:
        """
        The size against the allocations, the bases against RTTI's offsets, the vtables against their lengths.
        """
        if found.sizes and declared.members:
            sizes = ", ".join(f"{size:#x}" for size in sorted(found.sizes))
            if declared.size in found.sizes:
                result.proofs.append(f"{runtime}: size {declared.size:#x}")
            elif min(found.sizes) > declared.size and self.derived.get(found.name):
                # a class derived from it without a vtable of its own looks the same
                result.notes.append(f"{runtime}: size {declared.size:#x}, and the game allocates {sizes}, for it or a class derived from it")
            else:
                result.contradicted.append(Finding(runtime, "allocation", f"size {declared.size:#x}, but the game allocates {sizes}", declared=declared.size, game=sorted(found.sizes)))
        offsets = defaultdict(set)
        for base, offset in declared.bases:
            offsets[base].add(offset)
        for base, offset in found.bases:
            if base in offsets and offset not in offsets[base]:
                there = min(offsets[base])
                result.contradicted.append(Finding(runtime, "base", f"base {base} at {there:#x}, but RTTI has it at {offset:#x}", base=base, declared=there, game=offset))
        for offset, slots in declared.tables.items():
            if offset in found.tables and len(slots) > found.tables[offset][1]:
                count = found.tables[offset][1]
                result.contradicted.append(Finding(runtime, "vtable", f"{len(slots)} virtual functions at {offset:#x}, but the vtable has {count}", part=offset, declared=len(slots), game=count))
            elif offset in found.tables and len(slots) < found.tables[offset][1]:
                result.notes.append(f"{runtime}: {len(slots)} of the vtable's {found.tables[offset][1]} virtual functions at {offset:#x} are declared virtual")

    def end(self, result: Result, runtime: str, declared: Declared) -> None:
        """
        A constructor that writes past the declared end: the class is larger than declared. For a class that others
        derive from it's only a note: a derived class's destructor can leave out its own vtable and look like it.
        """
        beyond = {at: width for at, width in self.binaries[runtime].stores(result.name).items() if at + width > declared.size}
        if beyond and declared.members:
            where = ", ".join(f"{at:#x} ({width})" for at, width in beyond.items())
            found = result.notes if self.derived.get(result.name) else result.contradicted
            text = f"size {declared.size:#x}, but its constructor or destructor writes at {where}"
            found.append(Finding(NAMES[runtime], "end", text, declared=declared.size, writes=[list(write) for write in beyond.items()]))

    def padding(self, result: Result, runtime: str, declared: Declared) -> None:
        """
        The compiler's padding that two or more of the class's functions use: there is a field nobody declared.
        """
        binary, used = self.binaries[runtime], defaultdict(set)
        for function, offset in binary.roots(result.name):
            for where, uses in binary.uses(function, offset).items():
                for at, width, _ in uses:
                    if 0 <= at < declared.size and (member := declared.at(at)) and not member.name and member.owner == result.name and at + width <= member.offset + member.size:
                        used[at, width].add(where)
        for (at, width), functions in sorted(used.items()):
            if len(functions) > 1:
                result.contradicted.append(Finding(NAMES[runtime], "padding", f"padding at {at:#x}, but {len(functions)} functions use {width} bytes there", at=at, width=width))

    def votes(self, name: str, offset: int, loose: bool = False) -> Counter:
        """
        Where the game's code has a field of a class on VR, by how many functions: those of the class itself, or of
        classes derived from it. The offsets are the class's own. `loose` asks the functions that differ in places.
        """
        kind = "loose" if loose else "fields"
        if found := getattr(self.shift(name), kind).get(offset):
            return found
        votes: Counter = Counter()
        for derived, base in self.derived.get(name, ())[:DERIVED]:
            there = self.vr_base(derived, name, base)
            if there is not None:
                votes.update({at - there: count for at, count in getattr(self.shift(derived), kind).get(offset + base, {}).items()})
        return votes

    def vr_base(self, derived: str, name: str, offset: int) -> int | None:
        """
        Where a base that is at `offset` in a class on flat is on VR.
        """
        found = self.binaries["vr"].classes.get(derived)
        there = [at for base, at in found.bases if base == name] if found else []
        same = [at for base, at in self.binaries["og"].classes[derived].bases if base == name]
        return there[same.index(offset)] if len(there) == len(same) and offset in same else None

    def fields(self, result: Result) -> None:
        """
        Each field the class itself declares in both builds: is the VR offset where the game's code moved the flat
        one? Functions that differ in places can confirm a field; against it they count only when a field next to it
        is known to have moved as far. Fields next to each other that are off by the same are reported as one.
        """
        flat, vr = (self.layouts[configuration].get(result.name) for configuration in ("flat", "vr"))
        if not flat or not vr:
            return
        own = [member for member in flat.members if member.owner == result.name and member.name and member.name != "{vfptr}"]
        there = {member.name: member.offset for member in vr.members if member.owner == result.name}
        together = defaultdict(list)
        for member in own:
            together[member.offset].append(member)
        wrong: list[tuple[int, str, int, int, int]] = []
        sure = {offset: found for offset in together if (found := majority(self.votes(result.name, offset)))}
        for offset, members in sorted(together.items()):
            result.fields += 1
            declared = {there[member.name] for member in members if member.name in there}
            found = sure.get(offset) or majority(self.votes(result.name, offset, loose=True))
            if not found or not declared:
                continue
            best, count = found
            name = next(member.name for member in members if member.name in there)
            before, after = max((at for at in sure if at < offset), default=None), min((at for at in sure if at > offset), default=None)
            if best in declared:
                result.confirmed += 1
            elif offset in sure or any(at is not None and sure[at][0] - at == best - offset for at in (before, after)):
                wrong.append((offset, name, min(declared), best, count))
            else:
                result.notes.append(f"VR 1.2.72: {name} may be at {best:#x}, not {min(declared):#x}: {count} functions that differ from flat's suggest it")
        groups: list[list[tuple[int, str, int, int, int]]] = []
        for item in sorted(wrong):
            if groups and groups[-1][-1][3] - groups[-1][-1][2] == item[3] - item[2]:
                groups[-1].append(item)
            else:
                groups.append([item])
        for group in groups:
            first, last = group[0], group[-1]
            what = first[1] if len(group) == 1 else f"{first[1]} to {last[1]} ({len(group)} fields)"
            seen = max(item[4] for item in group)
            text = f"{what} declared at {first[2]:#x}, but the game has {first[3]:#x} ({first[3] - first[2]:+#x}, flat {first[0]:#x}; {seen} function{'s' if seen > 1 else ''})"
            result.contradicted.append(Finding(NAMES["vr"], "field", text, fields=[item[1] for item in group], declared=first[2], game=first[3], flat=first[0]))

    def slots(self, result: Result) -> None:
        """
        The virtual functions: one the flat build has in a slot must be in the slot VR moved it to, in the VR build's
        own vtable and in the wrappers that name both slots.
        """
        flat, vr = (self.layouts[configuration].get(result.name) for configuration in ("flat", "vr"))
        seen_through = [(result.name, 0), *self.derived.get(result.name, ())]
        maps = where_slots_went([(self.pairs.paired_slots(name), base) for name, base in seen_through], self.pairs.lengths(result.name))
        if flat and vr:
            parts = list(zip(sorted(flat.tables), sorted(vr.tables))) if len(flat.tables) == len(vr.tables) else []
            for part, other in parts:
                moved, wrong = maps.get(part, {}), []
                names = {name: slot for slot, name in vr.tables[other].items()}
                for slot, name in sorted(flat.tables[part].items()):
                    owner = name.rpartition("::")[0]
                    if owner != result.name and owner in self.layouts["vr"]:
                        # inherited: the class that declares it has the same finding
                        continue
                    if list(flat.tables[part].values()).count(name) == 1 and name in names and slot in moved and names[name] != moved[slot]:
                        wrong.append(f"{name.rpartition('::')[2]} {names[name]:#x}, not {moved[slot]:#x}")
                if wrong:
                    text = f"virtual functions declared in other slots than the game's, in the vtable at {other:#x}: {'; '.join(wrong)}"
                    result.contradicted.append(Finding(NAMES["vr"], "slots", text, part=other, slots=wrong))
        for name, part, flat_slot, vr_slot, where in self.wrappers.get(result.name, ()):
            moved = maps.get(part, {}).get(flat_slot)
            if moved is None:
                result.notes.append(f"{name} ({where}): nothing shows where flat's slot {flat_slot:#x} is on VR")
            elif moved != vr_slot:
                text = f"{name} ({where}) calls slot {vr_slot:#x}, but flat's slot {flat_slot:#x} is {moved:#x}"
                result.contradicted.append(Finding(NAMES["vr"], "wrapper", text, function=name, flat=flat_slot, declared=vr_slot, game=moved))
            else:
                result.proofs.append(f"{name}: slot {flat_slot:#x}, VR {vr_slot:#x}")


def changed(now: Checker, layouts: dict[str, dict[str, Declared]], side: Side) -> list[str]:
    """
    The classes that another state of the library declares otherwise, in either build, or whose wrappers differ.
    """
    before = Checker(layouts, now.binaries, now.pairs, side)
    names = {name for configuration in ("vr", "flat") for name, declared in now.layouts[configuration].items() if layouts[configuration].get(name) != declared}
    for name, wrappers in now.wrappers.items():
        if {item[:4] for item in wrappers} - {item[:4] for item in before.wrappers.get(name, ())}:
            names.add(name)
    return sorted(name for name in names if "<" not in name)


def describe(checker: Checker, name: str) -> str:
    """
    Everything about one class as Markdown: both declared layouts field by field with what the exes show, and the
    vtables slot by slot.
    """
    flat, vr = (checker.layouts[configuration].get(name) for configuration in ("flat", "vr"))
    lines = [f"# {name}", ""]
    lines += [f"- declared size: flat {flat.size:#x}" if flat else "- not declared flat", f"- declared size: VR {vr.size:#x}" if vr else "- not declared on VR"]
    for runtime, binary in checker.binaries.items():
        if found := binary.classes.get(name):
            sizes = ", ".join(f"{size:#x}" for size in sorted(found.sizes)) or "not seen allocated"
            lines.append(f"- {NAMES[runtime]}: {sizes}; vtables " + ", ".join(f"at {at:#x} with {count} slots" for at, (_, count) in sorted(found.tables.items())))
    steps = checker.shift(name).steps()
    lines += ["- flat to VR: " + (", ".join(f"{by:+#x} from {at:#x}" for at, by in steps) or "no field is seen to move"), ""]
    if flat and vr:
        there = {(member.owner, member.name): member.offset for member in vr.members if member.name}
        lines += ["## Fields", "", "| Flat | Declared on VR | The game's on VR | Field |", "|---|---|---|---|"]
        done = set()
        for member in flat.members:
            if not member.name or member.offset in done and member.bits:
                continue
            done.add(member.offset)
            votes = checker.votes(name, member.offset)
            sure, votes = bool(votes), votes or checker.votes(name, member.offset, loose=True)
            seen = ("" if sure or not votes else "maybe ") + ", ".join(f"{at:#x} ({count})" for at, count in votes.most_common(2))
            declared = there.get((member.owner, member.name))
            lines.append(f"| {member.offset:#x} | {f'{declared:#x}' if declared is not None else ''} | {seen} | {member.owner}::{member.name} |")
        lines.append("")
    for runtime, binary in checker.binaries.items():
        if name in binary.classes and (stores := binary.stores(name)):
            lines += [f"{NAMES[runtime]}'s constructors and destructor write at " + ", ".join(f"{at:#x} ({width})" for at, width in stores.items()), ""]
    for part, moved in sorted(checker.shift(name).slots.items()):
        table = flat.tables.get(part, {}) if flat else {}
        lines += [f"## Vtable at {part:#x}", "", "| Flat slot | VR slot | Function |", "|---|---|---|"]
        lines += [f"| {slot:#x} | {f'{moved[slot]:#x}' if slot in moved else '?'} | {table.get(slot, '')} |" for slot in sorted({*moved, *table})]
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def merged(lines: list[str]) -> list[str]:
    """
    The findings with the ones that are the same on several versions joined: `1.10.984, 1.11.240: size ...`.
    """
    versions: dict[str, list[str]] = {}
    for line in lines:
        version, colon, text = line.partition(": ")
        known = version in NAMES.values()
        versions.setdefault(text if known else line, []).extend([version] if known else [])
    return [f"{', '.join(some)}: {text}" if some else text for text, some in versions.items()]


def accepted_lines(result: Result) -> list[str]:
    """
    A class's accepted findings, each with its reason.
    """
    by_reason: dict[str, list[str]] = {}
    for finding, reason in result.accepted:
        by_reason.setdefault(reason, []).append(finding)
    return [f"- accepted: {text}. {reason}" for reason, findings in by_reason.items() for text in merged(findings)]


def report(results: list[Result], label: str, detail: bool, stale: list[str] | None = None) -> str:
    """
    The results as Markdown: the contradicted classes by header and the accepted findings, with the proofs and notes
    too when asked. `stale` is the accepted findings that nothing matches any more.
    """
    bad = [result for result in results if result.contradicted]
    known = [result for result in results if result.confirmed or result.proofs or result.contradicted or result.accepted]
    confirmed, fields = sum(result.confirmed for result in results), sum(result.fields for result in results)
    lines = [f"# VRLayoutCheck of {label}", ""]
    lines += [f"{len(results)} classes, {len(known)} with evidence: {confirmed} of {fields} VR fields confirmed, {sum(len(merged(r.contradicted)) for r in bad)} contradictions in {len(bad)} classes, {sum(len(accepted_lines(r)) for r in results)} accepted", ""]
    if stale:
        lines += ["## Stale entries of accepted.toml", "", *(f"- {text}" for text in stale), ""]
    for result in sorted((r for r in results if detail or r.contradicted or r.accepted), key=lambda item: (item.file, item.name)):
        lines += [f"## {result.name}", "", f"`{result.file}`: {result.confirmed} of {result.fields} fields confirmed on VR", ""]
        lines += [f"- **{text}**" if detail else f"- {text}" for text in merged(result.contradicted)]
        lines += accepted_lines(result)
        lines += [f"- {text}" for text in (*merged(result.proofs), *merged(result.notes))] if detail else []
        lines += [""]
    return "\n".join(lines).rstrip() + "\n"
