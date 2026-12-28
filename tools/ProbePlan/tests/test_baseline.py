"""What changed between fixed commits of FO4-CommonLib and of the bench, and the probes that follow.

Skipped where inputs/sources.toml isn't set up or the commits aren't there.
"""

import unittest

from tools.LibxseSync import compare, trees
from tools.ProbePlan import changes, probes

LIBRARY = ("3c35d8ef", "9ed2d955")
BENCH = ("7c32505", "59597b9")


class BaselineTests(unittest.TestCase):
    def test_the_hook_sites_of_one_fix(self):
        try:
            before, after = (compare.load(trees.read_commonlib(commit)) for commit in LIBRARY)
        except trees.SourceError as error:
            self.skipTest(str(error))
        names, elsewhere = changes.changed_names(before, after)
        sites = ("ActorAnimSceneGraph", "ActorUpdatesRunActorUpdates", "CreateTextureRequestedCall", "InputSwitchDtorEntry", "PitchOffsetChaseUsingGamepad", "PreUIVisibilityResults", "ScopeMenuBlackoutImodA")
        self.assertEqual((set(names), elsewhere), ({f"HookSites::{site}" for site in sites}, []))

    def test_the_probes_of_a_few_commits(self):
        try:
            before, after = (trees.read_tree("bench", trees.ROOT, ("src",), commit).files for commit in BENCH)
        except trees.SourceError as error:
            self.skipTest(str(error))
        found = changes.changed_probes(changes.joined(before), changes.joined(after), probes.registered(before), probes.registered(after))
        self.assertEqual((len(found.probes), list(found.shared), found.unseen), (37, [], []))
        # one helper of a file with many probes changed, and only the probe that runs it follows
        self.assertEqual({name for name in found.probes if name.startswith("R4/")}, {"R4/scene-world"})


if __name__ == "__main__":
    unittest.main()
