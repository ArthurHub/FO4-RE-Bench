"""The ledger's rows, rules and checks, and the committed ledger.jsonl itself."""

import tempfile
import unittest
from pathlib import Path

from tools.LibxseSync import ledger
from tools.LibxseSync.history import Commit
from tools.LibxseSync.tests.support import side

PORTED = {
    "source": "libxse",
    "kind": "fn",
    "name": "A::Play",
    "libxse_id": 2267101,
    "slice": "S3",
    "status": "ported",
    "cl_name": "RE::A::Play",
    "ids": {"og": 55, "ng": 2267101, "vr": "id"},
    "marker": "checked",
    "evidence": [{"by": "IDMatch", "result": "sim 0.97"}],
}


def libraries(theirs: str = "func(this);", ours: str = ""):
    """
    A libxse with one function and one type, and a FO4-CommonLib with the given class body.
    """
    play = f"void Play() {{ using func_t = decltype(&A::Play); static REL::Relocation<func_t> func{{ ID::A::Play }}; {theirs} }}"
    libxse = side(include__RE__IDs="namespace RE::ID\n{\nnamespace A\n{\ninline constexpr REL::ID Play{ 2267101 };\n}\n}", include__RE__A=f"class A {{ {play} }};\nclass Extra {{ int x; }};", **{f"include__RE__{table}": "" for table in ("IDs_RTTI", "IDs_VTABLE", "IDs_NiRTTI")})
    return libxse, side(CommonLibF4__A=f"class A {{ {ours} }};", **{f"CommonLibF4__{table}": "" for table in ("RTTI_IDs", "VTABLE_IDs", "NiRTTI_IDs")})


def bound(marker: str = "  // VR: checked", ids: str = "55, 2267101") -> str:
    """
    FO4-CommonLib's binding of that function.
    """
    return f"void Play() {{ using func_t = decltype(&A::Play);\nstatic REL::Relocation<func_t> func{{ REL::RelocationID({ids}) }};{marker}\nfunc(this); }}"


class LedgerTests(unittest.TestCase):
    def test_a_row_per_item_with_the_pdb_name_as_evidence(self):
        commit = Commit("c" * 40, "2026-01-01", "fix: x", 0.5)
        found = ledger.collect(*libraries(), [commit], {2267101: "A::Play(void)"})
        self.assertEqual({row["name"]: row["kind"] for row in found.rows.values()}, {"A::Play": "fn", "Extra": "type", "c" * 40: "commit"})
        play = found.rows[("libxse", "fn", 2267101, "A::Play")]
        self.assertEqual(play["evidence"], [{"by": "PDB 1.11.221", "result": "A::Play(void)"}])
        self.assertEqual((play["status"], play["header"]), ("pending", "RE/A.h"))

    def test_update_keeps_decisions_and_is_stable(self):
        found = ledger.collect(*libraries(), [], {})
        rows = [{"source": "libxse", "kind": "type", "name": "Extra", "slice": "S4", "status": "wont-port", "note": "why"}]
        self.assertEqual([row["name"] for row in ledger.merge(rows, found)], ["A::Play"])
        self.assertEqual(ledger.merge(rows, found), [])
        self.assertEqual(rows[0]["slice"], "S4")
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "ledger.jsonl"
            ledger.save(rows, path)
            first = path.read_bytes()
            ledger.save(list(reversed(ledger.load(path))), path)
            self.assertEqual(path.read_bytes(), first)

    def test_schema_problems(self):
        self.assertEqual(ledger.problems(PORTED), [])
        self.assertEqual(ledger.problems({**PORTED, "slice": "S19"}), [])
        self.assertEqual(ledger.problems({**PORTED, "slice": "S31"}), [])
        for change, problem in (
            ({"slice": "S16"}, "slice S16"),
            ({"slice": "S32"}, "slice S32"),
            ({"status": "done"}, "status done"),
            ({"marker": "ok"}, "marker ok"),
            ({"evidence": []}, "ported without evidence"),
            ({"status": "cl-correct"}, "cl-correct without a note"),
            ({"evidence": [{"by": "probe a/b", "result": "pass"}]}, "evidence without runtime"),
            ({"typo": 1}, "unknown field typo"),
            ({"kind": "hook-site"}, "kind hook-site"),
        ):
            self.assertIn(problem, ledger.problems(PORTED | change))
        self.assertEqual(ledger.problems({"source": "mod:ROCK", "kind": "hook-site", "name": "x", "slice": "ragdoll", "status": "pending"}), [])

    def test_an_own_finding_needs_no_libxse_id(self):
        row = {"source": "re", "kind": "fn", "name": "A::Play (11)", "slice": "audit", "status": "exists"}
        self.assertEqual(ledger.problems(row), [])
        self.assertIn("no libxse_id", ledger.problems(row | {"source": "libxse"}))
        self.assertIn("source other", ledger.problems(row | {"source": "other"}))

    def test_check_finds_a_missing_row_and_an_open_row_that_is_done(self):
        found = ledger.collect(*libraries(), [], {})
        rows = list(found.rows.values())
        self.assertEqual(ledger.check(rows, found), [])
        self.assertEqual(ledger.check(rows[1:], found), [f"{rows[0]['kind']} {rows[0]['name']}: no row, run update"])
        done = ledger.collect(*libraries(ours=bound()), [], {})
        self.assertEqual(ledger.check(rows, done), ["fn A::Play: pending, but FO4-CommonLib has it or libxse dropped it"])

    def test_check_holds_a_ported_row_to_the_header_and_to_libxse(self):
        def check(ours: str, **libxse: str) -> list[str]:
            found = ledger.collect(*libraries(ours=ours, **libxse), [], {})
            return ledger.check([row for row in found.rows.values() if row["kind"] == "type"] + [row], found)

        row = dict(PORTED)
        ledger.merge([row], ledger.collect(*libraries(ours=bound()), [], {}))
        self.assertIn("src_hash", row)
        self.assertEqual(check(bound()), [])
        self.assertEqual(check(bound("")), ["fn A::Play: the marker is missing, the ledger says checked"])
        self.assertEqual(check(bound(ids="56, 2267101")), ["fn A::Play: A::Play doesn't bind [55, 2267101]"])
        self.assertEqual(check(bound(), theirs="return func(this);"), ["fn A::Play: libxse changed it after it was ported"])

    def test_slice_rules(self):
        rules = ledger.SliceRules()
        for name, slice_ in (
            ("BSSoundHandle::Play", "S3"),
            ("hknpConvexShape::CreateFromAabb", "S6"),
            ("hknpBSWorld::SetBodyKeyframed", "S7"),
            ("hknpBSWorld::SetBodyVelocity", "S5"),
            ("ActorKill::Event", "S10"),
            ("NiTransform::Invert", "S2"),
            ("GridCellArray::Get", "S13"),
            ("SomethingNew", "S18"),
        ):
            self.assertEqual(rules.place(name), slice_, name)
        self.assertTrue(all(ledger.is_slice(slice_) for slice_, _ in rules.rules))


class CommittedLedgerTests(unittest.TestCase):
    def test_every_row_is_valid_unique_and_in_its_place(self):
        rows = ledger.load()
        self.assertTrue(rows)
        self.assertEqual([(row["name"], ledger.problems(row)) for row in rows if ledger.problems(row)], [])
        keys = [ledger.key(row) for row in rows]
        self.assertEqual(len(keys), len(set(keys)))
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "ledger.jsonl"
            ledger.save(rows, path)
            self.assertEqual(path.read_text(encoding="utf-8"), ledger.LEDGER.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
