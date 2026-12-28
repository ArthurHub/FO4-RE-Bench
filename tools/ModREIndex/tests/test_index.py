"""The index's parts, and that the committed index is whole."""

import re
import unittest

from tools.LibxseSync import ledger
from tools.LibxseSync.tests.support import side
from tools.ModREIndex import engine, index, report

RELOCATIONS = """
namespace RE
{
    class bhkWorld
    {
    public:
        void SetA() { static REL::Relocation<func_t> func{ REL::RelocationID(11, 22) }; }
        void SetB() { static REL::Relocation<func_t> func{ REL::RelocationID(11, 22, 33) }; }
        void SetC() { static REL::Relocation<func_t> func{ REL::VariantID(11, 22, 0x1DF7120) }; }
        static constexpr REL::ID ShapeID{ 44 };
        void SetD() { static REL::Relocation<func_t> func{ REL::VariantOffset(0, 0, 0x1DF7130) }; }
    };
}
"""

SITES = """
namespace RE::HookSites
{
    inline constexpr CallSite Tick{
        REL::VariantID(11, 22, 0x1000),  // Main::OnIdle, VR: tested
        REL::VariantOffset(0x10, 0x20, 0x30),
        REL::VariantID(33, 44, 0x2000)
    };
    inline constexpr PatchSite Gate{ REL::VariantID(0, 0, 0x3000), REL::VariantOffset(0, 0, 0x8), REL::VariantBytes("", "", "74 72") };
    inline constexpr PatchSite FlatGate{ REL::VariantID(11, 22, 0), REL::VariantOffset(0x8, 0x8, 0), REL::VariantBytes("74", "74", "") };
}
"""


class Engine(unittest.TestCase):
    def test_members_by_vr_address(self):
        members = engine.commonlib_members(side(RE__A=RELOCATIONS), {11: 0x1000, 22: 0x2000, 33: 0x3000, 44: 0x4000})
        self.assertEqual(
            members,
            {
                0x1000: ["RE::bhkWorld::SetA"],
                0x3000: ["RE::bhkWorld::SetB"],
                0x4000: ["RE::A::ShapeID"],
                0x1DF7120: ["RE::bhkWorld::SetC"],
                0x1DF7130: ["RE::bhkWorld::SetD"],
            },
        )

    def test_a_site_is_at_its_function_plus_its_offset(self):
        members = engine.commonlib_members(side(RE__HookSites=SITES), {})
        self.assertEqual(members[0x1030], ["RE::HookSites::Tick"])
        self.assertIn("RE::HookSites::Tick callee", members[0x2000])
        self.assertEqual(members[0x3008], ["RE::HookSites::Gate"])
        self.assertFalse({0x8, 0x30} & members.keys())


class Parts(unittest.TestCase):
    def test_areas(self):
        areas = index.Areas()
        self.assertEqual(areas.place(["BSSoundHandle::Play"], ["kPlayer"], []), "S3")
        self.assertEqual(areas.place(["hkbRagdollDriver::driveToPose"], [], []), "Ragdoll")
        self.assertEqual(areas.place([], ["kFunc_World_CastRay"], []), "S5")
        self.assertEqual(areas.place([], [""], ["physics-interaction/input/Pipboy.cpp:12"]), "S15")
        self.assertEqual(areas.place([], ["", "unk1"], []), areas.default)

    def test_bare_function(self):
        self.assertEqual(index.bare_function("bool Actor::IsDead(Actor* a)"), "Actor::IsDead")
        self.assertEqual(index.bare_function("`anonymous_namespace'::Play(int)"), "Play")

    def test_what_settles_an_entry(self):
        rows = report.Rows(
            [
                {"kind": "fn", "name": "A", "status": "ported", "ids": {"og": 11, "vr": "id"}},
                {"kind": "global", "name": "B", "status": "pending", "ids": {"vr": "0x5B043F0"}},
                {"kind": "layout", "name": "hknpWorld", "status": "ported"},
            ]
        )
        self.assertTrue(rows.settled({"kind": "function", "rva": "0x1000", "id": 11}))
        self.assertFalse(rows.settled({"kind": "global", "rva": "0x5B043F0"}))
        self.assertTrue(rows.settled({"kind": "global", "rva": "0x1", "cl": ["RE::X"]}))
        self.assertTrue(rows.settled({"kind": "layout", "type": "hknpWorld", "offset": "0x20"}))

    def test_rows_with_several_vr_addresses(self):
        self.assertEqual(report.vr_addresses("0x37B40F8/110/128, PA 0x37B4158/170"), [0x37B40F8, 0x37B4110, 0x37B4128, 0x37B4158, 0x37B4170])
        self.assertEqual(report.vr_addresses("id"), [])
        self.assertEqual(report.vr_addresses(None), [])
        rows = report.Rows([{"kind": "fix", "name": "C", "status": "ported", "ids": {"og": 60674, "vr": "0x37B40F8/110, PA 0x37B4158"}}])
        self.assertTrue(rows.settled({"kind": "global", "rva": "0x37B4110"}))
        self.assertTrue(rows.settled({"kind": "global", "rva": "0x37B4158"}))


class Committed(unittest.TestCase):
    def setUp(self):
        self.entries = index.load()

    def test_every_entry_has_an_area_and_a_place(self):
        names = {mod.name for mod in index.read_mods()}
        for entry in self.entries:
            self.assertTrue(ledger.is_slice(entry["area"]), entry)
            self.assertIn(entry["kind"], report.ORDER)
            self.assertTrue(entry["sources"], entry)
            for source in entry["sources"]:
                self.assertIn(source["mod"], names)
                self.assertRegex(source["where"], r".+\.\w+:\d+$")

    def test_sorted_and_without_repeats(self):
        self.assertEqual(self.entries, sorted(self.entries, key=index.sort_key))
        addresses = [entry["rva"] for entry in self.entries if "rva" in entry]
        self.assertEqual(len(addresses), len(set(addresses)))
        self.assertTrue(all(re.fullmatch(r"0x[0-9A-F]+", rva) for rva in addresses))


if __name__ == "__main__":
    unittest.main()
