"""The check on the real exes: declarations FO4-CommonLib had wrong, the ones that replaced them, and a pair of the same name
of which one was right. Skipped until the exes are in IDMatch's cache/. It takes about 20 seconds.
"""

import unittest

from tools.IDMatch.exes import EXES, load
from tools.IDMatch.functions import CACHE
from tools.ReturnCheck.arguments import Arguments
from tools.ReturnCheck.declared import Shape
from tools.ReturnCheck.judge import judge_result
from tools.ReturnCheck.return_check import QUIET
from tools.ReturnCheck.sources import Code, Reader

READY = all((CACHE / name.replace(".exe", ".pickle")).is_file() for name in EXES.values())
BOOL, VOID = Shape("bool", 1), Shape("void")
# the ID on 1.10.163 and VR, the one on 1.10.984 and 1.11.240, VR's address where its library lacks the ID
WRONG = {
    "ExtraDataList::GetInteraction": ((488964, 2190593, 0x9A2E0), "nothing"),
    "BSGraphics::SaveD3D11TextureToFile": ((146224, 2277032, None), "nothing"),
    "ExtraDataList::SetBendableSplineInfo": ((894306, 2190623, None), "sometimes"),
    "PowerArmor::SwitchToPowerArmor": ((1187476, 2219442, None), "width"),
}
RIGHT = (1290196, 2200870, None)  # TESObjectREFR::GetInteraction


@unittest.skipUnless(READY, "run `py -3.13 tools/IDMatch/id_match.py holdout` once, which fills cache/")
class Baseline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.codes = {name: Code(load(name)) for name in ("vr", "og", "ng", "ae")}
        cls.readers = {name: Reader(code, lambda start, code=code: bool(QUIET.search(code.own_name(start)))) for name, code in cls.codes.items()}

    def address(self, name: str, ids: tuple[int, int, int | None]) -> int:
        """
        A function's address in an exe.
        """
        old, new, vr = ids
        return vr if name == "vr" and vr else self.codes[name].exe.at(old if name in ("vr", "og") else new)

    def rules(self, name: str, ids: tuple[int, int, int | None], declared: Shape) -> list[str]:
        """
        What is found against a declared result.
        """
        return [found.rule for found in judge_result(declared, self.readers[name].results(self.address(name, ids)), [], None)]

    def test_results_that_are_none(self):
        for name in self.codes:
            for function, (ids, rule) in WRONG.items():
                with self.subTest(function, exe=name):
                    self.assertIn(rule, self.rules(name, ids, BOOL))
                    self.assertEqual([], self.rules(name, ids, VOID))

    def test_the_one_that_makes_its_flag_itself(self):
        for name in self.codes:
            with self.subTest(name):
                self.assertEqual([], self.rules(name, RIGHT, BOOL))

    def test_this_past_its_class(self):
        # BGSLocalizedStringDL::GetDescription, of a class of 4 bytes
        for name, code in self.codes.items():
            with self.subTest(name):
                self.assertGreater(max(Arguments(code).reach(self.address(name, (523613, 2193019, None)), 0)), 4)

    def test_a_point_that_is_a_transform(self):
        # BSShaderUtil::GenerateWorldSpaceProjectionFromWorldSpaceVector's second argument
        for name, code in self.codes.items():
            with self.subTest(name):
                self.assertEqual(0x40, max(Arguments(code).reach(self.address(name, (406838, 2317587, None)), 1)))


if __name__ == "__main__":
    unittest.main()
