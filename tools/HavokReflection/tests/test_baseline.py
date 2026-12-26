"""The reflection of the real VR exe. Skipped until IDMatch's cache/ has it; it takes about 5 seconds."""

import unittest

from tools.HavokReflection.reflection import Reader, latest
from tools.IDMatch.exes import EXES, load
from tools.IDMatch.functions import CACHE


@unittest.skipUnless((CACHE / EXES["vr"].replace(".exe", ".pickle")).is_file(), "run `py -3.13 tools/IDMatch/id_match.py holdout` once, which fills cache/")
class Baseline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.every = Reader(load("vr")).read()
        cls.classes = latest(cls.every)

    def test_the_whole(self):
        self.assertEqual((len(self.every), len(self.classes), sum(len(item.members) for item in self.every)), (953, 946, 4061))

    def test_known_classes(self):
        self.assertEqual((self.classes["hknpWorldCinfo"].size, self.classes["hknpMotionCinfo"].size), (0x100, 0x70))
        mass = next(member for member in self.classes["hknpMotionCinfo"].members if member.name == "inverseMass")
        self.assertEqual((mass.offset, mass.type, mass.size), (4, "real", 4))
        self.assertAlmostEqual(mass.default, 1.0)

    def test_an_enum_and_the_member_that_has_it(self):
        material = self.classes["hknpMaterial"]
        policy = next(enum for enum in material.enums if enum.name == "CombinePolicy")
        self.assertEqual([value for _, value in policy.items], [0, 1, 2])
        self.assertEqual(next(member.of for member in material.members if member.name == "frictionCombinePolicy"), "CombinePolicy:uint8")


if __name__ == "__main__":
    unittest.main()
