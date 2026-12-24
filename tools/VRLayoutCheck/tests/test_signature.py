"""A declaration beside the code it calls."""

import unittest

from tools.LibxseSync.tests.support import side
from tools.VRLayoutCheck import signature
from tools.VRLayoutCheck.flow import Flow
from tools.VRLayoutCheck.headers import Declared

HEADER = """
namespace RE
{
    class Actor
    {
    public:
        float Speed(float a_scale, bool a_run) { using func_t = decltype(&Actor::Speed); static REL::Relocation<func_t> func{ REL::ID(1) }; return func(this, a_scale, a_run); }
        NiPoint3 Where() { using func_t = decltype(&Actor::Where); static REL::Relocation<func_t> func{ REL::ID(2) }; return func(this); }
        void Delay() { using func_t = void (*)(float); static REL::Relocation<func_t> func{ REL::ID(3) }; func(1.0f); }
        static void Many(int a, int b, int c, int d, int e) { using func_t = decltype(&Actor::Many); static REL::Relocation<func_t> func{ REL::ID(4) }; func(a, b, c, d, e); }
    };
}
"""
PLACES = {1: 0x1000, 2: 0x2000, 3: 0x3000, 4: 0x4000}


class Reading(unittest.TestCase):
    def read(self, number: int, **code: object) -> signature.Signature:
        flows = {PLACES[number]: Flow(PLACES[number], **code)}
        found = signature.read_signatures(side(RE__Actor=HEADER), PLACES, flows, {"NiPoint3": Declared("NiPoint3", 12)})
        return next(item for item in found if item.rva == PLACES[number])

    def test_where_arguments_go(self):
        self.assertEqual(self.read(1, uses={}).declared, ["rcx", "xmm1", "r8"])
        self.assertEqual(self.read(4, uses={}).declared, ["rcx", "rdx", "r8", "r9", "stack+0x28"])

    def test_the_type_a_body_spells_out(self):
        self.assertEqual(self.read(3, uses={"xmm0": 4}).problems, [])

    def test_more_or_other_arguments(self):
        self.assertIn("reads r9, argument 4, and 3 are declared", self.read(1, uses={"rcx": 8, "r9": 8}).problems)
        self.assertIn("reads argument 2 from rdx, and xmm1 is declared", self.read(1, uses={"rcx": 8, "rdx": 4}).problems)
        self.assertEqual(self.read(4, uses={"rcx": 8}, stack=[0x28]).problems, [])
        self.assertEqual(len(self.read(4, uses={"rcx": 8}, stack=[0x30]).problems), 1)

    def test_a_jump_to_a_function_with_an_argument_added(self):
        there = Flow(0x9000, uses={"rcx": 8, "rdx": 8})
        for hands, reads in (({"rcx", "r8"}, {"rcx": 8}), ({"rcx", "rdx"}, {"rcx": 8, "rdx": 8})):
            flows = {PLACES[2]: Flow(PLACES[2], tail=True, calls=[(0x9000, 1, {})], hands=hands), 0x9000: there}
            found = next(item for item in signature.read_signatures(side(RE__Actor=HEADER), PLACES, flows, {}) if item.rva == PLACES[2])
            self.assertEqual(found.read, reads)

    def test_a_class_by_value_takes_a_hidden_buffer(self):
        found = self.read(2, uses={"rcx": 8, "rdx": 8}, returns="argument 1")
        self.assertEqual((found.problems, found.looks), ([], ["returns its value through a hidden buffer in rdx"]))


if __name__ == "__main__":
    unittest.main()
