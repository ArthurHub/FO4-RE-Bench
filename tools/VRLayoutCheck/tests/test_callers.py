"""What a caller's code says of the function it calls. Each test steps through a few instructions around a call."""

import unittest

from tools.VRLayoutCheck.callers import Calls, Watcher

CALLED = 0x5000


def watch(*lines: str) -> Calls:
    """
    What instructions written as `mnemonic operands`, each four bytes long from 0x1000 on, say of the function at 0x5000.
    """
    calls = Calls()
    watcher = Watcher(0x1000, {CALLED: calls})
    watcher.pieces = [(0x1000, 0x1000 + len(lines) * 4)]
    for i, line in enumerate(lines):
        mnemonic, _, operands = line.partition(" ")
        watcher.step(i, 0x1000 + i * 4, 4, mnemonic, operands)
    return calls


class Filling(unittest.TestCase):
    def test_an_argument_written_since_the_last_call(self):
        found = watch("mov r8d, 1", "call 0x6000", "mov rcx, rbx", "xor edx, edx", "movss xmm3, dword ptr [rbx]", "call 0x5000")
        self.assertEqual((found.count, set(found.filled)), (1, {"rcx", "rdx", "xmm3"}))

    def test_a_register_used_on_the_way_is_no_argument(self):
        self.assertEqual(set(watch("mov rdx, qword ptr [rbx]", "mov rcx, qword ptr [rdx + 8]", "call 0x5000").filled), {"rcx"})

    def test_a_jump_to_the_function_is_a_call(self):
        self.assertEqual(watch("mov rdx, rbx", "jmp 0x5000").filled["rdx"], 1)

    def test_by_majority(self):
        found = Calls(4)
        found.filled.update(rcx=4, rdx=3, r8=2)
        self.assertEqual([found.fills(name) for name in ("rcx", "rdx", "r8", "r9")], [True, True, False, False])
        self.assertFalse(Calls().fills("rcx"))


class Reading(unittest.TestCase):
    def test_the_width_of_the_first_read(self):
        self.assertEqual(watch("call 0x5000", "test al, al").reads(), ("rax", 1))
        self.assertEqual(watch("call 0x5000", "mov rbx, rax", "test al, al").reads(), ("rax", 8))
        self.assertEqual(watch("call 0x5000", "movaps xmm6, xmm0").reads()[0], "xmm0")

    def test_a_result_overwritten_or_behind_another_call(self):
        self.assertIsNone(watch("call 0x5000", "mov eax, 1", "mov ebx, eax").reads())
        self.assertIsNone(watch("call 0x5000", "call 0x6000", "test al, al").reads())

    def test_callers_that_disagree_or_are_too_few(self):
        found = Calls(2)
        found.taken.update({("rax", 8): 1, ("xmm0", 4): 1})
        self.assertIsNone(found.reads())
        found = Calls(8)
        found.taken["xmm0", 4] = 1
        self.assertIsNone(found.reads())


if __name__ == "__main__":
    unittest.main()
