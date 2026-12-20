"""The accepted findings against what a check finds."""

import tempfile
import unittest
from pathlib import Path

from tools.LibxseSync.trees import SourceError
from tools.VRLayoutCheck import accepted
from tools.VRLayoutCheck.accepted import Finding
from tools.VRLayoutCheck.check import Result, report

AE, NG, VR = "1.11.240", "1.10.984", "VR 1.2.72"


def size(runtime: str, game: int = 0x198) -> Finding:
    return Finding(runtime, "allocation", f"size 0x120, but the game allocates {game:#x}", declared=0x120, game=[game])


def moved(game: int = 0x45D, seen: int = 1) -> Finding:
    return Finding(VR, "field", f"device declared at 0x455, but the game has {game:#x} ({seen} functions)", fields=["device"], declared=0x455, game=game, flat=0x42F)


SIZE = {"class": "Shader", "runtimes": [NG, AE], "kind": "allocation", "declared": 0x120, "game": [0x198], "reason": "Three locks more."}
MOVED = {"class": "Menu", "runtimes": [VR], "kind": "field", "fields": ["device"], "declared": 0x455, "game": 0x45D, "flat": 0x42F, "reason": "Paired wrong."}


class Accepting(unittest.TestCase):
    def apply(self, results: list[Result], *entries: dict, checked: tuple[str, ...] = (VR, NG, AE)) -> list[str]:
        return accepted.apply(results, list(entries), set(checked))

    def test_a_finding_on_each_of_its_runtimes(self):
        result = Result("Shader", contradicted=[size(NG), size(AE)])
        self.assertEqual(self.apply([result], SIZE), [])
        self.assertEqual((result.contradicted, [reason for _, reason in result.accepted]), ([], ["Three locks more."] * 2))

    def test_more_functions_are_the_same_finding(self):
        result = Result("Menu", contradicted=[moved(seen=7)])
        self.apply([result], MOVED)
        self.assertEqual(result.contradicted, [])

    def test_a_finding_that_changed_is_reported_and_its_entry_stale(self):
        for changed in (moved(game=0x45E), Finding(VR, "field", "x", fields=["device", "other"], declared=0x455, game=0x45D, flat=0x42F)):
            result = Result("Menu", contradicted=[changed])
            self.assertEqual(len(self.apply([result], MOVED)), 1)
            self.assertEqual(result.contradicted, [changed])

    def test_another_class_runtime_or_kind_is_not_accepted(self):
        for name, finding in (("Other", size(AE)), ("Shader", size(VR)), ("Shader", Finding(AE, "end", "x", declared=0x120, game=[0x198]))):
            result = Result(name, contradicted=[finding])
            self.apply([result], SIZE)
            self.assertEqual(result.contradicted, [finding])

    def test_an_entry_is_stale_only_on_a_runtime_that_was_checked(self):
        self.assertEqual([text.partition(":")[0] for text in self.apply([Result("Shader", contradicted=[size(NG)])], SIZE)], [AE])
        self.assertEqual(self.apply([Result("Shader")], SIZE, checked=(VR,)), [])

    def test_the_report(self):
        result = Result("Shader", "a.h", contradicted=[size(NG), size(AE)])
        stale = self.apply([result], SIZE, MOVED)
        text = report([result], "x", False, stale)
        self.assertIn("0 contradictions in 0 classes, 1 accepted", text)
        self.assertIn(f"- accepted: {NG}, {AE}: size 0x120, but the game allocates 0x198. Three locks more.", text)
        self.assertIn("## Stale entries of accepted.toml", text)


class Reading(unittest.TestCase):
    def read(self, text: str) -> list[dict]:
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "accepted.toml"
            path.write_text(text, encoding="utf-8")
            return accepted.read(path)

    def test_the_repo_s_own_file(self):
        self.assertTrue(accepted.read())

    def test_an_entry_has_to_give_its_reason(self):
        with self.assertRaisesRegex(SourceError, "Menu has no reason"):
            self.read('[[accepted]]\nclass = "Menu"\nruntimes = ["1.11.240"]\nkind = "end"\n')

    def test_an_unknown_runtime(self):
        with self.assertRaisesRegex(SourceError, "for 1.11, not one of"):
            self.read('[[accepted]]\nclass = "Menu"\nruntimes = ["1.11"]\nkind = "end"\nreason = "x"\n')


if __name__ == "__main__":
    unittest.main()
