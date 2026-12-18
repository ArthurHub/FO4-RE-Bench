"""Finds the OG and VR side of every libxse function the ledger still has open."""

import json
from pathlib import Path

from tools.IDMatch import runs
from tools.IDMatch.exes import LIBRARIES
from tools.LibxseSync import history, ledger, pdb, trees
from tools.LibxseSync.trees import ROOT
from tools.ModREIndex.engine import read_database, read_vr_ids

BACKLOG = Path(__file__).resolve().parent / "backlog.jsonl"
# the ID ranges: OG's own, NG's, and the ones 1.11.x gave to what it moved
NG_FIRST, AE_FIRST = 2_000_000, 4_000_000


def targets(rows: list[ledger.Row], ng_of: dict[int, int]) -> list[dict[str, object]]:
    """
    The open functions with an ID, each with the IDs libxse's own ID gives away: an ID under 4M is NG's too, and a
    higher one's NG ID is in libxse's history.
    """
    found = []
    for row in rows:
        number = row.get("libxse_id", 0)
        if row["source"] != "libxse" or row["kind"] != "fn" or row["status"] not in ledger.OPEN or not number:
            continue
        ids = {"ng": number} if number < AE_FIRST else {"ng": ng_of.get(number), "ae": number}
        found.append({"name": row["name"], "libxse_id": number, "slice": row["slice"], "ids": {key: value for key, value in ids.items() if value}})
    return found


def build() -> list[dict[str, object]]:
    """
    Every target with its OG match and what is at that ID on VR. `vr` is judged when the VR library has the OG ID, and
    looked for when it doesn't. `database` is the address-library database's name there, which the matcher doesn't
    use: a different function's name asks for a look.
    """
    pairs = history.id_pairs(trees.source_path("libxse_commonlibf4"))
    found = targets(ledger.load(), {ae: ng for ng, ae in pairs if NG_FIRST <= ng < AE_FIRST <= ae})
    og, ng = (pdb.read_address_library(ROOT / "inputs" / "addresslib" / LIBRARIES[name]) for name in ("og", "ng"))
    vr, names = read_vr_ids(), read_database()
    asked = {ng[item["ids"]["ng"]] for item in found if item["ids"].get("ng") in ng}
    matches, _ = runs.run(runs.Job("ng", "og", sorted(asked), []))
    for item in found:
        item["og"] = matches.get(ng.get(item["ids"].get("ng"), 0), {"verdict": "no NG ID"})
        if item["og"]["verdict"] == "match":
            item["ids"] = {"og": item["og"]["id"], **item["ids"]}
    known = [item for item in found if item["ids"].get("og")]
    judge = {(vr[item["ids"]["og"]], og[item["ids"]["og"]]) for item in known if item["ids"]["og"] in vr}
    looked, judged = runs.run(runs.Job("og", "vr", sorted({og[item["ids"]["og"]] for item in known}), sorted(judge)))
    for item in known:
        number = item["ids"]["og"]
        if number in vr:
            item["vr"] = {"in_library": True, **judged[vr[number], og[number]]}
        else:
            item["vr"] = {"in_library": False, **looked[og[number]]}
        rva = vr.get(number) or int(item["vr"].get("rva", "0"), 16)
        if name := names.get(rva, ("", 0))[0]:
            item["vr"]["database"] = name
    return found


def save(found: list[dict[str, object]], path: Path = BACKLOG) -> None:
    """
    Writes the result, one line per function in the ledger's order.
    """
    path.write_text("".join(json.dumps(item, ensure_ascii=False, separators=(",", ":")) + "\n" for item in found), encoding="utf-8", newline="\n")
