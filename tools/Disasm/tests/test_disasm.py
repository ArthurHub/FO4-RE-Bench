"""Reading, listing and searching code, on a made-up exe."""

import unittest
from unittest import mock

from tools.Disasm import listing, reader, search
from tools.Disasm.tests.support import DATA, code
from tools.LibxseSync.trees import SourceError


class Disasm(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        for name, names in (("database", {1: "Thing::Run(int)", 2: "Thing::Stop(void)"}), ("public_names", {2000001: "Other::Run(void)"})):
            patch = mock.patch.object(reader, name, lambda names=names: names)
            patch.start()
            cls.addClassCleanup(patch.stop)
        cls.code = code()

    def test_a_target_is_an_id_or_an_address(self):
        self.assertEqual([self.code.resolve(text) for text in ("1", "0x1000", "0x140001000")], [0x1000] * 3)
        for wrong in ("9", "0x900000", "Run"):
            with self.assertRaises(SourceError):
                self.code.resolve(wrong)

    def test_a_listing_names_what_it_points_at(self):
        text = listing.show(self.code, "1", 100)
        self.assertIn("--- og 1 0x1000 1 Thing::Run(int), 4 instructions", text)
        self.assertIn("0x1005 call 0x1020  ; 2 Thing::Stop(void)", text)
        self.assertIn("; 0x2000 3 string some text", text)
        self.assertIn("cut at 2", listing.show(self.code, "1", 2))

    def test_grep_keeps_what_matches(self):
        text = listing.show(self.code, "1", 100, "^call")
        self.assertIn("1 match", text)
        self.assertNotIn("mov", text)
        self.assertIn("mov edx, 7", listing.show(self.code, "1", 100, "^call", context=1))

    def test_an_address_inside_a_function_shows_its_rest(self):
        text = listing.show(self.code, "0x1005", 100)
        self.assertIn("(inside 0x1000 1 Thing::Run(int)), 3 instructions", text)

    def test_callers_with_their_arguments(self):
        text = search.callers(self.code, "2", ["rdx", "r8"], 100)
        self.assertIn("call 0x1005 in 0x1000+5 1 Thing::Run(int) | mov edx, 7 | r8 ?", text)

    def test_callers_finds_a_jump_in_code_only_a_vtable_leads_to(self):
        text = search.callers(self.code, "2", [], 100)
        self.assertIn("jmp 0x1034 in 0x1030+4 (no ID, no caller, vtable Thing+0x0 slot 0x0)", text)
        self.assertIn("2 calls, 1 pointers to it", text)
        self.assertIn("pointer 0x2018 vtable Thing+0x0 slot 0x1", text)

    def test_references(self):
        self.assertIn("0x100a in 0x1000+a 1 Thing::Run(int) | mov rax, qword ptr [rip + 0xfef]", search.references(self.code, DATA, DATA + 1, 100))
        self.assertIn("(+4)", search.references(self.code, DATA - 4, DATA + 1, 100))
        self.assertEqual(search.strings(self.code, "me te"), [DATA])
        self.assertEqual(search.strings(self.code, "absent"), [])

    def test_uses(self):
        self.assertIn("1 instructions match in 2 functions", search.uses(self.code, 0x1000, 0x1040, r"edx, 7", 100))
        with self.assertRaises(SourceError):
            search.uses(self.code, 0x1800, 0x1900, "x", 100)

    def test_slots_end_where_the_pointers_do(self):
        text = search.slots(self.code, "Thing", "0x0", 0, 100, 1)
        self.assertIn(": 2 slots", text)
        self.assertIn("01 0x1020 2 Thing::Stop(void) | ret", text)
        with self.assertRaises(SourceError):
            search.slots(self.code, "Thing", "0x10", 0, 100, 0)

    def test_a_prologue_covers_a_jump(self):
        self.assertEqual(search.prologue(self.code, 0x1000), "BA 07 00 00 00")
        self.assertIn("can't be moved: call 0x1020", search.prologue(self.code, 0x1005))

    def test_a_build_against_itself_and_another(self):
        self.assertEqual(listing.compare(self.code, "1", code("vr"), "1", 10)[1], False)
        text, differ = listing.compare(self.code, "1", self.code, "2", 10)
        self.assertTrue(differ)
        self.assertIn("- 0x1005 call 0x1020", text)

    def test_names(self):
        self.assertEqual(search.named("::Run"), [(1, "1.10.163, VR", "Thing::Run(int)"), (2000001, "1.10.984, 1.11.x", "Other::Run(void)")])

    def test_a_hint_says_what_it_is_and_nothing_else_reads_the_list(self):
        exe = code("ae")
        exe.exe.by_address[0x1000] = 2000001
        with mock.patch.object(reader, "hint_names", lambda: {0x1000: "Guess::Run(void)", 0x1020: "Guess::Stop(void)"}):
            self.assertEqual(search.hinted(exe, "0x1005"), ["hint 2000001 0x1000 Guess::Run(void) | the 1.11.221 list has Other::Run(void)"])
            self.assertEqual(len(search.hinted(exe, "^Guess::")), 2)
            self.assertEqual(search.hinted(exe, "Other"), [])
            self.assertEqual(search.named("Guess"), [])
            self.assertNotIn("Guess", listing.show(exe, "0x1000", 100))


if __name__ == "__main__":
    unittest.main()
