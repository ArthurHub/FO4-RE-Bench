"""The rules that turn evidence into a size, on made-up exes."""

import unittest
from collections import Counter
from types import SimpleNamespace

from tools.ClassSizes import solve, stack
from tools.ClassSizes.evidence import Found
from tools.ClassSizes.hierarchy import Node


class FakeExe:
    """
    One exe with a class "Thing": what the code touches in it and what else is known.
    """

    def __init__(self, spans, whole=None, **found):
        self.nodes = {"Thing": Node("Thing")}
        if whole:
            self.nodes["Whole"] = Node("Whole", [("Thing", 0)])
        self.sizes, self.known, self.spans, self.found = {}, {}, spans, found
        self.binary = SimpleNamespace(classes={}, exe=SimpleNamespace(readers={}, callers={}), image=None)

    def own_spans(self, name):
        return self.spans if name == "Thing" else {}

    def read(self, name):
        return Found(**self.found, spans=self.spans) if name == "Thing" else Found()


def solved(**exes):
    """
    The sizes of "Thing" on these exes.
    """
    solver = solve.Solver(exes)
    solver.solve(["Thing"])
    return {exe: (size["Thing"].size, size["Thing"].rule) if "Thing" in size else None for exe, size in solver.found.items()}


class Rules(unittest.TestCase):
    def test_what_the_destructor_frees_is_the_size(self):
        self.assertEqual(solved(ng=FakeExe({0: 8}, deleted=0x40)), {"ng": (0x40, "delete")})

    def test_an_allocation_counts_when_the_class_fits(self):
        self.assertEqual(solved(og=FakeExe({0: 8, 0x10: 4}, allocated=Counter({0x18: 2}))), {"og": (0x18, "allocation")})
        self.assertEqual(solved(og=FakeExe({0: 8, 0x40: 4}, allocated=Counter({0x18: 2}))), {"og": None})
        self.assertEqual(solved(og=FakeExe({0: 8}, allocated=Counter({0x18: 2, 0x20: 1}))), {"og": None})

    def test_the_next_base_ends_it(self):
        self.assertEqual(solved(og=FakeExe({0: 8, 0x14: 4}, gaps={0x18: ["Whole"]})), {"og": (0x18, "gap")})
        self.assertEqual(solved(og=FakeExe({}, gaps={0: ["Whole"]})), {"og": (1, "empty")})

    def test_a_size_is_carried_to_an_exe_whose_code_reaches_the_same_end(self):
        self.assertEqual(solved(og=FakeExe({0: 8, 0x3C: 4}), ng=FakeExe({0: 8}, deleted=0x40)), {"og": (0x40, "reach"), "ng": (0x40, "delete")})

    def test_a_size_is_carried_when_the_same_places_are_touched(self):
        # one compiler reads a member whole, the other in halves
        self.assertEqual(solved(og=FakeExe({0: 8, 8: 4, 12: 4}), ng=FakeExe({0: 8, 8: 8}, deleted=0x40)), {"og": (0x40, "same"), "ng": (0x40, "delete")})

    def test_a_size_is_not_carried_when_the_code_differs(self):
        self.assertEqual(solved(og=FakeExe({0: 8, 0x20: 8}), ng=FakeExe({0: 8, 8: 8}, deleted=0x40)), {"og": None, "ng": (0x40, "delete")})


class Frames(unittest.TestCase):
    def test_what_lies_behind_an_object_on_the_stack(self):
        frame = stack.Frame(used=[(-0x40, 8, "w", 0), (-0x30, 8, "r", 1), (-0x20, 8, "w", 2)], taken={-0x40, -0x18})
        self.assertEqual(stack.behind(frame, -0x40, 0x18), (0x20, "w"))
        self.assertEqual(stack.behind(frame, -0x40, 0x21), (0x28, "address"))

    def test_the_return_address_is_a_limit(self):
        self.assertEqual(stack.behind(stack.Frame(), -0x20, 8), (0x20, "return address"))

    def test_the_places_a_function_fills(self):
        frame = stack.Frame(used=[(-0x40, 8, "w", 0), (-0x38, 4, "w", 1), (-0x30, 8, "r", 2), (0, 8, "w", 3)])
        self.assertEqual(stack.filled(frame, -0x40, 0x20), ((0, 8), (8, 4)))


class Spans(unittest.TestCase):
    def test_stretches_are_joined(self):
        self.assertEqual(solve.covered({0: 8, 8: 4, 12: 4, 0x20: 1}), [(0, 16), (0x20, 0x21)])

    def test_the_end_and_its_padding(self):
        self.assertEqual((solve.end({}), solve.end({0: 8, 0x10: 4}), solve.rounded(0x14)), (0, 0x14, 0x18))


if __name__ == "__main__":
    unittest.main()
