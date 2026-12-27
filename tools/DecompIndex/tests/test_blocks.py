"""How a source file is cut into functions, and what is read from the notes beside a name."""

import unittest

from tools.DecompIndex import blocks, names

FILE = """#include "f4_common.h"

// @f4 0x140001000 0x20
namespace f4m_140001000 {
// Door::Open(bool)
void FUN_140002000(void* door);
void FUN_140003000(void*);  // Lock::Turn src: PC_PDB_2019 0x140003000

// src: reasoned; opens the door
bool TryOpen(void* door)
{
    FUN_140002000(door);
    return true;
}
}
// @f4 0x140002000 0x10
// src: PC_PDB_2019 0x140002000
void Door::Open(bool fast)
{
    TryOpen(this);
}
"""


class Blocks(unittest.TestCase):
    def test_a_file_is_cut_at_its_marks(self):
        first, second = blocks.split(FILE)
        self.assertEqual((first.address, first.line), (0x140001000, 4))
        self.assertEqual((second.address, second.line), (0x140002000, 17))
        self.assertIn("bool TryOpen", first.text)
        self.assertNotIn("Door::Open(bool fast)", first.text)

    def test_a_file_without_marks_is_one_function(self):
        (only,) = blocks.split("void f() {}\n", 0x140005000)
        self.assertEqual((only.address, only.line), (0x140005000, 1))

    def test_the_definition_is_found_and_not_a_call(self):
        first, second = blocks.split(FILE)
        self.assertEqual(first.text[blocks.definition(first.text, "TryOpen") :][:14], "TryOpen(void* ")
        self.assertIsNone(blocks.definition(second.text, "TryOpen"))
        self.assertIsNotNone(blocks.definition("A::A(int a) : b(a) {}", "A"))

    def test_the_note_of_a_name(self):
        first, second = blocks.split(FILE)
        self.assertEqual(blocks.origin(first, "TryOpen"), "reasoned; opens the door")
        self.assertEqual(blocks.origin(second, "Open"), "PC_PDB_2019 0x140002000")
        self.assertEqual(blocks.origin(blocks.Block(0x140001000, "void f() {}\n", 1), "f"), "")

    def test_the_names_comments_give_to_an_address(self):
        found = blocks.called_by_address(blocks.split(FILE)[0].text)
        self.assertEqual(found, [(0x140002000, "Door::Open", ""), (0x140003000, "Lock::Turn", "PC_PDB_2019 0x140003000")])


class Names(unittest.TestCase):
    def test_a_decorated_name_loses_the_wrapping_namespace(self):
        self.assertEqual(names.undecorate("?Stop@Sound@f4m_141ac8110@@QEAAXXZ"), "Sound::Stop")
        self.assertEqual(names.signature("?Stop@Sound@f4m_141ac8110@@QEAAX_N@Z"), "public: void Sound::Stop(bool)")
        self.assertEqual(names.undecorate("memcpy"), "memcpy")

    def test_a_placeholder_is_no_name(self):
        self.assertTrue(names.is_name("Actor::StopAttack"))
        for name in ("FUN_141ac8110", "Handle::FUN_141ac8110", "DAT_145aa4388", ""):
            self.assertFalse(names.is_name(name), name)

    def test_the_first_origin_a_note_mentions_counts(self):
        for note, kind in (
            ("PC_PDB_2019 0x140002000", "pdb"),
            ("PDB 1.10.155", "pdb155"),
            ("reasoned from PC_PDB_2019 names", "reasoned"),
            ("RTTI", "rtti"),
            ("Buffout 4", "community"),
            ("see above", "other"),
            ("", "none"),
        ):
            self.assertEqual(names.origin_kind(note), kind, note)
            self.assertIn(kind, names.KINDS)

    def test_a_name_is_split_outside_its_template_arguments(self):
        self.assertEqual(names.split("BSTArray<A::B,C>::Add"), ["BSTArray<A::B,C>", "Add"])
        self.assertEqual(names.bare("A::BSTArray<A::B>"), "BSTArray")
        self.assertEqual(names.bare("A::operator<"), "operator<")


if __name__ == "__main__":
    unittest.main()
