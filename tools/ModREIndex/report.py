"""The Markdown report of the index: what each mod has, what is left per slice, and one slice's entries."""

import re
from collections import Counter

from tools.LibxseSync import ledger
from tools.ModREIndex.index import ORDER, Entry, Mod, authors


def vr_addresses(text: object) -> list[int]:
    """
    The VR addresses a row's `ids.vr` names: one address, or several in the short form "0x37B40F8/110/128, PA 0x37B4158",
    where a part after a slash replaces the last digits of the address before it. Anything else ("id", an ID) names none.
    """
    addresses = []
    for group in re.findall(r"0x[0-9A-Fa-f]+(?:/[0-9A-Fa-f]+)*", str(text or "")):
        first, *rest = group.split("/")
        addresses.append(int(first, 16))
        addresses += [int(first[: len(first) - len(tail)] + tail, 16) for tail in rest]
    return addresses


class Rows:
    """
    The ledger rows that decide an index entry: one with its VR address or Address Library ID, or for a layout the
    `layout` row of its type.
    """

    def __init__(self, rows: list[ledger.Row]):
        self.addresses, self.ids, self.layouts = {}, {}, {}
        for row in rows:
            ids = row.get("ids", {})
            for address in vr_addresses(ids.get("vr")):
                self.addresses[address] = row["status"]
            if ids.get("og"):
                self.ids[ids["og"]] = row["status"]
            if row["kind"] == "layout":
                self.layouts[row["name"]] = row["status"]

    def status(self, entry: Entry) -> str:
        """
        The status of the row that covers an entry, empty without one.
        """
        if entry["kind"] == "layout":
            return self.layouts.get(entry["type"], "")
        return self.addresses.get(int(entry["rva"], 16), "") or self.ids.get(entry.get("id"), "")

    def settled(self, entry: Entry) -> bool:
        """
        Whether nothing is left to do: FO4-CommonLib has the entry, or a decided row says why not (plan §1.1).
        """
        return bool(entry.get("cl")) or self.status(entry) not in ("", *ledger.OPEN)


def slice_order(name: str) -> tuple:
    """
    The numbered slices in order, then the named ones.
    """
    return (0, int(name[1:]), "") if re.fullmatch(r"S\d+", name) else (1, 0, name)


def table(header: list[str], rows: list[list[object]]) -> list[str]:
    """
    A Markdown table whose first column is text and the others numbers.
    """
    lines = ["| " + " | ".join(header) + " |", "|---|" + "---:|" * (len(header) - 1)]
    return lines + ["| " + " | ".join(str(cell) if cell != 0 else "" for cell in row) + " |" for row in rows]


def summary(entries: list[Entry], mods: list[Mod], rows: Rows) -> str:
    """
    The counts: per mod, and per slice what is left by kind.
    """
    by_name = {mod.name: mod for mod in mods}
    agreed = sum(len(authors(entry, by_name)) > 1 for entry in entries)
    left = [entry for entry in entries if not rows.settled(entry)]
    lines = [
        "# The mods' reverse engineering",
        "",
        f"{len(entries)} entries: {sum(e['kind'] != 'layout' for e in entries)} addresses and {sum(e['kind'] == 'layout' for e in entries)} layout fields. "
        f"{agreed} are in mods of two or more authors. FO4-CommonLib has {sum(bool(e.get('cl')) for e in entries)}; {len(left)} are left.",
        "",
        "## By mod",
        "",
    ]
    per_mod = []
    for mod in mods:
        own = [entry for entry in entries if any(source["mod"] == mod.name for source in entry["sources"])]
        alone = sum(len({source["mod"] for source in entry["sources"]}) == 1 for entry in own)
        per_mod.append([mod.name, sum(e["kind"] != "layout" for e in own), sum(e["kind"] == "layout" for e in own), sum(bool(e.get("cl")) for e in own), alone])
    lines += table(["Mod", "Addresses", "Layout fields", "In FO4-CommonLib", "In no other mod"], per_mod)
    lines += ["", "## Left, by the slice that takes it", ""]
    counts = Counter((entry["area"], entry["kind"]) for entry in left)
    areas = sorted({entry["area"] for entry in entries}, key=slice_order)
    lines += table(["Slice", *ORDER, "All"], [[area, *(counts[area, kind] for kind in ORDER), sum(counts[area, kind] for kind in ORDER)] for area in areas])
    return "\n".join(lines) + "\n"


def line(entry: Entry, status: str) -> str:
    """
    One entry as a table row: its address or field, what it is, its links, and where the mods have it.
    """
    at = entry.get("rva") or f"{entry['type'] or '?'} +{entry['offset']}"
    links = [*(f"`{name}`" for name in entry.get("cl", [])), *(f"libxse {number}" for number in entry.get("libxse", []))]
    links += [f"ID {entry['id']}"] if entry.get("id") else []
    links += [f"ledger: {status}"] if status else []
    where = "; ".join(f"{source['mod']} {source['name']} ({source['where']})".replace("  ", " ") for source in entry["sources"])
    return f"| `{at}` | {entry['kind']} | {entry.get('name', '')} | {', '.join(links)} | {where} |".replace("\n", " ")


def one_slice(entries: list[Entry], name: str, rows: Rows) -> str:
    """
    The entries of one slice: what is left first, then what FO4-CommonLib has or the ledger decided.
    """
    own = sorted((entry for entry in entries if entry["area"] == name), key=lambda entry: ORDER[entry["kind"]])
    left = [entry for entry in own if not rows.settled(entry)]
    header = ["| At | Kind | Engine's name | Links | Mods |", "|---|---|---|---|---|"]
    lines = [f"# {name}: {len(left)} of {len(own)} entries left", ""]
    for title, some in (("Left", left), ("Settled", [entry for entry in own if rows.settled(entry)])):
        lines += [f"## {title}", "", *header, *(line(entry, rows.status(entry)) for entry in some), ""]
    return "\n".join(lines)
