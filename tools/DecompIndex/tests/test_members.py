"""A member's type in FO4-CommonLib beside the one the source tree gives it."""

import unittest

from tools.DecompIndex.members import differs, is_marked, member_shape
from tools.DecompIndex.signatures import Judge
from tools.LibxseSync.tests.support import side
from tools.ReturnCheck.declared import Types
from tools.VRLayoutCheck.headers import Declared

LAYOUTS = {name: Declared(name, size) for name, size in (("NiLight", 0x1A0), ("BSLight", 0x100), ("NiPoint3", 0xC), ("NiPointer", 8), ("BSFixedString", 8))}


class Members(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.judge = Judge(Types(side(RE__Types="namespace RE { class NiLight {}; }"), LAYOUTS))

    def rule(self, ours: str, theirs: str) -> str:
        """
        The rule the two types of a member break.
        """
        return differs(self.judge, self.judge.types.shape(ours, "Actor"), ours, member_shape(theirs), "Actor")

    def test_the_same(self):
        self.assertEqual("", self.rule("float", "float"))
        self.assertEqual("", self.rule("NiLight*", "class NiLight *"))
        self.assertEqual("", self.rule("NiPointer<NiLight>", "NiLight*"))

    def test_bytes_say_nothing(self):
        for text in ("undefined4", "unsigned char[8]", "BYTE", "int:3"):
            self.assertEqual("unknown", member_shape(text).kind, text)

    def test_another_kind(self):
        self.assertEqual("kind", self.rule("float", "unsigned int"))
        self.assertEqual("kind", self.rule("float", "NiLight*"))

    def test_another_class(self):
        self.assertEqual("class", self.rule("NiPointer<NiLight>", "NiPointer<BSLight>"))
        self.assertEqual("", self.rule("NiLight*", "void*"))

    def test_a_class_for_what_has_no_type(self):
        self.assertEqual("other", self.rule("void*", "NiLight*"))
        self.assertEqual("other", self.rule("std::uint64_t", "NiLight*"))

    def test_whose_members_are_from_debug_symbols(self):
        self.assertTrue(is_marked("PC_PDB_2019"))
        self.assertFalse(is_marked("PC_PDB_2019 class name"))
        self.assertFalse(is_marked(""))


if __name__ == "__main__":
    unittest.main()
