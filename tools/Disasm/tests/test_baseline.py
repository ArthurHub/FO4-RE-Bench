"""Known places of the real exes. Skipped until IDMatch's cache/ has them; it takes about 10 seconds."""

import unittest

from tools.Disasm import listing, search
from tools.Disasm.reader import Code
from tools.IDMatch.exes import EXES, load
from tools.IDMatch.functions import CACHE

READY = all((CACHE / name.replace(".exe", ".pickle")).is_file() for name in EXES.values())


@unittest.skipUnless(READY, "run `py -3.13 tools/IDMatch/id_match.py holdout` once, which fills cache/")
class Baseline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.og, cls.vr = Code(load("og")), Code(load("vr"))

    def test_the_first_instructions_of_a_sound_handles_stop(self):
        lines = listing.show(self.vr, "1340948", 100).splitlines()
        self.assertEqual([line.partition(" ")[2] for line in lines[1:5]], ["push rbx", "sub rsp, 0x20", "mov ebx, dword ptr [rcx]", "cmp ebx, -1"])
        self.assertEqual(len(lines), 19)
        self.assertFalse(listing.compare(self.og, "1340948", self.vr, "1340948", 10)[1])

    def test_a_known_caller_and_one_no_list_has(self):
        text = search.callers(self.vr, "1340948", ["rcx"], 1000)
        self.assertIn("102 calls", text)
        self.assertIn("call 0x14d2985 in 0x14d2960+25 1083179", text)
        self.assertIn("jmp 0x1040b67 in 0x1040b60+7 (no ID, no caller", text)

    def test_the_cameras_vtable(self):
        text = search.slots(self.vr, "PlayerCamera", "0x0", 0, 100, 0)
        self.assertIn("0x2dc4d00 474615 vtable PlayerCamera+0x0: 4 slots", text)
        self.assertIn("03 0x81eed0 1311278 TESCamera::Update(void)", text)

    def test_what_refers_to_the_player(self):
        text = search.references(self.og, 0x5AA4388, 0x5AA4389, 10000)
        self.assertIn("0x124a3b3 in 0x124a360+53 535234", text)


if __name__ == "__main__":
    unittest.main()
