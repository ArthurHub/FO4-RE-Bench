"""Declared arguments beside what the code does with them."""

import unittest

from tools.LibxseSync.tests.support import side
from tools.ReturnCheck.arguments import hidden_buffer, judge_arguments
from tools.ReturnCheck.declared import Shape, Types
from tools.ReturnCheck.tests.support import arguments
from tools.VRLayoutCheck.headers import Declared

HEADER = """
namespace RE
{
    enum class ORDER : std::uint8_t { kFirst };
    class Text
    {
    public:
        struct Entry { public: int first; };
        void Get(char* a_out);
        void Set(const Entry& a_entry, ORDER a_order, std::uint32_t a_count);
        static bool Compare(ORDER a_order, const Point& a_to, bool a_flag);
        static Handle Find(std::uint32_t a_id);
        void See(const Shown& a_shown);
        void Scale(float a_scale);
        void Aim(Point a_hit, const Point& a_from);
    };
}
"""
LAYOUTS = {
    "Text": Declared("Text", 4), "Text::Entry": Declared("Text::Entry", 0x20), "Entry": Declared("Entry", 8), "Point": Declared("Point", 0xC),
    "Handle": Declared("Handle", 4), "Shown": Declared("Shown", 8, tables={0: {0: "f"}}),
}


class Judged(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.side = side(RE__Text=HEADER)
        cls.types = Types(cls.side, LAYOUTS)

    def judge(self, name: str, text: str, buffer: bool | None = False, **others: str) -> list[tuple[str, str]]:
        """
        The rule and the part of the declaration of what is found against a function with this code.
        """
        function = next(item for item in self.side.library.functions if item.name == name)
        found = arguments({0x1000: text} | {int(at[1:], 16): code for at, code in others.items()})
        return [(item.rule, item.about) for item in judge_arguments(function, 0x1000, found, self.types, buffer)]

    def test_this_past_its_class(self):
        # BGSLocalizedStringDL::GetDescription: a 4-byte class whose function reads another one's members
        self.assertEqual([("reach", "this 0x4")], self.judge("Get", "mov rax, qword ptr [rcx + 8]\nret"))
        self.assertEqual([], self.judge("Get", "mov eax, dword ptr [rcx]\nret"))

    def test_this_past_its_class_in_a_called_function(self):
        self.assertEqual([("reach", "this 0x4")], self.judge("Get", "sub rsp, 0x28\ncall 0x2000\nret", f2000="mov rax, qword ptr [rcx + 8]\nret"))

    def test_a_reference_past_its_class(self):
        # GenerateWorldSpaceProjectionFromWorldSpaceVector: a point that is a transform
        self.assertEqual([("reach", "const Point& a_to 0xc")], self.judge("Compare", "movups xmm0, xmmword ptr [rdx + 0x30]\nret"))

    def test_the_class_named_in_its_owner(self):
        self.assertEqual([], self.judge("Set", "mov eax, dword ptr [rdx + 0x18]\nret"))

    def test_a_class_with_virtual_functions_may_be_derived_from(self):
        self.assertEqual([], self.judge("See", "mov eax, dword ptr [rdx + 0x40]\nret"))

    def test_wider_than_declared(self):
        # TESCondition::CheckValue: a switch over all of ecx for an enum of one byte
        self.assertEqual([("wide", "ORDER a_order")], self.judge("Compare", "cmp ecx, 5\nret"))
        self.assertEqual([("wide", "std::uint32_t a_count")], self.judge("Set", "test r9, r9\nret"))
        self.assertEqual([], self.judge("Compare", "movzx eax, cl\nret"))
        self.assertEqual([], self.judge("Set", "mov rbx, r9\nmov eax, ebx\nret"))

    def test_a_number_used_as_an_address(self):
        self.assertEqual([("address", "std::uint32_t a_count")], self.judge("Set", "mov eax, dword ptr [r9]\nret"))

    def test_a_copy_that_is_written_to(self):
        # Actor::GetClosestBone: the hit point is given back, and a copy of it is passed
        self.assertEqual([("writes", "Point a_hit")], self.judge("Aim", "movss dword ptr [rdx + 4], xmm0\nret"))
        self.assertEqual([("writes", "const Point& a_from")], self.judge("Aim", "mov dword ptr [r8], 0\nret"))
        self.assertEqual([], self.judge("Aim", "movss xmm0, dword ptr [rdx + 4]\nret"))

    def test_a_hidden_buffer_moves_the_arguments(self):
        find = next(item for item in self.side.library.functions if item.name == "Find")
        shape = self.types.shape(find.returns)
        self.assertEqual("class", shape.kind)
        self.assertTrue(hidden_buffer(find, shape, {0}))
        # a small class is given in rax or through a buffer: without the buffer seen, nothing is said
        self.assertIsNone(hidden_buffer(find, shape, set()))
        self.assertFalse(hidden_buffer(find, Shape("bool", 1), {0}))
        text = "mov dword ptr [rcx], 0\nmov rax, rcx\nret"
        self.assertEqual([("address", "std::uint32_t a_id")], self.judge("Find", text, False))
        self.assertEqual([], self.judge("Find", text, True))
        self.assertEqual([], self.judge("Find", text, None))


if __name__ == "__main__":
    unittest.main()
