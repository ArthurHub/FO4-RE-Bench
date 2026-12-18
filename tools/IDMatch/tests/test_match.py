"""How pairs spread, and what the acceptance gate takes."""

import unittest

from tools.IDMatch import match
from tools.IDMatch.tests.support import DATA, exe

LONG, OTHER = "abcdefghijklmnopqrstuvwx", "zyxwvutsrqponmlkjihgfedc"
MAIN = "mainmainmainmainmainmain"


def spread(a, b) -> match.Matcher:
    """
    A matcher of two made-up exes, after it has spread from their names.
    """
    matcher = match.Matcher(a, b)
    matcher.seed_names()
    matcher.spread()
    return matcher


class Similarity(unittest.TestCase):
    def test_common_subsequence(self):
        self.assertEqual(match.common("abcdef", "abxdef"), 5)
        self.assertEqual(match.common("", "abc"), 0)
        self.assertEqual(match.common("a" * 200 + "b", "a" * 150 + "b"), 151)


class Spreading(unittest.TestCase):
    def test_from_a_string_to_its_reader_and_the_readers_callees(self):
        a = exe({0x1000: (MAIN, [0x2000, 0x3000], [DATA]), 0x2000: (LONG, [], []), 0x3000: (OTHER, [], [])}, {DATA: "string hello"})
        b = exe({0x5000: (MAIN, [0x7000, 0x6000], [DATA + 8]), 0x6000: (OTHER, [], []), 0x7000: (LONG, [], [])}, {DATA + 8: "string hello"})
        self.assertEqual(spread(a, b).pairs, {0x1000: 0x5000, 0x2000: 0x7000, 0x3000: 0x6000})

    def test_a_call_one_side_lacks_does_not_shift_the_others(self):
        a = exe({0x1000: (MAIN, [0x2000, 0x3000], [DATA]), 0x2000: (LONG, [], []), 0x3000: (OTHER, [], [])}, {DATA: "string hello"})
        b = exe({0x5000: (MAIN, [0x6000], [DATA]), 0x6000: (OTHER, [], [])}, {DATA: "string hello"})
        self.assertEqual(spread(a, b).pairs, {0x1000: 0x5000, 0x3000: 0x6000})

    def test_data_read_at_the_same_place(self):
        a = exe({0x1000: (MAIN, [], [DATA, DATA + 0x100])}, {DATA: "string hello"})
        b = exe({0x5000: (MAIN, [], [DATA, DATA + 0x200])}, {DATA: "string hello"})
        self.assertEqual(spread(a, b).data[DATA + 0x100], DATA + 0x200)

    def test_a_name_that_several_have_is_no_seed(self):
        a = exe({0x1000: (MAIN, [], [DATA])}, {DATA: "string hello", DATA + 8: "string hello"})
        b = exe({0x5000: (MAIN, [], [DATA])}, {DATA: "string hello"})
        self.assertEqual(spread(a, b).pairs, {})


class Gate(unittest.TestCase):
    def matcher(self, code_a: str, code_b: str, calls_it: bool = True) -> match.Matcher:
        """
        0x1000 calls 0x2000 in exe a, 0x5000 calls 0x6000 in exe b; the callers are a pair.
        """
        a = exe({0x1000: (MAIN, [0x2000] if calls_it else [], []), 0x2000: (code_a, [], []), 0x9000: ("q", [], [])})
        b = exe({0x5000: (MAIN, [0x6000], []), 0x6000: (code_b, [], []), 0x9000: ("q", [], [])})
        matcher = match.Matcher(a, b)
        matcher.seed(0x1000, 0x5000)
        return matcher

    def test_alike_code_needs_one_kind_of_support(self):
        self.assertTrue(self.matcher(LONG, LONG).passes(0x2000, 0x6000))
        self.assertFalse(self.matcher(LONG, LONG, calls_it=False).passes(0x2000, 0x6000))

    def test_unlike_code_needs_more(self):
        self.assertFalse(self.matcher(LONG, LONG[:14] + OTHER[:10]).passes(0x2000, 0x6000))

    def test_a_small_function_needs_its_caller(self):
        self.assertTrue(self.matcher("abc", "abc").passes(0x2000, 0x6000))

    def test_a_wrapper_that_swallowed_its_callee(self):
        # exe a: main calls wrap, which calls inner. Exe b: the wrapper has inner's code, so it looks like inner
        a = exe({0x1000: (MAIN, [0x2000], []), 0x2000: ("wr", [0x8000], []), 0x3000: (OTHER, [], []), 0x8000: (LONG, [], [])})
        b = exe({0x1000: (MAIN, [0x2000], []), 0x2000: (LONG, [], []), 0x3000: (OTHER, [], [])})
        matcher = match.Matcher(a, b)
        matcher.seed(0x1000, 0x1000)
        matcher.seed(0x3000, 0x3000)
        self.assertTrue(matcher.swallowed(0x8000, 0x2000))
        self.assertIsNone(matcher.twin(0x2000))

    def test_judging_a_pair(self):
        matcher = self.matcher(LONG, LONG)
        matcher.spread()
        self.assertEqual(matcher.judge(0x2000, 0x6000), "same")
        self.assertEqual(matcher.judge(0x9000, 0x6000), "different")
        self.assertEqual(matcher.judge(DATA, 0x6000), "different")
        self.assertEqual(matcher.judge(0x9000, 0x9000), "open")


if __name__ == "__main__":
    unittest.main()
