"""The report of a comparison: a summary table, then what each comparison found, as Markdown."""

from tools.LibxseSync import compare
from tools.LibxseSync.compare import Side
from tools.LibxseSync.history import Commit


def hexed(value: int | str) -> str:
    """
    A value in hex when it is a number, as the headers' comments write offsets.
    """
    return f"0x{value:X}" if isinstance(value, int) and value >= 0 else str(value)


def some(items: list, limit: int = 8) -> str:
    """
    The items joined, with how many more there are past the limit.
    """
    text = ", ".join(str(item) for item in items[:limit])
    return f"{text}, and {len(items) - limit} more" if len(items) > limit else text


def build(libxse: Side, commonlib: Side, commits: list[Commit]) -> str:
    """
    Runs every comparison and returns the report.
    """
    entries = compare.read_ids(libxse.tree)
    bound = compare.numbers(commonlib.tree)
    missing_ids = [entry for entry in entries if entry.id and entry.id not in bound]
    placeholders = [entry for entry in entries if not entry.id]
    same, moved, missing_types = compare.match_types(libxse, commonlib)
    pairs = {**same, **moved}
    found = compare.relocations(commonlib)
    users = compare.id_users(libxse, entries)
    conflicts = compare.id_conflicts(entries, users, found, bound)
    swapped = compare.swapped_ids(entries, users, found)
    signed, signatures = compare.signature_differences(libxse, commonlib, entries, found)
    sized, sizes = compare.size_differences(libxse, commonlib)
    enumerated, enums = compare.enum_differences(libxse, commonlib, pairs)
    offsets, slots, unnamed = compare.layout_differences(libxse, commonlib, pairs)
    tagged, tags = compare.tag_differences(libxse, commonlib, pairs)
    helpers = compare.helper_differences(libxse, commonlib, pairs, entries)
    free = compare.free_function_differences(libxse, commonlib, entries)
    tables = compare.table_differences(libxse.tree, commonlib.tree)

    out = [f"# {libxse.tree.label()} against {commonlib.tree.label()}", ""]
    out += ["| Comparison | libxse has, FO4-CommonLib lacks or differs | Compared |", "|---|---|---|"]
    rows = [
        ("Types", len(missing_types), f"{len(libxse.types)}, {len(moved)} of them moved"),
        ("Function IDs", len(missing_ids), f"{len(entries)} entries, {len(placeholders)} placeholders"),
        ("One name bound to different IDs", len(conflicts), ""),
        ("One ID bound to different functions", len(swapped), ""),
        ("Signatures behind one ID", len(signatures), signed),
        ("Struct sizes", len(sizes), sized),
        ("Member offsets (classes)", len(offsets), ""),
        ("Virtual slots (classes)", len(slots), ""),
        ("Unnamed fields libxse names", len(unnamed), ""),
        ("Enums", len(enums), enumerated),
        ("`FORM_ID` / `TYPE` tags", len(tags), tagged),
        ("Member functions without an ID", len(helpers), ""),
        ("Free functions without an ID", len(free), ""),
        *((f"{kind} table names", len(table["missing"]), f"{table['libxse']} / {table['commonlib']} entries") for kind, table in tables.items()),
        ("Fix-like commits since the fork", len(commits), ""),
    ]
    out += [f"| {name} | {count} | {note} |" for name, count, note in rows]

    out += ["", "## Missing IDs", "", "| ID | Name | Used by | Comment |", "|---|---|---|---|"]
    out += [
        f"| {entry.id or 'placeholder'} | `{entry.name}` | {', '.join(dict.fromkeys(f.file for f in users.get(entry.name, []))) or 'no function: the ID only'} | {entry.comment} |"
        for entry in [*missing_ids, *placeholders]
    ]
    out += ["", "## Missing types", "", "| Type | Kind | Header |", "|---|---|---|"]
    out += [f"| `{name}` | {libxse.types[name].kind} | {libxse.types[name].file} |" for name in missing_types]
    out += ["", "## Types at another place in FO4-CommonLib", ""]
    out += [f"- `{name}`: `{other}`" for name, other in moved.items()]
    out += ["", "## One name bound to different IDs", ""]
    out += [f"- `{entry.name}`: libxse {entry.id}, FO4-CommonLib {some([f'{r.form}({str(r.values)[1:-1]}) {r.file}:{r.line}' for r in hits])}" for entry, hits in conflicts]
    out += ["", "## One ID bound to different functions", ""]
    out += [f"- {entry.id}: libxse `{entry.name}`, FO4-CommonLib {some([f'`{r.function.qualified()}` {r.file}:{r.line}' for r in hits])}" for entry, hits in swapped]
    out += ["", "## Signatures", ""]
    for value, theirs, ours in signatures:
        out += [f"- {value} `{theirs.qualified()}({', '.join(theirs.params)})`", f"  - FO4-CommonLib: `{ours.qualified()}({', '.join(ours.params)})`, {ours.file}:{ours.line}"]
    out += ["", "## Sizes", ""]
    out += [f"- `{name}`: libxse {some([hexed(n) for n in left])}, FO4-CommonLib {some([hexed(n) for n in right])}" for name, left, right in sizes]
    out += ["", "## Member offsets", ""]
    out += [f"- `{name}`: {some([f'`{member}` {hexed(left)} / {hexed(right)}' for member, left, right in moves])}" for name, moves in offsets]
    out += ["", "## Virtual slots", ""]
    out += [f"- `{name}`: {some([f'`{method}` {some(list(map(hexed, left)))} / {some(list(map(hexed, right)))}' for method, left, right in found_slots])}" for name, found_slots in slots]
    out += ["", "## Unnamed fields", ""]
    out += [f"- `{name}::{ours}` at {hexed(offset)}: libxse `{kind} {theirs}`" for name, ours, offset, theirs, kind in unnamed]
    out += ["", "## Enums", ""]
    for enum in enums:
        parts = [f"libxse only: {some([f'{n} = {v}' for n, v in enum['libxse_only'].items()])}"] if enum["libxse_only"] else []
        parts += [f"FO4-CommonLib only: {some([f'{n} = {v}' for n, v in enum['cl_only'].items()])}"] if enum["cl_only"] else []
        parts += [f"values: {some([f'{n} {left} / {right}' for n, (left, right) in enum['values'].items()])}"] if enum["values"] else []
        out.append(f"- `{enum['name']}`: {'; '.join(parts)}")
    out += ["", "## Tags", "", *(f"- `{name}`: {left} / {right}" for name, left, right in tags)]
    out += ["", "## Functions without an ID", ""]
    out += [f"- `{function.qualified()}` {function.file}:{function.line}" for function in [*helpers, *free]]
    out += ["", "## Fix-like commits", "", "| Commit | Date | In FO4-CommonLib | Subject |", "|---|---|---|---|"]
    out += [f"| {c.hash[:8]} | {c.date} | {'' if c.score is None else f'{c.score:.0%}'} | {c.subject} |" for c in commits]
    return "\n".join(out) + "\n"
