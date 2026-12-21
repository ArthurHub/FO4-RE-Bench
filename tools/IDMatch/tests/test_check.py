"""What the check reads from the headers, and which of it counts as a problem."""

import tempfile
import unittest
from pathlib import Path

from tools.IDMatch import backlog, check
from tools.LibxseSync.tests.support import side

HEADER = """
namespace RE
{
    class Actor
    {
    public:
        void A()
        {
            using func_t = decltype(&Actor::A);
            static REL::Relocation<func_t> func{ REL::RelocationID(11, 2000022) };
        }
        static Actor* GetSingleton()
        {
            static REL::Relocation<Actor**> singleton{ REL::RelocationID(12, 2000023, 12, 4000024) };
            return *singleton;
        }
        void B() { static REL::Relocation<func_t> func{ REL::VariantID(13, 2000025, 0x123456) }; }
        void C() { static REL::Relocation<func_t> func{ REL::Offset(0x123456) }; }
    };
}
"""


class Reading(unittest.TestCase):
    def bindings(self, text: str = HEADER) -> list[check.Binding]:
        return check.read_bindings(side(RE__Bethesda__Actor=text), tables=False)

    def test_ids_per_runtime(self):
        found = {item.name: (item.ids, item.callable) for item in self.bindings()}
        self.assertEqual(
            found,
            {
                "Actor::A": ({"og": 11, "ng": 2000022, "ae": 2000022}, True),
                "Actor::GetSingleton": ({"og": 12, "ng": 2000023, "ae": 4000024}, False),
                "Actor::B": ({"og": 13, "ng": 2000025, "ae": 2000025}, True),
            },
        )

    def test_the_id_for_vr_alone(self):
        self.assertEqual({item.name: item.vr for item in self.bindings()}, {"Actor::A": 0, "Actor::GetSingleton": 12, "Actor::B": 0})

    def test_only_what_changed(self):
        before = self.bindings()
        now = self.bindings("// a line more\n" + HEADER.replace("11, 2000022", "11, 2000099"))
        self.assertEqual([item.name for item in check.changed(now, before)], ["Actor::A"])

    def test_headers_by_path_or_its_end(self):
        found = self.bindings()
        self.assertEqual(len(check.in_headers(found, ["Bethesda/Actor.h"])), 3)
        self.assertEqual(check.in_headers(found, ["Bethesda/Actors.h"]), [])

    def test_bethesdas_name(self):
        self.assertTrue(check.other_name("CombatFormulas::CalculateAimModelWobble", "CombatFormulas::CalcWeaponDamage(TESForm*,float)"))
        self.assertFalse(check.other_name("Actor::IsDead", "Actor::IsDeadOrDying(bool)"))
        self.assertFalse(check.other_name("NiNode::Create", "NiNode::NiNode(uint)"))


class Accepted(unittest.TestCase):
    ENTRY = {"name": "Actor::A", "ids": {"og": 11, "ng": 2000022}, "reason": "inlined", "evidence": "read"}

    def test_a_verdict_is_accepted_by_name_and_both_ids(self):
        item = check.Binding("RE/Bethesda/Actor.h", 1, "Actor::A", True, {"og": 11, "ng": 2000022, "ae": 2000022})
        self.assertTrue(check.is_accepted(item, "og", "ng", [self.ENTRY]))
        self.assertFalse(check.is_accepted(item, "ng", "ae", [self.ENTRY]))
        moved = check.Binding("RE/Bethesda/Actor.h", 1, "Actor::A", True, {"og": 11, "ng": 2000099, "ae": 2000099})
        self.assertFalse(check.is_accepted(moved, "og", "ng", [self.ENTRY]))
        other = check.Binding("RE/Bethesda/Actor.h", 1, "Actor::B", True, {"og": 11, "ng": 2000022, "ae": 2000022})
        self.assertFalse(check.is_accepted(other, "og", "ng", [self.ENTRY]))

    def test_an_entry_needs_its_reason_and_evidence(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "accepted.toml"
            path.write_text('[[accepted]]\nname = "Actor::A"\nids = { og = 11, ng = 2000022 }\nreason = "inlined"\n', encoding="utf-8")
            with self.assertRaises(ValueError):
                check.read_accepted(path)
            path.write_text(path.read_text(encoding="utf-8") + 'evidence = "read"\n', encoding="utf-8")
            self.assertEqual(check.read_accepted(path), [self.ENTRY])

    def test_the_repos_entries_are_complete(self):
        self.assertTrue(all(entry["evidence"] for entry in check.read_accepted()))


class Backlog(unittest.TestCase):
    def test_targets(self):
        row = {"source": "libxse", "kind": "fn", "slice": "S3", "status": "pending"}
        rows = [
            {**row, "name": "A", "libxse_id": 2000022},
            {**row, "name": "B", "libxse_id": 4000024},
            {**row, "name": "C", "libxse_id": 0},
            {**row, "name": "D", "libxse_id": 2000023, "status": "ported"},
        ]
        found = backlog.targets(rows, {4000024: 2000023})
        self.assertEqual([(item["name"], item["ids"]) for item in found], [("A", {"ng": 2000022}), ("B", {"ng": 2000023, "ae": 4000024})])


if __name__ == "__main__":
    unittest.main()
