"""The matcher on the real exes: what the plan asks of it (§8.2 T4). Skipped until the exes are in cache/.

It takes about 20 seconds. `id_match.py holdout` measures the other pairs of exes too.
"""

import unittest
from unittest import mock

from tools.IDMatch import check, holdout, runs
from tools.IDMatch.exes import EXES, load
from tools.IDMatch.functions import CACHE
from tools.IDMatch.match import matched
from tools.LibxseSync.tests.support import side

READY = all((CACHE / name.replace(".exe", ".pickle")).is_file() for name in EXES.values())


@unittest.skipUnless(READY, "run `py -3.13 tools/IDMatch/id_match.py holdout` once, which fills cache/")
class Baseline(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.og, cls.ng = load("og"), load("ng")
        cls.matcher = matched(cls.og, cls.ng)

    def test_finds_the_known_pairs(self):
        found, against = 0, []
        for a, b, _ in holdout.known_pairs("og", "ng"):
            if a in self.og.ids and b in self.ng.ids and (twin := self.matcher.twin(self.ng.ids[b])) is not None:
                found += twin == self.og.ids[a]
                against += [b] if twin != self.og.ids[a] else []
        self.assertGreater(found, 660)
        self.assertLess(len(against), 25)
        # the NG IDs FO4-CommonLib or libxse still bind to another function (plan §8.5); 2209001 left the list when
        # FO4-CommonLib's CalculateAimModelWobble took its own ID, 2225484 when DisablePipboyShader did, 2227853 when
        # BGSSaveLoadFileEntry::DeleteGame did, 2287475 when MenuCursor::RegisterCursor did
        self.assertLessEqual({2277949}, set(against))

    def problems(self, og: int, ng: int, name: str) -> list[check.Binding]:
        """
        The check of a header with one function, with the matcher of this test and 1.11.x left out.
        """
        text = f"namespace RE {{ class A {{ public: void {name}() {{\n static REL::Relocation<func_t> func{{ REL::RelocationID({og}, {ng}) }}; }} }}; }}"
        bindings = check.read_bindings(side(RE__A=text), tables=False)

        def judge(jobs: list[runs.Job]) -> list[tuple[dict, dict]]:
            pairs = {}
            for a, b in jobs[0].judge:
                pairs[a, b] = {"verdict": self.matcher.judge(a, b), "is": runs.describe(self.matcher, a, b)}
            return [({}, pairs), ({}, {})]

        with mock.patch.object(runs, "run_all", judge):
            check.check(bindings, [])
        return bindings

    def test_the_check(self):
        (right,) = self.problems(1340948, 2267045, "Stop")
        self.assertEqual(right.problems, [])
        (wrong,) = self.problems(384073, 2267045, "Stop")
        self.assertEqual([kind for kind, _ in wrong.problems], ["different"])
        (absent,) = self.problems(1340948, 1340948, "Stop")
        self.assertEqual([kind for kind, _ in absent.problems], ["missing"])

    def test_the_check_gives_bethesdas_name(self):
        (found,) = self.problems(211411, 2209001, "CalculateAimModelWobble")
        self.assertEqual([kind for kind, _ in found.problems], ["different"])
        self.assertIn("CalcWeaponDamage", found.remark)


if __name__ == "__main__":
    unittest.main()
