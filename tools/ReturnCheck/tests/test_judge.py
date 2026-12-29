"""A declared result beside what the code leaves behind."""

import unittest
from collections import Counter

from tools.ReturnCheck.declared import Shape
from tools.ReturnCheck.judge import judge_result
from tools.ReturnCheck.tests.support import results
from tools.VRLayoutCheck.callers import Calls

BOOL, INT, VOID, POINTER, FLOAT = Shape("bool", 1), Shape("number", 4), Shape("void"), Shape("pointer", 8), Shape("float", 4)
RELEASE = "mov eax, dword ptr [rip + 0x9000]\nlea ecx, [rax - 1]\nlock cmpxchg dword ptr [rip + 0x9000], ecx\nret"


def judge(declared: Shape, text: str, calls: Calls | None = None, silent: tuple[int, ...] = (), **others: str) -> list[tuple[str, str]]:
    """
    The level and rule of what is found against the function at 0x1000; `others` is code by address, as f2000.
    """
    functions = {0x1000: text} | {int(name[1:], 16): code for name, code in others.items()}
    floats = results(functions, silent, "xmm0") if declared.kind == "float" else []
    return [(found.level, found.rule) for found in judge_result(declared, results(functions, silent), floats, calls)]


class Results(unittest.TestCase):
    def test_a_result_that_isn_t_one(self):
        # ExtraDataList::GetInteraction ends with the release of a handle's lock
        self.assertEqual([("wrong", "nothing")], judge(BOOL, RELEASE))

    def test_a_caller_that_makes_the_flag_itself(self):
        # TESObjectREFR::GetInteraction calls the function above and then looks at what it filled
        self.assertEqual([], judge(BOOL, "mov rbx, rdx\ncall 0x2000\ncmp qword ptr [rbx], 0\nsetne al\nret", f2000=RELEASE))

    def test_one_way_out_without_a_result(self):
        # ExtraDataList::SetBendableSplineInfo: a flag that was tested on one way, an unlock on the other
        text = "call 0x2000\ntest al, al\nje 0x1010\ncall 0x3000\nret"
        self.assertEqual([("wrong", "sometimes")], judge(BOOL, text, silent=(0x3000,), f2000="cmp ecx, 5\nsete al\nret", f3000="ret"))

    def test_a_flag_that_is_a_pointer(self):
        # PowerArmor::SwitchToPowerArmor: the thread's data, loaded to write a member of it
        self.assertEqual([("wrong", "width")], judge(BOOL, "mov rax, qword ptr [rbp + 0x60]\nmov dword ptr [rax + rcx], esi\nret"))

    def test_a_null_pointer_given_as_false(self):
        self.assertEqual([], judge(BOOL, "mov rax, qword ptr [rcx]\ntest rax, rax\nje 0x1014\ncmp dword ptr [rax], 1\nsete al\nret"))

    def test_a_pointer_that_is_a_flag(self):
        self.assertEqual([("wrong", "width")], judge(POINTER, "cmp ecx, 5\nsete al\nret"))

    def test_the_upper_half_is_never_set(self):
        self.assertEqual([("wrong", "upper")], judge(INT, "mov al, byte ptr [rcx]\nret"))

    def test_the_same_answer_each_time(self):
        self.assertEqual([("look", "constant")], judge(BOOL, "mov byte ptr [rcx], 1\nmov al, 1\nret"))

    def test_a_dropped_flag(self):
        self.assertEqual([("dropped", "flag")], judge(VOID, "cmp ecx, 5\nsete al\nret"))
        self.assertEqual([], judge(VOID, "mov dword ptr [rcx], 1\nret"))

    def test_a_dropped_number(self):
        read = Calls(4, taken=Counter({("rax", 4): 3}))
        self.assertEqual([("dropped", "callers")], judge(VOID, "mov eax, dword ptr [rcx]\nret", read))
        self.assertEqual([], judge(VOID, "mov eax, dword ptr [rcx]\nret", Calls(4)))

    def test_floats(self):
        self.assertEqual([], judge(FLOAT, "movss xmm0, dword ptr [rcx]\nret"))
        self.assertEqual([("wrong", "nothing")], judge(FLOAT, "mov eax, dword ptr [rcx]\nret"))
        self.assertEqual([("wrong", "width")], judge(FLOAT, "movsd xmm0, qword ptr [rcx]\nret"))


if __name__ == "__main__":
    unittest.main()
