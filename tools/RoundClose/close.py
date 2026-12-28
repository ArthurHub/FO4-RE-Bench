"""The two writes that close a round: the headers' `// VR:` markers from the probes' results, and the drafts' rows with
their proof into the ledger. Both work on copies and return what they would change; only the command line writes."""

import re
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path

from tools.LibxseSync import compare, ledger
from tools.LibxseSync.compare import Marked, Side
from tools.RoundClose.rows import CLOSED, Draft, Results, judges, label, passed, runtime

# a hook site names its function before the marker
CHECKED = re.compile(r"(//.*?\bVR: )checked\b")
# how the ledger's notes of FO4-CommonLib's own errors start
OWN = "FO4-CommonLib's own error"
LAYOUT_PROOF = "no error on the four exes, or one accepted with its reason"


@dataclass
class Plan:
    """
    What a step would do: `done` for each change, `notes` to read, and `problems` that keep it from being written.
    """

    done: list[str] = field(default_factory=list)
    notes: list[str] = field(default_factory=list)
    problems: list[str] = field(default_factory=list)

    def text(self) -> str:
        """
        The changes counted and the notes and problems in full.
        """
        lines = [f"  {line}" for line in self.done]
        lines += [f"note: {line}" for line in self.notes] + [f"PROBLEM: {line}" for line in self.problems]
        return "\n".join(lines)


def marked_by_name(side: Side) -> dict[str, list[Marked]]:
    """
    The headers' markers by the function or variable they stand by.
    """
    found: dict[str, list[Marked]] = {}
    for item in compare.marked_lines(side):
        found.setdefault(item.name, []).append(item)
    return found


def markers(row: Draft, known: dict[str, list[Marked]]) -> list[Marked]:
    """
    The markers of what a row names: by its name in FO4-CommonLib and its IDs, as the ledger's check looks them up. For
    a type, those of the functions inside it, or next to it in its namespace, that hold the row's IDs.
    """
    name = re.sub(r" ?\(.*$", "", str(row.get("cl_name") or "")).removeprefix("RE::")
    wanted = ledger.wanted_numbers({"ids": row.get("ids") or {}})
    here = known.get(name, [])
    if holding := [item for item in here if wanted and wanted <= item.values]:
        return holding
    if wanted and name:
        for scope in (name, name.rpartition("::")[0]):
            if inside := [item for other, some in known.items() if scope and other.startswith(f"{scope}::") for item in some if wanted <= item.values]:
                return inside
    # a name can have overloads, each with IDs of its own
    return here if not wanted else []


def mark(drafts: list[Draft], side: Side, folder: Path, results: Results) -> tuple[dict[Path, bytes], Plan]:
    """
    The headers with `checked` turned into `tested` for each ported row a probe of which passed on VR. Another marker is
    left alone, and so is `checked` when the draft's word for the proof is too weak for `tested`. Returns the changed files
    with their new content.
    """
    plan, known, files = Plan(), marked_by_name(side), {}
    for row in drafts:
        if row["status"] != "ported" or not passed(row, "vr", results):
            continue
        found = markers(row, known)
        if not found and (row["kind"] in ("fn", "global", "hook-site") or any((row.get("ids") or {}).values())):
            (plan.problems if row["kind"] in ("fn", "global", "hook-site") else plan.notes).append(f"{label(row)}: no `// VR:` marker by {row.get('cl_name')} with its IDs")
        open_ones = [item for item in found if item.marker == "checked"]
        if open_ones and row["kind"] in ledger.PROVEN and row["kind"] != "hook-site":
            word = proof_kind(row.get("proof"))
            if not word:
                plan.problems.append(f"{label(row)}: no word for its proof: is it effect, partial, watched, result or ran?")
                continue
            if word in ledger.WEAK:
                plan.notes.append(f"{label(row)}: proof {word}: it stays `checked`")
                continue
        for item in open_ones:
            path = folder / item.file
            lines = files.setdefault(path, path.read_bytes()).split(b"\n")
            line = lines[item.line - 1].decode("utf-8")
            changed = CHECKED.sub(r"\1tested", line)
            if changed != line:
                lines[item.line - 1] = changed.encode("utf-8")
                files[path] = b"\n".join(lines)
                plan.done.append(f"tested: {item.name} ({item.file.rpartition('/')[2]}:{item.line}), {', '.join(name for name, _ in passed(row, 'vr', results))}")
    return {path: content for path, content in files.items() if content != path.read_bytes()}, plan


def find(draft: Draft, rows: list[ledger.Row]) -> list[ledger.Row]:
    """
    The ledger rows a draft is about: by kind and name, and by ID and source where it gives them.
    """
    found = [row for row in rows if row["name"] == draft["name"] and row["kind"] == draft["kind"]]
    if "libxse_id" in draft:
        found = [row for row in found if row.get("libxse_id") == draft["libxse_id"]]
    if len(found) > 1 and draft.get("source"):
        found = [row for row in found if row["source"] == draft["source"]]
    return found


def proof(draft: Draft, results: Results, commit: str, layout_checked: bool, plan: Plan) -> list[dict[str, str]]:
    """
    A draft's evidence: what the exes show, its own entries, each probe that passed on each exe, and VRLayoutCheck's
    verdict on a fix when the caller says that it passed. Notes the probes that didn't pass.
    """
    found = [{"by": "exe", "result": draft["exe"]}] if draft.get("exe") else []
    found += [item for item in draft.get("evidence") or [] if item.get("result") != draft.get("exe")]
    if draft["status"] == "pending":
        return found
    for exe, some in (draft.get("by") or {}).items():
        if some and ledger.lacks(draft, exe):
            plan.notes.append(f"{label(draft)}: no evidence on {exe} from {', '.join(some)}: the row has no ID there")
    named = list(dict.fromkeys(name for exe in results for name in judges(draft, exe)))
    for name in named:
        for exe, probes in results.items():
            if name not in judges(draft, exe) or name not in probes:
                continue
            if probes[name].status == "passed":
                found.append({"by": f"probe {name}", "runtime": runtime(exe), "date": probes[name].at[:10], "commit": commit, "result": "pass"})
            else:
                plan.notes.append(f"{label(draft)}: {name} {probes[name].status} on {exe}: {probes[name].message[:120]}")
        if not any(name in probes for probes in results.values()):
            plan.problems.append(f"{label(draft)}: {name} has no result on any exe")
    if draft["status"] == "ported" and named and not any(passed(draft, exe, results) for exe in results):
        plan.problems.append(f"{label(draft)}: ported, but none of its probes passed")
    if layout_checked and draft["status"] == "ported" and draft["kind"] == "fix":
        found.append({"by": "VRLayoutCheck", "result": f"check at {commit}: {LAYOUT_PROOF}"})
    return found


def proof_kind(said: object) -> str:
    """
    The kind in a draft's or a row's word for its proof, which is the kind itself or a dict; empty without one.
    """
    return str(said.get("kind", "")) if isinstance(said, dict) else str(said or "")


def rate(draft: Draft, row: ledger.Row, results: Results) -> ledger.Row | None:
    """
    How well a tested row is proven: the draft's word for it, with the probe filled in, or what the row says already. A
    weak word doesn't replace what the row says. A hook site needs no word: its probe reads the site.
    """
    word = draft.get("proof")
    if proof_kind(word) in ledger.WEAK and row.get("proof"):
        word = None
    said = word or row.get("proof") or ({"kind": "site"} if draft["kind"] == "hook-site" else None)
    if row.get("marker") != "tested" or not said:
        return None
    said = {"kind": said} if isinstance(said, str) else dict(said)
    if "by" not in said and said.get("kind") not in ("mod", "none"):
        said |= {"by": name for name, _ in passed(draft, "vr", results)[:1]}
    return {name: said[name] for name in (*ledger.PROOF_FIELDS, *said) if name in said}


def close(drafts: list[Draft], rows: list[ledger.Row], side: Side, results: Results, commit: str, layout_checked: bool = False) -> Plan:
    """
    Puts the drafts into the ledger's rows, which it changes in place. A row's marker is the header's.
    """
    plan, known = Plan(), marked_by_name(side)
    for name, count in Counter(label(draft) + (f" {draft['libxse_id']}" if "libxse_id" in draft else "") for draft in drafts).items():
        if count > 1:
            plan.problems.append(f"{name}: {count} drafts")
    for draft in drafts:
        found = find(draft, rows)
        if not found and draft.get("new"):
            found = [{"source": draft.get("source", "libxse"), "kind": draft["kind"], "name": draft["name"], "slice": draft.get("slice", ""), "status": "pending"}]
            found[0] |= {name: draft[name] for name in ("header", "libxse_id") if draft.get(name)}
            rows.append(found[0])
        if len(found) != 1:
            why = "no such row, and the draft isn't new" if not found else f"{len(found)} rows: give libxse_id or source"
            plan.problems.append(f"{label(draft)}: {why}")
            continue
        (row,), before = found, found[0]["status"]
        old = dict(row)
        if before in CLOSED and draft["status"] not in CLOSED and not draft.get("reopen"):
            plan.problems.append(f"{label(draft)}: is {before}, the draft says {draft['status']}: drop it, or give it reopen")
            continue
        note = str(draft.get("note") or "")
        if draft["kind"] == "fix" and (draft.get("new") or str(row.get("note", "")).startswith(OWN)) and not note.startswith(OWN):
            note = f"{OWN}: {note}" if note else OWN
        if note:
            row["note"] = note
        elif before == "pending" and draft["status"] == "ported":
            row.pop("note", None)
        if any((draft.get("ids") or {}).values()):
            row["ids"] = draft["ids"]
        if draft.get("cl_name"):
            row["cl_name"] = draft["cl_name"]
        if here := markers(row, known):
            row["marker"] = here[0].marker
        elif draft.get("marker"):
            row["marker"] = draft["marker"]
        row["status"] = draft["status"]
        if proven := rate(draft, row, results):
            row["proof"] = proven
        if isinstance(draft.get("proof"), dict) and "kept" in draft["proof"]:
            plan.problems.append(f"{label(draft)}: only a row from before the rule has kept in its proof")
        # the draft's own IDs can be missing where the row has them
        new = [item for item in proof({**draft, "ids": row.get("ids")}, results, commit, layout_checked, plan) if item not in row.get("evidence", [])]
        if new:
            row["evidence"] = [*row.get("evidence", []), *new]
        plan.problems += [f"{label(draft)}: {problem}" for problem in ledger.problems(row)]
        if row == old and not draft.get("new"):
            continue
        plan.done.append(f"{label(draft)}: {before if not draft.get('new') else 'new'} -> {draft['status']}, {len(new)} more evidence" + (f", {row['marker']}" if row.get("marker") else ""))
    return plan
