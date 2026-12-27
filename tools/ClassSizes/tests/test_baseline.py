"""The sizes two real exes give. Skipped until IDMatch's cache/ has them; it takes about a minute."""

import unittest

from tools.ClassSizes.evidence import Exe
from tools.ClassSizes.solve import Solver
from tools.IDMatch.exes import EXES, load
from tools.IDMatch.functions import CACHE
from tools.VRLayoutCheck.binary import Binary
from tools.VRLayoutCheck.flow import read_flows


@unittest.skipUnless(all((CACHE / EXES[exe].replace(".exe", ".pickle")).is_file() for exe in ("ng", "vr")), "run `py -3.13 tools/IDMatch/id_match.py holdout` once, which fills cache/")
class Baseline(unittest.TestCase):
    def test_known_classes(self):
        exes = {}
        for name in ("ng", "vr"):
            exe = load(name)
            exes[name] = Exe(Binary(exe, read_flows(exe)), {})
        found = Solver(exes)
        names = ["AnimationClipDataSingleton", "AnimationSpeedInformationDBData", "CombatPathDestinationRef"]
        found.solve(names)
        self.assertEqual({name: (found.found["ng"][name].size, found.found["ng"][name].rule) for name in names}, {names[0]: (0xB0, "delete"), names[1]: (0x40, "delete"), names[2]: (0x38, "gap")})
        self.assertEqual({name: found.found["vr"][name].size for name in names}, {names[0]: 0xB0, names[1]: 0x40, names[2]: 0x38})


if __name__ == "__main__":
    unittest.main()
