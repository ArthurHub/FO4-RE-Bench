"""Known facts of the real index at the fixed commit. Skipped until it is built; it takes about 5 seconds."""

import unittest

from tools.DecompIndex import index, lookup, names
from tools.DecompIndex.resolve import resolve


@unittest.skipUnless(index.is_ready(), "run `py -3.13 tools/DecompIndex/decomp_index.py name BSSoundHandle` once, which builds the index")
class Baseline(unittest.TestCase):
    def test_how_much_there_is(self):
        database = index.connect()
        self.assertEqual(database.execute("select count(*) from function").fetchone(), (269826,))
        kinds = dict(database.execute("select kind, count(*) from function group by kind"))
        self.assertEqual((kinds["pdb"], kinds["pdb155"], kinds["reasoned"]), (50937, 624, 2923))
        self.assertLessEqual(kinds.keys(), {"", *names.KINDS})

    def test_a_function_by_its_id(self):
        text = lookup.show("1340948", resolve("1340948", "og"), False, 200)
        self.assertIn("1.10.163 0x1ac8110 ID 1340948 BSSoundHandle::Stop, 48 bytes", text)
        self.assertIn("src/f4staging/f4blk_141ac0000_8_o2.cpp:84", text)
        self.assertIn("... 4 lines", text)

    def test_a_name_marked_as_from_debug_symbols(self):
        self.assertEqual(index.names_of(0xE01170)[0][:3], ("Actor::StopAttack", "own", "pdb"))
        self.assertIn("PlayerCamera::SetEnabled [pdb", lookup.find("^PlayerCamera::SetEnabled$", ["pdb"], 10)[0])

    def test_who_refers_to_a_function(self):
        self.assertIn("82 refer to it", lookup.neighbours("1340948", resolve("1340948", "og"), True, 5))
        self.assertIn("BSAudioManager", lookup.neighbours("1340948", resolve("1340948", "og"), False, 5))

    def test_a_class_with_an_offset_the_exe_confirms(self):
        copies = index.by_class("BSLightingShaderProperty")["BSLightingShaderProperty"]
        found = {member.offset for copy in copies for member in index.unpack(copy[0]) if "stencil" in member.name.lower()}
        self.assertEqual(found - {None}, {0xE2})


if __name__ == "__main__":
    unittest.main()
