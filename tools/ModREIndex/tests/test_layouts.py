"""Which numbers are struct offsets, and which type and FO4-CommonLib member they belong to."""

import unittest

from tools.LibxseSync.tests.support import side
from tools.ModREIndex import engine, layouts

HEADER = """
namespace RE
{
    class hknpWorld
    {
    public:
        // members
        hkArray<hknpBody> bodies;  // 020
        std::uint64_t     unk150;  // 150
    };
    static_assert(sizeof(hknpWorld) == 0x700);

    struct VRPlayerNodes
    {
        NiNode* primaryWandNode;  // 6F0
        NiNode* otherNode;        // 6F8
    };
}
"""


class Layouts(unittest.TestCase):
    def setUp(self):
        self.types = engine.Types([side(RE__World=HEADER)], {"PlayerCharacter", "hknpMotion", "Index::Entry", "Index"})

    def fields(self, text: str) -> list[tuple[str, int, str]]:
        return [(item.type, item.offset, item.name) for item in layouts.scan_source(self.types, "a.h", text)]

    def test_offset_constants(self):
        self.assertEqual(self.fields("constexpr std::uintptr_t kHknpWorld_ModifierManager = 0x150;"), [("hknpWorld", 0x150, "ModifierManager")])
        self.assertEqual(self.fields("constexpr std::uintptr_t kMotion_PropertiesId = 0x38;"), [("hknpMotion", 0x38, "PropertiesId")])
        self.assertEqual(self.fields("constexpr std::uintptr_t kDeviceOffset = 0x48;"), [("", 0x48, "DeviceOffset")])
        self.assertEqual(self.fields("constexpr std::uint32_t kRT_ScopeLens = 0x62; constexpr int kLimit = 0x40;"), [])

    def test_asserts_and_commented_structs(self):
        self.assertEqual(
            self.fields("static_assert(offsetof(RE::hknpWorld, bodies) == 0x20 && sizeof(hknpWorld) == 0x700);"),
            [("hknpWorld", 0x20, "bodies"), ("hknpWorld", 0x700, "sizeof")],
        )
        self.assertEqual(self.fields("struct hknpWorld\n{\n    int a;  // 00\n    int b;  // 04\n};"), [("hknpWorld", 0, "a"), ("hknpWorld", 4, "b")])

    def test_a_mods_own_struct_is_no_game_type(self):
        self.assertEqual(self.fields("struct Entry\n{\n    int a;  // 00\n    int b;  // 04\n};\nstatic_assert(sizeof(Entry) == 8);"), [])

    def test_doc_table_under_a_type(self):
        text = "## The `PlayerCharacter` nodes\n\n| Offset | Node |\n|---|---|\n| `+0x6F0` | `primaryWandNode` |\n\n## Other\n\n| Offset | Node |\n|---|---|\n| `+0x10` | `x` |\n"
        self.assertEqual([(f.type, f.offset, f.name) for f in layouts.scan_doc(self.types, "a.md", text)], [("PlayerCharacter", 0x6F0, "primaryWandNode")])

    def test_members_are_linked_by_name_and_offset(self):
        self.assertEqual(self.types.member("hknpWorld", 0x20, "m_bodies"), ["RE::hknpWorld::bodies"])
        self.assertEqual(self.types.member("hknpWorld", 0x20, "filter"), [])
        self.assertEqual(self.types.member("PlayerCharacter", 0x6F0, "primaryWandNode"), ["RE::VRPlayerNodes::primaryWandNode"])
        self.assertEqual(self.types.member("hknpWorld", 0x700, "sizeof"), ["sizeof(RE::hknpWorld)"])


if __name__ == "__main__":
    unittest.main()
