"""The judge on the real exes: four VR addresses that were one place too far, and the right ones. Skipped until the exes are
in IDMatch's cache/. It takes about 30 seconds.
"""

import unittest

from tools.IDMatch.exes import EXES, load
from tools.IDMatch.functions import CACHE
from tools.NeighbourCheck.judge import Judge, whole

READY = all((CACHE / name.replace(".exe", ".pickle")).is_file() for name in EXES.values())
# DrawWorld's: the 1.10.163 ID, the VR address it was given, the right one
KNOWN = (
    (304631, 0x284F070, 0x284F060),  # SetInterface3DRenderFunc
    (1182240, 0x284F090, 0x284F080),  # SetCompanionLocalMapRenderFunc
    (912279, 0x6885D00, 0x6885CF8),  # GetInterface3DRenderFunc
    (1131507, 0x6885D08, 0x6885D00),  # GetInterface3DPostRenderFunc
)


@unittest.skipUnless(READY, "run `py -3.13 tools/IDMatch/id_match.py holdout` once, which fills cache/")
class Baseline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.og = whole(load("og"))
        cls.judge = Judge(cls.og, whole(load("vr")), [(cls.og.at(number), stated) for number, stated, _ in KNOWN])

    def test_finds_the_neighbours(self):
        for number, stated, _ in KNOWN:
            with self.subTest(number):
                self.assertEqual("wrong", self.judge.judge(self.og.at(number), stated).verdict())

    def test_does_not_find_the_right_addresses(self):
        # RenderUI calls GetInterface3DRenderFunc's place twice among calls of the same shape, which decides nothing
        for number, _, right in KNOWN:
            with self.subTest(number):
                expected = "open" if number == 912279 else "confirmed"
                self.assertEqual(expected, self.judge.judge(self.og.at(number), right).verdict())


if __name__ == "__main__":
    unittest.main()
