"""FO4-CommonLib's sites at a fixed commit on the real exes. Skipped without the inputs; it takes about 10 seconds."""

import unittest
from collections import Counter

from tools.IDMatch.exes import EXES, LIBRARIES
from tools.LibxseSync.trees import ROOT, SourceError, read_commonlib
from tools.SiteCheck import check, sites

COMMIT = "66abfa60"
READY = all((ROOT / "inputs/exe" / name).is_file() for name in EXES.values()) and all((ROOT / "inputs/addresslib" / name).is_file() for name in LIBRARIES.values())


@unittest.skipUnless(READY, "run tools/setup_inputs.py, which says what is missing")
class Baseline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            cls.files = read_commonlib(COMMIT).files
        except SourceError as error:
            raise unittest.SkipTest(str(error))
        cls.found = sites.read(cls.files)

    def test_every_declaration_is_read(self):
        self.assertEqual(self.found.unread, [])
        kinds = Counter((site.file.rpartition("/")[2], site.kind) for site in self.found.sites)
        wanted = {("HookSites.h", "call"): 263, ("HookSites.h", "patch"): 166, ("VRHookSites.h", "call"): 35, ("VRHookSites.h", "patch"): 7}
        self.assertEqual(kinds, wanted | {("FlatHookSites.h", "call"): 1, ("FlatHookSites.h", "patch"): 2})

    def test_the_sites_on_each_exe(self):
        wanted = {"og": (353, 0, 121), "ng": (319, 2, 153), "ae": (319, 2, 153), "vr": (443, 0, 31)}
        for runtime, counts in wanted.items():
            game = check.load(runtime)
            verdicts = [check.judge(site, game) for site in self.found.sites]
            states = Counter(item.state for item in verdicts)
            with self.subTest(runtime):
                self.assertEqual((states["passed"], states["failed"], states["absent"]), counts)
                # two sites had a function on 1.10.984 and later, where the game has nothing to patch
                failed = {item.site.name for item in verdicts if item.problems}
                self.assertLessEqual(failed, {"HookSites::Archive2RegisterVersionGate", "HookSites::Archive2IterateVersionGate"})


if __name__ == "__main__":
    unittest.main()
