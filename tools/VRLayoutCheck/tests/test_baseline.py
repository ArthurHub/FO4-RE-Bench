"""The known cases of the plan (§8.2 T5), read off the real exes. Skipped until cache/ has them.

It takes about 15 seconds.
"""

import unittest

from tools.IDMatch.exes import EXES
from tools.IDMatch.functions import CACHE
from tools.VRLayoutCheck.layout_check import read_checker

KEPT = [f"{EXES[name].removesuffix('.exe')}{kind}.pickle" for name in ("vr", "og") for kind in ("", ".flow")] + ["pairs-og-vr.pickle", "layouts.pickle"]


@unittest.skipUnless(all((CACHE / name).is_file() for name in KEPT), "run `py -3.13 tools/VRLayoutCheck/layout_check.py check` once, which fills cache/")
class Baseline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.checker = read_checker(("vr", "og"))
        cls.vr, cls.og = cls.checker.binaries["vr"], cls.checker.binaries["og"]

    def moved(self, name: str, part: int = 0) -> list[tuple[int, int]]:
        """
        Where the slots of a vtable start to be further on VR: the first slot, and by how many.
        """
        found, last = [], 0
        for slot, there in sorted(self.checker.shift(name).slots[part].items()):
            if there - slot != last:
                last = there - slot
                found.append((slot, last))
        return found

    def test_player_character(self):
        self.assertEqual((list(self.og.classes["PlayerCharacter"].sizes), list(self.vr.classes["PlayerCharacter"].sizes)), ([0xE10], [0x12B0]))
        self.assertIn(0x470, [by for _, by in self.checker.shift("PlayerCharacter").steps()])
        self.assertEqual(self.checker.shift("PlayerCharacter").moved(0xB78), 0xB78 + 0x470)

    def test_the_virtual_functions_vr_adds_to_actor(self):
        # one after slot 0xD0, not 0xCF, and two more further on; all three are Actor's
        self.assertEqual(self.moved("Actor"), [(0xD1, 1), (0x110, 2), (0x121, 3)])
        self.assertEqual(self.moved("PlayerCharacter"), self.moved("Actor"))

    def test_ninode(self):
        self.assertEqual(self.checker.shift("NiNode").moved(0x120), 0x160)
        self.assertEqual(self.checker.check("NiNode").contradicted, [])

    def test_vtable_shifts(self):
        self.assertEqual(self.moved("NiObject")[-1][1], 2)
        self.assertEqual(self.moved("NiAVObject")[-1][1], 3)
        self.assertEqual(self.vr.classes["BSInputEventUser"].tables[0][1] - self.og.classes["BSInputEventUser"].tables[0][1], 3)

    def test_message_box_menu(self):
        # the library declares currentMessage at 0xE8 everywhere and reads VR's through an accessor
        self.assertIn(0xE8, self.og.stores("MessageBoxMenu"))
        self.assertEqual(self.vr.stores("MessageBoxMenu")[0xF8], 8)
        self.assertTrue(any("0xf8 (8)" in text for text in self.checker.check("MessageBoxMenu").contradicted))

    def test_a_wrong_wrapper_is_found(self):
        name, part, flat, vr, _ = self.checker.wrappers["NiAVObject"][0]
        self.assertEqual(self.checker.check("NiAVObject").contradicted, [])
        self.checker.wrappers["NiAVObject"].append((name, part, flat, vr + 1, "a.h:1"))
        self.addCleanup(self.checker.wrappers["NiAVObject"].pop)
        self.assertEqual(len(self.checker.check("NiAVObject").contradicted), 1)


if __name__ == "__main__":
    unittest.main()
